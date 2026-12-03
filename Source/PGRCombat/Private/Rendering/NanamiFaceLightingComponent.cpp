#include "Rendering/NanamiFaceLightingComponent.h"
#include "Misc/PackageName.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr int32 NanamiFringeStencil = 242;
constexpr const TCHAR* FaceSlot = TEXT("R5YongyechaoMd010011Face");
constexpr const TCHAR* EyeSlot = TEXT("R5YongyechaoMd010011Eye");
constexpr const TCHAR* FringeSlot = TEXT("R5YongyechaoMd010011Hair");

float ReadWeight(const TCHAR* Name, float DefaultValue)
{
    float V = DefaultValue;
    FParse::Value(FCommandLine::Get(), Name, V);
    return FMath::Clamp(V, 0.f, 1.f);
}

USkeletalMeshComponent* AddLayer(AActor& Owner, USkeletalMeshComponent& Source, FName Name, bool bFringe)
{
    USkeletalMeshComponent* Layer = NewObject<USkeletalMeshComponent>(&Owner, Name);
    Layer->SetupAttachment(&Source);
    Layer->SetSkeletalMeshAsset(Source.GetSkeletalMeshAsset());
    Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Layer->SetGenerateOverlapEvents(false);
    Layer->SetCanEverAffectNavigation(false);
    Layer->SetCastShadow(false);
    Layer->bUseAttachParentBound = true;
    Layer->SetComponentTickEnabled(false);
    Layer->SetRenderInMainPass(!bFringe);
    Layer->SetRenderInDepthPass(false);
    Layer->SetRenderCustomDepth(bFringe);
    if (bFringe)
        Layer->SetCustomDepthStencilValue(NanamiFringeStencil);
    Layer->SetLeaderPoseComponent(&Source, true, false);
    Layer->RegisterComponent();
    return Layer;
}

void SelectSections(USkeletalMeshComponent& Target, int32 SlotA, int32 SlotB)
{
    const FSkeletalMeshRenderData* Data = Target.GetSkeletalMeshAsset()->GetResourceForRendering();
    if (!Data) return;
    for (int32 Lod = 0; Lod < Data->LODRenderData.Num(); ++Lod)
    {
        const FSkeletalMeshLODRenderData& Model = Data->LODRenderData[Lod];
        const FSkeletalMeshLODInfo* Info = Target.GetSkeletalMeshAsset()->GetLODInfo(Lod);
        for (int32 Sec = 0; Sec < Model.RenderSections.Num(); ++Sec)
        {
            const int32 Material = Model.RenderSections[Sec].MaterialIndex;
            int32 Effective = Material;
            if (Info && Info->LODMaterialMap.IsValidIndex(Sec) && Info->LODMaterialMap[Sec] != INDEX_NONE)
                Effective = Info->LODMaterialMap[Sec];
            Target.ShowMaterialSection(Material, Sec, Effective == SlotA || Effective == SlotB, Lod);
        }
    }
}
}

UNanamiFaceLightingComponent::UNanamiFaceLightingComponent()
{
    if (FPackageName::DoesPackageExist(TEXT("/Game/LocalOnly/NanamiFace/M_NanamiFringeDepth")))
    {
        static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Fringe(TEXT("/Game/LocalOnly/NanamiFace/M_NanamiFringeDepth.M_NanamiFringeDepth"));
        FringeDepthMaterial = Fringe.Object;
    }
    if (FPackageName::DoesPackageExist(TEXT("/Game/LocalOnly/NanamiFace/MI_NanamiFaceFringeReceiver")))
    {
        static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Face(TEXT("/Game/LocalOnly/NanamiFace/MI_NanamiFaceFringeReceiver.MI_NanamiFaceFringeReceiver"));
        FaceReceiverMaterial = Face.Object;
    }
    if (FPackageName::DoesPackageExist(TEXT("/Game/LocalOnly/NanamiFace/MI_NanamiEyeFringeReceiver")))
    {
        static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Eye(TEXT("/Game/LocalOnly/NanamiFace/MI_NanamiEyeFringeReceiver.MI_NanamiEyeFringeReceiver"));
        EyeReceiverMaterial = Eye.Object;
    }
    for (int32 I = 0; I < 11; ++I)
        EyeCloseCurves[I] = FName(*FString::Printf(TEXT("eye%02d"), I+1));
}

void UNanamiFaceLightingComponent::BeginPlay()
{
    Super::BeginPlay();
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
    if (!Mesh) return;
    HeadIndex = Mesh->GetBoneIndex(TEXT("Bip001Head"));
    if (HeadIndex == INDEX_NONE) return;

    RenderMesh = Mesh;
    CreateFringeLayers(*Mesh);
    PoseHandle = Mesh->RegisterOnBoneTransformsFinalizedDelegate(
        FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this, &UNanamiFaceLightingComponent::UpdateFaceAxes));
    UpdateFaceAxes();
}

void UNanamiFaceLightingComponent::CreateFringeLayers(USkeletalMeshComponent& Mesh)
{
    if (FParse::Param(FCommandLine::Get(), TEXT("PGRDisableFaceLayers")) || !Mesh.GetSkeletalMeshAsset()) return;
    const int32 H = Mesh.GetMaterialIndex(FName(FringeSlot));
    const int32 F = Mesh.GetMaterialIndex(FName(FaceSlot));
    const int32 E = Mesh.GetMaterialIndex(FName(EyeSlot));
    if (!FringeDepthMaterial || !FaceReceiverMaterial || !EyeReceiverMaterial || H < 0 || F < 0 || E < 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("PGR_FACE: unresolved materials or slots (hair/face/eye %d/%d/%d)"), H, F, E);
        return;
    }
    const float Brow = ReadWeight(TEXT("PGRFaceBrow="), .43f);
    const float Lash = ReadWeight(TEXT("PGRFaceLash="), .35f);
    const float Shade = ReadWeight(TEXT("PGRFaceShadow="), .26f);
    EyeThroughWeight = ReadWeight(TEXT("PGRFaceEye="), .27f);
    if (Brow + Lash + Shade + EyeThroughWeight <= 0.f) return;

    FringeDepthMesh = AddLayer(*GetOwner(), Mesh, TEXT("NanamiFringeDepth"), true);
    FringeDepthMesh->SetMaterial(H, FringeDepthMaterial);
    SelectSections(*FringeDepthMesh, H, INDEX_NONE);

    FaceReceiverMesh = AddLayer(*GetOwner(), Mesh, TEXT("NanamiFringeReceivers"), false);
    UMaterialInstanceDynamic* Face = FaceReceiverMesh->CreateDynamicMaterialInstance(F, FaceReceiverMaterial);
    Face->SetScalarParameterValue(TEXT("BrowThrough"), Brow);
    Face->SetScalarParameterValue(TEXT("LashThrough"), Lash);
    Face->SetScalarParameterValue(TEXT("FringeShadow"), Shade);
    EyeReceiver = FaceReceiverMesh->CreateDynamicMaterialInstance(E, EyeReceiverMaterial);
    EyeReceiver->SetScalarParameterValue(TEXT("IrisThrough"), EyeThroughWeight);
    SelectSections(*FaceReceiverMesh, Brow + Lash + Shade > 0.f ? F : INDEX_NONE, EyeThroughWeight > 0.f ? E : INDEX_NONE);
    FaceReceiverMesh->SetTranslucentSortPriority(-1);
    UE_LOG(LogTemp, Display, TEXT("PGR_FACE: fringe=%d face=%d eye=%d brow=%.3f lash=%.3f iris=%.3f shadow=%.3f"), H,F,E,Brow,Lash,EyeThroughWeight,Shade);
}

void UNanamiFaceLightingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (USkeletalMeshComponent* Mesh = RenderMesh.Get())
        Mesh->UnregisterOnBoneTransformsFinalizedDelegate(PoseHandle);
    if (FringeDepthMesh) FringeDepthMesh->DestroyComponent();
    if (FaceReceiverMesh) FaceReceiverMesh->DestroyComponent();
    RenderMesh.Reset();
    Super::EndPlay(EndPlayReason);
}

void UNanamiFaceLightingComponent::UpdateFaceAxes()
{
    if (USkeletalMeshComponent* Mesh = RenderMesh.Get())
    {
        const FQuat Rotation = Mesh->GetBoneTransform(HeadIndex).GetRotation();
        const FVector FaceY = -Rotation.GetAxisX();
        const FVector FaceZ = -Rotation.GetAxisZ();
        const float Axes[] = {
            float(FaceY.X), float(FaceY.Y), float(FaceY.Z), 0.f,
            float(FaceZ.X), float(FaceZ.Y), float(FaceZ.Z), 0.f
        };
        Mesh->SetCustomPrimitiveDataFloatArray(0, MakeArrayView(Axes));
        if (FaceReceiverMesh)
        {
            FaceReceiverMesh->SetCustomPrimitiveDataFloatArray(0, MakeArrayView(Axes));
            const FVector Up = FaceY;
            const float UpData[] = {float(Up.X),float(Up.Y),float(Up.Z)};
            FaceReceiverMesh->SetCustomPrimitiveDataFloatArray(8, MakeArrayView(UpData));
            if (EyeReceiver && EyeThroughWeight > 0.f)
            {
                float Closure = 0.f;
                for (const FName Curve : EyeCloseCurves)
                {
                    const float CurveValue = FMath::Max(Mesh->GetMorphTarget(Curve), Mesh->GetAnimInstance() ? Mesh->GetAnimInstance()->GetCurveValue(Curve) : 0.f);
                    Closure = FMath::Max(Closure, FMath::Abs(CurveValue));
                }
                EyeReceiver->SetScalarParameterValue(TEXT("IrisThrough"), EyeThroughWeight * (1.f - FMath::SmoothStep(.35f,.82f,Closure)));
            }
        }
    }
}
