#pragma once

#include <filesystem>
#include <string>

namespace intro {

// UI language preference shared by the start page, the editor and the
// personalization window. Stored in appearance.json alongside themeMode.
enum class Language {
    Chinese = 0,
    English = 1,
};

Language CurrentLanguage();
void SetCurrentLanguage(Language language);

const char* LanguageStorageName(Language language);
const char* LanguageLabel(Language language);
Language ParseLanguage(const std::string& value, Language fallback = Language::Chinese);

bool LoadLanguagePreference(const std::filesystem::path& path, Language& outLanguage);
bool SaveLanguagePreference(const std::filesystem::path& path, Language language,
                            std::string* error = nullptr);

// Returns the English translation of a Chinese UI literal when the active
// language is English; otherwise returns the input unchanged. Unknown strings
// stay in their original Chinese so no UI text disappears.
const char* Tr(const char* chinese);

// Automatic translation applied by the text renderer (DrawList::AddText and
// FontAtlas::Measure). Behaves like Tr() but can be suspended while drawing
// raw content (source code, terminal output, user-editable fields) so literal
// user data is never rewritten by the dictionary.
const char* TranslateUiText(const char* text);
bool UiTextTranslationEnabled();

// RAII scope that suspends TranslateUiText() for its lifetime.
class RawTextScope {
public:
    RawTextScope();
    ~RawTextScope();
    RawTextScope(const RawTextScope&) = delete;
    RawTextScope& operator=(const RawTextScope&) = delete;

private:
    bool previous_ = true;
};

} // namespace intro
