#include "NanamiLocalVfxComponent.h"
#include "NanamiWeaponThunder.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Motion/CombatMotionComponent.h"
#include "Motion/PGRAnimNotify_WorldNiagaraOnce.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiActionAudio.h"
#include "Combat/NanamiFormComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Async/Async.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "ProceduralMeshComponent.h"
#include "TrainingBloomSubsystem.h"
#include "Serialization/MemoryReader.h"

DEFINE_LOG_CATEGORY_STATIC(LogNanamiLocalVfx, Log, All);

namespace
{
    const FName WeaponAnchor(TEXT("Bip001Prop2"));
    const FName SwordAnchor(TEXT("Bip001Prop1"));
    constexpr TCHAR Sword04Charge[] = TEXT("Attack04_Charge");
    constexpr TCHAR StarField[] = TEXT("StarField");
    // Atk04Xuli/gua/HeibaishanA: one burst, startDelay 0.30 s, local Z 0.332 m.
    constexpr double Sword04BurstDelay = 0.30;
    constexpr double Sword04FlashOffsetCm = 0.332 * 100.0;
    // Skill 130846 (Attack42) binds Atk42Fuzi to this socket. The legacy
    // Attack99_* asset names in the cue table still hold the original Atk42 meshes.
    constexpr TCHAR Axe42Fuzi[] = TEXT("Attack99_Axe");
    // Only Attack42 uses the fixed-path arcs and view-facing glints. Attack64 shares the legacy cue.
    constexpr TCHAR HeavyWheel[] = TEXT("Attack42_Axe");
    constexpr TCHAR RedImpact[] = TEXT("Attack12_Impact");
    constexpr TCHAR AxeWeapon[] = TEXT("AttackAxe_Weapon01");
    constexpr TCHAR LeapOut[] = TEXT("Attack31_Leap");
    constexpr TCHAR LeapBack[] = TEXT("Attack32_Leap");
    constexpr TCHAR YellowExit[] = TEXT("Attack48_Boom");
    const FVector Axe42Pivot(-107.1, 0., 0.); // Atk42Fuzi/DG01

    // Both playback and async streaming use the nine original Atk42Fuzi materials.
    FString MaterialClip(const FString& Clip)
    {
        if (Clip.StartsWith(TEXT("Fx"))) return TEXT("Feedback");
        return Clip == AxeWeapon ? FString(Axe42Fuzi) : Clip;
    }

    bool PrepareSwitchEffects()
    {
#if !UE_BUILD_SHIPPING
        static const bool bDisabled = FParse::Param(FCommandLine::Get(), TEXT("PGRSkipSwitchPrefetch"));
        if (bDisabled) return false;
#endif
        return FApp::CanEverRender();
    }

    bool IsWeaponCase(const FString& Anchor)
    {
        return Anchor == TEXT("WeaponCase1") || Anchor == TEXT("WeaponCase2") || Anchor == TEXT("WeaponCase3");
    }
    const FName PelvisAnchor(TEXT("Bip001Pelvis"));

    bool UsesOvernightOriginalGlow()
    {
        static const bool Enabled = FParse::Param(FCommandLine::Get(), TEXT("OvernightAttack02OriginalGlow"));
        return Enabled;
    }
    FString OriginalAttack02Path()
    {
        return FPaths::Combine(FPaths::ProjectContentDir(), UsesOvernightOriginalGlow()
            ? TEXT("OvernightPicture/Attack02Linear/Attack02_SourceGlow.pgrfx")
            : TEXT("OvernightPicture/Attack02Linear/Attack02_Source.pgrfx"));
    }

    bool UsesOvernightAttack02(const FString& Clip)
    {
        static const bool bEnabled = []()
        {
            if (!UsesOvernightOriginalGlow() && !FParse::Param(FCommandLine::Get(), TEXT("OvernightAttack02Original"))) return false;
            if (!FPaths::FileExists(OriginalAttack02Path())) return false;
            for (int32 Group : {1, 2})
            {
                for (const TCHAR* Layer : {TEXT("An"), TEXT("An1"), TEXT("Star"), TEXT("Glow")})
                {
                    if (!UsesOvernightOriginalGlow() && FCString::Strcmp(Layer, TEXT("Glow")) == 0) continue;
                    if (!FPackageName::DoesPackageExist(FString::Printf(
                        TEXT("/Game/OvernightPicture/Attack02Linear/MI_FromOriginal_G%d_%s"), Group, Layer))) return false;
                }
            }
            return true;
        }();
        return bEnabled && Clip == TEXT("Attack02");
    }

    bool IsAxeImpact(const FString& Clip)
    {
        return Clip == TEXT("Attack99_Dilie") || Clip == TEXT("Attack99_Dilie_P1") ||
            Clip == TEXT("Attack99_HoldWave");
    }

    FString BloomLayerKey(const FString& Clip, const FString& Layer)
    {
        // The landing overrides and their sampled normals share the original A106 IDs.
        // Other emitters can reuse a layer name with different materials or render states.
        return IsAxeImpact(Clip) ? Layer : Clip / Layer;
    }

    bool IsOvernightAttack02Layer(const FString& Layer)
    {
        return (Layer.StartsWith(TEXT("G1_")) || Layer.StartsWith(TEXT("G2_"))) &&
            (Layer.EndsWith(TEXT("_An")) || Layer.EndsWith(TEXT("_An1")) || Layer.EndsWith(TEXT("_Star")) || (UsesOvernightOriginalGlow() && Layer.EndsWith(TEXT("_Glow"))));
    }

    // 标记蓝球白色线芯的可见脉冲帧，覆盖低帧率跳过单帧的情况。
    bool IsBoltPulse(const FString& Layer, int32 Frame)
    {
        return Frame == 20 || Frame == 22 || (Layer == TEXT("L08_Lei01")
            ? Frame == 33 || Frame == 40 : Frame == 31 || Frame == 34 || Frame == 45);
    }

    // 多段斩击以各自的出手点锁定世界位置，避免第二刀仍留在起跑点。
    int32 WorldPlantFrame(const FString& Clip, const FString& Layer)
    {
        // 每道扫击只在出光前跟随当时朝向，之后留在世界坐标，避免把预烘焙挥斧再旋转一次。
        const int32 AxeLayer = Layer.StartsWith(TEXT("A6")) ? FCString::Atoi(*Layer.Mid(5, 2)) : INDEX_NONE;
        if (Clip == TEXT("Attack61_Ex") || Clip == TEXT("Attack64_Ex") || Clip == TEXT("Attack64_ExImpact")) return 2;
        if (Clip == TEXT("Attack62_Ex")) return AxeLayer < 13 ? 2 : 38;
        if (Clip == TEXT("Attack62_ExImpact")) return AxeLayer < 40 ? 2 : 38;
        if (Clip == TEXT("Attack63_Ex")) return AxeLayer < 14 ? 10 : AxeLayer < 26 ? 25 : 46;
        if (Clip == TEXT("Attack61") || Clip == TEXT("Attack64")) return 2;
        if (Clip == TEXT("Attack62")) return AxeLayer < 8 ? 2 : 38;
        if (Clip == TEXT("Attack62_Impact")) return AxeLayer < 26 ? 2 : 38;
        if (Clip == TEXT("Attack63")) return AxeLayer < 8 ? 10 : AxeLayer < 16 ? 25 : 46;
        if (Clip == TEXT("Attack01")) return Layer.StartsWith(TEXT("Qiliu")) ? 2 : 8;
        if (Clip == TEXT("Attack02")) return Layer.StartsWith(TEXT("G2")) ? 25 : 8;
        if (Clip == TEXT("Attack03"))
        {
            const int32 ID = FCString::Atoi(*Layer.Mid(1, 2));
            return ID >= 15 ? 38 : ID >= 10 ? 16 : ID == 1 ? 2 : 8;
        }
        if (Clip == TEXT("Attack04")) return Layer.Contains(TEXT("Qiliu")) ? 38 : 50;
        if (Clip == TEXT("Attack11")) return FCString::Atoi(*Layer.Mid(1, 2)) < 8 ? 15 : 2;
        if (Clip == TEXT("Attack22")) return Layer.Contains(TEXT("Qiliu")) ? 2 : 16;
        // 变形的两道扫光各自在出场时锁定，避免后一道落在动作起手处。
        if (Clip == TEXT("Attack31"))
        {
            const int32 Id = FCString::Atoi(*Layer.Mid(1, 2));
            return Id <= 11 || Id == 30 ? 30 : 2;
        }
        if (Clip == TEXT("Attack31_Weapon")) return 14;
        if (Clip == TEXT("Attack32")) return 2;
        return 0;
    }

    // 复用独立预览已有的淡出系数，不改粒子层的材质映射。
    void SetMaterialFrame(UMaterialInstanceDynamic& Material, const FString& Clip, const FString& Layer, int32 Frame)
    {
        Material.SetScalarParameterValue(TEXT("FxTime"), Frame / 60.0f);
        // FxR5YongyechaoBuff/gua/Wenli01: XUvController scrolls the main texture.
        if (Clip == StarField && Layer == TEXT("A200_L03_Wenli01"))
            Material.SetVectorParameterValue(TEXT("MainST"), FLinearColor(4.f, .8f, 1.17f, -.5f * Frame / 60.f));
        if (Clip == TEXT("Attack01"))
        {
            static const TMap<FString, FVector4> Fade = {
                {TEXT("An"), FVector4(15, 21, 1, 1.5)}, {TEXT("An1"), FVector4(16, 22, 1, 1.3)},
                {TEXT("Glow"), FVector4(14, 21, 1, 1.4)}, {TEXT("Qiliu"), FVector4(7, 19, .96, 2)},
                {TEXT("Qiliu2A"), FVector4(12, 19, .88, 1.2)}};
            if (const FVector4* Q = Fade.Find(Layer))
            {
                const float T = FMath::Clamp((Frame - Q->X) / (Q->Y - Q->X), 0.0, 1.0);
                Material.SetScalarParameterValue(TEXT("FrameFade"), Q->Z * FMath::Pow(1.0f - T, Q->W));
            }
        }
        else if (Clip == TEXT("Attack03_Blade"))
        {
            const float Fade = (Layer == TEXT("A101_L04_Ring") || Layer == TEXT("A101_L05_Line") ||
                Layer == TEXT("A101_L06_LineA")) ? .14f :
                (Layer == TEXT("A101_L08_Par") || Layer == TEXT("A101_L09_Suduxian")) ? .19f :
                (Layer == TEXT("A101_L02_Lighitng") || Layer == TEXT("A101_L03_Path") || Layer == TEXT("A101_L10_Path")) ? .32f :
                Layer == TEXT("A101_L07_wave") ? .30f : 1.f;
            Material.SetScalarParameterValue(TEXT("FrameFade"), Fade);
        }
        else if (Clip == TEXT("Attack03_Air"))
        {
            Material.SetScalarParameterValue(TEXT("FrameFade"), .37f);
        }
        else if (Clip == TEXT("Attack02") && Layer == TEXT("G2_An"))
        {
            const float Tail = FMath::SmoothStep(34.f, 39.f, float(Frame)) * (1.f - FMath::SmoothStep(41.f, 44.f, float(Frame)));
            Material.SetScalarParameterValue(TEXT("Tail"), Tail);
            Material.SetScalarParameterValue(TEXT("DetailStrength"), 1.f);
        }
    }
}

UNanamiLocalVfxComponent::UNanamiLocalVfxComponent()
{
    bWantsInitializeComponent = true;
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

FString UNanamiLocalVfxComponent::DataPath(const FString& Filename) const
{
    FString Root;
    if (!FPackageName::TryConvertLongPackageNameToFilename(VfxRoot.Path, Root)) return {};
    const FString File = FPaths::Combine(Root, TEXT("Data"), Filename);
#if WITH_EDITOR
    // Source-only third-hit captures are installed separately from the relocated runtime data.
    if ((Filename.StartsWith(TEXT("s03-")) || Filename.StartsWith(TEXT("Attack03_Source"))) && !FPaths::FileExists(File))
        return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("LocalOnly/NanamiVfx/Data"), Filename);
#endif
    return File;
}

FString UNanamiLocalVfxComponent::GetTrainingCameraCurveFile(FName Action) const
{
    if (Action == TEXT("Attack42")) return Attack42CameraFile.FilePath;
    if (Action != TEXT("Attack51") && Action != TEXT("Attack52")) return {};
    const FString Name = Action.ToString() + TEXT(".csv");
    const FString Path = FPaths::Combine(FPaths::GetPath(Attack42CameraFile.FilePath), Name);
#if WITH_EDITOR
    // Local ultimate captures predate the role directory and are not part of the repository.
    const FString Legacy = FPaths::Combine(TEXT("Camera/Nanami"), Name);
    if (!FPaths::FileExists(FPaths::ProjectContentDir() / Path) && FPaths::FileExists(FPaths::ProjectContentDir() / Legacy))
        return Legacy;
#endif
    return Path;
}

TOptional<FSphere> UNanamiLocalVfxComponent::GetTrainingCameraEffectBounds() const
{
    for (const FPlayback& Fx : Active)
    {
        if (Fx.Cue.Clip != Axe42Fuzi) continue;
        const int32 Index = Fx.Clip->Layers.IndexOfByKey(TEXT("A105_L06_SawB"));
        auto* Part = Fx.Layers.IsValidIndex(Index) ? Fx.Layers[Index].Get() : nullptr;
        const auto* Section = Part && Part->IsVisible() ? Part->GetProcMeshSection(0) : nullptr;
        if (!Section || Section->ProcVertexBuffer.IsEmpty()) continue;
        double RadiusSq = 0.0;
        for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer)
        {
            RadiusSq = FMath::Max(RadiusSq, FVector::DistSquared(Vertex.Position, Axe42Pivot));
        }
        return FSphere(Part->GetComponentTransform().TransformPosition(Axe42Pivot), FMath::Sqrt(RadiusSq));
    }
    return {};
}

void UNanamiLocalVfxComponent::InitializeComponent()
{
    Super::InitializeComponent();
    const UWorld* World = GetWorld();
    if (World && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer)
    {
        PrefetchFeedback();
        FieldSource = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
        if (FieldSource.IsValid())
            FieldSource->OnUltimateFieldChanged.AddUObject(this, &ThisClass::SyncUltimateField);
        Motion = GetOwner()->FindComponentByClass<UCombatMotionComponent>();
        if (Motion.IsValid())
        {
            Motion->OnMontageStarted.AddUObject(this, &ThisClass::OnMontageStarted);
            // The first update after level travel can cross both 30 ms and 180 ms.
            PrefetchClip(TEXT("Attack51_Start"));
            PrefetchClip(TEXT("Attack51_Weapon"));
            // Both directions use the small weapon clip on frame zero. Stream the 15 MB
            // leap only once a switch is confirmed and the map actually enables it.
            if (PrepareSwitchEffects())
            {
                PrefetchClip(TEXT("Attack31_Weapon"));
#if !UE_BUILD_SHIPPING
                if (FParse::Param(FCommandLine::Get(), TEXT("NanamiTrainingPreset")))
                    PrefetchClip(TEXT("Attack31"));
#endif
            }
            // Both pulses can end before an on-demand shader compilation finishes.
            const FString Root = VfxRoot.Path / TEXT("Attack04_Charge/Native");
            Sword04FlashMaterial = LoadObject<UMaterialInterface>(nullptr, *(Root / TEXT("M_Sword04Flash.M_Sword04Flash")));
            WeaponThunderMaterial = LoadObject<UMaterialInterface>(nullptr, *(Root / TEXT("M_Sword04Thunder.M_Sword04Thunder")));
            auto* Bloom = World->GetSubsystem<UTrainingBloomSubsystem>();
            if (Bloom)
            {
                Bloom->LoadLayers(VfxRoot.Path, DataPath(TEXT("bloom-layers.csv")), DataPath(TEXT("bloom-normals.bin")));
            }
#if WITH_EDITOR
            for (auto* Material : {Sword04FlashMaterial.Get(), WeaponThunderMaterial.Get()})
            {
                if (Material) Material->CacheShaders(EMaterialShaderPrecompileMode::Background);
            }
            if (Bloom && Sword04FlashMaterial) Bloom->Prepare(*Sword04FlashMaterial);
            if (Bloom && WeaponThunderMaterial) Bloom->Prepare(*WeaponThunderMaterial);
            // In uncooked -game sessions the whole swing can finish before its first shader map arrives.
            if (FApp::CanEverRender())
            {
                for (const TCHAR* Name : {Axe42Fuzi, HeavyWheel, LeapOut, LeapBack, YellowExit, RedImpact})
                {
                    const bool bWeightOnly = FStringView(Name) == RedImpact;
                    if (bWeightOnly && !Bloom) continue;
                    const FClip* Clip = GetClip(Name);
                    if (!Clip) continue;
                    for (const FString& Layer : Clip->Layers)
                    {
                        const bool bWeight = Bloom && Bloom->HasLayer(BloomLayerKey(Name, Layer));
                        if (bWeightOnly && !bWeight) continue;
                        const FString Path = FString::Printf(TEXT("%s/%s/Native/MI_%s.MI_%s"), *VfxRoot.Path, Name, *Layer, *Layer);
                        if (auto* Material = LoadObject<UMaterialInterface>(nullptr, *Path))
                        {
                            PreviewMaterials.Add(Material);
                            Material->CacheShaders(EMaterialShaderPrecompileMode::Background);
                            if (bWeight) Bloom->Prepare(*Material);
                        }
                    }
                }
            }
#endif
        }
    }
}

void UNanamiLocalVfxComponent::UninitializeComponent()
{
    if (FieldSource.IsValid()) FieldSource->OnUltimateFieldChanged.RemoveAll(this);
    FieldSource.Reset();
    if (Motion.IsValid())
    {
        Motion->OnMontageStarted.RemoveAll(this);
        Motion.Reset();
    }
    if (CharacterMesh.IsValid())
    {
        RemoveTickPrerequisiteComponent(CharacterMesh.Get());
        CharacterMesh.Reset();
    }
    SetComponentTickEnabled(false);
    ResetSwordTrail();
    for (FPlayback& Effect : Active)
    {
        DestroyPlayback(Effect);
    }
    Active.Reset();
    Pending.Reset();
    Cues.Reset();
    ++LoadGeneration;
    for (auto& Load : ClipLoads)
    {
        if (Load.Value) Load.Value->CancelHandle();
    }
    ClipLoads.Reset();
    Clips.Reset();
#if WITH_EDITOR
    PreviewMaterials.Reset();
#endif
    PlannedAnim.Reset();
    PlannedMontageId = INDEX_NONE;
    Super::UninitializeComponent();
}

void UNanamiLocalVfxComponent::OnMontageStarted(const FCombatMontagePlayback& Playback)
{
    const FName ActionId = Playback.ActionId;
    const UAnimMontage& Montage = Playback.Montage;
    const FString ExpectedMontage =
        ActionId == TEXT("YellowSwordToAxe") ? TEXT("AM_YellowTapSwordToAxe") :
        ActionId == TEXT("YellowAxeToSword") ? TEXT("AM_YellowTapAxeToSword") :
        TEXT("AM_Equipped") + ActionId.ToString();
    if (Montage.GetName() != ExpectedMontage &&
         !(ActionId == TEXT("DodgeBack") && (Montage.GetFName() == TEXT("AM_SwordDodgeBack") || Montage.GetFName() == TEXT("AM_AxeDodgeBack"))) &&
         !(ActionId == TEXT("DodgeTravel") && (Montage.GetFName() == TEXT("AM_SwordDodgeTravel") || Montage.GetFName() == TEXT("AM_AxeDodgeTravel"))))
    {
        return;
    }
    if (Cues.IsEmpty() && !ReadCues())
    {
        return;
    }
    USkeletalMeshComponent& Mesh = Playback.Mesh;
    if (CharacterMesh.Get() != &Mesh)
    {
        if (CharacterMesh.IsValid())
        {
            RemoveTickPrerequisiteComponent(CharacterMesh.Get());
        }
        CharacterMesh = &Mesh;
        AddTickPrerequisiteComponent(&Mesh);
    }
    if (ActionId == TEXT("YellowAxeToSword") && Mesh.GetBoneIndex(PelvisAnchor) != INDEX_NONE)
    {
        YellowReturnStartPelvisZ = Mesh.GetSocketTransform(PelvisAnchor, RTS_Component).GetLocation().Z;
    }
    ResetSwordTrail();
    if (ActionId == TEXT("Attack04"))
    {
        SwordTrailMontage = Playback.InstanceId;
    }
    Pending.Reset();
    bYellowHoldExitSeen = ActionId != TEXT("YellowHold");
    const bool bUltimate = ActionId == TEXT("Attack51") || ActionId == TEXT("Attack52");
    if (bUltimate) PrefetchClip(StarField);
    const bool bSwitch = ActionId == TEXT("YellowSwordToAxe") || ActionId == TEXT("YellowAxeToSword");
    if (PrepareSwitchEffects() && (ActionId == TEXT("Attack12") || ActionId == TEXT("Attack22")))
    {
        // A red/blue follow-up can first reach the 50-star gate. A cancelled switch
        // never schedules playback here. A rapid input still has the on-demand path.
        PrefetchClip(TEXT("Attack31"));
    }
    const bool bEnteringAxe = ActionId == TEXT("YellowSwordToAxe") || ActionId == TEXT("YellowHold");
    // The next axe swing can emit on its very first frame. Only read one
    // step ahead, and leave the actual trigger to the new montage instance.
    FName NextSwing;
    if (FApp::CanEverRender())
    {
        if (ActionId == TEXT("Attack61")) NextSwing = TEXT("Attack62");
        else if (ActionId == TEXT("Attack62")) NextSwing = TEXT("Attack63");
        else if (ActionId == TEXT("Attack63")) NextSwing = TEXT("Attack64");
        else if (ActionId == TEXT("YellowSwordToAxe")) NextSwing = TEXT("Attack61");
    }
    const bool bHeavy = ActionId == TEXT("Attack42");
    const bool bSecondOrb = ActionId == TEXT("Attack12") || ActionId == TEXT("Attack22");
    bool bFirstGroundSeen = false;
    for (int32 I = 0; I < Cues.Num(); ++I)
    {
        if (Cues[I].Action == ActionId)
        {
            FCue Cue = Cues[I];
            if (ActionId == TEXT("YellowHold"))
            {
                // The old table assumed a shortened transition. Bind the existing
                // clips to the original Cast keys on the actual montage sections.
                FName Section = NAME_None;
                int32 Frame = 0;
                if (Cue.Clip == TEXT("Attack43_Rush")) { Section = TEXT("Attack43"); Frame = 3; } // 13083007
                else if (Cue.Clip == TEXT("Attack46_Rush")) { Section = TEXT("Attack46"); Frame = 8; } // 13083307
                else if (Cue.Clip == TEXT("Attack44_Arc")) Section = TEXT("Attack44"); // 13083104
                else if (Cue.Clip == TEXT("Attack44_HoldArc")) Section = TEXT("Attack47"); // 13083403
                else if (Cue.Clip == TEXT("Attack44_Dilie"))
                {
                    // 13083105 and 13083404 reference the same effect.
                    Section = bFirstGroundSeen ? TEXT("Attack47") : TEXT("Attack44");
                    bFirstGroundSeen = true;
                }
                if (!Section.IsNone())
                {
                    const int32 Index = Montage.GetSectionIndex(Section);
                    if (Index == INDEX_NONE) continue;
                    Cue.Seconds = Montage.GetAnimCompositeSection(Index).GetTime() + Frame / 20.f;
                }
                if (Cue.Seconds < Playback.StartPosition) continue;
            }
            Pending.Add(MoveTemp(Cue));
            if (bUltimate || (bSwitch && PrepareSwitchEffects())) PrefetchClip(Cues[I].Clip);
            else if ((bHeavy || bSecondOrb) && FApp::CanEverRender() && Cues[I].Seconds > 0.f)
            {
                // At 1.30 s three heavy impact clips would otherwise decompress
                // together on the game thread. Match StartCue's wheel alias.
                const FString& Name = Cues[I].Clip;
                PrefetchClip(bHeavy && Name == Axe42Fuzi ? FString(HeavyWheel) : Name);
            }
        }
        else if (!NextSwing.IsNone() && Cues[I].Action == NextSwing)
        {
            PrefetchClip(Cues[I].Clip);
        }
        else if (bEnteringAxe && Cues[I].Action == TEXT("Attack52") && Cues[I].Clip != TEXT("Attack52_Impact"))
        {
            // All four opening cues start on frame zero. Leave Impact for the cast.
            PrefetchClip(Cues[I].Clip);
        }
    }
    if (!Pending.IsEmpty())
    {
        PlannedAnim = &Playback.AnimInstance;
        PlannedMontageId = Playback.InstanceId;
        PlannedSectionStart = ActionId == TEXT("YellowHold") ? 0.f : Playback.StartPosition;
        SetComponentTickEnabled(true);
    }
}

// 只在新首段已被当前角色接管时拦截旧 Niagara，避免同一刀出现两套。
bool UNanamiLocalVfxComponent::ReplacesEffectNotify(const USkeletalMeshComponent& Mesh,
    const UAnimSequenceBase& Animation, const UAnimNotify& Notify) const
{
    // The cue table stays cached between attacks. Only the live replacement owns this notify.
    auto* Anim = PlannedAnim.Get();
    const auto* Instance = Anim ? Anim->GetMontageInstanceForID(PlannedMontageId) : nullptr;
    return CharacterMesh.Get() == &Mesh && Anim == Mesh.GetAnimInstance() &&
        Instance && Instance->IsActive() && Instance->Montage.Get() == &Animation &&
        Animation.GetFName() == FName(TEXT("AM_EquippedAttack01")) &&
        Notify.IsA<UPGRAnimNotify_WorldNiagaraOnce>() &&
        Cues.ContainsByPredicate([](const FCue& Cue) { return Cue.Action == TEXT("Attack01") && Cue.Clip == TEXT("Attack01"); }) &&
        FPaths::FileExists(DataPath(TEXT("Attack01.pgrfx")));
}

// 加载本机预览 cue，允许按录像微调时间和挂点而无需重建角色资产。
bool UNanamiLocalVfxComponent::ReadCues()
{
    TArray<FString> Lines;
    const TCHAR* CueFile = FParse::Param(FCommandLine::Get(), TEXT("AxeBaseVfx")) ? TEXT("cues-base.csv") : TEXT("cues.csv");
    // These tables cover every action. Keep the normal one when the local capture is absent.
    const bool bSolids = FParse::Param(FCommandLine::Get(), TEXT("S03OriginalSolids"));
    if (bSolids || FParse::Param(FCommandLine::Get(), TEXT("S03OriginalAnchors")))
    {
        const bool bBase = FParse::Param(FCommandLine::Get(), TEXT("AxeBaseVfx"));
        const TCHAR* Candidate = bSolids ? (bBase ? TEXT("s03-full-cues-base.csv") : TEXT("s03-full-cues.csv"))
            : (bBase ? TEXT("s03-cues-base.csv") : TEXT("s03-cues.csv"));
        if (FPaths::FileExists(DataPath(Candidate)) && FPaths::FileExists(DataPath(TEXT("Attack03_SourceShield.pgrfx")))
            && FPaths::FileExists(DataPath(TEXT("Attack03_SourceAir.pgrfx"))) && FPaths::FileExists(DataPath(TEXT("Attack03_SourceBlade.pgrfx")))
            && (!bSolids || FPaths::FileExists(DataPath(TEXT("Attack03_SourceHeld.pgrfx")))))
            CueFile = Candidate;
    }
    SourceQueues.Reset();
    const auto LoadSortOrder = [this](const TCHAR* Filename, int32 Base)
    {
        TArray<FString> SortRows;
        FFileHelper::LoadFileToStringArray(SortRows, *DataPath(Filename));
        for (const FString& Row : SortRows)
        {
            FString Key, Value;
            if (Row.Split(TEXT("|"), &Key, &Value, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
            {
                SourceQueues.Add(Key, FCString::Atoi(*Value) - Base);
            }
        }
    };
    // Compact ranks from the source pass (opaque before transparent),
    // sortingOrder and renderQueue. Both halves of Atk42Dilie share one order.
    LoadSortOrder(TEXT("impact-sort.csv"), 0);
    if (bSolids && FStringView(CueFile).StartsWith(TEXT("s03-full-cues")))
    {
        LoadSortOrder(TEXT("s03-source-sort.csv"), 3000);
    }
    if (!FFileHelper::LoadFileToStringArray(Lines, *DataPath(CueFile)))
    {
        return false;
    }
    const FString Map = GetWorld() ? UWorld::RemovePIEPrefix(GetWorld()->GetPackage()->GetName()) : FString();
    const bool bLeapEnabled = bTrainingYellowLeap &&
        (Map == TEXT("/Game/Maps/Training/Nanami/L_NanamiTraining") ||
         Map == TEXT("/Game/LocalTraining/Scene00001ExbArt/L_NanamiTraining")) &&
        !FParse::Param(FCommandLine::Get(), TEXT("PGRDisableYellowLeap"));
    for (const FString& Line : Lines)
    {
        TArray<FString> Parts;
        Line.ParseIntoArray(Parts, TEXT(","), false);
        // Optional end time is relative to the montage section (e.g. RemoveSkillBuff 13085314).
        const bool bHasEnd = Parts.Num() == 10 && Parts[8] == TEXT("Action") && Parts[9].IsNumeric();
        if ((Parts.Num() != 9 && !bHasEnd) || !Parts[1].StartsWith(TEXT("Attack")) ||
            !FPaths::IsRelative(Parts[1]) || Parts[1].Contains(TEXT("/")) || Parts[1].Contains(TEXT("\\")) ||
            Parts[1].Contains(TEXT(".")) || !Parts[2].IsNumeric())
        {
            continue;
        }
        if ((Parts[1] == LeapOut || Parts[1] == LeapBack) && !bLeapEnabled) continue;
        FCue& Cue = Cues.AddDefaulted_GetRef();
        Cue.Action = FName(*Parts[0]);
        Cue.Clip = Parts[1];
        Cue.Seconds = FMath::Max(0.f, FCString::Atof(*Parts[2]));
        Cue.Anchor = Parts[3];
        // Older, locally installed third-hit tables also carry the old fourth-hit row.
        if (Cue.Clip == Sword04Charge && Cue.Anchor == TEXT("Weapon"))
        {
            Cue.Anchor = TEXT("Prop1");
        }
        // Optional third-hit captures use old full cue tables. Classic slots 100043
        // and 100044 select Move01 with direction and Move02 without direction.
        if (Cue.Anchor == TEXT("DodgeGround") && (bSolids || FParse::Param(FCommandLine::Get(), TEXT("S03OriginalAnchors"))))
        {
            if (Cue.Action == TEXT("DodgeTravel") && Cue.Clip == TEXT("AttackDodgeMove2")) Cue.Clip = TEXT("AttackDodgeMove1");
            if (Cue.Action == TEXT("DodgeBack") && Cue.Clip == TEXT("AttackDodgeMove1")) Cue.Clip = TEXT("AttackDodgeMove2");
        }
        Cue.Offset = FVector(FCString::Atod(*Parts[4]), FCString::Atod(*Parts[5]), FCString::Atod(*Parts[6]));
        Cue.Scale = FMath::Clamp(FCString::Atof(*Parts[7]), 0.05f, 5.f);
        Cue.bActionBound = Parts[8] == TEXT("Action");
        Cue.bRequiresEnhancedAxe = Parts[8] == TEXT("AxeExtra");
        if (bHasEnd) Cue.EndSeconds = FCString::Atof(*Parts[9]);
    }
    return !Cues.IsEmpty();
}

FString UNanamiLocalVfxComponent::LayerMaterialPath(const FString& Scope, const FString& Asset) const
{
    return FString::Printf(TEXT("%s/%s/Native/%s.%s"), *VfxRoot.Path, *Scope, *Asset, *Asset);
}

void UNanamiLocalVfxComponent::PrefetchClip(const FString& ClipName)
{
    if (ClipLoads.Contains(ClipName)) return;
    ClipLoads.Add(ClipName);
    const FString File = DataPath(ClipName + TEXT(".pgrfx"));
    const TWeakObjectPtr<UNanamiLocalVfxComponent> WeakThis(this);
    Async(EAsyncExecution::ThreadPool, [WeakThis, Generation = LoadGeneration, ClipName, File]()
    {
        // Only bytes and frame indices on the worker. Never touch a component or a UObject here.
        auto Data = ReadClip(ClipName, File);
        Async(EAsyncExecution::TaskGraphMainTick, [WeakThis, Generation, ClipName, Data = MoveTemp(Data)]() mutable
        {
            auto* Self = WeakThis.Get();
            if (!Self || Generation != Self->LoadGeneration) return;

            // A fast first input may already have used the synchronous fallback.
            // Active playbacks keep raw pointers into Clips, so never replace that entry.
            if (Data && !Self->Clips.Contains(ClipName))
            {
                Self->Clips.Add(ClipName, MoveTemp(Data));
            }
            const auto* Clip = Self->Clips.Find(ClipName);
            if (!Clip)
            {
                Self->ClipLoads.Remove(ClipName);
                return;
            }
            TArray<FSoftObjectPath> Paths;
            Paths.Reserve((*Clip)->Layers.Num());
            const FString Scope = MaterialClip(ClipName);
            for (const FString& Layer : (*Clip)->Layers)
            {
                Paths.Emplace(Self->LayerMaterialPath(Scope, TEXT("MI_") + Layer));
            }
            auto Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
            if (Handle) Self->ClipLoads[ClipName] = MoveTemp(Handle);
            else Self->ClipLoads.Remove(ClipName);
        });
    });
}

const UNanamiLocalVfxComponent::FClip* UNanamiLocalVfxComponent::GetClip(const FString& ClipName)
{
    if (const TUniquePtr<FClip>* Existing = Clips.Find(ClipName))
    {
        return Existing->Get();
    }
    const FString ClipFile = UsesOvernightAttack02(ClipName)
        ? OriginalAttack02Path()
        : DataPath(ClipName + TEXT(".pgrfx"));
    auto Clip = ReadClip(ClipName, ClipFile);
    return Clip ? Clips.Add(ClipName, MoveTemp(Clip)).Get() : nullptr;
}

// 索引本地打包的网格；缺失或不匹配的文件不能进入运行层。
TUniquePtr<UNanamiLocalVfxComponent::FClip> UNanamiLocalVfxComponent::ReadClip(const FString& ClipName, const FString& ClipFile)
{
    TUniquePtr<FClip> Clip = MakeUnique<FClip>();
    if (!FFileHelper::LoadFileToArray(Clip->Bytes, *ClipFile) || Clip->Bytes.Num() < 12)
    {
        return nullptr;
    }
    FMemoryReader Reader(Clip->Bytes);
    int32 Magic = 0, NumLayers = 0, NumFrames = 0;
    Reader << Magic << NumLayers << NumFrames;
    // 13083615 / 13083815 共用 12 秒 FxR5YongyechaoBuff。
    // Atk52 的 Remaining 子树在第 308 帧才结束。原包中两种大招爆发的生命周期上限都是 7 秒。
    const bool bUltimateBurst = ClipName == TEXT("Attack51_Burst") || ClipName == TEXT("Attack52_Impact");
    const bool bAffix = ClipName == TEXT("FxZhiyePodun") || ClipName == TEXT("FxTongyongJianfang");
    // WeaponBone2 keeps emitting until the frame-90 cut to the sword burst.
    const int32 MaxFrames = ClipName == StarField ? 12 * 60 : bAffix ? 5 * 60 :
        bUltimateBurst ? 7 * 60 : ClipName == TEXT("Attack51_Weapon") ? 270 : 240;
    if (Magic != 0x31584650 || NumLayers < 1 || NumLayers > 64 || NumFrames < 1 || NumFrames > MaxFrames)
    {
        return nullptr;
    }
    for (int32 I = 0; I < NumLayers; ++I)
    {
        int32 Length = 0;
        Reader << Length;
        if (Length < 1 || Length > 99 || Reader.Tell() + Length > Reader.TotalSize())
        {
            return nullptr;
        }
        ANSICHAR Text[100] = {};
        Reader.Serialize(Text, Length);
        Clip->Layers.Add(ANSI_TO_TCHAR(Text));
    }
    for (int32 F = 0; F < NumFrames; ++F)
    {
        TArray<int32>& Offsets = Clip->Offsets.AddDefaulted_GetRef();
        for (int32 L = 0; L < NumLayers; ++L)
        {
            int32 Size = 0;
            Reader << Size;
            if (Reader.IsError() || Size < 0 || (Size > 0 && Size < 12) || Reader.Tell() + Size > Reader.TotalSize())
            {
                return nullptr;
            }
            Offsets.Add(Size ? static_cast<int32>(Reader.Tell()) : INDEX_NONE);
            Reader.Seek(Reader.Tell() + Size);
        }
    }
    if (Reader.Tell() != Reader.TotalSize())
    {
        return nullptr;
    }
    return Clip;
}

// 将参考坐标解释为角色朝向下的世界残留、地面或武器骨局部空间。
FTransform UNanamiLocalVfxComponent::GetOrigin(const FCue& Cue) const
{
    const ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner());
    const USkeletalMeshComponent* Mesh = CharacterMesh.Get();
    if (!OwnerCharacter || !Mesh)
    {
        return FTransform::Identity;
    }
    FTransform Origin;
    FName AttachBone = NAME_None;
    if (IsWeaponCase(Cue.Anchor)) AttachBone = FName(*Cue.Anchor);
    else if (Cue.Anchor == TEXT("Weapon")) AttachBone = WeaponAnchor;
    else if (Cue.Anchor == TEXT("Prop1")) AttachBone = SwordAnchor;
    else if (Cue.Anchor == TEXT("Sword03Blade")) AttachBone = TEXT("Blade_WeaponBone1");
    else if (Cue.Anchor == TEXT("Sword03Shield")) AttachBone = TEXT("Aegis_WeaponCenter");
    else if (Cue.Anchor == TEXT("Weapon2")) AttachBone = TEXT("Aegis_WeaponBone2");
    else if (Cue.Anchor == TEXT("LeftFoot")) AttachBone = TEXT("Bip001LFoot");
    else if (Cue.Anchor == TEXT("RightFoot")) AttachBone = TEXT("Bip001RFoot");
    if (!AttachBone.IsNone() && !Mesh->DoesSocketExist(AttachBone))
    {
        UE_LOG(LogNanamiLocalVfx, Warning, TEXT("PGR_VFX_MISSING_ANCHOR %s %s"), *Cue.Clip, *AttachBone.ToString());
    }
    if (!AttachBone.IsNone() && Mesh->DoesSocketExist(AttachBone))
    {
        Origin = Mesh->GetSocketTransform(AttachBone);
    }
    else
    {
        // 四段的源网格沿反方向旋转，用实机斧刃上挑向量校正，保持相对角色朝向。
        const double SwingYaw = (Cue.Clip == TEXT("Attack64") || Cue.Clip == TEXT("Attack64_Ex")) ? -145.0 : 0.0;
        const bool bDodge = Cue.Anchor == TEXT("DodgeGround");
        double Yaw = OwnerCharacter->GetActorRotation().Yaw + SwingYaw;
        if (bDodge && Cue.Action == TEXT("DodgeTravel"))
        {
            if (const UCombatComponent* Combat = OwnerCharacter->FindComponentByClass<UCombatComponent>())
            {
                const FVector Direction = Combat->GetActiveDodgeDirection();
                if (!Direction.IsNearlyZero())
                {
                    Yaw = Direction.Rotation().Yaw;
                }
            }
        }
        const FRotator Facing(0, Yaw, 0);
        FVector P = Mesh->GetComponentLocation();
        if (Cue.Anchor == TEXT("Ground") || bDodge)
        {
            const UCapsuleComponent* Capsule = OwnerCharacter->GetCapsuleComponent();
            FVector Foot = Capsule->GetComponentLocation() - FVector(0, 0, Capsule->GetScaledCapsuleHalfHeight());
            if (Cue.Clip == TEXT("Attack62_Impact") || Cue.Clip.EndsWith(TEXT("_ExImpact")))
            {
                Foot += Facing.RotateVector(FVector(Cue.Offset.X, Cue.Offset.Y, 0));
            }
            FHitResult Hit;
            FCollisionQueryParams Query(SCENE_QUERY_STAT(LocalVfxGround), false, OwnerCharacter);
            P = GetWorld()->LineTraceSingleByChannel(Hit, Foot + FVector(0, 0, 25), Foot - FVector(0, 0, 320),
                ECC_WorldStatic, Query) ? Hit.ImpactPoint : Foot;
            P.Z += 2;
        }
        // 盾斧回剑盾时动画带起身体，但网格组件仍在地面；只补偿骨骼腾空的高度。
        if (Cue.Clip == TEXT("Attack32") && Mesh->GetBoneIndex(PelvisAnchor) != INDEX_NONE)
        {
            const double PelvisZ = Mesh->GetSocketTransform(PelvisAnchor, RTS_Component).GetLocation().Z;
            P.Z += FMath::Clamp(PelvisZ - YellowReturnStartPelvisZ, 0.0, 180.0);
        }
        Origin = FTransform(Facing, P);
    }
    const FVector LocalOffset = Cue.Clip == TEXT("Attack62_Impact") || Cue.Clip.EndsWith(TEXT("_ExImpact"))
        ? FVector(0, 0, Cue.Offset.Z) : Cue.Offset;
    if (Cue.Anchor == TEXT("Sword03Blade") && Mesh->DoesSocketExist(AttachBone) &&
        Mesh->DoesSocketExist(TEXT("Blade_WeaponCenter")))
    {
        const FVector Hilt = Origin.GetLocation();
        const FVector End = Mesh->GetSocketLocation(TEXT("Blade_WeaponCenter"));
        const FVector Axis = (End - Hilt).GetSafeNormal();
        if (!Axis.IsNearlyZero())
        {
            const FVector Up = Origin.GetRotation().GetAxisZ();
            Origin.SetRotation(FRotationMatrix::MakeFromXZ(Axis, Up).ToQuat());
            Origin.SetLocation(Hilt + Axis * 47.f);
        }
    }
    if (Cue.Anchor == TEXT("Sword03Shield") && Mesh->DoesSocketExist(AttachBone))
    {
        // Use the face axis of the in-game shield socket;
        // the halo clip is authored in XY (local normal Z).
        const FQuat ShieldFrame = Origin.GetRotation();
        Origin.SetRotation(FRotationMatrix::MakeFromZX(ShieldFrame.GetAxisZ(), ShieldFrame.GetAxisX()).ToQuat());
    }
    Origin.AddToTranslation(Origin.GetRotation().RotateVector(LocalOffset));
    // 13081625 and 13081219: RLTransOffset rotates -90 around Unity Z after translation.
    if (Cue.Clip == LeapOut || Cue.Clip == LeapBack)
    {
        Origin.SetRotation(Origin.GetRotation() * FQuat(FVector::ForwardVector, -UE_HALF_PI));
    }
    Origin.SetScale3D(FVector(Cue.Scale));
    return Origin;
}

// 启动一份独立播放实例；新连段不会移动已脱手的残留特效。
void UNanamiLocalVfxComponent::StartCue(const FCue& Cue, int32 MontageId, double Overshoot, const FTransform* WorldPose)
{
    if (IsWeaponCase(Cue.Anchor) && (!CharacterMesh.IsValid() || !CharacterMesh->DoesSocketExist(FName(*Cue.Anchor))))
    {
        UE_LOG(LogNanamiLocalVfx, Warning, TEXT("PGR_VFX_NO_EXACT_ANCHOR %s: missing %s"), *Cue.Clip, *Cue.Anchor);
        return;
    }
    if (Cue.Anchor == TEXT("Weapon") && (!CharacterMesh.IsValid() || !CharacterMesh->DoesSocketExist(WeaponAnchor)))
    {
        UE_LOG(LogNanamiLocalVfx, Warning, TEXT("PGR_VFX_SKIP %s: missing Bip001Prop2"), *Cue.Clip);
        return;
    }
    if (Cue.Clip == Sword04Charge && (!CharacterMesh.IsValid() || !CharacterMesh->DoesSocketExist(SwordAnchor)))
    {
        UE_LOG(LogNanamiLocalVfx, Warning, TEXT("PGR_VFX_SKIP %s: missing Bip001Prop1"), *Cue.Clip);
        return;
    }
    const bool bHeavyWheel = Cue.Action == TEXT("Attack42") && Cue.Clip == Axe42Fuzi;
#if !UE_BUILD_SHIPPING
    static const bool bTraceSwitch = FParse::Param(FCommandLine::Get(), TEXT("PGRAuditSwitch"));
    const bool bTracing = bTraceSwitch && (Cue.Action == TEXT("YellowSwordToAxe") || Cue.Action == TEXT("YellowAxeToSword"));
    const double SwitchStart = bTracing ? FPlatformTime::Seconds() : 0.;
    const bool bReadNeeded = bTracing && !Clips.Contains(Cue.Clip);
    int32 SwitchFallbacks = 0;
#endif
    const FClip* Clip = GetClip(bHeavyWheel ? FString(HeavyWheel) : Cue.Clip);
    if (!Clip)
    {
        UE_LOG(LogNanamiLocalVfx, Warning, TEXT("PGR_VFX_SKIP %s: data unavailable"), *Cue.Clip);
        return;
    }
    FPlayback Effect;
    Effect.Cue = Cue;
    Effect.Clip = Clip;
    Effect.Age = Overshoot;
    Effect.MontageId = MontageId;
    // A world-space burst follows its own clock. It can outlive recovery,
    // but must not follow an interrupted close-up into the gameplay camera.
    if (!Cue.bActionBound && MontageId != INDEX_NONE)
        Effect.CancelBefore = UNanamiFormComponent::UltimateCloseUpEnd(Cue.Action);
    Effect.bWorldFeedback = WorldPose != nullptr;
    Effect.Origin = WorldPose ? *WorldPose : GetOrigin(Cue);
    Effect.Planted.Init(false, Clip->Layers.Num());
    auto* Bloom = GetWorld()->GetSubsystem<UTrainingBloomSubsystem>();
    const FString SourceClip = MaterialClip(Cue.Clip);
    const auto* Load = ClipLoads.Find(Cue.Clip);
    const bool bReady = Load && *Load && (*Load)->HasLoadCompleted();
    int32 Loaded = 0;
    for (int32 I = 0; I < Clip->Layers.Num(); ++I)
    {
        const FString& Layer = Clip->Layers[I];
        // The third-hit data reuses the line layers with a different material treatment.
        const bool bFlash = Cue.Clip == Sword04Charge &&
            (Layer == TEXT("A102_L02_Line") || Layer == TEXT("A102_L03_LineA"));
        const FString Asset = bFlash ? FString(TEXT("M_Sword04Flash")) : FString::Printf(TEXT("MI_%s"), *Layer);
        const FString Scope = Cue.Clip==TEXT("Attack03_SourceShield")?TEXT("Attack22_Weapon"):Cue.Clip==TEXT("Attack03_SourceBlade")?TEXT("Attack03_Blade"):Cue.Clip==TEXT("Attack03_SourceAir")?TEXT("Attack03_Air"):Cue.Clip == TEXT("Attack03_SwordCharge")
            ? (Layer.StartsWith(TEXT("A102")) ? TEXT("Attack04_Charge") :
                Layer.StartsWith(TEXT("A101")) ? TEXT("Attack03_Blade") : TEXT("Attack03_Air")) : SourceClip;
        const bool bOriginalBlade = UsesOvernightAttack02(Cue.Clip) && IsOvernightAttack02Layer(Layer);
        FString Path = bOriginalBlade
            ? FString::Printf(TEXT("/Game/OvernightPicture/Attack02Linear/MI_FromOriginal_%s.MI_FromOriginal_%s"), *Layer, *Layer)
            : LayerMaterialPath(bHeavyWheel ? FString(HeavyWheel) : Scope, Asset);
#if WITH_EDITOR
        if (Scope == TEXT("Attack03_SourceHeld") && !FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path)))
        {
            Path = FString::Printf(TEXT("/Game/LocalOnly/NanamiVfx/Attack03_SourceHeld/Native/%s.%s"), *Asset, *Asset);
        }
#endif
        UMaterialInterface* Material = bFlash ? Sword04FlashMaterial.Get() : nullptr;
        if (bReady)
        {
            Material = Cast<UMaterialInterface>(FSoftObjectPath(Path).ResolveObject());
        }
        // Keep the original frame and layer even if streaming is late or a path failed.
        if (!Material && !bFlash)
        {
#if !UE_BUILD_SHIPPING
            if (bTracing) ++SwitchFallbacks;
#endif
            Material = LoadObject<UMaterialInterface>(nullptr, *Path);
        }
        if (!Material)
        {
            UE_LOG(LogNanamiLocalVfx, Warning, TEXT("PGR_VFX_MISSING_MATERIAL %s"), *Path);
            Effect.Layers.Add(nullptr);
            continue;
        }
        auto* Part = NewObject<UProceduralMeshComponent>(GetOwner());
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCastShadow(false);
        const bool bAxeEdge = Cue.Clip.EndsWith(TEXT("_Ex")) &&
            (Layer.EndsWith(TEXT("_Saw")) || Layer.EndsWith(TEXT("_SawA")));
        Part->SetTranslucentSortPriority(bAxeEdge ? 70 + I : I);
        // The new clip already has the combined material and lightning draw order.
        if (const int32* Priority = bHeavyWheel ? nullptr : SourceQueues.Find(SourceClip + TEXT("|") + Layer))
        {
            Part->SetTranslucentSortPriority(*Priority);
        }
        const bool bLeapMask = Cue.Clip == LeapOut && Layer == TEXT("Leap31_Mask");
        if (bLeapMask || (Layer.EndsWith(TEXT("_Mask")) && !Layer.StartsWith(TEXT("L")) &&
            (Cue.Clip.EndsWith(TEXT("_ExImpact")) || Cue.Clip.StartsWith(TEXT("Attack43_")) || Cue.Clip.StartsWith(TEXT("Attack44_")) ||
             Cue.Clip.StartsWith(TEXT("Attack99_")) || Cue.Clip.StartsWith(TEXT("Attack48_")))))
        {
            Part->SetRenderInMainPass(false);
            Part->SetRenderInDepthPass(false);
            Part->SetRenderCustomDepth(true);
            Part->SetCustomDepthStencilValue(bLeapMask ? 128 : Cue.Clip == TEXT("Attack64_ExImpact") ? 6 : 1);
        }
        Part->SetWorldTransform(Effect.Origin);
        Part->SetMaterial(0, UMaterialInstanceDynamic::Create(Material, Part));
        Part->SetVisibility(false);
        GetOwner()->AddInstanceComponent(Part);
        Part->RegisterComponent();
        Effect.Layers.Add(Part);
        if (Bloom)
        {
            Bloom->Track(*Part, BloomLayerKey(SourceClip, Layer));
        }
        ++Loaded;
    }
    if (Cue.Clip == Sword04Charge || (Cue.Clip == Axe42Fuzi && !bHeavyWheel))
    {
        if (WeaponThunderMaterial)
        {
            auto* Arcs = NewObject<UProceduralMeshComponent>(GetOwner());
            Arcs->SetMobility(EComponentMobility::Movable);
            Arcs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Arcs->SetCastShadow(false);
            Arcs->SetWorldLocation(Effect.Origin.GetLocation());
            Arcs->SetMaterial(0, WeaponThunderMaterial);
            Arcs->SetVisibility(false);
            GetOwner()->AddInstanceComponent(Arcs);
            Arcs->RegisterComponent();
            if (Bloom) Bloom->Track(*Arcs, TEXT("XThunder"));
            const auto Source = Cue.Clip == Axe42Fuzi ? FNanamiWeaponThunder::ESource::Axe42 : FNanamiWeaponThunder::ESource::Sword04;
            Effect.Thunder = MakeShared<FNanamiWeaponThunder>(*Arcs, Source);
        }
        else
        {
            UE_LOG(LogNanamiLocalVfx, Warning, TEXT("PGR_VFX_MISSING_MATERIAL M_Sword04Thunder"));
        }
    }
    UE_LOG(LogNanamiLocalVfx, Display, TEXT("PGR_VFX_CUE %s %s t=%.3f anchor=%s pos=%s layers=%d/%d"),
        *Cue.Action.ToString(), *Cue.Clip, Cue.Seconds, *Cue.Anchor, *Effect.Origin.GetLocation().ToCompactString(), Loaded, Clip->Layers.Num());
#if !UE_BUILD_SHIPPING
    if (bTracing)
    {
        UE_LOG(LogNanamiLocalVfx, Display, TEXT("PGR_SWITCH clip=%s ready=%d geometryReads=%d materialLoads=%d startMs=%.4f"),
            *Cue.Clip, bReady, bReadNeeded, SwitchFallbacks, 1000. * (FPlatformTime::Seconds() - SwitchStart));
    }
#endif
    Active.Add(MoveTemp(Effect));
    if (Cue.bRequiresEnhancedAxe && Loaded > 0)
    {
        NanamiActionAudio::OnEnhancedAxeEffect(*GetOwner(), Cue.Action, Cue.Clip, MontageId);
    }
    // 仅在截图诊断中，将回归用例临时接管的 Pawn 设为镜头目标。
    if (APlayerController* Player = GetWorld()->GetFirstPlayerController())
    {
        FString ShotFolder;
        if (FParse::Value(FCommandLine::Get(), TEXT("PGRVfxShots="), ShotFolder) &&
            Player->GetPawn() == GetOwner() && Player->GetViewTarget() != GetOwner())
        {
            Player->SetViewTarget(GetOwner());
        }
    }
}

// 把快照的原始坐标、UV 及顶点色还原为 UE 三维可渲染网格。
void UNanamiLocalVfxComponent::ApplyFrame(FPlayback& Effect, int32 Frame) const
{
    const FClip& Clip = *Effect.Clip;
    if (!Clip.Offsets.IsValidIndex(Frame)) return;
    FMemoryReader Reader(Clip.Bytes);
    auto* ImpactBloom = IsAxeImpact(Effect.Cue.Clip) ? GetWorld()->GetSubsystem<UTrainingBloomSubsystem>() : nullptr;
    int32 Visible = 0;
    for (int32 L = 0; L < Clip.Layers.Num(); ++L)
    {
        UProceduralMeshComponent* Part = Effect.Layers[L].Get();
        if (!Part)
        {
            continue;
        }
        const FString& Layer = Clip.Layers[L];
        if (Effect.Cue.Clip == TEXT("Attack64_ExImpact"))
        {
            FString OmitLayers;
            if (FParse::Value(FCommandLine::Get(),TEXT("AxeOmitLayers="),OmitLayers) && OmitLayers.Contains(Layer))
            {
                Part->SetVisibility(false);
                continue;
            }
        }
        const int32 AxeLayer = Layer.StartsWith(TEXT("A6")) ? FCString::Atoi(*Layer.Mid(5, 2)) : INDEX_NONE;
        const bool bAxeFollowup = (Effect.Cue.Clip == TEXT("Attack62") && AxeLayer >= 8) ||
            (Effect.Cue.Clip == TEXT("Attack62_Ex") && AxeLayer >= 13);
        const bool bSecondImpact = (Effect.Cue.Clip == TEXT("Attack62_Impact") && AxeLayer >= 26) ||
            (Effect.Cue.Clip == TEXT("Attack62_ExImpact") && AxeLayer >= 40);
        // 同一招的两刀以各自的接触帧为准，不用同一个时移。
        const int32 LayerFrame = Frame + (bAxeFollowup ? 3 : bSecondImpact ? 4 : 0);
        if (!Clip.Offsets.IsValidIndex(LayerFrame))
        {
            Part->SetVisibility(false);
            continue;
        }
        const bool bWorld = Effect.Cue.Anchor == TEXT("World") || Effect.Cue.Clip == TEXT("Attack31_Weapon") ||
            Effect.Cue.Clip == TEXT("Attack62_Impact") || Effect.Cue.Clip.EndsWith(TEXT("_ExImpact"));
        // Only Move01 binds its launcher. Chong and Thunder02 are its local systems.
        if (Effect.Cue.Clip == TEXT("AttackDodgeMove1") && Effect.MontageId == PlannedMontageId &&
            (Layer.EndsWith(TEXT("_Chong")) || Layer.EndsWith(TEXT("_Thunder02"))))
        {
            Part->SetWorldTransform(GetOrigin(Effect.Cue));
        }
        if (Effect.Cue.bActionBound && !bWorld && Layer.StartsWith(TEXT("A1")) &&
            Effect.Cue.Clip != Sword04Charge && Effect.Cue.Clip != Axe42Fuzi && Effect.MontageId == PlannedMontageId)
        {
            Part->SetWorldTransform(GetOrigin(Effect.Cue));
        }
        if (bWorld && !Effect.Planted[L])
        {
            const int32 PlantFrame = WorldPlantFrame(Effect.Cue.Clip, Layer);
            const bool bContinueFighterAnchor = !Layer.StartsWith(TEXT("A6")) || Effect.MontageId == PlannedMontageId;
            if (bContinueFighterAnchor)
            {
                Part->SetWorldTransform(GetOrigin(Effect.Cue));
            }
            Effect.Planted[L] = LayerFrame >= PlantFrame;
            if (Effect.Planted[L] &&
                (Layer.EndsWith(TEXT("_An")) || Layer.EndsWith(TEXT("_DilieAn"))) &&
                Layer.StartsWith(TEXT("A6")))
            {
                const FVector Center = Part->GetComponentLocation();
                const FVector Blade = CharacterMesh->GetSocketLocation(WeaponAnchor);
                UE_LOG(LogNanamiLocalVfx, Display, TEXT("PGR_AXE_PLANT %s %s f=%d base=%s weapon=%s ground=%d yaw=%.1f"),
                    *Effect.Cue.Clip, *Layer, LayerFrame, *Center.ToCompactString(), *Blade.ToCompactString(),
                    Effect.Cue.Anchor == TEXT("Ground"), Part->GetComponentRotation().Yaw);
            }
        }
        int32 Sample = LayerFrame;
        if (Effect.Cue.Clip == TEXT("Attack22") && (Layer == TEXT("L08_Lei01") || Layer == TEXT("L09_Lei02")))
        {
            for (int32 F = Frame; F > Effect.LastFrame && F > Frame - 3; --F)
            {
                if (IsBoltPulse(Layer, F))
                {
                    Sample = F;
                    break;
                }
            }
        }
        const int32 Offset = Clip.Offsets[Sample][L];
        if (Offset == INDEX_NONE)
        {
            Part->SetVisibility(false);
            continue;
        }
        const bool bAxeFlash = Effect.Cue.Clip == TEXT("Attack99_Dilie") &&
            (Layer == TEXT("A106_L10_a") || Layer == TEXT("A106_L11_b"));
        const bool bExitFlash = Effect.Cue.Clip == YellowExit &&
            (Layer == TEXT("A112_L02_Baodian01") || Layer == TEXT("A112_L03_Baodian02") || Layer == TEXT("A112_L06_Wenli01"));
        if (bAxeFlash || bExitFlash)
        {
            // Undo the bake camera for single, view-aligned meshes at the source renderer pivot (cm).
            const auto* PC = GetWorld()->GetFirstPlayerController();
            const auto* Camera = PC ? PC->PlayerCameraManager.Get() : nullptr;
            if (Camera)
            {
                static const FQuat InverseBakeView = FVector(.8502932, -.3656261, -.3785750).Rotation().Quaternion().Inverse();
                const FVector Pivot = bExitFlash ? FVector(0., .52338, .20548) : FVector(118., 0., 38.1);
                const FQuat Facing = Camera->GetCameraRotation().Quaternion() * InverseBakeView;
                const FVector Scale = Effect.Origin.GetScale3D();
                const FVector Center = Effect.Origin.TransformPosition(Pivot);
                Part->SetWorldTransform(FTransform(Facing, Center - Facing.RotateVector(Scale * Pivot), Scale));
            }
        }
        if (ImpactBloom) ImpactBloom->SetSample(*Part, Sample);
        Reader.Seek(Offset);
        float CustomUV = 0;
        int32 Vertices = 0, Indices = 0;
        Reader << CustomUV << Vertices << Indices;
        if (Vertices <= 0 || Vertices > 500000 || Indices <= 0 || Indices > 1000000 || Indices % 3 ||
            Reader.Tell() + int64(Vertices) * 24 + int64(Indices) * 4 > Reader.TotalSize())
        {
            continue;
        }
        TArray<FVector> Positions, Normals;
        TArray<FVector2D> UV0, UV1, UV2, UV3;
        TArray<FLinearColor> Colors;
        TArray<int32> Triangles;
        Positions.Reserve(Vertices);
        UV0.Reserve(Vertices);
        UV1.Reserve(Vertices);
        Colors.Reserve(Vertices);
        for (int32 J = 0; J < Vertices; ++J)
        {
            float X, Y, Z, U, V;
            uint8 R, G, B, A;
            Reader << X << Y << Z << U << V << R << G << B << A;
            if (Effect.Cue.Clip == TEXT("Attack01") && Layer == TEXT("Qiliu"))
            {
                Y += .07f;
                Z -= 1.75f;
            }
            Positions.Emplace(Z * 100, X * 100, Y * 100);
            UV0.Emplace(U, V);
            UV1.Emplace(A / 255.f, CustomUV);
            Colors.Emplace(R / 255.f, G / 255.f, B / 255.f, A / 255.f);
        }
        if (Effect.bWorldFeedback && Layer.StartsWith(TEXT("FxMe1ArmorMd010091Death_GPU")))
            FaceDeathParticles(Effect.Origin, Positions);
        Triangles.SetNumUninitialized(Indices);
        bool bValid = true;
        for (int32& J : Triangles)
        {
            Reader << J;
            bValid &= Positions.IsValidIndex(J);
        }
        if (!bValid)
        {
            continue;
        }
        // Source particle Custom1.xy/zw drive the two independent UV offsets.
        if (Layer == TEXT("Leap31_Arc003") || Layer == TEXT("Leap31_Arc004") || Layer == TEXT("Leap31_Wenli04") ||
            Layer == TEXT("Leap32_Qiliu2A") || Layer == TEXT("Leap32_Wind2"))
        {
            const int64 UVsAt = Reader.Tell();
            Reader.Seek(Offset - sizeof(int32));
            int32 FrameBytes = 0;
            Reader << FrameBytes;
            if (UVsAt + int64(Vertices) * 16 != int64(Offset) + FrameBytes)
            {
                Part->SetVisibility(false);
                continue;
            }
            Reader.Seek(UVsAt);
            UV2.Reserve(Vertices);
            UV3.Reserve(Vertices);
            for (int32 J = 0; J < Vertices; ++J)
            {
                float X, Y, Z, W;
                Reader << X << Y << Z << W;
                UV2.Emplace(X, Y);
                UV3.Emplace(Z, W);
            }
        }
        // These tracks append source normals for displacement or rim shading.
        if (bAxeFlash || Layer == TEXT("A106_L53_Deep") ||
            Layer == TEXT("A116_L36_LeiSky02") || Layer == TEXT("A117_L52_LeiSky02") ||
            Layer == TEXT("A105_L03_Lei01") || Layer == TEXT("A105_L04_Lei02") || Layer == TEXT("A105_L05_SawA") ||
            Layer == TEXT("Leap31_Stones") || Layer == TEXT("A112_L10_Wenli01") ||
            Layer == TEXT("A112_L14_StonePose01") || Layer == TEXT("A112_L15_StonePose02") || Layer == TEXT("A112_L17_StoneLizi"))
        {
            const int64 NormalsAt = Reader.Tell();
            Reader.Seek(Offset - sizeof(int32));
            int32 FrameBytes = 0;
            Reader << FrameBytes;
            if (NormalsAt + int64(Vertices) * 12 != int64(Offset) + FrameBytes)
            {
                Part->SetVisibility(false);
                continue;
            }
            Reader.Seek(NormalsAt);
            Normals.Reserve(Vertices);
            for (int32 J = 0; J < Vertices; ++J)
            {
                float X, Y, Z;
                Reader << X << Y << Z;
                Normals.Emplace(Z, X, Y);
            }
        }
        if (Effect.Cue.Clip == TEXT("Attack11_Smoke") && Layer == TEXT("L05_StoneLizi"))
        {
            Normals.Init(FVector::ZeroVector, Vertices);
            for (int32 I = 0; I < Indices; I += 3)
            {
                const int32 A = Triangles[I], B = Triangles[I + 1], C = Triangles[I + 2];
                const FVector Normal = FVector::CrossProduct(Positions[B] - Positions[A], Positions[C] - Positions[A]);
                Normals[A] += Normal;
                Normals[B] += Normal;
                Normals[C] += Normal;
            }
            for (FVector& N : Normals)
            {
                N = N.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
            }
        }
        if (auto* Material = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0)))
        {
            if(Effect.Cue.Clip==TEXT("Attack03_SourceHeld")) {
                struct FCapture {TArray<FVector3f> N;TArray<FLinearColor> C;TArray<float> R;};static TMap<FString,FCapture> Loaded;
                const FString CapturePath = DataPath(TEXT("s03-held-")+Layer+TEXT(".bin"));
                if(!Loaded.Contains(CapturePath)){FCapture C;TArray<uint8> Bytes;if(FFileHelper::LoadFileToArray(Bytes,*CapturePath) && Bytes.Num()>=8){FMemoryReader M(Bytes);uint32 N,F;M<<N<<F;
                    if(N==(uint32)Vertices && F==120 && 8+int64(N)*12+int64(F)*20==Bytes.Num()){C.N.SetNum(N);C.C.SetNum(F);C.R.SetNum(F);for(auto& V:C.N){M<<V.X<<V.Y<<V.Z;}for(uint32 f=0;f<F;++f){auto& A=C.C[f];M<<A.R<<A.G<<A.B<<A.A<<C.R[f];}}}
                    Loaded.Add(CapturePath,MoveTemp(C));}
                auto& C=Loaded.FindChecked(CapturePath);const auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr;
                if(!PC || !PC->PlayerCameraManager || C.N.Num()!=Vertices || !C.R.IsValidIndex(Sample)){Part->SetVisibility(false);continue;}
                const FVector Cam=PC->PlayerCameraManager->GetCameraLocation();const auto Tf=Part->GetComponentTransform();
                if(Layer==TEXT("E3BladeMd010011L")){UV2.Reserve(Vertices);UV3.Reserve(Vertices);for(int v=0;v<Vertices;++v){const auto V=(Cam-Tf.TransformPosition(Positions[v]))*.01;const auto N=Tf.TransformVectorNoScale(FVector(C.N[v])).GetSafeNormal();UV1[v]=FVector2D(V.Y,V.Z);UV2.Emplace(V.X,N.X);UV3.Emplace(N.Y,N.Z);}}
                Material->SetVectorParameterValue(TEXT("OriginalTint"),C.C[Sample]);Material->SetScalarParameterValue(TEXT("OriginalRim"),C.R[Sample]);
            }
            else if (Effect.Cue.Clip == TEXT("FxJixianshanbi"))
            {
                // The original mesh animator drives ST, tint and brightness on every sampled frame.
                const int64 ChannelsAt = Reader.Tell();
                Reader.Seek(Offset - sizeof(int32));
                int32 BlockSize = 0;
                Reader << BlockSize;
                if (ChannelsAt + 12 * sizeof(float) != int64(Offset) + BlockSize)
                {
                    Part->SetVisibility(false);
                    continue;
                }
                Reader.Seek(ChannelsAt);
                SetMaterialFrame(*Material, Effect.Cue.Clip, Layer, Sample);
                for (const FName Key : {FName(TEXT("MainST")), FName(TEXT("MainTint")), FName(TEXT("Effects"))})
                {
                    FLinearColor Channel;
                    Reader << Channel.R << Channel.G << Channel.B << Channel.A;
                    Material->SetVectorParameterValue(Key, Channel);
                }
            }
            else SetMaterialFrame(*Material, Effect.Cue.Clip, Layer, Sample);
        }
        if (UsesOvernightAttack02(Effect.Cue.Clip) && IsOvernightAttack02Layer(Layer) && Layer.EndsWith(TEXT("_Star")))
        {
            const int64 NormalsAt = Reader.Tell();
            Reader.Seek(Offset - sizeof(int32));
            int32 FrameBytes = 0;
            Reader << FrameBytes;
            const int64 End = int64(Offset) + FrameBytes;
            auto* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
            if (!Player || NormalsAt + int64(Vertices) * 12 != End || End > Reader.TotalSize())
            {
                Part->SetVisibility(false);
                continue;
            }
            FVector View; FRotator Rot;
            Player->GetPlayerViewPoint(View, Rot);
            const FVector LocalEye = Part->GetComponentTransform().InverseTransformPosition(View);
            Reader.Seek(NormalsAt);
            UV2.Reserve(Vertices); UV3.Reserve(Vertices);
            for (int32 J=0; J<Vertices; ++J)
            {
                float NX, NY, NZ; Reader << NX << NY << NZ;
                const FVector N=FVector(NX,NY,NZ).GetSafeNormal();
                const FVector V=(LocalEye-Positions[J])*0.01;
                UV1[J]=FVector2D(V.Y,V.Z);
                UV2.Emplace(V.X,N.X); UV3.Emplace(N.Y,N.Z);
            }
        }
        if (UsesOvernightAttack02(Effect.Cue.Clip) && IsOvernightAttack02Layer(Layer))
        {
            if (auto* Material=Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0)))
            {
                Material->SetScalarParameterValue(TEXT("FxTime"), GetWorld()->GetTimeSeconds());
            }
        }
        Part->CreateMeshSection_LinearColor(0, Positions, Triangles, Normals, UV0, UV1, UV2, UV3, Colors, {}, false, false);
        Part->SetVisibility(true);
        ++Visible;
    }
    if (Visible > 0)
    {
        static const TMap<FString, int32> ShotFrames = {
            {TEXT("Attack01"), 10}, {TEXT("Attack02"), 29}, {TEXT("Attack03"), 20}, {TEXT("Attack04"), 53},
            {TEXT("Attack11"), 19}, {TEXT("Attack11_Smoke"), 12}, {TEXT("Attack12"), 7}, {TEXT("Attack12_Impact"), 26},
            {TEXT("Attack21"), 7}, {TEXT("Attack22"), 31}, {TEXT("Attack22_Weapon"), 22},
            {TEXT("Attack31"), 36}, {TEXT("Attack31_Weapon"), 20}, {TEXT("Attack32"), 4}, {TEXT("Attack32_Ci"), 10},
            {TEXT("Attack61"), 6}, {TEXT("Attack62"), 8}, {TEXT("Attack62_Impact"), 10},
            {TEXT("Attack63"), 28}, {TEXT("Attack64"), 5},
            {TEXT("Attack61_Ex"),6},{TEXT("Attack62_Ex"),6},{TEXT("Attack62_ExImpact"),10},
            {TEXT("Attack63_Ex"),28},{TEXT("Attack64_Ex"),5},{TEXT("Attack64_ExImpact"),10},
            {TEXT("AttackDodgeMove1"),4},{TEXT("AttackDodgeMove2"),4}};
        const int32* Target = ShotFrames.Find(Effect.Cue.Clip);
        if (Target && Frame >= *Target && Effect.LastFrame < *Target)
        {
            UE_LOG(LogNanamiLocalVfx, Display, TEXT("PGR_VFX_VISIBLE %s f=%d layers=%d"), *Effect.Cue.Clip, Frame, Visible);
            FString ShotFolder;
            if (FParse::Value(FCommandLine::Get(), TEXT("PGRVfxShots="), ShotFolder) && !ShotFolder.IsEmpty())
            {
                IFileManager::Get().MakeDirectory(*ShotFolder, true);
                FScreenshotRequest::RequestScreenshot(FPaths::Combine(ShotFolder, Effect.Cue.Clip + TEXT(".png")), false, false);
            }
        }
    }
    Effect.LastFrame = Frame;
}

// 销毁独立渲染件，不留下已被打断的跟武器层。
void UNanamiLocalVfxComponent::DestroyPlayback(FPlayback& Effect)
{
    if (Effect.SceneLight.IsValid()) Effect.SceneLight->DestroyComponent();
    if (Effect.Thunder) Effect.Thunder->Destroy();
    for (const auto& Layer : Effect.Layers)
    {
        if (auto* Part = Layer.Get())
        {
            Part->DestroyComponent();
        }
    }
}

void UNanamiLocalVfxComponent::UpdateSword04Charge(FPlayback& Fx, double PreviousAge) const
{
    const FTransform Sword = GetOrigin(Fx.Cue);
    if (PreviousAge < Sword04BurstDelay)
    {
        // Capture the birth pose even when a tick straddles the delay. The first
        // visible mesh in the bake arrives later than the burst itself.
        if (Fx.Age <= Sword04BurstDelay)
        {
            Fx.Origin = Sword;
        }
        else
        {
            Fx.Origin.BlendWith(Sword, (Sword04BurstDelay - PreviousAge) / (Fx.Age - PreviousAge));
        }
    }

    // The three view-aligned meshes were baked around the emitter with an identity camera.
    // Their center is fixed in world space. Only their orientation follows the view.
    const auto* PC = GetWorld()->GetFirstPlayerController();
    const auto* Camera = PC ? PC->PlayerCameraManager.Get() : nullptr;
    if (Fx.Thunder && Camera)
    {
        Fx.Thunder->Tick(Sword, Camera->GetCameraLocation(), Fx.Age, float(Fx.Age - PreviousAge));
    }
    const FVector Center = Fx.Origin.TransformPosition(FVector(Sword04FlashOffsetCm, 0, 0));
    const FTransform Flash(Camera ? Camera->GetCameraRotation().Quaternion() : FQuat::Identity,
        Center, Fx.Origin.GetScale3D());
    for (int32 L = 0; L < Fx.Layers.Num(); ++L)
    {
        if (auto* Part = Fx.Layers[L].Get())
        {
            const FString& Layer = Fx.Clip->Layers[L];
            if (Layer == TEXT("A102_L00_Lei"))
            {
                Part->SetWorldTransform(Sword);
            }
            else if (Layer == TEXT("A102_L04_Lizi01Trail"))
            {
                Part->SetWorldTransform(Fx.Origin);
            }
            else
            {
                Part->SetWorldTransform(Flash);
            }
        }
    }
}

void UNanamiLocalVfxComponent::UpdateAxe42(FPlayback& Fx, float DeltaSeconds) const
{
    const FTransform Weapon = GetOrigin(Fx.Cue);
    const auto* PC = GetWorld()->GetFirstPlayerController();
    const auto* Camera = PC ? PC->PlayerCameraManager.Get() : nullptr;
    if (Fx.Thunder && Camera)
    {
        Fx.Thunder->Tick(Weapon, Camera->GetCameraLocation(), Fx.Age, DeltaSeconds);
    }

    // Attack42 uses the render view in its glint material, including the Exb view extension.
    // Keep the vertices in weapon space to avoid applying the camera rotation twice.
    if (Fx.Cue.Action == TEXT("Attack42"))
    {
        for (const auto& Part : Fx.Layers)
        {
            if (Part.IsValid()) Part->SetWorldTransform(Weapon);
        }
        return;
    }

    // Atk42Fuzi/DG01 is at local Z -1.071 m. Only GlowA/B use View
    // alignment. Cancel the bake camera in their local frame at that pivot.
    const FVector& Pivot = Axe42Pivot;
    static const FQuat InverseBakeView = FVector(.8502932, -.3656261, -.3785750).Rotation().Quaternion().Inverse();
    const FQuat Facing = Camera ? Camera->GetCameraRotation().Quaternion() * InverseBakeView : Weapon.GetRotation();
    const FVector Scale = Weapon.GetScale3D();
    const FTransform Glow(Facing, Weapon.TransformPosition(Pivot) - Facing.RotateVector(Scale * Pivot), Scale);
    for (int32 Index = 0; Index < Fx.Layers.Num(); ++Index)
    {
        if (auto* Part = Fx.Layers[Index].Get())
        {
            const FString& Layer = Fx.Clip->Layers[Index];
            const bool bGlow = Layer == TEXT("A105_L08_GlowA") || Layer == TEXT("A105_L09_GlowB");
            Part->SetWorldTransform(bGlow ? Glow : Weapon);
        }
    }
}

// 动作中断只撤销未触发事件和跟随层，落地残影按自己的时间自然退场。
// Spawn only on the confirmed gameplay event. A new field replaces both
// variants. It stays on the floor through montage changes and movement.
void UNanamiLocalVfxComponent::SyncUltimateField()
{
    for (int32 I = Active.Num() - 1; I >= 0; --I)
    {
        if (Active[I].Cue.Clip != StarField) continue;
        DestroyPlayback(Active[I]);
        Active.RemoveAtSwap(I);
    }
    if (!FieldSource.IsValid() || !FieldSource->HasUltimateField() || !CharacterMesh.IsValid()) return;
    FCue Cue;
    Cue.Clip = StarField;
    Cue.Anchor = TEXT("Ground");
    StartCue(Cue, INDEX_NONE, 0.);
    SetComponentTickEnabled(true);
}

void UNanamiLocalVfxComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    const bool bCloseUp = FieldSource.IsValid() && FieldSource->IsInUltimateCloseUp();
    UAnimInstance* Anim = PlannedAnim.Get();
    const FAnimMontageInstance* Current = Anim ? Anim->GetMontageInstanceForID(PlannedMontageId) : nullptr;
    const bool bLive = Current && Current->IsActive();
    const bool bEnteringYellowExit = bLive && !bYellowHoldExitSeen && Motion.IsValid() &&
        !Motion->GetExitSection().IsNone() && Motion->GetCurrentActionSection() == Motion->GetExitSection();
    if (SwordTrailMontage != INDEX_NONE)
    {
        if (bLive && Current->GetInstanceID() == SwordTrailMontage)
        {
            TickSwordTrail(Current->GetPosition() - PlannedSectionStart);
        }
        else
        {
            ResetSwordTrail();
        }
    }
    for (int32 I = Active.Num() - 1; I >= 0; --I)
    {
        FPlayback& Fx = Active[I];
        if (Fx.CancelBefore > 0.f)
        {
            if (!bLive || Fx.MontageId != PlannedMontageId)
            {
                DestroyPlayback(Fx);
                Active.RemoveAtSwap(I);
                continue;
            }
            if (Current->GetPosition() - PlannedSectionStart >= Fx.CancelBefore)
                Fx.CancelBefore = 0.f;
        }
        const double PreviousAge = Fx.Age;
        if (Fx.FocusStart >= 0.)
        {
            Fx.Age = FMath::Max(0., GetWorld()->GetTimeSeconds() - Fx.FocusStart);
            // Bian00 is an entrance only. Repeat the stable Bian01/glow interval.
            if (Fx.bFocusLoop && Fx.Age >= 2.) Fx.Age = 1. + FMath::Fmod(Fx.Age, 1.);
        }
        else if (Fx.Cue.Clip == StarField && FieldSource.IsValid())
            Fx.Age = GetWorld()->GetTimeSeconds() - FieldSource->GetFieldStart();
        else if (bLive && Fx.MontageId == PlannedMontageId && Fx.Cue.bActionBound &&
            (Fx.Cue.Action == TEXT("Attack51") || Fx.Cue.Action == TEXT("Attack52")))
        {
            // Keep attached layers on the pose clock through pauses and hit stop.
            // The two world-space bursts continue independently after the cast.
            Fx.Age = FMath::Max(0.f, Current->GetPosition() - PlannedSectionStart - Fx.Cue.Seconds + .00001f);
        }
        else
            Fx.Age += DeltaTime;
        const int32 Frame = FMath::FloorToInt(Fx.Age * 60.0 + 1e-5);
        const bool bWindowEnded = Fx.Cue.EndSeconds > 0 && bLive &&
            Current->GetPosition() - PlannedSectionStart >= Fx.Cue.EndSeconds;
        // Skills 130831/130834 bind Atk44 and Atk44Dilie to the skill. Attack48 shares
        // their UE montage, so retiring them on montage end alone leaks the gold burst.
        const bool bHoldEnded = bEnteringYellowExit && Fx.Cue.Action == TEXT("YellowHold") &&
            Fx.Cue.Clip.StartsWith(TEXT("Attack44_"));
        if (bHoldEnded || !Fx.Clip->Offsets.IsValidIndex(Frame) || (Fx.Cue.bActionBound &&
            (!bLive || Fx.MontageId != PlannedMontageId || bWindowEnded)))
        {
            DestroyPlayback(Fx);
            Active.RemoveAtSwap(I);
            continue;
        }
        if (Fx.Cue.Clip == Sword04Charge)
        {
            UpdateSword04Charge(Fx, PreviousAge);
        }
        else if (Fx.Cue.Clip == Axe42Fuzi)
        {
            UpdateAxe42(Fx, DeltaTime);
        }
        else if ((Fx.Cue.Anchor == TEXT("Weapon") && Fx.Cue.Clip != TEXT("Attack31_Weapon")) || Fx.Cue.Anchor == TEXT("Root") || Fx.Cue.Anchor == TEXT("Sword03Shield") || Fx.Cue.Anchor == TEXT("Sword03Blade") || IsWeaponCase(Fx.Cue.Anchor))
        {
            const FTransform T = GetOrigin(Fx.Cue);
            for (const auto& Part : Fx.Layers)
            {
                if (Part.IsValid())
                {
                    Part->SetWorldTransform(T);
                }
            }
        }
        if (Fx.Cue.Clip == TEXT("Attack03_SwordCharge") && Frame != Fx.LastFrame && Frame % 5 == 0)
        {
            const FTransform T = GetOrigin(Fx.Cue);
            UE_LOG(LogNanamiLocalVfx, Display, TEXT("PGR_SWORD03_BLADE_CHARGE f=%d center=%s axis=%s"),Frame,
                *T.GetLocation().ToCompactString(), *T.GetRotation().GetAxisX().ToCompactString());
        }
        if (Fx.Cue.Clip == TEXT("Attack03_ShieldGlow") && Frame != Fx.LastFrame && Frame % 6 == 0 && CharacterMesh.IsValid())
        {
            const FTransform Halo = GetOrigin(Fx.Cue);
            const FTransform Shield = CharacterMesh->GetSocketTransform(TEXT("Aegis_WeaponCenter"));
            const FVector C = Halo.GetLocation();
            const FVector P = CharacterMesh->GetSocketLocation(TEXT("Aegis_WeaponBone2"));
            const FVector B = CharacterMesh->GetSocketLocation(WeaponAnchor);
            UE_LOG(LogNanamiLocalVfx, Display, TEXT("PGR_SWORD03_SHIELD_POSE f=%d center=%s shield=%s grip=%s distance=%.1f faceAlignment=%.4f sx=%s sy=%s sz=%s"), Frame,
                *C.ToCompactString(), *P.ToCompactString(), *B.ToCompactString(), FVector::Dist(C, B),
                FVector::DotProduct(Halo.GetRotation().GetAxisZ(), Shield.GetRotation().GetAxisZ()),
                *Shield.GetRotation().GetAxisX().ToCompactString(), *Shield.GetRotation().GetAxisY().ToCompactString(),
                *Shield.GetRotation().GetAxisZ().ToCompactString());
        }
        if (Fx.bWorldFeedback && (Frame != Fx.LastFrame || Fx.bSuppressed != bCloseUp))
            UpdateFeedback(Fx, bCloseUp);
        if (Frame != Fx.LastFrame) ApplyFrame(Fx, Frame);
    }
    if (!bLive)
    {
        Pending.Reset();
    }
    else
    {
        const float Seconds = Current->GetPosition() - PlannedSectionStart;
        if (bEnteringYellowExit)
        {
            bYellowHoldExitSeen = true;
            Pending.Reset();
            for (const FCue& Cue : Cues)
            {
                if (Cue.Action == TEXT("YellowHoldExit"))
                {
                    StartCue(Cue, PlannedMontageId, 0.f);
                }
            }
        }
        for (int32 I = 0; I < Pending.Num();)
        {
            const FCue& Cue = Pending[I];
            const bool bUltimate = Cue.Action == TEXT("Attack51") || Cue.Action == TEXT("Attack52");
            const float Elapsed = Seconds - Cue.Seconds + (bUltimate ? .00001f : 0.f);
            if (Elapsed < 0.f)
            {
                ++I;
                continue;
            }
            if (Cue.bRequiresEnhancedAxe)
            {
                const auto* Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
                const auto* Form = GetOwner()->FindComponentByClass<UNanamiFormComponent>();
                if (!Combat || !Form || Combat->GetActiveActionId() != Cue.Action ||
                    !Form->IsEnhancedAxeAction(Combat->GetActiveInstanceId()))
                {
                    Pending.RemoveAt(I);
                    continue;
                }
            }
            if (Cue.EndSeconds > 0 && Seconds >= Cue.EndSeconds)
            {
                Pending.RemoveAt(I);
                continue;
            }
            StartCue(Cue, PlannedMontageId, bUltimate && Cue.bActionBound ? Elapsed : FMath::Min(Elapsed, 1.f / 30.f));
            if (!Active.IsEmpty() && Active.Last().LastFrame == INDEX_NONE)
            {
                ApplyFrame(Active.Last(), FMath::FloorToInt(Active.Last().Age * 60.0));
            }
            Pending.RemoveAt(I);
        }
    }
    if (Active.IsEmpty() && Pending.IsEmpty() && SwordTrailMontage == INDEX_NONE)
    {
        SetComponentTickEnabled(false);
    }
}
