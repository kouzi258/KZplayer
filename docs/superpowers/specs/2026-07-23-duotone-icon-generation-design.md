# QtMusic Adaptive Duotone Icon Generation Design

Date: 2026-07-23
Status: Approved visual direction; awaiting written-spec review

## 1. Goal

Generate a coherent replacement set for QtMusic's small raster UI icons using
GPT-Image-2. The set must remain sharp at Qt logical sizes from 20 to 32 pixels
and support the application's runtime theme system.

The generated assets must not overwrite the current icons until the user has
reviewed a rendered contact sheet.

## 2. Scope

Generate replacements for these 26 currently referenced UI icons:

### Batch 1: Playback transport

- `play_2.png`: play-all action.
- `play3.png`: play action while stopped or paused.
- `play_on.png`: pause action while playing.
- `up.png`: previous track.
- `down.png`: next track.
- `shuffle_2.png`: shuffle playback.

### Batch 2: Playback modes and audio

- `single_play.png`: repeat current track.
- `list_play.png`: repeat queue.
- `volumn.png`: volume on. The legacy filename is preserved.
- `silent.png`: muted volume.
- `xiala.png`: collapse the lyric view.

### Batch 3: Navigation

- `rec.png`: recommendations.
- `radio.png`: radio.
- `music.png`: general music or music library.
- `like.png`: favorites.
- `local.png`: local library.
- `recent.png`: playback history.

### Batch 4: Commands

- `add.png`: add to playlist.
- `download.png`: download.
- `upload.png`: upload.
- `Email.png`: mailbox.
- `skin.png`: theme appearance.

### Batch 5: State and pagination

- `like_2.png`: favorited state.
- `like_3.png`: not-favorited state.
- `up_page.png`: previous recommendation page.
- `down_page.png`: next recommendation page.

The generation excludes `Logo.png`, `tubiao.png`, covers, recommendation
artwork, and page backgrounds.

## 3. Visual System

The selected direction is adaptive brand duotone.

- Construction grid: 24 by 24 logical units.
- Geometry: simple silhouettes with rounded corners and rounded line endings.
- Visual weight: consistent across the complete set.
- Primary layer: structural outline or main silhouette.
- Accent layer: active center, state marker, or semantic focal detail.
- Background: fully transparent.
- Excluded effects: text, gradients, shadows, bevels, glow, photographic
  texture, and decorative framing.
- Icons must remain recognizable when rendered at 20 pixels.

The generation reference colors are temporary segmentation colors only:

- Primary reference color: near-black.
- Accent reference color: saturated mint green.

Runtime colors come from the selected QtMusic theme rather than being baked
into the final masks.

## 4. Generation Strategy

Use five GPT-Image-2 requests, one per batch. Each request produces a regular
icon atlas with equal-size cells, transparent background, and one isolated
symbol per cell.

The first pass uses medium quality. A batch is regenerated at high quality only
when its geometry, cell isolation, or icon semantics fail review.

Each source atlas is retained under:

`images/generated_duotone/_sources/`

This makes later regeneration and prompt comparison possible.

## 5. Asset Processing

Each accepted atlas cell is cropped and normalized to a square canvas. Color
separation produces two white alpha masks:

- `<stem>_primary.png`
- `<stem>_accent.png`

Both files use a transparent background and a 128 by 128 pixel master canvas.
The drawing is centered with consistent optical padding.

Final generated files are stored under:

`images/generated_duotone/`

No existing file under `images/` is replaced during generation.

## 6. Runtime Integration Contract

Integration is a separate step after visual approval.

The theme-aware icon renderer will:

1. Load the primary and accent masks.
2. Tint the primary mask with the current theme text/icon color.
3. Tint the accent mask with the current theme accent color.
4. Composite both layers into one device-pixel-ratio-aware pixmap.
5. Cache by icon ID, logical size, device pixel ratio, and theme revision.

Navigation and transport controls will consume icon IDs rather than recoloring
a single flattened PNG.

The existing semantic conflict for `down.png` will be removed during
integration: playback keeps the next-track icon, while the song-row download
button moves to `download.png`.

## 7. Review Deliverables

Before integration, provide:

- The five source atlases.
- The 52 separated mask files.
- One light-theme contact sheet.
- One dark-theme contact sheet.
- Previews at 20, 24, and 32 logical pixels.

The user reviews the contact sheets before any QRC or source references change.

## 8. Acceptance Criteria

- All 26 requested icon concepts are present exactly once.
- Every icon has both primary and accent masks.
- All masks are 128 by 128 transparent PNG files.
- No unexpected colors, text, shadows, or opaque backgrounds remain.
- Paired states are visibly related but distinguishable.
- Playback controls are unambiguous.
- The set has consistent stroke weight, corner treatment, padding, and optical
  size.
- Icons remain recognizable at 20 pixels on both Stage Dark and Studio Light.
- Existing project images remain untouched.

## 9. Failure Handling

- Missing, duplicated, or semantically incorrect icon: regenerate only its
  batch.
- Inconsistent style within one batch: regenerate that batch using an accepted
  batch as an image reference.
- Poor color separation: reject the source rather than repairing ambiguous
  pixels manually.
- Unreadable 20-pixel result: simplify the geometry and regenerate.
- GPT-Image-2 or CLI unavailable: stop without modifying current resources and
  report the blocking dependency.
