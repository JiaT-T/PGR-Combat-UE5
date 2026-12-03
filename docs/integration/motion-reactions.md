# 加入七实双形态受击、倒地起身与停步验收

## 操作和范围

本地整合工程用 -reactions，GM 可选盾斧 Hit3/4；控制台 pgr.ResolvedDownPreview 29、pgr.ResolvedRisePreview 30（off 收回）。停步对照用 -PGRStopSideMode=38。不自动猜测受击类型，不加入进出场。

## 本地依赖

使用 UE 5.8。非默认引擎路径可填写 PGR_UE_EDITOR；按项目已有方式配置 Puerts 和编译 TypeScript。未确认可公开分发的原作资源、二进制编译输出和录像不纳入公开分支。完整玩法按需在持有资源的本地整合工程中验收。

## 本次补入的资产

提交仓库已跟踪 Stand2 的左脚趾修正版。新增导入的受击、倒地和起身动画不随公开 PR 分发；原作动作及武器轨道在本地整合工程验证。
- Content/Characters/Nanami/Startrail/Animation/Sequences/Equipped/Stand2.uasset
