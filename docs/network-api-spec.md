# QtMusic 网络接口基线

QtMusic 使用 HTTPS 请求、设备配对和账户会话连接自建服务器。旧 WebSocket
登录、收藏与歌单协议已经移除，不再作为兼容接口维护。

## 身份边界

1. 客户端先通过 `/connection/pair` 建立设备凭据并固定服务器证书。
2. `/v1/session/login` 使用设备身份登录账户，返回短期访问凭据和可轮换刷新凭据。
3. 账户数据请求由服务端从访问凭据派生 `userId`，不接受查询参数或请求体指定用户。
4. 媒体 Range 请求继续使用设备身份；账户凭据不会进入缓存键、清单或插件配置。
5. 插件只调用宿主能力，不读取、保存或拼接 Authorization 请求头。

## 核心接口

### 连接与账户

- `POST /connection/pair`
- `POST /v1/session/login`
- `POST /v1/session/refresh`
- `POST /v1/session/logout`
- `GET /v1/session/me`

### 用户数据同步

- `GET /v1/sync/bootstrap`
- `GET /v1/sync/changes?cursor=<revision>`
- `POST /v1/sync/mutations`
- `GET /v1/playlists`
- `GET /v1/inbox`
- `POST /v1/inbox/:messageId/read`
- `POST /v1/inbox/:messageId/archive`
- `DELETE /v1/inbox/:messageId`

收藏、歌单、播放历史与站内信状态统一走同步变更日志。写请求携带客户端生成的
`mutationId` 和已知 `baseRevision`，服务端保证重试幂等，并按账户发布单调递增修订。

### 媒体目录与传输

- `GET /catalog/snapshot`
- `GET /catalog/changes?since=<revision>`
- `HEAD|GET /media/stream/:musicId`
- `HEAD|GET /media/download/:musicId`
- `POST /upload`

媒体流支持单区间 Range，返回 `206` 与 `Content-Range`。上传采用流式 multipart，
先进入隔离目录，经过 owner/admin 审核后才发布到在线目录。

### 管理

- `GET /v1/admin/uploads`
- `POST /v1/admin/uploads/:uploadId/approve`
- `POST /v1/admin/uploads/:uploadId/reject`
- `POST /v1/admin/uploads/:uploadId/retry`

管理接口仅接受 owner/admin 账户。审核操作使用 `operationId` 保证重放安全，处理结果
通过站内信反馈给上传者。

## 响应格式

普通 HTTP 接口使用统一信封：

```json
{
  "code": 0,
  "message": "ok",
  "payload": {}
}
```

HTTP 状态码表达传输和权限结果；`code`、`message` 与 `payload` 表达业务结果。
完整部署参数、媒体字段和故障恢复说明见
[Fastify 服务器文档](../QtMusicServerFastify/README.md)及
[Docker 部署指南](../QtMusicServerFastify/deployment/README.md)。
