// Puts the layer named on the command line between a small Vulkan program and this machine's driver
// through win32u's vulkan_layer.c, as a game's process does on Android, and draws frames of a 640x480
// and a 320x240 pass to a surface without a window.
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "win32u_private.h"
#include "ntuser_private.h"
#include "wine/vulkan.h"

#define FRAMES 600
#define IMAGES 8

typedef struct {
    VkStructureType sType;
    const void *pNext;
    VkFlags flags;
} HeadlessSurfaceCreateInfo;
#define HEADLESS_SURFACE_CREATE_INFO ((VkStructureType)1000256000)
typedef VkResult (VKAPI_PTR *CreateHeadlessSurface)(VkInstance, const HeadlessSurfaceCreateInfo *, const VkAllocationCallbacks *, VkSurfaceKHR *);

static PFN_vkGetInstanceProcAddr instance_proc;
static PFN_vkGetDeviceProcAddr device_proc;
static VkInstance instance;
static VkDevice device;
#define INSTANCE(name) ((PFN_##name)instance_proc(instance, #name))
#define DEVICE(name) ((PFN_##name)device_proc(device, #name))

// What vulkan_layer.c asks of Wine's ntdll, first of all the process's Windows environment.
static WCHAR environment[1024];
TEB *WINAPI NtCurrentTeb(void) {
    static RTL_USER_PROCESS_PARAMETERS parameters = {.Environment = environment};
    static PEB peb = {.ProcessParameters = &parameters};
    static TEB teb = {.Peb = &peb};
    return &teb;
}

int ntdll_wcstoumbs(const WCHAR *src, DWORD length, char *dst, DWORD size, BOOL strict) {
    (void)size, (void)strict;
    for (DWORD i = 0; i < length; ++i) dst[i] = (char)src[i];
    return length;
}

int ntdll_wcsnicmp(const WCHAR *a, const WCHAR *b, int count) {
    for (; count; ++a, ++b, --count)
        if (*a != *b || !*a) return *a - *b;
    return 0;
}

// Its errors, which reach the check's output.
int __cdecl __wine_dbg_header(enum __wine_debug_class cls, struct __wine_debug_channel *channel, const char *function) {
    (void)cls, (void)channel;
    return printf("%s: ", function);
}

int __cdecl __wine_dbg_output(const char *text) { return printf("%s", text); }
const char *__cdecl __wine_dbg_strdup(const char *text) { return strdup(text); }

static void set_environment(const char *first, const char *second) {
    WCHAR *at = environment;
    for (; *first; ++first) *at++ = *first;
    *at++ = 0;
    for (; *second; ++second) *at++ = *second;
    *at++ = 0;
    *at = 0;
}

static void must(int good, const char *what) {
    if (good) return;
    printf("FAIL: %s\n", what);
    exit(1);
}

static void open_vulkan(void) {
    void *vulkan = dlopen("libvulkan.so.1", RTLD_NOW);
    must(vulkan != NULL, "this machine has no Vulkan loader");
    instance_proc = (PFN_vkGetInstanceProcAddr)dlsym(vulkan, "vkGetInstanceProcAddr");
    device_proc = (PFN_vkGetDeviceProcAddr)dlsym(vulkan, "vkGetDeviceProcAddr");
}

static void check_left_out(const char *variable, const char *what) {
    PFN_vkGetInstanceProcAddr before = instance_proc;
    set_environment("PATH=C:\\windows", variable);
    vulkan_layer_chain(&instance_proc, &device_proc);
    must(instance_proc == before, what);
}

static VkRenderPass make_pass(VkFormat format) {
    VkAttachmentDescription color = {.format = format, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                     .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR};
    VkAttachmentReference reference = {.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {.colorAttachmentCount = 1, .pColorAttachments = &reference};
    VkRenderPassCreateInfo info = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &color,
                                   .subpassCount = 1, .pSubpasses = &subpass};
    VkRenderPass pass;
    must(!DEVICE(vkCreateRenderPass)(device, &info, NULL, &pass), "vkCreateRenderPass");
    return pass;
}

static VkFramebuffer make_framebuffer(VkRenderPass pass, VkImage image, VkFormat format) {
    VkImageViewCreateInfo view_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = image, .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                       .format = format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkFramebufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = pass, .attachmentCount = 1,
                                    .width = 640, .height = 480, .layers = 1};
    VkImageView view;
    VkFramebuffer framebuffer;
    must(!DEVICE(vkCreateImageView)(device, &view_info, NULL, &view), "vkCreateImageView");
    info.pAttachments = &view;
    must(!DEVICE(vkCreateFramebuffer)(device, &info, NULL, &framebuffer), "vkCreateFramebuffer");
    return framebuffer;
}

static void draw_pass(VkCommandBuffer commands, VkRenderPass pass, VkFramebuffer framebuffer, uint32_t width, uint32_t height) {
    VkClearValue clear = {.color = {.float32 = {0.2f, 0.4f, 0.6f, 1}}};
    VkRenderPassBeginInfo info = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = pass, .framebuffer = framebuffer,
                                  .renderArea = {{0, 0}, {width, height}}, .clearValueCount = 1, .pClearValues = &clear};
    DEVICE(vkCmdBeginRenderPass)(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
    DEVICE(vkCmdEndRenderPass)(commands);
}

static void draw_frames(void) {
    const char *instance_extensions[] = {"VK_KHR_surface", "VK_EXT_headless_surface"}, *device_extensions[] = {"VK_KHR_swapchain"};
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo instance_info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app,
                                          .enabledExtensionCount = 2, .ppEnabledExtensionNames = instance_extensions};
    HeadlessSurfaceCreateInfo surface_info = {.sType = HEADLESS_SURFACE_CREATE_INFO};
    float priority = 1;
    VkDeviceQueueCreateInfo queue_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &priority};
    VkDeviceCreateInfo device_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &queue_info,
                                      .enabledExtensionCount = 1, .ppEnabledExtensionNames = device_extensions};
    VkSwapchainCreateInfoKHR swapchain_info = {.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .minImageCount = 3, .imageExtent = {640, 480},
                                               .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                               .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
                                               .presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = VK_TRUE};
    VkCommandPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    VkCommandBufferAllocateInfo commands_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandBufferCount = 1};
    VkFenceCreateInfo fence_info = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    CreateHeadlessSurface create_surface;
    VkPhysicalDevice physical_device;
    VkSurfaceKHR surface;
    VkSurfaceFormatKHR format;
    VkSwapchainKHR swapchain;
    VkImage images[IMAGES];
    VkFramebuffer framebuffers[IMAGES];
    VkRenderPass pass;
    VkCommandPool pool;
    VkCommandBuffer commands;
    VkFence fence;
    VkQueue queue;
    uint32_t count = 1;

    must(!INSTANCE(vkCreateInstance)(&instance_info, NULL, &instance), "vkCreateInstance");
    must(INSTANCE(vkEnumeratePhysicalDevices)(instance, &count, &physical_device) >= 0 && count, "no Vulkan device");
    create_surface = (CreateHeadlessSurface)instance_proc(instance, "vkCreateHeadlessSurfaceEXT");
    must(!create_surface(instance, &surface_info, NULL, &surface), "vkCreateHeadlessSurfaceEXT");
    must(!INSTANCE(vkCreateDevice)(physical_device, &device_info, NULL, &device), "vkCreateDevice");
    DEVICE(vkGetDeviceQueue)(device, 0, 0, &queue);

    count = 1;
    INSTANCE(vkGetPhysicalDeviceSurfaceFormatsKHR)(physical_device, surface, &count, &format);
    swapchain_info.surface = surface;
    swapchain_info.imageFormat = format.format;
    swapchain_info.imageColorSpace = format.colorSpace;
    must(!DEVICE(vkCreateSwapchainKHR)(device, &swapchain_info, NULL, &swapchain), "vkCreateSwapchainKHR");
    count = IMAGES;
    must(!DEVICE(vkGetSwapchainImagesKHR)(device, swapchain, &count, images), "vkGetSwapchainImagesKHR");
    pass = make_pass(format.format);
    for (uint32_t i = 0; i < count; ++i) framebuffers[i] = make_framebuffer(pass, images[i], format.format);

    must(!DEVICE(vkCreateCommandPool)(device, &pool_info, NULL, &pool), "vkCreateCommandPool");
    commands_info.commandPool = pool;
    must(!DEVICE(vkAllocateCommandBuffers)(device, &commands_info, &commands), "vkAllocateCommandBuffers");
    must(!DEVICE(vkCreateFence)(device, &fence_info, NULL, &fence), "vkCreateFence");
    for (unsigned int frame = 0; frame < FRAMES; ++frame) {
        VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &commands};
        VkPresentInfoKHR present = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .swapchainCount = 1, .pSwapchains = &swapchain};
        uint32_t image;

        present.pImageIndices = &image;
        must(!DEVICE(vkAcquireNextImageKHR)(device, swapchain, ~0ull, 0, fence, &image), "vkAcquireNextImageKHR");
        DEVICE(vkWaitForFences)(device, 1, &fence, VK_TRUE, ~0ull);
        DEVICE(vkResetFences)(device, 1, &fence);
        DEVICE(vkBeginCommandBuffer)(commands, &begin);
        draw_pass(commands, pass, framebuffers[image], 640, 480);
        draw_pass(commands, pass, framebuffers[image], 320, 240);
        DEVICE(vkEndCommandBuffer)(commands);
        must(!DEVICE(vkQueueSubmit)(queue, 1, &submit, fence), "vkQueueSubmit");
        DEVICE(vkWaitForFences)(device, 1, &fence, VK_TRUE, ~0ull);
        DEVICE(vkResetFences)(device, 1, &fence);
        must(DEVICE(vkQueuePresentKHR)(queue, &present) >= 0, "vkQueuePresentKHR");
    }
    DEVICE(vkDeviceWaitIdle)(device);
}

int main(int count, char **arguments) {
    char variable[512];

    must(count == 2, "usage: vulkan_layer_test LAYER");
    open_vulkan();
    check_left_out("LANG=C", "no layer is named, yet one is there");
    check_left_out("WINE_VULKAN_LAYER=/nowhere/layer.so", "a layer that is not there got in the way");
    snprintf(variable, sizeof(variable), "WINE_VULKAN_LAYER=%s", arguments[1]);
    set_environment("PATH=C:\\windows", variable);
    vulkan_layer_chain(&instance_proc, &device_proc);
    draw_frames();
    printf("PASS: %d frames\n", FRAMES);
    return 0;
}
