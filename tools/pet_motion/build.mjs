import { filmFrame } from './film.mjs';
import { expression } from './expressions.mjs';
import sharp from 'sharp';
import { createCanvas, loadImage } from '@napi-rs/canvas';
import { Worker, workerData, parentPort } from 'node:worker_threads';
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { clips, figures, delay, eyelids, blinkStart } from './timeline.mjs';
import { cell, cache } from './prepare.mjs';

const out = fileURLToPath(new URL('../../plugins/desktop_pet/assets/tide/', import.meta.url));
for (const d of ['anim', 'stickers']) mkdirSync(out + d, { recursive: true });
const selected = (process.env.PET_CLIPS || '').split(',').filter(Boolean);
for (const key of selected) {
  if (!Object.hasOwn(clips, key)) throw Error('Unknown clip ' + key);
}
const resources =
  !workerData && selected.length ? JSON.parse(readFileSync(out + 'manifest.json')).resources : {};
function save(path, data, extra = {}) {
  writeFileSync(out + path, data);
  resources[path] = {
    source: 'assets/tide/' + path,
    sha256: createHash('sha256').update(data).digest('hex'),
    ...extra
  };
}
const concat = Buffer.concat;
function le(n, len = 4) {
  const b = Buffer.alloc(len);
  b.writeUIntLE(n, 0, len);
  return b;
}
function chunk(name, data) {
  return concat([Buffer.from(name), le(data.length), data, Buffer.alloc(data.length % 2)]);
}
// Single image with lossless alpha per ANMF with no blend. Never encode a white matte,
// a disposal-only frame, or a delta that depends on another decoder's canvas.
function animation(width, height, loop, frames) {
  const size = concat([le(width - 1, 3), le(height - 1, 3)]);
  const chunks = [
    Buffer.from('WEBP'),
    chunk('VP8X', concat([le(0x12), size])),
    chunk('ANIM', concat([le(0), le(loop ? 0 : 1, 2)]))
  ];
  for (const { data, delay } of frames) {
    // Sharp writes unfragmented VP8L for the lossless blink. Lossy
    // animation pages carry the separate ALPH and VP8 subchunks.
    const lossless = data.toString('ascii', 12, 16) === 'VP8L';
    if (!lossless && data.toString('ascii', 30, 34) !== 'ALPH') throw Error('Expected transparent WebP');
    chunks.push(
      chunk(
        'ANMF',
        concat([Buffer.alloc(6), size, le(delay, 3), le(2, 1), data.subarray(lossless ? 12 : 30)])
      )
    );
  }
  return chunk('RIFF', concat(chunks));
}
// Fit the union of each shot only once. Fitting every frame would make the
// figure grow while she sits and make the foot line jump during a step.
const assets = fileURLToPath(new URL('../../plugins/desktop_pet/assets/', import.meta.url));
const framing = new Map();
function geometry(take) {
  if (framing.has(take)) return framing.get(take);
  const bounds = JSON.parse(readFileSync(cache + take + '/bounds.json'));
  const samples = Object.values(clips)
    .filter((c) => c.take === take)
    .flatMap((c) => c.frames.map((k) => bounds[k]));
  const x = Math.max(0, Math.min(...samples.map((b) => b.x0)) - 4);
  const y = Math.max(0, Math.min(...samples.map((b) => b.y0)) - 4);
  const width = Math.min(bounds[0].w, Math.max(...samples.map((b) => b.x1)) + 5) - x;
  const height = Math.min(bounds[0].h, Math.max(...samples.map((b) => b.y1)) + 5) - y;
  const scale = Math.min(297 / height, 299 / width);
  const w = Math.round(width * scale),
    h = Math.round(height * scale);
  const left = Math.round((320 - w) / 2),
    top = 309 - h;
  const placement = {
    crop: { left: x, top: y, width, height },
    w,
    h,
    pad: { top, bottom: 320 - top - h, left, right: 320 - left - w, background: '#00000000' }
  };
  // Use the supporting shoe and its two neighbours to take out vertical
  // camera drift without cancelling the original dip and spring of the gait.
  if (take === 2) {
    const line = samples.map((b) => top + ((b.y1 + 1 - y) * h) / height);
    const foot = (j) => line[(j + line.length) % line.length];
    placement.padY = new Map(
      clips['walk-right'].frames.map((k, i) => {
        const mean = (foot(i - 1) + 2 * foot(i) + foot(i + 1)) / 4;
        return [k, Math.round(308 - mean)];
      })
    );
  }
  framing.set(take, placement);
  return placement;
}
// The edge view uses the same ink, eyes and eyelid drawings as the standing
// character. Frame the leaning pose around her eyes; only the screen-side
// edge is allowed to crop the shoulder. Reflect after the final downsample.
async function sidePortrait(k, mirror) {
  const plate = await expression(sharp(cell(6, 32)), 6, 32, eyelids[k - 1] ?? 0);
  const canvas = createCanvas(480, 960),
    ctx = canvas.getContext('2d');
  ctx.scale(3, 3);
  ctx.translate(54, 111);
  ctx.rotate((28 * Math.PI) / 180);
  ctx.scale(0.78, 0.78);
  ctx.drawImage(await loadImage(await plate.png().toBuffer()), -242, -206);
  const small = await sharp(canvas.toBuffer('image/png'))
    .resize(160, 320, { kernel: 'lanczos3', fit: 'fill' })
    .sharpen({ sigma: 0.66, m1: 0.16, m2: 0.78, x1: 3, y2: 12, y3: 8 })
    .ensureAlpha()
    .raw()
    .toBuffer();
  const pixels = mirror
    ? await sharp(small, { raw: { width: 160, height: 320, channels: 4 } })
        .flop()
        .raw()
        .toBuffer()
    : small;
  return { pixels, width: 160, height: 320 };
}
let bottom;
async function bottomPortrait(k) {
  if (!bottom) {
    const { data, info } = await sharp(assets + 'generated/ai-video/peek-top.webp', { animated: true })
      .ensureAlpha()
      .raw()
      .toBuffer({ resolveWithObject: true });
    bottom = { data, width: info.width, height: info.pageHeight };
  }
  const { data, width, height } = bottom;
  const size = width * height * 4;
  const source = data.subarray(size * k, size * (k + 1));
  if (source.length !== size) throw Error('Missing dock pose ' + k);
  const plate = await expression(sharp(source, { raw: { width, height, channels: 4 } }), 'peek-top', k);
  return { pixels: await plate.ensureAlpha().raw().toBuffer(), width, height };
}
async function render(clip, k) {
  const { take, mirror } = clip;
  if (take === 'rest')
    return k < blinkStart
      ? filmFrame(6032, 0, (k * 8.2) / blinkStart)
      : filmFrame(6032, eyelids[k - blinkStart]);
  if (take === 'film') return filmFrame(k);
  if (take === 'peek-side-left') return sidePortrait(k, mirror);
  if (take === 'peek-top') return bottomPortrait(k);
  const { crop, w, h, pad, padY } = geometry(take);
  const shift = padY?.get(k) ?? 0;
  const plate = await expression(sharp(cell(take, k)), take, k);
  const pixels = await plate
    .extract(crop)
    .resize(w, h, { fit: 'fill', kernel: 'lanczos3' })
    .sharpen(
      take === 7
        ? { sigma: 0.68, m1: 0.18, m2: 0.68, x1: 3, y2: 11, y3: 9 }
        : { sigma: 0.57, m1: 0.13, m2: 0.42, x1: 3, y2: 7, y3: 5 }
    )
    .extend({ ...pad, top: pad.top + shift, bottom: pad.bottom - shift })
    .ensureAlpha()
    .raw()
    .toBuffer();
  if (pixels.length !== 320 * 320 * 4) throw Error('Unexpected size ' + take);
  for (let i = 3; i < pixels.length; i += 4) {
    if (pixels[i] < 10) pixels.fill(0, i - 3, i + 1);
  }
  if (mirror) {
    for (let y = 0; y < 320; y++)
      for (let x = 0; x < 160; x++) {
        const a = 4 * (320 * y + x),
          b = 4 * (320 * y + 319 - x);
        const v = pixels.readUInt32LE(a);
        pixels.writeUInt32LE(pixels.readUInt32LE(b), a);
        pixels.writeUInt32LE(v, b);
      }
  }
  return { pixels, width: 320, height: 320 };
}
// Round trip every frame through a lossless BGRA master before encoding
// either distribution format. Dock dwell times belong to the player timeline.
const exportDir = fileURLToPath(new URL('../../build/whale-motion/', import.meta.url));
for (const folder of ['video', 'gif']) mkdirSync(exportDir + folder, { recursive: true });
function ffmpeg(args, input) {
  const result = spawnSync(
    process.env.FFMPEG || 'ffmpeg',
    ['-loglevel', 'error', '-nostdin', '-y', ...args],
    { input, maxBuffer: 128 * 1024 * 1024, windowsHide: true }
  );
  if (result.error) throw result.error;
  if (result.status !== 0) throw Error(result.stderr.toString());
  return result.stdout;
}
async function encode(name, width, height, loop, source, fps) {
  const video = exportDir + 'video/' + name + '.mkv';
  const frames = Buffer.concat(source.map((f) => f.pixels));
  // Preserve holds as presentation timestamps. The lossless master still
  // contains one packet per drawing, including the long open-eyed rest.
  const timing = [];
  if (clips[name].holds) {
    let pts = '0';
    for (let i = 0; i < source.length - 1; ++i) pts += '+gte(N\\,' + (i + 1) + ')*' + source[i].delay;
    const duration = source.map((frame, i) => 'eq(N\\,' + i + ')*' + frame.delay).join('+');
    timing.push(
      '-vf',
      'settb=1/1000,setpts=' + pts,
      '-fps_mode',
      'passthrough',
      '-enc_time_base',
      '1:1000',
      '-bsf:v',
      'setts=duration=' + duration
    );
  }
  ffmpeg(
    [
      '-f',
      'rawvideo',
      '-pixel_format',
      'rgba',
      '-video_size',
      width + 'x' + height,
      '-framerate',
      String(fps),
      '-i',
      'pipe:0',
      ...timing,
      '-threads',
      '2',
      '-c:v',
      'ffv1',
      '-level',
      '3',
      '-pix_fmt',
      'bgra',
      video
    ],
    frames
  );
  const decoded = ffmpeg([
    '-threads',
    '2',
    '-i',
    video,
    '-fps_mode',
    'passthrough',
    '-f',
    'rawvideo',
    '-pix_fmt',
    'rgba',
    'pipe:1'
  ]);
  if (!decoded.equals(frames)) throw Error('Video round-trip mismatch: ' + name);
  // Round the cumulative timeline, not each delay, to GIF's 10 ms ticks.
  let elapsed = 0;
  const delay = source.map((f) => {
    const start = Math.round(elapsed / 10);
    elapsed += f.delay;
    return (Math.round(elapsed / 10) - start) * 10;
  });
  const raw = { width, height: height * source.length, pageHeight: height, channels: 4 };
  const gif = await sharp(decoded, { raw })
    .gif({ delay, loop: loop ? 0 : 1, effort: 3, dither: 0.35, keepDuplicateFrames: true })
    .toBuffer();
  const meta = await sharp(gif, { animated: true }).metadata();
  if (meta.pages !== source.length || meta.delay.some((ms, i) => ms !== delay[i]))
    throw Error('GIF timing: ' + name);
  writeFileSync(exportDir + 'gif/' + name + '.gif', gif);
  const size = width * height * 4;
  const encoded = [];
  for (const [i, frame] of source.entries()) {
    const lossless =
      clips[name].take === 'rest' ||
      clips[name].take === 'peek-side-left' ||
      clips[name].take === 2 ||
      (clips[name].take === 'film' && clips[name].frames[i] === 6032);
    const data = await sharp(decoded.subarray(i * size, (i + 1) * size), {
      raw: { width, height, channels: 4 }
    })
      .webp(
        lossless
          ? { lossless: true, effort: 3 }
          : { quality: 96, alphaQuality: 100, effort: 3, smartSubsample: true }
      )
      .toBuffer();
    encoded.push({ data, delay: frame.delay });
  }
  return animation(width, height, loop, encoded);
}
if (workerData) {
  for (const [name, clip] of Object.entries(clips).filter((_, index) => index % 4 === workerData.index)) {
    if (selected.length && !selected.includes(name)) continue;
    const rendered = new Map(),
      frames = [];
    for (const [i, k] of clip.frames.entries()) {
      if (!rendered.has(k)) rendered.set(k, await render(clip, k));
      frames.push({ ...rendered.get(k), delay: delay(clip, i) });
    }
    const { width, height } = frames[0];
    const loop = !!clip.loop;
    const data = await encode(name, width, height, loop, frames, clip.fps);
    const alias = ['hand-wave', 'side-step'].includes(name)
      ? 'dance-' + name + '.webp'
      : 'anim/' + name + '.webp';
    save(alias, data, {
      width,
      height,
      frames: frames.length,
      duration: frames.reduce((a, f) => a + f.delay, 0),
      // Let the idle clock follow the same deadlines without decoding 202
      // frames up front just to discover their durations.
      ...(name === 'idle' ? { frameDelaysMs: frames.map((f) => f.delay) } : {}),
      loop,
      take: clip.take,
      fps: clip.fps
    });
    console.log(name, frames.length, data.length);
  }
  parentPort.postMessage(resources);
} else {
  const jobs = Array.from(
    { length: 4 },
    (_, index) =>
      new Promise((resolve, reject) => {
        const worker = new Worker(new URL(import.meta.url), { workerData: { index } });
        worker.once('error', reject);
        worker.once('message', resolve);
        worker.once('exit', (code) => {
          if (code) reject(Error('render worker ' + code));
        });
      })
  );
  Object.assign(resources, ...(await Promise.all(jobs)));
  for (const [file, [name, ...indices]] of Object.entries(figures)) {
    const layers = [];
    for (const i of indices) {
      const clip = clips[name];
      const { pixels, width, height } = await render(clip, clip.frames[i]);
      layers.push({ input: pixels, raw: { width, height, channels: 4 }, left: layers.length * 320, top: 0 });
    }
    save(
      file + '.png',
      await sharp({ create: { width: 320 * indices.length, height: 320, channels: 4, background: '#0000' } })
        .composite(layers)
        .png()
        .toBuffer()
    );
  }
  const portraits = sharp(fileURLToPath(new URL('./art/moods.png', import.meta.url)));
  const atlas = await portraits.metadata();
  if (!atlas.hasAlpha || atlas.width !== 1536 || atlas.height !== 1024)
    throw Error('Expected 3x2 transparent mood atlas');
  for (const [i, key] of ['happy', 'angry', 'sad', 'joy', 'surprised', 'cry'].entries()) {
    const pic = portraits
      .clone()
      .extract({ left: (i % 3) * 512, top: Math.floor(i / 3) * 512, width: 512, height: 512 });
    save('stickers/' + key + '.png', await pic.png().toBuffer());
  }
  writeFileSync(
    out + 'manifest.json',
    JSON.stringify({ style: 'grounded-idle-v6', resources }, null, 2) + '\n'
  );
}
