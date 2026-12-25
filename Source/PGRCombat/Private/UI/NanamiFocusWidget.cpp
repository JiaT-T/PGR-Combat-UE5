#include "UI/NanamiAbilityWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Camera/TrainingPlayerController.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
    FLinearColor ButtonTint(float Alpha)
    {
        // FocusButton/Bg is present. In idle gameplay its black disc reduces
        // local brightness by ~1%. Keep the prefab's blue press and 0.1 s fade.
        const FLinearColor Up(0.f, 0.f, 0.f, .01f);
        const FLinearColor Down = FLinearColor::FromSRGBColor(FColor(15, 112, 188, 40));
        return FMath::Lerp(Up, Down, Alpha);
    }
}

void UNanamiAbilityWidget::ConfigureFocus()
{
    int32 ShowButton = 1; // ClientConfig.DefaultFocusButton
    FParse::Value(FCommandLine::Get(), TEXT("PGRFocusButton="), ShowButton);
    bFocusOnBackground = ShowButton == 0 && !ActivePreview;
    if (bFocusOnBackground || FocusButton || ActivePreview || !FocusBackground || !FocusGlyph || !WidgetTree) return;
    auto* Root = Cast<UCanvasPanel>(WidgetTree->RootWidget);
    if (!Root) return;

    // UiFightNpcPortraitV30/FocusButton. The live layout places the center
    // at (1067.75, 165.5) in 1280x576. Retain the bottom-right safe-area anchor.
    constexpr double K = 147. / 210.;
    constexpr double ButtonSize = 120. * K;
    constexpr double GlyphSize = 80. * K;
    FocusButton = WidgetTree->ConstructWidget<UNanamiHudButton>(UNanamiHudButton::StaticClass(), TEXT("FocusButton"));
    auto* Placement = Root->AddChildToCanvas(FocusButton);
    Placement->SetAnchors(FAnchors(1.f, 1.f));
    Placement->SetAlignment(FVector2D(.5, .5));
    Placement->SetPosition(FVector2D(-239., -462.));
    Placement->SetSize(FVector2D(ButtonSize, ButtonSize));
    FocusButton->SetPixelSnapping(EWidgetPixelSnapping::Disabled);
    Placement->SetZOrder(10);

    FSlateBrush Back;
    Back.DrawAs = ESlateBrushDrawType::Image;
    Back.SetResourceObject(FocusBackground);
    FButtonStyle Style;
    Style.SetNormal(Back).SetHovered(Back).SetPressed(Back).SetDisabled(Back);
    Style.SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f));
    FocusButton->SetStyle(Style);
    FocusButton->SetBackgroundColor(ButtonTint(0.f));
    FocusButton->SetClickMethod(EButtonClickMethod::DownAndUp);
    FocusButton->SetTouchMethod(EButtonTouchMethod::DownAndUp);

    auto* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("FocusIcon"));
    Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
    Icon->SetBrushFromTexture(FocusGlyph);
    Icon->SetPixelSnapping(EWidgetPixelSnapping::Disabled);
    Icon->SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, .30f));
    // Arrange the 80-unit child inside the 120-unit hit area. A centered
    // image can otherwise fall back to the brush's 32-unit desired size.
    auto* GlyphSlot = CastChecked<UButtonSlot>(FocusButton->AddChild(Icon));
    GlyphSlot->SetHorizontalAlignment(HAlign_Fill);
    GlyphSlot->SetVerticalAlignment(VAlign_Fill);
    GlyphSlot->SetPadding(FMargin((ButtonSize - GlyphSize) * .5));
    FocusButton->OnPressed.AddUniqueDynamic(this, &ThisClass::OnFocusPressed);
    FocusButton->OnReleased.AddUniqueDynamic(this, &ThisClass::OnFocusReleased);
    FocusButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OnFocusClicked);
}

void UNanamiAbilityWidget::OnFocusPressed()
{
    FocusDownAt = GetWorld()->GetTimeSeconds();
    bFocusClick = false;
}

void UNanamiAbilityWidget::OnFocusReleased()
{
    if (FocusDownAt < 0.) return;
    bFocusClick = GetWorld()->GetTimeSeconds() - FocusDownAt < NanamiTargeting::HoldSeconds;
    FocusDownAt = -1.;
    if (!bFocusClick)
        if (auto* PC = Cast<ATrainingPlayerController>(GetOwningPlayer())) PC->ReleaseFocus();
}

void UNanamiAbilityWidget::OnFocusClicked()
{
    // Pointer-up outside, lost capture and release after a long press cannot cycle.
    if (!bFocusClick) return;
    bFocusClick = false;
    if (auto* PC = Cast<ATrainingPlayerController>(GetOwningPlayer())) PC->TapFocus();
}

void UNanamiAbilityWidget::RefreshFocus(float DeltaTime)
{
    if (FocusDownAt >= 0. && GetWorld()->GetTimeSeconds() - FocusDownAt >= NanamiTargeting::HoldSeconds)
        OnFocusReleased();
    if (!FocusButton) return;
    // XUiButtonEffectColor.IgnoreTimeScale. Use the undilated game frame
    // even during fixed-step replays, where Slate may tick faster than the game.
    const UWorld* World = GetWorld();
    const float FrameSeconds = World ? World->GetTime().GetDeltaRealTimeSeconds() : DeltaTime;
    const float Next = FMath::FInterpConstantTo(FocusPressedAlpha, FocusButton->IsPressed() ? 1.f : 0.f, FrameSeconds, 10.f);
    if (Next != FocusPressedAlpha)
    {
        FocusPressedAlpha = Next;
        FocusButton->SetBackgroundColor(ButtonTint(Next));
    }
}

// FocusType2/3. With the button switched off only a blank part of the
// fight viewport is eligible. Use the real pointer, including on release.
bool UNanamiAbilityWidget::InFocusBackground(const FVector2D& ScreenPoint) const
{
    if (!bFocusOnBackground || !PlayerLayer || !PlayerLayer->IsVisible()) return false;
    const FGeometry& Layout = PlayerLayer->GetCachedGeometry();
    if (!Layout.IsUnderLocation(ScreenPoint)) return false;
    const FVector2D Point = Layout.AbsoluteToLocal(ScreenPoint);
    // UiFightJoystickV30/PanelJoystick: (295,295), 280 + 310 stretch,
    // lower left. Match the same 147/210 layout scale as the focus glyph.
    constexpr double Scope = (280. + 310.) * (147. / 210.);
    if (Point.X < Scope && Layout.GetLocalSize().Y - Point.Y < Scope) return false;
    for (const FName Name : {FName(TEXT("ActionButtons")), FName(TEXT("SignalOrbs")), FName(TEXT("StartrailCore")),
        FName(TEXT("PlayerVitals")), FName(TEXT("EnemyHpBg")), FName(TEXT("EnemyArmorSlot"))})
    {
        const UWidget* Area = GetWidgetFromName(Name);
        if (Area && Area->IsVisible() && Area->GetCachedGeometry().IsUnderLocation(ScreenPoint)) return false;
    }
    return true;
}

FReply UNanamiAbilityWidget::BackgroundPointer(const FPointerEvent& Event, bool bDown)
{
    const int32 Id = Event.GetPointerIndex();
    if (!Event.IsTouchEvent() && Event.GetEffectingButton() != EKeys::LeftMouseButton)
        return FReply::Unhandled();
    if (bDown)
    {
        // Keep the ordinary left-button attack when the Alt cursor is off.
        if (!Event.IsTouchEvent() && (!GetOwningPlayer() || !GetOwningPlayer()->bShowMouseCursor))
            return FReply::Unhandled();
        if (FocusPointer != INDEX_NONE || !InFocusBackground(Event.GetScreenSpacePosition())) return FReply::Unhandled();
        FocusPointer = Id;
        OnFocusPressed();
        return FReply::Handled().CaptureMouse(TakeWidget());
    }
    if (Id != FocusPointer) return FReply::Unhandled();
    FocusPointer = INDEX_NONE;
    OnFocusReleased();
    if (InFocusBackground(Event.GetScreenSpacePosition())) OnFocusClicked();
    return FReply::Handled().ReleaseMouseCapture();
}

FReply UNanamiAbilityWidget::NativeOnTouchStarted(const FGeometry& Geometry, const FPointerEvent& Event)
{
    return bFocusOnBackground ? BackgroundPointer(Event, true) : Super::NativeOnTouchStarted(Geometry, Event);
}

FReply UNanamiAbilityWidget::NativeOnTouchEnded(const FGeometry& Geometry, const FPointerEvent& Event)
{
    return bFocusOnBackground ? BackgroundPointer(Event, false) : Super::NativeOnTouchEnded(Geometry, Event);
}

FReply UNanamiAbilityWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    return bFocusOnBackground ? BackgroundPointer(Event, true) : Super::NativeOnMouseButtonDown(Geometry, Event);
}

FReply UNanamiAbilityWidget::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
    return bFocusOnBackground ? BackgroundPointer(Event, false) : Super::NativeOnMouseButtonUp(Geometry, Event);
}

void UNanamiAbilityWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& Event)
{
    if (FocusPointer != INDEX_NONE)
    {
        FocusPointer = INDEX_NONE;
        FocusDownAt = -1.;
        bFocusClick = false;
    }
    Super::NativeOnMouseCaptureLost(Event);
}
