# 歌单 · `qt_music.playlist`

| 事件 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `plugin.widget.openRequested` | `capability="music.playlist"` | 打开已加载的歌单页。要让用户挑选歌单，接着发送下一行事件。 |
| 发给歌单 `playlist.selectMusic` | 用 `PlaylistPluginMessages::selectMusicPayload(music)` 生成，含 `musicId`、`title`、`artist`、`album`、`url` 等曲目信息 | 页面显示“选择歌单”，用户选定歌单后加入该曲。 |
| 歌单发给宿主 `playlist.importFilesRequested` | `paths` 本地文件路径列表，`playlistId` 目标歌单整数 ID | 宿主将指定的本地音乐导入曲库。 |
| 宿主回送 `playlist.importedFiles` | `paths` 已导入的文件路径列表，`playlistId` 同一目标 ID | 歌单插件收到非空列表且 ID 大于零时，把导入的歌曲加入目标歌单。 |
| 歌单发给宿主 `playlist.playRequested` | 用 `PlaylistPluginMessages::playRequestedPayload(songs, index)` 生成，`songs` 为歌曲列表，`index` 从 0 开始 | 宿主用歌单曲目建立播放队列，从指定项开始播放。 |
