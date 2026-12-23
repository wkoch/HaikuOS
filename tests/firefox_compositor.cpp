// Compile the actual patched class with instrumented substitutes for the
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
    LayoutDeviceIntRegion() = default;
    void OrWith(const LayoutDeviceIntRegion& other) {
        rects.insert(rects.end(), other.rects.begin(), other.rects.end());
    }
    void OrWith(Rect r) { rects.push_back(r); }
    size_t GetNumRects() const { return rects.size(); }
    void SetEmpty() { rects.clear(); }
    LayoutDeviceIntRegion(Rect r) : rects{r} {}
    bool IsEmpty() const { return rects.empty(); }
    bool Contains(Rect b) const {
        // Fixtures use single rectangles or two disjoint corners.
        for (auto r : rects)
            if (r.x <= b.x && r.y <= b.y && r.XMost() >= b.XMost() && r.YMost() >= b.YMost())
                return true;
        return false;
    }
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

#ifdef __HAIKU__
#include <Application.h>
#include <Bitmap.h>
#include <View.h>
#else
constexpr int B_RGBA32 = 1, B_OK = 0;
struct BRect {
    int left, top, right, bottom;
    BRect(int x, int y, int r, int b) : left(x), top(y), right(r), bottom(b) {}
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool IsValid() const { return Width() >= 0 && Height() >= 0; }
    bool operator==(BRect r) const {
        return left == r.left && top == r.top && right == r.right && bottom == r.bottom;
    }
    bool operator!=(BRect r) const { return !(*this == r); }
    BRect operator&(BRect r) const {
        return {std::max(left,r.left), std::max(top,r.top),
                std::min(right,r.right), std::min(bottom,r.bottom)};
    }
};
static bool failAllocation;
struct BBitmap {
    BRect bounds;
    int stride;
    std::vector<uint8_t> bits;
    BBitmap(BRect r, int, int) : bounds(r), stride(((r.Width()+1)*4 + 15) & ~15),
        bits(stride * (r.Height()+1), 0xcd) {}
    int InitCheck() const { return failAllocation ? -1 : B_OK; }
    BRect Bounds() const { return bounds; }
    bool IsValid() const { return true; }
    void* Bits() { return bits.data(); }
    int BytesPerRow() const { return stride; }
};

#endif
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
#ifndef __HAIKU__
using rgb_color = int;
constexpr int B_PANEL_BACKGROUND_COLOR = 0;
static int ui_color(int) { return 0; }

struct BView {
    BBitmap* drawn = nullptr;
    void SetHighColor(int) {}
    void FillRect(BRect) {}
    int syncs = 0;
    std::vector<BRect> draws;
    void DrawBitmapAsync(BBitmap* bitmap, BRect from, BRect to) {
        drawn = bitmap;
        assert(rendering && locked && !(from != to) && from.IsValid());
        draws.push_back(from);
    }
    void Sync() { assert(rendering && locked); ++syncs; }
};
#endif
static uint32_t GetHaikuPanelColorPixel() { return 0xff111111; }
struct nsWindow {
    std::vector<Rect> invalid;
    void Invalidate(Rect r) { assert(!rendering && !locked); invalid.push_back(r); }
};
struct HaikuView : BView { using BView::BView; };
struct LayoutDeviceIntSize { int width, height; };
struct IntSize { IntSize(int, int) {} };
enum class BackendType { SKIA };
enum class SurfaceFormat { B8G8R8A8 };
namespace mozilla {
struct Mutex {
    explicit Mutex(const char*) {}
    operator int() const { return 0; }
};
namespace gfx {
struct DrawTarget { uint8_t* pixels; int stride; };
}
}
using mozilla::gfx::DrawTarget;
template<class T> using already_AddRefed = T*;
template<class T> struct RefPtr {
    T* target;
    RefPtr(T* p) : target(p) {}
    explicit operator bool() const { return target; }
    T* forget() { return target; }
};
static bool failTarget;
struct Factory {
    static DrawTarget* CreateDrawTargetForData(BackendType, uint8_t* p, IntSize, int stride, SurfaceFormat) {
        static DrawTarget dt;
        dt = {p, stride};
        return failTarget ? nullptr : &dt;
    }
};
static size_t copied, calls;
static void copyPixels(void* dst, const void* src, size_t n) {
    assert(rendering);
    copied += n;
    ++calls;
    std::memcpy(dst, src, n);
}
#define memcpy copyPixels
#include "HaikuWindow.inc"
#undef memcpy

#ifdef __HAIKU__
// Exercise the actual app_server bitmap transport in an off-screen BView.
// The draw target, region, and Gecko/window locking remain test doubles.
int main() {
    BApplication app("application/x-vnd.probook-window-test");
    assert(app.InitCheck() == B_OK);
    BRect bounds(0,0,319,179);
    BBitmap screen(bounds, B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
    assert(screen.InitCheck() == B_OK && screen.Lock());
    auto* view = new HaikuView(bounds, "target", B_FOLLOW_NONE, B_WILL_DRAW);
    screen.AddChild(view);
    HaikuWindowBuffer buffer;
    HaikuWindow window;
    nsWindow gecko;
    LayoutDeviceIntRegion dirty(Rect(0,0,16,16));
    dirty.rects.emplace_back(304,164,16,16);
    auto* output = static_cast<uint8_t*>(screen.Bits());
    for (int frame = 1; frame <= 64; ++frame) {
        auto* dt = buffer.StartRemoteDrawingInRegion({320,180}, dirty);
        assert(dt);
        const auto previous = output[0];
        for (int y = 0; y < 180; ++y) {
            auto* line = reinterpret_cast<uint32_t*>(dt->pixels + dt->stride * y);
            std::fill_n(line, 320, 0xff000000u | frame);
        }
        if (frame % 2 == 0) {
            buffer.DrawToView(view, BRect(20.5, 30, 24.25, 34));
            assert(output[0] == previous);
        }
        buffer.EndRemoteDrawingInRegion(&gecko, &window, view, dt, dirty);
        assert(output[0] == frame && output[179*screen.BytesPerRow()+319*4] == frame);
        const int exposed = frame == 1 || frame % 2 == 0 ? frame : frame - 1;
        assert(output[30*screen.BytesPerRow()+20*4] == exposed);
        assert(output[34*screen.BytesPerRow()+25*4] == exposed);
        assert(output[34*screen.BytesPerRow()+26*4] == 1);
        assert(output[90*screen.BytesPerRow()+160*4] == 1);
    }
    buffer.DrawToView(view, bounds);
    assert(copied == 0 && gecko.invalid.empty());
    auto* dt = buffer.StartRemoteDrawingInRegion({320,180}, dirty);
    assert(dt && output[0] == 64);
    dt->pixels[0] = 130;
    buffer.EndRemoteDrawingInRegion(&gecko, &window, view, dt, {});
    buffer.DrawToView(view, bounds);
    assert(output[0] == 64);
    LayoutDeviceIntRegion full(Rect(0,0,320,180));
    dt = buffer.StartRemoteDrawingInRegion({320,180}, full);
    assert(dt);
    dt->pixels[0] = 65;
    buffer.EndRemoteDrawingInRegion(&gecko, &window, view, dt, full);
    assert(output[0] == 65 && !copied);
    std::puts("Haiku app_server: cancelled frame hidden until repaint");
    screen.Unlock();
    std::puts("Haiku app_server: 64 frames, damage and expose pixels OK");
}
#else
int main() {
    HaikuWindowBuffer buffer;
    nsWindow gecko;
    HaikuWindow window;
    HaikuView view;
    LayoutDeviceIntSize size{1920,1080};
    LayoutDeviceIntRegion corners(Rect(0,0,16,16));
    corners.rects.emplace_back(1904,1064,16,16);
    auto begin = [&] {
        view = {};
        copied = calls = 0;
        return buffer.StartRemoteDrawingInRegion(size, corners);
    };
    auto end = [&](DrawTarget* dt, const LayoutDeviceIntRegion& region) {
        buffer.EndRemoteDrawingInRegion(&gecko, &window, &view, dt, region);
        assert(!rendering && !locked);
        if (view.drawn) assert(view.drawn->Bits() == dt->pixels);
    };
    auto expose = [&] {
        assert(window.LockWithTimeout(0) == B_OK);
        buffer.DrawToView(&view, {0,0,1919,1079});
        window.Unlock();
    };
    auto* dt = begin();
    assert(dt && !buffer.StartRemoteDrawingInRegion(size, corners));
    auto* pixels = dt->pixels;
    pixels[0] = 0x55;
    end(dt, corners);
    assert(!copied && view.draws.size() == 1 && view.draws[0].right == 1919);
    for (int i = 0; i < 300; ++i) {
        dt = begin();
        assert(dt && dt->pixels == pixels && pixels[0] == 0x55);
        pixels[1] = uint8_t(i);
        end(dt, Rect(0,0,1920,1080));
        assert(!copied && !calls && view.syncs == 1 && view.drawn->bits[1] == uint8_t(i));
    }
    end(begin(), corners);
    assert(!copied && view.syncs == 1 && view.draws.size() == 2);
    assert(!(view.draws[0] != BRect(0,0,15,15)));
    assert(!(view.draws[1] != BRect(1904,1064,1919,1079)));
    dt = begin();
    expose();
    assert(!view.drawn && !view.syncs);
    end(dt, corners);
    assert(!copied && view.draws.size() == 1 && view.draws[0].right == 1919);
    dt = begin();
    assert(window.LockWithTimeout(0) == B_OK);
    buffer.DrawToView(&view, {-20,80,7,87});
    buffer.DrawToView(&view, {2000,0,2010,9});
    window.Unlock();
    end(dt, corners);
    assert(!copied && view.syncs == 1 && view.draws.size() == 3);
    assert(!(view.draws[2] != BRect(0,80,7,87)));
    end(begin(), corners);
    assert(view.draws.size() == 2);
    dt = begin();
    for (int i = 0; i < 33; ++i)
        buffer.DrawToView(&view, {i*3,80,i*3,80});
    end(dt, corners);
    assert(view.draws.size() == 1 && view.draws[0].right == 1919);
    std::puts("SWGL: 300 Full HD frames, 0 inter-bitmap bytes, concurrent expose clipped");

    dt = begin();
    dt->pixels[0] = 99;
    expose();
    end(dt, {});
    expose();
    assert(!view.drawn && !view.syncs && !copied);
    end(begin(), corners);
    expose();
    assert(!view.drawn && !view.syncs && !copied);
    dt = begin();
    dt->pixels[0] = 0x55;
    end(dt, Rect(0,0,1920,1080));
    assert(view.drawn && view.syncs == 1 && !copied);
    size = {31,16};
    failAllocation = true;
    assert(!begin());
    expose();
    assert(view.drawn && view.drawn->Bits() == pixels);
    failAllocation = false;
    failTarget = true;
    assert(!begin() && copied == 31*4*16);
    failTarget = false;
    dt = begin();
    assert(dt && dt->pixels[0] == 0x55 && dt->stride == 128);
    end(dt, corners);
    assert(!copied && view.draws.size() == 1 && view.draws[0].right == 30);
    end(begin(), Rect(-12,-2,16,3));
    assert(!copied && view.draws.size() == 1 && !(view.draws[0] != BRect(0,0,3,0)));
    end(begin(), Rect(32,4,1,1));
    assert(!copied && !view.syncs && gecko.invalid.empty());
    size = {33,18};
    dt = begin();
    assert(dt && copied == 31*16*4 && dt->pixels[0] == 0x55);
    for (int y = 0; y < 18; ++y) {
        auto* row = reinterpret_cast<uint32_t*>(dt->pixels + y*dt->stride);
        for (int x = y < 16 ? 31 : 0; x < 33; ++x)
            assert(row[x] == GetHaikuPanelColorPixel());
    }
    end(dt, corners);
    size = {31,16};
    end(begin(), corners);
    window.busy = true;
    end(begin(), Rect(30,12,10,20));
    assert(!copied && !view.syncs && gecko.invalid.size() == 1);
    assert(gecko.invalid[0].width == 1 && gecko.invalid[0].height == 4);
    dt = begin();
    buffer.Destroy();
    dt->pixels[0] = 0;
    end(dt, corners);
    assert(!view.drawn && !begin());
}
#endif
