#ifndef PROBOOK_PACKETS_H
#define PROBOOK_PACKETS_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace ProBookELAN {

enum class Result { Empty, Invalid, Data };

inline Result
Decode(const uint8_t* data, size_t size, bool numbered, uint8_t& id,
    const uint8_t*& payload, size_t& length)
{
    if (size < 2)
        return Result::Invalid;
    const size_t packet = data[0] | (size_t(data[1]) << 8);
    if (packet == 0 || packet == 2 || packet == 0xffff)
        return Result::Empty;
    const size_t header = numbered ? 3 : 2;
    if (packet <= header || packet > size)
        return Result::Invalid;
    id = numbered ? data[2] : 0;
    payload = data + header;
    length = packet - header;
    return Result::Data;
}

// One FIFO per report ID. Only the device's transfer owner changes the FIFO.
// The extra slot is private to the consumer until DoneProcessing().
class Queue {
public:
    Queue() = default;
    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;
    ~Queue() { free(fStorage); }

    bool Init(size_t size)
    {
        if (size == 0 || size > 65535 || fStorage != nullptr)
            return false;
        fSize = size;
        fStorage = static_cast<uint8_t*>(calloc(kCapacity + 1, size + 3));
        if (!fStorage)
            return false;
        for (size_t i = 0; i <= kCapacity; ++i)
            fSlots[i] = fStorage + i * (size + 3);
        return true;
    }

    bool Push(const uint8_t* data, size_t length, bool& dropped)
    {
        if (fStorage == nullptr || length < fSize)
            return false;
        dropped = fCount == kCapacity;
        if (dropped) {
            fHead = (fHead + 1) % kCapacity;
            --fCount;
        }
        memcpy(fSlots[(fHead + fCount) % kCapacity], data, fSize);
        ++fCount;
        return true;
    }

    uint8_t* Pop()
    {
        if (fCount == 0)
            return nullptr;
        // The report lock guarantees the previous consumer is done.
        // Recycle its slot without copying the packet a second time.
        uint8_t* active = fSlots[fHead];
        fSlots[fHead] = fSlots[kCapacity];
        fSlots[kCapacity] = active;
        fHead = (fHead + 1) % kCapacity;
        --fCount;
        return active;
    }

private:
    static constexpr size_t kCapacity = 8;
    size_t fHead = 0, fCount = 0, fSize = 0;
    uint8_t* fStorage = nullptr;
    uint8_t* fSlots[kCapacity + 1] = {};
};

} // namespace ProBookELAN
#endif
