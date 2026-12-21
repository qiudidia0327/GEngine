#pragma once

#include "render/Renderer.h"

namespace ge {

// IRenderer implementation backed by VulkanContext. BeginFrame acquires the next swapchain image
// and opens the frame command buffer; Clear() remembers the clear color; EndFrame() closes the
// main render pass (if still open) and submits + presents. Modules record 3D/2D/UI draws between
// BeginMainPass/EndMainPass on VulkanContext::Get().
class VulkanRenderer : public IRenderer {
public:
    VulkanRenderer() = default;
    ~VulkanRenderer() override;

    bool Init(Window* window) override;
    void Shutdown() override;
    void BeginFrame(int fbWidth, int fbHeight) override;
    void SetClearColor(float r, float g, float b, float a) override;
    void Clear() override;
    void EndFrame() override;
    const char* Name() const override { return "Vulkan"; }
    bool IsNull() const override { return false; }
    void SetFrameCapture(bool enabled, const std::string& dir, int everyFrames,
                         int startFrame) override;

private:
    Window* m_window = nullptr;
    float m_clear[4] = {0.045f, 0.055f, 0.075f, 1.0f};
    bool m_frameBegun = false;
    bool m_initialized = false;
};

} // namespace ge