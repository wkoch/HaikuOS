#ifndef PROBOOK_SDMA_H
#define PROBOOK_SDMA_H

#include <stddef.h>
#include <stdint.h>

// Offline SDMA v4 command generation. These addresses are GPU virtual
// addresses in a simulated VM, never host pointers, PCI BARs or boot addresses.
// The live kernel driver deliberately has no submission or mapping interface.
namespace ProBookGPU {
namespace SDMA {

struct Surface {
    uint64_t gpu, bytes;
    uint32_t width, height, pitch;

    bool Fits(uint32_t x, uint32_t y, uint32_t w, uint32_t h) const
    {
        const uint64_t limit = uint64_t(1) << 48;
        return (gpu & 3) == 0 && (pitch & 3) == 0 && gpu < limit && bytes <= limit-gpu
            && uint64_t(width)*4 <= pitch && uint64_t(height)*pitch <= bytes
            && w && h && w <= width && x <= width-w && h <= height && y <= height-h;
    }

    uint64_t At(uint32_t x, uint32_t y) const
    {
        return gpu + uint64_t(y)*pitch + uint64_t(x)*4;
    }
};

struct BlitRect {
    uint32_t sx, sy, dx, dy, w, h;
};

namespace Detail {
constexpr uint32_t kMaxBytes = 1 << 22;

// Compute the exact reservation without visiting individual rows.
inline size_t Words(const Surface& src, const Surface& dst, const BlitRect& r, size_t capacity)
{
    if (!src.Fits(r.sx, r.sy, r.w, r.h) || !dst.Fits(r.dx, r.dy, r.w, r.h)
        || (src.gpu < dst.gpu+dst.bytes && dst.gpu < src.gpu+src.bytes))
        return 0;
    const bool contiguous = src.pitch == r.w*4 && dst.pitch == r.w*4;
    const uint64_t length = uint64_t(r.w)*4*(contiguous ? r.h : 1);
    const uint64_t packets = ((length+kMaxBytes-1) / kMaxBytes) * (contiguous ? 1 : r.h);
    return packets <= capacity/7 ? size_t(packets*7) : 0;
}

// All checks precede the first emit so a failed reservation cannot
// partially modify either the linear stream or the circular buffer.
template<class Emit>
inline size_t Encode(const Surface& src, uint32_t sx, uint32_t sy,
    const Surface& dst, uint32_t dx, uint32_t dy, uint32_t w, uint32_t h,
    size_t capacity, Emit emit)
{
    if (!Words(src, dst, {sx, sy, dx, dy, w, h}, capacity))
        return 0;
    const bool contiguous = src.pitch == w*4 && dst.pitch == w*4;
    const uint64_t length = uint64_t(w)*4*(contiguous ? h : 1);
    const uint32_t rows = contiguous ? 1 : h;
    size_t used = 0;
    for (uint32_t row = 0; row < rows; ++row) {
        uint64_t from = src.At(sx, sy+row);
        uint64_t to = dst.At(dx, dy+row);
        for (uint64_t left = length; left;) {
            uint32_t count = left > kMaxBytes ? kMaxBytes : uint32_t(left);
            emit(used++, 1); // COPY, LINEAR, ordinary (non-TMZ) memory
            emit(used++, count-1);
            emit(used++, 0); // little endian
            emit(used++, uint32_t(from));
            emit(used++, uint32_t(from >> 32));
            emit(used++, uint32_t(to));
            emit(used++, uint32_t(to >> 32));
            left -= count;
            from += count;
            to += count;
        }
    }
    return used;
}
}

// Linear BGRA32 blits from a back buffer to a separate front buffer.
// Return the number of dwords written. Invalid jobs leave the stream intact.
inline size_t Blit(const Surface& src, uint32_t sx, uint32_t sy,
    const Surface& dst, uint32_t dx, uint32_t dy, uint32_t w, uint32_t h,
    uint32_t* words, size_t capacity)
{
    if (!words)
        return 0;
    return Detail::Encode(src, sx, sy, dst, dx, dy, w, h, capacity,
        [words](size_t i, uint32_t value) { words[i] = value; });
}
}
}
#endif
