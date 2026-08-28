# Audio Output Coordinator Design

## 1. Purpose

QtMusic needs a single host-owned audio-output service that can enumerate LibVLC
outputs, remember the user's device, react to hot-plug events, and switch devices
without allowing UI plugins to own a second player or cache stack.

The feature must remain usable when the optional device UI plugin is unavailable.
It must also degrade cleanly on builds where Qt Multimedia is not installed.

## 2. Decisions

- The host owns the audio-output state and LibVLC integration.
- `PlaybackCoordinator` remains the only component allowed to rebuild a playback
  session when changing output modules requires it.
- Qt Multimedia is an optional hot-plug notification source only. LibVLC remains
  authoritative for output modules, device identifiers, and the applied device.
- The volume popup contains a minimal device selector and automatic-fallback
  toggle. A bundled UI plugin may replace or extend that presentation through a
  host capability, but it does not own playback resources.
- The default disconnect policy pauses playback and asks the user to choose a
  device. Automatic fallback to the system default is an explicit user option.

## 3. Components

### 3.1 AudioOutputDevice

An immutable value type describing one selectable destination:

- `outputModuleId`: stable LibVLC output module identifier.
- `deviceId`: stable identifier within the module.
- `systemDefault`: explicit synthetic destination that leaves module and device
  selection to LibVLC and the operating system.
- `displayName`: localized presentation text, never used as identity.
- `isDefault`: whether this row represents the module's current/default device.
- `isAvailable`: whether the latest enumeration still contains the device.

The stable selection key is either `systemDefault` or
`(outputModuleId, deviceId)`. An empty key means no saved preference and is not
the same as the explicit system-default destination. Display names may change
and must not create duplicate selections.

### 3.2 IAudioOutputBackend

This narrow backend capability isolates LibVLC details from the controller. It
provides:

- asynchronous or GUI-safe device enumeration;
- the currently applied output module and device;
- same-module device application;
- notification when LibVLC reports an actual device change;
- a result that distinguishes unsupported, rejected, and successful requests.

`VlcPlaybackBackend` implements this capability. It enumerates modules with
`libvlc_audio_output_list_get`, devices with
`libvlc_audio_output_device_list_get`, and releases every returned list through
the matching LibVLC release function. It applies the preferred module/device to
each newly created media player before playback starts.

The existing `VlcEventBridge` gains support for
`libvlc_MediaPlayerAudioDevice`. The event payload is evidence of the device
LibVLC actually activated; issuing `libvlc_audio_output_device_set` alone is not
treated as success.

### 3.3 AudioOutputController

The host-owned controller is the single source of truth for:

- the normalized device catalog;
- the preferred and actually applied selections;
- selection lifecycle: idle, applying, applied, unavailable, failed;
- disconnect policy and user-visible recovery request;
- preference persistence;
- coalescing repeated hot-plug refresh requests.

The controller never owns a media player, media cache, queue, or network source.
It communicates with `PlaybackCoordinator` through a narrow switch request when
a module change needs a playback-session rebuild.

### 3.4 AudioOutputSettingsStore

User choices are stored in
`QStandardPaths::AppConfigLocation/preferences.ini`, separate from deployment
and server configuration in `config.ini`.

Stored values:

- `audio/outputModuleId`;
- `audio/deviceId`;
- `audio/systemDefault`;
- `audio/lastDisplayName`, for diagnostics and unavailable-device UI only;
- `audio/autoFallback`, default `false`.

A requested selection is persisted only after LibVLC confirms the applied
device. Failed attempts leave the last confirmed preference intact.

### 3.5 Hot-plug Monitor

When Qt Multimedia is available, `QMediaDevices::audioOutputsChanged` schedules
a catalog refresh. It does not provide selection identities to the controller.
The build declares Qt Multimedia as an optional component and defines a feature
macro for this monitor.

Without Qt Multimedia, the controller refreshes when:

- the device selector opens;
- a new VLC media player is created;
- LibVLC emits an audio-device event;
- a plugin explicitly requests refresh through the host capability.

There is no periodic polling timer. Multiple refresh requests received in a
short interval collapse into one enumeration pass.

### 3.6 UI And Plugin Boundary

`VolumeTool` provides the always-available fallback presentation:

- volume and mute controls;
- current output-device selector;
- refresh command;
- automatic-fallback toggle;
- pending, unavailable, and failed states.

The host publishes an `IAudioOutputService` capability for UI plugins. The
capability exposes snapshots, refresh, select, and fallback-policy commands. It
does not expose LibVLC handles or allow plugins to create players.

The service is discovered through the optional `IHostCapabilityProvider`
interface using the `media.audio-output` key, then validated with Qt's declared
interface cast. `IBasePlugin` is not extended, so existing plugin binaries keep
their current base-interface vtable. Snapshot observation is context-bound and
automatically disconnects when the observing QObject is destroyed.

A bundled audio-output UI contribution may offer a richer panel. When present,
the volume popup can open that panel; if it is disabled or fails, the fallback
selector remains functional.

## 4. Data Flow

### 4.1 Startup And New Playback Session

1. The settings store loads the last confirmed preference.
2. The controller asks the VLC backend to enumerate the current catalog.
3. If the preference exists, it becomes the desired selection.
4. Whenever the backend creates a media player, it applies the desired module
   and device before playback starts.
5. The LibVLC audio-device event updates the actual selection.
6. Only a confirmed actual selection is published as applied and persisted.

### 4.2 Same-module Switch

1. UI or plugin requests a stable selection key.
2. The controller validates it against the current catalog.
3. The backend calls the LibVLC device switch API on the active player.
4. The controller waits for actual-device confirmation.
5. On confirmation it publishes and persists the new selection; on timeout or
   rejection it restores the previous visible state and reports failure.

### 4.3 Cross-module Switch

Changing the LibVLC output module is treated as a playback-session transition:

1. The controller validates the target and asks `PlaybackCoordinator` to switch.
2. The coordinator snapshots media identity, queue generation, play/pause state,
   and position.
3. It closes the active backend session, configures the target module/device,
   and opens a new session through the existing resolver and cache path.
4. It restores a guarded position and the previous play/pause intent.
5. Stale completion is rejected if media identity or queue generation changed.
6. Actual-device confirmation completes the transaction and persists the choice.

This path reuses the existing player and media-cache ownership model; it does not
duplicate cached data or construct a plugin-owned player.

## 5. Disconnect Policy

After each catalog refresh the controller checks whether the confirmed device
still exists.

### 5.1 Default Policy

- Pause playback through `PlaybackCoordinator`.
- Preserve the current media and position.
- Mark the device unavailable.
- Emit a non-modal request for the user to select another destination.
- Do not resume merely because a device later appears.

### 5.2 Automatic Fallback

When `autoFallback` is enabled:

- select the system/default LibVLC destination;
- use the same-module or cross-module path as appropriate;
- restore the previous play/pause intent after confirmation;
- report a visible but non-blocking notification of the fallback.

If no output is available, the controller enters `NoDevice`, preserves playback
context, and waits for a refresh. It does not claim that audio is playing.

## 6. Failure Handling

- Enumeration failure retains the last catalog as stale and reports refresh
  failure; it does not erase a valid preference.
- Unknown selection keys are rejected before touching the backend.
- Device application has a bounded confirmation timeout.
- Failed same-module changes retain the previous confirmed selection.
- Failed cross-module changes attempt to reopen the previous confirmed output.
  If rollback fails, playback remains paused and the controller reports
  `NoDevice` or `Failed` with an actionable message.
- Hot-plug bursts are coalesced so a device dock or Bluetooth reconnect cannot
  cause repeated player rebuilds.
- Shutdown cancels pending refresh, confirmation, and switch transactions.

## 7. Threading

LibVLC list traversal and API calls run on the backend's owning thread. Native
callbacks only write compact event data into the existing VLC event mailbox;
Qt object mutation remains on the Qt thread.

Qt Multimedia hot-plug signals schedule refresh work and never call LibVLC from
their signal stack. UI updates consume immutable controller snapshots.

## 8. Testing

Unit tests use fake backend, settings store, and coordinator ports. They cover:

- module/device enumeration and stable-key deduplication;
- restoring a valid preference and handling a missing preference;
- same-module switching and confirmation timeout;
- cross-module switching with position and play-state restoration;
- rejection of stale coordinator completions;
- persistence only after confirmation;
- default unplug behavior: pause and prompt;
- opt-in fallback behavior and fallback failure;
- no-device state and later catalog recovery;
- coalescing rapid hot-plug notifications;
- graceful behavior when Qt Multimedia support is absent;
- applying the preferred output to every newly created VLC player.

Static integration checks verify that plugins depend only on
`IAudioOutputService` and that no plugin links directly to LibVLC playback or
media-cache ownership APIs.

## 9. Acceptance Criteria

- The current output and available devices appear in the volume popup.
- A selected device remains selected across tracks and application restarts.
- A same-module switch does not restart the current track.
- A cross-module switch restores the same media, position, and play/pause intent.
- Disconnecting the selected device pauses and prompts by default.
- Automatic fallback occurs only after explicit opt-in.
- Device changes are reflected only after backend confirmation.
- The feature works without the optional UI plugin and without Qt Multimedia.
- No new player, queue, network resolver, or media-cache instance is owned by a
  plugin.

## 10. Out Of Scope

- Per-track or per-playlist output routing.
- Simultaneous playback to multiple devices.
- DSP, equalizer, spatial audio, or exclusive-mode controls.
- Platform-native device IDs as the primary persistent identity.
- Automatic installation of audio drivers or operating-system devices.
