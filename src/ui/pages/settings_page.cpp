#include "ui/pages/settings_page.h"

#include "plugin/plugin_manager.h"
#include "core/i18n.h"
#include "core/platform.h"
#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <system_error>
#include <utility>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

const char* RepoMenuLabel(int index) {
    static const char* const kLabels[] = {"剪切", "复制", "粘贴", "全选", "清空"};
    return index >= 0 && index < 5 ? Tr(kLabels[index]) : "";
}
const char* const kRepoMenuShortcuts[5] = {"Ctrl+X", "Ctrl+C", "Ctrl+V", "Ctrl+A", ""};

constexpr TextEditLimits kRepoEditLimits{512, 256, true, false};

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

Rect InsetRect(const Rect& rect, float inset) {
    return {rect.x + inset, rect.y + inset, std::max(0.0f, rect.w - inset * 2.0f),
            std::max(0.0f, rect.h - inset * 2.0f)};
}

std::string SettingCurrentValue(const PluginInfo& info, const PluginSettingDef& def) {
    return Plugins().GetConfigValue(info.id, def.key, def.defaultValue);
}

bool SettingBool(const std::string& value) {
    std::string lower;
    for (char c : value) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        lower.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return lower == "true" || lower == "1" || lower == "yes" || lower == "on";
}

std::string FormatSettingNumber(double value) {
    if (std::fabs(value - std::round(value)) < 1e-9) {
        return std::to_string(static_cast<long long>(std::llround(value)));
    }
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6g", value);
    return buffer;
}

double ClampSettingNumber(const PluginSettingDef& def, double value) {
    if (def.hasMin && value < def.minValue) value = def.minValue;
    if (def.hasMax && value > def.maxValue) value = def.maxValue;
    return value;
}

std::string SettingOptionLabel(const PluginSettingDef& def, const std::string& value) {
    for (const PluginSettingOption& option : def.options) {
        if (option.value == value) return option.label.empty() ? option.value : option.label;
    }
    return value;
}

const PluginSettingDef* FindSettingDef(const PluginInfo& info, const std::string& key) {
    for (const PluginSettingDef& def : info.settings) {
        if (def.key == key) return &def;
    }
    return nullptr;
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

void SettingsPage::SetLanguage(Language language) {
    language_ = language;
    languageMenuOpen_ = false;
}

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
    repoDragging_ = false;
    repoMenuOpen_ = false;
    languageMenuOpen_ = false;
    editingSettingPlugin_ = -1;
    editingSettingIndex_ = -1;
    settingEditText_.clear();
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
    languageMenuOpen_ = false;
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
        settingsMessage_ = Tr("无法保存快捷键设置");
    }
}

void SettingsPage::StartGithubInstall() {
    if (installRunning_.load()) {
        return;
    }
    std::string spec = repoEdit_.text;
    const size_t first = spec.find_first_not_of(" \t\r\n");
    const size_t last = spec.find_last_not_of(" \t\r\n");
    if (first == std::string::npos) {
        pluginMessage_ = Tr("请输入 GitHub 仓库，例如 owner/repo");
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
    pluginMessage_ = mirror_ ? Tr("正在通过国内镜像下载并安装…")
                             : Tr("正在从 GitHub 下载并安装…");
    pluginMessageError_ = false;
    repoFocused_ = false;
    repoDragging_ = false;
    repoMenuOpen_ = false;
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
        pluginMessage_ = std::string(Tr("安装失败：")) +
                         (installError_.empty() ? Tr("下载失败") : installError_);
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
        pluginMessage_ = Tr("插件安装成功");
        pluginMessageError_ = false;
        repoEdit_ = TextEditState{};
    } else {
        pluginMessage_ = std::string(Tr("安装失败：")) +
                         (error.empty() ? Tr("未知错误") : error);
        pluginMessageError_ = true;
    }
}

void SettingsPage::HandleRepoKeys(const UiInput& input) {
    if (!repoFocused_ || installRunning_.load()) {
        return;
    }
    if (repoMenuOpen_ && (!input.keys.empty() || !input.chars.empty())) {
        CloseRepoMenu();
    }
    bool enter = false;
    for (int key : input.keys) {
        if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
            enter = true;
            break;
        }
    }
    bool changed = TextEditHandleKeys(repoEdit_, input, kRepoEditLimits);
    changed = TextEditHandleChars(repoEdit_, input, kRepoEditLimits) || changed;
    if (changed) {
        pluginMessage_.clear();
        repoEdit_.blinkStart = lastTime_;
    }
    if (enter) {
        StartGithubInstall();
    }
}

float SettingsPage::RepoScrollOffset() const {
    const Rect& field = layout_.pluginRepoField;
    if (!repoFocused_ || repoEdit_.text.empty()) {
        return 0.0f;
    }
    const int textPx = Px(13.0f);
    const float inset = S(12.0f);
    const float available = std::max(
        0.0f, field.w - inset * 2.0f - S(26.0f));
    const std::string before = repoEdit_.text.substr(0, repoEdit_.caret);
    const float caretOffset = fonts_.Measure(before, kFaceRegular, textPx);
    return std::max(0.0f, caretOffset - available);
}

size_t SettingsPage::RepoTextIndexAtX(float mouseX) const {
    const Rect& field = layout_.pluginRepoField;
    const int textPx = Px(13.0f);
    const float inset = S(12.0f);
    const float localX = mouseX - field.x - inset + RepoScrollOffset();
    const std::string& text = repoEdit_.text;
    size_t best = 0;
    float bestDistance = std::fabs(localX);
    size_t index = 0;
    while (index < text.size()) {
        const size_t next = Utf8NextIndex(text, index);
        if (next <= index) {
            break;
        }
        const float width = fonts_.Measure(text.substr(0, next), kFaceRegular, textPx);
        const float distance = std::fabs(width - localX);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
}

void SettingsPage::CloseRepoMenu() {
    repoMenuOpen_ = false;
}

void SettingsPage::ExecuteRepoMenuAction(int item) {
    if (installRunning_.load()) {
        return;
    }
    switch (item) {
    case 0: {
        if (TextEditCutSelection(repoEdit_)) {
            pluginMessage_.clear();
            repoEdit_.blinkStart = lastTime_;
        }
        break;
    }
    case 1:
        (void)TextEditCopySelection(repoEdit_);
        break;
    case 2: {
        if (TextEditPaste(repoEdit_, kRepoEditLimits)) {
            pluginMessage_.clear();
            repoEdit_.blinkStart = lastTime_;
        }
        break;
    }
    case 3:
        repoEdit_.SelectAll();
        repoEdit_.blinkStart = lastTime_;
        break;
    case 4:
        repoEdit_ = TextEditState{};
        pluginMessage_.clear();
        break;
    default:
        break;
    }
    repoDragging_ = false;
    CloseRepoMenu();
}

void SettingsPage::ApplySettingValue(int pluginIndex, int settingIndex,
                                     const std::string& value) {
    const std::vector<PluginInfo> infos = Plugins().List();
    if (pluginIndex < 0 || pluginIndex >= static_cast<int>(infos.size())) return;
    const PluginInfo& info = infos[static_cast<size_t>(pluginIndex)];
    if (settingIndex < 0 || settingIndex >= static_cast<int>(info.settings.size())) return;
    const PluginSettingDef& def = info.settings[static_cast<size_t>(settingIndex)];
    std::string error;
    if (Plugins().SetConfigValue(info.id, def.key, value, &error)) {
        pluginMessage_ = Tr("已更新设置：") + def.label;
        pluginMessageError_ = false;
    } else {
        pluginMessage_ = std::string(Tr("保存设置失败：")) +
                         (error.empty() ? Tr("未知错误") : error);
        pluginMessageError_ = true;
    }
}

void SettingsPage::StartSettingEdit(int pluginIndex, int settingIndex) {
    const std::vector<PluginInfo> infos = Plugins().List();
    if (pluginIndex < 0 || pluginIndex >= static_cast<int>(infos.size())) return;
    const PluginInfo& info = infos[static_cast<size_t>(pluginIndex)];
    if (settingIndex < 0 || settingIndex >= static_cast<int>(info.settings.size())) return;
    const PluginSettingDef& def = info.settings[static_cast<size_t>(settingIndex)];
    if (def.type != "text" && def.type != "number") return;
    if (editingSettingPlugin_ == pluginIndex && editingSettingIndex_ == settingIndex) return;
    if (editingSettingPlugin_ >= 0) CommitSettingEdit(false);
    editingSettingPlugin_ = pluginIndex;
    editingSettingIndex_ = settingIndex;
    settingEditText_ = SettingCurrentValue(info, def);
    settingEditCursor_ = settingEditText_.size();
    repoFocused_ = false;
}

void SettingsPage::CommitSettingEdit(bool cancel) {
    const int pluginIndex = editingSettingPlugin_;
    const int settingIndex = editingSettingIndex_;
    std::string text = settingEditText_;
    editingSettingPlugin_ = -1;
    editingSettingIndex_ = -1;
    settingEditText_.clear();
    settingEditCursor_ = 0;
    if (cancel || pluginIndex < 0 || settingIndex < 0) return;
    const std::vector<PluginInfo> infos = Plugins().List();
    if (pluginIndex >= static_cast<int>(infos.size())) return;
    const PluginInfo& info = infos[static_cast<size_t>(pluginIndex)];
    if (settingIndex >= static_cast<int>(info.settings.size())) return;
    const PluginSettingDef& def = info.settings[static_cast<size_t>(settingIndex)];
    if (def.type == "number") {
        double value = 0.0;
        bool ok = false;
        try {
            size_t used = 0;
            value = std::stod(text, &used);
            while (used < text.size() && (text[used] == ' ' || text[used] == '\t')) ++used;
            ok = used == text.size();
        } catch (...) {
            ok = false;
        }
        if (!ok) {
            pluginMessage_ = Tr("请输入有效数字");
            pluginMessageError_ = true;
            return;
        }
        ApplySettingValue(pluginIndex, settingIndex, FormatSettingNumber(ClampSettingNumber(def, value)));
    } else {
        if (text.size() > 512) text.resize(512);
        ApplySettingValue(pluginIndex, settingIndex, text);
    }
}

void SettingsPage::HandleSettingEditKeys(const UiInput& input) {
    if (editingSettingPlugin_ < 0 || editingSettingIndex_ < 0) return;
    const bool ctrlOnly = input.ctrl && !input.alt;
    if (ctrlOnly && ContainsKey(input, GLFW_KEY_V)) {
        std::string clip = platform::GetClipboardUtf8();
        std::string clean;
        for (char c : clip) {
            if (c != '\r' && c != '\n' && c != '\t' && static_cast<unsigned char>(c) >= 32) {
                clean.push_back(c);
            }
        }
        if (!clean.empty() && settingEditText_.size() < 512) {
            if (settingEditText_.size() + clean.size() > 512) {
                clean.resize(512 - settingEditText_.size());
            }
            settingEditText_.insert(settingEditCursor_, clean);
            settingEditCursor_ += clean.size();
        }
    } else if (ctrlOnly && ContainsKey(input, GLFW_KEY_A)) {
        settingEditCursor_ = 0;
    } else {
        for (uint32_t cp : input.chars) {
            if (cp < 32 || settingEditText_.size() >= 512) continue;
            const std::string encoded = Utf8Encode(cp);
            if (settingEditText_.size() + encoded.size() > 512) continue;
            settingEditText_.insert(settingEditCursor_, encoded);
            settingEditCursor_ += encoded.size();
        }
    }
    for (int key : input.keys) {
        if (key == GLFW_KEY_BACKSPACE) {
            if (settingEditCursor_ > 0) {
                const size_t prev = Utf8PrevIndex(settingEditText_, settingEditCursor_);
                settingEditText_.erase(prev, settingEditCursor_ - prev);
                settingEditCursor_ = prev;
            }
        } else if (key == GLFW_KEY_DELETE) {
            if (settingEditCursor_ < settingEditText_.size()) {
                const size_t next = Utf8NextIndex(settingEditText_, settingEditCursor_);
                settingEditText_.erase(settingEditCursor_, next - settingEditCursor_);
            }
        } else if (key == GLFW_KEY_LEFT) {
            settingEditCursor_ = Utf8PrevIndex(settingEditText_, settingEditCursor_);
        } else if (key == GLFW_KEY_RIGHT) {
            settingEditCursor_ = Utf8NextIndex(settingEditText_, settingEditCursor_);
        } else if (key == GLFW_KEY_HOME) {
            settingEditCursor_ = 0;
        } else if (key == GLFW_KEY_END) {
            settingEditCursor_ = settingEditText_.size();
        } else if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
            CommitSettingEdit(false);
            break;
        } else if (key == GLFW_KEY_ESCAPE) {
            // Caller checks Escape separately and swallows the close request.
            CommitSettingEdit(true);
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
        if (editingSettingPlugin_ >= 0) {
            const bool escape = ContainsKey(input, GLFW_KEY_ESCAPE);
            HandleSettingEditKeys(input);
            if (escape) return;
        } else {
            HandleRepoKeys(input);
        }
    }
    if (captureAction_ >= 0 || capturePlugin_ >= 0) {
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            captureAction_ = -1;
            capturePlugin_ = -1;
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
            if (capturePlugin_ >= 0) {
                const int pluginIndex = capturePlugin_;
                bool conflict = false;
                for (int k = 0; k < kShortcutActionCount; ++k) {
                    if (shortcuts_.Binding(static_cast<ShortcutAction>(k)) == binding) {
                        conflict = true;
                        break;
                    }
                }
                for (int k = 0; !conflict && k < shortcuts_.PluginShortcutCount(); ++k) {
                    if (k != pluginIndex && shortcuts_.PluginShortcutAt(k).binding == binding) {
                        conflict = true;
                    }
                }
                if (conflict) {
                    settingsMessage_ = Tr("该快捷键已被其他操作使用");
                } else {
                    shortcuts_.SetPluginShortcutBinding(pluginIndex, binding);
                    settingsMessage_.clear();
                    SaveShortcuts();
                }
                capturePlugin_ = -1;
                break;
            }
            const auto action = static_cast<ShortcutAction>(captureAction_);
            const int conflict = FindConflict(binding, action);
            if (conflict >= 0) {
                settingsMessage_ = std::string(Tr("该快捷键已被“")) +
                                   ShortcutActionLabel(static_cast<ShortcutAction>(conflict)) +
                                   Tr("”使用");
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
        if (tab_ == Tab::Appearance && languageMenuOpen_) {
            languageMenuOpen_ = false;
            return;
        }
        if (tab_ == Tab::Plugins && repoMenuOpen_) {
            CloseRepoMenu();
            return;
        }
        if (tab_ == Tab::Plugins && repoFocused_) {
            repoFocused_ = false;
            repoDragging_ = false;
            return;
        }
        if (onCloseRequested) {
            onCloseRequested();
        }
        return;
    }

    if ((tab_ == Tab::Appearance || tab_ == Tab::Shortcuts || tab_ == Tab::Plugins) &&
        std::fabs(input.scrollY) > 0.0001f) {
        const Rect& viewport =
            tab_ == Tab::Plugins ? layout_.pluginList : layout_.listViewport;
        if (viewport.contains(mouseX_, mouseY_)) {
            scroll_ = std::clamp(scroll_ - input.scrollY * S(64.0f), 0.0f, layout_.maxScroll);
        }
    }

    if (tab_ == Tab::Plugins && input.mousePressedRight) {
        if (repoMenuOpen_ && layout_.pluginRepoMenu.contains(input.mouseX, input.mouseY)) {
            // Keep the open menu while interacting with it.
        } else if (layout_.pluginRepoField.contains(input.mouseX, input.mouseY)) {
            if (editingSettingPlugin_ >= 0) {
                CommitSettingEdit(false);
            }
            repoFocused_ = true;
            repoDragging_ = false;
            const size_t index = RepoTextIndexAtX(input.mouseX);
            if (!repoEdit_.HasSelection() || index < repoEdit_.SelectionStart() ||
                index > repoEdit_.SelectionEnd()) {
                repoEdit_.SetCaret(index);
            }
            repoEdit_.blinkStart = lastTime_;
            repoMenuOpen_ = true;
        } else if (repoMenuOpen_) {
            CloseRepoMenu();
        }
    }

    if (input.mousePressed) {
        ClearPress();
        if (tab_ == Tab::Plugins && editingSettingPlugin_ >= 0) {
            Rect editRect;
            for (const SettingRowLayout& row : layout_.pluginSettingRows) {
                if (row.pluginIndex == editingSettingPlugin_ &&
                    row.settingIndex == editingSettingIndex_) {
                    editRect = row.type == "number" ? row.valueField : row.control;
                    break;
                }
            }
            if (editRect.w <= 0.0f || !editRect.contains(input.mouseX, input.mouseY)) {
                CommitSettingEdit(false);
            }
        }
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
            if (languageMenuOpen_) {
                bool menuOption = false;
                for (int i = 0; i < 2; ++i) {
                    if (layout_.languageOptions[i].contains(input.mouseX, input.mouseY)) {
                        SetPress(PressKind::LanguageOption, ShortcutAction::Count, i);
                        menuOption = true;
                        break;
                    }
                }
                if (!menuOption) {
                    languageMenuOpen_ = false;
                }
                pressedTheme = true;
            } else if (layout_.languageDropdown.w > 1.0f &&
                       layout_.languageDropdown.contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::LanguageDropdown);
                pressedTheme = true;
            }
            if (!pressedTheme) {
                for (int i = 0; i < 3; ++i) {
                    if (layout_.themeOptions[i].w > 1.0f &&
                        layout_.themeOptions[i].contains(input.mouseX, input.mouseY)) {
                        SetPress(PressKind::ThemeOption, ShortcutAction::Count, i);
                        pressedTheme = true;
                        break;
                    }
                }
            }
            if (!pressedTheme) {
                for (size_t i = 0; i < layout_.pluginThemeOptions.size(); ++i) {
                    if (!layout_.listViewport.contains(input.mouseX, input.mouseY) ||
                        !layout_.pluginThemeOptions[i].contains(input.mouseX, input.mouseY)) {
                        continue;
                    }
                    const std::string id = layout_.pluginThemeIds[i];
                    pluginTheme_ = id;
                    captureAction_ = -1;
                    settingsMessage_.clear();
                    press_ = PressState{};
                    if (onPluginThemeSelected) onPluginThemeSelected(id);
                    pressedTheme = true;
                    break;
                }
            }
        }
        if (tab_ == Tab::Plugins && input.mousePressed) {
            const bool overField = layout_.pluginRepoField.contains(input.mouseX, input.mouseY);
            const bool overMenu =
                repoMenuOpen_ && layout_.pluginRepoMenu.contains(input.mouseX, input.mouseY);
            if (!overField && !overMenu) {
                repoFocused_ = false;
                repoDragging_ = false;
                if (repoMenuOpen_) {
                    CloseRepoMenu();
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
            for (size_t i = 0; i < layout_.pluginShortcutRows.size(); ++i) {
                if (layout_.pluginShortcutRows[i].button.contains(input.mouseX, input.mouseY)) {
                    captureAction_ = -1;
                    capturePlugin_ = static_cast<int>(i);
                    settingsMessage_.clear();
                    press_ = PressState{};
                    break;
                }
            }
        } else if (tab_ == Tab::Plugins) {
            bool handledRepoPress = false;
            if (repoMenuOpen_) {
                if (layout_.pluginRepoMenu.contains(input.mouseX, input.mouseY)) {
                    for (int i = 0; i < 5; ++i) {
                        if (layout_.pluginRepoMenuItems[i].contains(input.mouseX, input.mouseY)) {
                            SetPress(PressKind::RepoMenuItem, ShortcutAction::Count, i);
                            break;
                        }
                    }
                    handledRepoPress = true;
                } else {
                    CloseRepoMenu();
                }
            }
            const bool busy = installRunning_.load();
            if (handledRepoPress) {
                // The context menu item press is handled on release.
            } else if (layout_.pluginRepoField.contains(input.mouseX, input.mouseY)) {
                repoFocused_ = true;
                repoDragging_ = false;
                if (!repoEdit_.text.empty() &&
                    layout_.pluginRepoClear.contains(input.mouseX, input.mouseY)) {
                    if (!busy) {
                        SetPress(PressKind::RepoClear);
                    }
                } else {
                    SetPress(PressKind::RepoField);
                    const size_t index = RepoTextIndexAtX(input.mouseX);
                    const bool nearLastClick =
                        std::fabs(input.mouseX - lastRepoClickX_) <= S(8.0f) &&
                        std::fabs(input.mouseY - lastRepoClickY_) <= S(8.0f) &&
                        input.time - lastRepoClickTime_ <= 0.4 &&
                        input.time >= lastRepoClickTime_;
                    repoClickCount_ = nearLastClick ? std::min(3, repoClickCount_ + 1) : 1;
                    lastRepoClickTime_ = input.time;
                    lastRepoClickX_ = input.mouseX;
                    lastRepoClickY_ = input.mouseY;
                    if (input.shift) {
                        if (!repoEdit_.HasSelection()) {
                            repoEdit_.anchor = repoEdit_.caret;
                        }
                        repoEdit_.caret = index;
                        repoDragging_ = false;
                    } else if (repoClickCount_ == 2) {
                        TextEditSelectWord(repoEdit_, index);
                        repoDragging_ = false;
                    } else if (repoClickCount_ >= 3) {
                        repoEdit_.SelectAll();
                        repoDragging_ = false;
                    } else {
                        repoEdit_.SetCaret(index);
                        repoDragAnchor_ = index;
                        repoDragging_ = !busy;
                    }
                    repoEdit_.blinkStart = lastTime_;
                }
            } else if (layout_.pluginGithubButton.contains(input.mouseX, input.mouseY) &&
                       !busy && !repoEdit_.text.empty()) {
                SetPress(PressKind::GithubInstall);
            } else if (layout_.pluginMirrorToggle.contains(input.mouseX, input.mouseY)) {
                SetPress(PressKind::MirrorToggle);
            } else if (layout_.pluginInstallDiskButton.contains(input.mouseX, input.mouseY) &&
                       !busy) {
                SetPress(PressKind::InstallDisk);
            } else if (layout_.pluginList.contains(input.mouseX, input.mouseY)) {
                bool pressedSetting = false;
                for (const SettingRowLayout& srow : layout_.pluginSettingRows) {
                    if (!srow.row.contains(input.mouseX, input.mouseY)) continue;
                    if (srow.type == "toggle" || srow.type == "select") {
                        if (srow.control.contains(input.mouseX, input.mouseY)) {
                            SetPress(PressKind::PluginSettingControl, ShortcutAction::Count,
                                     srow.pluginIndex);
                            press_.setting = srow.settingIndex;
                            pressedSetting = true;
                            break;
                        }
                    } else if (srow.type == "number") {
                        if (srow.minusButton.contains(input.mouseX, input.mouseY)) {
                            SetPress(PressKind::PluginSettingMinus, ShortcutAction::Count,
                                     srow.pluginIndex);
                            press_.setting = srow.settingIndex;
                            pressedSetting = true;
                            break;
                        }
                        if (srow.plusButton.contains(input.mouseX, input.mouseY)) {
                            SetPress(PressKind::PluginSettingPlus, ShortcutAction::Count,
                                     srow.pluginIndex);
                            press_.setting = srow.settingIndex;
                            pressedSetting = true;
                            break;
                        }
                        if (srow.valueField.contains(input.mouseX, input.mouseY)) {
                            SetPress(PressKind::PluginSettingField, ShortcutAction::Count,
                                     srow.pluginIndex);
                            press_.setting = srow.settingIndex;
                            pressedSetting = true;
                            break;
                        }
                    } else if (srow.type == "text") {
                        if (srow.control.contains(input.mouseX, input.mouseY)) {
                            SetPress(PressKind::PluginSettingField, ShortcutAction::Count,
                                     srow.pluginIndex);
                            press_.setting = srow.settingIndex;
                            pressedSetting = true;
                            break;
                        }
                    }
                }
                if (!pressedSetting) {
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
                            SetPress(PressKind::PluginUninstall, ShortcutAction::Count,
                                     pluginIndex);
                            break;
                        }
                    }
                }
            }
        }
    }

    if (tab_ == Tab::Plugins && repoDragging_ && input.mouseDown && repoFocused_ &&
        editingSettingPlugin_ < 0) {
        const size_t index = RepoTextIndexAtX(input.mouseX);
        if (repoEdit_.anchor != repoDragAnchor_ || repoEdit_.caret != index) {
            repoEdit_.anchor = repoDragAnchor_;
            repoEdit_.caret = index;
            repoEdit_.blinkStart = lastTime_;
        }
    } else if (!input.mouseDown) {
        repoDragging_ = false;
    }

    if (input.mouseReleased) {
        repoDragging_ = false;
        if (IsPressed(PressKind::RepoMenuItem)) {
            const int item = press_.index;
            if (item >= 0 && item < 5 &&
                layout_.pluginRepoMenuItems[item].contains(input.mouseX, input.mouseY)) {
                ExecuteRepoMenuAction(item);
            } else {
                CloseRepoMenu();
            }
        } else if (IsPressed(PressKind::RepoClear)) {
            if (layout_.pluginRepoClear.contains(input.mouseX, input.mouseY) &&
                !repoEdit_.text.empty() && !installRunning_.load()) {
                repoEdit_ = TextEditState{};
                pluginMessage_.clear();
            }
        } else if (IsPressed(PressKind::Tab) && press_.index >= 0 && press_.index < 3 &&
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
                error = Tr("无法打开文件夹选择窗口");
            }
            if (ok) {
                Plugins().Rescan();
                pluginMessage_ = Tr("插件安装成功");
                pluginMessageError_ = false;
            } else if (!error.empty()) {
                pluginMessage_ = std::string(Tr("安装失败：")) + error;
                pluginMessageError_ = true;
            }
        } else if (IsPressed(PressKind::PluginSettingControl) ||
                   IsPressed(PressKind::PluginSettingMinus) ||
                   IsPressed(PressKind::PluginSettingPlus) ||
                   IsPressed(PressKind::PluginSettingField)) {
            const SettingRowLayout* target = nullptr;
            for (const SettingRowLayout& srow : layout_.pluginSettingRows) {
                if (srow.pluginIndex == press_.index && srow.settingIndex == press_.setting) {
                    target = &srow;
                    break;
                }
            }
            const std::vector<PluginInfo> infos = Plugins().List();
            if (target && press_.index >= 0 &&
                press_.index < static_cast<int>(infos.size())) {
                const PluginInfo& info = infos[static_cast<size_t>(press_.index)];
                if (press_.setting >= 0 &&
                    press_.setting < static_cast<int>(info.settings.size())) {
                    const PluginSettingDef& def =
                        info.settings[static_cast<size_t>(press_.setting)];
                    const bool overTarget =
                        IsPressed(PressKind::PluginSettingField)
                            ? (target->type == "number" ? target->valueField : target->control)
                                  .contains(input.mouseX, input.mouseY)
                            : target->control.contains(input.mouseX, input.mouseY);
                    if (IsPressed(PressKind::PluginSettingControl) && overTarget) {
                        const std::string current = SettingCurrentValue(info, def);
                        if (def.type == "toggle") {
                            ApplySettingValue(press_.index, press_.setting,
                                              SettingBool(current) ? "false" : "true");
                        } else if (def.type == "select" && !def.options.empty()) {
                            size_t index = 0;
                            for (size_t i = 0; i < def.options.size(); ++i) {
                                if (def.options[i].value == current) {
                                    index = i;
                                    break;
                                }
                            }
                            index = (index + 1) % def.options.size();
                            ApplySettingValue(press_.index, press_.setting,
                                              def.options[index].value);
                        }
                    } else if (IsPressed(PressKind::PluginSettingMinus) && overTarget) {
                        double value = 0.0;
                        try {
                            value = std::stod(SettingCurrentValue(info, def));
                        } catch (...) {
                            value = 0.0;
                        }
                        value -= def.hasStep ? def.step : 1.0;
                        ApplySettingValue(press_.index, press_.setting,
                                          FormatSettingNumber(ClampSettingNumber(def, value)));
                    } else if (IsPressed(PressKind::PluginSettingPlus) && overTarget) {
                        double value = 0.0;
                        try {
                            value = std::stod(SettingCurrentValue(info, def));
                        } catch (...) {
                            value = 0.0;
                        }
                        value += def.hasStep ? def.step : 1.0;
                        ApplySettingValue(press_.index, press_.setting,
                                          FormatSettingNumber(ClampSettingNumber(def, value)));
                    } else if (IsPressed(PressKind::PluginSettingField) && overTarget) {
                        StartSettingEdit(press_.index, press_.setting);
                    }
                }
            }
        } else if (IsPressed(PressKind::PluginToggle)) {
            const std::vector<PluginInfo> infos = Plugins().List();
            if (press_.index >= 0 && press_.index < static_cast<int>(infos.size())) {
                const PluginInfo& info = infos[static_cast<size_t>(press_.index)];
                std::string error;
                const bool enable = !info.enabled;
                const bool needTrust = enable && info.thirdParty && !info.trusted;
                const bool ok = needTrust ? Plugins().SetTrusted(info.id, true, &error)
                                          : Plugins().SetEnabled(info.id, enable, &error);
                if (ok) {
                    pluginMessage_ =
                        (needTrust ? Tr("已信任并启用：")
                                   : std::string(enable ? Tr("已启用：") : Tr("已禁用："))) +
                        info.name;
                    pluginMessageError_ = false;
                } else {
                    pluginMessage_ = std::string(Tr("操作失败：")) +
                                     (error.empty() ? Tr("未知错误") : error);
                    pluginMessageError_ = true;
                }
            }
        } else if (IsPressed(PressKind::PluginUninstall)) {
            const std::vector<PluginInfo> infos = Plugins().List();
            if (press_.index >= 0 && press_.index < static_cast<int>(infos.size())) {
                const PluginInfo& info = infos[static_cast<size_t>(press_.index)];
                std::string error;
                if (Plugins().Uninstall(info.id, &error)) {
                    pluginMessage_ = Tr("已卸载：") + info.name;
                    pluginMessageError_ = false;
                } else {
                    pluginMessage_ = std::string(Tr("卸载失败：")) +
                                     (error.empty() ? Tr("未知错误") : error);
                    pluginMessageError_ = true;
                }
            }
        } else if (IsPressed(PressKind::LanguageDropdown) &&
                   layout_.languageDropdown.contains(input.mouseX, input.mouseY)) {
            languageMenuOpen_ = !languageMenuOpen_;
        } else if (IsPressed(PressKind::LanguageOption) && press_.index >= 0 &&
                   press_.index < 2 &&
                   layout_.languageOptions[press_.index].contains(input.mouseX,
                                                                  input.mouseY)) {
            const Language next = press_.index == 0 ? Language::English : Language::Chinese;
            languageMenuOpen_ = false;
            if (language_ != next) {
                language_ = next;
                if (onLanguageChanged) {
                    onLanguageChanged(next);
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
            capturePlugin_ = -1;
            settingsMessage_.clear();
            SaveShortcuts();
        } else if (IsPressed(PressKind::ShortcutBinding) &&
                   press_.action != ShortcutAction::Count) {
            const int index = ShortcutIndex(press_.action);
            if (index >= 0 &&
                layout_.shortcutButtons[index].contains(input.mouseX, input.mouseY)) {
                captureAction_ = index;
                capturePlugin_ = -1;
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

        layout.languageHeading = {contentX, themeY + S(44.0f) + S(22.0f), contentWidth,
                                  S(20.0f)};
        const float dropdownWidth = std::min(contentWidth, S(240.0f));
        layout.languageDropdown = {contentX, layout.languageHeading.bottom() + S(8.0f),
                                   dropdownWidth, S(36.0f)};
        const float langMenuPad = S(4.0f);
        const float langOptionHeight = S(34.0f);
        const float langMenuHeight = langOptionHeight * 2.0f + langMenuPad * 2.0f;
        float langMenuY = layout.languageDropdown.bottom() + S(4.0f);
        if (langMenuY + langMenuHeight > height_ - S(8.0f)) {
            langMenuY = std::max(S(8.0f), layout.languageDropdown.y - S(4.0f) -
                                              langMenuHeight);
        }
        layout.languageMenu = {layout.languageDropdown.x, langMenuY, dropdownWidth,
                               langMenuHeight};
        for (int i = 0; i < 2; ++i) {
            layout.languageOptions[i] = {
                layout.languageMenu.x + langMenuPad,
                layout.languageMenu.y + langMenuPad +
                    static_cast<float>(i) * langOptionHeight,
                std::max(0.0f, dropdownWidth - langMenuPad * 2.0f), langOptionHeight};
        }

        const float pluginTop = layout.languageDropdown.bottom() + S(18.0f);
        const float pluginBottom = height_ - S(20.0f);
        layout.listViewport = {contentX, pluginTop, contentWidth,
                               std::max(0.0f, pluginBottom - pluginTop)};
        layout.pluginThemeOptions.clear();
        layout.pluginThemeIds.clear();
        const std::vector<PluginThemeInfo> pluginThemes = Plugins().Themes();
        const float rowHeight = S(38.0f);
        const float rowGap = S(8.0f);
        const float contentHeight =
            pluginThemes.empty()
                ? 0.0f
                : static_cast<float>(pluginThemes.size()) * (rowHeight + rowGap) - rowGap;
        layout.maxScroll = std::max(0.0f, contentHeight - layout.listViewport.h);
        scroll_ = std::clamp(scroll_, 0.0f, layout.maxScroll);
        float pluginThemeY = pluginTop - scroll_;
        for (const PluginThemeInfo& themeInfo : pluginThemes) {
            layout.pluginThemeIds.push_back(themeInfo.id);
            layout.pluginThemeOptions.push_back(
                {contentX, pluginThemeY, std::min(contentWidth, S(360.0f)), rowHeight});
            pluginThemeY += rowHeight + rowGap;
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
        const float clearSize = S(22.0f);
        layout.pluginRepoClear = {
            layout.pluginRepoField.right() - S(6.0f) - clearSize,
            layout.pluginRepoField.y + (rowH - clearSize) * 0.5f, clearSize, clearSize};
        const float menuPad = S(4.0f);
        const float menuItemH = S(30.0f);
        const float menuW = std::min(S(176.0f), std::max(S(120.0f), contentWidth));
        const float menuH = menuItemH * 5.0f + menuPad * 2.0f;
        float menuX = layout.pluginRepoField.x;
        if (menuX + menuW > width_ - S(8.0f)) {
            menuX = std::max(S(8.0f), width_ - S(8.0f) - menuW);
        }
        float menuY = layout.pluginRepoField.bottom() + S(4.0f);
        if (menuY + menuH > height_ - S(8.0f)) {
            menuY = std::max(S(8.0f), layout.pluginRepoField.y - S(4.0f) - menuH);
        }
        layout.pluginRepoMenu = {menuX, menuY, menuW, menuH};
        for (int i = 0; i < 5; ++i) {
            layout.pluginRepoMenuItems[i] = {
                menuX + menuPad, menuY + menuPad + static_cast<float>(i) * menuItemH,
                std::max(0.0f, menuW - menuPad * 2.0f), menuItemH};
        }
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
        const float baseCardH = S(88.0f);
        const float cardGap = S(8.0f);
        const float settingRowH = S(34.0f);
        const float total = [&]() {
            float sum = 0.0f;
            for (size_t i = 0; i < infos.size(); ++i) {
                const float extra = infos[i].settings.empty()
                                        ? 0.0f
                                        : S(4.0f) +
                                              static_cast<float>(infos[i].settings.size()) *
                                                  settingRowH;
                sum += baseCardH + extra;
                if (i + 1 < infos.size()) sum += cardGap;
            }
            return sum;
        }();
        layout.maxScroll = std::max(0.0f, total - layout.pluginList.h);
        scroll_ = std::clamp(scroll_, 0.0f, layout.maxScroll);

        const float toggleW = S(92.0f);
        const float uninstallW = S(56.0f);
        const float btnH = S(28.0f);
        float y = listTop - scroll_;
        for (size_t i = 0; i < infos.size(); ++i) {
            const PluginInfo& info = infos[i];
            const float settingsH =
                info.settings.empty()
                    ? 0.0f
                    : S(4.0f) + static_cast<float>(info.settings.size()) * settingRowH;
            const float cardH = baseCardH + settingsH;
            const Rect row{contentX, y, contentWidth, cardH};
            layout.pluginRows.push_back(row);
            layout.pluginRowIndices.push_back(static_cast<int>(i));
            const Rect uninstall{row.right() - S(12.0f) - uninstallW, row.y + S(10.0f),
                                 uninstallW, btnH};
            const Rect toggle{uninstall.x - S(8.0f) - toggleW, uninstall.y, toggleW, btnH};
            layout.pluginToggleButtons.push_back(toggle);
            layout.pluginUninstallButtons.push_back(uninstall);

            float settingY = row.y + baseCardH + S(2.0f);
            const float rowX = contentX + S(14.0f);
            const float rowW = std::max(0.0f, contentWidth - S(28.0f));
            const float controlW =
                std::min(S(190.0f), std::max(S(110.0f), rowW * 0.42f));
            for (size_t s = 0; s < info.settings.size(); ++s) {
                const PluginSettingDef& def = info.settings[s];
                SettingRowLayout srow;
                srow.pluginIndex = static_cast<int>(i);
                srow.settingIndex = static_cast<int>(s);
                srow.pluginId = info.id;
                srow.key = def.key;
                srow.type = def.type;
                srow.row = {rowX, settingY, rowW, settingRowH};
                const float controlH = S(26.0f);
                const float controlY = settingY + (settingRowH - controlH) * 0.5f;
                const float controlX = rowX + rowW - controlW;
                srow.control = {controlX, controlY, controlW, controlH};
                srow.label = {rowX, settingY, std::max(0.0f, controlX - S(10.0f) - rowX),
                              settingRowH};
                if (def.type == "number") {
                    const float btnW = S(26.0f);
                    srow.minusButton = {controlX, controlY, btnW, controlH};
                    srow.plusButton = {controlX + controlW - btnW, controlY, btnW, controlH};
                    srow.valueField = {srow.minusButton.right() + S(4.0f), controlY,
                                       std::max(0.0f, controlW - btnW * 2.0f - S(8.0f)),
                                       controlH};
                } else {
                    srow.valueField = srow.control;
                }
                layout.pluginSettingRows.push_back(std::move(srow));
                settingY += settingRowH;
            }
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
        {
            std::string lastPluginCategory;
            for (int i = 0; i < shortcuts_.PluginShortcutCount(); ++i) {
                const PluginShortcutDef& def = shortcuts_.PluginShortcutAt(i);
                if (def.category != lastPluginCategory) {
                    contentHeight += headerHeight;
                    lastPluginCategory = def.category;
                }
                contentHeight += rowHeight;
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

        // Plugin shortcuts (registered at runtime) follow the built-in
        // categories and are grouped by their own category strings.
        layout.pluginShortcutRows.clear();
        std::string lastPluginCategory;
        for (int i = 0; i < shortcuts_.PluginShortcutCount(); ++i) {
            const PluginShortcutDef& def = shortcuts_.PluginShortcutAt(i);
            PluginShortcutLayout row;
            if (def.category != lastPluginCategory) {
                row.header = {contentX, listTop + cursor - scroll_, contentWidth, headerHeight};
                cursor += headerHeight;
                lastPluginCategory = def.category;
            }
            const float rowY = listTop + cursor - scroll_;
            row.row = {contentX, rowY, contentWidth, rowHeight};
            row.button = {contentRight - buttonWidth, rowY + (rowHeight - buttonHeight) * 0.5f,
                          buttonWidth, buttonHeight};
            layout.pluginShortcutRows.push_back(row);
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
        if (languageMenuOpen_) {
            if (layout_.languageMenu.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
            }
            return;
        }
        if (layout_.languageDropdown.w > 1.0f &&
            layout_.languageDropdown.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
        for (const Rect& option : layout_.themeOptions) {
            if (option.w > 1.0f && option.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        for (const Rect& option : layout_.pluginThemeOptions) {
            if (option.w > 1.0f && layout_.listViewport.contains(mouseX_, mouseY_) &&
                option.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        return;
    }
    if (tab_ == Tab::Plugins) {
        if (repoMenuOpen_ && layout_.pluginRepoMenu.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
        if (layout_.pluginRepoField.contains(mouseX_, mouseY_)) {
            if (!repoEdit_.text.empty() &&
                layout_.pluginRepoClear.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
            } else {
                cursor_ = CursorType::IBeam;
            }
            return;
        }
        if (layout_.pluginGithubButton.contains(mouseX_, mouseY_) ||
            layout_.pluginInstallDiskButton.contains(mouseX_, mouseY_) ||
            layout_.pluginMirrorToggle.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Hand;
            return;
        }
        for (const SettingRowLayout& srow : layout_.pluginSettingRows) {
            if (!srow.row.contains(mouseX_, mouseY_)) continue;
            if (srow.type == "text" && srow.control.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::IBeam;
                return;
            }
            if (srow.type == "number" && srow.valueField.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::IBeam;
                return;
            }
            if (srow.type == "toggle" || srow.type == "select") {
                if (srow.control.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            } else if (srow.type == "number") {
                if (srow.minusButton.contains(mouseX_, mouseY_) ||
                    srow.plusButton.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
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
        for (const PluginShortcutLayout& row : layout_.pluginShortcutRows) {
            if (row.button.contains(mouseX_, mouseY_)) {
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
                     BaselineInRect(layout_.sidebarTitle, kFaceBold, sidebarTitlePx), Tr("设置"),
                     kFaceBold, sidebarTitlePx, theme_.text);

    const int tabPx = Px(14.0f);
    const char* tabLabels[3] = {Tr("界面"), Tr("快捷键"), Tr("插件")};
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
                     BaselineInRect(layout_.appearanceHeading, kFaceBold, headingPx), Tr("界面"),
                     kFaceBold, headingPx, theme_.text);
    const int appearanceHintPx = Px(12.0f);
    drawList.AddText(fonts_, layout_.appearanceHint.x,
                     BaselineInRect(layout_.appearanceHint, kFaceRegular, appearanceHintPx),
                     Tr("主题"), kFaceRegular, appearanceHintPx, theme_.textFaint);

    const ThemeMode modes[3] = {ThemeMode::System, ThemeMode::Light, ThemeMode::Dark};
    for (int i = 0; i < 3; ++i) {
        const Rect& option = layout_.themeOptions[i];
        if (option.w <= 1.0f) {
            continue;
        }
        const ThemeMode mode = modes[i];
        const bool selected = pluginTheme_.empty() && themeMode_ == mode;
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

    // ---- 语言 ----
    const int languageHeadingPx = Px(12.0f);
    drawList.AddText(fonts_, layout_.languageHeading.x,
                     BaselineInRect(layout_.languageHeading, kFaceRegular, languageHeadingPx),
                     Tr("语言"), kFaceRegular, languageHeadingPx, theme_.textDim);
    const Rect& dropdown = layout_.languageDropdown;
    if (dropdown.w > 1.0f) {
        const bool hovered = !languageMenuOpen_ && dropdown.contains(mouseX_, mouseY_);
        Color background = hovered ? theme_.menuHover : theme_.fieldBg;
        Color border = theme_.fieldBorder;
        if (languageMenuOpen_) {
            border = theme_.accent;
        }
        drawList.AddRoundedRect(dropdown, S(7.0f), background);
        drawList.AddRoundedRectOutline(dropdown, S(7.0f),
                                       languageMenuOpen_ ? std::max(1.5f, S(1.5f))
                                                         : std::max(1.0f, S(1.0f)),
                                       border);
        const int valuePx = Px(13.0f);
        drawList.AddTextEllipsized(
            fonts_, dropdown.x + S(10.0f), BaselineInRect(dropdown, kFaceRegular, valuePx),
            LanguageLabel(language_), kFaceRegular, valuePx, theme_.text,
            std::max(0.0f, dropdown.w - S(40.0f)));
        Rect chevron{dropdown.right() - S(24.0f), dropdown.y + (dropdown.h - S(12.0f)) * 0.5f,
                     S(12.0f), S(12.0f)};
        icons::Chevron(drawList, chevron, false, theme_.textDim);
    }

    if (languageMenuOpen_ && layout_.languageMenu.w > 1.0f) {
        const Rect& menu = layout_.languageMenu;
        drawList.AddRoundedRect(menu, S(8.0f), theme_.menuBg);
        drawList.AddRoundedRectOutline(menu, S(8.0f), std::max(1.0f, S(1.0f)),
                                       theme_.menuBorder);
        const Language options[2] = {Language::English, Language::Chinese};
        const int itemPx = Px(13.0f);
        for (int i = 0; i < 2; ++i) {
            const Rect& item = layout_.languageOptions[i];
            const bool selected = language_ == options[i];
            const bool hovered =
                menu.contains(mouseX_, mouseY_) && item.contains(mouseX_, mouseY_);
            if (hovered) {
                drawList.AddRoundedRect(item, S(6.0f), theme_.menuHover);
            }
            drawList.AddText(fonts_, item.x + S(10.0f),
                             BaselineInRect(item, kFaceRegular, itemPx),
                             LanguageLabel(options[i]), kFaceRegular, itemPx,
                             selected ? theme_.text : theme_.textDim);
            if (selected) {
                Rect check{item.right() - S(24.0f), item.y + (item.h - S(12.0f)) * 0.5f,
                           S(12.0f), S(12.0f)};
                icons::Check(drawList, check, theme_.accent);
            }
        }
    }

    drawList.SetScissor(layout_.listViewport);
    for (size_t i = 0; i < layout_.pluginThemeOptions.size(); ++i) {
        if (i >= layout_.pluginThemeIds.size()) break;
        const std::string& themeId = layout_.pluginThemeIds[i];
        const Rect& option = layout_.pluginThemeOptions[i];
        if (option.bottom() < layout_.listViewport.y ||
            option.y > layout_.listViewport.bottom()) {
            continue;
        }
        Theme preview;
        const bool built = Plugins().BuildPluginTheme(themeId, &preview);
        const bool selected = pluginTheme_ == themeId;
        const bool hovered = option.contains(mouseX_, mouseY_);
        Color background = hovered ? theme_.menuHover : theme_.fieldBg;
        Color border = theme_.fieldBorder;
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.20f : 0.12f);
            border = theme_.accent;
        }
        drawList.AddRoundedRect(option, S(8.0f), background);
        drawList.AddRoundedRectOutline(option, S(8.0f),
                                       selected ? std::max(1.5f, S(1.5f)) : std::max(1.0f, S(1.0f)),
                                       border);
        const Rect swatch{option.x + S(12.0f), option.y + S(10.0f), S(18.0f), S(18.0f)};
        drawList.AddRect(swatch, built ? preview.contentBg : theme_.fieldBg);
        drawList.AddRect({swatch.x, swatch.y, swatch.w, S(9.0f)},
                         built ? preview.navBg : theme_.navBg);
        drawList.AddRect({swatch.x + S(2.0f), swatch.bottom() - S(4.0f), S(14.0f), S(3.0f)},
                         built ? preview.accent : theme_.accent);
        drawList.AddRoundedRectOutline(swatch, S(3.5f), std::max(1.0f, S(1.0f)),
                                       WithAlpha(theme_.textDim, 190));
        std::string label = themeId;
        for (const PluginThemeInfo& info : Plugins().Themes()) {
            if (info.id == themeId) {
                label = info.label;
                break;
            }
        }
        const int labelPx = Px(13.0f);
        drawList.AddTextEllipsized(
            fonts_, swatch.right() + S(10.0f),
            BaselineInRect(option, kFaceRegular, labelPx), label, kFaceRegular, labelPx,
            selected ? theme_.text : theme_.textDim,
            std::max(0.0f, option.right() - swatch.right() - S(80.0f)));
        const std::string tag = Tr("插件主题");
        const int tagPx = Px(11.0f);
        drawList.AddText(fonts_, option.right() - S(12.0f) -
                                      fonts_.Measure(tag, kFaceRegular, tagPx),
                         BaselineInRect(option, kFaceRegular, tagPx), tag, kFaceRegular, tagPx,
                         theme_.textFaint);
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
    } else if (tab_ == Tab::Shortcuts) {
    drawList.AddText(fonts_, layout_.heading.x,
                     BaselineInRect(layout_.heading, kFaceBold, headingPx), Tr("快捷键"),
                     kFaceBold, headingPx, theme_.text);

    const int hintPx = Px(12.0f);
    std::string hint = Tr("点击右侧按键可重新绑定快捷键");
    Color hintColor = theme_.textFaint;
    if (captureAction_ >= 0 || capturePlugin_ >= 0) {
        hint = Tr("按下新的快捷键，按 Esc 取消");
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
            capturing ? Tr("按下快捷键…") : shortcuts_.Display(action);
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
    for (size_t pi = 0; pi < layout_.pluginShortcutRows.size(); ++pi) {
        if (pi >= static_cast<size_t>(shortcuts_.PluginShortcutCount())) break;
        const PluginShortcutLayout& pluginRow = layout_.pluginShortcutRows[pi];
        const PluginShortcutDef& def = shortcuts_.PluginShortcutAt(static_cast<int>(pi));
        if (pluginRow.header.h > 0.0f && pluginRow.header.bottom() >= layout_.listViewport.y &&
            pluginRow.header.y <= layout_.listViewport.bottom()) {
            drawList.AddText(fonts_, pluginRow.header.x + S(2.0f),
                             BaselineInRect(pluginRow.header, kFaceBold, categoryPx),
                             def.category, kFaceBold, categoryPx, theme_.textDim);
        }
        const Rect& row = pluginRow.row;
        const Rect& button = pluginRow.button;
        if (row.bottom() < layout_.listViewport.y || row.y > layout_.listViewport.bottom()) {
            continue;
        }
        drawList.AddTextEllipsized(fonts_, row.x + S(2.0f),
                                   BaselineInRect(row, kFaceRegular, labelPx), def.label,
                                   kFaceRegular, labelPx, theme_.text,
                                   std::max(0.0f, button.x - S(12.0f) - row.x - S(2.0f)));
        const bool capturing = capturePlugin_ == static_cast<int>(pi);
        const bool hover = !capturing && button.contains(mouseX_, mouseY_);
        Color background = capturing ? Mix(theme_.fieldBg, theme_.accent, 0.18f)
                                     : (hover ? theme_.menuHover : theme_.fieldBg);
        Color border = capturing || hover ? Mix(theme_.fieldBorder, theme_.accent, 0.6f)
                                          : theme_.fieldBorder;
        drawList.AddRoundedRect(button, S(8.0f), background);
        drawList.AddRoundedRectOutline(button, S(8.0f), std::max(1.0f, S(1.0f)), border);
        const std::string text = capturing
                                     ? Tr("按下快捷键…")
                                     : shortcuts_.DisplayPluginShortcut(static_cast<int>(pi));
        const float textWidth = fonts_.Measure(text, kFaceRegular, keyPx);
        const float available = std::max(0.0f, button.w - S(16.0f));
        drawList.AddTextEllipsized(
            fonts_, button.center().x - std::min(textWidth, available) * 0.5f,
            BaselineInRect(button, kFaceRegular, keyPx), text, kFaceRegular, keyPx,
            capturing ? theme_.accent : theme_.text, available);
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
    const float restoreTextWidth = fonts_.Measure(Tr("恢复默认"), kFaceRegular, restorePx);
    drawList.AddText(fonts_,
                     layout_.restoreButton.center().x - restoreTextWidth * 0.5f,
                     BaselineInRect(layout_.restoreButton, kFaceRegular, restorePx),
                     Tr("恢复默认"), kFaceRegular, restorePx, theme_.text);
    } else {
        DrawPluginsTab(drawList);
    }
}

void SettingsPage::DrawPluginsTab(DrawList& drawList) {
    const int headingPx = Px(15.0f);
    drawList.AddText(fonts_, layout_.heading.x,
                     BaselineInRect(layout_.heading, kFaceBold, headingPx), Tr("插件"),
                     kFaceBold, headingPx, theme_.text);
    const int hintPx = Px(12.0f);
    drawList.AddTextEllipsized(fonts_, layout_.hint.x,
                               BaselineInRect(layout_.hint, kFaceRegular, hintPx),
                               Tr("安装并管理原生 C++ 插件（DLL）"), kFaceRegular, hintPx,
                               theme_.textFaint, layout_.hint.w);

    const bool busy = installRunning_.load();
    const bool canInstallGithub = !busy && !repoEdit_.text.empty();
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
        const bool hasText = !repoEdit_.text.empty();
        const float reserve = hasText ? S(26.0f) : 0.0f;
        const float available = std::max(0.0f, field.w - inset * 2.0f - reserve);
        const Rect textClip{field.x + S(2.0f), field.y + S(2.0f),
                            std::max(0.0f, field.w - S(4.0f) - reserve),
                            std::max(0.0f, field.h - S(4.0f))};
        drawList.SetScissor(textClip);
        if (!hasText) {
            drawList.AddTextEllipsized(fonts_, field.x + inset, baseline,
                                       Tr("GitHub 仓库，例如 owner/repo"), kFaceRegular, textPx,
                                       theme_.textFaint,
                                       std::max(0.0f, field.w - inset * 2.0f));
        } else {
            const float scrollOffset = RepoScrollOffset();
            const float caretOffset = fonts_.Measure(
                repoEdit_.text.substr(0, repoEdit_.caret), kFaceRegular, textPx);
            if (repoFocused_ && repoEdit_.HasSelection()) {
                const float startWidth = fonts_.Measure(
                    repoEdit_.text.substr(0, repoEdit_.SelectionStart()), kFaceRegular,
                    textPx);
                const float endWidth = fonts_.Measure(
                    repoEdit_.text.substr(0, repoEdit_.SelectionEnd()), kFaceRegular, textPx);
                const float sx = field.x + inset + startWidth - scrollOffset;
                const float ex = field.x + inset + endWidth - scrollOffset;
                if (ex > sx) {
                    drawList.AddRect({sx, field.y + S(7.0f), ex - sx,
                                      std::max(0.0f, field.h - S(14.0f))},
                                     WithAlpha(theme_.accent, 72));
                }
            }
            drawList.AddText(fonts_, field.x + inset - scrollOffset, baseline,
                             repoEdit_.text, kFaceRegular, textPx, theme_.text);
            const double blink =
                std::fmod(std::max(0.0, lastTime_ - repoEdit_.blinkStart), 1.0);
            if (repoFocused_ && blink < 0.55) {
                const float caretX = field.x + inset + caretOffset - scrollOffset;
                if (caretX >= textClip.x - S(1.0f) &&
                    caretX <= textClip.right() + S(1.0f)) {
                    drawList.AddRect(
                        {caretX, field.y + S(8.0f), std::max(1.0f, S(1.5f)),
                         std::max(0.0f, field.h - S(16.0f))},
                        theme_.accent);
                }
            }
        }
        drawList.ResetScissor();
        if (hasText) {
            const Rect& clear = layout_.pluginRepoClear;
            const bool hover = !busy && clear.contains(mouseX_, mouseY_);
            const bool pressed = !busy && IsPressed(PressKind::RepoClear);
            if (hover || pressed) {
                drawList.AddRoundedRect(clear, S(6.0f),
                                        pressed ? theme_.fieldBorder : theme_.menuHover);
            }
            const int clearPx = Px(15.0f);
            const std::string glyph = "×";
            const float glyphWidth = fonts_.Measure(glyph, kFaceRegular, clearPx);
            drawList.AddText(fonts_, clear.center().x - glyphWidth * 0.5f,
                             BaselineInRect(clear, kFaceRegular, clearPx), glyph,
                             kFaceRegular, clearPx,
                             busy ? theme_.textFaint
                                  : (hover || pressed ? theme_.text : theme_.textDim));
        }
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
        const std::string label = busy ? Tr("正在安装…") : Tr("从 GitHub 安装");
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
        const std::string label = Tr("从磁盘安装");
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
                         BaselineInRect(toggle, kFaceRegular, px), Tr("使用国内镜像"),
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
        const std::string empty = Tr("尚未安装插件，可从上方 GitHub 仓库或本地磁盘安装");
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
            meta = Tr("作者：") + info.author;
        }
        const char* status = "";
        if (info.thirdParty && !info.trusted) {
            status = Tr("第三方插件 · 需要信任");
        } else if (!info.enabled) {
            status = Tr("已禁用");
        } else if (!info.error.empty()) {
            status = Tr("加载失败");
        } else if (info.loaded) {
            status = Tr("已启用");
        } else {
            status = Tr("已启用（未加载）");
        }
        if (!meta.empty()) {
            meta += "  ·  ";
        }
        if (info.thirdParty) meta += Tr("第三方  ·  ");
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
                std::string(Tr("ID：")) + info.id, kFaceRegular, descPx, theme_.textFaint, textWidth);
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
            const bool needTrust = info.thirdParty && !info.trusted;
            const std::string label =
                needTrust ? Tr("信任并启用") : (info.enabled ? Tr("禁用") : Tr("启用"));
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
            const std::string label = Tr("卸载");
            const int px = Px(12.0f);
            const float width = fonts_.Measure(label, kFaceRegular, px);
            drawList.AddText(fonts_, uninstallBtn.center().x - width * 0.5f,
                             BaselineInRect(uninstallBtn, kFaceRegular, px), label,
                             kFaceRegular, px, hover ? theme_.danger : theme_.textDim);
        }

        // ---- Plugin-declared settings ----
        if (!info.settings.empty()) {
            const int settingLabelPx = Px(12.0f);
            const int fieldPx = Px(12.0f);
            drawList.AddRect({card.x + S(14.0f), card.y + S(88.0f) - S(5.0f),
                              std::max(0.0f, card.w - S(28.0f)), std::max(1.0f, S(1.0f))},
                             WithAlpha(theme_.divider, 180));
            for (const SettingRowLayout& srow : layout_.pluginSettingRows) {
                if (srow.pluginIndex != pluginIndex) continue;
                if (srow.settingIndex < 0 ||
                    srow.settingIndex >= static_cast<int>(info.settings.size())) {
                    continue;
                }
                const PluginSettingDef& def =
                    info.settings[static_cast<size_t>(srow.settingIndex)];
                const std::string value = SettingCurrentValue(info, def);
                const bool editing = editingSettingPlugin_ == pluginIndex &&
                                     editingSettingIndex_ == srow.settingIndex;
                drawList.AddTextEllipsized(
                    fonts_, srow.label.x,
                    BaselineInRect(srow.label, kFaceRegular, settingLabelPx),
                    def.label, kFaceRegular, settingLabelPx, theme_.textDim,
                    srow.label.w);
                if (def.type == "toggle") {
                    const bool on = SettingBool(value);
                    const float boxSize = S(18.0f);
                    const bool hover = srow.control.contains(mouseX_, mouseY_);
                    const Rect box{srow.control.x,
                                   srow.control.y + (srow.control.h - boxSize) * 0.5f,
                                   boxSize, boxSize};
                    drawList.AddRoundedRect(box, S(4.0f), on ? theme_.accent : theme_.fieldBg);
                    drawList.AddRoundedRectOutline(
                        box, S(4.0f), border,
                        on ? theme_.accent
                           : (hover ? Mix(theme_.fieldBorder, theme_.text, 0.3f)
                                    : theme_.fieldBorder));
                    if (on) {
                        const Vec2 check[3] = {
                            {box.x + box.w * 0.24f, box.y + box.h * 0.52f},
                            {box.x + box.w * 0.43f, box.y + box.h * 0.70f},
                            {box.x + box.w * 0.77f, box.y + box.h * 0.32f},
                        };
                        drawList.AddPolyline(check, 3, std::max(1.5f, S(1.8f)),
                                             theme_.accentText);
                    }
                    drawList.AddText(
                        fonts_, box.right() + S(8.0f),
                        BaselineInRect(srow.control, kFaceRegular, settingLabelPx),
                        on ? Tr("开启") : Tr("关闭"), kFaceRegular, settingLabelPx,
                        hover ? theme_.text : theme_.textDim);
                } else if (def.type == "select") {
                    const bool hover = srow.control.contains(mouseX_, mouseY_);
                    const bool pressed = IsPressed(PressKind::PluginSettingControl,
                                                   ShortcutAction::Count, pluginIndex) &&
                                         press_.setting == srow.settingIndex;
                    const Color bg = pressed
                                         ? theme_.fieldBorder
                                         : (hover ? theme_.menuHover : theme_.fieldBg);
                    drawList.AddRoundedRect(srow.control, S(7.0f), bg);
                    drawList.AddRoundedRectOutline(
                        srow.control, S(7.0f), border,
                        hover ? Mix(theme_.fieldBorder, theme_.text, 0.25f)
                              : theme_.fieldBorder);
                    const std::string label = SettingOptionLabel(def, value);
                    drawList.AddTextEllipsized(
                        fonts_, srow.control.x + S(9.0f),
                        BaselineInRect(srow.control, kFaceRegular, fieldPx),
                        label, kFaceRegular, fieldPx, theme_.text,
                        std::max(0.0f, srow.control.w - S(30.0f)));
                    const float ax = srow.control.right() - S(14.0f);
                    const float ay = srow.control.center().y;
                    const Vec2 arrow[3] = {{ax, ay - S(2.5f)},
                                           {ax + S(4.5f), ay + S(2.5f)},
                                           {ax + S(9.0f), ay - S(2.5f)}};
                    drawList.AddPolyline(arrow, 3, std::max(1.2f, S(1.4f)), theme_.textDim);
                } else {
                    // Text and number fields share an editable value box.
                    const Rect& field = srow.type == "number" ? srow.valueField : srow.control;
                    if (srow.type == "number") {
                        const bool minusHover = srow.minusButton.contains(mouseX_, mouseY_);
                        const bool plusHover = srow.plusButton.contains(mouseX_, mouseY_);
                        auto drawStep = [&](const Rect& btn, const char* glyph, bool hover) {
                            drawList.AddRoundedRect(
                                btn, S(6.0f),
                                hover ? theme_.menuHover : theme_.fieldBg);
                            drawList.AddRoundedRectOutline(btn, S(6.0f), border,
                                                           theme_.fieldBorder);
                            const float gw = fonts_.Measure(glyph, kFaceRegular, Px(13.0f));
                            drawList.AddText(
                                fonts_, btn.center().x - gw * 0.5f,
                                BaselineInRect(btn, kFaceRegular, Px(13.0f)), glyph,
                                kFaceRegular, Px(13.0f),
                                hover ? theme_.text : theme_.textDim);
                        };
                        drawStep(srow.minusButton, "-", minusHover);
                        drawStep(srow.plusButton, "+", plusHover);
                    }
                    const bool hover = field.contains(mouseX_, mouseY_);
                    const Color bg =
                        editing ? Mix(theme_.fieldBg, theme_.accent, 0.08f)
                                : (hover ? theme_.menuHover : theme_.fieldBg);
                    const Color outline = editing
                                              ? theme_.fieldBorderFocus
                                              : (hover ? Mix(theme_.fieldBorder,
                                                             theme_.text, 0.25f)
                                                       : theme_.fieldBorder);
                    drawList.AddRoundedRect(field, S(7.0f), bg);
                    drawList.AddRoundedRectOutline(
                        field, S(7.0f),
                        editing ? std::max(1.5f, S(1.5f)) : border, outline);
                    const int textPx = fieldPx;
                    const float inset = S(8.0f);
                    const float baseline = BaselineInRect(field, kFaceRegular, textPx);
                    const Rect inner = InsetRect(field, S(2.0f));
                    drawList.SetScissor(inner);
                    if (editing) {
                        const std::string before = settingEditText_.substr(0, settingEditCursor_);
                        const float caretOffset =
                            fonts_.Measure(before, kFaceRegular, textPx);
                        const float available = std::max(0.0f, field.w - inset * 2.0f);
                        const float scrollOffset =
                            std::max(0.0f, caretOffset - available);
                        drawList.AddText(fonts_, field.x + inset - scrollOffset, baseline,
                                         settingEditText_, kFaceRegular, textPx, theme_.text);
                        if (std::fmod(lastTime_, 1.0) < 0.55) {
                            const float caretX =
                                field.x + inset + caretOffset - scrollOffset;
                            drawList.AddRect(
                                {caretX, field.y + S(6.0f), std::max(1.0f, S(1.5f)),
                                 std::max(0.0f, field.h - S(12.0f))},
                                theme_.accent);
                        }
                    } else if (value.empty() && def.type == "text") {
                        drawList.AddTextEllipsized(
                            fonts_, field.x + inset, baseline,
                            def.type == "number" ? "0" : Tr("输入文本"), kFaceRegular, textPx,
                            theme_.textFaint, std::max(0.0f, field.w - inset * 2.0f));
                    } else {
                        drawList.AddTextEllipsized(
                            fonts_, field.x + inset, baseline, value, kFaceRegular, textPx,
                            theme_.text, std::max(0.0f, field.w - inset * 2.0f));
                    }
                    drawList.ResetScissor();
                }
            }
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

    // ---- Repository input context menu ----
    if (repoMenuOpen_) {
        const Rect& menu = layout_.pluginRepoMenu;
        drawList.AddRoundedRect({menu.x + S(2.0f), menu.y + S(4.0f), menu.w, menu.h},
                                S(9.0f), theme_.shadow);
        drawList.AddRoundedRect(menu, S(9.0f), theme_.menuBg);
        drawList.AddRoundedRectOutline(menu, S(9.0f), border, theme_.menuBorder);
        const bool hasSelection = repoEdit_.HasSelection();
        const bool hasText = !repoEdit_.text.empty();
        const int labelPx = Px(13.0f);
        const int shortcutPx = Px(11.0f);
        for (int i = 0; i < 5; ++i) {
            const Rect& item = layout_.pluginRepoMenuItems[i];
            const bool enabled =
                i == 0 || i == 1 ? hasSelection : (i == 4 ? hasText : true);
            const bool hover = enabled && item.contains(mouseX_, mouseY_);
            if (hover) {
                drawList.AddRoundedRect(item, S(5.0f), theme_.menuHover);
            }
            drawList.AddText(
                fonts_, item.x + S(10.0f),
                BaselineInRect(item, kFaceRegular, labelPx), RepoMenuLabel(i),
                kFaceRegular, labelPx,
                enabled ? (hover ? theme_.text : theme_.textDim) : theme_.textFaint);
            if (kRepoMenuShortcuts[i][0] != '\0') {
                const float shortcutWidth = fonts_.Measure(kRepoMenuShortcuts[i],
                                                           kFaceRegular, shortcutPx);
                drawList.AddText(
                    fonts_, item.right() - S(10.0f) - shortcutWidth,
                    BaselineInRect(item, kFaceRegular, shortcutPx), kRepoMenuShortcuts[i],
                    kFaceRegular, shortcutPx,
                    enabled ? theme_.textFaint : WithAlpha(theme_.textFaint, 140));
            }
            if (i == 3) {
                drawList.AddRect({menu.x + S(8.0f),
                                  layout_.pluginRepoMenuItems[4].y - S(0.5f),
                                  std::max(0.0f, menu.w - S(16.0f)),
                                  std::max(1.0f, S(1.0f))},
                                 WithAlpha(theme_.divider, 200));
            }
        }
    }
}

} // namespace intro
