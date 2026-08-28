# Online Music Plugin + Host Capability Bridge Implementation Plan

## 1. Add the host media-action seam

- Add `interface/HostMediaTrack.h`.
- Add `interface/IHostMediaActions.h`.
- Extend `IBasePlugin` with an optional `hostMediaActions()` capability.
- Forward the capability from `CorePluginAdapter`.
- Add a host adapter that maps playback requests to `PlaybackCoordinator`,
  downloads to the host download runtime, and favorites to the local
  projection.

## 2. Extract host download execution

- Move network reply, file naming, progress, and task bookkeeping out of
  `QtMusic::onDownloadRequested`.
- Keep `DownloadPage` as the host task presentation.
- Ensure task ownership is independent from plugin lifetime.

## 3. Create the online-music plugin

- Add plugin metadata with `online_music` navigation placement and default
  enablement.
- Add repository response parsing and URL normalization.
- Add an online/search page using plugin-owned widgets.
- Add plugin lifecycle orchestration and generation guards.
- Route play and download actions through `IHostMediaActions`.

## 4. Move favorite synchronization

- Move remote favorite list/mutation behavior into the plugin.
- Retain the host's durable local projection.
- Route session changes to retry pending online mutations.
- Keep local favorites usable with the plugin disabled.

## 5. Connect host navigation and search

- Let plugin metadata create the online-music navigation entry.
- Publish global search requests through the event bus.
- Open the plugin page when it accepts a search.
- Preserve theme inheritance and refresh behavior.

## 6. Remove the legacy path

- Delete host-created online and search pages.
- Delete host online/search list state.
- Remove direct signal connections to those pages.
- Remove host list/search requests, online download code, and remote favorite
  synchronization.
- Remove `qtmusic_online.cpp` from the host target when empty.

## 7. Static verification

- Check plugin headers for forbidden host/playback/cache includes.
- Check CMake target dependency direction.
- Check that every declared plugin method has an implementation.
- Check JSON, QRC, and CMake source registration.
- Do not compile or run the client; the user performs build and runtime tests.

