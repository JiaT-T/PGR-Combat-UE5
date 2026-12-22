#pragma once

#include "CoreMinimal.h"

enum class ENanamiRank : uint8;

namespace NanamiStrike
{
    // The reproducible training preset stays unchanged unless a level is supplied.
    // A profile describes unequipped base attributes. Stage and account modifiers
    // are not part of the local character data.
    struct FTrainingProfile
    {
        double Attack = 1000.;
        double PlayerLife = 0.;
        double PlayerDefense = 0.;
        double OpponentAttack = 2500.;
        double Penetration = 0.;
        int32 OpponentLife = 150000;
        int32 ResistBP = 0;
        int32 ReductionBP = 0;

        static FTrainingProfile AtLevel(ENanamiRank Rank, int32 Level, int32 Grade, int32 EnemyLevel);
        static FTrainingProfile FromOptions(ENanamiRank Rank);
        double PhysicalScale() const;
    };
}
