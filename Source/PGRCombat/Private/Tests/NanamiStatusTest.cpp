#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/NanamiStatus.h"
#include "Combat/NanamiReadout.h"
#include "Combat/NanamiStrike.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiStatusRules, "PGR.Strike.Status",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiStatusRules::RunTest(const FString&)
{
    using namespace NanamiStrike;
    FRollLayout Layout;
    Layout.Occupied.Add({570., 0., 1340., 150.});
    Layout.Occupied.Add({631., 400., 817., 508.});
    TestEqual(TEXT("First field pulse below enemy status row"), Layout.Place(1150., 1300., 36., 1080.), 182.);
    TestEqual(TEXT("Second pulse below first"), Layout.Place(1150., 1300., 74., 1080.), 240.);
    TestEqual(TEXT("Axe finisher clears combo label"), Layout.Place(675., 895., 473., 1080.), 368.);
    TestEqual(TEXT("Adjacent number remains projected"), Layout.Place(930., 1090., 467., 1080.), 467.);
    FReadout Rolls;
    Rolls.Add(1., ERoll::Electric, 0, {}, true, true);
    Rolls.Add(1., ERoll::Fire, 500, {}, true, true);
    Rolls.Add(1., ERoll::BurnDamage, 10, {}, false, true);
    Rolls.Add(1., ERoll::NormalMyself, 30, {}, false, true);
    TestEqual(TEXT("Actual amounts only"), Rolls.Numbers().Num(), 3);
    TestEqual(TEXT("Neither self damage nor a periodic pulse stacks combo"), Rolls.Combo(1.), 1);
    Rolls.Expire(1.5);
    TestTrue(TEXT("Only the longer incoming clip remains"), Rolls.Numbers().Num() == 1 && Rolls.Numbers()[0].IsIncoming());
    Rolls.Expire(1.75);
    Rolls.Add(2., ERoll::Electric, 42, {}, true, false);
    TestTrue(TEXT("Cinematic suppresses number, not the settled hit count"),
        Rolls.Numbers().IsEmpty() && Rolls.Combo(4.99) == 2 && Rolls.Combo(5.) == 0);
    Rolls.Add(5., ERoll::Fire, 42, {}, true, true);
    TestEqual(TEXT("New chain after three seconds"), Rolls.Combo(5.), 1);
    Rolls.Add(5., ERoll::NormalMyself, 7, {}, false, true);
    Rolls.Clear(false);
    TestTrue(TEXT("Removing the receiver leaves only the player loss"), Rolls.Numbers().Num() == 1 &&
        Rolls.Numbers()[0].IsIncoming() && !Rolls.Combo(5.));
    Rolls.Clear();
    TestTrue(TEXT("Encounter reset clears all readouts"), Rolls.Numbers().IsEmpty() && !Rolls.Combo(5.));

    FReceiverStatus S;
    for (int32 Id : {100087, 130823, 130826, 130835, 130838, 250})
        TestFalse(TEXT("Ordinary reductions and TranslateId cannot populate armor break"), S.Special.Set(Id, true));
    TestTrue(TEXT("Confirmed physical affix"), S.Special.Set(106175, true));
    S.Advance(1.4, [](int32) {});
    TestTrue(TEXT("Receiver time drives expiry"), FMath::IsNearlyEqual(S.Special.Left, .6));
    S.Special.Set(106175, true);
    TestTrue(TEXT("Refresh retimes the same slot"), S.Special.bPojia && S.Special.Left == 2.);
    S.Special.Set(118555, true);
    TestFalse(TEXT("Stale removal ignored"), S.Special.Set(106175, false));
    TestTrue(TEXT("Second family and extended duration"), !S.Special.bPojia && S.Special.Left == 20.);
    S.Advance(20.1, [](int32) {});
    TestFalse(TEXT("No residual special state"), S.Special.IsActive());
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
