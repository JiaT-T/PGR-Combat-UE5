#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/NanamiStatus.h"
#include "Combat/NanamiStrike.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiStatusRules, "PGR.Strike.Status",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiStatusRules::RunTest(const FString&)
{
    using namespace NanamiStrike;
    FReceiverStatus S;
    S.Heat.Ignite();
    TestFalse(TEXT("No stacks, no ignition"), S.Heat.IsBurning());
    for (int32 I = 0; I < 4; ++I) S.Heat.Add(false);
    TestEqual(TEXT("Base deposits"), S.Heat.Stacks(), 4);
    for (int32 I = 0; I < 17; ++I) S.Heat.Add(true);
    TestEqual(TEXT("SSS deposits stop at 20"), S.Heat.Stacks(), 20);
    S.Heat.Ignite();
    int32 Count = 0;
    auto Pulse = [this, &Count](int32 Stacks) { ++Count; TestEqual(TEXT("Unchanged burn stacks"), Stacks, 20); };
    S.Advance(.75, Pulse);
    S.Heat.Ignite();
    TestEqual(TEXT("No frame-zero burn"), Count, 0);
    S.Advance(.25, Pulse);
    TestEqual(TEXT("Repeated conversion cannot restart burn"), Count, 1);
    S.Advance(8.99, Pulse);
    TestEqual(TEXT("Catch up across uneven frames"), Count, 9);
    S.Advance(1., Pulse);
    TestTrue(TEXT("Final tick then clear"), Count == 10 && S.Heat.Stacks() == 0 && !S.Heat.IsBurning());
    auto Mods = S.BeforeDamage(200213, true);
    TestEqual(TEXT("Burn cannot proc armor"), Mods.Armor, 0);
    Mods = S.BeforeDamage(130887, true);
    TestTrue(TEXT("SSS full rank"), Mods.Shred == 45 && Mods.Armor == 20);
    TestEqual(TEXT("Element isolation"), S.BeforeDamage(130893, true).Shred, 0);
    S.Advance(1.5, Pulse);
    TestEqual(TEXT("Flow benefits from thunder"), S.BeforeDamage(130875, true).Shred, 45);
    S.Advance(.5, Pulse);
    TestEqual(TEXT("Flow does not renew it"), S.BeforeDamage(130894, true).Shred, 0);
    TestEqual(TEXT("S/SS base fire resistance"), S.BeforeDamage(130891, false).Shred, 25);
    S.Advance(1., Pulse);
    TestEqual(TEXT("Refresh, never stack"), S.BeforeDamage(130892, false).Shred, 25);
    S.Advance(1.5, Pulse);
    Mods = S.BeforeDamage(200213, false);
    TestTrue(TEXT("Burn benefits from existing debuffs"), Mods.Armor == 20 && Mods.Shred == 25);
    S.Advance(3.5, Pulse);
    TestEqual(TEXT("No passive armor refresh"), S.BeforeDamage(200213, false).Armor, 0);
    for (int32 Rate : {30, 60, 120, 1})
    {
        // Last fire contact renews the 2 s debuff 27 ms after ignition
        // on the slowed receiver clock. Tick two is still inside it.
        FReceiverStatus Timed;
        Timed.Heat.Add(true);
        Timed.Heat.Ignite();
        Timed.Advance(.027, Pulse);
        Timed.BeforeDamage(130890, true);
        TArray<int32> Samples;
        for (int32 Frame = 0; Frame < 3 * Rate; ++Frame)
        {
            Timed.Advance(1. / Rate, [&](int32)
            {
                Samples.Add(Timed.BeforeDamage(200213, true).Shred);
            });
        }
        TestTrue(TEXT("Pulse before expiry in same frame"), Samples == TArray<int32>({45, 45, 0}));
    }
    FUltimateField Field;
    TArray<int32> Ordinals;
    auto Hit = [&Ordinals](int32 N) { Ordinals.Add(N); };
    Field.Advance(1, 1.4, Hit);
    Field.Advance(1, 1.4, Hit);
    Field.Advance(2, 0., Hit);
    Field.Advance(2, 19., Hit);
    TestTrue(TEXT("Replacement cancels previous schedule"), Ordinals.Num() == 14 &&
        Ordinals[0] == 0 && Ordinals[1] == 1 && Ordinals[2] == 0 && Ordinals.Last() == 11);
    FWindow HitWindow{};
    HitWindow.Ratio = 44444;
    TestEqual(TEXT("Burn ultimate, one rounding"), HitWindow.Damage(1000,64,45,20), 12683);
    TestEqual(TEXT("Thunder ultimate, one rounding"), HitWindow.Damage(1000,100,45,20), 15467);
    return true;
}
#endif
