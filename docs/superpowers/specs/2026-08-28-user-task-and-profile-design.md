# QtMusic 阶段三：持久化任务与用户资料设计

日期：2026-08-28

## 目标

阶段三只解决可恢复的批量工作与用户资料归一化，不建立第二套播放器、媒体缓存、
下载分片器或插件数据库。完成后，导入、目录核对和下载导出拥有稳定任务标识与恢复
语义；收藏、歌单和播放历史由 `LibraryCore` 统一持有。

## 现有能力裁剪

- 保留 `PlaybackCoordinator`、`MediaCacheGateway`、分片存储和 Loopback Server。
- 保留 `LibraryCore` 的资产、入口、收藏、历史及既有歌单表。
- 替换 `LocalMusicImporter + 临时 QThread`，不再保留第二套批量执行链路。
- 替换歌单插件的正常模式独立数据库；旧 `playlist_module.db` 仅作为只读迁移源。
- 淘汰下载运行时直接使用 `QNetworkAccessManager` 写最终文件的实现。
- `FavoriteSyncService` 不再持有本地收藏真相；网络同步以后只投影 `LibraryCore` 意图。

## Module 与 Interface

### UserTaskCore Module

`UserTaskCore` 是有限种类的持久化任务调度 Module。公开 Interface 只包含：

- 提交目录核对、托管导入和缓存导出任务。
- 查询稳定任务快照。
- 取消尚未完成的任务。
- 订阅进度、完成和失败结果。

任务状态为 `Queued`、`Running`、`Succeeded`、`Failed`、`Cancelled`。每个任务持有
UUID、种类、优先级、进度、最大尝试次数、JSON 负载、JSON 检查点、错误和时间戳。
进程异常退出后，`Running` 任务回到 `Queued`，超过重试上限才转为 `Failed`。

该 Module 使用单批量工作线程串行提交文件系统写入，减少目标命名和资料库核对之间的
竞态。VLC、Seek、当前播放缓存、Socket、音频分析和 UI 事件不进入该调度器。

### LibraryCore 用户资料

`LibraryCore` 继续作为用户资料唯一所有者，并激活既有 `playlists` 与
`playlist_items`：

- 收藏关联稳定 `asset_id`。
- 歌单项优先关联 `entry_id`，同时保存 `asset_id` 与显示快照。
- 历史记录独立保存，不要求文件始终在线。
- 旧歌单数据库通过只读事务迁移，源文件不修改、不删除。

`IPlaylistLibrary` 位于宿主与歌单插件的真实 Seam。正常 Adapter 为
`LibraryPlaylistBridge`，恢复 Adapter 为只读 `PlaylistStore`。插件不接触宿主数据库
连接，也不创建正常模式私有歌单库。

### Media Cache 导出深化

下载不是新的网络任务 Implementation。`MediaCacheGateway` 在现有工作线程增加：

1. 固定媒体并请求全部分片。
2. 对每个分片沿用现有校验与去重。
3. 从已校验分片顺序写入目标目录内的暂存文件。
4. 刷新并原子重命名为最终文件。
5. 完成后由 `UserTaskCore` 请求 LibraryCore 核对。

缓存不可用或媒体缺少稳定版本、长度及 Range 能力时，下载任务明确失败，不回退到
第二套整文件网络下载。

## 导入事务

单文件和拖拽导入提交 `ManagedImport` 任务。每个音频先复制到托管目录内
`.qtmusic-staging/<task-id>`，成功后原子重命名；同名文件使用任务检查点中固定的目标
路径。歌词旁车文件采用同一规则。进程恢复时已提交文件跳过，暂存文件继续或重建，
不会重复生成新名称。

任务完成后提交一次目录核对，并把最终路径通过既有插件事件交给目标歌单。

## 失败与回退

- 数据库打不开时不启动任务写入，客户端保持只读恢复模式。
- 任务失败不删除已原子提交的文件；重试从检查点继续。
- 旧数据库只读迁移失败时，LibraryCore 打开失败并触发现有恢复门禁。
- 插件能力缺失时歌单页面显示不可用，不悄悄创建第二个正常数据库。
- 用户验收不通过时可回退本阶段源文件；旧数据源始终保留。

## 阶段三完成条件

- 导入和目录核对通过同一持久化调度 Module。
- 应用重启后未完成导入能够恢复，且不会覆盖现有文件。
- 正常模式歌单只写 `library.db`，旧歌单库只读迁移。
- 收藏与历史正常模式没有独立数据库写路径。
- 下载不再直接创建独立网络传输链路。
- 架构守卫能阻止第二个调度器、下载网络引擎和独立歌单 DDL 回流。
