#include "RenoirFirmware.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

using namespace ProBookGPU;

int main(int argc, char** argv)
{
    assert(argc == 3);
    for (int i = 1; i <= 2; ++i) {
        std::ifstream stream(argv[i], std::ios::binary);
        std::vector<uint8_t> data(std::istreambuf_iterator<char>(stream), {});
        Microcode result{};
        const auto engine = i == 1 ? Engine::Sdma : Engine::Vcn;
        assert(ParseFirmware(engine, data.data(), data.size(), result));
        printf("%s version=0x%08x offset=%u bytes=%u CRC OK\n",
            i == 1 ? "SDMA" : "VCN", result.version, result.offset, result.size);
        assert(!ParseFirmware(i == 1 ? Engine::Vcn : Engine::Sdma, data.data(), data.size(), result));
        assert(!ParseFirmware(engine, nullptr, 0, result));
        assert(!ParseFirmware(engine, data.data(), data.size()-1, result));
        for (size_t byte : {size_t(0), size_t(4), size_t(8), size_t(12), size_t(16), size_t(20), size_t(24),
                            size_t(28), size_t(256), data.size()-1}) {
            data[byte] ^= 0xff;
            assert(!ParseFirmware(engine, data.data(), data.size(), result));
            assert(result.size == 0);
            data[byte] ^= 0xff;
        }
    }
}
