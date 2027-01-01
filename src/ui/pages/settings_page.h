#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "core/common.h"
#include "core/i18n.h"
#include "ui/shortcuts.h"
#include "ui/text_edit.h"
#include "render/theme.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

class SettingsPage {
public:
    SettingsPage(FontAtlas& fonts, ShortcutManager& shortcuts,
                          std::filesystem::path settingsPath = {});
    ~SettingsPage();

    enum class Tab { Appearance, Shortcuts, Plugins };

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    void SetThemeMode(ThemeMode mode);
    void SetPluginTheme(const std::string& id) { pluginTheme_ = id; }
    ThemeMode CurrentThemeMode() const { return themeMode_; }
    void SetLanguage(Language language);
    Language CurrentLanguage() const { return language_; }
    void SetTab(Tab tab);
    Tab CurrentTab() const { return tab_; }
    Rect TabRect(Tab tab) const;
    void PreloadFonts();
    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);

    // Preview / self-test helpers.
    void StartCaptureForPreview(ShortcutAction action);
    void ResetForPreview();

    Rect ShortcutBindingRect(ShortcutAction action) const;
    Rect CategoryHeaderRect(ShortcutCategory category) const;
    Rect RestoreDefaultsRect() const { return layout_.restoreButton; }
    Rect ThemeOptionRect(int index) const;
    Rect LanguageDropdownRect() const { return layout_.languageDropdown; }
    Rect LanguageOptionRect(int index) const {
        return index >= 0 && index < 2 ? layout_.languageOptions[index] : Rect{};
    }
    float Scroll() const { return scroll_; }
    float MaxScroll() const { return layout_.maxScroll; }
    int CapturingAction() const { return captureAction_; }
    std::string ShortcutText(ShortcutAction action) const {
        return shortcuts_.Display(action);
    }

    // Preview / self-test helpers for the 插件 tab.
    Rect RepoFieldRect() const { return layout_.pluginRepoField; }
    Rect GithubInstallRect() const { return layout_.pluginGithubButton; }
    Rect InstallDiskRect() const { return layout_.pluginInstallDiskButton; }
    Rect MirrorToggleRect() const { return layout_.pluginMirrorToggle; }
    Rect PluginListRect() const { return layout_.pluginList; }
    int PluginRowCount() const { return static_cast<int>(layout_.pluginRows.size()); }
    Rect PluginRowRect(int row) const {
        return row >= 0 && row < static_cast<int>(layout_.pluginRows.size())
                   ? layout_.pluginRows[row]
                   : Rect{};
    }
    bool MirrorEnabled() const { return mirror_; }
    const std::string& RepoInput() const { return repoEdit_.text; }
    const std::string& PluginMessage() const { return pluginMessage_; }
    bool PluginBusy() const { return installRunning_.load(); }

    std::function<void()> onCloseRequested;
    std::function<void(ThemeMode)> onThemeModeChanged;
    std::function<void(const std::string&)> onPluginThemeSelected;
    std::function<void(Language)> onLanguageChanged;
    // Called when 从磁盘安装 is clicked; returns true on success. Implemented by
    // SettingsWindow with a native folder picker.
    std::function<bool(std::string& error)> onInstallFromDisk;

private:
    enum class PressKind {
        None,
        RestoreDefaults,
        ShortcutBinding,
        ThemeOption,
        LanguageDropdown,
        LanguageOption,
        Tab,
        RepoField,
        RepoClear,
        RepoMenuItem,
        GithubInstall,
        MirrorToggle,
        InstallDisk,
        PluginToggle,
        PluginUninstall,
        PluginSettingControl,
        PluginSettingMinus,
        PluginSettingPlus,
        PluginSettingField,
    };

    struct PressState {
        PressKind kind = PressKind::None;
        ShortcutAction action = ShortcutAction::Count;
        int index = -1;
        int setting = -1;
    };

    struct SettingRowLayout {
        int pluginIndex = -1;
        int settingIndex = -1;
        std::string pluginId;
        std::string key;
        std::string type;
        Rect row;
        Rect label;
        Rect control;
        Rect minusButton;
        Rect plusButton;
        Rect valueField;
    };

    struct PluginShortcutLayout {
        Rect header;
        Rect row;
        Rect button;
    };

    struct Layout {
        float scale = 1.0f;
        float width = 0.0f;
        float height = 0.0f;

        Rect sidebar;
        Rect sidebarTitle;
        Rect tabs[3];
        Rect content;
        Rect heading;
        Rect hint;
        Rect appearanceHeading;
        Rect appearanceHint;
        Rect themeOptions[3];
        Rect languageHeading;
        Rect languageDropdown;
        Rect languageMenu;
        Rect languageOptions[2];
        std::vector<Rect> pluginThemeOptions;
        std::vector<std::string> pluginThemeIds;
        Rect listViewport;
        float maxScroll = 0.0f;
        Rect categoryHeaders[kShortcutCategoryCount];
        Rect shortcutRows[kShortcutActionCount];
        Rect shortcutButtons[kShortcutActionCount];
        std::vector<PluginShortcutLayout> pluginShortcutRows;
        Rect restoreButton;

        // 插件 tab.
        Rect pluginRepoField;
        Rect pluginRepoClear;
        Rect pluginRepoMenu;
        Rect pluginRepoMenuItems[5];
        Rect pluginGithubButton;
        Rect pluginInstallDiskButton;
        Rect pluginMirrorToggle;
        Rect pluginMessage;
        Rect pluginList;
        std::vector<Rect> pluginRows;
        std::vector<Rect> pluginToggleButtons;
        std::vector<Rect> pluginUninstallButtons;
        std::vector<int> pluginRowIndices;
        std::vector<SettingRowLayout> pluginSettingRows;
    };

    void ComputeLayout();
    void UpdateCursor();
    void HandleInput(const UiInput& input);
    void HandleRepoKeys(const UiInput& input);
    float RepoScrollOffset() const;
    size_t RepoTextIndexAtX(float mouseX) const;
    void CloseRepoMenu();
    void ExecuteRepoMenuAction(int item);
    void HandleSettingEditKeys(const UiInput& input);
    void StartSettingEdit(int pluginIndex, int settingIndex);
    void CommitSettingEdit(bool cancel);
    void ApplySettingValue(int pluginIndex, int settingIndex, const std::string& value);
    void StartGithubInstall();
    void PollInstall();
    void DrawPluginsTab(DrawList& drawList);
    void SetPress(PressKind kind, ShortcutAction action = ShortcutAction::Count, int index = -1);
    void ClearPress();
    bool IsPressed(PressKind kind, ShortcutAction action = ShortcutAction::Count,
                   int index = -1) const;
    int FindConflict(const KeyBinding& binding, ShortcutAction ignore) const;
    void SaveShortcuts();

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;

    FontAtlas& fonts_;
    ShortcutManager& shortcuts_;
    std::filesystem::path settingsPath_;
    Theme theme_ = MakeTheme(true);
    Layout layout_;

    float width_ = 760.0f;
    float height_ = 520.0f;
    float scale_ = 1.0f;

    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;

    int captureAction_ = -1;
    int capturePlugin_ = -1;
    float scroll_ = 0.0f;
    std::string settingsMessage_;
    ThemeMode themeMode_ = ThemeMode::System;
    std::string pluginTheme_;
    Language language_ = Language::Chinese;
    bool languageMenuOpen_ = false;
    Tab tab_ = Tab::Appearance;
    PressState press_;
    CursorType cursor_ = CursorType::Arrow;

    // 插件 tab state.
    double lastTime_ = 0.0;
    TextEditState repoEdit_;
    bool repoFocused_ = false;
    bool repoDragging_ = false;
    size_t repoDragAnchor_ = 0;
    double lastRepoClickTime_ = -10.0;
    float lastRepoClickX_ = 0.0f;
    float lastRepoClickY_ = 0.0f;
    int repoClickCount_ = 0;
    bool repoMenuOpen_ = false;
    bool mirror_ = true;
    std::string pluginMessage_;
    bool pluginMessageError_ = false;
    bool pluginScanned_ = false;
    std::thread installThread_;
    std::atomic<bool> installRunning_{false};
    std::atomic<bool> installDone_{false};
    bool installOk_ = false;
    std::filesystem::path installExtracted_;
    std::string installError_;
    int editingSettingPlugin_ = -1;
    int editingSettingIndex_ = -1;
    std::string settingEditText_;
    size_t settingEditCursor_ = 0;
};

} // namespace intro
