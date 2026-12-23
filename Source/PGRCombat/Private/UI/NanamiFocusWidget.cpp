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
        const FLinearColor Up = FLinearColor::FromSRGBColor(FColor(0, 0, 0, 40));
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

    // UiFightNpcPortraitV30/SafeAreaContentPane. The existing action row
    // maps the 210-unit spacing to 147. Preserve Focus relative to Dodge.
    constexpr double K = 147. / 210.;
    const FVector2D DodgeCenter(-271., -94.);
    const FVector2D Offset(1632. - 1582., 111. - 519.);
    FocusButton = WidgetTree->ConstructWidget<UNanamiHudButton>(UNanamiHudButton::StaticClass(), TEXT("FocusButton"));
    auto* Placement = Root->AddChildToCanvas(FocusButton);
    Placement->SetAnchors(FAnchors(1.f, 1.f));
    Placement->SetAlignment(FVector2D(.5, .5));
    Placement->SetPosition(DodgeCenter + K * Offset);
    Placement->SetSize(FVector2D(120., 120.) * K);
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
    Icon->SetDesiredSizeOverride(FVector2D(80., 80.) * K);
    auto* GlyphSlot = CastChecked<UButtonSlot>(FocusButton->AddChild(Icon));
    GlyphSlot->SetHorizontalAlignment(HAlign_Center);
    GlyphSlot->SetVerticalAlignment(VAlign_Center);
    GlyphSlot->SetPadding(FMargin(0.f));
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
    const float Next = FMath::FInterpConstantTo(FocusPressedAlpha, FocusButton->IsPressed() ? 1.f : 0.f, DeltaTime, 10.f);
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
