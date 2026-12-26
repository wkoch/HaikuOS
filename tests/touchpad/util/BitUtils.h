#pragma once
inline int count_set_bits(unsigned value) { return __builtin_popcount(value); }
