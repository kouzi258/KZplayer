import sharp from 'sharp';
import { clips, delay, blinkStart } from './timeline.mjs';
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { fileURLToPath } from 'node:url';

const dir = fileURLToPath(new URL('../../plugins/desktop_pet/assets/tide/', import.meta.url));
const out = fileURLToPath(new URL('../../build/', import.meta.url));
mkdirSync(out, { recursive: true });
const { resources } = JSON.parse(readFileSync(dir + 'manifest.json'));
const verifyGif = process.argv.includes('--gif');
const edges = {},
  report = [];
let count = 0;
// Premultiplied RGB on a medium grey surface. Ignore RGB hidden behind zero alpha.
function difference(a, b) {
  let sum = 0;
  for (let j = 0; j < a.length; j += 4) {
    const x = a[j + 3],
      y = b[j + 3];
    for (let c = 0; c < 3; c++) sum += Math.abs((a[j + c] - 128) * x - (b[j + c] - 128) * y);
  }
  return (sum * 4) / (a.length * 255 * 3);
}
// Independent landmarks on decoded 320px frames. Check both passes of the
// wink and each held drawing in the nod, even if the edit order changes.
const lipRows = [
  127, 122, 128, 136, 144, 140, 132, 126, 124, 129, 137, 143, 137, 130, 125, 124, 132, 138, 144, 137, 129,
  124, 126
];
function inspectExpression(name, key, data) {
  function pixels(left, right, top, bottom, matches) {
    let count = 0;
    for (let y = top; y <= bottom; y++)
      for (let x = left; x <= right; x++) {
        const p = (y * 320 + x) * 4;
        if (data[p + 3] > 200 && matches(data[p], data[p + 1], data[p + 2])) count++;
      }
    return count;
  }
  if (name === 'startled' && key >= 15045 && key <= 15070) {
    for (const x of [120, 158]) {
      const iris = pixels(x - 5, x + 5, 139, 156, (r, g, b) => b - r > 26 && r < 130);
      assert.ok(iris >= 40, 'missing iris at x=' + x + ', drawing ' + key);
    }
  } else if (name === 'side-step' && key >= 24029 && key <= 24043) {
    const white = pixels(124, 138, 99, 122, (r, g, b) => r > 215 && g > 220 && b > 225 && b - r >= -12);
    assert.ok(white < 8, 'white patch under closed eyelid, drawing ' + key);
  } else if (name === 'nod' && key >= 11043 && key <= 11108) {
    const y = lipRows[Math.ceil((key - 11043) / 3)];
    let width = 0,
      longest = 0;
    for (let x = 143; x <= 157; x++) {
      width = pixels(x, x, y - 3, y + 3, (r, g) => g < 155 && r < 190) ? width + 1 : 0;
      longest = Math.max(longest, width);
    }
    assert.ok(longest >= 8, 'split mouth, drawing ' + key);
  }
}
// Measure the blue iris columns inside the exposed face at rest, excluding
// the navy bangs outside the cheeks. Coordinates belong to the 320px sheet.
function irisGap(data) {
  const centers = [123, 156].map((start) => {
    let weight = 0,
      sum = 0;
    for (let x = start; x < start + 23; x++)
      // Include the iris centre at both extremes of the neck rotation.
      for (let y = 105; y <= 119; y++) {
        const i = (y * 320 + x) * 4;
        if (data[i + 2] - data[i] > 20 && data[i] < 110) {
          sum += x;
          weight++;
        }
      }
    assert.ok(weight > 48, 'missing iris on idle frame');
    return sum / weight;
  });
  return centers[1] - centers[0];
}
// Measure the visible ink in the decoded file, independently of the rig.
// The headband and cuffs move across the frame, the fins move vertically.
function inspectJoints(data) {
  for (const [name, left, top, w, h, low, high] of [
    ['tail', 242, 215, 46, 54, 4, 10],
    ['headband', 93, 18, 112, 35, 1.5, 5],
    ['ear left', 74, 92, 22, 28, 1, 6],
    ['ear right', 231, 92, 30, 28, 1, 7],
    ['hand left', 98, 206, 21, 24, 1, 5],
    ['hand right', 178, 207, 31, 31, 1, 5]
  ]) {
    const track = [];
    for (let k = 0; k < blinkStart; k++) {
      let d = 0,
        n = 0;
      for (let y = top; y < top + h; y++)
        for (let x = left; x < left + w; x++) {
          const p = (k * 320 * 320 + 320 * y + x) * 4;
          let mass = data[p + 3] / 255;
          if (name.startsWith('hand'))
            mass *= Number(data[p] > 199 && data[p + 2] < 225 && data[p] - data[p + 2] > 21);
          d += mass * (name === 'tail' || name.startsWith('ear') ? y : x);
          n += mass;
        }
      assert.ok(n > 0, name + ' empty at ' + k);
      track.push(d / n);
    }
    const span = Math.max(...track) - Math.min(...track);
    const step = Math.max(...track.map((value, i) => Math.abs(value - track[(i + 1) % track.length])));
    assert.ok(span >= low && span <= high, name + ' travel ' + span);
    assert.ok(step < 1.35, name + ' jumped by ' + step);
    console.log(name, 'travel (px)', span.toFixed(2), 'max step', step.toFixed(2));
  }
}
// Keep the planted shoes still for the whole cycle. Isolate the blink
// after the joints settle and compare all visible pixels outside the eyes.
function inspectBlink(data, times) {
  const size = 320 * 320 * 4;
  assert.equal(
    times.slice(0, blinkStart).reduce((n, t) => n + t, 0),
    8200
  );
  assert.equal(
    times.slice(blinkStart).reduce((n, t) => n + t, 0),
    251
  );
  inspectJoints(data);
  const traces = [[], []];
  for (let k = 0; k < times.length; k++) {
    for (let y = 282; y < 320; y++)
      for (let x = 118; x < 186; x++) {
        const i = (320 * y + x) * 4,
          p = k * size + i;
        if ((data[i + 3] || data[p + 3]) && data.readUInt32LE(p) !== data.readUInt32LE(i))
          throw Error('Feet moved during idle at ' + k);
      }
    if (k > 0 && k < blinkStart) {
      const gap = irisGap(data.subarray(k * size, (k + 1) * size));
      assert.ok(gap > 31 && gap < 36, 'iris spacing on idle ' + k);
      continue;
    }
    const irises = [0, 0];
    for (let y = 0; y < 320; y++)
      for (let x = 0; x < 320; x++) {
        const i = (y * 320 + x) * 4,
          p = k * size + i;
        if (data[i + 3] !== data[p + 3]) throw Error('Alpha changed on idle ' + k);
        if (
          data[i + 3] &&
          (x < 109 || x > 188 || y < 93 || y > 125) &&
          data.readUInt32LE(p) !== data.readUInt32LE(i)
        )
          throw Error('Movement outside idle eye region ' + k);
        if (
          y > 101 &&
          y < 119 &&
          x > 120 &&
          x < 177 &&
          Math.abs(x - 149) > 10 &&
          data[p] < 126 &&
          data[p + 2] - data[p] > 26
        )
          irises[Number(x >= 149)]++;
      }
    for (let i = 0; i < 2; i++) traces[i].push(irises[i]);
  }
  for (const t of traces) {
    assert.ok(t[0] > 60 && t.at(-1) > 0.85 * t[0], 'Lost open eye on the wrap');
    const closed = t.indexOf(0);
    assert.ok(closed > 0 && closed < t.length - 1, 'Blink must close completely');
    for (let i = 1; i < t.length; i++)
      assert.ok(i <= closed ? t[i] <= t[i - 1] : t[i] >= t[i - 1], 'Lid reversed mid-blink');
  }
  assert.deepEqual(traces[0].map(Boolean), traces[1].map(Boolean), 'Asymmetric blink');
  console.log('Blink iris coverage', JSON.stringify(traces));
}
const contact = [];
for (const [alias, r] of Object.entries(resources).sort()) {
  const input = readFileSync(dir + alias);
  assert.equal(createHash('sha256').update(input).digest('hex'), r.sha256, alias);
  if (!r.frames) continue;
  const name = alias.replace(/^(anim\/|dance-(?=hand-wave|side-step))/, '').slice(0, -5);
  const clip = clips[name];
  assert.ok(clip, name);
  assert.equal(r.frames, clip.frames.length, name);
  assert.equal(r.fps, clip.fps, name);
  const { data, info } = await sharp(input, { animated: true })
    .ensureAlpha()
    .raw()
    .toBuffer({ resolveWithObject: true });
  const dock = /peek-(side|top)/.test(alias);
  assert.equal(info.pages, r.frames, alias);
  assert.equal(info.width, r.width, alias);
  assert.equal(info.pageHeight, r.height);
  const times = (await sharp(input).metadata()).delay;
  assert.equal(
    times.reduce((a, b) => a + b),
    r.duration
  );
  const length = r.width * r.height * 4;
  if (name === 'idle') {
    assert.deepEqual(r.frameDelaysMs, times, 'Window playback must use the encoded frame durations');
    inspectBlink(data, times);
  }
  if (verifyGif) {
    const gif = sharp(out + 'whale-motion/gif/' + name + '.gif', { animated: true });
    const meta = await gif.metadata();
    assert.equal(meta.pages, r.frames, name);
    assert.equal(meta.width, r.width, name);
    assert.equal(meta.pageHeight, r.height, name);
    const pixels = await gif.ensureAlpha().raw().toBuffer();
    let elapsed = 0,
      quantized = 0;
    for (let j = 0; j < r.frames; j++) {
      elapsed += times[j];
      quantized += meta.delay[j];
      assert.ok(Math.abs(elapsed - quantized) <= 5, name + ' GIF timing drift');
      const begin = j * length,
        end = begin + length;
      const delta = difference(data.subarray(begin, end), pixels.subarray(begin, end));
      assert.ok(delta < 5, name + ' GIF visual mismatch ' + j + ' ' + delta);
      let coverage = 0;
      for (let k = begin + 3; k < end; k += 4) coverage += Math.abs(data[k] - pixels[k]);
      assert.ok(coverage / (r.width * r.height * 255) < 0.035, name + ' GIF alpha mismatch ' + j);
    }
  }
  let first,
    last,
    firstLuma,
    firstArea,
    priorLuma,
    priorArea,
    flash = 0,
    step = 0;
  for (let k = 0; k < r.frames; k++) {
    assert.equal(times[k], delay(clip, k), alias + ' frame ' + k);
    const buf = data.subarray(k * length, (k + 1) * length);
    if (clip.take === 'film') inspectExpression(name, clip.frames[k], buf);
    if (['idle', 'walk-right', 'walk-left', 'protest'].includes(name)) {
      let sole = 319;
      while (sole > 0) {
        let ink = 0;
        for (let x = 40; x < 278; x++) if (buf[(sole * 320 + x) * 4 + 3] > 164) ink++;
        if (ink > 2) break;
        sole--;
      }
      assert.ok(Math.abs(sole + 1 - 308) <= 2, name + ' foot line ' + (sole + 1) + ' at ' + k);
    }
    let area = 0,
      luma = 0;
    for (let j = 0; j < length; j += 4) {
      const a = buf[j + 3] / 255;
      area += a;
      luma += (buf[j] * 0.2126 + buf[j + 1] * 0.7152 + buf[j + 2] * 0.0722 - 128) * a;
      if (!dock && a > 0.5) {
        const i = j / 4;
        if (i < r.width || i >= r.width * (r.height - 1) || i % r.width === 0 || i % r.width === r.width - 1)
          throw Error('cropped ' + alias + ' ' + k);
      }
    }
    area /= length / 4;
    luma = 128 + luma / (length / 4);
    assert.ok(area > 0.16 && area < 0.94, alias + ' alpha unstable ' + area);
    if (last) {
      flash = Math.max(flash, Math.abs(luma - priorLuma));
      assert.ok(Math.abs(area - priorArea) < 0.07, alias + ' abrupt alpha');
      const d = difference(buf, last);
      assert.ok(d > 0, alias + ' duplicate frame ' + k);
      step = Math.max(step, d);
    } else {
      first = buf;
      firstLuma = luma;
      firstArea = area;
    }
    last = buf;
    priorLuma = luma;
    priorArea = area;
    count++;
  }
  if (r.loop) {
    flash = Math.max(flash, Math.abs(firstLuma - priorLuma));
    assert.ok(Math.abs(firstArea - priorArea) < 0.07, alias + ' abrupt alpha on wrap');
  }
  const seam = r.loop ? difference(first, last) : 0;
  assert.ok(flash < 5, alias + ' luminance jump ' + flash);
  assert.ok(seam <= step * 1.38 + 0.1, alias + ' loop discontinuity ' + seam + ' ' + step);
  edges[alias.replace(/^anim\//, '').slice(0, -5)] = [Buffer.from(first), Buffer.from(last)];
  report.push({ alias, frames: r.frames, flash, step, seam });
  const index = Math.floor(r.frames * 0.38);
  const png = await sharp(input, { page: index })
    .resize(174, 174, { fit: 'contain', background: '#0000' })
    .png()
    .toBuffer();
  const n = contact.length;
  contact.push({ input: png, top: Math.floor(n / 6) * 180, left: (n % 6) * 180 });
}
// Both the entry and the exit should match the loop's downbeat. A cut
// at a different playback phase is a separate runtime concern.
const downbeat = edges['dance-loop'][0];
assert.ok(difference(downbeat, edges['dance-end'][0]) < 0.5, 'dance exit lost its starting pose');
for (const name of ['welcome', 'sleep-in', 'sit-idle']) {
  assert.equal(difference(edges.idle[0], edges[name][0]), 0, 'Rest handoff ' + name);
}
const eyeGap = irisGap(edges.idle[0]);
console.log('Idle iris separation in pixels', eyeGap.toFixed(2));
assert.ok(eyeGap >= 31 && eyeGap <= 36, 'resting eye separation changed');
for (const [a, b] of [
  ['dance-in', 'dance-loop'],
  ['dance-end', 'idle'],
  ['wake', 'idle'],
  ['welcome', 'idle'],
  ['sleep-in', 'sleep-loop'],
  ['eat-entry', 'eat'],
  ['eat', 'eat-return'],
  ['sit-idle', 'sit-return'],
  ['sit-return', 'idle'],
  ['tumble-return', 'idle'],
  ['protest', 'idle'],
  ['tumble', 'tumble-return']
]) {
  const gap = difference(edges[a][1], edges[b][0]);
  console.log(a, b, gap);
  assert.ok(gap < 0.5, a + ' -> ' + b + ' seam');
}
await sharp({ create: { width: 1080, height: 1080, channels: 3, background: '#dbe9f6' } })
  .composite(contact)
  .png()
  .toFile(out + 'pet-contact.png');
writeFileSync(out + 'pet-audit.json', JSON.stringify(report, null, 2));
console.log({
  count,
  maxLumaChange: Math.max(...report.map((a) => a.flash)),
  maxStep: Math.max(...report.map((a) => a.step))
});
