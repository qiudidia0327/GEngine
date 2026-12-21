#include "GE_Test.h"

#include "audio/AudioSystem.h"
#include "audio/SoundSynth.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/Resource.h"
#include "resource/ResourceLoaders.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace ge;

namespace {

constexpr int kSr = 44100;

std::string MakeSfxTmpDir() {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_sfx");
    fs::RemoveDirectoryRecursive(dir);
    fs::CreateDirectories(dir);
    return dir;
}

uint16_t ReadU16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t ReadU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

// Estimate fundamental frequency from zero crossings inside [t0, t1].
double EstimateFreq(const std::vector<float>& samples, int sr, double t0, double t1) {
    const int a = static_cast<int>(t0 * sr);
    const int b = static_cast<int>(t1 * sr);
    if (a <= 0 || b >= static_cast<int>(samples.size()) || b <= a) return 0.0;
    int crossings = 0;
    for (int i = a + 1; i < b; ++i) {
        if ((samples[static_cast<size_t>(i - 1)] < 0.0f) !=
            (samples[static_cast<size_t>(i)] < 0.0f)) {
            ++crossings;
        }
    }
    return crossings / (2.0 * (t1 - t0));
}

float PeakAbs(const std::vector<float>& samples, double t0, double t1, int sr) {
    const int a = std::max(0, static_cast<int>(t0 * sr));
    const int b = std::min(static_cast<int>(samples.size()), static_cast<int>(t1 * sr));
    float peak = 0.0f;
    for (int i = a; i < b; ++i) peak = std::max(peak, std::fabs(samples[static_cast<size_t>(i)]));
    return peak;
}

float Energy(const std::vector<float>& samples, int a, int b) {
    a = std::max(0, a);
    b = std::min(static_cast<int>(samples.size()), b);
    float sum = 0.0f;
    for (int i = a; i < b; ++i) {
        const float v = samples[static_cast<size_t>(i)];
        sum += v * v;
    }
    return sum;
}

} // namespace

GE_TEST(sfx, sine_zero_crossing_frequency) {
    sfx::SynthPatch patch;
    patch.waveform = sfx::Waveform::Sine;
    patch.freqHz = 440.0f;
    patch.durationSec = 0.5f;
    patch.attack = 0.0f;
    patch.decay = 0.0f;
    patch.sustain = 1.0f;
    patch.release = 0.0f;
    patch.volume = 1.0f;

    const std::vector<float> samples = sfx::RenderPatch(patch, kSr);
    GE_CHECK(!samples.empty());
    const double freq = EstimateFreq(samples, kSr, 0.15, 0.35);
    GE_CHECK_NEAR(freq, 440.0, 8.0);
}

GE_TEST(sfx, waveforms_nonzero_and_bounded) {
    const sfx::Waveform waves[] = {sfx::Waveform::Sine,  sfx::Waveform::Square,
                                    sfx::Waveform::Saw,   sfx::Waveform::Triangle,
                                    sfx::Waveform::Pulse, sfx::Waveform::NoiseWhite,
                                    sfx::Waveform::NoisePink};
    for (sfx::Waveform w : waves) {
        sfx::SynthPatch patch;
        patch.waveform = w;
        patch.freqHz = 330.0f;
        patch.durationSec = 0.2f;
        patch.attack = 0.001f;
        patch.decay = 0.01f;
        patch.sustain = 0.8f;
        patch.release = 0.01f;
        patch.duty = 0.3f;
        patch.volume = 0.9f;

        const std::vector<float> samples = sfx::RenderPatch(patch, kSr);
        GE_CHECK(!samples.empty());
        float peak = 0.0f;
        double sumSq = 0.0;
        for (float v : samples) {
            GE_CHECK(v >= -1.0f && v <= 1.0f);
            peak = std::max(peak, std::fabs(v));
            sumSq += static_cast<double>(v) * v;
        }
        GE_CHECK_GT(peak, 0.05f);
        GE_CHECK_GT(std::sqrt(sumSq / samples.size()), 0.02);
    }
}

GE_TEST(sfx, noise_rms_reasonable) {
    sfx::SynthPatch white;
    white.waveform = sfx::Waveform::NoiseWhite;
    white.durationSec = 0.2f;
    white.attack = 0.0f;
    white.decay = 0.0f;
    white.sustain = 1.0f;
    white.release = 0.0f;
    white.volume = 1.0f;
    const std::vector<float> w = sfx::RenderPatch(white, kSr);
    double wSum = 0.0;
    for (float v : w) wSum += static_cast<double>(v) * v;
    const double wRms = std::sqrt(wSum / w.size());
    GE_CHECK_GT(wRms, 0.40);
    GE_CHECK_LT(wRms, 0.75);

    sfx::SynthPatch pink = white;
    pink.waveform = sfx::Waveform::NoisePink;
    const std::vector<float> p = sfx::RenderPatch(pink, kSr);
    double pSum = 0.0;
    for (float v : p) pSum += static_cast<double>(v) * v;
    const double pRms = std::sqrt(pSum / p.size());
    GE_CHECK_GT(pRms, 0.03);
    GE_CHECK_LT(pRms, 0.55);
}

GE_TEST(sfx, adsr_shape_and_total_length) {
    sfx::SynthPatch patch;
    patch.waveform = sfx::Waveform::Sine;
    patch.freqHz = 1000.0f;
    patch.durationSec = 0.3f;
    patch.attack = 0.05f;
    patch.decay = 0.05f;
    patch.sustain = 0.5f;
    patch.release = 0.1f;
    patch.volume = 1.0f;

    const std::vector<float> samples = sfx::RenderPatch(patch, kSr);
    // total = (duration + release) * sampleRate
    GE_CHECK_NEAR(static_cast<double>(samples.size()), 0.4 * kSr, 2.0);

    // Attack: peak rises between early and late attack windows.
    const float earlyPeak = PeakAbs(samples, 0.005, 0.015, kSr);
    const float lateAttackPeak = PeakAbs(samples, 0.035, 0.045, kSr);
    GE_CHECK_GT(lateAttackPeak, earlyPeak);
    GE_CHECK_GT(earlyPeak, 0.05f);

    // Sustain: peak around sustain level 0.5.
    const float sustainPeak = PeakAbs(samples, 0.20, 0.28, kSr);
    GE_CHECK_GT(sustainPeak, 0.40f);
    GE_CHECK_LT(sustainPeak, 0.60f);

    // Release: final 0.01s tail decays to near zero (release ends at 0.40s).
    const float tailPeak = PeakAbs(samples, 0.39, 0.40, kSr);
    GE_CHECK_LT(tailPeak, 0.06f);
    GE_CHECK_LT(std::fabs(samples.back()), 0.002f);
}

GE_TEST(sfx, exponential_sweep_frequency_changes) {
    sfx::SynthPatch patch;
    patch.waveform = sfx::Waveform::Sine;
    patch.freqHz = 200.0f;
    patch.freqEndHz = 2000.0f;
    patch.freqExponential = true;
    patch.durationSec = 0.3f;
    patch.attack = 0.0f;
    patch.decay = 0.0f;
    patch.sustain = 1.0f;
    patch.release = 0.0f;
    patch.volume = 1.0f;

    const std::vector<float> samples = sfx::RenderPatch(patch, kSr);
    const double early = EstimateFreq(samples, kSr, 0.01, 0.05);
    const double late = EstimateFreq(samples, kSr, 0.25, 0.29);
    GE_CHECK_GT(late, early * 3.0);
    GE_CHECK_GT(early, 180.0);
    GE_CHECK_LT(late, 2400.0);
}

GE_TEST(sfx, pattern_length_and_step_energy) {
    sfx::SequencerPattern pattern;
    pattern.bpm = 120;
    pattern.steps = 16;
    sfx::PatternChannel channel;
    channel.name = "lead";
    channel.patchIndex = 0;
    channel.steps.assign(16, sfx::PatternStep{});
    channel.steps[0].enabled = true;
    channel.steps[0].semitone = 0;
    channel.steps[8].enabled = true;
    channel.steps[8].semitone = 0;
    pattern.channels.push_back(channel);

    sfx::SynthPatch patch;
    patch.waveform = sfx::Waveform::Square;
    patch.freqHz = 440.0f;
    patch.durationSec = 0.1f;
    patch.attack = 0.002f;
    patch.decay = 0.02f;
    patch.sustain = 0.6f;
    patch.release = 0.02f;
    std::vector<sfx::SynthPatch> patches{patch};

    const std::vector<float> samples = sfx::RenderPattern(pattern, patches, kSr);
    GE_CHECK(!samples.empty());
    // 16 steps * 0.125s + release tail.
    GE_CHECK_NEAR(static_cast<double>(samples.size()), 16.0 * 0.125 * kSr + 0.02 * kSr, 300.0);

    const int stepN = static_cast<int>(std::lround(60.0 / 120.0 / 4.0 * kSr));
    const float enabledEnergy = Energy(samples, 0, stepN);
    const float disabledEnergy = Energy(samples, 2 * stepN, 3 * stepN);
    GE_CHECK_GT(enabledEnergy, disabledEnergy * 20.0f);

    // 32 steps.
    pattern.steps = 32;
    channel.steps.resize(32);
    pattern.channels[0] = channel;
    const std::vector<float> samples32 = sfx::RenderPattern(pattern, patches, kSr);
    GE_CHECK_NEAR(static_cast<double>(samples32.size()), 32.0 * 0.125 * kSr + 0.02 * kSr, 300.0);
}

GE_TEST(sfx, pattern_peak_normalization_bounded) {
    sfx::SequencerPattern pattern;
    pattern.bpm = 120;
    pattern.steps = 16;
    for (int c = 0; c < 4; ++c) {
        sfx::PatternChannel channel;
        channel.patchIndex = 0;
        channel.steps.assign(16, sfx::PatternStep{});
        for (int s = 0; s < 16; ++s) {
            channel.steps[static_cast<size_t>(s)].enabled = true;
            channel.steps[static_cast<size_t>(s)].velocity = 1.0f;
        }
        pattern.channels.push_back(channel);
    }
    sfx::SynthPatch patch;
    patch.waveform = sfx::Waveform::Saw;
    patch.freqHz = 220.0f;
    patch.durationSec = 0.1f;
    patch.volume = 1.0f;
    patch.attack = 0.0f;
    patch.decay = 0.0f;
    patch.sustain = 1.0f;
    patch.release = 0.0f;
    std::vector<sfx::SynthPatch> patches{patch};

    const std::vector<float> samples = sfx::RenderPattern(pattern, patches, kSr);
    GE_CHECK(!samples.empty());
    for (float v : samples) GE_CHECK(v >= -1.0f && v <= 1.0f);
}

GE_TEST(sfx, wav_write_header_and_readback) {
    const std::string dir = MakeSfxTmpDir();
    const std::string path = fs::JoinPath(dir, "tone.wav");

    std::vector<float> samples(1000);
    for (int i = 0; i < 1000; ++i) {
        samples[static_cast<size_t>(i)] =
            0.5f * std::sin(2.0 * 3.14159265358979 * 440.0 * i / kSr);
    }
    GE_CHECK(sfx::WriteWavFile(path, samples, kSr, 1));

    std::vector<uint8_t> bytes;
    GE_CHECK(fs::ReadBinaryFile(path, bytes));
    GE_CHECK_GE(bytes.size(), 44u);
    GE_CHECK(std::memcmp(bytes.data(), "RIFF", 4) == 0);
    GE_CHECK(std::memcmp(bytes.data() + 8, "WAVE", 4) == 0);
    GE_CHECK(std::memcmp(bytes.data() + 12, "fmt ", 4) == 0);
    GE_CHECK_EQ(ReadU16(bytes.data() + 22), 1);                 // mono
    GE_CHECK_EQ(ReadU32(bytes.data() + 24), static_cast<uint32_t>(kSr));
    GE_CHECK_EQ(ReadU16(bytes.data() + 34), 16);                // bits
    GE_CHECK(std::memcmp(bytes.data() + 36, "data", 4) == 0);
    GE_CHECK_EQ(ReadU32(bytes.data() + 40), 1000u * 2);

    std::vector<float> readBack;
    int sr = 0, ch = 0;
    GE_CHECK(sfx::ReadWavFile(path, readBack, sr, ch));
    GE_CHECK_EQ(sr, kSr);
    GE_CHECK_EQ(ch, 1);
    GE_CHECK_EQ(static_cast<int>(readBack.size()), 1000);
    for (size_t i = 0; i < samples.size(); ++i) {
        GE_CHECK_NEAR(readBack[i], samples[i], 1.0f / 32768.0f + 1e-6f);
    }

    // Stereo interleaved round trip.
    const std::string stereoPath = fs::JoinPath(dir, "stereo.wav");
    std::vector<float> stereo(2000, 0.25f);
    GE_CHECK(sfx::WriteWavFile(stereoPath, stereo, kSr, 2));
    std::vector<float> stereoBack;
    int sr2 = 0, ch2 = 0;
    GE_CHECK(sfx::ReadWavFile(stereoPath, stereoBack, sr2, ch2));
    GE_CHECK_EQ(ch2, 2);
    GE_CHECK_EQ(static_cast<int>(stereoBack.size()), 2000);

    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(sfx, gesfx_roundtrip_and_bad_files_rejected) {
    const std::string dir = MakeSfxTmpDir();
    const std::string path = fs::JoinPath(dir, "demo.gesfx");

    sfx::SoundProject project = sfx::MakeDemoProject();
    GE_CHECK(project.SaveToFile(path));

    sfx::SoundProject loaded;
    GE_CHECK(loaded.LoadFromFile(path));
    GE_CHECK_EQ(loaded.format, std::string("GEngine.SoundLab"));
    GE_CHECK_EQ(loaded.version, 1);
    GE_CHECK_EQ(loaded.name, project.name);
    GE_CHECK_EQ(loaded.bpm, project.bpm);
    GE_CHECK_EQ(loaded.steps, project.steps);
    GE_CHECK_EQ(static_cast<int>(loaded.patches.size()),
                static_cast<int>(project.patches.size()));
    GE_CHECK_EQ(static_cast<int>(loaded.pattern.channels.size()),
                static_cast<int>(project.pattern.channels.size()));
    int enabled = 0;
    for (const auto& ch : loaded.pattern.channels) {
        for (const auto& step : ch.steps) {
            if (step.enabled) ++enabled;
        }
    }
    GE_CHECK_GT(enabled, 0);

    // Bad JSON.
    const std::string badJson = fs::JoinPath(dir, "bad_json.gesfx");
    GE_CHECK(fs::WriteTextFile(badJson, "{not json"));
    sfx::SoundProject bad1;
    GE_CHECK_FALSE(bad1.LoadFromFile(badJson));

    // Wrong format.
    const std::string badFmt = fs::JoinPath(dir, "bad_fmt.gesfx");
    GE_CHECK(fs::WriteTextFile(badFmt, "{\"format\":\"Other\",\"version\":1}"));
    sfx::SoundProject bad2;
    GE_CHECK_FALSE(bad2.LoadFromFile(badFmt));

    // Wrong version.
    const std::string badVer = fs::JoinPath(dir, "bad_ver.gesfx");
    GE_CHECK(fs::WriteTextFile(badVer, "{\"format\":\"GEngine.SoundLab\",\"version\":99}"));
    sfx::SoundProject bad3;
    GE_CHECK_FALSE(bad3.LoadFromFile(badVer));

    // Missing patches.
    const std::string noPatches = fs::JoinPath(dir, "no_patches.gesfx");
    GE_CHECK(fs::WriteTextFile(noPatches,
                               "{\"format\":\"GEngine.SoundLab\",\"version\":1,"
                               "\"patches\":[]}"));
    sfx::SoundProject bad4;
    GE_CHECK_FALSE(bad4.LoadFromFile(noPatches));

    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(sfx, exported_wav_decodes_as_audio_data) {
    const std::string dir = MakeSfxTmpDir();
    const std::string path = fs::JoinPath(dir, "export.wav");

    sfx::SynthPatch patch;
    patch.waveform = sfx::Waveform::Square;
    patch.freqHz = 660.0f;
    patch.durationSec = 0.2f;
    patch.volume = 0.8f;
    const std::vector<float> samples = sfx::RenderPatch(patch, kSr);
    GE_CHECK(sfx::WriteWavFile(path, samples, kSr, 1));

    Resource* decoded = res::DecodeAudio(path, "export.wav");
    GE_CHECK_NOT_NULL(decoded);
    auto* audio = dynamic_cast<AudioData*>(decoded);
    GE_CHECK_NOT_NULL(audio);
    GE_CHECK(!audio->samples.empty());
    GE_CHECK_EQ(audio->sampleRate, kSr);
    GE_CHECK_EQ(audio->channels, 1);
    delete decoded;

    fs::RemoveDirectoryRecursive(dir);
}

GE_TEST(sfx, audio_system_preview_handle_valid) {
    AudioSystem& audio = AudioSystem::Get();
    GE_CHECK(audio.Initialize(false)); // silent headless mode

    sfx::SynthPatch patch;
    patch.waveform = sfx::Waveform::Sine;
    patch.freqHz = 523.25f;
    patch.durationSec = 0.15f;
    patch.volume = 0.6f;

    const uint64_t handle = sfx::PreviewPatch(patch, "unit_sfx_patch", false, 0.6f);
    GE_CHECK_GT(handle, static_cast<uint64_t>(0));
    GE_CHECK(audio.IsPlaying(handle));
    sfx::StopPreview(handle);
    GE_CHECK_FALSE(audio.IsPlaying(handle));

    const sfx::SoundProject demo = sfx::MakeDemoProject();
    const uint64_t patternHandle =
        sfx::PreviewPattern(demo.pattern, demo.patches, "unit_sfx_pattern", false, 0.5f);
    GE_CHECK_GT(patternHandle, static_cast<uint64_t>(0));
    audio.Stop(patternHandle);
    GE_CHECK_FALSE(audio.IsPlaying(patternHandle));

    audio.Shutdown();
}
