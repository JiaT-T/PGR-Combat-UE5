#include "Training/GardenerOpponent.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
    // Attrib 9021. Shared by the practice body and the unrestricted behaviour.
    constexpr float WalkSpeed = 120.f;
    constexpr float RunSpeed = 280.f;
    constexpr float TurnSpeed = 480.f;
    constexpr float CloseRange = 300.f; // 1#620
    constexpr double ChoiceInterval = 1. / 20.;
}

bool AGardenerOpponent::PrepareBrain()
{
    if (!ArmEvidenceTree()) return false;
    // Keep the 92210 model, stats and spawn board intact. Its 922100 override
    // closes slots 4/5. 90210 uses the same model with the unfiltered 9021 pool.
    const bool bBase = FParse::Param(FCommandLine::Get(), TEXT("GardenBaseAI"));
    for (int32 I = 1; I <= 5; ++I)
    {
        FCandidate Entry;
        Entry.Index = bBase ? SourceBoard2.FindRef(219 + I) : I;
        if (!Entry.Index) continue;
        int32 Skill = 0;
        if (!ReadBaseMove(Entry.Index, Skill, Entry.Range, Entry.Cooldown, Entry.bOutside) ||
            Skill != 902100 + Entry.Index) return false;
        Candidates.Add(Entry);
    }
    if (Candidates.IsEmpty()) return false;
    int32 Seed = FMath::Rand();
    FParse::Value(FCommandLine::Get(), TEXT("GardenSeed="), Seed);
    Decisions.Initialize(Seed);
    NextChoice = ChoiceInterval;
    RunCheck = 5.;
    UE_LOG(LogTemp, Display, TEXT("GARDEN brain pool=%d slots=%d seed=%d"), bBase ? 92210 : 90210, Candidates.Num(), Seed);
    return true;
}

void AGardenerOpponent::TurnTowardPlayer(float Degrees)
{
    const FVector To = Player->GetActorLocation() - GetActorLocation();
    if (To.IsNearlyZero() || Degrees <= 0.f) return;
    const float Yaw = FMath::FixedTurn(float(GetActorRotation().Yaw), float(To.Rotation().Yaw), Degrees);
    SetActorRotation(FRotator(0., Yaw, 0.));
}

void AGardenerOpponent::Locomotion(FName Clip)
{
    if (Pose != Clip) PlayPhase(EPhase::Idle, Clip);
}

bool AGardenerOpponent::PathBlocked(FVector Delta) const
{
    // 299290 rejects an obstructed lane before committing. Use the same body
    // size and collision channel for the directional probes in 1039436..49.
    FCollisionQueryParams Params(SCENE_QUERY_STAT(GardenerChargeLane), false, this);
    Params.AddIgnoredActor(Player.Get());
    Delta.Z = 0.;
    const FVector From = GetActorLocation();
    return GetWorld()->SweepTestByChannel(From, From + Delta, FQuat::Identity, ECC_Pawn,
        FCollisionShape::MakeSphere(Hull->GetScaledCapsuleRadius() - 1.f), Params);
}

void AGardenerOpponent::Reposition(float Dt, float Distance)
{
    // 1038834/1038904: try directions in order. These are individual checks
    // out of 10000, not weights to add together or normalise.
    constexpr int32 Chance[][4] = {
        {0, 9000, 0, 0}, {1000, 1111, 2500, 3333},
        {8000, 0, 5000, 10000}, {10000, 0, 10000, 10000}
    };
    const int32 Band = Distance <= 300.f ? 0 : Distance <= 700.f ? 1 : Distance <= 2500.f ? 2 : 3;
    const FVector Ahead = GetActorForwardVector();
    const FVector Right = GetActorRightVector();
    const FVector Directions[] = {Ahead, -Ahead, -Right, Right};
    const FName Names[] = {TEXT("Walk"), TEXT("Walkb"), TEXT("Walkl"), TEXT("Walkr")};
    if (Band != LastBand || BattleTime >= MoveUntil)
    {
        LastBand = Band;
        MoveUntil = BattleTime + Decisions.RandRange(3, 6);
        Direction = INDEX_NONE;
        for (int32 I = 0; I < UE_ARRAY_COUNT(Directions); ++I)
        {
            if (!Chance[Band][I] || Decisions.RandRange(1, 10000) > Chance[Band][I]) continue;
            if (PathBlocked(Directions[I] * 100.)) continue;
            Direction = I;
            break;
        }
    }
    if (Direction == INDEX_NONE)
    {
        Locomotion(TEXT("Stand2"));
        return;
    }
    Locomotion(Names[Direction]);
    Shift(Directions[Direction] * WalkSpeed * Dt);
}

void AGardenerOpponent::Pursue(float Dt)
{
    const FVector To = Player->GetActorLocation() - GetActorLocation();
    const float Distance = To.Size2D();
    TurnTowardPlayer(TurnSpeed * Dt);
    if (BattleTime < ReadyAt)
    {
        Reposition(Dt, Distance);
        return;
    }
    const float Angle = FMath::Abs(FMath::FindDeltaAngleDegrees(float(GetActorRotation().Yaw), float(To.Rotation().Yaw)));
    if (Distance <= CloseRange) bRunning = false;
    if (BattleTime >= RunCheck)
    {
        RunCheck = BattleTime + 5.;
        if (Distance > RunSpeed / 50.f * 100.f) bRunning = true;
    }

    // 1039673 samples the pool before 1042687 tests the selected move.
    // Keep the sampling cadence independent of rendering FPS and matrix time.
    if (BattleTime + 1.e-6 >= NextChoice)
    {
        NextChoice = BattleTime + ChoiceInterval;
        FCandidate& Pick = Candidates[Decisions.RandRange(0, Candidates.Num() - 1)];
        const bool bInRange = Pick.bOutside ? Distance > Pick.Range : Distance <= Pick.Range;
        if (bInRange && BattleTime >= Pick.ReadyAt && Angle <= (Distance > 200.f ? 2.f : 15.f) &&
            (!Pick.bOutside || !PathBlocked(To)) && RequestAttack(Pick.Index))
        {
            LastBand = INDEX_NONE;
            Pick.ReadyAt = BattleTime + Pick.Cooldown;
            // 1039080/1038765: the whole-second counter must exceed 2#601.
            ReadyAt = BattleTime + Decisions.RandRange(2, 3) + 1;
            RunCheck = ReadyAt + 5.;
            UE_LOG(LogTemp, Display, TEXT("GARDEN choose slot=%d t=%.3f cm=%.1f angle=%.2f shared=%.3f ready=%.3f"),
                Pick.Index, BattleTime, Distance, Angle, ReadyAt, Pick.ReadyAt);
            return;
        }
    }

    if (Distance <= CloseRange || Angle > 70.f)
    {
        Locomotion(TEXT("Stand2"));
        return;
    }
    Locomotion(bRunning ? TEXT("Run") : TEXT("Walk"));
    const float TravelCm = FMath::Min(Distance - CloseRange, Dt * (bRunning ? RunSpeed : WalkSpeed));
    // Step along the facing axis during the last part of a turn.
    Shift(GetActorForwardVector() * TravelCm);
}

bool AGardenerOpponent::Rush(float Distance)
{
    FHitResult Contact;
    // The player's own movement sweep must also pass through the dodged
    // launcher. Ignoring the victim only on our sweep drags it down the lane.
    if (Sent.Contains(90210601) && !bConnected && Hull->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)
        Hull->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    AddActorWorldOffset(GetActorForwardVector() * Distance, true, &Contact);
    return Contact.bBlockingHit && Contact.GetActor() != Player.Get() && Contact.ImpactNormal.Z < .7;
}
