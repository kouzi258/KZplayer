"""Package native-imagegen sprite sheets; all drawing is in the reviewed source PNGs.

Pillow reads metadata/audits. FFmpeg crops cells, preserves alpha, scales uniformly,
and encodes animations. No painted replacements or optical-flow frames are invented.
Existing resource aliases stay stable; --install switches qrc only after full coverage.
"""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import subprocess
import xml.etree.ElementTree as ET
from PIL import Image
import numpy as np
from scipy.ndimage import label, find_objects

ROOT = Path(__file__).resolve().parents[1]
PET = ROOT / "plugins/desktop_pet"
ART = PET / "assets/generated/unified-style"
WORK = ROOT / "build/pet-style-20260929/cells"
OUT = ART / "runtime"
EIGHT = {'dance', 'hand-wave', 'walk', 'sit', 'tumble', 'stretch', 'yawn',
         'think', 'startled', 'cheer', 'stomp'}
NAMES = ['idle', 'expressions', 'welcome', 'play', 'eat', 'eat-return', 'pet',
         'sleep', 'dance', 'dance-end', 'hand-wave', 'walk', 'drag', 'peek',
         'sit', 'tumble', 'nod', 'stretch', 'yawn', 'think', 'startled',
         'cheer', 'stomp', 'side-peek', 'sing', 'repairs']


def ff(*args):
    subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', *map(str, args)], check=True)


def cell(name, index):
    return WORK / name / f'{index}.png'


def sprite_boxes(source, count):
    # Generated drawings can cross a nominal grid line. Locate the separate
    # silhouettes before cropping so a tail is not cut off into the next cell.
    with Image.open(source) as im:
        alpha = np.array(im.convert('RGBA'))[:, :, 3]
    labels, _ = label(alpha > 16)
    boxes = []
    for component, slices in enumerate(find_objects(labels), 1):
        if np.count_nonzero(labels[slices] == component) < 10000:
            continue
        ys, xs = slices
        boxes.append((xs.start, ys.start, xs.stop, ys.stop))
    assert len(boxes) == count, (source, len(boxes), count)
    # Feet/ledge baselines are shared within each row, including crouched poses.
    boxes.sort(key=lambda box: box[3])
    cols = count // 2
    return sorted(boxes[:cols]) + sorted(boxes[cols:])


def extract(name):
    source = ART / f'{name}-sheet.png'
    count = 8 if name in EIGHT else 6
    with Image.open(source) as im:
        assert im.mode == 'RGBA' and im.size == (1536, 1024), (source, im.mode, im.size)
    folder = WORK / name
    folder.mkdir(parents=True, exist_ok=True)
    boxes = sprite_boxes(source, count)
    scale = 300 / max(b[3] - b[1] for b in boxes) if name == 'peek' else .60
    if name == 'side-peek':
        scale = min(.56, 154 / max(b[2]-b[0]+4 for b in boxes))
    for i, (left, top, right, bottom) in enumerate(boxes):
        target = cell(name, i)
        if target.exists() and target.stat().st_mtime > max(source.stat().st_mtime, Path(__file__).stat().st_mtime):
            continue
        x, y = max(0, left-2), max(0, top-2)
        w, h = min(1536, right+2)-x, min(1024, bottom+2)-y
        vf = f'crop={w}:{h}:{x}:{y}'
        if name == 'expressions':
            vf += ',scale=480:480:force_original_aspect_ratio=decrease:flags=lanczos,pad=512:512:(ow-iw)/2:(oh-ih)/2:color=black@0'
        elif name == 'side-peek':
            # The first column of visible pixels is the screen edge, with room
            # beyond the tail on the opposite side. Never stretch the face.
            x, w = left, min(1536, right+2)-left
            vf = f'crop={w}:{h}:{x}:{y},scale={round(w*scale)}:{round(h*scale)}:flags=lanczos,pad=160:320:0:312-ih:color=black@0'
        else:
            vf += f',scale={round(w*scale)}:{round(h*scale)}:flags=lanczos,pad=320:320:(ow-iw)/2:312-ih:color=black@0'
        ff('-i', source, '-vf', vf, '-frames:v', 1, target)


def webp_delays(path, target_ms):
    # The concat sentinel ensures that the last drawing survives the encoder.
    # Remove its extra delay without altering a single pixel.
    data = bytearray(path.read_bytes())
    pos, total, delay = 12, 0, None
    while pos + 8 <= len(data):
        size = int.from_bytes(data[pos+4:pos+8], 'little')
        if data[pos:pos+4] == b'ANMF':
            delay = pos + 20
            total += int.from_bytes(data[delay:delay+3], 'little')
        pos += 8 + size + (size % 2)
    assert delay is not None, path
    final = int.from_bytes(data[delay:delay+3], 'little') + target_ms - total
    assert 0 < final < 0x1000000, (path, final)
    data[delay:delay+3] = final.to_bytes(3, 'little')
    path.write_bytes(data)


def animate(alias, frames, delays, loop=False, filter_extra=''):
    target = OUT / alias
    target.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(delays, int):
        delays = [delays] * len(frames)
    assert len(frames) == len(delays)
    playlist = WORK / (target.stem + '-concat.txt')
    lines = []
    for frame, ms in zip(frames, delays):
        lines += [f"file '{frame.as_posix()}'", 'option framerate 1000', f'duration {ms/1000:.3f}']
    lines += [f"file '{frames[-1].as_posix()}'", 'option framerate 1000']
    playlist.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    if target.suffix == '.webp':
        ff('-f', 'concat', '-safe', 0, '-i', playlist, '-vf', (filter_extra + ',' if filter_extra else '') + 'format=bgra',
           '-fps_mode', 'vfr', '-c:v', 'libwebp_anim', '-lossless', 1, '-loop', 0 if loop else 1, target)
        webp_delays(target, sum(delays))
    else:
        graph = '[0:v]split[a][b];[a]palettegen=reserve_transparent=1[p];[b][p]paletteuse=alpha_threshold=128'
        ff('-f', 'concat', '-safe', 0, '-i', playlist, '-filter_complex', graph,
           '-fps_mode', 'vfr', '-t', sum(delays)/1000, '-loop', 0,
           '-final_delay', delays[-1]//10, target)


def seq(name, indices=None):
    if indices is None:
        indices = range(8 if name in EIGHT else 6)
    return [cell(name, i) for i in indices]


def strip(alias, frames):
    target = OUT / alias
    target.parent.mkdir(parents=True, exist_ok=True)
    args = []
    for path in frames:
        args += ['-i', path]
    graph = ';'.join(f'[{i}:v]scale=256:256:flags=lanczos[f{i}]' for i in range(len(frames)))
    graph += ';' + ''.join(f'[f{i}]' for i in range(len(frames))) + f'hstack=inputs={len(frames)}'
    if len(frames) == 1:
        ff(*args, '-vf', 'scale=256:256:flags=lanczos', '-frames:v', 1, target)
    else:
        ff(*args, '-filter_complex', graph, '-frames:v', 1, target)


def build():
    for name in NAMES:
        extract(name)
    # Reviewed replacement drawings for source poses whose tails touched the
    # outside of the generated sheet. These are redraws, not clipped repairs.
    for name, index, replacement in [
        ('yawn',3,0), ('yawn',7,4), ('tumble',3,1), ('cheer',3,2),
        ('cheer',7,4), ('sit',7,3), ('think',7,4),
        ('stomp',7,4), ('dance',7,5)]:
        shutil.copy2(cell('repairs',replacement),cell(name,index))
    for alias, name, indices in [
        ('idle','idle',[0,1,2]), ('celebrate','dance',[1,3,5]), ('joy','pet',[2,3]),
        ('eat','eat',[0,2,4]), ('play','play',[0,2,4]), ('drag','drag',[1]),
        ('sleep','sleep',[3,4]), ('wake','sleep',[2,0]), ('welcome','welcome',[2,4])]:
        strip(alias+'.png', seq(name, indices))
    for i, mood in enumerate(['happy','angry','sad','joy','surprised','cry']):
        target = OUT / 'stickers' / (mood+'.png')
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(cell('expressions',i),target)
    for name in ['nod','stretch','yawn','think','startled','cheer','peek']:
        animate('anim/'+name+'.webp',seq(name),300)
    animate('anim/stomp.webp',seq('stomp',[0,1,2,4,5,6,7]),[300,300,300,600,300,300,300])
    for name in ['pet','sing','drag']:
        animate('anim/'+name+'.webp',seq(name),300,loop=True)
    animate('anim/eat.webp',seq('eat')*2,240)
    animate('anim/eat-entry.webp',seq('eat-return',[5,4,3,2,1,0]),180)
    animate('anim/eat-return.webp',seq('eat-return'),220)
    animate('anim/sit-idle.webp',seq('sit'),350)
    animate('anim/sit-return.webp',seq('sit',[4,3,2,1,0]),240)
    animate('anim/tumble.webp',seq('tumble',[0,1,2,3,4]),320)
    animate('anim/tumble-return.webp',seq('tumble',[4,5,6,7]),280)
    animate('anim/sleep-in.webp',seq('sleep',[0,1,2,3]),500)
    animate('anim/sleep-loop.webp',seq('sleep',[3,4,5,4]),800,loop=True)
    animate('anim/dance-in.webp',[cell('idle',0)]+seq('dance',[0,1,0]),240)
    animate('anim/dance-loop.webp',seq('dance'),400,loop=True)
    animate('anim/dance-end.webp',seq('dance-end'),300)
    animate('anim/walk-right.webp',seq('walk'),250,loop=True)
    animate('anim/walk-left.webp',seq('walk'),250,loop=True,filter_extra='hflip')
    for key,name in [('side-step','dance'),('hand-wave','hand-wave')]:
        animate('dance-'+key+'.gif',seq(name),[380,370]*4,loop=True)
    # Docking keeps narrow canvases and mirrored eyes; geometry is reviewed separately.
    edges=seq('side-peek',[0,1,2,1,0])
    for direction in ['left','right']:
        animate('anim/peek-side-'+direction+'.webp',edges,[3400,80,120,80,3520],True,
                'hflip' if direction=='right' else '')
    boxes = sprite_boxes(ART/'peek-sheet.png',6)
    for i in [3,4,5]:
        x,y,right,bottom=boxes[i]
        w,h=right-x,bottom-y
        ff('-i',ART/'peek-sheet.png','-vf',
           f'crop={w}:{h}:{x}:{y},scale={round(w*.435)}:{round(h*.435)}:flags=lanczos,pad=198:145:(ow-iw)/2:oh-ih:color=black@0',
           '-frames:v',1,WORK/f'bottom-{i}.png')
    animate('anim/peek-top.webp',[WORK/f'bottom-{i}.png' for i in [3,4,5,4]],900,True)
    manifest={'style':'whale-maid-unified-20260929','generator':'image_gen.imagegen',
              'reference':'../../character-reference.png','prompts':'../../prompts.json','resources':{}}
    for path in sorted(OUT.rglob('*')):
        if path.suffix not in {'.webp','.png','.gif'}: continue
        with Image.open(path) as im:
            duration=0
            for i in range(getattr(im,'n_frames',1)):
                im.seek(i);im.load();duration+=im.info.get('duration',0)
            manifest['resources'][path.relative_to(OUT).as_posix()]={
                'size':im.size,'frames':getattr(im,'n_frames',1),'durationMs':duration,
                'sha256':hashlib.sha256(path.read_bytes()).hexdigest()}
    (OUT/'anim/manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')


def install():
    qrc=PET/'desktoppet.qrc'
    tree=ET.parse(qrc)
    for node in tree.findall('.//file'):
        alias=node.attrib['alias']
        if Path(alias).suffix not in {'.png','.webp','.gif','.json'}: continue
        replacement=OUT/alias
        assert replacement.is_file(), f'Missing active asset: {alias}'
        node.text=replacement.relative_to(PET).as_posix()
    ET.indent(tree,space='  ')
    tree.write(qrc,encoding='unicode')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--extract-only',action='store_true')
    parser.add_argument('--install',action='store_true')
    args=parser.parse_args()
    if args.extract_only:
        for name in NAMES:
            if (ART/f'{name}-sheet.png').exists(): extract(name)
    else:
        build()
        if args.install: install()
