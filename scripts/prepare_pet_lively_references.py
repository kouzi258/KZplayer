"""Make review contact sheets from archived motion, for native imagegen redraws.

Only reference boards are composed here; shipped drawings come from imagegen.
Retain original pose bounds so the packer can register every redrawn frame to
the motion rather than pinning jumping feet to a static ground line.
"""
from pathlib import Path
from PIL import Image
import json
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
OLD=ROOT/'plugins/desktop_pet/assets/generated/ai-video'
OUT=ROOT/'build/pet-lively-20260929'
ART=ROOT/'plugins/desktop_pet/assets/generated/lively-style'
SPECS={
 'cheer':(48,4000,'Happy anticipation knee dip, excited arm spread and little bounce; eyes brighten, hair and tail settle late.'),
 'pet':(48,4000,'Affectionate closed-eye smile, leaning into a pat, shy head tilt, hands clasping, delighted little recoil.'),
 'eat':(48,4000,'Small bite, cheeks puff, pleased eye squint, savoring chew and swallow, bowl and chopsticks move naturally.'),
 'sing':(48,4000,'Sing with expressive changing little mouth, close eyes on held note, free hand marks phrase, tail softly keeping time.'),
 'drag':(24,2000,'Dangling feet swing, surprised then slightly annoyed glance toward mouse, balancing arms, tail lags behind. No outside human hand.'),
 'walk-right':(48,4000,'Continuous jaunty walk to screen right, complete heel/pass/contact cycle, arms counter-swing, hair and tail lag; no sliding feet.'),
 'nod':(48,4000,'Contented musical nod: head leads down and up, shoulders lightly respond, eyelids vary, hair and tail follow.'),
 'stretch':(48,4000,'Slow anticipatory shoulder lift, stretch both arms high, side lean, satisfying eyes shut, breathe out and relax.'),
 'yawn':(48,4000,'Sleepy eyelids droop, hand reaches mouth, full little yawn, blink twice, sheepish smile, lower hand.'),
 'think':(48,4000,'Thoughtful fingertip at chin, eyes dart up and sideways, curious head tilt, small realization smile and recovery.'),
 'startled':(48,4000,'Surprise eyes widen, shoulders rise, hands recoil near cheeks, small crouch, relieved shy smile and settle.'),
 'stomp':(48,4000,'Playfully annoyed pout, weight shift, lift foot and stomp, cheeks puff, glance aside, soften expression. No violence.'),
 'tumble':(48,4000,'Unbalanced step, arms react late, little stumble into seated position, embarrassed forehead rub, body and tail settling. Keep complete limbs.'),
 'sit-idle':(48,4000,'Stand then bend knees and sit, hug knees and slowly blink, chin on knees, tail settles beside her. Do not enlarge sitting head.'),
 'peek':(48,4000,'Playfully crouch and lower behind invisible bottom edge, then curious head tilt and side glances, hands gripping edge, blinking.'),
 'dance-in':(24,1600,'Ease into a gentle dance, weight transfer with an anticipatory dip, relaxed wrists, eyes engaged. No sudden leap.'),
 'dance-loop':(48,4000,'Charming gentle musical side steps, coordinated shoulders and hips, playful alternating hand gestures, soft hair and tail follow-through. Keep relaxed tempo.'),
 'dance-end':(24,2000,'Decelerate dancing with small overshoot, weight centers, arms lower, hair and tail settle, warm smile, end standing awake.'),
 'sleep-in':(24,2400,'Eyelids grow heavy, soft sleepy head nod, shoulders relax, eyes close. Standing sleep, not a sudden cut.'),
 'sleep-loop':(24,3000,'Gentle standing doze with subtle inhalation/exhalation and a small sleepy nod, slight hair and tail sway; eyes stay shut.'),
 'peek-top':(24,2000,'Only head and tiny hands above bottom screen edge; curious eye glance left then right, soft blink and tiny head tilt. No visible body, wall or ledge.')
}

def bounds(im):
 a=np.array(im.convert('RGBA'))[:,:,3];ys,xs=np.where(a>16)
 return [int(xs.min()),int(ys.min()),int(xs.max()+1),int(ys.max()+1)]

def main():
 OUT.mkdir(parents=True,exist_ok=True);ART.mkdir(parents=True,exist_ok=True)
 shots=[]
 for name,(count,duration,description) in SPECS.items():
  source=OLD/(name+'.webp');im=Image.open(source);poses=[]
  for n in range(count):
   index=round(n*(im.n_frames-1)/(count-1));im.seek(index);frame=im.convert('RGBA')
   # Preserve the original full clip canvas, including actual jump displacement.
   w,h=frame.size;s=300/h;tw,th=round(w*s),300
   target=[(320-tw)/2,10,s]
   bb=bounds(frame);desired=[round(bb[0]*s+target[0]),round(bb[1]*s+10),round(bb[2]*s+target[0]),round(bb[3]*s+10)]
   poses.append({'sourceFrame':index,'targetBounds':desired})
  for page in range(count//24):
   board=Image.new('RGBA',(1536,1024),(0,0,0,0))
   for slot in range(24):
    n=page*24+slot;im.seek(poses[n]['sourceFrame']);fr=im.convert('RGBA');fr.thumbnail((218,232))
    x=slot%6*256+(256-fr.width)//2;y=slot//6*256+244-fr.height
    board.alpha_composite(fr,(x,y))
   ref=OUT/f'{name}-motion-{page}.png';board.save(ref)
   shots.append({'name':name,'page':page,'pages':count//24,'count':count,'durationMs':duration,
                 'description':description,'reference':ref.relative_to(ROOT).as_posix(),
                 'frames':poses[page*24:(page+1)*24]})
 (ART/'motion-reference.json').write_text(json.dumps(shots,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
 print(f'{len(shots)} motion reference pages ready')

if __name__=='__main__':main()
