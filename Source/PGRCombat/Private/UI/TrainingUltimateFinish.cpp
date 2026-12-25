#include "UI/TrainingHUD.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace
{
    // CPD 0..7 are the face axes. Index 12 belongs to the equipped shield.
    constexpr int32 ShieldChargeIndex = 12;
    constexpr int32 CloseUpBloomIndex = 13;
    constexpr int32 SwordFillIndex = 14;
}

void ATrainingHUD::LoadOriginalUltimateFinish()
{
    if (auto* Base = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Characters/Nanami/Startrail/VFX/UltimateWeapon/M_FxR5YongyechaoM110129.M_FxR5YongyechaoM110129")))
    {
        BladeLight = UMaterialInstanceDynamic::Create(Base, this);
    }
    TArray<FString> Lines;
    const FString Path = FPaths::Combine(UltimateScreenDirectory(), TEXT("OriginalColorOutline.tsv"));
    if (!FFileHelper::LoadFileToStringArray(Lines, *Path)) return;
    for (const FString& Line : Lines)
    {
        TArray<FString> P;
        if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) continue;
        Line.ParseIntoArray(P, TEXT("\t"), false);
        if (P.Num() != 13 || (P[0] != TEXT("Color") && P[0] != TEXT("Outline"))) continue;
        const FName Action(*P[1]);
        const float Start = FCString::Atof(*P[2]), End = FCString::Atof(*P[3]);
        if (!(End > Start) || (Action != TEXT("Attack51") && Action != TEXT("Attack52"))) continue;
        FUltimateFinishClip* Clip = UltimateFinishClips.FindByPredicate([&](const FUltimateFinishClip& C){ return C.Action == Action && C.Source == P[5] && C.Start == Start; });
        if (!Clip)
        {
            Clip = &UltimateFinishClips.AddDefaulted_GetRef();
            Clip->Action = Action; Clip->Start = Start; Clip->End = End;
            Clip->bOutline = P[0] == TEXT("Outline"); Clip->Source = P[5]; Clip->Order = FCString::Atoi(*P[12]);
        }
        if (FCString::Atoi(*P[4]) != Clip->Samples.Num()) continue;
        FUltimateFinishSample& S = Clip->Samples.AddDefaulted_GetRef();
        S.Color = FLinearColor(FCString::Atof(*P[6]), FCString::Atof(*P[7]), FCString::Atof(*P[8]), FCString::Atof(*P[9]));
        S.Width = FCString::Atof(*P[10]); S.Brightness = FCString::Atof(*P[11]);
    }
    UE_LOG(LogTemp, Display, TEXT("PGR_ULT_FINISH loaded=%d"), UltimateFinishClips.Num());
}
void ATrainingHUD::RestoreOriginalUltimateOutline()
{
    if (USkeletalMeshComponent* Mesh = UltimateOutlineMesh.Get())
    {
        int32 Restored=0;
        for (int32 I=0; I<UltimateOutlineMIDs.Num(); ++I)
        {
            if (UltimateOutlineMIDs[I] && Mesh->GetOverlayMaterial(true, I)==UltimateOutlineMIDs[I])
            {
                Mesh->SetOverlayMaterial(SavedOutlineOverlays[I], true, I);
                ++Restored;
            }
        }
        UE_LOG(LogTemp, Display, TEXT("PGR_ULT_FINISH restored outline slots=%d"), Restored);
    }
    UltimateOutlineMesh.Reset(); UltimateOutlineMIDs.Reset(); SavedOutlineOverlays.Reset(); UltimateNormalOutlineWidths.Reset(); ActiveUltimateOutline.Reset();
}
void ATrainingHUD::RestoreUltimateBlade()
{
    if (auto* Mesh = BladeMesh.Get())
    {
        Mesh->SetCustomPrimitiveDataFloat(ShieldChargeIndex, 0.f);
        for (const auto& Prior : SavedBladeOverlays)
        {
            if (Mesh->GetOverlayMaterial(true, Prior.Key) == BladeLight)
                Mesh->SetOverlayMaterial(Prior.Value, true, Prior.Key);
        }
    }
    UE_LOG(LogTemp, Verbose, TEXT("PGR_ULT_BLADE restored slots=%d"), SavedBladeOverlays.Num());
    SavedBladeOverlays.Reset();
    BladeMesh.Reset();
}

void ATrainingHUD::UpdateUltimateBlade(FName Action, float Time, USkeletalMeshComponent* Mesh)
{
    // 13083705, FxR5YongyechaoAtk5101MA. The common 5102MA binder is disabled.
    constexpr float Start = 36.f / 20.f;
    constexpr float FadeIn = 2.f;
    constexpr float Hold = .5f;
    const float Age = Time - Start;
    const bool bShow = Mesh && BladeLight && Action == TEXT("Attack51") && Age >= 0.f && Age < FadeIn + Hold;
    if ((!bShow || BladeMesh.Get() != Mesh) && !SavedBladeOverlays.IsEmpty()) RestoreUltimateBlade();
    if (!bShow) return;

    if (BladeMesh.Get() != Mesh)
    {
        BladeMesh = Mesh;
        const auto Prior = Mesh->GetComponentMaterialSlotsOverlayMaterial();
        // WeaponCase1 is split into two material slots in SK_NanamiEquipped.
        for (const FName Slot : {FName(TEXT("E3BladeMd010011P01")), FName(TEXT("E3BladeMd010011P01_001"))})
        {
            const int32 I = Mesh->GetMaterialIndex(Slot);
            if (I == INDEX_NONE) continue;
            SavedBladeOverlays.Add(I, Prior.IsValidIndex(I) ? Prior[I] : nullptr);
            Mesh->SetOverlayMaterial(BladeLight, true, I);
        }
        UE_LOG(LogTemp, Verbose, TEXT("PGR_ULT_BLADE 13083705 start=%.4f slots=%d"), Time, SavedBladeOverlays.Num());
    }

    // Visual approximation for the two bright stars and the rim of the powered
    // shield. Only follow the active Attack51 weapon clip, never the camera.
    static const bool bDisableShield = FParse::Param(FCommandLine::Get(), TEXT("PGRNoChargedShield"));
    if (!bDisableShield && !SavedBladeOverlays.IsEmpty())
    {
        const float Charge = FMath::SmoothStep(0.f, .20f, Age)
            * (1.f - FMath::SmoothStep(FadeIn, FadeIn + Hold, Age));
        Mesh->SetCustomPrimitiveDataFloat(ShieldChargeIndex, Charge);
    }

    // Unity _MaskTex_ST.w. Key slopes are per normalized second. CubicInterp
    // takes tangents in the segment's local parameter, so scale by its span.
    const float U = FMath::Min(Age / FadeIn, 1.f);
    constexpr float Knot = .3419073f;
    const float Offset = U < Knot
        ? FMath::CubicInterp(-1.606134f, 4.4237447f * Knot, -.09362352f, 3.0381157f * Knot, U / Knot)
        : FMath::CubicInterp(-.09362352f, 3.0381157f * (1.f - Knot), .99386597f,
            1.6524867f * (1.f - Knot), (U - Knot) / (1.f - Knot));
    BladeLight->SetScalarParameterValue(TEXT("MaskOffsetW"), Offset);
}

void ATrainingHUD::UpdateHeadLighting(USkeletalMeshComponent* Mesh, float Reduction, float SwordFill)
{
    const bool bActive = Reduction > 0.f || SwordFill > 0.f;
    if (USkeletalMeshComponent* Previous = HeadLightingMesh.Get())
    {
        if (Previous != Mesh || !bActive)
        {
            Previous->SetCustomPrimitiveDataFloat(CloseUpBloomIndex, 0.f);
            Previous->SetCustomPrimitiveDataFloat(SwordFillIndex, 0.f);
            HeadLightingMesh.Reset();
        }
    }
    if (Mesh && bActive)
    {
        HeadLightingMesh = Mesh;
        Mesh->SetCustomPrimitiveDataFloat(CloseUpBloomIndex, Reduction);
        Mesh->SetCustomPrimitiveDataFloat(SwordFillIndex, SwordFill);
    }
}

void ATrainingHUD::UpdateOriginalUltimateFinish(FName Action, float Time, USkeletalMeshComponent* Mesh)
{
    if (FParse::Param(FCommandLine::Get(), TEXT("PGRDisableOriginalUltimateFinish"))) return;
    UpdateUltimateBlade(Action, Time, Mesh);
    // The Attack52 head atlas already contributes a bright foreground halo.
    // Fade only the underlying head materials over the close-up. Timings and
    // reduction are a visual fit; the source has no confirmed scalar for this.
    static const bool bFullHeadBloom = FParse::Param(FCommandLine::Get(), TEXT("PGRFullHeadBloom"));
    const float HeadReduction = !bFullHeadBloom && Action == TEXT("Attack52")
        ? .9f * FMath::SmoothStep(.80f, 1.04f, Time) * (1.f - FMath::SmoothStep(1.78f, 2.f, Time))
        : 0.f;
    // Visual fit for the Attack51 cut to the face. Only the hair and skin
    // materials read this factor. Their highlight terms and Exb weights stay intact.
    static const bool bDisableFill = FParse::Param(FCommandLine::Get(), TEXT("PGRNoSwordFill"));
    const float SwordFill = !bDisableFill && Action == TEXT("Attack51")
        ? FMath::SmoothStep(3.68f, 3.84f, Time) * (1.f - FMath::SmoothStep(4.22f, 4.40f, Time))
        : 0.f;
    UpdateHeadLighting(Mesh, HeadReduction, SwordFill);
    if (!UltimateColorVolume && GetWorld() && !UltimateFinishClips.IsEmpty())
    {
        if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Characters/Nanami/Startrail/VFX/UltimateScreen/M_OriginalUltimateColor.M_OriginalUltimateColor")))
        {
#if WITH_EDITOR
            Base->EnsureIsComplete();
#endif
            UltimateColorVolume = GetWorld()->SpawnActor<APostProcessVolume>();
            if (UltimateColorVolume)
            {
                UltimateColorVolume->bUnbound = true; UltimateColorVolume->Priority = 9999.f; UltimateColorVolume->BlendWeight = 0.f;
                UltimateColorMID = UMaterialInstanceDynamic::Create(Base, this);
                FWeightedBlendable Blend;
                Blend.Object = UltimateColorMID; Blend.Weight = 1.f;
                UltimateColorVolume->Settings.WeightedBlendables.Array.Add(Blend);
            }
        }
    }
    const FUltimateFinishClip* Color = nullptr;
    const FUltimateFinishClip* Outline = nullptr;
    for (const FUltimateFinishClip& Clip : UltimateFinishClips)
    {
        if (Clip.Action != Action || Time < Clip.Start || Time >= Clip.End || Clip.Samples.Num()<2) continue;
        const FUltimateFinishClip*& Pick = Clip.bOutline ? Outline : Color;
        if (!Pick || Clip.Order>Pick->Order) Pick = &Clip;
    }
    auto At = [Time](const FUltimateFinishClip* Clip)
    {
        float F = FMath::Clamp((Time-Clip->Start)/(Clip->End-Clip->Start),0.f,1.f)*(Clip->Samples.Num()-1);
        int32 I = FMath::FloorToInt(F), J = FMath::Min(I+1,Clip->Samples.Num()-1);
        const auto& A=Clip->Samples[I]; const auto& B=Clip->Samples[J];
        return FUltimateFinishSample{FMath::Lerp(A.Color,B.Color,F-I), FMath::Lerp(A.Width,B.Width,F-I), FMath::Lerp(A.Brightness,B.Brightness,F-I)};
    };
    if (UltimateColorVolume && UltimateColorMID)
    {
        UltimateColorVolume->BlendWeight = Color ? 1.f : 0.f;
        if (Color) UltimateColorMID->SetVectorParameterValue(TEXT("OriginalTint"), At(Color).Color);
        if (Color && ActiveUltimateColor != Color->Source)
        {
            ActiveUltimateColor = Color->Source;
            UE_LOG(LogTemp, Display, TEXT("PGR_ULT_FINISH Color %s t=%.3f %s"), *Action.ToString(),Time,*Color->Source);
        }
        if (!Color) ActiveUltimateColor.Reset();
    }
    if (!Outline || !Mesh)
    {
        if (UltimateOutlineMesh.IsValid()) RestoreOriginalUltimateOutline();
        return;
    }
    if (UltimateOutlineMesh.Get() != Mesh || ActiveUltimateOutline != Outline->Source)
    {
        RestoreOriginalUltimateOutline();
        UltimateOutlineMesh=Mesh; ActiveUltimateOutline=Outline->Source;
        const auto Prior=Mesh->GetComponentMaterialSlotsOverlayMaterial();
        const int32 Count=Mesh->GetNumMaterials();
        UltimateOutlineMIDs.SetNumZeroed(Count); SavedOutlineOverlays.SetNumZeroed(Count); UltimateNormalOutlineWidths.SetNumZeroed(Count);
        int32 Used=0;
        for (int32 I=0; I<Count; ++I)
        {
            UMaterialInterface* Overlay=Mesh->GetOverlayMaterial(true,I);
            FLinearColor V;
            if (!Overlay || !Overlay->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Width_Distance_ZPush_ZOffset")),V)) continue;
            SavedOutlineOverlays[I]=Prior.IsValidIndex(I)?Prior[I].Get():nullptr;
            UltimateNormalOutlineWidths[I]=V;
            UltimateOutlineMIDs[I]=UMaterialInstanceDynamic::Create(Overlay,this);
            Mesh->SetOverlayMaterial(UltimateOutlineMIDs[I],true,I);
            ++Used;
        }
        UE_LOG(LogTemp, Display, TEXT("PGR_ULT_FINISH Outline %s t=%.3f slots=%d %s"), *Action.ToString(),Time,Used,*Outline->Source);
    }
    const FUltimateFinishSample S=At(Outline);
    for (int32 I=0; I<UltimateOutlineMIDs.Num(); ++I)
    {
        UMaterialInstanceDynamic* M=UltimateOutlineMIDs[I];
        if (!M) continue;
        FLinearColor V=UltimateNormalOutlineWidths[I];
        V.R*=S.Width;
        M->SetVectorParameterValue(TEXT("Width_Distance_ZPush_ZOffset"), V);
        FLinearColor Gold=S.Color; const float ToneScale=1.f/(1.f+.75f*S.Brightness); Gold.R*=ToneScale; Gold.G*=ToneScale; Gold.B*=ToneScale;
        for (const FName N : {FName(TEXT("Ink1")),FName(TEXT("Ink2")),FName(TEXT("Ink3")),FName(TEXT("Ink4")),FName(TEXT("Ink5"))})
            M->SetVectorParameterValue(N,Gold);
        M->SetScalarParameterValue(TEXT("InkBrightness"),S.Brightness);
    }
}
