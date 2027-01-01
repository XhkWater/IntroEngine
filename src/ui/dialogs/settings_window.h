#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "render/font.h"
#include "render/theme.h"
#include "core/i18n.h"
#include "core/ui_types.h"

struct GLFWwindow;
struct GLFWcursor;

namespace intro {

class DrawList;
class SettingsPage;
class ShortcutManager;
class UiRenderer;
class VulkanContext;

class SettingsWindow {
public:
    SettingsWindow();
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    bool Create(ShortcutManager& shortcuts, const std::filesystem::path& settingsPath,
                bool darkTheme, bool showWindow = true, bool enableValidation = false,
                GLFWwindow* anchor = nullptr, ThemeMode themeMode = ThemeMode::System);
    void Destroy();
    void ApplyTheme(bool darkTheme);
    void SetThemeMode(ThemeMode mode);
    void SetPluginTheme(const std::string& id);
    void SetLanguage(Language language);
    bool RenderFrame();

    bool ShouldClose() const;
    bool Exists() const { return window_ != nullptr; }
    GLFWwindow* Window() const { return window_; }

    std::function<void(ThemeMode)> onThemeModeChanged;
    std::function<void(const std::string&)> onPluginThemeSelected;
    std::function<void(Language)> onLanguageChanged;

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    static HBRUSH MakeBackgroundBrush(bool dark);

    static void KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void CharCallback(GLFWwindow* window, unsigned int codepoint);
    static void MouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static void ContentScaleCallback(GLFWwindow* window, float xscale, float yscale);

    UiInput BuildInput(int framebufferWidth, int framebufferHeight, int windowWidth,
                       int windowHeight) const;
    void ResetInputEdges();
    void ApplyCursor(CursorType cursor);

    GLFWwindow* window_ = nullptr;
    HWND hwnd_ = nullptr;
    WNDPROC originalProc_ = nullptr;
    HBRUSH brush_ = nullptr;
    bool dark_ = true;
    bool validationEnabled_ = false;
    Theme theme_ = MakeTheme(true);
    Language language_ = Language::Chinese;

    FontAtlas fonts_;
    std::unique_ptr<VulkanContext> vulkan_;
    std::unique_ptr<UiRenderer> renderer_;
    std::unique_ptr<DrawList> drawList_;
    std::unique_ptr<SettingsPage> page_;

    GLFWcursor* handCursor_ = nullptr;
    GLFWcursor* ibeamCursor_ = nullptr;
    CursorType currentCursor_ = CursorType::Arrow;
    float scale_ = 1.0f;

    bool mouseDown_ = false;
    bool mousePressed_ = false;
    bool mouseReleased_ = false;
    bool mouseDownRight_ = false;
    bool mousePressedRight_ = false;
    bool mouseReleasedRight_ = false;
    float pendingScroll_ = 0.0f;
    std::vector<int> pendingKeys_;
    std::vector<uint32_t> pendingChars_;
};

} // namespace intro
