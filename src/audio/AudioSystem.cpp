#include "audio/AudioSystem.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/Time.h"

#include "miniaudio/miniaudio.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace ge {

struct AudioSystem::Impl {
    struct SoundInstance {
        uint64_t id = 0;
        bool loop = false;
        float volume = 1.0f;
        bool playing = false;
        bool paused = false;
        bool deviceBacked = false;
        ma_sound sound{};
        ma_audio_buffer buffer{};
        bool soundInited = false;
        bool bufferInited = false;
        // Shared sample storage so PlayShared() can reuse one PCM copy across triggers.
        std::shared_ptr<const std::vector<float>> samples;
        double endTime = 0.0;        // silent mode absolute end time
        double remainingTime = 0.0;  // silent mode: time left while paused
    };

    bool initialized = false;
    bool hasDevice = false;
    bool engineInited = false;
    ma_engine engine{};
    float masterVolume = 1.0f;
    uint64_t nextHandle = 1;
    int maxVoices = AudioSystem::kDefaultMaxVoices;
    std::vector<std::unique_ptr<SoundInstance>> sounds;
    std::unordered_map<std::string, std::weak_ptr<const std::vector<float>>> sampleCache;

    SoundInstance* Find(uint64_t handle) const {
        for (const auto& s : sounds) {
            if (s->id == handle) return s.get();
        }
        return nullptr;
    }

    void DestroyInstance(SoundInstance& inst) {
        if (inst.deviceBacked) {
            if (inst.soundInited) {
                ma_sound_stop(&inst.sound);
                ma_sound_uninit(&inst.sound);
                inst.soundInited = false;
            }
            if (inst.bufferInited) {
                ma_audio_buffer_uninit(&inst.buffer);
                inst.bufferInited = false;
            }
        }
        inst.playing = false;
        inst.paused = false;
    }

    // Destroys finished instances and compacts the pool.
    void RemoveDead() {
        sounds.erase(
            std::remove_if(sounds.begin(), sounds.end(),
                           [&](const std::unique_ptr<SoundInstance>& s) {
                               if (s->playing) return false;
                               DestroyInstance(*s);
                               return true;
                           }),
            sounds.end());
    }

    std::shared_ptr<const std::vector<float>> SharedSamples(const std::string& cacheKey,
                                                            const AudioData& data) {
        auto it = sampleCache.find(cacheKey);
        if (it != sampleCache.end()) {
            if (std::shared_ptr<const std::vector<float>> alive = it->second.lock()) {
                return alive;
            }
        }
        auto samples = std::make_shared<const std::vector<float>>(data.samples);
        sampleCache[cacheKey] = samples;
        return samples;
    }

    uint64_t Start(const AudioData& data, std::shared_ptr<const std::vector<float>> samples,
                   bool loop, float volume);
};

AudioSystem& AudioSystem::Get() {
    static AudioSystem instance;
    return instance;
}

AudioSystem::AudioSystem() : m_impl(std::make_unique<Impl>()) {}
AudioSystem::~AudioSystem() { Shutdown(); }

bool AudioSystem::Initialize(bool enableDevice) {
    Shutdown();
    m_impl->masterVolume = 1.0f;
    m_impl->nextHandle = 1;
    m_impl->maxVoices = kDefaultMaxVoices;
    m_impl->sounds.clear();
    m_impl->sampleCache.clear();

    if (enableDevice) {
        ma_engine_config config = ma_engine_config_init();
        config.noDevice = MA_FALSE;
        if (ma_engine_init(&config, &m_impl->engine) == MA_SUCCESS) {
            m_impl->engineInited = true;
            m_impl->hasDevice = true;
            ma_engine_set_volume(&m_impl->engine, m_impl->masterVolume);
            GE_INFO("audio", ErrorCode::Ok, "Audio device initialized (miniaudio engine)");
        } else {
            GE_WARN("audio", ErrorCode::AudioInitFailed,
                    "Failed to initialize audio device; running in silent mode");
        }
    } else {
        GE_INFO("audio", ErrorCode::Ok, "Audio system initialized in silent mode (no device)");
    }
    m_impl->initialized = true;
    return true;
}

void AudioSystem::Shutdown() {
    if (!m_impl) return;
    StopAll();
    m_impl->sounds.clear();
    m_impl->sampleCache.clear();
    if (m_impl->engineInited) {
        ma_engine_uninit(&m_impl->engine);
        m_impl->engineInited = false;
    }
    m_impl->hasDevice = false;
    m_impl->initialized = false;
}

bool AudioSystem::IsInitialized() const { return m_impl->initialized; }
bool AudioSystem::HasDevice() const { return m_impl->hasDevice; }

// Voice-pool enforcement + device/silent start (shared by Play()/PlayShared()).
uint64_t AudioSystem::Impl::Start(const AudioData& data,
                                  std::shared_ptr<const std::vector<float>> samples, bool loop,
                                  float volume) {
    // Voice pool: when the cap is reached steal the oldest active voice (non-looping first).
    int active = 0;
    for (const auto& s : sounds) {
        if (s->playing) ++active;
    }
    if (maxVoices > 0 && active >= maxVoices) {
        SoundInstance* victim = nullptr;
        for (auto& s : sounds) {
            if (!s->playing) continue;
            if (victim == nullptr || (victim->loop && !s->loop)) victim = s.get();
        }
        if (victim != nullptr) DestroyInstance(*victim);
        RemoveDead();
    }

    auto inst = std::make_unique<SoundInstance>();
    inst->id = nextHandle++;
    inst->loop = loop;
    inst->volume = volume;
    inst->samples = std::move(samples);

    if (hasDevice && engineInited) {
        const ma_uint64 frameCount = static_cast<ma_uint64>(
            inst->samples->size() / static_cast<size_t>(data.channels));
        ma_audio_buffer_config bufCfg =
            ma_audio_buffer_config_init(ma_format_f32, static_cast<ma_uint32>(data.channels),
                                        frameCount, inst->samples->data(), nullptr);
        if (ma_audio_buffer_init(&bufCfg, &inst->buffer) == MA_SUCCESS) {
            inst->bufferInited = true;
            if (ma_sound_init_from_data_source(&engine, &inst->buffer, 0, nullptr, &inst->sound) ==
                MA_SUCCESS) {
                inst->soundInited = true;
                inst->deviceBacked = true;
                ma_sound_set_looping(&inst->sound, loop ? MA_TRUE : MA_FALSE);
                ma_sound_set_volume(&inst->sound, volume);
                ma_sound_start(&inst->sound);
                inst->playing = true;
            } else {
                ma_audio_buffer_uninit(&inst->buffer);
                inst->bufferInited = false;
            }
        }
    }

    if (!inst->deviceBacked) {
        // Silent mode: track logical playback state.
        inst->playing = true;
        inst->endTime = loop ? 0.0 : (Time::NowSeconds() + data.Duration());
    }

    const uint64_t id = inst->id;
    sounds.push_back(std::move(inst));
    return id;
}

uint64_t AudioSystem::Play(const AudioData& data, bool loop, float volume) {
    if (!m_impl->initialized) return 0;
    if (data.samples.empty() || data.channels <= 0 || data.sampleRate <= 0) return 0;
    return m_impl->Start(data, std::make_shared<const std::vector<float>>(data.samples), loop,
                         volume);
}

uint64_t AudioSystem::PlayShared(const std::string& cacheKey, const AudioData& data, bool loop,
                                 float volume) {
    if (!m_impl->initialized) return 0;
    if (data.samples.empty() || data.channels <= 0 || data.sampleRate <= 0) return 0;
    return m_impl->Start(data, m_impl->SharedSamples(cacheKey, data), loop, volume);
}

void AudioSystem::Stop(uint64_t handle) {
    auto* inst = m_impl->Find(handle);
    if (inst == nullptr) return;
    m_impl->DestroyInstance(*inst);
    m_impl->sounds.erase(
        std::remove_if(m_impl->sounds.begin(), m_impl->sounds.end(),
                       [&](const std::unique_ptr<Impl::SoundInstance>& s) { return s->id == handle; }),
        m_impl->sounds.end());
}

void AudioSystem::StopAll() {
    for (auto& s : m_impl->sounds) m_impl->DestroyInstance(*s);
    m_impl->sounds.clear();
}

bool AudioSystem::IsPlaying(uint64_t handle) const {
    auto* inst = m_impl->Find(handle);
    if (inst == nullptr || !inst->playing || inst->paused) return false;
    if (inst->deviceBacked) {
        return ma_sound_is_playing(&inst->sound) != 0 || !ma_sound_at_end(&inst->sound);
    }
    if (inst->loop) return true;
    return Time::NowSeconds() < inst->endTime;
}

void AudioSystem::Pause(uint64_t handle) {
    auto* inst = m_impl->Find(handle);
    if (inst == nullptr || !inst->playing || inst->paused) return;
    if (inst->deviceBacked && inst->soundInited) {
        ma_sound_stop(&inst->sound); // keeps the cursor position for Resume()
    } else if (!inst->deviceBacked && !inst->loop) {
        inst->remainingTime = std::max(0.0, inst->endTime - Time::NowSeconds());
    }
    inst->paused = true;
}

void AudioSystem::Resume(uint64_t handle) {
    auto* inst = m_impl->Find(handle);
    if (inst == nullptr || !inst->playing || !inst->paused) return;
    if (inst->deviceBacked && inst->soundInited) {
        ma_sound_start(&inst->sound);
    } else if (!inst->deviceBacked && !inst->loop) {
        inst->endTime = Time::NowSeconds() + inst->remainingTime;
    }
    inst->paused = false;
}

bool AudioSystem::IsPaused(uint64_t handle) const {
    auto* inst = m_impl->Find(handle);
    return inst != nullptr && inst->playing && inst->paused;
}

void AudioSystem::SetMaxVoices(int maxVoices) { m_impl->maxVoices = maxVoices; }
int AudioSystem::MaxVoices() const { return m_impl->maxVoices; }

void AudioSystem::SetVolume(uint64_t handle, float volume) {
    auto* inst = m_impl->Find(handle);
    if (inst == nullptr) return;
    inst->volume = volume;
    if (inst->deviceBacked && inst->soundInited) ma_sound_set_volume(&inst->sound, volume);
}

void AudioSystem::SetMasterVolume(float volume) {
    m_impl->masterVolume = volume;
    if (m_impl->engineInited) ma_engine_set_volume(&m_impl->engine, volume);
}

float AudioSystem::MasterVolume() const { return m_impl->masterVolume; }

void AudioSystem::Update() {
    const double now = Time::NowSeconds();
    for (auto& s : m_impl->sounds) {
        if (!s->playing || s->paused) continue;
        if (s->deviceBacked) {
            if (!s->loop && ma_sound_at_end(&s->sound)) s->playing = false;
        } else {
            if (!s->loop && now >= s->endTime) s->playing = false;
        }
    }
    m_impl->RemoveDead();
}

int AudioSystem::ActiveSoundCount() const {
    int n = 0;
    for (const auto& s : m_impl->sounds) {
        if (s->playing) ++n;
    }
    return n;
}

} // namespace ge
