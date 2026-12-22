#pragma once

#include "CoreMinimal.h"
#include "GardenerChargePawn.h"
#include "Combat/NanamiStrike.h"
#include "GardenerOpponent.generated.h"

class ANanamiTrainingTarget;
class UNanamiDefenseComponent;
class UCapsuleComponent;

namespace GardenerCombat
{
    struct FBlow
    {
        int32 Missile, State, Type, Center;
        float Stun, Hover, Protection, MoveSeconds;
        float Speed, Accel, AirSpeed, AirAccel, Rise, Fall, ResetHeight;
    };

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
    void Advance(float Seconds);
    void CancelAttack();
    void SetPresentationPaused(bool bHide);
    float WarningLeft() const;
    static float HurtRadius();
    FVector Feet() const;
    float FloorHeight() const { return GroundZ - HurtRadius(); }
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
    void StepAttack(float Dt);
    void Strike(const NanamiStrike::FWindow& Window);
    void Shift(const FVector& Delta);
    void Land();
    void SamplePose();

    UPROPERTY() TObjectPtr<UCapsuleComponent> Hull;
    TWeakObjectPtr<ACharacter> Player;
    TWeakObjectPtr<UNanamiDefenseComponent> Defense;
    EPhase Phase = EPhase::Idle;
    FName Pose;
    float Age = 0.f, Duration = 0.f;
    float Height = 0.f, StartHeight = 0.f, GroundZ = 0.f;
    float ProtectedFor = 0.f;
    FVector Away = FVector::ZeroVector;
    const GardenerCombat::FBlow* Reaction = nullptr;
    int32 Slot = 0, Power = 2500, ContactsSent = 0;
    const NanamiStrike::FWindow* Dispatch = nullptr;
    bool bConnected = false;
    bool bPausedForCamera = false;
    TSet<int32> Sent;
};
