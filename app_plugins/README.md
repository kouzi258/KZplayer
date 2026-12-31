# QtMusic App Plugins

`qt_music.deepseek_voice` is the default-enabled, headless DeepSeek pet speech
plugin, built as `QtMusicDeepSeekVoicePlugin`. It requires `host.assistant-chat@1`
and `host.assistant-voice@1`. The host owns its Qwen3-TTS MCP process and PCM output;
the plugin observes new completed replies and submits cancellable speech intents
while the desktop pet is active and its voice assistant switch is enabled. The
switch lives in pet settings and its right-click menu; there is no voice page.
See `docs/deepseek-voice.md` for model configuration and lifecycle behavior.

Put QtMusic business plugin libraries in this directory.

### Exposing a plugin to the music assistant

The playback speed plugin in `plugins/playback_speed` is a working example. Implement
`IPluginMusicTools`, declare it in `Q_INTERFACES`, and include one fenced
`qtmusic-tools` JSON array in the plugin README. Call
`qtmusic_embed_tool_readme(target directory)` in CMake and return the embedded
`qtMusicToolReadme` bytes from `toolReadme()`. The DLL carries the README for the
same build. Each tool has a unique `plugin.<module>.<action>` name, description,
`readOnly` flag and closed object parameter schema. Write tools declare positive
intent patterns in `intents`. An optional `arguments` object binds a matched
phrase to the exact argument values. See the speed README for a complete example.

Handle each tool in `invokeTool` on the GUI thread and return its result, including
a user-facing `message` when appropriate. The host issues a new generation on
activation and withdraws the tools before stopping the provider. In Settings →
Assistant and plugins, **查看 AI 工具 README** opens the active catalog for this
player instance. The command terminal lists the same tools through `/help`.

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
- `qt_music.mv_player`: the default-enabled MV player in My Music, built as `QtMusicMvPlayerPlugin`. Reuses the bundled libVLC runtime for local video and direct server stream URLs; provides playback, seeking when supported, volume, mute and fullscreen controls. Owns a separate video player, releases playback during lifecycle quiesce/unload, and does not persist stream URLs. See [MV player usage and build notes](../docs/mv-player.md).
- `qt_music.lan_library`: the trusted LAN catalog page. It consumes the host-owned `network.lan-connection` capability and delegates playback, downloads, and favorites back to the host.
- `qt_music.visualizer`: the default-enabled visualization embedded in the lyrics page (no sidebar entry), built as `QtMusicVisualizerPlugin`. Consumes playback snapshots and the host's 32-band visual spectrum (with an eight-band fallback); owns only presentation state. Spectral Tide, Pulse Field and Particle Wave add peak trails, reflections and bounded beat effects. The lyrics header toggles between the record and plugin, retaining transport controls and the current lyric. Particle Wave mirrors/interpolates 32 measured bands into 240 spokes and bounds the particle pool at 180. Audio subscription and rendering stop when hidden, paused or quiesced. Implements lifecycle participation for hot reload and rollback; mode, motion and intensity preferences use `Visualizer/v1/`.
- `qt_music.desktop_pet`: the default-enabled whale-girl desktop companion and settings page. Built as `QtMusicDesktopPetPlugin`, with embedded transparent animation sheets and licenses. Consumes host music snapshot/audio events; owns no player or decoder. Double-click opens the themed chat input; playback actions remain in the context menu. Chat uses `host.assistant-chat` for persistent model conversations and `host.music-commands` for manual commands, independently of the assistant debug plugin. The host owns the API key, network requests, history and tool orchestration; the pet shows themed message bubbles and expression stickers. Hidden pets release audio subscriptions; stop/cleanup closes chat ownership and windows. Artwork attribution: `plugins/desktop_pet/assets/NOTICE.md`.
- `qt_music.music_assistant`: the default-disabled music tool command/feedback views, built as `QtMusicMusicAssistantPlugin`. Requires `host.music-commands >=1.0.0 <2.0.0`; opens two independently hidden windows and uses structured request IDs and feedback cursors. M2 adds library/server search, tags, playback and durable playlist creation/addition. M3 model conversations use the separate host-owned `host.assistant-chat` capability; these debug windows remain optional. Pending work participates in quiesce, cancellation, rollback and unload.

Feature plugins that provide UI should implement both `IBasePlugin` and `IPluginWidget`. The host creates an entry in the extension area when the plugin starts, and removes it before the plugin stops or unloads.

Host/plugin communication uses declared host capability interfaces or `interface/PluginEvents.h` and `IBaseEventBus`, without direct `QtMusic` or page-class references. Music commands use `IHostMusicCommands`; EventBus sender IDs are not authorization.
