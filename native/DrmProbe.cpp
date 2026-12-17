// User-space render-node test. No physical addresses, DRM master, scanout,
// direct register access or kernel driver installation.
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <atomic>
#ifdef SYSTEM_LIBDRM
#include <amdgpu.h>
#include <amdgpu_drm.h>
#else
#include "DrmApi.h"
#endif
#include "SdmaSubmit.h"

using namespace ProBookGPU::SDMA;

#define DRM_FUNCTIONS(X) \
    X(device_initialize) X(device_deinitialize) X(query_gpu_info) X(query_hw_ip_info) \
    X(bo_alloc) X(bo_free) X(va_range_alloc) X(va_range_free) X(bo_va_op) \
    X(bo_cpu_map) X(bo_cpu_unmap) X(bo_list_create) X(bo_list_destroy) \
    X(cs_ctx_create) X(cs_ctx_free) X(cs_submit) X(cs_query_fence_status)

struct Device {
    int fd = -1;
    void* library = nullptr;
    amdgpu_device_handle dev = nullptr;
    amdgpu_context_handle ctx = nullptr;
    drm_amdgpu_info_hw_ip dma{};
    amdgpu_gpu_info info{};
#define DECLARE(fn) decltype(&amdgpu_##fn) fn = nullptr;
    DRM_FUNCTIONS(DECLARE)
#undef DECLARE
    ~Device()
    {
        if (ctx) cs_ctx_free(ctx);
        if (dev) device_deinitialize(dev);
        if (library) dlclose(library);
        if (fd >= 0) close(fd);
    }

    bool Load()
    {
#ifdef __HAIKU__
        library = dlopen("/boot/system/lib/libdrm_amdgpu.so",RTLD_NOW);
#else
        library = dlopen("libdrm_amdgpu.so.1",RTLD_NOW);
#endif
        if (!library)
            return false;
#define LOAD(fn) fn = reinterpret_cast<decltype(fn)>(dlsym(library,"amdgpu_" #fn)); if (!fn) return false;
        DRM_FUNCTIONS(LOAD)
#undef LOAD
        return true;
    }

    bool Discover()
    {
        fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
        if (fd < 0 || !Load())
            return false;
        uint32_t major = 0, minor = 0;
        return device_initialize(fd,&major,&minor,&dev) == 0
            && query_gpu_info(dev,&info) == 0
            && query_hw_ip_info(dev,AMDGPU_HW_IP_DMA,0,&dma) == 0;
    }

    bool Supported() const
    {
        return ((info.asic_id == 0x1636 && dma.hw_ip_version_major == 4)
            || (info.asic_id == 0x7550 && dma.hw_ip_version_major == 7))
            && (dma.available_rings & 1) && dma.ib_start_alignment
            && 4096 % dma.ib_start_alignment == 0 && dma.ib_size_alignment
            && 4096 % dma.ib_size_alignment == 0;
    }
};
#undef DRM_FUNCTIONS

struct Buffer {
    Device& api;
    uint64_t size, address = 0;
    amdgpu_bo_handle bo = nullptr;
    amdgpu_va_handle va = nullptr;
    void* data = nullptr;
    bool mapped = false;

    Buffer(Device& device, uint64_t bytes) : api(device), size(bytes) {}
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    bool Allocate(uint64_t access)
    {
        amdgpu_bo_alloc_request request{};
        request.alloc_size = size;
        request.phys_alignment = 4096;
        request.preferred_heap = AMDGPU_GEM_DOMAIN_GTT;
        request.flags = AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED;
        if (api.bo_alloc(api.dev,&request,&bo)
            || api.va_range_alloc(api.dev,amdgpu_gpu_va_range_general,size,4096,0,&address,&va,0)
            || !address || address%4096 || address > (1ULL<<48)-size
            || api.bo_va_op(bo,0,size,address,access,AMDGPU_VA_OP_MAP))
            return false;
        mapped = true;
        return api.bo_cpu_map(bo,&data) == 0 && data;
    }

    ~Buffer()
    {
        if (data) api.bo_cpu_unmap(bo);
        if (mapped) api.bo_va_op(bo,0,size,address,0,AMDGPU_VA_OP_UNMAP);
        if (va) api.va_range_free(va);
        if (bo) api.bo_free(bo);
    }
};

static bool Submit(Device& api, Buffer& src, Buffer& dst, Buffer& ib, const Submission& batch)
{
    const size_t count = batch.PaddedWords(api.dma.ib_size_alignment);
    if (!count || count*4 > ib.size)
        return false;
    memcpy(ib.data,batch.words,count*4);
    std::atomic_thread_fence(std::memory_order_release);
    amdgpu_bo_handle objects[] = {src.bo,dst.bo,ib.bo};
    amdgpu_bo_list_handle list = nullptr;
    if (api.bo_list_create(api.dev,3,objects,nullptr,&list))
        return false;
    amdgpu_cs_ib_info info{};
    info.ib_mc_address = ib.address;
    info.size = uint32_t(count);
    amdgpu_cs_request request{};
    request.ip_type = AMDGPU_HW_IP_DMA;
    request.resources = list;
    request.number_of_ibs = 1;
    request.ibs = &info;
    int rc = api.cs_submit(api.ctx,0,&request,1);
    uint32_t done = 0;
    if (rc == 0) {
        amdgpu_cs_fence fence{};
        fence.context = api.ctx;
        fence.ip_type = request.ip_type;
        fence.fence = request.seq_no;
        rc = api.cs_query_fence_status(&fence,2000000000ULL,0,&done);
    }
    api.bo_list_destroy(list);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (rc || !done)
        fprintf(stderr,"sdma transfer error=%d complete=%u\n",rc,done);
    return !rc && done;
}

static bool Test(Device& api)
{
    constexpr uint32_t width = 1920, height = 1080, pitch = width*4, bytes = pitch*height;
    Buffer src(api,bytes), dst(api,bytes), ib(api,4096);
    if (api.cs_ctx_create(api.dev,&api.ctx) || !src.Allocate(AMDGPU_VM_PAGE_READABLE)
        || !dst.Allocate(AMDGPU_VM_PAGE_READABLE|AMDGPU_VM_PAGE_WRITEABLE)
        || !ib.Allocate(AMDGPU_VM_PAGE_READABLE|AMDGPU_VM_PAGE_EXECUTABLE))
        return false;
    Surface a{src.address,bytes,width,height,pitch}, b{dst.address,bytes,width,height,pitch};
    unsigned version = api.dma.hw_ip_version_major;
    Submission frame, corners;
    if (!frame.Add(version,a,b,{0,0,0,0,width,height})
        || !corners.Add(version,a,b,{0,0,0,0,16,16})
        || !corners.Add(version,a,b,{1904,1064,1904,1064,16,16}))
        return false;
    auto* from = static_cast<uint8_t*>(src.data);
    auto* to = static_cast<uint8_t*>(dst.data);
    auto pattern = [](unsigned i) { return uint8_t(37*i+(i>>8)+(i>>20)); };
    for (unsigned i = 0; i < bytes; ++i) {
        from[i] = pattern(i);
        to[i] = ~from[i];
    }
    if (!Submit(api,src,dst,ib,frame))
        return false;
    for (unsigned i = 0; i < bytes; ++i) {
        if (to[i] != pattern(i) || from[i] != pattern(i))
            return false;
        from[i] ^= 255;
    }
    if (!Submit(api,src,dst,ib,corners))
        return false;
    for (unsigned i = 0; i < bytes; ++i) {
        const unsigned x = i%pitch/4, y = i/pitch;
        bool changed = (x < 16 && y < 16) || (x >= 1904 && y >= 1064);
        if (to[i] != (pattern(i) ^ (changed ? 255 : 0)) || from[i] != (pattern(i)^255))
            return false;
    }
    return true;
}

int main(int argc, char** argv)
{
    Device api;
    if (argc == 2 && !strcmp(argv[1],"--library")) {
        const bool ok = api.Load();
        puts(ok ? "sdma_library ok" : "sdma_library unavailable");
        return ok ? 0 : 77;
    }
    bool run = argc == 2 && !strcmp(argv[1],"--copy");
    if (argc != 1 && !run)
        return 2;
    if (!api.Discover()) {
        puts("sdma_render unavailable submitted=0");
        return 77;
    }
    printf("sdma_render device=%04x version=%u.%u start=%u size=%u supported=%u\n",
        api.info.asic_id,api.dma.hw_ip_version_major,api.dma.hw_ip_version_minor,
        api.dma.ib_start_alignment,api.dma.ib_size_alignment,unsigned(api.Supported()));
    if (!api.Supported())
        return 77;
    if (!run)
        return 0;
    if (!Test(api)) {
        puts("sdma_copy failed");
        return 1;
    }
    puts("sdma_copy width=1920 height=1080 full=8294400 partial=2048 fences=2 pixels=ok");
    return 0;
}
