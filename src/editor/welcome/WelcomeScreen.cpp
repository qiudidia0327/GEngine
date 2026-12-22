#include "editor/welcome/WelcomeScreen.h"

#include "core/ErrorCode.h"
#include "core/Version.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "editor/welcome/DeveloperAccount.h"
#include "log/Logger.h"
#include "platform/Desktop.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/ProjectTemplate.h"

#include "nlohmann/json.hpp"
#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

namespace ge::editor {

std::string RecentProjectsSettingsPath() {
    return fs::JoinPath(paths::EngineRoot(), "user_settings.json");
}

std::vector<std::string> LoadRecentProjectsFromFile(const std::string& settingsPath) {
    std::vector<std::string> out;
    std::string text;
    if (!fs::ReadTextFile(settingsPath, text)) return out;
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return out;
    if (doc.contains("recent_projects") && doc["recent_projects"].is_array()) {
        for (const auto& value : doc["recent_projects"]) {
            if (!value.is_string()) continue;
            const std::string normalized = fs::Normalize(value.get<std::string>());
            if (!normalized.empty()) out.push_back(normalized);
        }
    }
    return out;
}

bool AddRecentProjectToFile(const std::string& settingsPath, const std::string& projectDir,
                            size_t maxCount) {
    if (projectDir.empty() || maxCount == 0) return false;
    const std::string normalized = fs::Normalize(fs::Absolute(projectDir));
    if (normalized.empty()) return false;
    nlohmann::json doc = nlohmann::json::object();
    std::string text;
    if (fs::ReadTextFile(settingsPath, text)) {
        const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) doc = parsed;
    }
    std::vector<std::string> recent;
    recent.push_back(normalized);
    if (doc.contains("recent_projects") && doc["recent_projects"].is_array()) {
        for (const auto& value : doc["recent_projects"]) {
            if (!value.is_string()) continue;
            const std::string existing = fs::Normalize(fs::Absolute(value.get<std::string>()));
            if (existing.empty() || existing == normalized) continue;
            if (std::find(recent.begin(), recent.end(), existing) != recent.end()) continue;
            recent.push_back(existing);
            if (recent.size() >= maxCount) break;
        }
    }
    doc["recent_projects"] = recent;
    fs::CreateParentDirectories(settingsPath);
    return fs::WriteTextFile(settingsPath, doc.dump(2) + "\n");
}

std::vector<std::string> LoadRecentProjects() {
    return LoadRecentProjectsFromFile(RecentProjectsSettingsPath());
}

void RememberRecentProject(const std::string& projectDir) {
    AddRecentProjectToFile(RecentProjectsSettingsPath(), projectDir, 8);
}

// ---- developer account / VeeStudio developer pass ----------------------------------------
// The account record lives in developer_profile.json under the engine root and is published to
// the shared VeeStudio directory so the official website recognizes the same login.
std::string DeveloperProfilePath() {
    return fs::JoinPath(paths::EngineRoot(), "developer_profile.json");
}

int RoleIndexFromName(const std::string& role) {
    static const char* kRolesZh[] = {"独立开发者", "学生 / 爱好者", "游戏工作室",
                                     "美术 / 音乐创作者", "其他"};
    static const char* kRolesEn[] = {"Indie Developer", "Student / Hobbyist", "Game Studio",
                                     "Art / Music Creator", "Other"};
    for (int i = 0; i < 5; ++i) {
        if (role == kRolesZh[i] || role == kRolesEn[i]) return i;
    }
    return 0;
}

DeveloperProfile LoadDeveloperProfile() {
    DeveloperProfile out;
    std::string text;
    if (!fs::ReadTextFile(DeveloperProfilePath(), text)) return out;
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return out;
    out.name = doc.value("name", std::string());
    out.email = doc.value("email", std::string());
    out.role = doc.value("role", std::string());
    out.project = doc.value("project", std::string());
    out.pass = doc.value("pass", std::string());
    out.registeredAt = doc.value("registeredAt", std::string());
    out.synced = doc.value("synced", false);
    if (doc.contains("roleIndex") && doc["roleIndex"].is_number_integer()) {
        out.roleIndex = std::clamp(doc["roleIndex"].get<int>(), 0, 4);
    } else {
        out.roleIndex = RoleIndexFromName(out.role);
    }
    out.registered = !out.name.empty() && !out.pass.empty();
    return out;
}

bool SaveDeveloperProfile(const DeveloperProfile& p) {
    nlohmann::json doc = nlohmann::json::object();
    doc["name"] = p.name;
    doc["email"] = p.email;
    doc["role"] = p.role;
    doc["roleIndex"] = p.roleIndex;
    doc["project"] = p.project;
    doc["pass"] = p.pass;
    doc["registeredAt"] = p.registeredAt;
    doc["synced"] = p.synced;
    doc["product"] = std::string("GEngine ") + kEngineVersion;
    fs::CreateParentDirectories(DeveloperProfilePath());
    return fs::WriteTextFile(DeveloperProfilePath(), doc.dump(2) + "\n");
}

namespace {

using namespace ge::editor::theme;

// Shorthand accessors for the GodotTheme palette (static members require the class scope).
ImVec4 AccentColor() { return GodotTheme::AccentColor(); }
ImVec4 AccentHover() { return GodotTheme::AccentHover(); }
ImVec4 AccentActive() { return GodotTheme::AccentActive(); }
ImVec4 PanelColor() { return GodotTheme::PanelColor(); }
ImVec4 PanelHeaderColor() { return GodotTheme::PanelHeaderColor(); }
ImVec4 TextColor() { return GodotTheme::TextColor(); }
ImVec4 TextDimColor() { return GodotTheme::TextDimColor(); }
ImVec4 BorderColor() { return GodotTheme::BorderColor(); }
ImVec4 SeparatorColor() { return GodotTheme::SeparatorColor(); }
ImVec4 WarnColor() { return GodotTheme::WarnColor(); }

ImU32 ToU32(const ImVec4& c, float alphaOverride = -1.0f) {
    auto ch = [](float v) -> unsigned {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<unsigned>(v * 255.0f + 0.5f);
    };
    const float a = alphaOverride >= 0.0f ? alphaOverride : c.w;
    return IM_COL32(ch(c.x), ch(c.y), ch(c.z), ch(a));
}

ImVec4 Lerp(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                  a.w + (b.w - a.w) * t);
}

// Vertical two-tone gradient with rounded corners. ImDrawList::AddRectFilledMultiColor has no
// rounding parameter, so the rounded caps are painted as solid rounded rects and only the straight
// middle band uses the multi-color primitive (never leaks square corners).
void AddRoundedGradientV(ImDrawList* dl, const ImVec2& a, const ImVec2& b, const ImVec4& top,
                         const ImVec4& bottom, float rounding) {
    const float h = b.y - a.y;
    if (h <= rounding * 2.0f + 1.0f) {
        dl->AddRectFilled(a, b, ToU32(Lerp(top, bottom, 0.5f)), rounding);
        return;
    }
    const ImVec2 innerMin(a.x, a.y + rounding);
    const ImVec2 innerMax(b.x, b.y - rounding);
    dl->AddRectFilled(a, ImVec2(b.x, a.y + rounding + 0.5f), ToU32(top), rounding,
                      ImDrawFlags_RoundCornersTop);
    dl->AddRectFilled(ImVec2(a.x, b.y - rounding - 0.5f), b, ToU32(bottom), rounding,
                      ImDrawFlags_RoundCornersBottom);
    dl->AddRectFilledMultiColor(innerMin, innerMax, ToU32(top), ToU32(top), ToU32(bottom),
                                ToU32(bottom));
}

// Soft radial glow: stacked translucent discs so the falloff fades towards the rim.
void DrawGlow(ImDrawList* dl, const ImVec2& center, float radius, int r, int g, int b, int alpha,
              int layers = 12) {
    const int perLayer = std::max(1, alpha / layers);
    for (int i = 0; i < layers; ++i) {
        const float t = 1.0f - static_cast<float>(i) / static_cast<float>(layers);
        const float rad = radius * (0.22f + 0.78f * t);
        dl->AddCircleFilled(center, rad, IM_COL32(r, g, b, perLayer), 48);
    }
}

// Section title with a small accent bar in front (replaces plain text headings).
void SectionTitle(ImDrawList* dl, const ImVec2& pos, const char* text, const ImVec4& color) {
    const float h = ImGui::GetTextLineHeight();
    dl->AddRectFilled(ImVec2(pos.x, pos.y + 2.0f), ImVec2(pos.x + 3.0f, pos.y + h - 2.0f),
                      ToU32(AccentColor(), 0.95f), 1.5f);
    dl->AddText(ImVec2(pos.x + 11.0f, pos.y), ToU32(color), text);
}

// Small chevron ">" drawn with two strokes (the default font has no arrow glyph).
void DrawChevron(ImDrawList* dl, const ImVec2& c, float size, ImU32 color, float thickness) {
    dl->AddLine(ImVec2(c.x - size * 0.35f, c.y - size), ImVec2(c.x + size * 0.35f, c.y), color, thickness);
    dl->AddLine(ImVec2(c.x + size * 0.35f, c.y), ImVec2(c.x - size * 0.35f, c.y + size), color, thickness);
}

size_t Utf8CharLength(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

// ---- typewriter reveal for the welcome tagline -------------------------------------------
// The tagline types out character by character with a short start delay; every character slides
// up and fades in, the caret stays solid while typing and blinks 2x/s once complete. The timeline
// uses steady_clock (wall time) so slow frames never skip the animation.
} // namespace

namespace {
bool g_openDeveloperModal = false;
} // namespace

void RequestOpenDeveloperRegistration() { g_openDeveloperModal = true; }

namespace {
struct TypewriterState {
    std::string full;
    std::chrono::steady_clock::time_point start{};
    bool started = false;
};
TypewriterState g_typewriter;

constexpr double kTypeStartDelay = 0.45; // seconds before the first character appears
constexpr double kTypeCharDelay = 0.115; // seconds per character at speed 1.0

WelcomeTypewriterSettings g_twSettingsCache;
bool g_twSettingsLoaded = false;

std::string PersonalizationSettingsPath() {
    return fs::JoinPath(paths::ProjectRoot(), "user_settings.json");
}
} // namespace

WelcomeTypewriterSettings GetWelcomeTypewriterSettings() {
    if (g_twSettingsLoaded) return g_twSettingsCache;
    WelcomeTypewriterSettings out;
    std::string text;
    if (fs::ReadTextFile(PersonalizationSettingsPath(), text)) {
        const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
        if (!doc.is_discarded() && doc.is_object()) {
            out.enabled = doc.value("welcome_typewriter", true);
            if (doc.contains("welcome_typewriter_speed") && doc["welcome_typewriter_speed"].is_number()) {
                out.speed = std::clamp(doc["welcome_typewriter_speed"].get<float>(), 0.5f, 2.5f);
            }
        }
    }
    g_twSettingsCache = out;
    g_twSettingsLoaded = true;
    return out;
}

void SetWelcomeTypewriterSettings(bool enabled, float speed) {
    const std::string path = PersonalizationSettingsPath();
    nlohmann::json doc = nlohmann::json::object();
    std::string text;
    if (fs::ReadTextFile(path, text)) {
        const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) doc = parsed;
    }
    doc["welcome_typewriter"] = enabled;
    doc["welcome_typewriter_speed"] = std::clamp(speed, 0.5f, 2.5f);
    fs::CreateParentDirectories(path);
    fs::WriteTextFile(path, doc.dump(2) + "\n");
    g_twSettingsCache.enabled = enabled;
    g_twSettingsCache.speed = std::clamp(speed, 0.5f, 2.5f);
    g_twSettingsLoaded = true;
    // Replay the effect immediately with the new settings.
    g_typewriter = TypewriterState{};
}

void ResetWelcomeTypewriter() { g_typewriter = TypewriterState{}; }

namespace {
// (re-opened anonymous namespace for the remaining welcome-screen helpers)

// Modern rounded action card (icon badge + title + wrapped description + chevron).
// iconKind: 0 = plus (new project), 1 = play (sample project).
bool ActionCard(const char* id, const char* title, const char* desc, bool primary,
                const ImVec2& size, float s, int iconKind = 0) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##card", size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float lift = hovered ? 3.0f * s : 0.0f;
    const ImVec2 a(p.x, p.y - lift);
    const ImVec2 b(p.x + size.x, p.y + size.y - lift);
    const float rounding = 14.0f * s;
    const ImVec4 ac = AccentColor();

    // Soft drop shadow (deeper when hovered).
    dl->AddRectFilled(ImVec2(a.x + 2.0f * s, a.y + 7.0f * s), ImVec2(b.x + 2.0f * s, b.y + 7.0f * s),
                      IM_COL32(0, 0, 0, hovered ? 96 : 64), rounding);
    if (primary) {
        // Two-tone accent gradient + gentle glow pulse.
        const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 2.4f);
        const ImVec4 topLeft = ImVec4(ac.x * 1.18f + 0.04f, ac.y * 1.18f + 0.05f, ac.z * 1.18f + 0.06f, 0.96f);
        const ImVec4 topRight = ImVec4(ac.x, ac.y, ac.z, 0.90f);
        const ImVec4 bottomRight = ImVec4(ac.x * 0.62f, ac.y * 0.66f, ac.z * 0.84f, 0.96f);
        const ImVec4 bottomLeft = ImVec4(ac.x * 0.86f, ac.y * 0.88f, ac.z * 0.96f, 0.94f);
        dl->AddRectFilled(a, b, ToU32(Lerp(topLeft, bottomRight, 0.5f)), rounding);
        AddRoundedGradientV(dl, a, b, Lerp(topLeft, topRight, 0.5f),
                            Lerp(bottomLeft, bottomRight, 0.5f), rounding);
        // Top gloss line.
        dl->AddLine(ImVec2(a.x + rounding, a.y + 1.0f * s), ImVec2(b.x - rounding, a.y + 1.0f * s),
                    IM_COL32(255, 255, 255, hovered ? 70 : 44), 1.2f * s);
        dl->AddRect(a, b, IM_COL32(255, 255, 255, hovered ? 64 : 30), rounding, 0, 1.0f * s);
        if (hovered) {
            dl->AddRect(ImVec2(a.x - 2.0f * s, a.y - 2.0f * s), ImVec2(b.x + 2.0f * s, b.y + 2.0f * s),
                        ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.20f + 0.14f * pulse)), rounding + 2.0f * s, 0,
                        1.5f * s);
        }
    } else {
        const ImVec4 fill = hovered ? Lerp(PanelColor(), PanelHeaderColor(), 0.65f) : PanelColor();
        dl->AddRectFilled(a, b, ToU32(fill), rounding);
        dl->AddRectFilled(a, ImVec2(b.x, a.y + size.y * 0.5f),
                          IM_COL32(255, 255, 255, hovered ? 12 : 6), rounding,
                          ImDrawFlags_RoundCornersTop);
        const ImVec4 border = hovered ? ac : BorderColor();
        dl->AddRect(a, b, ToU32(ImVec4(border.x, border.y, border.z, hovered ? 1.0f : 0.8f)), rounding, 0,
                    (hovered ? 2.0f : 1.0f) * s);
    }

    // ---- icon badge ----
    const float iconR = 21.0f * s;
    const ImVec2 ic(a.x + 16.0f * s + iconR, a.y + size.y * 0.5f);
    if (primary) {
        dl->AddCircleFilled(ic, iconR, IM_COL32(255, 255, 255, 40), 40);
        dl->AddCircle(ic, iconR, IM_COL32(255, 255, 255, 90), 40, 1.5f * s);
    } else {
        dl->AddCircleFilled(ic, iconR, IM_COL32(static_cast<int>(ac.x * 255), static_cast<int>(ac.y * 255),
                                                static_cast<int>(ac.z * 255), 42), 40);
        dl->AddCircle(ic, iconR, ToU32(ac, 0.6f), 40, 1.5f * s);
    }
    const ImU32 glyph = primary ? IM_COL32(255, 255, 255, 245) : ToU32(ac, 0.95f);
    const float gs = 8.0f * s;
    if (iconKind == 1) {
        // Play triangle.
        dl->AddTriangleFilled(ImVec2(ic.x - gs * 0.7f, ic.y - gs), ImVec2(ic.x + gs, ic.y),
                              ImVec2(ic.x - gs * 0.7f, ic.y + gs), glyph);
    } else {
        // Plus sign.
        dl->AddLine(ImVec2(ic.x - gs, ic.y), ImVec2(ic.x + gs, ic.y), glyph, 2.6f * s);
        dl->AddLine(ImVec2(ic.x, ic.y - gs), ImVec2(ic.x, ic.y + gs), glyph, 2.6f * s);
    }

    // ---- text block ----
    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    const float textX = a.x + 16.0f * s + iconR * 2.0f + 14.0f * s;
    const float titleY = a.y + 20.0f * s;
    dl->AddText(font, fs * 1.08f, ImVec2(textX, titleY),
                primary ? IM_COL32(255, 255, 255, 255) : ToU32(TextColor()), title);
    dl->AddText(font, fs * 0.90f, ImVec2(textX, titleY + fs * 1.08f + 8.0f * s),
                primary ? IM_COL32(232, 240, 252, 215) : ToU32(TextDimColor()), desc, nullptr,
                size.x - (textX - a.x) - 34.0f * s);

    // ---- chevron (slides right on hover) ----
    const ImU32 chev = primary ? IM_COL32(255, 255, 255, hovered ? 235 : 150)
                               : ToU32(ac, hovered ? 0.95f : 0.45f);
    DrawChevron(dl, ImVec2(b.x - 20.0f * s + (hovered ? 3.0f * s : 0.0f), a.y + size.y * 0.5f),
                6.0f * s, chev, 2.4f * s);
    ImGui::PopID();
    return pressed;
}

// Compact row used for recent projects and template selection (badge + title + subtitle).
bool RowCard(const char* id, const char* title, const char* subtitle, bool selected,
             const ImVec2& size, float s, bool folderBadge = false) {
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##row", size);
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 ac = AccentColor();
    const float shift = hovered ? 3.0f * s : 0.0f;
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    const float rounding = 10.0f * s;
    ImVec4 fill = PanelColor();
    if (selected) fill = ImVec4(ac.x, ac.y, ac.z, 0.20f + 0.06f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.0f));
    else if (hovered) fill = Lerp(PanelColor(), PanelHeaderColor(), 0.7f);
    dl->AddRectFilled(p, p2, ToU32(fill), rounding);
    if (selected || hovered) {
        // Accent rail on the left edge.
        dl->AddRectFilled(ImVec2(p.x, p.y + 6.0f * s), ImVec2(p.x + 3.0f * s, p2.y - 6.0f * s),
                          ToU32(ac, 1.0f), 1.5f);
    }
    const ImVec4 border = (selected || hovered) ? ac : BorderColor();
    dl->AddRect(p, p2, ToU32(ImVec4(border.x, border.y, border.z, selected ? 1.0f : (hovered ? 0.85f : 0.65f))),
                rounding, 0, selected ? 1.8f * s : 1.0f * s);

    // Small badge on the left.
    const float badge = std::min(size.y - 16.0f * s, 28.0f * s);
    const ImVec2 bc(p.x + 14.0f * s + badge * 0.5f, p.y + size.y * 0.5f);
    dl->AddCircleFilled(bc, badge * 0.5f, ToU32(ImVec4(ac.x, ac.y, ac.z, selected ? 0.85f : 0.22f)), 28);
    if (folderBadge) {
        // Tiny folder glyph.
        const float fw = badge * 0.26f;
        dl->AddRectFilled(ImVec2(bc.x - fw, bc.y - fw * 0.7f), ImVec2(bc.x + fw, bc.y + fw * 0.8f),
                          selected ? IM_COL32(255, 255, 255, 240) : ToU32(ac, 0.95f), 2.0f * s);
    } else {
        dl->AddCircleFilled(bc, badge * 0.16f, selected ? IM_COL32(255, 255, 255, 240) : ToU32(ac, 0.9f), 16);
    }

    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    const float textX = p.x + 14.0f * s + badge + 12.0f * s + shift;
    const float textRoom = std::max(20.0f * s, size.x - (textX - p.x) - 36.0f * s);
    const std::string titleFit = ui::EllipsizeText(title != nullptr ? title : "", textRoom);
    const float titleY = subtitle != nullptr && subtitle[0] != '\0'
                             ? p.y + (size.y - fs * 2.15f) * 0.5f
                             : p.y + (size.y - fs) * 0.5f;
    dl->AddText(font, fs, ImVec2(textX, titleY), ToU32(TextColor()), titleFit.c_str());
    if (subtitle != nullptr && subtitle[0] != '\0') {
        const std::string subFit = ui::EllipsizeText(subtitle, textRoom);
        dl->AddText(font, fs * 0.86f, ImVec2(textX, titleY + fs + 2.0f * s), ToU32(TextDimColor()),
                    subFit.c_str());
    }
    if (hovered || selected) {
        DrawChevron(dl, ImVec2(p2.x - 18.0f * s + shift, p.y + size.y * 0.5f), 5.5f * s,
                    ToU32(ac, hovered ? 0.9f : 0.65f), 2.0f * s);
    }
    ImGui::PopID();
    return pressed;
}

// Thin decorative "blueprint" grid for the backdrop.
void DrawBackdropGrid(ImDrawList* dl, const ImVec2& winMin, const ImVec2& winMax, float step,
                      ImU32 color) {
    for (float x = winMin.x + step; x < winMax.x; x += step) {
        dl->AddLine(ImVec2(x, winMin.y), ImVec2(x, winMax.y), color, 1.0f);
    }
    for (float y = winMin.y + step; y < winMax.y; y += step) {
        dl->AddLine(ImVec2(winMin.x, y), ImVec2(winMax.x, y), color, 1.0f);
    }
}

// Rounded notice banner (error / hint) with a tinted background and a leading accent bar.
// Returns the total banner height so callers can advance the layout cursor.
float DrawNoticeBanner(ImDrawList* dl, const ImVec2& pos, float width, float s, const char* text,
                       const ImVec4& color) {
    if (text == nullptr || text[0] == '\0') return 0.0f;
    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    const float padX = 12.0f * s;
    const float padY = 8.0f * s;
    const float textW = std::max(40.0f * s, width - padX * 2.0f - 6.0f * s);
    const ImVec2 ts = ImGui::CalcTextSize(text, nullptr, false, textW);
    const float h = ts.y + padY * 2.0f;
    const ImVec2 a = pos;
    const ImVec2 b(pos.x + width, pos.y + h);
    dl->AddRectFilled(a, b, ToU32(ImVec4(color.x, color.y, color.z, 0.13f)), 8.0f * s);
    dl->AddRect(a, b, ToU32(ImVec4(color.x, color.y, color.z, 0.45f)), 8.0f * s, 0, 1.0f * s);
    dl->AddRectFilled(ImVec2(a.x + 1.0f, a.y + 6.0f * s), ImVec2(a.x + 3.5f * s, b.y - 6.0f * s),
                      ToU32(ImVec4(color.x, color.y, color.z, 0.95f)), 1.5f * s);
    dl->AddText(font, fs, ImVec2(a.x + padX, a.y + padY),
                ToU32(ImVec4(std::min(1.0f, color.x * 1.08f + 0.04f),
                             std::min(1.0f, color.y * 1.08f + 0.04f),
                             std::min(1.0f, color.z * 1.08f + 0.04f), 1.0f)),
                text, nullptr, textW);
    return h;
}

// Small non-interactive capability tile shown in the hub's bottom strip. Fills what used to be
// a large empty band on tall windows and tells new users what the engine ships with.
void FeatureTile(ImDrawList* dl, const ImVec2& pos, float w, float h, float s, ui::Icon icon,
                 const char* title, const char* desc) {
    const ImVec2 a = pos;
    const ImVec2 b(pos.x + w, pos.y + h);
    const ImVec4 ac = AccentColor();
    dl->AddRectFilled(a, b, ToU32(ImVec4(PanelColor().x, PanelColor().y, PanelColor().z, 0.72f)),
                      11.0f * s);
    dl->AddRectFilled(a, ImVec2(b.x, a.y + h * 0.55f), IM_COL32(255, 255, 255, 7), 11.0f * s,
                      ImDrawFlags_RoundCornersTop);
    dl->AddRect(a, b, ToU32(ImVec4(BorderColor().x, BorderColor().y, BorderColor().z, 0.95f)),
                11.0f * s, 0, 1.0f * s);
    // Icon chip.
    const float chip = 26.0f * s;
    const ImVec2 chipC(a.x + 12.0f * s + chip * 0.5f, a.y + 13.0f * s + chip * 0.5f);
    dl->AddCircleFilled(chipC, chip * 0.5f, ToU32(ImVec4(ac.x, ac.y, ac.z, 0.20f)), 28);
    ui::DrawIcon(dl, icon, chipC, chip * 0.62f, ToU32(ImVec4(ac.x * 1.2f + 0.1f, ac.y * 1.2f + 0.1f,
                                                            ac.z * 1.15f + 0.08f, 1.0f)));
    ImFont* font = ImGui::GetFont();
    const float fs = font->FontSize;
    dl->AddText(ImVec2(a.x + 12.0f * s + chip + 9.0f * s, chipC.y - fs * 0.5f), ToU32(TextColor()),
                title);
    dl->AddText(font, fs * 0.84f, ImVec2(a.x + 12.0f * s, a.y + 48.0f * s),
                ToU32(TextDimColor(), 0.95f), desc, nullptr, w - 24.0f * s);
}

std::vector<std::string> LoadPinnedProjects() {
    std::vector<std::string> out;
    std::string text;
    const std::string path = RecentProjectsSettingsPath();
    if (!fs::ReadTextFile(path, text)) return out;
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return out;
    if (doc.contains("pinned_projects") && doc["pinned_projects"].is_array()) {
        for (const auto& v : doc["pinned_projects"]) {
            if (!v.is_string()) continue;
            const std::string normalized = fs::Normalize(v.get<std::string>());
            if (!normalized.empty() &&
                std::find(out.begin(), out.end(), normalized) == out.end()) {
                out.push_back(normalized);
            }
        }
    }
    return out;
}

void WritePinnedProjects(const std::vector<std::string>& pinned) {
    const std::string path = RecentProjectsSettingsPath();
    nlohmann::json doc = nlohmann::json::object();
    std::string text;
    if (fs::ReadTextFile(path, text)) {
        const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) doc = parsed;
    }
    doc["pinned_projects"] = pinned;
    fs::CreateParentDirectories(path);
    fs::WriteTextFile(path, doc.dump(2) + "\n");
}

void RemoveRecentProjectFromFile(const std::string& dir) {
    const std::string normalized = fs::Normalize(fs::Absolute(dir));
    const std::string path = RecentProjectsSettingsPath();
    std::string text;
    if (!fs::ReadTextFile(path, text)) return;
    const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) return;
    nlohmann::json doc = parsed;
    if (doc.contains("recent_projects") && doc["recent_projects"].is_array()) {
        nlohmann::json kept = nlohmann::json::array();
        for (const auto& v : doc["recent_projects"]) {
            if (!v.is_string()) continue;
            if (fs::Normalize(fs::Absolute(v.get<std::string>())) == normalized) continue;
            kept.push_back(v);
        }
        doc["recent_projects"] = kept;
    }
    if (doc.contains("pinned_projects") && doc["pinned_projects"].is_array()) {
        nlohmann::json kept = nlohmann::json::array();
        for (const auto& v : doc["pinned_projects"]) {
            if (!v.is_string()) continue;
            if (fs::Normalize(fs::Absolute(v.get<std::string>())) == normalized) continue;
            kept.push_back(v);
        }
        doc["pinned_projects"] = kept;
    }
    fs::WriteTextFile(path, doc.dump(2) + "\n");
}

} // namespace

void DrawWelcomeScreen(EditorContext& ctx, bool& showWelcome) {
    static bool s_initialized = false;
    static int s_page = 0; // 0 = hub, 1 = new project
    static std::vector<std::string> s_recent;
    static std::vector<std::string> s_pinned;
    static std::vector<ProjectTemplateInfo> s_templates;
    static std::string s_selectedTemplate;
    static char s_name[128] = "MyGame";
    static char s_dest[512] = "";
    static char s_openDir[512] = "";
    static bool s_destTouched = false;
    static std::string s_message;
    static bool s_profileLoaded = false;
    static DeveloperProfile s_profile;
    static char s_regName[64] = "";
    static char s_regEmail[96] = "";
    static char s_regProject[128] = "";
    static int s_regRole = 0;
    static std::string s_regMessage;
    static bool s_regOk = false;
    static int s_devMode = 0; // 0 = register, 1 = login
    static char s_loginEmail[96] = "";
    static char s_loginPass[32] = "";
    static std::string s_loginMessage;
    static bool s_loginOk = false;
    static bool s_devForceForm = false;
    static bool s_autoRegChecked = false;
    if (!s_autoRegChecked) {
        s_autoRegChecked = true;
        if (std::getenv("GE_SHOW_DEV_REGISTER") != nullptr) g_openDeveloperModal = true;
    }
    if (!s_profileLoaded) {
        s_profileLoaded = true;
        s_profile = LoadDeveloperProfile();
    }

    const float s = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    if (!s_initialized) {
        s_initialized = true;
        s_recent = LoadRecentProjects();
        s_pinned = LoadPinnedProjects();
        s_templates = ProjectTemplate::ListTemplates();
        if (!s_templates.empty()) s_selectedTemplate = s_templates.front().id;
        const std::string defaultDest =
            fs::JoinPath(paths::EngineRoot(),
                         "projects/" + ProjectTemplate::SanitizeProjectDirName(s_name));
        std::snprintf(s_dest, sizeof(s_dest), "%s", defaultDest.c_str());
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * s, 7.0f * s));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, PanelColor());
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, PanelHeaderColor());
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, PanelHeaderColor());
    ImGui::PushStyleColor(ImGuiCol_Border, BorderColor());
    ImGui::Begin("##WelcomeHub", nullptr, flags);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 winMin = vp->Pos;
    const ImVec2 winMax(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    const ImVec4 ac = AccentColor();

    // ---- layered backdrop: Fusion Engine-style deep navy, dot grid, cyan/violet glows ----
    dl->AddRectFilledMultiColor(winMin, winMax, IM_COL32(15, 22, 38, 255), IM_COL32(10, 15, 26, 255),
                                IM_COL32(8, 11, 18, 255), IM_COL32(11, 15, 24, 255));
    DrawBackdropGrid(dl, winMin, winMax, 36.0f * s, IM_COL32(90, 140, 190, 11));
    const float tm = static_cast<float>(ImGui::GetTime());
    const float drift = 10.0f * s * std::sin(tm * 0.5f);
    DrawGlow(dl, ImVec2(winMin.x + vp->Size.x * 0.18f + drift, winMin.y - 20.0f * s), 350.0f * s, 57,
             211, 255, 34, 14);
    DrawGlow(dl, ImVec2(winMin.x + vp->Size.x * 0.88f - drift * 0.6f,
                        winMin.y + vp->Size.y * 0.90f),
             320.0f * s, 139, 123, 255, 30, 14);
    // Big soft rings on the right side of the header (decorative).
    {
        const ImVec2 c(winMin.x + vp->Size.x * 0.86f, winMin.y + 92.0f * s);
        dl->AddCircle(c, 120.0f * s, IM_COL32(57, 211, 255, 18), 72, 2.0f * s);
        dl->AddCircle(c, 88.0f * s, IM_COL32(139, 123, 255, 14), 72, 1.5f * s);
        dl->AddCircleFilled(c, 4.0f * s, IM_COL32(57, 211, 255, 80), 16);
    }
    // Bottom fade for footer readability.
    dl->AddRectFilledMultiColor(ImVec2(winMin.x, winMax.y - 130.0f * s), winMax, IM_COL32(6, 8, 12, 0),
                                IM_COL32(6, 8, 12, 0), IM_COL32(6, 8, 12, 150), IM_COL32(6, 8, 12, 150));

    const float contentW = std::min(vp->Size.x * 0.84f, 1040.0f * s);
    const float x0 = (vp->Size.x - contentW) * 0.5f;
    float y = 46.0f * s;

    // ---- header: gradient logo badge + wordmark + version pill + tagline ----
    const ImVec2 logoPos(winMin.x + x0, winMin.y + y);
    const float logoSize = 56.0f * s;
    const ImVec2 logoEnd(logoPos.x + logoSize, logoPos.y + logoSize);
    const ImVec2 logoMid(logoPos.x + logoSize * 0.5f, logoPos.y + logoSize * 0.5f);
    // Fusion-style diamond emblem on a dark glass tile with a cyan → violet rim.
    dl->AddRectFilled(ImVec2(logoPos.x + 2.0f * s, logoPos.y + 6.0f * s),
                      ImVec2(logoEnd.x + 2.0f * s, logoEnd.y + 6.0f * s), IM_COL32(0, 0, 0, 80),
                      14.0f * s);
    dl->AddRectFilled(logoPos, logoEnd, IM_COL32(13, 20, 32, 255), 14.0f * s);
    dl->AddRectFilled(logoPos, logoEnd, ToU32(ImVec4(ac.x, ac.y, ac.z, 0.10f)), 14.0f * s);
    dl->AddRect(logoPos, logoEnd, ToU32(ImVec4(ac.x, ac.y, ac.z, 0.75f)), 14.0f * s, 0,
                1.4f * s);
    {
        const ImVec2 c(logoMid.x, logoMid.y);
        const float r = 17.0f * s;
        const ImU32 topCol = IM_COL32(99, 221, 255, 250);
        const ImU32 botCol = IM_COL32(139, 123, 255, 250);
        dl->AddTriangleFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y),
                              topCol);
        dl->AddTriangleFilled(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y), ImVec2(c.x - r, c.y),
                              topCol);
        dl->AddTriangleFilled(ImVec2(c.x - r, c.y), ImVec2(c.x, c.y), ImVec2(c.x, c.y + r),
                              botCol);
        dl->AddTriangleFilled(ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x, c.y),
                              botCol);
        dl->AddCircleFilled(c, 4.0f * s, IM_COL32(8, 12, 20, 230), 20);
        dl->AddCircleFilled(c, 2.0f * s, IM_COL32(215, 250, 255, 255), 16);
    }

    ImFont* titleFont = theme::GodotTheme::TitleFont();
    float wordmarkW = 0.0f;
    if (titleFont != nullptr) {
        ImGui::PushFont(titleFont);
        const ImVec2 ws = ImGui::CalcTextSize("GEngine");
        wordmarkW = ws.x;
        dl->AddText(ImVec2(winMin.x + x0 + logoSize + 16.0f * s, winMin.y + y - 7.0f * s),
                    IM_COL32(240, 246, 255, 255), "GEngine");
        ImGui::PopFont();
    } else {
        dl->AddText(ImVec2(winMin.x + x0 + logoSize + 14.0f * s, winMin.y + y + 8.0f * s),
                    IM_COL32(240, 246, 255, 255), "GEngine");
        wordmarkW = ImGui::CalcTextSize("GEngine").x;
    }
    // Version pill next to the wordmark.
    {
        const std::string ver = std::string("v") + kEngineVersion;
        const ImVec2 vs = ImGui::CalcTextSize(ver.c_str());
        const ImVec2 pillMin(winMin.x + x0 + logoSize + 16.0f * s + wordmarkW + 14.0f * s,
                             winMin.y + y + 6.0f * s);
        const ImVec2 pillMax(pillMin.x + vs.x + 18.0f * s, pillMin.y + vs.y + 8.0f * s);
        dl->AddRectFilled(pillMin, pillMax, ToU32(ImVec4(ac.x, ac.y, ac.z, 0.20f)), (vs.y + 8.0f * s) * 0.5f);
        dl->AddRect(pillMin, pillMax, ToU32(ImVec4(ac.x, ac.y, ac.z, 0.70f)), (vs.y + 8.0f * s) * 0.5f, 0,
                    1.0f * s);
        dl->AddText(ImVec2(pillMin.x + 9.0f * s, pillMin.y + 4.0f * s), ToU32(ac, 1.0f), ver.c_str());
    }
    {
        const ImVec2 tagPos(winMin.x + x0 + logoSize + 16.0f * s,
                            winMin.y + y + 40.0f * s);
        const std::string taglineFull = tr("welcome.tagline");
        const WelcomeTypewriterSettings tw = GetWelcomeTypewriterSettings();
        const float lineH = ImGui::GetTextLineHeight();
        size_t totalChars = 0;
        for (size_t i = 0; i < taglineFull.size();)
            i += Utf8CharLength(static_cast<unsigned char>(taglineFull[i])), ++totalChars;

        if (!g_typewriter.started || g_typewriter.full != taglineFull) {
            g_typewriter.full = taglineFull;
            g_typewriter.start = std::chrono::steady_clock::now();
            g_typewriter.started = true;
        }
        const double elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - g_typewriter.start).count();
        const double perChar = kTypeCharDelay / std::max(0.25f, tw.speed);

        // GE_REDUCED_MOTION: accessibility / deterministic smoke-capture switch that skips the
        // reveal animation and shows the completed tagline immediately.
        const bool animating = tw.enabled && std::getenv("GE_REDUCED_MOTION") == nullptr;
        size_t shown = totalChars;
        if (animating) {
            if (elapsed < kTypeStartDelay) {
                shown = 0;
            } else {
                shown = std::min(totalChars,
                                 static_cast<size_t>(std::floor((elapsed - kTypeStartDelay) / perChar)) + 1);
            }
        }
        const bool typeComplete = shown >= totalChars;
        const ImVec4 tagColor = TextDimColor();

        // Per-character reveal: freshly typed glyphs fade in while sliding up a few pixels.
        float penX = tagPos.x;
        size_t byteIdx = 0;
        for (size_t ci = 0; ci < shown && byteIdx < taglineFull.size(); ++ci) {
            const size_t len = Utf8CharLength(static_cast<unsigned char>(taglineFull[byteIdx]));
            const std::string ch = taglineFull.substr(byteIdx, len);
            float alpha = 1.0f;
            float rise = 0.0f;
            if (animating) {
                const double appear = kTypeStartDelay + static_cast<double>(ci) * perChar;
                const double age = elapsed - appear;
                alpha = static_cast<float>(std::clamp(age / 0.18, 0.0, 1.0));
                rise = (1.0f - alpha) * 5.0f * s;
            }
            dl->AddText(ImVec2(penX, tagPos.y + rise),
                        ToU32(tagColor, tagColor.w * alpha), ch.c_str());
            penX += ImGui::CalcTextSize(ch.c_str()).x;
            byteIdx += len;
        }
        // Caret: solid while typing, blinking 2x/s after completion (hidden when disabled).
        if (tw.enabled) {
            const bool blinkOn = static_cast<int>(ImGui::GetTime() * 2.0) % 2 == 0;
            if (!typeComplete || blinkOn) {
                dl->AddRectFilled(
                    ImVec2(penX + 4.0f * s, tagPos.y + 3.0f * s),
                    ImVec2(penX + 6.5f * s, tagPos.y + lineH - 3.0f * s),
                    ToU32(ac, 0.9f));
            }
        }
    }

    // ---- top-right: developer sign-in / pass entry ----
    {
        const std::string regLabel =
            s_profile.registered
                ? (s_profile.synced ? (tr("ui.dev.signed_in") + " · " + s_profile.name)
                                    : (s_profile.name + " · " + tr("ui.dev.not_synced")))
                : std::string(tr("ui.dev.register"));
        const float btnW = 236.0f * s;
        const float btnH = 32.0f * s;
        ImGui::SetCursorPos(ImVec2(x0 + contentW - btnW, 46.0f * s + 10.0f * s));
        if (ui::IconTextButton("welcome_register", ui::Icon::Sparkle, regLabel.c_str(),
                               ImVec2(btnW, btnH), s_profile.registered, false, false,
                               tr("ui.dev.title").c_str())) {
            if (s_regName[0] == '\0') std::snprintf(s_regName, sizeof(s_regName), "%s", s_profile.name.c_str());
            if (s_regEmail[0] == '\0') std::snprintf(s_regEmail, sizeof(s_regEmail), "%s", s_profile.email.c_str());
            if (s_regProject[0] == '\0') std::snprintf(s_regProject, sizeof(s_regProject), "%s", s_profile.project.c_str());
            if (s_profile.registered) {
                s_regRole = std::clamp(s_profile.roleIndex, 0, 4);
                if (s_loginEmail[0] == '\0')
                    std::snprintf(s_loginEmail, sizeof(s_loginEmail), "%s", s_profile.email.c_str());
            }
            s_regMessage.clear();
            s_loginMessage.clear();
            s_regOk = false;
            s_loginOk = false;
            s_devForceForm = false;
            g_openDeveloperModal = true;
        }
    }

    y += logoSize + 24.0f * s;
    dl->AddLine(ImVec2(winMin.x + x0, winMin.y + y), ImVec2(winMin.x + x0 + contentW, winMin.y + y),
                ToU32(SeparatorColor(), 0.9f), 1.0f * s);
    // Accent lead-in on the separator.
    dl->AddLine(ImVec2(winMin.x + x0, winMin.y + y), ImVec2(winMin.x + x0 + 90.0f * s, winMin.y + y),
                ToU32(ac, 0.95f), 2.0f * s);
    y += 18.0f * s;

    bool enterEditor = false;
    auto tryOpenProject = [&](const std::string& rawDir) -> bool {
        const std::string dir = fs::Normalize(fs::Absolute(rawDir));
        if (dir.empty()) return false;
        if (!fs::IsRegularFile(fs::JoinPath(dir, "project.geproj"))) {
            s_message = tr("welcome.recent_missing") + ": " + dir;
            return false;
        }
        if (!ctx.openProject || !ctx.openProject(dir)) {
            s_message = tr("welcome.create_failed") + ": " + dir;
            return false;
        }
        RememberRecentProject(dir);
        s_recent = LoadRecentProjects();
        s_pinned = LoadPinnedProjects();
        s_message.clear();
        return true;
    };

    const float footerY = vp->Size.y - 56.0f * s;
    const float messageY = vp->Size.y - 104.0f * s;
    // Extra vertical breathing room on tall windows so content does not bunch at the top.
    const float extraH = std::max(0.0f, vp->Size.y - 860.0f * s);
    const float tallSpread = std::min(extraH * 0.10f, 46.0f * s);

    if (s_page == 0) {
        dl->AddText(ImVec2(winMin.x + x0, winMin.y + y), ToU32(TextDimColor()),
                    tr("welcome.subtitle").c_str());
        y += 32.0f * s + tallSpread * 0.35f;

        const float gap = 16.0f * s;
        const float cardW = (contentW - gap) * 0.5f;
        const float cardH = 112.0f * s + std::min(extraH * 0.05f, 18.0f * s);
        ImGui::SetCursorPos(ImVec2(x0, y));
        if (ActionCard("welcome_new", tr("welcome.new_project").c_str(),
                       tr("welcome.new_project_desc").c_str(), true, ImVec2(cardW, cardH), s, 0)) {
            s_page = 1;
            s_message.clear();
        }
        ImGui::SetCursorPos(ImVec2(x0 + cardW + gap, y));
        if (ActionCard("welcome_sample", tr("welcome.open_sample").c_str(),
                       tr("welcome.open_sample_desc").c_str(), false, ImVec2(cardW, cardH), s, 1)) {
            enterEditor = true;
            s_message.clear();
        }
        y += cardH + 26.0f * s + tallSpread * 0.35f;

        // ---- open-from-folder row ----
        SectionTitle(dl, ImVec2(winMin.x + x0, winMin.y + y), tr("welcome.open_folder").c_str(), TextColor());
        y += ImGui::GetTextLineHeight() + 8.0f * s;
        const float openBtnW = 96.0f * s;
        const float browseW = 88.0f * s;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::SetNextItemWidth(contentW - openBtnW - browseW - 20.0f * s);
        ImGui::InputTextWithHint("##welcome_open_dir", tr("welcome.open_folder_hint").c_str(),
                                 s_openDir, sizeof(s_openDir));
        const bool enterPressed = ImGui::IsKeyPressed(ImGuiKey_Enter, false) &&
                                  ImGui::IsItemFocused();
        ImGui::SetCursorPos(ImVec2(x0 + contentW - openBtnW - browseW - 10.0f * s, y));
        if (ImGui::Button(tr("common.browse").c_str(), ImVec2(browseW, 0.0f))) {
            std::string picked;
            if (platform::PickFolder(picked, tr("welcome.open_folder"))) {
                std::snprintf(s_openDir, sizeof(s_openDir), "%s", picked.c_str());
            }
        }
        ImGui::SetCursorPos(ImVec2(x0 + contentW - openBtnW, y));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(ac.x, ac.y, ac.z, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHover());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        const bool openClicked =
            ImGui::Button(tr("welcome.open").c_str(), ImVec2(openBtnW, 0.0f)) || enterPressed;
        ImGui::PopStyleColor(4);
        if (openClicked) {
            if (tryOpenProject(s_openDir)) enterEditor = true;
        }
        y += ImGui::GetFrameHeight() + 18.0f * s + tallSpread * 0.25f;

        // ---- recent projects ----
        SectionTitle(dl, ImVec2(winMin.x + x0, winMin.y + y), tr("welcome.recent").c_str(), TextColor());
        y += ImGui::GetTextLineHeight() + 8.0f * s;
        if (s_recent.empty()) {
            // Ghost card placeholder: keeps the layout balanced instead of a lonely text line.
            const float boxH = 60.0f * s;
            const ImVec2 a(winMin.x + x0, winMin.y + y);
            const ImVec2 b(a.x + contentW, a.y + boxH);
            dl->AddRectFilled(a, b, ToU32(ImVec4(GodotTheme::PanelAltColor().x,
                                                 GodotTheme::PanelAltColor().y,
                                                 GodotTheme::PanelAltColor().z, 0.62f)),
                              10.0f * s);
            dl->AddRect(a, b, ToU32(SeparatorColor(), 0.9f), 10.0f * s, 0, 1.0f * s);
            const std::string hint = tr("welcome.no_recent");
            const ImVec2 hs = ImGui::CalcTextSize(hint.c_str());
            dl->AddText(ImVec2(a.x + (contentW - hs.x) * 0.5f, a.y + (boxH - hs.y) * 0.5f),
                        ToU32(TextDimColor(), 0.9f), hint.c_str());
            y += boxH;
        } else {
            // Pinned projects float to the top of the list (stable order within each group).
            std::vector<std::string> ordered;
            ordered.reserve(s_recent.size());
            for (const auto& pin : s_pinned) {
                if (std::find(s_recent.begin(), s_recent.end(), pin) != s_recent.end()) {
                    ordered.push_back(pin);
                }
            }
            for (const auto& r : s_recent) {
                if (std::find(ordered.begin(), ordered.end(), r) == ordered.end()) {
                    ordered.push_back(r);
                }
            }
            const float rowH = 48.0f * s + std::min(extraH * 0.015f, 5.0f * s);
            const float rowGap = 8.0f * s;
            const float limitY = std::max(y + rowH, footerY - 22.0f * s);
            int maxRows = static_cast<int>((limitY - y + rowGap) / (rowH + rowGap));
            maxRows = std::clamp(maxRows, 0, 5);
            const int maxShown = maxRows;
            // Pin/Remove buttons: width is derived from the *widest* label ("取消置顶") plus the
            // vector icon so the button never truncates its text after toggling. Drawn with the
            // custom widget so both stay fully rounded and carry a tooltip.
            const float btnH = ImGui::GetFrameHeight();
            const std::string pinLabel = tr("welcome.pin");
            const std::string unpinLabel = tr("welcome.unpin");
            const std::string removeLabel = tr("welcome.remove");
            const float btnIcon = ImGui::GetFontSize() * 0.95f;
            const float btnGap = 6.0f * s;
            const float btnPad = 10.0f * s;
            const float pinTextW = std::max(ImGui::CalcTextSize(pinLabel.c_str()).x,
                                            ImGui::CalcTextSize(unpinLabel.c_str()).x);
            const float pinBtnW = pinTextW + btnIcon + btnGap + btnPad * 2.0f;
            const float removeBtnW =
                ImGui::CalcTextSize(removeLabel.c_str()).x + btnIcon + btnGap + btnPad * 2.0f;
            const float btnSpacing = 8.0f * s;
            const float actionW = pinBtnW + removeBtnW + btnSpacing + 6.0f * s;
            int shown = 0;
            bool listChanged = false;
            for (size_t i = 0; i < ordered.size() && shown < maxShown; ++i) {
                const std::string dir = ordered[i];
                const std::string label = fs::FileName(dir);
                const bool pinned =
                    std::find(s_pinned.begin(), s_pinned.end(), dir) != s_pinned.end();
                ImGui::SetCursorPos(ImVec2(x0, y));
                if (RowCard(("recent_" + std::to_string(i)).c_str(), label.c_str(), dir.c_str(),
                            false, ImVec2(contentW - actionW, rowH), s, true)) {
                    if (tryOpenProject(dir)) enterEditor = true;
                }
                ImGui::PushID(static_cast<int>(i));
                const float btnY = y + (rowH - btnH) * 0.5f;
                const float btnX = x0 + contentW - actionW + 2.0f * s;
                const char* pinTip = pinned ? unpinLabel.c_str() : pinLabel.c_str();
                ImGui::SetCursorPos(ImVec2(btnX, btnY));
                if (ui::IconTextButton("pin", ui::Icon::Pin,
                                       pinned ? unpinLabel.c_str() : pinLabel.c_str(),
                                       ImVec2(pinBtnW, btnH), pinned, false, false, pinTip)) {
                    if (pinned) {
                        s_pinned.erase(std::remove(s_pinned.begin(), s_pinned.end(), dir),
                                       s_pinned.end());
                    } else {
                        s_pinned.push_back(dir);
                    }
                    WritePinnedProjects(s_pinned);
                }
                ImGui::SetCursorPos(ImVec2(btnX + pinBtnW + btnSpacing, btnY));
                if (ui::IconTextButton("remove", ui::Icon::Trash, removeLabel.c_str(),
                                       ImVec2(removeBtnW, btnH), false, false, true,
                                       removeLabel.c_str())) {
                    RemoveRecentProjectFromFile(dir);
                    listChanged = true;
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
                y += rowH + rowGap;
                ++shown;
            }
            if (listChanged) {
                s_recent = LoadRecentProjects();
                s_pinned = LoadPinnedProjects();
            }
        }

        // ---- capability tiles: fill tall windows and summarize what the engine ships with ----
        {
            const float tileH = 86.0f * s;
            const float titleH = ImGui::GetTextLineHeight();
            const float tileGap = 14.0f * s;
            const float needH = 12.0f * s + titleH + 10.0f * s + tileH;
            const float limit = footerY - 24.0f * s;
            if (limit - y >= needH) {
                // On tall windows anchor the capability strip above the footer instead of
                // leaving a large empty band underneath it.
                if (limit - y > needH + 48.0f * s) {
                    y = limit - needH;
                } else {
                    y += 12.0f * s;
                }
                SectionTitle(dl, ImVec2(winMin.x + x0, winMin.y + y),
                             tr("welcome.features").c_str(), TextColor());
                y += titleH + 10.0f * s;
                const float tileW = (contentW - tileGap * 3.0f) / 4.0f;
                struct TileDef {
                    ui::Icon icon;
                    const char* titleKey;
                    const char* descKey;
                };
                const TileDef tiles[4] = {
                    {ui::Icon::Cube, "welcome.feat.render", "welcome.feat.render_desc"},
                    {ui::Icon::Blueprint, "welcome.feat.blueprint", "welcome.feat.blueprint_desc"},
                    {ui::Icon::Script, "welcome.feat.script", "welcome.feat.script_desc"},
                    {ui::Icon::Sparkle, "welcome.feat.ai", "welcome.feat.ai_desc"},
                };
                for (int i = 0; i < 4; ++i) {
                    FeatureTile(dl,
                                ImVec2(winMin.x + x0 + static_cast<float>(i) * (tileW + tileGap),
                                       winMin.y + y),
                                tileW, tileH, s, tiles[i].icon, tr(tiles[i].titleKey).c_str(),
                                tr(tiles[i].descKey).c_str());
                }
                y += tileH;
            }
        }
    } else {
        // ---- new project page ----
        auto doCreate = [&]() {
            if (s_selectedTemplate.empty()) {
                s_message = tr("welcome.template_missing");
                return;
            }
            const TemplateCreateResult res =
                ProjectTemplate::CreateProject(s_selectedTemplate, s_name, s_dest);
            if (!res.ok) {
                s_message = std::string(tr("welcome.create_failed")) + ": " + res.message;
                return;
            }
            RememberRecentProject(res.projectDir);
            s_recent = LoadRecentProjects();
            if (tryOpenProject(res.projectDir)) enterEditor = true;
        };
        // Esc walks back to the hub page, mirroring the "返回" button.
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            s_page = 0;
            s_message.clear();
            s_destTouched = false;
            ResetWelcomeTypewriter();
        }
        SectionTitle(dl, ImVec2(winMin.x + x0, winMin.y + y), tr("welcome.templates").c_str(), TextColor());
        const float backW = 88.0f * s;
        ImGui::SetCursorPos(ImVec2(x0 + contentW - backW, y - 4.0f * s));
        if (ImGui::Button(tr("welcome.back").c_str(), ImVec2(backW, 0.0f))) {
            s_page = 0;
            s_message.clear();
            ResetWelcomeTypewriter();
        }
        const float frameH = ImGui::GetFrameHeight();
        const float textH = ImGui::GetTextLineHeight();
        const float labelH = textH + 6.0f * s;
        y += frameH + 10.0f * s;

        // Step dots (1 = templates, 2 = name & location), vertically aligned with the title row.
        {
            const float stepY = winMin.y + y - 4.0f * s + frameH * 0.5f;
            const float baseX = winMin.x + x0 + contentW - backW - 22.0f * s;
            const ImVec2 d1(baseX - 22.0f * s, stepY);
            dl->AddCircleFilled(d1, 4.5f * s, ToU32(ac, 1.0f), 20);
            dl->AddCircle(d1, 8.0f * s, ToU32(ac, 0.55f), 20, 1.0f * s);
            dl->AddCircleFilled(ImVec2(baseX, stepY), 4.5f * s, ToU32(TextDimColor(), 0.8f), 20);
            dl->AddLine(ImVec2(d1.x + 10.0f * s, stepY), ImVec2(baseX - 6.0f * s, stepY),
                        ToU32(SeparatorColor(), 0.9f), 1.0f * s);
        }

        // Everything on this page is laid out top-down in absolute coordinates; budget the
        // vertical space first so the bottom controls (Create button, hints) never slide under
        // the fixed footer on short windows (e.g. the default 1280x720 layout).
        const float reserveBelow = 4.0f * s + labelH + frameH + 8.0f * s + labelH + frameH +
                                   12.0f * s + 40.0f * s + 8.0f * s;
        const float listAvail = std::max(60.0f * s, footerY - 16.0f * s - y - reserveBelow);
        const int templateCount = static_cast<int>(s_templates.size());
        float rowGap = 8.0f * s;
        float rowH = 66.0f * s;
        if (templateCount > 0) {
            const float needed = templateCount * rowH + (templateCount - 1) * rowGap;
            if (needed > listAvail) {
                rowGap = 6.0f * s;
                rowH = std::clamp((listAvail - rowGap * (templateCount - 1)) / templateCount,
                                  36.0f * s, 66.0f * s);
            }
        }
        if (s_templates.empty()) {
            dl->AddText(ImVec2(winMin.x + x0, winMin.y + y), ToU32(TextDimColor(), 0.85f),
                        tr("welcome.template_missing").c_str());
            y += textH + 12.0f * s;
        } else {
            for (size_t i = 0; i < s_templates.size(); ++i) {
                const ProjectTemplateInfo& info = s_templates[i];
                const bool selected = info.id == s_selectedTemplate;
                const std::string subtitle =
                    (info.description.empty() ? info.id : info.description + "  ·  " + info.id);
                ImGui::SetCursorPos(ImVec2(x0, y));
                if (RowCard(("template_" + info.id).c_str(),
                            info.name.empty() ? info.id.c_str() : info.name.c_str(),
                            subtitle.c_str(), selected, ImVec2(contentW, rowH), s, false)) {
                    s_selectedTemplate = info.id;
                    s_message.clear();
                }
                y += rowH + rowGap;
            }
            y += 4.0f * s;
        }

        SectionTitle(dl, ImVec2(winMin.x + x0, winMin.y + y), tr("welcome.project_name").c_str(), TextColor());
        y += labelH;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::SetNextItemWidth(contentW);
        if (ImGui::InputText("##welcome_name", s_name, sizeof(s_name))) {
            // Live-sync the default destination while the user has not pinned one.
            if (!s_destTouched) {
                const std::string defaultDest =
                    fs::JoinPath(paths::EngineRoot(),
                                 "projects/" + ProjectTemplate::SanitizeProjectDirName(s_name));
                std::snprintf(s_dest, sizeof(s_dest), "%s", defaultDest.c_str());
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && ImGui::IsItemFocused()) doCreate();
        y += frameH + 8.0f * s;

        SectionTitle(dl, ImVec2(winMin.x + x0, winMin.y + y), tr("welcome.project_dir").c_str(), TextColor());
        y += labelH;
        ImGui::SetCursorPos(ImVec2(x0, y));
        const float destBrowseW = 88.0f * s;
        ImGui::SetNextItemWidth(contentW - destBrowseW - 10.0f * s);
        if (ImGui::InputText("##welcome_dest", s_dest, sizeof(s_dest))) s_destTouched = true;
        const bool destEnter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) && ImGui::IsItemFocused();
        ImGui::SameLine();
        if (ImGui::Button(tr("common.browse").c_str(), ImVec2(destBrowseW, 0.0f))) {
            std::string picked;
            if (platform::PickFolder(picked, tr("welcome.project_dir"))) {
                std::snprintf(s_dest, sizeof(s_dest), "%s", picked.c_str());
                s_destTouched = true;
            }
        }
        if (destEnter) doCreate();
        y += frameH + 12.0f * s;

        const float createW = 190.0f * s;
        ImGui::SetCursorPos(ImVec2(x0, y));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(ac.x, ac.y, ac.z, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHover());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        const bool createClicked = ImGui::Button(tr("welcome.create_and_open").c_str(),
                                                 ImVec2(createW, 40.0f * s));
        ImGui::PopStyleColor(4);
        if (createClicked) doCreate();
        y += 40.0f * s + 8.0f * s;
        if (!s_message.empty()) {
            // Keep the notice fully above the footer separator even when the page is dense.
            const float bannerH =
                ImGui::CalcTextSize(s_message.c_str(), nullptr, false, contentW - 30.0f * s).y +
                16.0f * s;
            const float bannerY = std::min(y, footerY - 14.0f * s - bannerH);
            DrawNoticeBanner(dl, ImVec2(winMin.x + x0, winMin.y + bannerY), contentW, s,
                             s_message.c_str(), WarnColor());
        }
    }

    if (s_page == 0 && !s_message.empty()) {
        DrawNoticeBanner(dl, ImVec2(winMin.x + x0, winMin.y + messageY), contentW, s,
                         s_message.c_str(), WarnColor());
    }

    // ---- footer: separator + version/tagline left, skip hint right ----
    dl->AddLine(ImVec2(winMin.x + x0, winMin.y + footerY - 12.0f * s),
                ImVec2(winMin.x + x0 + contentW, winMin.y + footerY - 12.0f * s),
                ToU32(SeparatorColor(), 0.8f), 1.0f * s);
    char versionLine[160];
    std::snprintf(versionLine, sizeof(versionLine), "GEngine v%s  ·  %s", kEngineVersion,
                  tr("welcome.footer_tagline").c_str());
    dl->AddText(ImVec2(winMin.x + x0, winMin.y + footerY), ToU32(TextDimColor(), 0.95f), versionLine);
    {
        const std::string skip = tr("welcome.skip_hint");
        const ImVec2 ss = ImGui::CalcTextSize(skip.c_str());
        dl->AddText(ImVec2(winMin.x + x0 + contentW - ss.x, winMin.y + footerY),
                    ToU32(TextDimColor(), 0.8f), skip.c_str());
    }

    // ---- developer account modal (register / login / synced profile) ----
    if (g_openDeveloperModal) {
        ImGui::OpenPopup("##dev_register_modal");
        g_openDeveloperModal = false;
    }
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(500.0f * s, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("##dev_register_modal", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings)) {
        const std::string lang = I18n::Get().Language();
        static const char* kRolesZh[] = {"独立开发者", "学生 / 爱好者", "游戏工作室",
                                         "美术 / 音乐创作者", "其他"};
        static const char* kRolesEn[] = {"Indie Developer", "Student / Hobbyist", "Game Studio",
                                         "Art / Music Creator", "Other"};
        const char* const* roles = lang == "en-US" ? kRolesEn : kRolesZh;
        auto trimText = [](std::string v) {
            size_t a = 0;
            while (a < v.size() && (v[a] == ' ' || v[a] == '\t' || v[a] == '\r' || v[a] == '\n'))
                ++a;
            size_t b = v.size();
            while (b > a && (v[b - 1] == ' ' || v[b - 1] == '\t' || v[b - 1] == '\r' ||
                             v[b - 1] == '\n'))
                --b;
            return v.substr(a, b - a);
        };
        auto errorText = [&](const std::string& slug) -> std::string {
            if (slug == "invalid_email") return tr("ui.dev.err_email");
            if (slug == "invalid_name") return tr("ui.dev.err_name");
            if (slug == "network" || slug == "http_unavailable") return tr("ui.dev.err_network");
            if (slug == "rate_limited") return tr("ui.dev.err_rate");
            if (slug == "not_found") return tr("ui.dev.err_no_account");
            if (slug == "incomplete_profile") return tr("ui.dev.err_incomplete");
            return std::string(tr("ui.dev.err_sync")) + " (" + slug + ")";
        };
        auto fillFieldsFromProfile = [&]() {
            if (s_profile.email.empty()) return;
            std::snprintf(s_regName, sizeof(s_regName), "%s", s_profile.name.c_str());
            std::snprintf(s_regEmail, sizeof(s_regEmail), "%s", s_profile.email.c_str());
            std::snprintf(s_regProject, sizeof(s_regProject), "%s", s_profile.project.c_str());
            std::snprintf(s_loginEmail, sizeof(s_loginEmail), "%s", s_profile.email.c_str());
            s_regRole = std::clamp(s_profile.roleIndex, 0, 4);
        };
        auto logoutProfile = [&]() {
            fs::RemoveFile(DeveloperProfilePath());
            s_profile = DeveloperProfile{};
            s_devForceForm = false;
            s_devMode = 0;
            s_regName[0] = '\0';
            s_regEmail[0] = '\0';
            s_regProject[0] = '\0';
            s_regRole = 0;
            s_loginEmail[0] = '\0';
            s_loginPass[0] = '\0';
            s_regMessage.clear();
            s_loginMessage.clear();
            s_regOk = false;
            s_loginOk = false;
            ImGui::CloseCurrentPopup();
        };

        ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::AccentTextColor());
        ImGui::TextUnformatted(tr("ui.dev.title").c_str());
        ImGui::PopStyleColor();

        if (s_profile.registered && !s_devForceForm) {
            ImGui::TextWrapped("%s", tr("ui.dev.welcome_back").c_str());
            ImGui::Spacing();
            ImGui::Text("%s: %s", tr("ui.dev.name").c_str(), s_profile.name.c_str());
            ImGui::Text("%s: %s", tr("ui.dev.email").c_str(), s_profile.email.c_str());
            ImGui::Text("%s: %s", tr("ui.dev.pass").c_str(), s_profile.pass.c_str());
            if (!s_profile.project.empty())
                ImGui::Text("%s: %s", tr("ui.dev.project").c_str(), s_profile.project.c_str());
            ImGui::Spacing();
            if (s_profile.synced) {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::SuccessColor());
                ImGui::TextWrapped("%s", tr("ui.dev.synced_ok").c_str());
                ImGui::PopStyleColor();
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::WarnColor());
                ImGui::TextWrapped("%s", tr("ui.dev.not_synced_hint").c_str());
                ImGui::PopStyleColor();
            }
            if (!s_regMessage.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text,
                                      s_regOk ? theme::GodotTheme::SuccessColor()
                                              : theme::GodotTheme::ErrorColor());
                ImGui::TextWrapped("%s", s_regMessage.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::Spacing();

            if (!s_profile.synced) {
                ImGui::PushStyleColor(ImGuiCol_Button, AccentColor());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHover());
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, AccentActive());
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.03f, 0.06f, 0.10f, 1.0f));
                const bool syncNow =
                    ImGui::Button(tr("ui.dev.sync_now").c_str(), ImVec2(160.0f * s, 36.0f * s));
                ImGui::PopStyleColor(4);
                ImGui::SameLine();
                if (ImGui::Button(tr("ui.dev.close").c_str(), ImVec2(100.0f * s, 36.0f * s))) {
                    ImGui::CloseCurrentPopup();
                }
                if (syncNow) {
                    DeveloperProfile p = s_profile;
                    p.email = NormalizeDeveloperEmail(p.email);
                    p.pass = MakeDeveloperPass(p.email);
                    const DeveloperAccountResult res = PublishDeveloperAccount(p);
                    if (res.ok) {
                        DeveloperProfile saved = res.profile;
                        if (saved.registeredAt.empty()) saved.registeredAt = s_profile.registeredAt;
                        if (SaveDeveloperProfile(saved)) {
                            s_profile = saved;
                            s_regOk = true;
                            s_regMessage = tr("ui.dev.sync_success");
                        } else {
                            s_regOk = false;
                            s_regMessage = tr("ui.dev.err_save");
                        }
                    } else {
                        s_regOk = false;
                        s_regMessage = errorText(res.error);
                    }
                }
                ImGui::Spacing();
                if (ImGui::Button(tr("ui.dev.switch_account").c_str(), ImVec2(150.0f * s, 0.0f))) {
                    s_devForceForm = true;
                    s_devMode = 1;
                    fillFieldsFromProfile();
                    s_loginPass[0] = '\0';
                    s_regMessage.clear();
                    s_loginMessage.clear();
                    s_regOk = false;
                    s_loginOk = false;
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("ui.dev.logout").c_str(), ImVec2(120.0f * s, 0.0f))) {
                    logoutProfile();
                }
            } else {
                if (ImGui::Button(tr("ui.dev.close").c_str(), ImVec2(110.0f * s, 36.0f * s))) {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("ui.dev.switch_account").c_str(),
                                  ImVec2(150.0f * s, 36.0f * s))) {
                    s_devForceForm = true;
                    s_devMode = 1;
                    fillFieldsFromProfile();
                    s_loginPass[0] = '\0';
                    s_regMessage.clear();
                    s_loginMessage.clear();
                    s_regOk = false;
                    s_loginOk = false;
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("ui.dev.logout").c_str(), ImVec2(120.0f * s, 36.0f * s))) {
                    logoutProfile();
                }
            }
        } else {
            if (ui::IconTextButton("dev_tab_register", ui::Icon::Sparkle,
                                   tr("ui.dev.tab_register").c_str(), ImVec2(140.0f * s, 32.0f * s),
                                   s_devMode == 0)) {
                s_devMode = 0;
            }
            ImGui::SameLine();
            if (ui::IconTextButton("dev_tab_login", ui::Icon::Check,
                                   tr("ui.dev.tab_login").c_str(), ImVec2(140.0f * s, 32.0f * s),
                                   s_devMode == 1)) {
                s_devMode = 1;
            }
            ImGui::Spacing();

            if (s_devMode == 0) {
                ImGui::TextWrapped("%s", tr("ui.dev.desc").c_str());
                ImGui::Spacing();
                ImGui::TextUnformatted(tr("ui.dev.name").c_str());
                ImGui::SetNextItemWidth(460.0f * s);
                ImGui::InputText("##dev_name", s_regName, sizeof(s_regName));
                ImGui::TextUnformatted(tr("ui.dev.email").c_str());
                ImGui::SetNextItemWidth(460.0f * s);
                ImGui::InputText("##dev_email", s_regEmail, sizeof(s_regEmail));
                ImGui::TextUnformatted(tr("ui.dev.role").c_str());
                ImGui::SetNextItemWidth(460.0f * s);
                ImGui::Combo("##dev_role", &s_regRole, roles, 5);
                ImGui::TextUnformatted(tr("ui.dev.project").c_str());
                ImGui::SetNextItemWidth(460.0f * s);
                ImGui::InputText("##dev_project", s_regProject, sizeof(s_regProject));
                ImGui::Spacing();
                if (!s_regMessage.empty()) {
                    const ImVec4 msgCol = s_regOk ? theme::GodotTheme::SuccessColor()
                                                  : theme::GodotTheme::ErrorColor();
                    ImGui::PushStyleColor(ImGuiCol_Text, msgCol);
                    ImGui::TextWrapped("%s", s_regMessage.c_str());
                    ImGui::PopStyleColor();
                    ImGui::Spacing();
                }
                const float btnW = 190.0f * s;
                ImGui::PushStyleColor(ImGuiCol_Button, AccentColor());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHover());
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, AccentActive());
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.03f, 0.06f, 0.10f, 1.0f));
                const bool submit =
                    ImGui::Button(tr("ui.dev.submit").c_str(), ImVec2(btnW, 36.0f * s));
                ImGui::PopStyleColor(4);
                ImGui::SameLine();
                if (ImGui::Button(tr("ui.dev.close").c_str(), ImVec2(100.0f * s, 36.0f * s))) {
                    s_devForceForm = false;
                    ImGui::CloseCurrentPopup();
                }
                if (submit) {
                    const std::string name = trimText(s_regName);
                    const std::string email = NormalizeDeveloperEmail(s_regEmail);
                    if (name.empty()) {
                        s_regMessage = tr("ui.dev.err_name");
                        s_regOk = false;
                    } else if (!IsValidEmail(email)) {
                        s_regMessage = tr("ui.dev.err_email");
                        s_regOk = false;
                    } else {
                        DeveloperProfile p;
                        p.registered = true;
                        p.name = name;
                        p.email = email;
                        p.roleIndex = std::clamp(s_regRole, 0, 4);
                        p.role = roles[p.roleIndex];
                        p.project = trimText(s_regProject);
                        p.pass = MakeDeveloperPass(email);
                        const std::time_t now = std::time(nullptr);
                        char tbuf[32] = {};
                        std::strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M",
                                      std::localtime(&now));
                        p.registeredAt = tbuf;
                        const DeveloperAccountResult res = PublishDeveloperAccount(p);
                        if (res.ok) {
                            DeveloperProfile saved = res.profile;
                            saved.roleIndex = std::clamp(saved.roleIndex, 0, 4);
                            saved.role = roles[saved.roleIndex];
                            if (saved.name.empty()) saved.name = p.name;
                            saved.email = p.email;
                            saved.pass = MakeDeveloperPass(saved.email);
                            if (saved.registeredAt.empty()) saved.registeredAt = p.registeredAt;
                            saved.synced = true;
                            if (SaveDeveloperProfile(saved)) {
                                s_profile = saved;
                                fillFieldsFromProfile();
                                s_devForceForm = false;
                                s_devMode = 0;
                                s_regOk = true;
                                if (res.alreadyExisted) {
                                    s_regMessage = std::string(tr("ui.dev.already_registered_login")) +
                                                   " " + saved.pass;
                                } else {
                                    s_regMessage = std::string(tr("ui.dev.success")) + " " +
                                                   saved.pass + " · " +
                                                   tr("ui.dev.synced_ok");
                                }
                            } else {
                                s_regOk = false;
                                s_regMessage = tr("ui.dev.err_save");
                            }
                        } else {
                            s_regOk = false;
                            s_regMessage = errorText(res.error);
                        }
                    }
                }
            } else {
                ImGui::TextWrapped("%s", tr("ui.dev.login_desc").c_str());
                ImGui::Spacing();
                ImGui::TextUnformatted(tr("ui.dev.email").c_str());
                ImGui::SetNextItemWidth(460.0f * s);
                ImGui::InputText("##dev_login_email", s_loginEmail, sizeof(s_loginEmail));
                ImGui::TextUnformatted(tr("ui.dev.pass").c_str());
                ImGui::SetNextItemWidth(460.0f * s);
                ImGui::InputText("##dev_login_pass", s_loginPass, sizeof(s_loginPass));
                ImGui::Spacing();
                if (!s_loginMessage.empty()) {
                    const ImVec4 msgCol = s_loginOk ? theme::GodotTheme::SuccessColor()
                                                    : theme::GodotTheme::ErrorColor();
                    ImGui::PushStyleColor(ImGuiCol_Text, msgCol);
                    ImGui::TextWrapped("%s", s_loginMessage.c_str());
                    ImGui::PopStyleColor();
                    ImGui::Spacing();
                }
                const float btnW = 190.0f * s;
                ImGui::PushStyleColor(ImGuiCol_Button, AccentColor());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccentHover());
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, AccentActive());
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.03f, 0.06f, 0.10f, 1.0f));
                const bool login =
                    ImGui::Button(tr("ui.dev.login_submit").c_str(), ImVec2(btnW, 36.0f * s));
                ImGui::PopStyleColor(4);
                ImGui::SameLine();
                if (ImGui::Button(tr("ui.dev.close").c_str(), ImVec2(100.0f * s, 36.0f * s))) {
                    s_devForceForm = false;
                    ImGui::CloseCurrentPopup();
                }
                if (login) {
                    const std::string email = NormalizeDeveloperEmail(s_loginEmail);
                    std::string pass = trimText(s_loginPass);
                    for (char& c : pass) {
                        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                    }
                    if (!IsValidEmail(email)) {
                        s_loginOk = false;
                        s_loginMessage = tr("ui.dev.err_email");
                    } else if (pass != MakeDeveloperPass(email)) {
                        s_loginOk = false;
                        s_loginMessage = tr("ui.dev.err_pass");
                    } else {
                        const DeveloperAccountResult res = FetchDeveloperAccount(email);
                        if (res.notFound) {
                            s_loginOk = false;
                            s_loginMessage = tr("ui.dev.err_no_account");
                        } else if (!res.ok) {
                            s_loginOk = false;
                            s_loginMessage = errorText(res.error);
                        } else {
                            DeveloperProfile saved = res.profile;
                            saved.roleIndex = std::clamp(saved.roleIndex, 0, 4);
                            saved.role = roles[saved.roleIndex];
                            const std::time_t now = std::time(nullptr);
                            char tbuf[32] = {};
                            std::strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M",
                                          std::localtime(&now));
                            if (saved.registeredAt.empty()) saved.registeredAt = tbuf;
                            if (SaveDeveloperProfile(saved)) {
                                s_profile = saved;
                                fillFieldsFromProfile();
                                s_devForceForm = false;
                                s_devMode = 0;
                                s_regOk = true;
                                s_regMessage = std::string(tr("ui.dev.login_success")) + " " +
                                               saved.pass + " · " + tr("ui.dev.synced_ok");
                                s_loginOk = true;
                                s_loginMessage.clear();
                            } else {
                                s_loginOk = false;
                                s_loginMessage = tr("ui.dev.err_save");
                            }
                        }
                    }
                }
            }
        }
        ImGui::EndPopup();
    }

    ImGui::End();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(4);

    if (enterEditor) {
        s_page = 0;
        showWelcome = false;
    }
}

} // namespace ge::editor