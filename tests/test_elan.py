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


class InputPackets(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++ no host')
    def test_input_frames_and_concurrent_consumers(self):
        program = r'''
#include "ProBookPackets.h"
#include <cassert>
using namespace ProBookELAN;
int main() {
    uint8_t id = 0;
    size_t length = 0;
    const uint8_t* payload = nullptr;
    uint8_t frame[] = {5,0,7,42,24,99,99};
    assert(Decode(frame, sizeof(frame), true, id, payload, length) == Result::Data);
    assert(id == 7 && length == 2 && payload[0] == 42 && payload[1] == 24);
    Queue mouse, tablet;
    assert(!mouse.Init(0) && !mouse.Init(65536));
    assert(mouse.Init(2) && tablet.Init(2));
    bool dropped = false;
    assert(!mouse.Push(payload, 1, dropped));
    assert(mouse.Push(payload, length, dropped) && !dropped);
    assert(tablet.Pop() == nullptr);
    const uint8_t* active = mouse.Pop();
    assert(active && active[0] == 42 && active[1] == 24);
    assert(mouse.Pop() == nullptr);
    for (int i = 0; i < 9; ++i) {
        frame[3] = i;
        assert(mouse.Push(payload, length, dropped) && dropped == (i == 8));
    }
    assert(tablet.Push(payload, length, dropped) && !dropped);
    assert(active[0] == 42 && tablet.Pop()[0] == 8);
    for (int i = 1; i <= 8; ++i)
        assert(mouse.Pop()[0] == i);
    assert(!mouse.Pop());
    assert(Decode(frame, 4, true, id, payload, length) == Result::Invalid);
    assert(Decode(frame, 1, false, id, payload, length) == Result::Invalid);
    frame[0] = 3;
    assert(Decode(frame, 3, false, id, payload, length) == Result::Data);
    assert(length == 1 && id == 0 && payload[0] == 7);
    assert(Decode(frame, 3, true, id, payload, length) == Result::Invalid);
    frame[0] = 0;
    assert(Decode(frame, 3, true, id, payload, length) == Result::Empty);
    frame[0] = frame[1] = 255;
    assert(Decode(frame, 3, true, id, payload, length) == Result::Empty);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'frames'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I', ROOT / 'native',
                            '-x', 'c++', '-', '-o', path], input=program, text=True, check=True)
            subprocess.run([path], check=True)


class Pointer(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++ no host')
    def test_touch_and_buttons(self):
        program = r'''
#include "ProBookPointer.h"
#include <cassert>
using namespace ProBookELAN;
int main() {
    Touch t;
    assert(!t.Update(false, false, 0, 0));
    assert(!t.Update(true, true, -1, 0));
    assert(t.Update(true, true, 0.5, 0.75) && t.pressed);
    assert(!t.Update(true, false, 0, 0) && t.pressed);
    assert(t.Update(true, true, 0.25, 0.75));
    assert(t.Update(false, false, 0, 0) && !t.pressed);
    assert(t.x == 0.25 && t.y == 0.75);
    assert(!t.Update(false, true, 0, 0));
    for (int i = 0; i < 9; ++i) {
        assert(t.Update(true, true, i / 8.0, 0) && t.pressed);
        assert(t.Update(false, true, 0, 0) && !t.pressed);
        assert(t.x == i / 8.0);
    }
    Buttons b;
    assert(b.Update(1, 0, 250) == 1);
    assert(b.Update(1, 200, 250) == 0);
    assert(b.Update(0, 210, 250) == 0);
    assert(b.Update(1, 220, 250) == 2);
    assert(b.Update(0, 230, 250) == 0);
    assert(b.Update(2, 240, 250) == 1);
    assert(b.Update(0, 250, 250) == 0);
    assert(b.Update(2, 700, 250) == 1);
    assert(b.Update(3, 710, 250) == 1);
    assert(b.Update(1, 720, 250) == 0);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'pointer'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I', ROOT / 'native',
                            '-x', 'c++', '-', '-o', path], input=program, text=True, check=True)
            subprocess.run([path], check=True)
