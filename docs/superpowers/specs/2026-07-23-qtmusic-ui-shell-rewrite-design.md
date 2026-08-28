# QtMusic UI Shell Rewrite Design

Date: 2026-07-23
Status: Approved; host shell and theme runtime implemented

## 1. Goal

Replace the current Qt Widgets UI implementation instead of repairing its style
propagation. Preserve playback, library, network, database, and plugin behavior.
Remove direct business dependence on generated `Ui::QtMusic` members.

The rewrite must provide:

- One stable host shell for navigation, content, and playback controls.
- Immediate light/dark theme changes without page navigation or QSS reload tricks.
- Qt Designer `.ui` files used for structure only.
- Custom widgets painted from an immutable theme snapshot.
- Plugin pages mounted through named slots.
- Incremental replacement where each migrated old UI slice is deleted.

## 2. Non-Goals

- Rewriting playback, database, networking, or plugin lifecycle behavior.
- Moving the application to QML.
- Keeping old widget object names as a permanent interface.
- Supporting old inline QSS or widget-owned palettes.
- Recreating every current visual detail.

## 3. Architecture

### 3.1 UiShell Module

`UiShell` is the seam between product behavior and Qt widgets.

Interface:

```cpp
enum class UiRoute {
    Library,
    Favorites,
    Downloads,
    Recent,
    Playlists,
    Plugins,
    Theme,
    PluginPage
};

class IUiShell {
public:
    virtual ~IUiShell() = default;

    virtual QWidget* rootWidget() = 0;
    virtual void navigate(UiRoute route) = 0;
    virtual void mountPage(const QString& pageId, QWidget* page) = 0;
    virtual void unmountPage(const QString& pageId) = 0;
    virtual void showTrack(const TrackPresentation& track) = 0;
    virtual void showPlayback(const PlaybackPresentation& playback) = 0;
};
```

Commands leave the UI through Qt signals:

- `routeRequested(UiRoute)`
- `playRequested()`
- `pauseRequested()`
- `previousRequested()`
- `nextRequested()`
- `seekRequested(qint64)`
- `volumeRequested(int)`
- `localImportRequested()`

Callers do not access navigation buttons, labels, layouts, or stacked widgets.

### 3.2 QtMusicShell Adapter

`QtMusicShell` satisfies `IUiShell`. Its `.ui` contains only:

- Root window surface.
- Header with brand, search slot, and window controls.
- Navigation rail.
- Content stack.
- Persistent playback bar.
- Overlay layer for dialogs and temporary status.

No colors, fonts, palettes, or style sheets are stored in the `.ui` file.

### 3.3 ThemeRuntime Module

`ThemeRuntime` replaces the current QSS refresh pipeline.

Interface:

```cpp
class ThemeRuntime : public QObject {
    Q_OBJECT
public:
    ThemeSnapshot current() const;
    bool apply(const QString& themeId);

signals:
    void themeChanged(const ThemeSnapshot& snapshot);
};
```

Implementation:

- Loads and validates JSON theme files.
- Builds one application `QPalette`.
- Publishes one immutable `ThemeSnapshot`.
- Applies font and palette once to `QApplication`.
- Emits one revisioned `themeChanged` signal.
- Calls `update()` on registered custom-painted widgets.

Standard Qt widgets use palette roles. Custom widgets read `ThemeSnapshot` during
paint. No per-page QSS, forced `polish()`, native-child local style sheet, queued
refresh, or page-switch refresh remains.

### 3.4 ThemeAwareWidget

Custom widgets inherit a small base:

```cpp
class ThemeAwareWidget : public QWidget {
    Q_OBJECT
public:
    void setThemeSnapshot(const ThemeSnapshot& snapshot);

protected:
    const ThemeSnapshot& theme() const;
    virtual void themeChanged();
};
```

`setThemeSnapshot()` stores the snapshot, calls `themeChanged()`, and schedules
one repaint. It never reloads QSS.

Initial custom widgets:

- `NavigationRail`
- `NavigationItem`
- `PlaybackBar`
- `TransportButton`
- `TrackProgress`
- `VolumePopover`
- `TrackListView`
- `TrackListItem`
- `ThemedSurface`

### 3.5 UiSlotRegistry Module

Plugins mount widgets through named slots:

```cpp
enum class UiSlot {
    MainPage,
    Navigation,
    PlaybackAccessory,
    Overlay
};
```

`UiSlotRegistry` validates ownership, prevents duplicate contribution IDs, wraps
plugin widgets in `ThemedSurface`, and removes them on plugin stop or reload.
Plugins receive `ThemeSnapshot`; they do not receive host-private widgets.

## 4. Visual Structure

Default shell follows the personal-player design:

- Quiet header, compact navigation rail, large content workspace.
- Playback bar always visible and independent from page navigation.
- Stage Dark and Studio Light share identical geometry.
- Accent color marks current route and primary playback action only.
- Cards remain limited to repeated content and framed tools.
- Minimum window layout remains usable at 1100x700.
- Long title and artist text elide instead of resizing controls.

## 5. State Flow

```text
Business state
  -> presentation structs
  -> IUiShell methods
  -> shell/custom widget repaint

User input
  -> shell signals
  -> QtMusic coordinator
  -> existing playback/library/plugin behavior

Theme selection
  -> ThemeRuntime::apply
  -> QApplication palette
  -> ThemeSnapshot revision
  -> shell, custom widgets, plugin wrappers
  -> one repaint cycle
```

## 6. Replacement Plan

### Phase 1: New Host Shell

- Add `IUiShell`, `QtMusicShell`, `ThemeRuntime`, and theme-aware base widgets.
- Replace main header, navigation, content host, and playback bar.
- Adapt existing pages into content slots without redesigning page internals.
- Remove current `UiStyleController`, giant QSS, skin handler, and shell style code.

### Phase 2: Page Rewrite

- Replace local library, favorites, recent, downloads, playlists, plugin manager,
  theme page, lyrics, and list items.
- Replace `BtForm`, `CommonPage`, `ListItemBox`, `MusicSlider`, and `VolumeTool`.
- Delete each old `.ui/.cpp/.h` group after its replacement is wired.

### Phase 3: Plugin UI Contract

- Route plugin contributions through `UiSlotRegistry`.
- Remove host-private widget access and compatibility refresh calls.
- Keep fallback wrappers for plugins using the previous theme interface.

## 7. Failure Handling

- Invalid theme JSON: use built-in Stage Dark snapshot.
- Missing plugin page: show host-owned error surface; playback continues.
- Plugin widget exception during lifecycle: unmount contribution; shell remains.
- Missing artwork: use theme-aware placeholder.
- Unknown route: remain on current page and log route ID.

## 8. Verification

- Theme revision changes exactly once per selection.
- Header, navigation, content, playback bar, hidden pages, and plugin wrappers use
  the same revision before repaint.
- No source outside `ThemeRuntime` writes application palette.
- No `.ui` contains `styleSheet` or `palette`.
- No business source reads `Ui::QtMusic` members.
- Main shell works at 1100x700 and common DPI scales.
- Existing playback continues while navigating or changing theme.

## 9. Deletion Rules

Migration is replace-don't-layer:

- Do not make new shell call `UiStyleController`.
- Do not keep both old and new navigation.
- Do not bridge new widgets by copying old QSS.
- Remove obsolete files from CMake when replacement lands.
- Compatibility adapters may translate business data, never styling behavior.
