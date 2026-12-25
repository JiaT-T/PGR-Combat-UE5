#include "Camera/TrainingCamera.h"
#include "Camera/TrainingPlayerController.h"
#include "TrainingBloomSubsystem.h"
#include "Camera/TrainingCameraCurveProvider.h"
#include "Misc/PackageName.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "Camera/CameraTypes.h"
#include "Combat/CombatComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "UnrealClient.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "GameFramework/Character.h"
#include "GameFramework/SpringArmComponent.h"

// The camera 3 preview is opt-in. Allow live A/B comparisons within the same session.
static TAutoConsoleVariable<int32> CVarTrainingBattleLUT(
    TEXT("pgr.TrainingBattleLUT"), 1, TEXT("Toggle the camera 3 SDR lookup when launched with -camera3."));

// 抬升腾空角色的取景中心，再计算容纳头、脚及武器端点所需的最短后拉距离。
UTrainingCameraComponent::UTrainingCameraComponent(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    if (FPackageName::DoesPackageExist(TEXT("/Game/Maps/Training/Nanami/PostProcess/T_PGRDefaultBattleLUT")))
    {
        static const ConstructorHelpers::FObjectFinder<UTexture2D> DefaultBattleLUT(TEXT("/Game/Maps/Training/Nanami/PostProcess/T_PGRDefaultBattleLUT.T_PGRDefaultBattleLUT"));
        BattleColorLUT = DefaultBattleLUT.Object;
    }
    FString Camera3Mode;
    if (FParse::Value(FCommandLine::Get(), TEXT("OvernightCamera3="), Camera3Mode))
    {
        static const FString Root = TEXT("/Game/OvernightPicture/TrainingCamera3/");
        if (Camera3Mode == TEXT("stockLut"))
        {
            if (FPackageName::DoesPackageExist(Root + TEXT("T_Camera3_Contrast2_16")))
            {
                if (auto* Lut = LoadObject<UTexture2D>(nullptr, *(Root + TEXT("T_Camera3_Contrast2_16.T_Camera3_Contrast2_16"))))
                    BattleColorLUT = Lut;
            }
        }
        else if (Camera3Mode == TEXT("off"))
        {
            bOvernightSuppressLUT = true;
        }
        else if (Camera3Mode == TEXT("encoded") || Camera3Mode == TEXT("direct") || Camera3Mode == TEXT("passthrough"))
        {
            bPreviewTrainingLUT = Camera3Mode == TEXT("encoded") && !FParse::Param(FCommandLine::Get(), TEXT("ExbCamera3"));
            FString Package = Root + TEXT("M_OriginalLut_") + Camera3Mode;
            const FString LocalFilter = TEXT("/Game/LocalOnly/TrainingCamera3/M_TrainingBattleLUT");
            if (bPreviewTrainingLUT && FPackageName::DoesPackageExist(LocalFilter))
            {
                Package = LocalFilter;
            }
            if (FPackageName::DoesPackageExist(Package))
            {
                const FString ObjectPath = Package + TEXT(".") + FPackageName::GetShortName(Package);
                OvernightCamera3Filter = LoadObject<UMaterialInterface>(nullptr, *ObjectPath);
            }
            if (bPreviewTrainingLUT && !OvernightCamera3Filter)
            {
                UE_LOG(LogTemp, Warning, TEXT("Camera 3 LUT unavailable. Run tools/import_training_camera_lut.py with the local RGB strip."));
            }
        }
        UE_LOG(LogTemp, Display, TEXT("NIGHT_CAMERA3_SELECTED mode=%s lut=%s custom=%s ignore=%i"), *Camera3Mode, *GetNameSafe(BattleColorLUT), *GetNameSafe(OvernightCamera3Filter), bOvernightSuppressLUT);
    }
}

void UTrainingCameraComponent::GetCameraView(float DeltaTime, FMinimalViewInfo& OutResult)
{
    Super::GetCameraView(DeltaTime, OutResult);

    const bool bTrainingMap = GetWorld() && GetWorld()->GetMapName().EndsWith(TEXT("L_NanamiTraining"), ESearchCase::CaseSensitive);
    if (bTrainingMap && !FParse::Param(FCommandLine::Get(), TEXT("PGRUseAutoTrainingExposure")))
    {
        static const float TrainingExposureBias = []()
        {
            float Bias = 1.6f;
            FParse::Value(FCommandLine::Get(), TEXT("PGRTrainingExposureBias="), Bias);
            return FMath::Clamp(Bias, -5.f, 5.f);
        }();

        auto& Settings = OutResult.PostProcessSettings;
        OutResult.PostProcessBlendWeight = 1.f;
        Settings.bOverride_AutoExposureMethod = true;
        Settings.AutoExposureMethod = AEM_Manual;
        Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
        Settings.AutoExposureApplyPhysicalCameraExposure = false;
        Settings.bOverride_AutoExposureBias = true;
        Settings.AutoExposureBias = TrainingExposureBias;
        Settings.bOverride_AutoExposureBiasCurve = true;
        Settings.AutoExposureBiasCurve = nullptr;
    }

    const ACharacter* Character = Cast<ACharacter>(GetOwner()->GetAttachParentActor());
    const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
    const UCombatComponent* Combat = Character ? Character->FindComponentByClass<UCombatComponent>() : nullptr;
    const FName Action = Combat ? Combat->GetActiveActionId() : NAME_None;
    // Keep the same base grade through the cast and recovery. The montage outlives
    // its camera track, and the ultimate's timed screen effects are applied separately.
    const bool bBattlePost = bTrainingMap && !FParse::Param(FCommandLine::Get(), TEXT("PGRDisableTrainingBattlePost"));
    if (auto* Bloom = GetWorld() ? GetWorld()->GetSubsystem<UTrainingBloomSubsystem>() : nullptr)
    {
        const UGameViewportClient* Client = GetWorld()->GetGameViewport();
        const FViewport* Viewport = Client ? Client->Viewport : nullptr;
        Bloom->SetBattleView(bBattlePost && Viewport && Viewport->GetDisplayOutputFormat() == EDisplayOutputFormat::SDR_sRGB);
    }
    if (bBattlePost)
    {
        auto& Settings = OutResult.PostProcessSettings;
        OutResult.PostProcessBlendWeight = 1.f;
        Settings.bOverride_BloomIntensity = true;
        Settings.BloomIntensity = 0.40f;
        Settings.bOverride_BloomThreshold = true;
        Settings.BloomThreshold = 0.30f;
        bool bUseFilter = OvernightCamera3Filter != nullptr;
        if (bUseFilter && bPreviewTrainingLUT)
        {
            // The source lookup mixes in linear space at 0.5. Its UE adapter decodes
            // the sRGB scene after tonemapping, so bypass it on other output formats.
            const UGameViewportClient* Client = GetWorld()->GetGameViewport();
            const FViewport* Viewport = Client ? Client->Viewport : nullptr;
            bUseFilter = CVarTrainingBattleLUT.GetValueOnGameThread() != 0 && Viewport
                && Viewport->GetDisplayOutputFormat() == EDisplayOutputFormat::SDR_sRGB;
        }
        if (bUseFilter)
        {
            Settings.AddBlendable(OvernightCamera3Filter, 1.f);
        }
        if (bUseFilter || bOvernightSuppressLUT)
        {
            Settings.bOverride_ColorGradingIntensity = true;
            Settings.ColorGradingIntensity = 0.f;
        }
        else if (BattleColorLUT)
        {
            Settings.bOverride_ColorGradingLUT = true;
            Settings.ColorGradingLUT = BattleColorLUT;
            Settings.bOverride_ColorGradingIntensity = true;
            Settings.ColorGradingIntensity = 0.5f;
        }
    }
    if (!Mesh || !Mesh->DoesSocketExist(FocusBone))
    {
        return;
    }

    const FVector Unfocused = OutResult.Location;
    if (const auto* PC = Cast<ATrainingPlayerController>(Character->GetController()))
        PC->ApplyFocusView(OutResult);
    const bool bFocused = !Unfocused.Equals(OutResult.Location);
    const double Rise = Mesh->GetSocketLocation(FocusBone).Z - Character->GetActorLocation().Z;
    const double Lift = FMath::Max(0.0, Rise - GroundClearance) * 0.65;
    OutResult.Location.Z += Lift;

    // Frame the blended view itself. During Attack42 the wheel can cross the
    // top of the screen between the aerial view and the ordinary follow view.
    const bool bHeavy = Action == TEXT("Attack42");
    if (bHeavy) ApplyAbilityCamera(*Character, OutResult, DeltaTime);
    const FQuat Orientation = OutResult.Rotation.Quaternion();
    const double TanHorizontal = FMath::Tan(FMath::DegreesToRadians(OutResult.FOV * 0.5));
    const double TanVertical = TanHorizontal / FMath::Max(0.01f, OutResult.AspectRatio);
    double Pullback = 0.0;
    for (const TPair<FName, FVector>& Marker : FramingPoints)
    {
        if (Mesh->DoesSocketExist(Marker.Key))
        {
            const FVector WorldPoint = Mesh->GetSocketTransform(Marker.Key).TransformPosition(Marker.Value);
            const FVector Point = Orientation.UnrotateVector(WorldPoint - OutResult.Location);
            const double RequiredDepth = FMath::Max((FMath::Abs(Point.Y) + FramingPadding) / TanHorizontal,
                                                     (FMath::Abs(Point.Z) + FramingPadding) / TanVertical);
            Pullback = FMath::Max(Pullback, RequiredDepth - Point.X);
        }
    }
    if (bHeavy)
    {
        const auto* Source = Character->FindComponentByInterface<ITrainingCameraCurveProvider>();
        if (const auto EffectBounds = Source ? Source->GetTrainingCameraEffectBounds() : TOptional<FSphere>())
        {
            const FVector Center = Orientation.UnrotateVector(EffectBounds->Center - OutResult.Location);
            const auto FitDepth = [Radius = EffectBounds->W](double Distance, double TanHalfAngle)
            {
                return (FMath::Abs(Distance) + Radius * FMath::Sqrt(1.0 + TanHalfAngle * TanHalfAngle)) / TanHalfAngle;
            };
            Pullback = FMath::Max(Pullback, FMath::Max(FitDepth(Center.Y, TanHorizontal), FitDepth(Center.Z, TanVertical)) - Center.X);
        }
    }
    const bool bSmoothFraming = Combat && (Combat->IsDodging() || SmoothedFramingActions.Contains(Combat->GetActiveActionId()));
    if (bSmoothFraming || bSettlingFraming)
    {
        // 限制武器扫过时的镜头推拉，收势被下一招接走时也从当前距离继续跟随。
        const double Requested = Pullback;
        Pullback = FMath::FInterpConstantTo(LastPullback, Requested, DeltaTime, DodgeFramingSpeed);
        bSettlingFraming = bSmoothFraming || !FMath::IsNearlyEqual(Pullback, Requested);
    }
    LastPullback = Pullback;
    OutResult.Location -= Orientation.GetForwardVector() * Pullback;

    // 构图修正在弹簧臂避障之后发生，最终取景点也要与地面和场景保持相机探针的间距。
    const auto* Arm = Cast<USpringArmComponent>(GetOwner()->GetRootComponent()->GetAttachParent());
    if (Arm && Arm->bDoCollisionTest && (Pullback > 0.0 || Lift > 0.0 || bFocused))
    {
        const FVector Pivot = Arm->GetComponentLocation() + Arm->TargetOffset;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(TrainingCameraFraming), false, Character);
        Query.AddIgnoredActor(GetOwner());
        FHitResult Hit;
        if (GetWorld()->SweepSingleByChannel(Hit, Pivot, OutResult.Location, FQuat::Identity,
                                             Arm->ProbeChannel, FCollisionShape::MakeSphere(Arm->ProbeSize), Query))
        {
            OutResult.Location = Hit.Location;
        }
    }
    if (!bHeavy) ApplyAbilityCamera(*Character, OutResult, DeltaTime);
}

// 保留 CameraActor 的视图目标和自动激活行为，使用训练场专用的取景组件。
ATrainingCamera::ATrainingCamera(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UTrainingCameraComponent>(TEXT("CameraComponent")))
{
}

// 优先使用本地验收曲线，常规启动从开发包内读取轨迹；保留回退开关做对照。
TArray<UTrainingCameraComponent::FAbilityCameraKey> UTrainingCameraComponent::LoadAbilityCamera(const ACharacter& Character, const TCHAR* ActionName)
{
    const bool bHeavy = FCString::Strcmp(ActionName, TEXT("Attack42")) == 0;
    if (FParse::Param(FCommandLine::Get(), bHeavy ? TEXT("PGRDisableAttack42Camera") : TEXT("PGRDisableUltimateCamera")))
    {
        return {};
    }
    FString Path;
    if (!bHeavy || !FParse::Value(FCommandLine::Get(), TEXT("PGRPreviewAttack42Camera="), Path))
    {
        const auto* Source = Character.FindComponentByInterface<ITrainingCameraCurveProvider>();
        const FString File = Source ? Source->GetTrainingCameraCurveFile(FName(ActionName)) : FString();
        if (File.IsEmpty()) return {};
        Path = FPaths::Combine(FPaths::ProjectContentDir(), File);
    }
    TArray<FString> Lines;
    TArray<FAbilityCameraKey> Keys;
    if (!FFileHelper::LoadFileToStringArray(Lines, *Path) || Lines.Num() < 3)
    {
        UE_LOG(LogTemp, Warning, TEXT("PGR_ABILITY_CAMERA %s missing curve file; using ordinary follow camera"), ActionName);
        return {};
    }
    for (int32 Index = 1; Index < Lines.Num(); ++Index)
    {
        TArray<FString> Cells;
        Lines[Index].ParseIntoArray(Cells, TEXT(","), false);
        double V[9];
        if (Cells.Num() != 10)
        {
            return {};
        }
        for (int32 Col = 0; Col < 9; ++Col)
        {
            if (!LexTryParseString(V[Col], *Cells[Col + 1]) || !FMath::IsFinite(V[Col]))
            {
                return {};
            }
        }
        if (V[0] < 0 || (!Keys.IsEmpty() && V[0] <= Keys.Last().Time) || V[8] <= 1 || V[8] >= 175)
        {
            return {};
        }
        // 按 Unity 的右、上、前轴转到 UE，并将距离换算为厘米。
        const double VFov = V[8];
        const FQuat Rotation(V[6], V[4], V[5], V[7]);
        if (Rotation.SizeSquared() < 0.8 || Rotation.SizeSquared() > 1.2)
        {
            return {};
        }
        Keys.Add({float(V[0]), FVector(V[3], V[1], V[2]) * 100.0, Rotation.GetNormalized(), float(VFov)});
    }
    UE_LOG(LogTemp, Display, TEXT("PGR_ABILITY_CAMERA %s loaded %d samples"), ActionName, Keys.Num());
    return Keys;
}

namespace
{
    // 腾空时混合特殊镜头，落地和收势仍由普通跟随镜头取景。
    float AbilityCameraWeight(FName Action, float Time)
    {
        if (Action == FName(TEXT("Attack51")))
        {
            return 1.f - FMath::SmoothStep(6.40f, 6.67f, Time);
        }
        if (Action == FName(TEXT("Attack52")))
        {
            return 1.f - FMath::SmoothStep(4.95f, 5.07f, Time);
        }
        // Attack42: 190886/190887 blend in over 0.5 s. The recording
        // returns to the follow view just before the f26 ground impact.
        const float Enter = FMath::SmoothStep(0.f, 0.5f, Time);
        const float Leave = 1.f - FMath::SmoothStep(1.10f, 1.25f, Time);
        return Enter * Leave;
    }
}

// 按当前招式实例采样混合，只改变画面，不修改动作和技能状态。
void UTrainingCameraComponent::ApplyAbilityCamera(const ACharacter& Character, FMinimalViewInfo& View, float DeltaTime)
{
    const UCombatComponent* Combat = Character.FindComponentByClass<UCombatComponent>();
    const FName Action = Combat ? Combat->GetActiveActionId() : NAME_None;
    if (CurveOwner.Get() != &Character)
    {
        CurveOwner = &Character;
        CameraCurveKeys.Reset();
        CameraPreviewInstance = 0;
        CameraPreviewLastWeight = 0.f;
    }
    const TArray<FAbilityCameraKey>* Track = nullptr;
    int32 CutFrame = INDEX_NONE;
    if (Action == TEXT("Attack51") || Action == TEXT("Attack52") || Action == TEXT("Attack42"))
    {
        Track = CameraCurveKeys.Find(Action);
        if (!Track)
        {
            Track = &CameraCurveKeys.Add(Action, LoadAbilityCamera(Character, *Action.ToString()));
        }
        if (Action == TEXT("Attack51")) CutFrame = 136;
        if (Action == TEXT("Attack52")) CutFrame = 148;
    }
    const USkeletalMeshComponent* Mesh = Character.GetMesh();
    const UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    const FAnimMontageInstance* Montage = Anim ? Anim->GetActiveMontageInstance() : nullptr;
    const bool bTarget = Track && Track->Num() >= 2 && Combat
        && Combat->GetActiveInstanceId() != 0 && Montage;
    if (!bTarget && CameraPreviewInstance == 0)
    {
        return;
    }
    const int64 CurrentInstance = bTarget ? Combat->GetActiveInstanceId() : 0;
    const float Time = bTarget ? Montage->GetPosition() : 0.f;
    if (bTarget && CurrentInstance != CameraPreviewInstance)
    {
        CameraPreviewInstance = CurrentInstance;
        CameraPreviewStart = Character.GetActorLocation() - FVector(0.0, 0.0, Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        CameraPreviewHeading = FRotator(0.0, Character.GetActorRotation().Yaw, 0.0).Quaternion();
        CameraPreviewLastWeight = 0.f;
        bCameraPreviewLogged = false;
    }
    if (bTarget)
    {
        const float Weight = AbilityCameraWeight(Action, Time);
        const auto& Keys = *Track;
        if (Weight <= 0.f)
        {
            if (CameraPreviewLastWeight > 0.f)
            {
                UE_LOG(LogTemp, Display, TEXT("PGR_ABILITY_CAMERA %s follows again at montage %.3f"), *Action.ToString(), Time);
            }
            CameraPreviewLastWeight = 0.f;
            return;
        }
        if (!bCameraPreviewLogged)
        {
            UE_LOG(LogTemp, Display, TEXT("PGR_ABILITY_CAMERA %s starts instance %lld at montage %.3f"), *Action.ToString(), CurrentInstance, Time);
            bCameraPreviewLogged = true;
        }
        int32 Index = FMath::Clamp(FMath::FloorToInt(Time * 30.f), 0, Keys.Num() - 2);
        while (Index > 0 && Keys[Index].Time > Time) { --Index; }
        while (Index < Keys.Num() - 2 && Keys[Index + 1].Time < Time) { ++Index; }
        const FAbilityCameraKey& A = Keys[Index];
        const FAbilityCameraKey& B = Keys[Index + 1];
        const bool bBeforeCut = Index + 1 == CutFrame && Time < B.Time;
        const float T = bBeforeCut ? 0.f : FMath::Clamp((Time - A.Time) / (B.Time - A.Time), 0.f, 1.f);
        FVector Pivot = CameraPreviewStart;
        if (Action == TEXT("Attack42"))
        {
            // Follow the horizontal motion, keeping the focus height from
            // CameraModify 190881 on the ground plane during the leap.
            Pivot = Mesh->GetSocketLocation(TEXT("Bip001"));
            Pivot.Z = Character.GetActorLocation().Z - Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 120.0;
        }
        else if (Montage->Montage)
        {
            // 原轨相对动作第 0 帧。首次取景时盾斧已经后撤，贴身出招时目标也可能挡住根位移。
            // 从同一时刻的胶囊位置扣除动画原定的水平位移，让机位随实际受阻量平移。
            const FTransform RootMotion = Montage->Montage->ExtractRootMotionFromTrackRange(0.f, Time, FAnimExtractContext());
            const FVector Travel = RootMotion.GetTranslation() * Character.GetAnimRootMotionTranslationScale();
            Pivot = Character.GetActorLocation() - Mesh->GetComponentTransform().TransformVector(Travel);
            Pivot.Z = CameraPreviewStart.Z;
        }
        CameraPreviewPosition = Pivot + CameraPreviewHeading.RotateVector(FMath::Lerp(A.LocalPosition, B.LocalPosition, T));
        CameraPreviewRotation = CameraPreviewHeading * FQuat::Slerp(A.LocalRotation, B.LocalRotation, T);
        int32 Width = 0, Height = 0;
        if (const APlayerController* Player = Cast<APlayerController>(Character.GetController()))
        {
            Player->GetViewportSize(Width, Height);
        }
        const double Ratio = View.bConstrainAspectRatio || Height <= 0
            ? FMath::Max(0.01, double(View.AspectRatio)) : double(Width) / Height;
        const float Vertical = FMath::Lerp(A.VerticalFov, B.VerticalFov, T);
        // 两段演示为 960×432。特写用原画幅的水平视野保住两侧，回到较宽的
        // 23.141° 镜头前恢复按屏幕换算。两个角度来自原轨垂直 FOV 的平台段。
        constexpr double DemoAspect = 960.0 / 432.0;
        const double LensAspect = Action == TEXT("Attack42") ? Ratio :
            FMath::Lerp(FMath::Max(Ratio, DemoAspect), Ratio, FMath::SmoothStep(11.329f, 23.141f, Vertical));
        CameraPreviewHorizontalFov = FMath::RadiansToDegrees(2.0 * FMath::Atan(LensAspect * FMath::Tan(FMath::DegreesToRadians(Vertical * 0.5))));
        CameraPreviewLastWeight = Weight;
    }
    else
    {
        CameraPreviewLastWeight = FMath::Max(0.f, CameraPreviewLastWeight - DeltaTime / 0.18f);
        if (CameraPreviewLastWeight <= 0.f)
        {
            CameraPreviewInstance = 0;
            return;
        }
    }

    // The authored speed lines and radial curves supply the blur. Avoid a
    // second velocity smear on fast pans, especially at the face close-ups.
    if (Action == TEXT("Attack51") || Action == TEXT("Attack52"))
    {
        View.PostProcessSettings.bOverride_MotionBlurAmount = true;
        View.PostProcessSettings.MotionBlurAmount = 0.f;
    }
    View.Location = FMath::Lerp(View.Location, CameraPreviewPosition, CameraPreviewLastWeight);
    View.Rotation = FQuat::Slerp(View.Rotation.Quaternion(), CameraPreviewRotation, CameraPreviewLastWeight).Rotator();
    View.FOV = FMath::Lerp(View.FOV, CameraPreviewHorizontalFov, CameraPreviewLastWeight);
    View.AspectRatioAxisConstraint = AspectRatio_MaintainXFOV;
}
