#include "Combat/NanamiStatus.h"

namespace NanamiStrike
{
    void FAccumulator::Ignite()
    {
        // 13083913/14/15 each carry 130850. This is a 1 -> 2 transition,
        // not nine new ten-second timers.
        if (!Stacks() || IsBurning()) return;
        UntilTick = 1.;
        TicksLeft = Seconds;
    }

    void FAccumulator::Advance(double Delta, TFunctionRef<void(int32, double)> Pulse)
    {
        if (!IsBurning()) return;
        UntilTick -= Delta;
        while (TicksLeft && UntilTick <= UE_SMALL_NUMBER)
        {
            const int32 Count = Stacks();
            const double At = FMath::Min(Delta, Delta + UntilTick);
            UntilTick += 1.;
            if (!--TicksLeft) *this = {};
            Pulse(Count, At);
        }
    }

    bool IsFireDamage(int32 Magic)
    {
        return Magic == 130890 || Magic == 130891 || Magic == 130892 || Magic == 130893 ||
            Magic == 130897 || Magic == 130899 || Magic == 200213;
    }

    FDamageModifiers FReceiverStatus::BeforeDamage(int32 Magic, bool bSSS, bool bWeapon)
    {
        // 130822 is a whitelist. Enhanced axe rays benefit from an existing
        // reduction but do not extend it. 190808's extra 8s requires 512326.
        // 190809..190814 are separate from the two-second hit debuff.
        // They share the resistance group, so keep the longer live interval.
        if (bWeapon && Magic == 130894) ThunderSpan = ThunderLeft = 8.;
        if (bWeapon && Magic == 130893) FireSpan = FireLeft = 8.;
        switch (Magic)
        {
        case 130868: case 130869: case 130870: case 130871:
        case 130884: case 130885: case 130887: case 130889: case 130896:
            if (ThunderLeft <= ResistDuration) ThunderSpan = ThunderLeft = ResistDuration;
            break;
        case 130891: case 130892: case 130899: case 130890: case 130897:
            if (FireLeft <= ResistDuration) FireSpan = FireLeft = ResistDuration;
            break;
        }
        // 100086 / 100087 at Lv.18. Type 71 can benefit from an existing
        // armor debuff, but a burn tick must never apply or renew it.
        if (Magic != 200213) ArmorLeft = ArmorDuration;
        const bool bFire = IsFireDamage(Magic);
        const bool bReduced = (bFire ? FireLeft : ThunderLeft) > 0.f;
        // 10552502 supplies both 180810 and 180811 (+10 each). Group 216/219
        // refreshes a single value, even on multihit skills.
        return {bReduced ? (bSSS ? 45 : 25) : 0, ArmorLeft > 0.f ? 20 : 0};
    }

    bool FArmorAffix::Set(int32 BuffId, bool bApplied)
    {
        if (!bApplied)
        {
            if (Buff != BuffId || !IsActive()) return false;
            *this = {};
            return true;
        }
        // Buff -> NpcAffix. Only group 226 has a displayable binding in these rows.
        double Seconds;
        bool bUsePojia = false;
        switch (BuffId)
        {
        case 106175: case 106178: case 106180:
            Seconds = 2.;
            bUsePojia = true;
            break;
        case 118516: case 118529: case 112444: case 117480: case 590660:
            Seconds = 8.;
            break;
        case 112443: case 117479:
            Seconds = 8.1;
            break;
        case 118555: case 118556:
            Seconds = 20.;
            break;
        default: return false;
        }
        *this = {BuffId, Seconds, Seconds, bUsePojia};
        return true;
    }

    void FReceiverStatus::Advance(double Delta, TFunctionRef<void(int32)> Pulse)
    {
        // A burn may fall just before a resistance expires in the same frame.
        // Sample each pulse at its own time, even during a long render hitch.
        double Cursor = 0.;
        auto AdvanceTo = [&](double At)
        {
            const double Step = At - Cursor;
            Cursor = At;
            ThunderLeft = FMath::Max(0., ThunderLeft - Step);
            FireLeft = FMath::Max(0., FireLeft - Step);
            ArmorLeft = FMath::Max(0., ArmorLeft - Step);
            if (Special.IsActive() && (Special.Left -= Step) <= UE_SMALL_NUMBER) Special = {};
        };
        Heat.Advance(Delta, [&](int32 Count, double At)
        {
            AdvanceTo(At);
            Pulse(Count);
        });
        AdvanceTo(Delta);
    }

    float FUltimateLag::Step(int64 Active, FName Action, float Position, const FVector& Player,
        const FVector& Receiver, float Radius, float Delta, float MatrixRate)
    {
        const int32 Lifetime = Action == TEXT("Attack51") ? 130 : (Action == TEXT("Attack52") ? 110 : 0);
        if (!Active || !Lifetime || Position < 0.f)
        {
            *this = {};
            return MatrixRate;
        }
        if (Cast != Active)
        {
            *this = {};
            Cast = Active;
            Center = Player;
        }
        Left = FMath::Max(0.f, Left - Delta);
        const int32 Frame = FMath::FloorToInt(Position * 20.f + UE_KINDA_SMALL_NUMBER);
        if (Frame > Last && Frame < Lifetime)
        {
            Last = Frame;
            if (FVector::DistSquared2D(Center, Receiver) <= FMath::Square(9900. + Radius))
                Left = .1f;
        }
        // A matrix and a time-lag field cannot multiply each other's slow.
        return IsActive() ? FMath::Min(.01f, MatrixRate) : MatrixRate;
    }

    void FUltimateField::Advance(int64 Instance, double Age, TFunctionRef<void(int32)> Pulse)
    {
        if (!Instance || Age < 0.) return;
        if (Cast != Instance)
        {
            Cast = Instance;
            Next = 0;
        }
        // 13083615 / 13083815: no initial delay, then one contact per second.
        while (Next < Pulses && Age + UE_SMALL_NUMBER >= Next) Pulse(Next++);
    }
}
