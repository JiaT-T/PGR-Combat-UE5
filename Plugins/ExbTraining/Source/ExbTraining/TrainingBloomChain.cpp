#include "TrainingBloomPass.h"

#include "GlobalShader.h"
#include "PixelShaderUtils.h"
#include "RenderGraphBuilder.h"
#include "RHIStaticStates.h"

namespace Exb
{
class FResamplePS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FResamplePS);
    SHADER_USE_PARAMETER_STRUCT(FResamplePS, FGlobalShader);
    class FPass : SHADER_PERMUTATION_INT("XB_PASS", 6);
    using FPermutationDomain = TShaderPermutationDomain<FPass>;
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputImage)
        SHADER_PARAMETER_SAMPLER(SamplerState, LinearClamp)
        SHADER_PARAMETER(FVector2f, InverseOutputSize)
        SHADER_PARAMETER(FVector2f, Axis)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FResamplePS, "/ExbTraining/XBloom.usf", "ResamplePS", SF_Pixel);

class FCombinePS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FCombinePS);
    SHADER_USE_PARAMETER_STRUCT(FCombinePS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Level0)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Level1)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Level2)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Level3)
        SHADER_PARAMETER_SAMPLER(SamplerState, LinearClamp)
        SHADER_PARAMETER(FVector2f, InverseOutputSize)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCombinePS, "/ExbTraining/XBloom.usf", "CombinePS", SF_Pixel);

class FCompositePS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FCompositePS);
    SHADER_USE_PARAMETER_STRUCT(FCompositePS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputImage)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Halo)
        SHADER_PARAMETER_TEXTURE(Texture2D, Table)
        SHADER_PARAMETER(int32, Mode)
        SHADER_PARAMETER_SAMPLER(SamplerState, LinearClamp)
        SHADER_PARAMETER(FVector2f, InverseOutputSize)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FCompositePS, "/ExbTraining/XBloom.usf", "CompositePS", SF_Pixel);

// RenderConst QualityType 5: PostProcessConfig.HighBloomData. Both pass-0 draws
// use the same half-resolution RGBA surface size before extracting the highlights.
FRDGTextureRef BuildChain(FRDGBuilder& Graph, const FSceneView& View, FRDGTextureRef Scene, FRHITexture* Table, int32 Mode)
{
    RDG_EVENT_SCOPE(Graph, "XBloom");
    auto* ShaderMap = GetGlobalShaderMap(View.GetFeatureLevel());
    auto* Sampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
    const auto Target = [&Graph](FIntPoint Size, EPixelFormat Format, const TCHAR* Name)
    {
        return Graph.CreateTexture(FRDGTextureDesc::Create2D(Size, Format, FClearValueBinding::None,
            TexCreate_RenderTargetable | TexCreate_ShaderResource), Name);
    };
    const auto Resample = [&](FRDGTextureRef Input, FIntPoint Size, EPixelFormat Format, int32 Pass,
        FVector2f Axis = FVector2f::ZeroVector)
    {
        auto* Output = Target(Size, Format, TEXT("XBloom.Resampled"));
        auto* Params = Graph.AllocParameters<FResamplePS::FParameters>();
        Params->InputImage = Input;
        Params->LinearClamp = Sampler;
        Params->InverseOutputSize = FVector2f(1.f / Size.X, 1.f / Size.Y);
        Params->Axis = Axis;
        Params->RenderTargets[0] = FRenderTargetBinding(Output, ERenderTargetLoadAction::ENoAction);
        FResamplePS::FPermutationDomain Permutation;
        Permutation.Set<FResamplePS::FPass>(Pass);
        TShaderMapRef<FResamplePS> PS(ShaderMap, Permutation);
        FPixelShaderUtils::AddFullscreenPass(Graph, ShaderMap, RDG_EVENT_NAME("XBloom pass %d", Pass),
            PS, Params, FIntRect(FIntPoint::ZeroValue, Size));
        return Output;
    };

    const FIntPoint Full = Scene->Desc.Extent;
    const FIntPoint Half = Full / 2;
    auto* Input = Resample(Scene, Half, PF_FloatRGBA, 0);
    Input = Resample(Input, Half, PF_FloatRGBA, 0);
    const EPixelFormat Format = GPixelFormats[PF_FloatR11G11B10].Supported
        ? PF_FloatR11G11B10 : PF_FloatRGBA;

    // Each level consumes the preceding *blurred* image. Unity UV Y increases upwards.
    constexpr int32 Sizes[] = {256, 128, 64, 32};
    constexpr int32 Kernels[] = {3, 4, 5, 5};
    FRDGTextureRef Levels[4];
    for (int32 I = 0; I < 4; ++I)
    {
        const FIntPoint Size(Sizes[I], Sizes[I]);
        auto* Source = Resample(Input, Size, Format, I == 0 ? 1 : 2);
        if (Mode == 3 && I == 0) return Source;
        auto* Horizontal = Resample(Source, Size, Format, Kernels[I], FVector2f(1, 0));
        Input = Resample(Horizontal, Size, Format, Kernels[I], FVector2f(0, -1));
        Levels[I] = Input;
    }

    const FIntPoint Size = Levels[0]->Desc.Extent;
    auto* Halo = Target(Size, Format, TEXT("XBloom.Halo"));
    auto* Combine = Graph.AllocParameters<FCombinePS::FParameters>();
    Combine->Level0 = Levels[0];
    Combine->Level1 = Levels[1];
    Combine->Level2 = Levels[2];
    Combine->Level3 = Levels[3];
    Combine->LinearClamp = Sampler;
    Combine->InverseOutputSize = FVector2f(1.f / Size.X, 1.f / Size.Y);
    Combine->RenderTargets[0] = FRenderTargetBinding(Halo, ERenderTargetLoadAction::ENoAction);
    TShaderMapRef<FCombinePS> CombineShader(ShaderMap);
    FPixelShaderUtils::AddFullscreenPass(Graph, ShaderMap, RDG_EVENT_NAME("XBloom pass 6"),
        CombineShader, Combine, FIntRect(FIntPoint::ZeroValue, Size));

    if (Mode == 4) return Halo;
    auto* Result = Target(Full, PF_FloatRGBA, TEXT("XBloom.Composite"));
    auto* Resolve = Graph.AllocParameters<FCompositePS::FParameters>();
    Resolve->InputImage = Scene;
    Resolve->Table = Table;
    Resolve->Mode = Mode;
    Resolve->Halo = Halo;
    Resolve->LinearClamp = Sampler;
    Resolve->InverseOutputSize = FVector2f(1.f / Full.X, 1.f / Full.Y);
    Resolve->RenderTargets[0] = FRenderTargetBinding(Result, ERenderTargetLoadAction::ENoAction);
    TShaderMapRef<FCompositePS> CompositeShader(ShaderMap);
    FPixelShaderUtils::AddFullscreenPass(Graph, ShaderMap, RDG_EVENT_NAME("Camera 3 bloom composite"),
        CompositeShader, Resolve, FIntRect(FIntPoint::ZeroValue, Full));
    return Result;
}
}
