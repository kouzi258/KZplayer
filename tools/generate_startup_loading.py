"""Generate QtMusic's original, looping startup GIF. Requires Pillow."""

from math import cos, pi, sin
from pathlib import Path

from PIL import Image, ImageDraw


def generate(output: Path) -> None:
    scale = 3
    frames = []
    for index in range(48):
        phase = index / 48 * 2 * pi
        frame = Image.new("RGBA", (240 * scale, 160 * scale))
        draw = ImageDraw.Draw(frame)

        def box(values):
            return tuple(round(value * scale) for value in values)

        draw.ellipse(box((63, 23, 177, 137)), outline="#344c77", width=scale * 2)
        draw.arc(box((63, 23, 177, 137)), index * 7.5 - 100, index * 7.5 - 15,
                 fill="#6f8cff", width=scale * 3)
        x, y = 120 + cos(phase - pi / 2) * 57, 80 + sin(phase - pi / 2) * 57
        draw.ellipse(box((x - 4, y - 4, x + 4, y + 4)), fill="#35cfa2")
        for bar in range(9):
            envelope = 1 - abs(bar - 4) / 7
            height = 12 + (sin(phase * 2 + bar * 0.8) + 1) * 18 * envelope
            x = 78 + bar * 10
            draw.rounded_rectangle(box((x, 80 - height / 2, x + 5, 80 + height / 2)),
                                   radius=round(2.5 * scale),
                                   fill="#35cfa2" if bar in (3, 4, 5) else "#8da6ff")

        frame = frame.resize((240, 160), Image.Resampling.LANCZOS)
        palette_frame = frame.convert("RGB").quantize(colors=255)
        # Reserve index 255 for transparency, keeping one palette per full frame.
        mask = frame.getchannel("A").point(lambda alpha: 255 if alpha < 128 else 0)
        palette_frame.paste(255, mask=mask)
        frames.append(palette_frame)

    output.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(output, save_all=True, append_images=frames[1:], duration=40,
                   loop=0, transparency=255, disposal=2, optimize=False)


if __name__ == "__main__":
    generate(Path(__file__).resolve().parents[1] / "images/loading/qt_music_loading.gif")
