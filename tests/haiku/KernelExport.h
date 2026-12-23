// KernelExport.h stand-in for host compilation of native/Renoir.cpp.
#pragma once
#include <kernel.h>

enum { B_MODULE_NAME_LEN = 256 };

status_t create_area_impl(const char* name, void** start, uint32_t addressSpec,
    size_t size, uint32_t lock, uint32_t protection, area_id* out);
// The real caller passes &memory; declare the standard shape.
area_id create_area(const char* name, void** start, uint32_t addressSpec,
    size_t size, uint32_t lock, uint32_t protection);
status_t delete_area(area_id id);
area_id map_physical_memory(const char* areaName, phys_addr_t physicalAddress,
    size_t size, uint32_t flags, uint32_t protection, void** mappedAddress);
status_t get_memory_map_etc(int32_t team, const void* address, size_t numBytes,
    physical_entry* table, uint32_t* numEntries);
status_t get_module(const char* name, module_info** result);
status_t put_module(const char* name);
int32_t atomic_test_and_set(int32_t* p, int32_t val, int32_t expect);
void atomic_set(int32_t* p, int32_t val);
bigtime_t system_time(void);
status_t user_memcpy(void* dest, const void* src, size_t size);
