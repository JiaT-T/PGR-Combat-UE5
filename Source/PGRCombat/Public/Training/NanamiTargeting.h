#pragma once

#include "CoreMinimal.h"

// Behavior 1308 uses different notes for the cast candidate (2#2002), the
// fight target and the camera (2#2102). An input can change just one of them.
namespace NanamiTargeting
{
    // Input operation 137 and the pointer gesture both use the 200 ms check.
    constexpr double HoldSeconds = .2;
    enum class EMode : uint8 { Smart = 1, Manual = 2, Advanced = 3 };
    enum class ECommand : uint8 { None, Tap, Release, Basic, Skill, Ultimate, Dodge };

    struct FEnemy
    {
        int32 Slot;
        FVector Position;
        double Radius = 80.; // Npc 92210 BodyRadius, cm
    };

    struct FContext
    {
        TConstArrayView<FEnemy> Enemies;
        FVector Origin = FVector::ZeroVector;
        FVector Facing = FVector::ForwardVector;
        FVector Move = FVector::ZeroVector;
        double Now = 0.;
        bool bInSkill = false;
        bool bDodging = false;
        bool bHit = false;
        bool bRunning = false;

        const FEnemy* Find(int32 Slot) const;
    };

    struct FStickRule
    {
        double Weight;
        double Angle;
        double Range;
    };

    FStickRule StickRule(double Held);
    double Score(double Distance, double Range, double Dot, double Weight);
    bool IsAttack(ECommand Command);
    // Montage time in seconds. A single tick may cross either end of a turn.
    double TurnBudget(FName Section, double From, double To);
    double CastYawStep(FName Section, double From, double To, double DeltaYaw);

    // A skill can keep moving toward its recorded point after the UI has
    // switched. This state belongs to the current cast / hold section.
    class FCastTravel
    {
    public:
        void Begin(FName Section, const FVector& Origin, const FVector& Target);
        FVector Advance(double Time, const FVector& Origin, const FVector& Target);

    private:
        FName Action;
        FVector Goal = FVector::ZeroVector;
        FVector PreviousTarget = FVector::ZeroVector;
        FVector Direction = FVector::ZeroVector;
        double Position = 0.;
        double RecordedSpeed = 0.;
        int32 Completed = INDEX_NONE;
    };

    class FSelection
    {
    public:
        void Reset(EMode InMode = EMode::Advanced);
        void Step(const FContext& Frame, ECommand Command = ECommand::None);
        void Invalidate(int32 Slot);
        int32 GetCandidate() const { return Candidate; }
        int32 GetFightTarget() const { return Fight; }
        int32 GetFocus() const { return Focus; }
        bool IsManual() const { return bManual; }
        EMode GetMode() const { return Mode; }
        double GetFocusTime() const { return FocusTime; }
        bool HasIntro() const { return bIntro; }
        uint32 GetRevision() const { return Revision; }

    private:
        EMode Mode = EMode::Advanced;
        bool bManual = false;
        bool bExtended = false;
        bool bIntro = false;
        int32 Candidate = INDEX_NONE;
        int32 Fight = INDEX_NONE;
        int32 Focus = INDEX_NONE;
        int32 PreviousManual = INDEX_NONE;
        TArray<int32, TInlineAllocator<4>> Visited;
        FVector LastMove = FVector::ZeroVector;
        double MoveStart = 0.;
        double LastSwitch = -10.;
        double FocusTime = 0.;
        double Expire = 0.;
        double FightExpire = -1.;
        uint32 Revision = 0;

        int32 Search(const FContext& Frame, bool bUseSearcher, double Weight) const;
        int32 Next(const FContext& Frame);
        void ClearSearcher();
        void SetFocus(int32 Slot, double Now, bool bChangedMode = false);
    };
}
