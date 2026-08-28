# JSON Theme Runtime

## Goal

Qt Designer `.ui` files contain layout and widget identity only. Theme values come
from JSON, while QSS remains a structure-only template. A theme change must update
visible, hidden, plugin-owned, and top-level widgets in one GUI-thread commit.

## Ownership

- `styles/themes/*.json` owns colors, typography, metrics, and surface-role mappings.
- `styles/qtmusic.qss` owns selector structure and references JSON-backed tokens only.
- `QtMusicTheme` loads, validates, and normalizes theme JSON.
- `UiStyleController` is the only component allowed to commit style sheets.

## Commit Sequence

1. Freeze updates on every top-level window.
2. Publish the new theme tokens and palette.
3. Clear unmanaged inline styles and assign JSON surface roles to every widget.
4. Commit the generated QSS to `QApplication` and each top-level window.
5. Apply manager-owned surface rules directly to JSON-mapped native child windows.
6. Repolish all visible and hidden widgets.
7. Re-enable updates and repaint each top-level window once.
8. Coalesce one forced full-tree refresh after the triggering input event returns.

New widgets are adopted by the application event filter. New top-level windows
receive the current generated root style before they are shown.

## Failure Handling

Invalid or incomplete JSON falls back to the built-in safe theme. Unknown fields
are ignored so themes can evolve without breaking older clients.
