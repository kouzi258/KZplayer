# QtMusic 阶段四：服务器媒体目录设计

日期：2026-08-28

## 目标

阶段四把服务器音乐目录从整库 `Store` 中分离出来，建立版本化的媒体目录、递归扫描、
单调修订日志和稳定流媒体描述。现有账号、收藏关系、歌单关系、标签、上传与站内信
继续使用旧 Store；旧 Store 中的 `music` 集合冻结为兼容数据，不再作为媒体真值。

## 已有能力与裁剪

- 复用 Fastify、现有 HEAD/GET/Range 路由、`byteRangeParser` 和响应 envelope。
- 复用现有用户资料 Store，不在本阶段拆分所有业务 Repository。
- 淘汰 `MediaService.syncMusicDir()` 的顶层目录扫描和整库 `Store.update()`。
- 不实现 mDNS、配对、证书、令牌或转码；它们分别属于阶段五和阶段六。
- 不建立第二套媒体缓存。服务器只提供稳定原始文件版本，客户端继续持有唯一分片缓存。

## Module 与 Interface

### MediaCatalog Module

HTTP、WebSocket、标签、主题和歌单模块只依赖 `MediaCatalog` Interface：

- `snapshot(limit, offset)`：返回当前 revision 与可用媒体。
- `search(query, limit, offset)`：从目录索引搜索。
- `changesSince(revision, limit)`：返回有序增量与最新 revision。
- `findById(mediaId)`、`findMany(ids)`：解析稳定媒体身份。
- `reconcile()`、`refreshIfStale()`：显式或按最短间隔核对目录。
- `close()`：释放 Adapter 资源。

调用者不接触 SQLite、路径遍历、事务、变更判定或修订生成规则。

### MediaCatalogRepository Seam

Repository Interface 位于目录领域与持久化之间。正常 Adapter 为
`SqliteMediaCatalogRepository`，测试 Adapter 可直接使用临时 SQLite 文件。Adapter
负责 schema、事务、查询、revision 与 change log，不负责文件系统遍历。

SQLite 使用 WAL、foreign keys、busy timeout 和显式 schema version。表包括：

- `catalog_meta`：schema version 与当前单调 revision。
- `catalog_tracks`：媒体 ID、相对路径、显示元数据、文件长度、mtime、类型、版本和状态。
- `catalog_changes`：revision、顺序、upsert/remove、媒体 ID、版本和 payload 快照。

## 身份与版本

- `mediaId` 由规范化相对路径稳定派生；内容修改不会改变 ID。
- `versionTag` 由相对路径、字节长度和毫秒 mtime 的 SHA-256 派生。
- ETag 为带引号的 `versionTag`，客户端 cache key 可使用 `mediaId + versionTag + quality`。
- 文件移动在第一版表现为旧 ID remove 与新 ID upsert，不提前实现昂贵的全文件内容身份。

## 扫描与修订

扫描器递归遍历音乐根目录，只接收白名单音频扩展名，并输出规范化 observation。一次
成功扫描通过单个 SQLite 事务与旧索引比较：新增、修改和重新出现产生 upsert；缺失
产生 remove tombstone。只有存在变化时 revision 才加一，同一次扫描的变化共享 revision
并按稳定顺序编号。

根目录不可访问、遍历失败或事务失败时，原目录与 revision 完全保留，不能把失败解释为
空目录。并发 refresh 合并为一个 Promise；列表请求只在配置的陈旧间隔后触发后台前置
核对，避免每次请求遍历磁盘。

## HTTP 与流媒体兼容

保留：

- `GET /media/list`
- `GET /media/search`
- `HEAD /media/stream/:musicId`
- `GET /media/stream/:musicId`
- `GET /media/download/:musicId`
- `GET /download/:musicId`

新增：

- `GET /catalog/snapshot`
- `GET /catalog/changes?since=<revision>`

媒体 payload 增加 `file_size`、`content_type`、`accepts_ranges`、`etag`、
`last_modified` 和 `version_tag`，旧字段保持不变。流媒体打开前重新 stat 文件；若与索引
版本不一致返回 409，防止同一个 ETag 对应不同字节。Range 继续只支持单段，非法或不可
满足范围返回 416，多段范围保持现有完整 200 回退规则。

## 业务关联迁移

标签、主题和歌单仍把 `musicId` 保存到现有关系表，但音乐存在性校验与读取改用
`MediaCatalog`。目录离线或文件删除不会自动删除这些关系；媒体重新出现后关系恢复可用。
收藏继续保存展示快照，不因目录暂时离线丢失。

## 配置与生命周期

- 默认目录数据库：`<QTMUSIC_DATA_DIR>/catalog.db`。
- `QTMUSIC_CATALOG_DB` 可覆盖数据库路径。
- `QTMUSIC_CATALOG_RESCAN_SECONDS` 默认 30，最小 1。
- 应用启动先初始化 SQLite 并完成首次 reconcile，再注册路由。
- Fastify 关闭时关闭 catalog Adapter 和旧 Store（若 Adapter 支持关闭）。

## 失败与回退

- SQLite 初始化失败：服务器启动失败并给出明确原因，不回退到整库音乐 Store。
- 首次扫描失败：服务器可使用已有 catalog；首次启动且无 catalog 时返回空快照并记录错误。
- 文件版本漂移：HEAD/GET 返回 409，不发送可能污染客户端缓存的内容。
- 用户验收不通过时只需回退阶段四源码与 `catalog.db`；MySQL/JSON 用户资料不被迁移或删除。

## 完成条件

- 媒体正常读写路径不再调用 `Store.music()` 或修改 `DatabaseShape.music`。
- 子目录音乐可被发现，失败扫描不产生 remove。
- revision 仅在目录变化时增长，增量可从指定 revision 连续读取。
- HEAD、完整 GET、单 Range、非法 Range、版本漂移行为保持确定。
- 标签、主题和歌单通过 catalog 解析媒体，离线记录不破坏关系。
- TypeScript 构建、目录测试和 Range 测试通过。
