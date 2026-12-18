#include "editor/code_editor/LuaCompletion.h"

#include "scripting/LuaApiRegistry.h"

#include <algorithm>
#include <cctype>

namespace ge::editor {

namespace {

bool StartsWithCI(const std::string& text, const std::string& prefix) {
    if (prefix.size() > text.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

LuaCompletionItem MakeGeItem(const ge::LuaApiFunction& fn) {
    LuaCompletionItem item;
    item.insertText = fn.name;
    item.label = fn.signature.empty() ? fn.name : fn.signature;
    item.signature = fn.signature;
    item.description = fn.description;
    if (fn.deprecated) item.description += " (deprecated)";
    item.category = fn.category;
    item.deprecated = fn.deprecated;
    return item;
}

LuaCompletionItem MakeMemberItem(const ge::LuaApiFunction& fn, size_t colon) {
    LuaCompletionItem item;
    item.insertText = fn.name.substr(colon + 1);
    const size_t sigColon = fn.signature.find(':');
    item.label = sigColon != std::string::npos ? fn.signature.substr(sigColon + 1) : fn.signature;
    if (item.label.empty()) item.label = item.insertText;
    item.signature = fn.signature;
    item.description = fn.description;
    if (fn.deprecated) item.description += " (deprecated)";
    item.category = fn.category;
    item.deprecated = fn.deprecated;
    return item;
}

} // namespace

bool LuaCompletion::StartsWithCI(const std::string& text, const std::string& prefix) {
    return ge::editor::StartsWithCI(text, prefix);
}

bool LuaCompletion::IsTokenChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '.' || c == ':';
}

const std::vector<std::string>& LuaCompletion::Keywords() {
    static const std::vector<std::string> kKeywords = {
        "and",  "break", "do",     "else", "elseif", "end",   "false", "for",   "function",
        "goto", "if",    "in",     "local", "nil",   "not",   "or",    "repeat", "return",
        "then", "true",  "until",  "while"};
    return kKeywords;
}

std::vector<LuaCompletionItem> LuaCompletion::QueryApi(const std::string& prefix, bool memberMode) {
    std::vector<LuaCompletionItem> items;
    for (const auto& fn : ge::LuaApiRegistry::Get().All()) {
        const size_t colon = fn.name.find(':');
        if (memberMode) {
            if (colon == std::string::npos) continue;
            const std::string member = fn.name.substr(colon + 1);
            if (!StartsWithCI(member, prefix)) continue;
            items.push_back(MakeMemberItem(fn, colon));
        } else {
            if (colon != std::string::npos) continue;
            if (!StartsWithCI(fn.name, prefix)) continue;
            items.push_back(MakeGeItem(fn));
        }
    }
    std::sort(items.begin(), items.end(), [](const LuaCompletionItem& a, const LuaCompletionItem& b) {
        return a.insertText < b.insertText;
    });
    return items;
}

LuaCompletionResult LuaCompletion::Compute(const std::string& lineText, int cursorColumn,
                                           bool explicitTrigger) {
    LuaCompletionResult result;
    const int cursor = std::max(0, std::min(cursorColumn, static_cast<int>(lineText.size())));
    int start = cursor;
    while (start > 0 && IsTokenChar(lineText[static_cast<size_t>(start - 1)])) --start;
    const std::string token = lineText.substr(static_cast<size_t>(start),
                                              static_cast<size_t>(cursor - start));
    result.prefix = token;
    result.replaceStart = start;
    result.replaceEnd = cursor;

    const size_t colonPos = token.rfind(':');
    if (colonPos != std::string::npos) {
        // Member completion after ':' (e.g. "node:se" -> Node:set_* methods).
        result.valid = true;
        const std::string memberPrefix = token.substr(colonPos + 1);
        result.replaceStart = start + static_cast<int>(colonPos) + 1;
        result.items = QueryApi(memberPrefix, true);
        return result;
    }

    const size_t dotPos = token.find('.');
    if (dotPos != std::string::npos) {
        // Namespaced completion: "ge." / "ge.l" -> registry entries starting with the token.
        result.valid = true;
        result.items = QueryApi(token, false);
        return result;
    }

    if (explicitTrigger) {
        result.valid = true;
        for (const auto& kw : Keywords()) {
            if (!StartsWithCI(kw, token)) continue;
            LuaCompletionItem item;
            item.label = kw;
            item.insertText = kw;
            item.signature = kw;
            item.description = "Lua keyword";
            item.category = "keyword";
            result.items.push_back(std::move(item));
        }
        // Also offer ge.* APIs whose short name matches the typed prefix.
        for (const auto& fn : ge::LuaApiRegistry::Get().All()) {
            if (fn.name.find(':') != std::string::npos) continue;
            const std::string shortName = fn.name.rfind("ge.", 0) == 0 ? fn.name.substr(3) : fn.name;
            if (!token.empty() && !StartsWithCI(fn.name, token) && !StartsWithCI(shortName, token)) {
                continue;
            }
            result.items.push_back(MakeGeItem(fn));
        }
        std::sort(result.items.begin(), result.items.end(),
                  [](const LuaCompletionItem& a, const LuaCompletionItem& b) {
                      return a.insertText < b.insertText;
                  });
        return result;
    }

    // Plain identifier without explicit trigger: not a completion context.
    return result;
}

std::string LuaCompletion::Apply(const std::string& lineText, const LuaCompletionResult& result,
                                 int itemIndex, int* outCursorColumn) {
    if (itemIndex < 0 || itemIndex >= static_cast<int>(result.items.size())) {
        if (outCursorColumn != nullptr) *outCursorColumn = result.replaceEnd;
        return lineText;
    }
    const int lineLen = static_cast<int>(lineText.size());
    const int start = std::max(0, std::min(result.replaceStart, lineLen));
    const int end = std::max(start, std::min(result.replaceEnd, lineLen));
    const std::string& insert = result.items[static_cast<size_t>(itemIndex)].insertText;
    std::string out = lineText.substr(0, static_cast<size_t>(start)) + insert +
                      lineText.substr(static_cast<size_t>(end));
    if (outCursorColumn != nullptr) {
        *outCursorColumn = start + static_cast<int>(insert.size());
    }
    return out;
}

} // namespace ge::editor
