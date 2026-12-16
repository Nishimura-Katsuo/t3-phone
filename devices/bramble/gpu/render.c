// Headless Linux Vulkan test. Use only the bundled Turnip ICD, without a
// loader search path or a CPU renderer. Send checked frames to the KMS test.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LOAD(fn) PFN_vk##fn fn = (PFN_vk##fn)lookup(instance, "vk" #fn); \
    if (!fn) { fprintf(stderr, "missing vk%s\n", #fn); return 1; }
#define VK(call) do { VkResult r = (call); if (r != VK_SUCCESS) { \
    fprintf(stderr, "%s: VkResult %d\n", #call, r); return 1; } } while (0)
#define INFO(tag) .sType = VK_STRUCTURE_TYPE_##tag
enum { WIDTH = 768, HEIGHT = 256, N = WIDTH * HEIGHT, BYTES = N * 4 };

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    unsigned count = argc == 2 ? strtoul(argv[1], NULL, 10) : 64;
    if (!count || count > 3000) return 2;
    void *lib = dlopen("/t3/gpu/libvulkan_freedreno.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    PFN_vkGetInstanceProcAddr lookup = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    if (!lookup) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    VkInstance instance = VK_NULL_HANDLE;
    LOAD(CreateInstance)
    VkApplicationInfo app = {INFO(APPLICATION_INFO), .pApplicationName="Bramble", .apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ici = {INFO(INSTANCE_CREATE_INFO), .pApplicationInfo=&app};
    VK(CreateInstance(&ici, NULL, &instance));
    LOAD(EnumeratePhysicalDevices)
    LOAD(GetPhysicalDeviceProperties)
    LOAD(GetPhysicalDeviceQueueFamilyProperties)
    LOAD(GetPhysicalDeviceMemoryProperties)
    LOAD(CreateDevice)
    uint32_t devices = 1;
    VkPhysicalDevice gpu;
    VK(EnumeratePhysicalDevices(instance, &devices, &gpu));
    if (devices != 1) { fprintf(stderr, "no Vulkan device\n"); return 1; }
    VkPhysicalDeviceProperties props;
    GetPhysicalDeviceProperties(gpu, &props);
    printf("%s vendor=%04x type=%u Vulkan %u.%u.%u\n", props.deviceName, props.vendorID,
           props.deviceType, VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion),
           VK_VERSION_PATCH(props.apiVersion));
    if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ||
        props.vendorID != 0x5143 || !strstr(props.deviceName, "620")) return 1;
    uint32_t families = 16, family = 0;
    VkQueueFamilyProperties fp[16];
    GetPhysicalDeviceQueueFamilyProperties(gpu, &families, fp);
    while (family < families && !(fp[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) family++;
    if (family == families) return 1;
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci = {INFO(DEVICE_QUEUE_CREATE_INFO), .queueFamilyIndex=family,
        .queueCount=1, .pQueuePriorities=&priority};
    VkDeviceCreateInfo dci = {INFO(DEVICE_CREATE_INFO), .queueCreateInfoCount=1, .pQueueCreateInfos=&qci};
    VkDevice dev;
    VK(CreateDevice(gpu, &dci, NULL, &dev));
    LOAD(GetDeviceQueue)
    LOAD(CreateBuffer)
    LOAD(GetBufferMemoryRequirements)
    LOAD(AllocateMemory)
    LOAD(BindBufferMemory)
    LOAD(MapMemory)
    LOAD(CreateDescriptorSetLayout)
    LOAD(CreateDescriptorPool)
    LOAD(AllocateDescriptorSets)
    LOAD(UpdateDescriptorSets)
    LOAD(CreateShaderModule)
    LOAD(CreatePipelineLayout)
    LOAD(CreateComputePipelines)
    LOAD(CreateCommandPool)
    LOAD(AllocateCommandBuffers)
    LOAD(BeginCommandBuffer)
    LOAD(CmdBindPipeline)
    LOAD(CmdBindDescriptorSets)
    LOAD(CmdPushConstants)
    LOAD(CmdDispatch)
    LOAD(CmdPipelineBarrier)
    LOAD(EndCommandBuffer)
    LOAD(QueueSubmit)
    LOAD(CreateFence)
    LOAD(WaitForFences)
    LOAD(ResetFences)
    LOAD(DestroyDevice)
    LOAD(DestroyInstance)
    VkQueue queue;
    GetDeviceQueue(dev, family, 0, &queue);
    VkBuffer buf;
    VkBufferCreateInfo bci = {INFO(BUFFER_CREATE_INFO), .size=BYTES, .usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VK(CreateBuffer(dev, &bci, NULL, &buf));
    VkMemoryRequirements req;
    GetBufferMemoryRequirements(dev, buf, &req);
    VkPhysicalDeviceMemoryProperties memory;
    GetPhysicalDeviceMemoryProperties(gpu, &memory);
    uint32_t m = 0;
    const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    while (m < memory.memoryTypeCount && (!(req.memoryTypeBits & (1u<<m)) ||
           (memory.memoryTypes[m].propertyFlags & want) != want)) m++;
    if (m == memory.memoryTypeCount) return 1;
    VkMemoryAllocateInfo ai = {INFO(MEMORY_ALLOCATE_INFO), .allocationSize=req.size, .memoryTypeIndex=m};
    VkDeviceMemory mem;
    VK(AllocateMemory(dev, &ai, NULL, &mem));
    VK(BindBufferMemory(dev, buf, mem, 0));
    uint32_t *pixels;
    VK(MapMemory(dev, mem, 0, BYTES, 0, (void **)&pixels));

    VkDescriptorSetLayoutBinding binding = {.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .descriptorCount=1, .stageFlags=VK_SHADER_STAGE_COMPUTE_BIT};
    VkDescriptorSetLayoutCreateInfo slci = {INFO(DESCRIPTOR_SET_LAYOUT_CREATE_INFO),
        .bindingCount=1, .pBindings=&binding};
    VkDescriptorSetLayout sl;
    VK(CreateDescriptorSetLayout(dev, &slci, NULL, &sl));
    VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    VkDescriptorPoolCreateInfo dpci = {INFO(DESCRIPTOR_POOL_CREATE_INFO),
        .maxSets=1, .poolSizeCount=1, .pPoolSizes=&size};
    VkDescriptorPool pool;
    VK(CreateDescriptorPool(dev, &dpci, NULL, &pool));
    VkDescriptorSetAllocateInfo alloc = {INFO(DESCRIPTOR_SET_ALLOCATE_INFO),
        .descriptorPool=pool, .descriptorSetCount=1, .pSetLayouts=&sl};
    VkDescriptorSet set;
    VK(AllocateDescriptorSets(dev, &alloc, &set));
    VkDescriptorBufferInfo dbi = {buf, 0, BYTES};
    VkWriteDescriptorSet write = {INFO(WRITE_DESCRIPTOR_SET), .dstSet=set,
        .descriptorCount=1, .descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo=&dbi};
    UpdateDescriptorSets(dev, 1, &write, 0, NULL);
    VkPushConstantRange push = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 4};
    VkPipelineLayoutCreateInfo plci = {INFO(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount=1,
        .pSetLayouts=&sl, .pushConstantRangeCount=1, .pPushConstantRanges=&push};
    VkPipelineLayout layout;
    VK(CreatePipelineLayout(dev, &plci, NULL, &layout));
    uint32_t code[16384];
    FILE *shader = fopen("/t3/gpu/tile.spv", "rb");
    if (!shader) { perror("tile.spv"); return 1; }
    size_t len = fread(code, 1, sizeof code, shader);
    fclose(shader);
    if (!len || len >= sizeof code || len % 4) return 1;
    VkShaderModuleCreateInfo smci = {INFO(SHADER_MODULE_CREATE_INFO), .codeSize=len, .pCode=code};
    VkShaderModule module;
    VK(CreateShaderModule(dev, &smci, NULL, &module));
    VkComputePipelineCreateInfo pci = {INFO(COMPUTE_PIPELINE_CREATE_INFO), .layout=layout,
        .stage={INFO(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_COMPUTE_BIT,
                .module=module, .pName="main"}};
    VkPipeline pipe;
    VK(CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &pci, NULL, &pipe));
    VkCommandPoolCreateInfo cpci = {INFO(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex=family,
        .flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    VkCommandPool commands;
    VK(CreateCommandPool(dev, &cpci, NULL, &commands));
    VkCommandBufferAllocateInfo cai = {INFO(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool=commands,
        .commandBufferCount=1, .level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    VkCommandBuffer cmd;
    VK(AllocateCommandBuffers(dev, &cai, &cmd));
    VkCommandBufferBeginInfo begin = {INFO(COMMAND_BUFFER_BEGIN_INFO)};
    VkSubmitInfo submit = {INFO(SUBMIT_INFO), .commandBufferCount=1, .pCommandBuffers=&cmd};
    VkMemoryBarrier barrier = {INFO(MEMORY_BARRIER), .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    VkFenceCreateInfo fci = {INFO(FENCE_CREATE_INFO)};
    VkFence fence;
    VK(CreateFence(dev, &fci, NULL, &fence));
    uint32_t previous = 0;
    for (uint32_t phase = 0; phase < count; ++phase) {
        VK(BeginCommandBuffer(cmd, &begin));
        CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, NULL);
        CmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &phase);
        CmdDispatch(cmd, WIDTH/16, HEIGHT/16, 1);
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                           0, 1, &barrier, 0, NULL, 0, NULL);
        VK(EndCommandBuffer(cmd));
        VK(QueueSubmit(queue, 1, &submit, fence));
        VK(WaitForFences(dev, 1, &fence, VK_TRUE, 3000000000ULL));
        VK(ResetFences(dev, 1, &fence));
        if (pixels[0] != (0x54000000u ^ phase) || pixels[N-1] != (0x54000000u ^ ((N-1)*17u + phase))) {
            fprintf(stderr, "GPU sentinel mismatch %08x %08x\n", pixels[0], pixels[N-1]);
            return 1;
        }
        uint32_t sum = 0;
        for (unsigned i=1; i<N-1; i+=17) sum = sum * 31u + pixels[i];
        if (phase && sum == previous) { fprintf(stderr, "stale frame\n"); return 1; }
        previous = sum;
        if (phase < 2 || phase % 50 == 0) printf("frame %u checksum %08x\n", phase, sum);
        FILE *frame = fopen("/run/tile.tmp", "wb");
        if (!frame || fwrite(pixels, 1, BYTES, frame) != BYTES || fclose(frame) ||
            rename("/run/tile.tmp", "/run/tile")) { perror("tile"); return 1; }
        usleep(195000);
    }
    printf("PASS %u Vulkan dispatches\n", count);
    // This one-shot probe exits after the final fence. The process owns the entire ICD.
    return 0;
}
