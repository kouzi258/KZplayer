// The camera stays fixed within a shot. Do not recentre on the bounding
// box of each drawing: that cancels the jump, the weight transfer and the
// drift of the long hair. The anchor is the stage origin in the source.
import sharp from 'sharp';
import { cell } from './prepare.mjs';
import { sourceTake, sourceIndex } from './timeline.mjs';
import { articulate } from './idle-rig.mjs';
const cameras = {
  2: [251, 483, 0.711],
  4: [250, 480, 0.697],
  6: [258, 478, 0.729],
  10: [183, 496, 0.597],
  11: [192, 503, 0.599],
  15: [211, 503, 0.621],
  17: [180, 495, 0.596],
  18: [213, 502, 0.597],
  21: [255, 482, 0.695],
  23: [257, 480, 0.717],
  24: [255, 481, 0.714]
};
// A few frames of the alternate jump run just past the top of the source.
// Complete the tiny exposed arc above the headband, using the two points
// where the forelock intersects the top scanline.
function crown(pixels, width, k) {
  const row = [];
  for (let x = 0; x < width; x++) if (pixels[4 * x + 3] > 128) row.push(x);
  if (!row.length) return [];
  const x = row[0],
    right = row.at(-1);
  if (x < 220 || right > 304 || right - x > 45) throw Error('unexpected cropped subject in jump ' + k);
  const depth = k < 44 ? 6 : k < 50 ? 10 : k < 54 ? 5 : k < 70 ? 3 : 5;
  const svg = Buffer.from(`<svg width="${width}" height="18" xmlns="http://www.w3.org/2000/svg">
  <path d="M${x + 1} 18 C${x + 4} ${18 - depth * 1.45} ${right - 6} ${18 - depth * 1.45} ${right - 1} 18" fill="#384d7a" stroke="#192036" stroke-width="1.8"/></svg>`);
  return [{ input: svg, left: 0, top: 0 }];
}
import { ramp, expression } from './expressions.mjs';

export async function filmFrame(key, closed = 0, restTime = 0) {
  const take = sourceTake(key),
    k = sourceIndex(key);
  let [center, floor, base] = cameras[take];
  // The seated shot travels right, then back. Keep the first planted foot
  // at the resting position, and the seated hand on the ground through
  // the rise. These anchors also let the stumble use the same way up.
  if (take === 10) {
    center += 21 * ramp(32, 45, k) + 36 * ramp(46, 59, k) - 30 * ramp(62, 78, k);
    floor += 34 * ramp(62, 68, k) - 26 * ramp(32, 46, k);
  }
  const join = take === 4 ? 1 - ramp(6, 15, k) : 0;
  const scale = base + 0.024 * join;
  const footwork = (1 - ramp(20, 25, k)) * (take === 2 ? -8 : take === 24 ? 4 : 0);
  let plate = await expression(sharp(cell(take, k)), take, k, closed);
  if (restTime) plate = await articulate(plate, restTime);
  const { width, height } = await plate.metadata();
  const extra = take === 21 ? 18 : 0;
  const lift =
    take === 21
      ? k <= 37
        ? 0
        : k < 40
          ? 14
          : k < 42
            ? 33
            : k < 44
              ? 59
              : k < 74
                ? 65
                : k < 76
                  ? 47
                  : k < 78
                    ? 21
                    : 0
      : 0;
  if (extra) {
    const raw = await plate.clone().ensureAlpha().raw().toBuffer();
    const cap = crown(raw, width, k);
    plate = sharp(
      await plate
        .extend({ top: extra, bottom: 0, left: 0, right: 0, background: '#0000' })
        .composite(cap)
        .png()
        .toBuffer()
    );
  }
  const w = Math.round(scale * width),
    h = Math.round(scale * (height + extra));
  const left = Math.round(160 - center * scale - 18 * join);
  const top = Math.round(308 + footwork - (floor + extra - lift) * scale);
  const x = Math.max(0, -left),
    y = Math.max(0, -top);
  const cw = Math.min(w - x, 320 - Math.max(0, left)),
    ch = Math.min(h - y, 320 - Math.max(0, top));
  // The fast two-step and the distant gestures need a little more ink
  // contrast. Limit both light and dark overshoots at the lace edges.
  const soft = (take === 4 && k > 51) || take === 17 || take === 11;
  const result = await plate
    .resize(w, h, { fit: 'fill', kernel: 'lanczos3' })
    .sharpen(
      soft
        ? { sigma: 0.83, m1: 0.33, m2: 1.39, x1: 3, y2: 23, y3: 26 }
        : { sigma: 0.64, m1: 0.15, m2: 0.62, x1: 3, y2: 10, y3: 8 }
    )
    .extract({ left: x, top: y, width: cw, height: ch })
    .extend({
      left: Math.max(0, left),
      top: Math.max(0, top),
      right: 320 - cw - Math.max(0, left),
      bottom: 320 - ch - Math.max(0, top),
      background: '#0000'
    })
    .ensureAlpha()
    .raw()
    .toBuffer();
  if (result.length !== 409600) throw Error('Unexpected frame size ' + key);
  for (let p = 3; p < result.length; p += 4) if (result[p] < 10) result.fill(0, p - 3, p + 1);
  if (key === 6032) {
    // A few pixels inside the original iris have alpha 251-254. Fill only
    // this fully interior patch before comparing open and closed frames.
    for (let y = 94; y < 125; y++) for (let x = 110; x < 187; x++) result[(y * 320 + x) * 4 + 3] = 255;
  }
  return { pixels: result, width: 320, height: 320 };
}
