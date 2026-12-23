# 七实·芒星之迹　双必杀实机演示

[返回首页](../../README.md) · [下载 Win64 试玩版](https://github.com/JiaT-T/PGR-Combat-UE5/releases/tag/nanami-playtest-20261222-2b520dba) · [看战斗实现](../combat-runtime.md)

两段都从同一套红蓝三消起手，区别在于黄球是长按还是点按。以下动图为 UE5 试玩包内的连续画面，原速、无声，含快速闪光。

## 天宇贯星击

**剑盾 · 焚烧**　长按黄球完成焚冲，分离回剑盾后按下必杀。留意园丁血条下方的状态图标，焚冲积累的易燃在必杀命中时转为焚烧。

<picture>
  <source media="(prefers-reduced-motion: reduce)" srcset="sword-ultimate.jpg">
  <img width="100%" src="sword-ultimate.webp" alt="剑盾必杀，七实展开武器，斩击后回到训练场，留下焚烧领域">
</picture>

[查看动图](sword-ultimate.webp) · [1920 × 1080 截图](sword-ultimate.jpg) · [焚烧计时](../../Source/PGRCombat/Private/Combat/NanamiStatus.cpp)

## 万兆碎星斩

**盾斧 · 雷**　点黄切斧，打完强化四连和坠星崩殛，再按下必杀。镜头随盾斧挥动，收招时切回跟随视角，玩家操作层和资源条重新出现。

<picture>
  <source media="(prefers-reduced-motion: reduce)" srcset="axe-ultimate.jpg">
  <img width="100%" src="axe-ultimate.webp" alt="盾斧必杀，七实挥斧横斩，闪光散去后恢复战斗 HUD">
</picture>

[查看动图](axe-ultimate.webp) · [1920 × 1080 截图](axe-ultimate.jpg) · [镜头曲线采样](../../Source/PGRCombat/Private/Camera/TrainingCamera.cpp)

---

两段必杀取自 `2b520dba` 的 Exb 训练场，使用 [StatusBurn 和 StatusThunder](../../Source/PGRCombat/Private/Tests/NanamiCycleTest.cpp) 自动输入，D3D12 离屏采集，固定 30 帧步长，关闭运动模糊。首页的[剑盾四连](sword.gif)取自 [GardenShow](../../Source/PGRCombat/Private/Tests/NanamiPresentationTest.cpp)，[盾斧砸地](axe.gif)取自雷路线。横幅沿用了较早训练版的剑盾必杀实机帧。
