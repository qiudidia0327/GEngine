#pragma once

#include "core/IModule.h"
#include "editor/shell/EditorContext.h"

struct ImGuiViewport;

namespace ge {

class Application;

namespace editor {

// Godot-4 style editor shell: main menu bar, workspace toolbar with Play controls, docking
// layout (Scene Tree + FileSystem left, Inspector right, Output/Debugger bottom, central
// workspace), Godot dark theme and floating help windows.
// Headless/agent runs never initialize ImGui (the shell stays inactive).
class EditorShell : public IModule {
public:
    const char* Name() const override { return "EditorShell"; }

    bool OnInitialize(Application& app) override;
    void OnShutdown() override;
    void OnUpdate(float dt) override;
    void OnRender(float dt) override;

    bool IsActive() const { return m_active; }
    EditorContext& Context() { return m_ctx; }
    const EditorContext& Context() const { return m_ctx; }

    // Allows later modules (scene editor, blueprint editor, ...) to register save handlers.
    // Handlers return true when they consumed the save (e.g. the active workspace was theirs).
    using SaveHandler = std::function<bool(EditorContext&, bool saveAs)>;
    void AddSaveHandler(SaveHandler handler) { m_saveHandlers.push_back(std::move(handler)); }

private:
    void RegisterShortcuts();
    void BuildDefaultLayout(unsigned int dockId, const ImGuiViewport* viewport);
    void DrawMainMenuBar();
    void DrawToolbar(const ImGuiViewport* viewport, float topOffset, float height);
    void DrawDockHost(const ImGuiViewport* viewport, float topOffset, float statusHeight);
    void DrawWorkspace();
    void DrawStatusBar(const ImGuiViewport* viewport, float statusHeight);

    EditorContext m_ctx;
    bool m_active = false;
    bool m_showWelcome = false;
    bool m_layoutBuilt = false;
    std::vector<SaveHandler> m_saveHandlers;
    bool RequestSave(bool saveAs);
};

// Registers the editor shell module on an Application.
void RegisterEditorShell(Application& app);

} // namespace editor
} // namespace ge
