#ifndef PROBOOK_SDMA_RING_H
#define PROBOOK_SDMA_RING_H

#include "Sdma.h"

namespace ProBookGPU {
namespace SDMA {

// Single producer, simulated GPU address space. External pointers are in
// bytes, packet indexes in dwords. The CPU owns the shadow copy below.
// No register access, physical mapping, cache flush or doorbell here.
template<uint32_t Count>
class Ring {
    static constexpr uint32_t kAlign = 256; // dwords, SDMA v4
    static constexpr uint64_t kBytes = uint64_t(Count)*4;
    static constexpr uint64_t kLimit = uint64_t(1) << 48;
    static_assert(Count >= 1024 && !(Count & (Count-1)), "ring must be power of two");
    uint32_t fWords[Count] = {};
    const uint64_t fBase;
    const uint64_t fFence;
    uint64_t fWrite = 0, fRead = 0;
    uint32_t fSent = 0, fDone = 0;

    bool Overlaps(const Surface& s) const
    {
        // Fits validates the surface ends before this calculation.
        return (s.gpu < fBase+kBytes && fBase < s.gpu+s.bytes)
            || (s.gpu < fFence+4 && fFence < s.gpu+s.bytes);
    }

public:
    Ring(uint64_t base, uint64_t fence) : fBase(base), fFence(fence) {}
    Ring(const Ring&) = delete;
    Ring& operator=(const Ring&) = delete;

    uint64_t WriteBytes() const { return fWrite*4; }
    uint32_t Word(uint64_t index) const { return fWords[index & (Count-1)]; }
    bool Complete(uint32_t ticket) const { return ticket && ticket <= fDone; }

    // An advancing read pointer frees command space. Only a fence releases
    // surfaces. A stalled consumer applies backpressure without spinning.
    bool Observe(uint64_t readBytes, uint32_t completed)
    {
        if ((readBytes & 3) || readBytes/4 < fRead || readBytes/4 > fWrite
            || completed < fDone || completed > fSent)
            return false;
        fRead = readBytes/4;
        fDone = completed;
        return true;
    }

    // Return 0 on failure. Do not recycle a 32-bit fence within this ring.
    uint32_t Copy(const Surface& src, uint32_t sx, uint32_t sy,
        const Surface& dst, uint32_t dx, uint32_t dy, uint32_t w, uint32_t h)
    {
        if ((fBase & 4095) || fBase > kLimit-kBytes || (fFence & 3)
            || fFence > kLimit-4 || (fFence >= fBase && fFence < fBase+kBytes)
            || fSent == UINT32_MAX || !src.Fits(sx, sy, w, h)
            || !dst.Fits(dx, dy, w, h) || Overlaps(src) || Overlaps(dst))
            return 0;
        // Leave an empty slot and round down to a complete aligned batch.
        const size_t available = (Count-1-(fWrite-fRead)) / kAlign * kAlign;
        if (available < kAlign || fWrite > UINT64_MAX/4-available)
            return 0;
        const auto put = [this](size_t i, uint32_t word) {
            fWords[(fWrite+i) & (Count-1)] = word;
        };
        size_t n = Detail::Encode(src, sx, sy, dst, dx, dy, w, h, available-4, put);
        if (!n)
            return 0;
        put(n++, 5); // FENCE, 32-bit writeback polled by the consumer
        put(n++, uint32_t(fFence));
        put(n++, uint32_t(fFence >> 32));
        put(n++, ++fSent);
        while (n % kAlign)
            put(n++, 0); // NOP
        fWrite += n;
        return fSent;
    }
};
}
}
#endif
