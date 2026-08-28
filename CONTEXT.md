# QtMusic Context

## Glossary

- **UI plugin**: A plugin that contributes a visible QtMusic page or tool to the host UI. It implements the plugin interface and provides a widget that the host can mount.
- **Plugin Widget Host**: The host-side module that turns a started UI plugin into a navigation entry and a page in the main UI frame.
- **Plugin Runtime**: The module responsible for discovering plugins, resolving dependencies, ordering startup and shutdown, and managing reload/disable state.
- **Plugin metadata reader**: The Plugin Runtime's internal module for scanning plugin directories, recognizing platform plugin libraries, and reading Qt plugin metadata.
- **Plugin load cache**: The Plugin Runtime's internal module that copies plugin binaries to a cache path before loading and removes cached binaries after unload or failed load.
- **Plugin hot reload watcher**: The Plugin Runtime's internal module that owns filesystem watching for plugin directories and loaded plugin binaries.
- **Plugin dependency resolver**: The Plugin Runtime's internal module for deriving plugin load order and reverse-dependent shutdown/reload order from declared dependencies.
- **Playlist plugin messages**: The contract module that creates and parses EventBus payloads shared by the host and playlist UI plugin.
- **Auth session**: The module that owns current login identity, remembered-login persistence, and login-name lookup for QtMusic network features.
- **Auth messages**: The module that names authentication/favorite WebSocket message types and creates/parses their business payloads.
- **WebSocket protocol**: The module that creates outbound WebSocket request envelopes and parses inbound response envelopes.
- **Plugin info snapshot**: Read-only public information about a plugin that can be shown in UI or logs without exposing runtime internals.
- **Plugin runtime record**: Internal Plugin Runtime state that may hold loader objects, plugin instances, cache paths, and lifecycle bookkeeping.
- **Plugin admin model**: The admin-facing module that converts Plugin Runtime snapshots and lifecycle actions into table rows, summaries, and action results for management UI adapters.
- **Plugin persistent state**: The storage module that reads and writes durable plugin runtime preferences such as disabled plugin IDs.
- **Core plugin facilities**: The host-provided managers shared by plugins, including the event bus, config, logging, HTTP, database, and theme adapters.
- **Plugin core paths**: The core facilities helper that owns default plugin state, cache, and config file locations.
- **Plugin event bus**: The core facilities module that owns plugin event subscription, delivery, duplicate suppression, and receiver cleanup.
- **Plugin config manager**: The core facilities module that owns plugin configuration values, groups, persistence, and change watchers.
- **Host UI frame**: The permanent QtMusic shell that owns global navigation, playback controls, and the page container while feature UI moves into UI plugins.
- **Server playlist module**: The Fastify server module that owns remote playlist metadata, playlist-song links, and playlist WebSocket/HTTP payloads for playlist UI plugins.
- **Playback Queue**: The client-side module that owns the ordered songs currently loaded into the player and exposes the current playback item to UI, history, lyrics, and playlist adapters.
- **Playback History**: The client-side module that records the current Playback Queue item into the recent-played library and refreshes the recent page.
- **Theme Context**: The host-side module that exposes the current theme snapshot, token values, QSS rendering, persistence, and plugin widget refresh behavior.
- **Theme switcher plugin**: A UI plugin that changes the active Theme Context through the public plugin interface and verifies host/plugin theme inheritance.
