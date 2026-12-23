// Exercise Haiku's upstream DeviceList (hid_shared) on the host.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "DeviceList.h"

int main()
{
    {
        DeviceList list;
        assert(list.CountDevices() == 0);
        assert(list.PublishDevices() != nullptr);
        const char** published = list.PublishDevices();
        assert(published[0] == nullptr);
        assert(list.FindDevice("a") == nullptr);
        assert(list.DeviceAt(0) == nullptr);

        int a = 1, b = 2, c = 3;
        assert(list.AddDevice("input/a", &a) == B_OK);
        assert(list.AddDevice("input/b", &b) == B_OK);
        assert(list.AddDevice("input/a", &c) == B_OK);
        assert(list.CountDevices() == 3);
        assert(list.CountDevices("input/a") == 2);
        assert(list.CountDevices("input/b") == 1);
        assert(list.FindDevice("input/a") == &a);
        assert(list.FindDevice(nullptr, &c) == &c);
        assert(list.FindDevice("input/c") == nullptr);
        assert(list.FindDevice(nullptr, nullptr) == nullptr);
        assert(list.FindDevice(nullptr, &b) == &b);
        assert(list.DeviceAt(0) == &a && list.DeviceAt(1) == &b && list.DeviceAt(2) == &c);
        assert(list.DeviceAt(-1) == nullptr && list.DeviceAt(3) == nullptr);

        const char** list1 = list.PublishDevices();
        assert(list1 != nullptr);
        assert(list1[0] != nullptr && strcmp(list1[0], "input/a") == 0);
        assert(list1[1] != nullptr && strcmp(list1[1], "input/b") == 0);
        assert(list1[2] != nullptr && strcmp(list1[2], "input/a") == 0);
        assert(list1[3] == nullptr);

        assert(list.RemoveDevice("input/a", &a) == B_OK);
        assert(list.CountDevices() == 2);
        assert(list.FindDevice("input/a") == &c);
        assert(list.RemoveDevice("input/a") == B_OK);
        assert(list.CountDevices() == 1);
        assert(list.FindDevice("input/a") == nullptr);
        assert(list.RemoveDevice("input/a") == B_ENTRY_NOT_FOUND);
        int unused = 0;
        assert(list.RemoveDevice("input/b", &unused) == B_OK); // name match wins
        assert(list.RemoveDevice("input/b") == B_ENTRY_NOT_FOUND);
        assert(list.RemoveDevice(nullptr, &unused) == B_ENTRY_NOT_FOUND);
        assert(list.CountDevices() == 0);
        assert(list.RemoveDevice(nullptr, nullptr) == B_BAD_VALUE);
    }
    puts("DeviceList add/remove/find/count/publish OK");
    return 0;
}
