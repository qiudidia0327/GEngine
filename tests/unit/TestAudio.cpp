#include "GE_Test.h"

#include "audio/AudioSystem.h"
#include "components/AudioSourceComponent.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Time.h"
#include "resource/ResourceManager.h"
#include "scene/Scene.h"

#include <cmath>
#include <string>
#include <vector>

using namespace ge;

namespace {

void WriteWavTone(const std::string& absPath, int sampleRate, int sampleCount) {
    std::vector<uint8_t> data;
    auto push32 = [&](uint32_t v) {
        data.push_back(static_cast<uint8_t>(v & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    };
    auto push16 = [&](uint16_t v) {
        data.push_back(static_cast<uint8_t>(v & 0xFF));
        data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    auto pushStr = [&](const char* s) {
        for (int i = 0; i < 4; ++i) data.push_back(static_cast<uint8_t>(s[i]));
    };
    const uint32_t dataBytes = static_cast<uint32_t>(sampleCount * 2);
    pushStr("RIFF");
    push32(36 + dataBytes);
    pushStr("WAVE");
    pushStr("fmt ");
    push32(16);
    push16(1);
    push16(1);
    push32(static_cast<uint32_t>(sampleRate));
    push32(static_cast<uint32_t>(sampleRate * 2));
    push16(2);
    push16(16);
    pushStr("data");
    push32(dataBytes);
    for (int i = 0; i < sampleCount; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        const int16_t s = static_cast<int16_t>(std::sin(2.0 * 3.14159265358979 * 440.0 * t) * 6000.0);
        push16(static_cast<uint16_t>(s));
    }
    GE_CHECK(fs::WriteBinaryFile(absPath, data));
}

} // namespace

GE_TEST(audio, silent_mode_play_stop_and_loop) {
    AudioSystem& audio = AudioSystem::Get();
    GE_CHECK(audio.Initialize(false)); // silent mode: no device touched
    GE_CHECK(audio.IsInitialized());
    GE_CHECK_FALSE(audio.HasDevice());

    // Build an in-memory AudioData (0.08s mono 4000Hz).
    AudioData clip("test_tone");
    clip.channels = 1;
    clip.sampleRate = 4000;
    clip.samples.assign(320, 0.25f);
    GE_CHECK_NEAR(clip.Duration(), 0.08, 1e-6);

    const uint64_t h = audio.Play(clip, false, 0.5f);
    GE_CHECK_GT(h, static_cast<uint64_t>(0));
    GE_CHECK(audio.IsPlaying(h));
    GE_CHECK_EQ(audio.ActiveSoundCount(), 1);

    audio.SetMasterVolume(0.7f);
    GE_CHECK_NEAR(audio.MasterVolume(), 0.7f, 1e-6f);
    audio.SetVolume(h, 0.9f);

    // After the clip duration passes, Update() cleans the finished sound up.
    Time::SleepMillis(110);
    audio.Update();
    GE_CHECK_FALSE(audio.IsPlaying(h));
    GE_CHECK_EQ(audio.ActiveSoundCount(), 0);

    // Loop stays active until stopped.
    const uint64_t loopHandle = audio.Play(clip, true, 1.0f);
    GE_CHECK_GT(loopHandle, static_cast<uint64_t>(0));
    Time::SleepMillis(110);
    audio.Update();
    GE_CHECK(audio.IsPlaying(loopHandle));
    GE_CHECK_EQ(audio.ActiveSoundCount(), 1);
    audio.Stop(loopHandle);
    GE_CHECK_FALSE(audio.IsPlaying(loopHandle));
    GE_CHECK_EQ(audio.ActiveSoundCount(), 0);

    // Invalid clip yields handle 0.
    AudioData empty("empty");
    GE_CHECK_EQ(audio.Play(empty), static_cast<uint64_t>(0));

    audio.StopAll();
    audio.Shutdown();
    GE_CHECK_FALSE(audio.IsInitialized());
}

GE_TEST(audio, audio_source_component_play_on_start) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_audio");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    WriteWavTone(fs::JoinPath(dir, "tone.wav"), 8000, 640); // 0.08s

    ResourceManager& rm = ResourceManager::Get();
    rm.Shutdown();
    rm.Initialize(dir);

    AudioSystem& audio = AudioSystem::Get();
    audio.Initialize(false);

    Scene scene("Main");
    Node* node = scene.CreateNode("Music");
    auto* src = node->AddComponent(std::make_unique<AudioSourceComponent>());
    src->clipPath = "tone.wav";
    src->playOnStart = true;
    src->volume = 0.8f;

    GE_CHECK_FALSE(src->IsPlaying()); // not started yet
    scene.Start();
    GE_CHECK_NOT_NULL(src->GetAudio());
    GE_CHECK_FALSE(src->GetAudio()->IsPlaceholder());
    GE_CHECK(src->IsPlaying());
    GE_CHECK_EQ(audio.ActiveSoundCount(), 1);

    src->Stop();
    GE_CHECK_FALSE(src->IsPlaying());
    GE_CHECK_EQ(audio.ActiveSoundCount(), 0);

    // Manual Play + looping + scene clear stops playback.
    src->loop = true;
    GE_CHECK(src->Play());
    GE_CHECK(src->IsPlaying());
    scene.Update(0.016f);
    GE_CHECK(src->IsPlaying());
    scene.Clear();
    GE_CHECK_EQ(audio.ActiveSoundCount(), 0);

    audio.Shutdown();
    rm.Clear();
    fs::RemoveDirectoryRecursive(dir);
}
