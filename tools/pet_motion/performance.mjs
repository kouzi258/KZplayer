import { clips } from './timeline.mjs';
// Independent pose, gaze and expression tracks. All time is normalized to the
// current shot. Rendering a frame in isolation must give the same drawing.
const { sin, cos, min, max, PI } = Math;
const tau = PI * 2;
function ease(x) {
  x = min(1, max(0, x));
  return x * x * (3 - 2 * x);
}
function rise(t, a, b) {
  return ease((t - a) / (b - a));
}
function beat(t, a, b, c, d) {
  return rise(t, a, b) * (1 - rise(t, c, d));
}
function blink(t, at, w) {
  return beat(t, at - 0.44 * w, at - 0.06 * w, at + 0.08 * w, at + 0.56 * w);
}
function windowed(t, at, width) {
  return max(0, min(1, (t - at) / width));
}
// Cubic Hermite interpolation. Continue through a passing pose and stop
// only at a change of direction. No overshoot between planted contacts.
function path(t, ...keys) {
  const last = keys.length - 2;
  if (t <= keys[0]) return keys[1];
  if (t >= keys[last]) return keys[last + 1];
  const slope = (i) => (keys[i + 3] - keys[i + 1]) / (keys[i + 2] - keys[i]);
  function velocity(i) {
    if (i === 0 || i === last) return 0;
    const a = slope(i - 2),
      b = slope(i);
    return a * b <= 0 ? 0 : (2 * a * b) / (a + b);
  }
  let k = 0;
  while (t > keys[k + 2]) k += 2;
  const h = keys[k + 2] - keys[k];
  const u = (t - keys[k]) / h;
  return (
    keys[k + 1] +
    (keys[k + 3] - keys[k + 1]) * ease(u) +
    h * u * (1 - u) * ((1 - u) * velocity(k) - u * velocity(k + 2))
  );
}
const arm = (arm = 17, elbow = 5, wrist = 1, grip = 'open') => ({ arm, elbow, wrist, grip });
function rest() {
  return {
    left: arm(),
    right: arm(),
    effects: [],
    blink: 0,
    wink: 0,
    lid: 0,
    joy: 0,
    lookX: 0,
    lookY: 0,
    alert: 0,
    brow: 0,
    ask: 0,
    blush: 0,
    smile: 0,
    o: 0,
    frown: 0,
    puff: 0,
    shift: 0,
    drop: 0,
    lean: 0,
    tilt: 0,
    chinX: 0,
    chinY: 0,
    footL: 0,
    footR: 0,
    liftL: 0,
    liftR: 0,
    toeL: 0,
    toeR: 0,
    seated: 0,
    skirt: 0,
    curl: 0,
    bounce: 0,
    tail: 0,
    tailX: 0,
    fin: 0,
    sprout: 0
  };
}
function effect(m, t, at, length, x, y, kind = 'spark') {
  if (t > at && t < at + length) m.effects.push([x, y, windowed(t, at, length), kind]);
}
function idle(m, t) {
  const p = tau * t;
  const breath = 1 - cos(2 * p);
  const notice = beat(t, 0.085, 0.17, 0.3, 0.416);
  const shy = beat(t, 0.495, 0.61, 0.747, 0.864);
  const rock = path(t, 0, 0, 0.17, -14, 0.26, -19, 0.45, 5, 0.625, 24, 0.74, 20, 0.86, -7, 1, 0);
  m.drop =
    4 * breath +
    path(
      t,
      0,
      0,
      0.11,
      5,
      0.16,
      -7,
      0.28,
      -2,
      0.35,
      10,
      0.46,
      0,
      0.54,
      7,
      0.635,
      -6,
      0.743,
      -3,
      0.815,
      9,
      1,
      0
    );
  m.shift = rock;
  m.lean = rock * 0.106;
  m.tilt = path(
    t,
    0,
    0,
    0.12,
    1,
    0.192,
    -6.5,
    0.255,
    -5,
    0.36,
    2,
    0.49,
    0,
    0.595,
    8,
    0.66,
    6,
    0.72,
    4,
    0.82,
    -2,
    1,
    0
  );
  m.chinX = -5 * notice + 5 * shy;
  m.chinY = 1.5 * breath - 6 * notice + 7 * shy;
  m.lookX = path(
    t,
    0,
    0,
    0.068,
    0,
    0.09,
    -10,
    0.231,
    -9,
    0.256,
    -3,
    0.34,
    1,
    0.44,
    0,
    0.49,
    9,
    0.555,
    8,
    0.586,
    1,
    0.766,
    0,
    0.827,
    -3,
    1,
    0
  );
  m.lookY = -5 * notice + path(t, 0.34, 0, 0.51, 5, 0.62, -2, 0.82, 1, 1, 0);
  m.ask = notice - shy * 0.5;
  m.alert = 0.44 * notice;
  m.blink = blink(t, 0.322, 0.031) + blink(t, 0.367, 0.022) + blink(t, 0.806, 0.032);
  m.joy = shy;
  m.o = 0.65 * beat(t, 0.127, 0.161, 0.228, 0.299);
  m.smile = beat(t, 0.48, 0.592, 0.642, 0.777) * 0.55;
  m.wink = -beat(t, 0.604, 0.625, 0.657, 0.694);
  m.blush = 0.87 * beat(t, 0.546, 0.623, 0.752, 0.859);
  const hand = path(
    t,
    0,
    0,
    0.49,
    0,
    0.535,
    -0.04,
    0.597,
    1,
    0.631,
    0.96,
    0.701,
    1,
    0.75,
    0.84,
    0.825,
    0,
    1,
    0
  );
  m.left = arm(
    17 - 10 * hand - 2 * notice + breath,
    5 - 124 * hand,
    -13 * hand + 1,
    hand > 0.3 ? 'fist' : 'open'
  );
  m.right = arm(17 + 5 * shy + 2 * notice + breath * 1.8, 5 + 10 * shy - 9 * notice, 1 - 8 * notice);
  m.liftL = 19 * shy;
  m.toeL = -7 * shy;
  m.skirt = rock * 0.09;
  m.tail = 10 * sin(2 * p) - 11 * notice - 9 * shy + 7 * shy * sin(p * 6);
  m.tailX = 22 * sin(p) - 13 * shy;
  effect(m, t, 0.59, 0.117, 873, 394);
}
function nod(m, t) {
  const first = beat(t, 0.078, 0.21, 0.23, 0.373);
  const second = beat(t, 0.398, 0.51, 0.548, 0.68);
  const dip = first + 0.83 * second;
  const agree = beat(t, 0.034, 0.187, 0.688, 0.96);
  const smile = beat(t, 0.25, 0.377, 0.7, 0.89);
  m.shift = path(t, 0, 0, 0.19, -13, 0.36, 4, 0.52, 10, 0.68, 14, 1, 0);
  m.drop = path(t, 0, 0, 0.07, -10, 0.21, 32, 0.335, -4, 0.397, -9, 0.521, 23, 0.65, -9, 0.8, 4, 1, 0);
  m.chinY = 24 * dip - 6 * agree;
  m.lean = m.shift * 0.19;
  m.tilt = path(t, 0, 0, 0.18, -4, 0.39, 2, 0.55, 0, 0.686, 6, 0.78, 4, 1, 0);
  m.lookY = 6 * dip - 4 * smile;
  m.lookX = 4 * smile;
  m.blink = beat(t, 0.116, 0.18, 0.248, 0.311) + beat(t, 0.43, 0.48, 0.56, 0.623);
  m.joy = agree;
  m.blush = 0.6 * agree;
  m.smile = 0.22 * first + 0.74 * smile;
  m.left = arm(17 - 9 * agree, 5 - 110 * agree - 12 * dip, 1 - 12 * agree, agree > 0.31 ? 'fist' : 'open');
  m.right = arm(17 + 11 * dip + 4 * smile, 5 + 9 * first - 11 * second, 1 - 9 * dip);
  m.tail = -16 * dip + 10 * sin(tau * t);
  m.bounce = 4 * dip;
}
function welcome(m, t) {
  const raise = path(
    t,
    0,
    0,
    0.08,
    -0.04,
    0.257,
    1,
    0.41,
    0.91,
    0.546,
    1,
    0.687,
    0.88,
    0.76,
    0.77,
    0.923,
    0,
    1,
    0
  );
  const wave = sin(tau * (t - 0.23) * 3.65) * beat(t, 0.13, 0.235, 0.712, 0.852);
  const f = beat(t, 0.04, 0.231, 0.7, 0.946);
  m.drop = path(t, 0, 0, 0.085, 21, 0.228, -14, 0.34, 3, 0.493, -6, 0.64, 1, 0.782, 18, 0.932, -3, 1, 0);
  m.shift = path(t, 0, 0, 0.13, 12, 0.27, -30, 0.538, -22, 0.71, -29, 0.86, 5, 1, 0);
  m.lean = m.shift * 0.142;
  m.tilt = path(t, 0, 0, 0.103, 3, 0.265, -5, 0.35, -1, 0.525, 9, 0.665, 7, 0.811, -4, 1, 0);
  m.left = arm(17 + 71 * raise + 4 * wave, 5 + 46 * raise + 20 * wave, 1 + wave * 25);
  m.right = arm(17 + 28 * f, 5 - 83 * f, 1 + 12 * f, f > 0.4 ? 'fist' : 'open');
  m.liftR = 38 * f + 13 * wave;
  m.toeR = 13 * f;
  m.footR = 18 * f;
  m.lookX = -7 * beat(t, 0.01, 0.08, 0.16, 0.264);
  m.lookY = -5 * f;
  m.blink = blink(t, 0.096, 0.12) + blink(t, 0.806, 0.124);
  m.wink = beat(t, 0.391, 0.466, 0.566, 0.652);
  m.joy = f;
  m.smile = path(t, 0, 0, 0.12, 0.13, 0.274, 0.98, 0.401, 0.32, 0.511, 0.81, 0.705, 0.55, 0.819, 0.13, 1, 0);
  m.blush = 0.9 * f;
  m.tail = 12 * wave - 16 * f;
  m.skirt = 5 * wave;
  m.bounce = 3 * f;
  effect(m, t, 0.158, 0.29, 234, 349);
  effect(m, t, 0.382, 0.331, 925, 448, 'heart');
}

function cheer(m, t) {
  // The first little hop anticipates a higher, one-knee jump.
  const crouch = beat(t, 0, 0.095, 0.116, 0.187) + beat(t, 0.3, 0.372, 0.392, 0.475);
  const flight = (a, b) => {
    const u = windowed(t, a, b - a);
    return 4 * u * (1 - u);
  };
  const up = flight(0.139, 0.321),
    high = flight(0.419, 0.658);
  const hit = beat(t, 0.639, 0.691, 0.7, 0.805);
  const fist =
    beat(t, 0, 0.084, 0.118, 0.25) + beat(t, 0.286, 0.38, 0.4, 0.49) + beat(t, 0.69, 0.78, 0.82, 1);
  const wave = beat(t, 0.12, 0.22, 0.234, 0.379);
  const punch = beat(t, 0.396, 0.526, 0.616, 0.77);
  const active = beat(t, 0, 0.116, 0.814, 1);
  m.drop = 36 * crouch - 31 * up - 40 * high + 38 * hit - 9 * beat(t, 0.71, 0.79, 0.82, 0.928);
  m.shift = path(t, 0, 0, 0.09, -12, 0.227, 13, 0.373, 24, 0.563, -22, 0.699, -27, 0.812, 7, 1, 0);
  m.lean = 3 * wave - 4 * punch + 2 * hit;
  m.tilt = path(t, 0, 0, 0.08, 3, 0.205, 6, 0.353, -4, 0.53, -7, 0.617, -4, 0.757, 6, 0.843, 4, 1, 0);
  m.chinY = 11 * crouch - 7 * high + 11 * hit;
  m.left = arm(
    17 + 95 * wave + 108 * punch + 19 * fist,
    5 + 12 * wave + 14 * punch + 134 * fist,
    1 + 8 * wave - 7 * punch,
    fist > 0.34 ? 'fist' : 'open'
  );
  m.right = arm(
    17 + 77 * wave + 75 * punch + 18 * fist,
    5 + 37 * wave - 43 * punch + 146 * fist,
    1 - 13 * wave + 10 * punch,
    fist > 0.29 || punch > 0.72 ? 'fist' : 'open'
  );
  m.liftL = 62 * up + 44 * high;
  m.liftR = 29 * up + 102 * high;
  m.footL = -35 * up - 12 * high;
  m.footR = 19 * up + 46 * high;
  m.toeL = -16 * up - 3 * high;
  m.toeR = 4 * up + 21 * high;
  m.skirt = 4 * wave - 6 * punch;
  m.bounce = 8 * (up + high);
  m.tail = 13 * wave - 25 * punch + 8 * hit + 6 * sin(tau * t * 3);
  m.tailX = 27 * punch - 25 * hit;
  m.joy = active;
  m.blink = blink(t, 0.1, 0.081) + beat(t, 0.156, 0.201, 0.269, 0.317) + beat(t, 0.46, 0.515, 0.669, 0.741);
  m.lookY = -6 * high - 4 * fist;
  m.lookX = 6 * wave - 5 * punch;
  m.smile = path(
    t,
    0,
    0,
    0.1,
    0.2,
    0.202,
    0.93,
    0.316,
    0.38,
    0.386,
    0.09,
    0.488,
    0.95,
    0.56,
    1,
    0.699,
    0.36,
    0.787,
    0.74,
    0.866,
    0.39,
    1,
    0
  );
  m.blush = active;
  effect(m, t, 0.175, 0.21, 953, 360);
  effect(m, t, 0.422, 0.337, 148, 322);
  effect(m, t, 0.482, 0.28, 880, 195);
  effect(m, t, 0.7, 0.221, 956, 507, 'heart');
}
function dance(m, t, side = false) {
  const p = t * tau;
  // Four weight transfers, with an extra tap on the second bar.
  const sway = sin(p * 2);
  const kickL = beat(t, 0, 0.123, 0.144, 0.243) + beat(t, 0.497, 0.607, 0.622, 0.707);
  const kickR = beat(t, 0.245, 0.371, 0.383, 0.497) + beat(t, 0.719, 0.846, 0.87, 1);
  const tap = beat(t, 0.648, 0.689, 0.71, 0.76);
  const reach = beat(t, 0.032, 0.1, 0.16, 0.26);
  const answer = beat(t, 0.26, 0.336, 0.398, 0.503);
  const cross = beat(t, 0.442, 0.523, 0.56, 0.656);
  const pose = beat(t, 0.666, 0.782, 0.865, 0.992);
  const bop = sin(p * 4);
  const pulse = 1 - cos(p * 4);
  const weight = side ? 64 : 43;
  m.shift = weight * sway + 8 * tap;
  m.drop = 9 - 10 * pulse + 5 * bop + 12 * cross + 13 * tap - 6 * pose;
  m.lean = (side ? 4 : 3.3) * sway + 1.2 * sin(p * 4);
  m.tilt = path(
    t,
    0,
    -2,
    0.089,
    5,
    0.159,
    3,
    0.271,
    -2,
    0.365,
    -7,
    0.474,
    3,
    0.55,
    6,
    0.693,
    -1,
    0.798,
    -8,
    0.878,
    -5,
    1,
    -2
  );
  m.chinX = 6 * sway;
  m.chinY = 5 * sin(4 * p - 0.72) + 5 * cross;
  m.skirt = -6 * sway - 2 * bop;
  m.curl = 3 * sin(p * 2 - 0.61);
  m.bounce = 3 * pulse;
  m.tail = -16 * sin(p * 2 - 0.88) + 7 * sin(p * 4 - 0.62) - 8 * pose;
  m.tailX = 18 * sin(p * 2 - 1.25);
  m.liftL = (side ? 37 : 65) * kickL + 16 * tap;
  m.liftR = (side ? 36 : 62) * kickR;
  m.toeL = -14 * kickL + 8 * tap;
  m.toeR = 16 * kickR;
  m.footL = -34 * kickL + 14 * tap;
  m.footR = 31 * kickR;
  if (side) {
    const stepL = beat(t, 0.182, 0.28, 0.392, 0.51);
    const stepR = beat(t, 0.43, 0.58, 0.686, 0.79);
    m.footL -= 56 * stepL;
    m.footR += 56 * stepR;
    m.liftL += 15 * beat(t, 0.175, 0.234, 0.261, 0.33);
    m.liftR += 18 * beat(t, 0.431, 0.48, 0.524, 0.58);
    m.left = arm(
      30 + 53 * reach + 9 * bop + 41 * cross,
      5 + 31 * reach - 53 * answer + 56 * pose - 46 * cross,
      2 + 11 * sway
    );
    m.right = arm(
      25 + 65 * answer - 7 * bop + 48 * pose,
      12 + 4 * answer - 59 * reach + 33 * pose,
      1 - 14 * sway
    );
    m.tilt -= 4 * sway;
    m.wink = beat(t, 0.306, 0.355, 0.391, 0.433);
    m.blink = blink(t, 0.192, 0.061) + beat(t, 0.699, 0.747, 0.831, 0.9);
    m.lookX = -10 * sway;
  } else {
    m.left = arm(
      33 + 77 * reach + 9 * answer - 29 * cross + 47 * pose,
      12 + 13 * reach - 98 * answer - 124 * cross + 32 * pose,
      6 - 16 * reach + 7 * answer,
      pose > 0.72 ? 'peace' : cross > 0.26 ? 'fist' : 'open'
    );
    m.right = arm(
      42 + 2 * reach + 64 * answer - 32 * cross + 1 * pose,
      15 - 107 * reach + 7 * answer - 129 * cross + 136 * pose,
      -4 + 17 * answer - 9 * pose,
      pose > 0.31 || cross > 0.28 ? 'fist' : 'open'
    );
    m.blink = blink(t, 0.237, 0.05) + beat(t, 0.463, 0.5, 0.564, 0.599);
    m.wink = -beat(t, 0.745, 0.79, 0.85, 0.91);
    m.lookX = path(
      t,
      0,
      0,
      0.078,
      -8,
      0.145,
      -7,
      0.258,
      6,
      0.364,
      8,
      0.46,
      0,
      0.574,
      -1,
      0.707,
      -7,
      0.819,
      0,
      1,
      0
    );
    effect(m, t, 0.045, 0.124, 236, 330);
    effect(m, t, 0.283, 0.133, 924, 341);
    effect(m, t, 0.737, 0.194, 152, 377);
  }
  m.lookY = -4 * reach - 5 * answer + 4 * cross;
  m.smile = path(
    t,
    0,
    0.33,
    0.11,
    0.94,
    0.222,
    0.27,
    0.347,
    0.76,
    0.454,
    0.16,
    0.531,
    0.85,
    0.685,
    0.2,
    0.787,
    0.9,
    0.843,
    0.67,
    1,
    0.33
  );
  m.joy = 0.78 + 0.22 * pose;
  m.blush = 0.3 + 0.66 * pose + 0.35 * cross;
}
function handWave(m, t) {
  // A wrist-led wave, then a two-handed reply on the other side.
  const p = t * tau;
  const left = beat(t, 0, 0.104, 0.395, 0.55);
  const right = beat(t, 0.443, 0.561, 0.812, 0.991);
  const small = beat(t, 0.599, 0.688, 0.76, 0.896);
  const wave = sin(5 * p - 0.6);
  const reply = sin(6 * p + 0.2);
  m.left = arm(
    22 + 58 * left + 19 * small + 5 * wave * left,
    10 + (53 + 19 * wave) * left + 123 * small,
    3 + 24 * left * wave,
    small > 0.3 ? 'fist' : 'open'
  );
  m.right = arm(
    22 + 22 * left + 64 * right,
    10 - 78 * left + right * (46 - 18 * reply),
    3 - 25 * right * reply
  );
  m.drop = 6 * sin(5 * p) + 9 * cos(p * 2);
  m.shift = -32 * sin(p);
  m.lean = -4 * sin(p);
  m.tilt = 6 * sin(p) + 2 * sin(3 * p);
  m.liftR = 37 * left;
  m.liftL = 29 * right;
  m.footR = 13 * left;
  m.footL = -15 * right;
  m.toeR = 13 * left;
  m.toeL = -12 * right;
  m.tail = 13 * sin(3 * p) - 9 * left;
  m.skirt = 4 * sin(2 * p);
  m.bounce = 3 * sin(5 * p);
  m.lookX = -7 * left + 8 * right;
  m.blink = blink(t, 0.131, 0.065) + beat(t, 0.295, 0.334, 0.385, 0.448) + blink(t, 0.544, 0.063);
  m.wink = beat(t, 0.673, 0.733, 0.793, 0.849);
  m.blush = 0.78 * small + 0.42 * left;
  m.smile = 0.24 + 0.36 * (left + right) + 0.19 * wave;
  m.joy = 0.96;
  effect(m, t, 0.626, 0.216, 940, 301, 'heart');
}
function entrance(m, t) {
  const dip = beat(t, 0, 0.21, 0.28, 0.547);
  const up = beat(t, 0.231, 0.517, 0.634, 0.949);
  m.drop = 12 + 27 * dip - 33 * up;
  m.tilt = -3 - 6 * dip + 10 * up;
  m.shift = -19 * dip + 18 * up;
  m.lean = 3 * up;
  m.chinY = 6 + 12 * dip - 13 * up;
  m.left = arm(17 + 24 * dip + 80 * up, 5 - 41 * dip + 24 * up, 1 + 11 * up);
  m.right = arm(17 + 16 * dip + 65 * up, 5 - 29 * dip - 1 * up, 1 - 12 * up);
  m.liftL = 52 * up;
  m.toeL = -11 * up;
  m.footL = -22 * up;
  m.tail = -20 * up + 14 * dip;
  m.bounce = 6 * up;
  m.smile = 0.18 * dip + 0.87 * up;
  m.joy = up;
  m.blink = beat(t, 0.129, 0.226, 0.313, 0.441);
  m.blush = 0.6 * up;
  effect(m, t, 0.397, 0.295, 887, 271);
}
function finish(m, t) {
  const sweep = beat(t, 0.01, 0.182, 0.214, 0.519);
  const curtsy = beat(t, 0.33, 0.531, 0.577, 0.808);
  const proud = beat(t, 0.56, 0.732, 0.802, 1);
  m.drop = path(t, 0, 9, 0.18, -15, 0.347, 4, 0.563, 46, 0.758, -6, 0.893, 6, 1, 0);
  m.shift = -30 * sweep + 16 * curtsy;
  m.tilt = -6 * sweep + 4 * curtsy + 5 * proud;
  m.lean = m.shift * 0.085;
  m.chinY = 19 * curtsy - 5 * proud;
  m.left = arm(17 + 71 * sweep + 21 * curtsy, 5 + 31 * sweep - 18 * curtsy, 1 + 12 * sweep);
  m.right = arm(17 + 46 * sweep + 16 * curtsy, 5 - 25 * sweep - 17 * curtsy, 1 - 8 * sweep);
  m.liftR = 43 * sweep;
  m.footR = 21 * sweep;
  m.toeR = 14 * sweep;
  m.skirt = 6 * sweep - 3 * curtsy;
  m.bounce = 6 * curtsy;
  m.tail = -14 * sweep + 8 * curtsy - 13 * proud;
  m.blink = beat(t, 0.342, 0.445, 0.611, 0.732);
  m.smile = 0.77 * sweep + 0.19 * curtsy + 0.27 * proud;
  m.joy = 0.86 * curtsy;
  m.blush = 0.64 * curtsy + 0.58 * proud;
}

function peek(m, t) {
  // Notice something at eye level, duck and steal a second look.
  const crouch = beat(t, 0.088, 0.342, 0.69, 0.918);
  const lean = path(
    t,
    0,
    0,
    0.139,
    -0.24,
    0.299,
    -1,
    0.411,
    -0.77,
    0.589,
    1,
    0.666,
    0.89,
    0.827,
    -0.26,
    1,
    0
  );
  const wave = beat(t, 0.421, 0.578, 0.685, 0.783);
  m.shift = lean * 49;
  m.lean = lean * 5;
  m.tilt = lean * 8 + 4 * wave;
  m.drop = 120 * crouch + path(t, 0, 0, 0.06, -8, 0.336, 7, 0.392, -8, 0.664, 4, 0.882, -13, 1, 0);
  m.chinY = 10 * crouch - 7 * wave;
  m.chinX = 8 * lean;
  m.lookX = path(t, 0, 0, 0.062, -8, 0.316, -9, 0.39, 8, 0.578, 10, 0.642, 0, 0.824, 3, 1, 0);
  m.lookY = -6 * crouch;
  m.lid = 0.28 * beat(t, 0.282, 0.318, 0.374, 0.446);
  m.alert = 0.63 * beat(t, 0.396, 0.514, 0.611, 0.712);
  m.ask = lean;
  m.blink = blink(t, 0.179, 0.107) + blink(t, 0.789, 0.088);
  m.left = arm(
    17 + 54 * crouch - 42 * wave,
    5 - 14 * crouch + 150 * wave,
    1 + 12 * wave,
    wave > 0.45 ? 'fist' : 'open'
  );
  m.right = arm(17 + 34 * crouch + 11 * wave, 5 + 43 * wave, 1 - 14 * wave);
  m.tail = -26 * crouch + 8 * lean + 6 * sin(3 * tau * t);
  m.bounce = 6 * crouch;
  m.skirt = -3 * lean;
  m.o = 0.79 * beat(t, 0.074, 0.164, 0.337, 0.418);
  m.smile = beat(t, 0.463, 0.555, 0.776, 0.961) * 0.73;
  m.blush = wave;
  m.joy = wave;
}
function startled(m, t) {
  const jump = beat(t, 0.046, 0.134, 0.16, 0.272);
  const shield = beat(t, 0.018, 0.147, 0.36, 0.553);
  const recover = beat(t, 0.302, 0.58, 0.734, 0.943);
  const shake = shield * sin(t * 7 * tau);
  const breathe = beat(t, 0.629, 0.721, 0.741, 0.87);
  m.drop = path(
    t,
    0,
    0,
    0.048,
    9,
    0.131,
    -34,
    0.26,
    31,
    0.332,
    13,
    0.443,
    21,
    0.59,
    -9,
    0.728,
    12,
    0.892,
    -3,
    1,
    0
  );
  m.shift = path(t, 0, 0, 0.143, -29, 0.337, -19, 0.528, 14, 0.812, -5, 1, 0) + 5 * shake;
  m.lean = 3 * recover - 5 * jump;
  m.tilt = 3 * shake - 6 * shield + 7 * recover;
  m.liftL = 66 * jump;
  m.liftR = 34 * jump;
  m.toeL = -16 * jump;
  m.footL = -29 * jump;
  m.footR = 18 * jump;
  m.chinY = 10 * shield - 6 * recover + 9 * breathe;
  m.tail = 18 * jump - 28 * shield + 11 * recover + 5 * shake;
  m.skirt = 3 * shake;
  m.bounce = 6 * jump;
  m.left = arm(
    17 + 48 * shield - 11 * recover,
    5 + 132 * shield - 112 * recover + 5 * shake,
    1 + 13 * shake,
    recover > 0.4 ? 'fist' : 'open'
  );
  m.right = arm(17 + 36 * shield + 23 * jump, 5 + 151 * shield - 36 * jump - 4 * shake, 1 - 11 * shake);
  m.blink = beat(t, 0.095, 0.158, 0.274, 0.357) + blink(t, 0.435, 0.086) + blink(t, 0.683, 0.106);
  m.lookX = path(t, 0, 0, 0.073, 9, 0.337, 10, 0.465, -8, 0.514, -9, 0.661, 2, 1, 0);
  m.lookY = -6 * shield + 3 * breathe;
  m.o = beat(t, 0, 0.074, 0.349, 0.512) + 0.58 * breathe;
  m.alert = beat(t, 0, 0.046, 0.423, 0.562);
  m.smile = 0.4 * beat(t, 0.777, 0.841, 0.883, 1);
  m.lid = breathe * 0.48;
  m.ask = -recover;
  m.blush = 0.7 * recover;
  effect(m, t, 0.055, 0.32, 903, 264, 'surprise');
  effect(m, t, 0.437, 0.36, 218, 376, 'drop');
}
function stomp(m, t) {
  const annoyed = beat(t, 0, 0.124, 0.804, 1);
  const first = beat(t, 0.106, 0.216, 0.245, 0.318);
  const second = beat(t, 0.373, 0.526, 0.565, 0.637);
  const down = beat(t, 0.283, 0.33, 0.348, 0.433) + beat(t, 0.614, 0.655, 0.683, 0.773);
  const turn = beat(t, 0.67, 0.754, 0.841, 0.986);
  const stamp = first + second;
  m.drop = 36 * down - 7 * first - 14 * second + 6 * turn;
  m.shift = 35 * first - 36 * second - 14 * turn;
  m.lean = 4 * first - 3 * second + 2 * turn;
  m.tilt = -4 * first + 3 * second - 7 * turn + 3 * down;
  m.liftL = 76 * first;
  m.liftR = 106 * second;
  m.footL = -21 * first;
  m.footR = 25 * second;
  m.toeL = -14 * first;
  m.toeR = 18 * second;
  m.chinX = -9 * turn;
  m.chinY = -7 * stamp + 17 * down - 8 * turn;
  m.left = arm(
    17 + 31 * annoyed - 39 * second,
    5 - 85 * annoyed - 41 * second,
    1 + 14 * annoyed,
    annoyed > 0.2 ? 'fist' : 'open'
  );
  m.right = arm(
    17 + 26 * annoyed - 42 * first,
    5 - 87 * annoyed - 39 * first,
    1 + 17 * annoyed,
    annoyed > 0.25 ? 'fist' : 'open'
  );
  m.bounce = 7 * down;
  m.tail = -13 * first + 20 * second - 11 * down + 11 * sin(tau * 4 * t);
  m.skirt = 6 * first - 7 * second;
  m.lookX = 5 * first - 5 * second - 10 * turn;
  m.lid = 0.29 * annoyed;
  m.blink = blink(t, 0.32, 0.122) + beat(t, 0.558, 0.623, 0.682, 0.749);
  m.frown = annoyed;
  m.puff = turn;
  m.brow = annoyed;
  m.blush = 0.96 * annoyed;
}
function fall(m, t, back = false) {
  const u = back ? 1 - t : t;
  const seated = back ? rise(u, 0.165, 0.775) : rise(u, 0.216, 0.443);
  const recoil = back ? 0 : beat(t, 0.432, 0.514, 0.517, 0.624);
  const wind = back ? beat(u, 0, 0.184, 0.267, 0.421) : beat(u, 0, 0.118, 0.206, 0.334);
  const flail = back ? beat(u, 0.108, 0.301, 0.626, 0.911) : beat(t, 0.028, 0.173, 0.321, 0.612);
  const dazed = back ? rise(u, 0.771, 1) : rise(t, 0.61, 0.884);
  const dust = back ? beat(t, 0.044, 0.19, 0.262, 0.384) : 0;
  const wobble = flail * sin(3 * tau * u);
  m.seated = seated;
  m.drop = 198 * seated - 21 * recoil + wind * (back ? 21 : -13) + 8 * sin(tau * u) * seated + 9 * dust;
  m.shift = -27 * wind + 10 * wobble;
  m.liftR = 86 * wind;
  m.footR = 44 * wind;
  m.toeR = 22 * wind;
  // Push off before the soles turn toward the viewer. Match the projected
  // toe positions on the frame that the knees pass the hem.
  const slide = rise(seated, 0.035, 0.73);
  m.footL -= 97 * slide;
  m.footR += 97 * slide;
  m.liftL += 15 * slide;
  m.liftR += 15 * slide;
  m.toeL -= 15 * slide;
  m.toeR += 15 * slide;
  m.tail = -22 * seated + 15 * recoil + 13 * wind + 6 * sin(tau * 2 * u);
  m.lean = -6 * wind + 3 * recoil;
  m.tilt = -6 * wind + 6 * recoil - 6 * dazed + 4 * wobble + 6 * dust;
  m.chinY = 16 * seated - 14 * dazed + 9 * dust;
  m.skirt = -6 * wind + 4 * recoil;
  m.bounce = 4 * recoil + 5 * seated;
  m.left = arm(17 + flail * 62 + seated * 19 + 13 * wobble, 5 + 21 * flail + 24 * wobble, -8 * seated);
  m.right = arm(
    17 + flail * 71 + seated * 16 - 9 * wobble,
    5 + 17 * flail - 11 * wobble + 136 * dust,
    -8 * seated,
    dust > 0.43 ? 'fist' : 'open'
  );
  m.blink = back
    ? blink(t, 0.135, 0.11) + beat(t, 0.333, 0.44, 0.505, 0.651)
    : beat(t, 0.285, 0.36, 0.577, 0.69) + blink(t, 0.812, 0.081);
  m.lookX = back
    ? 5 * dazed - 5 * wind
    : path(t, 0, 0, 0.128, 7, 0.236, 8, 0.56, -5, 0.69, -8, 0.83, 6, 1, 5);
  m.lookY = 4 * wind - 4 * dazed;
  m.alert = wind * 0.85;
  m.blush = 0.91 * seated;
  m.o = back ? 0 : beat(t, 0.052, 0.127, 0.379, 0.544);
  m.ask = dazed;
  m.frown = seated * (back ? rise(u, 0.55, 0.86) : 1);
  m.smile = back ? 0.58 * beat(t, 0.51, 0.683, 0.781, 0.978) : 0;
  m.joy = back ? 0.6 * wind : 0;
  effect(m, t, 0.189, 0.256, back ? 189 : 926, back ? 552 : 281, back ? 'drop' : 'surprise');
}

// A finite difference of the authored poses gives the secondary motion a
// time lag in seconds, independent of frame count and playback direction.
const loops = new Set(['idle', 'dance-loop', 'hand-wave', 'side-step']);
const shots = {
  peek,
  stomp,
  startled,
  tumble: fall,
  'tumble-return': (m, t) => fall(m, t, true),
  idle,
  nod,
  welcome,
  cheer,
  'dance-in': entrance,
  'dance-loop': dance,
  'dance-end': finish,
  'hand-wave': handWave,
  'side-step': (m, t) => dance(m, t, true)
};
function bridge(m, target, f) {
  for (const key of Object.keys(m)) {
    if (typeof m[key] === 'number') m[key] += f * (target[key] - m[key]);
  }
  for (const side of ['left', 'right'])
    for (const key of ['arm', 'elbow', 'wrist']) m[side][key] += f * (target[side][key] - m[side][key]);
}
function pose(name, t) {
  if (loops.has(name)) t = (t + 1) % 1;
  else t = min(1, max(0, t));
  const m = rest();
  shots[name](m, t);
  return m;
}
export function motion(name, t) {
  const clip = clips[name];
  const duration = (clip.frames.length - (clip.loop ? 0 : 1)) / clip.fps;
  const m = pose(name, t);
  const f = loops.has(name) ? 1 : beat(t, 0, 0.06, 0.93, 1);
  const past = pose(name, t - 0.085 / duration);
  const trailing = pose(name, t - 0.143 / duration);
  const dx = trailing.shift - m.shift;
  const dy = past.drop - m.drop;
  const turn = trailing.tilt - m.tilt + past.lean - m.lean;
  m.skirt += f * (dx * -0.19 + (past.lean - m.lean) * 0.56);
  m.curl += f * (-dx * 0.12 + turn * 0.86);
  m.bounce -= f * max(-6, min(6, dy * 0.22));
  m.sprout = f * (1.3 * turn + max(-9, min(9, dy * -0.21)));
  m.tailX += f * (dx * 0.51 + dy * 0.22);
  m.fin = m.tail * 0.76 + f * (trailing.tail - m.tail) * 0.96;
  m.tail += f * (0.39 * (past.tail - m.tail) + dy * 0.19);
  for (const side of ['left', 'right']) {
    const a = m[side],
      p = past[side];
    a.wrist += f * max(-16, min(16, (p.elbow - a.elbow) * 0.33 + (p.arm - a.arm) * 0.24));
    a.elbow += f * max(-6, min(6, (p.arm - a.arm) * 0.15));
  }
  if (name === 'dance-in' && t > 0.7) bridge(m, motion('dance-loop', 0), rise(t, 0.7, 1));
  if (name === 'dance-end' && t < 0.24) bridge(m, motion('dance-loop', 0), 1 - rise(t, 0, 0.24));
  if (name === 'dance-end' && t > 0.914) bridge(m, motion('idle', 0), rise(t, 0.914, 1));
  return m;
}
