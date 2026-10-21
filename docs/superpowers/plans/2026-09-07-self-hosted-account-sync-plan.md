# Self-Hosted Account Session and User Data Sync Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking. Do not dispatch subagents for this repository.

**Goal:** Add secure device-bound accounts and offline-first synchronization for favorites, playlists, playback history, and inbox state to the paired self-hosted QtMusic server.

**Architecture:** Keep playback, media cache, downloads, LibraryCore, and plugin lifecycle in the host. Add repository-backed account/session/sync modules to the Fastify server, then expose narrow account-session and user-data-sync capabilities from the Qt host for the existing online plugin and a new administrator plugin.

**Tech Stack:** Qt 6/C++20, Qt Network/SQL/Test, Fastify 5, TypeScript 5.8, MySQL 8, SQLite, Argon2id, CMake/CTest, Node test runner.

**Spec:** `docs/superpowers/specs/2026-09-05-self-hosted-account-sync-design.md`

## Global Constraints

- Do not create another player, media cache, downloader, local library database, or plugin loader.
- Media range requests continue to use the paired-device request context; account credentials never enter cache keys or manifests.
- The online and administrator plugins remain disabled by default.
- Unmatched local favorites stay device-only and never trigger automatic media upload.
- Client identity comes only from authenticated claims; reject caller-supplied trusted `user_id` values.
- Refresh credentials are stored with DPAPI on Windows and remain memory-only on unsupported platforms.
- Public-network deployment requires HTTPS; insecure LAN HTTP remains an explicit opt-in.
- Every task ends in its own testable commit. Stop and request review if a task reaches 20 minutes.
- Execute inline in this task only. Do not use subagents.

## File Map

Server security and persistence:

- `QtMusicServerFastify/src/security/passwordHasher.ts`: Argon2id hashing and verification.
- `QtMusicServerFastify/src/security/tokenCodec.ts`: random token generation and SHA-256 storage digest.
- `QtMusicServerFastify/src/modules/accounts/*`: account types, repository contract, legacy adapter, and MySQL adapter.
- `QtMusicServerFastify/src/modules/session/*`: device-bound session repository, service, routes, and request authorization.
- `QtMusicServerFastify/src/modules/sync/*`: mutation contract, revision journal, snapshots, and incremental routes.
- `QtMusicServerFastify/src/modules/bootstrap/*`: one-time owner initialization.
- `QtMusicServerFastify/src/storage/mysql/schema.ts`: additive MySQL schema.
- `QtMusicServerFastify/src/serverContext.ts`: repository services available to routes.

Client host modules:

- `interface/AccountSyncTypes.h`: plugin-neutral session and synchronization DTOs.
- `interface/IAccountSessionService.h`: login/logout/session observation capability.
- `interface/IUserDataSyncService.h`: synchronize and mutation capability.
- `account_sync/accountcredentialstore.*`: protected refresh credential storage.
- `account_sync/accountsessionruntime.*`: pinned HTTP session lifecycle.
- `account_sync/userdatasyncruntime.*`: bootstrap, mutation upload, cursor pull, and retry.
- `library_core/libraryusersyncstore.*`: sync metadata and outbox stored in `library.db`.
- `library_core/libraryuserdata.coordinator.*`: sole host entry for user-data changes.

Plugin integration:

- `plugins/online_music/*`: account UI, sync state, and unified favorite intent.
- `plugins/admin/*`: owner bootstrap and server administration UI.
- `plugins/mailbox/*`: consume synchronized host inbox data; remove `inbox.db` ownership.
- `plugincore.*`, `qtmusic.*`, and `CMakeLists.txt`: capability registration and target wiring.

---

### Task 1: Server Security Primitives

**Files:**
- Create: `QtMusicServerFastify/src/security/passwordHasher.ts`
- Create: `QtMusicServerFastify/src/security/tokenCodec.ts`
- Create: `QtMusicServerFastify/tests/securityPrimitives.test.ts`
- Modify: `QtMusicServerFastify/package.json`
- Modify: `QtMusicServerFastify/pnpm-lock.yaml`
- Modify: `QtMusicServerFastify/pnpm-workspace.yaml`

**Interfaces:**
- Produces: `hashPassword(password: string): Promise<string>`
- Produces: `verifyPassword(hash: string, password: string): Promise<boolean>`
- Produces: `issueOpaqueToken(prefix: string): { token: string; digest: string }`
- Produces: `tokenDigest(token: string): string`

- [x] **Step 1: Add failing primitive tests**

```ts
test('password hashes are salted and verifiable', async () => {
  const first = await hashPassword('correct horse battery staple');
  const second = await hashPassword('correct horse battery staple');
  assert.notEqual(first, second);
  assert.equal(await verifyPassword(first, 'correct horse battery staple'), true);
  assert.equal(await verifyPassword(first, 'wrong'), false);
});

test('opaque tokens expose only a stable digest for persistence', () => {
  const issued = issueOpaqueToken('ats_');
  assert.match(issued.token, /^ats_[A-Za-z0-9_-]{40,}$/);
  assert.equal(issued.digest, tokenDigest(issued.token));
  assert.equal(issued.digest.includes(issued.token), false);
});
```

- [x] **Step 2: Verify the tests fail**

Run: `cd QtMusicServerFastify; pnpm test -- securityPrimitives.test.ts`

Expected: FAIL because the two security modules do not exist.

- [x] **Step 3: Add Argon2id and token implementations**

```ts
export async function hashPassword(password: string): Promise<string> {
  return argon2.hash(password, { type: argon2.argon2id });
}

export function tokenDigest(token: string): string {
  return createHash('sha256').update(token, 'utf8').digest('hex');
}
```

Use `randomBytes(32).toString('base64url')` for opaque token payloads. Reject blank passwords before invoking Argon2id.

- [x] **Step 4: Run security and build checks**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Expected: all commands pass and no secret value appears in test output.

- [x] **Step 5: Commit**

```powershell
git add QtMusicServerFastify/package.json QtMusicServerFastify/pnpm-lock.yaml QtMusicServerFastify/pnpm-workspace.yaml QtMusicServerFastify/src/security QtMusicServerFastify/tests/securityPrimitives.test.ts docs/superpowers/plans/2026-09-07-self-hosted-account-sync-plan.md
git commit -m "feat(server): add account security primitives"
```

### Task 2: Account Repository Boundary and Additive Schema

**Files:**
- Create: `QtMusicServerFastify/src/modules/accounts/accountTypes.ts`
- Create: `QtMusicServerFastify/src/modules/accounts/accountRepository.ts`
- Create: `QtMusicServerFastify/src/modules/accounts/legacyAccountRepository.ts`
- Create: `QtMusicServerFastify/src/modules/accounts/mysqlAccountRepository.ts`
- Create: `QtMusicServerFastify/tests/accountRepository.test.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/schema.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/mysqlStore.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`

**Interfaces:**
- Consumes: `hashPassword()` and `verifyPassword()` from Task 1.
- Produces:

```ts
export type AccountRole = 'user' | 'admin' | 'owner';
export interface AccountRecord {
  userId: string;
  username: string;
  passwordHash: string;
  displayName: string;
  role: AccountRole;
  disabledAt: string | null;
}
export interface AccountRepository {
  countOwners(): Promise<number>;
  findByUsername(username: string): Promise<AccountRecord | null>;
  findById(userId: string): Promise<AccountRecord | null>;
  create(input: CreateAccountInput): Promise<AccountRecord>;
  list(): Promise<AccountRecord[]>;
  setDisabled(userId: string, disabled: boolean): Promise<boolean>;
}
```

- [x] **Step 1: Write the repository contract test**

```ts
export async function accountRepositoryContract(repository: AccountRepository) {
  const owner = await repository.create({
    userId: 'user-owner', username: 'owner', passwordHash: 'hash',
    displayName: 'Owner', role: 'owner'
  });
  assert.equal(owner.role, 'owner');
  assert.equal(await repository.countOwners(), 1);
  await assert.rejects(() => repository.create({ ...owner, userId: 'other' }));
  assert.equal((await repository.findByUsername('owner'))?.userId, 'user-owner');
}
```

- [x] **Step 2: Verify the contract test fails**

Run: `cd QtMusicServerFastify; pnpm test -- accountRepository.test.ts`

Expected: FAIL because `AccountRepository` and adapters do not exist.

- [x] **Step 3: Add schema without deleting legacy columns**

Add `role`, `disabled_at`, and `display_name` to account persistence through idempotent migration statements. Add a unique database constraint that permits exactly one `owner` role. Keep old user rows readable through `LegacyAccountRepository` during migration.

```sql
CREATE TABLE IF NOT EXISTS account_roles (
  user_id VARCHAR(64) PRIMARY KEY,
  role ENUM('user','admin','owner') NOT NULL,
  owner_slot TINYINT GENERATED ALWAYS AS (IF(role='owner',1,NULL)) STORED,
  UNIQUE KEY uq_single_owner (owner_slot)
)
```

- [x] **Step 4: Implement both adapters and inject the repository**

`LegacyAccountRepository` adapts the current `Store` for JSON-mode tests. `MySqlAccountRepository` performs focused SQL and never calls `Store.read()`, `Store.write()`, or table-wide delete logic. Add `accounts: AccountRepository` to `ServerContext`.

- [x] **Step 5: Run contract and architecture tests**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Expected: both adapters satisfy account behavior; direct MySQL account code contains no `Store` import.

- [x] **Step 6: Commit**

```powershell
git add QtMusicServerFastify/src/modules/accounts QtMusicServerFastify/src/storage/mysql/schema.ts QtMusicServerFastify/src/storage/mysql/mysqlStore.ts QtMusicServerFastify/src/serverContext.ts QtMusicServerFastify/src/app.ts QtMusicServerFastify/tests/accountRepository.test.ts docs/superpowers/plans/2026-09-07-self-hosted-account-sync-plan.md
git commit -m "refactor(server): isolate account persistence"
```

### Task 3: Device-Bound Account Sessions

**Files:**
- Create: `QtMusicServerFastify/src/modules/session/sessionTypes.ts`
- Create: `QtMusicServerFastify/src/modules/session/sessionRepository.ts`
- Create: `QtMusicServerFastify/src/modules/session/mysqlSessionRepository.ts`
- Create: `QtMusicServerFastify/src/modules/session/legacySessionRepository.ts`
- Create: `QtMusicServerFastify/src/modules/session/sessionService.ts`
- Create: `QtMusicServerFastify/src/modules/session/sessionRoutes.ts`
- Create: `QtMusicServerFastify/src/security/requestAuthPlugin.ts`
- Create: `QtMusicServerFastify/tests/sessionRoutes.test.ts`
- Modify: `QtMusicServerFastify/tests/adminApp.test.ts`
- Delete: `QtMusicServerFastify/src/security/deviceAuthPlugin.ts`
- Modify: `QtMusicServerFastify/src/admin/adminApp.ts`
- Modify: `QtMusicServerFastify/src/main.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/schema.ts`

**Interfaces:**
- Consumes: `AccountRepository`, token primitives, and `DeviceRepository`.
- Produces:

```ts
export type RequestIdentity =
  | { kind: 'device'; deviceId: string }
  | { kind: 'account'; deviceId: string; userId: string; roles: AccountRole[] };

export interface SessionService {
  login(deviceId: string, username: string, password: string): Promise<LoginSession>;
  refresh(refreshToken: string): Promise<LoginSession>;
  logout(accessToken: string): Promise<void>;
  authenticateAccess(accessToken: string, nowMs: number): Promise<RequestIdentity | null>;
  revokeDevice(deviceId: string): Promise<void>;
}
```

- [x] **Step 1: Add route tests for the complete lifecycle**

```ts
test('paired device receives a rotating account session', async () => {
  const login = await app.inject({
    method: 'POST', url: '/v1/session/login',
    headers: { authorization: `Bearer ${deviceToken}` },
    payload: { username: 'alice', password: 'secret' }
  });
  assert.equal(login.statusCode, 200);
  const first = login.json().payload;
  const refresh = await app.inject({
    method: 'POST', url: '/v1/session/refresh',
    headers: { authorization: `Bearer ${first.refreshToken}` }
  });
  assert.notEqual(refresh.json().payload.refreshToken, first.refreshToken);
  const replay = await app.inject({
    method: 'POST', url: '/v1/session/refresh',
    headers: { authorization: `Bearer ${first.refreshToken}` }
  });
  assert.equal(replay.statusCode, 401);
});
```

- [x] **Step 2: Verify tests fail**

Run: `cd QtMusicServerFastify; pnpm test -- sessionRoutes.test.ts`

Expected: FAIL with missing `/v1/session/*` routes.

- [x] **Step 3: Implement hashed access and rotating refresh sessions**

Use 30-minute access and 30-day refresh defaults. Store only token digests. A refresh transaction consumes the old token, inserts its replacement, and revokes the family on reuse.

- [x] **Step 4: Replace global device-only interpretation**

`requestAuthPlugin` first authenticates account access, then paired-device access. `/v1/session/login` requires `kind === 'device'`; user-data routes require `kind === 'account'`. `/v1/session/refresh` interprets its bearer as a refresh credential and bypasses normal access authentication.

- [x] **Step 5: Test revocation and authorization**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Expected: device-only catalog tests still pass; revoking one device invalidates its sessions but not sessions on another device.

- [x] **Step 6: Commit**

```powershell
git add QtMusicServerFastify/src/modules/session QtMusicServerFastify/src/security QtMusicServerFastify/src/admin/adminApp.ts QtMusicServerFastify/src/main.ts QtMusicServerFastify/src/serverContext.ts QtMusicServerFastify/src/app.ts QtMusicServerFastify/src/storage/mysql/schema.ts QtMusicServerFastify/tests/sessionRoutes.test.ts QtMusicServerFastify/tests/adminApp.test.ts docs/superpowers/plans/2026-09-07-self-hosted-account-sync-plan.md
git commit -m "feat(server): add device-bound account sessions"
```

### Task 4: Revision Journal and Favorite Sync Slice

**Files:**
- Create: `QtMusicServerFastify/src/modules/sync/syncTypes.ts`
- Create: `QtMusicServerFastify/src/modules/sync/userSyncRepository.ts`
- Create: `QtMusicServerFastify/src/modules/sync/mysqlUserSyncRepository.ts`
- Create: `QtMusicServerFastify/src/modules/sync/legacyUserSyncRepository.ts`
- Create: `QtMusicServerFastify/src/modules/sync/userSyncService.ts`
- Create: `QtMusicServerFastify/src/modules/sync/syncRoutes.ts`
- Create: `QtMusicServerFastify/tests/favoriteSync.test.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/schema.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`

**Interfaces:**
- Consumes: account `RequestIdentity` from Task 3.
- Produces:

```ts
export interface UserMutation {
  mutationId: string;
  entity: 'favorite';
  operation: 'set';
  entityId: string;
  baseRevision: number;
  payload: { liked: boolean };
}
export interface SyncPage {
  fromRevision: number;
  toRevision: number;
  hasMore: boolean;
  changes: UserChange[];
}
```

- [x] **Step 1: Add failing idempotency and cursor tests**

```ts
test('duplicate favorite mutation is applied once', async () => {
  const mutation = {
    mutationId: 'm-1', entity: 'favorite', operation: 'set',
    entityId: 'track-1', baseRevision: 0, payload: { liked: true }
  };
  await mutate(accountToken, mutation);
  await mutate(accountToken, mutation);
  const page = await changes(accountToken, 0);
  assert.equal(page.changes.length, 1);
  assert.equal(page.changes[0].revision, 1);
});
```

- [x] **Step 2: Verify tests fail**

Run: `cd QtMusicServerFastify; pnpm test -- favoriteSync.test.ts`

Expected: FAIL because `/v1/sync/*` is missing.

- [x] **Step 3: Add append-only change and mutation receipt schema**

Create account-scoped `user_change_log`, `processed_mutations`, synchronized favorite state, and bounded favorite tombstones. Apply each mutation and append its revision in one transaction.

- [x] **Step 4: Implement favorite bootstrap and incremental routes**

```text
GET  /v1/sync/bootstrap
GET  /v1/sync/changes?cursor=0&limit=200
POST /v1/sync/mutations
```

Ignore any body `user_id`; always use `request.identity.userId`.

- [x] **Step 5: Run server verification**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Expected: retries are idempotent, revisions are monotonic per account, and one account cannot read another account's changes.

- [x] **Step 6: Commit**

```powershell
git add QtMusicServerFastify/src/modules/sync QtMusicServerFastify/src/storage/mysql/schema.ts QtMusicServerFastify/src/serverContext.ts QtMusicServerFastify/src/app.ts QtMusicServerFastify/tests/favoriteSync.test.ts docs/superpowers/plans/2026-09-07-self-hosted-account-sync-plan.md
git commit -m "feat(server): add revisioned favorite sync"
```

### Task 5: Playlist, History, and Inbox Sync

**Files:**
- Create: `QtMusicServerFastify/tests/userDataSync.test.ts`
- Modify: `QtMusicServerFastify/src/modules/sync/syncTypes.ts`
- Modify: `QtMusicServerFastify/src/modules/sync/userSyncService.ts`
- Modify: `QtMusicServerFastify/src/modules/sync/mysqlUserSyncRepository.ts`
- Modify: `QtMusicServerFastify/src/modules/playlists/playlistRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/inbox/inboxRoutes.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/schema.ts`

**Interfaces:**
- Extends `UserMutation.entity` with `playlist`, `playlistItem`, `history`, and `inboxState`.
- Produces UUID-addressed playlist item operations and account-derived inbox reads.

- [x] **Step 1: Add cross-device behavior tests**

```ts
test('same-name playlists with distinct UUIDs survive bootstrap', async () => {
  await mutate(tokenA, playlistCreate('playlist-local', 'Driving'));
  await mutate(tokenB, playlistCreate('playlist-server', 'Driving'));
  const snapshot = await bootstrap(tokenA);
  assert.deepEqual(snapshot.playlists.map((p) => p.playlistId).sort(),
                   ['playlist-local', 'playlist-server']);
});

test('inbox identity comes from the account session', async () => {
  const response = await app.inject({
    method: 'GET', url: '/v1/inbox?user_id=other',
    headers: { authorization: `Bearer ${aliceToken}` }
  });
  assert.equal(response.json().payload.items.every((m) => m.userId !== 'other'), true);
});
```

- [x] **Step 2: Verify tests fail**

Run: `cd QtMusicServerFastify; pnpm test -- userDataSync.test.ts`

Expected: FAIL because playlist and inbox state are not revisioned.

- [x] **Step 3: Add UUID playlist operations and bounded history**

Store playlist metadata and items separately. Add, remove, and reorder entries by item UUID. Keep the newest 500 history entries per account and emit one revision per accepted mutation.

- [x] **Step 4: Separate inbox content from account state**

Create `inbox_user_states(message_id, user_id, read_at, archived_at, deleted_at)`. Make read/archive/delete routes account-only and remove trusted identity query fields from v1 routes.

- [x] **Step 5: Run all server tests**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Expected: two devices converge after ordered changes; cross-account access returns 403 or an empty account-scoped result.

- [x] **Step 6: Commit**

```powershell
git add QtMusicServerFastify/src/modules QtMusicServerFastify/src/storage/mysql/schema.ts QtMusicServerFastify/tests/userDataSync.test.ts docs/superpowers/plans/2026-09-07-self-hosted-account-sync-plan.md
git commit -m "feat(server): synchronize playlists history and inbox"
```

### Task 6: Stable Track Hash Identity

**Files:**
- Modify: `QtMusicServerFastify/src/catalog/catalogTypes.ts`
- Modify: `QtMusicServerFastify/src/catalog/catalogIdentity.ts`
- Modify: `QtMusicServerFastify/src/catalog/mediaCatalogScanner.ts`
- Modify: `QtMusicServerFastify/src/catalog/sqlite/sqliteMediaCatalogRepository.ts`
- Modify: `QtMusicServerFastify/tests/mediaCatalogScanner.test.ts`
- Modify: `library_core/remotecatalogtypes.h`
- Modify: `library_core/remotecatalogprojection.cpp`
- Modify: `library_core/librarytypes.h`
- Modify: `library_core/librarycore.cpp`
- Modify: `tests/library_core/tst_librarycore.cpp`

**Interfaces:**
- Produces: exact SHA-256 `contentHash` for changed server files.
- Produces: optional `contentHash` on remote and local `LibraryTrack` projections.

- [ ] **Step 1: Add exact-match tests**

```cpp
void LibraryCoreTest::linksRemoteAndLocalOnlyByFullHash()
{
    QCOMPARE(local.contentHash, remote.contentHash);
    QVERIFY(core.applyRemoteSnapshot(snapshot, &error));
    QCOMPARE(core.tracks(LibraryView::Favorites).size(), 1);
}
```

Add a server test proving equal metadata with different bytes produces different hashes.

- [ ] **Step 2: Run focused tests and observe failure**

Run: `cd QtMusicServerFastify; pnpm test -- mediaCatalogScanner.test.ts`

Run: `ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R QtMusicLibraryCoreTest --output-on-failure`

Expected: FAIL because no catalog content hash is projected.

- [ ] **Step 3: Compute hashes only for new or changed files**

Stream file bytes into SHA-256 without loading the file into memory. Persist the hash in the catalog SQLite row and reuse it while size and modified time are unchanged.

- [ ] **Step 4: Link identities conservatively**

Populate `media_assets.full_content_hash`. Exact hashes may link entries to one asset; title, artist, album, and duration only populate a candidate list and never merge automatically.

- [ ] **Step 5: Run server and LibraryCore suites**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build`

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicLibraryCoreTest; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R QtMusicLibraryCoreTest --output-on-failure`

Expected: exact matches deduplicate; metadata-only matches remain separate.

- [ ] **Step 6: Commit**

```powershell
git add QtMusicServerFastify/src/catalog QtMusicServerFastify/tests/mediaCatalogScanner.test.ts library_core tests/library_core/tst_librarycore.cpp
git commit -m "feat(library): add exact cross-source track identity"
```

### Task 7: Client Sync Projection and Durable Outbox

**Files:**
- Create: `library_core/libraryusersyncstore.h`
- Create: `library_core/libraryusersyncstore.cpp`
- Create: `library_core/libraryuserdatacoordinator.h`
- Create: `library_core/libraryuserdatacoordinator.cpp`
- Create: `tests/library_core/tst_libraryusersyncstore.cpp`
- Modify: `library_core/librarycore.cpp`
- Modify: `library_core/librarytypes.h`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: the existing `library.db` path and `LibraryCore` writes.
- Produces:

```cpp
enum class UserSyncState { LocalOnly, Pending, Synced, Conflict, Failed };
struct PendingUserMutation {
    QString mutationId;
    QString accountId;
    QString entityType;
    QString entityId;
    qint64 baseRevision = 0;
    QJsonObject payload;
};

class LibraryUserDataCoordinator final {
public:
    bool setFavorite(const HostMediaTrack& track, bool liked, QString* error);
    bool createOrUpdatePlaylist(const LibraryPlaylist& playlist, QString* error);
    bool recordPlayback(const LibraryPlaybackRecord& record, QString* error);
    bool applyInboxState(const SyncedInboxMessage& message, QString* error);
    QList<PendingUserMutation> pendingMutations(int limit, QString* error) const;
    bool acknowledge(const QString& mutationId, qint64 revision, QString* error);
};
```

- [ ] **Step 1: Add migration, compaction, and persistence tests**

```cpp
void LibraryUserSyncStoreTest::compactsUnsentFavoriteToggles()
{
    QVERIFY(store.enqueue(favoriteMutation("track-1", true), &error));
    QVERIFY(store.enqueue(favoriteMutation("track-1", false), &error));
    const auto pending = store.pending("account-1", 10, &error);
    QCOMPARE(pending.size(), 1);
    QCOMPARE(pending.first().payload.value("liked").toBool(), false);
}
```

- [ ] **Step 2: Verify focused test failure**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicLibraryUserSyncStoreTest`

Expected: FAIL because the target and store do not exist.

- [ ] **Step 3: Add schema version 3 to the existing database**

Create `account_sync_state`, `sync_outbox`, `inbox_projection`,
`local_visibility_overrides`, and sync columns on favorites, playlists, playlist
items, and bounded playback history. Do not create another SQLite file.

- [ ] **Step 4: Centralize favorite and playlist writes**

Make local projection update and outbox enqueue one SQLite transaction. Device-only operations use a blank account ID and `LocalOnly`; logged-in operations use the active account and `Pending`.

- [ ] **Step 5: Run LibraryCore tests**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicLibraryCoreTest QtMusicLibraryUserSyncStoreTest; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusicLibrary(Core|UserSyncStore)Test" --output-on-failure`

Expected: old databases migrate atomically and pending mutations survive process restart.

- [ ] **Step 6: Commit**

```powershell
git add library_core tests/library_core CMakeLists.txt
git commit -m "feat(library): add durable user sync projection"
```

### Task 8: Protected Account Session Runtime

**Files:**
- Create: `interface/AccountSyncTypes.h`
- Create: `interface/IAccountSessionService.h`
- Create: `account_sync/accountcredentialstore.h`
- Create: `account_sync/accountcredentialstore.cpp`
- Create: `account_sync/accountsessionruntime.h`
- Create: `account_sync/accountsessionruntime.cpp`
- Create: `tests/account_sync/tst_accountcredentialstore.cpp`
- Create: `tests/account_sync/tst_accountsessionruntime.cpp`
- Modify: `interface/PluginCapabilities.h`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `ILanConnectionService::requestContext(serverId)` and `PinnedRequestPolicy`.
- Produces:

```cpp
enum class AccountSessionState { SignedOut, Authenticating, SignedIn, Refreshing, Failed };
struct AccountSessionSnapshot {
    QString serverId;
    QString userId;
    QString displayName;
    QStringList roles;
    AccountSessionState state = AccountSessionState::SignedOut;
    QString errorMessage;
};

class IAccountSessionService {
public:
    virtual AccountSessionSnapshot snapshot() const = 0;
    virtual void login(const QString& serverId, const QString& username,
                       const QString& password, bool remember) = 0;
    virtual void logout() = 0;
    virtual void observe(QObject* context, std::function<void()> observer) = 0;
};
```

- [ ] **Step 1: Add credential and serialized-refresh tests**

```cpp
void AccountSessionRuntimeTest::coalescesConcurrentRefreshRequests()
{
    runtime.ensureAccessToken();
    runtime.ensureAccessToken();
    QCOMPARE(server.refreshRequestCount(), 1);
}
```

- [ ] **Step 2: Verify tests fail**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicAccountSessionRuntimeTest`

Expected: FAIL because the runtime target does not exist.

- [ ] **Step 3: Reuse the LAN credential protection pattern**

Persist only the refresh token and non-secret account metadata through DPAPI. Keep access tokens in memory. On unsupported platforms, report `persistenceAvailable() == false` and keep the session memory-only.

- [ ] **Step 4: Implement pinned login, refresh, and logout**

Login uses the paired device bearer. Sync requests use the account access bearer with the same pinned certificate. Media requests continue using the device request context.

- [ ] **Step 5: Run account runtime and LAN regression tests**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicAccountSessionRuntimeTest QtMusicLanCredentialStoreTest; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusic(AccountSessionRuntime|LanCredentialStore)Test" --output-on-failure`

Expected: no token is written in plaintext and certificate mismatch aborts the request.

- [ ] **Step 6: Commit**

```powershell
git add interface account_sync tests/account_sync CMakeLists.txt
git commit -m "feat(client): add protected account session runtime"
```

### Task 9: Host User Data Sync Capability

**Files:**
- Create: `interface/IUserDataSyncService.h`
- Create: `account_sync/userdatasyncruntime.h`
- Create: `account_sync/userdatasyncruntime.cpp`
- Create: `tests/account_sync/tst_userdatasyncruntime.cpp`
- Modify: `interface/PluginCapabilities.h`
- Modify: `plugincore.h`
- Modify: `plugincore.cpp`
- Modify: `qtmusic.h`
- Modify: `qtmusic.cpp`
- Modify: `hostmediaactionsadapter.h`
- Modify: `hostmediaactionsadapter.cpp`
- Modify: `library_core/libraryplaylistbridge.*`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `AccountSessionRuntime`, `LibraryUserDataCoordinator`, and pinned request policy.
- Produces:

```cpp
struct UserDataSyncSnapshot {
    QString accountId;
    qint64 cursor = 0;
    int pendingCount = 0;
    bool synchronizing = false;
    QString errorMessage;
};

class IUserDataSyncService {
public:
    virtual UserDataSyncSnapshot snapshot() const = 0;
    virtual void synchronize() = 0;
    virtual bool setFavorite(const HostMediaTrack&, bool, QString*) = 0;
    virtual QList<SyncedInboxMessage> inbox() const = 0;
    virtual bool markInboxRead(const QString& messageId, QString*) = 0;
    virtual bool archiveInboxMessage(const QString& messageId, QString*) = 0;
    virtual void observe(QObject*, std::function<void()> observer) = 0;
};
```

- [ ] **Step 1: Add offline bootstrap and replay tests**

```cpp
void UserDataSyncRuntimeTest::preservesPendingMutationAcrossCursorReset()
{
    store.enqueue(favoriteMutation("local-track", true), &error);
    server.replyCursorExpired();
    runtime.synchronize();
    QVERIFY(store.containsPending("local-track"));
}
```

- [ ] **Step 2: Verify test failure**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicUserDataSyncRuntimeTest`

Expected: FAIL because the sync runtime does not exist.

- [ ] **Step 3: Implement bootstrap and incremental state machine**

The state machine uploads a bounded mutation batch, acknowledges accepted revisions, pulls changes after the cursor, and repeats while `hasMore`. Cursor expiry applies a fresh snapshot without deleting pending mutations.

- [ ] **Step 4: Route every host user-data write through the coordinator**

`HostMediaActionsAdapter`, local favorite UI, `LibraryPlaylistBridge`, playback
history recording, and mailbox state changes must call the same coordinator.
Remove event-only remote favorite dispatch once the capability is connected.

- [ ] **Step 5: Register host capabilities**

Register `network.account-session` version 1 and `user-data.sync` version 1 through `CorePluginAdapter`. Do not add account tokens to `IUserSessionService::token()`.

- [ ] **Step 6: Run focused and architecture tests**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicUserDataSyncRuntimeTest QtMusicOnlineBridgeTest; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusic(UserDataSyncRuntime|OnlineBridge|ExecutionBaselineCheck)" --output-on-failure`

Expected: plugin disable leaves local writes intact; no plugin includes a host concrete runtime header.

- [ ] **Step 7: Commit**

```powershell
git add interface account_sync library_core plugincore.* qtmusic.* hostmediaactionsadapter.* tests/account_sync CMakeLists.txt
git commit -m "feat(client): bridge account user data sync"
```

### Task 10: Online Plugin Account UI and Unified Favorite State

**Files:**
- Create: `plugins/online_music/accountpanel.h`
- Create: `plugins/online_music/accountpanel.cpp`
- Modify: `plugins/online_music/onlinemusicplugin.h`
- Modify: `plugins/online_music/onlinemusicplugin.cpp`
- Modify: `plugins/online_music/onlinemusicpage.h`
- Modify: `plugins/online_music/onlinemusicpage.cpp`
- Modify: `plugins/online_music/onlinemusicplugin.json`
- Modify: `commonpage.h`
- Modify: `commonpage.cpp`
- Modify: `qtmusic_favorites.cpp`
- Modify: `library_core/libraryprojectionadapter.cpp`
- Modify: `tests/plugin_runtime/tst_onlinebridge.cpp`
- Create: `tests/ui/tst_favoritepresentation.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `network.account-session`, `user-data.sync`, `network.lan-connection`, and `host.media-actions`.
- Produces: one favorite control plus independent source, download, and sync indicators.

- [ ] **Step 1: Add plugin capability and presentation tests**

```cpp
void FavoritePresentationTest::showsFavoriteSourceAndSyncIndependently()
{
    const auto state = present(trackWithLocalAndServerSources(), true,
                               UserSyncState::Pending);
    QVERIFY(state.favoriteIcon.contains("heart-filled"));
    QVERIFY(state.sourceIcons.contains("source-local"));
    QVERIFY(state.sourceIcons.contains("source-server"));
    QVERIFY(state.syncIcon.contains("sync-pending"));
}
```

- [ ] **Step 2: Verify tests fail**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicOnlineBridgeTest QtMusicFavoritePresentationTest`

Expected: FAIL because the plugin does not consume account/sync capabilities.

- [ ] **Step 3: Add account presentation to the existing online page**

Provide login, logout, current account, pending count, retry, and error states. Do not recreate the removed host WebSocket authentication path.

- [ ] **Step 4: Implement unified favorite behavior**

Signed-out clicks create device-only favorites. Signed-in clicks update the local projection immediately and queue synchronization. Use outline/filled heart for intent, local/server icons for source, download-complete for availability, and pending/error markers for synchronization.

Add `Keep only on this device` and `Hide on this device` to the row context
menu; neither action mutates the server favorite.

- [ ] **Step 5: Update the Liked page filters and deduplication**

Add All, Local Source, and Server Source filters. Exact-linked entries display one row with both source markers and resolve playback as local original, complete cache, then server stream.

- [ ] **Step 6: Run plugin and offscreen UI tests**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicOnlineBridgeTest QtMusicFavoritePresentationTest; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusic(OnlineBridge|FavoritePresentation)Test" --output-on-failure`

Expected: account state updates without page switching and disabling the plugin does not remove local favorites.

- [ ] **Step 7: Commit**

```powershell
git add plugins/online_music commonpage.* qtmusic_favorites.cpp library_core/libraryprojectionadapter.cpp tests/plugin_runtime/tst_onlinebridge.cpp tests/ui/tst_favoritepresentation.cpp CMakeLists.txt
git commit -m "feat(plugin): add unified account favorites"
```

### Task 11: One-Time Owner Bootstrap Service

**Files:**
- Create: `QtMusicServerFastify/src/modules/bootstrap/bootstrapRepository.ts`
- Create: `QtMusicServerFastify/src/modules/bootstrap/mysqlBootstrapRepository.ts`
- Create: `QtMusicServerFastify/src/modules/bootstrap/bootstrapService.ts`
- Create: `QtMusicServerFastify/src/modules/bootstrap/bootstrapRoutes.ts`
- Create: `QtMusicServerFastify/src/modules/admin/adminRoutes.ts`
- Create: `QtMusicServerFastify/tests/bootstrapRoutes.test.ts`
- Modify: `QtMusicServerFastify/src/core/config.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/schema.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Modify: `QtMusicServerFastify/deployment/admin-cli.mjs`

**Interfaces:**
- Consumes: account repository and Argon2id password hashing.
- Produces: `/v1/bootstrap/status`, `/v1/bootstrap/owner`, and role-protected `/v1/admin/*`.

- [ ] **Step 1: Add single-use and concurrency tests**

```ts
test('exactly one concurrent bootstrap creates the owner', async () => {
  const results = await Promise.all([
    createOwner(code, 'owner-a'), createOwner(code, 'owner-b')
  ]);
  assert.equal(results.filter((r) => r.statusCode === 200).length, 1);
  assert.equal(await accounts.countOwners(), 1);
  assert.equal((await status()).initialized, true);
});
```

- [ ] **Step 2: Verify tests fail**

Run: `cd QtMusicServerFastify; pnpm test -- bootstrapRoutes.test.ts`

Expected: FAIL because bootstrap routes do not exist.

- [ ] **Step 3: Implement one-time bootstrap transaction**

Generate the bootstrap code on an uninitialized server, log it once, persist only its digest, consume it while creating the owner, and permanently close creation after success. Rate-limit attempts and write secret-free audit events.

- [ ] **Step 4: Add headless CLI support**

```text
node deployment/admin-cli.mjs bootstrap-owner \
  --server https://host:9001 --code 12345678 --username owner
```

Read the password from a hidden prompt or stdin, never a command-line argument.

- [ ] **Step 5: Run server, security, and deployment tests**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Expected: bootstrap cannot be replayed, no public registration route exists, and audit logs contain no code or password.

- [ ] **Step 6: Commit**

```powershell
git add QtMusicServerFastify/src/modules/bootstrap QtMusicServerFastify/src/modules/admin QtMusicServerFastify/src/core/config.ts QtMusicServerFastify/src/storage/mysql/schema.ts QtMusicServerFastify/src/app.ts QtMusicServerFastify/deployment/admin-cli.mjs QtMusicServerFastify/tests/bootstrapRoutes.test.ts
git commit -m "feat(server): add one-time owner bootstrap"
```

### Task 12: Administrator Plugin

**Files:**
- Create: `interface/IServerAdministrationService.h`
- Create: `account_sync/serveradministrationruntime.h`
- Create: `account_sync/serveradministrationruntime.cpp`
- Create: `plugins/admin/adminplugin.h`
- Create: `plugins/admin/adminplugin.cpp`
- Create: `plugins/admin/adminplugin.json`
- Create: `plugins/admin/adminpage.h`
- Create: `plugins/admin/adminpage.cpp`
- Create: `tests/plugin_runtime/tst_adminplugin.cpp`
- Modify: `interface/PluginCapabilities.h`
- Modify: `plugincore.h`
- Modify: `plugincore.cpp`
- Modify: `qtmusic.h`
- Modify: `qtmusic.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: paired LAN connection and account session capability.
- Produces: host `server.administration` capability and disabled-by-default administrator plugin page.

```cpp
class IServerAdministrationService {
public:
    virtual ServerAdministrationSnapshot snapshot() const = 0;
    virtual void loadBootstrapStatus(const QString& serverId) = 0;
    virtual void initializeOwner(const QString& serverId, const QString& code,
                                 const QString& username, const QString& password) = 0;
    virtual void loadUsers() = 0;
    virtual void loadDevices() = 0;
    virtual void revokeDevice(const QString& deviceId) = 0;
    virtual void setAdministrator(const QString& userId, bool enabled) = 0;
    virtual void createInvitation() = 0;
    virtual void sendInboxMessage(const AdminInboxDraft& draft) = 0;
    virtual void observe(QObject*, std::function<void()> observer) = 0;
};
```

- [ ] **Step 1: Add metadata and authorization-state tests**

```cpp
void AdminPluginTest::hidesManagementUntilOwnerSession()
{
    host.session.roles = {QStringLiteral("user")};
    QVERIFY(plugin.initialize());
    QVERIFY(!plugin.page()->managementControlsVisible());
    host.session.roles = {QStringLiteral("owner")};
    host.publishSession();
    QVERIFY(plugin.page()->managementControlsVisible());
}
```

- [ ] **Step 2: Verify tests fail**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicAdminPluginTest`

Expected: FAIL because the plugin target does not exist.

- [ ] **Step 3: Implement the pinned host administration bridge**

`ServerAdministrationRuntime` owns authenticated network requests and certificate
pinning. The plugin receives DTO snapshots and semantic commands, never bearer
or refresh token bytes.

- [ ] **Step 4: Implement bootstrap and management states**

The page first shows server initialization status. Uninitialized servers accept code, username, and password. Initialized servers expose users, devices, session revocation, invitation, inbox composition, health, and audit summaries according to returned capabilities.

- [ ] **Step 5: Register the host bridge and package without auto-enabling**

Register `PluginCapabilities::ServerAdministration` version 1 through
`CorePluginAdapter`, with the host-owned `ServerAdministrationRuntime` as its
provider. Set `defaultEnabled` to `false`, copy the DLL to `app_plugins`, include
it in installation, and use the existing Theme Runtime and Plugin Widget Host.

- [ ] **Step 6: Run plugin lifecycle and UI tests**

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicAdminPluginTest QtMusicPluginModelTest; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusic(AdminPlugin|PluginModel)Test" --output-on-failure`

Expected: non-owner access cannot invoke management; disable/reload leaves no mounted widget or request callback.

- [ ] **Step 7: Commit**

```powershell
git add interface/IServerAdministrationService.h interface/PluginCapabilities.h account_sync/serveradministrationruntime.* plugins/admin plugincore.* qtmusic.* tests/plugin_runtime/tst_adminplugin.cpp CMakeLists.txt
git commit -m "feat(plugin): add self-hosted server administration"
```

### Task 13: Remove Legacy Auth and Duplicate User Data Paths

**Files:**
- Delete: `QtMusicServerFastify/src/modules/auth/authService.ts`
- Modify: `plugins/mailbox/mailboxmodulepage.cpp`
- Modify: `QtMusicServerFastify/src/modules/favorites/favoriteRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/playlists/playlistRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/inbox/inboxRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/ws/wsRoutes.ts`
- Modify: `qtmusic_auth.cpp`
- Modify: `authsession.h`
- Modify: `authsession.cpp`
- Modify: `usersessionservice.*`
- Modify: `plugins/mailbox/*`
- Modify: `CMakeLists.txt`
- Modify: `scripts/check_execution_baseline.cmake`

**Interfaces:**
- Consumes: v1 session/sync services and host capabilities from Tasks 3 through 10.
- Produces: one account path and one client user-data projection.

- [x] **Step 1: Extend architecture guard with forbidden patterns**

```cmake
assert_tree_no_match("plugins" "CREATE[ \\t\\r\\n]+TABLE[ \\t\\r\\n]+IF[ \\t\\r\\n]+NOT[ \\t\\r\\n]+EXISTS[ \\t\\r\\n]+inbox_messages")
assert_tree_no_match("QtMusicServerFastify/src/modules" "userForToken\\(")
assert_tree_no_match("QtMusicServerFastify/src/modules" "query[^;]*user_id")
assert_file_no_match("authsession.cpp" "auth/token")
```

Add the two small reusable guard helpers to the existing baseline script before
adding the assertions; both helpers must normalize relative paths and report the
matching file in the fatal error.

- [x] **Step 2: Run guard and verify failure**

Run: `ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R QtMusicExecutionBaselineCheck --output-on-failure`

Expected: FAIL on the current plugin-local inbox database and legacy token persistence.

- [x] **Step 3: Remove legacy WebSocket registration and token interpretation**

Delete `auth.register` and old `auth.login` handling after the online plugin uses v1 sessions. Keep unrelated WebSocket events only if they have an active consumer.

- [x] **Step 4: Convert mailbox to a synchronized projection view**

The mailbox plugin reads the host user-data capability and sends read/archive intent through it. Remove `inbox.db`, `client_id`, `user_id`, and username-based recipient requests.

- [x] **Step 5: Remove plaintext remembered account tokens**

Retain only non-secret display metadata where still needed. Refresh credentials remain in `AccountCredentialStore`; access tokens stay in memory.

- [x] **Step 6: Run full client and server verification**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --output-on-failure`

Expected: all checks pass and searches find no legacy account-token or plugin-local inbox persistence.

- [x] **Step 7: Commit**

```powershell
git add -A QtMusicServerFastify qtmusic_auth.cpp authsession.* usersessionservice.* plugins/mailbox CMakeLists.txt scripts/check_execution_baseline.cmake
git commit -m "refactor(auth): remove legacy account and inbox paths"
```

### Task 14: Deployment, Degraded Mode, and End-to-End Acceptance

**Files:**
- Create: `QtMusicServerFastify/tests/accountSyncAcceptance.test.ts`
- Create: `tests/account_sync/tst_accountsynce2e.cpp`
- Modify: `QtMusicServerFastify/deployment/docker-compose.yml`
- Modify: `QtMusicServerFastify/deployment/healthcheck.mjs`
- Modify: `QtMusicServerFastify/README.md`
- Modify: `README.md`
- Modify: `docs/execution-baseline.md`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: the completed server and client account-sync vertical slice.
- Produces: documented one-command deployment and release acceptance evidence.

- [x] **Step 1: Add two-device acceptance test**

```ts
test('two paired devices converge after offline favorite and playlist edits', async () => {
  const owner = await ownerAccountClient();
  const first = await pairedAccountClient('device-a');
  const second = await pairedAccountClient('device-b');
  await first.offlineFavorite('track-1', true);
  await first.offlinePlaylistAdd('playlist-1', 'item-1', 'track-1');
  await first.offlineHistoryAppend('track-1', 42_000);
  await first.reconnectAndSync();
  const messageId = await owner.sendInbox(first.accountId, 'Welcome');
  await second.sync();
  assert.equal(second.favorite('track-1'), true);
  assert.equal(second.playlist('playlist-1').items.length, 1);
  assert.equal(second.history()[0].positionMs, 42_000);
  await second.markInboxRead(messageId);
  await first.sync();
  assert.equal(first.inbox(messageId).read, true);
});
```

Add the matching host-side persistence test in
`tst_accountsynce2e.cpp`: enqueue a favorite mutation, destroy and reopen the
SQLite-backed sync store, run synchronization against the fake HTTP endpoint,
and assert that the pending mutation is acknowledged and the projected favorite
remains visible. This verifies restart durability rather than duplicating the
server's two-device protocol test.

- [x] **Step 2: Add MySQL interruption and secret-redaction checks**

Pause MySQL after a client queues a mutation, verify media catalog health remains degraded-readable, restore MySQL, and verify the mutation converges. Scan container logs for bearer values, passwords, and bootstrap codes.

- [x] **Step 3: Update Docker health and documentation**

Health output distinguishes `alive`, `degraded`, and `ready`. Document bootstrap-code retrieval, owner creation, pairing, login, single-device revoke, backup, TLS proxying, and insecure-LAN opt-in.

- [x] **Step 4: Run complete automated acceptance**

Run: `cd QtMusicServerFastify; pnpm test; pnpm build; pnpm check:architecture`

Run: `cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --output-on-failure`

When Docker is available, run: `cd QtMusicServerFastify; docker compose -f deployment/docker-compose.yml up -d --build; node deployment/healthcheck.mjs; docker compose -f deployment/docker-compose.yml down`

Expected: all unit/integration tests pass; Docker reports ready; the client remains locally usable while server or MySQL is unavailable.

Local result (2026-09-10): server 61/61 and Qt 55/55 passed; TypeScript build,
architecture checks, and the Release client/plugin link passed. Docker was not
installed on the verification host, so Compose startup, MySQL pause/recovery,
and cross-device black-box checks remain mandatory release-host gates.

- [x] **Step 5: Record stage completion and commit**

Update Stage 7 in `docs/execution-baseline.md` with exact automated and manual checks performed.

```powershell
git add QtMusicServerFastify tests/account_sync README.md docs/execution-baseline.md CMakeLists.txt
git commit -m "test(sync): complete self-hosted account acceptance"
```

## Execution Checkpoints

- Checkpoint A after Task 3: paired guest and account-device session authentication both work.
- Checkpoint B after Task 5: server-side user-data synchronization is complete and isolated by account.
- Checkpoint C after Task 9: host projection, secure credentials, and offline replay work without UI migration.
- Checkpoint D after Task 12: online and administrator plugins expose the approved workflows.
- Checkpoint E after Task 14: legacy paths are gone and deployment acceptance is complete.

At every checkpoint, review `git diff`, test output, schema compatibility, and token redaction before continuing.
