# 摸头反馈：即梦点头视频

2026-10-28，用户明确选用昨天生成的点头视频作为单击摸头反馈，其余动作保持完整原版。

- 原始文件名与 SHA-256：见 `import.json`；原 MP4 未修改。
- `pet.webp`：247×320、97 帧、4017 ms，保留源逐帧时间戳，不插帧、不重复帧充数。
- 对绿幕做透明化与去绿边处理，全片统一裁剪和缩放；保留原片的挥手、星星与点头。
- qrc 只替换 `anim/pet.webp`，原版 `ai-video/pet.webp` 保留。
- 动作为一次播放，Qt 等实际末帧完成后再回到原版待机；再次点击可重播。
- `video-active-manifest.json` 中只有摸头资源发生变化，并记录原素材哈希与来源。

生成来源：用户通过即梦生成的 AI 视频。角色原始署名 **ZipZipPipe**，许可与衍生素材说明见 `../../NOTICE.md`。

复现脚本：`tools/pet_asset_workflow/import_video.py`；本次参数 `--crop 320 60 960 715`。
本地抽帧与透明背景检查：`build/pet-touch-20261028/import/contact-sheet.jpg`。
