# QtMusic VLC Event Bridge Design

## 1. Purpose

QtMusic currently uses a 250 ms timer in `VlcPlaybackBackend` as the
primary source of playback state, buffering, position, duration, end,
and error information. This creates unnecessary polling work and makes
state transitions less precise than the LibVLC event stream.

This change introduces an event-driven bridge between LibVLC and the Qt
playback contracts. The timer remains only as a low-frequency watchdog
and as a compatibility fallback when event attachment is unavailable.

## 2. Scope

This phase includes:

- Event-driven playback state, buffering, position, duration, end, and
  error notifications.
- Safe transfer from LibVLC callback threads to the backend's Qt thread.
- Coalescing of high-frequency position and buffering events.
- Session and generation checks that reject stale callbacks.
- A one-second position and duration watchdog during normal playback.
- A polling fallback when the required LibVLC events cannot be attached.

This phase does not include:

- Automatic network retry or playback recovery.
- Automatic queue skipping after errors.
- Audio output device enumeration or selection.
- Changes to media resolution, chunk caching, or audio analysis.
- Changes to public UI behavior.

## 3. Chosen Architecture

The selected design uses a fixed event mailbox and a coalesced Qt-thread
drain:

```text
LibVLC callback thread
  -> VlcEventMailbox
     - atomic generation
     - atomic pending flags
     - latest state values
     - latest position, duration, and buffering values
  -> one queued drain request
  -> VlcEventBridge on the backend Qt thread
  -> VlcPlaybackBackend
  -> PlaybackCoordinator
```

LibVLC callbacks do not emit Qt signals, allocate strings, access UI
objects, call playback commands, or read mutable backend state. They
only update fixed primitive fields and request at most one queued drain
for the current burst.

No additional worker thread is introduced. LibVLC already owns the
callback threads, and the bridge drains events on the backend's existing
Qt thread.

## 4. Components

### 4.1 VlcEventMailbox

`VlcEventMailbox` is independent of Qt widgets and LibVLC ownership. It
stores:

- The current generation and session identifier.
- Whether the mailbox accepts callback writes.
- A pending-event bit mask.
- The latest backend state.
- The latest buffering percentage.
- The latest playback position and duration.
- Pending end and error markers.
- Whether a Qt-thread drain is already scheduled.

Position, duration, and buffering updates use latest-value semantics.
Intermediate values may be replaced when the Qt thread is busy.

State, end, and error markers remain pending until drained. The backend
deduplicates repeated state values and guarantees that end and error
notifications are published at most once per playback generation.

### 4.2 VlcEventBridge

`VlcEventBridge` owns event attachment and detachment for one
`libvlc_media_player_t`.

Responsibilities:

- Attach the supported LibVLC event set.
- Convert callback payloads into mailbox writes.
- Schedule one Qt queued drain for a burst of callback activity.
- Drain a mailbox snapshot on the backend thread.
- Reject snapshots whose generation or session no longer matches.
- Report whether the complete required event set was attached.

The bridge does not own the media player and does not issue playback
commands.

### 4.3 VlcPlaybackBackend

`VlcPlaybackBackend` continues to own the LibVLC instance, media player,
volume state, mute state, and playback commands.

The backend receives drained bridge snapshots and maps them to the
existing `IPlaybackBackend` contract. It does not expose LibVLC types to
`PlaybackCoordinator`.

The existing timer changes roles:

- `EventDriven`: one-second watchdog, active only while playing.
- `PollingFallback`: 500 ms compatibility polling.
- Paused, stopped, ended, failed, or playerless: timer stopped.

## 5. Event Mapping

The bridge listens for:

| LibVLC event | Backend output |
| --- | --- |
| `libvlc_MediaPlayerOpening` | `PlaybackBackendState::Opening` |
| `libvlc_MediaPlayerBuffering` | buffering percentage and `Buffering` |
| `libvlc_MediaPlayerPlaying` | `PlaybackBackendState::Playing` |
| `libvlc_MediaPlayerPaused` | `PlaybackBackendState::Paused` |
| `libvlc_MediaPlayerStopped` | `PlaybackBackendState::Stopped` |
| `libvlc_MediaPlayerEndReached` | `PlaybackBackendState::Ended` and `mediaEnded` |
| `libvlc_MediaPlayerEncounteredError` | `PlaybackBackendError` |
| `libvlc_MediaPlayerTimeChanged` | `positionChanged` |
| `libvlc_MediaPlayerLengthChanged` | `durationChanged` |

Buffering reaching 100 percent does not independently imply `Playing`.
The backend waits for `libvlc_MediaPlayerPlaying`.

End and error are terminal for the current generation. A late stopped
event after end or error cannot overwrite the terminal state.

## 6. Session and Generation Safety

Every opened player receives:

- The `PlaybackCoordinator` session identifier.
- A monotonically increasing backend generation.

The generation changes before an existing player begins release. A
drained mailbox snapshot is accepted only when both values match the
currently active backend player.

Player release uses this order:

```text
advance generation
-> stop accepting callback writes
-> detach all attached events
-> stop and release the media player
-> clear mailbox state
```

A queued drain may still execute after detachment, but it observes the
old generation and performs no backend publication.

## 7. Event Coalescing

Only one Qt queued drain can be pending at a time. Callback writes that
arrive while a drain is scheduled update the same mailbox.

When the Qt thread drains:

1. It atomically takes the pending mask and latest values.
2. It clears the scheduled marker.
3. It publishes accepted events in deterministic order.
4. It schedules another drain if callbacks wrote new pending data during
   the drain.

Publication order is:

1. Duration
2. Position
3. Buffering
4. Error, when present
5. End, when present and no error is pending
6. Non-terminal state transition

Error takes precedence over all state values from the same snapshot.
End takes precedence over non-terminal state values, including stopped.

## 8. Watchdog and Fallback

### 8.1 Event-driven watchdog

During normal `Playing`, a one-second watchdog reads position and
duration directly from the current player. It publishes only values that
have changed.

The watchdog does not inspect or synthesize playback state. Its purpose
is to tolerate LibVLC builds that occasionally omit time or length
events.

### 8.2 Polling fallback

If one or more required events cannot be attached, the backend enters
`PollingFallback`.

Fallback behavior:

- Playback remains available.
- The timer runs at 500 ms while the player is active.
- State, buffering, position, duration, end, and error use the existing
  polling translation.
- A diagnostic warning identifies the degraded mode.
- The failure is not exposed as a fatal user-facing playback error.

The next player open attempts event attachment again.

## 9. Error Handling

`libvlc_MediaPlayerEncounteredError` produces one structured backend
error for the current generation. The bridge does not retry, seek,
change quality, skip the queue, or reopen media.

Synchronous command errors from player creation or
`libvlc_media_player_play` remain handled by `VlcPlaybackBackend`.

Event attachment failure selects polling fallback. It does not prevent
opening the media.

Callbacks received during player release are discarded by generation
validation and are not reported as playback errors.

## 10. Verification

### 10.1 Mailbox tests

- High-frequency position writes drain only the latest value.
- Buffering writes coalesce without losing the pending marker.
- State, end, and error markers survive value replacement.
- Only one drain request is scheduled for a callback burst.
- Writes for an old generation are rejected.
- Writes are rejected after callback acceptance is disabled.

### 10.2 Bridge and backend tests

- Each LibVLC state event maps to the existing backend state.
- End and error publish only once per generation.
- Late stopped events do not replace terminal end or failed states.
- Switching media rejects queued events from the previous player.
- Successful attachment uses event-driven mode.
- Required attachment failure uses polling fallback.
- The watchdog publishes changed position and duration only.
- Paused, stopped, ended, and playerless states stop the timer.

### 10.3 Static checks

- All event types are detached before player release.
- Callback code does not call UI, playback commands, file, or network
  APIs.
- New QObject classes are present in the CMake source list for AutoMoc.
- Header declarations and source definitions remain paired.

Per the project workflow, implementation and tests are written without
running compilation or debugging; the user performs build and runtime
verification.

## 11. Acceptance Criteria

- Normal playback state is driven by LibVLC events rather than 250 ms
  state polling.
- Position, duration, and buffering events are coalesced without an
  unbounded Qt event backlog.
- Callback threads never access UI or mutable backend objects directly.
- Media replacement and shutdown cannot publish stale player events.
- End and error notifications occur once per playback generation.
- Normal event-driven playback uses only a one-second watchdog.
- Event attachment failure preserves playback through a 500 ms polling
  fallback.
- The public `IPlaybackBackend` and `PlaybackCoordinator` contracts do
  not expose LibVLC types.
