# QtMusic Playback Recovery Controller Design

Date: 2026-08-04

Status: Approved

## 1. Purpose

QtMusic already has a host-owned `PlaybackCoordinator`, a unified media
resolver, a hybrid media cache, and an event-driven VLC backend. The remaining
gap is bounded recovery when an HTTP media source fails before or during
playback.

This design adds one host-owned `PlaybackRecoveryController`. It decides when
and when not to retry, but it does not resolve media, access the cache, control
VLC, mutate the queue, or render UI. `PlaybackCoordinator` remains the only
playback orchestrator.

## 2. Scope

This phase includes:

- Automatic recovery for eligible HTTP media failures.
- A bounded `1 s`, `3 s`, `8 s` retry schedule with at most three attempts.
- Fresh media resolution and cache lease acquisition on every retry.
- Position restoration after the replacement VLC player reaches `Playing`.
- Cancellation on queue mutation and explicit user transport commands.
- Recovery state exposed through `PlaybackSnapshot`.
- Deterministic unit and coordinator component test code.

This phase does not include:

- Retrying local media failures.
- Refreshing user authentication.
- Automatic quality downgrade.
- Automatically skipping a failed queue item.
- Backend-owned reconnect loops.
- New worker threads or real-network tests.

## 3. Selected Architecture

The selected approach is a coordinator-owned recovery policy module:

```text
Resolver / Cache / VLC failure
            |
            v
   PlaybackCoordinator
            |
            v
PlaybackRecoveryController
   | RetryAfter(delay)
   | GiveUp
   | Cancelled
            |
            v
new session -> resolve -> cache lease -> VLC open/play -> seek
```

The alternatives were rejected for these reasons:

- A VLC-owned reconnect loop cannot refresh authenticated URLs or cache
  leases and would bypass queue intent.
- A cache-owned reconnect loop cannot classify resolver, VLC open, or playback
  failures and must not control playback state.

## 4. Recovery Controller Contract

`PlaybackRecoveryController` is a small `QObject` with one single-shot
`QTimer`. It owns policy state only.

Inputs:

- Failure stage: resolve, cache lease, open, or playback.
- Error category and `recoverable` flag.
- Current media source kind and URL scheme.
- Queue revision, queue index, and media ID.
- Last backend-confirmed playback position.
- Current transport intent.

Outputs:

- `retryReady(RecoveryTicket)`: perform the next attempt now.
- `recoveryChanged(RecoverySnapshot)`: publish state for host snapshots.
- `recoveryExhausted(RecoveryTicket)`: publish one final playback error.

The controller does not retain `PlayableMedia`, authentication tokens, cache
leases, LibVLC pointers, or widget pointers. A `RecoveryTicket` contains only
stable identity and resume data:

```text
RecoveryTicket
- recoveryId
- queueRevision
- queueIndex
- mediaId
- attempt
- maxAttempts
- resumePositionMs
```

## 5. Eligibility Rules

A failure is eligible only when all conditions are true:

- The queue item identifies an HTTP or HTTPS source.
- The error is marked recoverable.
- The failure is a network, server, cache availability, VLC open, or VLC
  runtime failure.
- The transport intent still requests playback.
- The same queue revision, index, and media ID are current.

The following failures are never automatically retried:

- Local media failures.
- Authentication failures.
- Cancellation.
- Invalid source or invalid URL.
- Explicitly non-recoverable failures.
- Failures after the user stopped playback or changed the queue selection.

An HTTP VLC error may not contain enough detail to distinguish a transport
failure from a codec failure. It may enter the bounded recovery path, but the
three-attempt limit prevents an infinite loop. A later backend error taxonomy
can narrow this decision without changing the controller interface.

## 6. State Model

`PlaybackStatus` gains `Recovering`. `PlaybackSnapshot` gains:

```text
recoveryAttempt
recoveryMaxAttempts
nextRetryDelayMs
```

Controller states are:

```text
Idle -> Waiting -> Attempting -> Succeeded -> Idle
                    |   ^
                    v   |
                  Waiting

Waiting / Attempting -> Exhausted
Waiting / Attempting -> Cancelled -> Idle
```

Only one recovery cycle and one timer may exist. Failures from an active retry
advance the same attempt counter. They never create nested recovery cycles.

The delay sequence is fixed:

- Attempt 1: 1000 ms.
- Attempt 2: 3000 ms.
- Attempt 3: 8000 ms.

The first eligible failure moves playback to `Recovering`. Intermediate
failures update the recovery snapshot but do not publish a terminal playback
error. Exhaustion publishes exactly one final error and leaves the current
queue item selected with `PlaybackStatus::Failed`.

## 7. Coordinator Data Flow

### 7.1 Starting Recovery

When an eligible failure arrives, `PlaybackCoordinator` captures:

- Current queue revision, index, and media ID.
- The most recent position supplied by the playback backend.
- The original error for final reporting.

It releases the active cache session and invalidates the old playback session.
The recovery controller schedules the first ticket. The queue itself is not
replaced or advanced.

### 7.2 Performing an Attempt

When `retryReady` fires, the coordinator first validates the ticket against the
current queue. A stale ticket is cancelled without touching the backend.

For a valid ticket the coordinator:

1. Creates a new playback session.
2. Resolves the current queue item again so expiring URLs are refreshed.
3. Requests a new cache playback lease.
4. Opens the resulting `PlayableMedia` in the VLC backend.
5. Requests playback.

Resolver, cache, open, and playback failures during this flow return to the
same recovery controller.

### 7.3 Restoring Position

The resume target is:

```text
max(0, lastConfirmedPositionMs - 1500 ms)
```

The coordinator does not seek before VLC is ready. It waits for the current
retry session to emit `Playing`, performs the seek once, and keeps the recovery
cycle active until a subsequent current-session playback event confirms that
playback remains active. The recovery snapshot is then cleared.

Opening failures before any confirmed playback resume from position zero.

## 8. Cancellation and Session Safety

Recovery is cancelled when the user:

- Stops playback.
- Selects another queue item.
- Requests previous or next.
- Replaces or clears the queue.
- Closes the host.

Pause does not start recovery. A pause issued while waiting cancels automatic
retry and leaves the current item paused. Calling play afterwards begins a new
normal playback attempt with a fresh recovery budget.

Every asynchronous result must match both the coordinator playback session and
the recovery ticket identity. Old resolver, cache, timer, VLC, and analysis
events are ignored. Cancelling a cycle invalidates its recovery ID before the
timer is stopped, so an already queued timeout cannot restart playback.

## 9. Error Mapping

Resolver and cache errors retain their existing structured codes. The
coordinator maps them into recovery eligibility without parsing localized
message text.

Backend errors continue to carry `recoverable`. For HTTP media, a recoverable
VLC open or runtime failure is eligible. For local media it is terminal.

Authentication failures are terminal even when their source error accidentally
sets `recoverable` to true. Cancellation never reaches the user as an error.
The first failure is preserved so exhaustion can report useful context, while
the last failure may be appended as diagnostic detail.

## 10. Ownership and Dependencies

- `PlaybackCoordinator` owns one `PlaybackRecoveryController`.
- The recovery controller owns one single-shot `QTimer`.
- The controller depends only on Qt Core and recovery value types.
- The controller has no dependency on VLC, widgets, network managers, media
  cache implementation, or plugin interfaces.
- Plugins observe recovery only through the existing host playback snapshot
  capability.

No new thread is introduced. Timer callbacks and coordinator transitions run
on the coordinator's Qt thread.

## 11. Tests

### 11.1 Recovery Controller Unit Tests

- Exact `1000 / 3000 / 8000 ms` attempt sequence.
- One timer and one retry emission per attempt.
- Exhaustion after the third failed attempt.
- Cancellation invalidates queued tickets.
- Success clears attempts and timers.
- Authentication, local, cancelled, and non-recoverable failures are rejected.
- Queue identity changes invalidate a recovery cycle.

### 11.2 Coordinator Component Tests

Using fake resolver, cache access, and playback backend:

- HTTP failure enters `Recovering` without a terminal error.
- Each retry uses a new playback session and resolves the URL again.
- Old-session resolver, cache, and backend events are ignored.
- Recovery seeks once to the guarded resume position after `Playing`.
- A successful retry clears recovery fields.
- Repeated failures share one attempt counter.
- Exhaustion publishes one final error and does not advance the queue.
- Stop, pause, next, previous, replace, and clear cancel recovery.
- Local media failures bypass recovery.

Tests use controllable timers or direct timeout hooks. They do not require a
real network, real cache files, or LibVLC.

## 12. Acceptance Criteria

- Recoverable HTTP failures retry no more than three times.
- Every retry refreshes the media description and cache lease.
- Playback resumes near the last confirmed position without seeking on a stale
  session.
- User transport and queue commands always take precedence over recovery.
- Local and authentication failures never enter automatic retry.
- Intermediate failures do not produce terminal UI errors.
- Exhaustion preserves the failed queue item and never auto-skips.
- The recovery module does not access VLC, network, cache, or UI internals.
- No additional worker thread or unbounded timer chain is introduced.
