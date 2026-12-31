#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace intro {

// Shared project.intro scene-list helpers. The project's default scene is
// always part of its included scenes; only included scenes are shipped and
// accepted by the runtime scene-switch API.
bool IsProjectSceneFilePath(const std::filesystem::path& path);

// Stores paths inside the project relative to `projectRoot` with '/' separators.
// Paths outside the project stay absolute.
std::string ProjectSceneFileReference(const std::filesystem::path& projectRoot,
                                      const std::filesystem::path& scenePath);

std::filesystem::path ProjectScenePathFromReference(const std::filesystem::path& projectRoot,
                                                     const std::string& reference);

// All existing .iscene files under the project, oldest-created first.
std::vector<std::filesystem::path> ListProjectSceneFiles(const std::filesystem::path& projectRoot);

struct ProjectSceneList {
    std::filesystem::path defaultScene;
    std::vector<std::filesystem::path> includedScenes;
};

// Reads project.intro without modifying it. Missing defaultScene falls back to
// the oldest existing scene; for older projects without "includedScenes" all
// existing project scenes are included, and the default is always included.
ProjectSceneList LoadProjectSceneList(const std::filesystem::path& projectRoot);

// Updates only defaultScene / includedScenes in project.intro (preserving all
// other metadata), always ensuring the default scene is present in the list.
bool SaveProjectSceneList(const std::filesystem::path& projectRoot,
                          const std::filesystem::path& defaultScene,
                          const std::vector<std::filesystem::path>& includedScenes,
                          std::string* error = nullptr);

bool SameProjectScenePath(const std::filesystem::path& a, const std::filesystem::path& b);
int FindProjectSceneIndex(const std::vector<std::filesystem::path>& scenes,
                          const std::filesystem::path& path);
bool ProjectSceneListContains(const std::vector<std::filesystem::path>& scenes,
                              const std::filesystem::path& path);

} // namespace intro