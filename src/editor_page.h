#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <string>

#include "common.h"
#include "editor_workspace.h"
#include "shortcuts.h"
#include "theme.h"
#include "ui_types.h"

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

    const ShortcutManager& Shortcuts() const { return shortcuts_; }
    ShortcutManager& Shortcuts() { return shortcuts_; }
    const std::filesystem::path& SettingsPath() const { return settingsPath_; }

    EditorWorkspace& Workspace() { return workspace_; }
    const EditorWorkspace& Workspace() const { return workspace_; }

    std::function<void()> onOpenSettings;
    std::function<void()> onOpenAdd;

private:
    enum class PressKind {
        None,
        MenuTitle,
        MenuItem,
        PopupDismiss,
    };

    struct PressState {
        PressKind kind = PressKind::None;
        int menu = -1;
        int index = -1;
    };

    struct Layout {
        float scale = 1.0f;
        float width = 0.0f;
        float height = 0.0f;

        Rect menuBar;
        Rect menuTitles[5];
        Rect menuDropdown[5];
        int menuItemCount[5] = {0, 0, 0, 0, 0};
        Rect menuItems[5][6];
    };

    void ComputeLayout();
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
    float titleHover_[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    float itemHover_[5][6] = {};
    double lastAnimTime_ = 0.0;
    bool hasAnimTime_ = false;
    PressState press_;
    CursorType cursor_ = CursorType::Arrow;
    CursorType workspaceCursor_ = CursorType::Arrow;
};

} // namespace intro
