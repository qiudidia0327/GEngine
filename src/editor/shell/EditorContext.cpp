#include "editor/shell/EditorContext.h"

#include "core/Application.h"
#include "scene/SceneModule.h"
#include "scripting/ScriptModule.h"

namespace ge::editor {

const char* WorkspaceKey(Workspace workspace) {
    switch (workspace) {
        case Workspace::Scene: return "ws.scene";
        case Workspace::Scene2D: return "ws.2d";
        case Workspace::Scene3D: return "ws.3d";
        case Workspace::Blueprint: return "ws.blueprint";
        case Workspace::Script: return "ws.script";
        case Workspace::AI: return "ws.ai";
        case Workspace::Sheet: return "ws.sheet";
        case Workspace::Animation: return "ws.animation";
        case Workspace::AudioLab: return "ws.audio";
        case Workspace::TileMap: return "ws.tilemap";
        default: return "ws.scene";
    }
}

const char* PlayStateKey(PlayState state) {
    switch (state) {
        case PlayState::Playing: return "state.playing";
        case PlayState::Paused: return "state.paused";
        default: return "state.stopped";
    }
}

std::string WorkspaceShortcutText(Workspace workspace) {
    const int idx = static_cast<int>(workspace);
    if (idx < 0 || idx >= static_cast<int>(Workspace::Count)) return {};
    // Workspace 0..8 -> Ctrl+1..Ctrl+9; the 10th workspace (TileMap) -> Ctrl+0.
    const char digit = idx < 9 ? static_cast<char>('1' + idx) : '0';
    return std::string("Ctrl+") + digit;
}

void EditorContext::AddLog(log::Level level, int code, const std::string& module,
                           const std::string& message, const std::string& raw) {
    std::lock_guard<std::mutex> lock(logMutex);
    LogRecord rec;
    rec.level = level;
    rec.code = code;
    rec.module = module;
    rec.message = message;
    rec.raw = raw;
    logs.push_back(std::move(rec));
    if (logs.size() > kMaxLogRecords) {
        logs.erase(logs.begin(), logs.begin() + static_cast<std::ptrdiff_t>(logs.size() - kMaxLogRecords));
    }
}

void EditorContext::ClearLogs() {
    std::lock_guard<std::mutex> lock(logMutex);
    logs.clear();
}

size_t EditorContext::RecentErrorCount(size_t maxRecords) const {
    std::lock_guard<std::mutex> lock(logMutex);
    size_t errors = 0;
    const size_t start = logs.size() > maxRecords ? logs.size() - maxRecords : 0;
    for (size_t i = start; i < logs.size(); ++i) {
        if (logs[i].level >= log::Level::Error) ++errors;
    }
    return errors;
}

void EditorContext::SetWorkspace(Workspace w) {
    const int idx = static_cast<int>(w);
    if (idx < 0 || idx >= static_cast<int>(Workspace::Count)) return;
    workspace = w;
}

void EditorContext::Play() {
    if (sceneModule == nullptr) return;
    if (playState == PlayState::Stopped) {
        // Preferred path: open the game in its own OS window (Godot-style "Play in new
        // window"). The editor viewport only draws its own scene preview, so Lua-drawn games
        // (WorldDrawList / HUD) are only visible in the standalone runtime window.
        if (launchGameWindow && !gameWindowActive) {
            if (launchGameWindow()) {
                gameWindowActive = true;
                selectedNode = nullptr;
                if (onSceneReset) onSceneReset();
                playState = PlayState::Playing;
                statusMessage = "Play (game window)";
                return;
            }
            // launchGameWindow() returning false (no runtime binary / embedding requested)
            // falls through to the legacy in-editor simulation below.
        }
        // Fresh run: reload the scene so previous play-session changes are discarded.
        if (scriptModule != nullptr) scriptModule->StopScripts();
        sceneModule->ResetScene();
        sceneModule->SetSimulationEnabled(true);
        sceneModule->SetSimulationPaused(false);
        selectedNode = nullptr;
        if (onSceneReset) onSceneReset();
        playState = PlayState::Playing;
    } else if (playState == PlayState::Paused) {
        PauseResume();
    }
    statusMessage = "Play";
}

void EditorContext::PauseResume() {
    if (sceneModule == nullptr) return;
    if (gameWindowActive) {
        // The standalone game window pauses itself (P key); nothing to toggle from here.
        statusMessage = "Game window runs in its own window (press P in-game to pause)";
        return;
    }
    if (playState == PlayState::Playing) {
        sceneModule->SetSimulationPaused(true);
        playState = PlayState::Paused;
    } else if (playState == PlayState::Paused) {
        sceneModule->SetSimulationPaused(false);
        playState = PlayState::Playing;
    }
}

void EditorContext::Stop() {
    if (sceneModule == nullptr) return;
    if (gameWindowActive) {
        if (closeGameWindow) closeGameWindow();
        gameWindowActive = false;
        sceneModule->SetSimulationPaused(false);
        sceneModule->SetSimulationEnabled(false);
        selectedNode = nullptr;
        playState = PlayState::Stopped;
        statusMessage = "Stop (game window closed)";
        return;
    }
    if (scriptModule != nullptr) scriptModule->StopScripts();
    sceneModule->SetSimulationPaused(false);
    sceneModule->SetSimulationEnabled(false);
    sceneModule->ResetScene();
    selectedNode = nullptr;
    if (onSceneReset) onSceneReset();
    playState = PlayState::Stopped;
    statusMessage = "Stop";
}

void EditorContext::PollPlayState() {
    if (!gameWindowActive) return;
    if (isGameWindowRunning && isGameWindowRunning()) return;
    // The user closed the game window (Alt+F4 / window X): return the editor to Stopped.
    gameWindowActive = false;
    if (sceneModule != nullptr) {
        sceneModule->SetSimulationPaused(false);
        sceneModule->SetSimulationEnabled(false);
    }
    selectedNode = nullptr;
    playState = PlayState::Stopped;
    statusMessage = "Game window closed";
}

} // namespace ge::editor
