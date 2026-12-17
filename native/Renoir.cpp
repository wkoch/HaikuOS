// Read-only discovery. No display takeover, register writes or GPU submissions.
#include <kernel.h>
#include <KernelExport.h>
#include <Drivers.h>
#include <PCI.h>
#include <boot_item.h>
#include <frame_buffer_console.h>
#include <string.h>
#include <new>
#include <fcntl.h>
#include <unistd.h>
#include "RenoirFirmware.h"
#include "RenoirStage.h"
#include "VideoMemory.h"

using namespace ProBookGPU;
int32 api_version = B_CUR_DRIVER_API_VERSION;
static Snapshot sInfo;
static MemoryCheck sMemory;
static VideoMemory sVideo;
static uint64_t sTrialBase;
static int32 sFullState;
static MemoryCheck sFull;
static FirmwareCheck sFirmware;

// The driver only inspects the files shipped in its package. No paths, offsets
// or firmware bytes are accepted via ioctl. Release the scratch mapping even
// when a file is absent, truncated or has a bad checksum.
static Microcode CheckImage(Engine engine, uint8* scratch, size_t capacity)
{
    const bool sdma = engine == Engine::Sdma;
    const size_t bytes = 256 + (sdma ? 17152 : 406976);
    if (bytes > capacity)
        return {};
    int fd = open(sdma ? "/boot/system/data/firmware/probook_gpu/renoir_sdma.bin"
        : "/boot/system/data/firmware/probook_gpu/renoir_vcn.bin", O_RDONLY);
    if (fd < 0)
        return {};
    size_t done = 0;
    if (lseek(fd, 0, SEEK_END) == (off_t)bytes && lseek(fd, 0, SEEK_SET) == 0) {
        while (done < bytes) {
            const ssize_t n = read(fd, scratch+done, bytes-done);
            if (n <= 0)
                break;
            done += n;
        }
    }
    close(fd);
    Microcode image{};
    if (done != bytes || !ParseFirmware(engine, scratch, done, image))
        return {};
    return image;
}

static FirmwareCheck CheckFirmware()
{
    constexpr size_t bytes = (256+406976+B_PAGE_SIZE-1) & ~(size_t(B_PAGE_SIZE)-1);
    void* data = nullptr;
    area_id area = create_area("probook firmware check", &data, B_ANY_KERNEL_ADDRESS,
        bytes, B_NO_LOCK, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
    if (area < B_OK)
        return {};
    const auto sdma = CheckImage(Engine::Sdma, (uint8*)data, bytes);
    const auto vcn = CheckImage(Engine::Vcn, (uint8*)data, bytes);
    delete_area(area);
    return {sdma.version, sdma.size, vcn.version, vcn.size};
}

static VideoMemory ReadVideoSize(const pci_info& info, const Snapshot& s,
    const frame_buffer_boot_info* boot)
{
    const RegisterPage reg = SizeRegister(info, s);
    if (!reg.physical || !boot)
        return {};
    void* page = nullptr;
    area_id area = map_physical_memory("probook video capacity", reg.physical,
        kRegisterPage, B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_UNCACHED_MEMORY, &page);
    if (area < B_OK)
        return {};
    const volatile uint8* p = (const volatile uint8*)page + reg.offset;
    const uint32 value = reg.width == 4
        ? *(const volatile uint32*)p : *(const volatile uint16*)p;
    delete_area(area);
    return Measure(s, boot->physical_frame_buffer-Memory(info.u.h0, 0).start, value);
}

static uint64_t ReadLayout(const pci_info& info, const Snapshot& s)
{
    if (!sVideo.capacityKiB)
        return 0;
    if (s.vendor == 0x1234)
        return kTrialBase; // virtual VGA has no AMD registers
    const RegisterPage reg = HubPage(info, s);
    if (!reg.physical)
        return 0;
    void* page = nullptr;
    area_id area = map_physical_memory("probook mmhub", reg.physical,
        kRegisterPage, B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_UNCACHED_MEMORY, &page);
    if (area < B_OK)
        return 0;
    const volatile uint32* p = (const volatile uint32*)((const uint8*)page + reg.offset);
    const uint32 first = p[0];
    const uint32 last = p[1];
    delete_area(area);
    return TrialBase(sVideo, first, last);
}

// Fixed sizes only. Keep even the worst-case scatter list off the kernel stack.
template<class Job>
static status_t PrepareFrame(uint64_t base, MemoryCheck& result)
{
    static_assert(B_PAGE_SIZE == Job::kPage, "requires 4 KiB pages");
    static_assert(sizeof(Job) % alignof(physical_entry) == 0, "unaligned map");
    constexpr size_t used = sizeof(Job) + Job::kBacking*sizeof(physical_entry);
    constexpr size_t bytes = (used+B_PAGE_SIZE-1) & ~(size_t(B_PAGE_SIZE)-1);
    void* data = nullptr;
    result = {};
    area_id area = create_area("probook gpu staging", &data, B_ANY_KERNEL_ADDRESS,
        bytes, B_FULL_LOCK, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
    if (area < B_OK)
        return area;
    Job* stage = new(data) Job(base);
    physical_entry* ranges = (physical_entry*)((uint8*)data+sizeof(Job));
    uint32 count = Job::kBacking;
    status_t status = get_memory_map_etc(B_CURRENT_TEAM, data, Job::kBacking*Job::kPage,
        ranges, &count);
    if (status == B_OK && (count > Job::kBacking || !stage->Prepare(ranges, count, result)))
        status = B_BAD_DATA;
    stage->~Job();
    delete_area(area);
    return status;
}

// Do not allocate two frames at boot or during automatic report collection.
static status_t FullCheck(void* dest)
{
    static_assert(FullHD::kWindow == kTrialWindow, "window size");
    if (!sTrialBase)
        return B_NOT_SUPPORTED;
    const int32 state = atomic_test_and_set(&sFullState, 1, 0);
    if (state == 1)
        return B_BUSY;
    if (state == 0) {
        status_t status = PrepareFrame<FullHD>(sTrialBase, sFull);
        atomic_set(&sFullState, status == B_OK ? 2 : 0);
        if (status != B_OK)
            return status;
    }
    return user_memcpy(dest, &sFull, sizeof(sFull));
}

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
            sVideo = ReadVideoSize(p, *out, boot);
            sTrialBase = ReadLayout(p, *out);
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
    if (op == kFullHD && size == sizeof(sFull) && IS_USER_ADDRESS(dest))
        return FullCheck(dest);
    if (op == kLayout && size == sizeof(LayoutCheck) && IS_USER_ADDRESS(dest)) {
        LayoutCheck layout{sTrialBase ? 16u : 0u, sTrialBase && sTrialBase != kTrialBase};
        return user_memcpy(dest, &layout, sizeof(layout));
    }
    if (op == kFirmwareCheck && size == sizeof(sFirmware) && IS_USER_ADDRESS(dest))
        return user_memcpy(dest, &sFirmware, size);
    if (op == kVideoMemory && size == sizeof(sVideo) && IS_USER_ADDRESS(dest))
        return user_memcpy(dest, &sVideo, size);
    if (op == kMemoryCheck && size == sizeof(sMemory) && IS_USER_ADDRESS(dest))
        return user_memcpy(dest, &sMemory, size);
    if (op != kSnapshot || size != sizeof(sInfo) || !IS_USER_ADDRESS(dest))
        return B_BAD_VALUE;
    return user_memcpy(dest, &sInfo, size);
}

static status_t Read(void*, off_t, void*, size_t* n) { *n = 0; return B_NOT_ALLOWED; }
static status_t Write(void*, off_t, const void*, size_t* n) { *n = 0; return B_NOT_ALLOWED; }
static device_hooks sHooks = {Open, Close, Close, Control, Read, Write};

extern "C" status_t init_hardware() { return Probe(nullptr); }
extern "C" status_t init_driver()
{
    status_t status = Probe(&sInfo);
    if (status == B_OK) {
        sFirmware = CheckFirmware();
        PrepareFrame<Stage>(sTrialBase ? sTrialBase : Stage::kBase, sMemory);
    }
    return status;
}
extern "C" void uninit_driver() {}
extern "C" const char** publish_devices() { return sDevices; }
extern "C" device_hooks* find_device(const char* name)
{
    return strcmp(name, kNode) == 0 ? &sHooks : nullptr;
}
