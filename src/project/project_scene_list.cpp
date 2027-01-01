#include "project/project_scene_list.h"

#include "core/common.h"
#include "core/log.h"
#include "core/i18n.h"
#include "core/platform.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <system_error>

#include <windows.h>

namespace intro {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

std::string LowerAsciiText(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

fs::path AbsoluteNormal(const fs::path& path) {
    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec) {
        absolute = path;
    }
    return absolute.lexically_normal();
}

bool IsInsideRoot(const fs::path& root, const fs::path& path) {
    const fs::path relative = AbsoluteNormal(path).lexically_relative(AbsoluteNormal(root));
    if (relative.empty() || relative.is_absolute() || relative.has_root_name()) {
        return false;
    }
    const auto first = relative.begin();
    return first == relative.end() || *first != L"..";
}

// Exported build output can contain packaged copies of every scene. Those
// copies are generated artefacts, never project scenes to include or package.
bool IsUnderBuildDirectory(const fs::path& root, const fs::path& path) {
    const fs::path relative = AbsoluteNormal(path).lexically_relative(AbsoluteNormal(root));
    if (relative.empty() || relative.is_absolute() || relative.has_root_name()) {
        return false;
    }
    const auto first = relative.begin();
    return first != relative.end() &&
           LowerAsciiText(platform::PathToUtf8(*first)) == "build";
}

bool IsExistingSceneAt(const fs::path& root, const fs::path& path) {
    std::error_code ec;
    return IsInsideRoot(root, path) && !IsUnderBuildDirectory(root, path) &&
           IsProjectSceneFilePath(path) && fs::is_regular_file(path, ec);
}

std::string PathKey(const fs::path& path) {
    std::string key = platform::PathToUtf8(AbsoluteNormal(path));
    for (char& c : key) {
        if (c == '\\') {
            c = '/';
        }
    }
    return LowerAsciiText(key);
}

uint64_t SceneFileOrderTime(const fs::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
        const uint64_t created =
            (static_cast<uint64_t>(info.ftCreationTime.dwHighDateTime) << 32) |
            static_cast<uint64_t>(info.ftCreationTime.dwLowDateTime);
        if (created != 0) {
            return created;
        }
    }
    std::error_code ec;
    const auto time = fs::last_write_time(path, ec);
    if (ec) {
        return 0;
    }
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());
}

fs::path ResolveStoredScene(const fs::path& root, const std::string& stored) {
    fs::path path = platform::PathFromUtf8(stored);
    if (path.is_relative()) {
        path = root / path;
    }
    return AbsoluteNormal(path);
}

} // namespace

bool IsProjectSceneFilePath(const fs::path& path) {
    std::string extension = platform::PathToUtf8(path.extension());
    return LowerAsciiText(std::move(extension)) == ".iscene";
}

std::string ProjectSceneFileReference(const fs::path& projectRoot, const fs::path& scenePath) {
    fs::path stored = AbsoluteNormal(scenePath);
    if (IsInsideRoot(projectRoot, scenePath)) {
        stored = stored.lexically_relative(AbsoluteNormal(projectRoot));
    }
    std::string text = platform::PathToUtf8(stored);
    for (char& c : text) {
        if (c == '\\') {
            c = '/';
        }
    }
    return text;
}

fs::path ProjectScenePathFromReference(const fs::path& projectRoot, const std::string& reference) {
    fs::path path = platform::PathFromUtf8(reference);
    if (path.is_relative()) {
        path = AbsoluteNormal(projectRoot) / path;
    }
    return AbsoluteNormal(path);
}

std::vector<fs::path> ListProjectSceneFiles(const fs::path& projectRoot) {
    std::vector<fs::path> scenes;
    if (projectRoot.empty()) {
        return scenes;
    }
    std::error_code ec;
    fs::recursive_directory_iterator it(projectRoot, fs::directory_options::skip_permission_denied,
                                        ec);
    const fs::recursive_directory_iterator end;
    if (!ec) {
        while (it != end) {
            std::error_code entryEc;
            const fs::directory_entry& entry = *it;
            if (IsUnderBuildDirectory(projectRoot, entry.path())) {
                if (entry.is_directory(entryEc)) {
                    it.disable_recursion_pending();
                }
            } else if (entry.is_regular_file(entryEc) &&
                       IsProjectSceneFilePath(entry.path())) {
                scenes.push_back(AbsoluteNormal(entry.path()));
            }
            it.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    std::sort(scenes.begin(), scenes.end(), [](const fs::path& a, const fs::path& b) {
        const uint64_t timeA = SceneFileOrderTime(a);
        const uint64_t timeB = SceneFileOrderTime(b);
        if (timeA != timeB) {
            return timeA < timeB;
        }
        return platform::PathToUtf8(a) < platform::PathToUtf8(b);
    });
    return scenes;
}

bool SameProjectScenePath(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    const bool existsA = fs::exists(a, ec);
    ec.clear();
    const bool existsB = fs::exists(b, ec);
    if (existsA && existsB) {
        ec.clear();
        const bool equivalent = fs::equivalent(a, b, ec);
        if (!ec) {
            return equivalent;
        }
    }
    return PathKey(a) == PathKey(b);
}

int FindProjectSceneIndex(const std::vector<fs::path>& scenes, const fs::path& path) {
    for (size_t i = 0; i < scenes.size(); ++i) {
        if (SameProjectScenePath(scenes[i], path)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool ProjectSceneListContains(const std::vector<fs::path>& scenes, const fs::path& path) {
    return FindProjectSceneIndex(scenes, path) >= 0;
}

ProjectSceneList LoadProjectSceneList(const fs::path& projectRootIn) {
    ProjectSceneList result;
    if (projectRootIn.empty()) {
        return result;
    }
    const fs::path root = AbsoluteNormal(projectRootIn);
    const std::vector<fs::path> existing = ListProjectSceneFiles(root);
    json metadata = json::object();
    bool metadataRead = false;
    {
        std::ifstream input(root / L"project.intro", std::ios::binary);
        if (input) {
            try {
                const json parsed = json::parse(input);
                if (parsed.is_object()) {
                    metadata = parsed;
                    metadataRead = true;
                }
            } catch (...) {
            }
        }
    }

    // Default scene: stored value, then Main.iscene for older projects whose
    // stored value vanished, then the oldest existing scene.
    if (metadata.contains("defaultScene") && metadata["defaultScene"].is_string()) {
        const fs::path stored =
            ResolveStoredScene(root, metadata["defaultScene"].get<std::string>());
        if (IsExistingSceneAt(root, stored)) {
            result.defaultScene = stored;
        }
    }
    if (result.defaultScene.empty()) {
        const fs::path mainScene = root / L"Assets" / L"Scenes" / L"Main.iscene";
        if (IsExistingSceneAt(root, mainScene)) {
            result.defaultScene = AbsoluteNormal(mainScene);
        }
    }
    if (result.defaultScene.empty() && !existing.empty()) {
        result.defaultScene = existing.front();
    }

    bool hasExplicitList = false;
    if (metadataRead && metadata.contains("includedScenes") &&
        metadata["includedScenes"].is_array()) {
        hasExplicitList = true;
        for (const auto& item : metadata["includedScenes"]) {
            if (!item.is_string()) {
                continue;
            }
            const fs::path resolved = ResolveStoredScene(root, item.get<std::string>());
            if (IsExistingSceneAt(root, resolved) &&
                !ProjectSceneListContains(result.includedScenes, resolved)) {
                result.includedScenes.push_back(resolved);
            }
        }
    }
    if (!hasExplicitList) {
        // Projects created before this setting existed keep all of their
        // scenes included, matching the old package-everything behaviour.
        result.includedScenes = existing;
    }
    if (!result.defaultScene.empty() &&
        !ProjectSceneListContains(result.includedScenes, result.defaultScene)) {
        result.includedScenes.insert(result.includedScenes.begin(), result.defaultScene);
    }
    return result;
}

bool SaveProjectSceneList(const fs::path& projectRootIn, const fs::path& defaultSceneIn,
                          const std::vector<fs::path>& includedScenes, std::string* error) {
    const auto fail = [&](const std::string& message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (projectRootIn.empty()) {
        return fail("项目路径无效");
    }
    const fs::path root = AbsoluteNormal(projectRootIn);
    const fs::path defaultScene = AbsoluteNormal(defaultSceneIn);
    if (!IsExistingSceneAt(root, defaultScene)) {
        return fail("默认场景不存在或不在项目内");
    }

    std::vector<fs::path> normalized;
    for (const fs::path& scene : includedScenes) {
        const fs::path absolute = AbsoluteNormal(scene);
        if (!IsExistingSceneAt(root, absolute)) {
            continue;
        }
        if (!ProjectSceneListContains(normalized, absolute)) {
            normalized.push_back(absolute);
        }
    }
    if (!ProjectSceneListContains(normalized, defaultScene)) {
        normalized.insert(normalized.begin(), defaultScene);
    }
    if (normalized.empty()) {
        return fail("至少需要包含默认场景");
    }

    const fs::path metadataPath = root / L"project.intro";
    json metadata = json::object();
    {
        std::ifstream input(metadataPath, std::ios::binary);
        if (input) {
            try {
                const json parsed = json::parse(input);
                if (parsed.is_object()) {
                    metadata = parsed;
                }
            } catch (...) {
            }
        }
    }
    metadata["defaultScene"] = ProjectSceneFileReference(root, defaultScene);
    json array = json::array();
    for (const fs::path& scene : normalized) {
        array.push_back(ProjectSceneFileReference(root, scene));
    }
    metadata["includedScenes"] = std::move(array);

    std::string writeError;
    if (!platform::WriteFileAtomically(metadataPath, metadata.dump(2) + "\n", &writeError)) {
        LogWarn("Could not save project scene list to '%s': %s",
                platform::PathToUtf8(metadataPath).c_str(), writeError.c_str());
        return fail(std::string(Tr("无法写入 project.intro：")) + writeError);
    }
    if (error) {
        error->clear();
    }
    return true;
}

} // namespace intro
