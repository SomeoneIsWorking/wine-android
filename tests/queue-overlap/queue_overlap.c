/* How long a tiny copy takes to finish while another queue, or the same one, is busy drawing.
 *
 * A game that uploads with a copy and waits for it holds its frame back for as long as this says.
 * Prints, for each way to give the copy a queue, the milliseconds until its fence and until the
 * drawing's. Needs no window. Built with the NDK: clang -lvulkan, with the shaders as headers
 * (glslc -mfmt=c). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

#define WIDTH 1920
#define HEIGHT 1080
#define PASSES 12
#define ROUNDS 20
#define COPY_SIZE 65536
#define CHECK( call ) do { VkResult r = (call); if (r) { fprintf( stderr, "%s: %d\n", #call, r ); exit( 1 ); } } while (0)

static const uint32_t vert_code[] =
#include "busy.vert.h"
;
static const uint32_t frag_code[] =
#include "busy.frag.h"
;

struct way
{
    const char *name;
    uint32_t queue;                       /* the copy's queue; the drawing has 0 */
    float priority;                       /* of the drawing's queue; the copy's has 1 */
    VkQueueGlobalPriorityKHR global;      /* of the family, 0 for none */
};

static const struct way ways[] =
{
    { "the same queue", 0, 1.0f, 0 },
    { "a second queue", 1, 1.0f, 0 },
    { "a second queue, the drawing's at priority 0", 1, 0.0f, 0 },
    { "a second queue, drawing at 0, family at high priority", 1, 0.0f, VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR },
};

static double now( void )
{
    struct timespec t;
    clock_gettime( CLOCK_MONOTONIC, &t );
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static uint32_t memory_type( VkPhysicalDevice pd, uint32_t bits, VkMemoryPropertyFlags want )
{
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties( pd, &props );
    for (uint32_t i = 0; i < props.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & want) == want) return i;
    fprintf( stderr, "no memory type\n" );
    exit( 1 );
}

static VkBuffer make_buffer( VkPhysicalDevice pd, VkDevice device, VkBufferUsageFlags usage, VkMemoryPropertyFlags want )
{
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, COPY_SIZE, usage };
    VkMemoryRequirements need;
    VkDeviceMemory memory;
    VkBuffer buffer;
    CHECK( vkCreateBuffer( device, &info, NULL, &buffer ) );
    vkGetBufferMemoryRequirements( device, buffer, &need );
    VkMemoryAllocateInfo alloc = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, need.size, memory_type( pd, need.memoryTypeBits, want ) };
    CHECK( vkAllocateMemory( device, &alloc, NULL, &memory ) );
    CHECK( vkBindBufferMemory( device, buffer, memory, 0 ) );
    return buffer;
}

static VkShaderModule module( VkDevice device, const uint32_t *code, size_t size )
{
    VkShaderModuleCreateInfo info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, size, code };
    VkShaderModule made;
    CHECK( vkCreateShaderModule( device, &info, NULL, &made ) );
    return made;
}

static VkCommandBuffer begin( VkDevice device )
{
    VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferBeginInfo begin_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkCommandPool pool;
    VkCommandBuffer cmd;
    CHECK( vkCreateCommandPool( device, &pool_info, NULL, &pool ) );
    VkCommandBufferAllocateInfo info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
    CHECK( vkAllocateCommandBuffers( device, &info, &cmd ) );
    CHECK( vkBeginCommandBuffer( cmd, &begin_info ) );
    return cmd;
}

static VkCommandBuffer record_drawing( VkPhysicalDevice pd, VkDevice device )
{
    VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;
    VkImageCreateInfo image_info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, format, { WIDTH, HEIGHT, 1 }, 1, 1,
                                     VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT };
    VkMemoryRequirements need;
    VkDeviceMemory memory;
    VkImage image;
    CHECK( vkCreateImage( device, &image_info, NULL, &image ) );
    vkGetImageMemoryRequirements( device, image, &need );
    VkMemoryAllocateInfo alloc = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, need.size,
                                   memory_type( pd, need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT ) };
    CHECK( vkAllocateMemory( device, &alloc, NULL, &memory ) );
    CHECK( vkBindImageMemory( device, image, memory, 0 ) );

    VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, image, VK_IMAGE_VIEW_TYPE_2D, format, { 0 },
                                        { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView view;
    CHECK( vkCreateImageView( device, &view_info, NULL, &view ) );
    VkAttachmentDescription attachment = { 0, format, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
                                           VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED,
                                           VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference reference = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 1, &reference };
    VkSubpassDependency after = { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                  VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT };
    VkRenderPassCreateInfo pass_info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 1, &attachment, 1, &subpass, 1, &after };
    VkRenderPass pass;
    CHECK( vkCreateRenderPass( device, &pass_info, NULL, &pass ) );
    VkFramebufferCreateInfo framebuffer_info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, pass, 1, &view, WIDTH, HEIGHT, 1 };
    VkFramebuffer framebuffer;
    CHECK( vkCreateFramebuffer( device, &framebuffer_info, NULL, &framebuffer ) );

    VkPipelineShaderStageCreateInfo stages[] =
    {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, module( device, vert_code, sizeof(vert_code) ), "main" },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, module( device, frag_code, sizeof(frag_code) ), "main" },
    };
    VkPipelineVertexInputStateCreateInfo input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkViewport viewport = { 0, 0, WIDTH, HEIGHT, 0, 1 };
    VkRect2D area = { { 0, 0 }, { WIDTH, HEIGHT } };
    VkPipelineViewportStateCreateInfo viewports = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &viewport, 1, &area };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1 };
    VkPipelineMultisampleStateCreateInfo samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, NULL, 0, VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState blend = { .colorWriteMask = 0xf };
    VkPipelineColorBlendStateCreateInfo blending = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &blend };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPipelineLayout layout;
    VkPipeline pipeline;
    CHECK( vkCreatePipelineLayout( device, &layout_info, NULL, &layout ) );
    VkGraphicsPipelineCreateInfo pipeline_info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, 2, stages, &input, &assembly, NULL,
                                                   &viewports, &raster, &samples, NULL, &blending, NULL, layout, pass };
    CHECK( vkCreateGraphicsPipelines( device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &pipeline ) );

    VkCommandBuffer cmd = begin( device );
    VkClearValue clear = { 0 };
    VkRenderPassBeginInfo pass_begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, pass, framebuffer, area, 1, &clear };
    for (int i = 0; i < PASSES; i++)
    {
        vkCmdBeginRenderPass( cmd, &pass_begin, VK_SUBPASS_CONTENTS_INLINE );
        vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline );
        vkCmdDraw( cmd, 3, 1, 0, 0 );
        vkCmdEndRenderPass( cmd );
    }
    CHECK( vkEndCommandBuffer( cmd ) );
    return cmd;
}

static VkCommandBuffer record_copy( VkPhysicalDevice pd, VkDevice device )
{
    VkBuffer from = make_buffer( pd, device, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT );
    VkBuffer to = make_buffer( pd, device, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT );
    VkCommandBuffer cmd = begin( device );
    VkBufferCopy region = { 0, 0, COPY_SIZE };
    vkCmdCopyBuffer( cmd, from, to, 1, &region );
    CHECK( vkEndCommandBuffer( cmd ) );
    return cmd;
}

static int measure( VkPhysicalDevice pd, const struct way *way )
{
    float priorities[2] = { way->priority, 1.0f };
    VkDeviceQueueGlobalPriorityCreateInfoKHR global = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO_KHR, NULL, way->global };
    VkDeviceQueueCreateInfo queues = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, way->global ? &global : NULL, 0, 0, way->queue + 1, priorities };
    const char *extension = VK_EXT_GLOBAL_PRIORITY_EXTENSION_NAME;
    VkDeviceCreateInfo device_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &queues, 0, NULL, way->global ? 1 : 0, &extension };
    VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkQueue drawing_queue, copy_queue;
    VkFence drawn, copied;
    VkDevice device;
    double copy_ms = 0, draw_ms = 0;
    VkResult result;

    if ((result = vkCreateDevice( pd, &device_info, NULL, &device )))
    {
        printf( "%-56s no device (%d)\n", way->name, result );
        return 0;
    }
    vkGetDeviceQueue( device, 0, 0, &drawing_queue );
    vkGetDeviceQueue( device, 0, way->queue, &copy_queue );
    CHECK( vkCreateFence( device, &fence_info, NULL, &drawn ) );
    CHECK( vkCreateFence( device, &fence_info, NULL, &copied ) );
    VkCommandBuffer drawing = record_drawing( pd, device ), copy = record_copy( pd, device );
    VkSubmitInfo draw_submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &drawing };
    VkSubmitInfo copy_submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &copy };

    for (int i = -2; i < ROUNDS; i++) /* the first two warm up */
    {
        struct timespec into_the_drawing = { 0, 2000000 };
        double start = now(), copy_start;
        CHECK( vkQueueSubmit( drawing_queue, 1, &draw_submit, drawn ) );
        nanosleep( &into_the_drawing, NULL );
        copy_start = now();
        CHECK( vkQueueSubmit( copy_queue, 1, &copy_submit, copied ) );
        CHECK( vkWaitForFences( device, 1, &copied, VK_TRUE, UINT64_MAX ) );
        if (i >= 0) copy_ms += now() - copy_start;
        CHECK( vkWaitForFences( device, 1, &drawn, VK_TRUE, UINT64_MAX ) );
        if (i >= 0) draw_ms += now() - start;
        CHECK( vkResetFences( device, 1, &copied ) );
        CHECK( vkResetFences( device, 1, &drawn ) );
    }
    printf( "%-56s copy %6.2f ms, drawing %6.2f ms\n", way->name, copy_ms / ROUNDS, draw_ms / ROUNDS );
    return 1;
}

int main( void )
{
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "queue-overlap", 1, NULL, 0, VK_API_VERSION_1_1 };
    VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app };
    VkInstance instance;
    VkPhysicalDevice pd;
    uint32_t count = 1;
    VkResult result;

    CHECK( vkCreateInstance( &info, NULL, &instance ) );
    result = vkEnumeratePhysicalDevices( instance, &count, &pd );
    if ((result && result != VK_INCOMPLETE) || !count) { fprintf( stderr, "no Vulkan device\n" ); return 1; }
    for (size_t i = 0; i < sizeof(ways) / sizeof(ways[0]); i++) measure( pd, &ways[i] );
    return 0;
}
