// Default light/camera factories, enum names, and transform matrix helpers.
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
