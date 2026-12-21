#include "GE_Test.h"

#if defined(GE_BUILD_CODE_EDITOR) && GE_BUILD_CODE_EDITOR

#include "editor/code_editor/CodeEditor.h"
#include "editor/code_editor/CodeEditorBuffer.h"
#include "editor/code_editor/LuaCompletion.h"
#include "editor/code_editor/MultiTabCodeEditor.h"
#include "editor/undo/UndoStack.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVM.h"

#include <string>
#include <vector>

using namespace ge;
using namespace ge::editor;

namespace {

void EnsureRegistryPopulated() {
    if (!LuaApiRegistry::Get().All().empty()) return;
    LuaVM vm;
    vm.Initialize();
}

bool HasItem(const std::vector<LuaCompletionItem>& items, const std::string& insertText) {
    for (const auto& item : items) {
        if (item.insertText == insertText) return true;
    }
    return false;
}

int IndexOf(const std::vector<LuaCompletionItem>& items, const std::string& insertText) {
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (items[static_cast<size_t>(i)].insertText == insertText) return i;
    }
    return -1;
}

} // namespace

GE_TEST(lua_editor, completion_from_lua_api_registry) {
    EnsureRegistryPopulated();
    const auto& all = LuaApiRegistry::Get().All();
    GE_CHECK_GT(static_cast<int>(all.size()), 20);
    int geCount = 0;
    for (const auto& fn : all) {
        if (fn.name.rfind("ge.", 0) == 0) ++geCount;
    }

    // "ge." lists every ge.* API from the registry (no Node methods).
    const LuaCompletionResult allGe = LuaCompletion::Compute("ge.", 3, false);
    GE_CHECK(allGe.valid);
    GE_CHECK_EQ(allGe.prefix, std::string("ge."));
    GE_CHECK_EQ(allGe.replaceStart, 0);
    GE_CHECK_EQ(allGe.replaceEnd, 3);
    GE_CHECK_EQ(static_cast<int>(allGe.items.size()), geCount);
    GE_CHECK(HasItem(allGe.items, "ge.create_node"));
    GE_CHECK(HasItem(allGe.items, "ge.log"));
    for (const auto& item : allGe.items) {
        GE_CHECK(item.insertText.rfind("ge.", 0) == 0);
    }

    // Prefix filtering inside a statement keeps the correct replacement range.
    const std::string line = "local x = ge.l";
    const LuaCompletionResult partial = LuaCompletion::Compute(line, static_cast<int>(line.size()), false);
    GE_CHECK(partial.valid);
    GE_CHECK_EQ(partial.prefix, std::string("ge.l"));
    GE_CHECK_EQ(partial.replaceStart, 10);
    GE_CHECK_EQ(partial.replaceEnd, static_cast<int>(line.size()));
    GE_CHECK(HasItem(partial.items, "ge.log"));
    GE_CHECK(HasItem(partial.items, "ge.load_scene"));
    GE_CHECK(HasItem(partial.items, "ge.load_sprite"));
    GE_CHECK_EQ(static_cast<int>(partial.items.size()), 3);

    const LuaCompletionResult keyApi = LuaCompletion::Compute("ge.is_key_", 10, false);
    GE_CHECK(keyApi.valid);
    GE_CHECK(HasItem(keyApi.items, "ge.is_key_down"));
    GE_CHECK(HasItem(keyApi.items, "ge.is_key_pressed"));
    GE_CHECK(HasItem(keyApi.items, "ge.is_key_released"));
    GE_CHECK_EQ(static_cast<int>(keyApi.items.size()), 3);

    // Unknown member prefix: valid context but no candidates.
    const LuaCompletionResult none = LuaCompletion::Compute("ge.zzz", 6, false);
    GE_CHECK(none.valid);
    GE_CHECK(none.items.empty());

    // Apply replaces only the token (leaves surrounding code intact).
    const std::string callLine = "  ge.lo(";
    const LuaCompletionResult callResult = LuaCompletion::Compute(callLine, 7, false);
    GE_CHECK_EQ(callResult.prefix, std::string("ge.lo"));
    const int logIndex = IndexOf(callResult.items, "ge.log");
    GE_CHECK(logIndex >= 0);
    int cursorCol = 0;
    const std::string applied = LuaCompletion::Apply(callLine, callResult, logIndex, &cursorCol);
    GE_CHECK_EQ(applied, std::string("  ge.log("));
    GE_CHECK_EQ(cursorCol, 8);

    // Member completion after ':' inserts only the member name.
    const std::string memberLine = "local n = node:se";
    const LuaCompletionResult member =
        LuaCompletion::Compute(memberLine, static_cast<int>(memberLine.size()), false);
    GE_CHECK(member.valid);
    GE_CHECK_EQ(member.replaceStart, 15);
    GE_CHECK_EQ(member.replaceEnd, static_cast<int>(memberLine.size()));
    GE_CHECK(HasItem(member.items, "set_position"));
    GE_CHECK(HasItem(member.items, "set_name"));
    GE_CHECK_FALSE(HasItem(member.items, "set_position();")); // sanity
    const int setPos = IndexOf(member.items, "set_position");
    GE_CHECK(setPos >= 0);
    const std::string memberApplied = LuaCompletion::Apply(memberLine, member, setPos, &cursorCol);
    GE_CHECK_EQ(memberApplied, std::string("local n = node:set_position"));
    GE_CHECK_EQ(cursorCol, 27);

    // Explicit trigger (Ctrl+Space) on plain identifiers adds keywords + ge.* APIs.
    const LuaCompletionResult keyword = LuaCompletion::Compute("fun", 3, true);
    GE_CHECK(keyword.valid);
    GE_CHECK(HasItem(keyword.items, "function"));
    const LuaCompletionResult shortName = LuaCompletion::Compute("log", 3, true);
    GE_CHECK(shortName.valid);
    GE_CHECK(HasItem(shortName.items, "ge.log"));
    const LuaCompletionResult empty = LuaCompletion::Compute("", 0, true);
    GE_CHECK(empty.valid);
    GE_CHECK(HasItem(empty.items, "local"));
    GE_CHECK(HasItem(empty.items, "ge.log"));
    // Plain identifiers without explicit trigger do not pop up.
    GE_CHECK_FALSE(LuaCompletion::Compute("fun", 3, false).valid);
}

GE_TEST(lua_editor, syntax_check_save_markers_and_hot_reload) {
    // Syntax-only check (no execution of side effects).
    int line = 0;
    std::string err;
    GE_CHECK(LuaVM::CheckSyntax("local x = 1\nreturn x\n", "@check.gelua", line, err));
    GE_CHECK_EQ(line, 0);
    GE_CHECK(err.empty());
    GE_CHECK_FALSE(
        LuaVM::CheckSyntax("local a = 1\nlocal b = 2\nlocal c = = 3\n", "@check.gelua", line, err));
    GE_CHECK_EQ(line, 3);
    GE_CHECK_FALSE(err.empty());
    GE_CHECK(err.find(":3:") == std::string::npos); // chunk:line prefix stripped
    // Runtime errors do not concern CheckSyntax: e.g. calling nil is valid syntax.
    GE_CHECK(LuaVM::CheckSyntax("unknown_fn()\n", "@check.gelua", line, err));

    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_lua_editor");
    fs::RemoveDirectoryRecursive(dir);
    const std::string path = fs::JoinPath(dir, "broken.gelua");
    GE_CHECK(fs::WriteTextFile(path, "local a = 1\n"));

    MultiTabCodeEditor editor;
    CodeEditor* opened = editor.OpenFile(path);
    GE_CHECK_NOT_NULL(opened);
    GE_CHECK_EQ(opened->Buffer().text, std::string("local a = 1\n"));
    GE_CHECK_FALSE(opened->Buffer().IsDirty());
    GE_CHECK_EQ(editor.TabCount(), 1);
    GE_CHECK_EQ(editor.ActiveIndex(), 0);
    GE_CHECK_EQ(opened->Buffer().DisplayName(), std::string("broken.gelua"));
    // Re-opening focuses the existing tab instead of duplicating it.
    GE_CHECK(editor.OpenFile(path) == opened);
    GE_CHECK_EQ(editor.TabCount(), 1);
    GE_CHECK(editor.OpenFile(fs::JoinPath(dir, "missing.gelua")) == nullptr);

    // Introduce a syntax error on line 3 and save: file still written, line marked red.
    const std::string broken = "local a = 1\nlocal b = 2\nlocal c = = 3\n";
    opened->SetText(broken);
    GE_CHECK(opened->Buffer().IsDirty());
    GE_CHECK(editor.SaveActive());
    GE_CHECK_FALSE(opened->Buffer().IsDirty());
    GE_CHECK(opened->HasSyntaxError());
    GE_CHECK_EQ(opened->LastErrorLine(), 3);
    GE_CHECK(opened->Buffer().HasErrorAt(3));
    std::string onDisk;
    GE_CHECK(fs::ReadTextFile(path, onDisk));
    GE_CHECK_EQ(onDisk, broken);

    // Fix and save: markers clear and the hot reload callback receives the saved path.
    std::string savedPath;
    editor.SetSavedCallback([&savedPath](const std::string& p) { savedPath = p; });
    opened->SetText("local a = 1\nreturn a\n");
    GE_CHECK(editor.SaveActive());
    GE_CHECK_FALSE(opened->HasSyntaxError());
    GE_CHECK(opened->Buffer().errorMarkers.empty());
    GE_CHECK_EQ(savedPath, opened->Buffer().path);
    GE_CHECK(fs::ReadTextFile(path, onDisk));
    GE_CHECK_EQ(onDisk, std::string("local a = 1\nreturn a\n"));
    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(lua_editor, undo_checkpoint_merge_and_close_purges_history) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_lua_editor_undo");
    fs::RemoveDirectoryRecursive(dir);
    const std::string pathA = fs::JoinPath(dir, "undo_a.gelua");
    fs::WriteTextFile(pathA, "a = 1\n");

    UndoStack stack;
    MultiTabCodeEditor editor;
    editor.SetUndoStack(&stack);
    CodeEditor* ed = editor.OpenFile(pathA);
    GE_CHECK_NOT_NULL(ed);
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(0));

    // Many edits before an edit boundary collapse into one ScriptEditCommand.
    ed->SetText("a = 1\nb = 2\n");
    ed->SetText("a = 1\nb = 2\nc = 3\n");
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(0)); // not pushed per keystroke/edit
    GE_CHECK(editor.UndoRedo(false)); // flushes pending burst then undoes it
    GE_CHECK_EQ(ed->Buffer().text, std::string("a = 1\n"));
    GE_CHECK_EQ(ed->WidgetText(), std::string("a = 1\n"));
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(0));
    GE_CHECK_EQ(stack.RedoCount(), static_cast<size_t>(1));

    GE_CHECK(editor.UndoRedo(true));
    GE_CHECK_EQ(ed->Buffer().text, std::string("a = 1\nb = 2\nc = 3\n"));
    GE_CHECK_EQ(ed->WidgetText(), std::string("a = 1\nb = 2\nc = 3\n"));
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(1));

    // Save-point merging: all typing before Ctrl+S becomes a single new command.
    ed->SetText("a = 1\nb = 2\nc = 3\nd = 4\n");
    ed->SetText("a = 1\nb = 2\nc = 3\nd = 4\ne = 5\n");
    GE_CHECK(editor.SaveActive());
    GE_CHECK_EQ(stack.UndoCount(), static_cast<size_t>(2));
    GE_CHECK_FALSE(ed->Buffer().IsDirty());
    GE_CHECK(editor.UndoRedo(false));
    GE_CHECK_EQ(ed->Buffer().text, std::string("a = 1\nb = 2\nc = 3\n"));
    GE_CHECK(ed->Buffer().IsDirty()); // differs from the saved text

    // Tabs: new script, edit, switch tab -> pending burst of the old tab is flushed.
    CodeEditor* edB = editor.NewScript("tab_b.gelua", "local b = 1\n");
    GE_CHECK_NOT_NULL(edB);
    GE_CHECK_EQ(editor.TabCount(), 2);
    GE_CHECK_EQ(editor.ActiveIndex(), 1);
    edB->SetText("local b = 2\n");
    editor.SetActiveTab(0);
    GE_CHECK_EQ(editor.ActiveIndex(), 0);
    const size_t beforeClose = stack.UndoCount();
    GE_CHECK(beforeClose >= static_cast<size_t>(1));

    int bIndex = -1;
    for (int i = 0; i < editor.TabCount(); ++i) {
        if (editor.EditorAt(i) == edB) bIndex = i;
    }
    GE_CHECK(bIndex >= 0);
    GE_CHECK(editor.CloseTab(bIndex));
    GE_CHECK_EQ(editor.TabCount(), 1);
    GE_CHECK(stack.UndoCount() < beforeClose); // closed document's history purged

    // Undo on the remaining tab still works and never touches the closed buffer: only the
    // original typing burst remains on the stack (the save-point command was undone and its
    // redo branch was cleared when tab B pushed a new command).
    GE_CHECK(editor.UndoRedo(false));
    GE_CHECK_EQ(editor.ActiveEditor()->Buffer().text, std::string("a = 1\n"));
    GE_CHECK_EQ(editor.ActiveEditor()->WidgetText(), std::string("a = 1\n"));
    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(lua_editor, comment_find_replace_and_error_jump) {
    // Ctrl+/ comment toggle preserves indentation.
    GE_CHECK_EQ(CodeEditor::ToggleCommentLines("print('hi')\n  x = 1\n", 0),
                std::string("-- print('hi')\n  x = 1\n"));
    GE_CHECK_EQ(CodeEditor::ToggleCommentLines("print('hi')\n  x = 1\n", 1),
                std::string("print('hi')\n  -- x = 1\n"));
    GE_CHECK_EQ(CodeEditor::ToggleCommentLines("-- print('hi')\n", 0),
                std::string("print('hi')\n"));
    GE_CHECK_EQ(CodeEditor::ToggleCommentLines("  -- x = 1\n", 0), std::string("  x = 1\n"));

    // Find next match (including wrap-around and case sensitivity).
    CodeEditor::FindMatch match;
    const std::string program = "local a = 1\nlocal b = a\n";
    GE_CHECK(CodeEditor::FindNextMatch(program, "a", 0, 0, true, true, match));
    GE_CHECK_EQ(match.line, 0);
    GE_CHECK_EQ(match.column, 3); // in "local"
    GE_CHECK_EQ(match.length, 1);
    GE_CHECK(CodeEditor::FindNextMatch(program, "a", match.line, match.column + match.length, true,
                                       true, match));
    GE_CHECK_EQ(match.line, 0);
    GE_CHECK_EQ(match.column, 6);
    GE_CHECK(CodeEditor::FindNextMatch(program, "a", 99, 0, true, true, match)); // wraps
    GE_CHECK_EQ(match.line, 0);
    GE_CHECK_EQ(match.column, 3);
    GE_CHECK_FALSE(CodeEditor::FindNextMatch(program, "zzz", 0, 0, true, true, match));
    GE_CHECK(CodeEditor::FindNextMatch("Local A", "local a", 0, 0, false, false, match));
    GE_CHECK_FALSE(CodeEditor::FindNextMatch("Local A", "local a", 0, 0, true, false, match));

    // Replace all (case sensitive and insensitive).
    std::string text = "a b a";
    GE_CHECK_EQ(CodeEditor::ReplaceAllInText(text, "a", "xy", true), 2);
    GE_CHECK_EQ(text, std::string("xy b xy"));
    text = "A b a";
    GE_CHECK_EQ(CodeEditor::ReplaceAllInText(text, "a", "X", false), 2);
    GE_CHECK_EQ(text, std::string("X b X"));
    text = "A b a";
    GE_CHECK_EQ(CodeEditor::ReplaceAllInText(text, "a", "X", true), 1);
    GE_CHECK_EQ(text, std::string("A b X"));

    // "path:line: message" parser used by the Output panel double click.
    ScriptErrorLocation loc;
    GE_CHECK(ParseScriptErrorLocation("assets/scripts/foo.gelua:12: attempt to call a nil value", loc));
    GE_CHECK_EQ(loc.path, std::string("assets/scripts/foo.gelua"));
    GE_CHECK_EQ(loc.line, 12);
    GE_CHECK_EQ(loc.message, std::string("attempt to call a nil value"));
    GE_CHECK(ParseScriptErrorLocation(
        "Error in OnUpdate of node 'Player': assets/scripts/foo.gelua:7: bad argument #1", loc));
    GE_CHECK_EQ(loc.path, std::string("assets/scripts/foo.gelua"));
    GE_CHECK_EQ(loc.line, 7);
    GE_CHECK_EQ(loc.message, std::string("bad argument #1"));
    GE_CHECK_FALSE(ParseScriptErrorLocation("plain log line without a location", loc));

    // Jumping to a log line opens the file, marks the line red and moves the cursor.
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_lua_editor_jump");
    fs::RemoveDirectoryRecursive(dir);
    const std::string path = fs::JoinPath(dir, "jump.gelua");
    fs::WriteTextFile(path, "local a = 1\nlocal b = 2\nreturn a + b\n");
    MultiTabCodeEditor editor;
    GE_CHECK(editor.JumpToLogLine(path + ":2: unexpected symbol"));
    CodeEditor* ed = editor.ActiveEditor();
    GE_CHECK_NOT_NULL(ed);
    GE_CHECK(ed->Buffer().HasErrorAt(2));
    GE_CHECK_EQ(ed->CursorLine(), 1); // 0-based line 2
    GE_CHECK_EQ(editor.TabCount(), 1);
    GE_CHECK_FALSE(editor.JumpToLogLine("no error here"));

    // Out-of-range error lines clamp to the last line; unopened files open on demand.
    const std::string path2 = fs::JoinPath(dir, "jump2.gelua");
    fs::WriteTextFile(path2, "return 1\n");
    GE_CHECK(editor.ShowError(path2, 99, "tail error"));
    GE_CHECK_EQ(editor.TabCount(), 2);
    // "return 1\n" is two editor lines (the trailing newline starts an empty line); 99 clamps.
    GE_CHECK_EQ(editor.ActiveEditor()->CursorLine(), 1);
    GE_CHECK_FALSE(editor.ShowError(fs::JoinPath(dir, "missing.gelua"), 1, "x"));
    fs::RemoveDirectoryRecursive(dir);
}

#endif // GE_BUILD_CODE_EDITOR
