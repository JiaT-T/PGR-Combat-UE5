#pragma once

#include "Components/ActorComponent.h"
#include "NanamiFaceLightingComponent.generated.h"

class UCombatComponent;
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
    void CreateFringeLayers(USkeletalMeshComponent& Mesh);

    UPROPERTY()
    TObjectPtr<UMaterialInterface> FringeDepthMaterial;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> FaceReceiverMaterial;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> EyeReceiverMaterial;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> FringeDepthMesh;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> FaceReceiverMesh;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> EyeReceiver;
    float EyeThroughWeight = .27f;
    int32 ClosedEyeCurveCount = 0;
    FName EyeCloseCurves[11];

    TWeakObjectPtr<USkeletalMeshComponent> RenderMesh;
    TWeakObjectPtr<UCombatComponent> Combat;
    int64 LightInstance = 0;
    FQuat LightHeading = FQuat::Identity;
    FDelegateHandle PoseHandle;
    int32 HeadIndex = INDEX_NONE;
};
