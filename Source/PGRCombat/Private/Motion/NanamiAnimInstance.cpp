#include "Motion/NanamiAnimInstance.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"

namespace
{
    FSoftObjectPath EquippedMovement(const TCHAR* Name)
    {
        return FSoftObjectPath(FString::Printf(
            TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/Equipped/Locomotion/%s.%s"), Name, Name));
    }
}

// 动画实例重建时重新查找所属角色的形态组件。
void UNanamiAnimInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();
    AActor* Owner = GetOwningActor();
    Form = Owner ? Owner->FindComponentByClass<UNanamiFormComponent>() : nullptr;
    bPlayingRunStop = false;
    ActiveRunStop = nullptr;
    RunStopTime = 0.0f;
    LastDrivenGroundSpeed = 0.0f;
    bWasRunning = false;
    bRestPreview = false;
    RestWait = 0.f;
    if (GetWorld() && GetWorld()->IsGameWorld() && GetWorld()->GetNetMode() != NM_DedicatedServer)
    {
        TArray<FSoftObjectPath> Paths{EquippedMovement(TEXT("SwordStop")), EquippedMovement(TEXT("AxeStop"))};
#if !UE_BUILD_SHIPPING
        bRestPreview = FParse::Param(FCommandLine::Get(), TEXT("NanamiRestPreview"));
        if (bRestPreview)
        {
            Paths.Add(EquippedMovement(TEXT("SwordStandChange")));
            Paths.Add(EquippedMovement(TEXT("SwordStandRest")));
        }
#endif
        Paths.RemoveAll([](const FSoftObjectPath& Path) { return !FPackageName::DoesPackageExist(Path.GetLongPackageName()); });
        if (!Paths.IsEmpty()) LocomotionLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
    }
    LastHoldInstanceId = 0;
    LastHoldSection = NAME_None;
}

void UNanamiAnimInstance::NativeUninitializeAnimation()
{
    LocomotionLoad.Reset();
    Super::NativeUninitializeAnimation();
}

// 将平面速度、相对移动角和形态写入该帧的并行动画图输入。
void UNanamiAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);
    const ACharacter* Character = Cast<ACharacter>(GetOwningActor());
    const FVector Velocity = Character ? Character->GetVelocity() : FVector::ZeroVector;
    const float Speed = Velocity.Size2D();
    const UCombatComponent* Combat = Character ? Character->FindComponentByClass<UCombatComponent>() : nullptr;
    const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    const bool bCanLocomote = Movement && Movement->IsMovingOnGround()
        && (!Combat || Combat->GetActiveInstanceId() == 0);
    const bool bIsLocomoting = bCanLocomote && Speed > 5.0f;
    GroundSpeed = bIsLocomoting ? Speed : 0.0f;
    MoveDirection = bIsLocomoting
        ? FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Velocity, Character->GetActorRightVector()),
                                              FVector::DotProduct(Velocity, Character->GetActorForwardVector())))
        : 0.0f;

    if (!Form.IsValid())
    {
        // 蓝图创建的组件可能晚于原生 Mesh 注册，首个有效角色帧再绑定。
        if (AActor* Owner = GetOwningActor())
        {
            Form = Owner->FindComponentByClass<UNanamiFormComponent>();
        }
    }
    // 焚冲的持斧姿势由蒙太奇提供，松手、耗尽和自然结束都从同一个剑盾待机混出。
    if (Form.IsValid() && Form->GetYellowHoldInstanceId() != 0)
    {
        bShieldAxe = false;
    }
    else
    {
        // 普通切形刚混入时仍看得到旧待机，等动作盖住它再换成目标待机。
        const FAnimMontageInstance* Instance = GetActiveMontageInstance();
        if (!Instance || Instance->GetDesiredWeight() <= Instance->GetWeight() + KINDA_SMALL_NUMBER)
        {
            bShieldAxe = Form.IsValid() && Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe;
        }
    }

    const bool bHasMovementInput = bCanLocomote && !Movement->GetCurrentAcceleration().IsNearlyZero();
    if (bRestPreview)
    {
        UpdateRestPreview(DeltaSeconds, bCanLocomote && !bHasMovementInput && !bIsLocomoting && !bShieldAxe);
        if (bRestPreview) return;
    }
    UpdateRunStop(DeltaSeconds, bCanLocomote, bHasMovementInput, Movement ? Movement->GetMaxSpeed() : 0.f);
}

// 用片段自身的时长采样停步，混出期间保留最后的采样位置。
void UNanamiAnimInstance::UpdateRunStop(float DeltaSeconds, bool bCanLocomote, bool bHasMovementInput, float RunSpeed)
{
    if (!bCanLocomote || bHasMovementInput)
    {
        bPlayingRunStop = false;
    }
    else if (LastDrivenGroundSpeed >= RunStopMinSpeed)
    {
        // The source has both Run -> Stop and RunStart -> RunStartEnd01.
        // In training, use the steady clip only after reaching the movement component's running speed.
        UAnimSequence* Stable = bWasRunning && LocomotionLoad && LocomotionLoad->HasLoadCompleted()
            ? Cast<UAnimSequence>(EquippedMovement(bShieldAxe ? TEXT("AxeStop") : TEXT("SwordStop")).ResolveObject()) : nullptr;
        ActiveRunStop = Stable ? Stable : (bShieldAxe ? AxeRunStop.Get() : SwordRunStop.Get());
        UE_LOG(LogTemp, Verbose, TEXT("PGR_STOP form=%s speed=%.3f runSpeed=%.3f asset=%s"),
            bShieldAxe ? TEXT("axe") : TEXT("sword"), LastDrivenGroundSpeed, RunSpeed, *GetNameSafe(ActiveRunStop));
        RunStopTime = 0.0f;
        bPlayingRunStop = ActiveRunStop && ActiveRunStop->RateScale > 0.0f && ActiveRunStop->GetPlayLength() > 0.0f;
    }
    else if (bPlayingRunStop)
    {
        const float PlayLength = ActiveRunStop->GetPlayLength();
        RunStopTime = FMath::Min(RunStopTime + DeltaSeconds * ActiveRunStop->RateScale, PlayLength);
        bPlayingRunStop = RunStopTime < PlayLength - UE_KINDA_SMALL_NUMBER;
    }
    LastDrivenGroundSpeed = bHasMovementInput ? GroundSpeed : 0.0f;
    bWasRunning = bHasMovementInput && RunSpeed > 0.f && GroundSpeed >= RunSpeed - KINDA_SMALL_NUMBER;
}

// Explicit preview only. No retail timeout is known. Reuse the equipped graph's
// sequence evaluator so movement and combat keep their normal interrupt priority.
void UNanamiAnimInstance::UpdateRestPreview(float DeltaSeconds, bool bAtRest)
{
    if (!bAtRest)
    {
        if (RestWait <= 0.f && !bPlayingRunStop && !IsAnyMontagePlaying() && GroundSpeed == 0.f) return;
        bPlayingRunStop = false;
        bRestPreview = false;
        return;
    }
    if (!LocomotionLoad || !LocomotionLoad->HasLoadCompleted()) return;
    auto* Change = Cast<UAnimSequence>(EquippedMovement(TEXT("SwordStandChange")).ResolveObject());
    auto* Rest = Cast<UAnimSequence>(EquippedMovement(TEXT("SwordStandRest")).ResolveObject());
    if (!Change || !Rest || Rest->GetPlayLength() <= 0.f)
    {
        bRestPreview = false;
        return;
    }
    // Let the 100-frame combat Stand2 complete once before the transition.
    RestWait += DeltaSeconds;
    if (RestWait < 100.f / 30.f) return;
    const float Time = RestWait - 100.f / 30.f;
    const bool bChanging = Time < Change->GetPlayLength();
    UAnimSequence* Sequence = bChanging ? Change : Rest;
    if (ActiveRunStop != Sequence)
        UE_LOG(LogTemp, Verbose, TEXT("PGR_REST asset=%s"), *GetNameSafe(Sequence));
    ActiveRunStop = Sequence;
    bPlayingRunStop = true;
    RunStopTime = bChanging ? Time : FMath::Fmod(Time - Change->GetPlayLength(), Rest->GetPlayLength());
}

// 收势从任意攻击帧接入；保持 Montage 时间和胶囊根运动，仅衰减骨架姿势的突变。
void UNanamiAnimInstance::Montage_Advance(float DeltaSeconds)
{
    Super::Montage_Advance(DeltaSeconds);
    const int64 InstanceId = Form.IsValid() ? Form->GetYellowHoldInstanceId() : 0;
    const FAnimMontageInstance* Instance = InstanceId != 0 ? GetActiveMontageInstance() : nullptr;
    const FName Section = Instance ? Instance->GetCurrentSection() : NAME_None;
    if (Instance && InstanceId == LastHoldInstanceId && !LastHoldSection.IsNone()
        && Section != LastHoldSection && Form->IsYellowHoldExitSection(Section))
    {
        RequestMontageInertialization(Instance->Montage.Get(), ReleasePoseBlendSeconds);
    }
    LastHoldInstanceId = InstanceId;
    LastHoldSection = Section;
}
