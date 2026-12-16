#include "RenoirStage.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <memory>
#include <vector>

using namespace ProBookGPU;
using namespace ProBookGPU::GART;

static void InvalidRanges()
{
    uint64_t pages[2] = {33, 44};
    Range first{0x1000, kPage};
    assert(!Expand(&first, 1, pages, 2));
    assert(!Expand<Range>(nullptr, 1, pages, 2));
    assert(!Expand(&first, 1, nullptr, 2));
    for (auto bad : {Range{0,kPage}, Range{123,kPage}, Range{0x3000,1},
                     Range{0x2000,0}, Range{kLimit,kPage}, Range{kLimit-kPage,2*kPage},
                     Range{0x1000,kPage}, Range{0x2000,2*kPage}}) {
        Range ranges[] = {first, bad};
        assert(!Expand(ranges, 2, pages, 2));
        assert(pages[0] == 33 && pages[1] == 44);
    }
    Range edge{kLimit-2*kPage,2*kPage};
    assert(Expand(&edge, 1, pages, 2));
    Table table{};
    assert(!table.Bind(511, pages, 2, false));
    assert(!table.Bind(SIZE_MAX, pages, 1, false));
    assert(!table.Bind(0, pages, SIZE_MAX, false));
    assert(table.Bind(510, pages, 2, false));
    assert(table.entries[511] == 0x0600fffffffff027ULL);
    assert(!table.Bind(0, pages, 1, true));
    assert(!table.Translate(512*kPage-1, true));
    assert(table.Translate(512*kPage-1, false) == kLimit-1);
    assert(!table.Translate(512*kPage, false));
    assert(!table.Translate(UINT64_MAX, false));
    pages[0] = 0x1000;
    pages[1] = 0x1000;
    assert(!table.Bind(0, pages, 2, true) && !table.entries[0]);
    pages[1] = 0x2000;
    assert(!table.Bind(509, pages, 2, true) && !table.entries[509]);
    assert(table.Bind(0, pages, 2, true));
    assert(table.entries[1] == 0x0600000000002067ULL);
    table.entries[1] |= 0x10; // unexpected execute bit
    assert(!table.Translate(kPage, true));
}

// Walk the staged packets with an independent fake DMA consumer on the host.
// The kernel builds the same bytes but never runs this consumer.
static void Copy(size_t span)
{
    std::vector<Range> ranges;
    std::vector<uint64_t> pages;
    for (size_t i = 0; i < Stage::kBacking; i += span) {
        size_t count = std::min(span, size_t(Stage::kBacking)-i);
        uint64_t base = 0xa00000000ULL - i*2*kPage;
        ranges.push_back({base, count*kPage});
        for (size_t j = 0; j < count; ++j)
            pages.push_back(base+j*kPage);
    }
    auto stage = std::make_unique<Stage>();
    MemoryCheck check{};
    assert(stage->Prepare(ranges.data(), ranges.size(), check));
    assert(check.mappedPages == 34 && check.physicalRuns == ranges.size());
    assert(check.commandBytes == 2048 && check.copyBytes == 67584);
    auto& s = *stage;
    auto resolve = [&](uint64_t address, bool write) {
        assert(address >= Stage::kBase);
        uint64_t slot = (address-Stage::kBase)/4096;
        assert(slot < 512);
        uint64_t pte = s.table.entries[slot];
        assert((pte & 0x27) == 0x27 && (!write || (pte & 0x40)));
        auto it = std::find(pages.begin()+1, pages.end(), pte & 0xfffffffff000ULL);
        assert(it != pages.end());
        return reinterpret_cast<uint8_t*>(&s) + (it-pages.begin())*4096 + address%4096;
    };
    for (uint64_t slot : {0,2,4,21,38,511})
        assert(!s.table.entries[slot]);
    uint32_t words[256];
    memcpy(words, resolve(Stage::kRing, false), sizeof(words));
    auto addr = [&](int i) { return words[i] | (uint64_t(words[i+1]) << 32); };
    assert(words[0] == 1 && words[1]+1 == sizeof(s.source) && !words[2]);
    for (size_t i = 0; i < sizeof(s.source); ++i)
        s.source[i] = uint8_t(i ^ (i >> 8) ^ 0x55);
    for (size_t i = 0; i < sizeof(s.source); i += 4096)
        memcpy(resolve(addr(5)+i, true), resolve(addr(3)+i, false), 4096);
    assert(!memcmp(s.source, s.destination, sizeof(s.source)));
    assert(!s.encoder.Complete(1) && words[7] == 5);
    memcpy(resolve(addr(8), true), words+10, 4);
    assert(s.encoder.Observe(sizeof(words), s.completion[0]) && s.encoder.Complete(1));
    for (size_t i = 11; i < 256; ++i)
        assert(words[i] == 0);
    // Mutate the whole source. Only the two corner tiles should change.
    memset(s.source, 0xe3, sizeof(s.source));
    memcpy(words, resolve(Stage::kRing+1024, false), sizeof(words));
    for (int i = 0; i < 224; i += 7) {
        assert(words[i] == 1 && words[i+1] == 63 && !words[i+2]);
        memcpy(resolve(addr(i+5), true), resolve(addr(i+3), false), 64);
    }
    for (size_t i = 0; i < sizeof(s.source); ++i) {
        unsigned x = i/4 % 128, y = i/512;
        bool tile = (x < 16 && y < 16) || (x >= 112 && y >= 112);
        assert(s.destination[i] == (tile ? 0xe3 : uint8_t(i ^ (i >> 8) ^ 0x55)));
    }
    assert(words[224] == 5 && words[227] == 2 && !s.encoder.Complete(2));
    memcpy(resolve(addr(225), true), words+227, 4);
    assert(s.encoder.Observe(2048, s.completion[0]) && s.encoder.Complete(2));
    for (size_t i = 228; i < 256; ++i)
        assert(words[i] == 0);
    assert(!s.Prepare(ranges.data(), ranges.size(), check));
    assert(!check.mappedPages && !check.commandBytes);
}

int main()
{
    InvalidRanges();
    for (size_t span = 1; span <= Stage::kBacking; ++span)
        Copy(span);
}
