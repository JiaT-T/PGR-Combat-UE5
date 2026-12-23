#include "UI/NanamiAbilityWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Character/PGRCombatCharacter.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Rendering/DrawElements.h"
#include "UI/NanamiBurnEffect.h"

namespace
{
    // Clip the source texture like Image.Filled/Radial360. Only the start, the four
    // corners crossed by the sweep and the end are needed. The texture owns both edges.
    void PaintSector(const UImage* Image, FSlateWindowElementList& Draw, int32 Layer,
        const FWidgetStyle& Style, float Start, float End, float Opacity)
    {
        if (!Image || !Image->IsVisible() || End <= Start || !Image->GetBrush().GetResourceObject()) return;
        const FGeometry& G = Image->GetPaintSpaceGeometry();
        const FVector2f Size(G.GetLocalSize());
        if (Size.X <= 0 || Size.Y <= 0) return;
        FSlateBrush Brush = Image->GetBrush();
        Brush.DrawAs = ESlateBrushDrawType::Image;
        const auto& Handle = Brush.GetRenderingResource(Size, G.GetAccumulatedLayoutTransform().GetScale());
        FLinearColor Tint = Style.GetColorAndOpacityTint() * Brush.GetTint(Style);
        Tint.A *= Opacity;
        const FColor Color = Tint.ToFColorSRGB();
        TArray<FSlateVertex> Vertices;
        TArray<SlateIndex> Indices;
        Vertices.Reserve(7);
        Indices.Reserve(15);
        auto Vertex = [&](FVector2f UV)
        {
            Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
                G.GetAccumulatedRenderTransform(), UV * Size, UV, Color));
        };
        auto Edge = [&](float Degrees)
        {
            float Sin, Cos;
            FMath::SinCos(&Sin, &Cos, FMath::DegreesToRadians(Degrees));
            const FVector2f V(Sin, -Cos);
            Vertex(FVector2f(.5f, .5f) + V * (.5f / FMath::Max(FMath::Abs(Sin), FMath::Abs(Cos))));
        };
        Vertex(FVector2f(.5f, .5f));
        Edge(Start);
        for (float Corner = -135.f; Corner < End; Corner += 90.f)
            if (Corner > Start) Edge(Corner);
        Edge(End);
        for (int32 I = 2; I < Vertices.Num(); ++I)
        {
            Indices.Add(0);
            Indices.Add(I - 1);
            Indices.Add(I);
        }
        FSlateDrawElement::MakeCustomVerts(Draw, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
    }
}

UButton* UNanamiAbilityWidget::BindPressArea(UWidget* Image, FName Name)
{
    if (!Image || !WidgetTree) return nullptr;
    if (auto* Existing = Cast<UButton>(GetWidgetFromName(Name))) return Existing;
    auto* Panel = Cast<UCanvasPanel>(Image->GetParent());
    const auto* Placement = Cast<UCanvasPanelSlot>(Image->Slot);
    if (!Panel || !Placement) return nullptr;

    auto* Button = WidgetTree->ConstructWidget<UNanamiHudButton>(UNanamiHudButton::StaticClass(), Name);
    FSlateBrush Empty;
    Empty.DrawAs = ESlateBrushDrawType::NoDrawType;
    FButtonStyle Style;
    Style.SetNormal(Empty).SetHovered(Empty).SetPressed(Empty).SetDisabled(Empty);
    Button->SetStyle(Style);
    auto* Area = Panel->AddChildToCanvas(Button);
    Area->SetLayout(Placement->GetLayout());
    Area->SetZOrder(Placement->GetZOrder() + 10);
    for (UWidget* Parent = Panel; Parent; Parent = Parent->GetParent())
        if (Parent->GetVisibility() == ESlateVisibility::HitTestInvisible)
            Parent->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    return Button;
}

UImage* UNanamiAbilityWidget::AddActionEffect(UImage* Icon, FName Name, UTexture2D* Texture, int32 ZOrder)
{
    if (!Icon || !Texture) return nullptr;
    auto* Panel = CastChecked<UCanvasPanel>(Icon->GetParent());
    const auto* Placement = CastChecked<UCanvasPanelSlot>(Icon->Slot);
    auto* Effect = WidgetTree->ConstructWidget<UNanamiBurnEffect>(UNanamiBurnEffect::StaticClass(), Name);
    Effect->SetBrushFromTexture(Texture);
    Effect->SetVisibility(ESlateVisibility::Collapsed);
    auto* SlotFX = Panel->AddChildToCanvas(Effect);
    SlotFX->SetLayout(Placement->GetLayout());
    SlotFX->SetZOrder(ZOrder);
    return Effect;
}

void UNanamiAbilityWidget::ConfigureActionButtons()
{
    YellowOrbButton = BindPressArea(YellowOrbIcon, TEXT("RuntimeYellowOrbButton"));
    if (auto* Button = BindPressArea(GetWidgetFromName(TEXT("DodgeBackground")), TEXT("RuntimeDodgeButton")))
        Button->OnPressed.AddUniqueDynamic(this, &ThisClass::OnDodgePressed);
    if (auto* Button = BindPressArea(RedOrbIcon, TEXT("RuntimeRedOrbButton")))
        Button->OnPressed.AddUniqueDynamic(this, &ThisClass::OnRedPressed);
    if (auto* Button = BindPressArea(BlueOrbIcon, TEXT("RuntimeBlueOrbButton")))
        Button->OnPressed.AddUniqueDynamic(this, &ThisClass::OnBluePressed);

    if (DodgeRim)
    {
        // UiFightNpcPortraitV30/DodgeButton, ImgDodgeBarBg and ImgDodgeBar share FightBtnSlid.
        DodgeRim->SetRenderScale(FVector2D(193. / 184., 193. / 184.));
        DodgeRim->SetColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 80.f / 255.f));
        DodgeRim->SetRenderOpacity(1.f);
        if (!DodgeDepleted)
            DodgeDepleted = AddActionEffect(DodgeRim, TEXT("DodgeDepletedEffect"), DodgeDepletedTexture, 4);
        // DodgeButton/DepletedEffect/FxUiShanbi02V30. Root's 0.9 scale is baked into the 250-unit tile.
        if (DodgeDepleted) DodgeDepleted->SetRenderScale(FVector2D(250. / 184., 250. / 184.));
    }
    if (DodgeCharge)
    {
        // 154-unit ready indicator inside the 193-unit energy bar.
        CastChecked<UCanvasPanelSlot>(DodgeCharge->Slot)->SetSize(FVector2D(108., 108.));
    }
    for (UImage* Arc : { RedOrbTriplePing.Get(), BlueOrbTriplePing.Get() })
    {
        FSlateBrush Brush = Arc->GetBrush();
        Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
        Arc->SetBrush(Brush);
        CastChecked<UCanvasPanelSlot>(Arc->Slot)->SetSize(FVector2D(102., 102.));
    }
    if (!RedMatrix) RedMatrix = AddActionEffect(RedOrbIcon, TEXT("RedMatrixEffect"), MatrixTexture, 2);
    if (!BlueMatrix) BlueMatrix = AddActionEffect(BlueOrbIcon, TEXT("BlueMatrixEffect"), MatrixTexture, 2);
    // The 288-unit capture includes the glow. In the 960x432 reference the
    // outer stroke spans about 60 px, just inside the white stock segments.
    for (UImage* Ring : { RedMatrix.Get(), BlueMatrix.Get() })
        if (Ring) CastChecked<UCanvasPanelSlot>(Ring->Slot)->SetSize(FVector2D(180., 180.));
}

void UNanamiAbilityWidget::OnDodgePressed()
{
    if (auto* Player = Cast<APGRCombatCharacter>(GetOwningPlayerPawn()); Player && !UltimateCinematicInstance)
        Player->OnCombatInput(ECombatCommand::Dodge, ECombatInputPhase::Pressed);
}

void UNanamiAbilityWidget::OnRedPressed()
{
    if (auto* Player = Cast<APGRCombatCharacter>(GetOwningPlayerPawn()); Player && !UltimateCinematicInstance)
        Player->OnCombatInput(ECombatCommand::RedOrb, ECombatInputPhase::Pressed);
}

void UNanamiAbilityWidget::OnBluePressed()
{
    if (auto* Player = Cast<APGRCombatCharacter>(GetOwningPlayerPawn()); Player && !UltimateCinematicInstance)
        Player->OnCombatInput(ECombatCommand::BlueOrb, ECombatInputPhase::Pressed);
}

void UNanamiAbilityWidget::RefreshActionRings(double Now)
{
    const auto* Combat = UltimateSource.Get();
    const auto* Orbs = OrbSource.Get();
    const bool bAlive = Combat && Combat->GetCurrentLife() > 0.f;
    if (DodgeDepleted)
    {
        const auto Elapsed = bAlive && !ActivePreview ? Combat->GetDodgeDepletionElapsed() : TOptional<double>();
        DodgeDepleted->SetVisibility(Elapsed ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        if (Elapsed)
        {
            // Original Enable (25 frames) plays once, then Loop (60 frames) repeats.
            // Read the spend clock so a blocked press or a hidden HUD cannot restart it.
            constexpr int32 EnableFrames = 25, LoopFrames = 60;
            const int32 Frame = FMath::FloorToInt(Elapsed.GetValue() * 60.);
            const int32 Tile = Frame < EnableFrames ? Frame : EnableFrames + (Frame - EnableFrames) % LoopFrames;
            CastChecked<UNanamiBurnEffect>(DodgeDepleted)->SelectTile(Tile, 10, 9);
        }
    }
    if (!Combat || !Orbs || ActivePreview) return;
    // 84047: positive energy and CheckPassTime(1000005). Ordinary dodges leave this ready.
    const bool bReady = bAlive && Combat->GetDodgeDisplayFraction() > 0.f && Orbs->GetMatrixCooldown() <= 0.f;
    if (DodgeCharge)
    {
        DodgeCharge->SetVisibility(bReady ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        // The two symmetric arcs repeat after roughly four seconds in GP.mp4.
        if (bReady) DodgeCharge->SetRenderTransformAngle(-float(FMath::Fmod(Now, 8.) * 45.));
    }

    // 100072000 PlayBallExEffect. The shared grant can survive the end of slow motion.
    const auto State = Orbs->GetOrbState();
    const bool bGranted = bAlive && (State.bRedTriplePing || State.bBlueTriplePing);
    if (!bGranted) MatrixStartedAt = -1.;
    else if (MatrixStartedAt < 0.) MatrixStartedAt = Now;
    const bool bUsable = bGranted && FormSource.IsValid() && FormSource->CanUseRedBlueOrbs();
    auto Update = [&](UImage* Image, bool bAvailable)
    {
        if (!Image) return;
        const bool bShow = bUsable && bAvailable;
        Image->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        if (!bShow) return;
        // NpcSkillBall 130801/130802, both icon variants. One period at 60 Hz.
        const int32 Frame = FMath::FloorToInt((Now - MatrixStartedAt) * 60.) % 30;
        CastChecked<UNanamiBurnEffect>(Image)->SelectTile(Frame, 6, 5);
    };
    // 长按黄球演示约 6s：红 1 蓝 0 时，两圈同时亮。库存只决定白弧与二段能否支付。
    Update(RedMatrix, State.bRedTriplePing);
    Update(BlueMatrix, State.bBlueTriplePing);
}

void UNanamiAbilityWidget::PaintActionRings(FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style) const
{
    if (!UltimateSource.IsValid()) return;
    PaintSector(DodgeRim, Draw, Layer, Style, 0.f, 360.f * UltimateSource->GetDodgeDisplayFraction(), .803f);
    // Cut in the transparent gaps of the retained three-segment texture, from top to left.
    constexpr float Start[] = { 30.f, -18.f, -65.f, -110.f };
    PaintSector(RedOrbTriplePing, Draw, Layer, Style, Start[RedSegments], 30.f, .98f);
    PaintSector(BlueOrbTriplePing, Draw, Layer, Style, Start[BlueSegments], 30.f, .98f);
}
