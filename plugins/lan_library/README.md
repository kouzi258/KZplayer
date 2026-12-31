# 局域网音乐 · `qt_music.lan_library`

| 事件 | 参数 | 效果 |
| --- | --- | --- |
| 发给宿主 `plugin.widget.openRequested` | `pluginId="qt_music.lan_library"` | 打开局域网发现、配对和连接页面。 |
| 插件发出 `plugin.widget.openRequested` | `pluginId="qt_music.online_music"` | 请求打开音乐馆以登录或注册。 |
| 插件发给音乐馆 `account.registration.requested` | `serverId` 为允许注册的服务器 ID | 打开指定服务器的注册表单。 |
| 插件发给宿主 `mv.playback.requested` | `assetId` 为歌曲的音频资源 ID | 播放该曲绑定的 MV。 |

直接发现、配对或同步服务器时，通过宿主能力 `network.lan-connection` 调用 `startDiscovery()`、`pair(serverId, code, acceptObservedFingerprint)` 或 `synchronize(serverId)`，用 `observeLanLibrary` 接收状态变化。[局域网曲库接口](../../interface/ILanLibraryService.h)
