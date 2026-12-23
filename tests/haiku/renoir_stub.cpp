// Host stand-in for the Haiku kernel interfaces used by native/Renoir.cpp.
// Maps the two MMIO register pages to plain host memory so the discovery and
// ioctl code can run without a real kernel or GPU.
#include <kernel.h>
#include <KernelExport.h>
#include <PCI.h>
#include <boot_item.h>
#include <frame_buffer_console.h>
#include <cstdlib>
#include <cstdarg>
#include <cstring>
#include <cstdio>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <vector>

static int gModeValue = -1;
static int gMode() { if (gModeValue < 0) { const char* e = getenv("RENOIR_MODE"); gModeValue = e ? atoi(e) : 0; } return gModeValue; }
// RENOIR_MODE: 0 normal device, 1 no device, 2 no boot item, 3 QEMU VGA,
// 4 module load failure, 5 bad PCI command, 6 create_area failure.

// Build a synthetic but valid Renoir firmware image for ParseFirmware so the
// driver's CheckImage path can be exercised without the real files.
static std::vector<uint8_t> make_firmware(bool sdma)
{
    const size_t size = 256 + (sdma ? 17152 : 406976);
    std::vector<uint8_t> d(size, 0);
    auto w = [&](size_t off, uint32_t v) {
        d[off] = v & 0xff; d[off+1] = (v>>8)&0xff; d[off+2] = (v>>16)&0xff; d[off+3] = (v>>24)&0xff;
    };
    const uint32_t header = sdma ? 48 : 32;
    w(0, uint32_t(size)); w(4, header); w(8, 1); w(12, sdma ? 0x10004u : 0x20002u);
    w(16, sdma ? 0x28u : 0x08118012u);
    w(20, uint32_t(size - 256)); w(24, 256);
    if (sdma) { w(40, 1); w(44, 1); }
    // Fixed CRC target required by ParseFirmware; the last four payload bytes
    // are chosen to make the CRC cover the payload to that value.
    const uint32_t target = sdma ? 0xf76abab2u : 0xcb323368u;
    w(28, target);
    static const uint8_t sdmaTail[4] = {0x64, 0xba, 0xfb, 0xaf};
    static const uint8_t vcnTail[4] = {0x3a, 0xe0, 0xa1, 0x72};
    const uint8_t* tail = sdma ? sdmaTail : vcnTail;
    memcpy(d.data() + size - 4, tail, 4);
    return d;
}
static std::vector<uint8_t> gSdmaFw = make_firmware(true);
static std::vector<uint8_t> gVcnFw = make_firmware(false);
static off_t gFwPos[2] = {0, 0};
static int gFwFd[2] = {0, 0};

static pci_info gInfo;
static pci_module_info gPci;
static frame_buffer_boot_info gBoot;
static int gNthCalls = 0;
static uint64_t gPhysNext = 0x2000000000ULL;
static uint8_t* gSizePage = nullptr;
static uint8_t* gHubPage = nullptr;

static void setup_device()
{
    memset(&gInfo, 0, sizeof(gInfo));
    if (gMode() == 3) {
        gInfo.vendor_id = 0x1234;
        gInfo.device_id = 0x1111;
    } else {
        gInfo.vendor_id = 0x1002;
        gInfo.device_id = 0x1636;
    }
    gInfo.revision = 0xc6;
    gInfo.class_base = 3;
    gInfo.class_sub = 0;
    gInfo.header_type = 0x80;
    gInfo.u.h0.subsystem_vendor_id = 0x103c;
    gInfo.u.h0.subsystem_id = 0x8735;
    gInfo.u.h0.base_registers[0] = 0;
    gInfo.u.h0.base_registers[1] = 2;
    gInfo.u.h0.base_register_sizes[0] = 0x10000000;
    gInfo.u.h0.base_register_sizes[1] = 0;
    gInfo.u.h0.base_register_flags[0] = 0x0c;
    gInfo.u.h0.base_registers[5] = 0xf0000000;
    gInfo.u.h0.base_register_sizes[5] = 0x80000;
    gInfo.u.h0.base_register_flags[5] = 0;
    if (gMode() == 3) {
        // QEMU standard VGA: register page in BAR2, 16 MiB aperture in BAR0.
        gInfo.u.h0.base_registers[2] = 0xfe000000;
        gInfo.u.h0.base_register_sizes[2] = 4096;
        gInfo.u.h0.base_register_flags[2] = 0;
    }
    gInfo.bus = 1; gInfo.device = 0; gInfo.function = 0;
    gBoot.physical_frame_buffer = 0x200100000ULL;
    gBoot.width = 1920; gBoot.height = 1080; gBoot.depth = 32; gBoot.bytes_per_row = 7680;
}

static long nth(long index, pci_info* info)
{
    ++gNthCalls;
    if (gMode() == 1 || index != 0) return B_DEVICE_NOT_FOUND;
    *info = gInfo;
    return B_OK;
}
static uint32_t read_config(uint8_t, uint8_t, uint8_t, uint16_t offset, uint8_t)
{
    if (gMode() == 4) return 0;
    if (offset == PCI_command) return 6;
    return 0;
}
static phys_addr_t ram_address(phys_addr_t a) { return a; }
static status_t module_load(const char* name, module_info** out)
{
    if (gMode() == 4) return B_ERROR;
    if (strcmp(name, B_PCI_MODULE_NAME) != 0) return B_BAD_VALUE;
    gPci.get_nth_pci_info = nth;
    gPci.read_pci_config = read_config;
    gPci.ram_address = ram_address;
    *out = reinterpret_cast<module_info*>(&gPci);
    return B_OK;
}
status_t get_module(const char* name, module_info** out) { return module_load(name, out); }
status_t put_module(const char*) { return B_OK; }

void* get_boot_item(const char* id, size_t* size)
{
    if (gMode() == 2) { if (size) *size = 0; return nullptr; }
    if (strcmp(id, FRAME_BUFFER_BOOT_INFO) != 0) return nullptr;
    if (size) *size = sizeof(gBoot);
    return &gBoot;
}

area_id create_area(const char*, void** start, uint32_t, size_t size, uint32_t, uint32_t)
{
    if (gMode() == 6) return B_NO_MEMORY;
    const size_t rounded = (size + 4095) & ~size_t(4095);
    void* p = nullptr;
    if (posix_memalign(&p, 4096, rounded ? rounded : 4096) != 0) return B_NO_MEMORY;
    memset(p, 0, rounded);
    *start = p;
    return 1; // any positive id
}
status_t delete_area(area_id)
{
    // We cannot free because the pointer was not returned to us by id; the test
    // keeps allocations alive. Fine for a short-lived stub process.
    return B_OK;
}

// Simulate "physical memory" as a monotonically increasing address within the
// GART 48-bit limit, page-aligned.
static uint64_t next_physical(size_t bytes)
{
    uint64_t p = gPhysNext;
    gPhysNext += (bytes + 4095) & ~size_t(4095);
    return p;
}
status_t get_memory_map_etc(int32_t, const void* address, size_t numBytes,
    physical_entry* table, uint32_t* numEntries)
{
    (void)address;
    if (numBytes == 0) return B_BAD_VALUE;
    const size_t pages = (numBytes + 4095) / 4096;
    // A single contiguous range works for the staging frame: GART::Expand
    // expands it into pages.
    table[0].address = next_physical(numBytes);
    table[0].size = pages * 4096;
    *numEntries = 1;
    return B_OK;
}

area_id map_physical_memory(const char*, phys_addr_t physical, size_t size,
    uint32_t, uint32_t, void** mapped)
{
    (void)size;
    if (gSizePage == nullptr) gSizePage = static_cast<uint8_t*>(calloc(1, 4096));
    if (gHubPage == nullptr) gHubPage = static_cast<uint8_t*>(calloc(1, 4096));
    // The two pages the driver maps: size register and MMHUB layout registers.
    const uint64_t sizeRegPage = (gMode() == 3) ? 0xfe000000ULL : 0xf0003000ULL;
    const uint64_t hubPage = 0xf006a000ULL;
    if (physical == sizeRegPage) {
        // RCC_CONFIG_MEMSIZE / DISPI: 512 MiB for AMD (dword), 256 MiB QEMU (word).
        if (gMode() == 3) *reinterpret_cast<uint16_t*>(gSizePage + 0x514) = 256;
        else *reinterpret_cast<uint32_t*>(gSizePage + 0x78c) = 512;
        *mapped = gSizePage;
        return 1;
    }
    if (physical == hubPage) {
        *reinterpret_cast<uint32_t*>(gHubPage + 0xb0) = 224;      // first
        *reinterpret_cast<uint32_t*>(gHubPage + 0xb4) = 255;      // last
        *mapped = gHubPage;
        return 1;
    }
    // Unknown page: return a zeroed page.
    *mapped = gHubPage;
    return 1;
}

int32_t atomic_test_and_set(int32_t* p, int32_t val, int32_t expect)
{
    int32_t old = *p;
    if (old == expect) *p = val;
    return old;
}
void atomic_set(int32_t* p, int32_t val) { *p = val; }

static bigtime_t gNow = 0;
bigtime_t system_time(void) { return gNow; }
void snooze(bigtime_t us) { gNow += us; }
status_t snooze_until(bigtime_t when, int32_t) { gNow = when; return B_OK; }
status_t user_memcpy(void* dest, const void* src, size_t size) { memcpy(dest, src, size); return B_OK; }
status_t get_system_info(system_info*) { return B_OK; }
status_t get_cpu_info(uint32_t, int32_t, cpu_info*) { return B_OK; }
status_t get_next_team_info(int32_t*, team_info*) { return B_BAD_VALUE; }

__attribute__((constructor)) static void init()
{
    setup_device();
}

extern "C" {
static int (*real_open)(const char*, int, ...) = nullptr;
int open(const char* path, int flags, ...) {
    if (!real_open)
        real_open = reinterpret_cast<int(*)(const char*,int,...)>(dlsym(RTLD_NEXT, "open"));
    va_list ap; va_start(ap, flags); int mode = 0666;
    if (flags & 0x40) mode = va_arg(ap, int);
    va_end(ap);
    if (!strcmp(path, "/boot/system/data/firmware/probook_gpu/renoir_sdma.bin")) {
        gFwFd[0] = 70; gFwPos[0] = 0; return (gMode() & 0x10) ? -1 : 70;
    }
    if (!strcmp(path, "/boot/system/data/firmware/probook_gpu/renoir_vcn.bin")) {
        gFwFd[1] = 71; gFwPos[1] = 0; return (gMode() & 0x20) ? -1 : 71;
    }
    return real_open(path, flags, mode);
}
static off_t (*real_lseek)(int, off_t, int) = nullptr;
off_t lseek(int fd, off_t off, int whence) {
    if (fd == 70 || fd == 71) {
        const int i = fd - 70;
        const off_t len = off_t(i ? gVcnFw.size() : gSdmaFw.size());
        if (whence == 0) gFwPos[i] = off;
        else if (whence == 2) gFwPos[i] = len + off;
        else gFwPos[i] += off;
        return gFwPos[i];
    }
    if (!real_lseek) real_lseek = reinterpret_cast<off_t(*)(int,off_t,int)>(dlsym(RTLD_NEXT, "lseek"));
    return real_lseek(fd, off, whence);
}
static ssize_t (*real_read)(int, void*, size_t) = nullptr;
ssize_t read(int fd, void* buf, size_t n) {
    if (fd == 70 || fd == 71) {
        const int i = fd - 70;
        const auto& fw = i ? gVcnFw : gSdmaFw;
        if (gFwPos[i] >= off_t(fw.size())) return 0;
        size_t avail = fw.size() - size_t(gFwPos[i]);
        size_t k = n < avail ? n : avail;
        memcpy(buf, fw.data() + gFwPos[i], k);
        gFwPos[i] += off_t(k);
        if (gMode() & 0x40) return -1; // simulated read failure
        return ssize_t(k);
    }
    if (!real_read) real_read = reinterpret_cast<ssize_t(*)(int,void*,size_t)>(dlsym(RTLD_NEXT, "read"));
    return real_read(fd, buf, n);
}
static int (*real_close)(int) = nullptr;
int close(int fd) {
    if (fd == 70 || fd == 71) return 0;
    if (!real_close) real_close = reinterpret_cast<int(*)(int)>(dlsym(RTLD_NEXT, "close"));
    return real_close(fd);
}
}
