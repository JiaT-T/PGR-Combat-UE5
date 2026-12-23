#pragma once

#include "Components/ActorComponent.h"
#include "Animation/AnimMontage.h"
#include "Combat/CombatMontageAbility.h"
#include "CombatMotionComponent.generated.h"

class UCombatActionSet;
class UAnimInstance;
class ACharacter;
class USkeletalMeshComponent;

// 当前播放实例的起播信息。StartPosition 是本次起播在蒙太奇中的秒数。
struct FCombatMontagePlayback
{
    FName ActionId;
    USkeletalMeshComponent& Mesh;
    UAnimInstance& AnimInstance;
    const UAnimMontage& Montage;
    int32 InstanceId;
    float StartPosition;
};

enum class ECombatChainWindow : uint8
{
    Closed,
    Buffer,
    Chain
};

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class PGRCOMBAT_API UCombatMotionComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    DECLARE_EVENT_OneParam(UCombatMotionComponent, FOnMontageStarted, const FCombatMontagePlayback&);
    FOnMontageStarted OnMontageStarted;

    UPROPERTY(EditAnywhere, Category = "Combat")
    TObjectPtr<UCombatActionSet> ActionSet = nullptr;

    // 尝试按动作标识播放动画，并在该实例结束时调用回调。
    bool PlayAction(FName ActionId, ECombatCommand Command, FOnMontageEnded OnEnded, FName EntrySection = NAME_None);
    // 使用与起播相同的角色、Ability 和 Task 配置检查选中的动作。
    bool CanPlayAction(FName ActionId, ECombatCommand Command) const;
    // 查询本次按下应当被忽略、暂存，还是立即切到下一段。
    ECombatChainWindow GetChainWindow(bool bYellowTap = false) const;
    // 当前实例的播放进度是否已进入移动取消窗口。
    bool IsMoveCancelWindowOpen() const;
    // 读取当前动作交接给移动时的姿势淡出时长。
    float GetMoveBlendOutSeconds() const { return MoveBlendOutSeconds; }
    // 查询当前实例是否配置了专门接普攻的收势窗口，结束回调中仍可读取。
    bool HasBasicFollowUp() const { return BasicFollowUpChain.StartSeconds < BasicFollowUpChain.EndSeconds; }
    // 读取普攻专用窗口，其他指令沿用各自的衔接规则。
    ECombatChainWindow GetBasicFollowUpWindow() const;
    // 只认本实例的续段截止点。窗前、未配置、播放已失效时均不算收势。
    bool IsPastBasicFollowUpWindow() const
    {
        // 129130 is a negative CheckPassFrame. At exactly +0.30 the old chain has expired.
        return HasBasicFollowUp() && GetActionMontagePosition() + UE_KINDA_SMALL_NUMBER >= BasicFollowUpChain.EndSeconds;
    }
    // 判断已缓存的普攻是否到达可混入下一招的起点。
    bool HasReachedBasicFollowUpWindow() const;
    // 有此配置的动作只在自己的必杀窗口允许被替换。
    bool HasUltimateWindow() const { return UltimateChain.StartSeconds < UltimateChain.EndSeconds; }
    // 查询本帧按必杀应拒绝、缓存还是立即接管。
    ECombatChainWindow GetUltimateWindow() const;
    // 判断已接收的必杀输入是否经过开窗点。
    bool HasReachedUltimateWindow() const;
    // 查询当前实例能否接收闪避，含允许的自然淡出区间。
    ECombatChainWindow GetDodgeWindow() const;
    // 检查本实例已记住的闪避是否到达起播点。
    bool HasReachedDodgeWindow() const;
    // 兼容已有的立即续段查询，提前输入区间不视作已经开窗。
    bool IsInputBufferOpen() const { return GetChainWindow() == ECombatChainWindow::Chain; }
    // 判断一次已缓存的输入是否随动画越过了允许切招的起点。
    bool HasReachedChainWindow(bool bYellowTap = false) const;
    // 查询当前实例的衔接窗口是否仍在前方，可等待长按意图。
    bool IsBeforeChainWindow() const;
    // 返回本次实际播放的 Ability 是否要求完整收招。
    bool RequiresFullPlayback() const { return bRequireFullPlayback; }
    // 返回当前实例正在播放的段名，供分段表现读取。
    FName GetCurrentActionSection() const;
    float GetActionMontagePosition() const;
    bool GetActionSectionRange(FName Section, float& Start, float& End) const;
    // 仅在指定段内前移，保留本帧已走过的时间。
    bool AdvanceWithinActionSection(FName Section, float Seconds);
    // 取得本次播放配置指定的收势段。
    FName GetExitSection() const { return ExitSection; }
    // Only the running instance changes when two exits share a montage section.
    void SetExitWindows(float RecoverySeconds, float UltimateSeconds);
    // 检查活动实例是否仍处于指定段之前。
    bool IsBeforeActionSection(FName Section) const;
    // 仅向前跳到指定段，重复请求不会重播已经开始的段。
    bool JumpForwardToActionSection(FName Section);
    // 解除旧实例的控制权，并按指定时长混出其姿势。
    void StopAction(float BlendOutSeconds = 0.f);

private:
    // 只读解析播放配置，查询资格和真正播放复用此入口。
    bool ResolvePlayback(const ACharacter* Character, FName ActionId, ECombatCommand Command,
        UAnimInstance*& Anim, FCombatMontageTasks& Tasks) const;
    // 按实例 ID 取当前播放，收势窗口也可以读取该实例自然淡出时的播放位置。
    FAnimMontageInstance* GetPlayingInstance(bool bIncludeNaturalBlendOut = false) const;
    // 只有第一闪处于快速衔接区间时，再次起闪才属于同一组的第二闪。
    bool CanChainSecondDodge() const;
    // 成组闪避的精确帧边界允许微小浮点误差，避免多等一帧。
    // 只有短黄输入且本招配置了专用窗时，才覆盖通用技能球窗口。
    bool UsesYellowTapWindow(bool bYellowTap) const { return bYellowTap && YellowTapChain.StartSeconds < YellowTapChain.EndSeconds; }
    TWeakObjectPtr<UAnimInstance> PlayingAnimInstance;
    int32 MontageInstanceId = INDEX_NONE;
    FName ExitSection = NAME_None;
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
    float DodgePairRestartPosition = 0.f;
    FCombatAbilityWindow UltimateBuffer;
    FCombatAbilityWindow UltimateChain;
    bool bBlendingOutNaturally = false;
    bool bRequireFullPlayback = false;
};
