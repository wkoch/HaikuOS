#ifndef PROBOOK_SDMA_SUBMIT_H
#define PROBOOK_SDMA_SUBMIT_H

#include "Sdma.h"

namespace ProBookGPU {
namespace SDMA {

// Build a libdrm indirect buffer. Only linear, uncompressed BGRA copies.
// The kernel owns synchronization; never include writes to a caller's fence.
struct Submission {
    static constexpr size_t kWords = 1024;
    uint32_t words[kWords] = {};
    size_t used = 0;

    bool Add(unsigned version, const Surface& src, const Surface& dst, BlitRect r)
    {
        if ((version != 4 && version != 7) || used > kWords)
            return false;
        const size_t stride = version == 4 ? 7 : 8;
        const size_t count = Detail::Encode(src,r.sx,r.sy,dst,r.dx,r.dy,r.w,r.h,
            ((kWords-used)/stride)*7, [&](size_t i, uint32_t word) {
                const size_t start = used+i/7*stride;
                // SDMA 7 sets CPV and needs an additional DCC word.
                if (version == 7 && i%7 == 0) {
                    word |= 1u<<19;
                    words[start+7] = 0;
                }
                words[start+i%7] = word;
            });
        used += count/7*stride;
        return count != 0;
    }

    size_t PaddedWords(uint32_t alignment) const
    {
        if (!used || used > kWords || !alignment || (alignment & (alignment-1))
            || alignment > sizeof(words))
            return 0;
        // The zero-initialized tail is SDMA NOP padding.
        size_t step = alignment > 32 ? alignment/4 : 8;
        return (used+step-1)&~(step-1);
    }
};
}
}
#endif
