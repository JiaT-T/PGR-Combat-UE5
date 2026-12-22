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

    FDamageModifiers FReceiverStatus::BeforeDamage(int32 Magic, bool bSSS)
    {
        // 130822 is a whitelist. Enhanced axe rays benefit from an existing
        // reduction but do not extend it. 190808's extra 8s requires 512326.
        switch (Magic)
        {
        case 130868: case 130869: case 130870: case 130871:
        case 130884: case 130885: case 130887: case 130889: case 130896:
            ThunderLeft = ResistDuration;
            break;
        case 130891: case 130892: case 130899: case 130890: case 130897:
            FireLeft = ResistDuration;
            break;
        }
        // 100086 / 100087 at Lv.18. Type 71 can benefit from an existing
        // armor debuff, but a burn tick must never apply or renew it.
        if (Magic != 200213) ArmorLeft = ArmorDuration;
        const bool bFire = Magic == 130890 || Magic == 130891 || Magic == 130892 || Magic == 130893 ||
            Magic == 130897 || Magic == 130899 || Magic == 200213;
        const bool bReduced = (bFire ? FireLeft : ThunderLeft) > 0.f;
        // 10552502 supplies both 180810 and 180811 (+10 each). Group 216/219
        // refreshes a single value, even on multihit skills.
        return {bReduced ? (bSSS ? 45 : 25) : 0, ArmorLeft > 0.f ? 20 : 0};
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
        };
        Heat.Advance(Delta, [&](int32 Count, double At)
        {
            AdvanceTo(At);
            Pulse(Count);
        });
        AdvanceTo(Delta);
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
