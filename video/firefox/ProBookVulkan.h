// SPDX-License-Identifier: LGPL-2.1-or-later
// Private libavutil. Transfer NV12 into a padded Gecko YUV420P image.
#include "split.h"
#include "split_byte_edges.h"

typedef struct PBSplit {
    uint32_t width, rows, y, u, v, y_stride, u_stride, v_stride;
} PBSplit;

static int pb_pipeline(VulkanDevicePriv *p, VulkanFramesPriv *fp)
{
    FFVulkanFunctions *vk = &p->vkctx.vkfn;
    VkDevice dev = p->p.act_dev;
    const VkAllocationCallbacks *alloc = p->p.alloc;
    VkShaderModule module;
    VkPushConstantRange range = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PBSplit) };
    VkResult ret;

    if (fp->pb_pipeline)
        return 0;
    VkDescriptorSetLayoutBinding bindings[5] = {
        { 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
    };
    if (!fp->pb_set) {
        VkDescriptorSetLayout set;
        if (vk->CreateDescriptorSetLayout(dev, &(VkDescriptorSetLayoutCreateInfo){
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR,
            .bindingCount = 5, .pBindings = bindings,
        }, alloc, &set) != VK_SUCCESS)
            return AVERROR(ENOSYS);
        fp->pb_set = set;
    }
    if (!fp->pb_layout) {
        VkPipelineLayout layout;
        if (vk->CreatePipelineLayout(dev, &(VkPipelineLayoutCreateInfo){
            .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount = 1, .pSetLayouts = &fp->pb_set,
            .pushConstantRangeCount = 1, .pPushConstantRanges = &range,
        }, alloc, &layout) != VK_SUCCESS)
            return AVERROR(ENOSYS);
        fp->pb_layout = layout;
    }

    if (vk->CreateShaderModule(dev, &(VkShaderModuleCreateInfo){
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = p->feats.vulkan_1_2.storageBuffer8BitAccess ? sizeof(pb_split_byte_edges) : sizeof(pb_split),
        .pCode = p->feats.vulkan_1_2.storageBuffer8BitAccess ? pb_split_byte_edges : pb_split,
    }, alloc, &module) != VK_SUCCESS)
        return AVERROR(ENOSYS);
    ret = vk->CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &(VkComputePipelineCreateInfo){
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout = fp->pb_layout,
        .stage = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main",
        },
    }, alloc, &fp->pb_pipeline);
    vk->DestroyShaderModule(dev, module, alloc);
    return ret == VK_SUCCESS ? 0 : AVERROR(ENOSYS);
}

// Only our pool guarantees immutable images until vulkan_frame_free.
// Publish a complete pair or leave the pool unchanged. The caller owns any
// unpublished handles and holds the source frame through the GPU wait.
static int pb_plane_views(VulkanDevicePriv *p, AVFrame *src, VkDescriptorImageInfo views[2],
                          int *borrowed)
{
    FFVulkanFunctions *vk = &p->vkctx.vkfn;
    AVVkFrame *frame = (AVVkFrame *)src->data[0];
    AVVkFrameInternal *pool = frame->internal;
    int images = ff_vk_count_images(frame);
    if (!images || images > 2)
        return AVERROR(ENOSYS);
    if (pool && pool->pb_owned) {
        pthread_mutex_lock(&pool->update_mutex);
        if (pool->pb_views[0]) {
            for (int i = 0; i < 2; i++)
                views[i].imageView = pool->pb_views[i];
            *borrowed = 1;
            pthread_mutex_unlock(&pool->update_mutex);
            return 1;
        }
    } else {
        pool = NULL;
    }
    // Sample the decoder's NV12 planes directly. No intermediate UV copy.
    for (int i = 0; i < 2; i++) {
        VkImageViewUsageCreateInfo use = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO,
            .usage = VK_IMAGE_USAGE_SAMPLED_BIT,
        };
        VkImageView view;
        if (vk->CreateImageView(p->p.act_dev, &(VkImageViewCreateInfo){
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .pNext = &use,
            .image = frame->img[FFMIN(i, images-1)],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = i ? VK_FORMAT_R8G8_UNORM : VK_FORMAT_R8_UNORM,
            .subresourceRange = { ff_vk_aspect_flag(src, i), 0, 1, 0, 1 },
        }, p->p.alloc, &view) != VK_SUCCESS) {
            if (pool)
                pthread_mutex_unlock(&pool->update_mutex);
            return AVERROR(ENOSYS);
        }
        views[i].imageView = view;
    }
    if (pool) {
        for (int i = 0; i < 2; i++)
            pool->pb_views[i] = views[i].imageView;
        *borrowed = 1;
        pthread_mutex_unlock(&pool->update_mutex);
    }
    return 0;
}

static int pb_transfer(AVHWFramesContext *hwfc, AVFrame *dst, AVFrame *src)
{
    VulkanFramesPriv *fp = hwfc->hwctx;
    VulkanDevicePriv *p = hwfc->device_ctx->hwctx;
    FFVulkanContext *ctx = &p->vkctx;
    FFVulkanFunctions *vk = &ctx->vkfn;
    int borrowed = 0, reused = 0;
    const int w = src->width, h = src->height;
    const VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    FFVkBuffer *host[3] = { NULL };
    VkDescriptorImageInfo views[2] = { 0 };
    VkWriteDescriptorSet writes[5] = { 0 };
    VkImageMemoryBarrier2 images[AV_NUM_DATA_POINTERS];
    int count = 0, err = AVERROR(ENOSYS);
    const int separate = !!dst->buf[1];
    size_t offset[3], span[3], end = 0;
    VkDescriptorBufferInfo dest[3];
    static pthread_mutex_t init_lock = PTHREAD_MUTEX_INITIALIZER;

    if (!(ctx->extensions & FF_VK_EXT_PUSH_DESCRIPTOR) || !p->compute_qf ||
        !(fp->p.usage & VK_IMAGE_USAGE_SAMPLED_BIT) ||
        !(fp->p.img_flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) ||
        w <= 0 || h <= 0 || w > hwfc->width || h > hwfc->height ||
        ((w & 7) && !p->feats.vulkan_1_2.storageBuffer8BitAccess) ||
        dst->width != w || dst->height != h ||
        dst->hw_frames_ctx || !dst->buf[0] || separate != !!dst->buf[2] || dst->buf[3])
        return AVERROR(ENOSYS);

    // Validate the entire device address range before importing the allocation.
    for (int i = 0; i < 3; i++) {
        const int stride = dst->linesize[i], width = i ? (w+1)/2 : w, rows = i ? (h+1)/2 : h;
        const AVBufferRef *buf = dst->buf[separate ? i : 0];
        size_t start = (uintptr_t)dst->data[i] - (uintptr_t)buf->data;
        if (!dst->data[i] || ((uintptr_t)dst->data[i] & 3) ||
            stride < width || (stride & 3) || start > buf->size ||
            (!separate && i && start < end))
            return AVERROR(ENOSYS);
        span[i] = (size_t)(rows-1)*stride + width;
        if (span[i] > buf->size - start || span[i] > UINT32_MAX)
            return AVERROR(ENOSYS);
        offset[i] = separate ? FFALIGN(end, 4) : start;
        end = offset[i] + span[i];
        for (int j = 0; separate && j < i; ++j) {
            uintptr_t a = (uintptr_t)dst->data[i], b = (uintptr_t)dst->data[j];
            if (a >= b ? a-b < span[j] : b-a < span[i])
                return AVERROR(ENOSYS);
        }
    }
    end -= offset[0];
    for (int i = 2; i >= 0; --i)
        offset[i] -= offset[0];
    if (end > ctx->props.properties.limits.maxStorageBufferRange)
        return AVERROR(ENOSYS);
    // Shared mappings can be valid for Gecko but ineligible for Vulkan
    // import. Keep the shader and use a pooled host-visible buffer then.
    const char *stage = getenv("PROBOOK_VIDEO_STAGE");
    const char *trace = getenv("PROBOOK_VIDEO_TRACE");
    int attempt = (ctx->extensions & FF_VK_EXT_EXTERNAL_HOST_MEMORY) &&
        !p->avoid_host_import && !(stage && !strcmp(stage, "1"));
    int direct = 0;
    pthread_mutex_lock(&init_lock);
    int ready = pb_pipeline(p, fp) >= 0;
    // Gecko tends to keep the same mapping type for a stream. Avoid a
    // failing host import per frame. Retry periodically and on pool changes.
    if (ready && attempt && fp->pb_retry[separate]) {
        --fp->pb_retry[separate];
    } else if (ready && attempt) {
        pthread_mutex_unlock(&init_lock);
        direct = 1;
        for (int i = 0; i < (separate ? 3 : 1); ++i) {
            if (ff_vk_host_map_buffer(ctx, &host[i], dst->data[i], separate ? span[i] : end,
                                      dst->buf[i], usage) < 0) {
                for (int j = 0; j < i; ++j)
                    av_refstruct_unref(&host[j]);
                direct = 0;
                break;
            }
        }
        if (!direct && trace && !strcmp(trace, "1"))
            fprintf(stderr, "probook_import rejected\n");
        pthread_mutex_lock(&init_lock);
        fp->pb_retry[separate] = direct ? 0 : 59;
    }
    if (ready && !direct)
        ready = ff_vk_get_pooled_buffer(ctx, &fp->pb_stage, &host[0], usage, NULL,
            end, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | ctx->host_cached_flag) >= 0;
    pthread_mutex_unlock(&init_lock);
    if (!ready)
        goto done;

    FFVkBuffer *out = host[0];
    uint32_t words[3];
    for (int i = 0; i < 3; ++i) {
        FFVkBuffer *buffer = host[direct && separate ? i : 0];
        size_t base = buffer->virtual_offset + (direct && separate ? 0 : offset[i]);
        if ((base & 3) || base + span[i] > ctx->props.properties.limits.maxStorageBufferRange)
            goto done;
        words[i] = base/4;
        dest[i] = (VkDescriptorBufferInfo){ buffer->buf, 0, base + span[i] };
        writes[i+2] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = i+2,
            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1,
            .pBufferInfo = &dest[i],
        };
    }
    PBSplit args = { w, h, words[0], words[1], words[2], dst->linesize[0]/4,
        dst->linesize[1]/4, dst->linesize[2]/4 };

    reused = pb_plane_views(p, src, views, &borrowed);
    if (reused < 0)
        goto done;
    for (int i = 0; i < 2; i++) {
        views[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        writes[i] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = i,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .descriptorCount = 1,
            .pImageInfo = &views[i],
        };
    }
    FFVkExecContext *exec = ff_vk_exec_get(ctx, &fp->compute_exec);
    VkCommandBuffer cmd = exec->buf;
    err = ff_vk_exec_start(ctx, exec);
    if (err < 0)
        goto done;
    err = ff_vk_exec_add_dep_frame(ctx, exec, src, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                   VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    if (err < 0) {
        ff_vk_exec_discard(ctx, exec);
        goto done;
    }
    ff_vk_frame_barrier(ctx, exec, src, images, &count,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        p->nb_img_qfs > 1 ? VK_QUEUE_FAMILY_IGNORED : p->img_qfs[0]);
    vk->CmdPipelineBarrier2(cmd, &(VkDependencyInfo){
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = count, .pImageMemoryBarriers = images,
    });
    vk->CmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, fp->pb_layout, 0, 5, writes);
    vk->CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, fp->pb_pipeline);
    vk->CmdPushConstants(cmd, fp->pb_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(args), &args);
    vk->CmdDispatch(cmd, (args.width+63)/64, (args.rows+7)/8, 1);
    VkMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT,
    };
    VkDependencyInfo dep = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .memoryBarrierCount = 1, .pMemoryBarriers = &barrier };
    vk->CmdPipelineBarrier2(cmd, &dep);
    err = ff_vk_exec_submit(ctx, exec);
    if (err < 0)
        goto done;
    // The private wait reports device loss while retiring dependencies.
    err = ff_vk_exec_wait(ctx, exec);
    if (err >= 0 && !direct) {
        err = ff_vk_flush_buffer(ctx, out, 0, VK_WHOLE_SIZE, 0);
        if (err < 0)
            goto done;
        for (int i = 0; i < 3; i++) {
            const int stride = dst->linesize[i], width = i ? (w+1)/2 : w, rows = i ? (h+1)/2 : h;
            const uint8_t *plane = out->mapped_mem + offset[i];
            if (width == stride)
                memcpy(dst->data[i], plane, (size_t)width * rows);
            else
                av_image_copy_plane(dst->data[i], stride, plane, stride, width, rows);
        }
    }
    if (err >= 0 && trace && !strcmp(trace, "1"))
        fprintf(stderr, "probook_transfer %s\nprobook_views %s\n",
                direct ? "direct" : "staged", reused ? "reuse" : "new");
done:
    for (int i = 0; i < 2; i++)
        if (!borrowed && views[i].imageView)
            vk->DestroyImageView(p->p.act_dev, views[i].imageView, p->p.alloc);
    for (int i = 0; i < 3; ++i)
        av_refstruct_unref(&host[i]);
    return err;
}

// All downloads here wait for completion. Borrow the references for that
// interval and let host_map_frame retain its own references when needed.
int av_probook_download(AVFrame *dst, AVFrame *src, AVBufferRef **scratch, int stage, unsigned *retry)
{
    if (!src || !src->hw_frames_ctx || !src->data[0] || src->format != AV_PIX_FMT_VULKAN ||
        src->width <= 0 || src->height <= 0 || src->width > 16384 || src->height > 16384 ||
        !dst || !dst->buf[0] || dst->format != AV_PIX_FMT_YUV420P || !scratch ||
        dst->width != src->width || dst->height != src->height)
        return AVERROR(EINVAL);
    AVHWFramesContext *hwfc = (AVHWFramesContext *)src->hw_frames_ctx->data;
    if (hwfc->format != AV_PIX_FMT_VULKAN || hwfc->sw_format != AV_PIX_FMT_NV12)
        return AVERROR(EINVAL);
    for (int i = 0; i < 3; i++)
        if (!dst->data[i] || dst->linesize[i] < AV_CEIL_RSHIFT(src->width, !!i))
            return AVERROR(EINVAL);

    VulkanDevicePriv *p = hwfc->device_ctx->hwctx;
    VulkanFramesPriv *fp = hwfc->hwctx;
    const int stride = FFALIGN(2 * AV_CEIL_RSHIFT(src->width, 1), 64);
    AVFrame nv = {
        .width = src->width, .height = src->height, .format = AV_PIX_FMT_NV12,
        .buf = { dst->buf[0] }, .data = { dst->data[0] },
        .linesize = { dst->linesize[0], stride },
    };
    // Some Gecko mappings cannot be pinned. Back off independently of
    // shader imports. A stride or resolution change resets the decoder state.
    if (!stage && retry && *retry) {
        --*retry;
        stage = 1;
        const char *trace = getenv("PROBOOK_VIDEO_TRACE");
        if (trace && !strcmp(trace, "1"))
            fprintf(stderr, "probook_cpu_import skipped\n");
    }
    if (!stage && ((fp->p.usage & VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT) ||
        ((p->vkctx.extensions & FF_VK_EXT_EXTERNAL_HOST_MEMORY) && !p->avoid_host_import))) {
        size_t size = (size_t)stride * AV_CEIL_RSHIFT(src->height, 1);
        if (!*scratch || (*scratch)->size != size || !av_buffer_is_writable(*scratch)) {
            av_buffer_unref(scratch);
            *scratch = av_buffer_alloc(size);
            if (!*scratch)
                return AVERROR(ENOMEM);
            const char *trace = getenv("PROBOOK_VIDEO_TRACE");
            if (trace && !strcmp(trace, "1"))
                fprintf(stderr, "probook_scratch %zu\n", size);
        }
        nv.buf[1] = *scratch;
        nv.data[1] = (*scratch)->data;
    }
    return vulkan_transfer_frame(hwfc, &nv, src, 0, dst, retry);
}
