"""Import an existing green-screen video as a timed transparent desktop-pet clip.

No generation or interpolation. Adapted from the project's batch2/key_alpha.py:
remove green spill and broad green shadows, keep one fixed crop/scale for all
frames, and preserve the source presentation timestamps at millisecond precision.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import cv2
import numpy as np
from PIL import Image, ImageDraw


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def probe(source):
    result = subprocess.run([
        'ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_frames',
        '-show_streams', '-show_entries',
        'stream=width,height,duration:frame=best_effort_timestamp_time,duration_time',
        '-of', 'json', str(source)], capture_output=True, check=True)
    data = json.loads(result.stdout)
    stream = data['streams'][0]
    pts = [float(frame['best_effort_timestamp_time']) for frame in data['frames']]
    end = float(stream['duration'])
    times = [round((value - pts[0]) * 1000) for value in pts] + [round((end - pts[0]) * 1000)]
    durations = [b - a for a, b in zip(times, times[1:])]
    if not durations or any(value <= 0 for value in durations):
        raise ValueError('Source must have strictly increasing timestamps and a valid final duration')
    return int(stream['width']), int(stream['height']), durations


def decode(source, width, height):
    process = subprocess.Popen([
        'ffmpeg', '-v', 'error', '-i', str(source), '-an', '-fps_mode', 'passthrough',
        '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'], stdout=subprocess.PIPE)
    frame_bytes = width * height * 3
    try:
        while True:
            raw = process.stdout.read(frame_bytes)
            if not raw:
                break
            if len(raw) != frame_bytes:
                raise ValueError('Incomplete decoded frame')
            yield np.frombuffer(raw, np.uint8).reshape(height, width, 3)
    finally:
        process.stdout.close()
        code = process.wait()
    if code:
        raise RuntimeError(f'FFmpeg failed: {code}')


def key_frame(rgb):
    rgb = rgb.astype(np.float32)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    maxrb = np.maximum(r, b)
    green = np.maximum(0, g - maxrb)
    border = np.concatenate([green[:10].ravel(), green[-10:].ravel(),
                             green[:, :10].ravel(), green[:, -10:].ravel()])
    backdrop = float(np.median(border))
    if backdrop < 80:
        raise ValueError('Crop border is not a usable green screen')
    alpha = np.clip((1 - green / backdrop - 0.06) / 0.94, 0, 1)
    suspect = ((green > 0.5) & (alpha < 0.9)).astype(np.uint8)
    shadow = cv2.morphologyEx(suspect, cv2.MORPH_OPEN, np.ones((29, 29), np.uint8)) > 0
    residue = (green > 0.35 * backdrop) & (maxrb < 0.12 * backdrop)
    strong = (green > 0.6 * backdrop) & (green > 2.2 * maxrb)
    alpha[shadow | residue | strong] = 0
    corrected_g = (g - (1 - alpha) * backdrop) / np.maximum(alpha, 0.001)
    corrected_g = np.minimum(corrected_g, maxrb + 6)
    color = np.clip(np.stack([r, corrected_g, b], axis=-1), 0, 255)
    result = np.dstack([color, alpha * 255]).astype(np.uint8)
    result[alpha == 0] = 0
    return Image.fromarray(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--crop', type=int, nargs=4, required=True, metavar=('LEFT', 'TOP', 'RIGHT', 'BOTTOM'))
    args = parser.parse_args()
    if args.output.exists():
        raise FileExistsError('Use a fresh output directory to preserve previous imports')
    width, height, durations = probe(args.source)
    left, top, right, bottom = args.crop
    if not (0 <= left < right <= width and 0 <= top < bottom <= height):
        raise ValueError('Crop is outside the source')
    frames = [key_frame(rgb[top:bottom, left:right]) for rgb in decode(args.source, width, height)]
    if len(frames) != len(durations):
        raise ValueError('Decoded frame count differs from source timeline')
    bounds = []
    for frame in frames:
        bounds.append(frame.getchannel('A').point(lambda value: 255 if value > 16 else 0).getbbox())
    if any(box is None for box in bounds):
        raise ValueError('Empty subject frame')
    x0, y0 = min(box[0] for box in bounds), min(box[1] for box in bounds)
    x1, y1 = max(box[2] for box in bounds), max(box[3] for box in bounds)
    if x0 < 4 or y0 < 4 or x1 >= right-left-4 or y1 >= bottom-top-4:
        raise ValueError('Subject touches crop edge; choose a wider crop')
    # Transparent 9px margins at the top/bottom, same scale and origin throughout.
    scale = 302 / (y1 - y0)
    output_width = int(np.ceil((x1 - x0) * scale)) + 18
    if output_width > 320:
        raise ValueError('Subject is too wide for the pet canvas')
    crop = (x0, y0, x1, y1)
    resized = []
    for frame in frames:
        subject = frame.crop(crop).resize((output_width - 18, 302), Image.Resampling.LANCZOS)
        canvas = Image.new('RGBA', (output_width, 320))
        canvas.alpha_composite(subject, (9, 9))
        resized.append(canvas)
    args.output.mkdir(parents=True)
    output = args.output / 'pet.webp'
    resized[0].save(output, save_all=True, append_images=resized[1:], duration=durations,
                    loop=0, lossless=True, method=4, kmin=1, kmax=1, allow_mixed=False)
    decoded = Image.open(output)
    if decoded.n_frames != len(resized):
        raise ValueError('Encoder changed the frame count')
    decoded_durations = []
    for index, expected in enumerate(resized):
        decoded.seek(index)
        actual = decoded.convert('RGBA')
        decoded_durations.append(decoded.info['duration'])
        if not np.array_equal(np.asarray(actual.getchannel('A')), np.asarray(expected.getchannel('A'))):
            raise ValueError(f'Alpha changed at frame {index}')
        if index == 0 or index == len(resized)-1 or index == len(resized)//2:
            actual.save(args.output / f'frame-{index:03}.png')
    if decoded_durations != durations:
        raise ValueError('Encoder changed timing')
    sheet = Image.new('RGB', (output_width * 5, 340 * 2), '#e9e7e4')
    draw = ImageDraw.Draw(sheet)
    for position, index in enumerate(np.linspace(0, len(resized)-1, 10).astype(int)):
        x, y = (position % 5) * output_width, (position // 5) * 340
        if position >= 5:
            draw.rectangle((x, y, x + output_width, y + 340), fill='#262626')
        sheet.paste(resized[index], (x, y), resized[index])
        draw.text((x + 5, y + 322), f'#{index}  {sum(durations[:index])} ms', fill='gray')
    sheet.save(args.output / 'contact-sheet.jpg', quality=94)
    report = {
        'sourceName': args.source.name, 'sourceSha256': sha256(args.source),
        'sourceSize': [width, height], 'sourceCrop': args.crop,
        'subjectCropWithinSourceCrop': list(crop), 'output': 'pet.webp',
        'frames': len(resized), 'durationMs': sum(durations), 'frameDurationsMs': durations,
        'size': [output_width, 320], 'sha256': sha256(output),
        'alphaVerifiedEveryFrame': True, 'timelinePreserved': True,
        'runtimePlayback': 'one-shot; return to the original idle',
        'originalVideoModified': False,
    }
    (args.output / 'import.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({key: report[key] for key in ('frames', 'durationMs', 'size', 'sha256')}, indent=2))


if __name__ == '__main__':
    main()
