# 七实·芒星之迹 · UE5 单机战斗系统

个人战斗客户端作品，以《战双帕弥什》的七实·芒星之迹和园丁为例，在 **Unreal Engine 5.8** 中实现从输入、选招、动画窗口、命中结算到镜头、声音与特效的完整单机对练流程。可以在剑盾和盾斧之间切换，练习格挡反击、极限闪避、超算空间、焚烧和雷两条路线，以及两种形态的必杀。

[**下载 Win64 完整试玩包**](https://github.com/JiaT-T/PGR-Combat-UE5/releases/latest) · [上手与操作](#上手与操作) · [组件关系](#组件关系) · [动作配置](#动作配置) · [实例与回调](#实例与回调) · [脚本接口](#脚本接口) · [渲染与加载](#渲染与加载) · [构建与测试](#构建与测试)

## 上手与操作

在 Release 的 Assets 中选择 `PGRCombat-Nanami-Win64-Full.zip`。完整解压到新目录，双击 **`Play-PGR.cmd`**。默认进入 Exb 训练场，园丁会主动接近和攻击。试玩包为 Win64 Development，默认 1440 × 810 窗口，需 Windows x64 和支持 DirectX 12 的显卡及驱动。无需安装 UE 编辑器、Node.js 或原游戏。缺少 VC++ 运行库时可安装包内的 `Engine/Extras/Redist/en-us/vc_redist.x64.exe`。

| 操作 | 键鼠 |
| --- | --- |
| 移动、转动镜头、缩放 | WASD、移动鼠标、滚轮 |
| 普攻、盾斧蓄力重击 | 左键或 J，满足条件后长按 |
| 闪避、红球、蓝球、黄球 | 左 Shift、1、2、3 |
| 形态必杀 | SP 达到 80 后按 R |
| 切换目标、解除锁定 | Tab、反引号键 |
| 切换园丁主动攻击、请求一次攻击、重置目标 | U、I、Y |
| 操作 HUD、训练面板、开发控制台 | 按住左 Alt、等号键、F10 |

**快速看两种必杀**　用 `Play-PGR-Full.cmd` 起步，按 U 暂停园丁主动攻击。这个预设给 100 星芒，SP 从 0 开始。按 F10 输入 `NanamiSP 80` 回车，关闭控制台后按 R 看剑盾必杀。要看盾斧必杀，可重新启动同一预设，补充 SP，点按 3 切形后再按 R。伤害数字与连击数默认隐藏，控制台输入 `pgr.ShowDamageAndCombo 1` 可显示。

**从零练一轮**　在解压目录的命令提示符中运行 `Play-Routes.cmd -NanamiOrbSeed=1`。园丁有百万生命且默认不主动攻击。以 SSS、5 红 3 蓝起步，贴近园丁，沿动作衔接窗口依次按 **1 → 1 → 2**，获得 100 星芒。

- **雷路线**　点按 3 切盾斧，按节奏打完四段普攻，长按 J 触发重击，SP 满足条件后按 R。
- **焚烧路线**　重开同一配置，攒好星芒后从剑盾起手，长按 3 消耗星芒。等动作完成、武器分离回到剑盾后，按 R 释放必杀。

其他入口有标准地图 `Play-Nanami.cmd`、三园丁切换目标 `Play-Targets.cmd`，以及 80 级与专武被动预览 `Play-Stats.cmd`。普通启动不固定信号球随机种子。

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

[规则接口](TypeScript/Combat/CharacterRules.ts)和动作表各自独立。目前只注册七实，`UCombatComponent` 仍直接引用她的形态组件。项目沿用自定义 Ability 和 Task，未使用 Gameplay Ability System。

## 渲染与加载

**角色和必杀演出**　[角色光照组件](Source/PGRCombat/Private/Rendering/NanamiFaceLightingComponent.cpp)与[分层材质](Content/Rendering/Nanami/Fidelity/Layers)处理角色自阴影和刘海下的眉眼可见性。盾斧必杀按动作时间切换两页图集。演出中断时，提前结束本次特写关联的爆发特效，独立持续的场地效果按原有寿命更新。

**特效预取与缓存所有权**　[特效组件](Source/PGRCombat/Private/Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.cpp)在切形和连段时预取后续攻击、重击落地等资源。`PrefetchClip` 在线程池读取文件、解析帧索引，回到游戏线程后检查组件弱引用和加载代次，再通过 `RequestAsyncLoad` 请求材质。如果同步加载已经填入缓存，回调会保留原条目，因为正在播放的特效仍持有指向它的指针。

**渲染资源的作用域**　[`TrainingBloom`](Source/TrainingBloom/Private/TrainingBloomModule.cpp) 在 `PostConfigInit` 阶段注册着色器目录。[渲染 Pass](Source/TrainingBloom/Private/TrainingBloomPass.cpp#L61-L74) 在渲染依赖图（RDG）的黑板中按 `FSceneView` 分开保存权重与合成纹理，避免不同视图共用临时纹理，也避免组件跨帧持有 RDG 句柄。

## 构建与测试

[工程](PGRCombat.uproject)包含三个运行时模块。[PGRCombat](Source/PGRCombat/PGRCombat.Build.cs) 负责角色与 UI，私有依赖渲染模块 [TrainingBloom](Source/TrainingBloom/TrainingBloom.Build.cs)。[GardenerTarget](Source/GardenerTarget/GardenerTarget.Build.cs) 依赖 PGRCombat 和 PGRGardener 插件，在[接触事件适配组件](Source/GardenerTarget/Private/NanamiContactBridge.cpp)里连接双方的接口。

**源码依赖**　完整对练请直接使用发行包。源码仓库没有附带全部园丁数据、语音音效、镜头曲线等本机依赖。从公开仓库单独克隆无法复现完整场景、所有测试和最终包。发行构建使用 UE 5.8.4、Visual Studio C++ 工具链、Git LFS、Python、Node.js 和固定版本的 Puerts / QuickJS。仓库内的[环境记录](docs/environment.md)保留了早期配置。

在仓库根目录准备资源、插件和脚本。TypeScript 的编译入口产物是 `Content/JavaScript/PGR/main.js`。

```powershell
git lfs pull
python tools/install_puerts.py
npm.cmd ci
npm.cmd run build
& "$env:UE_ROOT\Engine\Build\BatchFiles\Build.bat" PGRCombatEditor Win64 Development "-Project=$PWD\PGRCombat.uproject" -WaitMutex
```

上面的 `UE_ROOT` 指向引擎安装根目录。补齐本地依赖后，使用 UAT BuildCookRun 构建 Win64 Development，Cook 标准和 Exb 两张地图，启用 Pak、IoStore、压缩与运行库。将产出的 Windows 目录交给[发行脚本](tools/package_win64.py)，脚本会核对必需文件、重压并逐项校验 Pak、附上启动脚本和许可说明，再校验解压结果。

```powershell
python tools/package_win64.py .\Stage\Windows tools/win64 .\Release --unrealpak "$env:UE_ROOT\Engine\Binaries\Win64\UnrealPak.exe"
```

[UE Automation 用例](Source/PGRCombat/Private/Tests)中，[战斗循环测试](Source/PGRCombat/Private/Tests/NanamiCycleTest.cpp)验证输入缓冲、收势重启与资源结算。[演出测试](Source/PGRCombat/Private/Tests/NanamiPresentationTest.cpp)通过跨帧命令检查实战受击、双必杀中断、镜头、HUD 恢复与音频混合。例如，在试玩目录运行以下命令可复测剑盾收势后的单次输入。

```powershell
.\Play-Routes.cmd "-ExecCmds=Automation RunTests PGR.Nanami.Cycle.SwordRecovery$" "-TestExit=Automation Test Queue Empty"
```

## 范围与限制

项目聚焦单角色、单机训练场。原作的战斗调度、材质、阴影、镜头、数值和部分粒子表现采用 UE 端适配，缺少依据的演出细节有保留或缺失。部分目录和组件仍使用历史命名，见 [#58](https://github.com/JiaT-T/PGR-Combat-UE5/issues/58)。本次验收使用本机自动输入和渲染采集，未覆盖其他电脑、实体触屏或长时间压力运行。

## 资源与用途

本项目由个人开发，用于非商业学习与技术交流，我负责 UE 端的战斗逻辑、资源适配、表现接入与测试。角色模型、动画、场景、特效、界面图集与音频等素材来自《战双帕弥什》，相关权利归库洛游戏及各自权利人所有。

Unreal Engine、Puerts、QuickJS 和 TypeScript 各自遵循上游许可。仓库没有声明统一的开源许可证，展示内容不授予原作资源的再分发或商用许可。
