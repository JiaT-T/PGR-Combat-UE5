#include "Combat/CombatComponent.h"
#include "NanamiActionAudio.h"
#include "NanamiProtection.h"
#include "Training/NanamiDefenseComponent.h"
#include "Training/GardenerOpponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Motion/CombatMotionComponent.h"
#include "Scripting/CombatScriptSubsystem.h"
#include "TimerManager.h"
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "UI/NanamiTrainingGM.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogPGRCombat, Log, All);

namespace
{
    // Npc 1308 -> Attrib 1022. Magic 100075 debits attribute 55 once on start.
    constexpr float DodgeCapacity = 1000.f;
    constexpr float DodgeDisplayStep = 250.f / DodgeCapacity;
    constexpr double DodgeDepletedRecoveryDelay = 2.0; // 100076 suppresses attribute 56
    constexpr double DodgeDisplayRecoveryPerSecond = 80.0 / DodgeCapacity;

    // 短黄在松手时确认，长按成立时仍走原有技能球规则。
    bool IsYellowTap(ECombatCommand Command, ECombatInputPhase Phase)
    {
        return Command == ECombatCommand::YellowOrb && Phase == ECombatInputPhase::Released;
    }

    // 技能球允许彼此衔接，并可在确认发动时打断当前普攻。
    bool IsSignalOrb(ECombatCommand Command)
    {
        return Command == ECombatCommand::RedOrb || Command == ECombatCommand::BlueOrb || Command == ECombatCommand::YellowOrb;
    }
}

// 平时关闭 Tick，仅在缓冲与实际可切招时刻之间跟随动画进度。
UCombatComponent::UCombatComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

// 接受战斗输入前，从同一角色取得动作播放组件。
void UCombatComponent::BeginPlay()
{
    Super::BeginPlay();
    bEndingPlay = false;
    Motion = GetOwner()->FindComponentByClass<UCombatMotionComponent>();
    ScriptHost = UGameInstance::GetSubsystem<UCombatScriptSubsystem>(GetWorld()->GetGameInstance());
    if (!ScriptHost || !ScriptHost->HasRuleSet(RuleSetId))
    {
        UE_LOG(LogPGRCombat, Warning, TEXT("%s has no registered combat rule set '%s'"),
            *GetNameSafe(GetOwner()), *RuleSetId.ToString());
        ScriptHost = nullptr;
    }
    SetLife(GetMaxLife());
    GetOwner()->OnTakeAnyDamage.AddUniqueDynamic(this, &ThisClass::OnOwnerDamaged);
    if (APawn* Pawn = Cast<APawn>(GetOwner()))
    {
        Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::OnOwnerControllerChanged);
        OnOwnerControllerChanged(Pawn, nullptr, Pawn->GetController());
    }
}

// 关闭新的输入受理，并在组件离开世界前打断当前动作。
void UCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    bEndingPlay = true;
    GetOwner()->OnTakeAnyDamage.RemoveDynamic(this, &ThisClass::OnOwnerDamaged);
    if (APawn* Pawn = Cast<APawn>(GetOwner()))
    {
        Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::OnOwnerControllerChanged);
        OnOwnerControllerChanged(Pawn, Pawn->GetController(), nullptr);
    }
    ResetBasicPress();
    InterruptActiveAction();
    ScriptHost = nullptr;
    Super::EndPlay(Reason);
}

void UCombatComponent::CancelPlayerInput()
{
    ClearBufferedInput();
    ResetBasicPress();
}

// 按脚本选招，同类动作检查接续窗口，跨指令输入交给打断规则。
ECombatInputResult UCombatComponent::SubmitInput(ECombatCommand Command, ECombatInputPhase Phase, FVector WorldDirection)
{
    if (!bEndingPlay && Command == ECombatCommand::Dodge && Phase == ECombatInputPhase::Pressed)
    {
        OnDodgeInputPressed.Broadcast();
    }
    if (bEndingPlay || bInHitReaction || !ScriptHost || !Motion || Command == ECombatCommand::Guard)
    {
        return ECombatInputResult::Rejected;
    }

    if (Phase == ECombatInputPhase::Canceled)
    {
        if (Command == ECombatCommand::BasicAttack)
        {
            ResetBasicPress();
        }
        if (Command == BufferedCommand)
        {
            ClearBufferedInput();
        }
        return ECombatInputResult::Ignored;
    }
    // 1308 selector 1015881 tries dodge (206002) before ultimate, basic
    // and orb branches. A rejected dodge must leave the old command intact.
    if (Command == ECombatCommand::Dodge)
    {
        if (Phase != ECombatInputPhase::Pressed || WorldDirection.ContainsNaN())
        {
            return ECombatInputResult::Ignored;
        }
        const FVector Direction = WorldDirection.GetSafeNormal2D();
        return SubmitDodge(ScriptHost->ResolveAction(this, Command, Phase, !Direction.IsNearlyZero()), Direction);
    }
    if (!BufferedActionId.IsNone() && BufferedCommand == ECombatCommand::Dodge)
    {
        // A second dodge can have a longer lockout. Do not block an already
        // legal ultimate just because the dodge itself cannot start yet.
        if (Command != ECombatCommand::Ultimate || GetUltimateInputWindow() != ECombatChainWindow::Chain
            || Motion->HasReachedDodgeWindow())
            return ECombatInputResult::Rejected;
    }
    if (Command == ECombatCommand::Ultimate)
    {
        return Phase == ECombatInputPhase::Pressed
            ? SubmitUltimate(ScriptHost->ResolveAction(this, Command, Phase)) : ECombatInputResult::Ignored;
    }
    // 已在窗口接收的必杀优先于后到的普攻与技能球。
    if (BufferedCommand == ECombatCommand::Ultimate && !BufferedActionId.IsNone())
    {
        return ECombatInputResult::Rejected;
    }
    const bool bLocked = IsActionLocked();
    const bool bBasicTap = Command == ECombatCommand::BasicAttack
        && (Phase == ECombatInputPhase::Pressed || Phase == ECombatInputPhase::Released);
    const bool bBasicFollowUp = bBasicTap && HasBasicFollowUp();
    if (bLocked && !bBasicFollowUp && !(IsSignalOrb(Command) && CanQueueSignalOrb()))
    {
        return ECombatInputResult::Rejected;
    }
    if (Command == ECombatCommand::BasicAttack)
    {
        if (Phase == ECombatInputPhase::Released)
        {
            const ECombatInputResult Result = BasicPressedAt >= 0.0
                ? ReleaseBasicPress() : ECombatInputResult::Ignored;
            // 1015739 queries a still-held key, including on the first allowed
            // frame. Releasing early must not fire a delayed smash or a tap.
            if (BufferedCommand == Command && BufferedPhase == ECombatInputPhase::Held)
            {
                ClearBufferedInput();
                return ECombatInputResult::Ignored;
            }
            return Result;
        }
        // 重击只接受收势窗里的新短按，持续按住不能把它再次接成重击。
        if (bLocked && Phase == ECombatInputPhase::Pressed && Motion->GetBasicFollowUpWindow() == ECombatChainWindow::Closed)
        {
            return ECombatInputResult::Rejected;
        }
        const bool bUltimateRecovery = ActiveInstanceId != 0 && ActiveCommand == ECombatCommand::Ultimate;
        if (Phase == ECombatInputPhase::Pressed && !bUltimateRecovery
            && (bLocked || !ScriptHost->ResolveAction(this, Command, ECombatInputPhase::Held).IsNone()))
        {
            return BeginBasicPress(ScriptHost->ResolveAction(this, Command, Phase));
        }
    }
    const FName ActionId = ScriptHost->ResolveAction(this, Command, Phase);
    if (ActionId.IsNone())
    {
        return ECombatInputResult::Ignored;
    }

    if (ActiveInstanceId != 0)
    {
        const bool bHeavy = Command == ECombatCommand::BasicAttack && Phase == ECombatInputPhase::Held;
        if (bHeavy)
        {
            // 1015742–1015752 only protect the four enhanced axe swings. A held
            // input may wait for that gate, but never jump past another skill.
            const auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
            if (!Form || !Form->CanStartAxeHeavy()) return ECombatInputResult::Rejected;
            if ((ActiveCommand == Command && !Form->IsEnhancedAxeAction(ActiveInstanceId)) || Motion->IsInputBufferOpen())
                return StartAction(Command, ActionId, ECombatActionEvent::Chained);
            return Motion->IsBeforeChainWindow() ? BufferInput(Command, Phase, ActionId, true)
                : ECombatInputResult::Rejected;
        }
        // 角色规则已确认这个按键阶段应当发动动作，战斗层只检查当前动作的窗口。
        if (!bLocked && ActiveCommand == ECombatCommand::BasicAttack && Command != ActiveCommand)
        {
            return TryInterruptBasicAttack(Command, ActionId);
        }
        const bool bCanChain = bBasicFollowUp || bLocked || Command == ActiveCommand || ActiveCommand == ECombatCommand::Dodge
            || (IsSignalOrb(Command) && (IsSignalOrb(ActiveCommand) || ActiveCommand == ECombatCommand::Guard));
        const ECombatChainWindow Window = bBasicFollowUp ? Motion->GetBasicFollowUpWindow()
            : Motion->GetChainWindow(IsYellowTap(Command, Phase));
        const bool bRestart = bBasicFollowUp && Phase == ECombatInputPhase::Pressed && CanRestartBasicAttack();
        if (!bCanChain || (Window == ECombatChainWindow::Closed && !bRestart))
        {
            NotifyAction(ActionId, 0, ECombatActionEvent::Rejected);
            return ECombatInputResult::Rejected;
        }
        if (Window == ECombatChainWindow::Buffer)
        {
            return BufferInput(Command, Phase, ActionId, true);
        }
    }
    return StartAction(Command, ActionId, ECombatActionEvent::Chained);
}

// 盾斧待机且具备重击资格时先保留资源。松手确认轻击，长按确认崩殛。
ECombatInputResult UCombatComponent::BeginBasicPress(FName TapAction)
{
    if (BasicPressedAt >= 0.0 || (!BufferedActionId.IsNone() && BufferedPhase == ECombatInputPhase::Held))
    {
        return ECombatInputResult::Buffered;
    }

    const UNanamiFormComponent* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
    // 超量达标时也不能抢播 Attack61，否则第六帧会提前扣掉本次崩殛的星芒。
    const bool bReserveStarsForHold = ActiveInstanceId == 0 && Form && Form->CanStartAxeHeavy();
    const bool bIdleLight = ActiveInstanceId == 0 && !TapAction.IsNone() && !bReserveStarsForHold;
    if (bIdleLight)
    {
        const auto Result = StartAction(ECombatCommand::BasicAttack, TapAction, ECombatActionEvent::Chained);
        if (Result != ECombatInputResult::Started || ActiveActionId != TapAction)
        {
            return Result;
        }
    }
    // 首段已经发动，松手只结束手势；若持续按住，达到阈值后按首段的衔接窗转重击。
    TapActionAtPress = bIdleLight ? NAME_None : TapAction;
    const ECombatChainWindow Window = HasBasicFollowUp() ? Motion->GetBasicFollowUpWindow() : Motion->GetChainWindow();
    // 盾斧的段号和资格都按按下时的游标记录，跨窗松开不重新选段。
    TapWindowInstanceId = !bIdleLight && (Window != ECombatChainWindow::Closed || CanRestartBasicAttack()) ? ActiveInstanceId : 0;
    BasicPressedAt = GetWorld()->GetTimeSeconds();
    GetWorld()->GetTimerManager().SetTimer(BasicHoldTimer, this, &ThisClass::ConfirmBasicHold, BasicHoldThresholdSeconds, false);
    return bIdleLight ? ECombatInputResult::Started : ECombatInputResult::Buffered;
}

// 在当初按下的窗口内确认轻击；若计时器本帧尚未更新，仍按实际持续时间判为长按。
ECombatInputResult UCombatComponent::ReleaseBasicPress()
{
    const bool bHeld = GetWorld()->GetTimeSeconds() - BasicPressedAt >= BasicHoldThresholdSeconds;
    const FName TapAction = TapActionAtPress;
    const bool bAccepted = TapWindowInstanceId != 0 && TapWindowInstanceId == ActiveInstanceId;
    ResetBasicPress();
    if (bHeld)
    {
        return SubmitInput(ECombatCommand::BasicAttack, ECombatInputPhase::Held);
    }
    if (TapAction.IsNone())
    {
        return ECombatInputResult::Ignored;
    }
    if (ActiveInstanceId == 0 && TapAction == ScriptHost->ResolveAction(this, ECombatCommand::BasicAttack, ECombatInputPhase::Pressed))
    {
        const UNanamiFormComponent* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
        if (Form && Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe)
        {
            return StartAction(ECombatCommand::BasicAttack, TapAction, ECombatActionEvent::Chained);
        }
    }
    if (!bAccepted)
    {
        NotifyAction(TapAction, 0, ECombatActionEvent::Rejected);
        return ECombatInputResult::Rejected;
    }
    if (HasBasicFollowUp() ? !Motion->HasReachedBasicFollowUpWindow() : Motion->IsBeforeChainWindow())
    {
        return BufferInput(ECombatCommand::BasicAttack, ECombatInputPhase::Pressed, TapAction, true);
    }
    return StartAction(ECombatCommand::BasicAttack, TapAction, ECombatActionEvent::Chained);
}

// 达到阈值就提交同一次按键的长按意图，后续松手不会补发轻击。
void UCombatComponent::ConfirmBasicHold()
{
    ResetBasicPress();
    SubmitInput(ECombatCommand::BasicAttack, ECombatInputPhase::Held);
}

// 丢弃尚未确认的手势，防止失焦或打断后的计时器触发旧输入。
void UCombatComponent::ResetBasicPress()
{
    BasicPressedAt = -1.0;
    TapActionAtPress = NAME_None;
    TapWindowInstanceId = 0;
    GetWorld()->GetTimerManager().ClearTimer(BasicHoldTimer);
}

// 只需要等衔接窗口时才轮询；必须等结束的输入由 Montage 自然结束回调消费。
ECombatInputResult UCombatComponent::BufferInput(ECombatCommand Command, ECombatInputPhase Phase, FName ActionId,
    bool bWaitForWindow, const FVector& Direction)
{
    BufferedCommand = Command;
    BufferedPhase = Phase;
    BufferedActionId = ActionId;
    BufferedDirection = Direction;
    SetComponentTickEnabled(bWaitForWindow);
    return ECombatInputResult::Buffered;
}

// 读取活动实例的完整播放标记，已结束实例不会继续阻止输入。
bool UCombatComponent::IsActionLocked() const
{
    return ActiveInstanceId != 0 && Motion && Motion->RequiresFullPlayback();
}

bool UCombatComponent::CanQueueSignalOrb() const
{
    return !IsActionLocked() || Motion->GetChainWindow() != ECombatChainWindow::Closed;
}

// 动作配置决定能否跨指令接普攻，空闲或普通动作不继承上一招的窗口。
bool UCombatComponent::HasBasicFollowUp() const
{
    return ActiveInstanceId != 0 && Motion && Motion->HasBasicFollowUp();
}

bool UCombatComponent::CanRestartBasicAttack() const
{
    return ActiveInstanceId != 0 && ActiveCommand == ECombatCommand::BasicAttack
        && Motion && !Motion->RequiresFullPlayback() && Motion->IsPastBasicFollowUpWindow();
}

// 检查替换指令能否打断普攻，符合条件时由新动作接管实例。
ECombatInputResult UCombatComponent::TryInterruptBasicAttack(ECombatCommand Command, FName ActionId)
{
    if (ActiveCommand != ECombatCommand::BasicAttack || !IsSignalOrb(Command))
    {
        NotifyAction(ActionId, 0, ECombatActionEvent::Rejected);
        return ECombatInputResult::Rejected;
    }
    return StartAction(Command, ActionId, ECombatActionEvent::Interrupted);
}

// 必杀播放期间锁定自身，普通动作直接让出，有专用窗口时读取实际游标。
ECombatChainWindow UCombatComponent::GetUltimateInputWindow() const
{
    if (bEndingPlay || bInHitReaction || !Motion || !HasUltimateSP() || (ActiveInstanceId != 0 && ActiveCommand == ECombatCommand::Ultimate))
    {
        return ECombatChainWindow::Closed;
    }
    return ActiveInstanceId != 0 && Motion->HasUltimateWindow()
        ? Motion->GetUltimateWindow() : ECombatChainWindow::Chain;
}

// 只读检查窗口、脚本选招和实际播放配置，不提交或缓存输入。
bool UCombatComponent::CanStartUltimate()
{
    if (GetUltimateInputWindow() != ECombatChainWindow::Chain)
    {
        return false;
    }
    const FName ActionId = ScriptHost ? ScriptHost->ResolveAction(this, ECombatCommand::Ultimate, ECombatInputPhase::Pressed) : NAME_None;
    return !ActionId.IsNone() && Motion->CanPlayAction(ActionId, ECombatCommand::Ultimate);
}

// GM 与必杀结算都在这里写值，同值和未受理的请求不会触发界面更新。
void UCombatComponent::SetLife(float Amount)
{
    if (!FMath::IsFinite(Amount)) return;
    const float NewLife = FMath::Clamp(Amount, 0.f, GetMaxLife());
    if (CurrentLife == NewLife) return;
    CurrentLife = NewLife;
    OnLifeChanged.Broadcast();
}

void UCombatComponent::InitializeTrainingLife(float Maximum)
{
    if (!FMath::IsFinite(Maximum) || Maximum <= 0.f) return;
    TrainingMaxLife = Maximum;
    SetLife(Maximum);
}

void UCombatComponent::RestoreLife(float Amount)
{
    if (FMath::IsFinite(Amount) && Amount > 0.f) SetLife(CurrentLife + Amount);
}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
bool UCombatComponent::TryTrainingAction(FName Action, FString& Message)
{
    auto* Character = Cast<ACharacter>(GetOwner());
    if (bEndingPlay || !NanamiTrainingGM::IsAllowed(Character) || CurrentLife <= 0.f)
    {
        Message = TEXT("当前角色不可用，请检查生命值。");
        return false;
    }
    auto* Anim = Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
    const bool bReplay = ActiveInstanceId != 0 && ActiveInstanceId == ReplayableTrainingInstance
        && ActiveActionId == Action && BufferedActionId.IsNone() && !IsActionLocked();
    if (!bReplay && (ActiveInstanceId || (Anim && Anim->IsAnyMontagePlaying())))
    {
        Message = TEXT("角色正在执行动作，结束后可再次播放。");
        return false;
    }
    const auto* Form = Character->FindComponentByClass<UNanamiFormComponent>();
    const bool bAxe = Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe;
    for (const auto& Skill : NanamiTrainingGM::GetSkills())
    {
        if (Action != Skill.Action || !NanamiTrainingGM::IsConfigured(Skill, Motion, bAxe)) continue;
        if (Action == TEXT("Attack42") && !Form->CanStartAxeHeavy())
        {
            Message = TEXT("重击需要至少 100 星芒或 100 超量。");
            return false;
        }
        const FVector Direction = Action == TEXT("DodgeTravel") ? Character->GetActorForwardVector() : FVector::ZeroVector;
        if (StartAction(Skill.Command, Action, ECombatActionEvent::Interrupted, Direction) == ECombatInputResult::Started)
        {
            // Only an unlocked sword combo started by this panel can be restarted
            // early. StartAction settles its previous instance before broadcasting Started.
            const bool bAllowReplay = !bAxe && Skill.Command == ECombatCommand::BasicAttack && !IsActionLocked();
            ReplayableTrainingInstance = bAllowReplay && ActiveActionId == Action ? ActiveInstanceId : 0;
            Message = FString::Printf(TEXT("%s %s · %s%s"), bReplay ? TEXT("已重播") : TEXT("已起播"), Skill.Label,
                *Action.ToString(), ReplayableTrainingInstance ? TEXT("（可点按重播）") : TEXT(""));
            return true;
        }
        Message = TEXT("战斗组件拒绝了本次播放。");
        return false;
    }
    Message = TEXT("当前形态没有可播放的此项技能。");
    return false;
}
#endif

void UCombatComponent::StartHitReaction()
{
    bInHitReaction = true;
    CancelPlayerInput();
    if (ActiveInstanceId) StopActiveAction(0.f);
    if (auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>()) Form->CancelYellow();
}

void UCombatComponent::FinishHitReaction(bool bRespawn)
{
    if (bRespawn)
    {
        if (auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>()) Form->ResetTrainingForm();
        if (auto* Orbs = GetOwner()->FindComponentByClass<UNanamiOrbComponent>()) Orbs->ResetTrainingStock();
        DodgeDisplayAfterSpend = 1.f;
        LastDodgeDisplaySpend = 0.;
        SetUltimateSP(0);
        SetLife(GetMaxLife());
    }
    bInHitReaction = false;
}

void UCombatComponent::OnOwnerDamaged(AActor* DamagedActor, float Damage, const UDamageType*, AController*, AActor* DamageCauser)
{
    if (DamagedActor != GetOwner() || !FMath::IsFinite(Damage) || Damage <= 0.f || CurrentLife <= 0.f) return;
    auto* Defense = GetOwner()->FindComponentByClass<UNanamiDefenseComponent>();
    if (Defense && Defense->AvoidContact(DamageCauser)) return;
    auto* Orbs = GetOwner()->FindComponentByClass<UNanamiOrbComponent>();
    if (Orbs && Orbs->TryGuardContact(DamageCauser)) return;
    auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
    NanamiProtection::FGuard Guard;
    if (Form && Motion && ActiveInstanceId)
    {
        FName Action = ActiveActionId;
        float Seconds = Motion->GetActionMontagePosition();
        if (Action == TEXT("YellowHold"))
        {
            // Attack43–48 share a single montage. Every section starts its own
            // protection window, including a release that jumps straight to 48.
            Action = Motion->GetCurrentActionSection();
            float Start, End;
            if (Motion->GetActionSectionRange(Action, Start, End) && End > Start)
            {
                Seconds -= Start;
                if (Action == TEXT("Attack44") || Action == TEXT("Attack47"))
                    Seconds *= 1.5f / (End - Start);
            }
            else Seconds = -1.f;
        }
        Guard = NanamiProtection::Resolve(Action, Seconds, Form->IsEnhancedAxeAction(ActiveInstanceId));
        if (Guard.bInvincible) return;
    }
    // 180840/180841 survive the follow-up for their own 1.2 s. Attribute 32
    // is additive and applies once, before either shield or life is consumed.
    if (Orbs && Orbs->HasCrystalProtection())
    {
        Guard.bArmored = true;
        Guard.Reduction += 50;
    }
    Damage *= FMath::Max(0, 100 - Guard.Reduction) / 100.f;
    const float Shield = Form ? Form->GetFormShield() : 0.f;
    const float Before = CurrentLife;
    if (Form) Damage = Form->AbsorbFormDamage(Damage);
    SetLife(CurrentLife - Damage);
    if (Defense) Defense->ReceiveImpact(Before - CurrentLife, Shield, Cast<AGardenerOpponent>(DamageCauser), Guard.bArmored);
}

void UCombatComponent::OnOwnerControllerChanged(APawn* Pawn, AController*, AController* NewController)
{
    if (Pawn != GetOwner()) return;
    if (AController* Previous = DamageSourceController.Get())
        Previous->OnInstigatedAnyDamage.RemoveDynamic(this, &ThisClass::OnOwnerInflictedDamage);
    DamageSourceController = NewController;
    if (NewController)
        NewController->OnInstigatedAnyDamage.AddUniqueDynamic(this, &ThisClass::OnOwnerInflictedDamage);
}

void UCombatComponent::OnOwnerInflictedDamage(float Damage, const UDamageType*, AActor* DamagedActor, AActor* DamageCauser)
{
    if (!FMath::IsFinite(Damage) || Damage <= 0.f || !DamagedActor || DamagedActor == GetOwner() ||
        DamageCauser != GetOwner() || ActiveCommand != ECombatCommand::BasicAttack ||
        ActiveInstanceId == 0) return;

    static const TSet<FName> BasicActions = {TEXT("Attack01"), TEXT("Attack02"), TEXT("Attack03"), TEXT("Attack04"),
        TEXT("Attack61"), TEXT("Attack62"), TEXT("Attack63"), TEXT("Attack64")};
    if (!BasicActions.Contains(ActiveActionId)) return;
    // Behavior1308 节点 1130 在取得强化资格时清除通用命中回能标志。
    const auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
    if (!Form) return;
    // 100051 的持续命中窗口与 998 单次回能标记分开。强化普攻仍可维持补球窗口。
    if (auto* Orbs = GetOwner()->FindComponentByClass<UNanamiOrbComponent>()) Orbs->RegisterBasicHit();
    if (Form->IsEnhancedAxeAction(ActiveInstanceId) || LastBasicSPEarnedInstance == ActiveInstanceId) return;
    LastBasicSPEarnedInstance = ActiveInstanceId;
    AddUltimateSP(1);
}

void UCombatComponent::AddUltimateSP(int32 Amount)
{
    if (Amount > 0 && UltimateSP < UltimateSPCost)
        SetUltimateSP(UltimateSP + FMath::Min(Amount, UltimateSPCost - UltimateSP));
}

void UCombatComponent::SetUltimateSP(int32 NewSP)
{
    NewSP = FMath::Clamp(NewSP, 0, UltimateSPCost);
    if (UltimateSP != NewSP)
    {
        UE_LOG(LogPGRCombat, Display, TEXT("Ultimate SP %d -> %d (cost %d)"), UltimateSP, NewSP, UltimateSPCost);
        UltimateSP = NewSP;
        OnUltimateSPChanged.Broadcast();
    }
}

// 待机和普通动作按下即开大，受保护动作只在其 Ability 授权的区间内让出。
ECombatInputResult UCombatComponent::SubmitUltimate(FName ActionId)
{
    if (ActionId.IsNone())
    {
        return ECombatInputResult::Ignored;
    }
    switch (GetUltimateInputWindow())
    {
    case ECombatChainWindow::Buffer:
        return BufferInput(ECombatCommand::Ultimate, ECombatInputPhase::Pressed, ActionId, true);
    case ECombatChainWindow::Chain:
        if (ActiveInstanceId == 0)
        {
            return StartAction(ECombatCommand::Ultimate, ActionId, ECombatActionEvent::Completed);
        }
        return StartAction(ECombatCommand::Ultimate, ActionId,
            Motion->HasUltimateWindow() ? ECombatActionEvent::Chained : ECombatActionEvent::Interrupted);
    default:
        break;
    }
    NotifyAction(ActionId, 0, ECombatActionEvent::Rejected);
    return ECombatInputResult::Rejected;
}

// 接受待机闪避，或在当前动作的窗口内暂存或启动一次闪避。
float UCombatComponent::GetDodgeDisplayFraction() const
{
    const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : LastDodgeDisplaySpend;
    const double Delay = DodgeDisplayAfterSpend <= 0.f ? DodgeDepletedRecoveryDelay : 0.0;
    const double Restore = FMath::Max(0.0, Now - LastDodgeDisplaySpend - Delay) * DodgeDisplayRecoveryPerSecond;
    return FMath::Clamp(DodgeDisplayAfterSpend + static_cast<float>(Restore), 0.f, 1.f);
}

bool UCombatComponent::IsDodgeDisplayDepleted() const
{
    return GetDodgeDepletionElapsed().IsSet();
}

TOptional<double> UCombatComponent::GetDodgeDepletionElapsed() const
{
    if (DodgeDisplayAfterSpend > 0.f || !GetWorld()) return {};
    const double Elapsed = GetWorld()->GetTimeSeconds() - LastDodgeDisplaySpend;
    if (Elapsed < 0.0 || Elapsed >= DodgeDepletedRecoveryDelay) return {};
    return Elapsed;
}

// 1308/26109 比较的是剩余值与 0。扣费 250 在成功起播后进行，余量不足一格仍可用。
bool UCombatComponent::HasDodgeResource() const
{
    return !GetOwner()->FindComponentByClass<UNanamiFormComponent>() || GetDodgeDisplayFraction() > 0.f;
}

void UCombatComponent::CommitDodgeDisplaySpend()
{
    const float Current = GetDodgeDisplayFraction();
    if (Current <= 0.f)
    {
        return;
    }
    const float Remaining = Current - DodgeDisplayStep;
    DodgeDisplayAfterSpend = Remaining > KINDA_SMALL_NUMBER ? Remaining : 0.f;
    LastDodgeDisplaySpend = GetWorld()->GetTimeSeconds();
}

ECombatInputResult UCombatComponent::SubmitDodge(FName ActionId, const FVector& Direction)
{
    if (ActionId.IsNone())
    {
        return ECombatInputResult::Ignored;
    }
    if (!HasDodgeResource())
    {
        NotifyAction(ActionId, 0, ECombatActionEvent::Rejected);
        return ECombatInputResult::Rejected;
    }
    if (ActiveInstanceId != 0)
    {
        switch (Motion->GetDodgeWindow())
        {
        case ECombatChainWindow::Buffer:
            return BufferInput(ECombatCommand::Dodge, ECombatInputPhase::Pressed, ActionId, true, Direction);
        case ECombatChainWindow::Closed:
            NotifyAction(ActionId, 0, ECombatActionEvent::Rejected);
            return ECombatInputResult::Rejected;
        default:
            break;
        }
    }
    return StartAction(ECombatCommand::Dodge, ActionId, ECombatActionEvent::Chained, Direction);
}

bool UCombatComponent::StartGuardResponse(int64 OpeningInstance)
{
    // 130810 OnBeforeBeHit -> 1669, 64251 / 64253. Keep the opening if the
    // replacement cannot play. A successful start retires all of its queued input.
    return !bEndingPlay && Motion && OpeningInstance && OpeningInstance == ActiveInstanceId
        && (ActiveActionId == TEXT("Attack11") || ActiveActionId == TEXT("Attack21"))
        && StartAction(ECombatCommand::Guard, TEXT("Attack40"), ECombatActionEvent::Interrupted)
            == ECombatInputResult::Started;
}

// 先尝试起播，再更新当前实例并通知被替换的动作。
ECombatInputResult UCombatComponent::StartAction(ECombatCommand Command, FName ActionId, ECombatActionEvent PreviousEvent,
    const FVector& Direction)
{
    // 缓存兑现也要复核，不能先打断当前动作再拒绝。
    if (bInHitReaction || (Command == ECombatCommand::Dodge && !HasDodgeResource()))
    {
        NotifyAction(ActionId, 0, ECombatActionEvent::Rejected);
        return ECombatInputResult::Rejected;
    }
    if (ActionId == TEXT("Attack42"))
    {
        const UNanamiFormComponent* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
        if (!Form || !Form->CanStartAxeHeavy())
        {
            NotifyAction(ActionId, 0, ECombatActionEvent::Rejected);
            return ECombatInputResult::Rejected;
        }
    }
    const int64 PreviousInstanceId = ActiveInstanceId;
    const FName PreviousActionId = ActiveActionId;
    const float DodgeFrom = Command == ECombatCommand::Dodge && PreviousInstanceId
        ? Motion->GetActionMontagePosition() : -1.f;
    const bool bPreserveBasicHold = PreviousInstanceId != 0 && PreviousEvent == ECombatActionEvent::Chained
        && Command == ECombatCommand::BasicAttack && ActiveCommand == Command && !IsActionLocked();
    const int64 InstanceId = ++LastInstanceId;
    const FOnMontageEnded Ended = FOnMontageEnded::CreateUObject(this, &UCombatComponent::OnMontageEnded, InstanceId);
    FName EntrySection = NAME_None;
    if (ActionId == TEXT("YellowHold"))
    {
        const auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
        if (!Form || !Form->CanStartYellowHold())
        {
            NotifyAction(ActionId, InstanceId, ECombatActionEvent::Rejected);
            return ECombatInputResult::Rejected;
        }
        EntrySection = Form->GetYellowEntrySection();
    }
    if (!Motion->PlayAction(ActionId, Command, Ended, EntrySection))
    {
        NotifyAction(ActionId, InstanceId, ECombatActionEvent::Rejected);
        return ECombatInputResult::Rejected;
    }

    if (Command == ECombatCommand::Dodge)
    {
        if (auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>())
            Form->RecordDodgeBranch(PreviousActionId, DodgeFrom);
    }
    if (bPreserveBasicHold)
    {
        // 前一个按键的缓存刚续段，新按键仍可变成长按，但不能重复确认旧段轻击。
        TapActionAtPress = NAME_None;
    }
    else
    {
        ResetBasicPress();
    }
    ClearBufferedInput();
    ActiveInstanceId = InstanceId;
    ActiveActionId = ActionId;
    ActiveCommand = Command;
    ActiveDodgeDirection = Command == ECombatCommand::Dodge ? Direction : FVector::ZeroVector;
    if (PreviousInstanceId != 0)
    {
        NotifyAction(PreviousActionId, PreviousInstanceId, PreviousEvent);
    }

    // 旧动作的监听者可能打断新实例，起手通知仅发给当前实例。
    if (ActiveInstanceId == InstanceId)
    {
        if (Command == ECombatCommand::Ultimate)
        {
            SetUltimateSP(UltimateSP - UltimateSPCost);
        }
        if (Command == ECombatCommand::Dodge && GetOwner()->FindComponentByClass<UNanamiFormComponent>())
        {
            CommitDodgeDisplaySpend();
        }
        NanamiActionAudio::OnStarted(*GetOwner(), ActionId, InstanceId);
        NotifyAction(ActionId, InstanceId, ECombatActionEvent::Started);
    }
    return ECombatInputResult::Started;
}

// 缓存窗口与衔接窗口分别计时，只有动画实际前进到衔接窗口才会起播下一段。
void UCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (BufferedCommand == ECombatCommand::Dodge)
    {
        if (Motion && Motion->HasReachedDodgeWindow())
        {
            ConsumeBufferedInput(ECombatActionEvent::Chained);
        }
        return;
    }
    if (BufferedCommand == ECombatCommand::Ultimate)
    {
        if (Motion && Motion->HasReachedUltimateWindow())
        {
            ConsumeBufferedInput(ECombatActionEvent::Chained);
        }
        return;
    }
    const bool bBasicFollowUp = BufferedCommand == ECombatCommand::BasicAttack
        && BufferedPhase == ECombatInputPhase::Pressed && HasBasicFollowUp();
    if (Motion && (bBasicFollowUp ? Motion->HasReachedBasicFollowUpWindow()
        : Motion->HasReachedChainWindow(IsYellowTap(BufferedCommand, BufferedPhase))))
    {
        ConsumeBufferedInput(ECombatActionEvent::Chained);
    }
}

// 重新检查此刻形态和段号，只消费本实例的一次输入。
bool UCombatComponent::ConsumeBufferedInput(ECombatActionEvent PreviousEvent)
{
    if (BufferedActionId.IsNone() || bEndingPlay)
    {
        return false;
    }
    const FName ActionId = BufferedActionId;
    const ECombatCommand Command = BufferedCommand;
    const ECombatInputPhase Phase = BufferedPhase;
    const FVector Direction = BufferedDirection;
    ClearBufferedInput();
    const FName CurrentAction = ScriptHost ? ScriptHost->ResolveAction(this, Command, Phase, !Direction.IsNearlyZero()) : NAME_None;
    // 必杀缓存的是按键；焚冲分离或切形之后，以真正起播时的武器选择分支。
    // Re-evaluate expiring orb and dodge continuations at cast time. Never spend
    // the resource for an old form or for a branch that has expired.
    const bool bRequery = Command == ECombatCommand::Ultimate || Command == ECombatCommand::RedOrb ||
        Command == ECombatCommand::BlueOrb || (ActiveCommand == ECombatCommand::Dodge &&
        Command == ECombatCommand::BasicAttack && Phase == ECombatInputPhase::Pressed);
    if (CurrentAction.IsNone() || (!bRequery && CurrentAction != ActionId))
    {
        return false;
    }
    // 缓存不预扣，等待期间能量可能改变，实际起播前再核对一次。
    if (Command == ECombatCommand::Ultimate && !HasUltimateSP())
    {
        NotifyAction(CurrentAction, 0, ECombatActionEvent::Rejected);
        return false;
    }
    return StartAction(Command, CurrentAction, PreviousEvent, Direction) == ECombatInputResult::Started;
}

// 起播新招、取消输入或结束实例时撤销旧招的缓冲。
void UCombatComponent::CancelBufferedYellowHold()
{
    if (BufferedCommand == ECombatCommand::YellowOrb && BufferedPhase == ECombatInputPhase::Held)
    {
        ClearBufferedInput();
    }
}

void UCombatComponent::ClearBufferedInput()
{
    BufferedActionId = NAME_None;
    BufferedDirection = FVector::ZeroVector;
    SetComponentTickEnabled(false);
}

// 普通打断遵守完整播放保护，组件退出时仍可停止当前动作。
void UCombatComponent::InterruptActiveAction()
{
    if (ActiveInstanceId != 0 && (bEndingPlay || !IsActionLocked()))
    {
        StopActiveAction();
    }
}

// 已缓存的出招和在当前窗口受理的轻击优先，方向键只在允许的时段接管。
bool UCombatComponent::TryCancelForMovement()
{
    const bool bPendingTap = TapWindowInstanceId == ActiveInstanceId && !TapActionAtPress.IsNone();
    if (bEndingPlay || ActiveInstanceId == 0 || !Motion || !BufferedActionId.IsNone()
        || bPendingTap || !Motion->IsMoveCancelWindowOpen())
    {
        return false;
    }
    StopActiveAction(Motion->GetMoveBlendOutSeconds());
    return ActiveInstanceId == 0;
}

// 保留被打断的实例号，延迟到达的动画结束回调会由结算逻辑去重。
void UCombatComponent::StopActiveAction(float BlendOutSeconds)
{
    const int64 InstanceId = ActiveInstanceId;
    Motion->StopAction(BlendOutSeconds);
    FinishAction(InstanceId, ECombatActionEvent::Interrupted);
}

// 将蒙太奇的结束回调转成对应实例的自然收招或打断事件。
void UCombatComponent::OnMontageEnded(UAnimMontage* Montage, bool bInterrupted, int64 InstanceId)
{
    // 极低帧率下动画可能一次推进到结束；只补消费本实例自然经过的衔接窗。
    if (!bInterrupted && InstanceId == ActiveInstanceId && ConsumeBufferedInput(ECombatActionEvent::Completed))
    {
        return;
    }
    FinishAction(InstanceId, bInterrupted ? ECombatActionEvent::Interrupted : ECombatActionEvent::Completed);
}

// 只结算当前动作的结束事件，旧段淡出回调不能影响正在播放的新段。
void UCombatComponent::FinishAction(int64 InstanceId, ECombatActionEvent Event)
{
    // 旧 Montage 的结束通知可能晚于下一次起手，只允许它回收自己的实例。
    if (InstanceId != ActiveInstanceId)
    {
        return;
    }

    const FName ActionId = ActiveActionId;
    // 锁定动作中的按住只可被确认为本实例的短按，不能在自然收刀后变成下一次重击。
    if (Event == ECombatActionEvent::Interrupted || IsActionLocked())
    {
        ResetBasicPress();
    }
    ClearBufferedInput();
    ActiveActionId = NAME_None;
    ActiveInstanceId = 0;
    ActiveDodgeDirection = FVector::ZeroVector;
    NotifyAction(ActionId, InstanceId, Event);
}

// 将动作编号、实例编号和生命周期事件写入日志并广播。
void UCombatComponent::NotifyAction(FName ActionId, int64 InstanceId, ECombatActionEvent Event)
{
    UE_LOG(LogPGRCombat, Display, TEXT("Combat action %s Action=%s Instance=%lld"),
           *UEnum::GetValueAsString(Event), *ActionId.ToString(), InstanceId);
    OnActionChanged.Broadcast(ActionId, InstanceId, Event);
    // 监听者可能同步打断或替换本招。只为仍有效的起播实例提交角色规则。
    if (Event == ECombatActionEvent::Started && ActiveInstanceId == InstanceId && ScriptHost)
    {
        ScriptHost->ActionStarted.ExecuteIfBound(this, ActionId, InstanceId);
    }
}
