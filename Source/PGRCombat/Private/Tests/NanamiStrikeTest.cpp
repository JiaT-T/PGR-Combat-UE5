#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/NanamiStrike.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiStrikeFrames, "PGR.Strike.Frames",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiStrikeFrames::RunTest(const FString&)
{
    using namespace NanamiStrike;
    // Independent expectations from the level-18 descriptions. Ratios are rounded
    // in the execution table, so compare the sum before per-contact HP rounding.
    struct FExpected { int32 Skill, Count, Percent; };
    static constexpr FExpected Cases[] = {
        {130801,1,60}, {130802,2,100}, {130803,5,200}, {130804,2,150},
        {130807,2,220}, {130808,2,440}, {130809,2,660},
        {130810,1,100}, {130811,2,100}, {130812,2,150},
        {130813,9,220}, {130814,9,440}, {130815,9,660}, {130816,2,950},
        {130831,15,2000}, {130834,15,2000}, {130835,2,700},
        {130836,9,4000}, {130837,9,4000}, {130839,9,4000}, {130846,3,3800},
        {130853,2,460}, {130854,3,1260}, {130855,8,2320}, {130856,7,2840}
    };
    const FTransform Origin = FTransform::Identity;
    const FVector Near(180., 0., 0.);
    for (const FExpected& E : Cases)
    {
        for (float Step : {.167f, 1.f, 3.75f, 150.f})
        {
            FTrack Track;
            Track.Begin(E.Skill, Origin);
            int32 Count = 0, Sum = 0, Last = -1;
            auto Hit = [&](const FWindow& W, int32 Frame, int32 Index, const FTransform&)
            {
                TestTrue(TEXT("Forward-only, bounded sequence"), Frame >= Last && Index <= W.Limit);
                Last = Frame;
                ++Count;
                Sum += W.Ratio;
            };
            for (float Frame = 0; Frame < 140.f; Frame += Step)
                Track.Advance(Frame, Origin, Near, 46.f, true, Hit);
            Track.Advance(150.f, Origin, Near, 46.f, true, Hit);
            Track.Advance(150.f, Origin, Near, 46.f, true, Hit);
            TestTrue(*FString::Printf(TEXT("Skill=%d hits=%d rate=%d step=%.3f"), E.Skill, Count, Sum, Step),
                Count == E.Count && FMath::Abs(Sum - E.Percent * 100) <= 6);
        }
    }

    const FWindow& Slash = GetStrikeWindows()[0];
    TestTrue(TEXT("Near edge overlaps"), Slash.Contains(Origin, {396,0,0}, 46));
    TestFalse(TEXT("Beyond far edge"), Slash.Contains(Origin, {397,0,0}, 46));
    TestFalse(TEXT("Round corner outside"), Slash.Contains(Origin, {395,245,0}, 46));
    TestTrue(TEXT("Yaw rotates width and length"),
        Slash.Contains(FTransform(FRotator(0,90,0)), {0,350,0}, 46));
    FTrack Track;
    int32 Hits = 0;
    auto Hit = [&](const FWindow&, int32, int32, const FTransform&) { ++Hits; };
    Track.Begin(130801, Origin);
    Track.Advance(3, Origin, {0,900,0}, 46.f, false, Hit);
    TestEqual(TEXT("Active but missed"), Hits, 0);
    Track.Advance(4, Origin, Near, 46.f, false, Hit);
    TestEqual(TEXT("Enter before expiry"), Hits, 1);
    Track.Begin(130855, Origin);
    Track.Advance(40, Origin, Near, 46.f, false, Hit);
    TestEqual(TEXT("No extra without starlight"), Hits, 8);
    Track.Begin(130831, Origin);
    Track.Advance(0, Origin, Near, 46.f, false, Hit);
    Track.Begin(0, Origin);
    Track.Advance(60, Origin, Near, 46.f, false, Hit);
    TestEqual(TEXT("Exit clears pending pulses"), Hits, 9);
    TestEqual(TEXT("Zero pings produce no followup"), ResolveSkill(TEXT("Attack22"), 0, 0), 0);
    TestEqual(TEXT("Matrix three"), ResolveSkill(TEXT("Attack12"), 3, 0), 130809);
    return true;
}
#endif
