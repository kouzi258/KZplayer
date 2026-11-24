# 桌宠恢复原视频素材（2026-09-29）

## 2026-10-28 更新

用户重新确认使用完整原版，仅把摸头反馈换成 2026-10-27 的即梦点头视频。
正式包原本就没有接入昨天的重绘候选；核对后 45 项资源全部符合原版清单。
本次只覆盖 `anim/pet.webp`，其余 44 项资源保持原哈希。新摸头动画为 97 帧、4017 ms、
247×320 透明 WebP，保留源时间戳；动作播放一次，并等待实际末帧后再回到待机。
原摸头文件以及全部重绘候选保留归档。来源与复现参数见
`plugins/desktop_pet/assets/generated/jimeng-pet-20261027/README.md`。

同时修正 QMovie 启动前预读首帧导致直接从第 2 帧开始的问题。摸头专项回归确认
依次呈现第 0–96 帧、等待末帧、返回待机及再次点击重播。该机无窗口测试到末帧约
4538 ms；4017 ms 是文件时长，不等同于 Qt 实际呈现耗时。

主程序与桌宠插件重新构建成功；完整 `QtMusicDesktopPetTest` 经 CTest 最终复验通过。
记录：`build/pet-touch-20261028/desktop-pet-final-ctest.log`、`verification.json`。

## 2026-09-29 恢复记录

用户认为重绘逐帧动画不自然，要求恢复原来由视频转换的动画。本次恢复到统一画风试验之前的素材组合。

- 原角色 PNG 图集、六种原表情恢复使用。
- 动作 WebP 映射回 `plugins/desktop_pet/assets/generated/ai-video/`，主体保留原视频的连续帧和时长。
- 保留此前修正眼距的左右探头、下边缘探头，以及进食、坐下和摔倒的原收尾版本。
- 原版两套可选舞蹈 GIF 恢复为 `side-step-final` 和 `hand-wave-final`，每条 12 帧、3000 ms。
- 待机、玩球、欢迎、唤醒恢复原图集路径，不再使用本轮新增的四条重绘 WebP；摸头恢复原片的循环方式。

没有回退聊天、模型指令、随机待机、睡眠/心跳、音乐反馈和贴边交互功能。
两套重绘素材 `unified-style` / `lively-style` 保留作归档，不再由 qrc 编入插件。
其构建脚本的 `--install` 会切换到试验版本，当前正常客户端构建无需运行这些脚本。

`plugins/desktop_pet/desktoppet.qrc` 是当前映射；
`assets/generated/video-active-manifest.json` 记录全部 45 个视觉资源的来源、帧数、时长和 SHA-256。
视频的原始生成与剪辑说明仍在 `ai-video/manifest.json`，署名和许可见 `assets/NOTICE.md`。

测试继续覆盖透明度、镜像、解码、完整收尾和交互打断；帧密度检查改为守住原视频的连续帧，
资源哈希检查用于防止后续构建误带入停用的重绘图集。
构建与测试日志放在 `build/pet-video-restore-20260929/`。

Release 客户端与插件已重新构建，桌宠回归 58 项通过、0 失败，2 项可选截图导出跳过。
