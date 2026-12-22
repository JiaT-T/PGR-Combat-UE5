#include "TrainingBloomPass.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraTypes.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "TrainingBloomPass.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraTypes.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GlobalShader.h"
#include "Modules/ModuleManager.h"
#include "PixelShaderUtils.h"
#include "ExbEffectWeights.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphBuilder.h"
#include "RHIStaticStates.h"
#include "SceneTexturesConfig.h"
#include "SceneViewExtension.h"
#include "ShaderCore.h"
#include "TextureResource.h"
#include "UnrealClient.h"

// Keep the pre-DOF input alive for this view only, within this render graph.
struct FExbTranslucency
{
    TMap<const FSceneView*, FScreenPassTextureSlice> ByView;
    TMap<const FSceneView*, FScreenPassTexture> Effects;
};
RDG_REGISTER_BLACKBOARD_STRUCT(FExbTranslucency);

void SubmitExbEffectWeights(FRDGBuilder& Graph, const FSceneView& View, FRDGTextureRef Texture, const FIntRect& Rect)
{
    Graph.Blackboard.GetOrCreate<FExbTranslucency>().Effects.Add(&View, FScreenPassTexture(Texture, Rect));
}

namespace Exb
{
static TAutoConsoleVariable<int32> DynamicWeights(TEXT("pgr.ExbDynamic"), 3,
    TEXT("Bloom inputs: 0 static only, 1 add pawn, 2 add translucent FX, 3 both"));

static FScreenPassTexture RecordLayers(FRDGBuilder& Graph, const FSceneView& View,
    const FPostProcessMaterialInputs& Inputs)
{
    const auto Layer = Inputs.GetInput(EPostProcessMaterialInput::SeparateTranslucency);
    if (Layer.IsValid() && Layer.ViewRect.Width() > 1 && Layer.ViewRect.Height() > 1)
    {
        Graph.Blackboard.GetOrCreate<FExbTranslucency>().ByView.Add(&View, Layer);
    }
    return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
}

static TAutoConsoleVariable<int32> PassMode(TEXT("pgr.ExbView"), 1,
    TEXT("0 stock + original lookup, 1 composite, 2 scene weight, 3 threshold, 4 halo, ")
    TEXT("5 zero weight, 6 no lookup, 7 linear scene to SDR, 8 dynamic sources (pawn/FX/sky), 9 coverage, 10 material weight and coverage"));

class FExbPackPS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FExbPackPS);
    SHADER_USE_PARAMETER_STRUCT(FExbPackPS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
        SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, SceneInput)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneZ)
        SHADER_PARAMETER_TEXTURE(Texture2D, Grid)
        SHADER_PARAMETER_TEXTURE(Texture2D, Mask)
        SHADER_PARAMETER_TEXTURE(Texture2D, VeilW)
        SHADER_PARAMETER_TEXTURE(Texture2D, CoreW)
        SHADER_PARAMETER_SAMPLER(SamplerState, GridSampler)
        SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, Translucency)
        SHADER_PARAMETER(FVector4f, LayerRect)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, EffectWeights)
        SHADER_PARAMETER(FVector4f, EffectRect)
        SHADER_PARAMETER(FVector3f, BodyMin)
        SHADER_PARAMETER(FVector3f, BodyMax)
        SHADER_PARAMETER(int32, DynamicMask)
        SHADER_PARAMETER(FVector3f, Eye)
        SHADER_PARAMETER(FVector2f, InvSize)
        SHADER_PARAMETER(FIntPoint, Origin)
        SHADER_PARAMETER(int32, Mode)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FExbPackPS, "/ExbTraining/Scene.usf", "PackPS", SF_Pixel);

class FExbDisplayPS final : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FExbDisplayPS);
    SHADER_USE_PARAMETER_STRUCT(FExbDisplayPS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D, Result)
        SHADER_PARAMETER(FVector4f, DestToSource)
        SHADER_PARAMETER(int32, Mode)
        RENDER_TARGET_BINDING_SLOTS()
    END_SHADER_PARAMETER_STRUCT()
};
IMPLEMENT_GLOBAL_SHADER(FExbDisplayPS, "/ExbTraining/Scene.usf", "DisplayPS", SF_Pixel);

struct FState
{
    FTextureRHIRef Grid, Mask, Table, CoreW, VeilW;
    FVector3f BodyMin = FVector3f::ZeroVector;
    FVector3f BodyMax = FVector3f::ZeroVector;
    int32 MaskBits = 0;
    int32 Mode = 0;
};

static FScreenPassTexture Draw(FRDGBuilder& Graph, const FSceneView& View,
    const FPostProcessMaterialInputs& Inputs, const FState& State)
{
    auto Scene = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
    FRDGTextureRef Depth = Inputs.SceneTextures.SceneTextures
        ? Inputs.SceneTextures.SceneTextures->GetContents()->SceneDepthTexture : nullptr;
    if (!Scene.IsValid() || !Depth || Depth->Desc.NumSamples != 1 ||
        Scene.ViewRect.Width() < 2 || Scene.ViewRect.Height() < 2)
    {
        return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
    }
    auto* Shaders = GetGlobalShaderMap(View.GetFeatureLevel());
    const auto Size = Scene.ViewRect.Size();
    auto* Packed = Graph.CreateTexture(FRDGTextureDesc::Create2D(Size, PF_FloatRGBA, FClearValueBinding::None,
        TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("Exb.Input"));
    auto* P = Graph.AllocParameters<FExbPackPS::FParameters>();
    P->View = View.ViewUniformBuffer;
    P->SceneInput = Scene.TextureSRV;
    P->SceneZ = Depth;
    P->BodyMin = State.BodyMin;
    P->BodyMax = State.BodyMax;
    P->DynamicMask = State.MaskBits;
    const auto* Layers = Graph.Blackboard.Get<FExbTranslucency>();
    const auto* Layer = Layers ? Layers->ByView.Find(&View) : nullptr;
    P->Translucency = Layer ? Layer->TextureSRV : Scene.TextureSRV;
    P->LayerRect = Layer ? FVector4f(Layer->ViewRect.Width(), Layer->ViewRect.Height(),
        Layer->ViewRect.Min.X, Layer->ViewRect.Min.Y) : FVector4f(0,0,0,0);
    const auto* Effects = Layers && (State.MaskBits & 2) ? Layers->Effects.Find(&View) : nullptr;
    P->EffectWeights = Effects ? Effects->Texture : Scene.TextureSRV->Desc.Texture;
    P->EffectRect = Effects ? FVector4f(Effects->ViewRect.Width(), Effects->ViewRect.Height(),
        Effects->ViewRect.Min.X, Effects->ViewRect.Min.Y) : FVector4f(0,0,0,0);
#if WITH_DEV_AUTOMATION_TESTS
    static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("TraceNanamiBloom"));
    if (bTrace && Effects)
        UE_LOG(LogTemp, Display, TEXT("EXB_MATERIAL_WEIGHTS %llu %dx%d"), uint64(GFrameCounterRenderThread),
            Effects->ViewRect.Width(), Effects->ViewRect.Height());
#endif
    P->Eye = FVector3f(View.ViewMatrices.GetViewOrigin());
    P->Grid = State.Grid;
    P->Mask = State.Mask;
    P->VeilW = State.VeilW;
    P->CoreW = State.CoreW;
    P->GridSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap, AM_Wrap>::GetRHI();
    P->InvSize = FVector2f(1.f/Size.X, 1.f/Size.Y);
    P->Origin = Scene.ViewRect.Min;
    P->Mode = State.Mode;
    P->RenderTargets[0] = FRenderTargetBinding(Packed, ERenderTargetLoadAction::ENoAction);
    TShaderMapRef<FExbPackPS> Pack(Shaders);
    FPixelShaderUtils::AddFullscreenPass(Graph, Shaders, RDG_EVENT_NAME("Exb HDR and scene weights"),
        Pack, P, FIntRect(FIntPoint::ZeroValue,Size));
    auto* Result = (State.Mode == 2 || State.Mode >= 8) ? Packed : BuildChain(Graph,View,Packed,State.Table,State.Mode);
    auto Output = Inputs.OverrideOutput;
    if (!Output.IsValid())
    {
        Output = FScreenPassRenderTarget::CreateFromInput(Graph,
            FScreenPassTexture(Scene.TextureSRV->Desc.Texture, Scene.ViewRect),
            ERenderTargetLoadAction::ENoAction, TEXT("Exb.SDR"));
    }
    auto* D = Graph.AllocParameters<FExbDisplayPS::FParameters>();
    D->Result = Result;
    const FVector2f Scale = FVector2f(Result->Desc.Extent) / FVector2f(Output.ViewRect.Size());
    const FVector2f Offset = -FVector2f(Output.ViewRect.Min) * Scale;
    D->DestToSource = FVector4f(Scale.X,Scale.Y,Offset.X,Offset.Y);
    D->Mode = State.Mode;
    D->RenderTargets[0] = Output.GetRenderTargetBinding();
    TShaderMapRef<FExbDisplayPS> Display(Shaders);
    FPixelShaderUtils::AddFullscreenPass(Graph, Shaders, RDG_EVENT_NAME("Exb SDR display"),
        Display, D, Output.ViewRect);
    return Output;
}

static TAutoConsoleVariable<int32> HeavyFraming(TEXT("pgr.ExbHeavyFraming"), 1,
    TEXT("Attack42 Exb framing: 0 combat camera, 1 wheel shot, 2 log the shot."));

static bool FrameHeavy(APlayerController& Player, FMinimalViewInfo& POV)
{
    const int32 Mode = HeavyFraming.GetValueOnGameThread();
    if (!Mode) return false;
    const auto* Character = Cast<ACharacter>(Player.GetPawn());
    auto* Mesh = Character ? Character->GetMesh() : nullptr;
    const auto* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    const auto* Active = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
    static const FName Montage(TEXT("AM_EquippedAttack42"));
    static const FName Weapon(TEXT("WeaponCase3"));
    static const FName Pelvis(TEXT("Bip001Pelvis"));
    if (!Active || Active->GetFName() != Montage) return false;
    const float Time = Anim->Montage_GetPosition(Active);
    if (Time < .10f || Time >= 1.92f || !Mesh->DoesSocketExist(Weapon) || !Mesh->DoesSocketExist(Pelvis)) return false;

    // Track the live DG01 emitter on the axe, with the same local offset as the saw mesh.
    const FTransform Socket = Mesh->GetSocketTransform(Weapon);
    // The imported skeleton carries a scale of 100. VFX positions are already in centimetres.
    // Match GetOrigin, which replaces the bone scale with the cue scale (1.0).
    const FVector Center = Socket.TransformPositionNoScale(FVector(-107.1, 0., 0.));
    const FVector Body = Mesh->GetSocketLocation(Pelvis);
    const auto Ramp = [Time](float A, float B) { return FMath::SmoothStep(A, B, Time); };
    // The wheel starts at 0.20 s. Hand back to the combat track at the 1.30 s ground cue.
    const double Air = Ramp(.10f, .34f) * (1.0 - Ramp(.99f, 1.30f));
    const double Detail = Ramp(.27f, .52f) * (1.0 - Ramp(.88f, 1.12f));
    const double Turn = Ramp(.35f, .83f);
    const double Orbit = Ramp(.14f, .47f) * (1.0 - Ramp(.815f, 1.28f));
    const FRotator Angle(-54.0 + 4.0 * Turn, Player.GetControlRotation().Yaw + 46.0 + 45.0 * Turn,
                         19.0 - 23.0 * Turn);
    const FQuat Start = POV.Rotation.Quaternion();
    const FQuat Rot = FQuat::Slerp(Start, Angle.Quaternion(), Orbit);
    const FVector Focus = FMath::Lerp(Body, Center, .44 + (.12 - .03 * Turn) * Detail);
    const double Distance = FMath::Lerp(430., 267. - 18. * Turn, Detail);
    // Blend in camera space to keep the wheel in frame through the orbit and release.
    const FVector Before = Start.UnrotateVector(POV.Location - Focus);
    const FVector Arm = FMath::Lerp(Before, FVector(-Distance, 0., 0.), Air);
    POV.Location = Focus + Rot.RotateVector(Arm);
    POV.Rotation = Rot.Rotator();
    const double Land = Ramp(1.12f, 1.34f) * (1.0 - Ramp(1.48f, 1.92f));
    POV.Location += Land * (FVector::UpVector * 30. - 101. * Rot.GetForwardVector());
    const bool bHidePanel = Time >= .20f && Time < 1.30f;
    if (Mode > 1)
        UE_LOG(LogTemp, Display, TEXT("EXB_HEAVY42 t=%.4f body=%s hub=%s normal=%s eye=%s view=%s fov=%.3f panel=%d"),
            Time, *Body.ToString(), *Center.ToString(), *Socket.GetUnitAxis(EAxis::Z).ToString(),
            *POV.Location.ToString(), *POV.Rotation.ToString(), POV.FOV, bHidePanel);
    return bHidePanel;
}

class FCamera final : public FWorldSceneViewExtension
{
    TStrongObjectPtr<UTexture2D> Grid, Mask, Table, CoreW, VeilW;
    int32 Current = 0;
    int32 Last = -1;
    FState RenderState;
public:
    FCamera(const FAutoRegister& Register, UWorld* World) : FWorldSceneViewExtension(Register, World)
    {
        Grid.Reset(LoadObject<UTexture2D>(nullptr,TEXT("/Game/LocalTraining/Scene00001ExbArt/Textures/T_ExbGrid.T_ExbGrid")));
        Mask.Reset(LoadObject<UTexture2D>(nullptr,TEXT("/Game/LocalTraining/Scene00001ExbArt/Textures/T_ExbMask114X.T_ExbMask114X")));
        VeilW.Reset(LoadObject<UTexture2D>(nullptr,TEXT("/Game/LocalTraining/Scene00001ExbArt/Textures/T_ExbVeilW.T_ExbVeilW")));
        CoreW.Reset(LoadObject<UTexture2D>(nullptr,TEXT("/Game/LocalTraining/Scene00001ExbArt/Textures/T_ExbCoreW.T_ExbCoreW")));
        Table.Reset(LoadObject<UTexture2D>(nullptr,TEXT("/Game/OvernightPicture/TrainingCamera3/T_Camera3_Original_1024.T_Camera3_Original_1024")));
    }

    // Hide the Exb ceiling in this view only. Collision and scene captures stay intact.
    bool bAboveDeck = false;
    TWeakObjectPtr<UStaticMeshComponent> Ceiling;
    void SetupView(FSceneViewFamily&, FSceneView& View) override
    {
        if (!bAboveDeck || !View.bIsGameView || View.bIsSceneCapture || View.bIsReflectionCapture) return;
        if (!Ceiling.IsValid())
        {
            static const FName SkyPanel(TEXT("SM_Exb_Ceiling"));
            for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
            {
                auto* Part = It->GetStaticMeshComponent();
                if (Part && Part->GetStaticMesh() && Part->GetStaticMesh()->GetFName() == SkyPanel)
                {
                    Ceiling = Part;
                    break;
                }
            }
        }
        if (auto* Part = Ceiling.Get())
        {
            View.HiddenPrimitives.Add(Part->GetPrimitiveSceneId());
            if (HeavyFraming.GetValueOnGameThread() > 1)
                UE_LOG(LogTemp, Display, TEXT("EXB_HEAVY42_HIDE %s"), *Part->GetStaticMesh()->GetName());
        }
    }

    void SetupViewPoint(APlayerController* Player, FMinimalViewInfo& POV) override
    {
        Current = 0;
        bAboveDeck = false;
        auto* ActiveWorld = GetWorld();
        auto* Client = ActiveWorld ? ActiveWorld->GetGameViewport() : nullptr;
        auto* Viewport = Client ? Client->Viewport : nullptr;
        const int32 Mode = PassMode.GetValueOnGameThread();
        if (!Viewport || Viewport->GetDisplayOutputFormat() != EDisplayOutputFormat::SDR_sRGB ||
            !Player || Player->GetWorld() != ActiveWorld || Mode < 1 || Mode > 10 ||
            !CoreW.IsValid() || !CoreW->GetResource() || !CoreW->TextureReference.TextureReferenceRHI ||
            !VeilW.IsValid() || !VeilW->GetResource() || !VeilW->TextureReference.TextureReferenceRHI ||
            !Grid.IsValid() || !Mask.IsValid() || !Table.IsValid() ||
            !Grid->GetResource() || !Mask->GetResource() || !Table->GetResource() ||
            !Grid->TextureReference.TextureReferenceRHI || !Mask->TextureReference.TextureReferenceRHI ||
            !Table->TextureReference.TextureReferenceRHI || Table->SRGB ||
            Table->GetSizeX()!=1024 || Table->GetSizeY()!=32)
        {
            return;
        }
        // Only the normal training camera installs this exact object. Attack51/52,
        // cinematics and disabled battle post leave no such blendable. Edit the local
        // view copy, never the camera, the combat subsystem or a post process volume.
        auto& S = POV.PostProcessSettings;
        auto& List = S.WeightedBlendables.Array;
        const int32 Index = List.IndexOfByPredicate([](const FWeightedBlendable& B)
        {
            return B.Weight == 1.f && B.Object && B.Object->GetPathName() ==
                TEXT("/Game/OvernightPicture/TrainingCamera3/M_OriginalLut_encoded.M_OriginalLut_encoded");
        });
        if (Index == INDEX_NONE || !S.bOverride_ColorGradingIntensity || S.ColorGradingIntensity != 0.f ||
            !S.bOverride_BloomIntensity || POV.PostProcessBlendWeight != 1.f)
        {
            return;
        }
        bAboveDeck = FrameHeavy(*Player, POV);
        List.RemoveAt(Index);
        S.BloomIntensity = 0.f;
        Current = Mode;
    }

    void BeginRenderViewFamily(FSceneViewFamily& Family) override
    {
        if (!Family.Views.ContainsByPredicate([](const FSceneView* V)
            { return V->bIsGameView && !V->bIsSceneCapture && !V->bIsReflectionCapture; })) return;
        FState State;
        State.Mode = Current;
        if (Current)
        {
            State.MaskBits = DynamicWeights.GetValueOnGameThread() & 3;
            // Restrict the opaque approximation to the visible skeletal components.
            // Do not use the actor bounds: they can include map-sized procedural VFX.
            const auto* PC = GetWorld()->GetFirstPlayerController();
            const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
            if (Pawn && !Pawn->IsHidden() && (State.MaskBits & 1))
            {
                FBox Bounds(ForceInit);
                TInlineComponentArray<USkeletalMeshComponent*> Meshes(Pawn);
                for (const auto* Mesh : Meshes)
                {
                    if (Mesh->IsVisible() && !Mesh->bHiddenInGame && Mesh->bRenderInMainPass &&
                        Mesh->IsRegistered() && Mesh->GetSkeletalMeshAsset())
                        Bounds += Mesh->Bounds.GetBox();
                }
                // Imported skinned bounds can include motion tracks from the full clip.
                // Cap the region around the current root so background blocks cannot glow.
                if (Bounds.IsValid)
                {
                    const FVector Extent(300.,300.,360.);
                    Bounds = Bounds.Overlap(FBox::BuildAABB(Pawn->GetActorLocation(), Extent));
                }
                if (Bounds.IsValid)
                {
                    State.BodyMin = FVector3f(Bounds.Min);
                    State.BodyMax = FVector3f(Bounds.Max);
                }
            }
            State.Grid = Grid->TextureReference.TextureReferenceRHI;
            State.Mask = Mask->TextureReference.TextureReferenceRHI;
            State.VeilW = VeilW->TextureReference.TextureReferenceRHI;
            State.CoreW = CoreW->TextureReference.TextureReferenceRHI;
            State.Table = Table->TextureReference.TextureReferenceRHI;
        }
        if (Current != Last)
        {
            UE_LOG(LogTemp,Display,TEXT("EXB_PP view=%d combinedLut=%d"),Current,Current==1 || Current==5);
            Last = Current;
        }
        auto Self = StaticCastSharedRef<FCamera>(AsShared());
        ENQUEUE_RENDER_COMMAND(ExbViewState)([Self,State](FRHICommandListImmediate&) { Self->RenderState = State; });
    }

    void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View,
        FPostProcessingPassDelegateArray& Callbacks, bool Enabled) override
    {
        if (!RenderState.Mode ||
            !View.bIsGameView || View.bIsSceneCapture || View.bIsReflectionCapture ||
            View.GetFeatureLevel() < ERHIFeatureLevel::SM5) return;
        if (Pass == EPostProcessingPass::BeforeDOF && ((RenderState.MaskBits & 2) || RenderState.Mode == 9))
        {
            Callbacks.Add(FPostProcessingPassDelegate::CreateStatic(&RecordLayers));
        }
        if (Pass != EPostProcessingPass::ReplacingTonemapper || !Enabled) return;
        Callbacks.Add(FPostProcessingPassDelegate::CreateLambda(
            [State=RenderState](FRDGBuilder& Graph,const FSceneView& V,const FPostProcessMaterialInputs& Inputs)
            {
                return Draw(Graph,V,Inputs,State);
            }));
    }
};
}

class FExbTrainingModule final : public IModuleInterface
{
    TSharedPtr<Exb::FCamera, ESPMode::ThreadSafe> Camera;
    FDelegateHandle Handle;
    void Loaded(UWorld* W)
    {
        Camera.Reset();
        if (W && W->IsGameWorld() && W->GetPackage()->GetName()==TEXT("/Game/LocalTraining/Scene00001ExbArt/L_NanamiTraining")
            && W->GetFeatureLevel()>=ERHIFeatureLevel::SM5)
        {
            // Preview only. The source scene has no demonstrated trigger or blocking rule.
            if (FParse::Param(FCommandLine::Get(),TEXT("ExbWallPreview")))
            {
                int32 Count = 0;
                for (TActorIterator<AStaticMeshActor> It(W); It; ++It)
                {
                    auto* Mesh = It->GetStaticMeshComponent();
                    auto* Mat = Mesh ? Mesh->GetMaterial(0) : nullptr;
                    if (Mat && Mat->GetName()==TEXT("M_ExbAirwall_SourceFrames"))
                    {
                        It->SetActorHiddenInGame(false);
                        ++Count;
                    }
                }
                UE_LOG(LogTemp,Display,TEXT("EXB_PREVIEW wall frames=%d"),Count);
            }
            Camera = FSceneViewExtensions::NewExtension<Exb::FCamera>(W);
        }
    }
public:
    void StartupModule() override
    {
        AddShaderSourceDirectoryMapping(TEXT("/ExbTraining"),FPaths::ProjectPluginsDir()/TEXT("ExbTraining/Shaders"));
        if (FParse::Param(FCommandLine::Get(),TEXT("ExbCamera3")) &&
            !FParse::Param(FCommandLine::Get(),TEXT("PGRDisableTrainingBattlePost")))
            Handle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddRaw(this,&FExbTrainingModule::Loaded);
    }
    void ShutdownModule() override
    {
        FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(Handle);
        Camera.Reset();
    }
};
IMPLEMENT_MODULE(FExbTrainingModule, ExbTraining)
