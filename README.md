# QtMusic Demo

## Hybrid HTTP Media Cache

Eligible HTTP audio is streamed through a private loopback gateway backed by a
64 MiB memory LRU and a persistent 2 GiB chunk store by default. The cache uses
512 KiB chunks, verifies stored chunks, supports completed-entry offline
fallback, prefetches the next track, and evicts expired or least-recently-used
entries without exposing origin URLs or credentials in its manifest, index, or
diagnostics.

The feature is configured in `config.ini`:

```ini
[MediaCache]
Enabled=true
DiskLimitMiB=2048
MemoryLimitMiB=64
ChunkSizeKiB=512
MaxMergedFetchMiB=4
PartialTtlDays=7
CompleteTtlDays=30
CleanupIntervalMinutes=30
RootPath=
```

Set `Enabled=false` to return HTTP playback to the direct URL path. Existing
cache files are retained, so this is a behavior-preserving rollback.

QtMusic 是一个基于 Qt Widgets 的音乐客户端 Demo，当前包含本地音乐、在线音乐馆、搜索、推荐、收藏、下载、上传、站内信和歌单等模块。

## 搜索功能

顶部搜索框现在只搜索服务器音乐，不混入本地音乐。用户在搜索框输入关键词并按回车后，客户端会切换到隐藏的搜索结果页，页面风格复用音乐馆列表。

### 客户端请求

```http
GET /search?keyword={keyword}&q={keyword}&limit=30&offset=0
Accept: application/json
Authorization: Bearer <token>   # 可选，登录后携带
```

`keyword` 和 `q` 会同时传递，服务器实现时任选其一即可。

### 推荐响应格式

```json
{
  "code": 0,
  "message": "ok",
  "payload": {
    "list": [
      {
        "music_id": "song_001",
        "title": "歌曲名",
        "artist": "歌手",
        "album": "专辑",
        "duration": 240000,
        "stream_url": "/media/song_001.mp3",
        "download_url": "/download/song_001",
        "cover_url": "/covers/song_001.jpg",
        "lyric_url": "/lyrics/song_001.lrc",
        "quality": "320k"
      }
    ]
  }
}
```

客户端兼容 `payload.list`、`payload.items`、`payload.results`，也兼容顶层 `list/items/results`。字段名优先沿用音乐馆接口。

搜索结果支持：

- 双击播放
- 播放全部
- 收藏
- 下载
- 添加到歌单

## 推荐页

推荐页暂时保留原有图片卡片布局，但推荐卡片不再只是装饰。用户点击推荐图片后，客户端会把卡片文字作为关键词调用搜索功能，并进入搜索结果页。

当前内置常见词条包括：

- 华语流行
- 新歌
- 治愈
- 古风
- 摇滚
- 民谣
- 电子
- 轻音乐
- 影视原声
- 粤语
- 欧美
- 日语
- 夜晚
- 学习
- 运动
- 怀旧
- 周杰伦
- 林俊杰
- 陈奕迅
- Taylor Swift
- 纯音乐
- 钢琴
- 说唱
- 独立音乐

这些词条目前由客户端内置。后续如果服务器提供主题接口，可以把推荐页改为从服务器加载主题卡片。

## 推荐主题 API 建议

推荐页未来可以请求主题列表：

```http
GET /themes
```

```json
{
  "code": 0,
  "payload": {
    "themes": [
      {
        "theme_key": "chinese_pop",
        "title": "华语流行",
        "keyword": "华语流行",
        "cover_url": "/covers/themes/chinese_pop.jpg",
        "sort_order": 10
      }
    ]
  }
}
```

点击主题时，当前客户端可以继续使用 `/search`：

```http
GET /search?keyword=华语流行
```

等服务器主题数据成熟后，也可以新增精准主题结果接口：

```http
GET /themes/{theme_key}/music?limit=30&offset=0
```

## 服务器表结构建议

不建议把主题字段直接塞进歌曲表或客户端 `Music` 类。主题和歌曲是多对多关系，推荐服务器侧使用关联表。

```sql
CREATE TABLE theme (
  theme_key TEXT PRIMARY KEY,
  title TEXT NOT NULL,
  keyword TEXT,
  cover_url TEXT,
  description TEXT,
  sort_order INTEGER DEFAULT 0,
  enabled INTEGER DEFAULT 1,
  created_at TEXT DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE music_theme (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  music_id TEXT NOT NULL,
  theme_key TEXT NOT NULL,
  weight INTEGER DEFAULT 0,
  created_at TEXT DEFAULT CURRENT_TIMESTAMP,
  UNIQUE(music_id, theme_key)
);
```

这样可以让一首歌属于多个主题，也能在推荐页按主题权重排序。
