#pragma once

#include "audio/AudioSystem.h"
#include "components/Component.h"
#include "resource/Resource.h"
#include "resource/ResourceHandle.h"

#include <cstdint>
#include <string>

namespace ge {

// Component that plays an AudioData clip on its node.
class AudioSourceComponent : public Component {
public:
    AudioSourceComponent();

    std::string clipPath;
    bool loop = false;
    float volume = 1.0f;
    bool playOnStart = false;

    void OnAttach() override;
    void OnDetach() override;

    void SetClip(const std::string& path);
    bool Play();
    void Stop();
    bool IsPlaying() const;
    AudioData* GetAudio() const { return m_audio.Get(); }

private:
    ResourceHandle<AudioData> m_audio;
    uint64_t m_soundHandle = 0;
};

} // namespace ge
