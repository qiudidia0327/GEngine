// GEngine 4.0 "操作与 UI 人性化打磨" module tests (suite: ui).
// Covers: workspace enum/key/shortcut mapping, workspace icon table, shortcut table
// integrity (no conflicts, workspace_1..10 bound), zh/en i18n alignment, and the
// pure responsive tab-bar layout decision.
#include "GE_Test.h"

#include "editor/shell/EditorContext.h"
#include "editor/shell/EditorShell.h"
#include "editor/ui/Widgets.h"
#include "editor/shortcuts/ShortcutManager.h"
#include "nlohmann/json.hpp"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <string>
#include <vector>

using namespace ge;
using namespace ge::editor;

namespace {

std::string ReadText(const std::string& path) {
    std::string text;
    fs::ReadTextFile(path, text);
    return text;
}

} // namespace

GE_TEST(ui, workspace_enum_keys_and_shortcut_text) {
    GE_CHECK_EQ(static_cast<int>(Workspace::Count), 10);

    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::Scene)), "ws.scene");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::Scene2D)), "ws.2d");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::Scene3D)), "ws.3d");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::Blueprint)), "ws.blueprint");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::Script)), "ws.script");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::AI)), "ws.ai");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::Sheet)), "ws.sheet");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::Animation)), "ws.animation");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::AudioLab)), "ws.audio");
    GE_CHECK_EQ(std::string(WorkspaceKey(Workspace::TileMap)), "ws.tilemap");

    // Workspace 0..8 -> Ctrl+1..Ctrl+9; the 10th (TileMap) -> Ctrl+0.
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::Scene), "Ctrl+1");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::Scene2D), "Ctrl+2");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::Scene3D), "Ctrl+3");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::Blueprint), "Ctrl+4");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::Script), "Ctrl+5");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::AI), "Ctrl+6");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::Sheet), "Ctrl+7");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::Animation), "Ctrl+8");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::AudioLab), "Ctrl+9");
    GE_CHECK_EQ(WorkspaceShortcutText(Workspace::TileMap), "Ctrl+0");
    GE_CHECK(WorkspaceShortcutText(static_cast<Workspace>(99)).empty());
}

GE_TEST(ui, workspace_icon_table_matches_count) {
    GE_CHECK_EQ(ui::kWorkspaceIconCount, 10);
    for (int i = 0; i < ui::kWorkspaceIconCount; ++i) {
        const ui::Icon icon = ui::WorkspaceIcon(i);
        GE_CHECK(icon != ui::Icon::Dot); // every slot has a real icon
    }
    GE_CHECK(ui::WorkspaceIcon(-1) == ui::Icon::Dot);
    GE_CHECK(ui::WorkspaceIcon(100) == ui::Icon::Dot);
}

GE_TEST(ui, shortcut_table_workspace_bindings_and_no_conflicts) {
    ShortcutManager sm;
    sm.RegisterDefaults();
    RegisterWorkspaceSwitchShortcuts(sm);

    const auto& all = sm.All();
    GE_CHECK_GE(all.size(), static_cast<size_t>(30));

    // workspace_1..10 all exist and carry a global Ctrl binding.
    for (int i = 1; i <= 10; ++i) {
        const Shortcut* sc = sm.Find("workspace_" + std::to_string(i));
        GE_CHECK_MSG(sc != nullptr, ("missing workspace_" + std::to_string(i)).c_str());
        if (sc != nullptr) {
            GE_CHECK(sc->def.defaultBinding.key != ImGuiKey_None);
            GE_CHECK(sc->def.defaultBinding.ctrl);
            GE_CHECK_EQ(sc->def.panel, std::string("global"));
        }
    }

    // Exact default keys: Ctrl+1..9 then Ctrl+0 for the 10th workspace.
    const struct Expected {
        const char* id;
        ImGuiKey key;
    } expected[] = {{"workspace_1", ImGuiKey_1}, {"workspace_2", ImGuiKey_2},
                    {"workspace_3", ImGuiKey_3}, {"workspace_4", ImGuiKey_4},
                    {"workspace_5", ImGuiKey_5}, {"workspace_6", ImGuiKey_6},
                    {"workspace_7", ImGuiKey_7}, {"workspace_8", ImGuiKey_8},
                    {"workspace_9", ImGuiKey_9}, {"workspace_10", ImGuiKey_0}};
    for (const auto& e : expected) {
        const Shortcut* sc = sm.Find(e.id);
        GE_CHECK(sc != nullptr);
        if (sc != nullptr) {
            GE_CHECK_EQ(static_cast<int>(sc->def.defaultBinding.key), static_cast<int>(e.key));
        }
    }

    const std::vector<std::string> conflicts = sm.FindConflicts();
    GE_CHECK_MSG(conflicts.empty(), "default shortcut table must have no conflicts");
}

GE_TEST(ui, i18n_zh_en_keys_aligned_and_non_empty) {
    const std::string i18nDir = fs::JoinPath(paths::AssetsDir(), "i18n");
    const std::string zhText = ReadText(fs::JoinPath(i18nDir, "zh-CN.json"));
    const std::string enText = ReadText(fs::JoinPath(i18nDir, "en-US.json"));
    GE_CHECK(!zhText.empty());
    GE_CHECK(!enText.empty());

    nlohmann::json zh = nlohmann::json::parse(zhText);
    nlohmann::json en = nlohmann::json::parse(enText);
    GE_CHECK(zh.is_object());
    GE_CHECK(en.is_object());
    GE_CHECK_EQ(zh.size(), en.size());

    for (auto it = zh.begin(); it != zh.end(); ++it) {
        GE_CHECK(en.contains(it.key()));
        GE_CHECK(it.value().is_string());
        GE_CHECK(!it.value().get<std::string>().empty());
        const auto& enValue = en[it.key()];
        GE_CHECK(enValue.is_string());
        GE_CHECK(!enValue.get<std::string>().empty());
    }

    // The ui module fragment must itself be a valid, aligned pair when present.
    const std::string fragDir = fs::JoinPath(paths::EngineRoot(), "src/editor/ui/i18n");
    if (fs::IsDirectory(fragDir)) {
        const std::string fzh = ReadText(fs::JoinPath(fragDir, "zh-CN.json"));
        const std::string fen = ReadText(fs::JoinPath(fragDir, "en-US.json"));
        if (!fzh.empty() && !fen.empty()) {
            nlohmann::json fz = nlohmann::json::parse(fzh);
            nlohmann::json fe = nlohmann::json::parse(fen);
            GE_CHECK_EQ(fz.size(), fe.size());
            for (auto it = fz.begin(); it != fz.end(); ++it) {
                GE_CHECK(fe.contains(it.key()));
                GE_CHECK(!it.value().get<std::string>().empty());
                GE_CHECK(!fe[it.key()].get<std::string>().empty());
            }
        }
    }
}

GE_TEST(ui, tab_bar_layout_three_responsive_modes) {
    const float fullW[10] = {90.0f, 90.0f, 90.0f, 90.0f, 90.0f,
                             90.0f, 90.0f, 90.0f, 90.0f, 90.0f};
    constexpr float kCompact = 40.0f;
    constexpr float kGap = 4.0f;
    constexpr float kPad = 4.0f;
    constexpr float kMore = 44.0f;

    // Wide center region: full icon+label tabs.
    const ui::TabBarLayout wide =
        ui::ComputeTabBarLayout(1400.0f, 10, fullW, kCompact, kGap, kPad, kMore);
    GE_CHECK_EQ(static_cast<int>(wide.mode), static_cast<int>(ui::TabBarMode::FullLabels));
    GE_CHECK_EQ(wide.blockW, 2.0f * kPad + 10.0f * 90.0f + 9.0f * kGap);

    // Medium region: full labels do not fit, compact icon tabs do.
    const ui::TabBarLayout medium =
        ui::ComputeTabBarLayout(700.0f, 10, fullW, kCompact, kGap, kPad, kMore);
    GE_CHECK_EQ(static_cast<int>(medium.mode), static_cast<int>(ui::TabBarMode::CompactIcons));
    GE_CHECK_EQ(medium.tabW, kCompact);

    // Narrow region: only a subset of icon tabs plus the More button.
    const ui::TabBarLayout narrow =
        ui::ComputeTabBarLayout(200.0f, 10, fullW, kCompact, kGap, kPad, kMore);
    GE_CHECK_EQ(static_cast<int>(narrow.mode), static_cast<int>(ui::TabBarMode::Overflow));
    GE_CHECK_GT(narrow.visibleCount, 0);
    GE_CHECK_LT(narrow.visibleCount, 10);

    // Degenerate widths must not crash or claim visible tabs.
    const ui::TabBarLayout zero =
        ui::ComputeTabBarLayout(0.0f, 10, fullW, kCompact, kGap, kPad, kMore);
    GE_CHECK_EQ(static_cast<int>(zero.mode), static_cast<int>(ui::TabBarMode::Overflow));
    GE_CHECK_EQ(zero.visibleCount, 0);
    const ui::TabBarLayout empty =
        ui::ComputeTabBarLayout(500.0f, 0, nullptr, kCompact, kGap, kPad, kMore);
    GE_CHECK_EQ(empty.visibleCount, 0);
}
