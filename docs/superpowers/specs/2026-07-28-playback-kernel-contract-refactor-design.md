# QtMusic Playback Kernel Contract Refactor

Date: 2026-07-28
Status: Approved
Scope: First playback-kernel refactor defined by the personal-player vertical slice

## 1. Purpose

The current `PlaybackCoordinator` exposes a useful host-facing API, but it still
constructs the VLC adapter directly and delegates queue navigation to
`MediaPlaylistAdapter`. Media resolution, queue policy, backend lifecycle and
user-visible state therefore remain coupled.

This refactor makes `PlaybackCoordinator` the only playback orchestrator while
preserving the existing UI command surface. It establishes stable contracts for
media resolution and playback backends so later work can add HTTP authorization,
cache and prefetch, output devices, equalization and audio analysis without
rewriting the UI again.

## 2. Goals

- Make `PlaybackCoordinator` the single owner of playback policy and transitions.
- Keep `PlaybackQueue` as a passive data structure.
- Convert every queue item into a stable `PlayableMedia` before opening it.
- Hide all LibVLC objects and lifecycle details behind `IPlaybackBackend`.
- Reject stale resolver results and stale backend events after rapid commands.
- Preserve the current UI-facing coordinator commands and primary signals.
- Support deterministic fake resolver and backend implementations.

## 3. Non-goals

- Audio caching and prefetch implementation.
- PCM analysis and visualization data.
- Output-device selection and equalizer controls.
- Seamless bitrate switching during playback.
- Rewriting the current playback UI, lyrics page or immersive page.
- Automatically skipping failed tracks.

## 4. Module Boundaries

```text
UI / plugins
      |
PlaybackCoordinator
   |          |
PlaybackQueue IMediaSourceResolver
                  |
            PlayableMedia
                  |
          IPlaybackBackend
                  |
         VlcPlaybackBackend
```

### 4.1 PlaybackCoordinator

`PlaybackCoordinator` is the only command and orchestration entry point.

Responsibilities:

- Accept play, pause, stop, seek, previous, next, index and mode commands.
- Own the current queue index and playback-mode policy.
- Start and invalidate media-resolution sessions.
- Open resolved media through the backend.
- Convert resolver and backend events into a stable `PlaybackSnapshot`.
- Publish queue, current-item, metadata and error events.

It must not inspect URL schemes to make business decisions, own LibVLC objects,
or delegate queue navigation to a backend.

### 4.2 PlaybackQueue

`PlaybackQueue` remains a value-oriented collection of `PlaybackQueueItem`.
It validates indices and maps domain models, but emits no signals and initiates
no playback.

Random, loop and repeat-one behavior belongs to `PlaybackCoordinator`.

### 4.3 PlayableMedia

`PlayableMedia` is the stable media descriptor passed to a backend:

```text
mediaId
sourceKind: Local | Http
playbackUrl
title
artist
album
durationMs
container
codec
bitrate
sampleRate
bitDepth
channels
fileSize
coverUrl
lyricUrl
qualityProfile
versionTag
```

Fields may be empty in this phase, but their meaning is fixed. UI and queue code
must not infer source kind from URL formatting.

### 4.4 IMediaSourceResolver

The resolver asynchronously converts a `PlaybackQueueItem` into
`PlayableMedia`.

The first implementation supports local files and direct HTTP URLs. Local work
may inspect file existence and metadata in a worker thread. HTTP resolution
preserves the current URL while leaving an extension point for authorization,
media descriptions and quality selection.

Every request carries a monotonically increasing session identifier. Completion
is delivered on the coordinator thread. A completion whose session no longer
matches the active session is discarded.

### 4.5 IPlaybackBackend

The backend controls one resolved media item and exposes no queue API.

Required commands:

```text
open(sessionId, PlayableMedia)
play()
pause()
stop()
seek(positionMs)
setVolume(volume)
setMuted(muted)
```

Required observations:

```text
stateChanged(sessionId, state)
positionChanged(sessionId, positionMs)
durationChanged(sessionId, durationMs)
bufferingChanged(sessionId, percent)
mediaEnded(sessionId)
errorOccurred(sessionId, backendError)
```

Backend states are `Idle`, `Opening`, `Buffering`, `Playing`, `Paused`,
`Stopped`, `Ended` and `Failed`.

### 4.6 VlcPlaybackBackend

`VlcPlaybackBackend` owns the LibVLC instance-facing player and media lifecycle.
It opens a single `PlayableMedia`, applies volume and mute state, polls or
subscribes to VLC events, and translates them into backend observations.

The backend does not select the next queue item. Rebuilding the player remains
permitted during this first contract refactor; reducing rebuilds is a later
backend-specific optimization.

## 5. Playback State Model

The coordinator publishes:

```text
Empty
Resolving
Opening
Buffering
Playing
Paused
Stopped
Ended
Failed
```

Typical flow:

```text
playIndex
  -> update current queue index
  -> create a new session
  -> Resolving
  -> resolver returns PlayableMedia
  -> backend.open
  -> Opening / Buffering
  -> Playing
```

Rules:

- `playIndex()` expresses an intent to play after resolution.
- A replacement queue invalidates all previous resolver and backend events.
- Rapid next, previous or index commands create new sessions.
- Repeat-one reopens or replays the current item after `Ended`.
- Loop advances with wraparound.
- Random selects a valid index in the coordinator and avoids an immediate repeat
  when the queue contains more than one item.
- Pause and stop commands update the desired transport intent as well as the
  backend.
- Resolver completion never directly mutates UI objects.

## 6. Session and Stale-event Safety

`PlaybackCoordinator` owns a monotonically increasing `quint64 sessionId`.
Changing the current media or clearing/replacing the queue increments it.

Resolver results and every media-specific backend event include their originating
session identifier. The coordinator ignores mismatched identifiers without
publishing a user-visible error.

This rule protects the current snapshot from delayed metadata, duration, error
or ended events produced by a previous media player.

## 7. Error Model

Error codes:

- `InvalidQueue`
- `ResolveFailed`
- `OpenFailed`
- `PlaybackFailed`
- `Cancelled`

`PlaybackError` carries:

```text
code
stage
sessionId
mediaId
message
recoverable
```

`Cancelled` is internal and is not presented to the user. A recoverable failure
does not remove or advance the queue item. Automatic skip-on-error is disabled
in this phase.

## 8. Compatibility and Migration

- Existing `PlaybackCoordinator` command names remain available.
- Existing primary signals remain available.
- `PlaybackSnapshot` gains fields but does not remove fields currently consumed
  by the UI.
- `metadata()` remains temporarily and reads from the active `PlayableMedia`.
- The host no longer constructs or uses `MediaPlaylistAdapter`.
- The unused `MediaPlaylistAdapter` and `MediaPlayerAdapter` are removed from
  both host and plugin targets.
- Shared LibVLC initialization and media creation move to `VlcRuntime`.
- Legacy synchronous metadata reads move to the focused
  `MediaMetadataReader`; they are not part of playback orchestration.

## 9. Verification Design

The kernel supports dependency injection:

```text
PlaybackCoordinator(
    IMediaSourceResolver* resolver,
    IPlaybackBackend* backend,
    QObject* parent)
```

A convenience production constructor creates the default resolver and VLC
backend.

Fake implementations must make these scenarios deterministic:

- Local item resolves, opens and reaches playing.
- Rapid A-to-B selection ignores delayed A resolution.
- Delayed A backend events do not change B snapshot.
- Loop, random and repeat-one choose the expected index.
- Pause, resume, stop and seek preserve transport intent.
- Resolver and backend failures publish structured errors.
- Queue replacement invalidates the active session.

Per project workflow, Codex will modify source and perform static inspection only;
the user will compile and run the application.

## 10. Implementation Order

1. Add playback contracts and value types.
2. Implement the default asynchronous media resolver.
3. Extract LibVLC ownership into `VlcPlaybackBackend`.
4. Rewrite `PlaybackCoordinator` around injected contracts and session checks.
5. Remove host use of `MediaPlaylistAdapter`.
6. Replace the old adapter metadata helper with `MediaMetadataReader`.
7. Remove old adapter files, update CMake registration and inspect call sites.

## 11. Completion Criteria

- The host playback path has no dependency on `MediaPlaylistAdapter`.
- The backend has no queue or playback-mode API.
- Current media is opened only after resolver completion.
- Stale resolver and backend events are rejected by session identifier.
- Existing UI commands compile against the coordinator without behavioral
  rewrites.
- Local and direct HTTP media have a common `PlayableMedia` path.
- New backend and resolver implementations can be substituted without changing
  the coordinator public command surface.
