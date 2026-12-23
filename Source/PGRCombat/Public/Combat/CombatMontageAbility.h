#pragma once

#include "Combat/CombatTypes.h"
#include "UObject/Object.h"
#include "CombatMontageAbility.generated.h"

class UAnimMontage;

// Task 的配置只存在于 Ability 蓝图上，不随每一段播放修改。
UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced)
class PGRCOMBAT_API UCombatAbilityTask : public UObject
{
    GENERATED_BODY()
};

UCLASS(meta = (DisplayName = "Play Montage"))
class PGRCOMBAT_API UCombatPlayMontageTask : public UCombatAbilityTask
{
    GENERATED_BODY()

public:
    // 默认从起点播放整段 Montage；选择 Section 时只播放指定段。
    UPROPERTY(EditAnywhere, Category = "Task")
    TObjectPtr<UAnimMontage> Montage = nullptr;

    UPROPERTY(EditAnywhere, Category = "Task")
    FName Section = NAME_None;

    // 原包 DoCastSkillEx 可从指定逻辑帧入场。窗口仍使用完整 Montage 的绝对时间。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float EntryOffsetSeconds = 0.f;

    // 可主动提前结束攻击的 Montage 在这里指定收势段。
    UPROPERTY(EditAnywhere, Category = "Task")
    FName ExitSection = NAME_None;

    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0.01"))
    float PlayRate = 1.f;
};

UCLASS(Abstract)
class PGRCOMBAT_API UCombatWindowTask : public UCombatAbilityTask
{
    GENERATED_BODY()

public:
    // 默认从 Montage 起点计时；指定参考 Section 的 Task 从该段起点计时。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float StartSeconds = 0.f;

    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float EndSeconds = 0.f;
};

UCLASS(meta = (DisplayName = "Input Buffer"))
class PGRCOMBAT_API UCombatInputBufferTask : public UCombatWindowTask
{
    GENERATED_BODY()
};

UCLASS(meta = (DisplayName = "Chain Window"))
class PGRCOMBAT_API UCombatChainWindowTask : public UCombatWindowTask
{
    GENERATED_BODY()

public:
    // 允许在本次 Montage 自然淡出时继续按配置的时间窗接招。
    UPROPERTY(EditAnywhere, Category = "Task")
    bool bAllowDuringNaturalBlendOut = false;
};

// 为再次短按黄球指定独立的窗口，起止位置取当前 Montage 的播放时间。
UCLASS(meta = (DisplayName = "Yellow Orb Tap Follow-up"))
class PGRCOMBAT_API UCombatYellowTapWindowTask : public UCombatWindowTask
{
    GENERATED_BODY()

public:
    // 在开窗前的这段时间里，可以缓存一次已经松手的短按。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float BufferLeadSeconds = 0.f;
};

// 来源动作可单独配置闪避窗口。分段动作按指定 Section 的本地时间填写。
UCLASS(meta = (DisplayName = "Dodge Follow-up Window"))
class PGRCOMBAT_API UCombatDodgeWindowTask : public UCombatWindowTask
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category = "Task")
    FName RelativeToSection = NAME_None;

    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float BufferLeadSeconds = 0.f;

    // 仅闪避招式使用。从第二闪起手算起，到此时可以开始下一组；零表示不区分组次。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float PairRestartSeconds = 0.f;
};

// 为本招单独指定允许交还移动控制的时间。
UCLASS(meta = (DisplayName = "Movement Cancel Window"))
class PGRCOMBAT_API UCombatMoveCancelWindowTask : public UCombatWindowTask
{
    GENERATED_BODY()

public:
    // 方向输入接管后，攻击姿势混入移动姿势的时长。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float BlendOutSeconds = 0.13f;
};

// 此动作仅在指定区间允许必杀接管。指定 Section 时起止秒数从该段入口计。
UCLASS(meta = (DisplayName = "Ultimate Interrupt Window"))
class PGRCOMBAT_API UCombatUltimateWindowTask : public UCombatWindowTask
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category = "Task")
    FName RelativeToSection = NAME_None;

    // 开窗前可记住一次必杀输入，提前量不会跨入上一段。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float BufferLeadSeconds = 0.f;
};

// 允许从本招的收势接普攻。三个时间点均从完整 Montage 起点算起。
UCLASS(meta = (DisplayName = "Basic Attack Follow-up"))
class PGRCOMBAT_API UCombatBasicFollowUpTask : public UCombatAbilityTask
{
    GENERATED_BODY()

public:
    // 从此处开始接收提前按下的普攻。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float BufferStartSeconds = 0.f;

    // 从此处起消费缓存，或在按下普攻时立即混入下一招。
    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float ChainStartSeconds = 0.f;

    UPROPERTY(EditAnywhere, Category = "Task", meta = (ClampMin = "0", Units = "s"))
    float EndSeconds = 0.f;
};

// 解析后的窗口快照属于播放实例，默认空区间不会接收输入。
struct FCombatAbilityWindow
{
    float StartSeconds = 0.f;
    float EndSeconds = 0.f;

    // 检查播放游标是否位于窗口内，起点可按需容纳逐帧累加的浮点误差。
    bool Contains(float Position, float StartTolerance = 0.f) const
    {
        return StartSeconds < EndSeconds && Position + StartTolerance >= StartSeconds && Position <= EndSeconds;
    }
};

struct FCombatMontageTasks
{
    UAnimMontage* Montage = nullptr;
    FName Section = NAME_None;
    FName ExitSection = NAME_None;
    float StartPosition = 0.f;
    float PlayRate = 1.f;
    bool bRequireFullPlayback = false;
    FCombatAbilityWindow InputBuffer;
    FCombatAbilityWindow ChainWindow;
    bool bAllowChainDuringNaturalBlendOut = false;
    FCombatAbilityWindow MoveCancelWindow;
    float MoveBlendOutSeconds = 0.f;
    FCombatAbilityWindow BasicFollowUpBuffer;
    FCombatAbilityWindow BasicFollowUpChain;
    FCombatAbilityWindow YellowTapBuffer;
    FCombatAbilityWindow YellowTapChain;
    FCombatAbilityWindow DodgeBuffer;
    FCombatAbilityWindow DodgeChain;
    FCombatAbilityWindow DodgePairRestartBuffer;
    FCombatAbilityWindow UltimateBuffer;
    FCombatAbilityWindow UltimateChain;
};

// 每个子蓝图配置一招。类默认值只保存编排，每次播放和缓存的状态属于角色。
UCLASS(Abstract, Blueprintable)
class PGRCOMBAT_API UCombatMontageAbility : public UObject
{
    GENERATED_BODY()

public:
    UPROPERTY(EditDefaultsOnly, Category = "Ability")
    ECombatCommand Command = ECombatCommand::BasicAttack;

    // 完整播放保护普通输入和移动，专用窗口分别控制普攻、移动取消与必杀接管。
    UPROPERTY(EditDefaultsOnly, Category = "Ability")
    bool bRequireFullPlayback = false;

    // 至少需要一个播放 Task，提前输入和立即衔接分别按需添加。
    UPROPERTY(EditDefaultsOnly, Instanced, Category = "Ability")
    TArray<TObjectPtr<UCombatAbilityTask>> Tasks;

    // 在启动前验证 Task 组合并解析为只供本次播放使用的快照。
    bool ResolveTasks(FCombatMontageTasks& OutTasks) const;
};
