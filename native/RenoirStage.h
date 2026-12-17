#ifndef PROBOOK_RENOIR_STAGE_H
#define PROBOOK_RENOIR_STAGE_H

#include "RenoirGart.h"
#include "SdmaRing.h"
#include "Renoir.h"
#include <stddef.h>

namespace ProBookGPU {

// A fixed kernel-owned preparation job. The synthetic aperture is not the
// boot framebuffer, a PCI BAR or an address assigned by the GPU.
template<uint32_t Width, uint32_t Height, uint32_t TablePages>
struct FrameStage {
    static constexpr uint32_t kWidth = Width, kHeight = Height;
    static constexpr uint32_t kStride = Width*4;
    static constexpr uint32_t kFrame = kStride*Height;
    static_assert(Width >= 16 && Height >= 16 && kFrame % GART::kPage == 0,
        "requires page-aligned surfaces");
    static constexpr uint64_t kBase = 1ULL << 32;
    static constexpr uint32_t kPages = kFrame/GART::kPage;
    static constexpr uint64_t kPage = GART::kPage;
    static constexpr uint32_t kMapped = 2+2*kPages;
    static constexpr uint32_t kBacking = TablePages+kMapped;
    static_assert(6+2*kPages < GART::FlatTable<TablePages>::kCount, "guard pages");
    static constexpr uint64_t kWindow = GART::FlatTable<TablePages>::kCount*kPage;
    static_assert(!(kWindow & (kWindow-1)), "power of two window");
    GART::FlatTable<TablePages> table;
    uint32_t stream[1024];
    uint32_t completion[1024];
    uint8_t source[kPages*kPage];
    uint8_t destination[kPages*kPage];
    // Neither the encoder nor the scratch map can be reached from a PTE.
    const uint64_t base, ring, fenceSlot, sourceVA, targetVA;
    SDMA::Ring<1024> encoder;
    uint64_t pages[kBacking];

    explicit FrameStage(uint64_t start = kBase)
        : table{}, completion{}, base(start), ring(start+kPage),
          fenceSlot(start+3*kPage), sourceVA(start+5*kPage),
          targetVA(sourceVA+(kPages+1)*kPage), encoder(ring, fenceSlot) {}


    template<class Entry>
    bool Prepare(const Entry* ranges, size_t count, MemoryCheck& result)
    {
        result = {};

        if ((base & (kWindow-1)) || base >= GART::kLimit
            || GART::kLimit-base < kWindow
            || !GART::Expand(ranges, count, pages, kBacking))
            return false;
        const uint64_t* data = pages + TablePages;
        if (!table.Bind(1, data, 1, false)
            || !table.Bind(3, data+1, 1, true)
            || !table.Bind(5, data+2, kPages, false)
            || !table.Bind(6+kPages, data+2+kPages, kPages, true))
            return false;

        const SDMA::Surface src{sourceVA, kFrame, Width, Height, kStride};
        const SDMA::Surface dst{targetVA, kFrame, Width, Height, kStride};
        const auto ticket = encoder.Copy(src, 0, 0, dst, 0, 0, Width, Height);
        if (!ticket || encoder.WriteBytes() != 1024 || completion[0])
            return false;
        for (uint32_t i = 0; i < encoder.WriteBytes()/4; ++i)
            stream[i] = encoder.Word(i);
        uint32_t used = 0;
        for (uint32_t offset = 0; offset < kFrame;) {
            const uint32_t left = kFrame-offset;
            const uint32_t length = left > (1u<<22) ? (1u<<22) : left;
            const uint32_t* packet = stream+used;
            if (used > 245 || packet[0] != 1 || packet[1] != length-1 || packet[2]
                || (packet[3] | (uint64_t(packet[4]) << 32)) != sourceVA+offset
                || (packet[5] | (uint64_t(packet[6]) << 32)) != targetVA+offset)
                return false;
            offset += length;
            used += 7;
        }
        if (stream[used] != 5 || stream[used+3] != ticket
            || (stream[used+1] | (uint64_t(stream[used+2]) << 32)) != fenceSlot
            || table.Translate(ring-base, false) != data[0]
            || table.Translate(fenceSlot-base, true) != data[1])
            return false;
        for (uint32_t i = 0; i < kPages; ++i) {
            const uint64_t offset = i*kPage;
            if (table.Translate(sourceVA-base+offset, false) != data[2+i]
                || table.Translate(sourceVA-base+offset, true)
                || table.Translate(targetVA-base+offset, true) != data[2+kPages+i])
                return false;
        }
        // Two disjoint 16x16 changes, with one fence for the entire update.
        const SDMA::BlitRect changes[] = {{0,0,0,0,16,16}, {Width-16,Height-16,Width-16,Height-16,16,16}};
        const auto next = encoder.Batch(src, dst, changes, 2);
        if (next != ticket+1 || encoder.WriteBytes() != 2048)
            return false;
        for (uint32_t i = 256; i < 512; ++i)
            stream[i] = encoder.Word(i);
        for (uint32_t i = 0; i < 32; ++i) {
            const uint32_t* packet = stream+256+7*i;
            const uint32_t offset = i < 16 ? i*kStride
                : (Height-32+i)*kStride+(Width-16)*4;
            if (packet[0] != 1 || packet[1] != 63 || packet[2]
                || (packet[3] | (uint64_t(packet[4]) << 32)) != sourceVA+offset
                || (packet[5] | (uint64_t(packet[6]) << 32)) != targetVA+offset)
                return false;
        }
        if (stream[480] != 5 || stream[481] != uint32_t(fenceSlot)
            || stream[482] != uint32_t(fenceSlot >> 32) || stream[483] != next)
            return false;
        result = {kMapped, uint32_t(count), uint32_t(encoder.WriteBytes()), sizeof(source)+2048};
        return true;
    }
};
using Stage = FrameStage<128,128,1>;
using FullHD = FrameStage<1920,1080,8>;
static_assert(offsetof(FullHD, stream) == 8*GART::kPage
    && offsetof(FullHD, completion) == 9*GART::kPage
    && offsetof(FullHD, source) == 10*GART::kPage
    && offsetof(FullHD, destination) == (10+FullHD::kPages)*GART::kPage
    && offsetof(FullHD, base) == FullHD::kBacking*GART::kPage, "unexpected full HD layout");
static_assert(offsetof(Stage, stream) == Stage::kPage
    && offsetof(Stage, completion) == 2*Stage::kPage
    && offsetof(Stage, source) == 3*Stage::kPage
    && offsetof(Stage, destination) == (3+Stage::kPages)*Stage::kPage
    && offsetof(Stage, base) == Stage::kBacking*Stage::kPage, "unexpected page layout");
}
#endif
