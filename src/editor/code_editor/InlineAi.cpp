#include "editor/code_editor/InlineAi.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/AiDiff.h"
#include "editor/code_editor/CodeEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace ge::editor {

namespace {

std::string TrimCopy(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

void DrawDiffLines(const std::string& diff) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 1.0f));
    std::istringstream stream(diff);
    std::string line;
    while (std::getline(stream, line)) {
        ImVec4 color = theme::GodotTheme::TextDimColor();
        if (line.rfind("+++", 0) == 0 || line.rfind("---", 0) == 0) {
            color = theme::GodotTheme::AccentColor();
        } else if (!line.empty() && line[0] == '+') {
            color = ImVec4(0.45f, 0.85f, 0.45f, 1.0f);
        } else if (!line.empty() && line[0] == '-') {
            color = ImVec4(0.95f, 0.50f, 0.45f, 1.0f);
        } else if (line.rfind("@@", 0) == 0) {
            color = ImVec4(0.70f, 0.75f, 0.95f, 1.0f);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::PopStyleVar();
}

} // namespace

std::string ExtractCodeBlock(const std::string& reply) {
    std::string text = reply;
    const size_t fence = text.find("```");
    if (fence != std::string::npos) {
        const size_t lineEnd = text.find('\n', fence);
        if (lineEnd != std::string::npos) {
            const size_t close = text.find("```", lineEnd + 1);
            if (close != std::string::npos) {
                return TrimCopy(text.substr(lineEnd + 1, close - lineEnd - 1));
            }
            return TrimCopy(text.substr(lineEnd + 1));
        }
    }
    return TrimCopy(text);
}

std::string ExtractContextLines(const std::string& text, int targetLine, int count, bool before) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        std::string line = (nl == std::string::npos) ? text.substr(start)
                                                      : text.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    if (targetLine < 0 || targetLine >= static_cast<int>(lines.size())) return {};
    std::ostringstream out;
    if (before) {
        const int begin = std::max(0, targetLine - count);
        for (int i = begin; i < targetLine; ++i) out << lines[i] << "\n";
    } else {
        const int end = std::min(static_cast<int>(lines.size()), targetLine + 1 + count);
        for (int i = targetLine + 1; i < end; ++i) out << lines[i] << "\n";
    }
    return out.str();
}

bool BuildInlineReplacement(const std::string& originalText, const InlineAiRequest& request,
                            const std::string& reply, std::string* outNewText,
                            std::string* outDiff) {
    std::string replacement = ExtractCodeBlock(reply);
    if (replacement.empty() || outNewText == nullptr || outDiff == nullptr) return false;

    std::string newText = originalText;
    if (request.hasSelection && !request.selectionText.empty()) {
        size_t pos = request.selectionOffset;
        if (pos == static_cast<size_t>(-1) || pos >= newText.size() ||
            newText.compare(pos, request.selectionText.size(), request.selectionText) != 0) {
            pos = newText.find(request.selectionText);
        }
        if (pos == std::string::npos) return false;
        newText.replace(pos, request.selectionText.size(), replacement);
    } else {
        const int line = std::max(0, request.targetLine);
        size_t lineStart = 0;
        int current = 0;
        while (current < line) {
            const size_t nl = newText.find('\n', lineStart);
            if (nl == std::string::npos) return false;
            lineStart = nl + 1;
            ++current;
        }
        size_t lineEnd = newText.find('\n', lineStart);
        if (lineEnd == std::string::npos) lineEnd = newText.size();
        newText.replace(lineStart, lineEnd - lineStart, replacement);
    }

    *outNewText = newText;
    const std::string label = request.file.empty() ? "<untitled>" : request.file;
    *outDiff = ai::UnifiedDiff(originalText, newText, "a/" + label, "b/" + label);
    return true;
}

void InlineAiSession::Open(const InlineAiRequest& request) {
    m_request = request;
    m_state = InlineAiState::Input;
    m_instruction.clear();
    m_instructionBuf[0] = '\0';
    m_reply.clear();
    m_newText.clear();
    m_diff.clear();
    m_error.clear();
    m_demo = false;
    m_needFocus = true;
    m_popupOpen = true;
}

void InlineAiSession::OpenDemo(const InlineAiRequest& request) {
    m_request = request;
    m_demo = true;
    m_instruction = "把当前行改成带 AI 注释的示例（离线演示）";
    m_instruction.clear();
    m_instructionBuf[0] = '\0';
    m_error.clear();
    m_needFocus = true;
    m_popupOpen = true;
    const std::string target = request.hasSelection ? request.selectionText : request.lineText;
    const std::string canned = "```lua\n" + target +
                               "\n-- AI 行内修改演示（离线 Mock，未联网）\n```";
    EnterPreview(canned);
}

void InlineAiSession::Submit(const std::string& instruction) {
    if (m_state != InlineAiState::Input) return;
    m_instruction = TrimCopy(instruction);
    if (m_instruction.empty()) return;
    StartGeneration();
}

void InlineAiSession::StartGeneration() {
    m_state = InlineAiState::Generating;
    m_error.clear();
    m_reply.clear();
    m_newText.clear();
    m_diff.clear();
    ai::InlineEditContext context;
    BuildContext(context);
    if (m_requester) {
        m_requester(m_instruction, context,
                    [this](const ai::InlineEditResult& result) { HandleResult(result); });
    } else {
        ai::InlineEditResult result;
        result.ok = false;
        result.errorMessage = "AI runtime unavailable";
        HandleResult(result);
    }
}

void InlineAiSession::BuildContext(ai::InlineEditContext& out) const {
    out.file = m_request.file;
    out.language = m_request.language;
    out.line = m_request.targetLine;
    out.lineText = m_request.lineText;
    out.selectionText = m_request.selectionText;
    out.beforeLines = m_request.beforeLines;
    out.afterLines = m_request.afterLines;
}

void InlineAiSession::HandleResult(const ai::InlineEditResult& result) {
    if (result.cancelled) {
        m_state = InlineAiState::Idle;
        m_popupOpen = false;
        return;
    }
    if (!result.ok) {
        m_error = result.errorMessage.empty() ? "inline AI request failed" : result.errorMessage;
        m_state = InlineAiState::Error;
        return;
    }
    EnterPreview(result.reply);
}

void InlineAiSession::EnterPreview(const std::string& reply) {
    m_reply = reply;
    std::string newText, diff;
    if (BuildInlineReplacement(m_request.originalText, m_request, reply, &newText, &diff)) {
        m_newText = std::move(newText);
        m_diff = std::move(diff);
        m_state = InlineAiState::Preview;
    } else {
        m_error = "无法从 AI 回复中提取可应用的替换代码";
        m_state = InlineAiState::Error;
    }
}

void InlineAiSession::Accept(CodeEditor& editor) {
    if (m_state != InlineAiState::Preview || m_newText.empty()) return;
    editor.ApplyAiReplacement(m_newText);
    m_state = InlineAiState::Idle;
    m_popupOpen = false;
    m_newText.clear();
    m_diff.clear();
}

void InlineAiSession::Reject() {
    m_state = InlineAiState::Idle;
    m_popupOpen = false;
    m_newText.clear();
    m_diff.clear();
}

void InlineAiSession::Regenerate() {
    if (m_state == InlineAiState::Preview || m_state == InlineAiState::Error) StartGeneration();
}

void InlineAiSession::Cancel() {
    if (m_canceller) m_canceller();
    m_state = InlineAiState::Idle;
    m_popupOpen = false;
}

void InlineAiSession::Close() { Reject(); }

void InlineAiSession::Draw(CodeEditor& editor, EditorContext& ctx, const ImVec2& editorOrigin) {
    if (m_state == InlineAiState::Idle) return;
    const float scale = ctx.uiScale > 0.0f ? ctx.uiScale : 1.0f;
    const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
    const float posY = editorOrigin.y + 24.0f * scale +
                       static_cast<float>(m_request.targetLine) * lineHeight;
    const ImVec2 pos(editorOrigin.x + 76.0f * scale, posY);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float winW = 600.0f * scale;
    const float winH = (m_state == InlineAiState::Preview ? 320.0f
                        : m_state == InlineAiState::Generating ? 120.0f
                                                               : 168.0f) *
                       scale;
    ImVec2 clampedPos = pos;
    clampedPos.x = std::clamp(clampedPos.x, viewport->WorkPos.x + 8.0f,
                               viewport->WorkPos.x + viewport->WorkSize.x - winW - 8.0f);
    clampedPos.y = std::clamp(clampedPos.y, viewport->WorkPos.y + 8.0f,
                              viewport->WorkPos.y + viewport->WorkSize.y - winH - 8.0f);

    ImGui::SetNextWindowPos(clampedPos, ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Appearing);
    if (m_needFocus) {
        ImGui::SetNextWindowFocus();
        m_needFocus = false;
    }
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoDocking;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * scale, 10.0f * scale));
    if (ImGui::Begin("##ge_inline_ai", &m_popupOpen, flags)) {
        if (m_state == InlineAiState::Input) {
            ImGui::TextColored(theme::GodotTheme::AccentColor(), "行内 AI 编辑（Ctrl+K）");
            ImGui::Spacing();
            if (m_needFocus) ImGui::SetKeyboardFocusHere();
            ImGui::PushItemWidth(-1.0f);
            const bool submitted = ImGui::InputTextWithHint(
                "##inline_ai_input", "描述你的修改要求…", m_instructionBuf,
                sizeof(m_instructionBuf), ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::PopItemWidth();
            if (submitted) Submit(m_instructionBuf);
            ImGui::Spacing();
            if (ImGui::SmallButton("提交 (Enter)")) Submit(m_instructionBuf);
            ImGui::SameLine();
            if (ImGui::SmallButton("取消 (Esc)")) Close();
            ImGui::SameLine();
            ImGui::TextDisabled("无选区替换当前行，有选区替换选区");
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) Close();
        } else if (m_state == InlineAiState::Generating) {
            ImGui::TextColored(theme::GodotTheme::AccentColor(), "生成中…");
            ImGui::TextDisabled("正在调用 AI 生成替换内容");
            ImGui::Spacing();
            if (ImGui::SmallButton("取消 (Esc)")) Cancel();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) Cancel();
        } else if (m_state == InlineAiState::Preview) {
            ImGui::TextColored(theme::GodotTheme::AccentColor(), "替换预览");
            ImGui::SameLine();
            ImGui::TextDisabled("%s", m_request.file.empty() ? "<untitled>" : m_request.file.c_str());
            ImGui::BeginChild("##inline_ai_diff", ImVec2(0.0f, 178.0f * scale), true);
            DrawDiffLines(m_diff);
            ImGui::EndChild();
            if (ImGui::SmallButton("接受 (Enter)")) Accept(editor);
            ImGui::SameLine();
            if (ImGui::SmallButton("拒绝 (Esc)")) Reject();
            ImGui::SameLine();
            if (ImGui::SmallButton("重新生成")) Regenerate();
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
                if (ImGui::IsKeyPressed(ImGuiKey_Enter)) Accept(editor);
                else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) Reject();
            }
        } else if (m_state == InlineAiState::Error) {
            ImGui::TextColored(theme::GodotTheme::ErrorColor(), "生成失败");
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextWrapped("%s", m_error.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
            if (ImGui::SmallButton("重试")) Regenerate();
            ImGui::SameLine();
            if (ImGui::SmallButton("关闭")) Close();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) Close();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace ge::editor

#endif // GE_ENABLE_AI
