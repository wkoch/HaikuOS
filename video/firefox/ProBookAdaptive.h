// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef PROBOOK_ADAPTIVE_H
#define PROBOOK_ADAPTIVE_H
#include <stdint.h>

enum { PB_GPU, PB_CPU, PB_SAMPLES = 9 };
typedef struct PBAdaptive {
    int width, height, pitch[3], separate;
    unsigned cpu_retry;
    unsigned phase, winner, cooldown, slow, blocked, misses, period;
    uint32_t wall[2][PB_SAMPLES], cpu[2][PB_SAMPLES];
} PBAdaptive;

// All state belongs to one decoder. Sample on real frames, never run the
// conversion twice. Warm each path once, then alternate the two paths.
static inline unsigned pb_plan(PBAdaptive *s, int w, int h, int y, int u, int v, int separate)
{
    if (s->width != w || s->height != h || s->pitch[0] != y ||
        s->pitch[1] != u || s->pitch[2] != v || s->separate != separate) {
        PBAdaptive fresh = { .width=w, .height=h, .pitch={y,u,v}, .separate=separate };
        *s = fresh;
    }
    if (s->cooldown)
        return s->winner;
    s->blocked = 0;
    return (s->phase & 1) ^ s->winner;
}

static inline int pb_sample_cpu(const PBAdaptive *s, int trace)
{
    return trace || !s->cooldown;
}

static inline uint32_t pb_median(uint32_t *a)
{
    for (int i = 1; i < PB_SAMPLES; i++) {
        uint32_t x = a[i];
        int j = i;
        while (j && a[j-1] > x) {
            a[j] = a[j-1];
            --j;
        }
        a[j] = x;
    }
    return a[PB_SAMPLES/2];
}

static inline void pb_unavailable(PBAdaptive *s)
{
    s->winner = PB_CPU;
    s->blocked = 1;
    s->cooldown = 300;
    s->phase = s->slow = 0;
}

// Return nonzero at the end of a measurement window. Times are microseconds.
// Keep the incumbent unless the challenger saves >=15% thread time and at
// least 20 us, with bounded latency regression, or resolves a long stall.
static inline int pb_observe(PBAdaptive *s, unsigned path, uint32_t wall, uint32_t cpu)
{
    if (s->cooldown) {
        --s->cooldown;
        s->slow = wall > 8000 ? s->slow + 1 : 0;
        if (!s->blocked && s->cooldown <= 220 && s->slow >= 4)
            s->cooldown = s->slow = 0;
        return 0;
    }
    unsigned i = s->phase++;
    if (i < 2) return 0;
    s->wall[path][i/2-1] = wall;
    s->cpu[path][i/2-1] = cpu;
    if (s->phase != 2*(PB_SAMPLES+1)) return 0;
    unsigned a = s->winner, b = 1-a;
    uint64_t wa = pb_median(s->wall[a]), wb = pb_median(s->wall[b]);
    uint64_t ca = pb_median(s->cpu[a]), cb = pb_median(s->cpu[b]);
    // pb_median sorted the windows. Ignore one scheduling outlier but
    // refuse a cheaper route that repeatedly misses the latency budget.
    uint64_t tail_a = s->wall[a][PB_SAMPLES-2], tail_b = s->wall[b][PB_SAMPLES-2];
    int saves_cpu = cb+20 <= ca && cb*100 <= ca*85 && wb <= wa+wa/10+50;
    int recovers = (wa >= 8000 && wb*100 <= wa*75) ||
                   (tail_a >= 8000 && tail_b < 8000 && tail_b*100 <= tail_a*75 &&
                    wb <= wa+wa/10+50);
    if ((saves_cpu && tail_b < 8000) ||
        (recovers && tail_b < tail_a && cb <= ca+ca/4+50))
        s->winner = b;
    s->cooldown = 280;
    s->phase = s->slow = 0;
    return 1;
}

// Protect later *opens* of a stream with sustained download stalls. Changing
// a live decoder mid-GOP would invalidate references. No persisted identity.
typedef struct PBHold {
    int codec, width, height;
    int64_t until;
} PBHold;

static inline int pb_stalled(PBAdaptive *s, uint32_t us)
{
    if (us > 16667) ++s->misses;
    if (++s->period < 60) return 0;
    int stalled = s->misses >= 15;
    s->period = s->misses = 0;
    return stalled;
}

static inline int pb_held(const PBHold *h, int codec, int w, int height, int64_t now)
{
    return now >= 0 && now < h->until && w > 0 && height > 0 &&
        h->width == w && h->height == height && h->codec == codec;
}
#endif
