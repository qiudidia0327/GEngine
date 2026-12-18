#pragma once

#include "imgui.h"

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
};

void DrawIcon(ImDrawList* dl, Icon icon, const ImVec2& center, float size, ImU32 color);

ImU32 ColorU32(const ImVec4& c, float alphaOverride = -1.0f);

// Modern custom-drawn buttons (rounded card style, hover/active/primary/danger variants).
// `size.y <= 0` uses the current ImGui frame height.
bool IconTextButton(const char* id, Icon icon, const char* label, const ImVec2& size,
                    bool active = false, bool primary = false, bool danger = false,
                    const char* tooltip = nullptr);

bool IconOnlyButton(const char* id, Icon icon, const ImVec2& size, bool active = false,
                    const char* tooltip = nullptr, bool primary = false);

} // namespace ge::editor::ui
