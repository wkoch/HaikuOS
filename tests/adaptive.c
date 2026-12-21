// Compile the same per-decoder policy as the private FFmpeg build.
#include <assert.h>
#include "ProBookAdaptive.h"

static void calibrate(PBAdaptive *s, unsigned gpu, unsigned cpu, unsigned latency)
{
    unsigned initial = s->winner;
    for (int i = 0; i < 20; ++i) {
        unsigned next = pb_plan(s, 1920, 1080, 1984, 1024, 1024);
        assert(next == (initial ^ (i & 1)));
        unsigned sample = next ? cpu : gpu;
        // An outlier on the faster path must not determine its median.
        if (i == 7) sample = 1000000;
        assert(pb_observe(s, next, next ? latency : 1000, sample) == (i == 19));
    }
    assert(s->cooldown == 280);
}

int main(void)
{
    PBAdaptive s = {0};
    calibrate(&s, 300, 200, 1050);
    assert(s.winner == PB_CPU);
    for (int i = 0; i < 280; ++i) {
        assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024) == PB_CPU);
        assert(!pb_observe(&s, PB_CPU, 1000, 100));
    }
    calibrate(&s, 185, 200, 1000);
    assert(s.winner == PB_CPU); // dead band
    for (int i = 0; i < 60; ++i) pb_observe(&s, PB_CPU, 1000, 200);
    for (int i = 0; i < 4; ++i) pb_observe(&s, PB_CPU, 9000, 200);
    assert(!s.cooldown);
    calibrate(&s, 120, 200, 1000);
    assert(s.winner == PB_GPU);
    assert(pb_plan(&s, 640, 360, 640, 320, 320) == PB_GPU && !s.cooldown);
    calibrate(&s, 300, 100, 2000); // CPU savings do not justify a long wait
    assert(s.winner == PB_GPU);
    pb_unavailable(&s);
    for (int i = 0; i < 300; ++i) {
        assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024) == PB_CPU);
        pb_observe(&s, PB_CPU, 20000, 9000);
    }
    assert(!s.cooldown);
    assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024) == PB_CPU);
    pb_observe(&s, PB_CPU, 1000, 100);
    assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024) == PB_GPU);
    assert(pb_plan(&s, 1920, 1080, 2048, 1024, 1024) == PB_GPU && !s.phase);
    for (int i = 0; i < 60; ++i) assert(!pb_stalled(&s, i < 14 ? 17000 : 100));
    for (int i = 0; i < 60; ++i) assert(pb_stalled(&s, i < 15 ? 17000 : 100) == (i == 59));
    PBHold h = {1, 640, 360, 30000000};
    assert(pb_held(&h, 1, 640, 360, 29999999));
    assert(!pb_held(&h, 1, 640, 360, 30000000));
    assert(!pb_held(&h, 2, 640, 360, 100));
    assert(!pb_held(&h, 1, 640, 480, 100));
}
