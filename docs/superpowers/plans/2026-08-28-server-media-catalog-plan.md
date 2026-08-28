# Server Media Catalog Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the server's full-store media index with a recursive, revisioned SQLite media catalog while preserving the current HTTP streaming contract.

**Architecture:** A deep `MediaCatalog` Module hides scanning, refresh coalescing, revision rules and path safety. A `MediaCatalogRepository` Seam separates those rules from a `better-sqlite3` Adapter; Fastify routes and relationship modules consume only `MediaCatalog`.

**Tech Stack:** Fastify 5, TypeScript 5.8, Node.js 22, better-sqlite3, node:test.

**Spec:** `docs/superpowers/specs/2026-08-28-server-media-catalog-design.md`

## Global Constraints

- Keep existing HEAD, GET, Range and response-envelope compatibility.
- Do not add discovery, authentication, TLS pairing or transcoding.
- A failed scan must never turn the current catalog into an empty directory.
- Only changed successful scans increment revision.
- MySQL/JSON user-profile data must not be migrated or deleted.

---

### Task 1: Catalog Interface and SQLite Adapter

**Files:**
- Create: `QtMusicServerFastify/src/catalog/catalogTypes.ts`
- Create: `QtMusicServerFastify/src/catalog/mediaCatalogRepository.ts`
- Create: `QtMusicServerFastify/src/catalog/sqlite/sqliteMediaCatalogRepository.ts`
- Test: `QtMusicServerFastify/tests/mediaCatalogRepository.test.ts`

**Interfaces:**
- Produces: `MediaCatalogRepository.initialize()`, `reconcile(observations)`, `snapshot()`, `search()`, `changesSince()`, `findById()`, and `findMany()`.

- [x] Define catalog track, observation, change, snapshot and reconcile result types.
- [x] Add SQLite schema version, WAL setup and transaction-owned revision generation.
- [x] Add repository tests for first scan, unchanged scan, update, remove tombstone and ordered changes.
- [x] Run the repository test and typecheck.

### Task 2: Recursive Scanner and Deep Catalog Module

**Files:**
- Create: `QtMusicServerFastify/src/catalog/mediaCatalogScanner.ts`
- Create: `QtMusicServerFastify/src/catalog/mediaCatalog.ts`
- Test: `QtMusicServerFastify/tests/mediaCatalogScanner.test.ts`

**Interfaces:**
- Consumes: `MediaCatalogRepository` from Task 1.
- Produces: `MediaCatalog` Interface used by server modules.

- [x] Implement recursive extension-filtered traversal with normalized relative paths.
- [x] Derive stable media ID and version tag without reading complete files.
- [x] Coalesce concurrent refresh requests and enforce the rescan interval.
- [x] Prove nested discovery and scan-failure preservation with temporary-directory tests.

### Task 3: Server Lifecycle and Catalog HTTP Interface

**Files:**
- Modify: `QtMusicServerFastify/src/core/config.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Create: `QtMusicServerFastify/src/modules/catalog/catalogRoutes.ts`
- Modify: `QtMusicServerFastify/.env.example`

**Interfaces:**
- Consumes: `MediaCatalog` from Task 2.
- Produces: `app.qt.catalog`, `/catalog/snapshot`, and `/catalog/changes`.

- [x] Add catalog DB and rescan interval configuration.
- [x] Initialize and reconcile catalog before route registration.
- [x] Add bounded snapshot and changes schemas.
- [x] Close catalog through the Fastify lifecycle.

### Task 4: Media and Streaming Migration

**Files:**
- Replace: `QtMusicServerFastify/src/modules/media/mediaService.ts`
- Modify: `QtMusicServerFastify/src/modules/media/mediaStreamService.ts`
- Modify: `QtMusicServerFastify/src/modules/media/mediaRoutes.ts`
- Test: `QtMusicServerFastify/tests/mediaRoutes.test.ts`

**Interfaces:**
- Consumes: `app.qt.catalog` and existing `parseByteRange()`.
- Produces: backward-compatible media payloads plus stable version metadata.

- [x] Remove `syncMusicDir()` and every media-path call to the full Store.
- [x] Resolve stream descriptors from catalog relative paths with root-escape checks.
- [x] Return 409 when current stat differs from catalog version.
- [x] Verify HEAD, full GET, single Range and invalid Range through Fastify injection.

### Task 5: Relationship Modules and Compatibility Cleanup

**Files:**
- Modify: `QtMusicServerFastify/src/modules/tags/tagService.ts`
- Modify: `QtMusicServerFastify/src/modules/tags/tagRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/themes/themeService.ts`
- Modify: `QtMusicServerFastify/src/modules/themes/themeRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/playlists/playlistService.ts`
- Modify: `QtMusicServerFastify/src/modules/playlists/playlistRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/ws/wsRoutes.ts`

**Interfaces:**
- Consumes: `MediaCatalog.findById()` and `findMany()`.
- Produces: existing tag/theme/playlist HTTP and WebSocket behavior without `Store.music()`.

- [x] Resolve linked IDs through catalog while preserving stored relationships.
- [x] Validate tag and playlist additions against catalog.
- [x] Remove normal media reads and writes from the full Store.
- [x] Add a static guard against reintroducing `store.music()` in media modules.

### Task 6: Build, Documentation and Phase Gate

**Files:**
- Modify: `QtMusicServerFastify/package.json`
- Modify: `QtMusicServerFastify/README.md`
- Modify: `QtMusicServerFastify/docs/architecture.md`
- Modify: `docs/execution-baseline.md`

**Interfaces:**
- Produces: repeatable catalog tests, build commands and phase-four acceptance notes.

- [x] Install and lock `better-sqlite3` plus its TypeScript declarations.
- [x] Run catalog tests, Range tests, typecheck and production build.
- [x] Start the server with JSON user storage and inject a smoke request.
- [x] Record source completion and remaining black-box gates without claiming full acceptance.

## Implementation Result

- 2026-08-28: all source tasks completed.
- Automated result: 9 tests passed, TypeScript typecheck passed, production build passed,
  and the catalog architecture guard passed.
- Process smoke result: `/health` returned `alive`; an empty catalog returned revision 0.
- Deferred by user: large-library performance, cross-device networking, failure injection,
  and full client/server black-box acceptance.
