#include "editor/panels/Panels.h"

#include "editor/i18n/I18n.h"
#include "editor/theme/GodotTheme.h"
#include "editor/ui/Widgets.h"
#include "platform/Desktop.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "imgui.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

namespace ge::editor {

namespace {

using namespace ge::editor::theme;
using namespace ge::editor::ui;

struct FileEntry {
    std::string rel;
    std::string name;
    bool isDir = false;
    uint64_t size = 0;
    int64_t modifiedMs = 0;
    std::string ext; // lowercase, including dot
};

struct FileManagerState {
    std::string currentRel;
    std::string selectedRel;
    std::string filter;
    std::vector<std::string> history;
    std::vector<FileEntry> entries;
    std::string entriesDir;
    double lastRefresh = -1000.0;
    bool forceRefresh = true;
    std::string message;
};

float Unit() {
    const float fs = ImGui::GetFontSize();
    return fs > 1.0f ? fs / 15.0f : 1.0f;
}

std::string ToLowerCopy(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool IsHiddenName(const std::string& name, bool atRoot) {
    if (name.empty()) return true;
    if (name[0] == '.') return true;
    if (atRoot && (name == "build_agent" || name == "build" || name == "out" || name == "logs")) {
        return true;
    }
    return false;
}

std::string JoinRel(const std::string& base, const std::string& name) {
    if (base.empty()) return name;
    return base + "/" + name;
}

std::string ParentRel(const std::string& rel) {
    const size_t pos = rel.find_last_of('/');
    if (pos == std::string::npos) return std::string();
    return rel.substr(0, pos);
}

std::string FileNameOf(const std::string& rel) {
    const size_t pos = rel.find_last_of('/');
    return pos == std::string::npos ? rel : rel.substr(pos + 1);
}

void RefreshEntries(FileManagerState& st, const std::string& root) {
    st.entries.clear();
    st.entriesDir = st.currentRel;
    st.forceRefresh = false;
    st.lastRefresh = ImGui::GetTime();
    const std::string dir =
        st.currentRel.empty() ? root : fs::JoinPath(root, st.currentRel);
    if (!fs::IsDirectory(dir)) {
        st.currentRel.clear();
        return;
    }
    const bool atRoot = st.currentRel.empty();
    std::vector<FileEntry> dirs;
    for (const auto& path : fs::ListDirectories(dir, false)) {
        const std::string name = FileNameOf(fs::Normalize(path));
        if (IsHiddenName(name, atRoot)) continue;
        FileEntry e;
        e.name = name;
        e.rel = JoinRel(st.currentRel, name);
        e.isDir = true;
        e.modifiedMs = fs::ModifiedTimeMs(path);
        dirs.push_back(std::move(e));
    }
    std::vector<FileEntry> files;
    for (const auto& path : fs::ListDirectory(dir, false)) {
        const std::string name = FileNameOf(fs::Normalize(path));
        if (IsHiddenName(name, atRoot)) continue;
        FileEntry e;
        e.name = name;
        e.rel = JoinRel(st.currentRel, name);
        e.isDir = false;
        e.size = fs::FileSize(path);
        e.modifiedMs = fs::ModifiedTimeMs(path);
        e.ext = ToLowerCopy(fs::Extension(name));
        files.push_back(std::move(e));
    }
    auto byName = [](const FileEntry& a, const FileEntry& b) { return a.name < b.name; };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    st.entries.reserve(dirs.size() + files.size());
    for (auto& e : dirs) st.entries.push_back(std::move(e));
    for (auto& e : files) st.entries.push_back(std::move(e));
}

void NavigateTo(FileManagerState& st, const std::string& rel, bool pushHistory) {
    if (rel == st.currentRel) return;
    if (pushHistory) st.history.push_back(st.currentRel);
    st.currentRel = rel;
    st.selectedRel.clear();
    st.forceRefresh = true;
}

std::string FormatSize(uint64_t bytes) {
    char buf[48];
    if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

std::string FormatTime(int64_t ms) {
    if (ms <= 0) return "-";
    const std::time_t t = static_cast<std::time_t>(ms / 1000);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
    return buf;
}

std::string FitText(const std::string& text, float maxWidth) {
    if (maxWidth <= 0.0f) return std::string();
    if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth) return text;
    std::string out = text;
    const char* ellipsis = "…";
    while (!out.empty() && ImGui::CalcTextSize((out + ellipsis).c_str()).x > maxWidth) {
        out.pop_back();
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) {
            out.pop_back();
        }
    }
    return out + ellipsis;
}

Icon IconForEntry(const FileEntry& e, ImVec4& color) {
    if (e.isDir) {
        color = ImVec4(0.91f, 0.71f, 0.32f, 1.0f);
        return Icon::Folder;
    }
    if (e.ext == ".gelua") {
        color = ImVec4(0.82f, 0.68f, 0.98f, 1.0f);
        return Icon::Script;
    }
    if (e.ext == ".gescene" || e.ext == ".geprefab") {
        color = GodotTheme::AccentHover();
        return Icon::Scene;
    }
    if (e.ext == ".gebp") {
        color = ImVec4(0.68f, 0.58f, 0.95f, 1.0f);
        return Icon::Blueprint;
    }
    if (e.ext == ".geshader") {
        color = ImVec4(0.42f, 0.82f, 0.78f, 1.0f);
        return Icon::Shader;
    }
    if (e.ext == ".gemat") {
        color = ImVec4(0.92f, 0.55f, 0.72f, 1.0f);
        return Icon::Material;
    }
    if (e.ext == ".png" || e.ext == ".jpg" || e.ext == ".jpeg" || e.ext == ".bmp" ||
        e.ext == ".tga") {
        color = GodotTheme::SuccessColor();
        return Icon::Image;
    }
    if (e.ext == ".ogg" || e.ext == ".wav" || e.ext == ".mp3" || e.ext == ".flac") {
        color = ImVec4(0.95f, 0.6f, 0.45f, 1.0f);
        return Icon::Audio;
    }
    if (e.ext == ".geproj" || e.ext == ".gebuild" || e.ext == ".json" || e.ext == ".geimport") {
        color = GodotTheme::TextDimColor();
        return Icon::Settings;
    }
    if (e.ext == ".md" || e.ext == ".txt") {
        color = GodotTheme::TextDimColor();
        return Icon::File;
    }
    color = GodotTheme::TextDimColor();
    return Icon::File;
}

std::string TypeLabel(const FileEntry& e) {
    if (e.isDir) return tr("fm.type_dir");
    if (e.ext == ".gescene") return tr("fm.type_scene");
    if (e.ext == ".geprefab") return tr("fm.type_prefab");
    if (e.ext == ".gelua") return tr("fm.type_script");
    if (e.ext == ".gebp") return tr("fm.type_blueprint");
    if (e.ext == ".geshader") return tr("fm.type_shader");
    if (e.ext == ".gemat") return tr("fm.type_material");
    if (e.ext == ".png" || e.ext == ".jpg" || e.ext == ".jpeg" || e.ext == ".bmp") {
        return tr("fm.type_image");
    }
    if (e.ext == ".ogg" || e.ext == ".wav" || e.ext == ".mp3") return tr("fm.type_audio");
    if (e.ext == ".geproj" || e.ext == ".gebuild" || e.ext == ".json" || e.ext == ".geimport") {
        return tr("fm.type_config");
    }
    return tr("fm.type_file");
}

const FileEntry* FindEntry(const FileManagerState& st, const std::string& rel) {
    for (const auto& e : st.entries) {
        if (e.rel == rel) return &e;
    }
    return nullptr;
}

} // namespace

void DrawFileManagerPanel(EditorContext& ctx) {
    static FileManagerState st;
    if (!ImGui::Begin(tr("panel.file_manager").c_str())) {
        ImGui::End();
        return;
    }
    const float u = Unit();
    const float rowH = 30.0f * u;
    const float iconSize = 16.0f * u;
    const std::string root = paths::ProjectRoot();

    // ---- toolbar row ----
    const float btn = 28.0f * u;
    ImGui::BeginDisabled(st.history.empty());
    if (IconOnlyButton("fm_back", Icon::Back, ImVec2(btn, btn), false, tr("fm.back").c_str())) {
        if (!st.history.empty()) {
            const std::string target = st.history.back();
            st.history.pop_back();
            NavigateTo(st, target, false);
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(st.currentRel.empty());
    if (IconOnlyButton("fm_up", Icon::Up, ImVec2(btn, btn), false, tr("fm.up").c_str())) {
        NavigateTo(st, ParentRel(st.currentRel), true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (IconOnlyButton("fm_home", Icon::Home, ImVec2(btn, btn), false, tr("fm.home").c_str())) {
        NavigateTo(st, std::string(), true);
    }
    ImGui::SameLine();
    if (IconOnlyButton("fm_refresh", Icon::Refresh, ImVec2(btn, btn), false, tr("fm.refresh").c_str())) {
        st.forceRefresh = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();

    // ---- breadcrumb ----
    if (ImGui::SmallButton(tr("fm.root").c_str())) NavigateTo(st, std::string(), true);
    {
        std::string acc;
        size_t pos = 0;
        while (pos < st.currentRel.size()) {
            const size_t slash = st.currentRel.find('/', pos);
            const std::string part = st.currentRel.substr(
                pos, slash == std::string::npos ? std::string::npos : slash - pos);
            acc = JoinRel(acc, part);
            ImGui::SameLine();
            ImGui::TextDisabled("/");
            ImGui::SameLine();
            ImGui::PushID(static_cast<int>(pos));
            if (ImGui::SmallButton(part.c_str())) NavigateTo(st, acc, true);
            ImGui::PopID();
            if (slash == std::string::npos) break;
            pos = slash + 1;
        }
    }
    // search box on the right
    {
        const float searchW = 190.0f * u;
        const float rightEdge = ImGui::GetWindowContentRegionMax().x;
        const float currentX = ImGui::GetCursorPosX();
        if (currentX + searchW + 12.0f * u < rightEdge) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(rightEdge - searchW);
        } else {
            ImGui::SameLine();
        }
        static char filterBuf[128] = "";
        if (filterBuf[0] == '\0' && !st.filter.empty()) {
            std::snprintf(filterBuf, sizeof(filterBuf), "%s", st.filter.c_str());
        }
        ImGui::SetNextItemWidth(searchW);
        if (ImGui::InputTextWithHint("##fm_filter", tr("fm.search_hint").c_str(), filterBuf,
                                     sizeof(filterBuf))) {
            st.filter = filterBuf;
        }
    }
    ImGui::Separator();

    // Refresh entries (at most twice per second, or when forced).
    if (st.forceRefresh || st.entriesDir != st.currentRel ||
        ImGui::GetTime() - st.lastRefresh > 0.5) {
        RefreshEntries(st, root);
    }

    // ---- main area: file list + details ----
    const float detailsW = 236.0f * u;
    const float availH = ImGui::GetContentRegionAvail().y - 22.0f * u;
    const float listH = std::max(80.0f * u, availH);

    ImGui::BeginChild("##fm_list", ImVec2(ImGui::GetContentRegionAvail().x - detailsW - 8.0f * u, listH),
                      true, ImGuiWindowFlags_HorizontalScrollbar);
    {
        const float listW = ImGui::GetContentRegionAvail().x;
        const float colSize = 78.0f * u;
        const float colTime = 128.0f * u;
        const float colType = 92.0f * u;
        const float colName = std::max(120.0f * u, listW - colSize - colTime - colType - 4.0f * u);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // header
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(hp, ImVec2(hp.x + listW, hp.y + rowH), ColorU32(GodotTheme::PanelHeaderColor()),
                          4.0f * u);
        const float headerY = hp.y + (rowH - ImGui::GetFontSize()) * 0.5f;
        dl->AddText(ImVec2(hp.x + 10.0f * u, headerY), ColorU32(GodotTheme::TextDimColor()),
                    tr("fm.col_name").c_str());
        dl->AddText(ImVec2(hp.x + colName + 6.0f * u, headerY),
                    ColorU32(GodotTheme::TextDimColor()), tr("fm.col_type").c_str());
        dl->AddText(ImVec2(hp.x + colName + colType + 6.0f * u, headerY),
                    ColorU32(GodotTheme::TextDimColor()), tr("fm.col_size").c_str());
        dl->AddText(ImVec2(hp.x + colName + colType + colSize + 6.0f * u, headerY),
                    ColorU32(GodotTheme::TextDimColor()), tr("fm.col_time").c_str());
        ImGui::Dummy(ImVec2(listW, rowH));

        const std::string filterLower = ToLowerCopy(st.filter);
        int shown = 0;
        for (size_t i = 0; i < st.entries.size(); ++i) {
            const FileEntry& e = st.entries[i];
            if (!filterLower.empty() && ToLowerCopy(e.name).find(filterLower) == std::string::npos) {
                continue;
            }
            ++shown;
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const bool isSelected = (e.rel == st.selectedRel);
            const bool activated = ImGui::InvisibleButton("##fm_row", ImVec2(listW, rowH));
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) ImGui::SetTooltip("%s", e.rel.c_str());
            const ImVec2 p2(p.x + listW, p.y + rowH);
            if (isSelected) {
                dl->AddRectFilled(p, p2,
                                  ColorU32(ImVec4(GodotTheme::AccentColor().x, GodotTheme::AccentColor().y,
                                                  GodotTheme::AccentColor().z, 0.28f)),
                                  4.0f * u);
            } else if (hovered) {
                dl->AddRectFilled(p, p2, ColorU32(GodotTheme::PanelHeaderColor()), 4.0f * u);
            }
            ImVec4 iconColor;
            const Icon icon = IconForEntry(e, iconColor);
            const float cy = p.y + rowH * 0.5f;
            DrawIcon(dl, icon, ImVec2(p.x + 17.0f * u, cy), iconSize, ColorU32(iconColor));
            const float textY = cy - ImGui::GetFontSize() * 0.5f;
            const std::string nameFit = FitText(e.name, colName - 30.0f * u);
            dl->AddText(ImVec2(p.x + 30.0f * u, textY), ColorU32(GodotTheme::TextColor()),
                        nameFit.c_str());
            dl->AddText(ImVec2(p.x + colName + 6.0f * u, textY),
                        ColorU32(GodotTheme::TextDimColor()), TypeLabel(e).c_str());
            if (!e.isDir) {
                dl->AddText(ImVec2(p.x + colName + colType + 6.0f * u, textY),
                            ColorU32(GodotTheme::TextDimColor()), FormatSize(e.size).c_str());
            }
            dl->AddText(ImVec2(p.x + colName + colType + colSize + 6.0f * u, textY),
                        ColorU32(GodotTheme::TextDimColor()), FormatTime(e.modifiedMs).c_str());

            if (activated) {
                st.selectedRel = e.rel;
                if (!e.isDir) ctx.selectedAssetPath = e.rel;
            }
            if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                if (e.isDir) {
                    NavigateTo(st, e.rel, true);
                    ImGui::PopID();
                    break;
                }
                if (e.ext == ".gelua" && ctx.openScriptFile) {
                    if (ctx.openScriptFile(e.rel)) {
                        st.message = std::string(tr("fm.opened_script")) + ": " + e.rel;
                    }
                } else if (e.ext == ".gebp" && ctx.openBlueprintFile) {
                    if (ctx.openBlueprintFile(e.rel)) {
                        st.message = std::string(tr("fm.opened_blueprint")) + ": " + e.rel;
                    }
                } else {
                    st.message = std::string(tr("fm.selected_file")) + ": " + e.rel;
                }
            }
            if (ImGui::BeginPopupContextItem("##fm_ctx")) {
                if (ImGui::MenuItem(tr("fm.reveal").c_str())) {
                    platform::RevealInFileManager(fs::JoinPath(root, e.rel));
                }
                if (ImGui::MenuItem(tr("fm.copy_path").c_str())) {
                    ImGui::SetClipboardText(e.rel.c_str());
                    st.message = tr("fm.copied");
                }
                if (!e.isDir && e.ext == ".gelua" && ctx.openScriptFile) {
                    if (ImGui::MenuItem(tr("fm.open_script").c_str())) {
                        ctx.openScriptFile(e.rel);
                    }
                }
                if (!e.isDir && e.ext == ".gebp" && ctx.openBlueprintFile) {
                    if (ImGui::MenuItem(tr("fm.open_blueprint").c_str())) {
                        ctx.openBlueprintFile(e.rel);
                    }
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        if (shown == 0) {
            ImGui::Dummy(ImVec2(1.0f, 8.0f * u));
            ImGui::TextDisabled("%s", st.entries.empty() ? tr("fm.empty").c_str()
                                                         : tr("fm.no_match").c_str());
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##fm_details", ImVec2(detailsW, listH), true);
    {
        const FileEntry* sel = FindEntry(st, st.selectedRel);
        if (sel == nullptr) {
            ImGui::TextDisabled("%s", tr("fm.no_selection").c_str());
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextWrapped("%s", tr("fm.open_hint").c_str());
        } else {
            ImVec4 iconColor;
            const Icon icon = IconForEntry(*sel, iconColor);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float box = 44.0f * u;
            dl->AddRectFilled(p, ImVec2(p.x + box, p.y + box),
                              ColorU32(ImVec4(GodotTheme::PanelHeaderColor().x,
                                              GodotTheme::PanelHeaderColor().y,
                                              GodotTheme::PanelHeaderColor().z, 0.9f)),
                              10.0f * u);
            DrawIcon(dl, icon, ImVec2(p.x + box * 0.5f, p.y + box * 0.5f), 24.0f * u,
                     ColorU32(iconColor));
            ImGui::Dummy(ImVec2(box, box));
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextWrapped("%s", sel->name.c_str());
            ImGui::TextDisabled("%s", TypeLabel(*sel).c_str());
            ImGui::EndGroup();
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextDisabled("%s", tr("fm.path").c_str());
            ImGui::TextWrapped("%s", sel->rel.c_str());
            if (!sel->isDir) {
                ImGui::TextDisabled("%s", tr("fm.size").c_str());
                ImGui::TextUnformatted(FormatSize(sel->size).c_str());
            }
            ImGui::TextDisabled("%s", tr("fm.modified").c_str());
            ImGui::TextUnformatted(FormatTime(sel->modifiedMs).c_str());
            ImGui::Spacing();
            const float fullW = ImGui::GetContentRegionAvail().x;
            if (!sel->isDir && sel->ext == ".gelua" && ctx.openScriptFile) {
                if (IconTextButton("fm_open_script", Icon::Script, tr("fm.open_script").c_str(),
                                   ImVec2(fullW, 30.0f * u), false, true)) {
                    if (ctx.openScriptFile(sel->rel)) {
                        st.message = std::string(tr("fm.opened_script")) + ": " + sel->rel;
                    }
                }
            }
            if (!sel->isDir && sel->ext == ".gebp" && ctx.openBlueprintFile) {
                if (IconTextButton("fm_open_blueprint", Icon::Blueprint,
                                   tr("fm.open_blueprint").c_str(), ImVec2(fullW, 30.0f * u),
                                   false, true)) {
                    if (ctx.openBlueprintFile(sel->rel)) {
                        st.message = std::string(tr("fm.opened_blueprint")) + ": " + sel->rel;
                    }
                }
            }
            if (IconTextButton("fm_reveal", Icon::FolderOpen, tr("fm.reveal").c_str(),
                               ImVec2(fullW, 30.0f * u))) {
                if (!platform::RevealInFileManager(fs::JoinPath(root, sel->rel))) {
                    st.message = tr("export.open_failed");
                }
            }
            if (IconTextButton("fm_copy", Icon::File, tr("fm.copy_path").c_str(),
                               ImVec2(fullW, 30.0f * u))) {
                ImGui::SetClipboardText(sel->rel.c_str());
                st.message = tr("fm.copied");
            }
        }
    }
    ImGui::EndChild();

    // ---- bottom status ----
    int visibleCount = 0;
    for (const auto& e : st.entries) {
        if (st.filter.empty() || ToLowerCopy(e.name).find(ToLowerCopy(st.filter)) != std::string::npos) {
            ++visibleCount;
        }
    }
    ImGui::TextDisabled("%d %s", visibleCount, tr("fm.count").c_str());
    if (!st.message.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled(" | %s", st.message.c_str());
    }
    ImGui::SameLine();
    ImGui::TextDisabled(" | %s", tr("fm.open_hint").c_str());

    ImGui::End();
}

} // namespace ge::editor
