namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

constexpr Color kAxisXColor{0xE5, 0x48, 0x4D, 255};
constexpr Color kAxisYColor{0x5F, 0xBF, 0x4A, 255};
constexpr Color kAxisZColor{0x4A, 0x80, 0xE0, 255};

// Order of the ＋ 添加组件 picker. Camera is appended after the existing
// entries so their positions stay stable.
constexpr SceneComponentType kComponentPickerTypes[] = {
    SceneComponentType::Transform, SceneComponentType::Light, SceneComponentType::Mesh,
    SceneComponentType::MeshRenderer, SceneComponentType::Camera};
constexpr int kComponentPickerCount =
    static_cast<int>(sizeof(kComponentPickerTypes) / sizeof(kComponentPickerTypes[0]));

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

std::string TrimNumberText(const std::string& text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && (text[start] == ' ' || text[start] == '\t')) {
        ++start;
    }
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) {
        --end;
    }
    return text.substr(start, end - start);
}

std::string FormatSceneNumber(float value) {
    if (!std::isfinite(value)) {
        return "0";
    }
    if (std::fabs(value) < 0.0000005f) {
        value = 0.0f;
    }
    char buffer[64]{};
    std::snprintf(buffer, sizeof(buffer), "%.6g", static_cast<double>(value));
    return std::string(buffer);
}

bool ParseSceneNumber(const std::string& raw, float& out) {
    const std::string text = TrimNumberText(raw);
    if (text.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || errno == ERANGE || !std::isfinite(parsed)) {
        return false;
    }
    const float converted = static_cast<float>(parsed);
    if (!std::isfinite(converted)) {
        return false;
    }
    out = converted == 0.0f ? 0.0f : converted;
    return true;
}

bool IsTransformField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::PositionX) &&
           static_cast<int>(field) <= static_cast<int>(ScenePropertyField::ScaleZ);
}

bool IsLightField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::LightType) &&
           static_cast<int>(field) <= static_cast<int>(ScenePropertyField::ShadowNearPlane);
}

bool IsMeshRendererField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::MeshRendererId) &&
           static_cast<int>(field) <= static_cast<int>(ScenePropertyField::MeshRendererMaterialMode);
}

bool IsCameraField(ScenePropertyField field) {
    return static_cast<int>(field) >=
               static_cast<int>(ScenePropertyField::CameraBackgroundColor) &&
           static_cast<int>(field) <=
               static_cast<int>(ScenePropertyField::CameraViewportHeight);
}

bool IsMeshRendererToggle(ScenePropertyField field) {
    (void)field;
    return false;
}

bool IsLightEnumField(ScenePropertyField field) {
    return field == ScenePropertyField::LightType || field == ScenePropertyField::LightMode ||
           field == ScenePropertyField::LightAreaShape ||
           field == ScenePropertyField::ShadowType;
}

bool IsCameraEnumField(ScenePropertyField field) {
    return field == ScenePropertyField::CameraProjection;
}

bool IsSceneEnumField(ScenePropertyField field) {
    return IsLightEnumField(field) || IsCameraEnumField(field) ||
           field == ScenePropertyField::MeshRendererMaterialMode;
}

int SceneEnumOptionCount(ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::LightType:
        return 4;
    case ScenePropertyField::LightMode:
        return 3;
    case ScenePropertyField::LightAreaShape:
        return 2;
    case ScenePropertyField::ShadowType:
        return 3;
    case ScenePropertyField::MeshRendererMaterialMode:
        return 2;
    case ScenePropertyField::CameraProjection:
        return 2;
    default:
        return 0;
    }
}

std::string SceneEnumOptionLabel(ScenePropertyField field, int optionIndex) {
    switch (field) {
    case ScenePropertyField::LightType:
        if (optionIndex >= 0 && optionIndex < 4) {
            return SceneLightTypeDisplayName(static_cast<SceneLightType>(optionIndex));
        }
        break;
    case ScenePropertyField::LightMode:
        if (optionIndex >= 0 && optionIndex < 3) {
            return SceneLightModeDisplayName(static_cast<SceneLightMode>(optionIndex));
        }
        break;
    case ScenePropertyField::LightAreaShape:
        if (optionIndex >= 0 && optionIndex < 2) {
            return SceneAreaLightShapeDisplayName(
                static_cast<SceneAreaLightShape>(optionIndex));
        }
        break;
    case ScenePropertyField::ShadowType:
        if (optionIndex >= 0 && optionIndex < 3) {
            return SceneShadowTypeDisplayName(static_cast<SceneShadowType>(optionIndex));
        }
        break;
    case ScenePropertyField::MeshRendererMaterialMode:
        if (optionIndex >= 0 && optionIndex < 2) {
            return SceneMaterialModeLabel(optionIndex == 0 ? SceneMaterialMode::Realtime
                                                           : SceneMaterialMode::Baked);
        }
        break;
    case ScenePropertyField::CameraProjection:
        if (optionIndex >= 0 && optionIndex < 2) {
            return SceneCameraProjectionDisplayName(
                static_cast<SceneCameraProjection>(optionIndex));
        }
        break;
    default:
        break;
    }
    return {};
}

int SceneEnumCurrentIndex(const SceneObject& object, ScenePropertyField field) {
    if (field == ScenePropertyField::MeshRendererMaterialMode) {
        return object.meshRenderers.empty()
                   ? -1
                   : static_cast<int>(object.meshRenderers.front().materialMode);
    }
    if (IsCameraField(field)) {
        if (!object.camera.has_value()) {
            return -1;
        }
        const SceneCamera& camera = *object.camera;
        if (field == ScenePropertyField::CameraProjection) {
            return static_cast<int>(camera.projection);
        }
        return -1;
    }
    if (!object.light.has_value()) {
        return -1;
    }
    const SceneLight& light = *object.light;
    switch (field) {
    case ScenePropertyField::LightType:
        return static_cast<int>(light.type);
    case ScenePropertyField::LightMode:
        return light.type == SceneLightType::Area ? static_cast<int>(SceneLightMode::Baked)
                                                  : static_cast<int>(light.mode);
    case ScenePropertyField::LightAreaShape:
        return static_cast<int>(light.areaShape);
    case ScenePropertyField::ShadowType:
        return static_cast<int>(light.shadowType);
    default:
        return -1;
    }
}

float SceneLightFieldValue(const SceneLight& light, ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::LightIntensity:
        return light.intensity;
    case ScenePropertyField::LightIndirectMultiplier:
        return light.indirectMultiplier;
    case ScenePropertyField::LightRange:
        return light.range;
    case ScenePropertyField::LightSpotAngle:
        return light.spotAngle;
    case ScenePropertyField::LightInnerSpotAngle:
        return light.innerSpotAngle;
    case ScenePropertyField::LightWidth:
        return light.areaWidth;
    case ScenePropertyField::LightHeight:
        return light.areaHeight;
    case ScenePropertyField::LightRadius:
        return light.areaRadius;
    case ScenePropertyField::ShadowStrength:
        return light.shadowStrength;
    case ScenePropertyField::ShadowBias:
        return light.shadowBias;
    case ScenePropertyField::ShadowNormalBias:
        return light.shadowNormalBias;
    case ScenePropertyField::ShadowNearPlane:
        return light.shadowNearPlane;
    default:
        return 0.0f;
    }
}

// Applies a Unity Light range/limit rule. Returns false without touching the
// light when the value is outside the inspector's allowed range.
bool SetSceneLightFieldValue(SceneLight& light, ScenePropertyField field, float value,
                             std::string& error) {
    auto reject = [&](const char* message) {
        error = message;
        return false;
    };
    switch (field) {
    case ScenePropertyField::LightIntensity:
        if (value < 0.0f) {
            return reject("强度不能小于 0");
        }
        light.intensity = value;
        break;
    case ScenePropertyField::LightIndirectMultiplier:
        if (value < 0.0f) {
            return reject("间接乘数不能小于 0");
        }
        light.indirectMultiplier = value;
        break;
    case ScenePropertyField::LightRange:
        if (value <= 0.0f) {
            return reject("范围必须大于 0");
        }
        light.range = value;
        break;
    case ScenePropertyField::LightSpotAngle:
        if (value < 1.0f || value > 179.0f) {
            return reject("聚光角度需在 1 到 179 之间");
        }
        light.spotAngle = value;
        if (light.innerSpotAngle > value) {
            light.innerSpotAngle = value;
        }
        break;
    case ScenePropertyField::LightInnerSpotAngle:
        if (value <= 0.0f || value > light.spotAngle) {
            return reject("内聚角度需在 0 到聚光角度之间");
        }
        light.innerSpotAngle = value;
        break;
    case ScenePropertyField::LightWidth:
        if (value <= 0.0f) {
            return reject("宽度必须大于 0");
        }
        light.areaWidth = value;
        break;
    case ScenePropertyField::LightHeight:
        if (value <= 0.0f) {
            return reject("高度必须大于 0");
        }
        light.areaHeight = value;
        break;
    case ScenePropertyField::LightRadius:
        if (value <= 0.0f) {
            return reject("半径必须大于 0");
        }
        light.areaRadius = value;
        break;
    case ScenePropertyField::ShadowStrength:
        if (value < 0.0f || value > 1.0f) {
            return reject("阴影强度需在 0 到 1 之间");
        }
        light.shadowStrength = value;
        break;
    case ScenePropertyField::ShadowBias:
        if (value < 0.0f || value > 2.0f) {
            return reject("偏移需在 0 到 2 之间");
        }
        light.shadowBias = value;
        break;
    case ScenePropertyField::ShadowNormalBias:
        if (value < 0.0f || value > 3.0f) {
            return reject("法线偏移需在 0 到 3 之间");
        }
        light.shadowNormalBias = value;
        break;
    case ScenePropertyField::ShadowNearPlane:
        if (value < 0.1f || value > 10.0f) {
            return reject("近裁剪面需在 0.1 到 10 之间");
        }
        light.shadowNearPlane = value;
        break;
    default:
        return false;
    }
    return true;
}

float SceneCameraFieldValue(const SceneCamera& camera, ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::CameraFieldOfView:
        return camera.fieldOfView;
    case ScenePropertyField::CameraOrthographicSize:
        return camera.orthographicSize;
    case ScenePropertyField::CameraNearClipPlane:
        return camera.nearClipPlane;
    case ScenePropertyField::CameraFarClipPlane:
        return camera.farClipPlane;
    case ScenePropertyField::CameraViewportX:
        return camera.rect.x;
    case ScenePropertyField::CameraViewportY:
        return camera.rect.y;
    case ScenePropertyField::CameraViewportWidth:
        return camera.rect.width;
    case ScenePropertyField::CameraViewportHeight:
        return camera.rect.height;
    default:
        return 0.0f;
    }
}

// Applies Unity Camera Inspector limits. Returns false without touching the
// camera when a value is outside the allowed range or breaks the near/far or
// normalized-viewport invariants.
bool SetSceneCameraFieldValue(SceneCamera& camera, ScenePropertyField field, float value,
                              std::string& error) {
    auto reject = [&](const char* message) {
        error = message;
        return false;
    };
    switch (field) {
    case ScenePropertyField::CameraFieldOfView:
        if (value < 1.0f || value > 179.0f) {
            return reject("视野需在 1 到 179 之间");
        }
        camera.fieldOfView = value;
        break;
    case ScenePropertyField::CameraOrthographicSize:
        if (!(value > 0.0f)) {
            return reject("正交大小必须大于 0");
        }
        camera.orthographicSize = value;
        break;
    case ScenePropertyField::CameraNearClipPlane:
        if (!(value > 0.0f)) {
            return reject("近裁剪面必须大于 0");
        }
        if (!(value < camera.farClipPlane)) {
            return reject("近裁剪面必须小于远裁剪面");
        }
        camera.nearClipPlane = value;
        break;
    case ScenePropertyField::CameraFarClipPlane:
        if (!(value > camera.nearClipPlane)) {
            return reject("远裁剪面必须大于近裁剪面");
        }
        camera.farClipPlane = value;
        break;
    case ScenePropertyField::CameraViewportX:
        if (value < 0.0f || value > 1.0f) {
            return reject("视口 X 需在 0 到 1 之间");
        }
        camera.rect.x = value;
        break;
    case ScenePropertyField::CameraViewportY:
        if (value < 0.0f || value > 1.0f) {
            return reject("视口 Y 需在 0 到 1 之间");
        }
        camera.rect.y = value;
        break;
    case ScenePropertyField::CameraViewportWidth:
        if (!(value > 0.0f) || value > 1.0f) {
            return reject("视口宽度需大于 0 且不超过 1");
        }
        camera.rect.width = value;
        break;
    case ScenePropertyField::CameraViewportHeight:
        if (!(value > 0.0f) || value > 1.0f) {
            return reject("视口高度需大于 0 且不超过 1");
        }
        camera.rect.height = value;
        break;
    default:
        return false;
    }
    return true;
}

bool SameLightValues(const SceneLight& a, const SceneLight& b) {
    auto same = [](float x, float y) { return std::fabs(x - y) < 1.0e-6f; };
    return a.type == b.type && same(a.color.x, b.color.x) && same(a.color.y, b.color.y) &&
           same(a.color.z, b.color.z) && a.mode == b.mode && same(a.intensity, b.intensity) &&
           same(a.indirectMultiplier, b.indirectMultiplier) && same(a.range, b.range) &&
           same(a.spotAngle, b.spotAngle) && same(a.innerSpotAngle, b.innerSpotAngle) &&
           a.areaShape == b.areaShape && same(a.areaWidth, b.areaWidth) &&
           same(a.areaHeight, b.areaHeight) && same(a.areaRadius, b.areaRadius) &&
           a.shadowType == b.shadowType && same(a.shadowStrength, b.shadowStrength) &&
           same(a.shadowBias, b.shadowBias) && same(a.shadowNormalBias, b.shadowNormalBias) &&
           same(a.shadowNearPlane, b.shadowNearPlane);
}

bool SameCameraValues(const SceneCamera& a, const SceneCamera& b) {
    auto same = [](float x, float y) { return std::fabs(x - y) < 1.0e-6f; };
    return same(a.backgroundColor.x, b.backgroundColor.x) &&
           same(a.backgroundColor.y, b.backgroundColor.y) &&
           same(a.backgroundColor.z, b.backgroundColor.z) &&
           a.projection == b.projection && same(a.fieldOfView, b.fieldOfView) &&
           same(a.orthographicSize, b.orthographicSize) &&
           same(a.nearClipPlane, b.nearClipPlane) &&
           same(a.farClipPlane, b.farClipPlane) && same(a.rect.x, b.rect.x) &&
           same(a.rect.y, b.rect.y) && same(a.rect.width, b.rect.width) &&
           same(a.rect.height, b.rect.height);
}

bool SameMeshRendererValues(const SceneMeshRenderer& a, const SceneMeshRenderer& b) {
    return a.id == b.id && a.faces == b.faces && a.materialFile == b.materialFile &&
           a.materialMode == b.materialMode;
}

// Timeline label shown by 编辑 -> 重做历史 for a confirmed property edit.
const char* ScenePropertyHistoryLabel(ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::Name:
        return "重命名";
    case ScenePropertyField::PositionX:
    case ScenePropertyField::PositionY:
    case ScenePropertyField::PositionZ:
        return "修改位置";
    case ScenePropertyField::RotationX:
    case ScenePropertyField::RotationY:
    case ScenePropertyField::RotationZ:
        return "修改旋转";
    case ScenePropertyField::ScaleX:
    case ScenePropertyField::ScaleY:
    case ScenePropertyField::ScaleZ:
        return "修改缩放";
    case ScenePropertyField::LightType:
        return "切换灯光类型";
    case ScenePropertyField::LightColor:
        return "修改颜色";
    case ScenePropertyField::LightMode:
        return "修改光照模式";
    case ScenePropertyField::LightIntensity:
        return "修改强度";
    case ScenePropertyField::LightIndirectMultiplier:
        return "修改间接乘数";
    case ScenePropertyField::LightRange:
        return "修改范围";
    case ScenePropertyField::LightSpotAngle:
        return "修改聚光角度";
    case ScenePropertyField::LightInnerSpotAngle:
        return "修改内聚角度";
    case ScenePropertyField::LightAreaShape:
        return "修改区域光形状";
    case ScenePropertyField::LightWidth:
        return "修改宽度";
    case ScenePropertyField::LightHeight:
        return "修改高度";
    case ScenePropertyField::LightRadius:
        return "修改半径";
    case ScenePropertyField::ShadowType:
        return "修改阴影类型";
    case ScenePropertyField::ShadowStrength:
        return "修改阴影强度";
    case ScenePropertyField::ShadowBias:
        return "修改阴影偏移";
    case ScenePropertyField::ShadowNormalBias:
        return "修改法线偏移";
    case ScenePropertyField::ShadowNearPlane:
        return "修改近裁剪面";
    case ScenePropertyField::CameraBackgroundColor:
        return "修改背景颜色";
    case ScenePropertyField::CameraProjection:
        return "切换相机投影";
    case ScenePropertyField::CameraFieldOfView:
        return "修改视野";
    case ScenePropertyField::CameraOrthographicSize:
        return "修改正交大小";
    case ScenePropertyField::CameraNearClipPlane:
        return "修改相机近裁剪面";
    case ScenePropertyField::CameraFarClipPlane:
        return "修改相机远裁剪面";
    case ScenePropertyField::CameraViewportX:
    case ScenePropertyField::CameraViewportY:
    case ScenePropertyField::CameraViewportWidth:
    case ScenePropertyField::CameraViewportHeight:
        return "修改视口矩形";
    case ScenePropertyField::MeshRendererId:
        return "修改编号";
    case ScenePropertyField::MeshRendererMaterialFile:
        return "修改材质文件";
    case ScenePropertyField::MeshRendererMaterialMode:
        return "切换材质模式";
    default:
        return "修改属性";
    }
}

Color SceneRgbSwatchColor(const Vec3& color) {
    auto channel = [](float value) {
        return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    return {channel(color.x), channel(color.y), channel(color.z), 255};
}

Color SceneLightSwatchColor(const SceneLight& light) {
    return SceneRgbSwatchColor(light.color);
}

std::string FormatLightHexColor(const Vec3& color) {
    SceneLight temp;
    temp.color = color;
    const Color rgb = SceneLightSwatchColor(temp);
    char buffer[16]{};
    std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", rgb.r, rgb.g, rgb.b);
    return std::string(buffer);
}

int HexDigit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// Inspector color field syntax: #RRGGBB (the leading # is optional).
bool ParseLightHexColor(const std::string& raw, Vec3& out) {
    std::string text = TrimNumberText(raw);
    if (!text.empty() && text.front() == '#') {
        text.erase(text.begin());
    }
    if (text.size() != 6) {
        return false;
    }
    int channels[3]{};
    for (int i = 0; i < 3; ++i) {
        const int high = HexDigit(text[static_cast<size_t>(i * 2)]);
        const int low = HexDigit(text[static_cast<size_t>(i * 2 + 1)]);
        if (high < 0 || low < 0) {
            return false;
        }
        channels[i] = high * 16 + low;
    }
    out = {static_cast<float>(channels[0]) / 255.0f,
           static_cast<float>(channels[1]) / 255.0f,
           static_cast<float>(channels[2]) / 255.0f};
    return true;
}

struct SceneLightRow {
    ScenePropertyField field = ScenePropertyField::None;
    const char* label = "";
};

struct SceneMeshRendererRow {
    ScenePropertyField field = ScenePropertyField::None;
    const char* label = "";
};

struct SceneCameraRow {
    ScenePropertyField field = ScenePropertyField::None;
    const char* label = "";
};

// Rows of the Camera component follow Unity's Built-in Render Pipeline Camera
// Inspector. Perspective and orthographic cameras expose their own size field.
std::vector<SceneCameraRow> BuildSceneCameraRows(const SceneObject& object) {
    std::vector<SceneCameraRow> rows;
    if (!object.camera) {
        return rows;
    }
    const SceneCamera& camera = *object.camera;
    rows.push_back({ScenePropertyField::CameraBackgroundColor, "背景"});
    rows.push_back({ScenePropertyField::CameraProjection, "投影"});
    if (camera.projection == SceneCameraProjection::Perspective) {
        rows.push_back({ScenePropertyField::CameraFieldOfView, "视野"});
    } else {
        rows.push_back({ScenePropertyField::CameraOrthographicSize, "正交大小"});
    }
    rows.push_back({ScenePropertyField::CameraNearClipPlane, "近裁剪面"});
    rows.push_back({ScenePropertyField::CameraFarClipPlane, "远裁剪面"});
    rows.push_back({ScenePropertyField::CameraViewportX, "视口 X"});
    rows.push_back({ScenePropertyField::CameraViewportY, "视口 Y"});
    rows.push_back({ScenePropertyField::CameraViewportWidth, "视口宽度"});
    rows.push_back({ScenePropertyField::CameraViewportHeight, "视口高度"});
    return rows;
}

std::string FormatCameraFieldValue(const SceneCamera& camera, ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::CameraBackgroundColor:
        return FormatLightHexColor(camera.backgroundColor);
    case ScenePropertyField::CameraProjection:
        return SceneCameraProjectionDisplayName(camera.projection);
    default:
        return FormatSceneNumber(SceneCameraFieldValue(camera, field));
    }
}

std::vector<SceneMeshRendererRow> BuildSceneMeshRendererRows() {
    return {
        {ScenePropertyField::MeshRendererId, "编号"},
        {ScenePropertyField::MeshRendererMaterialFile, "材质文件"},
        {ScenePropertyField::MeshRendererMaterialMode, "模式"},
    };
}

// Rows of the Light component follow Unity's Light Inspector: properties that
// do not apply to the current type / shape / shadow setting are hidden.
std::vector<SceneLightRow> BuildSceneLightRows(const SceneObject& object) {
    std::vector<SceneLightRow> rows;
    if (!object.light) {
        return rows;
    }
    const SceneLight& light = *object.light;
    rows.push_back({ScenePropertyField::LightType, "类型"});
    rows.push_back({ScenePropertyField::LightColor, "颜色"});
    rows.push_back({ScenePropertyField::LightMode, "模式"});
    rows.push_back({ScenePropertyField::LightIntensity, "强度"});
    rows.push_back({ScenePropertyField::LightIndirectMultiplier, "间接乘数"});
    if (light.type == SceneLightType::Point || light.type == SceneLightType::Spot) {
        rows.push_back({ScenePropertyField::LightRange, "范围"});
    }
    if (light.type == SceneLightType::Spot) {
        rows.push_back({ScenePropertyField::LightSpotAngle, "聚光角度"});
        rows.push_back({ScenePropertyField::LightInnerSpotAngle, "内聚角度"});
    }
    if (light.type == SceneLightType::Area) {
        rows.push_back({ScenePropertyField::LightAreaShape, "形状"});
        if (light.areaShape == SceneAreaLightShape::Rectangle) {
            rows.push_back({ScenePropertyField::LightWidth, "宽度"});
            rows.push_back({ScenePropertyField::LightHeight, "高度"});
        } else {
            rows.push_back({ScenePropertyField::LightRadius, "半径"});
        }
    } else {
        rows.push_back({ScenePropertyField::ShadowType, "阴影类型"});
        if (light.shadowType != SceneShadowType::NoShadows) {
            rows.push_back({ScenePropertyField::ShadowStrength, "阴影强度"});
            rows.push_back({ScenePropertyField::ShadowBias, "偏移"});
            rows.push_back({ScenePropertyField::ShadowNormalBias, "法线偏移"});
            rows.push_back({ScenePropertyField::ShadowNearPlane, "近裁剪面"});
        }
    }
    return rows;
}

std::string FormatLightFieldValue(const SceneLight& light, ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::LightType:
        return SceneLightTypeDisplayName(light.type);
    case ScenePropertyField::LightColor:
        return FormatLightHexColor(light.color);
    case ScenePropertyField::LightMode:
        return light.type == SceneLightType::Area
                   ? SceneLightModeDisplayName(SceneLightMode::Baked)
                   : SceneLightModeDisplayName(light.mode);
    case ScenePropertyField::LightAreaShape:
        return SceneAreaLightShapeDisplayName(light.areaShape);
    case ScenePropertyField::ShadowType:
        return SceneShadowTypeDisplayName(light.shadowType);
    case ScenePropertyField::Name:
        return {};
    default:
        return FormatSceneNumber(SceneLightFieldValue(light, field));
    }
}

float SceneMeshRendererFieldValue(const SceneMeshRenderer& renderer, ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::MeshRendererMaterialMode:
        return static_cast<float>(renderer.materialMode);
    default:
        return 0.0f;
    }
}

std::string FormatMeshRendererFieldValue(const SceneMeshRenderer& renderer,
                                         ScenePropertyField field) {
    if (field == ScenePropertyField::MeshRendererId) {
        return renderer.id;
    }
    if (field == ScenePropertyField::MeshRendererMaterialFile) {
        return renderer.materialFile;
    }
    if (field == ScenePropertyField::MeshRendererMaterialMode) {
        return SceneMaterialModeLabel(renderer.materialMode);
    }
    return FormatSceneNumber(SceneMeshRendererFieldValue(renderer, field));
}

float SceneFieldValue(const SceneObject& object, ScenePropertyField field) {
    if (IsLightField(field)) {
        return object.light ? SceneLightFieldValue(*object.light, field) : 0.0f;
    }
    if (IsCameraField(field)) {
        return object.camera ? SceneCameraFieldValue(*object.camera, field) : 0.0f;
    }
    if (IsMeshRendererField(field)) {
        return !object.meshRenderers.empty()
                   ? SceneMeshRendererFieldValue(object.meshRenderers.front(), field)
                   : 0.0f;
    }
    const Vec3* vector = &object.transform.position;
    int axis = 0;
    switch (field) {
    case ScenePropertyField::PositionX:
    case ScenePropertyField::PositionY:
    case ScenePropertyField::PositionZ:
        vector = &object.transform.position;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::PositionX);
        break;
    case ScenePropertyField::RotationX:
    case ScenePropertyField::RotationY:
    case ScenePropertyField::RotationZ:
        vector = &object.transform.rotation;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::RotationX);
        break;
    case ScenePropertyField::ScaleX:
    case ScenePropertyField::ScaleY:
    case ScenePropertyField::ScaleZ:
        vector = &object.transform.scale;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::ScaleX);
        break;
    default:
        return 0.0f;
    }
    return axis == 0 ? vector->x : (axis == 1 ? vector->y : vector->z);
}

void SetSceneFieldValue(SceneObject& object, ScenePropertyField field, float value) {
    if (IsLightField(field) || IsMeshRendererField(field) || IsCameraField(field)) {
        return;
    }
    Vec3* vector = &object.transform.position;
    int axis = 0;
    switch (field) {
    case ScenePropertyField::PositionX:
    case ScenePropertyField::PositionY:
    case ScenePropertyField::PositionZ:
        vector = &object.transform.position;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::PositionX);
        break;
    case ScenePropertyField::RotationX:
    case ScenePropertyField::RotationY:
    case ScenePropertyField::RotationZ:
        vector = &object.transform.rotation;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::RotationX);
        break;
    case ScenePropertyField::ScaleX:
    case ScenePropertyField::ScaleY:
    case ScenePropertyField::ScaleZ:
        vector = &object.transform.scale;
        axis = static_cast<int>(field) - static_cast<int>(ScenePropertyField::ScaleX);
        break;
    default:
        return;
    }
    if (axis == 0) {
        vector->x = value;
    } else if (axis == 1) {
        vector->y = value;
    } else {
        vector->z = value;
    }
}

float TextInsetForField(const EditorWorkspace& workspace, ScenePropertyField field) {
    (void)workspace;
    if (field == ScenePropertyField::Name || field == ScenePropertyField::MeshRendererId ||
        field == ScenePropertyField::MeshRendererMaterialFile) {
        return 7.0f;
    }
    if (field == ScenePropertyField::LightColor ||
        field == ScenePropertyField::CameraBackgroundColor) {
        return 28.0f;
    }
    return 20.0f;
}

Color AxisColorForTheme(const Theme& theme, int axis) {
    Color color = axis == 0 ? kAxisXColor : (axis == 1 ? kAxisYColor : kAxisZColor);
    const int luma = (static_cast<int>(theme.fieldBg.r) * 3 + static_cast<int>(theme.fieldBg.g) * 6 +
                      static_cast<int>(theme.fieldBg.b)) /
                     10;
    if (luma > 170) {
        color.r = static_cast<uint8_t>(static_cast<int>(color.r) * 0.72);
        color.g = static_cast<uint8_t>(static_cast<int>(color.g) * 0.72);
        color.b = static_cast<uint8_t>(static_cast<int>(color.b) * 0.72);
    }
    return color;
}

void AddTextureMosaic(DrawList& drawList, const SceneTexture& texture, const Rect& rect,
                      int columns, int rows, uint8_t opacity = 255) {
    if (!texture.Valid() || rect.w <= 0.0f || rect.h <= 0.0f || columns <= 0 || rows <= 0) {
        return;
    }
    std::vector<SolidRect> cells;
    cells.reserve(static_cast<size_t>(columns) * static_cast<size_t>(rows));
    const float cellW = rect.w / static_cast<float>(columns);
    const float cellH = rect.h / static_cast<float>(rows);
    for (int row = 0; row < rows; ++row) {
        const float v = 1.0f - (static_cast<float>(row) + 0.5f) / static_cast<float>(rows);
        for (int column = 0; column < columns; ++column) {
            const float u = (static_cast<float>(column) + 0.5f) /
                            static_cast<float>(columns);
            const Vec3 sample = SampleSceneTexture(texture, u, v, false);
            SolidRect cell;
            cell.rect = {rect.x + static_cast<float>(column) * cellW,
                         rect.y + static_cast<float>(row) * cellH, cellW + 0.25f,
                         cellH + 0.25f};
            cell.color = {static_cast<uint8_t>(std::lround(std::clamp(sample.x, 0.0f, 1.0f) * 255.0f)),
                          static_cast<uint8_t>(std::lround(std::clamp(sample.y, 0.0f, 1.0f) * 255.0f)),
                          static_cast<uint8_t>(std::lround(std::clamp(sample.z, 0.0f, 1.0f) * 255.0f)),
                          opacity};
            cells.push_back(cell);
        }
    }
    drawList.AddSolidRects(cells.data(), cells.size());
}

} // namespace

// ---------------------------------------------------------------------------
// Properties geometry
// ---------------------------------------------------------------------------

void EditorWorkspace::LayoutSceneProperties(Panel& panel) {
    SceneUiState& state = panel.scene;
    ScenePropertyLayout layout;
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f) {
        state.propertyLayout = layout;
        return;
    }
    const float padX = S(12.0f);
    const float contentW = std::max(0.0f, prop.w - padX * 2.0f);
    const float innerLeft = prop.x + padX + S(8.0f);
    const float innerRight = prop.x + padX + contentW - S(8.0f);
    const float innerW = std::max(0.0f, innerRight - innerLeft);
    const float labelCol = std::min(S(62.0f), innerW * 0.30f);
    const float fieldsX = innerLeft + labelCol;
    const float baseTop = prop.y + S(8.0f) - state.propertiesScroll;
    float y = baseTop + S(24.0f) + S(6.0f);
    const SceneObject* active =
        state.loaded ? state.doc.FindObject(state.activeObject) : nullptr;
    if (active) {
        if (state.meshRendererExpanded.size() != active->meshRenderers.size()) {
            state.meshRendererExpanded.resize(active->meshRenderers.size(), true);
        }
        layout.nameField = {fieldsX, y, std::max(0.0f, innerRight - fieldsX), S(28.0f)};
        layout.fields[static_cast<int>(ScenePropertyField::Name)] = layout.nameField;
        y = layout.nameField.bottom() + S(10.0f);
        layout.componentsHeader = {prop.x + padX, y, contentW, S(24.0f)};
        y = layout.componentsHeader.bottom() + S(4.0f);
        if (state.componentsExpanded) {
            const float headerH = S(36.0f);
            const float rowH = S(24.0f);
            const float step = S(29.0f);
            const float removeSize = S(22.0f);
            const auto placeHeader = [&](Rect& header, Rect& removeButton) {
                header = {innerLeft, y + S(6.0f), innerW, S(24.0f)};
                removeButton = {header.right() - removeSize - S(2.0f),
                                header.center().y - removeSize * 0.5f, removeSize, removeSize};
            };

            // ---- Transform (always owned, never removable) ----------------
            layout.transformHeader = {innerLeft, y + S(6.0f), innerW, S(24.0f)};
            float bottom = y + headerH;
            if (state.transformExpanded) {
                float rowY = layout.transformHeader.bottom() + S(4.0f);
                const float gap = S(4.0f);
                const float fieldW = std::max(S(24.0f), (innerRight - fieldsX - gap * 2.0f) / 3.0f);
                for (int row = 0; row < 3; ++row) {
                    for (int column = 0; column < 3; ++column) {
                        const int index = 1 + row * 3 + column;
                        layout.fields[index] = {fieldsX + static_cast<float>(column) * (fieldW + gap),
                                                rowY, fieldW, rowH};
                    }
                    rowY += step;
                }
                bottom = rowY - step + rowH + S(8.0f);
            } else {
                bottom = layout.transformHeader.bottom() + S(8.0f);
            }
            layout.transformCard = {prop.x + padX, y, contentW, std::max(headerH, bottom - y)};
            y = bottom;

            // ---- Mesh (read-only topology statistics) ---------------------
            if (active->mesh.has_value()) {
                y += S(8.0f);
                placeHeader(layout.meshHeader, layout.meshRemoveButton);
                float meshBottom = y + headerH;
                if (state.meshExpanded) {
                    const float infoStep = S(27.0f);
                    const float rowY = layout.meshHeader.bottom() + S(5.0f);
                    const float infoHeight = infoStep * 3.0f + rowH + S(4.0f);
                    layout.meshInfo = {innerLeft, rowY, innerW, infoHeight};
                    meshBottom = rowY + infoHeight + S(6.0f);
                } else {
                    meshBottom = layout.meshHeader.bottom() + S(8.0f);
                }
                layout.meshCard = {prop.x + padX, y, contentW,
                                   std::max(headerH, meshBottom - y)};
                y = meshBottom;
            }

            // ---- Mesh Renderers (one card per renderer, in order) ---------
            for (size_t rendererIndex = 0; rendererIndex < active->meshRenderers.size();
                 ++rendererIndex) {
                y += S(8.0f);
                SceneMeshRendererLayout rendererLayout;
                placeHeader(rendererLayout.header, rendererLayout.removeButton);
                float rendererBottom = y + headerH;
                if (state.meshRendererExpanded[rendererIndex]) {
                    float rowY = rendererLayout.header.bottom() + S(4.0f);
                    const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                    const float buttonW = std::min(S(54.0f), fieldW);
                    const float buttonGap = S(6.0f);
                    for (const SceneMeshRendererRow& row : BuildSceneMeshRendererRows()) {
                        if (row.field == ScenePropertyField::MeshRendererMaterialFile) {
                            const Rect button{fieldsX + fieldW - buttonW, rowY, buttonW, rowH};
                            rendererLayout.materialFileButton = button;
                            rendererLayout.fields[static_cast<int>(row.field)] = {
                                fieldsX, rowY,
                                std::max(0.0f, fieldW - buttonW - buttonGap), rowH};
                        } else {
                            rendererLayout.fields[static_cast<int>(row.field)] = {
                                fieldsX, rowY, fieldW, rowH};
                        }
                        rowY += step;
                    }
                    // Status line: resolved material / evaluation feedback.
                    rendererLayout.statusText = {fieldsX, rowY - S(2.0f), fieldW, S(20.0f)};
                    rendererBottom = rendererLayout.statusText.bottom() + S(6.0f);
                } else {
                    rendererBottom = rendererLayout.header.bottom() + S(8.0f);
                }
                rendererLayout.card = {prop.x + padX, y, contentW,
                                       std::max(headerH, rendererBottom - y)};
                layout.meshRenderers.push_back(rendererLayout);
                y = rendererBottom;
            }

            // ---- Light (Unity-style Light component) ----------------------
            if (active->light.has_value()) {
                y += S(8.0f);
                placeHeader(layout.lightHeader, layout.lightRemoveButton);
                float lightBottom = y + headerH;
                if (state.lightExpanded) {
                    float rowY = layout.lightHeader.bottom() + S(4.0f);
                    const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                    for (const SceneLightRow& row : BuildSceneLightRows(*active)) {
                        layout.fields[static_cast<int>(row.field)] = {fieldsX, rowY, fieldW, rowH};
                        rowY += step;
                    }
                    lightBottom = rowY - step + rowH + S(8.0f);
                } else {
                    lightBottom = layout.lightHeader.bottom() + S(8.0f);
                }
                layout.lightCard = {prop.x + padX, y, contentW,
                                    std::max(headerH, lightBottom - y)};
                y = lightBottom;
            }
            // ---- Camera (Unity-style Camera component) ----------------------
            if (active->camera.has_value()) {
                y += S(8.0f);
                placeHeader(layout.cameraHeader, layout.cameraRemoveButton);
                float cameraBottom = y + headerH;
                if (state.cameraExpanded) {
                    float rowY = layout.cameraHeader.bottom() + S(4.0f);
                    const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                    for (const SceneCameraRow& row : BuildSceneCameraRows(*active)) {
                        layout.fields[static_cast<int>(row.field)] = {fieldsX, rowY, fieldW, rowH};
                        rowY += step;
                    }
                    cameraBottom = rowY - step + rowH + S(8.0f);
                } else {
                    cameraBottom = layout.cameraHeader.bottom() + S(8.0f);
                }
                layout.cameraCard = {prop.x + padX, y, contentW,
                                     std::max(headerH, cameraBottom - y)};
                y = cameraBottom;
            }
            // ---- Attached C++ script components ---------------------------
            for (size_t scriptIndex = 0; scriptIndex < active->scripts.size(); ++scriptIndex) {
                const SceneScriptInstance& script = active->scripts[scriptIndex];
                y += S(8.0f);
                SceneScriptLayout scriptLayout;
                placeHeader(scriptLayout.header, scriptLayout.removeButton);
                float scriptBottom = scriptLayout.header.bottom();
                float rowY = scriptLayout.header.bottom() + S(4.0f);
                const float rowW = std::max(S(24.0f), innerRight - fieldsX);
                const float gap = S(4.0f);
                bool anyField = false;
                for (size_t fieldIndex = 0; fieldIndex < script.fields.size(); ++fieldIndex) {
                    anyField = true;
                    const int type = ScriptFieldType(script, static_cast<int>(fieldIndex));
                    int components = 1;
                    if (type == static_cast<int>(intro::ScriptFieldType::Vector2)) {
                        components = 2;
                    } else if (type == static_cast<int>(intro::ScriptFieldType::Vector3)) {
                        components = 3;
                    } else if (type == static_cast<int>(intro::ScriptFieldType::Vector4)) {
                        components = 4;
                    }
                    if (components > 1) {
                        const float vectorW = std::max(
                            S(18.0f),
                            (rowW - gap * static_cast<float>(components - 1)) /
                                static_cast<float>(components));
                        for (int component = 0; component < components; ++component) {
                            SceneScriptFieldLayout fieldLayout;
                            fieldLayout.instance = static_cast<int>(scriptIndex);
                            fieldLayout.field = static_cast<int>(fieldIndex);
                            fieldLayout.component = component;
                            fieldLayout.type = type;
                            fieldLayout.rect = {
                                fieldsX + static_cast<float>(component) * (vectorW + gap), rowY,
                                vectorW, rowH};
                            scriptLayout.fields.push_back(fieldLayout);
                        }
                    } else {
                        SceneScriptFieldLayout fieldLayout;
                        fieldLayout.instance = static_cast<int>(scriptIndex);
                        fieldLayout.field = static_cast<int>(fieldIndex);
                        fieldLayout.component = -1;
                        fieldLayout.type = type;
                        fieldLayout.rect = {fieldsX, rowY, rowW, rowH};
                        scriptLayout.fields.push_back(fieldLayout);
                    }
                    rowY += step;
                }
                if (anyField) {
                    scriptBottom = rowY - step + rowH + S(6.0f);
                } else {
                    scriptBottom = scriptLayout.header.bottom() + S(8.0f);
                }
                scriptLayout.card = {prop.x + padX, y, contentW,
                                     std::max(headerH, scriptBottom - y)};
                layout.scripts.push_back(std::move(scriptLayout));
                y = scriptBottom;
            }
            // Add-component button sits under the last component card.
            y += S(10.0f);
            layout.addComponentButton = {innerLeft, y, innerW, S(30.0f)};
            y = layout.addComponentButton.bottom() + S(8.0f);
        }
    }
    const float used = y - baseTop;
    layout.contentHeight = active ? used + S(18.0f) : std::max(prop.h, used + S(10.0f));
    state.propertyLayout = layout;
}

void EditorWorkspace::ClampScenePropertiesScroll(Panel& panel) {
    SceneUiState& state = panel.scene;
    LayoutSceneProperties(panel);
    const Rect prop = ScenePropertiesRect(panel);
    const float maxScroll = std::max(0.0f, state.propertyLayout.contentHeight - std::max(0.0f, prop.h));
    const float clamped = std::clamp(state.propertiesScroll, 0.0f, maxScroll);
    if (std::fabs(clamped - state.propertiesScroll) > 0.01f) {
        state.propertiesScroll = clamped;
        LayoutSceneProperties(panel);
    } else {
        state.propertiesScroll = clamped;
    }
}

void EditorWorkspace::ScrollSceneProperties(Panel& panel, float delta) {
    panel.scene.propertiesScroll += delta;
    ClampScenePropertiesScroll(panel);
}

Rect EditorWorkspace::ScenePropertyFieldRect(const Panel& panel, ScenePropertyField field,
                                             int rendererIndex) const {
    const int index = static_cast<int>(field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return {};
    }
    const ScenePropertyLayout& layout = panel.scene.propertyLayout;
    if (IsMeshRendererField(field)) {
        if (rendererIndex < 0 ||
            static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
            return {};
        }
        return layout.meshRenderers[static_cast<size_t>(rendererIndex)].fields[index];
    }
    return layout.fields[index];
}

Rect EditorWorkspace::ScenePropertyFieldRect(int panelId, ScenePropertyField field,
                                             int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return ScenePropertyFieldRect(*panel, field, rendererIndex);
}

Rect EditorWorkspace::SceneMeshRendererMaterialButtonRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (rendererIndex < 0 || static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].materialFileButton;
}

Rect EditorWorkspace::SceneTransformHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.transformHeader;
}

Rect EditorWorkspace::SceneLightHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.lightHeader;
}

Rect EditorWorkspace::SceneCameraHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.cameraHeader;
}

Rect EditorWorkspace::SceneMeshHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.meshHeader;
}

Rect EditorWorkspace::SceneMeshRendererHeaderRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (rendererIndex < 0 || static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].header;
}

Rect EditorWorkspace::SceneAddComponentRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.addComponentButton;
}
