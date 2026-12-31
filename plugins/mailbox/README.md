# 站内信 · `qt_music.mailbox`

| 调用或事件 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `plugin.widget.openRequested` | `pluginId="qt_music.mailbox"` | 打开站内信页。已登录且同步数据就绪时可操作消息。 |
| 插件发给宿主 `plugin.widget.openRequested` | `capability="music.online-source"` | 打开音乐馆进行账户操作。 |
| 插件发给宿主 `plugin.widget.closeRequested` | `pluginId="qt_music.mailbox"` | 从站内信模块返回。 |
| 调用宿主能力 `user-data.sync` 的 `markInboxRead`、`archiveInboxMessage`、`restoreInboxMessage` 或 `deleteInboxMessage` | `messageId` 和错误输出 `&error` | 分别将一条消息标记已读、归档、恢复或删除。失败时读取 `error`。 |
