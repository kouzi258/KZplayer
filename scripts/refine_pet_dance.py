"""Remove reviewed blurry video frames without changing rhythm or repainting art.

Pillow only decodes source frames; ffmpeg losslessly packages the reviewed sequence.
The source copies are kept outside qrc so this operation is repeatable, not cumulative.
"""
from pathlib import Path
import json
import shutil
import subprocess
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "plugins/desktop_pet/assets/generated/ai-video"
WORK = ROOT / "build/pet-quality-20260928/dance"
# Zero-based indices into the original deployed clips, selected from full contact sheets.
# At most 84 ms is held; entry/loop boundary frames are deliberately preserved.
REPLACEMENTS = {
    "dance-in": {14: 13, 17: 16},
    "dance-loop": {17: 16, 37: 36, 39: 38, 40: 41},
}


def main():
    report = {}
    for stem, replacements in REPLACEMENTS.items():
        source = ASSETS / "recovery" / f"{stem}-source.webp"
        if not source.exists():
            shutil.copy2(ASSETS / f"{stem}.webp", source)
        folder = WORK / stem
        folder.mkdir(parents=True, exist_ok=True)
        durations = []
        with Image.open(source) as movie:
            for index in range(movie.n_frames):
                movie.seek(index)
                movie.load()
                durations.append(movie.info["duration"])
                movie.save(folder / f"{index}.png")
        lines = []
        for index, ms in enumerate(durations):
            selected = replacements.get(index, index)
            lines += [f"file '{selected}.png'", "option framerate 1000", f"duration {ms / 1000:.3f}"]
        lines += [f"file '{len(durations)-1}.png'", "option framerate 1000"]
        playlist = folder / "frames.txt"
        playlist.write_text("\n".join(lines) + "\n", encoding="ascii")
        subprocess.run([
            "ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "concat",
            "-safe", "0", "-i", str(playlist), "-vf", "format=bgra", "-fps_mode", "vfr",
            "-c:v", "libwebp_anim", "-lossless", "1", "-loop", "1" if stem == "dance-in" else "0",
            str(ASSETS / f"{stem}.webp"),
        ], check=True)
        # ffmpeg gives the final sentinel one extra frame interval. Keep the
        # original cycle length by correcting only the container's last delay.
        target = ASSETS / f"{stem}.webp"
        data = bytearray(target.read_bytes())
        offset, actual, last_delay = 12, 0, None
        while offset + 8 <= len(data):
            length = int.from_bytes(data[offset + 4:offset + 8], "little")
            if data[offset:offset + 4] == b"ANMF":
                last_delay = offset + 20
                actual += int.from_bytes(data[last_delay:last_delay + 3], "little")
            offset += 8 + length + (length % 2)
        assert last_delay is not None
        corrected = int.from_bytes(data[last_delay:last_delay + 3], "little") + sum(durations) - actual
        assert 0 < corrected < 0x1000000
        data[last_delay:last_delay + 3] = corrected.to_bytes(3, "little")
        target.write_bytes(data)
        report[stem] = {"replacements": replacements, "originalDurationMs": sum(durations)}
    (WORK / "selection.json").write_text(json.dumps(report, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
