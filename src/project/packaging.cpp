#include "project/packaging.h"

#include "core/common.h"
#include "core/log.h"
#include "core/platform.h"
#include "scene/scene.h"
#include "script/scripting.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <vector>

#include <windows.h>
#include <shellapi.h>

#ifndef INTRO_SOURCE_DIR
#define INTRO_SOURCE_DIR "."
#endif

namespace intro {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

struct SourceEntry {
    std::string relative;
    fs::path absolute;
};

std::string LowerExtension(const fs::path& path) {
    return ToLowerAscii(platform::PathToUtf8(path.extension()));
}

bool IsScenePath(const fs::path& path) {
    return LowerExtension(path) == ".iscene";
}

// Mirrors the player's default scene resolution: project.intro defaultScene,
// then Assets/Scenes/Main.iscene, then the first .iscene in the project.
fs::path ResolveDefaultScene(const fs::path& projectRoot) {
    std::error_code ec;
    std::ifstream input(projectRoot / L"project.intro", std::ios::binary);
    if (input) {
        try {
            const json metadata = json::parse(input);
            if (metadata.is_object() && metadata.contains("defaultScene") &&
                metadata["defaultScene"].is_string()) {
                fs::path stored =
                    platform::PathFromUtf8(metadata["defaultScene"].get<std::string>());
                if (stored.is_relative()) {
                    stored = projectRoot / stored;
                }
                stored = stored.lexically_normal();
                if (IsScenePath(stored) && fs::is_regular_file(stored, ec)) {
                    return stored;
                }
            }
        } catch (...) {
        }
    }
    const fs::path fallback = projectRoot / L"Assets" / L"Scenes" / L"Main.iscene";
    if (fs::is_regular_file(fallback, ec)) {
        return fallback;
    }
    fs::path first;
    fs::recursive_directory_iterator it(
        projectRoot, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    if (!ec) {
        while (it != end) {
            std::error_code entryEc;
            if (it->is_regular_file(entryEc) && IsScenePath(it->path())) {
                const fs::path candidate = it->path().lexically_normal();
                if (first.empty() ||
                    platform::PathToUtf8(candidate) < platform::PathToUtf8(first)) {
                    first = candidate;
                }
            }
            it.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    return first;
}

bool IsReservedDeviceName(const std::string& base) {
    std::string upper = base;
    for (char& c : upper) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL") {
        return true;
    }
    if (upper.size() == 4 && (upper.rfind("COM", 0) == 0 || upper.rfind("LPT", 0) == 0) &&
        upper[3] >= '1' && upper[3] <= '9') {
        return true;
    }
    return false;
}

// Produces a safe single path component. Non-ASCII bytes are preserved.
std::string SanitizeFileComponent(const std::string& raw, const char* fallback) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c < 0x20 || c == 0x7F) {
            continue;
        }
        if (c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' ||
            c == '|' || c == '?' || c == '*') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    size_t begin = 0;
    while (begin < out.size() && out[begin] == ' ') {
        ++begin;
    }
    out.erase(0, begin);
    if (out.empty()) {
        out = fallback;
    }
    const size_t dot = out.find('.');
    if (IsReservedDeviceName(dot == std::string::npos ? out : out.substr(0, dot))) {
        out.push_back('_');
    }
    // Keep the resulting path comfortably below MAX_PATH even when the user
    // keeps the project in a deep folder.
    constexpr std::size_t kMaxBytes = 120;
    if (out.size() > kMaxBytes) {
        std::size_t cut = kMaxBytes;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        out.resize(cut);
        while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
            out.pop_back();
        }
        if (out.empty()) {
            out = fallback;
        }
    }
    return out;
}

bool IsTopLevelExcluded(const std::string& relative) {
    return relative == "build" || relative == ".intro_build" || relative == ".git" ||
           relative == ".vs";
}

std::string RelativeWithSlashes(const fs::path& path, const fs::path& root) {
    std::error_code ec;
    const fs::path relative = fs::relative(path, root, ec);
    if (ec) {
        return {};
    }
    std::string text = platform::PathToUtf8(relative.lexically_normal());
    for (char& c : text) {
        if (c == '\\') {
            c = '/';
        }
    }
    return text;
}

bool CopyOneFile(const fs::path& source, const fs::path& destination, std::string& error) {
    std::error_code ec;
    fs::create_directories(destination.parent_path(), ec);
    if (ec) {
        error = "无法创建输出目录：" + platform::PathToUtf8(destination.parent_path()) + "（" +
                ec.message() + "）";
        return false;
    }
    fs::copy_file(source, destination, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        error = "无法复制文件 " + platform::PathToUtf8(source) + "（" + ec.message() + "）";
        return false;
    }
    return true;
}

bool RunHiddenCapture(const std::wstring& commandLine, const fs::path& cwd,
                      std::string* output, DWORD* exitCode) {
    if (output) output->clear();
    if (exitCode) *exitCode = 1;
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;
    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = commandLine;
    const fs::path cwdAbsolute = fs::absolute(cwd);
    const BOOL ok = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, nullptr,
                                   cwdAbsolute.c_str(), &startup, &process);
    CloseHandle(writePipe);
    if (!ok) {
        CloseHandle(readPipe);
        return false;
    }
    std::string raw;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        raw.append(buffer, read);
    }
    CloseHandle(readPipe);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (exitCode) *exitCode = code;
    if (output) {
        // clang writes UTF-8 even on a non-UTF-8 Windows code page.
        const int wideLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                                                   static_cast<int>(raw.size()), nullptr, 0);
        if (wideLength > 0) {
            std::wstring wide(static_cast<size_t>(wideLength), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()),
                                wide.data(), wideLength);
            const int utf8Length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideLength,
                                                       nullptr, 0, nullptr, nullptr);
            output->resize(static_cast<size_t>(std::max(0, utf8Length)));
            if (utf8Length > 0) {
                WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideLength, output->data(),
                                    utf8Length, nullptr, nullptr);
            }
        } else {
            *output = raw;
        }
    }
    return true;
}

} // namespace

const char* PackagePlatformDisplayName(PackagePlatform platform) {
    return platform == PackagePlatform::Web ? "Web" : "Windows x64";
}

const char* PackagePlatformDirectoryName(PackagePlatform platform) {
    return platform == PackagePlatform::Web ? "web" : "win64";
}

std::string PackageProjectDisplayName(const fs::path& projectRoot) {
    std::error_code ec;
    const fs::path root = fs::absolute(projectRoot, ec).lexically_normal();
    std::string raw;
    std::ifstream input(root / L"project.intro", std::ios::binary);
    if (input) {
        try {
            const json metadata = json::parse(input);
            if (metadata.is_object() && metadata.contains("name") &&
                metadata["name"].is_string()) {
                raw = TrimAscii(metadata["name"].get<std::string>());
            }
        } catch (...) {
        }
    }
    if (raw.empty()) {
        raw = platform::PathToUtf8(root.filename());
    }
    return SanitizeFileComponent(raw, "IntroProject");
}

fs::path PackageOutputDirectory(const fs::path& projectRoot,
                                PackagePlatform targetPlatform) {
    return fs::absolute(projectRoot).lexically_normal() / L"build" /
           platform::Utf8ToWide(PackagePlatformDirectoryName(targetPlatform));
}

PackageResult PackageProject(const fs::path& projectRootIn,
                             const fs::path& playerExePathIn,
                             const std::function<void(const std::string&)>& progress,
                             PackagePlatform targetPlatform) {
    PackageResult result;
    const auto report = [&](const std::string& text) {
        result.messages.push_back(text);
        if (progress) {
            progress(text);
        }
        LogInfo("Package: %s", text.c_str());
    };

    std::error_code ec;
    const fs::path projectRoot = fs::absolute(projectRootIn, ec).lexically_normal();
    const std::string platformDir = PackagePlatformDirectoryName(targetPlatform);
    const std::string packageName = PackageProjectDisplayName(projectRoot);
    const fs::path outputDir = projectRoot / L"build" / platform::Utf8ToWide(platformDir);
    const fs::path stagingDir =
        projectRoot / L"build" /
        platform::Utf8ToWide("." + platformDir + "." + packageName + ".packaging.tmp");
    bool stagingActive = false;

    const auto fail = [&](const std::string& text) {
        result.success = false;
        result.summary = "打包失败：" + text;
        report("[错误] " + text);
        if (stagingActive) {
            std::error_code cleanupEc;
            fs::remove_all(stagingDir, cleanupEc);
        }
        return result;
    };

    if (ec || !fs::is_directory(projectRoot, ec)) {
        return fail("项目文件夹不存在");
    }
    if (!fs::is_regular_file(projectRoot / L"project.intro", ec)) {
        return fail("项目缺少 project.intro，无法打包");
    }

    report("项目：" + packageName + " · 平台：" + PackagePlatformDisplayName(targetPlatform));

    // --- Default scene / camera validation (the packaged player needs both) ---
    const fs::path defaultScene = ResolveDefaultScene(projectRoot);
    if (defaultScene.empty() || !fs::is_regular_file(defaultScene, ec)) {
        return fail("项目没有默认场景，无法打包；请先在项目中添加场景并设置默认场景");
    }
    SceneDocument defaultDoc;
    if (!defaultDoc.LoadFromFile(defaultScene)) {
        return fail("默认场景加载失败：" + platform::PathToUtf8(defaultScene.filename()));
    }
    if (defaultDoc.DefaultCameraId() < 0) {
        return fail("默认场景 " + platform::PathToUtf8(defaultScene.filename()) +
                    " 没有默认相机，无法打包");
    }

    // --- Script library ---
    fs::path scriptDll;
    if (targetPlatform == PackagePlatform::WindowsX64) {
        // Native scripts ship as a static-CRT DLL next to the project files.
        report("正在编译脚本…");
        const ScriptBuildResult scriptBuild = CompileProjectScripts(projectRoot, defaultDoc);
        if (!scriptBuild.success) {
            std::string detail = scriptBuild.summary.empty() ? "脚本编译失败" : scriptBuild.summary;
            for (const ScriptMessage& message : scriptBuild.messages) {
                if (message.kind == ScriptMessage::Kind::Error) {
                    detail += "\n" + message.text;
                    break;
                }
            }
            return fail(detail);
        }
        scriptDll = ScriptLibraryPath(projectRoot);
        if (!fs::is_regular_file(scriptDll, ec)) {
            return fail("脚本编译成功但没有生成 .intro_build/IntroScripts.dll");
        }
    }

    // --- Locate the engine executable used as the player (Windows only) ---
    fs::path playerExe;
    if (targetPlatform == PackagePlatform::WindowsX64) {
        playerExe = playerExePathIn;
        if (playerExe.empty()) {
            wchar_t modulePath[32768]{};
            const DWORD length = GetModuleFileNameW(nullptr, modulePath, 32768);
            if (length == 0 || length >= 32768) {
                return fail("无法取得引擎可执行文件路径");
            }
            playerExe = fs::path(modulePath);
        }
        if (!fs::is_regular_file(playerExe, ec)) {
            return fail("找不到引擎可执行文件");
        }
        {
            std::ifstream signature(playerExe, std::ios::binary);
            char mz[2]{};
            signature.read(mz, 2);
            if (!signature || mz[0] != 'M' || mz[1] != 'Z') {
                return fail("引擎可执行文件格式无效");
            }
        }
    }

    // --- Collect project files (top-level build outputs and caches excluded) ---
    std::vector<SourceEntry> entries;
    fs::recursive_directory_iterator it(
        projectRoot, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    if (ec) {
        return fail("无法遍历项目文件夹");
    }
    while (it != end) {
        const fs::directory_entry& entry = *it;
        const std::string relative = RelativeWithSlashes(entry.path(), projectRoot);
        if (relative.empty()) {
            it.increment(ec);
            if (ec) {
                break;
            }
            continue;
        }
        std::error_code entryEc;
        if (entry.is_directory(entryEc)) {
            if (relative.find('/') == std::string::npos && IsTopLevelExcluded(relative)) {
                it.disable_recursion_pending();
            }
        } else if (entry.is_regular_file(entryEc)) {
            SourceEntry sourceEntry;
            sourceEntry.relative = relative;
            sourceEntry.absolute = entry.path();
            entries.push_back(std::move(sourceEntry));
        }
        it.increment(ec);
        if (ec) {
            return fail("遍历项目文件夹失败：" + ec.message());
        }
    }
    std::sort(entries.begin(), entries.end(),
              [](const SourceEntry& a, const SourceEntry& b) {
                  return a.relative < b.relative;
              });

    // --- Build the folder in a staging directory ---
    report("正在复制项目文件到 build\\" + platformDir + "…");
    fs::remove_all(stagingDir, ec);
    ec.clear();
    fs::create_directories(stagingDir, ec);
    if (ec) {
        return fail("无法创建打包目录：" + platform::PathToUtf8(stagingDir) + "（" +
                    ec.message() + "）");
    }
    stagingActive = true;

    for (const SourceEntry& entry : entries) {
        const fs::path destination = stagingDir / platform::Utf8ToWide(entry.relative);
        std::string copyError;
        if (!CopyOneFile(entry.absolute, destination, copyError)) {
            return fail(copyError);
        }
        result.payloadBytes += fs::file_size(entry.absolute, ec);
        ec.clear();
        ++result.fileCount;
    }

    fs::path outputFile;
    if (targetPlatform == PackagePlatform::WindowsX64) {
        // The freshly built script library is always shipped even though the
        // project-local .intro_build cache itself is not copied.
        {
            std::string copyError;
            if (!CopyOneFile(scriptDll, stagingDir / L".intro_build" / L"IntroScripts.dll",
                             copyError)) {
                return fail(copyError);
            }
            result.payloadBytes += fs::file_size(scriptDll, ec);
            ec.clear();
            ++result.fileCount;
        }
        const fs::path exeName = platform::Utf8ToWide(packageName + ".exe");
        {
            std::string copyError;
            if (!CopyOneFile(playerExe, stagingDir / exeName, copyError)) {
                return fail(copyError);
            }
        }
        {
            std::ofstream marker(stagingDir / kPackageMarkerFileName,
                                 std::ios::binary | std::ios::trunc);
            if (!marker) {
                return fail("无法写入打包标记文件");
            }
            marker << "IntroEngine folder package\n"
                   << "format=1\n"
                   << "project=" << packageName << "\n";
            marker.flush();
            if (!marker) {
                return fail("写入打包标记文件失败");
            }
        }
        outputFile = outputDir / exeName;
    } else {
        // --- Web: compile the C++ scripts to a WASI WebAssembly reactor ---
        report("正在生成 Web 脚本运行时…");
        std::vector<std::string> scriptPaths;
        for (const SceneObject& object : defaultDoc.Objects()) {
            for (const SceneScriptInstance& script : object.scripts) {
                if (!script.path.empty() &&
                    std::find(scriptPaths.begin(), scriptPaths.end(), script.path) ==
                        scriptPaths.end()) {
                    scriptPaths.push_back(script.path);
                }
            }
        }
        const ScriptGlueResult glue = GenerateWebScriptGlue(projectRoot, scriptPaths);
        if (!glue.success) {
            std::string detail = glue.summary.empty() ? "Web 脚本解析失败" : glue.summary;
            for (const std::string& message : glue.messages) {
                detail += "\n" + message;
                break;
            }
            return fail(detail);
        }
        const fs::path webBuildDir = stagingDir / L".web_build";
        fs::create_directories(webBuildDir, ec);
        if (ec) {
            return fail("无法创建 Web 构建目录");
        }
        const fs::path gluePath = webBuildDir / L"generated_components.cpp";
        {
            std::ofstream glueStream(gluePath, std::ios::binary | std::ios::trunc);
            glueStream.write(glue.glue.data(), static_cast<std::streamsize>(glue.glue.size()));
            glueStream.flush();
            if (!glueStream) {
                return fail("无法写入 Web 脚本胶水源文件");
            }
        }
        std::wstring python = L"python";
        wchar_t pythonEnv[32768]{};
        const DWORD pythonLength = GetEnvironmentVariableW(L"INTRO_PYTHON", pythonEnv, 32768);
        if (pythonLength > 0 && pythonLength < 32768) {
            python.assign(pythonEnv, pythonLength);
        }
        const fs::path sourceRoot = fs::path(platform::Utf8ToWide(INTRO_SOURCE_DIR));
        const fs::path builder = sourceRoot / L"tools" / L"web" / L"build_web.py";
        if (!fs::is_regular_file(builder, ec)) {
            return fail("找不到 Web 打包脚本：" + platform::PathToUtf8(builder));
        }
        const auto quoteWide = [](const std::wstring& value) {
            return L"\"" + value + L"\"";
        };
        const std::wstring command =
            quoteWide(python) + L" " + quoteWide(builder.wstring()) + L" --source-root " +
            quoteWide(sourceRoot.wstring()) + L" --project-root " +
            quoteWide(projectRoot.wstring()) + L" --staging " +
            quoteWide(stagingDir.wstring()) + L" --glue " + quoteWide(gluePath.wstring()) +
            L" --package-name " + quoteWide(platform::Utf8ToWide(packageName));
        std::string compilerOutput;
        DWORD compilerExit = 1;
        const bool started = RunHiddenCapture(command, projectRoot, &compilerOutput, &compilerExit);
        if (!compilerOutput.empty()) {
            std::istringstream outputLines(compilerOutput);
            std::string line;
            while (std::getline(outputLines, line)) {
                if (!line.empty()) report(line);
            }
        }
        if (!started) {
            return fail("无法启动 Python 来运行 Web 打包脚本（可通过 INTRO_PYTHON 指定解释器）");
        }
        if (compilerExit != 0 || !fs::is_regular_file(stagingDir / L"index.html", ec) ||
            !fs::is_regular_file(stagingDir / L"scripts.wasm", ec) ||
            !fs::is_regular_file(stagingDir / L"runtime.wasm", ec) ||
            !fs::is_regular_file(stagingDir / L"runtime.js", ec) ||
            !fs::is_regular_file(stagingDir / L"renderer.js", ec)) {
            return fail("Web 打包脚本执行失败（退出码 " + std::to_string(compilerExit) + "）");
        }
        fs::remove_all(webBuildDir, ec);
        ec.clear();
        for (const wchar_t* generated :
            {L"index.html", L"runtime.js", L"styles.css", L"project_data.js",
              L"scripts_data.js", L"scripts.wasm", L"runtime.wasm", L"scene_core.js",
              L"renderer.js", L"ui_runtime.js"}) {
            if (fs::is_regular_file(stagingDir / generated, ec)) {
                ++result.fileCount;
                result.payloadBytes += fs::file_size(stagingDir / generated, ec);
                ec.clear();
            }
        }
        outputFile = outputDir / L"index.html";
    }

    // --- Replace the previous package with the finished staging folder ---
    report("正在写入 build\\" + platformDir + "…");
    fs::remove_all(outputDir, ec);
    if (ec) {
        return fail("无法覆盖 build\\" + platformDir +
                    "：文件正在运行或被占用，请先关闭它（" + ec.message() + "）");
    }
    fs::rename(stagingDir, outputDir, ec);
    if (ec) {
        return fail("无法写入 build\\" + platformDir + "（" + ec.message() + "）");
    }
    stagingActive = false;

    result.success = true;
    result.outputPath = outputFile;
    if (targetPlatform == PackagePlatform::Web) {
        result.summary = "打包成功：build\\web\\index.html";
        report("[信息] 打包完成，已写入 build\\web\\（静态前端 · WebGPU · WebAssembly 脚本）");
    } else {
        result.summary = "打包成功：build\\win64\\" + packageName + ".exe";
        report("[信息] 打包完成，已写入 build\\win64\\（共 " +
               std::to_string(result.fileCount) + " 个项目文件与引擎 EXE）");
    }
    return result;
}

PackagedPlayerStatus FindPackagedPlayer(const fs::path& exePathIn,
                                        fs::path& projectRoot, std::string& error) {
    projectRoot.clear();
    error.clear();
    std::error_code ec;
    const fs::path exePath = fs::absolute(exePathIn, ec).lexically_normal();
    if (ec) {
        return PackagedPlayerStatus::None;
    }
    const fs::path directory = exePath.parent_path();
    if (!fs::is_regular_file(directory / kPackageMarkerFileName, ec)) {
        return PackagedPlayerStatus::None;
    }
    if (!fs::is_regular_file(directory / L"project.intro", ec)) {
        error = "打包目录缺少 project.intro，无法启动打包后的程序";
        return PackagedPlayerStatus::Error;
    }
    projectRoot = directory;
    return PackagedPlayerStatus::Ready;
}

bool HasPackagedOutput(const fs::path& projectRoot, PackagePlatform targetPlatform) {
    if (projectRoot.empty()) {
        return false;
    }
    std::error_code ec;
    const fs::path outputDir = PackageOutputDirectory(projectRoot, targetPlatform);
    if (targetPlatform == PackagePlatform::Web) {
        return fs::is_regular_file(outputDir / L"index.html", ec);
    }
    const std::string packageName = PackageProjectDisplayName(projectRoot);
    return fs::is_regular_file(outputDir / platform::Utf8ToWide(packageName + ".exe"), ec) &&
           fs::is_regular_file(outputDir / kPackageMarkerFileName, ec) &&
           fs::is_regular_file(outputDir / L"project.intro", ec);
}

bool RunPackagedOutput(const fs::path& projectRoot, PackagePlatform targetPlatform,
                       std::string* error) {
    const auto fail = [&](const std::string& text) {
        if (error) {
            *error = text;
        }
        return false;
    };
    if (!HasPackagedOutput(projectRoot, targetPlatform)) {
        return fail(targetPlatform == PackagePlatform::Web
                        ? "尚未打包 Web 版本"
                        : "尚未打包 Windows 版本");
    }
    std::error_code ec;
    const fs::path outputDir = fs::absolute(PackageOutputDirectory(projectRoot, targetPlatform), ec);
    if (targetPlatform == PackagePlatform::Web) {
        const fs::path index = outputDir / L"index.html";
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", index.c_str(), nullptr,
                                               outputDir.c_str(), SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32) {
            return fail("无法打开浏览器运行 Web 版本");
        }
        return true;
    }
    const std::string packageName = PackageProjectDisplayName(projectRoot);
    const fs::path exePath = outputDir / platform::Utf8ToWide(packageName + ".exe");
    std::wstring commandLine = L"\"" + exePath.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        outputDir.c_str(), &startup, &process)) {
        return fail("无法启动打包后的程序");
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

} // namespace intro
