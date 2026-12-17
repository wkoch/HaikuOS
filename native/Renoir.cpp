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

// Once per driver load, never on an untrusted ioctl size or address.
// No DMA mapping is assumed. Nothing is submitted to the device.
static void CheckMemory()
{
    static_assert(B_PAGE_SIZE == Stage::kPage, "requires 4 KiB pages");
    constexpr size_t bytes = (sizeof(Stage)+B_PAGE_SIZE-1) & ~(size_t(B_PAGE_SIZE)-1);
    void* data = nullptr;
    sMemory = {};
    area_id area = create_area("probook gpu staging", &data, B_ANY_KERNEL_ADDRESS,
        bytes, B_FULL_LOCK, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
    if (area < B_OK)
        return;
    Stage* stage = new(data) Stage{};
    physical_entry ranges[Stage::kBacking];
    uint32 count = Stage::kBacking;
    if (get_memory_map_etc(B_CURRENT_TEAM, data, Stage::kBacking*Stage::kPage,
            ranges, &count) == B_OK && count <= Stage::kBacking)
        stage->Prepare(ranges, count, sMemory);
    stage->~Stage();
    memset(data, 0, bytes);
    delete_area(area);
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
        CheckMemory();
    }
    return status;
}
extern "C" void uninit_driver() {}
extern "C" const char** publish_devices() { return sDevices; }
extern "C" device_hooks* find_device(const char* name)
{
    return strcmp(name, kNode) == 0 ? &sHooks : nullptr;
}
