#ifndef PROBOOK_RENOIR_H
#define PROBOOK_RENOIR_H

#include <stdint.h>

namespace ProBookGPU {

constexpr uint32_t kSnapshot = 0x50424731;
constexpr uint32_t kMemoryCheck = 0x50424732;
struct MemoryCheck {
    uint32_t mappedPages, physicalRuns, commandBytes, copyBytes;
};
constexpr uint32_t kVideoMemory = 0x50424733;
struct VideoMemory {
    uint32_t capacityKiB, visibleKiB;
};
constexpr uint32_t kFirmwareCheck = 0x50424734;
struct FirmwareCheck {
    uint32_t sdmaVersion, sdmaBytes, vcnVersion, vcnBytes;
};
constexpr uint32_t kFullHD = 0x50424735;
constexpr uint32_t kLayout = 0x50424736;
struct LayoutCheck {
    uint32_t windowMiB, relocated;
};
constexpr uint32_t kDmaCheck = 0x50424737;
struct DmaCheck {
    MemoryCheck frame;
    uint32_t contiguousBytes, identityPages;
};
constexpr const char* kNode = "misc/probook_gpu";

// No physical addresses or mapping handles cross the driver boundary.
struct Snapshot {
    uint32_t vendor, device, revision, memoryEnabled, masterEnabled;
    uint32_t width, height, stride, bootInBar0;
    uint64_t bar0Bytes, bar2Bytes, bar5Bytes;
};

struct Region {
    uint64_t start, bytes;

    bool Contains(uint64_t address, uint64_t length) const
    {
        return bytes && length && address >= start && length <= bytes
            && address - start <= bytes - length;
    }
};

// Haiku's PCI manager already sized the BARs. A 64-bit BAR occupies two
// adjacent entries, including the high halves of both address and size.
template<typename Header>
Region Memory(const Header& h, unsigned index)
{
    for (unsigned i = 0; i < 6;) {
        const unsigned flags = h.base_register_flags[i];
        const bool wide = (flags & 7) == 4;
        if (i == index) {
            if ((flags & 1) || (flags & 6) == 6 || (wide && i == 5))
                return {};
            Region region{h.base_registers[i], h.base_register_sizes[i]};
            if (wide) {
                region.start |= uint64_t(h.base_registers[i+1]) << 32;
                region.bytes |= uint64_t(h.base_register_sizes[i+1]) << 32;
            }
            if (!region.start || !region.bytes || (region.bytes & (region.bytes-1))
                || (region.start & (region.bytes-1)) || region.bytes-1 > UINT64_MAX-region.start)
                return {};
            return region;
        }
        i += wide ? 2 : 1;
    }
    return {};
}

template<typename Info>
bool Supported(const Info& p)
{
    if (p.class_base != 3 || p.class_sub != 0 || (p.header_type & 0x7f) != 0)
        return false;
    const auto& h = p.u.h0;
    return (p.vendor_id == 0x1002 && p.device_id == 0x1636
            && h.subsystem_vendor_id == 0x103c && h.subsystem_id == 0x8735)
        || (p.vendor_id == 0x1234 && p.device_id == 0x1111); // QEMU VGA
}

template<typename Info, typename Boot>
Snapshot Inspect(const Info& p, uint16_t command, const Boot* boot)
{
    Snapshot s{};
    if (!Supported(p))
        return s;
    s.vendor = p.vendor_id;
    s.device = p.device_id;
    s.revision = p.revision;
    if (command != 0xffff) {
        s.memoryEnabled = (command & 2) != 0;
        s.masterEnabled = (command & 4) != 0;
    }
    const auto& h = p.u.h0;
    const Region aperture = Memory(h, 0);
    s.bar0Bytes = aperture.bytes;
    s.bar2Bytes = Memory(h, 2).bytes;
    s.bar5Bytes = Memory(h, 5).bytes;
    if (boot && boot->width > 0 && boot->height > 0 && boot->bytes_per_row > 0
        && boot->depth > 0 && boot->depth <= 32
        && uint64_t(boot->width) * boot->depth <= uint64_t(boot->bytes_per_row) * 8) {
        s.width = boot->width;
        s.height = boot->height;
        s.stride = boot->bytes_per_row;
        s.bootInBar0 = aperture.Contains(boot->physical_frame_buffer, uint64_t(s.stride)*s.height);
    }
    return s;
}
}
#endif
