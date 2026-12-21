#pragma once

// GEngine 4.0 动画模块：AnimationClip（.geanim JSON 数据模型 + 关键帧求值）。
//
// 文件格式（UTF-8 JSON，format = "GEngine.Animation"，format_version = 1）：
// {
//   "format": "GEngine.Animation",
//   "format_version": 1,
//   "name": "Idle",
//   "duration": 1.0,          // 秒
//   "loop": true,
//   "fps": 30,
//   "spriteFrames": ["assets/a.png", "assets/b.png"],  // 可选：数字帧序号 -> 贴图路径
//   "tracks": [
//     {
//       "target": "",         // "" 或 "self" = 动画组件所在节点；否则为子节点名（先直接子节点，再递归查找）
//       "channel": "Position",// Position | Rotation | Scale | Color | SpriteFrame
//       "keys": [
//         {"time": 0.0, "value": [0,0,0], "easing": "Linear"},
//         {"time": 0.5, "value": [1,0,0], "easing": "EaseInOut"}
//       ]
//     }
//   ]
// }
//
// 通道取值约定：
//   Position / Rotation / Scale : Vec3（Rotation 单位为角度，与 Node::SetRotationEuler 一致）
//   Color                        : Vec4 RGBA（0..1）
//   SpriteFrame                  : 关键帧 value 可以是字符串（贴图路径，优先）或数字（帧序号，
//                                  索引 clip.spriteFrames）；也可用 "texture" 字段显式指定路径。
//
// 求值规则：首帧之前取首帧值；末帧之后取末帧值；帧间按“起始关键帧”的 easing 对插值参数
// 做缓动（Step 为保持起始值直到下一关键帧）。

#include "math/Math.h"
#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace ge {

// 缓动类型（字符串名见 AnimEasingName / ParseAnimEasing）。
enum class AnimEasing : int {
    Linear = 0,
    Step = 1,
    EaseIn = 2,
    EaseOut = 3,
    EaseInOut = 4,
    BackOut = 5,
    BounceOut = 6,
    ElasticOut = 7,
};

// 对归一化时间 t∈[0,1] 应用缓动曲线；端点保证 0/1（Step 在 t=1 时为 1）。
float ApplyEasing(AnimEasing easing, float t);
const char* AnimEasingName(AnimEasing easing);
AnimEasing ParseAnimEasing(const std::string& name, AnimEasing fallback = AnimEasing::Linear);

// 动画通道类型。
enum class AnimChannel : int {
    Position = 0,
    Rotation = 1,
    Scale = 2,
    Color = 3,
    SpriteFrame = 4,
};

const char* AnimChannelName(AnimChannel channel);
AnimChannel ParseAnimChannel(const std::string& name);

struct AnimKey {
    float time = 0.0f;
    Vec4 value{0.0f, 0.0f, 0.0f, 0.0f}; // Vec3 通道用 xyz；Color 用 xyzw；SpriteFrame 数字帧用 x
    AnimEasing easing = AnimEasing::Linear;
    std::string texture; // SpriteFrame 专用：显式贴图路径（非空时优先于 value.x 帧序号）
};

struct AnimTrack {
    std::string target;                 // "" / "self" = 自身节点；否则子节点名
    std::string channel;                // 规范通道名字符串
    AnimChannel channelId = AnimChannel::Position;
    std::vector<AnimKey> keys;
};

class AnimationClip {
public:
    std::string name = "NewAnimation";
    float duration = 1.0f;
    bool loop = true;
    int fps = 30;
    std::vector<AnimTrack> tracks;
    std::vector<std::string> spriteFrames; // 数字 SpriteFrame 关键帧的帧序号 -> 贴图路径

    // 序列化（不含 format 外层校验，ToJson 会写入 format/format_version）。
    nlohmann::json ToJson() const;
    // 解析；结构损坏 / format 不匹配时返回 false（不抛异常）。
    bool FromJson(const nlohmann::json& json);

    bool SaveToFile(const std::string& path) const;
    bool LoadFromFile(const std::string& path);

    // 按 time 排序每条轨道的关键帧并夹紧时间到 [0, duration]。
    void SortKeys();

    AnimTrack* FindTrack(const std::string& target, AnimChannel channel);
    const AnimTrack* FindTrack(const std::string& target, AnimChannel channel) const;
    AnimTrack* GetOrCreateTrack(const std::string& target, AnimChannel channel);

    // 采样 Vec4 通道（Position/Rotation/Scale/Color）。无关键帧时返回 {0,0,0,0}。
    Vec4 SampleVec4(const AnimTrack& track, float time) const;
    // 采样 SpriteFrame 通道：优先返回关键帧显式贴图路径；否则按帧序号查 spriteFrames。
    // outFrame 输出数字帧序号（无显式路径时），可为 nullptr。
    std::string SampleSpriteFrame(const AnimTrack& track, float time, int* outFrame = nullptr) const;

    // 内置演示片段：Position 三关键帧、0.6s、循环。
    static AnimationClip CreateDemo();
};

// 循环包裹时间：loop=true 取模到 [0,duration)；否则夹紧到 [0,duration]。duration<=0 返回 0。
float WrapAnimationTime(float time, float duration, bool loop);

} // namespace ge
