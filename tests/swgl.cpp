// Exercise the Firefox 161 compositor methods, including the LockBits and
// CopySurface lifetimes. Widget, Skia and rasterization are deterministic doubles.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#define MOZ_ASSERT assert
struct Log { void operator<<(const char*) {} };
#define gfxCriticalNoteOnce Log{}
struct Point {
    int x=0, y=0;
    Point(int a=0, int b=0) : x(a), y(b) {}
    Point ToUnknownPoint() const { return *this; }
    Point operator-(Point p) const { return {x-p.x, y-p.y}; }
};
struct Size {
    int width, height;
    Size(int w=0, int h=0) : width(w), height(h) {}
    Size ToUnknownSize() const { return *this; }
    bool operator==(Size s) const { return width==s.width && height==s.height; }
    bool operator!=(Size s) const { return !(*this==s); }
};
struct Rect {
    int x, y, width, height;
    Rect(int l=0,int t=0,int w=0,int h=0) : x(l),y(t),width(w),height(h) {}
    Rect(Point p, ::Size s) : Rect(p.x,p.y,s.width,s.height) {}
    Point TopLeft() const { return {x,y}; }
    ::Size Size() const { return {width,height}; }
    Rect ToUnknownRect() const { return *this; }
    Rect operator-(Point p) const { return {x-p.x,y-p.y,width,height}; }
    void ExpandToEnclose(Point p) {
        assert(!p.x && !p.y);
        width+=x; height+=y; x=y=0;
    }
    void IntersectRect(Rect a,Rect b) {
        assert(a.x==b.x && a.y==b.y);
        width=std::min(a.width,b.width); height=std::min(a.height,b.height);
    }
};
struct LayoutDeviceIntRegion {
    Rect bounds;
    LayoutDeviceIntRegion(Rect r={}) : bounds(r) {}
    void SetEmpty() { bounds={}; }
    Rect GetBounds() const { return bounds; }
    void OrWith(Rect) { assert(false); }
    void AndWith(LayoutDeviceIntRegion) { assert(!bounds.width); }
    void SubOut(LayoutDeviceIntRegion) { assert(!bounds.width); }
    struct It {
        Rect r;
        bool Done() const { return !r.width; }
        void Next() { r={}; }
        Rect Get() const { return r; }
    };
    It RectIter() const { return {bounds}; }
};
using LayoutDeviceIntRect=Rect;
using LayoutDeviceIntSize=Size;
using LayoutDeviceIntPoint=Point;
template<class T> using RefPtr=std::shared_ptr<T>;
template<class T> using Maybe=std::optional<T>;
static auto Nothing() { return std::nullopt; }
static auto Some(Size s) { return std::make_optional(s); }

static bool failMap;
static int copies, releases;
namespace gfx {
using IntPoint=Point;
using IntSize=Size;
using IntRect=Rect;
enum class SurfaceFormat { UNKNOWN, B8G8R8A8, B8G8R8X8 };
struct DataSourceSurface {
    enum Mode { READ_WRITE };
    struct MappedSurface { uint8_t* mData; int mStride; };
    Size size;
    bool mapped=false;
    std::vector<uint8_t> pixels;
    explicit DataSourceSurface(Size s) : size(s), pixels(s.width*s.height*4) {}
    ~DataSourceSurface() { assert(!mapped); }
    Size GetSize() const { return size; }
    bool Map(Mode, MappedSurface* m) {
        assert(!mapped);
        if (failMap) return false;
        *m={pixels.data(),size.width*4};
        return mapped=true;
    }
    void Unmap() { assert(mapped); mapped=false; }
};
struct Factory {
    static auto CreateDataSourceSurface(Size s, SurfaceFormat) {
        return std::make_shared<DataSourceSurface>(s);
    }
};
struct DrawTarget {
    Size size{1920,1080};
    std::vector<uint8_t> pixels=std::vector<uint8_t>((1920*4+16)*1080);
    int stride=1920*4+16;
    bool lockable=true, locked=false, invalid=false;
    bool LockBits(uint8_t** p, Size* s, int* step, SurfaceFormat* fmt) {
        assert(!locked);
        if (!lockable) return false;
        *p=pixels.data(); *s=size; *step=stride;
        *fmt=invalid ? SurfaceFormat::UNKNOWN : SurfaceFormat::B8G8R8A8;
        return locked=true;
    }
    void ReleaseBits(uint8_t* p) {
        assert(locked && p==pixels.data()); locked=false; ++releases;
    }
    Size GetSize() const { return size; }
    void Flush() { assert(!locked); }
    void CopySurface(RefPtr<DataSourceSurface> surface, Rect r, Point point) {
        assert(!locked && !surface->mapped && r.x==0 && r.y==0);
        ++copies;
        for (int y=0;y<r.height;++y)
            memcpy(pixels.data()+(point.y+y)*stride+point.x*4,
                surface->pixels.data()+y*surface->size.width*4, r.width*4);
    }
};
}
struct Widget {
    auto GetClientSize() { return target->size; }
    RefPtr<gfx::DrawTarget> target=std::make_shared<gfx::DrawTarget>();
    bool unavailable=false;
    auto StartRemoteDrawingInRegion(LayoutDeviceIntRegion) {
        return unavailable ? nullptr : target;
    }
    int cancelled=0;
    void EndRemoteDrawingInRegion(RefPtr<gfx::DrawTarget> t, LayoutDeviceIntRegion damage) {
        if (!damage.GetBounds().width) ++cancelled;
        assert(t==target && !t->locked);
    }
    LayoutDeviceIntRegion GetTransparentRegion() { return {}; }
};
namespace wr {
struct DeviceIntRect { Point min; int width() const {return 0;} int height() const {return 0;} };
}
static uint8_t* mapped;
static int pitch;
static Point origin;
static void wr_swgl_make_current(void*) {}
static void wr_swgl_init_default_framebuffer(void*,int x,int y,int,int,int stride,uint8_t* data) {
    mapped=data; pitch=stride; origin={x,y};
}
static void wr_swgl_resolve_framebuffer(void*,int) { assert(mapped); }
static void wr_swgl_clear_color_rect(void*,int,int,int,int,int,int,int,int,int) { assert(false); }
struct RenderCompositorSWGL {
    Widget widget;
    Widget* mWidget=&widget;
    Size GetBufferSize() { return mRenderWidgetSize.value(); }
#include "SWGLMembers.inc"
    void ClearMappedBuffer();
    bool BeginFrame();
    bool AllocateMappedBuffer(const wr::DeviceIntRect*, size_t);
    void CommitMappedBuffer(bool);
    bool RequestFullRender();
    void CancelFrame();
    bool Resume();
};
#include "SWGLMethods.inc"

int main() {
    RenderCompositorSWGL c;
    auto& dt=*c.widget.target;
    for (int i=0; i<300; ++i) {
        dt.lockable=i!=0;
        assert(c.BeginFrame());
        assert(c.AllocateMappedBuffer(nullptr,0));
        mapped[1079*pitch+1919*4]=uint8_t(i);
        c.CommitMappedBuffer(true);
        assert(!mapped && !dt.locked && dt.pixels[1079*dt.stride+1919*4]==uint8_t(i));
    }
    printf("SWGL after transient LockBits failure: copies=%d direct=%d\n", copies, releases);
#ifdef TEST_CONTROL
    assert(copies==300 && !releases);
#else
    assert(copies==1 && releases==299 && !c.mSurface);
    assert(c.RequestFullRender() && !c.RequestFullRender());
    dt.invalid=true;
    c.BeginFrame();
    c.mDirtyRegion=Rect(3,5,8,4);
    assert(c.AllocateMappedBuffer(nullptr,0) && origin.x==3 && origin.y==5);
    mapped[0]=42;
    c.CommitMappedBuffer(true);
    assert(copies==2 && dt.pixels[5*dt.stride+12]==42 && releases==300);
    dt.invalid=false;
    dt.lockable=false;
    failMap=true;
    c.BeginFrame();
    assert(!c.AllocateMappedBuffer(nullptr,0) && c.RequestFullRender());
    assert(c.widget.cancelled==1);
    failMap=false;
    dt.lockable=true;
    c.BeginFrame();
    assert(c.AllocateMappedBuffer(nullptr,0) && mapped==dt.pixels.data());
    c.CancelFrame();
    assert(!mapped && !dt.locked && c.RequestFullRender());
    assert(c.widget.cancelled==2);
    c.BeginFrame();
    assert(c.AllocateMappedBuffer(nullptr,0));
    c.CommitMappedBuffer(false);
    assert(c.widget.cancelled==3 && !dt.locked && c.RequestFullRender());
    c.BeginFrame();
    assert(c.AllocateMappedBuffer(nullptr,0));
    c.CommitMappedBuffer(true);
    assert(c.widget.cancelled==3 && !c.RequestFullRender());
    c.widget.unavailable=true;
    c.BeginFrame();
    assert(!c.AllocateMappedBuffer(nullptr,0) && c.RequestFullRender());
    assert(c.Resume() && c.RequestFullRender());
    dt.size={640,360};
    c.BeginFrame();
    assert(c.RequestFullRender() && !c.RequestFullRender());
    c.widget.unavailable=false;
    for (bool direct : {true, false}) {
        dt.lockable=direct;
        c.BeginFrame();
        dt.size=direct ? Size(320,180) : Size(640,360);
        assert(!c.AllocateMappedBuffer(nullptr,0));
        assert(!dt.locked && !mapped && !c.mDT && c.RequestFullRender());
        c.BeginFrame();
        assert(c.RequestFullRender() && c.AllocateMappedBuffer(nullptr,0));
        c.CommitMappedBuffer(true);
    }
    assert(c.widget.cancelled==5);
#endif
}
