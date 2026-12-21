#include "audio/SoundSynth.h"

#include "audio/AudioSystem.h"
#include "platform/FileSystem.h"
#include "resource/Resource.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <random>

namespace ge::sfx {

namespace {

constexpr double kPi = 3.14159265358979323846;

float Clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }

float ClampRange(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

// Deterministic white-noise source so renders are reproducible (tests / previews).
float NextWhite(std::mt19937& rng) {
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    return dist(rng);
}

// Paul Kellet pink-noise filter; state persists across samples of one render.
float PinkSample(std::mt19937& rng, double& b0, double& b1, double& b2, double& b3,
                 double& b4, double& b5, double& b6) {
    const double w = static_cast<double>(NextWhite(rng));
    b0 = 0.99886 * b0 + w * 0.0555179;
    b1 = 0.99332 * b1 + w * 0.0750759;
    b2 = 0.96900 * b2 + w * 0.1538520;
    b3 = 0.86650 * b3 + w * 0.3104856;
    b4 = 0.55000 * b4 + w * 0.5329522;
    b5 = -0.7616 * b5 - w * 0.0168980;
    b6 = w * 0.115926;
    const double pink = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
    return static_cast<float>(ClampRange(static_cast<float>(pink), -1.0f, 1.0f));
}

float WaveformSample(Waveform w, double phase, float duty, std::mt19937& rng,
                    double pink[7]) {
    const double twoPi = 2.0 * kPi;
    switch (w) {
        case Waveform::Sine:
            return static_cast<float>(std::sin(phase));
        case Waveform::Square:
            return phase < kPi ? 1.0f : -1.0f;
        case Waveform::Saw: {
            const double t = phase / twoPi; // 0..1
            return static_cast<float>(2.0 * t - 1.0);
        }
        case Waveform::Triangle: {
            const double t = phase / twoPi;
            return static_cast<float>(4.0 * std::fabs(t - 0.5) - 1.0);
        }
        case Waveform::Pulse:
            return phase / twoPi < static_cast<double>(duty) ? 1.0f : -1.0f;
        case Waveform::NoiseWhite:
            return NextWhite(rng);
        case Waveform::NoisePink:
            return PinkSample(rng, pink[0], pink[1], pink[2], pink[3], pink[4], pink[5],
                              pink[6]);
    }
    return 0.0f;
}

} // namespace

// ---------------------------------------------------------------------------
// Waveform metadata
// ---------------------------------------------------------------------------

const char* WaveformId(Waveform waveform) {
    switch (waveform) {
        case Waveform::Sine: return "sine";
        case Waveform::Square: return "square";
        case Waveform::Saw: return "saw";
        case Waveform::Triangle: return "triangle";
        case Waveform::Pulse: return "pulse";
        case Waveform::NoiseWhite: return "noise_white";
        case Waveform::NoisePink: return "noise_pink";
    }
    return "sine";
}

Waveform ParseWaveform(const std::string& id, Waveform fallback) {
    if (id == "sine") return Waveform::Sine;
    if (id == "square") return Waveform::Square;
    if (id == "saw") return Waveform::Saw;
    if (id == "triangle") return Waveform::Triangle;
    if (id == "pulse") return Waveform::Pulse;
    if (id == "noise_white" || id == "white") return Waveform::NoiseWhite;
    if (id == "noise_pink" || id == "pink") return Waveform::NoisePink;
    return fallback;
}

const char* WaveformDisplayName(Waveform waveform) {
    switch (waveform) {
        case Waveform::Sine: return "Sine";
        case Waveform::Square: return "Square";
        case Waveform::Saw: return "Saw";
        case Waveform::Triangle: return "Triangle";
        case Waveform::Pulse: return "Pulse";
        case Waveform::NoiseWhite: return "White Noise";
        case Waveform::NoisePink: return "Pink Noise";
    }
    return "Sine";
}

// ---------------------------------------------------------------------------
// SynthPatch JSON
// ---------------------------------------------------------------------------

nlohmann::json SynthPatch::ToJson() const {
    return nlohmann::json{
        {"waveform", WaveformId(waveform)},
        {"freqHz", freqHz},
        {"freqEndHz", freqEndHz},
        {"freqExponential", freqExponential},
        {"durationSec", durationSec},
        {"volume", volume},
        {"attack", attack},
        {"decay", decay},
        {"sustain", sustain},
        {"release", release},
        {"duty", duty},
        {"vibratoRate", vibratoRate},
        {"vibratoDepth", vibratoDepth},
        {"noiseMix", noiseMix},
    };
}

bool SynthPatch::FromJson(const nlohmann::json& j) {
    if (!j.is_object()) return false;
    waveform = ParseWaveform(j.value("waveform", std::string("sine")), waveform);
    freqHz = ClampRange(j.value("freqHz", 440.0f), 1.0f, 20000.0f);
    freqEndHz = std::max(0.0f, j.value("freqEndHz", 0.0f));
    freqExponential = j.value("freqExponential", true);
    durationSec = ClampRange(j.value("durationSec", 0.25f), 0.01f, 30.0f);
    volume = Clamp01(j.value("volume", 0.8f));
    attack = std::max(0.0f, j.value("attack", 0.005f));
    decay = std::max(0.0f, j.value("decay", 0.05f));
    sustain = Clamp01(j.value("sustain", 0.6f));
    release = std::max(0.0f, j.value("release", 0.08f));
    duty = Clamp01(j.value("duty", 0.5f));
    vibratoRate = std::max(0.0f, j.value("vibratoRate", 0.0f));
    vibratoDepth = std::max(0.0f, j.value("vibratoDepth", 0.0f));
    noiseMix = Clamp01(j.value("noiseMix", 0.0f));
    return true;
}

// ---------------------------------------------------------------------------
// PatternStep / PatternChannel / SequencerPattern JSON
// ---------------------------------------------------------------------------

nlohmann::json PatternStep::ToJson() const {
    return nlohmann::json{
        {"enabled", enabled},
        {"semitone", semitone},
        {"freqHz", freqHz},
        {"velocity", velocity},
    };
}

bool PatternStep::FromJson(const nlohmann::json& j) {
    if (!j.is_object()) return false;
    enabled = j.value("enabled", false);
    semitone = j.value("semitone", 0);
    freqHz = std::max(0.0f, j.value("freqHz", 0.0f));
    velocity = Clamp01(j.value("velocity", 1.0f));
    return true;
}

nlohmann::json PatternChannel::ToJson() const {
    nlohmann::json stepsJson = nlohmann::json::array();
    for (const PatternStep& s : steps) stepsJson.push_back(s.ToJson());
    return nlohmann::json{
        {"name", name},
        {"patchIndex", patchIndex},
        {"steps", std::move(stepsJson)},
    };
}

bool PatternChannel::FromJson(const nlohmann::json& j, int stepCount) {
    if (!j.is_object()) return false;
    name = j.value("name", std::string("lead"));
    patchIndex = std::max(0, j.value("patchIndex", 0));
    steps.clear();
    if (j.contains("steps") && j["steps"].is_array()) {
        for (const auto& sj : j["steps"]) {
            PatternStep step;
            if (step.FromJson(sj)) steps.push_back(std::move(step));
        }
    }
    if (stepCount > 0) {
        while (static_cast<int>(steps.size()) < stepCount) steps.emplace_back();
        if (static_cast<int>(steps.size()) > stepCount) steps.resize(stepCount);
    }
    return true;
}

nlohmann::json SequencerPattern::ToJson() const {
    nlohmann::json channelsJson = nlohmann::json::array();
    for (const PatternChannel& c : channels) channelsJson.push_back(c.ToJson());
    return nlohmann::json{
        {"bpm", bpm},
        {"steps", steps},
        {"channels", std::move(channelsJson)},
    };
}

bool SequencerPattern::FromJson(const nlohmann::json& j) {
    if (!j.is_object()) return false;
    bpm = ClampRange(j.value("bpm", 120), 20, 400);
    steps = j.value("steps", 16);
    if (steps != 16 && steps != 32) steps = 16;
    channels.clear();
    if (j.contains("channels") && j["channels"].is_array()) {
        for (const auto& cj : j["channels"]) {
            PatternChannel channel;
            if (channel.FromJson(cj, steps)) channels.push_back(std::move(channel));
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// SoundProject JSON / file IO
// ---------------------------------------------------------------------------

nlohmann::json SoundProject::ToJson() const {
    nlohmann::json patchesJson = nlohmann::json::array();
    for (const SynthPatch& p : patches) patchesJson.push_back(p.ToJson());
    return nlohmann::json{
        {"format", format},
        {"version", version},
        {"name", name},
        {"sampleRate", sampleRate},
        {"bpm", bpm},
        {"steps", steps},
        {"patches", std::move(patchesJson)},
        {"pattern", pattern.ToJson()},
    };
}

bool SoundProject::FromJson(const nlohmann::json& j) {
    if (!j.is_object()) return false;
    if (j.value("format", std::string()) != "GEngine.SoundLab") return false;
    if (j.value("version", 0) != 1) return false;

    name = j.value("name", std::string("untitled"));
    sampleRate = ClampRange(j.value("sampleRate", 44100), 8000, 192000);
    bpm = ClampRange(j.value("bpm", 120), 20, 400);
    steps = j.value("steps", 16);
    if (steps != 16 && steps != 32) steps = 16;

    patches.clear();
    if (j.contains("patches") && j["patches"].is_array()) {
        for (const auto& pj : j["patches"]) {
            SynthPatch patch;
            if (patch.FromJson(pj)) patches.push_back(std::move(patch));
        }
    }
    if (patches.empty()) return false;

    pattern = SequencerPattern{};
    pattern.bpm = bpm;
    pattern.steps = steps;
    if (j.contains("pattern") && j["pattern"].is_object()) {
        if (!pattern.FromJson(j["pattern"])) return false;
    }
    if (pattern.channels.empty()) {
        PatternChannel channel;
        channel.name = "lead";
        channel.patchIndex = 0;
        channel.steps.assign(steps, PatternStep{});
        pattern.channels.push_back(std::move(channel));
    }
    for (PatternChannel& channel : pattern.channels) {
        channel.patchIndex = std::min(channel.patchIndex, static_cast<int>(patches.size()) - 1);
        if (static_cast<int>(channel.steps.size()) != steps) {
            channel.steps.resize(steps);
        }
    }
    return true;
}

bool SoundProject::SaveToFile(const std::string& path) const {
    if (path.empty()) return false;
    fs::CreateParentDirectories(path);
    return fs::WriteTextFile(path, ToJson().dump(2) + "\n");
}

bool SoundProject::LoadFromFile(const std::string& path) {
    std::string text;
    if (!fs::ReadTextFile(path, text)) return false;
    nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded()) return false;
    return FromJson(j);
}

// ---------------------------------------------------------------------------
// RenderPatch
// ---------------------------------------------------------------------------

std::vector<float> RenderPatch(const SynthPatch& patch, int sampleRate) {
    if (sampleRate <= 0 || patch.freqHz <= 0.0f || patch.durationSec <= 0.0f) return {};

    const int sr = sampleRate;
    const int noteN = std::max(1, static_cast<int>(std::lround(patch.durationSec * sr)));
    const int releaseN = std::max(0, static_cast<int>(std::lround(patch.release * sr)));
    const int totalN = noteN + releaseN;

    // ADSR phase sample counts (attack/decay clamped into the note region).
    int nAttack = std::min(noteN, std::max(0, static_cast<int>(std::lround(patch.attack * sr))));
    int nDecay = std::min(noteN - nAttack,
                          std::max(0, static_cast<int>(std::lround(patch.decay * sr))));

    std::vector<float> out(static_cast<size_t>(totalN), 0.0f);
    std::mt19937 rng(0x5EED1234u); // fixed seed: deterministic renders
    double pink[7] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    double phase = 0.0;

    const bool tonal = patch.waveform != Waveform::NoiseWhite &&
                       patch.waveform != Waveform::NoisePink;
    const double f0 = patch.freqHz;
    const double f1 = patch.freqEndHz > 0.0f ? patch.freqEndHz : f0;
    const double sweepT = std::max(1e-4, static_cast<double>(patch.durationSec));

    for (int i = 0; i < totalN; ++i) {
        const double t = static_cast<double>(i) / sr;

        // Envelope.
        float env = 0.0f;
        if (i < nAttack) {
            env = nAttack > 0 ? static_cast<float>(i) / nAttack : 1.0f;
        } else if (i < nAttack + nDecay) {
            const float k = nDecay > 0 ? static_cast<float>(i - nAttack) / nDecay : 1.0f;
            env = 1.0f - (1.0f - patch.sustain) * k;
        } else if (i < noteN) {
            env = patch.sustain;
        } else {
            const int relIdx = i - noteN;
            env = releaseN > 0 ? patch.sustain * (1.0f - static_cast<float>(relIdx) / releaseN)
                              : 0.0f;
            env = std::max(0.0f, env);
        }

        float sample = 0.0f;
        if (tonal) {
            // Instantaneous frequency with optional sweep + vibrato.
            double freq = f0;
            if (f1 != f0) {
                const double k = std::min(1.0, t / sweepT);
                if (patch.freqExponential) {
                    freq = f0 * std::pow(f1 / f0, k);
                } else {
                    freq = f0 + (f1 - f0) * k;
                }
            }
            if (patch.vibratoRate > 0.0f && patch.vibratoDepth > 0.0f) {
                freq += patch.vibratoDepth * std::sin(2.0 * kPi * patch.vibratoRate * t);
            }
            phase += 2.0 * kPi * freq / sr;
            if (phase > 2.0 * kPi * 1024.0) phase = std::fmod(phase, 2.0 * kPi);

            sample = WaveformSample(patch.waveform, phase, patch.duty, rng, pink);
            if (patch.noiseMix > 0.0f) {
                const float noise = NextWhite(rng);
                sample = (1.0f - patch.noiseMix) * sample + patch.noiseMix * noise;
            }
        } else {
            sample = WaveformSample(patch.waveform, phase, patch.duty, rng, pink);
        }

        out[static_cast<size_t>(i)] =
            ClampRange(sample * env * patch.volume, -1.0f, 1.0f);
    }
    return out;
}

// ---------------------------------------------------------------------------
// RenderPattern
// ---------------------------------------------------------------------------

std::vector<float> RenderPattern(const SequencerPattern& pattern,
                                const std::vector<SynthPatch>& patches, int sampleRate) {
    if (sampleRate <= 0 || patches.empty() || pattern.channels.empty() || pattern.bpm <= 0) {
        return {};
    }
    const int sr = sampleRate;
    const int steps = std::max(1, pattern.steps);
    const double stepDur = 60.0 / static_cast<double>(pattern.bpm) / 4.0; // 16th notes
    const int stepN = std::max(1, static_cast<int>(std::lround(stepDur * sr)));

    int maxReleaseN = 0;
    for (const PatternChannel& ch : pattern.channels) {
        if (ch.patchIndex >= 0 && ch.patchIndex < static_cast<int>(patches.size())) {
            maxReleaseN = std::max(maxReleaseN,
                                   static_cast<int>(std::lround(patches[ch.patchIndex].release * sr)));
        }
    }
    const int totalN = steps * stepN + maxReleaseN + 1;
    std::vector<float> out(static_cast<size_t>(totalN), 0.0f);

    for (const PatternChannel& ch : pattern.channels) {
        if (ch.patchIndex < 0 || ch.patchIndex >= static_cast<int>(patches.size())) continue;
        const SynthPatch& base = patches[static_cast<size_t>(ch.patchIndex)];
        for (int s = 0; s < steps && s < static_cast<int>(ch.steps.size()); ++s) {
            const PatternStep& step = ch.steps[static_cast<size_t>(s)];
            if (!step.enabled) continue;

            SynthPatch notePatch = base;
            notePatch.durationSec = std::max(0.02, stepDur * 0.92); // staccato trigger
            notePatch.volume = base.volume * Clamp01(step.velocity);
            if (step.freqHz > 0.0f) {
                notePatch.freqHz = step.freqHz;
                notePatch.freqEndHz = 0.0f;
            } else {
                notePatch.freqHz = base.freqHz * std::pow(2.0, step.semitone / 12.0);
                if (base.freqEndHz > 0.0f) {
                    notePatch.freqEndHz =
                        base.freqEndHz * std::pow(2.0, step.semitone / 12.0);
                }
            }

            std::vector<float> note = RenderPatch(notePatch, sr);
            const int offset = s * stepN;
            const int copyN = std::min(static_cast<int>(note.size()), totalN - offset);
            for (int i = 0; i < copyN; ++i) {
                out[static_cast<size_t>(offset + i)] += note[static_cast<size_t>(i)];
            }
        }
    }

    // Peak normalization only when the sum would clip; otherwise keep dynamics.
    float peak = 0.0f;
    for (float v : out) peak = std::max(peak, std::fabs(v));
    if (peak > 1.0f) {
        const float scale = 0.98f / peak;
        for (float& v : out) v *= scale;
    }
    for (float& v : out) v = ClampRange(v, -1.0f, 1.0f);
    return out;
}

// ---------------------------------------------------------------------------
// WAV IO (16-bit PCM RIFF)
// ---------------------------------------------------------------------------

namespace {

void PushU16(std::vector<uint8_t>& data, uint16_t v) {
    data.push_back(static_cast<uint8_t>(v & 0xFF));
    data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void PushU32(std::vector<uint8_t>& data, uint32_t v) {
    data.push_back(static_cast<uint8_t>(v & 0xFF));
    data.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    data.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    data.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

void PushFourCC(std::vector<uint8_t>& data, const char* s) {
    for (int i = 0; i < 4; ++i) data.push_back(static_cast<uint8_t>(s[i]));
}

uint16_t ReadU16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t ReadU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace

bool WriteWavFile(const std::string& path, const std::vector<float>& samples,
                  int sampleRate, int channels) {
    if (path.empty() || samples.empty() || sampleRate <= 0 || channels <= 0 ||
        channels > 2) {
        return false;
    }
    const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    std::vector<uint8_t> data;
    data.reserve(44 + dataBytes);
    PushFourCC(data, "RIFF");
    PushU32(data, 36 + dataBytes);
    PushFourCC(data, "WAVE");
    PushFourCC(data, "fmt ");
    PushU32(data, 16);                 // PCM fmt chunk size
    PushU16(data, 1);                 // audio format = PCM
    PushU16(data, static_cast<uint16_t>(channels));
    PushU32(data, static_cast<uint32_t>(sampleRate));
    PushU32(data, static_cast<uint32_t>(sampleRate * channels * 2)); // byte rate
    PushU16(data, static_cast<uint16_t>(channels * 2));               // block align
    PushU16(data, 16);                 // bits per sample
    PushFourCC(data, "data");
    PushU32(data, dataBytes);
    for (float v : samples) {
        v = ClampRange(v, -1.0f, 1.0f);
        int32_t s = static_cast<int32_t>(std::lround(v * 32767.0f));
        s = std::max(-32768, std::min(32767, s));
        PushU16(data, static_cast<uint16_t>(s));
    }
    return fs::WriteBinaryFile(path, data);
}

bool ReadWavFile(const std::string& path, std::vector<float>& outSamples,
                 int& outSampleRate, int& outChannels) {
    outSamples.clear();
    outSampleRate = 0;
    outChannels = 0;

    std::vector<uint8_t> bytes;
    if (!fs::ReadBinaryFile(path, bytes) || bytes.size() < 44) return false;
    if (std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        return false;
    }

    bool foundFmt = false;
    bool foundData = false;
    uint16_t audioFormat = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    const uint8_t* dataPtr = nullptr;
    uint32_t dataSize = 0;

    size_t pos = 12;
    while (pos + 8 <= bytes.size()) {
        const uint8_t* chunk = bytes.data() + pos;
        const uint32_t chunkSize = ReadU32(chunk + 4);
        const size_t body = pos + 8;
        if (body + chunkSize > bytes.size()) break;
        if (std::memcmp(chunk, "fmt ", 4) == 0 && chunkSize >= 16) {
            audioFormat = ReadU16(chunk + 8);
            channels = ReadU16(chunk + 10);
            sampleRate = ReadU32(chunk + 12);
            bitsPerSample = ReadU16(chunk + 22);
            foundFmt = true;
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            dataPtr = bytes.data() + body;
            dataSize = chunkSize;
            foundData = true;
        }
        pos = body + chunkSize + (chunkSize & 1u); // chunks word-aligned
    }

    if (!foundFmt || !foundData || audioFormat != 1 || bitsPerSample != 16 ||
        channels == 0 || sampleRate == 0 || dataSize == 0) {
        return false;
    }
    const size_t frameCount = dataSize / (static_cast<size_t>(channels) * 2);
    outSamples.resize(frameCount * channels);
    for (size_t i = 0; i < outSamples.size(); ++i) {
        const int16_t s = static_cast<int16_t>(ReadU16(dataPtr + i * 2));
        outSamples[i] = static_cast<float>(s) / 32768.0f;
    }
    outSampleRate = static_cast<int>(sampleRate);
    outChannels = static_cast<int>(channels);
    return true;
}

// ---------------------------------------------------------------------------
// AudioSystem preview
// ---------------------------------------------------------------------------

uint64_t PreviewPatch(const SynthPatch& patch, const std::string& cacheName, bool loop,
                      float volume, int sampleRate) {
    std::vector<float> samples = RenderPatch(patch, sampleRate);
    if (samples.empty()) return 0;
    AudioData data("preview:" + cacheName);
    data.channels = 1;
    data.sampleRate = sampleRate;
    data.samples = std::move(samples);
    return AudioSystem::Get().PlayShared("preview:" + cacheName, data, loop, volume);
}

uint64_t PreviewPattern(const SequencerPattern& pattern,
                        const std::vector<SynthPatch>& patches, const std::string& cacheName,
                        bool loop, float volume, int sampleRate) {
    std::vector<float> samples = RenderPattern(pattern, patches, sampleRate);
    if (samples.empty()) return 0;
    AudioData data("preview:" + cacheName);
    data.channels = 1;
    data.sampleRate = sampleRate;
    data.samples = std::move(samples);
    return AudioSystem::Get().PlayShared("preview:" + cacheName, data, loop, volume);
}

void StopPreview(uint64_t handle) {
    if (handle != 0) AudioSystem::Get().Stop(handle);
}

// ---------------------------------------------------------------------------
// Demo project
// ---------------------------------------------------------------------------

SoundProject MakeDemoProject() {
    SoundProject project;
    project.name = "laser_demo";
    project.sampleRate = 44100;
    project.bpm = 132;
    project.steps = 16;

    SynthPatch laser;
    laser.waveform = Waveform::Square;
    laser.freqHz = 880.0f;
    laser.freqEndHz = 180.0f;
    laser.freqExponential = true;
    laser.durationSec = 0.16f;
    laser.volume = 0.75f;
    laser.attack = 0.002f;
    laser.decay = 0.04f;
    laser.sustain = 0.25f;
    laser.release = 0.07f;
    laser.duty = 0.5f;
    laser.noiseMix = 0.12f;
    project.patches.push_back(laser);

    SynthPatch bass;
    bass.waveform = Waveform::Saw;
    bass.freqHz = 110.0f;
    bass.freqEndHz = 0.0f;
    bass.durationSec = 0.22f;
    bass.volume = 0.7f;
    bass.attack = 0.004f;
    bass.decay = 0.06f;
    bass.sustain = 0.55f;
    bass.release = 0.09f;
    bass.duty = 0.5f;
    project.patches.push_back(bass);

    PatternChannel lead;
    lead.name = "lead";
    lead.patchIndex = 0;
    lead.steps.assign(16, PatternStep{});
    const int leadSteps[4] = {0, 4, 8, 12};
    const int leadNotes[4] = {0, 7, 12, 7};
    for (int i = 0; i < 4; ++i) {
        lead.steps[leadSteps[i]].enabled = true;
        lead.steps[leadSteps[i]].semitone = leadNotes[i];
        lead.steps[leadSteps[i]].velocity = 1.0f;
    }
    project.pattern.channels.push_back(lead);

    PatternChannel bassCh;
    bassCh.name = "bass";
    bassCh.patchIndex = 1;
    bassCh.steps.assign(16, PatternStep{});
    bassCh.steps[0].enabled = true;
    bassCh.steps[0].semitone = 0;
    bassCh.steps[8].enabled = true;
    bassCh.steps[8].semitone = -12;
    project.pattern.channels.push_back(bassCh);

    project.pattern.bpm = project.bpm;
    project.pattern.steps = project.steps;
    return project;
}

} // namespace ge::sfx
