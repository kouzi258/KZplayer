# Pluginized Extension Navigation Design

Date: 2026-07-28
Status: Approved design, implementation plan ready

## Objective

Remove the legacy extension area and all feature-specific Upload, Mailbox,
Favorites Management, and Plugin Management navigation from the QtMusic host.
Upload and Mailbox become independently loadable plugins that are disabled by
default. Playlist navigation moves into My Music. Favorites Management becomes
a background synchronization service behind the existing I Like experience.

The host must provide only generic navigation, plugin hosting, runtime services,
and title-bar entry points. It must not know concrete extension plugin IDs or
page classes.

## Host Responsibilities

The QtMusic host retains four UI responsibilities:

1. Provide the stable primary navigation shell.
2. Mount and unmount plugin widgets through PluginWidgetHost.
3. Provide title-bar entry points for Plugin Management and Theme.
4. Expose generic runtime services for sessions, HTTP, configuration, events,
   and styling.

The following host pages and their feature-specific routing are removed:

- UploadModulePage
- MailboxModulePage
- FavoritesModulePage

PluginControlPage remains a host-owned administrative page because it controls
the plugin runtime itself. It is opened only from the title-bar gear button.

## Plugin Boundaries

### Upload

Upload is delivered as `QtMusicUploadPlugin`. It owns its page, upload tasks,
network manager, quota presentation, and upload-specific state. It depends only
on public runtime interfaces.

### Mailbox

Mailbox is delivered as `QtMusicMailboxPlugin`. It owns its page, inbox cache,
message details, refresh behavior, and mailbox-specific network requests. It
depends only on public runtime interfaces.

### Playlist

The existing Playlist plugin remains independently loadable. Its navigation
placement changes from the removed extension group to My Music.

### Theme

The Theme plugin remains hidden from the sidebar. The existing title-bar theme
button opens its page through generic plugin widget routing.

### Favorites Synchronization

The visual Favorites Management page is removed. Its persistence and remote
synchronization responsibilities move into `FavoriteSyncService`, which works
behind the existing I Like page.

Local favorite changes remain immediately visible and usable. Remote failures
must not revert local state. Pending operations are retained and retried after
the session or network becomes available.

## Runtime Interfaces

### User Session Service

Add a generic `IUserSessionService` available through the plugin core context.
It exposes:

- logged-in state
- user ID
- username
- access token
- session change notifications

Plugins must not read QtMusic members, AuthSession implementation details, or
host-owned widgets.

### Plugin Metadata

Plugin metadata gains the following generic declarations:

```text
defaultEnabled: true | false
navigationPlacement: hidden | my_music | online_music
requiresSession: true | false
capabilities: [stable semantic capability IDs]
```

Upload and Mailbox declare:

```text
defaultEnabled: false
navigationPlacement: hidden
requiresSession: true
```

Playlist declares `navigationPlacement: my_music` and the
`music.playlist` capability. Theme declares `navigationPlacement: hidden` and
the `ui.theme-selector` capability. Host actions resolve these capabilities
through PluginManager instead of naming a concrete plugin ID.

The host must interpret metadata generically. It must not branch on concrete
plugin IDs to determine activation or navigation.

## Activation Policy

Plugin activation uses this precedence:

1. An existing user enable or disable decision.
2. The plugin's `defaultEnabled` value when first discovered.

A disabled plugin may be discovered and displayed in Plugin Management, but it
must not be started, create its widget, allocate its network manager, or issue
network requests.

Enabling a plugin persists the user decision and starts the plugin. Disabling a
plugin first closes and unmounts its page, then stops it and unloads its DLL.

## Data Flow

Session changes flow through a generic service:

```text
Authentication
  -> IUserSessionService
  -> sessionChanged
  -> Upload / Mailbox / FavoriteSyncService
```

Upload completion is published through the event bus as
`music.upload.completed`. Mailbox may react by refreshing, but Upload and
Mailbox must not directly reference one another.

When a session expires, session-dependent plugins cancel or ignore pending
requests and present their logged-out state. Opening a session-dependent plugin
while logged out must not issue a network request.

## Navigation

The sidebar becomes:

```text
Online Music
  Recommendation
  Radio
  Music Hall

My Music
  I Like
  Local Downloads
  Recently Played
  Playlist
```

Playlist is inserted dynamically by PluginWidgetHost according to its metadata.
If online features are disabled, the existing policy may hide Online Music.
There is no Extension Features heading, container, empty placeholder, or fixed
extension entry.

The title-bar action order is:

```text
Plugin Management | Theme | Minimize | Maximize | Close
```

The Plugin Management action uses a gear icon and opens PluginControlPage.
Theme uses the existing theme icon and opens the Theme plugin page. Upload and
Mailbox are enabled and opened from Plugin Management and do not occupy sidebar
space.

## Plugin Widget Lifecycle

PluginWidgetHost owns generic widget mounting and routing:

1. Discover plugin metadata.
2. Start only enabled plugins.
3. Create navigation only when `navigationPlacement` is not `hidden`.
4. Mount a plugin page when requested.
5. Before stop, disable, or hot reload, remove the widget from the host stack.
6. Destroy plugin-owned widgets before unloading the DLL.
7. Remove event subscriptions before completing plugin shutdown.

Failure to load one plugin must not prevent host startup or other plugins from
loading. Plugin Management displays the failure state and diagnostic message.

## Error Handling

- Missing or invalid DLL: retain a failed plugin record and expose the reason.
- Logged-out session: show a plugin-owned logged-out state without networking.
- Session invalidation: cancel or disregard in-flight authenticated work.
- Upload or mailbox network failure: preserve user-visible local state and
  allow explicit retry.
- Favorite synchronization failure: retain local truth and queue the remote
  operation.
- Hot reload failure: leave the plugin stopped and report the failure instead
  of retaining a stale widget or instance.

Playback and the immersive playback page must remain independent from all
extension failures.

## Static Acceptance Criteria

- The host target no longer compiles `uploadmodulepage.*`,
  `mailboxmodulepage.*`, or `favoritesmodulepage.*`.
- Host code no longer stores or references those concrete page types.
- Host routing contains no Upload, Mailbox, Playlist, or Theme plugin ID
  special cases.
- `qtmusic.ui` contains no Extension Features section or legacy entries.
- Upload and Mailbox are separate plugin targets and default to disabled.
- A newly discovered disabled network plugin creates no network manager.
- User activation decisions persist across application restarts.
- Playlist is injected into My Music through metadata.
- Plugin Management opens from the title-bar gear button.
- Theme opens from the title-bar theme button.
- I Like remains functional while favorite synchronization is offline.
- Theme switching, playback coordination, and immersive playback retain their
  current behavior.

## Verification Scope

Implementation verification is limited to source, CMake, UI XML, QRC, JSON, and
interface consistency checks. Per project workflow, compilation and runtime
testing are performed by the user.
