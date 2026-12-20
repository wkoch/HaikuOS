// Vulkan Video test for Renoir and the Linux validation card.
// Fixed progressive H.264 stream. No network or external bitstreams. WSI is opt-in.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#ifdef __HAIKU__
#include <Application.h>
#include <Autolock.h>
#include <DirectWindow.h>
#include <View.h>
#include <vulkan/vulkan_haiku.h>
#endif
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
#include <functional>
#include <vector>

namespace {
constexpr uint32_t width = 1920, height = 1080, coded = 1088;
constexpr size_t bytes = width * height * 3 / 2;
constexpr VkFormat format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
struct Frame { const uint8_t* data; size_t size; uint32_t crc, composed; };
#include "Scroll.h"
#include "compose.h"
#include "compose_present.h"

#define ENTRY_POINTS(X) \
    X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) X(GetPhysicalDeviceMemoryProperties) \
    X(GetPhysicalDeviceQueueFamilyProperties2) X(EnumerateDeviceExtensionProperties) \
    X(CreateDevice) X(DestroyDevice) X(DeviceWaitIdle) X(GetDeviceQueue) \
    X(GetPhysicalDeviceVideoCapabilitiesKHR) X(GetPhysicalDeviceVideoFormatPropertiesKHR) \
    X(CreateVideoSessionKHR) X(DestroyVideoSessionKHR) X(GetVideoSessionMemoryRequirementsKHR) \
    X(BindVideoSessionMemoryKHR) X(CreateVideoSessionParametersKHR) X(DestroyVideoSessionParametersKHR) \
    X(CreateCommandPool) X(DestroyCommandPool) X(AllocateCommandBuffers) X(BeginCommandBuffer) \
    X(EndCommandBuffer) X(CmdPipelineBarrier2) X(CmdBeginVideoCodingKHR) X(CmdControlVideoCodingKHR) \
    X(CmdDecodeVideoKHR) X(CmdEndVideoCodingKHR) X(CmdCopyImageToBuffer) \
    X(AllocateMemory) X(FreeMemory) X(MapMemory) X(UnmapMemory) \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) \
    X(CreateImageView) X(DestroyImageView) X(CreateBuffer) X(DestroyBuffer) \
    X(GetBufferMemoryRequirements) X(BindBufferMemory) X(CreateSemaphore) X(DestroySemaphore) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) \
    X(DestroyDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) \
    X(CreatePipelineLayout) X(DestroyPipelineLayout) X(CreateShaderModule) X(DestroyShaderModule) \
    X(CreateComputePipelines) X(DestroyPipeline) X(CmdBindDescriptorSets) X(CmdBindPipeline) \
    X(CmdPushConstants) X(CmdDispatch) \
    X(CreateFence) X(DestroyFence) X(QueueSubmit) X(WaitForFences)

#define DECLARE(fn) PFN_vk##fn fn = nullptr;
ENTRY_POINTS(DECLARE)
#undef DECLARE
#define CHECK(call) do { VkResult rc = (call); if (rc != VK_SUCCESS) { \
    fprintf(stderr, "Vulkan line %d result %d\n", __LINE__, int(rc)); throw 1; } } while (0)
#define REQUIRE(condition) do { if (!(condition)) { \
    fprintf(stderr, "Unsupported at line %d\n", __LINE__); throw 77; } } while (0)

struct Resources {
    std::vector<std::function<void()>> actions;
    ~Resources() {
        while (!actions.empty()) {
            actions.back()();
            actions.pop_back();
        }
    }
};

#include "Present.inc"

struct Decoder {
    Presentation target;
    bool present = false;
    Resources cleanup;
    VkPhysicalDevice gpu{};
    uint32_t deviceID = 0;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDevice device{};
    uint32_t families[2] = {~0u, ~0u};
    VkQueue queues[2]{};
    VkCommandPool pools[2]{};
    VkVideoDecodeH264ProfileInfoKHR h264{VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_PROFILE_INFO_KHR};
    VkVideoProfileInfoKHR profile{VK_STRUCTURE_TYPE_VIDEO_PROFILE_INFO_KHR, &h264};
    VkVideoProfileListInfoKHR profiles{VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR, nullptr, 1, &profile};
    VkVideoSessionKHR session{};
    VkVideoSessionParametersKHR params{};
    VkImage output{}, dpb{};
    VkVideoPictureResourceInfoKHR pictures[3]{};
    VkBuffer source{}, readback{};
    uint8_t *input{}, *pixels{};
    VkDeviceSize alignment{};
    bool pending = false, compose = false;
    VkImage canvas{};
    VkImageView canvasView{};
    VkDescriptorSet descriptors{};
    VkPipelineLayout pipelineLayout{};
    VkPipeline pipeline{};

    ~Decoder() { if (pending || (present && device)) DeviceWaitIdle(device); }

    VkPhysicalDevice SelectDevice(VkInstance instance)
    {
        uint32_t n = 0;
        CHECK(EnumeratePhysicalDevices(instance, &n, nullptr));
        REQUIRE(n);
        std::vector<VkPhysicalDevice> list(n);
        CHECK(EnumeratePhysicalDevices(instance, &n, list.data()));
        for (auto candidate : list) {
            VkPhysicalDeviceProperties p{};
            GetPhysicalDeviceProperties(candidate, &p);
            if (p.vendorID != 0x1002 || p.apiVersion < VK_API_VERSION_1_3
                || (p.deviceType != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
                    && p.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU))
                continue;
            if (p.deviceID != 0x1636
#ifndef __HAIKU__
                && p.deviceID != 0x7550
#endif
                ) continue;
            deviceID = p.deviceID;
            return candidate;
        }
        throw 77;
    }

    void Open(VkInstance instance)
    {
        uint32_t n = 0;
        gpu = SelectDevice(instance);
        printf("%s_device %04x\n", present ? "present" : compose ? "compose" : "video", deviceID);
        GetPhysicalDeviceMemoryProperties(gpu, &memory);
        const char* extensions[] = {"VK_KHR_video_queue", "VK_KHR_video_decode_queue",
            "VK_KHR_video_decode_h264", "VK_KHR_swapchain"};
        CHECK(EnumerateDeviceExtensionProperties(gpu, nullptr, &n, nullptr));
        std::vector<VkExtensionProperties> props(n);
        CHECK(EnumerateDeviceExtensionProperties(gpu, nullptr, &n, props.data()));
        const uint32_t extensionCount = present ? 4 : 3;
        for (uint32_t ext = 0; ext < extensionCount; ++ext) {
            const char* name = extensions[ext];
            bool found = false;
            for (const auto& p : props) found |= !strcmp(name, p.extensionName);
            REQUIRE(found);
        }
        GetPhysicalDeviceQueueFamilyProperties2(gpu, &n, nullptr);
        std::vector<VkQueueFamilyVideoPropertiesKHR> video(n);
        std::vector<VkQueueFamilyProperties2> q(n);
        for (uint32_t i = 0; i < n; ++i) {
            video[i].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR;
            q[i] = {VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2, &video[i]};
        }
        GetPhysicalDeviceQueueFamilyProperties2(gpu, &n, q.data());
        for (uint32_t i = 0; i < n; ++i) {
            const auto flags = q[i].queueFamilyProperties.queueFlags;
            if ((flags & VK_QUEUE_VIDEO_DECODE_BIT_KHR)
                && (video[i].videoCodecOperations & VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR))
                families[0] = i;
            if ((flags & VK_QUEUE_GRAPHICS_BIT) && (!compose || (flags & VK_QUEUE_COMPUTE_BIT))) families[1] = i;
        }
        REQUIRE(families[0] != ~0u && families[1] != ~0u && families[0] != families[1]);
        const float priority = 0.5f;
        VkDeviceQueueCreateInfo infos[2]{};
        for (int i = 0; i < 2; ++i)
            infos[i] = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, families[i], 1, &priority};
        VkPhysicalDeviceSynchronization2Features sync{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES};
        sync.synchronization2 = VK_TRUE;
        VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &sync};
        ci.queueCreateInfoCount = 2;
        ci.pQueueCreateInfos = infos;
        VkPhysicalDeviceFeatures features{};
        if (present) {
            VkPhysicalDeviceFeatures available{};
            GetPhysicalDeviceFeatures(gpu, &available);
            REQUIRE(available.shaderStorageImageWriteWithoutFormat);
            features.shaderStorageImageWriteWithoutFormat = VK_TRUE;
            ci.pEnabledFeatures = &features;
        }
        ci.enabledExtensionCount = extensionCount;
        ci.ppEnabledExtensionNames = extensions;
        CHECK(CreateDevice(gpu, &ci, nullptr, &device));
        cleanup.actions.emplace_back([this]{ DestroyDevice(device, nullptr); });
        for (int i = 0; i < 2; ++i) {
            GetDeviceQueue(device, families[i], 0, &queues[i]);
            VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, families[i]};
            CHECK(CreateCommandPool(device, &pool, nullptr, &pools[i]));
            cleanup.actions.emplace_back([this,i]{ DestroyCommandPool(device, pools[i], nullptr); });
        }
    }

    VkDeviceMemory Allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags flags)
    {
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if (!(req.memoryTypeBits & (1u << i))
                || (memory.memoryTypes[i].propertyFlags & flags) != flags)
                continue;
            VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, i};
            VkDeviceMemory mem{};
            CHECK(AllocateMemory(device, &alloc, nullptr, &mem));
            cleanup.actions.emplace_back([this,mem]{ FreeMemory(device, mem, nullptr); });
            return mem;
        }
        throw 77;
    }

    void Session()
    {
        h264.stdProfileIdc = STD_VIDEO_H264_PROFILE_IDC_BASELINE;
        h264.pictureLayout = VK_VIDEO_DECODE_H264_PICTURE_LAYOUT_PROGRESSIVE_KHR;
        profile.videoCodecOperation = VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR;
        profile.chromaSubsampling = VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR;
        profile.lumaBitDepth = profile.chromaBitDepth = VK_VIDEO_COMPONENT_BIT_DEPTH_8_BIT_KHR;
        VkVideoDecodeH264CapabilitiesKHR hc{VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_CAPABILITIES_KHR};
        VkVideoDecodeCapabilitiesKHR dc{VK_STRUCTURE_TYPE_VIDEO_DECODE_CAPABILITIES_KHR, &hc};
        VkVideoCapabilitiesKHR caps{VK_STRUCTURE_TYPE_VIDEO_CAPABILITIES_KHR, &dc};
        REQUIRE(GetPhysicalDeviceVideoCapabilitiesKHR(gpu, &profile, &caps) == VK_SUCCESS);
        REQUIRE((dc.flags & VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_DISTINCT_BIT_KHR)
            && hc.maxLevelIdc >= STD_VIDEO_H264_LEVEL_IDC_4_2
            && caps.maxDpbSlots >= 2 && caps.maxActiveReferencePictures >= 1
            && caps.minCodedExtent.width <= width && caps.minCodedExtent.height <= coded
            && caps.maxCodedExtent.width >= width && caps.maxCodedExtent.height >= coded);
        alignment = caps.minBitstreamBufferSizeAlignment;
        REQUIRE(alignment && alignment <= 65536);
        VkVideoSessionCreateInfoKHR ci{VK_STRUCTURE_TYPE_VIDEO_SESSION_CREATE_INFO_KHR};
        ci.queueFamilyIndex = families[0];
        ci.pVideoProfile = &profile;
        ci.pictureFormat = ci.referencePictureFormat = format;
        ci.maxCodedExtent = {width, coded};
        ci.maxDpbSlots = 2;
        ci.maxActiveReferencePictures = 1;
        ci.pStdHeaderVersion = &caps.stdHeaderVersion;
        CHECK(CreateVideoSessionKHR(device, &ci, nullptr, &session));
        // Destroy the session before its memory, even on partial allocation.
        uint32_t n = 0;
        try {
            CHECK(GetVideoSessionMemoryRequirementsKHR(device, session, &n, nullptr));
            std::vector<VkVideoSessionMemoryRequirementsKHR> requirements(n,
                {VK_STRUCTURE_TYPE_VIDEO_SESSION_MEMORY_REQUIREMENTS_KHR});
            CHECK(GetVideoSessionMemoryRequirementsKHR(device, session, &n, requirements.data()));
            std::vector<VkBindVideoSessionMemoryInfoKHR> binds;
            for (const auto& r : requirements) {
                VkBindVideoSessionMemoryInfoKHR b{VK_STRUCTURE_TYPE_BIND_VIDEO_SESSION_MEMORY_INFO_KHR};
                b.memoryBindIndex = r.memoryBindIndex;
                b.memorySize = r.memoryRequirements.size;
                b.memory = Allocate(r.memoryRequirements, 0);
                binds.push_back(b);
            }
            if (n) CHECK(BindVideoSessionMemoryKHR(device, session, n, binds.data()));
        } catch (...) {
            DestroyVideoSessionKHR(device, session, nullptr);
            throw;
        }
        cleanup.actions.emplace_back([this]{ DestroyVideoSessionKHR(device, session, nullptr); });

        // SPS/PPS for scroll.h264. Coded 120x68 macroblocks. Crop eight lines.
        StdVideoH264SequenceParameterSet sps{};
        sps.flags.constraint_set0_flag = sps.flags.constraint_set1_flag = 1;
        sps.flags.frame_mbs_only_flag = sps.flags.direct_8x8_inference_flag = 1;
        sps.flags.frame_cropping_flag = 1;
        sps.frame_crop_bottom_offset = 4;
        sps.profile_idc = h264.stdProfileIdc;
        sps.level_idc = STD_VIDEO_H264_LEVEL_IDC_4_2;
        sps.chroma_format_idc = STD_VIDEO_H264_CHROMA_FORMAT_IDC_420;
        sps.pic_order_cnt_type = STD_VIDEO_H264_POC_TYPE_2;
        sps.max_num_ref_frames = 1;
        sps.pic_width_in_mbs_minus1 = width / 16 - 1;
        sps.pic_height_in_map_units_minus1 = coded / 16 - 1;
        StdVideoH264PictureParameterSet pps{};
        pps.pic_init_qp_minus26 = -8;
        pps.chroma_qp_index_offset = pps.second_chroma_qp_index_offset = -2;
        pps.flags.deblocking_filter_control_present_flag = 1;
        VkVideoDecodeH264SessionParametersAddInfoKHR add{
            VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_SESSION_PARAMETERS_ADD_INFO_KHR,
            nullptr, 1, &sps, 1, &pps};
        VkVideoDecodeH264SessionParametersCreateInfoKHR codec{
            VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_SESSION_PARAMETERS_CREATE_INFO_KHR,
            nullptr, 1, 1, &add};
        VkVideoSessionParametersCreateInfoKHR pc{VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR, &codec};
        pc.videoSession = session;
        CHECK(CreateVideoSessionParametersKHR(device, &pc, nullptr, &params));
        cleanup.actions.emplace_back([this]{ DestroyVideoSessionParametersKHR(device, params, nullptr); });
    }

    uint8_t* Buffer(VkBuffer& buffer, bool stream)
    {
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.pNext = stream ? &profiles : nullptr;
        ci.usage = stream ? VK_BUFFER_USAGE_VIDEO_DECODE_SRC_BIT_KHR : VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        ci.size = stream ? 65536 : bytes;
        if (!stream && compose) {
            ci.size = height*sizeof(uint32_t);
            ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        }
        CHECK(CreateBuffer(device, &ci, nullptr, &buffer));
        cleanup.actions.emplace_back([this,buffer]{ DestroyBuffer(device, buffer, nullptr); });
        VkMemoryRequirements req{};
        GetBufferMemoryRequirements(device, buffer, &req);
        VkDeviceMemory mem = Allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        std::iter_swap(cleanup.actions.end()-2, cleanup.actions.end()-1);
        CHECK(BindBufferMemory(device, buffer, mem, 0));
        void* data{};
        CHECK(MapMemory(device, mem, 0, ci.size, 0, &data));
        cleanup.actions.emplace_back([this,mem]{ UnmapMemory(device, mem); });
        return static_cast<uint8_t*>(data);
    }

    void Image(VkImage& image, bool reference)
    {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &profiles};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {width, coded, 1};
        ci.mipLevels = 1;
        ci.arrayLayers = reference ? 2 : 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.usage = reference ? VK_IMAGE_USAGE_VIDEO_DECODE_DPB_BIT_KHR
            : VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (!reference) {
            if (compose) {
                ci.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
                ci.usage = VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR | VK_IMAGE_USAGE_SAMPLED_BIT;
            }
            ci.sharingMode = VK_SHARING_MODE_CONCURRENT;
            ci.queueFamilyIndexCount = 2;
            ci.pQueueFamilyIndices = families;
        }
        VkPhysicalDeviceVideoFormatInfoKHR info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_FORMAT_INFO_KHR, &profiles, ci.usage};
        uint32_t n = 0;
        CHECK(GetPhysicalDeviceVideoFormatPropertiesKHR(gpu, &info, &n, nullptr));
        std::vector<VkVideoFormatPropertiesKHR> options(n, {VK_STRUCTURE_TYPE_VIDEO_FORMAT_PROPERTIES_KHR});
        CHECK(GetPhysicalDeviceVideoFormatPropertiesKHR(gpu, &info, &n, options.data()));
        bool supported = false;
        for (const auto& option : options)
            supported |= option.format == format && option.imageTiling == ci.tiling
                && option.imageType == ci.imageType && (option.imageUsageFlags & ci.usage) == ci.usage;
        REQUIRE(supported);
        CHECK(CreateImage(device, &ci, nullptr, &image));
        cleanup.actions.emplace_back([this,image]{ DestroyImage(device, image, nullptr); });
        VkMemoryRequirements req{};
        GetImageMemoryRequirements(device, image, &req);
        VkDeviceMemory mem = Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        std::iter_swap(cleanup.actions.end()-2, cleanup.actions.end()-1);
        CHECK(BindImageMemory(device, image, mem, 0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        VkImageViewUsageCreateInfo use{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO};
        use.usage = VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR;
        if (compose && !reference) vi.pNext = &use;
        vi.image = image;
        vi.viewType = reference ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        vi.format = format;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, ci.arrayLayers};
        VkImageView view{};
        CHECK(CreateImageView(device, &vi, nullptr, &view));
        cleanup.actions.emplace_back([this,view]{ DestroyImageView(device, view, nullptr); });
        for (uint32_t i = 0; i < ci.arrayLayers; ++i)
            pictures[reference ? i : 2] = {VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR,
                nullptr, {0,0}, {width,coded}, i, view};
    }

    VkCommandBuffer Begin(int queue)
    {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            nullptr, pools[queue], VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        VkCommandBuffer cmd{};
        CHECK(AllocateCommandBuffers(device, &alloc, &cmd));
        VkCommandBufferBeginInfo start{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        start.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        CHECK(BeginCommandBuffer(cmd, &start));
        return cmd;
    }

    static void Transition(VkCommandBuffer cmd, VkImage image, VkImageLayout before,
        VkImageLayout after, uint32_t layers)
    {
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.oldLayout = before;
        barrier.newLayout = after;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers};
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &barrier;
        CmdPipelineBarrier2(cmd, &dep);
    }

    VkCommandBuffer Decode(int frame, size_t length)
    {
        const auto cmd = Begin(0);
        Transition(cmd, dpb, frame ? VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR : VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR, 2);
        // The previous transfer fence has completed, so old output can be discarded.
        Transition(cmd, output, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR, 1);

        StdVideoDecodeH264ReferenceInfo ref[2]{};
        VkVideoDecodeH264DpbSlotInfoKHR codecSlot[2]{};
        VkVideoReferenceSlotInfoKHR slots[2]{};
        for (int i = 0; i < 2; ++i) {
            int number = i ? (frame ? frame-1 : 0) : frame;
            ref[i].FrameNum = number;
            ref[i].PicOrderCnt[0] = ref[i].PicOrderCnt[1] = 2*number;
            codecSlot[i] = {VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_DPB_SLOT_INFO_KHR, nullptr, &ref[i]};
            slots[i] = {VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, &codecSlot[i],
                i ? number%2 : -1, &pictures[number%2]};
        }
        VkVideoBeginCodingInfoKHR begin{VK_STRUCTURE_TYPE_VIDEO_BEGIN_CODING_INFO_KHR};
        begin.videoSession = session;
        begin.videoSessionParameters = params;
        begin.referenceSlotCount = frame ? 2 : 1;
        begin.pReferenceSlots = slots;
        CmdBeginVideoCodingKHR(cmd, &begin);
        if (!frame) {
            VkVideoCodingControlInfoKHR reset{VK_STRUCTURE_TYPE_VIDEO_CODING_CONTROL_INFO_KHR};
            reset.flags = VK_VIDEO_CODING_CONTROL_RESET_BIT_KHR;
            CmdControlVideoCodingKHR(cmd, &reset);
        }
        StdVideoDecodeH264PictureInfo pic{};
        pic.flags.is_reference = 1;
        pic.flags.is_intra = pic.flags.IdrPicFlag = !frame;
        pic.frame_num = frame;
        pic.PicOrderCnt[0] = pic.PicOrderCnt[1] = 2*frame;
        const uint32_t offset = 0;
        VkVideoDecodeH264PictureInfoKHR codec{VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_PICTURE_INFO_KHR,
            nullptr, &pic, 1, &offset};
        VkVideoDecodeInfoKHR info{VK_STRUCTURE_TYPE_VIDEO_DECODE_INFO_KHR, &codec};
        info.srcBuffer = source;
        info.srcBufferRange = length;
        info.dstPictureResource = pictures[2];
        slots[0].slotIndex = frame%2;
        info.pSetupReferenceSlot = slots;
        info.referenceSlotCount = frame ? 1 : 0;
        info.pReferenceSlots = &slots[1];
        CmdDecodeVideoKHR(cmd, &info);
        VkVideoEndCodingInfoKHR end{VK_STRUCTURE_TYPE_VIDEO_END_CODING_INFO_KHR};
        CmdEndVideoCodingKHR(cmd, &end);
        CHECK(EndCommandBuffer(cmd));
        return cmd;
    }

    VkCommandBuffer Copy()
    {
        const auto cmd = Begin(1);
        Transition(cmd, output, VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 1);
        VkBufferImageCopy region[2]{};
        region[0].imageSubresource = {VK_IMAGE_ASPECT_PLANE_0_BIT, 0, 0, 1};
        region[0].imageExtent = {width,height,1};
        region[1].bufferOffset = width*height;
        region[1].imageSubresource = {VK_IMAGE_ASPECT_PLANE_1_BIT, 0, 0, 1};
        region[1].imageExtent = {width/2,height/2,1};
        CmdCopyImageToBuffer(cmd, output, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 2, region);
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr,
            VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT};
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &barrier;
        CmdPipelineBarrier2(cmd, &dep);
        CHECK(EndCommandBuffer(cmd));
        return cmd;
    }

#include "Compose.inc"

    void Test()
    {
        Session();
        Image(dpb, true);
        Image(output, false);
        input = Buffer(source, true);
        if (present)
            target.Setup(gpu, device, families[1], cleanup);
        else
            pixels = Buffer(readback, false);
        if (compose) SetupComposition();
        VkSemaphore ready{};
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        CHECK(CreateSemaphore(device, &si, nullptr, &ready));
        cleanup.actions.emplace_back([this,ready]{ DestroySemaphore(device, ready, nullptr); });
        uint32_t table[256]{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t v = i;
            for (int b = 0; b < 8; ++b) v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0u);
            table[i] = v;
        }
        int number = 0;
        for (auto frame : clip) {
            const size_t length = (frame.size + alignment-1) / alignment * alignment;
            REQUIRE(length <= 65536);
            memset(input, 0, length);
            memcpy(input, frame.data, frame.size);
            auto decode = Decode(number, length);
            if (present) target.Acquire(device);
            auto copy = compose ? Compose(number) : Copy();
            VkFence done{};
            VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            CHECK(CreateFence(device, &fi, nullptr, &done));
            cleanup.actions.emplace_back([this,done]{ DestroyFence(device, done, nullptr); });
            VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &decode;
            submit.signalSemaphoreCount = 1;
            submit.pSignalSemaphores = &ready;
            CHECK(QueueSubmit(queues[0], 1, &submit, VK_NULL_HANDLE));
            pending = true;
            VkPipelineStageFlags stages[] = {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT};
            VkSemaphore waits[] = {ready, target.acquired};
            submit.pCommandBuffers = &copy;
            submit.signalSemaphoreCount = present ? 1 : 0;
            submit.pSignalSemaphores = present ? &target.rendered[target.current] : nullptr;
            submit.waitSemaphoreCount = present ? 2 : 1;
            submit.pWaitSemaphores = waits;
            submit.pWaitDstStageMask = stages;
            CHECK(QueueSubmit(queues[1], 1, &submit, done));
            if (present) target.Present(queues[1]);
            CHECK(WaitForFences(device, 1, &done, VK_TRUE, 3000000000ULL));
            pending = false;
            if (present) {
#ifdef __HAIKU__
                // Leave each of the four diagnostic stills visible.
                snooze(350000);
#endif
                ++number;
                continue;
            }
            uint32_t crc = ~0u;
            const size_t lengthRead = compose ? height*sizeof(uint32_t) : bytes;
            const uint32_t expected = compose ? frame.composed : frame.crc;
            for (size_t i = 0; i < lengthRead; ++i) crc = table[(crc ^ pixels[i]) & 255] ^ (crc >> 8);
            if (~crc != expected) {
                fprintf(stderr, "Frame %d CRC %08x expected %08x\n", number, ~crc, expected);
                throw 1;
            }
            ++number;
        }
    }
    void ProbeCaps(VkInstance instance)
    {
        gpu = SelectDevice(instance);
        uint32_t n = 0;
        CHECK(EnumerateDeviceExtensionProperties(gpu, nullptr, &n, nullptr));
        std::vector<VkExtensionProperties> props(n);
        CHECK(EnumerateDeviceExtensionProperties(gpu, nullptr, &n, props.data()));
        auto hasExt = [&](const char* name) {
            for (const auto& p : props)
                if (!strcmp(name, p.extensionName))
                    return true;
            return false;
        };
        const bool hasQueue = hasExt("VK_KHR_video_queue") && hasExt("VK_KHR_video_decode_queue");
        GetPhysicalDeviceQueueFamilyProperties2(gpu, &n, nullptr);
        std::vector<VkQueueFamilyVideoPropertiesKHR> video(n);
        std::vector<VkQueueFamilyProperties2> q(n);
        for (uint32_t i = 0; i < n; ++i) {
            video[i].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR;
            q[i] = {VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2, hasQueue ? &video[i] : nullptr};
        }
        GetPhysicalDeviceQueueFamilyProperties2(gpu, &n, q.data());
        uint32_t ops = 0;
        for (uint32_t i = 0; hasQueue && i < n; ++i) {
            if (q[i].queueFamilyProperties.queueFlags & VK_QUEUE_VIDEO_DECODE_BIT_KHR)
                ops |= video[i].videoCodecOperations;
        }
        printf("video_caps_device %04x\n", deviceID);
        printf("video_caps h264=%u h265=%u vp9=%u av1=%u\n",
            unsigned(hasExt("VK_KHR_video_decode_h264") && (ops & VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR) != 0),
            unsigned(hasExt("VK_KHR_video_decode_h265") && (ops & VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR) != 0),
            unsigned(hasExt("VK_KHR_video_decode_vp9") && (ops & VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR) != 0),
            unsigned(hasExt("VK_KHR_video_decode_av1") && (ops & VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR) != 0));
    }
};

} // namespace

#ifndef PROBOOK_EXTERNAL_VIDEO
namespace {
void Run(bool libraryOnly, bool capsOnly, bool compose, bool present)
{
    Resources loader;
    void* handle = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    REQUIRE(handle);
    loader.actions.emplace_back([handle]{ dlclose(handle); });
    auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(handle, "vkGetInstanceProcAddr"));
    REQUIRE(get);
    auto create = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
    REQUIRE(create);
#ifdef __HAIKU__
    // Exercise the actual Haiku ICD even on the VM without a render node.
    void* driver = dlopen("/boot/system/lib/libvulkan_radeon.so", RTLD_NOW | RTLD_LOCAL);
    if (!driver) fprintf(stderr, "RADV: %s\n", dlerror());
    REQUIRE(driver);
    loader.actions.emplace_back([driver]{ dlclose(driver); });
    REQUIRE(dlsym(driver, "vk_icdGetInstanceProcAddr"));
#endif
    if (libraryOnly) return;
#ifdef __HAIKU__
    REQUIRE(access("/dev/dri/renderD128", F_OK) == 0);
#endif
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    const char* surfaceExtensions[] = {"VK_KHR_surface", "VK_EXT_headless_surface"};
    if (present) {
        ci.enabledExtensionCount = 2;
        ci.ppEnabledExtensionNames = surfaceExtensions;
    }
    VkInstance instance{};
    REQUIRE(create(&ci, nullptr, &instance) == VK_SUCCESS);
    auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(get(instance, "vkDestroyInstance"));
    REQUIRE(destroy);
    loader.actions.emplace_back([destroy,instance]{ destroy(instance, nullptr); });
#define LOAD(fn) fn = reinterpret_cast<PFN_vk##fn>(get(instance, "vk" #fn)); REQUIRE(fn);
    Decoder decoder;
    if (capsOnly) {
        // An ICD without the decode entry points may still enumerate queues.
        LOAD(EnumeratePhysicalDevices)
        LOAD(GetPhysicalDeviceProperties)
        LOAD(EnumerateDeviceExtensionProperties)
        LOAD(GetPhysicalDeviceQueueFamilyProperties2)
        decoder.ProbeCaps(instance);
        return;
    }
    ENTRY_POINTS(LOAD)
    if (present) {
        SURFACE_FUNCTIONS(LOAD)
        decoder.present = true;
        decoder.target.Create(instance, decoder.cleanup);
    }
#undef LOAD
    decoder.compose = compose;
    decoder.Open(instance);
    decoder.Test();
}
} // namespace

int main(int argc, char** argv)
{
#ifdef __HAIKU__
    if (argc == 2 && !strcmp(argv[1], "--window-check")) {
        BApplication app("application/x-vnd.probook-video");
        if (app.InitCheck() != B_OK) return 1;
        auto window = new VideoWindow;
        window->Show();
        if (!window->Lock()) return 1;
        auto view = window->view;
        view->SetHighColor(20, 210, 180);
        view->FillRect(view->Bounds());
        view->Sync();
        bool ok = view->Window() == window && view->Bounds().IntegerWidth() == 959
            && view->Bounds().IntegerHeight() == 539;
        window->Quit();
        if (ok) puts("present_window 960x540 ok");
        return ok ? 0 : 1;
    }
#endif
    bool library = argc == 2 && !strcmp(argv[1], "--library");
    bool caps = argc == 2 && !strcmp(argv[1], "--caps");
    bool present = argc == 2 && !strcmp(argv[1], "--present");
    bool compose = present || (argc == 2 && !strcmp(argv[1], "--compose"));
    if (!library && !caps && !compose && !(argc == 2 && !strcmp(argv[1], "--decode"))) return 2;
    try {
#ifdef __HAIKU__
        if (present) {
            BApplication application("application/x-vnd.probook-video");
            REQUIRE(application.InitCheck() == B_OK);
            Run(false, false, true, true);
        } else
#endif
            Run(library, caps, compose, present);
        if (library)
            puts("video_library ok");
        else if (present)
            puts("present_result h264 frames=4 fifo=ok readback=0");
        else if (compose)
            puts("compose_result h264 1920x1080 frames=4 rgba=ok readback=4320");
        else if (!caps)
            puts("video_decode h264 1920x1080 idr=1 p=3 nv12_crc=ok");
        return 0;
    } catch (int code) {
        if (library)
            puts("video_library unavailable");
        else if (present)
            puts(code == 77 ? "present_result unavailable" : "present_result failed");
        else if (compose)
            puts(code == 77 ? "compose_result unavailable" : "compose_result failed");
        else if (caps)
            puts(code == 77 ? "video_caps unavailable" : "video_caps failed");
        else
            puts(code == 77 ? "video_decode unavailable" : "video_decode failed");
        return code;
    }
}
#endif
