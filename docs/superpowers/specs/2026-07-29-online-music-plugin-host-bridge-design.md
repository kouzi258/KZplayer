# Online Music Plugin + Host Capability Bridge Design

## Goal

Move online browsing, search, playback initiation, downloading, and remote
favorite synchronization out of the QtMusic host and into one dynamically
loaded online-music plugin. Keep playback, media caching, file transfer
execution, and local favorite projection owned by the host.

The resulting client must have one playback path and one cache runtime:

```text
Online Music Plugin
    -> IHostMediaActions
        -> PlaybackCoordinator -> MediaCacheGateway -> VLC
        -> DownloadRuntime
        -> local favorite projection
```

## Ownership

### Online Music Plugin

The plugin owns:

- online music list and search requests;
- server response parsing and URL normalization;
- online music page state and presentation;
- selection of playback and download source URLs;
- remote favorite list and mutation requests;
- pending remote favorite retry policy;
- navigation and global-search integration.

### Host

The host owns:

- `PlaybackCoordinator`, playback queue, VLC backend, and snapshots;
- `MediaCacheGateway`, chunk storage, loopback proxy, and prefetch;
- background download execution and task lifetime;
- the local "Liked" projection shared by local and online views;
- plugin lifecycle, session, theme, and configuration infrastructure.

The plugin must not include `qtmusic.h`, access `QtMusic`, construct a playback
backend, or construct a media cache.

## External Seam

`IHostMediaActions` is the only typed media-action interface exposed to the
plugin. It accepts the plugin-neutral `HostMediaTrack` DTO and provides:

- replace a queue and start playback;
- enqueue a background download;
- update the host's local favorite projection.

The interface hides all playback, cache, download file, database, and main
window implementation details. The core plugin adapter exposes it as an
optional host capability so non-media hosts and tests may return `nullptr`.

## Plugin Modules

### OnlineMusicRepository

Uses `IHttpClientManager` to load the online list and search results. It
normalizes relative and loopback URLs against the configured media base URL,
accepts the server's known list field variants, and maps responses to
`HostMediaTrack`.

### OnlineMusicPage

Owns the online list and search-result states. It emits semantic actions for
play, download, favorite mutation, and add-to-playlist. It is styled through
the host theme manager and contains no host-window references.

### OnlineFavoriteController

Owns remote favorite state and synchronization. Optimistic changes are
reflected locally through `IHostMediaActions`. Authentication failures roll
back; transient network failures remain pending and retry after a session
becomes available.

### OnlineMusicPlugin

Owns lifecycle orchestration, widget registration, global-search subscription,
request generation guards, and the three modules above.

## Runtime Flows

### Playback

The plugin passes the visible queue and selected index to the host. The host
adapter maps tracks into `PlaybackQueueItem` values and calls
`PlaybackCoordinator::replaceQueue`. HTTP items consequently use the existing
resolver, cache gateway, loopback proxy, prefetcher, and backend path.

Stopping or reloading the plugin must not stop the active host playback queue.

### Download

The plugin selects the download URL and submits a track. The host download
runtime owns the reply, output file, progress, retry state, and download page.
Its lifetime is independent from the plugin instance, so a plugin reload does
not cancel active downloads.

Downloaded files are final user files and do not reuse incomplete playback
cache chunks.

### Favorites

The plugin loads and mutates remote favorite state. The host stores a local
projection so the main "Liked" page remains useful while the plugin is disabled.
Offline or transiently failed online mutations remain pending; successful
remote synchronization acknowledges and removes them.

### Search

The host global search field publishes a routed online-search request. The
plugin opens its own widget and switches to search-result state. When the plugin
is absent or disabled, the host reports that online search is unavailable and
does not fall back to local music.

## Lifecycle

- The plugin is installed and enabled by default.
- `[Network] NetworkEnabled=false` prevents requests and synchronization work.
- Disabling the plugin removes its navigation and search handler.
- Active playback and downloads continue because the host owns their runtime.
- Async callbacks carry a request generation and cannot update a stopped or
  superseded plugin instance.
- Theme and session changes are consumed through existing plugin interfaces.

## Error Handling

- List and search failures are rendered as non-blocking page states.
- Playback and cache failures use `PlaybackCoordinator` error reporting.
- Failed downloads remain visible and retryable.
- Remote favorite authorization failures roll back optimistic state.
- Transient favorite failures remain queued.
- Plugin stop invalidates all repository generations.

## Legacy Removal

After the plugin is connected, remove the host-owned online and hidden search
pages, online/search lists, list/search requests, online download execution,
and remote favorite synchronization from `QtMusic`. Remove
`qtmusic_online.cpp` from the host target if no host-only behavior remains.

The migration is complete only when there is no second online playback path.

## Verification

- Online-list and search items play through `PlaybackCoordinator`.
- HTTP playback reaches `MediaCacheGateway` and can reuse cached chunks.
- Online items can be downloaded, favorited, and added to a playlist.
- Plugin disable/reload does not stop active playback or downloads.
- Pending favorites synchronize after login.
- Network-disabled mode produces no request loop.
- The plugin target depends on interface/UI support only, not the host
  executable or playback/cache implementations.

