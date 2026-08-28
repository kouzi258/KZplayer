# QtMusic 网络业务接口文档

## 1. 目标

本文档定义 QtMusic 客户端与服务器之间的网络协议，供后端联调、接口实现和后续扩展使用。

当前原则：
- 现有客户端仅实现 WebSocket 长连接的基础握手、心跳和健康检查。
- 业务接口先定义、后实现，预留未来扩展能力。
- 所有业务消息采用 JSON。
- 长连接优先，后续如需要可补充 REST 接口，但建议优先统一到 WebSocket。

## 2. 总体约定

### 2.1 传输方式

- 协议：WebSocket
- 建议地址：`ws://<host>:<port>/ws/qtmusic`
- 数据格式：UTF-8 JSON 文本消息

### 2.2 公共字段

所有请求建议包含以下公共字段：

```json
{
  "type": "string",
  "request_id": "string",
  "timestamp": 1710000000,
  "payload": {}
}
```

字段说明：
- `type`：消息类型
- `request_id`：请求唯一 ID，建议由客户端生成，便于请求-响应关联
- `timestamp`：Unix 时间戳，单位秒
- `payload`：业务数据对象

### 2.3 响应公共字段

所有响应建议包含：

```json
{
  "type": "string",
  "request_id": "string",
  "code": 0,
  "message": "ok",
  "payload": {}
}
```

字段说明：
- `code`：业务状态码，`0` 表示成功
- `message`：人类可读提示
- `payload`：响应数据对象

### 2.4 状态码约定

- `0`：成功
- `1001`：参数错误
- `1002`：未登录或 token 无效
- `1003`：资源不存在
- `1004`：权限不足
- `2001`：业务处理失败
- `5000`：服务器内部错误

## 3. 当前已实现的基础协议

### 3.1 hello

客户端在连接成功后发送首次握手。

请求：

```json
{
  "type": "hello",
  "request_id": "uuid-1",
  "timestamp": 1710000000,
  "payload": {
    "client": "qtmusic",
    "version": "0.1"
  }
}
```

响应：

```json
{
  "type": "hello_ack",
  "request_id": "uuid-1",
  "code": 0,
  "message": "ok",
  "payload": {
    "server": "qtmusic-server",
    "version": "1.0"
  }
}
```

说明：
- 目前客户端对 `hello_ack` 不是强依赖，但建议后端实现。

### 3.2 health

客户端心跳/健康检查消息。

请求：

```json
{
  "type": "health",
  "request_id": "uuid-2",
  "timestamp": 1710000000,
  "payload": {
    "status": "alive"
  }
}
```

响应：

```json
{
  "type": "health_ack",
  "request_id": "uuid-2",
  "code": 0,
  "message": "ok",
  "payload": {
    "status": "alive"
  }
}
```

说明：
- 当前客户端收到 `health_ack` 后会认为连接健康。
- 如果长时间没有收到 `health_ack`，客户端会继续重试发送 health。

## 4. 业务接口规划

以下接口当前可先不实现，但建议后端预留统一协议与路由。

### 4.1 用户认证

#### 4.1.1 用户注册

消息类型：`user.register`

请求：

```json
{
  "type": "user.register",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "username": "test",
    "password": "123456",
    "nickname": "测试用户",
    "email": "a@b.com",
    "phone": "13800000000"
  }
}
```

响应：

```json
{
  "type": "user.register.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "user_id": "u10001"
  }
}
```

#### 4.1.2 用户登录

消息类型：`user.login`

请求：

```json
{
  "type": "user.login",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "username": "test",
    "password": "123456"
  }
}
```

响应：

```json
{
  "type": "user.login.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "user_id": "u10001",
    "token": "jwt-or-session-token",
    "nickname": "测试用户",
    "avatar_url": "https://..."
  }
}
```

#### 4.1.3 获取当前用户信息

消息类型：`user.profile.get`

请求：

```json
{
  "type": "user.profile.get",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "token": "jwt-or-session-token"
  }
}
```

响应：

```json
{
  "type": "user.profile.get.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "user_id": "u10001",
    "username": "test",
    "nickname": "测试用户",
    "avatar_url": "https://..."
  }
}
```

### 4.2 音乐推荐

#### 4.2.1 获取推荐音乐列表

消息类型：`music.recommend.list`

请求：

```json
{
  "type": "music.recommend.list",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "user_id": "u10001",
    "scene": "home",
    "limit": 20,
    "offset": 0
  }
}
```

响应：

```json
{
  "type": "music.recommend.list.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "total": 40,
    "list": [
      {
        "music_id": "m1001",
        "title": "歌曲名",
        "artist": "歌手名",
        "album": "专辑名",
        "duration": 215000,
        "cover_url": "https://...",
        "music_url": "https://...",
        "lyric_url": "https://...",
        "quality": "standard"
      }
    ]
  }
}
```

说明：
- 这是后续“音乐馆/推荐页”的基础数据。
- 客户端目前的 [commonpage.cpp](../commonpage.cpp) 仍是本地列表，后续可替换为该接口的数据源。

### 4.3 电台/广播

#### 4.3.1 获取电台列表

消息类型：`radio.list`

请求：

```json
{
  "type": "radio.list",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "limit": 20,
    "offset": 0
  }
}
```

响应：

```json
{
  "type": "radio.list.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "list": [
      {
        "radio_id": "r1001",
        "name": "热门广播",
        "cover_url": "https://...",
        "description": "..."
      }
    ]
  }
}
```

#### 4.3.2 获取电台播放流

消息类型：`radio.stream.get`

请求：

```json
{
  "type": "radio.stream.get",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "radio_id": "r1001",
    "user_id": "u10001"
  }
}
```

响应：

```json
{
  "type": "radio.stream.get.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "radio_id": "r1001",
    "stream_url": "https://...m3u8",
    "music_list": [
      {
        "music_id": "m2001",
        "title": "...",
        "artist": "...",
        "music_url": "https://..."
      }
    ]
  }
}
```

说明：
- 电台建议按“流 + 歌曲切片列表”双层返回，方便客户端播放和预加载。

### 4.4 在线音乐搜索

#### 4.4.1 搜索歌曲

消息类型：`music.search`

请求：

```json
{
  "type": "music.search",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "keyword": "周杰伦",
    "page": 1,
    "page_size": 20
  }
}
```

响应：

```json
{
  "type": "music.search.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "total": 120,
    "list": [
      {
        "music_id": "m3001",
        "title": "稻香",
        "artist": "周杰伦",
        "album": "魔杰座",
        "duration": 240000,
        "cover_url": "https://...",
        "music_url": "https://...",
        "lyric_url": "https://..."
      }
    ]
  }
}
```

### 4.5 歌曲详情与播放地址

#### 4.5.1 获取歌曲详情

消息类型：`music.detail.get`

请求：

```json
{
  "type": "music.detail.get",
  "request_id": "uuid",
  "timestamp": 1710000000,
  "payload": {
    "music_id": "m3001"
  }
}
```

响应：

```json
{
  "type": "music.detail.get.result",
  "request_id": "uuid",
  "code": 0,
  "message": "ok",
  "payload": {
    "music_id": "m3001",
    "title": "稻香",
    "artist": "周杰伦",
    "album": "魔杰座",
    "duration": 240000,
    "cover_url": "https://...",
    "music_url": "https://...",
    "lyric_url": "https://..."
  }
}
```

### 4.6 用户收藏 / 历史 / 歌单

#### 4.6.1 添加收藏

消息类型：`music.favorite.add`

#### 4.6.2 取消收藏

消息类型：`music.favorite.remove`

#### 4.6.3 获取收藏列表

消息类型：`music.favorite.list`

#### 4.6.4 添加历史记录

消息类型：`music.history.add`

#### 4.6.5 获取历史记录

消息类型：`music.history.list`

#### 4.6.6 歌单列表

消息类型：`playlist.list`

#### 4.6.7 歌单详情

消息类型：`playlist.detail.get`

说明：
- 这些接口现在可以先预留，不必马上实现。
- 后端建议统一复用 `music_id`、`user_id`、`playlist_id` 三个主键。

## 5. 前端预留接口建议

为了后续扩展，客户端建议保留下面的消息监听能力：

- `hello_ack`
- `health_ack`
- `user.login.result`
- `user.profile.get.result`
- `music.recommend.list.result`
- `radio.list.result`
- `radio.stream.get.result`
- `music.search.result`
- `music.detail.get.result`
- `music.favorite.list.result`
- `music.history.list.result`
- `playlist.list.result`
- `playlist.detail.get.result`
- `push.music.updated`
- `push.radio.next`
- `push.notification`

## 6. 推荐的 JSON 音乐对象字段

后端返回歌曲列表时，建议统一使用如下字段：

```json
{
  "music_id": "m1001",
  "title": "歌曲名",
  "artist": "歌手名",
  "album": "专辑名",
  "duration": 215000,
  "cover_url": "https://...",
  "music_url": "https://...",
  "lyric_url": "https://...",
  "quality": "standard",
  "source": "online",
  "extra": {}
}
```

字段说明：
- `duration`：毫秒
- `music_url`：可直接播放地址
- `cover_url`：封面图地址
- `lyric_url`：歌词地址
- `quality`：音质，如 `standard`、`high`、`lossless`
- `source`：来源，如 `online`、`radio`、`local`
- `extra`：可扩展字段

## 7. 安全建议

- 用户密码不要明文存储，建议使用 BCrypt / Argon2 / PBKDF2。
- 登录后使用 token，不要每次请求都传密码。
- WebSocket 建议后续支持鉴权字段，例如：

```json
{
  "token": "jwt-or-session-token"
}
```

- 推荐生产环境使用 `wss://`。

## 8. 客户端当前实现范围

当前客户端仅实现：
- WebSocket 连接
- hello 心跳
- health 心跳
- 自动重连
- 接收 JSON 消息并分发信号

当前客户端尚未实现但已预留方向：
- 在线音乐推荐
- 电台广播
- 用户登录/注册
- 收藏/历史/歌单同步
- 在线搜索与详情获取

## 9. 后续对接顺序建议

1. 先实现 `hello_ack` / `health_ack`
2. 再实现 `user.login` / `user.profile.get`
3. 再实现 `music.recommend.list`
4. 再实现 `radio.list` / `radio.stream.get`
5. 最后补 `music.search`、收藏、历史、歌单

