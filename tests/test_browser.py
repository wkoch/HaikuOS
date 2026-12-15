import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import zlib

from tools import browser, ports


def attr(key, value, children=b''):
    number = isinstance(value, int)
    tag = 1 + key + (2 if number else 3)*128 + (1024 if children else 0)
    return (bytes([128 | tag & 127, tag >> 7])
            + (bytes([value]) if number else value.encode()+b'\0')
            + (children+b'\0' if children else b''))


def index():
    attrs = attr(21, 4) + attr(22, '161', attr(23, '0')+attr(25, 1)) + attr(35, 'a'*64)
    data = b'\0' + attr(54, 'firefox', attrs) + b'\0'
    block = zlib.compress(data)
    return struct.pack('>4sHHQHHIQQIIQQQ', b'hpkr', 72, 2, 72+len(block), 1, 1, 65536,
                       len(block), len(data), 0, 0, len(data), 1, 0) + block


class Browser(unittest.TestCase):
    def test_pinned_set(self):
        release = json.loads((browser.ROOT / 'release.json').read_text())
        self.assertIn('firefox', {n.split('-')[0] for n in browser.pins(release['branch'])})

    def test_only_matching_packages(self):
        self.assertEqual(ports.select(index(), {'firefox'}),
                         {'firefox-161.0-1-x86_64.hpkg': 'a'*64})
        for broken in [b'xxxx'+index()[4:], index()[:-1]]:
            with self.assertRaises(ValueError):
                ports.select(broken, {'firefox'})
        with self.assertRaises(ValueError):
            ports.select(index(), {'nss'})

    def test_bad_cache_is_not_replaced(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'firefox-161.0-1-x86_64.hpkg'
            path.write_bytes(b'bad')
            with self.assertRaises(ValueError):
                browser.fetch(path.parent, 'r1beta6', path.name, '0'*64)
            self.assertEqual(path.read_bytes(), b'bad')

    def test_update_requires_valid_index_and_skips_unrelated_changes(self):
        old = dict(branch='r1beta6', packages={'firefox-161.0-1-x86_64.hpkg': 'a'*64})
        with patch('tools.browser.subprocess.check_output',
                   side_effect=[b'b'*64, index()]):
            with self.assertRaises(ValueError):
                browser.candidate('r1beta6', old)
        with patch('tools.browser.subprocess.check_output',
                   side_effect=[hashlib.sha256(index()).hexdigest().encode(), index()]):
            self.assertEqual(browser.candidate('r1beta6', old), old)

    def test_bad_filenames_and_duplicates(self):
        for pkg in ('../firefox-1-1-x86_64.hpkg', 'firefox-1-1-arm64.hpkg', 'firefox-2-1-x86_64.hpkg'):
            with self.assertRaises(ValueError):
                browser.pins('r1beta6', dict(branch='r1beta6',
                             packages={'firefox-1-1-x86_64.hpkg': 'b'*64, pkg: 'c'*64}))
