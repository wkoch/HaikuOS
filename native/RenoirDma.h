#ifndef PROBOOK_RENOIR_DMA_H
#define PROBOOK_RENOIR_DMA_H

#include "RenoirGart.h"

namespace ProBookGPU {
namespace DMA {

// On Haiku x86_64 pci_ram_address maps a PCI memory address back to the
// host. Check that identity addressing round-trips. This does not program
// an IOMMU or grant the real GPU access to RAM.
template<class Reverse>
bool Identity(uint64_t address, uint64_t bytes, uint64_t mask, Reverse reverse)
{
    return address && bytes && address <= mask && bytes-1 <= mask-address
        && reverse(address) == address && reverse(address+bytes-1) == address+bytes-1;
}

// Materialize a separate, physically contiguous flat table. Reconstruct
// every entry from the scatter list, including all invalid guard slots.
template<class Job, class Reverse>
bool BuildTable(const Job& s, uint64_t physical, decltype(Job::table)& out, Reverse reverse)
{
    constexpr uint64_t bytes = sizeof(out);
    if ((physical & (s.kPage-1)) || !Identity(physical,bytes,GART::kLimit-1,reverse))
        return false;
    for (uint64_t page : s.pages) {
        if ((page & ~GART::kAddress) || !Identity(page,s.kPage,GART::kLimit-1,reverse)
            || (page >= physical && page-physical < bytes))
            return false;
    }
    const auto* data = s.pages+s.kBacking-s.kMapped;
    for (size_t i = 0; i < out.kCount; ++i) {
        uint64_t pte = 0;
        if (i == 1)
            pte = data[0] | GART::kRead;
        else if (i == 3)
            pte = data[1] | GART::kRead | GART::kWrite;
        else if (i >= 5 && i < 5+s.kPages)
            pte = data[2+i-5] | GART::kRead;
        else if (i >= 6+s.kPages && i < 6+2*s.kPages)
            pte = data[2+i-6] | GART::kRead | GART::kWrite;
        if (pte != s.table.entries[i])
            return false;
        out.entries[i] = pte;
    }
    return true;
}

// Decode one page of a COPY_LINEAR. No address here can be supplied via
// ioctl. Only the corresponding source and destination pages are eligible.
struct Copy {
    uint64_t from, to;
    uint32_t bytes;
};

template<class Job>
Copy PageCopy(const Job& s, const decltype(Job::table)& table,
    const uint32_t* packet, uint32_t offset = 0)
{
    if (!packet || packet[0] != 1 || packet[1] >= (1u<<22) || packet[2]
        || offset > packet[1] || offset%GART::kPage)
        return {};
    const uint64_t srcVA = packet[3] | (uint64_t(packet[4])<<32);
    const uint64_t dstVA = packet[5] | (uint64_t(packet[6])<<32);
    const uint32_t length = packet[1]+1;
    if (srcVA < s.sourceVA || dstVA < s.targetVA || length > s.kFrame
        || srcVA-s.sourceVA > s.kFrame-length || dstVA-s.targetVA > s.kFrame-length)
        return {};
    const uint64_t from = srcVA+offset, to = dstVA+offset;
    const uint32_t bytes = length-offset > s.kPage ? s.kPage : length-offset;
    if (from%s.kPage > s.kPage-bytes || to%s.kPage > s.kPage-bytes)
        return {};
    const uint64_t src = table.Translate(from-s.base, false);
    const uint64_t dst = table.Translate(to-s.base, true);
    const uint64_t* data = s.pages + s.kBacking-s.kMapped+2;
    if (!src || !dst || table.Translate(from-s.base, true)
        || src != data[(from-s.sourceVA)/s.kPage]+from%s.kPage
        || dst != data[s.kPages+(to-s.targetVA)/s.kPage]+to%s.kPage)
        return {};
    return {src, dst, bytes};
}

}
}
#endif
