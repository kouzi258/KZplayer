# QtMusic UI Shell Rewrite Plan

Status: Phase 1 complete; Phase 2 custom widget replacement substantially complete.

## Phase 1: Runtime and Shell

1. Add `ThemeRuntime`.
   - Load existing `ThemeConfig`.
   - Use Fusion style and `QPalette`.
   - Publish one revisioned `ThemeSnapshot`.
   - Update registered standard and custom widgets.

2. Add `ThemeAwareWidget`.
   - Store immutable snapshot.
   - Repaint once per revision.
   - Expose theme token helpers to custom painting.

3. Replace `qtmusic.ui`.
   - New header, navigation rail, content stack, playback bar.
   - Preserve temporary page/control IDs needed by existing business code.
   - Remove native child windows, inline style, and palette properties.

4. Rewrite first custom widgets.
   - `BtForm` becomes painted navigation item.
   - `MusicSlider` becomes painted/interactive progress control.
   - `VolumeTool` becomes palette-driven popup.

5. Switch theme callers.
   - `main.cpp`, `QtMusic`, and `BasicThemeManager` call `ThemeRuntime`.
   - Plugin listeners receive snapshot and palette update.
   - Remove manual polish/refresh calls.

6. Delete old style runtime.
   - Remove `UiStyleController`.
   - Remove `styles/qtmusic.qss`.
   - Remove related CMake and resource entries.

7. Static verification.
   - All `.ui` XML parses.
   - Required compatibility object names exist.
   - No `styleSheet` or `palette` properties in `.ui`.
   - No source references `UiStyleController`.
   - Theme writes occur only in `ThemeRuntime`.

## Phase 2: Page Replacement

1. Replace `CommonPage` and `ListItemBox`.
2. Replace recommendation and lyric pages.
3. Replace module pages and plugin manager surfaces.
4. Move business code from compatibility IDs to `IUiShell`.
5. Delete generated `Ui::QtMusic` dependency from `QtMusic`.

## Phase 3: Plugin Slots

1. Add `UiSlotRegistry`.
2. Wrap plugin contributions in theme-aware surfaces.
3. Remove old plugin navigation buttons and refresh listeners.
