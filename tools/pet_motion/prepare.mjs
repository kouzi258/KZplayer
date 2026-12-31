// Read only the archived productions. Never key the already-compressed WebP.
import { clips, sourceTake } from './timeline.mjs';
import sharp from 'sharp';
import { spawn } from 'node:child_process';
import { mkdirSync, readdirSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';

const root = process.env.PET_VIDEO_ROOT || fileURLToPath(new URL('../../build/pet-video', import.meta.url));
export const cache = fileURLToPath(new URL('../../build/legacy-cut/plates/', import.meta.url));
const ff = process.env.FFMPEG || 'ffmpeg';
const takes = { 2: 'walk-right', 3: 'eat', 4: 'dance', 5: 'sing', 6: 'sleep', 7: 'pet-head', 8: 'drag' };
// Alternate full-body performances. Only the selected ranges go into the timeline.
const alternates = {
  21: ['batch6/raw/_rejected', 'Cheer_and_jump_for_joy__'],
  23: ['batch6/raw/_rejected', 'peek-side-v1-'],
  24: ['batch2/raw', 'act-01-walk-left']
};
function alternateFile(take) {
  const [folder, prefix] = alternates[take];
  const dir = join(root, folder);
  const matches = readdirSync(dir).filter((n) => n.startsWith(prefix) && n.endsWith('.mp4'));
  if (matches.length !== 1) throw Error('Expected one source for take ' + take);
  return join(dir, matches[0]);
}
const id = (n) => String(n).padStart(2, '0');
export const cell = (take, n) => join(cache, String(take), n + '.png');

// Remove the bright green screen before resizing. The cast shadow has the
// screen hue too. The original animation palette has no green highlights.
function key(pixels, w, h) {
  const rgba = Buffer.alloc(w * h * 4);
  for (let y = 0; y < h - 30; y++) {
    for (let p = y * w * 3, i = y * w * 4; p < (y + 1) * w * 3; p += 3, i += 4) {
      const r = pixels[p],
        g = pixels[p + 1],
        b = pixels[p + 2];
      const rb = Math.max(r, b),
        green = g - rb;
      if (green > 180 || green > Math.max(22, rb * 1.8)) continue;
      const floor = y > h * 0.855;
      const a = Math.max(0, Math.min(1, 1 - (green - 4) / (floor ? 48 : 165)));
      if (a < 0.06) continue;
      rgba[i] = Math.min(255, r / a);
      rgba[i + 1] = Math.max(0, Math.min((g - (1 - a) * 233) / a, rb + 3));
      rgba[i + 2] = Math.min(255, b / a);
      rgba[i + 3] = Math.round(255 * a);
    }
  }
  return rgba;
}
async function rawFrames(take, save) {
  const file = alternates[take]
    ? alternateFile(take)
    : take === 8
      ? join(
          root,
          'batch3/raw',
          readdirSync(join(root, 'batch3/raw')).find((s) => s.endsWith('.mp4'))
        )
      : join(root, 'batch2/raw', 'act-' + id(take) + '-' + takes[take] + '.mp4');
  const proc = spawn(
    ff,
    ['-loglevel', 'error', '-threads', '2', '-i', file, '-f', 'rawvideo', '-pix_fmt', 'rgb24', 'pipe:1'],
    { windowsHide: true, stdio: ['ignore', 'pipe', 'inherit'] }
  );
  const done = new Promise((res, rej) => {
    proc.on('error', rej);
    proc.on('close', (c) => (c ? rej(Error('ffmpeg ' + c)) : res()));
  });
  const w = 1440,
    h = w,
    len = w * h * 3;
  let n = 0,
    offset = 0;
  const pixels = Buffer.alloc(len);
  for await (const bytes of proc.stdout) {
    let index = 0;
    while (index < bytes.length) {
      const size = Math.min(len - offset, bytes.length - index);
      bytes.copy(pixels, offset, index, index + size);
      index += size;
      offset += size;
      if (offset === len) {
        const rgba = key(pixels, w, h);
        await save(n++, sharp(rgba, { raw: { width: w, height: h, channels: 4 } }));
        offset = 0;
      }
    }
  }
  await done;
  if (offset || n !== 121) throw Error('unexpected movie dimensions or length ' + file + ' ' + n);
}
async function prepare(take) {
  mkdirSync(join(cache, String(take)), { recursive: true });
  const bounds = [];
  const save = async (n, img) => {
    const { data, info } = await img
      .ensureAlpha()
      .resize({ height: 510, kernel: 'lanczos3' })
      .raw()
      .toBuffer({ resolveWithObject: true });
    const w = info.width,
      h = info.height;
    let x0 = w,
      x1 = 0,
      y0 = h,
      y1 = 0;
    for (let p = 3; p < data.length; p += 4) {
      if (data[p] < 128) continue;
      const idx = p >> 2,
        x = idx % w,
        y = Math.floor(idx / w);
      x0 = Math.min(x0, x);
      x1 = Math.max(x1, x);
      y0 = Math.min(y0, y);
      y1 = Math.max(y1, y);
    }
    bounds.push({ w, h, x0, x1, y0, y1 });
    await sharp(data, { raw: { width: w, height: h, channels: 4 } })
      .png({ compressionLevel: 2 })
      .toFile(cell(take, n));
  };
  if (takes[take] || alternates[take]) await rawFrames(take, save);
  else {
    const dir = join(root, 'batch6/keyed');
    const folder =
      take === 19
        ? join(root, 'batch5/keyed-settle-native')
        : join(
            dir,
            readdirSync(dir).find((s) => s.startsWith('act-' + id(take) + '-'))
          );
    const files = readdirSync(folder)
      .filter((s) => /^k_\d+\.png$/.test(s))
      .sort();
    for (const [n, f] of files.entries()) await save(n, sharp(join(folder, f)));
  }
  writeFileSync(join(cache, String(take), 'bounds.json'), JSON.stringify(bounds));
  console.log(
    'plate',
    take,
    bounds.length,
    bounds[0].w,
    Math.min(...bounds.map((b) => b.x0)),
    Math.max(...bounds.map((b) => b.x1)),
    Math.min(...bounds.map((b) => b.y0)),
    Math.max(...bounds.map((b) => b.y1))
  );
}
if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const queue = process.argv.slice(2).map(Number);
  if (!queue.length)
    queue.push(
      ...new Set(
        Object.values(clips)
          .flatMap((c) => (c.take === 'film' ? c.frames.map(sourceTake) : [c.take]))
          .filter(Number.isInteger)
      )
    );
  await Promise.all(
    Array.from({ length: 4 }, async () => {
      while (queue.length) await prepare(queue.shift());
    })
  );
}
