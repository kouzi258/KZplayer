"""Offline keyframe restoration pipeline; never changes the plugin's active resources.

The image model supplies the painted keyframes. This tool extracts motion guides,
registers those paintings, runs the local EbSynth core, and packages review outputs.
No model credentials or generation calls are embedded in this script.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

import cv2
import numpy as np
from PIL import Image, ImageDraw

BG = (39, 54, 73)


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def save_json(path, value):
    Path(path).write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


def load_job(root):
    return json.loads((root / 'job.json').read_text(encoding='utf-8'))


def verify_recipe(root, job):
    recipe = json.loads((root / 'recipe.json').read_text(encoding='utf-8'))['recipe']
    if recipe['keys'] != job['keys'] or recipe['sourceSha256'] != job['sourceSha256']:
        raise ValueError('Rendered frames belong to an older recipe; rerun propagation with --fresh')


def rgba(path):
    with Image.open(path) as image:
        return image.convert('RGBA')


def opaque_bounds(image):
    return image.getchannel('A').point(lambda a: 255 if a > 16 else 0).getbbox()


def matte(image):
    canvas = Image.new('RGBA', image.size, BG + (255,))
    return Image.alpha_composite(canvas, image).convert('RGB')


def prepare(args):
    root = args.work.resolve()
    root.mkdir(parents=True, exist_ok=True)
    if (root / 'job.json').exists():
        job = load_job(root)
        if job['sourceSha256'] != digest(args.source):
            raise ValueError('Source changed. Use a new work directory, preserving the old review.')
        print('Existing prepared job retained:', root)
        return
    for folder in ('source', 'appearance', 'mask', 'keys', 'guides', 'synth', 'frames', 'logs'):
        (root / folder).mkdir(exist_ok=True)
    durations = []
    with Image.open(args.source) as clip:
        size = clip.size
        for index in range(clip.n_frames):
            clip.seek(index)
            frame = clip.convert('RGBA')
            durations.append(int(clip.info.get('duration', 42)))
            frame.save(root / 'source' / f'{index:04}.png')
            matte(frame).save(root / 'appearance' / f'{index:04}.png')
            frame.getchannel('A').convert('RGB').save(root / 'mask' / f'{index:04}.png')
    if any(d <= 0 for d in durations):
        raise ValueError('Invalid source frame duration')
    job = {'version': 1, 'source': str(args.source.resolve()), 'sourceSha256': digest(args.source),
           'size': list(size), 'frames': len(durations), 'durationsMs': durations,
           'keys': {}, 'status': 'prepared', 'activeResourcesModified': False}
    save_json(root / 'job.json', job)
    print(f'Prepared {len(durations)} RGBA frames, {size}, {sum(durations)} ms')


def import_key(args):
    root = args.work.resolve()
    job = load_job(root)
    if not 0 <= args.frame < job['frames']:
        raise ValueError('Keyframe outside source timeline')
    source = rgba(root / 'source' / f'{args.frame:04}.png')
    master = rgba(args.image)
    bbox = opaque_bounds(master)
    target = opaque_bounds(source)
    if not bbox or not target:
        raise ValueError('Empty image')
    alpha = np.array(master.getchannel('A'))
    if np.mean(alpha < 16) < 0.05:
        raise ValueError('Keyframe has no useful transparency; do not silently chroma-key it')
    # Uniform scale and placement only, retaining the drawing and alpha from imagegen.
    scale = min((target[2] - target[0]) / (bbox[2] - bbox[0]),
                (target[3] - target[1]) / (bbox[3] - bbox[1]))
    crop = master.crop(bbox)
    crop = crop.resize((max(1, round(crop.width * scale)), max(1, round(crop.height * scale))), Image.Resampling.LANCZOS)
    x = round((target[0] + target[2] - crop.width) / 2)
    y = target[3] - crop.height
    registered = Image.new('RGBA', source.size)
    registered.alpha_composite(crop, (x, y))
    registered.save(root / 'keys' / f'{args.frame:04}.png')
    src_mask = np.array(source.getchannel('A')) > 16
    key_mask = np.array(registered.getchannel('A')) > 16
    iou = float(np.logical_and(src_mask, key_mask).sum() / np.logical_or(src_mask, key_mask).sum())
    job['keys'][str(args.frame)] = {'master': str(args.image.resolve()), 'masterSha256': digest(args.image),
                                  'registeredSha256': digest(root / 'keys' / f'{args.frame:04}.png'),
                                  'alphaIoU': round(iou, 4), 'uniformScale': scale, 'offset': [x, y]}
    job['status'] = 'keyframes_ready'
    save_json(root / 'job.json', job)
    print(f'Key {args.frame}: silhouette IoU={iou:.3f} (inspect alignment before propagation)')


def position_map(size):
    width, height = size
    yy, xx = np.mgrid[:height, :width].astype(np.float32)
    return np.stack((xx * 255 / max(1, width - 1), yy * 255 / max(1, height - 1),
                     np.full_like(xx, 128)), axis=-1).astype(np.uint8)


def indices(text, count):
    if not text:
        return list(range(count))
    result = sorted(set(int(value) for value in text.split(',')))
    if not result or result[0] < 0 or result[-1] >= count:
        raise ValueError('Frame indices outside timeline')
    return result


def propagate(args):
    root = args.work.resolve()
    job = load_job(root)
    keys = sorted(map(int, job['keys']))
    if not keys:
        raise ValueError('Import at least one painted keyframe first')
    executable = args.ebsynth.resolve()
    if not executable.is_file():
        raise ValueError('EbSynth executable missing; run setup-ebsynth.ps1')
    recipe = {'keys': job['keys'], 'sourceSha256': job['sourceSha256'],
              'executableSha256': digest(executable), 'method': 'appearance-mask-flow-position-v1',
              'patchsize': 5, 'searchvoteiters': 4, 'patchmatchiters': 4}
    recipe_hash = hashlib.sha256(json.dumps(recipe, sort_keys=True).encode()).hexdigest()
    previous = root / 'recipe.json'
    if previous.exists() and json.loads(previous.read_text())['hash'] != recipe_hash:
        raise ValueError('Recipe changed. Use --fresh to invalidate derived output explicitly.')
    save_json(previous, {'hash': recipe_hash, 'recipe': recipe})
    position = position_map(tuple(job['size']))
    Image.fromarray(position).save(root / 'guides' / 'position-source.png')
    w, h = job['size']
    yy, xx = np.mgrid[:h, :w].astype(np.float32)
    selected = indices(args.frames, job['frames'])
    env = dict(os.environ, OMP_NUM_THREADS=str(args.threads))
    elapsed = time.monotonic()
    for number, index in enumerate(selected):
        output = root / 'frames' / f'{index:04}.png'
        if output.exists():
            print(f'{number+1}/{len(selected)} frame {index}: cached', flush=True)
            continue
        key = min(keys, key=lambda k: abs(k-index))
        if index == key:
            rgba(root / 'keys' / f'{key:04}.png').save(output)
        else:
            reference = np.array(matte(rgba(root / 'source' / f'{key:04}.png')))
            target = np.array(matte(rgba(root / 'source' / f'{index:04}.png')))
            flow = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM).calc(
                cv2.cvtColor(target, cv2.COLOR_RGB2GRAY), cv2.cvtColor(reference, cv2.COLOR_RGB2GRAY), None)
            target_position = cv2.remap(position, xx + flow[..., 0], yy + flow[..., 1],
                                        cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
            position_path = root / 'guides' / f'position-{index:04}.png'
            Image.fromarray(target_position).save(position_path)
            raw = root / 'synth' / f'{index:04}.png'
            command = [str(executable), '-style', str(root / 'keys' / f'{key:04}.png'),
                       '-guide', str(root / 'appearance' / f'{key:04}.png'), str(root / 'appearance' / f'{index:04}.png'), '-weight', '2',
                       '-guide', str(root / 'mask' / f'{key:04}.png'), str(root / 'mask' / f'{index:04}.png'), '-weight', '4',
                       '-guide', str(root / 'guides' / 'position-source.png'), str(position_path), '-weight', '4',
                       '-patchsize', '5', '-searchvoteiters', '4', '-patchmatchiters', '4',
                       '-uniformity', '3500', '-backend', 'cpu', '-output', str(raw)]
            with (root / 'logs' / f'{index:04}.txt').open('w') as log:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, env=env, check=True, timeout=120)
            rgba(raw).save(output)
        print(f'{number+1}/{len(selected)} frame {index}, key {key}, {time.monotonic()-elapsed:.1f}s', flush=True)
    job['status'] = 'propagated' if all((root/'frames'/f'{i:04}.png').exists() for i in range(job['frames'])) else 'partial_preview'
    job['recipeSha256'] = recipe_hash
    save_json(root / 'job.json', job)


def stabilize(args):
    root = args.work.resolve()
    job = load_job(root)
    verify_recipe(root, job)
    output = root/'stable-frames'
    output.mkdir(exist_ok=True)
    w, h = job['size']
    yy, xx = np.mgrid[:h,:w].astype(np.float32)
    previous = None
    previous_guide = None
    for index in range(job['frames']):
        frame = np.array(rgba(root/'frames'/f'{index:04}.png')).astype(np.float32)
        guide = np.array(matte(rgba(root/'source'/f'{index:04}.png')))
        if previous is not None:
            flow = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM).calc(
                cv2.cvtColor(guide,cv2.COLOR_RGB2GRAY), cv2.cvtColor(previous_guide,cv2.COLOR_RGB2GRAY),None)
            mx, my = xx+flow[...,0], yy+flow[...,1]
            warped = cv2.remap(previous,mx,my,cv2.INTER_LINEAR,borderMode=cv2.BORDER_CONSTANT)
            warped_guide = cv2.remap(previous_guide,mx,my,cv2.INTER_LINEAR,borderMode=cv2.BORDER_CONSTANT)
            error = np.mean(np.abs(guide.astype(np.float32)-warped_guide.astype(np.float32)),axis=2)
            # Stabilize only visible, confidently tracked paint. New/disoccluded
            # regions and changing expressions keep the current synthesized frame.
            weight = .8*np.clip(1-error/35,0,1)
            weight *= (warped[...,3]>220)&(frame[...,3]>220)
            frame[...,:3] = frame[...,:3]*(1-weight[...,None])+warped[...,:3]*weight[...,None]
        previous = frame.copy()
        previous_guide = guide
        Image.fromarray(np.clip(frame,0,255).astype(np.uint8),'RGBA').save(output/f'{index:04}.png')
    save_json(root/'stabilization.json', {'recipeSha256':job['recipeSha256'],
              'method':'source-motion-compensated-color-v1','maximumHistoryWeight':.8})
    print('Motion-compensated sequence:', output)


def review(args):
    root = args.work.resolve()
    job = load_job(root)
    sequence = getattr(args,'sequence','frames')
    suffix = '-stable' if sequence == 'stable-frames' else ''
    selected = indices(args.frames, job['frames']) if args.frames else sorted({round(i*(job['frames']-1)/7) for i in range(8)} | set(map(int, job['keys'])))
    selected = [i for i in selected if (root / sequence / f'{i:04}.png').exists()]
    if not selected:
        raise ValueError('No rendered frames to review')
    width, height = job['size']
    cols = min(6, len(selected))
    rows = (len(selected) + cols - 1) // cols
    board = Image.new('RGB', (cols*(width*2+20), rows*(height+36)), BG)
    draw = ImageDraw.Draw(board)
    for slot, index in enumerate(selected):
        x, y = (slot % cols)*(width*2+20), (slot//cols)*(height+36)
        draw.text((x+6, y+6), f'{index:04} ORIGINAL / REPAIRED', fill='white')
        board.paste(matte(rgba(root/'source'/f'{index:04}.png')), (x, y+30))
        board.paste(matte(rgba(root/sequence/f'{index:04}.png')), (x+width+10, y+30))
    board.save(root/f'comparison{suffix}.png')
    # Local, synchronized viewer. Draw individual PNGs to preserve original timing,
    # with explicit scrubbing and checkerboard/dark/light backgrounds for alpha QA.
    payload = json.dumps({'frames': job['frames'], 'durations': job['durationsMs'],
                          'available': [i for i in range(job['frames']) if (root/sequence/f'{i:04}.png').exists()]})
    page = '''<!doctype html><html lang="zh"><meta charset="utf-8"><title>桌宠素材修复对照</title>
<style>body{font:16px system-ui;background:#1d2533;color:#e8eef8;margin:28px}main{display:flex;gap:28px;flex-wrap:wrap}figure{margin:0}canvas{background:repeating-conic-gradient(#fff 0 25%,#d9dfe5 0 50%) 0/24px 24px;border-radius:8px}button,select,input{margin:12px 6px 12px 0;padding:8px}p{max-width:850px}a{color:#91c4ff}</style>
<h1>小汐 · 素材修复样片</h1><p>左侧原始动作，右侧关键帧精修及传播试验。此页面仅预览，没有替换软件内素材。检查脸型、手指、轮廓闪烁与关键帧切换。</p>
<button id="toggle">暂停</button><select id="background"><option value="">透明网格</option><option value="#273649">深色</option><option value="#f4f0e9">浅色</option></select><label>显示高度 <select id="size"><option>220</option><option selected>320</option><option>640</option></select></label><br>
<input id="seek" type="range" min="0" value="0" style="width:min(700px,80vw)"><span id="frame"></span><main><figure><figcaption>原始</figcaption><canvas id="before"></canvas></figure><figure><figcaption>修复试验</figcaption><canvas id="after"></canvas></figure></main>
<p><a href="comparison.png">关键帧对照图</a> · <a href="quality.json">质量检查</a> · <a href="candidate.webp">透明动画候选</a></p>
<script>const data=PAYLOAD;const keys=data.available;let pos=0,playing=true,last=null,elapsed=0,ready=false;const cache={};const seek=document.getElementById('seek');seek.max=keys.length-1;
function img(kind,n){let k=kind+n;if(!cache[k]){let i=new Image();i.src=kind+'/'+String(n).padStart(4,'0')+'.png';cache[k]=i;}return cache[k]}
function draw(){let n=keys[pos];for(let [id,kind] of [['before','source'],['after','frames']]){let c=document.getElementById(id),i=img(kind,n);if(i.complete&&i.naturalWidth){let h=Number(document.getElementById('size').value);c.width=Math.round(i.naturalWidth*h/i.naturalHeight);c.height=h;c.getContext('2d').drawImage(i,0,0,c.width,c.height)}}seek.value=pos;document.getElementById('frame').textContent='帧 '+n+' / '+(data.frames-1)}
function tick(t){if(ready&&playing&&last!==null){elapsed+=Math.min(t-last,250);while(elapsed>=data.durations[keys[pos]]){elapsed-=data.durations[keys[pos]];pos=(pos+1)%keys.length}}last=t;draw();requestAnimationFrame(tick)}
document.getElementById('toggle').onclick=()=>{playing=!playing;last=null;document.getElementById('toggle').textContent=playing?'暂停':'播放'};seek.oninput=()=>{pos=Number(seek.value);elapsed=0;playing=false;document.getElementById('toggle').textContent='播放';draw()};document.getElementById('background').onchange=e=>document.querySelectorAll('canvas').forEach(c=>c.style.background=e.target.value||'');Promise.all(keys.flatMap(n=>[img('source',n).decode(),img('frames',n).decode()])).then(()=>{ready=true;last=null}).catch(()=>{document.getElementById('frame').textContent='图片加载失败，请检查素材目录';playing=false});document.addEventListener('visibilitychange',()=>{last=null});requestAnimationFrame(tick);</script></html>'''
    page = page.replace('PAYLOAD',payload).replace("'frames'",repr(sequence))
    for name in ('comparison.png','quality.json','candidate.webp'):
        stem, extension = name.rsplit('.',1)
        page = page.replace(name,f'{stem}{suffix}.{extension}')
    (root/f'review{suffix}.html').write_text(page, encoding='utf-8')
    print(root/f'review{suffix}.html')


def pack(args):
    root = args.work.resolve()
    job = load_job(root)
    sequence = getattr(args,'sequence','frames')
    suffix = '-stable' if sequence == 'stable-frames' else ''
    files = [root/sequence/f'{i:04}.png' for i in range(job['frames'])]
    missing = [p.name for p in files if not p.is_file()]
    if missing:
        raise ValueError(f'Incomplete sequence: {len(missing)} frames missing, e.g. {missing[:4]}')
    verify_recipe(root, job)
    if sequence == 'stable-frames':
        if json.loads((root/'stabilization.json').read_text())['recipeSha256'] != job['recipeSha256']:
            raise ValueError('Stabilized frames belong to an older recipe')
    frames = [rgba(p) for p in files]
    if any(list(frame.size) != job['size'] for frame in frames):
        raise ValueError('Frame size mismatch')
    candidate = root/f'candidate{suffix}.webp'
    # Explicit keyframes avoid alpha loss in libwebp's small delta-frame optimization.
    frames[0].save(candidate, save_all=True, append_images=frames[1:],
                   duration=job['durationsMs'], loop=0, lossless=True, method=6, kmin=1, kmax=1)
    # A numeric check is evidence for timing and motion continuity, not aesthetic approval.
    changes = []
    areas = []
    borders = []
    previous = None
    for frame in frames:
        a = np.array(frame.getchannel('A'))
        areas.append(int((a > 16).sum()))
        borders.append(int((a[0] > 16).sum() + (a[-1] > 16).sum() + (a[:,0] > 16).sum() + (a[:,-1] > 16).sum()))
        pixels = np.array(matte(frame)).astype(np.float32)
        if previous is not None:
            changes.append(float(np.mean(np.abs(pixels - previous))))
        previous = pixels
    median = float(np.median(changes)) if changes else 0
    spikes = [{'frame': i+1, 'difference': round(v,3)} for i,v in enumerate(changes) if v > max(3, median*4)]
    with Image.open(candidate) as encoded:
        duration = 0
        decoded_durations = []
        decoded_alpha = []
        for i in range(encoded.n_frames):
            encoded.seek(i); encoded.load()
            duration += encoded.info['duration']
            decoded_durations.append(encoded.info['duration'])
            decoded_alpha.append(np.array(encoded.convert('RGBA').getchannel('A')))
        if duration != sum(job['durationsMs']):
            raise ValueError('Encoded timeline duration changed')
        # WebP may combine identical adjacent frames. Compare alpha on the input
        # timeline, rather than assuming the encoder always retains frame count.
        output_index = 0
        input_time = 0
        output_end = decoded_durations[0]
        for frame, frame_duration in zip(frames, job['durationsMs']):
            while input_time >= output_end:
                output_index += 1
                output_end += decoded_durations[output_index]
            if not np.array_equal(decoded_alpha[output_index],np.array(frame.getchannel('A'))):
                raise ValueError('Encoder changed transparent alpha')
            input_time += frame_duration
        report = {'inputFrames': job['frames'], 'encodedFrames': encoded.n_frames, 'durationMs': duration,
                  'dimensions': job['size'], 'alphaAreaRange': [min(areas),max(areas)],
                  'borderPixelsMax': max(borders), 'adjacentDifferenceMedian': round(median,3),
                  'alphaVerifiedOnInputTimeline': True,
                  'potentialDiscontinuities': spikes, 'visualApproval': 'pending',
                  'activeResourcesModified': False, 'sha256': digest(candidate)}
    save_json(root/f'quality{suffix}.json', report)
    print(json.dumps(report, ensure_ascii=False))


def export_preview(args):
    root = args.work.resolve()
    job = load_job(root)
    verify_recipe(root, job)
    destination = args.destination.resolve()
    destination.mkdir(parents=True, exist_ok=True)
    exported = []
    for suffix in ('', '-stable'):
        quality = root/f'quality{suffix}.json'
        if not quality.exists():
            continue
        report = json.loads(quality.read_text(encoding='utf-8'))
        candidate = root/f'candidate{suffix}.webp'
        if digest(candidate) != report['sha256']:
            raise ValueError('Preview and quality report do not match; repack first')
        for file in (candidate, quality, root/f'comparison{suffix}.png'):
            if file.is_file():
                shutil.copy2(file, destination/file.name)
                exported.append({'path': file.name, 'sha256': digest(file)})
    keys = sorted(map(int, job['keys']))
    width, height = job['size']
    board = Image.new('RGB', (len(keys)*(width+16), 2*(height+32)), BG)
    draw = ImageDraw.Draw(board)
    for column, key in enumerate(keys):
        for row, (folder, label) in enumerate((('source','ORIGINAL'),('keys','REFINED KEYFRAME'))):
            x, y = column*(width+16), row*(height+32)
            draw.text((x+8,y+8), f'{label} {key:04}', fill='white')
            board.paste(matte(rgba(root/folder/f'{key:04}.png')), (x+8,y+28))
    board.save(destination/'keyframes-comparison.png')
    exported.append({'path':'keyframes-comparison.png','sha256':digest(destination/'keyframes-comparison.png')})
    save_json(destination/'manifest.json', {'sourceSha256':job['sourceSha256'],
              'recipeSha256':job['recipeSha256'], 'visualApproval':'pending',
              'activeResourcesModified':False, 'files':exported})
    print('Saved review-only assets:', destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('prepare'); p.add_argument('--source', type=Path, required=True)
    p.set_defaults(run=prepare)
    p = commands.add_parser('import-key'); p.add_argument('--frame', type=int, required=True)
    p.add_argument('--image', type=Path, required=True); p.set_defaults(run=import_key)
    p = commands.add_parser('propagate'); p.add_argument('--ebsynth', type=Path, required=True)
    p.add_argument('--frames'); p.add_argument('--threads', type=int, default=4)
    p.add_argument('--fresh', action='store_true'); p.set_defaults(run=propagate)
    p = commands.add_parser('stabilize'); p.set_defaults(run=stabilize)
    p = commands.add_parser('review'); p.add_argument('--frames')
    p.add_argument('--sequence',choices=['frames','stable-frames'],default='frames'); p.set_defaults(run=review)
    p = commands.add_parser('pack'); p.add_argument('--sequence',choices=['frames','stable-frames'],default='frames'); p.set_defaults(run=pack)
    p = commands.add_parser('export-preview'); p.add_argument('--destination',type=Path,required=True); p.set_defaults(run=export_preview)
    for command in commands.choices.values():
        command.add_argument('--work', type=Path, required=True)
    args = parser.parse_args()
    if getattr(args, 'fresh', False):
        # Delete only known derived files inside this explicit job directory.
        root = args.work.resolve()
        load_job(root)
        for folder in ('frames', 'synth', 'guides', 'logs'):
            for file in (root/folder).glob('*'):
                if file.is_file() and file.suffix in ('.png','.txt'):
                    file.unlink()
        (root/'recipe.json').unlink(missing_ok=True)
    args.run(args)


if __name__ == '__main__':
    main()
