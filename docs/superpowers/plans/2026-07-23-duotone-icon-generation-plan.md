# QtMusic Adaptive Duotone Icon Generation Plan

Date: 2026-07-23
Specification:
`docs/superpowers/specs/2026-07-23-duotone-icon-generation-design.md`

## 1. Prepare the generation workspace

- Create `images/generated_duotone/`.
- Create `_sources`, `_previews`, and `_manifests` subdirectories.
- Record all 26 icon IDs, semantics, batches, and cell positions in JSON.
- Leave every existing file under `images/` unchanged.

## 2. Verify GPT-Image-2 access

- Confirm the `belt` CLI is available.
- Confirm the GPT-Image-2 application schema.
- Stop cleanly if authentication or the requested model is unavailable.

## 3. Generate five source atlases

- Submit one medium-quality GPT-Image-2 request per approved batch.
- Use the same visual-system prompt for all requests.
- Require transparent background, equal grid cells, two segmentation colors,
  no text, and no effects.
- Save raw model outputs under `_sources`.

## 4. Review and normalize atlas cells

- Verify cell count and semantic order.
- Reject missing, duplicated, merged, or ambiguous symbols.
- Crop each accepted cell onto a square working canvas.
- Normalize optical size and padding without modifying icon geometry.

## 5. Produce adaptive masks

- Separate the primary and accent reference colors.
- Export `<stem>_primary.png` and `<stem>_accent.png`.
- Normalize every output to 128 by 128 pixels with transparent background.
- Preserve anti-aliased alpha edges.

## 6. Produce review sheets

- Render the full set with Stage Dark theme colors.
- Render the full set with Studio Light theme colors.
- Include 20, 24, and 32 logical-pixel previews.
- Save contact sheets under `_previews`.

## 7. Validate deliverables

- Confirm 5 source atlases.
- Confirm 52 mask files.
- Confirm dimensions, transparency, naming, and non-empty alpha.
- Confirm no current image resource was overwritten.
- Report failed batches separately instead of integrating partial results.

## 8. Stop before integration

- Do not edit `images.qrc`.
- Do not change icon references in C++ or `.ui`.
- Present contact sheets for user approval before runtime integration.
