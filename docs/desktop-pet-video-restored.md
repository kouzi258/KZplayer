# 桌宠恢复原视频素材（2026-09-29）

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
