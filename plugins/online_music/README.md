# 音乐馆 · `qt_music.online_music`

| 事件 | 参数 | 效果 |
| --- | --- | --- |
| 发给音乐馆 `online.search.requested` | `keyword` 非空字符串 | 按曲名、歌手或专辑筛选当前服务器的已同步曲库，结果显示在音乐馆。 |
| 音乐馆发出 `online.search.accepted` | `pluginId` 为 `qt_music.online_music` | 表示音乐馆已接手搜索，宿主切到该页面。消息仅含插件 ID，曲目在页面中展示。 |
| 发给音乐馆 `account.registration.requested` | `serverId` 字符串 | 服务器允许注册时切到对应服务器并展开注册表单，等待用户填写。 |
| 音乐馆发出 `playlist.selectMusic` | 曲目字段，见[歌单](../playlist/README.md) | 先通过 `plugin.widget.openRequested` 打开歌单页，再让用户选择目标歌单。 |
| 音乐馆发出 `mv.playback.requested` | `assetId` 音频资源 ID | 请求宿主播放该歌曲绑定的 MV。 |
| 音乐馆发出 `plugin.widget.openRequested` | `pluginId` 或 `capability` | 打开站内信、局域网设置或歌单页面。 |

在插件中搜索“周杰伦”

```cpp
eventManager()->publish(PluginEvents::OnlineSearchRequested,
                        {{QStringLiteral("keyword"), QStringLiteral("周杰伦")}});
```
