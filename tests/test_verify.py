import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from tools import verify


class BootResults(unittest.TestCase):
    def test_isolated_browser_preserves_full_run(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            with patch.object(verify, 'boot') as boot, patch.object(verify, 'check_artifacts') as check:
                verify.run({}, out/'cache', out, browser_only=True)
                boot.assert_called_once_with(out/'media'/'probook-i2c.img', 'nvme',
                                             out/'cache', out/'browser-checks')
                self.assertEqual(check.call_count, 2)
                self.assertFalse((out/'checks').exists())

    def test_failed_boot_does_not_look_like_previous_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            passed = out / 'probook-usb.txt'
            failed = out / 'probook-usb-failed.txt'
            passed.write_text('old result')
            with patch.object(verify, '_boot', side_effect=RuntimeError('no desktop')):
                with self.assertRaises(RuntimeError):
                    verify.boot(Path('probook.img'), 'usb', out, out)
            self.assertFalse(passed.exists())
            self.assertEqual((out / 'probook-usb-previous.txt').read_text(), 'old result')
            self.assertIn('no desktop', failed.read_text())
            with patch.object(verify, '_boot', return_value=None):
                verify.boot(Path('probook.img'), 'usb', out, out)
            self.assertFalse(failed.exists())

    def test_boot_path_and_variant(self):
        text = 'boot /dev/disk/usb/0/0/0\nvariant base\ngl pixel OK\nabnt2 açãoé-=\nPROBOOK_SMOKE_OK\n'
        verify.check_status(text, 'usb', False)
        with self.assertRaises(RuntimeError):
            verify.check_status(text, 'nvme', False)
        with self.assertRaises(RuntimeError):
            verify.check_status(text, 'usb', True)

    def test_input_is_required(self):
        text = 'boot /dev/disk/nvme/0/0\nvariant i2c\nkeyboard Ação\nabnt2 açãoé-=\nPROBOOK_SMOKE_OK\n'
        full = 'gpu_fullhd pages=4052 runs=4060 commands=2048 copy=8296448 submitted=0\n'
        table = 'gpu_table contiguous=32768 identity_pages=4060 installed=0\n'
        text = full + table + ('firefox normal webgl h264 vp9 av1 OK\n'
                'firefox reader idle OK\nfirefox reader original OK\nfirefox reader saved OK\n'
                'firefox normal motion OK\n'
                'firefox normal texture OK\n'
                'gl pixel OK\ngpu aperture OK\ngpu staging OK\ngpu fullhd OK\ngpu render absent OK\ngpu firmware OK\ngpu memory 32768 OK\nfirefox normal wasm canvas vp8 OK\n'
                + text)
        verify.check_status(text, 'nvme', True)
        for invalid in ('', table*2, table.replace('installed=0', 'installed=1'),
                        table.replace('4060','4059'), table.replace('32768','4096')):
            with self.assertRaises(RuntimeError):
                verify.check_status(text.replace(table, invalid), 'nvme', True)
        for invalid in ('', full*2, full.replace('4060', '4061'), full.replace('4060', '0'),
                        full.replace('submitted=0', 'submitted=1'), full.replace('8296448', '8294400')):
            with self.assertRaises(RuntimeError):
                verify.check_status(text.replace(full, invalid), 'nvme', True)
        for key in ('gpu aperture OK', 'gpu staging OK', 'gpu fullhd OK', 'gpu render absent OK', 'gpu firmware OK', 'gpu memory', 'texture OK', 'motion OK', 'reader idle', 'reader original', 'reader saved', 'gl pixel OK', 'firefox normal'):
            with self.assertRaises(RuntimeError):
                verify.check_status(text.replace(key, ''), 'nvme', True)
        usb = text.replace('/nvme/', '/usb/').replace('memory 32768', 'memory 16384')
        with self.assertRaises(RuntimeError):
            verify.check_status(usb, 'usb', True)
        verify.check_status(usb.replace('PROBOOK_SMOKE_OK', 'hda flat sent\npanel history OK\nPROBOOK_SMOKE_OK'),
                            'usb', True)
        for invalid in (text.replace('Ação', 'Acao'), text.replace('açãoé', 'acaoe'), text.replace('PROBOOK_SMOKE_OK', ''), ''):
            with self.assertRaises(RuntimeError):
                verify.check_status(invalid, 'nvme', True)


class Media(unittest.TestCase):
    def test_dma_build(self):
        record = 'edu dma table=32768 bytes=4096 partial=64 transfers=20 pixels=ok\n'
        verify.media.check_builder(record+'PROBOOK_OK\n')
        for bad in ('', record*2, record.replace('20 pixels', '19 pixels'),
                    record.replace('32768', '4096'), record+'bin/probook_edu\n'):
            with self.assertRaises(RuntimeError):
                verify.media.check_builder(bad+'PROBOOK_OK\n')
        for invalid in ('', record, record+'NOT_PROBOOK_OK'):
            with self.assertRaises(RuntimeError):
                verify.media.check_builder(invalid)

    def test_new_build_has_no_stale_packages(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            manifest = out / 'release.json'
            manifest.write_text('{}')
            for version in (1, 2):
                package = out / f'probook_tools-{version}.hpkg'
                package.write_bytes(b'package')
                image = out / 'probook.img'
                image.write_text(str(version))
                verify.media.save_media([image, package], manifest, out)
            old = next(out.glob('previous-*/media'))
            self.assertEqual((old / 'probook.img').read_text(), '1')
            self.assertTrue((old / 'probook_tools-1.hpkg').exists())
            current = out / 'media'
            self.assertEqual((current / 'probook.img').read_text(), '2')
            self.assertFalse((current / 'probook_tools-1.hpkg').exists())
            self.assertTrue((current / 'probook_tools-2.hpkg').exists())

    def test_only_complete_matching_builds(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            lock = {'branch': 'r1beta6'}
            (path / 'release.json').write_text(json.dumps(lock))
            rows = []
            for name in ['probook.img', 'probook-i2c.img', 'probook_tools-1.hpkg',
                         'probook_i2c-1.hpkg', 'probook_gpu-1.hpkg', 'probook_reader-1.hpkg', 'probook_teclado-1.hpkg']:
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


class Monitor(unittest.TestCase):
    def test_qemu_ppm_header_and_pixels(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            data = b'P6\n2 1\n255\n\x33\x66\x98\x00\x00\x00'

            class FakeMonitor:
                def sendall(self, command):
                    if command == b'screendump capture.ppm\n':
                        (work / 'capture.ppm').write_bytes(data)

            pixels = verify.media.capture(FakeMonitor(), work, work / 'out.ppm')
            self.assertEqual(pixels, data[-6:])
            self.assertEqual((work / 'out.ppm').read_bytes(), data)

    def test_desktop_requires_icons_and_no_welcome_dialog(self):
        blue = bytes((51, 102, 152)) * 950000
        self.assertEqual(verify.media.desktop_state(blue), 'booting')
        self.assertEqual(verify.media.desktop_state(blue + b'\xff' * 3000), 'desktop')
        nightly = blue + b'\xff'*186 + b'\xd8'*2142
        self.assertEqual(verify.media.desktop_state(nightly), 'desktop')
        self.assertEqual(verify.media.desktop_state(blue + b'\xff'*186), 'booting')
        prompt = blue + b'\xd8' * 165000 + b'\xff' * 40000
        self.assertEqual(verify.media.desktop_state(prompt), 'welcome')
        self.assertEqual(verify.media.desktop_state(b'\0' * 60000), 'booting')
