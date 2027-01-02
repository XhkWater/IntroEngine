#include "ui/dialogs/value_settings_window.h"

#include "render/draw.h"
#include "render/icons.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/platform.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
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
    projectTab_ = ProjectSettingsTab::General;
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

    const bool projectSettings = kind_ == ValueSettingsKind::ProjectDefaultScene;
    int width = static_cast<int>(std::lround((projectSettings ? 760.0f : 560.0f) * monitorScale));
    int height = static_cast<int>(std::lround((projectSettings ? 600.0f : 450.0f) * monitorScale));
    width = std::min(width, std::max(420, workWidth - 80));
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

    const char* title =
        kind_ == ValueSettingsKind::SceneDefaultCamera ? Tr("场景设置") : Tr("项目设置");
    window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (!window_) {
        LogError("Could not create the settings window");
        return false;
    }

    glfwSetWindowSizeLimits(window_,
                            std::min(static_cast<int>(std::lround((projectSettings ? 620.0f : 440.0f) *
                                                                 monitorScale)),
                                     width),
                            std::min(static_cast<int>(std::lround((projectSettings ? 480.0f : 340.0f) *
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
    const bool project = kind_ == ValueSettingsKind::ProjectDefaultScene;
    titleRect_ = {padding, padding - S(2.0f), std::max(0.0f, bounds_.w - padding * 2.0f),
                  project ? S(28.0f) : S(30.0f)};
    subtitleRect_ = {padding, titleRect_.bottom() + S(2.0f),
                     std::max(0.0f, bounds_.w - padding * 2.0f), S(18.0f)};
    sidebarRect_ = {};
    generalTabRect_ = {};
    gameRenderTabRect_ = {};
    nameCardRect_ = {};
    nameValueRect_ = {};
    cardRect_ = {};
    valueRect_ = {};
    buttonRect_ = {};
    hintRect_ = {};
    fixedCardRect_ = {};
    fixedValueRect_ = {};
    renderFpsCardRect_ = {};
    renderFpsValueRect_ = {};
    renderEndFrameCardRect_ = {};
    renderEndFrameValueRect_ = {};
    includeCardRect_ = {};
    includeHeaderRect_ = {};
    includeListRect_ = {};
    includeAddButton_ = {};
    includeHintRect_ = {};
    includeScrollTrack_ = {};
    includeRows_.clear();
    includeRemoveButtons_.clear();
    includeRemovable_.clear();
    includePaths_.clear();
    includeMaxScroll_ = 0.0f;
    chooserRect_ = {};
    chooserHeaderRect_ = {};
    chooserListRect_ = {};

    if (project) {
        // Left category sidebar, right settings panel.
        const float contentTop = subtitleRect_.bottom() + S(14.0f);
        const float contentBottom = std::max(contentTop, bounds_.h - padding);
        const float sidebarWidth = S(148.0f);
        sidebarRect_ = {padding, contentTop, sidebarWidth, contentBottom - contentTop};
        const float tabPad = S(8.0f);
        const float tabHeight = S(38.0f);
        const float tabGap = S(4.0f);
        const float tabWidth = std::max(0.0f, sidebarRect_.w - tabPad * 2.0f);
        generalTabRect_ = {sidebarRect_.x + tabPad, sidebarRect_.y + tabPad, tabWidth,
                           tabHeight};
        gameRenderTabRect_ = {sidebarRect_.x + tabPad, generalTabRect_.bottom() + tabGap,
                              tabWidth, tabHeight};

        const float panelX = sidebarRect_.right() + S(16.0f);
        const float panelWidth = std::max(0.0f, bounds_.w - padding - panelX);
        const float panelTop = contentTop;
        const float panelBottom = contentBottom;
        const float hintHeight = S(18.0f);
        const float hintGap = S(4.0f);

        if (projectTab_ == ProjectSettingsTab::General) {
            nameCardRect_ = {panelX, panelTop, panelWidth, S(72.0f)};
            nameValueRect_ = {nameCardRect_.x + S(16.0f), nameCardRect_.y + S(28.0f),
                              std::max(0.0f, nameCardRect_.w - S(32.0f)), S(36.0f)};
            cardRect_ = {panelX, nameCardRect_.bottom() + S(12.0f), panelWidth, S(84.0f)};
            const float buttonWidth = S(88.0f);
            const float buttonHeight = S(36.0f);
            buttonRect_ = {cardRect_.right() - S(16.0f) - buttonWidth,
                           cardRect_.y + (cardRect_.h - buttonHeight) * 0.5f, buttonWidth,
                           buttonHeight};
            valueRect_ = {cardRect_.x + S(16.0f), cardRect_.y + S(28.0f),
                          std::max(0.0f,
                                   buttonRect_.x - S(12.0f) - (cardRect_.x + S(16.0f))),
                          S(44.0f)};

            includeHintRect_ = {panelX, std::max(panelTop, panelBottom - hintHeight),
                                panelWidth, hintHeight};
            const float includeTop = cardRect_.bottom() + S(12.0f);
            const float includeBottom =
                std::max(includeTop, includeHintRect_.y - hintGap - S(4.0f));
            includeCardRect_ = {panelX, includeTop, panelWidth, includeBottom - includeTop};
            includeHeaderRect_ = {includeCardRect_.x + S(16.0f),
                                  includeCardRect_.y + S(10.0f),
                                  std::max(0.0f, includeCardRect_.w - S(32.0f)), S(30.0f)};
            const float addWidth = S(76.0f);
            const float addHeight = S(28.0f);
            includeAddButton_ = {includeCardRect_.right() - S(16.0f) - addWidth,
                                 includeHeaderRect_.center().y - addHeight * 0.5f,
                                 addWidth, addHeight};
            const float listTop = includeHeaderRect_.bottom() + S(4.0f);
            const float listBottom =
                std::max(listTop, includeCardRect_.bottom() - S(10.0f));
            includeListRect_ = {includeCardRect_.x + S(8.0f), listTop,
                                std::max(0.0f, includeCardRect_.w - S(16.0f)),
                                listBottom - listTop};

            std::vector<ValueSettingsChoice> items;
            if (getIncludedScenes) {
                items = getIncludedScenes();
            }
            const float rowHeight = S(34.0f);
            const float rowGap = S(4.0f);
            const float rowPitch = rowHeight + rowGap;
            const float content =
                items.empty()
                    ? 0.0f
                    : static_cast<float>(items.size()) * rowHeight +
                          static_cast<float>(items.size() - 1) * rowGap;
            includeMaxScroll_ = std::max(0.0f, content - includeListRect_.h);
            includeScroll_ = std::clamp(includeScroll_, 0.0f, includeMaxScroll_);
            for (size_t i = 0; i < items.size(); ++i) {
                const float rowY = includeListRect_.y +
                                   static_cast<float>(i) * rowPitch - includeScroll_;
                includeRows_.push_back(
                    {includeListRect_.x, rowY, includeListRect_.w, rowHeight});
                includePaths_.push_back(items[i].name);
                includeRemovable_.push_back(!items[i].selected);
                if (!items[i].selected) {
                    const float removeWidth = S(30.0f);
                    const float removeHeight = S(26.0f);
                    includeRemoveButtons_.push_back(
                        {includeRows_.back().right() - S(6.0f) - removeWidth,
                         includeRows_.back().y + (rowHeight - removeHeight) * 0.5f,
                         removeWidth, removeHeight});
                } else {
                    includeRemoveButtons_.push_back({});
                }
            }
            if (includeMaxScroll_ > 0.0f) {
                const float trackWidth = S(5.0f);
                includeScrollTrack_ = {
                    includeListRect_.right() - S(6.0f) - trackWidth,
                    includeListRect_.y + S(2.0f), trackWidth,
                    std::max(0.0f, includeListRect_.h - S(4.0f))};
            }
        } else {
            fixedCardRect_ = {panelX, panelTop, panelWidth, S(78.0f)};
            fixedValueRect_ = {fixedCardRect_.x + S(16.0f), fixedCardRect_.y + S(28.0f),
                               std::max(0.0f, fixedCardRect_.w - S(32.0f)), S(40.0f)};
            // 渲染 FPS and 渲染结束帧 sit side by side below FixedUpdate.
            const float renderGap = S(12.0f);
            const float renderWidth = std::max(0.0f, (panelWidth - renderGap) * 0.5f);
            const float renderTop = fixedCardRect_.bottom() + S(12.0f);
            renderFpsCardRect_ = {panelX, renderTop, renderWidth, S(78.0f)};
            renderEndFrameCardRect_ = {panelX + renderWidth + renderGap, renderTop,
                                       renderWidth, S(78.0f)};
            renderFpsValueRect_ = {renderFpsCardRect_.x + S(16.0f),
                                   renderFpsCardRect_.y + S(28.0f),
                                   std::max(0.0f, renderFpsCardRect_.w - S(32.0f)),
                                   S(40.0f)};
            renderEndFrameValueRect_ = {renderEndFrameCardRect_.x + S(16.0f),
                                        renderEndFrameCardRect_.y + S(28.0f),
                                        std::max(0.0f,
                                                 renderEndFrameCardRect_.w - S(32.0f)),
                                        S(40.0f)};
            const float hintTop = std::min(
                std::max(renderFpsCardRect_.bottom(), renderEndFrameCardRect_.bottom()) +
                    S(12.0f),
                std::max(panelTop, panelBottom - hintHeight));
            hintRect_ = {panelX, hintTop, panelWidth, hintHeight};
        }
    } else {
        cardRect_ = {padding, subtitleRect_.bottom() + S(18.0f),
                     std::max(0.0f, bounds_.w - padding * 2.0f), S(84.0f)};
        const float buttonWidth = S(88.0f);
        const float buttonHeight = S(36.0f);
        buttonRect_ = {cardRect_.right() - S(16.0f) - buttonWidth,
                       cardRect_.y + (cardRect_.h - buttonHeight) * 0.5f, buttonWidth,
                       buttonHeight};
        valueRect_ = {cardRect_.x + S(16.0f), cardRect_.y + S(28.0f),
                      std::max(0.0f,
                               buttonRect_.x - S(12.0f) - (cardRect_.x + S(16.0f))),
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
}

void ValueSettingsWindow::SetProjectTab(ProjectSettingsTab tab) {
    if (projectTab_ == tab) {
        return;
    }
    projectTab_ = tab;
    nameEditing_ = false;
    nameEditError_ = false;
    nameEditMessage_.clear();
    fixedEditing_ = false;
    fixedEditError_ = false;
    renderFpsEditing_ = false;
    renderFpsEditError_ = false;
    renderEndFrameEditing_ = false;
    renderEndFrameEditError_ = false;
    sceneMessage_.clear();
    sceneMessageError_ = false;
    includeScroll_ = 0.0f;
    Layout();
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

int ValueSettingsWindow::IncludedRowAt(float x, float y) const {
    if (!includeListRect_.contains(x, y)) {
        return -1;
    }
    for (size_t i = 0; i < includeRows_.size(); ++i) {
        if (includeRows_[i].contains(x, y)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void ValueSettingsWindow::SetSceneMessage(const std::string& message, bool error) {
    sceneMessage_ = message;
    sceneMessageError_ = error;
}

bool ValueSettingsWindow::ApplyChoice(int id) {
    if (!onChooseId) {
        return false;
    }
    return onChooseId(id);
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

    const UiInput input =
        BuildInput(framebufferWidth, framebufferHeight, windowWidth, windowHeight);
    lastMouseX_ = input.mouseX;
    lastMouseY_ = input.mouseY;
    Layout();

    const bool project = kind_ == ValueSettingsKind::ProjectDefaultScene;
    if (project && !chooserOpen_ && includeCardRect_.contains(lastMouseX_, lastMouseY_) &&
        std::fabs(input.scrollY) > 0.0001f && includeMaxScroll_ > 0.0f) {
        includeScroll_ = std::clamp(includeScroll_ - input.scrollY * S(56.0f), 0.0f,
                                    includeMaxScroll_);
        Layout();
    }

    if (chooserOpen_) {
        if (getChoices) {
            choices_ = getChoices();
        }
    }

    // Project settings edit the project name and FixedUpdate interval inline
    // (click the value, type, Enter to commit, Esc to cancel).
    bool escapeConsumed = false;
    if (project) {
        if (nameEditing_) {
            TextEditLimits limits;
            limits.maxBytes = 128;
            limits.allowNewline = false;
            TextEditHandleKeys(nameEdit_, input, limits);
            TextEditHandleChars(nameEdit_, input, limits);
            const bool commit = ContainsKey(input, GLFW_KEY_ENTER) ||
                                ContainsKey(input, GLFW_KEY_KP_ENTER);
            if (commit) {
                std::string saveError;
                if (onSetProjectName && onSetProjectName(nameEdit_.text, &saveError)) {
                    nameEditing_ = false;
                    nameEditError_ = false;
                    nameEditMessage_.clear();
                } else {
                    nameEditError_ = true;
                    nameEditMessage_ = saveError.empty() ? "项目名称无效" : saveError;
                }
            } else if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
                nameEditing_ = false;
                nameEditError_ = false;
                nameEditMessage_.clear();
                escapeConsumed = true;
            }
        }
        if (input.mousePressed) {
            if (nameEditing_ && !nameValueRect_.contains(lastMouseX_, lastMouseY_)) {
                nameEditing_ = false;
                nameEditError_ = false;
                nameEditMessage_.clear();
            }
            if (!nameEditing_ && !chooserOpen_ &&
                nameValueRect_.contains(lastMouseX_, lastMouseY_)) {
                nameEditing_ = true;
                nameEditError_ = false;
                nameEditMessage_.clear();
                nameEdit_.text =
                    getNameDisplayValue ? getNameDisplayValue()
                                        : (getDisplayValue ? getDisplayValue() : std::string());
                nameEdit_.SelectAll();
                nameEdit_.blinkStart = input.time;
            }
        }
        if (fixedEditing_ && !nameEditing_) {
            TextEditLimits limits;
            limits.maxBytes = 16;
            limits.allowNewline = false;
            TextEditHandleKeys(fixedEdit_, input, limits);
            TextEditHandleChars(fixedEdit_, input, limits);
            const bool commit = ContainsKey(input, GLFW_KEY_ENTER) ||
                                ContainsKey(input, GLFW_KEY_KP_ENTER);
            if (commit) {
                const std::string text = fixedEdit_.text;
                char* end = nullptr;
                const double parsed = std::strtod(text.c_str(), &end);
                const bool valid = end != text.c_str() && end != nullptr && *end == '\0' &&
                                   std::isfinite(parsed) && parsed > 0.0;
                if (valid && onSetFixedInterval &&
                    onSetFixedInterval(static_cast<float>(std::min(parsed, 10.0)))) {
                    fixedEditing_ = false;
                    fixedEditError_ = false;
                } else {
                    fixedEditError_ = true;
                }
            } else if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
                fixedEditing_ = false;
                fixedEditError_ = false;
                escapeConsumed = true;
            }
        }
        const auto handleIntegerEditor = [&](TextEditState& edit, bool& editing, bool& error,
                                             int minimum, int maximum,
                                             const std::function<bool(int)>& setter) {
            if (!editing) {
                return;
            }
            TextEditLimits limits;
            limits.maxBytes = 12;
            limits.allowNewline = false;
            TextEditHandleKeys(edit, input, limits);
            TextEditHandleChars(edit, input, limits);
            const bool commit = ContainsKey(input, GLFW_KEY_ENTER) ||
                                ContainsKey(input, GLFW_KEY_KP_ENTER);
            if (commit) {
                const std::string text = TrimAscii(edit.text);
                char* end = nullptr;
                const long parsed = text.empty() ? 0 : std::strtol(text.c_str(), &end, 10);
                const bool valid = !text.empty() && end != text.c_str() && end != nullptr &&
                                   *end == '\0' && parsed >= minimum && parsed <= maximum;
                if (valid && setter && setter(static_cast<int>(parsed))) {
                    editing = false;
                    error = false;
                } else {
                    error = true;
                }
            } else if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
                editing = false;
                error = false;
                escapeConsumed = true;
            }
        };
        handleIntegerEditor(renderFpsEdit_, renderFpsEditing_, renderFpsEditError_, 1, 240,
                            onSetRenderFps);
        handleIntegerEditor(renderEndFrameEdit_, renderEndFrameEditing_,
                            renderEndFrameEditError_, 1, 100000, onSetRenderEndFrame);
        if (input.mousePressed) {
            if (fixedEditing_ && !fixedValueRect_.contains(lastMouseX_, lastMouseY_)) {
                fixedEditing_ = false;
                fixedEditError_ = false;
            }
            if (renderFpsEditing_ && !renderFpsValueRect_.contains(lastMouseX_, lastMouseY_)) {
                renderFpsEditing_ = false;
                renderFpsEditError_ = false;
            }
            if (renderEndFrameEditing_ &&
                !renderEndFrameValueRect_.contains(lastMouseX_, lastMouseY_)) {
                renderEndFrameEditing_ = false;
                renderEndFrameEditError_ = false;
            }
            if (!fixedEditing_ && !nameEditing_ && !renderFpsEditing_ &&
                !renderEndFrameEditing_ && !chooserOpen_ &&
                fixedValueRect_.contains(lastMouseX_, lastMouseY_)) {
                fixedEditing_ = true;
                fixedEditError_ = false;
                fixedEdit_.text =
                    getFixedDisplayValue ? getFixedDisplayValue()
                                         : (getDisplayValue ? getDisplayValue() : std::string());
                fixedEdit_.SelectAll();
                fixedEdit_.blinkStart = input.time;
            }
            if (!fixedEditing_ && !nameEditing_ && !renderFpsEditing_ &&
                !renderEndFrameEditing_ && !chooserOpen_ &&
                renderFpsValueRect_.contains(lastMouseX_, lastMouseY_)) {
                renderFpsEditing_ = true;
                renderFpsEditError_ = false;
                renderFpsEdit_.text =
                    getRenderFpsDisplayValue ? getRenderFpsDisplayValue() : std::string("30");
                renderFpsEdit_.SelectAll();
                renderFpsEdit_.blinkStart = input.time;
            }
            if (!fixedEditing_ && !nameEditing_ && !renderFpsEditing_ &&
                !renderEndFrameEditing_ && !chooserOpen_ &&
                renderEndFrameValueRect_.contains(lastMouseX_, lastMouseY_)) {
                renderEndFrameEditing_ = true;
                renderEndFrameEditError_ = false;
                renderEndFrameEdit_.text = getRenderEndFrameDisplayValue
                                               ? getRenderEndFrameDisplayValue()
                                               : std::string("300");
                renderEndFrameEdit_.SelectAll();
                renderEndFrameEdit_.blinkStart = input.time;
            }
        }
    }

    if (!escapeConsumed && ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (chooserOpen_) {
            chooserOpen_ = false;
        } else {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }
    }

    if (input.mousePressed &&
        !(project && (fixedEditing_ || nameEditing_ || renderFpsEditing_ ||
                      renderEndFrameEditing_))) {
        bool consumed = false;
        if (project && (generalTabRect_.contains(lastMouseX_, lastMouseY_) ||
                        gameRenderTabRect_.contains(lastMouseX_, lastMouseY_))) {
            SetProjectTab(generalTabRect_.contains(lastMouseX_, lastMouseY_)
                              ? ProjectSettingsTab::General
                              : ProjectSettingsTab::GameRender);
            consumed = true;
        }
        if (!consumed && project && includeAddButton_.contains(lastMouseX_, lastMouseY_)) {
            sceneMessage_.clear();
            sceneMessageError_ = false;
            if (onAddIncluded) {
                onAddIncluded();
            }
            consumed = true;
        } else if (!consumed && project) {
            const int row = IncludedRowAt(lastMouseX_, lastMouseY_);
            if (row >= 0 && includeRemovable_[static_cast<size_t>(row)] &&
                includeRemoveButtons_[static_cast<size_t>(row)].contains(lastMouseX_,
                                                                         lastMouseY_)) {
                const std::string path = includePaths_[static_cast<size_t>(row)];
                if (onRemoveIncludedScene && onRemoveIncludedScene(path)) {
                    sceneMessage_.clear();
                    sceneMessageError_ = false;
                } else {
                    sceneMessage_ = "默认场景必须保留在包含场景列表中";
                    sceneMessageError_ = true;
                }
                consumed = true;
            }
        }
        if (!consumed && chooserOpen_ && chooserRect_.contains(lastMouseX_, lastMouseY_)) {
            const int row = ChooserRowAt(lastMouseX_, lastMouseY_);
            if (row >= 0) {
                const int choiceId = choices_[static_cast<size_t>(row)].id;
                (void)ApplyChoice(choiceId);
                chooserOpen_ = false;
            }
        } else if (!consumed && buttonRect_.contains(lastMouseX_, lastMouseY_)) {
            if (kind_ == ValueSettingsKind::SceneDefaultCamera) {
                chooserOpen_ = !chooserOpen_;
                chooserScroll_ = 0.0f;
                if (chooserOpen_ && getChoices) {
                    choices_ = getChoices();
                }
            } else if (onBrowse) {
                onBrowse();
            }
        } else if (!consumed && chooserOpen_) {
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

    bool overButton =
        (buttonRect_.contains(lastMouseX_, lastMouseY_)) ||
        (project && (fixedValueRect_.contains(lastMouseX_, lastMouseY_) ||
                     renderFpsValueRect_.contains(lastMouseX_, lastMouseY_) ||
                     renderEndFrameValueRect_.contains(lastMouseX_, lastMouseY_) ||
                     nameValueRect_.contains(lastMouseX_, lastMouseY_)));
    if (project) {
        overButton = overButton || includeAddButton_.contains(lastMouseX_, lastMouseY_) ||
                     generalTabRect_.contains(lastMouseX_, lastMouseY_) ||
                     gameRenderTabRect_.contains(lastMouseX_, lastMouseY_);
        const int includeRow = IncludedRowAt(lastMouseX_, lastMouseY_);
        if (includeRow >= 0 && includeRemovable_[static_cast<size_t>(includeRow)] &&
            includeRemoveButtons_[static_cast<size_t>(includeRow)].contains(lastMouseX_,
                                                                             lastMouseY_)) {
            overButton = true;
        }
    }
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
    const bool project = kind_ == ValueSettingsKind::ProjectDefaultScene;
    const std::string title = scene ? "场景设置" : "项目设置";
    const std::string subtitle =
        scene ? "设置当前场景的默认相机"
              : "设置项目名称、默认场景、包含场景、FixedUpdate 间隔与渲染设置";
    const int titlePx = Px(18.0f);
    const int subtitlePx = Px(12.0f);
    const int captionPx = Px(11.0f);
    const int valuePx = Px(15.0f);
    drawList.AddText(fonts_, titleRect_.x,
                     BaselineInRect(titleRect_, kFaceBold, titlePx), title, kFaceBold,
                     titlePx, theme_.text);
    drawList.AddTextEllipsized(fonts_, subtitleRect_.x,
                               BaselineInRect(subtitleRect_, kFaceRegular, subtitlePx),
                               subtitle, kFaceRegular, subtitlePx, theme_.textDim,
                               subtitleRect_.w);

    if (project) {
        // Left category sidebar: 通用 / 游戏/渲染.
        drawList.AddRoundedRect(sidebarRect_, S(12.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(sidebarRect_, S(12.0f), S(1.0f),
                                       theme_.fieldBorder);
        const auto drawTab = [&](const Rect& rect, const char* label, bool active) {
            if (rect.w <= 1.0f || rect.h <= 1.0f) {
                return;
            }
            const bool hover = rect.contains(lastMouseX_, lastMouseY_);
            if (active) {
                drawList.AddRoundedRect(rect, S(8.0f), WithAlpha(theme_.accent, 38));
                drawList.AddRoundedRect({rect.x, rect.y + S(9.0f), S(3.0f),
                                         rect.h - S(18.0f)},
                                        S(1.5f), theme_.accent);
            } else if (hover) {
                drawList.AddRoundedRect(rect, S(8.0f), theme_.menuHover);
            }
            const int tabPx = Px(13.0f);
            const int face = active ? kFaceBold : kFaceRegular;
            drawList.AddTextEllipsized(
                fonts_, rect.x + S(14.0f), BaselineInRect(rect, face, tabPx), label, face,
                tabPx, active ? theme_.accent : theme_.text,
                std::max(0.0f, rect.w - S(22.0f)));
        };
        drawTab(generalTabRect_, "通用", projectTab_ == ProjectSettingsTab::General);
        drawTab(gameRenderTabRect_, "游戏/渲染",
                projectTab_ == ProjectSettingsTab::GameRender);
    }

    if (project && projectTab_ == ProjectSettingsTab::General) {
        // Editable project name ("name" in project.intro): drives the start
        // page entry and the packaged EXE / folder name.
        drawList.AddRoundedRect(nameCardRect_, S(10.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(
            nameCardRect_, S(10.0f),
            nameEditing_ ? std::max(1.5f, S(1.5f)) : S(1.0f),
            nameEditError_ ? theme_.danger
                           : (nameEditing_ ? theme_.accent : theme_.fieldBorder));
        const std::string nameCaption = nameEditError_ ? nameEditMessage_ : "项目名称";
        drawList.AddTextEllipsized(fonts_, nameCardRect_.x + S(16.0f),
                                   nameCardRect_.y + S(22.0f), nameCaption, kFaceRegular,
                                   captionPx, nameEditError_ ? theme_.danger : theme_.textDim,
                                   std::max(0.0f, nameCardRect_.w - S(32.0f)));
        const std::string nameValue =
            nameEditing_ ? nameEdit_.text
                         : (getNameDisplayValue ? getNameDisplayValue()
                                                : (getDisplayValue ? getDisplayValue()
                                                                   : std::string()));
        if (nameValue.empty()) {
            drawList.AddTextEllipsized(fonts_, nameValueRect_.x,
                                       BaselineInRect(nameValueRect_, kFaceBold, valuePx),
                                       "未命名项目", kFaceBold, valuePx, theme_.textFaint,
                                       nameValueRect_.w);
        } else {
            RawTextScope rawText;
            drawList.AddTextEllipsized(fonts_, nameValueRect_.x,
                                       BaselineInRect(nameValueRect_, kFaceBold, valuePx),
                                       nameValue, kFaceBold, valuePx, theme_.text,
                                       nameValueRect_.w);
        }
        if (nameEditing_) {
            const float caretTop = nameValueRect_.y + S(4.0f);
            const float caretHeight = nameValueRect_.h - S(8.0f);
            if (nameEdit_.HasSelection()) {
                const float selStartX =
                    nameValueRect_.x +
                    fonts_.Measure(nameEdit_.text.substr(0, nameEdit_.SelectionStart()),
                                   kFaceBold, valuePx);
                const float selEndX =
                    nameValueRect_.x +
                    fonts_.Measure(nameEdit_.text.substr(0, nameEdit_.SelectionEnd()),
                                   kFaceBold, valuePx);
                drawList.AddRect({selStartX, caretTop, std::max(1.0f, selEndX - selStartX),
                                  caretHeight},
                                 WithAlpha(theme_.accent, 90));
            } else {
                const std::string prefix = nameEdit_.text.substr(0, nameEdit_.caret);
                const float caretX =
                    nameValueRect_.x + fonts_.Measure(prefix, kFaceBold, valuePx) + S(1.0f);
                drawList.AddRect({caretX, caretTop, std::max(1.0f, S(1.5f)), caretHeight},
                                 theme_.accent);
            }
        }
    }

    if (!project || projectTab_ == ProjectSettingsTab::General) {
        drawList.AddRoundedRect(cardRect_, S(10.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(cardRect_, S(10.0f),
                                       chooserOpen_ ? std::max(1.5f, S(1.5f)) : S(1.0f),
                                       chooserOpen_ ? theme_.accent : theme_.fieldBorder);

        const std::string caption = scene ? "默认相机" : "默认场景";
        const float captionBaseline = cardRect_.y + S(22.0f);
        drawList.AddTextEllipsized(fonts_, cardRect_.x + S(16.0f), captionBaseline, caption,
                                   kFaceRegular, captionPx, theme_.textDim,
                                   std::max(0.0f, cardRect_.w - S(32.0f)));

        std::string value = getDisplayValue ? getDisplayValue() : std::string();
        const bool emptyValue = value.empty();
        if (emptyValue) {
            value = scene ? "无" : "无";
        }
        {
            RawTextScope rawText;
            drawList.AddTextEllipsized(fonts_, valueRect_.x,
                                       BaselineInRect(valueRect_, kFaceBold, valuePx), value,
                                       kFaceBold, valuePx,
                                       emptyValue ? theme_.textFaint : theme_.text,
                                       valueRect_.w);
        }
        const bool buttonHover = buttonRect_.contains(lastMouseX_, lastMouseY_);
        const bool buttonPressed = buttonHover && mouseDown_;
        const Color buttonBg = buttonPressed
                                   ? theme_.accentPressed
                                   : (buttonHover ? theme_.accentHover : theme_.accent);
        drawList.AddRoundedRect(buttonRect_, S(8.0f), buttonBg);
        const int buttonPx2 = Px(13.0f);
        const std::string buttonLabel = "选择";
        const float labelWidth = fonts_.Measure(buttonLabel, kFaceRegular, buttonPx2);
        drawList.AddText(fonts_, buttonRect_.center().x - labelWidth * 0.5f,
                         BaselineInRect(buttonRect_, kFaceRegular, buttonPx2), buttonLabel,
                         kFaceRegular, buttonPx2, theme_.accentText);
    }

    const int hintPx = Px(12.0f);
    if (scene) {
        const std::string hint = "点击“选择”，在列表中选择默认相机";
        drawList.AddTextEllipsized(fonts_, hintRect_.x,
                                   BaselineInRect(hintRect_, kFaceRegular, hintPx), hint,
                                   kFaceRegular, hintPx, theme_.textFaint, hintRect_.w);
    }

    if (project && projectTab_ == ProjectSettingsTab::General) {
        // 包含场景 card: a scrollable list with an add button in the header.
        drawList.AddRoundedRect(includeCardRect_, S(10.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(includeCardRect_, S(10.0f), S(1.0f),
                                       theme_.fieldBorder);
        const int headerPx = Px(13.0f);
        const std::string includeCaption = "包含场景";
        drawList.AddText(fonts_, includeHeaderRect_.x,
                         BaselineInRect(includeHeaderRect_, kFaceBold, headerPx),
                         includeCaption, kFaceBold, headerPx, theme_.text);

        const bool addHover = includeAddButton_.contains(lastMouseX_, lastMouseY_);
        const bool addPressed = addHover && mouseDown_;
        const Color addBg = addPressed
                                ? theme_.accentPressed
                                : (addHover ? theme_.accentHover : theme_.accent);
        drawList.AddRoundedRect(includeAddButton_, S(7.0f), addBg);
        const int addPx = Px(12.0f);
        const std::string addLabel = "添加";
        const float addIconSize = S(11.0f);
        const float addTextWidth = fonts_.Measure(addLabel, kFaceBold, addPx);
        const float addTotal = addIconSize + S(5.0f) + addTextWidth;
        const float addStartX = includeAddButton_.center().x - addTotal * 0.5f;
        icons::Plus(drawList,
                    {addStartX, includeAddButton_.center().y - addIconSize * 0.5f,
                     addIconSize, addIconSize},
                    theme_.accentText);
        drawList.AddText(fonts_, addStartX + addIconSize + S(5.0f),
                         BaselineInRect(includeAddButton_, kFaceBold, addPx), addLabel,
                         kFaceBold, addPx, theme_.accentText);

        drawList.SetScissor(includeListRect_);
        const int rowPx = Px(12.0f);
        const int hoverIncludeRow = IncludedRowAt(lastMouseX_, lastMouseY_);
        for (size_t i = 0; i < includeRows_.size(); ++i) {
            const Rect& row = includeRows_[i];
            if (row.bottom() < includeListRect_.y || row.y > includeListRect_.bottom()) {
                continue;
            }
            const bool isDefault = !includeRemovable_[i];
            if (isDefault) {
                drawList.AddRoundedRect(row, S(7.0f), WithAlpha(theme_.accent, 26));
            } else if (static_cast<int>(i) == hoverIncludeRow) {
                drawList.AddRoundedRect(row, S(7.0f), theme_.menuHover);
            }
            const float iconSize = S(15.0f);
            const Rect iconBox{row.x + S(10.0f), row.y + (row.h - iconSize) * 0.5f,
                               iconSize, iconSize};
            icons::File(drawList, iconBox, isDefault ? theme_.accent : theme_.textDim);
            const float textX = iconBox.right() + S(9.0f);
            const float rightReserve = isDefault ? S(62.0f) : S(44.0f);
            std::string shown = includePaths_[i].empty() ? "（无效场景）" : includePaths_[i];
            drawList.AddTextEllipsized(
                fonts_, textX, BaselineInRect(row, kFaceRegular, rowPx), shown,
                kFaceRegular, rowPx, theme_.text,
                std::max(0.0f, row.right() - rightReserve - textX));
            if (isDefault) {
                const float badgeWidth = S(40.0f);
                const float badgeHeight = S(22.0f);
                const Rect badge{row.right() - S(10.0f) - badgeWidth,
                                 row.y + (row.h - badgeHeight) * 0.5f, badgeWidth,
                                 badgeHeight};
                drawList.AddRoundedRect(badge, S(11.0f), WithAlpha(theme_.accent, 42));
                const int badgePx = Px(10.0f);
                const std::string badgeLabel = "默认";
                const float badgeTextWidth =
                    fonts_.Measure(badgeLabel, kFaceBold, badgePx);
                drawList.AddText(fonts_, badge.center().x - badgeTextWidth * 0.5f,
                                 BaselineInRect(badge, kFaceBold, badgePx), badgeLabel,
                                 kFaceBold, badgePx, theme_.accent);
            } else {
                const Rect& remove = includeRemoveButtons_[i];
                const bool removeHover = remove.contains(lastMouseX_, lastMouseY_) &&
                                         static_cast<int>(i) == hoverIncludeRow;
                if (removeHover) {
                    drawList.AddRoundedRect(remove, S(6.0f),
                                            WithAlpha(theme_.danger, 30));
                }
                const float trashSize = S(15.0f);
                icons::Trash(drawList,
                             {remove.center().x - trashSize * 0.5f,
                              remove.center().y - trashSize * 0.5f, trashSize, trashSize},
                             removeHover ? theme_.danger : theme_.textDim);
            }
        }
        if (includeRows_.empty()) {
            const std::string emptyText = "还没有包含场景";
            const int emptyPx = Px(12.0f);
            const float width = fonts_.Measure(emptyText, kFaceRegular, emptyPx);
            drawList.AddText(fonts_, includeListRect_.center().x - width * 0.5f,
                             BaselineInRect(includeListRect_, kFaceRegular, emptyPx),
                             emptyText, kFaceRegular, emptyPx, theme_.textFaint);
        }
        drawList.ResetScissor();

        if (includeMaxScroll_ > 0.0f && includeScrollTrack_.h > 0.0f) {
            const float trackHeight = includeScrollTrack_.h;
            const float visible = std::max(includeListRect_.h, 1.0f);
            const float total = visible + includeMaxScroll_;
            const float thumbHeight =
                std::max(S(22.0f), trackHeight * (visible / std::max(total, 1.0f)));
            const float travel = std::max(0.0f, trackHeight - thumbHeight);
            const float thumbY = includeScrollTrack_.y +
                                 travel * std::clamp(includeScroll_ /
                                                         std::max(includeMaxScroll_, 1.0f),
                                                     0.0f, 1.0f);
            drawList.AddRoundedRect(includeScrollTrack_, includeScrollTrack_.w * 0.5f,
                                    WithAlpha(theme_.divider, 150));
            drawList.AddRoundedRect({includeScrollTrack_.x, thumbY, includeScrollTrack_.w,
                                     thumbHeight},
                                    includeScrollTrack_.w * 0.5f, theme_.textDim);
        }

        const int includeHintPx = Px(11.0f);
        std::string includeHint;
        Color includeHintColor = theme_.textFaint;
        if (!sceneMessage_.empty()) {
            includeHint = sceneMessage_;
            includeHintColor = sceneMessageError_ ? theme_.danger : theme_.textDim;
        } else {
            includeHint = "默认场景始终包含，不能移除；脚本用 IE::Scene::SwitchTo(\"场景路径\") 切换";
        }
        drawList.AddTextEllipsized(
            fonts_, includeHintRect_.x,
            BaselineInRect(includeHintRect_, kFaceRegular, includeHintPx), includeHint,
            kFaceRegular, includeHintPx, includeHintColor, includeHintRect_.w);

    } else if (project) {
        // Offline render settings: 渲染 FPS ("renderFps") and 渲染结束帧
        // ("renderEndFrame" in project.intro).
        const auto drawIntegerCard = [&](const Rect& card, const Rect& valueRect,
                                         const char* caption, const std::string& shown,
                                         bool editing, bool error,
                                         const TextEditState& edit) {
            drawList.AddRoundedRect(card, S(10.0f), theme_.fieldBg);
            drawList.AddRoundedRectOutline(
                card, S(10.0f), editing ? std::max(1.5f, S(1.5f)) : S(1.0f),
                error ? theme_.danger : (editing ? theme_.accent : theme_.fieldBorder));
            drawList.AddTextEllipsized(fonts_, card.x + S(16.0f), card.y + S(22.0f), caption,
                                       kFaceRegular, captionPx, theme_.textDim,
                                       std::max(0.0f, card.w - S(32.0f)));
            {
                RawTextScope rawText;
                drawList.AddTextEllipsized(fonts_, valueRect.x,
                                           BaselineInRect(valueRect, kFaceBold, valuePx),
                                           shown, kFaceBold, valuePx, theme_.text,
                                           valueRect.w);
            }
            if (!editing) {
                return;
            }
            const float caretTop = valueRect.y + S(8.0f);
            if (edit.HasSelection()) {
                const float selStartX =
                    valueRect.x +
                    fonts_.Measure(edit.text.substr(0, edit.SelectionStart()), kFaceBold,
                                   valuePx);
                const float selEndX =
                    valueRect.x +
                    fonts_.Measure(edit.text.substr(0, edit.SelectionEnd()), kFaceBold,
                                   valuePx);
                drawList.AddRect({selStartX, caretTop, std::max(1.0f, selEndX - selStartX),
                                  valueRect.h - S(16.0f)},
                                 WithAlpha(theme_.accent, 90));
            } else {
                const std::string prefix = edit.text.substr(0, edit.caret);
                const float caretX =
                    valueRect.x + fonts_.Measure(prefix, kFaceBold, valuePx) + S(1.0f);
                drawList.AddRect({caretX, caretTop, std::max(1.0f, S(1.5f)),
                                  valueRect.h - S(16.0f)},
                                 theme_.accent);
            }
        };
        const std::string renderFpsValue =
            renderFpsEditing_ ? renderFpsEdit_.text
                              : (getRenderFpsDisplayValue ? getRenderFpsDisplayValue()
                                                          : std::string());
        const std::string renderEndFrameValue =
            renderEndFrameEditing_
                ? renderEndFrameEdit_.text
                : (getRenderEndFrameDisplayValue ? getRenderEndFrameDisplayValue()
                                                 : std::string());
        drawIntegerCard(renderFpsCardRect_, renderFpsValueRect_, "渲染 FPS", renderFpsValue,
                        renderFpsEditing_, renderFpsEditError_, renderFpsEdit_);
        drawIntegerCard(renderEndFrameCardRect_, renderEndFrameValueRect_, "渲染结束帧",
                        renderEndFrameValue, renderEndFrameEditing_,
                        renderEndFrameEditError_, renderEndFrameEdit_);

        // FixedUpdate interval ("fixedTimestep" in project.intro).
        drawList.AddRoundedRect(fixedCardRect_, S(10.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(fixedCardRect_, S(10.0f),
                                       fixedEditing_ ? std::max(1.5f, S(1.5f)) : S(1.0f),
                                       fixedEditError_
                                           ? theme_.danger
                                           : (fixedEditing_ ? theme_.accent : theme_.fieldBorder));
        const std::string fixedCaption = "FixedUpdate 间隔（秒）";
        drawList.AddTextEllipsized(fonts_, fixedCardRect_.x + S(16.0f),
                                   fixedCardRect_.y + S(22.0f), fixedCaption, kFaceRegular,
                                   captionPx, theme_.textDim,
                                   std::max(0.0f, fixedCardRect_.w - S(32.0f)));
        const std::string fixedValue =
            fixedEditing_ ? fixedEdit_.text
                          : (getFixedDisplayValue ? getFixedDisplayValue() : std::string());
        {
            RawTextScope rawText;
            drawList.AddTextEllipsized(fonts_, fixedValueRect_.x,
                                       BaselineInRect(fixedValueRect_, kFaceBold, valuePx),
                                       fixedValue, kFaceBold, valuePx, theme_.text,
                                       fixedValueRect_.w);
        }
        if (fixedEditing_) {
            const float caretTop = fixedValueRect_.y + S(8.0f);
            if (fixedEdit_.HasSelection()) {
                const float selStartX =
                    fixedValueRect_.x +
                    fonts_.Measure(fixedEdit_.text.substr(0, fixedEdit_.SelectionStart()),
                                   kFaceBold, valuePx);
                const float selEndX =
                    fixedValueRect_.x +
                    fonts_.Measure(fixedEdit_.text.substr(0, fixedEdit_.SelectionEnd()),
                                   kFaceBold, valuePx);
                drawList.AddRect({selStartX, caretTop, std::max(1.0f, selEndX - selStartX),
                                  fixedValueRect_.h - S(16.0f)},
                                 WithAlpha(theme_.accent, 90));
            } else {
                const std::string prefix = fixedEdit_.text.substr(0, fixedEdit_.caret);
                const float caretX =
                    fixedValueRect_.x + fonts_.Measure(prefix, kFaceBold, valuePx) + S(1.0f);
                drawList.AddRect({caretX, caretTop, std::max(1.0f, S(1.5f)),
                                  fixedValueRect_.h - S(16.0f)},
                                 theme_.accent);
            }
        }
        std::string hintText;
        Color hintColor = theme_.textFaint;
        if (renderFpsEditError_) {
            hintText = "请输入 1 ~ 240 之间的整数";
            hintColor = theme_.danger;
        } else if (renderEndFrameEditError_) {
            hintText = "请输入 1 ~ 100000 之间的整数";
            hintColor = theme_.danger;
        } else if (renderFpsEditing_) {
            hintText = "渲染 FPS 默认 30；输入 1 ~ 240 的整数，回车保存，Esc 取消";
        } else if (renderEndFrameEditing_) {
            hintText = "渲染结束帧默认 300；输入 1 ~ 100000 的整数，回车保存，Esc 取消";
        } else if (fixedEditError_) {
            hintText = "请输入 0.001 ~ 10 之间的秒数";
            hintColor = theme_.danger;
        } else {
            hintText = "默认 0.02 秒；点击数值后输入，回车保存，Esc 取消";
        }
        drawList.AddTextEllipsized(fonts_, hintRect_.x,
                                   BaselineInRect(hintRect_, kFaceRegular, hintPx),
                                   hintText, kFaceRegular, hintPx, hintColor,
                                   hintRect_.w);
    }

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
