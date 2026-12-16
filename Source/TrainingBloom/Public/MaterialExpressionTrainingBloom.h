#pragma once

#include "Materials/MaterialExpression.h"
#include "MaterialExpressionTrainingBloom.generated.h"

// Opts this material into the weight pass without changing its main pass outputs.
UCLASS(MinimalAPI)
class UMaterialExpressionTrainingBloom : public UMaterialExpression
{
    GENERATED_BODY()

public:
    UMaterialExpressionTrainingBloom(const FObjectInitializer& Init) : Super(Init)
    {
#if WITH_EDITORONLY_DATA
        Outputs.Reset();
        bHidePreviewWindow = true;
#endif
    }
#if WITH_EDITOR
    virtual void GetCaption(TArray<FString>& Captions) const override
    {
        Captions.Add(TEXT("Training Bloom / write opacity"));
    }
    virtual void GetShaderTags(TArray<FName>& Tags) override
    {
        Tags.AddUnique(TEXT("TrainingBloomOpacity"));
    }
#endif
};
