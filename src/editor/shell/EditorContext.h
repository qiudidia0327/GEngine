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
    Sheet = 6, // GESheet 事件表：当…就… 表单式逻辑编辑（新手无需蓝图）
    Animation = 7, // GEngine 4.1: 动画编辑器（时间轴 / 关键帧 / 缓动 / 精灵帧与节点属性轨道）
    AudioLab = 8,  // GEngine 4.1: 音效创作编辑器（波形 / 包络 / 频率 / 噪声 / 音序器 / 导出 WAV）
    TileMap = 9,   // GEngine 4.1: 瓦片地图创作器（图块 / 笔刷 / 图层 / 碰撞 / 地图工程浏览）
    Count = 10,
};

enum class PlayState : int {
    Stopped = 0,
    Playing = 1,
    Paused = 2,
};

const char* WorkspaceKey(Workspace workspace); // i18n key "ws.*"
const char* PlayStateKey(PlayState state);     // i18n key "state.*"
// Human-readable default shortcut for a workspace switch: Ctrl+1..Ctrl+9, Ctrl+0 for the 10th.
std::string WorkspaceShortcutText(Workspace workspace);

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
    bool showEditorSettings = false;
    bool showRecoveryDialog = false;
    bool showUpdateDialog = false;
    std::string updateLatestVersion;
    std::string updateNotes;
    std::string updateDownloadUrl;
    std::string recoveryAutosaveDir; // <ProjectRoot>/.autosave holding a crash snapshot
    std::string importAssetPath; // optional seed path for the import wizard
    // Global search (Ctrl+Shift+F): when set the Search panel takes keyboard focus next frame.
    bool focusSearchPanel = false;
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
    // Godot-style separate game window ("Play in new window"): Play() launches the standalone
    // runtime for the current project in its own OS window instead of simulating in-editor
    // (the editor viewport never draws Lua WorldDrawList/HUD output). Installed by
    // EditorWorkspaceModule when a GERuntime binary is available next to the editor.
    std::function<bool()> launchGameWindow;      // false = fall back to in-editor simulation
    std::function<void()> closeGameWindow;       // terminate the game window process
    std::function<bool()> isGameWindowRunning;   // poll: still alive?
    bool gameWindowActive = false;               // true while Play owns an external game window
    // Called once per editor frame: detects a user-closed game window and resets PlayState.
    void PollPlayState();
    // Workspace-aware editing actions (Ctrl+D duplicate, F2 rename) installed by EditorModules.
    std::function<void()> duplicateSelection;
    std::function<void()> renameSelection;
    // Applies a new UI scale (re-runs theme metrics + font atlas) and persists the setting.
    std::function<void(float)> applyUiScale;
    // Applies the current theme (called after toggling light/dark) and persists the setting.
    std::function<void()> applyTheme;
    // Autosave / crash recovery hooks installed by EditorModules (scene + script snapshots).
    std::function<void(const std::string& autosaveDir)> writeAutosave;
    std::function<bool(const std::string& autosaveDir)> recoverAutosave;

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
