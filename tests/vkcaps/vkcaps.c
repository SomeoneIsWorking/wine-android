/* Prints the device's Vulkan version, extensions, the features DXVK asks for, what a compressed texture
 * takes, and whether the device reads its texels right: a driver may do so and report it does not. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define F(s, name) printf("%-48s %d\n", #s "." #name, (s).name)

static const uint32_t sample_code[] = {
#include "sample.inc"
};

/* One 4x4 block of each format: the first texel red, the others blue, or 1 and 0 where it has fewer channels. */
#define COLOR 0x00, 0xf8, 0x1f, 0x00, 0x54, 0x55, 0x55, 0x55
#define RED 0xff, 0x00, 0x48, 0x92, 0x24, 0x49, 0x92, 0x24
#define ASTC 0x42, 0x00, 0x01, 0xfe, 0x01, 0x00, 0xfe, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0
#define OPAQUE 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff

static const struct
{
    const char *name;
    VkFormat format;
    unsigned char block[16];
    uint32_t first, others;
} textures[] =
{
    { "BC1", VK_FORMAT_BC1_RGBA_UNORM_BLOCK, { COLOR }, 0xff0000ff, 0xffff0000 },
    { "BC2", VK_FORMAT_BC2_UNORM_BLOCK, { OPAQUE, COLOR }, 0xff0000ff, 0xffff0000 },
    { "BC3", VK_FORMAT_BC3_UNORM_BLOCK, { RED, COLOR }, 0xff0000ff, 0x00ff0000 },
    { "BC4", VK_FORMAT_BC4_UNORM_BLOCK, { RED }, 0xff0000ff, 0xff000000 },
    { "BC5", VK_FORMAT_BC5_UNORM_BLOCK, { RED, RED }, 0xff00ffff, 0xff000000 },
    { "ASTC4x4", VK_FORMAT_ASTC_4x4_UNORM_BLOCK, { ASTC }, 0xff0000ff, 0xffff0000 },
};

static VkPhysicalDevice physical;
static VkDevice device;

static VkDeviceMemory allocate( const VkMemoryRequirements *needs, VkMemoryPropertyFlags flags )
{
    VkPhysicalDeviceMemoryProperties memory;
    VkMemoryAllocateInfo info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, needs->size };
    VkDeviceMemory result = VK_NULL_HANDLE;

    vkGetPhysicalDeviceMemoryProperties( physical, &memory );
    while (info.memoryTypeIndex < memory.memoryTypeCount
            && (!(needs->memoryTypeBits >> info.memoryTypeIndex & 1)
                || (memory.memoryTypes[info.memoryTypeIndex].propertyFlags & flags) != flags)) info.memoryTypeIndex++;
    vkAllocateMemory( device, &info, NULL, &result );
    return result;
}

static VkBuffer create_buffer( VkDeviceSize size, VkBufferUsageFlags usage, VkDeviceMemory *memory, void **data )
{
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size, usage };
    VkMemoryRequirements needs;
    VkBuffer buffer;

    vkCreateBuffer( device, &info, NULL, &buffer );
    vkGetBufferMemoryRequirements( device, buffer, &needs );
    *memory = allocate( &needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT );
    vkBindBufferMemory( device, buffer, *memory, 0 );
    vkMapMemory( device, *memory, 0, VK_WHOLE_SIZE, 0, data );
    return buffer;
}

struct reader
{
    VkQueue queue;
    VkBuffer source, target;
    unsigned char *block;
    uint32_t *texels;
    VkDescriptorSet set;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkCommandBuffer commands;
};

static void create_reader( struct reader *reader )
{
    VkDescriptorSetLayoutBinding bindings[] =
    {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
    };
    VkDescriptorPoolSize sizes[] = { { bindings[0].descriptorType, 1 }, { bindings[1].descriptorType, 1 } };
    VkDescriptorSetLayoutCreateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 2, bindings };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 2, sizes };
    VkDescriptorSetAllocateInfo set_allocate = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL };
    VkPipelineLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1 };
    VkShaderModuleCreateInfo shader_info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof(sample_code), sample_code };
    VkComputePipelineCreateInfo pipeline_info = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
    VkCommandPoolCreateInfo commands_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
            VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
    VkCommandBufferAllocateInfo commands_allocate = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL };
    VkDescriptorSetLayout set_layout;
    VkDescriptorPool pool;
    VkShaderModule shader;
    VkCommandPool command_pool;
    VkDeviceMemory memory;

    vkGetDeviceQueue( device, 0, 0, &reader->queue );
    reader->source = create_buffer( 16, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &memory, (void **)&reader->block );
    reader->target = create_buffer( 64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &memory, (void **)&reader->texels );
    vkCreateDescriptorSetLayout( device, &set_info, NULL, &set_layout );
    vkCreateDescriptorPool( device, &pool_info, NULL, &pool );
    set_allocate.descriptorPool = pool;
    set_allocate.descriptorSetCount = 1;
    set_allocate.pSetLayouts = &set_layout;
    vkAllocateDescriptorSets( device, &set_allocate, &reader->set );
    layout_info.pSetLayouts = &set_layout;
    vkCreatePipelineLayout( device, &layout_info, NULL, &reader->layout );
    vkCreateShaderModule( device, &shader_info, NULL, &shader );
    pipeline_info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    pipeline_info.stage.module = shader;
    pipeline_info.stage.pName = "main";
    pipeline_info.layout = reader->layout;
    vkCreateComputePipelines( device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &reader->pipeline );
    vkCreateCommandPool( device, &commands_info, NULL, &command_pool );
    commands_allocate.commandPool = command_pool;
    commands_allocate.commandBufferCount = 1;
    vkAllocateCommandBuffers( device, &commands_allocate, &reader->commands );
}

/* Uploads the block, samples it and compares each texel, a step of rounding allowed. */
static int reads_right( struct reader *reader, unsigned int texture )
{
    VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, textures[texture].format,
            { 4, 4, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
    VkImageViewCreateInfo view_info = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, VK_NULL_HANDLE,
            VK_IMAGE_VIEW_TYPE_2D, textures[texture].format, {0}, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorImageInfo image_info = { .imageLayout = VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorBufferInfo buffer_info = { reader->target, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet writes[] =
    {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, reader->set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image_info },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, reader->set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &buffer_info },
    };
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkImageMemoryBarrier to_general = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
            VK_NULL_HANDLE, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkMemoryBarrier uploaded = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT };
    VkMemoryBarrier read = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    VkBufferImageCopy copy = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, {0}, { 4, 4, 1 } };
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &reader->commands };
    VkMemoryRequirements needs;
    VkDeviceMemory memory;
    VkImage image;
    int right = 1;

    if (vkCreateImage( device, &info, NULL, &image )) return 0;
    vkGetImageMemoryRequirements( device, image, &needs );
    memory = allocate( &needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT );
    vkBindImageMemory( device, image, memory, 0 );
    view_info.image = to_general.image = image;
    if (vkCreateImageView( device, &view_info, NULL, &image_info.imageView )) return 0;
    vkCreateSampler( device, &sampler_info, NULL, &image_info.sampler );
    vkUpdateDescriptorSets( device, 2, writes, 0, NULL );
    memcpy( reader->block, textures[texture].block, sizeof(textures[texture].block) );
    memset( reader->texels, 0x5a, 64 );

    vkBeginCommandBuffer( reader->commands, &begin );
    vkCmdPipelineBarrier( reader->commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
            0, NULL, 0, NULL, 1, &to_general );
    vkCmdCopyBufferToImage( reader->commands, reader->source, image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy );
    vkCmdPipelineBarrier( reader->commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
            1, &uploaded, 0, NULL, 0, NULL );
    vkCmdBindPipeline( reader->commands, VK_PIPELINE_BIND_POINT_COMPUTE, reader->pipeline );
    vkCmdBindDescriptorSets( reader->commands, VK_PIPELINE_BIND_POINT_COMPUTE, reader->layout, 0, 1, &reader->set, 0, NULL );
    vkCmdDispatch( reader->commands, 1, 1, 1 );
    vkCmdPipelineBarrier( reader->commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
            1, &read, 0, NULL, 0, NULL );
    vkEndCommandBuffer( reader->commands );
    if (vkQueueSubmit( reader->queue, 1, &submit, VK_NULL_HANDLE ) || vkQueueWaitIdle( reader->queue )) return 0;

    for (unsigned int i = 0; i < 16; i++)
        for (unsigned int shift = 0; shift < 32; shift += 8)
            right &= abs( (int)(reader->texels[i] >> shift & 0xff)
                    - (int)((i ? textures[texture].others : textures[texture].first) >> shift & 0xff) ) <= 1;

    vkDestroySampler( device, image_info.sampler, NULL );
    vkDestroyImageView( device, image_info.imageView, NULL );
    vkDestroyImage( device, image, NULL );
    vkFreeMemory( device, memory, NULL );
    return right;
}

static void print_textures( void )
{
    float priority = 1;
    VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, 0, 1, &priority };
    VkDeviceCreateInfo info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &queue };
    struct reader reader;

    if (vkCreateDevice( physical, &info, NULL, &device )) { fprintf( stderr, "vkCreateDevice failed\n" ); return; }
    create_reader( &reader );

    for (unsigned int i = 0; i < sizeof(textures) / sizeof(textures[0]); i++)
    {
        VkFormatProperties format;
        vkGetPhysicalDeviceFormatProperties( physical, textures[i].format, &format );
        printf( "texture %s reported %d reads-right %d\n", textures[i].name,
                !!(format.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT), reads_right( &reader, i ) );
    }
    vkDestroyDevice( device, NULL );
}

int main(void)
{
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "vkcaps", 1, NULL, 0, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app };
    VkInstance instance;
    if (vkCreateInstance( &ici, NULL, &instance )) { fprintf( stderr, "vkCreateInstance failed\n" ); return 1; }

    uint32_t count = 1;
    vkEnumeratePhysicalDevices( instance, &count, &physical );
    if (!count) { fprintf( stderr, "no device\n" ); return 1; }

    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties( physical, &props );
    printf( "device %s api %u.%u.%u driver 0x%x maxPushConstantsSize %u\n", props.deviceName,
            VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion),
            VK_API_VERSION_PATCH(props.apiVersion), props.driverVersion, props.limits.maxPushConstantsSize );
    printf( "align texel %llu storage %llu uniform %llu\n",
            (unsigned long long)props.limits.minTexelBufferOffsetAlignment,
            (unsigned long long)props.limits.minStorageBufferOffsetAlignment,
            (unsigned long long)props.limits.minUniformBufferOffsetAlignment );

    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties( physical, NULL, &n, NULL );
    VkExtensionProperties *exts = calloc( n, sizeof(*exts) );
    vkEnumerateDeviceExtensionProperties( physical, NULL, &n, exts );
    for (uint32_t i = 0; i < n; i++) printf( "ext %s %u\n", exts[i].extensionName, exts[i].specVersion );

    uint32_t families = 0;
    vkGetPhysicalDeviceQueueFamilyProperties( physical, &families, NULL );
    VkQueueFamilyProperties *family = calloc( families, sizeof(*family) );
    vkGetPhysicalDeviceQueueFamilyProperties( physical, &families, family );
    for (uint32_t i = 0; i < families; i++)
        printf( "queue family %u: %u queues, flags %#x\n", i, family[i].queueCount, family[i].queueFlags );
    free( family );

    VkPhysicalDeviceVulkan13Features v13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features v12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, NULL };
    VkPhysicalDeviceVulkan11Features v11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12 };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11 };
    if (VK_API_VERSION_MINOR(props.apiVersion) >= 3) v12.pNext = &v13;
    vkGetPhysicalDeviceFeatures2( physical, &f2 );
    VkPhysicalDeviceFeatures c = f2.features;

    F(c, depthBiasClamp); F(c, depthClamp); F(c, dualSrcBlend); F(c, fillModeNonSolid);
    F(c, fragmentStoresAndAtomics); F(c, fullDrawIndexUint32); F(c, geometryShader); F(c, imageCubeArray);
    F(c, independentBlend); F(c, multiDrawIndirect); F(c, multiViewport); F(c, occlusionQueryPrecise);
    F(c, robustBufferAccess); F(c, sampleRateShading); F(c, samplerAnisotropy); F(c, shaderClipDistance);
    F(c, shaderCullDistance); F(c, shaderImageGatherExtended); F(c, shaderInt16); F(c, shaderInt64);
    F(c, shaderFloat64); F(c, shaderSampledImageArrayDynamicIndexing); F(c, textureCompressionBC);
    F(c, textureCompressionASTC_LDR); F(c, textureCompressionETC2); F(c, tessellationShader);
    F(c, logicOp); F(c, variableMultisampleRate); F(c, vertexPipelineStoresAndAtomics);
    F(c, shaderStorageImageReadWithoutFormat); F(c, shaderStorageImageWriteWithoutFormat);
    F(v11, shaderDrawParameters); F(v11, storageBuffer16BitAccess);
    F(v12, bufferDeviceAddress); F(v12, descriptorIndexing); F(v12, storageBuffer8BitAccess);
    F(v12, descriptorBindingSampledImageUpdateAfterBind); F(v12, descriptorBindingUpdateUnusedWhilePending);
    F(v12, descriptorBindingPartiallyBound); F(v12, hostQueryReset); F(v12, runtimeDescriptorArray);
    F(v12, samplerMirrorClampToEdge); F(v12, scalarBlockLayout); F(v12, shaderInt8);
    F(v12, timelineSemaphore); F(v12, uniformBufferStandardLayout); F(v12, vulkanMemoryModel);
    F(v12, drawIndirectCount); F(v12, separateDepthStencilLayouts);
    if (v12.pNext) {
        F(v13, inlineUniformBlock); F(v13, computeFullSubgroups); F(v13, dynamicRendering); F(v13, maintenance4);
        F(v13, shaderDemoteToHelperInvocation); F(v13, shaderZeroInitializeWorkgroupMemory);
        F(v13, subgroupSizeControl); F(v13, synchronization2);
    }
    print_textures();
    vkDestroyInstance( instance, NULL );
    return 0;
}
