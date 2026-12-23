// Host stand-in for the input server and I2C device tree used to compile and
// run the InputStats sampler. IN_MODE selects the simulated condition.
#include <OS.h>
#include <dlfcn.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "ProBookInput.h"

// IN_MODE: 0 quiet, 1 devices present, 2 no bluetooth_server, 3 open error,
// 4 ioctl error, 5 flat (no touch slots), 6 opendir error, 7 bad entry names,
// 8 latency concentrated in the top bucket.
static int gMode = [] { const char* e = getenv("IN_MODE"); return e ? atoi(e) : 0; }();
static struct dirent gEntry;
static unsigned gIdx = 0;

bigtime_t system_time(void) { return 0; }
void snooze(bigtime_t) {}
status_t snooze_until(bigtime_t, int32_t) { return B_OK; }
status_t get_system_info(system_info*) { return B_OK; }
status_t get_cpu_info(uint32_t, int32_t, cpu_info*) { return B_OK; }
status_t get_next_team_info(int32_t* cookie, team_info* t)
{
    if (gMode == 2)
        return B_BAD_VALUE;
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
    if (!strncmp(path, "/dev/input/", 11))
        return (gMode == 3) ? -1 : 95;
    return real_open(path, flags, mode);
}
struct dirent* readdir(DIR*)
{
    if (!gMode)
        return nullptr;
    if (gIdx == 0) {
        strcpy(gEntry.d_name, (gMode == 7) ? "abc" : "0");
        ++gIdx;
        return &gEntry;
    }
    if (gIdx == 1) {
        strcpy(gEntry.d_name, (gMode == 7) ? "123456" : "12");
        ++gIdx;
        return &gEntry;
    }
    return nullptr;
}
DIR* opendir(const char* path)
{
    if (!strncmp(path, "/dev/input/", 11)) {
        gIdx = 0;
        return (gMode == 6) ? nullptr : reinterpret_cast<DIR*>(1);
    }
    return nullptr;
}
int closedir(DIR*) { return 0; }
int close(int) { return 0; }
int ioctl(int fd, unsigned long req, ...)
{
    va_list ap; va_start(ap, req);
    if (fd == 95 && req == kProBookStats) {
        if (gMode == 4) { va_end(ap); return -1; }
        auto* s = static_cast<ProBookStats*>(va_arg(ap, void*));
        *s = {};
        s->product = 0x312c;
        s->reads = 3;
        s->packets = 2;
        s->latency[0] = (gMode == 8) ? 0 : 5;
        s->latency[7] = (gMode == 8) ? 100 : 0;
        s->maxUs = (gMode == 8) ? 500000 : 500;
        s->touchSlots = (gMode == 5) ? 0 : 2;
        s->otherSlot = 1;
        va_end(ap); return 0;
    }
    va_end(ap);
    return -1;
}
}
