#include "ui/dialogs/settings_window.h"

#include "render/draw.h"
#include "core/log.h"
#include "core/platform.h"
#include "plugin/plugin_manager.h"
#include "ui/pages/settings_page.h"
#include "ui/shortcuts.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace intro {
namespace {

bool PickFolderDialog(HWND owner, std::filesystem::path* out) {
    if (!out) {
        return false;
    }
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || !dialog) {
        return false;
    }
    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                           FOS_PATHMUSTEXIST);
    }
    dialog->SetTitle(platform::Utf8ToWide(Tr("选择插件文件夹（包含 plugin.json 与入口 DLL）")).c_str());
    bool ok = false;
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                *out = std::filesystem::path(path);
                CoTaskMemFree(path);
                ok = true;
            }
            item->Release();
        }
    }
    dialog->Release();
    return ok;
}

} // namespace

SettingsWindow::SettingsWindow() = default;

HBRUSH SettingsWindow::MakeBackgroundBrush(bool dark) {
    return CreateSolidBrush(dark ? RGB(22, 22, 26) : RGB(244, 245, 248));
}

bool SettingsWindow::Create(ShortcutManager& shortcuts,
                            const std::filesystem::path& settingsPath, bool darkTheme,
                            bool showWindow, bool enableValidation, GLFWwindow* anchor,
                            ThemeMode themeMode) {
    if (window_) {
        return true;
    }
    dark_ = darkTheme;
    validationEnabled_ = enableValidation;
    theme_ = MakeTheme(dark_);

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

    int width = static_cast<int>(std::lround(760.0f * monitorScale));
    int height = static_cast<int>(std::lround(520.0f * monitorScale));
    width = std::min(width, std::max(400, workWidth - 80));
    height = std::min(height, std::max(300, workHeight - 80));

    int posX = workX + (workWidth - width) / 2;
    int posY = workY + (workHeight - height) / 2;
    if (anchor) {
        int ax = 0;
        int ay = 0;
        int aw = 0;
        int ah = 0;
        glfwGetWindowPos(anchor, &ax, &ay);
        glfwGetWindowSize(anchor, &aw, &ah);
        posX = ax + (aw - width) / 2;
        posY = ay + (ah - height) / 2;
    }
    posX = std::clamp(posX, workX, workX + std::max(0, workWidth - width));
    posY = std::clamp(posY, workY, workY + std::max(0, workHeight - height));

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);

    const std::wstring wideTitle = platform::Utf8ToWide(Tr("设置"));
    window_ = glfwCreateWindow(width, height, platform::WideToUtf8(wideTitle).c_str(), nullptr,
                               nullptr);
    if (!window_) {
        LogError("Could not create the settings window");
        return false;
    }

    glfwSetWindowSizeLimits(window_,
                            std::min(static_cast<int>(std::lround(560.0f * monitorScale)), width),
                            std::min(static_cast<int>(std::lround(420.0f * monitorScale)), height),
                            GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwSetWindowPos(window_, posX, posY);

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
            hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&SettingsWindow::WindowProc)));
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    platform::ApplyWindowTheme(hwnd_, dark_);

    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, &SettingsWindow::KeyCallback);
    glfwSetCharCallback(window_, &SettingsWindow::CharCallback);
    glfwSetMouseButtonCallback(window_, &SettingsWindow::MouseButtonCallback);
    glfwSetScrollCallback(window_, &SettingsWindow::ScrollCallback);
    glfwSetWindowContentScaleCallback(window_, &SettingsWindow::ContentScaleCallback);

    float scaleSampleX = 1.0f;
    float scaleSampleY = 1.0f;
    glfwGetWindowContentScale(window_, &scaleSampleX, &scaleSampleY);
    scale_ = std::max(1.0f, std::max(scaleSampleX, scaleSampleY));

    if (!fonts_.Load()) {
        LogError("Could not load the settings window UI font");
        Destroy();
        return false;
    }

    vulkan_ = std::make_unique<VulkanContext>();
    if (!vulkan_->Initialize(window_, validationEnabled_)) {
        LogError("Settings Vulkan initialization failed");
        Destroy();
        return false;
    }
    renderer_ = std::make_unique<UiRenderer>(*vulkan_);
    if (!renderer_->InitializeWindow(window_)) {
        LogError("Settings UI renderer initialization failed");
        Destroy();
        return false;
    }

    int framebufferWidth = 1;
    int framebufferHeight = 1;
    glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        LogError("Settings window has no drawable area");
        Destroy();
        return false;
    }

    drawList_ = std::make_unique<DrawList>();
    page_ = std::make_unique<SettingsPage>(fonts_, shortcuts, settingsPath);
    language_ = CurrentLanguage();
    page_->SetLanguage(language_);
    page_->SetTheme(theme_);
    page_->SetThemeMode(themeMode);
    page_->onLanguageChanged = [this](Language language) {
        language_ = language;
        if (window_) {
            glfwSetWindowTitle(window_, Tr("设置"));
        }
        if (onLanguageChanged) {
            onLanguageChanged(language);
        }
    };
    page_->onThemeModeChanged = [this](ThemeMode mode) {
        if (onThemeModeChanged) {
            onThemeModeChanged(mode);
        }
    };
    page_->onPluginThemeSelected = [this](const std::string& id) {
        if (onPluginThemeSelected) {
            onPluginThemeSelected(id);
        }
    };
    page_->SetViewport(static_cast<float>(framebufferWidth),
                       static_cast<float>(framebufferHeight), scale_);
    page_->PreloadFonts();
    page_->onCloseRequested = [this]() {
        if (window_) {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }
    };
    page_->onInstallFromDisk = [this](std::string& error) -> bool {
        std::filesystem::path folder;
        if (!PickFolderDialog(hwnd_, &folder)) {
            error.clear();
            return false;
        }
        const bool ok = Plugins().InstallFromFolder(folder, &error);
        if (ok) {
            LogInfo("Plugin installed from folder: %s",
                    platform::PathToUtf8(folder).c_str());
        }
        return ok;
    };

    handCursor_ = glfwCreateStandardCursor(GLFW_POINTING_HAND_CURSOR);
    ibeamCursor_ = glfwCreateStandardCursor(GLFW_IBEAM_CURSOR);

    bool firstFrameRendered = false;
    for (int attempt = 0; attempt < 3 && !firstFrameRendered; ++attempt) {
        firstFrameRendered = RenderFrame();
        if (!firstFrameRendered) {
            glfwPollEvents();
        }
    }
    if (!firstFrameRendered) {
        LogError("Could not render the first settings frame");
        Destroy();
        return false;
    }

    if (showWindow) {
        glfwShowWindow(window_);
        glfwFocusWindow(window_);
    }
    LogInfo("Settings window opened");
    return true;
}

void SettingsWindow::Destroy() {
    page_.reset();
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
}

void SettingsWindow::ApplyTheme(bool darkTheme) {
    dark_ = darkTheme;
    theme_ = MakeTheme(dark_);
    if (page_) {
        page_->SetTheme(theme_);
    }
    if (brush_) {
        DeleteObject(brush_);
    }
    brush_ = MakeBackgroundBrush(dark_);
    if (hwnd_) {
        platform::ApplyWindowTheme(hwnd_, dark_);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
}

void SettingsWindow::SetThemeMode(ThemeMode mode) {
    if (page_) {
        page_->SetThemeMode(mode);
        page_->SetPluginTheme({});
    }
}

void SettingsWindow::SetPluginTheme(const std::string& id) {
    if (page_) {
        page_->SetPluginTheme(id);
    }
}

void SettingsWindow::SetLanguage(Language language) {
    language_ = language;
    if (page_) {
        page_->SetLanguage(language);
    }
    if (window_) {
        glfwSetWindowTitle(window_, Tr("设置"));
    }
}

bool SettingsWindow::ShouldClose() const {
    return window_ && glfwWindowShouldClose(window_);
}

UiInput SettingsWindow::BuildInput(int framebufferWidth, int framebufferHeight,
                                   int windowWidth, int windowHeight) const {
    UiInput input;
    double mouseX = 0.0;
    double mouseY = 0.0;
    if (window_) {
        glfwGetCursorPos(window_, &mouseX, &mouseY);
    }
    if (windowWidth > 0 && windowHeight > 0) {
        input.mouseX =
            static_cast<float>(mouseX) * static_cast<float>(framebufferWidth) / windowWidth;
        input.mouseY =
            static_cast<float>(mouseY) * static_cast<float>(framebufferHeight) / windowHeight;
    }
    input.mouseDown = mouseDown_;
    input.mousePressed = mousePressed_;
    input.mouseReleased = mouseReleased_;
    input.mouseDownRight = mouseDownRight_;
    input.mousePressedRight = mousePressedRight_;
    input.mouseReleasedRight = mouseReleasedRight_;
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
        input.time = glfwGetTime();
    }
    return input;
}

void SettingsWindow::ResetInputEdges() {
    mousePressed_ = false;
    mouseReleased_ = false;
    mousePressedRight_ = false;
    mouseReleasedRight_ = false;
    pendingScroll_ = 0.0f;
    pendingKeys_.clear();
    pendingChars_.clear();
}

void SettingsWindow::ApplyCursor(CursorType cursor) {
    if (!window_) {
        return;
    }
    if (cursor == currentCursor_ && currentCursor_ != CursorType::Arrow) {
        return;
    }
    currentCursor_ = cursor;
    GLFWcursor* native = nullptr;
    if (cursor == CursorType::Hand) {
        native = handCursor_;
    } else if (cursor == CursorType::IBeam) {
        native = ibeamCursor_;
    }
    glfwSetCursor(window_, native);
}

bool SettingsWindow::RenderFrame() {
    if (!window_ || !page_ || !renderer_ || !drawList_) {
        return false;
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

    page_->SetViewport(static_cast<float>(framebufferWidth),
                       static_cast<float>(framebufferHeight), scale_);
    page_->SetTheme(theme_);
    const UiInput input =
        BuildInput(framebufferWidth, framebufferHeight, windowWidth, windowHeight);
    const CursorType cursor = page_->Update(input);
    ResetInputEdges();
    ApplyCursor(cursor);

    drawList_->Clear();
    page_->Draw(*drawList_);
    return renderer_->RenderWindow(*drawList_, fonts_, theme_.contentBg);
}

LRESULT CALLBACK SettingsWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                            LPARAM lParam) {
    SettingsWindow* self =
        reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        return self->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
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

void SettingsWindow::KeyCallback(GLFWwindow* window, int key, int scancode, int action,
                                 int mods) {
    (void)scancode;
    (void)mods;
    auto* self = static_cast<SettingsWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        self->pendingKeys_.push_back(key);
    }
}

void SettingsWindow::CharCallback(GLFWwindow* window, unsigned int codepoint) {
    auto* self = static_cast<SettingsWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingChars_.push_back(codepoint);
    }
}

void SettingsWindow::MouseButtonCallback(GLFWwindow* window, int button, int action,
                                         int mods) {
    (void)mods;
    auto* self = static_cast<SettingsWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_LEFT) {
        if (action == GLFW_PRESS) {
            self->mouseDown_ = true;
            self->mousePressed_ = true;
        } else if (action == GLFW_RELEASE) {
            self->mouseDown_ = false;
            self->mouseReleased_ = true;
        }
    } else if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (action == GLFW_PRESS) {
            self->mouseDownRight_ = true;
            self->mousePressedRight_ = true;
        } else if (action == GLFW_RELEASE) {
            self->mouseDownRight_ = false;
            self->mouseReleasedRight_ = true;
        }
    }
}

void SettingsWindow::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    (void)xoffset;
    auto* self = static_cast<SettingsWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingScroll_ += static_cast<float>(yoffset);
    }
}

void SettingsWindow::ContentScaleCallback(GLFWwindow* window, float xscale, float yscale) {
    (void)xscale;
    (void)yscale;
    auto* self = static_cast<SettingsWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        float sx = 1.0f;
        float sy = 1.0f;
        glfwGetWindowContentScale(window, &sx, &sy);
        self->scale_ = std::max(1.0f, std::max(sx, sy));
    }
}

SettingsWindow::~SettingsWindow() { Destroy(); }

} // namespace intro
