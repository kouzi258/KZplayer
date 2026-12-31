# 上传音乐 · `qt_music.upload`

| 调用或事件 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `plugin.widget.openRequested` | `pluginId="qt_music.upload"` | 打开上传页面。插件需要登录时会通过同一事件请求打开 `capability="music.online-source"` 的音乐馆。 |
| 调用宿主能力 `music.upload` 的 `enqueue(localPath)` | 本地音乐文件路径 | 提交上传任务，返回任务 ID。用 `tasks()` 查询传输进度，用 `cancel(taskId)` 取消。 |
| 插件发出 `music.upload.completed` | `pluginId="qt_music.upload"`、`uploadId` | 文件已上传，状态进入 `pending_review`，等待审核。 |
| 插件发给宿主 `plugin.widget.closeRequested` | `pluginId="qt_music.upload"` | 从上传模块返回。 |
