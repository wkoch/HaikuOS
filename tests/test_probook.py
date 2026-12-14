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
                    echo '"device/serial" : string : "PRIVATE"'
                else
                    echo '  vendor 8086: Intel'
                    echo '  device 2723: PRIVATE'
                fi''',
                'listusb': 'echo "1234:abcd /dev/bus/usb/0 PRIVATE"',
                'screenmode': 'echo 1920 1080',
                'probook-audio': '''[ "$#" = 0 ] || exit 1
                    echo "audio_input available channels=2 rate=48000"
                    echo "audio_input PRIVATE"''',
            }.items():
                cmd = home / name
                cmd.write_text('#!/bin/sh\n' + script + '\n')
                cmd.chmod(0o755)
            env = dict(os.environ, HOME=tmp, PROBOOK_MIC_RESULT='no_buffers', PATH=tmp + ':' + os.environ['PATH'])
            subprocess.run(['bash', pb.ROOT / 'native/probook-report'], env=env,
                           stdout=subprocess.PIPE, check=True)
            report = next(desktop.iterdir()).read_text()
            for key in ['8086:2723', '1234:abcd', 'PNP0C50', 'probook/elan ELAN071B']:
                self.assertIn(key, report)
            self.assertIn('audio_input available channels=2 rate=48000', report)
            self.assertIn('audio_test no_buffers', report)
            self.assertNotIn('PRIVATE', report)


if __name__ == '__main__':
    unittest.main()
