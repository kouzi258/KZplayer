# UI comfort refresh

> Execute inline; the user has approved independent design and implementation.

**Goal:** Make the music player and its plugin pages calm, readable and comfortable, with Claude-inspired warm neutrals and restrained accents.

**Architecture:** Keep the existing theme token API and plugin architecture. Refine shared QSS and built-in palettes, then improve the production shell and responsive library rows. Preserve scene themes and user theme selections. Avoid page screenshot animations or per-frame layout changes around native VLC surfaces.

**Tech:** Qt 6 Widgets, QSS, JSON theme tokens, QTest, MSVC / CMake.

**Constraints:** Preserve existing work, playback/account/admin behavior, and all plugins. No brainstorming or approval checkpoint. No source upload requested in this turn.

- [x] Refine shared surfaces, typography, controls, focus, tables, tabs and scrolling; update light / dark / paper palettes and fallback values.
- [x] Improve shell spacing, navigation overflow, brand/search/player presentation and keyboard access.
- [x] Replace fixed library column widths with responsive, elided rows and matching headers.
- [x] Build QtMusic plus layout, scene and immersive test targets; inspect rendered light/dark screenshots and fix clipping.
- [x] Record final verification and limitations in docs/ui-comfort.md.

Validation: `scripts/build_deepseek_voice.ps1 -Targets @('QtMusic','QtMusicPluginLayoutAuditTest','QtMusicThemeSceneTest','QtMusicImmersivePlaybackLayoutTest')`; run matching CTest groups with Qt bin on PATH. Extend the existing layout audit with the actual shell and compact library fixtures, checking keyboard navigation and row bounds. Inspect screenshots at standard and increased scale.

## Follow-up: page transitions

User requested smoother transitions after reviewing the first changes.

- [x] Add a reusable 190 ms fade / slight upward entrance controller for the host stack, mounted nested stacks, and immersive playback entrance.
- [x] Keep navigation immediate; cancel stale effects on rapid switching, input, resize, hide, theme updates and reduced motion. Exclude native video surfaces. Use a lightweight veil for scene themes and very large surfaces.
- [x] Test transition lifecycle, native opt-out, keyboard / pointer responsiveness, nested navigation, removal and resize; rerun layout / immersive / MV checks and inspect transition frames.
- [x] Document the behavior and final validation.
