#pragma once

#include <string>

namespace ge::editor {

struct EditorContext;

// Dockable AI assistant panel (window "AI 助手" / panel.ai) and Workspace::AI content.
// Both views share the same AiRuntime state (chat history, proposals, config).
void DrawAiPanel(EditorContext& ctx);
void DrawAiWorkspace(EditorContext& ctx);
// Floating connection wizard window (stage 18): provider presets, API key, async test,
// advanced settings and external IDE bridge instructions. Drawn once per frame by the shell.
void DrawAiConnectWindow(EditorContext& ctx);

// "Send this error to AI" (Output panel context menu). Returns false when AI is not active.
bool SendLogToAi(EditorContext& ctx, const std::string& logLine);

} // namespace ge::editor
