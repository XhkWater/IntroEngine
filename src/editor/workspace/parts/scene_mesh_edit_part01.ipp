namespace {

constexpr int kMeshFaceRegular = 0;
constexpr int kMeshFaceBold = 1;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

// Blender's Edit Mode uses warm orange for selected mesh elements. The
// viewport has a fixed dark background, so these colours deliberately do not
// follow the light / dark application theme.
const Color kMeshSelectOrange{0xFF, 0x99, 0x2E, 255};
const Color kMeshHoverOrange{0xFF, 0xC4, 0x78, 255};
const Color kMeshWireColor{0x12, 0x14, 0x19, 242};
const Color kMeshVertexRim{0xEC, 0xEF, 0xF4, 225};
const Color kMeshBarGlass{0x1B, 0x1C, 0x21, 244};
const Color kMeshBarGlassBorder{0x49, 0x4C, 0x56, 228};
const Color kMeshSegmentHover{0x30, 0x33, 0x3B, 240};
// 材质设置 mode uses a cool blue accent so it is never confused with the warm
// orange geometry-edit selection or with the material colours themselves.
const Color kMaterialAccent{0x4D, 0x9F, 0xFF, 255};
const Color kMaterialAccentBright{0x8C, 0xC4, 0xFF, 255};
const Color kMaterialWire{0xE6, 0xEB, 0xF3, 86};
// Boundaries between the repeated copies of the original texture tile.
const Color kUvTileEdgeColor{0xE8, 0xEE, 0xF8, 205};
const Color kUvTileEdgeShadow{0x06, 0x08, 0x0D, 140};
// The UV editor's texture is an infinite plane: every integer UV cell repeats
// the active texture through wrap sampling. Cell colours follow the current
// zoom / pan so the whole canvas stays covered, and the density increases
// while zooming in so the original texture remains legible.
//
// Material Mode used to emit up to 256x256 = 65,536 SolidRects on every frame
// for this mosaic (about 393k vertices and several MB of UI upload per frame),
// which made Material Mode much slower than Object Mode even when nothing was
// moving. The sampled mosaic is now kept as one RGBA8 CPU bitmap and submitted
// as a single textured quad. The sampled pixels are cached for the current
// texture / canvas / zoom / pan, so static frames only re-upload one 256 KB
// bitmap and re-sample nothing.
void AddUvEditorMosaic(DrawList& drawList, const SceneTexturePtr& texturePtr, const Rect& canvas,
                       const UvEditorView& view) {
    if (!texturePtr || !texturePtr->Valid() || canvas.w <= 1.0f || canvas.h <= 1.0f) {
        return;
    }
    const SceneTexture& texture = *texturePtr;
    struct UvMosaicCache {
        // Holding the shared_ptr keeps the cached texture alive, so a newly
        // created texture can never reuse the same address and alias the cache.
        SceneTexturePtr texture;
        float canvasX = 0.0f;
        float canvasY = 0.0f;
        float canvasW = -1.0f;
        float canvasH = -1.0f;
        float zoom = 0.0f;
        Vec2 center{};
        int columns = 0;
        int rows = 0;
        std::vector<Color> pixels;
    };
    static thread_local UvMosaicCache cache;
    const bool cacheHit = cache.texture == texturePtr && cache.columns > 0 &&
                          cache.canvasX == canvas.x && cache.canvasY == canvas.y &&
                          cache.canvasW == canvas.w && cache.canvasH == canvas.h &&
                          cache.zoom == view.zoom && cache.center.x == view.center.x &&
                          cache.center.y == view.center.y;
    if (!cacheHit) {
        const float detail = std::clamp(view.zoom, 1.0f, 2.0f);
        const int columns = std::clamp(
            static_cast<int>(std::lround(std::max(canvas.w, canvas.h) * detail / 2.5f)), 128,
            256);
        const int rows = std::clamp(
            static_cast<int>(std::lround(canvas.h / std::max(1.0f, canvas.w) * columns)), 128,
            256);
        std::vector<Color> pixels(static_cast<size_t>(columns) * static_cast<size_t>(rows));
        const float cellW = canvas.w / static_cast<float>(columns);
        const float cellH = canvas.h / static_cast<float>(rows);
        const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
        const Vec2 centre = canvas.center();
        for (int row = 0; row < rows; ++row) {
            const float screenY = canvas.y + (static_cast<float>(row) + 0.5f) * cellH;
            const float v = view.center.y + (centre.y - screenY) / pixelsPerUnit;
            Color* outRow = pixels.data() + static_cast<size_t>(row) * columns;
            for (int column = 0; column < columns; ++column) {
                const float screenX = canvas.x + (static_cast<float>(column) + 0.5f) * cellW;
                const float u = view.center.x + (screenX - centre.x) / pixelsPerUnit;
                const Vec3 sample = SampleSceneTexture(texture, u, v, true);
                outRow[column] = {
                    static_cast<uint8_t>(
                        std::lround(std::clamp(sample.x, 0.0f, 1.0f) * 255.0f)),
                    static_cast<uint8_t>(
                        std::lround(std::clamp(sample.y, 0.0f, 1.0f) * 255.0f)),
                    static_cast<uint8_t>(
                        std::lround(std::clamp(sample.z, 0.0f, 1.0f) * 255.0f)),
                    255};
            }
        }
        cache.texture = texturePtr;
        cache.canvasX = canvas.x;
        cache.canvasY = canvas.y;
        cache.canvasW = canvas.w;
        cache.canvasH = canvas.h;
        cache.zoom = view.zoom;
        cache.center = view.center;
        cache.columns = columns;
        cache.rows = rows;
        cache.pixels = std::move(pixels);
    }
    drawList.AddImage(canvas, static_cast<uint32_t>(cache.columns),
                      static_cast<uint32_t>(cache.rows), cache.pixels.data());
}

constexpr float kUvEditorZoomFactor = 1.2f;
constexpr float kUvEditorMaxCenter = 100000.0f;

void ClampUvEditorCenter(UvEditorView& view) {
    view.center.x = std::clamp(view.center.x, -kUvEditorMaxCenter, kUvEditorMaxCenter);
    view.center.y = std::clamp(view.center.y, -kUvEditorMaxCenter, kUvEditorMaxCenter);
}

// Wheel zoom keeps the UV coordinate under the pointer anchored on screen.
void ZoomUvEditorView(UvEditorView& view, const Rect& canvas, float x, float y, float steps) {
    if (canvas.w <= 1.0f || canvas.h <= 1.0f || !std::isfinite(steps)) {
        return;
    }
    const float clampedSteps = std::clamp(steps, -10.0f, 10.0f);
    const float nextZoom = std::clamp(
        view.zoom * std::pow(kUvEditorZoomFactor, clampedSteps), kUvEditorMinZoom,
        kUvEditorMaxZoom);
    if (!std::isfinite(nextZoom) || std::fabs(nextZoom - view.zoom) < 1.0e-7f) {
        return;
    }
    const Vec2 anchor = UvCanvasToEditor(canvas, view, x, y);
    view.zoom = nextZoom;
    const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
    const Vec2 centre = canvas.center();
    view.center.x = anchor.x - (x - centre.x) / pixelsPerUnit;
    view.center.y = anchor.y + (y - centre.y) / pixelsPerUnit;
    ClampUvEditorCenter(view);
}

// Left-drag pan: the UV content follows the pointer one-to-one on screen.
void PanUvEditorView(UvEditorView& view, const Rect& canvas, const Vec2& startCenter, float dx,
                     float dy) {
    if (canvas.w <= 1.0f || canvas.h <= 1.0f) {
        return;
    }
    const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, view);
    view.center.x = startCenter.x - dx / pixelsPerUnit;
    view.center.y = startCenter.y + dy / pixelsPerUnit;
    ClampUvEditorCenter(view);
}

void AddMaterialThumbnail(DrawList& drawList, const SceneTexture& texture, const Rect& rect,
                          int cells, uint8_t alpha = 255) {
    if (!texture.Valid() || rect.w <= 1.0f || rect.h <= 1.0f || cells <= 0) {
        return;
    }
    std::vector<SolidRect> pixels;
    pixels.reserve(static_cast<size_t>(cells) * static_cast<size_t>(cells));
    const float cellW = rect.w / static_cast<float>(cells);
    const float cellH = rect.h / static_cast<float>(cells);
    for (int row = 0; row < cells; ++row) {
        const float v = 1.0f - (static_cast<float>(row) + 0.5f) / static_cast<float>(cells);
        for (int column = 0; column < cells; ++column) {
            const float u = (static_cast<float>(column) + 0.5f) / static_cast<float>(cells);
            const Vec3 sample = SampleSceneTexture(texture, u, v, false);
            SolidRect pixel;
            pixel.rect = {rect.x + static_cast<float>(column) * cellW,
                          rect.y + static_cast<float>(row) * cellH, cellW + 0.25f,
                          cellH + 0.25f};
            pixel.color = {
                static_cast<uint8_t>(std::lround(std::clamp(sample.x, 0.0f, 1.0f) * 255.0f)),
                static_cast<uint8_t>(std::lround(std::clamp(sample.y, 0.0f, 1.0f) * 255.0f)),
                static_cast<uint8_t>(std::lround(std::clamp(sample.z, 0.0f, 1.0f) * 255.0f)),
                alpha};
            pixels.push_back(pixel);
        }
    }
    drawList.AddSolidRects(pixels.data(), pixels.size());
}

// Persistent workers for pixel-parallel software rendering (solid rasterising,
// shadow rays and surface emission). Reusing the threads avoids paying OS
// thread-creation cost on every viewport frame.
class SceneWorkerPool {
public:
    SceneWorkerPool() {
        const unsigned hardware = std::thread::hardware_concurrency();
        const int totalThreads =
            hardware > 1u ? std::min(18, static_cast<int>(hardware)) : 1;
        for (int i = 1; i < totalThreads; ++i) {
            workers_.emplace_back([this]() { WorkerLoop(); });
        }
    }

    ~SceneWorkerPool() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            ++generation_;
        }
        wake_.notify_all();
        for (std::thread& worker : workers_) {
            worker.join();
        }
    }

    SceneWorkerPool(const SceneWorkerPool&) = delete;
    SceneWorkerPool& operator=(const SceneWorkerPool&) = delete;

    void Run(const std::function<void()>& task) {
        if (workers_.empty()) {
            task();
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            task_ = &task;
            pendingWorkers_ = workers_.size();
            ++generation_;
        }
        wake_.notify_all();
        task();
        std::unique_lock<std::mutex> lock(mutex_);
        finished_.wait(lock, [this]() { return pendingWorkers_ == 0; });
        task_ = nullptr;
    }

private:
    void WorkerLoop() {
        uint64_t seenGeneration = 0;
        for (;;) {
            const std::function<void()>* task = nullptr;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [&]() {
                    return stopping_ || generation_ != seenGeneration;
                });
                if (stopping_) {
                    return;
                }
                seenGeneration = generation_;
                task = task_;
            }
            if (task != nullptr) {
                (*task)();
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (--pendingWorkers_ == 0) {
                    finished_.notify_one();
                }
            }
        }
    }

    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable finished_;
    const std::function<void()>* task_ = nullptr;
    size_t pendingWorkers_ = 0;
    uint64_t generation_ = 0;
    bool stopping_ = false;
};

SceneWorkerPool& GlobalSceneWorkerPool() {
    static SceneWorkerPool pool;
    return pool;
}

// Chooses between the hand-optimised CPU ray caster and the Vulkan compute
// path at runtime. The CPU path wins on small scenes because it avoids a
// queue round trip; dense shadow-heavy scenes are sent to the GPU after two
// consecutive slow CPU frames. If a GPU trial turns out slower, or a periodic
// CPU probe is faster, the scheduler backs off for progressively longer
// periods so it can never oscillate or repeatedly pay for a losing dispatch.
struct ShadowGpuScheduler {
    bool configured = false;
    bool alwaysGpu = false;
    bool preferGpu = false;
    int heavyCpuFrames = 0;
    int slowGpuFrames = 0;
    int gpuFramesSinceProbe = 0;
    int rejectedTrials = 0;
    double lastCpuRawMs = 0.0;
    double lastGpuRawMs = 0.0;
    std::chrono::steady_clock::time_point cooldownUntil{};
};

ShadowGpuScheduler& SceneShadowGpuScheduler() {
    static thread_local ShadowGpuScheduler scheduler;
    return scheduler;
}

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
struct MeshShadeLight {
    SceneLight light;
    Vec3 position{};
    Vec3 forward{0.0f, 0.0f, -1.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
};

Vec3 MeshUnitOr(const Vec3& value, const Vec3& fallback) {
    const Vec3 unit = MeshNormalize(value);
    return MeshDot(unit, unit) > 0.5f ? unit : fallback;
}

std::vector<MeshShadeLight> CollectMeshShadeLights(const SceneDocument& doc) {
    std::vector<MeshShadeLight> lights;
    for (const SceneObject& object : doc.Objects()) {
        if (!object.light.has_value()) {
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        MeshShadeLight item;
        item.light = *object.light;
        item.position = {world.m[0][3], world.m[1][3], world.m[2][3]};
        item.right = MeshUnitOr({world.m[0][0], world.m[1][0], world.m[2][0]},
                                {1.0f, 0.0f, 0.0f});
        item.up = MeshUnitOr({world.m[0][1], world.m[1][1], world.m[2][1]},
                             {0.0f, 1.0f, 0.0f});
        // Like Unity lights, emission runs along the Transform's local -Z.
        item.forward = MeshUnitOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]},
                                  {0.0f, 0.0f, -1.0f});
        lights.push_back(item);
    }
    return lights;
}

bool MeshIsClosedManifold(const SceneMesh& mesh) {
    std::map<std::pair<uint32_t, uint32_t>, int> edgeUse;
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        if (polygon.size() < 3) {
            return false;
        }
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            const uint32_t a = polygon[corner];
            const uint32_t b = polygon[(corner + 1) % polygon.size()];
            if (a == b || a >= mesh.vertices.size() || b >= mesh.vertices.size()) {
                return false;
            }
            ++edgeUse[{std::min(a, b), std::max(a, b)}];
        }
    }
    if (edgeUse.empty()) {
        return false;
    }
    for (const auto& entry : edgeUse) {
        if (entry.second != 2) {
            return false;
        }
    }
    return true;
}

// A closed convex solid never shows its back-facing polygons from outside.
// Detecting that case lets the software rasterizer skip hidden back faces,
// which matters for large cube receivers. Open, concave or non-manifold
// meshes keep the full two-sided rasterisation path.
bool MeshIsConvexClosed(const SceneMesh& mesh) {
    if (mesh.vertices.size() < 4 || mesh.vertices.size() > 256 || mesh.polygons.size() < 4 ||
        !MeshIsClosedManifold(mesh)) {
        return false;
    }
    for (const std::vector<uint32_t>& polygon : mesh.polygons) {
        Vec3 rawNormal{};
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            const Vec3& a = mesh.vertices[polygon[corner]];
            const Vec3& b = mesh.vertices[polygon[(corner + 1) % polygon.size()]];
            rawNormal.x += (a.y - b.y) * (a.z + b.z);
            rawNormal.y += (a.z - b.z) * (a.x + b.x);
            rawNormal.z += (a.x - b.x) * (a.y + b.y);
        }
        const Vec3 normal = MeshNormalize(rawNormal);
        if (MeshDot(normal, normal) < 0.5f) {
            return false;
        }
        const Vec3& origin = mesh.vertices[polygon.front()];
        bool negative = false;
        for (const Vec3& vertex : mesh.vertices) {
            const float side = MeshDot(normal, MeshSub(vertex, origin));
            if (side > 1.0e-4f) {
                // Allow only outward-wound faces; an inside-out mesh keeps
                // the safe two-sided path instead of being culled incorrectly.
                return false;
            } else if (side < -1.0e-4f) {
                negative = true;
            }
        }
        if (!negative) {
            return false;
        }
    }
    return true;
}

// Unity-style finite range falloff: inverse-square-like near the light with a
// smooth window that reaches zero exactly at Range.
float MeshRangeAttenuation(float distanceSq, float range) {
    if (!(range > 0.0f) || !(distanceSq >= 0.0f)) {
        return 0.0f;
    }
    const float ratio = distanceSq / (range * range);
    if (ratio >= 1.0f) {
        return 0.0f;
    }
    const float window = 1.0f - ratio * ratio;
    return (window * window) / (1.0f + 25.0f * ratio);
}

struct MeshLightAccum {
    Vec3 diffuse{};
    Vec3 specular{};
};

void MeshAccumulateLight(const SceneLight& light, const Vec3& toLight, float attenuation,
                         const Vec3& normal, const Vec3& viewDirection, float shininess,
                         MeshLightAccum& accum) {
    if (attenuation <= 0.0f || !(light.intensity > 0.0f)) {
        return;
    }
    const float nDotL = MeshDot(normal, toLight);
    if (nDotL <= 0.0f) {
        return;
    }
    const Vec3 diffuse = MeshScale(light.color, light.intensity * attenuation * nDotL);
    accum.diffuse = MeshAdd(accum.diffuse, diffuse);
    const Vec3 halfVector = MeshNormalize(MeshAdd(toLight, viewDirection));
    const float nDotH = std::max(0.0f, MeshDot(normal, halfVector));
    if (nDotH > 0.0f) {
        const float specular = light.intensity * attenuation * std::pow(nDotH, shininess);
        accum.specular = MeshAdd(accum.specular, MeshScale(light.color, specular));
    }
}

void MeshAccumulateShadeLight(const MeshShadeLight& item, const Vec3& worldPosition,
                              const Vec3& normal, const Vec3& viewDirection, float shininess,
                              MeshLightAccum& accum) {
    const SceneLight& light = item.light;
    if (!(light.intensity > 0.0f)) {
        return;
    }
    switch (light.type) {
    case SceneLightType::Directional: {
        // The rays travel along local -Z, so the direction towards the light
        // is the reverse of the emission axis.
        const Vec3 toLight = MeshScale(item.forward, -1.0f);
        MeshAccumulateLight(light, toLight, 1.0f, normal, viewDirection, shininess, accum);
        break;
    }
    case SceneLightType::Point:
    case SceneLightType::Spot: {
        const Vec3 offset = MeshSub(item.position, worldPosition);
        const float distanceSq = MeshDot(offset, offset);
        float attenuation = MeshRangeAttenuation(distanceSq, light.range);
        if (attenuation <= 0.0f) {
            break;
        }
        const Vec3 toLight = MeshNormalize(offset);
        if (MeshDot(toLight, toLight) < 0.5f) {
            break;
        }
        if (light.type == SceneLightType::Spot) {
            // Angle between the spot's emission axis and the ray from the
            // light to the surface. Full brightness inside the inner cone,
            // smoothly fading to zero at the outer cone.
            const float cosTheta = std::clamp(
                MeshDot(MeshScale(toLight, -1.0f), item.forward), -1.0f, 1.0f);
            const float outerHalf =
                std::clamp(light.spotAngle, 1.0f, 179.0f) * 0.5f * kPi / 180.0f;
            const float innerHalf =
                std::clamp(light.innerSpotAngle, 0.0f, light.spotAngle) * 0.5f * kPi / 180.0f;
            const float cosOuter = std::cos(outerHalf);
            const float cosInner = std::cos(innerHalf);
            float cone = 0.0f;
            if (cosInner > cosOuter + 1.0e-6f) {
                const float t = std::clamp((cosTheta - cosOuter) / (cosInner - cosOuter),
                                           0.0f, 1.0f);
                cone = t * t * (3.0f - 2.0f * t);
            } else {
                cone = cosTheta >= cosOuter ? 1.0f : 0.0f;
            }
            attenuation *= cone;
        }
        MeshAccumulateLight(light, toLight, attenuation, normal, viewDirection, shininess, accum);
        break;
    }
    case SceneLightType::Area: {
        // Approximate the finite emitter with quadrature points on its
        // rectangle or disc. The surface only receives light from the local
        // -Z side of the area light, just like the drawn emitter outline.
        struct AreaSample {
            Vec3 offset{};
            float weight = 0.0f;
        };
        std::array<AreaSample, 9> samples{};
        int sampleCount = 0;
        float totalWeight = 0.0f;
        const float halfWidth = std::max(0.0f, light.areaWidth) * 0.5f;
        const float halfHeight = std::max(0.0f, light.areaHeight) * 0.5f;
        if (light.areaShape == SceneAreaLightShape::Rectangle) {
            static constexpr float kNodes[3] = {-0.7745966692f, 0.0f, 0.7745966692f};
            static constexpr float kWeights[3] = {0.5555555556f, 0.8888888889f,
                                                   0.5555555556f};
            for (int iy = 0; iy < 3; ++iy) {
                for (int ix = 0; ix < 3; ++ix) {
                    const Vec3 offset = MeshAdd(MeshScale(item.right, halfWidth * kNodes[ix]),
                                                MeshScale(item.up, halfHeight * kNodes[iy]));
                    const float weight = kWeights[ix] * kWeights[iy];
                    samples[sampleCount++] = {offset, weight};
                    totalWeight += weight;
                }
            }
        } else {
            const float radius = std::max(0.0f, light.areaRadius);
            samples[sampleCount++] = {{}, 0.225f};
            constexpr float kRadii[2] = {0.4597008434f, 0.8185567014f};
            constexpr float kWeights[2] = {0.1259391805f, 0.1323941528f};
            for (int ring = 0; ring < 2; ++ring) {
                for (int i = 0; i < 3; ++i) {
                    const float angle = 2.0f * kPi * static_cast<float>(i) / 3.0f;
                    const Vec3 offset =
                        MeshAdd(MeshScale(item.right, radius * kRadii[ring] * std::cos(angle)),
                                MeshScale(item.up, radius * kRadii[ring] * std::sin(angle)));
                    samples[sampleCount++] = {offset, kWeights[ring]};
                }
            }
            for (int i = 0; i < sampleCount; ++i) {
                totalWeight += samples[static_cast<size_t>(i)].weight;
            }
        }
        if (!(totalWeight > 0.0f)) {
            break;
        }
        for (int i = 0; i < sampleCount; ++i) {
            const AreaSample& sample = samples[static_cast<size_t>(i)];
            const Vec3 samplePosition =
                MeshAdd(item.position,
                        MeshAdd(MeshScale(item.right, sample.offset.x),
                                MeshScale(item.up, sample.offset.y)));
            const Vec3 offset = MeshSub(samplePosition, worldPosition);
            const float distanceSq = MeshDot(offset, offset);
            // Area lights have no Range field in the Light Inspector: their
            // falloff comes from the emitting surface, not a hidden cutoff.
            const float attenuation =
                (1.0f / (1.0f + distanceSq)) * sample.weight / totalWeight;
            if (attenuation <= 0.0f) {
                continue;
            }
            const Vec3 toLight = MeshNormalize(offset);
            if (MeshDot(toLight, toLight) < 0.5f) {
                continue;
            }
            // One-sided emitter: the surface must be in front of the area.
            if (MeshDot(item.forward, MeshScale(toLight, -1.0f)) <= 0.0f) {
                continue;
            }
            MeshAccumulateLight(light, toLight, attenuation, normal, viewDirection, shininess,
                                accum);
        }
        break;
    }
    }
}

Color MeshShadeFallback(const Vec3& normal, const Vec3& viewDirection, const Vec3& base,
                        float metallicValue, float smoothnessValue) {
    // Without any scene lights the viewport keeps its neutral studio key light
    // so existing shape-only scenes stay readable.
    const Vec3 lightDirection = MeshNormalize({-0.35f, -0.55f, 0.78f});
    const float diffuse = std::max(0.0f, MeshDot(normal, lightDirection));
    const float metallic = std::clamp(metallicValue, 0.0f, 1.0f);
    const float smoothness = std::clamp(smoothnessValue, 0.0f, 1.0f);
    const float ambient = 0.36f + 0.05f * std::max(0.0f, normal.z);
    const float diffuseAmount = 0.66f * diffuse * (1.0f - 0.24f * metallic);
    const Vec3 halfVector = MeshNormalize(MeshAdd(lightDirection, viewDirection));
    const float ndh = std::max(0.0f, MeshDot(normal, halfVector));
    const float shininess = 4.0f + smoothness * smoothness * 150.0f;
    const float specular = std::pow(ndh, shininess) * (0.10f + 0.62f * smoothness) *
                           (0.40f + 0.60f * metallic);
    const float rim = std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                      (0.045f + 0.075f * smoothness);
    Color out;
    out.r = MeshChannel(base.x * (ambient + diffuseAmount + rim) +
                        specular * (base.x * metallic + (1.0f - metallic)));
    out.g = MeshChannel(base.y * (ambient + diffuseAmount + rim) +
                        specular * (base.y * metallic + (1.0f - metallic)));
    out.b = MeshChannel(base.z * (ambient + diffuseAmount + rim) +
                        specular * (base.z * metallic + (1.0f - metallic)));
    out.a = 255;
    return out;
}

// ---------------------------------------------------------------------------
// Projected shadows (software ray casting)
//
// Every visible surface sample traces one ray (hard shadows) or a small cone
// of rays (soft shadows) towards each light. Any enabled Mesh Renderer whose
// 投射阴影 flag is on contributes world-space triangles as occluders. The
// receiver's 接收阴影 flag, per-light Shadow Type / Strength / Bias /
// Normal Bias / Near Plane are all honoured.
// ---------------------------------------------------------------------------

constexpr int kSoftShadowRayCount = 16;
constexpr float kSoftShadowAngularRadius = 0.06f;
// Soft shadows are traced on a 2x2 pixel coarse grid; the coarse field is
// filtered before being reconstructed at full resolution. A fine visibility
// quantisation keeps the shaded result run-length friendly for the flat-colour
// draw list instead of turning every penumbra pixel into a quad.
constexpr float kShadowVisibilityLevels = 64.0f;

struct MeshShadowDiscSample {
    float x = 0.0f;
    float y = 0.0f;
};

// The emitter pattern is rotated per pixel. A shared pattern turns the
// discrete blocked-ray counts into concentric iso-contours (visible rings in
// wide penumbras); rotating it converts that structured banding into
// low-amplitude noise that the spatial filter below can average away.
// A small table of pre-rotated patterns keeps sin/cos out of the inner pixel
// loop, where the rotation is only needed to decorrelate neighbours.
constexpr int kShadowRotationCount = 128;
using MeshShadowSampleSet = std::array<MeshShadowDiscSample, kSoftShadowRayCount>;

const std::array<MeshShadowSampleSet, kShadowRotationCount>& MeshSoftShadowSampleSets() {
    static const std::array<MeshShadowSampleSet, kShadowRotationCount> sets = [] {
        MeshShadowSampleSet base{};
        for (int i = 0; i < kSoftShadowRayCount; ++i) {
            const float radius = std::sqrt((static_cast<float>(i) + 0.5f) /
                                           static_cast<float>(kSoftShadowRayCount));
            const float angle = static_cast<float>(i) * 2.39996323f;
            base[static_cast<size_t>(i)] = {std::cos(angle) * radius,
                                            std::sin(angle) * radius};
        }
        std::array<MeshShadowSampleSet, kShadowRotationCount> result{};
        for (int rotation = 0; rotation < kShadowRotationCount; ++rotation) {
            const float angle = static_cast<float>(rotation) *
                                (6.28318530718f / static_cast<float>(kShadowRotationCount));
            const float cosRotation = std::cos(angle);
            const float sinRotation = std::sin(angle);
            for (int i = 0; i < kSoftShadowRayCount; ++i) {
                const MeshShadowDiscSample& sample = base[static_cast<size_t>(i)];
                result[static_cast<size_t>(rotation)][static_cast<size_t>(i)] = {
                    sample.x * cosRotation - sample.y * sinRotation,
                    sample.x * sinRotation + sample.y * cosRotation};
            }
        }
        return result;
    }();
    return sets;
}

uint32_t MeshShadowSampleRotation(int x, int y, size_t lightIndex) {
    uint32_t hash = static_cast<uint32_t>(x) * 0x9E3779B1u ^
                    static_cast<uint32_t>(y) * 0x85EBCA77u ^
                    (static_cast<uint32_t>(lightIndex) + 1u) * 0xC2B2AE3Du;
    hash ^= hash >> 15;
    hash *= 0x2C1B3C6Du;
    hash ^= hash >> 12;
    hash *= 0x297A2D39u;
    hash ^= hash >> 15;
    return hash >> 25;
}

struct MeshShadowTriangle {
    Vec3 a{};
    Vec3 b{};
    Vec3 c{};
    // Cached edge vectors (b - a, c - a) for the ray/triangle test.
    Vec3 edge1{};
    Vec3 edge2{};
    Vec3 boundsMin{};
    Vec3 boundsMax{};
    int polygonIndex = -1;
};

struct MeshShadowPolygon {
    int firstVertex = 0;
    int vertexCount = 0;
    int firstTriangle = 0;
    int triangleCount = 0;
};

struct MeshShadowBvhNode {
    Vec3 boundsMin{};
    Vec3 boundsMax{};
    int left = -1;
    int right = -1;
    int first = 0;
    int count = 0;
};

// One shadow-casting mesh object with its world-space AABB. Rays reject whole
// objects with a cheap slab test before touching any triangle; this keeps the
// per-pixel shadow pass fast now that large receivers can cover most of the
// viewport.
struct MeshShadowObject {
    Vec3 boundsMin{std::numeric_limits<float>::infinity(),
                   std::numeric_limits<float>::infinity(),
                   std::numeric_limits<float>::infinity()};
    Vec3 boundsMax{-std::numeric_limits<float>::infinity(),
                   -std::numeric_limits<float>::infinity(),
                   -std::numeric_limits<float>::infinity()};
    std::vector<MeshShadowTriangle> triangles;
    // A closed cuboid whose world-space corners are its axis-aligned bounds
    // can be tested with the slab intersection alone; hitting the box is
    // hitting the mesh, so the triangle loop is skipped for every shadow ray.
    bool solidBounds = false;
    // BVH over the caster's triangles. Large extruded meshes can contain a
    // hundred or more triangles, and a shadow ray only needs the first hit.
    std::vector<MeshShadowBvhNode> bvhNodes;
    // Triangle indices in BVH leaf order. Keeping the triangle array itself
    // in source-polygon order lets a blocker reuse its whole convex polygon
    // (a quad is split into two triangles for the ray test).
    std::vector<int> bvhOrder;
    std::vector<MeshShadowPolygon> polygons;
    std::vector<Vec3> polygonVertices;
};

void MeshShadowObjectAddPoint(MeshShadowObject& object, const Vec3& point) {
    object.boundsMin.x = std::min(object.boundsMin.x, point.x);
    object.boundsMin.y = std::min(object.boundsMin.y, point.y);
    object.boundsMin.z = std::min(object.boundsMin.z, point.z);
    object.boundsMax.x = std::max(object.boundsMax.x, point.x);
    object.boundsMax.y = std::max(object.boundsMax.y, point.y);
    object.boundsMax.z = std::max(object.boundsMax.z, point.z);
}

int BuildMeshShadowBvh(MeshShadowObject& object, int first, int count) {
    const int nodeIndex = static_cast<int>(object.bvhNodes.size());
    object.bvhNodes.emplace_back();
    MeshShadowBvhNode& node = object.bvhNodes.back();
    node.boundsMin = {std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::infinity()};
    node.boundsMax = {-std::numeric_limits<float>::infinity(),
                      -std::numeric_limits<float>::infinity(),
                      -std::numeric_limits<float>::infinity()};
    Vec3 centroidMin = node.boundsMin;
    Vec3 centroidMax = node.boundsMax;
    for (int i = first; i < first + count; ++i) {
        const MeshShadowTriangle& triangle =
            object.triangles[static_cast<size_t>(object.bvhOrder[static_cast<size_t>(i)])];
        const Vec3 points[3] = {triangle.a, triangle.b, triangle.c};
        for (const Vec3& point : points) {
            node.boundsMin.x = std::min(node.boundsMin.x, point.x);
            node.boundsMin.y = std::min(node.boundsMin.y, point.y);
            node.boundsMin.z = std::min(node.boundsMin.z, point.z);
            node.boundsMax.x = std::max(node.boundsMax.x, point.x);
            node.boundsMax.y = std::max(node.boundsMax.y, point.y);
            node.boundsMax.z = std::max(node.boundsMax.z, point.z);
        }
        const Vec3 centroid{
            (triangle.a.x + triangle.b.x + triangle.c.x) * (1.0f / 3.0f),
            (triangle.a.y + triangle.b.y + triangle.c.y) * (1.0f / 3.0f),
            (triangle.a.z + triangle.b.z + triangle.c.z) * (1.0f / 3.0f)};
        centroidMin.x = std::min(centroidMin.x, centroid.x);
        centroidMin.y = std::min(centroidMin.y, centroid.y);
        centroidMin.z = std::min(centroidMin.z, centroid.z);
        centroidMax.x = std::max(centroidMax.x, centroid.x);
        centroidMax.y = std::max(centroidMax.y, centroid.y);
        centroidMax.z = std::max(centroidMax.z, centroid.z);
    }
    constexpr int kLeafTriangleCount = 4;
    if (count <= kLeafTriangleCount) {
        node.first = first;
        node.count = count;
        return nodeIndex;
    }
    const Vec3 centroidExtent = MeshSub(centroidMax, centroidMin);
    int axis = 0;
    if (centroidExtent.y > centroidExtent.x) {
        axis = 1;
    }
    if ((axis == 0 ? centroidExtent.x : centroidExtent.y) < centroidExtent.z) {
        axis = 2;
    }
    const int middle = first + count / 2;
    const auto centroidCoordinate = [axis, &object](int triangleIndex) {
        const MeshShadowTriangle& triangle =
            object.triangles[static_cast<size_t>(triangleIndex)];
        return axis == 0 ? triangle.a.x + triangle.b.x + triangle.c.x
                         : (axis == 1 ? triangle.a.y + triangle.b.y + triangle.c.y
                                      : triangle.a.z + triangle.b.z + triangle.c.z);
    };
    std::nth_element(
        object.bvhOrder.begin() + first, object.bvhOrder.begin() + middle,
        object.bvhOrder.begin() + first + count,
        [&centroidCoordinate](int a, int b) {
            return centroidCoordinate(a) < centroidCoordinate(b);
        });
    const int left = BuildMeshShadowBvh(object, first, middle - first);
    const int right = BuildMeshShadowBvh(object, middle, first + count - middle);
    // Recursive calls may reallocate bvhNodes, so index it again here.
    object.bvhNodes[static_cast<size_t>(nodeIndex)].left = left;
    object.bvhNodes[static_cast<size_t>(nodeIndex)].right = right;
    return nodeIndex;
}

bool MeshRayIntersectsBounds(const Vec3& origin, const Vec3& direction, const Vec3& boundsMin,
                             const Vec3& boundsMax, float maxDistance, float tMin,
                             float* firstHitDistance = nullptr) {
    float nearDistance = 0.0f;
    float farDistance = maxDistance;
    const float originValues[3] = {origin.x, origin.y, origin.z};
    const float directionValues[3] = {direction.x, direction.y, direction.z};
    const float minValues[3] = {boundsMin.x, boundsMin.y, boundsMin.z};
    const float maxValues[3] = {boundsMax.x, boundsMax.y, boundsMax.z};
    for (int axis = 0; axis < 3; ++axis) {
        const float dir = directionValues[axis];
        const float start = originValues[axis];
        if (std::fabs(dir) < 1.0e-9f) {
            if (start < minValues[axis] || start > maxValues[axis]) {
                return false;
            }
            continue;
        }
        const float inverse = 1.0f / dir;
        float first = (minValues[axis] - start) * inverse;
        float second = (maxValues[axis] - start) * inverse;
        if (first > second) {
            std::swap(first, second);
        }
        nearDistance = std::max(nearDistance, first);
        farDistance = std::min(farDistance, second);
        if (nearDistance > farDistance) {
            return false;
        }
    }
    if (farDistance < tMin || nearDistance >= maxDistance) {
        return false;
    }
    if (firstHitDistance != nullptr) {
        // When the origin is inside the box the near plane clamps to zero, so
        // the first surface the ray can actually meet is the exit plane.
        *firstHitDistance = nearDistance > 0.0f ? nearDistance : farDistance;
    }
    return true;
}

bool MeshRayIntersectsTriangle(const Vec3& origin, const Vec3& direction,
                               const MeshShadowTriangle& triangle, float maxDistance,
                               float& hitDistance) {
    // Two-sided Moller-Trumbore test: open meshes and the back side of a
    // surface still block light.
    const Vec3& edge1 = triangle.edge1;
    const Vec3& edge2 = triangle.edge2;
    const Vec3 pvec = MeshCross(direction, edge2);
    const float determinant = MeshDot(edge1, pvec);
    if (std::fabs(determinant) < 1.0e-8f) {
        return false;
    }
    const float inverseDeterminant = 1.0f / determinant;
    const Vec3 tvec = MeshSub(origin, triangle.a);
    const float u = MeshDot(tvec, pvec) * inverseDeterminant;
    if (u < -1.0e-5f || u > 1.0f + 1.0e-5f) {
        return false;
    }
    const Vec3 qvec = MeshCross(tvec, edge1);
    const float v = MeshDot(direction, qvec) * inverseDeterminant;
    if (v < -1.0e-5f || u + v > 1.0f + 1.0e-5f) {
        return false;
    }
    const float t = MeshDot(edge2, qvec) * inverseDeterminant;
    if (!(t > 0.0f) || t >= maxDistance) {
        return false;
    }
    hitDistance = t;
    return true;
}

// If the centre ray lands well inside a blocking polygon, every ray in the
// small soft-shadow cone hits the same polygon. The bound below is the
// maximum in-plane displacement between the centre hit point and the hit
// point of any ray within atan(tanHalfAngle) of it. A blocker whose hit point
// is farther than that from all polygon edges certifies a fully shadowed
// sample without testing the other fifteen rays. Testing the whole polygon
// instead of one triangulated half avoids treating the internal quad diagonal
// as a shadow edge.
bool MeshSoftBlockerCoversPattern(const MeshShadowObject& caster,
                                  const MeshShadowTriangle& triangle, const Vec3& origin,
                                  const Vec3& centerRay, float hitDistance,
                                  float tanHalfAngle, float tMin) {
    if (!(hitDistance > tMin)) {
        return false;
    }
    const Vec3 trianglePoints[3] = {triangle.a, triangle.b, triangle.c};
    const Vec3* points = trianglePoints;
    int pointCount = 3;
    Vec3 normal{};
    const bool hasPolygon =
        triangle.polygonIndex >= 0 &&
        static_cast<size_t>(triangle.polygonIndex) < caster.polygons.size();
    if (hasPolygon) {
        const MeshShadowPolygon& polygon =
            caster.polygons[static_cast<size_t>(triangle.polygonIndex)];
        const bool validRange = polygon.vertexCount >= 3 &&
                                polygon.firstVertex >= 0 &&
                                static_cast<size_t>(polygon.firstVertex) +
                                        static_cast<size_t>(polygon.vertexCount) <=
                                    caster.polygonVertices.size();
        if (validRange) {
            const Vec3* polygonPoints =
                caster.polygonVertices.data() + polygon.firstVertex;
            Vec3 rawNormal{};
            for (int i = 0; i < polygon.vertexCount; ++i) {
                const Vec3& a = polygonPoints[i];
                const Vec3& b = polygonPoints[(i + 1) % polygon.vertexCount];
                rawNormal.x += (a.y - b.y) * (a.z + b.z);
                rawNormal.y += (a.z - b.z) * (a.x + b.x);
                rawNormal.z += (a.x - b.x) * (a.y + b.y);
            }
            const float area = std::sqrt(MeshDot(rawNormal, rawNormal));
            if (area > 1.0e-12f) {
                const Vec3 polygonNormal = MeshScale(rawNormal, 1.0f / area);
                float maxExtent = 0.0f;
                bool convexPlanar = true;
                for (int i = 0; i < polygon.vertexCount; ++i) {
                    const Vec3& a = polygonPoints[i];
                    const Vec3& b = polygonPoints[(i + 1) % polygon.vertexCount];
                    const Vec3& c = polygonPoints[(i + 2) % polygon.vertexCount];
                    const Vec3 edgeA = MeshSub(b, a);
                    const Vec3 edgeB = MeshSub(c, b);
                    const float turn = MeshDot(polygonNormal, MeshCross(edgeA, edgeB));
                    if (turn < -1.0e-5f) {
                        convexPlanar = false;
                        break;
                    }
                    maxExtent = std::max(maxExtent, std::sqrt(MeshDot(edgeA, edgeA)));
                }
                const float planarTolerance = 1.0e-4f * std::max(1.0f, maxExtent);
                for (int i = 0; i < polygon.vertexCount && convexPlanar; ++i) {
                    if (std::fabs(MeshDot(polygonNormal,
                                          MeshSub(polygonPoints[i], polygonPoints[0]))) >
                        planarTolerance) {
                        convexPlanar = false;
                    }
                }
                if (convexPlanar) {
                    points = polygonPoints;
                    pointCount = polygon.vertexCount;
                    normal = polygonNormal;
                }
            }
        }
    }
    if (normal.x == 0.0f && normal.y == 0.0f && normal.z == 0.0f) {
        const Vec3 rawNormal = MeshCross(triangle.edge1, triangle.edge2);
        const float area = std::sqrt(MeshDot(rawNormal, rawNormal));
        if (!(area > 1.0e-12f)) {
            return false;
        }
        normal = MeshScale(rawNormal, 1.0f / area);
    }
    const float cosIncidence = MeshDot(normal, centerRay);
    const float absCos = std::fabs(cosIncidence);
    const float coneAngle = std::atan(tanHalfAngle);
    const float chord = 2.0f * std::sin(coneAngle * 0.5f);
    if (absCos <= chord + 1.0e-4f) {
        return false;
    }
    if (!(hitDistance * absCos / (absCos + chord) > tMin)) {
        return false;
    }
    const float margin =
        hitDistance * chord * (absCos + 1.0f) / (absCos - chord) + 1.0e-4f;
    const Vec3 hitPoint = MeshAdd(origin, MeshScale(centerRay, hitDistance));
    for (int i = 0; i < pointCount; ++i) {
        const Vec3& a = points[i];
        const Vec3& b = points[(i + 1) % pointCount];
        const Vec3 edge = MeshSub(b, a);
        const float edgeLength = std::sqrt(MeshDot(edge, edge));
        if (!(edgeLength > 1.0e-12f)) {
            return false;
        }
        const float signedDistance =
            MeshDot(normal, MeshCross(edge, MeshSub(hitPoint, a))) / edgeLength;
        if (signedDistance <= margin) {
            return false;
        }
    }
    return true;
}

bool MeshRayOccludedBvh(const MeshShadowObject& object, const Vec3& origin,
                        const Vec3& direction, float maxDistance, float tMin, float nearPlane,
                        bool clipNearPlane,
                        const MeshShadowTriangle** blockerTriangle = nullptr,
                        float* blockerDistance = nullptr) {
    if (object.bvhNodes.empty()) {
        return false;
    }
    int stack[64];
    int stackSize = 0;
    stack[stackSize++] = 0;
    while (stackSize > 0) {
        const MeshShadowBvhNode& node = object.bvhNodes[static_cast<size_t>(stack[--stackSize])];
        if (node.count > 0) {
            for (int i = node.first; i < node.first + node.count; ++i) {
                const MeshShadowTriangle& triangle =
                    object.triangles[static_cast<size_t>(
                        object.bvhOrder[static_cast<size_t>(i)])];
                float hitDistance = 0.0f;
                if (!MeshRayIntersectsTriangle(origin, direction, triangle, maxDistance,
                                               hitDistance)) {
                    continue;
                }
                if (hitDistance <= tMin) {
                    continue;
                }
                if (clipNearPlane && maxDistance - hitDistance < nearPlane) {
                    continue;
                }
                if (blockerTriangle != nullptr) {
                    *blockerTriangle = &triangle;
                }
                if (blockerDistance != nullptr) {
                    *blockerDistance = hitDistance;
                }
                return true;
            }
            continue;
        }
        float leftHit = 0.0f;
        float rightHit = 0.0f;
        const MeshShadowBvhNode& leftNode =
            object.bvhNodes[static_cast<size_t>(node.left)];
        const MeshShadowBvhNode& rightNode =
            object.bvhNodes[static_cast<size_t>(node.right)];
        const bool hitLeft = MeshRayIntersectsBounds(origin, direction, leftNode.boundsMin,
                                                     leftNode.boundsMax, maxDistance, tMin,
                                                     &leftHit);
        const bool hitRight = MeshRayIntersectsBounds(origin, direction, rightNode.boundsMin,
                                                      rightNode.boundsMax, maxDistance, tMin,
                                                      &rightHit);
        if (hitLeft && hitRight) {
            if (leftHit <= rightHit) {
                stack[stackSize++] = node.right;
                stack[stackSize++] = node.left;
            } else {
                stack[stackSize++] = node.left;
                stack[stackSize++] = node.right;
            }
        } else if (hitLeft) {
            stack[stackSize++] = node.left;
        } else if (hitRight) {
            stack[stackSize++] = node.right;
        }
    }
    return false;
}

bool MeshRayFindBlocker(const std::vector<MeshShadowObject>& casters, const Vec3& origin,
                        const Vec3& direction, float maxDistance, float tMin, float nearPlane,
                        bool clipNearPlane, int skipCaster,
                        const MeshShadowTriangle*& blockerTriangle, float& blockerDistance,
                        int& blockerCasterIndex) {
    blockerTriangle = nullptr;
    blockerDistance = 0.0f;
    blockerCasterIndex = -1;
    const float paddedTMin = std::max(0.0f, tMin);
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        if (static_cast<int>(casterIndex) == skipCaster) {
            continue;
        }
        const MeshShadowObject& object = casters[casterIndex];
        float firstHit = 0.0f;
        if (!MeshRayIntersectsBounds(origin, direction, object.boundsMin, object.boundsMax,
                                     maxDistance, paddedTMin, &firstHit)) {
            continue;
        }
        if (object.solidBounds) {
            if (clipNearPlane && maxDistance - firstHit < nearPlane) {
                continue;
            }
            // A solid box is occluding, but there is no single triangle to
            // reuse for the rest of the soft-shadow pattern.
            blockerCasterIndex = static_cast<int>(casterIndex);
            return true;
        }
        if (!object.bvhNodes.empty()) {
            if (MeshRayOccludedBvh(object, origin, direction, maxDistance, paddedTMin, nearPlane,
                                   clipNearPlane, &blockerTriangle, &blockerDistance)) {
                blockerCasterIndex = static_cast<int>(casterIndex);
                return true;
            }
            continue;
        }
        for (const MeshShadowTriangle& triangle : object.triangles) {
            float hitDistance = 0.0f;
            if (!MeshRayIntersectsTriangle(origin, direction, triangle, maxDistance,
                                           hitDistance) ||
                hitDistance <= tMin ||
                (clipNearPlane && maxDistance - hitDistance < nearPlane)) {
                continue;
            }
            blockerTriangle = &triangle;
            blockerDistance = hitDistance;
            blockerCasterIndex = static_cast<int>(casterIndex);
            return true;
        }
    }
    return false;
}

// Conservative cone/bounds overlap for the soft-shadow sample rays. All rays
// start at the same point and stay within tanHalfAngle of the centre ray. Any
// point inside the cone is within tanHalfAngle * maxReach of the centre ray,
// so if the box grown by that radius misses the centre ray, no sample ray can
// reach the geometry inside the box. A false result therefore certifies a
// fully lit sample without tracing the sixteen rays.
bool MeshConeMayIntersectBounds(const Vec3& origin, const Vec3& centerRay, float tanHalfAngle,
                                const Vec3& boundsMin, const Vec3& boundsMax) {
    const float dx = std::max(std::fabs(boundsMin.x - origin.x),
                              std::fabs(boundsMax.x - origin.x));
    const float dy = std::max(std::fabs(boundsMin.y - origin.y),
                              std::fabs(boundsMax.y - origin.y));
    const float dz = std::max(std::fabs(boundsMin.z - origin.z),
                              std::fabs(boundsMax.z - origin.z));
    const float maxReach = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float radius = maxReach * tanHalfAngle + 1.0e-5f;
    const Vec3 expand{radius, radius, radius};
    return MeshRayIntersectsBounds(origin, centerRay, MeshSub(boundsMin, expand),
                                   MeshAdd(boundsMax, expand), 1.0e30f, 0.0f);
}

bool MeshConeMayIntersectObject(const MeshShadowObject& object, const Vec3& origin,
                                const Vec3& centerRay, float tanHalfAngle) {
    if (!MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, object.boundsMin,
                                    object.boundsMax)) {
        return false;
    }
    if (object.solidBounds || object.bvhNodes.empty()) {
        for (const MeshShadowTriangle& triangle : object.triangles) {
            if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, triangle.boundsMin,
                                           triangle.boundsMax)) {
                return true;
            }
        }
        return false;
    }
    int stack[64];
    int stackSize = 0;
    stack[stackSize++] = 0;
    while (stackSize > 0) {
        const MeshShadowBvhNode& node =
            object.bvhNodes[static_cast<size_t>(stack[--stackSize])];
        if (node.count > 0) {
            for (int i = node.first; i < node.first + node.count; ++i) {
                const MeshShadowTriangle& triangle =
                    object.triangles[static_cast<size_t>(
                        object.bvhOrder[static_cast<size_t>(i)])];
                if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle,
                                               triangle.boundsMin, triangle.boundsMax)) {
                    return true;
                }
            }
            continue;
        }
        const MeshShadowBvhNode& leftNode =
            object.bvhNodes[static_cast<size_t>(node.left)];
        const MeshShadowBvhNode& rightNode =
            object.bvhNodes[static_cast<size_t>(node.right)];
        if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, leftNode.boundsMin,
                                       leftNode.boundsMax)) {
            stack[stackSize++] = node.left;
        }
        if (MeshConeMayIntersectBounds(origin, centerRay, tanHalfAngle, rightNode.boundsMin,
                                       rightNode.boundsMax)) {
            stack[stackSize++] = node.right;
        }
    }
    return false;
}
