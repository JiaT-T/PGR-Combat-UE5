#include "TrainingBloomSubsystem.h"

#include "Engine/World.h"
#include "Materials/Material.h"
#include "Misc/FileHelper.h"
#include "Serialization/MemoryReader.h"
#include "ProceduralMeshComponent.h"
#include "SceneViewExtension.h"
#include "TrainingBloomPass.h"
#include "WeightShaders.h"

namespace TrainingBloom
{
struct FLayerSource
{
    FStyle Style;
    UMaterialInterface* Override = nullptr; // Kept alive by the world's WeightMaterials.
    TMap<int32, TArray<FVector3f>> Normals;
};

struct FTracked
{
    const FLayerSource* Source;
    int32 Sample = INDEX_NONE;
};

static void AppendSection(FFrame& Frame, UProceduralMeshComponent& Mesh, int32 SectionIndex, const FTracked& Tracked)
{
    const FLayerSource& Source = *Tracked.Source;
    const FProcMeshSection* Section = Mesh.GetProcMeshSection(SectionIndex);
    UMaterialInterface* MainMaterial = Mesh.GetMaterial(SectionIndex);
    UMaterialInterface* Interface = Source.Override ? Source.Override : MainMaterial;
    if (!Interface || !Section || !Section->bSectionVisible || Section->ProcIndexBuffer.IsEmpty() ||
        Section->ProcVertexBuffer.IsEmpty())
    {
        return;
    }

    const UMaterial* Material = Interface->GetMaterial();
    if (!Material || Interface->GetBlendMode() != BLEND_Translucent)
    {
        return;
    }

    const TArray<FVector3f>* Normals = Source.Normals.Find(Tracked.Sample);
    if (!Source.Normals.IsEmpty() && (!Normals || Normals->Num() != Section->ProcVertexBuffer.Num()))
    {
        // Do not borrow another particle's displacement when the source topology/positions differ.
        return;
    }

    const uint32 FirstVertex = Frame.Attributes.Num() / 5;
    const uint32 FirstIndex = Frame.Indices.Num();
    Frame.Attributes.Reserve(Frame.Attributes.Num() + Section->ProcVertexBuffer.Num() * 5);
    for (int32 I = 0; I < Section->ProcVertexBuffer.Num(); ++I)
    {
        const FProcMeshVertex& V = Section->ProcVertexBuffer[I];
        Frame.Attributes.Emplace(FVector3f(V.Position), 1.f);
        Frame.Attributes.Emplace(Normals ? (*Normals)[I] : FVector3f(V.Normal), 0.f);
        Frame.Attributes.Emplace(V.UV0.X, V.UV0.Y, V.UV1.X, V.UV1.Y);
        Frame.Attributes.Emplace(V.UV2.X, V.UV2.Y, V.UV3.X, V.UV3.Y);
        const FLinearColor Color = V.Color.ReinterpretAsLinear();
        Frame.Attributes.Emplace(Color.R, Color.G, Color.B, Color.A);
    }
    Frame.Indices.Reserve(Frame.Indices.Num() + Section->ProcIndexBuffer.Num());
    for (uint32 Index : Section->ProcIndexBuffer)
    {
        Frame.Indices.Add(FirstVertex + Index);
    }
    Frame.Layers.Add({Interface->GetRenderProxy(), Mesh.GetComponentTransform().ToMatrixWithScale(),
        Mesh.Bounds.Origin, Mesh.GetPrimitiveSceneId(), Source.Style, FirstIndex,
        uint32(Section->ProcIndexBuffer.Num() / 3), bool(Material->bDisableDepthTest),
        MainMaterial && MainMaterial->GetBlendMode() == BLEND_Opaque});
}
}

class FTrainingBloomView final : public FWorldSceneViewExtension
{
public:
    FTrainingBloomView(const FAutoRegister& Register, UWorld* World)
        : FWorldSceneViewExtension(Register, World) {}

    bool bBattleView = false;
    bool bExb = false;
    // The source table is frozen before any component registers.
    TMap<FString, TrainingBloom::FLayerSource> Sources;
    TMap<TWeakObjectPtr<UProceduralMeshComponent>, TrainingBloom::FTracked> Tracked;

    void BeginRenderViewFamily(FSceneViewFamily& Family) override
    {
        if (!Family.Views.ContainsByPredicate([](const FSceneView* View)
            { return View->bIsGameView && !View->bIsSceneCapture && !View->bIsReflectionCapture; }))
        {
            return;
        }
        for (auto It = Tracked.CreateIterator(); It; ++It)
        {
            if (!It.Key().IsValid()) It.RemoveCurrent();
        }
        if (!bBattleView && !bSubmitted)
        {
            return;
        }

        TSharedPtr<TrainingBloom::FFrame, ESPMode::ThreadSafe> Snapshot;
        if (bBattleView)
        {
            // An empty effect list still needs the camera's HDR composite.
            Snapshot = MakeShared<TrainingBloom::FFrame, ESPMode::ThreadSafe>();
            for (const auto& Part : Tracked)
            {
                auto* Mesh = Part.Key.Get();
                if (!Mesh->IsRegistered() || !Mesh->IsVisible() || Mesh->bHiddenInGame ||
                    (Mesh->GetOwner() && Mesh->GetOwner()->IsHidden()))
                {
                    continue;
                }
                // Landing SceneMask is a custom-depth-only component in the colour renderer.
                if (!Mesh->bRenderInMainPass && !(Mesh->bRenderCustomDepth &&
                    Part.Value.Source->Style.Blend == TrainingBloom::EBlend::SceneMask))
                {
                    continue;
                }
                for (int32 Index = 0; Index < Mesh->GetNumSections(); ++Index)
                {
                    TrainingBloom::AppendSection(*Snapshot, *Mesh, Index, Part.Value);
                }
            }
        }

        bSubmitted = bBattleView;
        auto Self = StaticCastSharedRef<FTrainingBloomView>(AsShared());
        ENQUEUE_RENDER_COMMAND(UpdateTrainingBloom)(
            [Self, Snapshot](FRHICommandListImmediate&)
            {
                Self->Frame = Snapshot;
            });
    }

    void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View,
        FPostProcessingPassDelegateArray& Callbacks, bool) override
    {
        if (!View.bIsGameView || View.bIsSceneCapture || View.bIsReflectionCapture || !Frame ||
            View.GetFeatureLevel() < ERHIFeatureLevel::SM5)
        {
            return;
        }
        // Exb consumes only the material data. Its camera owns the single
        // bloom chain, tone mapping and colour lookup for the view.
        if (bExb && (Pass != EPostProcessingPass::BeforeDOF || Frame->Layers.IsEmpty())) return;
        if (Pass == EPostProcessingPass::Tonemap)
        {
            Callbacks.Add(FPostProcessingPassDelegate::CreateStatic(&TrainingBloom::Display));
        }
        else if (Pass == EPostProcessingPass::MotionBlur)
        {
            // SceneColorBeforeBloom includes separate translucency from the landing effects.
            Callbacks.Add(FPostProcessingPassDelegate::CreateStatic(&TrainingBloom::Filter));
        }
        else if (Pass == EPostProcessingPass::BeforeDOF)
        {
            Callbacks.Add(FPostProcessingPassDelegate::CreateLambda(
                [Snapshot = Frame, bSendToExb = bExb](FRDGBuilder& Graph, const FSceneView& InView, const FPostProcessMaterialInputs& Inputs)
                {
                    return TrainingBloom::Render(Graph, InView, Inputs, *Snapshot, bSendToExb);
                }));
        }
    }

private:
    bool bSubmitted = false;
    TSharedPtr<const TrainingBloom::FFrame, ESPMode::ThreadSafe> Frame;
};

bool UTrainingBloomSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    return Super::ShouldCreateSubsystem(Outer) && FApp::CanEverRender();
}

#if WITH_EDITOR
// An uncooked instance can have a partial shader map until the pass first requests these shaders.
void UTrainingBloomSubsystem::Prepare(UMaterialInterface& Material)
{
    if (FMaterialResource* Resource = Material.GetMaterialResource(GMaxRHIShaderPlatform))
    {
        // TryGetShaders uses the render thread's pending compiler environment even on
        // an incomplete map. Queue behind SetCompilingShaderMap so Material.ush is available.
        ENQUEUE_RENDER_COMMAND(PrepareTrainingBloom)(
            [KeepAlive = TRefCountPtr<FMaterial>(Resource)](FRHICommandListImmediate&)
            {
                FMaterialShaders Shaders;
                TryGetTrainingWeightShaders(*KeepAlive, Shaders);
            });
    }
}
#endif

void UTrainingBloomSubsystem::SetBattleView(bool bEnabled)
{
    if (Extension) Extension->bBattleView = bEnabled;
}

void UTrainingBloomSubsystem::LoadLayers(const FString& Root, const FString& Manifest, const FString& Normals)
{
    using namespace TrainingBloom;
    UWorld* World = GetWorld();
    if (Extension || !World || !World->IsGameWorld()) return;
    const FString Map = UWorld::RemovePIEPrefix(World->GetPackage()->GetName());
    const bool bExb = Map == TEXT("/Game/LocalTraining/Scene00001ExbArt/L_NanamiTraining") &&
        FParse::Param(FCommandLine::Get(), TEXT("ExbCamera3")) &&
        !FParse::Param(FCommandLine::Get(), TEXT("PGRSkipExbLayerWeights"));
    if (!bExb && Map != TEXT("/Game/Maps/Training/Nanami/L_NanamiTraining")) return;

    TArray<FString> Lines;
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToStringArray(Lines, *Manifest) || Lines.Num() < 2 ||
        !FFileHelper::LoadFileToArray(Bytes, *Normals) || Bytes.IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("TrainingBloom: missing layer manifest or source normals"));
        return;
    }

    TMap<FString, FLayerSource> Sources;
    for (int32 Row = 1; Row < Lines.Num(); ++Row)
    {
        TArray<FString> Fields;
        if (Lines[Row].ParseIntoArray(Fields, TEXT("|"), false) != 7 || Sources.Contains(Fields[0])) return;
        FLayerSource& Source = Sources.Add(Fields[0]);
        FStyle& Style = Source.Style;
        if (!LexTryParseString(Style.Order, *Fields[2]) || !LexTryParseString(Style.Queue, *Fields[3]) ||
            !LexTryParseString(Style.Cull, *Fields[5]) || Style.Cull > 2 ||
            !LexTryParseString(Style.ZOffset, *Fields[6])) return;

        if (Fields[4] == TEXT("ReplaceDepth")) Style.Blend = EBlend::ReplaceDepth;
        else if (Fields[4] == TEXT("AlphaDepth")) Style.Blend = EBlend::AlphaDepth;
        else if (Fields[4] == TEXT("SceneMask")) Style.Blend = EBlend::SceneMask;
        else if (Fields[4] != TEXT("Alpha")) return;

        if (Fields[1] != TEXT("-"))
        {
            const FString Asset = Root / Fields[1] + TEXT(".") + FPaths::GetCleanFilename(Fields[1]);
            Source.Override = LoadObject<UMaterialInterface>(nullptr, *Asset);
            if (!Source.Override) return;
            if (!WeightMaterials.Contains(Source.Override))
            {
                WeightMaterials.Add(Source.Override);
#if WITH_EDITOR
                Source.Override->CacheShaders(EMaterialShaderPrecompileMode::Background);
                Prepare(*Source.Override);
#endif
            }
        }
    }

    // Records are length-prefixed ASCII layer, sample, vertex count, then float3 normals
    // in UE axes. Only records with matching Unity vertex positions and indices were exported.
    FMemoryReader Reader(Bytes);
    while (Reader.Tell() < Reader.TotalSize())
    {
        int32 Length = 0, Sample = 0, Count = 0;
        Reader << Length;
        if (Reader.IsError() || Length <= 0 || Length > Reader.TotalSize() - Reader.Tell()) return;
        const FString Layer(Length, reinterpret_cast<const ANSICHAR*>(Bytes.GetData() + Reader.Tell()));
        Reader.Seek(Reader.Tell() + Length);
        Reader << Sample << Count;
        auto* Source = Sources.Find(Layer);
        const int64 Size = int64(Count) * sizeof(FVector3f);
        if (!Source || Reader.IsError() || Count <= 0 || Size > Reader.TotalSize() - Reader.Tell()) return;
        auto& Data = Source->Normals.Add(Sample);
        Data.SetNumUninitialized(Count);
        Reader.Serialize(Data.GetData(), Size);
    }
    Extension = FSceneViewExtensions::NewExtension<FTrainingBloomView>(World);
    Extension->bExb = bExb;
    Extension->Sources = MoveTemp(Sources);
}

bool UTrainingBloomSubsystem::HasLayer(const FString& Layer) const
{
    return Extension && Extension->Sources.Contains(Layer);
}

void UTrainingBloomSubsystem::Track(UProceduralMeshComponent& Mesh, const FString& Layer)
{
    if (Extension)
    {
        if (const auto* Source = Extension->Sources.Find(Layer))
        {
            Extension->Tracked.Add(&Mesh, TrainingBloom::FTracked{Source});
        }
    }
}

void UTrainingBloomSubsystem::SetSample(UProceduralMeshComponent& Mesh, int32 Sample)
{
    if (Extension)
    {
        if (auto* Active = Extension->Tracked.Find(&Mesh)) Active->Sample = Sample;
    }
}

void UTrainingBloomSubsystem::Deinitialize()
{
    Extension.Reset();
    Super::Deinitialize();
}
