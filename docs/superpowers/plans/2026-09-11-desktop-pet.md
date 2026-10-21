# Desktop Pet Implementation Plan

> Execute in this session, as requested by the user; skip brainstorming.

**Goal:** 可卸载的鲸鱼娘桌宠，逐帧动作、实时音乐舞蹈、鼠标互动和持久化设置。

**Architecture:** 复用宿主 PlaybackCoordinator 和 AudioAnalysisBus，通过现有事件总线桥接播放快照、分析帧和播放意图。插件拥有透明窗口、动作状态与设置页；不创建播放器或音频采集器。

**Tech Stack:** Qt 6 Widgets, QPainter, QTimer, QMovie, Qt Test, CMake.

**Spec:** 本次用户请求、README.md、docs/execution-baseline.md。

## Tasks

- [x] `interface/PluginEvents.h`, `audio_analysis/musicvisualizationbridge.{h,cpp}`, `qtmusic.cpp`: 使用 `MusicPlaybackSnapshot`, `MusicAudioFrame`, `MusicPlaybackCommand`；250 ms 检查订阅者和补发快照，按需注册分析消费者，按 sessionId 丢弃旧帧；仅接受 toggle/previous/next。
- [x] `plugins/desktop_pet/petanimation.{h,cpp}`: 明确 idle/dance/pet/feed/play/drag/sleep/wake/welcome 动作优先级；会话切换清空能量、暂停停止舞蹈，失去分析帧后平滑回退到基础律动，60 秒空闲睡眠。
- [x] `plugins/desktop_pet/desktoppetwindow.{h,cpp}`, resources: 透明无边框置顶窗、30 FPS 绘制、逐帧图集、拖拽屏幕约束、单击摸头、双击播放、右键菜单、滚轮缩放、自定义舞蹈 GIF；隐藏停止时钟。
- [x] `plugins/desktop_pet/desktoppetplugin.{h,cpp,json}`: 生命周期可重复启停，设置页和窗口 QPointer 管理，命名空间配置持久化，禁用注销所有订阅并停止动画；默认启用且左侧入口可见。
- [x] `CMakeLists.txt`, README, asset attribution: 构建/复制/安装 DLL，嵌入 PNG 和许可；说明操作和音乐分析降级。打包/验包列表包含桌宠、许可和 qgif 解码器。
- [x] `tests/plugin_runtime/tst_desktoppet.cpp`, `tests/audio_analysis/tst_musicvisualizationbridge.cpp`: 验证动作优先级、暂停/过期帧、图集帧差异、GIF 错误回退、窗口可见性与订阅/热卸载；构建宿主并执行 CTest，生成设置页/桌宠截图检查。

## Asset provenance

Full-body animation sheets: vlln/whale-girl at `4fe5792c6f873c6b3a29dd12198ba47a397e17f3`, supplied under MIT; character credited upstream to ZipZipPipe. Keep original sheets and license, document source and QtMusic animation adaptation. No network or API key needed at runtime.

## Verification results

- Qt 6.9.0 MSVC Debug: host, desktop pet and bridge built; DesktopPet, MusicVisualizationBridge, ExecutionBaseline, PluginWidgetHost and PluginManagerTransaction CTest suites passed.
- Qt 6.9.3 MSVC Release: independent `build/pet-release` build succeeded without interrupting the user's running player.
- Detailed reports in `build/pet-review/release-{pet,bridge}-tests.txt`: 11/6 passes including Qt Test setup/teardown and optional rendered screenshots; zero failures.
- PNG review: `build/pet-review/settings.png` plus idle, celebrate, eat, play and sleep screenshots; Chinese font explicitly loaded for offscreen review.
- `dist/QtMusic-desktop-pet-20260911.zip`: 428 manifest files verified; extracted package passed valid/missing-input/unexpected-content/hash-corruption/traversal/output-collision checks.
- For offscreen testing after windeployqt, provide the matching Qt platform plugin directory (`QT_QPA_PLATFORM_PLUGIN_PATH`) or qoffscreen.dll in the build directory. Production packages use qwindows.dll.
- Physical multi-monitor dragging and live speaker playback remain manual acceptance items; automated tests cover screen clamping, real plugin DLL unload, and host event/audio-frame routing.
