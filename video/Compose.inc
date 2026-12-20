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

void SetupComposition()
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

    VkDescriptorImageInfo images[] = {
        {nullptr, View(output, VK_FORMAT_R8_UNORM, VK_IMAGE_ASPECT_PLANE_0_BIT,
            VK_IMAGE_USAGE_SAMPLED_BIT), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {nullptr, View(output, VK_FORMAT_R8G8_UNORM, VK_IMAGE_ASPECT_PLANE_1_BIT,
            VK_IMAGE_USAGE_SAMPLED_BIT), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {nullptr, View(canvas, ci.format, VK_IMAGE_ASPECT_COLOR_BIT,
            VK_IMAGE_USAGE_STORAGE_BIT), VK_IMAGE_LAYOUT_GENERAL}
    };
    VkDescriptorBufferInfo rows{readback, 0, height*sizeof(uint32_t)};
    VkDescriptorSetLayoutBinding bindings[4]{};
    VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}
    };
    for (unsigned i = 0; i < 4; i++)
        bindings[i] = {i, sizes[i ? i-1 : 0].type, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dci.bindingCount = 4;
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
    UpdateDescriptorSets(device, 4, writes, 0, nullptr);

    VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT, 0, 2*sizeof(uint32_t)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &layout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &push;
    CHECK(CreatePipelineLayout(device, &pl, nullptr, &pipelineLayout));
    cleanup.actions.emplace_back([this]{ DestroyPipelineLayout(device, pipelineLayout, nullptr); });
    VkShaderModuleCreateInfo sc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sc.codeSize = sizeof(pb_compose);
    sc.pCode = pb_compose;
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

VkCommandBuffer Compose(uint32_t number)
{
    const auto cmd = Begin(1);
    Transition(cmd, output, VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1);
    Transition(cmd, canvas, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 1);
    CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout, 0, 1, &descriptors, 0, nullptr);
    uint32_t push[2] = {(number+1)*(width-192)/4, 0};
    CmdPushConstants(cmd, pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), push);
    CmdDispatch(cmd, (width+15)/16, (height+7)/8, 1);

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
