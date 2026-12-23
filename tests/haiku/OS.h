// Host stand-ins for the Haiku OS Kit used to compile the panel helpers.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef int8_t int8;
typedef int16_t int16;
typedef int32_t int32;
typedef int64_t int64;
typedef int32_t status_t;
typedef int64_t bigtime_t;
typedef uint32_t team_id;
typedef int32_t area_id;

#ifndef B_OK
enum { B_OK = 0, B_ERROR = -1, B_NO_MEMORY = -2, B_BAD_VALUE = -3, B_BUSY = -5,
       B_ENTRY_NOT_FOUND = -6, B_NOT_FOUND = -1,
       B_NOT_ALLOWED = -7, B_TIMED_OUT = -8, B_NOT_SUPPORTED = -9, B_NO_INIT = -12,
       B_BAD_DATA = -13, B_ERROR_SHIFT = 0 };
#endif
#define B_PAGE_SIZE 4096
#define B_SYSTEM_TIMEBASE 0
#define B_NORMAL_PRIORITY 0
#define B_RELATIVE_TIMEOUT 0x8
#define B_ABSOLUTE_TIMEOUT 0x20
#define B_TIMEOUT 0x8000
#define B_MAX_CPU_COUNT 128

struct system_info {
    bigtime_t boot_time;
    uint32_t cpu_count;
    uint64_t total_pages, used_pages;
};

struct cpu_info {
    int64_t active_time;
    int64_t idle_time;
    int64_t interrupt_time;
    int64_t user_time;
    int64_t nice_time;
    int64_t kernel_time;
};

struct team_info {
    team_id id;
    team_id parent;
    char name[64];
    char args[256];
    struct { int32_t allow_create_team; int32_t allow_create_thread; } flags;
};

status_t get_system_info(system_info*);
status_t get_cpu_info(uint32_t first, int32_t count, cpu_info* out);
status_t get_next_team_info(int32_t* cookie, team_info*);
bigtime_t system_time(void);
void snooze(bigtime_t microseconds);
status_t snooze_until(bigtime_t when, int32_t base);
status_t get_module(const char* name, void** result);
status_t put_module(const char* name);

#ifndef __cplusplus
#endif
int32_t atomic_add(int32_t* value, int32_t add);
int32_t atomic_get(int32_t* value);
void atomic_set(int32_t* value, int32_t newValue);
