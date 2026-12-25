#include "Combat/NanamiStrike.h"

namespace NanamiStrike
{
    FContactTiming ContactTiming(int32 Missile)
    {
        // ChangeTimeScale, local 20 Hz ticks. A shake without these magic
        // rows must not stretch an attack, even on a high-damage contact.
        constexpr FTimeScale Half{.5f, 2};       // 200002
        constexpr FTimeScale Heavy{.3f, 3};      // 200003
        constexpr FTimeScale StopOne{0.f, 1};    // 200101
        constexpr FTimeScale StopTwo{0.f, 2};    // 200102
        switch (Missile)
        {
        case 13080402: case 13080403: return {Heavy, {}};
        case 13081002: return {{}, StopTwo};
        case 13084603: return {StopOne, StopOne};
        case 13084604: return {StopTwo, StopOne};
        case 13085302: case 13085503: return {{}, Half};
        case 13085403: return {Half, Half};
        case 13085603: return {Half, StopOne};
        default: return {};
        }
    }

    FVector LimitTravel(const FVector& Delta, const FVector& ToTarget, double Clearance)
    {
        // First contact of the swept footprint. Project only the inward part
        // of the remainder out of the surface. Keep tangential motion and Z.
        const FVector Move(Delta.X, Delta.Y, 0.);
        const FVector Center(ToTarget.X, ToTarget.Y, 0.);
        const double LengthSq = Move.SizeSquared();
        const double Along = FVector::DotProduct(Center, Move);
        if (Along <= 0. || LengthSq <= UE_SMALL_NUMBER) return Delta;
        const double Gap = Center.SizeSquared() - Clearance * Clearance;
        const double Disc = Along * Along - LengthSq * Gap;
        if (Disc <= 0.) return Delta;
        const double Fraction = FMath::Max(0., (Along - FMath::Sqrt(Disc)) / LengthSq);
        if (Fraction >= 1.) return Delta;
        const FVector Normal = (Center - Move * Fraction).GetSafeNormal();
        return Delta - Normal * (FMath::Max(0., FVector::DotProduct(Move, Normal)) * (1. - Fraction));
    }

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

    void FTrack::Begin(int32 Skill, const FTransform& Origin, TConstArrayView<FWindow> Windows)
    {
        Projectiles.Reset();
        PriorPose = Origin;
        PriorFrame = -1.f;
        for (const FWindow& Window : Windows)
            if (Window.Skill == Skill) Projectiles.Add(FProjectile{&Window, Origin});
    }

    void FTrack::Advance(float Frame, const FTransform& Pose, const FVector& Target, float Radius, bool bEnhanced,
        TFunctionRef<void(const FWindow&, int32, int32, const FTransform&)> OnHit)
    {
        if (Frame < 0.f || Frame < PriorFrame) return;
        if (Frame == PriorFrame)
        {
            // A frozen montage does not replay a hit. Keep the latest positions
            // so unfreezing never sweeps across the entire pause.
            PriorPose = Pose;
            PriorTarget = Target;
            return;
        }
        const int32 Last = FMath::FloorToInt(Frame + KINDA_SMALL_NUMBER);
        // Walk all crossed frames in emission order. No timer can leak into a later combo or exit section.
        for (int32 At = FMath::FloorToInt(PriorFrame + KINDA_SMALL_NUMBER) + 1; At <= Last; ++At)
        {
            FTransform Sample;
            const float Alpha = FMath::Clamp((At - PriorFrame) / (Frame - PriorFrame), 0.f, 1.f);
            Sample.Blend(PriorPose, Pose, Alpha);
            const FVector Receiver = PriorFrame < 0.f ? Target : FMath::Lerp(PriorTarget, Target, Alpha);
            for (FProjectile& P : Projectiles)
            {
                const FWindow& W = *P.Window;
                if (At < W.Start || At > W.Start + W.Life || P.Hits >= W.Limit || At < P.Next) continue;
                if (At == W.Start) P.Anchor = Sample;
                if (W.IsExtra() && !bEnhanced) continue;
                const FTransform& Emitter = W.Follow ? Sample : P.Anchor;
                if (!W.Contains(Emitter, Receiver, Radius)) continue;
                P.Next = At + W.Interval;
                OnHit(W, At, ++P.Hits, Emitter);
            }
        }
        PriorFrame = Frame;
        PriorPose = Pose;
        PriorTarget = Target;
    }
}
