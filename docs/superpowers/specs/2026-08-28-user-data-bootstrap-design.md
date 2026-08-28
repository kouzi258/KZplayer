# QtMusic User Data Bootstrap Design

日期：2026-08-28  
状态：已确认  
范围：执行基线阶段 1，数据目录、进程锁、备份、恢复模式与旧写路径门禁

## 1. 目的

在设计和迁移 `LibraryCore` 业务 schema 之前，先建立可靠的数据安全基础。该阶段解决：

- 安装版和便携版数据位置不一致。
- 多实例可能同时修改 SQLite 数据库。
- 旧数据库缺少迁移前备份和完整性判断。
- 迁移失败后没有明确的只读恢复模式。
- 主曲库、收藏和歌单写入分散，无法统一禁止危险写入。

该阶段不创建新的曲库业务表，不迁移或删除旧数据库，也不改变播放、缓存和 UI 主流程。

## 2. 已确认约束

- 安装版数据存放于 `QStandardPaths::AppLocalDataLocation`。
- `--portable` 或程序目录存在 `portable.flag` 时启用便携模式。
- `--portable` 的优先级高于默认安装模式。
- 便携版数据存放于 `<applicationDir>/data`。
- 自动备份保留最近 5 份，手动导出不自动删除。
- 迁移或完整性失败时保护原数据，进入只读恢复模式。
- 同一数据根同一时间只允许一个可写 QtMusic 实例。
- 当前阶段不编写 `LibraryCore` schema。
- Codex 只修改源代码并进行静态检查，编译和运行验证由用户完成。

## 3. Module 设计

### 3.1 UserDataBootstrap

`UserDataBootstrap` 是宿主启动阶段的数据安全 Module。其外部 Interface 保持为一次
准备调用：

```cpp
UserDataBootstrapResult prepare(
    const UserDataBootstrapOptions& options);
```

调用方只需要提供程序目录、进程参数和可覆盖的标准数据目录。Module 内部隐藏：

- 模式选择与目录规范化。
- 数据目录创建。
- `QLockFile` 生命周期。
- 中断文件清理。
- 旧数据库发现与路径去重。
- SQLite 完整性检查。
- 一致性快照或原始恢复包创建。
- SHA-256 清单。
- 自动备份清理。
- 运行时数据访问模式发布。

宿主必须在构造 `QtMusic` 和打开任何 SQLite 连接之前调用 `prepare()`。

### 3.2 UserDataPaths

解析后的路径由不可变值对象表达：

```cpp
struct UserDataPaths
{
    QString root;
    QString databaseDirectory;
    QString backupDirectory;
    QString exportDirectory;
    QString recoveryDirectory;
    QString lockFilePath;
    bool portable = false;
};
```

目录布局：

```text
<data-root>/
  database/
  backups/
  exports/
  recovery/
  bootstrap.lock
```

缓存继续使用现有 Media Cache 配置，不迁入用户数据库目录，也不进入数据备份。

### 3.3 UserDataRuntimeContext

准备结果在进程内发布为只读上下文：

```cpp
enum class UserDataAccessMode
{
    ReadWrite,
    ReadOnlyRecovery
};
```

调用方可以读取路径、访问模式和诊断信息，但不能在启动后修改访问模式。旧写路径通过
该上下文执行临时门禁；阶段 2 删除旧写路径后，门禁只保留在新资料库写入口。

## 4. 模式和路径解析

路径解析顺序固定为：

1. 命令行包含 `--portable`，使用便携模式。
2. 程序目录存在普通文件 `portable.flag`，使用便携模式。
3. 其他情况使用安装模式。

`portable.flag` 只作为显式开关，不解析文件内容。程序目录是否可写不参与模式判断，
避免安装位置权限变化导致数据目录静默切换。

所有路径转换为清理后的绝对路径。程序工作目录不得影响目标数据目录。

## 5. 启动数据流

```text
main()
  -> 解析 UserDataPaths
  -> 创建数据目录
  -> 获取 bootstrap.lock
  -> 清理未完成的 .part 文件
  -> 查找并去重旧数据库
  -> 对每个旧数据库执行 quick_check
  -> 创建首次迁移快照或原始恢复包
  -> 写入 SHA-256 清单
  -> 清理超额自动备份
  -> 发布 UserDataRuntimeContext
  -> 构造 QtMusic
```

锁由 `UserDataBootstrap` 持有到应用正常退出，不能在 `prepare()` 返回后释放。

## 6. 旧数据库发现

当前需要识别：

- `QtMusic.db`
- `favorites.db`
- `playlist_module.db`

发现位置：

- 当前工作目录。
- 程序目录。

候选路径通过规范绝对路径去重。同一文件被两个发现位置指向时只处理一次。
阶段 1 不改变旧数据库的运行位置。

首次迁移快照通过数据根中的清单判断，不以文件名存在与否单独判断。源文件版本发生
变化时允许创建新的自动快照。

## 7. 完整性和备份

### 7.1 正常数据库

对可打开的数据库执行 `PRAGMA quick_check`。结果为 `ok` 时，使用 SQLite
`VACUUM INTO` 创建一致性快照，确保已提交 WAL 内容进入备份。

快照先写入 `.part` 文件，关闭目标连接后再原子重命名为 `.sqlite`。备份成功前不删除
或修改源数据库。

### 7.2 损坏或无法打开的数据库

不得运行自动修复 SQL。将存在的以下文件原样复制到独立恢复目录：

- 主 `.db` 文件。
- 对应 `-wal` 文件。
- 对应 `-shm` 文件。

复制同样使用临时文件和原子重命名。任何文件复制失败都保留已完成文件并在清单中
标明失败项，不把恢复包声明为完整。

### 7.3 清单

每个备份或恢复包包含 JSON 清单：

```text
schemaVersion
createdAtUtc
sourcePath
sourceCanonicalPath
sourceFileSize
sourceLastModifiedUtc
mode: consistent_snapshot | raw_recovery_bundle
files[]: name, size, sha256, complete
quickCheckResult
```

清单不得包含服务器令牌、密码、网络 URL 或其他配置凭据。

### 7.4 保留策略

每个源数据库最多保留最近 5 个完整自动快照。清理顺序按清单时间，不依据文件系统
枚举顺序。恢复包、手动导出和不完整备份不自动删除。

## 8. 结果与错误语义

```cpp
enum class UserDataBootstrapStatus
{
    Ready,
    ReadOnlyRecovery,
    InUse,
    Fatal
};
```

- `Ready`：目录、锁和必需保护步骤完成，允许读写。
- `ReadOnlyRecovery`：完整性、备份或未来迁移步骤异常；允许启动但禁止数据库修改。
- `InUse`：同一数据根已有实例持锁；停止启动。
- `Fatal`：无法解析或创建数据根；停止启动。

结果包含 `UserDataPaths`、状态、面向用户的简短消息和结构化诊断。诊断记录阶段、源文件
和错误分类，不记录数据库内容。

## 9. 临时只读门禁

阶段 1 为以下旧写路径增加门禁：

- `Music::InsertMusicToDB()`。
- `MusicList::readFromDB()` 中删除失效文件记录的逻辑。
- `MusicList::writeToDB()`。
- `QtMusic::initSqlite()` 中默认连接和 schema 初始化。
- `FavoriteSyncService` 的收藏和待同步队列修改。
- `PlaylistStore` 的创建、重命名、封面、描述、歌曲增删和歌单删除。

只读模式中，读取、目录扫描和播放继续工作。写方法返回失败或保持无操作，并提供明确
错误文本；不得假装写入成功。

该门禁不成为新的通用数据库 Interface，也不允许旧实现增加新功能。阶段 2 切换到
`LibraryCore` 后删除重复的旧门禁代码。

## 10. 启动表现

`main()` 在构造主窗口前处理准备结果：

- `Ready`：正常启动。
- `ReadOnlyRecovery`：显示一次警告，随后以只读模式启动。
- `InUse`：显示“已有实例正在使用该数据目录”，随后退出。
- `Fatal`：显示数据目录错误和恢复位置，随后退出。

不新增复杂恢复 UI。详细恢复和导出界面属于后续阶段。

## 11. 测试设计

新增独立 Qt Test target，使用临时目录和测试 SQLite 文件，不依赖真实用户数据库。

必须覆盖：

- `--portable`、`portable.flag` 和安装模式的路径优先级。
- 工作目录变化不改变数据根。
- 数据目录创建和不可创建错误。
- 同一路径的进程锁冲突。
- 程序目录与工作目录旧数据库去重。
- 正常数据库一致性快照及 SHA-256 清单。
- WAL 数据进入一致性快照。
- 损坏数据库生成原始恢复包并返回 `ReadOnlyRecovery`。
- 快照失败不覆盖或删除源数据库。
- `.part` 文件不作为有效备份。
- 每个源数据库只保留最近 5 个完整自动快照。
- 恢复包和不完整备份不被自动清理。
- 主曲库、收藏和歌单在只读模式拒绝写入。
- 只读模式不阻止本地扫描和播放队列建立。

## 12. 非目标

- 不创建 `MediaAsset`、`LibraryEntry` 或其他 `LibraryCore` 表。
- 不迁移、移动或删除旧数据库。
- 不改变 Media Cache 存储位置。
- 不实现手动备份、恢复或导出 UI。
- 不自动修复损坏数据库。
- 不修改服务器数据库。
- 不改变播放器、插件加载器或主题运行时。

## 13. 完成标准

- 所有 SQLite 打开动作之前完成数据目录准备和加锁。
- 安装版与便携版位置稳定且可预测。
- 旧数据库在阶段 2 迁移前已有可验证保护副本。
- 损坏或备份失败不会导致原文件被覆盖。
- 只读恢复模式阻止现有已知数据库写路径。
- 阶段 1 不引入业务 schema 或长期双写。
- 设计中的测试均已加入构建，但按项目约定由用户编译和执行。
