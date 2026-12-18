#include "editor/code_editor/MultiTabCodeEditor.h"

#include "core/ErrorCode.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "imgui.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace ge::editor {

namespace {

bool SameScriptPath(const std::string& a, const std::string& b) {
    return fs::Normalize(CodeEditorBuffer::ResolvePath(a)) ==
           fs::Normalize(CodeEditorBuffer::ResolvePath(b));
}

} // namespace

MultiTabCodeEditor::MultiTabCodeEditor() = default;
MultiTabCodeEditor::~MultiTabCodeEditor() = default;

UndoStack& MultiTabCodeEditor::Undo() { return m_undo != nullptr ? *m_undo : m_internalUndo; }

CodeEditor* MultiTabCodeEditor::EditorAt(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) return nullptr;
    return m_tabs[static_cast<size_t>(index)].get();
}

const CodeEditor* MultiTabCodeEditor::EditorAt(int index) const {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) return nullptr;
    return m_tabs[static_cast<size_t>(index)].get();
}

CodeEditor* MultiTabCodeEditor::OpenFile(const std::string& path, bool activate) {
    const std::string norm = fs::Normalize(path);
    if (norm.empty()) return nullptr;
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        if (SameScriptPath(m_tabs[static_cast<size_t>(i)]->Buffer().path, norm)) {
            if (activate) SetActiveTab(i);
            return m_tabs[static_cast<size_t>(i)].get();
        }
    }
    auto editor = std::make_unique<CodeEditor>(norm);
    if (!editor->LoadFromFile(norm)) return nullptr;
    editor->onProgrammaticEdit = [this](CodeEditor& ed, const std::string& description) {
        FlushCheckpoint(ed, description);
    };
    m_tabs.push_back(std::move(editor));
    const int index = static_cast<int>(m_tabs.size()) - 1;
    if (activate) {
        if (m_active >= 0 && m_active < index) {
            if (CodeEditor* prev = ActiveEditor()) FlushCheckpoint(*prev, "Edit Script");
        }
        m_active = index;
        m_pendingSelectTab = index;
    }
    return m_tabs.back().get();
}

CodeEditor* MultiTabCodeEditor::NewScript(const std::string& name, const std::string& content) {
    std::string rel = fs::Normalize(name);
    if (rel.empty()) {
        do {
            ++m_untitledCounter;
            rel = "assets/scripts/untitled_" + std::to_string(m_untitledCounter) + ".gelua";
        } while ([this, &rel]() {
            for (const auto& tab : m_tabs) {
                if (SameScriptPath(tab->Buffer().path, rel)) return true;
            }
            return false;
        }());
    } else if (rel.find('/') == std::string::npos && rel.find('\\') == std::string::npos) {
        rel = "assets/scripts/" + rel;
        if (fs::Extension(rel).empty()) rel += ".gelua";
    }
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        if (SameScriptPath(m_tabs[static_cast<size_t>(i)]->Buffer().path, rel)) {
            SetActiveTab(i);
            return m_tabs[static_cast<size_t>(i)].get();
        }
    }
    auto editor = std::make_unique<CodeEditor>(rel);
    editor->Buffer().text = content;
    editor->Buffer().savedText = content;
    editor->Buffer().isNew = true;
    editor->SetText(content);
    editor->SetCheckpointText(content);
    editor->onProgrammaticEdit = [this](CodeEditor& ed, const std::string& description) {
        FlushCheckpoint(ed, description);
    };
    m_tabs.push_back(std::move(editor));
    const int index = static_cast<int>(m_tabs.size()) - 1;
    if (m_active >= 0) {
        if (CodeEditor* prev = ActiveEditor()) FlushCheckpoint(*prev, "Edit Script");
    }
    m_active = index;
    m_pendingSelectTab = index;
    return m_tabs.back().get();
}

bool MultiTabCodeEditor::CloseTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) return false;
    CodeEditorBuffer* buffer = &m_tabs[static_cast<size_t>(index)]->Buffer();
    FlushCheckpoint(*m_tabs[static_cast<size_t>(index)], "Edit Script");
    // Drop history entries referencing the closed document so Undo/Redo can never touch it.
    Undo().RemoveIf([buffer](const ICommand& cmd) {
        const auto* edit = dynamic_cast<const ScriptEditCommand*>(&cmd);
        return edit != nullptr && edit->Buffer() == buffer;
    });
    m_tabs.erase(m_tabs.begin() + index);
    if (m_tabs.empty()) {
        m_active = -1;
        m_pendingSelectTab = -1;
    } else {
        m_active = std::min(index, static_cast<int>(m_tabs.size()) - 1);
        m_pendingSelectTab = m_active;
    }
    return true;
}

void MultiTabCodeEditor::SetActiveTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
    if (index == m_active) return;
    if (CodeEditor* prev = ActiveEditor()) FlushCheckpoint(*prev, "Edit Script");
    m_active = index;
    m_pendingSelectTab = index;
}

void MultiTabCodeEditor::CloseAll() {
    Undo().RemoveIf([](const ICommand& cmd) {
        return dynamic_cast<const ScriptEditCommand*>(&cmd) != nullptr;
    });
    m_tabs.clear();
    m_active = -1;
    m_pendingSelectTab = -1;
}

bool MultiTabCodeEditor::HasDirtyTabs() const {
    for (const auto& tab : m_tabs) {
        if (tab->Buffer().IsDirty()) return true;
    }
    return false;
}

std::vector<std::string> MultiTabCodeEditor::ListProjectScripts() const {
    // Scan only <ProjectRoot>/assets (never the whole repo) and compute relative paths by string.
    const std::string base = fs::Normalize(fs::Absolute(paths::ProjectRoot()));
    const std::string assetsDir = fs::JoinPath(base, "assets");
    std::vector<std::string> out;
    if (!fs::IsDirectory(assetsDir)) return out;
    for (const auto& file : fs::ListDirectory(assetsDir, true, ".gelua")) {
        const std::string abs = fs::Normalize(fs::Absolute(file));
        if (abs.size() <= base.size() + 1) continue;
        out.push_back(abs.substr(base.size() + 1));
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool MultiTabCodeEditor::FlushCheckpoint(CodeEditor& editor, const std::string& description) {
    editor.SyncFromWidget();
    CodeEditorBuffer& buffer = editor.Buffer();
    if (buffer.text == editor.CheckpointText()) return false;
    const std::string oldText = editor.CheckpointText();
    const std::string newText = buffer.text;
    CodeEditor* editorPtr = &editor;
    const std::string name = description + " - " + buffer.DisplayName();
    Undo().PushExecuted(std::make_unique<ScriptEditCommand>(
        &buffer, oldText, newText, name, [editorPtr]() {
            editorPtr->SyncWidgetFromBuffer();
            editorPtr->SetCheckpointText(editorPtr->Buffer().text);
        }));
    editor.SetCheckpointText(newText);
    return true;
}

bool MultiTabCodeEditor::UndoRedo(bool redo) {
    CodeEditor* editor = ActiveEditor();
    if (editor == nullptr) return false;
    editor->SuppressInputThisFrame();
    if (!redo) {
        FlushCheckpoint(*editor, "Edit Script");
        if (!Undo().Undo()) {
            m_status = "Nothing to undo";
            return true;
        }
        m_status = "Undo";
        return true;
    }
    if (!Undo().Redo()) {
        m_status = "Nothing to redo";
        return true;
    }
    m_status = "Redo";
    return true;
}

bool MultiTabCodeEditor::SaveEditor(CodeEditor& editor) {
    editor.SyncFromWidget();
    FlushCheckpoint(editor, "Edit Script");
    if (!editor.SaveToFile()) {
        m_status = "Save failed: " + editor.Buffer().DisplayName();
        GE_ERRORF("code-editor", ErrorCode::FileWriteFailed, "Failed to save script '%s'",
                  editor.Buffer().path.c_str());
        return false;
    }
    editor.SetCheckpointText(editor.Buffer().text);
    if (editor.HasSyntaxError()) {
        m_status = "Saved with syntax error at line " + std::to_string(editor.LastErrorLine());
        return true;
    }
    if (m_onSaved) m_onSaved(editor.Buffer().path);
    m_status = "Saved " + editor.Buffer().DisplayName();
    return true;
}

bool MultiTabCodeEditor::SaveActive() {
    CodeEditor* editor = ActiveEditor();
    if (editor == nullptr) return false;
    return SaveEditor(*editor);
}

bool MultiTabCodeEditor::ReloadIfOpen(const std::string& path) {
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        CodeEditor* editor = m_tabs[static_cast<size_t>(i)].get();
        if (!SameScriptPath(editor->Buffer().path, path)) continue;
        const std::string abs = CodeEditorBuffer::ResolvePath(editor->Buffer().path);
        return editor->LoadFromFile(abs);
    }
    return false;
}

bool MultiTabCodeEditor::ShowError(const std::string& path, int line, const std::string& message) {
    if (path.empty() || line <= 0) return false;
    CodeEditor* editor = OpenFile(path, true);
    if (editor == nullptr) return false;
    if (!message.empty()) editor->AddErrorMarker(line, message);
    editor->GoToLine(line);
    return true;
}

bool MultiTabCodeEditor::JumpToLogLine(const std::string& logText) {
    ScriptErrorLocation loc;
    if (!ParseScriptErrorLocation(logText, loc)) return false;
    return ShowError(loc.path, loc.line, loc.message);
}

void MultiTabCodeEditor::DrawTabBar() {
    if (m_tabs.empty()) return;
    if (!ImGui::BeginTabBar("##script_tabs", ImGuiTabBarFlags_AutoSelectNewTabs)) return;
    int closeIndex = -1;
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        CodeEditor* tab = m_tabs[static_cast<size_t>(i)].get();
        std::string label = tab->Buffer().DisplayName();
        if (tab->Buffer().IsDirty()) label += " *";
        label += "###script_tab_" + std::to_string(reinterpret_cast<uintptr_t>(tab));
        ImGuiTabItemFlags flags = 0;
        if (i == m_pendingSelectTab) flags |= ImGuiTabItemFlags_SetSelected;
        bool open = true;
        if (ImGui::BeginTabItem(label.c_str(), &open, flags)) {
            if (m_active != i) {
                if (CodeEditor* prev = ActiveEditor()) FlushCheckpoint(*prev, "Edit Script");
                m_active = i;
            }
            ImGui::EndTabItem();
        }
        if (!open) closeIndex = i;
    }
    m_pendingSelectTab = -1;
    ImGui::EndTabBar();
    if (closeIndex >= 0) CloseTab(closeIndex);
}

void MultiTabCodeEditor::DrawToolbar(EditorContext& ctx) {
    if (ImGui::Button(tr("script.new").c_str())) {
        NewScript();
    }
    ImGui::SameLine();
    CodeEditor* editor = ActiveEditor();
    ImGui::BeginDisabled(editor == nullptr);
    if (ImGui::Button(tr("script.save").c_str())) {
        SaveActive();
        ctx.statusMessage = m_status;
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("script.find_btn").c_str())) {
        if (editor != nullptr) editor->SuppressInputThisFrame();
        OpenFindBar();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("script.comment").c_str())) {
        if (editor != nullptr) {
            editor->SuppressInputThisFrame();
            editor->ToggleLineComment();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("script.complete").c_str())) {
        if (editor != nullptr) {
            editor->SuppressInputThisFrame();
            editor->OpenCompletion(true);
        }
    }
    ImGui::EndDisabled();
    if (!m_status.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", m_status.c_str());
    }
}

void MultiTabCodeEditor::DrawFindBar(CodeEditor& editor) {
    ImGui::PushID("find_bar");
    ImGui::SetNextItemWidth(170.0f);
    ImGui::InputTextWithHint("##find", tr("script.find").c_str(), m_findText,
                             sizeof(m_findText));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(170.0f);
    ImGui::InputTextWithHint("##replace", tr("script.replace").c_str(), m_replaceText,
                             sizeof(m_replaceText));
    ImGui::SameLine();
    ImGui::Checkbox("Aa", &m_findCaseSensitive);
    ImGui::SameLine();
    if (ImGui::Button(tr("script.find_next").c_str())) {
        editor.FindNext(m_findText, m_findCaseSensitive);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("script.replace_one").c_str())) {
        editor.ReplaceCurrent(m_findText, m_replaceText, m_findCaseSensitive);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("script.replace_all").c_str())) {
        const int count = editor.ReplaceAll(m_findText, m_replaceText, m_findCaseSensitive);
        m_status = std::to_string(count) + " replaced";
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("script.close").c_str())) m_findOpen = false;
    ImGui::PopID();
}

void MultiTabCodeEditor::DrawGotoBar(CodeEditor& editor) {
    ImGui::PushID("goto_bar");
    ImGui::TextUnformatted(tr("script.goto").c_str());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    if (m_gotoLine < 1) m_gotoLine = 1;
    ImGui::InputInt("##goto_line", &m_gotoLine, 1, 10);
    ImGui::SameLine();
    if (ImGui::Button(tr("script.go").c_str()) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
        editor.GoToLine(m_gotoLine);
        m_gotoOpen = false;
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("script.close").c_str())) m_gotoOpen = false;
    ImGui::PopID();
}

void MultiTabCodeEditor::DrawScriptList(EditorContext& ctx) {
    (void)ctx;
    ImGui::TextDisabled("%s", tr("script.files").c_str());
    ImGui::Separator();
    static double s_lastRefresh = -1000.0;
    static std::vector<std::string> s_scripts;
    const double now = ImGui::GetTime();
    if (now - s_lastRefresh > 1.0 || s_lastRefresh < 0.0) {
        s_scripts = ListProjectScripts();
        s_lastRefresh = now;
    }
    const std::vector<std::string>& scripts = s_scripts;
    const CodeEditor* active = ActiveEditor();
    for (const auto& rel : scripts) {
        const bool selected = active != nullptr && SameScriptPath(active->Buffer().path, rel);
        std::string label = rel;
        const std::string prefix = "assets/scripts/";
        if (label.rfind(prefix, 0) == 0) label = label.substr(prefix.size());
        if (ImGui::Selectable(label.c_str(), selected)) {
            OpenFile(rel, true);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", rel.c_str());
    }
    if (scripts.empty()) ImGui::TextDisabled("(.gelua)");
}

void MultiTabCodeEditor::Draw(EditorContext& ctx) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
    ImGui::BeginChild("##script_list", ImVec2(190.0f, 0.0f), true);
    DrawScriptList(ctx);
    ImGui::EndChild();
    ImGui::PopStyleVar();

    ImGui::SameLine();
    ImGui::BeginChild("##script_main", ImVec2(0.0f, 0.0f), false);
    DrawTabBar();
    DrawToolbar(ctx);
    CodeEditor* editor = ActiveEditor();
    if (editor != nullptr) {
        if (m_findOpen) DrawFindBar(*editor);
        else if (m_gotoOpen) DrawGotoBar(*editor);
        editor->DrawContent(ctx);
    } else {
        m_findOpen = false;
        m_gotoOpen = false;
        ImGui::Spacing();
        ImGui::TextWrapped("%s", tr("script.no_open").c_str());
    }
    ImGui::EndChild();
}

} // namespace ge::editor
