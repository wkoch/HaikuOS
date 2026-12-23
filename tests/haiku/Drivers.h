// Host stand-in for os/drivers/Drivers.h, the device-hook ABI.
#pragma once
#include <OS.h>
#include <stddef.h>
#define B_DEVICE_OP_CODES_END 0x8000
#define B_CUR_DRIVER_API_VERSION 2
typedef status_t (*device_read_hook)(void* cookie, off_t position, void* data, size_t* numBytes);
typedef status_t (*device_write_hook)(void* cookie, off_t position, const void* data, size_t* numBytes);
typedef status_t (*device_control_hook)(void* cookie, uint32_t op, void* data, size_t length);
typedef status_t (*device_open_hook)(const char* name, uint32_t flags, void** cookie);
typedef status_t (*device_close_hook)(void* cookie);
typedef status_t (*device_free_hook)(void* cookie);
typedef struct device_hooks {
    device_open_hook open;
    device_close_hook close;
    device_free_hook free;
    device_control_hook control;
    device_read_hook read;
    device_write_hook write;
    void* select;
    void* deselect;
    void* readv;
    void* writev;
} device_hooks;
