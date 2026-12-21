#pragma once

#include "render/Renderer.h"

#include <string>

namespace ge {

// Minimal OpenGL 3.3 renderer used by the editor window.
// Stage 1: clear + swap; later stages add 2D/3D passes and ImGui draw data.
class GLRenderer : public IRenderer {
public:
    bool Init(Window* window) override;
    void Shutdown() override;
    void BeginFrame(int fbWidth, int fbHeight) override;
    void SetClearColor(float r, float g, float b, float a) override;
    void Clear() override;
    void EndFrame() override;
    const char* Name() const override { return "GLRenderer"; }
    void SetFrameCapture(bool enabled, const std::string& dir, int everyFrames,
                         int startFrame) override;

private:
    Window* m_window = nullptr;
    float m_clear[4] = {0.05f, 0.06f, 0.08f, 1.0f};
    int m_width = 0;
    int m_height = 0;
    // Frame capture (offscreen verification)
    bool m_captureEnabled = false;
    std::string m_captureDir;
    int m_captureEvery = 1;
    int m_captureStart = 0;
    int m_captureFrame = 0;
};

} // namespace ge
