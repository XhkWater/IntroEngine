#include "app/app.h"
#include "core/common.h"
#include "core/log.h"
#include "core/i18n.h"
#include "project/packaging.h"
#include "core/platform.h"
#include "player/player.h"
#include "tests/preview.h"
#include "render/vk_context.h"
#include "render/theme.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

namespace {

void AttachParentConsole() {
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return;
    }
    FILE* stream = nullptr;
    freopen_s(&stream, "CONOUT$", "w", stdout);
    freopen_s(&stream, "CONOUT$", "w", stderr);
    freopen_s(&stream, "CONIN$", "r", stdin);
}

std::filesystem::path LogDirectory() {
    wchar_t buffer[32768]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, 32768);
    std::filesystem::path directory;
    if (length > 0) {
        directory = std::filesystem::path(buffer);
    } else {
        directory = std::filesystem::temp_directory_path();
    }
    return directory / L"IntroEngine";
}

std::string ToUtf8(const wchar_t* text) {
    return intro::platform::WideToUtf8(std::wstring(text));
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> arguments;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            arguments.push_back(ToUtf8(argv[i]));
        }
    }

    const bool hasArguments = !arguments.empty();
    if (hasArguments) {
        AttachParentConsole();
    }

    intro::LogInit(LogDirectory() / L"introengine.log", hasArguments);
    intro::LogInfo("Intro Engine starting");

    HRESULT comResult =
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool comInitialized = SUCCEEDED(comResult);

    bool validation = false;
    bool smokeWindow = false;
    bool smokeEditor = false;
    bool previewMode = false;
    bool selfTestMode = false;
    bool runMode = false;
    bool runHeadless = false;
    int runFrames = 0;
    std::filesystem::path runProject;
    std::filesystem::path runCapture;
    bool renderMode = false;
    int renderFps = 0;
    int renderEndFrame = 0;
    std::filesystem::path renderOutput;
    std::filesystem::path previewDir = L"previews";
    std::filesystem::path selfTestDir =
        std::filesystem::temp_directory_path() / L"IntroEngineSelfTest";

    for (size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--validation") {
            validation = true;
        } else if (argument == "--smoke-window") {
            smokeWindow = true;
        } else if (argument == "--smoke-editor") {
            smokeEditor = true;
        } else if (argument == "--preview") {
            previewMode = true;
            if (i + 1 < arguments.size() && arguments[i + 1].rfind("--", 0) != 0) {
                previewDir = intro::platform::PathFromUtf8(arguments[i + 1]);
                ++i;
            }
        } else if (argument == "--self-test") {
            selfTestMode = true;
            if (i + 1 < arguments.size() && arguments[i + 1].rfind("--", 0) != 0) {
                selfTestDir = intro::platform::PathFromUtf8(arguments[i + 1]);
                ++i;
            }
        } else if (argument == "--run") {
            if (i + 1 < arguments.size() && arguments[i + 1].rfind("--", 0) != 0) {
                runMode = true;
                runProject = intro::platform::PathFromUtf8(arguments[i + 1]);
                ++i;
            }
        } else if (argument == "--headless") {
            runHeadless = true;
        } else if (argument == "--run-frames") {
            if (i + 1 < arguments.size()) {
                try {
                    runFrames = std::max(0, std::stoi(arguments[i + 1]));
                    ++i;
                } catch (...) {
                }
            }
        } else if (argument == "--run-capture") {
            if (i + 1 < arguments.size() && arguments[i + 1].rfind("--", 0) != 0) {
                runCapture = intro::platform::PathFromUtf8(arguments[i + 1]);
                ++i;
            }
        } else if (argument == "--render") {
            renderMode = true;
        } else if (argument == "--render-fps") {
            if (i + 1 < arguments.size()) {
                try {
                    renderFps = std::clamp(std::stoi(arguments[i + 1]), 1, 240);
                    ++i;
                } catch (...) {
                }
            }
        } else if (argument == "--render-end-frame") {
            if (i + 1 < arguments.size()) {
                try {
                    renderEndFrame = std::clamp(std::stoi(arguments[i + 1]), 1, 100000);
                    ++i;
                } catch (...) {
                }
            }
        } else if (argument == "--render-output") {
            if (i + 1 < arguments.size() && arguments[i + 1].rfind("--", 0) != 0) {
                renderOutput = intro::platform::PathFromUtf8(arguments[i + 1]);
                ++i;
            }
        }
    }

    {
        intro::Language startupLanguage = intro::Language::Chinese;
        if (intro::LoadLanguagePreference(intro::ThemePreferencePath(), startupLanguage)) {
            intro::SetCurrentLanguage(startupLanguage);
        }
    }

    // File -> Package writes a regular folder containing a copy of this
    // executable, the project files and a .intro_packaged marker. When no
    // explicit mode was requested, a marked EXE plays the project next to it;
    // nothing is extracted or cached. A normal editor EXE has no marker and
    // simply continues to the start page.
    bool packagedMode = false;
    std::filesystem::path packagedRoot;
    std::string packagedRole = "client";
    if (!runMode && !previewMode && !selfTestMode && !smokeEditor && !smokeWindow) {
        wchar_t modulePath[32768]{};
        const DWORD moduleLength = GetModuleFileNameW(nullptr, modulePath, 32768);
        if (moduleLength > 0 && moduleLength < 32768) {
            std::string packagedError;
            const intro::PackagedPlayerStatus packagedStatus =
                intro::FindPackagedPlayer(modulePath, packagedRoot, packagedError,
                                          &packagedRole);
            if (packagedStatus == intro::PackagedPlayerStatus::Ready) {
                packagedMode = true;
                intro::LogInfo("Running folder package from '%s'",
                               intro::platform::PathToUtf8(packagedRoot).c_str());
            } else if (packagedStatus == intro::PackagedPlayerStatus::Error) {
                intro::LogError("Packaged player could not start: %s",
                                packagedError.c_str());
                if (!runHeadless) {
                    const std::wstring text =
                        intro::platform::Utf8ToWide(std::string(intro::Tr("无法启动打包后的程序：\n")) +
                                                    packagedError);
                    MessageBoxW(nullptr, text.c_str(), L"Intro Engine", MB_OK | MB_ICONERROR);
                }
                intro::LogFlush();
                if (argv) {
                    LocalFree(argv);
                }
                return 5;
            }
        }
    }

    int exitCode = 0;
    try {
        if (runMode) {
            exitCode = intro::RunPlayer(runProject, runHeadless, runFrames, runCapture,
                                        validation, false, 7777, renderMode, renderFps,
                                        renderEndFrame, renderOutput);
            if (validation) {
                const int validationErrors = intro::ValidationErrorCount();
                if (validationErrors > 0) {
                    intro::LogError("%d Vulkan validation error(s) were reported",
                                    validationErrors);
                    if (exitCode == 0) {
                        exitCode = 3;
                    }
                }
            }
        } else if (packagedMode) {
            const bool dedicatedServer = packagedRole == "server";
            bool allocatedServerConsole = false;
            if (dedicatedServer && !runHeadless) {
                // A dedicated server package is a console program: reuse the
                // cmd / terminal it was launched from, or open its own console
                // window. It never opens the client GUI window.
                if (GetConsoleWindow() == nullptr) {
                    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
                        AllocConsole();
                        allocatedServerConsole = true;
                    }
                }
                FILE* stream = nullptr;
                freopen_s(&stream, "CONOUT$", "w", stdout);
                freopen_s(&stream, "CONOUT$", "w", stderr);
                freopen_s(&stream, "CONIN$", "r", stdin);
                SetConsoleOutputCP(CP_UTF8);
                SetConsoleCP(CP_UTF8);
                std::setvbuf(stdout, nullptr, _IONBF, 0);
                std::setvbuf(stderr, nullptr, _IONBF, 0);
                const std::wstring consoleTitle =
                    intro::platform::Utf8ToWide(std::string(intro::Tr("Intro Engine 专用服务器 — "))) +
                    packagedRoot.filename().wstring();
                SetConsoleTitleW(consoleTitle.c_str());
                intro::LogSetMirrorToConsole(true);
                intro::LogInfo("%s", intro::Tr("[服务器] 专用服务器已启动（无客户端窗口）"));
            }
            exitCode = intro::RunPlayer(packagedRoot, runHeadless || dedicatedServer,
                                        runFrames, runCapture, validation, dedicatedServer, 7777);
            if (dedicatedServer && !runHeadless && allocatedServerConsole) {
                std::fprintf(stderr, intro::Tr("\n服务器已退出（退出码 %d），按回车键关闭窗口...\n"),
                             exitCode);
                std::fflush(stderr);
                (void)std::getchar();
            }
            if (validation) {
                const int validationErrors = intro::ValidationErrorCount();
                if (validationErrors > 0) {
                    intro::LogError("%d Vulkan validation error(s) were reported",
                                    validationErrors);
                    if (exitCode == 0) {
                        exitCode = 3;
                    }
                }
            }
        } else if (selfTestMode) {
            exitCode = intro::RunSelfTest(selfTestDir);
        } else if (smokeEditor) {
            exitCode = intro::RunEditorWindowSmokeTest(validation);
        } else if (previewMode) {
            exitCode = intro::RunPreview(previewDir, validation);
        } else {
            intro::Application application;
            if (!application.Initialize(validation, smokeWindow)) {
                exitCode = 2;
            } else {
                exitCode = application.Run();
            }
            if (validation) {
                const int validationErrors = intro::ValidationErrorCount();
                if (validationErrors > 0) {
                    intro::LogError("%d Vulkan validation error(s) were reported",
                                    validationErrors);
                    if (exitCode == 0) {
                        exitCode = 3;
                    }
                }
            }
        }
    } catch (const std::exception& ex) {
        intro::LogError("Unhandled exception: %s", ex.what());
        exitCode = 4;
    } catch (...) {
        intro::LogError("Unhandled unknown exception");
        exitCode = 4;
    }

    intro::LogInfo("Intro Engine exiting with code %d", exitCode);
    intro::LogFlush();
    if (comInitialized) {
        CoUninitialize();
    }
    if (argv) {
        LocalFree(argv);
    }
    return exitCode;
}
