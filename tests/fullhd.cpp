// Replay the actual encoded words on the CPU. Decode the PTEs independently
// of FlatTable::Translate, including a physical discontinuity every 4 KiB.
#include "RenoirStage.h"
#include "VideoMemory.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <memory>
#include <vector>

using namespace ProBookGPU;
using namespace ProBookGPU::GART;
constexpr uint64_t top = 0x200000000ULL;

static uint8_t* Resolve(FullHD& s, uint64_t va, bool write)
{
    assert(va >= s.base && va-s.base < s.kWindow);
    const uint64_t entry = s.table.entries[(va-s.base)/4096];
    const uint64_t phys = entry & 0xfffffffff000ULL;
    const uint64_t flags = entry ^ phys;
    assert(flags == 0x0600000000000067ULL || (!write && flags == 0x0600000000000027ULL));
    assert(phys <= top && (top-phys)%8192 == 0);
    const uint64_t index = (top-phys)/8192;
    assert(index >= 8 && index < 4060);
    return reinterpret_cast<uint8_t*>(&s)+index*4096+va%4096;
}

static uint64_t Address(const uint32_t* pair)
{
    return pair[0] | (uint64_t(pair[1])<<32);
}

static void Replay(FullHD& s, unsigned batch)
{
    uint32_t words[256];
    memcpy(words, Resolve(s, s.ring+1024*batch, false), sizeof(words));
    unsigned i = 0;
    while (i < 256 && words[i] == 1) {
        assert(i+7 <= 256 && words[i+2] == 0);
        uint32_t left = words[i+1]+1;
        assert(left == (batch ? 64 : (i ? 4100096 : 4194304)));
        uint64_t src = Address(words+i+3), dst = Address(words+i+5);
        while (left) {
            uint32_t n = std::min<uint32_t>(left, 4096-std::max(src%4096,dst%4096));
            memcpy(Resolve(s,dst,true), Resolve(s,src,false), n);
            src += n;
            dst += n;
            left -= n;
        }
        i += 7;
    }
    assert(i == (batch ? 224u : 14u));
    assert(words[i] == 5 && words[i+3] == batch+1 && s.completion[0] == batch);
    memcpy(Resolve(s, Address(words+i+1), true), words+i+3, 4);
    assert(s.completion[0] == batch+1);
    for (i += 4; i < 256; ++i)
        assert(!words[i]);
}

int main()
{
    const auto base = TrialBase({524288,262144}, 256, 287);
    assert(base == 0x120000000ULL);
    auto job = std::make_unique<FullHD>(base);
    auto& s = *job;
    MemoryCheck m{};
    Range one{top, 4060*4096};
    for (uint64_t invalid : {base+4096, kLimit, kLimit-4096})
        assert(!std::make_unique<FullHD>(invalid)->Prepare(&one,1,m));
    assert(std::make_unique<FullHD>(kLimit-s.kWindow)->Prepare(&one,1,m));
    assert(m.physicalRuns == 1);

    std::vector<Range> ranges;
    for (unsigned i = 0; i < 4060; ++i)
        ranges.push_back({top-i*8192,4096});
    for (unsigned i : {0, 7, 8, 520, 2048}) {
        ranges.back() = ranges[i];
        assert(!s.Prepare(ranges.data(),ranges.size(),m));
    }
    ranges.back() = {top-4059*8192,4096};
    assert(s.Prepare(ranges.data(),ranges.size(),m));
    assert(m.mappedPages == 4052 && m.physicalRuns == 4060);
    assert(m.copyBytes == 8296448 && m.commandBytes == 2048);
    for (unsigned i : {0,2,4,2030,4056,4095})
        assert(!s.table.entries[i]);
    for (unsigned i = 0; i < s.kFrame; ++i) {
        s.source[i] = uint8_t(i*37+(i>>12)+(i>>20));
        s.destination[i] = ~s.source[i];
    }
    Replay(s,0);
    assert(memcmp(s.destination,s.source,8294400) == 0);
    for (auto& byte : s.source)
        byte ^= 255;
    Replay(s,1);
    for (unsigned i = 0; i < 8294400; ++i) {
        unsigned x = i%7680/4, y = i/7680;
        bool changed = (x < 16 && y < 16) || (x >= 1904 && y >= 1064);
        assert(s.destination[i] == (s.source[i] ^ (changed ? 0 : 255)));
    }
}
