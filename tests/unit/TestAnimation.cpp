// GEngine 4.0 动画模块单元测试（suite = animation）。
// 覆盖：缓动端点/单调性、关键帧插值与循环包裹、.geanim JSON 往返与坏文件拒绝、
// AnimatorComponent 运行时推进写 Node/Sprite、ComponentRegistry 往返、Lua ge.anim.* 绑定。

#include "GE_Test.h"

#include "animation/AnimationClip.h"
#include "animation/AnimationComponents.h"
#include "components/AnimatorComponent.h"
#include "components/ComponentRegistry.h"
#include "components/SpriteComponent.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scripting/LuaVM.h"

#include <algorithm>
#include <cmath>
#include <string>

using namespace ge;

namespace {

std::string ForwardSlashes(std::string p) {
    std::replace(p.begin(), p.end(), '\\', '/');
    return p;
}

} // namespace

GE_TEST(animation, easing_endpoints_and_monotonic) {
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::Linear, 0.0f), 0.0f, 1e-6f);
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::Linear, 1.0f), 1.0f, 1e-6f);
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::Step, 0.0f), 0.0f, 1e-6f);
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::Step, 0.99f), 0.0f, 1e-6f);
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::Step, 1.0f), 1.0f, 1e-6f);

    const AnimEasing monotonic[] = {AnimEasing::Linear, AnimEasing::Step, AnimEasing::EaseIn,
                                    AnimEasing::EaseOut, AnimEasing::EaseInOut};
    for (AnimEasing e : monotonic) {
        float prev = -1.0f;
        for (int i = 0; i <= 20; ++i) {
            const float v = ApplyEasing(e, i / 20.0f);
            GE_CHECK(v >= prev - 1e-6f);
            prev = v;
        }
        GE_CHECK_NEAR(ApplyEasing(e, 1.0f), 1.0f, 1e-6f);
    }

    GE_CHECK_NEAR(ApplyEasing(AnimEasing::BackOut, 0.0f), 0.0f, 1e-5f);
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::BackOut, 1.0f), 1.0f, 1e-5f);
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::BounceOut, 1.0f), 1.0f, 1e-5f);
    GE_CHECK_NEAR(ApplyEasing(AnimEasing::ElasticOut, 1.0f), 1.0f, 1e-5f);
}

GE_TEST(animation, clip_interpolation_and_wrap) {
    AnimationClip clip;
    clip.duration = 1.0f;
    clip.loop = false;
    AnimTrack* track = clip.GetOrCreateTrack("", AnimChannel::Position);
    track->keys.push_back({0.0f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});
    track->keys.push_back({1.0f, Vec4{10.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});

    // 首帧前取首帧、末帧后取末帧、帧间线性。
    GE_CHECK_NEAR(clip.SampleVec4(*track, -1.0f).x, 0.0f, 1e-6f);
    GE_CHECK_NEAR(clip.SampleVec4(*track, 0.5f).x, 5.0f, 1e-6f);
    GE_CHECK_NEAR(clip.SampleVec4(*track, 2.0f).x, 10.0f, 1e-6f);

    // 起始关键帧缓动作用于段内插值。
    track->keys[0].easing = AnimEasing::EaseIn;
    GE_CHECK_NEAR(clip.SampleVec4(*track, 0.5f).x, 2.5f, 1e-5f);

    // Step 保持起始值直到下一关键帧。
    track->keys[0].easing = AnimEasing::Step;
    GE_CHECK_NEAR(clip.SampleVec4(*track, 0.5f).x, 0.0f, 1e-6f);

    // 循环包裹 / 非循环夹紧。
    GE_CHECK_NEAR(WrapAnimationTime(1.5f, 1.0f, true), 0.5f, 1e-6f);
    GE_CHECK_NEAR(WrapAnimationTime(-0.2f, 1.0f, true), 0.8f, 1e-6f);
    GE_CHECK_NEAR(WrapAnimationTime(1.5f, 1.0f, false), 1.0f, 1e-6f);
    GE_CHECK_NEAR(WrapAnimationTime(0.0f, 0.0f, true), 0.0f, 1e-6f);
}

GE_TEST(animation, geanim_json_roundtrip_and_bad_files) {
    AnimationClip clip;
    clip.name = "TestClip";
    clip.duration = 0.8f;
    clip.loop = true;
    clip.fps = 24;
    clip.spriteFrames = {"a.png", "b.png"};
    AnimTrack* pos = clip.GetOrCreateTrack("", AnimChannel::Position);
    pos->keys.push_back({0.0f, Vec4{1.0f, 2.0f, 3.0f, 0.0f}, AnimEasing::EaseInOut, ""});
    pos->keys.push_back({0.8f, Vec4{4.0f, 5.0f, 6.0f, 0.0f}, AnimEasing::Linear, ""});
    AnimTrack* sf = clip.GetOrCreateTrack("Child", AnimChannel::SpriteFrame);
    sf->keys.push_back({0.0f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Step, "a.png"});
    sf->keys.push_back({0.4f, Vec4{1.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Step, ""});

    const nlohmann::json j = clip.ToJson();
    GE_CHECK_EQ(j["format"].get<std::string>(), std::string("GEngine.Animation"));
    GE_CHECK_EQ(j["format_version"].get<int>(), 1);

    AnimationClip back;
    GE_CHECK(back.FromJson(j));
    GE_CHECK_EQ(back.name, std::string("TestClip"));
    GE_CHECK_NEAR(back.duration, 0.8f, 1e-6f);
    GE_CHECK_TRUE(back.loop);
    GE_CHECK_EQ(back.fps, 24);
    GE_CHECK_EQ(static_cast<int>(back.tracks.size()), 2);
    GE_CHECK_EQ(static_cast<int>(back.spriteFrames.size()), 2);
    GE_CHECK_EQ(back.tracks[0].channel, std::string("Position"));
    GE_CHECK_EQ(back.tracks[1].target, std::string("Child"));
    GE_CHECK_EQ(back.tracks[1].keys[0].texture, std::string("a.png"));
    GE_CHECK_NEAR(back.tracks[1].keys[1].value.x, 1.0f, 1e-6f);

    // 文件往返。
    const std::string dir = paths::BuildTmpDir();
    fs::CreateDirectories(dir);
    const std::string path = fs::JoinPath(dir, "anim_test.geanim");
    GE_CHECK(clip.SaveToFile(path));
    AnimationClip loaded;
    GE_CHECK(loaded.LoadFromFile(path));
    GE_CHECK_EQ(loaded.name, std::string("TestClip"));
    GE_CHECK_EQ(static_cast<int>(loaded.tracks.size()), 2);

    // 坏文件 / 不存在文件 / 错误格式 / 损坏 JSON 全部拒绝且不崩溃。
    GE_CHECK_FALSE(AnimationClip().LoadFromFile(fs::JoinPath(dir, "no_such_clip.geanim")));
    const std::string badPath = fs::JoinPath(dir, "bad.geanim");
    GE_CHECK(fs::WriteTextFile(badPath, "{ not valid json"));
    GE_CHECK_FALSE(AnimationClip().LoadFromFile(badPath));
    const std::string wrongPath = fs::JoinPath(dir, "wrong.geanim");
    GE_CHECK(fs::WriteTextFile(wrongPath, R"({"format":"Nope"})"));
    GE_CHECK_FALSE(AnimationClip().LoadFromFile(wrongPath));
    GE_CHECK_FALSE(AnimationClip().FromJson(nlohmann::json::parse("{bad", nullptr, false)));
    GE_CHECK_FALSE(AnimationClip().FromJson(nlohmann::json::array()));
}

GE_TEST(animation, animator_runtime_updates_node) {
    Scene scene("AnimTest");
    Node* node = scene.CreateNode("AnimNode");
    auto* animator = node->AddComponent(std::make_unique<AnimatorComponent>());

    AnimationClip clip;
    clip.name = "Move";
    clip.duration = 1.0f;
    clip.loop = false;
    AnimTrack* pos = clip.GetOrCreateTrack("", AnimChannel::Position);
    pos->keys.push_back({0.0f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});
    pos->keys.push_back({1.0f, Vec4{10.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});
    AnimTrack* rot = clip.GetOrCreateTrack("", AnimChannel::Rotation);
    rot->keys.push_back({0.0f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});
    rot->keys.push_back({1.0f, Vec4{90.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});
    AnimTrack* scl = clip.GetOrCreateTrack("", AnimChannel::Scale);
    scl->keys.push_back({0.0f, Vec4{1.0f, 1.0f, 1.0f, 0.0f}, AnimEasing::Linear, ""});
    scl->keys.push_back({1.0f, Vec4{2.0f, 2.0f, 2.0f, 0.0f}, AnimEasing::Linear, ""});

    GE_CHECK(animator->AddClip(clip));
    GE_CHECK_FALSE(animator->AddClipPath("definitely_missing_clip.geanim"));
    GE_CHECK(animator->Play("Move"));

    scene.Update(0.5f);
    GE_CHECK_NEAR(node->Position().x, 5.0f, 1e-4f);
    GE_CHECK_NEAR(node->RotationEuler().x, 45.0f, 1e-4f);
    GE_CHECK_NEAR(node->Scale().x, 1.5f, 1e-4f);

    scene.Update(0.6f); // 总时长 1.1s：非循环到末帧停止。
    GE_CHECK_FALSE(animator->IsPlaying());
    GE_CHECK_NEAR(node->Position().x, 10.0f, 1e-4f);

    // EvaluateAt 直接预览。
    animator->EvaluateAt(0.25f);
    GE_CHECK_NEAR(node->Position().x, 2.5f, 1e-4f);

    // 暂停 / 继续。
    GE_CHECK(animator->Play("Move"));
    animator->Pause();
    const float pausedTime = animator->Time();
    scene.Update(0.1f);
    GE_CHECK_NEAR(animator->Time(), pausedTime, 1e-5f);
    animator->Resume();
    scene.Update(0.1f);
    GE_CHECK_GT(animator->Time(), pausedTime);

    // 停止回到首帧。
    animator->Stop();
    GE_CHECK_FALSE(animator->IsPlaying());
    GE_CHECK_NEAR(node->Position().x, 0.0f, 1e-4f);
}

GE_TEST(animation, sprite_frame_and_color_tracks) {
    Scene scene("SpriteAnim");
    Node* spriteNode = scene.CreateNode("Sprite");
    auto* sprite = spriteNode->AddComponent(std::make_unique<SpriteComponent>());
    auto* animator = spriteNode->AddComponent(std::make_unique<AnimatorComponent>());

    AnimationClip clip;
    clip.name = "Frames";
    clip.duration = 1.0f;
    clip.loop = false;
    clip.spriteFrames = {"frame0.png", "frame1.png"};
    AnimTrack* frames = clip.GetOrCreateTrack("", AnimChannel::SpriteFrame);
    frames->keys.push_back({0.0f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Step, ""});
    frames->keys.push_back({0.5f, Vec4{1.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Step, ""});
    AnimTrack* color = clip.GetOrCreateTrack("", AnimChannel::Color);
    color->keys.push_back({0.0f, Vec4{1.0f, 1.0f, 1.0f, 1.0f}, AnimEasing::Linear, ""});
    color->keys.push_back({1.0f, Vec4{0.5f, 0.5f, 0.5f, 1.0f}, AnimEasing::Linear, ""});

    GE_CHECK(animator->AddClip(clip));
    GE_CHECK(animator->Play("Frames"));

    scene.Update(0.25f);
    GE_CHECK_EQ(sprite->texturePath, std::string("frame0.png"));
    GE_CHECK_NEAR(sprite->color.x, 0.875f, 1e-4f);

    scene.Update(0.3f); // t=0.55s 切到第二帧。
    GE_CHECK_EQ(sprite->texturePath, std::string("frame1.png"));
}

GE_TEST(animation, component_registry_json_roundtrip) {
    GE_CHECK(ComponentRegistry::Get().Has("AnimatorComponent"));
    std::unique_ptr<Component> created = ComponentRegistry::Get().Create("AnimatorComponent");
    GE_CHECK_NOT_NULL(created);
    auto* animator = static_cast<AnimatorComponent*>(created.get());
    animator->clipPath = "assets/anim/idle.geanim";
    animator->defaultClip = "Idle";
    animator->autoPlay = false;
    animator->loop = false;
    animator->speed = 0.5f;
    animator->time = 0.25f;
    animator->clipPaths = {"assets/anim/a.geanim", "assets/anim/b.geanim"};

    const nlohmann::json j = ComponentRegistry::Get().ToJson(*created);
    GE_CHECK_EQ(j["type"].get<std::string>(), std::string("AnimatorComponent"));
    GE_CHECK_EQ(j["clipPath"].get<std::string>(), std::string("assets/anim/idle.geanim"));
    GE_CHECK_EQ(j["defaultClip"].get<std::string>(), std::string("Idle"));
    GE_CHECK_FALSE(j["autoPlay"].get<bool>());
    GE_CHECK_FALSE(j["loop"].get<bool>());
    GE_CHECK_NEAR(j["speed"].get<float>(), 0.5f, 1e-6f);
    GE_CHECK_EQ(static_cast<int>(j["clipPaths"].size()), 2);

    std::unique_ptr<Component> restored = ComponentRegistry::Get().FromJson(j);
    GE_CHECK_NOT_NULL(restored);
    auto* r = static_cast<AnimatorComponent*>(restored.get());
    GE_CHECK_EQ(r->clipPath, std::string("assets/anim/idle.geanim"));
    GE_CHECK_EQ(r->defaultClip, std::string("Idle"));
    GE_CHECK_FALSE(r->autoPlay);
    GE_CHECK_FALSE(r->loop);
    GE_CHECK_NEAR(r->speed, 0.5f, 1e-6f);
    GE_CHECK_NEAR(r->time, 0.25f, 1e-6f);
    GE_CHECK_EQ(static_cast<int>(r->clipPaths.size()), 2);
}

GE_TEST(animation, lua_anim_bindings_play) {
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    Scene scene("LuaAnimScene");
    vm.SetScene(&scene);

    const std::string dir = paths::BuildTmpDir();
    fs::CreateDirectories(dir);
    AnimationClip clip;
    clip.name = "LuaClip";
    clip.duration = 0.5f;
    clip.loop = true;
    AnimTrack* pos = clip.GetOrCreateTrack("", AnimChannel::Position);
    pos->keys.push_back({0.0f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});
    pos->keys.push_back({0.5f, Vec4{3.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::Linear, ""});
    const std::string clipPath = ForwardSlashes(fs::JoinPath(dir, "lua_anim.geanim"));
    GE_CHECK(clip.SaveToFile(clipPath));

    const std::string code =
        "local n = ge.create_node('LuaAnimNode')\n"
        "assert(n ~= nil)\n"
        "assert(ge.anim.add_clip(n, '" + clipPath + "'))\n"
        "assert(ge.anim.clip_count(n) == 1)\n"
        "assert(ge.anim.duration(n) > 0.4)\n"
        "assert(ge.anim.play(n, 'LuaClip'))\n"
        "assert(ge.anim.is_playing(n))\n"
        "ge.anim.set_time(n, 0.25)\n"
        "assert(math.abs(ge.anim.time(n) - 0.25) < 1e-4)\n"
        "ge.anim.pause(n)\n"
        "assert(not ge.anim.is_playing(n))\n"
        "ge.anim.resume(n)\n"
        "assert(ge.anim.is_playing(n))\n"
        "ge.anim.stop(n)\n"
        "assert(not ge.anim.is_playing(n))\n"
        "assert(ge.anim.current_clip(n) == 'LuaClip')\n";
    GE_CHECK(vm.RunString(code));
}
