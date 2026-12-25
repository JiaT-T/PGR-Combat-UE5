#pragma once

#include "CoreMinimal.h"

namespace GardenerCombat
{
    // 190839 is in the damage missile's Magic list. A confirmed hit
    // contributes one interval, never a free pull before first contact.
    struct FBluePull
    {
        void Begin(int32 Frame, const FVector& At)
        {
            Center = At;
            Cursor = Frame;
            End = Frame + 1;
        }

        FVector Advance(float Frame, const FVector& From)
        {
            const float Until = FMath::Min(Frame, End);
            if (Until <= Cursor) return FVector::ZeroVector;
            constexpr double Stop = 15., Speed = 1200.;
            const double Step = Speed * (Until - Cursor) / 20.;
            Cursor = Until;
            FVector Delta = Center - From;
            Delta.Z = 0.;
            const double Range = Delta.Size2D();
            return Range <= Stop ? FVector::ZeroVector : Delta * (FMath::Min(Step, Range - Stop) / Range);
        }

    private:
        FVector Center = FVector::ZeroVector;
        float Cursor = 0.f, End = 0.f;
    };

    // SkillKeyframe.Cast -> Missile -> Magic 190854, DragNpc 1|1|50|0.1.
    // Times in 20 Hz frames, lengths in UE centimetres. The drag emitters
    // have no damage, mark, gauge or hit events of their own.
    struct FGatherWindow
    {
        int32 Skill, Missile, Start, Life, Interval;
        float Radius, Offset;
        bool bFollow;
    };

    struct FGatherTrack
    {
        void Begin(int32 Skill, const FTransform& Origin)
        {
            *this = {};
            PriorPose = Origin;
            static constexpr FGatherWindow Data[] = {
                {130831, 13083111,  0, 30, 2, 1500.f, 200.f, true},
                {130834, 13083411,  0, 30, 2, 1500.f, 200.f, true},
                {130846, 13084624,  2, 12, 1, 3000.f, 700.f, false},
                {130846, 13084625, 27,  2, 1, 3000.f, 100.f, true}
            };
            for (const auto& W : Data)
                if (W.Skill == Skill) Windows[Count++] = &W;
        }

        // Sample using the caster's montage, including its pauses and cancels.
        // Each pulse controls just its own interval. Sweep the remaining distance
        // in smaller slices on fast displays and process skipped pulses on hitches.
        template<class ReadPosition, class Move>
        bool Advance(float Frame, const FTransform& Pose, float HitRadius, bool bEligible,
            ReadPosition&& Position, Move&& Sweep)
        {
            if (!Count || Frame <= PriorFrame) return false;
            bool bControlled = false;
            for (int32 Index = 0; Index < Count; ++Index)
            {
                const auto& W = *Windows[Index];
                float From = FMath::Max(PriorFrame, float(W.Start));
                const float End = FMath::Min(Frame, float(W.Start + W.Life));
                while (From < End)
                {
                    const int32 Pulse = (FMath::FloorToInt(From) - W.Start) / W.Interval;
                    const float To = FMath::Min(End, float(W.Start + (Pulse + 1) * W.Interval));
                    if (!Pulse && From == W.Start) Anchor = Sample(From, Frame, Pose);
                    if (From == W.Start + Pulse * W.Interval)
                    {
                        const FTransform Emitter = W.bFollow ? Sample(From, Frame, Pose) : Anchor;
                        Center = Emitter.TransformPositionNoScale({W.Offset, 0., 0.});
                        bCaptured = bEligible && FVector::DistSquared2D(Position(), Center)
                            <= FMath::Square(W.Radius + HitRadius);
                    }
                    if (!bEligible) bCaptured = false;
                    if (bCaptured)
                    {
                        bControlled = true;
                        const FVector Here = Position();
                        FVector Delta = Center - Here;
                        Delta.Z = 0.;
                        // Attack42's fixed forward collection volume also covers
                        // foes already between the player and the landing point.
                        // Gather laterally there without flinging them downrange.
                        if (!W.bFollow)
                        {
                            const FVector Axis = Anchor.GetUnitAxis(EAxis::X).GetSafeNormal2D();
                            const double Along = FVector::DotProduct(Here - Anchor.GetLocation(), Axis);
                            if (Along > 0. && Along < W.Offset) Delta -= Axis * (W.Offset - Along);
                        }
                        // UE interpretation of DragNpc's last two fields: maximum
                        // travel speed and stopping distance. Never overshoot.
                        constexpr double Speed = 5000., Stop = 10.;
                        const double Distance = Delta.Size2D();
                        if (Distance > Stop)
                        {
                            const double TravelCm = FMath::Min(Distance - Stop, Speed * (To - From) / 20.);
                            Sweep(Delta * (TravelCm / Distance), W.Missile, Pulse);
                        }
                    }
                    From = To;
                }
            }
            PriorFrame = Frame;
            PriorPose = Pose;
            return bControlled;
        }

    private:
        FTransform Sample(float At, float Frame, const FTransform& Pose) const
        {
            FTransform Result;
            Result.Blend(PriorPose, Pose, (At - PriorFrame) / (Frame - PriorFrame));
            return Result;
        }

        const FGatherWindow* Windows[2] = {};
        int32 Count = 0;
        float PriorFrame = 0.f;
        FTransform PriorPose = FTransform::Identity, Anchor = FTransform::Identity;
        FVector Center = FVector::ZeroVector;
        bool bCaptured = false;
    };
}
