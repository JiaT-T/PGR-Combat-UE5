#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "TrainingBloomSubsystem.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
class FTrainingBloomView;

UCLASS()
class TRAININGBLOOM_API UTrainingBloomSubsystem final : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Deinitialize() override;
#if WITH_EDITOR
    void Prepare(UMaterialInterface& Material);
#endif
    void SetBattleView(bool bEnabled);
    void LoadLayers(const FString& Root, const FString& Manifest, const FString& Normals);
    bool HasLayer(const FString& Layer) const;
    void Track(UProceduralMeshComponent& Mesh, const FString& Layer);
    void SetSample(UProceduralMeshComponent& Mesh, int32 Sample);

private:
    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInterface>> WeightMaterials;

    TSharedPtr<FTrainingBloomView, ESPMode::ThreadSafe> Extension;
};
