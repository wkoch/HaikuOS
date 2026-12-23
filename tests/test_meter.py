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
#include "ProBookTone.h"
#include <cassert>
int main() {
    ProBookTone tone;
    float sound[2 * 50000];
    tone.Fill(sound, 13000);
    tone.Fill(sound + 26000, 37000);
    int first = 0, second = 0;
    for (int i = 0; i < 50000; ++i) {
        float sample = sound[2 * i];
        assert(sample == sound[2 * i + 1] && fabs(sample) <= 0.081);
        if (i % 24000 >= 14400 || i >= 48000) assert(sample == 0);
        if (i && sound[2 * i - 2] <= 0 && sample > 0)
            ++(i < 24000 ? first : second);
    }
    assert(first == 132 && second == 198);
    int16_t stereo[] = { 16384, -16384, 16384, -16384 };
    assert(MeterRange<int16_t>(stereo, sizeof(stereo), 2, 32768) == 0);
    assert(MeterRange<int16_t>(stereo, sizeof(stereo), 1, 32768) == 1000);
    assert(MeterRange<int16_t>(stereo, sizeof(stereo), 0, 32768) == 0);
    assert(MeterRange<int16_t>(stereo, 1, 1, 32768) == 0);
    float voice[] = {0, 0.25, -0.5, 0};
    assert(MeterRange<float>(voice, sizeof(voice), 1, 1) == 750);
    int32_t quiet[] = {0, 0, 0};
    assert(MeterRange<int32_t>(quiet, sizeof(quiet), 1, 2147483648.) == 0);
    // Out-of-range samples are ignored, not folded into the excursion.
    float clipped[] = {0, 2.0f, -0.5f, 0};
    assert(MeterRange<float>(clipped, sizeof(clipped), 1, 1) == 500);
    // A channel count above 64 is rejected without reading.
    assert(MeterRange<float>(voice, sizeof(voice), 65, 1) == 0);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'level'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I',
                            Path(__file__).resolve().parents[1] / 'native',
                            '-x', 'c++', '-', '-o', path], input=program, text=True, check=True)
            subprocess.run([path], check=True)
