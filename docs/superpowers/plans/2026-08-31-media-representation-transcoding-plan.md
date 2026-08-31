# Media Representation Transcoding Implementation Plan

> **For Codex:** REQUIRED SUB-SKILL: Use executing-plans to implement this plan task by task, preserving a green build at each checkpoint.

**Goal:** Add a bounded, server-owned AAC representation pipeline for trusted LAN playback, while preserving original-file playback and reusing the host playback/cache infrastructure.

**Architecture:** The Fastify server owns a deep `MediaRepresentation` module that locates source media through the existing catalog, persists artifact/job state in a separate SQLite database, invokes configurable external FFmpeg tools, publishes validated artifacts atomically, and exposes explicit prepare/content APIs. The Qt client keeps one playback coordinator and one media cache; the LAN plugin only stores the user's requested quality, while `DefaultMediaSourceResolver` resolves that request into an actual URL/profile before probing and caching.

**Tech Stack:** TypeScript, Fastify, better-sqlite3, Node child processes, Qt 6/C++20, QNetworkAccessManager, Qt Designer UI, CMake/CTest, Vitest.

---

## Task 1: Establish server source and representation domain boundaries

**Files:**
- Create: `QtMusicServerFastify/src/modules/media/catalogMediaFileLocator.ts`
- Create: `QtMusicServerFastify/src/modules/representations/representationTypes.ts`
- Create: `QtMusicServerFastify/src/modules/representations/representationProfiles.ts`
- Modify: `QtMusicServerFastify/src/modules/media/mediaStreamService.ts`
- Modify: `QtMusicServerFastify/src/core/config.ts`
- Test: `QtMusicServerFastify/tests/catalogMediaFileLocator.test.ts`
- Test: `QtMusicServerFastify/tests/representationProfiles.test.ts`

- [ ] Write failing tests for secure source lookup, source version tags, supported profiles, and invalid profile rejection.
- [ ] Extract catalog/path validation from `MediaStreamService` into `CatalogMediaFileLocator` so original streaming and representation generation share one authority.
- [ ] Define `RepresentationProfile`, `SourceMediaFile`, artifact/job states, descriptors, and prepare-result types without importing Fastify.
- [ ] Add immutable AAC-LC profiles: `high` at 256 kbps and `data-saver` at 96 kbps, each with a revision included in the artifact key.
- [ ] Extend `AppConfig` with disabled-by-default transcoding settings, FFmpeg/FFprobe paths, cache capacity, free-space floor, worker count, and retry bounds.
- [ ] Run `npm test -- catalogMediaFileLocator representationProfiles` from `QtMusicServerFastify`.
- [ ] Commit: `feat(server): define media representation domain`

## Task 2: Persist representation artifacts and jobs

**Files:**
- Create: `QtMusicServerFastify/src/modules/representations/representationRepository.ts`
- Create: `QtMusicServerFastify/src/modules/representations/sqliteRepresentationRepository.ts`
- Test: `QtMusicServerFastify/tests/sqliteRepresentationRepository.test.ts`

- [ ] Write failing repository tests for schema creation, artifact upsert, queued/running/completed/failed jobs, deduplication, startup recovery, pinning, access timestamps, and LRU candidates.
- [ ] Store representation metadata and jobs in `representations.db`, separate from the media catalog.
- [ ] Enforce one artifact/job identity for `SHA256(mediaId + sourceVersionTag + requestedProfile + profileRevision)`.
- [ ] On startup, requeue interrupted running jobs and mark database rows with missing files as stale.
- [ ] Expose only domain methods needed by the coordinator; keep SQL and migrations private to the adapter.
- [ ] Run the focused repository test.
- [ ] Commit: `feat(server): persist media representations`

## Task 3: Add bounded external transcoding and artifact publication

**Files:**
- Create: `QtMusicServerFastify/src/modules/representations/transcodeAdapter.ts`
- Create: `QtMusicServerFastify/src/modules/representations/externalFfmpegAdapter.ts`
- Create: `QtMusicServerFastify/src/modules/representations/mediaRepresentation.ts`
- Create: `QtMusicServerFastify/src/modules/representations/representationJanitor.ts`
- Test: `QtMusicServerFastify/tests/mediaRepresentation.test.ts`
- Test: `QtMusicServerFastify/tests/representationJanitor.test.ts`

- [ ] Write fake-adapter tests for prepare deduplication, bounded concurrency, success, failure/retry, source-version invalidation, and atomic publication.
- [ ] Invoke FFmpeg/FFprobe with argument arrays and `shell: false`; capture bounded diagnostics and support cancellation.
- [ ] Generate into a temporary file, probe the result, compute its SHA-256 version tag, then rename atomically into the artifact store.
- [ ] Implement a small worker queue owned by `MediaRepresentation`; do not create a second playback or client cache subsystem.
- [ ] Implement capacity/free-space janitor eviction in LRU order, protecting active, generating, and admin-pinned artifacts.
- [ ] If tools are unavailable or transcoding is disabled, return an explicit unavailable result while preserving original playback.
- [ ] Run focused module and janitor tests.
- [ ] Commit: `feat(server): generate bounded audio representations`

## Task 4: Expose explicit representation HTTP and admin APIs

**Files:**
- Create: `QtMusicServerFastify/src/modules/representations/representationRoutes.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Modify: `QtMusicServerFastify/src/main.ts`
- Modify: `QtMusicServerFastify/src/admin/adminApp.ts`
- Modify: `QtMusicServerFastify/src/admin/adminPage.ts`
- Test: `QtMusicServerFastify/tests/representationRoutes.test.ts`
- Test: `QtMusicServerFastify/tests/adminRepresentationRoutes.test.ts`

- [ ] Write failing route tests for resolve, prepare, ready content, Range/HEAD, unavailable tools, unknown media/profile, and failed jobs.
- [ ] Add `GET /media/representations/:mediaId/:profile` and `POST .../prepare`; responses must identify requested and actual profiles and provide an explicit source fallback descriptor.
- [ ] Add `HEAD/GET .../content`; serve only ready representation bytes and never silently return source bytes from this route.
- [ ] Keep existing stream/download endpoints original-only.
- [ ] Wire lifecycle startup/shutdown through `buildApp` and expose adapter injection for deterministic tests.
- [ ] Add loopback/CSRF-protected artifact listing and pin/unpin controls to the existing admin app.
- [ ] Run all server tests and `npm run build`.
- [ ] Commit: `feat(server): expose media representation api`

## Task 5: Resolve requested LAN quality into actual playback media

**Files:**
- Create: `lan_connection/ilanrepresentationclient.h`
- Create: `lan_connection/lanrepresentationclient.h`
- Create: `lan_connection/lanrepresentationclient.cpp`
- Modify: `interface/HostMediaTrack.h`
- Modify: `playbackqueueitem.h`
- Modify: `hostmediaactionsadapter.cpp`
- Modify: `mediasourceresolver.h`
- Modify: `mediasourceresolver.cpp`
- Modify: `CMakeLists.txt`
- Test: `tests/tst_lanrepresentationclient.cpp`
- Test: `tests/tst_mediasourceresolver.cpp`

- [ ] Write failing tests proving that `high`/`data-saver` requests call prepare first, ready AAC is probed/cached as the actual profile, and preparing/unavailable responses probe the original URL with its original quality.
- [ ] Add `requestedQualityProfile` beside existing actual `quality`; never overload source-format metadata.
- [ ] Implement a pinned-request LAN representation client using the existing LAN connection context and certificate policy.
- [ ] Make `DefaultMediaSourceResolver` resolve a representation before the existing HTTP probe; continue through the existing cache/playback path after URL/profile selection.
- [ ] Ensure request failures fall back once to the original item without recursion and expose a nonfatal quality-fallback signal.
- [ ] Keep downloads and local files untouched.
- [ ] Build and run the focused CTest targets.
- [ ] Commit: `feat(client): resolve lan playback representations`

## Task 6: Add host-owned quality preference and plugin UI

**Files:**
- Modify: `runtimeconfig.h`
- Modify: `runtimeconfig.cpp`
- Modify: `interface/ILanLibraryService.h`
- Modify: `lan_connection/lanlibraryruntime.h`
- Modify: `lan_connection/lanlibraryruntime.cpp`
- Modify: `plugins/lan_library/lanlibrarypage.ui`
- Modify: `plugins/lan_library/lanlibrarypage.h`
- Modify: `plugins/lan_library/lanlibrarypage.cpp`
- Modify: `plugins/lan_library/lanlibraryplugin.cpp`
- Modify: `main.cpp`
- Test: `tests/tst_lanlibraryruntime.cpp`
- Test: `tests/tst_lanlibrarymodel.cpp`

- [ ] Write failing tests for default `original`, validation, snapshot propagation, host-track requested profile, and persistence callback behavior.
- [ ] Store the preference in host runtime configuration under `[Lan] PreferredQualityProfile`; accepted values are `original`, `high`, and `data-saver`.
- [ ] Extend the LAN service snapshot and setter without giving the plugin ownership of playback or cache objects.
- [ ] Add a Designer-controlled quality selector to the LAN library page and bind it to the service.
- [ ] Show concise fallback/status information while leaving original playback available.
- [ ] Run focused Qt tests and a Release build.
- [ ] Commit: `feat(lan): add playback quality preference`

## Task 7: Add smoke coverage, architecture guards, and deployment documentation

**Files:**
- Create: `QtMusicServerFastify/scripts/smokeTranscoding.ts`
- Modify: `QtMusicServerFastify/package.json`
- Modify: `QtMusicServerFastify/scripts/checkArchitecture.ts`
- Modify: `scripts/check_execution_baseline.cmake`
- Modify: `README.md`
- Modify: `docs/superpowers/specs/2026-08-31-media-representation-transcoding-design.md`
- Test: `tests/tst_lan_server_process.cpp`

- [ ] Add an independent smoke that creates a short source fixture, prepares AAC, waits for readiness, validates HEAD/Range/content, and verifies original fallback while preparing.
- [ ] Skip the real-tool smoke with a clear reason when FFmpeg/FFprobe are absent; keep fake-adapter tests mandatory.
- [ ] Add architecture guards preventing plugins from constructing playback coordinators, media caches, or FFmpeg adapters.
- [ ] Document server environment variables, profile behavior, cache maintenance, LAN client configuration, fallback semantics, and operational troubleshooting.
- [ ] Update the execution baseline with the implemented module boundaries and deferred items.
- [ ] Run the complete server test/build/smoke matrix and all Qt CTests.
- [ ] Commit: `docs: operationalize media transcoding`

## Task 8: Final verification and phase checkpoint

**Files:**
- Modify only files required by verification findings.

- [ ] Run `npm test`, `npm run build`, `npm run check:architecture`, `npm run smoke:lan`, and `npm run smoke:transcoding` in `QtMusicServerFastify`.
- [ ] Configure and build the Qt Release tree, then run `ctest --output-on-failure`.
- [ ] Inspect `git diff --check`, `git status --short`, and the commit sequence.
- [ ] Record any environment-only skips and residual risks in the final report.
- [ ] Commit any verification fixes as `fix: stabilize media representation slice`.

