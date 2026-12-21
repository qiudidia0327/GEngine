#pragma once

#include "resource/Resource.h"

#include <cstdint>
#include <memory>
#include <string>

namespace ge {

// Audio playback facade over miniaudio. In headless/agent mode (or when no audio device is
// available) it runs in silent mode: playback state is tracked logically without touching
// any audio device.
class AudioSystem {
public:
    static AudioSystem& Get();

    // enableDevice=false forces silent mode (used in headless/agent runs).
    // Returns true if the system is usable (even in silent mode); logs a warning and degrades
    // to silent mode when the device cannot be opened.
    bool Initialize(bool enableDevice = true);
    void Shutdown();
    bool IsInitialized() const;
    bool HasDevice() const;

    // Default cap on simultaneously active sounds (oldest voice is stolen beyond it).
    static constexpr int kDefaultMaxVoices = 32;

    // Starts playing decoded audio data (copies samples; data may be released afterwards).
    // Returns a sound handle (>0) or 0 on failure.
    uint64_t Play(const AudioData& data, bool loop = false, float volume = 1.0f);
    // Same as Play, but reuses one shared sample buffer per cacheKey while any instance of it
    // is alive (avoids copying the whole PCM stream on every sound effect trigger).
    uint64_t PlayShared(const std::string& cacheKey, const AudioData& data, bool loop = false,
                        float volume = 1.0f);
    void Stop(uint64_t handle);
    void StopAll();
    void Pause(uint64_t handle);
    void Resume(uint64_t handle);
    bool IsPaused(uint64_t handle) const;
    bool IsPlaying(uint64_t handle) const;
    void SetVolume(uint64_t handle, float volume);
    void SetMasterVolume(float volume);
    float MasterVolume() const;
    // Voice pool limit (<= 0 = unlimited). When exceeded the oldest playing voice is stolen.
    void SetMaxVoices(int maxVoices);
    int MaxVoices() const;

    // Cleans up finished sounds; call once per frame.
    void Update();
    int ActiveSoundCount() const;

private:
    AudioSystem();
    ~AudioSystem();
    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ge
