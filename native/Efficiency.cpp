// Bounded sampler for the Haiku panel and lab. No persistent polling service.
#include <OS.h>
#include "power_managment.h"
#include "Efficiency.h"
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <vector>

static double Battery()
{
    double sum = 0;
    bool found = false;
    for (int i = 0; i < 4; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/power/acpi_battery/%d", i);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        acpi_battery_info status{};
        acpi_extended_battery_info info{};
        bool ok = ioctl(fd, GET_BATTERY_INFO, &status, sizeof(status)) == B_OK
            && ioctl(fd, GET_EXTENDED_BATTERY_INFO, &info, sizeof(info)) == B_OK;
        close(fd);
        if (!ok || (status.state & BATTERY_CHARGING)) return NAN;
        if (!(status.state & BATTERY_DISCHARGING)) continue;
        sum += DischargeWatts(status.state, info.power_unit, status.current_rate, status.voltage);
        found = true;
    }
    return found ? sum : NAN;
}

static double Thermal()
{
    int fd = open("/dev/power/amd_thermal/0", O_RDONLY);
    if (fd < 0) return NAN;
    char line[128] = {};
    ssize_t n = read(fd, line, sizeof(line) - 1);
    close(fd);
    return n > 0 ? AmdTemperature(line) : NAN;
}

static void Field(const char* key, double value)
{
    if (isfinite(value)) printf(" %s=%.3f", key, value);
    else printf(" %s=na", key);
}

int main(int argc, char** argv)
{
    char* end = nullptr;
    long duration = argc == 2 ? strtol(argv[1], &end, 10) : 1;
    if (argc > 2 || (end && *end) || duration < 1 || duration > 3600) return 2;
    system_info system{};
    if (get_system_info(&system) != B_OK || !system.cpu_count) return 1;
    std::vector<cpu_info> cpu(system.cpu_count);
    bigtime_t first = 0, last = 0, base = 0;
    EnergyWindow window;
    double prior = NAN;
    for (int i = 0; i <= duration; ++i) {
        if (i && snooze_until(first + i * 1000000LL, B_SYSTEM_TIMEBASE) != B_OK) return 1;
        if (get_cpu_info(0, cpu.size(), cpu.data()) != B_OK ||
            get_system_info(&system) != B_OK || system.cpu_count != cpu.size()) return 1;
        bigtime_t now = system_time(), active = 0;
        for (const auto& core : cpu) active += core.active_time;
        if (!i) { first = now; base = active; }
        double power = Battery();
        window.Temperature(Thermal());
        if (i) window.Add(prior, power, (now - last) / 1e6);
        prior = power;
        last = now;
        if (i == duration) {
            if (last <= first || active < base) return 1;
            printf("efficiency");
            Field("elapsed_s", (last - first) / 1e6);
            Field("cpu_pct", 100.0 * (active - base) / (last - first) / cpu.size());
            Field("used_mib", system.used_pages * double(B_PAGE_SIZE) / 1048576);
            Field("amd_peak_c", window.peak);
            Field("battery_valid_s", window.seconds);
            Field("battery_w", window.seconds ? window.joules / window.seconds : NAN);
            Field("battery_j", window.seconds ? window.joules : NAN);
            puts("");
        }
    }
    return 0;
}
