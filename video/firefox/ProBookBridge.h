// SPDX-License-Identifier: LGPL-2.1-or-later
// Optional second Vulkan device in Firefox's decoder process. Its consumer
// samples the decoder allocation, never an intermediate NV12 image.
#include "libavutil/ProBookWire.h"

typedef struct PBBridge {
    AVBufferRef *device, *pool;
    PBWire slots[PB_SLOTS];
    AVFrame *views[PB_SLOTS];
} PBBridge;

static void pb_bridge_init(AVCodecContext *c)
{
    c->internal->pb_bridge = av_mallocz(sizeof(PBBridge));
}

static void pb_bridge_reset(PBBridge *b)
{
    for (int i = 0; i < PB_SLOTS; ++i)
        av_frame_free(&b->views[i]);
    memset(b->slots, 0, sizeof(b->slots));
    av_buffer_unref(&b->pool);
}

static void pb_bridge_free(PBBridge **ptr)
{
    PBBridge *b = *ptr;
    if (!b)
        return;
    pb_bridge_reset(b);
    av_buffer_unref(&b->device);
    av_freep(ptr);
}

static int pb_bridge_prepare(PBBridge *b, const AVHWFramesContext *src)
{
    if (b->pool) {
        AVHWFramesContext *pool = (AVHWFramesContext *)b->pool->data;
        if (pool->width == src->width && pool->height == src->height)
            return 0;
        pb_bridge_reset(b);
    }
    if (!b->device && av_hwdevice_ctx_create(&b->device, AV_HWDEVICE_TYPE_VULKAN,
                                              "AMD", NULL, 0) < 0)
        return AVERROR(ENOSYS);
    b->pool = av_hwframe_ctx_alloc(b->device);
    if (!b->pool)
        return AVERROR(ENOMEM);
    AVHWFramesContext *pool = (AVHWFramesContext *)b->pool->data;
    pool->width = src->width;
    pool->height = src->height;
    pool->format = AV_PIX_FMT_VULKAN;
    pool->sw_format = AV_PIX_FMT_NV12;
    ((AVVulkanFramesContext *)pool->hwctx)->usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    int ret = av_hwframe_ctx_init(b->pool);
    if (ret < 0)
        av_buffer_unref(&b->pool);
    return ret;
}

// Return ENOSYS only while the decoder still owns its frame. After external
// handoff, a failed ownership transition must abort the frame.
static int pb_bridge_route(AVCodecContext *c, AVFrame *dst, AVFrame *src)
{
    PBBridge *b = c->internal->pb_bridge;
    AVHWFramesContext *from = (AVHWFramesContext *)src->hw_frames_ctx->data;
    if (from->sw_format != AV_PIX_FMT_NV12 ||
        !(((AVVulkanFramesContext *)from->hwctx)->usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) ||
        pb_bridge_prepare(b, from) < 0)
        return AVERROR(ENOSYS);

    PBWire wire;
    int fds[2];
    int ret = av_probook_export(src, &wire, fds, b->slots);
    // A failed queue submission is not an unsupported format.
    if (ret < 0 && ret != AVERROR(ENOSYS))
        ret = AVERROR_EXTERNAL;
    if (ret >= 0) {
        const unsigned slot = wire.serial % PB_SLOTS;
        AVFrame **view = &b->views[slot];
        if (wire.reuse) {
            ret = *view ? av_probook_resume(*view, &wire) : AVERROR(EINVAL);
        } else {
            av_frame_free(view);
            memset(&b->slots[slot], 0, sizeof(PBWire));
            *view = av_frame_alloc();
            if (*view && ((*view)->hw_frames_ctx = av_buffer_ref(b->pool)))
                ret = av_probook_import(*view, &wire, fds);
            else
                ret = AVERROR(ENOMEM);
        }
        if (ret < 0) {
            // Unsupported imports are recoverable only before the consumer
            // acquired the image. Check the timeline before trying locally.
            ret = av_probook_cancel_export(src, wire.timeline) < 0 ?
                AVERROR_EXTERNAL : AVERROR(ENOSYS);
        } else {
            uint64_t released;
            ret = pb_route(c, dst, *view);
            if (av_probook_release(*view, &released) < 0 ||
                av_probook_reclaim(src, released) < 0)
                ret = AVERROR_EXTERNAL;
            else if (ret == AVERROR(ENOSYS))
                ret = AVERROR_EXTERNAL; // dst may already be allocated
            if (ret >= 0 && pb_switch("PROBOOK_VIDEO_TRACE"))
                fprintf(stderr, "probook_bridge %s\n", wire.reuse ? "reuse" : "import");
            if (pb_cacheable(&wire))
                b->slots[slot] = wire;
            else
                av_frame_free(view);
        }
    }
    for (int i = 0; i < 2; i++)
        if (fds[i] >= 0)
            close(fds[i]);
    return ret;
}

static int pb_output(AVCodecContext *c, AVFrame *dst, AVFrame *src)
{
    if (c->internal->pb_bridge && src->hw_frames_ctx) {
        int ret = pb_bridge_route(c, dst, src);
        if (ret != AVERROR(ENOSYS))
            return ret;
        pb_bridge_free(&c->internal->pb_bridge);
        if (pb_switch("PROBOOK_VIDEO_TRACE"))
            fprintf(stderr, "probook_bridge fallback\n");
    }
    return pb_route(c, dst, src);
}
