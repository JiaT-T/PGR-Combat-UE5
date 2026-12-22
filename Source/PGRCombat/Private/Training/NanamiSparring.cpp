#include "Training/NanamiTrainingTarget.h"
#include "Training/NanamiDefenseComponent.h"
#include "Training/GardenerOpponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Combat/CombatComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"

void ANanamiTrainingTarget::SetSparring(bool bEnabled)
{
    bSparring = bEnabled;
    if (Gardener && !bEnabled) Gardener->CancelAttack();
    PulseCount = 0;
    WarningLeft = 0.f;
    NextWarning = ThreatClock + 2.f;
    UE_LOG(LogTemp, Display, TEXT("SPAR automatic=%d"), bEnabled);
}

void ANanamiTrainingTarget::QueuePulse()
{
    if (!HP || bCinematic || WarningLeft > 0.f || !Attacker.IsValid() || !Defense.IsValid() ||
        Defense->IsDefeated() || FVector::DistSquared2D(GetActorLocation(), Attacker->GetActorLocation()) > 1600.*1600.) return;
    if (Gardener)
    {
        if (Gardener->RequestAttack(NextAttack))
        {
            WarningLeft = Gardener->WarningLeft();
            NextAttack = NextAttack % 3 + 1;
        }
        return;
    }
    // Snapshot the danger zone once. It stays in world space while the player moves.
    Center = Attacker->GetActorLocation();
    Center.Z = GetActorLocation().Z + 4.;
    bStrong = ++PulseCount % 3 == 0;
    WarningLeft = WindUp;
    UE_LOG(LogTemp, Display, TEXT("SPAR windup n=%d heavy=%d at=%s"), PulseCount, bStrong, *Center.ToString());
}

void ANanamiTrainingTarget::UpdatePulses(float Delta)
{
    if (!Defense.IsValid()) return;
    if (!HP || bCinematic || Combat->GetActiveActionId() == TEXT("Attack51") ||
        Combat->GetActiveActionId() == TEXT("Attack52"))
    {
        WarningLeft = 0.f;
        NextWarning = ThreatClock + 1.2f;
        return;
    }
    const float Step = Delta * Defense->GetThreatRate();
    ThreatClock += Step;
    if (WarningLeft <= 0.f)
    {
        if (bSparring && ThreatClock >= NextWarning) QueuePulse();
        return;
    }
    WarningLeft = FMath::Max(0.f, WarningLeft - Step);
    if (WarningLeft > 0.f) return;
    NextWarning = ThreatClock + 2.6f;
    auto* Player = Attacker.Get();
    const float R = DangerRadius + Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
    const bool bContact = FVector::DistSquared2D(Center, Player->GetActorLocation()) <= R * R;
    const float Damage = bStrong ? 4000.f : 1500.f;
    UE_LOG(LogTemp, Display, TEXT("SPAR resolve n=%d damage=%.0f inside=%d distance=%.1f edge=%.1f"),
        PulseCount, Damage, bContact, FVector::Dist2D(Center, Player->GetActorLocation()), R);
    if (bContact)
        UGameplayStatics::ApplyDamage(Player, Damage, nullptr, this, UDamageType::StaticClass());
}

bool ANanamiTrainingTarget::PlaceGardener(const FVector& At)
{
    if (IsValid(Gardener)) Gardener->Destroy();
    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Radius = AGardenerOpponent::HurtRadius();
    Gardener = GetWorld()->SpawnActor<AGardenerOpponent>(At + FVector::UpVector * Radius, GetActorRotation(), Params);
    if (!Gardener || !Gardener->Prepare(*Attacker.Get(), *Defense.Get())) return false;
    MaxHP = 150000;
    FParse::Value(FCommandLine::Get(), TEXT("GardenHP="), MaxHP);
    MaxHP = FMath::Clamp(MaxHP, 1, 100000000);
    NextAttack = 1;
    return true;
}

void ANanamiTrainingTarget::UpdateOpponent(float Dt)
{
    if (!IsValid(Gardener)) { Destroy(); return; }
    const float Step = Dt * Defense->GetThreatRate();
    ThreatClock += Step;
    const FName Action = Combat->GetActiveActionId();
    const bool bUltimate = Action == TEXT("Attack51") || Action == TEXT("Attack52");
    if (!bCinematic) Gardener->Advance(Step);
    SetActorLocation(Gardener->Feet());
    WarningLeft = Gardener->WarningLeft();
    // Controlled training cadence only. No target selection, chase or player auto-facing.
    if (bUltimate || !Gardener->IsReady()) NextWarning = ThreatClock + 1.25f;
    else if (HP && bSparring && ThreatClock >= NextWarning)
    {
        QueuePulse();
        NextWarning = ThreatClock + 1.25f;
    }
}
