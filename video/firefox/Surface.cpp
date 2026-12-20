// Standalone consumer for the Firefox build of FFmpeg. Use only with local
// test vectors. FFmpeg owns the device, the NV12 images and their timelines.
// One decoder thread and one consumer submit serially on this device.
#define PROBOOK_EXTERNAL_VIDEO
#include "../Decode.cpp"
extern "C" {
#include <libavcodec/avcodec.h>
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

void Play(const char* name)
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
    AVDictionary* opts = nullptr;
    Resources release;
    release.actions.emplace_back([&]{
        av_dict_free(&opts);
        if (sizes) fclose(sizes);
        if (input && input != stdin) fclose(input);
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&c);
    });
    REQUIRE(c && frame && packet && sizes && input);
    av_dict_set(&opts, "instance_extensions", "VK_KHR_surface+VK_EXT_headless_surface", 0);
    av_dict_set(&opts, "device_extensions", "VK_KHR_swapchain", 0);
    REQUIRE(av_hwdevice_ctx_create(&c->hw_device_ctx, AV_HWDEVICE_TYPE_VULKAN, "AMD", opts, 0) >= 0);
    c->get_format = hardware;
    c->thread_count = 1;
    REQUIRE(avcodec_open2(c, codec, nullptr) >= 0);
    auto* hw = reinterpret_cast<AVHWDeviceContext*>(c->hw_device_ctx->data);
    SurfaceConsumer consumer;
    consumer.Attach(*static_cast<AVVulkanDeviceContext*>(hw->hwctx));
    unsigned index = 0;
    auto receive = [&] {
        int ret;
        while ((ret = avcodec_receive_frame(c, frame)) >= 0) {
            consumer.Display(*frame, index++);
            printf("%lld %dx%d\n", (long long)frame->pts, frame->width, frame->height);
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
    printf("surface_result %s frames=%u fifo=ok readback=0\n", name, index);
#endif
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2 || (strcmp(argv[1], "vp9") && strcmp(argv[1], "h264") &&
        strcmp(argv[1], "hevc"))) return 2;
#ifdef __HAIKU__
    BApplication app("application/x-vnd.probook-surface");
    if (app.InitCheck() != B_OK) return 1;
    if (access("/dev/dri/renderD128", F_OK)) {
        puts("surface_result unavailable");
        return 77;
    }
#endif
    try {
        Play(argv[1]);
        return 0;
    } catch (int code) {
        return code;
    }
}
