#include "audio/AudioSystem.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/Time.h"

#include "miniaudio/miniaudio.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ge {

struct AudioSystem::Impl {
    struct SoundInstance {
        uint64_t id = 0;
        bool loop = false;
        float volume = 1.0f;
        bool playing = false;
        bool deviceBacked = false;
        ma_sound sound{};
        ma_audio_buffer buffer{};
        bool soundInited = false;
        bool bufferInited = false;
        std::vector<float> samples; // owned copy so the resource can be freed
        double endTime = 0.0;       // silent mode
    };

    bool initialized = false;
    bool hasDevice = false;
    bool engineInited = false;
    ma_engine engine{};
    float masterVolume = 1.0f;
    uint64_t nextHandle = 1;
    std::vector<std::unique_ptr<SoundInstance>> sounds;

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
    }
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
    m_impl->sounds.clear();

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
    if (m_impl->engineInited) {
        ma_engine_uninit(&m_impl->engine);
        m_impl->engineInited = false;
    }
    m_impl->hasDevice = false;
    m_impl->initialized = false;
}

bool AudioSystem::IsInitialized() const { return m_impl->initialized; }
bool AudioSystem::HasDevice() const { return m_impl->hasDevice; }

uint64_t AudioSystem::Play(const AudioData& data, bool loop, float volume) {
    if (!m_impl->initialized) return 0;
    if (data.samples.empty() || data.channels <= 0 || data.sampleRate <= 0) return 0;

    auto inst = std::make_unique<Impl::SoundInstance>();
    inst->id = m_impl->nextHandle++;
    inst->loop = loop;
    inst->volume = volume;
    inst->samples = data.samples;

    if (m_impl->hasDevice && m_impl->engineInited) {
        const ma_uint64 frameCount =
            static_cast<ma_uint64>(data.samples.size() / static_cast<size_t>(data.channels));
        ma_audio_buffer_config bufCfg =
            ma_audio_buffer_config_init(ma_format_f32, static_cast<ma_uint32>(data.channels),
                                        frameCount, inst->samples.data(), nullptr);
        if (ma_audio_buffer_init(&bufCfg, &inst->buffer) == MA_SUCCESS) {
            inst->bufferInited = true;
            if (ma_sound_init_from_data_source(&m_impl->engine, &inst->buffer, 0, nullptr,
                                               &inst->sound) == MA_SUCCESS) {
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
    m_impl->sounds.push_back(std::move(inst));
    return id;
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
    if (inst == nullptr || !inst->playing) return false;
    if (inst->deviceBacked) {
        return ma_sound_is_playing(&inst->sound) != 0 || !ma_sound_at_end(&inst->sound);
    }
    if (inst->loop) return true;
    return Time::NowSeconds() < inst->endTime;
}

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
        if (!s->playing) continue;
        if (s->deviceBacked) {
            if (!s->loop && ma_sound_at_end(&s->sound)) s->playing = false;
        } else {
            if (!s->loop && now >= s->endTime) s->playing = false;
        }
    }
    m_impl->sounds.erase(
        std::remove_if(m_impl->sounds.begin(), m_impl->sounds.end(),
                       [&](const std::unique_ptr<Impl::SoundInstance>& s) {
                           if (s->playing) return false;
                           m_impl->DestroyInstance(*s);
                           return true;
                       }),
        m_impl->sounds.end());
}

int AudioSystem::ActiveSoundCount() const {
    int n = 0;
    for (const auto& s : m_impl->sounds) {
        if (s->playing) ++n;
    }
    return n;
}

} // namespace ge
