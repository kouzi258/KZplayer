# 助手语音播报 · `qt_music.deepseek_voice`

| 事件 | 参数 | 效果 |
| --- | --- | --- |
| 插件发给桌宠 `assistant.voice.settings.query` | 空对象 | 同步查询桌宠当前的播报设置。 |
| 插件监听 `assistant.voice.configure` | `enabled`、`active`，均为布尔值 | 两项均开启后自动朗读新完成的聊天回复。任一项关闭时取消本插件的待播任务。 |
| 发给宿主 `assistant.voice.speak` | `ownerId` 调用方 ID，`requestId` 唯一请求 ID，`text` 朗读文本，可选 `volume` 取 0～1 | 宿主将文本排队合成并播放。请求 ID 用 1～100 位字母、数字、下划线或连字符，正文为 1～2000 字符。 |
| 发给宿主 `assistant.voice.cancel` | `ownerId` | 取消该调用方正在朗读和排队的请求。 |
| 发给宿主 `assistant.voice.query` | `ownerId` | 通过 `assistant.voice.status` 回报语音服务就绪状态和该调用方的待办数。 |
| 监听宿主 `assistant.voice.status` | `ownerId`、`requestId`、`state`、`error`、`pendingCount` | 按调用方和请求 ID 对应结果，`completed` 表示播完，`cancelled` 表示取消，`error` 附错误说明。 |
