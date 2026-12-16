#ifndef PROBOOK_RENOIR_STAGE_H
#define PROBOOK_RENOIR_STAGE_H

#include "RenoirGart.h"
#include "SdmaRing.h"
#include "Renoir.h"
#include <stddef.h>

namespace ProBookGPU {

// A fixed kernel-owned preparation job. The synthetic aperture is not the
// boot framebuffer, a PCI BAR or an address assigned by the GPU.
struct Stage {
    static constexpr uint64_t kBase = 1ULL << 32;
    static constexpr uint32_t kPages = 16;
    static constexpr uint64_t kPage = GART::kPage;
    static constexpr uint64_t kRing = kBase + kPage;
    static constexpr uint64_t kFence = kBase + 3*kPage;
    static constexpr uint64_t kSrc = kBase + 5*kPage;
    static constexpr uint64_t kDst = kSrc + (kPages+1)*kPage;
    static constexpr uint32_t kMapped = 2+2*kPages;
    static constexpr uint32_t kBacking = 1+kMapped;
    // The first page and the CPU-side encoder remain outside the GART.
    GART::Table table;
    uint32_t stream[1024];
    uint32_t completion[1024];
    uint8_t source[kPages*kPage];
    uint8_t destination[kPages*kPage];
    SDMA::Ring<1024> encoder{kRing, kFence};

    template<class Entry>
    bool Prepare(const Entry* ranges, size_t count, MemoryCheck& result)
    {
        result = {};
        uint64_t pages[kBacking];
        if (!GART::Expand(ranges, count, pages, kBacking)
            || !table.Bind((kRing-kBase)/kPage, pages+1, 1, false)
            || !table.Bind((kFence-kBase)/kPage, pages+2, 1, true)
            || !table.Bind((kSrc-kBase)/kPage, pages+3, kPages, false)
            || !table.Bind((kDst-kBase)/kPage, pages+3+kPages, kPages, true))
            return false;

        const SDMA::Surface src{kSrc, sizeof(source), 128, 128, 512};
        const SDMA::Surface dst{kDst, sizeof(destination), 128, 128, 512};
        const auto ticket = encoder.Copy(src, 0, 0, dst, 0, 0, 128, 128);
        if (!ticket || encoder.WriteBytes() != 1024 || completion[0])
            return false;
        for (uint32_t i = 0; i < encoder.WriteBytes()/4; ++i)
            stream[i] = encoder.Word(i);
        if (stream[0] != 1 || stream[1] != sizeof(source)-1 || stream[2]
            || stream[7] != 5 || stream[10] != ticket)
            return false;
        const uint64_t from = stream[3] | (uint64_t(stream[4]) << 32);
        const uint64_t to = stream[5] | (uint64_t(stream[6]) << 32);
        const uint64_t fence = stream[8] | (uint64_t(stream[9]) << 32);
        if (from != kSrc || to != kDst || fence != kFence
            || table.Translate(kRing-kBase, false) != pages[1]
            || table.Translate(fence-kBase, true) != pages[2])
            return false;
        for (uint32_t i = 0; i < kPages; ++i) {
            const uint64_t offset = i*kPage;
            if (table.Translate(from-kBase+offset, false) != pages[3+i]
                || table.Translate(from-kBase+offset, true)
                || table.Translate(to-kBase+offset, true) != pages[3+kPages+i])
                return false;
        }
        // Two disjoint 16x16 changes, with one fence for the entire update.
        const SDMA::BlitRect changes[] = {{0,0,0,0,16,16}, {112,112,112,112,16,16}};
        const auto next = encoder.Batch(src, dst, changes, 2);
        if (next != ticket+1 || encoder.WriteBytes() != 2048)
            return false;
        for (uint32_t i = 256; i < 512; ++i)
            stream[i] = encoder.Word(i);
        for (uint32_t i = 0; i < 32; ++i) {
            const uint32_t* packet = stream+256+7*i;
            const uint32_t offset = i < 16 ? i*512 : (i+96)*512+112*4;
            if (packet[0] != 1 || packet[1] != 63 || packet[2]
                || (packet[3] | (uint64_t(packet[4]) << 32)) != kSrc+offset
                || (packet[5] | (uint64_t(packet[6]) << 32)) != kDst+offset)
                return false;
        }
        if (stream[480] != 5 || stream[481] != uint32_t(kFence)
            || stream[482] != uint32_t(kFence >> 32) || stream[483] != next)
            return false;
        result = {kMapped, uint32_t(count), uint32_t(encoder.WriteBytes()), sizeof(source)+2048};
        return true;
    }
};
static_assert(offsetof(Stage, stream) == Stage::kPage
    && offsetof(Stage, completion) == 2*Stage::kPage
    && offsetof(Stage, source) == 3*Stage::kPage
    && offsetof(Stage, destination) == (3+Stage::kPages)*Stage::kPage
    && offsetof(Stage, encoder) == Stage::kBacking*Stage::kPage, "unexpected page layout");
}
#endif
