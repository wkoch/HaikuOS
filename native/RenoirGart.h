#ifndef PROBOOK_RENOIR_GART_H
#define PROBOOK_RENOIR_GART_H

#include <stddef.h>
#include <stdint.h>

namespace ProBookGPU {
namespace GART {

constexpr uint64_t kPage = 4096;
constexpr uint64_t kLimit = 1ULL << 48;
constexpr uint64_t kAddress = kLimit - kPage;
// GFX9 system memory, CPU-cached backing, UC from the GPU, data only.
// The kernel rehearsal uses physical pages as stand-ins for DMA mappings.
constexpr uint64_t kRead = (3ULL << 57) | 0x27; // valid, system, snoop, read
constexpr uint64_t kWrite = 1ULL << 6;

struct Range {
    uint64_t address;
    uint64_t size;
};

// Expand a complete, page-aligned scatter list. Reject aliases including
// those that would expose the page table itself via a second mapping.
template<class Entry>
bool Expand(const Entry* ranges, size_t count, uint64_t* pages, size_t capacity)
{
    if (!ranges || !pages || !count || count > capacity)
        return false;
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint64_t start = ranges[i].address, size = ranges[i].size;
        if (!size || !start || (start | size) % kPage || start >= kLimit
            || size > kLimit-start || size/kPage > capacity-n)
            return false;
        for (size_t j = 0; j < i; ++j) {
            const uint64_t other = ranges[j].address;
            if (start < other+ranges[j].size && other < start+size)
                return false;
        }
        n += size/kPage;
    }
    if (n != capacity)
        return false;
    n = 0;
    for (size_t i = 0; i < count; ++i)
        for (uint64_t offset = 0; offset < ranges[i].size; offset += kPage)
            pages[n++] = ranges[i].address+offset;
    return true;
}

// Flat, CPU-side array of PTEs. The pages of this scratch array need not
// be physically adjacent. It must never be used directly as a hardware root.
template<size_t Pages>
struct FlatTable {
    static_assert(Pages && Pages <= 8, "bounded rehearsal only");
    static constexpr size_t kCount = Pages * kPage / sizeof(uint64_t);
    uint64_t entries[kCount];

    bool Bind(size_t slot, const uint64_t* pages, size_t count, bool writable)
    {
        if (!pages || !count || slot >= kCount || count > kCount-slot)
            return false;
        for (size_t i = 0; i < count; ++i) {
            if (entries[slot+i] || !pages[i] || (pages[i] & ~kAddress))
                return false;
            for (size_t j = 0; j < i; ++j)
                if (pages[i] == pages[j])
                    return false;
            for (uint64_t pte : entries)
                if ((pte & kAddress) == pages[i])
                    return false;
        }
        for (size_t i = 0; i < count; ++i)
            entries[slot+i] = pages[i] | kRead | (writable ? kWrite : 0);
        return true;
    }

    // Resolve one byte relative to the aperture. Never dereference the
    // result as a CPU pointer. A zero result means unmapped or disallowed.
    uint64_t Translate(uint64_t offset, bool write) const
    {
        if (offset >= kCount*kPage)
            return 0;
        const uint64_t pte = entries[offset/kPage];
        const uint64_t flags = pte & ~kAddress;
        if ((flags != kRead && flags != (kRead|kWrite))
            || (write && !(flags & kWrite)) || !(pte & kAddress))
            return 0;
        return (pte & kAddress) + offset%kPage;
    }
};
using Table = FlatTable<1>;
static_assert(sizeof(Table) == kPage, "GART table size");
}
}
#endif
