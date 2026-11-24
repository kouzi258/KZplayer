"""Inventory active pet art and build pose-only references for a shared redesign."""
from pathlib import Path
import hashlib
import json
import xml.etree.ElementTree as ET

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
PET = ROOT/'plugins/desktop_pet'
ART = PET/'assets/generated/cute-v2'
WORK = ROOT/'build/pet-cute-v2'


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build():
    ART.mkdir(parents=True, exist_ok=True)
    (WORK/'references').mkdir(parents=True, exist_ok=True)
    states = json.loads((PET/'assets/upstream-manifest.json').read_text(encoding='utf-8'))['characters']['whale-girl']['states']
    previous = json.loads((ART/'coverage.json').read_text(encoding='utf-8')) if (ART/'coverage.json').exists() else {'resources':{}}
    resources = {}
    for node in ET.parse(PET/'desktoppet.qrc').findall('.//file'):
        alias = node.get('alias')
        source = PET/node.text
        if source.suffix.lower() not in {'.png','.gif','.webp'}:
            continue
        name = alias.replace('/','--').rsplit('.',1)[0]
        with Image.open(source) as image:
            frames = []
            delays = []
            if '/' not in alias and source.suffix=='.png':
                count = states[source.stem]['frames']
                width = image.width//count
                frames = [image.crop((i*width,0,(i+1)*width,image.height)).convert('RGBA') for i in range(count)]
                kind = 'sprite-strip'
            else:
                kind = 'portrait' if source.suffix=='.png' else 'animation'
                for i in range(image.n_frames):
                    image.seek(i)
                    frames.append(image.convert('RGBA'))
                    delays.append(image.info.get('duration',0))
            count = len(frames)
            selected = list(range(count)) if count <= 8 else sorted({round(i*(count-1)/7) for i in range(8)})
            if alias=='anim/nod.webp':
                selected = [0,20,30,40,55,80,100,120]
            cols = 4 if len(selected)>6 else 3 if len(selected)>4 else 2 if len(selected)>1 else 1
            rows = (len(selected)+cols-1)//cols
            board = Image.new('RGB',(cols*384,rows*416),(229,237,246))
            draw = ImageDraw.Draw(board)
            for slot,index in enumerate(selected):
                frame = frames[index].copy()
                frame.thumbnail((364,370),Image.Resampling.LANCZOS)
                x,y=(slot%cols)*384,(slot//cols)*416
                draw.text((x+12,y+9),f'{alias} | pose {slot+1} | frame {index}',fill=(30,45,65))
                board.paste(frame,(x+(384-frame.width)//2,y+38+(370-frame.height)//2),frame)
            reference = WORK/'references'/f'{name}.png'
            board.save(reference)
        entry = {'source':source.relative_to(ROOT).as_posix(),'sourceSha256':sha(source),'kind':kind,
                 'sourceFrames':count,'sourceDurationMs':sum(delays),'selectedFrames':selected,
                 'grid':[cols,rows],'poseReference':reference.relative_to(ROOT).as_posix(),
                 'designReference':'character-master.png','status':'pending', 'candidate':None}
        if alias in previous['resources'] and previous['resources'][alias]['sourceSha256']==entry['sourceSha256']:
            entry['status']=previous['resources'][alias]['status']
            entry['candidate']=previous['resources'][alias].get('candidate')
        resources[alias]=entry
    report={'style':'cute-v2','scope':'All currently bundled visual resources; historical experiments excluded',
            'masterSha256':sha(ART/'character-master.png'),'activeResourcesModified':False,'resources':resources}
    (ART/'coverage.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print('Active visual resources:',len(resources),'total source frames:',sum(r['sourceFrames'] for r in resources.values()))
    print('References:',WORK/'references')


if __name__=='__main__':
    build()
