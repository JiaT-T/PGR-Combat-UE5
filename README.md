<h1 align="center">
  <img src="docs/showcase/nanami.jpg" width="100%" alt="PGR Combat UE5 · 七实·芒星之迹">
</h1>

<p align="center">
  <strong>《战双帕弥什》战斗研究</strong> · UE5 个人项目<br>
  <code>C++</code> <code>TypeScript</code> <code>Puerts</code> <code>QuickJS</code>
</p>

<p align="center">
  <a href="https://github.com/JiaT-T/PGR-Combat-UE5/releases/tag/nanami-playtest-20261222-2b520dba"><strong>Win64 试玩</strong></a> ·
  <a href="docs/showcase/README.md"><strong>必杀演示</strong></a> ·
  <a href="#上手对练">按键</a> ·
  <a href="docs/combat-runtime.md">技术架构</a>
</p>

<p align="center">
  <picture><source media="(prefers-reduced-motion: reduce)" srcset="docs/showcase/sword.jpg"><img width="49%" src="docs/showcase/sword.gif" alt="剑盾四段普攻，抛盾挑空后跃起下劈"></picture>
  <picture><source media="(prefers-reduced-motion: reduce)" srcset="docs/showcase/axe.jpg"><img width="49%" src="docs/showcase/axe.gif" alt="盾斧长按普攻，跃起聚敌后砸地"></picture>
  <br>
  <sub>剑盾四连　 / 　盾斧重击　 · 　Exb 实机</sub>
</p>

我在 **Unreal Engine 5.8** 里做了一套可玩的单机战斗系统。操控**七实·芒星之迹**与园丁对练时，攒够 50 星芒，试试同一颗黄球的两种用法。轻点切到盾斧，长按发动焚冲，松手分离回剑盾。

## 上手对练

在 **Windows x64 / DirectX 12** 环境下，完整解压[试玩包](https://github.com/JiaT-T/PGR-Combat-UE5/releases/download/nanami-playtest-20261222-2b520dba/PGRCombat-Nanami-Win64-Full.zip)，双击 **`Play-PGR.cmd`**。默认进入 Exb 训练场，园丁会追击、选招和冲锋。

| 按键 | 操作 |
| --- | --- |
| `WASD` | 移动角色。鼠标转动视角，滚轮缩放。 |
| `J` | 点按衔接普攻，盾斧下长按重击。鼠标左键同效。 |
| `1` `2` `3` | 依次对应红球、蓝球和黄球。 |
| `Shift` | 单按左 Shift 后闪，配合 `WASD` 定向闪避。 |
| `R` | 消耗 80 点必杀能量（SP），按当前形态出招。 |
| `U` | 暂停或恢复园丁自主进攻。 |

<details>
<summary>更多操作、启动方式与运行库</summary>

- 按住左 Alt 可以点击 HUD，按 `Y` 把园丁重新放到角色面前。
- `Play-Routes.cmd`　园丁有 100 万生命，默认不主动出招，适合练完整连段。
- `Play-PGR-Full.cmd`　满星芒起手，可直接切盾斧试重击。必杀仍需积攒 SP。
- `Play-Stats.cmd`　预览 80 级属性及专武被动。
- `Play-Nanami.cmd`　切到标准训练场。此图可按 `=` 打开训练面板。

缺少 VC++ 运行库时，可运行包内的 `Engine/Extras/Redist/en-us/vc_redist.x64.exe`。下载页提供 ZIP 的 SHA-256。

</details>

## 一套起手，两条路线

用 `Play-Routes.cmd` 新开一局。默认 SSS，5 红 3 蓝，星芒和 SP 都为零。靠近园丁，跟着动作依次按 **`1 → 1 → 2`**。红球起手不扣球，接着红三消、蓝三消，攒到 **100 星芒、24 SP**。

<p align="center">
  <a href="docs/showcase/README.md#天宇贯星击"><img width="49%" src="docs/showcase/sword-ultimate.jpg" alt="剑盾必杀天宇贯星击，点击查看实机演示"></a>
  <a href="docs/showcase/README.md#万兆碎星斩"><img width="49%" src="docs/showcase/axe-ultimate.jpg" alt="盾斧必杀万兆碎星斩，点击查看实机演示"></a>
</p>

- **[焚烧 · 天宇贯星击](docs/showcase/README.md#天宇贯星击)**　长按 `3` 使出烈轮焚冲，持续消耗星芒、牵引目标并积累易燃。等星芒耗尽、武器分离回剑盾，趁炽焰徽记还在按 `R`，点燃易燃层数。
- **[雷 · 万兆碎星斩](docs/showcase/README.md#万兆碎星斩)**　点按 `3` 切盾斧，获得护盾。点按 `J` 打完四段强化普攻，把星芒转成超量。长按 `J` 砸地，再按 `R`，让这次消耗强化盾斧必杀。

必杀由起播时的形态决定。剑盾没有炽焰徽记时也能开大，走雷伤分支。两种必杀收招后都回到剑盾，留下持续 12 秒的领域。

<details>
<summary>核心被动、格挡与超算</summary>

- 切斧时获得相当于最大生命 30% 的护盾，切回剑盾时移除。SSS 首次释放必杀会补满星芒，可以直接开始下一轮。
- 盾斧下星芒或超量任一达到 100，就能长按普攻。两种形态都有四段普攻，错过衔接窗口后可从第一段重新起手。
- 红蓝球起手能格挡来袭，成功时获得磐晶力场。二段通常消耗同色库存中的 1 至 3 颗球。超算就绪时，极限闪避会放慢园丁，下一次有效消球可用 1 球打出三消。
- 技能的减伤、霸体和无敌按动作分段生效。霸体期间仍可能破盾。受击反馈包括顿帧、镜头震动、击飞、倒地和起身。

</details>

## 战斗实现

**提前按下必杀，换形后该出哪一招？** 在允许缓冲的时间内，我先记下玩家按了 `R`。到衔接点再按当前形态选招，等 Montage 成功起播才扣除 SP。这样，同一次输入就能跨越换形，也不会因为动作被拒绝而白扣能量。

| 模块 | 实现与源码 |
| --- | --- |
| 输入 | [TypeScript 角色规则](TypeScript/Combat/Characters/Nanami/Startrail)选择动作，[C++ 战斗组件](Source/PGRCombat/Private/Combat/CombatComponent.cpp)处理缓冲、打断和实例切换。 |
| 判定 | [ActionSet](Source/PGRCombat/Public/Motion/CombatActionSet.h) 按形态覆盖动作。按 Montage 进度推进[命中窗口](Source/PGRCombat/Private/Combat/NanamiStrike.cpp)，跨过多个逻辑帧时逐帧补查。 |
| 表现 | 镜头跟随动作曲线，地裂音与命中音分别触发。必杀[特效片段](Source/PGRCombat/Private/Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.cpp)在线程池预读，材质异步加载。 |
| 测试 | [UE Automation](Source/PGRCombat/Private/Tests) 模拟输入，检查资源、受击保护、牵引、双路线结算及必杀中断后的 HUD 恢复。 |

[战斗实现笔记与架构图](docs/combat-runtime.md) · [复跑两条路线](docs/combat-runtime.md#如何复核) · [构建环境](docs/environment.md) · [文档索引](docs/combat-runtime.md#项目资料)

## 当前边界

试玩版 [`2b520dba`](https://github.com/JiaT-T/PGR-Combat-UE5/commit/2b520dba061cd61c1d6c60310bad44c0478952dd) 只验证了七实与单个园丁。角色规则有独立入口，尚未用第二名角色验证。等级、专武和牵引按训练场条件模拟。后续需要校准多目标牵引和受击时序，锁敌暂缓。

公开源码缺少部分园丁数据、音频和必杀镜头曲线。体验完整对练请使用 **Release**，仅克隆仓库无法复现同一套内容。

## 资源与用途

本项目由个人开发，用于非商业学习与技术交流，与库洛游戏无官方关联。我负责 UE 端的战斗逻辑、资源适配、表现接入与测试。角色模型、动画、场景、特效、界面图集与音频等素材来自《战双帕弥什》，相关权利归库洛游戏及各自权利人所有。

Unreal Engine、Puerts、QuickJS 和 TypeScript 各自遵循上游许可。仓库没有声明统一的开源许可证，展示内容不授予原作资源的再分发或商用许可。
