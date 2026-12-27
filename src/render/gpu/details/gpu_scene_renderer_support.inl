// GPU scene renderer constants, math, shadow helpers, and face-owner lookup.
namespace {

constexpr size_t kMinVertexBytes = 256u * 1024u;
constexpr uint32_t kMaxTextureEntries = 128u;
constexpr size_t kTextureSoftLimit = 64u;

struct ScenePushConstants {
    float viewProjection[16]; // column-major for GLSL
    float camera[4];          // perspective: eye.xyz + 1; ortho: toward-viewer xyz + 0
    float lightInfo[4];       // x = scene light count
    float material[4];        // metallic, smoothness, emission.r, emission.g
    float material2[4];       // emission.b, reserved...
};
static_assert(sizeof(ScenePushConstants) == 128, "push constants must stay within 128 bytes");

Vec3 Add3(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale3(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Normalize3(const Vec3& v) {
    const float length = std::sqrt(Dot3(v, v));
    return length > 1.0e-12f ? Scale3(v, 1.0f / length) : Vec3{};
}

Vec3 WorldPoint(const Mat4& m, const Vec3& p) {
    return {m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
            m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
            m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
}

float Determinant3(const Mat4& m) {
    return m.m[0][0] * (m.m[1][1] * m.m[2][2] - m.m[1][2] * m.m[2][1]) -
           m.m[0][1] * (m.m[1][0] * m.m[2][2] - m.m[1][2] * m.m[2][0]) +
           m.m[0][2] * (m.m[1][0] * m.m[2][1] - m.m[1][1] * m.m[2][0]);
}

void MulRowMajor(const float a[16], const float b[16], float out[16]) {
    float result[16]{};
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[row * 4 + k] * b[k * 4 + col];
            }
            result[row * 4 + col] = sum;
        }
    }
    std::memcpy(out, result, sizeof(result));
}

void BuildViewProjection(const GpuSceneCamera& camera, float aspect,
                         float columnMajor[16]) {
    const float r[3] = {camera.right.x, camera.right.y, camera.right.z};
    const float u[3] = {camera.up.x, camera.up.y, camera.up.z};
    const float f[3] = {camera.forward.x, camera.forward.y, camera.forward.z};
    const float view[16] = {
        r[0], r[1], r[2], -Dot3(camera.right, camera.eye),
        u[0], u[1], u[2], -Dot3(camera.up, camera.eye),
        f[0], f[1], f[2], -Dot3(camera.forward, camera.eye),
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    float projection[16]{};
    const float nearPlane = std::max(camera.nearPlane, 1.0e-4f);
    const float farPlane = std::max(camera.farPlane, nearPlane + 1.0e-4f);
    if (camera.perspective) {
        const float tanHalf = std::max(camera.tanHalfFov, 1.0e-4f);
        projection[0] = 1.0f / (tanHalf * aspect);
        projection[5] = -1.0f / tanHalf;
        projection[10] = farPlane / (farPlane - nearPlane);
        projection[11] = -(farPlane * nearPlane) / (farPlane - nearPlane);
        projection[14] = 1.0f;
    } else {
        const float ortho = std::max(camera.orthoSize, 1.0e-4f);
        projection[0] = 1.0f / (ortho * aspect);
        projection[5] = -1.0f / ortho;
        projection[10] = 1.0f / (farPlane - nearPlane);
        projection[11] = -nearPlane / (farPlane - nearPlane);
        projection[15] = 1.0f;
    }
    float rowMajor[16]{};
    MulRowMajor(projection, view, rowMajor);
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            columnMajor[col * 4 + row] = rowMajor[row * 4 + col];
        }
    }
}

void StoreColumnMajor(const float rowMajor[16], float columnMajor[16]) {
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            columnMajor[col * 4 + row] = rowMajor[row * 4 + col];
        }
    }
}

// Builds an orthonormal camera basis around a light's emission axis. Scene
// geometry is Z-up, so +Z is the natural up reference except for near-vertical
// lights.
void BuildLightBasis(const Vec3& forward, Vec3& right, Vec3& up) {
    Vec3 reference = std::fabs(forward.z) < 0.999f ? Vec3{0.0f, 0.0f, 1.0f}
                                                    : Vec3{0.0f, 1.0f, 0.0f};
    right = Normalize3(Cross3(forward, reference));
    if (Dot3(right, right) < 0.5f) {
        right = Normalize3(Cross3(forward, Vec3{1.0f, 0.0f, 0.0f}));
    }
    up = Normalize3(Cross3(right, forward));
    if (Dot3(up, up) < 0.5f) {
        up = {0.0f, 0.0f, 1.0f};
    }
}

// `projectionRowMajor` is built with the same flipped-Y convention as
// BuildViewProjection: y_ndc = -y_view / size. The light view is then combined
// and transposed to the column-major layout consumed by GLSL.
void BuildShadowViewProjection(const Vec3& eye, const Vec3& right, const Vec3& up,
                               const Vec3& forward, const float projectionRowMajor[16],
                               float outColumnMajor[16]) {
    const float view[16] = {
        right.x, right.y, right.z, -Dot3(right, eye),
        up.x, up.y, up.z, -Dot3(up, eye),
        forward.x, forward.y, forward.z, -Dot3(forward, eye),
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    float rowMajor[16]{};
    MulRowMajor(projectionRowMajor, view, rowMajor);
    StoreColumnMajor(rowMajor, outColumnMajor);
}

Vec3 NormalizeOr(const Vec3& value, const Vec3& fallback) {
    const Vec3 normalized = Normalize3(value);
    return Dot3(normalized, normalized) > 0.5f ? normalized : fallback;
}

std::vector<int> BuildFaceRendererOwners(const SceneObject& object) {
    if (!object.mesh.has_value() || object.meshRenderers.empty()) {
        return {};
    }
    const size_t polygonCount = object.mesh->polygons.size();
    std::vector<int> owners(polygonCount, 0);
    std::vector<bool> claimed(polygonCount, false);
    for (size_t renderer = 0; renderer < object.meshRenderers.size(); ++renderer) {
        for (uint32_t face : object.meshRenderers[renderer].faces) {
            if (face < polygonCount && !claimed[face]) {
                claimed[face] = true;
                owners[face] = static_cast<int>(renderer);
            }
        }
    }
    return owners;
}

Vec3 PolygonWorldNormal(const SceneMesh& mesh, const std::vector<uint32_t>& polygon,
                        const Mat4& world, float determinantSign) {
    Vec3 normal{};
    const size_t count = polygon.size();
    for (size_t i = 0; i < count; ++i) {
        const uint32_t cornerA = polygon[i];
        const uint32_t cornerB = polygon[(i + 1) % count];
        if (cornerA >= mesh.vertices.size() || cornerB >= mesh.vertices.size()) {
            return {};
        }
        const Vec3 a = WorldPoint(world, mesh.vertices[cornerA]);
        const Vec3 b = WorldPoint(world, mesh.vertices[cornerB]);
        normal.x += (a.y - b.y) * (a.z + b.z);
        normal.y += (a.z - b.z) * (a.x + b.x);
        normal.z += (a.x - b.x) * (a.y + b.y);
    }
    return Normalize3(Scale3(normal, determinantSign));
}

} // namespace
