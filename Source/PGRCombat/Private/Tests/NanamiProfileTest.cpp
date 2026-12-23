#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiProfile.h"
#include "Combat/NanamiStatus.h"
#include "Combat/NanamiStrike.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiProfileRules, "PGR.Strike.Profile",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiProfileRules::RunTest(const FString&)
{
    using namespace NanamiStrike;
    const auto Fixed = FTrainingProfile::AtLevel(ENanamiRank::SSS, 0, 1, 0);
    TestTrue(TEXT("No options preserves the training profile"), Fixed.Attack == 1000. &&
        Fixed.OpponentLife == 150000 && Fixed.PhysicalScale() == 1. && Fixed.ResistBP == 0);
    const auto Base = FTrainingProfile::AtLevel(ENanamiRank::S, 1, 1, 17);
    TestTrue(TEXT("Level offset, quality and growth"), Base.PlayerLife == 448.88 &&
        Base.OpponentLife == 801 && Base.ResistBP == 2080 && Base.ReductionBP == 80);
    const auto Full = FTrainingProfile::AtLevel(ENanamiRank::SSS, 80, 14, 80);
    TestTrue(TEXT("SSS at grade 14, no stage multiplier"),
        FMath::IsNearlyEqual(Full.PlayerLife, 4272.04) && FMath::IsNearlyEqual(Full.Attack, 854.25) &&
        FMath::IsNearlyEqual(Full.PlayerDefense, 671.89) && Full.OpponentLife == 3951 &&
        Full.PhysicalScale() < 1. && Full.PhysicalScale() > .9);
    FWindow Row{};
    Row.Ratio = 10000;
    TestEqual(TEXT("Sub-percent resistance"), Row.Damage(10000., 0, 0, 0, 2395, 0), 7605);
    TestEqual(TEXT("Different mitigation groups"), Row.Damage(1000., 0, 45, 20, 2000, 500), 1438);
    FReceiverStatus Target;
    TestEqual(TEXT("Base field cannot shred"), Target.BeforeDamage(130893, true).Shred, 0);
    TestEqual(TEXT("Fire weapon field"), Target.BeforeDamage(130893, true, true).Shred, 45);
    Target.Advance(1., [](int32){});
    Target.BeforeDamage(130892, true);
    TestEqual(TEXT("Ordinary hit cannot shorten a longer field debuff"), Target.FireLeft, 7.);
    TestEqual(TEXT("Wrong element"), Target.BeforeDamage(130894, true).Shred, 0);
    Target.Advance(7., [](int32){});
    TestEqual(TEXT("Expired weapon"), Target.FireLeft, 0.);

    for (const bool bAxe : {false, true})
    {
        FUltimateLag Lag;
        const FName Name = bAxe ? TEXT("Attack52") : TEXT("Attack51");
        const FVector Here = FVector::ZeroVector;
        double Now = 0.;
        auto Sample = [&](float At, double Dist, float Rate = 1.f) {
            FReceiverClock Clock;
            Clock.Slow(Now, Now + .1, Rate);
            Lag.Step(1, Name, At, Here, FVector(Dist,0.,0.), 80.f, Now, Now + .05, Clock);
            Now += .05;
            return float(Clock.RateAt(Now));
        };
        TestEqual(TEXT("Out of range"), Sample(0.f, 10000.), 1.f);
        TestEqual(TEXT("Matrix and lag do not multiply"), Sample(.05f, 500., .05f), .01f);
        TestEqual(TEXT("Missed pulse keeps prior buff briefly"), Sample(.10f, 10000.), .01f);
        TestEqual(TEXT("No refresh outside the volume"), Sample(.15f, 10000.), 1.f);
        TestEqual(TEXT("Lag outlives UI hide"), Sample(bAxe ? 4.6f : 6.2f, 50.), .01f);
        FReceiverClock Interrupted;
        Interrupted.Slow(Now, Now + 1., .05);
        Lag.Step(0, NAME_None, -1.f, Here, Here, 80.f, Now, Now + .02, Interrupted);
        TestEqual(TEXT("Interruption clears only the skill slow"), Interrupted.RateAt(Now + .02), .05);
        TestEqual(TEXT("Late placement after expiry"), Sample(bAxe ? 5.5f : 6.5f, 0.), 1.f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiClockRules, "PGR.Nanami.Clock",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FNanamiClockRules::RunTest(const FString&)
{
    using namespace NanamiStrike;
    FReceiverClock Clock;
    Clock.Defense(1.2, 4.2);
    Clock.Slow(1.5, 1.7, .1);  // a cooldown dodge inside the existing field
    Clock.Slow(3.9, 4.3, .01);
    TestTrue(TEXT("No backdating"), FMath::IsNearlyEqual(Clock.Seconds(.8, 1.), .2));
    TestTrue(TEXT("Window crossing"), FMath::IsNearlyEqual(Clock.Seconds(1.1, 1.4), .02));
    TestTrue(TEXT("Stronger active slow"), FMath::IsNearlyEqual(Clock.Seconds(1.5, 1.7), .01));
    const double Expected = 1. + .2 * .1 + 2.7 * .05 + .4 * .01 + .7;
    TestTrue(TEXT("Single hitch"), FMath::IsNearlyEqual(Clock.Seconds(0., 5.), Expected));
    for (int32 Hz : {15, 30, 60, 120, 144})
    {
        double Total = 0.;
        for (int32 I = 0; I < 5 * Hz; ++I)
            Total += Clock.Seconds(double(I) / Hz, double(I + 1) / Hz);
        TestTrue(TEXT("Partition invariant"), FMath::IsNearlyEqual(Total, Expected));
    }
    const FVector Here = FVector::ZeroVector;
    for (const bool bAxe : {false, true})
    {
        const FName Skill = bAxe ? TEXT("Attack52") : TEXT("Attack51");
        const float End = bAxe ? 5.5f : 6.5f;
        FUltimateLag Lag;
        FReceiverClock Opening;
        Lag.Step(1, Skill, .075f, Here, Here, 0.f, 0., .1, Opening);
        TestTrue(TEXT("First pulse within the first render tick"),
            FMath::IsNearlyEqual(Opening.Seconds(0., .1), .025 + .075 * .01, 1.e-6));
        FReceiverClock Slice;
        Lag.Step(7, Skill, End - .2f, Here, Here, 0.f, -.05, 0., Slice);
        Lag.Step(7, Skill, End + .2f, Here, Here, 0.f, 0., .4, Slice);
        TestTrue(TEXT("Final pulse crossed in a hitch"), !Lag.IsActive() &&
            FMath::IsNearlyEqual(Slice.Seconds(0., .4), .25 * .01 + .15, 1.e-5));
        FReceiverClock Replaced;
        Lag.Step(8, Skill, End + 1.f, Here, Here, 0.f, .4, .5, Replaced);
        TestTrue(TEXT("Replacement has no stale pulses"), !Lag.IsActive() && Replaced.RateAt(.5) == 1.);
    }
    return true;
}
#endif
