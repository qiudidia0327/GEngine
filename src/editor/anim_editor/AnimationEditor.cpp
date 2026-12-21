#include "editor/anim_editor/AnimationEditor.h"

#include "animation/AnimationClip.h"
#include "components/AnimatorComponent.h"
#include "components/SpriteComponent.h"
#include "editor/i18n/I18n.h"
#include "editor/shell/EditorContext.h"
#include "editor/shell/EditorShell.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "editor/undo/UndoStack.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

#include "imgui.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace ge::editor {

using namespace ge::editor::theme;
using ui::ColorU32;
using json = nlohmann::json;

// GodotTheme 颜色访问器是结构体静态方法（不能 using 到命名空间作用域），
// 这里提供同名内联包装，供本文件裸调用。
inline ImVec4 AccentColor() { return GodotTheme::AccentColor(); }
inline ImVec4 AccentActive() { return GodotTheme::AccentActive(); }
inline ImVec4 TextColor() { return GodotTheme::TextColor(); }
inline ImVec4 TextDimColor() { return GodotTheme::TextDimColor(); }
inline ImVec4 BorderColor() { return GodotTheme::BorderColor(); }
inline ImVec4 ErrorColor() { return GodotTheme::ErrorColor(); }
inline ImVec4 SelectionColor() { return GodotTheme::SelectionColor(); }
inline ImVec4 SeparatorColor() { return GodotTheme::SeparatorColor(); }
inline ImVec4 PanelColor() { return GodotTheme::PanelColor(); }
inline ImVec4 PanelHeaderColor() { return GodotTheme::PanelHeaderColor(); }
inline ImVec4 PanelAltColor() { return GodotTheme::PanelAltColor(); }
inline ImVec4 AccentTextColor() { return GodotTheme::AccentTextColor(); }

namespace {

// 与 SheetWorkspace 相同的自适应换行策略：剩余宽度足够才同行，否则换行，避免窄坞溢出。
bool SameLineIfRoom(float needed, float spacing = 8.0f) {
    const float rightX = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    const float freeW = rightX - ImGui::GetItemRectMax().x - spacing;
    if (freeW >= needed) {
        ImGui::SameLine(0.0f, spacing);
        return true;
    }
    return false;
}

// 本编辑器统一按钮：按文案宽度自动计算尺寸（ui::IconTextButton 传 0 宽度会占满整行）。
bool AnimButton(const char* id, ui::Icon icon, const char* label, const ImVec2& /*sizeIn*/,
                bool active = false, bool primary = false, bool danger = false,
                const char* tooltip = nullptr) {
    const float textW = label != nullptr ? ImGui::CalcTextSize(label).x : 0.0f;
    const ImVec2 size(textW + 46.0f, 0.0f); // 图标 + 间距 + 左右内边距
    return ui::IconTextButton(id, icon, label, size, active, primary, danger, tooltip);
}

std::string RelativeToProject(const std::string& absPath) {
    const std::string root = paths::ProjectRoot();
    if (!root.empty()) {
        std::string rel = fs::Relative(absPath, root);
        if (!rel.empty() && rel[0] != '/') return rel;
    }
    return absPath;
}

Node* FindFirstSpriteNode(Node* node) {
    if (node == nullptr) return nullptr;
    if (node->GetComponent<SpriteComponent>() != nullptr) return node;
    for (const auto& child : node->Children()) {
        if (Node* found = FindFirstSpriteNode(child.get())) return found;
    }
    return nullptr;
}

float NiceTickStep(float duration) {
    if (duration <= 0.0f) return 0.1f;
    const float raw = duration / 10.0f;
    const float pow10 = std::pow(10.0f, std::floor(std::log10(raw)));
    const float norm = raw / pow10;
    float mult = 1.0f;
    if (norm >= 5.0f) mult = 5.0f;
    else if (norm >= 2.0f) mult = 2.0f;
    return mult * pow10;
}

class AnimationEditorWorkspace;

// 文档级撤销命令：保存整份 clip JSON 快照，Execute/Undo 分别恢复 after/before。
class AnimDocCommand : public ICommand {
public:
    AnimDocCommand(AnimationEditorWorkspace* editor, std::string name, json before, json after)
        : m_editor(editor), m_name(std::move(name)), m_before(std::move(before)),
          m_after(std::move(after)) {}
    void Execute() override;
    void Undo() override;
    std::string Name() const override { return m_name; }

private:
    AnimationEditorWorkspace* m_editor;
    std::string m_name;
    json m_before;
    json m_after;
};

class AnimationEditorWorkspace {
public:
    AnimationEditorWorkspace() = default;

    void Draw(EditorContext& ctx) {
        if (!m_initialized) Initialize(ctx);
        m_ctx = &ctx;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
        ImGui::BeginChild("anim_root", ImVec2(0.0f, 0.0f), false);

        DrawToolbar(ctx);
        ImGui::Separator();

        const float leftW = 300.0f;
        ImGui::BeginChild("anim_left", ImVec2(leftW, 0.0f), true);
        DrawLeftPanel(ctx);
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 8.0f);
        ImGui::BeginChild("anim_right", ImVec2(0.0f, 0.0f), true);
        ImGui::BeginChild("anim_timeline", ImVec2(0.0f, 300.0f), true);
        DrawTimeline(ctx);
        ImGui::EndChild();
        ImGui::Separator();
        DrawInspector(ctx);
        ImGui::EndChild();

        ImGui::EndChild();
        ImGui::PopStyleVar();
    }

    // ---- 文档操作 ----
    void Initialize(EditorContext& ctx) {
        m_initialized = true;
        m_ctx = &ctx;
        RefreshFileList();

        const char* envOpen = std::getenv("GE_EDITOR_OPEN_ANIM");
        if (envOpen != nullptr && envOpen[0] != '\0' && fs::IsRegularFile(envOpen)) {
            if (LoadFile(envOpen)) {
                m_status = tr("anim.status_loaded") + ": " + envOpen;
                return;
            }
        }

        // 无启动文件：自动新建演示 clip，保证截图/空状态有内容。
        m_doc = AnimationClip::CreateDemo();
        m_filePath.clear();
        m_dirty = false;
        m_previewTime = 0.3f;
        m_previewPlaying = false;
        std::snprintf(m_nameBuf, sizeof(m_nameBuf), "%s", m_doc.name.c_str());
        if (!m_doc.tracks.empty()) {
            m_selTrack = 0;
            if (!m_doc.tracks[0].keys.empty()) m_selKey = 0;
        }

        Node* target = ctx.selectedNode;
        if (target == nullptr && ctx.sceneModule != nullptr) {
            target = FindFirstSpriteNode(ctx.sceneModule->GetScene().Root());
        }
        if (target != nullptr) {
            AnimatorComponent::ApplyClipToNode(target, m_doc, m_previewTime);
        }
        m_status = tr("anim.status_demo");
    }

    void NewClip(const std::string& name) {
        m_doc = AnimationClip();
        m_doc.name = name.empty() ? "NewAnimation" : name;
        m_filePath.clear();
        m_dirty = false;
        m_selTrack = -1;
        m_selKey = -1;
        m_previewTime = 0.0f;
        m_previewPlaying = false;
        std::snprintf(m_nameBuf, sizeof(m_nameBuf), "%s", m_doc.name.c_str());
        m_error.clear();
        m_status = tr("anim.status_new");
    }

    bool LoadFile(const std::string& path) {
        AnimationClip clip;
        if (!clip.LoadFromFile(path)) {
            m_error = tr("anim.status_load_failed") + ": " + path;
            return false;
        }
        m_doc = std::move(clip);
        m_filePath = path;
        m_dirty = false;
        m_selTrack = -1;
        m_selKey = -1;
        m_previewTime = 0.0f;
        m_previewPlaying = false;
        std::snprintf(m_nameBuf, sizeof(m_nameBuf), "%s", m_doc.name.c_str());
        m_error.clear();
        m_status = tr("anim.status_loaded") + ": " + fs::FileName(path);
        RefreshFileList();
        return true;
    }

    bool Save(bool saveAs) {
        std::string targetPath = m_filePath;
        if (saveAs || targetPath.empty()) {
            std::string wanted = m_pathBuf;
            if (wanted.empty()) {
                wanted = fs::JoinPath(paths::ProjectRoot(),
                                      "assets/animations/" + m_doc.name + ".geanim");
            } else if (!fs::IsRegularFile(wanted)) {
                wanted = fs::JoinPath(paths::ProjectRoot(), wanted);
            }
            if (fs::Extension(wanted) != ".geanim") wanted += ".geanim";
            targetPath = wanted;
        }
        m_doc.name = m_nameBuf;
        if (!m_doc.SaveToFile(targetPath)) {
            m_error = tr("anim.status_save_failed") + ": " + targetPath;
            return false;
        }
        m_filePath = targetPath;
        m_dirty = false;
        m_error.clear();
        m_status = tr("anim.status_saved") + ": " + fs::FileName(targetPath);
        RefreshFileList();
        return true;
    }

    void RefreshFileList() {
        m_projectFiles.clear();
        const std::string root = fs::JoinPath(paths::ProjectRoot(), "assets");
        if (fs::IsDirectory(root)) {
            m_projectFiles = fs::ListDirectory(root, true, ".geanim");
        }
    }

    void RestoreJson(const json& j) {
        AnimationClip restored;
        if (restored.FromJson(j)) {
            m_doc = std::move(restored);
            m_selTrack = std::min(m_selTrack, static_cast<int>(m_doc.tracks.size()) - 1);
            if (m_selTrack < 0) m_selKey = -1;
            m_dirty = true;
            std::snprintf(m_nameBuf, sizeof(m_nameBuf), "%s", m_doc.name.c_str());
        }
    }

    void CommitMutation(EditorContext& ctx, const std::string& desc,
                        const std::function<void()>& mutate) {
        const json before = m_doc.ToJson();
        mutate();
        const json after = m_doc.ToJson();
        m_dirty = true;
        ctx.undo.PushExecuted(std::make_unique<AnimDocCommand>(this, desc, before, after));
    }

private:
    AnimationClip m_doc;
    std::string m_filePath;
    std::vector<std::string> m_projectFiles;
    bool m_initialized = false;
    bool m_dirty = false;
    EditorContext* m_ctx = nullptr;

    // 预览播放
    bool m_previewPlaying = false;
    float m_previewTime = 0.0f;
    float m_previewSpeed = 1.0f;

    // 选择
    int m_selTrack = -1;
    int m_selKey = -1;
    int m_addChannel = 0;

    // 时间轴拖拽
    bool m_draggingPlayhead = false;
    int m_dragKeyTrack = -1;
    int m_dragKeyIndex = -1;

    // 文本缓冲
    char m_nameBuf[128] = "";
    char m_pathBuf[512] = "";
    char m_newNameBuf[128] = "NewAnimation";

    std::string m_status;
    std::string m_error;

    // ---- 工具栏 ----
    void DrawToolbar(EditorContext& ctx) {
        if (AnimButton("anim_new", ui::Icon::Plus, tr("anim.new").c_str(),
                               ImVec2(0, 0), false, false, false, nullptr)) {
            NewClip(m_newNameBuf);
        }
        SameLineIfRoom(100);
        if (AnimButton("anim_open", ui::Icon::Folder, tr("anim.open").c_str(),
                               ImVec2(0, 0), false, false, false, nullptr)) {
            if (m_pathBuf[0] != '\0') LoadFile(m_pathBuf);
        }
        SameLineIfRoom(100);
        if (AnimButton("anim_save", ui::Icon::Save, tr("anim.save").c_str(),
                               ImVec2(0, 0), false, true, false, nullptr)) {
            Save(false);
        }
        SameLineIfRoom(100);
        if (AnimButton("anim_saveas", ui::Icon::Save, tr("anim.save_as").c_str(),
                               ImVec2(0, 0), false, false, false, nullptr)) {
            Save(true);
        }
        SameLineIfRoom(220);

        ImGui::SetNextItemWidth(150.0f);
        if (ImGui::InputText("##anim_name", m_nameBuf, sizeof(m_nameBuf))) {
            m_doc.name = m_nameBuf;
            m_dirty = true;
        }
        SameLineIfRoom(150);
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::DragFloat("##anim_duration", &m_doc.duration, 0.05f, 0.05f, 60.0f, "%.2f s")) {
            m_doc.duration = std::max(0.05f, m_doc.duration);
            m_dirty = true;
        }
        SameLineIfRoom(70);
        ImGui::Checkbox(tr("anim.loop").c_str(), &m_doc.loop);
        SameLineIfRoom(90);
        ImGui::SetNextItemWidth(70.0f);
        if (ImGui::DragInt("##anim_fps", &m_doc.fps, 1.0f, 1, 120)) m_dirty = true;
        SameLineIfRoom(120);

        if (m_previewPlaying) {
            if (AnimButton("anim_pause", ui::Icon::Pause, tr("anim.pause").c_str(),
                                   ImVec2(0, 0), true, false, false, nullptr)) {
                m_previewPlaying = false;
            }
        } else {
            if (AnimButton("anim_play", ui::Icon::Play, tr("anim.play").c_str(),
                                   ImVec2(0, 0), false, true, false, nullptr)) {
                if (m_previewTime >= m_doc.duration - 1e-4f) m_previewTime = 0.0f;
                m_previewPlaying = true;
            }
        }
        SameLineIfRoom(100);
        if (AnimButton("anim_stop", ui::Icon::Stop, tr("anim.stop").c_str(),
                               ImVec2(0, 0), false, false, false, nullptr)) {
            m_previewPlaying = false;
            m_previewTime = 0.0f;
            ApplyPreview(ctx);
        }
        SameLineIfRoom(180);
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderFloat("##anim_preview_time", &m_previewTime, 0.0f,
                           std::max(0.01f, m_doc.duration), "%.2f");

        if (m_previewPlaying) {
            m_previewTime += ImGui::GetIO().DeltaTime * m_previewSpeed;
            if (m_doc.loop) {
                m_previewTime = WrapAnimationTime(m_previewTime, m_doc.duration, true);
            } else if (m_previewTime >= m_doc.duration) {
                m_previewTime = m_doc.duration;
                m_previewPlaying = false;
            }
            ApplyPreview(ctx);
        }

        // 状态/错误行
        if (!m_error.empty()) {
            ImGui::TextColored(ErrorColor(), "%s", m_error.c_str());
        } else if (!m_status.empty()) {
            ImGui::TextColored(TextDimColor(), "%s%s", m_status.c_str(), m_dirty ? " *" : "");
        }
    }

    // ---- 左侧：轨道 + 工程文件 ----
    void DrawLeftPanel(EditorContext& ctx) {
        ImGui::TextColored(AccentTextColor(), "%s", tr("anim.tracks").c_str());
        ImGui::Separator();

        static const AnimChannel kChannels[] = {AnimChannel::Position, AnimChannel::Rotation,
                                                 AnimChannel::Scale, AnimChannel::Color,
                                                 AnimChannel::SpriteFrame};
        const char* channelLabels[] = {tr("anim.track_position").c_str(),
                                       tr("anim.track_rotation").c_str(),
                                       tr("anim.track_scale").c_str(),
                                       tr("anim.track_color").c_str(),
                                       tr("anim.track_sprite").c_str()};
        ImGui::SetNextItemWidth(150.0f);
        ImGui::Combo("##anim_add_channel", &m_addChannel, channelLabels, 5);
        SameLineIfRoom(70);
        if (AnimButton("anim_add_track", ui::Icon::Plus, tr("anim.add_track").c_str(),
                               ImVec2(0, 0), false, true, false, nullptr)) {
            AddTrack(ctx, kChannels[m_addChannel]);
        }

        ImGui::BeginChild("anim_track_list", ImVec2(0.0f, 250.0f), true);
        if (m_doc.tracks.empty()) {
            ImGui::TextWrapped("%s", tr("anim.no_tracks").c_str());
        }
        for (int i = 0; i < static_cast<int>(m_doc.tracks.size()); ++i) {
            const AnimTrack& track = m_doc.tracks[i];
            const std::string label =
                std::string(AnimChannelName(track.channelId)) + "  (" +
                (track.target.empty() ? tr("anim.track_target_self") : track.target) + ")  " +
                std::to_string(track.keys.size()) + " keys";
            const std::string selectId = label + "##track_" + std::to_string(i);
            if (ImGui::Selectable(selectId.c_str(), m_selTrack == i)) {
                m_selTrack = i;
                m_selKey = -1;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", label.c_str());
        }
        ImGui::EndChild();

        ImGui::TextColored(AccentTextColor(), "%s", tr("anim.files").c_str());
        ImGui::Separator();
        ImGui::SetNextItemWidth(180.0f);
        ImGui::InputTextWithHint("##anim_open_path", tr("anim.open_path").c_str(), m_pathBuf,
                                 sizeof(m_pathBuf));
        SameLineIfRoom(60);
        if (AnimButton("anim_open_path_btn", ui::Icon::Folder, tr("anim.open").c_str(),
                               ImVec2(0, 0), false, false, false, nullptr)) {
            if (m_pathBuf[0] != '\0') LoadFile(m_pathBuf);
        }
        if (AnimButton("anim_refresh_files", ui::Icon::Refresh, tr("anim.refresh").c_str(),
                               ImVec2(0, 0), false, false, false, nullptr)) {
            RefreshFileList();
        }

        ImGui::BeginChild("anim_file_list", ImVec2(0.0f, 0.0f), true);
        if (m_projectFiles.empty()) {
            ImGui::TextWrapped("%s", tr("anim.files_hint").c_str());
        }
        for (const std::string& file : m_projectFiles) {
            const std::string name = fs::FileName(file);
            if (ImGui::Selectable(("##file_" + file).c_str(), m_filePath == file)) {
                LoadFile(file);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", file.c_str());
        }
        ImGui::EndChild();

        ImGui::Separator();
        const std::string nodeName = ctx.selectedNode != nullptr ? ctx.selectedNode->Name()
                                                                 : tr("anim.no_selection");
        ImGui::TextWrapped("%s: %s", tr("anim.selected_node").c_str(), nodeName.c_str());
        if (AnimButton("anim_attach", ui::Icon::Check, tr("anim.attach").c_str(),
                               ImVec2(0, 0), false, true, false, tr("anim.attach_hint").c_str())) {
            AttachToSelectedNode(ctx);
        }
    }

    void AddTrack(EditorContext& ctx, AnimChannel channel) {
        if (ctx.selectedNode == nullptr) {
            m_error = tr("anim.error_no_node");
            return;
        }
        if (m_doc.FindTrack("", channel) != nullptr) {
            for (int i = 0; i < static_cast<int>(m_doc.tracks.size()); ++i) {
                if (m_doc.tracks[i].channelId == channel && m_doc.tracks[i].target.empty()) {
                    m_selTrack = i;
                    break;
                }
            }
            return;
        }
        CommitMutation(ctx, tr("anim.track_added"), [&]() {
            m_doc.GetOrCreateTrack("", channel);
            m_doc.SortKeys();
        });
        for (int i = 0; i < static_cast<int>(m_doc.tracks.size()); ++i) {
            if (m_doc.tracks[i].channelId == channel && m_doc.tracks[i].target.empty()) {
                m_selTrack = i;
                break;
            }
        }
        m_selKey = -1;
    }

    void AttachToSelectedNode(EditorContext& ctx) {
        Node* node = ctx.selectedNode;
        if (node == nullptr) {
            m_error = tr("anim.attach_need_node");
            return;
        }
        if (m_filePath.empty() || !fs::IsRegularFile(m_filePath)) {
            if (!Save(false)) return; // 先保存到 assets/animations/<name>.geanim
        }
        AnimatorComponent* animator = node->GetComponent<AnimatorComponent>();
        if (animator == nullptr) {
            animator = node->AddComponent(std::make_unique<AnimatorComponent>());
        }
        const std::string relPath = RelativeToProject(m_filePath);
        animator->clipPath = relPath;
        animator->AddClipPath(m_filePath);
        animator->defaultClip = m_doc.name;
        animator->autoPlay = true;
        animator->loop = m_doc.loop;
        animator->speed = m_previewSpeed;
        animator->Play(m_doc.name);
        m_status = tr("anim.attach_done") + ": " + node->Name();
        m_error.clear();
    }

    void ApplyPreview(EditorContext& ctx) {
        if (ctx.selectedNode == nullptr) return;
        AnimatorComponent::ApplyClipToNode(ctx.selectedNode, m_doc, m_previewTime);
    }

    // ---- 时间轴 ----
    struct KeyHit {
        ImVec2 center;
        int track;
        int key;
    };

    void DrawTimeline(EditorContext& ctx) {
        (void)ctx;
        const float rulerH = 24.0f;
        const float rowH = 28.0f;
        const float labelW = 150.0f;
        const float pad = 6.0f;

        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float plotW = std::max(80.0f, avail.x - labelW - pad * 2.0f);
        const float rowsH = rowH * static_cast<float>(m_doc.tracks.size());
        const float totalH = std::max(rulerH + rowsH + 12.0f, avail.y);

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(avail.x, totalH));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 plotOrigin(origin.x + labelW + pad, origin.y + rulerH);
        const float plotH = rowsH;
        const float duration = std::max(0.01f, m_doc.duration);

        auto timeToX = [&](float t) {
            return plotOrigin.x + std::min(1.0f, std::max(0.0f, t / duration)) * plotW;
        };
        auto xToTime = [&](float x) {
            return std::min(1.0f, std::max(0.0f, (x - plotOrigin.x) / plotW)) * duration;
        };

        // 背景与标尺
        dl->AddRectFilled(origin, ImVec2(origin.x + avail.x, origin.y + totalH),
                          ColorU32(PanelAltColor()), 4.0f);
        dl->AddRectFilled(ImVec2(origin.x, origin.y),
                          ImVec2(origin.x + avail.x, origin.y + rulerH), ColorU32(PanelHeaderColor()));
        const float step = NiceTickStep(duration);
        for (float t = 0.0f; t <= duration + 1e-4f; t += step) {
            const float x = timeToX(t);
            dl->AddLine(ImVec2(x, origin.y + rulerH), ImVec2(x, origin.y + totalH - 4.0f),
                        ColorU32(SeparatorColor()), 1.0f);
            char label[32];
            std::snprintf(label, sizeof(label), "%.2f", t);
            dl->AddText(ImVec2(x + 3.0f, origin.y + 5.0f), ColorU32(TextDimColor()), label);
        }

        std::vector<KeyHit> keyHits;
        for (int i = 0; i < static_cast<int>(m_doc.tracks.size()); ++i) {
            const AnimTrack& track = m_doc.tracks[i];
            const float rowY = plotOrigin.y + i * rowH;
            // 标签列
            const bool selected = (m_selTrack == i);
            dl->AddRectFilled(ImVec2(origin.x + 2.0f, rowY + 1.0f),
                              ImVec2(origin.x + labelW - 2.0f, rowY + rowH - 1.0f),
                              ColorU32(selected ? SelectionColor() : PanelColor()), 3.0f);
            const std::string label =
                std::string(AnimChannelName(track.channelId)) + " · " +
                (track.target.empty() ? tr("anim.track_target_self") : track.target);
            // 标签列裁剪，避免长目标名溢出到时间轴绘图区。
            dl->PushClipRect(ImVec2(origin.x + 3.0f, rowY + 1.0f),
                             ImVec2(origin.x + labelW - 3.0f, rowY + rowH - 1.0f), true);
            dl->AddText(ImVec2(origin.x + 8.0f, rowY + 7.0f),
                        ColorU32(selected ? AccentTextColor() : TextColor()), label.c_str());
            dl->PopClipRect();
            // 行背景
            if (i % 2 == 1) {
                dl->AddRectFilled(ImVec2(plotOrigin.x, rowY),
                                  ImVec2(plotOrigin.x + plotW, rowY + rowH),
                                  ColorU32(PanelColor(), 0.55f));
            }
            dl->AddLine(ImVec2(plotOrigin.x, rowY + rowH),
                        ImVec2(plotOrigin.x + plotW, rowY + rowH), ColorU32(SeparatorColor()));

            for (int k = 0; k < static_cast<int>(track.keys.size()); ++k) {
                const AnimKey& key = track.keys[k];
                const ImVec2 center(timeToX(key.time), rowY + rowH * 0.5f);
                const bool keySelected = (m_selTrack == i && m_selKey == k);
                dl->AddCircleFilled(center, 6.5f, ColorU32(keySelected ? AccentActive() : AccentColor()));
                dl->AddCircle(center, 6.5f, ColorU32(keySelected ? TextColor() : BorderColor()), 0, 1.5f);
                keyHits.push_back({center, i, k});
            }
        }

        if (m_doc.tracks.empty()) {
            dl->AddText(ImVec2(plotOrigin.x + 10.0f, plotOrigin.y + 10.0f),
                        ColorU32(TextDimColor()), tr("anim.timeline_hint").c_str());
        }

        // 播放头
        const float playX = timeToX(m_previewTime);
        dl->AddLine(ImVec2(playX, origin.y + rulerH), ImVec2(playX, origin.y + totalH - 4.0f),
                    ColorU32(ErrorColor()), 1.5f);
        dl->AddTriangleFilled(ImVec2(playX - 5.0f, origin.y + 2.0f),
                              ImVec2(playX + 5.0f, origin.y + 2.0f),
                              ImVec2(playX, origin.y + 10.0f), ColorU32(ErrorColor()));

        // ---- 交互 ----
        ImGuiIO& io = ImGui::GetIO();
        const bool hovered = ImGui::IsWindowHovered();
        const bool inPlot = io.MousePos.x >= plotOrigin.x && io.MousePos.x <= plotOrigin.x + plotW &&
                            io.MousePos.y >= plotOrigin.y &&
                            io.MousePos.y <= plotOrigin.y + plotH;
        const bool inRuler = io.MousePos.x >= plotOrigin.x &&
                            io.MousePos.x <= plotOrigin.x + plotW &&
                            io.MousePos.y >= origin.y && io.MousePos.y <= origin.y + rulerH;
        const bool inLabel = io.MousePos.x >= origin.x && io.MousePos.x <= origin.x + labelW &&
                             io.MousePos.y >= plotOrigin.y &&
                             io.MousePos.y <= plotOrigin.y + plotH;

        if (ImGui::IsMouseClicked(0) && hovered) {
            bool hitKey = false;
            for (const KeyHit& hit : keyHits) {
                const float dx = io.MousePos.x - hit.center.x;
                const float dy = io.MousePos.y - hit.center.y;
                if (dx * dx + dy * dy <= 100.0f) {
                    m_selTrack = hit.track;
                    m_selKey = hit.key;
                    m_dragKeyTrack = hit.track;
                    m_dragKeyIndex = hit.key;
                    m_draggingPlayhead = false;
                    hitKey = true;
                    break;
                }
            }
            if (!hitKey) {
                if (inLabel) {
                    const int row = static_cast<int>((io.MousePos.y - plotOrigin.y) / rowH);
                    if (row >= 0 && row < static_cast<int>(m_doc.tracks.size())) {
                        m_selTrack = row;
                        m_selKey = -1;
                    }
                } else if (inPlot || inRuler) {
                    m_draggingPlayhead = true;
                    m_previewTime = xToTime(io.MousePos.x);
                    ApplyPreview(*m_ctx);
                }
            }
        }
        if (m_dragKeyTrack >= 0 && ImGui::IsMouseDown(0)) {
            if (m_dragKeyTrack < static_cast<int>(m_doc.tracks.size()) &&
                m_dragKeyIndex < static_cast<int>(m_doc.tracks[m_dragKeyTrack].keys.size())) {
                AnimKey& key = m_doc.tracks[m_dragKeyTrack].keys[m_dragKeyIndex];
                key.time = xToTime(io.MousePos.x);
                m_dirty = true;
            }
        }
        if (m_draggingPlayhead && ImGui::IsMouseDown(0)) {
            m_previewTime = xToTime(io.MousePos.x);
            ApplyPreview(*m_ctx);
        }
        if (ImGui::IsMouseReleased(0)) {
            m_draggingPlayhead = false;
            m_dragKeyTrack = -1;
            m_dragKeyIndex = -1;
        }
    }

    // ---- 右下：选中关键帧 / 片段设置 ----
    void DrawInspector(EditorContext& ctx) {
        ImGui::BeginChild("anim_inspector", ImVec2(0.0f, 0.0f), false);

        // 片段全局设置
        ImGui::TextColored(AccentTextColor(), "%s", tr("anim.clip_settings").c_str());
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::InputText("##anim_clip_name", m_nameBuf, sizeof(m_nameBuf))) {
            m_doc.name = m_nameBuf;
            m_dirty = true;
        }
        SameLineIfRoom(120);
        ImGui::SetNextItemWidth(100.0f);
        if (ImGui::DragFloat("##anim_clip_dur", &m_doc.duration, 0.05f, 0.05f, 60.0f, "%.2f s")) {
            m_doc.duration = std::max(0.05f, m_doc.duration);
            m_dirty = true;
        }
        SameLineIfRoom(90);
        ImGui::Checkbox(tr("anim.loop").c_str(), &m_doc.loop);
        SameLineIfRoom(90);
        ImGui::SetNextItemWidth(80.0f);
        if (ImGui::DragInt("##anim_clip_fps", &m_doc.fps, 1.0f, 1, 120)) m_dirty = true;
        SameLineIfRoom(120);
        ImGui::SetNextItemWidth(100.0f);
        if (ImGui::DragFloat("##anim_preview_speed", &m_previewSpeed, 0.05f, 0.05f, 4.0f, "%.2fx")) {
            m_previewSpeed = std::max(0.05f, m_previewSpeed);
        }

        ImGui::Separator();

        if (m_selTrack < 0 || m_selTrack >= static_cast<int>(m_doc.tracks.size())) {
            ImGui::TextWrapped("%s", tr("anim.select_track_hint").c_str());
            ImGui::EndChild();
            return;
        }

        AnimTrack& track = m_doc.tracks[m_selTrack];
        ImGui::Text("%s: %s  (%s: %d)", tr("anim.tracks").c_str(),
                    AnimChannelName(track.channelId), tr("anim.track_keys").c_str(),
                    static_cast<int>(track.keys.size()));

        if (AnimButton("anim_add_key", ui::Icon::Plus, tr("anim.add_key").c_str(),
                               ImVec2(0, 0), false, true, false, nullptr)) {
            AddKeyAtPlayhead(ctx);
        }
        SameLineIfRoom(120);
        if (AnimButton("anim_del_track", ui::Icon::Trash, tr("anim.delete_track").c_str(),
                               ImVec2(0, 0), false, false, true, nullptr)) {
            CommitMutation(ctx, tr("anim.delete_track"), [&]() {
                m_doc.tracks.erase(m_doc.tracks.begin() + m_selTrack);
                m_selTrack = -1;
                m_selKey = -1;
            });
        }

        if (m_selKey < 0 || m_selKey >= static_cast<int>(track.keys.size())) {
            ImGui::TextWrapped("%s", tr("anim.select_key_hint").c_str());
            ImGui::EndChild();
            return;
        }

        AnimKey& key = track.keys[m_selKey];
        ImGui::Separator();
        ImGui::TextColored(AccentTextColor(), "%s", tr("anim.key_value").c_str());

        ImGui::SetNextItemWidth(140.0f);
        if (ImGui::DragFloat("##anim_key_time", &key.time, 0.01f, 0.0f, m_doc.duration, "%.3f s")) {
            key.time = std::min(std::max(key.time, 0.0f), m_doc.duration);
            m_dirty = true;
        }

        if (track.channelId == AnimChannel::Color) {
            float rgba[4] = {key.value.x, key.value.y, key.value.z, key.value.w};
            if (ImGui::ColorEdit4("##anim_key_color", rgba)) {
                key.value = Vec4{rgba[0], rgba[1], rgba[2], rgba[3]};
                m_dirty = true;
            }
        } else if (track.channelId == AnimChannel::SpriteFrame) {
            char texBuf[512];
            std::snprintf(texBuf, sizeof(texBuf), "%s", key.texture.c_str());
            ImGui::SetNextItemWidth(320.0f);
            if (ImGui::InputTextWithHint("##anim_key_tex", tr("anim.texture_path").c_str(), texBuf,
                                          sizeof(texBuf))) {
                key.texture = texBuf;
                m_dirty = true;
            }
            float frame = key.value.x;
            ImGui::SetNextItemWidth(120.0f);
            if (ImGui::DragFloat("##anim_key_frame", &frame, 1.0f, 0.0f, 100000.0f, "%.0f")) {
                key.value.x = frame;
                m_dirty = true;
            }
            ImGui::TextWrapped("%s", tr("anim.frame_index").c_str());
        } else {
            float xyz[3] = {key.value.x, key.value.y, key.value.z};
            if (ImGui::DragFloat3("##anim_key_vec3", xyz, 0.05f)) {
                key.value = Vec4{xyz[0], xyz[1], xyz[2], key.value.w};
                m_dirty = true;
            }
        }

        // 缓动下拉
        static const AnimEasing kEasings[] = {AnimEasing::Linear, AnimEasing::Step,
                                              AnimEasing::EaseIn, AnimEasing::EaseOut,
                                              AnimEasing::EaseInOut, AnimEasing::BackOut,
                                              AnimEasing::BounceOut, AnimEasing::ElasticOut};
        const char* easeKeys[] = {"anim.ease.linear", "anim.ease.step", "anim.ease.easein",
                                  "anim.ease.easeout", "anim.ease.easeinout", "anim.ease.backout",
                                  "anim.ease.bounceout", "anim.ease.elasticout"};
        int easeIdx = 0;
        for (int i = 0; i < 8; ++i) {
            if (kEasings[i] == key.easing) easeIdx = i;
        }
        std::vector<const char*> easeLabels;
        easeLabels.reserve(8);
        for (const char* k : easeKeys) easeLabels.push_back(tr(k).c_str());
        ImGui::SetNextItemWidth(180.0f);
        if (ImGui::Combo("##anim_key_easing", &easeIdx, easeLabels.data(), 8)) {
            key.easing = kEasings[easeIdx];
            m_dirty = true;
        }

        if (AnimButton("anim_del_key", ui::Icon::Trash, tr("anim.delete_key").c_str(),
                               ImVec2(0, 0), false, false, true, nullptr)) {
            const int trackIdx = m_selTrack;
            const int keyIdx = m_selKey;
            CommitMutation(ctx, tr("anim.delete_key"), [&, trackIdx, keyIdx]() {
                m_doc.tracks[trackIdx].keys.erase(m_doc.tracks[trackIdx].keys.begin() + keyIdx);
                m_selKey = -1;
            });
        }

        ImGui::EndChild();
    }

    void AddKeyAtPlayhead(EditorContext& ctx) {
        if (m_selTrack < 0 || m_selTrack >= static_cast<int>(m_doc.tracks.size())) return;
        AnimTrack& track = m_doc.tracks[m_selTrack];
        AnimKey key;
        key.time = m_previewTime;
        key.easing = AnimEasing::Linear;

        Node* node = ctx.selectedNode;
        if (node != nullptr) {
            switch (track.channelId) {
                case AnimChannel::Position: {
                    const Vec3 p = node->Position();
                    key.value = Vec4{p.x, p.y, p.z, 0.0f};
                    break;
                }
                case AnimChannel::Rotation: {
                    const Vec3 r = node->RotationEuler();
                    key.value = Vec4{r.x, r.y, r.z, 0.0f};
                    break;
                }
                case AnimChannel::Scale: {
                    const Vec3 s = node->Scale();
                    key.value = Vec4{s.x, s.y, s.z, 0.0f};
                    break;
                }
                case AnimChannel::Color: {
                    if (SpriteComponent* sp = node->GetComponent<SpriteComponent>()) {
                        key.value = sp->color;
                    }
                    break;
                }
                case AnimChannel::SpriteFrame: {
                    if (SpriteComponent* sp = node->GetComponent<SpriteComponent>()) {
                        key.texture = sp->texturePath;
                        key.value.x = 0.0f;
                    }
                    break;
                }
            }
        } else if (!track.keys.empty()) {
            key.value = track.keys.back().value;
            key.texture = track.keys.back().texture;
        }

        CommitMutation(ctx, tr("anim.add_key"), [&]() {
            track.keys.push_back(key);
            std::sort(track.keys.begin(), track.keys.end(),
                      [](const AnimKey& a, const AnimKey& b) { return a.time < b.time; });
        });
        for (int k = 0; k < static_cast<int>(track.keys.size()); ++k) {
            if (std::abs(track.keys[k].time - key.time) < 1e-5f) {
                m_selKey = k;
                break;
            }
        }
    }
};

void AnimDocCommand::Execute() { m_editor->RestoreJson(m_after); }
void AnimDocCommand::Undo() { m_editor->RestoreJson(m_before); }

} // namespace

void RegisterAnimationWorkspace(EditorShell& shell) {
    EditorContext& ctx = shell.Context();
    static AnimationEditorWorkspace s_editor;

    ctx.workspaceContent[static_cast<int>(Workspace::Animation)] = [](EditorContext& c) {
        s_editor.Draw(c);
    };

    shell.AddSaveHandler([](EditorContext& c, bool saveAs) -> bool {
        if (c.workspace != Workspace::Animation) return false;
        s_editor.Save(saveAs);
        return true;
    });

    // 接入撤销/重做：动画工作区优先处理，其它工作区保留原有 handler。
    auto previousUndoHandler = ctx.undoHandler;
    ctx.undoHandler = [&ctx, previousUndoHandler](bool redo) -> bool {
        if (ctx.workspace == Workspace::Animation) {
            return redo ? ctx.undo.Redo() : ctx.undo.Undo();
        }
        return previousUndoHandler ? previousUndoHandler(redo) : false;
    };
}

} // namespace ge::editor
