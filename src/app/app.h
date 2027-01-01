#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "core/common.h"
#include "render/font.h"
#include "project/project_store.h"
#include "ui/pages/start_page.h"
#include "render/theme.h"
#include "render/vk_context.h"

struct GLFWwindow;
struct GLFWcursor;

namespace intro {

class DrawList;
class EditorWindow;
class FilePickerWindow;
class TrayIcon;
class UiRenderer;

class Application {
public:
    Application();
    ~Application();

    bool Initialize(bool enableValidation, bool hiddenTest);
    int Run();
    void Shutdown();

private:
    void SetCallbacks();
    bool CreateStartWindow();
    bool RenderFrame(bool initialFrame);
    UiInput BuildInput(int framebufferWidth, int framebufferHeight, int windowWidth,
                       int windowHeight) const;
    void ResetInputEdges();
    void ProcessWindowEvents();
    void UpdateThemeIfNeeded();
    void ApplyThemeModeFromEditor(ThemeMode mode);
    void ApplyThemeSelectionFromEditor(const std::string& selection);
    void ApplyThemeSelectionFromStartPage(const std::string& selection);
    void ApplyLanguage(Language language, bool persist, bool notifyEditor);
    void ApplyResolvedTheme(const std::string& selection);
    void ApplyCursor(CursorType cursor);
    void OpenEditor(const Project& project);
    void OpenFolderPicker(const std::filesystem::path& initial);
    void OpenImportProjectPicker(const std::filesystem::path& initial);
    void CloseEditor();
    void HideStartToTray();
    void ShowStartPage();
    void ApplyWindowIcon();
    void ApplyNativeTheme(HWND hwnd);

    static void ErrorCallback(int error, const char* description);
    static void KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void CharCallback(GLFWwindow* window, unsigned int codepoint);
    static void MouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static void ContentScaleCallback(GLFWwindow* window, float xscale, float yscale);

    ProjectStore store_;
    FontAtlas fonts_;
    VulkanContext vulkan_;
    std::unique_ptr<UiRenderer> renderer_;
    std::unique_ptr<StartPage> startPage_;
    std::unique_ptr<DrawList> drawList_;
    std::unique_ptr<EditorWindow> editor_;
    std::unique_ptr<FilePickerWindow> folderPickerWindow_;
    std::unique_ptr<TrayIcon> tray_;

    GLFWwindow* startWindow_ = nullptr;
    GLFWcursor* handCursor_ = nullptr;
    GLFWcursor* ibeamCursor_ = nullptr;
    GLFWcursor* resizeCursor_ = nullptr;
    GLFWcursor* resizeVerticalCursor_ = nullptr;
    CursorType currentCursor_ = CursorType::Arrow;

    std::vector<uint8_t> iconPixels_;
    Theme theme_ = MakeTheme(true);
    bool dark_ = true;
    ThemeMode themeMode_ = ThemeMode::System;
    std::string themeSelection_ = "system";
    Language language_ = Language::Chinese;
    float scale_ = 1.0f;

    bool glfwInitialized_ = false;
    bool startHidden_ = false;
    bool startInTray_ = false;
    bool windowShown_ = false;
    bool hiddenTest_ = false;
    bool validationEnabled_ = false;
    bool running_ = true;
    bool shuttingDown_ = false;
    bool storeLoaded_ = false;

    bool mouseDown_ = false;
    bool mousePressed_ = false;
    bool mouseReleased_ = false;
    float pendingScroll_ = 0.0f;
    std::vector<int> pendingKeys_;
    std::vector<uint32_t> pendingChars_;

    double lastThemeCheck_ = 0.0;
    double lastProjectStoreRefresh_ = 0.0;
    int hiddenTestFrames_ = 0;
    int exitCode_ = 0;
    HWND startHwnd_ = nullptr;
};

} // namespace intro
