# 鲸鱼娘动作素材

2026-10-28：使用完整原版，仅摸头反馈替换为用户指定的即梦点头视频。
`jimeng-pet-20261027/pet.webp` 保留 97 帧、4017 ms，播放一次后回到原版待机。
其余 44 项视觉资源未变；原摸头动画保留在 `ai-video/pet.webp`。
`cute-v2`、`repair-v1` 和此前重绘目录均为归档，不自动接入正式资源。

已按用户要求恢复统一画风重绘之前的素材：

- `ai-video/*.webp`：视频转换的连续动画，以及此前修正的探头和动作收尾。
- `../*.png`、`../stickers/*.png`：原角色图集、原表情。
- `side-step-final/dance.gif`、`hand-wave-final/dance.gif`：原版可选舞蹈，每条 12 帧、3 秒，默认 75% 播放速度。

实际资源入口是 插件目录下的 `desktoppet.qrc`，校验清单为 `video-active-manifest.json`。
`unified-style/`、`lively-style/` 为已停用的重绘试验归档，不再编入插件。
请勿运行它们的 `--install` 脚本覆盖当前恢复的映射。
说明见仓库根目录 `docs/desktop-pet-video-restored.md`；原署名与许可继续保留。

## 原版可选舞蹈（已恢复编入插件）

2026-09-11 使用内置 image_gen 工具，参考现有 `idle.png`、`celebrate.png` 的角色和画风生成。
角色原始署名 **ZipZipPipe**；参考图来自 `vlln/whale-girl`，版本及上游许可见 `../NOTICE.md`。
这里的新增图片是 AI 生成的同人衍生素材，并非上游原始动画，也不是 DeepSeek 官方素材。
上游 MIT 许可和角色署名随项目保留；不将新增生成图片标注为上游作者作品。

| 目录 | 动作 | 文件 |
| --- | --- | --- |
| `side-step-final/` | 左右踏步、交替抬脚、展开手臂 | `dance.gif`、`dance.apng`、`spritesheet.png`、`frames/frame_00.png`–`frame_11.png` |
| `hand-wave-final/` | 抬手摆裙、轻轻换步 | 同上 |

两组均为 320 × 320、12 个不同姿态、透明背景、4 fps、3 秒无限循环。
插件保持 75% 播放速度，约 4 秒一轮。它们是舒缓的逐帧循环，未进行歌曲 BPM 锁定。
桌宠设置中点击对应动作按钮即可选择、试玩和保存；“恢复轻轻摇摆”恢复默认效果。
GIF 已嵌入插件资源，运行时不依赖源码目录；PNG 与 APNG 可单独用于其他动画工具。

`*-source.png` 是生成工具输出的绿幕图集，不用于直接显示。
`PROMPTS.md` 保存实际生成及修正提示词。FFmpeg 仅负责拆帧、解码绿幕透明度、
统一缩放和脚底基线、生成共享调色板 GIF 与保留完整 alpha 的 APNG；动作本身由生成工具绘制。

重新导出（需要 FFmpeg、FFprobe、Windows PowerShell / System.Drawing）：

```powershell
./scripts/export_pet_dance.ps1 -Sheet plugins/desktop_pet/assets/generated/side-step-source.png -OutputDirectory build/dance-export/side-step
./scripts/export_pet_dance.ps1 -Sheet plugins/desktop_pet/assets/generated/hand-wave-source.png -OutputDirectory build/dance-export/hand-wave
```

输出目录须不存在。导出器会检查角色是否触碰分格边界，避免裁掉尾巴。
