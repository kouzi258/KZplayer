# QtMusic App Plugins

Put QtMusic business plugin libraries in this directory.

Do not use the `plugins` directory for QtMusic business plugins. The packaged app already uses `plugins` for VLC runtime plugins.

Supported library suffixes:

- Windows: `.dll`
- Linux: `.so`
- macOS: `.dylib` or `.so`

Each plugin should implement `IBasePlugin` from `interface/IBasePlugin.h` and export Qt plugin metadata with `Q_PLUGIN_METADATA`.

Recommended metadata keys:

```json
{
  "id": "example.plugin",
  "name": "Example Plugin",
  "version": "1.0.0",
  "description": "Short plugin description",
  "author": "Your Name",
  "dependencies": ["other.plugin"]
}
```

Use a stable `id`. The host uses it for dependency checks, disable/enable state, hot reload, and manual reload.

The host scans these directories on startup:

- Current working directory: `app_plugins`
- Application directory: `app_plugins`
- Parent of application directory: `../app_plugins`

Hot reload is enabled by default. The host loads plugins from a shadow copy in `.plugin_cache`, so replacing the original plugin file can trigger unload, dependency-aware reload, initialize, and start.

## Built-in feature plugins

The first migrated built-in feature plugin is:

- `qt_music.playlist`: the playlist module. It is built by the `QtMusicPlaylistPlugin` CMake target and copied into the app `app_plugins` directory after build.
- `qt_music.lan_library`: the trusted LAN catalog page. It consumes the host-owned `network.lan-connection` capability and delegates playback, downloads, and favorites back to the host.

Feature plugins that provide UI should implement both `IBasePlugin` and `IPluginWidget`. The host creates an entry in the extension area when the plugin starts, and removes it before the plugin stops or unloads.

Host/plugin communication should go through `interface/PluginEvents.h` and `IBaseEventBus` instead of direct `QtMusic` or page-class references.
