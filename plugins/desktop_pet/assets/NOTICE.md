# Whale Girl animation artwork

## Grounded idle · active animation set

The source character artwork is credited to **ZipZipPipe** below. The
corresponding MIT license is included with this plugin. This cut uses the
project's existing full-body animation footage from batches 2, 3 and 6,
including the alternate jump and the early, full-body part of a peek.
The idle drawing also supplies the two side peeks. The walking motion
comes from the original walk with a new mouth cycle and ground alignment.
The hands-on-hips reaction after a drop is a separate cut of take 17.
The six portrait stickers are slices of a transparent expression sheet
generated with OpenAI image generation using the project's character
as reference. The sheet and its prompt are in `tools/pet_motion/art/`.

The action cuts and their timing are recorded in `tools/pet_motion/timeline.mjs`.
The source-frame key for a film cut is 1000 times the take number plus
the zero-based frame index. The framing and restored forelock on the jump
are authored in `film.mjs`. The face corrections and resting eyelids are
in `expressions.mjs`. These combine hand-drawn curves with clean details
from neighbouring drawings of the same take. Each frame is exported with
transparency. The idle blink and its matching transition frames use lossless
WebP. The offline joint animation in `idle-rig.mjs` moves the head, ear
fins, sleeves, wrists and tail. The widget adds breathing and places the
contact shadow at the painted soles rather than the transparent frame edge.

## Original set with one touch override (2026-10-28)

The user chose to retain the complete original set and use their 2026-10-27
Jimeng nod video for the touch reaction. Only `anim/pet.webp` is overridden by
`generated/jimeng-pet-20261027/pet.webp`: 97 continuous frames, 4017 ms, real
alpha, played once by the Qt host. The other 44 visual resources are unchanged.
The original touch clip remains in `generated/ai-video/pet.webp` for rollback.
The user-supplied source video remains unchanged; its SHA-256, crop and timing
are recorded in `generated/jimeng-pet-20261027/import.json`. This is AI-generated
derivative artwork; original character credit **ZipZipPipe** still applies.
The candidate redraw sets below remain archives and are not bundled.

## Shared cute character redesign (2026-10-27, candidates)

`generated/cute-v2/` contains a native-imagegen character master and action
key-pose sheets that deliberately correct the original face proportions and
eye spacing. Prompts, resource coverage and design review outputs accompany
the images. Animation storyboards are not released motion replacements.
These derivatives retain the original character credit **ZipZipPipe** and
the attribution below. The active resource bundle is unchanged.

## Keyframe repair pilot (2026-10-27, preview only)

`generated/repair-v1/` contains three native-imagegen keyframe refinements,
their prompts and provenance, and offline EbSynth propagation previews.
These derivatives retain the original character credit **ZipZipPipe** and
the attribution below. They are not included in the active resource bundle.
See `tools/pet_asset_workflow/README.md` for reproduction and review limits.

## Active restored artwork (2026-09-29)

The user requested the original video-derived motion again. `desktoppet.qrc`
now bundles the 9 original sprite strips, 28 `generated/ai-video` WebPs,
2 original optional dance GIFs (`side-step-final` and `hand-wave-final`) and
6 original expression portraits in `stickers/`. The earlier eye-spacing fixes
and recovery clips remain included. `generated/video-active-manifest.json`
records the active source paths and hashes.

The `unified-style` and `lively-style` redraw experiments are retained as
archives but are no longer bundled. See `docs/desktop-pet-video-restored.md`.
All original attribution and provenance below still apply.

## Original artwork and previous generations (archive)

Source: https://github.com/vlln/whale-girl
Pinned commit: `4fe5792c6f873c6b3a29dd12198ba47a397e17f3`
Files: `lib/assets/characters/whale-girl/{idle,celebrate,joy,eat,play,drag,sleep,wake,welcome}.png`
Retrieved: 2026-09-11. PNG files are unmodified, horizontally arranged animation frames.

Upstream distributes these files under MIT; see the adjacent `LICENSE-WHALE-GIRL`.
Upstream character credit: **ZipZipPipe**, https://space.bilibili.com/4168597 .
These are fan-created whale-girl animations; no official DeepSeek endorsement is implied.

QtMusic uses the original images with its own Qt animation timing, audio-reactive
transforms and interaction state machine. Music uses `idle` with gentle swaying
and natural blinks; `joy` is the petting reaction. `celebrate` is retained as an
unused bundled sheet. `upstream-manifest.json` preserves upstream frame counts.
No upstream JavaScript, server or agent integration code is included.

## Generated animation clips

Files: `generated/ai-video/*.webp`

Generated 2026-09-16 with a video model, seeded from a green-screen plate built out
of the upstream character art (see `build/pet-video/batch2/`). Each take was
composited on chroma green, keyed to 8-bit alpha with `key_alpha.py`, and encoded
as an animated WebP. `generated/ai-video/manifest.json` is the record: source take,
frame range, trim, loop behaviour, and the measured reason for each cut.

Some actions are shipped as more than one file. Sleep and Dance are split into an
entrance (`-in`, played once) plus a repeated tail (`-loop`); `build/pet-video/
batch5/build_dance.py` performs that split. Dance has a third clip, the wind-down
(`dance-end`), which plays once when playback stops and lands on a standing pose.

The wind-down is a take of its own, generated 2026-09-17 (`build/pet-video/
batch5/`). It is *not* the entrance reversed: reversing the entrance makes its
last drawing the entrance's first, which parks her on the generation seed -- a
waving pose with her eyes shut -- so she never puts her arms down. Since it has to
cut in from whichever loop frame she was interrupted on, it is seeded from the
loop's medoid (`pick_seed_pose.py`) and asked to land on a newly generated
standing pose (`fit_standing_plate.py`), two-frame image-to-video.

These are derivative works of the same fan-made character art above and carry the
same attribution: upstream character credit **ZipZipPipe**,
https://space.bilibili.com/4168597 . No official DeepSeek endorsement is implied.

## Expression stickers

Files: `stickers/{happy,angry,sad,joy,surprised,cry}.png`

Generated 2026-09-16 with an image model, image-to-image from a green-screen
head-and-shoulders plate built out of the upstream `idle` sheet (see
`build/pet-video/batch4/make_plate.py` and `make_bust_ref.py`). The takes were
composited on chroma green, keyed to alpha with the same keyer the animation
clips use (`key_alpha.py`), and normalised to a uniform 512 x 512 square. The
generation prompts, the set-consistency check and the keying step are recorded in
`build/pet-video/batch4/expressions.md`.

These are derivative works of the same fan-made character art above and carry the
same attribution: upstream character credit **ZipZipPipe**,
https://space.bilibili.com/4168597 . No official DeepSeek endorsement is implied.

## Recovery keyframes (2026-09-28)

`generated/ai-video/recovery/*-return-sheet.png` were generated with the native
imagegen tool using the current meal/seated/tumble ending and idle artwork as
references. FFmpeg packages these into `eat-entry`, `eat-return`, `sit-return`
and `tumble-return` animated WebPs. These derivatives carry the same character
credit above. Prompts, quality decisions and reproducible packing scripts are
documented in `docs/desktop-pet-asset-quality.md` at the repository root.
