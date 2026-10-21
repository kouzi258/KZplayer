# Administrator Upload Moderation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Do not dispatch subagents. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Restore and modernize the complete upload, administrator review, mailbox-result, online browse, playback, and download workflow without exposing credentials to plugins.

**Architecture:** Fastify owns streamed intake, quarantine, durable moderation state, publication, deletion, and notifications behind one upload-moderation seam. Qt host runtimes own authenticated transport and expose typed semantic capabilities to the upload, administrator, and mailbox plugins. Approved files enter the existing `MediaCatalog`; compatibility routes delegate to the same implementation.

**Tech Stack:** Qt 6 Widgets/Network/Test, C++17, Fastify, TypeScript, MySQL/JSON compatibility storage, Node.js streams, existing MediaCatalog and account sync modules.

**Spec:** `docs/superpowers/specs/2026-09-09-admin-upload-moderation-design.md`

## Global Constraints

- Only `owner` and `admin` account roles may review uploads.
- Rejection deletes the quarantined file before the final state and message are committed.
- Approved files use the existing music directory and media catalog; no parallel catalog is introduced.
- Plugins never receive access tokens, refresh tokens, certificate pins, or unrestricted network managers.
- Initial server defaults are 200 MiB per file and 5 accepted uploads per account per day.
- Upload bytes are streamed and never buffered as one complete client or server byte array.
- Existing `/upload` and `/inbox/pull` routes remain compatibility adapters until end-to-end acceptance passes.
- Each implementation task stops for review if it reaches 20 minutes.

---

## File Map

### Server domain and persistence

- Create `QtMusicServerFastify/src/modules/upload/uploadTypes.ts`: upload states, records, policy, and command/result types.
- Create `QtMusicServerFastify/src/modules/upload/uploadRepository.ts`: durable upload moderation interface.
- Create `QtMusicServerFastify/src/modules/upload/legacyUploadRepository.ts`: JSON-store adapter.
- Create `QtMusicServerFastify/src/modules/upload/mysqlUploadRepository.ts`: focused MySQL adapter.
- Create `QtMusicServerFastify/src/modules/upload/uploadIntakeService.ts`: streamed quarantine intake and server quota enforcement.
- Create `QtMusicServerFastify/src/modules/upload/uploadModerationService.ts`: preview grants, approval, rejection, and recovery.
- Modify `QtMusicServerFastify/src/storage/mysql/schema.ts`: additive moderation columns, operation log, and indexes.
- Modify `QtMusicServerFastify/src/core/config.ts`: configurable upload limits and allowed extensions.
- Modify `QtMusicServerFastify/src/serverContext.ts` and `QtMusicServerFastify/src/app.ts`: construct and expose one moderation module.
- Modify `QtMusicServerFastify/src/modules/upload/uploadRoutes.ts`: authenticated streamed intake and compatibility response.
- Modify `QtMusicServerFastify/src/modules/admin/adminRoutes.ts`: administrator review routes and capability advertisement.
- Reuse `QtMusicServerFastify/src/modules/inbox/inboxService.ts`: private submission and final-result messages.

### Qt host capabilities and plugins

- Create `interface/IMusicUploadService.h`: token-free upload DTOs and semantic commands.
- Create `account_sync/musicuploadruntime.h` and `account_sync/musicuploadruntime.cpp`: authenticated streaming upload adapter.
- Modify `interface/IServerAdministrationService.h`: review DTOs and semantic review commands.
- Modify `account_sync/serveradministrationruntime.h/.cpp`: list, preview, approve, reject, and retry requests.
- Modify `qtmusic.h/.cpp`, `pluginmanager.cpp`, and `interface/PluginCapabilities.h`: register upload and administration capabilities.
- Modify `plugins/upload/uploadplugin.*` and `plugins/upload/uploadmodulepage.*`: presentation-only upload UI.
- Modify `plugins/admin/adminplugin.*` and `plugins/admin/adminpage.*`: administrator review UI.
- Modify `interface/IUserDataSyncService.h` and `interface/AccountSyncTypes.h`: unread inbox projection.
- Modify `plugins/mailbox/mailboxplugin.*` and `plugins/mailbox/mailboxmodulepage.*`: projection-backed mailbox UI.
- Modify `qtmusicshell.h/.cpp` and theme JSON/QSS: global unread red indicator.
- Modify `CMakeLists.txt`: sources and focused test targets.

### Verification and documentation

- Create `QtMusicServerFastify/tests/uploadModerationRepository.test.ts`.
- Create `QtMusicServerFastify/tests/uploadIntake.test.ts`.
- Create `QtMusicServerFastify/tests/uploadModerationRoutes.test.ts`.
- Create `QtMusicServerFastify/tests/uploadPublicationE2E.test.ts`.
- Create `tests/plugin_runtime/tst_musicuploadruntime.cpp`.
- Extend `tests/plugin_runtime/tst_adminplugin.cpp`.
- Create `tests/plugin_runtime/tst_mailboxprojection.cpp`.
- Modify `README.md`, `config.example.ini`, and `QtMusicServerFastify/deployment/README.md`.

---

### Task 1: Durable Upload Moderation Repository

**Files:**
- Create: `QtMusicServerFastify/src/modules/upload/uploadTypes.ts`
- Create: `QtMusicServerFastify/src/modules/upload/uploadRepository.ts`
- Create: `QtMusicServerFastify/src/modules/upload/legacyUploadRepository.ts`
- Create: `QtMusicServerFastify/src/modules/upload/mysqlUploadRepository.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/schema.ts`
- Test: `QtMusicServerFastify/tests/uploadModerationRepository.test.ts`

**Interfaces:**
- Consumes: existing `Store.update()` and MySQL connection pool.
- Produces: `UploadRepository.create()`, `listPending()`, `findById()`, `reserveTransition()`, `completeTransition()`, `countAcceptedSince()`, and `operationResult()`.

- [x] **Step 1: Write repository contract tests**

Define a shared suite that runs against `LegacyUploadRepository` and the fake MySQL executor. Assert creation, account/day counting, ordered pending rows, compare-and-set transitions, and operation-ID replay:

```ts
const created = await repository.create({
  uploadId: 'upl_1', userId: 'user_1', username: 'alice',
  originalName: 'song.mp3', storedName: 'upl_1.part', size: 1024,
  status: 'pending_review', createdAt: '2026-09-09T00:00:00.000Z'
});
assert.equal(created.status, 'pending_review');
assert.equal(await repository.countAcceptedSince('user_1', '2026-09-09T00:00:00.000Z'), 1);
assert.equal(await repository.reserveTransition('upl_1', 'op_1', 'pending_review', 'publishing'), true);
assert.equal(await repository.reserveTransition('upl_1', 'op_2', 'pending_review', 'rejecting'), false);
```

- [x] **Step 2: Run the repository test and confirm failure**

Run: `pnpm exec tsx --test tests/uploadModerationRepository.test.ts`

Expected: failure because the repository modules do not exist.

- [x] **Step 3: Add explicit states and repository interface**

```ts
export type UploadState =
  | 'receiving' | 'pending_review' | 'upload_failed'
  | 'publishing' | 'approved' | 'publishing_failed'
  | 'rejecting' | 'rejected' | 'rejecting_failed';

export interface UploadRepository {
  create(record: UploadRecord): Promise<UploadRecord>;
  findById(uploadId: string): Promise<UploadRecord | null>;
  listPending(limit: number, offset: number): Promise<UploadRecord[]>;
  countAcceptedSince(userId: string, sinceIso: string): Promise<number>;
  reserveTransition(uploadId: string, operationId: string,
    from: UploadState, to: UploadState): Promise<boolean>;
  completeTransition(uploadId: string, operationId: string,
    state: UploadState, detail: string, completedAt: string): Promise<void>;
  operationResult(operationId: string): Promise<UploadOperationResult | null>;
}
```

- [x] **Step 4: Implement JSON and MySQL adapters**

Add schema columns for `reviewer_user_id`, `review_reason`, `operation_id`, `updated_at`, and `published_media_id`, plus a unique operation table/index. Use conditional SQL updates containing `WHERE upload_id = ? AND status = ?` so concurrent reviewers cannot both reserve an upload.

- [x] **Step 5: Run focused and full server tests**

Run: `pnpm exec tsx --test tests/uploadModerationRepository.test.ts && pnpm test`

Expected: repository suite passes and the existing 43-test suite remains green.

- [x] **Step 6: Commit**

```bash
git add QtMusicServerFastify/src/modules/upload QtMusicServerFastify/src/storage/mysql/schema.ts QtMusicServerFastify/tests/uploadModerationRepository.test.ts
git commit -m "feat(server): add durable upload moderation state"
```

### Task 2: Streamed Intake and Server-Authoritative Limits

**Files:**
- Create: `QtMusicServerFastify/src/modules/upload/uploadIntakeService.ts`
- Modify: `QtMusicServerFastify/src/core/config.ts`
- Modify: `QtMusicServerFastify/src/modules/upload/uploadRoutes.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Test: `QtMusicServerFastify/tests/uploadIntake.test.ts`

**Interfaces:**
- Consumes: `UploadRepository`, `InboxService.createPrivate()`, authenticated `request.requestIdentity`.
- Produces: `UploadIntakeService.accept(input): Promise<UploadReceipt>`.

- [x] **Step 1: Write failing intake tests**

Cover account-required authentication, 200 MiB default, configurable 5/day quota, extension validation, partial-file cleanup, and no whole-file buffering. Use a `Readable` that emits multiple chunks and assert the final byte count and quarantine file contents.

```ts
await assert.rejects(
  intake.accept({ identity: null, fileName: 'song.mp3', stream }),
  /account session required/
);
assert.equal((await intake.accept(authenticatedInput)).status, 'pending_review');
```

- [x] **Step 2: Run the focused test and confirm failure**

Run: `pnpm exec tsx --test tests/uploadIntake.test.ts`

Expected: failure because `UploadIntakeService` is missing.

- [x] **Step 3: Add upload configuration**

Extend `AppConfig` with:

```ts
uploads: {
  maxFileBytes: number;
  maxAcceptedPerDay: number;
  allowedExtensions: string[];
}
```

Load defaults from `QTMUSIC_UPLOAD_MAX_BYTES=209715200`,
`QTMUSIC_UPLOADS_PER_DAY=5`, and
`QTMUSIC_UPLOAD_EXTENSIONS=.mp3,.flac,.wav,.m4a,.ogg,.aac,.wma`.

- [x] **Step 4: Implement streamed acceptance**

Create a durable `receiving` record before consuming the stream. Write to
`<uploadDir>/<uploadId>.part` through `pipeline()`, count bytes while streaming,
rename to the server-generated quarantine name only after validation, transition to
`pending_review`, then create one `upload_received` private inbox message. If a
failure occurs after the record exists, delete partial bytes, transition it to
`upload_failed`, and create one `upload_failed` private message. Failures before an
authenticated record exists return synchronously without a mailbox message.

- [x] **Step 5: Replace legacy identity parsing**

Remove `AuthService`, `X-User-Id`, form `user_id`, and form `username` trust from `/upload`. Derive `userId` and username from `request.requestIdentity`; keep the response envelope keys `upload_id`, `size`, and `status` for old-client compatibility.

- [x] **Step 6: Run tests and build**

Run: `pnpm exec tsx --test tests/uploadIntake.test.ts && pnpm test && pnpm run build`

Expected: all commands pass.

- [x] **Step 7: Commit**

```bash
git add QtMusicServerFastify/src/core/config.ts QtMusicServerFastify/src/app.ts QtMusicServerFastify/src/modules/upload QtMusicServerFastify/tests/uploadIntake.test.ts
git commit -m "feat(server): stream uploads into quarantine"
```

### Task 3: Administrator Approval, Rejection, and Result Messages

**Files:**
- Create: `QtMusicServerFastify/src/modules/upload/uploadModerationService.ts`
- Modify: `QtMusicServerFastify/src/modules/admin/adminRoutes.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Test: `QtMusicServerFastify/tests/uploadModerationRoutes.test.ts`

**Interfaces:**
- Consumes: `UploadRepository`, `MediaCatalog.reconcile()`, `InboxService.createPrivate()`, `AppConfig.musicDir`.
- Produces: list, preview grant, approve, reject, and retry administrator routes.

- [x] **Step 1: Write authorization and transition tests**

Assert ordinary accounts receive 403; owner/admin can list; concurrent approve/reject yields one winner; approval moves the file then reconciles; rejection deletes it; failures use `publishing_failed` or `rejecting_failed`; final messages are unique.

```ts
const denied = await app.inject({ method: 'GET', url: '/v1/admin/uploads' });
assert.equal(denied.statusCode, 403);
const approved = await ownerRequest('POST', '/v1/admin/uploads/upl_1/approve', {
  operationId: 'op_approve_1'
});
assert.equal(approved.json().payload.status, 'approved');
```

- [x] **Step 2: Run the focused test and confirm failure**

Run: `pnpm exec tsx --test tests/uploadModerationRoutes.test.ts`

Expected: 404 for moderation routes.

- [x] **Step 3: Implement publication and deletion ordering**

Approval reserves `publishing`, computes SHA-256, moves to a canonical hash-based path inside `musicDir`, calls `catalog.reconcile()`, verifies the resulting media ID, completes `approved`, and creates one `upload_approved` message. Rejection requires a nonblank reason, reserves `rejecting`, deletes the canonical quarantine path, completes `rejected`, and creates one `upload_rejected` message.

- [x] **Step 4: Add administrator routes and capabilities**

Add:

```text
GET  /v1/admin/uploads?limit=100&offset=0
POST /v1/admin/uploads/:uploadId/preview-grant
POST /v1/admin/uploads/:uploadId/approve
POST /v1/admin/uploads/:uploadId/reject
POST /v1/admin/uploads/:uploadId/retry
```

Advertise `upload-review`, `upload-preview`, and `inbox-send` only when their implementations are registered. Reuse the existing owner/admin role check.

- [x] **Step 5: Add short-lived preview grants**

Generate an opaque random grant scoped to one upload and five minutes. A preview route validates the grant, streams only that quarantine file, and never returns its filesystem path.

- [x] **Step 6: Run tests and build**

Run: `pnpm exec tsx --test tests/uploadModerationRoutes.test.ts && pnpm test && pnpm run build`

Expected: all commands pass.

- [x] **Step 7: Commit and stop at Checkpoint 1 server gate**

```bash
git add QtMusicServerFastify/src/modules/upload QtMusicServerFastify/src/modules/admin QtMusicServerFastify/src/serverContext.ts QtMusicServerFastify/src/app.ts QtMusicServerFastify/tests/uploadModerationRoutes.test.ts
git commit -m "feat(server): add administrator upload review"
```

### Task 4: Administrator Plugin Review Interface

**Files:**
- Modify: `interface/IServerAdministrationService.h`
- Modify: `account_sync/serveradministrationruntime.h`
- Modify: `account_sync/serveradministrationruntime.cpp`
- Modify: `plugins/admin/adminpage.h`
- Modify: `plugins/admin/adminpage.cpp`
- Modify: `plugins/admin/adminplugin.cpp`
- Modify: `tests/plugin_runtime/tst_adminplugin.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: administrator routes from Task 3 and host playback action for preview.
- Produces: `loadPendingUploads()`, `previewUpload()`, `approveUpload()`, `rejectUpload()`, and `retryUpload()` semantic commands.

- [x] **Step 1: Extend the fake administration service and write failing UI tests**

Add rows for `pending_review`, verify review controls are invisible for ordinary accounts, visible for owner/admin when `upload-review` is advertised, and that approve/reject signals carry upload ID plus a fresh operation ID.

- [x] **Step 2: Run the Qt test and confirm failure**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicAdminPluginTest && ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R QtMusicAdminPluginTest --output-on-failure`

Expected: compile failure until the review DTOs and methods exist.

- [x] **Step 3: Add typed review DTOs**

```cpp
struct ServerAdminUpload {
    QString uploadId;
    QString uploader;
    QString originalName;
    qint64 size = 0;
    QString submittedAt;
    QString state;
    QString failureDetail;
};
```

Append `QList<ServerAdminUpload> uploads` to `ServerAdministrationSnapshot` and semantic methods to the interface. No method accepts headers or tokens.

- [x] **Step 4: Implement runtime requests and host-controlled preview**

Parse upload envelopes into DTOs. Resolve preview grants inside the host runtime and invoke the existing host playback action with a nonpersistent playable source. Never return the grant or URL to the plugin page.

- [x] **Step 5: Add the review table and actions**

Add a tab/section with uploader, file, size, submitted time, and state. Add icon actions for refresh, preview, approve, and reject. Use a modal text input for a mandatory rejection reason; disable actions while the snapshot is busy.

- [x] **Step 6: Build and run plugin tests**

Run the Qt build inside the configured MSVC environment, then:

`ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusic(AdminPlugin|PluginWidgetHost|PluginDependencyResolver)Test" --output-on-failure`

Expected: all selected tests pass.

- [x] **Step 7: Commit and stop for Checkpoint 1 review**

```bash
git add interface/IServerAdministrationService.h account_sync/serveradministrationruntime.* plugins/admin tests/plugin_runtime/tst_adminplugin.cpp CMakeLists.txt
git commit -m "feat(plugin): add administrator upload review"
```

### Task 5: Token-Free Host Upload Capability

**Files:**
- Create: `interface/IMusicUploadService.h`
- Create: `account_sync/musicuploadruntime.h`
- Create: `account_sync/musicuploadruntime.cpp`
- Modify: `interface/PluginCapabilities.h`
- Modify: `qtmusic.h`
- Modify: `qtmusic.cpp`
- Modify: `pluginmanager.cpp`
- Create: `tests/plugin_runtime/tst_musicuploadruntime.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `AccountSessionRuntime::accountRequestContext()` and paired TLS policy.
- Produces: host capability `music.upload/1.0`.

- [x] **Step 1: Write runtime tests with a chunk-counting fake device**

Verify no request starts without an account session, progress is monotonic, cancellation closes the device, session changes cancel active work, and source reads occur in bounded chunks rather than `readAll()`.

- [x] **Step 2: Run the runtime test and confirm failure**

Run the new `QtMusicMusicUploadRuntimeTest` target.

Expected: compile failure because `IMusicUploadService` is absent.

- [x] **Step 3: Define the capability**

```cpp
struct MusicUploadSnapshot {
    QString taskId;
    QString localPath;
    qint64 sentBytes = 0;
    qint64 totalBytes = 0;
    QString uploadId;
    QString state;
    QString errorCode;
    QString errorMessage;
};

class IMusicUploadService {
public:
    virtual ~IMusicUploadService() = default;
    virtual MusicUploadPolicy policy() const = 0;
    virtual QString enqueue(const QString& localPath) = 0;
    virtual void cancel(const QString& taskId) = 0;
    virtual QList<MusicUploadSnapshot> tasks() const = 0;
    virtual void observe(QObject* context, std::function<void()> observer) = 0;
};
```

- [x] **Step 4: Implement bounded streaming multipart transport**

Use a sequential multipart `QIODevice` that emits headers, bounded file chunks, and trailer. Let `QNetworkAccessManager` pull from it; do not construct a complete multipart `QByteArray`. Apply `PinnedRequestPolicy` and account authorization inside the runtime.

- [x] **Step 5: Register and advertise the capability**

Create one runtime in `QtMusic`, register it through `CorePluginAdapter`, and advertise `PluginCapabilities::MusicUpload` version 1 to dependency resolution.

- [x] **Step 6: Build and test**

Build `QtMusicMusicUploadRuntimeTest`, `QtMusic`, and `QtMusicUploadPlugin`; run the focused CTest.

Expected: all pass.

- [x] **Step 7: Commit**

```bash
git add interface/IMusicUploadService.h interface/PluginCapabilities.h account_sync/musicuploadruntime.* qtmusic.* pluginmanager.cpp tests/plugin_runtime/tst_musicuploadruntime.cpp CMakeLists.txt
git commit -m "feat(client): add streamed host upload capability"
```

### Task 6: Migrate the Upload Plugin

**Files:**
- Modify: `plugins/upload/uploadplugin.h`
- Modify: `plugins/upload/uploadplugin.cpp`
- Modify: `plugins/upload/uploadplugin.json`
- Modify: `plugins/upload/uploadmodulepage.h`
- Modify: `plugins/upload/uploadmodulepage.cpp`
- Create: `tests/plugin_runtime/tst_uploadplugin.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `IMusicUploadService` from Task 5.
- Produces: presentation-only upload selection, progress, cancellation, and result UI.

- [x] **Step 1: Write a fake-capability plugin test**

Verify selecting a path invokes `enqueue()`, progress renders from snapshots, cancellation invokes `cancel()`, and source files larger than the policy are rejected before enqueue without consuming quota.

- [x] **Step 2: Run and confirm the old plugin fails the new contract**

Run: build and execute `QtMusicUploadPluginTest`.

Expected: failure because the plugin still uses `IUserSessionService::token()` and its own network manager.

- [x] **Step 3: Remove direct transport and quota ownership**

Delete token fields, `QNetworkAccessManager`, multipart byte-array construction, local QSettings quota accounting, and `QFile::readAll()`. Resolve only `PluginCapabilities::MusicUpload` from `IHostCapabilityProvider`.

- [x] **Step 4: Render server policy and host task snapshots**

Keep file choice, progress cards, cancellation, and local extension/size hints. Treat host snapshots as authoritative for accepted, failed, canceled, and pending-review states.

- [x] **Step 5: Build and test**

Run CTest for upload plugin, upload runtime, metadata, dependency resolver, and widget host.

Expected: all pass; `rg -n "token\(|Authorization|readAll\(" plugins/upload` returns no matches.

- [x] **Step 6: Commit and stop for Checkpoint 2 review**

```bash
git add plugins/upload tests/plugin_runtime/tst_uploadplugin.cpp CMakeLists.txt
git commit -m "refactor(plugin): route uploads through host capability"
```

### Task 7: Unread Inbox Projection and Shell Indicator

**Files:**
- Modify: `interface/AccountSyncTypes.h`
- Modify: `interface/IUserDataSyncService.h`
- Modify: `account_sync/userdatasyncruntime.h`
- Modify: `account_sync/userdatasyncruntime.cpp`
- Modify: `qtmusicshell.h`
- Modify: `qtmusicshell.cpp`
- Modify: theme JSON/QSS files that style shell icon badges
- Create: `tests/plugin_runtime/tst_mailboxprojection.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: synchronized `SyncedInboxMessage` states.
- Produces: `int unreadInboxCount() const` and observer-driven shell badge state.

- [x] **Step 1: Write unread-state tests**

Assert a newly synchronized unread message changes count 0 to 1, duplicate sync does not increment, marking read returns it to 0, archived unread messages do not display a badge, and sign-out clears account-specific badge state.

- [x] **Step 2: Run and confirm failure**

Run `QtMusicMailboxProjectionTest`.

Expected: compile failure because unread count is not exposed.

- [x] **Step 3: Compute unread count in the projection**

Expose `unreadInboxCount()` from `IUserDataSyncService`. Count messages that are not read, archived, or deleted from the current account projection; do not create the mailbox page to calculate it.

- [x] **Step 4: Add the shell indicator**

Attach a stable badge element to the existing mailbox/notification entry point. Show a red dot when count is positive, optionally render `99+`, and hide it at zero. Update through the existing observer callback on the GUI thread.

- [x] **Step 5: Build and test**

Run mailbox projection, user-data sync runtime, shell/UI host tests, and build `QtMusic`.

Expected: all pass and the badge changes without navigating pages.

- [x] **Step 6: Commit**

```bash
git add interface/AccountSyncTypes.h interface/IUserDataSyncService.h account_sync/userdatasyncruntime.* qtmusicshell.* tests/plugin_runtime/tst_mailboxprojection.cpp CMakeLists.txt
git commit -m "feat(client): show unread mailbox indicator"
```

### Task 8: Migrate the Mailbox Plugin to the Host Projection

**Files:**
- Modify: `plugins/mailbox/mailboxplugin.h`
- Modify: `plugins/mailbox/mailboxplugin.cpp`
- Modify: `plugins/mailbox/mailboxplugin.json`
- Modify: `plugins/mailbox/mailboxmodulepage.h`
- Modify: `plugins/mailbox/mailboxmodulepage.cpp`
- Create: `tests/plugin_runtime/tst_mailboxplugin.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `IUserDataSyncService::inbox()`, `markInboxRead()`, `archiveInboxMessage()`, and `observe()`.
- Produces: synchronized mailbox presentation without private networking or duplicate SQLite ownership.

- [x] **Step 1: Write projection-backed mailbox tests**

Verify page rows come from the fake user-data service, mark-read/archive invoke semantic methods, upload-result categories render correctly, and plugin stop prevents further observer rendering.

- [x] **Step 2: Run and confirm failure**

Run the new `QtMusicMailboxPluginTest`.

Expected: failure because the page currently owns SQLite and network requests.

- [x] **Step 3: Remove duplicate storage and direct authentication**

Delete plugin-owned `inbox.db`, delivery tables, network manager, raw Authorization headers, and `IUserSessionService::token()` use. Resolve `PluginCapabilities::UserDataSync` and render its immutable projection.

- [x] **Step 4: Preserve user-visible mailbox behavior**

Retain list, detail, read, archive, and category labels for `upload_received`, `upload_approved`, `upload_rejected`, and `upload_failed`. Trigger `synchronize()` on explicit refresh.

- [x] **Step 5: Build, test, and scan**

Run mailbox plugin, mailbox projection, user sync, widget host, and dependency tests. Confirm:

`rg -n "token\(|Authorization|QSqlDatabase|QNetworkAccessManager" plugins/mailbox`

returns no matches.

- [x] **Step 6: Commit**

```bash
git add plugins/mailbox tests/plugin_runtime/tst_mailboxplugin.cpp CMakeLists.txt
git commit -m "refactor(plugin): render mailbox from host sync"
```

### Task 9: Compatibility and End-to-End Publication Acceptance

**Files:**
- Create: `QtMusicServerFastify/tests/uploadPublicationE2E.test.ts`
- Modify: `QtMusicServerFastify/src/modules/upload/uploadRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/inbox/inboxRoutes.ts`
- Modify: `README.md`
- Modify: `config.example.ini`
- Modify: `QtMusicServerFastify/deployment/README.md`

**Interfaces:**
- Consumes: all prior server modules and host capabilities.
- Produces: verified old-route compatibility and new full workflow acceptance.

- [x] **Step 1: Write the end-to-end server test**

Start a temporary JSON-backed app, pair and sign in an account, upload a chunked MP3 fixture, sign in as owner, approve it, then assert:

```text
upload response = pending_review
pending review row is visible to owner only
approval result = approved
catalog snapshot contains the published media
GET media stream supports Range and returns 206
download response returns the complete bytes
uploader inbox contains upload_received and upload_approved exactly once
```

Add a rejection branch that verifies the quarantine file is absent and one `upload_rejected` message contains the supplied reason.

- [x] **Step 2: Run and confirm failure before compatibility fixes**

Run: `pnpm exec tsx --test tests/uploadPublicationE2E.test.ts`

Expected: at least one old route or publication assertion fails.

- [x] **Step 3: Make old routes delegate, not duplicate**

Keep `/upload` and `/inbox/pull` response shapes while routing them through authenticated intake and the shared inbox projection. Do not retain `AuthService` token lookup or trust query/header user IDs.

- [x] **Step 4: Document configuration and operational recovery**

Document upload environment variables, quarantine/music directories, owner/admin review flow, retry states, red indicator, and Docker volume requirements. Mark upload/mailbox/admin plugins disabled by default and explain how an owner enables them.

- [x] **Step 5: Run complete acceptance**

Run:

```text
pnpm test
pnpm run build
QtMusic focused CTest groups for account sync, upload, mailbox, admin, plugins, catalog, playback, and media cache
full QtMusic build in the configured MSVC environment
git diff --check
```

Expected: all tests and builds pass; no direct plugin token access remains; no build artifacts are staged.

- [x] **Step 6: Commit and stop for Checkpoint 3 review**

```bash
git add QtMusicServerFastify/tests/uploadPublicationE2E.test.ts QtMusicServerFastify/src/modules/inbox/inboxRoutes.ts QtMusicServerFastify/.env.example QtMusicServerFastify/deployment/.env.example QtMusicServerFastify/deployment/compose.yaml QtMusicServerFastify/tests/dockerDeployment.test.ts README.md config.example.ini QtMusicServerFastify/deployment/README.md
git commit -m "test(upload): verify reviewed media publication"
```

---

## Execution Checkpoints

- **Checkpoint 1 after Task 4:** Server moderation is durable and the administrator plugin can list, preview, approve, reject, and retry without receiving credentials.
- **Checkpoint 2 after Task 6:** Upload plugin streams through the host capability; server limits are authoritative; no whole-file buffering or direct plugin token access remains.
- **Checkpoint 3 after Task 9:** Mailbox red indicator works and upload through review into online browse, Range playback, cache playback, and download passes end to end.

After Checkpoint 3, resume the existing self-hosted account plan at Task 13 and remove only legacy paths proven unnecessary by these acceptance tests.
