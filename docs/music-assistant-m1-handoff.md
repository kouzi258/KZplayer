# 音乐助手 M1 独立交接

2026-09-21。以下记录首次独立交付时的状态。用户随后授权合并，M1 增量现已合入原工作区并进入 M2；最新说明见 [第二阶段](music-assistant-m2.md)。独立预览包仍是旧 M1 快照。

## 交付边界

- 独立分支：`codex/music-assistant-m1`。
- 实际目录：`C:/Users/扣子/.codex/worktrees/music-assistant-m1/QtMusic`。
- 便于访问的目录联接：`D:/workspace/Qt/QtMusic-assistant-m1`，指向上述同一份代码。
- 任务开始时快照基线：`4d93443260e7b9576039fdb467434fb1033c6b9b`。它含用户此前未提交的工作；不要将这一个快照提交 cherry-pick 回原项目，也不要把整个独立目录覆盖回去。
- 本次实现增量补丁：`build/assistant-delivery/music-assistant-m1.patch`，仅包含相对上述基线的更改。
- 独立构建：`build/assistant-m1`；可携预览包：`dist/QtMusic-assistant-m1-preview.zip`。这是独立快照，不含另一个 AI 在任务开始后继续实现的功能。

以后用户要求合并时，先读取原项目最新状态，备份当时改动，再对照补丁合并。重点逐项核对 `CMakeLists.txt`、`qtmusic.*`、`pluginmanager.cpp`、`interface/PluginCapabilities.h` 和桌宠文件，保留另一项开发的修改。宿主与插件必须一起重建，不能只覆盖旧宿主旁的 DLL。

## 架构与可验证行为

`MusicCommandRuntime` 属于宿主；`IHostMusicCommands` 对外提供版本化能力。命令入口只接收规范请求，反馈独立使用序列游标读取；不是两个系统命令行进程。`MusicCommandClient` 提供会话所有权、请求 ID、待执行计数、取消和反馈订阅，桌宠和调试插件均复用它。

- `/help` 返回注册目录，`/status` 从宿主唯一 `PlaybackCoordinator` 读取状态、曲名、歌手和时间；仅投影这五个字段。
- 请求接收产生 `accepted`，完成产生唯一 `completed`；同 owner/ID/内容不会重复执行，同 ID 不同内容拒绝。
- 每 owner 至多 16 个待执行请求、1000 个反馈事件、4096 个保留去重键。过期游标标记 gap；会话满时拒绝新请求，重建 owner 可重新开始。
- owner 之间反馈隔离；关闭 owner 后不可复用，卸载前清理订阅、存储的插件回调和未完成工作。
- 音乐助手插件默认禁用，需要 `host.music-commands >=1.0.0 <2.0.0`。两个调试终端可独立隐藏，隐藏不丢掉完成结果；页面缓存最多 500 条反馈。
- 双击桌宠打开聊天框；右键仍可播放/暂停。输入框复用 `MusicLineEdit`，继承主程序主题，保留中文输入法、复制粘贴、清除和键盘行为。回车发送，Esc 关闭；关闭保留草稿并关闭桌宠自己的命令会话。
- 反馈按纯文本显示，不解释曲名中的 HTML。普通文字明确提示 API 尚未接入。

尚未实现模型网络连接、API Key 配置、`/play`、搜歌、标签筛选、创建歌单、多轮编排。后续 M2 从命令目录扩展真实音乐业务，M3 接入可配置模型接口，沿用此通道。

## 验证记录

环境：Windows x64，MSVC 2022，Qt 6.9.3，CMake/Ninja Release。

- 完整宿主与十个插件构建通过。
- 解析器：16 passed；运行时：10 passed。
- 助手插件：8 passed，含实际 DLL 加载、排空/取消、回滚、卸载及双终端截图。
- 桌宠：35 passed，覆盖双击输入、输入法、防止播放误触、草稿、关闭及明暗主题截图；之后针对主题颜色修复再次运行聊天与像素验证。
- CTest 六个相关目标全部通过：解析器、运行时、宿主能力接入、助手、插件依赖解析、音乐分析桥接。
- 宿主能力测试通过真实 `PluginManager` 启用默认禁用的助手 DLL、验证 `qt_music.host@1.0.0` 依赖解析，并验证移除能力后加载拒绝。
- 测试报告、构建日志、截图及包验证日志位于 `build/assistant-delivery/`。

测试没有替代实际设备验收。主工作区/Qt Creator 启动目录、实际听歌时 Playing/Paused 对照、第二台机器解压启动尚未执行；待合并时按 `packaging/ACCEPTANCE.md` 验收。预览运行请在独立目录使用 `QtMusic.exe --portable`，避免读写现有用户资料。

## 构建路径备注

工作区位于中文 Windows 用户目录，MSVC 链接响应文件会误解外部库的 UTF-8 绝对路径。本次通过目录联接给构建缓存中的 `MYLOG_LIBRARY`、`LIBVLC_LIBRARY`、`LIBVLCCORE_LIBRARY` 指定 ASCII 路径解决；源码没有写死本机目录。VLC/MyLog 运行依赖从已有 SDK 只读复制到独立工作区。

```powershell
cmake -S . -B build/assistant-m1 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=D:/worksoft/Qt/6.9.3/msvc2022_64 -DMYLOG_LIBRARY=D:/workspace/Qt/QtMusic-assistant-m1/Thired-party/MyLog/lib/mylog.lib -DLIBVLC_LIBRARY=D:/workspace/Qt/QtMusic-assistant-m1/VLC/lib/libvlc.lib -DLIBVLCCORE_LIBRARY=D:/workspace/Qt/QtMusic-assistant-m1/VLC/lib/libvlccore.lib
cmake --build build/assistant-m1 --target QtMusic QtMusicMusicCommandParserTest QtMusicMusicCommandRuntimeTest QtMusicMusicCommandCapabilityTest QtMusicMusicAssistantTest QtMusicDesktopPetTest QtMusicMusicVisualizationBridgeTest QtMusicPluginDependencyResolverTest --parallel 6
ctest --test-dir build/assistant-m1 -R "MusicCommand|MusicAssistant|DesktopPet|MusicVisualizationBridge|PluginDependencyResolver" --output-on-failure
```

运行这些命令前需启用 MSVC 开发环境，测试运行需将相应 Qt `bin` 加入 PATH。其他电脑按本机 Qt/SDK 路径调整。
