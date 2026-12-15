// Read-only discovery. Do not reserve the display, map MMIO or submit work.
#include <kernel.h>
#include <KernelExport.h>
#include <Drivers.h>
#include <PCI.h>
#include <boot_item.h>
#include <frame_buffer_console.h>
#include <string.h>
#include "Renoir.h"

using namespace ProBookGPU;
int32 api_version = B_CUR_DRIVER_API_VERSION;
static Snapshot sInfo;
static const char* sDevices[] = { kNode, nullptr };

static status_t Probe(Snapshot* out)
{
    pci_module_info* pci = nullptr;
    status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&pci);
    if (status != B_OK)
        return status;
    status = B_DEVICE_NOT_FOUND;
    pci_info p;
    for (long i = 0; pci->get_nth_pci_info(i, &p) == B_OK; ++i) {
        if (!Supported(p))
            continue;
        if (out) {
            size_t size = 0;
            auto* boot = (frame_buffer_boot_info*)get_boot_item(FRAME_BUFFER_BOOT_INFO, &size);
            if (size < sizeof(frame_buffer_boot_info))
                boot = nullptr;
            uint16 command = pci->read_pci_config(p.bus, p.device, p.function, PCI_command, 2);
            *out = Inspect(p, command, boot);
        }
        status = B_OK;
        break;
    }
    put_module(B_PCI_MODULE_NAME);
    return status;
}

static status_t Open(const char*, uint32, void** cookie)
{
    *cookie = &sInfo;
    return B_OK;
}

static status_t Close(void*) { return B_OK; }

static status_t Control(void*, uint32 op, void* dest, size_t size)
{
    if (op != kSnapshot || size != sizeof(sInfo) || !IS_USER_ADDRESS(dest))
        return B_BAD_VALUE;
    return user_memcpy(dest, &sInfo, size);
}

static status_t Read(void*, off_t, void*, size_t* n) { *n = 0; return B_NOT_ALLOWED; }
static status_t Write(void*, off_t, const void*, size_t* n) { *n = 0; return B_NOT_ALLOWED; }
static device_hooks sHooks = {Open, Close, Close, Control, Read, Write};

extern "C" status_t init_hardware() { return Probe(nullptr); }
extern "C" status_t init_driver() { return Probe(&sInfo); }
extern "C" void uninit_driver() {}
extern "C" const char** publish_devices() { return sDevices; }
extern "C" device_hooks* find_device(const char* name)
{
    return strcmp(name, kNode) == 0 ? &sHooks : nullptr;
}
