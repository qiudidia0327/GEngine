#include "GE_Test.h"

#include "core/Application.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/shortcuts/ShortcutManager.h"
#include "editor/theme/GodotTheme.h"
#include "editor/undo/UndoStack.h"
#include "editor/ui/Widgets.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Process.h"
#include "scene/SceneModule.h"
#include "scripting/ScriptModule.h"

#include "imgui.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

using namespace ge;
using namespace ge::editor;

namespace {

class AddValueCommand : public ICommand {
public:
    AddValueCommand(int* target, int value, std::vector<std::string>* log)
        : m_target(target), m_value(value), m_log(log) {}
    void Execute() override {
        *m_target += m_value;
        m_log->push_back("exec:" + std::to_string(m_value));
    }
    void Undo() override {
        *m_target -= m_value;
        m_log->push_back("undo:" + std::to_string(m_value));
    }
    std::string Name() const override { return "Add " + std::to_string(m_value); }

private:
    int* m_target;
    int m_value;
    std::vector<std::string>* m_log;
};

} // namespace

GE_TEST(editor, godot_theme_palette_and_style) {
    using namespace ge::editor::theme;
    // Palette constants match the Fusion Engine-inspired design spec (#080c14 / #0d1420 / #39d3ff).
    GE_CHECK_NEAR(GodotTheme::BaseColor().x, 0x08 / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::BaseColor().y, 0x0c / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::BaseColor().z, 0x14 / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::PanelColor().x, 0x0d / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::AccentColor().x, 0x39 / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::AccentColor().y, 0xd3 / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::AccentColor().z, 0xff / 255.0f, 1e-4f);
    GE_CHECK(GodotTheme::SelectionColor().w < 1.0f);

    // Applying the theme works headlessly (no renderer attached) and sets style metrics.
    IMGUI_CHECKVERSION();
    ImGuiContext* prev = ImGui::GetCurrentContext();
    ImGui::CreateContext();
    GodotTheme::Apply();
    ImGuiStyle& style = ImGui::GetStyle();
    GE_CHECK_NEAR(style.WindowRounding, GodotTheme::kWindowRounding, 1e-4f);
    GE_CHECK_NEAR(style.FrameRounding, GodotTheme::kFrameRounding, 1e-4f);
    GE_CHECK_NEAR(style.WindowPadding.x, GodotTheme::kPanelPadding, 1e-4f);
    GE_CHECK_NEAR(style.Colors[ImGuiCol_WindowBg].x, GodotTheme::PanelColor().x, 1e-5f);
    GE_CHECK_NEAR(style.Colors[ImGuiCol_ButtonHovered].x, GodotTheme::AccentHover().x, 1e-5f);
    GE_CHECK_NEAR(style.Colors[ImGuiCol_DockingPreview].w, 0.6f, 1e-4f);

    // UI transition easing used by tab slide / view fades: clamped cubic ease-out.
    GE_CHECK_NEAR(ui::EaseOutCubic(-1.0f), 0.0f, 1e-5f);
    GE_CHECK_NEAR(ui::EaseOutCubic(0.0f), 0.0f, 1e-5f);
    GE_CHECK_NEAR(ui::EaseOutCubic(0.5f), 0.875f, 1e-5f);
    GE_CHECK_NEAR(ui::EaseOutCubic(1.0f), 1.0f, 1e-5f);
    GE_CHECK_NEAR(ui::EaseOutCubic(2.5f), 1.0f, 1e-5f);

    // Repeated Apply() calls (settings theme/accent toggles at 150% DPI) must be idempotent:
    // WindowMinSize stays minimal so fixed-height toolbar/status windows are never clamped and
    // other metrics do not compound-scale into a growing dark overlay.
    GodotTheme::SetLightTheme(true);
    GodotTheme::Apply(1.5f);
    const float padX = style.WindowPadding.x;
    const float hoverPad = style.WindowBorderHoverPadding;
    GE_CHECK(style.WindowMinSize.x >= 1.0f && style.WindowMinSize.x < 24.0f);
    GE_CHECK(style.WindowMinSize.y >= 1.0f && style.WindowMinSize.y < 24.0f);
    for (int i = 0; i < 6; ++i) {
        GodotTheme::SetLightTheme(i % 2 == 0);
        GodotTheme::Apply(1.5f);
    }
    GE_CHECK(style.WindowMinSize.x >= 1.0f && style.WindowMinSize.x < 24.0f);
    GE_CHECK(style.WindowMinSize.y >= 1.0f && style.WindowMinSize.y < 24.0f);
    GE_CHECK_NEAR(style.WindowPadding.x, padX, 1e-4f);
    GE_CHECK_NEAR(style.WindowBorderHoverPadding, hoverPad, 1e-4f);
    GodotTheme::SetLightTheme(false);
    GodotTheme::Apply();

    ImGui::DestroyContext();
    (void)prev;
}

GE_TEST(editor, undo_redo_stack) {
    UndoStack stack(3);
    int value = 0;
    std::vector<std::string> log;
    GE_CHECK_FALSE(stack.CanUndo());
    GE_CHECK_FALSE(stack.Undo());

    stack.Push(std::make_unique<AddValueCommand>(&value, 5, &log));
    stack.Push(std::make_unique<AddValueCommand>(&value, 7, &log));
    GE_CHECK_EQ(value, 12);
    GE_CHECK_EQ(static_cast<int>(stack.UndoCount()), 2);
    GE_CHECK_EQ(stack.UndoName(), std::string("Add 7"));

    GE_CHECK(stack.Undo());
    GE_CHECK_EQ(value, 5);
    GE_CHECK_EQ(static_cast<int>(stack.RedoCount()), 1);
    GE_CHECK(stack.Redo());
    GE_CHECK_EQ(value, 12);
    GE_CHECK_EQ(static_cast<int>(stack.RedoCount()), 0);

    // New command clears the redo history.
    stack.Undo();
    stack.Push(std::make_unique<AddValueCommand>(&value, 1, &log));
    GE_CHECK_EQ(value, 6);
    GE_CHECK_FALSE(stack.CanRedo());

    // Max depth trims the oldest commands.
    for (int i = 0; i < 5; ++i) stack.Push(std::make_unique<AddValueCommand>(&value, 1, &log));
    GE_CHECK_EQ(static_cast<int>(stack.UndoCount()), 3);
    stack.Clear();
    GE_CHECK_FALSE(stack.CanUndo());
    GE_CHECK_EQ(value, 11);
}

GE_TEST(editor, shortcut_manager_defaults_and_conflicts) {
    ShortcutManager sm;
    sm.RegisterDefaults();
    // Table 4.8 coverage.
    GE_CHECK_GT(static_cast<int>(sm.All().size()), 27);
    const Shortcut* save = sm.Find("save");
    GE_CHECK_NOT_NULL(save);
    GE_CHECK(save->binding.ctrl);
    GE_CHECK_EQ(save->binding.key, ImGuiKey_S);
    GE_CHECK_EQ(save->binding.ToString(), std::string("Ctrl+S"));
    GE_CHECK_EQ(sm.Find("workspace_4")->binding.ToString(), std::string("Ctrl+4"));
    GE_CHECK_EQ(sm.Find("play")->binding.ToString(), std::string("F5"));
    GE_CHECK_EQ(sm.Find("stop")->binding.ToString(), std::string("F6"));
    GE_CHECK_EQ(sm.Find("pause")->binding.ToString(), std::string("F7"));
    GE_CHECK_EQ(sm.Find("gizmo_move")->binding.ToString(), std::string("W"));
    GE_CHECK_EQ(sm.Find("search_global")->binding.ToString(), std::string("Ctrl+Shift+F"));
    GE_CHECK_EQ(sm.Find("autocomplete")->binding.ToString(), std::string("Ctrl+Space"));
    GE_CHECK_EQ(sm.Find("toggle_comment")->binding.ToString(), std::string("Ctrl+Slash"));
    // Default table has no conflicts.
    GE_CHECK(sm.FindConflicts().empty());

    // Parse / ToString roundtrip.
    const ShortcutBinding parsed = ShortcutBinding::Parse("Ctrl+Shift+S");
    GE_CHECK(parsed == ShortcutBinding::Parse("Ctrl+Shift+S"));
    GE_CHECK(parsed.ToString() == "Ctrl+Shift+S");
    GE_CHECK(ShortcutBinding::Parse("Ctrl+s") == save->binding); // case-insensitive key
    GE_CHECK_FALSE(ShortcutBinding::Parse("Ctrl+NoSuchKey").IsValid());

    // Trigger dispatches actions.
    int calls = 0;
    sm.SetAction("play", [&]() { ++calls; });
    GE_CHECK(sm.Trigger("play"));
    GE_CHECK_EQ(calls, 1);
    GE_CHECK_FALSE(sm.Trigger("no_such_shortcut"));

    // Rebinding onto an existing binding produces conflicts.
    GE_CHECK(sm.Rebind("undo", save->binding));
    const auto conflicts = sm.FindConflicts();
    GE_CHECK(std::find(conflicts.begin(), conflicts.end(), "undo") != conflicts.end());
    GE_CHECK(std::find(conflicts.begin(), conflicts.end(), "save") != conflicts.end());
    GE_CHECK(sm.IsConflicting("save"));
    GE_CHECK_FALSE(sm.Rebind("undo", ShortcutBinding{})); // invalid binding rejected
    GE_CHECK_FALSE(sm.Rebind("no_such", ShortcutBinding::Parse("Ctrl+Z")));

    // Persistence to user_settings.json (overrides only).
    const std::string path = fs::JoinPath(paths::BuildTmpDir(), "unit_editor/user_settings.json");
    fs::RemoveFile(path);
    GE_CHECK(sm.SaveToFile(path));
    ShortcutManager loaded;
    loaded.RegisterDefaults();
    GE_CHECK(loaded.LoadFromFile(path));
    GE_CHECK(loaded.Find("undo")->binding.ToString() == "Ctrl+S");
    GE_CHECK(loaded.Find("save")->binding.ToString() == "Ctrl+S");
    // Reset restores defaults and clears conflicts.
    loaded.ResetToDefaults();
    GE_CHECK(loaded.FindConflicts().empty());
    GE_CHECK(loaded.Find("undo")->binding.ToString() == "Ctrl+Z");
    fs::RemoveFile(path);
}

GE_TEST(editor, i18n_switch_and_fallback) {
    I18n& i18n = I18n::Get();
    i18n.Initialize("zh-CN");
    GE_CHECK(i18n.HasKey("menu.file"));
    GE_CHECK_EQ(tr("menu.file"), std::string("文件"));
    GE_CHECK_EQ(tr("menu.help"), std::string("帮助"));
    GE_CHECK_GT(static_cast<int>(i18n.KeyCount()), 40);

    // English translation reserved and switchable.
    GE_CHECK(i18n.SetLanguage("en-US"));
    GE_CHECK_EQ(i18n.Language(), std::string("en-US"));
    GE_CHECK_EQ(tr("menu.file"), std::string("File"));
    GE_CHECK(i18n.SetLanguage("zh-CN"));
    GE_CHECK_EQ(tr("menu.file"), std::string("文件"));

    // Unknown language rejected; missing key falls back to the key text itself.
    GE_CHECK_FALSE(i18n.SetLanguage("xx-YY"));
    GE_CHECK_EQ(tr("no.such.key"), std::string("no.such.key"));
    GE_CHECK_EQ(trf("Hello %s %d", "world", 7), std::string("Hello world 7"));
}

GE_TEST(editor, play_state_transitions) {
    AppOptions opts;
    opts.headless = true;
    Application app(opts);
    RegisterDefaultEngineModules(app);
    RegisterScriptingModule(app);
    GE_CHECK(app.Initialize("GEEditor"));

    SceneModule* sceneModule = app.FindModule<SceneModule>();
    ScriptModule* scriptModule = app.FindModule<ScriptModule>();
    GE_CHECK_NOT_NULL(sceneModule);
    GE_CHECK_NOT_NULL(scriptModule);
    // Headless runs simulate by default (smoke tests rely on it).
    GE_CHECK(sceneModule->IsSimulationEnabled());

    EditorContext ctx;
    ctx.app = &app;
    ctx.sceneModule = sceneModule;
    ctx.scriptModule = scriptModule;
    // Editor starts stopped (editing mode).
    sceneModule->SetSimulationEnabled(false);
    ctx.playState = PlayState::Stopped;

    ctx.Play();
    GE_CHECK(ctx.playState == PlayState::Playing);
    GE_CHECK(sceneModule->IsSimulationEnabled());
    GE_CHECK_FALSE(sceneModule->IsSimulationPaused());

    ctx.PauseResume();
    GE_CHECK(ctx.playState == PlayState::Paused);
    GE_CHECK(sceneModule->IsSimulationPaused());
    ctx.PauseResume();
    GE_CHECK(ctx.playState == PlayState::Playing);
    GE_CHECK_FALSE(sceneModule->IsSimulationPaused());

    ctx.Stop();
    GE_CHECK(ctx.playState == PlayState::Stopped);
    GE_CHECK_FALSE(sceneModule->IsSimulationEnabled());
    GE_CHECK_FALSE(sceneModule->IsSimulationPaused());

    // Workspaces 1..6 within range.
    ctx.SetWorkspace(Workspace::Blueprint);
    GE_CHECK(ctx.workspace == Workspace::Blueprint);
    ctx.SetWorkspace(static_cast<Workspace>(99)); // out-of-range ignored
    GE_CHECK(ctx.workspace == Workspace::Blueprint);
}

GE_TEST(editor, separate_game_window_play) {
    AppOptions opts;
    opts.headless = true;
    Application app(opts);
    RegisterDefaultEngineModules(app);
    RegisterScriptingModule(app);
    GE_CHECK(app.Initialize("GEEditor"));

    SceneModule* sceneModule = app.FindModule<SceneModule>();
    ScriptModule* scriptModule = app.FindModule<ScriptModule>();
    GE_CHECK_NOT_NULL(sceneModule);
    GE_CHECK_NOT_NULL(scriptModule);

    EditorContext ctx;
    ctx.app = &app;
    ctx.sceneModule = sceneModule;
    ctx.scriptModule = scriptModule;
    sceneModule->SetSimulationEnabled(false);
    ctx.playState = PlayState::Stopped;

    int launches = 0;
    int closes = 0;
    bool running = false;
    ctx.launchGameWindow = [&]() {
        ++launches;
        running = true;
        return true;
    };
    ctx.closeGameWindow = [&]() {
        ++closes;
        running = false;
    };
    ctx.isGameWindowRunning = [&]() { return running; };

    // Play opens the separate game window; editor-side simulation stays off.
    ctx.Play();
    GE_CHECK(ctx.playState == PlayState::Playing);
    GE_CHECK(ctx.gameWindowActive);
    GE_CHECK_EQ(launches, 1);
    GE_CHECK_FALSE(sceneModule->IsSimulationEnabled());

    // Pause does not disturb in-editor simulation while the external window owns the session.
    ctx.PauseResume();
    GE_CHECK(ctx.playState == PlayState::Playing);
    GE_CHECK_FALSE(sceneModule->IsSimulationPaused());
    ctx.PollPlayState(); // still running -> stays Playing
    GE_CHECK(ctx.playState == PlayState::Playing);

    // Stop terminates the game window and returns to Stopped.
    ctx.Stop();
    GE_CHECK(ctx.playState == PlayState::Stopped);
    GE_CHECK_FALSE(ctx.gameWindowActive);
    GE_CHECK_EQ(closes, 1);

    // Closing the game window by hand (Alt+F4 / X) resets the editor to Stopped on poll.
    ctx.Play();
    GE_CHECK_EQ(launches, 2);
    running = false;
    ctx.PollPlayState();
    GE_CHECK(ctx.playState == PlayState::Stopped);
    GE_CHECK_FALSE(ctx.gameWindowActive);
    GE_CHECK_EQ(closes, 1); // already gone: no extra terminate

    // Launch failure falls back to the legacy in-editor simulation.
    ctx.launchGameWindow = [&]() {
        ++launches;
        return false;
    };
    ctx.Play();
    GE_CHECK(ctx.playState == PlayState::Playing);
    GE_CHECK_FALSE(ctx.gameWindowActive);
    GE_CHECK(sceneModule->IsSimulationEnabled());
    ctx.Stop();
    GE_CHECK(ctx.playState == PlayState::Stopped);

    // Visible-process API rejects invalid inputs safely.
    std::string err;
    GE_CHECK_EQ(platform::LaunchVisibleProcess("", {}, "", &err),
                static_cast<platform::VisibleProcessHandle>(0));
    GE_CHECK_FALSE(err.empty());
    GE_CHECK_FALSE(platform::IsVisibleProcessRunning(0));
    platform::TerminateVisibleProcess(0); // no-op
}
