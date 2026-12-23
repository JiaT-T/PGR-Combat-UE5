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
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Styling/SlateTypes.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Rendering/DrawElements.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Widgets/Layout/SDPIScaler.h"

UNanamiAbilityWidget::UNanamiAbilityWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    LoadStatusTextures();
    LoadEnemyAssets();
    LoadFeedbackAssets();
    static ConstructorHelpers::FObjectFinder<UTexture2D> ButtonImage(
        TEXT("/Game/Characters/Nanami/Startrail/UI/Focus/T_FightBtnBg3.T_FightBtnBg3"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> LockImage(
        TEXT("/Game/Characters/Nanami/Startrail/UI/Focus/T_FightIconLocking.T_FightIconLocking"));
    FocusBackground = ButtonImage.Object;
    FocusGlyph = LockImage.Object;
    static ConstructorHelpers::FObjectFinder<UTexture2D> Transition(
        TEXT("/Game/Characters/Nanami/Startrail/UI/Feedback/T_FightMonsterHp.T_FightMonsterHp"));
    TransitionTexture = Transition.Object;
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

    // UiFightLeadHead/Root/Hp, authored UI colors are sRGB.
    const FLinearColor ShieldColor = FLinearColor::FromSRGBColor(FColor(126, 225, 255));
    constexpr double HpTransitionDuration = .8; // FightConfig
    static float Lagged(double Now, double Start, float Old, float Current)
    {
        return Start < 0. ? Current : FMath::Lerp(Old, Current,
            float(FMath::Clamp((Now - Start) / HpTransitionDuration, 0., 1.)));
    }

}

void UNanamiAbilityWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    if (!WidgetTree || !WidgetTree->RootWidget || IsDesignTime()) return;

    // 原版双必杀只收起玩家层。保留蓝图控件和槽位，顶栏与玩家层共享 DPI 画布。
    PlayerLayer = WidgetTree->RootWidget;
    auto* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
    Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    WidgetTree->RootWidget = Canvas;
    auto* LayerSlot = Canvas->AddChildToCanvas(PlayerLayer);
    LayerSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
    LayerSlot->SetOffsets(FMargin(0.f));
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
    if (!YellowOrbButton && WidgetTree && YellowOrbIcon)
    {
        if (UCanvasPanel* Canvas = Cast<UCanvasPanel>(YellowOrbIcon->GetParent()))
        {
            if (const UCanvasPanelSlot* IconSlot = Cast<UCanvasPanelSlot>(YellowOrbIcon->Slot))
            {
                YellowOrbButton = WidgetTree->ConstructWidget<UNanamiHudButton>(UNanamiHudButton::StaticClass(), TEXT("RuntimeYellowOrbButton"));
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
    ConfigureFocus();
    ConfigureStatus();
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
    FocusDownAt = -1.;
    FocusPointer = INDEX_NONE;
    bFocusClick = false;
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
    if (Source)
    {
        Source->OnUltimateSPChanged.AddUObject(this, &ThisClass::RefreshUltimateAppearance);
        Source->OnLifeChanged.AddUObject(this, &ThisClass::RefreshVitals);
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
    const bool bShowPlayer = OrbSource.IsValid() && UltimateCinematicInstance == 0;
    UWidget* Controls = PlayerLayer ? PlayerLayer.Get() : this;
    if (bShowPlayer && Controls->GetVisibility() == ESlateVisibility::Collapsed)
    {
        Vitals = {};
        // 播片期间可能已扣能或切回剑盾，恢复首帧按角色当前状态显示。
        if (const UNanamiFormComponent* Form = FormSource.Get())
        {
            RefreshForm(Form->GetWeaponForm());
        }
        RefreshUltimateAppearance();
    }
    if (!bShowPlayer && FormSource.IsValid()) FormSource->CancelHudYellow();
    if (!bShowPlayer)
    {
        FocusPointer = INDEX_NONE;
        FocusDownAt = -1.;
        bFocusClick = false;
    }
    if (FocusButton)
    {
        FocusButton->SetVisibility(bShowPlayer ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    }
    Controls->SetVisibility(bShowPlayer ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    if (PlayerLayer)
    {
        // 顶栏的血量和状态仍随战斗时钟刷新，演出期间整个 HUD 都不接收指针。
        const auto PointerMode = bFocusOnBackground ? ESlateVisibility::Visible : ESlateVisibility::SelfHitTestInvisible;
        SetVisibility(bShowPlayer ? PointerMode : DisplayWhen(OrbSource.IsValid()));
    }
}

void UNanamiAbilityWidget::OnCombatActionChanged(FName ActionId, int64 InstanceId, ECombatActionEvent Event)
{
    if (Event == ECombatActionEvent::Started && InstanceId != 0)
    {
        // Original recordings: HUD returns on the closing flash, before the montage recovery.
        const float HideUntil = UNanamiFormComponent::UltimateCloseUpEnd(ActionId);
        if (HideUntil > 0.f)
        {
            UltimateCinematicInstance = InstanceId;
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
    RefreshFocus(InDeltaTime);
    RefreshStatus();
    if (const UWorld* World = GetWorld())
    {
        if (DodgeCharge && UltimateSource.IsValid())
            DodgeCharge->SetRenderOpacity(UltimateSource->GetDodgeDisplayFraction());
        RefreshDamageBars(World->GetTimeSeconds());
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
}

// 响应一次真实按钮点击。只有战斗组件成功起播后才会改变 SP。
void UNanamiAbilityWidget::OnYellowOrbPressed()
{
    if (UltimateCinematicInstance) return;
    if (UNanamiFormComponent* Form = FormSource.Get()) Form->PressYellow(true);
}

void UNanamiAbilityWidget::OnYellowOrbReleased()
{
    if (UltimateCinematicInstance) return;
    if (UNanamiFormComponent* Form = FormSource.Get()) Form->ReleaseYellow(true);
}

void UNanamiAbilityWidget::OnUltimateClicked()
{
    if (UltimateCinematicInstance) return;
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
    // Both segments sample the original health fill. No additional painted overlays.
    ShieldAmount = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("FormShieldAmount"));
    ShieldAmount->SetBrush(HealthAmount->GetBrush());
    ShieldAmount->SetColorAndOpacity(ShieldColor);
    ShieldAmount->SetVisibility(ESlateVisibility::Collapsed);
    auto* LayerSlot = Canvas->AddChildToCanvas(ShieldAmount);
    LayerSlot->SetLayout(HealthSlot->GetLayout());
    LayerSlot->SetZOrder(HealthSlot->GetZOrder() + 1);

    // Both loss layers reference FightMonsterHp. Keep the original slots, UV cropping and edge AA.
    auto AddLossLayer = [&](const TCHAR* Name, FColor Color)
    {
        auto* Bar = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), Name);
        Bar->SetBrushFromTexture(TransitionTexture);
        Bar->SetColorAndOpacity(FLinearColor::FromSRGBColor(Color));
        Bar->SetVisibility(ESlateVisibility::Collapsed);
        auto* Placement = Canvas->AddChildToCanvas(Bar);
        Placement->SetLayout(HealthSlot->GetLayout());
        Placement->SetZOrder(HealthSlot->GetZOrder());
        return Bar;
    };
    HpLost = AddLossLayer(TEXT("HpLost"), FColor(255,69,69,144));
    DynamicProtector = AddLossLayer(TEXT("DynamicProtector"), FColor(163,62,62,249));

    // 控件仍负责布局和显隐，仅由 PaintVitalBars 接管绘制，避免硬边贴图从平滑边缘下方露出。
    if (HealthBackground)
    {
        for (UImage* Bar : {VitalsLead.Get(), HealthBackground.Get(), EnergyBackground.Get(), HealthAmount.Get(),
                           HpLost.Get(), DynamicProtector.Get(), ShieldAmount.Get(), EnergyAmount.Get()})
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
    if (UltimateCinematicInstance == 0 && OrbSource.IsValid())
    {
        Top = PaintReadout(Geometry, Draw, Top, Style);
        PaintVitalBars(Draw, Top, Style);
    }
    return Top;
}

void UNanamiAbilityWidget::RefreshVitals()
{
    if (!ShieldAmount) return;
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
    const bool bReset = Vitals.MaxLife != MaxLife;
    if (bReset || Life != Vitals.Life || Shield != Vitals.Shield)
    {
        if (HealthValue && (bReset || Life != Vitals.Life))
        {
            HealthValue->SetText(FText::Format(NSLOCTEXT("NanamiAbilityHUD", "Life", "{0}/{1}"),
                FText::AsNumber(FMath::CeilToInt(Life), &FNumberFormattingOptions::DefaultNoGrouping()),
                FText::AsNumber(FMath::CeilToInt(MaxLife), &FNumberFormattingOptions::DefaultNoGrouping())));
        }
        const double Now = GetWorld()->GetTimeSeconds();
        if (bReset || Life > Vitals.Life)
            Vitals.LifeLossAt = -1.;
        else if (Life < Vitals.Life)
        {
            Vitals.PriorLife = Lagged(Now, Vitals.LifeLossAt, Vitals.PriorLife, Vitals.Life);
            Vitals.LifeLossAt = Now;
        }
        // OnResourcesChanged precedes OnLifeChanged on overflow. A form change sets the
        // new weapon before clearing the shield, so returning to sword cannot play a break.
        if (bReset || !Form || Form->GetWeaponForm() != ENanamiWeaponForm::ShieldAxe || Shield > Vitals.Shield)
            Vitals.AbsorbedAt = -1.;
        else if (Shield < Vitals.Shield)
        {
            Vitals.PriorShield = Lagged(Now, Vitals.AbsorbedAt, Vitals.PriorShield, Vitals.Shield);
            Vitals.AbsorbedAt = Now;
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
        RefreshDamageBars(Now);
    }
    if (bReset || Vitals.Energy != Energy)
    {
        Vitals.Energy = Energy;
        ApplyResourceFill(EnergyAmount, Energy, true);
    }
}

void UNanamiAbilityWidget::RefreshDamageBars(double Now)
{
    if (!HpLost || !DynamicProtector || ActivePreview || UltimateCinematicInstance || Vitals.MaxLife <= 0.f) return;
    const bool bLife = Vitals.LifeLossAt >= 0. && Now - Vitals.LifeLossAt < HpTransitionDuration;
    const bool bShield = Vitals.AbsorbedAt >= 0. && Now - Vitals.AbsorbedAt < HpTransitionDuration;
    if (!bLife && !bShield && !HpLost->IsVisible() && !DynamicProtector->IsVisible()) return;

    // Recompute both ends with one capacity, including the interval where life + protector exceeds 100%.
    const float Life = Lagged(Now, Vitals.LifeLossAt, Vitals.PriorLife, Vitals.Life);
    const float Shield = Lagged(Now, Vitals.AbsorbedAt, Vitals.PriorShield, Vitals.Shield);
    const float Capacity = FMath::Max(Vitals.MaxLife, Life + Shield);
    ApplyResourceFill(HpLost, Life / Capacity, bLife);
    if (bShield)
    {
        const float Width = CastChecked<UCanvasPanelSlot>(HealthAmount->Slot)->GetSize().X;
        DynamicProtector->SetRenderTranslation(FVector2D(Width * Life / Capacity, 0.));
    }
    ApplyResourceFill(DynamicProtector, Shield / Capacity, bShield);
}

// 普通贴图旋转后，Slate 仍会硬裁切四个外沿。在矩形四周增加一圈过渡，
// 用顶点透明度补足边缘覆盖率。宽度随屏幕像素换算，避免缩放与血量变化改变边缘软硬度。
void UNanamiAbilityWidget::PaintVitalBars(FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style) const
{
    if (!HealthBackground || !ShieldAmount) return;

    // 血量与护盾相接时，底层多覆盖一段过渡宽度，避免两次半透明混合露出底槽。
    constexpr float Feather = 1.3f; // 屏幕像素
    const UImage* Next = ShieldAmount->IsVisible() ? ShieldAmount.Get() : nullptr;

    // 0..3 是顺时针内框，4..7 是透明外框。
    static const TArray<SlateIndex> Triangles = {
        0, 1, 2, 0, 2, 3,
        4, 5, 1, 4, 1, 0,    5, 6, 2, 5, 2, 1,
        6, 7, 3, 6, 3, 2,    7, 4, 0, 7, 0, 3
    };
    TArray<FSlateVertex> Vertices;
    Vertices.Reserve(8);
    for (const UImage* Image : {VitalsLead.Get(), HealthBackground.Get(), EnergyBackground.Get(),
                                HpLost.Get(), HealthAmount.Get(), DynamicProtector.Get(), ShieldAmount.Get(), EnergyAmount.Get()})
    {
        if (!Image || !Image->IsVisible() || !Image->GetBrush().GetResourceObject()) continue;
        const FGeometry& G = Image->GetPaintSpaceGeometry();
        const FVector2f Size(G.GetLocalSize());
        const FSlateRenderTransform& Transform = G.GetAccumulatedRenderTransform();
        const float Width = TransformVector(Transform, FVector2f(Size.X, 0.f)).Size();
        // 原生命贴图有上下留白，能量底槽自带硬边。条带取纹理中线，外沿交给覆盖率处理。
        const bool bLife = Image == HealthAmount || Image == ShieldAmount || Image == HpLost || Image == DynamicProtector;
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
