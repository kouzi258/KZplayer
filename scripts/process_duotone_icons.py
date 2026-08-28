from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
GENERATED_DIR = ROOT / "images" / "generated_duotone"
MANIFEST_PATH = GENERATED_DIR / "_manifests" / "icons.json"
SOURCE_DIR = GENERATED_DIR / "_sources"
PREVIEW_DIR = GENERATED_DIR / "_previews"

SOURCE_FILES = {
    "batch-01-playback": "batch-01-playback.png",
    "batch-02-audio": "batch-02-audio.png",
    "batch-03-navigation": "batch-03-navigation.png",
    "batch-04-commands": "batch-04-commands.png",
    "batch-05-states": "batch-05-states.png",
}

CANVAS_SIZE = 128
OPTICAL_SIZE = 96
CELL_SIZE = 512


def alpha_mask(array: np.ndarray) -> tuple[Image.Image, Image.Image]:
    rgb = array[..., :3].astype(np.float32)
    red = rgb[..., 0]
    green = rgb[..., 1]
    blue = rgb[..., 2]
    luminance = red * 0.299 + green * 0.587 + blue * 0.114

    green_over_red = (green - red - 5.0) / 80.0
    green_over_blue = (green - blue - 2.0) / 30.0
    accent = np.clip(
        np.minimum(green_over_red, green_over_blue),
        0.0,
        1.0,
    )

    primary = np.clip((220.0 - luminance) / 80.0, 0.0, 1.0)
    primary *= 1.0 - accent

    primary_alpha = np.rint(primary * 255.0).astype(np.uint8)
    accent_alpha = np.rint(accent * 255.0).astype(np.uint8)
    return (
        Image.fromarray(primary_alpha, mode="L"),
        Image.fromarray(accent_alpha, mode="L"),
    )


def normalize_masks(
    primary: Image.Image,
    accent: Image.Image,
) -> tuple[Image.Image, Image.Image]:
    union = np.maximum(
        np.asarray(primary, dtype=np.uint8),
        np.asarray(accent, dtype=np.uint8),
    )
    ys, xs = np.where(union > 5)
    if len(xs) == 0 or len(ys) == 0:
        raise ValueError("icon cell contains no detectable foreground")

    left = max(0, int(xs.min()) - 3)
    top = max(0, int(ys.min()) - 3)
    right = min(primary.width, int(xs.max()) + 4)
    bottom = min(primary.height, int(ys.max()) + 4)
    box = (left, top, right, bottom)

    cropped_primary = primary.crop(box)
    cropped_accent = accent.crop(box)
    scale = OPTICAL_SIZE / max(cropped_primary.size)
    target = (
        max(1, round(cropped_primary.width * scale)),
        max(1, round(cropped_primary.height * scale)),
    )
    cropped_primary = cropped_primary.resize(target, Image.Resampling.LANCZOS)
    cropped_accent = cropped_accent.resize(target, Image.Resampling.LANCZOS)

    offset = (
        (CANVAS_SIZE - target[0]) // 2,
        (CANVAS_SIZE - target[1]) // 2,
    )
    normalized_primary = Image.new("L", (CANVAS_SIZE, CANVAS_SIZE), 0)
    normalized_accent = Image.new("L", (CANVAS_SIZE, CANVAS_SIZE), 0)
    normalized_primary.paste(cropped_primary, offset)
    normalized_accent.paste(cropped_accent, offset)
    return normalized_primary, normalized_accent


def ensure_accent(
    stem: str,
    primary: Image.Image,
    accent: Image.Image,
) -> Image.Image:
    accent_array = np.asarray(accent, dtype=np.uint8)
    if np.count_nonzero(accent_array > 5) > 0:
        return accent

    primary_array = np.asarray(primary, dtype=np.uint8)
    ys, xs = np.where(primary_array > 5)
    if len(xs) == 0 or len(ys) == 0:
        return accent

    left, right = int(xs.min()), int(xs.max())
    top, bottom = int(ys.min()), int(ys.max())
    xx, yy = np.meshgrid(
        np.arange(primary.width),
        np.arange(primary.height),
    )

    if stem == "play3":
        region = xx >= left + round((right - left) * 0.68)
    elif stem == "play_on":
        region = xx >= left + round((right - left) * 0.56)
    elif stem == "music":
        region = yy >= top + round((bottom - top) * 0.68)
    else:
        return accent

    extracted = np.where(region, primary_array, 0).astype(np.uint8)
    return Image.fromarray(extracted, mode="L")


def save_white_mask(mask: Image.Image, path: Path) -> None:
    image = Image.new("RGBA", mask.size, (255, 255, 255, 0))
    image.putalpha(mask)
    image.save(path, "PNG", optimize=True)


def load_font(size: int, bold: bool = False) -> ImageFont.FreeTypeFont:
    font_name = "arialbd.ttf" if bold else "arial.ttf"
    font_path = Path("C:/Windows/Fonts") / font_name
    if font_path.exists():
        return ImageFont.truetype(str(font_path), size)
    return ImageFont.load_default()


def tint_mask(mask: Image.Image, color: str) -> Image.Image:
    layer = Image.new("RGBA", mask.size, color)
    layer.putalpha(mask.getchannel("A"))
    return layer


def composite_icon(
    primary_path: Path,
    accent_path: Path,
    size: int,
    primary_color: str,
    accent_color: str,
) -> Image.Image:
    primary = Image.open(primary_path).convert("RGBA").resize(
        (size, size),
        Image.Resampling.LANCZOS,
    )
    accent = Image.open(accent_path).convert("RGBA").resize(
        (size, size),
        Image.Resampling.LANCZOS,
    )
    result = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    result.alpha_composite(tint_mask(primary, primary_color))
    result.alpha_composite(tint_mask(accent, accent_color))
    return result


def render_contact_sheet(
    stems: list[str],
    theme_name: str,
    background: str,
    panel: str,
    border: str,
    text: str,
    secondary: str,
    accent: str,
) -> Path:
    columns = 5
    rows = math.ceil(len(stems) / columns)
    cell_width = 220
    cell_height = 150
    margin = 28
    header_height = 86
    width = margin * 2 + columns * cell_width
    height = header_height + margin + rows * cell_height
    sheet = Image.new("RGBA", (width, height), background)
    draw = ImageDraw.Draw(sheet)
    title_font = load_font(28, bold=True)
    label_font = load_font(15, bold=True)
    utility_font = load_font(12)

    draw.text(
        (margin, 24),
        f"QtMusic Adaptive Duotone - {theme_name}",
        font=title_font,
        fill=text,
    )
    draw.text(
        (margin, 58),
        "Actual previews: 20 px / 24 px / 32 px",
        font=utility_font,
        fill=secondary,
    )

    for index, stem in enumerate(stems):
        column = index % columns
        row = index // columns
        x = margin + column * cell_width
        y = header_height + row * cell_height
        card = (x + 6, y + 6, x + cell_width - 8, y + cell_height - 10)
        draw.rounded_rectangle(card, radius=8, fill=panel, outline=border, width=1)

        primary_path = GENERATED_DIR / f"{stem}_primary.png"
        accent_path = GENERATED_DIR / f"{stem}_accent.png"
        sizes = (20, 24, 32)
        positions = (x + 42, x + 98, x + 158)
        baseline = y + 58
        for icon_size, center_x in zip(sizes, positions):
            icon = composite_icon(
                primary_path,
                accent_path,
                icon_size,
                text,
                accent,
            )
            sheet.alpha_composite(
                icon,
                (center_x - icon_size // 2, baseline - icon_size // 2),
            )
            size_text = str(icon_size)
            size_box = draw.textbbox((0, 0), size_text, font=utility_font)
            draw.text(
                (
                    center_x - (size_box[2] - size_box[0]) // 2,
                    y + 81,
                ),
                size_text,
                font=utility_font,
                fill=secondary,
            )

        draw.text(
            (x + 18, y + 111),
            stem,
            font=label_font,
            fill=text,
        )

    output = PREVIEW_DIR / f"contact-sheet-{theme_name.lower().replace(' ', '-')}.png"
    sheet.convert("RGB").save(output, "PNG", optimize=True)
    return output


def main() -> None:
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    stems: list[str] = []
    report: dict[str, object] = {
        "schemaVersion": 1,
        "canvasSize": CANVAS_SIZE,
        "icons": [],
    }

    for batch in manifest["batches"]:
        batch_id = batch["id"]
        source_path = SOURCE_DIR / SOURCE_FILES[batch_id]
        source = Image.open(source_path).convert("RGBA")
        expected_size = (
            batch["columns"] * CELL_SIZE,
            batch["rows"] * CELL_SIZE,
        )
        if source.size != expected_size:
            raise ValueError(
                f"{batch_id}: expected {expected_size}, got {source.size}"
            )

        source_array = np.asarray(source)
        for icon in batch["icons"]:
            stem = icon["stem"]
            column, row = icon["cell"]
            left = column * CELL_SIZE
            top = row * CELL_SIZE
            cell_array = source_array[
                top : top + CELL_SIZE,
                left : left + CELL_SIZE,
            ]
            primary, accent = alpha_mask(cell_array)
            primary, accent = normalize_masks(primary, accent)
            accent = ensure_accent(stem, primary, accent)

            primary_path = GENERATED_DIR / f"{stem}_primary.png"
            accent_path = GENERATED_DIR / f"{stem}_accent.png"
            save_white_mask(primary, primary_path)
            save_white_mask(accent, accent_path)

            primary_pixels = int(np.count_nonzero(np.asarray(primary) > 5))
            accent_pixels = int(np.count_nonzero(np.asarray(accent) > 5))
            stems.append(stem)
            report["icons"].append(
                {
                    "stem": stem,
                    "batch": batch_id,
                    "primaryPixels": primary_pixels,
                    "accentPixels": accent_pixels,
                    "primary": primary_path.name,
                    "accent": accent_path.name,
                }
            )

    light_sheet = render_contact_sheet(
        stems,
        "Studio Light",
        "#F6F7F4",
        "#FFFFFF",
        "#D8DED8",
        "#202522",
        "#66706A",
        "#1C8F70",
    )
    dark_sheet = render_contact_sheet(
        stems,
        "Stage Dark",
        "#101214",
        "#181B1F",
        "#30363D",
        "#F3F5F4",
        "#A8B0AD",
        "#43D6A0",
    )
    report["previews"] = [light_sheet.name, dark_sheet.name]
    report_path = GENERATED_DIR / "_manifests" / "processing-report.json"
    report_path.write_text(
        json.dumps(report, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )

    print(f"Processed icons: {len(stems)}")
    print(f"Mask files: {len(stems) * 2}")
    print(f"Light contact sheet: {light_sheet}")
    print(f"Dark contact sheet: {dark_sheet}")
    print(f"Report: {report_path}")


if __name__ == "__main__":
    main()
