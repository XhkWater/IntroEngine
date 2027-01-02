#include "editor/editor_window.h"

#include "ui/dialogs/file_picker_window.h"
#include "editor/floating_panel_window.h"

#include "ui/dialogs/add_window.h"
#include "render/draw.h"
#include "editor/editor_layout.h"
#include "ui/pages/editor_page.h"
#include "core/log.h"
#include "project/project_scene_list.h"
#include "plugin/plugin_manager.h"
#include "material/material_gpu.h"
#include "ui/dialogs/package_window.h"
#include "core/platform.h"
#include "ui/dialogs/settings_window.h"
#include "ui/dialogs/value_settings_window.h"
#include "render/vk_context.h"
#include "render/vk_renderer.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include <imm.h>
#include <shellapi.h>

namespace intro {
namespace {

bool IsVirtualKeyDown(int virtualKey) {
    return (GetKeyState(virtualKey) & 0x8000) != 0 ||
           (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

// GLFW key codes for the keys the editor shortcuts and numeric transform
// input use. Letter and digit virtual-key codes equal their GLFW values.
int GlfwKeyFromVirtualKey(UINT vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        return static_cast<int>(vk);
    }
    switch (vk) {
    case VK_SPACE: return GLFW_KEY_SPACE;
    case VK_OEM_COMMA: return GLFW_KEY_COMMA;
    case VK_OEM_MINUS: return GLFW_KEY_MINUS;
    case VK_OEM_PERIOD: return GLFW_KEY_PERIOD;
    case VK_OEM_2: return GLFW_KEY_SLASH;
    case VK_OEM_1: return GLFW_KEY_SEMICOLON;
    case VK_OEM_PLUS: return GLFW_KEY_EQUAL;
    case VK_OEM_4: return GLFW_KEY_LEFT_BRACKET;
    case VK_OEM_5: return GLFW_KEY_BACKSLASH;
    case VK_OEM_6: return GLFW_KEY_RIGHT_BRACKET;
    case VK_OEM_3: return GLFW_KEY_GRAVE_ACCENT;
    case VK_OEM_7: return GLFW_KEY_APOSTROPHE;
    case VK_ESCAPE: return GLFW_KEY_ESCAPE;
    case VK_RETURN: return GLFW_KEY_ENTER;
    case VK_TAB: return GLFW_KEY_TAB;
    case VK_BACK: return GLFW_KEY_BACKSPACE;
    case VK_INSERT: return GLFW_KEY_INSERT;
    case VK_DELETE: return GLFW_KEY_DELETE;
    case VK_RIGHT: return GLFW_KEY_RIGHT;
    case VK_LEFT: return GLFW_KEY_LEFT;
    case VK_DOWN: return GLFW_KEY_DOWN;
    case VK_UP: return GLFW_KEY_UP;
    case VK_PRIOR: return GLFW_KEY_PAGE_UP;
    case VK_NEXT: return GLFW_KEY_PAGE_DOWN;
    case VK_HOME: return GLFW_KEY_HOME;
    case VK_END: return GLFW_KEY_END;
    default:
        return 0;
    }
}

EditorWindow* g_keyboardHookOwner = nullptr;

} // namespace

LRESULT CALLBACK EditorWindow::LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam != 0 && g_keyboardHookOwner) {
        EditorWindow* owner = g_keyboardHookOwner;
        const bool isKeyDown = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
        if (isKeyDown && owner->window_ && GetForegroundWindow() == owner->hwnd_) {
            const KBDLLHOOKSTRUCT* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
            const DWORD vk = info->vkCode;
            // Global hotkeys from other applications (NVIDIA Overlay owns
            // Ctrl+Alt+M for its microphone toggle) swallow the chord before
            // the focused editor ever receives WM_SYSKEYDOWN. A low-level
            // keyboard hook runs ahead of those registrations, so record the
            // chord for our own frame input and consume it while the editor
            // is focused.
            if ((vk == 'N' || vk == 'M') && IsVirtualKeyDown(VK_CONTROL) &&
                IsVirtualKeyDown(VK_MENU)) {
                const int key = vk == 'N' ? GLFW_KEY_N : GLFW_KEY_M;
                if (std::find(owner->pendingKeys_.begin(), owner->pendingKeys_.end(), key) ==
                    owner->pendingKeys_.end()) {
                    owner->pendingKeys_.push_back(key);
                }
                owner->pendingCtrl_ = true;
                owner->pendingAlt_ = true;
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

EditorWindow::EditorWindow() = default;

HBRUSH EditorWindow::MakeBackgroundBrush(bool dark) {
    return CreateSolidBrush(dark ? RGB(20, 20, 24) : RGB(244, 245, 248));
}

bool EditorWindow::Create(const std::string& projectName, bool darkTheme, bool showWindow,
                          bool enableValidation, const std::filesystem::path& projectRoot,
                          ThemeMode themeMode) {
    if (window_) {
        return true;
    }
    dark_ = darkTheme;
    themeMode_ = themeMode;
    themeSelection_ = ThemeModeStorageName(themeMode);
    validationEnabled_ = enableValidation;
    theme_ = MakeTheme(dark_);
    projectRoot_ = projectRoot;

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

    int width = std::min(static_cast<int>(std::lround(1280.0f * monitorScale)),
                         std::max(400, workWidth - 80));
    int height = std::min(static_cast<int>(std::lround(800.0f * monitorScale)),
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

    glfwSetWindowSizeLimits(window_, std::min(static_cast<int>(800 * monitorScale), width),
                            std::min(static_cast<int>(520 * monitorScale), height),
                            GLFW_DONT_CARE, GLFW_DONT_CARE);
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
        DragAcceptFiles(hwnd_, TRUE);
    }
    if (hwnd_ && !keyboardHook_ && !g_keyboardHookOwner) {
        g_keyboardHookOwner = this;
        keyboardHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, &EditorWindow::LowLevelKeyboardProc,
                                          GetModuleHandleW(nullptr), 0);
        if (!keyboardHook_) {
            g_keyboardHookOwner = nullptr;
            LogWarn("Could not install the low-level keyboard hook");
        }
    }
    platform::ApplyWindowTheme(hwnd_, dark_);

    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, &EditorWindow::KeyCallback);
    glfwSetCharCallback(window_, &EditorWindow::CharCallback);
    glfwSetMouseButtonCallback(window_, &EditorWindow::MouseButtonCallback);
    glfwSetScrollCallback(window_, &EditorWindow::ScrollCallback);
    glfwSetWindowContentScaleCallback(window_, &EditorWindow::ContentScaleCallback);

    float scaleSampleX = 1.0f;
    float scaleSampleY = 1.0f;
    glfwGetWindowContentScale(window_, &scaleSampleX, &scaleSampleY);
    scale_ = std::max(1.0f, std::max(scaleSampleX, scaleSampleY));

    if (!fonts_.Load()) {
        LogError("Could not load the editor UI font");
        Destroy();
        return false;
    }

    vulkan_ = std::make_unique<VulkanContext>();
    if (!vulkan_->Initialize(window_, validationEnabled_)) {
        LogError("Editor Vulkan initialization failed");
        Destroy();
        return false;
    }
    renderer_ = std::make_unique<UiRenderer>(*vulkan_);
    if (!renderer_->InitializeWindow(window_)) {
        LogError("Editor UI renderer initialization failed");
        Destroy();
        return false;
    }

    int framebufferWidth = 1;
    int framebufferHeight = 1;
    glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        LogError("Editor window has no drawable area");
        Destroy();
        return false;
    }

    drawList_ = std::make_unique<DrawList>();
    page_ = std::make_unique<EditorPage>(fonts_,
                                         platform::AppDataDir() / L"shortcuts.json");
    page_->SetTheme(theme_);
    page_->SetViewport(static_cast<float>(framebufferWidth),
                       static_cast<float>(framebufferHeight), scale_);
    page_->SetProjectRoot(projectRoot);
    page_->Workspace().onBrowseSceneFile =
        [this](int panelId, const std::filesystem::path& initial) {
            OpenScenePicker(panelId, initial);
        };
    page_->Workspace().onPickSceneReference =
        [this](int panelId, bool link, const std::filesystem::path& initial) {
            OpenSceneReferencePicker(panelId, link, initial);
        };
    page_->Workspace().onBrowseMaterialFile =
        [this](int panelId, const std::filesystem::path& initial) {
            OpenMaterialPicker(panelId, initial);
        };
    page_->Workspace().onBrowseSceneMaterialFile =
        [this](int panelId, int objectId, int rendererIndex,
               const std::filesystem::path& initial) {
            OpenSceneMaterialPicker(panelId, objectId, rendererIndex, initial);
        };
    page_->Workspace().onBrowseSceneUiFile =
        [this](int panelId, int objectId, bool font, const std::filesystem::path& initial) {
            OpenSceneUiFilePicker(panelId, objectId, font, initial);
        };
    page_->Workspace().onBrowseImageFile =
        [this](int panelId, int nodeId, const std::string& currentStoredPath) {
            OpenImagePicker(panelId, nodeId, currentStoredPath);
        };
    page_->Workspace().onOpenSceneSettings = [this](int panelId) {
        OpenSceneSettings(panelId);
    };
    page_->Workspace().onFloatPanelRequested =
        [this](int panelId, int containerId, float offsetX, float offsetY, float width,
               float height, bool dragging) {
            pendingFloatRequests_.push_back(
                {panelId, containerId, offsetX, offsetY, width, height, dragging});
        };
    page_->Workspace().onCursorOverOtherWindow = [this](int excludeContainer) -> int {
        POINT cursor{};
        if (!GetCursorPos(&cursor)) {
            return -1;
        }
        HWND hit = WindowFromPoint(cursor);
        if (!hit) {
            return -1;
        }
        HWND root = GetAncestor(hit, GA_ROOT);
        if (!root) {
            root = hit;
        }
        if (hwnd_ && root == hwnd_) {
            return excludeContainer == 0 ? -1 : 0;
        }
        for (auto it = floatingWindows_.rbegin(); it != floatingWindows_.rend(); ++it) {
            if (!*it || !(*it)->Exists()) {
                continue;
            }
            HWND fh = glfwGetWin32Window((*it)->Window());
            if (fh && root == fh) {
                const int cid = (*it)->ContainerId();
                return cid == excludeContainer ? -1 : cid;
            }
        }
        return -1;
    };
    page_->PreloadFonts();
    RestoreLayoutFromStore();
    page_->onOpenSettings = [this]() { settingsRequested_ = true; };
    page_->onOpenAdd = [this]() { addRequested_ = true; };
    page_->onOpenPackage = [this]() { packageRequested_ = true; };
    page_->onOpenProjectSettings = [this]() { projectSettingsRequested_ = true; };

    Plugins().BindEditor(
        &page_->Workspace(),
        [this](const std::string& mode) { ApplyThemeSelection(mode); },
        hwnd_);
    lastPluginTickTime_ = 0.0;
    {
        std::string storedSelection;
        if (LoadThemeSelection(ThemePreferencePath(), storedSelection) &&
            storedSelection != themeSelection_ &&
            storedSelection != "system" && storedSelection != "light" &&
            storedSelection != "dark") {
            ApplyThemeSelection(storedSelection);
        }
    }

    handCursor_ = glfwCreateStandardCursor(GLFW_POINTING_HAND_CURSOR);
    ibeamCursor_ = glfwCreateStandardCursor(GLFW_IBEAM_CURSOR);
    resizeCursor_ = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
    resizeVerticalCursor_ = glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR);

    bool firstFrameRendered = false;
    for (int attempt = 0; attempt < 3 && !firstFrameRendered; ++attempt) {
        firstFrameRendered = RenderFrame();
        if (!firstFrameRendered) {
            glfwPollEvents();
        }
    }
    if (!firstFrameRendered) {
        LogError("Could not render the first editor frame");
        Destroy();
        return false;
    }

    if (showWindow) {
        glfwShowWindow(window_);
        glfwFocusWindow(window_);
    }
    LogInfo("Editor created for project '%s'", projectName.c_str());
    return true;
}

void EditorWindow::Destroy() {
    if (page_) {
        // Closing the project window always remembers the scene views, even
        // on shutdown paths that do not pass through the exit prompt.
        page_->Workspace().PersistSceneEditorCamerasOnExit();
    }
    Plugins().UnbindEditor();
    SaveLayoutToStore();
    if (g_keyboardHookOwner == this) {
        if (keyboardHook_) {
            UnhookWindowsHookEx(keyboardHook_);
            keyboardHook_ = nullptr;
        }
        g_keyboardHookOwner = nullptr;
    }
    for (auto& floating : floatingWindows_) {
        floating->Destroy();
    }
    floatingWindows_.clear();
    pendingFloatRequests_.clear();
    scenePickerWindow_.reset();
    sceneSettingsWindow_.reset();
    projectSettingsWindow_.reset();
    projectScenePickerWindow_.reset();
    materialPickerWindow_.reset();
    sceneMaterialPickerWindow_.reset();
    imagePickerWindow_.reset();
    packageWindow_.reset();
    addWindow_.reset();
    settingsWindow_.reset();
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
        if (resizeCursor_) {
            glfwDestroyCursor(resizeCursor_);
            resizeCursor_ = nullptr;
        }
        if (resizeVerticalCursor_) {
            glfwDestroyCursor(resizeVerticalCursor_);
            resizeVerticalCursor_ = nullptr;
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
    flyCursorCaptured_ = false;
    flyRawMouseMotion_ = false;
    flyPointerTracking_ = false;
}

void EditorWindow::RestoreLayoutFromStore() {
    if (!page_ || projectRoot_.empty()) {
        return;
    }
    const std::filesystem::path file = platform::AppDataDir() / L"editor_layout.json";
    std::string layoutJson;
    if (!intro::LoadProjectLayout(file, projectRoot_, layoutJson)) {
        return;
    }
    if (!page_->Workspace().RestoreLayout(layoutJson)) {
        LogWarn("Ignored invalid saved editor layout for '%s'",
                platform::PathToUtf8(projectRoot_).c_str());
    }
}

void EditorWindow::SaveLayoutToStore() {
    if (!page_ || projectRoot_.empty()) {
        return;
    }
    const std::filesystem::path file = platform::AppDataDir() / L"editor_layout.json";
    intro::SaveProjectLayout(file, projectRoot_, page_->Workspace().SerializeLayout());
}

void EditorWindow::ApplyTheme(bool darkTheme) {
    Theme nextTheme = MakeTheme(darkTheme);
    if (themeSelection_ != "system" && themeSelection_ != "light" &&
        themeSelection_ != "dark") {
        Theme pluginTheme;
        if (Plugins().BuildPluginTheme(themeSelection_, &pluginTheme)) {
            nextTheme = pluginTheme;
        }
    }
    dark_ = nextTheme.dark;
    theme_ = nextTheme;
    if (page_) {
        page_->SetTheme(theme_);
    }
    for (auto& floating : floatingWindows_) {
        floating->ApplyTheme(theme_);
    }
    if (settingsWindow_) {
        settingsWindow_->ApplyTheme(dark_);
    }
    if (addWindow_) {
        addWindow_->ApplyTheme(dark_);
    }
    if (packageWindow_) {
        packageWindow_->ApplyTheme(dark_);
    }
    if (sceneSettingsWindow_) {
        sceneSettingsWindow_->ApplyTheme(dark_);
    }
    if (projectSettingsWindow_) {
        projectSettingsWindow_->ApplyTheme(dark_);
    }
    if (projectScenePickerWindow_) {
        projectScenePickerWindow_->ApplyTheme(dark_);
    }
    if (scenePickerWindow_) {
        scenePickerWindow_->ApplyTheme(dark_);
    }
    if (materialPickerWindow_) {
        materialPickerWindow_->ApplyTheme(dark_);
    }
    if (sceneMaterialPickerWindow_) {
        sceneMaterialPickerWindow_->ApplyTheme(dark_);
    }
    if (imagePickerWindow_) {
        imagePickerWindow_->ApplyTheme(dark_);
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

bool EditorWindow::ShouldClose() {
    if (!window_ || !glfwWindowShouldClose(window_)) {
        return false;
    }
    // Intercept the native close request so unsaved scenes can be confirmed
    // with the same self-drawn prompt used for panel closes.
    glfwSetWindowShouldClose(window_, GLFW_FALSE);
    if (exitApproved_ || (page_ && page_->Workspace().ExitApproved())) {
        return true;
    }
    return RequestExit();
}

bool EditorWindow::RequestExit() {
    if (!page_) {
        return true;
    }
    if (exitApproved_ || page_->Workspace().ExitApproved()) {
        exitApproved_ = true;
        return true;
    }
    if (page_->Workspace().RequestEditorExit()) {
        exitApproved_ = true;
        return true;
    }
    // Bring the prompt into view when exit was requested from the tray while
    // the editor was hidden or minimized.
    if (window_) {
        if (glfwGetWindowAttrib(window_, GLFW_ICONIFIED) == GLFW_TRUE) {
            glfwRestoreWindow(window_);
        }
        glfwShowWindow(window_);
        glfwFocusWindow(window_);
    }
    return false;
}

bool EditorWindow::IsIconified() const {
    return window_ && glfwGetWindowAttrib(window_, GLFW_ICONIFIED) == GLFW_TRUE;
}

UiInput EditorWindow::BuildInput(int framebufferWidth, int framebufferHeight, int windowWidth,
                                 int windowHeight) {
    UiInput input;
    double mouseX = 0.0;
    double mouseY = 0.0;
    if (window_) {
        glfwGetCursorPos(window_, &mouseX, &mouseY);
    }
    const float pixelScaleX =
        (windowWidth > 0 && windowHeight > 0)
            ? static_cast<float>(framebufferWidth) / static_cast<float>(windowWidth)
            : 1.0f;
    const float pixelScaleY =
        (windowWidth > 0 && windowHeight > 0)
            ? static_cast<float>(framebufferHeight) / static_cast<float>(windowHeight)
            : 1.0f;
    if (window_ && flyCursorCaptured_ && flyPointerTracking_) {
        input.pointerDeltaX = static_cast<float>(mouseX - flyPointerPrevX_) * pixelScaleX;
        input.pointerDeltaY = static_cast<float>(mouseY - flyPointerPrevY_) * pixelScaleY;
    }
    flyPointerPrevX_ = mouseX;
    flyPointerPrevY_ = mouseY;
    if (windowWidth > 0 && windowHeight > 0) {
        input.mouseX =
            static_cast<float>(mouseX) * pixelScaleX;
        input.mouseY =
            static_cast<float>(mouseY) * pixelScaleY;
    }
    input.mouseDown = mouseDown_;
    input.mousePressed = mousePressed_;
    input.mouseReleased = mouseReleased_;
    input.mousePressedRight = mousePressedRight_;
    input.mouseReleasedRight = mouseReleasedRight_;
    input.mouseDownRight = mouseDownRight_;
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
        // Modifier polling through GLFW can lag a frame behind the key event
        // (or miss Alt on AltGr-like chords); fold in the raw queue state and
        // the physical key state captured with the key message.
        input.ctrl = input.ctrl || pendingCtrl_ || IsVirtualKeyDown(VK_CONTROL);
        input.shift = input.shift || pendingShift_ || IsVirtualKeyDown(VK_SHIFT);
        input.alt = input.alt || pendingAlt_ || IsVirtualKeyDown(VK_MENU);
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

void EditorWindow::ResetInputEdges() {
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

void EditorWindow::ApplyCursor(CursorType cursor) {
    if (!window_) {
        return;
    }
    if (cursor == currentCursor_ && currentCursor_ != CursorType::Arrow) {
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

void EditorWindow::SyncFlyPointerCapture() {
    if (!window_ || !page_) {
        return;
    }
    const bool wantCapture = page_->Workspace().SceneFlyActive();
    if (wantCapture == flyCursorCaptured_) {
        return;
    }
    if (wantCapture) {
        // Start from the current pointer position: GLFW keeps the virtual
        // cursor at this position while it hides and centers the real one, so
        // the first captured frame reports only real motion after the chord.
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

bool EditorWindow::RenderFrame() {
    if (!window_) {
        return false;
    }
    if (addWindow_ && addWindow_->ShouldClose()) {
        addWindow_.reset();
    }
    if (packageWindow_ && packageWindow_->ShouldClose()) {
        packageWindow_.reset();
    }
    if (settingsWindow_ && settingsWindow_->ShouldClose()) {
        settingsWindow_.reset();
    }
    if (scenePickerWindow_ && scenePickerWindow_->ShouldClose()) {
        scenePickerWindow_.reset();
    }
    if (sceneSettingsWindow_ && sceneSettingsWindow_->ShouldClose()) {
        sceneSettingsWindow_.reset();
        sceneSettingsPanelId_ = -1;
    }
    if (projectSettingsWindow_ && projectSettingsWindow_->ShouldClose()) {
        projectSettingsWindow_.reset();
    }
    if (projectScenePickerWindow_ && projectScenePickerWindow_->ShouldClose()) {
        projectScenePickerWindow_.reset();
    }
    if (materialPickerWindow_ && materialPickerWindow_->ShouldClose()) {
        materialPickerWindow_.reset();
    }
    if (sceneMaterialPickerWindow_ && sceneMaterialPickerWindow_->ShouldClose()) {
        sceneMaterialPickerWindow_.reset();
    }
    if (imagePickerWindow_ && imagePickerWindow_->ShouldClose()) {
        imagePickerWindow_.reset();
    }
    if (sceneUiFilePickerWindow_ && sceneUiFilePickerWindow_->ShouldClose()) {
        sceneUiFilePickerWindow_.reset();
    }

    bool editorRendered = true;
    const bool iconified =
        glfwGetWindowAttrib(window_, GLFW_ICONIFIED) == GLFW_TRUE;
    const bool focused =
        glfwGetWindowAttrib(window_, GLFW_FOCUSED) == GLFW_TRUE;
    if (focused != windowFocused_) {
        windowFocused_ = focused;
        if (page_) {
            page_->Workspace().NotifyEditorWindowFocus(focused);
        }
    }
    // Losing focus must never leave the pointer captured or the camera flying
    // on stale key state; cancel the navigation and put the view back.
    if (flyCursorCaptured_ && (!focused || iconified)) {
        if (page_) {
            page_->Workspace().CancelSceneFlyNavigation();
        }
        SyncFlyPointerCapture();
    }
    if ((!focused || iconified) && page_) {
        page_->Workspace().CancelScenePointerWrap();
    }
    if (!iconified && page_ && renderer_ && drawList_) {
        int framebufferWidth = 0;
        int framebufferHeight = 0;
        int windowWidth = 0;
        int windowHeight = 0;
        glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);
        glfwGetWindowSize(window_, &windowWidth, &windowHeight);
        if (framebufferWidth > 0 && framebufferHeight > 0) {
            float scaleX = 1.0f;
            float scaleY = 1.0f;
            glfwGetWindowContentScale(window_, &scaleX, &scaleY);
            scale_ = std::max(1.0f, std::max(scaleX, scaleY));

            page_->Workspace().SetTargetContainer(0);
            page_->SetViewport(static_cast<float>(framebufferWidth),
                               static_cast<float>(framebufferHeight), scale_);
            page_->SetTheme(theme_);
            if (!pendingDropFiles_.empty() && windowWidth > 0 && windowHeight > 0) {
                const float dropScaleX =
                    static_cast<float>(framebufferWidth) / static_cast<float>(windowWidth);
                const float dropScaleY =
                    static_cast<float>(framebufferHeight) / static_cast<float>(windowHeight);
                const float dropX = static_cast<float>(pendingDropX_) * dropScaleX;
                const float dropY = static_cast<float>(pendingDropY_) * dropScaleY;
                if (!page_->Workspace().DropExternalFilesAt(dropX, dropY, pendingDropFiles_)) {
                    for (const std::filesystem::path& file : pendingDropFiles_) {
                        if (page_->Workspace().DropSceneFileAt(dropX, dropY, file) ||
                            page_->Workspace().DropMaterialFileAt(dropX, dropY, file)) {
                            break;
                        }
                    }
                }
                pendingDropFiles_.clear();
            }
            const UiInput input =
                BuildInput(framebufferWidth, framebufferHeight, windowWidth, windowHeight);
            const CursorType cursor = page_->Update(input);
            {
                const double nowTime = input.time;
                float dt = lastPluginTickTime_ > 0.0
                               ? static_cast<float>(nowTime - lastPluginTickTime_)
                               : 0.0f;
                dt = std::clamp(dt, 0.0f, 0.1f);
                lastPluginTickTime_ = nowTime;
                pluginFrameTime_ = nowTime;
                pluginFrameDt_ = dt;
                Plugins().Tick(nowTime, dt);
            }
            if (sceneSettingsWindow_ && sceneSettingsPanelId_ > 0 &&
                page_->Workspace().ScenePath(sceneSettingsPanelId_).empty()) {
                sceneSettingsWindow_.reset();
                sceneSettingsPanelId_ = -1;
            }
            ResetInputEdges();
            float wrapX = 0.0f;
            float wrapY = 0.0f;
            if (!flyCursorCaptured_ && windowWidth > 0 && windowHeight > 0 &&
                page_->Workspace().ConsumeSceneCursorWarp(&wrapX, &wrapY)) {
                const float pixelScaleX =
                    static_cast<float>(framebufferWidth) / static_cast<float>(windowWidth);
                const float pixelScaleY =
                    static_cast<float>(framebufferHeight) / static_cast<float>(windowHeight);
                if (pixelScaleX > 0.0f && pixelScaleY > 0.0f) {
                    glfwSetCursorPos(window_, static_cast<double>(wrapX / pixelScaleX),
                                     static_cast<double>(wrapY / pixelScaleY));
                }
            }
            ApplyCursor(cursor);
            SyncFlyPointerCapture();
            if (page_->Workspace().ExitApproved()) {
                // Resolved by 保存 or 不保存 in the exit prompt; the next
                // ShouldClose() call consumes this kept close request.
                glfwSetWindowShouldClose(window_, GLFW_TRUE);
            }

            drawList_->Clear();
            page_->Draw(*drawList_);
            const auto renderPluginPanels = [this](const UiRenderer::FrameRecordContext& record) {
                if (!vulkan_) return;
                PluginVulkanFrameContext context;
                context.instance = reinterpret_cast<uint64_t>(vulkan_->instance);
                context.physicalDevice = reinterpret_cast<uint64_t>(vulkan_->physicalDevice);
                context.device = reinterpret_cast<uint64_t>(vulkan_->device);
                context.graphicsQueue = reinterpret_cast<uint64_t>(vulkan_->graphicsQueue);
                context.graphicsFamily = vulkan_->graphicsFamily;
                context.commandBuffer = reinterpret_cast<uint64_t>(record.commandBuffer);
                context.renderPass = reinterpret_cast<uint64_t>(record.renderPass);
                context.framebuffer = reinterpret_cast<uint64_t>(record.framebuffer);
                context.framebufferWidth = record.extent.width;
                context.framebufferHeight = record.extent.height;
                context.format = static_cast<uint32_t>(record.format);
                context.sampleCount = static_cast<uint32_t>(record.samples);
                context.frameIndex = record.frameIndex;
                context.scale = scale_;
                context.time = static_cast<float>(pluginFrameTime_);
                context.dt = pluginFrameDt_;
                context.dark = theme_.dark;
                Plugins().RenderPluginPanels(context);
            };
            editorRendered = renderer_->RenderWindow(*drawList_, fonts_, theme_.editorBg,
                                                     VK_NULL_HANDLE, {}, renderPluginPanels);
        }
    }

    if (settingsRequested_) {
        settingsRequested_ = false;
        OpenSettings();
    }
    if (addRequested_) {
        addRequested_ = false;
        OpenAdd();
    }
    if (packageRequested_) {
        packageRequested_ = false;
        OpenPackage();
    }
    if (projectSettingsRequested_) {
        projectSettingsRequested_ = false;
        OpenProjectSettings();
    }
    if (sceneSettingsWindow_ && sceneSettingsWindow_->Exists()) {
        if (!sceneSettingsWindow_->RenderFrame()) {
            LogWarn("Skipped a scene settings frame while the swapchain was being updated");
        }
    }
    if (projectSettingsWindow_ && projectSettingsWindow_->Exists()) {
        if (!projectSettingsWindow_->RenderFrame()) {
            LogWarn("Skipped a project settings frame while the swapchain was being updated");
        }
    }
    if (projectScenePickerWindow_ && projectScenePickerWindow_->Exists()) {
        if (!projectScenePickerWindow_->RenderFrame()) {
            LogWarn("Skipped a project scene picker frame while the swapchain was being updated");
        }
    }
    if (addWindow_ && addWindow_->Exists()) {
        if (!addWindow_->RenderFrame()) {
            LogWarn("Skipped an add window frame while the swapchain was being updated");
        }
    }
    if (packageWindow_ && packageWindow_->Exists()) {
        if (!packageWindow_->RenderFrame()) {
            LogWarn("Skipped a package window frame while the swapchain was being updated");
        }
    }
    if (settingsWindow_ && settingsWindow_->Exists()) {
        if (!settingsWindow_->RenderFrame()) {
            LogWarn("Skipped a settings frame while the swapchain was being updated");
        }
    }
    if (scenePickerWindow_ && scenePickerWindow_->Exists()) {
        if (!scenePickerWindow_->RenderFrame()) {
            LogWarn("Skipped a file picker frame while the swapchain was being updated");
        }
    }
    if (materialPickerWindow_ && materialPickerWindow_->Exists()) {
        if (!materialPickerWindow_->RenderFrame()) {
            LogWarn("Skipped a material picker frame while the swapchain was being updated");
        }
    }
    if (sceneMaterialPickerWindow_ && sceneMaterialPickerWindow_->Exists()) {
        if (!sceneMaterialPickerWindow_->RenderFrame()) {
            LogWarn("Skipped a scene material picker frame while the swapchain was being updated");
        }
    }
    if (imagePickerWindow_ && imagePickerWindow_->Exists()) {
        if (!imagePickerWindow_->RenderFrame()) {
            LogWarn("Skipped an image picker frame while the swapchain was being updated");
        }
    }
    if (sceneUiFilePickerWindow_ && sceneUiFilePickerWindow_->Exists()) {
        if (!sceneUiFilePickerWindow_->RenderFrame()) {
            LogWarn("Skipped a UI file picker frame while the swapchain was being updated");
        }
    }
    ProcessFloatingRequests();
    RenderFloatingWindows();
    return editorRendered;
}

int EditorWindow::FindDockTargetContainer(int excludeContainer, float screenX,
                                          float screenY, float* outLocalX,
                                          float* outLocalY) {
    const POINT cursor{static_cast<LONG>(std::lround(screenX)),
                       static_cast<LONG>(std::lround(screenY))};
    const auto tryWindow = [&](GLFWwindow* w, int containerId, bool isMain) -> bool {
        if (!w || containerId == excludeContainer) {
            return false;
        }
        HWND h = glfwGetWin32Window(w);
        if (!h) {
            return false;
        }
        RECT wr{};
        if (!GetWindowRect(h, &wr)) {
            return false;
        }
        if (cursor.x < wr.left || cursor.x >= wr.right || cursor.y < wr.top ||
            cursor.y >= wr.bottom) {
            return false;
        }
        RECT client{};
        if (!GetClientRect(h, &client)) {
            return false;
        }
        POINT origin{0, 0};
        ClientToScreen(h, &origin);
        int winW = 0;
        int winH = 0;
        int fbW = 0;
        int fbH = 0;
        glfwGetWindowSize(w, &winW, &winH);
        glfwGetFramebufferSize(w, &fbW, &fbH);
        if (winW <= 0 || winH <= 0 || fbW <= 0 || fbH <= 0) {
            return false;
        }
        float lx = static_cast<float>(cursor.x - origin.x) *
                   static_cast<float>(fbW) / static_cast<float>(winW);
        float ly = static_cast<float>(cursor.y - origin.y) *
                   static_cast<float>(fbH) / static_cast<float>(winH);
        lx = std::clamp(lx, 1.0f, std::max(1.0f, static_cast<float>(fbW) - 1.0f));
        ly = std::clamp(ly, 1.0f, std::max(1.0f, static_cast<float>(fbH) - 1.0f));
        if (isMain) {
            const float top = (kEditorMenuBarHeight + 1.0f) * scale_;
            ly = std::clamp(ly, top, std::max(top + 1.0f, static_cast<float>(fbH) - 1.0f));
        }
        if (outLocalX) {
            *outLocalX = lx;
        }
        if (outLocalY) {
            *outLocalY = ly;
        }
        return true;
    };
    for (auto it = floatingWindows_.rbegin(); it != floatingWindows_.rend(); ++it) {
        if (*it && (*it)->Exists() &&
            tryWindow((*it)->Window(), (*it)->ContainerId(), false)) {
            return (*it)->ContainerId();
        }
    }
    if (tryWindow(window_, 0, true)) {
        return 0;
    }
    return -1;
}

void EditorWindow::ProcessFloatingRequests() {
    if (!page_ || pendingFloatRequests_.empty()) {
        pendingFloatRequests_.clear();
        return;
    }
    std::vector<PendingFloatRequest> requests;
    requests.swap(pendingFloatRequests_);
    EditorWorkspace& workspace = page_->Workspace();
    for (const PendingFloatRequest& request : requests) {
        if (request.containerId < 0 || !workspace.ContainerExists(request.containerId) ||
            !workspace.HasPanel(request.panelId)) {
            continue;
        }
        bool alreadyHosted = false;
        for (const auto& floating : floatingWindows_) {
            if (floating && floating->ContainerId() == request.containerId) {
                alreadyHosted = true;
                break;
            }
        }
        if (alreadyHosted) {
            continue;
        }
        POINT cursor{};
        GetCursorPos(&cursor);
        const float grabX = request.offsetX / std::max(0.5f, scale_);
        const float grabY = request.offsetY / std::max(0.5f, scale_);

        // A release that happened over another window (or a fast drag out and
        // back) docks straight into the window under the pointer without ever
        // showing the temporary drag window.
        if (!request.dragging) {
            float localX = 0.0f;
            float localY = 0.0f;
            const int target = FindDockTargetContainer(
                request.containerId, static_cast<float>(cursor.x),
                static_cast<float>(cursor.y), &localX, &localY);
            if (target >= 0) {
                workspace.MovePanelToContainer(request.panelId, target, localX, localY);
                continue;
            }
        }

        const int clientX = cursor.x - static_cast<int>(std::lround(grabX));
        const int clientY = cursor.y - static_cast<int>(std::lround(grabY));
        const int clientWidth = request.width > 0.0f
                                    ? static_cast<int>(std::lround(request.width / scale_))
                                    : 0;
        const int clientHeight = request.height > 0.0f
                                     ? static_cast<int>(std::lround(request.height / scale_))
                                     : 0;
        auto floating = std::make_unique<FloatingPanelWindow>();
        if (floating->Create(workspace, fonts_, request.containerId, theme_, clientWidth,
                             clientHeight, clientX, clientY, window_, true,
                             validationEnabled_, request.dragging, grabX, grabY)) {
            floatingWindows_.push_back(std::move(floating));
        } else {
            LogWarn("Could not create a floating window for container %d",
                    request.containerId);
            workspace.MovePanelToContainer(request.panelId, 0, 1.0f, 1.0f);
        }
    }
}

void EditorWindow::RenderFloatingWindows() {
    if (!page_ || floatingWindows_.empty()) {
        return;
    }
    EditorWorkspace& workspace = page_->Workspace();
    for (size_t i = 0; i < floatingWindows_.size();) {
        std::unique_ptr<FloatingPanelWindow>& floating = floatingWindows_[i];
        if (!floating || !floating->Exists() ||
            !workspace.ContainerExists(floating->ContainerId())) {
            if (floating) {
                floating->Destroy();
            }
            floatingWindows_.erase(floatingWindows_.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        const int containerId = floating->ContainerId();
        if (!floating->RenderFrame()) {
            LogWarn("Skipped a floating panel frame while the swapchain was being updated");
        }
        float screenX = 0.0f;
        float screenY = 0.0f;
        bool wholeWindow = false;
        if (floating->ConsumeDropRequest(&screenX, &screenY, &wholeWindow)) {
            float localX = 0.0f;
            float localY = 0.0f;
            const int target = FindDockTargetContainer(containerId, screenX, screenY,
                                                       &localX, &localY);
            if (target >= 0) {
                if (wholeWindow) {
                    workspace.DockContainer(containerId, target, localX, localY);
                } else {
                    const std::vector<int> panels = workspace.ContainerPanels(containerId);
                    if (!panels.empty()) {
                        workspace.MovePanelToContainer(panels.front(), target, localX,
                                                       localY);
                    }
                }
            }
        }
        if (!workspace.ContainerExists(containerId)) {
            floating->Destroy();
            floatingWindows_.erase(floatingWindows_.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
    // Leave the shared workspace in main-window mode so the next frame starts
    // from the docked layout.
    workspace.SetTargetContainer(0);
    int mainFramebufferWidth = 0;
    int mainFramebufferHeight = 0;
    glfwGetFramebufferSize(window_, &mainFramebufferWidth, &mainFramebufferHeight);
    if (mainFramebufferWidth > 0 && mainFramebufferHeight > 0) {
        workspace.SetViewport(static_cast<float>(mainFramebufferWidth),
                              static_cast<float>(mainFramebufferHeight), scale_);
    }
}

void EditorWindow::OpenAdd() {
    if (!page_) {
        return;
    }
    if (addWindow_ && addWindow_->Exists()) {
        if (addWindow_->ShouldClose()) {
            addWindow_.reset();
        } else {
            glfwRestoreWindow(addWindow_->Window());
            glfwShowWindow(addWindow_->Window());
            glfwFocusWindow(addWindow_->Window());
            return;
        }
    }
    auto add = std::make_unique<AddWindow>();
    if (!add->Create(projectRoot_, dark_, true, validationEnabled_, window_)) {
        LogError("Could not open the add window");
        return;
    }
    add->onSceneCreated = [this](const std::filesystem::path& scenePath) {
        if (page_) {
            page_->Workspace().OpenSceneEditor(scenePath);
        }
    };
    add->onMaterialCreated = [this](const std::filesystem::path& materialPath) {
        if (!page_) {
            return;
        }
        EditorWorkspace& workspace = page_->Workspace();
        const int panelId = workspace.OpenPanel(PanelType::MaterialGraph);
        if (panelId >= 0) {
            workspace.BindMaterialFile(panelId, materialPath);
        }
    };
    add->onScriptCreated = [this](const std::filesystem::path& scriptPath) {
        if (page_) {
            page_->Workspace().OpenCodeFileInPanel(scriptPath);
        }
    };
    addWindow_ = std::move(add);
}

void EditorWindow::OpenPackage() {
    if (!page_) {
        return;
    }
    if (packageWindow_ && packageWindow_->Exists()) {
        if (packageWindow_->ShouldClose()) {
            packageWindow_.reset();
        } else {
            glfwRestoreWindow(packageWindow_->Window());
            glfwShowWindow(packageWindow_->Window());
            glfwFocusWindow(packageWindow_->Window());
            return;
        }
    }
    // Packaging reads the project from disk; flush the editor's unsaved code
    // and scene edits first so the EXE contains what the user sees.
    if (!page_->Workspace().SaveAllForPackage()) {
        LogWarn("Could not save every open editor before packaging; packaging uses the files on disk");
    }
    auto window = std::make_unique<PackageWindow>();
    if (!window->Create(projectRoot_, dark_, true, validationEnabled_, window_)) {
        LogError("Could not open the package window");
        return;
    }
    packageWindow_ = std::move(window);
}

void EditorWindow::OpenScenePicker(int panelId, const std::filesystem::path& initial) {
    if (!page_) {
        return;
    }
    if (scenePickerWindow_ && scenePickerWindow_->Exists()) {
        scenePickerWindow_.reset();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::SceneFile, page_->Workspace().Root(),
                        initial, dark_, true, validationEnabled_, window_)) {
        LogError("Could not open the scene file picker");
        return;
    }
    picker->onAccepted = [this, panelId](const std::filesystem::path& picked) {
        if (page_) {
            page_->Workspace().BindSceneFile(panelId, picked);
        }
    };
    scenePickerWindow_ = std::move(picker);
}

void EditorWindow::OpenSceneReferencePicker(int panelId, bool link,
                                            const std::filesystem::path& initial) {
    if (!page_) {
        return;
    }
    if (scenePickerWindow_ && scenePickerWindow_->Exists()) {
        scenePickerWindow_.reset();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::SceneFile, page_->Workspace().Root(),
                        initial, dark_, true, validationEnabled_, window_)) {
        LogError("Could not open the scene reference file picker");
        return;
    }
    picker->onAccepted = [this, panelId, link](const std::filesystem::path& picked) {
        if (!page_) {
            return;
        }
        std::string error;
        const int result =
            link ? page_->Workspace().LinkSceneFromFile(panelId, picked, &error)
                 : page_->Workspace().AppendSceneFromFile(panelId, picked, -1, &error);
        if (result < 0) {
            LogWarn("Could not %s scene '%s': %s", link ? "link" : "append",
                    platform::PathToUtf8(picked).c_str(), error.c_str());
        }
    };
    scenePickerWindow_ = std::move(picker);
}

void EditorWindow::OpenSceneSettings(int panelId) {
    if (!page_) {
        return;
    }
    if (page_->Workspace().ScenePath(panelId).empty()) {
        return;
    }
    if (sceneSettingsWindow_ && sceneSettingsWindow_->Exists()) {
        if (sceneSettingsPanelId_ == panelId && !sceneSettingsWindow_->ShouldClose()) {
            glfwRestoreWindow(sceneSettingsWindow_->Window());
            glfwShowWindow(sceneSettingsWindow_->Window());
            glfwFocusWindow(sceneSettingsWindow_->Window());
            return;
        }
        sceneSettingsWindow_.reset();
        sceneSettingsPanelId_ = -1;
    }
    auto window = std::make_unique<ValueSettingsWindow>();
    if (!window->Create(ValueSettingsKind::SceneDefaultCamera, dark_, true,
                        validationEnabled_, window_)) {
        LogError("Could not open the scene settings window");
        return;
    }
    window->getDisplayValue = [this, panelId]() {
        return page_ ? page_->Workspace().SceneDefaultCameraName(panelId) : std::string();
    };
    window->getChoices = [this, panelId]() {
        std::vector<ValueSettingsChoice> choices;
        if (!page_) {
            return choices;
        }
        EditorWorkspace& workspace = page_->Workspace();
        const int current = workspace.SceneDefaultCameraId(panelId);
        for (int id : workspace.SceneCameraObjectIds(panelId)) {
            ValueSettingsChoice choice;
            choice.id = id;
            choice.name = workspace.SceneObjectName(panelId, id);
            choice.selected = id == current;
            choices.push_back(std::move(choice));
        }
        return choices;
    };
    window->onChooseId = [this, panelId](int objectId) {
        return page_ && page_->Workspace().SetSceneDefaultCamera(panelId, objectId);
    };
    sceneSettingsPanelId_ = panelId;
    sceneSettingsWindow_ = std::move(window);
}

void EditorWindow::OpenProjectSettings() {
    if (!page_) {
        return;
    }
    if (projectSettingsWindow_ && projectSettingsWindow_->Exists()) {
        if (projectSettingsWindow_->ShouldClose()) {
            projectSettingsWindow_.reset();
        } else {
            glfwRestoreWindow(projectSettingsWindow_->Window());
            glfwShowWindow(projectSettingsWindow_->Window());
            glfwFocusWindow(projectSettingsWindow_->Window());
            return;
        }
    }
    auto window = std::make_unique<ValueSettingsWindow>();
    if (!window->Create(ValueSettingsKind::ProjectDefaultScene, dark_, true,
                        validationEnabled_, window_)) {
        LogError("Could not open the project settings window");
        return;
    }
    window->getNameDisplayValue = [this]() {
        return page_ ? page_->Workspace().ProjectName() : std::string();
    };
    window->onSetProjectName = [this](const std::string& name, std::string* error) {
        return page_ && page_->Workspace().SetProjectName(name, error);
    };
    window->getDisplayValue = [this]() {
        if (!page_) {
            return std::string();
        }
        EditorWorkspace& workspace = page_->Workspace();
        const std::filesystem::path path = workspace.DefaultScenePath();
        if (path.empty()) {
            return std::string();
        }
        const std::filesystem::path root = workspace.Root();
        std::filesystem::path display = path;
        if (!root.empty()) {
            const std::filesystem::path relative = path.lexically_relative(root);
            if (!relative.empty() && *relative.begin() != L"..") {
                display = relative;
            }
        }
        std::string text = platform::PathToUtf8(display);
        for (char& c : text) {
            if (c == '\\') {
                c = '/';
            }
        }
        return text;
    };
    window->onChoosePath = [this](const std::filesystem::path& path) {
        return page_ && page_->Workspace().SetDefaultScenePath(path);
    };
    window->getIncludedScenes = [this]() {
        std::vector<ValueSettingsChoice> items;
        if (!page_) {
            return items;
        }
        EditorWorkspace& workspace = page_->Workspace();
        const std::filesystem::path defaultScene = workspace.DefaultScenePath();
        for (const std::filesystem::path& scene : workspace.ProjectIncludedScenes()) {
            ValueSettingsChoice choice;
            choice.name = ProjectSceneFileReference(workspace.Root(), scene);
            choice.selected = SameProjectScenePath(scene, defaultScene);
            items.push_back(std::move(choice));
        }
        return items;
    };
    window->onRemoveIncludedScene = [this](const std::string& reference) {
        if (!page_) {
            return false;
        }
        EditorWorkspace& workspace = page_->Workspace();
        return workspace.RemoveProjectIncludedScene(
            ProjectScenePathFromReference(workspace.Root(), reference));
    };
    window->onAddIncluded = [this]() { OpenProjectIncludedScenePicker(); };
    window->getFixedDisplayValue = [this]() {
        if (!page_) {
            return std::string("0.05");
        }
        char buffer[32]{};
        std::snprintf(buffer, sizeof(buffer), "%.6g",
                      static_cast<double>(page_->Workspace().ProjectFixedInterval()));
        return std::string(buffer);
    };
    window->onSetFixedInterval = [this](float seconds) {
        return page_ && page_->Workspace().SetProjectFixedInterval(seconds);
    };
    window->getRenderFpsDisplayValue = [this]() {
        return std::to_string(page_ ? page_->Workspace().ProjectRenderFps() : 30);
    };
    window->onSetRenderFps = [this](int fps) {
        return page_ && page_->Workspace().SetProjectRenderFps(fps);
    };
    window->getRenderEndFrameDisplayValue = [this]() {
        return std::to_string(page_ ? page_->Workspace().ProjectRenderEndFrame() : 300);
    };
    window->onSetRenderEndFrame = [this](int endFrame) {
        return page_ && page_->Workspace().SetProjectRenderEndFrame(endFrame);
    };
    window->onBrowse = [this]() { OpenProjectScenePicker(); };
    projectSettingsWindow_ = std::move(window);
}

void EditorWindow::OpenProjectScenePicker() {
    if (!page_) {
        return;
    }
    if (projectScenePickerWindow_ && projectScenePickerWindow_->Exists()) {
        projectScenePickerWindow_.reset();
    }
    EditorWorkspace& workspace = page_->Workspace();
    std::filesystem::path initial = workspace.DefaultScenePath();
    if (initial.empty()) {
        initial = workspace.Root();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::SceneFile, workspace.Root(), initial, dark_, true,
                        validationEnabled_, window_)) {
        LogError("Could not open the default scene picker");
        return;
    }
    picker->onAccepted = [this](const std::filesystem::path& picked) {
        if (!page_) {
            return;
        }
        if (!page_->Workspace().SetDefaultScenePath(picked) && projectSettingsWindow_ &&
            projectSettingsWindow_->Exists()) {
            projectSettingsWindow_->SetSceneMessage("无法将所选场景设为默认场景", true);
        }
    };
    projectScenePickerWindow_ = std::move(picker);
}

void EditorWindow::OpenProjectIncludedScenePicker() {
    if (!page_) {
        return;
    }
    if (projectScenePickerWindow_ && projectScenePickerWindow_->Exists()) {
        projectScenePickerWindow_.reset();
    }
    EditorWorkspace& workspace = page_->Workspace();
    std::filesystem::path initial = workspace.Root() / L"Assets" / L"Scenes";
    std::error_code ec;
    if (!std::filesystem::is_directory(initial, ec)) {
        initial = workspace.Root();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::SceneFile, workspace.Root(), initial, dark_, true,
                        validationEnabled_, window_)) {
        LogError("Could not open the included scene picker");
        if (projectSettingsWindow_ && projectSettingsWindow_->Exists()) {
            projectSettingsWindow_->SetSceneMessage("无法打开场景选择窗口", true);
        }
        return;
    }
    picker->onAccepted = [this](const std::filesystem::path& picked) {
        if (!page_) {
            return;
        }
        std::string error;
        if (!page_->Workspace().AddProjectIncludedScene(picked, &error)) {
            if (projectSettingsWindow_ && projectSettingsWindow_->Exists()) {
                projectSettingsWindow_->SetSceneMessage(
                    error.empty() ? "无法添加该场景" : error, true);
            }
        } else if (projectSettingsWindow_ && projectSettingsWindow_->Exists()) {
            projectSettingsWindow_->SetSceneMessage("", false);
        }
    };
    projectScenePickerWindow_ = std::move(picker);
}

void EditorWindow::OpenMaterialPicker(int panelId, const std::filesystem::path& initial) {
    if (!page_) {
        return;
    }
    if (materialPickerWindow_ && materialPickerWindow_->Exists()) {
        materialPickerWindow_.reset();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::MaterialFile, page_->Workspace().Root(),
                        initial, dark_, true, validationEnabled_, window_)) {
        LogError("Could not open the material file picker");
        return;
    }
    picker->onAccepted = [this, panelId](const std::filesystem::path& picked) {
        if (page_) {
            page_->Workspace().BindMaterialFile(panelId, picked);
        }
    };
    materialPickerWindow_ = std::move(picker);
}

void EditorWindow::OpenSceneMaterialPicker(int panelId, int objectId, int rendererIndex,
                                           const std::filesystem::path& initial) {
    if (!page_) {
        return;
    }
    if (sceneMaterialPickerWindow_ && sceneMaterialPickerWindow_->Exists()) {
        sceneMaterialPickerWindow_.reset();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::MaterialFile, page_->Workspace().Root(),
                        initial, dark_, true, validationEnabled_, window_)) {
        LogError("Could not open the scene material picker");
        return;
    }
    picker->onAccepted = [this, panelId, objectId, rendererIndex](
                             const std::filesystem::path& picked) {
        if (!page_) {
            return;
        }
        std::string error;
        if (!page_->Workspace().SetSceneMeshRendererMaterialFile(
                panelId, objectId, rendererIndex, picked, &error)) {
            LogWarn("Could not apply picked material '%s': %s",
                    platform::PathToUtf8(picked).c_str(), error.c_str());
        }
    };
    sceneMaterialPickerWindow_ = std::move(picker);
}

void EditorWindow::OpenSceneUiFilePicker(int panelId, int objectId, bool font,
                                         const std::filesystem::path& initial) {
    if (!page_) return;
    if (sceneUiFilePickerWindow_ && sceneUiFilePickerWindow_->Exists()) {
        sceneUiFilePickerWindow_.reset();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(font ? FilePicker::Mode::FontFile : FilePicker::Mode::ImageFile,
                        page_->Workspace().Root(), initial, dark_, true, validationEnabled_,
                        window_)) {
        LogError("Could not open the scene UI file picker");
        return;
    }
    picker->onAccepted = [this, panelId, objectId, font](const std::filesystem::path& picked) {
        if (!page_) return;
        std::string error;
        // SceneUiField::FontFile = 9, SceneUiField::ImageFile = 6 in the
        // workspace property enum (kept numeric because that enum is private
        // to editor_workspace.cpp).
        if (!page_->Workspace().SetSceneUiFile(panelId, objectId, font ? 9 : 6, picked,
                                               &error)) {
            LogWarn("Could not apply picked UI file '%s': %s",
                    platform::PathToUtf8(picked).c_str(), error.c_str());
        }
    };
    sceneUiFilePickerWindow_ = std::move(picker);
}

void EditorWindow::OpenImagePicker(int panelId, int nodeId,
                                   const std::string& currentStoredPath) {
    if (!page_) {
        return;
    }
    if (imagePickerWindow_ && imagePickerWindow_->Exists()) {
        imagePickerWindow_.reset();
    }
    const std::filesystem::path root = page_->Workspace().Root();
    std::filesystem::path initial = root;
    if (!currentStoredPath.empty()) {
        std::error_code ec;
        const std::filesystem::path resolved =
            ResolveMaterialImagePath(root, currentStoredPath);
        if (std::filesystem::is_regular_file(resolved, ec)) {
            initial = resolved;
        } else if (std::filesystem::is_directory(resolved.parent_path(), ec)) {
            initial = resolved.parent_path();
        }
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::ImageFile, root, initial, dark_, true,
                        validationEnabled_, window_)) {
        LogError("Could not open the image texture picker");
        return;
    }
    picker->onAccepted = [this, panelId, nodeId](const std::filesystem::path& picked) {
        if (!page_) {
            return;
        }
        std::string error;
        if (!page_->Workspace().SetMaterialImagePath(panelId, nodeId, picked, &error)) {
            LogWarn("Could not apply picked image '%s': %s",
                    platform::PathToUtf8(picked).c_str(), error.c_str());
        }
    };
    imagePickerWindow_ = std::move(picker);
}

void EditorWindow::OpenSettings() {
    if (!page_) {
        return;
    }
    if (settingsWindow_ && settingsWindow_->Exists()) {
        if (settingsWindow_->ShouldClose()) {
            settingsWindow_.reset();
        } else {
            glfwRestoreWindow(settingsWindow_->Window());
            glfwShowWindow(settingsWindow_->Window());
            glfwFocusWindow(settingsWindow_->Window());
            return;
        }
    }
    auto settings = std::make_unique<SettingsWindow>();
    if (!settings->Create(page_->Shortcuts(), page_->SettingsPath(), dark_, true,
                          validationEnabled_, window_, themeMode_)) {
        LogError("Could not open the settings window");
        return;
    }
    settings->onThemeModeChanged = [this](ThemeMode mode) {
        ApplyThemeModeFromSettings(mode);
    };
    settings->onPluginThemeSelected = [this](const std::string& id) {
        ApplyThemeSelection(id);
    };
    settings->onLanguageChanged = [this](Language language) {
        ApplyLanguageFromSettings(language);
    };
    if (themeSelection_ != "system" && themeSelection_ != "light" &&
        themeSelection_ != "dark") {
        settings->SetPluginTheme(themeSelection_);
    }
    settingsWindow_ = std::move(settings);
}

void EditorWindow::ApplyThemeModeFromSettings(ThemeMode mode) {
    themeMode_ = mode;
    themeSelection_ = ThemeModeStorageName(mode);
    std::string error;
    if (!SaveThemeSelection(ThemePreferencePath(), themeSelection_, &error)) {
        LogWarn("Could not save appearance preference: %s", error.c_str());
    }
    const bool dark = ResolveDarkTheme(mode, platform::SystemUsesDarkTheme());
    ApplyTheme(dark);
    if (settingsWindow_) {
        settingsWindow_->SetThemeMode(mode);
    }
    if (onThemeModeChanged) {
        onThemeModeChanged(mode);
    }
    if (onThemeSelectionChanged) {
        onThemeSelectionChanged(themeSelection_);
    }
    Plugins().NotifyThemeChanged(themeSelection_, dark_);
    LogInfo("Theme mode changed to %s", ThemeModeStorageName(mode));
}

void EditorWindow::ApplyThemeSelection(const std::string& selectionIn) {
    const std::string selection = selectionIn.empty() ? "system" : selectionIn;
    const bool builtin =
        selection == "system" || selection == "light" || selection == "dark";
    if (builtin) {
        ApplyThemeModeFromSettings(ParseThemeMode(selection));
        return;
    }
    Theme custom;
    if (!Plugins().BuildPluginTheme(selection, &custom)) {
        LogWarn("Unknown theme '%s'; falling back to system", selection.c_str());
        ApplyThemeModeFromSettings(ThemeMode::System);
        return;
    }
    themeSelection_ = selection;
    themeMode_ = custom.dark ? ThemeMode::Dark : ThemeMode::Light;
    std::string error;
    if (!SaveThemeSelection(ThemePreferencePath(), themeSelection_, &error)) {
        LogWarn("Could not save appearance preference: %s", error.c_str());
    }
    ApplyTheme(custom.dark);
    if (settingsWindow_) settingsWindow_->SetPluginTheme(selection);
    if (onThemeModeChanged) onThemeModeChanged(themeMode_);
    if (onThemeSelectionChanged) onThemeSelectionChanged(selection);
    Plugins().NotifyThemeChanged(selection, dark_);
    LogInfo("Theme changed to %s", selection.c_str());
}

void EditorWindow::ApplyLanguage(Language language) {
    SetCurrentLanguage(language);
    if (settingsWindow_) {
        settingsWindow_->SetLanguage(language);
    }
}

void EditorWindow::ApplyLanguageFromSettings(Language language) {
    SetCurrentLanguage(language);
    std::string error;
    if (!SaveLanguagePreference(ThemePreferencePath(), language, &error)) {
        LogWarn("Could not save language preference: %s", error.c_str());
    }
    if (settingsWindow_) {
        settingsWindow_->SetLanguage(language);
    }
    if (onLanguageChanged) {
        onLanguageChanged(language);
    }
    LogInfo("Language changed to %s", LanguageStorageName(language));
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
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wParam);
        if (drop) {
            POINT point{};
            DragQueryPoint(drop, &point);
            pendingDropX_ = point.x;
            pendingDropY_ = point.y;
            pendingDropFiles_.clear();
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
                    pendingDropFiles_.emplace_back(buffer);
                }
            }
            DragFinish(drop);
        }
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        // Catch shortcut chords from the raw key message as well. This keeps
        // Ctrl+Alt+N/M working when GLFW filters a key (for
        // example VK_PROCESSKEY from an active IME), when Alt arrives as
        // WM_SYSKEYDOWN, or when the modifiers are released before the next
        // frame samples glfwGetKey. Both the queue key state and the physical
        // async key state are consulted so the chord is never lost.
        UINT vk = static_cast<UINT>(wParam);
        if (vk == VK_PROCESSKEY) {
            vk = static_cast<UINT>(ImmGetVirtualKey(hwnd_));
        }
        const int glfwKey = GlfwKeyFromVirtualKey(vk);
        if (glfwKey != 0) {
            const bool ctrlDown = IsVirtualKeyDown(VK_CONTROL);
            const bool altDown = IsVirtualKeyDown(VK_MENU);
            const bool shiftDown = IsVirtualKeyDown(VK_SHIFT);
            if (ctrlDown || altDown || shiftDown) {
                if (std::find(pendingKeys_.begin(), pendingKeys_.end(), glfwKey) ==
                    pendingKeys_.end()) {
                    pendingKeys_.push_back(glfwKey);
                }
                pendingCtrl_ = pendingCtrl_ || ctrlDown;
                pendingAlt_ = pendingAlt_ || altDown;
                pendingShift_ = pendingShift_ || shiftDown;
            }
        }
        break;
    }
    default:
        break;
    }
    if (originalProc_) {
        return CallWindowProcW(originalProc_, hwnd_, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

void EditorWindow::KeyCallback(GLFWwindow* window, int key, int scancode, int action,
                               int mods) {
    (void)scancode;
    (void)mods;
    auto* self = static_cast<EditorWindow*>(glfwGetWindowUserPointer(window));
    if (!self) {
        return;
    }
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        // The raw window-proc hook may already have recorded this key for the
        // same frame; one entry per key per frame is enough.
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

void EditorWindow::CharCallback(GLFWwindow* window, unsigned int codepoint) {
    auto* self = static_cast<EditorWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingChars_.push_back(codepoint);
    }
}

void EditorWindow::MouseButtonCallback(GLFWwindow* window, int button, int action, int mods) {
    (void)mods;
    auto* self = static_cast<EditorWindow*>(glfwGetWindowUserPointer(window));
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

void EditorWindow::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    auto* self = static_cast<EditorWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->pendingScrollX_ += static_cast<float>(xoffset);
        self->pendingScroll_ += static_cast<float>(yoffset);
    }
}

void EditorWindow::ContentScaleCallback(GLFWwindow* window, float xscale, float yscale) {
    (void)xscale;
    (void)yscale;
    auto* self = static_cast<EditorWindow*>(glfwGetWindowUserPointer(window));
    if (self) {
        float sx = 1.0f;
        float sy = 1.0f;
        glfwGetWindowContentScale(window, &sx, &sy);
        self->scale_ = std::max(1.0f, std::max(sx, sy));
    }
}

EditorWindow::~EditorWindow() { Destroy(); }

} // namespace intro
