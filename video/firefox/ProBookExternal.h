// SPDX-License-Identifier: LGPL-2.1-or-later
// Private FFmpeg diagnostic. Only maps frames from our own allocation pool.
// The two devices share a physical adapter and a timeline, never a VkImage.
static int pb_same_gpu(VulkanDevicePriv *a, VulkanDevicePriv *b)
{
    VkPhysicalDeviceIDProperties id[2] = {
        { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES },
        { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES },
    };
    VkPhysicalDeviceProperties2 props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    props.pNext = &id[0];
    a->vkctx.vkfn.GetPhysicalDeviceProperties2(a->p.phys_dev, &props);
    props.pNext = &id[1];
    b->vkctx.vkfn.GetPhysicalDeviceProperties2(b->p.phys_dev, &props);
    return !memcmp(id[0].deviceUUID, id[1].deviceUUID, VK_UUID_SIZE) &&
           !memcmp(id[0].driverUUID, id[1].driverUUID, VK_UUID_SIZE);
}

static void pb_return_frame(AVHWFramesContext *dest, AVVkFrame *view,
                            AVHWFramesContext *source, AVVkFrame *original)
{
    VulkanFramesPriv *fp = dest->hwctx, *from = source->hwctx;
    int err = prepare_frame(dest, &fp->compute_exec, view, PREP_MODE_EXTERNAL_EXPORT);
    if (err >= 0) {
        original->sem_value[0] = view->sem_value[0];
        err = prepare_frame(source, &from->compute_exec, original, PREP_MODE_EXTERNAL_IMPORT);
    }
    if (err < 0) {
        // An unmap callback cannot return an error. Invalidate the source
        // so the diagnostic stops before giving the decoder another packet.
        original->internal->pb_export = 0;
        original->layout[0] = VK_IMAGE_LAYOUT_UNDEFINED;
        av_log(source, AV_LOG_ERROR, "Failed to reclaim shared Vulkan image: %d\n", err);
    }
}

static void pb_unmap(AVHWFramesContext *dest, HWMapDescriptor *map)
{
    AVHWFramesContext *source = (AVHWFramesContext *)map->source->hw_frames_ctx->data;
    AVVkFrame *original = (AVVkFrame *)map->source->data[0];
    pb_return_frame(dest, map->priv, source, original);
    vulkan_frame_free(dest, map->priv);
}

// The caller exclusively owns this non-DPB output until it unrefs the view.
// Do not expose this path to generic FFmpeg callers or the YUV fallback.
static int pb_external(AVHWFramesContext *source, AVFrame *dst, const AVFrame *src, int flags)
{
    if (flags != (AV_HWFRAME_MAP_READ | AV_HWFRAME_MAP_DIRECT) ||
        !dst->hw_frames_ctx || !src->data[0] || !src->buf[0])
        return AVERROR(ENOSYS);
    AVHWFramesContext *dest = (AVHWFramesContext *)dst->hw_frames_ctx->data;
    if (dest->format != AV_PIX_FMT_VULKAN || dest->sw_format != AV_PIX_FMT_NV12 ||
        source->sw_format != AV_PIX_FMT_NV12 ||
        dest->width != source->width || dest->height != source->height)
        return AVERROR(ENOSYS);
    VulkanDevicePriv *a = source->device_ctx->hwctx, *b = dest->device_ctx->hwctx;
    VulkanFramesPriv *fp = source->hwctx, *to = dest->hwctx;
    AVVulkanFramesContext *vk = &fp->p;
    AVVkFrame *f = (AVVkFrame *)src->data[0], *v = NULL;
    FFVulkanFunctions *out = &a->vkctx.vkfn, *in = &b->vkctx.vkfn;
    const uint64_t exts = FF_VK_EXT_EXTERNAL_FD_MEMORY | FF_VK_EXT_EXTERNAL_FD_SEM;
    if (a->p.act_dev == b->p.act_dev || (a->vkctx.extensions & b->vkctx.extensions & exts) != exts ||
        !out->GetMemoryFdKHR || !out->GetSemaphoreFdKHR || !in->ImportSemaphoreFdKHR ||
        !f->internal || !f->internal->pb_export || f->img[1] || vk->nb_layers != 1 ||
        vk->tiling != VK_IMAGE_TILING_OPTIMAL || vk->format[0] != to->p.format[0] ||
        !(vk->usage & VK_IMAGE_USAGE_SAMPLED_BIT) ||
        (vk->usage & VK_IMAGE_USAGE_VIDEO_DECODE_DPB_BIT_KHR) ||
        a->nb_img_qfs != b->nb_img_qfs || memcmp(a->img_qfs,b->img_qfs,a->nb_img_qfs*sizeof(*a->img_qfs)) ||
        !pb_same_gpu(a,b))
        return AVERROR(ENOSYS);

    VkExternalMemoryImageCreateInfo ei = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .pNext = vk->create_pnext, .handleTypes = f->internal->pb_export,
    };
    int ret = create_frame(dest, &v, vk->tiling, vk->usage, vk->img_flags, 1, &ei);
    if (ret < 0)
        return ret;
    int fd = -1;
    ret = AVERROR_EXTERNAL;
    if (out->GetMemoryFdKHR(a->p.act_dev, &(VkMemoryGetFdInfoKHR){
            .sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, .memory = f->mem[0],
            .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT,
        }, &fd) != VK_SUCCESS)
        goto fail;
    VkMemoryDedicatedAllocateInfo dedicated = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = v->img[0],
    };
    VkImportMemoryFdInfoKHR imp = {
        .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR,
        .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, .fd = fd,
        .pNext = f->internal->pb_dedicated ? &dedicated : NULL,
    };
    if (in->AllocateMemory(b->p.act_dev, &(VkMemoryAllocateInfo){
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp,
            .memoryTypeIndex = f->internal->pb_memory_type, .allocationSize = f->size[0],
        }, b->p.alloc, &v->mem[0]) != VK_SUCCESS)
        goto fail;
    fd = -1; // Successful imports consume their descriptors.
    v->size[0] = f->size[0];
    v->flags = f->flags;
    if (in->BindImageMemory2(b->p.act_dev, 1, &(VkBindImageMemoryInfo){
            .sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO,
            .image = v->img[0], .memory = v->mem[0],
        }) != VK_SUCCESS)
        goto fail;
    if (out->GetSemaphoreFdKHR(a->p.act_dev, &(VkSemaphoreGetFdInfoKHR){
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, .semaphore = f->sem[0],
            .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT,
        }, &fd) != VK_SUCCESS)
        goto fail;
    if (in->ImportSemaphoreFdKHR(b->p.act_dev, &(VkImportSemaphoreFdInfoKHR){
            .sType = VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR,
            .semaphore = v->sem[0], .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT,
            .fd = fd,
        }) != VK_SUCCESS)
        goto fail;
    fd = -1;
    ret = prepare_frame(source, &fp->compute_exec, f, PREP_MODE_EXTERNAL_EXPORT);
    if (ret < 0)
        goto fail;
    v->sem_value[0] = f->sem_value[0];
    v->layout[0] = VK_IMAGE_LAYOUT_GENERAL;
    v->queue_family[0] = VK_QUEUE_FAMILY_EXTERNAL;
    ret = prepare_frame(dest, &to->compute_exec, v, PREP_MODE_EXTERNAL_IMPORT);
    if (ret < 0) {
        prepare_frame(source, &fp->compute_exec, f, PREP_MODE_EXTERNAL_IMPORT);
        goto fail;
    }
    ret = ff_hwframe_map_create(dst->hw_frames_ctx, dst, src, pb_unmap, v);
    if (ret < 0) {
        pb_return_frame(dest, v, source, f);
        goto fail;
    }
    dst->data[0] = (uint8_t *)v;
    dst->width = src->width;
    dst->height = src->height;
    return 0;
fail:
    if (fd >= 0)
        close(fd);
    vulkan_frame_free(dest, v);
    return ret;
}
