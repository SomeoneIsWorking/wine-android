/* What a driver asks for a buffer's memory, plain and as one an Android hardware buffer can back,
 * and what memory a BLOB hardware buffer imports as. Runs on the device from adb, without Wine. */
#define VK_USE_PLATFORM_ANDROID_KHR
#include <android/hardware_buffer.h>
#include <linux/dma-buf.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

static VkDevice device;

static VkMemoryRequirements show_buffer( VkDeviceSize size, VkBufferUsageFlags usage, VkBool32 external, VkBuffer *kept )
{
    VkExternalMemoryBufferCreateInfo external_info = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID };
    VkBufferCreateInfo info = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .pNext = external ? &external_info : NULL,
                                .size = size, .usage = usage };
    VkMemoryRequirements requirements = {0};
    VkBuffer buffer = VK_NULL_HANDLE;
    VkResult res = vkCreateBuffer( device, &info, NULL, &buffer );
    if (!res) vkGetBufferMemoryRequirements( device, buffer, &requirements );
    printf( "%-8s size %9llu usage %#7x: res %d, needs %llu, align %llu, types %#x\n", external ? "hardware" : "plain",
            (unsigned long long)size, usage, res, (unsigned long long)requirements.size,
            (unsigned long long)requirements.alignment, requirements.memoryTypeBits );
    if (kept) *kept = buffer;
    else if (buffer) vkDestroyBuffer( device, buffer, NULL );
    return requirements;
}

static void show_import( VkDeviceSize size, uint64_t cpu, const char *name )
{
    AHardwareBuffer_Desc desc = { .width = size, .height = 1, .layers = 1, .format = AHARDWAREBUFFER_FORMAT_BLOB,
                                  .usage = AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER | cpu };
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID get_properties =
        (void *)vkGetDeviceProcAddr( device, "vkGetAndroidHardwareBufferPropertiesANDROID" );
    VkAndroidHardwareBufferPropertiesANDROID properties = { .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID };
    AHardwareBuffer *hardware = NULL;
    int err = AHardwareBuffer_allocate( &desc, &hardware );
    VkResult res;
    if (err) { printf( "import %s size %llu: allocate failed %d\n", name, (unsigned long long)size, err ); return; }
    res = get_properties( device, hardware, &properties );
    printf( "import %s size %llu: res %d, takes %llu, types %#x\n", name, (unsigned long long)size, res,
            (unsigned long long)properties.allocationSize, properties.memoryTypeBits );
    for (uint32_t type = 0; type < 32; type++)
    {
        for (int external = 0; external < 2; external++)
        {
            VkImportAndroidHardwareBufferInfoANDROID import = { .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID, .buffer = hardware };
            VkMemoryAllocateInfo allocate = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &import,
                                              .allocationSize = properties.allocationSize, .memoryTypeIndex = type };
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkBuffer buffer = VK_NULL_HANDLE;
            VkResult bound = VK_NOT_READY;
            if (!(properties.memoryTypeBits & (1u << type))) continue;
            res = vkAllocateMemory( device, &allocate, NULL, &memory );
            show_buffer( size, 0x219ff, external, &buffer );
            if (!res) bound = vkBindBufferMemory( device, buffer, memory, 0 );
            printf( "  type %u, %s buffer: allocate %d, bind %d\n", type, external ? "hardware" : "plain", res, bound );
            if (buffer) vkDestroyBuffer( device, buffer, NULL );
            if (memory) vkFreeMemory( device, memory, NULL );
        }
    }
    AHardwareBuffer_release( hardware );
}

/* Binds a buffer to memory of its own type, as a graphics layer's shared chunks do. */
static void show_bind( uint32_t type, VkDeviceSize size, VkBufferUsageFlags usage, VkBool32 external, VkBool32 address )
{
    VkMemoryAllocateFlagsInfo flags = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
    VkMemoryAllocateInfo allocate = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = address ? &flags : NULL,
                                      .allocationSize = size, .memoryTypeIndex = type };
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkResult res = vkAllocateMemory( device, &allocate, NULL, &memory ), bound = VK_NOT_READY;
    show_buffer( size, usage, external, &buffer );
    if (!res) bound = vkBindBufferMemory( device, buffer, memory, 0 );
    printf( "  own type %u, %s buffer%s: allocate %d, bind %d\n", type, external ? "hardware" : "plain",
            address ? " with addresses" : "", res, bound );
    if (buffer) vkDestroyBuffer( device, buffer, NULL );
    if (memory) vkFreeMemory( device, memory, NULL );
}

struct mapped_buffer
{
    AHardwareBuffer *hardware;
    VkDeviceMemory memory;
    VkBuffer buffer;
    int fd;
    uint32_t *words;
};

/* The first descriptor that holds the whole buffer, as win32u takes it. */
static int buffer_fd( AHardwareBuffer *hardware, size_t size )
{
    char data[4096], control[CMSG_SPACE( 16 * sizeof(int) )];
    struct iovec iov = { .iov_base = data, .iov_len = sizeof(data) };
    struct msghdr msg = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof(control) };
    int sockets[2], fd = -1;

    if (socketpair( AF_UNIX, SOCK_SEQPACKET, 0, sockets )) return -1;
    if (AHardwareBuffer_sendHandleToUnixSocket( hardware, sockets[0] ) || recvmsg( sockets[1], &msg, 0 ) <= 0) return -1;
    for (struct cmsghdr *cmsg = CMSG_FIRSTHDR( &msg ); cmsg; cmsg = CMSG_NXTHDR( &msg, cmsg ))
        for (size_t i = 0; i < (cmsg->cmsg_len - CMSG_LEN( 0 )) / sizeof(int); i++)
            if (fd == -1 && lseek( ((int *)CMSG_DATA( cmsg ))[i], 0, SEEK_END ) >= (off_t)size) fd = ((int *)CMSG_DATA( cmsg ))[i];
    close( sockets[0] );
    close( sockets[1] );
    return fd;
}

/* A plain buffer over an imported hardware buffer, with a mapping of its own. */
static int create_mapped( struct mapped_buffer *b, size_t size, uint64_t cpu )
{
    AHardwareBuffer_Desc desc = { .width = size, .height = 1, .layers = 1, .format = AHARDWAREBUFFER_FORMAT_BLOB,
                                  .usage = AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER | cpu };
    VkImportAndroidHardwareBufferInfoANDROID import = { .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID };
    VkMemoryAllocateInfo allocate = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &import, .allocationSize = size, .memoryTypeIndex = 4 };
    VkBufferCreateInfo info = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = 0x219ff };
    if (AHardwareBuffer_allocate( &desc, &b->hardware )) return 0;
    import.buffer = b->hardware;
    if (vkAllocateMemory( device, &allocate, NULL, &b->memory )) return 0;
    if (vkCreateBuffer( device, &info, NULL, &b->buffer ) || vkBindBufferMemory( device, b->buffer, b->memory, 0 )) return 0;
    if ((b->fd = buffer_fd( b->hardware, size )) == -1) return 0;
    b->words = mmap( NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, b->fd, 0 );
    return b->words != MAP_FAILED;
}

static void sync_mapping( struct mapped_buffer *b, uint64_t flags )
{
    struct dma_buf_sync sync = { .flags = flags };
    if (ioctl( b->fd, DMA_BUF_IOCTL_SYNC, &sync )) perror( "sync" );
}

/* Sends patterns through the GPU and back between two mappings, with and without cache maintenance. */
static void show_copy( uint64_t cpu, int synced, const char *name )
{
    enum { size = 4194304, words = size / 4 };
    struct mapped_buffer up = {0}, down = {0};
    VkCommandPoolCreateInfo pool_info = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo commands_info = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandBufferCount = 1 };
    VkCommandBufferBeginInfo begin = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkMemoryBarrier barrier = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
    VkBufferCopy copy = { .size = size };
    VkSubmitInfo submit = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1 };
    VkCommandPool pool;
    VkCommandBuffer commands;
    VkQueue queue;
    uint32_t wrong = 0;
    volatile uint32_t warmed = 0;

    if (!create_mapped( &up, size, cpu ) || !create_mapped( &down, size, cpu )) { printf( "copy %s: no buffers\n", name ); return; }
    vkGetDeviceQueue( device, 0, 0, &queue );
    vkCreateCommandPool( device, &pool_info, NULL, &pool );
    commands_info.commandPool = pool;
    vkAllocateCommandBuffers( device, &commands_info, &commands );
    vkBeginCommandBuffer( commands, &begin );
    vkCmdCopyBuffer( commands, up.buffer, down.buffer, 1, &copy );
    vkCmdPipelineBarrier( commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, NULL, 0, NULL );
    vkEndCommandBuffer( commands );
    submit.pCommandBuffers = &commands;
    for (uint32_t round = 1; round <= 16; round++)
    {
        for (uint32_t i = 0; i < words; i++) warmed += down.words[i];
        for (uint32_t i = 0; i < words; i++) up.words[i] = i * 2654435761u + round;
        if (synced) sync_mapping( &up, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE );
        vkQueueSubmit( queue, 1, &submit, VK_NULL_HANDLE );
        vkQueueWaitIdle( queue );
        if (synced) sync_mapping( &down, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ );
        for (uint32_t i = 0; i < words; i++) wrong += down.words[i] != i * 2654435761u + round;
    }
    printf( "copy %s, %s: %u of %u words wrong\n", name, synced ? "synced" : "not synced", wrong, words * 16 );
}

int main( void )
{
    static const char *extensions[] = { "VK_ANDROID_external_memory_android_hardware_buffer", "VK_EXT_queue_family_foreign", "VK_EXT_transform_feedback" };
    static const VkDeviceSize sizes[] = { 16384, 16448, 65536, 4194304 };
    static const VkBufferUsageFlags usages[] = { 0x3, 0x23, 0x1ff, 0x1fff, 0x201ff, 0x219ff, 0x20023 };
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo instance_info = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
    float priority = 1.0f;
    VkDeviceQueueCreateInfo queue = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &priority };
    VkPhysicalDeviceVulkan12Features features = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .bufferDeviceAddress = VK_TRUE };
    VkDeviceCreateInfo info = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &features, .queueCreateInfoCount = 1,
                                .pQueueCreateInfos = &queue, .enabledExtensionCount = 3, .ppEnabledExtensionNames = extensions };
    VkPhysicalDeviceMemoryProperties memory;
    VkPhysicalDeviceProperties properties;
    VkPhysicalDevice gpu;
    VkInstance instance;
    uint32_t count = 1;
    VkResult res;

    if (vkCreateInstance( &instance_info, NULL, &instance )) return 1;
    vkEnumeratePhysicalDevices( instance, &count, &gpu );
    vkGetPhysicalDeviceProperties( gpu, &properties );
    vkGetPhysicalDeviceMemoryProperties( gpu, &memory );
    printf( "%s\n", properties.deviceName );
    for (uint32_t i = 0; i < memory.memoryTypeCount; i++)
        printf( "type %u: heap %u flags %#x\n", i, memory.memoryTypes[i].heapIndex, memory.memoryTypes[i].propertyFlags );
    if ((res = vkCreateDevice( gpu, &info, NULL, &device ))) { printf( "device %d\n", res ); return 1; }

    for (int s = 0; s < 4; s++)
        for (int u = 0; u < 7; u++)
            for (int external = 0; external < 2; external++) show_buffer( sizes[s], usages[u], external, NULL );
    for (uint32_t type = 0; type < 7; type++)
        for (int external = 0; external < 2; external++)
            for (int address = 0; address < 2; address++) show_bind( type, 4194304, 0x219ff, external, address );
    show_import( 4194304, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, "cached" );
    show_import( 4194304, AHARDWAREBUFFER_USAGE_CPU_READ_RARELY | AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY, "uncached" );
    show_import( 4198400, AHARDWAREBUFFER_USAGE_CPU_READ_RARELY | AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY, "uncached, a page more" );
    for (int synced = 0; synced < 2; synced++)
    {
        show_copy( AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, synced, "cached" );
        show_copy( AHARDWAREBUFFER_USAGE_CPU_READ_RARELY | AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY, synced, "uncached" );
    }
    return 0;
}
