# 接入基础型园丁持械与行为树训练入口

## 操作和范围

本地放齐 Plugins/PGRGardener/Resources、Content/Enemies/Gardener、Content/GardenerEvidence 后用 Play-PGR-Gardener.cmd，可指定 basic 或 waves。普通训练默认不刷敌人。持械、验收分支和两波预览，不是自主战斗闭环。

## 本地依赖

使用 UE 5.8。非默认引擎路径可填写 PGR_UE_EDITOR；按项目已有方式配置 Puerts 和编译 TypeScript。未确认可公开分发的原作资源、二进制编译输出和录像不纳入公开分支。完整玩法按需在持有资源的本地整合工程中验收。

## 本次补入的资产

提交 UE 重建的 4 棵行为树和 1 份黑板、运行配置与自制材质。原作模型、贴图、动作、原始节点数据与命中特效文件不随仓库分发；只克隆公开仓库不能完成园丁全流程。
- Content/AI/Gardener/BB_GardenerObserved.uasset
- Content/AI/Gardener/BT_Gardener_730008.uasset
- Content/AI/Gardener/BT_Gardener_730009.uasset
- Content/AI/Gardener/BT_Gardener_730010.uasset
- Content/AI/Gardener/BT_Gardener_730011.uasset
- Content/Evidence/GardenerAfterDamage.json
- Content/GardenerEvidence/SourceHitFx/M_HitFx_Background.uasset
- Content/GardenerEvidence/SourceRenderer/M_GardenerSourceOutline.uasset
- Content/GardenerEvidence/SourceWarning/M_Warning_02.uasset
- Content/GardenerEvidence/SourceWarning/M_Warning_Background.uasset
- Plugins/PGRGardener/Resources/GardenerEncounter.json
