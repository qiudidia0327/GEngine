#include "editor/code_editor/CodeEditorBuffer.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <cctype>
#include <cstdlib>

namespace ge::editor {

bool ParseScriptErrorLocation(const std::string& text, ScriptErrorLocation& out) {
    size_t search = 0;
    while (true) {
        const size_t ext = text.find(".gelua:", search);
        if (ext == std::string::npos) return false;
        size_t start = ext;
        while (start > 0) {
            const char c = text[start - 1];
            const bool pathChar = std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '/' ||
                                  c == '\\' || c == '.' || c == '_' || c == '-' || c == ':';
            if (!pathChar) break;
            --start;
        }
        const size_t lineStart = ext + 7; // after ".gelua:"
        size_t lineEnd = lineStart;
        while (lineEnd < text.size() && std::isdigit(static_cast<unsigned char>(text[lineEnd])) != 0) {
            ++lineEnd;
        }
        if (lineEnd > lineStart && lineEnd < text.size() && text[lineEnd] == ':') {
            const std::string path = text.substr(start, ext + 6 - start);
            const int line = std::atoi(text.substr(lineStart, lineEnd - lineStart).c_str());
            if (!path.empty() && line > 0) {
                out.path = fs::Normalize(path);
                out.line = line;
                size_t msgStart = lineEnd + 1;
                while (msgStart < text.size() && (text[msgStart] == ' ' || text[msgStart] == '\t')) {
                    ++msgStart;
                }
                out.message = text.substr(msgStart);
                while (!out.message.empty() &&
                       (out.message.back() == '\n' || out.message.back() == '\r' ||
                        out.message.back() == ' ')) {
                    out.message.pop_back();
                }
                return true;
            }
        }
        search = ext + 7;
    }
}

std::string CodeEditorBuffer::DisplayName() const {
    if (path.empty()) return "untitled.gelua";
    const std::string name = fs::FileName(path);
    return name.empty() ? std::string("untitled.gelua") : name;
}

void CodeEditorBuffer::SetErrorMarker(int line, const std::string& message) {
    if (line <= 0) return;
    errorMarkers[line] = message;
}

void CodeEditorBuffer::ClearErrorMarkers() { errorMarkers.clear(); }

bool CodeEditorBuffer::HasErrorAt(int line) const {
    return errorMarkers.find(line) != errorMarkers.end();
}

bool CodeEditorBuffer::IsAbsolutePath(const std::string& p) {
    if (p.size() >= 2 && p[1] == ':') return true;
    return !p.empty() && (p[0] == '/' || p[0] == '\\');
}

std::string CodeEditorBuffer::ResolvePath(const std::string& p) {
    const std::string norm = fs::Normalize(p);
    if (norm.empty() || IsAbsolutePath(norm)) return norm;
    return fs::JoinPath(paths::ProjectRoot(), norm);
}

bool CodeEditorBuffer::LoadFromFile(const std::string& filePath) {
    const std::string abs = ResolvePath(filePath);
    std::string content;
    if (!fs::ReadTextFile(abs, content)) return false;
    path = fs::Normalize(filePath);
    text = content;
    savedText = content;
    isNew = false;
    errorMarkers.clear();
    return true;
}

bool CodeEditorBuffer::SaveToFile(const std::string& filePath) {
    if (!filePath.empty()) path = fs::Normalize(filePath);
    if (path.empty()) return false;
    const std::string abs = ResolvePath(path);
    if (!fs::WriteTextFile(abs, text)) return false;
    savedText = text;
    isNew = false;
    return true;
}

ScriptEditCommand::ScriptEditCommand(CodeEditorBuffer* buffer, std::string oldText,
                                     std::string newText, std::string name,
                                     SyncCallback onSync)
    : m_buffer(buffer),
      m_oldText(std::move(oldText)),
      m_newText(std::move(newText)),
      m_name(std::move(name)),
      m_onSync(std::move(onSync)) {}

void ScriptEditCommand::Execute() {
    if (m_buffer == nullptr) return;
    m_buffer->text = m_newText;
    if (m_onSync) m_onSync();
}

void ScriptEditCommand::Undo() {
    if (m_buffer == nullptr) return;
    m_buffer->text = m_oldText;
    if (m_onSync) m_onSync();
}

} // namespace ge::editor
