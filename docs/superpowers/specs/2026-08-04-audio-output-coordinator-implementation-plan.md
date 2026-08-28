# Audio Output Coordinator Implementation Plan

> Execution note: the repository owner compiles and runs tests locally. Codex
> will add focused tests and perform static consistency checks, but will not run
> CMake, Ninja, the executable, or a debugger.

## Goal

Add host-owned audio output selection, persistence, hot-plug handling, and
plugin access without duplicating the VLC player, playback queue, resolver, or
media cache.

## Architecture Summary

- A testable `AudioOutputController` owns state and policy.
- A VLC adapter implements the controller's backend port.
- `PlaybackCoordinator` owns cross-output-module session rebuilds.
- An optional Qt Multimedia monitor triggers refreshes without becoming a
  second device identity source.
- `VolumeTool` provides the fallback UI.
- Plugins discover `IAudioOutputService` through a separate optional host
  capability-provider interface, preserving the existing `IBasePlugin` vtable.

## Task 1: Add Audio Output Domain Types And Ports

**Create:**

- `audio_output/audiooutputtypes.h`
- `audio_output/iaudiooutputbackend.h`
- `audio_output/iaudiooutputsessionswitcher.h`
- `interface/IAudioOutputService.h`
- `interface/IHostCapabilityProvider.h`

**Modify:**

- `interface/PluginCapabilities.h`
- `CMakeLists.txt`

**Steps:**

1. Define `AudioOutputKey`, `AudioOutputDevice`, `AudioOutputSnapshot`,
   `AudioOutputState`, `AudioOutputError`, and `AudioOutputDisconnectPolicy`.
2. Give `AudioOutputKey` equality and hashing based only on module and device
   identifiers or its explicit system-default flag.
3. Define a QObject-based backend port with enumeration, same-module apply,
   preferred-output configuration, and actual-device confirmation signals.
4. Define a narrow session-switcher port for cross-module changes. Include a
   transaction ID so stale completions can be rejected.
5. Define `IAudioOutputService` as the plugin-safe snapshot and command surface.
   Do not expose LibVLC handles.
6. Define `IHostCapabilityProvider` as a separate optional interface implemented
   by the core adapter. Do not add virtual methods to `IBasePlugin`.
7. Add `PluginCapabilities::AudioOutput` with value
   `media.audio-output`.
8. Register all value types needed by queued Qt signals.

**Static checks:**

- No audio-output interface includes VLC headers.
- No plugin-facing type exposes `PlaybackCoordinator` or cache classes.
- Existing `IBasePlugin` declaration and IID remain unchanged.

## Task 2: Add Preference Persistence

**Create:**

- `audio_output/audiooutputsettingsstore.h`
- `audio_output/audiooutputsettingsstore.cpp`
- `tests/audio_output/tst_audiooutputsettingsstore.cpp`

**Modify:**

- `CMakeLists.txt`

**Steps:**

1. Implement an injectable settings path for tests and default it to
   `QStandardPaths::AppConfigLocation/preferences.ini` in production.
2. Read and write the confirmed module ID, device ID, explicit system-default
   flag, diagnostic display name, and `autoFallback` flag.
3. Treat blank module/device identifiers as no persisted selection unless the
   explicit system-default flag is set.
4. Use atomic `QSettings::sync()` status checks and return structured errors.
5. Add tests for missing files, round trips, blank selection rejection, corrupt
   values, and default `autoFallback == false`.

**Static checks:**

- The store never reads or writes deployment `config.ini`.
- Display name is never used as a lookup key.

## Task 3: Implement The Controller State Machine

**Create:**

- `audio_output/audiooutputcontroller.h`
- `audio_output/audiooutputcontroller.cpp`
- `tests/audio_output/tst_audiooutputcontroller.cpp`

**Modify:**

- `CMakeLists.txt`

**Steps:**

1. Inject backend, session switcher, and settings store dependencies.
2. Make `AudioOutputController` implement `IAudioOutputService` directly so the
   host and plugins observe the same snapshot and command path.
3. Normalize catalogs by stable key and preserve deterministic module/device
   order for UI snapshots.
4. Implement startup restoration without claiming success before backend
   confirmation.
5. Implement same-module selection with a bounded confirmation timer.
6. Route cross-module selection through the session-switcher transaction port.
7. Persist only confirmed selections.
8. Coalesce refresh requests using a single queued refresh generation instead
   of a repeating timer.
9. Implement selected-device removal:
   - default: request pause, retain playback context, publish `Unavailable`, and
     emit a non-modal user-action request;
   - opt-in fallback: request the default destination and restore prior intent
     after confirmation.
10. Implement rollback reporting for failed apply and failed cross-module
    restore.
11. Cancel pending operations during shutdown.
12. Test enumeration deduplication, restoration, confirmation timeout,
    persistence gating, stale completion rejection, unplug pause, fallback,
    fallback failure, no-device recovery, and hot-plug coalescing.

**Static checks:**

- Controller source contains no LibVLC include or API call.
- Controller owns no player, resolver, cache, or queue instance.

## Task 4: Extend VLC Event And Device Support

**Create:**

- `audio_output/vlcaudiooutputadapter.h`
- `audio_output/vlcaudiooutputadapter.cpp`

**Modify:**

- `vlceventmailbox.h`
- `vlceventmailbox.cpp`
- `vlceventbridge.h`
- `vlceventbridge.cpp`
- `vlcplaybackbackend.h`
- `vlcplaybackbackend.cpp`
- `tests/playback/tst_vlceventmailbox.cpp`
- `CMakeLists.txt`

**Steps:**

1. Extend mailbox snapshots with an owned copy of the LibVLC audio-device ID.
   Never retain callback-owned pointers.
2. Attach and detach `libvlc_MediaPlayerAudioDevice` in `VlcEventBridge`.
3. Add mailbox tests for device-event coalescing and UTF-8 identifier copying.
4. Add narrow VLC backend methods for:
   - enumerating output modules and their devices;
   - setting the preferred module/device for future players;
   - applying a device to the active player;
   - reporting the active module/device.
5. Pair every LibVLC list allocation with its matching release function,
   including early-return paths.
6. Before playback begins on a newly created player, apply the preferred module
   and device in the LibVLC-required order.
7. Relay actual device events from the backend to `VlcAudioOutputAdapter`.
8. Keep LibVLC's void-returning device setter honest: report `Pending` after the
   call and wait for event or queried-state confirmation.

**Static checks:**

- No comparison treats `libvlc_audio_output_device_set` as returning a value.
- Every output/device list has a visible matching release path.
- Native callbacks only copy data and schedule Qt-thread draining.

## Task 5: Add Cross-module Playback Transactions

**Create:**

- `audio_output/playbackaudiooutputsessionswitcher.h`
- `audio_output/playbackaudiooutputsessionswitcher.cpp`
- `tests/playback/tst_playbackaudiooutputswitch.cpp`

**Modify:**

- `playbackcoordinator.h`
- `playbackcoordinator.cpp`
- `CMakeLists.txt`

**Steps:**

1. Add an internal coordinator transaction containing request ID, queue
   revision, media identity, target output, prior output, position, and prior
   transport intent.
2. Refuse a cross-module request when no current media exists, while still
   allowing the preferred output to be saved for future playback.
3. Invalidate the active backend session, set the preferred output, and reopen
   through the existing resolver and media-cache gateway.
4. Generalize guarded resume state so recovery and output switching share the
   same position-restore mechanism without sharing policy state.
5. Resume only after the new backend session is playing and still matches the
   captured queue revision and media identity.
6. Restore the previous play/pause intent.
7. On failure, attempt one rollback to the previous confirmed output; never
   enter network recovery loops solely because an output switch failed.
8. Emit a terminal transaction result for success, failure, cancellation, and
   rollback failure.
9. Add tests for playing, paused, stopped, queue mutation, media mutation,
   guarded seek, failed reopen, and rollback.

**Static checks:**

- Cross-module switching reuses `beginCurrentResolution()` and the existing
  cache path.
- No second `PlaybackCoordinator`, backend, or cache gateway is created.

## Task 6: Add Optional Hot-plug Monitoring

**Create:**

- `audio_output/audiooutputhotplugmonitor.h`
- `audio_output/audiooutputhotplugmonitor.cpp`

**Modify:**

- `CMakeLists.txt`

**Steps:**

1. Find Qt 6 Multimedia quietly and define `HAVE_QT_MULTIMEDIA` only when the
   target exists.
2. In supported builds, subscribe to `QMediaDevices::audioOutputsChanged` and
   emit only a refresh request.
3. In unsupported builds, compile a no-op monitor with the same public API.
4. Wire fallback refresh triggers from selector-open, player-created,
   actual-device event, and explicit plugin refresh.
5. Ensure the monitor never translates Qt device IDs into LibVLC identities.

**Static checks:**

- No periodic device polling timer exists.
- Qt Multimedia is optional and does not become an unconditional link
  dependency.

## Task 7: Publish The Plugin Capability Without Breaking IBasePlugin

**Modify:**

- `plugincore.h`
- `plugincore.cpp`
- `qtmusic.h`
- `qtmusic.cpp`
- `CMakeLists.txt`

**Steps:**

1. Make `CorePluginAdapter` implement the separate
   `IHostCapabilityProvider` interface.
2. Add a small capability registry mapping stable strings to guarded QObject
   service pointers.
3. Register the host `AudioOutputController` as `media.audio-output` during
   composition and unregister it before plugin shutdown.
4. Let new plugins obtain the optional provider with `dynamic_cast`, then query
   the capability and validate the returned `IAudioOutputService` interface.
5. Return `nullptr` for unknown or unavailable capabilities.
6. Document that plugins subscribe to immutable snapshots and issue commands;
   they never retain backend or coordinator pointers.

**Static checks:**

- `IBasePlugin` vtable and IID remain unchanged.
- Plugin targets do not link LibVLC because of this capability.

## Task 8: Integrate The Fallback Volume UI

**Modify:**

- `volumetool.h`
- `volumetool.cpp`
- `qtmusic.h`
- `qtmusic.cpp`
- relevant theme JSON files

**Steps:**

1. Replace the fixed one-row popup with a compact two-section layout while
   keeping stable dimensions:
   - volume/mute row;
   - output-device selector, refresh icon, state label, and automatic-fallback
     toggle.
2. Bind UI state exclusively to `AudioOutputSnapshot`.
3. Disable the selector while a switch transaction is pending.
4. Show stale, unavailable, failed, and no-device states without blocking the
   application or playback controls.
5. Emit selection and policy commands to `IAudioOutputService`; do not call VLC
   or the coordinator directly.
6. Refresh the catalog whenever the popup opens.
7. Route all colors, borders, hover states, spacing, and text roles through the
   current theme runtime. Add no hard-coded style sheet.
8. Keep the fallback selector operational when every optional UI plugin is
   disabled.

**Static checks:**

- No inline QSS or fixed theme color is introduced.
- Device names elide safely and cannot resize the popup.
- The volume controls remain usable during a device refresh.

## Task 9: Compose, Audit, And Hand Off

**Modify:**

- `qtmusic.cpp`
- `qtmusic.h`
- `CMakeLists.txt`
- `docs/superpowers/specs/2026-08-04-audio-output-coordinator-design.md`
  only if implementation reveals a necessary clarification

**Steps:**

1. Construct settings store, VLC adapter, session switcher, controller, and
   optional hot-plug monitor in dependency order.
2. Destroy or disconnect them before backend and plugin teardown.
3. Register sources and focused test targets in CMake.
4. Scan for unresolved declarations, missing CMake sources, stale class names,
   duplicate service ownership, and accidental VLC references in plugins.
5. Do not compile or run tests, per project-owner instruction.
6. Hand off the following owner-run verification matrix:
   - configure with and without Qt Multimedia;
   - build the host and all bundled plugins;
   - run audio-output, VLC mailbox, and playback coordinator tests;
   - manually switch wired, Bluetooth, and system-default outputs;
   - unplug while playing and paused;
   - verify opt-in fallback and restart persistence;
   - switch tracks and confirm the chosen device remains active.

## Completion Criteria

- All design acceptance criteria are represented by code paths and focused
  tests.
- There is one host-owned playback/cache stack.
- Old plugins remain ABI-compatible because `IBasePlugin` is unchanged.
- The app remains buildable without Qt Multimedia.
- Codex static checks pass, and any compiler/runtime findings reported by the
  owner are addressed in follow-up edits.
