// Inclusive frame numbers of the original shoots. Use one shot per gesture.
// A repeated range means a return along the original drawings, never a tween.
const range = (a, b) => Array.from({ length: Math.abs(b - a) + 1 }, (_, i) => a + i * Math.sign(b - a));
const swing = (a, b) => [...range(a, b), ...range(b - 1, a + 1)];
function shot(take, frames, options = {}) {
  return { take, frames, fps: 24, ...options };
}
const loop = { loop: true };
const walks = shot(2, range(43, 91), loop);
// One key identifies a whole drawing, including its perspective and silhouette.
// The high digits name the shoot, the low three digits give the frame number.
export const sourceTake = (key) => Math.floor(key / 1000);
export const sourceIndex = (key) => key % 1000;
const roll = (take, ...spans) =>
  spans.flatMap((pair) => (Array.isArray(pair) ? range(...pair) : [pair])).map((i) => take * 1000 + i);
const cut = (frames, options = {}) => shot('film', frames, options);
const rest = 32;
const lead = roll(6, [27, 7]);
const dancePickup = roll(4, [6, 18]);
const wave = roll(4, [19, 51]);
// Two alternating skips. Keep a short closed-eye accent on the turn and
// remove the out-of-focus middle of each camera-model transition.
const skip = roll(4, [63, 84], 85, 88, 91, [94, 105], 108);
// Keep the original 8.451 s rhythm. The first 8.2 seconds articulate the
// joints, then the settled pose carries one blink for 251 ms.
export const blinkStart = 195;
export const eyelids = [0.23, 0.68, 1, 0.94, 0.63, 0.32, 0.1];
const tick = (i) => Math.round((8200 * i) / blinkStart);
const blinkTimes = [34, 33, 50, 34, 33, 33, 34];
const restingTimes = [...range(0, blinkStart - 1).map((i) => tick(i + 1) - tick(i)), ...blinkTimes];
const sidePeek = shot('peek-side-left', [0, ...range(1, eyelids.length), 0], {
  ...loop,
  holds: [3400, ...blinkTimes, 3400]
});
// Land with elbows out, pout, squeeze the eyes shut, then relax. Omit the
// greeting at the start of this take and its two big stomps.
const protest = [...roll(17, [32, 52], [96, 99], [50, 37], 35, 34, 33, 32, 28, 27, 26), ...roll(6, rest)];
const side = [...roll(2, [20, 41], [40, 20]), ...roll(24, [20, 43], [42, 20])];
// Release the crouch with drawing 33. Frames 36–37 and 76–77 contain
// exposure smears. Keep the extra beat at the apex of the jump.
const leap = roll(21, [8, 35], 33, [38, 46], 49, 53, [55, 62], 64, 67, [70, 75], [78, 99]);
const greeting = roll(6, [rest, 7], [8, rest]);
// Follow the seated hand down, gather the knees, then stand on the same
// drawing as quiet idle. Shorten only held drawings to keep the old timing.
const rise = [...roll(10, 46, 44, 43, [41, 26], 24), ...roll(6, rest)];
const rubHead = roll(18, [75, 84], 89, 94, 90, 85, 80, 76, 74, 72, 70, 68, 65, 58, 51, 46, 42);
export const clips = {
  idle: shot('rest', range(0, restingTimes.length - 1), { ...loop, holds: restingTimes }),
  'walk-right': walks,
  'walk-left': { ...walks, mirror: true },
  'eat-entry': shot(3, range(30, 49)),
  eat: shot(3, range(49, 100)),
  'eat-return': shot(3, range(100, 118)),
  'dance-in': cut([...lead, ...dancePickup, ...roll(4, 19)]),
  'dance-loop': cut(
    [...wave, ...roll(4, 52, 53, 55, 56, 58, 59, 60), ...skip, ...roll(4, 56, 55, 53, [52, 43])],
    loop
  ),
  'dance-end': cut([...roll(4, [19, 6]), ...roll(6, [7, rest])]),
  'hand-wave': cut(roll(4, [6, 51], [50, 7]), { fps: 30, ...loop }),
  'side-step': cut(side, { fps: 30, ...loop }),
  sing: shot(5, range(43, 118), loop),
  'sleep-in': cut(roll(6, [rest, 77])),
  'sleep-loop': cut(roll(6, [77, 113], [112, 78]), loop),
  wake: cut(roll(6, [77, rest])),
  pet: shot(7, [...swing(34, 82), 34], { fps: 30 }),
  play: shot(7, range(59, 115), loop),
  drag: shot(8, range(67, 112), loop),
  protest: cut(protest, { holds: { 12: 290, 22: 105, 34: 255 } }),
  peek: cut(roll(23, [16, 38], [37, 17]), { holds: { 18: 90, 22: 140 } }),
  'sit-idle': cut([...roll(6, rest), ...roll(10, [24, 86])]),
  'sit-return': cut([...roll(10, [86, 47]), ...rise], { fps: 30 }),
  nod: cut(roll(11, [43, 108])),
  stretch: shot(12, range(22, 119)),
  yawn: shot(13, range(27, 103)),
  think: shot(14, range(25, 81)),
  startled: cut(roll(15, [45, 92], [94, 110])),
  welcome: cut(greeting, { fps: 30 }),
  cheer: cut(leap, { fps: 30 }),
  stomp: cut(roll(17, [32, 114])),
  tumble: cut(roll(18, [0, 22], 25, [26, 75])),
  'tumble-return': cut([...rubHead, ...rise]),
  'peek-side-left': sidePeek,
  'peek-side-right': { ...sidePeek, mirror: true },
  'peek-top': shot('peek-top', swing(0, 39), { ...loop, holds: { 0: 1250, 39: 1620 } })
};
export const figures = {
  idle: ['idle', 0, blinkStart + 4, blinkStart + 2],
  joy: ['pet', 15, 40],
  eat: ['eat', 3, 14, 31],
  play: ['play', 1, 20, 41],
  drag: ['drag', 5],
  protest: ['protest', 12],
  sleep: ['sleep-loop', 0, 27],
  wake: ['wake', 9, 45],
  welcome: ['welcome', 14, 25]
};
export const delay = (clip, i) =>
  clip.holds?.[i] ?? Math.round(((i + 1) * 1000) / clip.fps) - Math.round((i * 1000) / clip.fps);
