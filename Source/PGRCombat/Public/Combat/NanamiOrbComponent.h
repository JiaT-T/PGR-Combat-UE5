#pragma once

#include "Combat/CombatTypes.h"
#include "Components/ActorComponent.h"
#include "NanamiOrbComponent.generated.h"

class UCombatComponent;
class UCombatScriptSubsystem;

UENUM(BlueprintType)
enum class ENanamiOrbColor : uint8
{
    Red,
    Blue
};

USTRUCT(BlueprintType)
struct PGRCOMBAT_API FNanamiOrbState
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Orbs")
    int32 RedStock = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Orbs")
    int32 BlueStock = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Orbs")
    int32 Stars = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Orbs")
    bool bRedFollowUp = false;

    UPROPERTY(BlueprintReadOnly, Category = "Orbs")
    bool bBlueFollowUp = false;

    UPROPERTY(BlueprintReadOnly, Category = "Orbs")
    bool bRedTriplePing = false;

    UPROPERTY(BlueprintReadOnly, Category = "Orbs")
    bool bBlueTriplePing = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNanamiOrbStateChanged, const FNanamiOrbState&, State);

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class PGRCOMBAT_API UNanamiOrbComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    static constexpr int32 MaxStock = 16;

    // 返回此角色的信号球快照，供脚本选招及界面首次显示使用。
    UFUNCTION(BlueprintPure, Category = "Orbs")
    FNanamiOrbState GetOrbState() const { return OrbState; }

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    bool SetTrainingStock(ENanamiOrbColor Color, int32 Count);
#endif

    // 返回训练场为普通二段预置的同色组大小，实际原作选组策略待验证。
    UFUNCTION(BlueprintPure, Category = "Orbs")
    int32 GetTrainingGroupSize(ENanamiOrbColor Color) const;

    // 敌方攻击接入后提供格挡机会查询；默认无机会，由正常的一段动作起手。
    UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "Orbs|Guard")
    bool HasGuardOpportunity(ENanamiOrbColor Color) const;
    // 未提供敌方攻击窗口与距离时没有可格挡目标。
    virtual bool HasGuardOpportunity_Implementation(ENanamiOrbColor Color) const;

    // 将脚本计算出的信号球结算一次应用到仍有效的动作实例。
    UFUNCTION()
    void ApplyOrbResult(int64 InstanceId, ENanamiOrbColor Color, int32 SpentOrbs, int32 EffectivePings, int32 SpentStars,
                        bool bFollowUp, bool bTriplePing);

    UPROPERTY(BlueprintAssignable, Category = "Orbs")
    FNanamiOrbStateChanged OnOrbStateChanged;

protected:
    // 应用训练预设并监听同一角色已确认起播的动作。
    virtual void BeginPlay() override;
    // 退出关卡时移除本实例的订阅。
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    // 仅在动作成功开始后通知脚本结算，淡出和结束回调不扣资源。
    UFUNCTION()
    void OnCombatActionChanged(FName ActionId, int64 InstanceId, ECombatActionEvent Event);

    // 当前训练用例的起始库存。原作的入场库存规则确认后再提供相应预设。
    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "0", ClampMax = "16"))
    int32 InitialRedStock = 5;

    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "0", ClampMax = "16"))
    int32 InitialBlueStock = 3;

    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "0", ClampMax = "2"))
    int32 InitialStars = 0;

    // 训练场验证耗星时可启用。最后一星先完成正式结算，再补回两星。
    UPROPERTY(EditAnywhere, Category = "Training|Orbs")
    bool bRefillTrainingStars = false;

    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "1", ClampMax = "3"))
    int32 TrainingRedGroupSize = 3;

    UPROPERTY(Transient)
    TObjectPtr<UCombatComponent> Combat;

    UPROPERTY(Transient)
    TObjectPtr<UCombatScriptSubsystem> ScriptHost;

    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "1", ClampMax = "3"))
    int32 TrainingBlueGroupSize = 3;

    // GP 录像中红蓝各自约三秒到期，使用游戏时间以跟随暂停。
    UPROPERTY(EditDefaultsOnly, Category = "Orbs", meta = (ClampMin = "0.01"))
    float FollowUpDuration = 3.f;

    // 刷新指定颜色的二段图标及其独立期限。
    void SetFollowUp(ENanamiOrbColor Color, bool bEnabled);
    // 到期只归还对应颜色，再刷新 HUD。
    void ExpireFollowUp(ENanamiOrbColor Color);

    FTimerHandle RedFollowUpTimer;
    FTimerHandle BlueFollowUpTimer;
    FNanamiOrbState OrbState;
    int64 LastAppliedInstanceId = 0;
};
