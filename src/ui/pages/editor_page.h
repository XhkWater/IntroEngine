#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "core/common.h"
#include "editor/workspace/editor_workspace.h"
#include "ui/shortcuts.h"
#include "render/theme.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

class EditorPage {
public:
    explicit EditorPage(FontAtlas& fonts, std::filesystem::path settingsPath = {});

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    void SetProjectRoot(const std::filesystem::path& root);
    void PreloadFonts();
    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);

    // Preview / self-test helpers.
    void OpenMenuForPreview(int menu);
    void CloseTransientForPreview();
    void ResetWorkspaceForPreview();

    bool MenuOpen() const { return openMenu_ >= 0; }
    int OpenMenuIndex() const { return openMenu_; }
    float MenuAnimation() const { return menuAnim_; }
    std::string ShortcutText(ShortcutAction action) const {
        return shortcuts_.Display(action);
    }
    Rect MenuTitleRect(int menu) const;
    Rect MenuItemRect(int menu, int item) const;
    bool MenuItemEnabled(int menu, int item) const;
    bool HistorySubmenuOpen() const { return historySubmenuOpen_; }
    Rect HistorySubmenuRect() const { return layout_.historyRect; }
    int HistoryMenuCount() const { return layout_.historyCount; }
    int HistoryMenuCurrentIndex() const { return layout_.historyCurrent; }
    std::string HistoryMenuLabelAt(int index) const;
    Rect HistoryMenuItemRect(int index) const;

    const ShortcutManager& Shortcuts() const { return shortcuts_; }
    ShortcutManager& Shortcuts() { return shortcuts_; }
    const std::filesystem::path& SettingsPath() const { return settingsPath_; }

    EditorWorkspace& Workspace() { return workspace_; }
    const EditorWorkspace& Workspace() const { return workspace_; }

    std::function<void()> onOpenSettings;
    std::function<void()> onOpenAdd;
    std::function<void()> onOpenPackage;
    std::function<void()> onOpenProjectSettings;

private:
    enum class PressKind {
        None,
        MenuTitle,
        MenuItem,
        HistoryItem,
        PopupDismiss,
    };

    struct PressState {
        PressKind kind = PressKind::None;
        int menu = -1;
        int index = -1;
    };

    static constexpr int kMenuCount = 6;
    static constexpr int kPluginMenuIndex = 5;
    static constexpr int kMaxPluginMenuItems = 12;

    struct Layout {
        float scale = 1.0f;
        float width = 0.0f;
        float height = 0.0f;

        Rect menuBar;
        Rect menuTitles[kMenuCount];
        Rect menuDropdown[kMenuCount];
        int menuItemCount[kMenuCount] = {};
        Rect menuItems[kMenuCount][kMaxPluginMenuItems];

        // Edit -> 重做历史 flyout. Only the visible window of the timeline is
        // stored here; historyFirst is the first entry it shows.
        int historyPanelId = -1;
        int historyCount = 0;
        int historyCurrent = -1;
        int historyFirst = 0;
        int historyVisible = 0;
        Rect historyRect;
        Rect historyItems[10];
    };

    static constexpr int kMaxVisibleHistoryEntries = 10;

    void ComputeLayout();
    void LayoutHistorySubmenu(Layout& layout);
    void UpdateCursor();
    void HandleMainInput(const UiInput& input);
    void HandleMenuInput(const UiInput& input);

    void OpenMenu(int menu);
    void CloseMenu();
    void AdvanceAnimations(const UiInput& input);
    void ExecuteMenuItem(int menu, int index);
    void SetPress(PressKind kind, int menu = -1, int index = -1);
    void ClearPress();
    bool IsPressed(PressKind kind, int menu = -1, int index = -1) const;
    bool MatchesShortcut(const UiInput& input, const KeyBinding& binding) const;
    void DrawMenuBar(DrawList& drawList);
    void DrawMenuDropdown(DrawList& drawList, int menu);
    void DrawHistorySubmenu(DrawList& drawList);
    void SetHistorySubmenuOpen(bool open);

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;

    FontAtlas& fonts_;
    EditorWorkspace workspace_;
    Theme theme_ = MakeTheme(true);
    ShortcutManager shortcuts_;
    std::filesystem::path settingsPath_;
    Layout layout_;

    float width_ = 1200.0f;
    float height_ = 800.0f;
    float scale_ = 1.0f;

    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;

    int openMenu_ = -1;
    int shownMenu_ = -1;
    float menuAnim_ = 0.0f;
    float titleHover_[kMenuCount] = {};
    float itemHover_[kMenuCount][kMaxPluginMenuItems] = {};
    std::vector<std::string> pluginMenuLabels_;
    std::vector<std::string> pluginMenuCommandIds_;
    bool historySubmenuOpen_ = false;
    float historyAnim_ = 0.0f;
    float historyHover_[kMaxVisibleHistoryEntries] = {};
    int historyScroll_ = 0;
    double lastAnimTime_ = 0.0;
    bool hasAnimTime_ = false;
    PressState press_;
    CursorType cursor_ = CursorType::Arrow;
    CursorType workspaceCursor_ = CursorType::Arrow;
};

} // namespace intro
