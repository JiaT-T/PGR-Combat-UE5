#pragma once
#include "Combat/NanamiProfile.h"

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "Combat/NanamiStrike.h"
#include "Combat/NanamiStatus.h"
#include "GameFramework/Actor.h"
#include "NanamiTrainingTarget.generated.h"

class UCombatComponent;
class UCombatMotionComponent;
class UNanamiFormComponent;
class UNanamiOrbComponent;
class USoundWave;

UCLASS()
class UNanamiImpactCamera : public UCameraModifier
{
    GENERATED_BODY()

public:
    void Kick(const NanamiStrike::FWindow& Window);
    virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;
    void Clear() { Remaining = 0.f; }

private:
    float Remaining = 0.f;
    float Duration = 0.f;
    float Intensity = 0.f;
    float Hz = 0.f;
};

class AGardenerOpponent;

// The real opponent receives gameplay hits. Isolated automation can exercise
// the same damage and resource path with a fixed, non-rendering receiver.
UCLASS(NotPlaceable, Transient)
class ANanamiTrainingTarget : public AActor
{
    GENERATED_BODY()

public:
    ANanamiTrainingTarget();
    void Place(ACharacter& Player);
    void SetSlot(int32 Value) { Slot = Value; }
    int32 GetSlot() const { return Slot; }
    FVector HitCase() const;
    void SetSparring(bool bEnabled);
    void QueuePulse();
    bool HasActiveMark() const { return HP > 0 && MarkMagic != 0; }
    void QueueGuardDetonation() { DetonateAt = 0.; }
    AGardenerOpponent* GetGardener() const { return Gardener; }
    bool IsDefeated() const { return HP <= 0; }
    void KickCamera(const NanamiStrike::FWindow& W) { if (Camera.IsValid()) Camera->Kick(W); }
    bool IsSparring() const { return bSparring; }
    float GetWarningLeft() const { return WarningLeft; }
    float GetThreatClock() const { return ThreatClock; }
    FTransform LimitAttackTravel(const FTransform& WorldMotion) const;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual float TakeDamage(float Amount, const FDamageEvent& Event, AController* Source, AActor* Causer) override;
    int32 GetHitCount() const { return Hits; }
    int32 GetHealth() const { return HP; }
    int32 GetMaxHealth() const { return MaxHP; }
    uint32 GetPlacementSerial() const { return PlacementSerial; }
    double GetLastDamageTime() const { return LastDamageTime; }
    int32 GetLostHealth() const { return MaxHP - HP; }
    const NanamiStrike::FReceiverStatus& GetStatus() const { return Status; }
    // Presentation of a resolved receiver buff. This never grants a new shred to the attacker.
    bool ObserveArmorAffix(int32 BuffId, bool bApplied) { return HP > 0 && Status.Special.Set(BuffId, bApplied); }
    int32 GetFieldHits() const { return FieldHits; }
    int32 GetBurnHits() const { return BurnHits; }

private:
    friend class AGardenerOpponent;
    int32 AcceptDamage(float Amount, AController* Source, AActor* Causer);
    int32 ReceivingMissile() const { return CurrentMissile; }
    bool PlaceGardener(const FVector& At);
    void UpdateOpponent(float Dt);
    UPROPERTY() TObjectPtr<AGardenerOpponent> Gardener;
    int32 Slot = 0;
    int32 CurrentMissile = 0;
    FVector ImpactForward = FVector::ForwardVector;
    FVector ImpactCenter = FVector::ZeroVector;
    int32 NextAttack = 1;
    int32 MaxHP = 1000000;
    NanamiStrike::FTrainingProfile Profile;
    float Radius = 46.f;
    int32 HP = MaxHP;
    uint32 PlacementSerial = 0;
    double LastDamageTime = -100.;
    int32 Hits = 0;
    int64 Instance = 0;
    FName Section;
    NanamiStrike::FTrack Track;
    TWeakObjectPtr<ACharacter> Attacker;
    TWeakObjectPtr<UCombatComponent> Combat;
    TWeakObjectPtr<UCombatMotionComponent> Motion;
    TWeakObjectPtr<UNanamiFormComponent> Form;
    TWeakObjectPtr<UNanamiOrbComponent> Orbs;
    TWeakObjectPtr<UNanamiImpactCamera> Camera;

    TWeakObjectPtr<class UNanamiDefenseComponent> Defense;
    TWeakObjectPtr<class UNanamiLocalVfxComponent> FeedbackVfx;
    static constexpr float WindUp = 1.4f;
    static constexpr float DangerRadius = 205.f;
    float ThreatClock = 0.f;
    float WarningLeft = 0.f;
    float NextWarning = 0.f;
    bool bSparring = false;
    bool bStrong = false;
    int32 PulseCount = 0;
    FVector Center = FVector::ZeroVector;
    void UpdatePulses(float Delta);

    void AdvanceStrikes();
    void DetonateMark();
    double DetonateAt = -1.;
    int32 MarkMagic = 0;
    int64 MarkSource = 0;
    bool bResolvingMark = false;
    bool bPeriodic = false;
    NanamiStrike::FReceiverStatus Status;
    NanamiStrike::FUltimateField Field;
    int32 FieldHits = 0;
    int32 BurnHits = 0;
    void AccumulateHeat();
    void AdvanceStatus(float DeltaSeconds);
    void ApplyPeriodic(int32 Magic, int32 Ratio, int32 Ordinal);
    void Contact(const NanamiStrike::FWindow& Window, int32 Frame, int32 Index, const FTransform& Emitter);
    void ReleaseImpact();
    void PlayImpact(const NanamiStrike::FWindow& Window, int32 Index, int32 Applied, bool bMark);
    NanamiStrike::FUltimateLag Lag;
    float ReceiverRate = 1.f;
    bool bCinematic = false;
    double DefeatedAt = -100.;
    double ReleaseAt = -100.;
    double LastSound = -100.;
    double LastStop = -100.;
    float OriginalRate = 1.f;
    int32 HeldMontage = INDEX_NONE;
    int32 SoundIndex = 0;
    UPROPERTY() TArray<TObjectPtr<USoundWave>> HitSounds;
};
