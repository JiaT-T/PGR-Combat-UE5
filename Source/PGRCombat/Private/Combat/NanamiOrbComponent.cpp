#include "Combat/NanamiOrbComponent.h"
#include "Combat/NanamiFormComponent.h"

#include "Combat/CombatComponent.h"
#include "Training/NanamiDefenseComponent.h"
#include "Engine/World.h"
#include "Motion/CombatMotionComponent.h"
#include "GameFramework/Character.h"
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

UNanamiOrbComponent::UNanamiOrbComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
}

int64 UNanamiOrbComponent::FightFrame() const
{
    return NanamiResources::Frame(GetWorld()->GetTimeSeconds() - StartedAt);
}

FNanamiOrbState UNanamiOrbComponent::GetOrbState() const
{
    // Resolve expiries before queued input as well as on HUD ticks.
    if (!GetWorld()) return OrbState;
    const int64 Frame = FightFrame();
    FNanamiOrbState State = OrbState;
    State.bRedFollowUp = Frame < RedEnd;
    State.bBlueFollowUp = Frame < BlueEnd;
    State.bRedTriplePing = State.bBlueTriplePing = Matrix.CanSpend(Frame);
    return State;
}

void UNanamiOrbComponent::BeginPlay()
{
    Super::BeginPlay();
    Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
    ResetTrainingStock();
}

void UNanamiOrbComponent::ResetTrainingStock()
{
    StartedAt = GetWorld()->GetTimeSeconds();
    LastFrame = -1;
    RedEnd = BlueEnd = DirectEnd = GuardReadyAt = CrystalProtectionEnd = 0;
    Entry = {};
    Matrix = {};
    Hits = {};
    LastGuardInstance = LastPings = 0;
    OrbState = FNanamiOrbState();
    LastAppliedInstanceId = 0;
    int32 Seed = int32(FPlatformTime::Cycles());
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
        Entry.Prepare(BallRandom);
        Entry.Advance(0, BallRandom, [this](int32 Color, int32 N) { Grant(Color, N); });
    }
    OrbState.Stars = bRefillTrainingStars ? 2 : FMath::Clamp(InitialStars, 0, 2);
    UE_LOG(LogNanamiOrbs, Display, TEXT("Entry seed=%d red=%d blue=%d training=%d"),
        Seed, OrbState.RedStock, OrbState.BlueStock, bTraining);
    OnOrbStateChanged.Broadcast(OrbState);
}

void UNanamiOrbComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    Combat = nullptr;
    Hits = {};
    Entry = {};
    Super::EndPlay(EndPlayReason);
}

void UNanamiOrbComponent::Grant(int32 Color, int32 Count)
{
    if (Color == 1 || Color == 2)
        AddBalls(Color == 1 ? ENanamiOrbColor::Red : ENanamiOrbColor::Blue, Count);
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
    AdvanceResources();
    const int32 Before = OrbState.RedStock + OrbState.BlueStock;
    for (int32 I = 0; I < 2 && OrbState.RedStock + OrbState.BlueStock < MaxStock; ++I)
    {
        Grant(NanamiResources::WeaponBall(OrbState.RedStock, OrbState.BlueStock, BallRandom), 1);
    }
    if (Before != OrbState.RedStock + OrbState.BlueStock)
        OnOrbStateChanged.Broadcast(OrbState);
    UE_LOG(LogNanamiOrbs, Display, TEXT("Weapon balls before=%d red=%d blue=%d"),
        Before, OrbState.RedStock, OrbState.BlueStock);
}

void UNanamiOrbComponent::TickComponent(float DeltaTime, ELevelTick Type, FActorComponentTickFunction* Fn)
{
    Super::TickComponent(DeltaTime, Type, Fn);
    AdvanceResources();
}

void UNanamiOrbComponent::AdvanceResources()
{
    if (!Combat) return;
    const int64 Now = FightFrame();
    if (Now <= LastFrame) return;
    LastFrame = Now;
    const FNanamiOrbState Before = OrbState;
    if (Combat->GetCurrentLife() <= 0.f)
    {
        Entry = {};
        Hits = {};
    }
    else
    {
        const bool bEntering = Entry.Next < 6;
        Entry.Advance(Now, BallRandom, [this](int32 Color, int32 N) { Grant(Color, N); });
        if (bEntering && Entry.Next == 6)
            UE_LOG(LogNanamiOrbs, Display, TEXT("Entry complete frame=%lld triple=%d mapped=%d red=%d blue=%d"),
                Now, Entry.TripleMagic, Entry.ThirdColor, OrbState.RedStock, OrbState.BlueStock);
        if (Hits.Advance(Now) && OrbState.RedStock + OrbState.BlueStock < MaxStock)
        {
            Grant(Entry.Resolve(100035, 0, BallRandom), 1);
            UE_LOG(LogNanamiOrbs, Display, TEXT("Hit award red=%d blue=%d frame=%lld"),
                OrbState.RedStock, OrbState.BlueStock, Now);
        }
    }
    OrbState = GetOrbState();
    if (Before.RedStock != OrbState.RedStock || Before.BlueStock != OrbState.BlueStock ||
        Before.bRedFollowUp != OrbState.bRedFollowUp || Before.bBlueFollowUp != OrbState.bBlueFollowUp ||
        Before.bRedTriplePing != OrbState.bRedTriplePing)
        OnOrbStateChanged.Broadcast(OrbState);
}

void UNanamiOrbComponent::RegisterBasicHit()
{
    if (!Combat || Combat->GetCurrentLife() <= 0.f) return;
    AdvanceResources();
    Hits.Hit(FightFrame());
}

float UNanamiOrbComponent::GetMatrixCooldown() const
{
    return float(FMath::Max<int64>(0, Matrix.Ready - FightFrame())) / NanamiResources::Hz;
}

bool UNanamiOrbComponent::TryGrantMatrixPing()
{
    if (!Combat || Combat->GetCurrentLife() <= 0.f || !Matrix.Trigger(FightFrame())) return false;
    OrbState = GetOrbState();
    if (auto* Pawn = Cast<ACharacter>(GetOwner()))
        UNanamiDefenseComponent::Attach(*Pawn)->EnterMatrix();
    OnOrbStateChanged.Broadcast(OrbState);
    return true;
}

void UNanamiOrbComponent::RefreshMatrixPing()
{
    Matrix.Refresh(FightFrame());
}

bool UNanamiOrbComponent::HasGuardOpportunity_Implementation(ENanamiOrbColor Color) const
{
    if (!Combat || !Combat->GetActiveInstanceId() || Combat->GetActiveInstanceId() == LastGuardInstance ||
        FightFrame() < GuardReadyAt) return false;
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
    AdvanceResources();
    LastGuardInstance = Opening;
    GuardReadyAt = FightFrame() + 10;
    const int32 Previous = OrbState.Stars;
    OrbState.Stars = FMath::Min(2, OrbState.Stars + (bMarkShockwave ? 2 : 1));
    if (auto* Defense = GetOwner()->FindComponentByClass<UNanamiDefenseComponent>())
        Defense->Guarded(Source, bMarkShockwave, OrbState.Stars - Previous);
    OnOrbStateChanged.Broadcast(OrbState);
    return true;
}

bool UNanamiOrbComponent::HasCrystalProtection() const
{
    return GetWorld() && FightFrame() < CrystalProtectionEnd;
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
    const int64 Now = FightFrame();
    OrbState = GetOrbState();
    const bool bMatrix = Matrix.CanSpend(Now);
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
        (bRed ? RedEnd : BlueEnd) = Now + 3 * NanamiResources::Hz;
    }
    else
    {
        int32& Stock = bRed ? OrbState.RedStock : OrbState.BlueStock;
        Stock -= SpentOrbs;
        OrbState.Stars -= SpentStars;
        // 180840/180841，消耗一层后持续 1.2 秒。重复触发不叠加倍率。
        if (SpentStars) CrystalProtectionEnd = Now + 24;
        if (bMatrix) Matrix.TripleEnd = 0; // 68310 / 100073 consumes the shared grant once

        // 1015980–1015990. A new 180843 grants both follow-ups, a second use spends both.
        auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
        DirectEnd = Form && Form->HasSS() && Now >= DirectEnd ? Now + 3 * NanamiResources::Hz : 0;
        RedEnd = BlueEnd = DirectEnd;
        // 180800/64553–64558 → 130860000。当前执行表的一、二消与技能说明 15/30 不一致。
        constexpr float StarlightByPing[] = {0.f, 10.f, 20.f, 50.f};
        constexpr int32 EnergyByPing[] = {0, 3, 7, 12};
        if (Form) Form->AddStarlight(StarlightByPing[EffectivePings]);
        Combat->AddUltimateSP(EnergyByPing[EffectivePings]);
    }
    OrbState = GetOrbState();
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
