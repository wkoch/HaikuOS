// Only compiled in the disposable QEMU builder. Never included in a package.
#ifndef PROBOOK_TEST_VM
#error "requires disposable builder"
#endif
#include <kernel.h>
#include <Drivers.h>
#include <string.h>
#include "PinnedFrame.h"

using namespace ProBookGPU;
int32 api_version = B_CUR_DRIVER_API_VERSION;
static const char* sDevices[] = {"misc/probook_edu", nullptr};
static const char* sResult = "edu: device missing\n";
static constexpr uint64_t kBuffer = 0x40000;
using Root = decltype(FullHD::table);

static bool Transfer(volatile uint64* regs, uint64_t src, uint64_t dst,
    uint32_t count, uint64_t command)
{
    if (regs[3] & 1)
        return false;
    regs[0] = src;
    regs[1] = dst;
    regs[2] = count;
    memory_write_barrier();
    regs[3] = command;
    const bigtime_t end = system_time()+2000000;
    while (regs[3] & 1) {
        if (system_time() > end)
            return false;
        snooze(2000);
    }
    memory_read_barrier();
    return true;
}

// The emulated device understands only linear transfers. The guest decodes
// the SDMA words and resolves the addresses, never the QEMU device.
static status_t Run(FullHD& s, pci_module_info* pci, volatile uint64* regs,
    const Root& table, uint64_t root)
{
    constexpr unsigned first = FullHD::kBacking-FullHD::kPages;
    constexpr unsigned last = FullHD::kBacking-1;
    sResult = "edu: table readback failed\n";
    // Read all eight pages through PCI into a separate destination page.
    // Never expose the contents of the page table to user space.
    if (!DMA::Identity(root,sizeof(table),UINT32_MAX,pci->ram_address)
        || !DMA::Identity(s.pages[first],4096,UINT32_MAX,pci->ram_address))
        return B_BAD_DATA;
    for (unsigned i = 0; i < sizeof(table); i += 4096) {
        memset(s.destination,0xa5,4096);
        if (!Transfer(regs,root+i,kBuffer,4096,1)
            || !Transfer(regs,kBuffer,s.pages[first],4096,3)
            || memcmp(s.destination,(const uint8*)&table+i,4096))
            return B_BAD_DATA;
    }
    for (unsigned i = 0; i < s.kFrame; ++i) {
        s.source[i] = uint8_t(i*37+(i>>8));
        s.destination[i] = 0xa5;
    }
    // Last page of the second full-frame packet. Then just the last row
    // of the bottom-right damage rectangle, with a different pixel pattern.
    for (unsigned pass = 0; pass < 2; ++pass) {
        const unsigned bytes = pass ? 64 : 4096;
        if (pass)
            for (auto& byte : s.source)
                byte ^= 255;
        const DMA::Copy copy = pass ? DMA::PageCopy(s,table,s.stream+256+31*7)
            : DMA::PageCopy(s,table,s.stream+7,s.kFrame-(1u<<22)-4096);
        sResult = "edu: invalid mapping\n";
        if (copy.bytes != bytes || copy.from != s.pages[first-1]+4096-bytes
            || copy.to != s.pages[last]+4096-bytes
            || !DMA::Identity(copy.from,copy.bytes,UINT32_MAX,pci->ram_address)
            || !DMA::Identity(copy.to,copy.bytes,UINT32_MAX,pci->ram_address))
            return B_BAD_DATA;
        sResult = "edu: transfer timeout\n";
        if (!Transfer(regs,copy.from,kBuffer,copy.bytes,1)
            || !Transfer(regs,kBuffer,copy.to,copy.bytes,3))
            return B_TIMED_OUT;
        sResult = "edu: pixel mismatch\n";
        for (unsigned i = 0; i < s.kFrame; ++i) {
            const uint8_t pattern = uint8_t(i*37+(i>>8));
            const uint8_t expected = i < s.kFrame-4096 ? 0xa5
                : pattern ^ (pass && i >= s.kFrame-64 ? 255 : 0);
            if (s.source[i] != (pattern ^ (pass ? 255 : 0)) || s.destination[i] != expected)
                return B_BAD_DATA;
        }
    }
    return B_OK;
}

static status_t Test(pci_module_info* pci, const pci_info& p)
{
    const Region bar = Memory(p.u.h0,0);
    if (bar.bytes != 0x100000 || p.u.h0.base_register_flags[0] != 0)
        return B_BAD_DATA;
    sResult = "edu: BAR mapping failed\n";
    void* page = nullptr;
    area_id area = map_physical_memory("QEMU EDU",bar.start,4096,B_ANY_KERNEL_ADDRESS,
        B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA | B_UNCACHED_MEMORY,&page);
    if (area < B_OK)
        return area;
    auto command = [&]() {
        return pci->read_pci_config(p.bus,p.device,p.function,PCI_command,2);
    };
    auto set = [&](uint32 value) {
        pci->write_pci_config(p.bus,p.device,p.function,PCI_command,2,value);
        return command() == value;
    };
    const uint32 old = command();
    status_t status = B_BAD_DATA;
    sResult = "edu: identification failed\n";
    if (old < 0xffff && set(old | PCI_command_memory)
        && *(volatile uint32*)page == 0x010000ed) {
        MemoryCheck result{};
        sResult = "edu: pinned frame failed\n";
        status = WithFrame<FullHD>(FullHD::kBase,B_32_BIT_FULL_LOCK,result,[&](FullHD& s) {
            sResult = "edu: contiguous table failed\n";
            return WithTable(s,pci,[&](const Root& table, uint64_t root) -> status_t {
                auto* regs = (volatile uint64*)((uint8*)page+0x80);
                if (regs[3] & 1 || !set(old | PCI_command_memory | PCI_command_master))
                    return B_BUSY;
                status_t rc = Run(s,pci,regs,table,root);
                // Stop bus mastering before releasing the pinned pages.
                if (!set((old | PCI_command_memory) & ~PCI_command_master))
                    return B_ERROR;
                return rc;
            }, B_32_BIT_CONTIGUOUS);
        });
    }
    if (old < 0xffff && !set(status == B_OK ? old : old & ~PCI_command_master))
        status = B_ERROR;
    delete_area(area);
    return status;
}

extern "C" status_t init_hardware() { return B_OK; }
extern "C" status_t init_driver()
{
    pci_module_info* pci = nullptr;
    status_t status = get_module(B_PCI_MODULE_NAME,(module_info**)&pci);
    if (status != B_OK)
        return status;
    pci_info p;
    for (long i = 0; pci->get_nth_pci_info(i,&p) == B_OK; ++i) {
        if (p.vendor_id != 0x1234 || p.device_id != 0x11e8 || p.class_base != 0 || p.class_sub != 0xff
            || p.header_type != 0)
            continue;
        sResult = "edu: busy\n";
        if (pci->reserve_device(p.bus,p.device,p.function,sDevices[0],nullptr) == B_OK) {
            if (Test(pci,p) == B_OK)
                sResult = "edu dma table=32768 bytes=4096 partial=64 transfers=20 pixels=ok\n";
            pci->unreserve_device(p.bus,p.device,p.function,sDevices[0],nullptr);
        }
        break;
    }
    put_module(B_PCI_MODULE_NAME);
    return B_OK;
}
extern "C" void uninit_driver() {}
extern "C" const char** publish_devices() { return sDevices; }
static status_t Open(const char*,uint32,void** cookie) { *cookie = nullptr; return B_OK; }
static status_t Close(void*) { return B_OK; }
static status_t Read(void*,off_t pos,void* dest,size_t* bytes)
{
    size_t length = strlen(sResult);
    if (pos < 0 || size_t(pos) >= length) {
        *bytes = 0;
        return B_OK;
    }
    if (*bytes > length-pos)
        *bytes = length-pos;
    return user_memcpy(dest,sResult+pos,*bytes);
}
static device_hooks sHooks = {Open,Close,Close,nullptr,Read,nullptr};
extern "C" device_hooks* find_device(const char* name)
{
    return strcmp(name,sDevices[0]) == 0 ? &sHooks : nullptr;
}
