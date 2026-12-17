#include "SdmaSubmit.h"
#include <cassert>
#include <cstring>
#include <initializer_list>

using namespace ProBookGPU::SDMA;

int main()
{
    const Surface a{0x101000000ULL,8294400,1920,1080,7680};
    const Surface b{0x204000000ULL,8294400,1920,1080,7680};
    const BlitRect full{0,0,0,0,1920,1080};
    for (unsigned version : {4,7}) {
        Submission s;
        const unsigned step = version == 4 ? 7 : 8;
        assert(s.Add(version,a,b,full));
        assert(s.used == 2*step);
        assert(s.PaddedWords(4) == 16 && s.PaddedWords(256) == 64);
        assert(!s.PaddedWords(0) && !s.PaddedWords(3) && !s.PaddedWords(8192));
        for (unsigned j : {0,1}) {
            auto* w = s.words+j*step;
            assert(w[0] == (version == 4 ? 1 : 0x80001));
            assert(w[1] == (j ? 4100095 : 4194303) && !w[2]);
            assert(w[3] == 0x1000000+j*4194304 && w[4] == 1);
            assert(w[5] == 0x4000000+j*4194304 && w[6] == 2);
            if (version == 7)
                assert(!w[7]);
        }
        for (unsigned i = s.used; i < s.PaddedWords(256); ++i)
            assert(s.words[i] == 0);
        Submission corners;
        assert(corners.Add(version,a,b,{0,0,0,0,16,16}));
        assert(corners.Add(version,a,b,{1904,1064,1904,1064,16,16}));
        assert(corners.used == step*32);
        for (unsigned i = 0; i < 32; ++i) {
            const auto* p = corners.words+i*step;
            unsigned off = i < 16 ? i*7680 : 8294400-(32-i)*7680+7616;
            assert(p[1] == 63 && p[3] == 0x1000000+off && p[5] == 0x4000000+off);
        }
        Submission before = corners;
        assert(!corners.Add(version,a,b,{0,0,0,0,16,1080}));
        assert(!corners.Add(version,a,a,full));
        assert(!corners.Add(6,a,b,full));
        assert(before.used == corners.used && !memcmp(before.words,corners.words,sizeof(before.words)));
    }
}
