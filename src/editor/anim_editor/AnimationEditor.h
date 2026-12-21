#pragma once

// GEngine 4.1 动画创作编辑器（Workspace::Animation = 7）。
// EditorModules.cpp 在 #if __has_include("editor/anim_editor/AnimationEditor.h") 时
// 调用 ge::editor::RegisterAnimationWorkspace(EditorShell&) 安装工作区内容与保存处理器。

namespace ge::editor {

class EditorShell;

// 安装动画编辑器工作区：ctx.workspaceContent[Animation] + shell.AddSaveHandler。
void RegisterAnimationWorkspace(EditorShell& shell);

} // namespace ge::editor
