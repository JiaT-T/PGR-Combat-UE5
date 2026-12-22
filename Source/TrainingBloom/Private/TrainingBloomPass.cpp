#include "TrainingBloomPass.h"
#include "ExbEffectWeights.h"

#include "CommonRenderResources.h"
#include "GlobalShader.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#endif
#include "Materials/MaterialRenderProxy.h"
#include "PipelineStateCache.h"
#include "PixelShaderUtils.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "PrimitiveUniformShaderParameters.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "SceneTexturesConfig.h"
#include "WeightShaders.h"

namespace TrainingBloom
{
// The original SceneMask and opaque debris write depth. Keep both depth and stencil private.
class FCopyDepthPS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FCopyDepthPS);
    SHADER_USE_PARAMETER_STRUCT(FCopyDepthPS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneZ)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCopyDepthPS, "/TrainingBloom/Prefilter.usf", "CopyDepthPS", SF_Pixel);

class FPackPS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FPackPS);
    SHADER_USE_PARAMETER_STRUCT(FPackPS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
        SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, SceneInput)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Weight)
        SHADER_PARAMETER(FVector4f, SceneToWeight)
        SHADER_PARAMETER(FIntPoint, SceneOrigin)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FPackPS, "/TrainingBloom/Prefilter.usf", "PackPS", SF_Pixel);

class FDisplayPS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FDisplayPS);
    SHADER_USE_PARAMETER_STRUCT(FDisplayPS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Composite)
        SHADER_PARAMETER(FVector4f, DestToSource)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FDisplayPS, "/TrainingBloom/Prefilter.usf", "DisplayPS", SF_Pixel);

struct FTextures
{
    FIntRect Rect;
    FRDGTextureRef Weight;
    FRDGTextureRef Composite = nullptr;
};

// Each view owns a distinct pair. Never keep RDG handles on a component or across frames.
struct FViewBuffers
{
    TMap<const FSceneView*, FTextures> ByView;
};
}
RDG_REGISTER_BLACKBOARD_STRUCT(TrainingBloom::FViewBuffers);

namespace TrainingBloom
{
BEGIN_SHADER_PARAMETER_STRUCT(FRasterParameters, )
    SHADER_PARAMETER_STRUCT_INCLUDE(FTrainingWeightVS::FParameters, VS)
    SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
    RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

class FMaskRasterizer : public TStaticStateRHI<FMaskRasterizer, FRHIRasterizerState>
{
public:
    static FRasterizerStateRHIRef CreateRHI()
    {
        // Unity Offset -1, 0 in reversed Z.
        return RHICreateRasterizerState(FRasterizerStateInitializerRHI(FM_Solid, CM_CCW, 0.f, 1.f, ERasterizerDepthClipMode::DepthClip, false));
    }
};

static bool RasterLayer(FRDGBuilder& Graph, const FSceneView& View, const FTextures& Out,
    const FSceneTextureShaderParameters& SceneTextures,
    FRDGTextureRef Depth, FRDGBufferSRVRef Vertices, FRDGBufferSRVRef Indices, const FLayer& Layer, bool bMaskDepth = false)
{
    const FMaterial* Material = Layer.Proxy->GetMaterialNoFallback(View.GetFeatureLevel());
    FMaterialShaders Shaders;
    TShaderRef<FTrainingWeightVS> VS;
    TShaderRef<FTrainingWeightPS> PS;
    if (!Material || !TryGetTrainingWeightShaders(*Material, Shaders) ||
        !Shaders.TryGetVertexShader(VS) || !Shaders.TryGetPixelShader(PS))
    {
        return false;
    }

    const FVector Shift = View.ViewMatrices.GetPreViewTranslation();
    auto* Params = Graph.AllocParameters<FRasterParameters>();
    // DepthFade samples the scene, even when this pass writes a private copy of Z.
    Params->SceneTextures = SceneTextures.SceneTextures;
    Params->VS.Vertices = Vertices;
    Params->VS.Indices = Indices;
    Params->VS.FirstIndex = Layer.FirstIndex;
    // PC vertex programs use Unity metres for clip Z. SceneMask pass 1 pins Z to 0.0001.
    Params->VS.DepthTransform = bMaskDepth ? FVector2f(0.f, 0.01f) : FVector2f(1.f, 0.1f * Layer.Style.ZOffset);
    Params->VS.LocalToTranslatedWorld = FMatrix44f(Layer.LocalToWorld.ConcatTranslation(Shift));
    Params->RenderTargets[0] = FRenderTargetBinding(Out.Weight, ERenderTargetLoadAction::ELoad);
    Params->RenderTargets.DepthStencil = Layer.Style.Blend == EBlend::Alpha
        ? FDepthStencilBinding(Depth, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction,
            FExclusiveDepthStencil::DepthRead_StencilNop)
        : FDepthStencilBinding(Depth, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ELoad,
            FExclusiveDepthStencil::DepthWrite_StencilWrite);

    Graph.AddPass(RDG_EVENT_NAME("Bloom weight"), Params, ERDGPassFlags::Raster,
        [Params, VS, PS, Layer, bMaskDepth, Material, Rect = Out.Rect, &View](FRHICommandList& Cmd)
        {
            FGraphicsPipelineStateInitializer State;
            Cmd.ApplyCachedRenderTargets(State);
            State.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
            State.BoundShaderState.VertexShaderRHI = VS.GetVertexShader();
            State.BoundShaderState.PixelShaderRHI = PS.GetPixelShader();
            State.PrimitiveType = PT_TriangleList;
            const auto Blend = Layer.Style.Blend;
            const bool bMask = Blend == EBlend::SceneMask;
            State.RasterizerState = Layer.Style.Cull == 2 ? TStaticRasterizerState<FM_Solid, CM_CCW>::GetRHI()
                : Layer.Style.Cull == 1 ? TStaticRasterizerState<FM_Solid, CM_CW>::GetRHI()
                : TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
            if (bMask)
            {
                // SceneMask affects only stencil (pass 0) and depth (pass 1). Neither writes alpha.
                if (!bMaskDepth) State.RasterizerState = FMaskRasterizer::GetRHI();
                State.DepthStencilState = bMaskDepth
                    ? TStaticDepthStencilState<true, CF_Always, true, CF_Equal, SO_Keep, SO_Keep, SO_Keep,
                        true, CF_Equal, SO_Keep, SO_Keep, SO_Keep>::GetRHI()
                    : TStaticDepthStencilState<false, CF_DepthNearOrEqual, true, CF_Always, SO_Keep, SO_Keep, SO_Replace,
                        true, CF_Always, SO_Keep, SO_Keep, SO_Replace>::GetRHI();
                State.BlendState = TStaticBlendState<CW_NONE>::GetRHI();
            }
            else
            {
                // Opaque VFX already wrote their surface Z to the scene depth we copied.
                State.DepthStencilState = Layer.bOpaqueInMainPass ? TStaticDepthStencilState<false, CF_DepthNearOrEqual>::GetRHI()
                    : Layer.bIgnoreDepth ? TStaticDepthStencilState<false, CF_Always>::GetRHI()
                    : Blend == EBlend::Alpha ? TStaticDepthStencilState<false, CF_DepthNear>::GetRHI()
                    : TStaticDepthStencilState<true, CF_DepthNear>::GetRHI();
                // XEffect transparent alpha: W' = A*A + (1-A)*W, including self-overdraw.
                State.BlendState = Blend == EBlend::ReplaceDepth ? TStaticBlendState<CW_RG>::GetRHI()
                    : TStaticBlendState<CW_RG, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI();
            }
            SetGraphicsPipelineState(Cmd, State, bMask ? 128 : 0);
            Cmd.SetViewport(Rect.Min.X, Rect.Min.Y, 0, Rect.Max.X, Rect.Max.Y, 1);

            FRHIBatchedShaderParameters& VertexParams = Cmd.GetScratchShaderParameters();
            SetShaderParameters(VertexParams, VS, Params->VS);
            VS->SetViewParameters(VertexParams, View, View.ViewUniformBuffer);
            VS->SetParameters(VertexParams, Layer.Proxy, *Material, View);
            Cmd.SetBatchedShaderParameters(VS.GetVertexShader(), VertexParams);

            FRHIBatchedShaderParameters& PixelParams = Cmd.GetScratchShaderParameters();
            PS->SetViewParameters(PixelParams, View, View.ViewUniformBuffer);
            PS->SetParameters(PixelParams, Layer.Proxy, *Material, View);
            Cmd.SetBatchedShaderParameters(PS.GetPixelShader(), PixelParams);
            Cmd.DrawPrimitive(0, Layer.NumTriangles, 1);
        });
    return true;
}

FScreenPassTexture Render(FRDGBuilder& Graph, const FSceneView& View,
    const FPostProcessMaterialInputs& Inputs, const FFrame& Frame, bool bSendToExb)
{
    const auto Scene = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
    FRDGTextureRef Depth = Inputs.SceneTextures.SceneTextures
        ? Inputs.SceneTextures.SceneTextures->GetContents()->SceneDepthTexture : nullptr;
    if (!Scene.IsValid() || !Depth || Depth->Desc.NumSamples != 1)
    {
        return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
    }

    RDG_EVENT_SCOPE(Graph, "TrainingBloom");
    const FIntPoint Extent = Depth->Desc.Extent;
    constexpr ETextureCreateFlags Flags = TexCreate_RenderTargetable | TexCreate_ShaderResource;
    FTextures Out;
    Out.Rect = Scene.ViewRect;
    Out.Weight = Graph.CreateTexture(FRDGTextureDesc::Create2D(Extent, bSendToExb ? PF_G16R16F : PF_R16F, FClearValueBinding::Black, Flags),
        TEXT("TrainingBloom.Weight"));
    AddClearRenderTargetPass(Graph, Out.Weight, FLinearColor::Black);

    TArray<FLayer, TInlineAllocator<16>> Sorted;
    for (const FLayer& Layer : Frame.Layers)
    {
        if (!View.HiddenPrimitives.Contains(Layer.Component) &&
            (!View.ShowOnlyPrimitives || View.ShowOnlyPrimitives->Contains(Layer.Component)))
        {
            Sorted.Add(Layer);
        }
    }
    if (Sorted.IsEmpty())
    {
        Graph.Blackboard.GetOrCreate<FViewBuffers>().ByView.Add(&View, Out);
        return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
    }
    const FVector Eye = View.ViewMatrices.GetViewOrigin();
    Sorted.StableSort([Eye](const FLayer& A, const FLayer& B)
    {
        const bool bOpaque = A.Style.Queue <= 2500;
        if (bOpaque != (B.Style.Queue <= 2500)) return bOpaque;
        if (A.Style.Order != B.Style.Order) return A.Style.Order < B.Style.Order;
        if (A.Style.Queue != B.Style.Queue) return A.Style.Queue < B.Style.Queue;
        const double DA = FVector::DistSquared(A.Center, Eye);
        const double DB = FVector::DistSquared(B.Center, Eye);
        return bOpaque ? DA < DB : DA > DB;
    });
    if (Sorted.ContainsByPredicate([](const FLayer& L) { return L.Style.Blend != EBlend::Alpha; }))
    {
        auto* Copy = Graph.AllocParameters<FCopyDepthPS::FParameters>();
        Copy->SceneZ = Depth;
        Depth = Graph.CreateTexture(FRDGTextureDesc::Create2D(Extent, PF_DepthStencil, FClearValueBinding::DepthFar,
            TexCreate_DepthStencilTargetable | TexCreate_ShaderResource), TEXT("TrainingBloom.Depth"));
        Copy->RenderTargets.DepthStencil = FDepthStencilBinding(Depth, ERenderTargetLoadAction::EClear,
            ERenderTargetLoadAction::EClear, FExclusiveDepthStencil::DepthWrite_StencilWrite);
        TShaderMapRef<FCopyDepthPS> PS(GetGlobalShaderMap(View.GetFeatureLevel()));
        FPixelShaderUtils::AddFullscreenPass(Graph, GetGlobalShaderMap(View.GetFeatureLevel()),
            RDG_EVENT_NAME("Training bloom private depth"), PS, Copy, Out.Rect, nullptr, nullptr,
            TStaticDepthStencilState<true, CF_Always>::GetRHI());
    }
    auto* Vertices = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("TrainingBloom.Vertices"), Frame.Attributes));
    auto* Indices = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("TrainingBloom.Indices"), Frame.Indices));
    for (const FLayer& Layer : Sorted)
    {
        // A cold uncooked shader map can be incomplete. Never display a partial mask.
        if (!RasterLayer(Graph, View, Out, Inputs.SceneTextures, Depth, Vertices, Indices, Layer) ||
            (Layer.Style.Blend == EBlend::SceneMask && !RasterLayer(Graph, View, Out, Inputs.SceneTextures, Depth, Vertices, Indices, Layer, true)))
        {
            return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
        }
    }

#if WITH_DEV_AUTOMATION_TESTS
    static const bool bTraceWeights = FParse::Param(FCommandLine::Get(), TEXT("TraceNanamiBloom"));
    if (bTraceWeights)
    {
        UE_LOG(LogTemp, Display, TEXT("PLAYBACK_WEIGHTS %llu %d"), uint64(GFrameCounterRenderThread), Sorted.Num());
    }
#endif
    if (bSendToExb) SubmitExbEffectWeights(Graph, View, Out.Weight, Out.Rect);
    else Graph.Blackboard.GetOrCreate<FViewBuffers>().ByView.Add(&View, Out);
    return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
}

FScreenPassTexture Filter(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
    const auto Scene = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
    FTextures* Data = Graph.Blackboard.GetOrCreate<FViewBuffers>().ByView.Find(&View);
    if (!Scene.IsValid() || !Data || Scene.ViewRect.Width() < 2 || Scene.ViewRect.Height() < 2)
    {
        return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
    }

    FTextures& Out = *Data;
    auto* Packed = Graph.CreateTexture(FRDGTextureDesc::Create2D(Scene.ViewRect.Size(), PF_FloatRGBA,
        FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("TrainingBloom.Packed"));
    auto* Params = Graph.AllocParameters<FPackPS::FParameters>();
    Params->View = View.ViewUniformBuffer;
    Params->SceneInput = Scene.TextureSRV;
    Params->Weight = Out.Weight;
    const FVector2f Scale = FVector2f(Out.Rect.Size()) / FVector2f(Scene.ViewRect.Size());
    Params->SceneToWeight = FVector4f(Scale.X, Scale.Y, Out.Rect.Min.X, Out.Rect.Min.Y);
    Params->SceneOrigin = Scene.ViewRect.Min;
    Params->RenderTargets[0] = FRenderTargetBinding(Packed, ERenderTargetLoadAction::ENoAction);
    TShaderMapRef<FPackPS> PS(GetGlobalShaderMap(View.GetFeatureLevel()));
    FPixelShaderUtils::AddFullscreenPass(Graph, GetGlobalShaderMap(View.GetFeatureLevel()),
        RDG_EVENT_NAME("Training bloom HDR input"), PS, Params, FIntRect(FIntPoint::ZeroValue, Scene.ViewRect.Size()));
    Out.Composite = BuildChain(Graph, View, Packed);
    return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
}

FScreenPassTexture Display(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
    const FViewBuffers* Buffers = Graph.Blackboard.Get<FViewBuffers>();
    const FTextures* Data = Buffers ? Buffers->ByView.Find(&View) : nullptr;
    if (!Data || !Data->Composite)
    {
        return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
    }
    auto Target = Inputs.OverrideOutput;
    if (!Target.IsValid())
    {
        const auto Input = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
        Target = FScreenPassRenderTarget::CreateFromInput(Graph,
            FScreenPassTexture(Input.TextureSRV->Desc.Texture, Input.ViewRect), ERenderTargetLoadAction::ENoAction,
            TEXT("TrainingBloom.Display"));
    }

    auto* Params = Graph.AllocParameters<FDisplayPS::FParameters>();
    Params->Composite = Data->Composite;
    const FVector2f Scale = FVector2f(Data->Composite->Desc.Extent) / FVector2f(Target.ViewRect.Size());
    const FVector2f Offset = -FVector2f(Target.ViewRect.Min) * Scale;
    Params->DestToSource = FVector4f(Scale.X, Scale.Y, Offset.X, Offset.Y);
    Params->RenderTargets[0] = Target.GetRenderTargetBinding();
    TShaderMapRef<FDisplayPS> PS(GetGlobalShaderMap(View.GetFeatureLevel()));
    FPixelShaderUtils::AddFullscreenPass(Graph, GetGlobalShaderMap(View.GetFeatureLevel()),
        RDG_EVENT_NAME("Training bloom display"), PS, Params, Target.ViewRect);
#if WITH_DEV_AUTOMATION_TESTS
    static const bool bTraceComposite = FParse::Param(FCommandLine::Get(), TEXT("TraceNanamiBloom"));
    if (bTraceComposite)
    {
        UE_LOG(LogTemp, Display, TEXT("PLAYBACK_COMPOSITE %llu"), uint64(GFrameCounterRenderThread));
    }
#endif
    return Target;
}
}
