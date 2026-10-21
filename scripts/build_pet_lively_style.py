"""Register native-imagegen redraws to the original motion and encode real frames.

No frame duplication, optical-flow synthesis or opacity morphing. Pillow/NumPy
inspect alpha geometry; FFmpeg crops, scales and packages the reviewed drawings.
"""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import xml.etree.ElementTree as ET
import numpy as np
from PIL import Image
import build_pet_unified_style as encoder

ROOT=Path(__file__).resolve().parents[1]
PET=ROOT/'plugins/desktop_pet'
ART=PET/'assets/generated/lively-style'
BASE=PET/'assets/generated/unified-style/runtime'
WORK=ROOT/'build/pet-lively-20260929/cells'
OUT=ART/'runtime'
encoder.WORK=WORK
encoder.OUT=OUT

def drawings(path):
    with Image.open(path) as im:
        assert im.mode=='RGBA' and im.size==(1536,1024),(path,im.mode,im.size)
        a=np.array(im)[:,:,3]
    # A toe and the next row's bonnet may touch by one antialiased pixel, so
    # connected-component count alone cannot separate dense sheets. Locate
    # the transparent gutters near each expected boundary before reading bounds.
    def gutter(projection,expected):
        lo,hi=expected-36,expected+37
        values=projection[lo:hi]
        candidates=np.flatnonzero(values==values.min())+lo
        return int(min(candidates,key=lambda value:abs(value-expected)))
    rows=[0]+[gutter((a>16).sum(axis=1),256*r) for r in range(1,4)]+[1024]
    ordered=[]
    for row in range(4):
        y0,y1=rows[row:row+2]
        cols=[0]+[gutter((a[y0:y1]>16).sum(axis=0),256*c) for c in range(1,6)]+[1536]
        for col in range(6):
            x0,x1=cols[col:col+2]
            ys,xs=np.where(a[y0:y1,x0:x1]>16)
            assert len(xs)>1500,(path,row,col,'empty or malformed drawing')
            ordered.append([int(xs.min())+x0,int(ys.min())+y0,int(xs.max()+1)+x0,int(ys.max()+1)+y0,x0,y0,x1,y1])
    return ordered

def extract(job):
    name,page=job['name'],job['page']
    source=ART/f'{name}-{page}.png'
    folder=WORK/name;folder.mkdir(parents=True,exist_ok=True)
    boxes=drawings(source)
    for slot,(left,top,right,bottom,cx0,cy0,cx1,cy1) in enumerate(boxes):
        target=folder/f'{page*24+slot:03}.png'
        if target.exists() and target.stat().st_mtime>max(source.stat().st_mtime,Path(__file__).stat().st_mtime):continue
        x,y=max(cx0,left-2),max(cy0,top-2)
        w,h=min(cx1,right+2)-x,min(cy1,bottom+2)-y
        desired=job['frames'][slot]['targetBounds']
        settling={'cheer','nod','stretch','yawn','think','startled','stomp','dance-end'}
        index=page*24+slot
        if name in settling and index>=job['count']-6:
            blend=(index-(job['count']-7))/6
            center=(desired[0]+desired[2])/2
            center+=(160-center)*blend
            width=desired[2]-desired[0]
            height=desired[3]-desired[1]
            height+=(295-height)*blend
            baseline=desired[3]+(312-desired[3])*blend
            desired=[center-width/2,baseline-height,center+width/2,baseline]
        scale=(desired[3]-desired[1])/max(1,bottom-top)
        canvas=(320,320)
        if name=='peek-top':
            canvas=(198,145);scale=min(188/w,136/h)
            sw,sh=round(w*scale),round(h*scale)
            px,py=(198-sw)//2,145-sh
        else:
            scale=min(scale,304/h,304/w)
            sw,sh=round(w*scale),round(h*scale)
            px=max(4,min(316-sw,round((desired[0]+desired[2]-sw)/2)))
            py=max(4,min(316-sh,round(desired[1]-(top-y)*scale)))
        encoder.ff('-i',source,'-vf',f'crop={w}:{h}:{x}:{y},scale={sw}:{sh}:flags=lanczos,pad={canvas[0]}:{canvas[1]}:{px}:{py}:color=black@0',
                   '-frames:v',1,target)

def frames(name,count):
    return [WORK/name/f'{i:03}.png' for i in range(count)]

def delays(count,duration):
    # Millisecond error diffusion preserves the total, e.g. 83/84 ms at 12 fps.
    return [round((i+1)*duration/count)-round(i*duration/count) for i in range(count)]

def extract_additional(spec):
    name=spec['name']
    pages=[drawings(ART/f'{name}-{p}.png') for p in range(spec['pages'])]
    # One scale for the whole take: crouching must lower the head, not enlarge it.
    all_boxes=[box for page in pages for box in page]
    scale=min(295/max(b[3]-b[1] for b in all_boxes),
              300/max(b[2]-b[0]+4 for b in all_boxes))
    side=name=='side-peek'
    if side:scale=min(scale,154/max(b[2]-b[0]+2 for b in all_boxes))
    preceding={'eat-return':'eat','sit-return':'sit-idle','tumble-return':'tumble'}.get(name)
    landing=None
    if preceding:
        with Image.open(frames(preceding,48)[-1]) as im:
            landing=im.getchannel('A').getbbox()
    folder=WORK/name;folder.mkdir(parents=True,exist_ok=True)
    for page,boxes in enumerate(pages):
        source=ART/f'{name}-{page}.png'
        for slot,(left,top,right,bottom,cx0,cy0,cx1,cy1) in enumerate(boxes):
            target=folder/f'{page*24+slot:03}.png'
            if target.exists() and target.stat().st_mtime>max(source.stat().st_mtime,Path(__file__).stat().st_mtime):continue
            x,y=max(cx0,left-(0 if side else 2)),max(cy0,top-2)
            w,h=min(cx1,right+2)-x,min(cy1,bottom+2)-y
            frame_scale=scale
            center,baseline=160,312
            if landing:
                # Match the preceding take at the seam, then settle to the
                # standing scale. Independent sheets have different margins.
                t=(page*24+slot)/(spec['count']-1)
                t=t*t*(3-2*t)
                start_scale=(landing[3]-landing[1])/(all_boxes[0][3]-all_boxes[0][1])
                frame_scale=start_scale+(scale-start_scale)*t
                center=(landing[0]+landing[2])/2
                center+=(160-center)*t
                baseline=landing[3]+(312-landing[3])*t
            frame_scale=min(frame_scale,304/w,304/h)
            sw,sh=round(w*frame_scale),round(h*frame_scale)
            width=160 if side else 320
            px=0 if side else max(4,min(316-sw,round(center-sw/2)))
            py=max(4,min(316-sh,round(baseline-sh)))
            encoder.ff('-i',source,'-vf',f'crop={w}:{h}:{x}:{y},scale={sw}:{sh}:flags=lanczos,pad={width}:320:{px}:{py}:color=black@0',
                       '-frames:v',1,target)

def manifest():
    result={'style':'whale-maid-lively-20260929','generator':'image_gen.imagegen',
            'reference':'../../../unified-style/character-reference.png',
            'motionReference':'../../motion-reference.json','resources':{}}
    for path in sorted(OUT.rglob('*')):
        if path.suffix not in {'.png','.gif','.webp'}:continue
        with Image.open(path) as im:
            durations=[]
            for i in range(getattr(im,'n_frames',1)):
                im.seek(i);im.load();durations.append(im.info.get('duration',0))
            result['resources'][path.relative_to(OUT).as_posix()]={
                'size':im.size,'frames':len(durations),'durationMs':sum(durations),
                'sha256':hashlib.sha256(path.read_bytes()).hexdigest()}
    (OUT/'anim/manifest.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')

def install():
    qrc=PET/'desktoppet.qrc';tree=ET.parse(qrc)
    resource=tree.find('qresource')
    aliases={node.attrib['alias'] for node in resource.findall('file')}
    for name in ['idle','play','wake','welcome']:
        alias=f'anim/{name}.webp'
        if alias not in aliases:ET.SubElement(resource,'file',{'alias':alias})
    for node in tree.findall('.//file'):
        alias=node.attrib['alias']
        if Path(alias).suffix not in {'.png','.gif','.webp','.json'}:continue
        assert (OUT/alias).is_file(),alias
        node.text=(OUT/alias).relative_to(PET).as_posix()
    ET.indent(tree,space='  ');tree.write(qrc,encoding='unicode')

def build(partial=False):
    WORK.mkdir(parents=True,exist_ok=True)
    jobs=json.loads((ART/'motion-reference.json').read_text(encoding='utf-8'))
    for job in jobs:
        if (ART/f"{job['name']}-{job['page']}.png").exists():extract(job)
        elif not partial:raise FileNotFoundError(job['name'])
    additional=json.loads((ART/'additional-shots.json').read_text(encoding='utf-8'))
    for spec in additional:
        if all((ART/f"{spec['name']}-{p}.png").exists() for p in range(spec['pages'])):extract_additional(spec)
        elif not partial:raise FileNotFoundError(spec['name'])
    if partial:return
    shutil.copytree(BASE,OUT,dirs_exist_ok=True)
    loops={'sing','drag','walk-right','dance-loop','sleep-loop','peek-top'}
    for job in jobs:
        if job['page']!=0:continue
        name,count,duration=job['name'],job['count'],job['durationMs']
        encoder.animate('anim/'+name+'.webp',frames(name,count),delays(count,duration),name in loops and name!='eat')
    walk=next(j for j in jobs if j['name']=='walk-right')
    encoder.animate('anim/walk-left.webp',frames('walk-right',walk['count']),delays(walk['count'],walk['durationMs']),True,'hflip')
    for spec in additional:
        name=spec['name']
        if name in {'side-peek','hand-wave'}:continue
        encoder.animate('anim/'+name+'.webp',frames(name,spec['count']),delays(spec['count'],spec['durationMs']),name=='idle')
    # Putting the bowl away is reversible; chewing is deliberately not reversed.
    encoder.animate('anim/eat-entry.webp',list(reversed(frames('eat-return',24))),delays(24,2000))
    # Rest with eyes open at the seam, then a short continuous lean/blink/retreat.
    edges=frames('side-peek',24)
    for direction in ['left','right']:
        encoder.animate('anim/peek-side-'+direction+'.webp',edges+[edges[0]],
                        [3000]+delays(23,1400)+[3000],True,'hflip' if direction=='right' else '')
    # Preserve preset paths and 3 s source timing; the player defaults to 75%.
    for alias,sequence in [('dance-side-step.gif',frames('dance-loop',48)),
                           ('dance-hand-wave.gif',frames('hand-wave',48))]:
        encoder.animate(alias,sequence,[60,60,60,70]*12,True)
    manifest()

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('--partial',action='store_true');ap.add_argument('--install',action='store_true');args=ap.parse_args()
    build(args.partial)
    if args.install:
        assert not args.partial
        install()
