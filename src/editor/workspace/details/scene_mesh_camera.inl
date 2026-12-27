// Camera math and world-to-screen projection for edit-mode overlay drawing.
struct MeshEditCamera {
    Vec3 eye{};
    Vec3 forward{};
    Vec3 right{};
    Vec3 up{};
    Vec2 center{};
    float focal = 1.0f;
    float orthoScale = 1.0f;
    bool perspective = true;
    float nearPlane = kSceneNearPlane;
};

Vec3 MeshAdd(const Vec3& a, const Vec3& b);
Vec3 MeshScale(const Vec3& v, float s);

MeshEditCamera BuildMeshEditCamera(const SceneViewState& view, const Rect& body) {
    MeshEditCamera camera;
    if (view.cameraPreview.active) {
        // Keep the software rasteriser's projection identical to the
        // workspace viewport camera while previewing a Camera component.
        const SceneCameraPreviewState& preview = view.cameraPreview;
        camera.eye = preview.eye;
        camera.forward = preview.forward;
        camera.right = preview.right;
        camera.up = preview.up;
        const Rect frame = preview.FrameRect(body);
        camera.center = frame.center();
        camera.perspective = preview.perspective;
        if (preview.perspective) {
            camera.focal = std::max(1.0f, frame.h * 0.5f /
                                             std::max(preview.tanHalfFov, 1.0e-5f));
        } else {
            camera.orthoScale = std::max(frame.h * 0.5f /
                                             std::max(preview.orthoSize, 1.0e-5f),
                                         1.0e-6f);
        }
        camera.nearPlane = preview.nearPlane;
        return camera;
    }
    camera.center = body.center();
    const float cp = std::cos(view.pitch);
    const float sp = std::sin(view.pitch);
    const float cy = std::cos(view.yaw);
    const float sy = std::sin(view.yaw);
    const Vec3 dir{cp * sy, -cp * cy, sp};
    camera.eye = MeshAdd(view.target, MeshScale(dir, view.distance));
    camera.forward = MeshScale(dir, -1.0f);
    camera.right = {cy, sy, 0.0f};
    camera.up = {-sy * sp, cy * sp, cp};
    camera.perspective = view.perspective;
    const float fov = kPi * 0.25f;
    camera.focal = std::max(1.0f, body.h * 0.5f / std::tan(fov * 0.5f));
    camera.orthoScale = camera.focal / std::max(view.distance, 0.01f);
    return camera;
}

float MeshDot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 MeshAdd(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 MeshSub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 MeshScale(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }

Vec3 MeshCross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Vec3 MeshNormalize(const Vec3& v) {
    const float length = std::sqrt(MeshDot(v, v));
    return length > 1.0e-12f ? MeshScale(v, 1.0f / length) : Vec3{};
}

Vec3 MeshTransformPoint(const Mat4& matrix, const Vec3& p) {
    return {matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z + matrix.m[0][3],
            matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z + matrix.m[1][3],
            matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z + matrix.m[2][3]};
}

float MeshDet3(const Mat4& matrix) {
    return matrix.m[0][0] * (matrix.m[1][1] * matrix.m[2][2] - matrix.m[1][2] * matrix.m[2][1]) -
           matrix.m[0][1] * (matrix.m[1][0] * matrix.m[2][2] - matrix.m[1][2] * matrix.m[2][0]) +
           matrix.m[0][2] * (matrix.m[1][0] * matrix.m[2][1] - matrix.m[1][1] * matrix.m[2][0]);
}

Vec3 MeshToCamera(const MeshEditCamera& camera, const Vec3& p) {
    const Vec3 rel = MeshSub(p, camera.eye);
    return {MeshDot(rel, camera.right), MeshDot(rel, camera.up), MeshDot(rel, camera.forward)};
}

Vec2 MeshProjectCamera(const MeshEditCamera& camera, const Vec3& p) {
    if (camera.perspective) {
        const float inv = 1.0f / p.z;
        return {camera.center.x + p.x * inv * camera.focal,
                camera.center.y - p.y * inv * camera.focal};
    }
    return {camera.center.x + p.x * camera.orthoScale,
            camera.center.y - p.y * camera.orthoScale};
}

bool MeshProjectWorld(const MeshEditCamera& camera, const Vec3& world, Vec2& out,
                      float* depth = nullptr) {
    const Vec3 cameraPoint = MeshToCamera(camera, world);
    if (camera.perspective && cameraPoint.z < kSceneNearPlane) {
        return false;
    }
    out = MeshProjectCamera(camera, cameraPoint);
    if (depth) {
        *depth = cameraPoint.z;
    }
    return true;
}

bool MeshProjectSegment(const MeshEditCamera& camera, const Vec3& a, const Vec3& b, Vec2& outA,
                        Vec2& outB) {
    Vec3 ca = MeshToCamera(camera, a);
    Vec3 cb = MeshToCamera(camera, b);
    if (camera.perspective) {
        if (ca.z < kSceneNearPlane && cb.z < kSceneNearPlane) {
            return false;
        }
        if (ca.z < kSceneNearPlane) {
            const float t = (kSceneNearPlane - ca.z) / (cb.z - ca.z);
            ca = MeshAdd(ca, MeshScale(MeshSub(cb, ca), t));
        }
        if (cb.z < kSceneNearPlane) {
            const float t = (kSceneNearPlane - cb.z) / (ca.z - cb.z);
            cb = MeshAdd(cb, MeshScale(MeshSub(ca, cb), t));
        }
    }
    outA = MeshProjectCamera(camera, ca);
    outB = MeshProjectCamera(camera, cb);
    return true;
}

uint8_t MeshChannel(float value) {
    // Non-negative round-half-up: unlike std::lround this stays inline and
    // lets the per-pixel textured lighting loop auto-vectorise.
    return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

// Scene lights as the software mesh renderer sees them: the editable Light
// component plus the world-space position and basis of its Transform. Lights
// are collected once per viewport draw and evaluated for every shaded face.
