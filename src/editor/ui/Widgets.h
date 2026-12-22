#pragma once

#include "imgui.h"

#include <string>

namespace ge::editor::ui {

// Crisp vector icons drawn with ImDrawList (no font/SVG dependency, DPI independent).
enum class Icon {
    Folder,
    FolderOpen,
    File,
    Script,
    Scene,
    Blueprint,
    Shader,
    Material,
    Image,
    Audio,
    Play,
    Pause,
    Stop,
    Cursor,
    Move,
    Rotate,
    Scale,
    Plus,
    Trash,
    Save,
    Search,
    Refresh,
    Settings,
    Up,
    Home,
    Back,
    Forward,
    Check,
    Close,
    Cube,
    Terminal,
    Sparkle,
    Info,
    Dot,
    Pin,
    More,
    Film,
    Wave,
    Grid,
    Map,
};

void DrawIcon(ImDrawList* dl, Icon icon, const ImVec2& center, float size, ImU32 color);

ImU32 ColorU32(const ImVec4& c, float alphaOverride = -1.0f);

// Modern custom-drawn buttons (rounded card style, hover/active/primary/danger variants).
// `size.y <= 0` uses the current ImGui frame height.
bool IconTextButton(const char* id, Icon icon, const char* label, const ImVec2& size,
                    bool active = false, bool primary = false, bool danger = false,
                    const char* tooltip = nullptr, bool flat = false);

bool IconOnlyButton(const char* id, Icon icon, const ImVec2& size, bool active = false,
                    const char* tooltip = nullptr, bool primary = false, bool flat = false);

// Flat, borderless toolbar tab (icon + optional label). Used by the workspace tab strip where a
// separate sliding highlight provides the active background; keeps the top bar visually calm.
bool TabButton(const char* id, Icon icon, const char* label, const ImVec2& size, bool active,
               const char* tooltip = nullptr);

// Smoothly approaches 1 while `target` is true and 0 otherwise (exponential ease-out). Uses
// ImGui state storage keyed by the current ID stack + `key`, so callers inside PushID(id) get
// independent per-widget animation state. Frame-rate independent; safe in headless unit tests.
float SmoothFactor(const char* key, bool target, float speed = 18.0f);

// Standard ease-out-cubic curve for discrete transitions (workspace/page switch overlays).
float EaseOutCubic(float t);

// Pill-shaped animated toggle switch with an optional label on the right (replaces the ambiguous
// round checkbox in dense toolbars). Returns true on the frame the value toggled.
bool ToggleSwitch(const char* id, const char* label, bool* value, const char* tooltip = nullptr);

// Shortens UTF-8 text with a trailing ellipsis so it fits within maxWidth pixels (never splits a
// multi-byte codepoint). Returns the original text when it already fits.
std::string EllipsizeText(const std::string& text, float maxWidth);

// Returns "<visibleTitle>###<stableId>". The visible title may be localized and change at runtime
// while ImGui keeps the same window identity / dock node / saved-layout entry, so switching UI
// language never breaks docking or leaves floating windows behind.
std::string StableWindowTitle(const std::string& visibleTitle, const char* stableId);

// ---- workspace tab bar (GEngine 4.1: 10 workspaces) ----------------------------------------
// Icon for a workspace tab; index matches ge::editor::Workspace (0..9). Out-of-range -> Icon::Dot.
constexpr int kWorkspaceIconCount = 10;
Icon WorkspaceIcon(int workspaceIndex);

// Responsive tab-bar layout decision (pure, no ImGui calls so it is unit-testable).
enum class TabBarMode {
    FullLabels,  // icon + text tabs fit
    CompactIcons, // only icon tabs fit
    Overflow,    // only a subset of icon tabs fits; the rest live behind a "More" menu
};
struct TabBarLayout {
    TabBarMode mode = TabBarMode::FullLabels;
    float blockW = 0.0f;   // total track width including padding
    float tabW = 0.0f;    // per-tab width in Compact/Overflow mode (0 in Full mode)
    int visibleCount = 0; // direct tabs in Overflow mode (others behind More)
};
// availWidth: center region available to the tab track; fullTabW[i]: measured full-label widths;
// compactTabW: icon-only tab width; gap/pad: spacing; moreBtnW: width of the overflow button.
TabBarLayout ComputeTabBarLayout(float availWidth, int count, const float* fullTabW,
                                 float compactTabW, float gap, float pad, float moreBtnW);

// ---- reusable editor widgets ---------------------------------------------------------------
// Godot-style section header: accent icon + title on a full-width row. Returns true on click.
bool SectionHeader(const char* id, Icon icon, const char* title, const char* tooltip = nullptr);

// Centered empty-state placeholder (icon + title + optional hint + optional action button).
// Returns true when the optional action button was clicked.
bool EmptyState(Icon icon, const char* title, const char* hint = nullptr,
                const char* buttonLabel = nullptr, const char* id = "##empty_state");

// Modal confirmation dialog. Call ImGui::OpenPopup(id) to open it; returns true on confirm.
bool ConfirmModal(const char* id, const char* title, const char* message,
                  const char* confirmLabel, const char* cancelLabel, bool danger = false);

} // namespace ge::editor::ui
