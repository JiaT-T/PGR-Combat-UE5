#include "Training/NanamiDefenseComponent.h"
#include "Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Camera/TrainingPlayerController.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Combat/NanamiStatus.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Motion/CombatMotionComponent.h"
#include "Motion/NanamiSourceReaction.h"
#include "Training/NanamiTrainingTarget.h"
#include "Training/GardenerOpponent.h"
#include "UObject/ConstructorHelpers.h"

UNanamiDefenseComponent::UNanamiDefenseComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    static ConstructorHelpers::FObjectFinder<UAnimSequence> Sword(
        TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/BaseLayer/Death.Death"));
    static ConstructorHelpers::FObjectFinder<UAnimSequence> Axe(
        TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/Layer1/Death.Death"));
    SwordDeath = Sword.Object;
    AxeDeath = Axe.Object;
    // r5yongyechaomd010031 BaseLayer / Layer1, A017/019/022 and A061/063/066.
    for (const TCHAR* Layer : {TEXT("BaseLayer"), TEXT("Layer1")})
        for (const TCHAR* Name : {TEXT("Behitfly"), TEXT("Falldown"), TEXT("Standup")})
        {
            const FString Path = FString::Printf(TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/%s/%s.%s"),
                Layer, Name, Name);
            ConstructorHelpers::FObjectFinder<UAnimSequence> Clip(*Path);
            LaunchClips.Add(Clip.Object);
        }
}

UNanamiDefenseComponent* UNanamiDefenseComponent::Attach(ACharacter& Pawn)
{
    if (auto* Existing = Pawn.FindComponentByClass<UNanamiDefenseComponent>()) return Existing;
    auto* Defense = NewObject<UNanamiDefenseComponent>(&Pawn);
    Defense->RegisterComponent();
    return Defense;
}

void UNanamiDefenseComponent::BeginPlay()
{
    Super::BeginPlay();
    Player = CastChecked<ACharacter>(GetOwner());
    Combat = Player->FindComponentByClass<UCombatComponent>();
    Motion = Player->FindComponentByClass<UCombatMotionComponent>();
    Orbs = Player->FindComponentByClass<UNanamiOrbComponent>();
    Form = Player->FindComponentByClass<UNanamiFormComponent>();
    for (bool bAxe : {false, true})
        for (int32 Id : {22, 23}) Clips.Add(UNanamiSourceReaction::FindResolvedSequence(Id, bAxe));
}

void UNanamiDefenseComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    EndLaunch();
    ReleasePause();
    RestoreWeapons();
    Super::EndPlay(Reason);
}

// Normal and perfect dodges both use the opening 100061 beat. Only 100062 -> 100068
// keeps the opponent slowed afterwards. The attacker's own clocks never drive the stand.
void UNanamiDefenseComponent::ApplyReceiverTime(NanamiStrike::FReceiverClock& Clock) const
{
    Clock.Defense(SlowUntil, MatrixUntil);
}

float UNanamiDefenseComponent::GetThreatRate() const
{
    NanamiStrike::FReceiverClock Clock;
    ApplyReceiverTime(Clock);
    return float(Clock.RateAt(GetWorld()->GetTimeSeconds()));
}

float UNanamiDefenseComponent::MatrixRemaining() const
{
    return float(FMath::Max(0., MatrixUntil - GetWorld()->GetTimeSeconds()));
}

void UNanamiDefenseComponent::BeforeMovement(UWorld* World, ELevelTick TickType, float Delta)
{
    if (World == GetWorld() && Delta > 0.f && TickType != LEVELTICK_TimeOnly)
        UpdatePause(World->GetTimeSeconds(), Delta);
}

void UNanamiDefenseComponent::ReleasePause()
{
    if (PauseTick.IsValid())
    {
        FWorldDelegates::OnWorldPreActorTick.Remove(PauseTick);
        PauseTick.Reset();
    }
    if (PausedInstance != INDEX_NONE)
    {
        auto* Anim = IsValid(Player) && Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;
        if (auto* Instance = Anim ? Anim->GetMontageInstanceForID(PausedInstance) : nullptr)
        {
            if (FMath::IsNearlyEqual(Instance->GetPlayRate(), AppliedRate))
            {
                Instance->SetPlayRate(RateBeforePause);
                if (bContactPaused && Instance->IsActive()) Instance->SetPlaying(true);
            }
        }
        bContactPaused = false;
    }
    PausedInstance = INDEX_NONE;
    PausedAction = 0;
    OpeningEnd = -1.;
    HitClock = {};
}

void UNanamiDefenseComponent::UpdatePause(double Now, double Delta)
{
    // A single rate owner for all targets. Never multiply a contact stop by
    // the opening slow, and never restore an old rate onto a replacement clip.
    const int64 Action = Combat->GetActiveInstanceId();
    auto* Anim = Player->GetMesh()->GetAnimInstance();
    auto* Instance = Anim ? Anim->GetActiveMontageInstance() : nullptr;
    // Resolve partial end frames without rounding a 50 ms stop up to two
    // whole display frames at 30 fps. Matrix and contact never multiply.
    auto Clock = HitClock;
    if (OpeningEnd > 0.) Clock.Slow(OpeningEnd - .2, OpeningEnd, .1);
    const double Rate = Delta > UE_SMALL_NUMBER
        ? Clock.Seconds(Now - Delta, Now) / Delta : Clock.RateAt(Now);
    HitClock.DiscardThrough(Now);
    if (!Action || !Instance || (!Instance->IsPlaying() && !bContactPaused) ||
        (Rate >= 1. - UE_SMALL_NUMBER && Clock.RateAt(Now) >= 1.) ||
        (PausedInstance != INDEX_NONE && (PausedAction != Action || PausedInstance != Instance->GetInstanceID() ||
        !FMath::IsNearlyEqual(Instance->GetPlayRate(), AppliedRate))))
    {
        ReleasePause();
        return;
    }
    if (PausedInstance == INDEX_NONE)
    {
        // CharacterMovement can consume root motion before a normal component
        // tick. Set the rate before either that path or the mesh advances.
        PauseTick = FWorldDelegates::OnWorldPreActorTick.AddUObject(this, &ThisClass::BeforeMovement);
        RateBeforePause = Instance->GetPlayRate();
        PausedInstance = Instance->GetInstanceID();
        PausedAction = Action;
    }
    // Zero play rate leaves unconsumed substep time in UE. Pause the
    // instance instead so a fractional resume cannot replay frozen frames.
    const bool bFreeze = Rate <= UE_SMALL_NUMBER;
    if (bFreeze != bContactPaused)
    {
        Instance->SetPlaying(!bFreeze);
        bContactPaused = bFreeze;
    }
    AppliedRate = RateBeforePause * float(FMath::Clamp(Rate, 0., 1.));
    Instance->SetPlayRate(AppliedRate);
}

void UNanamiDefenseComponent::HitStop(float Rate, int32 Frames)
{
    if (PausedAction != Combat->GetActiveInstanceId()) ReleasePause();
    const double Now = GetWorld()->GetTimeSeconds();
    HitClock.Slow(Now, Now + Frames / 20., Rate);
    UpdatePause(Now);
}

void UNanamiDefenseComponent::ImpactPause()
{
    if (PausedAction != Combat->GetActiveInstanceId()) ReleasePause();
    const double Now = GetWorld()->GetTimeSeconds();
    SlowUntil = Now + .2;
    const FName Action = Combat->GetActiveActionId();
    if (!Combat->IsDodging() && Action != TEXT("Attack42") && Action != TEXT("YellowHold")) return;
    OpeningEnd = SlowUntil;
    UpdatePause(Now);
}

void UNanamiDefenseComponent::EnterMatrix()
{
    ImpactPause();
    MatrixUntil = SlowUntil + 3.;
    if (auto* Fx = Player->FindComponentByClass<UNanamiLocalVfxComponent>())
        Fx->PlayMatrix(FTransform(Player->GetActorQuat(), Player->GetCharacterMovement()->GetActorFeetLocation()));
    UE_LOG(LogTemp, Display, TEXT("DEFENSE matrix id=%lld slow=0.2/0.10 field=3.0/0.05 cooldown=%.2f"),
        Combat->GetActiveInstanceId(), Orbs->GetMatrixCooldown());
}

bool UNanamiDefenseComponent::AvoidContact(const AActor* Source)
{
    if (bDefeated) return true;
    const FName Action = Combat->GetActiveActionId();
    if (Action == TEXT("Attack51") || Action == TEXT("Attack52")) return true;
    if (!Combat->IsDodging()) return false;
    // Skill 130817/18/43/44: 100090 at start, 100094 clears it on frame 8 or on exit.
    const float Position = Motion->GetActionMontagePosition();
    if (Position < 0.f || Position >= .4f - UE_SMALL_NUMBER) return false;
    if (IsValid(Source) && Source != Player && DodgedInstance != Combat->GetActiveInstanceId())
    {
        DodgedInstance = Combat->GetActiveInstanceId();
        const bool bPerfect = Orbs->TryGrantMatrixPing();
        if (!bPerfect)
        {
            ImpactPause();
        }
        UE_LOG(LogTemp, Display, TEXT("DEFENSE dodge id=%lld time=%.4f perfect=%d"), DodgedInstance, Position, bPerfect);
    }
    return true;
}

void UNanamiDefenseComponent::Guarded(AActor* Source, bool bShockwave, int32 Added)
{
    // 64256–64261: only an unmarked external attacker creates the 4 m pulse.
    // Defer a marked enemy's detonation to its tick, outside its damage callback.
    AActor* Receiver = Source->IsA<AGardenerOpponent>() ? Source->GetOwner() : Source;
    auto* Target = Cast<ANanamiTrainingTarget>(Receiver);
    const bool bMark = !bShockwave && Target && Target->HasActiveMark();
    if (bMark) Target->QueueGuardDetonation();
    GuardPulseInstance = bShockwave || bMark ? 0 : Combat->GetActiveInstanceId();
    if (auto* Fx = Player->FindComponentByClass<UNanamiLocalVfxComponent>())
        Fx->PlayGuard(FTransform(Player->GetActorQuat(), Player->GetCharacterMovement()->GetActorFeetLocation()));
    UE_LOG(LogTemp, Display, TEXT("DEFENSE guard id=%lld source=%d added=%d crystals=%d"),
        Combat->GetActiveInstanceId(), bShockwave ? 13082404 : 0, Added, Orbs->GetOrbState().Stars);
}

void UNanamiDefenseComponent::RestoreWeapons()
{
    if (IsValid(Player) && Player->GetMesh())
        for (const FIntPoint& Slot : HiddenWeapons)
            Player->GetMesh()->ShowMaterialSection(Slot.X, INDEX_NONE, true, Slot.Y);
    HiddenWeapons.Reset();
}

void UNanamiDefenseComponent::EndLaunch()
{
    if (Launch == ELaunch::Air && IsValid(Player) && Player->GetCharacterMovement())
        Player->GetCharacterMovement()->GravityScale = GravityBeforeLaunch;
    Launch = ELaunch::None;
}

void UNanamiDefenseComponent::PlayLaunchStage(ELaunch Next)
{
    Launch = Next;
    const int32 Offset = Next == ELaunch::Air ? 0 : Next == ELaunch::Landing ? 1 : 2;
    auto* Sequence = LaunchClips[LaunchSet + Offset].Get();
    auto* Anim = Player->GetMesh()->GetAnimInstance();
    Reaction = Anim && Sequence ? Anim->PlaySlotAnimationAsDynamicMontage(Sequence,
        TEXT("DefaultSlot"), .055f, .10f, 1.f, 1) : nullptr;
    RecoverAt = GetWorld()->GetTimeSeconds() + (Sequence ? Sequence->GetPlayLength() : 0.f);
    UE_LOG(LogTemp, Display, TEXT("DEFENSE launch clip=%s valid=%d axe=%d z=%.2f"),
        *GetNameSafe(Sequence), !!Reaction, LaunchSet != 0, Player->GetActorLocation().Z);
}

void UNanamiDefenseComponent::PlayReaction(bool bDeath, bool bHeavy, float HitDuration, float Rise)
{
    EndLaunch();
    Combat->StartHitReaction();
    Player->ConsumeMovementInputVector();
    Player->GetCharacterMovement()->StopMovementImmediately();
    ReleasePause();
    const bool bAxe = Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe;
    auto* Anim = Player->GetMesh()->GetAnimInstance();
    if (Rise > 0.f && !bDeath)
    {
        // Let character movement sweep the real capsule, including ceilings and
        // the actual floor. Restore its gravity on landing, interruption or teardown.
        auto* Movement = Player->GetCharacterMovement();
        GravityBeforeLaunch = Movement->GravityScale;
        Movement->GravityScale = GardenerCombat::RiseGravity / FMath::Max(1.f, -GetWorld()->GetGravityZ());
        Movement->SetMovementMode(MOVE_Falling);
        Movement->Velocity.Z = Rise;
        LaunchSet = bAxe ? 3 : 0;
        PlayLaunchStage(ELaunch::Air);
        return;
    }
    UAnimSequence* Sequence = bDeath ? (bAxe ? AxeDeath.Get() : SwordDeath.Get()) :
        Clips[(bAxe ? 2 : 0) + (bHeavy ? 1 : 0)].Get();
    // Death has no equipment tracks. Hide only the previously visible weapon
    // sections, including the separate shield pieces bound to other sockets.
    if (bDeath)
    {
        auto* Mesh = Player->GetMesh();
        const auto* Asset = Mesh->GetSkeletalMeshAsset();
        const auto& Materials = Asset->GetMaterials();
        for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
        {
            const FString Name = GetNameSafe(Materials[Slot].MaterialInterface.Get());
            if (!Name.Contains(TEXT("E3Aegis")) && !Name.Contains(TEXT("E3Blade"))) continue;
            for (int32 LOD = 0; LOD < Asset->GetLODNum(); ++LOD)
            {
                if (!Mesh->IsMaterialSectionShown(Slot, LOD)) continue;
                Mesh->ShowMaterialSection(Slot, INDEX_NONE, false, LOD);
                HiddenWeapons.Emplace(Slot, LOD);
            }
        }
        UE_LOG(LogTemp, Display, TEXT("DEFENSE hidden weapon sections=%d"), HiddenWeapons.Num());
    }
    Reaction = Anim && Sequence ? Anim->PlaySlotAnimationAsDynamicMontage(Sequence,
        TEXT("DefaultSlot"), .055f, bDeath ? .08f : .13f, 1.f, 1) : nullptr;
    const float Seconds = bDeath && Sequence ? FMath::Clamp(Sequence->GetPlayLength(), 2.4f, 4.f) :
        HitDuration > 0.f ? HitDuration : (bHeavy ? .46f : .32f);
    RecoverAt = GetWorld()->GetTimeSeconds() + Seconds;
    UE_LOG(LogTemp, Display, TEXT("DEFENSE reaction clip=%s valid=%d time=%.2f"), *GetNameSafe(Sequence), !!Reaction, Seconds);
}

bool UNanamiDefenseComponent::HasReactionClip() const
{
    const auto* Anim = Player->GetMesh()->GetAnimInstance();
    return Anim && Reaction && Anim->Montage_IsPlaying(Reaction);
}

void UNanamiDefenseComponent::ReceiveImpact(float Lost, float PriorShield, AGardenerOpponent* Enemy, bool bArmored)
{
    const float Shield = Form->GetFormShield();
    // NormalMyself displays life actually lost. A shield-only or guarded contact never prints a zero.
    Feedback.Add(GetWorld()->GetTimeSeconds(), NanamiStrike::ERoll::NormalMyself, FMath::RoundToInt(Lost),
        Player->GetCharacterMovement()->GetActorFeetLocation() + FVector::UpVector * 100., false, true);
    // FightConfig.FightHurtPercent, ScreenEffect 100001. Shield absorption is not lost HP.
    if (Lost > 0.f && Lost >= .05f * Combat->GetMaxLife()) HurtAt = GetWorld()->GetTimeSeconds();
    const bool bBreak = PriorShield > 0.f && Shield <= 0.f;
    bDefeated = Combat->GetCurrentLife() <= 0.f;
    if (bDefeated)
    {
        SlowUntil = MatrixUntil = -1.;
        if (auto* Fx = Player->FindComponentByClass<UNanamiLocalVfxComponent>()) Fx->ResetFeedback(true);
    }
    const auto* Incoming = Enemy ? Enemy->IncomingBlow() : nullptr;
    if (Incoming) Enemy->ConfirmImpact();
    const bool bHeavy = bBreak || (Incoming ? Incoming->Type == 5 : Lost >= .25f * Combat->GetMaxLife());
    // Armour allows damage and shield breaks, but not stagger, push or launch.
    // A lethal hit always takes priority, even during a protected action.
    if (bDefeated || (Lost > 0.f && !bArmored && !Combat->IsActionLocked()))
    {
        PushSeconds = PushAge = 0.f;
        if (Incoming && !bDefeated)
        {
            PushDirection = (Player->GetActorLocation() - Enemy->GetActorLocation()).GetSafeNormal2D();
            PushSpeed = Incoming->Speed;
            PushAccel = Incoming->Accel;
            PushSeconds = Incoming->MoveSeconds;
        }
        PlayReaction(bDefeated, bHeavy, Incoming ? Incoming->Stun : 0.f,
            Incoming && Incoming->Type == 3 ? Incoming->Rise : 0.f);
    }
    UE_LOG(LogTemp, Display, TEXT("DEFENSE impact lost=%.2f absorbed=%.2f shield=%.2f broken=%d life=%.2f death=%d"),
        Lost, PriorShield - Shield, Shield, bBreak, Combat->GetCurrentLife(), bDefeated);
}

void UNanamiDefenseComponent::ResetPlayer()
{
    if (!bDefeated) return;
    if (auto* Anim = Player->GetMesh()->GetAnimInstance(); Anim && Reaction)
        Anim->Montage_Stop(.1f, Reaction);
    Reaction = nullptr;
    RestoreWeapons();
    bDefeated = false;
    Feedback.Clear();
    HurtAt = RecoverAt = SlowUntil = MatrixUntil = -1.;
    Combat->FinishHitReaction(true);
    if (auto* PC = Cast<ATrainingPlayerController>(Player->GetController())) PC->ResetOpponents();
    UE_LOG(LogTemp, Display, TEXT("DEFENSE restored life=%.2f"), Combat->GetCurrentLife());
}

void UNanamiDefenseComponent::TickComponent(float DeltaTime, ELevelTick Type, FActorComponentTickFunction* Fn)
{
    Super::TickComponent(DeltaTime, Type, Fn);
    const double Now = GetWorld()->GetTimeSeconds();
    Feedback.Expire(Now);
    if (PushAge < PushSeconds)
    {
        const auto At = [&](float Time) { return GardenerCombat::Travel(PushSpeed, PushAccel, PushSeconds, Time); };
        Player->AddActorWorldOffset(PushDirection * (At(PushAge + DeltaTime) - At(PushAge)), true);
        PushAge += DeltaTime;
    }
    if (Launch == ELaunch::Air)
    {
        auto* Movement = Player->GetCharacterMovement();
        if (Movement->IsFalling())
        {
            if (Movement->Velocity.Z <= 0.f)
                Movement->GravityScale = GardenerCombat::FallGravity / FMath::Max(1.f, -GetWorld()->GetGravityZ());
            return;
        }
        EndLaunch();
        PlayLaunchStage(ELaunch::Landing);
        return;
    }
    if (RecoverAt < 0. || Now < RecoverAt) return;
    if (Launch == ELaunch::Landing)
    {
        PlayLaunchStage(ELaunch::Rising);
        return;
    }
    EndLaunch();
    if (bDefeated) ResetPlayer();
    else
    {
        if (auto* Anim = Player->GetMesh()->GetAnimInstance(); Anim && Reaction)
            Anim->Montage_Stop(.12f, Reaction);
        Reaction = nullptr;
        RecoverAt = -1.;
        Combat->FinishHitReaction(false);
    }
}
