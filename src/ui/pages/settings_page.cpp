#include "ui/pages/settings_page.h"

#include "plugin/plugin_manager.h"
#include "core/platform.h"
#include "render/draw.h"
#include "render/font.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <system_error>
#include <utility>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

Rect InsetRect(const Rect& rect, float inset) {
    return {rect.x + inset, rect.y + inset, std::max(0.0f, rect.w - inset * 2.0f),
            std::max(0.0f, rect.h - inset * 2.0f)};
}

} // namespace

SettingsPage::SettingsPage(FontAtlas& fonts, ShortcutManager& shortcuts,
                           std::filesystem::path settingsPath)
    : fonts_(fonts), shortcuts_(shortcuts), settingsPath_(std::move(settingsPath)) {}

SettingsPage::~SettingsPage() {
    if (installThread_.joinable()) {
        installThread_.join();
    }
}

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
    pluginMessage_.clear();
    pluginMessageError_ = false;
    repoFocused_ = false;
    scroll_ = 0.0f;
    ClearPress();
    if (tab_ == Tab::Plugins) {
        Plugins().Rescan();
        pluginScanned_ = true;
    }
}

Rect SettingsPage::TabRect(Tab tab) const {
    const int index = static_cast<int>(tab);
    return index >= 0 && index < 3 ? layout_.tabs[index] : Rect{};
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

void SettingsPage::StartGithubInstall() {
    if (installRunning_.load()) {
        return;
    }
    std::string spec = repoInput_;
    const size_t first = spec.find_first_not_of(" \t\r\n");
    const size_t last = spec.find_last_not_of(" \t\r\n");
    if (first == std::string::npos) {
        pluginMessage_ = "请输入 GitHub 仓库，例如 owner/repo";
        pluginMessageError_ = true;
        return;
    }
    spec = spec.substr(first, last - first + 1);
    if (installThread_.joinable()) {
        installThread_.join();
    }
    if (installRunning_.exchange(true)) {
        return;
    }
    installDone_.store(false);
    installOk_ = false;
    installExtracted_.clear();
    installError_.clear();
    pluginMessage_ = mirror_ ? "正在通过国内镜像下载并安装…" : "正在从 GitHub 下载并安装…";
    pluginMessageError_ = false;
    repoFocused_ = false;
    const bool useMirror = mirror_;
    installThread_ = std::thread([this, spec, useMirror]() {
        std::filesystem::path extracted;
        std::string error;
        const bool ok = PluginManager::DownloadRepository(spec, useMirror, &extracted, &error);
        installOk_ = ok;
        installExtracted_ = std::move(extracted);
        installError_ = std::move(error);
        installDone_.store(true, std::memory_order_release);
    });
}

void SettingsPage::PollInstall() {
    if (!installRunning_.load() || !installDone_.load(std::memory_order_acquire)) {
        return;
    }
    if (installThread_.joinable()) {
        installThread_.join();
    }
    installRunning_.store(false);
    installDone_.store(false);
    if (!installOk_) {
        pluginMessage_ = "安装失败：" + (installError_.empty() ? "下载失败" : installError_);
        pluginMessageError_ = true;
        return;
    }
    std::string error;
    std::error_code ec;
    const bool ok = Plugins().InstallFromFolder(installExtracted_, &error);
    if (!installExtracted_.empty()) {
        std::filesystem::remove_all(installExtracted_, ec);
    }
    Plugins().Rescan();
    if (ok) {
        pluginMessage_ = "插件安装成功";
        pluginMessageError_ = false;
        repoInput_.clear();
        repoCursor_ = 0;
    } else {
        pluginMessage_ = "安装失败：" + (error.empty() ? "未知错误" : error);
        pluginMessageError_ = true;
    }
}

void SettingsPage::HandleRepoKeys(const UiInput& input) {
    if (!repoFocused_ || installRunning_.load()) {
        return;
    }
    const bool ctrlOnly = input.ctrl && !input.alt;
    if (ctrlOnly && ContainsKey(input, GLFW_KEY_V)) {
        std::string clip = platform::GetClipboardUtf8();
        std::string clean;
        for (char c : clip) {
            if (c != '\r' && c != '\n' && c != '\t' && static_cast<unsigned char>(c) >= 32) {
                clean.push_back(c);
            }
        }
        if (!clean.empty()) {
            repoInput_.insert(repoCursor_, clean);
            repoCursor_ += clean.size();
            pluginMessage_.clear();
        }
    } else if (ctrlOnly && ContainsKey(input, GLFW_KEY_A)) {
        repoCursor_ = repoInput_.size();
    } else {
        for (uint32_t cp : input.chars) {
            if (cp < 32) {
                continue;
            }
            const std::string encoded = Utf8Encode(cp);
            repoInput_.insert(repoCursor_, encoded);
            repoCursor_ += encoded.size();
            pluginMessage_.clear();
        }
    }
    for (int key : input.keys) {
        if (key == GLFW_KEY_BACKSPACE) {
            if (repoCursor_ > 0) {
                const size_t prev = Utf8PrevIndex(repoInput_, repoCursor_);
                repoInput_.erase(prev, repoCursor_ - prev);
                repoCursor_ = prev;
            }
        } else if (key == GLFW_KEY_DELETE) {
            if (repoCursor_ < repoInput_.size()) {
                const size_t next = Utf8NextIndex(repoInput_, repoCursor_);
                repoInput_.erase(repoCursor_, next - repoCursor_);
            }
        } else if (key == GLFW_KEY_LEFT) {
            repoCursor_ = Utf8PrevIndex(repoInput_, repoCursor_);
        } else if (key == GLFW_KEY_RIGHT) {
            repoCursor_ = Utf8NextIndex(repoInput_, repoCursor_);
        } else if (key == GLFW_KEY_HOME) {
            repoCursor_ = 0;
        } else if (key == GLFW_KEY_END) {
            repoCursor_ = repoInput_.size();
        } else if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
            StartGithubInstall();
            break;
        }
    }
}

void SettingsPage::HandleInput(const UiInput& input) {
    if (tab_ == Tab::Plugins) {
        if (!pluginScanned_) {
            Plugins().Rescan();
            pluginScanned_ = true;
        }
        PollInstall();
        HandleRepoKeys(input);
    }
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
        if (tab_ == Tab::Plugins && repoFocused_) {
            repoFocused_ = false;
            return;
        }
        if (onCloseRequested) {
            onCloseRequested();
        }
        return;
    }

    if ((tab_ == Tab::Shortcuts || tab_ == Tab::Plugins) &&
        std::fabs(input.scrollY) > 0.0001f) {
        const Rect& viewport =
            tab_ == Tab::Shortcuts ? layout_.listViewport : layout_.pluginList;
        if (viewport.contains(mouseX_, mouseY_)) {
            scroll_ = std::clamp(scroll_ - input.scrollY * S(64.0f), 0.0f, layout_.maxScroll);
        }
    }

    if (input.mousePressed) {
        ClearPress();
        bool pressedTab = false;
        for (int i = 0; i < 3; ++i) {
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
        if (tab_ == Tab::Plugins && input.mousePressed) {
            const bool overField = layout_.pluginRepoField.contains(input.mouseX, input.mouseY);
            if (!overField) {
                repoFocused_ = false;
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
        } else if (tab_ == Tab::Plugins) {
            if (layout_.pluginRepoField.contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::RepoField);
                repoFocused_ = true;
                repoCursor_ = repoInput_.size();
            } else if (layout_.pluginGithubButton.contains(input.mouseX, input.mouseY) &&
                       !installRunning_.load() && !repoInput_.empty()) {
                SetPress(PressKind::GithubInstall);
            } else if (layout_.pluginMirrorToggle.contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::MirrorToggle);
            } else if (layout_.pluginInstallDiskButton.contains(input.mouseX, input.mouseY) &&
                       !installRunning_.load()) {
                SetPress(PressKind::InstallDisk);
            } else if (layout_.pluginList.contains(input.mouseX, input.mouseY)) {
                for (size_t row = 0; row < layout_.pluginRows.size(); ++row) {
                    const int pluginIndex = row < layout_.pluginRowIndices.size()
                                                ? layout_.pluginRowIndices[row]
                                                : -1;
                    if (pluginIndex < 0) {
                        continue;
                    }
                    if (row < layout_.pluginToggleButtons.size() &&
                        layout_.pluginToggleButtons[row].contains(input.mouseX,
                                                                  input.mouseY)) {
                        SetPress(PressKind::PluginToggle, ShortcutAction::Count, pluginIndex);
                        break;
                    }
                    if (row < layout_.pluginUninstallButtons.size() &&
                        layout_.pluginUninstallButtons[row].contains(input.mouseX,
                                                                     input.mouseY)) {
                        SetPress(PressKind::PluginUninstall, ShortcutAction::Count, pluginIndex);
                        break;
                    }
                }
            }
        }
    }

    if (input.mouseReleased) {
        if (IsPressed(PressKind::Tab) && press_.index >= 0 && press_.index < 3 &&
            layout_.tabs[press_.index].contains(input.mouseX, input.mouseY)) {
            SetTab(static_cast<Tab>(press_.index));
        } else if (IsPressed(PressKind::GithubInstall) &&
                   layout_.pluginGithubButton.contains(input.mouseX, input.mouseY)) {
            StartGithubInstall();
        } else if (IsPressed(PressKind::MirrorToggle) &&
                   layout_.pluginMirrorToggle.contains(input.mouseX, input.mouseY)) {
            mirror_ = !mirror_;
        } else if (IsPressed(PressKind::InstallDisk) &&
                   layout_.pluginInstallDiskButton.contains(input.mouseX, input.mouseY)) {
            pluginMessage_.clear();
            pluginMessageError_ = false;
            std::string error;
            bool ok = false;
            if (onInstallFromDisk) {
                ok = onInstallFromDisk(error);
            } else {
                error = "无法打开文件夹选择窗口";
            }
            if (ok) {
                Plugins().Rescan();
                pluginMessage_ = "插件安装成功";
                pluginMessageError_ = false;
            } else if (!error.empty()) {
                pluginMessage_ = "安装失败：" + error;
                pluginMessageError_ = true;
            }
        } else if (IsPressed(PressKind::PluginToggle)) {
            const std::vector<PluginInfo> infos = Plugins().List();
            if (press_.index >= 0 && press_.index < static_cast<int>(infos.size())) {
                const PluginInfo& info = infos[static_cast<size_t>(press_.index)];
                std::string error;
                const bool enable = !info.enabled;
                if (Plugins().SetEnabled(info.id, enable, &error)) {
                    pluginMessage_ = std::string(enable ? "已启用：" : "已禁用：") + info.name;
                    pluginMessageError_ = false;
                } else {
                    pluginMessage_ = "操作失败：" + (error.empty() ? "未知错误" : error);
                    pluginMessageError_ = true;
                }
            }
        } else if (IsPressed(PressKind::PluginUninstall)) {
            const std::vector<PluginInfo> infos = Plugins().List();
            if (press_.index >= 0 && press_.index < static_cast<int>(infos.size())) {
                const PluginInfo& info = infos[static_cast<size_t>(press_.index)];
                std::string error;
                if (Plugins().Uninstall(info.id, &error)) {
                    pluginMessage_ = "已卸载：" + info.name;
                    pluginMessageError_ = false;
                } else {
                    pluginMessage_ = "卸载失败：" + (error.empty() ? "未知错误" : error);
                    pluginMessageError_ = true;
                }
            }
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
    for (int i = 0; i < 3; ++i) {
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
    } else if (tab_ == Tab::Plugins) {
        layout.heading = {contentX, S(22.0f), contentWidth, S(24.0f)};
        layout.hint = {contentX, layout.heading.bottom() + S(2.0f), contentWidth,
                       S(18.0f)};
        const float rowH = S(36.0f);
        const float gap = S(8.0f);
        const float githubW = S(124.0f);
        const float fieldW = std::max(S(80.0f), contentWidth - githubW - gap);
        const float row1Y = layout.hint.bottom() + S(12.0f);
        layout.pluginRepoField = {contentX, row1Y, fieldW, rowH};
        layout.pluginGithubButton = {layout.pluginRepoField.right() + gap, row1Y, githubW,
                                     rowH};
        const float row2Y = row1Y + rowH + S(8.0f);
        const float buttonH = S(32.0f);
        const float diskW = S(112.0f);
        layout.pluginInstallDiskButton = {contentX, row2Y, diskW, buttonH};
        const float mirrorW = S(132.0f);
        layout.pluginMirrorToggle = {layout.pluginInstallDiskButton.right() + S(14.0f),
                                     row2Y, mirrorW, buttonH};
        layout.pluginMessage = {contentX, row2Y + buttonH + S(6.0f), contentWidth,
                                S(18.0f)};
        const float listTop = layout.pluginMessage.bottom() + S(8.0f);
        const float listBottom = height_ - S(20.0f);
        layout.pluginList = {contentX, listTop, contentWidth,
                             std::max(0.0f, listBottom - listTop)};

        const std::vector<PluginInfo> infos = Plugins().List();
        const float cardH = S(88.0f);
        const float cardGap = S(8.0f);
        const float total =
            infos.empty() ? 0.0f
                          : static_cast<float>(infos.size()) * (cardH + cardGap) - cardGap;
        layout.maxScroll = std::max(0.0f, total - layout.pluginList.h);
        scroll_ = std::clamp(scroll_, 0.0f, layout.maxScroll);

        const float toggleW = S(62.0f);
        const float uninstallW = S(56.0f);
        const float btnH = S(28.0f);
        float y = listTop - scroll_;
        for (size_t i = 0; i < infos.size(); ++i) {
            const Rect row{contentX, y, contentWidth, cardH};
            layout.pluginRows.push_back(row);
            layout.pluginRowIndices.push_back(static_cast<int>(i));
            const Rect uninstall{row.right() - S(12.0f) - uninstallW, row.y + S(10.0f),
                                 uninstallW, btnH};
            const Rect toggle{uninstall.x - S(8.0f) - toggleW, uninstall.y, toggleW, btnH};
            layout.pluginToggleButtons.push_back(toggle);
            layout.pluginUninstallButtons.push_back(uninstall);
            y += cardH + cardGap;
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
    lastTime_ = input.time;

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
    if (tab_ == Tab::Plugins) {
        if (layout_.pluginRepoField.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::IBeam;
            return;
        }
        if (layout_.pluginGithubButton.contains(mouseX_, mouseY_) ||
            layout_.pluginInstallDiskButton.contains(mouseX_, mouseY_) ||
            layout_.pluginMirrorToggle.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
        if (layout_.pluginList.contains(mouseX_, mouseY_)) {
            for (const Rect& button : layout_.pluginToggleButtons) {
                if (button.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
            for (const Rect& button : layout_.pluginUninstallButtons) {
                if (button.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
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
    const char* tabLabels[3] = {"外观", "快捷键", "插件"};
    for (int i = 0; i < 3; ++i) {
        const bool selected = static_cast<int>(tab_) == i;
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
    } else if (tab_ == Tab::Shortcuts) {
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
    } else {
        DrawPluginsTab(drawList);
    }
}

void SettingsPage::DrawPluginsTab(DrawList& drawList) {
    const int headingPx = Px(15.0f);
    drawList.AddText(fonts_, layout_.heading.x,
                     BaselineInRect(layout_.heading, kFaceBold, headingPx), "插件",
                     kFaceBold, headingPx, theme_.text);
    const int hintPx = Px(12.0f);
    drawList.AddTextEllipsized(fonts_, layout_.hint.x,
                               BaselineInRect(layout_.hint, kFaceRegular, hintPx),
                               "安装并管理原生 C++ 插件（DLL）", kFaceRegular, hintPx,
                               theme_.textFaint, layout_.hint.w);

    const bool busy = installRunning_.load();
    const bool canInstallGithub = !busy && !repoInput_.empty();
    const float border = std::max(1.0f, S(1.0f));

    // ---- GitHub repository input + install button ----
    {
        const Rect& field = layout_.pluginRepoField;
        const Color bg = repoFocused_ ? Mix(theme_.fieldBg, theme_.accent, 0.08f)
                                      : theme_.fieldBg;
        const Color outline = repoFocused_ ? theme_.fieldBorderFocus : theme_.fieldBorder;
        drawList.AddRoundedRect(field, S(8.0f), bg);
        drawList.AddRoundedRectOutline(field, S(8.0f),
                                       repoFocused_ ? std::max(1.5f, S(1.5f)) : border, outline);
        const int textPx = Px(13.0f);
        const float inset = S(12.0f);
        const float baseline = BaselineInRect(field, kFaceRegular, textPx);
        const Rect inner = InsetRect(field, S(2.0f));
        drawList.SetScissor(inner);
        if (repoInput_.empty()) {
            drawList.AddTextEllipsized(fonts_, field.x + inset, baseline,
                                       "GitHub 仓库，例如 owner/repo", kFaceRegular, textPx,
                                       theme_.textFaint,
                                       std::max(0.0f, field.w - inset * 2.0f));
        } else {
            const std::string before = repoInput_.substr(0, repoCursor_);
            const float caretOffset = fonts_.Measure(before, kFaceRegular, textPx);
            const float available = std::max(0.0f, field.w - inset * 2.0f);
            const float scrollOffset = repoFocused_ ? std::max(0.0f, caretOffset - available)
                                                    : 0.0f;
            drawList.AddText(fonts_, field.x + inset - scrollOffset, baseline, repoInput_,
                             kFaceRegular, textPx, theme_.text);
            if (repoFocused_ && std::fmod(lastTime_, 1.0) < 0.55) {
                const float caretX = field.x + inset + caretOffset - scrollOffset;
                drawList.AddRect({caretX, field.y + S(8.0f), std::max(1.0f, S(1.5f)),
                                  std::max(0.0f, field.h - S(16.0f))},
                                 theme_.accent);
            }
        }
        drawList.ResetScissor();
    }
    {
        const Rect& button = layout_.pluginGithubButton;
        const bool hover = canInstallGithub && button.contains(mouseX_, mouseY_);
        const bool pressed = canInstallGithub && IsPressed(PressKind::GithubInstall);
        Color bg = theme_.accent;
        if (!canInstallGithub) {
            bg = Mix(theme_.fieldBg, theme_.accent, busy ? 0.22f : 0.0f);
        } else if (pressed) {
            bg = theme_.accentPressed;
        } else if (hover) {
            bg = theme_.accentHover;
        }
        drawList.AddRoundedRect(button, S(8.0f), bg);
        if (!canInstallGithub) {
            drawList.AddRoundedRectOutline(button, S(8.0f), border, theme_.fieldBorder);
        }
        const int px = Px(13.0f);
        const std::string label = busy ? "正在安装…" : "从 GitHub 安装";
        const Color textColor =
            canInstallGithub ? theme_.accentText
                             : (busy ? theme_.text : theme_.textFaint);
        const float width = fonts_.Measure(label, kFaceRegular, px);
        drawList.AddTextEllipsized(fonts_, button.center().x - std::min(width, button.w - S(16.0f)) * 0.5f,
                                   BaselineInRect(button, kFaceRegular, px), label,
                                   kFaceRegular, px, textColor,
                                   std::max(0.0f, button.w - S(16.0f)));
    }

    // ---- Install from disk + mirror checkbox ----
    {
        const Rect& button = layout_.pluginInstallDiskButton;
        const bool canPress = !busy;
        const bool hover = canPress && button.contains(mouseX_, mouseY_);
        const bool pressed = canPress && IsPressed(PressKind::InstallDisk);
        Color bg = pressed ? theme_.fieldBorder : (hover ? theme_.menuHover : theme_.fieldBg);
        Color outline =
            hover && !pressed ? Mix(theme_.fieldBorder, theme_.text, 0.25f) : theme_.fieldBorder;
        drawList.AddRoundedRect(button, S(8.0f), bg);
        drawList.AddRoundedRectOutline(button, S(8.0f), border, outline);
        const int px = Px(13.0f);
        const std::string label = "从磁盘安装";
        const float width = fonts_.Measure(label, kFaceRegular, px);
        drawList.AddText(fonts_, button.center().x - width * 0.5f,
                         BaselineInRect(button, kFaceRegular, px), label, kFaceRegular, px,
                         busy ? theme_.textFaint : theme_.text);
    }
    {
        const Rect& toggle = layout_.pluginMirrorToggle;
        const float boxSize = S(18.0f);
        const Rect box{toggle.x, toggle.y + (toggle.h - boxSize) * 0.5f, boxSize, boxSize};
        Color bg = mirror_ ? theme_.accent : theme_.fieldBg;
        Color outline = mirror_ ? theme_.accent : theme_.fieldBorder;
        drawList.AddRoundedRect(box, S(4.0f), bg);
        drawList.AddRoundedRectOutline(box, S(4.0f), border, outline);
        if (mirror_) {
            const Vec2 check[3] = {
                {box.x + box.w * 0.24f, box.y + box.h * 0.52f},
                {box.x + box.w * 0.43f, box.y + box.h * 0.70f},
                {box.x + box.w * 0.77f, box.y + box.h * 0.32f},
            };
            drawList.AddPolyline(check, 3, std::max(1.5f, S(1.8f)), theme_.accentText);
        }
        const int px = Px(13.0f);
        drawList.AddText(fonts_, box.right() + S(8.0f),
                         BaselineInRect(toggle, kFaceRegular, px), "使用国内镜像",
                         kFaceRegular, px,
                         toggle.contains(mouseX_, mouseY_) ? theme_.text : theme_.textDim);
    }

    // ---- Status / error message ----
    if (!pluginMessage_.empty()) {
        const int px = Px(12.0f);
        drawList.AddTextEllipsized(
            fonts_, layout_.pluginMessage.x,
            BaselineInRect(layout_.pluginMessage, kFaceRegular, px), pluginMessage_,
            kFaceRegular, px, pluginMessageError_ ? theme_.danger : theme_.accent,
            layout_.pluginMessage.w);
    }

    // ---- Installed plugin list ----
    drawList.SetScissor(layout_.pluginList);
    const std::vector<PluginInfo> infos = Plugins().List();
    const int namePx = Px(14.0f);
    const int metaPx = Px(12.0f);
    const int descPx = Px(12.0f);
    if (infos.empty()) {
        const std::string empty = "尚未安装插件，可从上方 GitHub 仓库或本地磁盘安装";
        const float width = fonts_.Measure(empty, kFaceRegular, metaPx);
        const float x = layout_.pluginList.x +
                        std::max(0.0f, (layout_.pluginList.w - width) * 0.5f);
        const float y = layout_.pluginList.y + std::min(S(34.0f), layout_.pluginList.h * 0.4f);
        drawList.AddTextEllipsized(fonts_, x, y, empty, kFaceRegular, metaPx,
                                   theme_.textFaint, layout_.pluginList.w);
    }
    for (size_t row = 0; row < layout_.pluginRows.size(); ++row) {
        const Rect& card = layout_.pluginRows[row];
        if (card.bottom() < layout_.pluginList.y || card.y > layout_.pluginList.bottom()) {
            continue;
        }
        const int pluginIndex =
            row < layout_.pluginRowIndices.size() ? layout_.pluginRowIndices[row] : -1;
        if (pluginIndex < 0 || pluginIndex >= static_cast<int>(infos.size())) {
            continue;
        }
        const PluginInfo& info = infos[static_cast<size_t>(pluginIndex)];
        drawList.AddRoundedRect(card, S(10.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(card, S(10.0f), border, theme_.fieldBorder);

        const Rect& toggleBtn =
            row < layout_.pluginToggleButtons.size() ? layout_.pluginToggleButtons[row] : Rect{};
        const Rect& uninstallBtn =
            row < layout_.pluginUninstallButtons.size() ? layout_.pluginUninstallButtons[row]
                                                        : Rect{};
        const float textX = card.x + S(14.0f);
        const float textWidth = std::max(0.0f, toggleBtn.x - S(12.0f) - textX);

        // Name + version.
        const std::string name = info.name.empty() ? info.id : info.name;
        const float nameWidth = fonts_.Measure(name, kFaceBold, namePx);
        drawList.AddTextEllipsized(fonts_, textX, BaselineInRect({card.x, card.y + S(8.0f), 1.0f, S(22.0f)}, kFaceBold, namePx),
                                   name, kFaceBold, namePx, theme_.text,
                                   std::min(nameWidth + S(2.0f), textWidth));
        if (!info.version.empty() && nameWidth + S(48.0f) < textWidth) {
            const std::string version = "v" + info.version;
            drawList.AddTextEllipsized(fonts_, textX + nameWidth + S(8.0f),
                                       BaselineInRect({card.x, card.y + S(8.0f), 1.0f, S(22.0f)},
                                                      kFaceRegular, metaPx),
                                       version, kFaceRegular, metaPx, theme_.textFaint,
                                       std::max(0.0f, textWidth - nameWidth - S(8.0f)));
        }

        // Author + status line.
        std::string meta;
        if (!info.author.empty()) {
            meta = "作者：" + info.author;
        }
        const char* status = "";
        if (!info.enabled) {
            status = "已禁用";
        } else if (!info.error.empty()) {
            status = "加载失败";
        } else if (info.loaded) {
            status = "已启用";
        } else {
            status = "已启用（未加载）";
        }
        if (!meta.empty()) {
            meta += "  ·  ";
        }
        meta += status;
        const Color metaColor =
            info.enabled && !info.error.empty() ? theme_.danger : theme_.textDim;
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect({card.x, card.y + S(30.0f), 1.0f, S(18.0f)},
                                                  kFaceRegular, metaPx),
                                   meta, kFaceRegular, metaPx, metaColor, textWidth);

        // Description (or the load error when one exists).
        std::string detail = info.error.empty() ? info.description : info.error;
        if (!detail.empty()) {
            const Color detailColor = info.error.empty() ? theme_.textDim : theme_.danger;
            drawList.AddTextEllipsized(
                fonts_, textX,
                BaselineInRect({card.x, card.y + S(50.0f), 1.0f, S(20.0f)}, kFaceRegular,
                               descPx),
                detail, kFaceRegular, descPx, detailColor, textWidth);
        }
        if (!info.id.empty()) {
            drawList.AddTextEllipsized(
                fonts_, textX,
                BaselineInRect({card.x, card.y + S(66.0f), 1.0f, S(14.0f)}, kFaceRegular,
                               descPx),
                "ID：" + info.id, kFaceRegular, descPx, theme_.textFaint, textWidth);
        }

        // Toggle button (启用 / 禁用).
        {
            const bool enabled = toggleBtn.w > 0.0f;
            const bool hover = enabled && toggleBtn.contains(mouseX_, mouseY_);
            const bool pressed =
                enabled && IsPressed(PressKind::PluginToggle, ShortcutAction::Count, pluginIndex);
            Color bg = pressed ? theme_.fieldBorder
                               : (hover ? theme_.menuHover : theme_.fieldBg);
            Color outline =
                hover && !pressed ? Mix(theme_.fieldBorder, theme_.text, 0.25f)
                                  : theme_.fieldBorder;
            drawList.AddRoundedRect(toggleBtn, S(7.0f), bg);
            drawList.AddRoundedRectOutline(toggleBtn, S(7.0f), border, outline);
            const std::string label = info.enabled ? "禁用" : "启用";
            const int px = Px(12.0f);
            const float width = fonts_.Measure(label, kFaceRegular, px);
            drawList.AddText(fonts_, toggleBtn.center().x - width * 0.5f,
                             BaselineInRect(toggleBtn, kFaceRegular, px), label,
                             kFaceRegular, px, theme_.text);
        }

        // Uninstall button (卸载).
        {
            const bool enabled = uninstallBtn.w > 0.0f;
            const bool hover = enabled && uninstallBtn.contains(mouseX_, mouseY_);
            const bool pressed = enabled && IsPressed(PressKind::PluginUninstall,
                                                      ShortcutAction::Count, pluginIndex);
            Color bg = pressed
                           ? Mix(theme_.fieldBg, theme_.danger, 0.22f)
                           : (hover ? Mix(theme_.fieldBg, theme_.danger, 0.12f)
                                    : theme_.fieldBg);
            Color outline = hover ? Mix(theme_.fieldBorder, theme_.danger, 0.45f)
                                  : theme_.fieldBorder;
            drawList.AddRoundedRect(uninstallBtn, S(7.0f), bg);
            drawList.AddRoundedRectOutline(uninstallBtn, S(7.0f), border, outline);
            const std::string label = "卸载";
            const int px = Px(12.0f);
            const float width = fonts_.Measure(label, kFaceRegular, px);
            drawList.AddText(fonts_, uninstallBtn.center().x - width * 0.5f,
                             BaselineInRect(uninstallBtn, kFaceRegular, px), label,
                             kFaceRegular, px, hover ? theme_.danger : theme_.textDim);
        }
    }
    drawList.ResetScissor();

    if (layout_.maxScroll > 0.0f) {
        const float trackWidth = S(6.0f);
        const float trackX = layout_.pluginList.right() - S(2.0f) - trackWidth;
        const float trackY = layout_.pluginList.y + S(2.0f);
        const float trackHeight = std::max(0.0f, layout_.pluginList.h - S(4.0f));
        const float contentHeight = layout_.pluginList.h + layout_.maxScroll;
        const float thumbHeight =
            std::max(S(28.0f), trackHeight * (layout_.pluginList.h /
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
}

} // namespace intro
