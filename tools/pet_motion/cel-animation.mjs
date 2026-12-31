// Painted model sheet coordinates, in pixels. Independent cels share joint
// pivots. Every lid, sleeve and tail contour is drawn at the requested time.
import { createCanvas, loadImage, Path2D } from '@napi-rs/canvas';
import { motion } from './performance.mjs';
import { fileURLToPath } from 'node:url';
const art = await loadImage(fileURLToPath(new URL('./cels/idle.png', import.meta.url)));
const D = Math.PI / 180,
  TAU = 2 * Math.PI;
const { sin } = Math;
const ink = '#15142c';
const masks = new Map();
function model(c) {
  c.lineJoin = 'round';
  c.lineCap = 'round';
  c.imageSmoothingEnabled = true;
  c.imageSmoothingQuality = 'high';
  function local(x, y, angle, draw) {
    c.save();
    c.translate(x, y);
    c.rotate(angle * D);
    draw();
    c.restore();
  }
  function pivot(x, y, a, draw) {
    local(x, y, a, () => {
      c.translate(-x, -y);
      draw();
    });
  }
  function paint(d, fill, stroke = ink, width = 4) {
    const p = typeof d === 'string' ? new Path2D(d) : d;
    if (fill) {
      c.fillStyle = fill;
      c.fill(p);
    }
    if (stroke) {
      c.strokeStyle = stroke;
      c.lineWidth = width;
      c.stroke(p);
    }
  }
  function oval(x, y, rx, ry, fill, stroke = null, w = 3) {
    const p = new Path2D();
    p.ellipse(x, y, rx, ry, 0, 0, TAU);
    paint(p, fill, stroke, w);
  }
  function gradient(y1, y2, ...colors) {
    const g = c.createLinearGradient(0, y1, 0, y2);
    colors.forEach((v, i) => g.addColorStop(i / (colors.length - 1), v));
    return g;
  }
  function cel(mask) {
    if (!masks.has(mask)) masks.set(mask, new Path2D(mask));
    c.save();
    c.clip(masks.get(mask));
    c.drawImage(art, 0, 0);
    c.restore();
  }
  function eyes(m) {
    // Work in model coordinates. The lid is the clipping path for the iris,
    // so a blink can interrupt a glance or leave one eye open.
    for (const side of [-1, 1]) {
      c.save();
      if (side === 1) {
        c.translate(1124, 0);
        c.scale(-1, 1);
      }
      const wink = Math.max(0, side * m.wink);
      const shut = Math.min(1, Math.max(m.blink, wink));
      const joy = Math.max(m.joy, wink);
      const b = shut + (1 - shut) * m.lid;
      const mood = m.brow;
      const dx = -side * m.lookX,
        dy = m.lookY;
      const skin = gradient(412, 506, '#ffded0', '#ffe4d8', '#ffe5da', '#ffe0d4');
      // Preserve the lock of hair crossing the inner corner.
      paint(
        'M429 456Q438 424 461 416L505 416Q511 435 539 451L537 488L512 501L457 501Q431 481 429 456Z',
        skin,
        null
      );
      const by = 428 - 7 * m.alert - 3 * wink + side * 3 * m.ask;
      paint(
        `M477 ${by} Q495 ${by - 9 + 5 * mood} 514 ${by + 5 + 8 * mood} Q493 ${by - 3 + 4 * mood} 477 ${by + 1}Z`,
        '#452736',
        null
      );
      const outside = 464 + 17 * b - 4 * m.alert * (1 - b);
      const inside = 458 + 20 * b;
      const top = 414 + 88 * b - 46 * b * joy - 15 * m.alert * (1 - b);
      const bottom = 509 - 13 * b - 35 * b * joy - 6 * m.joy * (1 - b) + m.alert * 3;
      const aperture = new Path2D(
        `M445 ${outside}Q480 ${top} 524 ${inside} Q526 ${bottom - 6} 492 ${bottom - 9}Q453 ${bottom - 7} 445 ${outside}Z`
      );
      if (b < 0.98) {
        c.save();
        c.clip(aperture);
        paint(aperture, gradient(437, 487, '#bdb9cf', '#fff', '#fff'), null);
        const x = 493 + dx,
          y = 471 + dy;
        const r = 1 - 0.16 * m.alert + 0.03 * joy;
        oval(
          x,
          y,
          24.5 * r,
          29 * r,
          gradient(y - 29, y + 30, '#151634', '#232f62', '#4767ae', '#98b2ec'),
          '#141631',
          2.7
        );
        oval(x, y + 13 * r, 17 * r, 12 * r, '#849fe4aa');
        oval(x, y + 19 * r, 10 * r, 6 * r, '#c4d3ffb0');
        oval(x, y, 7.6 * r, 11 * r, '#101731');
        oval(x - side * 2, y - 14 * r, 7.4, 7.4, '#fffeff');
        oval(x - 12 * r, y + 8 * r, 2.8, 2.8, '#fffcf3');
        c.restore();
      }
      // A tapered lash, thin at the inner corner, follows the same arc.
      const thickness = 9 - 3 * b;
      paint(
        `M427 ${outside - 6} Q438 ${outside - 7} 453 ${outside - 15 + 5 * b}
        l-4 -9 q9 5 14 4 Q493 ${top - thickness + 2} 519 ${inside - 6}
        L525 ${inside + 2} Q480 ${top + 1} 446 ${outside + 4}
        l${3 * (1 - b)} ${12 * (1 - b)}Z`,
        '#191629',
        null
      );
      c.restore();
    }
    const blush = m.blush;
    if (blush > 0)
      for (const side of [-1, 1]) {
        const x = 562 + 89 * side;
        const pink = c.createRadialGradient(x, 511, 0, x, 511, 31);
        pink.addColorStop(0, 'rgba(255,115,132,' + 0.48 * blush + ')');
        pink.addColorStop(1, 'rgba(255,141,134,0)');
        oval(x, 511, 34, 23, pink);
      }
    // The mouth is continuous from a small breathing O to an open laugh.
    oval(562, 534, 23, 10, '#ffe4d9');
    const x = 562 + m.lookX * 0.28,
      y = 534 + m.lookY * 0.14;
    const grin = m.smile,
      o = m.o,
      pout = m.frown;
    const width = 15 + 11 * grin - 7 * o - 3 * pout;
    const depth = 1.5 + 24 * grin + 16 * o;
    const arc = 9 - 20 * pout - 9 * o - 6 * grin;
    local(x, y, -m.ask * 5, () => {
      if (o > 0.02 || grin > 0.045) {
        const lip = new Path2D(
          `M${-width} 0 Q0 ${arc - 15 * o} ${width} 0 Q${width * 0.74} ${depth} 0 ${depth * 0.83}Q${-width * 0.74} ${depth} ${-width} 0Z`
        );
        paint(lip, gradient(0, depth, '#672338', '#be5466'));
        c.save();
        c.clip(lip);
        oval(2, depth * 0.82, width * 0.81, depth * 0.48, '#ff94a3');
        if (grin > 0.54) oval(0, -3, width * 0.87, 9 * (grin - 0.5) + 3, '#fffbef');
        c.restore();
        paint(lip, null, '#462034', 2.5);
      } else if (m.puff > 0.5) {
        paint('M-13 0 Q-7 6 0 -1 Q7 6 13 0', null, '#4e2336', 3);
      } else paint(`M${-width} 0 Q0 ${arc} ${width} 0`, null, '#392031', 3.6);
    });
  }
  function head(m) {
    pivot(604, 141, m.sprout, () => cel('M464 12H674V134H617V151L591 146L590 124H464Z'));
    cel(
      'M186 117H493L582 119L593 127L595 142L613 148L623 133H940V501H776L748 493Q721 540 674 537Q653 564 565 580Q498 574 450 536Q406 537 376 495L346 496H186Z'
    );
    eyes(m);
  }
  function hair(m) {
    paint(
      'M345 421Q550 315 777 421Q756 609 650 693L459 690Q365 641 345 421Z',
      gradient(420, 710, '#232b50', '#2a3868', '#233055'),
      null
    );
    for (const i of [-1, 1]) {
      const x = 562 + 174 * i;
      pivot(x, 465, m.curl + i * m.bounce, () => {
        cel(
          i < 0
            ? 'M192 502H344L365 469L391 512L415 595L374 781L351 821L335 852H212Z'
            : 'M732 519L756 470L777 500H913V850L793 845L774 820L733 745L708 588Z'
        );
        // Fill the hidden undersides of the curls behind the shoulders.
        if (i < 0)
          paint(
            'M380 571C400 636 324 731 343 842Q379 835 401 751Q402 787 386 803Q446 778 434 694L448 624Z',
            gradient(595, 826, '#283767', '#304579', '#253662'),
            null
          );
        else
          paint(
            'M744 571C727 636 800 731 787 842Q746 830 722 751Q718 785 735 802Q677 777 690 692L676 624Z',
            gradient(595, 826, '#283767', '#304579', '#253662'),
            null
          );
      });
    }
  }
  function curls(m) {
    pivot(415, 513, m.curl * 0.55, () =>
      cel(
        'M389 504L412 520L442 535L450 541L475 570Q478 608 469 638L449 659L432 660L444 643L438 620L405 590L390 551Z'
      )
    );
    pivot(703, 514, m.curl * 0.55, () =>
      cel('M730 505L695 517L668 536L642 578L646 629L660 647L686 655L675 638L681 614L717 580Z')
    );
  }
  function tail(m) {
    // Two bezier arcs keep the root attached behind the apron. The flukes
    // have their own tangent and lag the skirt.
    const x = 894 + m.tailX,
      y = 957 + m.tail * 3;
    paint(
      `M608 992Q818 ${1104 + m.tail * 2} ${x - 23} ${y} L${x + 24} ${y + 5} Q836 ${1192 + m.tail * 2} 615 1060Z`,
      gradient(950, 1110, '#31345e', '#1b2348', '#2c315c')
    );
    paint(
      `M618 1044Q804 ${1146 + m.tail * 2} ${x + 9} ${y + 36}Q824 ${1185 + m.tail * 2} 621 1060Z`,
      '#c4bcd2',
      null
    );
    local(x, y, m.fin, () => {
      paint(
        'M-23 4C-83 -19 -80 -70 -65 -97C-50 -62 -12 -82 1 -38C12 -81 60 -60 76 -100C101 -49 75 -6 22 9',
        gradient(-100, 12, '#333863', '#22264e', '#292e56')
      );
      paint('M-19 4Q2 16 19 8L22 -12L-23 -11Z', '#262c55', null);
    });
  }
  function shoes(m) {
    for (const i of [-1, 1]) {
      const x = i < 0 ? 492 : 609;
      const offset = i < 0 ? m.footL : m.footR;
      const lift = i < 0 ? m.liftL : m.liftR;
      const toe = i < 0 ? m.toeL : m.toeR;
      // Plant the shoe at its contact patch. The shin angles towards the
      // displaced hip; only the free foot can point and rotate with a kick.
      const shin = (m.shift - offset) * 0.16 + i * lift * 0.105;
      local(offset, -lift, 0, () => {
        pivot(x, 1221, shin, () => {
          paint(`M${x - 39} 961h78v130h-78Z`, gradient(972, 1090, '#bf8479', '#eabfb4', '#ffe2d5'));
          cel(i < 0 ? 'M430 1061H549V1223H430Z' : 'M563 1066H650V1074H665V1223H551V1080Z');
        });
        pivot(x, 1220, toe, () => cel(i < 0 ? 'M430 1190H549V1290H430Z' : 'M555 1190H665V1290H555Z'));
      });
    }
  }
  function sit(m) {
    // The stockings swing out on landing, showing the soles of both shoes.
    const a = m.seated;
    for (const i of [-1, 1]) {
      const x = (i < 0 ? 492 : 609) + m.shift;
      const y = 972 + m.drop + 42 * (1 - a);
      const tx = x + i * (107 * a);
      const ty = 1231 - 24 * a;
      const kneeX = x + i * 55 * a;
      const kneeY = 1098 + 58 * a;
      const sock = gradient(kneeY - 24, ty, '#c7bed9', '#fff9fa', '#c6bed6');
      paint(
        `M${x - 36} ${y} Q${kneeX - 48} ${kneeY - 50} ${tx - 40} ${ty}L${tx + 40} ${ty} Q${kneeX + 46} ${kneeY - 50} ${x + 36} ${y}Z`,
        sock
      );
      local(tx, ty, i * 21 * a, () => {
        oval(0, 1, 48, 53, '#222448', ink, 5);
        oval(0, -19, 36, 26, '#fefbfa', ink, 4);
        oval(0, 13, 46, 37, '#282849', ink, 5);
        oval(0, 14, 42, 14 + 29 * a, gradient(-10, 56, '#3f3c5e', '#201f38'), ink, 4);
        paint('M-33 14Q-27 -9 -5 -12', null, '#6b6482', 4);
        paint('M-30 32Q0 49 30 32', null, '#18192e', 3);
      });
    }
  }
  function skirt() {
    // Extra fabric under the wrist positions of the reference pose.
    paint(
      'M483 718Q390 874 334 942Q545 1103 774 942Q706 808 639 718Z',
      gradient(730, 1000, '#272942', '#323257', '#272a52')
    );
    cel(
      'M485 717L637 717L661 758L680 802L714 877L725 901L754 906L786 939L807 946L783 992L736 1007L701 1035Q571 1064 425 1051L358 1028L295 962L337 934L360 907L397 880L431 812L459 768Z'
    );
  }
  function bodice() {
    paint('M456 595Q552 503 673 595L640 733Q560 749 483 733Z', '#222643');
    cel('M467 598L492 570Q558 594 633 571L647 579L654 658L639 728Q567 742 483 728L470 668Z');
  }
  function sleeve(m, i, front) {
    const left = i < 0;
    const { arm, elbow, wrist, grip } = left ? m.left : m.right;
    local(562 + 120 * i, 610, -i * arm, () => {
      if (!front) {
        paint(
          'M-38 2Q-39 -35 -1 -39Q37 -35 45 -2C54 44 63 89 35 119L-34 117Q-62 93 -38 2Z',
          gradient(-34, 120, '#303159', '#2a2c54', '#222545')
        );
        oval(17, 97, 17, 8, '#181932');
        oval(-19, 92, 13, 7, '#1b1b3a');
        return;
      }
      local(0, 108, -i * elbow, () => {
        oval(0, 0, 34, 33, '#26274c', ink, 3);
        paint('M-34 1L-34 110H34V1', gradient(0, 105, '#232745', '#303356', '#2f335b'));
        paint('M-33 4Q-12 11 33 2L32 -5H-34Z', '#222545', null);
        local(0, 113, -i * wrist, () => {
          if (grip === 'fist') {
            paint(
              'M-22 21L-28 54Q-21 84 16 75Q37 70 25 42L21 20Z',
              gradient(20, 80, '#e7a895', '#ffe3ce', '#fff0e1')
            );
            paint('M-22 56Q-10 66 -6 56L-4 49M3 74L2 66 M15 73L13 65', null, '#ab635f', 2.5);
          } else if (grip === 'peace') {
            paint(
              'M-21 30L-28 56Q-26 69 -18 68L-24 92Q-18 106 -11 94L-1 70L11 93Q25 101 23 86L16 65Q33 65 23 43L19 23Z',
              gradient(30, 90, '#eaab96', '#ffdecb', '#fff2e9')
            );
            paint('M-22 55Q-4 63 -1 50M13 51L16 65', null, '#ab635f', 2.5);
          } else
            paint(
              'M-23 14L-27 41Q-35 58 -30 62Q-26 67 -18 54L-16 79Q-14 87 -8 82L-6 65L-3 87Q1 94 6 86L6 65L12 84Q19 89 21 79L17 61L25 73Q33 74 31 65L24 45L22 14Z',
              gradient(11, 82, '#d9a296', '#ffd5c6', '#ffebdb')
            );
          paint(
            'M-38 8L-46 32Q-43 42 -32 39Q-26 54 -13 46Q-1 57 10 47Q20 52 31 42Q43 46 48 32L38 12Z',
            gradient(8, 51, '#bdb9d2', '#fff5f8')
          );
          paint('M-41 -28H41L43 20H-43Z', '#36375c');
          paint('M-40 -19H40M-41 10H42', null, '#b18587', 4);
          for (const x of [-24, 0, 24]) paint(`M${x - 5} -3L${x} -9L${x + 5} -3L${x} 1Z`, '#b7878f', null);
        });
      });
    });
  }
  function accents(m) {
    // Short, hand-timed glints accompany the change of expression.
    for (const [x, y, k, kind] of m.effects) {
      if (k <= 0 || k >= 1) continue;
      const amount = sin(k * Math.PI);
      local(x + 14 * sin(k * 2), y - 49 * k, k * 17 - 10, () => {
        c.scale(amount, amount);
        if (kind === 'spark') {
          paint('M0 -39Q4 -6 27 0Q5 6 0 37Q-5 6 -27 0Q-4 -6 0 -39Z', '#ffdf87', '#a36843', 3);
          oval(-2, -3, 4, 7, '#fffaf2');
        } else if (kind === 'drop') {
          paint('M0 -33Q39 18 0 24Q-32 20 0 -33Z', '#99d8ff', '#354673', 3);
          oval(-7, 7, 4, 7, '#fff');
        } else if (kind === 'surprise') {
          paint('M-3 -5L-8 -47Q-1 -56 9 -47L4 -5Z', '#ffce76', '#884f42', 3);
          oval(0, 10, 6, 6, '#ffce76', '#884f42');
        } else if (kind === 'heart') {
          paint('M0 23C-72 -18 -10 -44 0 -15C18 -47 60 -9 0 23Z', '#ff98af', '#a8506a', 3);
          oval(-14, -12, 5, 4, '#fff1ec');
        }
      });
    }
  }
  return (m) => {
    local(m.shift, m.drop, 0, () => tail(m));
    if (m.seated <= 0.45) shoes(m);
    local(m.shift, m.drop, 0, () => {
      pivot(562, 722, m.lean, () => {
        local(m.chinX * 0.56, m.chinY * 0.48, 0, () => pivot(562, 511, m.tilt * 0.64, () => hair(m)));
        pivot(562, 726, m.skirt, skirt);
        sleeve(m, -1);
        sleeve(m, 1);
        bodice();
        local(m.chinX, m.chinY, 0, () =>
          pivot(562, 555, m.tilt, () => {
            curls(m);
            head(m);
          })
        );
        sleeve(m, -1, true);
        sleeve(m, 1, true);
      });
    });
    if (m.seated > 0.45) sit(m);
    accents(m);
  };
}
export function animate(name, frame, count, loop) {
  const canvas = createCanvas(640, 640);
  const ctx = canvas.getContext('2d');
  const t = frame / (loop ? count : count - 1);
  ctx.scale(0.482, 0.482);
  ctx.translate(65, 16);
  model(ctx)(motion(name, t));
  return { pixels: Buffer.from(ctx.getImageData(0, 0, 640, 640).data.buffer), width: 640, height: 640 };
}
