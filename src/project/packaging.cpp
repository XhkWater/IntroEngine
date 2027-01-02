#include "project/packaging.h"

#include "core/common.h"
#include "core/log.h"
#include "core/i18n.h"
#include "core/platform.h"
#include "plugin/plugin_manager.h"
#include "project/project_scene_list.h"
#include "scene/scene.h"
#include "script/scripting.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <memory>
#include <set>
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
        error = std::string(Tr("无法创建输出目录：")) + platform::PathToUtf8(destination.parent_path()) + Tr("（") +
                ec.message() + Tr("）");
        return false;
    }
    fs::copy_file(source, destination, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        error = std::string(Tr("无法复制文件 ")) + platform::PathToUtf8(source) + Tr("（") + ec.message() + Tr("）");
        return false;
    }
    return true;
}

bool ScriptSourceUsesNetworking(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return false;
    }
    std::ostringstream stream;
    stream << input.rdbuf();
    const std::string source = stream.str();
    static const char* kTokens[] = {
        "NetworkBehaviour", "NetworkManager", "NetworkVariable", "NetworkRole",
        "ServerRpc",          "ClientRpc",      "TargetRpc",      "OwnerRpc",
        "IE_SERVER_RPC",      "IE_CLIENT_RPC",  "IE_TARGET_RPC",
    };
    for (const char* token : kTokens) {
        if (source.find(token) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool DocumentsUseNetworking(const fs::path& projectRoot,
                            const std::vector<SceneDocument>& docs,
                            const std::vector<ScriptClassInfo>* classes = nullptr) {
    if (classes != nullptr) {
        for (const ScriptClassInfo& info : *classes) {
            if (info.isNetworkBehaviour) {
                return true;
            }
        }
    }
    std::set<std::string> seenScripts;
    for (const SceneDocument& doc : docs) {
        for (const SceneObject& object : doc.Objects()) {
            for (const SceneScriptInstance& script : object.scripts) {
                if (script.path.empty() || script.path.rfind("@plugin/", 0) == 0 ||
                    !seenScripts.insert(script.path).second) {
                    continue;
                }
                if (ScriptSourceUsesNetworking(projectRoot /
                                               platform::Utf8ToWide(script.path))) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool CopyDirectoryContents(const fs::path& source, const fs::path& destination,
                           std::string& error) {
    std::error_code ec;
    fs::create_directories(destination, ec);
    if (ec) {
        error = std::string(Tr("无法创建目录 ")) + platform::PathToUtf8(destination);
        return false;
    }
    fs::recursive_directory_iterator it(source, fs::directory_options::skip_permission_denied,
                                        ec);
    const fs::recursive_directory_iterator end;
    if (ec) {
        error = std::string(Tr("无法遍历目录 ")) + platform::PathToUtf8(source);
        return false;
    }
    while (it != end) {
        const fs::path relative = fs::relative(it->path(), source, ec);
        if (ec) {
            error = "无法计算相对路径";
            return false;
        }
        const fs::path target = destination / relative;
        std::error_code entryEc;
        if (it->is_directory(entryEc)) {
            fs::create_directories(target, ec);
            if (ec) {
                error = std::string(Tr("无法创建目录 ")) + platform::PathToUtf8(target);
                return false;
            }
        } else if (it->is_regular_file(entryEc)) {
            if (!CopyOneFile(it->path(), target, error)) {
                return false;
            }
        }
        it.increment(ec);
        if (ec) {
            error = std::string(Tr("无法遍历目录 ")) + platform::PathToUtf8(source);
            return false;
        }
    }
    return true;
}

bool WritePackageMarker(const fs::path& directory, const std::string& packageName,
                        const char* role, std::string& error) {
    std::ofstream marker(directory / kPackageMarkerFileName, std::ios::binary | std::ios::trunc);
    if (!marker) {
        error = "无法写入打包标记文件";
        return false;
    }
    marker << "IntroEngine folder package\n"
           << "format=1\n"
           << "project=" << packageName << "\n"
           << "role=" << (role != nullptr ? role : "client") << "\n";
    marker.flush();
    if (!marker) {
        error = "写入打包标记文件失败";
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
    return fs::absolute(projectRoot).lexically_normal() / L"build" / L"client" /
           platform::Utf8ToWide(PackagePlatformDirectoryName(targetPlatform));
}

fs::path PackageServerOutputDirectory(const fs::path& projectRoot,
                                      PackagePlatform targetPlatform) {
    return fs::absolute(projectRoot).lexically_normal() / L"build" / L"server" /
           platform::Utf8ToWide(PackagePlatformDirectoryName(targetPlatform));
}

namespace {

// Older packages lived under build/<platform>/client and /server. Detection
// still accepts them, while a new package removes the stale marked folders so
// the "运行服务器" menu never points at an outdated server build.
fs::path LegacyPackageRoot(const fs::path& projectRoot, PackagePlatform platform) {
    return fs::absolute(projectRoot).lexically_normal() / L"build" /
           platform::Utf8ToWide(PackagePlatformDirectoryName(platform));
}

bool IsMarkedPackageDir(const fs::path& directory) {
    std::error_code ec;
    return fs::is_regular_file(directory / kPackageMarkerFileName, ec);
}

void RemoveLegacyMarkedDir(const fs::path& directory) {
    std::error_code ec;
    if (IsMarkedPackageDir(directory)) {
        fs::remove_all(directory, ec);
    }
}

bool ClientPackageReadyAt(const fs::path& directory,
                          const std::wstring& exeName,
                          PackagePlatform platform) {
    std::error_code ec;
    if (platform == PackagePlatform::Web) {
        return fs::is_regular_file(directory / L"index.html", ec);
    }
    return fs::is_regular_file(directory / exeName, ec) &&
           fs::is_regular_file(directory / kPackageMarkerFileName, ec) &&
           fs::is_regular_file(directory / L"project.intro", ec);
}

bool ServerPackageReadyAt(const fs::path& directory, const std::wstring& exeName) {
    std::error_code ec;
    return fs::is_regular_file(directory / exeName, ec) &&
           fs::is_regular_file(directory / kPackageMarkerFileName, ec) &&
           fs::is_regular_file(directory / L"project.intro", ec);
}

fs::path ResolvePackagedClientDir(const fs::path& projectRoot,
                                  PackagePlatform platform) {
    const std::wstring exeName =
        platform::Utf8ToWide(PackageProjectDisplayName(projectRoot) + ".exe");
    const fs::path primary = PackageOutputDirectory(projectRoot, platform);
    if (ClientPackageReadyAt(primary, exeName, platform)) {
        return primary;
    }
    const fs::path legacyRoot = LegacyPackageRoot(projectRoot, platform);
    const fs::path legacyNested = legacyRoot / L"client";
    if (ClientPackageReadyAt(legacyNested, exeName, platform)) {
        return legacyNested;
    }
    if (platform != PackagePlatform::Web &&
        ClientPackageReadyAt(legacyRoot, exeName, platform)) {
        return legacyRoot;
    }
    return {};
}

fs::path ResolvePackagedServerDir(const fs::path& projectRoot) {
    const std::wstring exeName =
        platform::Utf8ToWide(PackageProjectDisplayName(projectRoot) + ".exe");
    const fs::path primary = PackageServerOutputDirectory(projectRoot, PackagePlatform::WindowsX64);
    if (ServerPackageReadyAt(primary, exeName)) {
        return primary;
    }
    const fs::path legacy =
        LegacyPackageRoot(projectRoot, PackagePlatform::WindowsX64) / L"server";
    if (ServerPackageReadyAt(legacy, exeName)) {
        return legacy;
    }
    return {};
}

} // namespace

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
    const fs::path legacyPlatformRoot = LegacyPackageRoot(projectRoot, targetPlatform);
    const fs::path stagingDir =
        projectRoot / L"build" /
        platform::Utf8ToWide("." + platformDir + "." + packageName + ".packaging.tmp");
    bool stagingActive = false;

    const auto fail = [&](const std::string& text) {
        result.success = false;
        result.summary = std::string(Tr("打包失败：")) + text;
        report(std::string(Tr("[错误] ")) + text);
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

    report(std::string(Tr("项目：")) + packageName + Tr(" · 平台：") + PackagePlatformDisplayName(targetPlatform));

    // --- Included scenes: only these are shipped and switchable at runtime ---
    const ProjectSceneList projectScenes = LoadProjectSceneList(projectRoot);
    const fs::path defaultScene = projectScenes.defaultScene;
    if (defaultScene.empty() || !fs::is_regular_file(defaultScene, ec)) {
        return fail("项目没有默认场景，无法打包；请先在项目中添加场景并设置默认场景");
    }
    SceneDocument defaultDoc;
    if (!defaultDoc.LoadFromFile(defaultScene)) {
        return fail(std::string(Tr("默认场景加载失败：")) + platform::PathToUtf8(defaultScene.filename()));
    }
    if (defaultDoc.DefaultCameraId() < 0) {
        return fail(std::string(Tr("默认场景 ")) + platform::PathToUtf8(defaultScene.filename()) +
                    Tr(" 没有默认相机，无法打包"));
    }
    std::set<std::string> includedSceneKeys;
    std::vector<SceneDocument> includedDocs;
    includedDocs.reserve(projectScenes.includedScenes.size());
    for (const fs::path& scene : projectScenes.includedScenes) {
        includedSceneKeys.insert(ToLowerAscii(ProjectSceneFileReference(projectRoot, scene)));
        if (SameProjectScenePath(scene, defaultScene)) {
            includedDocs.push_back(defaultDoc);
            continue;
        }
        SceneDocument sceneDoc;
        if (!sceneDoc.LoadFromFile(scene)) {
            return fail(std::string(Tr("包含场景 ")) + ProjectSceneFileReference(projectRoot, scene) +
                        Tr(" 加载失败"));
        }
        if (sceneDoc.DefaultCameraId() < 0) {
            return fail(std::string(Tr("包含场景 ")) + ProjectSceneFileReference(projectRoot, scene) +
                        Tr(" 没有默认相机，无法切换"));
        }
        includedDocs.push_back(std::move(sceneDoc));
    }
    std::vector<const SceneDocument*> includedDocPointers;
    includedDocPointers.reserve(includedDocs.size());
    for (const SceneDocument& sceneDoc : includedDocs) {
        includedDocPointers.push_back(&sceneDoc);
    }
    const bool usesNetworking = DocumentsUseNetworking(projectRoot, includedDocs);
    const bool splitServer = usesNetworking && targetPlatform == PackagePlatform::WindowsX64;
    const fs::path clientOutputDir = PackageOutputDirectory(projectRoot, targetPlatform);
    const fs::path serverOutputDir = splitServer
                                         ? PackageServerOutputDirectory(projectRoot, targetPlatform)
                                         : fs::path{};
    result.networked = usesNetworking;

    // --- Script library ---
    fs::path scriptDll;
    if (targetPlatform == PackagePlatform::WindowsX64) {
        // Native scripts ship as a static-CRT DLL next to the project files.
        report("正在编译脚本…");
        const ScriptBuildResult scriptBuild =
            CompileProjectScripts(projectRoot, includedDocPointers);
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
        if (!usesNetworking) {
            for (const ScriptClassInfo& info : scriptBuild.classes) {
                if (info.isNetworkBehaviour) {
                    // Source scanning normally catches this before the layout
                    // decision; keep the flag for diagnostics.
                    break;
                }
            }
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
            if (IsProjectSceneFilePath(entry.path()) &&
                includedSceneKeys.count(ToLowerAscii(
                    ProjectSceneFileReference(projectRoot, entry.path()))) == 0) {
                it.increment(ec);
                if (ec) {
                    return fail(std::string(Tr("遍历项目文件夹失败：")) + ec.message());
                }
                continue;
            }
            SourceEntry sourceEntry;
            sourceEntry.relative = relative;
            sourceEntry.absolute = entry.path();
            entries.push_back(std::move(sourceEntry));
        }
        it.increment(ec);
        if (ec) {
            return fail(std::string(Tr("遍历项目文件夹失败：")) + ec.message());
        }
    }
    std::sort(entries.begin(), entries.end(),
              [](const SourceEntry& a, const SourceEntry& b) {
                  return a.relative < b.relative;
              });

    // --- Build the folder in a staging directory ---
    report(std::string(Tr("正在复制项目文件到 build\\")) + platformDir + Tr("…"));
    fs::remove_all(stagingDir, ec);
    ec.clear();
    fs::create_directories(stagingDir, ec);
    if (ec) {
        return fail(std::string(Tr("无法创建打包目录：")) + platform::PathToUtf8(stagingDir) + Tr("（") +
                    ec.message() + Tr("）"));
    }
    stagingActive = true;
    const fs::path clientStaging = splitServer ? stagingDir / L"client" : stagingDir;

    for (const SourceEntry& entry : entries) {
        const fs::path destination = clientStaging / platform::Utf8ToWide(entry.relative);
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
            if (!CopyOneFile(scriptDll, clientStaging / L".intro_build" / L"IntroScripts.dll",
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
            if (!CopyOneFile(playerExe, clientStaging / exeName, copyError)) {
                return fail(copyError);
            }
        }
        // Bundle the plugin folders that own any plugin component used by the
        // included scenes so those components also run in the packaged game.
        {
            const std::vector<PluginComponentInfo> componentTypes = Plugins().ComponentTypes();
            std::set<std::string> pluginIds;
            for (const SceneDocument& sceneDoc : includedDocs) {
                for (const SceneObject& object : sceneDoc.Objects()) {
                    for (const SceneScriptInstance& script : object.scripts) {
                        if (script.path.rfind("@plugin/", 0) != 0) continue;
                        const std::string componentId = script.className.empty()
                                                            ? script.path.substr(8)
                                                            : script.className;
                        for (const PluginComponentInfo& info : componentTypes) {
                            if (info.id == componentId) {
                                pluginIds.insert(info.pluginId);
                                break;
                            }
                        }
                    }
                }
            }
            for (const std::string& pluginId : pluginIds) {
                const fs::path source = Plugins().PluginDirectory(pluginId);
                if (source.empty() || !fs::is_directory(source, ec)) continue;
                const fs::path destination =
                    clientStaging / L"plugins" / platform::Utf8ToWide(pluginId);
                std::string copyError;
                if (!CopyDirectoryContents(source, destination, copyError)) {
                    return fail(copyError);
                }
            }
        }
        {
            std::string markerError;
            if (!WritePackageMarker(clientStaging, packageName,
                                    usesNetworking ? "client" : nullptr, markerError)) {
                return fail(markerError);
            }
        }
        if (splitServer) {
            const fs::path serverStaging = stagingDir / L"server";
            std::string copyError;
            if (!CopyDirectoryContents(clientStaging, serverStaging, copyError)) {
                return fail(copyError);
            }
            if (!WritePackageMarker(serverStaging, packageName, "server", copyError)) {
                return fail(copyError);
            }
            result.serverOutputPath = serverOutputDir / exeName;
            result.hasServerPackage = true;
            outputFile = clientOutputDir / exeName;
        } else {
            outputFile = clientOutputDir / exeName;
        }
    } else {
        // --- Web: compile the C++ scripts to a WASI WebAssembly reactor ---
        report("正在生成 Web 脚本运行时…");
        std::vector<std::string> scriptPaths;
        for (const SceneDocument& sceneDoc : includedDocs) {
            for (const SceneObject& object : sceneDoc.Objects()) {
                for (const SceneScriptInstance& script : object.scripts) {
                    if (!script.path.empty() &&
                        std::find(scriptPaths.begin(), scriptPaths.end(), script.path) ==
                            scriptPaths.end()) {
                        scriptPaths.push_back(script.path);
                    }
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
            return fail(std::string(Tr("找不到 Web 打包脚本：")) + platform::PathToUtf8(builder));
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
            return fail(std::string(Tr("Web 打包脚本执行失败（退出码 ")) + std::to_string(compilerExit) + Tr("）"));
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
        outputFile = clientOutputDir / L"index.html";
    }

    // --- Replace the previous package with the finished staging folder ---
    const std::string clientDisplay = "build\\client\\" + platformDir;
    report(std::string(Tr("正在写入 ")) + clientDisplay + Tr("…"));
    fs::create_directories(clientOutputDir.parent_path(), ec);
    ec.clear();
    fs::remove_all(clientOutputDir, ec);
    if (ec) {
        return fail(std::string(Tr("无法覆盖 ")) + clientDisplay +
                    Tr("：文件正在运行或被占用，请先关闭它（") + ec.message() + Tr("）"));
    }
    const fs::path clientFrom = splitServer ? stagingDir / L"client" : stagingDir;
    fs::rename(clientFrom, clientOutputDir, ec);
    if (ec) {
        return fail(std::string(Tr("无法写入 ")) + clientDisplay + Tr("（") + ec.message() + Tr("）"));
    }
    if (splitServer) {
        const std::string serverDisplay = "build\\server\\" + platformDir;
        report(std::string(Tr("正在写入 ")) + serverDisplay + Tr("…"));
        fs::create_directories(serverOutputDir.parent_path(), ec);
        ec.clear();
        fs::remove_all(serverOutputDir, ec);
        if (ec) {
            return fail(std::string(Tr("无法覆盖 ")) + serverDisplay +
                        Tr("：文件正在运行或被占用，请先关闭它（") + ec.message() + Tr("）"));
        }
        fs::rename(stagingDir / L"server", serverOutputDir, ec);
        if (ec) {
            return fail(std::string(Tr("无法写入 ")) + serverDisplay + Tr("（") + ec.message() + Tr("）"));
        }
    }
    stagingActive = false;
    ec.clear();
    fs::remove_all(stagingDir, ec);
    RemoveLegacyMarkedDir(legacyPlatformRoot / L"client");
    RemoveLegacyMarkedDir(legacyPlatformRoot / L"server");
    RemoveLegacyMarkedDir(legacyPlatformRoot);

    result.success = true;
    result.outputPath = outputFile;
    if (targetPlatform == PackagePlatform::Web) {
        result.summary = Tr("打包成功：build\\client\\web\\index.html");
        report(Tr("[信息] 打包完成，已写入 build\\client\\web\\（静态前端 · WebGPU · "
               "WebAssembly 脚本；专用服务器仅支持 win64）"));
    } else if (splitServer) {
        result.summary = std::string(Tr("打包成功：build\\client\\win64\\")) + packageName +
                         Tr(".exe（服务器：build\\server\\win64\\") + packageName + Tr(".exe）");
        report(std::string(Tr("[信息] 打包完成，已写入 build\\client\\win64\\ 与 build\\server\\win64\\（共 ")) +
               std::to_string(result.fileCount) + Tr(" 个项目文件与引擎 EXE）"));
    } else {
        result.summary = std::string(Tr("打包成功：build\\client\\win64\\")) + packageName + Tr(".exe");
        report(std::string(Tr("[信息] 打包完成，已写入 build\\client\\win64\\（共 ")) +
               std::to_string(result.fileCount) + Tr(" 个项目文件与引擎 EXE）"));
    }
    return result;
}

bool ProjectUsesNetworking(const fs::path& projectRootIn) {
    std::error_code ec;
    const fs::path projectRoot = fs::absolute(projectRootIn, ec).lexically_normal();
    if (ec || !fs::is_directory(projectRoot, ec)) {
        return false;
    }
    const ProjectSceneList scenes = LoadProjectSceneList(projectRoot);
    std::vector<SceneDocument> docs;
    for (const fs::path& scene : scenes.includedScenes) {
        SceneDocument doc;
        if (doc.LoadFromFile(scene)) {
            docs.push_back(std::move(doc));
        }
    }
    if (docs.empty() && !scenes.defaultScene.empty()) {
        SceneDocument doc;
        if (doc.LoadFromFile(scenes.defaultScene)) {
            docs.push_back(std::move(doc));
        }
    }
    return DocumentsUseNetworking(projectRoot, docs);
}

PackagedPlayerStatus FindPackagedPlayer(const fs::path& exePathIn,
                                        fs::path& projectRoot, std::string& error,
                                        std::string* role) {
    projectRoot.clear();
    error.clear();
    if (role != nullptr) {
        *role = "client";
    }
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
        error = Tr("打包目录缺少 project.intro，无法启动打包后的程序");
        return PackagedPlayerStatus::Error;
    }
    if (role != nullptr) {
        std::ifstream marker(directory / kPackageMarkerFileName, std::ios::binary);
        std::string line;
        while (std::getline(marker, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.rfind("role=", 0) == 0) {
                const std::string value = TrimAscii(line.substr(5));
                if (!value.empty()) {
                    *role = value;
                }
                break;
            }
        }
    }
    projectRoot = directory;
    return PackagedPlayerStatus::Ready;
}

bool HasPackagedOutput(const fs::path& projectRoot, PackagePlatform targetPlatform) {
    if (projectRoot.empty()) {
        return false;
    }
    return !ResolvePackagedClientDir(projectRoot, targetPlatform).empty();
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
                        ? Tr("尚未打包 Web 版本")
                        : Tr("尚未打包 Windows 版本"));
    }
    std::error_code ec;
    const fs::path launchDir = fs::absolute(
        ResolvePackagedClientDir(projectRoot, targetPlatform), ec);
    if (launchDir.empty() || ec) {
        return fail(Tr("无法解析打包目录"));
    }
    if (targetPlatform == PackagePlatform::Web) {
        const fs::path index = launchDir / L"index.html";
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", index.c_str(), nullptr,
                                               launchDir.c_str(), SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32) {
            return fail(Tr("无法打开浏览器运行 Web 版本"));
        }
        return true;
    }
    const std::string packageName = PackageProjectDisplayName(projectRoot);
    const fs::path exePath = launchDir / platform::Utf8ToWide(packageName + ".exe");
    std::wstring commandLine = L"\"" + exePath.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        launchDir.c_str(), &startup, &process)) {
        return fail(Tr("无法启动打包后的程序"));
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

bool HasPackagedServerOutput(const fs::path& projectRoot) {
    if (projectRoot.empty()) {
        return false;
    }
    return !ResolvePackagedServerDir(projectRoot).empty();
}

bool RunPackagedServerOutput(const fs::path& projectRoot, std::string* error) {
    const auto fail = [&](const std::string& text) {
        if (error) {
            *error = text;
        }
        return false;
    };
    std::error_code ec;
    const fs::path serverDir = fs::absolute(ResolvePackagedServerDir(projectRoot), ec);
    if (serverDir.empty() || ec) {
        return fail(Tr("尚未打包服务器版本"));
    }
    const std::string packageName = PackageProjectDisplayName(projectRoot);
    const fs::path exePath = serverDir / platform::Utf8ToWide(packageName + ".exe");
    std::wstring commandLine = L"\"" + exePath.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    // The dedicated server is a visible desktop window; do not pass SW_HIDE.
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        serverDir.c_str(), &startup, &process)) {
        return fail(Tr("无法启动打包后的服务器程序"));
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

} // namespace intro
