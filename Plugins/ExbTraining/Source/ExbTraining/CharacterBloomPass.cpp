#include "CharacterBloomPass.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshMaterialShader.h"
#include "MeshPassProcessor.inl"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "SceneInterface.h"
#include "PrimitiveSceneInfo.h"
#include "ScenePrivate.h"
#include "SceneRendererInterface.h"
#include "SceneRendering.h"
#include "SimpleMeshDrawCommandPass.h"

namespace Exb
{
DECLARE_GPU_STAT_NAMED(ExbCharacterWeights, TEXT("ExbCharacterWeights"));

class FCharacterWeightVS final : public FMeshMaterialShader
{
    DECLARE_SHADER_TYPE(FCharacterWeightVS, MeshMaterial);
public:
    FCharacterWeightVS() = default;
    FCharacterWeightVS(const ShaderMetaType::CompiledShaderInitializerType& Init) : FMeshMaterialShader(Init) {}
    static bool ShouldCompilePermutation(const FMeshMaterialShaderPermutationParameters& P)
    {
        return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5) &&
            P.MaterialParameters.MaterialDomain == MD_Surface &&
            P.MaterialParameters.MaterialShaderTags.Contains(TEXT("ExbCharacterBloom"));
    }
};

class FCharacterWeightPS final : public FMeshMaterialShader
{
    DECLARE_SHADER_TYPE(FCharacterWeightPS, MeshMaterial);
public:
    FCharacterWeightPS() = default;
    FCharacterWeightPS(const ShaderMetaType::CompiledShaderInitializerType& Init) : FMeshMaterialShader(Init) {}
    static bool ShouldCompilePermutation(const FMeshMaterialShaderPermutationParameters& P)
    {
        return FCharacterWeightVS::ShouldCompilePermutation(P);
    }
};

IMPLEMENT_MATERIAL_SHADER_TYPE(, FCharacterWeightVS, TEXT("/ExbTraining/CharacterBloom.usf"), TEXT("CharacterVS"), SF_Vertex);
IMPLEMENT_MATERIAL_SHADER_TYPE(, FCharacterWeightPS, TEXT("/ExbTraining/CharacterBloom.usf"), TEXT("CharacterPS"), SF_Pixel);

class FWeightProcessor final : public FMeshPassProcessor
{
public:
    FWeightProcessor(const FScene* InScene, const FSceneView& InView, FMeshPassDrawListContext* Context)
        : FMeshPassProcessor(EMeshPass::Num, InScene, InView.GetFeatureLevel(), &InView, Context) {}

    uint32 Opaque = 0;
    uint32 Translucent = 0;

    void AddMeshBatch(const FMeshBatch& Mesh, uint64 Mask, const FPrimitiveSceneProxy* Proxy, int32 StaticId = -1) override
    {
        const auto* MaterialProxy = Mesh.MaterialRenderProxy;
        const auto* Mat = MaterialProxy ? MaterialProxy->GetMaterialNoFallback(FeatureLevel) : nullptr;
        if (!Mat || !Mesh.VertexFactory || !Mesh.bUseForMaterial) return;

        FMaterialShaderTypes Types;
        Types.AddShaderType<FCharacterWeightVS>();
        Types.AddShaderType<FCharacterWeightPS>();
        FMaterialShaders Found;
        TMeshProcessorShaders<FCharacterWeightVS, FCharacterWeightPS> Pair;
        if (!Mat->TryGetShaders(Types, Mesh.VertexFactory->GetType(), Found) ||
            !Found.TryGetVertexShader(Pair.VertexShader) || !Found.TryGetPixelShader(Pair.PixelShader)) return;

        const bool bTranslucent = IsTranslucentBlendMode(*Mat);
        FMeshPassProcessorRenderState State;
        // Only pixels that won the main depth test may supply an opaque weight.
        // Never write scene/custom depth or touch either stencil.
        State.SetDepthStencilState(bTranslucent
            ? TStaticDepthStencilState<false, CF_DepthNearOrEqual>::GetRHI()
            : TStaticDepthStencilState<false, CF_Equal>::GetRHI());
        State.SetBlendState(bTranslucent
            ? TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI()
            : TStaticBlendState<CW_RGB>::GetRHI());

        FMeshMaterialShaderElementData Element;
        Element.InitializeMeshMaterialData(ViewIfDynamicMeshCommand, Proxy, Mesh, StaticId, true);
        const auto Override = ComputeMeshOverrideSettings(Mesh);
        FMeshDrawCommandSortKey Key = FMeshDrawCommandSortKey::Default;
        Key.PackedData = (uint64(bTranslucent) << 63) | uint64(Opaque + Translucent);
        BuildMeshDrawCommands(Mesh, Mask, Proxy, *MaterialProxy, *Mat, State, Pair,
            ComputeMeshFillMode(*Mat, Override), ComputeMeshCullMode(*Mat, Override),
            Key, EMeshPassFeatures::Default, Element);
        if (bTranslucent) ++Translucent; else ++Opaque;
    }
};

BEGIN_SHADER_PARAMETER_STRUCT(FCharacterPassParameters, )
    SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
    SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneUniformParameters, Scene)
    SHADER_PARAMETER_STRUCT_INCLUDE(FInstanceCullingDrawParams, InstanceCullingDrawParams)
    RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

FRDGTextureRef DrawCharacterWeights(FRDGBuilder& Graph, const FSceneView& View, FRDGTextureRef SceneDepth, FPrimitiveComponentId Character)
{
    if (!View.bIsViewInfo || !Character.IsValid() || !View.Family->Scene) return nullptr;

    // Reuse this view's skinned vertex factories and visibility decisions.
    // Only access them during graph construction. Do not retain proxy pointers.
    const FViewInfo& Info = static_cast<const FViewInfo&>(View);
    const FScene* Scene = View.Family->Scene->GetRenderScene();
    if (!Scene) return nullptr;
    const FPrimitiveSceneInfo* Primitive = View.Family->Scene->GetPrimitiveSceneInfo(Character);
    if (!Primitive || !Info.PrimitiveVisibilityMap.IsValidIndex(Primitive->GetIndex()) ||
        !Info.PrimitiveVisibilityMap[Primitive->GetIndex()]) return nullptr;
    RDG_EVENT_SCOPE_STAT(Graph, ExbCharacterWeights, "ExbCharacterWeights");
    auto* Target = Graph.CreateTexture(FRDGTextureDesc::Create2D(SceneDepth->Desc.Extent, PF_FloatR11G11B10,
        FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("Exb.CharacterWeights"));
    auto* Params = Graph.AllocParameters<FCharacterPassParameters>();
    Params->View = View.ViewUniformBuffer;
    Params->Scene = GetSceneUniformBufferRef(Graph, View);
    Params->RenderTargets[0] = FRenderTargetBinding(Target, ERenderTargetLoadAction::EClear);
    Params->RenderTargets.DepthStencil = FDepthStencilBinding(SceneDepth, ERenderTargetLoadAction::ELoad,
        ERenderTargetLoadAction::ENoAction, FExclusiveDepthStencil::DepthRead_StencilNop);
    AddSimpleMeshPass(Graph, Params, Scene, View, nullptr, RDG_EVENT_NAME("Exb skinned material weights"), Info.ViewRect,
        [&Info, Scene, Primitive](FDynamicPassMeshDrawListContext* Context)
        {
            FWeightProcessor Processor(Scene, Info, Context);
            // UE 5.8 caches draw commands for GPU-skinned meshes by default.
            // Respect the selected LOD, section visibility and the overlay batch.
            for (const FStaticMeshBatch& Batch : Primitive->StaticMeshes)
            {
                if (Info.StaticMeshVisibilityMap.IsValidIndex(Batch.Id) && Info.StaticMeshVisibilityMap[Batch.Id])
                {
                    Processor.AddMeshBatch(Batch, ~0ull, Primitive->Proxy, Batch.Id);
                }
            }
            const int32 Index = Primitive->GetIndex();
            if (Info.PrimitiveViewRelevanceMap[Index].bDynamicRelevance &&
                Info.DynamicMeshElementRanges.IsValidIndex(Index))
            {
                const auto Range = Info.DynamicMeshElementRanges[Index];
                for (int32 I = Range.X; I < Range.Y; ++I)
                {
                    const FMeshBatchAndRelevance& Item = Info.DynamicMeshElements[I];
                    if (Item.GetRenderInMainPass() && Item.PrimitiveSceneProxy == Primitive->Proxy)
                        Processor.AddMeshBatch(*Item.Mesh, ~0ull, Primitive->Proxy);
                }
            }
#if WITH_DEV_AUTOMATION_TESTS
            static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("TraceNanamiBloom"));
            if (bTrace) UE_LOG(LogTemp, Display, TEXT("EXB_CHARACTER_WEIGHTS %llu opaque=%u translucent=%u"),
                uint64(GFrameCounterRenderThread), Processor.Opaque, Processor.Translucent);
#endif
        });
    return Target;
}
}
