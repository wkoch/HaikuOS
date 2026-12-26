#include <OS.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "ProBookInput.h"
#include "ProBookTiming.h"

static bool BluetoothRunning()
{
    int32 cookie = 0;
    team_info info;
    while (get_next_team_info(&cookie, &info) == B_OK) {
        const char* args = info.args;
        size_t length = strcspn(args, " ");
        const char* name = args + length;
        while (name != args && name[-1] != '/')
            --name;
        if (size_t(args + length - name) == strlen("bluetooth_server")
            && strncmp(name, "bluetooth_server", strlen("bluetooth_server")) == 0)
            return true;
    }
    return false;
}

static void Inspect(const char* folder)
{
    DIR* dir = opendir(folder);
    if (dir == nullptr)
        return;
    while (dirent* entry = readdir(dir)) {
        size_t length = strlen(entry->d_name);
        if (length == 0 || length > 5 || strspn(entry->d_name, "0123456789") != length)
            continue;
        char path[96];
        snprintf(path, sizeof(path), "%s/%.*s", folder, int(length), entry->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        ProBookStats s = {};
        if (fd >= 0 && ioctl(fd, kProBookStats, &s, sizeof(s)) == 0) {
            printf("ELAN %s 04f3:%04x reads=%u errors=%u empty=%u invalid=%u "
                "packets=%u dropped=%u delivered=%u\n", path, s.product, s.reads,
                s.errors, s.empty, s.invalid, s.packets, s.dropped, s.delivered);
            printf("ELAN-events %s 04f3:%04x primary=%u secondary=%u up=%u "
                "slow20ms=%u max_us=%u\n", path, s.product, s.primary, s.secondary,
                s.up, s.slow, s.maxUs);
            printf("ELAN-bus %s 04f3:%04x p95_upper_us=%u p99_upper_us=%u\n",
                path, s.product, ProBookPercentile(s.latency, s.maxUs, 95),
                ProBookPercentile(s.latency, s.maxUs, 99));
            if (s.touchSlots)
                printf("ELAN-touch %s 04f3:%04x slots=%u other_slot=%u\n",
                    path, s.product, s.touchSlots, s.otherSlot);
        } else {
            printf("ELAN %s unavailable\n", path);
        }
        if (fd >= 0)
            close(fd);
    }
    closedir(dir);
}

int main()
{
    printf("bluetooth_server %s\n", BluetoothRunning() ? "running" : "not_observed");
    Inspect("/dev/input/mouse/i2c");
    Inspect("/dev/input/tablet/i2c");
    Inspect("/dev/input/touchpad/i2c");
    return 0;
}
