#include "UI/TrainingHUD.h"

#include "Blueprint/UserWidget.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CanvasItem.h"
#include "Combat/CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Character.h"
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
    if (UltimateSpeedVolume) UltimateSpeedVolume->Destroy();
    if (OriginalRadialVolume) OriginalRadialVolume->Destroy();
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
    // Only the materials ship. Existing local screen captures can remain in their original directory.
    if (!FPaths::DirectoryExists(Directory))
        return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("LocalOnly/NanamiVfx/Data/UltimateScreen"));
#endif
    return Directory;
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
            if (Fields.Num() != 10) continue;
            FUltimateScreenClip Clip;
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
            Clip.bHead = Fields[8] == TEXT("Head");
            Clip.bBehind = Fields[8] == TEXT("Behind");
            Clip.Scale = FMath::Clamp(FCString::Atof(*Fields[9]), 0.1f, 3.f);
            if (Clip.End > Clip.Start && Clip.First >= 0 && Clip.Count > 0 && Clip.Count <= 180)
            {
                constexpr int32 FramesPerAtlas = 16;
                for (int32 Index = 0; Index < FMath::DivideAndRoundUp(Clip.Count, FramesPerAtlas); ++Index)
                {
                    const FString Name = FString::Printf(TEXT("%s-%d.png"), *Clip.Base, Index);
                    if (UltimateScreenTextures.Contains(Name)) continue;
                    UTexture2D* Texture = FImageUtils::ImportFileAsTexture2D(FPaths::Combine(UltimateScreenDirectory(), Name));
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
        if (A.Num() != 10) continue;
        const FName Action(*A[0]);
        const float Start = FCString::Atof(*A[1]), End = FCString::Atof(*A[2]), Conversion = FCString::Atof(*A[3]);
        if (!(End > Start) || !(Conversion > 0.f) || (Action != TEXT("Attack51") && Action != TEXT("Attack52"))) continue;
        const FString Source = A[4] + TEXT("/") + A[5];
        FOriginalRadialClip* Clip = OriginalRadialClips.FindByPredicate([&](const FOriginalRadialClip& C) { return C.Action == Action && C.Start == Start && C.Source == Source; });
        if (!Clip)
        {
            Clip = &OriginalRadialClips.AddDefaulted_GetRef();
            Clip->Action = Action; Clip->Start = Start; Clip->End = End; Clip->Conversion = Conversion; Clip->Source = Source;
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
    if (OriginalRadialVolume) OriginalRadialVolume->BlendWeight = 0.f;
    if (UltimateColorVolume) UltimateColorVolume->BlendWeight = 0.f;
    ActiveOriginalRadial.Reset();
    ActiveUltimateColor.Reset();
    if (UltimateOutlineMesh.IsValid() || !UltimateOutlineMIDs.IsEmpty()) RestoreOriginalUltimateOutline();
}

void ATrainingHUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas || FParse::Param(FCommandLine::Get(), TEXT("PGRDisableUltimateScreen"))) return;
    APlayerController* Player = GetOwningPlayerController();
    ACharacter* Character = Player ? Cast<ACharacter>(Player->GetPawn()) : nullptr;
    const UCombatComponent* Combat = Character ? Character->FindComponentByClass<UCombatComponent>() : nullptr;
    const FName Action = Combat ? Combat->GetActiveActionId() : NAME_None;
    if (!Combat || (Action != TEXT("Attack51") && Action != TEXT("Attack52")) || Combat->GetActiveInstanceId() == 0)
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
    const float Time = Montage->GetPosition();
    SetOriginalRadial(Action, Time);
    UpdateOriginalUltimateFinish(Action, Time, Mesh);
    const FVector2D View(Canvas->SizeX, Canvas->SizeY);
    bool bRearActive = false;
    for (const FUltimateScreenClip& Clip : UltimateScreenClips)
    {
        if (Clip.Action != Action || Time < Clip.Start || Time >= Clip.End) continue;
        const float Phase = (Time - Clip.Start) / (Clip.End - Clip.Start);
        const int32 Index = FMath::Clamp(FMath::RoundToInt(30 * FMath::Lerp(Clip.SourceStart, Clip.SourceEnd, Phase)), Clip.First, Clip.First + Clip.Count - 1) - Clip.First;
        constexpr int32 Grid = 4;
        const FString Name = FString::Printf(TEXT("%s-%d.png"), *Clip.Base, Index / (Grid*Grid));
        UTexture2D* Texture = UltimateScreenTextures.FindRef(Name);
        if (!Texture || !Texture->GetResource()) continue;
        const int32 Cell = Index % (Grid*Grid);
        const FVector2D UV(Cell % Grid / float(Grid), Cell / Grid / float(Grid));
        if (Clip.bBehind)
        {
            SetUltimateSpeedBackground(Mesh, Texture, FLinearColor(UV.X, UV.Y, Clip.Scale, Clip.Opacity));
            if (UltimateSpeedMaterial)
            {
                bRearActive = true;
                continue;
            }
        }
        const FVector2D Inset(0.5 / Texture->GetSizeX(), 0.5 / Texture->GetSizeY());
        const FVector2D Full(FMath::Max(View.X, View.Y * 20.0 / 9.0), FMath::Max(View.Y, View.X * 9.0 / 20.0));
        FVector2D Size = Full * Clip.Scale;
        FVector2D Pos = (View - Size) * .5;
        if (Clip.bHead)
        {
            FVector2D Center;
            if (!Mesh->DoesSocketExist(TEXT("Bip001Head")) || !Player->ProjectWorldLocationToScreen(Mesh->GetSocketLocation(TEXT("Bip001Head")), Center, true)) continue;
            Center.Y -= View.Y * .025;
            Size = FVector2D(View.Y * Clip.Scale, View.Y * Clip.Scale * 9 / 20);
            Pos = Center - Size * .5;
        }
        FCanvasTileItem Item(Pos, Texture->GetResource(), Size, UV + Inset, UV + FVector2D(1.f / Grid) - Inset, FLinearColor(1, 1, 1, Clip.Opacity));
        Item.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Item);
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
