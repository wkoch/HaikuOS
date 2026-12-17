#ifndef PROBOOK_AUDIO_REPLAY_H
#define PROBOOK_AUDIO_REPLAY_H

#include <cmath>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Constructed on the heap only for explicit record-and-play. Never written to disk.
// Keep the first stereo pair until we know which channel has the stronger signal.
struct AudioReplay {
    static constexpr size_t kLimit = 4 * 192000;
    float samples[kLimit][2];
    size_t count = 0, played = 0;
    unsigned rate = 0, selected = 0;
    double gain = 0, center = 0;
    bool invalid = false;

    template<class T>
    void Append(const void* data, size_t bytes, unsigned channels, double hz, double scale)
    {
        if (channels < 1 || channels > 2 || !(hz >= 8000 && hz <= 192000)
            || unsigned(hz) != hz || (rate && rate != hz)) {
            invalid = true;
            return;
        }
        rate = unsigned(hz);
        const auto* src = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < bytes / sizeof(T) / channels && count < 4 * rate; ++i) {
            for (unsigned c = 0; c < channels; ++c) {
                T value;
                memcpy(&value, src, sizeof(value));
                src += sizeof(value);
                double sample = value / scale;
                samples[count][c] = sample >= -1 && sample <= 1 ? float(sample) : 0;
            }
            if (channels == 1)
                samples[count][1] = samples[count][0];
            ++count;
        }
    }

    bool Prepare()
    {
        if (invalid || !rate || count < rate / 10)
            return false;
        // Compare AC energy in 20 ms windows. Discount one loudest window
        // per channel so a single mechanical click cannot win over quiet speech.
        const size_t window = rate / 50;
        double best = 0;
        for (unsigned c = 0; c < 2; ++c) {
            double total = 0, energy = 0, loudest = 0;
            for (size_t i = 0; i < count; i += window) {
                const size_t n = count - i < window ? count - i : window;
                double sum = 0, sum2 = 0;
                for (size_t j = 0; j < n; ++j) {
                    const double v = samples[i+j][c];
                    sum += v;
                    sum2 += v * v;
                }
                const double ac = fmax(0., sum2 - sum * sum / n);
                loudest = fmax(loudest, ac);
                energy += ac;
                total += sum;
            }
            const double score = energy - loudest;
            if (score > best) {
                selected = c;
                center = total / count;
                best = score;
            }
        }
        if (best <= 0)
            return false;
        double peak = 0;
        for (size_t i = 0; i < count; ++i)
            peak = fmax(peak, fabs(samples[i][selected] - center));
        if (peak < 0.0005)
            return false;
        gain = fmin(32., 0.16 / peak);
        return true;
    }

    size_t Frames() const { return rate ? count * 48000 / rate : 0; }

    void Fill(float* out, size_t frames)
    {
        const size_t total = Frames();
        for (size_t i = 0; i < frames; ++i) {
            float value = 0;
            if (played < total) {
                const size_t start = played * rate / 48000;
                size_t end = (played + 1) * rate / 48000;
                if (end == start)
                    ++end;
                double sum = 0;
                for (size_t j = start; j < end; ++j)
                    sum += samples[j][selected] - center;
                const double fade = fmin(1., fmin(played, total - played) / 240.);
                value = float(sum / (end - start) * gain * fade);
                ++played;
            }
            out[2 * i] = out[2 * i + 1] = value;
        }
    }
};
#endif
