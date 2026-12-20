// SPDX-License-Identifier: LGPL-2.1-or-later
// Included by libavcodec/avcodec.c in Firefox's private FFmpeg build only.
#include "libavutil/hwcontext_vulkan.h"
#include <unistd.h>

static int pb_switch(const char *key)
{
    const char *value = getenv(key);
    return value && !strcmp(value, "1");
}

static int pb_codec(enum AVCodecID id)
{
    return id == AV_CODEC_ID_H264 || id == AV_CODEC_ID_HEVC || id == AV_CODEC_ID_VP9;
}

static enum AVPixelFormat pb_choose(AVCodecContext *c, const enum AVPixelFormat *formats)
{
    enum AVPixelFormat software = AV_PIX_FMT_NONE;
    for (; *formats != AV_PIX_FMT_NONE; ++formats) {
        if (*formats == AV_PIX_FMT_VULKAN && c->sw_pix_fmt == AV_PIX_FMT_YUV420P)
            return *formats;
        const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(*formats);
        if (desc && !(desc->flags & AV_PIX_FMT_FLAG_HWACCEL))
            software = *formats;
    }
    // FFmpeg removes a failed hardware format before retrying this callback.
    return software;
}

static void pb_open(AVCodecContext *c)
{
    AVBufferRef *device = NULL;
    if (!pb_codec(c->codec_id) || c->hw_device_ctx || c->hw_frames_ctx ||
        pb_switch("PROBOOK_VIDEO_SOFTWARE") || access("/dev/dri/renderD128", F_OK))
        return;
    if (av_hwdevice_ctx_create(&device, AV_HWDEVICE_TYPE_VULKAN, "AMD", NULL, 0) < 0)
        return;
    const AVHWDeviceContext *hw = (const AVHWDeviceContext *)device->data;
    const AVVulkanDeviceContext *vk = hw->hwctx;
    PFN_vkGetPhysicalDeviceProperties props =
        (PFN_vkGetPhysicalDeviceProperties)vk->get_proc_addr(vk->inst, "vkGetPhysicalDeviceProperties");
    VkPhysicalDeviceProperties p = {0};
    if (props)
        props(vk->phys_dev, &p);
    if (p.vendorID != 0x1002 || (p.deviceID != 0x1636
#ifndef __HAIKU__
        && p.deviceID != 0x7550
#endif
        ) || (p.deviceType != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU &&
              p.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)) {
        av_buffer_unref(&device);
        return;
    }
    c->hw_device_ctx = device;
    c->get_format = pb_choose;
    // Gecko's software allocator associates each buffer with an ImageWrapper.
    // Never mix that allocator with ordinary host buffers after a format change.
    c->get_buffer2 = avcodec_default_get_buffer2;
    c->thread_type &= ~FF_THREAD_FRAME;
}

// Keep FFmpeg's downloaded luma plane and split only the interleaved chroma.
// The browser's non-GTK CreateImage path expects three CPU-accessible planes.
static int pb_split(AVFrame *host)
{
    const int w = AV_CEIL_RSHIFT(host->width, 1);
    const int h = AV_CEIL_RSHIFT(host->height, 1);
    const int stride = FFALIGN(w, 32);
    if (host->format == AV_PIX_FMT_YUV420P)
        return 0;
    if (host->format != AV_PIX_FMT_NV12 || w <= 0 || h <= 0 || w > 8192 || h > 8192 ||
        !host->data[0] || !host->data[1] || host->linesize[1] < 2*w || host->buf[2])
        return AVERROR_INVALIDDATA;
    const size_t plane = (size_t)stride * h + 64;
    AVBufferRef *chroma = av_buffer_alloc(2*plane);
    if (!chroma)
        return AVERROR(ENOMEM);
    for (int y = 0; y < h; ++y) {
        const uint8_t *src = host->data[1] + (ptrdiff_t)y * host->linesize[1];
        uint8_t *u = chroma->data + (size_t)y * stride;
        uint8_t *v = u + plane;
        for (int x = 0; x < w; ++x) {
            u[x] = src[2*x];
            v[x] = src[2*x+1];
        }
    }
    av_buffer_unref(&host->buf[1]);
    host->buf[1] = chroma;
    host->data[1] = chroma->data;
    host->data[2] = chroma->data + plane;
    host->linesize[1] = host->linesize[2] = stride;
    host->format = AV_PIX_FMT_YUV420P;
    return 0;
}

static int pb_receive(AVCodecContext *c, AVFrame *frame)
{
    const int accelerated = frame->format == AV_PIX_FMT_VULKAN && c->get_format == pb_choose;
    if (accelerated) {
        AVFrame *host = av_frame_alloc();
        int ret = host ? av_hwframe_transfer_data(host, frame, 0) : AVERROR(ENOMEM);
        if (ret >= 0)
            ret = pb_split(host);
        if (ret >= 0)
            ret = av_frame_copy_props(host, frame);
        av_frame_unref(frame);
        if (ret < 0) {
            av_frame_free(&host);
            return ret;
        }
        av_frame_move_ref(frame, host);
        av_frame_free(&host);
    }
    if (pb_codec(c->codec_id) && pb_switch("PROBOOK_VIDEO_TRACE"))
        fprintf(stderr, "probook_ffmpeg %s %s %dx%d %s\n", avcodec_get_name(c->codec_id),
                accelerated ? "vulkan" : "software", frame->width, frame->height,
                av_get_pix_fmt_name(frame->format));
    return 0;
}
