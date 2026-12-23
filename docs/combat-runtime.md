# 七实的战斗实现笔记

[返回项目首页](../README.md) · [试玩版本](https://github.com/JiaT-T/PGR-Combat-UE5/releases/tag/nanami-playtest-20261222-2b520dba) · [自动化用例](../Source/PGRCombat/Private/Tests)

长按黄球时，七实把剑盾拼成盾斧。松手分离后，她又回到剑盾。如果玩家提前按下必杀，应该放哪一招？

先看[必杀输入窗口](../Source/PGRCombat/Private/Combat/CombatComponent.cpp#L533-L556)。焚冲过程中按得太早，输入会被拒绝。只有进入缓冲窗口的按键才可能留到分离后，到时会根据剑盾形态重新选招。

下面以 `2b520dba` 的单机训练场为例，沿着一次输入追到命中结算。

## 按下和起播之间

```mermaid
flowchart TD
    I["Enhanced Input"] --> C["CombatComponent"]
    C -->|"请求选招"| R["TypeScript 角色规则"]
    R -->|"返回 ActionId"| C
    C -->|"检查动作窗口"| M["Motion · 播放 Montage"]
    D["ActionSet 与 Ability"] --> M
    M -->|"起播成功"| A["确认动作实例"]
    A --> F["形态、消球与能量"]
    A --> P["镜头、特效与音频"]
    F --> H["HUD"]
```

1. [角色输入](../Source/PGRCombat/Private/Character/PGRCombatCharacter.cpp)把按键映射为指令和按键阶段。[C++ 脚本宿主](../Source/PGRCombat/Private/Scripting/CombatScriptSubsystem.cpp)启动 QuickJS，执行 [PGR/main.ts](../TypeScript/PGR/main.ts)，按 `RuleSetId` 找到[七实的选招规则](../TypeScript/Combat/Characters/Nanami/Startrail/NanamiRules.ts)。
2. [消费缓冲时](../Source/PGRCombat/Private/Combat/CombatComponent.cpp#L715-L738)，C++ 按最新状态再选一次。普通指令前后选出的动作不同，旧输入作废。必杀允许重新选择形态分支，还会复查 SP。这样，分离后才生效的 `R` 可以正确选中剑盾必杀。
3. [启动动作时](../Source/PGRCombat/Private/Combat/CombatComponent.cpp#L619-L681)，先尝试播放，再提交新实例。旧动作的结束回调有机会打断新动作，因此广播前还要检查实例是否仍然有效。确认起播才会扣能量。
4. [信号球规则](../TypeScript/Combat/Characters/Nanami/Startrail/SignalOrb.ts)在 `onActionStarted` 提交实扣球数、有效消球数和晶体消耗。[库存组件](../Source/PGRCombat/Private/Combat/NanamiOrbComponent.cpp)复核实例、动作和库存，拒绝重复结算。超算后的一次三消可以实扣 1 球、按 3 球计算。

### 角色与动作配置

[角色注册表](../TypeScript/Combat/CharacterRoster.ts)目前只有 `nanami.startrail`。[ActionSet](../Source/PGRCombat/Private/Motion/CombatActionSet.cpp) 先查当前形态的覆盖项，再查共用动作。[Ability](../Source/PGRCombat/Public/Combat/CombatMontageAbility.h) 是项目自定义的 `UObject`，用 Task 配置 Montage、输入缓冲、连段和取消窗口。[动作组件](../Source/PGRCombat/Private/Motion/CombatMotionComponent.cpp)负责解析配置和播放。

接入新角色可以沿用输入指令、[规则接口](../TypeScript/Combat/CharacterRules.ts)和动作配置。星芒、焚冲、受击保护及 HUD 仍有七实专属实现，尚未用第二名角色验证复用范围。

## 动作时间与世界时间

### 同一次砸地有几个时点

盾斧长按普攻对应 `Attack42`。以下帧号按技能数据的 **20 Hz** 计算，与显示器刷新率无关。

| 动作进度 | 处理 |
| --- | --- |
| 起播 | [形态组件](../Source/PGRCombat/Private/Combat/NanamiFormComponent.cpp)合并星芒与超量，按上限截断。 |
| 第 2 帧 | [第一段牵引](../Source/PGRCombat/Private/Training/NanamiGather.h)把目标拉向前方固定点。牵引本身不产生伤害。 |
| 第 15 帧 | 消耗超量，记录本次重击加成。SSS 下每 75 点超量给下一次盾斧必杀提供一层加成。 |
| 第 26 帧 | [地裂音效](../Source/PGRCombat/Private/Combat/NanamiActionAudio.cpp)跟随地裂生成事件，挥空也能听见。命中音由[接触反馈](../Source/PGRCombat/Private/Training/NanamiImpactFeedback.cpp)单独触发。 |
| 第 27 帧 | 第二段牵引改为跟随角色。 |

[命中检测](../Source/PGRCombat/Private/Combat/NanamiStrike.cpp)读取[判定窗口](../Source/PGRCombat/Private/Combat/NanamiStrikeWindows.inl)。一次更新跨过多个逻辑帧时，在前后姿态之间插值，依次补查经过的帧。命中顿帧只调整对应 Montage 实例的播放速率，恢复时核对实例，避免影响已经接上的下一招。

### 焚烧和领域在同一帧触发

必杀时滞会放慢受击方的状态计时，领域仍按世界时间推进。如果先处理整帧领域伤害，再统一计算焚烧，晚到的领域就可能让更早的一跳焚烧吃到新刷新的减益。

[训练目标](../Source/PGRCombat/Private/Training/NanamiTrainingTarget.cpp)按领域触发的时刻拆开这一帧，先把受击方状态推进到该时刻，再结算领域，最后处理剩余时间。[状态组件](../Source/PGRCombat/Private/Combat/NanamiStatus.cpp)在每一跳焚烧的时间点检查减抗是否仍有效。超算与时滞重叠时取更慢的速率。

### 演出与首放加载

[镜头](../Source/PGRCombat/Private/Camera/TrainingCamera.cpp)按动作和 Montage 位置采样曲线。[必杀特效预取](../Source/PGRCombat/Private/Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.cpp#L549-L591)把文件读取和帧索引解析放到线程池，回到主线程后检查组件和加载代次，再请求异步加载材质。若玩家先行出招，允许同步读取，预取回调会保留已经在播放的缓存。这里仍有首放同步开销的可能。

[必杀界面测试](../Source/PGRCombat/Private/Tests/NanamiPresentationTest.cpp)分别走完整演出和主动中断，检查敌方顶栏保留、玩家操作层隐藏及恢复。对应的资源和状态由 [HUD 组件](../Source/PGRCombat/Private/UI/NanamiAbilityWidget.cpp)绑定。

## 如何复核

### 试玩包

从 [Win64 Release](https://github.com/JiaT-T/PGR-Combat-UE5/releases/tag/nanami-playtest-20261222-2b520dba) 下载 `PGRCombat-Nanami-Win64-Full.zip`。下表记录本机同版 Win64 Development、D3D12 离屏自动输入的结果。使用 `Play-Routes.cmd` 对应的固定训练参数，SSS、5 红 3 蓝、星芒和 SP 从零开始，园丁 100 万生命。两条路线分别重新开局，无等级与专武预览。

| [用例](../Source/PGRCombat/Private/Tests/NanamiCycleTest.cpp) | 领域 | 焚烧 | 全程总伤害 |
| --- | ---: | ---: | ---: |
| `StatusBurn` | 12 次 | 10 次 | 417,789 |
| `StatusThunder` | 12 次 | 0 次 | 600,310 |

以上数字用于发现同一套输入的结算变化，只适用于这里的训练参数。固定步长 30、60 帧和实时步长下，两条路线各自的总伤害一致。这项检查不衡量渲染帧率、音画同步或操作手感。

<details>
<summary>在解压目录用 PowerShell 复跑两条路线</summary>

每条命令单独启动一次，等待上一条结束。以下命令使用包内的自动化测试和固定步长。把 `-fps=60` 改为 `-fps=30` 可对照另一种步长。

```powershell
.\Play-Routes.cmd -UseFixedTimeStep -fps=60 "-ExecCmds=Automation RunTests PGR.Nanami.Cycle.StatusBurn$" "-TestExit=Automation Test Queue Empty" -FORCELOGFLUSH "-AbsLog=$PWD\StatusBurn.log"
.\Play-Routes.cmd -UseFixedTimeStep -fps=60 "-ExecCmds=Automation RunTests PGR.Nanami.Cycle.StatusThunder$" "-TestExit=Automation Test Queue Empty" -FORCELOGFLUSH "-AbsLog=$PWD\StatusThunder.log"
```

在解压目录的 `StatusBurn.log` 和 `StatusThunder.log` 中检查对应测试的 `Result={Success}` 和 `Automation Test Queue Empty 1 tests performed`。用例检查动作、资源和状态次数。表中的伤害来自同一轮日志，查看最后一条 `STATUS tick` 的剩余生命，用初始生命减去它即可复核。

</details>

### 阅读源码与构建脚本

[环境记录](environment.md)包含 UE 5.8、Visual Studio、Windows SDK、Git LFS、Python 和 Node.js 的配置。只核对 TypeScript 时，在仓库根目录执行以下命令。

```powershell
npm.cmd ci
npm.cmd run build
```

入口生成在 `Content/JavaScript/PGR/main.js`。开发 UE 工程还需 `git lfs pull`、[安装 Puerts](../tools/install_puerts.py) 和编译 `PGRCombatEditor`。公开检出缺少部分园丁数据、音频、必杀镜头曲线等本机依赖。源码构建和试玩包的内容有差异。

## 项目资料

以下材料保留了各阶段的设计与验证过程。早期文档中的按键、资源条件和启动参数只对应当时版本。

- **设计与验证**　[架构草案](architecture.md) · [实现路线](combat-implementation-roadmap.md) · [验证记录](validation.md) · [测量方法](research/measurement.md)
- **角色研究**　[七实技能](research/nanami-startrail.md) · [动作对照](research/nanami-motion-assets.md) · [机制证据](research/mechanics.md) · [训练样本一](research/training-capture-01.md) · [训练样本二](research/training-capture-02.md)
- **表现接入**　[镜头与特效](integration/camera-vfx.md) · [声音](integration/combat-audio.md) · [HUD 与 GM](integration/hud-gm.md) · [受击与移动](integration/motion-reactions.md)
- **场景与对手**　[Exb 训练场](integration/exb-training.md) · [园丁](integration/gardener.md)
- **资料索引**　[客户端目录](research/client-layout.md) · [对象与类型](research/unity-types.md) · [资源索引](research/public-index.md) · [原生逻辑研究](research/native-combat-analysis.md)
