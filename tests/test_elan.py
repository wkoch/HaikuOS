"""Run the same identification code as the Haiku kernel module on the host."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tools.compare import elan_status

ROOT = Path(__file__).resolve().parents[1]


class ELAN(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++ no host')
    def test_kernel_filter(self):
        program = r'''
#include "ProBookELAN.h"
#include <cassert>
using namespace ProBookELAN;
int main() {
    assert(MatchesACPI("ELAN071B", "PNP0C50"));
    assert(MatchesACPI("ELAN2513", "PNP0C50"));
    assert(!MatchesACPI("ELAN071B", "PNP0303"));
    assert(!MatchesACPI("ELAN2513", nullptr));
    assert(!MatchesACPI(nullptr, "PNP0C50"));
    assert(!MatchesACPI("PNP0C50", "PNP0C50"));
    assert(!MatchesACPI("ELAN071B0", "PNP0C50"));
    assert(!MatchesACPI("ELAN0601", "PNP0C50"));
    assert(MatchesDescriptor(0x04f3, 0x2ad8));
    assert(MatchesDescriptor(0x04f3, 0x312c));
    assert(!MatchesDescriptor(0x04f3, 0x312d));
    assert(!MatchesDescriptor(0x04f4, 0x312c));
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'check'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I', ROOT / 'native',
                            '-x', 'c++', '-', '-o', path], input=program, text=True, check=True)
            subprocess.run([path], check=True)

    def test_two_distinct_devices(self):
        linux = 'ACPI ELAN071B alias=acpi:ELAN071B:PNP0C50:\nI2C ELAN2513:00 alias=?'
        report = ('acpi/hid ELAN071B\nacpi/hid ELAN2513\nacpi/cid PNP0C50\n'
                  'probook/elan ELAN071B\n/dev/input/tablet/i2c/0')
        rows = list(elan_status(linux, report))
        self.assertEqual(len(rows), 2)
        self.assertIn('ELAN071B  ACPI presente, registro do módulo experimental presente', rows)
        self.assertIn('ELAN2513  ACPI presente, registro do módulo experimental ausente', rows)
