// Minimal Haiku kernel types for host compilation of native/Renoir.cpp.
#pragma once
#include <OS.h>
#include <stdint.h>
#include <stddef.h>

typedef uint64_t phys_addr_t;
typedef struct { void* dummy; } spinlock;
typedef struct { int32_t dummy; } rw_spinlock;
typedef struct { int32_t dummy; } seqlock;

#ifndef B_CUR_DRIVER_API_VERSION
#define B_CUR_DRIVER_API_VERSION 2
#endif
#define B_DEVICE_NOT_FOUND -13
#define B_ANY_KERNEL_ADDRESS 0x20000000
#define B_KERNEL_READ_AREA 0x10
#define B_KERNEL_WRITE_AREA 0x20
#define B_UNCACHED_MEMORY 0x40000000
#define B_NO_LOCK 0
#define B_FULL_LOCK 0x3
#define B_CONTIGUOUS 0x9
#define B_32_BIT_FULL_LOCK 0x5
#define B_32_BIT_CONTIGUOUS 0xb
#define B_CURRENT_TEAM 0
#define IS_USER_ADDRESS(a) (((uintptr_t)(a)) < (uintptr_t)0x800000000000)
#define B_NOT_ALLOWED -7
#define B_NOT_SUPPORTED -9
#define B_TIMED_OUT -8
#define B_BAD_DATA -13
#define B_NO_MEMORY -2
#define PCI_command 4
#define PCI_command_memory 0x2
#define PCI_command_master 0x4

typedef struct physical_entry {
    phys_addr_t address;
    uint64_t size;
} physical_entry;

typedef struct module_info {
    uint32_t dummy;
} module_info;

typedef struct bus_manager_info {
    uint32_t dummy;
} bus_manager_info;
