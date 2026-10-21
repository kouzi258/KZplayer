# 已知问题

> **修复说明（2026-09-17）**：本文件在一次追加写入时被意外截断，`# 已知问题` 标题与
> `UPLOAD-001` 的前半节（至 `## 结案（2026-09-16）` 的「为什么现有测试没抓到」）丢失，
> 且该文件未被 git 跟踪、无备份，现依据当日排查记录重建。**结论、证据、代码位置均来自
> 原始排查，但措辞与原稿不完全一致，请复核。** 自 `### 已排除项（避免重走）` 起为原稿原文。

## UPLOAD-001：音乐上传在约 3-4 MiB 后停止

### 现象

在「音乐上传」中上传 FLAC，进度走到约 3-4 MiB 后失败，客户端只显示：

```
Unable to write
```

两次样本分别停在 **3.78 MiB** 与 **4.64 MiB**。

### 当前判断

- `Unable to write` 是 Qt 的 `QNetworkReply::WriteError`，语义是**往网络写数据失败**，
  不是本地文件读取失败。
- 客户端只显示 `reply->errorString()`，没有带上 HTTP 状态码 —— 走的是 `finishTask()` 里
  `envelope.message.toString(reply->errorString())` 的**回退路径**，服务端的真实错误被吞掉。
- 由这两点可以推断：**服务端在请求体还没读完时就已经返回错误响应并关闭连接**，
  客户端读不到响应体，只剩 `WriteError`。
- 所以「3-4 MiB」**不是阈值**，而是客户端内核发送缓冲（`net.ipv4.tcp_wmem` 默认上限 4 MiB）
  在服务端停止读取后所能吸收的量。两个样本数值不同但同量级，正符合这个解释。
- 现象的本质是「**服务端早期拒绝**」，不是「传到一半断流」。

### 后续诊断边界

- **二分取证**：`accept()` 里建 `uploads` 行发生在配额检查之后、`pipeline` 之前，所以
  - 表里**有** `status='upload_failed'` 行 → 失败在存储阶段（磁盘 / 权限 / 中断），
    `review_detail` 会带原因；
  - 表里**没有**对应行 → 失败在更早：403 鉴权 / 415 扩展名 / 429 每日配额。
- 服务端 Fastify 开了 `logger: true`，`docker compose logs server` 直接能看到状态码。
- **两个容易误读的坑**：
  1. compose 的 healthcheck 每 15 秒打一次 `/health`，日志里全是 `statusCode:200`、
     `responseTime≈0.7ms` 的噪声，看起来「服务端一切正常」，实际淹没了要找的请求。
     要抓上传必须 grep `"url":"/upload"` 再按 reqId 关联响应行。
  2. MySQL 容器是 **UTC**（Dockerfile 未设 TZ），`FROM_UNIXTIME()` 出来的时间**要 +8
     才是北京时间**；直接读会把上午看成下午，判断令牌有效性时会完全走错。

### 验收标准

- 上传 FLAC 后服务端 `uploads` 表出现对应行，且时间列可被 MySQL 正常接受。
- 客户端不再只报无信息量的 `Unable to write`；失败时能看到 HTTP 状态码与服务端 message。
- 回归测试覆盖导致本问题的根因，且**不依赖假连接池**（见结案）。

## 结案（2026-09-16）

根因：**MySQL `DATETIME` 不接受 ISO 8601 字符串**。

```
Error: Incorrect datetime value: '2026-09-16T02:57:10.453Z' for column 'created_at' at row 1
code: ER_TRUNCATED_WRONG_VALUE  errno: 1292  sqlState: 22007
    at MySqlUploadRepository.create → UploadIntakeService.accept
```

`MySqlUploadRepository` 把 `Date#toISOString()` 直接写进 `uploads.created_at`（`DATETIME(3)`）；
同一文件 `reserveTransition()` 里的 `new Date().toISOString()` 同样错。
`accept()` 里 `uploads.create()` 在 try 块**之外**，异常冒泡成 500，请求体未读完就被断连，
客户端只剩 `WriteError`，响应体读不到 —— 所以真实原因被彻底掩盖。

### 为什么表现为「3-4 MiB 后停止」

因为「3-4 MiB」从头到尾是**假阈值**：服务端在收到请求体后很早就拒绝并断连，客户端仍在往
socket 里写，把内核发送缓冲（`net.ipv4.tcp_wmem` 默认上限 4 MiB）填满后才停。
所以两次样本数值不同、也不该拿来当阈值去二分。

### 为什么现有测试没抓到

1. **假绿灯**：`uploadModerationRepository.test.ts` 用**内存假连接池**，写入什么读回什么，
   ISO 字符串「原样往返」通过了测试；真实 MySQL 才会拒绝它。
2. **错误映射吞状态码**：客户端只显示 `errorString()`，把 500 变成无信息量的 `Unable to write`，
   让现场证据归零。

修复时补了 `tests/mysqlDateTime.test.ts` 作为回归守卫。

### 已排除项（避免重走）

- **媒体缓存分片**：上传不复用该组件。`qtmusic.cpp:225` 走双参数构造、`network` 传 nullptr，
  `MusicUploadRuntime` 自建独立的 `QNetworkAccessManager`。`MaxMergedFetchMiB` 无关。
- **服务端大小限制**：`UploadIntakeService` 用流式 `pipeline` 落盘，唯一上限是
  `maxFileBytes`（默认 200 MiB）；`app.ts` 的 multipart `fileSize` 是 `maxFileBytes + 1`。
- **Fastify bodyLimit**：@fastify/multipart 的 parser 未设 `parseAs`，走 stream 分支，
  默认 1 MiB 的 `bodyLimit` 不适用。
- **鉴权 / 扩展名 / 配额**：`uploads` 表 0 行且账户、会话、device 全部正常，
  证明失败点在 `accept()` 建记录这一步，不在更早的校验。

### 修复

1. 新增 `src/storage/mysql/mysqlDateTime.ts`：`mysqlDateTime()` 负责写方向
   （ISO → `YYYY-MM-DD HH:MM:SS.mmm`），`isoFromMysqlDateTime()` 负责读方向，
   让 repository 对外仍以 ISO 8601 为契约，与 JSON 存储实现保持一致。
2. `MySqlUploadRepository` 全部时间参数改走 `mysqlDateTime()`：`create`、
   `completeIntake`、`reserveTransition`、`completeTransition`，以及 `countAcceptedSince`
   的 `since` 比较值；读方向 `mapUpload` / `operationResult` 走 `isoFromMysqlDateTime()`。
3. 顺带修掉一个连带缺陷：`countAcceptedSince` 此前用 ISO 字符串与 `DATETIME` 比较，
   匹配不到任何行，**导致 `UPLOADS_PER_DAY` 每日配额实际从未生效**。

### 遗留（不在本次范围）

- `StreamingMultipartDevice::readData()`（`musicuploadruntime.cpp:104`）在 EOF 返回 `-1`，
  违反 Qt 约定（应为 `0`，`-1` 表示错误），会把 `QIODevice::error()` 置成 `ReadError`。
  与本问题无因果，但是隐患。
- 客户端错误映射已补上 HTTP 状态码，**需重新编译客户端才生效**。
- 另有三处仍在各自实现同一日期转换：`mysqlStore.ts`、`mysqlAccountRepository.ts`、
  `mysqlBootstrapRepository.ts`。当前都能工作，但正是「缺少统一实现」让本次出现漏网。
  是否收编待定。

## PAGINATION-001：分页接口报 `Incorrect arguments to mysqld_stmt_execute`（2026-09-17 结案）

### 现象

服务端日志与客户端错误提示出现：

```
incorrect arguments to mysqld_stmt_execute
```

MySQL 侧错误码 `ER_WRONG_ARGUMENTS`（errno **1210**，SQLSTATE HY000）。受影响的是
**所有走 `LIMIT ?` / `OFFSET ?` 的接口**，「音乐上传审核」列表（`GET /v1/admin/uploads`）
第一个中招——表现就是这个区块点「刷新」后出不来找不到待审条目。

### 根因

不是占位符数量问题（已用静态审计逐个核过 95 处 `execute()` 调用，数量全部相符）。

mysql2 把**每一个 JavaScript number 都按 MySQL `DOUBLE` 序列化**：

```js
// node_modules/mysql2/lib/packets/encode_parameter.js
case 'number':
  type = Types.DOUBLE;
  length = 8;
  writer = Packet.prototype.writeDouble;
```

而 MySQL **8.0.22 起**不再接受 `LIMIT` / `OFFSET` 子句绑定非整数类型，于是回
`ER_WRONG_ARGUMENTS`。同一个值改绑成**字符串**就正常：mysql2 发 `VAR_STRING`，
MySQL 自己把它解析成子句要的整数。这是 mysql2 的已知问题
（sidorares/node-mysql2#1239、#2793），库作者确认「目前尚无 number 类型的办法」。

注意：**同一个语句里其它位置绑 number 是安全的**——只有分页子句对类型敏感。
部署用的是 `mysql:8.4`，远高于 8.0.22，必踩。

### 为什么现有测试没抓到

仓库的 MySQL repository 单测用的是**内存假连接池**（`MemoryUploadSqlPool` 等），
它不模拟「参数类型 → 服务端类型检查」这一段，`LIMIT ?` 绑 number 在假池里永远通过。
真实类型约束只有真 MySQL 会施加。

### 修复

1. 新增 `src/storage/mysql/mysqlPagination.ts`：`mysqlLimit(value)` 把分页值规整成
   非负整数并**以字符串返回**，注释里写明为什么必须是字符串。
2. 四处绑定点全部改走它：
   - `MySqlUploadRepository.listPending`
   - `MySqlTagProposalRepository.listPending`
   - `MySqlTagRepository.assignmentsForTag`
   - `MySqlUserSyncRepository.changes`（只改 `LIMIT` 位；它前面的游标是**比较**，
     保留 number 不动）
   - SQLite 的 `sqliteMediaCatalogRepository` 不受影响，未改。
3. 新增 `tests/mysqlPagination.test.ts`（7 项）：既断言各仓库实际绑定的**类型**，
   也加了一条**源码扫描守卫**——任何含 `LIMIT ?` / `OFFSET ?` 的服务端文件若没引用
   `mysqlPagination`，测试直接失败。以后新加分页查询不会再漏。

### 遗留

- 根因在 mysql2 的序列化策略，**升版 mysql2 不会自动好**，除非上游按 #1239 提供
  显式类型 API。届时可以撤掉 `mysqlLimit()` 换回 number。
- 假连接池无法覆盖服务端类型检查这一类缺陷。凡是「假池通过但真库失败」的形态，
  都需要真 MySQL 冒烟；目前 `pnpm test` 里没有这一层。

## SYNCDOWN-001：登录后同步报 `NOT NULL constraint failed: playback_history.snapshot_title`（2026-09-17 结案）

### 现象

客户端完成账号登录、开始拉取用户数据变更时报：

```
NOT NULL constraint failed: playback_history.snapshot_title Unable to fetch row
```

这是**客户端本地 SQLite** 的报错（`Unable to fetch row` 是 Qt 的措辞），不是服务端。
只在「登录 + 同步下行」这条路径上出现，纯本地使用不会碰到。

### 根因

`library_core/libraryusersyncstore.cpp` 的 `applyRemoteChanges()` 负责把远端变更投影到
本地库。服务端对 `history` / `playlistItem` 的 payload 契约里**没有标题字段**：

```ts
// src/modules/sync/syncRoutes.ts
Type.Object({ ...mutationBase, entity: Type.Literal('history'),
  payload: Type.Object({
    mediaId: Type.String(...), playedAtMs: Type.Integer(...),
    positionMs: Type.Optional(Type.Integer(...))
  }) }),
```

而本地 `playback_history.snapshot_title` 与 `playlist_items.snapshot_title` 都是
`TEXT NOT NULL`。原实现给这两列绑的是**空 `QString()`**：

```cpp
query.addBindValue(QString());   // QString() 是 null QString → 绑定 SQL NULL
```

Qt 的 `addBindValue` 对 null `QString` 绑 SQL NULL、对空串绑 `''` —— 这是本项目早已
确立的区分（同文件 `normalizedAccountId()` 就用 `QStringLiteral("")` 给 NOT NULL 列兜底）。
于是 INSERT 直接违反 NOT NULL 约束。

**后果比报错本身更重**：`applyRemoteChanges()` 是整批一个事务，任何一条变更失败就
`rollback()` 且**不推进 `account_sync_state` 游标**。所以客户端会永远卡在同一条变更上
反复重试、永远同步不完。修复后因为游标没动，下一次同步会重新拉到同一批并正常应用，
可以自愈。

### 为什么现有测试没抓到

`tests/library_core/tst_libraryusersyncstore.cpp` 原有 4 项测试覆盖的是 outbox
压缩、跨重启持久化、设备级收藏覆盖、本地建歌单——**没有一项走 `history` /
`playlistItem` 的远端应用分支**。该分支此前零覆盖。

### 修复

远端 payload 不带标题，但 `resolve` 查询本来就在查 `media_assets`，而
`media_assets.title` 也是 `TEXT NOT NULL` —— 顺手把标题一起选出来回落，比填空串正确
（快照标题不该是空的）：

```cpp
// playlistItem 与 history 两个分支一致
"SELECT asset_id, title FROM media_assets WHERE asset_id=? OR legacy_id=? LIMIT 1"
...
query.addBindValue(resolve.value(1).toString());   // 原为 QString()
```

改动点：`playlistItem` 分支与 `history` 分支各一处（含 SELECT 与绑定）。

新增回归测试 `resolvesSnapshotTitleForRemoteHistoryAndPlaylistItems`：先落地远端资产，
再依次应用 `playlist` → `playlistItem` → `history` 三条变更，断言
① `applyRemoteChanges` 返回 true；② 游标推进到 2；③ 歌单项标题等于资产标题；
④ 直接回读 `playback_history.snapshot_title` 非 NULL 且等于资产标题。

已做**反向验证**：把绑定改回 `QString()` 后重跑，测试精确复现用户上报的原始字符串
`NOT NULL constraint failed: playback_history.snapshot_title Unable to fetch row`，
确认这条测试真的守得住。

### 遗留

- `library_core/librarycore.cpp:1378` 附近的**旧库迁移**路径（源表 `playlist_songs`）
  同样把 `songs.value(2)` 直接喂给 `media_assets.title` / `playlist_items.snapshot_title`
  （都是 NOT NULL）。旧库该列可空时，`media_assets` 那条是**普通 INSERT**，会硬失败；
  `playlist_items` 那条是 `INSERT OR IGNORE`，会**静默丢行**。因为迁移是一次性的、
  且只在「旧库标题为空」时才触发，本次未改动，留待确认旧库实际数据后再定。
- 同一函数里 `playlist` 分支绑 `payload["title"].toString()` 到 `playlists.name`
  （NOT NULL）——该字段由服务端 TypeBox schema 保证存在，属契约内，未加防御。

## PLAYLIST-ONLINE-001：从歌单播放在线音乐时进程崩溃

- **记录日期**：2026-09-17
- **状态**：待诊断
- **优先级**：阻断
- **影响功能**：歌单插件、在线媒体解析、宿主播放协调、音频分析旁路
- **关联问题**：`CACHE-ONLINE-001`

### 现象

从歌单选择在线音乐进行播放时，客户端进程崩溃。用户提供的日志在
`13:57:00` 记录：

```text
进程崩溃了。
```

### 日志线索

- 在线媒体被转换为 `http://127.0.0.1:<动态端口>/<会话>/<资源>` 回环流地址。
- 回环服务返回 `206 Partial Content`、`Accept-Ranges: bytes`，本次资源总长
  `3,681,929` 字节。
- 同一个回环资源至少被打开两次：一次进入主音频输出，另一次进入 `amem` 音频分析旁路。
- 两路均完整缓冲并成功创建 MP3 解码器，说明崩溃不是发生在最初的格式识别阶段。
- 崩溃前出现两次 `http stream debug: connection failed`，随后主播放和分析旁路的解码器、
  流过滤器与 HTTP access 被连续销毁。
- 日志没有调用栈、异常码或 Qt 崩溃位置，目前无法判断是回环服务器先退出，还是会话销毁
  触发了连接失败。

### 当前判断

暂不归因。优先怀疑在线媒体会话切换或销毁期间，主播放器、音频分析旁路和回环流服务器
之间存在生命周期竞态。也需要排除歌单项目缺少完整在线媒体身份，导致错误地复用或提前
释放缓存租约。

### 后续诊断边界

1. 使用同一首在线音乐分别从音乐馆和歌单播放，建立最小差异复现。
2. 关闭音频可视化和桌宠后复现，确认分析旁路是否为必要条件。
3. 为播放会话、缓存租约、回环路由和分析会话记录同一个关联 ID。
4. 捕获 Windows 崩溃转储和调用栈，定位最后释放的 QObject、VLC player 或 HTTP socket。
5. 检查歌单切换是否在两个 VLC 实例完成关闭前销毁回环服务器或释放缓存会话。
6. 连续执行播放、下一首、暂停、返回、再次播放，验证 teardown 是否可重入。

### 验收标准

- 在线歌曲从音乐馆、歌单、最近播放和收藏入口均可稳定播放。
- 主播放器与分析旁路可同时读取同一回环资源。
- 切歌、退出页面和停止播放不会提前销毁仍在使用的缓存租约。
- 连续播放和切歌 100 次无崩溃、无悬空会话、无遗留回环端口。

## CACHE-ONLINE-001：在线音乐离线缓存未生效

- **记录日期**：2026-09-17
- **状态**：待诊断
- **优先级**：高
- **影响功能**：在线媒体缓存、离线回退、下一首预取
- **关联问题**：`PLAYLIST-ONLINE-001`

### 现象

此前实现的分片磁盘与内存缓存未表现出预期效果。在线音乐播放后，断网或离线状态下无法
可靠地从本地缓存继续播放，缓存命中状态也无法从当前界面确认。

### 日志线索

- 播放 URL 使用宿主回环流，证明缓存网关或其回环播放边界至少参与了解析。
- 回环响应包含 `Cache-Control: no-store`。这只是回环 HTTP 响应策略，不能据此判断内部
  分片是否已经写入磁盘。
- VLC 日志中的 `prefetch` 是 VLC 自身的输入预取缓冲，不等同于项目设计的持久化分片缓存。
- 本次日志没有缓存键、分片状态、磁盘路径、租约状态或命中来源，因此不能确认失败发生在
  下载、提交、索引、租约获取还是离线解析阶段。

### 当前判断

现有证据既不能证明缓存内核完全没有工作，也不能证明数据已经持久化。需要把“在线播放
通过回环网关”与“媒体分片成功落盘并能离线解析”分开验证。修复崩溃前不应贸然重写缓存
内核，因为两个问题可能共享同一个会话生命周期缺陷。

### 后续诊断边界

1. 为单首歌曲记录缓存键、期望分片数、已提交分片数、磁盘字节数和最终状态。
2. 在线完整播放后停止服务器网络，再请求同一歌曲并记录媒体解析来源。
3. 检查缓存数据库、分片文件和完整性摘要是否一致。
4. 分别验证完整命中、部分命中、应用重启、服务器不可达和缓存过期场景。
5. 验证下一首预取是否只创建一个租约，以及当前歌曲结束后是否错误清理下一首缓存。
6. 将 VLC 自身预取日志与宿主缓存事件分开显示，避免把内存预取误认为持久缓存。

### 验收标准

- 在线媒体完整缓存后，关闭服务器或断网仍可播放。
- 部分缓存可以按策略续传或明确回退，不静默丢弃已完成分片。
- 应用重启后仍能识别磁盘缓存。
- 同一媒体的音乐馆、歌单和收藏入口共享同一缓存键。
- UI 或诊断日志能够区分网络直读、内存命中、磁盘命中和离线失败。

## BUILD-001：点「换肤」必崩 —— 陈旧目标文件导致的类布局不一致（2026-09-21 结案）

### 现象

- 启动后几十秒内点击侧栏「换肤」按钮，进程立即崩溃（`0xC0000005`，Access Violation）。
- 当天 5 份转储（13:57 / 13:59 / 14:53 / 14:59 / 15:00），其中 4 份落在**同一条指令** `QtMusic+0x7ef55`。
- 栈：`QAbstractButton::clicked` → `QMetaObject::activate` → `QtMusic::qt_metacall` → `QtMusic::on_skin_clicked` → `PluginManager::pluginIdForCapability` → `QHash<QString,PluginRecord>::keys()`。
- 故障指令 `cmp byte ptr [r10],0FFh`，`r10 = 0x0000006800730061`（UTF-16 恰好拼成 "ash"），即把一个字符串数据当成指针解引用。
- 崩溃点位于 QtMusic.exe 自身代码，**换肤插件没有参与**。

### 根因

1. `on_skin_clicked` 从 `[this+0x1D8]` 取 `pluginSystem`；而 `mountPluginWidget`（同一次链接里的另一个编译单元）从 `[this+0x1E0]` 取同一个成员。
2. 11:32 往 `qtmusic.h` 中插入 `AssistantChatRuntime* assistantChatRuntime`（见 `qtmusic.cpp:514` 的创建点），其后成员整体后移 8 字节：
   `pluginSystem` `0x1D8 → 0x1E0`，`pluginWidgetHost` `0x1E0 → 0x1E8`。
3. `qtmusic_navigation.cpp.obj` 编译于 10:37，**早于该头文件改动**，而 ninja 对它的依赖记录是 **`#deps 0`**
   （`ninja -t deps` 实测），因此它**永远不会因头文件变化而重编**。
4. 于是陈旧单元把 `[this+0x1D8]` 读成 `assistantChatRuntime`，再拿这个对象当 `PluginManager` 调用
   `pluginIdForCapability`，进而把 `AssistantChatRuntime` 中的数据当成 `QHash` 解析。
5. 转储里那个「QHash 数据指针」其实是 `AssistantModelConfig::model` 的字符串数据指针：
   它指向 `.rdata` RVA `0x236980`（字面量 `"deepseek-v4.1-flash"` 的首字符），
   `+0x20` 恰好落在 `a s h \0` 上 —— 该字面量属于 `music_assistant/assistantchatruntime.h:16`。**这条链条与转储字节完全吻合。**

### 为什么会一路溜到运行时（比崩溃本身更重要）

- 构建树里有 **121 个 `.obj` 的 ninja 依赖记录为 0**（`ninja -t deps` 全部报 `#deps 0`），
  是此前为绕开沙箱限制、直接用 `cl.exe` 手工编译并写进 ninja 的 `.obj` 输出路径留下的。
- 这类对象只在自己 `.cpp` 变新时才重编，**头文件改动一律看不见**：在 IDE 里点「构建」会显示
  「无工作可做 / 构建成功」，二进制却仍是陈旧布局 —— 这是本次「重建也没用」的真实原因。
- 危害不限于崩溃：任何跨编译单元的类布局、内联函数、模板实例都可能不一致（ODR 违背），
  且症状随机、无日志线索。

### 修复

1. 删除 `CMakeFiles/QtMusic.dir/` 下 9 个 0 依赖对象（`qtmusic.cpp` / `qtmusic_navigation.cpp` /
   `qtmusic_playback.cpp` / `qtmusic_favorites.cpp` / `qtmusicshell.cpp` / `pluginmanager.cpp` /
   `hostmediaactionsadapter.cpp` 及两个 `qrc_*.obj`）后用 ninja 重编。
2. 复核：`ninja -t deps CMakeFiles/QtMusic.dir/qtmusic_navigation.cpp.obj` 由 `#deps 0` 变为 **`#deps 518`**；
   反汇编该 `.obj`，旧偏移特征 `[rcx+1D8h]` 出现 0 次、新偏移特征 `[rcx+1E0h]` 出现 1 次。
3. 重新链接验证副本通过，`on_skin_clicked` 的取址指令确实变为 `mov rcx,qword ptr [rcx+1E0h]`，其余序列不变。

### 遗留

- 仍有 **112 个 0 依赖对象**（分布在各静态库、插件与测试目标），它们同样是「头文件盲」。
  需要一次 **Clean + 全量重建** 才能让 ninja 重新接管，否则同类问题还会复发。
- 纪律：**不要用 `cl.exe` 直接写 ninja 的 `.obj` 输出路径**。不得已手工编译时，编译后必须删除该 `.obj`
  （或 touch 源文件）让 ninja 重编一次，把依赖记录补回去。
