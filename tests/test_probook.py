import json
import io
from contextlib import redirect_stdout
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

from tools import probook as pb


class Release(unittest.TestCase):
    def setUp(self):
        self.lock = json.loads(pb.LOCK.read_text())

    def test_lock(self):
        pb.validate(self.lock)
        for key in self.lock:
            with self.assertRaises(ValueError):
                pb.validate({**self.lock, key: '../invalid'})

    def test_published_media(self):
        digest = '1' * 64
        for name in ['r1beta10', 'r1', 'r2.1']:
            page = (f'{digest}  haiku-{name}-x86_64-anyboot.iso\n'
                    f'{"2" * 64}  haiku-{name}-x86_gcc2h-anyboot.iso')
            self.assertEqual(pb.parse_page(page), (digest, name))
        for page in ['', page.replace('r2.1', 'nightly'), page + '\n' + page.replace('r2.1', 'r3')]:
            with self.assertRaises(ValueError):
                pb.parse_page(page)

    def test_corrupt_cache_is_never_used_or_overwritten(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(pb, 'CACHE', Path(tmp)):
            path = Path(tmp) / f"haiku-{self.lock['branch']}-x86_64-anyboot.iso"
            path.write_bytes(b'corrupt')
            with self.assertRaises(ValueError):
                pb.iso(self.lock)
            self.assertEqual(path.read_bytes(), b'corrupt')

    def test_conflict_preserves_lock(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'release.json'
            path.write_text(json.dumps(self.lock))
            with redirect_stdout(io.StringIO()), mock.patch.object(pb, 'LOCK', path), mock.patch.object(
                pb, 'latest', return_value={**self.lock, 'source': 'a' * 40}
            ), mock.patch.object(pb, 'prepare', side_effect=ValueError), mock.patch(
                'sys.argv', ['probook.py', 'update']
            ), self.assertRaises(ValueError):
                pb.main()
            self.assertEqual(json.loads(path.read_text()), self.lock)


class Report(unittest.TestCase):
    def test_id_filter(self):
        with tempfile.TemporaryDirectory() as tmp:
            home = Path(tmp)
            desktop = home / 'Desktop'
            desktop.mkdir()
            for name, script in {
                'listdev': '''if [ "$1" = -d ]; then
                    echo '"acpi/cid" : string : "PNP0C50"'
                    echo '"probook/elan" : string : "ELAN071B"'
                    echo '"probook/elan" : string : "PRIVATE"'
                    echo '"probook/i2c" : string : "AMDI0010-rx"'
                    echo '"probook/i2c" : string : "PRIVATE"'
                    echo '"device/serial" : string : "PRIVATE"'
                else
                    echo '  vendor 8086: Intel'
                    echo '  device 2723: PRIVATE'
                fi''',
                'listusb': 'echo "1234:abcd /dev/bus/usb/0 PRIVATE"',
                'screenmode': 'echo 1920 1080',
                'probook-efficiency': 'echo "efficiency elapsed_s=1.000 cpu_pct=18.500 used_mib=320.000 amd_peak_c=na battery_valid_s=0.000 battery_w=na battery_j=na"',
                'probook-audio': '''[ "$#" = 0 ] || exit 1
                    echo "audio_input available channels=2 rate=48000"
                    echo "audio_input PRIVATE"''',
            }.items():
                cmd = home / name
                cmd.write_text('#!/bin/sh\n' + script + '\n')
                cmd.chmod(0o755)
            shell_init = home / 'mock-session'
            shell_init.write_text('function /boot/system/bin/probook-sessao { '
                                  '[[ $1 == --modo ]] && echo frio; }\n')
            env = dict(os.environ, HOME=tmp, BASH_ENV=str(shell_init), PROBOOK_MIC_RESULT='no_buffers',
                       PROBOOK_PANEL='hits=6 primary=6 secondary=1 up=7',
                       PROBOOK_ROUND_0=('hits=0 primary=0 secondary=0 up=0\n'
                                        'ELAN-events /dev/input/mouse/i2c/0 04f3:312c primary=0 '
                                        'secondary=0 up=0 slow20ms=0 max_us=1000\n'
                                        'ELAN-touch /dev/input/tablet/i2c/0 04f3:2ad8 '
                                        'slots=2 other_slot=0\nPRIVATE'),
                       PROBOOK_REPLAY_RESULT='skipped', PROBOOK_METER='buffers=91 span_ppm=0',
                       PROBOOK_TONE_RESULT='sent', PATH=tmp + ':' + os.environ['PATH'])
            subprocess.run(['bash', pb.ROOT / 'native/probook-report'], env=env,
                           stdout=subprocess.PIPE, check=True)
            report = next(desktop.iterdir()).read_text()
            for key in ['8086:2723', '1234:abcd', 'PNP0C50', 'probook/elan ELAN071B']:
                self.assertIn(key, report)
            self.assertIn('audio_input available channels=2 rate=48000', report)
            self.assertIn('energia frio', report)
            self.assertIn('efficiency elapsed_s=1.000 cpu_pct=18.500', report)
            self.assertIn('audio_test no_buffers', report)
            self.assertIn('panel hits=6 primary=6 secondary=1 up=7', report)
            self.assertIn('audio_output sent', report)
            self.assertIn('audio_replay skipped', report)
            self.assertIn('audio_meter buffers=91 span_ppm=0', report)
            self.assertIn('snapshot 0 panel hits=0 primary=0 secondary=0 up=0', report)
            self.assertIn('snapshot 0 ELAN-events /dev/input/mouse/i2c/0', report)
            self.assertIn('snapshot 0 ELAN-touch /dev/input/tablet/i2c/0 04f3:2ad8 '
                          'slots=2 other_slot=0', report)
            self.assertIn('probook/i2c AMDI0010-rx', report)
            self.assertNotIn('PRIVATE', report)
            env.update(PROBOOK_PANEL='hits=1 primary=1 secondary=0 up=1\nPRIVATE',
                       PROBOOK_REPLAY_RESULT='sent PRIVATE', PROBOOK_METER='buffers=1 span_ppm=0 PRIVATE',
                       PROBOOK_TONE_RESULT='sent PRIVATE')
            path = subprocess.check_output(['bash', pb.ROOT / 'native/probook-report'],
                                           env=env, text=True).strip()
            self.assertNotIn('PRIVATE', Path(path).read_text())


if __name__ == '__main__':
    unittest.main()
