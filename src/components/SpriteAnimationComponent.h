#pragma once

#include "components/Component.h"

#include <string>
#include <vector>

namespace ge {

// Frame-by-frame 2D sprite animation. Drives the SpriteComponent on the same node by switching
// its texture through an ordered list of frame image paths.
//   frames: frame textures in play order (project-relative .png/.jpg paths). A common way to
//           build the list is SpriteAnimationComponent::BuildFrameSequence("assets/player_run_",
//           ".png", 0, 4) -> ["assets/player_run_0.png", ...].
//   fps:    playback speed in frames per second.
//   loop:   wrap to frame 0 after the last frame; otherwise stop on the last frame.
class SpriteAnimationComponent : public Component {
public:
    SpriteAnimationComponent();

    std::vector<std::string> frames;
    float fps = 8.0f;
    bool loop = true;
    bool playing = true;
    int startFrame = 0; // frame applied when playback (re)starts

    void OnUpdate(float dt) override;
    void OnAttach() override;

    void Play();      // restart from startFrame
    void Stop();      // stop and reset to startFrame
    void Pause();     // freeze on the current frame (keep it displayed)
    void Resume();    // continue after Pause
    void SetFrame(int index); // jump to a specific frame (applies the sprite texture)

    int FrameCount() const { return static_cast<int>(frames.size()); }
    int CurrentFrame() const { return m_currentFrame; }
    bool IsPlaying() const { return playing && !m_finished; }
    bool IsFinished() const { return m_finished; }
    float Time() const { return m_time; }

    // Builds ["prefix0suffix", "prefix1suffix", ...] for indices first..last (inclusive).
    static std::vector<std::string> BuildFrameSequence(const std::string& prefix,
                                                       const std::string& suffix, int first,
                                                       int last);

private:
    void ApplyFrame(int index);

    int m_currentFrame = -1; // last frame index pushed to the SpriteComponent
    float m_time = 0.0f;     // seconds since the current clip started (scaled by fps on use)
    bool m_finished = false;
};

} // namespace ge