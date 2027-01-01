// Scene constants, validation, JSON/value helpers, vector math, and component utilities.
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
                                                           : std::string(Tr("贴图"));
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
    if (object.ui.has_value()) {
        object.components.push_back(SceneUiComponentType(object.ui->type));
    }
    for (int i = 0; i < object.ColliderCount(); ++i) {
        object.components.push_back(SceneComponentType::Collider);
    }
    if (object.rigidbody.has_value()) {
        object.components.push_back(SceneComponentType::Rigidbody);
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
    case SceneComponentType::UIImage:
        return "UIImage";
    case SceneComponentType::UIText:
        return "UIText";
    case SceneComponentType::UIButton:
        return "UIButton";
    case SceneComponentType::UICheckbox:
        return "UICheckbox";
    case SceneComponentType::UISlider:
        return "UISlider";
    case SceneComponentType::UIInputField:
        return "UIInputField";
    case SceneComponentType::UIPanel:
        return "UIPanel";
    case SceneComponentType::Collider:
        return "Collider";
    case SceneComponentType::Rigidbody:
        return "Rigidbody";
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
    case SceneComponentType::UIImage:
        return "UI 图片";
    case SceneComponentType::UIText:
        return "UI 文本";
    case SceneComponentType::UIButton:
        return "UI 按钮";
    case SceneComponentType::UICheckbox:
        return "UI 复选框";
    case SceneComponentType::UISlider:
        return "UI 滑动条";
    case SceneComponentType::UIInputField:
        return "UI 输入框";
    case SceneComponentType::UIPanel:
        return "UI 面板";
    case SceneComponentType::Collider:
        return "Collider";
    case SceneComponentType::Rigidbody:
        return "Rigidbody";
    }
    return "Transform";
}

bool SceneComponentIsPhysics(SceneComponentType type) {
    return type == SceneComponentType::Collider || type == SceneComponentType::Rigidbody;
}

const char* SceneColliderShapeName(SceneColliderShape shape) {
    switch (shape) {
    case SceneColliderShape::Auto: return "Auto";
    case SceneColliderShape::Box: return "Box";
    case SceneColliderShape::Capsule: return "Capsule";
    }
    return "Auto";
}

const char* SceneColliderShapeDisplayName(SceneColliderShape shape) {
    switch (shape) {
    case SceneColliderShape::Auto: return "自动（网格）";
    case SceneColliderShape::Box: return "正方体";
    case SceneColliderShape::Capsule: return "胶囊";
    }
    return "自动（网格）";
}

const char* SceneCapsuleDirectionName(SceneCapsuleDirection direction) {
    switch (direction) {
    case SceneCapsuleDirection::X: return "X";
    case SceneCapsuleDirection::Y: return "Y";
    case SceneCapsuleDirection::Z: return "Z";
    }
    return "Y";
}

SceneCollider MakeDefaultSceneCollider() {
    return SceneCollider{};
}

SceneRigidbody MakeDefaultSceneRigidbody() {
    return SceneRigidbody{};
}

bool SceneMeshLocalBounds(const SceneMesh& mesh, Vec3& min, Vec3& max) {
    if (mesh.vertices.empty()) {
        return false;
    }
    min = mesh.vertices.front();
    max = min;
    for (const Vec3& v : mesh.vertices) {
        min.x = std::min(min.x, v.x);
        min.y = std::min(min.y, v.y);
        min.z = std::min(min.z, v.z);
        max.x = std::max(max.x, v.x);
        max.y = std::max(max.y, v.y);
        max.z = std::max(max.z, v.z);
    }
    return true;
}
