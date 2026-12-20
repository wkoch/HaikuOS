// Methods of Decoder. The decoded planes are sampled in place, and the
// RGBA image stays device-local. Only the per-row verification data is mapped.
VkImageView View(VkImage image, VkFormat fmt, VkImageAspectFlags aspect, VkImageUsageFlags usage)
{
    VkImageViewUsageCreateInfo use{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, nullptr, usage};
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &use};
    vi.image = image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = {aspect, 0, 1, 0, 1};
    VkImageView view{};
    CHECK(CreateImageView(device, &vi, nullptr, &view));
    cleanup.actions.emplace_back([this,view]{ DestroyImageView(device, view, nullptr); });
    return view;
}

void SetupCanvas()
{
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = VK_FORMAT_R8G8B8A8_UNORM;
    ci.extent = {width, height, 1};
    ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    CHECK(CreateImage(device, &ci, nullptr, &canvas));
    cleanup.actions.emplace_back([this]{ DestroyImage(device, canvas, nullptr); });
    VkMemoryRequirements req{};
    GetImageMemoryRequirements(device, canvas, &req);
    VkDeviceMemory mem = Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    std::iter_swap(cleanup.actions.end()-2, cleanup.actions.end()-1);
    CHECK(BindImageMemory(device, canvas, mem, 0));

    canvasView = View(canvas, ci.format, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_USAGE_STORAGE_BIT);
}

// The native test keeps one output image. A decoder backed by an external
// frame pool supplies the two plane views again after each completed fence.
void BindVideo(VkImage image)
{
    VkDescriptorImageInfo images[2]{};
    VkWriteDescriptorSet writes[2]{};
    for (uint32_t i = 0; i < 2; ++i) {
        auto view = View(image, i ? VK_FORMAT_R8G8_UNORM : VK_FORMAT_R8_UNORM,
            i ? VK_IMAGE_ASPECT_PLANE_1_BIT : VK_IMAGE_ASPECT_PLANE_0_BIT,
            VK_IMAGE_USAGE_SAMPLED_BIT);
        images[i] = {nullptr, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptors, i, 0,
            1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &images[i], nullptr, nullptr};
    }
    UpdateDescriptorSets(device, 2, writes, 0, nullptr);
}

void SetupComposition()
{
    if (present) {
        for (auto image : target.images)
            target.views.push_back(View(image, VK_FORMAT_B8G8R8A8_UNORM,
                VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_USAGE_STORAGE_BIT));
    } else {
        SetupCanvas();
    }
    VkDescriptorImageInfo images[3]{};
    images[2] = {nullptr, canvasView, VK_IMAGE_LAYOUT_GENERAL};
    VkDescriptorBufferInfo rows{readback, 0, height*sizeof(uint32_t)};
    VkDescriptorSetLayoutBinding bindings[4]{};
    VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}
    };
    for (unsigned i = 0; i < 4; i++)
        bindings[i] = {i, sizes[i ? i-1 : 0].type, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dci.bindingCount = present ? 3 : 4;
    dci.pBindings = bindings;
    VkDescriptorSetLayout layout{};
    CHECK(CreateDescriptorSetLayout(device, &dci, nullptr, &layout));
    cleanup.actions.emplace_back([this,layout]{ DestroyDescriptorSetLayout(device, layout, nullptr); });
    VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pci.maxSets = 1;
    pci.poolSizeCount = 3;
    pci.pPoolSizes = sizes;
    VkDescriptorPool pool{};
    CHECK(CreateDescriptorPool(device, &pci, nullptr, &pool));
    cleanup.actions.emplace_back([this,pool]{ DestroyDescriptorPool(device, pool, nullptr); });
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pool, 1, &layout};
    CHECK(AllocateDescriptorSets(device, &alloc, &descriptors));
    VkWriteDescriptorSet writes[4]{};
    for (unsigned i = 0; i < 4; i++)
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptors, i, 0,
            1, bindings[i].descriptorType, i < 3 ? &images[i] : nullptr, i == 3 ? &rows : nullptr, nullptr};
    if (!present)
        UpdateDescriptorSets(device, 2, writes + 2, 0, nullptr);
    if (output)
        BindVideo(output);

    VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT, 0, 4*sizeof(uint32_t)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &layout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &push;
    CHECK(CreatePipelineLayout(device, &pl, nullptr, &pipelineLayout));
    cleanup.actions.emplace_back([this]{ DestroyPipelineLayout(device, pipelineLayout, nullptr); });
    VkShaderModuleCreateInfo sc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sc.codeSize = present ? sizeof(pb_compose_present) : sizeof(pb_compose);
    sc.pCode = present ? pb_compose_present : pb_compose;
    VkShaderModule shader{};
    CHECK(CreateShaderModule(device, &sc, nullptr, &shader));
    cleanup.actions.emplace_back([this,shader]{ DestroyShaderModule(device, shader, nullptr); });
    VkComputePipelineCreateInfo compute{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    compute.layout = pipelineLayout;
    compute.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
        VK_SHADER_STAGE_COMPUTE_BIT, shader, "main", nullptr};
    CHECK(CreateComputePipelines(device, nullptr, 1, &compute, nullptr, &pipeline));
    cleanup.actions.emplace_back([this]{ DestroyPipeline(device, pipeline, nullptr); });
}

VkCommandBuffer Compose(uint32_t number,
    VkImageLayout layout = VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR,
    uint32_t srcWidth = width, uint32_t srcHeight = height)
{
    if (present) {
        // The preceding frame has completed before updating this set.
        canvas = target.images[target.current];
        VkDescriptorImageInfo dst{nullptr, target.views[target.current], VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptors,
            2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dst, nullptr, nullptr};
        UpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }
    const auto cmd = Begin(1);
    Transition(cmd, output, layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1);
    Transition(cmd, canvas, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 1);
    CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout, 0, 1, &descriptors, 0, nullptr);
    const auto size = target.extent;
    uint32_t push[4] = {(number+1)*(size.width-192)/4, 0, srcWidth, srcHeight};
    CmdPushConstants(cmd, pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), push);
    CmdDispatch(cmd, (size.width+15)/16, (size.height+7)/8, 1);
    if (present) {
        Transition(cmd, canvas, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 1);
        CHECK(EndCommandBuffer(cmd));
        return cmd;
    }

    Transition(cmd, canvas, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, 1);
    push[1] = 1;
    CmdPushConstants(cmd, pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), push);
    CmdDispatch(cmd, 1, (height+127)/128, 1);
    VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &barrier;
    CmdPipelineBarrier2(cmd, &dep);
    CHECK(EndCommandBuffer(cmd));
    return cmd;
}
