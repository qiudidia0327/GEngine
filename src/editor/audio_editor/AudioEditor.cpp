#include "editor/audio_editor/AudioEditor.h"

#include "audio/SoundSynth.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/shell/EditorShell.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Time.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace ge::editor {

using namespace ge::editor::theme;

namespace {

constexpr int kGridRows = 12; // semitone rows 0..11 above the channel base pitch

const char* kNoteNames[kGridRows] = {"C", "C#", "D", "D#", "E", "F",
                                      "F#", "G", "G#", "A", "A#", "B"};

// Continues on the same row only when the remaining width can hold `needed` pixels.
bool SameLineIfRoom(float needed, float spacing = 8.0f) {
    const float rightX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const float freeW = rightX - ImGui::GetItemRectMax().x - spacing;
    if (freeW >= needed) {
        ImGui::SameLine(0.0f, spacing);
        return true;
    }
    return false;
}

std::string NoteName(int midi) {
    int n = midi % 12;
    if (n < 0) n += 12;
    const int octave = midi / 12 - 1;
    return std::string(kNoteNames[n]) + std::to_string(octave);
}

class AudioLabEditor {
public:
    void Draw(EditorContext& ctx) {
        EnsureInitialized(ctx);
        if (m_waveDirty) RebuildWave();
        UpdatePlayHighlight();

        // Space = preview / stop (ignore while typing in a text field).
        if (ImGui::IsKeyPressed(ImGuiKey_Space) && !ImGui::GetIO().WantTextInput) {
            TogglePlay();
        }

        ImGui::PushStyleColor(ImGuiCol_ChildBg, GodotTheme::BaseColor());
        ImGui::BeginChild("##sfx_bg", ImVec2(0.0f, 0.0f), false);
        ImGui::PopStyleColor();

        DrawTopBar(ctx);
        ImGui::Separator();

        const float hintH = 28.0f;
        const float availY = std::max(220.0f, ImGui::GetContentRegionAvail().y - hintH);
        DrawParams(availY);
        ImGui::SameLine();
        DrawRightColumn(availY);

        ImGui::Separator();
        ImGui::TextDisabled("%s", tr("sfx.hint_shortcuts").c_str());

        ImGui::EndChild();

        DrawOpenPopup(ctx);
        DrawSaveAsPopup(ctx);
    }

    void SaveProject(EditorContext& ctx, bool saveAs) {
        if (saveAs || m_filePath.empty()) {
            const std::string def =
                fs::JoinPath(paths::ProjectRoot(), "assets/sfx/" + m_project.name + ".gesfx");
            std::snprintf(m_savePath, sizeof(m_savePath), "%s", def.c_str());
            m_showSaveAs = true;
            return;
        }
        DoSave(ctx, m_filePath);
    }

private:
    // ---- lifecycle ---------------------------------------------------------

    void EnsureInitialized(EditorContext& ctx) {
        if (m_initialized) return;
        m_initialized = true;

        if (const char* envPath = std::getenv("GE_EDITOR_OPEN_SFX");
            envPath != nullptr && envPath[0] != '\0') {
            if (OpenProject(envPath)) {
                ctx.statusMessage = tr("sfx.open_ok") + ": " + envPath;
                return;
            }
            m_error = tr("sfx.open_fail") + ": " + std::string(envPath);
        }
        // First open: demo project so the workspace always has visible content.
        m_project = sfx::MakeDemoProject();
        m_patchIndex = 0;
        m_channelIndex = 0;
        m_waveDirty = true;
        m_listDirty = true;
    }

    void NewProject() {
        StopPlay();
        m_project = sfx::SoundProject{};
        m_project.name = "untitled";
        m_project.bpm = 120;
        m_project.steps = 16;
        sfx::SynthPatch patch;
        m_project.patches.push_back(patch);
        sfx::PatternChannel channel;
        channel.name = "lead";
        channel.patchIndex = 0;
        channel.steps.assign(16, sfx::PatternStep{});
        m_project.pattern.channels.push_back(channel);
        m_project.pattern.bpm = 120;
        m_project.pattern.steps = 16;
        m_filePath.clear();
        m_dirty = false;
        m_patchIndex = 0;
        m_channelIndex = 0;
        m_selectedStep = -1;
        m_waveDirty = true;
        m_error.clear();
        m_status = tr("sfx.status_new");
    }

    bool OpenProject(const std::string& path) {
        if (path.empty() || !fs::IsRegularFile(path)) return false;
        if (!m_project.LoadFromFile(path)) return false;
        StopPlay();
        m_filePath = path;
        m_dirty = false;
        m_patchIndex = 0;
        m_channelIndex = 0;
        m_selectedStep = -1;
        m_waveDirty = true;
        m_error.clear();
        m_listDirty = true;
        return true;
    }

    void DoSave(EditorContext& ctx, const std::string& path) {
        if (path.empty()) {
            m_error = tr("sfx.save_fail");
            return;
        }
        if (m_project.SaveToFile(path)) {
            m_filePath = path;
            m_dirty = false;
            m_error.clear();
            m_listDirty = true;
            m_status = tr("sfx.save_ok") + ": " + path;
            ctx.statusMessage = m_status;
        } else {
            m_error = tr("sfx.save_fail") + ": " + path;
            ctx.statusMessage = m_error;
        }
    }

    void RefreshProjectList() {
        m_projectFiles.clear();
        const std::string dir = fs::JoinPath(paths::ProjectRoot(), "assets/sfx");
        if (fs::IsDirectory(dir)) {
            m_projectFiles = fs::ListDirectory(dir, true, ".gesfx");
        }
        m_listDirty = false;
    }

    void RebuildWave() {
        m_wave.clear();
        if (m_patchIndex >= 0 && m_patchIndex < static_cast<int>(m_project.patches.size())) {
            m_wave = sfx::RenderPatch(m_project.patches[static_cast<size_t>(m_patchIndex)],
                                      m_project.sampleRate);
        }
        m_waveDirty = false;
    }

    bool PatternHasNotes() const {
        for (const sfx::PatternChannel& ch : m_project.pattern.channels) {
            for (const sfx::PatternStep& step : ch.steps) {
                if (step.enabled) return true;
            }
        }
        return false;
    }

    void ExportWav(EditorContext& ctx) {
        const std::string name = m_project.name.empty() ? "sound" : m_project.name;
        const std::string wavPath =
            fs::JoinPath(paths::ProjectRoot(), "assets/sounds/" + name + ".wav");
        fs::CreateParentDirectories(wavPath);

        std::vector<float> samples;
        if (PatternHasNotes()) {
            samples = sfx::RenderPattern(m_project.pattern, m_project.patches,
                                         m_project.sampleRate);
        } else if (m_patchIndex >= 0 &&
                   m_patchIndex < static_cast<int>(m_project.patches.size())) {
            samples = sfx::RenderPatch(m_project.patches[static_cast<size_t>(m_patchIndex)],
                                       m_project.sampleRate);
        }
        if (samples.empty() ||
            !sfx::WriteWavFile(wavPath, samples, m_project.sampleRate, 1)) {
            m_error = tr("sfx.export_fail");
            ctx.statusMessage = m_error;
            return;
        }
        m_error.clear();
        m_status = tr("sfx.export_ok") + ": " + wavPath + "  (" + tr("sfx.export_hint") + ")";
        ctx.statusMessage = m_status;
    }

    // ---- playback ---------------------------------------------------------

    void TogglePlay() {
        if (m_playing) {
            StopPlay();
            return;
        }
        m_previewHandle = 0;
        if (PatternHasNotes()) {
            m_previewHandle = sfx::PreviewPattern(m_project.pattern, m_project.patches,
                                                  "lab_pattern", false, 0.9f,
                                                  m_project.sampleRate);
        } else if (m_patchIndex >= 0 &&
                   m_patchIndex < static_cast<int>(m_project.patches.size())) {
            m_previewHandle = sfx::PreviewPatch(
                m_project.patches[static_cast<size_t>(m_patchIndex)], "lab_patch", false, 0.9f,
                m_project.sampleRate);
        }
        if (m_previewHandle != 0) {
            m_playing = true;
            m_playStart = Time::NowSeconds();
            m_playStep = 0;
        } else {
            m_error = tr("sfx.preview_fail");
        }
    }

    void StopPlay() {
        sfx::StopPreview(m_previewHandle);
        m_previewHandle = 0;
        m_playing = false;
        m_playStep = -1;
    }

    void UpdatePlayHighlight() {
        if (!m_playing) return;
        const double elapsed = Time::NowSeconds() - m_playStart;
        const double stepDur = 60.0 / static_cast<double>(m_project.bpm) / 4.0;
        const int totalSteps = std::max(1, m_project.steps);
        if (elapsed > totalSteps * stepDur + 0.35) {
            StopPlay();
            return;
        }
        m_playStep = static_cast<int>(elapsed / stepDur) % totalSteps;
    }

    // ---- top bar ----------------------------------------------------------

    void DrawTopBar(EditorContext& ctx) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", tr("sfx.title").c_str());
        ImGui::SameLine();

        char nameBuf[128];
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", m_project.name.c_str());
        ImGui::SetNextItemWidth(190.0f);
        if (ImGui::InputText("##sfx_name", nameBuf, sizeof(nameBuf))) {
            m_project.name = nameBuf;
            m_dirty = true;
        }
        if (m_dirty) {
            ImGui::SameLine();
            ImGui::TextColored(GodotTheme::WarnColor(), "*");
        }

        if (SameLineIfRoom(92.0f)) {
            if (ui::IconTextButton("sfx_new", ui::Icon::File, tr("sfx.new").c_str(),
                                   ImVec2(84.0f, 0.0f))) {
                NewProject();
            }
        }
        if (SameLineIfRoom(92.0f)) {
            if (ui::IconTextButton("sfx_open", ui::Icon::FolderOpen, tr("sfx.open").c_str(),
                                   ImVec2(84.0f, 0.0f))) {
                m_showOpen = true;
                m_listDirty = true;
            }
        }
        if (SameLineIfRoom(92.0f)) {
            if (ui::IconTextButton("sfx_save", ui::Icon::Save, tr("sfx.save").c_str(),
                                   ImVec2(84.0f, 0.0f), false, true)) {
                SaveProject(ctx, false);
            }
        }
        if (SameLineIfRoom(104.0f)) {
            if (ui::IconTextButton("sfx_saveas", ui::Icon::Save, tr("sfx.save_as").c_str(),
                                   ImVec2(96.0f, 0.0f))) {
                SaveProject(ctx, true);
            }
        }
        if (SameLineIfRoom(118.0f)) {
            if (ui::IconTextButton("sfx_export", ui::Icon::Audio, tr("sfx.export_wav").c_str(),
                                   ImVec2(110.0f, 0.0f), false, true)) {
                ExportWav(ctx);
            }
        }

        if (!m_error.empty()) {
            ImGui::TextColored(GodotTheme::ErrorColor(), "%s", m_error.c_str());
        } else if (!m_status.empty()) {
            ImGui::TextDisabled("%s", m_status.c_str());
        }
    }

    // ---- left parameter column -------------------------------------------

    void ParamSlider(const char* label, float* value, float minV, float maxV, const char* fmt,
                     float speed = 0.1f) {
        ImGui::SetNextItemWidth(236.0f);
        if (ImGui::SliderFloat(label, value, minV, maxV, fmt, speed)) {
            m_dirty = true;
            m_waveDirty = true;
        }
    }

    void DrawParams(float availY) {
        ImGui::BeginChild("##sfx_params", ImVec2(352.0f, availY), ImGuiChildFlags_Borders);

        if (m_project.patches.empty()) {
            ImGui::TextWrapped("%s", tr("sfx.empty").c_str());
            ImGui::EndChild();
            return;
        }

        // Patch selector.
        std::vector<std::string> patchLabels;
        patchLabels.reserve(m_project.patches.size());
        for (size_t i = 0; i < m_project.patches.size(); ++i) {
            patchLabels.push_back(tr("sfx.patch") + " " + std::to_string(i + 1));
        }
        std::vector<const char*> patchPtrs;
        patchPtrs.reserve(patchLabels.size());
        for (const std::string& label : patchLabels) patchPtrs.push_back(label.c_str());

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(GodotTheme::AccentTextColor(), "%s", tr("sfx.patch").c_str());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(170.0f);
        if (ImGui::Combo("##sfx_patch", &m_patchIndex, patchPtrs.data(),
                         static_cast<int>(patchPtrs.size()))) {
            m_waveDirty = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("+") && m_project.patches.size() < 8) {
            sfx::SynthPatch copy = m_project.patches[static_cast<size_t>(m_patchIndex)];
            m_project.patches.push_back(copy);
            m_patchIndex = static_cast<int>(m_project.patches.size()) - 1;
            m_waveDirty = true;
            m_dirty = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("-") && m_project.patches.size() > 1) {
            m_project.patches.erase(m_project.patches.begin() + m_patchIndex);
            m_patchIndex = std::min(m_patchIndex, static_cast<int>(m_project.patches.size()) - 1);
            for (sfx::PatternChannel& ch : m_project.pattern.channels) {
                ch.patchIndex = std::min(ch.patchIndex,
                                         static_cast<int>(m_project.patches.size()) - 1);
            }
            m_waveDirty = true;
            m_dirty = true;
        }

        sfx::SynthPatch& p = m_project.patches[static_cast<size_t>(m_patchIndex)];

        // Waveform.
        const char* waveLabels[7] = {
            tr("sfx.wave_sine").c_str(), tr("sfx.wave_square").c_str(),
            tr("sfx.wave_saw").c_str(), tr("sfx.wave_triangle").c_str(),
            tr("sfx.wave_pulse").c_str(), tr("sfx.wave_noise_white").c_str(),
            tr("sfx.wave_noise_pink").c_str()};
        int waveIdx = static_cast<int>(p.waveform);
        ImGui::SetNextItemWidth(236.0f);
        if (ImGui::Combo(tr("sfx.waveform").c_str(), &waveIdx, waveLabels, 7)) {
            p.waveform = static_cast<sfx::Waveform>(waveIdx);
            m_dirty = true;
            m_waveDirty = true;
        }

        const bool tonal = p.waveform != sfx::Waveform::NoiseWhite &&
                           p.waveform != sfx::Waveform::NoisePink;
        if (tonal) {
            ParamSlider(tr("sfx.freq").c_str(), &p.freqHz, 20.0f, 4000.0f, "%.1f Hz", 1.0f);
            ParamSlider(tr("sfx.freq_end").c_str(), &p.freqEndHz, 0.0f, 4000.0f, "%.1f Hz",
                        1.0f);
            if (p.freqEndHz > 0.0f) {
                const char* sweepLabels[2] = {tr("sfx.sweep_linear").c_str(),
                                              tr("sfx.sweep_exp").c_str()};
                int sweepIdx = p.freqExponential ? 1 : 0;
                ImGui::SetNextItemWidth(236.0f);
                if (ImGui::Combo(tr("sfx.sweep_mode").c_str(), &sweepIdx, sweepLabels, 2)) {
                    p.freqExponential = (sweepIdx == 1);
                    m_dirty = true;
                    m_waveDirty = true;
                }
            }
            ParamSlider(tr("sfx.vibrato_rate").c_str(), &p.vibratoRate, 0.0f, 20.0f, "%.2f Hz",
                        0.05f);
            ParamSlider(tr("sfx.vibrato_depth").c_str(), &p.vibratoDepth, 0.0f, 20.0f,
                        "%.2f Hz", 0.05f);
            ParamSlider(tr("sfx.noise_mix").c_str(), &p.noiseMix, 0.0f, 1.0f, "%.2f");
        }
        if (p.waveform == sfx::Waveform::Pulse) {
            ParamSlider(tr("sfx.duty").c_str(), &p.duty, 0.05f, 0.95f, "%.2f");
        }

        ParamSlider(tr("sfx.duration").c_str(), &p.durationSec, 0.02f, 3.0f, "%.3f s", 0.01f);
        ParamSlider(tr("sfx.volume").c_str(), &p.volume, 0.0f, 1.0f, "%.2f");

        ImGui::Separator();
        ImGui::TextColored(GodotTheme::AccentTextColor(), "%s", tr("sfx.adsr").c_str());
        ParamSlider(tr("sfx.attack").c_str(), &p.attack, 0.0f, 1.0f, "%.3f s", 0.005f);
        ParamSlider(tr("sfx.decay").c_str(), &p.decay, 0.0f, 1.0f, "%.3f s", 0.005f);
        ParamSlider(tr("sfx.sustain").c_str(), &p.sustain, 0.0f, 1.0f, "%.2f");
        ParamSlider(tr("sfx.release").c_str(), &p.release, 0.0f, 2.0f, "%.3f s", 0.01f);

        ImGui::EndChild();
    }

    // ---- right column: waveform + sequencer -------------------------------

    void DrawRightColumn(float availY) {
        ImGui::BeginChild("##sfx_right", ImVec2(0.0f, availY), false);

        DrawWaveform();
        ImGui::Spacing();
        DrawSequencer();

        ImGui::EndChild();
    }

    void DrawWaveform() {
        ImGui::BeginChild("##sfx_wave", ImVec2(0.0f, 196.0f), ImGuiChildFlags_Borders);

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(GodotTheme::AccentTextColor(), "%s", tr("sfx.waveform_preview").c_str());
        ImGui::SameLine();
        if (m_playing) {
            if (ImGui::SmallButton(tr("sfx.stop").c_str())) StopPlay();
        } else {
            if (ImGui::SmallButton(tr("sfx.preview").c_str())) TogglePlay();
        }
        ImGui::SameLine();
        if (m_patchIndex >= 0 && m_patchIndex < static_cast<int>(m_project.patches.size())) {
            const sfx::SynthPatch& p = m_project.patches[static_cast<size_t>(m_patchIndex)];
            ImGui::TextDisabled("%.3f s · %d Hz", p.durationSec + p.release, m_project.sampleRate);
        }

        const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        const ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        ImGui::Dummy(canvasSize);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y),
                          ui::ColorU32(GodotTheme::PanelAltColor()));
        const float midY = canvasPos.y + canvasSize.y * 0.5f;
        dl->AddLine(ImVec2(canvasPos.x, midY), ImVec2(canvasPos.x + canvasSize.x, midY),
                    ui::ColorU32(GodotTheme::SeparatorColor()));

        if (!m_wave.empty() && canvasSize.x > 20.0f) {
            // Min/max peak envelope per pixel column (dense waveforms stay readable).
            const int n = static_cast<int>(m_wave.size());
            const int cols = static_cast<int>(canvasSize.x);
            const ImU32 waveColor = ui::ColorU32(GodotTheme::AccentColor());
            for (int x = 0; x < cols; ++x) {
                int i0 = static_cast<int>(static_cast<long long>(x) * n / cols);
                int i1 = std::max(i0 + 1,
                                  static_cast<int>(static_cast<long long>(x + 1) * n / cols));
                i0 = std::min(i0, n - 1);
                i1 = std::min(i1, n);
                float mn = 1.0f;
                float mx = -1.0f;
                for (int i = i0; i < i1; ++i) {
                    const float v = m_wave[static_cast<size_t>(i)];
                    mn = std::min(mn, v);
                    mx = std::max(mx, v);
                }
                const float yTop = midY - mx * canvasSize.y * 0.42f;
                const float yBot = midY - mn * canvasSize.y * 0.42f;
                dl->AddLine(ImVec2(canvasPos.x + static_cast<float>(x), yTop),
                            ImVec2(canvasPos.x + static_cast<float>(x), yBot), waveColor, 1.0f);
            }
        } else {
            const char* hint = tr("sfx.wave_empty").c_str();
            const ImVec2 textSize = ImGui::CalcTextSize(hint);
            dl->AddText(ImVec2(canvasPos.x + (canvasSize.x - textSize.x) * 0.5f,
                               canvasPos.y + (canvasSize.y - textSize.y) * 0.5f),
                        ui::ColorU32(GodotTheme::TextDimColor()), hint);
        }
        ImGui::EndChild();
    }

    void SetStepCount(int count) {
        m_project.steps = count;
        m_project.pattern.steps = count;
        for (sfx::PatternChannel& ch : m_project.pattern.channels) {
            if (static_cast<int>(ch.steps.size()) < count) {
                ch.steps.resize(count);
            } else if (static_cast<int>(ch.steps.size()) > count) {
                ch.steps.resize(count);
            }
        }
        m_dirty = true;
    }

    void DrawSequencer() {
        ImGui::BeginChild("##sfx_seq", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders,
                         ImGuiWindowFlags_HorizontalScrollbar);

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(GodotTheme::AccentTextColor(), "%s", tr("sfx.sequencer").c_str());
        ImGui::SameLine();

        ImGui::SetNextItemWidth(128.0f);
        if (ImGui::SliderInt("##sfx_bpm", &m_project.bpm, 60, 240, "%d BPM")) {
            m_project.pattern.bpm = m_project.bpm;
            m_dirty = true;
        }
        ImGui::SameLine();
        int stepsIdx = m_project.steps == 32 ? 1 : 0;
        const char* stepsItems = "16\0" "32\0";
        ImGui::SetNextItemWidth(70.0f);
        if (ImGui::Combo("##sfx_steps", &stepsIdx, stepsItems)) {
            SetStepCount(stepsIdx == 1 ? 32 : 16);
        }

        // Channel selector.
        if (m_project.pattern.channels.empty()) {
            ImGui::TextWrapped("%s", tr("sfx.empty").c_str());
            ImGui::EndChild();
            return;
        }
        m_channelIndex = std::clamp(m_channelIndex, 0,
                                    static_cast<int>(m_project.pattern.channels.size()) - 1);
        std::vector<std::string> chLabels;
        for (const sfx::PatternChannel& ch : m_project.pattern.channels) chLabels.push_back(ch.name);
        std::vector<const char*> chPtrs;
        for (const std::string& label : chLabels) chPtrs.push_back(label.c_str());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.0f);
        if (ImGui::Combo("##sfx_channel", &m_channelIndex, chPtrs.data(),
                         static_cast<int>(chPtrs.size()))) {
            m_selectedStep = -1;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("+") && m_project.pattern.channels.size() < 8) {
            sfx::PatternChannel nc;
            nc.name = "ch" + std::to_string(m_project.pattern.channels.size() + 1);
            nc.patchIndex = m_patchIndex;
            nc.steps.assign(m_project.steps, sfx::PatternStep{});
            m_project.pattern.channels.push_back(nc);
            m_channelIndex = static_cast<int>(m_project.pattern.channels.size()) - 1;
            m_dirty = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("-") && m_project.pattern.channels.size() > 1) {
            m_project.pattern.channels.erase(m_project.pattern.channels.begin() + m_channelIndex);
            m_channelIndex = std::min(m_channelIndex,
                                      static_cast<int>(m_project.pattern.channels.size()) - 1);
            m_selectedStep = -1;
            m_dirty = true;
        }
        ImGui::SameLine();
        if (m_playing) {
            if (ImGui::SmallButton(tr("sfx.stop").c_str())) StopPlay();
        } else {
            if (ImGui::SmallButton(tr("sfx.play").c_str())) TogglePlay();
        }

        sfx::PatternChannel& channel =
            m_project.pattern.channels[static_cast<size_t>(m_channelIndex)];
        if (channel.patchIndex < 0 ||
            channel.patchIndex >= static_cast<int>(m_project.patches.size())) {
            channel.patchIndex = 0;
        }
        const sfx::SynthPatch& basePatch =
            m_project.patches[static_cast<size_t>(channel.patchIndex)];
        const int baseMidi =
            static_cast<int>(std::lround(69.0 + 12.0 * std::log2(basePatch.freqHz / 440.0)));

        ImGui::Spacing();

        // Step header.
        const float labelW = 44.0f;
        const float availW = ImGui::GetContentRegionAvail().x;
        const float cellW =
            std::max(15.0f, std::min(28.0f, (availW - labelW - 12.0f) / m_project.steps));
        const float cellH = 20.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        ImGui::TextDisabled("%-4s", "");
        for (int col = 0; col < m_project.steps; ++col) {
            ImGui::SameLine(0.0f, 2.0f);
            ImGui::TextDisabled("%d", col + 1);
        }

        for (int row = 0; row < kGridRows; ++row) {
            ImGui::PushID(row);
            ImGui::TextColored(GodotTheme::TextDimColor(), "%-4s",
                               NoteName(baseMidi + row).c_str());
            for (int col = 0; col < m_project.steps; ++col) {
                ImGui::SameLine(0.0f, 2.0f);
                ImGui::PushID(col);
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const ImVec2 p1 = ImVec2(p0.x + cellW, p0.y + cellH);
                ImGui::InvisibleButton("##cell", ImVec2(cellW, cellH));
                const bool hovered = ImGui::IsItemHovered();
                const bool enabled = col < static_cast<int>(channel.steps.size()) &&
                                     channel.steps[static_cast<size_t>(col)].enabled;
                ImU32 fill = enabled
                                 ? ui::ColorU32(GodotTheme::AccentColor())
                                 : ui::ColorU32(hovered ? GodotTheme::HoverColor()
                                                        : GodotTheme::PanelAltColor());
                dl->AddRectFilled(p0, p1, fill, 3.0f);
                if (m_playStep == col) {
                    dl->AddRect(p0, p1, ui::ColorU32(GodotTheme::AccentTextColor()), 0.0f, 3.0f,
                                2.0f);
                }
                if (ImGui::IsItemClicked()) {
                    if (col < static_cast<int>(channel.steps.size())) {
                        channel.steps[static_cast<size_t>(col)].enabled = !enabled;
                        channel.steps[static_cast<size_t>(col)].semitone = row;
                        if (enabled) channel.steps[static_cast<size_t>(col)].velocity = 1.0f;
                        m_selectedStep = col;
                        m_dirty = true;
                    }
                }
                if (ImGui::IsItemClicked(1)) m_selectedStep = col;
                ImGui::PopID();
            }
            ImGui::PopID();
        }

        ImGui::Spacing();
        if (m_selectedStep >= 0 && m_selectedStep < static_cast<int>(channel.steps.size())) {
            float velocity = channel.steps[static_cast<size_t>(m_selectedStep)].velocity;
            ImGui::SetNextItemWidth(180.0f);
            if (ImGui::SliderFloat(tr("sfx.step_velocity").c_str(), &velocity, 0.0f, 1.0f,
                                   "%.2f")) {
                channel.steps[static_cast<size_t>(m_selectedStep)].velocity = velocity;
                m_dirty = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", tr("sfx.step_hint").c_str());
        } else {
            ImGui::TextDisabled("%s", tr("sfx.grid_hint").c_str());
        }

        ImGui::EndChild();
    }

    // ---- popups -----------------------------------------------------------

    void DrawOpenPopup(EditorContext& ctx) {
        const std::string openTitle = tr("sfx.open");
        if (m_showOpen) {
            ImGui::OpenPopup(openTitle.c_str());
            m_showOpen = false;
        }
        if (!ImGui::BeginPopupModal(openTitle.c_str(), nullptr,
                                     ImGuiWindowFlags_AlwaysAutoResize)) {
            return;
        }
        if (m_listDirty) RefreshProjectList();

        ImGui::TextDisabled("%s", tr("sfx.open_list_hint").c_str());
        ImGui::BeginChild("##sfx_filelist", ImVec2(440.0f, 220.0f), ImGuiChildFlags_Borders);
        if (m_projectFiles.empty()) {
            ImGui::TextWrapped("%s", tr("sfx.no_projects").c_str());
        }
        for (const std::string& file : m_projectFiles) {
            if (ImGui::Selectable(fs::FileName(file).c_str())) {
                if (OpenProject(file)) {
                    ctx.statusMessage = tr("sfx.open_ok") + ": " + file;
                    ImGui::CloseCurrentPopup();
                } else {
                    m_error = tr("sfx.open_fail") + ": " + file;
                }
            }
        }
        ImGui::EndChild();

        ImGui::SetNextItemWidth(380.0f);
        ImGui::InputTextWithHint("##sfx_openpath", "assets/sfx/xxx.gesfx", m_openPath,
                                 sizeof(m_openPath));
        if (ImGui::Button(tr("sfx.open").c_str(), ImVec2(120.0f, 0.0f))) {
            if (OpenProject(m_openPath)) {
                ctx.statusMessage = tr("sfx.open_ok") + ": " + m_openPath;
                ImGui::CloseCurrentPopup();
            } else {
                m_error = tr("sfx.open_fail") + ": " + m_openPath;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("sfx.cancel").c_str(), ImVec2(120.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void DrawSaveAsPopup(EditorContext& ctx) {
        const std::string saveAsTitle = tr("sfx.save_as");
        if (m_showSaveAs) {
            ImGui::OpenPopup(saveAsTitle.c_str());
            m_showSaveAs = false;
        }
        if (!ImGui::BeginPopupModal(saveAsTitle.c_str(), nullptr,
                                     ImGuiWindowFlags_AlwaysAutoResize)) {
            return;
        }
        ImGui::TextDisabled("%s", tr("sfx.save_as_hint").c_str());
        ImGui::SetNextItemWidth(420.0f);
        ImGui::InputText("##sfx_savepath", m_savePath, sizeof(m_savePath));
        if (ImGui::Button(tr("sfx.save").c_str(), ImVec2(120.0f, 0.0f))) {
            DoSave(ctx, m_savePath);
            if (m_error.empty()) ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("sfx.cancel").c_str(), ImVec2(120.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // ---- state ------------------------------------------------------------

    sfx::SoundProject m_project;
    std::string m_filePath;
    bool m_dirty = false;
    bool m_initialized = false;
    int m_patchIndex = 0;
    int m_channelIndex = 0;
    int m_selectedStep = -1;

    std::vector<float> m_wave;
    bool m_waveDirty = true;

    uint64_t m_previewHandle = 0;
    bool m_playing = false;
    double m_playStart = 0.0;
    int m_playStep = -1;

    bool m_showOpen = false;
    bool m_showSaveAs = false;
    char m_openPath[512] = "";
    char m_savePath[512] = "";
    std::vector<std::string> m_projectFiles;
    bool m_listDirty = true;

    std::string m_error;
    std::string m_status;
};

} // namespace

void RegisterAudioWorkspace(EditorShell& shell) {
    static AudioLabEditor s_editor;
    EditorContext& ctx = shell.Context();

    ctx.workspaceContent[static_cast<int>(Workspace::AudioLab)] = [](EditorContext& c) {
        s_editor.Draw(c);
    };
    shell.AddSaveHandler([](EditorContext& c, bool saveAs) -> bool {
        if (c.workspace == Workspace::AudioLab) {
            s_editor.SaveProject(c, saveAs);
            return true;
        }
        return false;
    });
}

} // namespace ge::editor
