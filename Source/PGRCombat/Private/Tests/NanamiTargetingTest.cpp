#if WITH_DEV_AUTOMATION_TESTS
#include "Training/NanamiTargeting.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiTargetingRules, "PGR.Focus.Selection",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiTargetingRules::RunTest(const FString&)
{
    using namespace NanamiTargeting;
    FSelection S;
    FEnemy Enemies[] = {{0, {-200., 0., 0.}}, {1, {300., 0., 0.}}, {2, {0., 500., 0.}}};
    FContext C;
    C.Enemies = Enemies;
    S.Step(C);
    TestEqual(TEXT("No stick. Smart uses distance, not forward"), S.GetCandidate(), 0);
    TestEqual(TEXT("Approach does not engage the camera"), S.GetFocus(), INDEX_NONE);
    S.Step(C, ECommand::Dodge);
    TestEqual(TEXT("A dodge cannot create a focus"), S.GetFocus(), INDEX_NONE);
    C.Move = FVector::ForwardVector;
    S.Step(C, ECommand::Basic);
    TestEqual(TEXT("Move vector is available on the cast frame"), S.GetFocus(), 1);
    TestTrue(TEXT("Smart entrance"), S.HasIntro() && !S.IsManual());
    C.Now = .1;
    S.Step(C, ECommand::Tap);
    TestTrue(TEXT("First tap pins the current subject"), S.GetFocus() == 1 && S.IsManual() && S.HasIntro());
    S.Step(C, ECommand::Tap);
    TestEqual(TEXT("Highest unvisited score"), S.GetFocus(), 2);
    TestFalse(TEXT("Switch uses the delayed layer only"), S.HasIntro());
    S.Step(C, ECommand::Tap);
    TestEqual(TEXT("A low scoring enemy is still visited"), S.GetFocus(), 0);
    S.Step(C, ECommand::Tap);
    TestEqual(TEXT("Wrap excludes the previous result"), S.GetFocus(), 1);
    C.Now = 18.;
    S.Step(C);
    TestEqual(TEXT("No idle timeout in manual mode"), S.GetFocus(), 1);
    S.Step(C, ECommand::Release);
    S.Step(C);
    TestTrue(TEXT("Release restores smart without grabbing again"), S.GetFocus() == INDEX_NONE && !S.IsManual());
    S.Step(C, ECommand::Basic);
    C.Now = 18.1;
    C.Move = FVector::RightVector;
    S.Step(C, ECommand::Basic);
    TestEqual(TEXT("First switch"), S.GetFocus(), 2);
    C.Now = 18.2;
    C.Move = FVector::ForwardVector;
    S.Step(C, ECommand::Basic);
    TestTrue(TEXT("Facing can change during the camera cooldown"), S.GetCandidate() == 1 && S.GetFocus() == 2);
    S.Step(C, ECommand::Skill);
    TestEqual(TEXT("Orb input can switch immediately"), S.GetFocus(), 1);
    C.Move = FVector::ZeroVector;
    C.Now = 21.3;
    S.Step(C);
    TestTrue(TEXT("3s fight timer and 4s camera timer are separate"), S.GetFocus() == 1 && S.GetFightTarget() == INDEX_NONE);
    C.Now = 22.21;
    S.Step(C);
    TestEqual(TEXT("Expired smart camera"), S.GetFocus(), INDEX_NONE);
    S.Reset();
    C.Now = 0.;
    C.Enemies = MakeArrayView(Enemies, 1);
    Enemies[0].Position = FVector(1500.1, 0., 500.);
    S.Step(C, ECommand::Basic);
    TestEqual(TEXT("Outside 15m"), S.GetFocus(), INDEX_NONE);
    Enemies[0].Position.X = 1500.;
    S.Step(C, ECommand::Basic);
    TestEqual(TEXT("Inclusive planar boundary"), S.GetFocus(), 0);
    Enemies[0].Position.X = 2100.;
    C.Now = 1.;
    S.Step(C);
    TestEqual(TEXT("Search range is not a camera break distance"), S.GetFocus(), 0);
    S.Step(C, ECommand::Release);
    S.Step(C, ECommand::Tap);
    TestEqual(TEXT("Manual excludes >20m"), S.GetFocus(), INDEX_NONE);
    Enemies[0].Position.X = 2000.;
    S.Step(C, ECommand::Tap);
    S.Step(C, ECommand::Tap);
    TestEqual(TEXT("One valid subject stays selected"), S.GetFocus(), 0);
    S.Invalidate(0);
    TestTrue(TEXT("Death clears focus and cast candidate"), S.GetFocus() < 0 && S.GetCandidate() < 0);
    C.Enemies = {};
    S.Step(C, ECommand::Tap);
    TestEqual(TEXT("No stale target"), S.GetFocus(), INDEX_NONE);

    S.Reset(EMode::Smart);
    C = FContext();
    C.Enemies = MakeArrayView(Enemies, 2);
    Enemies[0].Position = FVector(100., 0., 0.);
    Enemies[1].Position = FRotator(0., 25., 0.).Vector() * 650.;
    S.Step(C, ECommand::Skill);
    C.Move = FVector::ForwardVector;
    Enemies[0].Position = FVector(-100., 0., 0.);
    S.Step(C);
    C.Now = .79;
    S.Step(C, ECommand::Basic);
    TestEqual(TEXT("20 degree gate and radii"), S.GetCandidate(), 0);
    C.Now = .81;
    S.Step(C, ECommand::Basic);
    TestEqual(TEXT("After 0.8s use 30 degrees and 7 metres"), S.GetCandidate(), 1);
    C.Now = 1.1;
    C.Move = -FVector::ForwardVector;
    Enemies[0].Position = FRotator(0., 155., 0.).Vector() * 500.;
    S.Step(C);
    TestEqual(TEXT(">60 degree stick change resets hold time"), S.GetCandidate(), 1);
    S.Step(C, ECommand::Tap);
    TestFalse(TEXT("Mode 1 does not enter manual"), S.IsManual());
    S.Reset(EMode::Manual);
    S.Step(C, ECommand::Tap);
    S.Step(C, ECommand::Release);
    TestTrue(TEXT("Mode 2 remains manual after cancel"), S.IsManual() && S.GetFocus() < 0);

    // 83291 selects the 4 m branch, with one extension per run-away.
    // An intervening hit / attack can arm a new extension.
    auto CheckRun = [this](double Distance, double Yaw, double Deadline)
    {
        FSelection State;
        const FEnemy Enemy{0, FRotator(0., Yaw, 0.).Vector() * Distance};
        FContext Tick;
        Tick.Enemies = MakeArrayView(&Enemy, 1);
        State.Step(Tick, ECommand::Basic);
        Tick.Now = .5;
        Tick.bRunning = true;
        Tick.Move = FVector::ForwardVector;
        State.Step(Tick);
        Tick.Now = Deadline - .01;
        State.Step(Tick);
        TestEqual(TEXT("Run-away focus before expiry"), State.GetFocus(), 0);
        Tick.Now = Deadline + .01;
        State.Step(Tick);
        TestEqual(TEXT("Run-away timer is not refreshed every tick"), State.GetFocus(), INDEX_NONE);
    };
    CheckRun(390., 151., 10.5);
    CheckRun(390., 149., 4.);
    CheckRun(410., 121., 4.5);
    CheckRun(410., 119., 4.);

    auto CheckGate = [this](double Held, double Yaw, double Distance, bool bChange)
    {
        FSelection State;
        FEnemy Pair[] = {{0, {-130., 0., 0.}}, {1, FRotator(0., Yaw, 0.).Vector() * Distance}};
        FContext Tick;
        Tick.Enemies = Pair;
        State.Step(Tick, ECommand::Basic);
        Tick.Move = FVector::ForwardVector;
        State.Step(Tick);
        Tick.Now = Held;
        State.Step(Tick);
        TestEqual(TEXT("Held stick angle and range gate"), State.GetCandidate(), bChange ? 1 : 0);
        TestEqual(TEXT("New candidate alone cannot switch camera"), State.GetFocus(), 0);
    };
    CheckGate(.99, 35., 950., false);
    CheckGate(1., 35., 950., true);
    CheckGate(1.99, 45., 1400., false);
    CheckGate(2., 45., 1400., true);
    CheckGate(2.01, 51., 1350., false);
    CheckGate(2.01, 5., 1501., false);

    for (const int32 FPS : {20, 30, 60, 120})
    {
        auto Sum = [FPS](FName Section)
        {
            double Degrees = 0.;
            for (int32 I = 0; I < 2 * FPS; ++I)
                Degrees += TurnBudget(Section, double(I) / FPS, double(I + 1) / FPS);
            return Degrees;
        };
        TestTrue(TEXT("Two 120-degree turns"), FMath::IsNearlyEqual(Sum(TEXT("Attack42")), 240.));
        TestTrue(TEXT("Blue 7+4"), FMath::IsNearlyEqual(Sum(TEXT("Attack21")), 200.));
        TestTrue(TEXT("No tracking between heavy windows"), TurnBudget(TEXT("Attack42"), .1, 1.2) == 0.);
        TestEqual(TEXT("No basic hard homing"), Sum(TEXT("Attack64")), 0.);
        auto Turn = [FPS](FName Section, double Target)
        {
            double Yaw = 0.;
            for (int32 I = 0; I < FPS; ++I)
                Yaw += CastYawStep(Section, double(I) / FPS, double(I + 1) / FPS, FMath::UnwindDegrees(Target - Yaw));
            return Yaw;
        };
        TestTrue(TEXT("DynamicTurn 4 follows negative yaw"), FMath::IsNearlyEqual(Turn(TEXT("Attack21"), -65.), -65.));
        TestTrue(TEXT("DynamicTurn 4 caps a long turn"), FMath::IsNearlyEqual(Turn(TEXT("Attack21"), 65.), -200.));
        TestTrue(TEXT("DynamicTurn 3 follows positive yaw"), FMath::IsNearlyEqual(Turn(TEXT("Attack45"), 65.), 65.));
        TestTrue(TEXT("Aligned target never causes a spin"), Turn(TEXT("Attack21"), .1) == 0.);
        TestTrue(TEXT("SkillFaceType 2 before turn keys"), Turn(TEXT("Attack46"), 92.) == 92.);
        TestTrue(TEXT("Record and hold sections never redirect basics"), Turn(TEXT("Attack01"), -90.) == 0.);

        auto Move = [FPS](FName Name, double Range)
        {
            FCastTravel Travel;
            const FVector Goal(Range, 0., 0.);
            FVector At = FVector::ZeroVector;
            Travel.Begin(Name, At, Goal);
            for (int32 I = 1; I < 2 * FPS; ++I)
                At += Travel.Advance(double(I) / FPS, At, Goal);
            return At.X;
        };
        FCastTravel Passing;
        Passing.Begin(TEXT("Attack22"), FVector::ZeroVector, {800,0,0});
        TestTrue(TEXT("Opponent passing behind never causes a forward lunge"),
            Passing.Advance(.25, FVector::ZeroVector, {-100,0,0}).IsNearlyZero() &&
            Passing.Advance(.35, FVector::ZeroVector, {-100,0,0}).IsNearlyZero());
        Passing.Begin(TEXT("Attack22"), FVector::ZeroVector, {400,0,0});
        TestTrue(TEXT("Animation already passed the original goal"),
            Passing.Advance(.35, {230,0,0}, {400,0,0}).IsNearlyZero());
        TestTrue(TEXT("No Move key on the opener"), Move(TEXT("Attack01"), 1000.) == 0.);
        TestTrue(TEXT("Conditional 130816 skipped"), Move(TEXT("YellowSwordToAxe"), 800.) == 0.);
        TestTrue(TEXT("Near target cannot reverse the caster"), Move(TEXT("Attack22"), 200.) == 0.);
        TestTrue(TEXT("Body radii and 1m track offset"), FMath::IsNearlyEqual(Move(TEXT("Attack22"), 300.), 90.));
        TestTrue(TEXT("Move duration and acceleration clock"), FMath::IsNearlyEqual(Move(TEXT("Attack22"), 800.), 400.));
        TestTrue(TEXT("130846 two RecordTarget keys"), FMath::IsNearlyEqual(Move(TEXT("Attack42"), 1000.), 330.));
        TestTrue(TEXT("130846 two RecordTarget keys share one goal"), FMath::IsNearlyEqual(Move(TEXT("Attack42"), 400.), 90.));
    }
    return true;
}
#endif
