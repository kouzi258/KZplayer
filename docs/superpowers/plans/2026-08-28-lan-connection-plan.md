# QtMusic Phase 5 LAN Connection Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a trusted LAN server connection vertical slice with HTTPS certificate pinning, one-time device pairing, mDNS/manual discovery, authenticated Range/cache requests, remote catalog projection, and offline fallback.

**Architecture:** A host-owned `LanConnectionCore` owns discovery, credentials, TLS pinning, connection state, and ephemeral request authorization. The Fastify server owns certificate identity, device registration, pairing, and route authorization. A thin first-party LAN library plugin consumes host capabilities and projects the existing server catalog into `LibraryCore`; playback and downloads continue through the existing Playback Coordinator and Media Cache.

**Tech Stack:** Qt 6 Core/Network/Sql/Widgets, Windows DNS-SD and DPAPI, CMake/CTest, Fastify 5, TypeScript 5, `better-sqlite3`, `selfsigned` 5.5.x, `bonjour-service` 1.4.x, Node test runner.

**Spec:** `docs/superpowers/specs/2026-08-28-lan-connection-design.md`

## Global Constraints

- The client remains local-first; server failure must not block local library or local playback.
- The host remains the sole owner of Playback Coordinator, Media Cache, LibraryCore, downloads, and credentials.
- Plugins never persist bearer tokens, certificate private keys, or host database handles.
- Device tokens are never written to URLs, logs, cache keys, cache manifests, task payloads, or plugin messages.
- The server main API uses HTTPS; the management listener binds only to `127.0.0.1`.
- Certificate mismatch never falls back to HTTP and never silently replaces the pin.
- Remote catalog revisions advance locally only after an entire revision has been applied atomically.
- Windows is the first production credential/discovery platform; non-Windows builds retain manual address and ephemeral credentials without blocking compilation.
- Existing public-online, upload, and mailbox plugins remain disabled by default.
- Do not freeze plugin ABI in this phase.

---

### Task 1: Persistent Server TLS Identity

**Files:**
- Create: `QtMusicServerFastify/src/security/securityTypes.ts`
- Create: `QtMusicServerFastify/src/security/serverIdentity.ts`
- Create: `QtMusicServerFastify/tests/serverIdentity.test.ts`
- Modify: `QtMusicServerFastify/src/core/config.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Modify: `QtMusicServerFastify/src/main.ts`
- Modify: `QtMusicServerFastify/package.json`
- Modify: `QtMusicServerFastify/pnpm-lock.yaml`
- Modify: `QtMusicServerFastify/.env.example`

**Interfaces:**
- Produces: `loadOrCreateServerIdentity(config: ServerIdentityConfig): Promise<ServerIdentity>`.
- Produces: `ServerIdentity { serverId, displayName, certificatePem, privateKeyPem, fingerprintSha256 }`.
- Produces: HTTPS-ready `buildApp()` result while preserving Fastify `inject()` tests.

- [ ] **Step 1: Add the failing identity tests**

Cover first creation, second-load identity stability, SHA-256 fingerprint format, certificate/key file presence, and refusal to continue when only one PEM file exists:

```ts
test('server identity is stable across restarts', async () => {
  const first = await loadOrCreateServerIdentity(config);
  const second = await loadOrCreateServerIdentity(config);
  assert.equal(second.serverId, first.serverId);
  assert.equal(second.fingerprintSha256, first.fingerprintSha256);
  assert.equal(second.certificatePem, first.certificatePem);
});

test('partial certificate state is rejected', async () => {
  await writeFile(config.certificatePath, 'broken');
  await assert.rejects(
    loadOrCreateServerIdentity(config),
    /certificate and private key must exist together/i
  );
});
```

- [ ] **Step 2: Run the focused test and verify failure**

Run: `cd QtMusicServerFastify && pnpm exec tsx --test tests/serverIdentity.test.ts`

Expected: FAIL because `serverIdentity.ts` and its exports do not exist.

- [ ] **Step 3: Add identity configuration and generation**

Add exact configuration fields:

```ts
export interface ServerIdentityConfig {
  serverIdPath: string;
  certificatePath: string;
  privateKeyPath: string;
  displayName: string;
}

export interface ServerIdentity {
  serverId: string;
  displayName: string;
  certificatePem: string;
  privateKeyPem: string;
  fingerprintSha256: string;
}
```

Generate a UUID server ID and an EC P-256 self-signed certificate with SHA-256 using async `selfsigned.generate()`. Set `notAfterDate` to ten years after creation. Write each generated file through a sibling temporary file followed by atomic rename. Compute the canonical fingerprint from `new X509Certificate(certificatePem).fingerprint256`, normalized to lowercase colon-separated hex.

Add environment variables:

```text
QTMUSIC_SERVER_NAME=QtMusic Library
QTMUSIC_SERVER_ID_PATH=data/server-id
QTMUSIC_TLS_CERT_PATH=data/tls/server-cert.pem
QTMUSIC_TLS_KEY_PATH=data/tls/server-key.pem
QTMUSIC_PUBLIC_BASE_URL=https://127.0.0.1:9001
```

- [ ] **Step 4: Start Fastify with the persistent certificate**

Create Fastify with:

```ts
const app = Fastify({
  logger: true,
  https: {
    cert: identity.certificatePem,
    key: identity.privateKeyPem
  }
});
```

Return `{ app, config, identity }` from `buildApp()`. Keep `app.inject()` usable. Update `main.ts` to listen only after identity creation succeeds and to log only `serverId`, display name, port, and fingerprint, never key material.

- [ ] **Step 5: Run server verification**

Run:

```powershell
cd QtMusicServerFastify
pnpm test
pnpm typecheck
pnpm build
```

Expected: all tests pass and TypeScript emits no errors.

- [ ] **Step 6: Commit the TLS identity slice**

```powershell
git add QtMusicServerFastify
git commit -m "feat(server): add persistent HTTPS identity"
```

---

### Task 2: Device Repository, Pairing, and Authorization

**Files:**
- Create: `QtMusicServerFastify/src/security/deviceRepository.ts`
- Create: `QtMusicServerFastify/src/security/sqlite/sqliteDeviceRepository.ts`
- Create: `QtMusicServerFastify/src/security/pairingService.ts`
- Create: `QtMusicServerFastify/src/security/deviceAuthPlugin.ts`
- Create: `QtMusicServerFastify/src/modules/connection/connectionRoutes.ts`
- Create: `QtMusicServerFastify/tests/deviceRepository.test.ts`
- Create: `QtMusicServerFastify/tests/pairingRoutes.test.ts`
- Modify: `QtMusicServerFastify/src/core/config.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Modify: `QtMusicServerFastify/scripts/checkArchitecture.ts`

**Interfaces:**
- Consumes: `ServerIdentity` from Task 1.
- Produces: `DeviceRepository`, `PairingService`, and Fastify `request.deviceIdentity`.
- Produces: `POST /connection/pair` and `GET /connection/info`.
- Produces: `PairingService.issueCode()` for the local management listener.

- [ ] **Step 1: Write repository and pairing tests**

Use a temporary SQLite file and fake clock. Assert token plaintext is absent from every database text field:

```ts
const issued = pairing.issueCode();
const paired = await pairing.claim({
  code: issued.code,
  deviceId: 'device-a',
  displayName: 'Living room PC',
  protocolVersion: 1,
  remoteAddress: '192.168.1.9'
});
assert.match(paired.token, /^[A-Za-z0-9_-]{40,}$/);
assert.equal(await repository.authenticate(paired.token), 'device-a');
assert.equal(await repository.containsPlaintext(paired.token), false);
await assert.rejects(() => pairing.claim(sameRequest), /expired or already used/i);
```

Add route assertions for missing bearer `401`, revoked bearer `401`, valid bearer `200`, expired code `409`, and rate-limited failures `429`.

- [ ] **Step 2: Run focused tests and verify failure**

Run: `cd QtMusicServerFastify && pnpm exec tsx --test tests/deviceRepository.test.ts tests/pairingRoutes.test.ts`

Expected: FAIL because the security repository and routes are missing.

- [ ] **Step 3: Implement the SQLite device repository**

The security database owns only these tables:

```sql
CREATE TABLE IF NOT EXISTS devices (
  device_id TEXT PRIMARY KEY,
  display_name TEXT NOT NULL,
  token_hash TEXT NOT NULL UNIQUE,
  token_hint TEXT NOT NULL,
  created_at_ms INTEGER NOT NULL,
  last_seen_at_ms INTEGER NOT NULL,
  revoked_at_ms INTEGER
);
CREATE INDEX IF NOT EXISTS idx_devices_token_hash
  ON devices(token_hash);
```

Hash tokens as SHA-256 over `qtmusic-device-token-v1\0${token}`. Generate tokens from 32 random bytes encoded as base64url. Repository methods are:

```ts
interface DeviceRepository {
  register(input: RegisterDeviceInput): Promise<DeviceRecord>;
  authenticate(token: string, nowMs: number): Promise<DeviceIdentity | null>;
  list(): Promise<DeviceRecord[]>;
  revoke(deviceId: string, revokedAtMs: number): Promise<boolean>;
  close(): Promise<void>;
}
```

- [ ] **Step 4: Implement the bounded pairing state machine**

`PairingService` keeps only one active code in memory. `issueCode()` invalidates the previous code, generates six decimal digits, and sets `expiresAtMs = now + 300000`. `claim()` atomically consumes the matching code before awaiting repository I/O. Limit failed claims to five attempts per remote address per rolling five-minute window.

Return one generic rejection for wrong, expired, or already-used codes. Never log the code or token.

- [ ] **Step 5: Add route authorization**

Decorate each route with `config: { publicConnectionRoute: true }` only for `/health`, `/connection/info`, and `/connection/pair`. The `onRequest` hook rejects all other routes without a valid `Authorization: Bearer <token>` header and decorates the request with:

```ts
interface DeviceIdentity {
  deviceId: string;
  displayName: string;
}
```

Register this hook before catalog/media/business routes. Extend the server architecture check so SQL DDL is allowed only in the catalog repository, frozen MySQL schema, and the new device repository.

- [ ] **Step 6: Update existing route tests to pair first**

Add a shared helper in `QtMusicServerFastify/tests/testDevice.ts`:

```ts
export async function pairTestDevice(app: FastifyInstance, pairing: PairingService) {
  const { code } = pairing.issueCode();
  const response = await app.inject({
    method: 'POST',
    url: '/connection/pair',
    payload: { code, deviceId: 'test-device', displayName: 'Tests', protocolVersion: 1 }
  });
  return `Bearer ${response.json().payload.token}`;
}
```

Use the returned header in catalog, Range, upload, inbox, tag, theme, favorite, playlist, and WebSocket HTTP setup tests.

- [ ] **Step 7: Run all server checks**

Run:

```powershell
cd QtMusicServerFastify
pnpm test
pnpm typecheck
pnpm build
pnpm check:architecture
```

Expected: all checks pass; unauthenticated catalog and media requests return `401`.

- [ ] **Step 8: Commit the pairing slice**

```powershell
git add QtMusicServerFastify
git commit -m "feat(server): add device pairing and route authorization"
```

---

### Task 3: Local Management Listener and mDNS Publisher

**Files:**
- Create: `QtMusicServerFastify/src/admin/adminApp.ts`
- Create: `QtMusicServerFastify/src/admin/adminPage.ts`
- Create: `QtMusicServerFastify/src/discovery/mdnsPublisher.ts`
- Create: `QtMusicServerFastify/tests/adminApp.test.ts`
- Create: `QtMusicServerFastify/tests/mdnsPublisher.test.ts`
- Modify: `QtMusicServerFastify/src/core/config.ts`
- Modify: `QtMusicServerFastify/src/main.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Modify: `QtMusicServerFastify/package.json`
- Modify: `QtMusicServerFastify/pnpm-lock.yaml`
- Modify: `QtMusicServerFastify/.env.example`

**Interfaces:**
- Consumes: `ServerIdentity`, `DeviceRepository`, and `PairingService`.
- Produces: `buildAdminApp(context)` and `MdnsPublisher.start()/stop()`.
- Produces: local code generation, device list, and revoke commands.

- [ ] **Step 1: Write listener and publisher tests**

Inject into the admin app to verify code generation, device listing, revocation, escaped display names, and no token/key leakage. Test the publisher through a fake Bonjour factory:

```ts
assert.deepEqual(published, {
  name: 'QtMusic Library',
  type: 'qtmusic',
  protocol: 'tcp',
  port: 9001,
  txt: { serverId: identity.serverId, name: identity.displayName, protocol: '1', tls: 'required', port: '9001' }
});
```

- [ ] **Step 2: Run focused tests and verify failure**

Run: `cd QtMusicServerFastify && pnpm exec tsx --test tests/adminApp.test.ts tests/mdnsPublisher.test.ts`

Expected: FAIL because admin and discovery modules do not exist.

- [ ] **Step 3: Implement the local management app**

Serve one static HTML page with POST actions protected by a random per-process CSRF value embedded in the page. Endpoints:

```text
GET  /                     local management HTML
POST /api/pairing-code     issue a new five-minute code
GET  /api/devices          list device metadata without hashes
POST /api/devices/:id/revoke
```

Bind this app only with `host: '127.0.0.1'`. Reject requests whose socket local address is not loopback even if a proxy forwards a loopback Host header. The page displays the short certificate fingerprint and never returns the private key, token hash, or pairing code in logs.

- [ ] **Step 4: Implement mDNS lifecycle**

Use `bonjour-service` and publish `type: 'qtmusic'`, `protocol: 'tcp'`. `stop()` must call `service.stop()`, `unpublishAll()`, and `destroy()` exactly once. Convert multicast socket errors into warnings so the HTTPS server remains available for manual addresses.

- [ ] **Step 5: Coordinate startup and shutdown**

`main.ts` starts the main HTTPS app, then local admin app, then mDNS. On startup failure, close anything already started. On `SIGINT`/`SIGTERM`, stop mDNS and close both Fastify instances before exiting.

Add:

```text
QTMUSIC_ADMIN_PORT=9002
QTMUSIC_MDNS_ENABLED=true
QTMUSIC_PROTOCOL_VERSION=1
```

- [ ] **Step 6: Run server verification**

Run: `cd QtMusicServerFastify && pnpm test && pnpm typecheck && pnpm build && pnpm check:architecture`

Expected: all checks pass; mDNS failures do not fail server startup.

- [ ] **Step 7: Commit management and discovery**

```powershell
git add QtMusicServerFastify
git commit -m "feat(server): add local pairing admin and mDNS"
```

---

### Task 4: Host LAN Connection Core

**Files:**
- Create: `lan_connection/lanconnectiontypes.h`
- Create: `lan_connection/lancredentialstore.h`
- Create: `lan_connection/lancredentialstore.cpp`
- Create: `lan_connection/landiscoverysource.h`
- Create: `lan_connection/manualdiscoverysource.h`
- Create: `lan_connection/manualdiscoverysource.cpp`
- Create: `lan_connection/windowsdnssdsource.h`
- Create: `lan_connection/windowsdnssdsource.cpp`
- Create: `lan_connection/lanconnectionservice.h`
- Create: `lan_connection/lanconnectionservice.cpp`
- Create: `interface/ILanConnectionService.h`
- Create: `tests/lan_connection/tst_lancredentialstore.cpp`
- Create: `tests/lan_connection/tst_landiscovery.cpp`
- Create: `tests/lan_connection/tst_lanconnectionservice.cpp`
- Modify: `interface/PluginCapabilities.h`
- Modify: `CMakeLists.txt`
- Modify: `config.example.ini`

**Interfaces:**
- Produces: capability `network.lan-connection` implementing `ILanConnectionService`.
- Produces: `LanRequestContext requestContext(const QString& serverId) const` containing headers and pinned fingerprint only in memory.
- Produces: manual and Windows DNS-SD discovery adapters.
- Produces: DPAPI and ephemeral credential-store adapters.

- [ ] **Step 1: Write failing type, discovery, and credential tests**

Define expected public types in the tests:

```cpp
struct LanServerCandidate {
    QString serverId;
    QString displayName;
    QList<QUrl> addresses;
    int protocolVersion = 0;
    bool tlsRequired = true;
    QDateTime expiresAtUtc;
};

struct LanRequestContext {
    QString serverId;
    QByteArray bearerToken;
    QByteArray certificateSha256;
    bool isValid() const;
};
```

Test manual address normalization, mDNS duplicate merge by `serverId`, stale candidate expiry, protocol mismatch state, credential delete, corrupted DPAPI blob rejection, and that serialized settings never contain the plaintext token.

- [ ] **Step 2: Register tests and verify failure**

Add `QtMusicLanConnectionCore` and three CTest executables. Run:

```powershell
cmake --build build --config Release --target QtMusicLanConnectionTests
ctest --test-dir build -C Release -R "Lan(Connection|Discovery|Credential)" --output-on-failure
```

Expected: configure or compile fails because production types are absent.

- [ ] **Step 3: Implement credential adapters**

`LanCredentialStore` is a small strategy owned by `LanConnectionService`:

```cpp
class ILanCredentialStore {
public:
    virtual ~ILanCredentialStore() = default;
    virtual bool save(const LanServerCredential&, QString*) = 0;
    virtual std::optional<LanServerCredential> load(const QString&, QString*) const = 0;
    virtual bool remove(const QString&, QString*) = 0;
};
```

Implement `DpapiLanCredentialStore` with `CryptProtectData`/`CryptUnprotectData`; link `Crypt32` only on Windows. Persist a JSON envelope containing server ID, address, fingerprint, and base64 DPAPI ciphertext. Implement `EphemeralLanCredentialStore` for non-Windows or explicitly nonpersistent sessions; it stores credentials only in process memory and reports that persistence is unavailable.

- [ ] **Step 4: Implement discovery adapters**

`ManualLanDiscoverySource` normalizes missing schemes to `https`, rejects userinfo/query/fragment, and defaults the port to `9001`.

On Windows, `WindowsDnsSdSource` uses `DnsServiceBrowse` for `_qtmusic._tcp.local`, resolves SRV/TXT records with `DnsServiceResolve`, emits candidates, and cancels browse/resolve handles during shutdown. Build the source only under `WIN32`; other platforms compile with manual discovery alone.

- [ ] **Step 5: Implement connection and pinning state**

Expose states exactly matching the design and signals:

```cpp
class ILanConnectionService {
public:
    virtual QList<LanServerCandidate> candidates() const = 0;
    virtual void addManualAddress(const QUrl& address) = 0;
    virtual void connectToServer(const QString& serverId) = 0;
    virtual void pair(const QString& serverId, const QString& code,
                      bool acceptObservedFingerprint) = 0;
    virtual void forget(const QString& serverId) = 0;
    virtual LanRequestContext requestContext(const QString& serverId) const = 0;
};
```

The production adapter performs `/connection/info` and `/connection/pair` requests. It handles self-signed TLS errors only inside the active connection attempt, extracts SHA-256 from the actual peer certificate, and calls `ignoreSslErrors()` only when the observed certificate matches an accepted first-pair fingerprint or the stored pin. The disabled adapter reports `Disabled` and rejects all operations without constructing a network manager.

Use capped reconnect delays of 1, 2, 5, 10, 30, and 60 seconds. User retry resets the delay once. Certificate mismatch and protocol mismatch do not auto-retry.

- [ ] **Step 6: Verify the host core**

Run the three focused CTests and the execution baseline guard. Expected: all pass, including token-not-serialized and pin-mismatch cases.

- [ ] **Step 7: Commit the host connection core**

```powershell
git add lan_connection interface CMakeLists.txt config.example.ini tests/lan_connection
git commit -m "feat(client): add trusted LAN connection core"
```

---

### Task 5: Ephemeral Authorization Through Probe, Cache, and Download

**Files:**
- Create: `lan_connection/pinnedrequestpolicy.h`
- Create: `lan_connection/pinnedrequestpolicy.cpp`
- Modify: `interface/HostMediaTrack.h`
- Modify: `playbackqueue.h`
- Modify: `playablemedia.h`
- Modify: `hostmediaactionsadapter.h`
- Modify: `hostmediaactionsadapter.cpp`
- Modify: `httpmediaprobe.h`
- Modify: `httpmediaprobe.cpp`
- Modify: `mediasourceresolver.h`
- Modify: `mediasourceresolver.cpp`
- Modify: `media_cache/mediacachetypes.h`
- Modify: `media_cache/remoterangefetcher.h`
- Modify: `media_cache/remoterangefetcher.cpp`
- Modify: `media_cache/mediacachegateway.cpp`
- Modify: `media_cache/mediacacheworker.cpp`
- Modify: `downloadruntime.h`
- Modify: `downloadruntime.cpp`
- Modify: `playbackcoordinatorruntime.cpp`
- Create: `tests/lan_connection/tst_pinnedrequestpolicy.cpp`
- Modify: `tests/media_cache/tst_mediacacheintegration.cpp`
- Modify: `tests/media_cache/tst_cachemanifest.cpp`
- Modify: `tests/media_cache/tst_mediacachekey.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `ILanConnectionService::requestContext(serverId)` from Task 4.
- Produces: opaque `requestContextId` from plugin intent to host.
- Produces: in-memory `LanRequestContext` copied through probe and cache requests but excluded from all serialization.

- [ ] **Step 1: Write failing authorization propagation tests**

Extend the external Range origin to require `Authorization: Bearer test-token`. Add tests proving:

```cpp
QCOMPARE(origin.authorizationHeaders(),
         QList<QByteArray>{QByteArrayLiteral("Bearer test-token")});
QVERIFY(!manifestJson.contains("test-token"));
QVERIFY(!cacheKey.contains(QStringLiteral("test-token")));
QVERIFY(!taskPayload.contains(QStringLiteral("test-token")));
```

Test that a wrong peer fingerprint aborts before accepting response bytes and maps to `AuthenticationRequired` or a dedicated certificate error, while a matching pin permits self-signed TLS only for that reply.

- [ ] **Step 2: Run focused tests and verify failure**

Run CTests for `PinnedRequestPolicy`, `MediaCacheIntegration`, `CacheManifest`, and `MediaCacheKey`.

Expected: FAIL because requests have no context and the protected origin returns `401`.

- [ ] **Step 3: Carry an opaque context ID through plugin intent**

Add `QString requestContextId` to `HostMediaTrack`, `PlaybackQueueItem`, and persisted task payloads. It is a nonsecret server ID. `HostMediaActionsAdapter` and `DownloadRuntime` resolve it through `ILanConnectionService` immediately before probing or cache work.

Add `LanRequestContext requestContext` only to in-memory `PlayableMedia`, `HttpProbeRequest`, `CacheMediaSource`, and `RemoteRangeRequest`. Do not add it to manifest JSON, cache index columns, playback history, playlists, or task payloads.

- [ ] **Step 4: Centralize request mutation and TLS checks**

`PinnedRequestPolicy` provides:

```cpp
static void applyHeaders(QNetworkRequest& request,
                         const LanRequestContext& context);
static void attachTlsGuard(QNetworkReply* reply,
                           const LanRequestContext& context,
                           QObject* lifetime,
                           std::function<void(QString)> reject);
```

It adds the bearer header and compares `peerCertificate().digest(QCryptographicHash::Sha256)` in constant time. It never logs headers. It ignores only certificate errors on the reply whose digest exactly matches the context pin.

- [ ] **Step 5: Integrate probe and cache fetches**

Update `QtHttpMediaProbe` and `RemoteRangeFetcher` to apply the shared policy before dispatch. Preserve Range, If-Range, redirect, ETag, and error classification behavior. `MediaCacheGateway::sourceFor()` copies the in-memory context but leaves `MediaCacheIdentity` unchanged.

- [ ] **Step 6: Integrate downloads without serializing secrets**

The persistent cache-export task stores `requestContextId`. When a task starts or resumes, `DownloadRuntime` resolves a fresh `LanRequestContext`; revoked/offline credentials explicitly fail the task. Do not retain the old `m_bearerToken` string. Remove `setBearerToken()` after all call sites use the connection service.

- [ ] **Step 7: Run cache and playback checks**

Run:

```powershell
cmake --build build --config Release
ctest --test-dir build -C Release -R "PinnedRequest|MediaCache|Playback" --output-on-failure
cmake -DQTMUSIC_SOURCE_DIR="$PWD" -P scripts/check_execution_baseline.cmake
```

Expected: protected Range playback and export succeed; secrets are absent from persistent artifacts; local-file tests remain unchanged.

- [ ] **Step 8: Commit request authorization**

```powershell
git add lan_connection interface media_cache tests CMakeLists.txt *.cpp *.h
git commit -m "feat(client): authorize probe cache and download requests"
```

---

### Task 6: Atomic Remote Catalog Projection Into LibraryCore

**Files:**
- Create: `library_core/remotecatalogtypes.h`
- Create: `library_core/remotecatalogprojection.cpp`
- Create: `library_core/remotecatalogprojection.h`
- Create: `lan_connection/lancatalogclient.h`
- Create: `lan_connection/lancatalogclient.cpp`
- Create: `tests/library_core/tst_remotecatalogprojection.cpp`
- Create: `tests/lan_connection/tst_lancatalogclient.cpp`
- Modify: `library_core/librarytypes.h`
- Modify: `library_core/librarycore.h`
- Modify: `library_core/librarycore.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: authenticated LAN request contexts from Task 4.
- Consumes: stage-four `/catalog/snapshot` and `/catalog/changes` payloads.
- Produces: `RemoteCatalogProjection::applySnapshot()` and `applyRevision()`.
- Produces: server-backed `LibraryRootKind::Remote` entries in the existing `library.db`.

- [ ] **Step 1: Write failing projection tests**

Use one temporary `library.db` and assert:

- A snapshot creates one remote root and entries with stable server/media IDs.
- Reapplying a snapshot is idempotent.
- Two pages in revision 7 do not advance the stored revision until both are applied.
- A failed second page rolls back the whole revision.
- Tombstones mark/remove entries without deleting favorites, playlists, or history snapshots.
- `markServerOffline()` retains entries with `available=false`.
- Reconnect at the last committed revision applies only missing changes.

- [ ] **Step 2: Run focused tests and verify failure**

Run: `ctest --test-dir build -C Release -R "RemoteCatalog|LanCatalog" --output-on-failure`

Expected: FAIL because remote root kinds and projection APIs are absent.

- [ ] **Step 3: Extend the existing schema only inside LibraryCore**

Add `LibraryRootKind::Remote`. Extend `library_roots` with `server_id`, `catalog_revision`, and `protocol_version` through the existing versioned migration in `librarycore.cpp`. Do not create a second database or put DDL in the LAN plugin.

Define:

```cpp
struct RemoteCatalogEntry {
    QString mediaId;
    QString versionTag;
    QString title;
    QString artist;
    QString album;
    QUrl streamUrl;
    QUrl downloadUrl;
    QString coverUrl;
    QString lyricUrl;
    qint64 durationMs = 0;
    qint64 fileSize = -1;
    QString contentType;
    QString etag;
};
```

Asset identity is deterministic from `serverId + mediaId + versionTag`; entry identity is deterministic from `serverId + mediaId`. A new version updates the asset link without changing the entry ID.

- [ ] **Step 4: Implement atomic snapshot and revision application**

`applySnapshot()` and `applyRevision()` run in explicit SQLite transactions. `applyRevision()` requires `baseRevision == storedRevision` and advances the root revision only after all pages for one revision validate and write successfully. Tombstones remove the remote entry row only after preserving user-facing playlist/history snapshots already stored by existing modules.

- [ ] **Step 5: Implement the authenticated catalog client**

`LanCatalogClient` requests snapshot or changes, applies `PinnedRequestPolicy`, validates envelope shape, protocol version, monotonically increasing revisions, complete-revision page boundaries, and stable server ID. It emits immutable page values and never writes the database itself.

- [ ] **Step 6: Run library and catalog tests**

Run:

```powershell
cmake --build build --config Release
ctest --test-dir build -C Release -R "LibraryCore|RemoteCatalog|LanCatalog" --output-on-failure
cmake -DQTMUSIC_SOURCE_DIR="$PWD" -P scripts/check_execution_baseline.cmake
```

Expected: all local library behavior remains green and remote revisions are atomic.

- [ ] **Step 7: Commit remote projection**

```powershell
git add library_core lan_connection tests CMakeLists.txt
git commit -m "feat(library): project authenticated LAN catalogs"
```

---

### Task 7: First-Party LAN Library Plugin and Host Wiring

**Files:**
- Create: `plugins/lan_library/lanlibraryplugin.json`
- Create: `plugins/lan_library/lanlibraryplugin.h`
- Create: `plugins/lan_library/lanlibraryplugin.cpp`
- Create: `plugins/lan_library/lanlibrarypage.h`
- Create: `plugins/lan_library/lanlibrarypage.cpp`
- Create: `plugins/lan_library/lanlibrarypage.ui`
- Create: `plugins/lan_library/lanlibrarymodel.h`
- Create: `plugins/lan_library/lanlibrarymodel.cpp`
- Modify: `interface/PluginCapabilities.h`
- Modify: `plugincore.h`
- Modify: `plugincore.cpp`
- Modify: `main.cpp`
- Modify: `qtmusic.h`
- Modify: `qtmusic.cpp`
- Modify: `CMakeLists.txt`
- Modify: `scripts/check_execution_baseline.cmake`
- Create: `tests/lan_connection/tst_lanlibrarymodel.cpp`

**Interfaces:**
- Consumes: host capability `network.lan-connection` and existing `IHostMediaActions`.
- Consumes: projected remote tracks from `LibraryCore`.
- Produces: a plugin-hosted page under the online-music navigation group.

- [ ] **Step 1: Write the model and capability tests**

Test the page model without network or widgets: discovered/paired/offline server grouping, search filtering, `requestContextId == serverId`, play intent, and disabled-capability presentation. Add an architecture assertion that plugin source contains no `QNetworkAccessManager`, `PlaybackCoordinator`, `MediaCacheGateway`, SQL DDL, bearer token persistence, or VLC symbols.

- [ ] **Step 2: Register the plugin target and verify failure**

Add the target, app-plugin copy/install rules, and test target. Run the plugin target build.

Expected: FAIL because plugin source and UI files do not exist.

- [ ] **Step 3: Expose the host capability**

Create one production `LanConnectionService` in `main.cpp` after user-data and LibraryCore startup. Register it in `BasicPluginCore::hostCapability()` under:

```cpp
inline const QString LanConnection =
    QStringLiteral("network.lan-connection");
```

When LAN support is disabled or unavailable, register `DisabledLanConnectionService`, preserving a stable capability object and explicit UI state.

- [ ] **Step 4: Implement the plugin page**

The Qt Designer page contains:

- discovered and remembered server list,
- manual HTTPS address input,
- connect/forget actions,
- six-digit pairing input,
- observed fingerprint confirmation,
- connection state and structured error text,
- remote song list with play, download, and favorite commands.

Use object properties and existing Theme Runtime tokens; do not embed fixed colors in the `.ui` file. The plugin metadata is:

```json
{
  "id": "qt_music.lan_library",
  "name": "局域网音乐",
  "version": "0.1.0",
  "description": "Discover, pair with and browse trusted QtMusic LAN servers.",
  "author": "QtMusic",
  "capabilities": ["music.lan-source"],
  "defaultEnabled": true,
  "navigationPlacement": "online_music",
  "requiresSession": false
}
```

- [ ] **Step 5: Submit only host intents**

Map projected tracks to `HostMediaTrack`, setting `requestContextId` to the stable server ID. Call only `IHostMediaActions::playQueue`, `download`, and `setFavoriteProjection`. The plugin does not create network managers, databases, playback coordinators, or caches.

- [ ] **Step 6: Build and run architecture checks**

Run:

```powershell
cmake --build build --config Release --target QtMusic QtMusicLanLibraryPlugin
ctest --test-dir build -C Release -R "LanLibrary|ExecutionBaseline" --output-on-failure
cmake -DQTMUSIC_SOURCE_DIR="$PWD" -P scripts/check_execution_baseline.cmake
```

Expected: plugin loads through the existing widget host and the architecture guard rejects forbidden ownership patterns.

- [ ] **Step 7: Commit the plugin vertical slice**

```powershell
git add plugins/lan_library interface plugincore.* main.cpp qtmusic.* CMakeLists.txt scripts tests/lan_connection
git commit -m "feat(plugin): add trusted LAN library page"
```

---

### Task 8: Independent-Process Acceptance Harness and Baseline Update

**Files:**
- Create: `tests/lan_connection/lan_server_process.h`
- Create: `tests/lan_connection/lan_server_process.cpp`
- Create: `tests/lan_connection/tst_lanconnectionintegration.cpp`
- Create: `QtMusicServerFastify/scripts/smokeLanConnection.ts`
- Modify: `QtMusicServerFastify/package.json`
- Modify: `CMakeLists.txt`
- Modify: `scripts/check_execution_baseline.cmake`
- Modify: `docs/execution-baseline.md`
- Modify: `README.md`

**Interfaces:**
- Consumes: every phase-five server/client component.
- Produces: a reproducible real-process acceptance test and updated phase status.

- [ ] **Step 1: Add the failing process integration test**

Launch the built Node server with a temporary data root and random main/admin ports. Drive these operations through real sockets:

1. Read the local admin endpoint and issue a code.
2. Pair one client and capture the actual peer fingerprint.
3. Fetch catalog snapshot with the device token.
4. HEAD and Range-fetch one media file through the real HTTPS socket.
5. Cache the complete media, stop the server, and obtain an offline lease.
6. Verify an uncached media request fails as server unavailable.
7. Restart with the same certificate and token, add a catalog change, and resume from the last revision.
8. Replace the certificate files and verify the client reports `CertificateMismatch` without sending its token.

- [ ] **Step 2: Run the process test and verify failure**

Run: `ctest --test-dir build -C Release -R LanConnectionIntegration --output-on-failure`

Expected: FAIL until process startup, pairing, authenticated Range, and reconnect behavior are fully wired.

- [ ] **Step 3: Implement deterministic server process control**

`LanServerProcess` selects free loopback ports, writes a temporary `.env`, starts `node dist/main.js`, waits for `/health`, captures stdout/stderr with token redaction, and always terminates the process in its destructor. Tests set `QTMUSIC_MDNS_ENABLED=false`; mDNS behavior remains covered by Task 3 unit tests because multicast cannot perfectly reproduce a real LAN in-process.

- [ ] **Step 4: Add server smoke command**

`pnpm smoke:lan` runs `smokeLanConnection.ts`, creates temporary media and data directories, performs pairing and authenticated Range requests, then deletes its temporary root in `finally`. It prints only statuses, revision numbers, byte counts, and fingerprint prefixes.

- [ ] **Step 5: Run the complete verification matrix**

Run:

```powershell
cd QtMusicServerFastify
pnpm test
pnpm typecheck
pnpm build
pnpm check:architecture
pnpm smoke:lan
cd ..
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake -DQTMUSIC_SOURCE_DIR="$PWD" -P scripts/check_execution_baseline.cmake
```

Expected: every command succeeds. Inspect generated logs and SQLite text values for pairing codes, bearer tokens, and private keys; none may appear.

- [ ] **Step 6: Update documentation and phase status**

Document server TLS/admin/mDNS variables, first pairing, device revocation, manual address fallback, and certificate mismatch recovery. Mark phase five source implementation complete while explicitly retaining real multi-NIC, packet-loss, standby CPU, and first-release black-box gates.

- [ ] **Step 7: Commit the completed phase**

```powershell
git add tests QtMusicServerFastify CMakeLists.txt scripts docs README.md
git commit -m "test: verify phase 5 LAN connection vertical slice"
```

---

## Plan Self-Review Result

- Every stage-five spec requirement maps to Tasks 1 through 8.
- Pairing, pinning, mDNS/manual discovery, request authorization, remote projection, offline cache, UI, and process verification each have an explicit failing-test-first cycle.
- No plugin owns a network credential store, player, cache, or database.
- The bearer token travels only in `LanRequestContext`, never in stable IDs or persisted structures.
- Existing public-online/upload/mailbox plugins remain outside this phase and disabled.
- Transcoding and ABI freeze remain deferred to phase six.
