# 整合七实镜头、双必杀清理和技能特效修正

## 操作和范围

本地整合工程用 -effects 查看剑盾二三段与短黄候选，用 -camera3 显式加载色表。双必杀中断后验证屏幕效果清理。不宣称逐招视觉等同原作，也不随仓库分发导出的镜头轨迹和特效素材。

## 本地依赖

使用 UE 5.8。非默认引擎路径可填写 PGR_UE_EDITOR；按项目已有方式配置 Puerts 和编译 TypeScript。未确认可公开分发的原作资源、二进制编译输出和录像不纳入公开分支。完整玩法按需在持有资源的本地整合工程中验收。

## 本次补入的资产

提交自制 UE 材质、材质实例和已跟踪眼/脸材质的 MorphTargets 标志修正。只纳入在这一叠提交中有实际依赖的资产。原作新增纹理、LUT、镜头采样和特效快照仍留本地。
- Content/Characters/Nanami/Startrail/Materials/R5YongyechaoMd010011Eye.uasset
- Content/Characters/Nanami/Startrail/Materials/R5YongyechaoMd010011Face.uasset
- Content/LocalOnly/NanamiFace/MI_NanamiEyeFringeReceiver.uasset
- Content/LocalOnly/NanamiFace/M_NanamiEyeFringeReceiver.uasset
- Content/LocalOnly/NanamiVfx/Attack03_SourceHeld/Native/MI_E3BladeMd010011L.uasset
- Content/LocalOnly/NanamiVfx/Attack03_SourceHeld/Native/MI_Plane002.uasset
- Content/LocalOnly/NanamiVfx/Attack03_SourceHeld/Native/M_Src_E3BladeMd010011L.uasset
- Content/LocalOnly/NanamiVfx/Attack03_SourceHeld/Native/M_Src_Plane002.uasset
- Content/LocalOnly/NanamiVfx/Attack12_Impact/Native/MI_L05_Dilibian.uasset
- Content/LocalOnly/NanamiVfx/Attack12_Impact/Native/MI_L07_Dilie01.uasset
- Content/LocalOnly/NanamiVfx/Attack12_Impact/Native/MI_L08_Dilie02.uasset
- Content/LocalOnly/NanamiVfx/Attack12_Impact/Native/MI_L17_Star.uasset
- Content/LocalOnly/NanamiVfx/Attack12_Impact/Native/M_Overnight_Dissolve_L07_Dilie01_threshold.uasset
- Content/LocalOnly/NanamiVfx/Attack22_Weapon/Native/MI_L01_DGLuan.uasset
- Content/LocalOnly/NanamiVfx/Attack22_Weapon/Native/MI_L02_DGAnse.uasset
- Content/LocalOnly/NanamiVfx/Attack22_Weapon/Native/MI_L03_DGGalaxy.uasset
- Content/LocalOnly/NanamiVfx/Attack22_Weapon/Native/MI_L08_SawB.uasset
- Content/LocalOnly/NanamiVfx/Attack51_Remaining/Native/MI_A116_L30_Stone.uasset
- Content/LocalOnly/NanamiVfx/Attack51_Remaining/Native/MI_A116_L33_Lizi.uasset
- Content/LocalOnly/NanamiVfx/Attack51_Remaining/Native/M_Attack01_Master.uasset
- Content/LocalOnly/NanamiVfx/Attack52_Remaining/Native/MI_A117_L46_Stone.uasset
- Content/LocalOnly/NanamiVfx/Attack52_Remaining/Native/MI_A117_L49_Lizi.uasset
- Content/LocalOnly/NanamiVfx/Attack52_Remaining/Native/M_Attack01_Master.uasset
- Content/LocalOnly/NanamiVfx/UltimateScreen/M_AxeSpeedBackground.uasset
- Content/LocalOnly/NanamiVfx/UltimateScreen/M_OriginalUltimateColor.uasset
- Content/LocalOnly/NanamiVfx/UltimateScreen/M_OriginalUltimateRadial.uasset
- Content/OvernightPicture/Attack02Linear/M_FromOriginal_glow.uasset
- Content/OvernightPicture/Attack02Linear/M_FromOriginal_rim.uasset
- Content/OvernightPicture/Attack02Linear/M_FromOriginal_under.uasset
- Content/OvernightPicture/Attack02Linear/M_FromOriginal_wide.uasset
- Content/OvernightPicture/Yellow/M_ResolvedSlab.uasset
