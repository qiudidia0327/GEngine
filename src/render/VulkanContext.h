#pragma once

// Process-wide Vulkan device + swapchain context (Vulkan 1.0/1.1 core, dynamically loaded).
// Owned by VulkanRenderer (IRenderer): BeginFrame acquires the next swapchain image and opens a
// command buffer, BeginMainPass/EndMainPass bracket the main render pass, EndFrame submits and
// presents. SceneRenderer / SpriteBatchRenderer / the ImGui Vulkan backend all record into the
// active command buffer; the editor 3D viewport renders into its own offscreen images.
// Without Vulkan headers (GE_HAVE_VULKAN == 0) this class compiles to inert stubs.

#include <memory>
#include <string>

#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
#include "render/VulkanLoader.h" // VK_NO_PROTOTYPES + <vulkan/vulkan.h>
#endif

namespace ge {

class VulkanContext {
public:
    static VulkanContext& Get();

    VulkanContext();
    ~VulkanContext();
    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    // Creates instance/device/swapchain for the given SDL_Window*. Returns false (and fills
    // outError) when Vulkan is unavailable or initialization fails; the GL fallback then applies.
    bool Initialize(void* sdlWindow, int width, int height, bool vsync, std::string* outError);
    void Shutdown();

    bool IsActive() const;
    bool IsInFrame() const;
    bool IsInMainPass() const;
    int Width() const;
    int Height() const;
    void SetVsync(bool enabled);

    // ---- swapchain frame lifecycle ----
    // windowWidth/Height are the current framebuffer (drawable) size; a mismatch with the
    // swapchain extent triggers a swapchain rebuild before acquiring the next image.
    bool BeginFrame(const float clearColor[4], int windowWidth, int windowHeight);
    // Overrides the clear color used when the main render pass opens (call before BeginMainPass).
    void SetFrameClearColor(const float rgba[4]);
    bool BeginMainPass();
    void EndMainPass();
    bool EndFrame();

    // Offline frame capture (--offscreen --capture-dir): after presenting, every `everyFrames`-th
    // frame starting at `startFrame` is copied from the swapchain image into a host-visible
    // buffer and written as <dir>/frame_NNNNN.png. Independent of the desktop (hidden window).
    void SetCapture(bool enabled, const std::string& dir, int everyFrames, int startFrame);

    // ImGui texture hooks (installed by EditorShell so ge_scene can register preview textures
    // without linking Dear ImGui). RegisterTexture returns an opaque handle (VkDescriptorSet).
    using TexRegisterFn = unsigned long long (*)(void* imageView, void* sampler, int imageLayout);
    using TexUnregisterFn = void (*)(unsigned long long descriptorSet);
    void SetTextureHooks(TexRegisterFn reg, TexUnregisterFn unreg);
    unsigned long long RegisterTexture(void* imageView, void* sampler, int imageLayout) const;
    void UnregisterTexture(unsigned long long handle) const;

    // The renderer name reported for logs/UI.
    const char* BackendName() const;

#if defined(GE_HAVE_VULKAN) && GE_HAVE_VULKAN
    VkInstance GetInstance() const;
    VkPhysicalDevice GetPhysicalDevice() const;
    VkDevice GetDevice() const;
    VkQueue GetQueue() const;
    VkRenderPass GetRenderPass() const;
    VkFormat GetColorFormat() const;
    uint32_t GetQueueFamily() const;
    uint32_t GetApiVersion() const;
    uint32_t GetMinImageCount() const;
    uint32_t GetSwapchainImageCount() const;
    VkCommandBuffer GetCommandBuffer() const;
    const VkPhysicalDeviceMemoryProperties& MemoryProperties() const;

    uint32_t FindMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const;

    // Device-local (preferred) or host-visible buffer with its backing memory.
    bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props,
                      VkBuffer& outBuf, VkDeviceMemory& outMem) const;
    // Host-visible + coherent buffer that stays mapped (outMapped is valid until DestroyBuffer).
    bool CreateMappedBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& outBuf,
                            VkDeviceMemory& outMem, void** outMapped) const;
    void DestroyBuffer(VkBuffer buf, VkDeviceMemory mem) const;

    // 2D image + dedicated allocation (tiling optimal, device local).
    bool CreateImage2D(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage,
                       VkImage& outImage, VkDeviceMemory& outMem) const;
    void DestroyImage(VkImage image, VkDeviceMemory mem) const;

    VkSampler CreateSampler(VkFilter filter, VkSamplerAddressMode addressMode) const;
    VkShaderModule CreateShaderModule(const unsigned int* words, unsigned int wordCount) const;

    // One-shot command buffer helpers for uploads / synchronous offscreen rendering.
    VkCommandBuffer BeginSingleTime() const;
    void EndSingleTime(VkCommandBuffer cmd) const; // ends, submits on the graphics queue, waits
    void TransitionImage(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect,
                         VkImageLayout oldLayout, VkImageLayout newLayout) const;

    // Uploads RGBA8 pixels into a freshly created (or existing same-size) sampled image.
    bool UploadTextureImage(VkImage image, uint32_t width, uint32_t height, const void* pixels,
                            VkImageLayout currentLayout) const;

    // vkGetInstanceProcAddr wrapper (used by ImGui_ImplVulkan_LoadFunctions; userData is VkInstance).
    static PFN_vkVoidFunction ResolveFunctionThunk(const char* name, void* userData);
#endif

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ge