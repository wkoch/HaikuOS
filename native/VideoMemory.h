#ifndef PROBOOK_VIDEO_MEMORY_H
#define PROBOOK_VIDEO_MEMORY_H

#include "Renoir.h"

namespace ProBookGPU {

// The only two permitted register reads. Byte offsets are relative to the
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
