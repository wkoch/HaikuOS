// SPDX-License-Identifier: LGPL-2.1-or-later
// Included by libavcodec/avcodec.c in Firefox's private FFmpeg build only.
#include "libavutil/hwcontext_vulkan.h"
#include <unistd.h>
#include <time.h>
#include <pthread.h>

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

static int pb_buffer(AVCodecContext *c, AVFrame *frame, int flags)
{
    if (c->hw_frames_ctx || frame->format == AV_PIX_FMT_VULKAN)
        return avcodec_default_get_buffer2(c, frame, flags);
    return c->internal->pb_buffer(c, frame, flags);
}

static int64_t pb_time(clockid_t clock)
{
    struct timespec ts;
    if (clock_gettime(clock, &ts)) return -1;
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec/1000;
}

// Only managed contexts participate. Keep a bounded, process-local hold per
// codec. No frame contents, URLs or user identifiers are recorded.
static pthread_mutex_t pb_guard_lock = PTHREAD_MUTEX_INITIALIZER;
static PBHold pb_holds[3];

static int pb_fixed(void)
{
    return pb_switch("PROBOOK_VIDEO_FIXED") || pb_switch("PROBOOK_VIDEO_CPU_SPLIT")
        || pb_switch("PROBOOK_VIDEO_STAGE");
}

static int pb_hold(AVCodecContext *c, int w, int h, int record)
{
    int64_t now = pb_time(CLOCK_MONOTONIC);
    if (now < 0 || w <= 0 || h <= 0) return 0;
    PBHold *hold = &pb_holds[c->codec_id == AV_CODEC_ID_H264 ? 0 :
                            c->codec_id == AV_CODEC_ID_HEVC ? 1 : 2];
    pthread_mutex_lock(&pb_guard_lock);
    if (record)
        *hold = (PBHold){ c->codec_id, w, h, now + 30000000 };
    int skip = pb_held(hold, c->codec_id, w, h, now);
    pthread_mutex_unlock(&pb_guard_lock);
    if (skip && pb_switch("PROBOOK_VIDEO_TRACE"))
        fprintf(stderr, "probook_guard %s %dx%d\n", record ? "stall" : "software", w, h);
    return skip;
}

static void pb_open(AVCodecContext *c)
{
    AVBufferRef *device = NULL;
    if (!pb_codec(c->codec_id) || c->hw_device_ctx || c->hw_frames_ctx ||
        pb_switch("PROBOOK_VIDEO_SOFTWARE") || access("/dev/dri/renderD128", F_OK))
        return;
    if (!pb_fixed() && pb_hold(c, c->width, c->height, 0))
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
    c->internal->pb_format = c->get_format;
    c->get_format = pb_choose;
    c->internal->pb_buffer = c->get_buffer2;
    c->get_buffer2 = pb_buffer;
    c->thread_type &= ~FF_THREAD_FRAME;
}

// Request the final planes through Gecko's software allocator. The callback
// uses opaque and may fall back to FFmpeg's software pool. Only the local
// view has software dimensions and format. Decoder reference frames stay on
// the GPU. Frame threads are disabled for this context.
static int pb_download(AVCodecContext *c, AVFrame *dst, AVFrame *src, int cpu, int *used)
{
    if (!src->hw_frames_ctx || src->width <= 0 || src->height <= 0 ||
        src->width > 16384 || src->height > 16384)
        return AVERROR_INVALIDDATA;
    const AVHWFramesContext *hw = (const AVHWFramesContext *)src->hw_frames_ctx->data;
    const int w = AV_CEIL_RSHIFT(src->width, 1);
    const int h = AV_CEIL_RSHIFT(src->height, 1);
    if (hw->sw_format != AV_PIX_FMT_NV12 && hw->sw_format != AV_PIX_FMT_YUV420P)
        return AVERROR(ENOSYS);

    AVCodecContext view = *c;
    view.hw_frames_ctx = view.hw_device_ctx = NULL;
    view.get_buffer2 = c->internal->pb_buffer;
    view.pix_fmt = dst->format = AV_PIX_FMT_YUV420P;
    view.coded_width = view.width = dst->width = src->width;
    view.coded_height = view.height = dst->height = src->height;
    int ret = view.get_buffer2(&view, dst, 0);
    if (ret < 0)
        return ret;
    if (dst->width != src->width || dst->height != src->height ||
        dst->format != AV_PIX_FMT_YUV420P || !dst->buf[0] || !dst->data[0] ||
        !dst->data[1] || !dst->data[2] || dst->linesize[0] < src->width ||
        dst->linesize[1] < w || dst->linesize[2] < w)
        return AVERROR_INVALIDDATA;
    if (hw->sw_format == AV_PIX_FMT_YUV420P)
        return av_hwframe_transfer_data(dst, src, 0);

    const int adaptive = cpu < 0;
    if (adaptive)
        cpu = pb_plan(&c->internal->pb_adaptive, src->width, src->height,
                      dst->linesize[0], dst->linesize[1], dst->linesize[2]);
    if (!dst->buf[1] && !cpu) {
        ret = av_hwframe_transfer_data(dst, src, 0);
        if (ret != AVERROR(ENOSYS))
            return ret;
    }

    if (adaptive && !cpu)
        pb_unavailable(&c->internal->pb_adaptive);
    *used = PB_CPU;
    // Point the NV12 transfer directly at the final luma plane. Only UV
    // needs scratch storage. Keep both buffers referenced through the wait.
    const int stride = FFALIGN(2*w, 64);
    const size_t size = (size_t)stride * h;
    AVBufferRef **scratch = &c->internal->pb_uv;
    if (!*scratch || (*scratch)->size != size || !av_buffer_is_writable(*scratch)) {
        av_buffer_unref(scratch);
        *scratch = av_buffer_alloc(size);
        if (!*scratch)
            return AVERROR(ENOMEM);
        if (pb_switch("PROBOOK_VIDEO_TRACE"))
            fprintf(stderr, "probook_scratch %zu\n", size);
    }
    AVFrame *nv = av_frame_alloc();
    if (!nv)
        return AVERROR(ENOMEM);
    nv->width = src->width;
    nv->height = src->height;
    nv->format = AV_PIX_FMT_NV12;
    nv->buf[0] = av_buffer_ref(dst->buf[0]);
    nv->buf[1] = av_buffer_ref(*scratch);
    if (!nv->buf[0] || !nv->buf[1]) {
        av_frame_free(&nv);
        return AVERROR(ENOMEM);
    }
    nv->data[0] = dst->data[0];
    nv->linesize[0] = dst->linesize[0];
    nv->data[1] = nv->buf[1]->data;
    nv->linesize[1] = stride;
    ret = av_hwframe_transfer_data(nv, src, 0);
    if (ret >= 0) {
        for (int y = 0; y < h; ++y) {
            const uint8_t *uv = nv->data[1] + (size_t)y * stride;
            uint8_t *u = dst->data[1] + (size_t)y * dst->linesize[1];
            uint8_t *v = dst->data[2] + (size_t)y * dst->linesize[2];
            for (int x = 0; x < w; ++x) {
                u[x] = uv[2*x];
                v[x] = uv[2*x+1];
            }
        }
    }
    av_frame_free(&nv);
    return ret;
}

static int pb_route(AVCodecContext *c, AVFrame *dst, AVFrame *src)
{
    int cpu = pb_switch("PROBOOK_VIDEO_CPU_SPLIT");
    const AVHWFramesContext *hw = src->hw_frames_ctx ?
        (const AVHWFramesContext *)src->hw_frames_ctx->data : NULL;
    int used = PB_GPU;
    if (pb_fixed() ||
        !hw || hw->sw_format != AV_PIX_FMT_NV12)
        return pb_download(c, dst, src, cpu, &used);
    PBAdaptive *s = &c->internal->pb_adaptive;
    int trace = pb_switch("PROBOOK_VIDEO_TRACE");
    int64_t start = pb_time(CLOCK_MONOTONIC);
    int64_t active = pb_time(CLOCK_THREAD_CPUTIME_ID);
    int ret = pb_download(c, dst, src, -1, &used);
    if (ret < 0) {
        if (ret == AVERROR_EXTERNAL) pb_hold(c, src->width, src->height, 1);
        return ret;
    }
    int64_t finish = pb_time(CLOCK_THREAD_CPUTIME_ID);
    int64_t stop = pb_time(CLOCK_MONOTONIC);
    if (active < 0 || start < 0 || finish < active || stop < start ||
        stop-start > UINT32_MAX || finish-active > UINT32_MAX)
        return ret;
    if (trace)
        fprintf(stderr, "probook_cost %s wall_us=%u cpu_us=%u\n",
                used ? "cpu" : "gpu", (unsigned)(stop-start), (unsigned)(finish-active));
    if (pb_stalled(s, stop-start))
        pb_hold(c, src->width, src->height, 1);
    if (pb_observe(s, used, stop-start, finish-active) && trace) {
        fprintf(stderr, "probook_choice %s gpu_us=%u/%u cpu_us=%u/%u\n",
            s->winner ? "cpu" : "gpu", s->wall[0][4], s->cpu[0][4],
            s->wall[1][4], s->cpu[1][4]);
    }
    return ret;
}

static int pb_receive(AVCodecContext *c, AVFrame *frame)
{
    // Gecko's Vulkan decoder owns its device and its frame allocator. Leave
    // this surface intact for CreateImageVulkan and the compositor.
    const int native = frame->format == AV_PIX_FMT_VULKAN && c->get_format != pb_choose;
    const int accelerated = frame->format == AV_PIX_FMT_VULKAN && !native;
    if (accelerated) {
        AVFrame *host = av_frame_alloc();
        int ret = host ? pb_route(c, host, frame) : AVERROR(ENOMEM);
        if (ret >= 0 && pb_switch("PROBOOK_VIDEO_TRACE"))
            fprintf(stderr, "probook_output %s\n",
                    host->buf[1] ? "planes" : "single");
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
                native ? "gecko" : accelerated ? "vulkan" : "software", frame->width, frame->height,
                av_get_pix_fmt_name(frame->format));
    return 0;
}
