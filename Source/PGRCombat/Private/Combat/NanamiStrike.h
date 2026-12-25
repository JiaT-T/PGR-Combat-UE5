#pragma once

#include "CoreMinimal.h"

namespace NanamiStrike
{
    // Npc 1308 / 92210. Only the hurt disk participates in missile tests.
    // BodyRadius (30/80 cm) remains the movement and targeting footprint.
    constexpr float PlayerHitRadius = 10.f;
    constexpr float GardenerHitRadius = 30.f;

    struct FTimeScale
    {
        float Rate = 1.f;
        int32 Frames = 0;
    };

    // Missile.MagicLauncherNpc and Missile.Magic use separate local clocks.
    struct FContactTiming
    {
        FTimeScale Launcher, Receiver;
    };
    FContactTiming ContactTiming(int32 Missile);
    FVector LimitTravel(const FVector& Delta, const FVector& ToTarget, double Clearance);

    // One projectile, not one damage event. Attack data is in 20 Hz frames and UE centimetres.
    struct FWindow
    {
        int32 Skill, Missile, Magic;
        int32 Start, Life, Interval, Limit;
        int32 Shape, SizeX, SizeY, Offset, Follow;
        int32 Ratio, HitCue, Shake, ShakeMs, Frequency;

        bool IsExtra() const { return Magic >= 130872 && Magic <= 130875; }
        bool Contains(const FTransform& Origin, const FVector& Target, float Radius) const;
        int32 Damage(double Attack, int32 BonusPercent, int32 Shred = 0, int32 Armor = 0,
            int32 ResistBP = 0, int32 ReductionBP = 0) const;
    };

    int32 ResolveSkill(FName Action, int32 Pings, int32 Ultimate);
    TConstArrayView<FWindow> GetStrikeWindows();

    // A track is scoped to a single attack instance and a single receiver. A missed
    // swing can still connect later during the lifetime of the projectile.
    struct FTrack
    {
        void Begin(int32 Skill, const FTransform& Origin, TConstArrayView<FWindow> Windows = GetStrikeWindows());
        void Advance(float Frame, const FTransform& Pose, const FVector& Target, float Radius, bool bEnhanced,
            TFunctionRef<void(const FWindow&, int32, int32, const FTransform&)> OnHit);

    private:
        struct FProjectile
        {
            const FWindow* Window;
            FTransform Anchor;
            int32 Hits = 0;
            int32 Next = 0;
        };
        TArray<FProjectile, TInlineAllocator<6>> Projectiles;
        FTransform PriorPose = FTransform::Identity;
        FVector PriorTarget = FVector::ZeroVector;
        float PriorFrame = -1.f;
    };
}
