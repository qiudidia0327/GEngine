#pragma once

#include <string>
#include <vector>

namespace ge::editor {

struct LuaCompletionItem {
    std::string label;      // popup text (usually the signature)
    std::string insertText; // text replacing the completion prefix
    std::string signature;
    std::string description;
    std::string category;
    bool deprecated = false;
};

struct LuaCompletionResult {
    bool valid = false;   // true when the cursor position is a completion context
    std::string prefix;   // full token typed so far, e.g. "ge.l" or "node:se"
    int replaceStart = 0; // column where the replaced text begins
    int replaceEnd = 0;   // column where the replaced text ends (cursor column)
    std::vector<LuaCompletionItem> items;
};

// API autocompletion backed by LuaApiRegistry (single source of truth for Lua docs/AI/editor).
class LuaCompletion {
public:
    static const std::vector<std::string>& Keywords();

    // Computes candidates for `cursorColumn` inside `lineText`.
    //  - "ge." / "ge.lo"       -> ge.* functions from LuaApiRegistry
    //  - "node:" / "node:set_" -> Node methods (member names only)
    //  - explicitTrigger (Ctrl+Space) on plain identifiers also returns keywords + ge.* APIs
    static LuaCompletionResult Compute(const std::string& lineText, int cursorColumn,
                                       bool explicitTrigger);

    // Applies the selected item to `lineText`. Returns the new line; outCursorColumn receives
    // the cursor column after the inserted text.
    static std::string Apply(const std::string& lineText, const LuaCompletionResult& result,
                             int itemIndex, int* outCursorColumn = nullptr);

    // Direct registry query for a raw prefix (ge.* names, or member names in memberMode).
    static std::vector<LuaCompletionItem> QueryApi(const std::string& prefix, bool memberMode = false);

private:
    static bool StartsWithCI(const std::string& text, const std::string& prefix);
    static bool IsTokenChar(char c);
};

} // namespace ge::editor
