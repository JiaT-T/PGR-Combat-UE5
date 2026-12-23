#pragma once

#include "CoreMinimal.h"

namespace NanamiProtection
{
    struct FGuard
    {
        int32 Reduction = 0;
        bool bArmored = false;
        bool bInvincible = false;
    };

    // SkillKeyframe at 20 Hz, inclusive AddSkillBuff, exclusive RemoveSkillBuff.
    // The caller supplies the live section cursor and the qualification captured
    // at action start. No timers survive an interrupt, a branch or a new cast.
    inline FGuard Resolve(FName Action, float Seconds, bool bEnhanced)
    {
        if (Seconds < 0.f) return {};
        const float Frame = Seconds * 20.f + UE_KINDA_SMALL_NUMBER;
        // 130813 -> state 26 for 0.4 s from the frame-5 entry. 130814 clears it on exit.
        if (Action == TEXT("Attack40") && Frame >= 5.f && Frame < 13.f) return {0, false, true};
        if (Action == TEXT("Attack42") && Frame < 60.f) return {0, true, true}; // 180851 + 180852
        if (Action == TEXT("YellowSwordToAxe") && Frame < 35.f) return {80, true}; // 180832 + 180836
        if (Action == TEXT("YellowAxeToSword") && Frame < 26.f) return {0, true}; // 180832
        if (Frame < 40.f)
        {
            if (Action == TEXT("Attack48")) return {80, true};
            if (Action == TEXT("Attack43") || Action == TEXT("Attack44") ||
                Action == TEXT("Attack45") || Action == TEXT("Attack46") ||
                Action == TEXT("Attack47")) return {70, true}; // 180832 + 180835
        }
        // Behavior 1308: 1015507 adds or refreshes 180838 + 180839 only for
        // qualified Flow attacks. 180837 clears them at these skill keyframes.
        if (bEnhanced && ((Action == TEXT("Attack61") && Frame < 35.f) ||
            ((Action == TEXT("Attack62") || Action == TEXT("Attack63")) && Frame < 40.f) ||
            (Action == TEXT("Attack64") && Frame < 45.f))) return {60, true};
        return {};
    }
}
