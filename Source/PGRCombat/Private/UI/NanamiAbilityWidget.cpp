#include "UI/NanamiAbilityWidget.h"
#include "Misc/PackageName.h"
#include "UI/NanamiHudPreview.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Motion/CombatMotionComponent.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Styling/SlateTypes.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Widgets/Layout/SDPIScaler.h"

UNanamiAbilityWidget::UNanamiAbilityWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    if (FPackageName::DoesPackageExist(TEXT("/Game/Characters/Nanami/Startrail/UI/Classic/Textures/T_Ultimate51")))
    {
        static const ConstructorHelpers::FObjectFinder<UTexture2D> NormalIcon(TEXT("/Game/Characters/Nanami/Startrail/UI/Classic/Textures/T_Ultimate51.T_Ultimate51"));
        UltimateNormalTexture = NormalIcon.Object;
    }
    if (FPackageName::DoesPackageExist(TEXT("/Game/Characters/Nanami/Startrail/UI/Classic/Textures/T_Ultimate52")))
    {
        static const ConstructorHelpers::FObjectFinder<UTexture2D> EmblemIcon(TEXT("/Game/Characters/Nanami/Startrail/UI/Classic/Textures/T_Ultimate52.T_Ultimate52"));
        UltimateEmblemTexture = EmblemIcon.Object;
    }
}

namespace
{
    // 把只读 HUD 元素切换为可见或隐藏，保持游戏视口接收点击。
    ESlateVisibility DisplayWhen(bool bDisplayed)
    {
        return bDisplayed ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
    }

    float DodgeClipPulse(float Time, float FadeAt, float FadeOut, float Rise, float Dim, float Half, float Full)
    {
        const float Times[] = {FadeAt, FadeOut, Rise, Dim, Half, Full};
        const float Values[] = {1.f, 0.f, 1.f, .2f, .5f, 1.f};
        for (int32 Index = 1; Index < UE_ARRAY_COUNT(Times); ++Index)
        {
            if (Time <= Times[Index])
            {
                const float T = FMath::GetMappedRangeValueClamped(
                    FVector2f(Times[Index - 1], Times[Index]), FVector2f(0.f, 1.f), Time);
                return FMath::Lerp(Values[Index - 1], Values[Index], FMath::SmoothStep(0.f, 1.f, T));
            }
        }
        return 1.f;
    }

    void ApplyBakedFrame(UImage* Image, int32 Frame, int32& CachedFrame, float HeightWithinTile)
    {
        if (!Image) return;
        if (Frame < 0)
        {
            if (Image->GetVisibility() != ESlateVisibility::Collapsed) Image->SetVisibility(ESlateVisibility::Collapsed);
            CachedFrame = INDEX_NONE;
            return;
        }
        if (CachedFrame != Frame || Image->GetVisibility() == ESlateVisibility::Collapsed)
        {
            const float X = static_cast<float>(Frame % 8) / 8.f;
            const float Y = static_cast<float>(Frame / 8) / 8.f;
            const float HalfTexelX = HeightWithinTile < 1.f ? 0.5f / 2048.f : 0.5f / 1024.f;
            constexpr float HalfTexelY = 0.5f / 1024.f;
            FSlateBrush Brush = Image->GetBrush();
            Brush.SetUVRegion(FBox2f(FVector2f(X + HalfTexelX, Y + HalfTexelY),
                FVector2f(X + 0.125f - HalfTexelX, Y + HeightWithinTile * 0.125f - HalfTexelY)));
            Image->SetBrush(Brush);
            Image->SetVisibility(ESlateVisibility::HitTestInvisible);
            CachedFrame = Frame;
        }
    }

    void ApplyResourceFill(UImage* Image, float Fraction, bool bVisible)
    {
        if (!Image)
        {
            return;
        }
        const bool bFilled = bVisible && Fraction > 0.f;
        Image->SetVisibility(DisplayWhen(bFilled));
        if (!bFilled)
        {
            return;
        }
        FSlateBrush Brush = Image->GetBrush();
        Brush.SetUVRegion(FBox2f(FVector2f::ZeroVector, FVector2f(Fraction, 1.f)));
        Image->SetBrush(Brush);
        Image->SetRenderTransformPivot(FVector2D(0.f, 0.5f));
        Image->SetRenderScale(FVector2D(Fraction, 1.f));
    }

    const FLinearColor ShieldColor(.075f, .69f, .92f, 1.f);

    // Use the child's paint geometry so the rings follow the canvas anchors, viewport scale and DPI.
    void DrawArc(FSlateWindowElementList& Draw, int32 Layer, const UWidget* Target, float Radius,
        float Start, float Span, float Width, const FLinearColor& Color)
    {
        if (!Target || !Target->IsVisible() || FMath::IsNearlyZero(Span)) return;
        const FGeometry& Geometry = Target->GetPaintSpaceGeometry();
        const FVector2f Center = FVector2f(Geometry.GetLocalSize()) * .5f;
        if (Center.X <= 0.f || Center.Y <= 0.f) return;
        const int32 Steps = FMath::Max(2, FMath::CeilToInt(FMath::Abs(Span) / 5.f));
        TArray<FVector2f> Points;
        Points.Reserve(Steps + 1);
        for (int32 Index = 0; Index <= Steps; ++Index)
        {
            const float Angle = FMath::DegreesToRadians(Start + Span * Index / Steps);
            Points.Add(Center + Radius * FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)));
        }
        FSlateDrawElement::MakeLines(Draw, Layer, Geometry.ToPaintGeometry(), MoveTemp(Points),
            ESlateDrawEffect::None, Color, true, Width);
    }

    // 保留同一个画布槽，只替换库存弧的静态贴图。
    void SetPreviewArc(UImage* Image, UTexture2D* Texture)
    {
        if (Image)
        {
            Image->SetBrushFromTexture(Texture);
            Image->SetVisibility(DisplayWhen(Texture != nullptr));
        }
    }
}

// 让子画布占满物理视口，窄屏下等比缩小后仍然可以贴近四个边缘。
TSharedRef<SWidget> UNanamiAbilityWidget::RebuildWidget()
{
    return SNew(SDPIScaler)
        .DPIScale_UObject(this, &ThisClass::GetClassicLayoutScale)
        [Super::RebuildWidget()];
}

// Unity 以 1440×648 设计。较窄的视口按宽度适配，保护中下方的资源条。
float UNanamiAbilityWidget::GetClassicLayoutScale() const
{
    const UWorld* World = GetWorld();
    if (!World || !World->IsGameWorld() || !World->GetGameViewport())
    {
        return 1.0f;
    }
    const FVector2D Size = UWidgetLayoutLibrary::GetViewportSize(this);
    const float Dpi = UWidgetLayoutLibrary::GetViewportScale(this);
    if (Size.X <= 0 || Size.Y <= 0 || Dpi <= 0.0f)
    {
        return 1.0f;
    }
    return FMath::Min(Size.X / 1440.0, Size.Y / 648.0) / Dpi;
}

// 先监听换人，再显示控制器此刻持有的角色状态。
void UNanamiAbilityWidget::NativeConstruct()
{
    Super::NativeConstruct();
    // Classic 样张的充能扇形不属于任何一种按钮状态。
    if (UltimateCharge)
    {
        UltimateCharge->SetVisibility(ESlateVisibility::Collapsed);
    }
    if (UltimateButton)
    {
        UltimateButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OnUltimateClicked);
    }
    if (UltimateHitArea)
    {
        UltimateHitArea->OnMouseButtonDownEvent.BindDynamic(this, &ThisClass::OnUltimateBackgroundDown);
        UltimateHitArea->OnMouseDoubleClickEvent.BindDynamic(this, &ThisClass::OnUltimateBackgroundDown);
        UltimateHitArea->OnMouseButtonUpEvent.BindDynamic(this, &ThisClass::OnUltimateBackgroundUp);
    }
#if PLATFORM_DESKTOP
    // 桌面端收起整组触屏摇杆，包括底盘和摇杆帽。
    if (UWidget* Joystick = GetWidgetFromName(TEXT("MovementControl")))
    {
        Joystick->SetVisibility(ESlateVisibility::Collapsed);
    }
#endif
    DodgePanel = GetWidgetFromName(TEXT("Dodge"));
    bUseDodgeArcs = DodgePanel && !DodgeRadialAtlas;
    if (bUseDodgeArcs)
    {
        if (DodgeCharge) DodgeCharge->SetVisibility(ESlateVisibility::Collapsed);
        if (UWidget* Rim = GetWidgetFromName(TEXT("DodgeRim"))) Rim->SetVisibility(ESlateVisibility::Collapsed);
    }
    if (!YellowOrbButton && WidgetTree && YellowOrbIcon)
    {
        if (UCanvasPanel* Canvas = Cast<UCanvasPanel>(YellowOrbIcon->GetParent()))
        {
            if (const UCanvasPanelSlot* IconSlot = Cast<UCanvasPanelSlot>(YellowOrbIcon->Slot))
            {
                YellowOrbButton = WidgetTree->ConstructWidget<UNanamiYellowOrbButton>(UNanamiYellowOrbButton::StaticClass(), TEXT("RuntimeYellowOrbButton"));
                FButtonStyle Style;
                FSlateBrush NoDraw;
                NoDraw.DrawAs = ESlateBrushDrawType::NoDrawType;
                Style.SetNormal(NoDraw).SetHovered(NoDraw).SetPressed(NoDraw).SetDisabled(NoDraw);
                YellowOrbButton->SetStyle(Style);
                if (UCanvasPanelSlot* ButtonSlot = Canvas->AddChildToCanvas(YellowOrbButton))
                {
                    ButtonSlot->SetLayout(IconSlot->GetLayout());
                    ButtonSlot->SetAutoSize(false);
                    ButtonSlot->SetZOrder(IconSlot->GetZOrder() + 10);
                    for (UWidget* Parent = Canvas; Parent; Parent = Parent->GetParent())
                    {
                        if (Parent->GetVisibility() == ESlateVisibility::HitTestInvisible)
                        {
                            Parent->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
                        }
                    }
                }
            }
        }
    }
    if (YellowOrbButton)
    {
        YellowOrbButton->OnPressed.AddUniqueDynamic(this, &ThisClass::OnYellowOrbPressed);
        YellowOrbButton->OnReleased.AddUniqueDynamic(this, &ThisClass::OnYellowOrbReleased);
    }
    NativeAxeSweep = Cast<UImage>(GetWidgetFromName(TEXT("NativeFormSweepAxe")));
    NativeSwordSweep = Cast<UImage>(GetWidgetFromName(TEXT("NativeFormSweepSword")));
    NativeUltimateGlowImage = Cast<UImage>(GetWidgetFromName(TEXT("NativeUltimateGlow")));
    if (NativeUltimateGlowImage)
    {
        constexpr double UltimateGlowScale = 2.3;
        NativeUltimateGlowImage->SetRenderTransformPivot(FVector2D(0.5, 0.5));
        NativeUltimateGlowImage->SetRenderScale(FVector2D(UltimateGlowScale, UltimateGlowScale));
        NativeUltimateGlowImage->SetColorAndOpacity(FLinearColor(1.0f, 0.92f, 0.74f, 0.48f));
    }
    FString PreviewName;
    FParse::Value(FCommandLine::Get(), TEXT("NanamiHUDPreview="), PreviewName);
    ActivePreview = nullptr;
    if (PreviewName.Equals(TEXT("Sword"), ESearchCase::IgnoreCase))
    {
        ActivePreview = SwordPreview;
    }
    else if (PreviewName.Equals(TEXT("Axe"), ESearchCase::IgnoreCase))
    {
        ActivePreview = AxePreview;
    }
    ConfigureVitals();
    SetPreviewArc(RedStockArc, ActivePreview ? ActivePreview->RedStockArc.Get() : nullptr);
    SetPreviewArc(BlueStockArc, ActivePreview ? ActivePreview->BlueStockArc.Get() : nullptr);
    RedOrbIcon->SetRenderOpacity(ActivePreview && ActivePreview->RedStock == 0 ? 0.45f : 1.0f);
    BlueOrbIcon->SetRenderOpacity(ActivePreview && ActivePreview->BlueStock == 0 ? 0.45f : 1.0f);
    ControllerSource = GetOwningPlayer();
    if (APlayerController* Player = ControllerSource.Get())
    {
        Player->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::OnPossessedPawnChanged);
        OnPossessedPawnChanged(nullptr, Player->GetPawn());
    }
}

// 从创建时的控制器和最近绑定的角色解除监听。
void UNanamiAbilityWidget::NativeDestruct()
{
    BindUltimateSource(nullptr);
    if (YellowOrbButton)
    {
        YellowOrbButton->OnPressed.RemoveDynamic(this, &ThisClass::OnYellowOrbPressed);
        YellowOrbButton->OnReleased.RemoveDynamic(this, &ThisClass::OnYellowOrbReleased);
    }
    if (UltimateButton)
    {
        UltimateButton->OnClicked.RemoveDynamic(this, &ThisClass::OnUltimateClicked);
    }
    if (UltimateHitArea)
    {
        UltimateHitArea->OnMouseButtonDownEvent.Unbind();
        UltimateHitArea->OnMouseDoubleClickEvent.Unbind();
        UltimateHitArea->OnMouseButtonUpEvent.Unbind();
    }
    if (APlayerController* Player = ControllerSource.Get())
    {
        Player->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::OnPossessedPawnChanged);
    }
    if (UNanamiOrbComponent* Orbs = OrbSource.Get())
    {
        Orbs->OnOrbStateChanged.RemoveDynamic(this, &ThisClass::RefreshOrbs);
    }
    ControllerSource.Reset();
    OrbSource.Reset();
    if (UNanamiFormComponent* Form = FormSource.Get())
    {
        Form->CancelHudYellow();
        Form->OnWeaponFormChanged.RemoveDynamic(this, &ThisClass::RefreshForm);
        Form->OnResourcesChanged.RemoveAll(this);
        Form->OnBlazingEmblemChanged.RemoveAll(this);
    }
    FormSource.Reset();
    Super::NativeDestruct();
}

// 解除上一角色的状态源并立即同步新实例，避免重生后继续显示旧库存。
void UNanamiAbilityWidget::OnPossessedPawnChanged(APawn* OldPawn, APawn* NewPawn)
{
    if (UNanamiOrbComponent* Previous = OrbSource.Get())
    {
        Previous->OnOrbStateChanged.RemoveDynamic(this, &ThisClass::RefreshOrbs);
    }
    UNanamiOrbComponent* Orbs = NewPawn ? NewPawn->FindComponentByClass<UNanamiOrbComponent>() : nullptr;
    if (UNanamiFormComponent* Previous = FormSource.Get())
    {
        Previous->CancelHudYellow();
        Previous->OnWeaponFormChanged.RemoveDynamic(this, &ThisClass::RefreshForm);
        Previous->OnResourcesChanged.RemoveAll(this);
        Previous->OnBlazingEmblemChanged.RemoveAll(this);
    }
    FormSource = NewPawn ? NewPawn->FindComponentByClass<UNanamiFormComponent>() : nullptr;
    BindUltimateSource(NewPawn ? NewPawn->FindComponentByClass<UCombatComponent>() : nullptr);
    if (UNanamiFormComponent* Form = FormSource.Get())
    {
        Form->OnWeaponFormChanged.AddUniqueDynamic(this, &ThisClass::RefreshForm);
        Form->OnResourcesChanged.AddUObject(this, &ThisClass::RefreshResources);
        Form->OnBlazingEmblemChanged.AddUObject(this, &ThisClass::RefreshUltimateIcon);
        RefreshForm(Form->GetWeaponForm());
    }
    OrbSource = Orbs;
    RefreshHudVisibility();
    if (Orbs)
    {
        Orbs->OnOrbStateChanged.AddUniqueDynamic(this, &ThisClass::RefreshOrbs);
        RefreshOrbs(Orbs->GetOrbState());
    }
}

// 界面只观察本地玩家正在控制的战斗组件。
void UNanamiAbilityWidget::BindUltimateSource(UCombatComponent* Source)
{
    if (UCombatComponent* Previous = UltimateSource.Get())
    {
        Previous->OnUltimateSPChanged.RemoveAll(this);
        Previous->OnLifeChanged.RemoveAll(this);
        Previous->OnDodgeInputPressed.RemoveAll(this);
        Previous->OnActionChanged.RemoveDynamic(this, &ThisClass::OnCombatActionChanged);
    }
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(UltimateCinematicTimer);
    }
    UltimateCinematicInstance = 0;
    bFormKnown = false;
    OverloadCountdownStart = -1.0;
    LastOverloadValue = 0;
    bLastOverloadCharged = false;
    LastOverloadDisplayed = INDEX_NONE;
    FormSweepStart = -1.0;
    UltimateGlowStart = -1.0;
    RefreshNativeHudEffects(0.0);
    Vitals = {};
    UltimateSource = Source;
    RefreshDodgePressCue(0.0, true);
    RefreshDodgePresentation(GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0, true);
    if (Source)
    {
        Source->OnUltimateSPChanged.AddUObject(this, &ThisClass::RefreshUltimateAppearance);
        Source->OnLifeChanged.AddUObject(this, &ThisClass::RefreshVitals);
        Source->OnDodgeInputPressed.AddUObject(this, &ThisClass::PlayDodgePressCue);
        Source->OnActionChanged.AddUniqueDynamic(this, &ThisClass::OnCombatActionChanged);
        if (Source->GetActiveInstanceId() != 0)
        {
            OnCombatActionChanged(Source->GetActiveActionId(), Source->GetActiveInstanceId(), ECombatActionEvent::Started);
        }
    }
    RefreshUltimateAppearance();
}

void UNanamiAbilityWidget::RefreshHudVisibility()
{
    const bool bShowHud = OrbSource.IsValid() && UltimateCinematicInstance == 0;
    if (bShowHud && GetVisibility() == ESlateVisibility::Collapsed)
    {
        Vitals = {};
        // 播片期间可能已扣能或切回剑盾，恢复首帧按角色当前状态显示。
        if (const UNanamiFormComponent* Form = FormSource.Get())
        {
            RefreshForm(Form->GetWeaponForm());
        }
        RefreshUltimateAppearance();
    }
    if (!bShowHud && FormSource.IsValid()) FormSource->CancelHudYellow();
    SetVisibility(bShowHud ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UNanamiAbilityWidget::OnCombatActionChanged(FName ActionId, int64 InstanceId, ECombatActionEvent Event)
{
    if (Event == ECombatActionEvent::Started && InstanceId != 0)
    {
        // Original recordings: HUD returns on the closing flash, before the montage recovery.
        const float HideUntil = ActionId == TEXT("Attack51") ? 6.13f
            : ActionId == TEXT("Attack52") ? 4.55f : 0.f;
        if (HideUntil > 0.f)
        {
            UltimateCinematicInstance = InstanceId;
            RefreshDodgePressCue(0.0, true);
            UltimateCinematicEndSeconds = HideUntil;
            SyncUltimateCinematic();
        }
    }
    else if (InstanceId != 0 && InstanceId == UltimateCinematicInstance &&
        (Event == ECombatActionEvent::Completed || Event == ECombatActionEvent::Interrupted ||
         Event == ECombatActionEvent::Chained))
    {
        UltimateCinematicInstance = 0;
        if (UWorld* World = GetWorld())
        {
            World->GetTimerManager().ClearTimer(UltimateCinematicTimer);
        }
        RefreshHudVisibility();
    }
}

void UNanamiAbilityWidget::SyncUltimateCinematic()
{
    const UCombatComponent* Combat = UltimateSource.Get();
    const AActor* Owner = Combat ? Combat->GetOwner() : nullptr;
    const UCombatMotionComponent* Motion = Owner ? Owner->FindComponentByClass<UCombatMotionComponent>() : nullptr;
    const float Position = Motion ? Motion->GetActionMontagePosition() : -1.f;
    if (!Combat || Combat->GetActiveInstanceId() != UltimateCinematicInstance ||
        Position < 0.f || Position >= UltimateCinematicEndSeconds)
    {
        UltimateCinematicInstance = 0;
    }
    RefreshHudVisibility();
    if (UltimateCinematicInstance != 0)
    {
        if (UWorld* World = GetWorld())
        {
            UltimateCinematicTimer = World->GetTimerManager().SetTimerForNextTick(this, &ThisClass::SyncUltimateCinematic);
        }
    }
}

void UNanamiAbilityWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);
    if (const UWorld* World = GetWorld())
    {
        if (Vitals.LifeTime >= 0. || Vitals.ShieldTime >= 0. || Vitals.IsLow())
            AnimateVitals(World->GetTimeSeconds());
        RefreshDodgePresentation(World->GetTimeSeconds(), false);
        RefreshDodgePressCue(World->GetTimeSeconds(), false);
        RefreshNativeHudEffects(World->GetTimeSeconds());
        RefreshOverloadCountdown(World->GetTimeSeconds());
    }
}

void UNanamiAbilityWidget::RefreshNativeHudEffects(double Now)
{
    const int32 Candidate = FormSweepStart < 0.0 ? INDEX_NONE : FMath::FloorToInt((Now - FormSweepStart) * 30.0);
    const int32 SweepFrame = Candidate >= 0 && Candidate < 48 ? Candidate : INDEX_NONE;
    if (SweepFrame < 0) FormSweepStart = -1.0;
    UImage* ActiveSweep = bLastFormWasAxe ? NativeAxeSweep.Get() : NativeSwordSweep.Get();
    UImage* OtherSweep = bLastFormWasAxe ? NativeSwordSweep.Get() : NativeAxeSweep.Get();
    if (OtherSweep && OtherSweep->GetVisibility() != ESlateVisibility::Collapsed)
        OtherSweep->SetVisibility(ESlateVisibility::Collapsed);
    ApplyBakedFrame(ActiveSweep, SweepFrame, LastFormSweepFrame, .75f);

    const int32 GlowFrame = UltimateGlowStart < 0.0 || UltimateCinematicInstance != 0 ? INDEX_NONE :
        FMath::Max(0, FMath::FloorToInt((Now - UltimateGlowStart) * 30.0)) % 60;
    ApplyBakedFrame(NativeUltimateGlowImage, GlowFrame, LastUltimateGlowFrame, 1.f);
}

void UNanamiAbilityWidget::PlayDodgePressCue()
{
    if (const UWorld* World = GetWorld(); (bUseDodgeArcs || (DodgeRadialAtlas && DodgeCharge)) && World && UltimateCinematicInstance == 0)
    {
        DodgePressCueStart = World->GetTimeSeconds();
        RefreshDodgePressCue(DodgePressCueStart, false);
    }
}

void UNanamiAbilityWidget::RefreshDodgePressCue(double Now, bool bReset)
{
    if (!DodgeRadialAtlas)
    {
        if (bReset) DodgePressCueStart = -1.0;
        return;
    }
    if (bReset)
    {
        DodgePressCueStart = -1.0;
        DodgePressCueFrame = INDEX_NONE;
        if (DodgeCharge)
        {
            DodgeCharge->SetVisibility(DisplayWhen(false));
        }
        return;
    }
    if (!DodgeCharge || DodgePressCueStart < 0.0)
    {
        return;
    }
    const int32 Frame = FMath::FloorToInt(FMath::Max(0.0, Now - DodgePressCueStart) * 30.0);
    if (Frame >= 56)
    {
        RefreshDodgePressCue(Now, true);
        return;
    }
    if (Frame == DodgePressCueFrame)
    {
        return;
    }
    DodgePressCueFrame = Frame;
    const FVector2f Cell(Frame % 8, Frame / 8);
    FSlateBrush Brush = DodgeCharge->GetBrush();
    Brush.SetUVRegion(FBox2f((Cell + FVector2f(.004f)) / 8.f, (Cell + FVector2f(.996f)) / 8.f));
    DodgeCharge->SetBrush(Brush);
    DodgeCharge->SetVisibility(DisplayWhen(true));
}

void UNanamiAbilityWidget::RefreshDodgePresentation(double Now, bool bReset)
{
    if (bUseDodgeArcs)
    {
        const UCombatComponent* Source = UltimateSource.Get();
        DodgeRadialFill = Source ? Source->GetDodgeDisplayFraction() : 1.f;
        bDodgeRedVisible = Source && Source->IsDodgeDisplayDepleted();
        return;
    }
    if (!DodgePaleRing || !DodgeRedRing || !DodgeRadialAtlas || !DodgeRedSweep || !DodgeDial)
    {
        return;
    }
    const UCombatComponent* Combat = UltimateSource.Get();
    const float Fraction = Combat ? Combat->GetDodgeDisplayFraction() : 1.f;
    const bool bRed = Combat && Combat->IsDodgeDisplayDepleted();
    if (bReset || bRed != bDodgeRedVisible)
    {
        bDodgeRedVisible = bRed;
        // Initial construction reads the current state; it does not replay past events.
        DodgeViewStartSeconds = bReset ? Now - 1.0 : Now;
        DodgePaleRing->SetVisibility(DisplayWhen(!bRed));
        DodgeRedRing->SetVisibility(DisplayWhen(bRed));
        DodgeRedSweep->SetVisibility(DisplayWhen(bRed));
    }
    const float VisibleFill = bRed ? 0.f : FMath::Clamp(Fraction, 0.f, 1.f);
    if (bReset || DodgeRadialFill != VisibleFill)
    {
        if (UMaterialInstanceDynamic* Material = DodgeRadialAtlas->GetDynamicMaterial())
        {
            static const FName FillParameter(TEXT("EnergyFill"));
            Material->SetScalarParameterValue(FillParameter, VisibleFill);
            const ESlateVisibility RingVisibility = DisplayWhen(VisibleFill > 0.f);
            if (DodgeRadialAtlas->GetVisibility() != RingVisibility)
            {
                DodgeRadialAtlas->SetVisibility(RingVisibility);
            }
            DodgeRadialFill = VisibleFill;
        }
        else
        {
            DodgeRadialAtlas->SetVisibility(DisplayWhen(false));
        }
    }
    const float Elapsed = static_cast<float>(Now - DodgeViewStartSeconds);
    if (bRed)
    {
        const float Loop = FMath::Fmod(FMath::Max(0.f, Elapsed - 25.f / 60.f), 1.f);
        const float Enter = FMath::Clamp(Elapsed / (20.f / 60.f), 0.f, 1.f);
        const float Angle = 360.f * Loop;
        const FVector2D Offset = FVector2D(38.f, -52.f).GetRotated(Angle);
        DodgeRedRing->SetRenderOpacity(Enter * DodgeClipPulse(Loop, 10.f/60.f, .25f, .3f, .35f, .4f, .5f));
        DodgeRedSweep->SetRenderTranslation(Offset - FVector2D(38.f, -52.f));
        DodgeRedSweep->SetRenderTransformAngle(Angle);
        DodgeRedSweep->SetRenderOpacity(Enter * DodgeClipPulse(Loop, .4f, 29.f/60.f, 32.f/60.f, 35.f/60.f, 38.f/60.f, 44.f/60.f));
        DodgeDial->SetColorAndOpacity(FLinearColor(.8f, .164706f, .164706f, Enter * .80f));
    }
    else
    {
        const float Phase = FMath::Max(0.f, Elapsed - 46.f / 60.f);
        const float Flicker = DodgeClipPulse(FMath::Fmod(Phase, 2.f), 50.f/60.f, .9f, .95f, 1.f, 1.05f, 1.15f);
        const float Scale = Elapsed < .1833f
            ? FMath::GetMappedRangeValueClamped(FVector2f(0.f, .1833f), FVector2f(1.2f, .9f), Elapsed)
            : FMath::GetMappedRangeValueClamped(FVector2f(.1833f, 46.f/60.f), FVector2f(.9f, 1.f), Elapsed);
        const float OpeningAngle = FMath::GetMappedRangeValueClamped(FVector2f(16.f/60.f, 31.f/60.f), FVector2f(-110.f, 0.f), Elapsed);
        DodgePaleRing->SetRenderTransformAngle(OpeningAngle + 45.f * FMath::Fmod(Phase, 8.f));
        DodgePaleRing->SetRenderScale(FVector2D(Scale, Scale));
        DodgePaleRing->SetRenderOpacity(Flicker * FMath::Clamp(Elapsed * 6.f, 0.f, 1.f));
        DodgeDial->SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, .19607843f));
    }
}

void UNanamiAbilityWidget::RefreshUltimateAppearance()
{
    RefreshVitals();
    const bool bReady = UltimateSource.IsValid() && UltimateSource->HasUltimateSP();
    const UWorld* World = GetWorld();
    const double Now = World ? World->GetTimeSeconds() : 0.0;
    if (bReady && UltimateGlowStart < 0.0) UltimateGlowStart = Now;
    if (!bReady) UltimateGlowStart = -1.0;
    RefreshNativeHudEffects(Now);
    if (UWidget* Ultimate = GetWidgetFromName(TEXT("Ultimate")))
    {
        Ultimate->SetVisibility(bReady ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    }
    if (UltimateBack)
    {
        UltimateBack->SetVisibility(DisplayWhen(bReady));
    }
    if (UltimateHitArea)
    {
        UltimateHitArea->SetVisibility(bReady ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    }
    if (UltimateButton)
    {
        UltimateButton->SetIsEnabled(bReady);
        UltimateButton->SetVisibility(bReady ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    }
    if (UltimateIcon)
    {
        UltimateIcon->SetVisibility(DisplayWhen(bReady));
        UltimateIcon->SetColorAndOpacity(FLinearColor::FromSRGBColor(FColor(222, 229, 240, 235)));
    }
    for (UImage* Rim : { UltimateOuterRim.Get(), UltimateInnerRim.Get() })
    {
        if (Rim)
        {
            Rim->SetVisibility(DisplayWhen(bReady && !NativeUltimateGlowImage));
        }
    }
    if (UltimateReadyPulse && (bReady && !NativeUltimateGlowImage) != IsAnimationPlaying(UltimateReadyPulse))
    {
        if (bReady && !NativeUltimateGlowImage)
        {
            PlayAnimation(UltimateReadyPulse, 0.f, 0);
        }
        else
        {
            StopAnimation(UltimateReadyPulse);
        }
    }
    if (!bReady && UltimateOuterRim)
    {
        UltimateOuterRim->SetRenderOpacity(1.f);
    }
}

// 响应一次真实按钮点击。只有战斗组件成功起播后才会改变 SP。
void UNanamiAbilityWidget::OnYellowOrbPressed()
{
    if (UNanamiFormComponent* Form = FormSource.Get()) Form->PressYellow(true);
}

void UNanamiAbilityWidget::OnYellowOrbReleased()
{
    if (UNanamiFormComponent* Form = FormSource.Get()) Form->ReleaseYellow(true);
}

void UNanamiAbilityWidget::OnUltimateClicked()
{
    if (UCombatComponent* Combat = UltimateSource.Get(); Combat && Combat->HasUltimateSP())
    {
        Combat->SubmitInput(ECombatCommand::Ultimate, ECombatInputPhase::Pressed);
    }
}

// 真按钮禁用时由它的透明底层接住按下，移出按钮后松手也不会漏到视口。
FEventReply UNanamiAbilityWidget::OnUltimateBackgroundDown(FGeometry Geometry, const FPointerEvent& Pointer)
{
    if (Pointer.IsTouchEvent() || Pointer.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        FEventReply Reply = UWidgetBlueprintLibrary::Handled();
        return UWidgetBlueprintLibrary::CaptureMouse(Reply, UltimateHitArea);
    }
    return UWidgetBlueprintLibrary::Unhandled();
}

// 灰态手势仅结束自己的指针捕获，其他鼠标键照常传递。
FEventReply UNanamiAbilityWidget::OnUltimateBackgroundUp(FGeometry Geometry, const FPointerEvent& Pointer)
{
    if (Pointer.IsTouchEvent() || Pointer.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        FEventReply Reply = UWidgetBlueprintLibrary::Handled();
        return UltimateHitArea->HasMouseCapture() ? UWidgetBlueprintLibrary::ReleaseMouseCapture(Reply) : Reply;
    }
    return UWidgetBlueprintLibrary::Unhandled();
}

// 复用已有形态通知切换成套图案，指定样张时只覆盖此界面的外观。
void UNanamiAbilityWidget::RefreshForm(ENanamiWeaponForm Form)
{
    const bool bAxe = ActivePreview ? ActivePreview == AxePreview : Form == ENanamiWeaponForm::ShieldAxe;
    if (!ActivePreview && bFormKnown && bAxe != bLastFormWasAxe)
    {
        const FName Action = UltimateSource.IsValid() ? UltimateSource->GetActiveActionId() : NAME_None;
        const bool bIntentionalSwap = bAxe ?
            (Action == TEXT("YellowSwordToAxe") || Action == TEXT("YellowHold") || Action == TEXT("Attack31") ||
             Action == TEXT("Attack43") || Action == TEXT("Attack46")) :
            (Action == TEXT("YellowAxeToSword") || Action == TEXT("YellowHold") || Action == TEXT("Attack32") ||
             Action == TEXT("Attack48") || Action == TEXT("Attack52"));
        FormSweepStart = bIntentionalSwap && GetWorld() ? GetWorld()->GetTimeSeconds() : -1.0;
        LastFormSweepFrame = INDEX_NONE;
    }
    bFormKnown = true;
    bLastFormWasAxe = bAxe;
    RefreshUltimateIcon();
    // In play the yellow icon depicts the destination weapon. Static previews keep their authored icon.
    const bool bShowSword = ActivePreview ? !bAxe : bAxe;
    if (YellowOrbIcon) YellowOrbIcon->SetVisibility(DisplayWhen(bShowSword));
    if (YellowOrbAlternate) YellowOrbAlternate->SetVisibility(DisplayWhen(!bShowSword));
    for (UImage* Image : { SwordGaugeTrack.Get(), BasicAttackIcon.Get() })
    {
        if (Image)
        {
            Image->SetVisibility(DisplayWhen(!bAxe));
        }
    }
    for (UImage* Image : { AxeGaugeTrack.Get(), BasicAttackAlternate.Get() })
    {
        if (Image)
        {
            Image->SetVisibility(DisplayWhen(bAxe));
        }
    }
    RefreshResources();
    if (const UWorld* World = GetWorld()) RefreshNativeHudEffects(World->GetTimeSeconds());
}

void UNanamiAbilityWidget::RefreshUltimateIcon()
{
    if (!UltimateIcon) return;
    // 实战 UI 130801/130803 用 51，130802/130804 用 52。展示预览保留原有组合。
    const bool bEmblem = ActivePreview ? ActivePreview != AxePreview
        : FormSource.IsValid() && FormSource->HasBlazingEmblem();
    UTexture2D* Texture = bEmblem ? UltimateEmblemTexture.Get() : UltimateNormalTexture.Get();
    if (Texture && UltimateIcon->GetBrush().GetResourceObject() != Texture)
    {
        UltimateIcon->SetBrushFromTexture(Texture, false);
    }
}

// 保留蓝图的画布层级和 DPI 适配。复用同一个实例时不重复创建叠层。
void UNanamiAbilityWidget::ConfigureVitals()
{
    UWidget* Panel = GetWidgetFromName(TEXT("PlayerVitals"));
    if (!Panel) return;
    const bool bShow = !FParse::Param(FCommandLine::Get(), TEXT("NoNanamiVitals")) &&
        (!ActivePreview || FParse::Param(FCommandLine::Get(), TEXT("NanamiVitals")));
    Panel->SetVisibility(DisplayWhen(bShow));
    if (!bShow) return;
    Panel->SetPixelSnapping(EWidgetPixelSnapping::Disabled);
    Panel->SetRenderTransformPivot(FVector2D::ZeroVector);
    Panel->SetRenderTransformAngle(5.f);
    Panel->SetRenderScale(FVector2D(.65, .65));
    Panel->SetRenderTranslation(FVector2D(26., -14.));

    // 1440 × 648 参考画布，蓝条起点比白条靠左约 20 像素。
    if (VitalsLead) VitalsLead->SetRenderTranslation(FVector2D(-34., 0.));
    if (HealthValue) HealthValue->SetRenderTranslation(FVector2D(-21., 1.));
    if (EnergyAmount && EnergyBackground)
    {
        EnergyBackground->SetRenderTranslation(FVector2D(-30., 1.5));
        EnergyAmount->SetRenderTranslation(EnergyBackground->GetRenderTransform().Translation);
        auto* FillSlot = Cast<UCanvasPanelSlot>(EnergyAmount->Slot);
        const auto* TrackSlot = Cast<UCanvasPanelSlot>(EnergyBackground->Slot);
        if (FillSlot && TrackSlot)
            FillSlot->SetSize(FVector2D(TrackSlot->GetSize().X - 4.f, FillSlot->GetSize().Y));
    }
    if (ShieldAmount || !HealthAmount || !WidgetTree) return;
    auto* Canvas = Cast<UCanvasPanel>(HealthAmount->GetParent());
    const auto* HealthSlot = Cast<UCanvasPanelSlot>(HealthAmount->Slot);
    if (!Canvas || !HealthSlot) return;
    auto AddLayer = [&](FName Name, int32 Z)
    {
        UImage* Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), Name);
        Image->SetBrush(HealthAmount->GetBrush());
        Image->SetRenderTransformPivot(FVector2D(0.f, .5f));
        Image->SetVisibility(ESlateVisibility::Collapsed);
        auto* LayerSlot = Canvas->AddChildToCanvas(Image);
        LayerSlot->SetLayout(HealthSlot->GetLayout());
        LayerSlot->SetZOrder(HealthSlot->GetZOrder() + Z);
        return Image;
    };
    HealthDelta = AddLayer(TEXT("HealthDelta"), 1);
    ShieldAmount = AddLayer(TEXT("FormShieldAmount"), 2);

    // 控件仍负责布局和显隐，仅由 PaintVitalBars 接管绘制，避免硬边贴图从平滑边缘下方露出。
    if (HealthBackground)
    {
        for (UImage* Bar : {VitalsLead.Get(), HealthBackground.Get(), EnergyBackground.Get(), HealthAmount.Get(),
                           HealthDelta.Get(), ShieldAmount.Get(), EnergyAmount.Get()})
        {
            if (!Bar) continue;
            FSlateBrush Brush = Bar->GetBrush();
            Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
            Bar->SetBrush(Brush);
        }
    }
}

int32 UNanamiAbilityWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull,
    FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
    int32 Top = Super::NativePaint(Args, Geometry, Cull, Draw, Layer, Style, bEnabled) + 1;
    if (UltimateCinematicInstance != 0 || !OrbSource.IsValid()) return Top;
    PaintVitalBars(Draw, Top, Style);
    if (ActivePreview) return Top;

    // 充能亮边和扫光必须在条带之上，避免 Slate 合批将它们送到底层。
    ++Top;
    PaintEnergy(Draw, Top);

    // The numeric count remains uncapped. Each color shows at most three white segments.
    auto DrawStock = [&](const UImage* First, const UImage* Second, int32 Count, bool bTriple)
    {
        const auto* Icon = First && First->IsVisible() ? First : Second;
        if (bTriple)
        {
            // The one-orb triple-ping halo surrounds even an empty color. Its duration is owned by OrbState.
            DrawArc(Draw, Top, Icon, 45.f, 0.f, 360.f, 14.f, FLinearColor(1.f, 1.f, 1.f, .13f));
            DrawArc(Draw, Top, Icon, 42.f, 0.f, 360.f, 7.f, FLinearColor(.005f, .008f, .02f, .72f));
            for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
            {
                const float Start = Quadrant * 90.f + 6.f;
                for (float Radius : {40.f, 44.f})
                    DrawArc(Draw, Top, Icon, Radius, Start, 78.f, 1.5f, FLinearColor(1.f, 1.f, 1.f, .86f));
            }
        }
        for (int32 Index = 0; Index < Count; ++Index)
            DrawArc(Draw, Top, Icon, 42.f, -65.f - 46.f * Index, -40.f, 4.6f, FLinearColor::White);
    };
    const FNanamiOrbState Orbs = OrbSource->GetOrbState();
    DrawStock(RedOrbIcon, RedOrbAlternate, FMath::Clamp<int32>(Orbs.RedStock, 0, 3), Orbs.bRedTriplePing);
    DrawStock(BlueOrbIcon, BlueOrbAlternate, FMath::Clamp<int32>(Orbs.BlueStock, 0, 3), Orbs.bBlueTriplePing);

    if (bUseDodgeArcs)
    {
        const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.;
        const double Age = DodgePressCueStart >= 0.0 ? Now - DodgePressCueStart : 1.0;
        const float Pulse = FMath::Clamp(1.f - static_cast<float>(Age) / .24f, 0.f, 1.f);
        if (bDodgeRedVisible)
        {
            const float Phase = FMath::Fmod(float(Now), 1.f);
            const float Alpha = .58f + .32f * DodgeClipPulse(Phase, .16f, .25f, .3f, .35f, .4f, .5f);
            DrawArc(Draw, Top, DodgePanel, 61.f, 0.f, 360.f, 6.f, FLinearColor(.75f, .012f, .02f, Alpha));
            DrawArc(Draw, Top, DodgePanel, 61.f, Phase * 360.f, 50.f, 4.f, FLinearColor(1.f, .095f, .075f, .8f));
        }
        else
        {
            DrawArc(Draw, Top, DodgePanel, 62.f, -90.f, 360.f * DodgeRadialFill, 2.8f, FLinearColor(1.f, 1.f, 1.f, .54f));
            const float Angle = 45.f * FMath::Fmod(float(Now), 8.f);
            const FLinearColor Tint(1.f, 1.f, 1.f, .68f + Pulse * .32f);
            for (const float Axis : {-90.f, 90.f})
                DrawArc(Draw, Top, DodgePanel, 55.f, Axis - 44.f + Angle, 88.f, 3.f + Pulse * 2.f, Tint);
        }
    }

    const APlayerController* PC = ControllerSource.Get();
    const ACharacter* Character = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
    const UCombatComponent* Combat = UltimateSource.Get();
    const float Shield = FormSource.IsValid() ? FormSource->GetFormShield() : 0.f;
    if (Shield <= 0.f || !Character || !Combat) return Top;
    const FVector Head = Character->GetActorLocation() +
        FVector::UpVector * (Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 13.f);
    FVector2D Pixel;
    if (!PC->ProjectWorldLocationToScreen(Head, Pixel, true)) return Top;
    const FVector2D View = UWidgetLayoutLibrary::GetViewportSize(this);
    if (View.X <= 0 || View.Y <= 0) return Top;
    const FVector2f Size(Geometry.GetLocalSize());
    const float Scale = FMath::Min(Size.X / 1440.f, Size.Y / 648.f);
    const FVector2f Center = FVector2f(Pixel / View) * Size;
    const float Life = Combat->GetCurrentLife();
    const float Capacity = FMath::Max(1.f, FMath::Max(Combat->GetMaxLife(), Life + Shield));
    auto Bar = [&](float X, float Y, float W, float H, const FLinearColor& Color)
    {
        if (W <= 0.f) return;
        const FPaintGeometry Box = Geometry.ToPaintGeometry(FVector2f(W, H) * Scale,
            FSlateLayoutTransform(Center + FVector2f(X, Y) * Scale));
        FSlateDrawElement::MakeBox(Draw, Top, Box, FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),
            ESlateDrawEffect::None, Color);
    };
    Bar(-48, -5, 96, 12, FLinearColor(0.f, .015f, .036f, .64f));
    Bar(-47, -4, 94 * Life / Capacity, 7, FLinearColor::White);
    Bar(-47 + 94 * Life / Capacity, -4, 94 * Shield / Capacity, 7, ShieldColor);
    const float Energy = FMath::Clamp(Combat->GetUltimateSP() / float(FMath::Max(Combat->GetUltimateSPCost(), 1)), 0.f, 1.f);
    Bar(-47, 4, 94 * Energy, 2, FLinearColor(.02f, .39f, .84f, 1.f));
    return Top;
}

// 连续受击或连续回能时从当前显示位置接续，不重复播放上一段。
float UNanamiAbilityWidget::FVitalsFeedback::TrailAt(double Now) const
{
    if (LifeTime < 0. || TrailFrom <= Life) return Life;
    return FMath::Lerp(TrailFrom, Life, FMath::SmoothStep(.14f, .58f, float(Now - LifeTime)));
}

float UNanamiAbilityWidget::FVitalsFeedback::ChargeAt(double Now) const
{
    if (ChargeTime < 0.) return Energy;
    return FMath::Lerp(ChargeFrom, Energy, FMath::SmoothStep(0.f, .22f, float(Now - ChargeTime)));
}

void UNanamiAbilityWidget::RefreshVitals()
{
    if (!HealthDelta) return;
    if (ActivePreview)
    {
        if (HealthValue) HealthValue->SetText(ActivePreview->HealthLabel);
        ApplyResourceFill(HealthAmount, 1.f, true);
        ApplyResourceFill(EnergyAmount, .58f, true);
        return;
    }

    const UCombatComponent* Combat = UltimateSource.Get();
    if (!Combat || UltimateCinematicInstance) return;
    const UNanamiFormComponent* Form = FormSource.Get();
    const float MaxLife = Combat->GetMaxLife();
    const float Life = Combat->GetCurrentLife();
    const float Shield = Form ? Form->GetFormShield() : 0.f;
    const float Energy = FMath::Clamp(float(Combat->GetUltimateSP()) / FMath::Max(1, Combat->GetUltimateSPCost()), 0.f, 1.f);
    const bool bReady = Combat->HasUltimateSP();
    const double Now = GetWorld()->GetTimeSeconds();
    // 初次绑定、换人、必杀演出恢复时直接对齐快照，避免把初始化当回血。
    const bool bReset = Vitals.MaxLife != MaxLife || !Combat->GetOwner()->HasActorBegunPlay();
    if (bReset) Vitals = {};
    if (bReset || Life != Vitals.Life || Shield != Vitals.Shield)
    {
        if (!bReset && Shield != Vitals.Shield)
        {
            Vitals.ShieldTime = Form && Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe ? Now : -1.;
            if (Shield > Vitals.Shield) Vitals.LifeTime = -1.;
        }
        if (!bReset && Life != Vitals.Life)
        {
            Vitals.TrailFrom = Life < Vitals.Life ? Vitals.TrailAt(Now) : Vitals.Life;
            Vitals.LifeTime = Now;
        }
        if (HealthValue && (bReset || Life != Vitals.Life))
        {
            HealthValue->SetText(FText::Format(NSLOCTEXT("NanamiAbilityHUD", "Life", "{0}/{1}"),
                FText::AsNumber(FMath::CeilToInt(Life), &FNumberFormattingOptions::DefaultNoGrouping()),
                FText::AsNumber(FMath::CeilToInt(MaxLife), &FNumberFormattingOptions::DefaultNoGrouping())));
        }
        Vitals.Life = Life;
        Vitals.MaxLife = MaxLife;
        Vitals.Shield = Shield;
        // 超出最大生命时共用分母。仅盾量变化不能触发扣血残影。
        const float Capacity = FMath::Max(MaxLife, Life + Shield);
        const float Width = CastChecked<UCanvasPanelSlot>(HealthAmount->Slot)->GetSize().X;
        ApplyResourceFill(HealthAmount, Life / Capacity, true);
        ShieldAmount->SetRenderTranslation(FVector2D(Width * Life / Capacity, 0.));
        ApplyResourceFill(ShieldAmount, Shield / Capacity, Shield > 0.f);
        AnimateVitals(Now);
    }
    if (bReset || Vitals.Energy != Energy || Vitals.bReady != bReady)
    {
        Vitals.ChargeFrom = Vitals.ChargeAt(Now);
        Vitals.ChargeTime = !bReset && Energy > Vitals.Energy ? Now : -1.;
        Vitals.Energy = Energy;
        Vitals.bReady = bReady;
        ApplyResourceFill(EnergyAmount, Energy, true);
    }
}

void UNanamiAbilityWidget::AnimateVitals(double Now)
{
    if (!HealthDelta || Vitals.MaxLife <= 0.f) return;
    const bool bLow = Vitals.IsLow();
    const float HitAge = Vitals.LifeTime < 0. ? 1.f : float(Now - Vitals.LifeTime);
    const float ShieldAge = Vitals.ShieldTime < 0. ? 1.f : float(Now - Vitals.ShieldTime);
    const float ShieldFlash = 1.f - FMath::SmoothStep(0.f, .34f, ShieldAge);
    ShieldAmount->SetColorAndOpacity(FMath::Lerp(ShieldColor, FLinearColor(.74f, 1.f, 1.f), ShieldFlash));

    const bool bHeal = Vitals.TrailFrom < Vitals.Life;
    const FLinearColor Accent = bHeal ? FLinearColor(.06f, 1.f, .54f) : FLinearColor(1.f, .09f, .055f);
    const float Flash = 1.f - FMath::SmoothStep(0.f, .32f, HitAge);
    const float Pulse = bLow ? .5f + .5f * FMath::Sin(float(Now) * 5.f) : 0.f;
    const FLinearColor Base = bLow ? FLinearColor(1.f, .12f + Pulse * .26f, .1f + Pulse * .16f) : FLinearColor::White;
    HealthAmount->SetColorAndOpacity(FMath::Lerp(Base, Accent, Flash * .35f));
    if (HealthValue)
    {
        const FLinearColor Label = FMath::Lerp(Base, ShieldColor, ShieldFlash * .85f);
        HealthValue->SetColorAndOpacity(FSlateColor(FMath::Lerp(Label, Accent, Flash)));
    }

    // 伤害残影短暂停留再回落，治疗只高亮新增的血量。
    const float End = bHeal ? Vitals.Life : Vitals.TrailAt(Now);
    const float Start = bHeal ? Vitals.TrailFrom : Vitals.Life;
    const float Alpha = 1.f - FMath::SmoothStep(.14f, bHeal ? .43f : .58f, HitAge);
    const bool bVisible = End > Start && Alpha > 0.f;
    HealthDelta->SetVisibility(DisplayWhen(bVisible));
    if (bVisible)
    {
        const float Capacity = FMath::Max(Vitals.MaxLife, Vitals.Life + Vitals.Shield);
        const float Width = CastChecked<UCanvasPanelSlot>(HealthDelta->Slot)->GetSize().X;
        HealthDelta->SetRenderTranslation(FVector2D(Width * Start / Capacity, 0.));
        HealthDelta->SetRenderScale(FVector2D((End - Start) / Capacity, 1.));
        HealthDelta->SetColorAndOpacity(Accent.CopyWithNewOpacity(Alpha));
    }
    if (HitAge >= .58f) Vitals.LifeTime = -1.;
    if (ShieldAge >= .34f) Vitals.ShieldTime = -1.;
}

// 普通贴图旋转后，Slate 仍会硬裁切四个外沿。在矩形四周增加一圈过渡，
// 用顶点透明度补足边缘覆盖率。宽度随屏幕像素换算，避免缩放与残影收缩改变边缘软硬度。
void UNanamiAbilityWidget::PaintVitalBars(FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style) const
{
    if (!HealthBackground || !ShieldAmount) return;

    // 血量与盾或受伤残影相接时，底层多覆盖一段过渡宽度，避免两次半透明混合露出底槽。
    constexpr float Feather = 1.3f; // 屏幕像素
    const UImage* Next = ShieldAmount->IsVisible() ? ShieldAmount.Get() :
        (HealthDelta->IsVisible() && Vitals.TrailFrom > Vitals.Life ? HealthDelta.Get() : nullptr);

    // 0..3 是顺时针内框，4..7 是透明外框。
    static const TArray<SlateIndex> Triangles = {
        0, 1, 2, 0, 2, 3,
        4, 5, 1, 4, 1, 0,    5, 6, 2, 5, 2, 1,
        6, 7, 3, 6, 3, 2,    7, 4, 0, 7, 0, 3
    };
    TArray<FSlateVertex> Vertices;
    Vertices.Reserve(8);
    for (const UImage* Image : {VitalsLead.Get(), HealthBackground.Get(), EnergyBackground.Get(),
                                HealthAmount.Get(), HealthDelta.Get(), ShieldAmount.Get(), EnergyAmount.Get()})
    {
        if (!Image || !Image->IsVisible()) continue;
        const FGeometry& G = Image->GetPaintSpaceGeometry();
        const FVector2f Size(G.GetLocalSize());
        const FSlateRenderTransform& Transform = G.GetAccumulatedRenderTransform();
        const float Width = TransformVector(Transform, FVector2f(Size.X, 0.f)).Size();
        // 原生命贴图有上下留白，能量底槽自带硬边。条带取纹理中线，外沿交给覆盖率处理。
        const bool bLife = Image == HealthAmount || Image == HealthDelta || Image == ShieldAmount;
        const float Fill = bLife ? .42f : (Image == EnergyBackground ? .82f : 1.f);
        const float Height = TransformVector(Transform, FVector2f(0.f, Size.Y * Fill)).Size();
        if (Width <= 0.f || Height <= 0.f) continue;

        FSlateBrush Brush = Image->GetBrush();
        Brush.DrawAs = ESlateBrushDrawType::Image;
        const FSlateResourceHandle& Texture = Brush.GetRenderingResource(Size, G.GetAccumulatedLayoutTransform().GetScale());
        const FBox2f Region = Brush.GetUVRegion();
        const FBox2f UV = Region.bIsValid ? Region : FBox2f(FVector2f::ZeroVector, FVector2f::One());
        FLinearColor Tint = Style.GetColorAndOpacityTint() * Image->GetColorAndOpacity() * Brush.GetTint(Style);
        Tint.A *= FMath::Min(1.f, Width / Feather) * Image->GetRenderOpacity();
        const FVector2f Edge(.5f * Feather / Width, .5f * Feather / Height);
        float Overlap = 0.f;
        if (Image == HealthAmount && Next)
        {
            const FGeometry& Adjacent = Next->GetPaintSpaceGeometry();
            const float Length = TransformVector(Adjacent.GetAccumulatedRenderTransform(),
                FVector2f(Adjacent.GetLocalSize().X, 0.f)).Size();
            Overlap = FMath::Min(Feather, Length) * Next->GetColorAndOpacity().A / Width;
        }

        Vertices.Reset();
        for (bool bOuter : {false, true})
        {
            const FVector2f Inset = bOuter ? -Edge : Edge.ComponentMin(FVector2f(.5f, .5f));
            const FColor Color = Tint.CopyWithNewOpacity(bOuter ? 0.f : Tint.A).ToFColorSRGB();
            const FVector2f Far = FVector2f(1.f + Overlap, 1.f) - Inset;
            for (FVector2f P : {Inset, FVector2f(Far.X, Inset.Y), Far, FVector2f(Inset.X, Far.Y)})
            {
                FVector2f TexCoord = UV.Min + UV.GetSize() * P.ClampAxes(0.f, 1.f);
                if (Image != VitalsLead) TexCoord.Y = .5f;
                P.Y = .5f + (P.Y - .5f) * Fill;
                Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, P * Size, TexCoord, Color));
            }
        }
        FSlateDrawElement::MakeCustomVerts(Draw, Layer, Texture, Vertices, Triangles, nullptr, 0, 0);
    }
}

// 以蓝条底图的局部坐标画斜纹和充能亮边，跟随画布旋转和视口缩放。
void UNanamiAbilityWidget::PaintEnergy(FSlateWindowElementList& Draw, int32 Layer) const
{
    if (!EnergyBackground || !EnergyAmount || Vitals.Energy <= 0.f) return;
    const auto* FillSlot = Cast<UCanvasPanelSlot>(EnergyAmount->Slot);
    if (!FillSlot) return;
    const FPaintGeometry Track = EnergyBackground->GetPaintSpaceGeometry().ToPaintGeometry();
    const float Width = FillSlot->GetSize().X;
    const float End = Width * Vitals.Energy;
    const float Mid = FillSlot->GetSize().Y * .5f;
    const double Now = GetWorld()->GetTimeSeconds();

    // 亮纹只在已获得的能量范围内移动，填充本身和必杀按钮同时结算。
    auto Shine = [&](float X, float Radius, float Thickness, FLinearColor Color)
    {
        const float Left = FMath::Max(X - Radius, 0.f);
        const float Right = FMath::Min(X + Radius, End);
        if (Right <= Left) return;
        Color.A *= FMath::Clamp((Right - Left) / Radius, 0.f, 1.f);
        const FLinearColor Clear = Color.CopyWithNewOpacity(0.f);
        const float Center = FMath::Clamp(X, Left, Right);
        FSlateDrawElement::MakeLines(Draw, Layer, Track,
            TArray<FVector2f>{{Left, Mid + 1.6f}, {Center, Mid}, {Right, Mid - 1.6f}},
            TArray<FLinearColor>{Clear, Color, Clear}, ESlateDrawEffect::None, FLinearColor::White, true, Thickness);
    };

    // 与按钮共用就绪起点，进入满能量时总能看完整的一道扫光。
    const double ReadyAge = UltimateGlowStart < 0. ? 0. : FMath::Max(Now - UltimateGlowStart, 0.);
    const float Phase = float(FMath::Fmod(ReadyAge, 1.6) / 1.6);
    const float Breath = Vitals.bReady ? .5f - .5f * FMath::Cos(Phase * 2.f * PI) : 0.f;
    for (float X = 28.f; X < End + 40.f; X += 82.f)
    {
        Shine(X, 53.f, 4.f, FLinearColor(.015f, .45f, 1.f, .55f + .34f * Breath));
    }
    if (Vitals.bReady)
    {
        const float Flash = 1.f - FMath::SmoothStep(.04f, .4f, float(ReadyAge));
        FSlateDrawElement::MakeLines(Draw, Layer, Track,
            TArray<FVector2f>{{0.f, Mid}, {End, Mid}}, ESlateDrawEffect::None,
            FLinearColor(.08f + Flash * .65f, .72f + Flash * .25f, 1.f, .28f + Breath * .24f + Flash * .42f), true, 6.f);
        const float X = FMath::Lerp(-72.f, Width + 72.f, Phase);
        Shine(X, 72.f, 9.f, FLinearColor(.02f, .6f, 1.f, .36f));
        Shine(X, 48.f, 3.f, FLinearColor(.62f, .97f, 1.f, .95f));
    }
    if (Vitals.ChargeTime >= 0. && Now - Vitals.ChargeTime < .38)
    {
        const float Alpha = 1.f - FMath::SmoothStep(.15f, .38f, float(Now - Vitals.ChargeTime));
        Shine(Width * Vitals.ChargeAt(Now), 38.f, 6.f, FLinearColor(.68f, 1.f, 1.f, Alpha));
    }
    FSlateDrawElement::MakeLines(Draw, Layer, Track,
        TArray<FVector2f>{{End - 1.f, 0.f}, {End - 1.f, 2.f * Mid}},
        ESlateDrawEffect::None, FLinearColor(.58f, .96f, 1.f, .74f + .26f * Breath), true, 1.8f);
}

void UNanamiAbilityWidget::RefreshResources()
{
    const UNanamiFormComponent* Form = FormSource.Get();
    const bool bAxe = ActivePreview ? ActivePreview == AxePreview : Form && Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe;
    const float Fraction = ActivePreview ? 1.f : Form ? Form->GetStarlight() / 100.f : 0.f;
    if (!ActivePreview)
    {
        const float Opacity = Form && Form->CanUseRedBlueOrbs() ? 1.f : .43f;
        for (UImage* Icon : {RedOrbIcon.Get(), RedOrbAlternate.Get(), BlueOrbIcon.Get(), BlueOrbAlternate.Get()})
            if (Icon) Icon->SetRenderOpacity(Opacity);
        if (YellowOrbAlternate) YellowOrbAlternate->SetRenderOpacity(Form && Form->HasStarlightForSwordToAxe() ? 1.f : .43f);
        if (ShieldAmount) RefreshVitals(); // Shield-only damage is a form resource event.
    }
    ApplyResourceFill(SwordGaugeFill, Fraction, !bAxe);
    ApplyResourceFill(AxeGaugeFill, Fraction, bAxe);
    if (!OverloadValue) return;
    if (ActivePreview)
    {
        OverloadValue->SetText(ActivePreview->GaugeLabel);
        OverloadValue->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 0.42f, 0.40f)));
        return;
    }

    const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    const int32 Committed = Form ? Form->GetOverload() : 0;
    if (Committed == 0 && LastOverloadValue > 0 && UltimateSource.IsValid() &&
        UltimateSource->GetActiveActionId() == TEXT("Attack42"))
    {
        OverloadCountdownFrom = LastOverloadValue;
        bOverloadCountdownWasCharged = bLastOverloadCharged;
        OverloadCountdownStart = Now;
    }
    else if (Committed != LastOverloadValue)
    {
        OverloadCountdownStart = -1.0;
    }
    LastOverloadValue = Committed;
    bLastOverloadCharged = Form && Form->IsOverloadCharged();
    RefreshOverloadCountdown(Now);
}

void UNanamiAbilityWidget::RefreshOverloadCountdown(double Now)
{
    if (!OverloadValue || ActivePreview) return;
    int32 Displayed = LastOverloadValue;
    bool bCharged = bLastOverloadCharged;
    if (OverloadCountdownStart >= 0.0)
    {
        const float Frame = static_cast<float>((Now - OverloadCountdownStart) * 30.0);
        if (Frame < 12.f)
        {
            // Original footage F90–102: normalize the visible 300-to-zero countdown.
            constexpr float Times[] = {0.f, 1.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f, 9.f, 10.f, 11.f, 12.f};
            constexpr float Counts[] = {300.f, 285.f, 253.f, 250.f, 217.f, 183.f, 150.f, 117.f, 83.f, 50.f, 17.f, 0.f};
            int32 I = 1;
            while (I + 1 < UE_ARRAY_COUNT(Times) && Frame > Times[I]) ++I;
            const float Blend = FMath::Clamp((Frame - Times[I - 1]) / (Times[I] - Times[I - 1]), 0.f, 1.f);
            Displayed = FMath::RoundToInt(OverloadCountdownFrom * (FMath::Lerp(Counts[I - 1], Counts[I], Blend) / 300.f));
            bCharged = bOverloadCountdownWasCharged && Frame < 2.f;
        }
        else
        {
            OverloadCountdownStart = -1.0;
        }
    }
    if (LastOverloadDisplayed != Displayed)
    {
        LastOverloadDisplayed = Displayed;
        OverloadValue->SetText(FText::AsNumber(Displayed));
    }
    const FLinearColor Tint = bCharged ? FLinearColor(1.f, 0.42f, 0.40f) : FLinearColor::White;
    if (OverloadValue->GetColorAndOpacity().GetSpecifiedColor() != Tint)
        OverloadValue->SetColorAndOpacity(FSlateColor(Tint));
}

// 默认显示原有委托提供的库存。样张只覆盖显示用的快照。
void UNanamiAbilityWidget::RefreshOrbs(const FNanamiOrbState& State)
{
    if (ActivePreview)
    {
        FNanamiOrbState Sample;
        Sample.RedStock = ActivePreview->RedStock;
        Sample.BlueStock = ActivePreview->BlueStock;
        Sample.Stars = ActivePreview->Stars;
        DisplayOrbs(Sample);
        return;
    }
    DisplayOrbs(State);
}

// 分色显示二段和一球三消，库存与亮星数量取自同一份快照。
void UNanamiAbilityWidget::DisplayOrbs(const FNanamiOrbState& State)
{
    // 二段资格可能在库存耗尽后保留，图标与 resolveSignalOrb 的同色选招条件一致。
    const bool bShowRedFollowUp = State.bRedFollowUp && State.RedStock > 0;
    const bool bShowBlueFollowUp = State.bBlueFollowUp && State.BlueStock > 0;
    RedOrbIcon->SetVisibility(DisplayWhen(!bShowRedFollowUp));
    RedOrbAlternate->SetVisibility(DisplayWhen(bShowRedFollowUp));
    RedOrbTriplePing->SetVisibility(DisplayWhen(ActivePreview && State.bRedTriplePing));
    BlueOrbIcon->SetVisibility(DisplayWhen(!bShowBlueFollowUp));
    BlueOrbAlternate->SetVisibility(DisplayWhen(bShowBlueFollowUp));
    BlueOrbTriplePing->SetVisibility(DisplayWhen(ActivePreview && State.bBlueTriplePing));

    RedOrbStock->SetText(FText::AsNumber(State.RedStock));
    BlueOrbStock->SetText(FText::AsNumber(State.BlueStock));
    SignalStockTotal->SetText(FText::Format(NSLOCTEXT("NanamiAbilityHUD", "OrbStock", "{0} / {1}"),
        FText::AsNumber(State.RedStock + State.BlueStock), FText::AsNumber(UNanamiOrbComponent::MaxStock)));
    // 实机只剩一颗时，点亮的是下方星位。
    CoreStarBottom->SetVisibility(DisplayWhen(State.Stars >= 1));
    CoreStarTop->SetVisibility(DisplayWhen(State.Stars >= 2));
}
