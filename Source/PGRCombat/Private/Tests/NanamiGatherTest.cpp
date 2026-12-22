#if WITH_DEV_AUTOMATION_TESTS
#include "Training/NanamiGather.h"
#include "Training/GardenerOpponent.h"
#include "Training/NanamiTrainingTarget.h"
#include "Camera/TrainingPlayerController.h"
#include "Combat/NanamiFormComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiGatherFrames, "PGR.Gather.Frames",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiGatherFrames::RunTest(const FString&)
{
    GardenerCombat::FGatherTrack Track;
    const FTransform Origin = FTransform::Identity;
    const FTransform Shifted(FVector(0., 300., 0.));
    FVector Target = FVector::ZeroVector;
    int32 LastMissile = 0;
    auto Begin = [&](int32 Skill, const FVector& Location)
    {
        Track.Begin(Skill, Origin);
        Target = Location;
        LastMissile = 0;
    };
    auto Step = [&](float At, const FTransform& Pose, bool bEligible = true)
    {
        Track.Advance(At, Pose, 80.f, bEligible,
            [&]() { return Target; },
            [&](const FVector& Delta, int32 Missile, int32)
            {
                LastMissile = Missile;
                Target += Delta;
            });
    };

    for (const int32 Skill : {130831, 130834})
    {
        for (const float Stride : {1.f / 3.f, 2.f / 3.f, 5.5f, 36.f})
        {
            Begin(Skill, {200., 1579., 55.});
            for (float At = 0.f; At < 31.f; At += Stride) Step(At, Origin);
            Step(36.f, Origin);
            TestTrue(TEXT("Pull beyond the damage radius, no height or centre overshoot"),
                LastMissile == Skill * 100 + 11 && Target.Equals({200., 10., 55.}, .01));
            Target.Y = 600.;
            Step(40.f, Origin);
            TestTrue(TEXT("Expired field"), Target.Y == 600.);
        }
        Begin(Skill, {200., 1581., 0.});
        Step(1.f, Origin);
        TestEqual(TEXT("Outside the body-overlap radius"), LastMissile, 0);
        Step(2.f, Shifted);
        Step(3.f, Shifted);
        TestTrue(TEXT("Next pulse moves with caster"), Target.Y < 1581.);
        const FVector Once = Target;
        Step(3.f, Shifted);
        Step(5.f, Origin, false);
        TestTrue(TEXT("Pause and protected contacts"), Once.Equals(Target));
        Track.Begin(0, Origin);
        Step(30.f, Origin);
        TestTrue(TEXT("Cancel clears field"), Once.Equals(Target));
    }

    Begin(130846, {2000., 0., 50.});
    Step(2.f, Origin);
    TestEqual(TEXT("No pull before frame two"), LastMissile, 0);
    Step(14.f, Shifted);
    TestTrue(TEXT("First cast retains its launch anchor"),
        LastMissile == 13084624 && Target.Equals({710., 0., 50.}, .01));
    Step(27.f, Shifted);
    TestTrue(TEXT("Gap between casts"), Target.Equals({710., 0., 50.}, .01));
    Step(29.f, Shifted);
    TestTrue(TEXT("Second cast follows, two frame speed cap"),
        LastMissile == 13084625 && Target.Y > 0. &&
        FMath::IsNearlyEqual(FVector::Dist2D({710., 0., 50.}, Target), 500., .01));
    Begin(130846, {180., 60., 0.});
    Step(14.f, Origin);
    TestTrue(TEXT("No launch away from player at point blank"), Target.Equals({180., 10., 0.}, .01));
    Begin(130846, {3781., 0., 0.});
    Step(40.f, Origin);
    TestEqual(TEXT("Outside both casts"), LastMissile, 0);
    return true;
}

// -NanamiGardener -GardenHP=500. One real hit kills the opponent. Before that
// contact the only horizontal motion should come from the independent drag.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiGatherOpponent, "PGR.Gather.Opponent",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FNanamiGatherOpponent::RunTest(const FString&)
{
    UWorld* World = AutomationCommon::GetAnyGameWorld();
    auto* PC = World ? Cast<ATrainingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Session = PC ? PC->GetTrainingTarget() : nullptr;
    auto* Pawn = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
    auto* Form = Pawn ? Pawn->FindComponentByClass<UNanamiFormComponent>() : nullptr;
    if (!Form || !Session || !Session->GetGardener() || Session->GetHealth() != 500)
    {
        AddError(TEXT("Gather fixture requires -NanamiGardener -GardenHP=500"));
        return false;
    }
    Session->SetSparring(false);
    Form->AddStarlight(100.f);
    auto TickGather = [this, World, PC, Pawn, Session, Stage = 0, At = World->GetTimeSeconds(),
        Spot = FVector::ZeroVector, bSawDrag = false]() mutable
    {
        const double Now = World->GetTimeSeconds();
        auto* Enemy = Session->GetGardener();
        auto Key = [PC](bool bDown)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Three,
                bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
        };
        if (!IsValid(Enemy) || Now - At > 6.)
        {
            Key(false);
            AddError(TEXT("Missing opponent or no contact during charged spin"));
            return true;
        }
        auto PlaceFar = [&]()
        {
            Spot = Pawn->GetActorLocation() + Pawn->GetActorRightVector() * 1150. + Pawn->GetActorForwardVector() * 200.;
            Spot.Z = Enemy->GetActorLocation().Z;
            Enemy->SetActorLocation(Spot);
        };
        if (Stage == 0 && Now - At > .35)
        {
            PlaceFar();
            Key(true);
            ++Stage;
        }
        else if (Stage == 1)
        {
            const double Moved = FVector::Dist2D(Spot, Enemy->GetActorLocation());
            if (!Session->IsDefeated())
            {
                if (Moved > 100. && !Session->GetHitCount() && Session->GetLostHealth() == 0)
                    bSawDrag = true;
                return false;
            }
            TestTrue(TEXT("Pulled before a single damaging contact"), bSawDrag && Moved > 400. &&
                Session->GetHitCount() == 1 && Enemy->bDead);
            Spot = Enemy->GetActorLocation();
            At = Now;
            ++Stage;
        }
        else if (Stage == 2 && Now - At > .15)
        {
            TestTrue(TEXT("Dead opponent no longer moves"), FVector::Dist2D(Spot, Enemy->GetActorLocation()) < .1);
            Session->Place(*Pawn);
            Enemy = Session->GetGardener();
            if (!IsValid(Enemy)) { Key(false); AddError(TEXT("Could not reset opponent")); return true; }
            PlaceFar();
            At = Now;
            ++Stage;
        }
        else if (Stage == 3 && Now - At > .2)
        {
            Key(false);
            TestTrue(TEXT("Replacement ignores old emitter"), !Session->GetHitCount() &&
                FVector::Dist2D(Spot, Enemy->GetActorLocation()) < .1);
            return true;
        }
        return false;
    };
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MoveTemp(TickGather)));
    return true;
}
#endif
