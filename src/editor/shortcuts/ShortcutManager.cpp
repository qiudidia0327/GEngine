#include "editor/shortcuts/ShortcutManager.h"

#include "editor/i18n/I18n.h"
#include "platform/FileSystem.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace ge::editor {

namespace {

struct KeyNameEntry {
    ImGuiKey key;
    const char* name;
};

const KeyNameEntry kKeyNames[] = {
    {ImGuiKey_A, "A"}, {ImGuiKey_B, "B"}, {ImGuiKey_C, "C"}, {ImGuiKey_D, "D"},
    {ImGuiKey_E, "E"}, {ImGuiKey_F, "F"}, {ImGuiKey_G, "G"}, {ImGuiKey_H, "H"},
    {ImGuiKey_I, "I"}, {ImGuiKey_J, "J"}, {ImGuiKey_K, "K"}, {ImGuiKey_L, "L"},
    {ImGuiKey_M, "M"}, {ImGuiKey_N, "N"}, {ImGuiKey_O, "O"}, {ImGuiKey_P, "P"},
    {ImGuiKey_Q, "Q"}, {ImGuiKey_R, "R"}, {ImGuiKey_S, "S"}, {ImGuiKey_T, "T"},
    {ImGuiKey_U, "U"}, {ImGuiKey_V, "V"}, {ImGuiKey_W, "W"}, {ImGuiKey_X, "X"},
    {ImGuiKey_Y, "Y"}, {ImGuiKey_Z, "Z"},
    {ImGuiKey_0, "0"}, {ImGuiKey_1, "1"}, {ImGuiKey_2, "2"}, {ImGuiKey_3, "3"},
    {ImGuiKey_4, "4"}, {ImGuiKey_5, "5"}, {ImGuiKey_6, "6"}, {ImGuiKey_7, "7"},
    {ImGuiKey_8, "8"}, {ImGuiKey_9, "9"},
    {ImGuiKey_F1, "F1"}, {ImGuiKey_F2, "F2"}, {ImGuiKey_F3, "F3"}, {ImGuiKey_F4, "F4"},
    {ImGuiKey_F5, "F5"}, {ImGuiKey_F6, "F6"}, {ImGuiKey_F7, "F7"}, {ImGuiKey_F8, "F8"},
    {ImGuiKey_F9, "F9"}, {ImGuiKey_F10, "F10"}, {ImGuiKey_F11, "F11"}, {ImGuiKey_F12, "F12"},
    {ImGuiKey_Space, "Space"}, {ImGuiKey_Slash, "Slash"}, {ImGuiKey_Delete, "Delete"},
    {ImGuiKey_Escape, "Escape"}, {ImGuiKey_Enter, "Enter"}, {ImGuiKey_Tab, "Tab"},
    {ImGuiKey_Backspace, "Backspace"},
};

ImGuiKey KeyFromName(const std::string& name) {
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const auto& e : kKeyNames) {
        std::string entry = e.name;
        std::transform(entry.begin(), entry.end(), entry.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == entry) return e.key;
    }
    return ImGuiKey_None;
}

std::string KeyToName(ImGuiKey key) {
    for (const auto& e : kKeyNames) {
        if (key == e.key) return e.name;
    }
    return "None";
}

ShortcutDef Def(const char* id, const std::string& name, const char* panel, ImGuiKey key,
                bool ctrl, bool shift = false, bool alt = false) {
    ShortcutDef d;
    d.id = id;
    d.name = name;
    d.panel = panel;
    d.defaultBinding.key = key;
    d.defaultBinding.ctrl = ctrl;
    d.defaultBinding.shift = shift;
    d.defaultBinding.alt = alt;
    return d;
}

} // namespace

std::string ShortcutBinding::ToString() const {
    std::string s;
    if (ctrl) s += "Ctrl+";
    if (shift) s += "Shift+";
    if (alt) s += "Alt+";
    s += KeyToName(key);
    return s;
}

ShortcutBinding ShortcutBinding::Parse(const std::string& text) {
    ShortcutBinding b;
    std::string token;
    std::stringstream ss(text);
    while (std::getline(ss, token, '+')) {
        std::string lower = token;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == "ctrl" || lower == "control") {
            b.ctrl = true;
        } else if (lower == "shift") {
            b.shift = true;
        } else if (lower == "alt") {
            b.alt = true;
        } else if (!token.empty()) {
            b.key = KeyFromName(token);
        }
    }
    return b;
}

ShortcutManager::ShortcutManager() = default;

void ShortcutManager::RegisterDefaults() {
    // Table 4.8 of the design document (Godot-style shortcuts).
    Register(Def("save", tr("shortcut.save"), "global", ImGuiKey_S, true));
    Register(Def("save_as", tr("shortcut.save_as"), "global", ImGuiKey_S, true, true));
    Register(Def("undo", tr("shortcut.undo"), "global", ImGuiKey_Z, true));
    Register(Def("redo", tr("shortcut.redo"), "global", ImGuiKey_Y, true));
    Register(Def("duplicate", tr("shortcut.duplicate"), "scene", ImGuiKey_D, true));
    Register(Def("delete_selection", tr("shortcut.delete_selection"), "scene", ImGuiKey_Delete,
                 false));
    Register(Def("rename_node", tr("shortcut.rename_node"), "scene_tree", ImGuiKey_F2, false));
    Register(Def("play", tr("shortcut.play"), "global", ImGuiKey_F5, false));
    Register(Def("stop", tr("shortcut.stop"), "global", ImGuiKey_F6, false));
    Register(Def("pause", tr("shortcut.pause"), "global", ImGuiKey_F7, false));
    Register(Def("new", tr("shortcut.new"), "global", ImGuiKey_N, true));
    Register(Def("open", tr("shortcut.open"), "global", ImGuiKey_O, true));
    Register(Def("find", tr("shortcut.find"), "script", ImGuiKey_F, true));
    Register(Def("goto_line", tr("shortcut.goto_line"), "script", ImGuiKey_G, true));
    Register(Def("toggle_comment", tr("shortcut.toggle_comment"), "script", ImGuiKey_Slash, true));
    Register(Def("autocomplete", tr("shortcut.autocomplete"), "script", ImGuiKey_Space, true));
    Register(Def("gizmo_select", tr("shortcut.gizmo_select"), "viewport", ImGuiKey_Q, false));
    Register(Def("gizmo_move", tr("shortcut.gizmo_move"), "viewport", ImGuiKey_W, false));
    Register(Def("gizmo_rotate", tr("shortcut.gizmo_rotate"), "viewport", ImGuiKey_E, false));
    Register(Def("gizmo_scale", tr("shortcut.gizmo_scale"), "viewport", ImGuiKey_R, false));
    Register(Def("focus_selected", tr("shortcut.focus_selected"), "viewport", ImGuiKey_F, false));
    Register(Def("search_global", tr("shortcut.search_global"), "global", ImGuiKey_F, true, true));
    Register(Def("workspace_1", tr("shortcut.workspace_1"), "global", ImGuiKey_1, true));
    Register(Def("workspace_2", tr("shortcut.workspace_2"), "global", ImGuiKey_2, true));
    Register(Def("workspace_3", tr("shortcut.workspace_3"), "global", ImGuiKey_3, true));
    Register(Def("workspace_4", tr("shortcut.workspace_4"), "global", ImGuiKey_4, true));
    Register(Def("workspace_5", tr("shortcut.workspace_5"), "global", ImGuiKey_5, true));
    Register(Def("workspace_6", tr("shortcut.workspace_6"), "global", ImGuiKey_6, true));
}

void ShortcutManager::Register(const ShortcutDef& def, std::function<void()> action) {
    if (def.id.empty()) return;
    for (auto& existing : m_shortcuts) {
        if (existing.def.id == def.id) {
            existing.def = def;
            existing.binding = def.defaultBinding;
            if (action) existing.action = std::move(action);
            return;
        }
    }
    Shortcut s;
    s.def = def;
    s.binding = def.defaultBinding;
    s.action = std::move(action);
    m_shortcuts.push_back(std::move(s));
}

void ShortcutManager::SetAction(const std::string& id, std::function<void()> action) {
    if (Shortcut* s = FindMutable(id)) s->action = std::move(action);
}

const Shortcut* ShortcutManager::Find(const std::string& id) const {
    for (const auto& s : m_shortcuts) {
        if (s.def.id == id) return &s;
    }
    return nullptr;
}

Shortcut* ShortcutManager::FindMutable(const std::string& id) {
    for (auto& s : m_shortcuts) {
        if (s.def.id == id) return &s;
    }
    return nullptr;
}

bool ShortcutManager::Rebind(const std::string& id, const ShortcutBinding& binding) {
    if (!binding.IsValid()) return false;
    Shortcut* s = FindMutable(id);
    if (s == nullptr) return false;
    s->binding = binding;
    return true;
}

void ShortcutManager::ResetToDefaults() {
    for (auto& s : m_shortcuts) s.binding = s.def.defaultBinding;
}

std::vector<std::string> ShortcutManager::FindConflicts() const {
    std::vector<std::string> conflicting;
    auto contextsOverlap = [](const std::string& a, const std::string& b) {
        return a == b || a == "global" || b == "global";
    };
    for (size_t i = 0; i < m_shortcuts.size(); ++i) {
        for (size_t j = i + 1; j < m_shortcuts.size(); ++j) {
            if (m_shortcuts[i].binding != m_shortcuts[j].binding) continue;
            if (!contextsOverlap(m_shortcuts[i].def.panel, m_shortcuts[j].def.panel)) continue;
            if (std::find(conflicting.begin(), conflicting.end(), m_shortcuts[i].def.id) ==
                conflicting.end()) {
                conflicting.push_back(m_shortcuts[i].def.id);
            }
            if (std::find(conflicting.begin(), conflicting.end(), m_shortcuts[j].def.id) ==
                conflicting.end()) {
                conflicting.push_back(m_shortcuts[j].def.id);
            }
        }
    }
    return conflicting;
}

bool ShortcutManager::IsConflicting(const std::string& id) const {
    const auto conflicts = FindConflicts();
    return std::find(conflicts.begin(), conflicts.end(), id) != conflicts.end();
}

bool ShortcutManager::SaveToFile(const std::string& path) const {
    nlohmann::json doc;
    doc["shortcuts"] = nlohmann::json::object();
    for (const auto& s : m_shortcuts) {
        if (s.binding != s.def.defaultBinding) {
            doc["shortcuts"][s.def.id] = s.binding.ToString();
        }
    }
    // Preserve other user settings stored in the same file (e.g. first-run guide state).
    nlohmann::json merged = nlohmann::json::object();
    std::string existing;
    if (fs::Exists(path) && fs::ReadTextFile(path, existing)) {
        nlohmann::json parsed = nlohmann::json::parse(existing, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) merged = parsed;
    }
    merged["shortcuts"] = doc["shortcuts"];
    return fs::WriteTextFile(path, merged.dump(2));
}

bool ShortcutManager::LoadFromFile(const std::string& path) {
    std::string text;
    if (!fs::Exists(path) || !fs::ReadTextFile(path, text)) return false;
    nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return false;
    ResetToDefaults();
    if (doc.contains("shortcuts") && doc["shortcuts"].is_object()) {
        for (auto it = doc["shortcuts"].begin(); it != doc["shortcuts"].end(); ++it) {
            if (!it.value().is_string()) continue;
            const ShortcutBinding binding = ShortcutBinding::Parse(it.value().get<std::string>());
            if (binding.IsValid()) Rebind(it.key(), binding);
        }
    }
    return true;
}

bool ShortcutManager::Trigger(const std::string& id) {
    Shortcut* s = FindMutable(id);
    if (s == nullptr || !s->action) return false;
    s->action();
    return true;
}

void ShortcutManager::Process() {
    if (!ImGui::GetCurrentContext()) return;
    if (m_captureMode) return;
    ImGuiIO& io = ImGui::GetIO();
    for (auto& s : m_shortcuts) {
        // The scene workspaces host both the viewport and the scene tree, so shortcuts scoped to
        // "viewport"/"scene_tree" stay active whenever a scene workspace owns the focus.
        const bool sceneWorkspace = m_focusedPanel == "scene" || m_focusedPanel == "scene2d" ||
                                    m_focusedPanel == "scene3d";
        const bool contextMatches =
            s.def.panel == "global" || s.def.panel == m_focusedPanel ||
            (sceneWorkspace && (s.def.panel == "viewport" || s.def.panel == "scene_tree"));
        if (!contextMatches) continue;
        if (!s.action) continue;
        const ShortcutBinding& b = s.binding;
        // Single-key shortcuts must not fire while typing in a text field.
        if (!b.ctrl && !b.alt && io.WantTextInput) continue;
        if (io.KeyCtrl != b.ctrl || io.KeyShift != b.shift || io.KeyAlt != b.alt) continue;
        if (ImGui::IsKeyPressed(b.key, false)) {
            s.action();
        }
    }
}

bool ShortcutManager::PollPressedKey(ShortcutBinding& out, bool& cancel) {
    cancel = false;
    if (!ImGui::GetCurrentContext()) return false;
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        cancel = true;
        return false;
    }
    for (const auto& e : kKeyNames) {
        if (e.key == ImGuiKey_Escape) continue;
        if (!ImGui::IsKeyPressed(e.key, false)) continue;
        out.key = e.key;
        out.ctrl = io.KeyCtrl;
        out.shift = io.KeyShift;
        out.alt = io.KeyAlt;
        return true;
    }
    return false;
}

} // namespace ge::editor
