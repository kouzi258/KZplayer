import { cell } from './prepare.mjs';
// Corrections are indexed by the original shoot and drawing. A held pose,
// a reverse pass, and a mirrored pass all get the very same feature artwork.
// Full-body measurements are in the 510-high master, before the stage camera.
import sharp from 'sharp';

export function ramp(a, b, x) {
  const t = Math.max(0, Math.min(1, (x - a) / (b - a)));
  return t * t * (3 - 2 * t);
}
const lerp = (a, b, t) => a + (b - a) * t;

class Face {
  constructor({ data, info }) {
    this.data = data;
    this.src = Buffer.from(data);
    this.width = info.width;
    this.height = info.height;
    this.layers = [];
  }
  index(x, y) {
    return 4 * (Math.round(y) * this.width + Math.round(x));
  }
  // Remove only the previous ink. Use adjacent complexion samples, taken
  // before the retouch, so a thin dark seam cannot follow a moving lip.
  clear(x, y, w, h, colour) {
    const samples = [];
    for (let j = -h; j <= h; j += 2)
      for (const side of [-1, 1]) {
        const p = this.index(x + side * (w + 1), y + j);
        const [r, g, b] = this.src.subarray(p, p + 3);
        if (r > 212 && g > 180 && r - b > 16 && r - g < 49) samples.push([r, g, b]);
      }
    const rgb =
      colour ||
      [0, 1, 2].map((c) =>
        samples.length
          ? samples.map((s) => s[c]).sort((a, b) => a - b)[Math.floor(samples.length / 2)]
          : [247, 219, 204][c]
      );
    for (let j = Math.floor(y - h); j <= y + h; j++)
      for (let i = Math.floor(x - w); i <= x + w; i++) {
        const f = (1 - ramp(w - 2, w, Math.abs(i - x))) * (1 - ramp(h - 2, h, Math.abs(j - y)));
        const p = this.index(i, j);
        for (let c = 0; c < 3; c++) this.data[p + c] = Math.round(lerp(this.data[p + c], rgb[c], f));
      }
  }
  add(x, y, svg, angle = 0) {
    this.layers.push(`<g transform="translate(${x} ${y}) rotate(${angle})">${svg}</g>`);
  }
  smile(x, y, w = 6, open = 0, curve = 2.8, angle = 0, stroke = 1.65) {
    // Rounded commissures meet even at the smallest display size. The
    // lower arc opens continuously from the very same line as the smile.
    const line = `M${-w} ${-curve * 0.55}Q0 ${curve * 1.45} ${w} ${-curve * 0.55}`;
    const bottom = curve * 1.45 + 2 * open;
    const d = open > 0.05 ? line + `Q0 ${bottom} ${-w} ${-curve * 0.55}Z` : line;
    this.add(
      x,
      y,
      `<path d="${d}" stroke="#532b39" stroke-width="${stroke}" fill="${open > 0.05 ? '#ee8390' : 'none'}"/>`,
      angle
    );
  }
  pout(x, y, w, h, angle = 0) {
    this.add(
      x,
      y,
      `<ellipse rx="${w}" ry="${h}" fill="#ed8692" stroke="#512837" stroke-width="1.55"/>`,
      angle
    );
  }
  // Follow the pupil inside the original whites. Fall off before the lashes.
  gaze(cx, cy, dx) {
    for (let v = -11; v <= 14; v++)
      for (let u = -16; u <= 16; u++) {
        const a = ramp(-11, -5, v) * (1 - ramp(10, 15, v)) * (1 - ramp(9, 17, Math.abs(u)));
        const m = -dx * a,
          i = this.index(cx + u, cy + v);
        const j = i + 4 * Math.floor(m);
        for (let c = 0; c < 3; c++)
          this.data[i + c] = Math.round(lerp(this.src[j + c], this.src[j + c + 4], m - Math.floor(m)));
      }
  }
  async finish() {
    const { width, height } = this;
    const result = sharp(this.data, { raw: { width, height, channels: 4 } });
    if (this.layers.length) {
      const source = Buffer.from(
        `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" stroke-linecap="round" stroke-linejoin="round">${this.layers.join('')}</svg>`
      );
      result.composite([{ input: source, left: 0, top: 0 }]);
    }
    return sharp(await result.png({ compressionLevel: 1 }).toBuffer());
  }
}

// Keys are inclusive end, then x, y and any additional pose measurements.
function pose(keys, k) {
  const row = keys.find(([end]) => k <= end);
  if (!row) throw Error('Unmeasured face at ' + k);
  return row.slice(1);
}

// Draw the upper lid as a travelling curve over the open drawing. Both
// eyes close together. Skin returns below the lower lid a little later.
// Local x runs from the outer corner to the bridge of the nose.
function blink(face, amount) {
  if (amount <= 0) return;
  for (const [cx, dir] of [
    [198.5, 1],
    [287.6, -1]
  ]) {
    const skin = 'skin' + (dir > 0 ? 'L' : 'R'),
      clip = 'eye' + (dir > 0 ? 'L' : 'R');
    const a = amount,
      b = ramp(0.65, 0.94, a);
    const outer = 9.2 + 9.3 * a,
      inner = 9.4 + 7.9 * a;
    const y1 = lerp(1.4, 22.5, a),
      y2 = lerp(-5.6, 23, a);
    const path = `M1 ${outer} C7 ${y1} 22 ${y2} 29.8 ${inner}`;
    const thickness = lerp(4.5, 3.3, a);
    const lower = 31 - 14 * b;
    face.add(
      cx,
      189,
      `<g transform="scale(${dir} 1)">
    <defs>
    <linearGradient id="${skin}" x1="0%" x2="0%" y1="0%" y2="100%">
     <stop stop-color="#f5ddcf"/><stop offset=".65" stop-color="#f6ddd0"/><stop offset="1" stop-color="#f4cdbf"/>
    </linearGradient>
    <clipPath id="${clip}"><path d="M-2 9L2 4L4 -3L8 -1L12 -2L20 -2L26 0L30 4L32 9L32 28L23 31L13 30L5 23L0 17Z"/></clipPath></defs>
    ${dir < 0 ? '<path d="M2 -1L1 5L-2 8L0 11L6 3L6 0Z M22 0Q30 -3 33 10H26Z" fill="#f5ddcf"/>' : ''}
    ${a > 0.34 && a < 0.84 ? '<circle cx="' + (dir > 0 ? 18.5 : 24.5) + '" cy="19" r="1.7" fill="#edfaff"/>' : ''}
    <g clip-path="url(#${clip})" fill="url(#${skin})">
     <path d="${path}L34 ${inner + 1}V-5H-4V${outer + 6}Z"/>
     <path d="M-2 ${lower - 9} Q14 ${lower + 5} 34 ${lower - 3}V33H-2Z"/>
    </g>

    <path d="${path}C24 ${y2 + thickness * 0.75} 10 ${y1 + thickness * 1.7} 1 ${outer + 2.0} L-1 ${outer - 0.6}Z" fill="#211822"/>
    <path d="M2 ${outer + 1}l-3 ${lerp(-1, 2, a)} M7 ${outer + lerp(-3, 3, a)}l-3.2 ${lerp(-4, 3, a)}" fill="none" stroke="#211822" stroke-width="1.7"/>
    <path d="M9 ${outer + lerp(-4, 2.7, a)}q-1 3.5 -4.7 5.2q4.5 -.2 7 -4z M14 ${outer + lerp(-6, 3, a)}l-2.5 4.5l4.7 -3z" opacity="${ramp(0.6, 1, a)}" fill="#201927"/>
    </g>`
    );
  }
}
function sleepingLash(face, x, y, dir, shut = 1) {
  const a = shut;
  face.add(
    x,
    y,
    `<g transform="scale(${dir} 1)">
 <defs><linearGradient id="lid${dir}" x1="0%" x2="0%" y1="0%" y2="100%"><stop stop-color="#f6dcd0"/><stop offset=".66" stop-color="#f6dcd0"/><stop offset="1" stop-color="#efc2b7"/></linearGradient></defs>
 <path fill="url(#lid${dir})" d="M-16 -4L-15 -10L-10 -11L-3 -9L12 -8L16 -6L16 6L10 9H-6L-12 6Z"/>
 <path fill="#392430" d="M-14 -1Q0 ${a * 8} 12 -2Q5 ${a * 10 + 1} -12 3L-17 -1Z"/>
 <path stroke="#271924" stroke-width="1.7" fill="none" d="M-11 2l-4 3m9 -2l-2 3"/></g>`
  );
}
const restingMouth = [
  [9, 220, 225],
  [12, 222, 227],
  [15, 225, 229],
  [18, 227, 231.5],
  [21, 229, 233],
  [24, 233, 231],
  [27, 236, 230],
  [30, 239, 228],
  [33, 241, 228],
  [36, 240, 229],
  [45, 239.5, 229],
  [48, 236, 232],
  [51, 231, 237],
  [54, 225, 241],
  [57, 221, 246],
  [60, 218, 251],
  [69, 218, 254],
  [72, 219, 252],
  [75, 219, 250],
  [78, 219, 248],
  [81, 219.5, 245],
  [84, 220, 243],
  [87, 220, 241],
  [90, 220, 244],
  [93, 220, 246],
  [96, 220, 248],
  [99, 220, 250],
  [102, 221, 251],
  [105, 221, 253],
  [108, 221, 251],
  [113, 220, 249]
];
const restingEyes = [
  [24, 210, 258, 207],
  [27, 212, 264, 206],
  [30, 216, 267, 205],
  [33, 217, 269, 205],
  [36, 217, 268, 205],
  [45, 217, 268, 206],
  [48, 211, 264, 210]
];
function rest(face, k, closed) {
  const [x, y] = pose(restingMouth, k);
  if (k >= 22 && k < 49) {
    const [left, right, line] = pose(restingEyes, k);
    const adjust = Math.max(0, (right - left - 46) / 2);
    const glance = -1.6 + 3.1 * ramp(26, 36, k) - 2 * ramp(41, 49, k);
    face.gaze(left, line, glance + adjust);
    face.gaze(right, line, glance - adjust);
  }
  if (k === 32) blink(face, closed);
  // The smile starts with closed eyes. Reveal both irises gradually below
  // the upper lashes while the cheek comes down from the smile.
  if (k === 22 || k === 23) {
    const shut = k === 22;
    face.add(
      0,
      0,
      `<path d="M190 203L196 192L201 193L214 195L216 198L224 205
    L222 ${shut ? 221 : 211}Q208 ${shut ? 222 : 208} 197 ${shut ? 214 : 212}Z
    M245 201L256 195L264 194L277 193L280 199L274 209L267 ${shut ? 214 : 209}L261 ${shut ? 220 : 208}L245 ${shut ? 220 : 210}Z" fill="#f6dcd0"/>
    <path d="M192 207Q207 ${shut ? 195 : 202} 221 208Q205 ${shut ? 202.5 : 210} 194 211L190 206Z
    M246 207Q262 ${shut ? 195 : 202} 276 207L279 205L275 211Q261 ${shut ? 202.5 : 210} 246 207Z" fill="#1c151e"/>
    <path d="M199 206l-3 -4 M271 206l3 -4" fill="none" stroke="#18131b" stroke-width="1.9"/>
    ${shut ? '' : '<circle cx="206" cy="211" r="2" fill="#fafafa"/><circle cx="252" cy="211" r="2" fill="#fafafa"/>'}`
    );
  }
  if (k === 47 || k === 48) {
    const t = k - 47;
    face.add(0, 0, '<path fill="#f6ddd0" d="M272 193Q278 191 283 197L281 204H273Z M220 201H226V208H220Z"/>');
    for (const [x, y, dir] of [
      [194.5, 206, 1],
      [279, 204, -1]
    ]) {
      const line = `M1 ${2 + t * 2}Q14 ${-3 + 12 * t} 28 ${1 + t * 4}`;
      face.add(
        x,
        y,
        `<g transform="scale(${dir} 1)">
    <path d="${line}L30 ${3 + t * 4}V-6L24 -7L10 -7L4 -9L0 -5L-1 2Z" fill="#f6ddd0"/>
    <path d="${line} Q18 ${1 + 12 * t} 3 ${5 + t * 2}L-1 ${2 + t * 2}Z" fill="#1e1520"/>
    <path stroke="#1e1520" stroke-width="1.85" d="M5 ${3 + 2 * t}l-4 ${t ? 2 : -3}"/>
    <circle cx="${dir === 1 ? 16 : 21}" cy="${6 + 4 * t}" r="${t ? 1.55 : 0}" fill="#f8fcff"/></g>`
      );
    }
  }
  if (k >= 49 && k < 52) {
    face.add(260, 210, `<path d="M-16 3Q-10 -7 11 -9L16 -4L17 0L12 3Z" fill="#f6dcd0"/>`);
    sleepingLash(face, 203, 216, 1);
    sleepingLash(face, 259, 213, -1);
  }
  const smile = 1 - ramp(36, 55, k);
  const open = 3.9 * (1 - ramp(7, 14, k)) + 2.8 * ramp(18, 25, k) * (1 - ramp(25, 32, k));
  const w = k < 19 ? lerp(9.8, 6.4, ramp(7, 19, k)) : 4 + 2.1 * smile;
  face.clear(x, y, k <= 15 ? 14 : k < 22 ? 11 : 8.5, k <= 15 ? 8 : 6);
  face.smile(x + 0.4, y + 0.2, w, open, 1.2 + 1.55 * smile, k >= 52 ? -5 : 0, 1.6);
}

// Use the first fully open drawing from the same take, registered against
// the two eye corners. Feather only the edges, never the central ink.
const donors = new Map();
async function borrow(face, take, key, cx, cy, x, y, w, h) {
  const id = take * 1000 + key;
  if (!donors.has(id)) donors.set(id, await sharp(cell(take, key)).ensureAlpha().raw().toBuffer());
  const from = donors.get(id);
  for (let j = -h; j <= h; j++)
    for (let i = -w; i <= w; i++) {
      const d = Math.hypot(i / w, j / h);
      if (d >= 1) continue;
      const mix = 1 - ramp(0.8, 1, d);
      const a = face.index(x + i, y + j),
        b = face.index(cx + i, cy + j);
      for (let ch = 0; ch < 3; ch++)
        face.data[a + ch] = Math.round(lerp(face.data[a + ch], from[b + ch], mix));
    }
}
async function surprised(face, k) {
  if (k <= 70) {
    const [dx, dy] = pose(
      [
        [45, 2, -1],
        [46, 1, -9],
        [47, 0, -7],
        [48, 1, -6],
        [49, 0, -5],
        [50, 0, -3],
        [51, 0, -1],
        [70, 0, 0]
      ],
      k
    );
    for (const [x, y] of [
      [145, 245],
      [206, 247]
    ])
      await borrow(face, 15, 71, x, y, x + dx, y + dy, 18, 17);
    // Let the gaze follow the lift of her hands, then settle on the
    // exact donor pose. Keep the original blush below the eyes.
    const glance = -1.5 * ramp(47, 53, k) * (1 - ramp(60, 71, k));
    if (glance !== 0) {
      face.src.set(face.data);
      face.gaze(147 + dx, 246 + dy, glance);
      face.gaze(209 + dx, 247 + dy, glance);
    }
  }
  if (k === 92) {
    await borrow(face, 15, 91, 158, 225, 163, 211, 20, 18);
    await borrow(face, 15, 91, 223, 225, 225, 210, 20, 18);
    face.clear(191, 245, 8, 5);
    face.smile(192, 245, 4, 0, -2.9, 0, 1.85);
  }
}

// The turn is a wink. Reconnect the lower edge of the lash to the cheek
// where the source left a bright crescent with no iris beneath it.
function sideWink(face, k) {
  if (k >= 29) {
    const line = [191, 193, 198, 204, 209, 212, 212, 209, 205, 200, 197, 194, 192, 192, 192][k - 29];
    const x = k === 29 ? 213 : k > 41 ? 214 : 215;
    face.add(
      x,
      line,
      `<defs><linearGradient id="wink" x1="0%" x2="15%" y1="0%" y2="100%">
    <stop stop-color="#f6ddd2"/><stop offset=".6" stop-color="#f6d5ca"/><stop offset="1" stop-color="#f0bdb6"/></linearGradient></defs>
    <path fill="url(#wink)" d="M-12 -2Q0 -14 8 -8L10 5L5 6L-11 4Z"/>
    <path d="M-12 -2Q-2 -10 10 -5L13 -7L10 1Q7 2 9 1Q2 -6 -12 -2" fill="#130f17"/>
    <path d="M7 -3l3 -5" stroke="#211720" stroke-width="1.8"/>`
    );
  } else if (k >= 24) {
    const [lx, ly, rx, ry] = pose(
      [
        [24, 202, 199, 249, 196],
        [25, 197, 199, 244, 194],
        [26, 194, 196, 238, 193],
        [27, 192, 194, 235, 190],
        [28, 190, 193, 232, 189]
      ],
      k
    );
    for (const [x, y, dir] of [
      [lx, ly, 1],
      [rx, ry, -1]
    ]) {
      face.add(
        x,
        y,
        `<g transform="scale(${dir},1)">
      <defs><linearGradient id="cheek${dir}" x1="0%" x2="5%" y1="0%" y2="100%">
      <stop stop-color="#f7ded1"/><stop offset=".59" stop-color="#f7d5c9"/><stop offset="1" stop-color="#f2bfb6"/></linearGradient></defs>
      <path d="${dir === 1 ? 'M-8 -3L-7 -8Q3 -12 9 -5L10 5Q6 9 -4 9L-6 4Z' : 'M-15 4L-16 -6L-13.8 -13Q-2 -16 10 -9L15 -4L10 6Q1 8 -11 6Z'}" fill="url(#cheek${dir})"/>
      <path d="M-9 -1Q-3 -10 7 -5L11 -1Q4 -5 -8 2L-11 -3Z" fill="#17111e"/>
      <path d="M-8 -3L-10 -6" stroke="#201825" stroke-width="1.8"/></g>`
      );
    }
  }
}
// The nod is a sequence of held drawings. The previous lower lip split
// into two separate dots, especially on the three upward beats.
function nod(face, k) {
  const [y] = pose(
    [
      [43, 200],
      [46, 193],
      [49, 202],
      [52, 216],
      [55, 229],
      [58, 223],
      [61, 209],
      [64, 199],
      [67, 196],
      [70, 205],
      [73, 217],
      [76, 228],
      [79, 218],
      [82, 206],
      [85, 197],
      [88, 195],
      [91, 209],
      [94, 220],
      [97, 229],
      [100, 217],
      [103, 204],
      [106, 195],
      [108, 199]
    ],
    k
  );
  face.clear(175.5, y, 12, 6);
  if (k === 43) converge(face, [140, 176, 208, 176], 3.65);
  const down = ramp(193, 229, y);
  face.smile(176, y, 6.9 + down * 1.6, down * 0.5, 3.1 + down, -3, 1.95);
}
function peep(face, k) {
  const [x, y] = pose(
    [
      [18, 222, 225],
      [28, 220.5, 225],
      [31, 220.5, 234],
      [32, 218, 247],
      [34, 218, 251],
      [36, 217, 258],
      [38, 216, 267]
    ],
    k
  );
  face.clear(x, y, 13, 6);
  face.smile(x + 0.5, y, 8.25 - ramp(30, 38, k), 0.9 * ramp(30, 38, k), 3.35, 2, 1.7);
  if (k === 37 || k === 38) face.add(209, 255, '<ellipse rx="2" ry="2" fill="#ae8277"/>');
}
function stretch(face, k) {
  if (k <= 28) {
    const [x, y] = pose(
      [
        [22, 141, 222],
        [25, 131, 241],
        [28, 130, 248]
      ],
      k
    );
    face.clear(x, y, 11, 6);
    face.smile(x, y, 7.5, 0.45, 3.5, -7, 1.95);
  } else if (k >= 92 && k <= 100) {
    const [x, y, tilt] = pose(
      [
        [94, 196, 134, 20],
        [97, 182, 149, 16],
        [100, 172, 162, 11]
      ],
      k
    );
    face.clear(x, y, 10, 6);
    face.smile(x, y, 6, 1.5 * ramp(95, 100, k), 2.6, tilt, 1.85);
  } else if (k >= 113) {
    const [x, y] = pose(
      [
        [115, 154, 193],
        [118, 152, 189],
        [119, 152, 191]
      ],
      k
    );
    face.clear(x, y, 8, 6);
    face.smile(x, y, 4.9, 1.5 * (1 - ramp(113, 117, k)), 2.35, 0, 1.85);
  }
}
async function eat(face, k) {
  if (k === 30 || k === 31) {
    // Keep the chopsticks in front of the cheek. Replace the blue
    // compression specks with the matching blush on the next drawing.
    await borrow(face, 3, 32, 266, 228, 264, 223, 10, 7);
    await borrow(face, 3, 32, 266, 228, 211, 222, 9, 6);
    face.add(273, 224, '<ellipse rx="1.6" ry="2.2" fill="#f1c0b9"/>');
  }
  if (k >= 62 && k <= 83) {
    face.clear(221, 232, 6, 10);
    const chewing = (1 - Math.cos(((k - 62) * Math.PI) / 5)) * 0.5;
    face.pout(220.5 + chewing, 229 + chewing * 2, 1.65 + 0.48 * chewing, 1.1 + 2 * chewing, 8);
  } else if (k >= 84) {
    const [x, y] = pose(
      [
        [85, 223, 233],
        [87, 225, 224],
        [90, 229, 216],
        [91, 229, 216],
        [93, 227, 220],
        [95, 226, 225],
        [97, 224, 237],
        [99, 226, 230],
        [101, 227, 220],
        [105, 229, 217],
        [107, 229, 219],
        [109, 229, 223],
        [111, 228, 232],
        [113, 227, 224],
        [115, 227, 220],
        [118, 229, 217]
      ],
      k
    );
    face.clear(x, y + 0.5, 6, 8.5);
    // Follow the tilt of the nose, not each stray mouth mark in the
    // source. This keeps the bite away from the chin as she swallows.
    const [line] = pose(
      [
        [85, 224],
        [87, 220],
        [89, 216],
        [91, 217],
        [93, 221],
        [95, 227],
        [97, 233],
        [99, 226],
        [101, 221],
        [103, 217],
        [107, 218],
        [109, 222],
        [111, 225],
        [113, 223],
        [115, 220],
        [118, 218]
      ],
      k
    );
    const finish = ramp(108, 118, k);
    if (finish < 0.5) face.pout(x, line, 1.85, 2 + 0.71 * Math.cos((k - 85) * 0.55), 7);
    else face.smile(x, line, 3.7 + 1.1 * finish, 0, 1.45 + finish, -4);
  }
}
function sing(face, k) {
  if ((k >= 64 && k <= 69) || (k >= 80 && k <= 83) || (k >= 94 && k <= 97)) {
    // Keep the vowel timing but give the intervening vowels a lip line
    // and an interior. A white gap on these syllables used to flash.
    const [x, y, w, o, angle] = pose(
      [
        [64, 231, 222, 8, 4, -5],
        [65, 231, 222, 7, 1, -5],
        [67, 228, 221, 7.6, 0.4, -3],
        [69, 223, 224, 9, 5, 4],
        [81, 219, 225, 8.8, 4.6, 8],
        [83, 220, 228, 8.5, 1.9, 5],
        [95, 238, 231, 9.6, 6.4, -14],
        [97, 241, 237, 9.4, 5, -16]
      ],
      k
    );
    face.clear(x, y, 14, 8);
    face.smile(x, y - o * 0.38, w, o, 1.4, angle, 1.92);
  }
}
// Carry her grin through the dip of the head. Keep the hands and their
// contact with the chin at the original depth throughout the reaction.
async function play(face, k) {
  if (k === 57 || k === 58 || k === 62) {
    const from = k === 57 ? 56 : 59;
    const dy = k === 57 ? -7 : k === 58 ? 4 : -2;
    for (const [x, y] of from === 56
      ? [
          [201, 234],
          [254, 231]
        ]
      : [
          [201, 208],
          [254, 205]
        ])
      await borrow(face, 7, from, x, y, x, y + dy, 17, 11);
    if (k === 57 || k === 58) {
      const y = k === 57 ? 241 : 237;
      face.clear(227, y - 2, 10, 5);
      face.pout(227, y, 6.65 + (k - 57) * 0.9, k === 57 ? 5.1 : 6.6, -4);
    }
  }
  if (k >= 76) {
    const y = [
      234, 240, 249, 255, 260, 260, 256, 250, 241, 234, 231, 230, 230, 231, 235, 240, 245, 252, 256, 257, 255,
      252, 246, 238, 233, 229, 229, 230, 231, 238, 245, 249, 253, 258, 257, 253, 247, 241, 234, 231
    ][k - 76];
    // A small smile with two distinct swells, instead of isolated flashes of teeth.
    const open =
      4.7 * (1 - ramp(76, 80, k)) + 1.75 * ramp(84, 92, k) * (1 - ramp(93, 101, k)) + 6.8 * ramp(107, 115, k);
    face.clear(227, y, 14, 7);
    face.smile(227, y - open * 0.4, 8.3 + open * 0.19, open, 3.45, -3, 1.65);
  }
}
function drag(face, k) {
  // A soft intake of breath before the cry and a small pout as it ends.
  if (k === 104 || k === 105) {
    // Finish the lower contour just above the chin.
    face.add(
      276,
      177,
      `<path d="M-8 -1 Q-4 -6 1 -8 C6 -11 9 -5 8 1 C8 5 3 9 -2 8 C-7 8 -10 4 -8 -1Z" fill="#873845" stroke="#25161f" stroke-width="1.7"/>
   <path d="M-7 0Q0 -9 7 -1C7 3 5 7 -2 7Q-9 6 -7 0Z" fill="#d97582"/>`
    );
  }
  if (k === 77 || k === 106) {
    const y = k === 77 ? 166 : 179;
    face.clear(280, y, 9.5, 6.5);
    face.pout(279.5, y, 4.6, 3.3, k === 77 ? 3 : -12);
  }
}
// During the quick step the camera changes direction twice. Keep the
// full-body drawing (including all travel) and register the corresponding
// eyes and mouth of the adjacent sharp drawing at each turning point.
const danceMarks = {
  // Key: left iris x,y, right iris x,y, mouth x,y, reference drawing
  58: [229, 187, 279, 190, 256, 212, 59],
  59: [232, 189, 282, 188, 259, 213],
  64: [244, 225, 293, 222, 271, 250],
  65: [245, 217, 293, 215, 271, 242, 64],
  66: [245, 210, 294, 207, 271, 234, 67],
  67: [246, 201, 294, 199, 272, 227],
  70: [247, 194, 296, 192, 274, 219, 67],
  71: [248, 202, 297, 200, 275, 228, 75],
  72: [249, 212, 298, 210, 276, 237, 75],
  73: [250, 223, 299, 220, 277, 247, 75],
  74: [251, 225, 300, 221, 278, 248, 75],
  75: [251, 218, 300, 217, 278, 242],
  80: [252, 200, 301, 198, 280, 225],
  81: [254, 209, 302, 205, 280, 234, 80],
  82: [256, 218, 304, 215, 282, 244, 80],
  83: [256, 224, 305, 220, 283, 249, 80],
  84: [256, 227, 306, 223, 285, 251, 80],
  104: [184, 222, 235, 225, 205, 249],
  105: [184, 224, 237, 229, 207, 252, 104]
};
function arc(face, x, y, dir, angle, scale = 1) {
  face.add(
    x,
    y,
    `<g transform="scale(${dir * scale} ${scale})"><path fill="#1f1720" d="M-13 1C-9 -6 7 -6 13 2Q2 -2 -12 5L-15 -1Z"/><path stroke="#1f1720" stroke-width="1.8" d="M-8 0L-11 -4"/><path fill="none" stroke="#553036" stroke-width="1.3" d="M2 -6Q8 -6 11 -3"/></g>`,
    angle
  );
}
async function dance(face, k) {
  const marks = danceMarks[k];
  if (marks?.[6]) {
    const source = marks[6],
      p = danceMarks[source];
    for (const i of [0, 2]) await borrow(face, 4, source, p[i], p[i + 1], marks[i], marks[i + 1], 14, 14);
    await borrow(face, 4, source, p[4], p[5], marks[4], marks[5], 15, 12);
  }
  if ([6, 7, 55, 56, 85, 108].includes(k)) {
    const [x, y, op, tilt] = pose(
      [
        [6, 220, 233, 0, 0],
        [7, 222, 229, 6, 0],
        [55, 228, 229, 6, -2],
        [56, 237, 221, 2, 6],
        [85, 285, 237, 3, 2],
        [108, 240, 219, 1, 4]
      ],
      k
    );
    face.clear(x, y, 13, op > 2 ? 9 : 6);
    face.smile(x, y - op * 0.38, 8.9, op, 3.6, tilt, 1.83);
    if (k === 56 || k === 108) {
      const [lx, ly, rx, ry] = k === 56 ? [208, 197, 266, 202] : [209, 196, 266, 200];
      arc(face, lx, ly, 1, 3, 0.87);
      arc(face, rx, ry, -1, 3, 0.82);
    }
    if (k === 55 || k === 85) {
      const [lx, ly, rx, ry] = k === 55 ? [199, 206, 255, 213] : [249, 220, 305, 216];
      arc(face, lx, ly, 1, k === 55 ? 5 : -3, 0.96);
      arc(face, rx, ry, -1, k === 55 ? 6 : -5, 0.9);
    }
  }
}
// Small stars attached to the lead-in of a different take can blink back
// on for just one frame when the winding-up poses are reused in reverse.
function clearSparkle(face, x0, x1, y0, y1) {
  for (let y = y0; y <= y1; ++y) face.data.fill(0, face.index(x0, y), face.index(x1 + 1, y));
}
async function jump(face, k) {
  if (k === 32 || k === 33) clearSparkle(face, 356, 379, 135, 159);
  if (k >= 28 && k <= 35) {
    const [x, y] = pose(
      [
        [29, 211, 260],
        [31, 210, 285],
        [33, 207, 299],
        [35, 208, 304]
      ],
      k
    );
    face.clear(x, y, 12, 6);
    face.smile(x + 0.3, y, 7.55, 1.4 * ramp(33, 37, k), 3.25, 0, 1.75);
  }
  if (k === 74 || k === 75) {
    await borrow(face, 21, 73, 215, 132, 213, 153 + k - 74, 14, 14);
    await borrow(face, 21, 73, 266, 135, 264, 155, 14, 14);
    await borrow(face, 21, 73, 241, 157, 238, 178, 16, 14);
  }
  if (k >= 78 && k <= 81) {
    const [x, y] = pose(
      [
        [79, 233, 282],
        [81, 232, 300]
      ],
      k
    );
    face.clear(x, y, 9, 9);
    face.pout(x, y, 5.9, 6.4, -8);
  }
}
// Soft eye convergence in the wide frontal drawings. Locations refer to
// the original irises so the lashes and the outside edges stay in place.
function converge(face, coords, amount = 2.15) {
  const [x, y, u, v] = coords;
  face.gaze(x, y, amount);
  face.gaze(u, v, -amount);
}
function sit(face, k) {
  if (k >= 24 && k <= 29) {
    clearSparkle(face, 306, 345, 80, 117);
    if (k <= 26) clearSparkle(face, 347, 385, 176, 210);
    const x = k <= 26 ? 157.5 : 142.5,
      y = k <= 26 ? 196.5 : 199;
    face.clear(x, y, 7.5, 8);
    face.smile(x, y, 7.6, 7.5 * ramp(24, 29, k), 3.1, -2, 1.85);
  }
  if (k <= 41 || (k >= 54 && k <= 68)) {
    converge(
      face,
      pose(
        [
          [23, 143, 167, 204, 168],
          [26, 132, 167, 192, 169],
          [29, 116, 170, 176, 171],
          [32, 100, 174, 160, 175],
          [35, 100, 196, 160, 195],
          [38, 100, 223, 159, 221],
          [41, 105, 256, 164, 254],
          [56, 154, 260, 214, 258],
          [59, 160, 256, 221, 253],
          [62, 166, 250, 227, 249],
          [65, 164, 253, 225, 252],
          [68, 160, 258, 220, 256]
        ],
        k
      )
    );
  }
  if (k >= 42) {
    const [x, y] = pose(
      [
        [44, 133, 296],
        [47, 154, 303],
        [50, 164, 295],
        [53, 172, 290],
        [56, 179, 285],
        [59, 186, 282],
        [62, 192, 277],
        [65, 191, 280],
        [68, 186, 284],
        [71, 181, 288],
        [74, 179, 294],
        [77, 178, 296],
        [80, 178, 295],
        [83, 179, 293],
        [86, 180, 291]
      ],
      k
    );
    face.clear(x, y, 7, 5);
    const blink = ramp(41, 47, k);
    face.smile(x, y, 4.3, 2.8 * (1 - blink), 1.3 + 1.25 * blink, -2, 1.7);
  }
}
function yawn(face, k) {
  if (k <= 37) {
    const [x, y] = pose(
      [
        [27, 144, 205],
        [29, 142, 211],
        [31, 139, 219],
        [33, 136, 231],
        [35, 144, 221],
        [37, 153, 215]
      ],
      k
    );
    face.clear(x, y, k < 36 ? 8 : 11, 7);
    const wide = ramp(32, 38, k);
    face.pout(x, y, 3.9 + 4.6 * wide, 1.55 + 5.3 * wide, -5);
  } else if (k >= 70) {
    const [x, y] = pose(
      [
        [71, 170, 189],
        [73, 166, 195],
        [75, 161, 196],
        [77, 158, 201],
        [79, 153, 205],
        [81, 147, 213],
        [83, 147, 211],
        [85, 150, 210],
        [87, 152, 209],
        [89, 154, 208],
        [91, 155, 208],
        [93, 157, 208],
        [103, 158, 208]
      ],
      k
    );
    if (k <= 71) {
      face.clear(x, y, 11, 9);
      face.pout(x, y, 7, 5.4, 9);
    } else {
      face.clear(x, y, 7, 5);
      face.smile(x, y, 4.2, 0, -1.65, 4, 1.8);
    }
  }
}
function thinking(face, k) {
  if (k > 76) return;
  const [x, y] = pose(
    [
      [25, 162, 201],
      [28, 166, 199],
      [29, 158, 201],
      [31, 155, 199],
      [34, 153, 205],
      [37, 152, 201],
      [40, 153, 202],
      [43, 152, 201],
      [76, 151.5, 200.5]
    ],
    k
  );
  face.clear(x - 2, y - 1.4, 9.3, 8.5);
  face.pout(x, y, 3.15, 4.1 + 1.05 * (1 - ramp(25, 40, k)), -30);
}
function stomp(face, k) {
  if (k >= 26 && k <= 28) {
    converge(face, [143, 161, 203, 163], 2.6);
    return;
  }
  if (k <= 55) {
    const [lx, ly] = pose(
      [
        [33, 134, 200],
        [35, 135, 194],
        [37, 135, 192],
        [53, 135, 190],
        [55, 131, 184]
      ],
      k
    );
    converge(face, [lx, ly, lx + 60, ly], 2.05);
  }
  if (k <= 59 || k >= 102) {
    const [x, y] = pose(
      [
        [33, 162, 233],
        [35, 163, 224],
        [37, 162, 221],
        [53, 162, 219],
        [55, 160, 212],
        [57, 156, 202],
        [59, 154, 194],
        [103, 173, 219],
        [105, 174, 222],
        [107, 175, 216],
        [114, 174, 213]
      ],
      k
    );
    const r = k > 100 ? 1 - ramp(104, 114, k) : ramp(51, 60, k);
    face.clear(x, y, 10, 7);
    face.smile(x, y, 4.6 + 1.6 * r, 0, -2.4 - 1.45 * r, 1, 1.95);
  }
}
async function tumble(face, k) {
  if (k === 25) {
    await borrow(face, 18, 22, 166, 150, 170, 218, 17, 15);
    await borrow(face, 18, 22, 228, 159, 231, 228, 16, 15);
  }
  if (k <= 4 || (k >= 11 && k <= 22) || k >= 98) {
    const coords = pose(
      [
        [2, 142, 178, 210, 180],
        [4, 144, 180, 209, 181],
        [13, 144, 182, 208, 184],
        [16, 150, 159, 214, 165],
        [19, 158, 152, 221, 159],
        [22, 165, 150, 227, 159],
        [100, 155, 290, 218, 285],
        [103, 158, 284, 223, 279],
        [120, 162, 281, 226, 277]
      ],
      k
    );
    converge(face, coords, k < 5 ? 3.6 : 2.85);
  }
  if (k <= 4) {
    const y = k < 2 ? 203 : 206;
    face.clear(178, y, 11, 6);
    face.smile(178, y, 6.65, 0, 2.9, -2, 1.85);
  } else if (k >= 20 && k <= 22) {
    face.clear(186, 182, 6, 5);
    face.pout(186, 182, 2.6, 3.15, 12);
  } else if (k >= 25 && k <= 97) {
    const [x, y] = pose(
      [
        [25, 195, 252],
        [28, 202, 302],
        [31, 190, 311],
        [34, 179, 317],
        [37, 174, 323],
        [40, 167, 330],
        [43, 165, 334],
        [46, 167, 332],
        [64, 167, 330],
        [67, 169, 327],
        [70, 171, 324],
        [73, 173, 322],
        [76, 175, 321],
        [82, 178, 322],
        [91, 180, 321],
        [94, 181, 319],
        [97, 184, 317]
      ],
      k
    );
    face.clear(x, y, 7, 6);
    const landing = 1 - ramp(28, 32, k);
    if (k < 68 || k >= 92) face.pout(x, y, 2.75 + 1.35 * landing, 1.9 + 2.15 * landing, -5);
    else face.smile(x, y, 3.95, 0, -1.8, -2, 1.8);
  }
  // The startled stare loses both catchlights during the fall. Introduce a
  // very small reflection as the eyes open and follow each drooping lid.
  if (k >= 44 && k <= 91) {
    const [x, y, u, v] = pose(
      [
        [46, 137, 308, 193, 305],
        [64, 137, 305, 194, 303],
        [67, 139, 301, 196, 300],
        [70, 142, 297, 199, 297],
        [73, 144, 294, 201, 296],
        [76, 146, 292, 203, 294],
        [79, 147, 299, 204, 296],
        [85, 146, 302, 204, 295],
        [91, 146, 303, 203, 294]
      ],
      k
    );
    const glint = 1.6 + 1.05 * ramp(45, 54, k) * (1 - ramp(76, 82, k));
    for (const [a, b] of [
      [x, y],
      [u, v]
    ]) {
      face.add(a + 2, b - (k < 77 ? 2.5 : 0.75), `<circle r="${glint}" fill="#f0f4ff"/>`);
    }
  }
}
// Keep the original skipping gait and cheek creases. Let the open laugh
// settle into a small smile for one step, with both corners following the
// mouth in this take. The tongue is a single pink area below the nose.
function walkSmile(face, k) {
  const laugh = 1 - ramp(52, 63, k) + ramp(68, 79, k);
  if (laugh >= 1) return;
  let left = 320,
    right = 0,
    top = 260,
    bottom = 0;
  for (let y = 205; y < 260; y++)
    for (let x = 293; x < 320; x++) {
      const p = face.index(x, y),
        r = face.src[p],
        g = face.src[p + 1],
        b = face.src[p + 2];
      if (r > 124 && g < 157 && b < 176 && r - g > 48 && r - b > 38 && b >= g && face.src[p + 3] > 223) {
        left = Math.min(left, x);
        right = Math.max(right, x);
        top = Math.min(top, y);
        bottom = Math.max(bottom, y);
      }
    }
  if (right - left < 10 || right - left > 16 || bottom - top < 8 || bottom - top > 15)
    throw Error('Check the walk mouth at ' + k);
  const x = (left + right) / 2 + 0.25,
    y = (top + bottom) / 2 - 0.55;
  face.clear(x, y, 11.6, 10.3);
  const upper = -1.85 - 5.1 * laugh;
  const path = `M-8 ${upper} Q0 ${5.4 - 10 * laugh} 8 ${upper}`;
  const lip = path + `C 6.6 ${3 + 11 * laugh} -6.6 ${3 + 11 * laugh} -8 ${upper}Z`;
  const fill =
    laugh > 0.08
      ? `<clipPath id="lip"><path d="${lip}"/></clipPath>
    <path d="${lip}" fill="#773140"/>
    <path d="M-9 -1Q0 -4 9 .4V12H-9Z" clip-path="url(#lip)" fill="#c66980"/>`
      : '';
  face.add(
    x,
    y,
    fill + `<path d="${laugh > 0.08 ? lip : path}" fill="none" stroke="#4b2430" stroke-width="1.95"/>`,
    13
  );
}
async function turn(face, k) {
  if (k >= 43) {
    walkSmile(face, k);
    return;
  }
  // Just the pickup of the side step. Walking starts at source 43.
  await borrow(face, 2, 22, 293, 201, 275, 223, 15, 10);
  face.clear(253, 242, 11, 6);
  face.smile(253, 242, 7, 1.5 + k - 20, 2.9, 6, 1.8);
}
// The bottom dock has its own 198 x 145 drawing and palette.
function dockSmile(face, k) {
  const [x, y, tilt] = pose(
    [
      [5, 120.5, 114, -16],
      [8, 118.5, 117, -10],
      [11, 117, 119, -4],
      [14, 116, 120, 0],
      [17, 114, 121, 3],
      [20, 112, 121, 5],
      [39, 111, 121, 7]
    ],
    k
  );
  face.clear(x, y, 4.5, 4);
  if (k <= 5) face.pout(x, y, 1.2, 1.55, 14);
  else face.smile(x, y, 3.6, 0.25, 1.4, tilt, 1.25);
}
const corrections = new Map([
  [2, turn],
  [3, eat],
  [4, dance],
  [5, sing],
  [6, rest],
  [7, play],
  [8, drag],
  [10, sit],
  [11, nod],
  [12, stretch],
  [13, yawn],
  [14, thinking],
  [15, surprised],
  [17, stomp],
  [18, tumble],
  [21, jump],
  [23, peep],
  [24, sideWink],
  ['peek-top', dockSmile]
]);
export async function expression(plate, take, k, closed = 0) {
  const draw = corrections.get(take);
  if (!draw || (take === 2 && k > 21 && k < 43)) return plate;
  const face = new Face(await plate.ensureAlpha().raw().toBuffer({ resolveWithObject: true }));
  await draw(face, k, closed);
  return face.finish();
}
