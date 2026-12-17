#ifndef PROBOOK_RENOIR_FIRMWARE_H
#define PROBOOK_RENOIR_FIRMWARE_H

#include <stdint.h>
#include <stddef.h>

namespace ProBookGPU {

enum class Engine { Sdma, Vcn };

struct Microcode {
    uint32_t version;
    uint32_t offset;
    uint32_t size;
};

inline uint32_t Little32(const uint8_t* p)
{
    return p[0] | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// Only for the two pinned Renoir images. No device access or firmware upload.
inline bool ParseFirmware(Engine engine, const uint8_t* data, size_t size, Microcode& result)
{
    result = {};
    const bool sdma = engine == Engine::Sdma;
    const uint32_t header = sdma ? 48 : 32;
    if ((!sdma && engine != Engine::Vcn) || !data || size < header || size != Little32(data) || Little32(data+4) != header
        || Little32(data+8) != 1 || Little32(data+12) != (sdma ? 0x10004u : 0x20002u))
        return false;
    if (Little32(data+16) != (sdma ? 0x28u : 0x08118012u)
        || Little32(data+28) != (sdma ? 0xf76abab2u : 0xcb323368u))
        return false;
    const uint32_t length = Little32(data+20);
    const uint32_t offset = Little32(data+24);
    if (!length || length % 4 || offset != 256 || offset > size || length != size-offset)
        return false;
    if (sdma) {
        const uint32_t jump = Little32(data+40);
        const uint32_t words = Little32(data+44);
        if (jump > length/4 || words > length/4 - jump)
            return false;
    }
    // SDMA's CRC covers the extended header too, VCN's covers only the payload.
    uint32_t crc = UINT32_MAX;
    for (size_t i = sdma ? 32 : offset; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    if (~crc != Little32(data+28))
        return false;
    result = {Little32(data+16), offset, length};
    return true;
}
}
#endif
