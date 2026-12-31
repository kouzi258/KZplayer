// Decode the shipped files. Select the least crisp interior contours for
// visual review, ignoring the silhouette boundary and transparent padding.
import sharp from 'sharp';
import { existsSync, readFileSync, mkdirSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { clips } from './timeline.mjs';
const root = fileURLToPath(new URL('../../', import.meta.url));
const inputs = root + 'plugins/desktop_pet/assets/tide/';
const output = root + 'build/whale-motion/review/';
mkdirSync(output, { recursive: true });
function assess(buf, w, h) {
  let x0 = w,
    y0 = h,
    x1 = 0,
    y1 = 0;
  const lum = new Uint8Array(w * h);
  const density = new Float32Array(Math.ceil(w / 16) * Math.ceil(h / 16));
  const stride = Math.ceil(w / 16);
  for (let i = 0, p = 0; p < buf.length; i++, p += 4) {
    if (buf[p + 3] < 200) continue;
    const x = i % w,
      y = Math.floor(i / w);
    if (x < x0) x0 = x;
    if (y < y0) y0 = y;
    if (x > x1) x1 = x;
    if (y > y1) y1 = y;
    const r = buf[p],
      g = buf[p + 1],
      b = buf[p + 2];
    lum[i] = (r * 3 + g * 6 + b) / 10;
    if (r >= 172 && r > g + 6 && g > b - 8 && r > b + 12)
      density[Math.floor(y / 16) * stride + Math.floor(x / 16)]++;
  }
  let score = -1,
    fx = (x0 + x1) >> 1,
    fy = y0 + (y1 - y0) * 0.32;
  for (let i = 0; i < density.length; i++) {
    let value = 0;
    const x = i % stride,
      y = Math.floor(i / stride);
    for (let j = -1; j <= 1; j++)
      for (let k = -1; k <= 1; k++) {
        if (x + k >= 0 && x + k < stride) value += density[i + j * stride + k] || 0;
      }
    value *= 1 - 0.45 * Math.abs((y * 16 - fy) / h);
    if (value > score) {
      score = value;
      fx = 16 * x + 8;
      fy = 16 * y + 8;
    }
  }
  const box = Math.min(w, h, Math.round(Math.max(92, (y1 - y0) * 0.41)));
  const left = Math.max(0, Math.min(w - box, Math.round(fx - box / 2)));
  const top = Math.max(0, Math.min(h - box, Math.round(fy - box * 0.54)));
  let hi = 0,
    mid = 0,
    faceHi = 0,
    faceMid = 0;
  for (let y = 2; y < h - 2; y++)
    for (let x = 2; x < w - 2; x++) {
      const i = y * w + x;
      if (lum[i] === 0 || !lum[i - 2] || !lum[i + 2] || !lum[i - 2 * w] || !lum[i + 2 * w]) continue;
      const a = 2 * lum[i] - lum[i - 1] - lum[i + 1],
        b = 2 * lum[i] - lum[i - w] - lum[i + w];
      const c = lum[i - 1] - lum[i + 1],
        d = lum[i - w] - lum[i + w];
      const high = a * a + b * b,
        medium = c * c + d * d;
      hi += high;
      mid += medium;
      if (x >= left && x < left + box && y >= top && y < top + box) {
        faceHi += high;
        faceMid += medium;
      }
    }
  const body = hi / (mid + 1),
    face = faceHi / (faceMid + 1);
  return { left, top, box, body, face, score: 0.5 * (body + face) };
}
const report = [];
let layers = [];
for (const [index, [name, clip]] of Object.entries(clips).entries()) {
  const filename = (['hand-wave', 'side-step'].includes(name) ? 'dance-' : 'anim/') + name + '.webp';
  const { data, info } = await sharp(readFileSync(inputs + filename), { animated: true })
    .ensureAlpha()
    .raw()
    .toBuffer({ resolveWithObject: true });
  const w = info.width,
    h = info.pageHeight,
    n = info.pages,
    len = w * h * 4;
  const raw = (i) => data.subarray(i * len, (i + 1) * len);
  // A local PNG atlas permits frame stepping in file:// pages without
  // fetching movie bytes, seeking inaccuracies or a second lossy encode.
  const width = 10 * w,
    height = Math.ceil(n / 10) * h;
  const atlas = Buffer.alloc(width * height * 4);
  for (let k = 0; k < n; k++)
    for (let y = 0; y < h; y++) {
      const dest = ((Math.floor(k / 10) * h + y) * width + (k % 10) * w) * 4;
      const src = k * len + y * w * 4;
      data.copy(atlas, dest, src, src + w * 4);
    }
  await sharp(atlas, { raw: { width, height, channels: 4 } })
    .png({ compressionLevel: 1 })
    .toFile(output + name + '.png');
  const { delay } = await sharp(inputs + filename).metadata();
  const frames = Array.from({ length: n }, (_, i) => ({
    i,
    ms: delay[i],
    key: clip.frames[i],
    ...assess(raw(i), w, h)
  }));
  const ranked = [...frames].sort((a, b) => a.score - b.score);
  const low = ranked[0],
    lowFace = [...frames].sort((a, b) => a.face - b.face)[0];
  const samples = [
    0,
    Math.round(n * 0.24),
    Math.round(n * 0.5),
    Math.round(n * 0.73),
    n - 1,
    low.i,
    lowFace.i
  ];
  const y = (index % 5) * 174;
  for (const [col, i] of samples.entries()) {
    let img = sharp(raw(i), { raw: { width: w, height: h, channels: 4 } });
    if (col === 6) {
      const { left, top, box } = frames[i];
      img = img.extract({ left, top, width: box, height: box });
    }
    const input = await img.resize(168, 168, { fit: 'contain', background: '#0000' }).png().toBuffer();
    layers.push({ input, left: col * 170, top: y });
  }
  console.log(
    index + 1,
    name,
    n,
    low.i,
    low.key,
    low.score.toFixed(3),
    ranked[Math.floor(n / 2)].score.toFixed(3),
    lowFace.key,
    lowFace.face.toFixed(3)
  );
  report.push({ name, filename, n, w, h, samples, frames });
  if (index % 5 === 4 || index === Object.keys(clips).length - 1) {
    await sharp({ create: { width: 1190, height: y + 174, channels: 3, background: '#ebf2f8' } })
      .composite(layers)
      .png()
      .toFile(output + 'group-' + Math.floor(index / 5) + '.png');
    layers = [];
  }
}

// Pair each row with its timeline and the actual decoded frame indices.
const titles = {
  idle: '待机',
  pet: '摸头',
  welcome: '欢迎',
  play: '玩耍',
  'walk-left': '向左走',
  'walk-right': '向右走',
  drag: '拖起',
  protest: '松手 · 叉腰生气',
  peek: '探头',
  'dance-in': '起舞',
  'dance-loop': '跟拍',
  'dance-end': '收舞',
  sing: '唱歌',
  'hand-wave': '挥手舞',
  'side-step': '侧步舞',
  'eat-entry': '准备开饭',
  eat: '进食',
  'eat-return': '收餐',
  yawn: '哈欠',
  'sleep-in': '入睡',
  'sleep-loop': '熟睡',
  wake: '睡醒',
  stretch: '伸懒腰',
  cheer: '欢呼',
  think: '思考',
  nod: '点头',
  stomp: '跺脚',
  startled: '受惊',
  'sit-idle': '坐下',
  'sit-return': '站起',
  tumble: '摔倒',
  'tumble-return': '摔倒后起身',
  'peek-side-left': '左侧',
  'peek-side-right': '右侧',
  'peek-top': '底部探头'
};
writeFileSync(
  output + 'scores.json',
  JSON.stringify(report.map((row) => ({ ...row, title: titles[row.name] })))
);
// Build the playback page from the same files as the frame inspector.
// Window recordings and animated GIFs are optional on a fresh checkout.
const folder = root + 'build/whale-motion/';
const groups = {
  idle: '日常互动',
  'dance-in': '音乐与舞蹈',
  'eat-entry': '休息与进食',
  cheer: '表情与动作',
  'peek-side-left': '贴边探头'
};
const galleryOrder = Object.keys(titles);
const gallery = [...report]
  .sort((a, b) => galleryOrder.indexOf(a.name) - galleryOrder.indexOf(b.name))
  .map(({ name, filename, n, frames }) => ({
    id: name,
    title: titles[name],
    path: filename,
    frames: n,
    ms: frames.reduce((total, f) => total + f.ms, 0),
    loop: !!clips[name].loop,
    group: groups[name] || '',
    gif: existsSync(folder + 'gif/' + name + '.gif')
  }));
const links = (items) =>
  Object.entries(items)
    .filter(([path]) => existsSync(folder + path))
    .map(([path, label]) => `<a href="${path}">${label} ↗</a>`)
    .join('');
const template = readFileSync(new URL('gallery.html', import.meta.url), 'utf8');
writeFileSync(
  folder + 'index.html',
  template
    .replace('/*CLIPS*/[]', JSON.stringify(gallery))
    .replace(
      '<!--CLIP_LINKS-->',
      links({
        'idle-qt.mp4': '待机实录',
        'drop-qt.mp4': '拖放实录',
        'ground-compare.png': '落脚对照'
      })
    )
    .replace(
      '<!--MORE_LINKS-->',
      links({
        'compare-motion.mp4': '待机新旧对比',
        'preview.mp4': '动作合辑',
        '../../tools/pet_motion/art/moods.png': '表情贴纸'
      })
    )
);
const rows = report
  .map(({ name, n, samples, filename }, i) => {
    const kind = clips[name].take === 'rest' ? '安静待机' : name === 'protest' ? '放下后' : '修订';
    const link = '../../../plugins/desktop_pet/assets/tide/' + filename;
    return `<section>
  <a class="label" href="${link}" title="播放 ${titles[name]}"><small>${String(i + 1).padStart(2, '0')} / ${kind}</small><strong>${titles[name]}</strong><span>${n} 帧 ↗</span></a>
  <div><div class="strip" tabindex="0" role="button" aria-label="逐帧查看${titles[name]}" style="background-image:url('group-${Math.floor(i / 5)}.png'); background-position-y:-${(i % 5) * 174}px"></div>
  <div class="cols">${samples.map((k) => '<span>#' + (k + 1) + '</span>').join('')}</div></div>
  </section>`;
  })
  .join('');
writeFileSync(
  output + 'index.html',
  `<!doctype html>
<html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>鲸鱼娘 · 逐段检查</title>
<style>
*{box-sizing:border-box}body{margin:0;color:#18294a;background:#f5f7fb;font:15px/1.6 system-ui,"Microsoft YaHei",sans-serif}
main{max-width:1364px;margin:40px auto;padding:0 16px}header{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap}h1{font-size:26px;margin:0}p,small,span{color:#566986}a{color:#2a5281;text-decoration:none}a:hover{text-decoration:underline}
.grid{overflow:auto;max-height:78vh;background:white;border-radius:16px;border:1px solid #d8e1ec}
section{display:grid;grid-template-columns:135px 1190px;width:1325px;border-bottom:1px solid #e4eaf1}
.label{padding:16px;display:flex;flex-direction:column;justify-content:center;position:sticky;left:0;background:white}
strong{margin:3px 0;font-size:17px}.strip{height:174px;background-repeat:no-repeat}
.cols{display:grid;grid-template-columns:repeat(7,170px);text-align:center;line-height:2.2;font:13px/2.2 ui-monospace,monospace}
.head{position:sticky;top:0;z-index:1;background:#243859;color:white;padding:8px 0;text-align:center;align-items:center}
.head span{color:white}.cols span:nth-last-child(-n+2){background:#f9eddf;color:#714223}
.strip{cursor:zoom-in}dialog{border:none;box-shadow:0 15px 70px #12244955;border-radius:20px;padding:18px;color:#243859}dialog::backdrop{background:#12244985}
#stage{background:#bfd6e9;width:min(390px,78vw);height:370px;display:grid;place-items:center;border-radius:14px;overflow:auto;margin:14px 0}#stage.night{background:#171e34}
#frame{background-repeat:no-repeat}#controls{display:flex;gap:10px;margin-bottom:10px}input{flex:1;accent-color:#385999}button{font:inherit;border:none;background:#e4eaf3;color:#253b62;padding:5px 13px;cursor:pointer;border-radius:10px}
</style>
<main><header><h1>鲸鱼娘 · 逐段检查</h1><strong>${report.length} 段　${report.reduce((n, r) => r.n + n, 0)} 帧</strong></header>
<p><a href="faces/index.html">放大检查眼睛与嘴形 ↗</a>　点击动作名称播放完整 WebP，点任意画面可用左右方向键逐帧查看。每行取五个时间点，再按轮廓清晰度挑出两张候选帧。末列放大脸部附近的区域。帧号从 1 开始，局部遮挡和闭眼也会影响排序。</p>
<div class="grid"><section class="head"><b>动作</b><div class="cols"><span>开头</span><span>约 ¼</span><span>中段</span><span>约 ¾</span><span>末尾</span><span>全身检查</span><span>脸部检查</span></div></section>${rows}</div></main><dialog id="deck">
<header><b id="name"></b><button id="close" aria-label="关闭">关闭</button></header>
<div id="stage"><div id="frame"></div></div>
<div id="controls"><button id="prev" aria-label="上一帧">←</button><input id="slider" type="range" min="0" aria-label="帧号"><button id="next" aria-label="下一帧">→</button></div>
<header><output id="number"></output><button id="switch">切换底色</button></header>
</dialog>
<script>
const records=${JSON.stringify(report.map(({ name, n, w, h, samples }) => ({ name, title: titles[name], n, w, h, samples })))}
const el=k=>document.getElementById(k)
const deck=el('deck'), slider=el('slider'), pic=el('frame')
let active
function draw(index){
 const {n,w,h}=active
 const k=(n+index)%n
 slider.value=k
 el('number').textContent='第 '+(k+1)+' 帧  /  '+n+' 帧'
 pic.style.backgroundPosition=(-(k%10)*w)+'px '+(-Math.floor(k/10)*h)+'px'
}
function inspect(i,j){
 active=records[i]
 const {name,title,n,w,h,samples}=active
 el('name').textContent=title
 slider.max=n-1
 pic.style.width=w+'px'
 pic.style.height=h+'px'
 pic.style.backgroundImage="url('"+name+".png')"
 draw(samples[j])
 deck.showModal()
}
document.querySelectorAll('.strip').forEach((strip,i)=>{
 strip.onclick=e=>inspect(i,Math.min(6,Math.floor(e.offsetX/170)))
 strip.onkeydown=e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();inspect(i,0)}}
})
slider.oninput=()=>draw(+slider.value)
el('prev').onclick=()=>draw(+slider.value-1)
el('next').onclick=()=>draw(+slider.value+1)
el('close').onclick=()=>deck.close()
el('switch').onclick=()=>el('stage').classList.toggle('night')
deck.onkeydown=e=>{
 if(e.key==='ArrowLeft'||e.key==='ArrowRight'){e.preventDefault();draw(+slider.value+(e.key==='ArrowLeft'?-1:1))}
}
</script></html>`
);
