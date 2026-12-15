#pragma once
// ABI types used by Haiku's USERLAND_HID sources on a Linux host.
#include <inttypes.h>
#include <stddef.h>
using uint8 = uint8_t;
using uint16 = uint16_t;
using uint32 = uint32_t;
using uint64 = uint64_t;
using int8 = int8_t;
using int16 = int16_t;
using int32 = int32_t;
using int64 = int64_t;
using bigtime_t = int64;
using status_t = int32;
enum { B_OK = 0, B_ERROR = -1, B_NO_MEMORY = -2, B_BAD_VALUE = -3, B_NO_INIT = -4, B_BUSY = -5 };
#define B_PRId32 PRId32
#define B_PRIu32 PRIu32
#define B_PRIx32 PRIx32
#define _PACKED __attribute__((packed))
