#include "Sdma.h"
#include <cassert>
#include <cstring>
#include <vector>

using namespace ProBookGPU::SDMA;

static void Check(uint32_t width, uint32_t height, uint32_t pad, uint32_t inset)
{
    uint32_t pitch = width*4 + pad;
    size_t bytes = size_t(pitch)*height;
    const Surface src{0xfff00000, bytes, width, height, pitch};
    const Surface dst{0x800000000, bytes, width, height, pitch};
    std::vector<uint8_t> data(bytes), screen(bytes, 0xcc), expected(screen);
    for (size_t i = 0; i < bytes; ++i)
        data[i] = uint8_t((i*17) ^ (i>>12));
    std::vector<uint32_t> words(7*(height+2), 0);
    const uint32_t w = width-inset, h = height-inset;
    size_t used = Blit(src, inset, 0, dst, 0, inset, w, h, words.data(), words.size());
    assert(used && used % 7 == 0);
    if (!pad && !inset)
        assert(used == 7*((bytes+4194303)/4194304));
    else
        assert(used == h*7);
    // Decode independently and compare the entire allocation, including padding.
    for (size_t i = 0; i < used; i+=7) {
        assert(words[i] == 1 && words[i+1] < 4194304 && words[i+2] == 0);
        size_t n = words[i+1]+1;
        uint64_t a = (uint64_t(words[i+4])<<32 | words[i+3])-src.gpu;
        uint64_t b = (uint64_t(words[i+6])<<32 | words[i+5])-dst.gpu;
        assert(n <= bytes && a <= bytes-n && b <= bytes-n);
        memcpy(screen.data()+b, data.data()+a, n);
    }
    for (size_t i = 0; i < h; ++i)
        memcpy(expected.data()+(i+inset)*pitch, data.data()+i*pitch+4*inset, 4*w);
    assert(screen == expected);
    std::fill(words.begin(), words.end(), 0xabababab);
    assert(!Blit(src,inset,0,dst,0,inset,w,h,words.data(),used-1));
    assert(!Blit(src,0,0,src,0,0,w,h,words.data(),words.size()));
    assert(!Blit(src,0,0,dst,UINT32_MAX,0,w,h,words.data(),words.size()));
    auto malformed = dst;
    malformed.gpu = (uint64_t(1)<<48)-4;
    assert(!Blit(src,0,0,malformed,0,0,w,h,words.data(),words.size()));
    malformed = dst;
    malformed.bytes--;
    assert(!Blit(src,0,0,malformed,0,0,w,h,words.data(),words.size()));
    for (auto word : words)
        assert(word == 0xabababab);
}

int main()
{
    Check(1920,1080,0,0);
    Check(1920,1080,256,17);
    Check(1024,1024,0,0);
    Check(3840,2160,0,0);
    for (uint32_t i = 0; i < 64; ++i)
        Check(63+i,49+i,4*(i%7),i%13);
}
