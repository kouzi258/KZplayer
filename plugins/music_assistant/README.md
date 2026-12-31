# 音乐助手 · `qt_music.music_assistant`

在插件管理中启用后，打开“我的音乐”中的“音乐助手”。输入“你能做什么”查看可用说法，或试试“先把音量调到三十，再开单曲循环，然后调成一倍半”。本机能完整识别的操作无需模型密钥。自由对话和其他表达可交给配置好的模型。

每个对话页面的会话相互独立。“查看执行反馈”展示本页的工具名、提供方、调用方式和结果。以 `/` 开头的手动命令保留原有终端和详细回执。插件启停会同步更新提示。[完整设计与验收](../../docs/spoken-player.md)

| 调用 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `plugin.widget.openRequested` | `pluginId="qt_music.music_assistant"` | 插件启用并挂载后，打开命令与反馈面板。 |
| 宿主能力 `host.music-commands` 的 `commandCatalog()` | 无 | 取得当前可提交的命令、参数及说明。 |
| 同一接口的 `submit(owner, request, &error)` | `owner` 是调用方在 GUI 线程的 QObject。请求填写 `requestId`、`turnId`、`command`、`arguments`。例如 `volume.set` 的参数为 `{"value":30}` | 提交命令。按请求 ID 读取 `readFeedback`，看 `completed` 阶段的 `outcome` 和 `data` 确认结果。 |

自然语言消息走宿主能力 `host.assistant-chat` 的 `sendMessage(text, &error)`，用 `observeChat` 监听回复。[命令接口](../../interface/IHostMusicCommands.h) · [聊天接口](../../interface/IHostAssistantChat.h)
