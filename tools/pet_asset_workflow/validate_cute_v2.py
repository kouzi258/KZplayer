"""Validate generated review artifacts and prove original art is untouched."""
import json
from pathlib import Path
import re

import numpy as np
from PIL import Image

from package_cute_v2 import ART, OUT, ROOT, digest, mapping, save_json


def validate():
    coverage=json.loads((ART/'coverage.json').read_text(encoding='utf-8'))
    resources=coverage['resources']
    expected=mapping()
    errors=[]
    checked=0
    for alias,entry in resources.items():
        if digest(ROOT/entry['source']) != entry['sourceSha256']:
            errors.append(f'Original changed: {alias}')
        if not entry.get('candidate'):
            errors.append(f'Candidate missing: {alias}')
            continue
        candidate=ART/entry['candidate']
        if digest(candidate)!=entry['candidateSha256']:
            errors.append(f'Candidate hash mismatch: {alias}')
        with Image.open(candidate) as image:
            duration=0
            for index in range(image.n_frames):
                image.seek(index)
                frame=image.convert('RGBA')
                duration+=image.info.get('duration',0)
                a=np.array(frame.getchannel('A'))
                if not np.any(a==0) or not np.any(a>220):
                    errors.append(f'Invalid transparency: {alias} frame {index}')
                if np.any(a[0]>16) or np.any(a[-1]>16) or np.any(a[:,0]>16) or np.any(a[:,-1]>16):
                    errors.append(f'Packed frame touches border: {alias} frame {index}')
            expected_size=(320*len(expected[alias]['indices']),320) if entry['kind']=='sprite-strip' else (320,320)
            if image.size!=expected_size:
                errors.append(f'Wrong packed size: {alias}')
            if entry['kind']=='animation' and duration!=350*len(expected[alias]['indices']):
                errors.append(f'Storyboard timing mismatch: {alias}')
        checked+=1
    page=(OUT/'index.html').read_text(encoding='utf-8')
    for relative in re.findall(r'(?:href|src)="([^"]+)"',page):
        if not (OUT/relative).is_file():
            errors.append(f'Broken preview link: {relative}')
    if page.count('<article ')!=len(resources):
        errors.append('Preview does not include all resources')
    reports=json.loads((OUT/'sheet-checks.json').read_text(encoding='utf-8'))
    concerns={name:report['issues'] for name,report in reports.items() if report['issues']}
    report={'checkedResources':checked,'expectedResources':len(resources),'generatedSheets':len(reports),
            'structuralErrors':errors,'sheetReviewConcerns':concerns,'originalAssetHashesUnchanged':not any(e.startswith('Original changed') for e in errors),
            'visualApproval':'pending','motionApproval':'pending','activeResourcesModified':False}
    save_json(OUT/'qa-report.json',report)
    print(json.dumps(report,ensure_ascii=False))
    if errors:
        raise SystemExit(1)


if __name__=='__main__':
    validate()
