// Host stand-in for the Haiku power subsystem, used to compile and run the
// Efficiency sampler. Only the files in native/ are under test; this file
// simulates the kernel interfaces and a deterministic clock.
#include <OS.h>
#include <dlfcn.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "power_managment.h"

// EFF_MODE bit flags: 1 discharging battery, 2 charging, 4 thermal file.
static int gMode = [] { const char* e = getenv("EFF_MODE"); return e ? atoi(e) : 0; }();
static bigtime_t gNow = 0;
static int gCalls = 0;

bigtime_t system_time(void) { return gNow; }
void snooze(bigtime_t us) { gNow += us; }
status_t snooze_until(bigtime_t when, int32_t) { gNow = when; return B_OK; }
status_t get_system_info(system_info* s) { s->cpu_count = 2; s->used_pages = 1000; return B_OK; }
status_t get_cpu_info(uint32_t, int32_t n, cpu_info* out)
{
    for (int32_t i = 0; i < n; ++i)
        out[i].active_time = 10 + (++gCalls);
    return B_OK;
}
status_t get_next_team_info(int32_t* cookie, team_info* t)
{
    if (*cookie == 0) {
        *cookie = 1;
        strcpy(t->args, "/boot/system/servers/bluetooth_server --x");
        return B_OK;
    }
    return B_BAD_VALUE;
}

extern "C" {
static int (*real_open)(const char*, int, ...) = nullptr;
int open(const char* path, int flags, ...)
{
    if (!real_open)
        real_open = reinterpret_cast<int(*)(const char*, int, ...)>(dlsym(RTLD_NEXT, "open"));
    va_list ap; va_start(ap, flags);
    int mode = 0666;
    if (flags & 0x40)
        mode = va_arg(ap, int);
    va_end(ap);
    if (!strcmp(path, "/dev/power/amd_thermal/0"))
        return (gMode & 4) ? 90 : real_open(path, flags, mode);
    if (!strncmp(path, "/dev/power/acpi_battery/", 24)) {
        const int i = path[24] - '0';
        if (i == 0 && (gMode & 3))
            return 80;
    }
    return real_open(path, flags, mode);
}
static int (*real_close)(int) = nullptr;
int close(int fd)
{
    if (fd == 80 || fd == 90)
        return 0;
    if (!real_close)
        real_close = reinterpret_cast<int(*)(int)>(dlsym(RTLD_NEXT, "close"));
    return real_close(fd);
}
int ioctl(int fd, unsigned long req, ...)
{
    va_list ap; va_start(ap, req);
    if (fd == 80) {
        if (req == GET_BATTERY_INFO) {
            auto* s = static_cast<acpi_battery_info*>(va_arg(ap, void*));
            *s = {};
            s->state = (gMode & 1) ? BATTERY_DISCHARGING
                : (gMode & 2) ? BATTERY_CHARGING : 0;
            s->current_rate = 1000;
            s->voltage = 11400;
            va_end(ap); return 0;
        }
        if (req == GET_EXTENDED_BATTERY_INFO) {
            auto* e = static_cast<acpi_extended_battery_info*>(va_arg(ap, void*));
            *e = {};
            e->power_unit = ACPI_BATTERY_UNIT_MA;
            va_end(ap); return 0;
        }
    }
    va_end(ap);
    return -1;
}
ssize_t read(int fd, void* buf, size_t n)
{
    if (fd == 90) {
        const char* line = "  Current Temperature: 45.5 C\n";
        size_t l = strlen(line);
        if (l > n - 1) l = n - 1;
        memcpy(buf, line, l);
        return static_cast<ssize_t>(l);
    }
    return -1;
}
}
