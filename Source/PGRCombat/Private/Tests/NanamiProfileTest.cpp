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
        auto Sample = [&](float At, double Dist, float Rate = 1.f) {
            return Lag.Step(1, Name, At, Here, FVector(Dist,0.,0.), 80.f, .05f, Rate);
        };
        TestEqual(TEXT("Out of range"), Sample(0.f, 10000.), 1.f);
        TestEqual(TEXT("Matrix and lag do not multiply"), Sample(.05f, 500., .05f), .01f);
        TestEqual(TEXT("Missed pulse keeps prior buff briefly"), Sample(.10f, 10000.), .01f);
        TestEqual(TEXT("No refresh outside the volume"), Sample(.15f, 10000.), 1.f);
        TestEqual(TEXT("Lag outlives UI hide"), Sample(bAxe ? 4.6f : 6.2f, 50.), .01f);
        TestEqual(TEXT("Interruption clears only the skill slow"),
            Lag.Step(0, NAME_None, -1.f, Here, Here, 80.f, .02f, .05f), .05f);
        TestEqual(TEXT("Late placement after expiry"), Sample(bAxe ? 5.5f : 6.5f, 0.), 1.f);
    }
    return true;
}
#endif
