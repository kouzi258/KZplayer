# 鲸鱼娘桌宠 · `qt_music.desktop_pet`

| 事件 | 参数 | 效果 |
| --- | --- | --- |
| 发给桌宠 `assistant.voice.settings.query` | 空对象 | 运行中的桌宠回送 `assistant.voice.configure`。需要立即取得配置时，先订阅回信，再用 `PublishMode::Sync` 发送。 |
| 桌宠发出 `assistant.voice.configure` | `enabled` 播报开关，`active` 桌宠运行状态，均为布尔值 | 语音插件据此更新自动朗读状态。 |
| 桌宠发给宿主 `music.playback.command` | `command` 取 `toggle`、`previous` 或 `next` | 播放或暂停、上一首、下一首。实际状态见 `music.playback.snapshot`。 |
| 桌宠发给宿主 `plugin.widget.openRequested` | `pluginId="qt_music.desktop_pet"` | 打开桌宠设置页。 |
| 桌宠监听 `music.playback.snapshot` | `sessionId`、`playing`、`title` | 随当前歌曲更新桌宠的播放状态。 |
| 桌宠监听 `music.audio.frame` | `sessionId`、`rms`、`bass`、`beat`、`confidence` | 桌宠可见且已开启律动时，根据当前播放会话的音量与节拍更新动作。 |
