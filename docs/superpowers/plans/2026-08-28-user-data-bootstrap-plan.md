# User Data Bootstrap Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a host-owned startup Module that resolves the user-data root, holds a single-writer lock, snapshots legacy SQLite databases, enters read-only recovery mode on unsafe conditions, and gates existing write paths.

**Architecture:** `UserDataBootstrap` owns path resolution, the process-lifetime `QLockFile`, legacy database discovery, integrity checks, snapshots, recovery bundles, manifests, and retention. It publishes only immutable paths and an access mode through `UserDataRuntimeContext`; existing database writers consume that narrow Interface without learning backup or lock details.

**Tech Stack:** C++17, Qt 6 Core, Qt 6 Sql, Qt Test, SQLite `PRAGMA quick_check`, SQLite `VACUUM INTO`, CMake/CTest.

**Spec:** `docs/superpowers/specs/2026-08-28-user-data-bootstrap-design.md`

## Global Constraints

- Installed mode uses `QStandardPaths::AppLocalDataLocation`.
- Portable mode is enabled only by `--portable` or `<applicationDir>/portable.flag` and stores data under `<applicationDir>/data`.
- Keep the newest 5 complete automatic snapshots per source database.
- Never repair, move, delete, or overwrite a legacy source database in this phase.
- `ReadOnlyRecovery` permits startup and reads but blocks legacy database mutations.
- Do not add `LibraryCore` schema, cache ownership, playback behavior, networking, or UI redesign.
- The bootstrap must run before construction of `QtMusic` or any application database owner.
- Codex edits and performs static checks only; the user compiles and runs tests.
- Do not create commits automatically because the newly initialized repository has no baseline commit.

---

### Task 1: User-data value types and runtime access mode

**Files:**
- Create: `user_data/userdatatypes.h`
- Create: `user_data/userdataruntimecontext.h`
- Create: `user_data/userdataruntimecontext.cpp`
- Test: `tests/user_data/tst_userdataruntimecontext.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: Qt Core application properties and value types.
- Produces: `UserDataPaths`, `UserDataBootstrapOptions`, `UserDataBootstrapResult`, `UserDataRuntimeContext::install(const UserDataPaths&, UserDataAccessMode)`, `UserDataRuntimeContext::accessMode()`, `UserDataRuntimeContext::paths()`, and `UserDataRuntimeContext::canWrite(QString*)`.

- [x] **Step 1: Define the bootstrap contract**

```cpp
enum class UserDataAccessMode { ReadWrite, ReadOnlyRecovery };
enum class UserDataBootstrapStatus { Ready, ReadOnlyRecovery, InUse, Fatal };

struct UserDataPaths {
    QString root;
    QString databaseDirectory;
    QString backupDirectory;
    QString exportDirectory;
    QString recoveryDirectory;
    QString lockFilePath;
    bool portable = false;
};

struct UserDataDiagnostic {
    QString stage;
    QString sourcePath;
    QString category;
    QString message;
};

struct UserDataBootstrapOptions {
    QString applicationDirectory;
    QString workingDirectory;
    QStringList arguments;
    QString standardDataRoot;
};

struct UserDataBootstrapResult {
    UserDataBootstrapStatus status = UserDataBootstrapStatus::Fatal;
    UserDataPaths paths;
    QString message;
    QList<UserDataDiagnostic> diagnostics;
    bool mayStart() const;
};
```

- [x] **Step 2: Implement the narrow process runtime Interface**

Use `QCoreApplication` properties named `qtMusic.userData.*` so tests can isolate state without exposing bootstrap internals. `canWrite()` returns false and sets the exact error `数据库处于只读恢复模式` in recovery mode.

```cpp
class UserDataRuntimeContext final {
public:
    static void install(const UserDataPaths& paths, UserDataAccessMode mode);
    static UserDataAccessMode accessMode();
    static UserDataPaths paths();
    static bool canWrite(QString* errorMessage = nullptr);
};
```

- [x] **Step 3: Register a reusable static library**

Add `QtMusicUserDataCore`, link it publicly to `Qt::Core` and `Qt::Sql`, export the repository root include directory, and link it privately into `QtMusic` and `QtMusicPlaylistPlugin`.

- [x] **Step 4: Add a runtime-context test target**

Verify that installing `ReadWrite` allows writes, installing `ReadOnlyRecovery` blocks writes with the exact message, and paths round-trip unchanged.

Expected user command:

```powershell
ctest --test-dir build -R QtMusicUserDataRuntimeContextTest --output-on-failure
```

### Task 2: Path resolution, directory preparation, and process lock

**Files:**
- Create: `user_data/userdatabootstrap.h`
- Create: `user_data/userdatabootstrap.cpp`
- Test: `tests/user_data/tst_userdatabootstrap.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: the Task 1 value types.
- Produces: `UserDataBootstrapResult UserDataBootstrap::prepare(const UserDataBootstrapOptions&)`; the `UserDataBootstrap` object owns the acquired `QLockFile` until destruction.

- [x] **Step 1: Test path precedence**

Cover installed mode, explicit `--portable`, `portable.flag`, and precedence when both the standard root and portable flag exist. Assert the exact directory layout from the spec.

- [x] **Step 2: Implement deterministic path resolution**

Normalize every path with `QDir::cleanPath` and `QFileInfo::absoluteFilePath`. Resolve portable mode only from explicit signals:

```cpp
const bool portable = options.arguments.contains(QStringLiteral("--portable"))
    || QFileInfo(QDir(options.applicationDirectory)
                     .filePath(QStringLiteral("portable.flag"))).isFile();
```

- [x] **Step 3: Prepare controlled directories and remove interrupted files**

Create `database`, `backups`, `exports`, and `recovery`. Recursively inspect only `backups` and `recovery`; remove files whose suffix is exactly `.part`. A directory or cleanup failure returns `Fatal` with a structured diagnostic.

- [x] **Step 4: Acquire and retain the single-writer lock**

Construct `QLockFile` at `<data-root>/bootstrap.lock`, use a 30-second stale-lock timeout, and call `tryLock(0)`. Return `InUse` without touching databases when acquisition fails. Store the lock in `std::unique_ptr<QLockFile> m_lockFile`; clean interrupted files only after this lock is held.

- [x] **Step 5: Test lock contention and interrupted-file cleanup**

Use two bootstrap instances against one temporary data root. The first returns `Ready`; the second returns `InUse`. Confirm `.part` files under controlled directories are removed and unrelated files survive.

### Task 3: Legacy discovery, integrity checks, snapshots, and recovery bundles

**Files:**
- Modify: `user_data/userdatabootstrap.cpp`
- Test: `tests/user_data/tst_userdatabootstrap.cpp`

**Interfaces:**
- Consumes: the prepared directories and held lock from Task 2.
- Produces: complete consistent backup directories under `backups`, raw forensic bundles under `recovery`, SHA-256 manifests, and `Ready` or `ReadOnlyRecovery` status.

- [x] **Step 1: Test discovery and canonical deduplication**

Create `QtMusic.db`, `favorites.db`, and `playlist_module.db` across temporary application and working directories. Assert that the same canonical file is processed once and unrelated `.db` files are ignored.

- [x] **Step 2: Implement the fixed legacy source registry**

Use exactly these names:

```cpp
const QStringList legacyDatabaseNames = {
    QStringLiteral("QtMusic.db"),
    QStringLiteral("favorites.db"),
    QStringLiteral("playlist_module.db")
};
```

Canonicalize existing files and deduplicate with case-insensitive keys on Windows.

- [x] **Step 3: Test and implement healthy-database snapshots**

Open each source through a unique `QSQLITE` connection, execute `PRAGMA quick_check`, require every returned row to equal `ok`, then run `VACUUM INTO` targeting a `.part` file. Close and remove the connection before atomically renaming to `snapshot.sqlite`.

- [x] **Step 4: Write an atomic manifest with content hashes**

Write `manifest.json.part`, flush and close it, then rename it to `manifest.json`. Include `schemaVersion`, `createdAtUtc`, `sourcePath`, `sourceCanonicalPath`, `sourceFileSize`, `sourceLastModifiedUtc`, `mode`, `quickCheckResult`, complete flag, and file entries containing name, size, SHA-256, and complete.

- [x] **Step 5: Test and implement damaged-source recovery bundles**

When open or `quick_check` fails, copy the source plus existing `-wal` and `-shm` sidecars into a unique recovery directory using `.part` files and atomic renames. Preserve partial evidence, mark incomplete files in the manifest, append diagnostics, and return `ReadOnlyRecovery`.

- [x] **Step 6: Avoid duplicate snapshots and enforce retention**

Treat canonical source path, size, and mtime as the source fingerprint. Skip snapshot creation when a complete matching manifest exists. For each source, order complete automatic snapshots by manifest UTC time and delete only controlled snapshot directories beyond the newest 5.

- [x] **Step 7: Test duplicate suppression and five-snapshot retention**

Modify a valid temporary SQLite database between prepares to create six fingerprints. Assert only five complete snapshots remain and recovery/manual-export directories are untouched.

Expected user command:

```powershell
ctest --test-dir build -R QtMusicUserDataBootstrapTest --output-on-failure
```

### Task 4: Host startup integration

**Files:**
- Modify: `main.cpp`

**Interfaces:**
- Consumes: `UserDataBootstrap::prepare(...)` and `UserDataRuntimeContext::install(...)`.
- Produces: startup ordering that guarantees the bootstrap and lock precede `QtMusic` construction and live through `QApplication::exec()`.

- [x] **Step 1: Prepare data after single-instance admission and before `QtMusic`**

Build options from `QCoreApplication::applicationDirPath()`, `QDir::currentPath()`, `QCoreApplication::arguments()`, and `QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)`. Keep `UserDataBootstrap bootstrap;` in `main()` scope.

- [x] **Step 2: Map startup statuses to host behavior**

For `InUse` and `Fatal`, show one critical message and return nonzero. For `ReadOnlyRecovery`, install read-only access and show one warning before constructing `QtMusic`. For `Ready`, install read-write access without a dialog.

- [x] **Step 3: Preserve current startup responsibilities**

Do not reorder runtime config, theme initialization, VLC plugin path resolution, logger setup, or the existing `QSharedMemory` application-instance guard beyond inserting bootstrap after the guard succeeds.

### Task 5: Gate every legacy database mutation

**Files:**
- Modify: `music.cpp`
- Modify: `musiclist.cpp`
- Modify: `qtmusic_library.cpp`
- Modify: `favoritesyncservice.h`
- Modify: `favoritesyncservice.cpp`
- Modify: `playlist_module/playliststore.h`
- Modify: `playlist_module/playliststore.cpp`
- Test: `tests/user_data/tst_userdatawritegate.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `UserDataRuntimeContext::canWrite(QString*)`.
- Produces: a single read-only policy applied before legacy SQL mutations; `FavoriteSyncService::lastError() const` exposes rejected writes and existing `PlaylistStore::lastError() const` reports the same condition.

- [x] **Step 1: Add direct write-gate tests**

Verify `canWrite()` in both modes and verify playlist mutators return false before SQL execution when recovery mode is installed.

- [x] **Step 2: Gate the main music database**

Return immediately from `Music::InsertMusicToDB()` and `MusicList::writeToDB()` when writes are forbidden. In `MusicList::readFromDB()`, continue omitting missing local files from the in-memory list but execute `DELETE FROM MusicInfo` only when writes are allowed. Open the default connection read-only and skip schema creation in `QtMusic::initSqlite()` during recovery mode.

- [x] **Step 3: Gate favorites and expose rejection details**

Add `QString lastError() const` and `mutable QString m_lastError`. `recordFavorite()` and `markSynchronized()` must check the runtime context before transactions or queries and preserve the recovery-mode error for callers.

- [x] **Step 4: Gate playlist mutations through one private helper**

Add `bool ensureWritable() const`; call it at the start of `initSchema`, `createPlaylist`, `renamePlaylist`, description/cover updates, deletion, add-song, and remove-song. Reads and `open()` remain available.

- [x] **Step 5: Link write-gate tests to the shared runtime Module**

The test links `Qt::Core`, `Qt::Sql`, `Qt::Test`, and `QtMusicUserDataCore`, and includes `playlist_module/playliststore.cpp` so it exercises the real Adapter.

### Task 6: Static guardrails and baseline status

**Files:**
- Modify: `scripts/check_execution_baseline.cmake`
- Modify: `docs/execution-baseline.md`
- Modify: `docs/superpowers/plans/2026-08-28-user-data-bootstrap-plan.md`

**Interfaces:**
- Consumes: the completed Phase 1 source tree.
- Produces: static checks that make startup ordering and legacy write gates visible in review.

- [x] **Step 1: Extend the static architecture check**

Require `main.cpp` to construct `UserDataBootstrap` before `QtMusic w;`, require every known legacy writer to reference `UserDataRuntimeContext`, and require both app and playlist plugin to link `QtMusicUserDataCore`.

- [x] **Step 2: Record phase completion**

Mark all plan checkboxes complete and update `docs/execution-baseline.md` so Phase 1 is complete and Phase 2 (`LibraryCore` schema and stable identity) is the next stage.

- [x] **Step 3: Perform non-executing verification**

Inspect CMake target ownership, include paths, method declarations/definitions, JSON construction, SQL connection cleanup, and the absence of placeholders. Do not invoke CMake, Ninja, the application, or tests.
