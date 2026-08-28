# QtMusic Hybrid Chunk Media Cache Implementation Plan

Date: 2026-07-28
Status: Ready
Design:
`docs/superpowers/specs/2026-07-28-hybrid-chunk-media-cache-design.md`

## 1. Delivery Strategy

The cache is introduced behind the current playback contracts. Until the
loopback gateway and resolver integration are complete, VLC continues to receive
the original local or HTTP URL.

Implementation is split into ten stages. Each stage has a narrow dependency
surface and can be inspected independently. Runtime activation happens only in
stage 7.

Per project workflow, Codex edits source and performs static inspection only.
The user compiles and runs tests.

## 2. Target Module Layout

```text
media_cache/
  mediacacheconfig.h/.cpp
  mediacachetypes.h
  mediacachekey.h/.cpp
  httpbyterange.h/.cpp
  chunklayout.h/.cpp
  memorychunkcache.h/.cpp
  cachemanifest.h/.cpp
  diskchunkstore.h/.cpp
  cacheindex.h/.cpp
  remoterangefetcher.h/.cpp
  loopbackstreamserver.h/.cpp
  mediacacheworker.h/.cpp
  mediacachegateway.h/.cpp
  cachejanitor.h/.cpp
  nexttrackprefetcher.h/.cpp

tests/media_cache/
  tst_mediacachekey.cpp
  tst_httpbyterange.cpp
  tst_chunklayout.cpp
  tst_memorychunkcache.cpp
  tst_cachemanifest.cpp
  tst_diskchunkstore.cpp
  tst_cacheindex.cpp
  fakerangeorigin.h/.cpp
  tst_remoterangefetcher.cpp
  tst_loopbackstreamserver.cpp
  tst_mediacachegateway.cpp
  tst_offlinecachefallback.cpp
  tst_nexttrackprefetcher.cpp
  tst_cachejanitor.cpp
```

`MediaCacheGateway` is the only cache type visible to playback orchestration.
Storage, sockets, network replies, SQLite connections, manifests, and chunk
paths remain private to `media_cache`.

## 3. Stage 1: Configuration, Value Types, and Pure Layout

### Files

Create:

- `media_cache/mediacacheconfig.h`
- `media_cache/mediacacheconfig.cpp`
- `media_cache/mediacachetypes.h`
- `media_cache/mediacachekey.h`
- `media_cache/mediacachekey.cpp`
- `media_cache/httpbyterange.h`
- `media_cache/httpbyterange.cpp`
- `media_cache/chunklayout.h`
- `media_cache/chunklayout.cpp`
- `tests/media_cache/tst_mediacachekey.cpp`
- `tests/media_cache/tst_httpbyterange.cpp`
- `tests/media_cache/tst_chunklayout.cpp`

Modify:

- `runtimeconfig.h`
- `runtimeconfig.cpp`
- `config.example.ini`
- `CMakeLists.txt`

The CMake change adds optional Qt Test targets behind `BUILD_TESTING`. Missing
Qt Test support must not prevent the application target from configuring.

### Contracts

Add `MediaCacheConfig`:

```cpp
struct MediaCacheConfig
{
    bool enabled = true;
    qint64 diskLimitBytes = 2048LL * 1024 * 1024;
    qint64 memoryLimitBytes = 64LL * 1024 * 1024;
    qint64 chunkSizeBytes = 512LL * 1024;
    qint64 maxMergedFetchBytes = 4LL * 1024 * 1024;
    int partialTtlDays = 7;
    int completeTtlDays = 30;
    int cleanupIntervalMinutes = 30;
    QString rootPath;
};
```

`RuntimeConfig` reads `[MediaCache]`, clamps unsafe values, and resolves the
cache root under the application data directory unless explicitly configured.
No UI settings are added.

Add value types:

```text
MediaCacheIdentity
ChunkKey
ByteSpan
ChunkSlice
ChunkDescriptor
CacheEntrySummary
```

`MediaCacheKey::fromIdentity()` uses a versioned, length-delimited UTF-8
encoding and SHA-256.

`HttpByteRange` is a pure parser for:

- absent, closed, open-ended, and suffix request ranges;
- invalid, unsatisfiable, and multipart requests;
- `Content-Range` response validation.

The loopback server and remote fetcher consume normalized parser values and do
not perform their own byte arithmetic.

`ChunkLayout` is a pure value object that:

- Calculates chunk count and final chunk length.
- Maps one normalized byte range to ordered chunk slices.
- Calculates aligned fetch ranges.
- Merges adjacent missing chunks up to the configured limit.
- Rejects invalid sizes, indices, and arithmetic overflow.

### Static Acceptance

- No network, file, SQLite, QObject, or VLC dependency in cache-key and layout
  modules.
- Query strings and origin URLs are not inputs to cache-key serialization.
- CMake lists every new source explicitly.

## 4. Stage 2: Bounded Memory Chunk Cache

### Files

Create:

- `media_cache/memorychunkcache.h`
- `media_cache/memorychunkcache.cpp`
- `tests/media_cache/tst_memorychunkcache.cpp`

Modify:

- `CMakeLists.txt`

### Contracts

`MemoryChunkCache` stores immutable `QByteArray` chunk values keyed by
`ChunkKey`.

Required operations:

```text
lookup(key)
insert(key, bytes)
pin(key)
unpin(key)
removeEntry(cacheKey)
clear()
stats()
```

Implementation uses a byte-bounded LRU:

- Hits refresh recency.
- Inserts evict unpinned least-recently-used items.
- Pinned values survive eviction until released.
- Oversized values bypass insertion.
- Replacing a key updates the byte total exactly once.

The first implementation is thread-confined to `MediaCacheWorker`; it does not
add internal locks until another owning thread is required.

### Static Acceptance

- Capacity uses `qint64`.
- Pin counts cannot underflow.
- No callback executes while internal containers are being mutated.
- Memory ownership is explicit and no raw byte pointer escapes.

## 5. Stage 3: Manifest and Atomic Disk Chunk Store

### Files

Create:

- `media_cache/cachemanifest.h`
- `media_cache/cachemanifest.cpp`
- `media_cache/diskchunkstore.h`
- `media_cache/diskchunkstore.cpp`
- `tests/media_cache/tst_cachemanifest.cpp`
- `tests/media_cache/tst_diskchunkstore.cpp`

Modify:

- `CMakeLists.txt`

### Contracts

`CacheManifest` owns schema validation and JSON serialization. It validates:

- Schema version and cache key.
- Positive file and chunk sizes.
- Exact chunk count.
- Bitmap length.
- Per-chunk expected length and SHA-256.
- Stored-byte total and complete flag consistency.

`DiskChunkStore` owns all cache paths. Callers provide cache keys and chunk
indices, never arbitrary paths.

Required operations:

```text
loadManifest(cacheKey)
createManifest(identity, mediaDescription, chunkSize)
readVerifiedChunk(cacheKey, chunkIndex)
commitChunk(cacheKey, chunkIndex, bytes)
touch(cacheKey, utc)
removeEntry(cacheKey)
scanManifests()
discardInterruptedParts()
```

Chunk commit writes `.part`, flushes, closes, calculates or verifies SHA-256,
renames atomically, then atomically replaces the manifest.

### Static Acceptance

- Every resolved path remains under the configured cache root.
- JSON never contains an origin URL, authorization data, cookies, or tokens.
- `.part` files cannot become cache hits.
- One corrupt entry cannot invalidate another.

## 6. Stage 4: Rebuildable SQLite Index and Recovery

### Files

Create:

- `media_cache/cacheindex.h`
- `media_cache/cacheindex.cpp`
- `tests/media_cache/tst_cacheindex.cpp`

Modify:

- `CMakeLists.txt`

### Contracts

`CacheIndex` is created and used only on the cache worker thread. It uses a
unique Qt SQL connection name.

Schema:

```sql
cache_entries(
    cache_key TEXT PRIMARY KEY,
    media_id TEXT NOT NULL,
    version_tag TEXT NOT NULL,
    quality_profile TEXT NOT NULL,
    file_size INTEGER NOT NULL,
    chunk_size INTEGER NOT NULL,
    chunk_count INTEGER NOT NULL,
    stored_bytes INTEGER NOT NULL,
    complete INTEGER NOT NULL,
    last_access_utc INTEGER NOT NULL,
    manifest_path TEXT NOT NULL,
    eviction_state INTEGER NOT NULL DEFAULT 0
)
```

`manifest_path` is relative to the cache root.

Required operations:

```text
upsert(manifestSummary)
find(cacheKey)
findLatestComplete(mediaId, qualityProfile)
totalStoredBytes()
evictionCandidates(policy)
markEvicting(cacheKey)
remove(cacheKey)
rebuild(manifests)
```

Startup recovery:

1. Remove interrupted `.part` files.
2. Validate manifests.
3. Open and validate SQLite.
4. Rebuild if the index is missing, corrupt, or inconsistent.
5. Complete interrupted eviction.

### Static Acceptance

- SQLite is advisory; manifests remain authoritative.
- Connection creation and destruction stay on one thread.
- SQL values use bound parameters.

## 7. Stage 5: Cache Worker and Remote Range Fetcher

### Files

Create:

- `media_cache/mediacacheworker.h`
- `media_cache/mediacacheworker.cpp`
- `media_cache/remoterangefetcher.h`
- `media_cache/remoterangefetcher.cpp`
- `tests/media_cache/fakerangeorigin.h`
- `tests/media_cache/fakerangeorigin.cpp`
- `tests/media_cache/tst_remoterangefetcher.cpp`

Modify:

- `CMakeLists.txt`

### Contracts

`MediaCacheWorker` owns:

- `QNetworkAccessManager`
- `MemoryChunkCache`
- `DiskChunkStore`
- `CacheIndex`
- in-flight fetch registry

It is moved to one dedicated `QThread`. Public requests arrive through queued
signals carrying value types only.

`RemoteRangeFetcher` sends one bounded HTTP Range request for an aligned fetch
span. It validates:

- `206` status.
- `Content-Range` start, end, and total length.
- Received byte count.
- Strong ETag or Last-Modified continuity when supplied.

It sends `If-Range` with the strong ETag, or Last-Modified when no strong ETag
exists. A `200` response to a conditional Range request means the origin version
changed; those bytes are not inserted into the old cache entry.

In-flight requests are keyed by the cache entry and aligned fetch span.
Consumers have priority and cancellation tokens. A reply is aborted only when
no consumers remain.

### Static Acceptance

- `QNetworkReply` remains private to the worker module.
- No network callback touches QWidget or playback backend objects.
- Remote errors do not contain full query strings.
- Buffer growth is bounded by merged-fetch and socket high-water limits.

## 8. Stage 6: Tokenized Loopback Stream Server

### Files

Create:

- `media_cache/loopbackstreamserver.h`
- `media_cache/loopbackstreamserver.cpp`
- `tests/media_cache/tst_loopbackstreamserver.cpp`

Modify:

- `media_cache/mediacacheworker.h`
- `media_cache/mediacacheworker.cpp`
- `CMakeLists.txt`

### Contracts

The server:

- Binds `QHostAddress::LocalHost` on an ephemeral port.
- Accepts only `HEAD` and `GET`.
- Limits request line and header bytes.
- Uses `Connection: close` in the first implementation.
- Supports no Range or one Range.
- Rejects malformed, multipart, unknown-token, expired, and revoked requests.
- Emits correct `200`, `206`, `404`, `405`, `416`, and `503` responses.

Lease registration stores:

```text
sessionId
token hash
cache identity
media size and content type
optional in-memory origin URL
active consumer count
revocation deadline
```

The clear token appears only in the generated loopback URL. The registry stores
its hash.

Response flow uses ordered chunk slices and socket backpressure. A slow VLC
socket cannot cause unlimited remote reads.

### Static Acceptance

- No route accepts a caller-supplied remote URL or file path.
- The server cannot bind to `Any`, IPv6 Any, or a configured public address.
- Tokens use `QRandomGenerator::system()` and at least 128 random bits.
- Revoked tokens cannot create new responses.

## 9. Stage 7: Gateway and Resolver Integration

### Files

Create:

- `media_cache/mediacachegateway.h`
- `media_cache/mediacachegateway.cpp`
- `tests/media_cache/tst_mediacachegateway.cpp`

Modify:

- `playablemedia.h`
- `mediasourceresolver.h`
- `mediasourceresolver.cpp`
- `playbackcoordinator.h`
- `playbackcoordinator.cpp`
- `qtmusic.h`
- `qtmusic.cpp`
- `CMakeLists.txt`

### Contracts

`MediaCacheGateway` lives on the coordinator side and owns the worker thread
lifecycle. Its narrow API:

```text
start(config)
requestPlaybackLease(sessionId, PlayableMedia)
requestOfflineLease(sessionId, mediaId, qualityProfile)
cancelBefore(sessionId)
releaseSession(sessionId)
shutdown()
healthSnapshot()

signals:
leaseReady(sessionId, rewrittenPlayableMedia)
leaseBypassed(sessionId, originalPlayableMedia)
offlineLeaseUnavailable(sessionId, error)
```

Lease creation is asynchronous. The gateway never blocks the GUI thread waiting
for worker registration. The resolver emits `mediaResolved` only after receiving
`leaseReady` or `leaseBypassed`, and applies its normal stale-session check.

The resolver evaluates cache eligibility after HTTP probing:

```text
HTTP/HTTPS
AND acceptsRanges
AND fileSize > 0
AND (strong ETag OR Last-Modified + size)
```

Eligible media receives the loopback URL. The original URL remains in the
gateway's in-memory lease. Ineligible media remains unchanged.

`PlaybackCoordinator::invalidateSession()` cancels resolver work and cache
leases. Shutdown order stops coordinator commands before shutting down the
gateway.

### Static Acceptance

- Local files never enter the cache gateway.
- A gateway failure returns the original HTTP media unchanged.
- PlaybackCoordinator does not know chunk, disk, proxy, or QNetworkReply types.
- Existing UI command and snapshot surfaces remain source compatible.

## 10. Stage 8: Complete-Cache Offline Fallback

### Files

Modify:

- `httpmediaprobe.h`
- `httpmediaprobe.cpp`
- `mediasourceresolver.h`
- `mediasourceresolver.cpp`
- `media_cache/mediacachegateway.h`
- `media_cache/mediacachegateway.cpp`
- `media_cache/cacheindex.h`
- `media_cache/cacheindex.cpp`

Create:

- `tests/media_cache/tst_offlinecachefallback.cpp`

### Contracts

Offline fallback is attempted only for transport-level network-unavailable
errors. It is forbidden for:

- `401` or `403`.
- Other HTTP client errors.
- Redirect policy failures.
- A successful probe reporting another version.

`HttpProbeErrorCode` is refined so HTTP client responses such as `404`, `409`,
and `429` are not classified as transport `NetworkFailure`. Only DNS,
connection, timeout, proxy transport, and equivalent no-response failures can
request an offline lease.

The lookup key is `mediaId + qualityProfile`. The selected entry must be marked
complete, have every expected chunk file and stored length, and pass per-chunk
SHA-256 as bytes are read. This avoids hashing an entire track before starting
offline playback.

### Static Acceptance

- Authentication rejection has no code path to offline fallback.
- Partial entries cannot produce a playback URL.
- Returned media keeps the cached `versionTag`.
- Failed integrity validation removes or isolates the entry.

## 11. Stage 9: Next-Track Prefetch

### Files

Create:

- `media_cache/nexttrackprefetcher.h`
- `media_cache/nexttrackprefetcher.cpp`
- `tests/media_cache/tst_nexttrackprefetcher.cpp`

Modify:

- `playbackcoordinator.h`
- `playbackcoordinator.cpp`
- `media_cache/mediacachegateway.h`
- `media_cache/mediacachegateway.cpp`
- `CMakeLists.txt`

### Contracts

`NextTrackPrefetcher` owns a separate HTTP probe path and never reuses the active
playback resolver request map.

It:

- Starts only after current status becomes `Playing`.
- Resolves one planned next queue item.
- Fetches at most the first two chunks.
- Uses one low-priority prefetch request at a time.
- Cancels on session, queue, current-index, or quality changes.

Coordinator policy:

- Loop mode plans the adjacent wrapped item.
- Repeat-one creates no separate prefetch.
- Random mode chooses and stores one planned next index.
- Manual next consumes the planned index when still valid.

### Static Acceptance

- Prefetch never opens VLC.
- Prefetch completion cannot change `PlaybackSnapshot`.
- Active playback can supersede prefetch network work.
- Queue replacement and shutdown leave no active prefetch reply.

## 12. Stage 10: Cleanup, Diagnostics, and Final Residual Pass

### Files

Create:

- `media_cache/cachejanitor.h`
- `media_cache/cachejanitor.cpp`
- `tests/media_cache/tst_cachejanitor.cpp`

Modify:

- `media_cache/mediacacheworker.h`
- `media_cache/mediacacheworker.cpp`
- `README.md`
- `config.example.ini`
- `CMakeLists.txt`

### Contracts

`CacheJanitor` is a pure eviction selector plus worker-side executor.

Triggers:

- 30 seconds after startup.
- Every configured cleanup interval.
- Immediately after crossing the disk limit.

Policy:

- Incomplete entries older than partial TTL.
- Complete entries older than complete TTL.
- Over-quota LRU eviction to 90 percent.
- Active leases remain pinned.

Diagnostics expose counters only:

```text
memoryHits
diskHits
remoteFetches
deduplicatedFetches
bytesFromMemory
bytesFromDisk
bytesFromNetwork
evictedBytes
checksumFailures
fallbackCount
```

No URL, token, cookie, or authorization value enters diagnostics.

### Final Static Acceptance

- Cache internals are absent from UI and VLC backend headers.
- No absolute cache path crosses the gateway boundary.
- No sensitive URL is serialized or logged.
- All worker-owned QObjects and SQL connections are destroyed on the worker
  thread.
- CMake has no stale or duplicate cache source registration.
- Design completion criteria map to an implementation stage.

## 13. Activation and Rollback

Activation is controlled by:

```ini
[MediaCache]
Enabled=true
```

When disabled, `MediaCacheGateway` does not start a worker or loopback server,
and HTTP playback follows the current direct URL path.

If stages 1 through 6 are present but stage 7 is not yet activated, they remain
unreferenced infrastructure and do not affect playback. If runtime integration
reveals a problem, setting `Enabled=false` provides a behavior-preserving
rollback without removing cache files.

## 14. Implementation Completion

Implementation is complete when:

- The ten stages are present and registered.
- Eligible online media plays through the loopback URL.
- Memory, disk, network, seek, restart, offline, cleanup, and cancellation
  paths match the approved design.
- Direct HTTP and local playback still work with caching disabled.
- Source-level residual checks pass.
- The user can compile and execute the provided verification targets.
