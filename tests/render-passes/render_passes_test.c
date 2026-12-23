// Checks which commands win32u's render pass merger (vulkan_passes.c) sends to the driver, against a
// driver that writes down each command it gets.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "win32u_private.h"
#include "wine/vulkan.h"
#include "wine/vulkan_driver.h"

static struct vulkan_device device;
static char sent[1024];
static int failures;
static UINT64 next_handle = 1;

static const VkCommandBuffer commands = (VkCommandBuffer)0x100;
static const VkImage color = (VkImage)0x10, depth = (VkImage)0x20, other = (VkImage)0x30;
static const VkImageLayout drawn = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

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

static VkResult driver_allocate(VkDevice d, const VkCommandBufferAllocateInfo *info, VkCommandBuffer *buffers) {
    (void)d, (void)info;
    buffers[0] = commands;
    return VK_SUCCESS;
}
static VkResult driver_begin(VkCommandBuffer c, const VkCommandBufferBeginInfo *info) { (void)c, (void)info; return VK_SUCCESS; }
static VkResult driver_end(VkCommandBuffer c) { (void)c; write_down("finish "); return VK_SUCCESS; }
static VkResult driver_view(VkDevice d, const VkImageViewCreateInfo *i, const VkAllocationCallbacks *a, VkImageView *view) {
    (void)d, (void)i, (void)a;
    *view = (VkImageView)next_handle++;
    return VK_SUCCESS;
}
static VkResult driver_pass(VkDevice d, const VkRenderPassCreateInfo *i, const VkAllocationCallbacks *a, VkRenderPass *pass) {
    (void)d, (void)i, (void)a;
    *pass = (VkRenderPass)next_handle++;
    return VK_SUCCESS;
}
static VkResult driver_framebuffer(VkDevice d, const VkFramebufferCreateInfo *i, const VkAllocationCallbacks *a, VkFramebuffer *framebuffer) {
    (void)d, (void)i, (void)a;
    *framebuffer = (VkFramebuffer)next_handle++;
    return VK_SUCCESS;
}
static void driver_begin_pass(VkCommandBuffer c, const VkRenderPassBeginInfo *i, VkSubpassContents s) { (void)c, (void)i, (void)s; write_down("begin "); }
static void driver_end_pass(VkCommandBuffer c) { (void)c; write_down("end "); }
static void driver_draw(VkCommandBuffer c, uint32_t v, uint32_t n, uint32_t f, uint32_t i) { (void)c, (void)v, (void)n, (void)f, (void)i; write_down("draw "); }
static void driver_dispatch(VkCommandBuffer c, uint32_t x, uint32_t y, uint32_t z) { (void)c, (void)x, (void)y, (void)z; write_down("dispatch "); }
static void driver_barrier(VkCommandBuffer c, VkPipelineStageFlags a, VkPipelineStageFlags b, VkDependencyFlags f, uint32_t mn,
                           const VkMemoryBarrier *m, uint32_t bn, const VkBufferMemoryBarrier *buffers, uint32_t n, const VkImageMemoryBarrier *images) {
    (void)c, (void)a, (void)b, (void)f, (void)mn, (void)m, (void)bn, (void)buffers;
    for (uint32_t i = 0; i < n; ++i) write_down("%x:%d>%d ", (int)(UINT_PTR)images[i].image, images[i].oldLayout, images[i].newLayout);
}
static void driver_clear(VkCommandBuffer c, uint32_t n, const VkClearAttachment *clears, uint32_t rn, const VkClearRect *rects) {
    (void)c, (void)rn;
    for (uint32_t i = 0; i < n; ++i) write_down("clear%x@%u ", clears[i].aspectMask, rects[0].rect.extent.width);
}

static VkImageView make_view(VkImage image) {
    VkImageViewCreateInfo info = {.image = image};
    VkImageView view;
    device.p_vkCreateImageView(0, &info, NULL, &view);
    return view;
}

static VkRenderPass make_pass(VkAttachmentLoadOp load, VkAttachmentStoreOp store) {
    VkImageLayout initial = load == VK_ATTACHMENT_LOAD_OP_LOAD ? drawn : VK_IMAGE_LAYOUT_UNDEFINED;
    VkAttachmentDescription attachments[] = {
        {0, VK_FORMAT_R8G8B8A8_UNORM, 1, load, store, 2, 1, initial, drawn},
        {0, VK_FORMAT_D32_SFLOAT, 1, load, store, 2, 1, initial, drawn},
    };
    VkAttachmentReference color_reference = {0, drawn}, depth_reference = {1, drawn};
    VkSubpassDescription subpass = {.colorAttachmentCount = 1, .pColorAttachments = &color_reference, .pDepthStencilAttachment = &depth_reference};
    VkRenderPassCreateInfo info = {.attachmentCount = 2, .pAttachments = attachments, .subpassCount = 1, .pSubpasses = &subpass};
    VkRenderPass pass;
    device.p_vkCreateRenderPass(0, &info, NULL, &pass);
    return pass;
}

static VkFramebuffer make_framebuffer(VkImageView color_view, VkImageView depth_view) {
    VkImageView views[] = {color_view, depth_view};
    VkFramebufferCreateInfo info = {.attachmentCount = 2, .pAttachments = views, .width = 64, .height = 64, .layers = 1};
    VkFramebuffer framebuffer;
    device.p_vkCreateFramebuffer(0, &info, NULL, &framebuffer);
    return framebuffer;
}

static void draw(VkRenderPass pass, VkFramebuffer framebuffer) {
    VkClearValue clears[2] = {0};
    VkRenderPassBeginInfo info = {.renderPass = pass, .framebuffer = framebuffer, .renderArea = {{0, 0}, {64, 64}}, .clearValueCount = 2, .pClearValues = clears};
    device.p_vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
    device.p_vkCmdDraw(commands, 3, 1, 0, 0);
    device.p_vkCmdEndRenderPass(commands);
}

static void transition(VkImage image, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier barrier = {.oldLayout = from, .newLayout = to, .image = image};
    device.p_vkCmdPipelineBarrier(commands, 1, 1, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void start(void) {
    VkCommandBufferBeginInfo info = {0};
    device.p_vkBeginCommandBuffer(commands, &info);
}

int main(void) {
    VkCommandBufferAllocateInfo allocate = {.commandBufferCount = 1};
    VkRenderPass load, clear, discard;
    VkFramebuffer both, elsewhere;
    VkImageView depth_view;
    VkCommandBuffer handle;

    device.p_vkAllocateCommandBuffers = driver_allocate;
    device.p_vkBeginCommandBuffer = driver_begin;
    device.p_vkEndCommandBuffer = driver_end;
    device.p_vkCreateImageView = driver_view;
    device.p_vkCreateRenderPass = driver_pass;
    device.p_vkCreateFramebuffer = driver_framebuffer;
    device.p_vkCmdBeginRenderPass = driver_begin_pass;
    device.p_vkCmdEndRenderPass = driver_end_pass;
    device.p_vkCmdPipelineBarrier = driver_barrier;
    device.p_vkCmdClearAttachments = driver_clear;
    device.p_vkCmdDraw = driver_draw;
    device.p_vkCmdDispatch = driver_dispatch;
    vulkan_merge_render_passes(&device);

    device.p_vkAllocateCommandBuffers(0, &allocate, &handle);
    depth_view = make_view(depth);
    both = make_framebuffer(make_view(color), depth_view);
    elsewhere = make_framebuffer(make_view(other), depth_view);
    load = make_pass(VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE);
    clear = make_pass(VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE);
    discard = make_pass(VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_DONT_CARE);

    start(), draw(clear, both), draw(load, both), device.p_vkEndCommandBuffer(commands);
    expect("a pass on the same attachments goes on in the open one", "begin draw draw end finish ");

    start(), draw(clear, both), transition(color, drawn, read), transition(color, read, drawn), draw(load, both), device.p_vkEndCommandBuffer(commands);
    expect("a layout round trip between two passes is left out", "begin draw draw end finish ");

    start(), draw(clear, both), transition(color, drawn, read), device.p_vkCmdDispatch(commands, 1, 1, 1), transition(color, read, drawn), draw(load, both), device.p_vkEndCommandBuffer(commands);
    expect("a dispatch that reads the result gets it", "begin draw end 10:2>5 dispatch 10:5>2 begin draw end finish ");

    start(), draw(load, both), transition(color, drawn, read), draw(load, elsewhere), device.p_vkEndCommandBuffer(commands);
    expect("a pass on another image begins after the held transition", "begin draw end 10:2>5 begin draw end finish ");

    start(), draw(load, both), transition(color, drawn, read), transition(color, read, drawn), draw(load, elsewhere), device.p_vkEndCommandBuffer(commands);
    expect("two transitions of an image go out as one", "begin draw end 10:2>2 begin draw end finish ");

    start(), draw(load, both), transition(other, drawn, read), draw(load, both), device.p_vkEndCommandBuffer(commands);
    expect("another image's transition ends the pass", "begin draw end 30:2>5 begin draw end finish ");

    start(), draw(load, both), draw(clear, both), device.p_vkEndCommandBuffer(commands);
    expect("a pass that clears clears the open one", "begin draw clear1@64 clear2@64 draw end finish ");

    start(), draw(discard, both), draw(load, both), device.p_vkEndCommandBuffer(commands);
    expect("passes that keep different results stay apart", "begin draw end begin draw end finish ");

    printf("%s: %d failures\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
