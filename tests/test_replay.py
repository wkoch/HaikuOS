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
    // Invalid append: a bad channel count or frame rate marks the clip invalid.
    clip.reset(new AudioReplay);
    clip->Append<float>(quiet.data(), quiet.size()*4, 3, 48000, 1);
    assert(clip->invalid && !clip->Prepare());
    clip.reset(new AudioReplay);
    clip->Append<float>(quiet.data(), quiet.size()*4, 1, 1000, 1);
    assert(clip->invalid);
    // Mono input is duplicated to both channels.
    clip.reset(new AudioReplay);
    std::vector<float> mono(48000);
    for (unsigned i = 0; i < 48000; ++i)
        mono[i] = (i % 2 ? 0.3f : -0.3f);
    clip->Append<float>(mono.data(), mono.size()*4, 1, 48000, 1);
    assert(clip->count == 48000);
    for (unsigned i = 0; i < 48000; i += 1000)
        assert(clip->samples[i][0] == clip->samples[i][1]);
    assert(clip->Prepare());
    // Too short a recording cannot be prepared.
    clip.reset(new AudioReplay);
    clip->Append<float>(mono.data(), 4 * 4, 1, 48000, 1);
    assert(clip->count == 4 && !clip->Prepare());
    // A signal with no excursion above the threshold cannot be prepared.
    clip.reset(new AudioReplay);
    std::vector<float> tiny(48000, 0.0001f);
    clip->Append<float>(tiny.data(), tiny.size()*4, 1, 48000, 1);
    assert(!clip->Prepare());
    // A constant (zero AC energy) recording cannot select a channel.
    clip.reset(new AudioReplay);
    std::vector<float> constant(48000, 0.5f);
    clip->Append<float>(constant.data(), constant.size()*4, 1, 48000, 1);
    assert(!clip->Prepare());
    // A low rate clips playback: Fill advances by whole source frames.
    clip.reset(new AudioReplay);
    std::vector<float> low(8000);
    for (unsigned i = 0; i < 8000; ++i)
        low[i] = (i % 2 ? 0.4f : -0.4f);
    clip->Append<float>(low.data(), low.size()*4, 1, 8000, 1);
    assert(clip->Prepare() && clip->Frames() == 48000);
    std::vector<float> out(48000 * 2);
    clip->Fill(out.data(), 48000);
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
