#pragma once

// GEngine 4.0 Sound Lab - pure procedural sound synthesis (no external assets).
//
// All rendering is mono float32 in [-1, 1]. The ADSR convention used by RenderPatch:
//   * note region length = durationSec (attack + decay + sustain hold, clamped to it)
//   * release tail is appended AFTER the note region, so total output length is
//     ceil((durationSec + release) * sampleRate) samples.
//   * envelope levels: attack 0->1, decay 1->sustain, sustain = sustain level,
//     release sustain->0.

#include <cstdint>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace ge::sfx {

enum class Waveform : int {
    Sine = 0,
    Square = 1,
    Saw = 2,
    Triangle = 3,
    Pulse = 4,
    NoiseWhite = 5,
    NoisePink = 6,
};

const char* WaveformId(Waveform waveform);          // stable JSON id ("sine" ...)
Waveform ParseWaveform(const std::string& id, Waveform fallback = Waveform::Sine);
const char* WaveformDisplayName(Waveform waveform); // English fallback; editor uses tr()

// One synthesized instrument patch.
struct SynthPatch {
    Waveform waveform = Waveform::Sine;
    float freqHz = 440.0f;       // start frequency
    float freqEndHz = 0.0f;      // <= 0 means no sweep; otherwise sweep target
    bool freqExponential = true; // true = exponential sweep, false = linear
    float durationSec = 0.25f;   // note region length (attack+decay+sustain hold)
    float volume = 0.8f;          // 0..1
    float attack = 0.005f;        // seconds
    float decay = 0.05f;         // seconds
    float sustain = 0.6f;        // 0..1 level
    float release = 0.08f;       // seconds (tail after note region)
    float duty = 0.5f;            // pulse width 0..1 (Pulse waveform)
    float vibratoRate = 0.0f;    // Hz, 0 disables
    float vibratoDepth = 0.0f;   // Hz of frequency modulation
    float noiseMix = 0.0f;       // 0..1 white-noise mix over tonal waveform

    nlohmann::json ToJson() const;
    bool FromJson(const nlohmann::json& j);
};

// One sequencer step. freqHz > 0 overrides the semitone offset.
struct PatternStep {
    bool enabled = false;
    int semitone = 0;            // offset from the channel patch base frequency
    float freqHz = 0.0f;
    float velocity = 1.0f;       // 0..1

    nlohmann::json ToJson() const;
    bool FromJson(const nlohmann::json& j);
};

// A sequencer channel: one patch plus its step grid.
struct PatternChannel {
    std::string name = "lead";
    int patchIndex = 0;
    std::vector<PatternStep> steps;

    nlohmann::json ToJson() const;
    bool FromJson(const nlohmann::json& j, int stepCount);
};

struct SequencerPattern {
    int bpm = 120;
    int steps = 16;              // 16 or 32 typically
    std::vector<PatternChannel> channels;

    nlohmann::json ToJson() const;
    bool FromJson(const nlohmann::json& j);
};

// Complete .gesfx project document.
struct SoundProject {
    std::string format = "GEngine.SoundLab";
    int version = 1;
    std::string name = "untitled";
    int sampleRate = 44100;
    int bpm = 120;
    int steps = 16;
    std::vector<SynthPatch> patches;
    SequencerPattern pattern;

    nlohmann::json ToJson() const;
    bool FromJson(const nlohmann::json& j);

    bool SaveToFile(const std::string& path) const;
    bool LoadFromFile(const std::string& path);
};

// Renders one patch to mono float samples. Returns empty vector on invalid input.
std::vector<float> RenderPatch(const SynthPatch& patch, int sampleRate = 44100);

// Renders the whole pattern (all channels, step triggers, per-step ADSR).
// Length follows bpm/steps; peaks above 1.0 are scaled down to prevent clipping.
std::vector<float> RenderPattern(const SequencerPattern& pattern,
                                 const std::vector<SynthPatch>& patches,
                                 int sampleRate = 44100);

// 16-bit PCM RIFF WAV writer/reader (little-endian). channels = 1 or 2.
bool WriteWavFile(const std::string& path, const std::vector<float>& samples,
                  int sampleRate, int channels);
bool ReadWavFile(const std::string& path, std::vector<float>& outSamples,
                 int& outSampleRate, int& outChannels);

// Preview playback through AudioSystem (silent mode works headless). Returns a sound
// handle (>0) or 0 on failure. cacheName is shared-buffer key suffix.
uint64_t PreviewPatch(const SynthPatch& patch, const std::string& cacheName,
                      bool loop = false, float volume = 1.0f, int sampleRate = 44100);
uint64_t PreviewPattern(const SequencerPattern& pattern,
                        const std::vector<SynthPatch>& patches,
                        const std::string& cacheName, bool loop = false,
                        float volume = 1.0f, int sampleRate = 44100);
void StopPreview(uint64_t handle);

// Built-in demo project (laser-style lead + bass pattern) so the workspace has content
// on first open / hidden-window captures.
SoundProject MakeDemoProject();

} // namespace ge::sfx
