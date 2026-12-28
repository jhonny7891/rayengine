#include <rayengine/DenoiserPlugin.h>
#include <vulkan/vulkan.h>
#include <fstream>
#include <string>
#include <vector>

namespace {
VkDevice g_dev = VK_NULL_HANDLE;
VkPhysicalDevice g_phys = VK_NULL_HANDLE;
std::string g_dir, g_stat = "Not initialized";

VkDescriptorSetLayout g_tLay = VK_NULL_HANDLE, g_sLay = VK_NULL_HANDLE;
VkPipelineLayout g_tPLay = VK_NULL_HANDLE, g_sPLay = VK_NULL_HANDLE;
VkPipeline g_tPipe = VK_NULL_HANDLE, g_sPipe = VK_NULL_HANDLE;

constexpr uint32_t kSlots = 16;
VkDescriptorPool g_pool = VK_NULL_HANDLE;
VkDescriptorSet g_tSet[kSlots] = {}, g_sSet[kSlots][3] = {};
uint32_t g_slotCounter = 0;

uint32_t g_w = 0, g_h = 0, g_idx = 0;
bool g_first = true;
VkImage g_img[3] = {};
VkDeviceMemory g_mem[3] = {};
VkImageView g_view[3] = {};
bool g_histInitialized = false;

std::vector<uint32_t> Spv(const std::string& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) return {};
    size_t s = size_t(f.tellg());
    if (!s || s % 4) return {};
    std::vector<uint32_t> d(s / 4);
    f.seekg(0);
    f.read(reinterpret_cast<char*>(d.data()), s);
    return d;
}

void FreeHist() {
    if (!g_dev) return;
    for (int i = 0; i < 3; ++i) {
        if (g_view[i]) { vkDestroyImageView(g_dev, g_view[i], nullptr); g_view[i] = VK_NULL_HANDLE; }
        if (g_img[i]) { vkDestroyImage(g_dev, g_img[i], nullptr); g_img[i] = VK_NULL_HANDLE; }
        if (g_mem[i]) { vkFreeMemory(g_dev, g_mem[i], nullptr); g_mem[i] = VK_NULL_HANDLE; }
    }
    g_w = g_h = 0;
    g_first = true;
    g_histInitialized = false;
}
bool MakeHist(uint32_t w, uint32_t h) {
    if (g_w == w && g_h == h && g_view[0] && g_view[1] && g_view[2]) return true;
    vkDeviceWaitIdle(g_dev);
    FreeHist();
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(g_phys, &mp);
    for (int i = 0; i < 3; ++i) {
        VkImageCreateInfo ci{
            VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0,
            VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, {w, h, 1}, 1, 1,
            VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_STORAGE_BIT, VK_SHARING_MODE_EXCLUSIVE,
            0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED
        };
        if (vkCreateImage(g_dev, &ci, nullptr, &g_img[i]) != VK_SUCCESS) return false;
        VkMemoryRequirements mr{};
        vkGetImageMemoryRequirements(g_dev, g_img[i], &mr);
        uint32_t mt = UINT32_MAX;
        for (uint32_t k = 0; k < mp.memoryTypeCount; ++k) {
            if ((mr.memoryTypeBits & (1u << k)) &&
                (mp.memoryTypes[k].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                mt = k;
                break;
            }
        }
        VkMemoryAllocateInfo ai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, mr.size, mt };
        if (mt == UINT32_MAX || vkAllocateMemory(g_dev, &ai, nullptr, &g_mem[i]) != VK_SUCCESS) return false;
        vkBindImageMemory(g_dev, g_img[i], g_mem[i], 0);
        VkImageViewCreateInfo vi{
            VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0,
            g_img[i], VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT,
            {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}
        };
        if (vkCreateImageView(g_dev, &vi, nullptr, &g_view[i]) != VK_SUCCESS) return false;
    }
    g_w = w; g_h = h; g_idx = 0; g_first = true; g_histInitialized = false;
    return true;
}

bool MakePipe(const std::vector<uint32_t>& c, uint32_t n, VkDescriptorSetLayout& dl, VkPipelineLayout& pl, VkPipeline& p) {
    std::vector<VkDescriptorSetLayoutBinding> b(n);
    for (uint32_t i = 0; i < n; ++i)
        b[i] = { i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
    VkDescriptorSetLayoutCreateInfo dci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, n, b.data() };
    if (vkCreateDescriptorSetLayout(g_dev, &dci, nullptr, &dl) != VK_SUCCESS) return false;
    VkPushConstantRange pr{ VK_SHADER_STAGE_COMPUTE_BIT, 0, 16 };
    VkPipelineLayoutCreateInfo pci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &dl, 1, &pr };
    if (vkCreatePipelineLayout(g_dev, &pci, nullptr, &pl) != VK_SUCCESS) return false;
    VkShaderModuleCreateInfo sci{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, c.size() * 4, c.data() };
    VkShaderModule sm = VK_NULL_HANDLE;
    if (vkCreateShaderModule(g_dev, &sci, nullptr, &sm) != VK_SUCCESS) return false;
    VkComputePipelineCreateInfo cpi{
        VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, nullptr, 0,
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", nullptr},
        pl, VK_NULL_HANDLE, 0
    };
    VkResult r = vkCreateComputePipelines(g_dev, VK_NULL_HANDLE, 1, &cpi, nullptr, &p);
    vkDestroyShaderModule(g_dev, sm, nullptr);
    return r == VK_SUCCESS;
}
int32_t Before(const RayDenoiserHost* h) {
    if (h && h->pluginFolder) g_dir = h->pluginFolder;
    return 0;
}

int32_t After(const RayDenoiserHost* h) {
    if (!h || h->api != RAY_DENOISER_API_VULKAN || !h->device || !h->physicalDevice) {
        g_stat = "Requires Vulkan";
        return 0;
    }
    g_dev = static_cast<VkDevice>(h->device);
    g_phys = static_cast<VkPhysicalDevice>(h->physicalDevice);
    if (h->pluginFolder) g_dir = h->pluginFolder;

    auto t = Spv(g_dir + "/temporal.spv"), s = Spv(g_dir + "/spatial.spv");
    if (t.empty() || s.empty()) { g_stat = "Missing .spv shaders"; return 0; }
    if (!MakePipe(t, 8, g_tLay, g_tPLay, g_tPipe) || !MakePipe(s, 7, g_sLay, g_sPLay, g_sPipe)) {
        g_stat = "Pipeline failed";
        return 0;
    }

    constexpr uint32_t totalSets = kSlots * 4;
    VkDescriptorPoolSize ps{ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSlots * 29 };
    VkDescriptorPoolCreateInfo dpi{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, totalSets, 1, &ps };
    if (vkCreateDescriptorPool(g_dev, &dpi, nullptr, &g_pool) != VK_SUCCESS) {
        g_stat = "Descriptor pool failed";
        return 0;
    }

    VkDescriptorSetLayout ls[totalSets];
    for (uint32_t i = 0; i < kSlots; ++i) {
        ls[i * 4 + 0] = g_tLay;
        ls[i * 4 + 1] = g_sLay;
        ls[i * 4 + 2] = g_sLay;
        ls[i * 4 + 3] = g_sLay;
    }
    VkDescriptorSet ss[totalSets] = {};
    VkDescriptorSetAllocateInfo dai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, g_pool, totalSets, ls };
    if (vkAllocateDescriptorSets(g_dev, &dai, ss) != VK_SUCCESS) {
        g_stat = "Descriptor alloc failed";
        return 0;
    }
    for (uint32_t i = 0; i < kSlots; ++i) {
        g_tSet[i] = ss[i * 4 + 0];
        g_sSet[i][0] = ss[i * 4 + 1];
        g_sSet[i][1] = ss[i * 4 + 2];
        g_sSet[i][2] = ss[i * 4 + 3];
    }
    g_stat = "Vulkan SVGF Denoiser: active";
    return 1;
}

const char* Stat() { return g_stat.c_str(); }

int32_t Denoise(const RayDenoiserFrame* f) {
    if (!f || !f->commandList || !g_tPipe || !g_sPipe ||
        !f->color.view || !f->diffuseAlbedo.view || !f->specularAlbedo.view ||
        !f->normalRoughness.view || !f->depth.view || !f->motion.view ||
        !f->fogLayer.view || !f->output.view) return 0;

    uint32_t w = f->renderWidth, h = f->renderHeight;
    if (!w || !h || !MakeHist(w, h)) return 0;

    VkCommandBuffer cmd = static_cast<VkCommandBuffer>(f->commandList);
    const uint32_t slot = (g_slotCounter++) % kSlots;
    uint32_t prev = g_idx, curr = 1u - g_idx;
    g_idx = curr;
    bool rst = f->reset || g_first;
    g_first = false;

    VkImageMemoryBarrier ib[3]{};
    VkImageLayout oldHistLayout = g_histInitialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
    for (int i = 0; i < 3; ++i) {
        ib[i] = {
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
            VK_ACCESS_MEMORY_WRITE_BIT,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
            oldHistLayout, VK_IMAGE_LAYOUT_GENERAL,
            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
            g_img[i], {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}
        };
    }
    g_histInitialized = true;

    VkMemoryBarrier preBarrier{
        VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
        VK_ACCESS_MEMORY_WRITE_BIT,
        VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT
    };
    vkCmdPipelineBarrier(
        cmd,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        0, 1, &preBarrier, 0, nullptr, 3, ib
    );

    VkImageView tv[8] = {
        (VkImageView)f->color.view, (VkImageView)f->diffuseAlbedo.view,
        (VkImageView)f->specularAlbedo.view, (VkImageView)f->normalRoughness.view,
        (VkImageView)f->depth.view, (VkImageView)f->motion.view,
        g_view[prev], g_view[curr]
    };
    VkDescriptorImageInfo ti[8]{};
    VkWriteDescriptorSet tw[8]{};
    for (uint32_t i = 0; i < 8; ++i) {
        ti[i] = { VK_NULL_HANDLE, tv[i], VK_IMAGE_LAYOUT_GENERAL };
        tw[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, g_tSet[slot], i, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ti[i], nullptr, nullptr };
    }
    vkUpdateDescriptorSets(g_dev, 8, tw, 0, nullptr);

    struct { uint32_t w, h, r; float b; } tp{ w, h, rst ? 1u : 0u, 20.0f };
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_tPipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_tPLay, 0, 1, &g_tSet[slot], 0, nullptr);
    vkCmdPushConstants(cmd, g_tPLay, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, &tp);
    vkCmdDispatch(cmd, (w + 15) / 16, (h + 15) / 16, 1);

    VkMemoryBarrier mb{
        VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
        VK_ACCESS_SHADER_WRITE_BIT,
        VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_sPipe);
    const int32_t steps[3] = { 1, 2, 4 };
    VkImageView srcs[3] = { g_view[curr], g_view[2], g_view[prev] };
    VkImageView dsts[3] = { g_view[2], g_view[prev], (VkImageView)f->output.view };

    for (int pass = 0; pass < 3; ++pass) {
        VkImageView sv[7] = {
            srcs[pass], (VkImageView)f->diffuseAlbedo.view,
            (VkImageView)f->specularAlbedo.view, (VkImageView)f->normalRoughness.view,
            (VkImageView)f->depth.view, (VkImageView)f->fogLayer.view,
            dsts[pass]
        };
        VkDescriptorImageInfo si[7]{};
        VkWriteDescriptorSet sw[7]{};
        for (uint32_t i = 0; i < 7; ++i) {
            si[i] = { VK_NULL_HANDLE, sv[i], VK_IMAGE_LAYOUT_GENERAL };
            sw[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, g_sSet[slot][pass], i, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &si[i], nullptr, nullptr };
        }
        vkUpdateDescriptorSets(g_dev, 7, sw, 0, nullptr);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_sPLay, 0, 1, &g_sSet[slot][pass], 0, nullptr);
        struct { uint32_t w, h; int32_t st; uint32_t fin; } sp{ w, h, steps[pass], pass == 2 ? 1u : 0u };
        vkCmdPushConstants(cmd, g_sPLay, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, &sp);
        vkCmdDispatch(cmd, (w + 15) / 16, (h + 15) / 16, 1);

        if (pass < 2) {
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
        }
    }

    VkMemoryBarrier postBarrier{
        VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
        VK_ACCESS_SHADER_WRITE_BIT,
        VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT
    };
    vkCmdPipelineBarrier(
        cmd,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
        0, 1, &postBarrier, 0, nullptr, 0, nullptr
    );

    return 1;
}

void Shut() {
    if (!g_dev) return;
    vkDeviceWaitIdle(g_dev);
    FreeHist();
    if (g_pool) vkDestroyDescriptorPool(g_dev, g_pool, nullptr);
    if (g_tPipe) vkDestroyPipeline(g_dev, g_tPipe, nullptr);
    if (g_tPLay) vkDestroyPipelineLayout(g_dev, g_tPLay, nullptr);
    if (g_tLay) vkDestroyDescriptorSetLayout(g_dev, g_tLay, nullptr);
    if (g_sPipe) vkDestroyPipeline(g_dev, g_sPipe, nullptr);
    if (g_sPLay) vkDestroyPipelineLayout(g_dev, g_sPLay, nullptr);
    if (g_sLay) vkDestroyDescriptorSetLayout(g_dev, g_sLay, nullptr);
    g_dev = VK_NULL_HANDLE;
}

const RayDenoiserPlugin kPlug = {
    RAY_DENOISER_PLUGIN_VERSION, "Vulkan SVGF Denoiser",
    nullptr, nullptr, 0,
    Before, After, Stat, nullptr, Denoise, Shut,
    nullptr, nullptr, nullptr, 0, nullptr,
    nullptr, nullptr
};
}

extern "C" RAY_PLUGIN_EXPORT const RayDenoiserPlugin* RayDenoiserPluginGet(void) { return &kPlug; }

