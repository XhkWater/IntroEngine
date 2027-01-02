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
class AddWindow;
class PackageWindow;
class EditorPage;
class FilePickerWindow;
class FloatingPanelWindow;
class SettingsWindow;
class ValueSettingsWindow;
class UiRenderer;
class VulkanContext;

class EditorWindow {
public:
    EditorWindow();
    ~EditorWindow();

    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    bool Create(const std::string& projectName, bool darkTheme, bool showWindow = true,
                bool enableValidation = false,
                const std::filesystem::path& projectRoot = {},
                ThemeMode themeMode = ThemeMode::System);
    void Destroy();
    void ApplyTheme(bool darkTheme);
    // Applies a built-in ("system"/"light"/"dark") or plugin theme id, and
    // persists the choice in appearance.json.
    void ApplyThemeSelection(const std::string& selection);
    void ApplyLanguage(Language language);
    bool RenderFrame();

    // Consumes a pending window-close request. When a scene editor holds
    // unsaved changes this opens the save / discard / cancel prompt and
    // returns false until the user resolves it.
    bool ShouldClose();
    // Requests an orderly exit (for example from the tray menu). Returns true
    // when it is safe to exit immediately, false while the prompt is shown.
    bool RequestExit();
    bool Exists() const { return window_ != nullptr; }
    bool IsIconified() const;
    GLFWwindow* Window() const { return window_; }

    // Called after the user picks a different appearance in 个性设置. The host
    // application uses this to update the start page as well.
    std::function<void(ThemeMode)> onThemeModeChanged;
    std::function<void(const std::string&)> onThemeSelectionChanged;
    std::function<void(Language)> onLanguageChanged;

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static HBRUSH MakeBackgroundBrush(bool dark);

    static void KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void CharCallback(GLFWwindow* window, unsigned int codepoint);
    static void MouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static void ContentScaleCallback(GLFWwindow* window, float xscale, float yscale);

    UiInput BuildInput(int framebufferWidth, int framebufferHeight, int windowWidth,
                       int windowHeight);
    void ResetInputEdges();
    void ApplyCursor(CursorType cursor);
    void SyncFlyPointerCapture();
    void OpenAdd();
    void OpenPackage();
    void OpenSettings();
    void ApplyThemeModeFromSettings(ThemeMode mode);
    void ApplyLanguageFromSettings(Language language);
    void OpenScenePicker(int panelId, const std::filesystem::path& initial);
    void OpenSceneReferencePicker(int panelId, bool link,
                                  const std::filesystem::path& initial);
    void OpenSceneSettings(int panelId);
    void OpenProjectSettings();
    void OpenProjectScenePicker();
    void OpenProjectIncludedScenePicker();
    void OpenMaterialPicker(int panelId, const std::filesystem::path& initial);
    void OpenSceneMaterialPicker(int panelId, int objectId, int rendererIndex,
                                 const std::filesystem::path& initial);
    void OpenSceneUiFilePicker(int panelId, int objectId, bool font,
                               const std::filesystem::path& initial);
    void OpenImagePicker(int panelId, int nodeId, const std::string& currentStoredPath);
    void RestoreLayoutFromStore();
    void SaveLayoutToStore();
    void ProcessFloatingRequests();
    void RenderFloatingWindows();
    int FindDockTargetContainer(int excludeContainer, float screenX, float screenY,
                                float* outLocalX, float* outLocalY);

    GLFWwindow* window_ = nullptr;
    HWND hwnd_ = nullptr;
    WNDPROC originalProc_ = nullptr;
    HBRUSH brush_ = nullptr;
    HHOOK keyboardHook_ = nullptr;
    bool dark_ = true;
    ThemeMode themeMode_ = ThemeMode::System;
    std::string themeSelection_ = "system";
    bool validationEnabled_ = false;
    Theme theme_ = MakeTheme(true);

    FontAtlas fonts_;
    std::unique_ptr<VulkanContext> vulkan_;
    std::unique_ptr<UiRenderer> renderer_;
    std::unique_ptr<DrawList> drawList_;
    std::unique_ptr<EditorPage> page_;
    std::unique_ptr<AddWindow> addWindow_;
    std::unique_ptr<PackageWindow> packageWindow_;
    std::unique_ptr<SettingsWindow> settingsWindow_;
    std::unique_ptr<FilePickerWindow> scenePickerWindow_;
    std::unique_ptr<ValueSettingsWindow> sceneSettingsWindow_;
    int sceneSettingsPanelId_ = -1;
    std::unique_ptr<ValueSettingsWindow> projectSettingsWindow_;
    std::unique_ptr<FilePickerWindow> projectScenePickerWindow_;
    std::unique_ptr<FilePickerWindow> materialPickerWindow_;
    std::unique_ptr<FilePickerWindow> sceneMaterialPickerWindow_;
    std::unique_ptr<FilePickerWindow> imagePickerWindow_;
    std::unique_ptr<FilePickerWindow> sceneUiFilePickerWindow_;
    struct PendingFloatRequest {
        int panelId = -1;
        int containerId = -1;
        float offsetX = 0.0f;
        float offsetY = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        bool dragging = false;
    };
    std::vector<PendingFloatRequest> pendingFloatRequests_;
    std::vector<std::unique_ptr<FloatingPanelWindow>> floatingWindows_;
    std::filesystem::path projectRoot_;

    GLFWcursor* handCursor_ = nullptr;
    GLFWcursor* ibeamCursor_ = nullptr;
    GLFWcursor* resizeCursor_ = nullptr;
    GLFWcursor* resizeVerticalCursor_ = nullptr;
    CursorType currentCursor_ = CursorType::Arrow;
    float scale_ = 1.0f;

    bool mouseDown_ = false;
    bool mousePressed_ = false;
    bool mouseReleased_ = false;
    bool mousePressedRight_ = false;
    bool mouseReleasedRight_ = false;
    bool mouseDownRight_ = false;
    bool mouseDownMiddle_ = false;
    bool mousePressedMiddle_ = false;
    bool mouseReleasedMiddle_ = false;
    bool settingsRequested_ = false;
    bool addRequested_ = false;
    bool packageRequested_ = false;
    bool projectSettingsRequested_ = false;
    bool exitApproved_ = false;
    double lastPluginTickTime_ = 0.0;
    double pluginFrameTime_ = 0.0;
    float pluginFrameDt_ = 0.0f;
    float pendingScroll_ = 0.0f;
    float pendingScrollX_ = 0.0f;
    bool pendingCtrl_ = false;
    bool pendingAlt_ = false;
    bool pendingShift_ = false;
    std::vector<int> pendingKeys_;
    std::vector<uint32_t> pendingChars_;
    // Fly navigation pointer capture. While captured GLFW hides and locks the
    // physical pointer; glfwGetCursorPos reports an unbounded virtual cursor
    // whose frame-to-frame delta steers the camera.
    bool flyCursorCaptured_ = false;
    bool windowFocused_ = true;
    bool flyRawMouseMotion_ = false;
    bool flyPointerTracking_ = false;
    double flyPointerPrevX_ = 0.0;
    double flyPointerPrevY_ = 0.0;
    std::vector<std::filesystem::path> pendingDropFiles_;
    int pendingDropX_ = 0;
    int pendingDropY_ = 0;
};

} // namespace intro
