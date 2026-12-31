// Property metadata, enum labels, light/camera/mesh field conversion, and formatting.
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
    SceneComponentType::MeshRenderer, SceneComponentType::Camera, SceneComponentType::UIImage,
    SceneComponentType::UIText, SceneComponentType::UIButton, SceneComponentType::UICheckbox,
    SceneComponentType::UISlider, SceneComponentType::UIInputField, SceneComponentType::UIPanel,
    SceneComponentType::Collider, SceneComponentType::Rigidbody};
constexpr int kComponentPickerCount =
    static_cast<int>(sizeof(kComponentPickerTypes) / sizeof(kComponentPickerTypes[0]));

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

bool SceneObjectHasPluginComponent(const SceneObject& object,
                                   const std::string& componentId) {
    const std::string path = "@plugin/" + componentId;
    for (const SceneScriptInstance& script : object.scripts) {
        if (script.path == path && script.className == componentId) return true;
    }
    return false;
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

bool IsBoneField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::BoneHeadX) &&
           static_cast<int>(field) <= static_cast<int>(ScenePropertyField::BoneRotationZ);
}

bool IsBoneConstraintField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::BoneConstraintEnabled) &&
           static_cast<int>(field) <=
               static_cast<int>(ScenePropertyField::BoneConstraintClearInverse);
}

bool IsColliderField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::ColliderIsTrigger) &&
           static_cast<int>(field) <=
               static_cast<int>(ScenePropertyField::ColliderCapsuleDirection);
}

bool IsRigidbodyField(ScenePropertyField field) {
    return static_cast<int>(field) >= static_cast<int>(ScenePropertyField::RigidbodyMass) &&
           static_cast<int>(field) <=
               static_cast<int>(ScenePropertyField::RigidbodyInterpolate);
}

bool IsColliderEnumField(ScenePropertyField field) {
    return field == ScenePropertyField::ColliderShape ||
           field == ScenePropertyField::ColliderCapsuleDirection;
}

bool IsRigidbodyEnumField(ScenePropertyField field) {
    (void)field;
    return false;
}

// Boolean component fields drawn as an on/off switch and toggled on click.
bool IsSceneBoolField(ScenePropertyField field) {
    return field == ScenePropertyField::ColliderIsTrigger ||
           field == ScenePropertyField::RigidbodyUseGravity ||
           field == ScenePropertyField::RigidbodyInterpolate;
}

// For the first (X) field of an XYZ triple returns that X field, for Y / Z
// fields returns the matching X field as well, otherwise None. The layout
// and renderer use this to draw three side-by-side inputs for vector rows.
ScenePropertyField ScenePropertyVectorBase(ScenePropertyField field) {
    const int value = static_cast<int>(field);
    const int firsts[] = {static_cast<int>(ScenePropertyField::ColliderBoxPositionX),
                          static_cast<int>(ScenePropertyField::ColliderBoxRotationX),
                          static_cast<int>(ScenePropertyField::ColliderBoxScaleX),
                          static_cast<int>(ScenePropertyField::ColliderCapsulePositionX)};
    for (int first : firsts) {
        if (value >= first && value <= first + 2) {
            return static_cast<ScenePropertyField>(first);
        }
    }
    return ScenePropertyField::None;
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
           IsColliderEnumField(field) || IsRigidbodyEnumField(field) ||
           field == ScenePropertyField::MeshRendererMaterialMode ||
           field == ScenePropertyField::BoneConstraintTargetObject ||
           field == ScenePropertyField::BoneConstraintTargetBone;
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
    case ScenePropertyField::ColliderShape:
        return 3;
    case ScenePropertyField::ColliderCapsuleDirection:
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
    case ScenePropertyField::ColliderShape:
        if (optionIndex >= 0 && optionIndex < 3) {
            return SceneColliderShapeDisplayName(static_cast<SceneColliderShape>(optionIndex));
        }
        break;
    case ScenePropertyField::ColliderCapsuleDirection:
        if (optionIndex >= 0 && optionIndex < 3) {
            return SceneCapsuleDirectionName(static_cast<SceneCapsuleDirection>(optionIndex));
        }
        break;
    default:
        break;
    }
    return {};
}

int SceneEnumCurrentIndex(const SceneObject& object, ScenePropertyField field,
                          int colliderIndex = 0) {
    if (IsColliderEnumField(field)) {
        const SceneCollider* collider = object.ColliderAt(colliderIndex);
        if (collider == nullptr) {
            return -1;
        }
        return field == ScenePropertyField::ColliderShape
                   ? static_cast<int>(collider->shape)
                   : static_cast<int>(collider->capsuleDirection);
    }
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

bool SameSceneColliderValues(const SceneCollider& a, const SceneCollider& b) {
    const auto sameVec = [](const Vec3& x, const Vec3& y) {
        return x.x == y.x && x.y == y.y && x.z == y.z;
    };
    return a.isTrigger == b.isTrigger && a.friction == b.friction &&
           a.bounciness == b.bounciness && a.shape == b.shape &&
           sameVec(a.boxPosition, b.boxPosition) && sameVec(a.boxRotation, b.boxRotation) &&
           sameVec(a.boxScale, b.boxScale) && sameVec(a.capsulePosition, b.capsulePosition) &&
           a.capsuleRadius == b.capsuleRadius && a.capsuleHeight == b.capsuleHeight &&
           a.capsuleDirection == b.capsuleDirection;
}

bool SameSceneRigidbodyValues(const SceneRigidbody& a, const SceneRigidbody& b) {
    return a.mass == b.mass && a.drag == b.drag && a.angularDrag == b.angularDrag &&
           a.useGravity == b.useGravity && a.interpolate == b.interpolate;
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
    case ScenePropertyField::BoneHeadX:
    case ScenePropertyField::BoneHeadY:
    case ScenePropertyField::BoneHeadZ:
        return "修改骨骼起点";
    case ScenePropertyField::BoneTailX:
    case ScenePropertyField::BoneTailY:
    case ScenePropertyField::BoneTailZ:
        return "修改骨骼终点";
    case ScenePropertyField::BoneRotationX:
    case ScenePropertyField::BoneRotationY:
    case ScenePropertyField::BoneRotationZ:
        return "修改骨骼姿态旋转";
    case ScenePropertyField::BoneConstraintEnabled:
    case ScenePropertyField::BoneConstraintTargetObject:
    case ScenePropertyField::BoneConstraintTargetBone:
    case ScenePropertyField::BoneConstraintInfluence:
    case ScenePropertyField::BoneConstraintSetInverse:
    case ScenePropertyField::BoneConstraintClearInverse:
        return "修改骨骼 Child Of 约束";
    case ScenePropertyField::ColliderIsTrigger:
        return "切换触发器";
    case ScenePropertyField::ColliderFriction:
        return "修改摩擦力";
    case ScenePropertyField::ColliderBounciness:
        return "修改弹性";
    case ScenePropertyField::ColliderShape:
        return "切换碰撞体形状";
    case ScenePropertyField::ColliderCapsuleDirection:
        return "修改胶囊方向";
    case ScenePropertyField::ColliderBoxPositionX:
    case ScenePropertyField::ColliderBoxPositionY:
    case ScenePropertyField::ColliderBoxPositionZ:
    case ScenePropertyField::ColliderCapsulePositionX:
    case ScenePropertyField::ColliderCapsulePositionY:
    case ScenePropertyField::ColliderCapsulePositionZ:
        return "修改碰撞体位置";
    case ScenePropertyField::ColliderBoxRotationX:
    case ScenePropertyField::ColliderBoxRotationY:
    case ScenePropertyField::ColliderBoxRotationZ:
        return "修改碰撞体旋转";
    case ScenePropertyField::ColliderBoxScaleX:
    case ScenePropertyField::ColliderBoxScaleY:
    case ScenePropertyField::ColliderBoxScaleZ:
        return "修改碰撞体缩放";
    case ScenePropertyField::ColliderCapsuleRadius:
    case ScenePropertyField::ColliderCapsuleHeight:
        return "修改胶囊尺寸";
    case ScenePropertyField::RigidbodyMass:
        return "修改质量";
    case ScenePropertyField::RigidbodyDrag:
    case ScenePropertyField::RigidbodyAngularDrag:
        return "修改阻力";
    case ScenePropertyField::RigidbodyUseGravity:
        return "切换重力";
    case ScenePropertyField::RigidbodyInterpolate:
        return "切换自动补帧";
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

// Rows of the Collider component: shape first, then the parameters of the
// selected shape. Auto (mesh) derives its bounds from the mesh, so it has no
// editable relative transform; Cube exposes position / rotation / scale and
// Capsule exposes position / radius / height / direction.
std::vector<SceneLightRow> BuildSceneColliderRows(const SceneObject& object,
                                                  int colliderIndex = 0) {
    std::vector<SceneLightRow> rows;
    const SceneCollider* collider = object.ColliderAt(colliderIndex);
    if (collider == nullptr) {
        return rows;
    }
    rows.push_back({ScenePropertyField::ColliderIsTrigger, "触发器"});
    rows.push_back({ScenePropertyField::ColliderShape, "形状"});
    rows.push_back({ScenePropertyField::ColliderFriction, "摩擦力"});
    rows.push_back({ScenePropertyField::ColliderBounciness, "弹性"});
    if (collider->shape == SceneColliderShape::Auto) {
        // Nothing else to expose: the mesh bounds define the shape.
    } else if (collider->shape == SceneColliderShape::Capsule) {
        rows.push_back({ScenePropertyField::ColliderCapsulePositionX, "相对位置"});
        rows.push_back({ScenePropertyField::ColliderCapsuleRadius, "半径"});
        rows.push_back({ScenePropertyField::ColliderCapsuleHeight, "高度"});
        rows.push_back({ScenePropertyField::ColliderCapsuleDirection, "方向"});
    } else {
        rows.push_back({ScenePropertyField::ColliderBoxPositionX, "相对位置"});
        rows.push_back({ScenePropertyField::ColliderBoxRotationX, "旋转"});
        rows.push_back({ScenePropertyField::ColliderBoxScaleX, "缩放"});
    }
    return rows;
}

std::vector<SceneLightRow> BuildSceneRigidbodyRows(const SceneObject& object) {
    std::vector<SceneLightRow> rows;
    if (!object.rigidbody.has_value()) {
        return rows;
    }
    rows.push_back({ScenePropertyField::RigidbodyMass, "质量"});
    rows.push_back({ScenePropertyField::RigidbodyDrag, "阻力"});
    rows.push_back({ScenePropertyField::RigidbodyAngularDrag, "角阻力"});
    rows.push_back({ScenePropertyField::RigidbodyUseGravity, "重力"});
    rows.push_back({ScenePropertyField::RigidbodyInterpolate, "自动补帧"});
    return rows;
}

float SceneColliderFieldValue(const SceneCollider& collider, ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::ColliderIsTrigger:
        return collider.isTrigger ? 1.0f : 0.0f;
    case ScenePropertyField::ColliderFriction:
        return collider.friction;
    case ScenePropertyField::ColliderBounciness:
        return collider.bounciness;
    case ScenePropertyField::ColliderShape:
        return static_cast<float>(static_cast<int>(collider.shape));
    case ScenePropertyField::ColliderBoxPositionX:
        return collider.boxPosition.x;
    case ScenePropertyField::ColliderBoxPositionY:
        return collider.boxPosition.y;
    case ScenePropertyField::ColliderBoxPositionZ:
        return collider.boxPosition.z;
    case ScenePropertyField::ColliderBoxRotationX:
        return collider.boxRotation.x;
    case ScenePropertyField::ColliderBoxRotationY:
        return collider.boxRotation.y;
    case ScenePropertyField::ColliderBoxRotationZ:
        return collider.boxRotation.z;
    case ScenePropertyField::ColliderBoxScaleX:
        return collider.boxScale.x;
    case ScenePropertyField::ColliderBoxScaleY:
        return collider.boxScale.y;
    case ScenePropertyField::ColliderBoxScaleZ:
        return collider.boxScale.z;
    case ScenePropertyField::ColliderCapsulePositionX:
        return collider.capsulePosition.x;
    case ScenePropertyField::ColliderCapsulePositionY:
        return collider.capsulePosition.y;
    case ScenePropertyField::ColliderCapsulePositionZ:
        return collider.capsulePosition.z;
    case ScenePropertyField::ColliderCapsuleRadius:
        return collider.capsuleRadius;
    case ScenePropertyField::ColliderCapsuleHeight:
        return collider.capsuleHeight;
    case ScenePropertyField::ColliderCapsuleDirection:
        return static_cast<float>(static_cast<int>(collider.capsuleDirection));
    default:
        return 0.0f;
    }
}

float SceneRigidbodyFieldValue(const SceneRigidbody& rigidbody, ScenePropertyField field) {
    switch (field) {
    case ScenePropertyField::RigidbodyMass:
        return rigidbody.mass;
    case ScenePropertyField::RigidbodyDrag:
        return rigidbody.drag;
    case ScenePropertyField::RigidbodyAngularDrag:
        return rigidbody.angularDrag;
    case ScenePropertyField::RigidbodyUseGravity:
        return rigidbody.useGravity ? 1.0f : 0.0f;
    case ScenePropertyField::RigidbodyInterpolate:
        return rigidbody.interpolate ? 1.0f : 0.0f;
    default:
        return 0.0f;
    }
}

std::string FormatColliderFieldValue(const SceneCollider& collider, ScenePropertyField field) {
    if (field == ScenePropertyField::ColliderShape) {
        return SceneColliderShapeDisplayName(collider.shape);
    }
    if (field == ScenePropertyField::ColliderCapsuleDirection) {
        return SceneCapsuleDirectionName(collider.capsuleDirection);
    }
    if (field == ScenePropertyField::ColliderIsTrigger) {
        return collider.isTrigger ? "true" : "false";
    }
    return FormatSceneNumber(SceneColliderFieldValue(collider, field));
}

std::string FormatRigidbodyFieldValue(const SceneRigidbody& rigidbody, ScenePropertyField field) {
    if (field == ScenePropertyField::RigidbodyUseGravity) {
        return rigidbody.useGravity ? "true" : "false";
    }
    if (field == ScenePropertyField::RigidbodyInterpolate) {
        return rigidbody.interpolate ? "true" : "false";
    }
    return FormatSceneNumber(SceneRigidbodyFieldValue(rigidbody, field));
}

bool SetSceneColliderFieldValue(SceneCollider& collider, ScenePropertyField field, float value,
                                std::string& error) {
    auto reject = [&](const char* message) {
        error = message;
        return false;
    };
    if (!std::isfinite(value)) {
        return reject("请输入有效数字");
    }
    const bool colliderTransformField =
        (static_cast<int>(field) >= static_cast<int>(ScenePropertyField::ColliderBoxPositionX) &&
         static_cast<int>(field) <= static_cast<int>(ScenePropertyField::ColliderBoxScaleZ)) ||
        (static_cast<int>(field) >=
             static_cast<int>(ScenePropertyField::ColliderCapsulePositionX) &&
         static_cast<int>(field) <=
             static_cast<int>(ScenePropertyField::ColliderCapsuleDirection));
    if (collider.shape == SceneColliderShape::Auto && colliderTransformField) {
        return reject("自动（网格）碰撞体由网格决定，不能设置相对位置、旋转或缩放");
    }
    switch (field) {
    case ScenePropertyField::ColliderFriction:
        if (value < 0.0f || value > 10.0f) return reject("摩擦力范围为 0 ~ 10");
        collider.friction = value;
        return true;
    case ScenePropertyField::ColliderBounciness:
        if (value < 0.0f || value > 1.0f) return reject("弹性范围为 0 ~ 1");
        collider.bounciness = value;
        return true;
    case ScenePropertyField::ColliderBoxPositionX: collider.boxPosition.x = value; return true;
    case ScenePropertyField::ColliderBoxPositionY: collider.boxPosition.y = value; return true;
    case ScenePropertyField::ColliderBoxPositionZ: collider.boxPosition.z = value; return true;
    case ScenePropertyField::ColliderBoxRotationX: collider.boxRotation.x = value; return true;
    case ScenePropertyField::ColliderBoxRotationY: collider.boxRotation.y = value; return true;
    case ScenePropertyField::ColliderBoxRotationZ: collider.boxRotation.z = value; return true;
    case ScenePropertyField::ColliderBoxScaleX:
        if (value < 0.001f) return reject("碰撞体缩放必须不小于 0.001");
        collider.boxScale.x = value;
        return true;
    case ScenePropertyField::ColliderBoxScaleY:
        if (value < 0.001f) return reject("碰撞体缩放必须不小于 0.001");
        collider.boxScale.y = value;
        return true;
    case ScenePropertyField::ColliderBoxScaleZ:
        if (value < 0.001f) return reject("碰撞体缩放必须不小于 0.001");
        collider.boxScale.z = value;
        return true;
    case ScenePropertyField::ColliderCapsulePositionX: collider.capsulePosition.x = value; return true;
    case ScenePropertyField::ColliderCapsulePositionY: collider.capsulePosition.y = value; return true;
    case ScenePropertyField::ColliderCapsulePositionZ: collider.capsulePosition.z = value; return true;
    case ScenePropertyField::ColliderCapsuleRadius:
        if (value < 0.001f) return reject("胶囊半径必须不小于 0.001");
        collider.capsuleRadius = value;
        return true;
    case ScenePropertyField::ColliderCapsuleHeight:
        if (value < 0.0f) return reject("胶囊高度不能小于 0");
        collider.capsuleHeight = value;
        return true;
    default:
        return reject("该属性不支持直接输入");
    }
}

bool SetSceneRigidbodyFieldValue(SceneRigidbody& rigidbody, ScenePropertyField field, float value,
                                 std::string& error) {
    auto reject = [&](const char* message) {
        error = message;
        return false;
    };
    if (!std::isfinite(value)) {
        return reject("请输入有效数字");
    }
    switch (field) {
    case ScenePropertyField::RigidbodyMass:
        if (!(value > 0.0f) || value > 1000000.0f) return reject("质量范围为 0.001 ~ 1000000");
        rigidbody.mass = value;
        return true;
    case ScenePropertyField::RigidbodyDrag:
        if (value < 0.0f) return reject("阻力不能小于 0");
        rigidbody.drag = value;
        return true;
    case ScenePropertyField::RigidbodyAngularDrag:
        if (value < 0.0f) return reject("角阻力不能小于 0");
        rigidbody.angularDrag = value;
        return true;
    default:
        return reject("该属性不支持直接输入");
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

float SceneFieldValue(const SceneObject& object, ScenePropertyField field,
                      int boneIndex = -1) {
    if (field == ScenePropertyField::BoneConstraintInfluence) {
        if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= object.bones.size()) {
            return 0.0f;
        }
        return object.bones[static_cast<size_t>(boneIndex)].childOf.influence;
    }
    if (IsBoneField(field)) {
        if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= object.bones.size()) {
            return 0.0f;
        }
        const SceneBone& bone = object.bones[static_cast<size_t>(boneIndex)];
        const int value = static_cast<int>(field);
        const Vec3* vector = &bone.head;
        int base = static_cast<int>(ScenePropertyField::BoneHeadX);
        if (value >= static_cast<int>(ScenePropertyField::BoneRotationX)) {
            vector = &bone.rotation;
            base = static_cast<int>(ScenePropertyField::BoneRotationX);
        } else if (value >= static_cast<int>(ScenePropertyField::BoneTailX)) {
            vector = &bone.tail;
            base = static_cast<int>(ScenePropertyField::BoneTailX);
        }
        const int axis = static_cast<int>(field) - base;
        return axis == 0 ? vector->x : (axis == 1 ? vector->y : vector->z);
    }
    if (IsLightField(field)) {
        return object.light ? SceneLightFieldValue(*object.light, field) : 0.0f;
    }
    if (IsColliderField(field)) {
        return object.collider ? SceneColliderFieldValue(*object.collider, field) : 0.0f;
    }
    if (IsRigidbodyField(field)) {
        return object.rigidbody ? SceneRigidbodyFieldValue(*object.rigidbody, field) : 0.0f;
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

void SetSceneFieldValue(SceneObject& object, ScenePropertyField field, float value,
                        int boneIndex = -1) {
    if (field == ScenePropertyField::BoneConstraintInfluence) {
        if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= object.bones.size()) {
            return;
        }
        object.bones[static_cast<size_t>(boneIndex)].childOf.influence =
            std::clamp(value, 0.0f, 1.0f);
        return;
    }
    if (IsBoneField(field)) {
        if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= object.bones.size()) {
            return;
        }
        SceneBone& bone = object.bones[static_cast<size_t>(boneIndex)];
        const int fieldValue = static_cast<int>(field);
        Vec3* vector = &bone.head;
        int base = static_cast<int>(ScenePropertyField::BoneHeadX);
        if (fieldValue >= static_cast<int>(ScenePropertyField::BoneRotationX)) {
            vector = &bone.rotation;
            base = static_cast<int>(ScenePropertyField::BoneRotationX);
        } else if (fieldValue >= static_cast<int>(ScenePropertyField::BoneTailX)) {
            vector = &bone.tail;
            base = static_cast<int>(ScenePropertyField::BoneTailX);
        }
        const int axis = static_cast<int>(field) - base;
        if (axis == 0) {
            vector->x = value;
        } else if (axis == 1) {
            vector->y = value;
        } else {
            vector->z = value;
        }
        return;
    }
    if (IsLightField(field) || IsMeshRendererField(field) || IsCameraField(field) ||
        IsColliderField(field) || IsRigidbodyField(field)) {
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
    if (ScenePropertyVectorBase(field) != ScenePropertyField::None) {
        return 7.0f;
    }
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

enum class SceneUiField : int {
    Visible = 0, Hud, HudWidth, HudHeight, PanelWidth, PanelHeight, ImageFile, Text,
    Placeholder, FontFile, FontSize, BackgroundColor, TextColor, HoverColor,
    PressedColor, AccentColor, CornerRadius, Padding, Opacity, Checked, Value,
    MinValue, MaxValue, Step, Multiline, Password, HudAnchor, HudLayer, MaxLength,
    ShowValue,
};

bool SceneUiFieldIsMultilineText(const SceneUiElement& ui, SceneUiField field) {
    if (field != SceneUiField::Text) return false;
    return ui.type == SceneUiWidgetType::Text ||
           (ui.type == SceneUiWidgetType::InputField && ui.multiline);
}

enum class SceneUiEditKind { Toggle, Choice, Number, Text, Color, File };

struct SceneUiRow {
    SceneUiField field = SceneUiField::Visible;
    const char* label = "";
};

SceneUiEditKind SceneUiFieldEditKind(SceneUiField field) {
    switch (field) {
    case SceneUiField::Visible: case SceneUiField::Hud: case SceneUiField::Checked:
    case SceneUiField::Multiline: case SceneUiField::Password:
    case SceneUiField::ShowValue:
        return SceneUiEditKind::Toggle;
    case SceneUiField::HudAnchor:
        return SceneUiEditKind::Choice;
    case SceneUiField::ImageFile: case SceneUiField::FontFile:
        return SceneUiEditKind::File;
    case SceneUiField::Text: case SceneUiField::Placeholder:
        return SceneUiEditKind::Text;
    case SceneUiField::BackgroundColor: case SceneUiField::TextColor:
    case SceneUiField::HoverColor: case SceneUiField::PressedColor:
    case SceneUiField::AccentColor:
        return SceneUiEditKind::Color;
    default:
        return SceneUiEditKind::Number;
    }
}

int SceneUiFieldTypeCode(SceneUiField field) {
    switch (SceneUiFieldEditKind(field)) {
    case SceneUiEditKind::Toggle: return static_cast<int>(ScriptFieldType::Bool);
    case SceneUiEditKind::Text: case SceneUiEditKind::Color: case SceneUiEditKind::File:
    case SceneUiEditKind::Choice:
        return static_cast<int>(ScriptFieldType::String);
    default:
        return (field == SceneUiField::MaxLength || field == SceneUiField::HudLayer)
                   ? static_cast<int>(ScriptFieldType::Int)
                   : static_cast<int>(ScriptFieldType::Float);
    }
}

std::vector<SceneUiRow> BuildSceneUiRows(const SceneObject& object) {
    std::vector<SceneUiRow> rows;
    if (!object.ui.has_value()) return rows;
    const SceneUiElement& ui = *object.ui;
    const auto add = [&](SceneUiField field, const char* label) {
        rows.push_back({field, label});
    };
    add(SceneUiField::Visible, "控件可见");
    if (ui.type == SceneUiWidgetType::Panel) {
        add(SceneUiField::Hud, "HUD 模式");
        if (ui.hud) {
            add(SceneUiField::HudAnchor, "锚点");
            add(SceneUiField::HudLayer, "层级");
            add(SceneUiField::HudWidth, "设计宽度");
            add(SceneUiField::HudHeight, "设计高度");
        }
        add(SceneUiField::PanelWidth, "面板宽度");
        add(SceneUiField::PanelHeight, "面板高度");
        add(SceneUiField::BackgroundColor, "背景颜色");
        add(SceneUiField::CornerRadius, "圆角");
        add(SceneUiField::Opacity, "不透明度");
        return rows;
    }
    switch (ui.type) {
    case SceneUiWidgetType::Panel:
        break;
    case SceneUiWidgetType::Image:
        add(SceneUiField::ImageFile, "图片文件");
        add(SceneUiField::Text, "占位文字");
        add(SceneUiField::FontFile, "字体文件");
        add(SceneUiField::FontSize, "字体大小");
        add(SceneUiField::TextColor, "文字颜色");
        add(SceneUiField::BackgroundColor, "底色");
        break;
    case SceneUiWidgetType::Text:
        add(SceneUiField::Text, "显示文本");
        add(SceneUiField::FontFile, "字体文件");
        add(SceneUiField::FontSize, "字体大小");
        add(SceneUiField::TextColor, "文字颜色");
        add(SceneUiField::BackgroundColor, "底色");
        break;
    case SceneUiWidgetType::Button:
        add(SceneUiField::Text, "显示文本");
        add(SceneUiField::FontFile, "字体文件");
        add(SceneUiField::FontSize, "字体大小");
        add(SceneUiField::BackgroundColor, "底色");
        add(SceneUiField::TextColor, "文字颜色");
        add(SceneUiField::HoverColor, "悬浮颜色");
        add(SceneUiField::PressedColor, "按下颜色");
        break;
    case SceneUiWidgetType::Checkbox:
        add(SceneUiField::Checked, "选中");
        add(SceneUiField::Text, "显示文本");
        add(SceneUiField::FontFile, "字体文件");
        add(SceneUiField::FontSize, "字体大小");
        add(SceneUiField::AccentColor, "勾选颜色");
        add(SceneUiField::TextColor, "文字颜色");
        add(SceneUiField::BackgroundColor, "底色");
        break;
    case SceneUiWidgetType::Slider:
        add(SceneUiField::Value, "当前值");
        add(SceneUiField::MinValue, "最小值");
        add(SceneUiField::MaxValue, "最大值");
        add(SceneUiField::Step, "步长");
        add(SceneUiField::ShowValue, "显示数值");
        add(SceneUiField::AccentColor, "轨道颜色");
        add(SceneUiField::TextColor, "文字颜色");
        add(SceneUiField::BackgroundColor, "底色");
        add(SceneUiField::FontFile, "字体文件");
        add(SceneUiField::FontSize, "字体大小");
        break;
    case SceneUiWidgetType::InputField:
        add(SceneUiField::Text, "输入文本");
        add(SceneUiField::Placeholder, "占位提示");
        add(SceneUiField::Multiline, "多行输入");
        add(SceneUiField::Password, "密码模式");
        add(SceneUiField::MaxLength, "最大长度");
        add(SceneUiField::FontFile, "字体文件");
        add(SceneUiField::FontSize, "字体大小");
        add(SceneUiField::BackgroundColor, "底色");
        add(SceneUiField::TextColor, "文字颜色");
        add(SceneUiField::AccentColor, "强调颜色");
        break;
    }
    add(SceneUiField::CornerRadius, "圆角");
    add(SceneUiField::Padding, "内边距");
    add(SceneUiField::Opacity, "不透明度");
    return rows;
}

std::string FormatUiColor(Color color) {
    char buffer[16]{};
    if (color.a == 255) {
        std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", color.r, color.g, color.b);
    } else {
        std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X%02X", color.r, color.g, color.b,
                      color.a);
    }
    return buffer;
}

bool ParseUiColor(std::string text, Color& out) {
    text = TrimNumberText(text);
    if (!text.empty() && text[0] == '#') text.erase(text.begin());
    if (text.size() != 6 && text.size() != 8) return false;
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    uint8_t channels[4] = {0, 0, 0, 255};
    for (size_t i = 0; i < text.size(); i += 2) {
        const int hi = hex(text[i]);
        const int lo = hex(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        channels[i / 2] = static_cast<uint8_t>((hi << 4) | lo);
    }
    out = {channels[0], channels[1], channels[2], channels[3]};
    return true;
}

std::string SceneUiFieldDisplay(const SceneUiElement& ui, SceneUiField field) {
    switch (field) {
    case SceneUiField::Visible: return ui.visible ? "显示" : "隐藏";
    case SceneUiField::Hud: return ui.hud ? "开启" : "关闭";
    case SceneUiField::Checked: return ui.checked ? "选中" : "未选中";
    case SceneUiField::Multiline: return ui.multiline ? "开启" : "关闭";
    case SceneUiField::Password: return ui.password ? "开启" : "关闭";
    case SceneUiField::ShowValue: return ui.showValue ? "开启" : "关闭";
    case SceneUiField::HudAnchor: return SceneUiHudAnchorDisplayName(ui.hudAnchor);
    case SceneUiField::HudLayer: return std::to_string(ui.layer);
    case SceneUiField::ImageFile: return ui.imageFile;
    case SceneUiField::FontFile: return ui.fontFile;
    case SceneUiField::Text:
        return ui.type == SceneUiWidgetType::InputField ? ui.inputText : ui.text;
    case SceneUiField::Placeholder: return ui.placeholder;
    case SceneUiField::BackgroundColor: return FormatUiColor(ui.backgroundColor);
    case SceneUiField::TextColor: return FormatUiColor(ui.textColor);
    case SceneUiField::HoverColor: return FormatUiColor(ui.hoverColor);
    case SceneUiField::PressedColor: return FormatUiColor(ui.pressedColor);
    case SceneUiField::AccentColor: return FormatUiColor(ui.accentColor);
    case SceneUiField::MaxLength: return std::to_string(ui.maxLength);
    default: break;
    }
    float value = 0.0f;
    switch (field) {
    case SceneUiField::HudWidth: value = ui.hudDesignSize.x; break;
    case SceneUiField::HudHeight: value = ui.hudDesignSize.y; break;
    case SceneUiField::PanelWidth: value = ui.panelSize.x; break;
    case SceneUiField::PanelHeight: value = ui.panelSize.y; break;
    case SceneUiField::FontSize: value = ui.fontSize; break;
    case SceneUiField::CornerRadius: value = ui.cornerRadius; break;
    case SceneUiField::Padding: value = ui.padding; break;
    case SceneUiField::Opacity: value = ui.opacity; break;
    case SceneUiField::Value: value = ui.value; break;
    case SceneUiField::MinValue: value = ui.minValue; break;
    case SceneUiField::MaxValue: value = ui.maxValue; break;
    case SceneUiField::Step: value = ui.step; break;
    default: break;
    }
    return FormatSceneNumber(value);
}

bool SetSceneUiFieldNumber(SceneUiElement& ui, SceneUiField field, float value,
                           std::string& error) {
    switch (field) {
    case SceneUiField::HudWidth: ui.hudDesignSize.x = value; break;
    case SceneUiField::HudHeight: ui.hudDesignSize.y = value; break;
    case SceneUiField::PanelWidth: ui.panelSize.x = value; break;
    case SceneUiField::PanelHeight: ui.panelSize.y = value; break;
    case SceneUiField::FontSize: ui.fontSize = value; break;
    case SceneUiField::CornerRadius: ui.cornerRadius = value; break;
    case SceneUiField::Padding: ui.padding = value; break;
    case SceneUiField::Opacity: ui.opacity = value; break;
    case SceneUiField::Value: ui.value = value; break;
    case SceneUiField::MinValue: ui.minValue = value; break;
    case SceneUiField::MaxValue: ui.maxValue = value; break;
    case SceneUiField::Step: ui.step = value; break;
    case SceneUiField::HudLayer:
        if (value < -10000.0f || value > 10000.0f) {
            error = "层级需在 -10000 到 10000 之间";
            return false;
        }
        ui.layer = static_cast<int>(std::lround(value));
        break;
    case SceneUiField::MaxLength:
        if (value < 0.0f || value > 4096.0f) {
            error = "最大长度需在 0 到 4096 之间";
            return false;
        }
        ui.maxLength = static_cast<int>(std::lround(value));
        break;
    default:
        error = "不支持的 UI 属性";
        return false;
    }
    NormalizeSceneUiElement(ui);
    error.clear();
    return true;
}

bool ToggleSceneUiField(SceneUiElement& ui, SceneUiField field) {
    switch (field) {
    case SceneUiField::Visible: ui.visible = !ui.visible; return ui.visible;
    case SceneUiField::Hud: ui.hud = !ui.hud; return ui.hud;
    case SceneUiField::Checked: ui.checked = !ui.checked; return ui.checked;
    case SceneUiField::Multiline: ui.multiline = !ui.multiline; return ui.multiline;
    case SceneUiField::Password: ui.password = !ui.password; return ui.password;
    case SceneUiField::ShowValue: ui.showValue = !ui.showValue; return ui.showValue;
    default: return false;
    }
}

void SetSceneUiTextValue(SceneUiElement& ui, SceneUiField field, const std::string& text) {
    switch (field) {
    case SceneUiField::ImageFile: ui.imageFile = text; break;
    case SceneUiField::FontFile: ui.fontFile = text; break;
    case SceneUiField::Placeholder: ui.placeholder = text; break;
    case SceneUiField::Text:
        if (ui.type == SceneUiWidgetType::InputField) ui.inputText = text;
        else ui.text = text;
        break;
    default: break;
    }
    NormalizeSceneUiElement(ui);
}

bool SetSceneUiFieldText(SceneUiElement& ui, SceneUiField field, const std::string& text,
                         std::string& error) {
    const SceneUiEditKind kind = SceneUiFieldEditKind(field);
    if (kind == SceneUiEditKind::Color) {
        Color color;
        if (!ParseUiColor(text, color)) {
            error = "请输入 #RRGGBB 或 #RRGGBBAA 颜色";
            return false;
        }
        switch (field) {
        case SceneUiField::BackgroundColor: ui.backgroundColor = color; break;
        case SceneUiField::TextColor: ui.textColor = color; break;
        case SceneUiField::HoverColor: ui.hoverColor = color; break;
        case SceneUiField::PressedColor: ui.pressedColor = color; break;
        case SceneUiField::AccentColor: ui.accentColor = color; break;
        default: break;
        }
        error.clear();
        return true;
    }
    if (kind == SceneUiEditKind::Text || kind == SceneUiEditKind::File) {
        SetSceneUiTextValue(ui, field, text);
        error.clear();
        return true;
    }
    if (kind == SceneUiEditKind::Choice) {
        error = "该属性通过点击切换";
        return false;
    }
    if (kind == SceneUiEditKind::Number) {
        float value = 0.0f;
        if (!ParseSceneNumber(text, value)) {
            error = "请输入有效数字";
            return false;
        }
        return SetSceneUiFieldNumber(ui, field, value, error);
    }
    error = "该属性通过点击切换";
    return false;
}

bool SameSceneUiValues(const SceneUiElement& a, const SceneUiElement& b) {
    if (a.type != b.type) return false;
    for (int i = 0; i <= static_cast<int>(SceneUiField::ShowValue); ++i) {
        if (SceneUiFieldDisplay(a, static_cast<SceneUiField>(i)) !=
            SceneUiFieldDisplay(b, static_cast<SceneUiField>(i))) {
            return false;
        }
    }
    const auto sameVec = [](const Vec2& p, const Vec2& q) {
        return std::fabs(p.x - q.x) <= 1.0e-4f && std::fabs(p.y - q.y) <= 1.0e-4f;
    };
    return sameVec(a.textRectTopLeft, b.textRectTopLeft) &&
           sameVec(a.textRectBottomRight, b.textRectBottomRight);
}

} // namespace

bool EditorWorkspace::SetSceneColliderFieldForPreview(int panelId, int objectId,
                                                      ScenePropertyField field, float value,
                                                      std::string* error,
                                                      int colliderIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    SceneObject* object = panel->scene.doc.FindObject(objectId);
    SceneCollider* collider = object != nullptr ? object->ColliderAt(colliderIndex)
                                                : nullptr;
    if (collider == nullptr) {
        return false;
    }
    if (!object->linkedSceneFile.empty()) {
        if (error) {
            *error = "关联场景数据为只读";
        }
        return false;
    }
    std::string message;
    if (!SetSceneColliderFieldValue(*collider, field, value, message)) {
        if (error) {
            *error = message;
        }
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Properties geometry
// ---------------------------------------------------------------------------
