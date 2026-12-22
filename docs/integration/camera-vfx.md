# 整合七实镜头、双必杀清理和技能特效修正

## 操作和范围

本地整合工程用 -effects 查看剑盾二三段与短黄候选，用 -camera3 显式加载色表。双必杀中断后验证屏幕效果清理。不宣称逐招视觉等同原作，也不随仓库分发导出的镜头轨迹和特效素材。

## 训练场战斗辉光

训练场普通战斗的 sRGB 画面固定使用原包最高档辉光（`QualityType=5`、`BloomLevel=2`）。直接启动即可。两次四点采样都在半分辨率下保留独立权重，再提取亮部，依次模糊并合成 256、128、64、32 四级纹理。两次必杀从起手到收招均沿用训练场的基础色调映射和辉光。镜头轨道先于动作结束，独立的染色、描边、径向模糊和闪屏仍按技能时间轴生效。按动作开关基础后处理会让画面在收招时突然变暗。

盾斧重击的初闪两层和 Deep 地裂层各自用一份原包材质公式计算颜色和辉光权重。`A106_L53_Deep` 的原网格没有第二套 UV，Unity 实测粒子顶点输入的 `TEXCOORD1.xy` 与 `TEXCOORD0.xy` 相同。原包的扭曲层只写偏移量，因此未将它们计入辉光权重。

## 训练场色表预览

运行 `Play-PGR-Combat.cmd -camera3`，可在控制台用 `pgr.TrainingBattleLUT 0` 和 `pgr.TrainingBattleLUT 1` 关开色表。独立运行包用 `PGRCombat.exe -OvernightCamera3=encoded`。普通启动和非 sRGB 输出均跳过此色表预览。显式启用后，双必杀也保持相同的基础色表。Exb 入口使用训练相机标记启用专用的辉光与色表合成。

本机导入使用 `FightPostProcessSO00001Ebx` 引用的 `LUTAC_contrast2`，PathID 为 `8581894997227929628`。将环境变量 `PGR_CAMERA3_RGB` 指向该资源未翻转的 1024×32 RGB24 字节流。设置 `PGR_UE_EDITOR` 为 UE 5.8 的 `UnrealEditor-Cmd.exe` 路径后，从工程根目录运行 PowerShell 命令。

```powershell
& $env:PGR_UE_EDITOR "$PWD\PGRCombat.uproject" -unattended -nop4 -nullrhi -nosound -EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities -run=pythonscript "-script=$PWD\tools\import_training_camera_lut.py"
```

脚本验证 SHA-256 后生成或更新 `Content/LocalOnly/TrainingCamera3` 中的两个本地资产。该目录由 Git 忽略，存在时会随本机打包。未提供资源时保留原有预览材质查找路径，两处都缺失时记录警告并维持默认显示。

预览复现 Camera 3 的独立 `_LUT` 分支，在 UE 色调映射后解码 sRGB，按 32³ 原色表查色，在线性空间混合 0.5。原作的 `_BLOOM + _LUT` 还依赖场景 Alpha 权重、分级模糊和独立亮度曲线。当前预览会扩大盾斧落地的高亮区域，因此仅显式启用。

## 双必杀回归

在训练场运行 `PGR.Presentation.UltimatePost` 和 `PGR.Presentation.UltimateInterrupt`。检查剑盾和盾斧在起手、跟随镜头恢复、自然收招及中断前后的相机设置。Exb 另查游戏日志，进入测试后应持续使用 `EXB_PP view=1 combinedLut=1`，动作结束时不应再次切换。显式指定 `-PGRDisableTrainingBattlePost` 时应始终关闭。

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
