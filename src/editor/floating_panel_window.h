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

// Independent native window hosting one floating container of the shared
// EditorWorkspace. A container owns its own split layout tree, so a floating
// window can hold several panels laid out and resized exactly like the main
// window. Panels can be dragged between windows: the host resolves which
// window is under the pointer and docks the panel into that container.
class FloatingPanelWindow {
public:
    FloatingPanelWindow();
    ~FloatingPanelWindow();

    FloatingPanelWindow(const FloatingPanelWindow&) = delete;
    FloatingPanelWindow& operator=(const FloatingPanelWindow&) = delete;

    // Creates the window and its own Vulkan UI surface. `clientX`/`clientY`
    // are the desired screen coordinates of the client area's top-left corner.
    bool Create(EditorWorkspace& workspace, FontAtlas& fonts, int containerId,
                const Theme& theme, int clientWidth, int clientHeight, int clientX,
                int clientY, GLFWwindow* mainWindow, bool showWindow = true,
                bool enableValidation = false, bool continueDrag = false,
                float grabOffsetX = 0.0f, float grabOffsetY = 0.0f);
    void Destroy();
    void ApplyTheme(const Theme& theme);
    bool RenderFrame();

    bool ShouldClose() const;
    bool Exists() const { return window_ != nullptr; }
    int ContainerId() const { return containerId_; }
    GLFWwindow* Window() const { return window_; }

    // Consumes a pending drop request raised when a panel drag (or a native
    // title-bar move for `wholeWindow`) ended. The host resolves which window
    // is under the screen point, docks the panel/container there when one is
    // found and clears the request otherwise.
    bool ConsumeDropRequest(float* screenX, float* screenY, bool* wholeWindow) {
        if (!dropRequested_) {
            return false;
        }
        dropRequested_ = false;
        if (screenX) {
            *screenX = dropScreenX_;
        }
        if (screenY) {
            *screenY = dropScreenY_;
        }
        if (wholeWindow) {
            *wholeWindow = dropWholeWindow_;
        }
        return true;
    }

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

    EditorWorkspace* workspace_ = nullptr;
    GLFWwindow* mainWindow_ = nullptr;
    int containerId_ = -1;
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

    // True while the window is still being dragged out of another window: the
    // source window owns the mouse capture, so this window follows the global
    // cursor position and polls the left button to detect release.
    bool externalDrag_ = false;
    float externalGrabX_ = 0.0f;
    float externalGrabY_ = 0.0f;
    bool dropRequested_ = false;
    bool dropWholeWindow_ = false;
    float dropScreenX_ = 0.0f;
    float dropScreenY_ = 0.0f;
};

} // namespace intro
