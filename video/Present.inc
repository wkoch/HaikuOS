// The Haiku port attaches a BView to VK_EXT_headless_surface. Linux uses
// the same presentation commands without creating a window on the host.
#define SURFACE_FUNCTIONS(X) \
    X(CreateHeadlessSurfaceEXT) X(DestroySurfaceKHR) X(GetPhysicalDeviceSurfaceSupportKHR) \
    X(GetPhysicalDeviceSurfaceCapabilitiesKHR) X(GetPhysicalDeviceSurfaceFormatsKHR) \
    X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(GetSwapchainImagesKHR) \
    X(AcquireNextImageKHR) X(QueuePresentKHR) X(GetPhysicalDeviceFeatures) \
    X(GetPhysicalDeviceFormatProperties) X(GetDeviceProcAddr)

#define DECLARE_SURFACE(fn) PFN_vk##fn fn = nullptr;
SURFACE_FUNCTIONS(DECLARE_SURFACE)
#undef DECLARE_SURFACE

#ifdef __HAIKU__
class VideoWindow final : public BDirectWindow {
public:
    VideoWindow()
        : BDirectWindow(BRect(60, 60, 1019, 599), "ProBook · Vulkan Video",
              B_TITLED_WINDOW, B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_CLOSABLE)
    {
        view = new BView(Bounds(), "video", B_FOLLOW_ALL, B_WILL_DRAW);
        view->SetViewColor(B_TRANSPARENT_COLOR);
        AddChild(view);
    }
    bool QuitRequested() override { return false; }

    void DirectConnected(direct_buffer_info* info) override
    {
        BAutolock guard(&lock);
        if (notify) notify(device, view, info);
    }

    void Attach(VkDevice handle)
    {
        BAutolock guard(&lock);
        device = handle;
        notify = handle ? reinterpret_cast<PFN_vkDirectConnectedHAIKU>(
            GetDeviceProcAddr(handle, "vkDirectConnectedHAIKU")) : nullptr;
    }

    BView* view;
private:
    BLocker lock;
    VkDevice device{};
    PFN_vkDirectConnectedHAIKU notify{};
};
#endif

struct Presentation {
    VkSurfaceKHR surface{};
    VkSwapchainKHR chain{};
    VkExtent2D extent{width,height};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    VkSemaphore acquired{};
    std::vector<VkSemaphore> rendered;
    uint32_t current{};
#ifdef __HAIKU__
    VideoWindow* window{};
#endif

    void Create(VkInstance instance, Resources& cleanup)
    {
        VkHeadlessSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
#ifdef __HAIKU__
        window = new VideoWindow;
        window->Unlock();
        cleanup.actions.emplace_back([this]{ if (window->Lock()) window->Quit(); });
        VkHaikuViewSurfaceCreateInfoHAIKU view{
            VK_STRUCTURE_TYPE_HAIKU_VIEW_SURFACE_CREATE_INFO_HAIKU, nullptr, window->view};
        ci.pNext = &view;
#endif
        REQUIRE(CreateHeadlessSurfaceEXT(instance, &ci, nullptr, &surface) == VK_SUCCESS);
        cleanup.actions.emplace_back([this,instance]{ DestroySurfaceKHR(instance, surface, nullptr); });
    }

    void Setup(VkPhysicalDevice gpu, VkDevice device, uint32_t family, Resources& cleanup)
    {
        VkBool32 supported{};
        CHECK(GetPhysicalDeviceSurfaceSupportKHR(gpu, family, surface, &supported));
        REQUIRE(supported);
        VkSurfaceCapabilitiesKHR caps{};
        CHECK(GetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps));
#ifdef __HAIKU__
        // An ignored view extension must never count as Haiku presentation.
        REQUIRE(caps.currentExtent.width == 960 && caps.currentExtent.height == 540);
        extent = caps.currentExtent;
#endif
        REQUIRE((caps.supportedUsageFlags & VK_IMAGE_USAGE_STORAGE_BIT) &&
            (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR));
        uint32_t n = 0;
        CHECK(GetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &n, nullptr));
        std::vector<VkSurfaceFormatKHR> formats(n);
        CHECK(GetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &n, formats.data()));
        bool found = false;
        for (const auto& f : formats)
            found |= f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        VkFormatProperties props{};
        GetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_B8G8R8A8_UNORM, &props);
        REQUIRE(found && (props.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT));
        VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sc.surface = surface;
        sc.minImageCount = caps.minImageCount;
        sc.imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
        sc.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        sc.imageExtent = extent;
        sc.imageArrayLayers = 1;
        sc.imageUsage = VK_IMAGE_USAGE_STORAGE_BIT;
        sc.preTransform = caps.currentTransform;
        sc.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        sc.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        sc.clipped = VK_TRUE;
        CHECK(CreateSwapchainKHR(device, &sc, nullptr, &chain));
        cleanup.actions.emplace_back([this,device]{ DestroySwapchainKHR(device, chain, nullptr); });
        CHECK(GetSwapchainImagesKHR(device, chain, &n, nullptr));
        REQUIRE(n);
        images.resize(n);
        CHECK(GetSwapchainImagesKHR(device, chain, &n, images.data()));
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        CHECK(CreateSemaphore(device, &si, nullptr, &acquired));
        cleanup.actions.emplace_back([this,device]{ DestroySemaphore(device, acquired, nullptr); });
        // Reuse only after the corresponding image has been reacquired.
        for (uint32_t i = 0; i < n; ++i) {
            VkSemaphore sem{};
            CHECK(CreateSemaphore(device, &si, nullptr, &sem));
            cleanup.actions.emplace_back([device,sem]{ DestroySemaphore(device, sem, nullptr); });
            rendered.push_back(sem);
        }
#ifdef __HAIKU__
        window->Attach(device);
        cleanup.actions.emplace_back([this]{ window->Attach(nullptr); });
        REQUIRE(window->Lock());
        window->Show();
#endif
    }

    void Acquire(VkDevice device)
    {
        CHECK(AcquireNextImageKHR(device, chain, 3000000000ULL, acquired, VK_NULL_HANDLE, &current));
        REQUIRE(current < images.size());
    }

    void Present(VkQueue queue)
    {
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount = info.swapchainCount = 1;
        info.pWaitSemaphores = &rendered[current];
        info.pSwapchains = &chain;
        info.pImageIndices = &current;
        CHECK(QueuePresentKHR(queue, &info));
    }
};
