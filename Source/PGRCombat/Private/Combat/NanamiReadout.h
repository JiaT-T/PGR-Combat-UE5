#pragma once

#include "CoreMinimal.h"

namespace NanamiStrike
{
    // FightRollChar uses separate rows for the attribute and its secondary damage.
    enum class ERoll : uint8 { Normal, Electric, Fire, BurnDamage, NormalMyself };

    struct FRoll
    {
        FVector Origin;
        FVector2f Offset;
        double Start;
        int32 Amount;
        ERoll Kind;
        float Direction;

        bool IsIncoming() const { return Kind == ERoll::NormalMyself; }
        double Lifetime() const { return IsIncoming() ? .75 : .5; }
    };

    // Positions are in the original 1080-high UI reference space. Only the
    // vertical offset may change when a projected number intersects another row.
    struct FRollLayout
    {
        struct FBounds { double Left, Top, Right, Bottom; };
        TArray<FBounds, TInlineAllocator<8>> Occupied;
        double Place(double Left, double Right, double Y, double Height);
    };

    // A per-pawn history of settled damage. No gameplay RNG, damage or SP writes.
    class FReadout
    {
    public:
        static constexpr double ComboDuration = 3.;
        static constexpr double ShakeDuration = .2;
        static constexpr float ShakeRange = 5.f;
        int32 Combo(double Now) const { return Now - LastStrike < ComboDuration ? Count : 0; }
        double SinceStrike(double Now) const { return Now - LastStrike; }
        TConstArrayView<FRoll> Numbers() const { return Active; }
        void Expire(double Now);
        void Clear(bool bIncludePlayer = true);
        void Add(double Now, ERoll Kind, int32 Damage, const FVector& Origin, bool bStrike, bool bShow);

    private:
        TArray<FRoll> Active;
        double LastStrike = -ComboDuration;
        int32 Count = 0;
        FRandomStream Scatter{1308};
    };
}
