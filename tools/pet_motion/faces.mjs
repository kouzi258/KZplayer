// Work on the frames decoded by review.mjs; include reverse passes and mirrored
// shots as well as each distinct drawing. The estimates only locate a crop.
import sharp from 'sharp';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';
import { blinkStart } from './timeline.mjs';
const base = fileURLToPath(new URL('../../build/', import.meta.url));
const from = join(base, process.argv[2] || 'whale-motion/review');
const out = process.argv[3] ? join(base, process.argv[3]) : join(from, 'faces');
fs.mkdirSync(out, { recursive: true });
const clips = JSON.parse(fs.readFileSync(join(from, 'scores.json')));
const cols = 10,
  cw = 100,
  ch = 74;
function center(data, w, h, frame) {
  const mask = new Uint8Array(w * h);
  const midX = frame.left + frame.box * 0.5,
    midY = frame.top + frame.box * 0.54;
  for (let y = Math.max(0, Math.round(midY - 56)); y < Math.min(midY + 56, h); y++)
    for (let x = Math.max(0, Math.round(midX - 66)); x < Math.min(w, midX + 66); x++) {
      const i = (y * w + x) * 4;
      const r = data[i],
        g = data[i + 1],
        b = data[i + 2];
      if (r > 158 && r - g >= 11 && r - b > 18 && g > b - 16 && g > 85 && data[i + 3] > 175) mask[i >> 2] = 1;
    }
  let best = 0,
    fx = midX,
    fy = midY;
  for (let i = 0; i < mask.length; i++)
    if (mask[i]) {
      let q = [i],
        count = 0,
        sx = 0,
        sy = 0;
      while (q.length) {
        const p = q.pop();
        if (!mask[p]) continue;
        mask[p] = 0;
        count++;
        sx += p % w;
        sy += Math.floor(p / w);
        q.push(p - 1, p + 1, p - w, p + w);
      }
      let x = sx / count,
        y = sy / count;
      let value = count / (1 + Math.hypot(x - midX, y - midY) / 48);
      if (value > best) {
        fx = x;
        fy = y;
        best = value;
      }
    }
  const x = Math.min(w - cw, Math.max(0, Math.round(fx - cw * 0.5)));
  const y = Math.min(h - ch, Math.max(0, Math.round(fy - ch * 0.54)));
  return { x, y, confidence: Math.round(best) };
}
const items = [];
for (const { name, n, w, h, frames, title } of clips) {
  const atlas = await sharp(join(from, name + '.png'))
    .ensureAlpha()
    .raw()
    .toBuffer();
  const width = cols * cw,
    height = Math.ceil(n / cols) * ch;
  const panel = Buffer.alloc(width * height * 4),
    frame = Buffer.alloc(w * h * 4);
  const positions = [];
  for (let k = 0; k < n; k++) {
    const col = k % cols,
      row = Math.floor(k / cols);
    for (let y = 0; y < h; y++) {
      const offset = ((row * h + y) * w * cols + col * w) * 4;
      atlas.copy(frame, y * w * 4, offset, offset + w * 4);
    }
    const p = center(frame, w, h, frames[k]);
    positions.push({ key: frames[k].key, ms: frames[k].ms, ...p });
    for (let y = 0; y < ch - 1; y++) {
      const start = ((p.y + y) * w + p.x) * 4;
      frame.copy(panel, ((row * ch + y) * width + col * cw) * 4, start, start + (cw - 1) * 4);
    }
  }
  await sharp(panel, { raw: { width, height, channels: 4 } })
    .flatten({ background: '#c7dbef' })
    .png()
    .toFile(join(out, name + '.png'));
  items.push({ name, title, n, w, h, positions, blink: name === 'idle' ? blinkStart : undefined });
}
fs.writeFileSync(join(out, 'positions.json'), JSON.stringify(items));
console.log(
  'Face strips',
  items.length,
  'frames',
  items.reduce((sum, row) => sum + row.n, 0)
);

if (!process.argv[3]) {
  const html = fs.readFileSync(new URL('./faces.html', import.meta.url), 'utf8');
  fs.writeFileSync(join(out, 'index.html'), html.replace('/*DATA*/[]', JSON.stringify(items)));
}
