#pragma once

#include "MaterialShader.h"
#include "MaterialShared.h"
#include "SceneManagement.h"
#include "ShaderParameterStruct.h"

class FTrainingWeightVS final : public FMaterialShader
{
    DECLARE_SHADER_TYPE(FTrainingWeightVS, Material);
public:
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Vertices)
        SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, Indices)
        SHADER_PARAMETER(uint32, FirstIndex)
        SHADER_PARAMETER(FVector2f, DepthTransform)
        SHADER_PARAMETER(FMatrix44f, LocalToTranslatedWorld)
    END_SHADER_PARAMETER_STRUCT()

    SHADER_USE_PARAMETER_STRUCT_WITH_LEGACY_BASE(FTrainingWeightVS, FMaterialShader);

    static bool ShouldCompilePermutation(const FMaterialShaderPermutationParameters& Params)
    {
        const auto& M = Params.MaterialParameters;
        return IsFeatureLevelSupported(Params.Platform, ERHIFeatureLevel::SM5)
            && M.MaterialDomain == MD_Surface && M.BlendMode == BLEND_Translucent
            && M.MaterialShaderTags.Contains(TEXT("TrainingBloomOpacity"));
    }
};

class FTrainingWeightPS final : public FMaterialShader
{
    DECLARE_SHADER_TYPE(FTrainingWeightPS, Material);
public:
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
    END_SHADER_PARAMETER_STRUCT()

    SHADER_USE_PARAMETER_STRUCT_WITH_LEGACY_BASE(FTrainingWeightPS, FMaterialShader);

    static bool ShouldCompilePermutation(const FMaterialShaderPermutationParameters& Params)
    {
        return FTrainingWeightVS::ShouldCompilePermutation(Params);
    }
};

inline bool TryGetTrainingWeightShaders(const FMaterial& Material, FMaterialShaders& Shaders)
{
    FMaterialShaderTypes Types;
    Types.AddShaderType<FTrainingWeightVS>();
    Types.AddShaderType<FTrainingWeightPS>();
    return Material.TryGetShaders(Types, nullptr, Shaders);
}
