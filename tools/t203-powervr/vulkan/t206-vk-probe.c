#include <vulkan/vulkan.h>
#include <android/log.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdarg.h>
#include <time.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG "T206VK"
static void vklog(const char *fmt, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, TAG, "%s", buf);
    printf("%s\n", buf);
    fflush(stdout);
}

int main(void)
{
    vklog("T206_VK_PROBE begin pid=%d", (int)getpid());
    Dl_info info;
    if (dladdr((void *)&vkCreateInstance, &info))
        vklog("libvulkan path=%s", info.dli_fname ? info.dli_fname : "(null)");
    typedef VkResult (*EnumVersionFn)(uint32_t *);
    EnumVersionFn enum_version = (EnumVersionFn)vkGetInstanceProcAddr(NULL, "vkEnumerateInstanceVersion");
    uint32_t loader_version = 0;
    if (enum_version) {
        VkResult er = enum_version(&loader_version);
        vklog("vkEnumerateInstanceVersion rc=%d version=%u.%u.%u", er,
              VK_VERSION_MAJOR(loader_version), VK_VERSION_MINOR(loader_version), VK_VERSION_PATCH(loader_version));
    } else {
        vklog("vkEnumerateInstanceVersion unavailable (Vulkan 1.0 loader)");
    }
    uint32_t ext_count = 0;
    VkResult r = vkEnumerateInstanceExtensionProperties(NULL, &ext_count, NULL);
    vklog("instance extensions rc=%d count=%u", r, ext_count);
    VkApplicationInfo app;
    memset(&app, 0, sizeof(app));
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "t206-vk-probe";
    app.applicationVersion = 1;
    app.pEngineName = "t206";
    app.engineVersion = 1;
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ici;
    memset(&ici, 0, sizeof(ici));
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &app;
    VkInstance instance = VK_NULL_HANDLE;
    r = vkCreateInstance(&ici, NULL, &instance);
    vklog("vkCreateInstance rc=%d instance=%p", r, (void *)instance);
    if (r != VK_SUCCESS || instance == VK_NULL_HANDLE) return 10;
    uint32_t count = 0;
    r = vkEnumeratePhysicalDevices(instance, &count, NULL);
    vklog("vkEnumeratePhysicalDevices(count) rc=%d count=%u", r, count);
    if (r != VK_SUCCESS || count == 0) return 11;
    VkPhysicalDevice *devs = (VkPhysicalDevice *)calloc(count, sizeof(*devs));
    r = vkEnumeratePhysicalDevices(instance, &count, devs);
    vklog("vkEnumeratePhysicalDevices(list) rc=%d count=%u", r, count);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) return 12;
    for (uint32_t i = 0; i < count; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devs[i], &p);
        vklog("GPU[%u] name='%s' type=%u api=%u.%u.%u driver=0x%08x vendor=0x%04x device=0x%04x", i, p.deviceName,
              (unsigned)p.deviceType, VK_VERSION_MAJOR(p.apiVersion), VK_VERSION_MINOR(p.apiVersion), VK_VERSION_PATCH(p.apiVersion),
              p.driverVersion, p.vendorID, p.deviceID);
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, NULL);
        VkQueueFamilyProperties *q = (VkQueueFamilyProperties *)calloc(qn, sizeof(*q));
        vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, q);
        for (uint32_t j = 0; j < qn; ++j)
            vklog("GPU[%u] queue[%u] count=%u flags=0x%x", i, j, q[j].queueCount, q[j].queueFlags);
        free(q);
        uint32_t dn = 0;
        vkEnumerateDeviceExtensionProperties(devs[i], NULL, &dn, NULL);
        vklog("GPU[%u] device extensions count=%u", i, dn);
    }
    VkPhysicalDevice phys = devs[0];
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(phys, &props);
    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, NULL);
    VkQueueFamilyProperties *queues = (VkQueueFamilyProperties *)calloc(qn, sizeof(*queues));
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qn, queues);
    uint32_t qindex = UINT32_MAX;
    for (uint32_t j = 0; j < qn; ++j) if (queues[j].queueCount && (queues[j].queueFlags & VK_QUEUE_GRAPHICS_BIT)) { qindex = j; break; }
    if (qindex == UINT32_MAX) return 13;
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci;
    memset(&qci, 0, sizeof(qci));
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = qindex;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci;
    memset(&dci, 0, sizeof(dci));
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    VkDevice device = VK_NULL_HANDLE;
    r = vkCreateDevice(phys, &dci, NULL, &device);
    vklog("vkCreateDevice rc=%d device=%p queueFamily=%u", r, (void *)device, qindex);
    if (r != VK_SUCCESS || device == VK_NULL_HANDLE) return 14;
    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(device, qindex, 0, &queue);
    vklog("vkGetDeviceQueue handle=%p", (void *)queue);
    const VkDeviceSize bytes = 1024 * 1024;
    VkBufferCreateInfo bci;
    memset(&bci, 0, sizeof(bci));
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = bytes;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer buffer = VK_NULL_HANDLE;
    r = vkCreateBuffer(device, &bci, NULL, &buffer);
    vklog("vkCreateBuffer(1MiB storage/transfer) rc=%d buffer=%p", r, (void *)buffer);
    if (r != VK_SUCCESS) return 15;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, buffer, &req);
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
        vklog("memtype[%u] flags=0x%x heap=%u heapSize=%llu", i, mp.memoryTypes[i].propertyFlags, mp.memoryTypes[i].heapIndex,
              (unsigned long long)mp.memoryHeaps[mp.memoryTypes[i].heapIndex].size);
    for (uint32_t i = 0; i < mp.memoryHeapCount; ++i)
        vklog("memheap[%u] flags=0x%x size=%llu", i, mp.memoryHeaps[i].flags, (unsigned long long)mp.memoryHeaps[i].size);
    uint32_t mem_type = UINT32_MAX;
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((req.memoryTypeBits & (1u << i)) &&
            (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
            (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) { mem_type = i; break; }
    }
    vklog("memory req size=%llu align=%llu bits=0x%x types=%u chosen=%u", (unsigned long long)req.size, (unsigned long long)req.alignment, req.memoryTypeBits, mp.memoryTypeCount, mem_type);
    if (mem_type == UINT32_MAX) return 16;
    VkMemoryAllocateInfo mai;
    memset(&mai, 0, sizeof(mai));
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = mem_type;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    r = vkAllocateMemory(device, &mai, NULL, &memory);
    vklog("vkAllocateMemory rc=%d memory=%p", r, (void *)memory);
    if (r != VK_SUCCESS) return 17;
    r = vkBindBufferMemory(device, buffer, memory, 0);
    vklog("vkBindBufferMemory rc=%d", r);
    if (r != VK_SUCCESS) return 18;
    VkBuffer buffer_b = VK_NULL_HANDLE;
    r = vkCreateBuffer(device, &bci, NULL, &buffer_b);
    vklog("vkCreateBuffer(second 1MiB buffer) rc=%d buffer=%p", r, (void *)buffer_b);
    if (r != VK_SUCCESS) return 21;
    VkDeviceMemory memory_b = VK_NULL_HANDLE;
    r = vkAllocateMemory(device, &mai, NULL, &memory_b);
    vklog("vkAllocateMemory(second) rc=%d memory=%p", r, (void *)memory_b);
    if (r != VK_SUCCESS) return 22;
    r = vkBindBufferMemory(device, buffer_b, memory_b, 0);
    vklog("vkBindBufferMemory(second) rc=%d", r);
    if (r != VK_SUCCESS) return 23;
    void *mapped = NULL;
    r = vkMapMemory(device, memory, 0, bytes, 0, &mapped);
    vklog("vkMapMemory(A) rc=%d ptr=%p", r, mapped);
    if (r != VK_SUCCESS) return 19;
    void *mapped_b = NULL;
    r = vkMapMemory(device, memory_b, 0, bytes, 0, &mapped_b);
    vklog("vkMapMemory(B) rc=%d ptr=%p", r, mapped_b);
    if (r != VK_SUCCESS) return 24;
    uint32_t *words = (uint32_t *)mapped;
    for (uint32_t i = 0; i < (uint32_t)(bytes / 4); ++i) words[i] = 0xA5000000u ^ i;
    __sync_synchronize();
    uint32_t live_errors = 0;
    for (uint32_t i = 0; i < (uint32_t)(bytes / 4); ++i) if (words[i] != (0xA5000000u ^ i)) ++live_errors;
    vklog("host A immediate errors=%u first=0x%08x last=0x%08x", live_errors, words[0], words[(bytes / 4) - 1]);
    VkMappedMemoryRange range;
    memset(&range, 0, sizeof(range));
    range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    range.memory = memory;
    range.offset = 0;
    range.size = VK_WHOLE_SIZE;
    r = vkFlushMappedMemoryRanges(device, 1, &range);
    vklog("A vkFlushMappedMemoryRanges rc=%d first=0x%08x last=0x%08x", r, words[0], words[(bytes / 4) - 1]);
    VkCommandPoolCreateInfo cpci;
    memset(&cpci, 0, sizeof(cpci));
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.queueFamilyIndex = qindex;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool = VK_NULL_HANDLE;
    r = vkCreateCommandPool(device, &cpci, NULL, &pool);
    vklog("vkCreateCommandPool rc=%d", r);
    if (r != VK_SUCCESS) return 25;
    VkCommandBufferAllocateInfo cbai;
    memset(&cbai, 0, sizeof(cbai));
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = pool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    r = vkAllocateCommandBuffers(device, &cbai, &cmd);
    vklog("vkAllocateCommandBuffers rc=%d", r);
    if (r != VK_SUCCESS) return 26;
    VkCommandBufferBeginInfo cbbi;
    memset(&cbbi, 0, sizeof(cbbi));
    cbbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    cbbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    r = vkBeginCommandBuffer(cmd, &cbbi);
    VkBufferCopy region;
    region.srcOffset = 0;
    region.dstOffset = 0;
    region.size = bytes;
    vkCmdCopyBuffer(cmd, buffer, buffer_b, 1, &region);
    r = vkEndCommandBuffer(cmd);
    vklog("recorded vkCmdCopyBuffer A->B 1MiB rc=%d", r);
    VkFenceCreateInfo fci;
    memset(&fci, 0, sizeof(fci));
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    VkFence fence = VK_NULL_HANDLE;
    r = vkCreateFence(device, &fci, NULL, &fence);
    vklog("vkCreateFence rc=%d", r);
    VkSubmitInfo submit;
    memset(&submit, 0, sizeof(submit));
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    r = vkQueueSubmit(queue, 1, &submit, fence);
    vklog("vkQueueSubmit rc=%d", r);
    if (r == VK_SUCCESS) r = vkWaitForFences(device, 1, &fence, VK_TRUE, 2000000000ULL);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    vklog("vkWaitForFences(2s) rc=%d elapsed_us=%lld", r, (long long)(t1.tv_sec - t0.tv_sec) * 1000000LL + (t1.tv_nsec - t0.tv_nsec) / 1000LL);
    range.memory = memory_b;
    r = vkInvalidateMappedMemoryRanges(device, 1, &range);
    uint32_t *words_b = (uint32_t *)mapped_b;
    uint32_t errors = 0;
    for (uint32_t i = 0; i < (uint32_t)(bytes / 4); ++i) if (words_b[i] != (0xA5000000u ^ i)) ++errors;
    vklog("GPU->host B invalidation rc=%d readback errors=%u first=0x%08x last=0x%08x", r, errors, words_b[0], words_b[(bytes / 4) - 1]);
    vkUnmapMemory(device, memory);
    vkUnmapMemory(device, memory_b);
    r = vkDeviceWaitIdle(device);
    vklog("vkDeviceWaitIdle rc=%d", r);
    vkDestroyFence(device, fence, NULL);
    vkDestroyCommandPool(device, pool, NULL);
    vkDestroyBuffer(device, buffer_b, NULL);
    vkFreeMemory(device, memory_b, NULL);
    vkDestroyBuffer(device, buffer, NULL);
    vkFreeMemory(device, memory, NULL);
    vkDestroyDevice(device, NULL);
    vkDestroyInstance(instance, NULL);
    free(queues);
    free(devs);
    int pass = errors == 0 && strstr(props.deviceName, "PowerVR") != NULL;
    vklog("T206_VK_PROBE done pass=%d gpu_copy_errors=%u", pass, errors);
    return pass ? 0 : 20;
}
