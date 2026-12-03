#pragma once

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Combat/CombatTypes.h"

class APawn;
class UCombatMotionComponent;

namespace NanamiTrainingGM
{
    bool IsAllowed(const APawn* Pawn);

    enum class EForm { Sword, Axe, Both };
    struct FSkill
    {
        FName Action;
        const TCHAR* Label;
        ECombatCommand Command;
        EForm Form;
    };

    TConstArrayView<FSkill> GetSkills();
    bool IsConfigured(const FSkill& Skill, const UCombatMotionComponent* Motion, bool bAxe);
}
#endif
