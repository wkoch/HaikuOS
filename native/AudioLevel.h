#ifndef PROBOOK_AUDIO_LEVEL_H
#define PROBOOK_AUDIO_LEVEL_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Maximum within-channel excursion in one buffer. Never retain samples.
// The result is expressed in units of full-scale amplitude, default 1/1000.
template<class T>
int MeterRange(const void* data, size_t bytes, unsigned channels, double scale, int units = 1000)
{
    if (!channels || channels > 64 || bytes / sizeof(T) < channels)
        return 0;
    double range = 0;
    for (size_t c = 0; c < channels; ++c) {
        double low = 1, high = -1;
        for (size_t i = c; i < bytes / sizeof(T); i += channels) {
            T sample;
            memcpy(&sample, (const uint8_t*)data + i * sizeof(T), sizeof(T));
            double value = sample / scale;
            if (!(value >= -1 && value <= 1))
                continue;
            if (value < low) low = value;
            if (value > high) high = value;
        }
        if (high - low > range) range = high - low;
    }
    return int(range * units);
}
#endif
