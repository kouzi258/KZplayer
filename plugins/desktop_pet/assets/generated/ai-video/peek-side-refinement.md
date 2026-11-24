# 侧探头眼距修正（2026-09-23）

使用 OpenAI 原生 `image_gen.imagegen`，参考原 `peek-side-left.webp` 的最后一帧，
重新绘制睁眼、半闭眼、闭眼三格透明图集 `peek-side-refined-sheet.png`。
收拢眼距、统一倾斜眼线与视线；保留蓝发、鲸尾、女仆服和从左边缘探出的构图。
原始视频仍在 `build/pet-video/batch6/webp/act-19-peek-side.webp`。

运行 `scripts/prepare_pet_side_peek.ps1`，由 ffmpeg 分格、原比例缩放及编码。
每格 512×1024 缩为 160×320；没有挤压五官。右侧从相同帧序列水平镜像。
帧时长为 3400/80/120/80/3520 ms，首尾为同一睁眼帧，循环不会突然换姿势。
RGB 在完全透明区域可能有颜色，实际显示使用原生 alpha，不做颜色抠图。

最终修正提示词（上一轮输入为按原侧探头生成的三格图集）：

> Refine this EXACT three-cell sprite sheet. Critical fixes only: (1) the eyes are still spaced too widely: in every cell bring both eyes 15% closer toward the nose, following the tilted facial eye-line; keep the eye shape and size the same, and pupils aligned to the same gaze. A cute balanced anime face, not walleyed. (2) remove ALL smoky / gray / navy backdrop, leave a genuinely completely transparent empty background with alpha zero outside character. Opaque character with clean antialiased edges. Maintain the full original 1536x1024 three-column layout at x=0,512,1024, all three poses perfectly registered, first eyes open / second half blink / third eyes closed, no text. Keep the maid outfit, hair, pose and scale unchanged. Leave at least 10 pixels fully transparent right-edge padding in each 512-pixel cell. Each pose remains clipped at its left cell edge. No white fringe, no checkerboard, no shadows, no gradients, no gray smoke.
