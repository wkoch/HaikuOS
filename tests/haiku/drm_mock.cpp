// Mock libdrm_amdgpu used only by the host test to exercise the SDMA copy path.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "DrmApi.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>
#include <sys/types.h>
extern "C" int open(const char* path, int flags, ...);

#define MAX_BO 16
#define MAX_VA 32
struct BO { int used; uint64_t size; void* cpu; uint64_t va; int mapped; };
struct VA { uint64_t addr, size; int used; };
static struct BO gBO[MAX_BO];
static struct VA gVA[MAX_VA];
static uint32_t gAsic = []{const char* e=getenv("DRM_MOCK_ASIC"); return e?strtoul(e,0,0):0x1636u;}();
static uint32_t gMajor = []{const char* e=getenv("DRM_MOCK_MAJOR"); return e?atoi(e):4;}();
static unsigned gRings = []{const char* e=getenv("DRM_MOCK_RINGS"); return e?atoi(e):1;}();
static uint32_t gStartAlign = []{const char* e=getenv("DRM_MOCK_START"); return e?atoi(e):256;}();
static uint32_t gSizeAlign = []{const char* e=getenv("DRM_MOCK_SIZE"); return e?atoi(e):256;}();
static uint64_t gNextVA = 0x100000000ULL;
static uint32_t gSeq = 0;
static int gFailMode = 0; // env DRM_MOCK_FAIL: 0 ok, 1 no device, 8 load fail etc.
static int gOpenFail = []{const char* e=getenv("DRM_MOCK_OPEN_FAIL"); return e?atoi(e):0;}();
static int gSubmitted = 0;

struct amdgpu_device { int fd; };
struct amdgpu_context { int x; };
struct amdgpu_bo_list { int x; };

static struct BO* find_bo(amdgpu_bo_handle h) { return (struct BO*)(uintptr_t)h; }
static uint64_t* find_va(uint64_t addr) {
    for (int i = 0; i < MAX_VA; ++i) if (gVA[i].used && addr >= gVA[i].addr && addr < gVA[i].addr + gVA[i].size)
        return &gVA[i].addr;
    return NULL;
}
static struct BO* bo_for_va(uint64_t addr, uint64_t* off) {
    for (int i = 0; i < MAX_BO; ++i)
        if (gBO[i].used && gBO[i].mapped && addr >= gBO[i].va && addr < gBO[i].va + gBO[i].size) {
            *off = addr - gBO[i].va; return &gBO[i];
        }
    return NULL;
}

int amdgpu_device_initialize(int fd, uint32_t* major, uint32_t* minor, amdgpu_device_handle* out) {
    *major = 1; *minor = 0; *out = (amdgpu_device_handle)calloc(1, sizeof(**out)); (*out)->fd = fd; return 0; }
int amdgpu_device_deinitialize(amdgpu_device_handle d) { free(d); return 0; }
int amdgpu_query_gpu_info(amdgpu_device_handle, struct amdgpu_gpu_info* info) {
    memset(info, 0, sizeof(*info)); info->asic_id = gAsic; return 0; }
int amdgpu_query_hw_ip_info(amdgpu_device_handle, unsigned type, unsigned, struct drm_amdgpu_info_hw_ip* info) {
    memset(info, 0, sizeof(*info));
    if (type == AMDGPU_HW_IP_DMA) { info->hw_ip_version_major = gMajor; info->available_rings = gRings;
        info->ib_start_alignment = gStartAlign; info->ib_size_alignment = gSizeAlign; }
    return 0; }
int amdgpu_bo_alloc(amdgpu_device_handle, struct amdgpu_bo_alloc_request* req, amdgpu_bo_handle* out) {
    if (getenv("DRM_MOCK_BO_FAIL")) return -1;
    if (req->alloc_size > 64*1024*1024) return -1;
    for (int i = 0; i < MAX_BO; ++i) if (!gBO[i].used) {
        gBO[i].used = 1; gBO[i].size = req->alloc_size; gBO[i].cpu = calloc(1, req->alloc_size);
        gBO[i].mapped = 0; gBO[i].va = 0; *out = (amdgpu_bo_handle)&gBO[i]; return 0; }
    return -1; }
int amdgpu_bo_free(amdgpu_bo_handle h) { struct BO* b = find_bo(h); if (!b) return -1; free(b->cpu); memset(b,0,sizeof(*b)); return 0; }
int amdgpu_va_range_alloc(amdgpu_device_handle, enum amdgpu_gpu_va_range, uint64_t size, uint64_t, uint64_t, uint64_t* out, amdgpu_va_handle* handle, uint64_t) {
    for (int i = 0; i < MAX_VA; ++i) if (!gVA[i].used) {
        gVA[i].used = 1; gVA[i].addr = gNextVA; gVA[i].size = size; gNextVA += (size + 0xfff) & ~0xfffULL;
        *out = gVA[i].addr; *handle = (amdgpu_va_handle)&gVA[i]; return 0; }
    return -1; }
int amdgpu_va_range_free(amdgpu_va_handle h) { struct VA* v = (struct VA*)h; if (!v) return -1; v->used = 0; return 0; }
int amdgpu_bo_va_op(amdgpu_bo_handle h, uint64_t, uint64_t size, uint64_t addr, uint64_t, uint32_t ops) {
    struct BO* b = find_bo(h); if (!b) return -1;
    if (ops == AMDGPU_VA_OP_MAP) { b->va = addr; b->mapped = 1; return 0; }
    b->mapped = 0; return 0; }
int amdgpu_bo_cpu_map(amdgpu_bo_handle h, void** cpu) { if (getenv("DRM_MOCK_MAP_FAIL")) return -1; struct BO* b = find_bo(h); if (!b || !b->cpu) return -1; *cpu = b->cpu; return 0; }
int amdgpu_bo_cpu_unmap(amdgpu_bo_handle) { return 0; }
int amdgpu_bo_list_create(amdgpu_device_handle, uint32_t, amdgpu_bo_handle*, uint8_t*, amdgpu_bo_list_handle* out) {
    *out = (amdgpu_bo_list_handle)calloc(1, sizeof(**out)); return 0; }
int amdgpu_bo_list_destroy(amdgpu_bo_list_handle h) { free(h); return 0; }
int amdgpu_cs_ctx_create(amdgpu_device_handle, amdgpu_context_handle* out) {
    *out = (amdgpu_context_handle)calloc(1, sizeof(**out)); return 0; }
int amdgpu_cs_ctx_free(amdgpu_context_handle h) { free(h); return 0; }

// Parse SDMA COPY_LINEAR packets and apply them to the mapped BO memory.
static int run_ib(struct amdgpu_cs_ib_info* ib) {
    uint64_t off; struct BO* b = bo_for_va(ib->ib_mc_address, &off);
    if (!b) return -1;
    uint32_t* w = (uint32_t*)((uint8_t*)b->cpu + off);
    size_t n = ib->size;
    size_t stride = (gMajor == 7) ? 8 : 7;
    for (size_t i = 0; i < n; ) {
        uint32_t op = w[i];
        if (op == 0) { ++i; continue; }           // NOP
        // SDMA 7 sets the CPV bit (1 << 19) on the opcode word.
        if ((op & 0xff) != 1) return -1;          // only COPY supported here
        uint32_t count = w[i+1] + 1;
        uint64_t src = w[i+3] | ((uint64_t)w[i+4] << 32);
        uint64_t dst = w[i+5] | ((uint64_t)w[i+6] << 32);
        uint64_t so, doff; struct BO* sb = bo_for_va(src, &so); struct BO* db = bo_for_va(dst, &doff);
        if (!sb || !db || so + count > sb->size || doff + count > db->size) return -1;
        memcpy((uint8_t*)db->cpu + doff, (uint8_t*)sb->cpu + so, count);
        i += stride;
    }
    return 0;
}
int amdgpu_cs_submit(amdgpu_context_handle, uint64_t, struct amdgpu_cs_request* req, uint32_t n) {
    if (getenv("DRM_MOCK_SUBMIT_FAIL")) return -1;
    for (uint32_t r = 0; r < n; ++r) {
        for (uint32_t i = 0; i < req[r].number_of_ibs; ++i)
            if (run_ib(&req[r].ibs[i])) return -1;
        req[r].seq_no = ++gSeq; gSubmitted++;
    }
    return 0; }
int amdgpu_cs_query_fence_status(struct amdgpu_cs_fence* fence, uint64_t, uint64_t, uint32_t* expired) {
    if (getenv("DRM_MOCK_FENCE_TIMEOUT")) { *expired = 0; return 0; }
    *expired = (fence->fence != 0 && fence->fence <= gSeq) ? 1 : 0; return 0; }

// Interpose open for the render node so the test never needs a real GPU.
extern "C" int open(const char* path, int flags, ...) {
    static int (*real_open)(const char*, int, ...) = nullptr;
    if (!real_open) real_open = (int(*)(const char*,int,...))dlsym(RTLD_NEXT, "open");
    va_list ap; va_start(ap, flags);
    int mode = 0666; if (flags & 0400) mode = va_arg(ap, int);
    va_end(ap);
    if (!strcmp(path, "/dev/dri/renderD128")) return gOpenFail ? -1 : 99;
    return real_open(path, flags, mode);
}
