// A borderless window the size of the screen with a Vulkan swap chain made as soon as it is shown, cleared
// and presented for a fixed number of frames; the window is hidden and shown again halfway.
// On Windows such a swap chain never goes out of date and has as many images as were asked for, so anything
// else fails the run.
// Writes the results and present-interval percentiles to the result file (first argument, default
// C:\logs\swapchain_bench.txt), and creates <result>.measuring before the first frame.
// With "still" or "still-bgra" as the second argument every frame is colour 0x604020 with alpha 0, in RGBA or
// BGRA images: the window has to show that colour, since Windows ignores a window's alpha.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#define VK_USE_PLATFORM_WIN32_KHR
#define VK_NO_PROTOTYPES
#include <windows.h>
#include <vulkan/vulkan.h>

namespace swapchain_bench {

inline constexpr uint32_t Frames = 1200;
inline constexpr uint32_t HideFrame = 600;
inline constexpr uint32_t ShowFrame = 630;
inline constexpr uint32_t Images = 3;
inline constexpr VkClearColorValue StillColor = {{0x60 / 255.0f, 0x40 / 255.0f, 0x20 / 255.0f, 0.0f}};

template <typename Info> Info typed(VkStructureType type)
{
    Info info = {};
    info.sType = type;
    return info;
}

class Loader {
public:
    Loader()
    {
        m_module = LoadLibraryA("vulkan-1.dll");
        m_getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
            reinterpret_cast<void *>(GetProcAddress(m_module, "vkGetInstanceProcAddr")));
    }

    void use(VkInstance instance)
    {
        m_instance = instance;
    }

    template <typename Function> Function get(const char *name) const
    {
        return reinterpret_cast<Function>(m_getProc(m_instance, name));
    }

private:
    HMODULE m_module = nullptr;
    PFN_vkGetInstanceProcAddr m_getProc = nullptr;
    VkInstance m_instance = nullptr;
};

#define LOAD(name) const auto name = m_loader.get<PFN_##name>(#name)

class Presenter {
public:
    Presenter(bool still, VkFormat format) : m_still(still), m_format(format)
    {
    }

    bool create(HWND window, uint32_t width, uint32_t height)
    {
        LOAD(vkCreateInstance);
        const char *instanceExtensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        auto app = typed<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
        app.apiVersion = VK_API_VERSION_1_1;
        auto instanceInfo = typed<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
        instanceInfo.pApplicationInfo = &app;
        instanceInfo.enabledExtensionCount = 2;
        instanceInfo.ppEnabledExtensionNames = instanceExtensions;
        VkInstance instance = nullptr;
        if (!check("vkCreateInstance", vkCreateInstance(&instanceInfo, nullptr, &instance))) {
            return false;
        }
        m_loader.use(instance);

        LOAD(vkEnumeratePhysicalDevices);
        LOAD(vkCreateWin32SurfaceKHR);
        LOAD(vkCreateDevice);
        LOAD(vkGetDeviceQueue);
        LOAD(vkCreateSwapchainKHR);
        LOAD(vkGetSwapchainImagesKHR);
        LOAD(vkCreateCommandPool);
        LOAD(vkAllocateCommandBuffers);
        LOAD(vkCreateSemaphore);
        LOAD(vkCreateFence);
        uint32_t count = 1;
        VkPhysicalDevice physical = nullptr;
        vkEnumeratePhysicalDevices(instance, &count, &physical);

        const float priority = 1.0f;
        auto queueInfo = typed<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &priority;
        const char *deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        auto deviceInfo = typed<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
        deviceInfo.queueCreateInfoCount = 1;
        deviceInfo.pQueueCreateInfos = &queueInfo;
        deviceInfo.enabledExtensionCount = 1;
        deviceInfo.ppEnabledExtensionNames = deviceExtensions;
        if (!check("vkCreateDevice", vkCreateDevice(physical, &deviceInfo, nullptr, &m_device))) {
            return false;
        }
        vkGetDeviceQueue(m_device, 0, 0, &m_queue);

        auto surfaceInfo = typed<VkWin32SurfaceCreateInfoKHR>(VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR);
        surfaceInfo.hinstance = GetModuleHandleA(nullptr);
        surfaceInfo.hwnd = window;
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        if (!check("vkCreateWin32SurfaceKHR", vkCreateWin32SurfaceKHR(instance, &surfaceInfo, nullptr, &surface))) {
            return false;
        }
        auto info = typed<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
        info.surface = surface;
        info.minImageCount = Images;
        info.imageFormat = m_format;
        info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        info.imageExtent = {width, height};
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        info.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
        info.compositeAlpha = compositeAlpha(physical, surface);
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        info.clipped = VK_TRUE;
        if (!check("vkCreateSwapchainKHR", vkCreateSwapchainKHR(m_device, &info, nullptr, &m_swapchain))) {
            return false;
        }
        vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, nullptr);
        if (count != Images) {
            m_failure = "asked for " + std::to_string(Images) + " images, got " + std::to_string(count);
            return false;
        }
        m_images.resize(count);
        vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, m_images.data());

        auto poolInfo = typed<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        VkCommandPool pool = VK_NULL_HANDLE;
        vkCreateCommandPool(m_device, &poolInfo, nullptr, &pool);
        auto buffers = typed<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        buffers.commandPool = pool;
        buffers.commandBufferCount = Slots;
        vkAllocateCommandBuffers(m_device, &buffers, m_commands);
        for (uint32_t i = 0; i < Slots; i++) {
            auto semaphore = typed<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
            vkCreateSemaphore(m_device, &semaphore, nullptr, &m_acquired[i]);
            auto fence = typed<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
            fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            vkCreateFence(m_device, &fence, nullptr, &m_done[i]);
        }
        m_rendered.resize(m_images.size());
        for (VkSemaphore &rendered : m_rendered) {
            auto semaphore = typed<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
            vkCreateSemaphore(m_device, &semaphore, nullptr, &rendered);
        }
        return true;
    }

    bool present(uint32_t frame)
    {
        LOAD(vkWaitForFences);
        LOAD(vkResetFences);
        LOAD(vkAcquireNextImageKHR);
        LOAD(vkBeginCommandBuffer);
        LOAD(vkCmdPipelineBarrier);
        LOAD(vkCmdClearColorImage);
        LOAD(vkEndCommandBuffer);
        LOAD(vkQueueSubmit);
        LOAD(vkQueuePresentKHR);
        const uint32_t slot = frame % Slots;
        vkWaitForFences(m_device, 1, &m_done[slot], VK_TRUE, UINT64_MAX);
        uint32_t index = 0;
        if (!check("vkAcquireNextImageKHR",
                   vkAcquireNextImageKHR(m_device, m_swapchain, UINT64_MAX, m_acquired[slot], VK_NULL_HANDLE, &index))) {
            return false;
        }
        vkResetFences(m_device, 1, &m_done[slot]);

        VkCommandBuffer commands = m_commands[slot];
        auto begin = typed<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(commands, &begin);
        const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        auto barrier = typed<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.image = m_images[index];
        barrier.subresourceRange = range;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                             0, nullptr, 1, &barrier);
        const float level = float(frame % 120) / 120.0f;
        const VkClearColorValue color = m_still ? StillColor : VkClearColorValue{{level, 0.4f, 1.0f - level, 1.0f}};
        vkCmdClearColorImage(commands, m_images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &color, 1, &range);
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = 0;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                             nullptr, 0, nullptr, 1, &barrier);
        vkEndCommandBuffer(commands);

        const VkPipelineStageFlags wait = VK_PIPELINE_STAGE_TRANSFER_BIT;
        auto submit = typed<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &m_acquired[slot];
        submit.pWaitDstStageMask = &wait;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commands;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &m_rendered[index];
        if (!check("vkQueueSubmit", vkQueueSubmit(m_queue, 1, &submit, m_done[slot]))) {
            return false;
        }
        auto info = typed<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
        info.waitSemaphoreCount = 1;
        info.pWaitSemaphores = &m_rendered[index];
        info.swapchainCount = 1;
        info.pSwapchains = &m_swapchain;
        info.pImageIndices = &index;
        return check("vkQueuePresentKHR", vkQueuePresentKHR(m_queue, &info));
    }

    const std::string &failure() const
    {
        return m_failure;
    }

private:
    static constexpr uint32_t Slots = 2;

    bool check(const char *call, VkResult result)
    {
        if (result == VK_SUCCESS) {
            return true;
        }
        m_failure = std::string(call) + " returned " + std::to_string(result);
        return false;
    }

    VkCompositeAlphaFlagBitsKHR compositeAlpha(VkPhysicalDevice physical, VkSurfaceKHR surface) const
    {
        LOAD(vkGetPhysicalDeviceSurfaceCapabilitiesKHR);
        VkSurfaceCapabilitiesKHR caps = {};
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps);
        return caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                                                                : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    }

    bool m_still;
    VkFormat m_format;
    Loader m_loader;
    VkDevice m_device = nullptr;
    VkQueue m_queue = nullptr;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    std::vector<VkImage> m_images;
    std::vector<VkSemaphore> m_rendered;
    VkCommandBuffer m_commands[Slots] = {};
    VkSemaphore m_acquired[Slots] = {};
    VkFence m_done[Slots] = {};
    std::string m_failure;
};

#undef LOAD

class Run {
public:
    Run(const char *resultPath, const std::string &picture) : m_resultPath(resultPath), m_picture(picture)
    {
        QueryPerformanceFrequency(&m_frequency);
    }

    bool execute()
    {
        // The desktop's physical size, not the size scaled for a DPI-unaware process
        SetProcessDPIAware();
        const int width = GetSystemMetrics(SM_CXSCREEN);
        const int height = GetSystemMetrics(SM_CYSCREEN);
        WNDCLASSA windowClass = {};
        windowClass.lpfnWndProc = DefWindowProcA;
        windowClass.hInstance = GetModuleHandleA(nullptr);
        windowClass.lpszClassName = "swapchain_bench";
        RegisterClassA(&windowClass);
        HWND window = CreateWindowA("swapchain_bench", "swapchain_bench", WS_POPUP | WS_VISIBLE, 0, 0, width, height,
                                    nullptr, nullptr, windowClass.hInstance, nullptr);
        if (FILE *file = std::fopen((m_resultPath + ".measuring").c_str(), "w")) {
            std::fclose(file);
        }
        Presenter presenter(!m_picture.empty(),
                            m_picture == "still-bgra" ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R8G8B8A8_UNORM);
        bool ok = window && presenter.create(window, uint32_t(width), uint32_t(height));
        uint32_t frame = 0;
        LARGE_INTEGER last;
        QueryPerformanceCounter(&last);
        for (; ok && frame < Frames; frame++) {
            if (frame == HideFrame) {
                ShowWindow(window, SW_HIDE);
            }
            if (frame == ShowFrame) {
                ShowWindow(window, SW_SHOW);
            }
            MSG message;
            while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
                DispatchMessageA(&message);
            }
            ok = presenter.present(frame);
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            m_intervalMs.push_back(double(now.QuadPart - last.QuadPart) * 1000.0 / double(m_frequency.QuadPart));
            last = now;
        }
        return report(ok ? "" : presenter.failure(), frame, width, height);
    }

private:
    bool report(const std::string &failure, uint32_t frames, int width, int height)
    {
        FILE *file = std::fopen(m_resultPath.c_str(), "w");
        if (!file) {
            return false;
        }
        std::fprintf(file, "%s %s\n", failure.empty() ? "PASS" : "FAIL", failure.c_str());
        std::fprintf(file, "size %dx%d\nframes %u\n", width, height, frames);
        std::sort(m_intervalMs.begin(), m_intervalMs.end());
        for (const double fraction : {0.5, 0.95, 0.99, 1.0}) {
            if (!m_intervalMs.empty()) {
                std::fprintf(file, "p%g_ms %.3f\n", fraction * 100.0,
                             m_intervalMs[size_t(fraction * double(m_intervalMs.size() - 1) + 0.5)]);
            }
        }
        std::fclose(file);
        return failure.empty();
    }

    std::string m_resultPath;
    std::string m_picture;
    LARGE_INTEGER m_frequency = {};
    std::vector<double> m_intervalMs;
};

} // namespace swapchain_bench

int main(int argc, char **argv)
{
    return swapchain_bench::Run(argc > 1 ? argv[1] : "C:\\logs\\swapchain_bench.txt", argc > 2 ? argv[2] : "").execute() ? 0 : 1;
}
