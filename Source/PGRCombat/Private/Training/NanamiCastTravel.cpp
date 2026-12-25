#include "Training/NanamiTargeting.h"

namespace NanamiTargeting
{
namespace
{
// SkillKeyframe Move | speed | seconds | acceleration. A RecordTarget on
// the same frame changes the speed calculation and the direction source.
// Times below are 20 Hz logic frames. All distances and speeds are in m.
struct FMoveKey
{
    FName Section;
    int32 Start, Length;
    double Speed, Acceleration, TrackDistance;
    int32 Record = 0;
    double SpeedCap = 0., Offset = 0.;
};

const FMoveKey MoveKeys[] = {
    {TEXT("Attack11"),          3,  1, 30., -10., 1.},       // 130811
    {TEXT("YellowAxeToSword"),  8,  1, 60., -10., 2., 2, 60., 0.}, // 130812
    {TEXT("Attack22"),          5,  2, 40., -10., 1.},       // 130813..15
    {TEXT("Attack43"),          5,  3, 20., -20., 2.},       // 130830, !1508140
    {TEXT("Attack45"),          0,  4,  6.,  -5., 2., 1, 8., -6.}, // 130832
    {TEXT("Attack46"),          5,  3, 35.,  40., 2.},       // 130833, !1508140
    {TEXT("Attack42"),          0, 13,  2.,  -5., 2., 13, 2., 2.}, // 130846
    {TEXT("Attack42"),         25,  1, 40.,  -5., 2., 1, 40., 2.},
    {TEXT("Attack62"),          4,  2, 40.,  -1., 2.},       // 130854
    {TEXT("Attack63"),          2, 16, 7.5,  -1., 1.},       // 130855
    {TEXT("Attack64"),         10,  2, 90., -40., 1.},       // 130856
};
// The training loadout does not grant 1508140 or 1508290. In particular
// 130816's conditional Move and RecordTarget are not unconditional dashes.
}

void FCastTravel::Begin(FName Section, const FVector& Origin, const FVector& Target)
{
    *this = FCastTravel();
    for (const FMoveKey& Key : MoveKeys)
    {
        if (Key.Section != Section) continue;
        Action = Section;
        PreviousTarget = Target;
        Direction = (Target - Origin).GetSafeNormal2D();
        // SkillMoveType 2. Both body radii and the positive track distance
        // shorten the initial goal. A point behind the caster is clamped.
        const double Reach = FVector::Dist2D(Origin, Target) - 100. * Key.TrackDistance - 30. - 80.;
        Goal = Origin + Direction * FMath::Max(0., Reach);
        return;
    }
}

FVector FCastTravel::Advance(double Time, const FVector& Origin, const FVector& Target)
{
    const double End = Time * 20.;
    if (Action.IsNone() || End < Position) return FVector::ZeroVector;
    if (End == Position)
    {
        PreviousTarget = Target;
        return FVector::ZeroVector;
    }
    FVector Added = FVector::ZeroVector;
    for (const FMoveKey& Key : MoveKeys)
    {
        if (Key.Section != Action || Key.Start <= Completed) continue;
        const double Last = FMath::Min(End - Key.Start, double(Key.Length));
        double Cursor = FMath::Max(0., Position - Key.Start);
        while (Last > Cursor)
        {
            const double Frame = FMath::FloorToDouble(Cursor);
            const double Until = FMath::Min(Last, Frame + 1.);
            const FVector Here = Origin + Added;
            double Step = Key.Speed / 20. + Key.Acceleration / 400. * (Frame - .5);
            // RecordTarget samples the opponent once per logic frame, not once
            // per rendered slice. The current target may shorten the approach
            // but cannot extend a cast past its original goal.
            const double Alpha = FMath::Clamp((Key.Start + Frame - Position) / (End - Position), 0., 1.);
            const FVector Aim = FMath::Lerp(PreviousTarget, Target, Alpha) - Here;
            if (Key.Record > 0)
            {
                if (Frame < Key.Record && Cursor == Frame)
                {
                    const double Distance = Aim.Size2D() * .01 - Key.Offset;
                    Direction = Aim.GetSafeNormal2D();
                    RecordedSpeed = FMath::Clamp(Distance / (Key.Length - Frame), 0., Key.SpeedCap / 20.);
                }
                Step = RecordedSpeed;
            }
            const double Request = 100. * Step * (Until - Cursor);
            const double ToGoal = FVector::DotProduct(Goal - Here, Direction);
            const double ToBody = FVector::DotProduct(Aim, Direction) - (100. * Key.TrackDistance + 30. + 80.);
            const double Remaining = FMath::Max(0., FMath::Min(ToGoal, ToBody));
            Added += Direction * FMath::Min(Request, Remaining);
            if (Request >= Remaining)
            {
                Completed = Key.Start;
                break;
            }
            Cursor = Until;
        }
    }
    PreviousTarget = Target;
    Position = End;
    return Added;
}
}
