#include "Camera/TrainingPlayerController.h"

#include "Character/PGRCombatCharacter.h"
#include "Combat/CombatComponent.h"
#include "Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Training/GardenerOpponent.h"
#include "Training/NanamiDefenseComponent.h"
#include "Training/NanamiTrainingTarget.h"

ANanamiTrainingTarget* ATrainingPlayerController::GetOpponent(int32 Slot) const
{
    return Opponents.IsValidIndex(Slot) ? Opponents[Slot].Get() : nullptr;
}

ANanamiTrainingTarget* ATrainingPlayerController::GetFocusTarget() const
{
    auto* Target = GetOpponent(Selection.GetFocus());
    return Target && !Target->IsDefeated() ? Target : nullptr;
}

ANanamiTrainingTarget* ATrainingPlayerController::GetDisplayTarget() const
{
    if (auto* Locked = GetFocusTarget()) return Locked;
    for (const int32 Slot : {Selection.GetFightTarget(), Selection.GetCandidate()})
    {
        auto* Target = GetOpponent(Slot);
        if (Target && !Target->IsDefeated()) return Target;
    }
    return nullptr;
}

ANanamiTrainingTarget* ATrainingPlayerController::GetTrainingTarget() const
{
    if (auto* Target = GetDisplayTarget()) return Target;
    // Training shortcuts and probes still need a session during respawn.
    for (const auto& Entry : Opponents)
        if (Entry.IsValid() && !Entry->IsDefeated()) return Entry.Get();
    return GetOpponent(0);
}

void ATrainingPlayerController::ToggleTarget()
{
    if (GetTrainingTarget()) RemoveOpponents();
    else PlaceTarget();
}

void ATrainingPlayerController::ResetSelection()
{
    int32 Mode = int32(NanamiTargeting::EMode::Advanced);
    FParse::Value(FCommandLine::Get(), TEXT("PGRFocusType="), Mode);
    Selection.Reset(Mode >= 1 && Mode <= 3 ? NanamiTargeting::EMode(Mode) : NanamiTargeting::EMode::Advanced);
    CastSlot = INDEX_NONE;
    CastId = 0;
    CastSection = NAME_None;
    HeldFocusKey = EKeys::Invalid;
    bRecenter = false;
    UpdateFocusMarker();
}

void ATrainingPlayerController::RemoveOpponents()
{
    ResetSelection();
    for (const auto& Entry : Opponents)
        if (Entry.IsValid()) Entry->Destroy();
    Opponents.Reset();
}

void ATrainingPlayerController::ToggleSparring()
{
    auto* Target = GetTrainingTarget();
    if (!Target) return;
    const bool bEnable = !Target->IsSparring();
    for (const auto& Entry : Opponents)
        if (Entry.IsValid()) Entry->SetSparring(bEnable);
}

void ATrainingPlayerController::PulseTarget()
{
    if (auto* Target = GetTrainingTarget()) Target->QueuePulse();
}

void ATrainingPlayerController::PlaceTarget()
{
    if (!GetCharacter() || !IsLocalPlayerController() || GetNetMode() != NM_Standalone ||
        !GetWorld()->GetMapName().EndsWith(TEXT("L_NanamiTraining"))) return;

    // Opt-in training formation only. Both existing maps keep their single spawn.
    int32 Count = 1;
    if (FParse::Param(FCommandLine::Get(), TEXT("NanamiGardener")))
        FParse::Value(FCommandLine::Get(), TEXT("GardenCount="), Count);
    Count = FMath::Clamp(Count, 1, 3);
    Opponents.SetNum(Count);
    for (int32 Slot = 0; Slot < Count; ++Slot)
    {
        if (Opponents[Slot].IsValid()) continue;
        FActorSpawnParameters Params;
        Params.Owner = this;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Entry = GetWorld()->SpawnActor<ANanamiTrainingTarget>(Params);
        if (!Entry) continue;
        Entry->SetSlot(Slot);
        Opponents[Slot] = Entry;
    }
    ResetOpponents();
}

void ATrainingPlayerController::ResetOpponents()
{
    if (!GetCharacter()) return;
    ResetSelection();
    if (auto* Defense = GetCharacter()->FindComponentByClass<UNanamiDefenseComponent>())
        Defense->Readout().Clear();
    for (const auto& Entry : Opponents)
        if (Entry.IsValid()) Entry->Place(*GetCharacter());
    UpdateSelection(NanamiTargeting::ECommand::None);
}

FTransform ATrainingPlayerController::ApplyAttackTravel(const FTransform& WorldMotion)
{
    FTransform Result = WorldMotion;
    // Skill offsets and animation deltas feed the same movement pass. Keep
    // the original root motion, vertical displacement and collision sweep.
    double Time;
    if (CastCursor(Time))
    {
        const auto* Target = GetOpponent(CastSlot);
        if (Target && !Target->IsDefeated())
        {
            const FVector Extra = Travel.Advance(Time, GetCharacter()->GetActorLocation(), Target->GetActorLocation());
            if (!Extra.IsNearlyZero())
            {
                Result.AddToTranslation(Extra);
                UE_LOG(LogTemp, Verbose, TEXT("FOCUS travel id=%lld slot=%d skill=%s time=%.4f added=%.3f"),
                    CastId, CastSlot, *CastSection.ToString(), Time, Extra.Size2D());
            }
        }
    }
    for (const auto& Entry : Opponents)
        if (Entry.IsValid()) Result = Entry->LimitAttackTravel(Result);
    return Result;
}

void ATrainingPlayerController::OnOpponentDefeated(int32 Slot)
{
    Selection.Invalidate(Slot);
    if (CastSlot == Slot) CastSlot = INDEX_NONE;
    UpdateFocusMarker();
}

void ATrainingPlayerController::TapFocus()
{
    if (Selection.GetMode() == NanamiTargeting::EMode::Smart)
    {
        if (!GetFocusTarget()) Recenter();
        return;
    }
    UpdateSelection(NanamiTargeting::ECommand::Tap);
}

void ATrainingPlayerController::ReleaseFocus()
{
    HeldFocusKey = EKeys::Invalid;
    UpdateSelection(NanamiTargeting::ECommand::Release);
}

void ATrainingPlayerController::UpdateSelection(NanamiTargeting::ECommand Command)
{
    using namespace NanamiTargeting;
    const auto* Fighter = Cast<APGRCombatCharacter>(GetPawn());
    if (!Fighter || Opponents.IsEmpty()) return;
    const auto* Combat = Fighter->FindComponentByClass<UCombatComponent>();
    if (!Combat || Combat->GetCurrentLife() <= 0.f)
    {
        if (Selection.GetFocus() != INDEX_NONE || Selection.GetCandidate() != INDEX_NONE || CastId != 0 ||
            (Selection.IsManual() && Selection.GetMode() != EMode::Manual))
            ResetSelection();
        return;
    }

    TArray<FEnemy, TInlineAllocator<3>> Enemies;
    for (const auto& Entry : Opponents)
    {
        if (!Entry.IsValid() || Entry->IsDefeated() || !IsValid(Entry->GetGardener())) continue;
        Enemies.Add(FEnemy{Entry->GetSlot(), Entry->GetActorLocation()});
    }

    FContext Context;
    Context.Enemies = Enemies;
    Context.Origin = Fighter->GetActorLocation();
    Context.Facing = Fighter->GetActorForwardVector();
    Context.Move = Fighter->GetCombatMoveDirection();
    Context.Now = GetWorld()->GetTimeSeconds();
    Context.bInSkill = Combat->GetActiveInstanceId() != 0;
    Context.bHit = Combat->IsReacting();
    Context.bDodging = Combat->IsDodging();
    Context.bRunning = !Context.bInSkill && !Context.bHit && !Context.Move.IsNearlyZero() &&
        !Fighter->GetVelocity().IsNearlyZero();
    const uint32 Before = Selection.GetRevision();
    Selection.Step(Context, Command);
    if (Selection.GetRevision() != Before || Command != ECommand::None)
    {
        UE_LOG(LogTemp, Display, TEXT("FOCUS t=%.3f event=%d manual=%d candidates=%d attack=%d fight=%d camera=%d intro=%d"),
            Context.Now, int32(Command), Selection.IsManual(), Enemies.Num(), Selection.GetCandidate(),
            Selection.GetFightTarget(), Selection.GetFocus(), Selection.HasIntro());
    }
    UpdateFocusMarker();
}

void ATrainingPlayerController::UpdateFocusMarker()
{
    if (!GetPawn()) return;
    if (auto* Fx = GetPawn()->FindComponentByClass<UNanamiLocalVfxComponent>())
    {
        const auto* Locked = GetFocusTarget();
        Fx->SyncFocusMarker(Locked ? Locked->GetSlot() : INDEX_NONE, Locked ? Locked->HitCase() : FVector::ZeroVector,
            Selection.IsManual(), Selection.HasIntro(), Selection.GetFocusTime());
    }
}
