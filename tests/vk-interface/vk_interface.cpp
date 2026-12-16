// Draws into a 4x4 RGBA8 target with plain Vulkan and checks the texels read back: vertex outputs
// read by fragment inputs of another name (DXVK's HUD text shaders), of the same name and with no
// names, and gl_DrawID across a two-draw vkCmdDrawIndirect (the HUD draws its text that way).
// Prints one PASS or FAIL line per check; exits nonzero on any failure.
#include <cstdio>
#include <cstring>
#include <vector>

#include <vulkan/vulkan.h>

#include "vk_interface_shaders.h"

namespace vk_interface {

inline constexpr uint32_t Size = 4;

class Probe {
public:
    bool init()
    {
        VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "vk_interface";
        app.apiVersion = VK_API_VERSION_1_1;
        VkInstanceCreateInfo instanceInfo = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        instanceInfo.pApplicationInfo = &app;
        if (vkCreateInstance(&instanceInfo, nullptr, &m_instance) != VK_SUCCESS) {
            std::printf("FAIL vkCreateInstance\n");
            return false;
        }
        uint32_t count = 1;
        vkEnumeratePhysicalDevices(m_instance, &count, &m_physical);
        if (count == 0) {
            std::printf("FAIL no Vulkan device\n");
            return false;
        }
        VkPhysicalDeviceProperties props = {};
        vkGetPhysicalDeviceProperties(m_physical, &props);
        std::printf("device %s\n", props.deviceName);

        VkPhysicalDeviceShaderDrawParametersFeatures drawParameters = {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES};
        VkPhysicalDeviceFeatures2 features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features.pNext = &drawParameters;
        vkGetPhysicalDeviceFeatures2(m_physical, &features);
        m_multiDraw = features.features.multiDrawIndirect && drawParameters.shaderDrawParameters;
        VkPhysicalDeviceShaderDrawParametersFeatures enabledParameters = {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES};
        enabledParameters.shaderDrawParameters = m_multiDraw;
        VkPhysicalDeviceFeatures2 enabled = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        enabled.pNext = &enabledParameters;
        enabled.features.multiDrawIndirect = m_multiDraw;

        float priority = 1.0f;
        VkDeviceQueueCreateInfo queueInfo = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueInfo.queueFamilyIndex = 0;
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &priority;
        VkDeviceCreateInfo deviceInfo = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        deviceInfo.pNext = &enabled;
        deviceInfo.queueCreateInfoCount = 1;
        deviceInfo.pQueueCreateInfos = &queueInfo;
        if (vkCreateDevice(m_physical, &deviceInfo, nullptr, &m_device) != VK_SUCCESS) {
            std::printf("FAIL vkCreateDevice\n");
            return false;
        }
        vkGetDeviceQueue(m_device, 0, 0, &m_queue);

        createTarget();
        m_readback = createBuffer(Size * Size * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, m_readbackMemory);
        m_indirect = createBuffer(2 * sizeof(VkDrawIndirectCommand),
                                  VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, m_indirectMemory);
        VkDrawIndirectCommand *draws = nullptr;
        vkMapMemory(m_device, m_indirectMemory, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void **>(&draws));
        draws[0] = {6, 1, 0, 0};
        draws[1] = {6, 1, 0, 0};
        vkUnmapMemory(m_device, m_indirectMemory);

        VkPipelineLayoutCreateInfo layoutInfo = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        vkCreatePipelineLayout(m_device, &layoutInfo, nullptr, &m_layout);
        VkCommandPoolCreateInfo poolInfo = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        vkCreateCommandPool(m_device, &poolInfo, nullptr, &m_pool);
        VkCommandBufferAllocateInfo cmdInfo = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmdInfo.commandPool = m_pool;
        cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount = 1;
        vkAllocateCommandBuffers(m_device, &cmdInfo, &m_cmd);
        VkFenceCreateInfo fenceInfo = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkCreateFence(m_device, &fenceInfo, nullptr, &m_fence);
        return true;
    }

    void run()
    {
        // Constant outputs (0.2, 0.4) color and (0.25, 0.5) texcoord read back as RGBA8
        const unsigned interfaceTexel = 0x80406633u;
        checkDraw("fragment inputs named apart from the vertex outputs", iface_vert, sizeof(iface_vert),
                  iface_hud_frag, sizeof(iface_hud_frag), false, interfaceTexel, interfaceTexel);
        checkDraw("fragment inputs named like the vertex outputs", iface_vert, sizeof(iface_vert),
                  iface_match_frag, sizeof(iface_match_frag), false, interfaceTexel, interfaceTexel);
        checkDraw("vertex outputs and fragment inputs without names", iface_vert_stripped,
                  sizeof(iface_vert_stripped), iface_hud_frag_stripped,
                  sizeof(iface_hud_frag_stripped), false, interfaceTexel, interfaceTexel);
        if (!m_multiDraw) {
            std::printf("SKIP gl_DrawID: multiDrawIndirect or shaderDrawParameters missing\n");
            return;
        }
        checkDraw("gl_DrawID in a two-draw indirect call without names", drawid_vert_stripped,
                  sizeof(drawid_vert_stripped), iface_hud_frag_stripped,
                  sizeof(iface_hud_frag_stripped), true, 0xff0000ffu, 0xff00ff00u);
        checkDraw("gl_DrawID in a two-draw indirect call with the HUD's names", drawid_vert,
                  sizeof(drawid_vert), iface_hud_frag, sizeof(iface_hud_frag), true, 0xff0000ffu,
                  0xff00ff00u);
    }

    int failures() const
    {
        return m_failures;
    }

private:
    uint32_t memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const
    {
        VkPhysicalDeviceMemoryProperties props = {};
        vkGetPhysicalDeviceMemoryProperties(m_physical, &props);
        for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
            if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) {
                return i;
            }
        }
        return 0;
    }

    VkBuffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkDeviceMemory &memory)
    {
        VkBufferCreateInfo info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage;
        VkBuffer buffer = VK_NULL_HANDLE;
        vkCreateBuffer(m_device, &info, nullptr, &buffer);
        VkMemoryRequirements req = {};
        vkGetBufferMemoryRequirements(m_device, buffer, &req);
        VkMemoryAllocateInfo alloc = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                                   VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        vkAllocateMemory(m_device, &alloc, nullptr, &memory);
        vkBindBufferMemory(m_device, buffer, memory, 0);
        return buffer;
    }

    void createTarget()
    {
        VkImageCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {Size, Size, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        vkCreateImage(m_device, &info, nullptr, &m_image);
        VkMemoryRequirements req = {};
        vkGetImageMemoryRequirements(m_device, m_image, &req);
        VkMemoryAllocateInfo alloc = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vkAllocateMemory(m_device, &alloc, nullptr, &m_imageMemory);
        vkBindImageMemory(m_device, m_image, m_imageMemory, 0);

        VkImageViewCreateInfo viewInfo = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = m_image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = info.format;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCreateImageView(m_device, &viewInfo, nullptr, &m_view);

        VkAttachmentDescription attachment = {};
        attachment.format = info.format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass = {};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &ref;
        VkSubpassDependency dependency = {};
        dependency.srcSubpass = 0;
        dependency.dstSubpass = VK_SUBPASS_EXTERNAL;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
        dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dependency.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        VkRenderPassCreateInfo passInfo = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        passInfo.attachmentCount = 1;
        passInfo.pAttachments = &attachment;
        passInfo.subpassCount = 1;
        passInfo.pSubpasses = &subpass;
        passInfo.dependencyCount = 1;
        passInfo.pDependencies = &dependency;
        vkCreateRenderPass(m_device, &passInfo, nullptr, &m_pass);

        VkFramebufferCreateInfo fbInfo = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbInfo.renderPass = m_pass;
        fbInfo.attachmentCount = 1;
        fbInfo.pAttachments = &m_view;
        fbInfo.width = Size;
        fbInfo.height = Size;
        fbInfo.layers = 1;
        vkCreateFramebuffer(m_device, &fbInfo, nullptr, &m_framebuffer);
    }

    VkShaderModule createModule(const uint8_t *code, size_t size)
    {
        std::vector<uint32_t> words(size / 4);
        std::memcpy(words.data(), code, size);
        VkShaderModuleCreateInfo info = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = size;
        info.pCode = words.data();
        VkShaderModule module = VK_NULL_HANDLE;
        vkCreateShaderModule(m_device, &info, nullptr, &module);
        return module;
    }

    VkPipeline createPipeline(VkShaderModule vs, VkShaderModule fs)
    {
        VkPipelineShaderStageCreateInfo stages[2] = {};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                     VK_SHADER_STAGE_VERTEX_BIT, vs, "main"};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                     VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main"};
        VkPipelineVertexInputStateCreateInfo vertexInput = {
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly = {
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport viewport = {0.0f, 0.0f, float(Size), float(Size), 0.0f, 1.0f};
        VkRect2D scissor = {{0, 0}, {Size, Size}};
        VkPipelineViewportStateCreateInfo viewportState = {
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewportState.viewportCount = 1;
        viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1;
        viewportState.pScissors = &scissor;
        VkPipelineRasterizationStateCreateInfo raster = {
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample = {
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend = {};
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                               VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blendState = {
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blendState.attachmentCount = 1;
        blendState.pAttachments = &blend;
        VkGraphicsPipelineCreateInfo info = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &vertexInput;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewportState;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &blendState;
        info.layout = m_layout;
        info.renderPass = m_pass;
        VkPipeline pipeline = VK_NULL_HANDLE;
        vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
        return pipeline;
    }

    void checkDraw(const char *what, const uint8_t *vsCode, size_t vsSize, const uint8_t *fsCode,
                   size_t fsSize, bool indirect, unsigned left, unsigned right)
    {
        VkShaderModule vs = createModule(vsCode, vsSize);
        VkShaderModule fs = createModule(fsCode, fsSize);
        VkPipeline pipeline = createPipeline(vs, fs);

        VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(m_cmd, &begin);
        VkClearValue clear = {};
        VkRenderPassBeginInfo passBegin = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        passBegin.renderPass = m_pass;
        passBegin.framebuffer = m_framebuffer;
        passBegin.renderArea = {{0, 0}, {Size, Size}};
        passBegin.clearValueCount = 1;
        passBegin.pClearValues = &clear;
        vkCmdBeginRenderPass(m_cmd, &passBegin, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(m_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        if (indirect) {
            vkCmdDrawIndirect(m_cmd, m_indirect, 0, 2, sizeof(VkDrawIndirectCommand));
        } else {
            vkCmdDraw(m_cmd, 3, 1, 0, 0);
        }
        vkCmdEndRenderPass(m_cmd);
        VkBufferImageCopy region = {};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {Size, Size, 1};
        vkCmdCopyImageToBuffer(m_cmd, m_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_readback, 1,
                               &region);
        VkMemoryBarrier barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(m_cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                             &barrier, 0, nullptr, 0, nullptr);
        vkEndCommandBuffer(m_cmd);

        VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &m_cmd;
        vkResetFences(m_device, 1, &m_fence);
        vkQueueSubmit(m_queue, 1, &submit, m_fence);
        vkWaitForFences(m_device, 1, &m_fence, VK_TRUE, UINT64_MAX);

        const unsigned *texels = nullptr;
        vkMapMemory(m_device, m_readbackMemory, 0, VK_WHOLE_SIZE, 0,
                    reinterpret_cast<void **>(const_cast<unsigned **>(&texels)));
        const unsigned gotLeft = texels[Size + 0];
        const unsigned gotRight = texels[Size + Size - 1];
        vkUnmapMemory(m_device, m_readbackMemory);
        check(what, gotLeft, left, gotRight, right);

        vkDestroyPipeline(m_device, pipeline, nullptr);
        vkDestroyShaderModule(m_device, fs, nullptr);
        vkDestroyShaderModule(m_device, vs, nullptr);
    }

    static bool near(unsigned got, unsigned expected)
    {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            const int a = int((got >> shift) & 0xffu);
            const int b = int((expected >> shift) & 0xffu);
            if (a - b > 1 || b - a > 1) {
                return false;
            }
        }
        return true;
    }

    void check(const char *what, unsigned left, unsigned wantLeft, unsigned right, unsigned wantRight)
    {
        const bool pass = near(left, wantLeft) && near(right, wantRight);
        m_failures += pass ? 0 : 1;
        std::printf("%s %s: 0x%08x 0x%08x (expected 0x%08x 0x%08x)\n", pass ? "PASS" : "FAIL", what,
                    left, right, wantLeft, wantRight);
    }

    VkInstance m_instance = VK_NULL_HANDLE;
    VkPhysicalDevice m_physical = VK_NULL_HANDLE;
    VkDevice m_device = VK_NULL_HANDLE;
    VkQueue m_queue = VK_NULL_HANDLE;
    VkImage m_image = VK_NULL_HANDLE;
    VkDeviceMemory m_imageMemory = VK_NULL_HANDLE;
    VkImageView m_view = VK_NULL_HANDLE;
    VkRenderPass m_pass = VK_NULL_HANDLE;
    VkFramebuffer m_framebuffer = VK_NULL_HANDLE;
    VkBuffer m_readback = VK_NULL_HANDLE;
    VkDeviceMemory m_readbackMemory = VK_NULL_HANDLE;
    VkBuffer m_indirect = VK_NULL_HANDLE;
    VkDeviceMemory m_indirectMemory = VK_NULL_HANDLE;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkCommandPool m_pool = VK_NULL_HANDLE;
    VkCommandBuffer m_cmd = VK_NULL_HANDLE;
    VkFence m_fence = VK_NULL_HANDLE;
    bool m_multiDraw = false;
    int m_failures = 0;
};

} // namespace vk_interface

int main()
{
    vk_interface::Probe probe;
    if (!probe.init()) {
        return 1;
    }
    probe.run();
    return probe.failures() == 0 ? 0 : 1;
}
