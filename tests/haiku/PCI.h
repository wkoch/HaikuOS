// Subset of Haiku's os/drivers PCI.h used by native/Renoir.cpp.
#pragma once
#include <kernel.h>
#include <OS.h>
#include <stdint.h>

typedef uint8_t uchar;
typedef uint16_t ushort;
#define B_PCI_MODULE_NAME "bus_managers/pci/v1"

struct pci_info {
    ushort vendor_id;
    ushort device_id;
    uchar bus, device, function, revision, class_api, class_sub, class_base;
    uchar line_size, latency, header_type, bist, reserved;
    union {
        struct {
            uint32_t cardbus_cis;
            ushort subsystem_id;
            ushort subsystem_vendor_id;
            uint32_t rom_base, rom_base_pci, rom_size;
            uint32_t base_registers[6];
            uint32_t base_registers_pci[6];
            uint32_t base_register_sizes[6];
            uchar base_register_flags[6];
            uchar interrupt_line, interrupt_pin, min_grant, max_latency;
        } h0;
        struct { uint32_t dummy[6]; } h1;
        struct { uint32_t dummy[6]; } h2;
    } u;
};

typedef struct pci_module_info {
    bus_manager_info binfo;
    uint8_t (*read_io_8)(int);
    void (*write_io_8)(int, uint8_t);
    uint16_t (*read_io_16)(int);
    void (*write_io_16)(int, uint16_t);
    uint32_t (*read_io_32)(int);
    void (*write_io_32)(int, uint32_t);
    long (*get_nth_pci_info)(long index, pci_info* info);
    uint32_t (*read_pci_config)(uint8_t bus, uint8_t device, uint8_t function,
        uint16_t offset, uint8_t size);
    void (*write_pci_config)(uint8_t bus, uint8_t device, uint8_t function,
        uint16_t offset, uint8_t size, uint32_t value);
    phys_addr_t (*ram_address)(phys_addr_t physicalAddressInSystemMemory);
    status_t (*find_pci_capability)(uchar bus, uchar device, uchar function,
        uchar capId, uchar* offset);
    status_t (*reserve_device)(uchar bus, uchar device, uchar function,
        const char* driver_name, void* cookie);
    status_t (*unreserve_device)(uchar bus, uchar device, uchar function,
        const char* driver_name, void* cookie);
} pci_module_info;
