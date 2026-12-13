import json
from pathlib import Path
import tempfile
import unittest

from tools import verify


class BootResults(unittest.TestCase):
    def test_boot_path_and_variant(self):
        text = 'boot /dev/disk/usb/0/0/0\nvariant base\nPROBOOK_SMOKE_OK\n'
        verify.check_status(text, 'usb', False)
        with self.assertRaises(RuntimeError):
            verify.check_status(text, 'nvme', False)
        with self.assertRaises(RuntimeError):
            verify.check_status(text, 'usb', True)

    def test_input_is_required(self):
        text = 'boot /dev/disk/nvme/0/0\nvariant i2c\nkeyboard Ação\nPROBOOK_SMOKE_OK\n'
        verify.check_status(text, 'nvme', True)
        for invalid in (text.replace('Ação', 'Acao'), text.replace('PROBOOK_SMOKE_OK', ''), ''):
            with self.assertRaises(RuntimeError):
                verify.check_status(invalid, 'nvme', True)


class Media(unittest.TestCase):
    def test_only_complete_matching_builds(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            lock = {'branch': 'r1beta6'}
            (path / 'release.json').write_text(json.dumps(lock))
            rows = []
            for name in ['probook.img', 'probook-i2c.img', 'probook_tools-1.hpkg',
                         'probook_i2c-1.hpkg', 'probook_teclado-1.hpkg']:
                (path / name).write_bytes(b'test')
                rows.append(f'{verify.media.sha256(path / name)}  {name}\n')
            sums = path / 'SHA256SUMS'
            sums.write_text(''.join(rows))
            verify.check_artifacts(path, lock)
            with self.assertRaises(ValueError):
                verify.check_artifacts(path, {'branch': 'r1beta7'})
            for broken in [rows[:-1], rows + rows[:1], [rows[0].replace('probook', '../probook')]]:
                sums.write_text(''.join(broken))
                with self.assertRaises(ValueError):
                    verify.check_artifacts(path, lock)
            sums.write_text(''.join(rows))
            (path / 'probook.img').write_bytes(b'corrupt')
            with self.assertRaises(ValueError):
                verify.check_artifacts(path, lock)
