#include "render/theme.h"

#include "core/i18n.h"
#include "core/platform.h"

#include <fstream>
#include <nlohmann/json.hpp>

namespace intro {
namespace {
using json = nlohmann::json;

json LoadAppearanceDocument(const std::filesystem::path& path) {
    json document = json::object();
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return document;
    }
    try {
        json existing;
        stream >> existing;
        if (existing.is_object()) {
            document = std::move(existing);
        }
    } catch (const std::exception&) {
    }
    return document;
}

}

Theme MakeTheme(bool dark) {
    Theme t;
    t.dark = dark;
    if (dark) {
        t.windowBg = Hex(0x16161A);
        t.contentBg = Hex(0x16161A);
        t.navBg = Hex(0x1C1C21);
        t.divider = Hex(0x2A2A32);

        t.text = Hex(0xF4F5F8);
        t.textDim = Hex(0xA0A1AC);
        t.textFaint = Hex(0x6C6D78);

        t.accent = Hex(0x3B82F6);
        t.accentHover = Hex(0x4C8DF8);
        t.accentPressed = Hex(0x2F6FE0);
        t.accentText = Hex(0xFFFFFF);
        t.navHover = Hex(0x26262E);
        t.navSelectedBg = Hex(0x1E2B44);
        t.navSelectedText = Hex(0xE8F0FF);
        t.navSelectedIcon = Hex(0x6EA8FF);

        t.fieldBg = Hex(0x202027);
        t.fieldBorder = Hex(0x35353E);
        t.fieldBorderFocus = t.accent;

        t.headerBg = Hex(0x26262D);
        t.headerText = Hex(0xA6A7B2);
        t.rowHover = Hex(0x1E1E25);
        t.rowSeparator = Hex(0x27272E);

        t.starIdle = Hex(0x6A6B76);
        t.starActive = Hex(0xFFFFFF);

        t.menuBg = Hex(0x24242B);
        t.menuBorder = Hex(0x383842);
        t.menuHover = Hex(0x33333D);

        t.overlay = Hex(0x000000, 150);
        t.dialogBg = Hex(0x202027);
        t.dialogBorder = Hex(0x373741);
        t.danger = Hex(0xFF6B6B);

        t.shadow = Hex(0x000000, 110);
        t.scrollThumb = Hex(0x4A4A55);
        t.editorBg = Hex(0x141418);

        t.codeBg = Hex(0x1E1E22);
        t.codeGutterBg = Hex(0x1B1B1F);
        t.codeLineHighlight = Hex(0x26262C);
        t.codeSelection = Hex(0x264F78);
        t.codeTabBarBg = Hex(0x18181C);
        t.codeTabActiveBg = Hex(0x1E1E22);
        t.codeTabHoverBg = Hex(0x25252B);
        t.codeStatusBg = Hex(0x18181C);
        t.codeStatusText = Hex(0x9EA0AC);
        t.syntaxText = Hex(0xD4D4D4);
        t.syntaxKeyword = Hex(0xC586C0);
        t.syntaxString = Hex(0xCE9178);
        t.syntaxNumber = Hex(0xB5CEA8);
        t.syntaxComment = Hex(0x6A9955);
        t.syntaxFunction = Hex(0xDCDCAA);
        t.syntaxType = Hex(0x4EC9B0);
        t.syntaxPunctuation = Hex(0xA6A6A6);
        t.syntaxHeading = Hex(0x569CD6);
        t.syntaxLink = Hex(0x4FC1FF);
        t.syntaxTag = Hex(0x569CD6);
        t.syntaxAttribute = Hex(0x9CDCFE);
        t.syntaxProperty = Hex(0x9CDCFE);
    } else {
        t.windowBg = Hex(0xF4F5F8);
        t.contentBg = Hex(0xF4F5F8);
        t.navBg = Hex(0xFFFFFF);
        t.divider = Hex(0xE6E8EE);

        t.text = Hex(0x1B1C20);
        t.textDim = Hex(0x666A75);
        t.textFaint = Hex(0x9A9DA7);

        t.accent = Hex(0x2563EB);
        t.accentHover = Hex(0x3B7BF0);
        t.accentPressed = Hex(0x1D4ED8);
        t.accentText = Hex(0xFFFFFF);
        t.navHover = Hex(0xF1F3F7);
        t.navSelectedBg = Hex(0xE9F0FE);
        t.navSelectedText = Hex(0x174EA6);
        t.navSelectedIcon = Hex(0x2563EB);

        t.fieldBg = Hex(0xFFFFFF);
        t.fieldBorder = Hex(0xD9DCE3);
        t.fieldBorderFocus = t.accent;

        t.headerBg = Hex(0xE9EBF0);
        t.headerText = Hex(0x5F6470);
        t.rowHover = Hex(0xECEEF3);
        t.rowSeparator = Hex(0xE8EAF0);

        t.starIdle = Hex(0xB6BAC3);
        t.starActive = Hex(0xF5B301);

        t.menuBg = Hex(0xFFFFFF);
        t.menuBorder = Hex(0xE3E6EC);
        t.menuHover = Hex(0xF1F3F7);

        t.overlay = Hex(0x0F1219, 90);
        t.dialogBg = Hex(0xFFFFFF);
        t.dialogBorder = Hex(0xE3E6EC);
        t.danger = Hex(0xDC2626);

        t.shadow = Hex(0x0F1219, 60);
        t.scrollThumb = Hex(0xC3C7D0);
        t.editorBg = Hex(0xF4F5F8);

        t.codeBg = Hex(0xFFFFFF);
        t.codeGutterBg = Hex(0xF6F7F9);
        t.codeLineHighlight = Hex(0xF2F4F8);
        t.codeSelection = Hex(0xADD6FF);
        t.codeTabBarBg = Hex(0xECEEF2);
        t.codeTabActiveBg = Hex(0xFFFFFF);
        t.codeTabHoverBg = Hex(0xE2E6ED);
        t.codeStatusBg = Hex(0xF1F3F7);
        t.codeStatusText = Hex(0x555B67);
        t.syntaxText = Hex(0x24292F);
        t.syntaxKeyword = Hex(0xAF00DB);
        t.syntaxString = Hex(0xA31515);
        t.syntaxNumber = Hex(0x098658);
        t.syntaxComment = Hex(0x008000);
        t.syntaxFunction = Hex(0x795E26);
        t.syntaxType = Hex(0x267F99);
        t.syntaxPunctuation = Hex(0x3B3B3B);
        t.syntaxHeading = Hex(0x0451A5);
        t.syntaxLink = Hex(0x0066CC);
        t.syntaxTag = Hex(0x800000);
        t.syntaxAttribute = Hex(0xE50000);
        t.syntaxProperty = Hex(0x0451A5);
    }
    return t;
}

const char* ThemeModeLabel(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::Light: return Tr("浅色");
    case ThemeMode::Dark: return Tr("深色");
    case ThemeMode::System:
    default:
        return Tr("跟随系统");
    }
}

const char* ThemeModeStorageName(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::Light: return "light";
    case ThemeMode::Dark: return "dark";
    case ThemeMode::System:
    default:
        return "system";
    }
}

ThemeMode ParseThemeMode(const std::string& value, ThemeMode fallback) {
    const std::string lowered = ToLowerAscii(TrimAscii(value));
    if (lowered == "light") {
        return ThemeMode::Light;
    }
    if (lowered == "dark") {
        return ThemeMode::Dark;
    }
    if (lowered == "system" || lowered == "auto") {
        return ThemeMode::System;
    }
    return fallback;
}

bool ResolveDarkTheme(ThemeMode mode, bool systemDark) {
    switch (mode) {
    case ThemeMode::Light: return false;
    case ThemeMode::Dark: return true;
    case ThemeMode::System:
    default:
        return systemDark;
    }
}

std::filesystem::path ThemePreferencePath() {
    return platform::AppDataDir() / L"appearance.json";
}

bool LoadThemePreference(const std::filesystem::path& path, ThemeMode& outMode) {
    outMode = ThemeMode::System;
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
        if (!document.is_object() || !document.contains("themeMode") ||
            !document["themeMode"].is_string()) {
            return false;
        }
        outMode = ParseThemeMode(document["themeMode"].get<std::string>(), ThemeMode::System);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool SaveThemePreference(const std::filesystem::path& path, ThemeMode mode, std::string* error) {
    if (path.empty()) {
        if (error) {
            *error = "外观设置路径为空";
        }
        return false;
    }
    json document = LoadAppearanceDocument(path);
    document["themeMode"] = ThemeModeStorageName(mode);
    std::string writeError;
    if (!platform::WriteFileAtomically(path, document.dump(2) + "\n", &writeError)) {
        if (error) {
            *error = writeError;
        }
        return false;
    }
    return true;
}

bool LoadThemeSelection(const std::filesystem::path& path, std::string& outSelection) {
    outSelection = ThemeModeStorageName(ThemeMode::System);
    if (path.empty()) return false;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    try {
        json document;
        stream >> document;
        if (!document.is_object() || !document.contains("themeMode") ||
            !document["themeMode"].is_string()) {
            return false;
        }
        outSelection = document["themeMode"].get<std::string>();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool SaveThemeSelection(const std::filesystem::path& path, const std::string& selection,
                        std::string* error) {
    if (path.empty()) {
        if (error) *error = "外观设置路径为空";
        return false;
    }
    json document = LoadAppearanceDocument(path);
    document["themeMode"] = selection;
    std::string writeError;
    if (!platform::WriteFileAtomically(path, document.dump(2) + "\n", &writeError)) {
        if (error) *error = writeError;
        return false;
    }
    return true;
}

} // namespace intro
