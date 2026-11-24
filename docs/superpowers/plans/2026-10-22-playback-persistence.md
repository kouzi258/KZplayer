# Playback personalization implementation plan

**Goal:** Persist startup volume, mute, playback mode, queue and resume position in a local SQLite database, with a usable settings entry.

**Architecture:** A dedicated store in the existing user database directory owns transactional SQL and serialization. A playback session runtime observes coordinator snapshots, checkpoints progress every five seconds and flushes on shutdown. The coordinator can restore a paused queue without opening media; pressing play resolves the original source and seeks when the backend is ready. Existing theme/device/plugin persistence stays compatible.

**Tech Stack:** C++17, Qt Widgets / Sql / Test, existing MSVC build.

**Spec:** User request in this chat, 2026-10-22. Work inline, no brainstorming, commit or upload. Default to restoring a paused session; autoplay is opt-in. Respect read-only recovery and preserve unrelated work.

- [x] Add `playback_state/playbackstatestore.*`: validated preferences and session records, independent SQLite connection, atomic queue/progress updates, read-only behavior and version checks.
- [x] Add `PlaybackCoordinator::restoreQueue` and deferred resume seeking. Exercise paused restoration, resume, seek override and queue replacement with the existing fake backend.
- [x] Add `playback_state/playbacksessionruntime.*`: initialize preferences/session, debounce control changes, checkpoint position, flush before shutdown, preserve original source/context for online re-resolution.
- [x] Add `widgets/playbackpreferencesdialog.*`, entry in `VolumeTool`, synchronize its displayed volume/mute with playback, and wire initialization/shutdown into the host.
- [x] Verify actual database close/reopen, queue metadata/context, fixed/remembered volume, resume policy, clear queue, read-only mode and corrupt/unsupported data; build QtMusic and run playback regression.
- [x] Document storage path, defaults, settings entry and validation results.
