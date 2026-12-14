#include "UI/NanamiTrainingGM.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Camera/TrainingPlayerController.h"
#include "Combat/NanamiFormComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Motion/CombatMotionComponent.h"

namespace NanamiTrainingGM
{
    bool IsAllowed(const APawn* Pawn)
    {
        const auto* PC = IsValid(Pawn) ? Cast<ATrainingPlayerController>(Pawn->GetController()) : nullptr;
        const UWorld* World = Pawn ? Pawn->GetWorld() : nullptr;
        return PC && PC->GetPawn() == Pawn && PC->IsLocalPlayerController() && World && World->IsGameWorld()
            && World->GetNetMode() == NM_Standalone
            && UWorld::RemovePIEPrefix(World->GetPackage()->GetName()) == TEXT("/Game/Maps/Training/Nanami/L_NanamiTraining")
            && Pawn->FindComponentByClass<UNanamiFormComponent>();
    }

    // The default map also contains axe-only IDs. Match Nanami's form rules before
    // asking Motion to resolve the actual equipped ability and its configured tasks.
    TConstArrayView<FSkill> GetSkills()
    {
        using enum ECombatCommand;
        static const FSkill Skills[] = {
            {TEXT("Attack01"), TEXT("普攻 · 一段"), BasicAttack, EForm::Sword},
            {TEXT("Attack02"), TEXT("普攻 · 二段"), BasicAttack, EForm::Sword},
            {TEXT("Attack03"), TEXT("普攻 · 三段"), BasicAttack, EForm::Sword},
            {TEXT("Attack04"), TEXT("普攻 · 四段"), BasicAttack, EForm::Sword},
            {TEXT("Attack61"), TEXT("普攻 · 一段"), BasicAttack, EForm::Axe},
            {TEXT("Attack62"), TEXT("普攻 · 二段"), BasicAttack, EForm::Axe},
            {TEXT("Attack63"), TEXT("普攻 · 三段"), BasicAttack, EForm::Axe},
            {TEXT("Attack64"), TEXT("普攻 · 四段"), BasicAttack, EForm::Axe},
            {TEXT("Attack11"), TEXT("红球 · 一段"), RedOrb, EForm::Sword},
            {TEXT("Attack12"), TEXT("红球 · 二段"), RedOrb, EForm::Sword},
            {TEXT("Attack21"), TEXT("蓝球 · 一段"), BlueOrb, EForm::Sword},
            {TEXT("Attack22"), TEXT("蓝球 · 二段"), BlueOrb, EForm::Sword},
            {TEXT("YellowSwordToAxe"), TEXT("黄球 · 切换盾斧"), YellowOrb, EForm::Sword},
            {TEXT("YellowAxeToSword"), TEXT("黄球 · 切换剑盾"), YellowOrb, EForm::Axe},
            {TEXT("YellowHold"), TEXT("黄球 · 焚冲"), YellowOrb, EForm::Sword},
            {TEXT("Attack99"), TEXT("盾斧重击"), BasicAttack, EForm::Axe},
            {TEXT("DodgeBack"), TEXT("后闪"), Dodge, EForm::Both},
            {TEXT("DodgeTravel"), TEXT("前闪"), Dodge, EForm::Both},
            {TEXT("Attack51"), TEXT("剑盾必杀"), Ultimate, EForm::Sword},
            {TEXT("Attack52"), TEXT("盾斧必杀"), Ultimate, EForm::Axe},
        };
        return Skills;
    }

    bool IsConfigured(const FSkill& Skill, const UCombatMotionComponent* Motion, bool bAxe)
    {
        return (Skill.Form == EForm::Both || Skill.Form == (bAxe ? EForm::Axe : EForm::Sword))
            && Motion && Motion->CanPlayAction(Skill.Action, Skill.Command);
    }
}
#endif
