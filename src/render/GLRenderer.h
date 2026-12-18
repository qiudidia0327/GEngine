#pragma once

#include "render/Renderer.h"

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

private:
    Window* m_window = nullptr;
    float m_clear[4] = {0.05f, 0.06f, 0.08f, 1.0f};
    int m_width = 0;
    int m_height = 0;
};

} // namespace ge
