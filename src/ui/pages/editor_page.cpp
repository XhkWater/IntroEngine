#include "ui/pages/editor_page.h"

#include "plugin/plugin_manager.h"
#include "core/i18n.h"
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

struct MenuEntry {
    const char* label;
    ShortcutAction action = ShortcutAction::Count; // Count means no shortcut.
    bool submenu = false;
};

struct MenuSpec {
    const char* title;
    const MenuEntry* entries;
    int count;
};

const MenuEntry kFileEntries[] = {
    {"添加", ShortcutAction::Add},
    {"保存", ShortcutAction::Save},
    {"打包", ShortcutAction::Count},
};

const MenuEntry kEditEntries[] = {
    {"撤销", ShortcutAction::Undo},
    {"重做", ShortcutAction::Redo},
    {"重做历史", ShortcutAction::Count, true},
    {"搜索", ShortcutAction::Search},
    {"个性设置", ShortcutAction::Settings},
    {"项目设置", ShortcutAction::Count},
};

const MenuEntry kRunEntries[] = {
    {"编译", ShortcutAction::Compile},
    {"运行", ShortcutAction::Run},
    {"渲染", ShortcutAction::Count},
    {"运行服务器", ShortcutAction::RunServer},
};

const MenuEntry kProjectEntries[] = {
    {"项目设置", ShortcutAction::Count},
};

const MenuEntry kViewEntries[] = {
    {"文件资源管理器", ShortcutAction::ViewExplorer},
    {"代码编辑器", ShortcutAction::ViewCode},
    {"场景编辑器", ShortcutAction::ViewScene},
    {"材质编辑器", ShortcutAction::ViewMaterial},
    {"终端", ShortcutAction::ViewTerminal},
};

const MenuSpec kMenus[5] = {
    {"文件", kFileEntries, 3},
    {"编辑", kEditEntries, 6},
    {"运行", kRunEntries, 4},
    {"项目", kProjectEntries, 1},
    {"视图", kViewEntries, 5},
};

constexpr float kMenuOpenSeconds = 0.16f;
constexpr float kMenuCloseSeconds = 0.13f;
constexpr float kMenuHoverSeconds = 0.08f;
constexpr float kHistoryOpenSeconds = 0.10f;
constexpr float kMenuSeparatorHeight = 9.0f;

} // namespace

EditorPage::EditorPage(FontAtlas& fonts, std::filesystem::path settingsPath)
    : fonts_(fonts), workspace_(fonts), settingsPath_(std::move(settingsPath)) {
    workspace_.SetShortcuts(&shortcuts_);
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
    if (menu < 0 || menu >= MenuCount()) {
        return;
    }
    workspace_.DismissActionMenu();
    if (openMenu_ != menu) {
        SetHistorySubmenuOpen(false);
        historyScroll_ = 0;
    }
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
    SetHistorySubmenuOpen(false);
    historyScroll_ = 0;
    ClearPress();
}

void EditorPage::SetHistorySubmenuOpen(bool open) {
    historySubmenuOpen_ = open;
    if (!open) {
        historyAnim_ = 0.0f;
        for (float& hover : historyHover_) {
            hover = 0.0f;
        }
    }
}

void EditorPage::OpenMenuForPreview(int menu) {
    OpenMenu(menu);
    if (menu >= 0 && menu < MenuCount()) {
        shownMenu_ = menu;
        menuAnim_ = 1.0f;
        for (int i = 0; i < MenuCount(); ++i) {
            titleHover_[i] = i == menu ? 1.0f : 0.0f;
        }
        for (int m = 0; m < MenuCount(); ++m) {
            for (int i = 0; i < kMaxMenuItems; ++i) {
                itemHover_[m][i] = 0.0f;
            }
        }
        historySubmenuOpen_ = false;
        historyAnim_ = 0.0f;
        historyScroll_ = 0;
        for (float& hover : historyHover_) {
            hover = 0.0f;
        }
        hasAnimTime_ = false;
    }
}

void EditorPage::CloseTransientForPreview() {
    CloseMenu();
    shownMenu_ = -1;
    menuAnim_ = 0.0f;
    for (int i = 0; i < MenuCount(); ++i) {
        titleHover_[i] = 0.0f;
        for (int item = 0; item < kMaxMenuItems; ++item) {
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

    for (int i = 0; i < MenuCount(); ++i) {
        const bool overTitle = layout_.menuTitles[i].contains(mouseX_, mouseY_);
        const float target =
            (openMenu_ == i || IsPressed(PressKind::MenuTitle, i) || overTitle) ? 1.0f : 0.0f;
        titleHover_[i] = Approach(titleHover_[i], target, dt, kMenuHoverSeconds);
    }
    for (int menu = 0; menu < MenuCount(); ++menu) {
        for (int item = 0; item < kMaxMenuItems; ++item) {
            const bool enabled = MenuItemEnabled(menu, item);
            const bool hovered = enabled && menu == openMenu_ &&
                                 item < layout_.menuItemCount[menu] &&
                                 layout_.menuItems[menu][item].contains(mouseX_, mouseY_);
            itemHover_[menu][item] = Approach(itemHover_[menu][item], hovered ? 1.0f : 0.0f, dt,
                                              kMenuHoverSeconds);
        }
    }
    const bool historyVisible = openMenu_ == 1 && historySubmenuOpen_;
    historyAnim_ = Approach(historyAnim_, historyVisible ? 1.0f : 0.0f, dt,
                            historyVisible ? kHistoryOpenSeconds : kMenuHoverSeconds);
    for (int slot = 0; slot < kMaxVisibleHistoryEntries; ++slot) {
        const bool hovered = historyVisible && slot < layout_.historyVisible &&
                             slot < layout_.historyCount &&
                             layout_.historyItems[slot].contains(mouseX_, mouseY_);
        historyHover_[slot] =
            Approach(historyHover_[slot], hovered ? 1.0f : 0.0f, dt, kMenuHoverSeconds);
    }
}

void EditorPage::ResetWorkspaceForPreview() { workspace_.ResetPanelsForPreview(); }

Rect EditorPage::MenuTitleRect(int menu) const {
    if (menu < 0 || menu >= MenuCount()) {
        return {};
    }
    return layout_.menuTitles[menu];
}

Rect EditorPage::MenuItemRect(int menu, int item) const {
    if (menu < 0 || menu >= MenuCount() || item < 0 || item >= layout_.menuItemCount[menu]) {
        return {};
    }
    return layout_.menuItems[menu][item];
}

bool EditorPage::MenuItemEnabled(int menu, int item) const {
    if (menu < 0 || menu >= MenuCount()) return false;
    const MenuView& view = menuView_[static_cast<size_t>(menu)];
    if (item < 0 || item >= static_cast<int>(view.items.size())) return false;
    const MenuItemView& row = view.items[static_cast<size_t>(item)];
    if (row.builtinMenu != 1) return true;
    const int builtin = row.builtinIndex;
    const int panelId = layout_.historyPanelId;
    if (builtin == 0) {
        return panelId >= 0 && workspace_.CanUndoSceneHistory(panelId);
    }
    if (builtin == 1) {
        return panelId >= 0 && workspace_.CanRedoSceneHistory(panelId);
    }
    if (builtin == 2) {
        return panelId >= 0 && layout_.historyCount > 0;
    }
    return true;
}

std::string EditorPage::HistoryMenuLabelAt(int index) const {
    if (index < 0 || index >= layout_.historyCount || layout_.historyPanelId < 0) {
        return {};
    }
    return workspace_.SceneHistoryLabelAt(layout_.historyPanelId, index);
}

Rect EditorPage::HistoryMenuItemRect(int index) const {
    if (index < layout_.historyFirst ||
        index >= layout_.historyFirst + layout_.historyVisible) {
        return {};
    }
    return layout_.historyItems[index - layout_.historyFirst];
}

bool EditorPage::MatchesShortcut(const UiInput& input, const KeyBinding& binding) const {
    if (!binding.Valid()) {
        return false;
    }
    return input.ctrl == binding.ctrl && input.shift == binding.shift &&
           input.alt == binding.alt && ContainsKey(input, binding.key);
}

void EditorPage::HandleMainInput(const UiInput& input) {
    for (int i = 0; i < shortcuts_.PluginShortcutCount(); ++i) {
        const PluginShortcutDef& shortcut = shortcuts_.PluginShortcutAt(i);
        if (MatchesShortcut(input, shortcut.binding)) {
            Plugins().InvokePluginShortcut(shortcut.id);
            return;
        }
    }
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

    // Run-menu commands are global shortcuts: they must work no matter which
    // panel has focus (code editor, scene view, outliner, ...).
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::Compile))) {
        workspace_.CompileProjectScriptsFromMenu();
        return;
    }
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::Run))) {
        workspace_.RunProjectScriptsFromMenu();
        return;
    }
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::RunServer))) {
        if (workspace_.HasPackagedServerPackage()) {
            workspace_.RunServerFromMenu();
        }
        return;
    }

    if (input.mousePressed) {
        ClearPress();
        for (int i = 0; i < MenuCount(); ++i) {
            if (layout_.menuTitles[i].contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::MenuTitle, i);
                break;
            }
        }
    }

    if (input.mouseReleased) {
        if (IsPressed(PressKind::MenuTitle) && press_.menu >= 0 &&
            press_.menu < MenuCount() &&
            layout_.menuTitles[press_.menu].contains(input.mouseX, input.mouseY)) {
            if (openMenu_ != press_.menu) {
                SetHistorySubmenuOpen(false);
                historyScroll_ = 0;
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
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::Compile))) {
        CloseMenu();
        workspace_.CompileProjectScriptsFromMenu();
        return;
    }
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::Run))) {
        CloseMenu();
        workspace_.RunProjectScriptsFromMenu();
        return;
    }
    if (MatchesShortcut(input, shortcuts_.Binding(ShortcutAction::RunServer))) {
        CloseMenu();
        if (workspace_.HasPackagedServerPackage()) {
            workspace_.RunServerFromMenu();
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseMenu();
        return;
    }

    const float mx = input.mouseX;
    const float my = input.mouseY;

    // While a menu is open, moving over another title switches menus. Do not
    // switch on the press/release frame so clicking another title keeps that
    // menu open instead of treating it as a toggle on the hovered menu.
    if (press_.kind == PressKind::None && !input.mousePressed && !input.mouseReleased) {
        for (int i = 0; i < MenuCount(); ++i) {
            if (layout_.menuTitles[i].contains(mx, my)) {
                if (openMenu_ != i) {
                    SetHistorySubmenuOpen(false);
                    historyScroll_ = 0;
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

    // 编辑 -> 重做历史: hovering the entry opens the timeline flyout, and
    // moving from the entry into the flyout keeps it open.
    if (openMenu_ == 1 && press_.kind == PressKind::None && !input.mousePressed &&
        !input.mouseReleased) {
        const bool overHistoryEntry =
            layout_.historyItemIndex >= 0 &&
            layout_.menuItems[1][layout_.historyItemIndex].contains(mx, my);
        const bool overHistoryFlyout = historySubmenuOpen_ && layout_.historyRect.contains(mx, my);
        if (overHistoryEntry && !historySubmenuOpen_ && layout_.historyCount > 0) {
            const int maxScroll = std::max(0, layout_.historyCount - kMaxVisibleHistoryEntries);
            historyScroll_ = std::clamp(layout_.historyCurrent - 3, 0, maxScroll);
            SetHistorySubmenuOpen(true);
            ComputeLayout();
        } else if (!overHistoryEntry && !overHistoryFlyout && historySubmenuOpen_) {
            SetHistorySubmenuOpen(false);
            historyScroll_ = 0;
        }
    }

    // The mouse wheel scrolls a timeline longer than the flyout.
    if (openMenu_ == 1 && historySubmenuOpen_ && std::fabs(input.scrollY) > 0.0001f) {
        const bool overHistoryArea =
            (layout_.historyItemIndex >= 0 &&
             layout_.menuItems[1][layout_.historyItemIndex].contains(mx, my)) ||
            layout_.historyRect.contains(mx, my);
        if (overHistoryArea && layout_.historyCount > layout_.historyVisible) {
            const int maxScroll = layout_.historyCount - layout_.historyVisible;
            const int step = input.scrollY > 0.0f ? -1 : 1;
            historyScroll_ = std::clamp(historyScroll_ + step, 0, maxScroll);
            ComputeLayout();
        }
    }

    if (input.mousePressed) {
        ClearPress();
        bool handled = false;
        for (int i = 0; i < MenuCount(); ++i) {
            if (layout_.menuTitles[i].contains(mx, my)) {
                SetPress(PressKind::MenuTitle, i);
                handled = true;
                break;
            }
        }
        if (!handled && openMenu_ >= 0) {
            if (openMenu_ == 1 && historySubmenuOpen_ && layout_.historyRect.contains(mx, my)) {
                handled = true;
                for (int slot = 0; slot < layout_.historyVisible; ++slot) {
                    const int actual = layout_.historyFirst + slot;
                    if (actual < layout_.historyCount &&
                        layout_.historyItems[slot].contains(mx, my)) {
                        SetPress(PressKind::HistoryItem, openMenu_, actual);
                        break;
                    }
                }
            } else {
                const int count = layout_.menuItemCount[openMenu_];
                for (int i = 0; i < count; ++i) {
                    if (layout_.menuItems[openMenu_][i].contains(mx, my)) {
                        if (MenuItemEnabled(openMenu_, i)) {
                            SetPress(PressKind::MenuItem, openMenu_, i);
                        }
                        handled = true;
                        break;
                    }
                }
            }
        }
        if (!handled) {
            SetPress(PressKind::PopupDismiss);
        }
    }

    if (input.mouseReleased) {
        if (IsPressed(PressKind::MenuTitle) && press_.menu >= 0 &&
            press_.menu < MenuCount() &&
            layout_.menuTitles[press_.menu].contains(mx, my)) {
            if (openMenu_ == press_.menu) {
                CloseMenu();
            } else {
                SetHistorySubmenuOpen(false);
                historyScroll_ = 0;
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
            if (index >= 0 && index < layout_.menuItemCount[menu] &&
                layout_.menuItems[menu][index].contains(mx, my) &&
                MenuItemEnabled(menu, index)) {
                if (menu == 1 && index == layout_.historyItemIndex) {
                    // Clicking the history entry pins its flyout open.
                    ClearPress();
                    if (!historySubmenuOpen_) {
                        const int maxScroll =
                            std::max(0, layout_.historyCount - kMaxVisibleHistoryEntries);
                        historyScroll_ = std::clamp(layout_.historyCurrent - 3, 0, maxScroll);
                        SetHistorySubmenuOpen(true);
                        ComputeLayout();
                    }
                    return;
                }
                CloseMenu();
                ExecuteMenuItem(menu, index);
                return;
            }
        }
        if (IsPressed(PressKind::HistoryItem) && press_.menu == openMenu_ && openMenu_ == 1) {
            const int actual = press_.index;
            const int slot = actual - layout_.historyFirst;
            if (slot >= 0 && slot < layout_.historyVisible &&
                layout_.historyItems[slot].contains(mx, my)) {
                const int panelId = layout_.historyPanelId;
                CloseMenu();
                (void)workspace_.JumpSceneHistory(panelId, actual);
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
    if (menu < 0 || menu >= MenuCount()) return;
    const MenuView& view = menuView_[static_cast<size_t>(menu)];
    if (index < 0 || index >= static_cast<int>(view.items.size())) return;
    const MenuItemView& row = view.items[static_cast<size_t>(index)];
    if (row.builtinMenu < 0) {
        Plugins().InvokeMenuItem(row.pluginMenuId, row.pluginItemId);
        return;
    }
    menu = row.builtinMenu;
    index = row.builtinIndex;
    if (menu == 0 && index == 0) {
        if (onOpenAdd) {
            onOpenAdd();
        }
        return;
    }
    if (menu == 0 && index == 2) {
        if (onOpenPackage) {
            onOpenPackage();
        }
        return;
    }
    if (menu == 0 && index == 1) {
        if (!workspace_.SaveActiveCode()) {
            (void)workspace_.SaveActiveScene();
        }
        return;
    }
    if (menu == 1) {
        const int panelId = workspace_.HistoryPanelId();
        if (index == 0) {
            (void)workspace_.UndoSceneHistory(panelId);
        } else if (index == 1) {
            (void)workspace_.RedoSceneHistory(panelId);
        } else if (index == 4) {
            if (onOpenSettings) {
                onOpenSettings();
            }
        } else if (index == 5) {
            if (onOpenProjectSettings) {
                onOpenProjectSettings();
            }
        }
        return;
    }
    if (menu == 3 && index == 0) {
        if (onOpenProjectSettings) {
            onOpenProjectSettings();
        }
        return;
    }
    if (menu == 2) {
        if (index == 0) {
            workspace_.CompileProjectScriptsFromMenu();
        } else if (index == 1) {
            workspace_.RunProjectScriptsFromMenu();
        } else if (index == 2) {
            workspace_.RenderProjectScriptsFromMenu();
        } else if (index == 3) {
            workspace_.RunServerFromMenu();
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
    case 3:
        workspace_.OpenPanel(PanelType::MaterialGraph);
        break;
    case 4:
        workspace_.OpenPanel(PanelType::Terminal);
        break;
    default:
        break;
    }
}

bool EditorPage::MenuSeparatorAfter(int menu, int index) const {
    if (menu < 0 || menu >= MenuCount()) return false;
    const auto& items = menuView_[static_cast<size_t>(menu)].items;
    if (index < 0 || index >= static_cast<int>(items.size())) return false;
    return items[static_cast<size_t>(index)].builtinMenu == 1 &&
           items[static_cast<size_t>(index)].builtinIndex == 2;
}

void EditorPage::ComputeLayout() {
    Layout layout;
    layout.scale = scale_;
    layout.width = width_;
    layout.height = height_;

    // Rebuild the menu model every layout pass: built-in menus, then menus
    // and items contributed by loaded plugins. There is no dedicated 插件 menu.
    menuView_.clear();
    const char* builtinIds[kBuiltinMenuCount] = {"file", "edit", "run", "project", "view"};
    const char* builtinLabels[kBuiltinMenuCount] = {"文件", "编辑", "运行", "项目", "视图"};
    static const char* builtinItemIds[5][6] = {
        {"add", "save", "package", nullptr, nullptr, nullptr},
        {"undo", "redo", "history", "search", "settings", "project-settings"},
        {"compile", "run", "render", "run-server", nullptr, nullptr},
        {"project-settings", nullptr, nullptr, nullptr, nullptr, nullptr},
        {"explorer", "code", "scene", "material", "terminal", nullptr},
    };
    for (int m = 0; m < kBuiltinMenuCount; ++m) {
        MenuView view;
        view.id = builtinIds[m];
        view.label = Tr(builtinLabels[m]);
        const MenuSpec& spec = kMenus[m];
        for (int i = 0; i < spec.count; ++i) {
            const char* builtinItemId = builtinItemIds[m][i];
            if (!builtinItemId || Plugins().IsMenuItemHidden(view.id, builtinItemId)) continue;
            // 运行 → 运行服务器 is only offered after a dedicated server has
            // been packaged for this project.
            if (m == 2 && i == 3 && !workspace_.HasPackagedServerPackage()) continue;
            const MenuEntry& entry = spec.entries[i];
            MenuItemView item;
            item.label = Tr(entry.label);
            item.submenu = entry.submenu;
            item.builtinMenu = m;
            item.builtinIndex = i;
            if (entry.action != ShortcutAction::Count) {
                item.shortcutText = shortcuts_.Display(entry.action);
            }
            view.items.push_back(std::move(item));
        }
        menuView_.push_back(std::move(view));
    }

    std::vector<PluginMenuInfo> pluginMenus = Plugins().Menus();
    std::stable_sort(pluginMenus.begin(), pluginMenus.end(),
                     [](const PluginMenuInfo& a, const PluginMenuInfo& b) {
                         if (a.order != b.order) return a.order < b.order;
                         return a.id < b.id;
                     });
    for (const PluginMenuInfo& menu : pluginMenus) {
        if (static_cast<int>(menuView_.size()) >= kMaxMenus) break;
        bool exists = false;
        for (const MenuView& view : menuView_) exists = exists || view.id == menu.id;
        if (exists) continue;
        MenuView view;
        view.id = menu.id;
        view.label = menu.label;
        view.plugin = true;
        menuView_.push_back(std::move(view));
    }
    std::vector<PluginMenuItemInfo> pluginItems = Plugins().MenuItems();
    std::stable_sort(pluginItems.begin(), pluginItems.end(),
                     [](const PluginMenuItemInfo& a, const PluginMenuItemInfo& b) {
                         if (a.order != b.order) return a.order < b.order;
                         return a.id < b.id;
                     });
    for (const PluginMenuItemInfo& source : pluginItems) {
        if (Plugins().IsMenuItemHidden(source.menuId, source.id)) continue;
        MenuView* target = nullptr;
        for (MenuView& view : menuView_) {
            if (view.id == source.menuId) {
                target = &view;
                break;
            }
        }
        if (!target || static_cast<int>(target->items.size()) >= kMaxMenuItems) continue;
        MenuItemView item;
        item.label = source.label;
        item.pluginMenuId = source.menuId;
        item.pluginItemId = source.id;
        if (!source.shortcutId.empty()) {
            item.shortcutText = Plugins().PluginShortcutDisplay(source.shortcutId);
        }
        target->items.push_back(std::move(item));
    }

    layout.historyItemIndex = -1;
    if (menuView_.size() > 1) {
        for (size_t i = 0; i < menuView_[1].items.size(); ++i) {
            const MenuItemView& item = menuView_[1].items[i];
            if (item.builtinMenu == 1 && item.builtinIndex == 2) {
                layout.historyItemIndex = static_cast<int>(i);
                break;
            }
        }
    }

    const float barHeight = S(kEditorMenuBarHeight);
    layout.menuBar = {0.0f, 0.0f, width_, barHeight};

    const int titlePx = Px(14.0f);
    const float titleHeight = S(28.0f);
    const float titleY = (barHeight - titleHeight) * 0.5f;
    float titleX = S(10.0f);
    for (int i = 0; i < MenuCount(); ++i) {
        const float textWidth =
            fonts_.Measure(menuView_[static_cast<size_t>(i)].label, kFaceRegular, titlePx);
        const float itemWidth = textWidth + S(24.0f);
        layout.menuTitles[i] = {titleX, titleY, itemWidth, titleHeight};
        titleX += itemWidth + S(2.0f);
    }

    const int itemLabelPx = Px(14.0f);
    const int itemShortcutPx = Px(12.0f);
    const float itemHeight = S(34.0f);
    const float menuPadding = S(6.0f);
    for (int menu = 0; menu < MenuCount(); ++menu) {
        const auto& items = menuView_[static_cast<size_t>(menu)].items;
        const int count = static_cast<int>(items.size());
        layout.menuItemCount[menu] = count;
        float maxLabel = 0.0f;
        float maxShortcut = 0.0f;
        bool hasSubmenu = false;
        for (int i = 0; i < count; ++i) {
            const MenuItemView& item = items[static_cast<size_t>(i)];
            maxLabel = std::max(maxLabel, fonts_.Measure(item.label, kFaceRegular, itemLabelPx));
            hasSubmenu = hasSubmenu || item.submenu;
            if (!item.shortcutText.empty()) {
                maxShortcut = std::max(
                    maxShortcut,
                    fonts_.Measure(item.shortcutText, kFaceRegular, itemShortcutPx));
            }
        }
        float contentWidth = maxLabel;
        if (hasSubmenu) contentWidth += S(24.0f);
        if (maxShortcut > 0.0f) contentWidth += S(20.0f) + maxShortcut;
        const float menuWidth =
            std::max(S(220.0f), contentWidth + S(14.0f) + S(12.0f) + menuPadding * 2.0f);
        float menuX = layout.menuTitles[menu].x;
        const float maxX = std::max(S(8.0f), width_ - menuWidth - S(8.0f));
        menuX = std::clamp(menuX, S(8.0f), maxX);
        const float menuY = barHeight + S(2.0f);
        float menuHeight = itemHeight * static_cast<float>(count) + menuPadding * 2.0f;
        for (int i = 0; i < count; ++i) {
            if (MenuSeparatorAfter(menu, i)) menuHeight += S(kMenuSeparatorHeight);
        }
        layout.menuDropdown[menu] = {menuX, menuY, menuWidth, menuHeight};
        float itemY = menuY + menuPadding;
        for (int i = 0; i < count; ++i) {
            layout.menuItems[menu][i] = {menuX + menuPadding, itemY,
                                         menuWidth - menuPadding * 2.0f, itemHeight};
            itemY += itemHeight;
            if (MenuSeparatorAfter(menu, i)) itemY += S(kMenuSeparatorHeight);
        }
    }

    // The Edit menu mirrors the active scene editor's timeline.
    layout.historyPanelId = workspace_.HistoryPanelId();
    if (layout.historyPanelId >= 0) {
        layout.historyCount = workspace_.SceneHistoryCount(layout.historyPanelId);
        layout.historyCurrent = workspace_.SceneHistoryIndex(layout.historyPanelId);
    }
    if (historySubmenuOpen_ && openMenu_ == 1) {
        LayoutHistorySubmenu(layout);
    }
    layout_ = layout;
}

void EditorPage::LayoutHistorySubmenu(Layout& layout) {
    const int total = layout.historyCount;
    const int visible = total > 0 ? std::min(total, kMaxVisibleHistoryEntries) : 1;
    const int maxScroll = std::max(0, total - visible);
    historyScroll_ = std::clamp(historyScroll_, 0, maxScroll);
    layout.historyFirst = historyScroll_;
    layout.historyVisible = visible;

    const int labelPx = Px(13.0f);
    const float rowHeight = S(32.0f);
    const float padding = S(6.0f);
    float desiredWidth = S(216.0f);
    for (int slot = 0; slot < visible && total > 0; ++slot) {
        const std::string label =
            workspace_.SceneHistoryLabelAt(layout.historyPanelId, historyScroll_ + slot);
        // Room for the status dot on the left and the 当前 tag on the right.
        desiredWidth = std::max(desiredWidth,
                                fonts_.Measure(label, kFaceRegular, labelPx) + S(86.0f));
    }
    const float submenuWidth = std::min(desiredWidth, std::max(S(140.0f), width_ - S(16.0f)));
    const float submenuHeight = padding * 2.0f + rowHeight * static_cast<float>(visible);
    const Rect dropdown = layout.menuDropdown[1];
    // Flush with the dropdown edge, flipping to the left only when the right
    // side would leave the viewport.
    float x = dropdown.right();
    if (x + submenuWidth > width_ - S(8.0f)) {
        x = dropdown.x - submenuWidth;
    }
    x = std::clamp(x, S(8.0f), std::max(S(8.0f), width_ - submenuWidth - S(8.0f)));
    const float y = std::clamp(dropdown.y, S(4.0f),
                               std::max(S(4.0f), height_ - submenuHeight - S(6.0f)));
    layout.historyRect = {x, y, submenuWidth, submenuHeight};
    for (int slot = 0; slot < kMaxVisibleHistoryEntries; ++slot) {
        layout.historyItems[slot] = {};
    }
    for (int slot = 0; slot < visible; ++slot) {
        layout.historyItems[slot] = {x + padding, y + padding + rowHeight * static_cast<float>(slot),
                                     submenuWidth - padding * 2.0f, rowHeight};
    }
}

CursorType EditorPage::Update(const UiInput& input) {
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    Plugins().SetPanelInput(input);

    ComputeLayout();
    AdvanceAnimations(input);

    // Fly navigation owns the pointer and every key until it is confirmed or
    // cancelled, so menu shortcuts and title presses must not run meanwhile.
    if (workspace_.SceneFlyActive()) {
        workspaceCursor_ = workspace_.Update(input);
        ComputeLayout();
        cursor_ = CursorType::Arrow;
        return cursor_;
    }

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
    if (workspace_.SceneFlyActive()) {
        return;
    }
    if (openMenu_ < 0 && (workspace_.ModalOpen() || workspace_.InlineEditActive())) {
        cursor_ = workspaceCursor_;
        return;
    }
    if (openMenu_ >= 0) {
        for (int i = 0; i < MenuCount(); ++i) {
            if (layout_.menuTitles[i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        for (int i = 0; i < layout_.menuItemCount[openMenu_]; ++i) {
            if (MenuItemEnabled(openMenu_, i) &&
                layout_.menuItems[openMenu_][i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        if (openMenu_ == 1 && historySubmenuOpen_) {
            for (int slot = 0; slot < layout_.historyVisible; ++slot) {
                if (layout_.historyFirst + slot < layout_.historyCount &&
                    layout_.historyItems[slot].contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
        }
        return;
    }
    for (int i = 0; i < MenuCount(); ++i) {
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
        if (shownMenu_ == 1) {
            DrawHistorySubmenu(drawList);
        }
    }
}

void EditorPage::DrawMenuBar(DrawList& drawList) {
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    drawList.AddRect(layout_.menuBar, theme_.navBg);
    drawList.AddRect({0.0f, layout_.menuBar.bottom() - std::max(1.0f, S(1.0f)), width_,
                      std::max(1.0f, S(1.0f))},
                     theme_.divider);

    const int titlePx = Px(14.0f);
    for (int i = 0; i < MenuCount(); ++i) {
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
                         BaselineInRect(title, kFaceRegular, titlePx),
                         menuView_[static_cast<size_t>(i)].label,
                         kFaceRegular, titlePx, textColor);
    }
}

void EditorPage::DrawMenuDropdown(DrawList& drawList, int menu) {
    if (menu < 0 || menu >= MenuCount()) {
        return;
    }
    const float alpha = EaseOutCubic(menuAnim_);
    if (alpha <= 0.001f) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    const float slide = (1.0f - alpha) * S(10.0f);
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    Rect dropdown = layout_.menuDropdown[menu];
    dropdown.y -= slide;
    drawList.AddRoundedRect(dropdown, radius, WithOpacity(theme_.menuBg, alpha));
    drawList.AddRoundedRectOutline(dropdown, radius, border, WithOpacity(theme_.menuBorder, alpha));

    const auto& menuItemsView = menuView_[static_cast<size_t>(menu)].items;
    const int count = layout_.menuItemCount[menu];
    const int labelPx = Px(14.0f);
    const int shortcutPx = Px(12.0f);
    for (int i = 0; i < count; ++i) {
        const MenuItemView& entry = menuItemsView[static_cast<size_t>(i)];
        const std::string& label = entry.label;
        const bool submenu = entry.submenu;
        Rect item = layout_.menuItems[menu][i];
        item.y -= slide;
        const bool enabled = MenuItemEnabled(menu, i);
        const bool pressed = enabled && IsPressed(PressKind::MenuItem, menu, i);
        const bool hovered = enabled && openMenu_ >= 0 &&
                             layout_.menuItems[menu][i].contains(mouseX_, mouseY_);
        const float hover =
            pressed ? 1.0f
                    : (hovered ? EaseOutCubic(itemHover_[menu][i]) : 0.0f);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230), hover * alpha));
        }
        const Color labelColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddTextEllipsized(fonts_, item.x + S(14.0f),
                                   BaselineInRect(item, kFaceRegular, labelPx), label,
                                   kFaceRegular, labelPx, WithOpacity(labelColor, alpha),
                                   std::max(0.0f, item.w - S(28.0f)));
        if (!entry.shortcutText.empty()) {
            const std::string& shortcut = entry.shortcutText;
            const float shortcutWidth = fonts_.Measure(shortcut, kFaceRegular, shortcutPx);
            drawList.AddText(fonts_, item.right() - S(12.0f) - shortcutWidth,
                             BaselineInRect(item, kFaceRegular, shortcutPx), shortcut,
                             kFaceRegular, shortcutPx,
                             WithOpacity(enabled ? theme_.textDim : theme_.textFaint, alpha));
        }
        if (submenu) {
            const float arrowX = item.right() - S(14.0f);
            const float arrowY = item.center().y;
            const float arrowHalf = S(3.5f);
            const Vec2 arrow[3] = {{arrowX - arrowHalf * 0.55f, arrowY - arrowHalf},
                                   {arrowX + arrowHalf * 0.55f, arrowY},
                                   {arrowX - arrowHalf * 0.55f, arrowY + arrowHalf}};
            const Color arrowColor =
                enabled ? Mix(theme_.textDim, theme_.text, EaseOutCubic(itemHover_[menu][i]))
                        : theme_.textFaint;
            drawList.AddPolyline(arrow, 3, std::max(1.0f, S(1.4f)),
                                 WithOpacity(arrowColor, alpha));
        }
        if (MenuSeparatorAfter(menu, i)) {
            const float lineHeight = std::max(1.0f, S(1.0f));
            const float lineY = item.bottom() + S(kMenuSeparatorHeight) * 0.5f - lineHeight * 0.5f;
            drawList.AddRect({item.x + S(8.0f), lineY, std::max(0.0f, item.w - S(16.0f)),
                              lineHeight},
                             WithOpacity(theme_.divider, alpha));
        }
    }
}

void EditorPage::DrawHistorySubmenu(DrawList& drawList) {
    if (openMenu_ != 1 || !historySubmenuOpen_ || layout_.historyRect.w <= 0.0f ||
        layout_.historyRect.h <= 0.0f) {
        return;
    }
    const float open = EaseOutCubic(historyAnim_);
    const float alpha = EaseOutCubic(menuAnim_) * open;
    if (alpha <= 0.001f) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    const float slide = (1.0f - open) * S(8.0f);
    Rect menu = layout_.historyRect;
    menu.y -= slide;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));

    // Soft drop shadow, then the same surface / border language as the
    // top-level dropdowns and the properties popups.
    drawList.AddRoundedRect({menu.x + S(1.0f), menu.y + S(4.0f), menu.w, menu.h}, radius,
                            WithOpacity(theme_.shadow, alpha));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, alpha));
    drawList.AddRoundedRectOutline(menu, radius, border,
                                   WithOpacity(theme_.menuBorder, alpha));

    const int labelPx = Px(13.0f);
    const int tagPx = Px(11.0f);
    const int total = layout_.historyCount;
    const bool empty = total <= 0;
    for (int slot = 0; slot < layout_.historyVisible; ++slot) {
        Rect item = layout_.historyItems[slot];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const int actual = layout_.historyFirst + slot;
        if (empty) {
            drawList.AddTextEllipsized(fonts_, item.x + S(14.0f),
                                       BaselineInRect(item, kFaceRegular, labelPx),
                                       Tr("暂无历史记录"), kFaceRegular, labelPx,
                                       WithOpacity(theme_.textFaint, alpha), item.w - S(28.0f));
            break;
        }
        if (actual >= total) {
            continue;
        }
        const bool current = actual == layout_.historyCurrent;
        const bool past = actual < layout_.historyCurrent;
        const float hover = EaseOutCubic(historyHover_[slot]);
        if (current) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.accent, theme_.dark ? 56 : 28),
                                                alpha));
        } else if (hover > 0.001f) {
            drawList.AddRoundedRect(
                item, S(7.0f),
                WithOpacity(WithAlpha(theme_.menuHover, 235), hover * alpha));
        }

        // Status marker: filled accent for the state on screen, a small dot
        // for steps behind it and a hollow ring for redoable steps ahead.
        const Vec2 dotCenter{item.x + S(14.0f), item.center().y};
        if (current) {
            drawList.AddRing(dotCenter, S(7.0f), S(5.2f),
                             WithOpacity(WithAlpha(theme_.accent, 90), alpha), 24);
            drawList.AddCircle(dotCenter, S(4.0f), WithOpacity(theme_.accent, alpha), 24);
        } else if (past) {
            drawList.AddCircle(dotCenter, S(2.6f),
                               WithOpacity(theme_.textDim, alpha), 20);
        } else {
            drawList.AddRing(dotCenter, S(3.2f), S(1.5f),
                             WithOpacity(theme_.textFaint, alpha), 20);
        }

        const std::string label = workspace_.SceneHistoryLabelAt(layout_.historyPanelId, actual);
        const Color labelColor = current ? theme_.accent : (past ? theme_.text : theme_.textDim);
        float textRight = item.right() - S(10.0f);
        if (current) {
            const std::string tag = Tr("当前");
            const float tagWidth = fonts_.Measure(tag, kFaceBold, tagPx);
            const float tagX = item.right() - S(10.0f) - tagWidth;
            drawList.AddText(fonts_, tagX, BaselineInRect(item, kFaceBold, tagPx), tag, kFaceBold,
                             tagPx, WithOpacity(theme_.accent, alpha * 0.9f));
            textRight = tagX - S(8.0f);
        }
        const float textX = item.x + S(28.0f);
        const float maxWidth = std::max(0.0f, textRight - textX);
        if (maxWidth > 0.0f) {
            if (current) {
                drawList.AddTextEllipsized(fonts_, textX,
                                           BaselineInRect(item, kFaceBold, labelPx), label,
                                           kFaceBold, labelPx, WithOpacity(labelColor, alpha),
                                           maxWidth);
            } else {
                drawList.AddTextEllipsized(fonts_, textX,
                                           BaselineInRect(item, kFaceRegular, labelPx), label,
                                           kFaceRegular, labelPx, WithOpacity(labelColor, alpha),
                                           maxWidth);
            }
        }
    }

    // Slim scroll indicator when the timeline has more entries than fit.
    if (!empty && total > layout_.historyVisible) {
        const float trackW = std::max(2.0f, S(3.0f));
        const float trackX = menu.right() - S(5.5f);
        const Rect track{trackX, menu.y + S(9.0f), trackW,
                         std::max(0.0f, menu.h - S(18.0f))};
        drawList.AddRoundedRect(track, trackW * 0.5f, WithOpacity(theme_.divider, alpha));
        const int maxScroll = total - layout_.historyVisible;
        const float thumbH = std::max(S(18.0f),
                                      track.h * static_cast<float>(layout_.historyVisible) /
                                          static_cast<float>(total));
        const float progress = maxScroll > 0 ? static_cast<float>(layout_.historyFirst) /
                                                   static_cast<float>(maxScroll)
                                             : 0.0f;
        const float thumbY =
            track.y + (track.h - thumbH) * std::clamp(progress, 0.0f, 1.0f);
        drawList.AddRoundedRect({track.x, thumbY, trackW, thumbH}, trackW * 0.5f,
                                WithOpacity(theme_.scrollThumb, alpha));
    }
}

} // namespace intro
