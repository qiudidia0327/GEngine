#include "render/VulkanRenderer.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "render/VulkanContext.h"

namespace ge {

VulkanRenderer::~VulkanRenderer() { Shutdown(); }

bool VulkanRenderer::Init(Window* window) {
    if (window == nullptr || !window->HasVulkan()) {
        GE_ERROR("renderer", ErrorCode::WindowInitFailed, "VulkanRenderer requires a Vulkan window");
        return false;
    }
    std::string err;
    if (!VulkanContext::Get().Initialize(window->NativeHandle(), window->Width(), window->Height(),
                                         true, &err)) {
        GE_WARNF("renderer", ErrorCode::GLContextFailed, "Vulkan initialization failed: %s", err.c_str());
        return false;
    }
    m_window = window;
    m_initialized = true;
    GE_INFO("renderer", ErrorCode::Ok, "Vulkan renderer initialized (swapchain presentation, GL fallback available)");
    return true;
}

void VulkanRenderer::Shutdown() {
    if (m_initialized) {
        VulkanContext::Get().Shutdown();
        m_initialized = false;
    }
    m_window = nullptr;
    m_frameBegun = false;
}

void VulkanRenderer::BeginFrame(int fbWidth, int fbHeight) {
    m_frameBegun = false;
    if (!m_initialized || m_window == nullptr) return;
    // fbWidth/fbHeight come from Application (window drawable size); trust the window itself when
    // the supplied values are zero.
    int w = fbWidth > 0 ? fbWidth : m_window->Width();
    int h = fbHeight > 0 ? fbHeight : m_window->Height();
    m_frameBegun = VulkanContext::Get().BeginFrame(m_clear, w, h);
}

void VulkanRenderer::SetClearColor(float r, float g, float b, float a) {
    m_clear[0] = r;
    m_clear[1] = g;
    m_clear[2] = b;
    m_clear[3] = a;
}

void VulkanRenderer::Clear() {
    if (!m_frameBegun) return;
    // Actually clearing happens when the main render pass begins (VulkanContext::BeginMainPass).
    // Do NOT open the pass here: the runtime's 3D renderer must record its shadow-map pass
    // before the main pass starts.
}

void VulkanRenderer::SetFrameCapture(bool enabled, const std::string& dir, int everyFrames,
                                     int startFrame) {
    VulkanContext::Get().SetCapture(enabled, dir, everyFrames, startFrame);
}

void VulkanRenderer::EndFrame() {
    if (!m_frameBegun) return;
    m_frameBegun = false;
    VulkanContext& ctx = VulkanContext::Get();
    if (ctx.IsInMainPass()) ctx.EndMainPass();
    ctx.EndFrame();
}

} // namespace ge