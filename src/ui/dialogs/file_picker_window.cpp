#include "ui/dialogs/file_picker_window.h"

#include "render/draw.h"
#include "core/log.h"
#include "core/platform.h"
#include "core/i18n.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cmath>
#include <shellapi.h>

namespace intro {

FilePickerWindow::FilePickerWindow() = default;

HBRUSH FilePickerWindow::MakeBackgroundBrush(bool dark) {
    return CreateSolidBrush(dark ? RGB(22, 22, 26) : RGB(244, 245, 248));
}

bool FilePickerWindow::Create(FilePicker::Mode mode, const std::filesystem::path& root,
                              const std::filesystem::path& initial, bool darkTheme,
                              bool showWindow, bool enableValidation, GLFWwindow* anchor) {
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
    int height = static_cast<int>(std::lround(540.0f * monitorScale));
    width = std::min(width, std::max(480, workWidth - 80));
    height = std::min(height, std::max(360, workHeight - 80));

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

    std::string title = Tr("选择场景文件");
    switch (mode) {
    case FilePicker::Mode::Folder:
        title = Tr("选择项目路径");
        break;
    case FilePicker::Mode::ProjectFolder:
        title = Tr("导入项目文件夹");
        break;
    case FilePicker::Mode::TextureFile:
        title = Tr("选择 UV 贴图");
        break;
    case FilePicker::Mode::ImageFile:
        title = Tr("选择图片纹理");
        break;
    case FilePicker::Mode::SceneFile:
        title = Tr("选择场景文件");
        break;
    case FilePicker::Mode::MaterialFile:
        title = Tr("选择材质文件");
        break;
    case FilePicker::Mode::FontFile:
        title = Tr("选择字体文件");
        break;
    }
    window_ = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window_) {
        LogError("Could not create the file picker window");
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
            hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&FilePickerWindow::WindowProc)));
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        DragAcceptFiles(hwnd_, TRUE);
    }
    platform::ApplyWindowTheme(hwnd_, dark_);

    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, &FilePickerWindow::KeyCallback);
    glfwSetCharCallback(window_, &FilePickerWindow::CharCallback);
    glfwSetMouseButtonCallback(window_, &FilePickerWindow::MouseButtonCallback);
    glfwSetScrollCallback(window_, &FilePickerWindow::ScrollCallback);
    glfwSetWindowContentScaleCallback(window_, &FilePickerWindow::ContentScaleCallback);

    float scaleSampleX = 1.0f;
    float scaleSampleY = 1.0f;
    glfwGetWindowContentScale(window_, &scaleSampleX, &scaleSampleY);
    scale_ = std::max(1.0f, std::max(scaleSampleX, scaleSampleY));

    if (!fonts_.Load()) {
        LogError("Could not load the file picker UI font");
        Destroy();
        return false;
    }

    vulkan_ = std::make_unique<VulkanContext>();
    if (!vulkan_->Initialize(window_, validationEnabled_)) {
        LogError("File picker window Vulkan initialization failed");
        Destroy();
        return false;
    }
    renderer_ = std::make_unique<UiRenderer>(*vulkan_);
    if (!renderer_->InitializeWindow(window_)) {
        LogError("File picker UI renderer initialization failed");
        Destroy();
        return false;
    }

    int framebufferWidth = 1;
    int framebufferHeight = 1;
    glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        LogError("File picker window has no drawable area");
        Destroy();
        return false;
    }

    drawList_ = std::make_unique<DrawList>();
    page_ = std::make_unique<FilePicker>(fonts_);
    page_->SetTheme(theme_);
    page_->SetViewport({0.0f, 0.0f, static_cast<float>(framebufferWidth),
                        static_cast<float>(framebufferHeight)},
                       scale_);
    page_->Open(mode, root, initial);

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
        LogError("Could not render the first file picker frame");
        Destroy();
        return false;
    }

    if (showWindow) {
        glfwShowWindow(window_);
        glfwFocusWindow(window_);
    }
    return true;
}

void FilePickerWindow::Destroy() {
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
            DragAcceptFiles(hwnd_, FALSE);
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

void FilePickerWindow::ApplyTheme(bool darkTheme) {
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

bool FilePickerWindow::ShouldClose() const {
    return window_ && glfwWindowShouldClose(window_);
}

UiInput FilePickerWindow::BuildInput(int framebufferWidth, int framebufferHeight,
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

void FilePickerWindow::ResetInputEdges() {
    mousePressed_ = false;
    mouseReleased_ = false;
    mousePressedRight_ = false;
    mouseReleasedRight_ = false;
    pendingScroll_ = 0.0f;
    pendingKeys_.clear();
    pendingChars_.clear();
}

void FilePickerWindow::ApplyCursor(CursorType cursor) {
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
    default:
        native = nullptr;
        break;
    }
    glfwSetCursor(window_, native);
}

bool FilePickerWindow::RenderFrame() {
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

    page_->SetViewport({0.0f, 0.0f, static_cast<float>(framebufferWidth),
                        static_cast<float>(framebufferHeight)},
                       scale_);
    page_->SetTheme(theme_);
    const UiInput input =
        BuildInput(framebufferWidth, framebufferHeight, windowWidth, windowHeight);
    FilePicker::Result result = page_->Update(input);
    if (result == FilePicker::Result::None && !pendingDrops_.empty()) {
        std::vector<std::filesystem::path> drops;
        drops.swap(pendingDrops_);
        result = page_->AcceptDroppedPaths(drops);
    } else if (!pendingDrops_.empty()) {
        pendingDrops_.clear();
    }
    const CursorType cursor = page_->CursorIsHand(input.mouseX, input.mouseY)
                                  ? CursorType::Hand
                                  : CursorType::Arrow;
    ResetInputEdges();
    ApplyCursor(cursor);

    drawList_->Clear();
    page_->Draw(*drawList_);
    const bool rendered = renderer_->RenderWindow(*drawList_, fonts_, theme_.editorBg);
    if (!rendered) {
        return false;
    }
    if (result == FilePicker::Result::Accepted) {
        if (onAccepted) {
            onAccepted(page_->ResultPath());
        }
        glfwSetWindowShouldClose(window_, GLFW_TRUE);
    } else if (result == FilePicker::Result::Cancelled) {
        if (onCancelled) {
            onCancelled();
        }
        glfwSetWindowShouldClose(window_, GLFW_TRUE);
    }
    return true;
}

LRESULT CALLBACK FilePickerWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                              LPARAM lParam) {
    FilePickerWindow* self =
        reinterpret_cast<FilePickerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        return self->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT FilePickerWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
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
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wParam);
        if (drop) {
            const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                const UINT length = DragQueryFileW(drop, i, nullptr, 0);
                if (length == 0) {
                    continue;
                }
                std::wstring buffer(length + 1, L'\0');
                const UINT copied = DragQueryFileW(drop, i, buffer.data(), length + 1);
                if (copied > 0) {
                    buffer.resize(copied);
                    pendingDrops_.emplace_back(buffer);
                }
            }
            DragFinish(drop);
        }
        return 0;
    }
    default:
        break;
    }
    if (originalProc_) {
        return CallWindowProcW(originalProc_, hwnd_, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

void FilePickerWindow::KeyCallback(GLFWwindow* window, int key, int scancode, int action,
                                   int mods) {
    (void)scancode;
    (void)mods;
    auto* self = static_cast<FilePickerWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        self->pendingKeys_.push_back(key);
    }
}

void FilePickerWindow::CharCallback(GLFWwindow* window, unsigned int codepoint) {
    auto* self = static_cast<FilePickerWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingChars_.push_back(codepoint);
    }
}

void FilePickerWindow::MouseButtonCallback(GLFWwindow* window, int button, int action,
                                           int mods) {
    (void)mods;
    auto* self = static_cast<FilePickerWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (action == GLFW_PRESS) {
            self->mousePressedRight_ = true;
        } else if (action == GLFW_RELEASE) {
            self->mouseReleasedRight_ = true;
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

void FilePickerWindow::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    (void)xoffset;
    auto* self = static_cast<FilePickerWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingScroll_ += static_cast<float>(yoffset);
    }
}

void FilePickerWindow::ContentScaleCallback(GLFWwindow* window, float xscale, float yscale) {
    (void)xscale;
    (void)yscale;
    auto* self = static_cast<FilePickerWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        float sx = 1.0f;
        float sy = 1.0f;
        glfwGetWindowContentScale(window, &sx, &sy);
        self->scale_ = std::max(1.0f, std::max(sx, sy));
    }
}

FilePickerWindow::~FilePickerWindow() { Destroy(); }

} // namespace intro
