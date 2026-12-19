#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "common.h"
#include "shortcuts.h"
#include "theme.h"
#include "ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

class SettingsPage {
public:
    SettingsPage(FontAtlas& fonts, ShortcutManager& shortcuts,
                          std::filesystem::path settingsPath = {});

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    void PreloadFonts();
    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);

    // Preview / self-test helpers.
    void StartCaptureForPreview(ShortcutAction action);
    void ResetForPreview();

    Rect ShortcutBindingRect(ShortcutAction action) const;
    Rect CategoryHeaderRect(ShortcutCategory category) const;
    Rect RestoreDefaultsRect() const { return layout_.restoreButton; }
    float Scroll() const { return scroll_; }
    float MaxScroll() const { return layout_.maxScroll; }
    int CapturingAction() const { return captureAction_; }
    std::string ShortcutText(ShortcutAction action) const {
        return shortcuts_.Display(action);
    }

    std::function<void()> onCloseRequested;

private:
    enum class PressKind {
        None,
        RestoreDefaults,
        ShortcutBinding,
    };

    struct PressState {
        PressKind kind = PressKind::None;
        ShortcutAction action = ShortcutAction::Count;
    };

    struct Layout {
        float scale = 1.0f;
        float width = 0.0f;
        float height = 0.0f;

        Rect sidebar;
        Rect sidebarTitle;
        Rect tab;
        Rect content;
        Rect heading;
        Rect hint;
        Rect listViewport;
        float maxScroll = 0.0f;
        Rect categoryHeaders[kShortcutCategoryCount];
        Rect shortcutRows[kShortcutActionCount];
        Rect shortcutButtons[kShortcutActionCount];
        Rect restoreButton;
    };

    void ComputeLayout();
    void UpdateCursor();
    void HandleInput(const UiInput& input);
    void SetPress(PressKind kind, ShortcutAction action = ShortcutAction::Count);
    void ClearPress();
    bool IsPressed(PressKind kind, ShortcutAction action = ShortcutAction::Count) const;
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
    float scroll_ = 0.0f;
    std::string settingsMessage_;
    PressState press_;
    CursorType cursor_ = CursorType::Arrow;
};

} // namespace intro
