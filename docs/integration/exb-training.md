# 七实 Exb 训练场

构建 UE 5.8 Editor 后，设置 `UE_ROOT` 或 `PGR_UE_EDITOR`，运行 `Play-ExbTraining-Local.cmd`。常规构建同时编译 ExbTraining 插件；后处理只由新图入口激活，不改默认地图。该入口启用场景自己的 SDR 后处理，不要同时加普通训练场的 `-TrainingBloom` 参数。

关卡包含 UE 导入的材质、烘焙光照、传送门和空气墙画面。空气墙的原作显隐和玩法触发未接入；插件不作为默认打包入口。本仓库不包含原始客户端包、截图或导出中间件。
