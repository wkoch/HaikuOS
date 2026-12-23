#include "Efficiency.h"
#include <cassert>
int main()
{
    assert(DischargeWatts(1, 0, 12000, UINT32_MAX) == 12.0);
    assert(DischargeWatts(1, 1, 1000, 11400) == 11.4);
    assert(isnan(DischargeWatts(1, 1, UINT32_MAX, 11400)));
    assert(isnan(DischargeWatts(1, 1, 400, UINT32_MAX)));
    assert(isnan(DischargeWatts(2, 0, 10000, 11000)));
    assert(isnan(DischargeWatts(3, 0, 10000, 11000)));
    assert(isnan(DischargeWatts(1, 2, 10000, 11000)));
    TargetHits hits;
    unsigned redraws = 0;
    for (unsigned click = 0; click < 900; ++click)
        redraws += hits.Mark(click % 9);
    assert(redraws == 9 && hits.Count() == 9);
    hits = {};
    assert(hits.Mark(8) && hits.Count() == 1 && hits.Contains(8));
    assert(!hits.Mark(8));
    EnergyWindow w;
    w.Add(10, 20, 2);
    w.Add(20, NAN, 1);
    w.Add(20, 30, 4);
    w.Add(NAN, 5, 1);
    assert(w.seconds == 2 && w.joules == 30);
    w.Temperature(AmdTemperature("  Current Temperature: 45.5 C\n"));
    w.Temperature(AmdTemperature("n/a"));
    w.Temperature(AmdTemperature("  Current Temperature: 31.7 C\n"));
    assert(w.peak == 45.5);
}
