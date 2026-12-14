from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class Meter(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_excursion(self):
        program = r'''
#include "AudioLevel.h"
#include <cassert>
int main() {
    int16_t stereo[] = { 16384, -16384, 16384, -16384 };
    assert(MeterRange<int16_t>(stereo, sizeof(stereo), 2, 32768) == 0);
    assert(MeterRange<int16_t>(stereo, sizeof(stereo), 1, 32768) == 1000);
    assert(MeterRange<int16_t>(stereo, sizeof(stereo), 0, 32768) == 0);
    assert(MeterRange<int16_t>(stereo, 1, 1, 32768) == 0);
    float voice[] = {0, 0.25, -0.5, 0};
    assert(MeterRange<float>(voice, sizeof(voice), 1, 1) == 750);
    int32_t quiet[] = {0, 0, 0};
    assert(MeterRange<int32_t>(quiet, sizeof(quiet), 1, 2147483648.) == 0);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'level'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I',
                            Path(__file__).resolve().parents[1] / 'native',
                            '-x', 'c++', '-', '-o', path], input=program, text=True, check=True)
            subprocess.run([path], check=True)
