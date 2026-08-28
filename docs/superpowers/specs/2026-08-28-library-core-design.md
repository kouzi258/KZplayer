# QtMusic LibraryCore Design

日期：2026-08-28  
状态：用户已授权按执行基线直接实施  
范围：执行基线阶段 2，本地资料库 schema、稳定身份、旧曲库迁移、后台核对与宿主投影切换

## 1. 目标

以一个宿主持有的 `LibraryCore` Module 替换正常运行路径中的 `MusicInfo` 曲库读写，解决：

- 当前 `musicId` 对路径做 SHA-1，文件移动或重命名后身份变化。
- 一个内容无法安全表达多个本地入口。
- 目录暂时离线会删除索引并破坏收藏与历史关系。
- 启动时在 GUI 线程递归扫描目录。
- 本地曲库、收藏和历史分别更新，缺少原子关系模型。

本阶段完成本地曲库纵向切片。播放内核、媒体缓存、插件装载器和 UI 结构保持不变。

## 2. 方案比较

### 方案 A：深化现有 `MusicInfo`

在旧表增加内容哈希、根目录和离线字段。改动表面较少，但 `Music` 继续同时承担 DTO、
元数据和持久化，收藏与历史仍与路径身份纠缠，无法通过一次切换删除旧写路径。

### 方案 B：深 `LibraryCore` Module（采用）

新建版本化 SQLite schema。`LibraryCore` 的 Interface 只暴露初始化、查询投影、根目录核对、
收藏和历史写入；连接管理、事务、迁移、身份合并和离线规则全部留在 Implementation。
UI 通过一个 Adapter 继续消费 `MusicList`，因此无需同时重写页面。

### 方案 C：事件日志资料库

用追加事件重建曲库和用户状态。审计与同步能力强，但当前单机播放器没有足够收益，
迁移、压缩和投影恢复成本明显超出阶段 2。

## 3. Module 与 Seam

### 3.1 LibraryCore

`LibraryCore` 是唯一业务持久化 Module。其 Interface：

```cpp
LibraryOpenResult open(const LibraryOpenOptions& options);
QList<LibraryTrack> tracks(LibraryView view, QString* errorMessage = nullptr) const;
QList<LibraryRoot> roots(QString* errorMessage = nullptr) const;
LibraryReconcileResult reconcileRoot(
    const QString& rootId,
    const std::function<bool()>& cancelled = {}) const;
bool setFavorite(const QString& assetId, bool liked, QString* errorMessage = nullptr) const;
bool recordPlayback(const LibraryPlaybackRecord& record, QString* errorMessage = nullptr) const;
bool isReady() const;
```

每次调用在当前线程创建独立、短生命周期的 SQLite 连接。`open()` 后配置不可变，因此 GUI
读取与后台核对可以共享同一个 Module 对象而不共享 `QSqlDatabase` 实例。

### 3.2 LibraryProjectionAdapter

该 Adapter 把 `LibraryTrack` 转成现有 `Music` DTO。页面、`CommonPage` 和播放队列无需认识
数据库 schema。`Music.musicId` 在正常路径改为稳定 `assetId`，并携带 `entryId` 供历史记录。

### 3.3 LibraryScanController

控制器在单独 `QThread` 中依次调用 `reconcileRoot()`。它只负责运行、取消和合并重复请求，
不拥有第二套扫描规则或数据库写法。完成后通知宿主重新读取投影。

### 3.4 LegacyRecovery Adapter

若阶段 1 已进入只读恢复模式，或 `LibraryCore` 首次迁移失败，宿主不切换正常路径，继续用
现有只读 `MusicInfo` 加目录扫描显示可播放文件。该 Adapter 只在恢复模式存在，不执行写入，
不构成长期开启的双写系统。

## 4. 数据模型

数据库位置：`<user-data-root>/database/library.db`。

schema 版本 1 包含：

- `library_schema`：单行 schema 版本。
- `migration_journal`：记录每个旧数据域的一次性导入完成状态。
- `media_assets`：`asset_id`、内容指纹、技术/显示元数据、稳定版本。
- `library_roots`：根 ID、规范路径、托管类型、扫描策略、可用状态和最后核对时间。
- `library_entries`：入口 ID、资产 ID、根 ID、相对路径、来源 URL、在线状态和观测信息。
- `favorites`：按 `asset_id` 关联收藏。
- `playback_history`：按资产和可选入口记录播放，并保存必要显示快照。
- `ignored_entries`：仅移除索引后，按根、相对路径和观测指纹抑制重新加入。
- `playlists`、`playlist_items`：先固定目标关系和显示快照；阶段 3 才切换歌单插件。

外键启用，删除根或入口不级联删除资产、收藏或历史。没有入口引用、收藏、历史和歌单引用的
资产清理不属于本阶段。

## 5. 稳定身份

### 5.1 内容指纹

本地文件指纹为 SHA-256，输入包括版本标记、文件大小、首部 64 KiB、中部 64 KiB 和尾部
64 KiB。小文件只读取实际存在的字节。该指纹用于快速移动识别和普通去重，不宣称为完整
文件哈希；`full_content_hash` 保留为空，阶段 3 可在后台补全。

### 5.2 资产与入口

- `asset_id = "asset_" + fingerprint`，同一观测内容复用资产。
- `entry_id` 首次发现时生成 UUID，随后移动匹配保留该 ID。
- 同一资产允许多个入口。
- 原路径仍存在时发现同内容新路径，创建第二入口。
- 原入口已离线且同根发现同指纹新路径时，视为移动并更新原入口。

### 5.3 版本

`version_tag` 由指纹、大小和修改时间组成。文件内容变化时入口改指向新资产；旧资产仍供
收藏、历史或歌单关系引用。

## 6. 根目录与核对规则

默认根：

- `<applicationDir>/musics`：`managed`，不存在时创建。
- 现有 `<applicationDir>/MUSIC`、`../MUSIC`、`../musics`：`reference`。
- 规范路径相同的候选只注册一次。

核对过程：

1. 根不存在时将根标为 `offline`，将其入口标为 `offline`，不删除任何关系。
2. 递归发现支持的音频扩展名。
3. 计算规范相对路径、大小、修改时间和抽样指纹。
4. 相同路径相同指纹只更新 `last_seen_at`。
5. 相同路径内容变化时关联新资产。
6. 新路径优先复活同根、同资产的离线入口，否则创建新入口。
7. 本轮未见入口标记为 `offline`。
8. 相同忽略记录仍存在时跳过；文件内容变化后撤销旧忽略并重新加入。

整个根核对在一个事务中提交；取消或 SQL 失败回滚。

## 7. 旧数据迁移与切换

`open()` 创建 schema 后，在同一个事务中导入旧 `QtMusic.db/MusicInfo`：

- 普通本地行转为资产和入口。
- `isLike=1` 转为 `favorites`。
- `isHistory=1` 或 `history_` 前缀行转为 `playback_history`。
- 存在文件使用内容指纹；缺失文件使用带命名空间的旧记录指纹并标为离线。
- 旧 `musicId` 存入 `legacy_id`，用于诊断和阶段 3 的歌单迁移。
- 迁移完成后写入 `migration_journal`。

旧数据库只读打开，不修改、不删除。事务失败则回滚新库，返回迁移错误，由宿主安装
`ReadOnlyRecovery` 并启用 LegacyRecovery Adapter。正常路径不会同时写 `MusicInfo`。

收藏同步数据库和歌单数据库本阶段不迁移：

- 本地收藏的权威状态切换到 `LibraryCore.favorites`。
- `FavoriteSyncService` 暂时只承担网络待同步队列；阶段 3 删除其旧投影表。
- 歌单插件仍是 `playlist_module.db` 的唯一写入者，`LibraryCore.playlist_items` 本阶段不写；
  阶段 3 通过宿主能力桥一次切换。

## 8. 宿主数据流

启动：

```text
UserDataBootstrap
  -> LibraryCore.open(schema + legacy import)
  -> QtMusic(LibraryCore*)
  -> 立即读取已有 Local/Favorites/Recent 投影
  -> LibraryScanController 后台核对默认根
  -> 完成信号
  -> 宿主重新读取投影并刷新页面
```

导入完成后不再同步递归扫描；只请求后台核对。播放队列继续由
`PlaybackQueueMapper` 构建，新增 `libraryEntryId` 但不改变播放协调 Interface。

## 9. 错误与恢复

- schema 版本高于客户端：拒绝写入并进入只读恢复模式。
- schema/迁移失败：回滚，保留旧库和阶段 1 快照，启用只读恢复 Adapter。
- 单根扫描失败：保留上次索引，记录错误，不清空页面。
- 根离线：状态变化，不删除入口。
- 指纹读取失败：该文件进入错误列表，其余文件继续核对。
- SQLite busy：使用有限 busy timeout；失败返回，不在 GUI 线程重试循环。
- 应用退出：请求扫描线程中断并等待，不销毁仍在使用的 Module。

## 10. 测试

独立 Qt Test 覆盖：

- schema v1、外键和必要索引。
- 相同内容两个入口只产生一个资产。
- 重命名复活原入口并保持资产/入口 ID。
- 根离线只改状态，不删除收藏和历史。
- 内容变化生成新资产。
- 忽略记录抑制相同文件，内容变化后重新加入。
- 旧 `MusicInfo` 原子迁移及幂等。
- 迁移失败不修改旧库。
- Local/Favorites/Recent 投影。
- 收藏写入与历史保留上限。
- 扫描取消回滚。
- 10,000 条已索引记录查询不触发文件系统扫描。

按项目约定，Codex 只加入测试和进行静态检查，由用户编译执行。

## 11. 非目标

- 不迁移歌单插件写路径。
- 不实现统一持久化任务调度器。
- 不读取完整媒体标签、嵌入封面或完整内容哈希。
- 不修改播放后端、缓存、网络插件和服务器。
- 不增加文件删除 UI。
- 不删除旧数据库文件；阶段 3 完成剩余域切换后再清理旧源码。

## 12. 完成标准

- 正常启动不再打开或写 `MusicInfo`。
- 本地页由 `LibraryCore` 投影驱动，目录核对不阻塞 GUI。
- 文件移动/重命名保持资产和入口身份。
- 目录离线不删除收藏和历史。
- 收藏和最近播放使用稳定资产 ID。
- 迁移失败可回到只读旧曲库显示。
- 歌单仍只有一个活跃写路径，不产生双写。
