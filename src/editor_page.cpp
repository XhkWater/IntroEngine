#include "editor_page.h"

#include "draw.h"
#include "font.h"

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

struct MenuEntry {
    const char* label;
    ShortcutAction action = ShortcutAction::Count; // Count means no shortcut.
};

struct MenuSpec {
    const char* title;
    const MenuEntry* entries;
    int count;
};

const MenuEntry kFileEntries[] = {
    {"添加", ShortcutAction::Add},
    {"打开", ShortcutAction::Open},
    {"保存", ShortcutAction::Save},
    {"另存为", ShortcutAction::SaveAs},
};

const MenuEntry kEditEntries[] = {
    {"重做历史", ShortcutAction::Count},
    {"搜索", ShortcutAction::Search},
    {"个性设置", ShortcutAction::Settings},
};

const MenuEntry kRunEntries[] = {
    {"编译", ShortcutAction::Compile},
    {"运行", ShortcutAction::Run},
};

const MenuEntry kProjectEntries[] = {
    {"项目设置", ShortcutAction::Count},
};

const MenuEntry kViewEntries[] = {
    {"文件资源管理器", ShortcutAction::Count},
    {"代码编辑器", ShortcutAction::Count},
    {"场景编辑器", ShortcutAction::Count},
};

const MenuSpec kMenus[5] = {
    {"文件", kFileEntries, 4},
    {"编辑", kEditEntries, 3},
    {"运行", kRunEntries, 2},
    {"项目", kProjectEntries, 1},
    {"视图", kViewEntries, 3},
};

constexpr int kMenuCount = 5;

constexpr float kMenuOpenSeconds = 0.16f;
constexpr float kMenuCloseSeconds = 0.13f;
constexpr float kMenuHoverSeconds = 0.08f;

} // namespace

EditorPage::EditorPage(FontAtlas& fonts, std::filesystem::path settingsPath)
    : fonts_(fonts), workspace_(fonts), settingsPath_(std::move(settingsPath)) {
    if (!settingsPath_.empty()) {
        shortcuts_.Load(settingsPath_);
        if (!settingsPath_.parent_path().empty()) {
            workspace_.SetPreferencesPath(settingsPath_.parent_path() / L"explorer.json");
        }
    }
}

void EditorPage::SetViewport(float width, float height, float scale) {
    width_ = std::max(1.0f, width);
    height_ = std::max(1.0f, height);
    scale_ = std::max(0.5f, scale);
    workspace_.SetViewport(width_, height_, scale_);
}

void EditorPage::SetTheme(const Theme& theme) {
    theme_ = theme;
    workspace_.SetTheme(theme_);
}

void EditorPage::SetProjectRoot(const std::filesystem::path& root) {
    workspace_.SetProjectRoot(root);
}

float EditorPage::S(float value) const { return std::round(value * scale_); }

int EditorPage::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float EditorPage::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

void EditorPage::PreloadFonts() {
    const float dips[] = {12.0f, 14.0f};
    for (float dip : dips) {
        const int px = Px(dip);
        fonts_.PrebakeAscii(kFaceRegular, px);
        fonts_.PrebakeAscii(kFaceBold, px);
    }
    workspace_.PreloadFonts();
}

void EditorPage::SetPress(PressKind kind, int menu, int index) {
    press_.kind = kind;
    press_.menu = menu;
    press_.index = index;
}

void EditorPage::ClearPress() { press_ = PressState{}; }

bool EditorPage::IsPressed(PressKind kind, int menu, int index) const {
    if (press_.kind != kind) {
        return false;
    }
    if (menu >= 0 && press_.menu != menu) {
        return false;
    }
    if (index >= 0 && press_.index != index) {
        return false;
    }
    return true;
}

void EditorPage::OpenMenu(int menu) {
    if (menu < 0 || menu >= kMenuCount) {
        return;
    }
    workspace_.DismissActionMenu();
    openMenu_ = menu;
    if (shownMenu_ != menu) {
        shownMenu_ = menu;
        menuAnim_ = 0.0f;
    }
    ClearPress();
    ComputeLayout();
}

void EditorPage::CloseMenu() {
    openMenu_ = -1;
    ClearPress();
}

void EditorPage::OpenMenuForPreview(int menu) {
    OpenMenu(menu);
    if (menu >= 0 && menu < kMenuCount) {
        shownMenu_ = menu;
        menuAnim_ = 1.0f;
        for (int i = 0; i < kMenuCount; ++i) {
            titleHover_[i] = i == menu ? 1.0f : 0.0f;
        }
        for (int m = 0; m < kMenuCount; ++m) {
            for (int i = 0; i < 6; ++i) {
                itemHover_[m][i] = 0.0f;
            }
        }
        hasAnimTime_ = false;
    }
}

void EditorPage::CloseTransientForPreview() {
    CloseMenu();
    shownMenu_ = -1;
    menuAnim_ = 0.0f;
    for (int i = 0; i < kMenuCount; ++i) {
        titleHover_[i] = 0.0f;
        for (int item = 0; item < 6; ++item) {
            itemHover_[i][item] = 0.0f;
        }
    }
    hasAnimTime_ = false;
}

void EditorPage::AdvanceAnimations(const UiInput& input) {
    float dt = 0.0f;
    if (!hasAnimTime_) {
        dt = 0.25f;
        hasAnimTime_ = true;
    } else {
        dt = static_cast<float>(std::clamp(input.time - lastAnimTime_, 0.0, 0.25));
    }
    lastAnimTime_ = input.time;

    if (openMenu_ >= 0) {
        if (shownMenu_ != openMenu_) {
            shownMenu_ = openMenu_;
            menuAnim_ = 0.0f;
        }
        menuAnim_ = Approach(menuAnim_, 1.0f, dt, kMenuOpenSeconds);
    } else {
        menuAnim_ = Approach(menuAnim_, 0.0f, dt, kMenuCloseSeconds);
        if (menuAnim_ <= 0.001f) {
            menuAnim_ = 0.0f;
            shownMenu_ = -1;
        }
    }

    for (int i = 0; i < kMenuCount; ++i) {
        const bool overTitle = layout_.menuTitles[i].contains(mouseX_, mouseY_);
        const float target =
            (openMenu_ == i || IsPressed(PressKind::MenuTitle, i) || overTitle) ? 1.0f : 0.0f;
        titleHover_[i] = Approach(titleHover_[i], target, dt, kMenuHoverSeconds);
    }
    for (int menu = 0; menu < kMenuCount; ++menu) {
        for (int item = 0; item < 6; ++item) {
            const bool hovered = menu == openMenu_ && item < layout_.menuItemCount[menu] &&
                                 layout_.menuItems[menu][item].contains(mouseX_, mouseY_);
            itemHover_[menu][item] = Approach(itemHover_[menu][item], hovered ? 1.0f : 0.0f, dt,
                                              kMenuHoverSeconds);
        }
    }
}

void EditorPage::ResetWorkspaceForPreview() { workspace_.ResetPanelsForPreview(); }

Rect EditorPage::MenuTitleRect(int menu) const {
    if (menu < 0 || menu >= kMenuCount) {
        return {};
    }
    return layout_.menuTitles[menu];
}

Rect EditorPage::MenuItemRect(int menu, int item) const {
    if (menu < 0 || menu >= kMenuCount || item < 0 || item >= layout_.menuItemCount[menu]) {
        return {};
    }
    return layout_.menuItems[menu][item];
}

bool EditorPage::MatchesShortcut(const UiInput& input, const KeyBinding& binding) const {
    if (!binding.Valid()) {
        return false;
    }
    return input.ctrl == binding.ctrl && input.shift == binding.shift &&
           input.alt == binding.alt && ContainsKey(input, binding.key);
}

void EditorPage::HandleMainInput(const UiInput& input) {
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::Add))) {
        if (onOpenAdd) {
            onOpenAdd();
        }
        return;
    }

    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::Settings))) {
        if (onOpenSettings) {
            onOpenSettings();
        }
        return;
    }

    if (input.mousePressed) {
        ClearPress();
        for (int i = 0; i < kMenuCount; ++i) {
            if (layout_.menuTitles[i].contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::MenuTitle, i);
                break;
            }
        }
    }

    if (input.mouseReleased) {
        if (IsPressed(PressKind::MenuTitle) && press_.menu >= 0 &&
            press_.menu < kMenuCount &&
            layout_.menuTitles[press_.menu].contains(input.mouseX, input.mouseY)) {
            if (openMenu_ != press_.menu) {
                openMenu_ = press_.menu;
                if (shownMenu_ != press_.menu) {
                    shownMenu_ = press_.menu;
                    menuAnim_ = 0.0f;
                }
            }
        }
        ClearPress();
    }
}

void EditorPage::HandleMenuInput(const UiInput& input) {
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::Add))) {
        CloseMenu();
        if (onOpenAdd) {
            onOpenAdd();
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseMenu();
        return;
    }

    // While a menu is open, moving over another title switches menus. Do not
    // switch on the press/release frame so clicking another title keeps that
    // menu open instead of treating it as a toggle on the hovered menu.
    if (press_.kind == PressKind::None && !input.mousePressed && !input.mouseReleased) {
        for (int i = 0; i < kMenuCount; ++i) {
            if (layout_.menuTitles[i].contains(input.mouseX, input.mouseY)) {
                if (openMenu_ != i) {
                    openMenu_ = i;
                    if (shownMenu_ != i) {
                        shownMenu_ = i;
                        menuAnim_ = 0.0f;
                    }
                    ComputeLayout();
                }
                break;
            }
        }
    }

    if (input.mousePressed) {
        ClearPress();
        bool handled = false;
        for (int i = 0; i < kMenuCount; ++i) {
            if (layout_.menuTitles[i].contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::MenuTitle, i);
                handled = true;
                break;
            }
        }
        if (!handled && openMenu_ >= 0) {
            const int count = layout_.menuItemCount[openMenu_];
            for (int i = 0; i < count; ++i) {
                if (layout_.menuItems[openMenu_][i].contains(input.mouseX, input.mouseY)) {
                    SetPress(PressKind::MenuItem, openMenu_, i);
                    handled = true;
                    break;
                }
            }
        }
        if (!handled) {
            SetPress(PressKind::PopupDismiss);
        }
    }

    if (input.mouseReleased) {
        if (IsPressed(PressKind::MenuTitle) && press_.menu >= 0 &&
            press_.menu < kMenuCount &&
            layout_.menuTitles[press_.menu].contains(input.mouseX, input.mouseY)) {
            if (openMenu_ == press_.menu) {
                CloseMenu();
            } else {
                openMenu_ = press_.menu;
                if (shownMenu_ != press_.menu) {
                    shownMenu_ = press_.menu;
                    menuAnim_ = 0.0f;
                }
                ClearPress();
                ComputeLayout();
            }
            return;
        }
        if (IsPressed(PressKind::MenuItem) && press_.menu == openMenu_ &&
            openMenu_ >= 0) {
            const int menu = openMenu_;
            const int index = press_.index;
            if (index >= 0 && index < kMenus[menu].count &&
                layout_.menuItems[menu][index].contains(input.mouseX, input.mouseY)) {
                CloseMenu();
                ExecuteMenuItem(menu, index);
                return;
            }
        }
        if (IsPressed(PressKind::PopupDismiss)) {
            CloseMenu();
            return;
        }
        ClearPress();
    }
}

void EditorPage::ExecuteMenuItem(int menu, int index) {
    if (menu == 0 && index == 0) {
        if (onOpenAdd) {
            onOpenAdd();
        }
        return;
    }
    if (menu == 1 && index == 2) {
        if (onOpenSettings) {
            onOpenSettings();
        }
        return;
    }
    if (menu != 4) {
        return;
    }
    switch (index) {
    case 0:
        workspace_.OpenPanel(PanelType::FileExplorer);
        break;
    case 1:
        workspace_.OpenPanel(PanelType::CodeEditor);
        break;
    case 2:
        workspace_.OpenPanel(PanelType::SceneEditor);
        break;
    default:
        break;
    }
}

void EditorPage::ComputeLayout() {
    Layout layout;
    layout.scale = scale_;
    layout.width = width_;
    layout.height = height_;

    const float barHeight = S(kEditorMenuBarHeight);
    layout.menuBar = {0.0f, 0.0f, width_, barHeight};

    const int titlePx = Px(14.0f);
    const float titleHeight = S(28.0f);
    const float titleY = (barHeight - titleHeight) * 0.5f;
    float titleX = S(10.0f);
    for (int i = 0; i < kMenuCount; ++i) {
        const float textWidth = fonts_.Measure(kMenus[i].title, kFaceRegular, titlePx);
        const float itemWidth = textWidth + S(24.0f);
        layout.menuTitles[i] = {titleX, titleY, itemWidth, titleHeight};
        titleX += itemWidth + S(2.0f);
    }

    const int itemLabelPx = Px(14.0f);
    const int itemShortcutPx = Px(12.0f);
    const float itemHeight = S(34.0f);
    const float menuPadding = S(6.0f);
    for (int menu = 0; menu < kMenuCount; ++menu) {
        const MenuSpec& spec = kMenus[menu];
        layout.menuItemCount[menu] = spec.count;
        float maxLabel = 0.0f;
        float maxShortcut = 0.0f;
        for (int i = 0; i < spec.count; ++i) {
            maxLabel = std::max(
                maxLabel, fonts_.Measure(spec.entries[i].label, kFaceRegular, itemLabelPx));
            if (spec.entries[i].action != ShortcutAction::Count) {
                const std::string shortcut = shortcuts_.Display(spec.entries[i].action);
                maxShortcut = std::max(
                    maxShortcut, fonts_.Measure(shortcut, kFaceRegular, itemShortcutPx));
            }
        }
        float contentWidth = maxLabel;
        if (maxShortcut > 0.0f) {
            contentWidth += S(20.0f) + maxShortcut;
        }
        const float menuWidth =
            std::max(S(220.0f), contentWidth + S(14.0f) + S(12.0f) + menuPadding * 2.0f);
        float menuX = layout.menuTitles[menu].x;
        const float maxX = std::max(S(8.0f), width_ - menuWidth - S(8.0f));
        menuX = std::clamp(menuX, S(8.0f), maxX);
        const float menuY = barHeight + S(2.0f);
        const float menuHeight =
            itemHeight * static_cast<float>(spec.count) + menuPadding * 2.0f;
        layout.menuDropdown[menu] = {menuX, menuY, menuWidth, menuHeight};
        for (int i = 0; i < spec.count; ++i) {
            layout.menuItems[menu][i] = {
                menuX + menuPadding,
                menuY + menuPadding + itemHeight * static_cast<float>(i),
                menuWidth - menuPadding * 2.0f,
                itemHeight,
            };
        }
    }

    layout_ = layout;
}

CursorType EditorPage::Update(const UiInput& input) {
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;

    ComputeLayout();
    AdvanceAnimations(input);

    if (openMenu_ >= 0) {
        HandleMenuInput(input);
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }

    if (workspace_.ModalOpen() || workspace_.InlineEditActive()) {
        workspaceCursor_ = workspace_.Update(input);
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }

    HandleMainInput(input);
    workspaceCursor_ = workspace_.Update(input);
    ComputeLayout();
    UpdateCursor();
    return cursor_;
}

void EditorPage::UpdateCursor() {
    cursor_ = CursorType::Arrow;
    if (openMenu_ < 0 && (workspace_.ModalOpen() || workspace_.InlineEditActive())) {
        cursor_ = workspaceCursor_;
        return;
    }
    if (openMenu_ >= 0) {
        for (int i = 0; i < kMenuCount; ++i) {
            if (layout_.menuTitles[i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        for (int i = 0; i < layout_.menuItemCount[openMenu_]; ++i) {
            if (layout_.menuItems[openMenu_][i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        return;
    }
    for (int i = 0; i < kMenuCount; ++i) {
        if (layout_.menuTitles[i].contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
    }
    cursor_ = workspaceCursor_;
}

void EditorPage::Draw(DrawList& drawList) {
    ComputeLayout();

    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.editorBg);
    workspace_.Draw(drawList);
    DrawMenuBar(drawList);
    if (shownMenu_ >= 0 && menuAnim_ > 0.001f) {
        DrawMenuDropdown(drawList, shownMenu_);
    }
}

void EditorPage::DrawMenuBar(DrawList& drawList) {
    drawList.AddRect(layout_.menuBar, theme_.navBg);
    drawList.AddRect({0.0f, layout_.menuBar.bottom() - std::max(1.0f, S(1.0f)), width_,
                      std::max(1.0f, S(1.0f))},
                     theme_.divider);

    const int titlePx = Px(14.0f);
    for (int i = 0; i < kMenuCount; ++i) {
        const Rect& title = layout_.menuTitles[i];
        const bool pressed = IsPressed(PressKind::MenuTitle, i);
        const float hover = EaseOutCubic(titleHover_[i]);
        if (hover > 0.001f) {
            const Color background =
                pressed ? Mix(theme_.navHover, theme_.accent, 0.16f) : theme_.menuHover;
            drawList.AddRoundedRect(title, S(7.0f), WithOpacity(background, hover));
        }
        const Color textColor = Mix(theme_.textDim, theme_.text, pressed ? 1.0f : hover);
        drawList.AddText(fonts_, title.x + S(12.0f),
                         BaselineInRect(title, kFaceRegular, titlePx), kMenus[i].title,
                         kFaceRegular, titlePx, textColor);
    }
}

void EditorPage::DrawMenuDropdown(DrawList& drawList, int menu) {
    if (menu < 0 || menu >= kMenuCount) {
        return;
    }
    const float alpha = EaseOutCubic(menuAnim_);
    if (alpha <= 0.001f) {
        return;
    }
    const float slide = (1.0f - alpha) * S(10.0f);
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    Rect dropdown = layout_.menuDropdown[menu];
    dropdown.y -= slide;
    drawList.AddRoundedRect({dropdown.x + S(2.0f), dropdown.y + S(7.0f), dropdown.w,
                             dropdown.h},
                            radius, WithOpacity(WithAlpha(theme_.shadow, 75), alpha));
    drawList.AddRoundedRect(dropdown, radius, WithOpacity(theme_.menuBg, alpha));
    drawList.AddRoundedRectOutline(dropdown, radius, border, WithOpacity(theme_.menuBorder, alpha));

    const MenuSpec& spec = kMenus[menu];
    const int labelPx = Px(14.0f);
    const int shortcutPx = Px(12.0f);
    for (int i = 0; i < spec.count; ++i) {
        Rect item = layout_.menuItems[menu][i];
        item.y -= slide;
        const bool pressed = IsPressed(PressKind::MenuItem, menu, i);
        const bool hovered =
            openMenu_ >= 0 && layout_.menuItems[menu][i].contains(mouseX_, mouseY_);
        const float hover =
            pressed ? 1.0f
                    : (hovered ? EaseOutCubic(itemHover_[menu][i]) : 0.0f);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230), hover * alpha));
        }
        drawList.AddText(fonts_, item.x + S(14.0f),
                         BaselineInRect(item, kFaceRegular, labelPx),
                         spec.entries[i].label, kFaceRegular, labelPx,
                         WithOpacity(theme_.text, alpha));
        if (spec.entries[i].action != ShortcutAction::Count) {
            const std::string shortcut = shortcuts_.Display(spec.entries[i].action);
            const float shortcutWidth = fonts_.Measure(shortcut, kFaceRegular, shortcutPx);
            drawList.AddText(fonts_, item.right() - S(12.0f) - shortcutWidth,
                             BaselineInRect(item, kFaceRegular, shortcutPx), shortcut,
                             kFaceRegular, shortcutPx, WithOpacity(theme_.textDim, alpha));
        }
    }
}

} // namespace intro
