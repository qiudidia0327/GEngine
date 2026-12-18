#pragma once

#include "render/Renderer.h"

namespace ge {

// No-op renderer used in headless/agent mode: never touches OpenGL or a window.
class NullRenderer : public IRenderer {
public:
    bool Init(Window* window) override {
        (void)window;
        return true;
    }
    void Shutdown() override {}
    void BeginFrame(int fbWidth, int fbHeight) override {
        m_width = fbWidth;
        m_height = fbHeight;
        ++m_frames;
    }
    void SetClearColor(float r, float g, float b, float a) override {
        m_clear[0] = r; m_clear[1] = g; m_clear[2] = b; m_clear[3] = a;
    }
    void Clear() override { ++m_clears; }
    void EndFrame() override {}
    const char* Name() const override { return "NullRenderer"; }
    bool IsNull() const override { return true; }

    uint64_t FrameCount() const { return m_frames; }
    uint64_t ClearCount() const { return m_clears; }
    int Width() const { return m_width; }
    int Height() const { return m_height; }
    float ClearColor(int i) const { return m_clear[i & 3]; }

private:
    int m_width = 0;
    int m_height = 0;
    uint64_t m_frames = 0;
    uint64_t m_clears = 0;
    float m_clear[4] = {0.1f, 0.12f, 0.15f, 1.0f};
};

} // namespace ge
