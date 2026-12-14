#ifndef PROBOOK_TONE_H
#define PROBOOK_TONE_H
#include <math.h>
#include <stddef.h>

// Two short tones, stereo float at 48 kHz. Keep the output gain unchanged.
struct ProBookTone {
    size_t frame = 0;
    void Fill(float* buffer, size_t frames)
    {
        for (size_t i = 0; i < frames; ++i, ++frame) {
            size_t pos = frame % 24000;
            float sample = 0;
            if (frame < 48000 && pos < 14400) {
                double fade = fmin(1., fmin(pos, 14400 - pos) / 480.);
                double hz = frame < 24000 ? 440. : 660.;
                sample = float(0.08 * fade * sin(6.283185307179586 * hz * pos / 48000.));
            }
            buffer[i * 2] = buffer[i * 2 + 1] = sample;
        }
    }
};
#endif
