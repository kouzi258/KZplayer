# QtMusic VLC Event Bridge Implementation Plan

## Goal

Replace normal 250 ms playback-state polling with a generation-safe,
coalesced LibVLC event bridge while preserving a bounded compatibility
fallback.

## Steps

1. Add `VlcEventMailbox`.
   - Define fixed pending flags and snapshot values.
   - Implement latest-value coalescing.
   - Implement one-drain scheduling and callback acceptance gates.

2. Add `VlcEventBridge`.
   - Create one bridge instance per LibVLC media player.
   - Attach the required event set.
   - Translate callback payloads into mailbox writes.
   - Drain snapshots on the backend Qt thread.
   - Detach all successfully attached events before player release.

3. Refactor `VlcPlaybackBackend`.
   - Add event-driven and polling-fallback delivery modes.
   - Map bridge snapshots to the existing backend signals.
   - Deduplicate state, end, error, position, duration, and buffering.
   - Convert the timer to a one-second watchdog in event mode.
   - Retain 500 ms full polling only in fallback mode.

4. Add focused tests.
   - Cover mailbox coalescing and scheduling.
   - Cover acceptance shutdown and snapshot clearing.
   - Cover terminal marker preservation.

5. Update CMake and perform static verification.
   - Add bridge and mailbox files to the application.
   - Add the mailbox test target when Qt Test is available.
   - Check declarations, definitions, event detach coverage, UTF-8, and
     conflict markers.

## Constraints

- Do not add automatic retry or queue skipping.
- Do not expose LibVLC types through public playback contracts.
- Do not create an additional event thread.
- Do not run compilation, tests, or debugging in this implementation
  session.
