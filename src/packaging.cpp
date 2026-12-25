#include "packaging.h"

#include "common.h"
#include "log.h"
#include "platform.h"
#include "scene.h"
#include "scripting.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <system_error>
#include <vector>

#include <windows.h>

namespace intro {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

constexpr char kArchiveMagic[4] = {'I', 'E', 'P', 'K'};
constexpr std::uint32_t kArchiveVersion = 1;
constexpr char kFooterMagic[8] = {'I', 'E', 'P', 'K', 'G', '0', '0', '1'};
constexpr std::uint64_t kFooterSize = 16; // payload size (u64) + magic (8)

struct ArchiveEntry {
    std::string relative;
    fs::path absolute;
    std::uint64_t size = 0;
};

void AppendU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
    }
}

void AppendU64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
    }
}

bool ReadU32(const std::uint8_t* data, std::size_t size, std::size_t& at, std::uint32_t& value) {
    if (at > size || size - at < 4) {
        return false;
    }
    value = 0;
    for (int i = 0; i < 4; ++i) {
        value |= static_cast<std::uint32_t>(data[at + i]) << (8 * i);
    }
    at += 4;
    return true;
}

bool ReadU64(const std::uint8_t* data, std::size_t size, std::size_t& at, std::uint64_t& value) {
    if (at > size || size - at < 8) {
        return false;
    }
    value = 0;
    for (int i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(data[at + i]) << (8 * i);
    }
    at += 8;
    return true;
}

bool ReadFileBytes(const fs::path& path, std::vector<std::uint8_t>& out, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "无法读取文件：" + platform::PathToUtf8(path);
        return false;
    }
    input.seekg(0, std::ios::end);
    const std::streamoff end = input.tellg();
    if (end < 0) {
        error = "无法确定文件大小：" + platform::PathToUtf8(path);
        return false;
    }
    input.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(end));
    if (!out.empty()) {
        input.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
        if (static_cast<std::size_t>(input.gcount()) != out.size()) {
            error = "读取文件不完整：" + platform::PathToUtf8(path);
            return false;
        }
    }
    return true;
}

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

std::string HashHex(std::uint64_t value) {
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%016llx",
                  static_cast<unsigned long long>(value));
    return buffer;
}

std::uint64_t Fnv1a64(const std::uint8_t* data, std::size_t size) {
    std::uint64_t hash = 1469598103934665603ull;
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

bool ParseArchiveHeader(const std::vector<std::uint8_t>& payload, std::string& name,
                        std::uint32_t& fileCount, std::size_t& at) {
    at = 0;
    if (payload.size() < 12 || std::memcmp(payload.data(), kArchiveMagic, 4) != 0) {
        return false;
    }
    at = 4;
    std::uint32_t version = 0;
    std::uint32_t nameLength = 0;
    if (!ReadU32(payload.data(), payload.size(), at, version) || version != kArchiveVersion) {
        return false;
    }
    if (!ReadU32(payload.data(), payload.size(), at, nameLength) || nameLength > 1024 ||
        payload.size() - at < nameLength) {
        return false;
    }
    name.assign(reinterpret_cast<const char*>(payload.data() + at), nameLength);
    at += nameLength;
    if (!ReadU32(payload.data(), payload.size(), at, fileCount) || fileCount > 1000000) {
        return false;
    }
    return true;
}

bool IsSafeRelativeArchivePath(const std::string& raw) {
    if (raw.empty() || raw.size() > 4096) {
        return false;
    }
    if (raw.front() == '/' || raw.front() == '\\') {
        return false;
    }
    std::string text = raw;
    for (char& c : text) {
        if (c == '\\') {
            c = '/';
        }
    }
    if (text.size() >= 2 && text[1] == ':') {
        return false;
    }
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t slash = text.find('/', start);
        const std::string part =
            text.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        for (unsigned char c : part) {
            if (c < 0x20 || c == ':' || c == '<' || c == '>' || c == '"' || c == '|' ||
                c == '?' || c == '*') {
                return false;
            }
        }
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    return true;
}

} // namespace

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

fs::path PackageOutputDirectory(const fs::path& projectRoot) {
    return fs::absolute(projectRoot).lexically_normal() / L"build";
}

PackageResult PackageProject(const fs::path& projectRootIn,
                             const fs::path& playerExePathIn,
                             const std::function<void(const std::string&)>& progress) {
    PackageResult result;
    const auto report = [&](const std::string& text) {
        result.messages.push_back(text);
        if (progress) {
            progress(text);
        }
        LogInfo("Package: %s", text.c_str());
    };
    const auto fail = [&](const std::string& text) {
        result.success = false;
        result.summary = "打包失败：" + text;
        report("[错误] " + text);
        return result;
    };

    std::error_code ec;
    const fs::path projectRoot = fs::absolute(projectRootIn, ec).lexically_normal();
    if (ec || !fs::is_directory(projectRoot, ec)) {
        return fail("项目文件夹不存在");
    }
    if (!fs::is_regular_file(projectRoot / L"project.intro", ec)) {
        return fail("项目缺少 project.intro，无法打包");
    }

    const std::string packageName = PackageProjectDisplayName(projectRoot);
    report("项目：" + packageName);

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

    // --- Script library (static CRT, bundled into the archive) ---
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
    const fs::path scriptDll = ScriptLibraryPath(projectRoot);
    if (!fs::is_regular_file(scriptDll, ec)) {
        return fail("脚本编译成功但没有生成 .intro_build/IntroScripts.dll");
    }

    // --- Collect files (top-level build outputs and caches are excluded) ---
    std::vector<ArchiveEntry> entries;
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
            ArchiveEntry archiveEntry;
            archiveEntry.relative = relative;
            archiveEntry.absolute = entry.path();
            archiveEntry.size = entry.file_size(entryEc);
            entries.push_back(std::move(archiveEntry));
        }
        it.increment(ec);
        if (ec) {
            return fail("遍历项目文件夹失败：" + ec.message());
        }
    }

    constexpr const char* kScriptRelative = ".intro_build/IntroScripts.dll";
    const bool scriptListed =
        std::any_of(entries.begin(), entries.end(), [](const ArchiveEntry& entry) {
            return entry.relative == kScriptRelative;
        });
    if (!scriptListed) {
        ArchiveEntry scriptEntry;
        scriptEntry.relative = kScriptRelative;
        scriptEntry.absolute = scriptDll;
        scriptEntry.size = fs::file_size(scriptDll, ec);
        entries.push_back(std::move(scriptEntry));
    }
    std::sort(entries.begin(), entries.end(),
              [](const ArchiveEntry& a, const ArchiveEntry& b) {
                  return a.relative < b.relative;
              });
    result.fileCount = entries.size();

    // --- Build archive in memory ---
    std::vector<std::uint8_t> payload;
    payload.reserve(64 + 40 * entries.size());
    payload.insert(payload.end(), kArchiveMagic, kArchiveMagic + 4);
    AppendU32(payload, kArchiveVersion);
    AppendU32(payload, static_cast<std::uint32_t>(packageName.size()));
    payload.insert(payload.end(), packageName.begin(), packageName.end());
    AppendU32(payload, static_cast<std::uint32_t>(entries.size()));
    for (const ArchiveEntry& entry : entries) {
        std::vector<std::uint8_t> bytes;
        std::string readError;
        if (!ReadFileBytes(entry.absolute, bytes, readError)) {
            return fail(readError);
        }
        AppendU32(payload, static_cast<std::uint32_t>(entry.relative.size()));
        payload.insert(payload.end(), entry.relative.begin(), entry.relative.end());
        AppendU64(payload, static_cast<std::uint64_t>(bytes.size()));
        payload.insert(payload.end(), bytes.begin(), bytes.end());
    }
    result.payloadBytes = payload.size();

    report("正在写入 build\\" + packageName + ".exe…");
    fs::path playerExe = playerExePathIn;
    if (playerExe.empty()) {
        wchar_t modulePath[32768]{};
        const DWORD length = GetModuleFileNameW(nullptr, modulePath, 32768);
        if (length == 0 || length >= 32768) {
            return fail("无法取得引擎可执行文件路径");
        }
        playerExe = fs::path(modulePath);
    }
    std::vector<std::uint8_t> executable;
    std::string readError;
    if (!ReadFileBytes(playerExe, executable, readError)) {
        return fail("无法读取引擎可执行文件");
    }
    if (executable.size() < 2 || executable[0] != 'M' || executable[1] != 'Z') {
        return fail("引擎可执行文件格式无效");
    }

    const fs::path buildDir = projectRoot / L"build";
    fs::create_directories(buildDir, ec);
    if (ec) {
        return fail("无法创建 build 文件夹：" + ec.message());
    }
    const fs::path outputPath = buildDir / platform::Utf8ToWide(packageName + ".exe");
    const fs::path tempPath = buildDir / platform::Utf8ToWide(packageName + ".exe.tmp");
    {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            return fail("无法写入 build 文件夹（请检查权限，或目标 exe 是否正在运行）");
        }
        out.write(reinterpret_cast<const char*>(executable.data()),
                  static_cast<std::streamsize>(executable.size()));
        out.write(reinterpret_cast<const char*>(payload.data()),
                  static_cast<std::streamsize>(payload.size()));
        std::vector<std::uint8_t> footer;
        AppendU64(footer, static_cast<std::uint64_t>(payload.size()));
        footer.insert(footer.end(), kFooterMagic, kFooterMagic + 8);
        out.write(reinterpret_cast<const char*>(footer.data()),
                  static_cast<std::streamsize>(footer.size()));
        out.flush();
        if (!out) {
            out.close();
            fs::remove(tempPath, ec);
            return fail("写入打包文件失败（请检查磁盘空间与权限）");
        }
    }
    if (!MoveFileExW(tempPath.c_str(), outputPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD moveError = GetLastError();
        fs::remove(tempPath, ec);
        if (moveError == ERROR_SHARING_VIOLATION || moveError == ERROR_ACCESS_DENIED ||
            moveError == ERROR_LOCK_VIOLATION) {
            return fail("无法覆盖 build\\" + packageName +
                        ".exe：文件正在运行或被占用，请先关闭它");
        }
        return fail("无法写入 build\\" + packageName + ".exe（Win32 错误 " +
                    std::to_string(static_cast<unsigned long>(moveError)) + "）");
    }

    result.success = true;
    result.outputPath = outputPath;
    result.summary = "打包成功：build\\" + packageName + ".exe";
    report("[信息] 打包完成，已写入 build\\" + packageName + ".exe（" +
           std::to_string(result.fileCount) + " 个文件）");
    return result;
}

fs::path EmbeddedPackageBaseDirectory() {
    wchar_t overridePath[32768]{};
    const DWORD overrideLength =
        GetEnvironmentVariableW(L"INTRO_PACKAGE_EXTRACT_ROOT", overridePath, 32768);
    if (overrideLength > 0 && overrideLength < 32768) {
        return fs::path(overridePath);
    }
    wchar_t localAppData[32768]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, 32768);
    fs::path base;
    if (length > 0 && length < 32768) {
        base = fs::path(localAppData);
    } else {
        std::error_code ec;
        base = fs::temp_directory_path(ec);
    }
    return base / L"IntroEngine" / L"packaged";
}

EmbeddedPackageStatus ExtractEmbeddedPackage(const fs::path& exePathIn,
                                             fs::path& extractedRoot, std::string& error) {
    extractedRoot.clear();
    error.clear();
    std::error_code ec;
    const fs::path exePath = exePathIn;
    const std::uintmax_t fileSize = fs::file_size(exePath, ec);
    if (ec || fileSize < kFooterSize) {
        return EmbeddedPackageStatus::None;
    }

    std::uint64_t payloadSize = 0;
    {
        std::ifstream input(exePath, std::ios::binary);
        if (!input) {
            return EmbeddedPackageStatus::None;
        }
        input.seekg(static_cast<std::streamoff>(fileSize - kFooterSize), std::ios::beg);
        std::uint8_t footer[kFooterSize]{};
        input.read(reinterpret_cast<char*>(footer), kFooterSize);
        if (static_cast<std::size_t>(input.gcount()) != kFooterSize ||
            std::memcmp(footer + 8, kFooterMagic, 8) != 0) {
            return EmbeddedPackageStatus::None;
        }
        for (int i = 0; i < 8; ++i) {
            payloadSize |= static_cast<std::uint64_t>(footer[i]) << (8 * i);
        }
    }

    const std::uint64_t payloadEnd = static_cast<std::uint64_t>(fileSize) - kFooterSize;
    if (payloadSize == 0 || payloadSize > payloadEnd ||
        payloadSize > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        error = "内嵌打包数据大小无效，文件可能已损坏";
        return EmbeddedPackageStatus::Error;
    }
    const std::uint64_t payloadOffset = payloadEnd - payloadSize;

    std::vector<std::uint8_t> payload(static_cast<std::size_t>(payloadSize));
    {
        std::ifstream input(exePath, std::ios::binary);
        if (!input) {
            error = "无法打开程序文件读取内嵌数据";
            return EmbeddedPackageStatus::Error;
        }
        input.seekg(static_cast<std::streamoff>(payloadOffset), std::ios::beg);
        input.read(reinterpret_cast<char*>(payload.data()),
                   static_cast<std::streamsize>(payload.size()));
        if (static_cast<std::size_t>(input.gcount()) != payload.size()) {
            error = "读取内嵌打包数据失败";
            return EmbeddedPackageStatus::Error;
        }
    }

    std::string packageName;
    std::uint32_t fileCount = 0;
    std::size_t at = 0;
    if (!ParseArchiveHeader(payload, packageName, fileCount, at)) {
        error = "内嵌打包数据格式无效，文件可能已损坏";
        return EmbeddedPackageStatus::Error;
    }
    const std::string safeName = SanitizeFileComponent(packageName, "IntroProject");

    const std::string hash = HashHex(Fnv1a64(payload.data(), payload.size()));
    const fs::path cacheDir = EmbeddedPackageBaseDirectory() / platform::Utf8ToWide(hash);
    const fs::path root = cacheDir / platform::Utf8ToWide(safeName);
    const fs::path markerPath = cacheDir / L".intro_package";
    const std::string markerText = hash + "\n" + safeName + "\n";

    // Fast path: a previous launch of the same payload already extracted it.
    {
        std::ifstream marker(markerPath, std::ios::binary);
        if (marker) {
            std::ostringstream buffer;
            buffer << marker.rdbuf();
            if (buffer.str() == markerText &&
                fs::is_regular_file(root / L"project.intro", ec) &&
                fs::is_regular_file(root / L".intro_build" / L"IntroScripts.dll", ec)) {
                extractedRoot = root;
                return EmbeddedPackageStatus::Ready;
            }
        }
    }

    fs::remove_all(cacheDir, ec);
    ec.clear();
    fs::create_directories(root, ec);
    if (ec) {
        error = "无法创建解包目录：" + platform::PathToUtf8(cacheDir) + "（" + ec.message() + "）";
        return EmbeddedPackageStatus::Error;
    }

    const auto failExtract = [&](const std::string& text) {
        error = text;
        std::error_code cleanupEc;
        fs::remove_all(cacheDir, cleanupEc);
        return EmbeddedPackageStatus::Error;
    };

    for (std::uint32_t i = 0; i < fileCount; ++i) {
        std::uint32_t pathLength = 0;
        std::uint64_t dataSize = 0;
        if (!ReadU32(payload.data(), payload.size(), at, pathLength) || pathLength == 0 ||
            pathLength > 4096 || payload.size() - at < pathLength) {
            return failExtract("内嵌打包数据已损坏（文件表不完整）");
        }
        const std::string relative(reinterpret_cast<const char*>(payload.data() + at),
                                   pathLength);
        at += pathLength;
        if (!ReadU64(payload.data(), payload.size(), at, dataSize) ||
            dataSize > payload.size() - at) {
            return failExtract("内嵌打包数据已损坏（文件 “" + relative + "” 不完整）");
        }
        if (!IsSafeRelativeArchivePath(relative)) {
            return failExtract("内嵌打包数据包含非法路径：" + relative);
        }
        std::string normalized = relative;
        for (char& c : normalized) {
            if (c == '\\') {
                c = '/';
            }
        }
        const fs::path target = root / platform::Utf8ToWide(normalized);
        std::error_code pathEc;
        fs::create_directories(target.parent_path(), pathEc);
        if (pathEc) {
            return failExtract("无法创建解包目录：" + platform::PathToUtf8(target.parent_path()));
        }
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) {
            return failExtract("无法写入解包文件：" + platform::PathToUtf8(target));
        }
        if (dataSize > 0) {
            out.write(reinterpret_cast<const char*>(payload.data() + at),
                      static_cast<std::streamsize>(dataSize));
        }
        at += static_cast<std::size_t>(dataSize);
        out.flush();
        if (!out) {
            return failExtract("写入解包文件失败：" + platform::PathToUtf8(target));
        }
    }
    if (at != payload.size()) {
        return failExtract("内嵌打包数据末尾有多余内容，文件可能已损坏");
    }

    {
        std::ofstream marker(markerPath, std::ios::binary | std::ios::trunc);
        marker << markerText;
        marker.flush();
        if (!marker) {
            return failExtract("无法写入解包标记文件");
        }
    }
    extractedRoot = root;
    return EmbeddedPackageStatus::Ready;
}

} // namespace intro
