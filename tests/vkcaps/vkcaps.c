/* Prints the device's Vulkan version, extensions, the features DXVK asks for, and what a compressed
 * texture takes: a driver that decodes a format itself asks for four bytes a texel. */
#include <stdio.h>
#include <stdlib.h>
#include <vulkan/vulkan.h>

#define F(s, name) printf("%-48s %d\n", #s "." #name, (s).name)

static const struct { const char *name; VkFormat format; } textures[] =
{
    { "BC1", VK_FORMAT_BC1_RGBA_UNORM_BLOCK }, { "BC3", VK_FORMAT_BC3_UNORM_BLOCK },
    { "BC7", VK_FORMAT_BC7_UNORM_BLOCK }, { "ETC2-EAC", VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK },
    { "ASTC-4x4", VK_FORMAT_ASTC_4x4_UNORM_BLOCK }, { "RGBA8", VK_FORMAT_R8G8B8A8_UNORM },
};

static void print_textures( VkPhysicalDevice pd )
{
    float priority = 1;
    VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, 0, 1, &priority };
    VkDeviceCreateInfo info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &queue };
    VkDevice device;
    if (vkCreateDevice( pd, &info, NULL, &device )) { fprintf( stderr, "vkCreateDevice failed\n" ); return; }

    for (unsigned int i = 0; i < sizeof(textures) / sizeof(textures[0]); i++)
    {
        VkImageCreateInfo image_info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, textures[i].format,
                { 2048, 2048, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
        VkFormatProperties format;
        VkMemoryRequirements memory;
        VkImage image;
        vkGetPhysicalDeviceFormatProperties( pd, textures[i].format, &format );
        VkResult result = vkCreateImage( device, &image_info, NULL, &image );
        printf( "texture %-9s sampled %d create %d", textures[i].name,
                !!(format.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT), result );
        if (!result)
        {
            vkGetImageMemoryRequirements( device, image, &memory );
            printf( " bits/texel %.1f", memory.size * 8 / (2048.0 * 2048.0) );
            vkDestroyImage( device, image, NULL );
        }
        printf( "\n" );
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
    VkPhysicalDevice pd;
    vkEnumeratePhysicalDevices( instance, &count, &pd );
    if (!count) { fprintf( stderr, "no device\n" ); return 1; }

    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties( pd, &props );
    printf( "device %s api %u.%u.%u driver 0x%x maxPushConstantsSize %u\n", props.deviceName,
            VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion),
            VK_API_VERSION_PATCH(props.apiVersion), props.driverVersion, props.limits.maxPushConstantsSize );
    printf( "align texel %llu storage %llu uniform %llu\n",
            (unsigned long long)props.limits.minTexelBufferOffsetAlignment,
            (unsigned long long)props.limits.minStorageBufferOffsetAlignment,
            (unsigned long long)props.limits.minUniformBufferOffsetAlignment );

    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties( pd, NULL, &n, NULL );
    VkExtensionProperties *exts = calloc( n, sizeof(*exts) );
    vkEnumerateDeviceExtensionProperties( pd, NULL, &n, exts );
    for (uint32_t i = 0; i < n; i++) printf( "ext %s %u\n", exts[i].extensionName, exts[i].specVersion );

    uint32_t families = 0;
    vkGetPhysicalDeviceQueueFamilyProperties( pd, &families, NULL );
    VkQueueFamilyProperties *family = calloc( families, sizeof(*family) );
    vkGetPhysicalDeviceQueueFamilyProperties( pd, &families, family );
    for (uint32_t i = 0; i < families; i++)
        printf( "queue family %u: %u queues, flags %#x\n", i, family[i].queueCount, family[i].queueFlags );
    free( family );

    VkPhysicalDeviceVulkan13Features v13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features v12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, NULL };
    VkPhysicalDeviceVulkan11Features v11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12 };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11 };
    if (VK_API_VERSION_MINOR(props.apiVersion) >= 3) v12.pNext = &v13;
    vkGetPhysicalDeviceFeatures2( pd, &f2 );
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
    print_textures( pd );
    vkDestroyInstance( instance, NULL );
    return 0;
}
