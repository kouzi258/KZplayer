# Pluginized Extension Navigation Implementation Plan

Date: 2026-07-28
Design: `docs/superpowers/specs/2026-07-28-pluginized-extension-navigation-design.md`
Verification policy: source-level checks only; the user compiles and runs QtMusic.

## Goal

Remove the legacy Extension Features UI and all concrete Upload, Mailbox, and
Favorites Management page dependencies from the QtMusic host. Deliver Upload
and Mailbox as default-disabled plugins, move Playlist navigation into My Music,
place Plugin Management beside Theme in the title bar, and keep favorite
synchronization behind I Like.

## Phase 1: Generalize Plugin Contracts

### 1. Extend plugin metadata

Modify:

- `pluginmetadata.h`
- `pluginmetadatareader.h`
- `pluginmetadatareader.cpp`
- `pluginmanager.h`
- `pluginmanager.cpp`
- plugin JSON files under `plugins/`

Add:

- `defaultEnabled`
- `navigationPlacement`
- `requiresSession`
- `capabilities`

Use a typed navigation placement value with these supported strings:

- `hidden`
- `my_music`
- `online_music`

Unknown values must fall back to `hidden` and produce a metadata diagnostic.
Existing plugins without the new fields remain enabled by default. This keeps
third-party compatibility while requiring new plugins to declare their intent.

### 2. Persist explicit activation decisions

Modify:

- `pluginpersistentstate.h`
- `pluginpersistentstate.cpp`
- `pluginmanager.h`
- `pluginmanager.cpp`

Replace the one-sided disabled-ID model with explicit activation overrides:

```text
plugin ID -> enabled | disabled
```

Resolution order:

1. persisted user decision
2. metadata `defaultEnabled`

Retain read compatibility with the existing disabled-ID JSON representation.
When the user enables a default-disabled plugin, persist the enabled override so
it remains enabled after restart.

Expose the resolved activation state in `PluginInfo` so PluginControlPage does
not need to reproduce policy logic.

### 3. Add a generic user session service

Add:

- `interface/IUserSessionService.h`
- `usersessionservice.h`
- `usersessionservice.cpp`

Modify:

- `interface/IBasePlugin.h`
- `plugincore.h`
- `plugincore.cpp`
- `qtmusic.h`
- `qtmusic.cpp`
- `qtmusic_auth.cpp`
- `interface/PluginEvents.h`
- `CMakeLists.txt`

The service exposes read-only session state:

- logged-in state
- user ID
- username
- token

`CorePluginAdapter` exposes the service through the generic plugin core.
Authentication publishes a generic session-changed event after login, token
replacement, remembered-session restoration, and logout. Plugins read the
latest snapshot from `IUserSessionService` when handling that event.

Do not expose `QtMusic`, `AuthSession`, or UI types through the interface.

Static check:

```powershell
Select-String -Path plugins\**\*.cpp -Pattern 'QtMusic|AuthSession'
```

Expected result: no concrete host/session dependencies in plugin sources.

## Phase 2: Make PluginWidgetHost Placement-Aware

### 4. Replace the single extension entry target

Modify:

- `pluginwidgethost.h`
- `pluginwidgethost.cpp`
- `qtmusic.ui`
- `qtmusic.h`
- `qtmusic.cpp`

Change PluginWidgetHost from one fixed entry parent/layout to registered
navigation targets keyed by placement. Register My Music and, when retained,
Online Music targets from the host.

Change mounting to accept the plugin's resolved metadata. Mounting behavior:

- always register the plugin page in the page stack
- create a `BtForm` only for a non-hidden placement
- insert the button into the matching registered target
- refuse unknown placements without falling back to an unrelated group

Keep page ownership with the plugin. Before unmounting, remove the page from the
stack and destroy the navigation button.

Remove the old boolean-only navigation decision once Theme and Playlist have
migrated to metadata. Delete `IPluginWidgetNavigation.h` if no source references
remain.

### 5. Remove the Extension Features UI

Modify:

- `qtmusic.ui`
- `qtmusic.cpp`
- `qtmusic.h`
- `qtmusic_navigation.cpp`

Delete:

- `extensionSectionLabel`
- `extensionMusic`
- Favorites Management entry
- Upload entry
- Mailbox entry
- old Playlist placeholder
- old Plugin Management sidebar entry
- corresponding `BtForm` members, IDs, signal connections, and switch cases

Add a neutral plugin navigation insertion layout immediately after the fixed My
Music entries. Playlist will be inserted there by metadata.

Static check:

```powershell
Select-String -Path qtmusic.ui,qtmusic*.cpp,qtmusic.h `
  -Pattern 'extensionSectionLabel|extensionMusic|favoritesEntry|uploadEntry|mailboxEntry|pluginEntryButton'
```

Expected result: no matches.

## Phase 3: Move Administration to the Title Bar

### 6. Add the Plugin Management gear action

Modify:

- `qtmusic.ui`
- `qtmusicshell.h`
- `qtmusicshell.cpp`
- `qtmusic.h`
- `qtmusic.cpp`
- `qtmusic_navigation.cpp`
- `images.qrc` only if the existing generated gear asset is not already present

Place a small themed gear button immediately to the left of the Theme button.
Give it a tooltip and the same hover/pressed behavior as other title-bar icon
buttons.

The button opens the host-owned PluginControlPage. It must not route through a
sidebar `BtForm`, use a plugin ID, or depend on the current content page.

Keep the Theme button behavior unchanged: it opens the Theme plugin through
generic plugin widget routing.

## Phase 4: Extract Upload as a Plugin

### 7. Move Upload implementation out of the host target

Add:

- `plugins/upload/uploadplugin.h`
- `plugins/upload/uploadplugin.cpp`
- `plugins/upload/uploadplugin.json`

Move:

- `uploadmodulepage.h` -> `plugins/upload/uploadmodulepage.h`
- `uploadmodulepage.cpp` -> `plugins/upload/uploadmodulepage.cpp`

Modify:

- `CMakeLists.txt`
- Upload page construction and session setup

Create `QtMusicUploadPlugin` implementing:

- `IBasePlugin`
- `IPluginWidget`
- `IPluginWidgetPresentation`

Metadata:

```json
{
  "defaultEnabled": false,
  "navigationPlacement": "hidden",
  "requiresSession": true
}
```

The plugin creates UploadModulePage only during initialization after it has
actually been enabled and loaded. The page gets server configuration through
the generic config/HTTP service and session state through
`IUserSessionService`.

On session changes:

- refresh username, user ID, and token
- cancel or invalidate authenticated pending work on logout
- show a logged-out state without issuing requests

Publish `music.upload.completed` through the event bus after a successful
upload.

Remove Upload sources from the QtMusic executable source list.

## Phase 5: Extract Mailbox as a Plugin

### 8. Move Mailbox implementation out of the host target

Add:

- `plugins/mailbox/mailboxplugin.h`
- `plugins/mailbox/mailboxplugin.cpp`
- `plugins/mailbox/mailboxplugin.json`

Move:

- `mailboxmodulepage.h` -> `plugins/mailbox/mailboxmodulepage.h`
- `mailboxmodulepage.cpp` -> `plugins/mailbox/mailboxmodulepage.cpp`

Modify:

- `CMakeLists.txt`
- Mailbox page construction and session setup

Create `QtMusicMailboxPlugin` implementing:

- `IBasePlugin`
- `IPluginWidget`
- `IPluginWidgetPresentation`

Metadata matches Upload's default-disabled, hidden, session-required policy.

The plugin reads session/server state only from generic runtime services. It
subscribes to:

- the generic session-changed event
- `music.upload.completed`

Refresh after upload through the event bus without directly depending on the
Upload plugin or requiring it as a hard dependency.

Remove Mailbox sources from the QtMusic executable source list.

## Phase 6: Replace Favorites Management with Background Sync

### 9. Extract non-visual favorite synchronization

Add:

- `favoritesyncservice.h`
- `favoritesyncservice.cpp`

Modify:

- `qtmusic.h`
- `qtmusic.cpp`
- `qtmusic_library.cpp`
- `qtmusic_auth.cpp`
- `CMakeLists.txt`

Extract reusable persistence and synchronization behavior from
FavoritesModulePage:

- read current local favorite state
- enqueue add/remove operations
- synchronize when network and session are available
- retain failed operations for later retry
- publish lightweight sync-state changes for I Like

Local favorite state remains authoritative for immediate UI and playback. A
remote failure must not remove a locally liked song.

Delete after extraction:

- `favoritesmodulepage.h`
- `favoritesmodulepage.cpp`

Do not create a replacement settings or management page.

## Phase 7: Migrate Existing Plugin Metadata

### 10. Move Playlist into My Music

Modify:

- `plugins/playlist/playlistplugin.json`
- `plugins/playlist/playlistplugin.h`
- `CMakeLists.txt` if interface sources change

Declare:

```text
defaultEnabled: true
navigationPlacement: my_music
requiresSession: false
capabilities: [music.playlist]
```

Remove the old navigation interface implementation if metadata now fully
describes placement.

Verify that Playlist does not require a host switch case or hard-coded plugin
ID to create its sidebar entry.

### 11. Keep Theme title-bar only

Modify:

- `plugins/theme_switcher/themeswitcherplugin.json`
- `plugins/theme_switcher/themeswitcherplugin.h`

Declare:

```text
defaultEnabled: true
navigationPlacement: hidden
requiresSession: false
capabilities: [ui.theme-selector]
```

Remove the old navigation interface implementation after PluginWidgetHost uses
metadata.

## Phase 8: Remove Host Residue

### 12. Delete concrete module routing and ownership

Modify:

- `qtmusic.h`
- `qtmusic.cpp`
- `qtmusic_navigation.cpp`
- `qtmusic_auth.cpp`
- `CMakeLists.txt`

Remove:

- page allocation and `stackedWidget->addWidget` calls
- Upload-to-Mailbox direct signal wiring
- Upload and Mailbox authentication setup
- server-context refresh helpers that exist only for those pages
- concrete page pointer comparisons
- fixed navigation cases for Favorites Management, Upload, Mailbox, and Plugin
  Management
- includes and forward declarations for the removed page classes

Retain only generic session publishing, generic plugin widget routing, and the
host-owned PluginControlPage.

Static check:

```powershell
Select-String -Path *.h,*.cpp,CMakeLists.txt `
  -Pattern 'UploadModulePage|MailboxModulePage|FavoritesModulePage'
```

Expected result: matches only inside the two plugin directories for Upload and
Mailbox; no FavoritesModulePage matches.

## Phase 9: Static Verification

### 13. Validate structured files

Perform source-only checks:

- parse every plugin JSON file
- parse `qtmusic.ui` and `images.qrc` as XML
- verify all CMake source paths exist
- verify no deleted file remains in the host source list
- verify new interface headers are included by their consumers
- verify every `Q_PLUGIN_METADATA` file exists
- verify Upload and Mailbox declare `defaultEnabled: false`
- verify Playlist declares `my_music`
- verify Theme declares `hidden`

### 14. Scan architecture invariants

Confirm:

- QtMusic host has no Upload, Mailbox, or Favorites Management concrete page
  type.
- PluginManager applies persisted decisions before metadata defaults.
- Disabled plugins are discovered but not loaded.
- PluginWidgetHost routes by metadata, not plugin ID.
- No Extension Features text or object name remains.
- Plugin Management has exactly one visible entry: the title-bar gear.
- Theme has exactly one visible entry: the title-bar theme button.
- Playlist has exactly one visible entry under My Music.
- Upload and Mailbox have no fixed navigation entry.

Do not compile, launch, or debug QtMusic. Report the exact files changed and the
static checks completed so the user can compile and test locally.
