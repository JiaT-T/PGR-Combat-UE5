#pragma once

#include "Combat/CombatTypes.h"
#include "GameFramework/Character.h"
#include "PGRCombatCharacter.generated.h"

class UCombatActionSet;
class UCombatComponent;
class UCombatMotionComponent;
class UInputAction;
class UInputMappingContext;
class UEnhancedInputLocalPlayerSubsystem;
struct FInputActionValue;

UCLASS()
class PGRCOMBAT_API APGRCombatCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    // 构造可由玩家控制的战斗角色。
    APGRCombatCharacter();
    // 在本地玩家重新接管角色时恢复战斗输入。
    void PawnClientRestart() override;
    // 失去控制权时释放本角色占用的输入映射。
    void UnPossessed() override;
    // 全程锁定的技能中忽略玩家平移输入，动画自身根位移照常生效。
    bool IsMoveInputIgnored() const override;
    // Enhanced Input has evaluated the axis even if the action callback ran first.
    FVector GetCombatMoveDirection() const;
    // HUD 和 Enhanced Input 共用方向采样、形态拦截与战斗输入缓冲。
    void OnCombatInput(ECombatCommand Command, ECombatInputPhase Phase);

protected:
    // 在组件就绪后应用角色的表现配置。
    void PostInitializeComponents() override;
    // 在同一个输入组件上绑定基础移动和战斗指令。
    void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    // 角色离开世界时收回战斗输入。
    void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    // 撤销本角色先前注册的战斗输入映射。
    void RemoveCombatMapping();
    // 将本帧二维输入转换为训练镜头朝向下的移动意图。
    void OnMove(const FInputActionValue& Value);
    // 把方向轴投到当前镜头所在的水平面，移动和方向闪共用。
    FVector GetWorldMoveDirection(FVector2D Axis) const;
    // 让方向闪从起手就沿输入位移，角色按移动组件的角速度逐帧转身。
    FTransform OrientDodgeRootMotion(const FTransform& WorldMotion, UCharacterMovementComponent* Movement, float DeltaSeconds);
    // 让成功起播的动作接管移动和朝向，动作结算后恢复移动转向。
    UFUNCTION()
    void OnCombatActionChanged(FName ActionId, int64 InstanceId, ECombatActionEvent Event);

    UPROPERTY(VisibleAnywhere, Category = "Combat")
    TObjectPtr<UCombatComponent> Combat;

    UPROPERTY(VisibleAnywhere, Category = "Combat")
    TObjectPtr<UCombatMotionComponent> Motion;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TObjectPtr<UInputMappingContext> CombatMapping;

    UPROPERTY(EditDefaultsOnly, Category = "Movement|Input")
    TObjectPtr<UInputAction> MoveAction;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TObjectPtr<UInputAction> BasicAttackAction;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TObjectPtr<UInputAction> RedOrbAction;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TObjectPtr<UInputAction> BlueOrbAction;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TObjectPtr<UInputAction> YellowOrbAction;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TObjectPtr<UInputAction> UltimateAction;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TObjectPtr<UInputAction> DodgeAction;

    // 需要区分按下、松开、取消的指令，其余指令只在按下时触发。
    UPROPERTY(EditDefaultsOnly, Category = "Combat|Input")
    TSet<ECombatCommand> CommandsWithRelease = { ECombatCommand::BasicAttack };

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Presentation")
    TObjectPtr<USkeletalMesh> FighterMesh;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Presentation")
    TSubclassOf<UAnimInstance> FighterAnimClass;

    // 修正导入骨架与显示网格叠加的长度缩放，只影响胶囊体接收的动画位移。
    UPROPERTY(EditDefaultsOnly, Category = "Combat|Presentation", meta = (ClampMin = "0.0"))
    float FighterRootMotionTranslationScale = 1.0f;

    UPROPERTY(EditDefaultsOnly, Category = "Combat|Presentation")
    TObjectPtr<UCombatActionSet> ActionSet;

    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;
};
