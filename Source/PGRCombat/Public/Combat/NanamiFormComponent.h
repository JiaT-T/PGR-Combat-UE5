#pragma once

#include "Combat/CombatInputHandler.h"
#include "Components/ActorComponent.h"
#include "Motion/CombatFormProvider.h"
#include "UObject/SoftObjectPtr.h"
#include "NanamiFormComponent.generated.h"

class AGameModeBase;
class UCombatComponent;
class UCombatMotionComponent;
struct FNanamiActionSounds;

UENUM(BlueprintType)
enum class ENanamiWeaponForm : uint8
{
    SwordShield,
    ShieldAxe
};

// 对应 180809、180810+180811。跃升与升阶是两套独立条件。
UENUM(BlueprintType)
enum class ENanamiRank : uint8
{
    S,
    SS,
    SSS
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNanamiFormChanged, ENanamiWeaponForm, Form);

UCLASS(Config = Game, ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class PGRCOMBAT_API UNanamiFormComponent : public UActorComponent, public ICombatInputHandler, public ICombatFormProvider
{
    GENERATED_BODY()

public:
    // 只在有待结算动作标记时启用 Tick。
    UNanamiFormComponent();
    FNanamiActionSounds* GetActionSounds() const { return ActionSounds.Get(); }

    bool HandleCombatInput(ECombatCommand Command, ECombatInputPhase Phase, const FVector& WorldDirection) override;
    void CancelPendingCombatInput() override { CancelYellow(); }
    FName GetCombatFormKey_Implementation() const override;

    // 读取当前已经生效的武器形态。
    UFUNCTION(BlueprintPure, Category = "Form")
    ENanamiWeaponForm GetWeaponForm() const { return WeaponForm; }

    // 选招与 HUD 共用的形态许可，库存和二段资格由信号球组件管理。
    UFUNCTION(BlueprintPure, Category = "Form")
    bool CanUseRedBlueOrbs() const { return WeaponForm == ENanamiWeaponForm::SwordShield; }

    // 返回当前长按黄球所属的动作实例，动画蓝图按它区分收势与普通动作。
    int64 GetYellowHoldInstanceId() const { return HoldInstanceId; }

    // 判断焚冲是否正处于本次 Ability 配置的收势段，供逐帧姿势过渡使用。
    bool IsYellowHoldExitSection(FName Section) const;

    // 返回黄球和盾斧招式共用的星芒值。
    UFUNCTION(BlueprintPure, Category = "Form")
    float GetStarlight() const { return Starlight; }

    // Retain the qualifying action so VFX can query it after starlight has been spent.
    bool IsEnhancedAxeAction(int64 InstanceId) const;
    void RecordDodgeBranch(FName Previous, float Position);
    UFUNCTION(BlueprintPure, Category = "Form")
    FName GetAxeDodgeFollowUp() const;
    bool IsFirstSeparation() const { return HoldInstanceId && bFirstSeparation; }

    UFUNCTION(BlueprintPure, Category = "Form")
    int32 GetOverload() const { return Overload; }

    UFUNCTION(BlueprintPure, Category = "Form")
    bool IsOverloadCharged() const { return bOverloadCharged; }

    ENanamiRank GetRank() const { return Rank; }
    bool HasSS() const { return Rank >= ENanamiRank::SS; }
    bool HasWeapon512326() const { return bWeapon512326; }
    bool HasSSS() const { return Rank >= ENanamiRank::SSS; }

    bool CanStartAxeHeavy() const;
    // 实例有效期内查询，伤害侧提供命中目标当时的易燃或焚烧层数。
    UFUNCTION(BlueprintPure, Category = "Form")
    int32 GetResourceBonusPercent(int64 InstanceId, int32 BurnStacks = 0) const;
    void OnDamageLanded(int64 InstanceId, int32 Magic);
    int32 GetPendingAxeUltimateStacks() const { return PendingAxeUltimateStacks; }
    int32 GetHoldUnits() const { return HoldUnits; }
    int32 GetUltimateSkillId() const { return UltimateSkillId; }
    bool HasEmberEmblem() const;
    // The camera returns before the ultimate montage and its gameplay protection end.
    static float UltimateCloseUpEnd(FName Action);
    bool IsInUltimateCloseUp() const;
    bool HasUltimateField() const;
    int64 GetFieldCast() const { return FieldCast; }
    double GetFieldStart() const { return FieldExpiresAt - 12.; }
    FVector GetFieldCenter() const { return FieldCenter; }
    bool IsFieldFire() const { return bBurningField; }
    float GetBlazingFraction() const;
    FSimpleMulticastDelegate OnHoldUnitPaid;
    FSimpleMulticastDelegate OnUltimateFieldChanged;
    bool IsBurningField() const { return HasUltimateField() && bBurningField; }
    float GetFormShield() const { return FormShield; }
    float AbsorbFormDamage(float Damage);

    FSimpleMulticastDelegate OnResourcesChanged;

    // 经典普通战斗的 1308430 由成功焚冲授予，与收势回剑盾和必杀能量无关。
    bool HasBlazingEmblem() const;
    FSimpleMulticastDelegate OnBlazingEmblemChanged;

    // 查询点黄切盾斧的星芒条件，训练场可单独放宽这次短按。
    UFUNCTION(BlueprintPure, Category = "Form")
    bool HasStarlightForSwordToAxe() const;

    // 每次长按新起手都需要剑盾形态和至少 50 点星芒。
    UFUNCTION(BlueprintPure, Category = "Form")
    bool CanStartYellowHold() const;
    FName GetYellowEntrySection() const;

    // 支出实际拥有的星芒，耗尽时要求当前焚冲立即收刀。
    UFUNCTION(BlueprintCallable, Category = "Form")
    void ConsumeStarlight(float Amount);

    // 红蓝技能结算后补充星芒，取值限制在零至一百。
    void AddStarlight(float Amount);
    void ResetTrainingForm();

    // 记录一次新的物理按下，并开始计长按阈值。
    void PressYellow(bool bFromHud = false);
    // 识别短按松手，或结束本次已经启动的长按。
    void ReleaseYellow(bool bFromHud = false);
    void CancelHudYellow() { if (bYellowPressed && bYellowFromHud) CancelYellow(); }
    // 丢弃未成立的手势，也可结束已启动的攻击。
    void CancelYellow();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    void CancelTrainingYellowGesture() { if (bYellowPressed) CancelYellow(); }
#endif

    UPROPERTY(BlueprintAssignable, Category = "Form")
    FNanamiFormChanged OnWeaponFormChanged;

protected:
    // 建立本角色战斗生命周期订阅并初始化训练星芒。
    void BeginPlay() override;
    // 清理输入计时和对本角色的订阅。
    void EndPlay(const EEndPlayReason::Type Reason) override;
    // 跟踪盾斧普攻标记、焚冲耗星和盾斧必杀的收势回切。
    void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
    TSharedPtr<FNanamiActionSounds> ActionSounds;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FPGRYellowClockProbe;
#endif
    // 达到阈值只提交一次长按，直到下一次真实按下才重置。
    void OnHoldThreshold();
    // 从当前焚冲实例直接跳到回剑盾段，重复退出不会重播。
    void RequestYellowExit();
    // 监听成功起播和退出，提交形态变化。
    UFUNCTION()
    void OnActionChanged(FName ActionId, int64 InstanceId, ECombatActionEvent Event);
    // 在形态实际变化时通知动画和 HUD。
    void SetWeaponForm(ENanamiWeaponForm NewForm);

    UPROPERTY(Transient)
    TObjectPtr<UCombatComponent> Combat;
    UPROPERTY(Transient)
    TObjectPtr<UCombatMotionComponent> Motion;
    UPROPERTY(Config)
    ENanamiRank Rank = ENanamiRank::SSS;
    UPROPERTY(EditDefaultsOnly, Category = "Training", meta = (ClampMin = "0", ClampMax = "100"))
    float InitialStarlight = 100.f;
    bool bUseTrainingPreset = false;
    // 仅指定的训练模式允许低星芒点黄切盾斧，长按仍按实际星芒结算。
    UPROPERTY(Config)
    TSoftClassPtr<AGameModeBase> StarlightFreeTapTrainingMode;
    // 训练用输入阈值，单位为游戏秒。
    UPROPERTY(EditDefaultsOnly, Category = "Yellow Orb", meta = (ClampMin = "0.01", Units = "s"))
    float HoldThresholdSeconds = 0.25f; // 1015740, 5 logical frames

    void BeginMarkerTracking();
    void EndMarkerTracking();
    void AdvanceHold();
    void SettleSeparation();
    void SettleHeavy();
    void FinishUltimateEffect(double Overshoot = 0.);
    void CommitFirstSwitch();
    bool bFirstSwitch = true;
    bool bFirstUltimate = true;
    bool bFirstEnhancedFourth = true;
    float FormShield = 0.f;

    // 先将两种资源合并到 76 属性，130839 在第 15 帧取值并清空。
    int64 HeavyInstanceId = 0;
    bool bHeavySettled = false;
    bool bHeavyFullStar = false;
    int32 HeavySpent = 0;
    int32 PendingAxeUltimateStacks = 0;
    int32 CastAxeUltimateStacks = 0;

    ENanamiWeaponForm WeaponForm = ENanamiWeaponForm::SwordShield;
    void SetResources(float NewStarlight, int32 NewOverload, bool bNewOverloadCharged);
    void BeginAxeAction(FName ActionId, int64 InstanceId);
    void AdvanceAxeStep();
    void EndAxeStep();
    float Starlight = 0.f;
    int32 Overload = 0;
    bool bOverloadCharged = false;
    double YellowPressedAt = 0.0;
    bool bYellowPressed = false;
    bool bYellowFromHud = false;
    bool bHoldThresholdReached = false;
    int64 LastStartedInstanceId = 0;
    int64 AxeInstanceId = 0;
    int32 PendingAxeStep = INDEX_NONE;
    bool bAxeQualified = false;
    int64 HoldInstanceId = 0;
    // 180856 pays at separation start. 180855 waits for a fueled separation hit.
    bool bSeparationDamageReady = true;
    bool bSeparationRewardReady = true;
    void GrantOrRefreshBlazingEmblem();
    void ClearBlazingEmblem();
    bool bHasBlazingEmblem = false;
    double EmblemExpiresAt = 0.;
    FTimerHandle EmblemGrantTimer;
    FTimerHandle EmblemExpiryTimer;
    bool bExitRequested = false;
    bool bFirstSeparation = false;
    bool bReleasePending = false;
    FName DodgeFollowUp = NAME_None;
    double DodgeFollowUpEnd = 0.;
    bool bAdvancingHold = false;
    bool bShortHold = false;
    bool bSkippedWindup = false;
    bool bSeparated = false;
    bool bEnhancedSeparation = false;
    int32 HoldUnits = 0;
    // 130837 与 130839 共用 Attack51，释放时锁定实际技能，收尾时更新领域。
    int64 UltimateInstanceId = 0;
    int32 UltimateSkillId = 0;
    bool bUltimateEffectApplied = false;
    bool bWeapon512326 = false;
    bool bBurningField = false;
    double FieldExpiresAt = 0.0;
    int64 FieldCast = 0;
    FVector FieldCenter = FVector::ZeroVector;
    double EmberExpiresAt = 0.0;
    FTimerHandle HoldTimer;
};
