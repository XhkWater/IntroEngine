#include "value_settings_window.h"

#include "draw.h"
#include "icons.h"
#include "log.h"
#include "platform.h"
#include "vk_context.h"
#include "vk_renderer.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <shellapi.h>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

std::string LowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool IsScenePath(const std::filesystem::path& path) {
    return LowerAscii(platform::PathToUtf8(path.extension())) == ".iscene";
}

} // namespace

ValueSettingsWindow::ValueSettingsWindow() = default;

HBRUSH ValueSettingsWindow::MakeBackgroundBrush(bool dark) {
    return CreateSolidBrush(dark ? RGB(22, 22, 26) : RGB(244, 245, 248));
}

bool ValueSettingsWindow::Create(ValueSettingsKind kind, bool darkTheme, bool showWindow,
                                 bool enableValidation, GLFWwindow* anchor) {
    if (window_) {
        return true;
    }
    kind_ = kind;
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

    const bool scene = kind_ == ValueSettingsKind::SceneDefaultCamera;
    int width = static_cast<int>(std::lround(560.0f * monitorScale));
    int height = static_cast<int>(std::lround((scene ? 430.0f : 292.0f) * monitorScale));
    width = std::min(width, std::max(420, workWidth - 80));
    height = std::min(height, std::max(260, workHeight - 80));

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

    const char* title = scene ? "场景设置" : "项目设置";
    window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (!window_) {
        LogError("Could not create the settings window");
        return false;
    }

    glfwSetWindowSizeLimits(window_,
                            std::min(static_cast<int>(std::lround(440.0f * monitorScale)), width),
                            std::min(static_cast<int>(std::lround((scene ? 360.0f : 250.0f) *
                                                                 monitorScale)),
                                     height),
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
            hwnd_, GWLP_WNDPROC,
            reinterpret_cast<LONG_PTR>(&ValueSettingsWindow::WindowProc)));
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        DragAcceptFiles(hwnd_, TRUE);
    }
    platform::ApplyWindowTheme(hwnd_, dark_);

    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, &ValueSettingsWindow::KeyCallback);
    glfwSetCharCallback(window_, &ValueSettingsWindow::CharCallback);
    glfwSetMouseButtonCallback(window_, &ValueSettingsWindow::MouseButtonCallback);
    glfwSetScrollCallback(window_, &ValueSettingsWindow::ScrollCallback);
    glfwSetWindowContentScaleCallback(window_, &ValueSettingsWindow::ContentScaleCallback);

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
        LogError("Settings window Vulkan initialization failed");
        Destroy();
        return false;
    }
    renderer_ = std::make_unique<UiRenderer>(*vulkan_);
    if (!renderer_->InitializeWindow(window_)) {
        LogError("Settings window UI renderer initialization failed");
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
    bounds_ = {0.0f, 0.0f, static_cast<float>(framebufferWidth),
               static_cast<float>(framebufferHeight)};
    Layout();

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
        LogError("Could not render the first settings window frame");
        Destroy();
        return false;
    }

    if (showWindow) {
        glfwShowWindow(window_);
        glfwFocusWindow(window_);
    }
    return true;
}

void ValueSettingsWindow::Destroy() {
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

void ValueSettingsWindow::ApplyTheme(bool darkTheme) {
    dark_ = darkTheme;
    theme_ = MakeTheme(dark_);
    if (brush_) {
        DeleteObject(brush_);
    }
    brush_ = MakeBackgroundBrush(dark_);
    if (hwnd_) {
        platform::ApplyWindowTheme(hwnd_, dark_);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
}

bool ValueSettingsWindow::ShouldClose() const {
    return window_ && glfwWindowShouldClose(window_);
}

float ValueSettingsWindow::S(float value) const { return std::round(value * scale_); }

int ValueSettingsWindow::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float ValueSettingsWindow::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

UiInput ValueSettingsWindow::BuildInput(int framebufferWidth, int framebufferHeight,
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
        input.time = glfwGetTime();
    }
    return input;
}

void ValueSettingsWindow::ResetInputEdges() {
    mousePressed_ = false;
    mouseReleased_ = false;
    mousePressedRight_ = false;
    mouseReleasedRight_ = false;
    pendingScroll_ = 0.0f;
    pendingScrollX_ = 0.0f;
    pendingKeys_.clear();
    pendingChars_.clear();
}

void ValueSettingsWindow::ApplyCursor(CursorType cursor) {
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

void ValueSettingsWindow::Layout() {
    const float padding = S(24.0f);
    titleRect_ = {padding, padding - S(2.0f), std::max(0.0f, bounds_.w - padding * 2.0f),
                  S(30.0f)};
    subtitleRect_ = {padding, titleRect_.bottom() + S(2.0f),
                     std::max(0.0f, bounds_.w - padding * 2.0f), S(18.0f)};
    cardRect_ = {padding, subtitleRect_.bottom() + S(18.0f),
                 std::max(0.0f, bounds_.w - padding * 2.0f), S(84.0f)};
    const float buttonWidth = S(88.0f);
    const float buttonHeight = S(38.0f);
    buttonRect_ = {cardRect_.right() - S(16.0f) - buttonWidth,
                   cardRect_.y + (cardRect_.h - buttonHeight) * 0.5f, buttonWidth,
                   buttonHeight};
    valueRect_ = {cardRect_.x + S(16.0f), cardRect_.y + S(28.0f),
                  std::max(0.0f, buttonRect_.x - S(12.0f) - (cardRect_.x + S(16.0f))),
                  S(44.0f)};
    hintRect_ = {padding, cardRect_.bottom() + S(12.0f),
                 std::max(0.0f, bounds_.w - padding * 2.0f), S(20.0f)};
    const float chooserTop = hintRect_.bottom() + S(10.0f);
    chooserRect_ = {padding, chooserTop, std::max(0.0f, bounds_.w - padding * 2.0f),
                    std::max(0.0f, bounds_.bottom() - padding - chooserTop)};
    chooserHeaderRect_ = {chooserRect_.x, chooserRect_.y, chooserRect_.w, S(34.0f)};
    chooserListRect_ = {chooserRect_.x, chooserHeaderRect_.bottom(), chooserRect_.w,
                        std::max(0.0f, chooserRect_.h - S(34.0f))};
}

int ValueSettingsWindow::ChooserRowAt(float x, float y) const {
    if (!chooserListRect_.contains(x, y)) {
        return -1;
    }
    const float rowHeight = S(32.0f);
    const int row = static_cast<int>(std::floor((y - chooserListRect_.y + chooserScroll_) /
                                                std::max(rowHeight, 1.0f)));
    if (row < 0 || row >= static_cast<int>(choices_.size())) {
        return -1;
    }
    return row;
}

bool ValueSettingsWindow::ApplyChoice(int id) {
    if (!onChooseId) {
        return false;
    }
    return onChooseId(id);
}

bool ValueSettingsWindow::ApplyFileDrop(const std::filesystem::path& path) {
    std::error_code ec;
    if (kind_ != ValueSettingsKind::ProjectDefaultScene || path.empty() || !IsScenePath(path) ||
        !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    if (!onChoosePath) {
        return false;
    }
    return onChoosePath(path);
}

bool ValueSettingsWindow::DropFilesForPreview(
    const std::vector<std::filesystem::path>& paths) {
    for (const std::filesystem::path& path : paths) {
        if (ApplyFileDrop(path)) {
            return true;
        }
    }
    return false;
}

void ValueSettingsWindow::SetCameraDragState(bool active, bool valid, int objectId,
                                             const std::string& name, bool released) {
    cameraDragActive_ = active;
    cameraDragValid_ = valid;
    cameraDragId_ = objectId;
    cameraDragName_ = name;
    cameraDragReleased_ = released;
}

void ValueSettingsWindow::SetFileDragState(bool active, bool valid,
                                           const std::filesystem::path& path, bool released) {
    fileDragActive_ = active;
    fileDragValid_ = valid;
    fileDragPath_ = path;
    fileDragReleased_ = released;
}

bool ValueSettingsWindow::RenderFrame() {
    if (!window_ || !renderer_ || !drawList_) {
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
    bounds_ = {0.0f, 0.0f, static_cast<float>(framebufferWidth),
               static_cast<float>(framebufferHeight)};

    if (kind_ == ValueSettingsKind::ProjectDefaultScene && !pendingDrops_.empty()) {
        std::vector<std::filesystem::path> drops;
        drops.swap(pendingDrops_);
        for (const std::filesystem::path& path : drops) {
            if (ApplyFileDrop(path)) {
                break;
            }
        }
    }

    const UiInput input =
        BuildInput(framebufferWidth, framebufferHeight, windowWidth, windowHeight);
    lastMouseX_ = input.mouseX;
    lastMouseY_ = input.mouseY;
    Layout();

    if (chooserOpen_) {
        if (getChoices) {
            choices_ = getChoices();
        }
    }

    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (chooserOpen_) {
            chooserOpen_ = false;
        } else {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }
    }

    // Cross-window drops from the main window's outliner / file explorer.
    const bool overCard = cardRect_.contains(lastMouseX_, lastMouseY_);
    if (kind_ == ValueSettingsKind::SceneDefaultCamera) {
        if (cameraDragActive_ && cameraDragValid_ && cameraDragReleased_ && overCard) {
            (void)ApplyChoice(cameraDragId_);
            cameraDragActive_ = false;
            cameraDragReleased_ = false;
        }
    } else {
        if (fileDragActive_ && fileDragValid_ && fileDragReleased_ && overCard) {
            (void)ApplyFileDrop(fileDragPath_);
            fileDragActive_ = false;
            fileDragReleased_ = false;
        }
    }

    if (input.mousePressed) {
        if (chooserOpen_ && chooserRect_.contains(lastMouseX_, lastMouseY_)) {
            const int row = ChooserRowAt(lastMouseX_, lastMouseY_);
            if (row >= 0) {
                const int choiceId = choices_[static_cast<size_t>(row)].id;
                (void)ApplyChoice(choiceId);
                chooserOpen_ = false;
            }
        } else if (buttonRect_.contains(lastMouseX_, lastMouseY_)) {
            if (kind_ == ValueSettingsKind::SceneDefaultCamera) {
                chooserOpen_ = !chooserOpen_;
                chooserScroll_ = 0.0f;
                if (chooserOpen_ && getChoices) {
                    choices_ = getChoices();
                }
            } else if (onBrowse) {
                onBrowse();
            }
        } else if (chooserOpen_) {
            chooserOpen_ = false;
        }
    }

    if (chooserOpen_ && std::fabs(input.scrollY) > 0.0001f) {
        const float rowHeight = S(32.0f);
        const float content = rowHeight * static_cast<float>(choices_.size());
        const float maxScroll = std::max(0.0f, content - chooserListRect_.h);
        chooserScroll_ = std::clamp(chooserScroll_ - input.scrollY * S(48.0f), 0.0f, maxScroll);
    }
    if (!chooserOpen_) {
        chooserScroll_ = 0.0f;
    }

    const bool overButton = buttonRect_.contains(lastMouseX_, lastMouseY_);
    const bool overChoice = chooserOpen_ && ChooserRowAt(lastMouseX_, lastMouseY_) >= 0;
    const CursorType cursor =
        (overButton || overChoice) ? CursorType::Hand : CursorType::Arrow;
    ResetInputEdges();
    ApplyCursor(cursor);

    drawList_->Clear();
    Draw(*drawList_, input);
    return renderer_->RenderWindow(*drawList_, fonts_, theme_.editorBg);
}

void ValueSettingsWindow::Draw(DrawList& drawList, const UiInput& input) {
    drawList.AddRect(bounds_, theme_.editorBg);

    const bool scene = kind_ == ValueSettingsKind::SceneDefaultCamera;
    const std::string title = scene ? "场景设置" : "项目设置";
    const std::string subtitle =
        scene ? "设置当前场景的默认相机" : "设置项目的默认场景";
    const int titlePx = Px(18.0f);
    const int subtitlePx = Px(12.0f);
    drawList.AddText(fonts_, titleRect_.x,
                     BaselineInRect(titleRect_, kFaceBold, titlePx), title, kFaceBold,
                     titlePx, theme_.text);
    drawList.AddTextEllipsized(fonts_, subtitleRect_.x,
                               BaselineInRect(subtitleRect_, kFaceRegular, subtitlePx),
                               subtitle, kFaceRegular, subtitlePx, theme_.textDim,
                               subtitleRect_.w);

    const bool cameraHover = scene && cameraDragActive_ && cameraDragValid_ && cardRect_.contains(
        lastMouseX_, lastMouseY_);
    const bool fileHover = !scene && fileDragActive_ && fileDragValid_ && cardRect_.contains(
        lastMouseX_, lastMouseY_);
    const bool dropHover = cameraHover || fileHover;

    drawList.AddRoundedRect(cardRect_, S(10.0f), theme_.fieldBg);
    if (dropHover) {
        drawList.AddRoundedRect(cardRect_, S(10.0f), WithAlpha(theme_.accent, 30));
    }
    drawList.AddRoundedRectOutline(cardRect_, S(10.0f),
                                   dropHover ? std::max(1.5f, S(1.5f)) : S(1.0f),
                                   dropHover || chooserOpen_ ? theme_.accent
                                                             : theme_.fieldBorder);

    const std::string caption = scene ? "默认相机" : "默认场景";
    const float captionBaseline = cardRect_.y + S(22.0f);
    const int captionPx = Px(11.0f);
    drawList.AddTextEllipsized(fonts_, cardRect_.x + S(16.0f), captionBaseline, caption,
                               kFaceRegular, captionPx, theme_.textDim,
                               std::max(0.0f, cardRect_.w - S(32.0f)));

    std::string value = getDisplayValue ? getDisplayValue() : std::string();
    const bool emptyValue = value.empty();
    if (emptyValue) {
        value = scene ? "无" : "无";
    }
    const int valuePx = Px(15.0f);
    drawList.AddTextEllipsized(fonts_, valueRect_.x,
                               BaselineInRect(valueRect_, kFaceBold, valuePx), value,
                               kFaceBold, valuePx,
                               emptyValue ? theme_.textFaint : theme_.text,
                               valueRect_.w);

    const bool buttonHover = buttonRect_.contains(lastMouseX_, lastMouseY_);
    const bool buttonPressed = buttonHover && mouseDown_;
    const Color buttonBg = buttonPressed
                               ? theme_.accentPressed
                               : (buttonHover ? theme_.accentHover : theme_.accent);
    drawList.AddRoundedRect(buttonRect_, S(8.0f), buttonBg);
    const int buttonPx = Px(13.0f);
    const std::string buttonLabel = "选择";
    const float labelWidth = fonts_.Measure(buttonLabel, kFaceRegular, buttonPx);
    drawList.AddText(fonts_, buttonRect_.center().x - labelWidth * 0.5f,
                     BaselineInRect(buttonRect_, kFaceRegular, buttonPx), buttonLabel,
                     kFaceRegular, buttonPx, theme_.accentText);

    const int hintPx = Px(12.0f);
    std::string hint;
    if (dropHover) {
        hint = scene ? "松开鼠标，设为默认相机" : "松开鼠标，设为默认场景";
    } else if (scene) {
        hint = "点击选择，或从场景大纲拖到此处";
    } else {
        hint = "点击选择，或从文件资源管理器拖到此处";
    }
    drawList.AddTextEllipsized(fonts_, hintRect_.x,
                               BaselineInRect(hintRect_, kFaceRegular, hintPx), hint,
                               kFaceRegular, hintPx,
                               dropHover ? theme_.accent : theme_.textFaint, hintRect_.w);

    if (!scene || !chooserOpen_) {
        return;
    }

    // Outliner-like camera chooser panel.
    drawList.AddRoundedRect(chooserRect_, S(10.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(chooserRect_, S(10.0f), S(1.0f), theme_.dialogBorder);
    const int headerPx = Px(13.0f);
    drawList.AddTextEllipsized(fonts_, chooserHeaderRect_.x + S(14.0f),
                               BaselineInRect(chooserHeaderRect_, kFaceBold, headerPx),
                               "选择默认相机", kFaceBold, headerPx, theme_.text,
                               std::max(0.0f, chooserHeaderRect_.w - S(28.0f)));
    drawList.AddRect({chooserHeaderRect_.x + S(1.0f), chooserHeaderRect_.bottom() - S(1.0f),
                      std::max(0.0f, chooserHeaderRect_.w - S(2.0f)), S(1.0f)},
                     WithAlpha(theme_.divider, 170));

    const float rowHeight = S(32.0f);
    const float contentHeight = rowHeight * static_cast<float>(choices_.size());
    const float maxScroll = std::max(0.0f, contentHeight - chooserListRect_.h);
    chooserScroll_ = std::clamp(chooserScroll_, 0.0f, maxScroll);

    drawList.SetScissor(chooserListRect_);
    const int hoverRow = ChooserRowAt(lastMouseX_, lastMouseY_);
    const int rowPx = Px(13.0f);
    for (int i = 0; i < static_cast<int>(choices_.size()); ++i) {
        const float rowY = chooserListRect_.y + static_cast<float>(i) * rowHeight -
                           chooserScroll_;
        if (rowY + rowHeight < chooserListRect_.y ||
            rowY > chooserListRect_.bottom()) {
            continue;
        }
        const Rect row{chooserListRect_.x + S(6.0f), rowY,
                       std::max(0.0f, chooserListRect_.w - S(12.0f)), rowHeight};
        const ValueSettingsChoice& choice = choices_[static_cast<size_t>(i)];
        if (choice.selected) {
            drawList.AddRoundedRect(row.inset(S(1.0f)), S(6.0f),
                                    WithAlpha(theme_.accent, 45));
        } else if (i == hoverRow) {
            drawList.AddRoundedRect(row.inset(S(1.0f)), S(6.0f), theme_.menuHover);
        }
        const float iconSize = S(16.0f);
        const Rect iconBox{row.x + S(10.0f), row.y + (row.h - iconSize) * 0.5f, iconSize,
                           iconSize};
        icons::Camera(drawList, iconBox,
                      choice.selected ? theme_.accent : theme_.textDim);
        const float textX = iconBox.right() + S(10.0f);
        const float checkSpace = choice.selected ? S(28.0f) : S(12.0f);
        const float textWidth = std::max(0.0f, row.right() - checkSpace - textX);
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(row, kFaceRegular, rowPx), choice.name,
                                   kFaceRegular, rowPx,
                                   choice.selected ? theme_.text : theme_.text, textWidth);
        if (choice.selected) {
            const float checkSize = S(15.0f);
            const Rect checkBox{row.right() - S(12.0f) - checkSize,
                                row.y + (row.h - checkSize) * 0.5f, checkSize,
                                checkSize};
            icons::Check(drawList, checkBox, theme_.accent);
        }
    }
    if (choices_.empty()) {
        const int emptyPx = Px(13.0f);
        const std::string emptyText = "场景中没有相机";
        const float width = fonts_.Measure(emptyText, kFaceRegular, emptyPx);
        const float baseline = chooserListRect_.y +
                               (chooserListRect_.h - (fonts_.Ascent(kFaceRegular, emptyPx) -
                                                      fonts_.Descent(kFaceRegular, emptyPx))) *
                                   0.5f +
                               fonts_.Ascent(kFaceRegular, emptyPx);
        drawList.AddText(fonts_, chooserListRect_.center().x - width * 0.5f, baseline,
                         emptyText, kFaceRegular, emptyPx, theme_.textFaint);
    }
    drawList.ResetScissor();

    if (contentHeight > chooserListRect_.h + 0.5f) {
        const float trackWidth = S(6.0f);
        const float trackX = chooserRect_.right() - S(9.0f) - trackWidth;
        const float trackY = chooserListRect_.y + S(4.0f);
        const float trackHeight = std::max(0.0f, chooserListRect_.h - S(8.0f));
        const float thumbHeight =
            std::max(S(22.0f),
                     trackHeight * (chooserListRect_.h / std::max(contentHeight, 1.0f)));
        const float travel = std::max(0.0f, trackHeight - thumbHeight);
        const float thumbY =
            trackY + travel * std::clamp(chooserScroll_ / std::max(maxScroll, 1.0f), 0.0f, 1.0f);
        if (trackHeight > 0.0f) {
            drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight},
                                    trackWidth * 0.5f, WithAlpha(theme_.divider, 150));
            drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight},
                                    trackWidth * 0.5f, theme_.textDim);
        }
    }
    (void)input;
}

LRESULT CALLBACK ValueSettingsWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam,
                                                 LPARAM lParam) {
    ValueSettingsWindow* self =
        reinterpret_cast<ValueSettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        return self->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT ValueSettingsWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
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

void ValueSettingsWindow::KeyCallback(GLFWwindow* window, int key, int scancode, int action,
                                      int mods) {
    (void)scancode;
    (void)mods;
    auto* self = static_cast<ValueSettingsWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        self->pendingKeys_.push_back(key);
    }
}

void ValueSettingsWindow::CharCallback(GLFWwindow* window, unsigned int codepoint) {
    auto* self = static_cast<ValueSettingsWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingChars_.push_back(codepoint);
    }
}

void ValueSettingsWindow::MouseButtonCallback(GLFWwindow* window, int button, int action,
                                              int mods) {
    (void)mods;
    auto* self = static_cast<ValueSettingsWindow*>(glfwGetWindowUserPointer(window));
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

void ValueSettingsWindow::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    auto* self = static_cast<ValueSettingsWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingScrollX_ += static_cast<float>(xoffset);
        self->pendingScroll_ += static_cast<float>(yoffset);
    }
}

void ValueSettingsWindow::ContentScaleCallback(GLFWwindow* window, float xscale,
                                               float yscale) {
    (void)xscale;
    (void)yscale;
    auto* self = static_cast<ValueSettingsWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        float sx = 1.0f;
        float sy = 1.0f;
        glfwGetWindowContentScale(window, &sx, &sy);
        self->scale_ = std::max(1.0f, std::max(sx, sy));
    }
}

ValueSettingsWindow::~ValueSettingsWindow() { Destroy(); }

} // namespace intro
