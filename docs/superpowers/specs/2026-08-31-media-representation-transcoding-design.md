# Media Representation 与有界转码设计

日期：2026-08-31
状态：已确认，等待实施计划

## 1. 目标

阶段六第一批为 QtMusic Fastify 服务器增加可选的 AAC-LC/M4A 媒体表示，同时保持
原始流、现有客户端分片缓存和本地播放路径不变。

第一批必须做到：

- 原始媒体继续直接提供 HEAD、GET、Range 和稳定 ETag。
- 提供 `high`（AAC-LC 256 kbps）与 `data-saver`（AAC-LC 96 kbps）档位。
- FFmpeg 为外部可执行工具；缺失或失败不影响服务器健康状态和原始流。
- 转码完整生成并校验后才原子发布，不边转码边播放。
- 转码任务有并发、磁盘、重试、超时和恢复限制。
- 客户端复用唯一的 `MediaCacheGateway`，并按实际媒体表示建立缓存键。
- 所选档位未就绪时自动回退原始流，不把原始字节缓存到转码档位下。

## 2. 已有能力与裁剪

直接复用：

- `MediaCatalog` 的稳定 `mediaId`、源 `versionTag`、路径验证和修订日志。
- `MediaStreamService` 的源文件二次校验与现有原始流路由。
- 现有 `byteRangeParser`、HEAD/GET/Range 响应语义和设备令牌保护。
- 客户端 `mediaId + versionTag + qualityProfile` 缓存身份。
- `DefaultMediaSourceResolver`、`PlaybackCoordinator` 和宿主唯一媒体缓存。
- LAN 插件只提交宿主媒体动作的所有权规则。

不复用为转码真值：

- MySQL/JSON 用户资料 Store。
- 客户端磁盘缓存索引。
- 插件私有数据库或插件内部网络、FFmpeg、播放器实现。

第一批明确不实现：

- 播放中动态换流、带宽自动探测和自适应码率。
- 每首歌曲独立音质偏好。
- 视频转码、DASH、HLS 和多段自适应产物。
- 自动下载、捆绑或链接 FFmpeg 库。
- 手机临时服务器实时转码。
- Plugin ABI v1 冻结。转码新增 Interface 稳定后再单独完成升级与回滚验收。

## 3. Module 与所有权

新增服务器 `MediaRepresentation` Module，位于 `MediaCatalog` 与 HTTP 媒体路由之间：

```text
MediaCatalog
    |
MediaRepresentation
    |- Original Adapter
    |- External FFmpeg Adapter
    |- Artifact Repository
    |- Bounded Job Queue
    `- Artifact Janitor
    |
Representation HTTP Routes
```

该 Module 对调用方提供三个操作：

- `resolve(mediaId, requestedProfile)`：返回 ready、preparing、failed 或 unavailable。
- `request(mediaId, requestedProfile)`：幂等提交生成任务并返回当前任务状态。
- `open(readyRepresentation, range)`：只打开已稳定发布的源文件或转码产物。

Interface 的不变量：

- `open()` 不启动 FFmpeg，不等待任务，也不打开 `.partial` 文件。
- ready 描述中的大小、内容类型、版本和 ETag 对该产物不可变。
- 同一个产物身份最多存在一个 queued/running 任务。
- 所有路径都由 Module 从内部记录解析；HTTP 输入不能直接指定文件路径。

FFmpeg 进程、参数、日志、SQLite、临时文件、校验、原子提交、任务恢复和 LRU 均隐藏
在 Module 内部。FFmpeg Adapter 是内部 seam，生产使用外部进程 Adapter，测试使用 Fake
Adapter；调用方不感知它们。

## 4. 档位与产物身份

首批请求档位：

| requestedProfile | 编码 | 容器 | 目标码率 | profileRevision |
|---|---|---|---:|---:|
| `high` | AAC-LC | M4A | 256 kbps | 1 |
| `data-saver` | AAC-LC | M4A | 96 kbps | 1 |

`original` 不产生服务器产物。原始回退描述的实际 `qualityProfile` 继续使用目录中已有的
源格式值，例如 `mp3` 或 `flac`，以兼容现有客户端缓存，不改写成新的 `original` 键。

转码产物身份为下列字段的版本化序列化 SHA-256：

```text
mediaId + sourceVersionTag + requestedProfile + profileRevision
```

`profileRevision` 变化会自然生成新的产物身份。产物完成后计算内容 SHA-256：

- `versionTag = sha256:<hex>`
- 强 ETag 由同一内容摘要生成。
- `qualityProfile` 为 `high` 或 `data-saver`。

因此客户端缓存仍使用现有三元组，不需要第二套转码缓存。

## 5. 持久化模型

转码状态使用独立的 `representations.db`，不扩展媒体目录表，也不写入用户数据库。

### 5.1 `representation_artifacts`

至少保存：

- `artifact_key`，主键。
- `media_id`、`source_version_tag`。
- `quality_profile`、`profile_revision`。
- 数据根内的 `relative_path`。
- `content_sha256`、`file_size`、`content_type`。
- `created_at`、`last_access`。
- `pinned` 和 `eviction_state`。

Repository 只返回 ready 产物。源版本变化、文件缺失、摘要或大小不一致的记录不可见，
并进入优先清理队列。

### 5.2 `representation_jobs`

至少保存：

- 稳定任务 ID 和唯一 `artifact_key`。
- `queued`、`running`、`succeeded`、`failed`、`cancelled` 状态。
- 尝试次数、最大尝试次数、下一次重试时间。
- 有界错误摘要、创建时间和更新时间。

进程重启后，running 任务恢复为 queued；超过重试上限的任务恢复为 failed。相同产物的
并发请求复用同一任务。

## 6. 生成与发布流程

1. 从 `MediaCatalog` 读取媒体，并复用源路径逃逸防护。
2. 在启动 FFmpeg 前再次验证大小、修改时间和源 `versionTag`。
3. 检查 FFmpeg/ffprobe 能力、任务去重、磁盘余量和并发额度。
4. FFmpeg 只读取源文件，向产物目录同磁盘的 `.partial` 路径写入。
5. 参数固定选择第一个音频轨、禁止视频、使用 AAC-LC、目标码率、M4A 和 faststart；
   profileRevision 变更前不得静默调整影响内容的参数。
6. 完成后使用 ffprobe 校验存在音频轨、容器可识别、文件非空，再计算 SHA-256。
7. 重新验证源版本；源已变化则丢弃临时产物。
8. 将 `.partial` 原子重命名为不可变产物，再在事务中提交 artifact 和 job。
9. 只有事务提交后的产物可以进入 HEAD、GET 和 Range。

启动恢复会清理无所属任务的 `.partial` 文件，并核对数据库 ready 记录与文件系统。

## 7. 资源控制与清理

默认配置：

- FFmpeg 并发 `1`，允许配置为 `1..2`。
- 转码产物容量 `20 GiB`。
- 接受新任务所需最低剩余磁盘 `2 GiB`。
- 单任务超时 `30` 分钟。
- 最大尝试次数 `3`，临时错误使用有界退避。
- FFmpeg stderr 只保留固定长度尾部，禁止无限累积。

服务器使用文件流，不把完整源文件或产物读入内存。并发额度由一个队列统一持有，HTTP
请求不得直接创建子进程。

Janitor 在启动时及固定周期运行。超出容量时按 last access 从旧到新删除，并遵守：

- 正在生成、正在读取和管理员固定的产物不可删除。
- 源版本失效产物优先清理。
- 删除顺序为标记 evicting、删除文件、删除记录；中断后可继续。
- 访问 ready 产物会更新 last access，但允许合并写入，避免每个 Range 都同步写库。

## 8. 错误与降级

- FFmpeg 或 ffprobe 缺失：转码能力 unavailable，服务器与原始流保持可用。
- 磁盘不足、队列繁忙：返回可重试状态和原始回退描述，不无限排队。
- 不支持的源、无音轨、源版本变化：确定性失败，不盲目重试。
- 子进程异常、临时 I/O 失败：最多重试 3 次。
- 服务退出：停止接收新任务，给运行任务有限排空时间，随后终止并保留可恢复状态。
- 错误响应和日志不得包含设备令牌、私钥、完整 FFmpeg 环境或不必要的绝对路径。

失败按 artifact key 记录。只有源版本、档位 revision、管理员重试或退避期限变化后，才
允许重新提交，避免每次播放都创建失败进程。

## 9. HTTP 合约

旧路由保持兼容：

- `/media/stream/:musicId` 始终表示原始流。
- `/media/download/:musicId` 和 `/download/:musicId` 始终表示原始下载。

新增设备令牌保护路由：

- `GET /media/representations/:mediaId/:profile`
  查询表示状态，无副作用。
- `POST /media/representations/:mediaId/:profile/prepare`
  幂等提交或复用生成任务。
- `HEAD /media/representations/:mediaId/:profile/content`
  仅 ready 时返回稳定描述。
- `GET /media/representations/:mediaId/:profile/content`
  仅 ready 时提供完整或单 Range 内容。

查询与 prepare 返回：

- `status`：`ready`、`preparing`、`failed` 或 `unavailable`。
- `requested_profile`。
- `actual_profile`。
- ready 时的 URL、版本、ETag、大小、内容类型和 Range 能力。
- 非 ready 时明确标为源格式的 `fallback` 描述。
- preparing 时的任务 ID、开始时间和可重试时间；第一批不估算转码百分比。

状态码固定为：

- 查询已知媒体和合法 profile 返回 200，由 body 表达四种状态。
- prepare 已 ready 返回 200，新建或复用 queued/running 任务返回 202。
- 确定性失败且尚不允许重试返回 409。
- 转码关闭、工具缺失、磁盘不足或队列拒绝返回 503，并带 fallback 描述。
- 未知媒体返回 404，未知 profile 返回 400。
- content ready 时返回 200 或 206；preparing/failed 返回 409；unavailable 返回 503。

content 路由不透明回退。非 ready 时返回冲突或不可用响应，防止调用方把源字节误认为
转码字节。Range 与条件请求沿用原始媒体路由的稳定语义。

仅本机管理页增加产物列表以及 pin/unpin 操作。管理操作复用现有管理端口、CSRF 和
loopback 限制，不暴露到公开 HTTPS 媒体端口。管理员可以看到档位、大小、源版本、
最后访问时间和任务状态，但页面不显示源文件绝对路径或 FFmpeg 完整命令行。

## 10. 客户端与插件接入

宿主持有局域网音质偏好，默认 `original`。LAN 插件页面只通过宿主 Interface 读取和
修改 `original`、`high`、`data-saver`，不直接访问配置文件、网络或缓存。

远端播放流程：

1. original 偏好继续使用现有 URL 和探测流程。
2. high/data-saver 偏好先查询表示；缺失时提交一次 prepare。
3. ready 时将转码 URL、实际 qualityProfile、内容版本和设备请求上下文写入
   `HostMediaTrack`。
4. preparing、failed 或 unavailable 时使用响应中的源格式 fallback Track，并向 UI
   暴露“当前使用原始音质”及原因。
5. `DefaultMediaSourceResolver` 探测实际 Track，`MediaCacheGateway` 按实际三元组缓存。
6. 后台产物完成后，下一次播放自然使用所选档位；当前播放不中途换流。

下载继续默认导出原始媒体。第一批不改变“下载”的用户含义，也不把服务器转码产物
自动视为永久离线下载。

## 11. 配置

新增环境变量应提供安全默认值：

- `QTMUSIC_TRANSCODING_ENABLED=false`
- `QTMUSIC_FFMPEG_PATH=ffmpeg`
- `QTMUSIC_FFPROBE_PATH=ffprobe`
- `QTMUSIC_REPRESENTATION_DB=<dataDir>/representations.db`
- `QTMUSIC_REPRESENTATION_DIR=<dataDir>/representations`
- `QTMUSIC_TRANSCODE_CONCURRENCY=1`，限制为 `1..2`。
- `QTMUSIC_TRANSCODE_CACHE_BYTES=21474836480`
- `QTMUSIC_TRANSCODE_MIN_FREE_BYTES=2147483648`
- `QTMUSIC_TRANSCODE_TIMEOUT_SECONDS=1800`

关闭转码或工具缺失时，连接信息仍公布协议兼容，但可用 profile 只包含 original。客户端
不得因为服务器没有转码能力而判定服务器离线。

## 12. 验证

快速测试覆盖：

- 产物身份和 profile revision。
- Repository CRUD、唯一任务、running 恢复和失败退避。
- FFmpeg 参数生成、进程超时、取消和有界日志。
- 原子发布、源版本变化丢弃、残留 partial 清理。
- LRU 顺序、容量、最低磁盘、读取租约和 pinned 保护。
- HTTP 状态、prepare 幂等、ready HEAD/GET/Range、非 ready 不透明回退。
- 客户端 actual profile 缓存身份与 original fallback。

生产 Adapter 使用真实外部 FFmpeg；测试 Adapter 模拟成功、失败、挂起和取消。检测到
真实 FFmpeg/ffprobe 时，增加可选集成测试，生成短音频并验证 M4A、ffprobe、HEAD、
Range、ETag 和重启复用。

独立服务器烟雾测试覆盖：

```text
配对 -> 查询 high -> prepare -> original fallback -> ready
-> high HEAD -> high Range -> 重启后复用 -> 容量清理
```

架构守卫必须阻止：

- HTTP 路由直接创建 FFmpeg 子进程。
- 插件访问 FFmpeg、服务器产物目录或宿主缓存。
- 客户端出现第二套转码缓存。
- 未完成产物进入媒体路由。

## 13. 第一批验收标准

- FFmpeg 不存在时，原始局域网播放和阶段五烟雾测试全部继续通过。
- 同一产物的并发 prepare 只产生一个 FFmpeg 任务。
- ready 产物支持 HEAD、单 Range、强 ETag 和快速 Seek 所需的随机读取。
- 服务器重启后不重复生成有效产物，运行中任务能够恢复。
- 源文件变化后旧产物不再为新请求提供服务。
- 缓存超过容量后只删除符合条件的 LRU 产物，不删除正在读取或 pinned 产物。
- 客户端回退时缓存键使用源格式，ready 时使用 high 或 data-saver。
- Release 构建、服务端测试、Qt CTest、独立进程烟雾测试和架构守卫全部通过。
