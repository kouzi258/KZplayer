# External Range Origin Test Harness Design

Date: 2026-07-29

## 1. Purpose

Provide deterministic media-cache integration tests without public network
access. The harness runs outside the QtMusic process so client behavior crosses
a real operating-system TCP boundary.

The harness validates the application-facing HTTP and failure semantics. It
does not claim to reproduce public DNS, Internet routing, CDN behavior, or
production TLS infrastructure. The same server can later run on another
machine for LAN or remote-network testing.

## 2. Scope

This phase adds:

- A standalone Python HTTP Range origin.
- A small Qt test-process controller.
- End-to-end tests from `MediaCacheGateway` through the loopback cache proxy to
  the external origin.
- Deterministic fault injection and request statistics.

This phase does not add:

- Production UI or settings.
- A dependency from the client executable to Python.
- Multi-range responses.
- Authentication, TLS certificates, DNS, proxy, or CDN simulation.
- Real VLC playback in the automated tests.

## 3. Components

### 3.1 Fake Range Origin

`tests/media_cache/fake_range_origin.py` uses only the Python standard library.
It binds to `127.0.0.1` and an ephemeral port by default.

After binding, it writes one machine-readable startup line to stdout:

```json
{"event":"ready","host":"127.0.0.1","port":49152}
```

Media endpoint:

```text
HEAD /media
GET  /media
```

Control endpoints:

```text
GET  /__state
POST /__control
POST /__reset
```

The server stores a deterministic byte payload generated from a configured
size and seed. Tests therefore know the expected bytes without placing a large
media fixture in the repository.

### 3.2 Origin Process Controller

`tests/media_cache/fakerangeoriginprocess.h/.cpp` owns a `QProcess`.

Responsibilities:

- Locate the configured Python interpreter.
- Start the server and parse the ready line with a bounded timeout.
- Expose the origin URL.
- Apply a fault profile through `/__control`.
- Read counters from `/__state`.
- Stop the process gracefully, then kill it only after a bounded timeout.
- Capture stderr for a failed-test diagnostic.

The controller is test-only and never enters `QtMusicMediaCacheCore`.

### 3.3 Integration Test

`tests/media_cache/tst_mediacacheintegration.cpp` drives the public
`MediaCacheGateway` API. It does not reach into manifests, sockets, or worker
queues except where a corruption test explicitly modifies a disk fixture after
the gateway has shut down.

## 4. HTTP Contract

The normal profile implements:

- `HEAD /media` with `Content-Length`, `Accept-Ranges: bytes`, content type,
  ETag, and Last-Modified.
- Full `GET /media` with status 200.
- Single byte-range `GET /media` with status 206.
- Exact `Content-Range` and `Content-Length`.
- Unsatisfiable ranges with status 416 and `Content-Range: bytes */size`.
- `Connection: close` for deterministic process shutdown.

The server rejects malformed control JSON and unknown profiles with status 400.
Control endpoints are accepted only from loopback clients.

## 5. Fault Profiles

`/__control` accepts a complete profile rather than incremental mutations:

```json
{
  "delay_ms": 0,
  "bytes_per_second": 0,
  "disconnect_after_bytes": 0,
  "truncate_after_bytes": 0,
  "ignore_range": false,
  "reported_total_delta": 0,
  "status": 0,
  "etag": "\"fixture-v1\"",
  "last_modified": "Wed, 29 Jul 2026 00:00:00 GMT"
}
```

Semantics:

- `delay_ms`: delay before response headers.
- `bytes_per_second`: deterministic response throttling; zero is unlimited.
- `disconnect_after_bytes`: close the socket after writing that many body
  bytes.
- `truncate_after_bytes`: advertise the correct length but end the body early.
- `ignore_range`: return 200 for a Range request.
- `reported_total_delta`: alter only the total reported in `Content-Range` to
  exercise total-size validation.
- `status`: force an HTTP status; zero means normal behavior.
- `etag` and `last_modified`: replace validators for version-change tests.

Only one fault profile is active at a time. `POST /__reset` restores the normal
profile and clears counters.

## 6. Statistics

`GET /__state` returns counters only:

```json
{
  "head_requests": 0,
  "get_requests": 0,
  "range_requests": 0,
  "bytes_sent": 0,
  "connections_closed_early": 0
}
```

No authorization value, client header set, or URL query is retained.

## 7. Initial Test Matrix

### 7.1 Remote Fetch and Memory Hit

1. Request one chunk through the gateway.
2. Verify returned bytes.
3. Request it again in the same process.
4. Verify the origin Range count does not increase and memory-hit diagnostics
   increase.

### 7.2 Disk Hit After Cache Restart

1. Fetch and persist one chunk.
2. Shut down and recreate the gateway with the same cache root.
3. Request the same chunk.
4. Verify no new origin Range request and disk-hit diagnostics increase.

### 7.3 Request Deduplication

1. Add response delay.
2. Issue two overlapping requests before the first response completes.
3. Verify both complete successfully.
4. Verify one origin request services the overlapping chunk.

### 7.4 Complete Cache Offline Fallback

1. Fetch all chunks and close the first gateway.
2. Stop the origin process.
3. Create a new gateway and request the cached media offline.
4. Verify a loopback lease is returned and all bytes can be read.

### 7.5 Corrupt Chunk Recovery

1. Persist one chunk and close the gateway.
2. Modify that chunk file.
3. Restart the gateway while the origin remains available.
4. Verify checksum failure is reported and the chunk is fetched again.

### 7.6 Protocol Rejection

Verify the cache rejects:

- A Range request answered with 200.
- A truncated 206 body.
- A mismatched total size.
- A changed strong ETag or Last-Modified validator.

## 8. Process and Timeout Rules

- Server startup timeout: 5 seconds.
- Individual network assertion timeout: 10 seconds.
- Graceful process shutdown timeout: 2 seconds.
- Tests never wait indefinitely.
- Each test gets a fresh temporary cache root and fresh origin state.
- A failed assertion still stops the child process through RAII cleanup.

## 9. Build Integration

CMake locates a Python 3 interpreter only when `BUILD_TESTING` is enabled.

If found:

- Build and register the integration test.
- Pass the interpreter and script paths as test arguments.

If absent:

- Keep the application and existing C++ tests buildable.
- Do not register the Python-backed integration test.
- Emit one configure-time status message.

The Python script is not installed or packaged with the production client.

## 10. Security and Isolation

- Bind only to `127.0.0.1` by default.
- Control endpoints reject non-loopback peers.
- Do not execute shell commands from control data.
- Do not accept filesystem paths from HTTP requests.
- Payload generation is bounded by a command-line maximum.
- The controller passes arguments as a `QStringList`, never as a shell string.

## 11. Completion Criteria

The harness is complete when:

- It starts and stops reliably without public network access.
- Normal Range behavior passes through the full cache gateway path.
- Memory, disk, deduplication, offline, corruption, and rejection cases are
  deterministic.
- A failed test leaves no child process behind.
- Client release builds have no Python runtime dependency.
- Existing cache and playback production interfaces remain unchanged.
