#pragma once
// The clock movement_maker.cpp reads, advanced by the simulation.
#include <SupportDefs.h>
extern bigtime_t gNow;
inline bigtime_t system_time() { return gNow; }
extern "C" void debug_printf(const char*, ...);
#ifndef B_INFINITE_TIMEOUT
#define B_INFINITE_TIMEOUT 9223372036854775807LL
#endif
