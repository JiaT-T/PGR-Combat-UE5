#include "Combat/NanamiOrbComponent.h"
#include "Combat/NanamiFormComponent.h"

#include "Combat/CombatComponent.h"
#include "Training/NanamiDefenseComponent.h"
#include "Engine/World.h"
#include "Motion/CombatMotionComponent.h"
#include "TimerManager.h"
#include "GameFramework/Actor.h"
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "GameFramework/Pawn.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UI/NanamiTrainingGM.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogNanamiOrbs, Log, All);

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
bool UNanamiOrbComponent::SetTrainingStock(ENanamiOrbColor Color, int32 Count)
{
    if (!NanamiTrainingGM::IsAllowed(Cast<APawn>(GetOwner()))
        || (Color != ENanamiOrbColor::Red && Color != ENanamiOrbColor::Blue)) return false;

    const bool bRed = Color == ENanamiOrbColor::Red;
    int32& Stock = bRed ? OrbState.RedStock : OrbState.BlueStock;
    const int32 Other = bRed ? OrbState.BlueStock : OrbState.RedStock;
    const int32 NewStock = FMath::Clamp(Count, 0, MaxStock - Other);
    if (Stock == NewStock) return false;
    Stock = NewStock;
    OnOrbStateChanged.Broadcast(OrbState);
    return true;
}
#endif

void UNanamiOrbComponent::BeginPlay()
{
    Super::BeginPlay();
    Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
    ResetTrainingStock();
}

void UNanamiOrbComponent::ResetTrainingStock()
{
    GetWorld()->GetTimerManager().ClearAllTimersForObject(this);
    LastHitAt = MatrixReadyAt = GuardReadyAt = CrystalProtectionEnd = 0.;
    LastGuardInstance = LastPings = 0;
    OrbState = FNanamiOrbState();
    LastAppliedInstanceId = 0;
    int32 Seed = FMath::Rand();
    bool bTraining = false;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    FParse::Value(FCommandLine::Get(), TEXT("NanamiOrbSeed="), Seed);
    bTraining = FParse::Param(FCommandLine::Get(), TEXT("NanamiTrainingPreset"));
#endif
    BallRandom.Initialize(Seed);
    if (bTraining)
    {
        AddBalls(ENanamiOrbColor::Red, InitialRedStock);
        AddBalls(ENanamiOrbColor::Blue, InitialBlueStock);
    }
    else
    {
        // 100033 通用开局 0..3，130820 入场一球，100089 终阶解放首次入战同色三球。
        // 180802 将普通随机球和第三色限制在红蓝两种。只在角色初始化发放，不随控制权反复发放。
        for (int32 Index = 0; Index < 4; ++Index) AddBalls(RandomColor(), 1);
        AddBalls(RandomColor(), 1);
        AddBalls(RandomColor(), 3);
    }
    OrbState.Stars = bRefillTrainingStars ? 2 : FMath::Clamp(InitialStars, 0, 2);
    UE_LOG(LogNanamiOrbs, Display, TEXT("Entry seed=%d red=%d blue=%d training=%d"),
        Seed, OrbState.RedStock, OrbState.BlueStock, bTraining);
    OnOrbStateChanged.Broadcast(OrbState);
}

void UNanamiOrbComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    Combat = nullptr;
    GetWorld()->GetTimerManager().ClearAllTimersForObject(this);
    Super::EndPlay(EndPlayReason);
}

ENanamiOrbColor UNanamiOrbComponent::RandomColor()
{
    return BallRandom.RandRange(0, 1) == 0 ? ENanamiOrbColor::Red : ENanamiOrbColor::Blue;
}

void UNanamiOrbComponent::AddBalls(ENanamiOrbColor Color, int32 Count)
{
    const int32 Space = MaxStock - OrbState.RedStock - OrbState.BlueStock;
    int32& Stock = Color == ENanamiOrbColor::Red ? OrbState.RedStock : OrbState.BlueStock;
    Stock += FMath::Clamp(Count, 0, Space);
}

// 512326 -> 13081016. The two passes of 64910 each compare the
// current remainders again, so the second award can change color.
void UNanamiOrbComponent::GrantWeaponUltimateBalls()
{
    const int32 Before = OrbState.RedStock + OrbState.BlueStock;
    for (int32 I = 0; I < 2 && OrbState.RedStock + OrbState.BlueStock < MaxStock; ++I)
    {
        const int32 Red = OrbState.RedStock % 3;
        const int32 Blue = OrbState.BlueStock % 3;
        AddBalls(Red == Blue ? RandomColor() :
            (Red > Blue ? ENanamiOrbColor::Red : ENanamiOrbColor::Blue), 1);
    }
    if (Before != OrbState.RedStock + OrbState.BlueStock)
        OnOrbStateChanged.Broadcast(OrbState);
    UE_LOG(LogNanamiOrbs, Display, TEXT("Weapon balls before=%d red=%d blue=%d"),
        Before, OrbState.RedStock, OrbState.BlueStock);
}

void UNanamiOrbComponent::RegisterBasicHit()
{
    // 100051/1142、100052/1171、1174。多段命中只更新最近命中时间，不能重启 1.5 秒计时。
    if (!Combat) return;
    LastHitAt = GetWorld()->GetTimeSeconds();
    FTimerManager& Timers = GetWorld()->GetTimerManager();
    if (!Timers.IsTimerActive(HitTimer))
        Timers.SetTimer(HitTimer, this, &ThisClass::CheckHitWindow, 1.5f, true);
}

void UNanamiOrbComponent::CheckHitWindow()
{
    if (!Combat || Combat->GetCurrentLife() <= 0.f || GetWorld()->GetTimeSeconds() - LastHitAt >= 1.0)
    {
        GetWorld()->GetTimerManager().ClearTimer(HitTimer);
        return;
    }
    if (OrbState.RedStock + OrbState.BlueStock >= MaxStock) return;
    AddBalls(RandomColor(), 1);
    UE_LOG(LogNanamiOrbs, Display, TEXT("Hit award red=%d blue=%d"), OrbState.RedStock, OrbState.BlueStock);
    OnOrbStateChanged.Broadcast(OrbState);
}

float UNanamiOrbComponent::GetMatrixCooldown() const
{
    return float(FMath::Max(0., MatrixReadyAt - GetWorld()->GetTimeSeconds()));
}

bool UNanamiOrbComponent::TryGrantMatrixPing()
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < MatrixReadyAt) return false;
    MatrixReadyAt = Now + 12.0;
    OrbState.bRedTriplePing = OrbState.bBlueTriplePing = true;
    RefreshMatrixPing();
    OnOrbStateChanged.Broadcast(OrbState);
    if (auto* Defense = GetOwner()->FindComponentByClass<UNanamiDefenseComponent>())
        Defense->EnterMatrix();
    return true;
}

void UNanamiOrbComponent::RefreshMatrixPing()
{
    // 190833 只能刷新仍持有的 100072。两色共用一次有效三消。
    if (OrbState.bRedTriplePing)
        GetWorld()->GetTimerManager().SetTimer(MatrixTimer, this, &ThisClass::ClearMatrixPing, 10.f, false);
}

void UNanamiOrbComponent::ClearMatrixPing()
{
    OrbState.bRedTriplePing = OrbState.bBlueTriplePing = false;
    OnOrbStateChanged.Broadcast(OrbState);
}

bool UNanamiOrbComponent::HasGuardOpportunity_Implementation(ENanamiOrbColor Color) const
{
    if (!Combat || !Combat->GetActiveInstanceId() || Combat->GetActiveInstanceId() == LastGuardInstance ||
        GetWorld()->GetTimeSeconds() < GuardReadyAt) return false;
    const FName Action = Combat->GetActiveActionId();
    if (!((Color == ENanamiOrbColor::Red && Action == TEXT("Attack11")) ||
          (Color == ENanamiOrbColor::Blue && Action == TEXT("Attack21")))) return false;
    const auto* Motion = GetOwner()->FindComponentByClass<UCombatMotionComponent>();
    const float Position = Motion ? Motion->GetActionMontagePosition() : -1.f;
    // 64241 compares the integer skill frame, including all samples in frame 10.
    return Position >= 0.f && FMath::FloorToInt(Position * 20.f + UE_KINDA_SMALL_NUMBER) <= 10;
}

bool UNanamiOrbComponent::TryGuardContact(AActor* Source, int32 MissileId)
{
    // 64244/64245 只认 13082404 的耀雷冲击波。其它自伤、环境伤害和空挥不产生磐晶。
    const bool bMarkShockwave = MissileId == 13082404;
    if (!Combat || !IsValid(Source) || (!bMarkShockwave && Source == GetOwner())) return false;
    const auto Color = Combat->GetActiveActionId() == TEXT("Attack11") ? ENanamiOrbColor::Red : ENanamiOrbColor::Blue;
    if (!HasGuardOpportunity(Color)) return false;
    const int64 Opening = Combat->GetActiveInstanceId();
    if (!Combat->StartGuardResponse(Opening)) return false;
    LastGuardInstance = Opening;
    GuardReadyAt = GetWorld()->GetTimeSeconds() + .5;
    const int32 Previous = OrbState.Stars;
    OrbState.Stars = FMath::Min(2, OrbState.Stars + (bMarkShockwave ? 2 : 1));
    if (auto* Defense = GetOwner()->FindComponentByClass<UNanamiDefenseComponent>())
        Defense->Guarded(Source, bMarkShockwave, OrbState.Stars - Previous);
    OnOrbStateChanged.Broadcast(OrbState);
    return true;
}

bool UNanamiOrbComponent::HasCrystalProtection() const
{
    return GetWorld() && GetWorld()->GetTimeSeconds() < CrystalProtectionEnd;
}

int32 UNanamiOrbComponent::GetPingGroupSize(ENanamiOrbColor Color) const
{
    // 角色使用分色按钮。常规档位按该色可用的一至三颗结算，特殊三消在提交时单独校验。
    if (Color == ENanamiOrbColor::Red) return FMath::Min(3, OrbState.RedStock);
    if (Color == ENanamiOrbColor::Blue) return FMath::Min(3, OrbState.BlueStock);
    return 0;
}

void UNanamiOrbComponent::ApplyOrbResult(int64 InstanceId, ENanamiOrbColor Color, int32 SpentOrbs, int32 EffectivePings,
                                         int32 SpentStars, bool bOpening)
{
    if (!Combat || Combat->GetActiveInstanceId() != InstanceId || InstanceId <= LastAppliedInstanceId) return;
    const bool bRed = Color == ENanamiOrbColor::Red;
    const FName ExpectedAction = bOpening ? (bRed ? TEXT("Attack11") : TEXT("Attack21"))
                                         : (bRed ? TEXT("Attack12") : TEXT("Attack22"));
    const int32 Group = GetPingGroupSize(Color);
    if (ExpectedAction != Combat->GetActiveActionId() || !Group) return;
    const bool bMatrix = OrbState.bRedTriplePing;
    if (bOpening)
    {
        if (SpentOrbs || EffectivePings || SpentStars) return;
    }
    else if (!(bRed ? OrbState.bRedFollowUp : OrbState.bBlueFollowUp) ||
        SpentOrbs != (bMatrix ? 1 : Group) || EffectivePings != (bMatrix ? 3 : Group) ||
        SpentStars != FMath::Min(1, OrbState.Stars)) return;

    LastAppliedInstanceId = InstanceId;
    LastPings = EffectivePings;
    if (bOpening)
    {
        SetFollowUp(Color, true);
    }
    else
    {
        int32& Stock = bRed ? OrbState.RedStock : OrbState.BlueStock;
        Stock -= SpentOrbs;
        OrbState.Stars -= SpentStars;
        // 180840/180841，消耗一层后持续 1.2 秒。重复触发不叠加倍率。
        if (SpentStars) CrystalProtectionEnd = GetWorld()->GetTimeSeconds() + 1.2;
        FTimerManager& Timers = GetWorld()->GetTimerManager();
        if (bMatrix)
        {
            Timers.ClearTimer(MatrixTimer);
            OrbState.bRedTriplePing = OrbState.bBlueTriplePing = false;
        }

        // 1015980–1015990。第一次二段开 180843，下一次红/蓝二段清除两色资格。
        // 磐晶力场 1308120 单独消耗，不代替 SS 的一次直出。
        auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
        if (Form && Form->HasSS() && !Timers.IsTimerActive(DirectTimer))
        {
            Timers.SetTimer(DirectTimer, this, &ThisClass::ClearDirectFollowUp, FollowUpDuration, false);
            SetBothFollowUps(true);
        }
        else
        {
            Timers.ClearTimer(DirectTimer);
            SetBothFollowUps(false);
        }
        // 180800/64553–64558 → 130860000。当前执行表的一、二消与技能说明 15/30 不一致。
        constexpr float StarlightByPing[] = {0.f, 10.f, 20.f, 50.f};
        constexpr int32 EnergyByPing[] = {0, 3, 7, 12};
        if (Form) Form->AddStarlight(StarlightByPing[EffectivePings]);
        Combat->AddUltimateSP(EnergyByPing[EffectivePings]);
    }
    UE_LOG(LogNanamiOrbs, Display, TEXT("%s orb instance=%lld spent=%d pings=%d red=%d blue=%d stars=%d redFollow=%d blueFollow=%d"),
           *StaticEnum<ENanamiOrbColor>()->GetNameStringByValue(static_cast<int64>(Color)), InstanceId, SpentOrbs, EffectivePings,
           OrbState.RedStock, OrbState.BlueStock, OrbState.Stars, OrbState.bRedFollowUp, OrbState.bBlueFollowUp);
    OnOrbStateChanged.Broadcast(OrbState);
    if (bRefillTrainingStars && SpentStars > 0 && OrbState.Stars == 0)
    {
        OrbState.Stars = 2;
        OnOrbStateChanged.Broadcast(OrbState);
    }
}

void UNanamiOrbComponent::SetBothFollowUps(bool bEnabled)
{
    FTimerManager& Timers = GetWorld()->GetTimerManager();
    Timers.ClearTimer(RedFollowUpTimer);
    Timers.ClearTimer(BlueFollowUpTimer);
    OrbState.bRedFollowUp = OrbState.bBlueFollowUp = bEnabled;
}

void UNanamiOrbComponent::ClearDirectFollowUp()
{
    SetBothFollowUps(false);
    OnOrbStateChanged.Broadcast(OrbState);
}

// 每色独立计时；刷新一种颜色不会推迟另一种颜色自然到期。
void UNanamiOrbComponent::SetFollowUp(ENanamiOrbColor Color, bool bEnabled)
{
    FTimerHandle* Timer;
    switch (Color)
    {
    case ENanamiOrbColor::Red:
        OrbState.bRedFollowUp = bEnabled;
        Timer = &RedFollowUpTimer;
        break;
    case ENanamiOrbColor::Blue:
        OrbState.bBlueFollowUp = bEnabled;
        Timer = &BlueFollowUpTimer;
        break;
    default:
        return;
    }

    FTimerManager& Timers = GetWorld()->GetTimerManager();
    if (bEnabled)
    {
        Timers.SetTimer(*Timer, FTimerDelegate::CreateUObject(this, &ThisClass::ExpireFollowUp, Color), FollowUpDuration, false);
    }
    else
    {
        Timers.ClearTimer(*Timer);
    }
}

// 到期时按回调携带的颜色收回该色二段，并通知 HUD。
void UNanamiOrbComponent::ExpireFollowUp(ENanamiOrbColor Color)
{
    SetFollowUp(Color, false);
    OnOrbStateChanged.Broadcast(OrbState);
}
