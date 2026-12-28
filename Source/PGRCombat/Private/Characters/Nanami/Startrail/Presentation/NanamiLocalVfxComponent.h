#pragma once

#include "Camera/TrainingCameraCurveProvider.h"
#include "Components/ActorComponent.h"
#include "Motion/CombatEffectNotifyOverride.h"
#include "UObject/SoftObjectPath.h"
#include "NanamiLocalVfxComponent.generated.h"

class UAnimInstance;
class UAnimSequenceBase;
class UMaterialInterface;
class UProceduralMeshComponent;
class USkeletalMeshComponent;
class UPointLightComponent;
class UCombatMotionComponent;
struct FCombatMontagePlayback;
struct FNanamiWeaponThunder;
struct FStreamableHandle;

UCLASS(Config = Game, ClassGroup = (Combat), meta = (BlueprintSpawnableComponent, DisplayName = "Nanami Startrail VFX"))
class UNanamiLocalVfxComponent : public UActorComponent, public ICombatEffectNotifyOverride, public ITrainingCameraCurveProvider
{
    GENERATED_BODY()

public:
    UNanamiLocalVfxComponent();
    // Combat contacts use world-space anchors and survive montage transitions.
    void PlayContact(int32 Slot, int32 Missile, const FVector& Feet, const FVector& Direction);
    void PlayReceiverDeath(int32 Slot, const FVector& Feet, const FQuat& Facing);
    void PlayMatrix(const FTransform& At);
    void PlayGuard(const FTransform& At);
    void PlayMarkBurst(int32 Slot, const FVector& HitCase);
    void SyncReceiverEffects(int32 Slot, const FVector& HitCase, bool bArmor, bool bResist, bool bMarked);
    void ResetFeedback(bool bIncludePlayer, int32 Slot = INDEX_NONE);
    void SyncFocusMarker(int32 Slot, const FVector& HitCase, bool bManual, bool bIntro, double Started);
    bool IsPlayingFeedback(const TCHAR* Clip) const;
    FString GetTrainingCameraCurveFile(FName Action) const override;
    TOptional<FSphere> GetTrainingCameraEffectBounds() const override;
    bool ReplacesEffectNotify(const USkeletalMeshComponent& Mesh, const UAnimSequenceBase& Animation,
        const UAnimNotify& Notify) const override;

protected:
    void InitializeComponent() override;
    void UninitializeComponent() override;
    // 按当前蒙太奇实例触发挂点，并推进已经生成的独立特效。
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    UPROPERTY(Config)
    FDirectoryPath VfxRoot;

    UPROPERTY(Config)
    TSoftObjectPtr<UMaterialInterface> SwordTrailMaterial;

    UPROPERTY(Config)
    FFilePath Attack42CameraFile;

    // Training preset only. The project has no progression system for passive 1608040.
    UPROPERTY(Config)
    bool bTrainingYellowLeap = false;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> Sword04FlashMaterial;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> WeaponThunderMaterial;

#if WITH_EDITORONLY_DATA
    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInterface>> PreviewMaterials;
#endif

    TMap<FString, int32> SourceQueues;
    FString DataPath(const FString& Filename) const;
    void OnMontageStarted(const FCombatMontagePlayback& Playback);
    void SyncUltimateField();
    TWeakObjectPtr<class UNanamiFormComponent> FieldSource;
    TWeakObjectPtr<UCombatMotionComponent> Motion;

    struct FCue
    {
        FName Action;
        FString Clip;
        float Seconds = 0;
        FString Anchor;
        FVector Offset = FVector::ZeroVector;
        float Scale = 1;
        bool bActionBound = false;
        bool bRequiresEnhancedAxe = false;
        float EndSeconds = 0;
    };

    struct FClip
    {
        TArray<FString> Layers;
        TArray<TArray<int32>> Offsets;
        TArray<uint8> Bytes;
    };

    struct FPlayback
    {
        const FClip* Clip = nullptr;
        FCue Cue;
        TArray<TWeakObjectPtr<UProceduralMeshComponent>> Layers;
        TArray<bool> Planted;
        TWeakObjectPtr<UPointLightComponent> SceneLight;
        bool bWorldFeedback = false;
        int32 ReceiverSlot = INDEX_NONE;
        double FocusStart = -1.;
        bool bFocusLoop = false;
        bool bSuppressed = false;
        TSharedPtr<FNanamiWeaponThunder> Thunder;
        FTransform Origin = FTransform::Identity;
        double Age = 0;
        float CancelBefore = 0.f;
        int32 LastFrame = INDEX_NONE;
        int32 MontageId = INDEX_NONE;
    };

    // 首次播放匹配的蒙太奇时读取七实的特效时间线。
    bool ReadCues();
    // 预读只准备资源，播放时机仍由当前蒙太奇的 Pending 决定。
    void PrefetchClip(const FString& ClipName);
    static TUniquePtr<FClip> ReadClip(const FString& ClipName, const FString& ClipFile);
    FString LayerMaterialPath(const FString& Scope, const FString& Asset) const;
    // 读取几何快照并缓存帧索引。
    const FClip* GetClip(const FString& ClipName);
    // 将一条表现事件生成到世界、落地点或武器骨骼。
    void StartCue(const FCue& Cue, int32 MontageId, double Overshoot, const FTransform* WorldPose = nullptr);
    void PrefetchFeedback();
    void PlayFeedback(const TCHAR* Name, const FTransform& Pose, FName Trigger, int32 Slot = INDEX_NONE);
    void StopFeedback(FName Trigger, int32 Slot = INDEX_NONE);
    void UpdateFeedback(FPlayback& Fx, bool bCinematic);
    void FaceDeathParticles(const FTransform& Pose, TArray<FVector>& Positions) const;
    // 根据挂点方式计算本次特效的局部到世界变换。
    FTransform GetOrigin(const FCue& Cue) const;
    void UpdateAxe42(FPlayback& Fx, float DeltaSeconds) const;
    void UpdateSword04Charge(FPlayback& Fx, double PreviousAge) const;
    // 刷新该次特效的可见网格，不参与角色的碰撞或根运动。
    void ApplyFrame(FPlayback& Effect, int32 Frame) const;
    // 回收本次播放创建的渲染组件。
    static void DestroyPlayback(FPlayback& Effect);

    // 从实际剑刃世界轨迹生成第四段拖尾，而不是重播预览相机的轨迹。
    void TickSwordTrail(float Time);
    void ResetSwordTrail();
    TWeakObjectPtr<UProceduralMeshComponent> SwordTrail;
    TArray<FTransform> SwordTrailPoses;
    TArray<float> SwordTrailTimes;
    int32 SwordTrailMontage = INDEX_NONE;
    bool bSwordTrailLogged = false;

    TArray<FCue> Cues;
    // Times resolved per montage instance. The immutable table is shared by both routes.
    TArray<FCue> Pending;
    TArray<FPlayback> Active;
    TMap<FString, TUniquePtr<FClip>> Clips;
    // A null entry reserves a clip during its file read. Keep the handles across casts and GC.
    TMap<FString, TSharedPtr<FStreamableHandle>> ClipLoads;
    uint32 LoadGeneration = 0;
    TWeakObjectPtr<USkeletalMeshComponent> CharacterMesh;
    TWeakObjectPtr<UAnimInstance> PlannedAnim;
    bool bYellowHoldExitSeen = true;
    int32 PlannedMontageId = INDEX_NONE;
    float PlannedSectionStart = 0;
    double YellowReturnStartPelvisZ = 0.0;
};
