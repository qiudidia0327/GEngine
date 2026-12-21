#pragma once

#include "math/Math.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ge {

struct HudTextCmd {
    std::string text;
    float x = 0.0f;
    float y = 0.0f;
    float size = 24.0f; // glyph cell height in pixels
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

struct HudRectCmd {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

struct HudLineCmd {
    float x1 = 0.0f;
    float y1 = 0.0f;
    float x2 = 0.0f;
    float y2 = 0.0f;
    float thickness = 2.0f;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

// Per-frame immediate-mode HUD command queue (screen space, pixels, origin top-left, y down).
// Scripts enqueue through ge.draw_text / ge.draw_rect; the runtime renderer consumes and
// clears the list every frame so a script that stops drawing never leaves stale HUD elements.
class HudDrawList {
public:
    static HudDrawList& Get();

    void DrawText(const std::string& text, float x, float y, float size, const Vec4& color);
    void DrawRect(float x, float y, float w, float h, const Vec4& color);
    // Rotated thick line segment (crosshairs, hit markers, reticles, neon strokes).
    void DrawLine(float x1, float y1, float x2, float y2, float thickness, const Vec4& color);

    // Last runtime viewport size (updated by SceneModule::OnRender; 0 before the first frame).
    void SetViewportSize(int w, int h) {
        m_viewportW = w;
        m_viewportH = h;
    }
    int ViewportWidth() const { return m_viewportW; }
    int ViewportHeight() const { return m_viewportH; }

    const std::vector<HudTextCmd>& Texts() const { return m_texts; }
    const std::vector<HudRectCmd>& Rects() const { return m_rects; }
    const std::vector<HudLineCmd>& Lines() const { return m_lines; }
    void Clear();
    size_t CommandCount() const { return m_texts.size() + m_rects.size() + m_lines.size(); }

private:
    static constexpr size_t kMaxCommands = 4096; // guard against runaway scripts
    std::vector<HudTextCmd> m_texts;
    std::vector<HudRectCmd> m_rects;
    std::vector<HudLineCmd> m_lines;
    int m_viewportW = 0;
    int m_viewportH = 0;
};

} // namespace ge