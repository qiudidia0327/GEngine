#pragma once

#include "editor/shortcuts/ShortcutManager.h"
#include "editor/undo/UndoStack.h"
#include "log/Logger.h"

#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace ge {
class Application;
class SceneModule;
class ScriptModule;
class Node;
} // namespace ge

namespace ge::ai {
class AiRuntime;
}

namespace ge::editor {

class SceneEditor;

enum class Workspace : int {
    Scene = 0,
    Scene2D = 1,
    Scene3D = 2,
    Blueprint = 3,
    Script = 4,
    AI = 5,
    Count = 6,
};

enum class PlayState : int {
    Stopped = 0,
    Playing = 1,
    Paused = 2,
};

const char* WorkspaceKey(Workspace workspace); // i18n key "ws.*"
const char* PlayStateKey(PlayState state);     // i18n key "state.*"

struct LogRecord {
    log::Level level = log::Level::Info;
    int code = 0;
    std::string module;
    std::string message;
    std::string raw;
};

// Shared editor state passed to all panels.
struct EditorContext {
    Application* app = nullptr;
    SceneModule* sceneModule = nullptr;
    ScriptModule* scriptModule = nullptr;

    UndoStack undo;
    ShortcutManager shortcuts;

    Workspace workspace = Workspace::Scene;
    PlayState playState = PlayState::Stopped;
    Node* selectedNode = nullptr;
    std::string selectedAssetPath;

    bool showShortcutsWindow = false;
    bool showAboutWindow = false;
    bool showProjectWizard = false;
    bool showImportWizard = false;
    bool showExportDialog = false;
    bool showOnboarding = false;
    bool showAiConnect = false;
    bool showImGuiMetrics = false;
    std::string importAssetPath; // optional seed path for the import wizard
    bool gizmoSnap = false;
    int gizmoMode = 1; // 0 select, 1 move, 2 rotate, 3 scale
    std::string statusMessage;

    // Output/debug log buffer (fed by the Logger sink).
    mutable std::mutex logMutex;
    std::vector<LogRecord> logs;
    static constexpr size_t kMaxLogRecords = 1000;

    // Workspace content hooks installed by editors (blueprint / code / scene / AI panels).
    std::function<void(EditorContext&)> workspaceContent[static_cast<int>(Workspace::Count)];

    // Workspace editor hooks (code editor / scene editor / AI panel).
    // Undo/redo shortcut hook: returns true when the active workspace editor consumed it.
    std::function<bool(bool redo)> undoHandler;
    // Scene editor (stage 12) owning hierarchy/inspector/viewport edits.
    SceneEditor* sceneEditor = nullptr;
    // Called when Play/Stop reloads the scene so editors drop stale node references.
    std::function<void()> onSceneReset;
    // Opens a script file in the built-in code editor (File System panel double click).
    std::function<bool(const std::string& path)> openScriptFile;
    // Opens a .gebp blueprint file in the blueprint editor workspace.
    std::function<bool(const std::string& path)> openBlueprintFile;
    // Jumps to a script error location (Output panel double click).
    std::function<bool(const std::string& path, int line, const std::string& message)>
        jumpToScriptLocation;
    // AI runtime owned by EditorWorkspaceModule (null when GE_ENABLE_AI is off / headless).
    ge::ai::AiRuntime* aiRuntime = nullptr;
    // UI scale derived from the display DPI (1.0 = 96 dpi). Used for toolbar/status metrics.
    float uiScale = 1.0f;
    // Opens another project (validated project.geproj) and reloads scene/resources in-process.
    std::function<bool(const std::string& projectDir)> openProject;

    void AddLog(log::Level level, int code, const std::string& module, const std::string& message,
                const std::string& raw);
    void ClearLogs();
    size_t RecentErrorCount(size_t maxRecords = 200) const;

    void SetWorkspace(Workspace w);
    // Play controls (toolbar buttons, menu items and shortcuts all go through these).
    void Play();
    void PauseResume();
    void Stop();
};

} // namespace ge::editor
