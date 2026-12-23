#pragma once

#include "Combat/CombatTypes.h"
#include "Components/ActorComponent.h"
#include "CombatComponent.generated.h"

class AController;
class APawn;
class UDamageType;
class UAnimMontage;
class UCombatMotionComponent;
class UCombatScriptSubsystem;
enum class ECombatChainWindow : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCombatActionChanged, FName, ActionId, int64, InstanceId, ECombatActionEvent, Event);

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class PGRCOMBAT_API UCombatComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    // 仅在等待消费提前按下的输入时启用 Tick。
    UCombatComponent();

    // 在角色蓝图的 Combat 组件上选择 TypeScript 中注册的规则。
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
    FName RuleSetId;

    // 失去输入控制权时同时丢弃缓存与尚未确认的长按。
    void CancelPlayerInput();

    // 只允许已经确认的格挡替换命中时的起手实例。
    bool StartGuardResponse(int64 OpeningInstance);

    // 取消挂在当前实例上的提前输入，角色失去控制时也要清理。
    void ClearBufferedInput();
    void CancelBufferedYellowHold();

    // 当前实例锁定普通打断与移动，专用窗口由对应入口检查。
    UFUNCTION(BlueprintPure, Category = "Combat")
    bool IsActionLocked() const;
    bool CanQueueSignalOrb() const;

    // 当前动作是否配置了接普攻的专用窗口，供脚本选择当前形态的首段。
    UFUNCTION(BlueprintPure, Category = "Combat")
    bool HasBasicFollowUp() const;

    // 当前普攻已失去续段资格，允许新按键按当前形态重起首段。
    UFUNCTION(BlueprintPure, Category = "Combat")
    bool CanRestartBasicAttack() const;

    // 提交带有按键阶段的指令，并返回本次受理结果。
    UFUNCTION(BlueprintCallable, Category = "Combat")
    ECombatInputResult SubmitInput(ECombatCommand Command, ECombatInputPhase Phase, FVector WorldDirection = FVector::ZeroVector);

    // 查询此刻按下必杀能否直接起播；只可缓存时返回 false。
    UFUNCTION(BlueprintPure, Category = "Combat|Ultimate")
    bool CanStartUltimate();
    // 读取本角色已结算的必杀能量，独立于七实的星芒和超量。
    UFUNCTION(BlueprintPure, Category = "Combat|Ultimate")
    int32 GetUltimateSP() const { return UltimateSP; }
    // 返回单次必杀所需能量，HUD 无需另配阈值。
    UFUNCTION(BlueprintPure, Category = "Combat|Ultimate")
    int32 GetUltimateSPCost() const { return UltimateSPCost; }
    // 只比较已结算能量与释放门槛，动作窗口由输入受理时另行判定。
    UFUNCTION(BlueprintPure, Category = "Combat|Ultimate")
    bool HasUltimateSP() const { return UltimateSPCost > 0 && UltimateSP >= UltimateSPCost; }
    // 在实际写入能量后通知界面重读。
    FSimpleMulticastDelegate OnUltimateSPChanged;
    // 写入角色能量。训练场 GM 和成功发动必杀共用这个入口。
    void SetUltimateSP(int32 NewSP);
    void AddUltimateSP(int32 Amount);

    UFUNCTION(BlueprintPure, Category = "Combat|Life")
    float GetCurrentLife() const { return CurrentLife; }
    bool IsReacting() const { return bInHitReaction; }
    void StartHitReaction();
    void FinishHitReaction(bool bRespawn);
    UFUNCTION(BlueprintPure, Category = "Combat|Life")
    float GetMaxLife() const { return FMath::Max(1.f, TrainingMaxLife); }
    UFUNCTION(BlueprintCallable, Category = "Combat|Life")
    void RestoreLife(float Amount);
    void InitializeTrainingLife(float Maximum);
    FSimpleMulticastDelegate OnLifeChanged;

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    bool TryTrainingAction(FName Action, FString& Message);
    void CancelTrainingBasicGesture() { ResetBasicPress(); }
#endif

    // 主动停止并结算当前动作。
    UFUNCTION(BlueprintCallable, Category = "Combat")
    void InterruptActiveAction();

    // 允许窗口内的方向输入打断当前动作，并确认控制权可以交还移动。
    bool TryCancelForMovement();

    // 返回正在播放的动作标识，空闲时返回空标识。
    UFUNCTION(BlueprintPure, Category = "Combat")
    FName GetActiveActionId() const { return ActiveActionId; }

    // 返回本次出招的实例编号，空闲时返回零。
    UFUNCTION(BlueprintPure, Category = "Combat")
    int64 GetActiveInstanceId() const { return ActiveInstanceId; }

    // 返回已起播闪避的世界方向，后闪与其他动作返回零向量。
    const FVector& GetActiveDodgeDirection() const { return ActiveDodgeDirection; }

    // 两种闪避从实际起播到退出期间，使用同一套训练场取景过渡。
    bool IsDodging() const { return ActiveInstanceId != 0 && ActiveCommand == ECombatCommand::Dodge; }

    // Shared by dodge admission and the HUD. Npc 1308 uses Attrib 1022.
    UFUNCTION(BlueprintPure, Category = "Combat|Dodge HUD")
    float GetDodgeDisplayFraction() const;
    UFUNCTION(BlueprintPure, Category = "Combat|Dodge HUD")
    bool IsDodgeDisplayDepleted() const;
    // World seconds since the accepted spend, only during the no-recovery interval.
    TOptional<double> GetDodgeDepletionElapsed() const;
    FSimpleMulticastDelegate OnDodgeInputPressed;

    UPROPERTY(BlueprintAssignable, Category = "Combat")
    FCombatActionChanged OnActionChanged;

protected:
    // 进入世界时连接角色的动作组件。
    virtual void BeginPlay() override;
    // 退出世界时停止受理输入并结束动作。
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 根据当前 Montage 的实际进度消费缓存。
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
    bool bInHitReaction = false;
    UFUNCTION()
    void OnOwnerDamaged(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* Instigator, AActor* DamageCauser);
    UFUNCTION()
    void OnOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
    UFUNCTION()
    void OnOwnerInflictedDamage(float Damage, const UDamageType* DamageType, AActor* DamagedActor, AActor* DamageCauser);
    void SetLife(float Amount);
    TWeakObjectPtr<AController> DamageSourceController;
    int64 LastBasicSPEarnedInstance = 0;
    UPROPERTY(EditDefaultsOnly, Category = "Combat|Life", meta = (ClampMin = "1"))
    float TrainingMaxLife = 10611.f;
    float CurrentLife = 0.f;

    double LastDodgeDisplaySpend = 0.0;
    float DodgeDisplayAfterSpend = 1.f;
    bool HasDodgeResource() const;
    void CommitDodgeDisplaySpend();

    // 盾斧待机按下即起手，连段中记录按下窗口，同时开始判断这次长按。
    ECombatInputResult BeginBasicPress(FName TapAction);
    // 松手时按当初按下的窗口确认轻击，避免边缘输入因松手晚一帧丢失。
    ECombatInputResult ReleaseBasicPress();
    // 长按达到阈值只提交一次，由动作窗口决定实际起播时刻。
    void ConfirmBasicHold();
    // 清除尚在分辨的短按和长按，解除对应计时器。
    void ResetBasicPress();
    // 把已成立的输入保留到本实例开窗或自然结束。
    ECombatInputResult BufferInput(ECombatCommand Command, ECombatInputPhase Phase, FName ActionId, bool bWaitForWindow,
        const FVector& Direction = FVector::ZeroVector);
    // 尝试以另一类指令打断当前普攻，仅在新动作成功起播后通知旧实例。
    ECombatInputResult TryInterruptBasicAttack(ECombatCommand Command, FName ActionId);
    // 只在当前动作明确配置的必杀窗口内排队或切招，普通动作可直接让出控制。
    ECombatInputResult SubmitUltimate(FName ActionId);
    // 请求入口和只读查询共用能量与当前动作的受理条件。
    ECombatChainWindow GetUltimateInputWindow() const;
    // 闪避仅在待机或来源动作授权的窗口发动，缓存保留按键当帧的方向。
    ECombatInputResult SubmitDodge(FName ActionId, const FVector& Direction);
    // 播放选定动作，并用指定事件结算被替换的实例。
    ECombatInputResult StartAction(ECombatCommand Command, FName ActionId, ECombatActionEvent PreviousEvent,
        const FVector& Direction = FVector::ZeroVector);
    // 再次确认当前实例储存的出招意图仍有效，然后尝试切招一次。
    bool ConsumeBufferedInput(ECombatActionEvent PreviousEvent);

    // 停止已经获准打断的活动实例，统一处理缓存和结束事件。
    void StopActiveAction(float BlendOutSeconds = 0.f);
    // 接收指定动作实例的动画结束通知。
    void OnMontageEnded(UAnimMontage* Montage, bool bInterrupted, int64 InstanceId);
    // 结束给定实例并广播本次结算结果。
    void FinishAction(int64 InstanceId, ECombatActionEvent Event);
    // 分发一次动作生命周期通知。
    void NotifyAction(FName ActionId, int64 InstanceId, ECombatActionEvent Event);

    UPROPERTY(Transient)
    TObjectPtr<UCombatMotionComponent> Motion = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UCombatScriptSubsystem> ScriptHost = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input", meta = (ClampMin = "0.01", Units = "s"))
    float BasicHoldThresholdSeconds = 0.25f; // 1015740, five 20 Hz frames

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Ultimate", meta = (ClampMin = "1"))
    int32 UltimateSPCost = 80;
    UPROPERTY(Transient)
    int32 UltimateSP = 0;

    FTimerHandle BasicHoldTimer;
    double BasicPressedAt = -1.0;
    FName TapActionAtPress = NAME_None;
    // 轻击续段资格只属于开窗的实例，持续按住另由 BasicHoldTimer 识别。
    int64 TapWindowInstanceId = 0;

    FName ActiveActionId = NAME_None;
    // 只在实例活动期间读取，区分同一指令的续段与高优先级技能打断。
    ECombatCommand ActiveCommand = ECombatCommand::BasicAttack;
    int64 ActiveInstanceId = 0;
    int64 LastInstanceId = 0;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    int64 ReplayableTrainingInstance = 0;
#endif
    FVector ActiveDodgeDirection = FVector::ZeroVector;
    FName BufferedActionId = NAME_None;
    FVector BufferedDirection = FVector::ZeroVector;
    ECombatCommand BufferedCommand = ECombatCommand::BasicAttack;
    ECombatInputPhase BufferedPhase = ECombatInputPhase::Pressed;
    bool bEndingPlay = false;
};
