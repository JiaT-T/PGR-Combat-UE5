#include "Combat/NanamiFormComponent.h"

#include "Combat/CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "Motion/CombatMotionComponent.h"
#include "TimerManager.h"
#if !UE_BUILD_SHIPPING
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#endif

namespace
{
    constexpr float RequiredStarlight = 50.f;
    const FName SwordShieldForm(TEXT("SwordShield"));
    const FName ShieldAxeForm(TEXT("ShieldAxe"));
    constexpr float MaxStarlight = 100.f;
    constexpr int32 MaxOverload = 300;
    constexpr int32 HeavyThreshold = 100;
    const FName AxeHeavy(TEXT("Attack42"));
    // 经典 SkillKeyframe 130853–130856，Behavior1308 的 130860/61/62 资源变化。
    struct FAxeStep
    {
        FName Action;
        int32 Frame;
        int32 StarCost;
        int32 OverloadGain;
        int32 EnergyGain;
    };
    const FAxeStep AxeSteps[] = {
        {TEXT("Attack61"),  6, 10,  30,  4},
        {TEXT("Attack62"), 18, 25,  75,  8},
        {TEXT("Attack63"), 15, 30,  90, 10},
        {TEXT("Attack64"), 18, 35, 105, 12}
    };
    const FName SwordToAxe(TEXT("YellowSwordToAxe"));
    const FName AxeToSword(TEXT("YellowAxeToSword"));
    const FName YellowHold(TEXT("YellowHold"));
    const FName Separation(TEXT("Attack48"));
    const FName SwordUltimate(TEXT("Attack51"));
    const FName AxeUltimate(TEXT("Attack52"));
}

// 平时关闭组件 Tick，在焚冲和盾斧必杀期间跟踪收势。
UNanamiFormComponent::UNanamiFormComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

FName UNanamiFormComponent::GetCombatFormKey_Implementation() const
{
    return WeaponForm == ENanamiWeaponForm::ShieldAxe ? ShieldAxeForm : SwordShieldForm;
}

// 初始化角色资源，监听经播放组件确认过的动作实例。
void UNanamiFormComponent::BeginPlay()
{
    Super::BeginPlay();
    Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
    Motion = GetOwner()->FindComponentByClass<UCombatMotionComponent>();
    SetResources(InitialStarlight, 0, false);
    if (Combat)
    {
        Combat->OnActionChanged.AddUniqueDynamic(this, &ThisClass::OnActionChanged);
    }
}

// 离开关卡后，未到期的长按和旧动作都不再回调本组件。
void UNanamiFormComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    GetWorld()->GetTimerManager().ClearTimer(HoldTimer);
    GetWorld()->GetTimerManager().ClearTimer(EmblemGrantTimer);
    GetWorld()->GetTimerManager().ClearTimer(EmblemExpiryTimer);
    EndAxeStep();
    if (Combat)
    {
        Combat->OnActionChanged.RemoveDynamic(this, &ThisClass::OnActionChanged);
    }
    Super::EndPlay(Reason);
}

// 达到门槛即可点黄切盾斧，星芒不足时仅允许在配置的训练模式中练习切形。
bool UNanamiFormComponent::HasStarlightForSwordToAxe() const
{
    if (Starlight >= RequiredStarlight)
    {
        return true;
    }

    const UWorld* World = GetWorld();
    const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
    const UClass* TrainingMode = StarlightFreeTapTrainingMode.Get();
    return TrainingMode && GameState && GameState->GameModeClass.Get() == TrainingMode;
}

// Behavior1308 1015422 仅检查新起手，同一次焚冲的内部续段不走此入口。
bool UNanamiFormComponent::CanStartYellowHold() const
{
    return WeaponForm == ENanamiWeaponForm::SwordShield && Starlight >= RequiredStarlight;
}

// 红蓝二段和之后的资源来源共用同一份星芒存量。
void UNanamiFormComponent::AddStarlight(float Amount)
{
    if (FMath::IsFinite(Amount) && Amount > 0.f)
    {
        SetResources(Starlight + Amount, Overload, bOverloadCharged);
    }
}

// 扣除星芒并在归零时立即终止正在进行的焚冲攻击段。
void UNanamiFormComponent::ConsumeStarlight(float Amount)
{
    if (FMath::IsFinite(Amount) && Amount > 0.f)
    {
        SetResources(Starlight - Amount, Overload, bOverloadCharged);
        if (Starlight == 0.f)
        {
            RequestYellowExit();
        }
    }
}

void UNanamiFormComponent::SetResources(float NewStarlight, int32 NewOverload, bool bNewOverloadCharged)
{
    NewStarlight = FMath::Clamp(NewStarlight, 0.f, MaxStarlight);
    NewOverload = FMath::Clamp(NewOverload, 0, MaxOverload);
    if (Starlight != NewStarlight || Overload != NewOverload || bOverloadCharged != bNewOverloadCharged)
    {
        Starlight = NewStarlight;
        Overload = NewOverload;
        bOverloadCharged = bNewOverloadCharged;
        OnResourcesChanged.Broadcast();
    }
}

bool UNanamiFormComponent::CanStartAxeHeavy() const
{
    return WeaponForm == ENanamiWeaponForm::ShieldAxe
        && (Starlight >= HeavyThreshold || Overload >= HeavyThreshold);
}

bool UNanamiFormComponent::IsEnhancedAxeAction(int64 InstanceId) const
{
    return InstanceId != 0 && InstanceId == AxeInstanceId && bAxeQualified;
}

void UNanamiFormComponent::BeginAxeAction(FName ActionId, int64 InstanceId)
{
    if (WeaponForm != ENanamiWeaponForm::ShieldAxe)
    {
        return;
    }
    if (ActionId == AxeHeavy)
    {
        // The converted amount is for this cast, not credit for the next one.
        const float ConsumedOverload = Overload + Starlight;
        UE_LOG(LogTemp, Display, TEXT("Nanami heavy resource: Overload=%d Starlight=%.2f Effective=%.2f"),
            Overload, Starlight, ConsumedOverload);
        SetResources(0.f, 0, false);
        if (Combat) Combat->AddUltimateSP(30);
        return;
    }
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(AxeSteps); ++Index)
    {
        if (ActionId != AxeSteps[Index].Action || !Motion) continue;

        AxeInstanceId = InstanceId;
        PendingAxeStep = Index;
        bAxeQualified = Starlight >= AxeSteps[Index].StarCost;
        // 先推进实际蒙太奇，再读取标记，最后由战斗组件消费同帧的连段输入。
        if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
        {
            AddTickPrerequisiteComponent(Character->GetMesh());
        }
        Combat->AddTickPrerequisiteComponent(this);
        SetComponentTickEnabled(true);
        return;
    }
}

void UNanamiFormComponent::EndAxeStep()
{
    if (!AxeInstanceId) return;
    if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        RemoveTickPrerequisiteComponent(Character->GetMesh());
    }
    if (Combat) Combat->RemoveTickPrerequisiteComponent(this);
    AxeInstanceId = 0;
    PendingAxeStep = INDEX_NONE;
    bAxeQualified = false;
    if (!HoldInstanceId && !UltimateReturnInstanceId) SetComponentTickEnabled(false);
}

void UNanamiFormComponent::AdvanceAxeStep()
{
    if (PendingAxeStep == INDEX_NONE || !Combat || !Motion || Combat->GetActiveInstanceId() != AxeInstanceId) return;
    const FAxeStep& Step = AxeSteps[PendingAxeStep];
    if (Combat->GetActiveActionId() != Step.Action) return;
    bAxeQualified |= Starlight >= Step.StarCost;
    const float Position = Motion->GetActionMontagePosition();
    if (Position + UE_SMALL_NUMBER < Step.Frame / 20.f) return;

    // 先关闭本实例的支付机会，资源通知可能重入。强化资格保留到本段结束。
    PendingAxeStep = INDEX_NONE;
    SetComponentTickEnabled(false);
    if (!bAxeQualified || Starlight < Step.StarCost) return;
    UE_LOG(LogTemp, Verbose, TEXT("Nanami axe marker action=%s id=%lld frame=%d position=%.5f"),
        *Step.Action.ToString(), AxeInstanceId, Step.Frame, Position);
    const int32 NewOverload = Overload + Step.OverloadGain;
    SetResources(Starlight - Step.StarCost, NewOverload, bOverloadCharged || NewOverload >= HeavyThreshold);
    Combat->AddUltimateSP(Step.EnergyGain);
}

// 焚冲攻击段按时间耗星，盾斧必杀在普攻缓冲开启时回切剑盾。
void UNanamiFormComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (!Motion)
    {
        return;
    }

    if (PendingAxeStep != INDEX_NONE)
    {
        AdvanceAxeStep();
        return;
    }
    if (UltimateReturnInstanceId != 0)
    {
        if (Combat && Combat->GetActiveInstanceId() == UltimateReturnInstanceId
            && Motion->GetBasicFollowUpWindow() != ECombatChainWindow::Closed)
        {
            SetWeaponForm(ENanamiWeaponForm::SwordShield);
            SetComponentTickEnabled(false);
        }
        return;
    }
#if !UE_BUILD_SHIPPING
    if (bStudySourceHold)
    {
        StudyAdvanceHoldEconomy();
    }
    else
#endif
    if (Motion->IsBeforeActionSection(Motion->GetExitSection()))
    {
        ConsumeStarlight(StarlightDrainPerSecond * DeltaTime);
        return;
    }

    const FName Section = Motion->GetCurrentActionSection();
    if (IsYellowHoldExitSection(Section) && Combat && Combat->GetActiveInstanceId() == HoldInstanceId
        && Combat->GetActiveActionId() == YellowHold)
    {
        SetComponentTickEnabled(false);
        // 130828/130835 共用 Attack48。64615–64617 只在实际收势时消费 1808560。
        const bool bAward = Section == Separation && bSeparationRewardReady;
        if (bAward)
        {
            bSeparationRewardReady = false;
            Combat->AddUltimateSP(12); // 130862 L7
        }
        SetWeaponForm(ENanamiWeaponForm::SwordShield);
    }
}

// 校验当前焚冲实例并匹配其 Ability 指定的收势段。
#if !UE_BUILD_SHIPPING
void UNanamiFormComponent::StudyAdvanceHoldEconomy()
{
    if (!bStudySourceHold || bStudyExit || bStudySettling || !Combat || !Motion || HoldInstanceId == 0 || Combat->GetActiveInstanceId() != HoldInstanceId) return;
    auto* I = Motion->GetStudyPlaybackInstance();
    auto* Montage = I ? I->Montage.Get() : nullptr;
    if (!Montage) return;
    static const FName A44(TEXT("Attack44")), A46(TEXT("Attack46")), A47(TEXT("Attack47"));
    const int32 I44 = Montage->GetSectionIndex(A44), I46 = Montage->GetSectionIndex(A46), I47 = Montage->GetSectionIndex(A47);
    if (I44 == INDEX_NONE || I46 == INDEX_NONE || I47 == INDEX_NONE) return;
    float S44,E44,S46,E46,S47,E47;
    Montage->GetSectionStartAndEndTime(I44,S44,E44);
    Montage->GetSectionStartAndEndTime(I46,S46,E46);
    Montage->GetSectionStartAndEndTime(I47,S47,E47);
    float Pos = I->GetPosition();
    if (!bStudySkipped && I->GetCurrentSection()==A46 && Pos>=S46 && Pos<E46)
    {
        bStudySkipped = true;
        I->SetPosition(FMath::Min(Pos+0.3f,E47));
        UE_LOG(LogTemp,Display,TEXT("HOLD_STUDY_SKIP pos=%.5f advanced=%.5f"),Pos,I->GetPosition());
        Pos=I->GetPosition();
    }
    // Timing model inferred from authored phase lengths plus footage. First-pulse offset is not recovered native ticker code.
    const auto Count = [Pos](float Begin,float End)
    {
        const float Span=End-Begin;
        if (Span<=KINDA_SMALL_NUMBER || Pos<Begin) return 0;
        const float AuthoredFrame=30.f*FMath::Clamp((Pos-Begin)/Span,0.f,1.f);
        return FMath::Clamp(FMath::FloorToInt((AuthoredFrame+1.0001f)/3.f),0,10);
    };
    const int32 Due=Count(S44,E44)+Count(S47,E47);
    TGuardValue<bool> Guard(bStudySettling,true);
    while (StudyDebits<Due && !bStudyExit && Starlight>=5.f && Combat->GetActiveInstanceId()==HoldInstanceId)
    {
        ++StudyDebits;
        ConsumeStarlight(5.f);
        Combat->AddUltimateSP(3);
        UE_LOG(LogTemp,Display,TEXT("HOLD_STUDY_UNIT batch=%d pos=%.5f section=%s star=%.1f sp=%d id=%lld"),StudyDebits,Pos,*I->GetCurrentSection().ToString(),Starlight,Combat->GetUltimateSP(),HoldInstanceId);
    }
}
#endif

bool UNanamiFormComponent::IsYellowHoldExitSection(FName Section) const
{
    return HoldInstanceId != 0 && Motion && !Section.IsNone() && Section == Motion->GetExitSection();
}

bool UNanamiFormComponent::HandleCombatInput(ECombatCommand Command, ECombatInputPhase Phase, const FVector&)
{
    if (Command != ECombatCommand::YellowOrb)
    {
        return false;
    }
    switch (Phase)
    {
    case ECombatInputPhase::Pressed:
        PressYellow();
        return true;
    case ECombatInputPhase::Released:
        ReleaseYellow();
        return true;
    case ECombatInputPhase::Canceled:
        CancelYellow();
        return true;
    default:
        return false;
    }
}

// 每次真正的按下只建立一个计时器，收刀期间忽略新的手势。
void UNanamiFormComponent::PressYellow()
{
    if (!Combat || Combat->IsActionLocked() || bYellowPressed || HoldInstanceId != 0)
    {
        return;
    }
    bYellowPressed = true;
    YellowPressedAt = GetWorld()->GetTimeSeconds();
    bHoldThresholdReached = false;
    GetWorld()->GetTimerManager().SetTimer(HoldTimer, this, &ThisClass::OnHoldThreshold, HoldThresholdSeconds, false);
}

// 一旦识别为长按，本次松手便不再产生短按，即使本轮因形态或资源被拒绝。
void UNanamiFormComponent::OnHoldThreshold()
{
    if (bYellowPressed && !bHoldThresholdReached && Combat)
    {
        bHoldThresholdReached = true;
        Combat->SubmitInput(ECombatCommand::YellowOrb, ECombatInputPhase::Held);
    }
}

// 阈值前松手发动切形，阈值后松手仅使当前焚冲收刀。
void UNanamiFormComponent::ReleaseYellow()
{
    if (!bYellowPressed)
    {
        return;
    }
    if (!bHoldThresholdReached && GetWorld()->GetTimeSeconds() - YellowPressedAt >= HoldThresholdSeconds)
    {
        OnHoldThreshold();
    }
    bYellowPressed = false;
    GetWorld()->GetTimerManager().ClearTimer(HoldTimer);
    if (bHoldThresholdReached)
    {
        RequestYellowExit();
    }
    else if (Combat)
    {
        Combat->SubmitInput(ECombatCommand::YellowOrb, ECombatInputPhase::Released);
    }
}

// 映射移除或失去控制权时丢弃手势，不产生切形短按。
void UNanamiFormComponent::CancelYellow()
{
    bYellowPressed = false;
    GetWorld()->GetTimerManager().ClearTimer(HoldTimer);
    if (Combat)
    {
        Combat->SubmitInput(ECombatCommand::YellowOrb, ECombatInputPhase::Canceled);
    }
    RequestYellowExit();
}

// 仅从仍属本轮的攻击区间跳转，收刀期间重复松手或耗尽不重播。
void UNanamiFormComponent::RequestYellowExit()
{
#if !UE_BUILD_SHIPPING
    if (bStudySourceHold && !bStudyExit)
    {
        StudyAdvanceHoldEconomy();
        bStudyExit = true;
    }
#endif
    if (Combat)
    {
        Combat->CancelBufferedYellowHold();
    }
    if (HoldInstanceId != 0 && Combat && Combat->GetActiveInstanceId() == HoldInstanceId && Motion)
    {
        Motion->JumpForwardToActionSection(Motion->GetExitSection());
    }
}

// 同步切形、焚冲和盾斧必杀的已确认实例，并在对应实例退出时收回武器。
void UNanamiFormComponent::OnActionChanged(FName ActionId, int64 InstanceId, ECombatActionEvent Event)
{
    if (Event == ECombatActionEvent::Started)
    {
        if (!Combat || InstanceId <= LastStartedInstanceId || Combat->GetActiveInstanceId() != InstanceId)
        {
            return;
        }
        // 广播可能重入；先认领实例，再写资源或发送资源变更通知。
        LastStartedInstanceId = InstanceId;
        // 必杀 CastMagic 190800 重新授予一层。按键、拒绝和重新接管均不重置。
        if (ActionId == SwordUltimate || ActionId == AxeUltimate)
        {
            bSeparationRewardReady = true;
        }
        BeginAxeAction(ActionId, InstanceId);
        if (ActionId == AxeUltimate)
        {
            UltimateReturnInstanceId = InstanceId;
            SetComponentTickEnabled(true);
        }
        else if (ActionId == YellowHold)
        {
            HoldInstanceId = InstanceId;
            // 1015784 在起手成功后分流。已有徽记直接刷新，否则等待 130815 的 EndMagic。
            if (bHasBlazingEmblem)
            {
                GrantOrRefreshBlazingEmblem();
            }
            else
            {
                GetWorld()->GetTimerManager().SetTimer(EmblemGrantTimer, this, &ThisClass::GrantOrRefreshBlazingEmblem, .05f, false);
            }
#if !UE_BUILD_SHIPPING
            int32 StudyFightEvent = 0;
            FParse::Value(FCommandLine::Get(),TEXT("PGRStudyFightEvent="),StudyFightEvent);
            const bool bRequestedStudy = FParse::Param(FCommandLine::Get(),TEXT("PGRStudyYellowEconomy"));
            bStudySourceHold = bRequestedStudy && StudyFightEvent==0 && Starlight>=5.f && FMath::IsNearlyEqual(FMath::Fmod(Starlight,5.f),0.f);
            if (bRequestedStudy && !bStudySourceHold)
                UE_LOG(LogTemp,Display,TEXT("HOLD_STUDY_DECLINED event=%d star=%.2f; current project baseline only, not original event simulation"),StudyFightEvent,Starlight);
            bStudyExit=false; bStudySkipped=false; bStudySettling=false; StudyDebits=0;
            if (bStudySourceHold) UE_LOG(LogTemp,Display,TEXT("HOLD_STUDY_START star=%.1f sp=%d id=%lld"),Starlight,Combat->GetUltimateSP(),HoldInstanceId);
#endif
            SetComponentTickEnabled(true);
            SetWeaponForm(ENanamiWeaponForm::ShieldAxe);
        }
        else if (ActionId == SwordToAxe || ActionId == AxeToSword)
        {
            // OnSkill 130816 / 130812 → 64570，只在点黄成功时移除，Attack48 回剑不移除。
            ClearBlazingEmblem();
            SetWeaponForm(ActionId == SwordToAxe ? ENanamiWeaponForm::ShieldAxe : ENanamiWeaponForm::SwordShield);
        }
    }
    else if (AxeInstanceId != 0 && InstanceId == AxeInstanceId && Event != ECombatActionEvent::Rejected)
    {
        EndAxeStep();
    }
    else if (ActionId == AxeUltimate && UltimateReturnInstanceId != 0 && InstanceId == UltimateReturnInstanceId
        && Event != ECombatActionEvent::Rejected)
    {
        UltimateReturnInstanceId = 0;
        SetWeaponForm(ENanamiWeaponForm::SwordShield);
        SetComponentTickEnabled(false);
    }
    else if (ActionId == YellowHold && HoldInstanceId != 0 && InstanceId == HoldInstanceId
        && Event != ECombatActionEvent::Rejected)
    {
        HoldInstanceId = 0;
#if !UE_BUILD_SHIPPING
        bStudySourceHold=false; bStudyExit=true;
#endif
        SetComponentTickEnabled(false);
        SetWeaponForm(ENanamiWeaponForm::SwordShield);
    }
}

void UNanamiFormComponent::GrantOrRefreshBlazingEmblem()
{
    // Buff 130843 Limit=1，1015789 只重置该层剩余时间。
    GetWorld()->GetTimerManager().SetTimer(EmblemExpiryTimer, this, &ThisClass::ClearBlazingEmblem, 10.f, false);
    UE_LOG(LogTemp, Verbose, TEXT("Nanami emblem %s hold=%lld time=%.4f"),
        bHasBlazingEmblem ? TEXT("refresh") : TEXT("grant"), HoldInstanceId, GetWorld()->GetTimeSeconds());
    if (!bHasBlazingEmblem)
    {
        bHasBlazingEmblem = true;
        OnBlazingEmblemChanged.Broadcast();
    }
}

void UNanamiFormComponent::ClearBlazingEmblem()
{
    GetWorld()->GetTimerManager().ClearTimer(EmblemGrantTimer);
    if (!bHasBlazingEmblem) return;
    GetWorld()->GetTimerManager().ClearTimer(EmblemExpiryTimer);
    bHasBlazingEmblem = false;
    UE_LOG(LogTemp, Verbose, TEXT("Nanami emblem clear action=%s time=%.4f"),
        *Combat->GetActiveActionId().ToString(), GetWorld()->GetTimeSeconds());
    OnBlazingEmblemChanged.Broadcast();
}

// 武器和界面从同一份已生效的形态更新。
void UNanamiFormComponent::SetWeaponForm(ENanamiWeaponForm NewForm)
{
    if (WeaponForm != NewForm)
    {
        WeaponForm = NewForm;
        OnWeaponFormChanged.Broadcast(NewForm);
    }
}
