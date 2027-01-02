#include "editor/floating_panel_window.h"

#include "editor/workspace/editor_workspace.h"
#include "core/log.h"
#include "core/platform.h"
#include "render/draw.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cmath>

namespace intro {

FloatingPanelWindow::FloatingPanelWindow() = default;

FloatingPanelWindow::~FloatingPanelWindow() { Destroy(); }

HBRUSH FloatingPanelWindow::MakeBackgroundBrush(bool dark) {
    return CreateSolidBrush(dark ? RGB(20, 20, 24) : RGB(244, 245, 248));
}

bool FloatingPanelWindow::Create(EditorWorkspace& workspace, FontAtlas& fonts, int panelId,
                                 const Theme& theme, int clientWidth, int clientHeight,
                                 int clientX, int clientY, GLFWwindow* mainWindow,
                                 bool showWindow, bool enableValidation, bool continueDrag,
                                 float grabOffsetX, float grabOffsetY) {
    if (window_) {
        return true;
    }
    workspace_ = &workspace;
    fonts_ = &fonts;
    panelId_ = panelId;
    mainWindow_ = mainWindow;
    theme_ = theme;
    dark_ = theme.dark;
    validationEnabled_ = enableValidation;
    externalDrag_ = continueDrag;
    externalGrabX_ = grabOffsetX;
    externalGrabY_ = grabOffsetY;
    dockRequested_ = false;

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    if (monitor) {
        glfwGetMonitorContentScale(monitor, &scaleX, &scaleY);
    }
    const float monitorScale = std::max(1.0f, std::max(scaleX, scaleY));

    int workX = 0;
    int workY = 0;
    int workWidth = 1280;
    int workHeight = 800;
    if (monitor) {
        glfwGetMonitorWorkarea(monitor, &workX, &workY, &workWidth, &workHeight);
    }

    int width = std::clamp(clientWidth, static_cast<int>(std::lround(360.0f * monitorScale)),
                           std::max(360, workWidth - 40));
    int height = std::clamp(clientHeight, static_cast<int>(std::lround(260.0f * monitorScale)),
                            std::max(260, workHeight - 40));

    title_ = workspace.PanelTitle(panelId);
    if (title_.empty()) {
        title_ = "面板";
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_TRUE);
    window_ = glfwCreateWindow(width, height, title_.c_str(), nullptr, nullptr);
    if (!window_) {
        LogError("Could not create the floating panel window");
        return false;
    }
    glfwSetWindowSizeLimits(window_,
                            std::min(static_cast<int>(std::lround(360.0f * monitorScale)), width),
                            std::min(static_cast<int>(std::lround(260.0f * monitorScale)), height),
                            GLFW_DONT_CARE, GLFW_DONT_CARE);

    const std::vector<uint8_t> iconPixels = platform::MakeAppIconRGBA(64);
    GLFWimage image{};
    image.width = 64;
    image.height = 64;
    image.pixels = const_cast<unsigned char*>(iconPixels.data());
    glfwSetWindowIcon(window_, 1, &image);

    hwnd_ = glfwGetWin32Window(window_);
    brush_ = MakeBackgroundBrush(dark_);
    if (hwnd_ && brush_) {
        originalProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&FloatingPanelWindow::WindowProc)));
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    platform::ApplyWindowTheme(hwnd_, dark_);

    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, &FloatingPanelWindow::KeyCallback);
    glfwSetCharCallback(window_, &FloatingPanelWindow::CharCallback);
    glfwSetMouseButtonCallback(window_, &FloatingPanelWindow::MouseButtonCallback);
    glfwSetScrollCallback(window_, &FloatingPanelWindow::ScrollCallback);
    glfwSetWindowContentScaleCallback(window_, &FloatingPanelWindow::ContentScaleCallback);
    glfwSetWindowFocusCallback(window_, &FloatingPanelWindow::FocusCallback);

    float sampleX = 1.0f;
    float sampleY = 1.0f;
    glfwGetWindowContentScale(window_, &sampleX, &sampleY);
    scale_ = std::max(1.0f, std::max(sampleX, sampleY));

    vulkan_ = std::make_unique<VulkanContext>();
    if (!vulkan_->Initialize(window_, validationEnabled_)) {
        LogError("Floating panel window Vulkan initialization failed");
        Destroy();
        return false;
    }
    renderer_ = std::make_unique<UiRenderer>(*vulkan_);
    if (!renderer_->InitializeWindow(window_)) {
        LogError("Floating panel UI renderer initialization failed");
        Destroy();
        return false;
    }
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        LogError("Floating panel window has no drawable area");
        Destroy();
        return false;
    }

    drawList_ = std::make_unique<DrawList>();
    handCursor_ = glfwCreateStandardCursor(GLFW_POINTING_HAND_CURSOR);
    ibeamCursor_ = glfwCreateStandardCursor(GLFW_IBEAM_CURSOR);
    resizeCursor_ = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
    resizeVerticalCursor_ = glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR);

    UpdateClientBorder();
    glfwSetWindowPos(window_, clientX - borderX_, clientY - borderY_);

    bool firstFrameRendered = false;
    for (int attempt = 0; attempt < 3 && !firstFrameRendered; ++attempt) {
        firstFrameRendered = RenderFrame();
        if (!firstFrameRendered) {
            glfwPollEvents();
        }
    }
    if (!firstFrameRendered) {
        LogError("Could not render the first floating panel frame");
        Destroy();
        return false;
    }

    UpdateClientBorder();
    glfwSetWindowPos(window_, clientX - borderX_, clientY - borderY_);

    if (showWindow) {
        glfwShowWindow(window_);
        if (!externalDrag_) {
            glfwFocusWindow(window_);
        }
    }
    return true;
}

void FloatingPanelWindow::Destroy() {
    drawList_.reset();
    renderer_.reset();
    if (vulkan_) {
        vulkan_->Shutdown();
        vulkan_.reset();
    }
    if (window_) {
        if (handCursor_) {
            glfwDestroyCursor(handCursor_);
            handCursor_ = nullptr;
        }
        if (ibeamCursor_) {
            glfwDestroyCursor(ibeamCursor_);
            ibeamCursor_ = nullptr;
        }
        if (resizeCursor_) {
            glfwDestroyCursor(resizeCursor_);
            resizeCursor_ = nullptr;
        }
        if (resizeVerticalCursor_) {
            glfwDestroyCursor(resizeVerticalCursor_);
            resizeVerticalCursor_ = nullptr;
        }
        if (hwnd_ && originalProc_) {
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            SetWindowLongPtrW(hwnd_, GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(originalProc_));
        }
        originalProc_ = nullptr;
        hwnd_ = nullptr;
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    if (brush_) {
        DeleteObject(brush_);
        brush_ = nullptr;
    }
    currentCursor_ = CursorType::Arrow;
    flyCursorCaptured_ = false;
    flyRawMouseMotion_ = false;
    flyPointerTracking_ = false;
    headerDragActive_ = false;
    externalDrag_ = false;
    workspace_ = nullptr;
    fonts_ = nullptr;
    panelId_ = -1;
}

void FloatingPanelWindow::ApplyTheme(const Theme& theme) {
    theme_ = theme;
    if (dark_ != theme.dark) {
        dark_ = theme.dark;
        if (brush_) {
            DeleteObject(brush_);
        }
        brush_ = MakeBackgroundBrush(dark_);
        if (hwnd_) {
            platform::ApplyWindowTheme(hwnd_, dark_);
            InvalidateRect(hwnd_, nullptr, TRUE);
        }
    }
}

bool FloatingPanelWindow::ShouldClose() const {
    return window_ && glfwWindowShouldClose(window_);
}

void FloatingPanelWindow::UpdateClientBorder() {
    if (!window_ || !hwnd_) {
        borderX_ = 0;
        borderY_ = 0;
        return;
    }
    POINT clientOrigin{0, 0};
    ClientToScreen(hwnd_, &clientOrigin);
    int wx = 0;
    int wy = 0;
    glfwGetWindowPos(window_, &wx, &wy);
    borderX_ = clientOrigin.x - wx;
    borderY_ = clientOrigin.y - wy;
}

void FloatingPanelWindow::UpdateWindowTitle() {
    if (!window_ || !workspace_) {
        return;
    }
    const std::string title = workspace_->PanelTitle(panelId_);
    if (!title.empty() && title != title_) {
        title_ = title;
        glfwSetWindowTitle(window_, title_.c_str());
    }
}

UiInput FloatingPanelWindow::BuildInput(int framebufferWidth, int framebufferHeight,
                                        int windowWidth, int windowHeight) {
    UiInput input;
    double mouseX = 0.0;
    double mouseY = 0.0;
    if (window_) {
        glfwGetCursorPos(window_, &mouseX, &mouseY);
    }
    const float pixelScaleX =
        (windowWidth > 0) ? static_cast<float>(framebufferWidth) / windowWidth : 1.0f;
    const float pixelScaleY =
        (windowHeight > 0) ? static_cast<float>(framebufferHeight) / windowHeight : 1.0f;
    if (window_ && flyCursorCaptured_ && flyPointerTracking_) {
        input.pointerDeltaX = static_cast<float>(mouseX - flyPointerPrevX_) * pixelScaleX;
        input.pointerDeltaY = static_cast<float>(mouseY - flyPointerPrevY_) * pixelScaleY;
    }
    flyPointerPrevX_ = mouseX;
    flyPointerPrevY_ = mouseY;
    if (windowWidth > 0 && windowHeight > 0) {
        input.mouseX = static_cast<float>(mouseX) * pixelScaleX;
        input.mouseY = static_cast<float>(mouseY) * pixelScaleY;
    }
    input.mouseDown = mouseDown_;
    input.mousePressed = mousePressed_;
    input.mouseReleased = mouseReleased_;
    input.mouseDownRight = mouseDownRight_;
    input.mousePressedRight = mousePressedRight_;
    input.mouseReleasedRight = mouseReleasedRight_;
    input.mouseDownMiddle = mouseDownMiddle_;
    input.mousePressedMiddle = mousePressedMiddle_;
    input.mouseReleasedMiddle = mouseReleasedMiddle_;
    input.scrollX = pendingScrollX_;
    input.scrollY = pendingScroll_;
    input.keys = pendingKeys_;
    input.chars = pendingChars_;
    if (window_) {
        auto down = [&](int key) {
            return glfwGetKey(window_, key) == GLFW_PRESS;
        };
        input.ctrl = down(GLFW_KEY_LEFT_CONTROL) || down(GLFW_KEY_RIGHT_CONTROL);
        input.shift = down(GLFW_KEY_LEFT_SHIFT) || down(GLFW_KEY_RIGHT_SHIFT);
        input.alt = down(GLFW_KEY_LEFT_ALT) || down(GLFW_KEY_RIGHT_ALT);
        input.ctrl = input.ctrl || pendingCtrl_;
        input.shift = input.shift || pendingShift_;
        input.alt = input.alt || pendingAlt_;
        input.time = glfwGetTime();
        input.keysHeld.reserve(64);
        for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key) {
            if (glfwGetKey(window_, key) == GLFW_PRESS) {
                input.keysHeld.push_back(key);
            }
        }
    }
    return input;
}

void FloatingPanelWindow::ResetInputEdges() {
    mousePressed_ = false;
    mouseReleased_ = false;
    mousePressedRight_ = false;
    mouseReleasedRight_ = false;
    mousePressedMiddle_ = false;
    mouseReleasedMiddle_ = false;
    pendingScroll_ = 0.0f;
    pendingScrollX_ = 0.0f;
    pendingCtrl_ = false;
    pendingAlt_ = false;
    pendingShift_ = false;
    pendingKeys_.clear();
    pendingChars_.clear();
}

void FloatingPanelWindow::ApplyCursor(CursorType cursor) {
    if (!window_) {
        return;
    }
    if (cursor == currentCursor_ && cursor != CursorType::Arrow) {
        return;
    }
    currentCursor_ = cursor;
    GLFWcursor* native = nullptr;
    switch (cursor) {
    case CursorType::Hand:
        native = handCursor_;
        break;
    case CursorType::IBeam:
        native = ibeamCursor_;
        break;
    case CursorType::ResizeHorizontal:
        native = resizeCursor_;
        break;
    case CursorType::ResizeVertical:
        native = resizeVerticalCursor_;
        break;
    case CursorType::Arrow:
    default:
        native = nullptr;
        break;
    }
    glfwSetCursor(window_, native);
}

bool FloatingPanelWindow::CursorOverMainWindow(POINT* outCursor) {
    if (!mainWindow_) {
        return false;
    }
    HWND mainHwnd = glfwGetWin32Window(mainWindow_);
    if (!mainHwnd) {
        return false;
    }
    POINT cursor{};
    if (!GetCursorPos(&cursor)) {
        return false;
    }
    RECT rect{};
    if (!GetWindowRect(mainHwnd, &rect)) {
        return false;
    }
    if (cursor.x < rect.left || cursor.x >= rect.right || cursor.y < rect.top ||
        cursor.y >= rect.bottom) {
        return false;
    }
    if (outCursor) {
        *outCursor = cursor;
    }
    return true;
}

bool FloatingPanelWindow::FloatingOverlapsMainWindow() {
    if (!window_ || !mainWindow_) {
        return false;
    }
    HWND mainHwnd = glfwGetWin32Window(mainWindow_);
    if (!mainHwnd) {
        return false;
    }
    RECT mainClient{};
    if (!GetClientRect(mainHwnd, &mainClient)) {
        return false;
    }
    POINT mainOrigin{0, 0};
    ClientToScreen(mainHwnd, &mainOrigin);
    mainClient.left += mainOrigin.x;
    mainClient.right += mainOrigin.x;
    mainClient.top += mainOrigin.y;
    mainClient.bottom += mainOrigin.y;

    RECT selfRect{};
    if (!GetWindowRect(hwnd_, &selfRect)) {
        return false;
    }
    RECT intersection{};
    if (!IntersectRect(&intersection, &selfRect, &mainClient)) {
        return false;
    }
    const double selfArea =
        static_cast<double>(selfRect.right - selfRect.left) *
        static_cast<double>(selfRect.bottom - selfRect.top);
    const double overlapArea =
        static_cast<double>(intersection.right - intersection.left) *
        static_cast<double>(intersection.bottom - intersection.top);
    return selfArea > 0.0 && overlapArea >= selfArea * 0.5;
}

void FloatingPanelWindow::MoveWindowWithCursor() {
    if (!window_ || !workspace_ || !hwnd_) {
        return;
    }
    float grabX = 0.0f;
    float grabY = 0.0f;
    if (externalDrag_) {
        grabX = externalGrabX_;
        grabY = externalGrabY_;
    } else if (workspace_->IsDraggingPanel() &&
               workspace_->DraggingPanelId() == panelId_) {
        grabX = workspace_->PanelDragGrabOffsetX() / std::max(0.5f, scale_);
        grabY = workspace_->PanelDragGrabOffsetY() / std::max(0.5f, scale_);
    } else {
        return;
    }
    POINT cursor{};
    if (!GetCursorPos(&cursor)) {
        return;
    }
    const int targetX = cursor.x - borderX_ - static_cast<int>(std::lround(grabX));
    const int targetY = cursor.y - borderY_ - static_cast<int>(std::lround(grabY));
    glfwSetWindowPos(window_, targetX, targetY);
}

void FloatingPanelWindow::SyncFlyPointerCapture() {
    if (!window_ || !workspace_) {
        return;
    }
    const bool wantCapture = workspace_->SceneFlyActiveForPanel(panelId_);
    if (wantCapture == flyCursorCaptured_) {
        return;
    }
    if (wantCapture) {
        double cursorX = 0.0;
        double cursorY = 0.0;
        glfwGetCursorPos(window_, &cursorX, &cursorY);
        flyPointerPrevX_ = cursorX;
        flyPointerPrevY_ = cursorY;
        flyPointerTracking_ = true;
        flyCursorCaptured_ = true;
        glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
        if (glfwRawMouseMotionSupported()) {
            glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
            flyRawMouseMotion_ = true;
        }
    } else {
        if (flyRawMouseMotion_) {
            glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
            flyRawMouseMotion_ = false;
        }
        glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        flyCursorCaptured_ = false;
        flyPointerTracking_ = false;
    }
}

bool FloatingPanelWindow::RenderFrame() {
    if (!window_ || !workspace_ || !renderer_ || !drawList_) {
        return false;
    }
    const bool focused = glfwGetWindowAttrib(window_, GLFW_FOCUSED) == GLFW_TRUE;
    if (focused != windowFocused_) {
        windowFocused_ = focused;
        if (!focused) {
            workspace_->CancelScenePointerWrap();
        }
    }
    if (flyCursorCaptured_ && !focused) {
        workspace_->CancelSceneFlyNavigation();
    }
    if (glfwWindowShouldClose(window_)) {
        glfwSetWindowShouldClose(window_, GLFW_FALSE);
        if (workspace_->HasPanel(panelId_)) {
            (void)workspace_->RequestClosePanelById(panelId_);
        }
    }
    if (!workspace_->HasPanel(panelId_)) {
        return true;
    }
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    int windowWidth = 0;
    int windowHeight = 0;
    glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);
    glfwGetWindowSize(window_, &windowWidth, &windowHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        return true;
    }
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    glfwGetWindowContentScale(window_, &scaleX, &scaleY);
    scale_ = std::max(1.0f, std::max(scaleX, scaleY));

    // Finish a drag that started in the main window once the left button is
    // released. Releasing over the main window docks the panel back.
    if (externalDrag_ && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0) {
        externalDrag_ = false;
        POINT cursorScreen{};
        if (CursorOverMainWindow(&cursorScreen)) {
            dockRequested_ = true;
            dockScreenX_ = static_cast<float>(cursorScreen.x);
            dockScreenY_ = static_cast<float>(cursorScreen.y);
        }
    }
    // If the button was released without a mouse-up event reaching this
    // window (focus/capture loss while dragging the title row), end the drag
    // explicitly so the release still docks the panel back over the main window.
    if (headerDragActive_ && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0 &&
        workspace_->IsDraggingPanel() && workspace_->DraggingPanelId() == panelId_) {
        workspace_->CancelPanelDrag();
    }

    // The panel's own title row doubles as this window's drag handle.
    MoveWindowWithCursor();

    workspace_->SetTheme(theme_);
    workspace_->SetFloatingTarget(panelId_);
    workspace_->SetViewport(static_cast<float>(framebufferWidth),
                            static_cast<float>(framebufferHeight), scale_);

    const float savedMouseX = workspace_->MouseX();
    const float savedMouseY = workspace_->MouseY();
    const UiInput input =
        BuildInput(framebufferWidth, framebufferHeight, windowWidth, windowHeight);
    const CursorType cursor = workspace_->Update(input);
    ResetInputEdges();
    ApplyCursor(cursor);
    SyncFlyPointerCapture();

    if (!workspace_->HasPanel(panelId_)) {
        return true;
    }

    float wrapX = 0.0f;
    float wrapY = 0.0f;
    if (windowWidth > 0 && windowHeight > 0 &&
        workspace_->ConsumeSceneCursorWarp(&wrapX, &wrapY)) {
        const float pixelScaleX =
            static_cast<float>(framebufferWidth) / static_cast<float>(windowWidth);
        const float pixelScaleY =
            static_cast<float>(framebufferHeight) / static_cast<float>(windowHeight);
        if (pixelScaleX > 0.0f && pixelScaleY > 0.0f) {
            glfwSetCursorPos(window_, static_cast<double>(wrapX / pixelScaleX),
                             static_cast<double>(wrapY / pixelScaleY));
        }
    }

    // A title-row drag released while the pointer is over the main editor
    // window docks the panel back there. The drag may end through the normal
    // mouse-up event or through the button-state poll above.
    const bool draggingNow =
        workspace_->IsDraggingPanel() && workspace_->DraggingPanelId() == panelId_;
    if (headerDragActive_ && !draggingNow && !dockRequested_) {
        POINT cursorScreen{};
        if (CursorOverMainWindow(&cursorScreen) || FloatingOverlapsMainWindow()) {
            if (cursorScreen.x == 0 && cursorScreen.y == 0) {
                GetCursorPos(&cursorScreen);
            }
            dockRequested_ = true;
            dockScreenX_ = static_cast<float>(cursorScreen.x);
            dockScreenY_ = static_cast<float>(cursorScreen.y);
        }
    }
    headerDragActive_ = draggingNow;

    UpdateWindowTitle();

    drawList_->Clear();
    workspace_->Draw(*drawList_);
    workspace_->RestoreMousePosition(savedMouseX, savedMouseY);
    return renderer_->RenderWindow(*drawList_, *fonts_, theme_.editorBg);
}

LRESULT CALLBACK FloatingPanelWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                                 LPARAM lParam) {
    FloatingPanelWindow* self =
        reinterpret_cast<FloatingPanelWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        return self->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT FloatingPanelWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ERASEBKGND: {
        if (!brush_) {
            return 1;
        }
        RECT rect{};
        GetClientRect(hwnd_, &rect);
        FillRect(reinterpret_cast<HDC>(wParam), &rect, brush_);
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd_, &paint);
        RECT rect{};
        GetClientRect(hwnd_, &rect);
        if (brush_) {
            FillRect(dc, &rect, brush_);
        }
        EndPaint(hwnd_, &paint);
        return 0;
    }
    case WM_SIZE:
        InvalidateRect(hwnd_, nullptr, TRUE);
        break;
    case WM_NCLBUTTONDOWN:
        // Dragging the native title bar: the modal move loop runs inside the
        // default window proc, so once it returns (button released) compare
        // the window position and dock back when dropped over the main window.
        if (wParam == HTCAPTION && window_) {
            int startX = 0;
            int startY = 0;
            glfwGetWindowPos(window_, &startX, &startY);
            const LRESULT result =
                originalProc_
                    ? CallWindowProcW(originalProc_, hwnd_, message, wParam, lParam)
                    : DefWindowProcW(hwnd_, message, wParam, lParam);
            if (window_ && !externalDrag_) {
                int endX = 0;
                int endY = 0;
                glfwGetWindowPos(window_, &endX, &endY);
                if ((endX != startX || endY != startY) && !dockRequested_) {
                    POINT cursor{};
                    if (CursorOverMainWindow(&cursor) || FloatingOverlapsMainWindow()) {
                        if (cursor.x == 0 && cursor.y == 0) {
                            GetCursorPos(&cursor);
                        }
                        dockRequested_ = true;
                        dockScreenX_ = static_cast<float>(cursor.x);
                        dockScreenY_ = static_cast<float>(cursor.y);
                    }
                }
            }
            return result;
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

void FloatingPanelWindow::KeyCallback(GLFWwindow* window, int key, int scancode, int action,
                                      int mods) {
    (void)scancode;
    auto* self = static_cast<FloatingPanelWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        if (std::find(self->pendingKeys_.begin(), self->pendingKeys_.end(), key) ==
            self->pendingKeys_.end()) {
            self->pendingKeys_.push_back(key);
        }
        if ((mods & GLFW_MOD_CONTROL) != 0) {
            self->pendingCtrl_ = true;
        }
        if ((mods & GLFW_MOD_ALT) != 0) {
            self->pendingAlt_ = true;
        }
        if ((mods & GLFW_MOD_SHIFT) != 0) {
            self->pendingShift_ = true;
        }
    }
}

void FloatingPanelWindow::CharCallback(GLFWwindow* window, unsigned int codepoint) {
    auto* self = static_cast<FloatingPanelWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingChars_.push_back(codepoint);
    }
}

void FloatingPanelWindow::MouseButtonCallback(GLFWwindow* window, int button, int action,
                                              int mods) {
    (void)mods;
    auto* self = static_cast<FloatingPanelWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (action == GLFW_PRESS) {
            self->mouseDownRight_ = true;
            self->mousePressedRight_ = true;
        } else if (action == GLFW_RELEASE) {
            self->mouseDownRight_ = false;
            self->mouseReleasedRight_ = true;
        }
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_MIDDLE) {
        if (action == GLFW_PRESS) {
            self->mouseDownMiddle_ = true;
            self->mousePressedMiddle_ = true;
        } else if (action == GLFW_RELEASE) {
            self->mouseDownMiddle_ = false;
            self->mouseReleasedMiddle_ = true;
        }
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT) {
        return;
    }
    if (action == GLFW_PRESS) {
        self->mouseDown_ = true;
        self->mousePressed_ = true;
    } else if (action == GLFW_RELEASE) {
        self->mouseDown_ = false;
        self->mouseReleased_ = true;
    }
}

void FloatingPanelWindow::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    auto* self = static_cast<FloatingPanelWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingScrollX_ += static_cast<float>(xoffset);
        self->pendingScroll_ += static_cast<float>(yoffset);
    }
}

void FloatingPanelWindow::FocusCallback(GLFWwindow* window, int focused) {
    auto* self = static_cast<FloatingPanelWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->windowFocused_ = focused != 0;
    }
}

void FloatingPanelWindow::ContentScaleCallback(GLFWwindow* window, float xscale, float yscale) {
    (void)xscale;
    (void)yscale;
    auto* self = static_cast<FloatingPanelWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        float sx = 1.0f;
        float sy = 1.0f;
        glfwGetWindowContentScale(window, &sx, &sy);
        self->scale_ = std::max(1.0f, std::max(sx, sy));
    }
}

} // namespace intro
