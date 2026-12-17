import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tools import synthetic_audio


class Replay(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_rates_channels_duration_and_gain(self):
        program = r'''
#include "AudioReplay.h"
#include <cassert>
#include <memory>
#include <vector>
int main() {
    for (unsigned rate : {8000, 44100, 48000, 96000, 192000}) {
        std::unique_ptr<AudioReplay> clip(new AudioReplay);
        std::vector<int16_t> stereo(2 * rate);
        for (unsigned i = 0; i < rate; ++i) {
            stereo[i*2] = 10000; // DC offset must not select a silent channel.
            stereo[i*2+1] = int16_t(3000 * sin(6.283185307179586 * 730 * i / rate));
        }
        for (int i = 0; i < 5; ++i)
            clip->Append<int16_t>(stereo.data(), stereo.size() * 2, 2, rate, 32768);
        assert(clip->Prepare() && clip->selected == 1 && clip->Frames() == 192000);
        std::vector<float> out(2 * 193000);
        clip->Fill(out.data(), 12345);
        clip->Fill(out.data() + 24690, 193000 - 12345);
        unsigned crossings = 0;
        for (unsigned i = 0; i < out.size(); i += 2) {
            assert(fabs(out[i]) <= 0.161 && out[i] == out[i+1]);
            if (i >= 384000) assert(out[i] == 0);
            if (i && out[i-2] <= 0 && out[i] > 0) ++crossings;
        }
        assert(crossings == 2920 && clip->played == 192000);
    }
    std::unique_ptr<AudioReplay> clip(new AudioReplay);
    std::vector<float> quiet(48000, 0.5f);
    clip->Append<float>(quiet.data(), quiet.size() * 4, 1, 48000, 1);
    assert(!clip->Prepare());
    clip->Append<float>(quiet.data(), quiet.size() * 4, 1, 44100, 1);
    assert(clip->invalid);
    clip.reset(new AudioReplay);
    // One sharp impulse on the left and a quiet, sustained signal on the right.
    std::vector<float> weak(96000);
    weak[0] = 1.0f;
    for (unsigned i = 0; i < 48000; ++i)
        weak[2*i+1] = 0.002f * sin(6.283185307179586 * 730 * i / 48000);
    clip->Append<float>(weak.data(), weak.size()*4, 2, 48000, 1);
    assert(clip->Prepare() && clip->selected == 1 && clip->gain == 32);
    clip->Fill(weak.data(), 48000);
    double peak = 0;
    for (float v : weak) peak = fmax(peak, fabs(v));
    assert(peak > 0.06 && peak < 0.065);
    clip.reset(new AudioReplay);
    quiet[0] = -1.f;
    clip->Append<float>(quiet.data(), quiet.size()*4, 1, 48000, 1);
    assert(!clip->Prepare());
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'replay'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I',
                            Path(__file__).resolve().parents[1] / 'native',
                            '-x', 'c++', '-', '-o', path], input=program, text=True, check=True)
            subprocess.run([path], check=True)

    def test_output_must_match_injected_signal(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'result.raw'
            path.write_bytes(bytes(48000 * 4))
            with self.assertRaises(RuntimeError):
                synthetic_audio.check(path)
            cmd = []
            synthetic_audio.configure(Path(tmp), cmd)
            with (Path(tmp) / 'source.raw').open('rb') as src:
                path.write_bytes(src.read(48000 * 4))
            self.assertIn('730 Hz', synthetic_audio.check(path))
