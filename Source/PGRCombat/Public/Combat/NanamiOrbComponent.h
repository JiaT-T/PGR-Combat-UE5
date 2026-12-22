#pragma once

#include "Components/ActorComponent.h"
#include "NanamiOrbComponent.generated.h"

class UCombatComponent;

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

    // 按当前颜色的实际库存查询可用消球组。超算的实际支出和有效档位单独结算。
    UFUNCTION(BlueprintPure, Category = "Orbs")
    int32 GetPingGroupSize(ENanamiOrbColor Color) const;
    // 只读本次已提交的有效档位，超算消一算三，不能由扣球后的库存反推。
    int32 GetCommittedPings(int64 InstanceId) const { return InstanceId == LastAppliedInstanceId ? LastPings : 0; }
    void RegisterBasicHit();
    bool TryGrantMatrixPing();
    void ResetTrainingStock();
    float GetMatrixCooldown() const;
    void RefreshMatrixPing();
    void GrantWeaponUltimateBalls();

    // 130810 的格挡窗口只存在于当前一段起手；调用者需提供真实接触来源。
    UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "Orbs|Guard")
    bool HasGuardOpportunity(ENanamiOrbColor Color) const;
    virtual bool HasGuardOpportunity_Implementation(ENanamiOrbColor Color) const;
    bool TryGuardContact(const AActor* Source, int32 MissileId = 0);
    bool HasCrystalProtection() const;

    // 将脚本计算出的信号球结算一次应用到仍有效的动作实例。
    UFUNCTION()
    void ApplyOrbResult(int64 InstanceId, ENanamiOrbColor Color, int32 SpentOrbs, int32 EffectivePings, int32 SpentStars,
                        bool bOpening);

    UPROPERTY(BlueprintAssignable, Category = "Orbs")
    FNanamiOrbStateChanged OnOrbStateChanged;

protected:
    // 应用训练预设，记录用于校验结算实例的战斗组件。
    virtual void BeginPlay() override;
    // 退出关卡时清理本角色的二段计时器。
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    // 仅显式启用训练预设时使用旧版固定库存。
    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "0", ClampMax = "16"))
    int32 InitialRedStock = 5;

    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "0", ClampMax = "16"))
    int32 InitialBlueStock = 3;

    UPROPERTY(EditAnywhere, Category = "Training|Orbs", meta = (ClampMin = "0", ClampMax = "2"))
    int32 InitialStars = 0;

    // 训练场验证耗星时可启用。最后一星先完成正式结算，再补回两星。
    UPROPERTY(EditAnywhere, Category = "Training|Orbs")
    bool bRefillTrainingStars = false;

    UPROPERTY(Transient)
    TObjectPtr<UCombatComponent> Combat;

    FRandomStream BallRandom;
    ENanamiOrbColor RandomColor();
    void AddBalls(ENanamiOrbColor Color, int32 Count);
    void CheckHitWindow();
    void ClearMatrixPing();
    void ClearDirectFollowUp();
    void SetBothFollowUps(bool bEnabled);

    FTimerHandle DirectTimer;
    FTimerHandle MatrixTimer;
    FTimerHandle HitTimer;
    double LastHitAt = 0.0;
    double MatrixReadyAt = 0.0;
    double GuardReadyAt = 0.0;
    double CrystalProtectionEnd = 0.0;
    int64 LastGuardInstance = 0;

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
    int32 LastPings = 0;
};
