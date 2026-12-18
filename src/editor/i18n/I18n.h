#pragma once

#include <string>
#include <unordered_map>

namespace ge::editor {

// Editor localization (default zh-CN, en-US reserved). Strings live in assets/i18n/<lang>.json.
// Missing keys fall back to the key text itself and log a warning once.
class I18n {
public:
    static I18n& Get();

    void Initialize(const std::string& language = "zh-CN");
    bool SetLanguage(const std::string& language);
    const std::string& Language() const { return m_language; }

    // Returns a stable reference to the translated string (or the key itself when missing).
    const std::string& Translate(const std::string& key);
    bool HasKey(const std::string& key) const;
    size_t KeyCount() const { return m_strings.size(); }

private:
    I18n() = default;
    void LoadLanguage(const std::string& language);

    std::unordered_map<std::string, std::string> m_strings;
    std::string m_language = "zh-CN";
    bool m_initialized = false;
};

// Convenience accessor used throughout editor panels: tr("key").
const std::string& tr(const std::string& key);

// Formats "key" with printf-style arguments after translating the key pattern.
std::string trf(const char* key, ...);

} // namespace ge::editor
