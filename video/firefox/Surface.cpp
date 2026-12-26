// Standalone consumer for the Firefox build of FFmpeg. Use only with local
// test vectors. FFmpeg owns the device, the NV12 images and their timelines.
// One decoder thread and one consumer submit serially on this device.
#define PROBOOK_EXTERNAL_VIDEO
#include "../Decode.cpp"
#include "Transport.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/md5.h>
#include <libavutil/hwcontext_vulkan.h>
}

namespace {
struct SurfaceConsumer : Decoder {
    PFN_vkGetDeviceQueue2 getQueue{};
    PFN_vkFreeCommandBuffers freeCommands{};
    PFN_vkResetFences resetFences{};
    VkFence fence{};

    void Attach(AVVulkanDeviceContext& vk)
    {
#define LOAD(fn) fn = reinterpret_cast<PFN_vk##fn>(vk.get_proc_addr(vk.inst, "vk" #fn)); REQUIRE(fn);
        ENTRY_POINTS(LOAD)
        SURFACE_FUNCTIONS(LOAD)
#undef LOAD
        REQUIRE(SelectDevice(vk.inst) == vk.phys_dev);
        REQUIRE(vk.device_features.features.shaderStorageImageWriteWithoutFormat);
        gpu = vk.phys_dev;
        device = vk.act_dev;
        present = compose = true;
        getQueue = reinterpret_cast<PFN_vkGetDeviceQueue2>(GetDeviceProcAddr(device, "vkGetDeviceQueue2"));
        freeCommands = reinterpret_cast<PFN_vkFreeCommandBuffers>(GetDeviceProcAddr(device, "vkFreeCommandBuffers"));
        resetFences = reinterpret_cast<PFN_vkResetFences>(GetDeviceProcAddr(device, "vkResetFences"));
        REQUIRE(getQueue && freeCommands && resetFences);
        auto enabled = [](const char* const* names, int n, const char* name) {
            for (int i = 0; i < n; ++i)
                if (!strcmp(name, names[i])) return true;
            return false;
        };
        REQUIRE(enabled(vk.enabled_inst_extensions, vk.nb_enabled_inst_extensions, "VK_KHR_surface") &&
            enabled(vk.enabled_inst_extensions, vk.nb_enabled_inst_extensions, "VK_EXT_headless_surface") &&
            enabled(vk.enabled_dev_extensions, vk.nb_enabled_dev_extensions, "VK_KHR_swapchain"));
        target.Create(vk.inst, cleanup);
        for (int i = 0; i < vk.nb_qf; ++i) {
            if (!(vk.qf[i].flags & VK_QUEUE_COMPUTE_BIT)) continue;
            VkBool32 supported{};
            CHECK(GetPhysicalDeviceSurfaceSupportKHR(gpu, vk.qf[i].idx, target.surface, &supported));
            if (!supported) continue;
            families[1] = vk.qf[i].idx;
            break;
        }
        REQUIRE(families[1] != ~0u);
        VkDeviceQueueInfo2 qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2, nullptr, vk.queue_flags, families[1], 0};
        getQueue(device, &qi, &queues[1]);
        REQUIRE(queues[1]);
        target.Setup(gpu, device, families[1], cleanup);
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, families[1]};
        CHECK(CreateCommandPool(device, &ci, nullptr, &pools[1]));
        cleanup.actions.emplace_back([this]{ DestroyCommandPool(device, pools[1], nullptr); });
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        CHECK(CreateFence(device, &fi, nullptr, &fence));
        cleanup.actions.emplace_back([this]{ DestroyFence(device, fence, nullptr); });
        SetupComposition();
    }

    void Display(AVFrame& frame, unsigned index)
    {
        REQUIRE(frame.format == AV_PIX_FMT_VULKAN && frame.hw_frames_ctx && frame.data[0]);
        auto* fc = reinterpret_cast<AVHWFramesContext*>(frame.hw_frames_ctx->data);
        auto* vk = static_cast<AVVulkanFramesContext*>(fc->hwctx);
        auto* src = reinterpret_cast<AVVkFrame*>(frame.data[0]);
        REQUIRE(static_cast<AVVulkanDeviceContext*>(fc->device_ctx->hwctx)->act_dev == device);
        REQUIRE(fc->sw_format == AV_PIX_FMT_NV12 && vk->format[0] == format &&
            !src->img[1] && src->sem[0] && (vk->usage & VK_IMAGE_USAGE_SAMPLED_BIT) &&
            (vk->img_flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT));
        REQUIRE(frame.width > 0 && frame.width <= fc->width && frame.height > 0 &&
            frame.height <= fc->height && !frame.crop_top && !frame.crop_left &&
            !frame.crop_bottom && !frame.crop_right);
        target.Acquire(device);
        const auto mark = cleanup.actions.size();
        output = src->img[0];
        BindVideo(output);
        VkCommandBuffer cmd{};
        {
            vk->lock_frame(fc, src);
            Resources release;
            release.actions.emplace_back([=]{ vk->unlock_frame(fc, src); });
            REQUIRE(src->queue_family[0] == VK_QUEUE_FAMILY_IGNORED ||
                src->queue_family[0] == families[1]);
            REQUIRE(src->layout[0] != VK_IMAGE_LAYOUT_UNDEFINED && src->sem_value[0] != UINT64_MAX);
            cmd = Compose(index % 4, src->layout[0], frame.width, frame.height);
            VkSemaphore waits[] = {target.acquired, src->sem[0]};
            VkSemaphore signals[] = {target.rendered[target.current], src->sem[0]};
            uint64_t before[] = {0, src->sem_value[0]}, after[] = {0, src->sem_value[0]+1};
            VkPipelineStageFlags stages[] = {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT};
            VkTimelineSemaphoreSubmitInfo timeline{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO,
                nullptr, 2, before, 2, after};
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO, &timeline,
                2, waits, stages, 1, &cmd, 2, signals};
            CHECK(QueueSubmit(queues[1], 1, &submit, fence));
            src->layout[0] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            src->access[0] = VK_ACCESS_2_SHADER_READ_BIT;
            src->sem_value[0] = after[1];
        }
        target.Present(queues[1]);
        CHECK(WaitForFences(device, 1, &fence, VK_TRUE, 3000000000ULL));
        CHECK(resetFences(device, 1, &fence));
        freeCommands(device, pools[1], 1, &cmd);
        // Retire both views before av_frame_unref can recycle the image.
        while (cleanup.actions.size() > mark) {
            cleanup.actions.back()();
            cleanup.actions.pop_back();
        }
    }
};

AVPixelFormat hardware(AVCodecContext*, const AVPixelFormat* formats)
{
    for (; *formats != AV_PIX_FMT_NONE; ++formats)
        if (*formats == AV_PIX_FMT_VULKAN) return *formats;
    return AV_PIX_FMT_NONE;
}

// Only the private libavutil implements this direct, read-only mapping.
// Keep the producer frame alive and inaccessible until the consumer fence.
struct SharedFrames {
    AVBufferRef* device{};
    AVBufferRef* pool{};
    AVFrame* view = av_frame_alloc();

    ~SharedFrames()
    {
        av_frame_free(&view);
        av_buffer_unref(&pool);
        av_buffer_unref(&device);
    }

    void Prepare(int width, int height)
    {
        REQUIRE(view && !view->hw_frames_ctx && width > 0 && height > 0 &&
            width <= 8192 && height <= 8192);
        auto* dest = pool ? reinterpret_cast<AVHWFramesContext*>(pool->data) : nullptr;
        if (!dest || dest->width != width || dest->height != height) {
            av_buffer_unref(&pool);
            pool = av_hwframe_ctx_alloc(device);
            REQUIRE(pool);
            dest = reinterpret_cast<AVHWFramesContext*>(pool->data);
            dest->format = AV_PIX_FMT_VULKAN;
            dest->sw_format = AV_PIX_FMT_NV12;
            dest->width = width;
            dest->height = height;
            static_cast<AVVulkanFramesContext*>(dest->hwctx)->usage = VK_IMAGE_USAGE_SAMPLED_BIT;
            REQUIRE(av_hwframe_ctx_init(pool) >= 0);
        }
        view->format = AV_PIX_FMT_VULKAN;
        view->hw_frames_ctx = av_buffer_ref(pool);
        REQUIRE(view->hw_frames_ctx);
    }

    AVFrame& Map(AVFrame& frame)
    {
        REQUIRE(frame.format == AV_PIX_FMT_VULKAN && frame.hw_frames_ctx && view);
        auto* source = reinterpret_cast<AVHWFramesContext*>(frame.hw_frames_ctx->data);
        Prepare(source->width, source->height);
        int rc = av_hwframe_map(view, &frame, AV_HWFRAME_MAP_READ | AV_HWFRAME_MAP_DIRECT);
        if (rc < 0) fprintf(stderr, "External mapping failed %d\n", rc);
        REQUIRE(rc >= 0 && view->data[0] && view->data[0] != frame.data[0]);
        return *view;
    }
};

// Separate correctness run. Never download a texture during presentation.
void CheckPixels(AVFrame& mapped)
{
    AVFrame* pixels = av_frame_alloc();
    AVMD5* digest = av_md5_alloc();
    Resources cleanup;
    cleanup.actions.emplace_back([&]{
        av_frame_free(&pixels);
        av_free(digest);
    });
    REQUIRE(pixels && digest);
    pixels->format = AV_PIX_FMT_YUV420P;
    pixels->width = mapped.width;
    pixels->height = mapped.height;
    REQUIRE(av_frame_get_buffer(pixels, 64) >= 0);
    REQUIRE(av_hwframe_transfer_data(pixels, &mapped, 0) >= 0);
    av_md5_init(digest);
    for (int plane = 0; plane < 3; ++plane) {
        const int rows = plane ? (mapped.height+1)/2 : mapped.height;
        const int bytes = plane ? (mapped.width+1)/2 : mapped.width;
        for (int y = 0; y < rows; ++y)
            av_md5_update(digest, pixels->data[plane] + y*pixels->linesize[plane], bytes);
    }
    unsigned char result[16];
    av_md5_final(digest, result);
    for (auto b : result) printf("%02x", b);
    puts("");
}

// Linux benchmark only. Both processes inherit the same environment.
bool CacheEnabled()
{
#ifdef __HAIKU__
    return true;
#else
    static const bool enabled = !getenv("PROBOOK_SURFACE_FRESH");
    return enabled;
#endif
}

struct Slots {
    PBWire description[PB_SLOTS]{};
    AVFrame* views[PB_SLOTS]{};
    int width{}, height{};

    Slots() = default;
    Slots(const Slots&) = delete;
    Slots& operator=(const Slots&) = delete;
    ~Slots() { Reset(); }
    void Reset()
    {
        for (auto& view : views) av_frame_free(&view);
        memset(description, 0, sizeof(description));
    }
    void Resize(int w, int h)
    {
        if (w != width || h != height) {
            Reset();
            width = w;
            height = h;
        }
    }
};

void Submit(int channel, AVFrame& frame, unsigned index, Slots& slots)
{
    transport::Handles handles;
    PBWire wire;
    IPC_CHECK(frame.hw_frames_ctx);
    auto* source = reinterpret_cast<AVHWFramesContext*>(frame.hw_frames_ctx->data);
    slots.Resize(source->width, source->height);
    IPC_CHECK(av_probook_export(&frame, &wire, handles.fd, slots.description) >= 0);
    wire.index = index;
    transport::Send(channel, wire, handles);
    transport::Ack ack{};
    transport::Transfer(channel, &ack, sizeof(ack), false);
    IPC_CHECK(ack.index == index && ack.timeline > wire.timeline &&
        av_probook_reclaim(&frame, ack.timeline) >= 0);
    if (CacheEnabled() && pb_cacheable(&wire))
        slots.description[wire.serial % PB_SLOTS] = wire;
}

void CreateAvDevice(AVBufferRef** device)
{
    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "instance_extensions", "VK_KHR_surface+VK_EXT_headless_surface", 0);
    av_dict_set(&opts, "device_extensions", "VK_KHR_swapchain", 0);
    int ret = av_hwdevice_ctx_create(device, AV_HWDEVICE_TYPE_VULKAN, "AMD", opts, 0);
    av_dict_free(&opts);
    REQUIRE(ret >= 0);
}

void Consume(int channel, bool verify)
{
#ifdef __HAIKU__
    BApplication app("application/x-vnd.probook-surface");
    REQUIRE(app.InitCheck() == B_OK);
#endif
    SharedFrames external;
    CreateAvDevice(&external.device);
    SurfaceConsumer consumer;
    auto* hw = reinterpret_cast<AVHWDeviceContext*>(external.device->data);
    if (!verify) consumer.Attach(*static_cast<AVVulkanDeviceContext*>(hw->hwctx));
    Slots slots;
    unsigned index = 0, reused = 0;
    for (;;) {
        PBWire wire;
        transport::Handles handles;
        if (!transport::Receive(channel, wire, handles)) break;
        IPC_CHECK(wire.version == 2 && wire.serial && wire.index == index &&
            wire.coded_width <= 8192 && wire.coded_height <= 8192);
        slots.Resize(wire.coded_width, wire.coded_height);
        const auto slot = wire.serial % PB_SLOTS;
        const bool retain = CacheEnabled() && pb_cacheable(&wire);
        AVFrame*& cached = slots.views[slot];
        if (wire.reuse) {
            IPC_CHECK(retain && cached && pb_matches(&slots.description[slot], &wire));
            IPC_CHECK(av_probook_resume(cached, &wire) >= 0);
            ++reused;
        } else {
            if (retain) av_frame_free(&cached);
            external.Prepare(wire.coded_width, wire.coded_height);
            IPC_CHECK(av_probook_import(external.view, &wire, handles.fd) >= 0);
            if (retain) {
                cached = av_frame_alloc();
                IPC_CHECK(cached);
                av_frame_move_ref(cached, external.view);
                slots.description[slot] = wire;
            }
        }
        auto& frame = retain ? *cached : *external.view;
        if (!verify) consumer.Display(frame, index);
        printf("%lld %dx%d", (long long)frame.pts, frame.width, frame.height);
        if (verify) {
            putchar(' ');
            CheckPixels(frame);
        } else putchar('\n');
        transport::Ack ack{index++, 0};
        IPC_CHECK(av_probook_release(&frame, &ack.timeline) >= 0);
        if (!retain) av_frame_unref(external.view);
        transport::Transfer(channel, &ack, sizeof(ack), true);
    }
    IPC_CHECK(index > 0);
    fprintf(stderr, "surface_cache frames=%u imports=%u reuse=%u descriptors=%u\n",
        index, index-reused, reused, 2*(index-reused));
}

void Play(const char* name, bool shared, bool verify, int channel = -1)
{
    const AVCodec* codec = avcodec_find_decoder_by_name(name);
    REQUIRE(codec);
    auto* c = avcodec_alloc_context3(codec);
    auto* frame = av_frame_alloc();
    auto* packet = av_packet_alloc();
#ifdef __HAIKU__
    char dir[128];
    snprintf(dir, sizeof(dir), "/system/data/probook/video/%s", name);
    REQUIRE(chdir(dir) == 0);
    FILE* input = fopen("packets", "rb");
#else
    FILE* input = stdin;
#endif
    FILE* sizes = fopen("sizes", "r");
    Resources release;
    release.actions.emplace_back([&]{
        if (sizes) fclose(sizes);
        if (input && input != stdin) fclose(input);
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&c);
    });
    REQUIRE(c && frame && packet && sizes && input);
    // For IPC let Firefox's private decoder choose and own its device.
    // Only the local presentation cases need a swapchain on this device.
    if (channel < 0) {
        CreateAvDevice(&c->hw_device_ctx);
        c->get_format = hardware;
    }
    c->thread_count = 1;
    REQUIRE(avcodec_open2(c, codec, nullptr) >= 0);
    REQUIRE(c->hw_device_ctx);
    auto* hw = reinterpret_cast<AVHWDeviceContext*>(c->hw_device_ctx->data);
    SharedFrames external;
    if (shared) {
        CreateAvDevice(&external.device);
        hw = reinterpret_cast<AVHWDeviceContext*>(external.device->data);
    }
    SurfaceConsumer consumer;
    if (!verify && channel < 0) consumer.Attach(*static_cast<AVVulkanDeviceContext*>(hw->hwctx));
    unsigned index = 0;
    Slots slots;
    auto receive = [&] {
        int ret;
        // The flags entry point exposes the original Vulkan AVFrame before
        // the private compatibility wrapper materializes Gecko's YUV planes.
        while ((ret = channel >= 0 ? avcodec_receive_frame_flags(c, frame, 0)
                                   : avcodec_receive_frame(c, frame)) >= 0) {
            if (channel >= 0) {
                REQUIRE(frame->format == AV_PIX_FMT_VULKAN && frame->hw_frames_ctx);
                Submit(channel, *frame, index++, slots);
                av_frame_unref(frame);
                continue;
            }
            auto& inputFrame = shared ? external.Map(*frame) : *frame;
            if (verify) {
                printf("%lld %dx%d ", (long long)frame->pts, frame->width, frame->height);
                CheckPixels(inputFrame);
            } else {
                consumer.Display(inputFrame, index);
            }
            ++index;
            if (shared) {
                av_frame_unref(external.view);
                // The unmap callback must return ownership before reuse.
                auto* original = reinterpret_cast<AVVkFrame*>(frame->data[0]);
                REQUIRE(original->layout[0] == VK_IMAGE_LAYOUT_GENERAL &&
                    original->queue_family[0] != VK_QUEUE_FAMILY_EXTERNAL);
            }
            if (!verify) printf("%lld %dx%d\n", (long long)frame->pts, frame->width, frame->height);
            av_frame_unref(frame);
        }
        return ret;
    };
    char line[512];
    while (fgets(line, sizeof(line), sizes)) {
        if (line[0] == '#') continue;
        long long dts, pts;
        int size;
        REQUIRE(sscanf(line, "0,%lld,%lld,%*d,%d", &dts, &pts, &size) == 3 &&
            size > 0 && size <= 16777216 && av_new_packet(packet, size) >= 0 &&
            fread(packet->data, 1, size, input) == size_t(size));
        packet->dts = dts;
        packet->pts = pts;
        REQUIRE(avcodec_send_packet(c, packet) >= 0 && receive() == AVERROR(EAGAIN));
        av_packet_unref(packet);
    }
    REQUIRE(fgetc(input) == EOF && avcodec_send_packet(c, nullptr) == 0 &&
        receive() == AVERROR_EOF && index > 0);
#ifdef __HAIKU__
    REQUIRE(index == 60);
    if (!verify) printf("surface_result %s frames=%u fifo=ok readback=0 shared=%d ipc=%d\n", name, index, shared, channel >= 0);
#endif
}
} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && !strcmp(argv[1], "--ipc-check")) return transport::SelfTest();
    const char* mode = argc == 3 ? argv[2] : "";
    const bool ipc = !strcmp(mode, "--ipc") || !strcmp(mode, "--verify-ipc");
    const bool shared = !strcmp(mode, "--shared") || !strcmp(mode, "--verify-shared");
    const bool verify = !strncmp(mode, "--verify-", 9);
    if ((!shared && !ipc && argc != 2) || (strcmp(argv[1], "vp9") &&
        strcmp(argv[1], "h264") && strcmp(argv[1], "hevc"))) return 2;
#ifdef __HAIKU__
    if (access("/dev/dri/renderD128", F_OK)) {
        puts("surface_result unavailable");
        return 77;
    }
#endif
    if (ipc) return transport::Run(
        [&](int channel) { Play(argv[1], false, verify, channel); },
        [&](int channel) { Consume(channel, verify); });
#ifdef __HAIKU__
    BApplication app("application/x-vnd.probook-surface");
    if (app.InitCheck() != B_OK) return 1;
#endif
    try {
        Play(argv[1], shared, verify);
        return 0;
    } catch (int code) {
        return code;
    }
}
