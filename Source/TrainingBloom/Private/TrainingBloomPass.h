#pragma once

#include "CoreMinimal.h"
#include "RenderGraphFwd.h"
#include "ScreenPass.h"

class FMaterialRenderProxy;
struct FPostProcessMaterialInputs;

namespace TrainingBloom
{
enum class EBlend : uint8
{
    Alpha, AlphaDepth, ReplaceDepth, SceneMask
};

struct FStyle
{
    int32 Order = 0;
    int32 Queue = 0;
    EBlend Blend = EBlend::Alpha;
    uint8 Cull = 0;
    float ZOffset = 0.f;
};

struct FLayer
{
    const FMaterialRenderProxy* Proxy;
    FMatrix LocalToWorld;
    FVector Center;
    FPrimitiveComponentId Component;
    FStyle Style;
    uint32 FirstIndex;
    uint32 NumTriangles;
    bool bIgnoreDepth;
    bool bOpaqueInMainPass;
};

// One immutable snapshot per game view family. No UObject or section pointer crosses threads.
struct FFrame
{
    TArray<FVector4f> Attributes;
    TArray<uint32> Indices;
    TArray<FLayer> Layers;
};

FRDGTextureRef BuildChain(FRDGBuilder& Graph, const FSceneView& View, FRDGTextureRef Scene);
FScreenPassTexture Filter(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs);
FScreenPassTexture Display(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs);
FScreenPassTexture Render(FRDGBuilder& Graph, const FSceneView& View,
    const FPostProcessMaterialInputs& Inputs, const FFrame& Frame, bool bSendToExb);
}
