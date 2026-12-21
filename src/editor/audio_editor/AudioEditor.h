#pragma once

namespace ge::editor {

class EditorShell;

// GEngine 4.0 Sound Lab workspace (Workspace::AudioLab = 8).
// Installs ctx.workspaceContent[AudioLab] and the Ctrl+S save handler.
// Implemented in AudioEditor.cpp; auto-registered by EditorModules.cpp via
// __has_include("editor/audio_editor/AudioEditor.h").
void RegisterAudioWorkspace(EditorShell& shell);

} // namespace ge::editor
