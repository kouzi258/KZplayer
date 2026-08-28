# Execution Baseline Phase 0 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Freeze the legacy expansion paths, keep postponed network plugins disabled by default, and add a static architecture guard that detects accidental duplicate foundations.

**Architecture:** Phase 0 does not add runtime Modules. A CMake script inspects source and plugin metadata at test time, enforcing the accepted execution baseline without entering playback, cache, or GUI code. Existing implementations remain available for migration but are explicitly frozen.

**Tech Stack:** CMake 3.19 script mode, CTest, Qt plugin JSON metadata, Markdown

**Spec:** `docs/execution-baseline.md`

## Global Constraints

- Do not compile or run application tests; verification is static inspection only.
- Do not change playback, cache, UI, database schemas, or plugin loader behavior.
- Online music, upload, and mailbox plugins remain installed but disabled by default.
- The architecture guard must run on Windows and remain usable by other CMake-supported hosts.
- The guard must ignore generated build output and test fakes.

---

### Task 1: Disable postponed network plugins by default

**Files:**
- Modify: `plugins/online_music/onlinemusicplugin.json`
- Inspect: `plugins/upload/uploadplugin.json`
- Inspect: `plugins/mailbox/mailboxplugin.json`

**Interfaces:**
- Consumes: `PluginMetadata.defaultEnabled`
- Produces: disabled-by-default metadata for all postponed network plugins

- [x] **Step 1: Confirm the three plugin IDs and current activation defaults**

Read each JSON file and verify the IDs are `qt_music.online_music`, `qt_music.upload`, and `qt_music.mailbox`.

- [x] **Step 2: Set online music to disabled by default**

Change only `defaultEnabled` in `onlinemusicplugin.json` from `true` to `false`.

- [x] **Step 3: Statically validate all JSON files**

Use PowerShell `ConvertFrom-Json` and verify each `defaultEnabled` value is false.

### Task 2: Add the architecture baseline guard

**Files:**
- Create: `scripts/check_execution_baseline.cmake`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: repository root through `QTMUSIC_SOURCE_DIR`
- Produces: CTest test `QtMusicExecutionBaselineCheck`

- [x] **Step 1: Write the guard script**

The script must fail when:

- A postponed network plugin has `defaultEnabled` other than false.
- Production C++ creates more than one `PlaybackCoordinator`.
- Production C++ creates `MediaCacheGateway` outside `playbackcoordinatorruntime.cpp`.
- Legacy SQL DDL appears outside the current frozen persistence files.
- Server SQL DDL appears outside `QtMusicServerFastify/src/storage/mysql/schema.ts`.

- [x] **Step 2: Register the guard with CTest**

Inside `if(BUILD_TESTING)`, add a CTest entry invoking CMake script mode with the repository root.

- [x] **Step 3: Statically inspect CMake syntax and expected paths**

Confirm all referenced files exist and the test registration is independent of `Qt6::Test`.

### Task 3: Record phase completion

**Files:**
- Modify: `docs/execution-baseline.md`
- Modify: `docs/superpowers/plans/2026-08-28-execution-baseline-phase-0-plan.md`

**Interfaces:**
- Consumes: completed Phase 0 changes
- Produces: authoritative phase status and next-stage gate

- [x] **Step 1: Add execution status to the baseline**

Record Phase 0 as complete and Phase 1 as next. State that Phase 1 requires its own approved data-safety design before schema code is written.

- [x] **Step 2: Mark completed plan items**

Change every completed checkbox in this plan to `[x]`.

- [x] **Step 3: Perform static residual checks**

Search for postponed plugin defaults, guard registration, duplicate production constructors, and SQL DDL locations. Do not compile or execute tests.
