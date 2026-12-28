#include "UI/TrainingHUD.h"

#include "Blueprint/UserWidget.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CanvasItem.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Character.h"
#include "Async/ParallelFor.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "GameFramework/PlayerController.h"

// 使用拥有该 HUD 的本地玩家创建界面，鼠标输入继续传给游戏视口。
void ATrainingHUD::BeginPlay()
{
    Super::BeginPlay();
    APlayerController* Player = GetOwningPlayerController();
    if (Player && Player->IsLocalPlayerController() && AbilityWidgetClass)
    {
        AbilityWidget = CreateWidget<UUserWidget>(Player, AbilityWidgetClass);
        LoadCombatScreen();
        if (!FParse::Param(FCommandLine::Get(), TEXT("PGRDisableUltimateScreen")))
        {
            LoadUltimateScreenClips();
            LoadOriginalRadials();
            LoadOriginalUltimateFinish();
            UpdateOriginalUltimateFinish(NAME_None, 0.f, nullptr);
            SetOriginalRadial(NAME_None, 0.f);
            if (!UltimateScreenTextures.IsEmpty()) SetUltimateSpeedBackground(nullptr, nullptr, FLinearColor::Transparent);
        }
        if (AbilityWidget)
        {
            AbilityWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            AbilityWidget->AddToPlayerScreen();
        }
    }
}

// 移除本 HUD 创建的控件，避免跨关卡或重建后重复叠加。
void ATrainingHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ClearUltimateSpeedBackground();
    UpdateHeadLighting();
    if (UltimateSpeedVolume) UltimateSpeedVolume->Destroy();
    if (CombatScreenVolume) CombatScreenVolume->Destroy();
    if (OriginalRadialVolume) OriginalRadialVolume->Destroy();
    RestoreUltimateBlade();
    RestoreOriginalUltimateOutline();
    if (UltimateColorVolume) UltimateColorVolume->Destroy();
    if (AbilityWidget)
    {
        AbilityWidget->RemoveFromParent();
        AbilityWidget = nullptr;
    }
    Super::EndPlay(EndPlayReason);
}

FString ATrainingHUD::UltimateScreenDirectory()
{
    const FString Directory = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Characters/Nanami/Startrail/VFX/Data/UltimateScreen"));
#if WITH_EDITOR
    // Existing local screen captures can remain in their original directory.
    if (!FPaths::DirectoryExists(Directory))
        return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("LocalOnly/NanamiVfx/Data/UltimateScreen"));
#endif
    return Directory;
}

namespace
{
    constexpr int32 ScreenGrid = 4;
    constexpr int32 FramesPerAtlas = ScreenGrid * ScreenGrid;

    // Decode once, on the existing atlas load path. The captured flare is
    // premultiplied but also has additive light in pixels with almost no alpha.
    // In the SDR canvas this clips against bright skin. Use its green channel
    // for coverage, preserving the warmer red fringe and the blue-white peaks.
    UTexture2D* LoadAxeEyeAtlas(const FString& Path, int32 Page)
    {
        FImage Image;
        if (!FImageUtils::LoadImage(*Path, Image)) return nullptr;
        if (Image.Format != ERawImageFormat::BGRA8 || Image.GammaSpace != EGammaSpace::sRGB
            || Image.SizeX % ScreenGrid || Image.SizeY % ScreenGrid)
        {
            UE_LOG(LogTemp, Warning, TEXT("Unexpected eye atlas format %s"), *Path);
            return FImageUtils::CreateTexture2DFromImage(Image);
        }

        const double Begin = FPlatformTime::Seconds();
        const int32 Width = Image.SizeX / ScreenGrid;
        const int32 Height = Image.SizeY / ScreenGrid;
        FColor* Pixels = Image.AsBGRA8().GetData();
        ParallelFor(Image.SizeY, [&](int32 Y)
        {
            FColor* Row = Pixels + Y * Image.SizeX;
            for (int32 AtlasColumn = 0; AtlasColumn < ScreenGrid; ++AtlasColumn)
            {
                const int32 Cell = Page * FramesPerAtlas + (Y / Height) * ScreenGrid + AtlasColumn;
                // Fit the rise of the 60 Hz capture. Fade both premultiplied
                // colour and coverage so the first frames cannot darken the eye.
                // The continuous streak builds before the local glow. Measure
                // its extent in the captured scanline, independently per tile.
                int32 Sum = 0;
                constexpr int32 Step = 8;
                for (int32 X = 0; X < Width; X += Step)
                    Sum += Row[AtlasColumn * Width + X].G;
                const float Mean = float(Sum) / FMath::DivideAndRoundUp(Width, Step);
                const float Streak = FMath::SmoothStep(12.f, 46.f, Mean);
                const float Age = float(Cell);
                const float Fade = FMath::Lerp(FMath::SmoothStep(2.3f, 7.f, Age),
                    FMath::SmoothStep(0.f, 3.5f, Age), Streak)
                    * (1.f - .45f * FMath::SmoothStep(11.5f, 17.5f, Age));
                const auto Encode = [Fade](float Value)
                {
                    return uint8(FMath::RoundToInt(255.f * Fade * FMath::Clamp(Value, 0.f, 1.f)));
                };
                for (int32 X = AtlasColumn * Width; X < (AtlasColumn + 1) * Width; ++X)
                {
                    FColor& P = Row[X];
                    if (P == FColor::Transparent) continue;
                    const float G = P.G / 255.f;
                    const float T = FMath::Square(1.f - G);
                    const float Cover = 1.f - T * T * FMath::Lerp(1.f, T, Streak);
                    P = FColor(Encode(.98f * Cover + .60f * (P.R / 255.f - G)),
                        Encode(.905f * Cover + .054f * G), Encode(.698f * Cover + .27f * (P.B / 255.f)),
                        Encode(FMath::Max(P.A / 255.f, .93f * Cover)));
                }
            }
        });
        UE_LOG(LogTemp, Verbose, TEXT("Axe eye atlas %d conversion %.3f ms"), Page, (FPlatformTime::Seconds() - Begin) * 1000.);
        return FImageUtils::CreateTexture2DFromImage(Image);
    }

    bool UseAxeSourceCut()
    {
        static const bool bEnabled = !FParse::Param(FCommandLine::Get(), TEXT("PGRFlatAxeCut"));
        return bEnabled;
    }

    // Local source clock alignment in 30 Hz samples. Leave gameplay, the
    // camera, the eye flash and the following cross burst on their own clocks.
    float AxeCutSample(bool bSlash, float Time)
    {
        const float F = 30.f*(Time-2.10f);
        if (bSlash)
        {
            // Clip starts in the narrow interval before the first full-width stroke.
            if (F < 3.f) return FMath::Max(0.f,6.f*(F-2.f));
            if (F < 10.f) return 6.f+(F-3.f)*4.5f/7.f;
            if (F < 12.f) return 10.5f+(F-10.f)*1.25f;
            if (F < 24.f) return 13.f+(F-12.f)*.45f;
            return 18.4f+(F-24.f)*1.12f;
        }
        if (F < 11.f) return 1.f+F*9.f/11.f;
        if (F < 19.f) return F-1.f;
        if (F < 22.f) return 18.f+(F-19.f)*2.f/3.f;
        if (F < 30.f) return 20.f+(F-22.f)*1.25f;
        return F;
    }

    // Native-resolution title renders use the same source clock as the screen clips.
    // Axe packs the central 2000x900 of 3200x1440. Sword stops before the final flash.
    struct FTitleStrip
    {
        const TCHAR* Clip;
        const TCHAR* Prefix;
        int32 First;
        int32 Count;
        float VisibleFraction;
    };
    constexpr FTitleStrip TitleStrips[] = {
        {TEXT("main"),  TEXT("T_Title_Axe_"),   0, 40, 2000.f / 3200.f},
        {TEXT("swlut"), TEXT("T_Title_Sword_"), 20, 32, 1.f}
    };
}

void ATrainingHUD::LoadUltimateScreenClips()
{
    bUltimateScreenLoaded = true;
    for (const FName Action : { FName(TEXT("Attack51")), FName(TEXT("Attack52")) })
    {
        TArray<FString> Lines;
        const FString File = FPaths::Combine(UltimateScreenDirectory(), Action.ToString() + TEXT(".csv"));
        if (!FFileHelper::LoadFileToStringArray(Lines, *File)) continue;
        for (const FString& Line : Lines)
        {
            if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) continue;
            TArray<FString> Fields;
            Line.ParseIntoArray(Fields, TEXT(","), false);
            // HeadView stores the view-facing particles' measured width and bone-local pivot in metres.
            if (Fields.Num() < 10) continue;
            const bool bEmission = Fields[8] == TEXT("HeadEmission");
            const bool bHeadView = bEmission || Fields[8] == TEXT("HeadView");
            const bool bTimed = Fields[8] == TEXT("Screen") && Fields.Num() == 11;
            if (Fields.Num() != (bHeadView ? 14 : bTimed ? 11 : 10)) continue;
            FUltimateScreenClip Clip;
            Clip.bPremultiplied = bEmission;
            if (bTimed)
            {
                Clip.SampleRate = FCString::Atof(*Fields[10]);
                if (!(Clip.SampleRate > 0.f)) continue;
            }
            Clip.Action = Action;
            Clip.Base = Fields[0];
            if (Clip.Base.IsEmpty() || Clip.Base.Contains(TEXT(".")) || Clip.Base.Contains(TEXT("/")) || Clip.Base.Contains(FString::Chr(92))) continue;
            Clip.Start = FCString::Atof(*Fields[1]);
            Clip.End = FCString::Atof(*Fields[2]);
            Clip.SourceStart = FCString::Atof(*Fields[3]);
            Clip.SourceEnd = FCString::Atof(*Fields[4]);
            Clip.First = FCString::Atoi(*Fields[5]);
            Clip.Count = FCString::Atoi(*Fields[6]);
            Clip.Opacity = FCString::Atof(*Fields[7]);
            Clip.bHead = bHeadView || Fields[8] == TEXT("Head");
            Clip.bBehind = Fields[8] == TEXT("Behind");
            if (bHeadView)
            {
                Clip.HeadWidth = FCString::Atof(*Fields[9]);
                Clip.SampleRate = FCString::Atof(*Fields[10]);
                Clip.HeadOffset = FVector(FCString::Atof(*Fields[11]), FCString::Atof(*Fields[12]), FCString::Atof(*Fields[13]));
                if (!(Clip.HeadWidth > 0.f && Clip.SampleRate > 0.f) || Clip.HeadOffset.ContainsNaN()) continue;
            }
            else
            {
                Clip.Scale = FMath::Clamp(FCString::Atof(*Fields[9]), 0.1f, 3.f);
            }
            if (Clip.End > Clip.Start && Clip.First >= 0 && Clip.Count > 0 && Clip.Count <= 180)
            {
                static const bool bFullEyeFlash = FParse::Param(FCommandLine::Get(), TEXT("PGRFullEyeFlash"));
                const bool bFitEye = !bFullEyeFlash && Clip.bPremultiplied && Action == TEXT("Attack52")
                    && Clip.Base == TEXT("head") && FMath::IsNearlyEqual(Clip.SampleRate, 60.f);
                const bool bSlash = UseAxeSourceCut() && Action == TEXT("Attack52") && Clip.Base == TEXT("slash");
                if (bSlash)
                {
                    // f2fb50b46ce3ed42 / FxR5YongyechaoAtk52Pingmu, Start/01test.
                    // Dg01, Dg02Bian and Dg01Mask on paired black/white captures.
                    // The separately sampled masked edge supplies the local glow.
                    Clip.Base = TEXT("AxeDg");
                    Clip.bPremultiplied = true;
                    Clip.Start = 2.16f;
                    Clip.End = 3.04f;
                    Clip.Scale = 1.f;
                }
                if (bFitEye)
                {
                    // Local to this overlay. Preserve the combat, camera and montage clocks.
                    const float Delay = 3.f / Clip.SampleRate;
                    Clip.Start += Delay;
                    Clip.End += Delay;
                }
                for (int32 Index = 0; Index < FMath::DivideAndRoundUp(Clip.Count, FramesPerAtlas); ++Index)
                {
                    const FString Name = FString::Printf(TEXT("%s-%d.png"), *Clip.Base, Index);
                    if (UltimateScreenTextures.Contains(Name)) continue;
                    const FString Path = FPaths::Combine(UltimateScreenDirectory(), Name);
                    UTexture2D* Texture = bFitEye ? LoadAxeEyeAtlas(Path, Index) : FImageUtils::ImportFileAsTexture2D(Path);
                    if (Texture)
                    {
                        Texture->AddressX = TA_Clamp;
                        Texture->AddressY = TA_Clamp;
                        UltimateScreenTextures.Add(Name, Texture);
                    }
                    else
                    {
                        UE_LOG(LogTemp, Warning, TEXT("PGR_ULT_SCREEN missing atlas %s"), *Name);
                    }
                }
                UltimateScreenClips.Add(MoveTemp(Clip));
            }
        }
    }
    // Use the same verified title timing without requiring private screen-capture files.
    const auto AddTitleFallback = [this](const TCHAR* Action, const TCHAR* Base, float Start, float End,
        float SourceStart, float SourceEnd, int32 Count, float Scale)
    {
        FUltimateScreenClip Clip;
        Clip.Action = FName(Action);
        Clip.Base = Base;
        Clip.Start = Start;
        Clip.End = End;
        Clip.SourceStart = SourceStart;
        Clip.SourceEnd = SourceEnd;
        Clip.First = 0;
        Clip.Count = Count;
        Clip.Opacity = 1.f;
        Clip.Scale = Scale;
        UltimateScreenClips.Add(MoveTemp(Clip));
    };
    const auto HasClip = [this](const TCHAR* Action, const TCHAR* Base)
    {
        return UltimateScreenClips.ContainsByPredicate([&](const FUltimateScreenClip& C)
        { return C.Action == FName(Action) && C.Base == Base; });
    };
    if (!HasClip(TEXT("Attack52"), TEXT("main")))
    {
        AddTitleFallback(TEXT("Attack52"), TEXT("main"), 2.10f, 2.43f, 0.f, 0.32f, 63, 1.80f);
        AddTitleFallback(TEXT("Attack52"), TEXT("main"), 2.43f, 3.34f, 0.32f, 1.29f, 63, 1.66f);
    }
    if (!HasClip(TEXT("Attack51"), TEXT("swlut")))
    {
        AddTitleFallback(TEXT("Attack51"), TEXT("swlut"), 4.45f, 5.05f, 0.f, 0.70f, 64, 1.f);
        AddTitleFallback(TEXT("Attack51"), TEXT("swlut"), 5.05f, 6.20f, 0.733333f, 1.70f, 64, 1.f);
        AddTitleFallback(TEXT("Attack51"), TEXT("swlut"), 6.20f, 6.633333f, 1.70f, 2.133333f, 64, 1.f);
    }

    // Keep the cooked BC7 pages resident. The original PNG remains the fallback for each page.
    for (const FTitleStrip& Strip : TitleStrips)
    {
        if (!UltimateScreenClips.ContainsByPredicate([&](const FUltimateScreenClip& C) { return C.Base == Strip.Clip; })) continue;
        for (int32 Page = 0; Page * FramesPerAtlas < Strip.Count; ++Page)
        {
            const FString Name = FString::Printf(TEXT("%s%d"), Strip.Prefix, Page);
            const FString Path = FString::Printf(TEXT("/Game/Characters/Nanami/Startrail/VFX/UltimateScreen/%s.%s"), *Name, *Name);
            if (UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *Path))
            {
                UltimateScreenTextures.Add(Name, Texture);
            }
        }
    }
    UE_LOG(LogTemp, Display, TEXT("PGR_ULT_SCREEN layout loaded %d clips"), UltimateScreenClips.Num());
}

void ATrainingHUD::LoadOriginalRadials()
{
    TArray<FString> Lines;
    if (!FFileHelper::LoadFileToStringArray(Lines, *FPaths::Combine(UltimateScreenDirectory(), TEXT("OriginalRadials.csv")))) return;
    for (const FString& Line : Lines)
    {
        if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) continue;
        TArray<FString> A;
        Line.ParseIntoArray(A, TEXT(","), false);
        if (A.Num() != 10 && A.Num() != 11) continue;
        const FName Action(*A[0]);
        const float Start = FCString::Atof(*A[1]), End = FCString::Atof(*A[2]), Conversion = FCString::Atof(*A[3]);
        if (!(End > Start) || !(Conversion > 0.f) || (Action != TEXT("Attack51") && Action != TEXT("Attack52"))) continue;
        const FString Source = A[4] + TEXT("/") + A[5];
        FOriginalRadialClip* Clip = OriginalRadialClips.FindByPredicate([&](const FOriginalRadialClip& C) { return C.Action == Action && C.Start == Start && C.Source == Source; });
        if (!Clip)
        {
            Clip = &OriginalRadialClips.AddDefaulted_GetRef();
            Clip->Action = Action; Clip->Start = Start; Clip->End = End; Clip->Conversion = Conversion; Clip->Source = Source;
            if (A.Num() == 11) Clip->Radius = FMath::Clamp(FCString::Atof(*A[10]), 0.f, 1.f);
        }
        Clip->Keys.Emplace(FCString::Atof(*A[6]), FCString::Atof(*A[7]), FCString::Atof(*A[8]), FCString::Atof(*A[9]));
    }
    for (FOriginalRadialClip& Clip : OriginalRadialClips) Clip.Keys.Sort([](const FVector4f& A, const FVector4f& B){ return A.X < B.X; });
    UE_LOG(LogTemp, Display, TEXT("PGR_ULT_RADIAL loaded %d source curves"), OriginalRadialClips.Num());
}

void ATrainingHUD::SetOriginalRadial(FName Action, float Time)
{
    if (FParse::Param(FCommandLine::Get(), TEXT("PGRDisableOriginalUltimateRadial"))) return;
    if (!OriginalRadialVolume && GetWorld() && !OriginalRadialClips.IsEmpty())
    {
        UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Characters/Nanami/Startrail/VFX/UltimateScreen/M_OriginalUltimateRadial.M_OriginalUltimateRadial"));
        if (!Base) { OriginalRadialClips.Reset(); return; }
#if WITH_EDITOR
        Base->EnsureIsComplete();
#endif
        OriginalRadialVolume = GetWorld()->SpawnActor<APostProcessVolume>();
        if (!OriginalRadialVolume) return;
        OriginalRadialVolume->bUnbound = true;
        OriginalRadialVolume->BlendWeight = 0.f;
        OriginalRadialVolume->Priority = 10001.f;
        OriginalRadialMID = UMaterialInstanceDynamic::Create(Base, this);
        FWeightedBlendable Blend;
        Blend.Weight = 1.f;
        Blend.Object = OriginalRadialMID;
        OriginalRadialVolume->Settings.WeightedBlendables.Array.Add(Blend);
    }
    if (!OriginalRadialVolume || !OriginalRadialMID) return;
    const FOriginalRadialClip* C = OriginalRadialClips.FindByPredicate([&](const FOriginalRadialClip& P){ return P.Action == Action && Time >= P.Start && Time < P.End && !P.Keys.IsEmpty(); });
    if (!C)
    {
        OriginalRadialVolume->BlendWeight = 0.f;
        ActiveOriginalRadial.Reset();
        return;
    }
    const float T = (Time - C->Start) / (C->End - C->Start);
    float Raw = C->Keys.Last().Y;
    if (T <= C->Keys[0].X) Raw = C->Keys[0].Y;
    else for (int32 I = 1; I < C->Keys.Num(); ++I)
    {
        const FVector4f& A = C->Keys[I-1];
        const FVector4f& B = C->Keys[I];
        if (T > B.X) continue;
        const float Span = B.X - A.X;
        Raw = Span > UE_SMALL_NUMBER ? FMath::CubicInterp(A.Y, A.W * Span, B.Y, B.Z * Span, (T - A.X) / Span) : B.Y;
        break;
    }
    OriginalRadialMID->SetScalarParameterValue(TEXT("SourceRadius"), C->Radius);
    OriginalRadialMID->SetScalarParameterValue(TEXT("SourceStep"), FMath::Clamp(Raw * C->Conversion, 0.f, .125f));
    OriginalRadialVolume->BlendWeight = 1.f;
    if (ActiveOriginalRadial != C->Source)
    {
        ActiveOriginalRadial = C->Source;
        UE_LOG(LogTemp, Display, TEXT("PGR_ULT_RADIAL %s %s %.3f"), *Action.ToString(), *C->Source, Time);
    }
}

void ATrainingHUD::ClearUltimateScreenState()
{
    ClearUltimateSpeedBackground();
    UpdateHeadLighting();
    if (OriginalRadialVolume) OriginalRadialVolume->BlendWeight = 0.f;
    if (UltimateColorVolume) UltimateColorVolume->BlendWeight = 0.f;
    ActiveOriginalRadial.Reset();
    ActiveUltimateColor.Reset();
    if (!SavedBladeOverlays.IsEmpty()) RestoreUltimateBlade();
    if (UltimateOutlineMesh.IsValid() || !UltimateOutlineMIDs.IsEmpty()) RestoreOriginalUltimateOutline();
}

void ATrainingHUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas) return;
    APlayerController* Player = GetOwningPlayerController();
    ACharacter* Character = Player ? Cast<ACharacter>(Player->GetPawn()) : nullptr;
    const UCombatComponent* Combat = Character ? Character->FindComponentByClass<UCombatComponent>() : nullptr;
    const FName Action = Combat ? Combat->GetActiveActionId() : NAME_None;
    const bool bUltimate = Combat && Combat->GetActiveInstanceId() && (Action == TEXT("Attack51") || Action == TEXT("Attack52"));
    const auto* Form = bUltimate ? Character->FindComponentByClass<UNanamiFormComponent>() : nullptr;
    UpdateCombatScreen(Character, Combat, Form && Form->IsInUltimateCloseUp());
    if (FParse::Param(FCommandLine::Get(), TEXT("PGRDisableUltimateScreen"))) return;
    if (!bUltimate)
    {
        ClearUltimateScreenState();
        return;
    }
    USkeletalMeshComponent* Mesh = Character->GetMesh();
    const UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    const FAnimMontageInstance* Montage = Anim ? Anim->GetActiveMontageInstance() : nullptr;
    if (!Montage)
    {
        ClearUltimateScreenState();
        return;
    }
    if (!bUltimateScreenLoaded) LoadUltimateScreenClips();
    if (Canvas->SizeX <= 0 || Canvas->SizeY <= 0) return;
    // Avoid missing a sample at an authored boundary after float accumulation.
    const float Time = Montage->GetPosition() + .00001f;
    SetOriginalRadial(Action, Time);
    UpdateOriginalUltimateFinish(Action, Time, Mesh);
    const FVector2D View(Canvas->SizeX, Canvas->SizeY);
    bool bRearActive = false;
#if WITH_DEV_AUTOMATION_TESTS
    const auto TraceDraw = [this, Action, Time](const FUltimateScreenClip& Clip, const FString& Name, int32 Cell)
    {
        static const bool bCapture = FParse::Param(FCommandLine::Get(), TEXT("TraceUltimateClips"));
        if (bCapture)
        {
            UE_LOG(LogTemp, Display, TEXT("PLAYBACK_DRAW %llu %s %.6f %.6f %s %d %d"), uint64(GFrameCounter),
                *Action.ToString(), Time, Clip.Start, *Name, Cell, int32(AbilityWidget && AbilityWidget->IsVisible()));
        }
    };
#endif
    for (const FUltimateScreenClip& Clip : UltimateScreenClips)
    {
        if (Clip.Action != Action || Time < Clip.Start || Time >= Clip.End) continue;
        const float Phase = (Time - Clip.Start) / (Clip.End - Clip.Start);
        const bool bSlash = Clip.Base == TEXT("AxeDg");
        const bool bCut = UseAxeSourceCut() && Action == TEXT("Attack52") && (bSlash || Clip.Base == TEXT("main"));
        const float Sample = bCut ? AxeCutSample(bSlash,Time) : Clip.SampleRate * FMath::Lerp(Clip.SourceStart, Clip.SourceEnd, Phase);
        const int32 Index = FMath::Clamp(FMath::RoundToInt(Sample), Clip.First, Clip.First + Clip.Count - 1) - Clip.First;
        FString Name = FString::Printf(TEXT("%s-%d.png"), *Clip.Base, Index / FramesPerAtlas);
        UTexture2D* Texture = UltimateScreenTextures.FindRef(Name);
        int32 Cell = Index % FramesPerAtlas;
        float ScreenScale = bCut && !bSlash ? 1.94f : Clip.Scale;
        for (const FTitleStrip& Strip : TitleStrips)
        {
            const int32 Frame = Clip.First + Index - Strip.First;
            if (Clip.Base != Strip.Clip || Frame < 0 || Frame >= Strip.Count) continue;
            const FString Page = FString::Printf(TEXT("%s%d"), Strip.Prefix, Frame / FramesPerAtlas);
            UTexture2D* Title = UltimateScreenTextures.FindRef(Page);
            if (Title && Title->GetResource())
            {
                Texture = Title;
                Name = Page;
                Cell = Frame % FramesPerAtlas;
                ScreenScale *= Strip.VisibleFraction;
            }
            break;
        }
        if (!Texture || !Texture->GetResource()) continue;
        const FVector2D UV(Cell % ScreenGrid / float(ScreenGrid), Cell / ScreenGrid / float(ScreenGrid));
        if (Clip.bBehind)
        {
            SetUltimateSpeedBackground(Mesh, Texture, FLinearColor(UV.X, UV.Y, Clip.Scale, Clip.Opacity));
            if (UltimateSpeedMaterial)
            {
                bRearActive = true;
#if WITH_DEV_AUTOMATION_TESTS
                TraceDraw(Clip, Name, Cell);
#endif
                continue;
            }
        }
        const FVector2D Inset(0.5 / Texture->GetSizeX(), 0.5 / Texture->GetSizeY());
        const FVector2D Full(FMath::Max(View.X, View.Y * 20.0 / 9.0), FMath::Max(View.Y, View.X * 9.0 / 20.0));
        FVector2D Size = Full * ScreenScale;
        FVector2D Pos = (View - Size) * .5;
        if (Clip.bHead)
        {
            if (!Mesh->DoesSocketExist(TEXT("Bip001Head"))) continue;
            const FTransform Head = Mesh->GetSocketTransform(TEXT("Bip001Head"));
            const FVector Anchor = Head.TransformPosition(Clip.HeadOffset);
            FVector2D Center;
            if (!Player->ProjectWorldLocationToScreen(Anchor, Center, true)) continue;
            if (Clip.HeadWidth > 0.f)
            {
                // The imported skeleton scales metres to world units. Project along camera right at the pivot depth.
                FVector Eye;
                FRotator Rotation;
                Player->GetPlayerViewPoint(Eye, Rotation);
                const FVector Span = Rotation.RotateVector(FVector::RightVector) * (Clip.HeadWidth * Head.GetScale3D().GetAbs().X);
                FVector2D Edge;
                if (!Player->ProjectWorldLocationToScreen(Anchor + Span, Edge, true)) continue;
                const double Width = FMath::Abs(Edge.X - Center.X);
                Size = FVector2D(Width, Width * Texture->GetSizeY() / Texture->GetSizeX());
            }
            else
            {
                Center.Y -= View.Y * .025;
                Size = FVector2D(View.Y * Clip.Scale, View.Y * Clip.Scale * 9 / 20);
            }
            Pos = Center - Size * .5;
        }
        const float TitleGain = bCut && !bSlash ? FMath::Lerp(.61f,1.f,FMath::SmoothStep(2.38f,2.48f,Time)) : 1.f;
        FCanvasTileItem Item(Pos, Texture->GetResource(), Size, UV + Inset, UV + FVector2D(1.f / ScreenGrid) - Inset, FLinearColor(TitleGain, TitleGain, TitleGain, Clip.Opacity));
        // Black/white particle captures retain emitted RGB and transmittance
        // separately. Straight alpha would tint and darken the skin underneath.
        Item.BlendMode = Clip.bPremultiplied ? SE_BLEND_AlphaComposite : SE_BLEND_Translucent;
        Canvas->DrawItem(Item);
#if WITH_DEV_AUTOMATION_TESTS
        TraceDraw(Clip, Name, Cell);
#endif
    }
    if (!bRearActive) ClearUltimateSpeedBackground();
}

void ATrainingHUD::SetUltimateSpeedBackground(USkeletalMeshComponent* Mesh, UTexture2D* Texture, const FLinearColor& Frame)
{
    if (!GetWorld()) return;
    if (!UltimateSpeedVolume)
    {
        UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Characters/Nanami/Startrail/VFX/UltimateScreen/M_AxeSpeedBackground.M_AxeSpeedBackground"));
        if (!Base) return;
#if WITH_EDITOR
        Base->EnsureIsComplete();
#endif
        UltimateSpeedVolume = GetWorld()->SpawnActor<APostProcessVolume>();
        if (!UltimateSpeedVolume) return;
        UltimateSpeedVolume->bUnbound = true;
        UltimateSpeedVolume->BlendWeight = 0.f;
        UltimateSpeedVolume->Priority = 10000.f;
        UltimateSpeedMaterial = UMaterialInstanceDynamic::Create(Base, this);
        FWeightedBlendable Blend;
        Blend.Weight = 1.f;
        Blend.Object = UltimateSpeedMaterial;
        UltimateSpeedVolume->Settings.WeightedBlendables.Array.Add(Blend);
    }
    if (!Mesh || !Texture) return;
    if (UltimateSpeedActor.Get() != Mesh)
    {
        ClearUltimateSpeedBackground();
        UltimateSpeedActor = Mesh;
        bSavedUltimateDepth = Mesh->bRenderCustomDepth;
        SavedUltimateStencil = Mesh->CustomDepthStencilValue;
        Mesh->SetCustomDepthStencilValue(241);
        Mesh->SetRenderCustomDepth(true);
    }
    UltimateSpeedMaterial->SetTextureParameterValue(TEXT("SourceAtlas"), Texture);
    UltimateSpeedMaterial->SetVectorParameterValue(TEXT("ScreenAtlas"), Frame);
    UltimateSpeedVolume->BlendWeight = 1.f;
}

void ATrainingHUD::ClearUltimateSpeedBackground()
{
    if (UltimateSpeedVolume) UltimateSpeedVolume->BlendWeight = 0.f;
    if (USkeletalMeshComponent* Mesh = UltimateSpeedActor.Get())
    {
        Mesh->SetRenderCustomDepth(bSavedUltimateDepth);
        Mesh->SetCustomDepthStencilValue(SavedUltimateStencil);
    }
    UltimateSpeedActor.Reset();
}
