# PGR Combat UE5

基于 **Unreal Engine 5.8** 的个人单机项目，以《战双帕弥什》的七实·芒星之迹为例，研究 UE 角色系统的实现。**C++ 组件管理角色状态和动画实例，Data Asset 和蓝图类描述动作，TypeScript 通过 Puerts 接入角色规则。**

[组件关系](#组件关系) · [动作配置](#动作配置) · [实例与回调](#实例与回调) · [脚本接口](#脚本接口) · [渲染与加载](#渲染与加载) · [构建与测试](#构建与测试)

## 组件关系

从 [`APGRCombatCharacter`](Source/PGRCombat/Private/Character/PGRCombatCharacter.cpp) 开始读。构造函数用 `CreateDefaultSubobject` 创建两个组件，`PostInitializeComponents` 再把蓝图配置的网格、动画类和动作表交给相应组件。每个角色持有独立的组件实例，同一 GameInstance 内的角色共享脚本环境。

```mermaid
flowchart TD
    A[APGRCombatCharacter] -->|创建| C[UCombatComponent]
    A -->|创建| M[UCombatMotionComponent]
    C -->|请求播放| M
    C -->|查询规则| S[UCombatScriptSubsystem]
    M -->|读取配置| D[UCombatActionSet]
    S -->|Puerts| T[TypeScript · CharacterRules]
    D -->|引用类| B[UCombatMontageAbility]
```

- [**Combat**](Source/PGRCombat/Public/Combat/CombatComponent.h) 保存当前动作、实例编号和缓冲输入。组件默认关闭 Tick，需要等待动画窗口时才启用，清空缓冲时关闭。
- [**Motion**](Source/PGRCombat/Public/Motion/CombatMotionComponent.h) 持有动画实例的弱引用，按 Montage 的实际播放位置判断时间窗口。调整播放速率时，窗口跟随动画游标移动。
- **事件订阅**分为逻辑事件和动画事件。[UMG 控件](Source/PGRCombat/Private/UI/NanamiAbilityWidget.cpp)监听 `OnActionChanged` 获取动作状态。[特效组件](Source/PGRCombat/Private/Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.cpp)监听 `OnMontageStarted`，直接取得 Mesh、动画实例和起播位置。

## 动作配置

**配置可以共享，播放进度属于角色实例。** 多个角色可以引用同一份动作表，各自的 Motion 组件保存解析后的时间窗口，从自己的 Montage 实例读取播放位置。

1. [`UCombatActionSet`](Source/PGRCombat/Private/Motion/CombatActionSet.cpp) 继承自 `UDataAsset`。按 `ActionId` 查找 Ability 类时，优先查当前形态的覆盖表，未命中再查共用表。不同形态可以共用一套动作标识，只为有差异的条目指定新的类。
2. [`UCombatMontageAbility`](Source/PGRCombat/Public/Combat/CombatMontageAbility.h) 是项目自定义的 `UObject`。蓝图通过 `Instanced` 数组组合播放、缓冲和取消窗口等 Task。这些 Task 是配置对象，运行时由组件负责执行。
3. [`ResolvePlayback`](Source/PGRCombat/Private/Motion/CombatMotionComponent.cpp#L33-L49) 读取类默认对象（CDO），调用 [`ResolveTasks`](Source/PGRCombat/Private/Combat/CombatMontageAbility.cpp) 生成 `FCombatMontageTasks` 快照。空项、重复 Task 和越界窗口在调用 `Montage_Play` 前就会被拒绝。

## 实例与回调

同一份 Montage 连续播放两次，第一次的淡出回调可能在第二次起播后才到。此时资源指针和 `ActionId` 都可能相同，如何判断回调属于哪一次播放？

- **动画实例**　[Motion](Source/PGRCombat/Private/Motion/CombatMotionComponent.cpp#L90-L103) 保存 UE 分配的 `MontageInstanceId`。淡出委托捕获绑定时的 ID，只有仍匹配时才更新自然淡出标记。
- **逻辑实例**　[Combat](Source/PGRCombat/Private/Combat/CombatComponent.cpp#L637-L683) 分配递增编号，并把它绑定到结束委托。播放成功后才更新 `ActiveInstanceId`。旧实例的通知到达时，[`FinishAction`](Source/PGRCombat/Private/Combat/CombatComponent.cpp#L798-L818) 会在清理状态前检查编号。

**委托重入**也会改变当前实例。[`NotifyAction`](Source/PGRCombat/Private/Combat/CombatComponent.cpp#L820-L831) 广播时，监听者可能同步替换当前动作。广播返回后，组件再次核对实例编号，确保脚本只收到仍然有效的起播通知。

## 脚本接口

[`UCombatScriptSubsystem`](Source/PGRCombat/Private/Scripting/CombatScriptSubsystem.cpp) 随 GameInstance 初始化和销毁。它创建 QuickJS 环境，把自身作为 `CombatHost` 传入 [TypeScript 入口](TypeScript/PGR/main.ts)。脚本绑定三个委托后调用 `ConfirmStartup`，C++ 检查绑定是否齐全。初始化失败时解除绑定并释放环境。

| 委托 | 接口约定 |
| --- | --- |
| `RuleSetLookup` | 按 `RuleSetId` 查询[角色注册表](TypeScript/Combat/CharacterRoster.ts)，匹配时与 UE 的 `FName` 一样忽略大小写。 |
| `ActionResolver` | C++ 通过反射传递枚举名称，TS 返回动作标识。两端无需约定枚举的数值顺序。 |
| `ActionStarted` | 将 C++ 的 `int64` 实例编号传给 TS 的 `bigint` 参数，供角色规则识别本次调用。 |

[规则接口](TypeScript/Combat/CharacterRules.ts)和动作表可以分别扩展。目前只注册了七实，`UCombatComponent` 仍直接引用她的形态组件。第二名角色能复用多少代码，还有待验证。

## 渲染与加载

**特效预取与缓存所有权**　[`PrefetchClip`](Source/PGRCombat/Private/Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.cpp#L549-L588) 在线程池读取文件、解析帧索引，回到游戏线程后检查组件弱引用和加载代次，再通过 `RequestAsyncLoad` 请求材质。如果同步加载已经填入缓存，回调会保留原条目，因为正在播放的特效仍持有指向它的指针。

**渲染资源的作用域**　[`TrainingBloom`](Source/TrainingBloom/Private/TrainingBloomModule.cpp) 在 `PostConfigInit` 阶段注册着色器目录。[渲染 Pass](Source/TrainingBloom/Private/TrainingBloomPass.cpp#L61-L74) 在渲染依赖图（RDG）的黑板中按 `FSceneView` 分开保存权重与合成纹理，避免不同视图共用临时纹理，也避免组件跨帧持有 RDG 句柄。

## 构建与测试

[工程](PGRCombat.uproject)包含三个运行时模块。[PGRCombat](Source/PGRCombat/PGRCombat.Build.cs) 负责角色与 UI，私有依赖渲染模块 [TrainingBloom](Source/TrainingBloom/TrainingBloom.Build.cs)。[GardenerTarget](Source/GardenerTarget/GardenerTarget.Build.cs) 依赖 PGRCombat 和 PGRGardener 插件，在[接触事件适配组件](Source/GardenerTarget/Private/NanamiContactBridge.cpp)里连接双方的接口。

在仓库根目录编译 TypeScript，生成入口 `Content/JavaScript/PGR/main.js`。

```powershell
npm.cmd ci
npm.cmd run build
```

构建 `PGRCombatEditor` 前，需要用 Git LFS 拉取资源并[安装 Puerts](tools/install_puerts.py)。工具链版本见[环境记录](docs/environment.md)。公开仓库缺少部分园丁数据、音频和镜头曲线，完整场景与依赖这些内容的测试需要额外的本地资源。

[UE Automation 用例](Source/PGRCombat/Private/Tests)中，[`PGR.Presentation.CinematicHUD`](Source/PGRCombat/Private/Tests/NanamiPresentationTest.cpp#L1173-L1209) 通过 `FFunctionLatentCommand` 跨帧检查 UMG 状态。测试覆盖 Montage 自然结束和主动停止，分别验证玩家操作层恢复、敌方信息层保持可见。

## 资源与用途

本项目由个人开发，用于非商业学习与技术交流，我负责 UE 端的战斗逻辑、资源适配、表现接入与测试。角色模型、动画、场景、特效、界面图集与音频等素材来自《战双帕弥什》，相关权利归库洛游戏及各自权利人所有。

Unreal Engine、Puerts、QuickJS 和 TypeScript 各自遵循上游许可。仓库没有声明统一的开源许可证，展示内容不授予原作资源的再分发或商用许可。
