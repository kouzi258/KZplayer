// Articulated motion for shot 6, drawing 32. Coordinates are measured on the
// 510 px production plate, before the stage camera and downsampling. The neck,
// fin hinges, wrists and tail joints have separate pivots, weights and timing.
// No part of this calculation runs in the desktop player's event loop.
import sharp from 'sharp';
import { ramp } from './expressions.mjs';

const radians = Math.PI / 180;
const hinges = [
  [247, 245], // neck
  [181, 197],
  [327, 197], // left and right ear fins
  [204, 265],
  [284, 265], // sleeves
  [191, 340],
  [302, 342], // wrists
  [310, 407],
  [368, 414], // fluke base and fork
  [246, 212] // trailing hair
];
const band = (v, a, b, c, d) => ramp(a, b, v) * (1 - ramp(c, d, v));
const bell = (t, a, b) => Math.sin(Math.PI * Math.max(0, Math.min(1, (t - a) / (b - a)))) ** 2;
function flick(t, start) {
  return (
    bell(t, start, start + 0.3) -
    0.37 * bell(t, start + 0.23, start + 0.59) +
    0.11 * bell(t, start + 0.51, start + 0.9)
  );
}
function angles(t) {
  // Small, asymmetrical accents. A fin flick follows the turn of the head.
  // Let the wrists settle after the sleeve and the fluke after its base.
  const tilt = (s) => 1.55 * bell(s, 0.08, 3.86) - 1.15 * bell(s, 3.3, 7.86);
  const swish = (s) =>
    -4.35 * bell(s, 0, 2.74) +
    2.55 * bell(s, 2.16, 4.7) -
    3.7 * bell(s, 4.28, 6.65) +
    1.35 * bell(s, 6.22, 7.93);
  const sleeve = (s) => 1.56 * bell(s, 0.4, 3.26) - 0.72 * bell(s, 3, 5.53) + 0.94 * bell(s, 5.08, 7.72);
  const neck = tilt(t);
  return [
    neck,
    5.6 * flick(t, 2.1) + 2.15 * flick(t, 6.38),
    -2.7 * flick(t, 2.19) - 5.45 * flick(t, 6.21),
    sleeve(t),
    -sleeve(t - 0.18) * 1.05,
    0.95 * sleeve(t - 0.21),
    -1.03 * sleeve(t - 0.36),
    swish(t),
    swish(t - 0.2) * 0.74,
    0.65 * tilt(t - 0.19)
  ].map((degrees, i) => {
    const a = degrees * radians;
    const dx = i === 0 ? 0.62 * neck : 0,
      dy = i === 0 ? -0.56 * Math.abs(neck) : 0;
    return { cos: Math.cos(a) - 1, sin: Math.sin(a), dx, dy };
  });
}
function influences(x, y) {
  const left = band(x, 161, 183, 200, 217);
  const right = band(x, 269, 289, 316, 329);
  const cuff = band(y, 255, 306, 365, 391);
  const tail = ramp(288, 351, x) * ramp(409 - 0.68 * (x - 305), 418 - 0.68 * (x - 305), y);
  const strands = band(y, 205, 251, 336, 364) * Math.max(1 - ramp(161, 204, x), ramp(304, 344, x));
  return [
    1 - ramp(241, 274, y),
    (1 - ramp(147, 183, x)) * band(y, 170, 189, 221, 240),
    ramp(319, 378, x) * band(y, 170, 189, 222, 239),
    left * cuff,
    right * cuff,
    left * band(y, 333, 348, 364, 378),
    right * band(y, 334, 351, 369, 382),
    tail,
    tail * ramp(345, 398, x),
    strands
  ];
}

// Precompute bind-space offsets. The sum of the displacements from the
// parent and child joints gives a smooth bend inside each overlapping band.
function bind(w, h) {
  if (w !== 510 || h !== 510) throw Error('Remeasure the resting joints for the new master');
  const bones = hinges.map(() => []);
  const active = [];
  for (let y = 73; y < 452; y++)
    for (let x = 124; x < 458; x++) {
      const weights = influences(x, y);
      let moving = false;
      for (let j = 0; j < weights.length; j++) {
        const v = weights[j];
        if (v < 1e-6) continue;
        const [px, py] = hinges[j];
        bones[j].push(y * w + x, v, v * (x - px), v * (y - py));
        moving = true;
      }
      if (moving) active.push(y * w + x);
    }
  return { bones: bones.map((b) => new Float32Array(b)), active: new Uint32Array(active) };
}
function taps(t, weights) {
  const t2 = t * t,
    t3 = t * t2;
  weights[0] = -0.5 * t + t2 - 0.5 * t3;
  weights[1] = 1 - 2.5 * t2 + 1.5 * t3;
  weights[2] = 0.5 * t + 2 * t2 - 1.5 * t3;
  weights[3] = 0.5 * (t3 - t2);
}
const byte = (v) => Math.max(0, Math.min(255, Math.round(v)));
let rig;
export async function articulate(plate, t) {
  if (!t) return plate;
  const { data, info } = await plate.ensureAlpha().raw().toBuffer({ resolveWithObject: true });
  const { width: w, height: h } = info;
  rig ??= bind(w, h);
  const dx = new Float32Array(w * h),
    dy = new Float32Array(w * h),
    pose = angles(t);
  for (let j = 0; j < rig.bones.length; j++) {
    const bone = rig.bones[j],
      a = pose[j];
    for (let n = 0; n < bone.length; n += 4) {
      const p = bone[n],
        v = bone[n + 1],
        x = bone[n + 2],
        y = bone[n + 3];
      dx[p] += a.cos * x + a.sin * y - v * a.dx;
      dy[p] += a.cos * y - a.sin * x - v * a.dy;
    }
  }
  // Always sample the original drawing, using cubic weights and premultiplied
  // alpha. Reusing the previous frame would blur the eyelashes on every pass.
  const out = Buffer.from(data),
    u = new Float64Array(4),
    v = new Float64Array(4);
  for (const p of rig.active) {
    if (Math.abs(dx[p]) + Math.abs(dy[p]) < 0.00001) continue;
    const x = Math.floor(dx[p]),
      y = Math.floor(dy[p]);
    taps(dx[p] - x, u);
    taps(dy[p] - y, v);
    let a = 0,
      r = 0,
      g = 0,
      b = 0;
    for (let iy = 0; iy < 4; iy++) {
      let off = (p + (y + iy - 1) * w + x - 1) * 4;
      for (let ix = 0; ix < 4; ix++, off += 4) {
        const av = u[ix] * v[iy] * data[off + 3];
        a += av;
        r += av * data[off];
        g += av * data[off + 1];
        b += av * data[off + 2];
      }
    }
    const q = p * 4;
    if (a < 0.5) {
      out.fill(0, q, q + 4);
      continue;
    }
    out[q] = byte(r / a);
    out[q + 1] = byte(g / a);
    out[q + 2] = byte(b / a);
    out[q + 3] = byte(a);
  }
  return sharp(out, { raw: { width: w, height: h, channels: 4 } });
}
