#pragma once

#include "CoreMinimal.h"
#include "GardenerChargePawn.h"
#include "Combat/NanamiStrike.h"
#include "Training/NanamiGather.h"
#include "GardenerOpponent.generated.h"

class ANanamiTrainingTarget;
class UNanamiDefenseComponent;
class UCapsuleComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

namespace GardenerCombat
{
    struct FBlow
    {
        int32 Missile, State, Type, Center;
        float Stun, Hover, Protection, MoveSeconds;
        float Speed, Accel, AirSpeed, AirAccel, Rise, Fall, ResetHeight;
    };

    constexpr float RiseGravity = 1500.f;
    constexpr float FallGravity = 3000.f;

    // Integrate until the movement window closes or the velocity reaches zero.
    float Travel(float Speed, float Accel, float Seconds, float Age);
    const FBlow* Lookup(int32 Missile);
}

// A single training opponent. The training session advances the Pawn after player
// animation sampling so outgoing strikes and incoming contacts have a defined order.
UCLASS(Transient, NotPlaceable)
class AGardenerOpponent final : public AGardenerChargePawn
{
    GENERATED_BODY()
public:
    AGardenerOpponent();
    bool Prepare(ACharacter& Player, UNanamiDefenseComponent& Defense);
    bool RequestAttack(int32 Slot);
    void Advance(float Seconds, bool bAutomatic);
    void BeginGather(int32 Skill, const FTransform& Origin);
    bool AdvanceGather(float Frame, const FTransform& PoseTransform);
    void PullOnHit(int32 Frame, const FVector& Center);
    bool AdvancePull(float Frame);
    void CancelAttack();
    void SetPresentationPaused(bool bHide);
    void SyncMatrixOutline(double Elapsed);
    float WarningLeft() const;
    static float CollisionRadius();
    FVector Feet() const;
    float FloorHeight() const { return GroundZ - CollisionRadius(); }
    const GardenerCombat::FBlow* IncomingBlow() const;
    void ConfirmImpact() { bConnected = true; }
    bool IsReady() const;
    FName GetPhaseName() const;
    float GetHeight() const { return Height; }
    int32 GetContactCount() const { return ContactsSent; }
    virtual float TakeDamage(float Amount, const FDamageEvent& Event, AController* Source, AActor* Causer) override;

private:
    enum class EPhase : uint8 { Idle, Attack, Stun, Flight, Fall, Down, Rise, Dead };
    void PlayPhase(EPhase Phase, FName Clip, float Duration = 0.f);
    void React(const GardenerCombat::FBlow* Blow, bool bKilled);
    void StepReaction(float Dt);
    struct FCandidate
    {
        int32 Index = 0;
        float Range = 0.f, Cooldown = 0.f;
        double ReadyAt = 0.;
        bool bOutside = false;
    };
    bool PrepareBrain();
    void Pursue(float Dt);
    void Locomotion(FName Clip);
    void TurnTowardPlayer(float Degrees);
    bool PathBlocked(FVector Delta) const;
    void Reposition(float Dt, float Distance);
    double MoveUntil = 0.;
    int32 LastBand = INDEX_NONE, Direction = INDEX_NONE;
    bool StartMove(int32 Index);
    bool Loops() const;
    bool Rush(float Distance);
    void StepAttack(float Dt, const FVector& PlayerSample);
    NanamiStrike::FTrack AttackTrack;
    FVector PreviousPlayer = FVector::ZeroVector;
    TArray<FCandidate, TInlineAllocator<5>> Candidates;
    FRandomStream Decisions;
    double BattleTime = 0., NextChoice = 0., ReadyAt = 0., RunCheck = 0.;
    bool bRunning = false;
    void Strike(const NanamiStrike::FWindow& Window);
    void Shift(const FVector& Delta);
    void Land();
    void SetPose(FName Clip);
    void SamplePose();
    float StrideCm = 0.f, StridePhase = 0.f;
    FVector MeshOrigin = FVector::ZeroVector;

    UPROPERTY() TObjectPtr<UCapsuleComponent> Hull;
    TWeakObjectPtr<ACharacter> Player;
    TWeakObjectPtr<UNanamiDefenseComponent> Defense;
    UPROPERTY() TObjectPtr<UMaterialInterface> MatrixMaterial;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> PriorOutline;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> MatrixOutline;
    EPhase Phase = EPhase::Idle;
    FName Pose;
    float Age = 0.f, Duration = 0.f;
    float Height = 0.f, StartHeight = 0.f, GroundZ = 0.f;
    float ProtectedFor = 0.f;
    GardenerCombat::FGatherTrack Gather;
    GardenerCombat::FBluePull Pull;
    FVector Away = FVector::ZeroVector;
    const GardenerCombat::FBlow* Reaction = nullptr;
    int32 Slot = 0, ContactsSent = 0;
    double Power = 2500.;
    const NanamiStrike::FWindow* Dispatch = nullptr;
    bool bConnected = false;
    bool bPausedForCamera = false;
    TSet<int32> Sent;
};
