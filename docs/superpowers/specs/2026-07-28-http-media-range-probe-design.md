# QtMusic HTTP Media Range and Probe Design

Date: 2026-07-28
Status: Approved
Scope: Server byte-range streaming and client media-description probing

## 1. Purpose

QtMusic currently exposes `/media/stream/:musicId` as an unbounded file stream.
The client can pass an HTTP URL to VLC, but it cannot establish a stable media
version, determine whether seeking is supported, or prepare reliable cache and
prefetch keys.

This phase establishes a precise HTTP media contract and enriches
`PlayableMedia` through an asynchronous `HEAD` probe. It does not cache audio
bytes or prefetch media content.

## 2. Goals

- Support `HEAD`, complete `GET` and single byte-range `GET`.
- Keep byte-range parsing independent of Fastify and the file system.
- Stream bounded file regions without reading complete media into memory.
- Provide stable `ETag`, `Last-Modified`, size and content type metadata.
- Probe HTTP media asynchronously before the playback backend opens it.
- Cancel obsolete HTTP probes when the playback session changes.
- Produce a cache-ready identity without exposing URL access tokens.

## 3. Non-goals

- Persistent audio-byte caching.
- Next-track byte prefetch.
- Multi-range multipart responses.
- Mid-playback quality switching.
- Authentication redesign.
- Download task unification.
- Transcoding or content normalization.

## 4. Server Architecture

```text
Fastify media route
        |
MediaStreamService
   |             |
Media descriptor ByteRangeParser
   |             |
file stat       normalized range
        \       /
       bounded read stream
```

### 4.1 ByteRangeParser

`ByteRangeParser` is a pure TypeScript module. It accepts a Range header and
resource size and returns one of:

```text
none
single { start, end, length }
multiple
invalid
unsatisfiable
```

It supports:

```text
bytes=start-end
bytes=start-
bytes=-suffixLength
```

The parser does not know about Fastify replies, file paths or media records.

Rules:

- Indices are inclusive.
- An end beyond the resource size is clamped to the final byte.
- A start at or beyond the resource size is unsatisfiable.
- A suffix length larger than the resource size selects the complete resource.
- Empty, negative, non-decimal and reversed values are invalid.
- A syntactically valid comma-separated range is classified as multiple.
- Unsupported units are invalid.

### 4.2 MediaStreamService

`MediaStreamService` resolves a music ID to an internal file and returns:

```text
fileName
fileSize
contentType
lastModified
etag
```

It creates either a complete `createReadStream(path)` or a bounded
`createReadStream(path, { start, end })`.

Absolute file paths remain internal and must not be returned in HTTP payloads or
error messages.

`ETag` is a quoted stable value derived from file size and modification time.
`Last-Modified` is emitted in HTTP-date form. Content type is mapped from the
supported audio extension, with `application/octet-stream` as the fallback.

### 4.3 Route Layer

The route layer translates service and parser results into HTTP:

- `HEAD /media/stream/:musicId`
- `GET /media/stream/:musicId`

The route does not calculate byte indices itself.

## 5. HTTP Contract

### 5.1 Shared Headers

Successful stream responses provide:

```http
Content-Type
Content-Length
Accept-Ranges: bytes
ETag
Last-Modified
Content-Disposition: inline; filename*=UTF-8''...
```

The filename is encoded according to RFC 5987. Header construction rejects CR
and LF characters.

### 5.2 HEAD

`HEAD` returns `200` with the complete resource length and no body.

### 5.1 Common Headers

Successful `HEAD` and `GET` responses provide:

```http
Accept-Ranges: bytes
Content-Type: <media type>
ETag: "<stable version>"
Last-Modified: <HTTP date>
Content-Disposition: inline; filename*=UTF-8''<encoded name>
```

### 5.2 HEAD

`HEAD /media/stream/:musicId` returns `200`, the complete resource
`Content-Length`, and the common media headers without a response body.

### 5.3 Complete GET

A request without Range returns `200` and streams the complete file.

### 5.4 Single Range

A valid single range returns `206` and additionally provides:

```http
Content-Range: bytes start-end/total
Content-Length: selectedLength
```

### 5.5 Multiple Range

A syntactically valid multi-range header is ignored in this phase. The response
is a complete `200` without `Content-Range`.

### 5.6 Invalid or Unsatisfiable Range

Both invalid and unsatisfiable single-range requests return:

```http
HTTP/1.1 416 Range Not Satisfiable
Content-Range: bytes */total
Accept-Ranges: bytes
```

### 5.7 Missing or Changed Files

- Missing music record or file: `404`.
- A file that changes between descriptor creation and stream opening may return
  `409`.
- Errors never include the absolute server path.

## 6. Client Architecture

```text
PlaybackCoordinator
        |
DefaultMediaSourceResolver
   |                     |
Local file inspector     IHttpMediaProbe
                              |
                    QtHttpMediaProbe
                              |
                    QNetworkAccessManager
```

### 6.1 IHttpMediaProbe

The probe accepts a session identifier and URL and asynchronously emits:

```text
probeSucceeded(sessionId, HttpMediaDescription)
probeFailed(sessionId, HttpProbeError)
```

It also exposes:

```text
cancelBefore(sessionId)
```

`QNetworkReply` objects remain private to `QtHttpMediaProbe`.

### 6.2 HttpMediaDescription

```text
contentType
fileSize
acceptsRanges
etag
lastModified
finalUrl
```

Redirects are followed using Qt's safe redirect policy. The final URL is passed
to VLC, while sensitive query values are excluded from version identity and
diagnostics.

### 6.3 Resolver Integration

Local files retain the worker-thread inspection path.

HTTP sources are delegated to `IHttpMediaProbe`. The resolver merges the probe
result with queue metadata to produce `PlayableMedia`.

`PlayableMedia` gains:

```text
contentType
acceptsRanges
etag
lastModified
```

`versionTag` priority:

1. `ETag`
2. `Last-Modified + fileSize`
3. SHA-256 of the normalized URL without query or fragment

The cache identity is:

```text
mediaId + versionTag + qualityProfile
```

### 6.4 Compatibility

- `405` and `501` from `HEAD` produce a compatibility media description with
  `acceptsRanges=false` so third-party URLs can still reach VLC.
- Authentication failures, server errors and network failures become structured
  resolver failures.
- A new playback session cancels older replies. Session checks in the resolver
  and coordinator remain the final stale-event guard.

## 7. Error Model

Server errors are expressed through HTTP status without physical paths.

Client probe errors distinguish:

```text
InvalidUrl
NetworkFailure
AuthenticationRequired
ServerFailure
RedirectFailure
Cancelled
```

Cancellation is internal and does not produce a user-visible playback error.

## 8. Verification Boundaries

The implementation must make these cases independently verifiable:

- Complete, open-ended and suffix range normalization.
- Clamped end positions.
- Invalid and unsatisfiable ranges.
- Valid multi-range fallback to complete `200`.
- Empty-body `HEAD` with correct complete length.
- `206` body length and headers.
- Stable `ETag` for unchanged files.
- Changed file produces a changed version.
- HTTP probe maps headers into `PlayableMedia`.
- Query tokens do not enter `versionTag`.
- Old probe completion is discarded after session replacement.
- `405/501` compatibility fallback remains playable.

Per project workflow, Codex performs source edits and static inspection only.
Compilation and runtime verification remain with the user.

## 9. Implementation Order

1. Add the pure byte-range parser.
2. Add media descriptor and bounded-stream service behavior.
3. Implement shared stream headers and `HEAD/GET/Range` routes.
4. Extend `PlayableMedia`.
5. Add `IHttpMediaProbe` and the Qt implementation.
6. Integrate probing and cancellation into `DefaultMediaSourceResolver`.
7. Update CMake and server documentation.
8. Perform static boundary and residual checks.

## 10. Completion Criteria

- Stream routes implement the documented status and header behavior.
- Complete and ranged responses remain streaming and memory bounded.
- Range arithmetic exists only in `ByteRangeParser`.
- HTTP probing remains outside `PlaybackCoordinator` and VLC backend.
- Every HTTP `PlayableMedia` has a deterministic version tag.
- URL query and fragment data do not enter version tags.
- Obsolete HTTP probes are cancelled and stale completions are ignored.
- No audio bytes are persisted by this phase.
