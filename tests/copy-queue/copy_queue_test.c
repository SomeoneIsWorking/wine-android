// Checks what win32u's queue family for copies (vulkan_queues.c) makes of a client's calls, against a driver
// with one family of two queues, as Android's, that writes down what it gets.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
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

enum { EVERYTHING = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT, COPY = 1 };

static struct vulkan_instance instance;
static struct vulkan_physical_device physical_device;
static struct vulkan_device device;
static uint32_t host_queues = 2, host_families = 1;
static char sent[1024];
static int failures;

// What the loader puts at the start of a device's handles, the same for all of them
static void *dispatch[1], *handles[3] = {dispatch, dispatch, dispatch};
#define DEVICE ((VkDevice)&handles[0])
#define DRAWING ((VkCommandBuffer)&handles[1])
#define COPYING ((VkCommandBuffer)&handles[2])
#define GPU ((VkPhysicalDevice)0x1)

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

static void driver_families(VkPhysicalDevice d, uint32_t *count, VkQueueFamilyProperties *p) {
    (void)d;
    if (p) for (uint32_t i = 0; i < *count && i < host_families; ++i)
        p[i] = (VkQueueFamilyProperties){.queueFlags = i ? VK_QUEUE_TRANSFER_BIT : EVERYTHING, .queueCount = host_queues, .timestampValidBits = 48};
    *count = host_families;
}
static void driver_families2(VkPhysicalDevice d, uint32_t *count, VkQueueFamilyProperties2 *p) {
    (void)d;
    if (p) for (uint32_t i = 0; i < *count && i < host_families; ++i) {
        p[i].queueFamilyProperties = (VkQueueFamilyProperties){.queueFlags = EVERYTHING, .queueCount = host_queues};
        if (p[i].pNext) ((VkQueueFamilyGlobalPriorityPropertiesKHR *)p[i].pNext)->priorityCount = 3;
    }
    *count = host_families;
}
static VkResult driver_surface(VkPhysicalDevice d, uint32_t family, VkSurfaceKHR s, VkBool32 *supported) {
    (void)d, (void)family, (void)s;
    *supported = VK_TRUE;
    return VK_SUCCESS;
}
static void driver_queue(VkDevice d, uint32_t family, uint32_t index, VkQueue *queue) { (void)d, (void)queue; write_down("queue%u.%u ", family, index); }
static VkResult driver_pool(VkDevice d, const VkCommandPoolCreateInfo *i, const VkAllocationCallbacks *a, VkCommandPool *pool) {
    static UINT64 next = 0x100;
    (void)d, (void)a;
    write_down("pool%u ", i->queueFamilyIndex);
    *pool = (VkCommandPool)next++;
    return VK_SUCCESS;
}
static void driver_destroy_pool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) { (void)d, (void)p, (void)a; }
static VkCommandBuffer allocated;
static VkResult driver_allocate(VkDevice d, const VkCommandBufferAllocateInfo *i, VkCommandBuffer *buffers) {
    (void)d, (void)i;
    buffers[0] = allocated;
    return VK_SUCCESS;
}
static void driver_free(VkDevice d, VkCommandPool p, uint32_t n, const VkCommandBuffer *b) { (void)d, (void)p, (void)n, (void)b; }
static VkResult driver_buffer(VkDevice d, const VkBufferCreateInfo *i, const VkAllocationCallbacks *a, VkBuffer *b) {
    (void)d, (void)a, (void)b;
    write_down(i->sharingMode == VK_SHARING_MODE_CONCURRENT ? "shared%u " : "alone%u ", i->queueFamilyIndexCount);
    return VK_SUCCESS;
}
static void name_family(uint32_t family) {
    if (family == VK_QUEUE_FAMILY_IGNORED) write_down("-");
    else if (family == VK_QUEUE_FAMILY_EXTERNAL) write_down("x");
    else write_down("%u", family);
}
static void driver_barrier(VkCommandBuffer c, VkPipelineStageFlags a, VkPipelineStageFlags b, VkDependencyFlags f, uint32_t mn,
                           const VkMemoryBarrier *m, uint32_t bn, const VkBufferMemoryBarrier *buffers, uint32_t n, const VkImageMemoryBarrier *images) {
    (void)c, (void)a, (void)b, (void)f, (void)mn, (void)m;
    for (uint32_t i = 0; i < bn; ++i) {
        name_family(buffers[i].srcQueueFamilyIndex);
        name_family(buffers[i].dstQueueFamilyIndex);
        write_down(" ");
    }
    for (uint32_t i = 0; i < n; ++i) {
        name_family(images[i].srcQueueFamilyIndex);
        name_family(images[i].dstQueueFamilyIndex);
        write_down(":%u>%u ", images[i].oldLayout, images[i].newLayout);
    }
}
static void driver_barrier2(VkCommandBuffer c, const VkDependencyInfo *i) {
    (void)c;
    name_family(i->pImageMemoryBarriers[0].srcQueueFamilyIndex);
    name_family(i->pImageMemoryBarriers[0].dstQueueFamilyIndex);
    write_down(":%u>%u ", i->pImageMemoryBarriers[0].oldLayout, i->pImageMemoryBarriers[0].newLayout);
}

static void name_families(void) {
    VkQueueFamilyProperties all[4] = {{0}};
    uint32_t count = 0;
    instance.p_vkGetPhysicalDeviceQueueFamilyProperties(GPU, &count, NULL);
    write_down("%u: ", count);
    instance.p_vkGetPhysicalDeviceQueueFamilyProperties(GPU, &count, all);
    for (uint32_t i = 0; i < count; ++i) write_down("%x*%u ", all[i].queueFlags, all[i].queueCount);
}

static void ask_for_queues(uint32_t count, const VkDeviceQueueCreateInfo *queues) {
    VkDeviceCreateInfo info = {.queueCreateInfoCount = count, .pQueueCreateInfos = queues};
    uint32_t hosts = 0;
    VkDeviceQueueCreateInfo *host = vulkan_get_host_queues(GPU, &info, &hosts);
    if (!host) write_down("as asked");
    for (uint32_t i = 0; host && i < hosts; ++i) {
        write_down("%u:", host[i].queueFamilyIndex);
        for (uint32_t j = 0; j < host[i].queueCount; ++j) write_down("%.1f ", host[i].pQueuePriorities[j]);
    }
    free(host);
}

static void transfer(VkCommandBuffer commands, uint32_t from, uint32_t to) {
    VkBufferMemoryBarrier buffer = {.srcQueueFamilyIndex = from, .dstQueueFamilyIndex = to};
    VkImageMemoryBarrier image = {.srcQueueFamilyIndex = from, .dstQueueFamilyIndex = to, .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                  .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    device.p_vkCmdPipelineBarrier(commands, 1, 1, 0, 0, NULL, 1, &buffer, 1, &image);
}

static void share(uint32_t count, const uint32_t *families) {
    VkBufferCreateInfo info = {.sharingMode = VK_SHARING_MODE_CONCURRENT, .queueFamilyIndexCount = count, .pQueueFamilyIndices = families};
    VkBuffer buffer;
    device.p_vkCreateBuffer(DEVICE, &info, NULL, &buffer);
}

int main(void) {
    const float half = 0.5f;
    const VkDeviceQueueCreateInfo asked[] = {{.queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &half},
                                             {.queueFamilyIndex = COPY, .queueCount = 1, .pQueuePriorities = &half}};
    const uint32_t both[] = {0, COPY};
    VkCommandPoolCreateInfo pool_info = {.queueFamilyIndex = COPY};
    VkCommandBufferAllocateInfo allocate = {.commandBufferCount = 1};
    VkCommandPool copy_pool, pool;
    VkCommandBuffer commands;
    VkBool32 supported;
    VkQueue queue;

    instance.p_vkGetPhysicalDeviceQueueFamilyProperties = driver_families;
    instance.p_vkGetPhysicalDeviceQueueFamilyProperties2 = driver_families2;
    instance.p_vkGetPhysicalDeviceSurfaceSupportKHR = driver_surface;
    vulkan_offer_copy_family(&instance);

    name_families();
    expect("a family for copies is offered, from the spare queue", "2: 7*1 4*1 ");
    host_queues = 1;
    name_families();
    expect("without a spare queue none is", "1: 7*1 ");
    host_queues = 2, host_families = 2;
    name_families();
    expect("nor where the host has one", "2: 7*2 4*2 ");
    host_families = 1;

    VkQueueFamilyGlobalPriorityPropertiesKHR more = {0};
    VkQueueFamilyProperties2 all[2] = {{0}, {.pNext = &more}};
    uint32_t count = 2;
    instance.p_vkGetPhysicalDeviceQueueFamilyProperties2(GPU, &count, all);
    write_down("%u: %x*%u %x*%u %u", count, all[0].queueFamilyProperties.queueFlags, all[0].queueFamilyProperties.queueCount,
               all[1].queueFamilyProperties.queueFlags, all[1].queueFamilyProperties.queueCount, more.priorityCount);
    expect("the second query agrees, with what is asked besides", "2: 7*1 4*1 3");

    instance.p_vkGetPhysicalDeviceSurfaceSupportKHR(GPU, 0, 0, &supported);
    write_down("%u", supported);
    instance.p_vkGetPhysicalDeviceSurfaceSupportKHR(GPU, COPY, 0, &supported);
    write_down("%u", supported);
    expect("the copy family does not present", "10");

    ask_for_queues(1, asked);
    expect("a client without the copy family gets what it asks for", "as asked");
    ask_for_queues(2, asked);
    expect("one with it gets the host's two queues", "0:0.5 1.0 ");
    ask_for_queues(1, asked + 1);
    expect("one with nothing else too", "0:1.0 1.0 ");

    physical_device.host.physical_device = GPU;
    device.physical_device = &physical_device;
    device.host.device = DEVICE;
    device.p_vkGetDeviceQueue = driver_queue;
    device.p_vkCreateCommandPool = driver_pool;
    device.p_vkDestroyCommandPool = driver_destroy_pool;
    device.p_vkAllocateCommandBuffers = driver_allocate;
    device.p_vkFreeCommandBuffers = driver_free;
    device.p_vkCreateBuffer = driver_buffer;
    device.p_vkCmdPipelineBarrier = driver_barrier;
    device.p_vkCmdPipelineBarrier2 = driver_barrier2;
    vulkan_translate_copy_family(&device);

    device.p_vkGetDeviceQueue(DEVICE, 0, 0, &queue);
    device.p_vkGetDeviceQueue(DEVICE, COPY, 0, &queue);
    expect("its queue is the host's last", "queue0.0 queue0.1 ");

    device.p_vkCreateCommandPool(DEVICE, &pool_info, NULL, &copy_pool);
    pool_info.queueFamilyIndex = 0;
    device.p_vkCreateCommandPool(DEVICE, &pool_info, NULL, &pool);
    expect("command pools are of the host's family", "pool0 pool0 ");
    allocate.commandPool = copy_pool, allocated = COPYING;
    device.p_vkAllocateCommandBuffers(DEVICE, &allocate, &commands);
    allocate.commandPool = pool, allocated = DRAWING;
    device.p_vkAllocateCommandBuffers(DEVICE, &allocate, &commands);

    transfer(COPYING, COPY, 0);
    expect("the copy queue releases with the transition", "-- --:7>5 ");
    transfer(DRAWING, COPY, 0);
    expect("the drawing queue acquires without one", "-- --:5>5 ");
    transfer(DRAWING, 0, COPY);
    expect("and the other way round", "-- --:7>5 ");
    transfer(COPYING, 0, COPY);
    expect("with the same halves", "-- --:5>5 ");
    transfer(COPYING, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
    expect("a barrier within a queue is left alone", "-- --:7>5 ");
    transfer(COPYING, COPY, COPY);
    expect("a family's own too", "00 00:7>5 ");
    transfer(COPYING, COPY, VK_QUEUE_FAMILY_EXTERNAL);
    expect("a transfer out of the device stays one", "0x 0x:7>5 ");

    VkImageMemoryBarrier2 image = {.srcQueueFamilyIndex = COPY, .dstQueueFamilyIndex = 0, .oldLayout = 7, .newLayout = 5};
    VkDependencyInfo dependency = {.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &image};
    device.p_vkCmdPipelineBarrier2(DRAWING, &dependency);
    expect("the newer barrier does the same", "--:5>5 ");

    share(2, both);
    expect("a buffer both families share is one family's for the host", "alone0 ");

    device.p_vkFreeCommandBuffers(DEVICE, copy_pool, 1, &(VkCommandBuffer){COPYING});
    transfer(COPYING, COPY, 0);
    expect("a freed command buffer is forgotten", "-- --:5>5 ");
    device.p_vkDestroyCommandPool(DEVICE, copy_pool, NULL);
    vulkan_forget_copy_family(&device);

    if (!failures) printf("PASS\n");
    return failures != 0;
}
