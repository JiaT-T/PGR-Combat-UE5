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
    if (EnergyAmount && EnergyBackground)
    {
        UCanvasPanelSlot* FillSlot = Cast<UCanvasPanelSlot>(EnergyAmount->Slot);
        const UCanvasPanelSlot* TrackSlot = Cast<UCanvasPanelSlot>(EnergyBackground->Slot);
        if (FillSlot && TrackSlot)
            FillSlot->SetSize(FVector2D(TrackSlot->GetSize().X - 4.f, FillSlot->GetSize().Y));
    }
    if (!YellowOrbButton && WidgetTree && YellowOrbIcon)
    {
        if (UCanvasPanel* Canvas = Cast<UCanvasPanel>(YellowOrbIcon->GetParent()))
        {
            if (const UCanvasPanelSlot* IconSlot = Cast<UCanvasPanelSlot>(YellowOrbIcon->Slot))
            {
                YellowOrbButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("RuntimeYellowOrbButton"));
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
        YellowOrbButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OnYellowOrbClicked);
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
        YellowOrbButton->OnClicked.RemoveDynamic(this, &ThisClass::OnYellowOrbClicked);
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
    BindUltimateSource(NewPawn ? NewPawn->FindComponentByClass<UCombatComponent>() : nullptr);
    if (UNanamiOrbComponent* Previous = OrbSource.Get())
    {
        Previous->OnOrbStateChanged.RemoveDynamic(this, &ThisClass::RefreshOrbs);
    }
    UNanamiOrbComponent* Orbs = NewPawn ? NewPawn->FindComponentByClass<UNanamiOrbComponent>() : nullptr;
    if (UNanamiFormComponent* Previous = FormSource.Get())
    {
        Previous->OnWeaponFormChanged.RemoveDynamic(this, &ThisClass::RefreshForm);
        Previous->OnResourcesChanged.RemoveAll(this);
        Previous->OnBlazingEmblemChanged.RemoveAll(this);
    }
    FormSource = NewPawn ? NewPawn->FindComponentByClass<UNanamiFormComponent>() : nullptr;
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
        // 播片期间可能已扣能或切回剑盾，恢复首帧按角色当前状态显示。
        if (const UNanamiFormComponent* Form = FormSource.Get())
        {
            RefreshForm(Form->GetWeaponForm());
        }
        RefreshUltimateAppearance();
    }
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
    if (const UWorld* World = GetWorld(); DodgeRadialAtlas && DodgeCharge && World && UltimateCinematicInstance == 0)
    {
        DodgePressCueStart = World->GetTimeSeconds();
        RefreshDodgePressCue(DodgePressCueStart, false);
    }
}

void UNanamiAbilityWidget::RefreshDodgePressCue(double Now, bool bReset)
{
    // The legacy HUD binds a static arc to the same slot.
    if (!DodgeRadialAtlas) return;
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
void UNanamiAbilityWidget::OnYellowOrbClicked()
{
    if (UNanamiFormComponent* Form = FormSource.Get())
    {
        Form->PressYellow();
        Form->ReleaseYellow();
    }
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
    for (UImage* Image : { YellowOrbIcon.Get(), SwordGaugeTrack.Get(), BasicAttackIcon.Get() })
    {
        if (Image)
        {
            Image->SetVisibility(DisplayWhen(!bAxe));
        }
    }
    for (UImage* Image : { YellowOrbAlternate.Get(), AxeGaugeTrack.Get(), BasicAttackAlternate.Get() })
    {
        if (Image)
        {
            Image->SetVisibility(DisplayWhen(bAxe));
        }
    }
    RefreshVitals();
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

void UNanamiAbilityWidget::RefreshVitals()
{
    if (ActivePreview)
    {
        if (HealthValue) HealthValue->SetText(ActivePreview->HealthLabel);
        ApplyResourceFill(HealthAmount, 1.f, true);
        ApplyResourceFill(EnergyAmount, 0.58f, true);
        return;
    }

    const UCombatComponent* Combat = UltimateSource.Get();
    const float MaxLife = Combat ? Combat->GetMaxLife() : 1.f;
    const float Life = Combat ? Combat->GetCurrentLife() : 0.f;
    if (HealthValue)
    {
        HealthValue->SetText(FText::Format(NSLOCTEXT("NanamiAbilityHUD", "Life", "{0}/{1}"),
            FText::AsNumber(FMath::CeilToInt(Life), &FNumberFormattingOptions::DefaultNoGrouping()),
            FText::AsNumber(FMath::CeilToInt(MaxLife), &FNumberFormattingOptions::DefaultNoGrouping())));
    }
    ApplyResourceFill(HealthAmount, FMath::Clamp(Life / MaxLife, 0.f, 1.f), true);
    const float EnergyFraction = Combat ? static_cast<float>(Combat->GetUltimateSP()) / FMath::Max(1, Combat->GetUltimateSPCost()) : 0.f;
    ApplyResourceFill(EnergyAmount, FMath::Clamp(EnergyFraction, 0.f, 1.f), true);
}

void UNanamiAbilityWidget::RefreshResources()
{
    const UNanamiFormComponent* Form = FormSource.Get();
    const bool bAxe = ActivePreview ? ActivePreview == AxePreview : Form && Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe;
    const float Fraction = ActivePreview ? 1.f : Form ? Form->GetStarlight() / 100.f : 0.f;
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
    RedOrbTriplePing->SetVisibility(DisplayWhen(State.bRedTriplePing));
    BlueOrbIcon->SetVisibility(DisplayWhen(!bShowBlueFollowUp));
    BlueOrbAlternate->SetVisibility(DisplayWhen(bShowBlueFollowUp));
    BlueOrbTriplePing->SetVisibility(DisplayWhen(State.bBlueTriplePing));

    RedOrbStock->SetText(FText::AsNumber(State.RedStock));
    BlueOrbStock->SetText(FText::AsNumber(State.BlueStock));
    SignalStockTotal->SetText(FText::Format(NSLOCTEXT("NanamiAbilityHUD", "OrbStock", "{0} / {1}"),
        FText::AsNumber(State.RedStock + State.BlueStock), FText::AsNumber(UNanamiOrbComponent::MaxStock)));
    // 实机只剩一颗时，点亮的是下方星位。
    CoreStarBottom->SetVisibility(DisplayWhen(State.Stars >= 1));
    CoreStarTop->SetVisibility(DisplayWhen(State.Stars >= 2));
}
