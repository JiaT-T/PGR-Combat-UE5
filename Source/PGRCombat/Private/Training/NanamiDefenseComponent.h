#pragma once

#include "CoreMinimal.h"
#include "Combat/NanamiReadout.h"
#include "Combat/NanamiStatus.h"
#include "Components/ActorComponent.h"
#include "NanamiDefenseComponent.generated.h"

class ACharacter;
class AGardenerOpponent;
class UAnimMontage;
class UAnimSequence;
class UCombatComponent;
class UCombatMotionComponent;
class UNanamiFormComponent;
class UNanamiOrbComponent;

// Owned by the player, so removing the stand cannot strand a stunned or defeated pawn.
UCLASS(Transient)
class UNanamiDefenseComponent final : public UActorComponent
{
    GENERATED_BODY()

public:
    UNanamiDefenseComponent();
    static UNanamiDefenseComponent* Attach(ACharacter& Pawn);
    bool AvoidContact(const AActor* Source);
    void Guarded(AActor* Source, bool bShockwave, int32 Added);
    bool EmitsGuardPulse(int64 Id) const { return Id != 0 && Id == GuardPulseInstance; }
    void ReceiveImpact(float Lost, float PriorShield, AGardenerOpponent* Enemy, bool bArmored);
    void EnterMatrix();
    void HitStop(float Rate, int32 Frames);
    NanamiStrike::FReadout& Readout() { return Feedback; }
    const NanamiStrike::FReadout& Readout() const { return Feedback; }
    void ApplyReceiverTime(NanamiStrike::FReceiverClock& Clock) const;
    float GetThreatRate() const;
    float MatrixRemaining() const;
    double MatrixStartedAt() const { return MatrixUntil > 0. ? MatrixUntil - 3.2 : -1.; }
    double LastHurtAt() const { return HurtAt; }
    bool IsDefeated() const { return bDefeated; }
    bool HasReactionClip() const;
    void ResetPlayer();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick Type, FActorComponentTickFunction* Fn) override;

private:
    int64 GuardPulseInstance = 0;
    NanamiStrike::FReadout Feedback;
    void PlayReaction(bool bDeath, bool bHeavy, float HitDuration, float Rise);
    enum class ELaunch : uint8 { None, Air, Landing, Rising };
    void EndLaunch();
    void PlayLaunchStage(ELaunch Next);
    ELaunch Launch = ELaunch::None;
    float GravityBeforeLaunch = 1.f;
    int32 LaunchSet = 0;
    UPROPERTY() TArray<TObjectPtr<UAnimSequence>> LaunchClips;
    void ReleasePause();
    void RestoreWeapons();
    TArray<FIntPoint> HiddenWeapons;
    void ImpactPause();
    void UpdatePause(double Now, double Delta = 0.);
    void BeforeMovement(UWorld* World, ELevelTick TickType, float Delta);
    FDelegateHandle PauseTick;

    UPROPERTY() TObjectPtr<ACharacter> Player;
    UPROPERTY() TObjectPtr<UCombatComponent> Combat;
    UPROPERTY() TObjectPtr<UCombatMotionComponent> Motion;
    UPROPERTY() TObjectPtr<UNanamiOrbComponent> Orbs;
    UPROPERTY() TObjectPtr<UNanamiFormComponent> Form;
    UPROPERTY() TObjectPtr<UAnimSequence> SwordDeath;
    UPROPERTY() TObjectPtr<UAnimSequence> AxeDeath;
    UPROPERTY() TObjectPtr<UAnimMontage> Reaction;
    UPROPERTY() TArray<TObjectPtr<UAnimSequence>> Clips;

    int64 DodgedInstance = 0;
    double SlowUntil = -1.;
    double MatrixUntil = -1.;
    double HurtAt = -1.;
    double RecoverAt = -1.;
    int32 PausedInstance = INDEX_NONE;
    int64 PausedAction = 0;
    double OpeningEnd = -1.;
    NanamiStrike::FReceiverClock HitClock;
    float RateBeforePause = 1.f;
    float AppliedRate = 1.f;
    bool bContactPaused = false;
    bool bDefeated = false;
    FVector PushDirection = FVector::ZeroVector;
    float PushAge = 0.f, PushSeconds = 0.f, PushSpeed = 0.f, PushAccel = 0.f;
};
