import os
import unittest
from pathlib import Path
from unittest.mock import patch

from tools import firefox_codec as codec
from tools import media


class TransferEnv(unittest.TestCase):
    def env(self, mode, **extra):
        with patch.dict(os.environ, extra), patch.object(codec, 'library_path', return_value='/lib'):
            return codec.transfer_env(Path('/x'), mode)

    def flags(self, mode):
        env = self.env(mode)
        return tuple(env[k] for k in ('PROBOOK_VIDEO_TRACE', 'PROBOOK_VIDEO_SOFTWARE', 'PROBOOK_VIDEO_FIXED',
                                      'PROBOOK_VIDEO_STAGE', 'PROBOOK_VIDEO_CPU_SPLIT'))

    def test_flags_per_mode(self):
        expected = {
            'software': ('1', '1', '1', '0', '0'),
            'vulkan': ('1', '0', '1', '0', '0'),
            'cpu_split': ('1', '0', '1', '0', '1'),
            'cpu_staged': ('1', '0', '1', '1', '1'),
            'staged': ('1', '0', '1', '1', '0'),
            'shared': ('1', '0', '1', '0', '0'),
            'planes': ('1', '0', '1', '0', '0'),
            'planes_staged': ('1', '0', '1', '1', '0'),
            'adaptive': ('1', '0', '0', '0', '0'),
            'planes_adaptive': ('1', '0', '0', '0', '0'),
            'bridge': ('1', '0', '0', '0', '0'),
            'quiet': ('0', '0', '0', '0', '0'),
        }
        for mode, flags in expected.items():
            self.assertEqual(self.flags(mode), flags, mode)

    def test_opt_in_bridge(self):
        self.assertEqual(self.env('bridge')['PROBOOK_VIDEO_BRIDGE'], '1')
        self.assertEqual(self.env('adaptive', PROBOOK_VIDEO_BRIDGE='1')['PROBOOK_VIDEO_BRIDGE'], '0')

    def test_test_switches(self):
        for mode in ('software', 'vulkan'):
            self.assertNotIn('TEST_SHARED_IMAGE', self.env(mode))
        for mode in ('shared', 'staged', 'planes', 'adaptive', 'quiet', 'cpu_split'):
            self.assertEqual(self.env(mode)['TEST_SHARED_IMAGE'], '1')
        self.assertEqual(self.env('planes')['TEST_PLANES'], '1')
        self.assertEqual(self.env('planes_adaptive')['TEST_PLANES'], '1')
        self.assertNotIn('TEST_PLANES', self.env('shared'))
        self.assertEqual(self.env('cpu_split')['TEST_ALLOW_PADDING'], '1')
        self.assertNotIn('TEST_ALLOW_PADDING', self.env('cpu_staged'))

    def test_inherited_switches_are_cleared(self):
        env = self.env('vulkan', TEST_SHARED_IMAGE='1', TEST_PLANES='1', TEST_ALLOW_PADDING='1')
        for key in ('TEST_SHARED_IMAGE', 'TEST_PLANES', 'TEST_ALLOW_PADDING'):
            self.assertNotIn(key, env)
        self.assertEqual(env['LD_LIBRARY_PATH'], '/lib')

    def test_cpu_stage_trace(self):
        good = 'probook_unpack staged\n' * 3
        codec.verify_cpu_stage(good, 3)
        for bad in (good, good + 'probook_scratch 1\n', good + 'probook_transfer direct\n',
                    good + 'probook_unpack host\n'):
            with self.assertRaises(ValueError):
                codec.verify_cpu_stage(bad, 4 if bad is good else 3)


class DesktopState(unittest.TestCase):
    BLUE, GREY, WHITE = bytes((51, 102, 152)), b'\xd8\xd8\xd8', b'\xff\xff\xff'

    def test_states(self):
        pad = lambda blue, grey, white, size: (self.BLUE*blue + self.GREY*grey + self.WHITE*white +
                                               b'\x00\x00\x00'*(size - blue - grey - white))
        self.assertEqual(media.desktop_state(b'\x00'*3000), 'booting')
        self.assertEqual(media.desktop_state(pad(30000, 60000, 20000, 100000)), 'welcome')
        self.assertEqual(media.desktop_state(pad(90000, 0, 200, 100000)), 'desktop')
        self.assertEqual(media.desktop_state(pad(90000, 600, 60, 100000)), 'desktop')
        self.assertEqual(media.desktop_state(pad(90000, 0, 10, 100000)), 'booting')
        self.assertEqual(media.desktop_state(pad(30000, 0, 200, 100000)), 'booting')


class Tap(unittest.TestCase):
    def test_tap_sequence(self):
        calls = []
        with patch.object(media.time, 'sleep'):
            media.tap(lambda name, **kw: calls.append((name, kw)), 100, 50, 201, 101)
        self.assertEqual(len(calls), 3)
        axes = {e['data']['axis']: e['data']['value'] for e in calls[0][1]['events']}
        self.assertEqual(axes, {'x': 16383, 'y': 16383})
        self.assertEqual([c[1]['events'][0]['data']['down'] for c in calls[1:]], [True, False])


if __name__ == '__main__':
    unittest.main()
