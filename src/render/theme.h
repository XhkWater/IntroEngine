#pragma once

#include "core/common.h"
#include <filesystem>
#include <string>

namespace intro {

struct Theme {
    bool dark = true;

    Color windowBg;
    Color contentBg;
    Color navBg;
    Color divider;

    Color text;
    Color textDim;
    Color textFaint;

    Color accent;
    Color accentHover;
    Color accentPressed;
    Color accentText;
    Color navHover;
    Color navSelectedBg;
    Color navSelectedText;
    Color navSelectedIcon;

    Color fieldBg;
    Color fieldBorder;
    Color fieldBorderFocus;

    Color headerBg;
    Color headerText;
    Color rowHover;
    Color rowSeparator;

    Color starIdle;
    Color starActive;

    Color menuBg;
    Color menuBorder;
    Color menuHover;

    Color overlay;
    Color dialogBg;
    Color dialogBorder;
    Color danger;

    Color shadow;
    Color scrollThumb;

    Color editorBg;

    // Code editor surface and syntax colours.
    Color codeBg;
    Color codeGutterBg;
    Color codeLineHighlight;
    Color codeSelection;
    Color codeTabBarBg;
    Color codeTabActiveBg;
    Color codeTabHoverBg;
    Color codeStatusBg;
    Color codeStatusText;
    Color syntaxText;
    Color syntaxKeyword;
    Color syntaxString;
    Color syntaxNumber;
    Color syntaxComment;
    Color syntaxFunction;
    Color syntaxType;
    Color syntaxPunctuation;
    Color syntaxHeading;
    Color syntaxLink;
    Color syntaxTag;
    Color syntaxAttribute;
    Color syntaxProperty;
};

Theme MakeTheme(bool dark);

// User preference for the editor's appearance. System follows Windows'
// AppsUseLightTheme setting (and reacts to changes while running).
enum class ThemeMode {
    System = 0,
    Light = 1,
    Dark = 2,
};

const char* ThemeModeLabel(ThemeMode mode);
const char* ThemeModeStorageName(ThemeMode mode);
ThemeMode ParseThemeMode(const std::string& value, ThemeMode fallback = ThemeMode::System);
bool ResolveDarkTheme(ThemeMode mode, bool systemDark);

// Shared per-user appearance store (appearance.json in the Intro Engine
// app-data directory). SettingsPage only edits the in-memory preference; the
// host window persists it through these helpers.
std::filesystem::path ThemePreferencePath();
bool LoadThemePreference(const std::filesystem::path& path, ThemeMode& outMode);
bool SaveThemePreference(const std::filesystem::path& path, ThemeMode mode,
                         std::string* error = nullptr);
// Raw theme selection stored in appearance.json as "themeMode". Unlike
// LoadThemePreference this preserves plugin theme ids such as
// "com.example.ocean" that are not one of system / light / dark.
bool LoadThemeSelection(const std::filesystem::path& path, std::string& outSelection);
bool SaveThemeSelection(const std::filesystem::path& path, const std::string& selection,
                        std::string* error = nullptr);

} // namespace intro
