#include "editor_workspace.h"

#include "draw.h"
#include "font.h"
#include "icons.h"
#include "platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

constexpr Color kAxisXColor{0xE5, 0x48, 0x4D, 255};
constexpr Color kAxisYColor{0x5F, 0xBF, 0x4A, 255};
constexpr Color kAxisZColor{0x4A, 0x80, 0xE0, 255};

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
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::MeshRendererEnabled) &&
           static_cast<int>(field) < static_cast<int>(ScenePropertyField::Count);
}

bool IsMeshRendererToggle(ScenePropertyField field) {
    return field == ScenePropertyField::MeshRendererEnabled ||
           field == ScenePropertyField::MeshRendererCastShadows ||
           field == ScenePropertyField::MeshRendererReceiveShadows ||
           field == ScenePropertyField::MeshRendererUvRepeat;
}

bool IsLightEnumField(ScenePropertyField field) {
    return field == ScenePropertyField::LightType || field == ScenePropertyField::LightMode ||
           field == ScenePropertyField::LightAreaShape ||
           field == ScenePropertyField::ShadowType;
}

bool IsSceneEnumField(ScenePropertyField field) { return IsLightEnumField(field); }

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
    default:
        break;
    }
    return {};
}

int SceneEnumCurrentIndex(const SceneObject& object, ScenePropertyField field) {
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

bool SameMeshRendererValues(const SceneMeshRenderer& a, const SceneMeshRenderer& b) {
    auto same = [](float x, float y) { return std::fabs(x - y) < 1.0e-6f; };
    auto sameTexture = [](const SceneTexturePtr& x, const SceneTexturePtr& y) {
        if (x == y) {
            return true;
        }
        if (!x || !y) {
            return false;
        }
        return x->name == y->name && x->width == y->width && x->height == y->height &&
               x->rgba == y->rgba;
    };
    return a.id == b.id && a.faces == b.faces && a.enabled == b.enabled &&
           same(a.materialColor.x, b.materialColor.x) &&
           same(a.materialColor.y, b.materialColor.y) &&
           same(a.materialColor.z, b.materialColor.z) && same(a.metallic, b.metallic) &&
           same(a.smoothness, b.smoothness) && a.castShadows == b.castShadows &&
           a.receiveShadows == b.receiveShadows && same(a.uvOffset.x, b.uvOffset.x) &&
           same(a.uvOffset.y, b.uvOffset.y) && same(a.uvScale.x, b.uvScale.x) &&
           same(a.uvScale.y, b.uvScale.y) && same(a.uvRotation, b.uvRotation) &&
           a.uvRepeat == b.uvRepeat && sameTexture(a.texture, b.texture);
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
    case ScenePropertyField::MeshRendererEnabled:
        return "切换网格渲染器启用";
    case ScenePropertyField::MeshRendererColor:
        return "修改材质颜色";
    case ScenePropertyField::MeshRendererMetallic:
        return "修改金属度";
    case ScenePropertyField::MeshRendererSmoothness:
        return "修改光滑度";
    case ScenePropertyField::MeshRendererCastShadows:
        return "切换投射阴影";
    case ScenePropertyField::MeshRendererReceiveShadows:
        return "切换接收阴影";
    case ScenePropertyField::MeshRendererId:
        return "修改编号";
    case ScenePropertyField::MeshRendererUvOffsetU:
    case ScenePropertyField::MeshRendererUvOffsetV:
        return "修改 UV 偏移";
    case ScenePropertyField::MeshRendererUvScaleU:
    case ScenePropertyField::MeshRendererUvScaleV:
        return "修改 UV 缩放";
    case ScenePropertyField::MeshRendererUvRotation:
        return "修改 UV 旋转";
    case ScenePropertyField::MeshRendererUvRepeat:
        return "切换 UV 平铺";
    default:
        return "修改属性";
    }
}

Color SceneLightSwatchColor(const SceneLight& light) {
    auto channel = [](float value) {
        return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    return {channel(light.color.x), channel(light.color.y), channel(light.color.z), 255};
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

std::vector<SceneMeshRendererRow> BuildSceneMeshRendererRows() {
    return {
        {ScenePropertyField::MeshRendererId, "编号"},
        {ScenePropertyField::MeshRendererEnabled, "启用"},
        {ScenePropertyField::MeshRendererColor, "材质颜色"},
        {ScenePropertyField::MeshRendererUvOffsetU, "偏移 U"},
        {ScenePropertyField::MeshRendererUvOffsetV, "偏移 V"},
        {ScenePropertyField::MeshRendererUvScaleU, "缩放 U"},
        {ScenePropertyField::MeshRendererUvScaleV, "缩放 V"},
        {ScenePropertyField::MeshRendererUvRotation, "旋转 °"},
        {ScenePropertyField::MeshRendererUvRepeat, "平铺"},
        {ScenePropertyField::MeshRendererMetallic, "金属度"},
        {ScenePropertyField::MeshRendererSmoothness, "光滑度"},
        {ScenePropertyField::MeshRendererCastShadows, "投射阴影"},
        {ScenePropertyField::MeshRendererReceiveShadows, "接收阴影"},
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
    case ScenePropertyField::MeshRendererEnabled:
        return renderer.enabled ? 1.0f : 0.0f;
    case ScenePropertyField::MeshRendererMetallic:
        return renderer.metallic;
    case ScenePropertyField::MeshRendererSmoothness:
        return renderer.smoothness;
    case ScenePropertyField::MeshRendererCastShadows:
        return renderer.castShadows ? 1.0f : 0.0f;
    case ScenePropertyField::MeshRendererReceiveShadows:
        return renderer.receiveShadows ? 1.0f : 0.0f;
    case ScenePropertyField::MeshRendererUvOffsetU:
        return renderer.uvOffset.x;
    case ScenePropertyField::MeshRendererUvOffsetV:
        return renderer.uvOffset.y;
    case ScenePropertyField::MeshRendererUvScaleU:
        return renderer.uvScale.x;
    case ScenePropertyField::MeshRendererUvScaleV:
        return renderer.uvScale.y;
    case ScenePropertyField::MeshRendererUvRotation:
        return renderer.uvRotation;
    case ScenePropertyField::MeshRendererUvRepeat:
        return renderer.uvRepeat ? 1.0f : 0.0f;
    default:
        return 0.0f;
    }
}

std::string FormatMeshRendererFieldValue(const SceneMeshRenderer& renderer,
                                         ScenePropertyField field) {
    if (field == ScenePropertyField::MeshRendererId) {
        return renderer.id;
    }
    if (field == ScenePropertyField::MeshRendererColor) {
        return FormatLightHexColor(renderer.materialColor);
    }
    if (IsMeshRendererToggle(field)) {
        return SceneMeshRendererFieldValue(renderer, field) > 0.5f ? "开启" : "关闭";
    }
    return FormatSceneNumber(SceneMeshRendererFieldValue(renderer, field));
}

float SceneFieldValue(const SceneObject& object, ScenePropertyField field) {
    if (IsLightField(field)) {
        return object.light ? SceneLightFieldValue(*object.light, field) : 0.0f;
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
    if (IsLightField(field) || IsMeshRendererField(field)) {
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
    if (field == ScenePropertyField::Name || field == ScenePropertyField::MeshRendererId) {
        return 7.0f;
    }
    if (field == ScenePropertyField::LightColor ||
        field == ScenePropertyField::MeshRendererColor) {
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
                    for (const SceneMeshRendererRow& row : BuildSceneMeshRendererRows()) {
                        if (row.field == ScenePropertyField::MeshRendererUvOffsetU) {
                            // Blender-style image texture slot sits directly
                            // above the Mapping controls inside the card.
                            const float slotH = S(70.0f);
                            rendererLayout.textureSlot = {fieldsX, rowY, fieldW, slotH};
                            rendererLayout.texturePreview = {
                                fieldsX + S(7.0f), rowY + S(8.0f), S(54.0f), S(54.0f)};
                            const float buttonY = rowY + slotH - S(27.0f);
                            const float buttonH = S(22.0f);
                            const float gap = S(4.0f);
                            const float buttonsX = rendererLayout.texturePreview.right() + S(8.0f);
                            const float available = std::max(S(30.0f),
                                                             fieldsX + fieldW - S(7.0f) - buttonsX);
                            const float unit = std::max(S(28.0f), (available - gap * 2.0f) / 3.0f);
                            rendererLayout.textureCycleButton = {buttonsX, buttonY, unit, buttonH};
                            rendererLayout.textureImportButton = {buttonsX + unit + gap, buttonY,
                                                                 unit, buttonH};
                            rendererLayout.textureClearButton = {buttonsX + (unit + gap) * 2.0f,
                                                                 buttonY, unit, buttonH};
                            rowY += slotH + S(4.0f);
                        }
                        rendererLayout.fields[static_cast<int>(row.field)] = {fieldsX, rowY,
                                                                             fieldW, rowH};
                        rowY += step;
                    }
                    rendererBottom = rowY - step + rowH + S(8.0f);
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

Rect EditorWorkspace::SceneLightRemoveRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.lightRemoveButton;
}

Rect EditorWorkspace::SceneMeshRemoveRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.meshRemoveButton;
}

Rect EditorWorkspace::SceneMeshRendererRemoveRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (rendererIndex < 0 || static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].removeButton;
}

Rect EditorWorkspace::SceneMeshRendererTextureSlotRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        rendererIndex < 0) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].textureSlot;
}

Rect EditorWorkspace::SceneMeshRendererTextureCycleRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        rendererIndex < 0) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].textureCycleButton;
}

Rect EditorWorkspace::SceneMeshRendererTextureImportRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        rendererIndex < 0) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].textureImportButton;
}

Rect EditorWorkspace::SceneMeshRendererTextureClearRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        rendererIndex < 0) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].textureClearButton;
}

bool EditorWorkspace::ChangeMeshRendererTexture(Panel& panel, int rendererIndex,
                                                SceneTexturePtr texture,
                                                const std::string& label) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return false;
    }
    SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    if (renderer.texture == texture) {
        return true;
    }
    renderer.texture = std::move(texture);
    MarkSceneDirty(panel);
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, label);
    return true;
}

bool EditorWorkspace::CycleMeshRendererBuiltinTexture(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return false;
    }
    const auto& ids = BuiltinSceneTextureIds();
    const SceneTexturePtr& current =
        object->meshRenderers[static_cast<size_t>(rendererIndex)].texture;
    size_t next = 0;
    if (current && !current->builtinId.empty()) {
        const auto found = std::find(ids.begin(), ids.end(), current->builtinId);
        if (found != ids.end()) {
            next = (static_cast<size_t>(found - ids.begin()) + 1) % ids.size();
        }
    }
    SceneTexturePtr texture = MakeBuiltinSceneTexture(ids[next]);
    return ChangeMeshRendererTexture(*panel, rendererIndex, std::move(texture),
                                     std::string("设置 UV 贴图：") +
                                         BuiltinSceneTextureName(ids[next]));
}

bool EditorWorkspace::ImportMeshRendererTexture(int panelId, int rendererIndex,
                                                const std::filesystem::path& path,
                                                std::string& error) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        error = "场景未加载";
        return false;
    }
    SceneTexturePtr texture = LoadSceneTextureFile(path, error);
    if (!texture) {
        return false;
    }
    if (!ChangeMeshRendererTexture(*panel, rendererIndex, std::move(texture),
                                   "导入 UV 贴图：" + platform::PathToUtf8(path.filename()))) {
        error = "无法设置贴图";
        return false;
    }
    return true;
}

bool EditorWorkspace::ClearMeshRendererTexture(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(panel->scene.activeObject);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size() ||
        !object->meshRenderers[static_cast<size_t>(rendererIndex)].texture) {
        return false;
    }
    return ChangeMeshRendererTexture(*panel, rendererIndex, nullptr, "移除 UV 贴图");
}

void EditorWorkspace::StartScenePropertyEdit(Panel& panel, ScenePropertyField field,
                                             int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded ||
        field == ScenePropertyField::None || IsSceneEnumField(field) ||
        IsMeshRendererToggle(field)) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return;
    }
    const Rect fieldRect = ScenePropertyFieldRect(panel, field, rendererIndex);
    if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) {
        return;
    }
    propertyEdit_ = PropertyEditState{};
    propertyEdit_.field = field;
    propertyEdit_.panelId = panel.id;
    propertyEdit_.objectId = state.activeObject;
    propertyEdit_.rendererIndex = rendererIndex;
    propertyEdit_.dirtyBefore = state.dirty;
    propertyEdit_.blinkStart = time_;
    propertyEdit_.mouseSelecting = false;
    propertyEdit_.scrollX = 0.0f;
    if (IsLightField(field)) {
        if (!object->light.has_value()) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
        // Light edits remember the whole component so Esc (or a rejected
        // value) restores it exactly, including inner-angle clamping.
        propertyEdit_.restoreLight = true;
        propertyEdit_.originalLight = *object->light;
    }
    if (IsMeshRendererField(field)) {
        if (rendererIndex < 0 ||
            static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
        propertyEdit_.restoreMeshRenderer = true;
        propertyEdit_.originalMeshRenderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    }
    if (field == ScenePropertyField::Name) {
        propertyEdit_.text = object->name;
        propertyEdit_.originalText = object->name;
    } else if (field == ScenePropertyField::LightColor) {
        propertyEdit_.text = FormatLightHexColor(object->light->color);
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (field == ScenePropertyField::MeshRendererColor) {
        propertyEdit_.text = FormatLightHexColor(
            object->meshRenderers[static_cast<size_t>(rendererIndex)].materialColor);
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (field == ScenePropertyField::MeshRendererId) {
        propertyEdit_.text = object->meshRenderers[static_cast<size_t>(rendererIndex)].id;
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (IsMeshRendererField(field)) {
        const float value = SceneMeshRendererFieldValue(
            object->meshRenderers[static_cast<size_t>(rendererIndex)], field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    } else {
        const float value = SceneFieldValue(*object, field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    }
    propertyEdit_.SelectAll();
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    RefreshScenePropertyEditScroll();
}

void EditorWorkspace::HandleScenePropertiesPress(Panel& panel, const UiInput& input) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (!prop.contains(input.mouseX, input.mouseY)) {
        return;
    }
    if (!state.doc.FindObject(state.activeObject)) {
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.lightRemoveButton.w > 1.0f &&
        state.propertyLayout.lightRemoveButton.contains(input.mouseX, input.mouseY)) {
        (void)RemoveLightFromActiveObject(panel);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.meshRemoveButton.w > 1.0f &&
        state.propertyLayout.meshRemoveButton.contains(input.mouseX, input.mouseY)) {
        (void)RemoveSceneComponentFromActiveObject(panel, SceneComponentType::Mesh);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.addComponentButton.w > 1.0f &&
        state.propertyLayout.addComponentButton.contains(input.mouseX, input.mouseY)) {
        OpenComponentPicker(panel);
        return;
    }
    if (state.propertyLayout.componentsHeader.contains(input.mouseX, input.mouseY)) {
        state.componentsExpanded = !state.componentsExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded &&
        state.propertyLayout.transformHeader.contains(input.mouseX, input.mouseY)) {
        state.transformExpanded = !state.transformExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.meshHeader.w > 1.0f &&
        state.propertyLayout.meshHeader.contains(input.mouseX, input.mouseY)) {
        state.meshExpanded = !state.meshExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded) {
        for (size_t r = 0; r < state.propertyLayout.meshRenderers.size(); ++r) {
            const SceneMeshRendererLayout& rendererLayout =
                state.propertyLayout.meshRenderers[r];
            if (rendererLayout.removeButton.w > 1.0f &&
                rendererLayout.removeButton.contains(input.mouseX, input.mouseY)) {
                (void)RemoveMeshRendererFromActiveObject(panel, static_cast<int>(r));
                return;
            }
            if (rendererLayout.header.w > 1.0f &&
                rendererLayout.header.contains(input.mouseX, input.mouseY)) {
                if (r < state.meshRendererExpanded.size()) {
                    state.meshRendererExpanded[r] = !state.meshRendererExpanded[r];
                }
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                ClampScenePropertiesScroll(panel);
                return;
            }
            const bool expanded = r < state.meshRendererExpanded.size() &&
                                  state.meshRendererExpanded[r];
            if (expanded && rendererLayout.textureCycleButton.w > 1.0f &&
                rendererLayout.textureCycleButton.contains(input.mouseX, input.mouseY)) {
                (void)CycleMeshRendererBuiltinTexture(panel.id, static_cast<int>(r));
                return;
            }
            if (expanded && rendererLayout.textureImportButton.w > 1.0f &&
                rendererLayout.textureImportButton.contains(input.mouseX, input.mouseY)) {
                if (onBrowseMeshTexture) {
                    onBrowseMeshTexture(panel.id, static_cast<int>(r));
                }
                return;
            }
            if (expanded && rendererLayout.textureClearButton.w > 1.0f &&
                rendererLayout.textureClearButton.contains(input.mouseX, input.mouseY)) {
                (void)ClearMeshRendererTexture(panel.id, static_cast<int>(r));
                return;
            }
        }
    }
    if (state.componentsExpanded && state.propertyLayout.lightHeader.w > 0.0f &&
        state.propertyLayout.lightHeader.contains(input.mouseX, input.mouseY)) {
        state.lightExpanded = !state.lightExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    for (int index = 0; index < static_cast<int>(ScenePropertyField::Count); ++index) {
        const Rect fieldRect = state.propertyLayout.fields[index];
        if (fieldRect.w > 1.0f && fieldRect.h > 1.0f &&
            fieldRect.contains(input.mouseX, input.mouseY)) {
            const ScenePropertyField field = static_cast<ScenePropertyField>(index);
            if (IsSceneEnumField(field)) {
                // A real dropdown: clicking opens the list of choices anchored
                // below the field. The value only changes when an option is
                // picked.
                OpenPropertyDropdown(panel, field);
            } else if (IsMeshRendererToggle(field)) {
                (void)ToggleSceneMeshRendererFlag(panel, field);
            } else {
                StartScenePropertyEdit(panel, field);
            }
            return;
        }
    }
    if (state.componentsExpanded) {
        for (size_t r = 0; r < state.propertyLayout.meshRenderers.size(); ++r) {
            const SceneMeshRendererLayout& rendererLayout =
                state.propertyLayout.meshRenderers[r];
            for (const SceneMeshRendererRow& row : BuildSceneMeshRendererRows()) {
                const Rect fieldRect = rendererLayout.fields[static_cast<int>(row.field)];
                if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f ||
                    !fieldRect.contains(input.mouseX, input.mouseY)) {
                    continue;
                }
                if (IsMeshRendererToggle(row.field)) {
                    (void)ToggleSceneMeshRendererFlag(panel, row.field,
                                                      static_cast<int>(r));
                } else {
                    StartScenePropertyEdit(panel, row.field, static_cast<int>(r));
                }
                return;
            }
        }
    }
}

void EditorWorkspace::ClosePropertyPopup() { propertyPopup_ = PropertyPopupState{}; }

void EditorWorkspace::OpenPropertyDropdown(Panel& panel, ScenePropertyField field) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !IsSceneEnumField(field)) {
        return;
    }
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->light.has_value()) {
        return;
    }
    const int index = static_cast<int>(field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return;
    }
    const Rect fieldRect = state.propertyLayout.fields[index];
    if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) {
        return;
    }
    const SceneLight& light = *object->light;
    if (field == ScenePropertyField::LightMode && light.type == SceneLightType::Area) {
        return; // Area lights are fixed to Baked, like Unity's Inspector.
    }
    if (field == ScenePropertyField::LightAreaShape && light.type != SceneLightType::Area) {
        return;
    }
    if (field == ScenePropertyField::ShadowType && light.type == SceneLightType::Area) {
        return;
    }
    const int count = SceneEnumOptionCount(field);
    if (count <= 0 || count > kMaxPropertyPopupItems) {
        return;
    }
    propertyPopup_ = PropertyPopupState{};
    propertyPopup_.kind = PropertyPopupKind::Dropdown;
    propertyPopup_.panelId = panel.id;
    propertyPopup_.objectId = state.activeObject;
    propertyPopup_.field = field;
    propertyPopup_.anchor = fieldRect;
    propertyPopup_.selectedIndex = SceneEnumCurrentIndex(*object, field);
    propertyPopup_.itemCount = count;
    for (int i = 0; i < count; ++i) {
        propertyPopup_.labels[i] = SceneEnumOptionLabel(field, i);
        propertyPopup_.enabled[i] = true;
    }
    LayoutPropertyPopup();
}

void EditorWorkspace::OpenComponentPicker(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return;
    }
    const Rect anchor = state.propertyLayout.addComponentButton;
    if (anchor.w <= 1.0f || anchor.h <= 1.0f) {
        return;
    }
    propertyPopup_ = PropertyPopupState{};
    propertyPopup_.kind = PropertyPopupKind::ComponentPicker;
    propertyPopup_.panelId = panel.id;
    propertyPopup_.objectId = state.activeObject;
    propertyPopup_.field = ScenePropertyField::None;
    propertyPopup_.anchor = anchor;
    const SceneComponentType types[] = {SceneComponentType::Transform, SceneComponentType::Light,
                                        SceneComponentType::Mesh,
                                        SceneComponentType::MeshRenderer};
    propertyPopup_.itemCount = 4;
    for (int i = 0; i < 4; ++i) {
        const bool owned = state.doc.HasComponent(state.activeObject, types[i]);
        propertyPopup_.labels[i] = SceneComponentDisplayName(types[i]);
        if (types[i] == SceneComponentType::MeshRenderer) {
            // Mesh Renderer is repeatable: every click appends another one.
            propertyPopup_.enabled[i] = true;
            propertyPopup_.hints[i] = owned ? "可添加多个" : "";
        } else {
            propertyPopup_.enabled[i] = types[i] != SceneComponentType::Transform && !owned;
            propertyPopup_.hints[i] =
                types[i] == SceneComponentType::Transform ? "已有（唯一）" : (owned ? "已有" : "");
        }
    }
    propertyPopup_.selectedIndex = -1;
    LayoutPropertyPopup();
}

bool EditorWorkspace::SetScenePropertyEnum(Panel& panel, ScenePropertyField field,
                                           int optionIndex) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !IsSceneEnumField(field)) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->light.has_value()) {
        return false;
    }
    const int count = SceneEnumOptionCount(field);
    if (optionIndex < 0 || optionIndex >= count) {
        return false;
    }
    SceneLight& light = *object->light;
    const int current = SceneEnumCurrentIndex(*object, field);
    if (optionIndex == current) {
        return true;
    }
    switch (field) {
    case ScenePropertyField::LightType:
        light.type = static_cast<SceneLightType>(optionIndex);
        if (light.type == SceneLightType::Area) {
            light.mode = SceneLightMode::Baked;
        }
        break;
    case ScenePropertyField::LightMode:
        if (light.type == SceneLightType::Area) {
            return false;
        }
        light.mode = static_cast<SceneLightMode>(optionIndex);
        break;
    case ScenePropertyField::LightAreaShape:
        if (light.type != SceneLightType::Area) {
            return false;
        }
        light.areaShape = static_cast<SceneAreaLightShape>(optionIndex);
        break;
    case ScenePropertyField::ShadowType:
        if (light.type == SceneLightType::Area) {
            return false;
        }
        light.shadowType = static_cast<SceneShadowType>(optionIndex);
        break;
    default:
        return false;
    }
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    state.typeAheadPrefix.clear();
    CommitSceneHistory(panel, ScenePropertyHistoryLabel(field));
    return true;
}

bool EditorWorkspace::AddComponentToActiveObject(Panel& panel, SceneComponentType type) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    std::string error;
    if (!state.doc.AddComponent(state.activeObject, type, error)) {
        return false;
    }
    state.componentsExpanded = true;
    if (type == SceneComponentType::Light) {
        state.lightExpanded = true;
    } else if (type == SceneComponentType::Mesh) {
        state.meshExpanded = true;
    } else if (type == SceneComponentType::MeshRenderer) {
        state.meshRendererExpanded.push_back(true);
    }
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    const char* label = "添加组件";
    if (type == SceneComponentType::Light) {
        label = "添加光源组件";
    } else if (type == SceneComponentType::Mesh) {
        label = "添加 Mesh 组件";
    } else if (type == SceneComponentType::MeshRenderer) {
        label = "添加 Mesh Renderer 组件";
    }
    CommitSceneHistory(panel, label);
    return true;
}

bool EditorWorkspace::RemoveSceneComponentFromActiveObject(Panel& panel,
                                                          SceneComponentType type) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    std::string error;
    if (!state.doc.RemoveComponent(state.activeObject, type, error)) {
        return false;
    }
    if (type == SceneComponentType::Mesh) {
        ExitSceneMeshEditMode(panel);
        ExitSceneMaterialMode(panel);
    } else if (type == SceneComponentType::MeshRenderer) {
        if (!state.meshRendererExpanded.empty()) {
            state.meshRendererExpanded.pop_back();
        }
        const SceneObject* active = state.doc.FindObject(state.activeObject);
        if (!active || active->meshRenderers.empty()) {
            ExitSceneMaterialMode(panel);
        }
    }
    state.componentsExpanded = true;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, type == SceneComponentType::Light
                                  ? "移除光源组件"
                                  : (type == SceneComponentType::Mesh
                                         ? "移除 Mesh 组件"
                                         : "移除 Mesh Renderer 组件"));
    return true;
}

bool EditorWorkspace::RemoveMeshRendererFromActiveObject(Panel& panel, int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    std::string error;
    if (!state.doc.RemoveMeshRenderer(state.activeObject, rendererIndex, error)) {
        return false;
    }
    if (rendererIndex >= 0 &&
        static_cast<size_t>(rendererIndex) < state.meshRendererExpanded.size()) {
        state.meshRendererExpanded.erase(state.meshRendererExpanded.begin() + rendererIndex);
    }
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    if (!active || active->meshRenderers.empty()) {
        ExitSceneMaterialMode(panel);
    }
    state.componentsExpanded = true;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, "移除 Mesh Renderer 组件");
    return true;
}

bool EditorWorkspace::RemoveLightFromActiveObject(Panel& panel) {
    return RemoveSceneComponentFromActiveObject(panel, SceneComponentType::Light);
}

bool EditorWorkspace::ToggleSceneMeshRendererFlag(Panel& panel, ScenePropertyField field,
                                                  int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !IsMeshRendererToggle(field)) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return false;
    }
    SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    bool* flag = nullptr;
    switch (field) {
    case ScenePropertyField::MeshRendererEnabled:
        flag = &renderer.enabled;
        break;
    case ScenePropertyField::MeshRendererCastShadows:
        flag = &renderer.castShadows;
        break;
    case ScenePropertyField::MeshRendererReceiveShadows:
        flag = &renderer.receiveShadows;
        break;
    case ScenePropertyField::MeshRendererUvRepeat:
        flag = &renderer.uvRepeat;
        break;
    default:
        return false;
    }
    *flag = !*flag;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    CommitSceneHistory(panel, ScenePropertyHistoryLabel(field));
    return true;
}

void EditorWorkspace::LayoutPropertyPopup() {
    if (propertyPopup_.kind == PropertyPopupKind::None) {
        return;
    }
    Panel* panel = FindPanel(propertyPopup_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        ClosePropertyPopup();
        return;
    }
    SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || state.activeObject != propertyPopup_.objectId) {
        ClosePropertyPopup();
        return;
    }
    Rect anchor{};
    if (propertyPopup_.kind == PropertyPopupKind::Dropdown) {
        const int index = static_cast<int>(propertyPopup_.field);
        if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count) ||
            !IsSceneEnumField(propertyPopup_.field) || !object->light.has_value()) {
            ClosePropertyPopup();
            return;
        }
        anchor = state.propertyLayout.fields[index];
        propertyPopup_.selectedIndex = SceneEnumCurrentIndex(*object, propertyPopup_.field);
    } else {
        anchor = state.propertyLayout.addComponentButton;
        const SceneComponentType types[] = {SceneComponentType::Transform,
                                            SceneComponentType::Light,
                                            SceneComponentType::Mesh,
                                            SceneComponentType::MeshRenderer};
        for (int i = 0; i < 4; ++i) {
            const bool owned = state.doc.HasComponent(propertyPopup_.objectId, types[i]);
            if (types[i] == SceneComponentType::MeshRenderer) {
                // Keep the repeatable Mesh Renderer entry in sync every time
                // the picker is laid out.
                propertyPopup_.enabled[i] = true;
                propertyPopup_.hints[i] = owned ? "可添加多个" : "";
            } else {
                propertyPopup_.enabled[i] =
                    types[i] != SceneComponentType::Transform && !owned;
                propertyPopup_.hints[i] = types[i] == SceneComponentType::Transform
                                              ? "已有（唯一）"
                                              : (owned ? "已有" : "");
            }
        }
    }
    if (anchor.w <= 1.0f || anchor.h <= 1.0f) {
        ClosePropertyPopup();
        return;
    }
    propertyPopup_.anchor = anchor;
    const int count = std::clamp(propertyPopup_.itemCount, 0, kMaxPropertyPopupItems);
    const float itemHeight = S(30.0f);
    const float padding = S(5.0f);
    const float gap = S(2.0f);
    const float labelPxSize = 13.0f;
    const int labelPx = Px(labelPxSize);
    const int hintPx = Px(11.0f);
    float desiredWidth = std::max(anchor.w, S(132.0f));
    for (int i = 0; i < count; ++i) {
        const float labelWidth =
            fonts_.Measure(propertyPopup_.labels[i], kFaceRegular, labelPx);
        float hintWidth = 0.0f;
        if (!propertyPopup_.hints[i].empty()) {
            hintWidth = fonts_.Measure(propertyPopup_.hints[i], kFaceRegular, hintPx) + S(14.0f);
        }
        const float checkWidth =
            propertyPopup_.kind == PropertyPopupKind::Dropdown ? S(26.0f) : 0.0f;
        desiredWidth = std::max(desiredWidth, labelWidth + hintWidth + checkWidth + S(30.0f));
    }
    const Rect area = WorkArea();
    const float maxWidth = std::max(S(100.0f), area.w - S(12.0f));
    const float popupWidth = std::min(desiredWidth, maxWidth);
    const float popupHeight = padding * 2.0f + itemHeight * static_cast<float>(count);
    float x = anchor.x;
    x = std::clamp(x, area.x + S(6.0f),
                   std::max(area.x + S(6.0f), area.right() - popupWidth - S(6.0f)));
    float y = anchor.bottom() + gap;
    if (y + popupHeight > area.bottom() - S(6.0f)) {
        y = anchor.y - popupHeight - gap;
    }
    y = std::clamp(y, area.y + S(4.0f),
                   std::max(area.y + S(4.0f), area.bottom() - popupHeight - S(6.0f)));
    propertyPopup_.rect = {x, y, popupWidth, popupHeight};
    for (int i = 0; i < kMaxPropertyPopupItems; ++i) {
        propertyPopup_.items[i] = {};
    }
    for (int i = 0; i < count; ++i) {
        propertyPopup_.items[i] = {x + padding, y + padding + itemHeight * static_cast<float>(i),
                                   popupWidth - padding * 2.0f, itemHeight};
    }
}

void EditorWorkspace::UpdatePropertyPopupInput(const UiInput& input) {
    if (propertyPopup_.kind == PropertyPopupKind::None) {
        return;
    }
    LayoutPropertyPopup();
    if (propertyPopup_.kind == PropertyPopupKind::None) {
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        ClosePropertyPopup();
        return;
    }
    if (input.mousePressedRight) {
        ClosePropertyPopup();
        return;
    }
    if (std::fabs(input.scrollX) > 0.0001f || std::fabs(input.scrollY) > 0.0001f) {
        ClosePropertyPopup();
        return;
    }
    const float mx = input.mouseX;
    const float my = input.mouseY;
    if (input.mousePressed) {
        propertyPopup_.pressedItem = -1;
        if (!propertyPopup_.rect.contains(mx, my)) {
            ClosePropertyPopup();
            return;
        }
        for (int i = 0; i < propertyPopup_.itemCount; ++i) {
            if (propertyPopup_.items[i].contains(mx, my)) {
                if (propertyPopup_.enabled[i]) {
                    propertyPopup_.pressedItem = i;
                }
                break;
            }
        }
    }
    if (input.mouseReleased) {
        const int item = propertyPopup_.pressedItem;
        propertyPopup_.pressedItem = -1;
        if (item < 0 || item >= propertyPopup_.itemCount ||
            !propertyPopup_.items[item].contains(mx, my) ||
            !propertyPopup_.enabled[item]) {
            return;
        }
        const PropertyPopupKind kind = propertyPopup_.kind;
        const ScenePropertyField field = propertyPopup_.field;
        Panel* panel = FindPanel(propertyPopup_.panelId);
        ClosePropertyPopup();
        if (!panel || panel->type != PanelType::SceneEditor) {
            return;
        }
        if (kind == PropertyPopupKind::Dropdown) {
            (void)SetScenePropertyEnum(*panel, field, item);
        } else if (kind == PropertyPopupKind::ComponentPicker) {
            SceneComponentType type = SceneComponentType::Transform;
            if (item == 1) {
                type = SceneComponentType::Light;
            } else if (item == 2) {
                type = SceneComponentType::Mesh;
            } else if (item == 3) {
                type = SceneComponentType::MeshRenderer;
            }
            (void)AddComponentToActiveObject(*panel, type);
        }
    }
}

Rect EditorWorkspace::PropertyPopupItemRect(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return {};
    }
    return propertyPopup_.items[index];
}

std::string EditorWorkspace::PropertyPopupItemLabelAt(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return {};
    }
    return propertyPopup_.labels[index];
}

std::string EditorWorkspace::PropertyPopupItemHintAt(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return {};
    }
    return propertyPopup_.hints[index];
}

bool EditorWorkspace::PropertyPopupItemEnabled(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return false;
    }
    return propertyPopup_.enabled[index];
}

bool EditorWorkspace::ApplyScenePropertyText(Panel& panel, const std::string& text,
                                             bool reportError) {
    if (propertyEdit_.field == ScenePropertyField::None || panel.type != PanelType::SceneEditor ||
        !panel.scene.loaded || propertyEdit_.panelId != panel.id) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(propertyEdit_.objectId);
    if (!object) {
        return false;
    }
    if (propertyEdit_.field == ScenePropertyField::Name) {
        const std::string previous = object->name;
        std::string error;
        if (!state.doc.RenameObject(propertyEdit_.objectId, text, error)) {
            if (reportError) {
                propertyEdit_.error = error.empty() ? "名称无效" : error;
            }
            return false;
        }
        propertyEdit_.error.clear();
        const SceneObject* renamed = state.doc.FindObject(propertyEdit_.objectId);
        if (renamed && renamed->name != previous) {
            MarkSceneDirty(panel);
            state.rowsDirty = true;
            RebuildOutlinerRows(panel);
            EnsureOutlinerRowVisible(panel, propertyEdit_.objectId);
        }
        return true;
    }
    if (IsMeshRendererField(propertyEdit_.field)) {
        if (propertyEdit_.rendererIndex < 0 ||
            static_cast<size_t>(propertyEdit_.rendererIndex) >= object->meshRenderers.size()) {
            return false;
        }
        SceneMeshRenderer& renderer =
            object->meshRenderers[static_cast<size_t>(propertyEdit_.rendererIndex)];
        if (IsMeshRendererToggle(propertyEdit_.field)) {
            return false;
        }
        if (propertyEdit_.field == ScenePropertyField::MeshRendererId) {
            std::string error;
            if (!state.doc.RenameMeshRenderer(propertyEdit_.objectId,
                                              propertyEdit_.rendererIndex, text, error)) {
                propertyEdit_.error = error.empty() ? "编号无效" : error;
                return false;
            }
            propertyEdit_.error.clear();
        } else if (propertyEdit_.field == ScenePropertyField::MeshRendererColor) {
            Vec3 color;
            if (!ParseLightHexColor(text, color)) {
                if (reportError) {
                    propertyEdit_.error = "请输入 #RRGGBB 颜色";
                }
                return false;
            }
            propertyEdit_.error.clear();
            renderer.materialColor = color;
        } else {
            float value = 0.0f;
            if (!ParseSceneNumber(text, value)) {
                if (reportError) {
                    propertyEdit_.error = "请输入有效数字";
                }
                return false;
            }
            switch (propertyEdit_.field) {
            case ScenePropertyField::MeshRendererMetallic:
            case ScenePropertyField::MeshRendererSmoothness:
                if (value < 0.0f || value > 1.0f) {
                    if (reportError) {
                        propertyEdit_.error =
                            propertyEdit_.field == ScenePropertyField::MeshRendererMetallic
                                ? "金属度需在 0 到 1 之间"
                                : "光滑度需在 0 到 1 之间";
                    }
                    return false;
                }
                propertyEdit_.error.clear();
                if (propertyEdit_.field == ScenePropertyField::MeshRendererMetallic) {
                    renderer.metallic = value;
                } else {
                    renderer.smoothness = value;
                }
                break;
            case ScenePropertyField::MeshRendererUvOffsetU:
            case ScenePropertyField::MeshRendererUvOffsetV:
            case ScenePropertyField::MeshRendererUvScaleU:
            case ScenePropertyField::MeshRendererUvScaleV:
                if (value < -64.0f || value > 64.0f) {
                    if (reportError) {
                        propertyEdit_.error = "UV 数值需在 -64 到 64 之间";
                    }
                    return false;
                }
                propertyEdit_.error.clear();
                if (propertyEdit_.field == ScenePropertyField::MeshRendererUvOffsetU) {
                    renderer.uvOffset.x = value;
                } else if (propertyEdit_.field == ScenePropertyField::MeshRendererUvOffsetV) {
                    renderer.uvOffset.y = value;
                } else if (propertyEdit_.field == ScenePropertyField::MeshRendererUvScaleU) {
                    renderer.uvScale.x = value;
                } else {
                    renderer.uvScale.y = value;
                }
                break;
            case ScenePropertyField::MeshRendererUvRotation:
                if (value < -3600.0f || value > 3600.0f) {
                    if (reportError) {
                        propertyEdit_.error = "旋转角度需在 -3600 到 3600 之间";
                    }
                    return false;
                }
                propertyEdit_.error.clear();
                renderer.uvRotation = value;
                break;
            default:
                if (reportError) {
                    propertyEdit_.error = "不支持的属性";
                }
                return false;
            }
        }
        const bool changed = propertyEdit_.restoreMeshRenderer &&
                             !SameMeshRendererValues(renderer,
                                                     propertyEdit_.originalMeshRenderer);
        const bool shouldDirty = propertyEdit_.dirtyBefore || changed;
        if (state.dirty != shouldDirty) {
            state.dirty = shouldDirty;
            RefreshSceneTitle(panel);
        }
        return true;
    }
    if (IsLightField(propertyEdit_.field)) {
        if (!object->light.has_value()) {
            return false;
        }
        SceneLight& light = *object->light;
        if (propertyEdit_.field == ScenePropertyField::LightColor) {
            Vec3 color;
            if (!ParseLightHexColor(text, color)) {
                if (reportError) {
                    propertyEdit_.error = "请输入 #RRGGBB 颜色";
                }
                return false;
            }
            propertyEdit_.error.clear();
            light.color = color;
        } else {
            float value = 0.0f;
            if (!ParseSceneNumber(text, value)) {
                if (reportError) {
                    propertyEdit_.error = "请输入有效数字";
                }
                return false;
            }
            std::string validationError;
            if (!SetSceneLightFieldValue(light, propertyEdit_.field, value, validationError)) {
                if (reportError) {
                    propertyEdit_.error = validationError.empty() ? "数值超出允许范围"
                                                                  : validationError;
                }
                return false;
            }
            propertyEdit_.error.clear();
        }
        const bool changed =
            propertyEdit_.restoreLight && !SameLightValues(light, propertyEdit_.originalLight);
        const bool shouldDirty = propertyEdit_.dirtyBefore || changed;
        if (state.dirty != shouldDirty) {
            state.dirty = shouldDirty;
            RefreshSceneTitle(panel);
        }
        return true;
    }
    float value = 0.0f;
    if (!ParseSceneNumber(text, value)) {
        if (reportError) {
            propertyEdit_.error = "请输入有效数字";
        }
        return false;
    }
    propertyEdit_.error.clear();
    const float previous = SceneFieldValue(*object, propertyEdit_.field);
    if (value != previous) {
        SetSceneFieldValue(*object, propertyEdit_.field, value);
    }
    const bool shouldDirty =
        propertyEdit_.dirtyBefore || value != propertyEdit_.originalValue;
    if (state.dirty != shouldDirty) {
        state.dirty = shouldDirty;
        RefreshSceneTitle(panel);
    }
    return true;
}

void EditorWorkspace::CancelScenePropertyEdit() {
    if (propertyEdit_.field == ScenePropertyField::None) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (Panel* panel = FindPanel(propertyEdit_.panelId)) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
            (propertyEdit_.field == ScenePropertyField::Name ||
             IsTransformField(propertyEdit_.field) || IsLightField(propertyEdit_.field) ||
             IsMeshRendererField(propertyEdit_.field))) {
            if (SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId)) {
                if (propertyEdit_.field == ScenePropertyField::Name) {
                    // The name field renames live while typing; Esc must put
                    // the old name back instead of leaving a half-typed name.
                    if (object->name != propertyEdit_.originalText) {
                        std::string ignored;
                        if (panel->scene.doc.RenameObject(propertyEdit_.objectId,
                                                          propertyEdit_.originalText, ignored)) {
                            panel->scene.rowsDirty = true;
                            RebuildOutlinerRows(*panel);
                            EnsureOutlinerRowVisible(*panel, propertyEdit_.objectId);
                        }
                    }
                } else if (IsLightField(propertyEdit_.field)) {
                    if (propertyEdit_.restoreLight && object->light.has_value()) {
                        *object->light = propertyEdit_.originalLight;
                    }
                } else if (IsMeshRendererField(propertyEdit_.field)) {
                    if (propertyEdit_.restoreMeshRenderer &&
                        propertyEdit_.rendererIndex >= 0 &&
                        static_cast<size_t>(propertyEdit_.rendererIndex) <
                            object->meshRenderers.size()) {
                        object->meshRenderers[static_cast<size_t>(propertyEdit_.rendererIndex)] =
                            propertyEdit_.originalMeshRenderer;
                    }
                } else if (SceneFieldValue(*object, propertyEdit_.field) !=
                           propertyEdit_.originalValue) {
                    SetSceneFieldValue(*object, propertyEdit_.field, propertyEdit_.originalValue);
                }
            }
            const bool shouldDirty = propertyEdit_.dirtyBefore;
            if (panel->scene.dirty != shouldDirty) {
                panel->scene.dirty = shouldDirty;
                RefreshSceneTitle(*panel);
            }
        }
    }
    propertyEdit_ = PropertyEditState{};
}

void EditorWorkspace::ConfirmScenePropertyEdit(bool blur) {
    if (propertyEdit_.field == ScenePropertyField::None) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (propertyEdit_.field == ScenePropertyField::Name) {
        if (ApplyScenePropertyText(*panel, propertyEdit_.text, true)) {
            const SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId);
            const bool changed = object && object->name != propertyEdit_.originalText;
            propertyEdit_ = PropertyEditState{};
            ClampScenePropertiesScroll(*panel);
            if (changed) {
                CommitSceneHistory(*panel, ScenePropertyHistoryLabel(ScenePropertyField::Name));
            } else {
                SyncSceneDirtyFromSaved(*panel);
            }
        } else if (blur) {
            propertyEdit_ = PropertyEditState{};
        }
        return;
    }
    if (ApplyScenePropertyText(*panel, propertyEdit_.text, true)) {
        const ScenePropertyField field = propertyEdit_.field;
        const SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId);
        bool changed = false;
        if (object) {
            if (IsLightField(field)) {
                changed = propertyEdit_.restoreLight && object->light.has_value() &&
                          !SameLightValues(*object->light, propertyEdit_.originalLight);
            } else if (IsMeshRendererField(field)) {
                changed = propertyEdit_.restoreMeshRenderer &&
                          propertyEdit_.rendererIndex >= 0 &&
                          static_cast<size_t>(propertyEdit_.rendererIndex) <
                              object->meshRenderers.size() &&
                          !SameMeshRendererValues(
                              object->meshRenderers[static_cast<size_t>(propertyEdit_.rendererIndex)],
                                                  propertyEdit_.originalMeshRenderer);
            } else {
                changed = SceneFieldValue(*object, field) != propertyEdit_.originalValue;
            }
        }
        propertyEdit_ = PropertyEditState{};
        ClampScenePropertiesScroll(*panel);
        if (changed) {
            CommitSceneHistory(*panel, ScenePropertyHistoryLabel(field));
        } else {
            SyncSceneDirtyFromSaved(*panel);
        }
    } else if (propertyEdit_.field == ScenePropertyField::MeshRendererId && !blur) {
        // Keep an invalid / duplicate 编号 open with its red error instead of
        // silently discarding what the user typed.
        RefreshScenePropertyEditScroll();
    } else {
        CancelScenePropertyEdit();
        ClampScenePropertiesScroll(*panel);
    }
}

void EditorWorkspace::RefreshScenePropertyEditScroll() {
    if (propertyEdit_.field == ScenePropertyField::None) {
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    const int index = static_cast<int>(propertyEdit_.field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return;
    }
    const Rect field =
        ScenePropertyFieldRect(*panel, propertyEdit_.field, propertyEdit_.rendererIndex);
    if (field.w <= 1.0f || field.h <= 1.0f) {
        propertyEdit_.scrollX = 0.0f;
        return;
    }
    const int inputPx = Px(13.0f);
    const float inset = S(TextInsetForField(*this, propertyEdit_.field));
    const float maxWidth = std::max(0.0f, field.w - inset - S(6.0f));
    const float caretX =
        fonts_.MeasurePrefix(propertyEdit_.text, propertyEdit_.caret, kFaceRegular, inputPx);
    if (caretX - propertyEdit_.scrollX > maxWidth) {
        propertyEdit_.scrollX = caretX - maxWidth;
    } else if (caretX - propertyEdit_.scrollX < 0.0f) {
        propertyEdit_.scrollX = caretX;
    }
    const float textWidth = fonts_.Measure(propertyEdit_.text, kFaceRegular, inputPx);
    propertyEdit_.scrollX =
        std::clamp(propertyEdit_.scrollX, 0.0f, std::max(0.0f, textWidth - maxWidth));
}

size_t EditorWorkspace::ScenePropertyEditCaretFromMouse(float mouseX) const {
    const Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor ||
        propertyEdit_.field == ScenePropertyField::None) {
        return propertyEdit_.caret;
    }
    const int index = static_cast<int>(propertyEdit_.field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return propertyEdit_.caret;
    }
    const Rect field =
        ScenePropertyFieldRect(*panel, propertyEdit_.field, propertyEdit_.rendererIndex);
    if (field.w <= 1.0f || field.h <= 1.0f) {
        return propertyEdit_.caret;
    }
    const int inputPx = Px(13.0f);
    const float inset = S(TextInsetForField(*this, propertyEdit_.field));
    const float local = mouseX - field.x - inset + propertyEdit_.scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t cursor = 0;
    size_t best = 0;
    float bestDistance = local;
    while (cursor < propertyEdit_.text.size()) {
        const size_t next = Utf8NextIndex(propertyEdit_.text, cursor);
        const float width =
            fonts_.MeasurePrefix(propertyEdit_.text, next, kFaceRegular, inputPx);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        cursor = next;
    }
    return best;
}

void EditorWorkspace::UpdateScenePropertyEditInput(const UiInput& input) {
    if (propertyEdit_.field == ScenePropertyField::None) {
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    const int index = static_cast<int>(propertyEdit_.field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (input.mousePressed || input.mousePressedRight) {
        const Rect field =
            ScenePropertyFieldRect(*panel, propertyEdit_.field, propertyEdit_.rendererIndex);
        if (!input.mousePressedRight && field.w > 0.0f && field.h > 0.0f &&
            field.contains(input.mouseX, input.mouseY)) {
            const size_t clicked = ScenePropertyEditCaretFromMouse(input.mouseX);
            if (input.shift) {
                propertyEdit_.caret = clicked;
            } else {
                propertyEdit_.SetCaret(clicked);
            }
            propertyEdit_.blinkStart = time_;
            propertyEdit_.mouseSelecting = true;
            RefreshScenePropertyEditScroll();
            return;
        }
        propertyEdit_.mouseSelecting = false;
        ConfirmScenePropertyEdit(true);
        return;
    }
    if (input.mouseReleased) {
        propertyEdit_.mouseSelecting = false;
    }
    if (propertyEdit_.mouseSelecting && input.mouseDown) {
        propertyEdit_.caret = ScenePropertyEditCaretFromMouse(input.mouseX);
        propertyEdit_.blinkStart = time_;
        RefreshScenePropertyEditScroll();
    }

    if (MatchesShortcut(input, ShortcutAction::Save)) {
        ConfirmScenePropertyEdit(false);
        if (propertyEdit_.field == ScenePropertyField::None) {
            if (Panel* target = FindPanel(panel->id)) {
                (void)SaveScenePanel(*target);
            }
        } else {
            RefreshScenePropertyEditScroll();
        }
        return;
    }

    if (input.keys.empty() && input.chars.empty()) {
        RefreshScenePropertyEditScroll();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        propertyEdit_.mouseSelecting = false;
        CancelScenePropertyEdit();
        ClampScenePropertiesScroll(*panel);
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        propertyEdit_.mouseSelecting = false;
        ConfirmScenePropertyEdit(false);
        return;
    }

    const std::string beforeText = propertyEdit_.text;
    const size_t beforeCaret = propertyEdit_.caret;
    const size_t beforeAnchor = propertyEdit_.anchor;
    TextEditLimits limits;
    limits.maxCodepoints = propertyEdit_.field == ScenePropertyField::Name ? 120 : 32;
    limits.tabToSpace = false;
    bool changed = TextEditHandleKeys(propertyEdit_, input, limits);
    changed = TextEditHandleChars(propertyEdit_, input, limits) || changed;
    if (propertyEdit_.text != beforeText || propertyEdit_.caret != beforeCaret ||
        propertyEdit_.anchor != beforeAnchor) {
        propertyEdit_.blinkStart = time_;
    }
    if (changed) {
        propertyEdit_.error.clear();
        if (propertyEdit_.field != ScenePropertyField::Name) {
            (void)ApplyScenePropertyText(*panel, propertyEdit_.text, false);
        }
    }
    RefreshScenePropertyEditScroll();
}

// ---------------------------------------------------------------------------
// Properties drawing
// ---------------------------------------------------------------------------

void EditorWorkspace::DrawScenePropertiesPanel(DrawList& drawList, Panel& panel) {
    SceneUiState& state = panel.scene;
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f) {
        return;
    }
    drawList.AddRect(prop, theme_.editorBg);
    const float padX = S(12.0f);
    const int titlePx = Px(13.0f);
    const Rect titleRect{prop.x + padX, prop.y + S(6.0f), std::max(0.0f, prop.w - padX * 2.0f),
                         S(24.0f)};
    drawList.AddTextEllipsized(fonts_, titleRect.x,
                               BaselineInRect(titleRect, kFaceBold, titlePx), "属性", kFaceBold,
                               titlePx, theme_.text, titleRect.w);

    const float clipTop = titleRect.bottom() + S(2.0f);
    const Rect contentClip{prop.x, clipTop, prop.w, std::max(0.0f, prop.bottom() - clipTop)};
    const int bodyPx = Px(12.0f);
    const int inputPx = Px(13.0f);
    drawList.SetScissor(contentClip);

    if (!state.loaded || panel.scenePath.empty()) {
        const Rect hintRect{prop.x + padX, clipTop + S(8.0f), std::max(0.0f, prop.w - padX * 2.0f),
                            S(24.0f)};
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, bodyPx), "尚未创建场景",
                                   kFaceRegular, bodyPx, theme_.textFaint, hintRect.w);
        drawList.ResetScissor();
        return;
    }
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    if (!active) {
        const Rect hintRect{prop.x + padX, clipTop + S(8.0f), std::max(0.0f, prop.w - padX * 2.0f),
                            S(24.0f)};
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, bodyPx), "未选择物体",
                                   kFaceRegular, bodyPx, theme_.textFaint, hintRect.w);
        drawList.ResetScissor();
        return;
    }
    const ScenePropertyLayout& layout = state.propertyLayout;
    const bool overlayOpen = actionMenu_.open || draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
                             outlinerDragPanelId_ >= 0 || modal_.kind != ModalKind::None ||
                             inlineEdit_.kind != InlineEditKind::None ||
                             propertyEdit_.field != ScenePropertyField::None ||
                             propertyPopup_.kind != PropertyPopupKind::None;

    auto fieldEditing = [&](ScenePropertyField field, int rendererIndex = 0) {
        return propertyEdit_.field == field && propertyEdit_.panelId == panel.id &&
               propertyEdit_.objectId == active->id &&
               propertyEdit_.rendererIndex == rendererIndex;
    };
    auto drawEditableField = [&](const Rect& field, ScenePropertyField fieldId,
                                 const std::string& displayText, int rendererIndex = 0) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        const bool editing = fieldEditing(fieldId, rendererIndex);
        Color border = editing ? (propertyEdit_.error.empty() ? theme_.fieldBorderFocus
                                                              : theme_.danger)
                               : theme_.fieldBorder;
        drawList.AddRoundedRect(field, S(5.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)), border);
        const float inset = S(TextInsetForField(*this, fieldId));
        if (fieldId == ScenePropertyField::LightColor && active->light.has_value()) {
            // Unity-style Color swatch: the editable value beside it is the
            // hex colour (#RRGGBB) and updates the swatch live.
            const float swatchSize = std::min(S(14.0f), field.h - S(8.0f));
            const Rect swatch{field.x + S(7.0f), field.y + (field.h - swatchSize) * 0.5f,
                              swatchSize, swatchSize};
            drawList.AddRoundedRect(swatch, S(3.0f),
                                    SceneLightSwatchColor(*active->light));
            drawList.AddRoundedRectOutline(swatch, S(3.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.textDim, 190));
        } else if (fieldId == ScenePropertyField::MeshRendererColor &&
                   rendererIndex >= 0 &&
                   static_cast<size_t>(rendererIndex) < active->meshRenderers.size()) {
            const float swatchSize = std::min(S(14.0f), field.h - S(8.0f));
            const Rect swatch{field.x + S(7.0f), field.y + (field.h - swatchSize) * 0.5f,
                              swatchSize, swatchSize};
            SceneLight swatchSource;
            swatchSource.color =
                active->meshRenderers[static_cast<size_t>(rendererIndex)].materialColor;
            drawList.AddRoundedRect(swatch, S(3.0f), SceneLightSwatchColor(swatchSource));
            drawList.AddRoundedRectOutline(swatch, S(3.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.textDim, 190));
        }
        if (editing) {
            RefreshScenePropertyEditScroll();
            const float textStart = field.x + inset - propertyEdit_.scrollX;
            const float baseline = BaselineInRect(field, kFaceRegular, inputPx);
            drawList.SetScissor(field.inset(S(1.0f)));
            if (!propertyEdit_.text.empty() && propertyEdit_.HasSelection()) {
                const float startX =
                    textStart + fonts_.MeasurePrefix(propertyEdit_.text,
                                                     propertyEdit_.SelectionStart(),
                                                     kFaceRegular, inputPx);
                const float endX =
                    textStart + fonts_.MeasurePrefix(propertyEdit_.text,
                                                     propertyEdit_.SelectionEnd(),
                                                     kFaceRegular, inputPx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(3.0f), endX - startX, field.h - S(6.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            if (!propertyEdit_.text.empty()) {
                drawList.AddText(fonts_, textStart, baseline, propertyEdit_.text, kFaceRegular,
                                 inputPx, theme_.text);
            }
            const double elapsed = std::max(0.0, time_ - propertyEdit_.blinkStart);
            const bool caretVisible = elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
            if (caretVisible) {
                const float caretX =
                    textStart + fonts_.MeasurePrefix(propertyEdit_.text, propertyEdit_.caret,
                                                     kFaceRegular, inputPx);
                drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                  field.h - S(8.0f)},
                                 theme_.accent);
            }
            drawList.ResetScissor();
            drawList.SetScissor(contentClip);
        } else {
            const float maxWidth = std::max(0.0f, field.w - inset - S(6.0f));
            if (maxWidth > 0.0f) {
                drawList.AddTextEllipsized(fonts_, field.x + inset,
                                           BaselineInRect(field, kFaceRegular, inputPx), displayText,
                                           kFaceRegular, inputPx, theme_.text, maxWidth);
            }
        }
    };
    auto drawOptionField = [&](const Rect& field, const std::string& displayText, bool locked,
                               ScenePropertyField fieldId = ScenePropertyField::None) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        const bool popupOpenHere = propertyPopup_.kind == PropertyPopupKind::Dropdown &&
                                   propertyPopup_.panelId == panel.id &&
                                   propertyPopup_.field == fieldId;
        const bool hovered = !locked && !overlayOpen && field.contains(mouseX_, mouseY_);
        drawList.AddRoundedRect(field, S(5.0f),
                                popupOpenHere
                                    ? Mix(theme_.fieldBg, theme_.accent, 0.16f)
                                    : (hovered ? Mix(theme_.fieldBg, theme_.accent, 0.10f)
                                               : theme_.fieldBg));
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                       (hovered || popupOpenHere) ? theme_.fieldBorderFocus
                                                                  : theme_.fieldBorder);
        const float inset = S(9.0f);
        const float reservedRight = locked ? S(8.0f) : S(24.0f);
        const float maxWidth = std::max(0.0f, field.w - inset - reservedRight);
        if (maxWidth > 0.0f) {
            drawList.AddTextEllipsized(fonts_, field.x + inset,
                                       BaselineInRect(field, kFaceRegular, inputPx), displayText,
                                       kFaceRegular, inputPx,
                                       locked ? theme_.textDim : theme_.text, maxWidth);
        }
        if (!locked) {
            const Vec2 center{field.right() - S(13.0f), field.center().y};
            const Vec2 arrow[3] = {{center.x - S(3.5f), center.y - S(2.0f)},
                                   {center.x, center.y + S(2.0f)},
                                   {center.x + S(3.5f), center.y - S(2.0f)}};
            drawList.AddPolyline(arrow, 3, std::max(1.0f, S(1.4f)),
                                 (hovered || popupOpenHere) ? theme_.text : theme_.textDim);
        }
    };
    auto drawToggleField = [&](const Rect& field, bool enabledValue) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        const bool hovered = !overlayOpen && field.contains(mouseX_, mouseY_);
        drawList.AddRoundedRect(field, S(5.0f),
                                hovered ? Mix(theme_.fieldBg, theme_.accent, 0.10f)
                                        : theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                       hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const float boxSize = std::min(S(15.0f), field.h - S(8.0f));
        const Rect box{field.x + S(8.0f), field.y + (field.h - boxSize) * 0.5f, boxSize,
                       boxSize};
        if (enabledValue) {
            drawList.AddRoundedRect(box, S(3.5f), theme_.accent);
            icons::Check(drawList, box.inset(S(1.0f)),
                         theme_.dark ? Color{0x10, 0x18, 0x22, 255}
                                     : Color{255, 255, 255, 255});
        } else {
            drawList.AddRoundedRect(box, S(3.5f), theme_.fieldBg);
            drawList.AddRoundedRectOutline(box, S(3.5f), std::max(1.0f, S(1.25f)),
                                           hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
        }
        drawList.AddText(fonts_, box.right() + S(9.0f),
                         BaselineInRect(field, kFaceRegular, inputPx),
                         enabledValue ? "开启" : "关闭", kFaceRegular, inputPx,
                         enabledValue ? theme_.text : theme_.textDim);
    };

    // Object name: an object property, not a component.
    const Rect nameRowLabel{prop.x + padX, layout.nameField.y, std::max(0.0f, layout.nameField.x - prop.x - padX),
                            layout.nameField.h};
    drawList.AddTextEllipsized(fonts_, nameRowLabel.x,
                               BaselineInRect(nameRowLabel, kFaceRegular, bodyPx), "名称",
                               kFaceRegular, bodyPx, theme_.textDim, nameRowLabel.w);
    drawEditableField(layout.nameField, ScenePropertyField::Name, active->name);

    // "组件" category.
    const Rect componentsHeader = layout.componentsHeader;
    const bool componentsHover = !overlayOpen && componentsHeader.w > 0.0f &&
                                 componentsHeader.contains(mouseX_, mouseY_);
    if (componentsHover) {
        drawList.AddRoundedRect(componentsHeader.inset(S(1.0f)), S(5.0f), theme_.rowHover);
    }
    const float chevronSize = S(16.0f);
    const Rect componentsChevron{componentsHeader.x + S(2.0f),
                                 componentsHeader.center().y - chevronSize * 0.5f, chevronSize,
                                 chevronSize};
    icons::Chevron(drawList, componentsChevron, state.componentsExpanded, theme_.textDim);
    drawList.AddText(fonts_, componentsHeader.x + S(22.0f),
                     BaselineInRect(componentsHeader, kFaceBold, bodyPx), "组件", kFaceBold,
                     bodyPx, theme_.text);
    {
        const std::string countText = std::to_string(active->components.size());
        const float countWidth = fonts_.Measure(countText, kFaceRegular, bodyPx);
        drawList.AddText(fonts_, componentsHeader.right() - S(8.0f) - countWidth,
                         BaselineInRect(componentsHeader, kFaceRegular, bodyPx), countText,
                         kFaceRegular, bodyPx, theme_.textFaint);
    }

    if (state.componentsExpanded) {
        const Rect card = layout.transformCard;
        if (card.w > 1.0f && card.h > 1.0f) {
            drawList.AddRoundedRect(card, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(card, S(7.0f), std::max(1.0f, S(1.0f)), theme_.divider);
        }
        const Rect header = layout.transformHeader;
        const bool headerHover = !overlayOpen && header.w > 0.0f &&
                                 header.contains(mouseX_, mouseY_);
        const Rect transformChevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                    chevronSize, chevronSize};
        icons::Chevron(drawList, transformChevron, state.transformExpanded, theme_.textDim);
        drawList.AddText(fonts_, header.x + S(22.0f),
                         BaselineInRect(header, kFaceBold, titlePx), "Transform", kFaceBold,
                         titlePx, headerHover ? theme_.text : theme_.text);
        const float transformWidth = fonts_.Measure("Transform", kFaceBold, titlePx);
        const Rect subRect{header.x + S(22.0f) + transformWidth + S(8.0f), header.y,
                           std::max(0.0f, header.right() - (header.x + S(22.0f) + transformWidth + S(8.0f))),
                           header.h};
        if (subRect.w > 0.0f) {
            drawList.AddTextEllipsized(fonts_, subRect.x,
                                       BaselineInRect(subRect, kFaceRegular, bodyPx), "变换",
                                       kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
        }
        if (state.transformExpanded) {
            static const char* kRowLabels[3] = {"位置", "旋转 (°)", "缩放"};
            for (int row = 0; row < 3; ++row) {
                const Rect firstField = layout.fields[1 + row * 3];
                if (firstField.w <= 1.0f || firstField.h <= 1.0f) {
                    break;
                }
                const Rect labelRect{
                    prop.x + padX + S(8.0f), firstField.y,
                    std::max(0.0f, firstField.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                    firstField.h};
                if (labelRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, labelRect.x,
                                               BaselineInRect(labelRect, kFaceRegular, bodyPx),
                                               kRowLabels[row], kFaceRegular, bodyPx,
                                               theme_.textDim, labelRect.w);
                }
                for (int column = 0; column < 3; ++column) {
                    const ScenePropertyField fieldId =
                        static_cast<ScenePropertyField>(1 + row * 3 + column);
                    const int index = static_cast<int>(fieldId);
                    const Rect field = layout.fields[index];
                    if (field.w <= 1.0f || field.h <= 1.0f) {
                        continue;
                    }
                    drawEditableField(field, fieldId, FormatSceneNumber(SceneFieldValue(*active, fieldId)));
                    const char* axisLabel = column == 0 ? "X" : (column == 1 ? "Y" : "Z");
                    const Rect axisRect{field.x + S(7.0f), field.y, S(12.0f), field.h};
                    const int axisPx = Px(11.0f);
                    drawList.AddText(fonts_, axisRect.x,
                                     BaselineInRect(axisRect, kFaceBold, axisPx), axisLabel,
                                     kFaceBold, axisPx, AxisColorForTheme(theme_, column));
                }
            }
        }
        if (active->mesh.has_value() && layout.meshCard.w > 1.0f) {
            // Mesh component card: shows the stored geometry summary used by
            // Edit Mode (counts are derived from the real vertex / index data).
            const Rect meshCard = layout.meshCard;
            drawList.AddRoundedRect(meshCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(meshCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect header = layout.meshHeader;
            if (header.w > 0.0f && header.h > 0.0f) {
                const bool headerHover = !overlayOpen && header.contains(mouseX_, mouseY_);
                const Rect chevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, state.meshExpanded,
                               headerHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, header.x + S(22.0f),
                                 BaselineInRect(header, kFaceBold, titlePx), "Mesh", kFaceBold,
                                 titlePx, theme_.text);
                const float titleWidth = fonts_.Measure("Mesh", kFaceBold, titlePx);
                const float subX = header.x + S(22.0f) + titleWidth + S(8.0f);
                const Rect removeButton = layout.meshRemoveButton;
                const float subRight = removeButton.w > 1.0f ? removeButton.x - S(4.0f)
                                                             : header.right();
                const Rect subRect{subX, header.y, std::max(0.0f, subRight - subX), header.h};
                if (subRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, subRect.x,
                                               BaselineInRect(subRect, kFaceRegular, bodyPx),
                                               "网格", kFaceRegular, bodyPx, theme_.textFaint,
                                               subRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
            }
            if (state.meshExpanded && layout.meshInfo.w > 1.0f) {
                const SceneMesh& mesh = *active->mesh;
                Vec3 minimum{};
                Vec3 maximum{};
                if (!mesh.vertices.empty()) {
                    minimum = mesh.vertices.front();
                    maximum = minimum;
                    for (const Vec3& vertex : mesh.vertices) {
                        minimum.x = std::min(minimum.x, vertex.x);
                        minimum.y = std::min(minimum.y, vertex.y);
                        minimum.z = std::min(minimum.z, vertex.z);
                        maximum.x = std::max(maximum.x, vertex.x);
                        maximum.y = std::max(maximum.y, vertex.y);
                        maximum.z = std::max(maximum.z, vertex.z);
                    }
                }
                struct MeshInfoRow {
                    const char* label;
                    std::string value;
                };
                const std::vector<MeshInfoRow> rows = {
                    {"顶点", std::to_string(mesh.vertices.size())},
                    {"面", std::to_string(SceneMeshValidPolygonCount(mesh))},
                    {"三角形", std::to_string(SceneMeshValidTriangleCount(mesh))},
                    {"边", std::to_string(SceneMeshEdges(mesh).size())},
                    {"边界大小", FormatSceneNumber(maximum.x - minimum.x) + " × " +
                                     FormatSceneNumber(maximum.y - minimum.y) + " × " +
                                     FormatSceneNumber(maximum.z - minimum.z)},
                };
                const float infoStep = S(27.0f);
                const Rect info = layout.meshInfo;
                for (size_t row = 0; row < rows.size(); ++row) {
                    const float rowY = info.y + static_cast<float>(row) * infoStep;
                    if (rowY + S(24.0f) > info.bottom() + S(1.0f)) {
                        break;
                    }
                    const Rect rowRect{info.x + S(4.0f), rowY, std::max(0.0f, info.w - S(8.0f)),
                                       S(24.0f)};
                    if (row > 0) {
                        drawList.AddRect({rowRect.x, rowRect.y - S(1.5f), rowRect.w,
                                          std::max(1.0f, S(1.0f))},
                                         WithAlpha(theme_.divider, 120));
                    }
                    drawList.AddText(fonts_, rowRect.x + S(4.0f),
                                     BaselineInRect(rowRect, kFaceRegular, bodyPx),
                                     rows[row].label, kFaceRegular, bodyPx, theme_.textDim);
                    const float valueWidth =
                        fonts_.Measure(rows[row].value, kFaceRegular, inputPx);
                    drawList.AddText(fonts_, std::max(rowRect.x + S(4.0f),
                                                     rowRect.right() - S(5.0f) - valueWidth),
                                     BaselineInRect(rowRect, kFaceRegular, inputPx),
                                     rows[row].value, kFaceRegular, inputPx, theme_.text);
                }
            }
        }
        for (size_t rendererIndex = 0; rendererIndex < active->meshRenderers.size();
             ++rendererIndex) {
            if (rendererIndex >= layout.meshRenderers.size()) {
                break;
            }
            const SceneMeshRendererLayout& rendererLayout = layout.meshRenderers[rendererIndex];
            if (rendererLayout.card.w <= 1.0f) {
                continue;
            }
            // One Mesh Renderer card per renderer. Every card owns its 编号,
            // material parameters and switches; toggles apply immediately and
            // text / numeric fields use the live-edit / Enter / Esc flow.
            const Rect rendererCard = rendererLayout.card;
            drawList.AddRoundedRect(rendererCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(rendererCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const SceneMeshRenderer& renderer = active->meshRenderers[rendererIndex];
            const bool expanded = rendererIndex < state.meshRendererExpanded.size()
                                      ? state.meshRendererExpanded[rendererIndex]
                                      : true;
            const Rect header = rendererLayout.header;
            if (header.w > 0.0f && header.h > 0.0f) {
                const bool headerHover = !overlayOpen && header.contains(mouseX_, mouseY_);
                const Rect chevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, expanded,
                               headerHover ? theme_.text : theme_.textDim);
                const Color titleColor = renderer.enabled ? theme_.text : theme_.textDim;
                drawList.AddText(fonts_, header.x + S(22.0f),
                                 BaselineInRect(header, kFaceBold, titlePx), "Mesh Renderer",
                                 kFaceBold, titlePx, titleColor);
                const float titleWidth = fonts_.Measure("Mesh Renderer", kFaceBold, titlePx);
                const float subX = header.x + S(22.0f) + titleWidth + S(8.0f);
                const Rect removeButton = rendererLayout.removeButton;
                const float subRight = removeButton.w > 1.0f ? removeButton.x - S(4.0f)
                                                             : header.right();
                const Rect subRect{subX, header.y, std::max(0.0f, subRight - subX), header.h};
                if (subRect.w > 0.0f) {
                    std::string subtitle =
                        "#" + std::to_string(rendererIndex + 1) + " · " + renderer.id;
                    if (!renderer.enabled) {
                        subtitle += " · 已禁用";
                    }
                    drawList.AddTextEllipsized(fonts_, subRect.x,
                                               BaselineInRect(subRect, kFaceRegular, bodyPx),
                                               subtitle,
                                               kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
                if (expanded) {
                    for (const SceneMeshRendererRow& row : BuildSceneMeshRendererRows()) {
                        if (row.field == ScenePropertyField::MeshRendererUvOffsetU) {
                            const Rect slot = rendererLayout.textureSlot;
                            const Rect preview = rendererLayout.texturePreview;
                            if (slot.w > 1.0f && slot.h > 1.0f && preview.w > 1.0f) {
                                const float radius = S(7.0f);
                                drawList.AddRoundedRect(slot, radius,
                                                        WithAlpha(theme_.fieldBg, 150));
                                drawList.AddRoundedRectOutline(slot, radius,
                                                               std::max(1.0f, S(1.0f)),
                                                               WithAlpha(theme_.divider, 190));
                                drawList.AddRoundedRect(preview, S(6.0f),
                                                        Color{0x16, 0x1A, 0x22, 255});
                                const SceneTexturePtr shownTexture =
                                    renderer.texture ? renderer.texture
                                                     : MakeBuiltinSceneTexture("uv_grid");
                                if (shownTexture) {
                                    AddTextureMosaic(drawList, *shownTexture, preview.inset(S(2.0f)),
                                                     22, 22, renderer.texture ? 255 : 135);
                                }
                                drawList.AddRoundedRectOutline(
                                    preview, S(6.0f), std::max(1.0f, S(1.0f)),
                                    renderer.texture ? WithAlpha(theme_.accent, 185)
                                                     : theme_.fieldBorder);
                                const float textX = preview.right() + S(8.0f);
                                const float textRight = slot.right() - S(7.0f);
                                const Rect nameRect{textX, slot.y + S(6.0f),
                                                    std::max(0.0f, textRight - textX),
                                                    S(19.0f)};
                                const std::string textureName =
                                    renderer.texture ? renderer.texture->name
                                                     : std::string("UV 预览网格");
                                drawList.AddTextEllipsized(
                                    fonts_, nameRect.x,
                                    BaselineInRect(nameRect, kFaceBold, bodyPx), textureName,
                                    kFaceBold, bodyPx,
                                    renderer.texture ? theme_.text : theme_.textDim,
                                    nameRect.w);
                                const Rect metaRect{textX, nameRect.bottom() - S(1.0f),
                                                    std::max(0.0f, textRight - textX),
                                                    S(15.0f)};
                                std::string meta =
                                    renderer.texture
                                        ? (renderer.texture->builtinId.empty()
                                               ? std::to_string(renderer.texture->width) + " × " +
                                                     std::to_string(renderer.texture->height) +
                                                     " · 内嵌 PNG"
                                               : std::string("内置 · 256 × 256"))
                                        : std::string("未设置 · 材质模式显示预览");
                                drawList.AddTextEllipsized(
                                    fonts_, metaRect.x,
                                    BaselineInRect(metaRect, kFaceRegular, Px(10.5f)), meta,
                                    kFaceRegular, Px(10.5f), theme_.textFaint, metaRect.w);
                                const auto drawSlotButton = [&](const Rect& button,
                                                                const char* label,
                                                                bool enabled) {
                                    if (button.w <= 1.0f || button.h <= 1.0f) {
                                        return;
                                    }
                                    const bool hovered = enabled && !overlayOpen &&
                                                         button.contains(mouseX_, mouseY_);
                                    drawList.AddRoundedRect(
                                        button, S(5.0f),
                                        hovered ? WithAlpha(theme_.accent, 46)
                                                : WithAlpha(theme_.navBg, 190));
                                    drawList.AddRoundedRectOutline(
                                        button, S(5.0f), std::max(1.0f, S(1.0f)),
                                        hovered ? theme_.accent
                                                : WithAlpha(theme_.fieldBorder, 230));
                                    const int labelPx = Px(11.0f);
                                    const float labelWidth =
                                        fonts_.Measure(label, kFaceBold, labelPx);
                                    drawList.AddText(
                                        fonts_,
                                        button.center().x - labelWidth * 0.5f,
                                        BaselineInRect(button, kFaceBold, labelPx), label,
                                        kFaceBold, labelPx,
                                        enabled ? (hovered ? theme_.text : theme_.textDim)
                                                : theme_.textFaint);
                                };
                                drawSlotButton(rendererLayout.textureCycleButton, "切换", true);
                                drawSlotButton(rendererLayout.textureImportButton, "导入…",
                                               true);
                                drawSlotButton(rendererLayout.textureClearButton, "移除",
                                               renderer.texture != nullptr);
                            }
                        }
                        const Rect field =
                            rendererLayout.fields[static_cast<int>(row.field)];
                        if (field.w <= 1.0f || field.h <= 1.0f) {
                            continue;
                        }
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), field.y,
                            std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            field.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                        if (IsMeshRendererToggle(row.field)) {
                            drawToggleField(
                                field, SceneMeshRendererFieldValue(renderer, row.field) > 0.5f);
                        } else {
                            drawEditableField(field, row.field,
                                              FormatMeshRendererFieldValue(renderer, row.field),
                                              static_cast<int>(rendererIndex));
                        }
                    }
                }
            }
        }
        if (active->light.has_value() && layout.lightCard.w > 1.0f) {
            // Light component card: same chrome as Transform, followed by
            // the Unity Light Inspector fields that apply to this light.
            const Rect lightCard = layout.lightCard;
            drawList.AddRoundedRect(lightCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(lightCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect lightHeader = layout.lightHeader;
            if (lightHeader.w > 0.0f && lightHeader.h > 0.0f) {
                const bool lightHeaderHover =
                    !overlayOpen && lightHeader.contains(mouseX_, mouseY_);
                const Rect lightChevron{lightHeader.x + S(2.0f),
                                        lightHeader.center().y - chevronSize * 0.5f,
                                        chevronSize, chevronSize};
                icons::Chevron(drawList, lightChevron, state.lightExpanded,
                               lightHeaderHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, lightHeader.x + S(22.0f),
                                 BaselineInRect(lightHeader, kFaceBold, titlePx), "Light",
                                 kFaceBold, titlePx, theme_.text);
                const float lightTitleWidth = fonts_.Measure("Light", kFaceBold, titlePx);
                const float lightSubX = lightHeader.x + S(22.0f) + lightTitleWidth + S(8.0f);
                const Rect removeButton = layout.lightRemoveButton;
                const float subRight =
                    removeButton.w > 1.0f ? removeButton.x - S(4.0f) : lightHeader.right();
                const Rect lightSubRect{lightSubX, lightHeader.y,
                                        std::max(0.0f, subRight - lightSubX),
                                        lightHeader.h};
                if (lightSubRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, lightSubRect.x,
                                               BaselineInRect(lightSubRect, kFaceRegular, bodyPx),
                                               "光源", kFaceRegular, bodyPx, theme_.textFaint,
                                               lightSubRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover = !overlayOpen &&
                                             removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
                if (state.lightExpanded) {
                    for (const SceneLightRow& row : BuildSceneLightRows(*active)) {
                        const Rect field = layout.fields[static_cast<int>(row.field)];
                        if (field.w <= 1.0f || field.h <= 1.0f) {
                            continue;
                        }
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), field.y,
                            std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            field.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                        const std::string display =
                            FormatLightFieldValue(*active->light, row.field);
                        if (IsLightEnumField(row.field)) {
                            const bool locked = row.field == ScenePropertyField::LightMode &&
                                                active->light->type == SceneLightType::Area;
                            drawOptionField(field, display, locked, row.field);
                        } else {
                            drawEditableField(field, row.field, display);
                        }
                    }
                }
            }
        }
        // Add-component affordance below the last component card.
        const Rect addButton = layout.addComponentButton;
        if (addButton.w > 1.0f && addButton.h > 1.0f) {
            const bool addHover = !overlayOpen && addButton.contains(mouseX_, mouseY_);
            drawList.AddRoundedRect(addButton, S(6.0f),
                                    addHover ? Mix(theme_.fieldBg, theme_.accent, 0.12f)
                                             : WithAlpha(theme_.fieldBg, 170));
            drawList.AddRoundedRectOutline(addButton, S(6.0f), std::max(1.0f, S(1.0f)),
                                           addHover ? theme_.fieldBorderFocus
                                                    : theme_.fieldBorder);
            const float plusSize = S(13.0f);
            const Rect plusRect{addButton.x + S(10.0f),
                                addButton.center().y - plusSize * 0.5f, plusSize, plusSize};
            icons::Plus(drawList, plusRect, addHover ? theme_.accent : theme_.textDim);
            drawList.AddText(fonts_, addButton.x + S(30.0f),
                             BaselineInRect(addButton, kFaceRegular, bodyPx), "添加组件",
                             kFaceRegular, bodyPx, addHover ? theme_.text : theme_.textDim);
        }
    }
    drawList.ResetScissor();

    if (propertyEdit_.field != ScenePropertyField::None && propertyEdit_.panelId == panel.id &&
        propertyEdit_.objectId == active->id && !propertyEdit_.error.empty()) {
        const int errorPx = Px(12.0f);
        const Rect field = ScenePropertyFieldRect(panel, propertyEdit_.field,
                                                  propertyEdit_.rendererIndex);
        const float errorWidth = fonts_.Measure(propertyEdit_.error, kFaceRegular, errorPx);
        const float boxWidth =
            std::min(std::max(S(48.0f), errorWidth + S(14.0f)),
                     std::max(S(48.0f), prop.right() - field.x - S(8.0f)));
        const float boxHeight = S(22.0f);
        float boxY = field.bottom() + S(2.0f);
        if (boxY + boxHeight > prop.bottom() - S(2.0f)) {
            boxY = field.y - boxHeight - S(2.0f);
        }
        const Rect box{field.x, boxY, boxWidth, boxHeight};
        drawList.AddRoundedRect(box, S(5.0f), theme_.dialogBg);
        drawList.AddRoundedRectOutline(box, S(5.0f), std::max(1.0f, S(1.0f)), theme_.danger);
        drawList.AddTextEllipsized(fonts_, box.x + S(7.0f),
                                   BaselineInRect(box, kFaceRegular, errorPx), propertyEdit_.error,
                                   kFaceRegular, errorPx, theme_.danger, box.w - S(14.0f));
    }
    DrawPropertyPopup(drawList, panel);
}

void EditorWorkspace::DrawPropertyPopup(DrawList& drawList, const Panel& panel) {
    if (propertyPopup_.kind == PropertyPopupKind::None || propertyPopup_.panelId != panel.id) {
        return;
    }
    const Rect popup = propertyPopup_.rect;
    if (popup.w <= 0.0f || popup.h <= 0.0f) {
        return;
    }
    const float radius = S(9.0f);
    const float border = std::max(1.0f, S(1.0f));
    // Soft drop shadow, then the menu surface.
    drawList.AddRoundedRect({popup.x + S(1.0f), popup.y + S(3.0f), popup.w, popup.h}, radius,
                            theme_.shadow);
    drawList.AddRoundedRect(popup, radius, theme_.menuBg);
    drawList.AddRoundedRectOutline(popup, radius, border, theme_.menuBorder);
    const int itemPx = Px(13.0f);
    const int hintPx = Px(11.0f);
    for (int i = 0; i < propertyPopup_.itemCount && i < kMaxPropertyPopupItems; ++i) {
        const Rect item = propertyPopup_.items[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        const bool enabled = propertyPopup_.enabled[i];
        const bool hovered = enabled && item.contains(mouseX_, mouseY_);
        const bool pressed = hovered && propertyPopup_.pressedItem == i;
        const bool selected = propertyPopup_.kind == PropertyPopupKind::Dropdown &&
                              propertyPopup_.selectedIndex == i;
        if (pressed) {
            drawList.AddRoundedRect(item, S(6.0f), WithAlpha(theme_.accent, 80));
        } else if (hovered) {
            drawList.AddRoundedRect(item, S(6.0f),
                                    WithAlpha(theme_.menuHover, 235));
        } else if (selected) {
            drawList.AddRoundedRect(item, S(6.0f), WithAlpha(theme_.accent, 24));
        }
        const Color textColor =
            enabled ? (selected ? theme_.accent : theme_.text) : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(11.0f),
                         BaselineInRect(item, kFaceRegular, itemPx), propertyPopup_.labels[i],
                         kFaceRegular, itemPx, textColor);
        const std::string& hint = propertyPopup_.hints[i];
        if (!hint.empty()) {
            const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
            drawList.AddText(fonts_, item.right() - S(10.0f) - hintWidth,
                             BaselineInRect(item, kFaceRegular, hintPx), hint, kFaceRegular,
                             hintPx, theme_.textFaint);
        }
        if (selected) {
            const float checkSize = S(14.0f);
            const Rect checkRect{item.right() - checkSize - S(10.0f),
                                 item.center().y - checkSize * 0.5f, checkSize, checkSize};
            icons::Check(drawList, checkRect, theme_.accent);
        }
    }
}

void EditorWorkspace::DrawActionSubmenu(DrawList& drawList, float alpha, float slide) {
    if (!actionMenu_.open || !actionMenu_.submenuOpen || ContextMenuSubmenuCount() <= 0) {
        return;
    }
    const float subAnimation = EaseOutCubic(actionMenu_.submenuAnim);
    if (subAnimation <= 0.001f) {
        return;
    }
    Rect menu = actionMenu_.submenuRect;
    if (menu.w <= 0.0f || menu.h <= 0.0f) {
        return;
    }
    menu.y -= slide;
    const float subAlpha = alpha * subAnimation;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, subAlpha));
    drawList.AddRoundedRectOutline(menu, radius, border, WithOpacity(theme_.menuBorder, subAlpha));
    const int itemPx = Px(13.0f);
    const int subCount = ContextMenuSubmenuCount();
    for (int i = 0; i < subCount; ++i) {
        Rect item = actionMenu_.submenuItems[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool enabled = actionMenu_.submenuEnabled[i];
        const bool pressed = enabled && actionMenu_.pressedSubmenuItem == i;
        const float hover = pressed ? 1.0f : EaseOutCubic(actionMenu_.submenuItemHover[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230), hover * subAlpha));
        }
        const Color textColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kFaceRegular, itemPx), ContextMenuSubmenuLabel(i),
                         kFaceRegular, itemPx, WithOpacity(textColor, subAlpha));
        if (ContextMenuSubmenuItemHasChild(i)) {
            const std::string arrow = ">";
            const float arrowWidth = fonts_.Measure(arrow, kFaceBold, Px(12.0f));
            drawList.AddText(fonts_, item.right() - S(12.0f) - arrowWidth,
                             BaselineInRect(item, kFaceBold, Px(12.0f)), arrow, kFaceBold,
                             Px(12.0f), WithOpacity(theme_.textDim, subAlpha));
        }
    }
}

void EditorWorkspace::DrawActionChildSubmenu(DrawList& drawList, float alpha, float slide) {
    if (!actionMenu_.open || !actionMenu_.childOpen || ContextMenuChildCount() <= 0) {
        return;
    }
    const float childAnimation = EaseOutCubic(actionMenu_.childAnim);
    if (childAnimation <= 0.001f) {
        return;
    }
    Rect menu = actionMenu_.childRect;
    if (menu.w <= 0.0f || menu.h <= 0.0f) {
        return;
    }
    menu.y -= slide;
    const float childAlpha = alpha * childAnimation;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, childAlpha));
    drawList.AddRoundedRectOutline(menu, radius, border,
                                   WithOpacity(theme_.menuBorder, childAlpha));
    const int itemPx = Px(13.0f);
    const int childCount = ContextMenuChildCount();
    for (int i = 0; i < childCount; ++i) {
        Rect item = actionMenu_.childItems[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool enabled = actionMenu_.childEnabled[i];
        const bool pressed = enabled && actionMenu_.pressedChildItem == i;
        const float hover = pressed ? 1.0f : EaseOutCubic(actionMenu_.childItemHover[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230),
                                                hover * childAlpha));
        }
        const Color textColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kFaceRegular, itemPx),
                         ContextMenuChildLabel(i), kFaceRegular, itemPx,
                         WithOpacity(textColor, childAlpha));
    }
}

} // namespace intro
