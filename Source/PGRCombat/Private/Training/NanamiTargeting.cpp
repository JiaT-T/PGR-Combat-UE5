#include "Training/NanamiTargeting.h"

namespace NanamiTargeting
{
namespace
{
    constexpr double SmartRange = 1500.;
    constexpr double ManualRange = 2000.;
    constexpr double PlayerRadius = 30.; // Npc 1308

    bool InAngle(const FVector& Forward, const FVector& ToEnemy, double Degrees)
    {
        return ToEnemy.IsNearlyZero() ||
            FVector::DotProduct(Forward, ToEnemy.GetSafeNormal2D()) >= FMath::Cos(FMath::DegreesToRadians(Degrees)) - UE_DOUBLE_SMALL_NUMBER;
    }
}

const FEnemy* FContext::Find(int32 Slot) const
{
    return Enemies.FindByPredicate([Slot](const FEnemy& Enemy) { return Enemy.Slot == Slot; });
}

FStickRule StickRule(double Held)
{
    // 979897–979915, 979928–979935. Range is expanded by both body radii.
    if (Held >= 2.) return {10., 50., 1500.};
    if (Held >= 1.) return {6., 40., 900.};
    if (Held >= .8) return {4., 30., 700.};
    return {1., 20., 500.};
}

double Score(double Distance, double Range, double Dot, double Weight)
{
    return -4. * Distance / Range + Weight * Dot;
}

bool IsAttack(ECommand Command)
{
    return Command == ECommand::Basic || Command == ECommand::Skill || Command == ECommand::Ultimate;
}

double TurnBudget(FName Section, double From, double To)
{
    auto Window = [From, To](int32 Frame, double Speed, double Duration)
    {
        const double Start = Frame / 20.;
        const double Inside = FMath::Min(To, Start + Duration) - FMath::Max(From, Start);
        return Speed * FMath::Max(0., Inside);
    };
    // SkillKeyframe 130846, 130810, 130830–34. Do not add continuous
    // tracking to either four-hit basic chain.
    if (Section == TEXT("Attack42")) return Window(0, 1200., .1) + Window(24, 1200., .1);
    if (Section == TEXT("Attack21")) return Window(7, 1000., .2);
    if (Section == TEXT("Attack44") || Section == TEXT("Attack47")) return Window(0, 480., 1.);
    if (Section == TEXT("Attack45")) return Window(8, 1000., .2);
    return 0.;
}

double CastYawStep(FName Section, double From, double To, double DeltaYaw)
{
    if (To <= From || 1. - FMath::Cos(FMath::DegreesToRadians(DeltaYaw)) < .00001) return 0.;
    // 130830 and 130833 use SkillFaceType 2. It resolves the live target
    // every frame, before the type 4 Turn / DynamicTurn dispatch.
    if (Section == TEXT("Attack43") || Section == TEXT("Attack46")) return DeltaYaw;

    const double Budget = TurnBudget(Section, From, To);
    if (Budget <= 0.) return 0.;
    const bool bBlue = Section == TEXT("Attack21");
    if (!bBlue && Section != TEXT("Attack45"))
        return FMath::Clamp(DeltaYaw, -Budget, Budget);

    // DynamicTurn|1000|0.2|0|1|4 (130810) and ...|3 (130832). The last
    // field fixes the turn side. Recompute the angular velocity from the
    // remaining arc and time, then apply the speed cap.
    const double Sign = bBlue ? -1. : 1.;
    double Arc = Sign * DeltaYaw;
    if (Arc < 0.) Arc += 360.;
    constexpr double HalfTurnMargin = 0.2 * 180. / UE_DOUBLE_PI;
    if (FMath::Abs(Arc - 180.) < HalfTurnMargin) Arc = 180. - HalfTurnMargin;
    const double Start = (bBlue ? 7. : 8.) / 20.;
    const double Remaining = Start + .2 - FMath::Max(Start, From);
    const double Dt = Budget / 1000.;
    return Sign * FMath::Min(Budget, Arc * Dt / FMath::Max(Dt, Remaining));
}

void FSelection::Reset(EMode InMode)
{
    const uint32 NextRevision = Revision + 1;
    *this = FSelection();
    Mode = InMode;
    bManual = Mode == EMode::Manual;
    Revision = NextRevision;
}

void FSelection::ClearSearcher()
{
    Visited.Reset();
    PreviousManual = INDEX_NONE;
}

void FSelection::Invalidate(int32 Slot)
{
    if (Slot == INDEX_NONE) return;
    if (Slot == Focus) SetFocus(INDEX_NONE, 0.);
    if (Slot == Candidate) Candidate = INDEX_NONE;
    if (Slot == Fight) Fight = INDEX_NONE;
    if (Slot == PreviousManual) PreviousManual = INDEX_NONE;
    Visited.RemoveSingle(Slot);
}

void FSelection::SetFocus(int32 Slot, double Now, bool bChangedMode)
{
    if (Slot == Focus && !bChangedMode) return;
    // 980227 plays an intro. 980241 changing directly between enemies
    // sends 100042 / 100041 only. 979852 converts smart to red in place.
    bIntro = Slot != INDEX_NONE && (Focus == INDEX_NONE || bChangedMode);
    if (Slot != INDEX_NONE && Focus != INDEX_NONE && Slot != Focus) LastSwitch = Now;
    Focus = Slot;
    FocusTime = Now;
    ++Revision;
    bExtended = false;
}

int32 FSelection::Search(const FContext& Frame, bool bUseSearcher, double Weight) const
{
    // DoSearchNpcEx uses the movement byte only when it is valid. The
    // persistent NpcSearcher additionally falls back to NPC forward.
    const FVector Axis = (bUseSearcher && Frame.Move.IsNearlyZero() ? Frame.Facing : Frame.Move).GetSafeNormal2D();
    const double Range = bUseSearcher ? ManualRange : SmartRange;
    double Best = -DBL_MAX;
    int32 Pick = INDEX_NONE;
    for (const FEnemy& Enemy : Frame.Enemies)
    {
        if (bUseSearcher && Visited.Contains(Enemy.Slot)) continue;
        const FVector Offset = Enemy.Position - Frame.Origin;
        const double Distance = Offset.Size2D();
        if (Distance > Range) continue;
        const double Dot = FVector::DotProduct(Axis, Offset.GetSafeNormal2D());
        const double Value = Score(Distance, Range, Dot, Weight);
        // Manual sort breaks ties by NPC id. Slots are allocated in spawn order.
        if (Value > Best || (bUseSearcher && Value == Best && Enemy.Slot < Pick))
        {
            Best = Value;
            Pick = Enemy.Slot;
        }
    }
    return Pick;
}

int32 FSelection::Next(const FContext& Frame)
{
    // UpdateNpcSearcher skips all results already consumed. On wrap it
    // retains the last result, unless it is the only remaining choice.
    int32 Pick = Search(Frame, true, 1.);
    if (Pick == INDEX_NONE)
    {
        Visited.Reset();
        if (PreviousManual != INDEX_NONE) Visited.Add(PreviousManual);
        Pick = Search(Frame, true, 1.);
        if (Pick == INDEX_NONE)
        {
            Visited.Reset();
            Pick = Search(Frame, true, 1.);
        }
    }
    if (Pick != INDEX_NONE)
    {
        PreviousManual = Pick;
        Visited.AddUnique(Pick);
    }
    return Pick;
}

void FSelection::Step(const FContext& Frame, ECommand Command)
{
    const double Now = Frame.Now;
    const FVector Move = Frame.Move.GetSafeNormal2D();
    const bool bMoving = !Move.IsNearlyZero();
    if (!bMoving || LastMove.IsNearlyZero() || !InAngle(LastMove, Move, 60.)) MoveStart = Now;
    LastMove = Move;
    const bool bCast = IsAttack(Command);
    const bool bDodge = Command == ECommand::Dodge || Frame.bDodging;
    if (!Frame.Find(Focus)) Invalidate(Focus);
    if (!Frame.Find(Candidate)) Invalidate(Candidate);
    if (!Frame.Find(Fight)) Invalidate(Fight);

    if (Command == ECommand::Release && Mode != EMode::Smart)
    {
        bManual = Mode == EMode::Manual;
        SetFocus(INDEX_NONE, Now);
        Candidate = INDEX_NONE;
        ClearSearcher();
        return;
    }

    const bool bTap = Command == ECommand::Tap && Mode != EMode::Smart;
    const bool bPin = bTap && !bManual && Focus != INDEX_NONE;
    if (bTap) bManual = true;
    if (bManual)
    {
        if (bPin)
        {
            Candidate = Focus;
            PreviousManual = Focus;
            Visited.AddUnique(Focus);
        }
        else if (bTap || Candidate == INDEX_NONE || (Focus == INDEX_NONE && !Frame.bInSkill))
        {
            if (Focus == INDEX_NONE && !Frame.bInSkill) ClearSearcher();
            const int32 Pick = Next(Frame);
            if (Pick != INDEX_NONE) Candidate = Pick;
        }
    }
    else if (!Frame.bHit)
    {
        // Without a camera subject, ordinary non-cast frames discard 2#2002
        // (979825). With a subject, changing it requires the stick gates.
        if (Focus == INDEX_NONE && !Frame.bInSkill) Candidate = INDEX_NONE;
        if (Candidate == INDEX_NONE)
        {
            Candidate = bDodge && !bMoving && Focus != INDEX_NONE ? Focus : Search(Frame, false, bMoving ? 1. : 10.);
        }
        else if (bMoving && !bDodge)
        {
            const FStickRule Rule = StickRule(Now - MoveStart);
            const FEnemy* Pick = Frame.Find(Search(Frame, false, Rule.Weight));
            if (Pick)
            {
                const FVector ToEnemy = Pick->Position - Frame.Origin;
                if (ToEnemy.Size2D() <= PlayerRadius + Pick->Radius + Rule.Range && InAngle(Move, ToEnemy, Rule.Angle))
                    Candidate = Pick->Slot;
            }
        }
    }

    // 980062–980070. Fight target times out independently of the camera.
    if (bCast || Frame.bInSkill || bDodge || Frame.bHit || bMoving || FightExpire < 0.)
    {
        FightExpire = Now + 3.;
        Fight = Candidate;
    }
    else if (Now >= FightExpire) Fight = INDEX_NONE;

    if (bManual)
    {
        if ((bTap || bCast) && Candidate != INDEX_NONE) SetFocus(Candidate, Now, bPin);
        return;
    }

    // 980135/140/143. A dodge can maintain an existing focus only.
    if (bCast || Frame.bHit || ((Frame.bInSkill || bDodge) && (!bDodge || Focus != INDEX_NONE)))
    {
        Expire = Now + 4.;
        bExtended = false;
    }
    else if (Frame.bRunning && !bExtended)
    {
        if (const FEnemy* Locked = Frame.Find(Focus))
        {
            const FVector Delta = Locked->Position - Frame.Origin;
            const bool bClose = Delta.Size2D() <= 400.;
            if (!InAngle(Frame.Facing.GetSafeNormal2D(), Delta, bClose ? 150. : 120.))
            {
                Expire = Now + (bClose ? 10. : 4.);
                bExtended = true;
            }
        }
    }

    // 1015901 -> 979684 -> 980118 throttles basic-attack camera switches.
    // Attack facing is always resolved separately, including during this gate.
    if (bCast && Candidate != INDEX_NONE &&
        (Focus == INDEX_NONE || Command != ECommand::Basic || Now - LastSwitch >= 1.))
    {
        SetFocus(Candidate, Now);
        if (Focus != INDEX_NONE && LastSwitch == Now) MoveStart = Now;
    }
    if (Now >= Expire || Candidate == INDEX_NONE) SetFocus(INDEX_NONE, Now);
}
}
