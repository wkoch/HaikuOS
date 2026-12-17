#ifndef PROBOOK_VIDEO_MEMORY_H
#define PROBOOK_VIDEO_MEMORY_H

#include "Renoir.h"

namespace ProBookGPU {

// Fixed read-only probes. Byte offsets are relative to the
// register BAR, not the framebuffer aperture. There is no caller-supplied
// offset or length in the ioctl interface.
struct RegisterPage {
    uint64_t physical;
    uint32_t offset, width;
};

constexpr uint32_t kRegisterPage = 4096;

template<class Info>
RegisterPage SizeRegister(const Info& info, const Snapshot& boot)
{
    if (!Supported(info) || !boot.memoryEnabled || !boot.bootInBar0
        || info.vendor_id != boot.vendor || info.device_id != boot.device)
        return {};
    const bool amd = info.vendor_id == 0x1002;
    const auto& h = info.u.h0;
    const unsigned index = amd ? 5 : 2;
    const Region regs = Memory(h, index);
    const Region aperture = Memory(h, 0);
    if (!regs.bytes || !aperture.bytes || (h.base_register_flags[index] & 8)
        || regs.bytes < kRegisterPage || (regs.start & (kRegisterPage-1)))
        return {};
    // Renoir NBIF0 segment 2 + RCC_CONFIG_MEMSIZE in dwords.
    // QEMU standard VGA uses a 16-bit flat DISPI register in BAR2.
    const uint32_t offset = amd ? (0xd20 + 0xc3)*4 : 0x500 + 0xa*2;
    const uint32_t page = offset & ~(kRegisterPage-1);
    if (page > regs.bytes-kRegisterPage
        || aperture.Contains(regs.start, 1) || regs.Contains(aperture.start, 1))
        return {};
    return {regs.start + page, offset-page, amd ? 4u : 2u};
}

// MMHUB0 segment 0, MC_VM_FB_LOCATION_BASE and TOP (adjacent dwords).
template<class Info>
RegisterPage HubPage(const Info& info, const Snapshot& boot)
{
    if (info.vendor_id != 0x1002 || !SizeRegister(info, boot).physical)
        return {};
    const Region regs = Memory(info.u.h0, 5);
    constexpr uint32_t offset = (0x1a000 + 0x82c)*4;
    constexpr uint32_t page = offset & ~(kRegisterPage-1);
    static_assert(offset-page+8 <= kRegisterPage, "both registers on one page");
    if (page > regs.bytes-kRegisterPage)
        return {};
    return {regs.start+page, offset-page, 4};
}

// Only for the CPU rehearsal. This is not a reservation in a live GPU VM.
constexpr uint64_t kTrialBase = 1ULL << 32;
constexpr uint64_t kTrialWindow = 1ULL << 24;
inline uint64_t TrialBase(VideoMemory video, uint32_t first, uint32_t last)
{
    const uint64_t size = uint64_t(video.capacityKiB) << 10;
    if (!size || size > (16ULL<<30) || first > last || last > 0xffffff
        || last-first != (size-1)/kTrialWindow)
        return 0;
    const uint64_t block = kTrialBase/kTrialWindow;
    return first <= block && block <= last ? (uint64_t(last)+1)*kTrialWindow : kTrialBase;
}

inline VideoMemory Measure(const Snapshot& boot, uint64_t bootOffset, uint32_t raw)
{
    if (!boot.memoryEnabled || !boot.bootInBar0 || !boot.height || !boot.stride
        || !raw || raw == UINT32_MAX)
        return {};
    uint64_t capacity;
    if (boot.vendor == 0x1002 && boot.device == 0x1636)
        capacity = uint64_t(raw) << 20;
    else if (boot.vendor == 0x1234 && boot.device == 0x1111 && raw < 0xffff)
        capacity = uint64_t(raw) << 16;
    else
        return {};
    // Reject implausible results. A PCI aperture can be smaller than VRAM.
    const uint64_t frame = uint64_t(boot.height)*boot.stride;
    const uint64_t visible = capacity < boot.bar0Bytes ? capacity : boot.bar0Bytes;
    if (capacity > (16ULL << 30) || !Region{0, visible}.Contains(bootOffset, frame))
        return {};
    return {uint32_t(capacity >> 10), uint32_t(visible >> 10)};
}
}
#endif
