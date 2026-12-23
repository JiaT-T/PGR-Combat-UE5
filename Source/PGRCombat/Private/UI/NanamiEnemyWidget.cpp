#include "UI/NanamiAbilityWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/FontFace.h"
#include "Engine/Texture2D.h"
#include "Fonts/CompositeFont.h"
#include "Misc/PackageName.h"
#include "Training/NanamiTrainingTarget.h"
#include "UObject/ConstructorHelpers.h"

namespace NanamiEnemyUI
{
    enum ETexture
    {
        TopBG, Solid, EndPoint, EmptyArmor, Times, Two, Three, Four, Five, TextureCount
    };
    enum EPart
    {
        Base, Next, Damage, Current, LeftPoint, RightPoint, Prefix, Number, ArmorSlot, PartCount
    };

    // Npc 92210, HpTopNormalTemplate. Keep the entire current segment at an exact boundary.
    constexpr int32 Segments = 5;
    constexpr int32 Bars(int32 HP, int32 MaxHP)
    {
        return int32((int64(HP) * Segments + MaxHP - 1) / MaxHP);
    }
    static_assert(Bars(100, 100) == 5 && Bars(81, 100) == 5 && Bars(80, 100) == 4);
    static_assert(Bars(1, 100) == 1 && Bars(0, 100) == 0 && Bars(21, 103) == 2);

    // 712 source units span 310 px in the 960x432 reference. All slots use the same
    // 1440x648 design canvas as the vitals, including on wider screens.
    constexpr double Scale = 310. * 1.5 / 712.;
    const FVector2D Top(-3., 47.25);
    const FVector2D TopSize(712. * Scale, 11. * Scale);
}

void UNanamiAbilityWidget::LoadEnemyAssets()
{
    static constexpr const TCHAR* Names[] = {
        TEXT("FightBossHpBg1"), TEXT("FightSekuai"), TEXT("UiFightEnergyPoint"),
        TEXT("AffixIconJiankangPojiaEmpty"), TEXT("HpCountx"), TEXT("HpCount2"), TEXT("HpCount3"),
        TEXT("HpCount4"), TEXT("HpCount5")
    };
    static_assert(UE_ARRAY_COUNT(Names) == NanamiEnemyUI::TextureCount);
    const FString Path = TEXT("/Game/Characters/Nanami/Startrail/UI/Enemy/");
    for (const TCHAR* Name : Names)
    {
        const FString Package = Path + TEXT("T_") + Name;
        if (!FPackageName::DoesPackageExist(Package)) return;
        ConstructorHelpers::FObjectFinder<UTexture2D> Asset(*Package);
        if (!Asset.Succeeded()) return;
        EnemyTextures.Add(Asset.Object);
    }
    const FString FontPackage = Path + TEXT("FF_FontZh");
    if (!FPackageName::DoesPackageExist(FontPackage)) return;
    ConstructorHelpers::FObjectFinder<UFontFace> Face(*FontPackage);
    EnemyTypeface = Face.Object;
}

void UNanamiAbilityWidget::ConfigureEnemy(UCanvasPanel& Root)
{
    using namespace NanamiEnemyUI;
    if (!EnemyTypeface || EnemyTextures.Num() != TextureCount || !EnemyImages.IsEmpty()) return;
    auto Add = [&Root](UWidget& Widget, int32 Order)
    {
        Widget.SetVisibility(ESlateVisibility::Collapsed);
        Widget.SetPixelSnapping(EWidgetPixelSnapping::Disabled);
        auto* Placement = Root.AddChildToCanvas(&Widget);
        Placement->SetAnchors(FAnchors(.5f, 0.f));
        Placement->SetAlignment(FVector2D(.5, .5));
        Placement->SetZOrder(Order);
        return Placement;
    };
    static const FName PartNames[] = {
        TEXT("EnemyHpBg"), TEXT("EnemyNextHp"), TEXT("EnemyDynamicHp"), TEXT("EnemyCurHp"),
        TEXT("EnemyLeftPoint"), TEXT("EnemyRightPoint"), TEXT("EnemyTimes"), TEXT("EnemyHpCount"),
        TEXT("EnemyArmorSlot")
    };
    static_assert(UE_ARRAY_COUNT(PartNames) == PartCount);
    for (int32 Index = 0; Index < PartCount; ++Index)
    {
        UImage* Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), PartNames[Index]);
        Add(*Image, 20);
        EnemyImages.Add(Image);
    }
    const auto Font = MakeShared<FCompositeFont>();
    const FName Regular(TEXT("Regular"));
    auto& Entry = Font->DefaultTypeface.Fonts.AddDefaulted_GetRef();
    Entry.Name = Regular;
    Entry.Font = FFontData(EnemyTypeface);
    auto Label = [&](const FVector2D& Center, float Pixels)
    {
        UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>();
        Text->SetFont(FSlateFontInfo(Font, Pixels * .75f, Regular));
        Text->SetJustification(ETextJustify::Center);
        Text->SetColorAndOpacity(FSlateColor(FLinearColor::White));
        auto* Placement = Add(*Text, 22);
        Text->SetPixelSnapping(EWidgetPixelSnapping::SnapToPixel);
        Placement->SetAutoSize(true);
        Placement->SetPosition(Center);
        return Text;
    };
    EnemyName = Label({Top.X, 18.75}, 30.f * float(Scale));
    EnemyName->SetText(FText::FromString(TEXT("园丁（基础型）")));
    EnemyName->SetShadowColorAndOpacity({0.f, 0.f, 0.f, .509804f});
    EnemyName->SetShadowOffset(FVector2D(1., 3.) * Scale);
    HeatName = Label(FVector2D::ZeroVector, 12.f);
    UE_LOG(LogTemp, Display, TEXT("ENEMY HUD bound npc=92210 count=%d textures=%d font=%s"),
        Segments, EnemyTextures.Num(), *EnemyTypeface->GetName());
}

void UNanamiAbilityWidget::RefreshEnemy(const ANanamiTrainingTarget* Target)
{
    using namespace NanamiEnemyUI;
    if (EnemyImages.Num() != PartCount) return;
    if (!Target)
    {
        DisplayedEnemy.Reset();
        EnemyAffixes.Reset();
        EnemyName->SetVisibility(ESlateVisibility::Collapsed);
        HeatName->SetVisibility(ESlateVisibility::Collapsed);
        for (UImage* Image : EnemyImages) Image->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    const int32 MaxHP = Target->GetMaxHealth();
    const int32 HP = Target->GetHealth();
    const double Ratio = double(HP) / MaxHP;
    const int32 Count = Bars(HP, MaxHP);
    const bool bNew = DisplayedEnemy.Get() != Target || DisplayedPlacement != Target->GetPlacementSerial();
    if (bNew)
    {
        DisplayedEnemy = Target;
        DisplayedPlacement = Target->GetPlacementSerial();
        EnemyAffixes.Reset();
        EnemyShownAt = TrailStart = Now;
        DisplayedHealth = TrailFrom = Ratio;
    }
    // FightConfig.hpTransitionDuration. Retarget the lagging layer from its
    // current position on a multihit. Never carry a stale segment into a respawn.
    const double Trail = FMath::Lerp(TrailFrom, DisplayedHealth, FMath::Clamp((Now - TrailStart) / .8, 0., 1.));
    if (Ratio != DisplayedHealth)
    {
        TrailFrom = Ratio > DisplayedHealth ? Ratio : Trail;
        TrailStart = Now;
        DisplayedHealth = Ratio;
    }
    // UiFightComponent_HpTopNormalEnable, 60 Hz. The root moves from -6 to -16
    // over 15 frames, while the Hp canvas fades in over the first 20 frames.
    const double Age = Now - EnemyShownAt;
    const float Alpha = float(FMath::SmoothStep(0., 20. / 60., Age));
    const double Rise = 10. * Scale * (FMath::SmoothStep(0., .25, Age) - 1.);
    const double SinceHit = Now - Target->GetLastDamageTime();
    const double Shake = SinceHit < .2 ? 3. * Scale * (1. - SinceHit / .2) * FMath::Sin(SinceHit * 20. * UE_PI) : 0.;
    const FVector2D Center = Top + FVector2D(0., Rise + Shake);
    uint32 Visible = 0;
    auto Show = [&](int32 Index, int32 Texture, FVector2D At, FVector2D Size,
                    FLinearColor Tint = FLinearColor::White, double Portion = 1.)
    {
        Portion = FMath::Clamp(Portion, 0., 1.);
        if (Portion <= 0.) return;
        Visible |= 1u << Index;
        UImage* Image = EnemyImages[Index];
        Tint.A *= Alpha;
        if (Image->GetBrush().GetResourceObject() != EnemyTextures[Texture]) Image->SetBrushFromTexture(EnemyTextures[Texture]);
        if (Image->GetColorAndOpacity() != Tint) Image->SetColorAndOpacity(Tint);
        // Only the solid FightSekuai layers are resized.
        At.X -= Size.X * (1. - Portion) * .5;
        Size.X *= Portion;
        auto* Placement = CastChecked<UCanvasPanelSlot>(Image->Slot);
        if (Placement->GetPosition() != At) Placement->SetPosition(At);
        if (Placement->GetSize() != Size) Placement->SetSize(Size);
        if (!Image->IsVisible()) Image->SetVisibility(ESlateVisibility::HitTestInvisible);
    };

    EnemyName->SetVisibility(ESlateVisibility::HitTestInvisible);
    EnemyName->SetRenderOpacity(Alpha);
    EnemyName->SetRenderTranslation({0., Rise});
    Show(Base, TopBG, Center, TopSize, {1,1,1,.472f});
    if (Count > 1) Show(Next, Solid, Center, TopSize, {1,1,1,.353f});
    Show(Damage, Solid, Center, TopSize, {1,.045f,.045f,.528f}, Trail * Segments - (Count - 1));
    Show(Current, Solid, Center, TopSize, FLinearColor::White, Ratio * Segments - (Count - 1));
    Show(LeftPoint, EndPoint, Center + FVector2D(-355.4, -4.6) * Scale, {2.*Scale, 2.*Scale});
    Show(RightPoint, EndPoint, Center + FVector2D(355.6, -4.7) * Scale, {2.*Scale, 2.*Scale});
    if (Count > 1)
    {
        const FVector2D GlyphSize = FVector2D(76., 108.) * (.2 * Scale);
        Show(Prefix, Times, {218., 32.25 + Rise}, GlyphSize);
        Show(Number, Two + Count - 2, {228., 32.25 + Rise}, GlyphSize);
    }
    // PanelZhuangjiaDebuff is distinct from the ordinary armor reduction (100087).
    EnemyArmorCenter = {262., Top.Y + Rise};
    if (!Target->GetStatus().Special.IsActive() || AffixTextures.IsEmpty())
        Show(ArmorSlot, EmptyArmor, EnemyArmorCenter, {40.5, 40.5});

    for (int32 I = 0; I < PartCount; ++I)
        if (!(Visible & (1u << I)) && EnemyImages[I]->IsVisible())
            EnemyImages[I]->SetVisibility(ESlateVisibility::Collapsed);
}
