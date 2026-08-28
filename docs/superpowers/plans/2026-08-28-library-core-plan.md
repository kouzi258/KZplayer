# LibraryCore Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the normal local-library path with a versioned, stable-identity `LibraryCore` and background root reconciliation while preserving a read-only legacy recovery path.

**Architecture:** A deep `LibraryCore` Module owns schema, migration, identity, reconciliation, favorites, and history behind one Interface. A projection Adapter preserves existing `MusicList` UI callers, while `LibraryScanController` runs the same reconciliation implementation on one worker thread.

**Tech Stack:** C++17, Qt 6 Core/Sql/Test, SQLite WAL and foreign keys, QThread, CMake/CTest.

**Spec:** `docs/superpowers/specs/2026-08-28-library-core-design.md`

## Global Constraints

- Do not run compilation or tests; the user performs runtime verification.
- Do not modify playback backend, Media Cache, plugin loader, server, or UI layout.
- Never modify or delete a legacy database during migration.
- Normal mode has one library write path; legacy code is read-only recovery only.
- Playlist plugin remains the only playlist writer until phase 3.
- Do not create commits automatically in the repository without a baseline commit.

---

### Task 1: Library value model and SQLite Module

**Files:**
- Create: `library_core/librarytypes.h`
- Create: `library_core/librarycore.h`
- Create: `library_core/librarycore.cpp`
- Modify: `CMakeLists.txt`
- Test: `tests/library_core/tst_librarycore.cpp`

**Interfaces:**
- Produces the exact `LibraryCore` Interface from the design, `LibraryTrack`, `LibraryRootSpec`, `LibraryPlaybackRecord`, and result types.

- [x] Define schema v1 and value types.
- [x] Implement per-call thread-local SQLite connections with foreign keys, WAL, and busy timeout.
- [x] Implement deterministic sampled fingerprints and stable asset IDs.
- [x] Implement root registration and transactional reconciliation.
- [x] Implement Local/Favorites/Recent projections, favorite mutation, and history mutation.
- [x] Add schema, identity, move, offline, ignore, and projection tests.

### Task 2: Atomic legacy migration

**Files:**
- Modify: `library_core/librarycore.cpp`
- Modify: `tests/library_core/tst_librarycore.cpp`

**Interfaces:**
- Consumes `LibraryOpenOptions.legacyDatabasePaths`.
- Produces migration journal entry `legacy_music_info_v1` only after a successful transaction.

- [x] Discover a readable `MusicInfo` table without changing the source.
- [x] Import local entries, favorite markers, and history snapshots.
- [x] Keep missing paths offline with deterministic legacy identities.
- [x] Make migration idempotent and rollback on any failed statement.
- [x] Add migration success, idempotence, and source-preservation tests.

### Task 3: Projection and background scan Adapters

**Files:**
- Create: `library_core/libraryprojectionadapter.h`
- Create: `library_core/libraryprojectionadapter.cpp`
- Create: `library_core/libraryscancontroller.h`
- Create: `library_core/libraryscancontroller.cpp`
- Modify: `music.h`
- Modify: `music.cpp`
- Modify: `playbackqueue.h`
- Modify: `playbackqueuemapper.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- `LibraryProjectionAdapter::toMusicList(const QList<LibraryTrack>&)` maps stable IDs into existing DTOs.
- `LibraryScanController::requestFullScan()` coalesces requests and emits `scanFinished`/`scanFailed`.

- [x] Add `libraryEntryId` to `Music` and `PlaybackQueueItem`.
- [x] Implement the projection Adapter.
- [x] Run root reconciliation on one interruptible worker thread.
- [x] Ensure controller destruction interrupts and joins the worker.

### Task 4: Startup and host cutover

**Files:**
- Modify: `main.cpp`
- Modify: `qtmusic.h`
- Modify: `qtmusic.cpp`
- Modify: `qtmusic_library.cpp`
- Modify: `qtmusic_import.cpp`
- Modify: `qtmusic_favorites.cpp`
- Modify: `qtmusic_playback.cpp`
- Modify: `qtmusic_navigation.cpp`

**Interfaces:**
- `QtMusic(LibraryCore* libraryCore, QWidget* parent = nullptr)` consumes a ready Module or `nullptr` for legacy recovery.

- [x] Open `library.db` after `UserDataBootstrap` and before constructing `QtMusic`.
- [x] Register managed/reference roots and legacy database candidates.
- [x] Enter read-only legacy recovery when `LibraryCore::open()` fails.
- [x] Load Local/Favorites/Recent from projections in normal mode.
- [x] Route imports to background reconciliation.
- [x] Route local favorites and playback history to `LibraryCore`.
- [x] Prevent normal shutdown from writing `MusicInfo`.

### Task 5: Architecture guardrails and phase status

**Files:**
- Modify: `scripts/check_execution_baseline.cmake`
- Modify: `docs/execution-baseline.md`
- Modify: `docs/superpowers/plans/2026-08-28-library-core-plan.md`

**Interfaces:**
- Static checks enforce one `LibraryCore`, startup order, background scan ownership, and no normal `MusicInfo` call sites.

- [x] Register library tests in CMake.
- [x] Extend the execution-baseline checker.
- [x] Perform declaration/definition, target ownership, placeholder, and call-site static inspection.
- [x] Mark phase 2 source implementation complete and phase 3 pending user validation.
