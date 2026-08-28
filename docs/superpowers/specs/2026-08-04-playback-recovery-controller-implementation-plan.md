# QtMusic Playback Recovery Controller Implementation Plan

Date: 2026-08-04

Design:
`docs/superpowers/specs/2026-08-04-playback-recovery-controller-design.md`

## 1. Recovery Policy Module

- Add recovery request, ticket, snapshot, failure-category, and policy value
  types.
- Add a host-thread `PlaybackRecoveryController` with one single-shot timer.
- Implement HTTP eligibility, bounded backoff, identity validation,
  cancellation, success, and exhaustion.

## 2. Playback Contract

- Add `Recovering` to `PlaybackStatus`.
- Expose attempt, maximum attempts, and next delay through
  `PlaybackSnapshot`.
- Keep `IPlaybackBackend`, cache, resolver, and plugin contracts unchanged.

## 3. Coordinator Integration

- Own and connect one recovery controller.
- Route eligible resolver, offline-cache, VLC open, and VLC runtime failures
  through the controller.
- Re-resolve the current queue item under a fresh playback session for every
  retry.
- Restore the guarded position once the retry session reaches `Playing`.
- Cancel recovery for user transport commands and queue mutations.
- Preserve one final error and never advance the queue on exhaustion.

## 4. Tests

- Add deterministic recovery-controller tests with zero-delay policies.
- Cover eligibility, backoff order, one timer, cancellation, stale identity,
  success reset, and exhaustion.
- Register the test target in CMake.

## 5. Static Verification

- Check declarations, definitions, CMake entries, UTF-8, and conflict markers.
- Check retry delays, HTTP-only eligibility, session validation, cancellation
  paths, and guarded seek are present.
- Do not compile or run tests under the user's current workflow.
