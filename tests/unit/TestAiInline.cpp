#include "GE_Test.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/AiRuntime.h"
#include "editor/ai_facade/AiEditorFacade.h"
#include "editor/code_editor/CodeEditor.h"
#include "editor/code_editor/InlineAi.h"
#include "editor/code_editor/MultiTabCodeEditor.h"
#include "editor/scene_editor/SceneEditor.h"
#include "editor/shell/EditorContext.h"
#include "editor/undo/UndoStack.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Scene.h"

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

using namespace ge;

namespace {

ai::InlineEditResult MakeMockResult(const std::string& reply, bool ok = true) {
    ai::InlineEditResult r;
    r.ok = ok;
    r.reply = reply;
    if (!ok) r.errorMessage = "mock failure";
    return r;
}

} // namespace

GE_TEST(ai, inline_extract_code_block_and_build_replacement) {
    GE_CHECK_EQ(editor::ExtractCodeBlock("```lua\nlocal x = 1\n```"), std::string("local x = 1"));
    GE_CHECK_EQ(editor::ExtractCodeBlock("plain reply"), std::string("plain reply"));
    GE_CHECK_EQ(editor::ExtractCodeBlock(""), std::string(""));

    // Whole-line replacement (no selection).
    {
        editor::InlineAiRequest req;
        req.file = "demo.gelua";
        req.targetLine = 1;
        req.lineText = "b";
        req.originalText = "a\nb\nc\n";
        std::string next, diff;
        GE_CHECK(editor::BuildInlineReplacement(req.originalText, req, "```lua\nB\n```", &next, &diff));
        GE_CHECK_EQ(next, std::string("a\nB\nc\n"));
        GE_CHECK(diff.find("-b") != std::string::npos);
        GE_CHECK(diff.find("+B") != std::string::npos);
    }

    // Selection replacement with explicit offset.
    {
        editor::InlineAiRequest req;
        req.hasSelection = true;
        req.selectionText = "world";
        req.selectionOffset = 6;
        req.originalText = "hello world";
        std::string next, diff;
        GE_CHECK(editor::BuildInlineReplacement(req.originalText, req, "earth", &next, &diff));
        GE_CHECK_EQ(next, std::string("hello earth"));
    }

    // Selection offset unknown -> fallback to first occurrence.
    {
        editor::InlineAiRequest req;
        req.hasSelection = true;
        req.selectionText = "world";
        req.selectionOffset = static_cast<size_t>(-1);
        req.originalText = "hello world";
        std::string next, diff;
        GE_CHECK(editor::BuildInlineReplacement(req.originalText, req, "earth", &next, &diff));
        GE_CHECK_EQ(next, std::string("hello earth"));
    }

    // Empty replacement must fail.
    {
        editor::InlineAiRequest req;
        req.targetLine = 0;
        req.originalText = "a\n";
        std::string next, diff;
        GE_CHECK_FALSE(editor::BuildInlineReplacement(req.originalText, req, "   ", &next, &diff));
    }
}

GE_TEST(ai, inline_session_state_machine_accept_reject_cancel_error) {
    editor::InlineAiSession session;
    std::atomic<int> requesterCalls{0};
    std::atomic<int> cancelCalls{0};
    session.SetRequester(
        [&](const std::string& instruction, const ai::InlineEditContext& ctx,
            std::function<void(const ai::InlineEditResult&)> done) {
            ++requesterCalls;
            GE_CHECK(!instruction.empty());
            GE_CHECK_EQ(ctx.line, 1);
            done(MakeMockResult("```lua\nreplaced_line\n```"));
        });
    session.SetCanceller([&]() { ++cancelCalls; });

    editor::InlineAiRequest req;
    req.file = "demo.gelua";
    req.language = "lua";
    req.targetLine = 1;
    req.lineText = "old_line";
    req.originalText = "first\nold_line\nthird\n";

    // Open -> Input -> Submit -> synchronous Preview.
    session.Open(req);
    GE_CHECK_EQ(static_cast<int>(session.State()), static_cast<int>(editor::InlineAiState::Input));
    session.Submit("把这行改掉");
    GE_CHECK_EQ(static_cast<int>(session.State()), static_cast<int>(editor::InlineAiState::Preview));
    GE_CHECK(requesterCalls.load() == 1);
    GE_CHECK(session.Diff().find("-old_line") != std::string::npos);

    // Accept applies through CodeEditor buffer.
    editor::CodeEditor editor("demo.gelua");
    editor.SetText(req.originalText);
    int programmaticEdits = 0;
    editor.onProgrammaticEdit = [&](editor::CodeEditor&, const std::string&) { ++programmaticEdits; };
    session.Accept(editor);
    GE_CHECK_EQ(static_cast<int>(session.State()), static_cast<int>(editor::InlineAiState::Idle));
    GE_CHECK(editor.Buffer().text.find("replaced_line") != std::string::npos);
    GE_CHECK(programmaticEdits == 1);

    // Reject path leaves the document untouched.
    editor::InlineAiSession rejectSession;
    rejectSession.SetRequester(
        [](const std::string&, const ai::InlineEditContext&,
           std::function<void(const ai::InlineEditResult&)> done) {
            done(MakeMockResult("```lua\nx\n```"));
        });
    rejectSession.Open(req);
    rejectSession.Submit("x");
    GE_CHECK_EQ(static_cast<int>(rejectSession.State()),
                 static_cast<int>(editor::InlineAiState::Preview));
    editor::CodeEditor rejectEditor("demo.gelua");
    rejectEditor.SetText(req.originalText);
    rejectSession.Reject();
    GE_CHECK_EQ(static_cast<int>(rejectSession.State()), static_cast<int>(editor::InlineAiState::Idle));
    GE_CHECK_EQ(rejectEditor.Buffer().text, req.originalText);

    // Cancel while generating invokes the canceller and returns to Idle.
    editor::InlineAiSession cancelSession;
    std::function<void(const ai::InlineEditResult&)> pendingDone;
    cancelSession.SetRequester(
        [&](const std::string&, const ai::InlineEditContext&,
            std::function<void(const ai::InlineEditResult&)> done) { pendingDone = std::move(done); });
    cancelSession.SetCanceller([&]() { ++cancelCalls; });
    cancelSession.Open(req);
    cancelSession.Submit("slow");
    GE_CHECK_EQ(static_cast<int>(cancelSession.State()),
                static_cast<int>(editor::InlineAiState::Generating));
    cancelSession.Cancel();
    GE_CHECK_EQ(static_cast<int>(cancelSession.State()), static_cast<int>(editor::InlineAiState::Idle));
    GE_CHECK(cancelCalls.load() == 1);

    // Error -> Regenerate succeeds.
    editor::InlineAiSession errorSession;
    bool failNext = true;
    errorSession.SetRequester(
        [&](const std::string&, const ai::InlineEditContext&,
            std::function<void(const ai::InlineEditResult&)> done) {
            if (failNext) done(MakeMockResult("", false));
            else done(MakeMockResult("```lua\nok_line\n```"));
        });
    errorSession.Open(req);
    errorSession.Submit("fail once");
    GE_CHECK_EQ(static_cast<int>(errorSession.State()),
                static_cast<int>(editor::InlineAiState::Error));
    GE_CHECK(!errorSession.ErrorMessage().empty());
    failNext = false;
    errorSession.Regenerate();
    GE_CHECK_EQ(static_cast<int>(errorSession.State()),
                static_cast<int>(editor::InlineAiState::Preview));
}

GE_TEST(ai, inline_accept_undo_through_shared_undo_stack) {
    editor::MultiTabCodeEditor tabs;
    UndoStack undo;
    tabs.SetUndoStack(&undo);
    const std::string original = "local a = 1\nlocal b = 2\n";
    editor::CodeEditor* editor = tabs.NewScript("undo_demo.gelua", original);
    GE_CHECK(editor != nullptr);

    editor::InlineAiSession session;
    session.SetRequester(
        [](const std::string&, const ai::InlineEditContext&,
           std::function<void(const ai::InlineEditResult&)> done) {
            done(MakeMockResult("```lua\nlocal a = 100\nlocal b = 2\n```"));
        });
    editor::InlineAiRequest req;
    req.file = "undo_demo.gelua";
    req.targetLine = 0;
    req.lineText = "local a = 1";
    req.originalText = original;
    session.Open(req);
    session.Submit("change a");
    GE_CHECK_EQ(static_cast<int>(session.State()), static_cast<int>(editor::InlineAiState::Preview));
    session.Accept(*editor);
    GE_CHECK(editor->Buffer().text.find("local a = 100") != std::string::npos);
    GE_CHECK(undo.CanUndo());

    undo.Undo();
    GE_CHECK_EQ(editor->Buffer().text, original);
}

GE_TEST(ai, inline_ai_runtime_mock_request_and_callback) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_ai_inline");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(fs::JoinPath(dir, "project"));
    const std::string previousProjectRoot = paths::ProjectRoot();
    paths::SetProjectRoot(fs::JoinPath(dir, "project"));

    Scene scene("InlineScene");
    scene.CreateNode("Hero");
    editor::SceneEditor sceneEditor;
    editor::EditorContext ctx;
    ctx.sceneEditor = &sceneEditor;
    editor::AiEditorFacade facade(&ctx, &sceneEditor);

    const std::string configPath = fs::JoinPath(dir, "ai_config.local.json");
    const std::string auditPath = fs::JoinPath(dir, "ai_audit.log");
    ai::AiRuntime runtime;
    GE_CHECK(runtime.Initialize(&scene, &facade, configPath, auditPath));

    runtime.EnqueueInlineMockReply("```lua\nlocal inline_result = true\n```");

    std::atomic<bool> done{false};
    ai::InlineEditResult captured;
    ai::InlineEditContext context;
    context.file = "demo.gelua";
    context.language = "lua";
    context.line = 0;
    context.lineText = "local x = 1";
    GE_CHECK(runtime.RequestInlineEdit("把 x 改成 true", context,
                                       [&](const ai::InlineEditResult& result) {
                                           captured = result;
                                           done.store(true);
                                       }));
    GE_CHECK(runtime.IsInlineEditRunning());

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done.load() && std::chrono::steady_clock::now() < deadline) {
        runtime.Update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    GE_CHECK(done.load());
    GE_CHECK(captured.ok);
    GE_CHECK(captured.reply.find("inline_result") != std::string::npos);
    GE_CHECK_FALSE(runtime.IsInlineEditRunning());

    runtime.Shutdown();
    paths::SetProjectRoot(previousProjectRoot);
}

#endif // GE_ENABLE_AI
