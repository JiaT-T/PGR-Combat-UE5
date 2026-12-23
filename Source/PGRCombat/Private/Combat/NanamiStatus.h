#pragma once

#include "CoreMinimal.h"

namespace NanamiStrike
{
    bool IsFireDamage(int32 Magic);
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

    // HpTopNormalTemplate/PanelZhuangjiaDebuff is a single slot. FightConfig
    // selects Buff.GroupIds (211|226|250), never NpcAffix.TranslateId.
    struct FArmorAffix
    {
        int32 Buff = 0;
        double Left = 0.;
        double Duration = 0.;
        bool bPojia = false;
        bool Set(int32 BuffId, bool bApplied);
        bool IsActive() const { return Left > 0.; }
    };

    struct FReceiverStatus
    {
        FAccumulator Heat;
        FArmorAffix Special;
        static constexpr float ResistDuration = 2.f;
        static constexpr float ArmorDuration = 5.f;
        double ThunderLeft = 0.;
        double FireLeft = 0.;
        double ArmorLeft = 0.;
        double ThunderSpan = ResistDuration;
        double FireSpan = ResistDuration;

        FDamageModifiers BeforeDamage(int32 Magic, bool bSSS, bool bWeapon = false);
        void Advance(double Delta, TFunctionRef<void(int32)> Pulse);
    };

    // The screen transition, the weapon lifetime and receiver time scale
    // are three separate schedules. 13083617 and 13083716/13083916 bind
    // to the casting skill and refresh 190873 every 20 Hz combat frame.
    struct FUltimateLag
    {
        float Step(int64 Active, FName Action, float Position, const FVector& Player,
            const FVector& Receiver, float Radius, float Delta, float MatrixRate);
        bool IsActive() const { return Left > 0.f; }

    private:
        int64 Cast = 0;
        FVector Center = FVector::ZeroVector;
        float Left = 0.f;
        int32 Last = -1;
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
