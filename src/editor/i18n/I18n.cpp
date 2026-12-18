#include "editor/i18n/I18n.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "nlohmann/json.hpp"

#include <cstdarg>
#include <cstdio>
#include <vector>

namespace ge::editor {

I18n& I18n::Get() {
    static I18n instance;
    return instance;
}

void I18n::Initialize(const std::string& language) {
    if (!m_initialized) {
        m_initialized = true;
        m_language = language;
        LoadLanguage(language);
    }
}

void I18n::LoadLanguage(const std::string& language) {
    m_strings.clear();
    m_language = language;
    const std::string path = fs::JoinPath(paths::AssetsDir(), "i18n/" + language + ".json");
    std::string text;
    if (fs::ReadTextFile(path, text)) {
        nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
        if (!doc.is_discarded() && doc.is_object()) {
            for (auto it = doc.begin(); it != doc.end(); ++it) {
                if (it.value().is_string()) m_strings[it.key()] = it.value().get<std::string>();
            }
            GE_INFOF("i18n", ErrorCode::Ok, "Loaded language '%s' (%d strings)", language.c_str(),
                     static_cast<int>(m_strings.size()));
            return;
        }
        GE_WARNF("i18n", ErrorCode::SceneParseFailed, "Invalid i18n file '%s'", path.c_str());
    } else {
        GE_WARNF("i18n", ErrorCode::ResourceNotFound, "Language file not found: '%s'", path.c_str());
    }
}

bool I18n::SetLanguage(const std::string& language) {
    const std::string path = fs::JoinPath(paths::AssetsDir(), "i18n/" + language + ".json");
    if (!fs::Exists(path)) return false;
    m_initialized = true;
    LoadLanguage(language);
    return true;
}

const std::string& I18n::Translate(const std::string& key) {
    auto it = m_strings.find(key);
    if (it != m_strings.end()) return it->second;
    // Fallback: return the key text itself and warn once (by remembering the key).
    auto inserted = m_strings.emplace(key, key);
    GE_WARNF("i18n", ErrorCode::Ok, "Missing translation key '%s'", key.c_str());
    return inserted.first->second;
}

bool I18n::HasKey(const std::string& key) const {
    return m_strings.find(key) != m_strings.end();
}

const std::string& tr(const std::string& key) { return I18n::Get().Translate(key); }

std::string trf(const char* key, ...) {
    const std::string& pattern = tr(key);
    char stackBuf[512];
    va_list args;
    va_start(args, key);
    const int needed = std::vsnprintf(stackBuf, sizeof(stackBuf), pattern.c_str(), args);
    va_end(args);
    if (needed < 0) return pattern;
    if (static_cast<size_t>(needed) < sizeof(stackBuf)) {
        return std::string(stackBuf, static_cast<size_t>(needed));
    }
    std::vector<char> heap(static_cast<size_t>(needed) + 1);
    va_start(args, key);
    std::vsnprintf(heap.data(), heap.size(), pattern.c_str(), args);
    va_end(args);
    return std::string(heap.data(), static_cast<size_t>(needed));
}

} // namespace ge::editor
