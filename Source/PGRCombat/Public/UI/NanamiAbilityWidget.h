#pragma once

#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "TimerManager.h"
#include "NanamiAbilityWidget.generated.h"

class UImage;
class UTexture2D;
class UCanvasPanel;
class UFontFace;
class ANanamiTrainingTarget;
class UBorder;
class UCombatComponent;
class UNanamiHudPreview;
class UNanamiFormComponent;
enum class ENanamiWeaponForm : uint8;
enum class ECombatActionEvent : uint8;
class UNanamiOrbComponent;
class UTextBlock;
struct FNanamiOrbState;

// Keep Alt and the gameplay keys on the viewport while Slate captures the pointer.
// Giving the yellow button keyboard focus flushes held keys and ends a hold on mouse-down.
UCLASS(Transient, NotBlueprintable)
class UNanamiHudButton final : public UButton
{
    GENERATED_BODY()

public:
    explicit UNanamiHudButton(const FObjectInitializer& Initializer) : Super(Initializer)
    {
        InitIsFocusable(false);
    }
};

UCLASS(Abstract)
class PGRCOMBAT_API UNanamiAbilityWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UNanamiAbilityWidget(const FObjectInitializer& ObjectInitializer);

protected:
    virtual void NativeOnInitialized() override;
    // 在本界面内等比排列参考画布，各组保留相对于实际视口的锚点。
    virtual TSharedRef<SWidget> RebuildWidget() override;
    // 视口创建或重新显示界面时绑定本地玩家，并读取当前角色的球状态。
    virtual void NativeConstruct() override;
    // 界面退出时解除控制器和角色的委托。
    virtual void NativeDestruct() override;
    virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull,
        FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
    virtual FReply NativeOnTouchStarted(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnTouchEnded(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& Event) override;

private:
    // 按可容纳的宽高选择统一比例，并扣除视口已施加的 DPI 缩放。
    float GetClassicLayoutScale() const;
    // 把球状态绘制到现有控件，供真实快照和显式预览共用。
    void DisplayOrbs(const FNanamiOrbState& State);
    // 换绑玩家时释放旧角色的 SP 通知，并立即显示新角色的能量资格。
    void BindUltimateSource(UCombatComponent* Source);
    // 只按 SP 门槛刷新按钮点击区、外环和能量不足时的灰图。
    void RefreshUltimateAppearance();
    UFUNCTION()
    void OnCombatActionChanged(FName ActionId, int64 InstanceId, ECombatActionEvent Event);
    void SyncUltimateCinematic();
    void RefreshHudVisibility();
    UPROPERTY(Transient)
    TObjectPtr<UWidget> PlayerLayer;
    FTimerHandle UltimateCinematicTimer;
    int64 UltimateCinematicInstance = 0;
    float UltimateCinematicEndSeconds = 0.f;
    // 鼠标或触屏点击与键盘 R 共用战斗请求入口。
    UFUNCTION()
    void OnUltimateClicked();
    UFUNCTION()
    void OnYellowOrbPressed();
    UFUNCTION()
    void OnYellowOrbReleased();
    UPROPERTY(Transient)
    TObjectPtr<UButton> YellowOrbButton;
    void ConfigureActionButtons();
    UButton* BindPressArea(UWidget* Image, FName Name);
    UImage* AddActionEffect(UImage* Icon, FName Name, UTexture2D* Texture, int32 ZOrder);
    void RefreshActionRings(double Now);
    void PaintActionRings(FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style) const;
    UFUNCTION() void OnDodgePressed();
    UFUNCTION() void OnRedPressed();
    UFUNCTION() void OnBluePressed();
    UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> DodgeRim;
    UPROPERTY(Transient) TObjectPtr<UImage> DodgeDepleted;
    UPROPERTY() TObjectPtr<UTexture2D> DodgeDepletedTexture;
    UPROPERTY(Transient) TObjectPtr<UImage> RedMatrix;
    UPROPERTY(Transient) TObjectPtr<UImage> BlueMatrix;
    UPROPERTY() TObjectPtr<UTexture2D> MatrixTexture;
    int32 RedSegments = 0;
    int32 BlueSegments = 0;
    double MatrixStartedAt = -1.;
    // 吃掉灰态按钮区域的按下和双击，避免左键穿透为普攻。
    UFUNCTION()
    FEventReply OnUltimateBackgroundDown(FGeometry Geometry, const FPointerEvent& Pointer);
    // 松开时释放灰态按下取得的指针。
    UFUNCTION()
    FEventReply OnUltimateBackgroundUp(FGeometry Geometry, const FPointerEvent& Pointer);
    // 切换到新角色的状态源，离开七实时收起她的专属界面。
    UFUNCTION()
    void OnPossessedPawnChanged(APawn* OldPawn, APawn* NewPawn);
    // 用同一次结算后的快照刷新球图标、库存、三消提示和双星。
    UFUNCTION()
    void RefreshOrbs(const FNanamiOrbState& State);
    // 随持械形态切换黄球图标。
    UFUNCTION()
    void RefreshForm(ENanamiWeaponForm Form);
    void RefreshUltimateIcon();
    void RefreshResources();
    void RefreshVitals();
    void RefreshDamageBars(double Now);
    void ConfigureVitals();
    void LoadStatusTextures();
    void LoadEnemyAssets();
    void LoadFeedbackAssets();
    int32 PaintReadout(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style) const;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> FeedbackTextures;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> AffixTextures;
    FVector2D EnemyArmorCenter = FVector2D::ZeroVector;
    void ConfigureEnemy(UCanvasPanel& Root);
    void ConfigureFocus();
    bool InFocusBackground(const FVector2D& ScreenPoint) const;
    FReply BackgroundPointer(const FPointerEvent& Event, bool bDown);
    bool bFocusOnBackground = false;
    int32 FocusPointer = INDEX_NONE;
    void RefreshFocus(float DeltaTime);
    UFUNCTION() void OnFocusPressed();
    UFUNCTION() void OnFocusReleased();
    UFUNCTION() void OnFocusClicked();
    UPROPERTY(Transient) TObjectPtr<UTexture2D> FocusBackground;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> FocusGlyph;
    UPROPERTY(Transient) TObjectPtr<UButton> FocusButton;
    double FocusDownAt = -1.;
    float FocusPressedAlpha = 0.f;
    bool bFocusClick = false;
    void RefreshEnemy(const ANanamiTrainingTarget* Target);
    void ConfigureStatus();
    void RefreshStatus();
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> StatusTextures;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> BurnTextures;
    UPROPERTY(Transient) TArray<TObjectPtr<UImage>> StatusImages;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> EnemyTextures;
    UPROPERTY() TObjectPtr<UFontFace> EnemyTypeface;
    UPROPERTY(Transient) TArray<TObjectPtr<UImage>> EnemyImages;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> EnemyName;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> HeatName;
    TWeakObjectPtr<const ANanamiTrainingTarget> DisplayedEnemy;
    uint32 DisplayedPlacement = 0;
    TArray<int32, TInlineAllocator<3>> EnemyAffixes;
    double EnemyShownAt = 0.;
    double TrailStart = 0.;
    double TrailFrom = 1.;
    double DisplayedHealth = 1.;
    // 上次同步的战斗快照，仅用于判断是否需要更新原有贴图。
    struct FVitalsSnapshot
    {
        float Life = 0.f;
        float MaxLife = 0.f;
        float Shield = 0.f;
        float Energy = 0.f;
        float PriorLife = 0.f;
        float PriorShield = 0.f;
        double LifeLossAt = -1.;
        double AbsorbedAt = -1.;
    } Vitals;
    UPROPERTY() TObjectPtr<UTexture2D> TransitionTexture;
    UPROPERTY(Transient) TObjectPtr<UImage> HpLost;
    UPROPERTY(Transient) TObjectPtr<UImage> DynamicProtector;
    void PaintVitalBars(FSlateWindowElementList& Draw, int32 Layer, const FWidgetStyle& Style) const;
    UPROPERTY(Transient)
    TObjectPtr<UImage> ShieldAmount;
    void RefreshNativeHudEffects(double Now);
    void RefreshOverloadCountdown(double Now);
    int32 LastOverloadValue = 0;
    int32 OverloadCountdownFrom = 0;
    int32 LastOverloadDisplayed = INDEX_NONE;
    double OverloadCountdownStart = -1.0;
    bool bLastOverloadCharged = false;
    bool bOverloadCountdownWasCharged = false;
    double FormSweepStart = -1.0;
    double UltimateGlowStart = -1.0;
    int32 LastFormSweepFrame = INDEX_NONE;
    int32 LastUltimateGlowFrame = INDEX_NONE;
    bool bFormKnown = false;
    bool bLastFormWasAxe = false;
    UPROPERTY(Transient)
    TObjectPtr<UImage> NativeAxeSweep;
    UPROPERTY(Transient)
    TObjectPtr<UImage> NativeSwordSweep;
    UPROPERTY(Transient)
    TObjectPtr<UImage> NativeUltimateGlowImage;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> HealthAmount;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> HealthBackground;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> VitalsLead;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> EnergyAmount;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> EnergyBackground;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> DodgeCharge;
    TWeakObjectPtr<APlayerController> ControllerSource;
    TWeakObjectPtr<UNanamiOrbComponent> OrbSource;
    TWeakObjectPtr<UNanamiFormComponent> FormSource;
    TWeakObjectPtr<UCombatComponent> UltimateSource;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UButton> UltimateButton;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UBorder> UltimateHitArea;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> UltimateIcon;
    UPROPERTY()
    TObjectPtr<UTexture2D> UltimateNormalTexture;
    UPROPERTY()
    TObjectPtr<UTexture2D> UltimateEmblemTexture;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> UltimateBack;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> UltimateCharge;

    UPROPERTY(EditDefaultsOnly, Category = "Classic HUD|Preview")
    TObjectPtr<UNanamiHudPreview> SwordPreview;
    UPROPERTY(EditDefaultsOnly, Category = "Classic HUD|Preview")
    TObjectPtr<UNanamiHudPreview> AxePreview;
    UPROPERTY(Transient)
    TObjectPtr<UNanamiHudPreview> ActivePreview;

    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> SwordGaugeTrack;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> SwordGaugeFill;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> AxeGaugeTrack;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> AxeGaugeFill;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> BasicAttackIcon;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> BasicAttackAlternate;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> HealthValue;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UTextBlock> OverloadValue;

    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> RedOrbIcon;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> RedOrbAlternate;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> RedOrbTriplePing;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> RedOrbStock;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> BlueOrbIcon;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> BlueOrbAlternate;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> BlueOrbTriplePing;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> BlueOrbStock;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UTextBlock> SignalStockTotal;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> YellowOrbIcon;
    UPROPERTY(meta = (BindWidgetOptional))
    TObjectPtr<UImage> YellowOrbAlternate;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> CoreStarTop;
    UPROPERTY(meta = (BindWidget))
    TObjectPtr<UImage> CoreStarBottom;
};
