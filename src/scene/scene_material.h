#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/common.h"
#include "scene/scene.h"
#include "scene/scene_texture.h"

namespace intro {

// Runtime material sampled by the scene viewport. It is either evaluated from
// the node graph on the GPU ("realtime") or loaded from the PNGs written by the
// material editor's bake tab ("baked"). Both paths produce the same maps, so
// switching Mesh Renderer -> Mode only changes where the maps come from.
struct SceneMaterialRuntime {
    bool valid = false;
    bool realtimeFallback = false;
    SceneMaterialMode mode = SceneMaterialMode::Realtime;
    std::string sourcePath;   // resolved material file, UTF-8
    std::string displayName;  // file name shown in the inspector
    std::string status;       // localized short status for the inspector
    SceneTexturePtr baseColor; // sRGB RGBA8, sampled as the albedo
    SceneTexturePtr roughness; // linear RGBA8 (gray in RGB)
    SceneTexturePtr metallic;  // linear RGBA8 (gray in RGB)
    SceneTexturePtr emission;  // sRGB RGBA8, already multiplied by strength
    float averageRoughness = 0.5f;
    float averageMetallic = 0.0f;
    float smoothness = 0.5f;
    float averageBaseColor[3]{0.62f, 0.64f, 0.68f};
    float emissionAverage[3]{0.0f, 0.0f, 0.0f};
    bool hasRoughnessMap = false;
    bool hasMetallicMap = false;
    bool hasEmissionMap = false;

    // Small representative maps used for UI swatches / tests.
    int width() const { return baseColor ? static_cast<int>(baseColor->width) : 0; }
    int height() const { return baseColor ? static_cast<int>(baseColor->height) : 0; }
};

using SceneMaterialRuntimePtr = std::shared_ptr<const SceneMaterialRuntime>;

// Removes surrounding whitespace from a user-entered material file name.
std::string TrimSceneMaterialFile(const std::string& text);
// Applies the implicit ".imaterial" suffix and resolves relative paths from
// projectRoot (any project folder is allowed). Returns an empty path for empty
// / unsafe input.
std::filesystem::path ResolveSceneMaterialPath(const std::filesystem::path& projectRoot,
                                               const std::string& materialFile);
// "forge_copper.imaterial" -> "forge_copper" (prefix of the baked PNGs).
std::string SceneMaterialFileStem(const std::string& materialFile);
// Directory holding the baked maps of the project (<projectRoot>/Textures/Baked).
std::filesystem::path SceneMaterialBakeDirectory(const std::filesystem::path& projectRoot);
// One baked map:
//   0 BaseColor, 1 Roughness, 2 Metallic, 3 Normal, 4 Height, 5 Emission.
std::filesystem::path SceneMaterialBakedMapPath(const std::filesystem::path& projectRoot,
                                                const std::string& materialFile, int mapIndex);

// Returns a cached runtime for a Mesh Renderer's material. Realtime entries are
// re-evaluated automatically when the material file changes (mtime / size);
// baked entries are reloaded when one of their PNGs changes. Missing or invalid
// materials return a valid=false runtime with a localized status and never throw.
SceneMaterialRuntimePtr AcquireSceneMaterialRuntime(const std::filesystem::path& projectRoot,
                                                    const std::string& materialFile,
                                                    SceneMaterialMode mode);

// Drops all cached evaluations. Used by tests and when switching projects.
void ClearSceneMaterialCache();

const char* SceneMaterialModeLabel(SceneMaterialMode mode);
bool ParseSceneMaterialModeName(const std::string& text, SceneMaterialMode& out);
const char* SceneMaterialModeName(SceneMaterialMode mode);

} // namespace intro
