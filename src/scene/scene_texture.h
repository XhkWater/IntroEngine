#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/common.h"

namespace intro {

struct SceneMeshRenderer;

// An immutable RGBA8 image used as a Mesh Renderer albedo texture. Rows are
// stored top-to-bottom; colour channels are sRGB bytes, matching materialColor.
// Renderers share textures through shared_ptr so undo snapshots and copy /
// paste stay cheap even for large images.
struct SceneTexture {
    std::string name;
    std::string builtinId; // non-empty for generated built-in textures
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
    // Lazily filled by the scene serializer. Imported pixels are immutable,
    // so the embedded PNG text can be reused across undo snapshots / saves.
    mutable std::string cachedPngBase64;

    bool Valid() const {
        return width > 0 && height > 0 &&
               rgba.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    }
};

using SceneTexturePtr = std::shared_ptr<const SceneTexture>;

// Built-in procedural textures. Their pixels are generated once per process;
// scenes only store the builtin id, so files stay small and deterministic.
const std::vector<std::string>& BuiltinSceneTextureIds();
const char* BuiltinSceneTextureName(const std::string& id);
SceneTexturePtr MakeBuiltinSceneTexture(const std::string& id);
const char* BuiltinSceneTextureLabel(const SceneTexturePtr& texture);

// Builds a texture from caller-owned RGBA8 pixels.
SceneTexturePtr MakeSceneTextureFromRGBA(std::string name, uint32_t width, uint32_t height,
                                         std::vector<uint8_t> rgba);

// Imports PNG / JPEG / BMP / GIF / TIFF through Windows Imaging Component.
// The image is converted to RGBA8; images above 4096 px on either side are
// rejected so one file cannot exhaust memory. `error` receives a localized
// message on failure.
SceneTexturePtr LoadSceneTextureFile(const std::filesystem::path& path, std::string& error);

// Portable PNG encoding / decoding used to embed imported textures in .iscene.
bool EncodeSceneTexturePng(const SceneTexture& texture, std::vector<uint8_t>& png,
                           std::string& error);
SceneTexturePtr DecodeSceneTexturePng(const uint8_t* data, size_t size, std::string& error);
std::string EncodeSceneTextureBase64(const SceneTexture& texture, std::string& error);
SceneTexturePtr DecodeSceneTextureBase64(const std::string& base64, const std::string& name,
                                         std::string& error);

// Bilinear sample. u/v are in texture space (0,0 bottom-left, 1,1 top-right).
// `repeat` wraps tiled coordinates; otherwise coordinates clamp to the edge.
Vec3 SampleSceneTexture(const SceneTexture& texture, float u, float v, bool repeat);

// Blender-style Mapping node applied to mesh UVs before sampling:
// rotate around (0.5, 0.5), scale, then translate by uvOffset.
Vec2 TransformMeshRendererUV(const SceneMeshRenderer& renderer, const Vec2& uv);

// Parses #RRGGBB into an sRGB Vec3 (reuses the inspector's colour format).
bool ParseSceneTextureHexColor(const std::string& text, Vec3& color);

} // namespace intro
