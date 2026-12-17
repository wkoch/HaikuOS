// Replay the actual encoded words on the CPU. Decode the PTEs independently
// of FlatTable::Translate, including a physical discontinuity every 4 KiB.
#include "RenoirStage.h"
#include "RenoirDma.h"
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

static void DmaTable(FullHD& s)
{
    using Root = decltype(s.table);
    auto root = std::make_unique<Root>();
    auto identity = [](uint64_t n) { return n; };
    constexpr uint64_t physical = kLimit-sizeof(Root);
    static_assert(sizeof(Root) == 32768);
    assert(DMA::Identity(0xfffff000,4096,UINT32_MAX,identity));
    assert(!DMA::Identity(0xfffff000,4097,UINT32_MAX,identity));
    assert(!DMA::Identity(0x100000000ULL,1,UINT32_MAX,identity));
    assert(!DMA::Identity(0x1000,0,UINT32_MAX,identity));
    assert(!DMA::Identity(UINT64_MAX,2,UINT64_MAX,identity));
    for (uint64_t bad : {physical+1,physical+4096,s.pages[0],s.pages[4059]})
        assert(!DMA::BuildTable(s,bad,*root,identity));
    for (uint64_t bad : {physical, physical+32767, s.pages[12], s.pages[4059]+4095})
        assert(!DMA::BuildTable(s,physical,*root,[bad](uint64_t a){ return a == bad ? 0 : a; }));
    for (unsigned slot : {0,1,3,5,511,512,2030,2031,4055,4095}) {
        s.table.entries[slot] ^= kWrite;
        assert(!DMA::BuildTable(s,physical,*root,identity));
        s.table.entries[slot] ^= kWrite;
    }
    assert(DMA::BuildTable(s,physical,*root,identity));
    assert(memcmp(root.get(),&s.table,sizeof(Root)) == 0);
    for (unsigned i = 0; i < 2025; ++i) {
        auto copy = DMA::PageCopy(s,*root,s.stream+(i<1024 ? 0 : 7),(i%1024)*4096);
        assert(copy.from == s.pages[10+i] && copy.to == s.pages[2035+i] && copy.bytes == 4096);
    }
    for (unsigned i = 0; i < 32; ++i) {
        auto copy = DMA::PageCopy(s,*root,s.stream+256+7*i);
        unsigned off = i < 16 ? i*7680 : (1048+i)*7680+7616;
        assert(copy.from == s.pages[10+off/4096]+off%4096);
        assert(copy.to == s.pages[2035+off/4096]+off%4096 && copy.bytes == 64);
    }
    assert(!DMA::PageCopy(s,*root,s.stream,1).bytes);
    assert(!DMA::PageCopy(s,*root,s.stream,4194304).bytes);
    assert(!DMA::PageCopy(s,*root,s.stream+14).bytes); // fence
    for (unsigned i : {0,1,2,3,4,5,6}) {
        uint32_t packet[7];
        memcpy(packet,s.stream,sizeof(packet));
        packet[i] = UINT32_MAX;
        assert(!DMA::PageCopy(s,*root,packet).bytes);
    }
    root->entries[5] |= kWrite;
    assert(!DMA::PageCopy(s,*root,s.stream).bytes);
    root->entries[5] = s.table.entries[5];
    root->entries[2031] = root->entries[3]; // writable, but belongs to the fence
    assert(!DMA::PageCopy(s,*root,s.stream).bytes);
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
    DmaTable(s);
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
