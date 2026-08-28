# QtMusic Audio Analysis Bus Implementation Plan

Date: 2026-07-29

Design:
`docs/superpowers/specs/2026-07-29-audio-analysis-bus-design.md`

## 1. Analysis Core

- Add immutable PCM and analysis frame contracts plus diagnostics.
- Add a fixed-capacity queue whose producer path never waits.
- Add deterministic RMS, peak, eight-band FFT, and bounded beat-energy
  analysis.
- Keep DSP independent of VLC, widgets, and playback coordination.

## 2. Runtime

- Add a non-audible VLC analysis tap using signed 16-bit PCM callbacks.
- Add a worker-thread analysis pump capped at 30 frames per second.
- Add a bus with explicit consumer registration and immutable frame delivery.
- Add runtime state for media sessions, playback snapshots, drift correction,
  overload diagnostics, and the no-consumer grace period.

## 3. Playback Integration

- Publish the currently opened resolved media from `PlaybackCoordinator`.
- Forward playback state, position, pause, resume, seek, stop, and session
  invalidation to `AudioAnalysisRuntime`.
- Do not make analysis state part of playback legality or error propagation.

## 4. Host Lifecycle

- Create one host-owned analysis runtime.
- Register the immersive page as a consumer only while it is visible.
- Release the consumer on page close and stop the runtime before host teardown.

## 5. Immersive UI

- Add an unframed eight-band audio-horizon widget.
- Add bounded RMS/peak breathing to the vinyl record.
- Add bounded RMS/beat modulation to the existing themed ambient background.
- Smooth frames in the page and return to neutral on stale session, pause,
  hide, or analysis failure.

## 6. Verification

- Check all new source files are valid UTF-8 and included in CMake.
- Check declarations and definitions match.
- Check the PCM callback has no UI, disk, network, logging, or blocking work.
- Check worker-to-UI delivery is queued and session-filtered.
- Check shutdown order removes VLC callbacks before releasing players and
  joins the worker thread.
- Do not compile or run the application under the user's current workflow.
