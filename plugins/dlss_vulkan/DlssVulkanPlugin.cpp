#include <rayengine/DenoiserPlugin.h>

#include <vulkan/vulkan.h>
#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_defs_dlssd.h>
#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_helpers_dlssd_vk.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t kAppId = 0x52415945u;
    constexpr const char* kName = "NVIDIA DLSS (Vulkan)";
    constexpr const char* kNotice =
        "NVIDIA RTX\xE2\x84\xA2\n"
        "This software uses NVIDIA\xC2\xAE DLSS.\n"
        "NVIDIA, RTX and DLSS are trademarks or registered trademarks of NVIDIA Corporation in the United States and other countries.";
    constexpr const char* kSplashLine = "NVIDIA RTX\xE2\x84\xA2  \xC2\xB7  NVIDIA DLSS";

    void (*g_log)(uint32_t level, const char* message) = nullptr;
    bool g_verbose = false;
    uint32_t g_preset = 0;
    std::string g_pluginFolder;
    std::string g_status = "NVIDIA DLSS (Vulkan): not initialized";

    VkInstance g_instance = VK_NULL_HANDLE;
    VkPhysicalDevice g_physDevice = VK_NULL_HANDLE;
    VkDevice g_device = VK_NULL_HANDLE;

    NVSDK_NGX_Parameter* g_params = nullptr;
    NVSDK_NGX_Handle* g_handle = nullptr;
    bool g_ngxInitialized = false;
    bool g_rrSupported = false;
    bool g_srSupported = false;
    bool g_usingRR = false;
    bool g_saidFailure = false;

    uint32_t g_inW = 0, g_inH = 0, g_outW = 0, g_outH = 0;

    std::vector<std::string> g_instExts;
    std::vector<std::string> g_devExts;
    bool g_extsQueried = false;

    void Log(uint32_t level, const std::string& msg)
    {
        if (g_log)
            g_log(level, msg.c_str());
    }

    void NVSDK_CONV NgxLogCallback(const char* message, NVSDK_NGX_Logging_Level level, NVSDK_NGX_Feature)
    {
        if (!message)
            return;
        if (!g_verbose && level == NVSDK_NGX_LOGGING_LEVEL_VERBOSE)
            return;
        Log(0u, std::string("NGX: ") + message);
    }

    void QueryExtensionsOnce()
    {
        if (g_extsQueried)
            return;
        g_extsQueried = true;

        unsigned int instCount = 0, devCount = 0;
        const char** pInst = nullptr;
        const char** pDev = nullptr;
        if (NVSDK_NGX_VULKAN_RequiredExtensions(&instCount, &pInst, &devCount, &pDev) == NVSDK_NGX_Result_Success)
        {
            for (unsigned int i = 0; i < instCount; ++i)
                if (pInst && pInst[i])
                    g_instExts.emplace_back(pInst[i]);
            for (unsigned int i = 0; i < devCount; ++i)
            {
                if (!pDev || !pDev[i])
                    continue;
                if (std::strcmp(pDev[i], VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME) == 0)
                    continue;
                g_devExts.emplace_back(pDev[i]);
            }
        }
    }

    int32_t BeforeDevice(const RayDenoiserHost* host)
    {
        if (!host || host->api != RAY_DENOISER_API_VULKAN)
        {
            g_status = "NVIDIA DLSS (Vulkan): requires Vulkan";
            return 1;
        }
        g_log = host->log;
        g_verbose = host->verbose != 0;
        g_preset = host->preset;
        g_pluginFolder = host->pluginFolder ? host->pluginFolder : ".";
        QueryExtensionsOnce();
        return 0;
    }

    uint32_t VulkanInstanceExtensions(const char** names, uint32_t capacity)
    {
        QueryExtensionsOnce();
        const uint32_t count = static_cast<uint32_t>(g_instExts.size());
        if (names && capacity > 0)
            for (uint32_t i = 0; i < count && i < capacity; ++i)
                names[i] = g_instExts[i].c_str();
        return count;
    }

    uint32_t VulkanDeviceExtensions(const char** names, uint32_t capacity)
    {
        QueryExtensionsOnce();
        const uint32_t count = static_cast<uint32_t>(g_devExts.size());
        if (names && capacity > 0)
            for (uint32_t i = 0; i < count && i < capacity; ++i)
                names[i] = g_devExts[i].c_str();
        return count;
    }

    int32_t AfterDevice(const RayDenoiserHost* host)
    {
        if (!host || !host->device || !host->physicalDevice || !host->instance)
        {
            g_status = "NVIDIA DLSS (Vulkan): missing Vulkan handles";
            return 0;
        }
        g_log = host->log;
        g_verbose = host->verbose != 0;
        g_preset = host->preset;
        g_pluginFolder = host->pluginFolder ? host->pluginFolder : ".";
        g_instance = static_cast<VkInstance>(host->instance);
        g_physDevice = static_cast<VkPhysicalDevice>(host->physicalDevice);
        g_device = static_cast<VkDevice>(host->device);

        std::wstring appDataPath(g_pluginFolder.begin(), g_pluginFolder.end());
        std::wstring searchPathW(g_pluginFolder.begin(), g_pluginFolder.end());
        const wchar_t* paths[] = { searchPathW.c_str(), L"/usr/lib", L"/usr/lib64" };

        NVSDK_NGX_FeatureCommonInfo info{};
        info.PathListInfo.Path = paths;
        info.PathListInfo.Length = 3;
        info.LoggingInfo.LoggingCallback = NgxLogCallback;
        info.LoggingInfo.MinimumLoggingLevel = g_verbose ? NVSDK_NGX_LOGGING_LEVEL_VERBOSE : NVSDK_NGX_LOGGING_LEVEL_ON;
        info.LoggingInfo.DisableOtherLoggingSinks = true;

        NVSDK_NGX_Result res = NVSDK_NGX_VULKAN_Init(kAppId, appDataPath.c_str(), g_instance, g_physDevice, g_device, nullptr, nullptr, &info);
        if (res != NVSDK_NGX_Result_Success)
        {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "NVIDIA DLSS (Vulkan): NGX init failed (0x%08x)", static_cast<unsigned>(res));
            g_status = buf;
            Log(1, g_status);
            return 0;
        }
        g_ngxInitialized = true;

        res = NVSDK_NGX_VULKAN_GetCapabilityParameters(&g_params);
        if (res != NVSDK_NGX_Result_Success || !g_params)
        {
            g_status = "NVIDIA DLSS (Vulkan): could not query NGX capabilities";
            return 0;
        }

        int availRR = 0, availSR = 0;
        if (g_params->Get(NVSDK_NGX_Parameter_SuperSamplingDenoising_Available, &availRR) == NVSDK_NGX_Result_Success && availRR)
            g_rrSupported = true;
        if (g_params->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &availSR) == NVSDK_NGX_Result_Success && availSR)
            g_srSupported = true;

        if (!g_rrSupported && !g_srSupported)
        {
            g_status = "NVIDIA DLSS (Vulkan): not supported on this GPU/driver";
            Log(1, g_status);
            return 0;
        }

        g_status = g_rrSupported ? "NVIDIA DLSS Ray Reconstruction (Vulkan) ready" : "NVIDIA DLSS Super Resolution (Vulkan) ready";
        Log(0, g_status);
        return 1;
    }

    const char* Status(void)
    {
        return g_status.c_str();
    }

    NVSDK_NGX_PerfQuality_Value MapQuality(uint32_t mode)
    {
        switch (mode)
        {
        case RAY_DENOISER_MODE_NATIVE:      return NVSDK_NGX_PerfQuality_Value_DLAA;
        case RAY_DENOISER_MODE_QUALITY:     return NVSDK_NGX_PerfQuality_Value_MaxQuality;
        case RAY_DENOISER_MODE_BALANCED:    return NVSDK_NGX_PerfQuality_Value_Balanced;
        case RAY_DENOISER_MODE_PERFORMANCE: return NVSDK_NGX_PerfQuality_Value_MaxPerf;
        default:                            return NVSDK_NGX_PerfQuality_Value_MaxQuality;
        }
    }

    int32_t RenderSize(uint32_t mode, uint32_t outputWidth, uint32_t outputHeight, uint32_t* renderWidth, uint32_t* renderHeight)
    {
        if (!g_params || (!g_rrSupported && !g_srSupported) || !renderWidth || !renderHeight)
            return 0;

        float scale = 1.0f;
        if (mode == RAY_DENOISER_MODE_QUALITY) scale = 0.6667f;
        else if (mode == RAY_DENOISER_MODE_BALANCED) scale = 0.58f;
        else if (mode == RAY_DENOISER_MODE_PERFORMANCE) scale = 0.50f;

        uint32_t rw = static_cast<uint32_t>(outputWidth * scale + 0.5f);
        uint32_t rh = static_cast<uint32_t>(outputHeight * scale + 0.5f);
        if (rw < 64u) rw = 64u;
        if (rh < 64u) rh = 64u;
        *renderWidth = rw;
        *renderHeight = rh;
        return 1;
    }

    NVSDK_NGX_Resource_VK MakeResource(const RayDenoiserImage& img, bool readWrite)
    {
        NVSDK_NGX_Resource_VK r{};
        r.Type = NVSDK_NGX_RESOURCE_VK_TYPE_VK_IMAGEVIEW;
        r.ReadWrite = readWrite;
        r.Resource.ImageViewInfo.Image = static_cast<VkImage>(img.resource);
        r.Resource.ImageViewInfo.ImageView = static_cast<VkImageView>(img.view);
        r.Resource.ImageViewInfo.Format = static_cast<VkFormat>(img.nativeFormat);
        r.Resource.ImageViewInfo.Width = img.width;
        r.Resource.ImageViewInfo.Height = img.height;
        r.Resource.ImageViewInfo.SubresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        r.Resource.ImageViewInfo.SubresourceRange.baseMipLevel = 0;
        r.Resource.ImageViewInfo.SubresourceRange.levelCount = 1;
        r.Resource.ImageViewInfo.SubresourceRange.baseArrayLayer = 0;
        r.Resource.ImageViewInfo.SubresourceRange.layerCount = 1;
        return r;
    }

    bool EnsureFeature(VkCommandBuffer cmd, uint32_t inW, uint32_t inH, uint32_t outW, uint32_t outH, bool hasGuides)
    {
        const bool wantRR = g_rrSupported && hasGuides;
        if (g_handle && g_inW == inW && g_inH == inH && g_outW == outW && g_outH == outH && g_usingRR == wantRR)
            return true;

        if (g_handle)
        {
            vkDeviceWaitIdle(g_device);
            NVSDK_NGX_VULKAN_ReleaseFeature(g_handle);
            g_handle = nullptr;
        }

        const int flags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
        g_params->Set(NVSDK_NGX_Parameter_CreationNodeMask, 1u);
        g_params->Set(NVSDK_NGX_Parameter_VisibilityNodeMask, 1u);
        g_params->Set(NVSDK_NGX_Parameter_Width, inW);
        g_params->Set(NVSDK_NGX_Parameter_Height, inH);
        g_params->Set(NVSDK_NGX_Parameter_OutWidth, outW);
        g_params->Set(NVSDK_NGX_Parameter_OutHeight, outH);
        g_params->Set(NVSDK_NGX_Parameter_PerfQualityValue, NVSDK_NGX_PerfQuality_Value_MaxQuality);
        g_params->Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags, flags);
        g_params->Set(NVSDK_NGX_Parameter_Use_HW_Depth, NVSDK_NGX_DLSS_Depth_Type_Linear);

        NVSDK_NGX_Result res = NVSDK_NGX_Result_Fail;
        if (wantRR)
        {
            g_params->Set(NVSDK_NGX_Parameter_DLSS_Denoise_Mode, NVSDK_NGX_DLSS_Denoise_Mode_DLUnified);
            g_params->Set(NVSDK_NGX_Parameter_DLSS_Roughness_Mode, NVSDK_NGX_DLSS_Roughness_Mode_Packed);
            res = NVSDK_NGX_VULKAN_CreateFeature(cmd, NVSDK_NGX_Feature_RayReconstruction, g_params, &g_handle);
        }
        else if (g_srSupported)
        {
            res = NVSDK_NGX_VULKAN_CreateFeature(cmd, NVSDK_NGX_Feature_SuperSampling, g_params, &g_handle);
        }

        if (res != NVSDK_NGX_Result_Success || !g_handle)
        {
            if (!g_saidFailure)
            {
                g_saidFailure = true;
                char buf[160];
                std::snprintf(buf, sizeof(buf), "NVIDIA DLSS (Vulkan): CreateFeature failed (0x%08x)", static_cast<unsigned>(res));
                Log(2, buf);
            }
            return false;
        }

        g_inW = inW;
        g_inH = inH;
        g_outW = outW;
        g_outH = outH;
        g_usingRR = wantRR;
        return true;
    }

    int32_t Denoise(const RayDenoiserFrame* frame)
    {
        if (!frame || !g_ngxInitialized || !g_params || (!g_rrSupported && !g_srSupported))
            return 0;
        if (!frame->commandList || !frame->color.resource || !frame->output.resource || !frame->depth.resource || !frame->motion.resource)
            return 0;

        VkCommandBuffer cmd = static_cast<VkCommandBuffer>(frame->commandList);
        const bool hasGuides = frame->diffuseAlbedo.resource && frame->specularAlbedo.resource && frame->normalRoughness.resource;

        if (!EnsureFeature(cmd, frame->renderWidth, frame->renderHeight, frame->outputWidth, frame->outputHeight, hasGuides))
            return 0;

        NVSDK_NGX_Resource_VK colorRes = MakeResource(frame->color, false);
        NVSDK_NGX_Resource_VK outRes = MakeResource(frame->output, true);
        NVSDK_NGX_Resource_VK depthRes = MakeResource(frame->depth, false);
        NVSDK_NGX_Resource_VK motionRes = MakeResource(frame->motion, false);

        g_params->Set(NVSDK_NGX_Parameter_Jitter_Offset_X, frame->jitter[0]);
        g_params->Set(NVSDK_NGX_Parameter_Jitter_Offset_Y, frame->jitter[1]);
        g_params->Set(NVSDK_NGX_Parameter_Reset, frame->reset ? 1 : 0);
        g_params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width, frame->renderWidth);
        g_params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height, frame->renderHeight);
        g_params->Set(NVSDK_NGX_Parameter_Color, &colorRes);
        g_params->Set(NVSDK_NGX_Parameter_Output, &outRes);
        g_params->Set(NVSDK_NGX_Parameter_Depth, &depthRes);
        g_params->Set(NVSDK_NGX_Parameter_MotionVectors, &motionRes);
        g_params->Set(NVSDK_NGX_Parameter_ExposureTexture, static_cast<void*>(nullptr));
        g_params->Set(NVSDK_NGX_Parameter_MV_Scale_X, 1.0f);
        g_params->Set(NVSDK_NGX_Parameter_MV_Scale_Y, 1.0f);

        NVSDK_NGX_Resource_VK diffRes{}, specRes{}, normRes{};
        if (g_usingRR)
        {
            diffRes = MakeResource(frame->diffuseAlbedo, false);
            specRes = MakeResource(frame->specularAlbedo, false);
            normRes = MakeResource(frame->normalRoughness, false);
            g_params->Set(NVSDK_NGX_Parameter_DiffuseAlbedo, &diffRes);
            g_params->Set(NVSDK_NGX_Parameter_SpecularAlbedo, &specRes);
            g_params->Set(NVSDK_NGX_Parameter_GBuffer_Normals, &normRes);
            g_params->Set(NVSDK_NGX_Parameter_GBuffer_Roughness, &normRes);
        }

        NVSDK_NGX_Result res = NVSDK_NGX_VULKAN_EvaluateFeature_C(cmd, g_handle, g_params, nullptr);
        if (res != NVSDK_NGX_Result_Success)
        {
            if (!g_saidFailure)
            {
                g_saidFailure = true;
                char buf[160];
                std::snprintf(buf, sizeof(buf), "NVIDIA DLSS (Vulkan): Evaluate failed (0x%08x)", static_cast<unsigned>(res));
                Log(2, buf);
            }
            return 0;
        }
        return 1;
    }

    void Shutdown(void)
    {
        if (g_device)
            vkDeviceWaitIdle(g_device);
        if (g_handle)
        {
            NVSDK_NGX_VULKAN_ReleaseFeature(g_handle);
            g_handle = nullptr;
        }
        if (g_params)
        {
            NVSDK_NGX_VULKAN_DestroyParameters(g_params);
            g_params = nullptr;
        }
        if (g_ngxInitialized && g_device)
        {
            NVSDK_NGX_VULKAN_Shutdown1(g_device);
            g_ngxInitialized = false;
        }
        g_device = VK_NULL_HANDLE;
    }

    const RayDenoiserPlugin kPlugin = {
        RAY_DENOISER_PLUGIN_VERSION,
        kName,
        kNotice,
        kSplashLine,
        1u,
        BeforeDevice,
        AfterDevice,
        Status,
        RenderSize,
        Denoise,
        Shutdown,
        nullptr,
        nullptr,
        nullptr,
        0u,
        "NVIDIA",
        VulkanInstanceExtensions,
        VulkanDeviceExtensions,
    };
}

extern "C" RAY_PLUGIN_EXPORT const RayDenoiserPlugin* RayDenoiserPluginGet(void)
{
    return &kPlugin;
}
