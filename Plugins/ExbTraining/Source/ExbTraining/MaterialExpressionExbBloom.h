#pragma once

#include "Materials/MaterialExpressionCustomOutput.h"
#include "MaterialExpressionExbBloom.generated.h"

// This output belongs to the character weight pass. Surface opacity remains coverage.
UCLASS(MinimalAPI, CollapseCategories)
class UMaterialExpressionExbBloom final : public UMaterialExpressionCustomOutput
{
    GENERATED_BODY()
public:
    UMaterialExpressionExbBloom(const FObjectInitializer& Init) : Super(Init)
    {
#if WITH_EDITORONLY_DATA
        Outputs.Reset();
        bHidePreviewWindow = true;
#endif
    }

    UPROPERTY()
    FExpressionInput Weight;

    virtual FString GetFunctionName() const override { return TEXT("GetExbCharacterBloom"); }
    virtual FString GetDisplayName() const override { return TEXT("Exb Character Bloom"); }

#if WITH_EDITOR
    virtual int32 Compile(FMaterialCompiler* Compiler, int32 OutputIndex) override;
    virtual void GetCaption(TArray<FString>& Names) const override { Names.Add(GetDisplayName()); }
    virtual void GetShaderTags(TArray<FName>& Tags) override { Tags.AddUnique(TEXT("ExbCharacterBloom")); }
#endif
};
