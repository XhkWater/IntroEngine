#include "scene.h"
#include "scene_material.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

namespace intro {
namespace {

using json = nlohmann::json;

constexpr const char* kRootCollectionName = "场景集合";
constexpr const char* kDefaultObjectName = "空物体";
constexpr const char* kDefaultCollectionName = "集合";
constexpr size_t kMaxSceneNameCodepoints = 120;
constexpr size_t kMaxMeshRendererIdCodepoints = 32;

std::string LowerAscii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return value;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    return LowerAscii(a) == LowerAscii(b);
}

std::string TrimWhitespace(const std::string& text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && std::isspace(static_cast<unsigned char>(text[start])) != 0) {
        ++start;
    }
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(start, end - start);
}

bool ValidateSceneName(const std::string& name, std::string& error) {
    if (name.empty()) {
        error = "名称不能为空";
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7F) {
            error = "名称包含无效字符";
            return false;
        }
    }
    size_t count = 0;
    size_t index = 0;
    while (index < name.size()) {
        (void)Utf8Decode(name, index);
        ++count;
    }
    if (count > kMaxSceneNameCodepoints) {
        error = "名称过长";
        return false;
    }
    error.clear();
    return true;
}

// 编号 (Mesh Renderer id): a trimmed, non-empty string of at most 32 Unicode
// characters without control characters. Uniqueness is checked by the caller
// against the other renderers of the same object only.
bool NormalizeMeshRendererId(const std::string& raw, std::string& normalized,
                             std::string& error) {
    normalized = TrimWhitespace(raw);
    if (normalized.empty()) {
        error = "编号不能为空";
        return false;
    }
    for (unsigned char c : normalized) {
        if (c < 0x20 || c == 0x7F) {
            error = "编号不能包含控制字符";
            return false;
        }
    }
    size_t count = 0;
    size_t index = 0;
    while (index < normalized.size()) {
        (void)Utf8Decode(normalized, index);
        ++count;
    }
    if (count > kMaxMeshRendererIdCodepoints) {
        error = "编号不能超过 32 个字符";
        return false;
    }
    error.clear();
    return true;
}

float JsonNumber(const json& value, float fallback) {
    if (!value.is_number()) {
        return fallback;
    }
    const double number = value.get<double>();
    if (!std::isfinite(number)) {
        return fallback;
    }
    const float converted = static_cast<float>(number);
    return std::isfinite(converted) ? converted : fallback;
}

Vec3 ParseVec3(const json& parent, const char* key, const Vec3& fallback) {
    if (!parent.is_object() || !parent.contains(key)) {
        return fallback;
    }
    const json& value = parent[key];
    if (value.is_array() && value.size() >= 3) {
        return {JsonNumber(value[0], fallback.x), JsonNumber(value[1], fallback.y),
                JsonNumber(value[2], fallback.z)};
    }
    if (value.is_object()) {
        return {JsonNumber(value.value("x", json(fallback.x)), fallback.x),
                JsonNumber(value.value("y", json(fallback.y)), fallback.y),
                JsonNumber(value.value("z", json(fallback.z)), fallback.z)};
    }
    return fallback;
}

Vec2 ParseVec2(const json& parent, const char* key, const Vec2& fallback) {
    if (!parent.is_object() || !parent.contains(key)) {
        return fallback;
    }
    const json& value = parent[key];
    if (value.is_array() && value.size() >= 2) {
        return {JsonNumber(value[0], fallback.x), JsonNumber(value[1], fallback.y)};
    }
    if (value.is_object()) {
        return {JsonNumber(value.value("x", json(fallback.x)), fallback.x),
                JsonNumber(value.value("y", json(fallback.y)), fallback.y)};
    }
    return fallback;
}

json Vec3Json(const Vec3& value) {
    return json::array({value.x, value.y, value.z});
}

json SceneTextureToJson(const SceneTexturePtr& texture) {
    if (!texture || !texture->Valid()) {
        return nullptr;
    }
    json data;
    data["name"] = texture->name;
    if (!texture->builtinId.empty()) {
        data["builtin"] = texture->builtinId;
        return data;
    }
    if (texture->cachedPngBase64.empty()) {
        std::string error;
        std::string encoded = EncodeSceneTextureBase64(*texture, error);
        if (encoded.empty()) {
            return nullptr;
        }
        const_cast<SceneTexture*>(texture.get())->cachedPngBase64 = std::move(encoded);
    }
    data["format"] = "png";
    data["data"] = texture->cachedPngBase64;
    return data;
}

SceneTexturePtr SceneTextureFromJson(const json& data) {
    if (!data.is_object()) {
        return nullptr;
    }
    if (data.contains("builtin") && data["builtin"].is_string()) {
        return MakeBuiltinSceneTexture(data["builtin"].get<std::string>());
    }
    if (!data.contains("data") || !data["data"].is_string()) {
        return nullptr;
    }
    const std::string name =
        data.contains("name") && data["name"].is_string() ? data["name"].get<std::string>()
                                                           : std::string("贴图");
    std::string error;
    return DecodeSceneTextureBase64(data["data"].get<std::string>(), name, error);
}

json EditorCameraJson(const SceneEditorCamera& editorCamera) {
    json camera;
    camera["position"] = Vec3Json(editorCamera.position);
    camera["direction"] = Vec3Json(editorCamera.direction);
    camera["distance"] = editorCamera.distance;
    if (editorCamera.hasOrbitAngles) {
        camera["yaw"] = editorCamera.yaw;
        camera["pitch"] = editorCamera.pitch;
    }
    camera["perspective"] = editorCamera.perspective;
    return camera;
}

json Mat4Json(const Mat4& matrix) {
    json values = json::array();
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            values.push_back(matrix.m[row][column]);
        }
    }
    return values;
}

bool ParseMat4(const json& value, Mat4& out) {
    if (value.is_array() && value.size() == 16) {
        Mat4 parsed{};
        for (size_t i = 0; i < 16; ++i) {
            if (!value[i].is_number()) {
                return false;
            }
            const float number = value[i].get<float>();
            if (!std::isfinite(number)) {
                return false;
            }
            parsed.m[i / 4][i % 4] = number;
        }
        out = parsed;
        return true;
    }
    if (value.is_array() && value.size() == 4) {
        Mat4 parsed{};
        for (int row = 0; row < 4; ++row) {
            if (!value[row].is_array() || value[row].size() != 4) {
                return false;
            }
            for (int column = 0; column < 4; ++column) {
                if (!value[row][column].is_number()) {
                    return false;
                }
                const float number = value[row][column].get<float>();
                if (!std::isfinite(number)) {
                    return false;
                }
                parsed.m[row][column] = number;
            }
        }
        out = parsed;
        return true;
    }
    return false;
}

Vec3 Vec3Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Vec3Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Vec3Scale(const Vec3& v, float scale) { return {v.x * scale, v.y * scale, v.z * scale}; }
float Vec3Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Vec3Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float Vec3LengthSquared(const Vec3& v) { return Vec3Dot(v, v); }
float Vec3Length(const Vec3& v) { return std::sqrt(Vec3LengthSquared(v)); }
Vec3 Vec3Normalize(const Vec3& v) {
    const float length = Vec3Length(v);
    return length > 1.0e-12f ? Vec3Scale(v, 1.0f / length) : Vec3{};
}

// Blender's orthogonalize_m4_stable(..., axis = 0, normalize = true): the
// parent's rotation basis with length and shear removed. Translation survives.
Mat4 OrthonormalizeMat4Stable(const Mat4& input) {
    Mat4 result = input;
    // Blender's matrices are column-major, so its R[0..2] are the basis
    // vectors (the columns of our row-major matrix).
    Vec3 c0{input.m[0][0], input.m[1][0], input.m[2][0]};
    Vec3 c1{input.m[0][1], input.m[1][1], input.m[2][1]};
    Vec3 c2{input.m[0][2], input.m[1][2], input.m[2][2]};
    const float c0LenSq = Vec3LengthSquared(c0);
    if (c0LenSq > 0.0f) {
        const Vec3 unit0 = Vec3Scale(c0, 1.0f / std::sqrt(c0LenSq));
        const Vec3 projected1 = Vec3Sub(c1, Vec3Scale(unit0, Vec3Dot(c1, unit0)));
        const Vec3 projected2 = Vec3Sub(c2, Vec3Scale(unit0, Vec3Dot(c2, unit0)));
        c0 = unit0;
        c1 = projected1;
        c2 = projected2;
    }
    Vec3 unit1 = Vec3Normalize(c1);
    Vec3 unit2 = Vec3Normalize(c2);
    const float cosAngle = Vec3Dot(unit1, unit2);
    const float absCos = std::fabs(cosAngle);
    if (absCos > 1.0e-4f && absCos < 1.0f - 1.1920929e-7f) {
        const float angle = std::acos(std::clamp(cosAngle, -1.0f, 1.0f));
        const float targetAngle = angle + (kPi * 0.5f - angle) * 0.5f;
        Vec3 adjusted = Vec3Sub(unit1, Vec3Scale(unit2, cosAngle));
        const float adjustedLength = Vec3Length(adjusted);
        if (adjustedLength > 1.0e-12f) {
            adjusted = Vec3Scale(adjusted, std::sin(targetAngle) / adjustedLength);
            adjusted = Vec3Add(adjusted, Vec3Scale(unit2, std::cos(targetAngle)));
            unit1 = adjusted;
            Vec3 orthogonal = Vec3Cross(Vec3Cross(unit1, unit2), unit1);
            orthogonal = Vec3Normalize(orthogonal);
            if (Vec3LengthSquared(orthogonal) > 0.0f) {
                unit2 = orthogonal;
            }
        }
    }
    result.m[0][0] = c0.x;
    result.m[1][0] = c0.y;
    result.m[2][0] = c0.z;
    result.m[0][1] = unit1.x;
    result.m[1][1] = unit1.y;
    result.m[2][1] = unit1.z;
    result.m[0][2] = unit2.x;
    result.m[1][2] = unit2.y;
    result.m[2][2] = unit2.z;
    result.m[3][0] = 0.0f;
    result.m[3][1] = 0.0f;
    result.m[3][2] = 0.0f;
    result.m[3][3] = 1.0f;
    return result;
}

std::string NumberedName(const std::string& base, int index) {
    char suffix[24]{};
    std::snprintf(suffix, sizeof(suffix), ".%03d", index);
    return base + suffix;
}

int ParseEnumValue(const json& value, const char* const* names, int count, int fallback) {
    if (value.is_number_integer()) {
        const int number = value.get<int>();
        return number >= 0 && number < count ? number : fallback;
    }
    if (value.is_string()) {
        const std::string text = value.get<std::string>();
        for (int i = 0; i < count; ++i) {
            if (EqualsIgnoreCase(text, names[i])) {
                return i;
            }
        }
        // Also accept the compact Unity-style names ("NoShadows").
        std::string compact;
        for (char c : text) {
            if (c != ' ' && c != '_') {
                compact.push_back(c);
            }
        }
        for (int i = 0; i < count; ++i) {
            std::string candidate;
            for (const char* p = names[i]; *p != '\0'; ++p) {
                if (*p != ' ' && *p != '_') {
                    candidate.push_back(*p);
                }
            }
            if (EqualsIgnoreCase(compact, candidate)) {
                return i;
            }
        }
    }
    return fallback;
}

// Restores the canonical component list from the owned data. Transform is
// always exactly one entry at the front; optional components follow in the
// order Mesh, MeshRenderer, Light, Camera when the object actually owns them.
void CanonicalizeComponents(SceneObject& object) {
    object.components.clear();
    object.components.push_back(SceneComponentType::Transform);
    if (object.mesh.has_value()) {
        object.components.push_back(SceneComponentType::Mesh);
    }
    for (size_t i = 0; i < object.meshRenderers.size(); ++i) {
        object.components.push_back(SceneComponentType::MeshRenderer);
    }
    if (object.light.has_value()) {
        object.components.push_back(SceneComponentType::Light);
    }
    if (object.camera.has_value()) {
        object.components.push_back(SceneComponentType::Camera);
    }
}

} // namespace

const char* SceneComponentTypeName(SceneComponentType type) {
    switch (type) {
    case SceneComponentType::Transform:
        return "Transform";
    case SceneComponentType::Mesh:
        return "Mesh";
    case SceneComponentType::MeshRenderer:
        return "MeshRenderer";
    case SceneComponentType::Light:
        return "Light";
    case SceneComponentType::Camera:
        return "Camera";
    }
    return "Transform";
}

const char* SceneComponentDisplayName(SceneComponentType type) {
    switch (type) {
    case SceneComponentType::Transform:
        return "Transform";
    case SceneComponentType::Mesh:
        return "Mesh";
    case SceneComponentType::MeshRenderer:
        return "Mesh Renderer";
    case SceneComponentType::Light:
        return "Light";
    case SceneComponentType::Camera:
        return "Camera";
    }
    return "Transform";
}

std::vector<Vec2> SceneMeshDefaultFaceUVs(const std::vector<Vec3>& vertices,
                                          const std::vector<uint32_t>& polygon) {
    std::vector<Vec2> uvs(polygon.size(), Vec2{0.0f, 0.0f});
    if (polygon.size() < 3) {
        return uvs;
    }
    Vec3 rawNormal{};
    bool valid = true;
    for (size_t i = 0; i < polygon.size(); ++i) {
        if (polygon[i] >= vertices.size()) {
            valid = false;
            break;
        }
        const Vec3& a = vertices[polygon[i]];
        const Vec3& b = vertices[polygon[(i + 1) % polygon.size()]];
        rawNormal.x += (a.y - b.y) * (a.z + b.z);
        rawNormal.y += (a.z - b.z) * (a.x + b.x);
        rawNormal.z += (a.x - b.x) * (a.y + b.y);
    }
    if (!valid) {
        return uvs;
    }
    const float length = std::sqrt(rawNormal.x * rawNormal.x + rawNormal.y * rawNormal.y +
                                   rawNormal.z * rawNormal.z);
    if (!(length > 1.0e-9f)) {
        return uvs;
    }
    const Vec3 normal{rawNormal.x / length, rawNormal.y / length, rawNormal.z / length};
    // Upright per-face box projection: choose a stable up reference, derive a
    // right-handed tangent frame, then normalise this face's bounds to 0..1.
    const Vec3 helper = std::fabs(normal.z) > 0.95f ? Vec3{0.0f, 1.0f, 0.0f}
                                                    : Vec3{0.0f, 0.0f, 1.0f};
    Vec3 right{helper.y * normal.z - helper.z * normal.y,
               helper.z * normal.x - helper.x * normal.z,
               helper.x * normal.y - helper.y * normal.x};
    const float rightLength =
        std::sqrt(right.x * right.x + right.y * right.y + right.z * right.z);
    if (!(rightLength > 1.0e-9f)) {
        return uvs;
    }
    right = {right.x / rightLength, right.y / rightLength, right.z / rightLength};
    const Vec3 up{normal.y * right.z - normal.z * right.y,
                  normal.z * right.x - normal.x * right.z,
                  normal.x * right.y - normal.y * right.x};
    std::vector<float> us(polygon.size(), 0.0f);
    std::vector<float> vs(polygon.size(), 0.0f);
    float minU = std::numeric_limits<float>::infinity();
    float maxU = -std::numeric_limits<float>::infinity();
    float minV = std::numeric_limits<float>::infinity();
    float maxV = -std::numeric_limits<float>::infinity();
    for (size_t i = 0; i < polygon.size(); ++i) {
        const Vec3& p = vertices[polygon[i]];
        us[i] = p.x * right.x + p.y * right.y + p.z * right.z;
        vs[i] = p.x * up.x + p.y * up.y + p.z * up.z;
        minU = std::min(minU, us[i]);
        maxU = std::max(maxU, us[i]);
        minV = std::min(minV, vs[i]);
        maxV = std::max(maxV, vs[i]);
    }
    const float spanU = maxU - minU;
    const float spanV = maxV - minV;
    for (size_t i = 0; i < polygon.size(); ++i) {
        uvs[i] = {spanU > 1.0e-9f ? (us[i] - minU) / spanU : 0.0f,
                  spanV > 1.0e-9f ? (vs[i] - minV) / spanV : 0.0f};
    }
    return uvs;
}

std::vector<std::vector<Vec2>> SceneMeshDefaultUVs(const SceneMesh& mesh) {
    std::vector<std::vector<Vec2>> layer;
    layer.reserve(mesh.polygons.size());
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        layer.push_back(SceneMeshDefaultFaceUVs(mesh.vertices, polygon));
    }
    // Blender's default cube unwrap is a cross-shaped net of six non-
    // overlapping islands, so Material Mode's UV editor opens on a readable
    // layout instead of six identical stacked squares. The net is 4 cells
    // wide and 3 cells tall (cell = 1/4 of the texture, centred vertically).
    static const uint32_t kCubeTopology[6][4] = {
        {0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
        {3, 7, 6, 2}, {0, 4, 7, 3}, {1, 2, 6, 5},
    };
    bool isCubeTopology = mesh.vertices.size() == 8 && mesh.polygons.size() == 6;
    for (size_t p = 0; p < 6 && isCubeTopology; ++p) {
        const std::vector<uint32_t>& polygon = mesh.polygons[p];
        isCubeTopology = polygon.size() == 4;
        for (size_t c = 0; c < 4 && isCubeTopology; ++c) {
            isCubeTopology = polygon[c] == kCubeTopology[p][c];
        }
    }
    if (isCubeTopology) {
        static const int kNetColumn[6] = {1, 1, 0, 2, 3, 1};
        static const int kNetRow[6] = {0, 2, 1, 1, 1, 1};
        constexpr float kCell = 0.25f;
        constexpr float kOriginY = 0.125f;
        for (size_t p = 0; p < 6; ++p) {
            for (Vec2& uv : layer[p]) {
                uv = {static_cast<float>(kNetColumn[p]) * kCell + uv.x * kCell,
                      kOriginY + static_cast<float>(kNetRow[p]) * kCell + uv.y * kCell};
            }
        }
    }
    return layer;
}

bool SceneMeshHasValidUVs(const SceneMesh& mesh) {
    if (mesh.polygonUVs.size() != mesh.polygons.size()) {
        return false;
    }
    for (size_t p = 0; p < mesh.polygons.size(); ++p) {
        if (mesh.polygonUVs[p].size() != mesh.polygons[p].size()) {
            return false;
        }
        for (const Vec2& uv : mesh.polygonUVs[p]) {
            if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
                return false;
            }
        }
    }
    return true;
}

void SceneMeshResetUVs(SceneMesh& mesh) { mesh.polygonUVs = SceneMeshDefaultUVs(mesh); }

void SceneMeshEnsureUVs(SceneMesh& mesh) {
    if (SceneMeshHasValidUVs(mesh)) {
        return;
    }
    const std::vector<std::vector<Vec2>> defaults = SceneMeshDefaultUVs(mesh);
    mesh.polygonUVs.resize(mesh.polygons.size());
    for (size_t p = 0; p < mesh.polygons.size(); ++p) {
        std::vector<Vec2>& uvs = mesh.polygonUVs[p];
        bool valid = uvs.size() == mesh.polygons[p].size();
        if (valid) {
            for (const Vec2& uv : uvs) {
                if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
                    valid = false;
                    break;
                }
            }
        }
        if (!valid) {
            uvs = p < defaults.size() ? defaults[p]
                                      : SceneMeshDefaultFaceUVs(mesh.vertices, mesh.polygons[p]);
        }
    }
}

SceneMesh MakeCubeSceneMesh() {
    SceneMesh mesh;
    // 0..3: bottom ring (Z = -0.5), 4..7: top ring (Z = +0.5), CCW from above.
    mesh.vertices = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f},
        {0.5f, 0.5f, -0.5f},   {-0.5f, 0.5f, -0.5f},
        {-0.5f, -0.5f, 0.5f},  {0.5f, -0.5f, 0.5f},
        {0.5f, 0.5f, 0.5f},    {-0.5f, 0.5f, 0.5f},
    };
    // Blender-style polygon faces: six quads, each a closed CCW corner loop.
    mesh.polygons = {
        {0, 3, 2, 1}, // -Z bottom
        {4, 5, 6, 7}, // +Z top
        {0, 1, 5, 4}, // -Y front
        {3, 7, 6, 2}, // +Y back
        {0, 4, 7, 3}, // -X left
        {1, 2, 6, 5}, // +X right
    };
    SceneMeshResetUVs(mesh);
    return mesh;
}

SceneMesh MakeSphereSceneMesh(int segments, int stacks) {
    segments = std::clamp(segments, 3, 512);
    stacks = std::clamp(stacks, 2, 512);
    SceneMesh mesh;
    constexpr float kRadius = 0.5f;
    const size_t ringCount = static_cast<size_t>(stacks - 1);
    mesh.vertices.reserve(2 + ringCount * static_cast<size_t>(segments));
    // 0: +Z pole, 1: -Z pole, then latitude rings from top to bottom.
    mesh.vertices.push_back({0.0f, 0.0f, kRadius});
    mesh.vertices.push_back({0.0f, 0.0f, -kRadius});
    for (int row = 1; row < stacks; ++row) {
        const float phi = kPi * static_cast<float>(row) / static_cast<float>(stacks);
        const float ringRadius = kRadius * std::sin(phi);
        const float z = kRadius * std::cos(phi);
        for (int column = 0; column < segments; ++column) {
            const float theta = 2.0f * kPi * static_cast<float>(column) /
                                static_cast<float>(segments);
            mesh.vertices.push_back({ringRadius * std::cos(theta),
                                     ringRadius * std::sin(theta), z});
        }
    }
    const size_t triangleCount =
        2 * static_cast<size_t>(segments) * static_cast<size_t>(stacks - 1);
    mesh.polygons.reserve(triangleCount);
    mesh.polygonUVs.reserve(triangleCount);
    const auto ringVertex = [segments](int row, int column) -> uint32_t {
        return static_cast<uint32_t>(2 + row * segments + column);
    };
    const float invSegments = 1.0f / static_cast<float>(segments);
    const float invStacks = 1.0f / static_cast<float>(stacks);
    const auto u = [invSegments](int column) {
        return static_cast<float>(column) * invSegments;
    };
    const auto v = [invStacks](int row) {
        return 1.0f - static_cast<float>(row) * invStacks;
    };
    // Top fan: +Z pole to the first ring, CCW seen from above.
    const float firstRingV = v(1);
    for (int i = 0; i < segments; ++i) {
        const int next = (i + 1) % segments;
        mesh.polygons.push_back({0u, ringVertex(0, i), ringVertex(0, next)});
        mesh.polygonUVs.push_back({{(static_cast<float>(i) + 0.5f) * invSegments, 1.0f},
                                   {u(i), firstRingV}, {u(i + 1), firstRingV}});
    }
    // Latitude bands between neighbouring rings: two CCW triangles per
    // segment. The shared diagonal makes every edge belong to two triangles.
    for (int row = 0; row + 1 < stacks - 1; ++row) {
        const float upperV = v(row + 1);
        const float lowerV = v(row + 2);
        for (int i = 0; i < segments; ++i) {
            const int next = (i + 1) % segments;
            const uint32_t upper = ringVertex(row, i);
            const uint32_t upperNext = ringVertex(row, next);
            const uint32_t lower = ringVertex(row + 1, i);
            const uint32_t lowerNext = ringVertex(row + 1, next);
            mesh.polygons.push_back({upper, lower, lowerNext});
            mesh.polygonUVs.push_back({{u(i), upperV}, {u(i), lowerV}, {u(i + 1), lowerV}});
            mesh.polygons.push_back({upper, lowerNext, upperNext});
            mesh.polygonUVs.push_back({{u(i), upperV}, {u(i + 1), lowerV}, {u(i + 1), upperV}});
        }
    }
    // Bottom fan: -Z pole to the last ring, CCW seen from below.
    const int lastRow = stacks - 2;
    const float lastRingV = v(stacks - 1);
    for (int i = 0; i < segments; ++i) {
        const int next = (i + 1) % segments;
        mesh.polygons.push_back(
            {1u, ringVertex(lastRow, next), ringVertex(lastRow, i)});
        mesh.polygonUVs.push_back({{(static_cast<float>(i) + 0.5f) * invSegments, 0.0f},
                                   {u(i + 1), lastRingV}, {u(i), lastRingV}});
    }
    return mesh;
}

SceneMeshRenderer MakeDefaultSceneMeshRenderer() {
    return SceneMeshRenderer{};
}

std::string SceneObjectUniqueMeshRendererId(const SceneObject& object,
                                            const std::string& preferred) {
    const auto truncateCodepoints = [](const std::string& text, size_t maxCount) {
        size_t index = 0;
        size_t count = 0;
        while (index < text.size() && count < maxCount) {
            index = Utf8NextIndex(text, index);
            ++count;
        }
        return text.substr(0, index);
    };
    const auto taken = [&](const std::string& candidate) {
        for (const SceneMeshRenderer& renderer : object.meshRenderers) {
            if (renderer.id == candidate) {
                return true;
            }
        }
        return false;
    };
    const std::string base = truncateCodepoints(
        preferred.empty() ? std::string("默认") : preferred, kMaxMeshRendererIdCodepoints);
    if (!taken(base)) {
        return base;
    }
    for (int suffix = 2;; ++suffix) {
        const std::string tail = " " + std::to_string(suffix);
        size_t tailCount = 0;
        for (size_t index = 0; index < tail.size(); ++tailCount) {
            index = Utf8NextIndex(tail, index);
        }
        const size_t budget = tailCount < kMaxMeshRendererIdCodepoints
                                  ? kMaxMeshRendererIdCodepoints - tailCount
                                  : 1;
        const std::string candidate = truncateCodepoints(base, budget) + tail;
        if (!taken(candidate)) {
            return candidate;
        }
    }
}

int SceneMeshRendererIndexForFace(const SceneObject& object, size_t polygonIndex) {
    if (object.meshRenderers.empty()) {
        return -1;
    }
    for (size_t r = 0; r < object.meshRenderers.size(); ++r) {
        const std::vector<uint32_t>& faces = object.meshRenderers[r].faces;
        if (std::find(faces.begin(), faces.end(), static_cast<uint32_t>(polygonIndex)) !=
            faces.end()) {
            return static_cast<int>(r);
        }
    }
    // Default: every face that is not listed in any renderer uses the first.
    return 0;
}

bool SceneObjectHasEnabledMeshRenderer(const SceneObject& object) {
    // Enabled was removed together with the other old Mesh Renderer fields;
    // every renderer listed on the object participates in drawing.
    return !object.meshRenderers.empty();
}

void RemapMeshRendererFaces(SceneObject& object, const std::vector<int>& oldToNewPolygon) {
    for (SceneMeshRenderer& renderer : object.meshRenderers) {
        std::vector<uint32_t> remapped;
        remapped.reserve(renderer.faces.size());
        for (uint32_t face : renderer.faces) {
            if (face >= oldToNewPolygon.size()) {
                continue;
            }
            const int next = oldToNewPolygon[face];
            if (next >= 0) {
                remapped.push_back(static_cast<uint32_t>(next));
            }
        }
        std::sort(remapped.begin(), remapped.end());
        remapped.erase(std::unique(remapped.begin(), remapped.end()), remapped.end());
        renderer.faces = std::move(remapped);
    }
}

namespace {

bool IsValidMeshPolygon(const std::vector<Vec3>& vertices,
                        const std::vector<uint32_t>& polygon) {
    const size_t count = polygon.size();
    if (count < 3) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        const uint32_t index = polygon[i];
        if (index >= vertices.size()) {
            return false;
        }
        // A single polygon loop never visits the same corner twice, and the
        // closing edge may not collapse onto itself.
        for (size_t j = i + 1; j < count; ++j) {
            if (polygon[j] == index) {
                return false;
            }
        }
    }
    return true;
}

struct MeshPlanarPoint {
    float x = 0.0f;
    float y = 0.0f;
};

float MeshPlanarCross(const MeshPlanarPoint& a, const MeshPlanarPoint& b,
                      const MeshPlanarPoint& c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool MeshPlanarInsideTriangle(const MeshPlanarPoint& p, const MeshPlanarPoint& a,
                              const MeshPlanarPoint& b, const MeshPlanarPoint& c,
                              float orientation) {
    const float eps = 1.0e-7f;
    return MeshPlanarCross(a, b, p) * orientation >= -eps &&
           MeshPlanarCross(b, c, p) * orientation >= -eps &&
           MeshPlanarCross(c, a, p) * orientation >= -eps;
}

std::vector<SceneMeshEdge> CollectMeshEdges(const SceneMesh& mesh, bool boundaryOnly) {
    struct EdgeUse {
        SceneMeshEdge edge;
        int count = 0;
    };
    std::unordered_map<uint64_t, size_t> lookup;
    std::vector<EdgeUse> edges;
    auto addEdge = [&](uint32_t a, uint32_t b) {
        if (a == b) {
            return;
        }
        uint32_t low = std::min(a, b);
        uint32_t high = std::max(a, b);
        const uint64_t key = (static_cast<uint64_t>(low) << 32) | high;
        const auto found = lookup.find(key);
        if (found == lookup.end()) {
            lookup.emplace(key, edges.size());
            edges.push_back({{low, high}, 0});
            ++edges.back().count;
        } else {
            ++edges[found->second].count;
        }
    };
    // Edges are polygon borders only: a quad contributes four sides, never a
    // diagonal. Shared sides are counted once and used by two faces.
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (!IsValidMeshPolygon(mesh.vertices, polygon)) {
            continue;
        }
        for (size_t i = 0; i < polygon.size(); ++i) {
            addEdge(polygon[i], polygon[(i + 1) % polygon.size()]);
        }
    }
    // Wire-only edges created by extruding vertices (or left behind by other
    // topology edits) are real mesh edges too. They never duplicate a polygon
    // border; an unexpected duplicate is ignored.
    for (const SceneMeshEdge& wire : mesh.wireEdges) {
        if (wire.a == wire.b || wire.a >= mesh.vertices.size() ||
            wire.b >= mesh.vertices.size()) {
            continue;
        }
        const uint32_t low = std::min(wire.a, wire.b);
        const uint32_t high = std::max(wire.a, wire.b);
        const uint64_t key = (static_cast<uint64_t>(low) << 32) | high;
        if (lookup.find(key) != lookup.end()) {
            continue;
        }
        lookup.emplace(key, edges.size());
        edges.push_back({{low, high}, 1});
    }
    std::vector<SceneMeshEdge> result;
    result.reserve(edges.size());
    for (const EdgeUse& use : edges) {
        if (!boundaryOnly || use.count == 1) {
            result.push_back(use.edge);
        }
    }
    return result;
}

} // namespace

size_t SceneMeshValidPolygonCount(const SceneMesh& mesh) {
    size_t valid = 0;
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (IsValidMeshPolygon(mesh.vertices, polygon)) {
            ++valid;
        }
    }
    return valid;
}

std::vector<uint32_t> SceneMeshTriangulatePolygon(const std::vector<Vec3>& vertices,
                                                  const std::vector<uint32_t>& polygon) {
    std::vector<uint32_t> result;
    if (!IsValidMeshPolygon(vertices, polygon)) {
        return result;
    }
    const size_t count = polygon.size();
    // Newell's method gives a stable normal even for slightly non-planar
    // quads (for example after dragging one corner in Edit Mode).
    Vec3 normal{};
    for (size_t i = 0; i < count; ++i) {
        const Vec3& current = vertices[polygon[i]];
        const Vec3& next = vertices[polygon[(i + 1) % count]];
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    const float ax = std::fabs(normal.x);
    const float ay = std::fabs(normal.y);
    const float az = std::fabs(normal.z);
    if (ax * ax + ay * ay + az * az < 1.0e-20f) {
        return result;
    }
    // Project onto the dominant plane and ear-clip there. This handles convex
    // quads as well as concave n-gons.
    std::vector<MeshPlanarPoint> points(count);
    for (size_t i = 0; i < count; ++i) {
        const Vec3& p = vertices[polygon[i]];
        if (az >= ax && az >= ay) {
            points[i] = {p.x, p.y};
        } else if (ay >= ax) {
            points[i] = {p.x, p.z};
        } else {
            points[i] = {p.y, p.z};
        }
    }
    float signedArea = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const MeshPlanarPoint& a = points[i];
        const MeshPlanarPoint& b = points[(i + 1) % count];
        signedArea += a.x * b.y - b.x * a.y;
    }
    if (std::fabs(signedArea) < 1.0e-12f) {
        return result;
    }
    if (count == 3) {
        result.push_back(polygon[0]);
        result.push_back(polygon[1]);
        result.push_back(polygon[2]);
        return result;
    }
    const float orientation = signedArea > 0.0f ? 1.0f : -1.0f;
    std::vector<size_t> remaining(count);
    for (size_t i = 0; i < count; ++i) {
        remaining[i] = i;
    }
    auto emit = [&](size_t a, size_t b, size_t c) {
        result.push_back(polygon[a]);
        result.push_back(polygon[b]);
        result.push_back(polygon[c]);
    };
    while (remaining.size() > 3) {
        bool clipped = false;
        const size_t m = remaining.size();
        for (size_t i = 0; i < m; ++i) {
            const size_t ia = remaining[(i + m - 1) % m];
            const size_t ib = remaining[i];
            const size_t ic = remaining[(i + 1) % m];
            // Convex corner in the polygon's own winding.
            if (MeshPlanarCross(points[ia], points[ib], points[ic]) * orientation <=
                1.0e-9f) {
                continue;
            }
            bool blocked = false;
            for (size_t j = 0; j < m; ++j) {
                const size_t other = remaining[j];
                if (other == ia || other == ib || other == ic) {
                    continue;
                }
                if (MeshPlanarInsideTriangle(points[other], points[ia], points[ib],
                                             points[ic], orientation)) {
                    blocked = true;
                    break;
                }
            }
            if (blocked) {
                continue;
            }
            emit(ia, ib, ic);
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped) {
            break;
        }
    }
    if (remaining.size() == 3) {
        emit(remaining[0], remaining[1], remaining[2]);
    } else if (!remaining.empty()) {
        // Numerical fallback for a nearly degenerate loop: a fan still covers
        // the polygon's corners so the face never disappears completely.
        for (size_t i = 1; i + 1 < remaining.size(); ++i) {
            emit(remaining[0], remaining[i], remaining[i + 1]);
        }
    }
    return result;
}

std::vector<uint32_t> SceneMeshTriangles(const SceneMesh& mesh) {
    std::vector<uint32_t> triangles;
    size_t corners = 0;
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (polygon.size() >= 3) {
            corners += polygon.size();
        }
    }
    triangles.reserve(corners * 3);
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        const std::vector<uint32_t> fan = SceneMeshTriangulatePolygon(mesh.vertices, polygon);
        triangles.insert(triangles.end(), fan.begin(), fan.end());
    }
    return triangles;
}

size_t SceneMeshValidTriangleCount(const SceneMesh& mesh) {
    return SceneMeshTriangles(mesh).size() / 3;
}

std::vector<SceneMeshEdge> SceneMeshEdges(const SceneMesh& mesh) {
    return CollectMeshEdges(mesh, false);
}

size_t SceneMeshBoundaryEdgeCount(const SceneMesh& mesh) {
    return CollectMeshEdges(mesh, true).size();
}

SceneLight MakeDefaultSceneLight(SceneLightType type) {
    SceneLight light;
    light.type = type;
    light.color = {1.0f, 0.95686275f, 0.83921570f};
    light.mode = SceneLightMode::Realtime;
    light.intensity = type == SceneLightType::Directional ? 0.5f : 1.0f;
    light.indirectMultiplier = 1.0f;
    light.range = 10.0f;
    light.spotAngle = 30.0f;
    light.innerSpotAngle = 21.80208f;
    light.areaShape = SceneAreaLightShape::Rectangle;
    light.areaWidth = 1.0f;
    light.areaHeight = 1.0f;
    light.areaRadius = 1.0f;
    light.shadowType = SceneShadowType::SoftShadows;
    light.shadowStrength = 1.0f;
    light.shadowBias = 0.05f;
    light.shadowNormalBias = 0.4f;
    light.shadowNearPlane = 0.2f;
    if (type == SceneLightType::Area) {
        // Unity's Light Inspector fixes Area lights to Baked (Mode is not
        // editable for them).
        light.mode = SceneLightMode::Baked;
    }
    return light;
}

const char* SceneLightTypeName(SceneLightType type) {
    switch (type) {
    case SceneLightType::Directional:
        return "Directional";
    case SceneLightType::Point:
        return "Point";
    case SceneLightType::Spot:
        return "Spot";
    case SceneLightType::Area:
        return "Area";
    }
    return "Point";
}

const char* SceneLightModeName(SceneLightMode mode) {
    switch (mode) {
    case SceneLightMode::Realtime:
        return "Realtime";
    case SceneLightMode::Mixed:
        return "Mixed";
    case SceneLightMode::Baked:
        return "Baked";
    }
    return "Realtime";
}

const char* SceneAreaLightShapeName(SceneAreaLightShape shape) {
    switch (shape) {
    case SceneAreaLightShape::Rectangle:
        return "Rectangle";
    case SceneAreaLightShape::Disc:
        return "Disc";
    }
    return "Rectangle";
}

const char* SceneShadowTypeName(SceneShadowType type) {
    switch (type) {
    case SceneShadowType::NoShadows:
        return "No Shadows";
    case SceneShadowType::HardShadows:
        return "Hard Shadows";
    case SceneShadowType::SoftShadows:
        return "Soft Shadows";
    }
    return "Soft Shadows";
}

const char* SceneLightTypeDisplayName(SceneLightType type) {
    switch (type) {
    case SceneLightType::Directional:
        return "平行光";
    case SceneLightType::Point:
        return "点光源";
    case SceneLightType::Spot:
        return "聚光灯";
    case SceneLightType::Area:
        return "区域光";
    }
    return "点光源";
}

const char* SceneLightModeDisplayName(SceneLightMode mode) {
    switch (mode) {
    case SceneLightMode::Realtime:
        return "实时";
    case SceneLightMode::Mixed:
        return "混合";
    case SceneLightMode::Baked:
        return "烘焙";
    }
    return "实时";
}

const char* SceneAreaLightShapeDisplayName(SceneAreaLightShape shape) {
    switch (shape) {
    case SceneAreaLightShape::Rectangle:
        return "矩形";
    case SceneAreaLightShape::Disc:
        return "圆形";
    }
    return "矩形";
}

const char* SceneShadowTypeDisplayName(SceneShadowType type) {
    switch (type) {
    case SceneShadowType::NoShadows:
        return "无阴影";
    case SceneShadowType::HardShadows:
        return "硬阴影";
    case SceneShadowType::SoftShadows:
        return "软阴影";
    }
    return "软阴影";
}

SceneCamera MakeDefaultSceneCamera() {
    return SceneCamera{};
}

const char* SceneCameraClearFlagsName(SceneCameraClearFlags flags) {
    switch (flags) {
    case SceneCameraClearFlags::Skybox:
        return "Skybox";
    case SceneCameraClearFlags::SolidColor:
        return "Solid Color";
    case SceneCameraClearFlags::DepthOnly:
        return "Depth Only";
    case SceneCameraClearFlags::DontClear:
        return "Don't Clear";
    }
    return "Skybox";
}

const char* SceneCameraProjectionName(SceneCameraProjection projection) {
    switch (projection) {
    case SceneCameraProjection::Perspective:
        return "Perspective";
    case SceneCameraProjection::Orthographic:
        return "Orthographic";
    }
    return "Perspective";
}

const char* SceneCameraRenderingPathName(SceneCameraRenderingPath path) {
    switch (path) {
    case SceneCameraRenderingPath::UseGraphicsSettings:
        return "Use Graphics Settings";
    case SceneCameraRenderingPath::VertexLit:
        return "Vertex Lit";
    case SceneCameraRenderingPath::Forward:
        return "Forward";
    case SceneCameraRenderingPath::Deferred:
        return "Deferred";
    }
    return "Use Graphics Settings";
}

const char* SceneCameraClearFlagsDisplayName(SceneCameraClearFlags flags) {
    switch (flags) {
    case SceneCameraClearFlags::Skybox:
        return "天空盒";
    case SceneCameraClearFlags::SolidColor:
        return "纯色";
    case SceneCameraClearFlags::DepthOnly:
        return "仅深度";
    case SceneCameraClearFlags::DontClear:
        return "不清除";
    }
    return "天空盒";
}

const char* SceneCameraProjectionDisplayName(SceneCameraProjection projection) {
    switch (projection) {
    case SceneCameraProjection::Perspective:
        return "透视";
    case SceneCameraProjection::Orthographic:
        return "正交";
    }
    return "透视";
}

const char* SceneCameraRenderingPathDisplayName(SceneCameraRenderingPath path) {
    switch (path) {
    case SceneCameraRenderingPath::UseGraphicsSettings:
        return "使用图形设置";
    case SceneCameraRenderingPath::VertexLit:
        return "顶点光照";
    case SceneCameraRenderingPath::Forward:
        return "前向渲染";
    case SceneCameraRenderingPath::Deferred:
        return "延迟渲染";
    }
    return "使用图形设置";
}

Mat4 MultiplyMat4(const Mat4& a, const Mat4& b) {
    Mat4 result{};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k) {
                sum += static_cast<double>(a.m[row][k]) * static_cast<double>(b.m[k][column]);
            }
            result.m[row][column] = static_cast<float>(sum);
        }
    }
    return result;
}

bool InvertMat4(const Mat4& input, Mat4& out) {
    double augmented[4][8]{};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            augmented[row][column] = static_cast<double>(input.m[row][column]);
        }
        augmented[row][4 + row] = 1.0;
    }
    for (int column = 0; column < 4; ++column) {
        int pivot = column;
        double best = std::fabs(augmented[column][column]);
        for (int row = column + 1; row < 4; ++row) {
            const double candidate = std::fabs(augmented[row][column]);
            if (candidate > best) {
                best = candidate;
                pivot = row;
            }
        }
        if (best < 1.0e-12) {
            return false;
        }
        if (pivot != column) {
            for (int j = 0; j < 8; ++j) {
                std::swap(augmented[column][j], augmented[pivot][j]);
            }
        }
        const double inversePivot = 1.0 / augmented[column][column];
        for (int j = 0; j < 8; ++j) {
            augmented[column][j] *= inversePivot;
        }
        for (int row = 0; row < 4; ++row) {
            if (row == column) {
                continue;
            }
            const double factor = augmented[row][column];
            if (factor == 0.0) {
                continue;
            }
            for (int j = 0; j < 8; ++j) {
                augmented[row][j] -= factor * augmented[column][j];
            }
        }
    }
    Mat4 inverse{};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            const float value = static_cast<float>(augmented[row][4 + column]);
            if (!std::isfinite(value)) {
                return false;
            }
            inverse.m[row][column] = value;
        }
    }
    out = inverse;
    return true;
}

Mat4 SceneLocalMatrix(const SceneTransform& transform) {
    const float x = transform.rotation.x * kPi / 180.0f;
    const float y = transform.rotation.y * kPi / 180.0f;
    const float z = transform.rotation.z * kPi / 180.0f;
    const float cx = std::cos(x);
    const float sx = std::sin(x);
    const float cy = std::cos(y);
    const float sy = std::sin(y);
    const float cz = std::cos(z);
    const float sz = std::sin(z);
    Mat4 matrix{};
    // Blender XYZ Euler: R = Rz * Ry * Rx, then scale, then translate.
    matrix.m[0][0] = cz * cy * transform.scale.x;
    matrix.m[0][1] = (cz * sy * sx - sz * cx) * transform.scale.y;
    matrix.m[0][2] = (cz * sy * cx + sz * sx) * transform.scale.z;
    matrix.m[0][3] = transform.position.x;
    matrix.m[1][0] = sz * cy * transform.scale.x;
    matrix.m[1][1] = (sz * sy * sx + cz * cx) * transform.scale.y;
    matrix.m[1][2] = (sz * sy * cx - cz * sx) * transform.scale.z;
    matrix.m[1][3] = transform.position.y;
    matrix.m[2][0] = -sy * transform.scale.x;
    matrix.m[2][1] = cy * sx * transform.scale.y;
    matrix.m[2][2] = cy * cx * transform.scale.z;
    matrix.m[2][3] = transform.position.z;
    matrix.m[3][3] = 1.0f;
    return matrix;
}

SceneTransform DecomposeSceneMatrix(const Mat4& matrix) {
    SceneTransform transform;
    transform.position = {matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]};
    Vec3 c0{matrix.m[0][0], matrix.m[1][0], matrix.m[2][0]};
    Vec3 c1{matrix.m[0][1], matrix.m[1][1], matrix.m[2][1]};
    Vec3 c2{matrix.m[0][2], matrix.m[1][2], matrix.m[2][2]};
    float scaleX = Vec3Length(c0);
    float scaleY = Vec3Length(c1);
    float scaleZ = Vec3Length(c2);
    const float determinant = Vec3Dot(c0, Vec3Cross(c1, c2));
    if (determinant < 0.0f) {
        scaleX = -scaleX;
        c0 = Vec3Scale(c0, -1.0f);
    }
    transform.scale = {scaleX, scaleY, scaleZ};
    // Normalized columns of the rotation matrix: column0 = (R00,R10,R20),
    // column1 = (R01,R11,R21), column2 = (R02,R12,R22).
    const Vec3 col0 = Vec3Normalize(c0);
    const Vec3 col1 = Vec3Normalize(c1);
    const Vec3 col2 = Vec3Normalize(c2);
    const float sinY = std::clamp(-col0.z, -1.0f, 1.0f);
    float ex = 0.0f;
    float ey = 0.0f;
    float ez = 0.0f;
    if (std::fabs(sinY) < 0.999999f) {
        ey = std::asin(sinY);
        ex = std::atan2(col1.z, col2.z);
        ez = std::atan2(col0.y, col0.x);
    } else {
        ey = std::copysign(kPi * 0.5f, sinY);
        ex = std::atan2(-col2.y, col1.y);
        ez = 0.0f;
    }
    const float toDegrees = 180.0f / kPi;
    transform.rotation = {ex * toDegrees, ey * toDegrees, ez * toDegrees};
    return transform;
}

bool Mat4IsIdentity(const Mat4& matrix, float epsilon) {
    const Mat4 identity = IdentityMat4();
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            if (std::fabs(matrix.m[row][column] - identity.m[row][column]) > epsilon) {
                return false;
            }
        }
    }
    return true;
}

SceneDocument::SceneDocument() { Reset(); }

void SceneDocument::Reset() {
    collections_.clear();
    objects_.clear();
    rootId_ = 1;
    nextId_ = 2;
    collections_.push_back({rootId_, kRootCollectionName, -1});
}

std::vector<SceneCollection>::iterator SceneDocument::FindCollectionIt(int id) {
    return std::find_if(collections_.begin(), collections_.end(),
                        [id](const SceneCollection& collection) { return collection.id == id; });
}

std::vector<SceneObject>::iterator SceneDocument::FindObjectIt(int id) {
    return std::find_if(objects_.begin(), objects_.end(),
                        [id](const SceneObject& object) { return object.id == id; });
}

SceneCollection* SceneDocument::FindCollection(int id) {
    auto it = FindCollectionIt(id);
    return it == collections_.end() ? nullptr : &*it;
}

const SceneCollection* SceneDocument::FindCollection(int id) const {
    auto it = std::find_if(collections_.begin(), collections_.end(),
                           [id](const SceneCollection& collection) { return collection.id == id; });
    return it == collections_.end() ? nullptr : &*it;
}

SceneObject* SceneDocument::FindObject(int id) {
    auto it = FindObjectIt(id);
    return it == objects_.end() ? nullptr : &*it;
}

const SceneObject* SceneDocument::FindObject(int id) const {
    auto it = std::find_if(objects_.begin(), objects_.end(),
                           [id](const SceneObject& object) { return object.id == id; });
    return it == objects_.end() ? nullptr : &*it;
}

std::string SceneDocument::UniqueObjectName(const std::string& base) const {
    const std::string stem = base.empty() ? std::string(kDefaultObjectName) : base;
    auto taken = [&](const std::string& candidate) {
        for (const SceneObject& object : objects_) {
            if (EqualsIgnoreCase(object.name, candidate)) {
                return true;
            }
        }
        return false;
    };
    if (!taken(stem)) {
        return stem;
    }
    for (int index = 1; index < 100000; ++index) {
        const std::string candidate = NumberedName(stem, index);
        if (!taken(candidate)) {
            return candidate;
        }
    }
    return stem;
}

std::string SceneDocument::UniqueCollectionName(const std::string& base) const {
    const std::string stem = base.empty() ? std::string(kDefaultCollectionName) : base;
    auto taken = [&](const std::string& candidate) {
        for (const SceneCollection& collection : collections_) {
            if (EqualsIgnoreCase(collection.name, candidate)) {
                return true;
            }
        }
        return false;
    };
    if (!taken(stem)) {
        return stem;
    }
    for (int index = 1; index < 100000; ++index) {
        const std::string candidate = NumberedName(stem, index);
        if (!taken(candidate)) {
            return candidate;
        }
    }
    return stem;
}

bool SceneDocument::HasComponent(int objectId, SceneComponentType type) const {
    const SceneObject* object = FindObject(objectId);
    if (!object) {
        return false;
    }
    return std::find(object->components.begin(), object->components.end(), type) !=
           object->components.end();
}

int SceneDocument::ComponentCount(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    return object ? static_cast<int>(object->components.size()) : 0;
}

bool SceneDocument::AddComponent(int objectId, SceneComponentType type, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (type == SceneComponentType::Transform) {
        // Every object is born with one Transform, so adding it again can
        // never succeed. This keeps exactly one Transform per object.
        error = "每个物体必须有且仅有一个 Transform 组件";
        return false;
    }
    if (type == SceneComponentType::Mesh) {
        if (object->mesh.has_value()) {
            error = "该物体已拥有 Mesh 组件";
            return false;
        }
        // Adding a Mesh to an Empty (or a Light) gives it editable geometry:
        // the same unit cube used by the built-in 正方体 shape.
        object->mesh = MakeCubeSceneMesh();
        object->shapeKind = SceneShapeKind::Cube;
        // A fresh Mesh starts with every polygon on the first renderer; any
        // older per-face assignment referred to geometry that no longer exists.
        for (size_t r = 0; r < object->meshRenderers.size(); ++r) {
            object->meshRenderers[r].faces.clear();
            if (r == 0) {
                const size_t count = object->mesh->polygons.size();
                for (size_t p = 0; p < count; ++p) {
                    object->meshRenderers[r].faces.push_back(static_cast<uint32_t>(p));
                }
            }
        }
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::MeshRenderer) {
        // Mesh Renderers are a list: every add appends one more renderer with
        // a unique 编号. Only the first renderer owns all faces by default.
        SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
        if (object->meshRenderers.empty()) {
            renderer.id = SceneObjectUniqueMeshRendererId(*object, "默认");
            if (object->mesh.has_value()) {
                const size_t count = object->mesh->polygons.size();
                for (size_t p = 0; p < count; ++p) {
                    renderer.faces.push_back(static_cast<uint32_t>(p));
                }
            }
        } else {
            const int ordinal = static_cast<int>(object->meshRenderers.size()) + 1;
            renderer.id =
                SceneObjectUniqueMeshRendererId(*object, "材质 " + std::to_string(ordinal));
        }
        object->meshRenderers.push_back(std::move(renderer));
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::Light) {
        if (object->light.has_value() ||
            std::find(object->components.begin(), object->components.end(),
                      SceneComponentType::Light) != object->components.end()) {
            error = "该物体已拥有 Light 组件";
            return false;
        }
        object->light = MakeDefaultSceneLight(SceneLightType::Point);
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::Camera) {
        if (object->camera.has_value() ||
            std::find(object->components.begin(), object->components.end(),
                      SceneComponentType::Camera) != object->components.end()) {
            error = "该物体已拥有 Camera 组件";
            return false;
        }
        object->camera = MakeDefaultSceneCamera();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    error = "未知组件";
    return false;
}

bool SceneDocument::RemoveComponent(int objectId, SceneComponentType type, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (type == SceneComponentType::Transform) {
        error = "Transform 组件是每个物体必需的，不能删除";
        return false;
    }
    if (type == SceneComponentType::Mesh) {
        if (!object->mesh.has_value()) {
            error = "物体没有 Mesh 组件";
            return false;
        }
        object->mesh.reset();
        object->shapeKind.reset();
        for (SceneMeshRenderer& renderer : object->meshRenderers) {
            renderer.faces.clear();
        }
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::MeshRenderer) {
        if (object->meshRenderers.empty()) {
            error = "物体没有 Mesh Renderer 组件";
            return false;
        }
        return RemoveMeshRenderer(objectId, static_cast<int>(object->meshRenderers.size()) - 1,
                                  error);
    }
    if (type == SceneComponentType::Light) {
        if (!object->light.has_value()) {
            error = "物体没有 Light 组件";
            return false;
        }
        object->light.reset();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    if (type == SceneComponentType::Camera) {
        if (!object->camera.has_value()) {
            error = "物体没有 Camera 组件";
            return false;
        }
        object->camera.reset();
        CanonicalizeComponents(*object);
        error.clear();
        return true;
    }
    error = "未知组件";
    return false;
}

bool SceneDocument::RenameMeshRenderer(int objectId, int rendererIndex, const std::string& newId,
                                       std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        error = "Mesh Renderer 不存在";
        return false;
    }
    std::string normalized;
    if (!NormalizeMeshRendererId(newId, normalized, error)) {
        return false;
    }
    for (size_t i = 0; i < object->meshRenderers.size(); ++i) {
        if (static_cast<int>(i) != rendererIndex && object->meshRenderers[i].id == normalized) {
            error = "同一物体上的编号不能重复";
            return false;
        }
    }
    object->meshRenderers[static_cast<size_t>(rendererIndex)].id = normalized;
    error.clear();
    return true;
}

bool SceneDocument::RemoveMeshRenderer(int objectId, int rendererIndex, std::string& error) {
    SceneObject* object = FindObject(objectId);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    if (rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        error = "物体没有 Mesh Renderer 组件";
        return false;
    }
    std::vector<uint32_t> orphaned =
        object->meshRenderers[static_cast<size_t>(rendererIndex)].faces;
    object->meshRenderers.erase(object->meshRenderers.begin() + rendererIndex);
    if (!object->meshRenderers.empty()) {
        // Faces of the removed renderer become faces of the first remaining
        // renderer, keeping the "first renderer is the default" invariant.
        SceneMeshRenderer& fallback = object->meshRenderers.front();
        fallback.faces.insert(fallback.faces.end(), orphaned.begin(), orphaned.end());
        std::sort(fallback.faces.begin(), fallback.faces.end());
        fallback.faces.erase(std::unique(fallback.faces.begin(), fallback.faces.end()),
                             fallback.faces.end());
    }
    CanonicalizeComponents(*object);
    error.clear();
    return true;
}

bool SceneDocument::AssignFacesToMeshRenderer(int objectId, int rendererIndex,
                                              const std::vector<int>& polygonIndices,
                                              bool* changed) {
    if (changed != nullptr) {
        *changed = false;
    }
    SceneObject* object = FindObject(objectId);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return false;
    }
    const size_t polygonCount = object->mesh.has_value() ? object->mesh->polygons.size() : 0;
    std::vector<uint32_t> target;
    target.reserve(polygonIndices.size());
    for (int index : polygonIndices) {
        if (index >= 0 && static_cast<size_t>(index) < polygonCount) {
            target.push_back(static_cast<uint32_t>(index));
        }
    }
    std::sort(target.begin(), target.end());
    target.erase(std::unique(target.begin(), target.end()), target.end());
    if (target.empty()) {
        return true;
    }
    const auto contains = [&](const std::vector<uint32_t>& list, uint32_t face) {
        return std::binary_search(list.begin(), list.end(), face);
    };
    bool modified = false;
    for (size_t r = 0; r < object->meshRenderers.size(); ++r) {
        std::vector<uint32_t>& faces = object->meshRenderers[r].faces;
        if (static_cast<int>(r) == rendererIndex) {
            const size_t before = faces.size();
            faces.insert(faces.end(), target.begin(), target.end());
            std::sort(faces.begin(), faces.end());
            faces.erase(std::unique(faces.begin(), faces.end()), faces.end());
            if (faces.size() != before) {
                modified = true;
            }
            continue;
        }
        const size_t before = faces.size();
        faces.erase(std::remove_if(faces.begin(), faces.end(),
                                   [&](uint32_t face) { return contains(target, face); }),
                    faces.end());
        if (faces.size() != before) {
            modified = true;
        }
    }
    if (changed != nullptr) {
        *changed = modified;
    }
    return true;
}

int SceneDocument::AddEmptyObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(kDefaultObjectName);
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCubeObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName("正方体");
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeCubeSceneMesh();
    object.shapeKind = SceneShapeKind::Cube;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = "默认";
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddSphereObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName("球体");
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.mesh = MakeSphereSceneMesh();
    object.shapeKind = SceneShapeKind::Sphere;
    SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
    renderer.id = "默认";
    renderer.faces.reserve(object.mesh->polygons.size());
    for (size_t p = 0; p < object.mesh->polygons.size(); ++p) {
        renderer.faces.push_back(static_cast<uint32_t>(p));
    }
    object.meshRenderers.push_back(std::move(renderer));
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddLightObject(int collectionId, SceneLightType type) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    const SceneLight light = MakeDefaultSceneLight(type);
    std::string baseName = "点光源";
    switch (type) {
    case SceneLightType::Directional:
        baseName = "平行光";
        break;
    case SceneLightType::Point:
        baseName = "点光源";
        break;
    case SceneLightType::Spot:
        baseName = "聚光灯";
        break;
    case SceneLightType::Area:
        baseName = "区域光";
        break;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName(baseName);
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.light = light;
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCameraObject(int collectionId) {
    if (!IsCollection(collectionId)) {
        collectionId = rootId_;
    }
    SceneObject object;
    object.id = AllocateId();
    object.name = UniqueObjectName("相机");
    object.collectionId = collectionId;
    object.parentObjectId = -1;
    object.camera = MakeDefaultSceneCamera();
    CanonicalizeComponents(object);
    objects_.push_back(std::move(object));
    return objects_.back().id;
}

int SceneDocument::AddCollection(int parentCollectionId) {
    if (!IsCollection(parentCollectionId)) {
        parentCollectionId = rootId_;
    }
    SceneCollection collection;
    collection.id = AllocateId();
    collection.name = UniqueCollectionName(kDefaultCollectionName);
    collection.parentCollectionId = parentCollectionId;
    collections_.push_back(std::move(collection));
    return collections_.back().id;
}

bool SceneDocument::RenameObject(int id, const std::string& newName, std::string& error) {
    SceneObject* object = FindObject(id);
    if (!object) {
        error = "物体不存在";
        return false;
    }
    const std::string trimmed = TrimWhitespace(newName);
    if (!ValidateSceneName(trimmed, error)) {
        return false;
    }
    for (const SceneObject& other : objects_) {
        if (other.id != id && EqualsIgnoreCase(other.name, trimmed)) {
            error = "名称已存在";
            return false;
        }
    }
    object->name = trimmed;
    error.clear();
    return true;
}

bool SceneDocument::RenameCollection(int id, const std::string& newName, std::string& error) {
    SceneCollection* collection = FindCollection(id);
    if (!collection) {
        error = "集合不存在";
        return false;
    }
    const std::string trimmed = TrimWhitespace(newName);
    if (!ValidateSceneName(trimmed, error)) {
        return false;
    }
    for (const SceneCollection& other : collections_) {
        if (other.id != id && EqualsIgnoreCase(other.name, trimmed)) {
            error = "名称已存在";
            return false;
        }
    }
    collection->name = trimmed;
    error.clear();
    return true;
}

bool SceneDocument::DeleteObject(int id) {
    if (!IsObject(id)) {
        return false;
    }
    const std::vector<int> subtree = ObjectSubtreeIds(id);
    for (int objectId : subtree) {
        auto it = FindObjectIt(objectId);
        if (it != objects_.end()) {
            objects_.erase(it);
        }
    }
    return true;
}

bool SceneDocument::DeleteCollection(int id) {
    if (id == rootId_ || !IsCollection(id)) {
        return false;
    }
    std::vector<int> collectionIds{id};
    for (size_t i = 0; i < collectionIds.size(); ++i) {
        const int current = collectionIds[i];
        for (const SceneCollection& collection : collections_) {
            if (collection.parentCollectionId == current &&
                std::find(collectionIds.begin(), collectionIds.end(), collection.id) ==
                    collectionIds.end()) {
                collectionIds.push_back(collection.id);
            }
        }
    }
    objects_.erase(std::remove_if(objects_.begin(), objects_.end(),
                                  [&](const SceneObject& object) {
                                      return std::find(collectionIds.begin(),
                                                       collectionIds.end(),
                                                       object.collectionId) !=
                                             collectionIds.end();
                                  }),
                   objects_.end());
    collections_.erase(std::remove_if(collections_.begin(), collections_.end(),
                                      [&](const SceneCollection& collection) {
                                          return std::find(collectionIds.begin(),
                                                           collectionIds.end(), collection.id) !=
                                                 collectionIds.end();
                                      }),
                       collections_.end());
    return true;
}

bool SceneDocument::IsAncestorObject(int ancestorId, int objectId) const {
    int current = objectId;
    size_t guard = 0;
    while (current != -1 && guard++ <= objects_.size()) {
        if (current == ancestorId) {
            return true;
        }
        const SceneObject* object = FindObject(current);
        if (!object) {
            return false;
        }
        current = object->parentObjectId;
    }
    return false;
}

bool SceneDocument::IsAncestorCollection(int ancestorId, int collectionId) const {
    int current = collectionId;
    size_t guard = 0;
    while (current != -1 && guard++ <= collections_.size()) {
        if (current == ancestorId) {
            return true;
        }
        const SceneCollection* collection = FindCollection(current);
        if (!collection) {
            return false;
        }
        current = collection->parentCollectionId;
    }
    return false;
}

bool SceneDocument::CanMoveCollection(int collectionId, int newParentCollectionId) const {
    if (collectionId == rootId_ || !IsCollection(collectionId) ||
        !IsCollection(newParentCollectionId)) {
        return false;
    }
    return collectionId != newParentCollectionId &&
           !IsAncestorCollection(collectionId, newParentCollectionId);
}

bool SceneDocument::MoveCollection(int collectionId, int newParentCollectionId) {
    if (!CanMoveCollection(collectionId, newParentCollectionId)) {
        return false;
    }
    SceneCollection* collection = FindCollection(collectionId);
    if (collection->parentCollectionId == newParentCollectionId) {
        return false;
    }
    collection->parentCollectionId = newParentCollectionId;
    return true;
}

bool SceneDocument::CanMoveObjectToObject(int objectId, int newParentObjectId) const {
    if (!IsObject(objectId) || !IsObject(newParentObjectId)) {
        return false;
    }
    return !IsAncestorObject(objectId, newParentObjectId);
}

bool SceneDocument::MoveObjectToCollection(int objectId, int collectionId) {
    if (!IsObject(objectId) || !IsCollection(collectionId)) {
        return false;
    }
    SceneObject* object = FindObject(objectId);
    if (object->parentObjectId == -1 && object->collectionId == collectionId) {
        return false;
    }
    object->parentObjectId = -1;
    object->parentInverse = IdentityMat4();
    for (int id : ObjectSubtreeIds(objectId)) {
        if (SceneObject* member = FindObject(id)) {
            member->collectionId = collectionId;
        }
    }
    return true;
}

bool SceneDocument::MoveObjectToObject(int objectId, int newParentObjectId) {
    if (!CanMoveObjectToObject(objectId, newParentObjectId)) {
        return false;
    }
    SceneObject* object = FindObject(objectId);
    SceneObject* parent = FindObject(newParentObjectId);
    if (object->parentObjectId == newParentObjectId &&
        object->collectionId == parent->collectionId) {
        return false;
    }
    return SetObjectParent(objectId, newParentObjectId, SceneParentMode::Object);
}

bool SceneDocument::SetObjectParent(int objectId, int parentObjectId, SceneParentMode mode) {
    if (!IsObject(objectId) || !IsObject(parentObjectId) || objectId == parentObjectId) {
        return false;
    }
    if (IsAncestorObject(objectId, parentObjectId)) {
        return false;
    }
    SceneObject* object = FindObject(objectId);
    SceneObject* parent = FindObject(parentObjectId);
    if (!object || !parent) {
        return false;
    }

    const Mat4 childWorldBefore = WorldMatrix(objectId);
    const Mat4 parentWorld = WorldMatrix(parentObjectId);
    Mat4 parentWorldInverse = IdentityMat4();
    if (!InvertMat4(parentWorld, parentWorldInverse)) {
        parentWorldInverse = IdentityMat4();
    }

    switch (mode) {
    case SceneParentMode::Object:
        // Plain Blender "Object": keep the child's local values and cancel
        // the new parent's world transform with the parent-inverse matrix.
        object->parentInverse = parentWorldInverse;
        break;
    case SceneParentMode::KeepTransform: {
        // Bake the current world transform into the local TRS, then cancel
        // the parent's transform with the parent-inverse matrix.
        object->transform = DecomposeSceneMatrix(childWorldBefore);
        object->parentInverse = parentWorldInverse;
        break;
    }
    case SceneParentMode::WithoutInverse:
        // No parent-inverse correction; the local location snaps to the
        // parent's origin while rotation and scale stay local values.
        object->transform.position = {0.0f, 0.0f, 0.0f};
        object->parentInverse = IdentityMat4();
        break;
    case SceneParentMode::KeepTransformWithoutInverse: {
        // Port of BKE_object_apply_parent_inverse: keep the child's world
        // transform while storing an inverse that only removes the parent's
        // scale/shear, so the visible parent-inverse stays as neutral as
        // possible and local TRS is expressed in the parent's axes.
        const Mat4 parentOrthonormal = OrthonormalizeMat4Stable(parentWorld);
        Mat4 parentInverseCorrection = MultiplyMat4(parentWorldInverse, parentOrthonormal);
        Mat4 inverseCorrection = IdentityMat4();
        if (!InvertMat4(parentInverseCorrection, inverseCorrection)) {
            inverseCorrection = IdentityMat4();
        }
        const Mat4 localMatrix = MultiplyMat4(
            MultiplyMat4(inverseCorrection, parentWorldInverse), childWorldBefore);
        object->transform = DecomposeSceneMatrix(localMatrix);
        object->parentInverse = parentInverseCorrection;
        break;
    }
    }

    object->parentObjectId = parentObjectId;
    const int parentCollection = parent->collectionId;
    for (int id : ObjectSubtreeIds(objectId)) {
        if (SceneObject* member = FindObject(id)) {
            member->collectionId = parentCollection;
        }
    }
    return true;
}

Mat4 SceneDocument::LocalMatrix(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    return object ? SceneLocalMatrix(object->transform) : IdentityMat4();
}

Mat4 SceneDocument::WorldMatrix(int objectId) const {
    const SceneObject* object = FindObject(objectId);
    if (!object) {
        return IdentityMat4();
    }
    const Mat4 local = SceneLocalMatrix(object->transform);
    if (object->parentObjectId < 0 || !IsObject(object->parentObjectId)) {
        return local;
    }
    const Mat4 parentWorld = WorldMatrix(object->parentObjectId);
    return MultiplyMat4(MultiplyMat4(parentWorld, object->parentInverse), local);
}

bool SceneDocument::ClearObjectParent(int objectId) {
    SceneObject* object = FindObject(objectId);
    if (!object || object->parentObjectId == -1) {
        return false;
    }
    object->parentObjectId = -1;
    object->parentInverse = IdentityMat4();
    return true;
}

std::vector<int> SceneDocument::ChildCollectionIds(int parentCollectionId) const {
    std::vector<int> result;
    for (const SceneCollection& collection : collections_) {
        if (collection.parentCollectionId == parentCollectionId) {
            result.push_back(collection.id);
        }
    }
    return result;
}

std::vector<int> SceneDocument::RootObjectIdsInCollection(int collectionId) const {
    std::vector<int> result;
    for (const SceneObject& object : objects_) {
        if (object.collectionId == collectionId && object.parentObjectId == -1) {
            result.push_back(object.id);
        }
    }
    return result;
}

std::vector<int> SceneDocument::ChildObjectIds(int parentObjectId) const {
    std::vector<int> result;
    for (const SceneObject& object : objects_) {
        if (object.parentObjectId == parentObjectId) {
            result.push_back(object.id);
        }
    }
    return result;
}

std::vector<int> SceneDocument::ObjectSubtreeIds(int objectId) const {
    std::vector<int> result;
    if (!IsObject(objectId)) {
        return result;
    }
    std::function<void(int)> visit = [&](int id) {
        result.push_back(id);
        for (int child : ChildObjectIds(id)) {
            visit(child);
        }
    };
    visit(objectId);
    return result;
}

std::vector<int> SceneDocument::TopLevelIds(const std::vector<int>& ids) const {
    const std::unordered_set<int> selected(ids.begin(), ids.end());
    std::vector<int> result;
    std::unordered_set<int> added;
    for (int id : ids) {
        if (id == rootId_ || added.count(id) > 0) {
            continue;
        }
        bool covered = false;
        if (const SceneObject* object = FindObject(id)) {
            for (int parent = object->parentObjectId; parent != -1;) {
                if (selected.count(parent) > 0) {
                    covered = true;
                    break;
                }
                const SceneObject* parentObject = FindObject(parent);
                parent = parentObject ? parentObject->parentObjectId : -1;
            }
            for (int collection = object->collectionId; !covered && collection != -1;) {
                if (collection != rootId_ && selected.count(collection) > 0) {
                    covered = true;
                    break;
                }
                const SceneCollection* parentCollection = FindCollection(collection);
                collection = parentCollection ? parentCollection->parentCollectionId : -1;
            }
        } else if (const SceneCollection* collection = FindCollection(id)) {
            for (int parent = collection->parentCollectionId; parent != -1;) {
                if (parent != rootId_ && selected.count(parent) > 0) {
                    covered = true;
                    break;
                }
                const SceneCollection* parentCollection = FindCollection(parent);
                parent = parentCollection ? parentCollection->parentCollectionId : -1;
            }
        } else {
            continue;
        }
        if (!covered) {
            result.push_back(id);
            added.insert(id);
        }
    }
    return result;
}

void SceneDocument::CopySelectionToClipboard(const std::vector<int>& ids,
                                             SceneClipboard& out) const {
    out = SceneClipboard{};
    const std::vector<int> top = TopLevelIds(ids);
    std::unordered_set<int> copiedObjects;
    std::unordered_set<int> copiedCollections;

    std::function<void(int)> addObject = [&](int objectId) {
        if (copiedObjects.count(objectId) > 0) {
            return;
        }
        const SceneObject* object = FindObject(objectId);
        if (!object) {
            return;
        }
        copiedObjects.insert(objectId);
        out.objects.push_back({objectId, *object});
        for (int child : ChildObjectIds(objectId)) {
            addObject(child);
        }
    };
    std::function<void(int)> addCollection = [&](int collectionId) {
        if (copiedCollections.count(collectionId) > 0) {
            return;
        }
        const SceneCollection* collection = FindCollection(collectionId);
        if (!collection) {
            return;
        }
        copiedCollections.insert(collectionId);
        out.collections.push_back({collectionId, *collection});
        for (const SceneCollection& child : collections_) {
            if (child.parentCollectionId == collectionId) {
                addCollection(child.id);
            }
        }
        for (int objectId : RootObjectIdsInCollection(collectionId)) {
            addObject(objectId);
        }
    };

    for (int id : top) {
        if (id == rootId_) {
            continue;
        }
        if (FindCollection(id)) {
            out.roots.push_back({true, id});
            addCollection(id);
        } else if (FindObject(id)) {
            out.roots.push_back({false, id});
            addObject(id);
        }
    }
}

std::vector<int> SceneDocument::PasteClipboard(SceneClipboard& clip, int targetCollectionId,
                                               int targetObjectId) {
    std::vector<int> newRoots;
    if (clip.roots.empty()) {
        return newRoots;
    }
    if (!IsCollection(targetCollectionId)) {
        targetCollectionId = rootId_;
    }
    if (targetObjectId >= 0 && !IsObject(targetObjectId)) {
        targetObjectId = -1;
    }

    std::unordered_map<int, const SceneObject*> clipObjects;
    std::unordered_map<int, const SceneCollection*> clipCollections;
    for (const auto& entry : clip.objects) {
        clipObjects[entry.sourceId] = &entry.data;
    }
    for (const auto& entry : clip.collections) {
        clipCollections[entry.sourceId] = &entry.data;
    }

    if (clip.cut) {
        // A cut never overwrites its own source. If the requested destination
        // is part of the cut, fall back to the scene root.
        std::unordered_set<int> cutCollections;
        for (const auto& root : clip.roots) {
            if (!root.collection) {
                continue;
            }
            for (const auto& entry : clip.collections) {
                int current = entry.sourceId;
                size_t guard = 0;
                while (current != -1 && guard++ <= clip.collections.size()) {
                    if (current == root.sourceId) {
                        cutCollections.insert(entry.sourceId);
                        break;
                    }
                    const auto it = clipCollections.find(current);
                    current = it == clipCollections.end() ? -1
                                                          : it->second->parentCollectionId;
                }
            }
        }
        if (cutCollections.count(targetCollectionId) > 0) {
            targetCollectionId = rootId_;
            targetObjectId = -1;
        }
        if (targetObjectId >= 0) {
            const SceneObject* target = FindObject(targetObjectId);
            if (target && cutCollections.count(target->collectionId) > 0) {
                targetObjectId = -1;
            }
            for (const auto& root : clip.roots) {
                if (!root.collection && IsAncestorObject(root.sourceId, targetObjectId)) {
                    targetObjectId = -1;
                    break;
                }
            }
        }
    }

    std::unordered_map<int, int> newObjectIds;
    std::unordered_map<int, int> newCollectionIds;

    std::function<int(int, int, int)> cloneObject = [&](int oldId, int newParent,
                                                        int newCollection) -> int {
        const auto found = clipObjects.find(oldId);
        if (found == clipObjects.end()) {
            return -1;
        }
        SceneObject created = *found->second;
        created.id = AllocateId();
        created.name = UniqueObjectName(found->second->name);
        CanonicalizeComponents(created);
        created.parentObjectId = newParent;
        created.collectionId = newCollection;
        if (newParent < 0) {
            created.parentInverse = IdentityMat4();
        }
        const int newId = created.id;
        objects_.push_back(created);
        newObjectIds[oldId] = newId;
        for (const auto& entry : clip.objects) {
            if (entry.data.parentObjectId == oldId) {
                cloneObject(entry.sourceId, newId, newCollection);
            }
        }
        return newId;
    };

    std::function<int(int, int)> cloneCollection = [&](int oldId, int newParent) -> int {
        const auto found = clipCollections.find(oldId);
        if (found == clipCollections.end()) {
            return -1;
        }
        SceneCollection created;
        created.id = AllocateId();
        created.name = UniqueCollectionName(found->second->name);
        created.parentCollectionId = newParent;
        const int newId = created.id;
        collections_.push_back(created);
        newCollectionIds[oldId] = newId;
        for (const auto& entry : clip.collections) {
            if (entry.data.parentCollectionId == oldId) {
                cloneCollection(entry.sourceId, newId);
            }
        }
        for (const auto& entry : clip.objects) {
            if (entry.data.collectionId == oldId && entry.data.parentObjectId == -1) {
                cloneObject(entry.sourceId, -1, newId);
            }
        }
        return newId;
    };

    std::vector<int> pastedCollections;
    std::vector<int> pastedObjects;
    std::vector<SceneClipboard::RootEntry> remaining;

    for (const auto& root : clip.roots) {
        bool valid = true;
        bool consumed = false;
        if (root.collection) {
            if (root.sourceId == rootId_) {
                consumed = true;
            } else if (clip.cut) {
                if (!IsCollection(root.sourceId)) {
                    consumed = true;
                } else {
                    const SceneCollection* original = FindCollection(root.sourceId);
                    const int ancestorCheck = targetObjectId >= 0
                                                  ? FindObject(targetObjectId)->collectionId
                                                  : targetCollectionId;
                    if (IsAncestorCollection(root.sourceId, ancestorCheck)) {
                        valid = false;
                    } else if (targetObjectId < 0 &&
                               original->parentCollectionId == targetCollectionId) {
                        consumed = true;
                    }
                }
            }
            if (valid && !consumed) {
                const int newId = cloneCollection(root.sourceId, targetCollectionId);
                if (newId >= 0) {
                    newRoots.push_back(newId);
                    pastedCollections.push_back(root.sourceId);
                }
            }
        } else {
            const auto found = clipObjects.find(root.sourceId);
            if (found == clipObjects.end()) {
                consumed = true;
            } else {
                int newParent = targetObjectId;
                int destinationCollection = targetCollectionId;
                if (newParent >= 0) {
                    destinationCollection = FindObject(newParent)->collectionId;
                }
                if (clip.cut) {
                    if (!IsObject(root.sourceId)) {
                        consumed = true;
                    } else if (newParent >= 0 && IsAncestorObject(root.sourceId, newParent)) {
                        valid = false;
                    } else if (newParent < 0 && found->second->parentObjectId == -1 &&
                               found->second->collectionId == destinationCollection) {
                        consumed = true;
                    }
                }
                if (valid && !consumed) {
                    const int newId = cloneObject(root.sourceId, newParent, destinationCollection);
                    if (newId >= 0) {
                        newRoots.push_back(newId);
                        pastedObjects.push_back(root.sourceId);
                    }
                }
            }
        }
        if (clip.cut && valid && !consumed) {
            // Pasted: drop this entry from the cut clipboard.
            continue;
        }
        if (clip.cut && !valid) {
            remaining.push_back(root);
            continue;
        }
        // Copy keeps all roots; a cut consumes pasted / already-gone entries.
        if (!clip.cut) {
            remaining.push_back(root);
        }
    }

    if (clip.cut) {
        for (int id : pastedObjects) {
            DeleteObject(id);
        }
        for (int id : pastedCollections) {
            DeleteCollection(id);
        }
        // Originals are gone now, so restored names no longer collide.
        for (const auto& entry : clip.collections) {
            const auto mapped = newCollectionIds.find(entry.sourceId);
            if (mapped != newCollectionIds.end()) {
                std::string error;
                (void)RenameCollection(mapped->second, entry.data.name, error);
            }
        }
        for (const auto& entry : clip.objects) {
            const auto mapped = newObjectIds.find(entry.sourceId);
            if (mapped != newObjectIds.end()) {
                std::string error;
                (void)RenameObject(mapped->second, entry.data.name, error);
            }
        }
        clip.roots = std::move(remaining);
        if (clip.roots.empty()) {
            clip.cut = false;
        }
    }
    return newRoots;
}

std::string SceneDocument::ToJson(const SceneEditorCamera* editorCamera) const {
    json document;
    document["version"] = 1;
    document["rootCollection"] = rootId_;
    json collections = json::array();
    for (const SceneCollection& collection : collections_) {
        json item;
        item["id"] = collection.id;
        item["name"] = collection.name;
        if (collection.id == rootId_) {
            item["parent"] = nullptr;
        } else {
            item["parent"] = collection.parentCollectionId;
        }
        collections.push_back(std::move(item));
    }
    document["collections"] = std::move(collections);

    json objects = json::array();
    for (const SceneObject& object : objects_) {
        json item;
        item["id"] = object.id;
        item["name"] = object.name;
        if (object.IsMeshLike()) {
            item["type"] = object.shapeKind.has_value() &&
                                   *object.shapeKind == SceneShapeKind::Sphere
                               ? "Sphere"
                               : "Cube";
        } else if (object.light.has_value()) {
            item["type"] = "Light";
        } else if (object.camera.has_value()) {
            item["type"] = "Camera";
        } else {
            item["type"] = "Empty";
        }
        item["collection"] = object.collectionId;
        if (object.parentObjectId >= 0) {
            item["parent"] = object.parentObjectId;
        } else {
            item["parent"] = nullptr;
        }
        // Only stored when a parenting mode produced an inverse correction.
        // Older scenes without the field load it as the identity matrix.
        if (!Mat4IsIdentity(object.parentInverse)) {
            item["parentInverse"] = Mat4Json(object.parentInverse);
        }
        // Every object owns exactly one Transform; shape objects add Mesh and
        // one or more MeshRenderer entries, lights add Unity's Light component.
        // The name is an object property, not a component.
        json components = json::array();
        for (SceneComponentType component : object.components) {
            components.push_back(SceneComponentTypeName(component));
        }
        item["components"] = std::move(components);
        json transform;
        transform["position"] = Vec3Json(object.transform.position);
        transform["rotation"] = Vec3Json(object.transform.rotation);
        transform["scale"] = Vec3Json(object.transform.scale);
        item["transform"] = std::move(transform);
        if (object.mesh.has_value()) {
            const SceneMesh& mesh = *object.mesh;
            json data;
            json vertices = json::array();
            for (const Vec3& vertex : mesh.vertices) {
                vertices.push_back(Vec3Json(vertex));
            }
            data["vertices"] = std::move(vertices);
            json polygons = json::array();
            for (const std::vector<uint32_t>& polygon : mesh.polygons) {
                polygons.push_back(polygon);
            }
            data["polygons"] = std::move(polygons);
            if (SceneMeshHasValidUVs(mesh)) {
                json uvs = json::array();
                for (const std::vector<Vec2>& polygonUVs : mesh.polygonUVs) {
                    json face = json::array();
                    for (const Vec2& uv : polygonUVs) {
                        face.push_back({uv.x, uv.y});
                    }
                    uvs.push_back(std::move(face));
                }
                data["uvs"] = std::move(uvs);
            }
            if (!mesh.wireEdges.empty()) {
                json edges = json::array();
                for (const SceneMeshEdge& edge : mesh.wireEdges) {
                    edges.push_back({edge.a, edge.b});
                }
                data["edges"] = std::move(edges);
            }
            // Only written when enabled so existing flat-shaded files keep
            // their exact on-disk shape.
            if (mesh.smoothShading) {
                data["smoothShading"] = true;
            }
            item["mesh"] = std::move(data);
        }
        if (!object.meshRenderers.empty()) {
            json renderers = json::array();
            for (const SceneMeshRenderer& renderer : object.meshRenderers) {
                json data;
                data["id"] = renderer.id;
                data["materialFile"] = renderer.materialFile;
                data["materialMode"] = SceneMaterialModeName(renderer.materialMode);
                // Which faces this renderer draws lives here, in the renderer
                // itself, never as a per-face renderer index on the mesh.
                data["faces"] = renderer.faces;
                renderers.push_back(std::move(data));
            }
            item["meshRenderers"] = std::move(renderers);
        }
        if (object.light.has_value()) {
            const SceneLight& light = *object.light;
            json data;
            data["type"] = SceneLightTypeName(light.type);
            data["color"] = Vec3Json(light.color);
            data["mode"] = SceneLightModeName(light.mode);
            data["intensity"] = light.intensity;
            data["indirectMultiplier"] = light.indirectMultiplier;
            data["range"] = light.range;
            data["spotAngle"] = light.spotAngle;
            data["innerSpotAngle"] = light.innerSpotAngle;
            data["shape"] = SceneAreaLightShapeName(light.areaShape);
            data["width"] = light.areaWidth;
            data["height"] = light.areaHeight;
            data["radius"] = light.areaRadius;
            data["shadowType"] = SceneShadowTypeName(light.shadowType);
            data["shadowStrength"] = light.shadowStrength;
            data["shadowBias"] = light.shadowBias;
            data["shadowNormalBias"] = light.shadowNormalBias;
            data["shadowNearPlane"] = light.shadowNearPlane;
            item["light"] = std::move(data);
        }
        if (object.camera.has_value()) {
            const SceneCamera& camera = *object.camera;
            json data;
            data["clearFlags"] = SceneCameraClearFlagsName(camera.clearFlags);
            data["backgroundColor"] = Vec3Json(camera.backgroundColor);
            data["cullingMask"] = camera.cullingMask;
            data["projection"] = SceneCameraProjectionName(camera.projection);
            data["fieldOfView"] = camera.fieldOfView;
            data["orthographicSize"] = camera.orthographicSize;
            data["nearClipPlane"] = camera.nearClipPlane;
            data["farClipPlane"] = camera.farClipPlane;
            data["rect"] = {{"x", camera.rect.x},
                            {"y", camera.rect.y},
                            {"width", camera.rect.width},
                            {"height", camera.rect.height}};
            data["depth"] = camera.depth;
            data["renderingPath"] = SceneCameraRenderingPathName(camera.renderingPath);
            data["allowHDR"] = camera.allowHDR;
            data["allowMSAA"] = camera.allowMSAA;
            data["occlusionCulling"] = camera.occlusionCulling;
            item["camera"] = std::move(data);
        }
        objects.push_back(std::move(item));
    }
    document["objects"] = std::move(objects);
    if (editorCamera != nullptr && editorCamera->valid) {
        document["editorCamera"] = EditorCameraJson(*editorCamera);
    }
    return document.dump(2) + "\n";
}

bool SceneDocument::LoadFromJson(const std::string& text, SceneEditorCamera* editorCamera) {
    Reset();
    if (editorCamera != nullptr) {
        *editorCamera = SceneEditorCamera{};
    }
    bool blank = true;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            blank = false;
            break;
        }
    }
    if (blank) {
        return false;
    }
    json document;
    try {
        document = json::parse(text);
    } catch (...) {
        return false;
    }
    if (!document.is_object()) {
        return false;
    }
    if (editorCamera != nullptr && document.contains("editorCamera") &&
        document["editorCamera"].is_object()) {
        const json& camera = document["editorCamera"];
        const Vec3 invalid{std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::quiet_NaN()};
        const Vec3 position = ParseVec3(camera, "position", invalid);
        const Vec3 rawDirection = ParseVec3(camera, "direction", invalid);
        const Vec3 direction = Vec3Normalize(rawDirection);
        const float distance = camera.contains("distance")
                                   ? JsonNumber(camera["distance"],
                                                std::numeric_limits<float>::quiet_NaN())
                                   : std::numeric_limits<float>::quiet_NaN();
        const bool positionFinite = std::isfinite(position.x) &&
                                    std::isfinite(position.y) &&
                                    std::isfinite(position.z);
        const bool directionFinite = std::isfinite(direction.x) &&
                                     std::isfinite(direction.y) &&
                                     std::isfinite(direction.z) &&
                                     Vec3LengthSquared(direction) > 0.25f;
        if (positionFinite && directionFinite && std::isfinite(distance) &&
            distance > 1.0e-4f) {
            SceneEditorCamera parsed;
            parsed.position = position;
            parsed.direction = direction;
            parsed.distance = distance;
            if (camera.contains("yaw") && camera.contains("pitch")) {
                const float yaw = JsonNumber(camera["yaw"],
                                             std::numeric_limits<float>::quiet_NaN());
                const float pitch = JsonNumber(camera["pitch"],
                                               std::numeric_limits<float>::quiet_NaN());
                if (std::isfinite(yaw) && std::isfinite(pitch)) {
                    parsed.yaw = yaw;
                    parsed.pitch = pitch;
                    parsed.hasOrbitAngles = true;
                }
            }
            parsed.perspective =
                camera.contains("perspective") && camera["perspective"].is_boolean()
                    ? camera["perspective"].get<bool>()
                    : true;
            parsed.valid = true;
            *editorCamera = parsed;
        }
    }

    collections_.clear();
    objects_.clear();
    std::unordered_set<int> usedIds;
    int maxId = 0;

    if (document.contains("collections") && document["collections"].is_array()) {
        for (const json& item : document["collections"]) {
            if (!item.is_object() || !item.contains("id") || !item["id"].is_number_integer()) {
                continue;
            }
            const int id = item["id"].get<int>();
            if (id <= 0 || usedIds.count(id) > 0) {
                continue;
            }
            SceneCollection collection;
            collection.id = id;
            collection.name = item.value("name", std::string(kDefaultCollectionName));
            if (collection.name.empty()) {
                collection.name = kDefaultCollectionName;
            }
            if (item.contains("parent") && item["parent"].is_number_integer()) {
                collection.parentCollectionId = item["parent"].get<int>();
            }
            collections_.push_back(std::move(collection));
            usedIds.insert(id);
            maxId = std::max(maxId, id);
        }
    }

    int root = 0;
    if (document.contains("rootCollection") && document["rootCollection"].is_number_integer()) {
        const int candidate = document["rootCollection"].get<int>();
        if (usedIds.count(candidate) > 0) {
            root = candidate;
        }
    }
    if (root == 0) {
        for (const SceneCollection& collection : collections_) {
            if (collection.parentCollectionId == -1 ||
                collection.parentCollectionId == collection.id ||
                usedIds.count(collection.parentCollectionId) == 0) {
                root = collection.id;
                break;
            }
        }
    }
    if (root == 0 && !collections_.empty()) {
        root = collections_.front().id;
    }
    if (root == 0) {
        root = maxId + 1;
        collections_.insert(collections_.begin(), {root, kRootCollectionName, -1});
        usedIds.insert(root);
        maxId = std::max(maxId, root);
    }
    rootId_ = root;

    for (SceneCollection& collection : collections_) {
        if (collection.id == rootId_) {
            collection.parentCollectionId = -1;
        } else if (collection.parentCollectionId == -1 ||
                   collection.parentCollectionId == collection.id ||
                   !FindCollection(collection.parentCollectionId)) {
            collection.parentCollectionId = rootId_;
        }
    }
    // Break any parent cycles by attaching the offending collections to root.
    for (SceneCollection& collection : collections_) {
        if (collection.id == rootId_) {
            continue;
        }
        std::unordered_set<int> seen;
        int current = collection.id;
        size_t guard = 0;
        while (current != rootId_ && current != -1 && guard++ <= collections_.size()) {
            if (!seen.insert(current).second) {
                FindCollection(collection.id)->parentCollectionId = rootId_;
                break;
            }
            const SceneCollection* next = FindCollection(current);
            if (!next) {
                FindCollection(collection.id)->parentCollectionId = rootId_;
                break;
            }
            current = next->parentCollectionId;
        }
        if (current == -1 && collection.id != rootId_) {
            FindCollection(collection.id)->parentCollectionId = rootId_;
        }
    }
    // The root must be first for deterministic serialization.
    auto rootIt = FindCollectionIt(rootId_);
    if (rootIt != collections_.end() && rootIt != collections_.begin()) {
        SceneCollection rootCopy = *rootIt;
        collections_.erase(rootIt);
        collections_.insert(collections_.begin(), rootCopy);
    }

    if (document.contains("objects") && document["objects"].is_array()) {
        for (const json& item : document["objects"]) {
            if (!item.is_object() || !item.contains("id") || !item["id"].is_number_integer()) {
                continue;
            }
            const int id = item["id"].get<int>();
            if (id <= 0 || usedIds.count(id) > 0) {
                continue;
            }
            SceneObject object;
            object.id = id;
            object.name = item.value("name", std::string(kDefaultObjectName));
            if (object.name.empty()) {
                object.name = kDefaultObjectName;
            }
            object.collectionId = item.value("collection", rootId_);
            if (!FindCollection(object.collectionId)) {
                object.collectionId = rootId_;
            }
            if (item.contains("parent") && item["parent"].is_number_integer()) {
                object.parentObjectId = item["parent"].get<int>();
            }
            if (item.contains("transform") && item["transform"].is_object()) {
                const json& transform = item["transform"];
                object.transform.position =
                    ParseVec3(transform, "position", SceneTransform{}.position);
                object.transform.rotation =
                    ParseVec3(transform, "rotation", SceneTransform{}.rotation);
                object.transform.scale = ParseVec3(transform, "scale", SceneTransform{}.scale);
            }
            if (item.contains("parentInverse")) {
                Mat4 inverse;
                if (ParseMat4(item["parentInverse"], inverse)) {
                    object.parentInverse = inverse;
                }
            }
            // Legacy / hand-edited scenes may list components in any order,
            // duplicate Transform or omit the list entirely. Remember whether
            // Mesh / MeshRenderer / Light were requested; the physical data
            // below decides what is owned, and CanonicalizeComponents
            // restores the invariant.
            bool listedMesh = false;
            int listedMeshRendererCount = 0;
            bool listedLight = false;
            bool listedCamera = false;
            if (item.contains("components") && item["components"].is_array()) {
                for (const json& component : item["components"]) {
                    if (!component.is_string()) {
                        continue;
                    }
                    const std::string name = component.get<std::string>();
                    if (name == "Light") {
                        listedLight = true;
                    } else if (name == "Camera") {
                        listedCamera = true;
                    } else if (name == "Mesh") {
                        listedMesh = true;
                    } else if (name == "MeshRenderer" || name == "Mesh Renderer") {
                        ++listedMeshRendererCount;
                    }
                }
            }
            const std::string declaredType =
                item.value("type", std::string("Empty"));
            if (item.contains("mesh") && item["mesh"].is_object()) {
                const json& data = item["mesh"];
                SceneMesh mesh;
                constexpr size_t kMaxMeshVertices = 65536;
                constexpr size_t kMaxMeshPolygons = 65536;
                constexpr size_t kMaxMeshPolygonCorners = 300000;
                if (data.contains("vertices") && data["vertices"].is_array()) {
                    for (const json& entry : data["vertices"]) {
                        if (mesh.vertices.size() >= kMaxMeshVertices) {
                            break;
                        }
                        if (!entry.is_array() || entry.size() < 3 || !entry[0].is_number() ||
                            !entry[1].is_number() || !entry[2].is_number()) {
                            continue;
                        }
                        const float x =
                            JsonNumber(entry[0], std::numeric_limits<float>::quiet_NaN());
                        const float y =
                            JsonNumber(entry[1], std::numeric_limits<float>::quiet_NaN());
                        const float z =
                            JsonNumber(entry[2], std::numeric_limits<float>::quiet_NaN());
                        if (std::isfinite(x) && std::isfinite(y) && std::isfinite(z)) {
                            mesh.vertices.push_back({x, y, z});
                        }
                    }
                }
                auto parseIndex = [](const json& entry, uint32_t& out) {
                    if (!entry.is_number_integer()) {
                        return false;
                    }
                    if (entry.is_number_unsigned()) {
                        const uint64_t index = entry.get<uint64_t>();
                        if (index > std::numeric_limits<uint32_t>::max()) {
                            return false;
                        }
                        out = static_cast<uint32_t>(index);
                        return true;
                    }
                    const int64_t index = entry.get<int64_t>();
                    if (index < 0 ||
                        index > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
                        return false;
                    }
                    out = static_cast<uint32_t>(index);
                    return true;
                };
                size_t storedCorners = 0;
                if (data.contains("polygons") && data["polygons"].is_array()) {
                    // Primary format: every face is a closed corner loop, so a
                    // quad or n-gon stays one polygon all the way to disk.
                    for (const json& entry : data["polygons"]) {
                        if (mesh.polygons.size() >= kMaxMeshPolygons ||
                            storedCorners >= kMaxMeshPolygonCorners) {
                            break;
                        }
                        if (!entry.is_array() || entry.size() < 3 ||
                            entry.size() > kMaxMeshPolygonCorners - storedCorners) {
                            continue;
                        }
                        std::vector<uint32_t> polygon;
                        polygon.reserve(entry.size());
                        bool ok = true;
                        for (const json& corner : entry) {
                            uint32_t index = 0;
                            if (!parseIndex(corner, index)) {
                                ok = false;
                                break;
                            }
                            polygon.push_back(index);
                        }
                        // Drop loops with out-of-range or repeated corners,
                        // keeping only real polygons in the document.
                        if (ok && IsValidMeshPolygon(mesh.vertices, polygon)) {
                            storedCorners += polygon.size();
                            mesh.polygons.push_back(std::move(polygon));
                        }
                    }
                } else if (data.contains("triangles") && data["triangles"].is_array()) {
                    // Backwards compatibility: older .iscene files stored a
                    // flat triangle list. Each surviving triangle becomes a
                    // three-corner polygon.
                    constexpr size_t kMaxLegacyTriangleIndices = 300000;
                    std::vector<uint32_t> raw;
                    raw.reserve(std::min(data["triangles"].size(),
                                         kMaxLegacyTriangleIndices));
                    for (const json& entry : data["triangles"]) {
                        if (raw.size() >= kMaxLegacyTriangleIndices) {
                            break;
                        }
                        uint32_t index = 0;
                        raw.push_back(parseIndex(entry, index)
                                          ? index
                                          : std::numeric_limits<uint32_t>::max());
                    }
                    for (size_t i = 0; i + 2 < raw.size(); i += 3) {
                        std::vector<uint32_t> triangle{raw[i], raw[i + 1], raw[i + 2]};
                        if (IsValidMeshPolygon(mesh.vertices, triangle)) {
                            mesh.polygons.push_back(std::move(triangle));
                        }
                    }
                    // The built-in cube used to be saved as twelve triangles.
                    // Recognise that exact topology and restore its six quads
                    // so old scenes open with real polygon faces too.
                    static const uint32_t kLegacyCubeTopology[36] = {
                        0, 3, 2, 0, 2, 1, 4, 5, 6, 4, 6, 7,
                        0, 1, 5, 0, 5, 4, 3, 7, 6, 3, 6, 2,
                        0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5,
                    };
                    bool legacyCube = mesh.polygons.size() == 12;
                    for (size_t i = 0; legacyCube && i < 12; ++i) {
                        const std::vector<uint32_t>& face = mesh.polygons[i];
                        legacyCube = face.size() == 3 &&
                                     face[0] == kLegacyCubeTopology[i * 3] &&
                                     face[1] == kLegacyCubeTopology[i * 3 + 1] &&
                                     face[2] == kLegacyCubeTopology[i * 3 + 2];
                    }
                    if (legacyCube) {
                        mesh.polygons = MakeCubeSceneMesh().polygons;
                    }
                }
                if (data.contains("edges") && data["edges"].is_array()) {
                    // Wire-only edges (for example from extruding single
                    // vertices) are stored as index pairs above the polygons.
                    constexpr size_t kMaxWireEdges = 200000;
                    for (const json& entry : data["edges"]) {
                        if (mesh.wireEdges.size() >= kMaxWireEdges) {
                            break;
                        }
                        if (!entry.is_array() || entry.size() != 2) {
                            continue;
                        }
                        uint32_t a = 0;
                        uint32_t b = 0;
                        if (!parseIndex(entry[0], a) || !parseIndex(entry[1], b) || a == b ||
                            a >= mesh.vertices.size() || b >= mesh.vertices.size()) {
                            continue;
                        }
                        if (a > b) {
                            std::swap(a, b);
                        }
                        mesh.wireEdges.push_back({a, b});
                    }
                }
                if (data.contains("uvs") && data["uvs"].is_array() &&
                    data["uvs"].size() == mesh.polygons.size()) {
                    bool validLayer = true;
                    std::vector<std::vector<Vec2>> parsedUVs;
                    parsedUVs.reserve(mesh.polygons.size());
                    for (size_t p = 0; p < mesh.polygons.size() && validLayer; ++p) {
                        const json& face = data["uvs"][p];
                        if (!face.is_array() || face.size() != mesh.polygons[p].size()) {
                            validLayer = false;
                            break;
                        }
                        std::vector<Vec2> uvs;
                        uvs.reserve(face.size());
                        for (const json& entry : face) {
                            if (!entry.is_array() || entry.size() < 2 ||
                                !entry[0].is_number() || !entry[1].is_number()) {
                                validLayer = false;
                                break;
                            }
                            const float u = JsonNumber(entry[0],
                                                       std::numeric_limits<float>::quiet_NaN());
                            const float v = JsonNumber(entry[1],
                                                       std::numeric_limits<float>::quiet_NaN());
                            if (!std::isfinite(u) || !std::isfinite(v)) {
                                validLayer = false;
                                break;
                            }
                            uvs.push_back({std::clamp(u, -1024.0f, 1024.0f),
                                           std::clamp(v, -1024.0f, 1024.0f)});
                        }
                        if (!validLayer) {
                            break;
                        }
                        parsedUVs.push_back(std::move(uvs));
                    }
                    if (validLayer) {
                        mesh.polygonUVs = std::move(parsedUVs);
                    }
                }
                if (data.contains("smoothShading") && data["smoothShading"].is_boolean()) {
                    mesh.smoothShading = data["smoothShading"].get<bool>();
                }
                SceneMeshEnsureUVs(mesh);
                if (!mesh.vertices.empty() &&
                    (!mesh.polygons.empty() || !mesh.wireEdges.empty())) {
                    object.mesh = std::move(mesh);
                }
            }
            const bool declaredSphere = declaredType == "Sphere";
            const bool declaredShape = declaredType == "Cube" || declaredSphere;
            if (!object.mesh.has_value() && (listedMesh || declaredShape)) {
                object.mesh = declaredSphere ? MakeSphereSceneMesh() : MakeCubeSceneMesh();
            }
            if (object.mesh.has_value()) {
                object.shapeKind =
                    declaredSphere ? SceneShapeKind::Sphere : SceneShapeKind::Cube;
            }
            const size_t polygonCount =
                object.mesh.has_value() ? object.mesh->polygons.size() : 0;
            // Parses the shared renderer fields. Returns whether the entry
            // carried an explicit "faces" list; the legacy single-renderer
            // format has none and defaults to all polygons.
            const auto parseRenderer = [&](const json& data, bool& hasFaces) {
                SceneMeshRenderer renderer = MakeDefaultSceneMeshRenderer();
                hasFaces = false;
                if (data.contains("id") && data["id"].is_string()) {
                    renderer.id = data["id"].get<std::string>();
                }
                if (data.contains("materialFile") && data["materialFile"].is_string()) {
                    renderer.materialFile =
                        TrimSceneMaterialFile(data["materialFile"].get<std::string>());
                    if (renderer.materialFile.size() > 260) {
                        renderer.materialFile.resize(260);
                    }
                }
                if (data.contains("materialMode") && data["materialMode"].is_string()) {
                    SceneMaterialMode parsedMode = renderer.materialMode;
                    if (ParseSceneMaterialModeName(data["materialMode"].get<std::string>(),
                                                   parsedMode)) {
                        renderer.materialMode = parsedMode;
                    }
                }
                if (data.contains("faces") && data["faces"].is_array()) {
                    hasFaces = true;
                    for (const json& entry : data["faces"]) {
                        if (!entry.is_number_integer()) {
                            continue;
                        }
                        const int64_t face = entry.get<int64_t>();
                        if (face >= 0 && static_cast<uint64_t>(face) < polygonCount) {
                            renderer.faces.push_back(static_cast<uint32_t>(face));
                        }
                    }
                }
                return renderer;
            };
            struct ParsedRenderer {
                SceneMeshRenderer renderer;
                bool hasFaces = false;
            };
            std::vector<ParsedRenderer> parsedRenderers;
            if (item.contains("meshRenderers") && item["meshRenderers"].is_array()) {
                constexpr size_t kMaxMeshRenderers = 256;
                for (const json& entry : item["meshRenderers"]) {
                    if (parsedRenderers.size() >= kMaxMeshRenderers) {
                        break;
                    }
                    if (!entry.is_object()) {
                        continue;
                    }
                    ParsedRenderer parsed;
                    parsed.renderer = parseRenderer(entry, parsed.hasFaces);
                    parsedRenderers.push_back(std::move(parsed));
                }
            } else if (item.contains("meshRenderer") && item["meshRenderer"].is_object()) {
                ParsedRenderer parsed;
                parsed.renderer = parseRenderer(item["meshRenderer"], parsed.hasFaces);
                parsedRenderers.push_back(std::move(parsed));
            }
            if (parsedRenderers.empty() && (listedMeshRendererCount > 0 || declaredShape)) {
                const int count = std::max(listedMeshRendererCount, 1);
                for (int i = 0; i < count; ++i) {
                    ParsedRenderer parsed;
                    parsed.renderer = MakeDefaultSceneMeshRenderer();
                    parsedRenderers.push_back(std::move(parsed));
                }
            }
            // Repair ids and face ownership: ids are trimmed, non-empty and
            // unique per object; each polygon belongs to at most one renderer;
            // a renderer without an explicit face list defaults to all faces
            // only when it is the first one.
            std::unordered_set<uint32_t> claimedFaces;
            for (size_t r = 0; r < parsedRenderers.size(); ++r) {
                SceneMeshRenderer renderer = std::move(parsedRenderers[r].renderer);
                std::string normalized;
                std::string ignored;
                bool validId = NormalizeMeshRendererId(renderer.id, normalized, ignored);
                bool duplicateId = false;
                if (validId) {
                    for (const SceneMeshRenderer& existing : object.meshRenderers) {
                        if (existing.id == normalized) {
                            duplicateId = true;
                            break;
                        }
                    }
                }
                if (validId && !duplicateId) {
                    renderer.id = normalized;
                } else if (validId) {
                    // A repeated 编号 is repaired with a numeric suffix that
                    // keeps the user's original text.
                    renderer.id = SceneObjectUniqueMeshRendererId(object, normalized);
                } else {
                    renderer.id = SceneObjectUniqueMeshRendererId(
                        object, r == 0 ? std::string("默认")
                                       : "材质 " + std::to_string(r + 1));
                }
                std::vector<uint32_t> faces;
                if (parsedRenderers[r].hasFaces) {
                    std::sort(renderer.faces.begin(), renderer.faces.end());
                    renderer.faces.erase(std::unique(renderer.faces.begin(), renderer.faces.end()),
                                         renderer.faces.end());
                    for (uint32_t face : renderer.faces) {
                        if (claimedFaces.insert(face).second) {
                            faces.push_back(face);
                        }
                    }
                } else if (r == 0) {
                    for (size_t p = 0; p < polygonCount; ++p) {
                        claimedFaces.insert(static_cast<uint32_t>(p));
                        faces.push_back(static_cast<uint32_t>(p));
                    }
                }
                renderer.faces = std::move(faces);
                object.meshRenderers.push_back(std::move(renderer));
            }
            if (item.contains("light") && item["light"].is_object()) {
                const json& data = item["light"];
                static const char* const kTypes[] = {"Directional", "Point", "Spot", "Area"};
                static const char* const kModes[] = {"Realtime", "Mixed", "Baked"};
                static const char* const kShapes[] = {"Rectangle", "Disc"};
                static const char* const kShadows[] = {"No Shadows", "Hard Shadows",
                                                       "Soft Shadows"};
                const auto type = static_cast<SceneLightType>(ParseEnumValue(
                    data.value("type", json("Point")), kTypes, 4,
                    static_cast<int>(SceneLightType::Point)));
                SceneLight light = MakeDefaultSceneLight(type);
                light.type = type;
                if (data.contains("color")) {
                    const Vec3 color = ParseVec3(data, "color", light.color);
                    light.color = {std::clamp(color.x, 0.0f, 1.0f),
                                   std::clamp(color.y, 0.0f, 1.0f),
                                   std::clamp(color.z, 0.0f, 1.0f)};
                }
                light.mode = static_cast<SceneLightMode>(ParseEnumValue(
                    data.value("mode", json(SceneLightModeName(light.mode))), kModes, 3,
                    static_cast<int>(light.mode)));
                light.intensity = std::max(0.0f, JsonNumber(data.value("intensity", json(light.intensity)), light.intensity));
                light.indirectMultiplier = std::max(
                    0.0f, JsonNumber(data.value("indirectMultiplier", json(light.indirectMultiplier)),
                                     light.indirectMultiplier));
                const float range =
                    JsonNumber(data.value("range", json(light.range)), light.range);
                light.range = range > 0.0001f ? range : 10.0f;
                light.spotAngle = std::clamp(
                    JsonNumber(data.value("spotAngle", json(light.spotAngle)), light.spotAngle),
                    1.0f, 179.0f);
                light.innerSpotAngle = std::clamp(
                    JsonNumber(data.value("innerSpotAngle", json(light.innerSpotAngle)),
                               light.innerSpotAngle),
                    0.0f, light.spotAngle);
                light.areaShape = static_cast<SceneAreaLightShape>(ParseEnumValue(
                    data.value("shape", json(SceneAreaLightShapeName(light.areaShape))), kShapes,
                    2, static_cast<int>(light.areaShape)));
                const float width =
                    JsonNumber(data.value("width", json(light.areaWidth)), light.areaWidth);
                const float height =
                    JsonNumber(data.value("height", json(light.areaHeight)), light.areaHeight);
                const float radius =
                    JsonNumber(data.value("radius", json(light.areaRadius)), light.areaRadius);
                light.areaWidth = width > 0.0001f ? width : 1.0f;
                light.areaHeight = height > 0.0001f ? height : 1.0f;
                light.areaRadius = radius > 0.0001f ? radius : 1.0f;
                light.shadowType = static_cast<SceneShadowType>(ParseEnumValue(
                    data.value("shadowType", json(SceneShadowTypeName(light.shadowType))),
                    kShadows, 3, static_cast<int>(light.shadowType)));
                light.shadowStrength = std::clamp(
                    JsonNumber(data.value("shadowStrength", json(light.shadowStrength)),
                               light.shadowStrength),
                    0.0f, 1.0f);
                light.shadowBias = std::clamp(
                    JsonNumber(data.value("shadowBias", json(light.shadowBias)), light.shadowBias),
                    0.0f, 2.0f);
                light.shadowNormalBias = std::clamp(
                    JsonNumber(data.value("shadowNormalBias", json(light.shadowNormalBias)),
                               light.shadowNormalBias),
                    0.0f, 3.0f);
                light.shadowNearPlane = std::clamp(
                    JsonNumber(data.value("shadowNearPlane", json(light.shadowNearPlane)),
                               light.shadowNearPlane),
                    0.1f, 10.0f);
                if (type == SceneLightType::Area) {
                    light.mode = SceneLightMode::Baked;
                }
                object.light = light;
            } else if (listedLight || declaredType == "Light") {
                // A Light component without stored data (or a bare "Light"
                // object) receives Unity's default Point light.
                object.light = MakeDefaultSceneLight(SceneLightType::Point);
            }
            if (item.contains("camera") && item["camera"].is_object()) {
                const json& data = item["camera"];
                SceneCamera camera = MakeDefaultSceneCamera();
                const auto readBool = [&](const char* key, bool fallback) {
                    return data.contains(key) && data[key].is_boolean()
                               ? data[key].get<bool>()
                               : fallback;
                };
                if (data.contains("clearFlags")) {
                    const json& value = data["clearFlags"];
                    static const char* const kFlags[] = {
                        "skybox", "solidcolor", "depthonly", "dontclear"};
                    if (value.is_number_integer()) {
                        const int64_t raw = value.get<int64_t>();
                        // Unity serializes CameraClearFlags as 1..4.
                        if (raw >= 1 && raw <= 4) {
                            camera.clearFlags =
                                static_cast<SceneCameraClearFlags>(static_cast<int>(raw - 1));
                        }
                    } else if (value.is_string()) {
                        std::string compact;
                        for (char c : value.get<std::string>()) {
                            if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
                                compact.push_back(static_cast<char>(
                                    std::tolower(static_cast<unsigned char>(c))));
                            }
                        }
                        if (compact == "color") {
                            compact = "solidcolor";
                        } else if (compact == "depth") {
                            compact = "depthonly";
                        } else if (compact == "nothing") {
                            compact = "dontclear";
                        }
                        for (int i = 0; i < 4; ++i) {
                            if (compact == kFlags[i]) {
                                camera.clearFlags = static_cast<SceneCameraClearFlags>(i);
                                break;
                            }
                        }
                    }
                }
                if (data.contains("backgroundColor")) {
                    const Vec3 color =
                        ParseVec3(data, "backgroundColor", camera.backgroundColor);
                    camera.backgroundColor = {std::clamp(color.x, 0.0f, 1.0f),
                                              std::clamp(color.y, 0.0f, 1.0f),
                                              std::clamp(color.z, 0.0f, 1.0f)};
                }
                if (data.contains("cullingMask")) {
                    const json& value = data["cullingMask"];
                    if (value.is_number_unsigned()) {
                        const uint64_t bits = value.get<uint64_t>();
                        const uint32_t low = static_cast<uint32_t>(bits & 0xFFFFFFFFull);
                        camera.cullingMask = low <= 0x7FFFFFFFu
                                                 ? static_cast<int32_t>(low)
                                                 : static_cast<int32_t>(
                                                       static_cast<int64_t>(low) -
                                                       0x100000000ll);
                    } else if (value.is_number_integer()) {
                        const int64_t raw = value.get<int64_t>();
                        camera.cullingMask = static_cast<int32_t>(std::clamp<int64_t>(
                            raw, std::numeric_limits<int32_t>::min(),
                            std::numeric_limits<int32_t>::max()));
                    } else if (value.is_string()) {
                        try {
                            const std::string text = TrimWhitespace(value.get<std::string>());
                            size_t used = 0;
                            const long long parsed = std::stoll(text, &used, 0);
                            if (used == text.size()) {
                                camera.cullingMask = static_cast<int32_t>(
                                    static_cast<uint32_t>(static_cast<uint64_t>(parsed)));
                            }
                        } catch (...) {
                        }
                    }
                }
                if (data.contains("projection")) {
                    static const char* const kProjections[] = {"Perspective", "Orthographic"};
                    camera.projection = static_cast<SceneCameraProjection>(ParseEnumValue(
                        data["projection"], kProjections, 2,
                        static_cast<int>(camera.projection)));
                } else if (data.contains("orthographic") && data["orthographic"].is_boolean()) {
                    camera.projection = data["orthographic"].get<bool>()
                                            ? SceneCameraProjection::Orthographic
                                            : SceneCameraProjection::Perspective;
                }
                camera.fieldOfView = std::clamp(
                    JsonNumber(data.value("fieldOfView", json(camera.fieldOfView)),
                               camera.fieldOfView),
                    1.0f, 179.0f);
                const float orthoSize =
                    JsonNumber(data.value("orthographicSize", json(camera.orthographicSize)),
                               camera.orthographicSize);
                camera.orthographicSize = orthoSize > 0.0001f ? orthoSize : 5.0f;
                const float nearPlane =
                    JsonNumber(data.value("nearClipPlane", json(camera.nearClipPlane)),
                               camera.nearClipPlane);
                camera.nearClipPlane = nearPlane > 0.0001f ? nearPlane : 0.3f;
                const float farPlane =
                    JsonNumber(data.value("farClipPlane", json(camera.farClipPlane)),
                               camera.farClipPlane);
                camera.farClipPlane =
                    farPlane > camera.nearClipPlane + 0.0001f
                        ? farPlane
                        : std::max(1000.0f, camera.nearClipPlane + 1.0f);
                if (data.contains("rect")) {
                    const json& rect = data["rect"];
                    float x = camera.rect.x;
                    float y = camera.rect.y;
                    float width = camera.rect.width;
                    float height = camera.rect.height;
                    if (rect.is_object()) {
                        x = JsonNumber(rect.value("x", json(x)), x);
                        y = JsonNumber(rect.value("y", json(y)), y);
                        width = JsonNumber(rect.value("width", json(width)), width);
                        height = JsonNumber(rect.value("height", json(height)), height);
                    } else if (rect.is_array() && rect.size() >= 4) {
                        x = JsonNumber(rect[0], x);
                        y = JsonNumber(rect[1], y);
                        width = JsonNumber(rect[2], width);
                        height = JsonNumber(rect[3], height);
                    }
                    camera.rect.x = std::clamp(x, 0.0f, 1.0f);
                    camera.rect.y = std::clamp(y, 0.0f, 1.0f);
                    camera.rect.width =
                        width > 0.0f ? std::clamp(width, 1.0e-4f, 1.0f) : 1.0f;
                    camera.rect.height =
                        height > 0.0f ? std::clamp(height, 1.0e-4f, 1.0f) : 1.0f;
                }
                camera.depth =
                    JsonNumber(data.value("depth", json(camera.depth)), camera.depth);
                if (data.contains("renderingPath")) {
                    static const char* const kPaths[] = {
                        "Use Graphics Settings", "Vertex Lit", "Forward", "Deferred"};
                    camera.renderingPath = static_cast<SceneCameraRenderingPath>(
                        ParseEnumValue(data["renderingPath"], kPaths, 4,
                                       static_cast<int>(camera.renderingPath)));
                }
                camera.allowHDR = readBool("allowHDR", camera.allowHDR);
                camera.allowMSAA = readBool("allowMSAA", camera.allowMSAA);
                camera.occlusionCulling =
                    readBool("occlusionCulling", camera.occlusionCulling);
                object.camera = camera;
            } else if (listedCamera || declaredType == "Camera") {
                object.camera = MakeDefaultSceneCamera();
            }
            CanonicalizeComponents(object);
            objects_.push_back(std::move(object));
            usedIds.insert(id);
            maxId = std::max(maxId, id);
        }
    }
    nextId_ = maxId + 1;

    for (SceneObject& object : objects_) {
        if (object.parentObjectId == object.id || !FindObject(object.parentObjectId)) {
            object.parentObjectId = -1;
            object.parentInverse = IdentityMat4();
            continue;
        }
        if (object.parentObjectId == -1) {
            continue;
        }
        bool cycle = false;
        int current = object.parentObjectId;
        size_t guard = 0;
        while (current != -1 && guard++ <= objects_.size()) {
            if (current == object.id) {
                cycle = true;
                break;
            }
            const SceneObject* parent = FindObject(current);
            if (!parent) {
                break;
            }
            current = parent->parentObjectId;
        }
        if (cycle) {
            object.parentObjectId = -1;
            object.parentInverse = IdentityMat4();
        }
    }
    // A child object always shares its parent's collection.
    std::function<void(int, int)> syncCollection = [&](int objectId, int collectionId) {
        SceneObject* object = FindObject(objectId);
        if (!object) {
            return;
        }
        object->collectionId = collectionId;
        const std::vector<int> children = ChildObjectIds(objectId);
        for (int child : children) {
            syncCollection(child, collectionId);
        }
    };
    for (const SceneObject& object : objects_) {
        if (object.parentObjectId == -1) {
            const int collection =
                FindCollection(object.collectionId) ? object.collectionId : rootId_;
            syncCollection(object.id, collection);
        }
    }
    return true;
}

bool SceneDocument::LoadFromFile(const std::filesystem::path& path,
                                 SceneEditorCamera* editorCamera) {
    Reset();
    if (editorCamera != nullptr) {
        *editorCamera = SceneEditorCamera{};
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return LoadFromJson(buffer.str(), editorCamera);
}

bool SceneDocument::SaveToFile(const std::filesystem::path& path,
                               const SceneEditorCamera* editorCamera) const {
    if (path.empty()) {
        return false;
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream << ToJson(editorCamera);
    stream.flush();
    return stream.good();
}

bool SceneDocument::SaveEditorCameraOnly(const std::filesystem::path& path,
                                         const SceneEditorCamera& editorCamera) {
    if (path.empty() || !editorCamera.valid) {
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return false;
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    input.close();
    const std::string text = buffer.str();
    bool blank = true;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            blank = false;
            break;
        }
    }
    json document = json::object();
    if (!blank) {
        try {
            document = json::parse(text);
        } catch (...) {
            return false;
        }
        if (!document.is_object()) {
            return false;
        }
    }
    document["editorCamera"] = EditorCameraJson(editorCamera);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream << document.dump(2) << '\n';
    stream.flush();
    return stream.good();
}

} // namespace intro
