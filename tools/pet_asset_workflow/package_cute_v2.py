"""Package shared-model redraws for design review, without activating them.

Animation previews are explicitly key-pose storyboards, not completed motion.
The original 1963-frame animation library is retained until motion review passes.
"""
from pathlib import Path
import hashlib
import html
import json

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageOps

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT/'plugins/desktop_pet/assets/generated/cute-v2'
OUT = ART/'preview'
EIGHT = {'nod','walk','dance','hand-wave','sit','tumble','stretch','yawn','think','startled','cheer','stomp'}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def save_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2)+'\n',encoding='utf-8')


def mapping():
    result={}
    for alias,name,indices in [
        ('idle','idle',[0,2,1]),('celebrate','dance',[1,3,5]),('joy','pet',[2,3]),
        ('eat','eat',[0,2,4]),('play','play',[0,2,4]),('drag','drag',[1]),
        ('sleep','sleep',[3,4]),('wake','sleep',[2,0]),('welcome','welcome',[2,4])]:
        result[alias+'.png']={'sheet':name,'indices':indices}
    for i,mood in enumerate(['happy','angry','sad','joy','surprised','cry']):
        result['stickers/'+mood+'.png']={'sheet':'expressions','indices':[i]}
    for name in ['nod','stretch','yawn','think','startled','cheer','stomp','pet','sing','drag','peek','eat','dance-end']:
        result['anim/'+name+'.webp']={'sheet':name,'indices':list(range(8 if name in EIGHT else 6))}
    for alias,name,indices,flip in [
        ('eat-entry','eat-return',[5,4,3,2,1,0],False),('eat-return','eat-return',list(range(6)),False),
        ('sit-idle','sit',[3,4,5,4],False),('sit-return','sit',[5,6,7],False),
        ('tumble','tumble',[0,1,2,3,4],False),('tumble-return','tumble',[4,5,6,7],False),
        ('sleep-in','sleep',[0,1,2,3],False),('sleep-loop','sleep',[3,4,5,4],False),
        ('dance-in','dance',[0,1,2],False),('dance-loop','dance',list(range(8)),False),
        ('walk-right','walk',list(range(8)),False),('walk-left','walk',list(range(8)),True),
        ('peek-top','peek',[3,4,5,4],False),('peek-side-left','side-peek',list(range(6)),False),
        ('peek-side-right','side-peek',list(range(6)),True)]:
        result['anim/'+alias+'.webp']={'sheet':name,'indices':indices,'mirrorForReview':flip}
    result['dance-side-step.gif']={'sheet':'dance','indices':list(range(8))}
    result['dance-hand-wave.gif']={'sheet':'hand-wave','indices':list(range(8))}
    return result


def extract(name):
    path=ART/f'{name}-sheet.png'
    if not path.exists():
        return None
    with Image.open(path) as source:
        image=source.convert('RGBA')
    count=8 if name in EIGHT else 6
    cols=count//2
    alpha=np.array(image.getchannel('A'))
    if np.mean(alpha<16)<.05:
        raise ValueError(f'{name}: no useful transparent background')
    _,_,stats,centers=cv2.connectedComponentsWithStats((alpha>32).astype(np.uint8),8)
    components=[tuple(int(v) for v in s[:4]) for s in stats[1:] if s[4]>6000]
    boxes=[]
    method='grid'
    # Locate whole silhouettes when possible, allowing a tail to cross the
    # nominal grid line. Portraits may intentionally meet the crop at shoulders.
    if len(components)==count:
        components.sort(key=lambda b:b[1]+b[3]/2)
        for row in range(2):
            for x,y,w,h in sorted(components[row*cols:(row+1)*cols],key=lambda b:b[0]):
                boxes.append((max(0,x-2),max(0,y-2),min(image.width,x+w+2),min(image.height,y+h+2)))
        method='separate-silhouettes'
    else:
        for i in range(count):
            x0=round(i%cols*image.width/cols);x1=round((i%cols+1)*image.width/cols)
            y0=round(i//cols*image.height/2);y1=round((i//cols+1)*image.height/2)
            cell=image.crop((x0,y0,x1,y1))
            bounds=cell.getchannel('A').point(lambda a:255 if a>32 else 0).getbbox()
            if not bounds:
                raise ValueError(f'{name}: missing pose {i}')
            boxes.append((x0+bounds[0],y0+bounds[1],x0+bounds[2],y0+bounds[3]))
    # Same scale across a sheet; no separate resize per pose that would enlarge
    # sitting/low-head poses to the height of a standing character.
    scale=min(288/max(b[2]-b[0] for b in boxes),288/max(b[3]-b[1] for b in boxes))
    result=[]
    issues=[]
    for index,box in enumerate(boxes):
        crop=image.crop(box)
        crop=crop.resize((max(1,round(crop.width*scale)),max(1,round(crop.height*scale))),Image.Resampling.LANCZOS)
        frame=Image.new('RGBA',(320,320))
        frame.alpha_composite(crop,((320-crop.width)//2,308-crop.height))
        result.append(frame)
        touches=((box[0]==0 and np.any(alpha[box[1]:box[3],0]>32)) or
                 (box[2]==image.width and np.any(alpha[box[1]:box[3],-1]>32)) or
                 (box[1]==0 and np.any(alpha[0,box[0]:box[2]]>32)) or
                 (box[3]==image.height and np.any(alpha[-1,box[0]:box[2]]>32)))
        if touches:
            issues.append({'pose':index,'issue':'source-at-sheet-edge; inspect for clipping'})
    if method=='grid':
        issues.append({'issue':'silhouettes-not-separated; inspect cell boundaries'})
    return result,{'sheet':path.name,'sha256':digest(path),'poses':count,'cropMethod':method,'issues':issues}


def build():
    OUT.mkdir(exist_ok=True)
    for folder in ['posters','storyboards','strips','stickers','originals']:
        (OUT/folder).mkdir(exist_ok=True)
    coverage=json.loads((ART/'coverage.json').read_text(encoding='utf-8'))
    choices=mapping()
    if set(choices)!=set(coverage['resources']):
        raise ValueError('Resource mapping no longer matches active qrc')
    sheets={}
    reports={}
    for name in sorted({v['sheet'] for v in choices.values()}):
        item=extract(name)
        if item is not None:
            sheets[name],reports[name]=item
    cards=[]
    for alias,entry in coverage['resources'].items():
        config=choices[alias]
        name=config['sheet']
        slug=alias.replace('/','--').rsplit('.',1)[0]
        with Image.open(ROOT/entry['source']) as original:
            if entry['kind']=='sprite-strip':
                original=original.crop((0,0,original.width//entry['sourceFrames'],original.height))
            else:
                original.seek(min(entry['sourceFrames']-1,entry['sourceFrames']//3))
            old=original.convert('RGBA')
            old.thumbnail((300,300),Image.Resampling.LANCZOS)
            canvas=Image.new('RGBA',(320,320))
            canvas.alpha_composite(old,((320-old.width)//2,308-old.height))
            canvas.save(OUT/'originals'/f'{slug}.png')
        entry['designMapping']=config
        if name not in sheets:
            entry['status']='pending'
            entry['candidate']=None
            continue
        frames=[sheets[name][i].copy() for i in config['indices']]
        if config.get('mirrorForReview'):
            frames=[ImageOps.mirror(frame) for frame in frames]
        frames[0].save(OUT/'posters'/f'{slug}.png')
        if entry['kind']=='portrait':
            candidate=OUT/'stickers'/Path(alias).name
            frames[0].save(candidate)
        elif entry['kind']=='sprite-strip':
            candidate=OUT/'strips'/Path(alias).name
            strip=Image.new('RGBA',(320*len(frames),320))
            for i,frame in enumerate(frames):
                strip.alpha_composite(frame,(320*i,0))
            strip.save(candidate)
        else:
            candidate=OUT/'storyboards'/f'{slug}.webp'
            frames[0].save(candidate,save_all=True,append_images=frames[1:],duration=350,loop=0,
                           lossless=True,kmin=1,kmax=1,method=4)
        entry.update({'status':'redrawn-keyposes-awaiting-review','candidate':candidate.relative_to(ART).as_posix(),
                      'candidateSha256':digest(candidate),'motionStatus':'not-validated' if entry['kind']=='animation' else 'not-applicable',
                      'sheetReview':reports[name]})
        cards.append(f'<article data-kind="{entry["kind"]}"><h2>{html.escape(alias)}</h2><div class="pair"><figure><img src="originals/{slug}.png"><figcaption>原版参考</figcaption></figure><figure><img src="posters/{slug}.png"><figcaption>统一设计候选</figcaption></figure></div><p><a href="../{name}-sheet.png">查看完整画稿</a> · <a href="{candidate.relative_to(OUT).as_posix()}">查看候选{ "分镜" if entry["kind"]=="animation" else "图片"}</a></p><small>{"动作尚未通过连续性验证" if entry["kind"]=="animation" else "待检查细节与裁切"}</small></article>')
    done=sum(e['candidate'] is not None for e in coverage['resources'].values())
    coverage['designSummary']={'resourcesWithRedrawnCandidates':done,'totalResources':len(choices),
                               'generatedSheets':len(sheets),'motionFramesRepaired':0,'activation':'not-activated'}
    save_json(ART/'coverage.json',coverage)
    save_json(OUT/'sheet-checks.json',reports)
    # A compact visual comparison makes the design change distinguishable from
    # the earlier cleanup. This is a review composite, never a runtime asset.
    comparison=Image.new('RGB',(960,380),(237,242,248))
    draw=ImageDraw.Draw(comparison)
    comparison_sources=[(ART.parent/'repair-v1/inputs/nod-0040.png','ORIGINAL'),
                        (ART.parent/'repair-v1/keyframes/nod-0040-master.png','V1 LINE CLEANUP'),
                        (ART/'character-master.png','V2 CHARACTER REDESIGN')]
    for i,(path,title) in enumerate(comparison_sources):
        with Image.open(path) as im:
            sprite=im.convert('RGBA')
        bounds=sprite.getchannel('A').point(lambda a:255 if a>32 else 0).getbbox()
        sprite=sprite.crop(bounds)
        sprite.thumbnail((300,320),Image.Resampling.LANCZOS)
        comparison.paste(sprite,(i*320+(320-sprite.width)//2,365-sprite.height),sprite)
        draw.text((i*320+18,16),title,fill=(35,53,82))
    comparison.save(OUT/'design-comparison.png')
    page='''<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>小汐 · 统一萌系设计</title><style>
body{margin:0;background:#edf2f8;color:#253654;font:16px system-ui}header{padding:36px max(24px,5vw);background:#213657;color:white}header p{max-width:900px;line-height:1.8}main{padding:24px 5vw;display:grid;grid-template-columns:repeat(auto-fit,minmax(360px,1fr));gap:20px}article{background:white;border-radius:20px;padding:20px;box-shadow:0 4px 18px #2033530c}h1{margin:0 0 12px}h2{font-size:16px;margin:0 0 12px}.pair{display:flex;gap:8px}figure{margin:0;width:50%;text-align:center}img{width:100%;background:repeating-conic-gradient(#fff 0 25%,#e9eef4 0 50%) 0/18px 18px;border-radius:12px}figcaption,small{color:#667893;font-size:13px}a{color:#2766b8}nav{padding:16px 5vw}button{padding:9px 16px;margin-right:8px;border:1px solid #c8d5e8;border-radius:8px;background:white;color:#253654;cursor:pointer}article p{font-size:14px}footer{padding:20px 5vw}</style>
<header><h1>小汐 · 统一萌系设计</h1><p>圆润短脸、集中大眼睛、小嘴和统一的服装色板。所有新版画稿以同一角色母版为基准，原素材只提供动作意图。</p><p>SUMMARY。这里展示的是新设计画稿与关键姿态分镜；分镜不是原动画的完整修复版，正式桌宠素材仍保留原版。</p></header>
<nav><button onclick="filter('all')">全部</button><button onclick="filter('sprite-strip')">基础动作</button><button onclick="filter('portrait')">表情</button><button onclick="filter('animation')">动画分镜</button><a href="../character-master.png">角色母版</a> · <a href="design-comparison.png">三版设计对照</a> · <a href="../design-spec.md">设计标准</a></nav><main>CARDS</main><footer>画面检查：眼距、脸型、闭眼中心、头身比、发饰方向、手脚与尾巴裁切。动画需要另外检查走动、节奏、过渡与连续性。</footer><script>function filter(k){document.querySelectorAll('article').forEach(a=>a.style.display=k==='all'||a.dataset.kind===k?'':'none')}</script></html>'''
    page=page.replace('SUMMARY',f'已生成 {len(sheets)} 张画稿，为 {done}/{len(choices)} 项当前资源提供设计候选').replace('CARDS',''.join(cards))
    (OUT/'index.html').write_text(page,encoding='utf-8')
    print(json.dumps(coverage['designSummary'],ensure_ascii=False))
    print(OUT/'index.html')


if __name__=='__main__':
    build()
