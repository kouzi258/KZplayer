# DeepSeek Voice 桌宠语音

`qt_music.deepseek_voice` 用本机 Qwen3-TTS 生成并朗读小汐的 DeepSeek 最终回复。语音直接接入桌宠，入口为桌宠设置或桌宠右键菜单的“开启语音助手”。默认开启，并记住之前的选择。聊天沿用原有模型与密钥，语音离线生成。

语音服务在后台运行，没有独立窗口、设置页或导航项。关闭开关立即停声并清空等待回复；桌宠插件停止时语音也停止，保留开关偏好。开启时以当前历史为基线，仅朗读之后完成的新回复；已在等待的回复完成后也会朗读。关闭聊天弹窗仍继续朗读，心跳回复默认不读。

开关沿用 `DeepSeekVoice/v1/autoRead`；已有的 `volume`（默认 80）和 `readHeartbeat`（默认 false）配置仍兼容。桌宠使用 `assistant.voice.configure` 发布 enabled/active，语音服务启动时通过 `assistant.voice.settings.query` 同步当前设置，因此两种插件启动顺序及后台重载均可恢复开关状态。

首次合成导入依赖并加载模型，后续复用。长回复分句生成，先完成的段可以播放，同时合成后续内容。队列最多八条等待回复。关闭开关、禁用桌宠/语音插件或热重载会立即停声并清空等待内容，取消后的结果不会播放。

## MCP 与配置

本机语音项目为 `D:\DeepSeek Voice`，模型环境在 `E:\Qwen3-TTS-Local`，默认声线读取 `voices/selected_voice.json`。当前声线是选定的元气版 `cute_v2_lively.pt`。

MCP 名称为 **DeepSeek Voice**，stdio 入口 `deepseek_voice_mcp.py`，工具包括 `get_voice_status`、`synthesize_speech`、`release_voice_model`。独立客户端配置为 `mcp-config.example.json`。验证：

```powershell
& 'E:\Qwen3-TTS-Local\.venv\Scripts\python.exe' 'D:\DeepSeek Voice\verify_mcp.py' --synthesize
```

QtMusic 自动启动 MCP，读取项目中 `local-settings.json` 的 Python 路径。移动项目后设置 `DEEPSEEK_VOICE_HOME`，并更新模型和声线配置。播放器包不包含模型与虚拟环境。

本次完整安装包为 `dist/DeepSeekVoice-QtMusic-Windows-x64-20261013.zip`。解压到新目录，运行 `QtMusic.exe`，在桌宠右键菜单或桌宠设置切换“开启语音助手”。包内包含更新后的宿主、桌宠及后台语音插件；新语音 DLL 需要宿主的 `host.assistant-voice@1` 能力，旧版宿主应一并更新。DeepSeek 的模型地址和密钥仍使用原有聊天配置。

本机运行目录为 `dist/DeepSeekVoice-QtMusic-ready-20261013`，可直接运行其中的 `QtMusic.exe`。上一版 20261012 运行包保留，但仍有独立语音页面；本次改动请使用 20261013 版本。

OS 文件锁防止多个进程同时持有 GPU 模型。额外 MCP 客户端需先关闭已持有模型的 QtMusic，或在已有 MCP 会话调用 `release_voice_model`。独立 MCP 返回 WAV 路径，由客户端播放。

文件在 `outputs/mcp`，每次使用唯一文件名，保存 WAV、正文与元数据；后续生成清理七天前的自身产物。输入最多 2000 字，代码块、Markdown 标记和 URL 不朗读，聊天原文保持原样。

## 所有权与验证

宿主 `assistant_voice` 持有 MCP、队列与 `QAudioSink`，输出到系统默认设备。语音不进入音乐队列。插件使用 `IHostAssistantChat` 与 `assistant.voice.speak/cancel/query/status` 事件，不持有播放器、模型、API 密钥或宿主数据库连接。能力依赖为 `host.assistant-chat@1` 和 `host.assistant-voice@1`，支持 quiesce、取消、cleanup 与回滚。

本机执行 `scripts/build_deepseek_voice.ps1`，使用 Qt 6.9.3、MSVC 14.44 与 Windows SDK 10.0.26100.0，输出到 `build/deepseek-voice-release-en`。脚本检测编译器原生的包含文件输出，修正 Ninja 的依赖前缀，保证头文件变化触发重建。

新测试是 `QtMusicAssistantVoiceTest` 与 `QtMusicDeepSeekVoiceTest`。普通测试不会调用 GPU 或发声。实际生成与播放：

```powershell
$env:PATH = 'D:\worksoft\Qt\6.9.3\msvc2022_64\bin;' + $env:PATH
$env:QTMUSIC_VOICE_LIVE = '1'
.\build\deepseek-voice-release-en\QtMusicAssistantVoiceTest.exe liveSynthesisAndPlayback -o 'D:/workspace/Qt/QtMusic/build/deepseek-voice-release-en/voice-live.txt,txt'
```

软件验收确认生成和音频输出完成，现场听感由扬声器、系统混音器和用户确认。

## 桌宠开关验收（2026-10-13）

独立语音页面已移除，实际 DLL 不再实现 `IPluginWidget`，不声明导航入口。桌宠设置与右键菜单共用“开启语音助手”，沿用旧开关配置。真实后台 DLL 和桌宠代码完成两种启动顺序的联测；关闭开关/停止桌宠取消待处理语音，重启或重新开启不会补读旧回复；选项经磁盘保存、重新初始化后仍一致。

七个相关 Qt 测试套件全部通过，约 88.4 秒，日志为 `build/deepseek-voice-release-en/pet-voice-toggle-tests-20261013.txt`。本次只调整桌宠控制和后台插件，继续复用下方已验收的 MCP 与宿主播放链路。

20261013 完整包包含 434 个文件，SHA256 为 `80b94fdb9f29f550fa9f30896c4378f508a79b88adf33afbd75b3514449768d3`。打包清单校验及记录见 `docs/pet-voice-toggle-acceptance.json`。

## 本次验收记录（2026-10-12）

- Python 四项测试和 `pip check` 通过。官方 SDK 客户端完成列工具、查询、两次真实合成及释放模型；第二次复用模型。首次耗时 12.12 秒，复用后 5.47 秒，分别生成 1.92 秒与 2.80 秒音频，记录在 `D:\DeepSeek Voice\outputs\mcp_acceptance.json`。
- 最终宿主实测生成“你好呀，我是小汐。语音系统已经准备好啦。”，得到 3.76 秒、24 kHz、单声道 PCM16 WAV；默认音频设备播放到 `completed`。整个验收约 21.6 秒，日志在 `build/deepseek-voice-release-en/voice-live-final.txt`，没有缓冲区关闭警告。
- 七个 Qt 套件全部通过：AssistantVoice、DeepSeekVoice、DeepSeekVoiceOwnershipCheck、AssistantChat、DesktopPet、MusicAssistant、MusicCommandCapability。覆盖超时重启、取消清队列、迟到结果、分段顺序、路径限制、历史过滤和 DLL 卸载；常规套件中的真实发声案例按设计跳过，已单独运行上述实测。
- 全局 `QtMusicExecutionBaselineCheck` 仍因已有 `library_core/musicplaylistcommands.cpp` 和 `music_assistant/chathistorystore.cpp` 的 SQL 建表位置失败；本次语音代码未新增数据库或 SQL，语音所有权守卫通过。
