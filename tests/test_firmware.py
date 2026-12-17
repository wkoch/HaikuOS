import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from tools import check_firmware as firmware


class FirmwareCache(unittest.TestCase):
    def test_only_verified_files_are_staged(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            kit = root/'kit'
            kit.mkdir()
            cache = root/'firmware'
            cache.mkdir()
            payloads = {name: name.encode() for name in firmware.FILES}
            hashes = {name: hashlib.sha256(data).hexdigest() for name, data in payloads.items()}
            for name, data in payloads.items():
                (cache/hashes[name]).write_bytes(data)
            with patch.object(firmware, 'FILES', hashes), patch('subprocess.run') as download:
                license_path = cache/hashes['LICENSES/LICENSE.amdgpu']
                license_path.write_bytes(b'wrong')
                with self.assertRaises(ValueError):
                    firmware.stage(kit, root)
                self.assertFalse((kit/'firmware').exists())
                license_path.write_bytes(payloads['LICENSES/LICENSE.amdgpu'])
                firmware.stage(kit, root)
                download.assert_not_called()
                for name, data in payloads.items():
                    self.assertEqual((kit/'firmware'/Path(name).name).read_bytes(), data)

    def test_failed_download_does_not_poison_cache(self):
        with tempfile.TemporaryDirectory() as temp:
            cache = Path(temp)
            digest = '0'*64
            with patch('subprocess.run') as run, self.assertRaises(ValueError):
                firmware.fetch(cache, 'amdgpu/renoir_sdma.bin', digest)
            run.assert_called_once()
            self.assertEqual(list(cache.iterdir()), [])
