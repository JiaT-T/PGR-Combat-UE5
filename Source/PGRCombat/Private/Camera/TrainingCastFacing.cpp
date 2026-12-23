#include "Camera/TrainingPlayerController.h"

#include "Character/PGRCombatCharacter.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Motion/CombatMotionComponent.h"
#include "Training/NanamiTrainingTarget.h"

namespace
{
NanamiTargeting::ECommand CastCommand(FName Action)
{
    using namespace NanamiTargeting;
    if (Action == TEXT("DodgeTravel") || Action == TEXT("DodgeBack")) return ECommand::Dodge;
    if (Action == TEXT("Attack51") || Action == TEXT("Attack52")) return ECommand::Ultimate;
    if (Action == TEXT("Attack11") || Action == TEXT("Attack12") ||
        Action == TEXT("Attack21") || Action == TEXT("Attack22") ||
        Action == TEXT("YellowAxeToSword") || Action == TEXT("YellowSwordToAxe")) return ECommand::Skill;
    if (Action == TEXT("Attack01") || Action == TEXT("Attack02") || Action == TEXT("Attack03") ||
        Action == TEXT("Attack04") || Action == TEXT("Attack61") || Action == TEXT("Attack62") ||
        Action == TEXT("Attack63") || Action == TEXT("Attack64") || Action == TEXT("YellowHold") ||
        Action == TEXT("Attack42")) return ECommand::Basic;
    return ECommand::None;
}
}

void ATrainingPlayerController::OnCastStarted(FName Action, int64 InstanceId)
{
    using namespace NanamiTargeting;
    auto* Fighter = Cast<APGRCombatCharacter>(GetPawn());
    if (!Fighter || !Fighter->FindComponentByClass<UNanamiFormComponent>()) return;
    const ECommand Command = CastCommand(Action);
    CastId = 0;
    CastSlot = INDEX_NONE;
    CastSection = NAME_None;
    if (Command == ECommand::None) return;
    UpdateSelection(Command);
    if (!IsAttack(Command)) return;

    const auto* Target = GetOpponent(Selection.GetCandidate());
    const FVector Aim = Target ? Target->GetActorLocation() - Fighter->GetActorLocation() : Fighter->GetCombatMoveDirection();
    const bool bHold = Action == TEXT("YellowHold") || Action == TEXT("Attack42");
    // 1015924/1015930, 1015956/1015961 and 980938/980943 face the
    // candidate (or movement) BEFORE checking the CastSkillByNpc range.
    // The hold branches use their own Turn keys and never call 1727.
    if (!bHold && !Aim.GetSafeNormal2D().IsNearlyZero())
        Fighter->SetActorRotation(FRotator(0., Aim.Rotation().Yaw, 0.));

    CastId = InstanceId;
    const double CastRange = Command == ECommand::Skill ? 1000. : 1500.;
    if (Target && (bHold || Aim.Size2D() <= CastRange)) CastSlot = Target->GetSlot();
    CastSection = Action;
    PreviousCastTime = 0.;
    if (CastSlot != INDEX_NONE)
        Travel.Begin(Action, Fighter->GetActorLocation(), Target->GetActorLocation());
    UE_LOG(LogTemp, Verbose, TEXT("FOCUS cast id=%lld action=%s aim=%d bound=%d yaw=%.2f"),
        InstanceId, *Action.ToString(), Selection.GetCandidate(), CastSlot, Fighter->GetActorRotation().Yaw);
}

bool ATrainingPlayerController::CastCursor(double& Time)
{
    auto* Fighter = GetCharacter();
    if (!CastId || !Fighter) return false;
    const auto* Combat = Fighter->FindComponentByClass<UCombatComponent>();
    if (!Combat || Combat->GetActiveInstanceId() != CastId)
    {
        CastId = 0;
        CastSlot = INDEX_NONE;
        return false;
    }
    const auto* Motion = Fighter->FindComponentByClass<UCombatMotionComponent>();
    if (!Motion) return false;
    Time = Motion->GetActionMontagePosition();
    if (Combat->GetActiveActionId() == TEXT("YellowHold"))
    {
        const FName Section = Motion->GetCurrentActionSection();
        float Start, End;
        if (Section.IsNone() || !Motion->GetActionSectionRange(Section, Start, End) || End <= Start) return false;
        if (CastSection != Section)
        {
            // Each section is a separate CastSkillByNpc in the source tree.
            CastSection = Section;
            PreviousCastTime = 0.;
            CastSlot = Selection.GetCandidate();
            if (const auto* Target = GetOpponent(CastSlot))
                Travel.Begin(Section, Fighter->GetActorLocation(), Target->GetActorLocation());
        }
        Time -= Start;
        if (Section == TEXT("Attack44") || Section == TEXT("Attack47")) Time *= 1.5 / (End - Start);
    }
    return CastSlot != INDEX_NONE;
}

void ATrainingPlayerController::UpdateCastTurn()
{
    double Time;
    if (!CastCursor(Time) || Time <= PreviousCastTime) return;
    auto* Fighter = GetCharacter();
    const double From = PreviousCastTime;
    PreviousCastTime = Time;
    const auto* Target = GetOpponent(CastSlot);
    if (!Target || Target->IsDefeated()) return;
    const FVector Aim = (Target->GetActorLocation() - Fighter->GetActorLocation()).GetSafeNormal2D();
    if (Aim.IsNearlyZero()) return;
    const double Yaw = Fighter->GetActorRotation().Yaw;
    const double Delta = FMath::FindDeltaAngleDegrees(Yaw, Aim.Rotation().Yaw);
    const double Step = NanamiTargeting::CastYawStep(CastSection, From, Time, Delta);
    if (!FMath::IsNearlyZero(Step)) Fighter->SetActorRotation(FRotator(0., Yaw + Step, 0.));
}
