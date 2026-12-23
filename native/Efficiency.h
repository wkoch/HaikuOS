#pragma once
#include <stdint.h>
#include <math.h>
#include <stdio.h>

// ACPI _BST uses UINT32_MAX for an unknown value, e.g. the ProBook's -1 mA.
// Report discharge at the battery terminals, never attribute it to the GPU.
inline double DischargeWatts(uint32_t state, uint32_t unit, uint32_t rate,
    uint32_t millivolts)
{
    if ((state & 3) != 1 || rate == 0 || rate == UINT32_MAX || unit > 1)
        return NAN;
    if (unit && (!millivolts || millivolts == UINT32_MAX))
        return NAN;
    double watts = unit ? double(rate) * millivolts / 1000000.0 : rate / 1000.0;
    return watts <= 300 ? watts : NAN;
}

inline double AmdTemperature(const char* text)
{
    unsigned whole, tenth;
    if (sscanf(text, " Current Temperature: %u.%u C", &whole, &tenth) != 2
        || whole > 125 || tenth > 9)
        return NAN;
    return whole + tenth * 0.1;
}

struct TargetHits {
    unsigned Count() const { return __builtin_popcount(mask); }
    bool Contains(unsigned index) const { return mask & (1u << index); }

    bool Mark(unsigned index)
    {
        if (Contains(index)) return false;
        mask |= 1u << index;
        return true;
    }

private:
    unsigned mask = 0;
};

struct EnergyWindow {
    double joules = 0, seconds = 0, peak = NAN;
    void Add(double before, double after, double duration)
    {
        if (duration > 0 && duration <= 3 && isfinite(before) && isfinite(after)) {
            joules += (before + after) * 0.5 * duration;
            seconds += duration;
        }
    }
    void Temperature(double value)
    {
        if (isfinite(value) && (!isfinite(peak) || value > peak))
            peak = value;
    }
};
