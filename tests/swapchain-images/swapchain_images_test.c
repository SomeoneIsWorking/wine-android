// Checks what win32u's hidden swapchain image (vulkan_images.c) makes of a client's commands, against a
// driver that writes down each image, view and framebuffer it gets.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "win32u_private.h"
#include "wine/vulkan.h"
#include "wine/vulkan_driver.h"
#include "wine/debug.h"

// win32u's error messages
int __cdecl __wine_dbg_output(const char *text) { return fputs(text, stderr); }
int __cdecl __wine_dbg_header(enum __wine_debug_class c, struct __wine_debug_channel *channel, const char *function) {
    (void)c, (void)channel;
    return fprintf(stderr, "%s: ", function);
}

static struct vulkan_device device;
static char sent[1024];
static int failures;
static uint32_t next_image, images_made;

// What the loader puts at the start of a device's handles, the same for all of them
static void *dispatch[1], *handles[3] = {dispatch, dispatch, dispatch};
#define DEVICE ((VkDevice)&handles[0])
#define QUEUE ((VkQueue)&handles[1])
#define COMMANDS ((VkCommandBuffer)&handles[2])

static void write_down(const char *format, ...) {
    size_t length = strlen(sent);
    va_list args;

    va_start(args, format);
    vsnprintf(sent + length, sizeof(sent) - length, format, args);
    va_end(args);
}

static void expect(const char *what, const char *wanted) {
    if (strcmp(sent, wanted)) {
        printf("FAIL: %s\n  wanted %s\n  sent   %s\n", what, wanted, sent);
        ++failures;
    }
    sent[0] = 0;
}

// Image n is 0x10 + n, its view 0x20 + n and a framebuffer with it 0x30 + n; others are kept as they are.
static VkResult driver_create(VkDevice d, const VkSwapchainCreateInfoKHR *i, const VkAllocationCallbacks *a, VkSwapchainKHR *s) {
    (void)d, (void)a;
    images_made = i->minImageCount;
    *s = (VkSwapchainKHR)0x1;
    return VK_SUCCESS;
}
static void driver_destroy(VkDevice d, VkSwapchainKHR s, const VkAllocationCallbacks *a) { (void)d, (void)s, (void)a; }
static VkResult driver_images(VkDevice d, VkSwapchainKHR s, uint32_t *count, VkImage *images) {
    (void)d, (void)s;
    *count = images_made;
    for (uint32_t i = 0; images && i < images_made; ++i) images[i] = (VkImage)(UINT64)(0x10 + i);
    return VK_SUCCESS;
}
static VkResult driver_acquire(VkDevice d, VkSwapchainKHR s, uint64_t t, VkSemaphore m, VkFence f, uint32_t *image) {
    (void)d, (void)s, (void)t, (void)m, (void)f;
    *image = next_image++ % images_made;
    return VK_SUCCESS;
}
static VkResult driver_present(VkQueue q, const VkPresentInfoKHR *info) {
    (void)q;
    write_down("present%u ", info->pImageIndices[0]);
    return VK_SUCCESS;
}
static VkResult driver_view(VkDevice d, const VkImageViewCreateInfo *i, const VkAllocationCallbacks *a, VkImageView *view) {
    (void)d, (void)a;
    *view = (VkImageView)((UINT64)i->image + 0x10);
    return VK_SUCCESS;
}
static void driver_destroy_view(VkDevice d, VkImageView view, const VkAllocationCallbacks *a) { (void)d, (void)a; write_down("-%x ", (int)(UINT64)view); }
static VkResult driver_framebuffer(VkDevice d, const VkFramebufferCreateInfo *i, const VkAllocationCallbacks *a, VkFramebuffer *framebuffer) {
    (void)d, (void)a;
    *framebuffer = (VkFramebuffer)((UINT64)i->pAttachments[0] + 0x10);
    return VK_SUCCESS;
}
static void driver_destroy_framebuffer(VkDevice d, VkFramebuffer f, const VkAllocationCallbacks *a) { (void)d, (void)a; write_down("-%x ", (int)(UINT64)f); }
static void driver_begin_pass(VkCommandBuffer c, const VkRenderPassBeginInfo *i, VkSubpassContents s) {
    (void)c, (void)s;
    write_down("begin%x ", (int)(UINT64)i->framebuffer);
}
static void driver_rendering(VkCommandBuffer c, const VkRenderingInfo *i) { (void)c; write_down("render%x ", (int)(UINT64)i->pColorAttachments[0].imageView); }
static void driver_barrier(VkCommandBuffer c, VkPipelineStageFlags a, VkPipelineStageFlags b, VkDependencyFlags f, uint32_t mn,
                           const VkMemoryBarrier *m, uint32_t bn, const VkBufferMemoryBarrier *buffers, uint32_t n, const VkImageMemoryBarrier *images) {
    (void)c, (void)a, (void)b, (void)f, (void)mn, (void)m, (void)bn, (void)buffers;
    for (uint32_t i = 0; i < n; ++i) write_down("%x:%s ", (int)(UINT64)images[i].image, images[i].oldLayout ? "kept" : "new");
}

static VkSwapchainKHR make_swapchain(VkImageUsageFlags usage) {
    VkSwapchainCreateInfoKHR info = {.minImageCount = 3, .imageUsage = usage, .presentMode = VK_PRESENT_MODE_FIFO_KHR};
    VkSwapchainKHR swapchain;
    next_image = 0;
    device.p_vkCreateSwapchainKHR(DEVICE, &info, NULL, &swapchain);
    return swapchain;
}

static VkResult acquire(VkSwapchainKHR swapchain, uint32_t *image) {
    return device.p_vkAcquireNextImageKHR(DEVICE, swapchain, 0, 0, 0, image);
}

static void transition(VkImage image) {
    VkImageMemoryBarrier barrier = {.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .image = image};
    device.p_vkCmdPipelineBarrier(COMMANDS, 1, 1, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void begin(VkFramebuffer framebuffer) {
    VkRenderPassBeginInfo info = {.framebuffer = framebuffer};
    device.p_vkCmdBeginRenderPass(COMMANDS, &info, VK_SUBPASS_CONTENTS_INLINE);
}

static void render(VkImageView view) {
    VkRenderingAttachmentInfo color = {.imageView = view};
    VkRenderingInfo info = {.colorAttachmentCount = 1, .pColorAttachments = &color};
    device.p_vkCmdBeginRendering(COMMANDS, &info);
}

static void present(VkSwapchainKHR swapchain, uint32_t image) {
    VkPresentInfoKHR info = {.swapchainCount = 1, .pSwapchains = &swapchain, .pImageIndices = &image};
    device.p_vkQueuePresentKHR(QUEUE, &info);
}

int main(void) {
    VkImage images[8];
    VkImageView views[3];
    VkFramebuffer framebuffers[3];
    VkSwapchainKHR swapchain;
    uint32_t count = 0, image;

    device.host.device = DEVICE;
    device.p_vkCreateSwapchainKHR = driver_create;
    device.p_vkDestroySwapchainKHR = driver_destroy;
    device.p_vkGetSwapchainImagesKHR = driver_images;
    device.p_vkAcquireNextImageKHR = driver_acquire;
    device.p_vkQueuePresentKHR = driver_present;
    device.p_vkCreateImageView = driver_view;
    device.p_vkDestroyImageView = driver_destroy_view;
    device.p_vkCreateFramebuffer = driver_framebuffer;
    device.p_vkDestroyFramebuffer = driver_destroy_framebuffer;
    device.p_vkCmdBeginRenderPass = driver_begin_pass;
    device.p_vkCmdBeginRendering = driver_rendering;
    device.p_vkCmdPipelineBarrier = driver_barrier;
    vulkan_add_swapchain_image(&device);

    swapchain = make_swapchain(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    device.p_vkGetSwapchainImagesKHR(DEVICE, swapchain, &count, NULL);
    write_down("made%u told%u ", images_made, count);
    expect("the client is told of one image less", "made4 told3 ");

    device.p_vkGetSwapchainImagesKHR(DEVICE, swapchain, &count, images);
    for (uint32_t i = 0; i < 3; ++i) {
        VkImageViewCreateInfo view = {.image = images[i]};
        VkFramebufferCreateInfo framebuffer = {.attachmentCount = 1, .pAttachments = &views[i]};
        device.p_vkCreateImageView(DEVICE, &view, NULL, &views[i]);
        device.p_vkCreateFramebuffer(DEVICE, &framebuffer, NULL, &framebuffers[i]);
    }
    for (int frame = 0; frame < 5; ++frame) {
        acquire(swapchain, &image);
        if (image > 2) image = 0, ++failures, printf("FAIL: the client got an index it does not know\n");
        transition(images[image]), begin(framebuffers[image]), render(views[image]), present(swapchain, image);
    }
    expect("each frame goes to the image that was acquired, new ones from their first layout",
           "10:new begin30 render20 present0 11:new begin31 render21 present1 12:new begin32 render22 present2 "
           "13:new begin33 render23 present3 10:kept begin30 render20 present0 ");

    transition((VkImage)0x99), begin((VkFramebuffer)0x98), render((VkImageView)0x97);
    expect("other images are left alone", "99:kept begin98 render97 ");

    device.p_vkDestroyFramebuffer(DEVICE, framebuffers[1], NULL), device.p_vkDestroyImageView(DEVICE, views[1], NULL);
    expect("a view and a framebuffer go with all their copies", "-30 -31 -32 -33 -20 -21 -22 -23 ");

    device.p_vkDestroySwapchainKHR(DEVICE, swapchain, NULL);
    swapchain = make_swapchain(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    device.p_vkGetSwapchainImagesKHR(DEVICE, swapchain, &count, images), transition(images[0]);
    write_down("%s ", acquire(swapchain, &image) == VK_ERROR_OUT_OF_DATE_KHR ? "out of date" : "acquired");
    device.p_vkDestroySwapchainKHR(DEVICE, swapchain, NULL);
    swapchain = make_swapchain(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    write_down("made%u ", images_made);
    expect("a client that records before it acquires gets a plain swapchain", "10:new out of date made3 ");
    vulkan_forget_swapchain_images(&device);

    device.p_vkCreateSwapchainKHR = driver_create;
    vulkan_add_swapchain_image(&device);
    make_swapchain(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    write_down("made%u ", images_made);
    expect("images that are copied to get no hidden one", "made3 ");

    printf("%s: %d failures\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
