#include "Combat/NanamiStrike.h"

namespace NanamiStrike
{
    TConstArrayView<FWindow> GetStrikeWindows()
    {
        static constexpr FWindow Data[] = {
#include "Combat/NanamiStrikeWindows.inl"
        };
        return Data;
    }

    int32 ResolveSkill(FName Action, int32 Pings, int32 Ultimate)
    {
        if (Action == TEXT("Attack12") || Action == TEXT("Attack22"))
            return Pings >= 1 && Pings <= 3 ? (Action == TEXT("Attack12") ? 130806 : 130812) + Pings : 0;
        if (Action == TEXT("Attack51")) return Ultimate == 130837 || Ultimate == 130839 ? Ultimate : 0;
        if (Action == TEXT("Attack52")) return Ultimate == 130836 ? Ultimate : 0;
        static const TMap<FName, int32> Skills = {
            {TEXT("Attack01"), 130801}, {TEXT("Attack02"), 130802}, {TEXT("Attack03"), 130803},
            {TEXT("Attack04"), 130804}, {TEXT("Attack11"), 130811}, {TEXT("Attack21"), 130810},
            {TEXT("YellowSwordToAxe"), 130816}, {TEXT("YellowAxeToSword"), 130812},
            {TEXT("Attack44"), 130831}, {TEXT("Attack47"), 130834}, {TEXT("Attack48"), 130835},
            {TEXT("Attack42"), 130846}, {TEXT("Attack61"), 130853}, {TEXT("Attack62"), 130854},
            {TEXT("Attack63"), 130855}, {TEXT("Attack64"), 130856}
        };
        return Skills.FindRef(Action);
    }

    bool FWindow::Contains(const FTransform& Origin, const FVector& Target, float Radius) const
    {
        // Local UE X is forward. Table X is lateral; table Y is forward.
        const FVector Local = Origin.InverseTransformPositionNoScale(Target);
        const double Forward = Local.X - Offset;
        if (Shape == 2) return Forward * Forward + Local.Y * Local.Y <= FMath::Square(SizeX + Radius);
        const double DX = FMath::Max(0., FMath::Abs(Forward) - .5 * SizeY);
        const double DY = FMath::Max(0., FMath::Abs(Local.Y) - .5 * SizeX);
        return DX * DX + DY * DY <= FMath::Square(Radius);
    }

    int32 FWindow::Damage(double Attack, int32 BonusPercent, int32 Shred, int32 Armor,
        int32 ResistBP, int32 ReductionBP) const
    {
        // Attribute 32 and elemental resistance are distinct. Apply the debuff
        // to its own attribute before multiplying. Retain sub-percent growth.
        const int32 Element = FMath::Max(0, 10000 - ResistBP + 100 * Shred);
        const int32 Taken = FMath::Max(0, 10000 - ReductionBP + 100 * Armor);
        const double Scaled = Attack * Ratio * (100 + BonusPercent) * Element * Taken / 1.e14;
        return FMath::RoundToInt32(FMath::Min(Scaled, double(MAX_int32)));
    }

    void FTrack::Begin(int32 Skill, const FTransform& Origin)
    {
        Projectiles.Reset();
        PriorPose = Origin;
        PriorFrame = -1.f;
        for (const FWindow& Window : GetStrikeWindows())
            if (Window.Skill == Skill) Projectiles.Add(FProjectile{&Window, Origin});
    }

    void FTrack::Advance(float Frame, const FTransform& Pose, const FVector& Target, float Radius, bool bEnhanced,
        TFunctionRef<void(const FWindow&, int32, int32, const FTransform&)> OnHit)
    {
        if (Frame < 0.f || Frame <= PriorFrame) return;
        const int32 Last = FMath::FloorToInt(Frame + KINDA_SMALL_NUMBER);
        // Walk all crossed frames in emission order. No timer can leak into a later combo or exit section.
        for (int32 At = FMath::FloorToInt(PriorFrame + KINDA_SMALL_NUMBER) + 1; At <= Last; ++At)
        {
            FTransform Sample;
            Sample.Blend(PriorPose, Pose, FMath::Clamp((At - PriorFrame) / (Frame - PriorFrame), 0.f, 1.f));
            for (FProjectile& P : Projectiles)
            {
                const FWindow& W = *P.Window;
                if (At < W.Start || At > W.Start + W.Life || P.Hits >= W.Limit || At < P.Next) continue;
                if (At == W.Start) P.Anchor = Sample;
                if (W.IsExtra() && !bEnhanced) continue;
                const FTransform& Emitter = W.Follow ? Sample : P.Anchor;
                if (!W.Contains(Emitter, Target, Radius)) continue;
                P.Next = At + W.Interval;
                OnHit(W, At, ++P.Hits, Emitter);
            }
        }
        PriorFrame = Frame;
        PriorPose = Pose;
    }
}
