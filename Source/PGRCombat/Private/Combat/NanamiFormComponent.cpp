#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiResourceRules.h"
#include "Combat/NanamiProfile.h"

#include "Combat/CombatComponent.h"
#include "Combat/NanamiActionAudio.h"
#include "Combat/NanamiOrbComponent.h"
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
    const FName HoldFirst(TEXT("Attack44"));
    const FName HoldWindup(TEXT("Attack46"));
    const FName HoldSecond(TEXT("Attack47"));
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
    ActionSounds = NanamiActionAudio::Prepare(*GetOwner());
    Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
    Motion = GetOwner()->FindComponentByClass<UCombatMotionComponent>();
#if !UE_BUILD_SHIPPING
    bUseTrainingPreset = FParse::Param(FCommandLine::Get(), TEXT("NanamiTrainingPreset"));
    bWeapon512326 = FParse::Param(FCommandLine::Get(), TEXT("NanamiWeapon512326"));
    FString Preset;
    if (FParse::Value(FCommandLine::Get(), TEXT("NanamiRank="), Preset))
    {
        if (Preset.Equals(TEXT("S"), ESearchCase::IgnoreCase)) Rank = ENanamiRank::S;
        if (Preset.Equals(TEXT("SS"), ESearchCase::IgnoreCase)) Rank = ENanamiRank::SS;
        if (Preset.Equals(TEXT("SSS"), ESearchCase::IgnoreCase)) Rank = ENanamiRank::SSS;
    }
    if (Combat)
        Combat->InitializeTrainingLife(float(NanamiStrike::FTrainingProfile::FromOptions(Rank).PlayerLife));
#endif
    SetResources(bUseTrainingPreset ? InitialStarlight : 0.f, 0, false);
    UE_LOG(LogTemp, Display, TEXT("Nanami entry rank=%s star=%.1f training=%d"),
        *StaticEnum<ENanamiRank>()->GetNameStringByValue(static_cast<int64>(Rank)), Starlight, bUseTrainingPreset);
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
    EndMarkerTracking();
    if (Combat)
    {
        Combat->OnActionChanged.RemoveDynamic(this, &ThisClass::OnActionChanged);
    }
    ActionSounds.Reset();
    Super::EndPlay(Reason);
}

// 达到门槛即可点黄切盾斧，星芒不足时仅允许在配置的训练模式中练习切形。
bool UNanamiFormComponent::HasStarlightForSwordToAxe() const
{
    if (Starlight >= RequiredStarlight)
    {
        return true;
    }

    if (!bUseTrainingPreset) return false;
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
FName UNanamiFormComponent::GetYellowEntrySection() const
{
    // 1015372–76, 1015773/79: exactly half starts skill 130833 at frame zero.
    return Starlight > MaxStarlight * .5f ? NAME_None : HoldWindup;
}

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

// Behavior 180800, 64618–64630. Only the axe dodges (130843/44) retain a
// combo. 190856 marks the last eligible step independently of its resource cost.
void UNanamiFormComponent::RecordDodgeBranch(FName Previous, float Position)
{
    if (WeaponForm != ENanamiWeaponForm::ShieldAxe) return;
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now >= DodgeFollowUpEnd) DodgeFollowUp = NAME_None;
    constexpr int32 ResumeFrames[] = {5, 17, 14, 17};
    static_assert(UE_ARRAY_COUNT(ResumeFrames) == UE_ARRAY_COUNT(AxeSteps));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(AxeSteps); ++Index)
    {
        if (Previous != AxeSteps[Index].Action) continue;
        const bool bPassed = Position * 20.f + UE_KINDA_SMALL_NUMBER >= ResumeFrames[Index];
        DodgeFollowUp = AxeSteps[(Index + int32(bPassed)) % UE_ARRAY_COUNT(AxeSteps)].Action;
        break;
    }
    DodgeFollowUpEnd = Now + 2.; // 190853, refreshed on the second dodge
}

FName UNanamiFormComponent::GetAxeDodgeFollowUp() const
{
    return WeaponForm == ENanamiWeaponForm::ShieldAxe && GetWorld() &&
        GetWorld()->GetTimeSeconds() < DodgeFollowUpEnd ? DodgeFollowUp : NAME_None;
}

void UNanamiFormComponent::BeginAxeAction(FName ActionId, int64 InstanceId)
{
    if (WeaponForm != ENanamiWeaponForm::ShieldAxe)
    {
        return;
    }
    if (ActionId == AxeHeavy)
    {
        // OnSkill 64578–64594 先合并，76 上限 300，超额不带入下次崩殛。
        HeavyInstanceId = InstanceId;
        bHeavyFullStar = HasSS() && Starlight >= MaxStarlight;
        bHeavySettled = false;
        HeavySpent = 0;
        const int32 Converted = Overload + FMath::FloorToInt(Starlight) + (bHeavyFullStar ? 50 : 0);
        PendingAxeUltimateStacks = 0;
        BeginMarkerTracking();
        SetResources(0.f, Converted, false);
        Combat->AddUltimateSP(30);
        if (auto* Orbs = GetOwner()->FindComponentByClass<UNanamiOrbComponent>()) Orbs->TryGrantMatrixPing();
        UE_LOG(LogTemp, Display, TEXT("Nanami heavy id=%lld converted=%d capped=%d full=%d"),
            InstanceId, Converted, Overload, bHeavyFullStar);
        return;
    }
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(AxeSteps); ++Index)
    {
        if (ActionId != AxeSteps[Index].Action || !Motion) continue;

        AxeInstanceId = InstanceId;
        PendingAxeStep = Index;
        bAxeQualified = Starlight >= AxeSteps[Index].StarCost;
        BeginMarkerTracking();
        return;
    }
}

void UNanamiFormComponent::BeginMarkerTracking()
{
    // 先推进实际蒙太奇，再结算标记，最后处理同帧的连段缓存。
    if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        AddTickPrerequisiteComponent(Character->GetMesh());
    }
    Combat->AddTickPrerequisiteComponent(this);
    SetComponentTickEnabled(true);
}

void UNanamiFormComponent::EndMarkerTracking()
{
    SetComponentTickEnabled(false);
    if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        RemoveTickPrerequisiteComponent(Character->GetMesh());
    }
    if (Combat) Combat->RemoveTickPrerequisiteComponent(this);
}

void UNanamiFormComponent::EndAxeStep()
{
    EndMarkerTracking();
    AxeInstanceId = 0;
    PendingAxeStep = INDEX_NONE;
    bAxeQualified = false;
}

void UNanamiFormComponent::SettleHeavy()
{
    if (bHeavySettled) return;
    bHeavySettled = true;
    HeavySpent = Overload;
    // 1308390 取两份值，分别用于本次伤害和下次万兆碎星斩，后一次崩殛覆盖。
    PendingAxeUltimateStacks = HasSSS() ? HeavySpent / 75 : 0;
    SetResources(0.f, 0, false);
    UE_LOG(LogTemp, Display, TEXT("Nanami heavy id=%lld spent=%d bonus=%d nextStacks=%d"),
        HeavyInstanceId, HeavySpent, GetResourceBonusPercent(HeavyInstanceId), PendingAxeUltimateStacks);
}

void UNanamiFormComponent::OnDamageLanded(int64 InstanceId, int32 Magic)
{
    // 64631/64680: only the first qualifying contact spends 180855.
    if (InstanceId && InstanceId == HoldInstanceId && bSeparated && bEnhancedSeparation &&
        (Magic == 130892 || Magic == 130899))
        bSeparationDamageReady = bEnhancedSeparation = false;
}

int32 UNanamiFormComponent::GetResourceBonusPercent(int64 InstanceId, int32 BurnStacks) const
{
    if (!InstanceId || !Combat || Combat->GetActiveInstanceId() != InstanceId) return 0;
    if (InstanceId == HeavyInstanceId && bHeavySettled)
        return 3 * (HeavySpent / 15) + (bHeavyFullStar ? 50 : 0) + (HasSSS() ? 100 : 0);
    if (InstanceId == HoldInstanceId)
    {
        if (bSeparated) return (bEnhancedSeparation ? 10 * HoldUnits : 0) + (HasSSS() ? 60 : 0);
        return HasSS() ? 110 : 0;
    }
    if (HasSS())
    {
        const FName Action = Combat->GetActiveActionId();
        if (Action == SwordToAxe || Action == TEXT("Attack12") || Action == TEXT("Attack22")) return 60;
        if (IsEnhancedAxeAction(InstanceId)) return 100; // 仅流光追加段，普通命中不取此倍率。
    }
    if (InstanceId == UltimateInstanceId)
    {
        if (UltimateSkillId == 130836) return 25 * CastAxeUltimateStacks;
        if (UltimateSkillId == 130839 && HasSSS()) return 16 * FMath::Clamp(BurnStacks / 5, 0, 4);
    }
    return 0;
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
    const bool bBonus = HasSSS() && bFirstEnhancedFourth && Step.Action == TEXT("Attack64");
    if (bBonus) bFirstEnhancedFourth = false;
    Combat->AddUltimateSP(Step.EnergyGain + (bBonus ? 16 : 0));
}

// 统一使用活动蒙太奇的游标。暂停、变速或同帧跨过多个标记时均按实际进度结算。
void UNanamiFormComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (!Motion || !Combat) return;
    const int64 Active = Combat->GetActiveInstanceId();
    if (PendingAxeStep != INDEX_NONE)
    {
        AdvanceAxeStep();
    }
    else if (HeavyInstanceId && Active == HeavyInstanceId)
    {
        if (Motion->GetActionMontagePosition() + UE_SMALL_NUMBER >= 15.f / 20.f)
        {
            SetComponentTickEnabled(false);
            SettleHeavy();
        }
    }
    else if (UltimateInstanceId && Active == UltimateInstanceId)
    {
        const bool bAxe = UltimateSkillId == 130836;
        // 190802 restores HUD controls and 130816 clears 130843. The weapon is
        // spawned separately by 190801 (FinalMagicIds) at the skill's CastTime.
        const double Position = Motion->GetActionMontagePosition();
        const int64 Frame = NanamiResources::Frame(Position);
        if (Frame >= (bAxe ? 91 : 125) && bHasBlazingEmblem) ClearBlazingEmblem();
        if (!bUltimateEffectApplied && Frame >= (bAxe ? 100 : 132))
            FinishUltimateEffect(FMath::Clamp(Position - (bAxe ? 5. : 6.6), 0., double(DeltaTime)));
        if (bAxe && Motion->GetBasicFollowUpWindow() != ECombatChainWindow::Closed)
            SetWeaponForm(ENanamiWeaponForm::SwordShield);
        if (bUltimateEffectApplied && (!bAxe || WeaponForm == ENanamiWeaponForm::SwordShield))
            SetComponentTickEnabled(false);
    }
    else if (HoldInstanceId && Active == HoldInstanceId)
    {
        AdvanceHold();
        SettleSeparation();
    }
}

void UNanamiFormComponent::AdvanceHold()
{
    if (bExitRequested || bAdvancingHold || !HoldInstanceId || !Combat || !Motion ||
        Combat->GetActiveInstanceId() != HoldInstanceId) return;
    TGuardValue<bool> Guard(bAdvancingHold, true);
    // Only the transition from 130832 skips six frames of 130833.
    if (!bSkippedWindup && Motion->GetCurrentActionSection() == HoldWindup)
        bSkippedWindup = Motion->AdvanceWithinActionSection(HoldWindup, 6.f / 20.f);

    // 1015852–1015862: releasing during a windup waits for the matching rush.
    // Leave on its first frame, before any new fuel or damage is due.
    if (bReleasePending && (Motion->GetCurrentActionSection() == HoldFirst || Motion->GetCurrentActionSection() == HoldSecond))
    {
        RequestYellowExit();
        return;
    }
    const float Position = Motion->GetActionMontagePosition();
    const auto UnitsDue = [this, Position](FName Section)
    {
        float Start, End;
        if (!Motion->GetActionSectionRange(Section, Start, End) || Position < Start) return 0;
        // 130831/130834 每段 30 逻辑帧。第 2、5、…、29 帧是录像与行为间隔推定的相位。
        const float Frame = 30.f * FMath::Clamp((Position - Start) / (End - Start), 0.f, 1.f);
        return NanamiResources::FuelUnits(FMath::FloorToInt(Frame + UE_KINDA_SMALL_NUMBER));
    };
    const int32 Due = (bShortHold ? 0 : UnitsDue(HoldFirst)) + UnitsDue(HoldSecond);
    while (HoldUnits < Due && !bExitRequested && HoldInstanceId && Combat->GetActiveInstanceId() == HoldInstanceId)
    {
        if (Starlight < 5.f)
        {
            RequestYellowExit();
            break;
        }
        ++HoldUnits;
        SetResources(Starlight - 5.f, Overload, bOverloadCharged);
        Combat->AddUltimateSP(3);
        OnHoldUnitPaid.Broadcast(); // 1015815 / 13083103 is independent of the 15 damage contacts.
        UE_LOG(LogTemp, Verbose, TEXT("Nanami hold id=%lld unit=%d pos=%.4f star=%.1f sp=%d"),
            HoldInstanceId, HoldUnits, Position, Starlight, Combat->GetUltimateSP());
        if (Starlight <= 0.f || HoldUnits >= 20) RequestYellowExit();
    }
}

void UNanamiFormComponent::SettleSeparation()
{
    if (!HoldInstanceId || bSeparated || !Combat || !Motion || Combat->GetActiveInstanceId() != HoldInstanceId
        || Motion->GetCurrentActionSection() != Separation || Motion->GetExitSection() != Separation) return;
    bSeparated = true;
    bExitRequested = true;
    // 130828 and 130835 both use Attack48. CastTime decides normal recovery;
    // 1015894 / 1015892 separately allow the ultimate from frames 10 / 14.
    Motion->SetExitWindows(bFirstSeparation ? .5f : 1.3f, bFirstSeparation ? .5f : .7f);
    SetComponentTickEnabled(false);
    // 收势奖励 180856 与首次切形 180854 互不消费。只在实际进入 Attack48 时结算。
    bEnhancedSeparation = bSeparationDamageReady && HoldUnits > 0;
    if (bSeparationRewardReady)
    {
        bSeparationRewardReady = false;
        Combat->AddUltimateSP(12);
    }
    if (auto* Orbs = GetOwner()->FindComponentByClass<UNanamiOrbComponent>()) Orbs->TryGrantMatrixPing();
    SetWeaponForm(ENanamiWeaponForm::SwordShield);
    UE_LOG(LogTemp, Display, TEXT("Nanami separation id=%lld units=%d star=%.1f sp=%d enhanced=%d bonus=%d"),
        HoldInstanceId, HoldUnits, Starlight, Combat->GetUltimateSP(), bEnhancedSeparation, GetResourceBonusPercent(HoldInstanceId));
}

bool UNanamiFormComponent::HasEmberEmblem() const
{
    return GetWorld() && GetWorld()->GetTimeSeconds() < EmberExpiresAt;
}

float UNanamiFormComponent::UltimateCloseUpEnd(FName Action)
{
    return Action == TEXT("Attack51") ? 6.13f : Action == TEXT("Attack52") ? 4.55f : 0.f;
}

bool UNanamiFormComponent::IsInUltimateCloseUp() const
{
    if (!Combat || !Motion || !Combat->GetActiveInstanceId()) return false;
    const float End = UltimateCloseUpEnd(Combat->GetActiveActionId());
    if (End <= 0.f) return false;
    const float Time = Motion->GetActionMontagePosition();
    return Time >= 0.f && Time < End;
}

bool UNanamiFormComponent::HasUltimateField() const
{
    return GetWorld() && GetWorld()->GetTimeSeconds() < FieldExpiresAt;
}

void UNanamiFormComponent::FinishUltimateEffect(double Overshoot)
{
    if (bUltimateEffectApplied || !UltimateInstanceId) return;
    bUltimateEffectApplied = true;
    const double Now = GetWorld()->GetTimeSeconds() - Overshoot;
    FieldCast = UltimateInstanceId;
    FieldCenter = GetOwner()->GetActorLocation();
    FieldExpiresAt = Now + 12.0;
    bBurningField = UltimateSkillId == 130839;
    if (bBurningField) EmberExpiresAt = Now + 15.0; // 130844 焰烬徽记。它不决定下次必杀的分支。
    ClearBlazingEmblem();
    OnUltimateFieldChanged.Broadcast();
    UE_LOG(LogTemp, Display, TEXT("Nanami field id=%lld skill=%d burn=%d ember=%d"),
        UltimateInstanceId, UltimateSkillId, bBurningField, HasEmberEmblem());
}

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
void UNanamiFormComponent::PressYellow(bool bFromHud)
{
    if (!Combat || Combat->IsReacting() || !Combat->CanQueueSignalOrb() || bYellowPressed || (HoldInstanceId && !bSeparated))
    {
        return;
    }
    bYellowPressed = true;
    bYellowFromHud = bFromHud;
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
void UNanamiFormComponent::ReleaseYellow(bool bFromHud)
{
    if (!bYellowPressed || bYellowFromHud != bFromHud)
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
    if (Combat)
    {
        Combat->CancelBufferedYellowHold();
    }
    if (bExitRequested || !HoldInstanceId || !Combat || !Motion || Combat->GetActiveInstanceId() != HoldInstanceId) return;
    // 跳段前只补到松手时的游标，避免把 Jump 到 Attack48 误当作完整播完两段。
    AdvanceHold();
    if (bExitRequested || Combat->GetActiveInstanceId() != HoldInstanceId) return;
    const FName Section = Motion->GetCurrentActionSection();
    if (Section != HoldFirst && Section != HoldSecond && Section != Separation)
    {
        bReleasePending = true;
        return;
    }
    bReleasePending = false;
    bFirstSeparation = Section == HoldFirst;
    bExitRequested = Motion->JumpForwardToActionSection(Motion->GetExitSection());
    SettleSeparation();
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
        if (!Combat->IsDodging()) DodgeFollowUp = NAME_None;
        if (ActionId == SwordUltimate || ActionId == AxeUltimate)
        {
            UltimateInstanceId = InstanceId;
            UltimateSkillId = ActionId == AxeUltimate ? 130836 : (HasBlazingEmblem() ? 130839 : 130837);
            bUltimateEffectApplied = false;
            CastAxeUltimateStacks = ActionId == AxeUltimate ? PendingAxeUltimateStacks : 0;
            PendingAxeUltimateStacks = 0;
            // 190800 恢复下次分离资格。180858 的 100 星芒只在本次入场首次成功必杀时结算。
            bSeparationDamageReady = bSeparationRewardReady = true;
            if (auto* Orbs = GetOwner()->FindComponentByClass<UNanamiOrbComponent>())
            {
                Orbs->RefreshMatrixPing();
                if (bWeapon512326) Orbs->GrantWeaponUltimateBalls();
            }
            BeginMarkerTracking();
            if (HasSSS() && bFirstUltimate)
            {
                bFirstUltimate = false;
                AddStarlight(100.f);
            }
            UE_LOG(LogTemp, Display, TEXT("Nanami ultimate id=%lld skill=%d star=%.1f stacks=%d"),
                InstanceId, UltimateSkillId, Starlight, CastAxeUltimateStacks);
        }
        else if (ActionId == YellowHold)
        {
            HoldInstanceId = InstanceId;
            bFirstSeparation = bReleasePending = false;
            bExitRequested = bSeparated = bEnhancedSeparation = false;
            bSkippedWindup = bShortHold = Motion && Motion->GetCurrentActionSection() == HoldWindup;
            HoldUnits = 0;
            const bool bRefresh = HasBlazingEmblem();
            if (!bRefresh) ClearBlazingEmblem();
            // 130815 adds 130843 after one frame. 1015789 refreshes it immediately.
            EmblemExpiresAt = GetWorld()->GetTimeSeconds() + (bRefresh ? 10. : 10.05);
            if (bRefresh) GrantOrRefreshBlazingEmblem();
            else GetWorld()->GetTimerManager().SetTimer(EmblemGrantTimer, this, &ThisClass::GrantOrRefreshBlazingEmblem, .05f, false);
            BeginMarkerTracking();
            CommitFirstSwitch();
            SetWeaponForm(ENanamiWeaponForm::ShieldAxe);
        }
        else if (ActionId == SwordToAxe || ActionId == AxeToSword)
        {
            // OnSkill 130816 / 130812 → 64570。分离回剑不走这里。
            ClearBlazingEmblem();
            if (ActionId == SwordToAxe) CommitFirstSwitch();
            SetWeaponForm(ActionId == SwordToAxe ? ENanamiWeaponForm::ShieldAxe : ENanamiWeaponForm::SwordShield);
        }
        else
        {
            BeginAxeAction(ActionId, InstanceId);
        }
        return;
    }
    if (!InstanceId || Event == ECombatActionEvent::Rejected) return;
    if (InstanceId == AxeInstanceId)
    {
        EndAxeStep();
    }
    else if (InstanceId == HeavyInstanceId)
    {
        EndMarkerTracking();
        if (!bHeavySettled && Event == ECombatActionEvent::Completed) SettleHeavy();
        HeavyInstanceId = 0;
    }
    else if (InstanceId == UltimateInstanceId)
    {
        EndMarkerTracking();
        if (Event == ECombatActionEvent::Completed) FinishUltimateEffect();
        UltimateInstanceId = 0;
        UltimateSkillId = 0;
        CastAxeUltimateStacks = 0;
        if (ActionId == AxeUltimate) SetWeaponForm(ENanamiWeaponForm::SwordShield);
    }
    else if (InstanceId == HoldInstanceId)
    {
        EndMarkerTracking();
        HoldInstanceId = 0;
        bExitRequested = true;
        SetWeaponForm(ENanamiWeaponForm::SwordShield);
    }
}

void UNanamiFormComponent::ResetTrainingForm()
{
    GetWorld()->GetTimerManager().ClearTimer(EmblemGrantTimer);
    GetWorld()->GetTimerManager().ClearTimer(EmblemExpiryTimer);
    ClearBlazingEmblem();
    FieldCast = 0;
    FieldExpiresAt = EmberExpiresAt = 0.;
    OnUltimateFieldChanged.Broadcast();
    DodgeFollowUp = NAME_None;
    bBurningField = bHeavySettled = bHeavyFullStar = bEnhancedSeparation = false;
    HeavySpent = HoldUnits = PendingAxeUltimateStacks = CastAxeUltimateStacks = UltimateSkillId = 0;
    bFirstSwitch = bFirstUltimate = bFirstEnhancedFourth = bSeparationDamageReady = bSeparationRewardReady = true;
    SetWeaponForm(ENanamiWeaponForm::SwordShield);
    SetResources(bUseTrainingPreset ? InitialStarlight : 0.f, 0, false);
}

void UNanamiFormComponent::CommitFirstSwitch()
{
    if (!HasSS() || !bFirstSwitch) return;
    bFirstSwitch = false;
    Combat->AddUltimateSP(15);
}

float UNanamiFormComponent::AbsorbFormDamage(float Damage)
{
    if (FormShield <= 0.f || Damage <= 0.f) return Damage;
    const float Absorbed = FMath::Min(FormShield, Damage);
    FormShield -= Absorbed;
    OnResourcesChanged.Broadcast();
    return Damage - Absorbed;
}

bool UNanamiFormComponent::HasBlazingEmblem() const
{
    return bHasBlazingEmblem && GetWorld() && GetWorld()->GetTimeSeconds() < EmblemExpiresAt;
}

float UNanamiFormComponent::GetBlazingFraction() const
{
    if (!bHasBlazingEmblem || !GetWorld()) return 0.f;
    return float(FMath::Clamp((EmblemExpiresAt - GetWorld()->GetTimeSeconds()) / 10., 0., 1.));
}

void UNanamiFormComponent::GrantOrRefreshBlazingEmblem()
{
    // Buff 130843 Limit=1，1015789 只重置该层剩余时间。
    const float Left = float(EmblemExpiresAt - GetWorld()->GetTimeSeconds());
    if (Left <= 0.f) { ClearBlazingEmblem(); return; }
    GetWorld()->GetTimerManager().SetTimer(EmblemExpiryTimer, this, &ThisClass::ClearBlazingEmblem, Left, false);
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
    EmblemExpiresAt = 0.;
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
        FormShield = NewForm == ENanamiWeaponForm::ShieldAxe && Combat ? Combat->GetMaxLife() * .30f : 0.f;
        if (NewForm == ENanamiWeaponForm::SwordShield)
        {
            PendingAxeUltimateStacks = 0;
            DodgeFollowUp = NAME_None;
        }
        OnResourcesChanged.Broadcast();
        OnWeaponFormChanged.Broadcast(NewForm);
    }
}
