# 音乐可视化插件与主题

2026-09-15：已修复切歌、拖动进度后宿主误报 Buffering 导致插件停止响应的问题。
复现证据、状态识别规则和回归范围见 [播放状态修复记录](visualizer-playback-state-fix.md)。

日期：2026-09-14。范围：本地客户端 UI 插件、宿主音频分析事件、两个 JSON 主题。

## 架构取舍

遵循 `execution-baseline.md`：现有 AudioAnalysisRuntime 已提供八频段、RMS、峰值及节拍，
MusicVisualizationBridge 已桥接桌宠。深化这个事件桥，增加 `bands`、`peak` 和 `visualBands` 字段；
已有 `bass` 等字段保持兼容。不增加 Interface，不创建第二套播放、缓存、解码、FFT、
主题管理或插件装载链路。

现有 AudioHorizonWidget 继续作为唱片视图的小型装饰。可视化插件嵌入歌词页的
QStackedWidget，保留自己的绘制、控件和私有偏好。PluginWidgetHost 增加按插件 ID
注册页面目标，所有挂载、quiesce、回滚、替换及卸载仍走原有宿主生命周期。
主窗口把 `qt_music.visualizer` 路由到沉浸页；其元数据导航位置为 hidden，
旧版 my_music 元数据也由注册的嵌入目标抑制侧栏入口。

2026-09-23：歌词页右上角增加“音乐可视化 / 返回歌词”切换。可视化展开主区域，
隐藏左右滚动歌词与队列列，保留下方当前歌词、歌曲信息、进度和播放控制。
移除插件上下标题与介绍，仅保留模式、动态效果、强度和画布。
停用或卸载自动返回唱片视图；后台重载不强制打开可视化，前台重载沿用宿主回退页。

## 数据和生命周期

- `music.playback.snapshot`：消费 `sessionId`、`playing`。歌曲信息继续由宿主歌词页显示。
- `music.audio.frame`：增加 `bands`（8 项 QVariantList，低频到高频）和 `peak`。
  其余字段保持原契约，均归一化为 0–1。插件只接收当前非零 session 的完整八频段帧，
  非有限数归零，越界数截断。
- `visualBands` 是可选的 32 项对数频段，约覆盖 40–18000 Hz，并受 Nyquist 频率约束。
  复用同一次 1024 点 FFT，用归一化幅值和软压缩避免多根低频柱同时封顶；
  小于 FFT 分辨率的窄频段插值相邻频点，不声称提高实际频率分辨率。
  原有八频段和桌宠字段保持原算法；旧宿主缺少新字段时，插件插值八频段兼容显示。
- 流光频谱展示 32 根细柱、缓降峰值、连接光线与倒影；星环脉冲镜像插值成 96 根辐条，
  轮廓随频段形变，核心随能量起伏。节拍读数为 `beat × confidence`。
  粒子音浪镜像插值成 240 根辐条，低频位于两侧、高频位于两极，并对相邻频段
  做五点加权平滑。玫红/暖金频谱线从轮廓外侧起步、带安全裁剪和最大半径约束。
  内沿粒子随真实能量发射，重拍带出扩散；关闭动态效果禁用这些装饰运动。
  不将能量图称为原始 PCM 波形或分贝计，辐条数量不等于测量频段数量。
- 星环辐条与轮廓共用半径计算，起点保留安全间距，并按轮廓外侧裁剪粗线和圆头；
  外端受画布可用半径限制，强节拍和高强度设置不会使辐条穿入主环。
- 动态效果使用 16 ms 绘制定时器，目标约 60 FPS，实际帧率取决于机器与窗口尺寸；
  音频分析仍按原有频率运行。攻击/释放按经过时间平滑，旋转速度随能量变化。
  扩散由插件内的 VisualizerOnsetDetector 判断：使用宿主新增的 `spectralMagnitudes`
  （同一次 FFT 的线性幅值，未经画布 soft knee）计算低频正向幅值变化，
  用最近六秒、最多 48 个候选鼓击拟合节拍周期与相位，至少四个重复落点才建立节拍。
  建立后仅允许拍点附近的实测攻击触发扩散；中频重音可确认拍点，不能单独设置速度，
  高频装饰音不触发圈。稳定拍点上的低频攻击在上升沿触发，减少等待峰值的一帧延迟。
  RMS 仅影响已确认节拍的力度，不独立触发；停鼓不补圈，长时间失去拍点后重新识别。
  新宿主帧包含 `timestampMs`，判断使用媒体时间间隔；倒退/大跳变重置检测历史。
  旧宿主缺少线性幅值时，插件兼容还原显示 soft knee 的近似幅值。
  圈的起始半径在发射时固定，多层亮边与外发光增强强拍可见度；最多 5 个圈、180 个粒子。
  粒子音浪另有随实际 RMS 发射的连续粒子流。节拍估计仅用于筛选实测攻击，
  不使用定时假节拍，不声明乐器分离。验证见 `visualizer-rhythm-tracking.md`。
  静音时动效衰减停止，不伪造随机节奏。关闭动态效果时直接绘制分析帧，停用粒子与旋转。
  超过 1.5 秒没有有效帧就清空画面、停止定时器，静音帧仍视为有效数据。
- 只有启动、可见、播放中且未 quiesce 时才订阅音频。页面隐藏立即取消音频订阅，
  仍接收轻量播放快照，以便重新打开时订阅当前会话。暂停和切歌清空旧帧。
- initialize 只建立页面。stop/cleanup 移除所有事件订阅、停止定时器、删除页面。
  quiesce 关闭交互与订阅；回滚恢复同一页面的模式，宿主下一次快照补齐当前状态。
- `Visualizer/v1/mode`、`Visualizer/v1/smooth` 与 `Visualizer/v1/intensity` 保存到宿主配置服务；
  新配置默认粒子音浪（mode=2），已有模式保留。强度范围 50–150，默认 110；保留旧 smooth 配置键兼容已有偏好。不保存帧或播放数据。

## 样式与投放

`midnight_forest.json` 和 `warm_paper.json` 都包含 schema v2 的完整配色、字号族和尺寸令牌。
通过 `images.qrc` 嵌入宿主；主题发现复用资源目录扫描，不需要额外外部文件。
可视化 QPainter 的底色和原有两种效果读取宿主调色板；粒子音浪使用固定玫红/暖金光色。主题中心显示中文名称和配色说明。

2026-09-15 新增 `cyberpunk.json`（赛博朋克）与 `tavern_adventure.json`（酒馆冒险）：
前者以深蓝黑、霓虹青和洋红搭配更小圆角；后者以木棕、烛光金和苔绿搭配宋体标题。
两者都包含完整 schema v2 颜色、字体和尺寸令牌，嵌入同一资源目录，自动参加主题发现。
配色覆盖控件交互、滚动条、危险操作、歌词与唱片；可视化沿用主题强调色。
已有主题渲染验证扩展到这两套主题，检查发现、加载、主/次文本的 4.5:1 对比度及双视图绘制。

赛博朋克场景升级：复用用户提供的雨夜城市原图，嵌入 `styles/scenes/cyberpunk-city.png`。
主题 JSON 可选 `scene.image` 字段支持 `:/styles/scenes/` 资源，以及相对该 JSON 的本地图片路径；普通主题没有此字段。
ThemeRuntime 管理主窗口底层 ThemeSceneBackdrop，按窗口比例居中裁切，叠加阅读遮罩和静态扫描线。
背景不接收鼠标、不运行定时器；切换普通主题时隐藏并释放图像缓存，恢复页面不透明底色。
QSS 仅在带场景的主题下让主窗口导航、播放栏、页面与内容卡片透出底图，独立弹窗保持普通底色。
主题中心使用可滚动双列卡片，避免六个选项在较小窗口中相互挤压；按钮点击仍经宿主主题服务。
`QtMusicThemeSceneTest` 使用真实主题中心页面与代表性的播放器外框控件，验证图像加载、
背景可见性、鼠标穿透、窗口缩放、卡片不重叠以及往返切换主题；
可用 `QTMUSIC_THEME_SCENE_PREVIEW_DIR` 导出布局预览（不启动资料库和音频播放）。

主题中心的“更换背景图…”调用现有宿主主题服务；取消对话框不修改配置。
选择有效 PNG/JPG/WebP/BMP 后，宿主将原图复制到应用本地数据目录的 `styles/scenes/`，
以内容哈希命名，再原子保存 `styles/themes/<id>.json` 中的 `scene.image` 相对路径。
用户 JSON 保留原主题的全部字段并优先于内置/程序目录配置加载；保存成功后重新应用主题。
限制文件 32 MB、图像 4000 万像素以内，验证解码；无效图片或保存失败保留原主题配置。
复制图片后可移动原图；相机照片的 EXIF 方向由背景加载器处理。只更新当前主题。

`QtMusicVisualizerPlugin` 参加默认构建、应用旁复制、CMake install 和打包/验包脚本。
发布包包含八个业务插件（管理员插件仍遵循原有打包范围）；客户端构建共九个插件。

## 验证

2026-09-14 验证记录：Windows 11 / MSVC 2022 / Qt 6.9.0，Release 主程序、可视化 DLL、
主题切换器编译成功。CTest 的 ExecutionBaselineCheck、PluginLifecycleSupervisor、
PluginWidgetHost、DesktopPet、MusicVisualizationBridge、Visualizer 共 6 项全部通过。
两套主题 × 两种视图共四张 Qt 截图已检查；打包与验包脚本通过 PowerShell 语法检查，
本次没有重新生成发行压缩包。

`QtMusicVisualizerTest` 覆盖：可见性与播放订阅、重复启停、quiesce/回滚、真实 DLL 加载
与卸载、配置持久化、纯文本标题、旧会话/残缺帧/NaN/Inf、数据超时、暂停与切歌清理，
以及两套嵌入主题发现、载入、画布调色板继承、双视图绘制。
两个主题的主/次文本对 window、panel、elevated 三种底色均检查 4.5:1 对比度。
`QtMusicMusicVisualizationBridgeTest` 验证八频段、32 项可视化频段和峰值转发，并保留桌宠字段回归。

2026-09-15 动效升级验证：VisualizerTest 12 项通过，包括真实 PCM 生成的动态预览、
不同频率/响度的频谱差异、关闭运动后的画面稳定性、切换会话清理和强度持久化。
ExecutionBaselineCheck、PluginLifecycleSupervisor、PluginWidgetHost、DesktopPet、
MusicVisualizationBridge、VlcEventMailbox 六个 CTest 测试套件通过。
AudioAnalysisRuntimeTest 11 项通过（已提供两首 MP3，未跳过压缩音频测试），
覆盖真实 VLC seek、下一首、Buffering 状态恢复和连续分析帧。
当前运行中的旧程序锁定 `QtMusic.exe`，本次将主程序链接为
`build/Release/QtMusicMotion.exe`，共用该目录的 Qt/VLC 运行库与已更新的业务插件。
未关闭用户播放器；主程序链接成功，标准构建的原路径替换步骤受文件占用限制。

2026-09-15 穿环修复验证：新增三种画布尺寸 × 三档强度的满频段渲染检查，
修复前 7/9 组检测到辐条进入主环，修复后 9/9 组通过；完整 VisualizerTest
21 项通过（含真实 PCM 预览），已重新编译并投放可视化插件 DLL。

真实音频预览：设置 `QTMUSIC_VISUALIZER_MOTION_DIR` 为输出目录，
`QTMUSIC_VISUALIZER_PCM` 为 48 kHz、双声道、16 位有符号小端原始 PCM 文件，
运行 `QtMusicVisualizerTest renderMotionPreview`。每种模式导出 150 帧（30 FPS、5 秒），
帧内容由同一宿主分析器处理该 PCM 得到；可用 ffmpeg 编码成无声视频。

可用 `QTMUSIC_VISUALIZER_PREVIEW_DIR` 指定测试截图目录：截图使用明确的固定测试帧，
用于检查布局和颜色，不代表真实歌曲的分析结果。真实声卡输出、长时间 CPU 占用、
不同 DPI 与真实播放链路仍需交互验收。


## 歌词页接入验收（2026-09-23）

- `QtMusicVisualizerTest` 使用真实插件、PluginWidgetHost、ImmersivePlaybackPage，检查
  切换订阅、820×640 / 1280×800 / 1600×1000 布局、播放控制可见、连续会话变化、
  同会话缓冲恢复、quiesce/rollback、页面隐藏再打开、卸载返回唱片。
- `QtMusicPluginWidgetHostTest` 检查嵌入目标的代际替换、回滚、失败回退、卸载，
  不影响主页面堆栈，也不在后台重载时自动打开插件。
- 既有星环穿环边界测试、偏好重启、实际 DLL 装卸、数据有效性及主题绘制继续运行。
- 可选 `QTMUSIC_VISUALIZER_MOTION_DIR` + `QTMUSIC_VISUALIZER_PCM` 输出真实歌词页控件的
  粒子音浪序列。输入为 48 kHz 双声道 S16 PCM，复用 AudioFrameAnalyzer；
  预览中的歌名与歌词为演示文字，非实际播放元数据，不宣称性能基准或 AE 渲染质量。

本轮 Release 主程序与插件已构建。Visualizer、PluginWidgetHost、
ImmersivePlaybackLayout、PluginManagerTransaction 四组测试通过。
ExecutionBaselineCheck 仍报告已有 SQL DDL 清单漂移：
`library_core/musicplaylistcommands.cpp` 与 `music_assistant/chathistorystore.cpp`
尚未加入该清单；本轮未更改这些模块或放宽基线规则。


2026-09-23 扩散重音跟随：新增确定性测试覆盖持续长音、渐强、置信度抖动、
压缩响度下的低频攻击、军鼓式中高频重音、鼓声反弹防重复及强弱反馈。
合成 PCM 的四次低频鼓点经真实 AudioFrameAnalyzer 后，均在起音帧触发一次。
暂停、换会话、隐藏和失帧仍清空检测历史；原有帧驱动画面与穿环测试继续通过。

真实摇滚验证与 FLAC 大块音频漏采样修复详见
[摇滚重音修复记录](visualizer-rock-onset-fix.md)。此前合成鼓点验证仅覆盖稀疏攻击，
不能代表母带压缩后的密集摇滚，也不能覆盖 VLC 大块回调造成的漏采样。
