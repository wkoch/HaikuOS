// Compile the same per-decoder policy as the private FFmpeg build.
#include <assert.h>
#include "ProBookAdaptive.h"

static void calibrate(PBAdaptive *s, unsigned gpu, unsigned cpu, unsigned latency)
{
    unsigned initial = s->winner;
    for (int i = 0; i < 20; ++i) {
        unsigned next = pb_plan(s, 1920, 1080, 1984, 1024, 1024, 0);
        assert(next == (initial ^ (i & 1)));
        unsigned sample = next ? cpu : gpu;
        // An outlier on the faster path must not determine its median.
        if (i == 7) sample = 1000000;
        assert(pb_observe(s, next, next ? latency : 1000, sample) == (i == 19));
    }
    assert(s->cooldown == 280);
}

static unsigned choose_with_spikes(unsigned gpu_spikes, unsigned cpu_spikes, unsigned cpu_cost)
{
    PBAdaptive s = {0};
    for (int i = 0; i < 20; ++i) {
        unsigned path = pb_plan(&s, 1920, 1080, 1984, 1024, 1024, 0);
        unsigned spikes = path == PB_GPU ? gpu_spikes : cpu_spikes;
        unsigned wall = i >= 2 && (unsigned)i/2 <= spikes ? 17000 : 1000;
        pb_observe(&s, path, wall, path == PB_GPU ? 300 : cpu_cost);
    }
    return s.winner;
}

int main(void)
{
    assert(choose_with_spikes(0, 1, 100) == PB_CPU);
    assert(choose_with_spikes(0, 2, 100) == PB_GPU);
    assert(choose_with_spikes(2, 0, 320) == PB_CPU);
    assert(choose_with_spikes(2, 0, 600) == PB_GPU);
    assert(choose_with_spikes(2, 2, 100) == PB_GPU);
    PBAdaptive s = {0};
    unsigned samples = 0;
    for (int i = 0; i < 600; ++i) {
        assert(pb_sample_cpu(&s, 1));
        samples += pb_sample_cpu(&s, 0);
        unsigned path = pb_plan(&s, 1920, 1080, 1984, 1024, 1024, 0);
        pb_observe(&s, path, 1000, 100);
    }
    assert(samples == 40 && !s.cooldown);
    calibrate(&s, 300, 200, 1050);
    assert(s.winner == PB_CPU);
    for (int i = 0; i < 280; ++i) {
        assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024, 0) == PB_CPU);
        assert(!pb_observe(&s, PB_CPU, 1000, 100));
    }
    calibrate(&s, 185, 200, 1000);
    assert(s.winner == PB_CPU); // dead band
    for (int i = 0; i < 60; ++i) pb_observe(&s, PB_CPU, 1000, 200);
    for (int i = 0; i < 4; ++i) pb_observe(&s, PB_CPU, 9000, 200);
    assert(!s.cooldown);
    calibrate(&s, 120, 200, 1000);
    assert(s.winner == PB_GPU);
    assert(pb_plan(&s, 640, 360, 640, 320, 320, 0) == PB_GPU && !s.cooldown);
    calibrate(&s, 300, 100, 2000); // CPU savings do not justify a long wait
    assert(s.winner == PB_GPU);
    pb_unavailable(&s);
    for (int i = 0; i < 300; ++i) {
        assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024, 0) == PB_CPU);
        pb_observe(&s, PB_CPU, 20000, 9000);
    }
    assert(!s.cooldown);
    assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024, 0) == PB_CPU);
    pb_observe(&s, PB_CPU, 1000, 100);
    assert(pb_plan(&s, 1920, 1080, 1984, 1024, 1024, 0) == PB_GPU);
    s.cpu_retry = 59;
    pb_plan(&s, 1920, 1080, 1984, 1024, 1024, 0);
    assert(s.cpu_retry == 59);
    assert(pb_plan(&s, 1920, 1080, 2048, 1024, 1024, 0) == PB_GPU && !s.phase);
    assert(!s.cpu_retry);
    pb_unavailable(&s);
    assert(pb_plan(&s, 1920, 1080, 2048, 1024, 1024, 1) == PB_GPU && !s.cooldown);
    assert(pb_stalled(&s, 17000) == 0);
    assert(pb_plan(&s, 1920, 1080, 2048, 1024, 1024, 1) == PB_GPU && s.misses == 1);
    assert(pb_plan(&s, 1920, 1080, 2048, 1024, 1024, 0) == PB_GPU && !s.misses);
    for (int i = 0; i < 60; ++i) assert(!pb_stalled(&s, i < 14 ? 17000 : 100));
    for (int i = 0; i < 60; ++i) assert(pb_stalled(&s, i < 15 ? 17000 : 100) == (i == 59));
    PBHold h = {1, 640, 360, 30000000};
    assert(pb_held(&h, 1, 640, 360, 29999999));
    assert(!pb_held(&h, 1, 640, 360, 30000000));
    assert(!pb_held(&h, 2, 640, 360, 100));
    assert(!pb_held(&h, 1, 640, 480, 100));
}
