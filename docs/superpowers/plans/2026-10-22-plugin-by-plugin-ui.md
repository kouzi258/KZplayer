# Per-plugin UI implementation plan

**Goal:** Inspect and improve every implemented UI plugin individually, including its auxiliary panels and internal transitions.

**Architecture:** Retain the warm neutral theme, host capability boundaries and existing actions. Change each plugin's own layout and content hierarchy. Install motion at explicit plugin state boundaries so standalone pages, internal tabs and dialogs behave consistently without relying on host navigation.

**Tech Stack:** Qt 6 Widgets / QSS / C++17, QTest, MSVC.

**Spec:** User request in this chat: inspect source and optimize all plugins one by one. Preserve registration, role separation, playback and hot unload. No brainstorming, approval checkpoint, new worktree, source push or test upload.

## Shared mechanics

- [x] Extend `widgets/pagetransitioncontroller.*` with automatic show entry, safe local motion boundaries and live-surface veils. Test hide/show, nested navigation and native opt-out.

## Plugin work items

- [x] **Online music** — `plugins/online_music/onlinemusicpage.*`, `accountpanel.cpp`: split title/actions and search, size track columns by available width, arrange account identity separately from credentials, bind account state transitions locally.
- [x] **LAN library** — `plugins/lan_library/lanlibrarypage.*`: shrink server rail at compact widths, keep search/playback controls reachable, adapt table metadata columns, bind catalog states locally.
- [x] **Upload** — `plugins/upload/uploadmodulepage.*`: give file choice, upload history and tags explicit navigation / section hierarchy, preserve file/action validation and incremental progress, animate selected-file and tag-panel changes.
- [x] **Administrator** — `plugins/admin/adminpage.cpp`: label and wrap create-user fields, reduce duplicated groups, separate device operations from user creation, explicitly animate management and account tabs.
- [x] **Mailbox** — `plugins/mailbox/mailboxmodulepage.*`: use a resizable list/detail split, strengthen reading surface, animate actual message selection changes only; preserve selection, filters and archived operations.
- [x] **Playlists** — `playlistmodulepage.cpp`: explicit grid/detail transition, clearer detail actions and compact metadata, improve card presentation without losing drag/drop or add-to-playlist behavior.
- [x] **MV** — `plugins/mv_player/mvcatalogwidget.*`, `mvplayerpage.cpp`: split crowded catalog actions, readable two-line metadata, labels in Chinese, animate catalog and binding dialog locally while excluding native video output.
- [x] **Theme selector** — `plugins/theme_switcher/themeswitcherplugin.*`: add palette swatches and content-width-aware theme choice columns, keep current theme and background action clear, install standalone page entrance.
- [x] **Music assistant** — `plugins/music_assistant/*panel.cpp`, `musicassistantplugin.cpp`: distinct command/feedback launch sections, terminal titles and focused input, two-row feedback filters, independent window entrance.
- [x] **Desktop pet** — `plugins/desktop_pet/desktoppetplugin.cpp`, `petchatpopup.cpp`: group settings, actions and dance customization into distinct sections; shorten technical helper text and preserve attribution; animate settings and chat entry.
- [x] **Visualizer** — `plugins/visualizer/visualizerplugin.cpp`: group mode / motion settings, show intensity value, use live rendering during mode transition, preserve audio subscription and particle limits.

`deepseek_voice` has no UI; its control remains in desktop pet. `sleep_timer` is an empty directory, not an implemented plugin. No placeholder interfaces will be invented.

## Validation and delivery

- [x] Build all 11 UI plugins and their runtime / layout tests using `scripts/build_deepseek_voice.ps1`.
- [x] Extend `tests/ui/tst_pluginlayoutaudit.cpp` to cover the changed auxiliary and compact states. Inspect individual plugin screenshots in light/dark at 720×480 and 1024×680, plus 150% scaling.
- [x] Run relevant plugin lifecycle / action tests and native MV regression. Record per-plugin changes, evidence and remaining limits in `docs/plugin-ui-by-plugin.md`.

Implementation is inline in the existing dirty workspace. Verification and self-review take place after each group; preserve unrelated changes and do not commit automatically.
