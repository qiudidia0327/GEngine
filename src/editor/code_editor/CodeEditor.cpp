#include "editor/code_editor/CodeEditor.h"

#include "core/ErrorCode.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "scripting/LuaVM.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
#include "ai/AiRuntime.h"
#include "editor/code_editor/InlineAi.h"
#endif

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>

namespace ge::editor {

namespace {

ImU32 ToU32(const ImVec4& c, float alphaOverride = -1.0f) {
    auto ch = [](float v) -> unsigned {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<unsigned>(v * 255.0f + 0.5f);
    };
    const float a = alphaOverride >= 0.0f ? alphaOverride : c.w;
    return IM_COL32(ch(c.x), ch(c.y), ch(c.z), ch(a));
}

ImVec4 WithAlpha(const ImVec4& c, float a) { return ImVec4(c.x, c.y, c.z, a); }

bool CharEqual(char a, char b, bool caseSensitive) {
    if (caseSensitive) return a == b;
    return std::tolower(static_cast<unsigned char>(a)) ==
           std::tolower(static_cast<unsigned char>(b));
}

size_t LineColumnToOffset(const std::string& text, int line, int column) {
    if (line < 0 || column < 0) return std::string::npos;
    size_t offset = 0;
    int currentLine = 0;
    while (currentLine < line) {
        const size_t nl = text.find('\n', offset);
        if (nl == std::string::npos) return std::string::npos;
        offset = nl + 1;
        ++currentLine;
    }
    const size_t nl = text.find('\n', offset);
    const size_t lineEnd = (nl == std::string::npos) ? text.size() : nl;
    const size_t pos = offset + static_cast<size_t>(column);
    return pos <= lineEnd ? pos : std::string::npos;
}

} // namespace

CodeEditor::CodeEditor(std::string path) {
    m_buffer.path = fs::Normalize(path);
    m_childId = "##gelua_editor_" + std::to_string(reinterpret_cast<uintptr_t>(this));
    m_editor.SetLanguageDefinition(TextEditor::LanguageDefinition::Lua());
    m_editor.SetTabSize(4);
    m_editor.SetShowWhitespaces(false);
    ApplyPalette();
}

CodeEditor::~CodeEditor() = default;

void CodeEditor::ApplyPalette() {
    // Start from the widget's dark palette and align surfaces with GodotTheme.
    TextEditor::Palette palette = TextEditor::GetDarkPalette();
    using PI = TextEditor::PaletteIndex;
    palette[static_cast<int>(PI::Background)] = ToU32(theme::GodotTheme::BaseColor());
    palette[static_cast<int>(PI::CurrentLineFill)] =
        ToU32(WithAlpha(theme::GodotTheme::PanelHeaderColor(), 0.55f));
    palette[static_cast<int>(PI::CurrentLineFillInactive)] =
        ToU32(WithAlpha(theme::GodotTheme::PanelHeaderColor(), 0.35f));
    palette[static_cast<int>(PI::CurrentLineEdge)] = ToU32(theme::GodotTheme::SeparatorColor());
    palette[static_cast<int>(PI::Selection)] = ToU32(theme::GodotTheme::SelectionColor());
    palette[static_cast<int>(PI::ErrorMarker)] =
        ToU32(WithAlpha(theme::GodotTheme::ErrorColor(), 0.45f));
    palette[static_cast<int>(PI::LineNumber)] = ToU32(theme::GodotTheme::TextDimColor());
    palette[static_cast<int>(PI::Cursor)] = ToU32(theme::GodotTheme::TextColor());
    m_editor.SetPalette(palette);
}

void CodeEditor::SetText(const std::string& text) {
    m_buffer.text = text;
    m_editor.SetText(text);
    ApplyErrorMarkersToWidget();
    m_suppressAutoComplete = true;
}

bool CodeEditor::LoadFromFile(const std::string& path) {
    if (!m_buffer.LoadFromFile(path)) return false;
    m_editor.SetText(m_buffer.text);
    m_checkpointText = m_buffer.text;
    m_syntaxError = false;
    m_lastError.clear();
    m_lastErrorLine = 0;
    ApplyErrorMarkersToWidget();
    CloseCompletion();
    m_suppressAutoComplete = true;
    return true;
}

bool CodeEditor::SaveToFile(const std::string& path) {
    SyncFromWidget();
    if (!path.empty()) m_buffer.path = fs::Normalize(path);
    if (m_buffer.path.empty()) {
        m_lastError = "empty script path";
        m_syntaxError = false;
        return false;
    }
    const std::string abs = CodeEditorBuffer::ResolvePath(m_buffer.path);
    if (!fs::WriteTextFile(abs, m_buffer.text)) {
        m_lastError = "failed to write " + m_buffer.path;
        m_syntaxError = false;
        return false;
    }
    m_buffer.savedText = m_buffer.text;
    m_buffer.isNew = false;
    m_buffer.ClearErrorMarkers();
    m_syntaxError = false;
    m_lastError.clear();
    m_lastErrorLine = 0;
    if (m_buffer.isLua) {
        int line = 0;
        std::string err;
        if (!LuaVM::CheckSyntax(m_buffer.text, "@" + m_buffer.path, line, err)) {
            m_syntaxError = true;
            m_lastErrorLine = line > 0 ? line : 1;
            m_lastError = err;
            m_buffer.SetErrorMarker(m_lastErrorLine, err);
            ApplyErrorMarkersToWidget();
            GE_ERRORF("script-editor", ErrorCode::ScriptCompileFailed, "%s:%d: %s",
                      m_buffer.path.c_str(), m_lastErrorLine, m_lastError.c_str());
            return true;
        }
    }
    ApplyErrorMarkersToWidget();
    return true;
}

void CodeEditor::AddErrorMarker(int line1Based, const std::string& message) {
    if (line1Based <= 0) return;
    m_buffer.SetErrorMarker(line1Based, message);
    ApplyErrorMarkersToWidget();
}

void CodeEditor::ClearErrorMarkers() {
    m_buffer.ClearErrorMarkers();
    ApplyErrorMarkersToWidget();
}

void CodeEditor::ApplyErrorMarkersToWidget() {
    TextEditor::ErrorMarkers markers;
    for (const auto& kv : m_buffer.errorMarkers) markers[kv.first] = kv.second;
    m_editor.SetErrorMarkers(markers);
}

void CodeEditor::GoToLine(int line1Based) {
    const int lineCount = std::max(1, m_editor.GetTotalLines());
    const int line = std::max(1, std::min(line1Based, lineCount));
    const TextEditor::Coordinates pos(line - 1, 0);
    m_editor.SetSelection(pos, pos);
    m_editor.SetCursorPosition(pos);
}

int CodeEditor::CursorLine() const { return m_editor.GetCursorPosition().mLine; }
int CodeEditor::CursorColumn() const { return m_editor.GetCursorPosition().mColumn; }

bool CodeEditor::FindNextMatch(const std::string& text, const std::string& needle, int fromLine,
                               int fromColumn, bool caseSensitive, bool wrap, FindMatch& out) {
    if (needle.empty()) return false;
    size_t offset = 0;
    int line = 0;
    while (line < fromLine) {
        const size_t nl = text.find('\n', offset);
        if (nl == std::string::npos) {
            offset = text.size();
            break;
        }
        offset = nl + 1;
        ++line;
    }
    offset += static_cast<size_t>(std::max(0, fromColumn));
    if (offset > text.size()) offset = text.size();

    const size_t n = needle.size();
    auto matchAt = [&](size_t pos) {
        if (pos + n > text.size()) return false;
        for (size_t i = 0; i < n; ++i) {
            if (!CharEqual(text[pos + i], needle[i], caseSensitive)) return false;
        }
        return true;
    };
    auto locate = [&](size_t pos) {
        int ln = 0;
        size_t lineStart = 0;
        for (size_t i = 0; i < pos; ++i) {
            if (text[i] == '\n') {
                ++ln;
                lineStart = i + 1;
            }
        }
        out.line = ln;
        out.column = static_cast<int>(pos - lineStart);
        out.length = static_cast<int>(n);
    };

    for (size_t pos = offset; pos + n <= text.size(); ++pos) {
        if (matchAt(pos)) {
            locate(pos);
            return true;
        }
    }
    if (wrap) {
        for (size_t pos = 0; pos < offset && pos + n <= text.size(); ++pos) {
            if (matchAt(pos)) {
                locate(pos);
                return true;
            }
        }
    }
    return false;
}

int CodeEditor::ReplaceAllInText(std::string& text, const std::string& needle,
                                 const std::string& replacement, bool caseSensitive) {
    if (needle.empty()) return 0;
    std::string out;
    out.reserve(text.size());
    int count = 0;
    const size_t n = needle.size();
    size_t i = 0;
    while (i < text.size()) {
        bool match = (i + n <= text.size());
        if (match) {
            for (size_t k = 0; k < n; ++k) {
                if (!CharEqual(text[i + k], needle[k], caseSensitive)) {
                    match = false;
                    break;
                }
            }
        }
        if (match) {
            out += replacement;
            i += n;
            ++count;
        } else {
            out += text[i];
            ++i;
        }
    }
    text = out;
    return count;
}

std::string CodeEditor::ToggleCommentLines(const std::string& text, int line) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (true) {
        const size_t nl = text.find('\n', start);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    if (line < 0 || line >= static_cast<int>(lines.size())) return text;

    std::string& raw = lines[static_cast<size_t>(line)];
    const bool hasCR = !raw.empty() && raw.back() == '\r';
    std::string body = hasCR ? raw.substr(0, raw.size() - 1) : raw;
    size_t indent = 0;
    while (indent < body.size() && (body[indent] == ' ' || body[indent] == '\t')) ++indent;
    const std::string trimmed = body.substr(indent);
    if (trimmed.rfind("--", 0) == 0) {
        size_t remove = 2;
        if (body.size() > indent + 2 && body[indent + 2] == ' ') remove = 3;
        body.erase(indent, remove);
    } else {
        body.insert(indent, "-- ");
    }
    raw = body + (hasCR ? "\r" : "");

    std::string out;
    out.reserve(text.size() + 4);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out += '\n';
        out += lines[i];
    }
    return out;
}

void CodeEditor::ReplaceBufferText(const std::string& newText, const std::string& description) {
    if (newText == m_buffer.text) return;
    m_buffer.text = newText;
    SyncWidgetFromBuffer();
    CloseCompletion();
    if (onProgrammaticEdit) onProgrammaticEdit(*this, description);
}

std::string CodeEditor::WidgetText() const {
    const std::vector<std::string> lines = m_editor.GetTextLines();
    std::string out;
    size_t total = 0;
    for (const auto& line : lines) total += line.size() + 1;
    out.reserve(total);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out += '\n';
        out += lines[i];
    }
    return out;
}

bool CodeEditor::SyncFromWidget() {
    const std::string widgetText = WidgetText();
    if (widgetText == m_buffer.text) return false;
    m_buffer.text = widgetText;
    return true;
}

void CodeEditor::SyncWidgetFromBuffer() {
    if (WidgetText() != m_buffer.text) m_editor.SetText(m_buffer.text);
    ApplyErrorMarkersToWidget();
    m_suppressAutoComplete = true;
}

void CodeEditor::SuppressInputThisFrame() {
    if (ImGui::GetCurrentContext() != nullptr) m_suppressInputFrame = ImGui::GetFrameCount();
}

void CodeEditor::ApplyAiReplacement(const std::string& newText) {
    // Goes through ReplaceBufferText -> onProgrammaticEdit, so the shared undo stack
    // records the change and Ctrl+Z restores the previous checkpoint.
    ReplaceBufferText(newText, "Inline AI");
}

void CodeEditor::OpenInlineAi(bool demo) {
#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
    SyncFromWidget();
    InlineAiRequest request;
    request.file = m_buffer.path;
    request.language = m_buffer.isLua ? "lua" : "text";
    const TextEditor::Coordinates cursor = m_editor.GetCursorPosition();
    request.targetLine = cursor.mLine;
    request.lineText = m_editor.GetCurrentLineText();
    const std::string selected = m_editor.GetSelectedText();
    request.hasSelection = !selected.empty();
    request.selectionText = selected;
    request.originalText = m_buffer.text;
    request.beforeLines = ExtractContextLines(m_buffer.text, cursor.mLine, 3, true);
    request.afterLines = ExtractContextLines(m_buffer.text, cursor.mLine, 3, false);
    request.selectionOffset = LineColumnToOffset(m_buffer.text, cursor.mLine, cursor.mColumn);
    if (!m_inlineAi) m_inlineAi = std::make_unique<InlineAiSession>();
    if (demo) m_inlineAi->OpenDemo(request);
    else m_inlineAi->Open(request);
#else
    (void)demo;
#endif
}

bool CodeEditor::FindNext(const std::string& needle, bool caseSensitive) {
    if (needle.empty()) return false;
    const TextEditor::Coordinates cur = m_editor.GetCursorPosition();
    FindMatch match;
    if (!FindNextMatch(m_buffer.text, needle, cur.mLine, cur.mColumn, caseSensitive, true, match)) {
        return false;
    }
    const TextEditor::Coordinates start(match.line, match.column);
    const TextEditor::Coordinates end(match.line, match.column + match.length);
    m_editor.SetSelection(start, end);
    m_editor.SetCursorPosition(end);
    CloseCompletion();
    return true;
}

bool CodeEditor::ReplaceCurrent(const std::string& needle, const std::string& replacement,
                                bool caseSensitive) {
    if (needle.empty()) return false;
    const TextEditor::Coordinates cur = m_editor.GetCursorPosition();
    FindMatch match;
    if (!FindNextMatch(m_buffer.text, needle, cur.mLine, cur.mColumn, caseSensitive, true, match)) {
        return false;
    }
    const size_t offset = LineColumnToOffset(m_buffer.text, match.line, match.column);
    if (offset == std::string::npos) return false;
    std::string newText = m_buffer.text;
    newText.replace(offset, needle.size(), replacement);
    ReplaceBufferText(newText, "Replace");
    const int newCol = match.column + static_cast<int>(replacement.size());
    const TextEditor::Coordinates after(match.line, newCol);
    m_editor.SetSelection(after, after);
    m_editor.SetCursorPosition(after);
    return true;
}

int CodeEditor::ReplaceAll(const std::string& needle, const std::string& replacement,
                           bool caseSensitive) {
    if (needle.empty()) return 0;
    std::string newText = m_buffer.text;
    const int count = ReplaceAllInText(newText, needle, replacement, caseSensitive);
    if (count > 0) ReplaceBufferText(newText, "Replace All");
    return count;
}

void CodeEditor::ToggleLineComment() {
    const int line = m_editor.GetCursorPosition().mLine;
    const std::string newText = ToggleCommentLines(m_buffer.text, line);
    if (newText == m_buffer.text) return;
    ReplaceBufferText(newText, "Toggle Comment");
    const int lineCount = std::max(1, m_editor.GetTotalLines());
    if (line < lineCount) {
        const TextEditor::Coordinates pos(line, 0);
        m_editor.SetSelection(pos, pos);
        m_editor.SetCursorPosition(pos);
    }
}

LuaCompletionResult CodeEditor::ComputeCompletion(bool explicitTrigger) {
    const TextEditor::Coordinates cur = m_editor.GetCursorPosition();
    const std::string line = m_editor.GetCurrentLineText();
    return LuaCompletion::Compute(line, cur.mColumn, explicitTrigger);
}

void CodeEditor::OpenCompletion(bool explicitTrigger) {
    LuaCompletionResult result = ComputeCompletion(explicitTrigger);
    if (!result.valid || result.items.empty()) {
        CloseCompletion();
        return;
    }
    m_completion = std::move(result);
    m_completionOpen = true;
    m_completionSelection = 0;
}

void CodeEditor::CloseCompletion() {
    m_completionOpen = false;
    m_completion.items.clear();
    m_completion.valid = false;
    m_completionSelection = 0;
}

void CodeEditor::MoveCompletionSelection(int delta) {
    const int n = static_cast<int>(m_completion.items.size());
    if (n <= 0) return;
    m_completionSelection = (m_completionSelection + delta) % n;
    if (m_completionSelection < 0) m_completionSelection += n;
}

bool CodeEditor::ApplyCompletion(int itemIndex) {
    if (!m_completionOpen || itemIndex < 0 ||
        itemIndex >= static_cast<int>(m_completion.items.size())) {
        return false;
    }
    const LuaCompletionItem item = m_completion.items[static_cast<size_t>(itemIndex)];
    const int replaceStart = m_completion.replaceStart;
    const int replaceEnd = m_completion.replaceEnd;
    const TextEditor::Coordinates cur = m_editor.GetCursorPosition();
    const TextEditor::Coordinates start(cur.mLine, replaceStart);
    const TextEditor::Coordinates end(cur.mLine, replaceEnd);
    if (replaceEnd > replaceStart) {
        m_editor.SetSelection(start, end);
        m_editor.Delete();
    } else {
        m_editor.SetSelection(start, start);
        m_editor.SetCursorPosition(start);
    }
    m_editor.InsertText(item.insertText);
    SyncFromWidget();
    CloseCompletion();
    m_suppressAutoComplete = true;
    if (onProgrammaticEdit) onProgrammaticEdit(*this, "Complete API");
    return true;
}

void CodeEditor::UpdateCompletionFromCursor(bool explicitTrigger) {
    LuaCompletionResult result = ComputeCompletion(explicitTrigger);
    if (result.valid && !result.items.empty()) {
        m_completion = std::move(result);
        m_completionOpen = true;
        m_completionSelection = 0;
    } else {
        CloseCompletion();
    }
}

void CodeEditor::DrawCompletionPopup(const ImVec2& editorOrigin) {
    if (m_completion.items.empty()) return;
    const int count = static_cast<int>(m_completion.items.size());
    const int maxVisible = 8;
    const int visible = std::min(count, maxVisible);
    const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
    const float popupHeight = static_cast<float>(visible) * rowHeight + 8.0f;
    const float popupWidth = 360.0f;

    const TextEditor::Coordinates cur = m_editor.GetCursorPosition();
    ImVec2 pos(editorOrigin.x + 76.0f + static_cast<float>(m_completion.replaceStart) * 7.5f,
               editorOrigin.y + 24.0f + static_cast<float>(cur.mLine) * rowHeight);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    if (pos.y + popupHeight > vp->WorkPos.y + vp->WorkSize.y) {
        pos.y = vp->WorkPos.y + vp->WorkSize.y - popupHeight - 8.0f;
    }
    if (pos.y < vp->WorkPos.y) pos.y = vp->WorkPos.y;
    if (pos.x + popupWidth > vp->WorkPos.x + vp->WorkSize.x) {
        pos.x = vp->WorkPos.x + vp->WorkSize.x - popupWidth - 8.0f;
    }
    if (pos.x < vp->WorkPos.x) pos.x = vp->WorkPos.x;

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(popupWidth, popupHeight), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::GodotTheme::PanelColor());
    if (ImGui::Begin("##gelua_completion", nullptr, flags)) {
        ImGui::BeginChild("##gelua_completion_list", ImVec2(0.0f, 0.0f), false);
        bool applied = false;
        for (int i = 0; i < count; ++i) {
            const LuaCompletionItem& item = m_completion.items[static_cast<size_t>(i)];
            ImGui::PushID(i);
            const bool selected = (i == m_completionSelection);
            if (selected) ImGui::PushStyleColor(ImGuiCol_Text, theme::GodotTheme::AccentColor());
            if (ImGui::Selectable(item.label.c_str(), selected)) {
                ApplyCompletion(i);
                applied = true;
            }
            if (selected) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                m_completionSelection = i;
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(item.signature.c_str());
                if (!item.description.empty()) ImGui::TextDisabled("%s", item.description.c_str());
                ImGui::EndTooltip();
            }
            if (selected) ImGui::SetScrollHereY(0.5f);
            ImGui::PopID();
            if (applied) break;
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void CodeEditor::DrawContent(EditorContext& ctx) {
    const int frame = ImGui::GetFrameCount();
    bool swallowKeys = (m_suppressInputFrame == frame);

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
    // Ctrl+K / Ctrl+I opens the inline AI box (Ctrl+K is the documented shortcut).
    const bool inlineIdle = !m_inlineAi || m_inlineAi->State() == InlineAiState::Idle;
    if (inlineIdle && ImGui::GetIO().KeyCtrl &&
        (ImGui::IsKeyPressed(ImGuiKey_K) || ImGui::IsKeyPressed(ImGuiKey_I))) {
        OpenInlineAi(false);
        swallowKeys = true;
    }
    // Screenshot/demo hook: GE_DEMO_INLINE_AI=1 shows a canned preview on first draw.
    static bool s_demoTried = false;
    if (!s_demoTried && std::getenv("GE_DEMO_INLINE_AI") != nullptr) {
        s_demoTried = true;
        OpenInlineAi(true);
    }
#endif

    if (m_completionOpen) {
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
            MoveCompletionSelection(1);
            swallowKeys = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
            MoveCompletionSelection(-1);
            swallowKeys = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            CloseCompletion();
            swallowKeys = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Tab)) {
            ApplySelectedCompletion();
            swallowKeys = true;
        }
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float statusHeight = ImGui::GetTextLineHeightWithSpacing() + 6.0f;
    const ImVec2 editorSize(std::max(64.0f, avail.x), std::max(80.0f, avail.y - statusHeight));
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    // Swallow the widget's own keyboard processing on navigation/shortcut frames so keys
    // pressed for the popup or global shortcuts are not inserted into the buffer.
    const bool prevHandleKeys = m_editor.IsHandleKeyboardInputsEnabled();
    if (swallowKeys) m_editor.SetHandleKeyboardInputs(false);
    m_editor.Render(m_childId.c_str(), editorSize, false);
    if (swallowKeys) m_editor.SetHandleKeyboardInputs(prevHandleKeys);

    const bool userEdited = SyncFromWidget();
    if (userEdited && !m_suppressAutoComplete) {
        UpdateCompletionFromCursor(false);
    }
    m_suppressAutoComplete = false;

    if (m_completionOpen && !m_completion.items.empty()) {
        DrawCompletionPopup(origin);
    }

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI
    if (m_inlineAi) {
        if (m_inlineAi->State() == InlineAiState::Idle) {
            m_inlineAi.reset();
        } else {
            if (ctx.aiRuntime) {
                ai::AiRuntime* runtime = ctx.aiRuntime;
                m_inlineAi->SetRequester(
                    [runtime](const std::string& instruction, const ai::InlineEditContext& context,
                              std::function<void(const ai::InlineEditResult&)> done) {
                        runtime->RequestInlineEdit(instruction, context, std::move(done));
                    });
                m_inlineAi->SetCanceller([runtime]() { runtime->CancelInlineEdit(); });
            }
            m_inlineAi->Draw(*this, ctx, origin);
        }
    }
#endif

    ImGui::Separator();
    const TextEditor::Coordinates pos = m_editor.GetCursorPosition();
    ImGui::Text("%d:%d | Lua 5.4 | UTF-8%s", pos.mLine + 1, pos.mColumn + 1,
                m_buffer.IsDirty() ? " | Modified" : "");
    if (!m_buffer.errorMarkers.empty()) {
        const auto& first = *m_buffer.errorMarkers.begin();
        ImGui::SameLine();
        ImGui::TextColored(theme::GodotTheme::ErrorColor(), "| Error (line %d): %s", first.first,
                           first.second.c_str());
    }
}

} // namespace ge::editor
