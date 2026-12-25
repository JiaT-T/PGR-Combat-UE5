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

    // World-time windows affecting one receiver. Integrate the lowest active
    // rate between each change, including a boundary inside a rendered frame.
    struct FReceiverClock
    {
        void Defense(double SlowUntil, double MatrixUntil);
        void Slow(double From, double To, double Scale);
        void DiscardThrough(double Time)
        {
            Spans.RemoveAll([Time](const FSpan& Span) { return Span.End <= Time + UE_SMALL_NUMBER; });
        }
        double Seconds(double From, double To) const;
        double RateAt(double Time) const;

    private:
        struct FSpan { double Start, End, Rate; };
        TArray<FSpan, TInlineAllocator<4>> Spans;
    };

    // 13083617 and 13083716/13083916 bind to the skill and refresh 190873
    // every 20 Hz combat frame. A later placement never replays past contacts.
    struct FUltimateLag
    {
        void Step(int64 Active, FName Action, float Position, const FVector& Player,
            const FVector& Receiver, float Radius, double From, double Now, FReceiverClock& Clock);
        bool IsActive() const { return bActive; }

    private:
        int64 Cast = 0;
        FVector Center = FVector::ZeroVector;
        double Until = -1.;
        float Previous = 0.f;
        int32 Last = -1;
        bool bActive = false;
        bool bInside = false;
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
