#include "render/VulkanLoader.h"

#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN

#include <cstdio>
#include <string>

// SDL_LoadObject is used instead of OS headers so this file stays platform-neutral
// (no Windows API outside src/platform/).
#include <SDL_loadso.h>

namespace ge::vk {

namespace {
void* g_library = nullptr;

template <typename T>
T LoadSymbol(const char* name) {
    return reinterpret_cast<T>(SDL_LoadFunction(g_library, name));
}
} // namespace

Api& GetApi() {
    static Api api;
    return api;
}

bool VulkanLibraryAvailable() { return LoadVulkanLibrary(); }

bool LoadVulkanLibrary() {
    Api& api = GetApi();
    if (api.GetInstanceProcAddr != nullptr) return true;
    if (g_library == nullptr) {
#if defined(_WIN32)
        g_library = static_cast<void*>(SDL_LoadObject("vulkan-1.dll"));
#elif defined(__APPLE__)
        g_library = static_cast<void*>(SDL_LoadObject("libvulkan.1.dylib"));
#else
        g_library = static_cast<void*>(SDL_LoadObject("libvulkan.so.1"));
        if (g_library == nullptr) g_library = static_cast<void*>(SDL_LoadObject("libvulkan.so"));
#endif
        if (g_library == nullptr) return false;
    }
    api.GetInstanceProcAddr =
        LoadSymbol<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr");
    if (api.GetInstanceProcAddr == nullptr) return false;
    api.GetDeviceProcAddr = LoadSymbol<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");
    // Global commands are valid with a NULL instance handle.
    api.CreateInstance = reinterpret_cast<PFN_vkCreateInstance>(
        api.GetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));
    return api.CreateInstance != nullptr;
}

bool LoadVulkanInstance(VkInstance instance) {
    Api& api = GetApi();
    if (api.GetInstanceProcAddr == nullptr || instance == VK_NULL_HANDLE) return false;
    auto load = [&](const char* name) -> PFN_vkVoidFunction {
        PFN_vkVoidFunction fn = api.GetInstanceProcAddr(instance, name);
        if (fn == nullptr && api.GetDeviceProcAddr != nullptr) {
            // Global/instance functions are not returned by vkGetDeviceProcAddr(NULL,...); this is
            // only a secondary attempt for exotic loaders.
            fn = api.GetInstanceProcAddr(VK_NULL_HANDLE, name);
        }
        return fn;
    };
    bool ok = true;
#define GE_VK_LOAD(field)                                                       \
    api.field = reinterpret_cast<PFN_vk##field>(load("vk" #field));            \
    if (api.field == nullptr) {                                                 \
        std::fprintf(stderr, "[vulkan] missing entry point: vk%s\n", #field);   \
        ok = false;                                                             \
    }
#define GE_VK_LOAD_NAMED(field, pfn, symName)                                   \
    api.field = reinterpret_cast<PFN_vk##pfn>(load(symName));                   \
    if (api.field == nullptr) {                                                 \
        std::fprintf(stderr, "[vulkan] missing entry point: %s\n", symName);    \
        ok = false;                                                             \
    }
    GE_VK_LOAD(DestroyInstance)
    GE_VK_LOAD(EnumeratePhysicalDevices)
    GE_VK_LOAD(GetPhysicalDeviceProperties)
    GE_VK_LOAD(GetPhysicalDeviceMemoryProperties)
    GE_VK_LOAD(GetPhysicalDeviceQueueFamilyProperties)
    GE_VK_LOAD(GetPhysicalDeviceSurfaceCapabilitiesKHR)
    GE_VK_LOAD(GetPhysicalDeviceSurfaceFormatsKHR)
    GE_VK_LOAD(GetPhysicalDeviceSurfacePresentModesKHR)
    GE_VK_LOAD(GetPhysicalDeviceSurfaceSupportKHR)
    GE_VK_LOAD(CreateDevice)
    GE_VK_LOAD(DestroyDevice)
    GE_VK_LOAD(GetDeviceQueue)
    GE_VK_LOAD(DeviceWaitIdle)
    GE_VK_LOAD(DestroySurfaceKHR)
    GE_VK_LOAD(CreateSwapchainKHR)
    GE_VK_LOAD(DestroySwapchainKHR)
    GE_VK_LOAD(GetSwapchainImagesKHR)
    GE_VK_LOAD(AcquireNextImageKHR)
    GE_VK_LOAD(QueuePresentKHR)
    GE_VK_LOAD(QueueSubmit)
    GE_VK_LOAD(QueueWaitIdle)
    GE_VK_LOAD(CreateImageView)
    GE_VK_LOAD(DestroyImageView)
    GE_VK_LOAD(CreateRenderPass)
    GE_VK_LOAD(DestroyRenderPass)
    GE_VK_LOAD(CreateFramebuffer)
    GE_VK_LOAD(DestroyFramebuffer)
    GE_VK_LOAD(CreateCommandPool)
    GE_VK_LOAD(DestroyCommandPool)
    GE_VK_LOAD(AllocateCommandBuffers)
    GE_VK_LOAD(FreeCommandBuffers)
    GE_VK_LOAD(ResetCommandBuffer)
    GE_VK_LOAD(BeginCommandBuffer)
    GE_VK_LOAD(EndCommandBuffer)
    GE_VK_LOAD(CmdBeginRenderPass)
    GE_VK_LOAD(CmdEndRenderPass)
    GE_VK_LOAD(CmdPipelineBarrier)
    GE_VK_LOAD(CmdCopyBuffer)
    GE_VK_LOAD(CmdCopyBufferToImage)
    GE_VK_LOAD(CmdCopyImageToBuffer)
    GE_VK_LOAD(CmdSetViewport)
    GE_VK_LOAD(CmdSetScissor)
    GE_VK_LOAD(CmdBindPipeline)
    GE_VK_LOAD(CmdBindDescriptorSets)
    GE_VK_LOAD(CmdBindVertexBuffers)
    GE_VK_LOAD(CmdBindIndexBuffer)
    GE_VK_LOAD(CmdPushConstants)
    GE_VK_LOAD(CmdDraw)
    GE_VK_LOAD(CmdDrawIndexed)
    GE_VK_LOAD_NAMED(CreateSem, CreateSemaphore, "vkCreateSemaphore")
    GE_VK_LOAD(DestroySemaphore)
    GE_VK_LOAD(CreateFence)
    GE_VK_LOAD(DestroyFence)
    GE_VK_LOAD(WaitForFences)
    GE_VK_LOAD(ResetFences)
    GE_VK_LOAD(CreateBuffer)
    GE_VK_LOAD(DestroyBuffer)
    GE_VK_LOAD(GetBufferMemoryRequirements)
    GE_VK_LOAD(AllocateMemory)
    GE_VK_LOAD(FreeMemory)
    GE_VK_LOAD(BindBufferMemory)
    GE_VK_LOAD(MapMemory)
    GE_VK_LOAD(UnmapMemory)
    GE_VK_LOAD(CreateImage)
    GE_VK_LOAD(DestroyImage)
    GE_VK_LOAD(GetImageMemoryRequirements)
    GE_VK_LOAD(BindImageMemory)
    GE_VK_LOAD(CreateSampler)
    GE_VK_LOAD(DestroySampler)
    GE_VK_LOAD(CreateShaderModule)
    GE_VK_LOAD(DestroyShaderModule)
    GE_VK_LOAD(CreateDescriptorSetLayout)
    GE_VK_LOAD(DestroyDescriptorSetLayout)
    GE_VK_LOAD(CreateDescriptorPool)
    GE_VK_LOAD(DestroyDescriptorPool)
    GE_VK_LOAD(AllocateDescriptorSets)
    GE_VK_LOAD(FreeDescriptorSets)
    GE_VK_LOAD(UpdateDescriptorSets)
    GE_VK_LOAD(CreatePipelineLayout)
    GE_VK_LOAD(DestroyPipelineLayout)
    GE_VK_LOAD(CreateGraphicsPipelines)
    GE_VK_LOAD(DestroyPipeline)
#undef GE_VK_LOAD
    return ok;
}

} // namespace ge::vk

#endif // GE_HAVE_VULKAN