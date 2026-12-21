#include "render/VulkanContext.h"

#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/ImageWrite.h"

#include <SDL.h>
#include <SDL_vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace ge {

namespace {

const char* ResultName(VkResult r) {
    switch (r) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_NOT_READY: return "VK_NOT_READY";
        case VK_TIMEOUT: return "VK_TIMEOUT";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
        case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
        default: return "VK_ERROR";
    }
}

VkPipelineStageFlags StageForLayout(VkImageLayout layout) {
    switch (layout) {
        case VK_IMAGE_LAYOUT_UNDEFINED: return VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: return VK_PIPELINE_STAGE_TRANSFER_BIT;
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: return VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            return VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            return VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        default: return VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    }
}

VkAccessFlags AccessForLayout(VkImageLayout layout) {
    switch (layout) {
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: return VK_ACCESS_TRANSFER_WRITE_BIT;
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: return VK_ACCESS_TRANSFER_READ_BIT;
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: return VK_ACCESS_SHADER_READ_BIT;
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            return VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        default: return 0;
    }
}

} // namespace

struct VulkanContext::Impl {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memProps{};
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    uint32_t apiVersion = VK_API_VERSION_1_0;
    VkSurfaceKHR surface = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat colorFormat = VK_FORMAT_B8G8R8A8_UNORM;
    VkColorSpaceKHR colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkExtent2D extent{0, 0};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> framebuffers;
    VkImage depthImage = VK_NULL_HANDLE;
    VkDeviceMemory depthMem = VK_NULL_HANDLE;
    VkImageView depthView = VK_NULL_HANDLE;
    VkRenderPass renderPass = VK_NULL_HANDLE;

    VkCommandPool cmdPool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkCommandPool singlePool = VK_NULL_HANDLE;
    VkFence singleFence = VK_NULL_HANDLE;

    VkSemaphore imageAvailable = VK_NULL_HANDLE;
    VkSemaphore renderFinished = VK_NULL_HANDLE;
    VkFence inFlightFence = VK_NULL_HANDLE;
    bool frameSubmitted = false;

    bool inFrame = false;
    bool inMainPass = false;
    bool swapchainDirty = false;
    bool vsync = true;
    bool active = false;
    uint32_t imageIndex = 0;
    float clear[4] = {0.05f, 0.06f, 0.08f, 1.0f};

    // ---- offline frame capture ----
    bool captureEnabled = false;
    std::string captureDir;
    int captureEvery = 1;
    int captureStart = 0;
    uint64_t frameCounter = 0;
    VkBuffer readbackBuf = VK_NULL_HANDLE;
    VkDeviceMemory readbackMem = VK_NULL_HANDLE;
    void* readbackMapped = nullptr;
    VkDeviceSize readbackSize = 0;
    bool swapchainSupportsTransferSrc = false;
    int pendingWidth = 0;
    int pendingHeight = 0;
    char deviceName[256] = {0};

    VulkanContext::TexRegisterFn texReg = nullptr;
    VulkanContext::TexUnregisterFn texUnreg = nullptr;

    vk::Api& api() const { return vk::GetApi(); }

    // ---- device selection -----------------------------------------------------------------
    bool PickPhysicalDevice() {
        vk::Api& a = api();
        uint32_t count = 0;
        if (a.EnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS || count == 0) {
            return false;
        }
        std::vector<VkPhysicalDevice> devices(count);
        a.EnumeratePhysicalDevices(instance, &count, devices.data());
        VkPhysicalDevice best = VK_NULL_HANDLE;
        int bestScore = -1;
        for (VkPhysicalDevice dev : devices) {
            VkPhysicalDeviceProperties props{};
            a.GetPhysicalDeviceProperties(dev, &props);
            if (props.apiVersion < VK_API_VERSION_1_0) continue;
            uint32_t familyCount = 0;
            a.GetPhysicalDeviceQueueFamilyProperties(dev, &familyCount, nullptr);
            std::vector<VkQueueFamilyProperties> families(familyCount);
            a.GetPhysicalDeviceQueueFamilyProperties(dev, &familyCount, families.data());
            bool hasQueue = false;
            for (uint32_t i = 0; i < familyCount; ++i) {
                if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) continue;
                VkBool32 present = VK_FALSE;
                if (a.GetPhysicalDeviceSurfaceSupportKHR(dev, i, surface, &present) != VK_SUCCESS) {
                    continue;
                }
                if (present == VK_TRUE) {
                    hasQueue = true;
                    break;
                }
            }
            if (!hasQueue) continue;
            uint32_t fmtCount = 0;
            uint32_t modeCount = 0;
            a.GetPhysicalDeviceSurfaceFormatsKHR(dev, surface, &fmtCount, nullptr);
            a.GetPhysicalDeviceSurfacePresentModesKHR(dev, surface, &modeCount, nullptr);
            if (fmtCount == 0 || modeCount == 0) continue;
            int score = 1;
            if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 1000;
            else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 500;
            if (score > bestScore) {
                bestScore = score;
                best = dev;
            }
        }
        if (best == VK_NULL_HANDLE) return false;
        physical = best;
        return true;
    }

    bool CreateDeviceAndQueue() {
        vk::Api& a = api();
        VkPhysicalDeviceProperties props{};
        a.GetPhysicalDeviceProperties(physical, &props);
        std::snprintf(deviceName, sizeof(deviceName), "%s", props.deviceName);

        uint32_t familyCount = 0;
        a.GetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        a.GetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, families.data());
        bool found = false;
        for (uint32_t i = 0; i < familyCount; ++i) {
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) continue;
            VkBool32 present = VK_FALSE;
            if (a.GetPhysicalDeviceSurfaceSupportKHR(physical, i, surface, &present) != VK_SUCCESS) {
                continue;
            }
            if (present == VK_TRUE) {
                queueFamily = i;
                found = true;
                break;
            }
        }
        if (!found) return false;

        const float priority = 1.0f;
        VkDeviceQueueCreateInfo qci{};
        qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qci.queueFamilyIndex = queueFamily;
        qci.queueCount = 1;
        qci.pQueuePriorities = &priority;

        const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.enabledExtensionCount = 1;
        dci.ppEnabledExtensionNames = extensions;
        VkResult r = a.CreateDevice(physical, &dci, nullptr, &device);
        if (r != VK_SUCCESS) {
            GE_ERRORF("vulkan", ErrorCode::Unknown, "vkCreateDevice failed: %s", ResultName(r));
            return false;
        }
        a.GetDeviceQueue(device, queueFamily, 0, &queue);
        a.GetPhysicalDeviceMemoryProperties(physical, &memProps);
        return true;
    }

    bool CreatePoolsAndSync() {
        vk::Api& a = api();
        VkCommandPoolCreateInfo pci{};
        pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pci.queueFamilyIndex = queueFamily;
        if (a.CreateCommandPool(device, &pci, nullptr, &cmdPool) != VK_SUCCESS) return false;
        VkCommandBufferAllocateInfo cbi{};
        cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbi.commandPool = cmdPool;
        cbi.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbi.commandBufferCount = 1;
        if (a.AllocateCommandBuffers(device, &cbi, &cmd) != VK_SUCCESS) return false;
        if (a.CreateCommandPool(device, &pci, nullptr, &singlePool) != VK_SUCCESS) return false;

        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (a.CreateFence(device, &fci, nullptr, &singleFence) != VK_SUCCESS) return false;
        fci.flags = 0;
        if (a.CreateFence(device, &fci, nullptr, &inFlightFence) != VK_SUCCESS) return false;

        VkSemaphoreCreateInfo sci{};
        sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (a.CreateSem(device, &sci, nullptr, &imageAvailable) != VK_SUCCESS) return false;
        if (a.CreateSem(device, &sci, nullptr, &renderFinished) != VK_SUCCESS) return false;
        return true;
    }

    bool EnsureReadbackBuffer(VkDeviceSize bytes) {
        if (readbackBuf != VK_NULL_HANDLE && readbackSize >= bytes) return true;
        DestroyReadbackBuffer();
        if (!VulkanContext::Get().CreateMappedBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                                     readbackBuf, readbackMem, &readbackMapped)) {
            readbackBuf = VK_NULL_HANDLE;
            readbackMem = VK_NULL_HANDLE;
            readbackMapped = nullptr;
            return false;
        }
        readbackSize = bytes;
        return true;
    }

    void DestroyReadbackBuffer() {
        vk::Api& a = api();
        if (readbackMapped != nullptr && readbackMem != VK_NULL_HANDLE) {
            a.UnmapMemory(device, readbackMem);
        }
        if (readbackBuf != VK_NULL_HANDLE) a.DestroyBuffer(device, readbackBuf, nullptr);
        if (readbackMem != VK_NULL_HANDLE) a.FreeMemory(device, readbackMem, nullptr);
        readbackBuf = VK_NULL_HANDLE;
        readbackMem = VK_NULL_HANDLE;
        readbackMapped = nullptr;
        readbackSize = 0;
    }

    // Recovery path when a frame fails AFTER AcquireNextImageKHR succeeded (e.g. command buffer
    // begin/submit failure). The binary imageAvailable semaphore is already signalled and the
    // acquired image stays pending; simply returning would make the next acquire invalid
    // (VUID-vkAcquireNextImageKHR-semaphore-01779) and can wedge the swapchain forever. Submit a
    // no-op batch that consumes the wait semaphore and presents the unused image so sync returns
    // to a clean idle state. The fence must already be unsignalled (reset in BeginFrame).
    void RecoverFromFailedFrame() {
        vk::Api& a = api();
        if (imageAvailable == VK_NULL_HANDLE || renderFinished == VK_NULL_HANDLE ||
            inFlightFence == VK_NULL_HANDLE || swapchain == VK_NULL_HANDLE) {
            swapchainDirty = true;
            return;
        }
        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &imageAvailable;
        si.pWaitDstStageMask = &waitStage;
        si.commandBufferCount = 0;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &renderFinished;
        if (a.QueueSubmit(queue, 1, &si, inFlightFence) != VK_SUCCESS) {
            swapchainDirty = true;
            return;
        }
        frameSubmitted = true;
        VkPresentInfoKHR pi{};
        pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &renderFinished;
        pi.swapchainCount = 1;
        pi.pSwapchains = &swapchain;
        pi.pImageIndices = &imageIndex;
        const VkResult pr = a.QueuePresentKHR(queue, &pi);
        if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) swapchainDirty = true;
    }

    void DestroySwapchainResources() {
        vk::Api& a = api();
        for (VkFramebuffer fb : framebuffers) {
            if (fb != VK_NULL_HANDLE) a.DestroyFramebuffer(device, fb, nullptr);
        }
        framebuffers.clear();
        if (depthView != VK_NULL_HANDLE) {
            a.DestroyImageView(device, depthView, nullptr);
            depthView = VK_NULL_HANDLE;
        }
        if (depthImage != VK_NULL_HANDLE) {
            a.DestroyImage(device, depthImage, nullptr);
            depthImage = VK_NULL_HANDLE;
        }
        if (depthMem != VK_NULL_HANDLE) {
            a.FreeMemory(device, depthMem, nullptr);
            depthMem = VK_NULL_HANDLE;
        }
        for (VkImageView view : views) {
            if (view != VK_NULL_HANDLE) a.DestroyImageView(device, view, nullptr);
        }
        views.clear();
        images.clear();
        if (swapchain != VK_NULL_HANDLE) {
            a.DestroySwapchainKHR(device, swapchain, nullptr);
            swapchain = VK_NULL_HANDLE;
        }
    }

    bool ChooseSurfaceFormat() {
        vk::Api& a = api();
        uint32_t count = 0;
        a.GetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, nullptr);
        if (count == 0) return false;
        std::vector<VkSurfaceFormatKHR> formats(count);
        a.GetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, formats.data());
        if (count == 1 && formats[0].format == VK_FORMAT_UNDEFINED) {
            colorFormat = VK_FORMAT_B8G8R8A8_UNORM;
            colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            return true;
        }
        auto matches = [&](VkFormat fmt) -> bool {
            for (const auto& f : formats) {
                if (f.format == fmt) {
                    colorFormat = f.format;
                    colorSpace = f.colorSpace;
                    return true;
                }
            }
            return false;
        };
        // BGRA8 / RGBA8 UNORM gives predictable non-linear shading matching the GL backend.
        if (matches(VK_FORMAT_B8G8R8A8_UNORM)) return true;
        if (matches(VK_FORMAT_R8G8B8A8_UNORM)) return true;
        if (matches(VK_FORMAT_B8G8R8A8_SRGB)) return true;
        if (matches(VK_FORMAT_R8G8B8A8_SRGB)) return true;
        colorFormat = formats[0].format;
        colorSpace = formats[0].colorSpace;
        return true;
    }

    VkPresentModeKHR ChoosePresentMode() const {
        VkPresentModeKHR wanted = VK_PRESENT_MODE_FIFO_KHR;
        if (!vsync) {
            uint32_t count = 0;
            api().GetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &count, nullptr);
            std::vector<VkPresentModeKHR> modes(count);
            api().GetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &count, modes.data());
            auto has = [&](VkPresentModeKHR m) {
                return std::find(modes.begin(), modes.end(), m) != modes.end();
            };
            if (has(VK_PRESENT_MODE_MAILBOX_KHR)) wanted = VK_PRESENT_MODE_MAILBOX_KHR;
            else if (has(VK_PRESENT_MODE_IMMEDIATE_KHR)) wanted = VK_PRESENT_MODE_IMMEDIATE_KHR;
        }
        return wanted;
    }

    bool RecreateSwapchain(int wantWidth, int wantHeight) {
        vk::Api& a = api();
        if (wantWidth <= 0 || wantHeight <= 0) return false;
        a.DeviceWaitIdle(device);

        VkSurfaceCapabilitiesKHR caps{};
        if (a.GetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps) != VK_SUCCESS) {
            return false;
        }
        if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0) {
            return false; // minimized / zero-sized surface
        }

        const bool firstTime = (renderPass == VK_NULL_HANDLE);
        if (firstTime) {
            if (!ChooseSurfaceFormat()) return false;
        }
        VkExtent2D ext;
        if (caps.currentExtent.width != 0xFFFFFFFFu) {
            ext = caps.currentExtent;
        } else {
            ext.width = static_cast<uint32_t>(std::clamp(wantWidth, static_cast<int>(caps.minImageExtent.width),
                                                        static_cast<int>(caps.maxImageExtent.width)));
            ext.height = static_cast<uint32_t>(std::clamp(wantHeight, static_cast<int>(caps.minImageExtent.height),
                                                          static_cast<int>(caps.maxImageExtent.height)));
        }
        uint32_t imageCount = caps.minImageCount + 1;
        if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) imageCount = caps.maxImageCount;
        if (imageCount < 2) imageCount = 2;

        VkCompositeAlphaFlagBitsKHR composite = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if ((caps.supportedCompositeAlpha & composite) == 0) {
            if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR) {
                composite = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
            } else if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) {
                composite = VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
            } else if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR) {
                composite = VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
            }
        }

        VkSwapchainKHR oldSwapchain = swapchain;
        VkSwapchainCreateInfoKHR sci{};
        sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        sci.surface = surface;
        sci.minImageCount = imageCount;
        sci.imageFormat = colorFormat;
        sci.imageColorSpace = colorSpace;
        sci.imageExtent = ext;
        sci.imageArrayLayers = 1;
        const bool canTransferSrc =
            (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
        swapchainSupportsTransferSrc = canTransferSrc;
        sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                         (canTransferSrc ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0u);
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        sci.preTransform = caps.currentTransform;
        sci.compositeAlpha = composite;
        sci.presentMode = ChoosePresentMode();
        sci.clipped = VK_TRUE;
        sci.oldSwapchain = oldSwapchain;
        VkSwapchainKHR newSwapchain = VK_NULL_HANDLE;
        VkResult r = a.CreateSwapchainKHR(device, &sci, nullptr, &newSwapchain);
        if (r != VK_SUCCESS) {
            GE_ERRORF("vulkan", ErrorCode::Unknown, "vkCreateSwapchainKHR failed: %s", ResultName(r));
            return false;
        }
        // Destroy the previous swapchain images/views now that the new one exists.
        for (VkImageView view : views) {
            if (view != VK_NULL_HANDLE) a.DestroyImageView(device, view, nullptr);
        }
        views.clear();
        for (VkFramebuffer fb : framebuffers) {
            if (fb != VK_NULL_HANDLE) a.DestroyFramebuffer(device, fb, nullptr);
        }
        framebuffers.clear();
        if (depthView != VK_NULL_HANDLE) {
            a.DestroyImageView(device, depthView, nullptr);
            depthView = VK_NULL_HANDLE;
        }
        if (depthImage != VK_NULL_HANDLE) {
            a.DestroyImage(device, depthImage, nullptr);
            depthImage = VK_NULL_HANDLE;
        }
        if (depthMem != VK_NULL_HANDLE) {
            a.FreeMemory(device, depthMem, nullptr);
            depthMem = VK_NULL_HANDLE;
        }
        if (oldSwapchain != VK_NULL_HANDLE) a.DestroySwapchainKHR(device, oldSwapchain, nullptr);
        swapchain = newSwapchain;
        extent = ext;

        uint32_t count = 0;
        a.GetSwapchainImagesKHR(device, swapchain, &count, nullptr);
        images.resize(count);
        a.GetSwapchainImagesKHR(device, swapchain, &count, images.data());
        views.resize(count, VK_NULL_HANDLE);
        for (uint32_t i = 0; i < count; ++i) {
            VkImageViewCreateInfo vci{};
            vci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            vci.image = images[i];
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.format = colorFormat;
            vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            vci.subresourceRange.levelCount = 1;
            vci.subresourceRange.layerCount = 1;
            if (a.CreateImageView(device, &vci, nullptr, &views[i]) != VK_SUCCESS) return false;
        }

        // Depth attachment (D32_SFLOAT is mandatory for depth attachments in core Vulkan).
        VkImageCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_D32_SFLOAT;
        ici.extent = {ext.width, ext.height, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (a.CreateImage(device, &ici, nullptr, &depthImage) != VK_SUCCESS) return false;
        VkMemoryRequirements req{};
        a.GetImageMemoryRequirements(device, depthImage, &req);
        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (a.AllocateMemory(device, &mai, nullptr, &depthMem) != VK_SUCCESS) return false;
        a.BindImageMemory(device, depthImage, depthMem, 0);
        VkImageViewCreateInfo dvi{};
        dvi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        dvi.image = depthImage;
        dvi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        dvi.format = VK_FORMAT_D32_SFLOAT;
        dvi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        dvi.subresourceRange.levelCount = 1;
        dvi.subresourceRange.layerCount = 1;
        if (a.CreateImageView(device, &dvi, nullptr, &depthView) != VK_SUCCESS) return false;

        if (renderPass == VK_NULL_HANDLE) {
            VkAttachmentDescription att[2]{};
            att[0].format = colorFormat;
            att[0].samples = VK_SAMPLE_COUNT_1_BIT;
            att[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            att[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            att[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            att[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            att[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            att[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            att[1].format = VK_FORMAT_D32_SFLOAT;
            att[1].samples = VK_SAMPLE_COUNT_1_BIT;
            att[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            att[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            att[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            att[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            att[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            att[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
            VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
            VkSubpassDescription sub{};
            sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            sub.colorAttachmentCount = 1;
            sub.pColorAttachments = &colorRef;
            sub.pDepthStencilAttachment = &depthRef;
            VkSubpassDependency dep{};
            dep.srcSubpass = VK_SUBPASS_EXTERNAL;
            dep.dstSubpass = 0;
            dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                               VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
            dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                               VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
            dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            VkRenderPassCreateInfo rpci{};
            rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
            rpci.attachmentCount = 2;
            rpci.pAttachments = att;
            rpci.subpassCount = 1;
            rpci.pSubpasses = &sub;
            rpci.dependencyCount = 1;
            rpci.pDependencies = &dep;
            if (a.CreateRenderPass(device, &rpci, nullptr, &renderPass) != VK_SUCCESS) return false;
        }

        framebuffers.resize(count, VK_NULL_HANDLE);
        for (uint32_t i = 0; i < count; ++i) {
            VkImageView attachments[2] = {views[i], depthView};
            VkFramebufferCreateInfo fbci{};
            fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            fbci.renderPass = renderPass;
            fbci.attachmentCount = 2;
            fbci.pAttachments = attachments;
            fbci.width = ext.width;
            fbci.height = ext.height;
            fbci.layers = 1;
            if (a.CreateFramebuffer(device, &fbci, nullptr, &framebuffers[i]) != VK_SUCCESS) {
                return false;
            }
        }
        swapchainDirty = false;
        return true;
    }

    uint32_t FindMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
        for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
            if ((typeBits & (1u << i)) != 0 &&
                (memProps.memoryTypes[i].propertyFlags & props) == props) {
                return i;
            }
        }
        return 0;
    }
};

VulkanContext::VulkanContext() : m_impl(std::make_unique<Impl>()) {}
VulkanContext::~VulkanContext() { Shutdown(); }

VulkanContext& VulkanContext::Get() {
    static VulkanContext ctx;
    return ctx;
}

const char* VulkanContext::BackendName() const { return "Vulkan"; }

bool VulkanContext::Initialize(void* sdlWindow, int width, int height, bool vsync,
                               std::string* outError) {
    Impl& d = *m_impl;
    if (d.active) return true;
    if (sdlWindow == nullptr) {
        if (outError) *outError = "no window handle";
        return false;
    }
    if (!vk::LoadVulkanLibrary()) {
        if (outError) *outError = "vulkan-1.dll not found";
        return false;
    }
    vk::Api& a = vk::GetApi();
    SDL_Window* win = static_cast<SDL_Window*>(sdlWindow);
    unsigned int extCount = 0;
    if (SDL_Vulkan_GetInstanceExtensions(win, &extCount, nullptr) == SDL_FALSE || extCount == 0) {
        if (outError) *outError = std::string("SDL_Vulkan_GetInstanceExtensions failed: ") + SDL_GetError();
        return false;
    }
    std::vector<const char*> extensions(extCount);
    SDL_Vulkan_GetInstanceExtensions(win, &extCount, extensions.data());

    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "GEngine";
    app.applicationVersion = VK_MAKE_VERSION(0, 19, 0);
    app.pEngineName = "GEngine";
    app.engineVersion = VK_MAKE_VERSION(0, 19, 0);
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = extCount;
    ici.ppEnabledExtensionNames = extensions.data();
    VkResult r = a.CreateInstance(&ici, nullptr, &d.instance);
    if (r == VK_ERROR_INCOMPATIBLE_DRIVER) {
        app.apiVersion = VK_API_VERSION_1_0;
        r = a.CreateInstance(&ici, nullptr, &d.instance);
    }
    if (r != VK_SUCCESS) {
        if (outError) *outError = std::string("vkCreateInstance failed: ") + ResultName(r);
        d.instance = VK_NULL_HANDLE;
        return false;
    }
    d.apiVersion = app.apiVersion;
    if (!vk::LoadVulkanInstance(d.instance)) {
        if (outError) *outError = "failed to resolve Vulkan entry points";
        Shutdown();
        return false;
    }
    if (SDL_Vulkan_CreateSurface(win, d.instance, &d.surface) == SDL_FALSE) {
        if (outError) *outError = std::string("SDL_Vulkan_CreateSurface failed: ") + SDL_GetError();
        d.surface = VK_NULL_HANDLE;
        Shutdown();
        return false;
    }
    if (!d.PickPhysicalDevice()) {
        if (outError) *outError = "no Vulkan device with graphics+present queue and swapchain support";
        Shutdown();
        return false;
    }
    if (!d.CreateDeviceAndQueue()) {
        if (outError) *outError = "vkCreateDevice failed";
        Shutdown();
        return false;
    }
    if (!d.CreatePoolsAndSync()) {
        if (outError) *outError = "failed to create Vulkan command pools / sync objects";
        Shutdown();
        return false;
    }
    d.vsync = vsync;
    d.pendingWidth = width;
    d.pendingHeight = height;
    if (!d.RecreateSwapchain(width, height)) {
        if (outError) *outError = "failed to create Vulkan swapchain";
        Shutdown();
        return false;
    }
    d.active = true;
    const VkExtent2D ext = d.extent;
    VkPhysicalDeviceProperties props{};
    a.GetPhysicalDeviceProperties(d.physical, &props);
    GE_INFOF("vulkan", ErrorCode::Ok,
             "Vulkan device ready: %s | api=%u.%u.%u | swapchain=%ux%u images=%u format=%d (dynamically loaded vulkan-1.dll)",
             d.deviceName, VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion),
             VK_VERSION_PATCH(props.apiVersion), ext.width, ext.height,
             static_cast<unsigned>(d.images.size()), static_cast<int>(d.colorFormat));
    return true;
}

void VulkanContext::Shutdown() {
    Impl& d = *m_impl;
    vk::Api& a = vk::GetApi();
    d.inFrame = false;
    d.inMainPass = false;
    if (d.device != VK_NULL_HANDLE) {
        a.DeviceWaitIdle(d.device);
        d.DestroyReadbackBuffer();
        d.DestroySwapchainResources();
        if (d.renderPass != VK_NULL_HANDLE) {
            a.DestroyRenderPass(d.device, d.renderPass, nullptr);
            d.renderPass = VK_NULL_HANDLE;
        }
        if (d.inFlightFence != VK_NULL_HANDLE) {
            a.DestroyFence(d.device, d.inFlightFence, nullptr);
            d.inFlightFence = VK_NULL_HANDLE;
        }
        if (d.singleFence != VK_NULL_HANDLE) {
            a.DestroyFence(d.device, d.singleFence, nullptr);
            d.singleFence = VK_NULL_HANDLE;
        }
        if (d.imageAvailable != VK_NULL_HANDLE) {
            a.DestroySemaphore(d.device, d.imageAvailable, nullptr);
            d.imageAvailable = VK_NULL_HANDLE;
        }
        if (d.renderFinished != VK_NULL_HANDLE) {
            a.DestroySemaphore(d.device, d.renderFinished, nullptr);
            d.renderFinished = VK_NULL_HANDLE;
        }
        if (d.cmdPool != VK_NULL_HANDLE) {
            a.DestroyCommandPool(d.device, d.cmdPool, nullptr);
            d.cmdPool = VK_NULL_HANDLE;
        }
        if (d.singlePool != VK_NULL_HANDLE) {
            a.DestroyCommandPool(d.device, d.singlePool, nullptr);
            d.singlePool = VK_NULL_HANDLE;
        }
        a.DestroyDevice(d.device, nullptr);
        d.device = VK_NULL_HANDLE;
    }
    if (d.surface != VK_NULL_HANDLE && d.instance != VK_NULL_HANDLE &&
        a.DestroySurfaceKHR != nullptr) {
        a.DestroySurfaceKHR(d.instance, d.surface, nullptr);
    }
    d.surface = VK_NULL_HANDLE;
    if (d.instance != VK_NULL_HANDLE && a.DestroyInstance != nullptr) {
        a.DestroyInstance(d.instance, nullptr);
    }
    d.instance = VK_NULL_HANDLE;
    d.physical = VK_NULL_HANDLE;
    d.queue = VK_NULL_HANDLE;
    d.frameSubmitted = false;
    d.swapchainDirty = false;
    d.active = false;
    d.texReg = nullptr;
    d.texUnreg = nullptr;
    d.cmd = VK_NULL_HANDLE;
    d.captureEnabled = false;
    d.captureDir.clear();
    d.frameCounter = 0;
    d.readbackBuf = VK_NULL_HANDLE;
    d.readbackMem = VK_NULL_HANDLE;
    d.readbackMapped = nullptr;
    d.readbackSize = 0;
}

bool VulkanContext::IsActive() const { return m_impl->active && m_impl->device != VK_NULL_HANDLE; }
bool VulkanContext::IsInFrame() const { return m_impl->inFrame; }
bool VulkanContext::IsInMainPass() const { return m_impl->inMainPass; }
int VulkanContext::Width() const { return static_cast<int>(m_impl->extent.width); }
int VulkanContext::Height() const { return static_cast<int>(m_impl->extent.height); }

void VulkanContext::SetVsync(bool enabled) {
    if (m_impl->vsync != enabled) {
        m_impl->vsync = enabled;
        m_impl->swapchainDirty = true;
    }
}

bool VulkanContext::BeginFrame(const float clearColor[4], int windowWidth, int windowHeight) {
    Impl& d = *m_impl;
    if (!d.active || d.inFrame) return false;
    if (windowWidth <= 0 || windowHeight <= 0) return false;
    if (d.swapchainDirty || static_cast<uint32_t>(windowWidth) != d.extent.width ||
        static_cast<uint32_t>(windowHeight) != d.extent.height) {
        if (!d.RecreateSwapchain(windowWidth, windowHeight)) return false;
    }
    vk::Api& a = vk::GetApi();
    if (d.frameSubmitted) {
        a.WaitForFences(d.device, 1, &d.inFlightFence, VK_TRUE, UINT64_MAX);
        d.frameSubmitted = false;
    }
    VkResult r = a.AcquireNextImageKHR(d.device, d.swapchain, UINT64_MAX, d.imageAvailable,
                                       VK_NULL_HANDLE, &d.imageIndex);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) {
        if (!d.RecreateSwapchain(windowWidth, windowHeight)) return false;
        r = a.AcquireNextImageKHR(d.device, d.swapchain, UINT64_MAX, d.imageAvailable,
                                  VK_NULL_HANDLE, &d.imageIndex);
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        GE_WARNF("vulkan", ErrorCode::Unknown, "vkAcquireNextImageKHR failed: %s", ResultName(r));
        if (r == VK_ERROR_OUT_OF_DATE_KHR) d.swapchainDirty = true;
        return false;
    }
    a.ResetFences(d.device, 1, &d.inFlightFence);
    a.ResetCommandBuffer(d.cmd, 0);
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (a.BeginCommandBuffer(d.cmd, &bi) != VK_SUCCESS) {
        GE_WARN("vulkan", ErrorCode::Unknown, "vkBeginCommandBuffer failed; skipping frame");
        d.RecoverFromFailedFrame();
        return false;
    }
    for (int i = 0; i < 4; ++i) d.clear[i] = clearColor ? clearColor[i] : 0.05f;
    d.inFrame = true;
    d.inMainPass = false;
    return true;
}

void VulkanContext::SetFrameClearColor(const float rgba[4]) {
    Impl& d = *m_impl;
    if (d.inMainPass || rgba == nullptr) return;
    for (int i = 0; i < 4; ++i) d.clear[i] = rgba[i];
}

bool VulkanContext::BeginMainPass() {
    Impl& d = *m_impl;
    if (!d.active || !d.inFrame || d.inMainPass) return false;
    if (d.imageIndex >= d.framebuffers.size() || d.framebuffers[d.imageIndex] == VK_NULL_HANDLE) {
        return false;
    }
    vk::Api& a = vk::GetApi();
    VkClearValue clears[2]{};
    clears[0].color.float32[0] = d.clear[0];
    clears[0].color.float32[1] = d.clear[1];
    clears[0].color.float32[2] = d.clear[2];
    clears[0].color.float32[3] = d.clear[3];
    clears[1].depthStencil.depth = 1.0f;
    clears[1].depthStencil.stencil = 0;
    VkRenderPassBeginInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rp.renderPass = d.renderPass;
    rp.framebuffer = d.framebuffers[d.imageIndex];
    rp.renderArea = {{0, 0}, d.extent};
    rp.clearValueCount = 2;
    rp.pClearValues = clears;
    a.CmdBeginRenderPass(d.cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport vp{0.0f, 0.0f, static_cast<float>(d.extent.width),
                  static_cast<float>(d.extent.height), 0.0f, 1.0f};
    VkRect2D sc{{0, 0}, d.extent};
    a.CmdSetViewport(d.cmd, 0, 1, &vp);
    a.CmdSetScissor(d.cmd, 0, 1, &sc);
    d.inMainPass = true;
    return true;
}

void VulkanContext::EndMainPass() {
    Impl& d = *m_impl;
    if (!d.inMainPass) return;
    vk::GetApi().CmdEndRenderPass(d.cmd);
    d.inMainPass = false;
}

bool VulkanContext::EndFrame() {
    Impl& d = *m_impl;
    if (!d.active || !d.inFrame) return false;
    vk::Api& a = vk::GetApi();
    if (d.inMainPass) EndMainPass();
    const uint64_t frameIndex = d.frameCounter++;
    const int every = d.captureEvery < 1 ? 1 : d.captureEvery;
    bool wantCapture = false;
    if (d.captureEnabled && frameIndex >= static_cast<uint64_t>(d.captureStart) &&
        ((frameIndex - static_cast<uint64_t>(d.captureStart)) % static_cast<uint64_t>(every)) == 0 &&
        d.swapchainSupportsTransferSrc && d.imageIndex < d.images.size()) {
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(d.extent.width) * d.extent.height * 4;
        if (d.EnsureReadbackBuffer(bytes)) {
            wantCapture = true;
            VkImageMemoryBarrier toSrc{};
            toSrc.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            toSrc.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            toSrc.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            toSrc.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toSrc.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toSrc.image = d.images[d.imageIndex];
            toSrc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            toSrc.subresourceRange.levelCount = 1;
            toSrc.subresourceRange.layerCount = 1;
            toSrc.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
            toSrc.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            a.CmdPipelineBarrier(d.cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                 &toSrc);
            VkBufferImageCopy region{};
            region.bufferOffset = 0;
            region.bufferRowLength = 0;
            region.bufferImageHeight = 0;
            region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.mipLevel = 0;
            region.imageSubresource.baseArrayLayer = 0;
            region.imageSubresource.layerCount = 1;
            region.imageOffset = {0, 0, 0};
            region.imageExtent = {d.extent.width, d.extent.height, 1};
            a.CmdCopyImageToBuffer(d.cmd, d.images[d.imageIndex],
                                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d.readbackBuf, 1, &region);
            VkImageMemoryBarrier toPresent{};
            toPresent.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            toPresent.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            toPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            toPresent.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toPresent.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toPresent.image = d.images[d.imageIndex];
            toPresent.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            toPresent.subresourceRange.levelCount = 1;
            toPresent.subresourceRange.layerCount = 1;
            toPresent.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            toPresent.dstAccessMask = 0;
            a.CmdPipelineBarrier(d.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                 &toPresent);
        }
    }
    if (a.EndCommandBuffer(d.cmd) != VK_SUCCESS) {
        // Still submit: the recorded commands normally remain valid, and bailing out here would
        // leave the acquired image + imageAvailable semaphore dangling.
        GE_WARN("vulkan", ErrorCode::Unknown, "vkEndCommandBuffer failed; submitting anyway");
    }
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &d.imageAvailable;
    si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &d.cmd;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &d.renderFinished;
    VkResult r = a.QueueSubmit(d.queue, 1, &si, d.inFlightFence);
    if (r != VK_SUCCESS) {
        GE_WARNF("vulkan", ErrorCode::Unknown, "vkQueueSubmit failed: %s", ResultName(r));
        d.inFrame = false;
        d.RecoverFromFailedFrame();
        return false;
    }
    d.frameSubmitted = true;
    VkPresentInfoKHR pi{};
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &d.renderFinished;
    pi.swapchainCount = 1;
    pi.pSwapchains = &d.swapchain;
    pi.pImageIndices = &d.imageIndex;
    r = a.QueuePresentKHR(d.queue, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) d.swapchainDirty = true;
    d.inFrame = false;
    if (wantCapture && d.readbackMapped != nullptr) {
        a.WaitForFences(d.device, 1, &d.inFlightFence, VK_TRUE, UINT64_MAX);
        const uint32_t w = d.extent.width;
        const uint32_t h = d.extent.height;
        const unsigned char* src = static_cast<const unsigned char*>(d.readbackMapped);
        std::vector<unsigned char> rgba(static_cast<size_t>(w) * h * 4);
        const bool bgra = d.colorFormat == VK_FORMAT_B8G8R8A8_UNORM ||
                          d.colorFormat == VK_FORMAT_B8G8R8A8_SRGB;
        for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
            const unsigned char c0 = src[i * 4 + 0];
            const unsigned char c1 = src[i * 4 + 1];
            const unsigned char c2 = src[i * 4 + 2];
            const unsigned char c3 = src[i * 4 + 3];
            rgba[i * 4 + 0] = bgra ? c2 : c0;
            rgba[i * 4 + 1] = c1;
            rgba[i * 4 + 2] = bgra ? c0 : c2;
            rgba[i * 4 + 3] = c3;
        }
        char name[64];
        std::snprintf(name, sizeof(name), "frame_%05llu.png",
                      static_cast<unsigned long long>(frameIndex));
        const std::string path = fs::JoinPath(d.captureDir, name);
        if (!WritePngRGBA(path, static_cast<int>(w), static_cast<int>(h), rgba.data(), false)) {
            GE_WARNF("vulkan", ErrorCode::Unknown, "Failed to write capture frame '%s'", path.c_str());
        }
    }
    return r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
}

void VulkanContext::SetCapture(bool enabled, const std::string& dir, int everyFrames,
                               int startFrame) {
    Impl& d = *m_impl;
    d.captureEnabled = enabled && !dir.empty();
    d.captureDir = dir;
    d.captureEvery = everyFrames < 1 ? 1 : everyFrames;
    d.captureStart = startFrame < 0 ? 0 : startFrame;
    d.frameCounter = 0;
    if (d.captureEnabled) {
        fs::CreateDirectories(d.captureDir);
        GE_INFOF("vulkan", ErrorCode::Ok,
                 "Vulkan frame capture enabled -> %s (every=%d start=%d, transferSrc=%d)",
                 d.captureDir.c_str(), d.captureEvery, d.captureStart,
                 d.swapchainSupportsTransferSrc ? 1 : 0);
    }
}

void VulkanContext::SetTextureHooks(TexRegisterFn reg, TexUnregisterFn unreg) {
    m_impl->texReg = reg;
    m_impl->texUnreg = unreg;
}

unsigned long long VulkanContext::RegisterTexture(void* imageView, void* sampler,
                                                  int imageLayout) const {
    if (m_impl->texReg == nullptr) return 0;
    return m_impl->texReg(imageView, sampler, imageLayout);
}

void VulkanContext::UnregisterTexture(unsigned long long handle) const {
    if (handle != 0 && m_impl->texUnreg != nullptr) m_impl->texUnreg(handle);
}

// ---- typed helpers ------------------------------------------------------------------------

VkInstance VulkanContext::GetInstance() const { return m_impl->instance; }
VkPhysicalDevice VulkanContext::GetPhysicalDevice() const { return m_impl->physical; }
VkDevice VulkanContext::GetDevice() const { return m_impl->device; }
VkQueue VulkanContext::GetQueue() const { return m_impl->queue; }
VkRenderPass VulkanContext::GetRenderPass() const { return m_impl->renderPass; }
VkFormat VulkanContext::GetColorFormat() const { return m_impl->colorFormat; }
uint32_t VulkanContext::GetQueueFamily() const { return m_impl->queueFamily; }
uint32_t VulkanContext::GetApiVersion() const { return m_impl->apiVersion; }
uint32_t VulkanContext::GetMinImageCount() const {
    return std::max<uint32_t>(2u, static_cast<uint32_t>(m_impl->images.size()));
}
uint32_t VulkanContext::GetSwapchainImageCount() const {
    return static_cast<uint32_t>(m_impl->images.size());
}
VkCommandBuffer VulkanContext::GetCommandBuffer() const { return m_impl->cmd; }
const VkPhysicalDeviceMemoryProperties& VulkanContext::MemoryProperties() const {
    return m_impl->memProps;
}

uint32_t VulkanContext::FindMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
    return m_impl->FindMemoryType(typeBits, props);
}

bool VulkanContext::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                 VkMemoryPropertyFlags props, VkBuffer& outBuf,
                                 VkDeviceMemory& outMem) const {
    Impl& d = *m_impl;
    vk::Api& a = vk::GetApi();
    outBuf = VK_NULL_HANDLE;
    outMem = VK_NULL_HANDLE;
    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = size;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (a.CreateBuffer(d.device, &bci, nullptr, &outBuf) != VK_SUCCESS) return false;
    VkMemoryRequirements req{};
    a.GetBufferMemoryRequirements(d.device, outBuf, &req);
    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = d.FindMemoryType(req.memoryTypeBits, props);
    if (a.AllocateMemory(d.device, &mai, nullptr, &outMem) != VK_SUCCESS) {
        a.DestroyBuffer(d.device, outBuf, nullptr);
        outBuf = VK_NULL_HANDLE;
        return false;
    }
    a.BindBufferMemory(d.device, outBuf, outMem, 0);
    return true;
}

bool VulkanContext::CreateMappedBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                       VkBuffer& outBuf, VkDeviceMemory& outMem,
                                       void** outMapped) const {
    if (!CreateBuffer(size, usage, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      outBuf, outMem)) {
        return false;
    }
    void* mapped = nullptr;
    if (vk::GetApi().MapMemory(m_impl->device, outMem, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) {
        DestroyBuffer(outBuf, outMem);
        outBuf = VK_NULL_HANDLE;
        outMem = VK_NULL_HANDLE;
        return false;
    }
    if (outMapped) *outMapped = mapped;
    return true;
}

void VulkanContext::DestroyBuffer(VkBuffer buf, VkDeviceMemory mem) const {
    vk::Api& a = vk::GetApi();
    if (buf != VK_NULL_HANDLE && m_impl->device != VK_NULL_HANDLE) {
        a.DestroyBuffer(m_impl->device, buf, nullptr);
    }
    if (mem != VK_NULL_HANDLE && m_impl->device != VK_NULL_HANDLE) {
        a.FreeMemory(m_impl->device, mem, nullptr);
    }
}

bool VulkanContext::CreateImage2D(uint32_t width, uint32_t height, VkFormat format,
                                  VkImageUsageFlags usage, VkImage& outImage,
                                  VkDeviceMemory& outMem) const {
    Impl& d = *m_impl;
    vk::Api& a = vk::GetApi();
    outImage = VK_NULL_HANDLE;
    outMem = VK_NULL_HANDLE;
    if (width == 0 || height == 0) return false;
    VkImageCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = format;
    ici.extent = {width, height, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (a.CreateImage(d.device, &ici, nullptr, &outImage) != VK_SUCCESS) return false;
    VkMemoryRequirements req{};
    a.GetImageMemoryRequirements(d.device, outImage, &req);
    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = d.FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (a.AllocateMemory(d.device, &mai, nullptr, &outMem) != VK_SUCCESS) {
        a.DestroyImage(d.device, outImage, nullptr);
        outImage = VK_NULL_HANDLE;
        return false;
    }
    a.BindImageMemory(d.device, outImage, outMem, 0);
    return true;
}

void VulkanContext::DestroyImage(VkImage image, VkDeviceMemory mem) const {
    vk::Api& a = vk::GetApi();
    if (image != VK_NULL_HANDLE && m_impl->device != VK_NULL_HANDLE) {
        a.DestroyImage(m_impl->device, image, nullptr);
    }
    if (mem != VK_NULL_HANDLE && m_impl->device != VK_NULL_HANDLE) {
        a.FreeMemory(m_impl->device, mem, nullptr);
    }
}

VkSampler VulkanContext::CreateSampler(VkFilter filter, VkSamplerAddressMode addressMode) const {
    VkSamplerCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    ci.magFilter = filter;
    ci.minFilter = filter;
    ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = addressMode;
    ci.addressModeV = addressMode;
    ci.addressModeW = addressMode;
    ci.minLod = 0.0f;
    ci.maxLod = 0.0f;
    VkSampler sampler = VK_NULL_HANDLE;
    if (vk::GetApi().CreateSampler(m_impl->device, &ci, nullptr, &sampler) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return sampler;
}

VkShaderModule VulkanContext::CreateShaderModule(const unsigned int* words,
                                                 unsigned int wordCount) const {
    VkShaderModuleCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = static_cast<size_t>(wordCount) * sizeof(unsigned int);
    ci.pCode = words;
    VkShaderModule module = VK_NULL_HANDLE;
    if (vk::GetApi().CreateShaderModule(m_impl->device, &ci, nullptr, &module) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return module;
}

VkCommandBuffer VulkanContext::BeginSingleTime() const {
    Impl& d = *m_impl;
    vk::Api& a = vk::GetApi();
    if (!d.active || d.singlePool == VK_NULL_HANDLE) return VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = d.singlePool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    if (a.AllocateCommandBuffers(d.device, &ai, &cb) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (a.BeginCommandBuffer(cb, &bi) != VK_SUCCESS) {
        a.FreeCommandBuffers(d.device, d.singlePool, 1, &cb);
        return VK_NULL_HANDLE;
    }
    return cb;
}

void VulkanContext::EndSingleTime(VkCommandBuffer cb) const {
    Impl& d = *m_impl;
    if (cb == VK_NULL_HANDLE) return;
    vk::Api& a = vk::GetApi();
    a.EndCommandBuffer(cb);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    a.ResetFences(d.device, 1, &d.singleFence);
    a.QueueSubmit(d.queue, 1, &si, d.singleFence);
    a.WaitForFences(d.device, 1, &d.singleFence, VK_TRUE, UINT64_MAX);
    a.FreeCommandBuffers(d.device, d.singlePool, 1, &cb);
}

void VulkanContext::TransitionImage(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect,
                                    VkImageLayout oldLayout, VkImageLayout newLayout) const {
    VkImageMemoryBarrier b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.oldLayout = oldLayout;
    b.newLayout = newLayout;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange.aspectMask = aspect;
    b.subresourceRange.baseMipLevel = 0;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.baseArrayLayer = 0;
    b.subresourceRange.layerCount = 1;
    b.srcAccessMask = AccessForLayout(oldLayout);
    b.dstAccessMask = AccessForLayout(newLayout);
    vk::GetApi().CmdPipelineBarrier(cmd, StageForLayout(oldLayout), StageForLayout(newLayout), 0,
                                   0, nullptr, 0, nullptr, 1, &b);
}

bool VulkanContext::UploadTextureImage(VkImage image, uint32_t width, uint32_t height,
                                       const void* pixels, VkImageLayout currentLayout) const {
    Impl& d = *m_impl;
    if (image == VK_NULL_HANDLE || pixels == nullptr || width == 0 || height == 0) return false;
    vk::Api& a = vk::GetApi();
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(width) * height * 4;
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMem = VK_NULL_HANDLE;
    void* mapped = nullptr;
    if (!CreateMappedBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging, stagingMem, &mapped)) {
        return false;
    }
    std::memcpy(mapped, pixels, static_cast<size_t>(bytes));
    VkCommandBuffer cb = BeginSingleTime();
    if (cb == VK_NULL_HANDLE) {
        DestroyBuffer(staging, stagingMem);
        return false;
    }
    TransitionImage(cb, image, VK_IMAGE_ASPECT_COLOR_BIT, currentLayout,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {width, height, 1};
    a.CmdCopyBufferToImage(cb, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    TransitionImage(cb, image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    EndSingleTime(cb);
    DestroyBuffer(staging, stagingMem);
    (void)d;
    return true;
}

PFN_vkVoidFunction VulkanContext::ResolveFunctionThunk(const char* name, void* userData) {
    VkInstance instance = static_cast<VkInstance>(userData);
    vk::Api& a = vk::GetApi();
    if (a.GetInstanceProcAddr == nullptr) return nullptr;
    return a.GetInstanceProcAddr(instance, name);
}

} // namespace ge

#else // !GE_HAVE_VULKAN

namespace ge {

struct VulkanContext::Impl {};
VulkanContext::VulkanContext() : m_impl(std::make_unique<Impl>()) {}
VulkanContext::~VulkanContext() = default;
VulkanContext& VulkanContext::Get() {
    static VulkanContext ctx;
    return ctx;
}
const char* VulkanContext::BackendName() const { return "Vulkan"; }
bool VulkanContext::Initialize(void* sdlWindow, int width, int height, bool vsync,
                               std::string* outError) {
    (void)sdlWindow; (void)width; (void)height; (void)vsync;
    if (outError) *outError = "built without Vulkan headers";
    return false;
}
void VulkanContext::Shutdown() {}
bool VulkanContext::IsActive() const { return false; }
bool VulkanContext::IsInFrame() const { return false; }
bool VulkanContext::IsInMainPass() const { return false; }
int VulkanContext::Width() const { return 0; }
int VulkanContext::Height() const { return 0; }
void VulkanContext::SetVsync(bool) {}
bool VulkanContext::BeginFrame(const float[4], int, int) { return false; }
void VulkanContext::SetCapture(bool, const std::string&, int, int) {}
void VulkanContext::SetFrameClearColor(const float[4]) {}
bool VulkanContext::BeginMainPass() { return false; }
void VulkanContext::EndMainPass() {}
bool VulkanContext::EndFrame() { return false; }
void VulkanContext::SetTextureHooks(TexRegisterFn, TexUnregisterFn) {}
unsigned long long VulkanContext::RegisterTexture(void*, void*, int) const { return 0; }
void VulkanContext::UnregisterTexture(unsigned long long) const {}

} // namespace ge

#endif // GE_HAVE_VULKAN