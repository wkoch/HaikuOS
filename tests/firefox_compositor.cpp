// Compile the actual patched method with instrumented substitutes for the
// platform types. The test measures bytes at memcpy, not estimated GPU traffic.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

struct LayoutDeviceIntRect {
    int x, y, width, height;
    LayoutDeviceIntRect(int x, int y, int w, int h) : x(x), y(y), width(w), height(h) {}
    int XMost() const { return x + width; }
    int YMost() const { return y + height; }
};
using Rect = LayoutDeviceIntRect;

struct LayoutDeviceIntRegion {
    std::vector<Rect> rects;
    LayoutDeviceIntRegion(Rect r) : rects{r} {}
    bool IsEmpty() const { return rects.empty(); }
    void AndWith(Rect b) {
        std::vector<Rect> clipped;
        for (auto r : rects) {
            int x = std::max(b.x, r.x), y = std::max(b.y, r.y);
            int w = std::min(b.XMost(), r.XMost()) - x;
            int h = std::min(b.YMost(), r.YMost()) - y;
            if (w > 0 && h > 0) clipped.emplace_back(x, y, w, h);
        }
        rects.swap(clipped);
    }
    Rect GetBounds() const {
        Rect b = rects.at(0);
        for (auto r : rects) {
            int x = std::min(b.x, r.x), y = std::min(b.y, r.y);
            b = Rect(x, y, std::max(b.XMost(), r.XMost())-x,
                     std::max(b.YMost(), r.YMost())-y);
        }
        return b;
    }
    struct Iterator {
        const std::vector<Rect>& list;
        size_t i = 0;
        bool Done() const { return i == list.size(); }
        const Rect& Get() const { return list.at(i); }
        void Next() { ++i; }
    };
    Iterator RectIter() const { return {rects}; }
};

constexpr int B_RGBA32 = 1, B_OK = 0;
struct BRect {
    int x, y, right, bottom;
    BRect(int x, int y, int r, int b) : x(x), y(y), right(r), bottom(b) {}
    int Width() const { return right - x; }
    int Height() const { return bottom - y; }
    bool IsValid() const { return Width() >= 0 && Height() >= 0; }
    bool operator!=(BRect r) const {
        return x != r.x || y != r.y || right != r.right || bottom != r.bottom;
    }
    BRect operator&(BRect r) const {
        return {std::max(x,r.x), std::max(y,r.y), std::min(right,r.right), std::min(bottom,r.bottom)};
    }
};
struct BBitmap {
    BRect bounds;
    int stride;
    std::vector<uint8_t> bits;
    BBitmap(BRect r, int pad, int) : bounds(r), stride((r.Width()+1)*4 + pad),
        bits(stride * (r.Height()+1), 0xcd) {}
    BRect Bounds() const { return bounds; }
    bool IsValid() const { return true; }
    void* Bits() { return bits.data(); }
    int BytesPerRow() const { return stride; }
};

static bool rendering, locked;
struct MutexAutoLock {
    explicit MutexAutoLock(int) { assert(!rendering); rendering = true; }
    ~MutexAutoLock() { rendering = false; }
};
struct HaikuWindow {
    bool busy = false;
    int LockWithTimeout(int) {
        assert(!rendering && !locked);
        locked = !busy;
        return busy ? -1 : B_OK;
    }
    void Unlock() { assert(locked && !rendering); locked = false; }
};
struct HaikuView {
    int syncs = 0;
    std::vector<BRect> draws;
    void DrawBitmapAsync(BBitmap*, BRect from, BRect to) {
        assert(rendering && locked && !(from != to) && from.IsValid());
        draws.push_back(from);
    }
    void Sync() { assert(rendering && locked); ++syncs; }
};
struct nsWindow {
    std::vector<Rect> invalid;
    void Invalidate(Rect r) { assert(!rendering && !locked); invalid.push_back(r); }
};
struct DrawTarget {};
struct HaikuWindowBuffer {
    int mRenderingLock = 0;
    BBitmap *mFrontBitmap = nullptr, *mBackBitmap = nullptr;
    ~HaikuWindowBuffer() { delete mFrontBitmap; }
    void EndRemoteDrawingInRegion(nsWindow*, HaikuWindow*, HaikuView*, DrawTarget*,
                                  const LayoutDeviceIntRegion&);
};
static size_t copied, calls;
static void copyPixels(void* dst, const void* src, size_t n) {
    assert(rendering);
    copied += n;
    ++calls;
    std::memcpy(dst, src, n);
}
#define memcpy copyPixels
#include "HaikuEnd.inc"
#undef memcpy

int main() {
    HaikuWindowBuffer buffer;
    nsWindow gecko;
    HaikuWindow window;
    HaikuView view;
    auto paint = [&](const LayoutDeviceIntRegion& region) {
        view = {};
        copied = calls = 0;
        buffer.EndRemoteDrawingInRegion(&gecko, &window, &view, nullptr, region);
        assert(!rendering && !locked);
    };
    BBitmap back({0,0,1919,1079}, 0, B_RGBA32);
    buffer.mBackBitmap = &back;
    LayoutDeviceIntRegion corners(Rect(0,0,16,16));
    corners.rects.emplace_back(1904,1064,16,16);
    paint(corners);
    assert(copied == 8294400 && calls == 1 && view.draws.size() == 1);
    std::fill(back.bits.begin(), back.bits.end(), 0x55);
    paint(corners);
    assert(copied == 2048 && view.syncs == 1 && view.draws.size() == 2);
    assert(!(view.draws[0] != BRect(0,0,15,15)));
    assert(!(view.draws[1] != BRect(1904,1064,1919,1079)));
    const auto& front = buffer.mFrontBitmap->bits;
    assert(front.front() == 0x55 && front.back() == 0x55 && front[7680*500] == 0xcd);
    std::printf("Full HD: 8294400 bytes, two 16x16 updates: %zu bytes, one sync\n", copied);

    BBitmap smaller({0,0,31,15}, 12, B_RGBA32);
    for (int y = 0; y < 16; ++y)
        std::fill_n(smaller.bits.data() + y*smaller.stride, 128, y);
    buffer.mBackBitmap = &smaller;
    paint(Rect(0,0,1,1));
    assert(copied == 2048 && buffer.mFrontBitmap->bits.back() == 15);
    paint(Rect(-12,-2,16,3));
    assert(copied == 16 && view.draws.size() == 1 && !(view.draws[0] != BRect(0,0,3,0)));
    paint(Rect(32,4,1,1));
    assert(!copied && !view.syncs && gecko.invalid.empty());
    window.busy = true;
    paint(Rect(30,12,10,20));
    assert(copied == 32 && !view.syncs && gecko.invalid.size() == 1);
    assert(gecko.invalid[0].width == 2 && gecko.invalid[0].height == 4);
}
