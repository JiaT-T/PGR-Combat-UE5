#include "UI/NanamiAbilityWidget.h"
#include "UI/NanamiAccumulatorRing.h"
#include "UI/NanamiBurnEffect.h"
#include "Widgets/Images/SImage.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/TrainingPlayerController.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/CombatComponent.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Training/GardenerOpponent.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Rendering/DrawElements.h"
#include "Training/NanamiTrainingTarget.h"
#include "UObject/ConstructorHelpers.h"

namespace NanamiStatusUI
{
    enum ETexture
    {
        BlueBack, BlueFill, RedBack, RedFill, Armor, Thunder, Fire,
        Back1, Back2, LevelBack, Ring, Fill, Flame, Digit0, TextureCount = Digit0 + 10
    };
    enum EAffixTexture
    {
        EndThunder, EndFire, EndPojia, EndPhysical, StartGeneral, Pojia, Physical, AffixTextureCount
    };
    enum EPart
    {
        PlayerBack, PlayerFill, Emblem, ArmorBack, ArmorFill, ArmorIcon,
        ThunderBack, ThunderFill, ThunderIcon, FireBack, FireFill, FireIcon,
        BurnLoop, BurnBegin, GaugeBack, GaugeInner, GaugeRim, GaugeFill, GaugeIcon, GaugeRing,
        GaugeLabelBack, GaugeLevel, Tens, Ones,
        ThunderFade, FireFade, SpecialBack, SpecialFill, SpecialIcon, SpecialBegin, SpecialFade, PartCount
    };

    static_assert(PartCount <= 32); // RefreshStatus visibility mask.
    constexpr int32 SamplesPerSecond = 60;
    constexpr int32 BeginColumns = 4;
    constexpr int32 BeginRows = 3;
    constexpr int32 BurnFrames = NanamiStrike::FAccumulator::Seconds * SamplesPerSecond;
    constexpr int32 LoopGrid = 8;
    constexpr int32 TilesPerPage = LoopGrid * LoopGrid;
    constexpr int32 BurnPages = (BurnFrames + TilesPerPage - 1) / TilesPerPage;

    // Unity Image.Filled / Vertical / Bottom. Crop the original UVs and
    // transform around the bottom edge so the source art never stretches.
    void Vertical(UImage& Image, float Fraction)
    {
        FSlateBrush Brush = Image.GetBrush();
        Brush.SetUVRegion(FBox2f(FVector2f(0.f, 1.f - Fraction), FVector2f(1.f, 1.f)));
        Image.SetBrush(Brush);
        Image.SetRenderTransformPivot(FVector2D(.5, 1.));
        Image.SetRenderScale(FVector2D(1., Fraction));
    }
}

void UNanamiAbilityWidget::LoadStatusTextures()
{
    // NpcAffix 100087, 130823..28, 130843 and Accumulator 100001.
    // The blue icon is the existing FightSkillIconR5Yongyechao52 import.
    static constexpr const TCHAR* Names[] = {
        TEXT("UiFightAffixTemplate1B"), TEXT("UiFightAffixTemplate1"),
        TEXT("UiFightAffixTemplate2B"), TEXT("UiFightAffixTemplate2"),
        TEXT("AffixIconZhuangjiaMain"), TEXT("AffixIconJiankangZhuangjiaLei"), TEXT("AffixIconJiankangZhuangjiaHuo"),
        TEXT("UiFightAccumulatorBg1"), TEXT("UiFightAccumulatorBg2"), TEXT("UiFightAccumulatorBg4"),
        TEXT("UiFightAccumulatorBurn1"), TEXT("UiFightAccumulatorBurn2"), TEXT("UiFightAccumulatorBurnIcon"),
        TEXT("0Affix"), TEXT("1Affix"), TEXT("2Affix"), TEXT("3Affix"), TEXT("4Affix"),
        TEXT("5Affix"), TEXT("6Affix"), TEXT("7Affix"), TEXT("8Affix"), TEXT("9Affix")
    };
    static_assert(UE_ARRAY_COUNT(Names) == NanamiStatusUI::TextureCount);
    for (const TCHAR* Name : Names)
    {
        const FString Package = FString::Printf(TEXT("/Game/Characters/Nanami/Startrail/UI/Status/T_%s"), Name);
        if (!FPackageName::DoesPackageExist(Package))
        {
            StatusTextures.Reset();
            return;
        }
        ConstructorHelpers::FObjectFinder<UTexture2D> Asset(*Package);
        if (!Asset.Succeeded())
        {
            StatusTextures.Reset();
            return;
        }
        StatusTextures.Add(Asset.Object);
    }

    static constexpr const TCHAR* Affixes[] = {
        TEXT("FxUiFightIconDisappear11"), TEXT("FxUiFightIconDisappear09"),
        TEXT("FxUiFightIconDisappear06"), TEXT("FxUiFightIconDisappear12"),
        TEXT("FxUiFightGeneral"), TEXT("AffixIconJiankangPojiaWuli"), TEXT("AffixIconJiankangZhuangjiaWuli")
    };
    static_assert(UE_ARRAY_COUNT(Affixes) == NanamiStatusUI::AffixTextureCount);
    for (const TCHAR* Name : Affixes)
    {
        const FString Path = FString::Printf(TEXT("/Game/Characters/Nanami/Startrail/UI/Feedback/T_%s"), Name);
        if (!FPackageName::DoesPackageExist(Path)) { AffixTextures.Reset(); break; }
        ConstructorHelpers::FObjectFinder<UTexture2D> Asset(*Path);
        if (!Asset.Succeeded()) { AffixTextures.Reset(); break; }
        AffixTextures.Add(Asset.Object);
    }
    // The first sheet holds EffectBegin, followed by the complete EffectLoop
    // timeline. A missing optional sheet must not disable the rest of the HUD.
    for (int32 Index = 0; Index <= NanamiStatusUI::BurnPages; ++Index)
    {
        const FString Suffix = Index == 0 ? TEXT("Begin") : FString::Printf(TEXT("Loop%02d"), Index - 1);
        const FString Package = TEXT("/Game/Characters/Nanami/Startrail/UI/Status/Burn/T_FxUiFightAffixFire") + Suffix;
        if (!FPackageName::DoesPackageExist(Package)) break;
        ConstructorHelpers::FObjectFinder<UTexture2D> Asset(*Package);
        if (!Asset.Succeeded()) break;
        BurnTextures.Add(Asset.Object);
    }
}

void UNanamiAbilityWidget::ConfigureStatus()
{
    using namespace NanamiStatusUI;
    if (ActivePreview || !WidgetTree || !StatusImages.IsEmpty() || StatusTextures.Num() != TextureCount) return;
    auto* Root = Cast<UCanvasPanel>(WidgetTree->RootWidget.Get());
    if (!Root) return;
    ConfigureEnemy(*Root);
    for (int32 I = 0; I < PartCount; ++I)
    {
        UImage* Image;
        if (I == GaugeRing) Image = WidgetTree->ConstructWidget<UNanamiAccumulatorRing>();
        else if (I == BurnBegin || I == BurnLoop) Image = WidgetTree->ConstructWidget<UNanamiBurnEffect>();
        else if (I == SpecialIcon)
            Image = WidgetTree->ConstructWidget<UNanamiArmorIcon>(UNanamiArmorIcon::StaticClass(), TEXT("EnemySpecialAffix"));
        else if (I == ThunderFade || I == FireFade || I == SpecialBegin || I == SpecialFade)
        {
            const TCHAR* Name = I == ThunderFade ? TEXT("EnemyThunderFade") : I == FireFade ? TEXT("EnemyFireFade") :
                I == SpecialBegin ? TEXT("EnemySpecialBegin") : TEXT("EnemySpecialFade");
            Image = WidgetTree->ConstructWidget<UNanamiBurnEffect>(UNanamiBurnEffect::StaticClass(), Name);
        }
        else if (I == Emblem) Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PlayerAffixIcon"));
        else if (I == ArmorIcon) Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("EnemyArmorAffix"));
        else Image = WidgetTree->ConstructWidget<UImage>();
        Image->SetVisibility(ESlateVisibility::Collapsed);
        Image->SetPixelSnapping(EWidgetPixelSnapping::Disabled);
        UCanvasPanelSlot* Placement = Root->AddChildToCanvas(Image);
        Placement->SetAnchors(FAnchors(I <= Emblem ? 0.f : .5f, 0.f));
        Placement->SetAlignment(FVector2D(.5, .5));
        Placement->SetZOrder(21);
        StatusImages.Add(Image);
    }
    UE_LOG(LogTemp, Display, TEXT("STATUS HUD bound textures=%d parts=%d burn=%d"), StatusTextures.Num(), StatusImages.Num(), BurnTextures.Num());
}

void UNanamiAbilityWidget::RefreshStatus()
{
    using namespace NanamiStatusUI;
    if (StatusImages.Num() != PartCount) return;
    const auto* PC = Cast<ATrainingPlayerController>(GetOwningPlayer());
    const auto* Target = PC ? PC->GetDisplayTarget() : nullptr;
    const auto* Form = FormSource.Get();
    const bool bAlive = UltimateSource.IsValid() && UltimateSource->GetCurrentLife() > 0.f;
    // HP, ordinary debuffs and the accumulator all belong to the same encounter.
    const bool bShow = bAlive && IsValid(Target) && !Target->IsDefeated() && IsValid(Target->GetGardener()) && EnemyName;
    RefreshEnemy(bShow ? Target : nullptr);
    const auto* State = bShow ? &Target->GetStatus() : nullptr;
    const float Blazing = bAlive && Form ? Form->GetBlazingFraction() : 0.f;
    const int32 Stacks = State ? State->Heat.Stacks() : 0;
    uint32 Visible = 0;
    auto Show = [this, &Visible](int32 Part, UTexture2D* Texture, FVector2D At, FVector2D Size,
        FLinearColor Tint = FLinearColor::White)
    {
        if (!Texture) return;
        Visible |= 1u << Part;
        UImage* Image = StatusImages[Part];
        auto* Placement = CastChecked<UCanvasPanelSlot>(Image->Slot);
        if (Placement->GetPosition() != At) Placement->SetPosition(At);
        if (Placement->GetSize() != Size) Placement->SetSize(Size);
        if (Image->GetBrush().GetResourceObject() != Texture) Image->SetBrushFromTexture(Texture);
        if (Image->GetColorAndOpacity() != Tint) Image->SetColorAndOpacity(Tint);
        if (!Image->IsVisible()) Image->SetVisibility(ESlateVisibility::HitTestInvisible);
    };

    // NpcAffix.Effect and FadeEffect are 60 Hz, 6x10 captures of the supplied emitters.
    // FightConfig.LastBuffTimeTips = 1. Age follows receiver time, including time lag and refresh.
    auto Particle = [&](int32 Part, int32 Index, FVector2D At, double Age, double Scale)
    {
        if (Age < 0. || Age >= 1. || AffixTextures.Num() != AffixTextureCount) return;
        Show(Part, AffixTextures[Index], At, FVector2D(100., 100.) * Scale);
        CastChecked<UNanamiBurnEffect>(StatusImages[Part])->SelectTile(FMath::FloorToInt(Age * SamplesPerSecond), 6, 10);
    };

    // AffixTemplateBlue/Red use the same 42/40/45 stack but live in
    // independently scaled panels. Scale the timer and frame with the icon.
    auto Affix = [&](int32 Part, UTexture2D* Icon, FVector2D At, float Time)
    {
        if (Time <= 0.f || !Icon) return;
        const bool bBlue = Part == PlayerBack;
        const double K = bBlue ? .66 : .60;
        Show(Part, StatusTextures[bBlue ? BlueBack : RedBack], At, FVector2D(42.,42.) * K);
        Show(Part+1, StatusTextures[bBlue ? BlueFill : RedFill], At, FVector2D(40.,40.) * K);
        Vertical(*StatusImages[Part+1], Time);
        Show(Part+2, Icon, At, FVector2D(45.,45.) * K);
    };
    // PanelRoleBuff sits below the left end of the energy bar, independent
    // of its tilt. The 960x432 hold clips show a 19.8 px glyph at (64, 45.5).
    if (!UltimateCinematicInstance) Affix(PlayerBack, UltimateEmblemTexture, {96., 68.25}, Blazing);
    if (State)
    {
        // NpcAffix priority 50. Preserve insertion order across refreshes,
        // compact on expiration and keep one icon per active reduction group.
        const float Times[] = {float(State->ArmorLeft / State->ArmorDuration),
            float(State->ThunderLeft / State->ThunderSpan), float(State->FireLeft / State->FireSpan)};
        for (const int32 Index : {1, 2, 0})
        {
            if (Times[Index] > 0.f) EnemyAffixes.AddUnique(Index);
            else EnemyAffixes.RemoveSingle(Index);
        }
        double X = 187.5;
        for (const int32 Index : EnemyAffixes)
        {
            Affix(ArmorBack + 3 * Index, StatusTextures[Armor + Index], {X, 76.5}, Times[Index]);
            if (Index == 1) Particle(ThunderFade, EndThunder, {X, 76.5}, 1. - State->ThunderLeft, .60);
            if (Index == 2) Particle(FireFade, EndFire, {X, 76.5}, 1. - State->FireLeft, .60);
            X -= 33.;
        }
        const auto& SpecialAffix = State->Special;
        if (SpecialAffix.IsActive() && AffixTextures.Num() == AffixTextureCount)
        {
            // PanelZhuangjiaDebuff/ImgZhuangjiaDebuff. The panel is independent of the normal row.
            constexpr double K = 40.5 / 62.;
            Show(SpecialBack, StatusTextures[RedBack], EnemyArmorCenter, FVector2D(57.,57.) * K);
            Show(SpecialFill, StatusTextures[RedFill], EnemyArmorCenter, FVector2D(55.,55.) * K);
            Vertical(*StatusImages[SpecialFill], float(SpecialAffix.Left / SpecialAffix.Duration));
            Show(SpecialIcon, AffixTextures[SpecialAffix.bPojia ? Pojia : Physical], EnemyArmorCenter, FVector2D(61.1,61.1) * K);
            if (SpecialAffix.bPojia)
                Particle(SpecialBegin, StartGeneral, EnemyArmorCenter, SpecialAffix.Duration - SpecialAffix.Left, K);
            Particle(SpecialFade, SpecialAffix.bPojia ? EndPojia : EndPhysical, EnemyArmorCenter, 1. - SpecialAffix.Left, K);
        }
    }
    if (HeatName)
        HeatName->SetVisibility(Stacks ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (Stacks)
    {
        // AccumulatorBurn has its own left anchor and scale, independent of
        // affix count. The label, level and radial fill share this origin.
        constexpr double K = .60;
        const FVector2D Center(-184.5, 85.5);
        const bool bActive = State->Heat.IsBurning();
        if (bActive && BurnTextures.Num() == BurnPages + 1)
        {
            // Use the receiver clock, including its cinematic time scale. Extra hits,
            // HUD visibility and target changes must never restart the opening burst.
            const int32 Frame = FMath::Clamp(FMath::FloorToInt((1. - State->Heat.Remaining()) * BurnFrames + .0001), 0, BurnFrames - 1);
            const FVector2D Origin = Center + FVector2D(.4, .9) * K;
            // Both emitters sit on ImgBg below the progress bar and text. The
            // wider Begin capture includes the outer rays at the same pixel density.
            Show(BurnLoop, BurnTextures[1 + Frame / TilesPerPage], Origin, FVector2D(240., 240.) * K);
            CastChecked<UNanamiBurnEffect>(StatusImages[BurnLoop])->SelectTile(Frame % TilesPerPage, LoopGrid, LoopGrid);
            if (Frame < BeginColumns * BeginRows)
            {
                Show(BurnBegin, BurnTextures[0], Origin, FVector2D(480., 480.) * K);
                CastChecked<UNanamiBurnEffect>(StatusImages[BurnBegin])->SelectTile(Frame, BeginColumns, BeginRows);
            }
        }
        Show(GaugeBack, StatusTextures[Back2], Center + FVector2D(1.2,.2) * K, FVector2D(72.,72.) * K, {0,0,0,.7843f});
        Show(GaugeInner, StatusTextures[Back2], Center + FVector2D(.9,.2) * K, FVector2D(54.,54.) * K, {.46f,.46f,.46f,.157f});
        Show(GaugeRim, StatusTextures[Back1], Center, FVector2D(70.,70.) * K, {1,1,1,.059f});
        // Each payment deposits a whole level. No partial level is pending
        // between hits; the bright fill and the countdown belong to ignition.
        if (bActive)
        {
            Show(GaugeFill, StatusTextures[Fill], Center, FVector2D(54.,54.) * K);
            Show(GaugeRing, StatusTextures[Ring], Center, FVector2D(70.,70.) * K);
            CastChecked<UNanamiAccumulatorRing>(StatusImages[GaugeRing])->SetFraction(State->Heat.Remaining());
        }
        Show(GaugeIcon, StatusTextures[Flame], Center + FVector2D(0.,1.3) * K, FVector2D(70.,70.) * K,
            bActive ? FLinearColor::White : FLinearColor(.52f,.42f,.42f,.94f));
        // ImgLevelBg2 backs the name. ImgLevelBg only backs the stack digits.
        Show(GaugeLabelBack, StatusTextures[LevelBack], Center + FVector2D(1.406,45.11) * K,
            FVector2D(58.39,18.30) * K, {.016f,.016f,.016f,.5294f});
        const FVector2D Level = Center + FVector2D(31.28,27.93) * K;
        Show(GaugeLevel, StatusTextures[LevelBack], Level, FVector2D(46.37,14.28) * K, {.016f,.016f,.016f,.784f});
        const FVector2D DigitSize = FVector2D(19.,23.) * (1.2 * K);
        if (Stacks >= 10) Show(Tens, StatusTextures[Digit0 + Stacks/10], Level - FVector2D(5.6,0.), DigitSize);
        Show(Ones, StatusTextures[Digit0 + Stacks%10], Level + FVector2D(Stacks >= 10 ? 5.6 : 0.,0.), DigitSize);
        if (HeatName)
        {
            auto* Placement = CastChecked<UCanvasPanelSlot>(HeatName->Slot);
            const FVector2D NameAt = Center + FVector2D(0., 49.4) * K;
            if (Placement->GetPosition() != NameAt) Placement->SetPosition(NameAt);
            const TCHAR* Label = bActive ? TEXT("焚烧") : TEXT("易燃");
            if (HeatName->GetText().ToString() != Label) HeatName->SetText(FText::FromString(Label));
        }
    }
    for (int32 I = 0; I < PartCount; ++I)
        if (!(Visible & (1u << I)) && StatusImages[I]->IsVisible()) StatusImages[I]->SetVisibility(ESlateVisibility::Collapsed);
}

namespace NanamiStatusUI
{
    class SAccumulatorRing final : public SImage
    {
    public:
        float Fraction = 0.f;
        virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Cull,
            FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
    };
}

TSharedRef<SWidget> UNanamiAccumulatorRing::RebuildWidget()
{
    MyImage = SNew(NanamiStatusUI::SAccumulatorRing);
    return MyImage.ToSharedRef();
}

void UNanamiAccumulatorRing::SetFraction(float Value)
{
    if (!MyImage.IsValid()) return;
    auto& Ring = static_cast<NanamiStatusUI::SAccumulatorRing&>(*MyImage);
    if (Ring.Fraction == Value) return;
    Ring.Fraction = FMath::Clamp(Value, 0.f, 1.f);
    Ring.Invalidate(EInvalidateWidgetReason::Paint);
}

int32 NanamiStatusUI::SAccumulatorRing::OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Cull,
    FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
    const FSlateBrush* Sprite = GetImageAttribute().Get();
    if (!Sprite || Fraction <= 0.f) return Layer;
    if (Fraction >= 1.f) return SImage::OnPaint(Args, Geo, Cull, Draw, Layer, Style, bEnabled);
    const FVector2f Size(Geo.GetLocalSize());
    if (Size.X <= 0.f || Size.Y <= 0.f) return Layer;
    const auto& Handle = Sprite->GetRenderingResource(Size, Geo.GetAccumulatedLayoutTransform().GetScale());
    if (!Handle.IsValid()) return Layer;
    // Only clip the provided sprite. Unity Image.Filled / Radial360 / Top / Clockwise.
    TArray<FSlateVertex> Vertices;
    TArray<SlateIndex> Indices;
    const FColor Tint = Style.GetColorAndOpacityTint().ToFColor(true);
    auto Add = [&](FVector2f UV)
    {
        Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geo.GetAccumulatedRenderTransform(), UV * Size, UV, Tint));
    };
    Add({.5f,.5f});
    Add({.5f,0.f});
    for (int32 I = 1; I < 8 * Fraction; I += 2) Add({I < 4 ? 1.f : 0.f, I == 1 || I == 7 ? 0.f : 1.f});
    const FVector2f Dir(FMath::Sin(2.f * UE_PI * Fraction), -FMath::Cos(2.f * UE_PI * Fraction));
    Add(FVector2f(.5f,.5f) + Dir * (.5f / FMath::Max(FMath::Abs(Dir.X), FMath::Abs(Dir.Y))));
    for (int32 I = 2; I < Vertices.Num(); ++I) Indices.Append({0, SlateIndex(I - 1), SlateIndex(I)});
    FSlateDrawElement::MakeCustomVerts(Draw, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
    return Layer;
}
