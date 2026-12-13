#include "editor_window.h"

#include "log.h"
#include "platform.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace intro {

HBRUSH EditorWindow::MakeBackgroundBrush(bool dark) {
    return CreateSolidBrush(dark ? RGB(20, 20, 24) : RGB(244, 245, 248));
}

bool EditorWindow::Create(const std::string& projectName, bool darkTheme, bool showWindow) {
    if (window_) {
        return true;
    }
    dark_ = darkTheme;

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    if (monitor) {
        glfwGetMonitorContentScale(monitor, &scaleX, &scaleY);
    }
    const float scale = std::max(1.0f, std::max(scaleX, scaleY));

    int workX = 0;
    int workY = 0;
    int workWidth = 1280;
    int workHeight = 800;
    if (monitor) {
        glfwGetMonitorWorkarea(monitor, &workX, &workY, &workWidth, &workHeight);
    }

    int width = std::min(static_cast<int>(std::lround(1280.0f * scale)),
                         std::max(400, workWidth - 80));
    int height = std::min(static_cast<int>(std::lround(800.0f * scale)),
                          std::max(300, workHeight - 80));

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    const std::wstring wideName = platform::Utf8ToWide(projectName);
    const std::wstring title = L"Intro Engine — " + wideName;
    window_ = glfwCreateWindow(width, height, platform::WideToUtf8(title).c_str(), nullptr,
                               nullptr);
    if (!window_) {
        LogError("Could not create the editor window");
        return false;
    }

    glfwSetWindowSizeLimits(window_, std::min(static_cast<int>(800 * scale), width),
                            std::min(static_cast<int>(520 * scale), height), GLFW_DONT_CARE,
                            GLFW_DONT_CARE);
    glfwSetWindowPos(window_, workX + (workWidth - width) / 2,
                     workY + (workHeight - height) / 2);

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
            hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&EditorWindow::WindowProc)));
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
    platform::ApplyWindowTheme(hwnd_, dark_);

    if (showWindow) {
        glfwShowWindow(window_);
        glfwFocusWindow(window_);
    }
    LogInfo("Editor placeholder created for project '%s'", projectName.c_str());
    return true;
}

void EditorWindow::Destroy() {
    if (window_) {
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
}

void EditorWindow::ApplyTheme(bool darkTheme) {
    dark_ = darkTheme;
    if (brush_) {
        DeleteObject(brush_);
    }
    brush_ = MakeBackgroundBrush(dark_);
    if (hwnd_) {
        platform::ApplyWindowTheme(hwnd_, dark_);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
}

bool EditorWindow::ShouldClose() const {
    return window_ && glfwWindowShouldClose(window_);
}

LRESULT CALLBACK EditorWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                          LPARAM lParam) {
    EditorWindow* self =
        reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        return self->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT EditorWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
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
    default:
        break;
    }
    if (originalProc_) {
        return CallWindowProcW(originalProc_, hwnd_, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

EditorWindow::~EditorWindow() { Destroy(); }

} // namespace intro
