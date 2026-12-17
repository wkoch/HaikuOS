"""Independent lab locks and a render-node check without opening a real GPU."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from tools import radeon_lab as lab


class RadeonLab(unittest.TestCase):
    def setUp(self):
        self.lock = json.loads((lab.probook.ROOT / 'radeon-lab.json').read_text())

    def test_lock(self):
        files = lab.sources(self.lock)
        self.assertEqual(len(files), 6)
        self.assertTrue(all(url.startswith('https://') and url.endswith(name)
                            for name, (url, _) in files.items()))
        for change in ({'revision': 59866}, {'extra': {}}, {'source': 'main'}, {'zip_sha256':'bad'}, {'port':'../../bad'},
                       {'packages':{}}, {'packages':{'../driver.hpkg':'f'*64}}):
            with self.assertRaises(ValueError):
                lab.sources(self.lock | change)

    def test_corrupt_package(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            (path/'firmware').write_bytes(b'corrupt')
            with self.assertRaises(ValueError):
                lab.fetch(path,'firmware','https://invalid.invalid','f'*64)

    def test_no_untrusted_inputs(self):
        with tempfile.TemporaryDirectory() as tmp:
            tool = Path(tmp)/'probe'
            subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O2',
                            lab.probook.ROOT/'native/DrmProbe.cpp','-o',tool,'-ldl'],check=True)
            result = subprocess.run([tool,'--copy','--address','0'])
            self.assertEqual(result.returncode, 2)

    def test_report(self):
        sample = ('sdma_library ok\ngpu_renderer softpipe\ngpu_gl_pixel ok\n'
                  'sdma_render device=1636 version=4.1 start=256 size=4 supported=1\n'
                  'sdma_copy width=1920 height=1080 full=8294400 partial=2048 fences=2 pixels=ok\n'
                  'sdma_exit 0\nLAB_REPORT\n')
        rows = lab.read_report(sample)
        self.assertIn('confirmou', rows[0])
        self.assertIn('software', rows[1])
        for broken in (sample*2, sample[:-5], sample.replace('1636','7550'),
                       sample.replace('2048','2047'), sample.replace('exit 0','exit 77'),
                       sample.replace('fences=2','fences=1'), 'sdma_library ok\n'+sample):
            with self.assertRaises(ValueError):
                lab.read_report(broken)
        failed = sample[:sample.index('sdma_copy')]+'sdma_copy failed\nsdma_exit 1\nLAB_REPORT\n'
        self.assertIn('Falha',lab.read_report(failed)[0])
        absent = ('sdma_library ok\nsdma_render unavailable submitted=0\n'
                  'sdma_exit 77\nLAB_REPORT\n')
        self.assertIn('Nenhum comando',lab.read_report(absent)[0])
        self.assertIn('Biblioteca',lab.read_report(absent.replace('library ok','library unavailable'))[0])
