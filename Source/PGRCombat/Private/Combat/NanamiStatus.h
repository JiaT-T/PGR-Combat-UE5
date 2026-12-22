#pragma once

#include "CoreMinimal.h"

namespace NanamiStrike
{
    // Accumulator 100001. One receiver owns one gauge, including while burning.
    struct FAccumulator
    {
        static constexpr int32 Unit = 250;
        static constexpr int32 MaxStacks = 20;
        static constexpr int32 Seconds = 10;

        int32 Stacks() const { return Value / Unit; }
        bool IsBurning() const { return TicksLeft > 0; }
        float Remaining() const { return IsBurning() ? float((TicksLeft - 1 + UntilTick) / Seconds) : 0.f; }
        void Add(bool bSSS) { Value = FMath::Min(Unit * MaxStacks, Value + (bSSS ? 500 : 250)); }
        void Ignite();
        void Advance(double Delta, TFunctionRef<void(int32, double)> Pulse);

    private:
        int32 Value = 0;
        int32 TicksLeft = 0;
        double UntilTick = 0.;
    };

    struct FDamageModifiers
    {
        int32 Shred = 0;
        int32 Armor = 0;
    };

    struct FReceiverStatus
    {
        FAccumulator Heat;
        static constexpr float ResistDuration = 2.f;
        static constexpr float ArmorDuration = 5.f;
        double ThunderLeft = 0.;
        double FireLeft = 0.;
        double ArmorLeft = 0.;

        FDamageModifiers BeforeDamage(int32 Magic, bool bSSS);
        void Advance(double Delta, TFunctionRef<void(int32)> Pulse);
    };

    // Absolute schedule on the weapon left by the player. Replacing the receiver
    // must never restart a field, replay old ticks or move the emitter with it.
    struct FUltimateField
    {
        static constexpr int32 Pulses = 12;
        int64 Cast = 0;
        int32 Next = 0;
        void Advance(int64 Instance, double Age, TFunctionRef<void(int32)> Pulse);
    };
}
