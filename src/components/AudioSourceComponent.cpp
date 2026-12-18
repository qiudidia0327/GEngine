#include "components/AudioSourceComponent.h"

#include "resource/ResourceManager.h"
#include "scene/Node.h"

namespace ge {

AudioSourceComponent::AudioSourceComponent() {
    m_type = ComponentType::AudioSource;
    m_className = "AudioSourceComponent";
}

void AudioSourceComponent::OnAttach() {
    if (!clipPath.empty()) SetClip(clipPath);
    if (playOnStart) Play();
}

void AudioSourceComponent::OnDetach() {
    Stop();
    m_audio.Reset();
}

void AudioSourceComponent::SetClip(const std::string& path) {
    clipPath = path;
    Stop();
    if (path.empty()) {
        m_audio.Reset();
        return;
    }
    m_audio = ResourceManager::Get().Load<AudioData>(path);
}

bool AudioSourceComponent::Play() {
    if (!m_audio.IsValid()) return false;
    Stop();
    AudioSystem& audio = AudioSystem::Get();
    if (!audio.IsInitialized()) return false;
    m_soundHandle = audio.Play(*m_audio.Get(), loop, volume);
    return m_soundHandle != 0;
}

void AudioSourceComponent::Stop() {
    if (m_soundHandle != 0) {
        AudioSystem::Get().Stop(m_soundHandle);
        m_soundHandle = 0;
    }
}

bool AudioSourceComponent::IsPlaying() const {
    if (m_soundHandle == 0) return false;
    return AudioSystem::Get().IsPlaying(m_soundHandle);
}

} // namespace ge
