#include "GE_Test.h"

#include "components/BehaviorComponent.h"
#include "components/ComponentRegistry.h"
#include "components/EventSheetComponent.h"
#include "editor/theme/GodotTheme.h"
#include "editor/welcome/DeveloperAccount.h"
#include "editor/welcome/WelcomeScreen.h"
#include "math/Math.h"
#include "nlohmann/json.hpp"
#include "platform/Input.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <memory>
#include <string>

using namespace ge;

namespace {

SheetRule MakeRule(const char* event, const char* param = "", float value = 1.0f) {
    SheetRule r;
    r.event = event;
    r.param = param;
    r.value = value;
    return r;
}

SheetAction MakeAction(const char* type, float x = 0.0f, float y = 0.0f) {
    SheetAction a;
    a.type = type;
    a.x = x;
    a.y = y;
    return a;
}

} // namespace

// ---- GEBehavior: preset behavior component ----
GE_TEST(beginner, behavior_registry_roundtrip) {
    ComponentRegistry& reg = ComponentRegistry::Get();
    GE_CHECK(reg.Has("BehaviorComponent"));
    GE_CHECK(reg.Has("EventSheetComponent"));

    auto comp = reg.Create("BehaviorComponent");
    GE_CHECK_NOT_NULL(comp);
    auto* b = dynamic_cast<BehaviorComponent*>(comp.get());
    GE_CHECK_NOT_NULL(b);
    b->behavior = "chase";
    b->speed = 3.5f;
    b->targetName = "Hero";
    b->stopDistance = 1.25f;
    b->axis = Vec3{0.0f, 1.0f, 0.0f};

    const nlohmann::json j = reg.ToJson(*comp);
    GE_CHECK_EQ(j.value("type", std::string()), std::string("BehaviorComponent"));
    auto loaded = reg.FromJson(j);
    GE_CHECK_NOT_NULL(loaded);
    auto* b2 = dynamic_cast<BehaviorComponent*>(loaded.get());
    GE_CHECK_NOT_NULL(b2);
    GE_CHECK_EQ(b2->behavior, std::string("chase"));
    GE_CHECK_NEAR(b2->speed, 3.5f, 1e-5f);
    GE_CHECK_NEAR(b2->stopDistance, 1.25f, 1e-5f);
    GE_CHECK_EQ(b2->targetName, std::string("Hero"));
    GE_CHECK_NEAR(b2->axis.y, 1.0f, 1e-6f);
}

GE_TEST(beginner, behavior_spin_and_bob) {
    Scene scene("S");
    Node* spinner = scene.CreateNode("Spinner");
    auto* spin = spinner->AddComponent(std::make_unique<BehaviorComponent>());
    spin->behavior = "spin";
    spin->speed = 90.0f;
    spin->axis = Vec3{0.0f, 0.0f, 1.0f};

    Node* bobber = scene.CreateNode("Bobber");
    auto* bob = bobber->AddComponent(std::make_unique<BehaviorComponent>());
    bob->behavior = "bob";
    bob->amplitude = 2.0f;
    bob->frequency = 0.5f;

    scene.Start();
    scene.Update(0.5f);
    GE_CHECK_NEAR(spinner->RotationEuler().z, 45.0f, 1e-3f);
    // t = 0.5s -> sin(0.5 * 0.5 * 2pi) = sin(pi/2) = 1 -> y = +2
    GE_CHECK_NEAR(bobber->Position().y, 2.0f, 1e-4f);
    scene.Update(0.5f);
    GE_CHECK_NEAR(spinner->RotationEuler().z, 90.0f, 1e-3f);
    // t = 1.0s -> sin(pi) = 0
    GE_CHECK_NEAR(bobber->Position().y, 0.0f, 1e-3f);
}

GE_TEST(beginner, behavior_chase_stops_at_distance) {
    Scene scene("S");
    Node* player = scene.CreateNode("Player");
    player->SetPosition(Vec3{10.0f, 0.0f, 0.0f});
    Node* chaser = scene.CreateNode("Chaser");
    auto* chase = chaser->AddComponent(std::make_unique<BehaviorComponent>());
    chase->behavior = "chase";
    chase->speed = 4.0f;
    chase->stopDistance = 1.0f;
    chase->targetName = "Player";

    scene.Start();
    for (int i = 0; i < 10; ++i) scene.Update(0.5f); // 20 units of potential travel
    GE_CHECK_NEAR(chaser->Position().x, 9.0f, 1e-3f); // stops 1 unit short of Player
    GE_CHECK_NEAR(chaser->Position().y, 0.0f, 1e-3f);
}

GE_TEST(beginner, behavior_keyboard_move_and_lifetime) {
    Scene scene("S");
    Node* player = scene.CreateNode("Player");
    auto* kb = player->AddComponent(std::make_unique<BehaviorComponent>());
    kb->behavior = "keyboard_move";
    kb->speed = 10.0f;

    Input::Get().Reset();
    Input::Get().OnKeyDown(Key::D);
    scene.Start();
    scene.Update(0.5f);
    GE_CHECK_NEAR(player->Position().x, 5.0f, 1e-3f);
    Input::Get().Reset();

    Node* fx = scene.CreateNode("Fx");
    auto* life = fx->AddComponent(std::make_unique<BehaviorComponent>());
    life->behavior = "lifetime";
    life->lifetime = 0.3f;

    scene.Update(0.2f);
    GE_CHECK(scene.FindNodeByName("Fx") != nullptr);
    scene.Update(0.2f); // 0.4s >= 0.3s -> deferred destroy at end of Update
    GE_CHECK(scene.FindNodeByName("Fx") == nullptr);
}

// ---- GESheet: event sheet component ----
GE_TEST(beginner, sheet_start_actions_and_serialization) {
    ComponentRegistry& reg = ComponentRegistry::Get();
    Scene scene("S");
    Node* hero = scene.CreateNode("Hero");
    auto* sheet = hero->AddComponent(std::make_unique<EventSheetComponent>());
    GE_CHECK_NOT_NULL(sheet);
    SheetRule start = MakeRule("start");
    start.actions.push_back(MakeAction("set_position", 1.0f, 2.0f));
    start.actions.push_back(MakeAction("set_active", 0.0f));
    sheet->rules.push_back(start);

    const nlohmann::json j = reg.ToJson(*sheet);
    GE_CHECK_EQ(j.value("type", std::string()), std::string("EventSheetComponent"));
    auto loaded = reg.FromJson(j);
    GE_CHECK_NOT_NULL(loaded);
    auto* s2 = dynamic_cast<EventSheetComponent*>(loaded.get());
    GE_CHECK_NOT_NULL(s2);
    GE_CHECK_EQ(static_cast<int>(s2->rules.size()), 1);
    GE_CHECK_EQ(s2->rules[0].event, std::string("start"));
    GE_CHECK_EQ(static_cast<int>(s2->rules[0].actions.size()), 2);
    GE_CHECK_EQ(s2->rules[0].actions[0].type, std::string("set_position"));
    GE_CHECK_NEAR(s2->rules[0].actions[0].y, 2.0f, 1e-5f);
    GE_CHECK_NEAR(s2->rules[0].actions[1].x, 0.0f, 1e-6f);

    scene.Start();
    scene.Update(0.016f);
    GE_CHECK_NEAR(hero->Position().x, 1.0f, 1e-5f);
    GE_CHECK_NEAR(hero->Position().y, 2.0f, 1e-5f);
    GE_CHECK(!hero->IsActiveSelf());
}

GE_TEST(beginner, sheet_key_events) {
    Scene scene("S");
    Node* player = scene.CreateNode("Player");
    auto* sheet = player->AddComponent(std::make_unique<EventSheetComponent>());
    SheetRule press = MakeRule("key_pressed", "Space");
    press.actions.push_back(MakeAction("move", 5.0f, 0.0f)); // one-shot: +5 immediately
    sheet->rules.push_back(press);
    SheetRule hold = MakeRule("key_down", "D");
    hold.actions.push_back(MakeAction("move", 10.0f, 0.0f)); // 10 units per second
    sheet->rules.push_back(hold);

    Input::Get().Reset();
    scene.Start();

    Input::Get().BeginFrame();
    Input::Get().OnKeyDown(Key::Space);
    scene.Update(0.1f);
    GE_CHECK_NEAR(player->Position().x, 5.0f, 1e-3f);

    Input::Get().BeginFrame(); // Space released: pressed cleared, D still up
    scene.Update(0.1f);
    GE_CHECK_NEAR(player->Position().x, 5.0f, 1e-3f);

    Input::Get().BeginFrame();
    Input::Get().OnKeyDown(Key::D);
    scene.Update(0.5f);
    GE_CHECK_NEAR(player->Position().x, 10.0f, 1e-3f);

    Input::Get().BeginFrame(); // D still held (no key-up)
    scene.Update(0.5f);
    GE_CHECK_NEAR(player->Position().x, 15.0f, 1e-3f);
    Input::Get().Reset();
}

GE_TEST(beginner, sheet_timer_near_and_destroy) {
    Scene scene("S");
    Node* a = scene.CreateNode("A");
    Node* b = scene.CreateNode("B");
    b->SetPosition(Vec3{5.0f, 0.0f, 0.0f});
    auto* sheet = a->AddComponent(std::make_unique<EventSheetComponent>());

    SheetRule timer = MakeRule("timer", "", 0.5f);
    timer.actions.push_back(MakeAction("move", 2.0f, 0.0f)); // +2 per tick
    sheet->rules.push_back(timer);

    SheetRule nearRule = MakeRule("near", "B", 1.5f);
    SheetAction destroy = MakeAction("destroy");
    destroy.target = "B";
    nearRule.actions.push_back(destroy);
    sheet->rules.push_back(nearRule);

    scene.Start();
    scene.Update(0.5f); // tick 1 -> A.x = 2 (distance 3: not near yet)
    GE_CHECK_NEAR(a->Position().x, 2.0f, 1e-4f);
    GE_CHECK(scene.FindNodeByName("B") != nullptr);
    scene.Update(0.5f); // tick 2 -> A.x = 4 (distance 1 <= 1.5) -> destroy B (deferred)
    GE_CHECK_NEAR(a->Position().x, 4.0f, 1e-4f);
    GE_CHECK(scene.FindNodeByName("B") == nullptr);
}

GE_TEST(beginner, sheet_bad_parameters_warn_without_crashing) {
    Scene scene("S");
    Node* n = scene.CreateNode("N");
    auto* sheet = n->AddComponent(std::make_unique<EventSheetComponent>());
    SheetRule update = MakeRule("update");
    SheetAction move = MakeAction("move", 1.0f, 0.0f);
    move.target = "NoSuchNode"; // missing target -> warning once, no crash
    update.actions.push_back(move);
    update.actions.push_back(MakeAction("unknown_action"));
    sheet->rules.push_back(update);

    SheetRule badKey = MakeRule("key_pressed", "NoSuchKey"); // warning once, never fires
    badKey.actions.push_back(MakeAction("print"));
    sheet->rules.push_back(badKey);

    SheetRule sound = MakeRule("start");
    SheetAction play = MakeAction("play_sound");
    play.text = ""; // missing path -> warning, no crash
    sound.actions.push_back(play);
    sheet->rules.push_back(sound);

    scene.Start();
    scene.Update(0.1f);
    scene.Update(0.1f);
    GE_CHECK_NEAR(n->Position().x, 0.0f, 1e-6f);
}

// ---- Personalization ----
GE_TEST(beginner, accent_color_override) {
    using namespace ge::editor::theme;
    GodotTheme::SetLightTheme(false);
    GodotTheme::ClearAccentColor();
    GE_CHECK(!GodotTheme::HasAccentOverride());
    GE_CHECK_EQ(GodotTheme::AccentColorHex(), std::string());

    GE_CHECK(GodotTheme::SetAccentColorHex("ff8800"));
    GE_CHECK(GodotTheme::HasAccentOverride());
    GE_CHECK_EQ(GodotTheme::AccentColorHex(), std::string("ff8800"));
    GE_CHECK_NEAR(GodotTheme::AccentColor().x, 1.0f, 1e-3f);
    GE_CHECK_NEAR(GodotTheme::AccentColor().y, 0x88 / 255.0f, 1e-2f);
    GE_CHECK_NEAR(GodotTheme::AccentColor().z, 0.0f, 1e-3f);
    // Derived tones follow the single accent override.
    GE_CHECK(GodotTheme::AccentHover().y > GodotTheme::AccentColor().y + 0.05f);
    GE_CHECK(GodotTheme::AccentActive().y < GodotTheme::AccentColor().y - 0.05f);
    GE_CHECK_NEAR(GodotTheme::SelectionColor().w, 0.32f, 1e-4f);

    // "#rrggbb" form is accepted.
    GE_CHECK(GodotTheme::SetAccentColorHex("#36c9a8"));
    GE_CHECK_EQ(GodotTheme::AccentColorHex(), std::string("36c9a8"));

    // Invalid hex warns and falls back to the default palette.
    GE_CHECK(!GodotTheme::SetAccentColorHex("nothex"));
    GE_CHECK(!GodotTheme::HasAccentOverride());
    GE_CHECK_NEAR(GodotTheme::AccentColor().x, 0x39 / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::AccentColor().y, 0xd3 / 255.0f, 1e-4f);
    GE_CHECK_NEAR(GodotTheme::AccentColor().z, 0xff / 255.0f, 1e-4f);

    // Empty string clears the override.
    GE_CHECK(GodotTheme::SetAccentColorHex("ff8800"));
    GE_CHECK(GodotTheme::SetAccentColorHex(""));
    GE_CHECK(!GodotTheme::HasAccentOverride());
    GodotTheme::ClearAccentColor();
    // Typewriter replay helper is safe to call before any frame was drawn.
    ge::editor::ResetWelcomeTypewriter();
}

GE_TEST(beginner, developer_registration_helpers) {
    GE_CHECK(ge::editor::IsValidEmail("dev@example.com"));
    GE_CHECK(ge::editor::IsValidEmail("a.b+tag@studio.example.cn"));
    GE_CHECK(!ge::editor::IsValidEmail(""));
    GE_CHECK(!ge::editor::IsValidEmail("nope"));
    GE_CHECK(!ge::editor::IsValidEmail("@example.com"));
    GE_CHECK(!ge::editor::IsValidEmail("dev@example"));
    const std::string pass = ge::editor::MakeDeveloperPass("dev@example.com");
    GE_CHECK_EQ(pass.rfind("VEE-GE4-", 0), 0u);
    GE_CHECK_EQ(pass.size(), 12u);
    GE_CHECK_EQ(pass, ge::editor::MakeDeveloperPass("dev@example.com"));
    GE_CHECK(pass != ge::editor::MakeDeveloperPass("other@example.com"));
    // Cross-client vectors mirrored 1:1 in website/index.html (email normalized to lowercase).
    GE_CHECK_EQ(ge::editor::NormalizeDeveloperEmail("  QiuDiDia@QQ.com "),
                std::string("qiudidia@qq.com"));
    GE_CHECK_EQ(ge::editor::MakeDeveloperPass("KaLi@Example.COM"),
                std::string("VEE-GE4-4330"));
    GE_CHECK_EQ(ge::editor::DeveloperAccountKey("kali@example.com"),
                std::string("g4u_0dae7e02"));
    GE_CHECK_EQ(ge::editor::DeveloperAccountMetaKey("kali@example.com"),
                std::string("g4u_0dae7e02_m"));
}

GE_TEST(beginner, developer_account_profile_chunks_roundtrip) {
    uint64_t meta = 0;
    const std::string name = "开发者 Kali";
    const std::string project = "像素肉鸽 / 3D 冒险 🎮";
    const std::vector<uint64_t> chunks =
        ge::editor::EncodeDeveloperProfileChunks(name, 2, project, &meta);
    GE_CHECK(!chunks.empty());
    GE_CHECK_EQ(static_cast<size_t>(meta & 0xFFu), size_t{8});
    GE_CHECK_EQ(static_cast<int>((meta >> 8) & 0xFu), 2);
    GE_CHECK_GT(static_cast<size_t>((meta >> 12) & 0xFFu), 0u);
    // UTF-16 code unit count (emoji contributes a surrogate pair = 2 units).
    const size_t nameUnits = (meta & 0xFFu);
    const size_t projectUnits = ((meta >> 12) & 0xFFu);
    GE_CHECK_EQ(nameUnits, size_t{8});
    GE_CHECK_EQ(projectUnits, size_t{15});
    std::string decodedName;
    std::string decodedProject;
    GE_CHECK(ge::editor::DecodeDeveloperProfileChunks(chunks, nameUnits, projectUnits,
                                                      &decodedName, &decodedProject));
    GE_CHECK_EQ(decodedName, name);
    GE_CHECK_EQ(decodedProject, project);
    GE_CHECK_EQ(ge::editor::PackDeveloperProfileMeta(5, 3, 80),
                uint64_t{5} | (uint64_t{3} << 8) | (uint64_t{80} << 12));
}