#pragma once

#include "Components/ActorComponent.h"
#include "NanamiFaceLightingComponent.generated.h"

class UCombatComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class USkeletalMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

UCLASS(ClassGroup=(Rendering), meta=(BlueprintSpawnableComponent))
class PGRCOMBAT_API UNanamiFaceLightingComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UNanamiFaceLightingComponent();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void UpdateFaceAxes();
    bool UpdateUltimateLight(USkeletalMeshComponent& Mesh, const FVector& HeadPivot);
    void SetUltimateLight(USkeletalMeshComponent& Mesh, const FVector& Direction);
    void CreateShadowMap(USkeletalMeshComponent& Mesh);
    void UpdateShadowMap(USkeletalMeshComponent& Mesh);
    FVector SceneKey() const;
    void CreateFringeLayers(USkeletalMeshComponent& Mesh);

    UPROPERTY()
    TObjectPtr<UMaterialInterface> FringeDepthMaterial;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> IrisDepthMaterial;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> HairHETMaterial;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> IrisDepthMesh;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> FaceOccluder;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> EyeReceiver;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> HairHETMesh;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> FaceReceiverMaterial;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> EyeReceiverMaterial;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> FringeDepthMesh;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> FaceReceiverMesh;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> TransparentHair;
    float EyeThroughWeight = .27f;
    int32 ClosedEyeCurveCount = 0;
    FName EyeCloseCurves[11];

    UPROPERTY()
    TObjectPtr<UMaterialInterface> ShadowCasterMaterial;
    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> ShadowView;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> ShadowCaster;
    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> ShadowDepth;
    int32 FollowIndex = INDEX_NONE;
    FVector CharacterKey = FVector::ZeroVector;
    bool bUseSceneKey = true;

    TWeakObjectPtr<USkeletalMeshComponent> RenderMesh;
    TWeakObjectPtr<UCombatComponent> Combat;
    int64 LightInstance = 0;
    FQuat LightHeading = FQuat::Identity;
    FDelegateHandle PoseHandle;
    int32 HeadIndex = INDEX_NONE;
};
