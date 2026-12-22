#include "Combat/NanamiProfile.h"
#include "Combat/NanamiFormComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace NanamiStrike
{
    FTrainingProfile FTrainingProfile::AtLevel(ENanamiRank Rank, int32 Level, int32 Grade, int32 EnemyLevel)
    {
        // PC 4.9.1 / 1760446. Character 1051005, star 0. Attrib and
        // AttribPromoted share IDs 105053..105055. Fire and lightning
        // have the same attack growth for these three unmodified ranks.
        struct FStats { double Life, Power, Defense; };
        static constexpr FStats Base[] = {
            {448.88, 89.78, 70.53},
            {555.19, 111.04, 87.24},
            {661.5, 132.3, 103.95}
        };
        static constexpr FStats Growth[] = {
            {19.78, 3.96, 3.11},
            {23.77, 4.76, 3.74},
            {27.76, 5.55, 4.37}
        };
        // CharacterGrade rows 105501..105514 are absolute additions.
        static constexpr FStats Grades[] = {
            {0.0, 0.0, 0.0},
            {42.53, 8.51, 6.68},
            {92.14, 18.43, 14.47},
            {148.84, 29.77, 23.38},
            {212.63, 42.53, 33.4},
            {283.5, 56.7, 44.53},
            {368.55, 73.71, 57.89},
            {467.78, 93.56, 73.48},
            {581.18, 116.24, 91.3},
            {708.75, 141.75, 111.34},
            {850.5, 170.1, 133.62},
            {1006.43, 201.29, 158.11},
            {1190.7, 238.14, 187.07},
            {1417.5, 283.5, 222.71}
        };
        FTrainingProfile Result;
        if (Level > 0)
        {
            const int32 R = FMath::Clamp(int32(Rank), 0, int32(UE_ARRAY_COUNT(Base)) - 1);
            const int32 Gains = FMath::Clamp(Level, 1, 80) - 1;
            const auto& Extra = Grades[FMath::Clamp(Grade, 1, int32(UE_ARRAY_COUNT(Grades))) - 1];
            Result.PlayerLife = Base[R].Life + Growth[R].Life * Gains + Extra.Life;
            Result.Attack = Base[R].Power + Growth[R].Power * Gains + Extra.Power;
            Result.PlayerDefense = Base[R].Defense + Growth[R].Defense * Gains + Extra.Defense;
        }
        if (EnemyLevel > 0)
        {
            // Npc 92210. Base row 9021, promoted row 9100 before stage revisions.
            const int32 Gains = FMath::Clamp(EnemyLevel, 1, 100) - 1;
            Result.OpponentLife = 1 + 50 * Gains;
            Result.OpponentAttack = 1. + 8.325 * Gains;
            Result.Penetration = 6.25 * Gains;
            Result.ResistBP = 2000 + 5 * Gains;
            Result.ReductionBP = 5 * Gains;
        }
        return Result;
    }

    FTrainingProfile FTrainingProfile::FromOptions(ENanamiRank Rank)
    {
        int32 Level = 0, Grade = 1, EnemyLevel = 0;
        const TCHAR* Args = FCommandLine::Get();
        FParse::Value(Args, TEXT("NanamiLevel="), Level);
        FParse::Value(Args, TEXT("NanamiGrade="), Grade);
        FParse::Value(Args, TEXT("GardenLevel="), EnemyLevel);
        return AtLevel(Rank, Level, Grade, EnemyLevel);
    }

    double FTrainingProfile::PhysicalScale() const
    {
        // FightConfig.DamageFormulaParam. Local approximation for the
        // opponent's normal channel only. Elemental strikes use resistances.
        constexpr double DefenseParam = 3000.;
        return DefenseParam / (DefenseParam + FMath::Max(0., PlayerDefense - Penetration));
    }
}
