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

const char* SceneCameraProjectionName(SceneCameraProjection projection) {
    switch (projection) {
    case SceneCameraProjection::Perspective:
        return "Perspective";
    case SceneCameraProjection::Orthographic:
        return "Orthographic";
    }
    return "Perspective";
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
