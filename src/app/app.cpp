#include "app/app.h"

#include "render/draw.h"
#include "editor/editor_window.h"
#include "ui/dialogs/file_picker_window.h"
#include "core/log.h"
#include "core/i18n.h"
#include "core/platform.h"
#include "app/tray.h"
#include "plugin/plugin_manager.h"
#include "render/vk_renderer.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

namespace intro {

Application::Application() = default;
Application::~Application() { Shutdown(); }

void Application::ErrorCallback(int error, const char* description) {
    LogError("GLFW error %d: %s", error, description ? description : "(null)");
}

bool Application::CreateStartWindow() {
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    float monitorScaleX = 1.0f;
    float monitorScaleY = 1.0f;
    if (monitor) {
        glfwGetMonitorContentScale(monitor, &monitorScaleX, &monitorScaleY);
    }
    const float monitorScale = std::max(1.0f, std::max(monitorScaleX, monitorScaleY));

    int workX = 0;
    int workY = 0;
    int workWidth = 1200;
    int workHeight = 800;
    if (monitor) {
        glfwGetMonitorWorkarea(monitor, &workX, &workY, &workWidth, &workHeight);
    }

    int width = static_cast<int>(std::lround(1200.0f * monitorScale));
    int height = static_cast<int>(std::lround(800.0f * monitorScale));
    width = std::min(width, std::max(500, workWidth - 80));
    height = std::min(height, std::max(400, workHeight - 80));

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    startWindow_ = glfwCreateWindow(width, height, "Intro Engine", nullptr, nullptr);
    if (!startWindow_) {
        LogError("Could not create the Intro Engine start window");
        return false;
    }
    glfwSetWindowPos(startWindow_, workX + (workWidth - width) / 2,
                     workY + (workHeight - height) / 2);
    glfwSetWindowSizeLimits(startWindow_,
                            std::min(static_cast<int>(std::lround(900.0f * monitorScale)), width),
                            std::min(static_cast<int>(std::lround(560.0f * monitorScale)), height),
                            GLFW_DONT_CARE, GLFW_DONT_CARE);

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    glfwGetWindowContentScale(startWindow_, &scaleX, &scaleY);
    scale_ = std::max(1.0f, std::max(scaleX, scaleY));

    startHwnd_ = glfwGetWin32Window(startWindow_);
    ApplyWindowIcon();
    ApplyNativeTheme(startHwnd_);
    return true;
}

void Application::ApplyWindowIcon() {
    if (!startWindow_ || iconPixels_.empty()) {
        return;
    }
    GLFWimage image{};
    image.width = 64;
    image.height = 64;
    image.pixels = iconPixels_.data();
    glfwSetWindowIcon(startWindow_, 1, &image);
}

void Application::ApplyNativeTheme(HWND hwnd) {
    if (hwnd) {
        platform::ApplyWindowTheme(hwnd, dark_);
    }
}

void Application::SetCallbacks() {
    glfwSetWindowUserPointer(startWindow_, this);
    glfwSetKeyCallback(startWindow_, &Application::KeyCallback);
    glfwSetCharCallback(startWindow_, &Application::CharCallback);
    glfwSetMouseButtonCallback(startWindow_, &Application::MouseButtonCallback);
    glfwSetScrollCallback(startWindow_, &Application::ScrollCallback);
    glfwSetWindowContentScaleCallback(startWindow_, &Application::ContentScaleCallback);
}

bool Application::Initialize(bool enableValidation, bool hiddenTest) {
    hiddenTest_ = hiddenTest;
    validationEnabled_ = enableValidation;
    (void)LoadThemeSelection(ThemePreferencePath(), themeSelection_);
    (void)LoadThemePreference(ThemePreferencePath(), themeMode_);
    if (themeSelection_ == "system" || themeSelection_ == "light" ||
        themeSelection_ == "dark") {
        themeMode_ = ParseThemeMode(themeSelection_);
    }
    (void)LoadLanguagePreference(ThemePreferencePath(), language_);
    SetCurrentLanguage(language_);
    dark_ = ResolveDarkTheme(themeMode_, platform::SystemUsesDarkTheme());
    theme_ = MakeTheme(dark_);
    iconPixels_ = platform::MakeAppIconRGBA(64);

    storeLoaded_ = store_.Load();
    if (!fonts_.Load()) {
        LogError("Could not load the system UI font");
        return false;
    }

    glfwSetErrorCallback(&Application::ErrorCallback);
    if (!glfwInit()) {
        LogError("glfwInit failed");
        return false;
    }
    glfwInitialized_ = true;

    if (!CreateStartWindow()) {
        return false;
    }
    SetCallbacks();

    if (!vulkan_.Initialize(startWindow_, enableValidation)) {
        LogError("Vulkan initialization failed");
        return false;
    }

    renderer_ = std::make_unique<UiRenderer>(vulkan_);
    if (!renderer_->InitializeWindow(startWindow_)) {
        LogError("UI renderer initialization failed");
        return false;
    }

    Plugins().Initialize();

    int framebufferWidth = 1;
    int framebufferHeight = 1;
    glfwGetFramebufferSize(startWindow_, &framebufferWidth, &framebufferHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        LogError("Start window has no drawable area");
        return false;
    }

    drawList_ = std::make_unique<DrawList>();
    startPage_ = std::make_unique<StartPage>(store_, fonts_);
    ApplyResolvedTheme(themeSelection_);
    startPage_->SetTheme(theme_);
    startPage_->SetThemeSelection(themeSelection_);
    startPage_->SetLanguage(language_);
    startPage_->SetViewport(static_cast<float>(framebufferWidth),
                            static_cast<float>(framebufferHeight), scale_);
    startPage_->PreloadFonts();

    startPage_->onOpenProject = [this](const Project& project) {
        std::error_code ec;
        if (!std::filesystem::exists(project.path, ec)) {
            startPage_->ShowToast(Tr("项目文件夹不存在"));
            return;
        }
        OpenEditor(project);
    };

    startPage_->onCreateProject =
        [this](const std::string& name, const std::filesystem::path& parent,
               std::string& error) {
            Project project;
            if (!store_.CreateProject(name, parent, project, error,
                                      startPage_ ? startPage_->SelectedTemplate()
                                                 : ProjectTemplate::Empty)) {
                return false;
            }
            OpenEditor(project);
            return true;
        };

    startPage_->onBrowseFolder = [this](const std::filesystem::path& initial) {
        OpenFolderPicker(initial);
    };

    startPage_->onBrowseImportProject = [this](const std::filesystem::path& initial) {
        OpenImportProjectPicker(initial);
    };

    startPage_->onOpenStorage = [this]() { platform::OpenInExplorer(store_.DataDir()); };

    startPage_->onRevealProject = [](const Project& project) {
        platform::RevealInExplorer(project.path);
    };

    startPage_->onThemeSelectionChanged = [this](const std::string& selection) {
        ApplyThemeSelectionFromStartPage(selection);
    };

    startPage_->onLanguageChanged = [this](Language language) {
        ApplyLanguage(language, true, true);
    };

    if (!storeLoaded_) {
        startPage_->ShowToast(Tr("项目列表读取失败，已从空列表开始"));
    }

    handCursor_ = glfwCreateStandardCursor(GLFW_POINTING_HAND_CURSOR);
    ibeamCursor_ = glfwCreateStandardCursor(GLFW_IBEAM_CURSOR);
    resizeCursor_ = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
    resizeVerticalCursor_ = glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR);

    bool firstFrameRendered = false;
    for (int attempt = 0; attempt < 3 && !firstFrameRendered; ++attempt) {
        firstFrameRendered = RenderFrame(true);
        if (!firstFrameRendered) {
            glfwPollEvents();
        }
    }
    if (!firstFrameRendered) {
        LogError("Could not render the first frame");
        return false;
    }

    if (!hiddenTest_) {
        glfwShowWindow(startWindow_);
        glfwFocusWindow(startWindow_);
        windowShown_ = true;
    }
    lastThemeCheck_ = glfwGetTime();
    LogInfo("Start page initialized (%dx%d, scale %.2f)", framebufferWidth, framebufferHeight,
            scale_);
    return true;
}

UiInput Application::BuildInput(int framebufferWidth, int framebufferHeight, int windowWidth,
                                int windowHeight) const {
    UiInput input;
    double mouseX = 0.0;
    double mouseY = 0.0;
    if (startWindow_) {
        glfwGetCursorPos(startWindow_, &mouseX, &mouseY);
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
    input.scrollY = pendingScroll_;
    input.keys = pendingKeys_;
    input.chars = pendingChars_;
    if (startWindow_) {
        auto down = [&](int key) {
            return glfwGetKey(startWindow_, key) == GLFW_PRESS;
        };
        input.ctrl = down(GLFW_KEY_LEFT_CONTROL) || down(GLFW_KEY_RIGHT_CONTROL);
        input.shift = down(GLFW_KEY_LEFT_SHIFT) || down(GLFW_KEY_RIGHT_SHIFT);
        input.alt = down(GLFW_KEY_LEFT_ALT) || down(GLFW_KEY_RIGHT_ALT);
        input.time = glfwGetTime();
    }
    return input;
}

void Application::ResetInputEdges() {
    mousePressed_ = false;
    mouseReleased_ = false;
    pendingScroll_ = 0.0f;
    pendingKeys_.clear();
    pendingChars_.clear();
}

bool Application::RenderFrame(bool initialFrame) {
    (void)initialFrame;
    if (!startWindow_ || startHidden_) {
        return true;
    }
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    int windowWidth = 0;
    int windowHeight = 0;
    glfwGetFramebufferSize(startWindow_, &framebufferWidth, &framebufferHeight);
    glfwGetWindowSize(startWindow_, &windowWidth, &windowHeight);
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        return false;
    }

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    glfwGetWindowContentScale(startWindow_, &scaleX, &scaleY);
    const float newScale = std::max(1.0f, std::max(scaleX, scaleY));
    if (std::fabs(newScale - scale_) > 0.01f) {
        scale_ = newScale;
    }

    if (startPage_) {
        startPage_->SetViewport(static_cast<float>(framebufferWidth),
                                static_cast<float>(framebufferHeight), scale_);
        startPage_->SetTheme(theme_);
        const UiInput input =
            BuildInput(framebufferWidth, framebufferHeight, windowWidth, windowHeight);
        const CursorType cursor = startPage_->Update(input);
        ResetInputEdges();
        ApplyCursor(cursor);
        if (startHidden_) {
            return true;
        }
        drawList_->Clear();
        startPage_->Draw(*drawList_);
    } else {
        ResetInputEdges();
        drawList_->Clear();
    }

    if (!renderer_->RenderWindow(*drawList_, fonts_, theme_.contentBg)) {
        return false;
    }
    if (folderPickerWindow_ && folderPickerWindow_->ShouldClose()) {
        folderPickerWindow_.reset();
    }
    if (folderPickerWindow_ && folderPickerWindow_->Exists()) {
        if (!folderPickerWindow_->RenderFrame()) {
            LogWarn("Skipped a folder picker frame while the swapchain was being updated");
        }
    }
    return true;
}

void Application::OpenFolderPicker(const std::filesystem::path& initial) {
    if (folderPickerWindow_ && folderPickerWindow_->Exists()) {
        folderPickerWindow_.reset();
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::Folder, initial, initial, dark_, true,
                        validationEnabled_, startWindow_)) {
        if (startPage_) {
            startPage_->ShowToast(Tr("无法打开文件夹选择窗口"));
        }
        return;
    }
    picker->onAccepted = [this](const std::filesystem::path& picked) {
        if (startPage_) {
            startPage_->SetProjectPath(picked);
        }
    };
    folderPickerWindow_ = std::move(picker);
}

void Application::OpenImportProjectPicker(const std::filesystem::path& initial) {
    if (folderPickerWindow_ && folderPickerWindow_->Exists()) {
        folderPickerWindow_.reset();
    }
    // Import can pick any existing project folder, not only folders inside the
    // default Documents project directory. Start browsing at the drive root so
    // the whole drive is reachable, while expanding the Documents path for
    // convenience.
    std::error_code ec;
    std::filesystem::path start = platform::DefaultProjectParent().parent_path();
    if (start.empty() || !std::filesystem::is_directory(start, ec)) {
        start = initial;
    }
    if (start.empty() || !std::filesystem::is_directory(start, ec)) {
        start = std::filesystem::current_path(ec);
    }
    std::filesystem::path root = start.root_path();
    if (root.empty()) {
        root = start;
    }
    auto picker = std::make_unique<FilePickerWindow>();
    if (!picker->Create(FilePicker::Mode::ProjectFolder, root, start, dark_, true,
                        validationEnabled_, startWindow_)) {
        if (startPage_) {
            startPage_->ShowToast(Tr("无法打开导入项目窗口"));
        }
        return;
    }
    picker->onAccepted = [this](const std::filesystem::path& picked) {
        std::string error;
        Project project;
        if (!store_.ImportProject(picked, project, error)) {
            if (startPage_) {
                startPage_->ShowToast(error.empty() ? Tr("导入项目失败") : Tr(error.c_str()));
            }
            return;
        }
        OpenEditor(project);
    };
    folderPickerWindow_ = std::move(picker);
}

void Application::ApplyCursor(CursorType cursor) {
    if (!startWindow_ || startHidden_) {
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
    glfwSetCursor(startWindow_, native);
}

void Application::OpenEditor(const Project& project) {
    if (editor_) {
        glfwShowWindow(editor_->Window());
        glfwFocusWindow(editor_->Window());
        if (tray_ && tray_->IsAdded()) {
            HideStartToTray();
        }
        return;
    }
    auto editor = std::make_unique<EditorWindow>();
    if (!editor->Create(project.name, dark_, true, validationEnabled_, project.path,
                        themeMode_)) {
        if (startPage_) {
            startPage_->ShowToast(Tr("无法打开编辑器窗口"));
        }
        return;
    }
    editor->onThemeModeChanged = [this](ThemeMode mode) {
        ApplyThemeModeFromEditor(mode);
    };
    editor->onThemeSelectionChanged = [this](const std::string& selection) {
        ApplyThemeSelectionFromEditor(selection);
    };
    editor->onLanguageChanged = [this](Language language) {
        ApplyLanguage(language, false, false);
    };
    editor_ = std::move(editor);

    if (!tray_) {
        tray_ = std::make_unique<TrayIcon>();
        tray_->onCommand = [this](TrayCommand command) {
            if (command == TrayCommand::ShowStartPage) {
                ShowStartPage();
            } else if (command == TrayCommand::Exit) {
                // Exiting with unsaved scene editors must go through the
                // save / discard / cancel prompt before the app can stop.
                if (editor_ && editor_->Exists()) {
                    if (editor_->RequestExit()) {
                        running_ = false;
                    }
                } else {
                    running_ = false;
                }
            }
        };
    }
    HICON icon = platform::CreateAppIconHICON(32);
    if (tray_->Add(icon, L"Intro Engine")) {
        HideStartToTray();
    } else {
        LogWarn("Could not add the system tray icon; keeping the start page visible");
        if (startPage_) {
            startPage_->ShowToast(Tr("无法创建托盘图标，起始页保持显示"));
        }
    }
}

void Application::HideStartToTray() {
    if (!startWindow_ || startHidden_) {
        return;
    }
    if (!tray_ || !tray_->IsAdded()) {
        // Without a working tray icon, hiding the start page would strand the
        // user. Keep it visible as a safe fallback.
        return;
    }
    glfwHideWindow(startWindow_);
    startHidden_ = true;
    startInTray_ = true;
}

void Application::ShowStartPage() {
    if (!startWindow_) {
        return;
    }
    if (startHidden_) {
        glfwRestoreWindow(startWindow_);
        glfwShowWindow(startWindow_);
        startHidden_ = false;
        startInTray_ = false;
        windowShown_ = true;
    }
    glfwShowWindow(startWindow_);
    glfwFocusWindow(startWindow_);
}

void Application::CloseEditor() {
    if (!editor_) {
        return;
    }
    editor_.reset();
    if (tray_) {
        tray_->Remove();
    }
    ShowStartPage();
}

void Application::UpdateThemeIfNeeded() {
    if (!glfwInitialized_) {
        return;
    }
    const double now = glfwGetTime();
    if (now - lastThemeCheck_ < 0.75) {
        return;
    }
    lastThemeCheck_ = now;

    // Sync theme / language preferences written by another window or engine
    // instance (appearance.json is the single shared source of truth).
    std::string storedSelection;
    if (LoadThemeSelection(ThemePreferencePath(), storedSelection) &&
        storedSelection != themeSelection_) {
        ApplyResolvedTheme(storedSelection);
        if (editor_) {
            editor_->ApplyThemeSelection(storedSelection);
        }
        LogInfo("Theme synchronized to %s", storedSelection.c_str());
    }
    Language storedLanguage = language_;
    if (LoadLanguagePreference(ThemePreferencePath(), storedLanguage) &&
        storedLanguage != language_) {
        ApplyLanguage(storedLanguage, false, true);
    }

    if (themeSelection_ != "system" && themeSelection_ != "light" &&
        themeSelection_ != "dark") {
        return;
    }
    const bool dark =
        ResolveDarkTheme(ParseThemeMode(themeSelection_), platform::SystemUsesDarkTheme());
    if (dark == dark_) {
        return;
    }
    ApplyResolvedTheme(themeSelection_);
    if (editor_) {
        editor_->ApplyThemeSelection(themeSelection_);
    }
    LogInfo("System theme changed to %s", dark ? "dark" : "light");
}

void Application::ApplyResolvedTheme(const std::string& selectionIn) {
    const std::string selection = selectionIn.empty() ? "system" : selectionIn;
    const bool builtin =
        selection == "system" || selection == "light" || selection == "dark";
    Theme next = MakeTheme(ResolveDarkTheme(builtin ? ParseThemeMode(selection)
                                                     : ThemeMode::System,
                                            platform::SystemUsesDarkTheme()));
    if (!builtin) {
        Theme pluginTheme;
        if (Plugins().BuildPluginTheme(selection, &pluginTheme)) {
            next = pluginTheme;
        }
    }
    themeSelection_ = selection;
    if (builtin) {
        themeMode_ = ParseThemeMode(selection);
    } else {
        themeMode_ = next.dark ? ThemeMode::Dark : ThemeMode::Light;
    }
    dark_ = next.dark;
    theme_ = next;
    if (startPage_) {
        startPage_->SetTheme(theme_);
        startPage_->SetThemeSelection(themeSelection_);
    }
    ApplyNativeTheme(startHwnd_);
}

void Application::ApplyThemeModeFromEditor(ThemeMode mode) {
    ApplyResolvedTheme(ThemeModeStorageName(mode));
}

void Application::ApplyThemeSelectionFromEditor(const std::string& selection) {
    ApplyResolvedTheme(selection);
}

void Application::ApplyThemeSelectionFromStartPage(const std::string& selectionIn) {
    const std::string selection = selectionIn.empty() ? "system" : selectionIn;
    std::string error;
    if (!SaveThemeSelection(ThemePreferencePath(), selection, &error)) {
        LogWarn("Could not save appearance preference: %s", error.c_str());
    }
    ApplyResolvedTheme(selection);
    if (editor_) {
        editor_->ApplyThemeSelection(selection);
    }
    LogInfo("Theme changed to %s", selection.c_str());
}

void Application::ApplyLanguage(Language language, bool persist, bool notifyEditor) {
    language_ = language;
    SetCurrentLanguage(language);
    if (persist) {
        std::string error;
        if (!SaveLanguagePreference(ThemePreferencePath(), language, &error)) {
            LogWarn("Could not save language preference: %s", error.c_str());
        }
    }
    if (startPage_) {
        startPage_->SetLanguage(language);
    }
    if (notifyEditor && editor_) {
        editor_->ApplyLanguage(language);
    }
}

void Application::ProcessWindowEvents() {
    if (startWindow_ && glfwWindowShouldClose(startWindow_)) {
        if (editor_) {
            glfwSetWindowShouldClose(startWindow_, GLFW_FALSE);
            HideStartToTray();
        } else {
            running_ = false;
        }
    }
    if (editor_ && editor_->ShouldClose()) {
        CloseEditor();
    }
}

int Application::Run() {
    if (!startWindow_) {
        return 1;
    }
    hiddenTestFrames_ = 0;
    bool hiddenTestSucceeded = false;

    while (running_) {
        const bool iconified =
            windowShown_ && glfwGetWindowAttrib(startWindow_, GLFW_ICONIFIED) == GLFW_TRUE;
        const bool editorRendering =
            editor_ && editor_->Exists() && !editor_->IsIconified();
        if ((startInTray_ || iconified) && !editorRendering) {
            glfwWaitEventsTimeout(0.05);
        } else {
            glfwPollEvents();
        }
        ProcessWindowEvents();
        if (!running_) {
            break;
        }
        if (folderPickerWindow_ && folderPickerWindow_->ShouldClose()) {
            folderPickerWindow_.reset();
        }
        UpdateThemeIfNeeded();

        if (!startHidden_ && !iconified) {
            // Several engine instances may be running. Refresh the project
            // list from the shared store while the start page is visible so
            // projects / favourites changed by another instance appear
            // automatically instead of remaining stale until a manual reload.
            const double now = glfwGetTime();
            if (now - lastProjectStoreRefresh_ >= 0.75) {
                lastProjectStoreRefresh_ = now;
                if (storeLoaded_ && !store_.IsPreview()) {
                    (void)store_.Reload();
                }
            }
            const bool rendered = RenderFrame(false);
            if (hiddenTest_) {
                if (rendered) {
                    hiddenTestSucceeded = true;
                    ++hiddenTestFrames_;
                } else {
                    exitCode_ = 1;
                    running_ = false;
                }
                if (hiddenTest_ && hiddenTestFrames_ == 2) {
                    const int resizedWidth =
                        std::max(900, static_cast<int>(std::lround(1080.0f * scale_)));
                    const int resizedHeight =
                        std::max(560, static_cast<int>(std::lround(700.0f * scale_)));
                    glfwSetWindowSize(startWindow_, resizedWidth, resizedHeight);
                }
                if (hiddenTestFrames_ >= 4) {
                    running_ = false;
                }
            } else if (!rendered) {
                LogWarn("Skipped a frame while the swapchain was being updated");
            }
        } else if (hiddenTest_ && startHidden_) {
            hiddenTestFrames_++;
            if (hiddenTestFrames_ >= 4) {
                running_ = false;
            }
        }

        if (running_ && editor_ && editor_->Exists()) {
            if (!editor_->RenderFrame()) {
                LogWarn("Skipped an editor frame while the swapchain was being updated");
            }
        }
    }

    if (hiddenTest_) {
        LogInfo("Hidden window smoke test %s after %d frame(s)",
                hiddenTestSucceeded ? "passed" : "failed", hiddenTestFrames_);
        if (!hiddenTestSucceeded) {
            exitCode_ = 1;
        }
    }

    Shutdown();
    return exitCode_;
}

void Application::Shutdown() {
    if (shuttingDown_) {
        return;
    }
    shuttingDown_ = true;
    LogInfo("Shutting down Intro Engine");

    folderPickerWindow_.reset();
    if (editor_) {
        editor_.reset();
    }
    Plugins().Shutdown();
    if (tray_) {
        tray_->Remove();
        tray_.reset();
    }
    if (startPage_) {
        startPage_.reset();
    }
    if (drawList_) {
        drawList_.reset();
    }
    if (renderer_) {
        renderer_.reset();
    }
    vulkan_.Shutdown();

    if (glfwInitialized_) {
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
        if (startWindow_) {
            glfwDestroyWindow(startWindow_);
            startWindow_ = nullptr;
        }
        glfwTerminate();
        glfwInitialized_ = false;
    }
    // Project mutations are persisted immediately (under a cross-process
    // lock). Do not save a stale shutdown snapshot here: another running
    // instance may have changed projects.json since this instance started.
}

void Application::KeyCallback(GLFWwindow* window, int key, int scancode, int action,
                              int mods) {
    (void)scancode;
    (void)mods;
    auto* app = static_cast<Application*>(glfwGetWindowUserPointer(window));
    if (!app) {
        return;
    }
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        app->pendingKeys_.push_back(key);
    }
}

void Application::CharCallback(GLFWwindow* window, unsigned int codepoint) {
    auto* app = static_cast<Application*>(glfwGetWindowUserPointer(window));
    if (app) {
        app->pendingChars_.push_back(codepoint);
    }
}

void Application::MouseButtonCallback(GLFWwindow* window, int button, int action, int mods) {
    (void)mods;
    auto* app = static_cast<Application*>(glfwGetWindowUserPointer(window));
    if (!app || button != GLFW_MOUSE_BUTTON_LEFT) {
        return;
    }
    if (action == GLFW_PRESS) {
        app->mouseDown_ = true;
        app->mousePressed_ = true;
    } else if (action == GLFW_RELEASE) {
        app->mouseDown_ = false;
        app->mouseReleased_ = true;
    }
}

void Application::ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    (void)xoffset;
    auto* app = static_cast<Application*>(glfwGetWindowUserPointer(window));
    if (app) {
        app->pendingScroll_ += static_cast<float>(yoffset);
    }
}

void Application::ContentScaleCallback(GLFWwindow* window, float xscale, float yscale) {
    (void)xscale;
    (void)yscale;
    auto* app = static_cast<Application*>(glfwGetWindowUserPointer(window));
    if (app) {
        float sx = 1.0f;
        float sy = 1.0f;
        glfwGetWindowContentScale(window, &sx, &sy);
        app->scale_ = std::max(1.0f, std::max(sx, sy));
    }
}

} // namespace intro
