# 接入七实经典 HUD、资源结算和训练 GM 面板

## 操作和范围

按 = 开关 GM；左 Alt 可临时点击 HUD。验证生命、80 SP 阈值、形态图标、红蓝库存和闪避环。长黄与盾斧分段结算需 -economy。旧公开工程没有经典 HUD 布局和动作资源，实机需本地整合资产。

## 本地依赖

使用 UE 5.8。非默认引擎路径可填写 PGR_UE_EDITOR；按项目已有方式配置 Puerts 和编译 TypeScript。未确认可公开分发的原作资源、二进制编译输出和录像不纳入公开分支。完整玩法按需在持有资源的本地整合工程中验收。

## 本次补入的资产

提交 7 个 Ability 配置与 1 个长黄 Montage。新版完整 HUD 蓝图引用原作 HUD 图标与动效纹理，故保留仓库中的兼容基线；经典闪避使用新增原作动作文件，未替换公开版 Montage 的依赖链。
- Content/Characters/Nanami/Startrail/Abilities/BasicAttack/nanami_pugong_01.uasset
- Content/Characters/Nanami/Startrail/Abilities/BasicAttack/nanami_pugong_02.uasset
- Content/Characters/Nanami/Startrail/Abilities/BasicAttack/nanami_pugong_03.uasset
- Content/Characters/Nanami/Startrail/Abilities/BasicAttack/nanami_pugong_61.uasset
- Content/Characters/Nanami/Startrail/Abilities/BasicAttack/nanami_pugong_62.uasset
- Content/Characters/Nanami/Startrail/Abilities/BasicAttack/nanami_pugong_63.uasset
- Content/Characters/Nanami/Startrail/Abilities/SignalOrb/nanami_fenchong_01.uasset
- Content/Characters/Nanami/Startrail/Animation/Montages/AM_EquippedYellowHold.uasset
