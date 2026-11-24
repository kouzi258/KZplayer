import argparse
import json
from pathlib import Path
import tempfile
import unittest

from PIL import Image, ImageDraw

import workflow


class WorkflowTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        self.work = self.root / 'job'
        self.source = self.root / 'source.webp'
        self.frames = []
        for x in (8, 10, 12):
            frame = Image.new('RGBA', (48, 64))
            ImageDraw.Draw(frame).rectangle((x, 8, x+20, 56), fill=(30, 70, 140, 255))
            self.frames.append(frame)
        self.frames[0].save(self.source, save_all=True, append_images=self.frames[1:],
                            duration=[40, 80, 120], lossless=True, loop=0, kmin=1, kmax=1)
        workflow.prepare(argparse.Namespace(source=self.source, work=self.work))

    def test_prepare_preserves_timing_and_refuses_source_replacement(self):
        job = workflow.load_job(self.work)
        self.assertEqual(job['durationsMs'], [40,80,120])
        self.assertEqual(job['frames'], 3)
        self.frames[0].save(self.source, lossless=True)
        with self.assertRaisesRegex(ValueError, 'Source changed'):
            workflow.prepare(argparse.Namespace(source=self.source, work=self.work))

    def test_registration_keeps_alpha_and_refuses_opaque_keyframes(self):
        master = self.root/'key.png'
        self.frames[1].resize((96,128)).save(master)
        workflow.import_key(argparse.Namespace(work=self.work, frame=1, image=master))
        registered = workflow.rgba(self.work/'keys/0001.png')
        self.assertEqual(registered.size, (48,64))
        self.assertEqual(registered.getpixel((0,0))[3], 0)
        self.assertGreater(workflow.load_job(self.work)['keys']['1']['alphaIoU'], .9)
        Image.new('RGB',(48,64),'blue').save(master)
        with self.assertRaisesRegex(ValueError, 'transparency'):
            workflow.import_key(argparse.Namespace(work=self.work, frame=1, image=master))

    def test_pack_requires_complete_current_recipe_and_keeps_duration(self):
        args = argparse.Namespace(work=self.work)
        with self.assertRaisesRegex(ValueError, 'Incomplete'):
            workflow.pack(args)
        job = workflow.load_job(self.work)
        workflow.save_json(self.work/'recipe.json', {'recipe': {'keys': job['keys'], 'sourceSha256':job['sourceSha256']}})
        for i, frame in enumerate(self.frames):
            frame.save(self.work/'frames'/f'{i:04}.png')
        workflow.pack(args)
        quality = json.loads((self.work/'quality.json').read_text())
        self.assertEqual(quality['durationMs'], 240)
        self.assertEqual(quality['borderPixelsMax'], 0)
        self.assertEqual(quality['visualApproval'], 'pending')
        with Image.open(self.work/'candidate.webp') as clip:
            self.assertEqual(clip.convert('RGBA').getpixel((0,0))[3],0)
        job['keys'] = {'1':{'masterSha256':'changed'}}
        workflow.save_json(self.work/'job.json', job)
        with self.assertRaisesRegex(ValueError, 'older recipe'):
            workflow.pack(args)


if __name__ == '__main__':
    unittest.main()
