#pragma once

#include "imgui.h"

#include <functional>
#include <string>
#include <vector>

namespace ge::editor {

struct ShortcutBinding {
    ImGuiKey key = ImGuiKey_None;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;

    bool IsValid() const { return key != ImGuiKey_None; }
    bool operator==(const ShortcutBinding& o) const {
        return key == o.key && ctrl == o.ctrl && shift == o.shift && alt == o.alt;
    }
    bool operator!=(const ShortcutBinding& o) const { return !(*this == o); }
    // Human readable form, e.g. "Ctrl+Shift+S" (round-trips through Parse()).
    std::string ToString() const;
    static ShortcutBinding Parse(const std::string& text);
};

struct ShortcutDef {
    std::string id;
    std::string name;         // display name in help / settings
    std::string panel;        // "global" or a focus context ("script", "viewport", ...)
    ShortcutBinding defaultBinding;
};

struct Shortcut {
    ShortcutDef def;
    ShortcutBinding binding;
    std::function<void()> action;
};

// Central shortcut registry (bilingual help panel, rebinding with persistence and conflict
// detection). All editor shortcuts are registered here (see docs/shortcuts.md).
class ShortcutManager {
public:
    ShortcutManager();

    // Registers the default shortcut table from the design spec (section 4.8).
    void RegisterDefaults();
    void Register(const ShortcutDef& def, std::function<void()> action = {});
    void SetAction(const std::string& id, std::function<void()> action);

    const Shortcut* Find(const std::string& id) const;
    Shortcut* FindMutable(const std::string& id);
    const std::vector<Shortcut>& All() const { return m_shortcuts; }

    // Rebind a shortcut. Returns false (and leaves the binding unchanged) when the id is
    // unknown or the binding is invalid. Conflicts are reported via FindConflicts().
    bool Rebind(const std::string& id, const ShortcutBinding& binding);
    void ResetToDefaults();

    // Ids of shortcuts that collide (same binding in overlapping focus context).
    std::vector<std::string> FindConflicts() const;
    bool IsConflicting(const std::string& id) const;

    // Persistence of user overrides (user_settings.json).
    bool SaveToFile(const std::string& path) const;
    bool LoadFromFile(const std::string& path);

    // Invokes the shortcut action by id (used by menu items and tests).
    bool Trigger(const std::string& id);

    // Current focus context for non-global shortcuts ("script", "viewport", ...).
    void SetFocusedPanel(const std::string& panel) { m_focusedPanel = panel; }
    const std::string& FocusedPanel() const { return m_focusedPanel; }

    // Polls ImGui input and triggers matching shortcuts. Call once per frame (GUI only).
    void Process();

    // While capture mode is on, Process() does nothing (the settings window is recording a
    // new key combo). Escape always cancels the capture, not binds it.
    void SetCaptureMode(bool capturing) { m_captureMode = capturing; }
    bool IsCaptureMode() const { return m_captureMode; }
    // Builds a binding from the keyboard state of the current frame using the bindable key table.
    // Returns false when no bindable key was pressed; sets `cancel` when Escape was pressed.
    static bool PollPressedKey(ShortcutBinding& out, bool& cancel);

private:
    std::vector<Shortcut> m_shortcuts;
    std::string m_focusedPanel = "scene";
    bool m_captureMode = false;
};

} // namespace ge::editor
