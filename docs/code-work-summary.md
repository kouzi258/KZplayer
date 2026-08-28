# QtMusic Codebase Summary

## Current Shape

QtMusic is a Qt6/CMake desktop music player that is being moved toward a plugin plus host framework. The host owns the shell, navigation, playback, local library, runtime configuration, global style control, and plugin loading. Feature pages are expected to either live behind plugin interfaces or call a narrow host Module instead of carrying their own infrastructure.

## Active Modules

- `RuntimeConfig`: the single Module for config file loading, feature flags, and network endpoint resolution.
- `QtMusicStyleRuntime`: the shared style runtime used by the host and UI plugins. It owns theme tokens, application QSS, style refresh, and theme transaction events.
- `PluginManager` and related plugin files: discovery, dependency ordering, loading, hot reload, persistent enable state, and widget hosting.
- `PluginWidgetHost`: mounts plugin UI into the host shell through `IPluginWidget`.
- `playlist_module/playliststore.*`: the retained playlist persistence Module. Older standalone playlist demo files were removed.
- `QtMusicServerFastify`: the current modular server project. Generated `node_modules` and `dist` are intentionally not kept in the source tree.

## New Constraints

- Runtime/private endpoints must come from `config.ini` or environment variables through `RuntimeConfig`.
- `config.ini`, logs, database files, build folders, dependency folders, and IDE user files are local-only.
- Application and custom-widget styles must flow through `UiStyleController` / `QtMusicStyleRuntime`.
- New UI feature pages should be plugin-hosted when practical, or wrapped behind a small host Module when immediate extraction would be too risky.
- Historical demo projects, generated build trees, obsolete server versions, and full source forks should not remain in the project root.

## Known Transition Areas

- Some host pages still directly own network and database implementation details. These are tolerated only as temporary adapters and should be deepened behind smaller Modules.
- The old `NoWebQtMusic` source fork was removed. Offline/no-web behavior should now be expressed through `RuntimeConfig`, feature flags, and plugin enablement instead of a duplicated client tree.
- Root VLC and third-party logging files are still referenced by CMake/runtime paths, so they are dependencies rather than removable history.
