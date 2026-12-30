#include "ui/pages/settings_page.h"

#include "render/draw.h"
#include "render/font.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

} // namespace

SettingsPage::SettingsPage(FontAtlas& fonts, ShortcutManager& shortcuts,
                           std::filesystem::path settingsPath)
    : fonts_(fonts), shortcuts_(shortcuts), settingsPath_(std::move(settingsPath)) {}

void SettingsPage::SetViewport(float width, float height, float scale) {
    width_ = std::max(1.0f, width);
    height_ = std::max(1.0f, height);
    scale_ = std::max(0.5f, scale);
}

void SettingsPage::SetTheme(const Theme& theme) { theme_ = theme; }

void SettingsPage::SetThemeMode(ThemeMode mode) { themeMode_ = mode; }

void SettingsPage::SetTab(Tab tab) {
    if (tab_ == tab) {
        return;
    }
    tab_ = tab;
    captureAction_ = -1;
    settingsMessage_.clear();
    scroll_ = 0.0f;
    ClearPress();
}

Rect SettingsPage::TabRect(Tab tab) const {
    const int index = tab == Tab::Appearance ? 0 : 1;
    return layout_.tabs[index];
}

Rect SettingsPage::ThemeOptionRect(int index) const {
    return index >= 0 && index < 3 ? layout_.themeOptions[index] : Rect{};
}

float SettingsPage::S(float value) const { return std::round(value * scale_); }

int SettingsPage::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float SettingsPage::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

void SettingsPage::PreloadFonts() {
    const float dips[] = {12.0f, 13.0f, 14.0f, 15.0f, 18.0f};
    for (float dip : dips) {
        const int px = Px(dip);
        fonts_.PrebakeAscii(kFaceRegular, px);
        fonts_.PrebakeAscii(kFaceBold, px);
    }
}

void SettingsPage::StartCaptureForPreview(ShortcutAction action) {
    const int index = ShortcutIndex(action);
    if (index >= 0) {
        tab_ = Tab::Shortcuts;
        captureAction_ = index;
        settingsMessage_.clear();
        ClearPress();
    }
}

void SettingsPage::ResetForPreview() {
    tab_ = Tab::Appearance;
    captureAction_ = -1;
    settingsMessage_.clear();
    ClearPress();
}

Rect SettingsPage::ShortcutBindingRect(ShortcutAction action) const {
    const int index = ShortcutIndex(action);
    return index >= 0 ? layout_.shortcutButtons[index] : Rect{};
}

Rect SettingsPage::CategoryHeaderRect(ShortcutCategory category) const {
    const int index = static_cast<int>(category);
    return index >= 0 && index < kShortcutCategoryCount ? layout_.categoryHeaders[index]
                                                        : Rect{};
}

void SettingsPage::SetPress(PressKind kind, ShortcutAction action, int index) {
    press_.kind = kind;
    press_.action = action;
    press_.index = index;
}

void SettingsPage::ClearPress() { press_ = PressState{}; }

bool SettingsPage::IsPressed(PressKind kind, ShortcutAction action, int index) const {
    if (press_.kind != kind) {
        return false;
    }
    if (action != ShortcutAction::Count && press_.action != action) {
        return false;
    }
    if (index >= 0 && press_.index != index) {
        return false;
    }
    return true;
}

int SettingsPage::FindConflict(const KeyBinding& binding, ShortcutAction ignore) const {
    for (int i = 0; i < kShortcutActionCount; ++i) {
        const auto action = static_cast<ShortcutAction>(i);
        if (action == ignore) {
            continue;
        }
        // Context-exclusive groups (file explorer, outliner, Edit Mode and
        // Material Mode) reuse familiar keys such as Delete, F2 or 1..9, so
        // only bindings that can receive input together conflict.
        if (!ShortcutCategoriesConflict(ShortcutActionCategory(ignore),
                                        ShortcutActionCategory(action))) {
            continue;
        }
        if (shortcuts_.Binding(action) == binding) {
            return i;
        }
    }
    return -1;
}

void SettingsPage::SaveShortcuts() {
    if (settingsPath_.empty()) {
        return;
    }
    if (!shortcuts_.Save(settingsPath_)) {
        settingsMessage_ = "无法保存快捷键设置";
    }
}

void SettingsPage::HandleInput(const UiInput& input) {
    if (captureAction_ >= 0) {
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            captureAction_ = -1;
            settingsMessage_.clear();
            ClearPress();
            return;
        }
        for (int key : input.keys) {
            if (IsModifierKey(key) || key == GLFW_KEY_UNKNOWN) {
                continue;
            }
            KeyBinding binding;
            binding.key = key;
            binding.ctrl = input.ctrl;
            binding.shift = input.shift;
            binding.alt = input.alt;
            if (FormatKeyBinding(binding).empty()) {
                continue;
            }
            const auto action = static_cast<ShortcutAction>(captureAction_);
            const int conflict = FindConflict(binding, action);
            if (conflict >= 0) {
                settingsMessage_ = std::string("该快捷键已被“") +
                                   ShortcutActionLabel(static_cast<ShortcutAction>(conflict)) +
                                   "”使用";
                captureAction_ = -1;
                break;
            }
            shortcuts_.SetBinding(action, binding);
            captureAction_ = -1;
            settingsMessage_.clear();
            SaveShortcuts();
            break;
        }
    } else if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (onCloseRequested) {
            onCloseRequested();
        }
        return;
    }

    if (tab_ == Tab::Shortcuts && std::fabs(input.scrollY) > 0.0001f &&
        layout_.listViewport.contains(mouseX_, mouseY_)) {
        scroll_ = std::clamp(scroll_ - input.scrollY * S(64.0f), 0.0f, layout_.maxScroll);
    }

    if (input.mousePressed) {
        ClearPress();
        bool pressedTab = false;
        for (int i = 0; i < 2; ++i) {
            if (layout_.tabs[i].contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::Tab, ShortcutAction::Count, i);
                pressedTab = true;
                break;
            }
        }
        bool pressedTheme = false;
        if (!pressedTab && tab_ == Tab::Appearance) {
            for (int i = 0; i < 3; ++i) {
                if (layout_.themeOptions[i].w > 1.0f &&
                    layout_.themeOptions[i].contains(input.mouseX, input.mouseY)) {
                    SetPress(PressKind::ThemeOption, ShortcutAction::Count, i);
                    pressedTheme = true;
                    break;
                }
            }
        }
        if (pressedTab || pressedTheme) {
            // Handled above.
        } else if (tab_ == Tab::Shortcuts &&
                   layout_.restoreButton.contains(input.mouseX, input.mouseY)) {
            SetPress(PressKind::RestoreDefaults);
        } else if (tab_ == Tab::Shortcuts &&
                   layout_.listViewport.contains(input.mouseX, input.mouseY)) {
            for (int i = 0; i < kShortcutActionCount; ++i) {
                if (layout_.shortcutButtons[i].contains(input.mouseX, input.mouseY)) {
                    SetPress(PressKind::ShortcutBinding, static_cast<ShortcutAction>(i));
                    break;
                }
            }
        }
    }

    if (input.mouseReleased) {
        if (IsPressed(PressKind::Tab) && press_.index >= 0 && press_.index < 2 &&
            layout_.tabs[press_.index].contains(input.mouseX, input.mouseY)) {
            SetTab(press_.index == 0 ? Tab::Appearance : Tab::Shortcuts);
        } else if (IsPressed(PressKind::ThemeOption) && press_.index >= 0 &&
            press_.index < 3 &&
            layout_.themeOptions[press_.index].contains(input.mouseX, input.mouseY)) {
            const ThemeMode mode = static_cast<ThemeMode>(press_.index);
            captureAction_ = -1;
            settingsMessage_.clear();
            if (themeMode_ != mode) {
                themeMode_ = mode;
                if (onThemeModeChanged) {
                    onThemeModeChanged(mode);
                }
            }
        } else if (IsPressed(PressKind::RestoreDefaults) &&
            layout_.restoreButton.contains(input.mouseX, input.mouseY)) {
            shortcuts_.ResetDefaults();
            captureAction_ = -1;
            settingsMessage_.clear();
            SaveShortcuts();
        } else if (IsPressed(PressKind::ShortcutBinding) &&
                   press_.action != ShortcutAction::Count) {
            const int index = ShortcutIndex(press_.action);
            if (index >= 0 &&
                layout_.shortcutButtons[index].contains(input.mouseX, input.mouseY)) {
                captureAction_ = index;
                settingsMessage_.clear();
            }
        }
        ClearPress();
    }
}

void SettingsPage::ComputeLayout() {
    Layout layout;
    layout.scale = scale_;
    layout.width = width_;
    layout.height = height_;

    const float sidebarWidth =
        std::clamp(width_ * 0.24f, S(160.0f), S(200.0f));
    layout.sidebar = {0.0f, 0.0f, sidebarWidth, height_};
    layout.sidebarTitle = {S(22.0f), S(20.0f), std::max(0.0f, sidebarWidth - S(44.0f)),
                           S(30.0f)};
    for (int i = 0; i < 2; ++i) {
        layout.tabs[i] = {S(12.0f), S(64.0f) + static_cast<float>(i) * S(46.0f),
                          std::max(0.0f, sidebarWidth - S(24.0f)), S(40.0f)};
    }

    const float contentX = sidebarWidth + S(28.0f);
    const float contentRight = width_ - S(28.0f);
    const float contentWidth = std::max(0.0f, contentRight - contentX);
    layout.content = {contentX, S(22.0f), contentWidth,
                      std::max(0.0f, height_ - S(22.0f))};
    if (tab_ == Tab::Appearance) {
        layout.appearanceHeading = {contentX, S(22.0f), contentWidth, S(24.0f)};
        layout.appearanceHint = {contentX, layout.appearanceHeading.bottom() + S(2.0f),
                                 contentWidth, S(18.0f)};
        const float themeGap = S(8.0f);
        const float themeWidth = std::max(S(72.0f),
                                          (contentWidth - themeGap * 2.0f) / 3.0f);
        const float themeY = layout.appearanceHint.bottom() + S(14.0f);
        for (int i = 0; i < 3; ++i) {
            layout.themeOptions[i] = {
                contentX + static_cast<float>(i) * (themeWidth + themeGap), themeY,
                themeWidth, S(44.0f)};
        }
    } else {
        layout.heading = {contentX, S(22.0f), contentWidth, S(24.0f)};
        layout.hint = {contentX, layout.heading.bottom() + S(2.0f), contentWidth,
                       S(18.0f)};
        const float restoreWidth = S(116.0f);
        const float restoreHeight = S(38.0f);
        layout.restoreButton = {contentRight - restoreWidth,
                                height_ - S(20.0f) - restoreHeight, restoreWidth,
                                restoreHeight};

        const float listTop = layout.hint.bottom() + S(10.0f);
        const float listBottom = layout.restoreButton.y - S(16.0f);
        const float available = std::max(0.0f, listBottom - listTop);
        const float rowHeight = S(34.0f);
        const float headerHeight = S(28.0f);
        const float buttonWidth =
            std::min(S(170.0f), std::max(S(96.0f), contentWidth * 0.42f));
        const float buttonHeight =
            std::min(S(30.0f), std::max(S(22.0f), rowHeight - S(6.0f)));
        float contentHeight = 0.0f;
        for (int cat = 0; cat < kShortcutCategoryCount; ++cat) {
            contentHeight += headerHeight;
            for (int i = 0; i < kShortcutActionCount; ++i) {
                if (static_cast<int>(
                        ShortcutActionCategory(static_cast<ShortcutAction>(i))) == cat) {
                    contentHeight += rowHeight;
                }
            }
        }
        layout.listViewport = {contentX, listTop, contentWidth, available};
        layout.maxScroll = std::max(0.0f, contentHeight - available);
        scroll_ = std::clamp(scroll_, 0.0f, layout.maxScroll);

        int lastCategory = -1;
        float cursor = 0.0f;
        for (int i = 0; i < kShortcutActionCount; ++i) {
            const ShortcutCategory category =
                ShortcutActionCategory(static_cast<ShortcutAction>(i));
            const int categoryIndex = static_cast<int>(category);
            if (categoryIndex != lastCategory) {
                layout.categoryHeaders[categoryIndex] = {
                    contentX, listTop + cursor - scroll_, contentWidth, headerHeight};
                cursor += headerHeight;
                lastCategory = categoryIndex;
            }
            const float rowY = listTop + cursor - scroll_;
            layout.shortcutRows[i] = {contentX, rowY, contentWidth, rowHeight};
            layout.shortcutButtons[i] = {contentRight - buttonWidth,
                                         rowY + (rowHeight - buttonHeight) * 0.5f,
                                         buttonWidth, buttonHeight};
            cursor += rowHeight;
        }
    }

    layout_ = layout;
}

CursorType SettingsPage::Update(const UiInput& input) {
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;

    ComputeLayout();
    HandleInput(input);
    ComputeLayout();
    UpdateCursor();
    return cursor_;
}

void SettingsPage::UpdateCursor() {
    cursor_ = CursorType::Arrow;
    for (const Rect& tab : layout_.tabs) {
        if (tab.w > 1.0f && tab.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
    }
    if (tab_ == Tab::Appearance) {
        for (const Rect& option : layout_.themeOptions) {
            if (option.w > 1.0f && option.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        return;
    }
    if (layout_.restoreButton.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (layout_.listViewport.contains(mouseX_, mouseY_)) {
        for (const Rect& button : layout_.shortcutButtons) {
            if (button.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
    }
}

void SettingsPage::Draw(DrawList& drawList) {
    ComputeLayout();

    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.contentBg);
    drawList.AddRect(layout_.sidebar, theme_.navBg);

    const float line = std::max(1.0f, S(1.0f));
    drawList.AddRect({layout_.sidebar.right() - line, 0.0f, line, height_}, theme_.divider);

    const int sidebarTitlePx = Px(18.0f);
    drawList.AddText(fonts_, layout_.sidebarTitle.x,
                     BaselineInRect(layout_.sidebarTitle, kFaceBold, sidebarTitlePx), "设置",
                     kFaceBold, sidebarTitlePx, theme_.text);

    const int tabPx = Px(14.0f);
    const char* tabLabels[2] = {"外观", "快捷键"};
    for (int i = 0; i < 2; ++i) {
        const bool selected = (i == 0) == (tab_ == Tab::Appearance);
        const bool hovered = layout_.tabs[i].contains(mouseX_, mouseY_);
        if (selected || hovered) {
            drawList.AddRoundedRect(layout_.tabs[i], S(8.0f),
                                    selected ? theme_.navSelectedBg : theme_.menuHover);
        }
        drawList.AddText(fonts_, layout_.tabs[i].x + S(18.0f),
                         BaselineInRect(layout_.tabs[i], kFaceRegular, tabPx), tabLabels[i],
                         kFaceRegular, tabPx,
                         selected ? theme_.navSelectedText : theme_.textDim);
    }

    const int headingPx = Px(15.0f);
    if (tab_ == Tab::Appearance) {
    drawList.AddText(fonts_, layout_.appearanceHeading.x,
                     BaselineInRect(layout_.appearanceHeading, kFaceBold, headingPx), "外观",
                     kFaceBold, headingPx, theme_.text);
    const int appearanceHintPx = Px(12.0f);
    drawList.AddText(fonts_, layout_.appearanceHint.x,
                     BaselineInRect(layout_.appearanceHint, kFaceRegular, appearanceHintPx),
                     "主题颜色", kFaceRegular, appearanceHintPx, theme_.textFaint);

    const ThemeMode modes[3] = {ThemeMode::System, ThemeMode::Light, ThemeMode::Dark};
    for (int i = 0; i < 3; ++i) {
        const Rect& option = layout_.themeOptions[i];
        if (option.w <= 1.0f) {
            continue;
        }
        const ThemeMode mode = modes[i];
        const bool selected = themeMode_ == mode;
        const bool hovered = option.contains(mouseX_, mouseY_);
        const bool pressed = IsPressed(PressKind::ThemeOption, ShortcutAction::Count, i);
        Color background = hovered ? theme_.menuHover : theme_.fieldBg;
        Color border = theme_.fieldBorder;
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.20f : 0.12f);
            border = theme_.accent;
        }
        if (pressed) {
            background = Mix(background, theme_.accent, 0.18f);
        }
        drawList.AddRoundedRect(option, S(8.0f), background);
        drawList.AddRoundedRectOutline(option, S(8.0f),
                                       selected ? std::max(1.5f, S(1.5f)) : std::max(1.0f, S(1.0f)),
                                       border);
        // Appearance swatch: two halves for 跟随系统, solid for light / dark.
        const float swatch = S(13.0f);
        const Rect swatchRect{option.x + S(12.0f), option.y + (option.h - swatch) * 0.5f, swatch,
                              swatch};
        if (mode != ThemeMode::Dark) {
            drawList.AddRect({swatchRect.x, swatchRect.y, swatchRect.w * (mode == ThemeMode::System ? 0.5f : 1.0f),
                              swatchRect.h},
                             Hex(0xF4F5F8));
        }
        if (mode != ThemeMode::Light) {
            drawList.AddRect({swatchRect.x + (mode == ThemeMode::System ? swatchRect.w * 0.5f : 0.0f),
                              swatchRect.y, swatchRect.w * (mode == ThemeMode::System ? 0.5f : 1.0f),
                              swatchRect.h},
                             Hex(0x202027));
        }
        drawList.AddRoundedRectOutline(swatchRect, S(3.5f), std::max(1.0f, S(1.0f)),
                                       WithAlpha(theme_.textDim, 190));
        const float labelX = swatchRect.right() + S(8.0f);
        const float labelWidth = std::max(0.0f, option.right() - S(8.0f) - labelX);
        const int labelPx = Px(13.0f);
        drawList.AddTextEllipsized(fonts_, labelX,
                                   BaselineInRect(option, kFaceRegular, labelPx),
                                   ThemeModeLabel(mode), kFaceRegular, labelPx,
                                   selected ? theme_.text : theme_.textDim, labelWidth);
    }
    } else {
    drawList.AddText(fonts_, layout_.heading.x,
                     BaselineInRect(layout_.heading, kFaceBold, headingPx), "快捷键",
                     kFaceBold, headingPx, theme_.text);

    const int hintPx = Px(12.0f);
    std::string hint = "点击右侧按键可重新绑定快捷键";
    Color hintColor = theme_.textFaint;
    if (captureAction_ >= 0) {
        hint = "按下新的快捷键，按 Esc 取消";
        hintColor = theme_.accent;
    } else if (!settingsMessage_.empty()) {
        hint = settingsMessage_;
        hintColor = theme_.danger;
    }
    drawList.AddTextEllipsized(fonts_, layout_.hint.x,
                               BaselineInRect(layout_.hint, kFaceRegular, hintPx), hint,
                               kFaceRegular, hintPx, hintColor, layout_.hint.w);

    const int labelPx = Px(14.0f);
    const int keyPx = Px(13.0f);
    const int categoryPx = Px(12.0f);
    drawList.SetScissor(layout_.listViewport);
    int lastCategory = -1;
    for (int i = 0; i < kShortcutActionCount; ++i) {
        const auto action = static_cast<ShortcutAction>(i);
        const ShortcutCategory category = ShortcutActionCategory(action);
        const int categoryIndex = static_cast<int>(category);
        if (categoryIndex != lastCategory) {
            const Rect& header = layout_.categoryHeaders[categoryIndex];
            drawList.AddText(fonts_, header.x + S(2.0f),
                             BaselineInRect(header, kFaceBold, categoryPx),
                             ShortcutCategoryLabel(category), kFaceBold, categoryPx,
                             theme_.textDim);
            lastCategory = categoryIndex;
        }
        const Rect& row = layout_.shortcutRows[i];
        const Rect& button = layout_.shortcutButtons[i];
        if (row.bottom() < layout_.listViewport.y ||
            row.y > layout_.listViewport.bottom()) {
            continue;
        }

        const float labelX = row.x + S(2.0f);
        const float labelWidth = std::max(0.0f, button.x - S(12.0f) - labelX);
        drawList.AddTextEllipsized(fonts_, labelX,
                                   BaselineInRect(row, kFaceRegular, labelPx),
                                   ShortcutActionLabel(action), kFaceRegular, labelPx,
                                   theme_.text, labelWidth);

        const bool capturing = captureAction_ == i;
        const bool hover = !capturing && button.contains(mouseX_, mouseY_);
        const bool pressed = IsPressed(PressKind::ShortcutBinding, action);
        Color background = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        if (capturing) {
            background = Mix(theme_.fieldBg, theme_.accent, 0.18f);
            border = theme_.accent;
        } else if (pressed) {
            background = theme_.fieldBorder;
            border = Mix(theme_.fieldBorder, theme_.text, 0.30f);
        } else if (hover) {
            background = theme_.menuHover;
            border = Mix(theme_.fieldBorder, theme_.text, 0.25f);
        }
        drawList.AddRoundedRect(button, S(8.0f), background);
        drawList.AddRoundedRectOutline(
            button, S(8.0f), capturing ? std::max(1.5f, S(1.6f)) : std::max(1.0f, S(1.0f)),
            border);

        const std::string text =
            capturing ? "按下快捷键…" : shortcuts_.Display(action);
        const Color textColor = capturing ? theme_.accent : theme_.text;
        const float textWidth = fonts_.Measure(text, kFaceRegular, keyPx);
        const float available = std::max(0.0f, button.w - S(16.0f));
        const float textX = button.center().x - std::min(textWidth, available) * 0.5f;
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(button, kFaceRegular, keyPx), text,
                                   kFaceRegular, keyPx, textColor, available);

        if (i + 1 < kShortcutActionCount &&
            ShortcutActionCategory(static_cast<ShortcutAction>(i + 1)) == category) {
            drawList.AddRect({row.x, row.bottom() - line, row.w, line},
                             WithAlpha(theme_.rowSeparator, 255));
        }
    }
    drawList.ResetScissor();

    if (layout_.maxScroll > 0.0f) {
        const float trackWidth = S(6.0f);
        const float trackX = layout_.listViewport.right() - S(2.0f) - trackWidth;
        const float trackY = layout_.listViewport.y + S(2.0f);
        const float trackHeight = std::max(0.0f, layout_.listViewport.h - S(4.0f));
        const float contentHeight = layout_.listViewport.h + layout_.maxScroll;
        const float thumbHeight =
            std::max(S(28.0f), trackHeight * (layout_.listViewport.h /
                                              std::max(contentHeight, 1.0f)));
        const float travel = std::max(0.0f, trackHeight - thumbHeight);
        const float thumbY =
            trackY + travel * std::clamp(scroll_ / layout_.maxScroll, 0.0f, 1.0f);
        if (trackHeight > 0.0f) {
            drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight},
                                    trackWidth * 0.5f, WithAlpha(theme_.divider, 150));
            drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight},
                                    trackWidth * 0.5f, theme_.textDim);
        }
    }

    const bool restoreHover = layout_.restoreButton.contains(mouseX_, mouseY_);
    const bool restorePressed = IsPressed(PressKind::RestoreDefaults);
    Color restoreBackground = theme_.fieldBg;
    Color restoreBorder = theme_.fieldBorder;
    if (restorePressed) {
        restoreBackground = theme_.fieldBorder;
    } else if (restoreHover) {
        restoreBackground = theme_.menuHover;
        restoreBorder = Mix(theme_.fieldBorder, theme_.text, 0.25f);
    }
    drawList.AddRoundedRect(layout_.restoreButton, S(9.0f), restoreBackground);
    drawList.AddRoundedRectOutline(layout_.restoreButton, S(9.0f),
                                   std::max(1.0f, S(1.0f)), restoreBorder);
    const int restorePx = Px(14.0f);
    const float restoreTextWidth = fonts_.Measure("恢复默认", kFaceRegular, restorePx);
    drawList.AddText(fonts_,
                     layout_.restoreButton.center().x - restoreTextWidth * 0.5f,
                     BaselineInRect(layout_.restoreButton, kFaceRegular, restorePx),
                     "恢复默认", kFaceRegular, restorePx, theme_.text);
    }
}

} // namespace intro
