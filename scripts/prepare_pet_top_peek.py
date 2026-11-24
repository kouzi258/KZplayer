"""Derive the compact top-edge clip from the supplied batch6 animated WebP.

Only trim the standing entrance and empty canvas. Keep every decoded character pixel;
no generation, repainting, mirroring or changes to the original resources.
Run from the repository root with Python + Pillow.
"""
from pathlib import Path
import hashlib
import json
from PIL import Image

root = Path(__file__).resolve().parents[1]
source = root / "build/pet-video/batch6/webp/act-09-peek.webp"
output = root / "plugins/desktop_pet/assets/generated/ai-video/peek-top.webp"
crop = (24, 156, 222, 301)
frames = []
with Image.open(source) as clip:
    for index in range(80, 121):
        clip.seek(index)
        frame = clip.convert("RGBA")
        bounds = frame.getchannel("A").getbbox()
        assert bounds and all((bounds[0] >= crop[0], bounds[1] >= crop[1],
                               bounds[2] <= crop[2], bounds[3] <= crop[3]))
        frames.append(frame.crop(crop))
frames[0].save(output, save_all=True, append_images=frames[1:], duration=42,
               loop=0, lossless=True)
output.with_suffix(".source.json").write_text(json.dumps({
    "source": str(source.relative_to(root)).replace("\\", "/"),
    "sourceSha256": hashlib.sha256(source.read_bytes()).hexdigest(),
    "framesInclusive": [80, 120], "crop": crop, "durationMsPerFrame": 42,
    "canvas": [198, 145], "playback": "play once, hold final frame while docked",
}, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
print(output)
