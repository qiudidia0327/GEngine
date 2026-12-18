#include "editor/onboarding/Onboarding.h"

#include "nlohmann/json.hpp"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <algorithm>

namespace ge::editor {

Onboarding& Onboarding::Get() {
    static Onboarding instance;
    return instance;
}

void Onboarding::LoadFromFile(const std::string& path) {
    m_step = 0;
    m_completed = false;
    m_skipped = false;
    std::string text;
    if (!fs::ReadTextFile(path, text)) return;
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return;
    if (!doc.contains("onboarding") || !doc["onboarding"].is_object()) return;
    const auto& guide = doc["onboarding"];
    m_step = std::clamp(guide.value("step", 0), 0, kStepCount - 1);
    m_completed = guide.value("completed", false);
    m_skipped = guide.value("skipped", false);
}

bool Onboarding::SaveToFile(const std::string& path) const {
    nlohmann::json doc = nlohmann::json::object();
    std::string existing;
    if (fs::Exists(path) && fs::ReadTextFile(path, existing)) {
        nlohmann::json parsed = nlohmann::json::parse(existing, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) doc = parsed;
    }
    doc["onboarding"] = {{"step", m_step}, {"completed", m_completed}, {"skipped", m_skipped}};
    return fs::WriteTextFile(path, doc.dump(2) + "\n");
}

void Onboarding::Next() { m_step = std::min(m_step + 1, kStepCount - 1); }

void Onboarding::Back() { m_step = std::max(m_step - 1, 0); }

void Onboarding::GoTo(int step) { m_step = std::clamp(step, 0, kStepCount - 1); }

void Onboarding::Skip() { m_skipped = true; }

void Onboarding::Complete() {
    m_completed = true;
    m_skipped = false;
    m_step = kStepCount - 1;
}

void Onboarding::ResetForReplay() {
    m_step = 0;
    m_skipped = false;
    m_completed = false;
}

void Onboarding::Reset() {
    m_step = 0;
    m_completed = false;
    m_skipped = false;
}

const char* Onboarding::StepTitleKey(int step) {
    switch (std::clamp(step, 0, kStepCount - 1)) {
        case 0: return "guide.step1.title";
        case 1: return "guide.step2.title";
        case 2: return "guide.step3.title";
        case 3: return "guide.step4.title";
        default: return "guide.step5.title";
    }
}

const char* Onboarding::StepBodyKey(int step) {
    switch (std::clamp(step, 0, kStepCount - 1)) {
        case 0: return "guide.step1.body";
        case 1: return "guide.step2.body";
        case 2: return "guide.step3.body";
        case 3: return "guide.step4.body";
        default: return "guide.step5.body";
    }
}

std::string Onboarding::SettingsPath() {
    return fs::JoinPath(paths::ProjectRoot(), "user_settings.json");
}

} // namespace ge::editor
