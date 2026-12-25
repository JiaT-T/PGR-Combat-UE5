#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/NanamiStrike.h"
#include "Combat/NanamiStatus.h"
#include "Training/NanamiGather.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiContactSamples, "PGR.Strike.Moving",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiContactSamples::RunTest(const FString&)
{
    using namespace NanamiStrike;
    const FTransform Origin = FTransform::Identity;
    const auto& Slash = GetStrikeWindows()[0];
    TestTrue(TEXT("92210 hurt disk at sword tip"), Slash.Contains(Origin, {380,0,0}, GardenerHitRadius));
    TestFalse(TEXT("Body radius cannot turn an edge miss into a hit"), Slash.Contains(Origin, {381,0,0}, GardenerHitRadius));
    TestTrue(TEXT("No height limiter on this attack"), Slash.Contains(Origin, {380,0,300}, GardenerHitRadius));
    TestFalse(TEXT("1308 uses 10 cm for incoming contact"), Slash.Contains(Origin, {361,0,0}, PlayerHitRadius));
    int32 Count = 0, Seen = INDEX_NONE;
    auto OnHit = [&](const FWindow&, int32 At, int32, const FTransform&) { ++Count; Seen = At; };
    FTrack Track;
    for (float Step : { .16666667f, .33333334f, .66666667f, 1.f, 4.f })
    {
        Count = 0;
        Track.Begin(130801, Origin);
        for (float F = 2.f; F < 6.f; F += Step)
            Track.Advance(F, Origin, {100., (F - 4.) * 300., 0.}, GardenerHitRadius, false, OnHit);
        Track.Advance(6.f, Origin, {100,600,0}, GardenerHitRadius, false, OnHit);
        TestTrue(TEXT("Crossing between renders connects once on frame four"), Count == 1 && Seen == 4);
    }
    Count = 0;
    Track.Begin(130801, Origin);
    Track.Advance(2.f, Origin, {100,1200,0}, GardenerHitRadius, false, OnHit);
    Track.Advance(6.f, Origin, {100,0,0}, GardenerHitRadius, false, OnHit);
    TestEqual(TEXT("Late arrival does not backfill an expired swing"), Count, 0);
    Track.Begin(130801, Origin);
    Track.Advance(2.f, Origin, {100,-600,0}, GardenerHitRadius, false, OnHit);
    Track.Advance(2.f, Origin, {100,600,0}, GardenerHitRadius, false, OnHit);
    Track.Advance(6.f, Origin, {100,600,0}, GardenerHitRadius, false, OnHit);
    TestEqual(TEXT("No sweep across frozen time"), Count, 0);
    FWindow Window = Slash;
    Window.Start = 0;
    for (int32 Bound : {0, 1})
    {
        Count = 0;
        Window.Follow = Bound;
        Track.Begin(Window.Skill, Origin, MakeArrayView(&Window, 1));
        Track.Advance(0, Origin, {600,0,0}, PlayerHitRadius, false, OnHit);
        Track.Advance(1, FTransform(FVector(300.,0.,0.)), {600,0,0}, PlayerHitRadius, false, OnHit);
        TestEqual(TEXT("Only BindLauncher follows after emission"), Count, Bound);
    }
    TestTrue(TEXT("Direct approach keeps body separation and Z"),
        LimitTravel({600,0,42}, {300,0,0}, 110.).Equals({190,0,42}));
    TestTrue(TEXT("Tangent and retreat are unrestricted"),
        LimitTravel({400,0,0}, {300,110,0}, 110.).Equals({400,0,0}) &&
        LimitTravel({-40,0,0}, {100,0,0}, 110.).Equals({-40,0,0}));
    const FVector Slide = LimitTravel({400,0,0}, {300,85,0}, 110.);
    TestTrue(TEXT("Glancing contact slides past the near side"),
        Slide.Y < 0. && FVector::Dist2D(Slide, {300,85,0}) >= 110.);
    for (int32 FPS : {20, 30, 60, 120})
    {
        GardenerCombat::FBluePull Pull;
        FVector At(0., 0., 80.);
        const FVector Goal(200., 0., 0.);
        TestTrue(TEXT("Misses cannot drag"), Pull.Advance(6, At).IsZero());
        for (int32 Frame = 6; Frame <= 14; ++Frame)
        {
            Pull.Begin(Frame, Goal);
            for (float F = Frame; F < Frame + 1; F += 20.f/FPS)
            {
                const FVector Delta = Pull.Advance(F, At);
                TestTrue(TEXT("Render slice cannot teleport"), Delta.Size() <= 1200./FPS + .001);
                At += Delta;
            }
            At += Pull.Advance(Frame + 1, At);
            if (Frame == 6) TestTrue(TEXT("One hit pulls 60 cm"), At.Equals({60,0,80}, .001));
        }
        TestTrue(TEXT("Stops 15 cm short and preserves height"), At.Equals({185,0,80}, .001));
        TestTrue(TEXT("No residual pull"), Pull.Advance(25, FVector::ZeroVector).IsZero());
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiContactClocks, "PGR.Strike.ContactClocks",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiContactClocks::RunTest(const FString&)
{
    using namespace NanamiStrike;
    const auto Smash = ContactTiming(13084604);
    TestTrue(TEXT("Final smash pauses launcher 2 ticks and victim 1"),
        Smash.Launcher.Frames == 2 && Smash.Receiver.Frames == 1 && Smash.Launcher.Rate == 0.f && Smash.Receiver.Rate == 0.f);
    TestTrue(TEXT("Basic shake is not a pause"), !ContactTiming(13080102).Launcher.Frames);
    TestTrue(TEXT("Blue opener stops only the receiver"),
        !ContactTiming(13081002).Launcher.Frames && ContactTiming(13081002).Receiver.Frames == 2);
    const auto Axe = ContactTiming(13085603);
    TestTrue(TEXT("Axe finisher clocks differ"), Axe.Launcher.Rate == .5f && Axe.Receiver.Rate == 0.f);
    for (int32 FPS : {15, 30, 60, 120})
    {
        FReceiverClock Clock;
        Clock.Slow(0., .15, .3);
        Clock.Slow(0., .15, .3);
        Clock.Slow(.05, .10, 0.);
        double Elapsed = 0.;
        for (int32 I = 1; I <= FPS; ++I)
        {
            Elapsed += Clock.Seconds(double(I-1)/FPS, double(I)/FPS);
            Clock.DiscardThrough(double(I)/FPS);
        }
        TestTrue(TEXT("Stops merge without extending the following action"), FMath::IsNearlyEqual(Elapsed, .88, 1.e-6));
    }
    return true;
}
#endif
