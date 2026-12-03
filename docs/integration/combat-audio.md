# 接入七实双必杀语音的可选播放路由

## 操作和范围

单机入口加 -audio 或用 Play-PGR-Combat-Audio.cmd。剑盾 Attack51 Cue 254071/Wave 70，盾斧 Attack52 Cue 254072/Wave 71。请在本地 Audio/Voice/ZH 放好 SW_v_QiShiMX_053_01 / 02，两条引擎对象的完整路径见 NanamiActionAudio.cpp。不随公开 PR 分发原声；无素材保持静音，无占位音效。

## 本地依赖

使用 UE 5.8。非默认引擎路径可填写 PGR_UE_EDITOR；按项目已有方式配置 Puerts 和编译 TypeScript。未确认可公开分发的原作资源、二进制编译输出和录像不纳入公开分支。完整玩法按需在持有资源的本地整合工程中验收。

## 本次补入的资产

增加本地语音资源清单，包含两个实际接入的动作、Cue 和 UE 目标路径。未证实可公开分发的原声 SoundWave 不上传，也不放入占位波形。
