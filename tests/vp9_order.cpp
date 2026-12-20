// Exercise the selection block extracted from the Firefox patch in isolation.
#include <cassert>
#include <memory>
#include <vector>

namespace media {
enum class Option { LowLatency = 1, HardwareDecoderNotAllowed = 2 };
}

namespace VPXDecoder {
bool IsVP9(int codec) { return codec == 9; }
}

struct Params {
    int flags;
    bool mCDM;
    int codec;
    int MimeType() const { return codec; }
    struct Options {
        int flags;
        bool contains(media::Option option) const { return flags & int(option); }
    } mOptions{flags};
};

struct Modules : std::vector<std::shared_ptr<int>> {
    unsigned Length() const { return size(); }
};

int main()
{
    Modules mCurrentPDMs;
    for (int n : {0, 1, 2, 3})
        mCurrentPDMs.push_back(std::make_shared<int>(n));
    for (int mask = 0; mask < 64; ++mask) {
        Params params{mask & 3, bool(mask & 4), (mask & 8) ? 8 : 9};
        auto mHaikuBundled = (mask & 16) ? nullptr : mCurrentPDMs[1];
        auto mHaikuFFmpeg = (mask & 32) ? nullptr : mCurrentPDMs[2];
        // Retry from each position, including after a failed first choice.
        for (unsigned start = 0; start < 4; ++start) {
            unsigned i = start;
#include "selection.inc"
                int expected = !mask && (i == 1 || i == 2) ? 3 - i : i;
                assert(*candidate == expected);
                assert(*mCurrentPDMs[i] == int(i));
            }
        }
    }
}
