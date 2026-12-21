#include "animation/AnimationClip.h"

#include "platform/FileSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ge {

using json = nlohmann::json;

namespace {

float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

float EaseInOutCubic(float t) {
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

float EaseOutBack(float t) {
    const float c1 = 1.70158f;
    const float c3 = c1 + 1.0f;
    const float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

float EaseOutBounce(float t) {
    const float n1 = 7.5625f;
    const float d1 = 2.75f;
    if (t < 1.0f / d1) return n1 * t * t;
    if (t < 2.0f / d1) {
        t -= 1.5f / d1;
        return n1 * t * t + 0.75f;
    }
    if (t < 2.5f / d1) {
        t -= 2.25f / d1;
        return n1 * t * t + 0.9375f;
    }
    t -= 2.625f / d1;
    return n1 * t * t + 0.984375f;
}

float EaseOutElastic(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    const float p = 0.3f;
    const float s = p / 4.0f;
    return static_cast<float>(std::pow(2.0, -10.0 * t) * std::sin((t - s) * (2.0 * 3.14159265358979f) / p) + 1.0);
}

json Vec4ToJson(const Vec4& v) { return json::array({v.x, v.y, v.z, v.w}); }

Vec4 Vec4FromJson(const json& j, const Vec4& fallback) {
    if (!j.is_array()) return fallback;
    Vec4 v = fallback;
    if (j.size() >= 1 && j[0].is_number()) v.x = j[0].get<float>();
    if (j.size() >= 2 && j[1].is_number()) v.y = j[1].get<float>();
    if (j.size() >= 3 && j[2].is_number()) v.z = j[2].get<float>();
    if (j.size() >= 4 && j[3].is_number()) v.w = j[3].get<float>();
    return v;
}

} // namespace

float ApplyEasing(AnimEasing easing, float t) {
    t = Clamp01(t);
    switch (easing) {
        case AnimEasing::Step: return t >= 1.0f ? 1.0f : 0.0f;
        case AnimEasing::EaseIn: return t * t;
        case AnimEasing::EaseOut: return 1.0f - (1.0f - t) * (1.0f - t);
        case AnimEasing::EaseInOut: return EaseInOutCubic(t);
        case AnimEasing::BackOut: return EaseOutBack(t);
        case AnimEasing::BounceOut: return EaseOutBounce(t);
        case AnimEasing::ElasticOut: return EaseOutElastic(t);
        case AnimEasing::Linear:
        default: return t;
    }
}

const char* AnimEasingName(AnimEasing easing) {
    switch (easing) {
        case AnimEasing::Step: return "Step";
        case AnimEasing::EaseIn: return "EaseIn";
        case AnimEasing::EaseOut: return "EaseOut";
        case AnimEasing::EaseInOut: return "EaseInOut";
        case AnimEasing::BackOut: return "BackOut";
        case AnimEasing::BounceOut: return "BounceOut";
        case AnimEasing::ElasticOut: return "ElasticOut";
        case AnimEasing::Linear:
        default: return "Linear";
    }
}

AnimEasing ParseAnimEasing(const std::string& name, AnimEasing fallback) {
    if (name.empty()) return fallback;
    // 兼容小写 / 下划线写法。
    std::string s;
    s.reserve(name.size());
    for (char ch : name) {
        if (ch == '_' || ch == ' ') continue;
        s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    if (s == "linear") return AnimEasing::Linear;
    if (s == "step" || s == "hold") return AnimEasing::Step;
    if (s == "easein" || s == "in") return AnimEasing::EaseIn;
    if (s == "easeout" || s == "out") return AnimEasing::EaseOut;
    if (s == "easeinout" || s == "inout") return AnimEasing::EaseInOut;
    if (s == "backout" || s == "back") return AnimEasing::BackOut;
    if (s == "bounceout" || s == "bounce") return AnimEasing::BounceOut;
    if (s == "elasticout" || s == "elastic") return AnimEasing::ElasticOut;
    return fallback;
}

const char* AnimChannelName(AnimChannel channel) {
    switch (channel) {
        case AnimChannel::Rotation: return "Rotation";
        case AnimChannel::Scale: return "Scale";
        case AnimChannel::Color: return "Color";
        case AnimChannel::SpriteFrame: return "SpriteFrame";
        case AnimChannel::Position:
        default: return "Position";
    }
}

AnimChannel ParseAnimChannel(const std::string& name) {
    std::string s;
    s.reserve(name.size());
    for (char ch : name) {
        if (ch == '_' || ch == ' ') continue;
        s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    if (s == "rotation" || s == "rot") return AnimChannel::Rotation;
    if (s == "scale") return AnimChannel::Scale;
    if (s == "color" || s == "colour") return AnimChannel::Color;
    if (s == "spriteframe" || s == "sprite" || s == "frame") return AnimChannel::SpriteFrame;
    return AnimChannel::Position;
}

float WrapAnimationTime(float time, float duration, bool loop) {
    if (duration <= 0.0f) return 0.0f;
    if (!loop) return std::min(std::max(time, 0.0f), duration);
    float wrapped = std::fmod(time, duration);
    if (wrapped < 0.0f) wrapped += duration;
    return wrapped;
}

nlohmann::json AnimationClip::ToJson() const {
    json j = json::object();
    j["format"] = "GEngine.Animation";
    j["format_version"] = 1;
    j["name"] = name;
    j["duration"] = duration;
    j["loop"] = loop;
    j["fps"] = fps;
    if (!spriteFrames.empty()) {
        json frames = json::array();
        for (const auto& f : spriteFrames) frames.push_back(f);
        j["spriteFrames"] = frames;
    }
    json tracksJson = json::array();
    for (const AnimTrack& track : tracks) {
        json tj = json::object();
        tj["target"] = track.target;
        tj["channel"] = AnimChannelName(track.channelId);
        json keysJson = json::array();
        for (const AnimKey& key : track.keys) {
            json kj = json::object();
            kj["time"] = key.time;
            if (track.channelId == AnimChannel::SpriteFrame) {
                if (!key.texture.empty()) {
                    kj["value"] = key.texture;
                } else {
                    kj["value"] = key.value.x;
                }
                if (!key.texture.empty()) kj["texture"] = key.texture;
            } else {
                kj["value"] = Vec4ToJson(key.value);
            }
            kj["easing"] = AnimEasingName(key.easing);
            keysJson.push_back(std::move(kj));
        }
        tj["keys"] = std::move(keysJson);
        tracksJson.push_back(std::move(tj));
    }
    j["tracks"] = std::move(tracksJson);
    return j;
}

bool AnimationClip::FromJson(const nlohmann::json& j) {
    if (!j.is_object()) return false;
    // 严格校验格式标识，避免把无关 JSON 当成动画片段。
    if (!j.contains("format") || !j["format"].is_string() ||
        j["format"].get<std::string>() != "GEngine.Animation") {
        return false;
    }

    AnimationClip parsed;
    parsed.name = j.value("name", std::string("NewAnimation"));
    parsed.duration = j.value("duration", 1.0f);
    if (!(parsed.duration > 0.0f) || !std::isfinite(parsed.duration)) parsed.duration = 1.0f;
    parsed.loop = j.value("loop", true);
    parsed.fps = j.value("fps", 30);
    if (parsed.fps <= 0) parsed.fps = 30;

    if (j.contains("spriteFrames") && j["spriteFrames"].is_array()) {
        for (const auto& f : j["spriteFrames"]) {
            if (f.is_string()) parsed.spriteFrames.push_back(f.get<std::string>());
        }
    }

    if (j.contains("tracks") && j["tracks"].is_array()) {
        for (const auto& tj : j["tracks"]) {
            if (!tj.is_object()) continue;
            AnimTrack track;
            track.target = tj.value("target", std::string());
            if (track.target == "self") track.target.clear();
            const std::string channelName = tj.value("channel", std::string("Position"));
            track.channelId = ParseAnimChannel(channelName);
            track.channel = AnimChannelName(track.channelId);

            if (tj.contains("keys") && tj["keys"].is_array()) {
                for (const auto& kj : tj["keys"]) {
                    if (!kj.is_object()) continue;
                    AnimKey key;
                    key.time = kj.value("time", 0.0f);
                    if (!std::isfinite(key.time)) key.time = 0.0f;
                    key.easing = ParseAnimEasing(kj.value("easing", std::string("Linear")));
                    if (kj.contains("texture") && kj["texture"].is_string()) {
                        key.texture = kj["texture"].get<std::string>();
                    }
                    if (kj.contains("value")) {
                        const json& v = kj["value"];
                        if (v.is_array()) {
                            key.value = Vec4FromJson(v, key.value);
                        } else if (v.is_string()) {
                            key.texture = v.get<std::string>();
                            key.value.x = 0.0f;
                        } else if (v.is_number()) {
                            key.value.x = v.get<float>();
                        }
                    }
                    track.keys.push_back(std::move(key));
                }
            }
            std::sort(track.keys.begin(), track.keys.end(),
                      [](const AnimKey& a, const AnimKey& b) { return a.time < b.time; });
            parsed.tracks.push_back(std::move(track));
        }
    }

    *this = std::move(parsed);
    return true;
}

bool AnimationClip::SaveToFile(const std::string& path) const {
    if (path.empty()) return false;
    if (!fs::CreateParentDirectories(path)) return false;
    const std::string text = ToJson().dump(2) + "\n";
    return fs::WriteTextFile(path, text);
}

bool AnimationClip::LoadFromFile(const std::string& path) {
    if (path.empty() || !fs::IsRegularFile(path)) return false;
    std::string text;
    if (!fs::ReadTextFile(path, text)) return false;
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return false;
    return FromJson(j);
}

void AnimationClip::SortKeys() {
    for (AnimTrack& track : tracks) {
        std::sort(track.keys.begin(), track.keys.end(),
                  [](const AnimKey& a, const AnimKey& b) { return a.time < b.time; });
        for (AnimKey& key : track.keys) {
            key.time = std::min(std::max(key.time, 0.0f), duration);
        }
    }
}

AnimTrack* AnimationClip::FindTrack(const std::string& target, AnimChannel channel) {
    for (AnimTrack& track : tracks) {
        if (track.channelId == channel && track.target == target) return &track;
    }
    return nullptr;
}

const AnimTrack* AnimationClip::FindTrack(const std::string& target, AnimChannel channel) const {
    for (const AnimTrack& track : tracks) {
        if (track.channelId == channel && track.target == target) return &track;
    }
    return nullptr;
}

AnimTrack* AnimationClip::GetOrCreateTrack(const std::string& target, AnimChannel channel) {
    if (AnimTrack* existing = FindTrack(target, channel)) return existing;
    AnimTrack track;
    track.target = target;
    track.channelId = channel;
    track.channel = AnimChannelName(channel);
    tracks.push_back(std::move(track));
    return &tracks.back();
}

Vec4 AnimationClip::SampleVec4(const AnimTrack& track, float time) const {
    if (track.keys.empty()) return Vec4{0.0f, 0.0f, 0.0f, 0.0f};
    const AnimKey& first = track.keys.front();
    const AnimKey& last = track.keys.back();
    if (time <= first.time) return first.value;
    if (time >= last.time) return last.value;

    size_t i = 0;
    while (i + 1 < track.keys.size() && track.keys[i + 1].time <= time) ++i;
    const AnimKey& a = track.keys[i];
    const AnimKey& b = track.keys[i + 1];
    const float span = b.time - a.time;
    float u = span > 1e-6f ? (time - a.time) / span : 0.0f;
    u = ApplyEasing(a.easing, u);
    return Vec4{
        a.value.x + (b.value.x - a.value.x) * u,
        a.value.y + (b.value.y - a.value.y) * u,
        a.value.z + (b.value.z - a.value.z) * u,
        a.value.w + (b.value.w - a.value.w) * u,
    };
}

std::string AnimationClip::SampleSpriteFrame(const AnimTrack& track, float time, int* outFrame) const {
    if (outFrame != nullptr) *outFrame = -1;
    if (track.keys.empty()) return std::string();
    // 切换点：最后一个 time <= t 的关键帧；早于首帧时取首帧。
    size_t idx = 0;
    for (size_t i = 0; i < track.keys.size(); ++i) {
        if (track.keys[i].time <= time) idx = i;
        else break;
    }
    const AnimKey& key = track.keys[idx];
    if (!key.texture.empty()) return key.texture;
    const int frame = static_cast<int>(std::lround(key.value.x));
    if (outFrame != nullptr) *outFrame = frame;
    if (frame >= 0 && frame < static_cast<int>(spriteFrames.size())) return spriteFrames[frame];
    return std::string();
}

AnimationClip AnimationClip::CreateDemo() {
    AnimationClip clip;
    clip.name = "DemoPosition";
    clip.duration = 0.6f;
    clip.loop = true;
    clip.fps = 30;
    AnimTrack track;
    track.target.clear();
    track.channelId = AnimChannel::Position;
    track.channel = "Position";
    track.keys.push_back({0.0f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::EaseInOut, ""});
    track.keys.push_back({0.3f, Vec4{1.2f, 0.6f, 0.0f, 0.0f}, AnimEasing::EaseInOut, ""});
    track.keys.push_back({0.6f, Vec4{0.0f, 0.0f, 0.0f, 0.0f}, AnimEasing::EaseInOut, ""});
    clip.tracks.push_back(std::move(track));
    return clip;
}

} // namespace ge
