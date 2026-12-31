# 鲸鱼娘 · 桌宠动画

当前版本为 `grounded-idle-v6`。35 段播放素材共 2,184 帧。新增松手叉腰，更新待机、跺脚、左右行走、左右贴边探头和六种表情贴纸。角色署名、原始来源和许可证见 `plugins/desktop_pet/assets/NOTICE.md` 与同目录下的 `LICENSE-WHALE-GIRL`。

## 原片与播放

Qt 读取 `plugins/desktop_pet/assets/tide/` 下的透明 WebP、备用姿势和表情。播放器运行时无需 Node.js、FFmpeg 或视频原片。

- `timeline.mjs` 的 `roll` 保留镜头号和帧号。重剪动作的帧键等于镜头号乘以 1000 再加从 0 开始的帧号。闭区间的两个端点都参与播放。走路和进食等镜头沿用直接帧号。
- 待机以第 6 条镜头的第 32 帧为基准，与松手末帧、入睡起帧、醒来末帧、欢迎首尾、收舞末帧、坐下起帧以及两段起身的末帧共用同一张画。前 8,200 毫秒用 195 帧表现轻微摆动，再用 7 帧、251 毫秒完成一次眨眼。Qt 端的 `petanimation.cpp` 负责五秒一次的轻微呼吸，累计有效待机 70–110 秒后才调度一次自主动作。欢呼保留手动入口。
- `idle-rig.mjs` 在原画分辨率下分别控制头部、耳鳍、双手、袖口和尾巴的转动，错开起伏时间。待机时鞋底固定，Qt 窗口按画布高度的 308/320 放置接触阴影。左右探头从待机原画和眨眼帧裁出，走路保留原片的步态。
- 松手反应 `protest` 从第 17 条镜头剪出，共 47 帧。拖拽结束时直接衔接叉腰，动作结束后恢复待机或跟随音乐。拖到边缘时优先收起。表情贴纸原图与生成提示词见 [art/](art/README.md)。
- `prepare.mjs` 从第二、第三批绿幕原片和第六批透明序列读取画面，缓存至 `build/legacy-cut/plates`。备选镜头 21 来自第六批第一次欢呼，23 来自侧探头露出整身的前段，24 是第二批的另一条侧身步态。
- `film.mjs` 固定镜头内的脚底基准，保留重心起伏。第 6 条镜头中的待机、欢迎和舞蹈过渡共用眼部定位及微笑。第 18 条镜头在揉头后接入第 10 条镜头的收腿和起身段，避免从坐姿直接切回站姿。第 21 条镜头跳过起跳和落地时模糊的原片画面，保留蹲跳、双腿收起、头发散开和落地回弹的原动作，同时补齐触及画面上沿的发梢。
- `expressions.mjs` 按镜头和原片帧号定位眼睑、瞳孔和嘴线。修改眨眼开合度时同步检查 `eyelids`、`delay` 与 `audit.mjs`，避免闭眼中途反向或移动眼区外的像素。
- `build.mjs` 按时间线生成独立透明帧，先输出无损视频，回读确认像素一致后再编码 WebP 和 GIF。视频时间戳与 WebP 共用 `delay`，包括长时间停顿。待机和共享的静止画面用无损 WebP，防止眨眼时其他区域发生压缩噪点变化。GIF 的 10 毫秒时间单位按累计时长换算。
- `build.mjs` 同时把待机各帧时长写到 `manifest.json` 的 `frameDelaysMs`。Qt 的 `useIdleClock()` 以循环起点为基准，用精确定时器逐帧推进 `QMovie`。时间表缺失或帧数不匹配时沿用 `QMovie` 默认播放。系统唤醒或长时间卡顿后，从当前画面重新计时，避免快速补帧。
- `audit.mjs` 检查哈希、解码帧数、透明度、边缘裁切、亮度变化、眼距和动作接缝。逐帧检查鞋底位置、待机各部位摆幅和眨眼、惊吓时的瞳孔、侧步闭眼和点头时的嘴线。加上 `--gif` 同时核对 GIF 每帧内容和播放时间。
- `review.mjs` 根据本次解码结果和 `gallery.html` 模板生成 `build/whale-motion/index.html`，可切换全部动作、对比背景和动图格式。目录里已有的 Qt 录屏和对照图会自动附上链接。
- `review.mjs` 在 `build/whale-motion/review/index.html` 展示首尾、中间姿势、全身和脸部轮廓最弱的候选帧。点击任意缩略图后可用方向键或滑杆检查全部帧。表情、遮挡会影响评分，仍需实际观看。
- `faces.mjs` 为解码后的每帧定位脸部，生成离线页面 `build/whale-motion/review/faces/index.html`。可放大、慢放或用方向键逐帧核对，待机可以直接跳到眨眼。全身页可检查头发、手部遮挡等局部画面以外的细节。
- 上一版分层动画的代码和参考图仍在 `cel-animation.mjs`、`performance.mjs` 和 `cels/`，本版导出时不加载它们。

## 重新导出

在本目录运行。使用 Node.js 20.3 或更新版本，FFmpeg 需支持 FFV1。若不在 PATH 中，设置环境变量 `FFMPEG` 指向程序。原片目录默认位于工程根目录下的 `build/pet-video`，也可通过 `PET_VIDEO_ROOT` 指向已有素材存档。以下是本机 PowerShell 示例。

```powershell
npm ci
$env:PET_VIDEO_ROOT = 'D:/workspace/Qt/QtMusic/build/pet-video'
$env:FFMPEG = 'D:/worksoft/ffmpeg-n7.1-latest-win64-gpl-7.1/bin/ffmpeg.exe'
node prepare.mjs
npm run build
node audit.mjs --gif
npm run review
```

只检查已打包的源素材时，安装依赖后运行 `npm test` 即可。缓存存在时可跳过原片读取。重新准备单个镜头可用 `node prepare.mjs 6`。完整构建后可将环境变量 `PET_CLIPS` 设为用逗号分隔的动作名来局部导出。若剪辑改变包围框，应同时重建共用镜头的所有片段。

重新剪辑部分使用 24 或 30 fps。透明母版在 `build/whale-motion/video/`，GIF 在 `build/whale-motion/gif/`。导出后重新编译 `QtMusicDesktopPetTest`，设置环境变量 `QTMUSIC_PET_REVIEW_DIR`，运行 `QtMusicDesktopPetTest renderReviewArtifacts renderChatReviewArtifacts` 保存 Qt 窗口截图。`sequence/` 为按 30 fps 采样的前 10 秒待机画面。`sequence-clip-protest/` 为鼠标按下、拖动、第 1 秒松手和自动恢复的 5 秒窗口画面。
