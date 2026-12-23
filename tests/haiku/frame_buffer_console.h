#pragma once
#include <kernel.h>
#include <stdint.h>
typedef uintptr_t addr_t;
#define FRAME_BUFFER_BOOT_INFO "frame_buffer/v1"
struct frame_buffer_boot_info {
    area_id area;
    addr_t physical_frame_buffer;
    addr_t frame_buffer;
    int32_t width;
    int32_t height;
    int32_t depth;
    int32_t bytes_per_row;
    uint8_t vesa_capabilities;
};
