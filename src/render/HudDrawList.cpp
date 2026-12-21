#include "render/HudDrawList.h"

namespace ge {

HudDrawList& HudDrawList::Get() {
    static HudDrawList instance;
    return instance;
}

void HudDrawList::DrawText(const std::string& text, float x, float y, float size, const Vec4& color) {
    if (text.empty() || m_texts.size() + m_rects.size() >= kMaxCommands) return;
    HudTextCmd cmd;
    cmd.text = text;
    cmd.x = x;
    cmd.y = y;
    cmd.size = size > 0.0f ? size : 24.0f;
    cmd.color = color;
    m_texts.push_back(std::move(cmd));
}

void HudDrawList::DrawRect(float x, float y, float w, float h, const Vec4& color) {
    if (CommandCount() >= kMaxCommands) return;
    HudRectCmd cmd;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.color = color;
    m_rects.push_back(cmd);
}

void HudDrawList::DrawLine(float x1, float y1, float x2, float y2, float thickness,
                           const Vec4& color) {
    if (CommandCount() >= kMaxCommands) return;
    if (!(thickness > 0.0f)) return; // rejects 0, negative and NaN
    HudLineCmd cmd;
    cmd.x1 = x1;
    cmd.y1 = y1;
    cmd.x2 = x2;
    cmd.y2 = y2;
    cmd.thickness = thickness;
    cmd.color = color;
    m_lines.push_back(cmd);
}

void HudDrawList::Clear() {
    m_texts.clear();
    m_rects.clear();
    m_lines.clear();
}

} // namespace ge