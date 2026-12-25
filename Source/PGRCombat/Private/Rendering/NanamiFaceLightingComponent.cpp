#include "Rendering/NanamiFaceLightingComponent.h"
#include "Misc/PackageName.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/CombatComponent.h"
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

// A separate vector keeps the existing face axes (0-7), fringe up (8-10),
// shield charge, bloom and sword fill (12-14) independent.
constexpr int32 UltimateLightIndex = 16;
// CPD 20..23: head pivot in cm and Attack52 fringe blend on the render mesh.
constexpr int32 AxeFringeIndex = 20;
constexpr float CharLightShotLength = 560.f / 60.f;

// de2801449e6f6ad7, Attack51 character-light clip -3139299721282270396.
// Local Euler curves in degrees. Streamed coefficients use seconds from
// each key. Roll about local Z does not change the Unity forward vector.
struct FLightCubic { float X, Y, Z, W; };
struct FCharLightKey
{
    float Time;
    FLightCubic Pitch;
    FLightCubic Yaw;
};

constexpr FCharLightKey SwordLight[] = {
    {0.f, {-1009.28613f, 1009.28607f, 0.f, 0.742034137f}, {-381.60498f, 874.833252f, -696.993164f, 392.547394f}},
    {0.666666687f, {440.959625f, -330.719696f, 0.f, 150.2659f}, {26.236948f, 19.6778603f, -39.3555641f, 203.631897f}},
    {1.16666663f, {-374.965454f, 224.979309f, 0.f, 122.705933f}, {530.268616f, -86.7712631f, 0.f, 192.153198f}},
    {1.56666672f, {1298304.25f, -64915.1484f, 0.f, 134.704834f}, {-4040243.f, 199235.266f, 185.112f, 212.207001f}},
    {1.60000002f, {-20866.5508f, 6259.96289f, 0.f, 110.662231f}, {21040.3984f, -6312.11719f, 0.f, 290.111298f}},
    {1.79999995f, {0.f, 0.f, 0.f, 194.128342f}, {0.f, 0.f, 0.f, 205.949799f}},
    {2.33333325f, {-97.9371262f, 39.1748466f, 0.f, 194.128342f}, {-5859.84473f, 2343.93774f, 0.f, 205.949799f}},
    {2.5999999f, {0.f, 0.f, 0.f, 195.056931f}, {0.f, 0.f, 0.f, 261.509796f}},
    {3.1833334f, {-3023.25244f, 1889.53235f, 0.f, 195.056931f}, {728.663696f, -455.414642f, 0.f, 261.509796f}},
    {3.5999999f, {216867.359f, -32530.1504f, 0.f, 304.404785f}, {-71782.6875f, 10767.418f, 0.f, 235.1548f}},
    {3.70000005f, {0.f, 0.f, 0.f, 195.970642f}, {0.f, 0.f, 0.f, 271.046295f}},
    {3.86666656f, {196.75737f, -108.21653f, 0.f, 195.970642f}, {874.293457f, -480.861298f, 0.f, 271.046295f}},
    {4.23333311f, {-16253.6279f, 1625.3728f, 0.f, 191.120941f}, {-64934.4883f, 6493.48877f, 0.f, 249.496597f}},
    {4.30000019f, {0.f, 0.f, 0.f, 193.528931f}, {0.f, 0.f, 0.f, 259.116699f}},
};

float EvalLightCurve(const FLightCubic& C, float Dt)
{
    return ((C.X * Dt + C.Y) * Dt + C.Z) * Dt + C.W;
}

FVector LocalCharLightForward(bool bSword, float Time)
{
    // Attack52 has no recorded clip on its character-light transform.
    // The original local quaternion is (sin(15 deg), 0, 0, cos(15 deg)).
    float Pitch = 30.f;
    float Yaw = 0.f;
    // UE alignment only. Keep the original 30 degree pitch. A local
    // -12 degree offset keeps the cheek highlight through source frame 92.
    constexpr float AxeYawCorrection = -12.f;
    if (bSword)
    {
        const FCharLightKey* Key = SwordLight;
        for (const FCharLightKey& Next : SwordLight)
        {
            if (Next.Time > Time) break;
            Key = &Next;
        }
        const float Dt = FMath::Max(Time - Key->Time, 0.f);
        Pitch = EvalLightCurve(Key->Pitch, Dt);
        Yaw = EvalLightCurve(Key->Yaw, Dt);
    }
    else
    {
        Yaw += AxeYawCorrection;
    }
    // Unity local (x, y, z) maps to UE (z, x, y), with up on UE Z.
    return FRotator(-Pitch, Yaw, 0.f).Vector();
}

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
    if (FPackageName::DoesPackageExist(TEXT("/Game/Rendering/Nanami/Fidelity/Layers/M_NanamiFringeDepth")))
    {
        static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Fringe(TEXT("/Game/Rendering/Nanami/Fidelity/Layers/M_NanamiFringeDepth.M_NanamiFringeDepth"));
        FringeDepthMaterial = Fringe.Object;
    }
    if (FPackageName::DoesPackageExist(TEXT("/Game/Rendering/Nanami/Fidelity/Layers/MI_NanamiFaceFringeReceiver")))
    {
        static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Face(TEXT("/Game/Rendering/Nanami/Fidelity/Layers/MI_NanamiFaceFringeReceiver.MI_NanamiFaceFringeReceiver"));
        FaceReceiverMaterial = Face.Object;
    }
    if (FPackageName::DoesPackageExist(TEXT("/Game/Rendering/Nanami/Fidelity/Layers/MI_NanamiEyeFringeReceiver")))
    {
        static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Eye(TEXT("/Game/Rendering/Nanami/Fidelity/Layers/MI_NanamiEyeFringeReceiver.MI_NanamiEyeFringeReceiver"));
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
    // The source armor and its five moving pieces all use 010021ArmorOL.
    // Inherit the live component overlay before the ultimate caches its MIDs.
    if (!FParse::Param(FCommandLine::Get(), TEXT("PGRSkipSplitArmorInk")))
    {
        const FString ArmorName = TEXT("MI_R5YongyechaoMd010021Armor");
        UMaterialInterface* Ink = nullptr;
        for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
        {
            if (GetNameSafe(Mesh->GetMaterial(Slot)) == ArmorName)
            {
                Ink = Mesh->GetOverlayMaterial(true, Slot);
                break;
            }
        }
        if (Ink)
        {
            int32 Added = 0;
            for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
            {
                if (!Mesh->GetOverlayMaterial(true, Slot) &&
                    GetNameSafe(Mesh->GetMaterial(Slot)).StartsWith(ArmorName + TEXT("_")))
                {
                    Mesh->SetOverlayMaterial(Ink, true, Slot);
                    ++Added;
                }
            }
            UE_LOG(LogTemp, Display, TEXT("Nanami armor overlay %s split slots=%d"), *Ink->GetName(), Added);
        }
    }

    // Opt-in scene controls. The replay does not identify the client's quality switches.
    if (FParse::Param(FCommandLine::Get(), TEXT("PGRDistanceRim")))
        Mesh->SetCustomPrimitiveDataFloat(24, 1.f);
    if (FParse::Param(FCommandLine::Get(), TEXT("PGRSceneAmbient")))
        Mesh->SetCustomPrimitiveDataFloat(25, 1.f);

    if (!FParse::Param(FCommandLine::Get(), TEXT("PGRNoUltimateFaceLight")))
        Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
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
    {
        Mesh->UnregisterOnBoneTransformsFinalizedDelegate(PoseHandle);
        if (LightInstance != 0) SetUltimateLight(*Mesh, FVector::ZeroVector);
    }
    Combat.Reset();
    LightInstance = 0;
    if (FringeDepthMesh) FringeDepthMesh->DestroyComponent();
    if (FaceReceiverMesh) FaceReceiverMesh->DestroyComponent();
    RenderMesh.Reset();
    Super::EndPlay(EndPlayReason);
}

void UNanamiFaceLightingComponent::SetUltimateLight(USkeletalMeshComponent& Mesh, const FVector& Direction)
{
    if (Direction.IsZero())
        Mesh.SetCustomPrimitiveDataVector4(AxeFringeIndex, FVector4(0., 0., 0., 0.));
    const float Key[] = {float(Direction.X), float(Direction.Y), float(Direction.Z), 0.f};
    Mesh.SetCustomPrimitiveDataFloatArray(UltimateLightIndex, MakeArrayView(Key));
    if (FaceReceiverMesh)
        FaceReceiverMesh->SetCustomPrimitiveDataFloatArray(UltimateLightIndex, MakeArrayView(Key));
}

bool UNanamiFaceLightingComponent::UpdateUltimateLight(USkeletalMeshComponent& Mesh, const FVector& HeadPivot)
{
    static const FName Sword(TEXT("Attack51"));
    static const FName Axe(TEXT("Attack52"));
    const UCombatComponent* State = Combat.Get();
    const int64 Instance = State ? State->GetActiveInstanceId() : 0;
    const FName Action = Instance ? State->GetActiveActionId() : NAME_None;
    const bool bSword = Action == Sword;
    const UAnimInstance* Anim = (bSword || Action == Axe) ? Mesh.GetAnimInstance() : nullptr;
    const FAnimMontageInstance* Montage = Anim ? Anim->GetActiveMontageInstance() : nullptr;
    if (!Montage || Montage->GetPosition() >= CharLightShotLength)
    {
        if (LightInstance != 0)
        {
            SetUltimateLight(Mesh, FVector::ZeroVector);
            LightInstance = 0;
        }
        return false;
    }

    const bool bStart = LightInstance != Instance;
    if (bStart)
    {
        // Match the ability camera's frame of reference throughout root motion.
        LightInstance = Instance;
        LightHeading = FRotator(0.0, GetOwner()->GetActorRotation().Yaw, 0.0).Quaternion();
    }
    // Follow the animated head only during the axe portrait. Clear on a
    // direct switch to the sword as well as on exit, seek or interruption.
    if (!bSword || bStart)
    {
        static const bool bDisable = FParse::Param(FCommandLine::Get(), TEXT("PGRNoAxeFringe"));
        const float Time = Montage->GetPosition();
        const float Blend = (bSword || bDisable) ? 0.f
            : FMath::SmoothStep(.80f, 1.04f, Time) * (1.f - FMath::SmoothStep(1.81f, 2.08f, Time));
        Mesh.SetCustomPrimitiveDataVector4(AxeFringeIndex,
            Blend > 0.f ? FVector4(HeadPivot, Blend) : FVector4(0., 0., 0., 0.));
    }
    if (bStart || bSword)
    {
        const FVector Forward = LocalCharLightForward(bSword, Montage->GetPosition());
        SetUltimateLight(Mesh, -LightHeading.RotateVector(Forward));
    }
    return true;
}

void UNanamiFaceLightingComponent::UpdateFaceAxes()
{
    if (USkeletalMeshComponent* Mesh = RenderMesh.Get())
    {
        const FTransform Head = Mesh->GetBoneTransform(HeadIndex);
        const FQuat Rotation = Head.GetRotation();
        // HEAO uses the animated head's forward and lateral axes. Keep
        // the projected fringe up vector and the regular combat pose intact.
        const bool bShot = UpdateUltimateLight(*Mesh, Head.GetLocation());
        const FVector Up = -Rotation.GetAxisX();
        const FVector FaceY = bShot ? Rotation.GetAxisY() : Up;
        const FVector FaceZ = bShot ? Rotation.GetAxisZ() : -Rotation.GetAxisZ();
        const float Axes[] = {
            float(FaceY.X), float(FaceY.Y), float(FaceY.Z), 0.f,
            float(FaceZ.X), float(FaceZ.Y), float(FaceZ.Z), 0.f
        };
        Mesh->SetCustomPrimitiveDataFloatArray(0, MakeArrayView(Axes));
        if (FaceReceiverMesh)
        {
            FaceReceiverMesh->SetCustomPrimitiveDataFloatArray(0, MakeArrayView(Axes));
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
