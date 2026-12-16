#include "SdmaRing.h"
#include <cassert>
#include <vector>

using namespace ProBookGPU::SDMA;

constexpr uint64_t base = 0x820000000, fence = base+0x20000;
constexpr uint32_t pitch = 1920*4;
const Surface front{0x300000000, pitch*1080, 1920, 1080, pitch};
const Surface back{0x400000000, pitch*1080, 1920, 1080, pitch};

template<uint32_t count>
static void Decode(const Ring<count>& ring, uint64_t first, uint32_t w, uint32_t h, uint32_t id)
{
    std::vector<uint32_t> stream(7*(h+2));
    auto n = Blit(back, 0, 0, front, 0, 0, w, h, stream.data(), stream.size());
    assert(n);
    uint64_t i = first/4;
    for (size_t j = 0; j < n; ++j)
        assert(ring.Word(i++) == stream[j]);
    assert(ring.Word(i++) == 5);
    assert(ring.Word(i++) == uint32_t(fence));
    assert(ring.Word(i++) == uint32_t(fence>>32));
    assert(ring.Word(i++) == id);
    while (i % 256)
        assert(ring.Word(i++) == 0);
    assert(i*4 == ring.WriteBytes());
}

static void Saturate()
{
    Ring<1024> ring(base, fence);
    auto copy = [&](uint32_t h) { return ring.Copy(back,0,0,front,0,0,128,h); };
    // 36 strided rows + fence fill exactly 256 dwords.
    for (uint32_t i = 1; i <= 3; ++i) {
        assert(copy(36) == i);
        assert(!ring.Complete(i));
        Decode(ring, (i-1)*1024, 128, 36, i);
    }
    std::vector<uint32_t> saved;
    for (unsigned i = 0; i < 1024; ++i)
        saved.push_back(ring.Word(i));
    assert(!ring.Observe(1, 0));
    assert(!ring.Observe(4096, 0));
    assert(!ring.Observe(0, 4));
    for (unsigned i = 0; i < 1000; ++i)
        assert(!copy(1));
    assert(ring.WriteBytes() == 3072);
    assert(ring.Observe(1024, 0) && !ring.Complete(1));
    assert(!copy(37)); // not enough space for two blocks
    for (unsigned i = 0; i < 1024; ++i)
        assert(saved[i] == ring.Word(i));
    assert(ring.Observe(2048, 1) && ring.Complete(1) && !ring.Complete(2));
    assert(!ring.Observe(1024, 1) && !ring.Observe(2048, 0));
    assert(copy(37) == 4); // packet 37 straddles the physical ring end
    Decode(ring, 3072, 128, 37, 4);
    for (unsigned i = 512; i < 768; ++i)
        assert(saved[i] == ring.Word(i)); // unread third batch intact
    assert(ring.Observe(5120, 4) && ring.Complete(4) && !ring.Complete(0));
}

static void Reject()
{
    auto rejected = [](uint64_t address, uint64_t slot) {
        Ring<1024> ring(address, slot);
        assert(!ring.Copy(back,0,0,front,0,0,1,1) && !ring.WriteBytes());
    };
    rejected(base+1, fence);
    rejected(base, fence+1);
    rejected(base, base+4092);
    rejected(base, front.gpu+front.bytes-4);
    rejected(back.gpu, fence);
    rejected(1ULL<<48, fence);
    rejected(base, 1ULL<<48);
    Ring<1024> ring(base, fence);
    assert(!ring.Copy(front,0,0,front,0,0,1,1));
    assert(!ring.Copy(back,1920,0,front,0,0,1,1));
    assert(!ring.Copy(back,0,0,front,0,0,10,1080));
    assert(!ring.WriteBytes());
}

static void Frame()
{
    Ring<1024> ring(base, fence);
    // One malformed last rectangle must not leave any partial packets.
    BlitRect r[] = {{0,0,0,0,1920,1080}, {17,10,1908,1064,16,16}};
    assert(!ring.Batch(back, front, r, 2));
    assert(!ring.Batch(back, front, nullptr, 1));
    assert(!ring.Batch(back, front, r, 0));
    assert(!ring.Batch(back, front, r, SIZE_MAX));
    r[1].dx = 1904;
    r[1].dy = 0;
    r[1].h = 109;
    assert(!ring.Batch(back, front, r, 2)); // exceeds reservation
    for (int i = 0; i < 1024; ++i)
        assert(ring.Word(i) == 0);
    r[1].h = 16;
    for (unsigned i = 1; i <= 512; ++i) {
        auto start = ring.WriteBytes()/4;
        assert(ring.Batch(back, front, r, 2) == i);
        assert(ring.WriteBytes() == start*4+1024);
        assert(ring.Word(start) == 1 && ring.Word(start+7) == 1);
        assert(ring.Word(start+1)+1 + ring.Word(start+8)+1 == pitch*1080);
        for (int j = 0; j < 16; ++j) {
            auto at = start+14+7*j;
            assert(ring.Word(at) == 1 && ring.Word(at+1) == 63);
            assert(ring.Word(at+3) == uint32_t(back.At(17,10+j)));
            assert(ring.Word(at+5) == uint32_t(front.At(1904,j)));
        }
        assert(ring.Word(start+126) == 5 && ring.Word(start+129) == i);
        assert(ring.Observe(ring.WriteBytes(), i));
    }
}

int main()
{
    Frame();
    Saturate();
    Reject();
    Ring<16384> ring(base, fence);
    for (unsigned i = 1; i <= 1024; ++i) {
        // Alternate whole frames and scrolling regions with partial rows.
        const auto begin = ring.WriteBytes();
        uint32_t w = i % 2 ? 1920 : 1337;
        assert(ring.Copy(back,0,0,front,0,0,w,1080) == i);
        Decode(ring, begin, w, 1080, i);
        assert(ring.Observe(ring.WriteBytes(), i) && ring.Complete(i));
    }
}
