#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "render/font.h"
#include "render/theme.h"
#include "core/ui_types.h"

struct GLFWwindow;
struct GLFWcursor;

namespace intro {

class DrawList;
class EditorWorkspace;
class UiRenderer;
class VulkanContext;

// Independent native window that hosts one editor panel (scene editor, code
// editor, file explorer, material editor or terminal) after it has been torn
// out of the main editor window. The panel stays owned by the shared
// EditorWorkspace, which renders only that panel while this window is being
// updated. Dragging the panel's title row moves this window; releasing it over
// the main editor window docks the panel back.
class FloatingPanelWindow {
public:
    FloatingPanelWindow();
    ~FloatingPanelWindow();

    FloatingPanelWindow(const FloatingPanelWindow&) = delete;
    FloatingPanelWindow& operator=(const FloatingPanelWindow&) = delete;

    // Creates the window and its own Vulkan UI surface. `clientX`/`clientY`
    // are the desired screen coordinates of the client area's top-left corner.
    bool Create(EditorWorkspace& workspace, FontAtlas& fonts, int panelId, const Theme& theme,
                int clientWidth, int clientHeight, int clientX, int clientY,
                GLFWwindow* mainWindow, bool showWindow = true,
                bool enableValidation = false, bool continueDrag = false,
                float grabOffsetX = 0.0f, float grabOffsetY = 0.0f);
    void Destroy();
    void ApplyTheme(const Theme& theme);
    bool RenderFrame();

    bool ShouldClose() const;
    bool Exists() const { return window_ != nullptr; }
    int PanelId() const { return panelId_; }
    GLFWwindow* Window() const { return window_; }

    // Set during RenderFrame when a title-row drag was released over the main
    // editor window. The host docks the panel back and destroys this window.
    bool DockRequested() const { return dockRequested_; }
    float DockScreenX() const { return dockScreenX_; }
    float DockScreenY() const { return dockScreenY_; }

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    static HBRUSH MakeBackgroundBrush(bool dark);

    static void KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void CharCallback(GLFWwindow* window, unsigned int codepoint);
    static void MouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
    static void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static void ContentScaleCallback(GLFWwindow* window, float xscale, float yscale);
    static void FocusCallback(GLFWwindow* window, int focused);

    UiInput BuildInput(int framebufferWidth, int framebufferHeight, int windowWidth,
                       int windowHeight);
    void ResetInputEdges();
    void ApplyCursor(CursorType cursor);
    void MoveWindowWithCursor();
    void SyncFlyPointerCapture();
    void UpdateWindowTitle();
    void UpdateClientBorder();
    bool CursorOverMainWindow(POINT* outCursor);
    bool FloatingOverlapsMainWindow();

    EditorWorkspace* workspace_ = nullptr;
    GLFWwindow* mainWindow_ = nullptr;
    int panelId_ = -1;
    GLFWwindow* window_ = nullptr;
    HWND hwnd_ = nullptr;
    WNDPROC originalProc_ = nullptr;
    HBRUSH brush_ = nullptr;
    bool dark_ = true;
    bool validationEnabled_ = false;
    Theme theme_ = MakeTheme(true);

    FontAtlas* fonts_ = nullptr;
    std::unique_ptr<VulkanContext> vulkan_;
    std::unique_ptr<UiRenderer> renderer_;
    std::unique_ptr<DrawList> drawList_;

    GLFWcursor* handCursor_ = nullptr;
    GLFWcursor* ibeamCursor_ = nullptr;
    GLFWcursor* resizeCursor_ = nullptr;
    GLFWcursor* resizeVerticalCursor_ = nullptr;
    CursorType currentCursor_ = CursorType::Arrow;
    float scale_ = 1.0f;
    // Client-area origin minus window position, in screen pixels (native frame
    // + title bar). Used to place the window so the pointer stays on the spot
    // of the panel title row where the drag began.
    int borderX_ = 0;
    int borderY_ = 0;
    std::string title_;

    bool mouseDown_ = false;
    bool mousePressed_ = false;
    bool mouseReleased_ = false;
    bool mouseDownRight_ = false;
    bool mousePressedRight_ = false;
    bool mouseReleasedRight_ = false;
    bool mouseDownMiddle_ = false;
    bool mousePressedMiddle_ = false;
    bool mouseReleasedMiddle_ = false;
    float pendingScroll_ = 0.0f;
    float pendingScrollX_ = 0.0f;
    bool pendingCtrl_ = false;
    bool pendingAlt_ = false;
    bool pendingShift_ = false;
    std::vector<int> pendingKeys_;
    std::vector<uint32_t> pendingChars_;

    // Scene editor fly navigation pointer capture inside this window.
    bool flyCursorCaptured_ = false;
    bool flyRawMouseMotion_ = false;
    bool flyPointerTracking_ = false;
    bool windowFocused_ = true;
    double flyPointerPrevX_ = 0.0;
    double flyPointerPrevY_ = 0.0;

    // True while the window is still being dragged out of the main window:
    // the main window owns the mouse capture, so this window follows the
    // global cursor position and polls the left button to detect release.
    // True while this window's own panel title row is being dragged inside
    // this window; the frame the drag ends over the main window docks back.
    bool headerDragActive_ = false;
    bool externalDrag_ = false;
    float externalGrabX_ = 0.0f;
    float externalGrabY_ = 0.0f;
    bool dockRequested_ = false;
    float dockScreenX_ = 0.0f;
    float dockScreenY_ = 0.0f;
};

} // namespace intro
