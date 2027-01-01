#include "core/i18n.h"

#include "core/common.h"
#include "core/platform.h"

#include <fstream>
#include <nlohmann/json.hpp>
#include <unordered_map>

namespace intro {
namespace {

using json = nlohmann::json;

Language g_language = Language::Chinese;
bool g_textTranslationEnabled = true;

const std::unordered_map<std::string, const char*>& Dictionary() {
    static const std::unordered_map<std::string, const char*> kTranslations = {
#include "core/i18n_dictionary.inl"
    };
    return kTranslations;
}

} // namespace

Language CurrentLanguage() { return g_language; }

void SetCurrentLanguage(Language language) { g_language = language; }

const char* LanguageStorageName(Language language) {
    return language == Language::English ? "en" : "zh-CN";
}

const char* LanguageLabel(Language language) {
    return language == Language::English ? "English" : "简体中文";
}

Language ParseLanguage(const std::string& value, Language fallback) {
    const std::string lowered = ToLowerAscii(TrimAscii(value));
    if (lowered == "en" || lowered == "english" || lowered == "en-us") {
        return Language::English;
    }
    if (lowered == "zh" || lowered == "zh-cn" || lowered == "chinese" ||
        lowered == "简体中文") {
        return Language::Chinese;
    }
    return fallback;
}

bool LoadLanguagePreference(const std::filesystem::path& path, Language& outLanguage) {
    outLanguage = Language::Chinese;
    if (path.empty()) {
        return false;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    try {
        json document;
        stream >> document;
        if (!document.is_object() || !document.contains("language") ||
            !document["language"].is_string()) {
            return false;
        }
        outLanguage = ParseLanguage(document["language"].get<std::string>());
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool SaveLanguagePreference(const std::filesystem::path& path, Language language,
                            std::string* error) {
    if (path.empty()) {
        if (error) {
            *error = "外观设置路径为空";
        }
        return false;
    }
    json document = json::object();
    {
        std::ifstream stream(path, std::ios::binary);
        if (stream) {
            try {
                json existing;
                stream >> existing;
                if (existing.is_object()) {
                    document = std::move(existing);
                }
            } catch (const std::exception&) {
            }
        }
    }
    document["language"] = LanguageStorageName(language);
    std::string writeError;
    if (!platform::WriteFileAtomically(path, document.dump(2) + "\n", &writeError)) {
        if (error) {
            *error = writeError;
        }
        return false;
    }
    return true;
}

const char* Tr(const char* chinese) {
    if (!chinese) {
        return "";
    }
    if (g_language != Language::English) {
        return chinese;
    }
    const auto& dict = Dictionary();
    const auto it = dict.find(chinese);
    return it != dict.end() ? it->second : chinese;
}

const char* TranslateUiText(const char* text) {
    if (!text || !g_textTranslationEnabled || g_language != Language::English) {
        return text;
    }
    // Fast path: dictionary keys all contain CJK text, so pure-ASCII strings
    // (paths, identifiers, formatted numbers) skip the hash lookup entirely.
    bool hasNonAscii = false;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
        if (*p >= 0x80) {
            hasNonAscii = true;
            break;
        }
    }
    if (!hasNonAscii) {
        return text;
    }
    const auto& dict = Dictionary();
    const auto it = dict.find(text);
    return it != dict.end() ? it->second : text;
}

bool UiTextTranslationEnabled() { return g_textTranslationEnabled; }

RawTextScope::RawTextScope() : previous_(g_textTranslationEnabled) {
    g_textTranslationEnabled = false;
}

RawTextScope::~RawTextScope() { g_textTranslationEnabled = previous_; }

} // namespace intro
