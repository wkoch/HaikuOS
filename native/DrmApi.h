/* amdgpu_drm.h -- Public header for the amdgpu driver -*- linux-c -*-
 *
 * Copyright 2000 Precision Insight, Inc., Cedar Park, Texas.
 * Copyright 2000 VA Linux Systems, Inc., Fremont, California.
 * Copyright 2002 Tungsten Graphics, Inc., Cedar Park, Texas.
 * Copyright 2014 Advanced Micro Devices, Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

// ABI subset of libdrm 2.4.134, amdgpu/amdgpu.h and include/drm/amdgpu_drm.h.
// Extracted from https://dri.freedesktop.org/libdrm/libdrm-2.4.134.tar.xz
// SHA256 ac5e74d157830eb8bee44c6a6bf3ad49774ef0dd2a72bdad74a8f20308b52a95
// Linux integer aliases replaced with equivalent stdint types.
#pragma once
#include <stdint.h>

extern "C" {

#define AMDGPU_HW_IP_DMA          2
#define AMDGPU_VA_OP_MAP            1
#define AMDGPU_VA_OP_UNMAP            2
#define AMDGPU_GEM_DOMAIN_GTT        0x2
#define AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED    (1 << 0)
#define AMDGPU_VM_PAGE_READABLE        (1 << 1)
#define AMDGPU_VM_PAGE_WRITEABLE    (1 << 2)
#define AMDGPU_VM_PAGE_EXECUTABLE    (1 << 3)

typedef struct amdgpu_device *amdgpu_device_handle;
typedef struct amdgpu_context *amdgpu_context_handle;
typedef struct amdgpu_bo *amdgpu_bo_handle;
typedef struct amdgpu_bo_list *amdgpu_bo_list_handle;
typedef struct amdgpu_va *amdgpu_va_handle;

enum amdgpu_gpu_va_range
{
    amdgpu_gpu_va_range_general = 0
};

struct amdgpu_bo_alloc_request {
    uint64_t alloc_size;
    uint64_t phys_alignment;
    uint32_t preferred_heap;
    uint64_t flags;
};

struct amdgpu_cs_fence {
    amdgpu_context_handle context;
    uint32_t ip_type;
    uint32_t ip_instance;
    uint32_t ring;
    uint64_t fence;
};

struct amdgpu_cs_ib_info {
    uint64_t flags;
    uint64_t ib_mc_address;
    uint32_t size;
};

struct amdgpu_cs_fence_info {
    amdgpu_bo_handle handle;
    uint64_t offset;
};

struct amdgpu_cs_request {
    uint64_t flags;
    unsigned ip_type;
    unsigned ip_instance;
    uint32_t ring;
    amdgpu_bo_list_handle resources;
    uint32_t number_of_dependencies;
    struct amdgpu_cs_fence *dependencies;
    uint32_t number_of_ibs;
    struct amdgpu_cs_ib_info *ibs;
    uint64_t seq_no;
    struct amdgpu_cs_fence_info fence_info;
};

struct amdgpu_gpu_info {
    uint32_t asic_id;
    uint32_t chip_rev;
    uint32_t chip_external_rev;
    uint32_t family_id;
    uint64_t ids_flags;
    uint64_t max_engine_clk;
    uint64_t max_memory_clk;
    uint32_t num_shader_engines;
    uint32_t num_shader_arrays_per_engine;
    uint32_t avail_quad_shader_pipes;
    uint32_t max_quad_shader_pipes;
    uint32_t cache_entries_per_quad_pipe;
    uint32_t num_hw_gfx_contexts;
    uint32_t rb_pipes;
    uint32_t enabled_rb_pipes_mask;
    uint32_t gpu_counter_freq;
    uint32_t backend_disable[4];
    uint32_t mc_arb_ramcfg;
    uint32_t gb_addr_cfg;
    uint32_t gb_tile_mode[32];
    uint32_t gb_macro_tile_mode[16];
    uint32_t pa_sc_raster_cfg[4];
    uint32_t pa_sc_raster_cfg1[4];
    uint32_t cu_active_number;
    uint32_t cu_ao_mask;
    uint32_t cu_bitmap[4][4];
    uint32_t vram_type;
    uint32_t vram_bit_width;
    uint32_t ce_ram_size;
    uint32_t vce_harvest_config;
    uint32_t pci_rev_id;
};

struct drm_amdgpu_info_hw_ip {
    uint32_t  hw_ip_version_major;
    uint32_t  hw_ip_version_minor;
    uint64_t  capabilities_flags;
    uint32_t  ib_start_alignment;
    uint32_t  ib_size_alignment;
    uint32_t  available_rings;
    uint32_t  ip_discovery_version;
};

int amdgpu_device_initialize(int fd,
                 uint32_t *major_version,
                 uint32_t *minor_version,
                 amdgpu_device_handle *device_handle);
int amdgpu_device_deinitialize(amdgpu_device_handle device_handle);
int amdgpu_query_gpu_info(amdgpu_device_handle dev,
               struct amdgpu_gpu_info *info);
int amdgpu_query_hw_ip_info(amdgpu_device_handle dev, unsigned type,
                unsigned ip_instance,
                struct drm_amdgpu_info_hw_ip *info);
int amdgpu_bo_alloc(amdgpu_device_handle dev,
            struct amdgpu_bo_alloc_request *alloc_buffer,
            amdgpu_bo_handle *buf_handle);
int amdgpu_bo_free(amdgpu_bo_handle buf_handle);
int amdgpu_va_range_alloc(amdgpu_device_handle dev,
               enum amdgpu_gpu_va_range va_range_type,
               uint64_t size,
               uint64_t va_base_alignment,
               uint64_t va_base_required,
               uint64_t *va_base_allocated,
               amdgpu_va_handle *va_range_handle,
               uint64_t flags);
int amdgpu_va_range_free(amdgpu_va_handle va_range_handle);
int amdgpu_bo_va_op(amdgpu_bo_handle bo,
            uint64_t offset,
            uint64_t size,
            uint64_t addr,
            uint64_t flags,
            uint32_t ops);
int amdgpu_bo_cpu_map(amdgpu_bo_handle buf_handle, void **cpu);
int amdgpu_bo_cpu_unmap(amdgpu_bo_handle buf_handle);
int amdgpu_bo_list_create(amdgpu_device_handle dev,
              uint32_t number_of_resources,
              amdgpu_bo_handle *resources,
              uint8_t *resource_prios,
              amdgpu_bo_list_handle *result);
int amdgpu_bo_list_destroy(amdgpu_bo_list_handle handle);
int amdgpu_cs_ctx_create(amdgpu_device_handle dev,
             amdgpu_context_handle *context);
int amdgpu_cs_ctx_free(amdgpu_context_handle context);
int amdgpu_cs_submit(amdgpu_context_handle context,
             uint64_t flags,
             struct amdgpu_cs_request *ibs_request,
             uint32_t number_of_requests);
int amdgpu_cs_query_fence_status(struct amdgpu_cs_fence *fence,
                 uint64_t timeout_ns,
                 uint64_t flags,
                 uint32_t *expired);
}
