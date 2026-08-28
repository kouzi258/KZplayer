# QtMusic Hybrid Chunk Media Cache Design

Date: 2026-07-28
Status: Approved
Scope: Persistent HTTP audio chunk cache, loopback playback gateway, cleanup,
and next-track prefetch

## 1. Purpose

QtMusic now has a stable `PlayableMedia` contract, asynchronous HTTP `HEAD`
probing, deterministic media version tags, and a server that supports complete
and single-range streaming. The next step is to reduce network startup and seek
latency without turning playback into a second download system.

This phase adds a two-level chunk cache:

- A small in-memory LRU for hot chunks.
- A persistent disk cache for reusable chunks across client restarts.

VLC continues to consume HTTP. A loopback stream gateway combines memory, disk,
and remote byte ranges behind a temporary local URL, so VLC does not know where
each byte came from.

## 2. Goals

- Cache eligible HTTP audio in fixed-size chunks.
- Reuse verified disk chunks after restarting QtMusic.
- Keep current-playback and seek reads ahead of prefetch work.
- Serve fully cached tracks while offline.
- Cancel obsolete reads and prefetch after queue, quality, or session changes.
- Bound memory, disk, network concurrency, and cleanup work.
- Keep cache failures isolated from local playback and direct HTTP fallback.
- Never persist remote authorization tokens or sensitive URL queries.

## 3. Non-goals

- Replacing the download manager.
- Encrypting the cache at rest.
- Sharing cache data between devices or users.
- Transcoding or changing audio quality during playback.
- HTTP multipart byte ranges.
- Caching URLs without reliable byte ranges and version metadata.
- Adding a cache settings page in this phase.
- Guaranteeing playback from an incomplete cache while offline.

## 4. Eligibility and Identity

Only a media description satisfying all of these conditions is cache eligible:

- Source kind is HTTP or HTTPS.
- `acceptsRanges` is true.
- `fileSize` is greater than zero.
- A stable version exists:
  - a non-empty strong `ETag` that does not start with `W/`, or
  - a non-empty `Last-Modified` together with the known file size.

The URL-hash fallback version used for direct compatibility playback is not
enough to make a source cache eligible.

The cache identity is:

```text
cacheKey = SHA-256(mediaId + versionTag + qualityProfile)
```

The serialized key input uses an explicit schema version and length-delimited
UTF-8 fields. Concatenating unescaped strings is forbidden.

Changing the media version or quality profile creates a new cache entry. Old
versions remain ordinary eviction candidates and are never returned as a hit
for an online probe that reported a newer version.

## 5. Architecture

```text
PlaybackCoordinator
        |
DefaultMediaSourceResolver
        |
MediaCacheGateway
   |         |             |
CacheLease  NextTrack      CacheJanitor
            Prefetcher
        |
LoopbackStreamServer
        |
ChunkCoordinator
   |          |             |
Memory LRU   Disk Store    Remote Range Fetcher
                  |
          Manifest + SQLite Index
```

### 5.1 MediaCacheGateway

`MediaCacheGateway` is the only host-facing cache entry point. It:

- Determines whether a resolved media item is cache eligible.
- Creates and revokes playback leases.
- Returns a tokenized loopback URL for eligible media.
- Leaves local and ineligible HTTP media unchanged.
- Starts and cancels prefetch work.
- Exposes cache health without exposing internal paths or remote URLs.

Lease creation and offline lookup are asynchronous. The gateway never uses a
blocking queued connection to wait for its cache worker. The resolver keeps the
playback session in `Resolving` until the gateway returns a loopback lease or a
direct-playback fallback, and still rejects stale session completions.

If the loopback server is unavailable, the gateway returns the original remote
URL and records a non-fatal diagnostic.

### 5.2 Cache Lease

A playback lease binds:

```text
sessionId
randomToken
cacheKey
sanitized media metadata
in-memory origin URL
expiry and activity state
```

The complete origin URL exists only in memory. It is never written to the
manifest, SQLite index, or logs.

The loopback URL is:

```text
http://127.0.0.1:<ephemeralPort>/v1/media/<sessionId>/<randomToken>
```

Tokens contain at least 128 bits of cryptographically secure randomness.
Changing playback session revokes older leases. Existing sockets receive only a
short close grace period; new requests using a revoked token are rejected.

### 5.3 Loopback Stream Server

The server binds only to `QHostAddress::LocalHost` on an ephemeral port. It
accepts only `HEAD` and `GET`, limits request-header size, validates the token,
and supports complete or single-range responses.

It does not implement directory browsing, arbitrary proxying, uploads,
multipart ranges, or public network listening.

The first implementation may use a focused `QTcpServer` HTTP/1.1 subset to
avoid a mandatory Qt HttpServer dependency. Connections use bounded buffers and
response backpressure; network or disk reads never run on the GUI thread.

### 5.4 ChunkCoordinator

`ChunkCoordinator` maps requested byte ranges to fixed chunks and resolves each
chunk in this order:

```text
MemoryChunkCache
  -> DiskChunkStore
  -> RemoteRangeFetcher
```

It deduplicates concurrent work by `cacheKey + chunkIndex`. A remote request is
aborted only when it has no playback, seek, or prefetch consumers.

### 5.5 NextTrackPrefetcher

The prefetcher is separate from queue policy and playback state. It receives a
candidate selected by the coordinator, resolves HTTP metadata through its own
probe request, and asks the gateway to fetch the first two chunks.

Default behavior:

- Prefetch begins only after the current media reaches `Playing`.
- It fetches at most `1 MiB`, or the complete file if smaller.
- It has lower priority than current playback and seek.
- Queue replacement, manual selection, quality change, or shutdown cancels it.
- Repeat-one does not create a separate next-track prefetch.
- Random mode pins one planned next index so prefetched and actually selected
  media agree.

Prefetch completion never opens a VLC player or mutates UI objects.

## 6. Chunk Layout

Default limits:

```text
chunkSize       = 512 KiB
memoryLimit     = 64 MiB
diskLimit       = 2048 MiB
maxMergedFetch  = 4 MiB
```

Chunks use inclusive byte ranges:

```text
start = chunkIndex * chunkSize
end   = min(fileSize - 1, start + chunkSize - 1)
```

The last chunk may be shorter. Chunk arithmetic belongs to a pure
`ChunkLayout` module and is not duplicated in the proxy or fetcher.

Adjacent missing chunks may be combined into one remote Range request up to
`maxMergedFetch`. Received bytes are forwarded toward the VLC response with
backpressure while complete chunks are assembled and verified for caching.

Only complete chunks are cache hits. Partial network data is discarded after
cancellation or failure.

## 7. Memory Cache

`MemoryChunkCache` stores immutable complete chunk byte arrays. It is an LRU
bounded by total bytes, not item count.

Rules:

- Hits refresh recency.
- Insertions evict least-recently-used unpinned chunks.
- Active response chunks may be temporarily pinned.
- A chunk larger than the configured memory limit is not inserted.
- Memory eviction never deletes the disk copy.
- Cache access is confined to the cache I/O thread or protected behind one
  synchronization boundary.

## 8. Disk Storage

Default structure:

```text
Cache/
  media/
    <cacheKey>/
      manifest.json
      chunks/
        00000000.chunk
        00000001.chunk
  cache-index.sqlite
```

### 8.1 Manifest

Each manifest contains:

```text
schemaVersion
cacheKey
mediaId
versionTag
qualityProfile
fileSize
contentType
chunkSize
chunkCount
completedChunkBitmap
chunk lengths
chunk SHA-256 values
storedBytes
lastAccessUtc
complete
```

It contains no origin URL, query string, authorization header, cookie, session
token, or absolute external media path.

### 8.2 Atomic Chunk Commit

Chunk writes follow:

```text
receive complete chunk
  -> calculate SHA-256
  -> write <index>.part
  -> flush and close
  -> atomically rename to <index>.chunk
  -> atomically replace manifest
  -> update SQLite advisory index
```

The manifest is authoritative for recovery. SQLite is an acceleration index.
An interrupted `.part` file is never considered a completed chunk.

### 8.3 SQLite Index

The index stores one row per cache entry:

```text
cacheKey primary key
mediaId
versionTag
qualityProfile
fileSize
chunkSize
chunkCount
storedBytes
complete
lastAccessUtc
manifestPath
```

`manifestPath` is stored relative to the configured cache root so moving the
cache directory does not turn index rows into external absolute paths.

Indexes support:

- LRU eviction.
- Total stored-byte calculation.
- Exact cache-key lookup.
- Latest fully cached version lookup by `mediaId + qualityProfile`.

The latest-complete lookup is used only as an offline fallback when the remote
probe fails with a transport-level network-unavailable error. Authentication
failures, authorization failures, HTTP client errors, and an online probe that
reports a newer version never fall back to an older cached version. When
online, a successful probe and its reported version always decide the cache
key.

If SQLite cannot be opened or validated, it is isolated and rebuilt by scanning
manifests. A damaged manifest invalidates only its own cache directory.

## 9. Read and Fetch Flow

For a VLC Range request:

1. Validate loopback token, method, and requested range.
2. Map the range to ordered chunk slices.
3. Serve memory hits immediately.
4. Read and verify disk hits, then promote them to memory when useful.
5. Group adjacent misses into bounded remote Range requests.
6. Stream bytes in request order with socket backpressure.
7. Commit complete verified chunks independently.
8. Update access metadata with write throttling.

Priority order:

```text
active seek
current playback
next-track prefetch
integrity scan and cleanup
```

Seek cancels an obsolete read window but preserves chunks already committed.
Consumers waiting on the same in-flight chunk share the result.

## 10. Offline Behavior

A track is eligible for offline playback only when:

- Its manifest is valid.
- Every expected chunk is present.
- Stored lengths match the manifest.
- Every chunk file has the expected stored length. SHA-256 is then verified per
  chunk as it is read, avoiding a full-track hash delay before playback.
- The SQLite latest-complete lookup or manifest recovery finds it by
  `mediaId + qualityProfile`.

When an HTTP probe fails specifically because the network transport is
unavailable, the resolver may request this latest complete cached version from
the gateway. Authentication or authorization rejection never uses offline
fallback. The resulting `PlayableMedia` keeps its cached version tag and uses a
loopback URL without an origin URL.

Partially cached tracks are not advertised as offline playable. Existing
partial chunks remain available for future online playback.

If a per-chunk hash fails during offline playback, that chunk is isolated and
playback reports a cache-integrity error because no origin is available.

## 11. Cleanup Policy

`CacheJanitor` runs on the cache I/O side:

- Once 30 seconds after startup.
- Every 30 minutes while the application is running.
- After a write causes the configured disk limit to be exceeded.

Default policy:

- At more than `2048 MiB`, evict LRU entries until at or below `1843 MiB`
  (90 percent).
- Delete incomplete entries not accessed for 7 days.
- Delete complete entries not accessed for 30 days.
- Never evict an entry protected by an active playback, seek, or prefetch lease.

Deletion first marks an entry as evicting, removes files, and then removes the
index row. Startup recovery completes interrupted eviction.

Last-access persistence is throttled so continuous playback does not rewrite
the manifest for every read.

## 12. Configuration

```ini
[MediaCache]
Enabled=true
DiskLimitMiB=2048
MemoryLimitMiB=64
ChunkSizeKiB=512
MaxMergedFetchMiB=4
PartialTtlDays=7
CompleteTtlDays=30
CleanupIntervalMinutes=30
```

Values are validated and clamped to safe bounds. Invalid configuration falls
back to defaults and produces one diagnostic.

The chunk size is persisted per manifest. Changing the configured chunk size
affects only newly created entries; existing entries retain their stored
layout.

## 13. Failure and Degradation

- Memory full: evict LRU chunks and continue.
- Disk unavailable or full: stop disk writes and continue from memory/network.
- Chunk checksum mismatch: remove it and refetch when online.
- SQLite failure: rebuild from manifests without blocking local playback.
- Manifest corruption: isolate the affected entry.
- Loopback bind failure: pass the original remote URL to VLC.
- Remote source rejects Range: abandon cache use for that media and fall back to
  direct playback.
- Origin changes during fetch: invalidate the active cache entry and require a
  fresh media description.
- Cache shutdown: cancel prefetch first, stop accepting loopback connections,
  drain or abort active reads, flush completed commits, and close SQLite on its
  owning thread.

User-visible errors are emitted only when playback itself cannot continue.
Diagnostics use cache keys, chunk indices, stages, and error categories. They
never include sensitive URLs.

## 14. Threading and Resource Boundaries

- `PlaybackCoordinator` remains on its current QObject thread.
- Cache networking, loopback sockets, SQLite, manifests, and disk I/O run
  outside the GUI thread.
- `QNetworkAccessManager` and SQLite connections are created and destroyed on
  their owning cache thread.
- Hashing has bounded input per chunk.
- Socket output uses high-water limits and backpressure.
- Prefetch concurrency defaults to one media.
- Current playback may supersede or pause prefetch network work.
- No cache component calls QWidget APIs.

## 15. Verification Design

Pure logic verification:

- Cache-key serialization is deterministic and collision-safe at field
  boundaries.
- Closed, open, suffix, and cross-chunk ranges map correctly.
- Last-chunk lengths are correct.
- Memory LRU respects byte limits and pins.
- Cleanup selects only eligible LRU entries.

Storage verification:

- Restart reuses committed chunks.
- `.part` files are ignored.
- A manifest can rebuild the SQLite row.
- Version changes never hit old chunks.
- Corrupt chunks are rejected by hash.

Gateway verification with a fake origin:

- Memory and disk hits do not issue remote requests.
- Concurrent identical misses issue one remote request.
- Adjacent misses merge only up to the configured limit.
- Seek and session replacement cancel obsolete consumers.
- Fully cached media plays with the origin unavailable.
- Partial cache does not claim offline playability.
- Invalid tokens and non-loopback access are rejected.
- Proxy failure falls back to the original URL.

Performance boundaries:

- Audio files are never loaded entirely into memory.
- Memory use is bounded by cache and socket limits.
- Cleanup and hashing do not run on the GUI thread.
- Slow VLC reads apply backpressure instead of unbounded buffering.

Per project workflow, Codex performs source edits and static inspection only.
Compilation and runtime verification remain with the user.

## 16. Implementation Order

1. Add validated cache configuration, cache-key serialization, and
   `ChunkLayout`.
2. Add immutable chunk values and the bounded memory LRU.
3. Add atomic disk chunks, manifests, and recovery.
4. Add the rebuildable SQLite cache index.
5. Add remote Range fetching, request deduplication, and cancellation.
6. Add the tokenized loopback stream server.
7. Add `MediaCacheGateway` leases and resolver integration.
8. Add complete-cache offline fallback.
9. Add next-track prefetch planning and coordinator cancellation.
10. Add `CacheJanitor`, shutdown ordering, documentation, and static residual
    checks.

## 17. Completion Criteria

- Eligible HTTP playback reaches VLC through a loopback cache URL.
- Cached bytes are served from memory or disk before network access.
- Verified disk chunks survive restart.
- Complete caches can play offline; partial caches cannot.
- Cache versions are isolated by media version and quality.
- Seek and stale prefetch do not continue wasting bandwidth.
- Disk and memory usage remain within configured bounds.
- Cache and proxy failures preserve direct HTTP fallback where possible.
- No sensitive origin URL is persisted or logged.
- Local playback remains independent of the cache subsystem.
