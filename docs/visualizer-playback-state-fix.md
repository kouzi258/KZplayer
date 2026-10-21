# 可视化与桌宠在切歌、Seek 后停止响应

日期：2026-09-15。

## 复现与根因

真实 VLC 回归在启动、向前跳转、向后跳转、打开下一首四个场景均复现：媒体位置仍在
推进，缓冲进度为 100，但 `PlaybackBackendState` 保持 Buffering。
修复前记录见 `build/analysis-identification-red.txt`：四个场景全部失败。

`VlcEventBridge::recordEvent()` 原来把每次 `MediaPlayerBuffering` 通知同时记录成
Buffering 状态。VLC 的缓存进度事件和 transport 状态事件彼此独立，Playing 后还可能
出现 100% 缓存事件；缓存结束并不保证再次出现 Playing。
可对照 [VideoLAN VLC 3 的 INPUT_EVENT_STATE 与 INPUT_EVENT_CACHE 实现](https://github.com/videolan/vlc/blob/3.0.x/lib/media_player.c)。

因此缓存通知覆盖了真实播放状态，`PlaybackCoordinator` 把 Buffering 继续传给
`MusicVisualizationBridge`。桥接发布 `playing=false` 并拦截音频帧；可视化插件退订，
桌宠返回待机。暂停/播放之所以能恢复，是它重新产生了 Playing 事件。
现有测试直接构造 Playing 快照，跳过主播放器的 VLC 事件转换，因此没有覆盖此问题。

## 修正

- `vlceventbridge.cpp` 仅记录缓存进度，邮箱保留最后一次真实的 Opening/Playing/
  Paused/Stopped 状态。
- `vlcplaybackbackend.cpp` 同时响应状态事件和缓存事件；在真实状态为 Playing 时，
  未缓冲完成呈现 Buffering，100% 时恢复 Playing，无需额外的播放事件。
- 缓存通知不会让 Paused、Stopped、Ended 或 Failed 恢复播放，原有终止优先级和
  session/generation 过滤保持生效。不增加轮询，不调用主播放器的暂停或重启来掩盖问题。
- 桌宠与可视化的会话过滤和播放门控保持原样，修复宿主统一传递的事实状态。

## 验证

`QtMusicAudioAnalysisRuntimeTest` 新增真实主播放器的四种 transport 场景，并把真实
主播放器状态、分析旁路和插件事件桥串起来，检查连续输出、旧/新 session 和暂停拖动。
已有真实 WAV 与可选 MP3 回归一并执行；本次提供了仓库中的两首 MP3。
Windows 11 / Qt 6.9.0 / MSVC 2022 Release：11 passed、0 failed、0 skipped，记录见
`build/analysis-identification-green.txt`。测试主输出静音，分析数据仍来自实际解码。

`QtMusicVlcEventMailboxTest` 补充跨 drain 的 Playing/Paused/Stopped 缓存进度保留测试。
`QtMusicVisualizerTest` 和 `QtMusicDesktopPetTest` 分别验证相同 session 的缓冲恢复及
连续新 session；桌宠覆盖真实 DLL 的 GIF 重启动作。

最终 Release 主程序构建成功。CTest 中 ExecutionBaselineCheck、VlcEventMailbox、
PlaybackAudioOutputSwitch、DesktopPet、MusicVisualizationBridge、Visualizer 六项均通过，
总耗时 13.99 秒；`git diff --check` 通过。

修复位于宿主，使用重新构建的 `build/Release/QtMusic.exe`。已运行的旧程序需要退出后
重新启动，仅替换或热重载插件 DLL 不足以应用此修复。
