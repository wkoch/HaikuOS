#pragma once
#include <stdint.h>

// The transfer owner is the sole writer. Keep long bus failures bounded
// without imposing the full 50 ms pause on an isolated read error.
struct ProBookRetry {
    uint32_t delay = 0;
    uint32_t Error()
    {
        delay = delay == 0 ? 4000 : delay >= 25000 ? 50000 : delay * 2;
        return delay;
    }
    void Success() { delay = 0; }
};

inline unsigned ProBookBucket(int64_t us)
{
    unsigned i = 0;
    while (i < 7 && us > (1000 << i)) ++i;
    return i;
}

// Upper bound, in microseconds. Zero means no completed transfer.
inline uint32_t ProBookPercentile(const uint32_t* bins, uint32_t maximum, unsigned pct)
{
    uint64_t total = 0;
    for (int i = 0; i < 8; ++i) total += bins[i];
    if (!total) return 0;
    uint64_t left = (total * pct + 99) / 100;
    for (int i = 0; i < 7; ++i) {
        if (bins[i] >= left) return 1000u << i;
        left -= bins[i];
    }
    return maximum;
}
