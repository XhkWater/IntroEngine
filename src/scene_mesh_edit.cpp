#include "editor_workspace.h"

#include "draw.h"
#include "font.h"
#include "gpu_shadow.h"
#include "icons.h"
#include "scene_material.h"
#include "scene_projection.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace intro {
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

bool MeshConeMayIntersectCasters(const std::vector<MeshShadowObject>& casters,
                                 const Vec3& origin, const Vec3& centerRay, float tanHalfAngle,
                                 int skipCaster) {
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        if (static_cast<int>(casterIndex) == skipCaster) {
            continue;
        }
        if (MeshConeMayIntersectObject(casters[casterIndex], origin, centerRay, tanHalfAngle)) {
            return true;
        }
    }
    return false;
}

struct MeshProjectedShadowTriangle {
    float u[3]{};
    float v[3]{};
    float s[3]{};
    float minU = 0.0f;
    float maxU = 0.0f;
    float minV = 0.0f;
    float maxV = 0.0f;
    float minS = 0.0f;
    float maxS = 0.0f;
    int casterIndex = -1;
};

// Per-frame directional light-space data for the exact cone/triangle test.
// Vertices are projected onto the tangent plane around the centre light ray
// once, so each shadow sample only subtracts its own origin coordinates.
struct MeshDirectionalSoftTester {
    bool valid = false;
    Vec3 centerRay{};
    Vec3 tangentU{};
    Vec3 tangentV{};
    float tanHalfAngle = 0.0f;
    std::vector<MeshProjectedShadowTriangle> triangles;
};

MeshDirectionalSoftTester BuildMeshDirectionalSoftTester(
    const MeshShadeLight& item, const std::vector<MeshShadowObject>& casters) {
    MeshDirectionalSoftTester tester;
    if (item.light.type != SceneLightType::Directional ||
        item.light.shadowType != SceneShadowType::SoftShadows ||
        !(item.light.intensity > 0.0f) || !(item.light.shadowStrength > 0.0f)) {
        return tester;
    }
    tester.centerRay = MeshUnitOr(MeshScale(item.forward, -1.0f), {0.0f, 0.0f, 1.0f});
    tester.tanHalfAngle =
        kSoftShadowAngularRadius /
        std::sqrt(1.0f - kSoftShadowAngularRadius * kSoftShadowAngularRadius);
    const Vec3 helper = std::fabs(tester.centerRay.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f}
                                                              : Vec3{0.0f, 1.0f, 0.0f};
    tester.tangentU = MeshNormalize(MeshCross(helper, tester.centerRay));
    tester.tangentV = MeshNormalize(MeshCross(tester.centerRay, tester.tangentU));
    size_t triangleCount = 0;
    for (const MeshShadowObject& caster : casters) {
        triangleCount += caster.triangles.size();
    }
    tester.triangles.reserve(triangleCount);
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        for (const MeshShadowTriangle& triangle : casters[casterIndex].triangles) {
            MeshProjectedShadowTriangle projected;
            projected.casterIndex = static_cast<int>(casterIndex);
            const Vec3 points[3] = {triangle.a, triangle.b, triangle.c};
            for (int i = 0; i < 3; ++i) {
                projected.u[i] = MeshDot(points[i], tester.tangentU);
                projected.v[i] = MeshDot(points[i], tester.tangentV);
                projected.s[i] = MeshDot(points[i], tester.centerRay);
            }
            projected.minU = std::min({projected.u[0], projected.u[1], projected.u[2]});
            projected.maxU = std::max({projected.u[0], projected.u[1], projected.u[2]});
            projected.minV = std::min({projected.v[0], projected.v[1], projected.v[2]});
            projected.maxV = std::max({projected.v[0], projected.v[1], projected.v[2]});
            projected.minS = std::min({projected.s[0], projected.s[1], projected.s[2]});
            projected.maxS = std::max({projected.s[0], projected.s[1], projected.s[2]});
            tester.triangles.push_back(projected);
        }
    }
    tester.valid = !tester.triangles.empty();
    return tester;
}

// Exact (up to float rounding) test of whether the finite shadow-ray cone can
// reach a triangle. In gnomonic coordinates a ray is (a, b) = (u/s, v/s), the
// sample cone is the disc a^2 + b^2 <= tanHalfAngle^2, and a triangle becomes a
// convex polygon. The cone misses the triangle when the polygon lies entirely
// outside the disc. Returns true only when the cone may touch the triangle.
bool MeshConeMayIntersectTriangle(const MeshProjectedShadowTriangle& triangle, float originU,
                                  float originV, float originS, float tanHalfAngleSq) {
    constexpr float kPlaneEps = 1.0e-5f;
    Vec2 polygon[4]{};
    int count = 0;
    float u[3];
    float v[3];
    float s[3];
    for (int i = 0; i < 3; ++i) {
        u[i] = triangle.u[i] - originU;
        v[i] = triangle.v[i] - originV;
        s[i] = triangle.s[i] - originS;
    }
    for (int i = 0; i < 3; ++i) {
        const int next = (i + 1) % 3;
        const bool inside = s[i] > kPlaneEps;
        const bool nextInside = s[next] > kPlaneEps;
        if (inside) {
            polygon[count++] = {u[i] / s[i], v[i] / s[i]};
        }
        if (inside != nextInside) {
            const float t = (kPlaneEps - s[i]) / (s[next] - s[i]);
            const float clipU = u[i] + (u[next] - u[i]) * t;
            const float clipV = v[i] + (v[next] - v[i]) * t;
            polygon[count++] = {clipU / kPlaneEps, clipV / kPlaneEps};
        }
    }
    if (count < 3) {
        return false;
    }
    bool hasPositive = false;
    bool hasNegative = false;
    for (int i = 0; i < count; ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % count];
        const float cross = a.x * b.y - a.y * b.x;
        hasPositive = hasPositive || cross > 0.0f;
        hasNegative = hasNegative || cross < 0.0f;
    }
    if (!(hasPositive && hasNegative)) {
        return true; // The apex projects inside the triangle's shadow cone.
    }
    float minimumDistanceSq = std::numeric_limits<float>::infinity();
    for (int i = 0; i < count; ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1) % count];
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float lengthSq = dx * dx + dy * dy;
        float t = 0.0f;
        if (lengthSq > 1.0e-20f) {
            t = std::clamp(-(a.x * dx + a.y * dy) / lengthSq, 0.0f, 1.0f);
        }
        const float px = a.x + dx * t;
        const float py = a.y + dy * t;
        minimumDistanceSq = std::min(minimumDistanceSq, px * px + py * py);
    }
    return minimumDistanceSq <= tanHalfAngleSq;
}

bool MeshConeMayIntersectTester(const MeshDirectionalSoftTester& tester, const Vec3& origin,
                                int skipCaster) {
    const float originU = MeshDot(origin, tester.tangentU);
    const float originV = MeshDot(origin, tester.tangentV);
    const float originS = MeshDot(origin, tester.centerRay);
    const float tanHalfAngleSq = tester.tanHalfAngle * tester.tanHalfAngle;
    for (const MeshProjectedShadowTriangle& triangle : tester.triangles) {
        if (triangle.casterIndex == skipCaster) {
            continue;
        }
        if (triangle.maxS <= originS + 1.0e-5f) {
            continue;
        }
        // A cone point at depth s lies within tanHalfAngle * |s - originS|
        // laterally from the sample origin. Reject triangles whose light-space
        // bounding box cannot reach that footprint before doing the divisions
        // of the exact projected-polygon test.
        // Lower bound on the lateral distance from the sample origin to the
        // triangle's light-space (u, v) bounding rectangle. Using the farthest
        // corner here would over-estimate clearance and wrongly skip long
        // triangles that pass close to the cone.
        const float minAbsU = triangle.minU > originU
                                  ? triangle.minU - originU
                                  : (triangle.maxU < originU ? originU - triangle.maxU : 0.0f);
        const float minAbsV = triangle.minV > originV
                                  ? triangle.minV - originV
                                  : (triangle.maxV < originV ? originV - triangle.maxV : 0.0f);
        const float ds = std::max(std::fabs(triangle.minS - originS),
                                  std::fabs(triangle.maxS - originS));
        if (minAbsU * minAbsU + minAbsV * minAbsV > tanHalfAngleSq * ds * ds) {
            continue;
        }
        if (MeshConeMayIntersectTriangle(triangle, originU, originV, originS,
                                         tanHalfAngleSq)) {
            return true;
        }
    }
    return false;
}

bool MeshRayOccluded(const std::vector<MeshShadowObject>& casters, const Vec3& origin,
                     const Vec3& direction, float maxDistance, float tMin,
                     float nearPlane, bool clipNearPlane, int skipCaster) {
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
            return true;
        }
        if (!object.bvhNodes.empty()) {
            if (MeshRayOccludedBvh(object, origin, direction, maxDistance, paddedTMin, nearPlane,
                                   clipNearPlane)) {
                return true;
            }
            continue;
        }
        for (const MeshShadowTriangle& triangle : object.triangles) {
            float hitDistance = 0.0f;
            if (!MeshRayIntersectsTriangle(origin, direction, triangle, maxDistance,
                                           hitDistance)) {
                continue;
            }
            if (hitDistance <= tMin) {
                continue;
            }
            if (clipNearPlane && maxDistance - hitDistance < nearPlane) {
                // Geometry closer to a local light than its Near Plane is
                // clipped from the light's point of view and cannot cast.
                continue;
            }
            return true;
        }
    }
    return false;
}

float MeshLightVisibility(const MeshShadeLight& item,
                          const std::vector<MeshShadowObject>& casters,
                          const Vec3& worldPosition, const Vec3& surfaceNormal,
                          int skipCaster, uint32_t sampleRotation,
                          const MeshDirectionalSoftTester* directionalTester = nullptr) {
    const SceneLight& light = item.light;
    if (casters.empty() || light.type == SceneLightType::Area ||
        light.shadowType == SceneShadowType::NoShadows || !(light.intensity > 0.0f) ||
        !(light.shadowStrength > 0.0f)) {
        return 1.0f;
    }
    const bool directional = light.type == SceneLightType::Directional;
    // Bias values are small world-space nudges: move the ray origin out along
    // the normal, then ignore intersections closer to it than the depth bias.
    const float normalOffset = std::max(0.0f, light.shadowNormalBias) * 0.01f;
    const float tMin = std::max(0.0005f, std::max(0.0f, light.shadowBias) * 0.01f);
    const Vec3 origin = MeshAdd(worldPosition, MeshScale(surfaceNormal, normalOffset));
    Vec3 centerRay{};
    float centerDistance = 0.0f;
    if (directional) {
        centerRay = MeshUnitOr(MeshScale(item.forward, -1.0f), {0.0f, 0.0f, 1.0f});
        centerDistance = 1.0e30f;
    } else {
        const Vec3 offset = MeshSub(item.position, origin);
        const float distanceSq = MeshDot(offset, offset);
        if (!(distanceSq > 1.0e-12f)) {
            return 1.0f;
        }
        centerDistance = std::sqrt(distanceSq);
        if (centerDistance <= tMin) {
            return 1.0f;
        }
        centerRay = MeshScale(offset, 1.0f / centerDistance);
    }
    const float nearPlane = directional ? 0.0f : std::max(0.0f, light.shadowNearPlane);
    if (light.shadowType == SceneShadowType::HardShadows) {
        return MeshRayOccluded(casters, origin, centerRay, centerDistance, tMin, nearPlane,
                               !directional, skipCaster)
                   ? 0.0f
                   : 1.0f;
    }
    // Soft shadows: spread sample rays over a small virtual emitter disc
    // around the light. A blocker near the shadow edge covers only part of
    // the samples, producing a fractional penumbra instead of a hard step.
    // Every sample ray stays inside a cone around the centre ray, so casters
    // whose bounds (grown by the cone radius at their distance) miss that
    // centre ray cannot affect any sample. Fully lit pixels reject here after
    // one slab test per caster instead of tracing the whole sample pattern.
    const float emitterRadius = directional
                                    ? 0.0f
                                    : std::max(centerDistance * kSoftShadowAngularRadius,
                                               0.0005f);
    const float tanHalfAngle =
        directional ? kSoftShadowAngularRadius /
                          std::sqrt(1.0f - kSoftShadowAngularRadius * kSoftShadowAngularRadius)
                    : std::max(kSoftShadowAngularRadius, 0.0005f / centerDistance);
    // Most shadow samples are either completely lit or completely blocked.
    // Certify those cases cheaply and only trace the full sixteen-ray pattern
    // where the penumbra can actually change the result:
    //  - If the centre ray is blocked well inside a convex source polygon, the
    //    cone displacement bound proves every sample ray hits that polygon.
    //    Otherwise each sample ray is first tested against that same polygon
    //    (both triangles of a quad) and only full-scene BVH lookups are paid
    //    for rays that escape it.
    //  - If the centre ray misses and the finite sample cone misses every
    //    triangle, the sample is fully lit.
    // Both certificates return exactly the visibility the full pattern gives.
    if (directional && light.shadowType == SceneShadowType::SoftShadows) {
        const MeshShadowTriangle* blockerTriangle = nullptr;
        float blockerDistance = 0.0f;
        int blockerCasterIndex = -1;
        const bool centerBlocked =
            MeshRayFindBlocker(casters, origin, centerRay, centerDistance, tMin, nearPlane,
                               false, skipCaster, blockerTriangle, blockerDistance,
                               blockerCasterIndex);
        if (!centerBlocked) {
            const bool coneMayIntersect =
                directionalTester != nullptr && directionalTester->valid
                    ? MeshConeMayIntersectTester(*directionalTester, origin, skipCaster)
                    : MeshConeMayIntersectCasters(casters, origin, centerRay, tanHalfAngle,
                                                  skipCaster);
            if (!coneMayIntersect) {
                return 1.0f;
            }
        } else if (blockerTriangle != nullptr) {
            const MeshShadowObject& blockerCaster =
                casters[static_cast<size_t>(blockerCasterIndex)];
            if (MeshSoftBlockerCoversPattern(blockerCaster, *blockerTriangle, origin, centerRay,
                                             blockerDistance, tanHalfAngle, tMin)) {
                return 0.0f;
            }
            const Vec3 helper = std::fabs(centerRay.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f}
                                                               : Vec3{0.0f, 1.0f, 0.0f};
            const Vec3 tangentU = MeshNormalize(MeshCross(helper, centerRay));
            const Vec3 tangentV = MeshNormalize(MeshCross(centerRay, tangentU));
            const MeshShadowSampleSet& samples =
                MeshSoftShadowSampleSets()[sampleRotation];
            const MeshShadowPolygon* blockerPolygon = nullptr;
            if (blockerTriangle->polygonIndex >= 0 &&
                static_cast<size_t>(blockerTriangle->polygonIndex) <
                    blockerCaster.polygons.size()) {
                const MeshShadowPolygon& candidate =
                    blockerCaster.polygons[static_cast<size_t>(blockerTriangle->polygonIndex)];
                if (candidate.triangleCount > 0 && candidate.firstTriangle >= 0 &&
                    static_cast<size_t>(candidate.firstTriangle) +
                            static_cast<size_t>(candidate.triangleCount) <=
                        blockerCaster.triangles.size()) {
                    blockerPolygon = &candidate;
                }
            }
            int blocked = 0;
            for (int i = 0; i < kSoftShadowRayCount; ++i) {
                const MeshShadowDiscSample& sample = samples[static_cast<size_t>(i)];
                const Vec3 ray = MeshNormalize(MeshAdd(
                    centerRay,
                    MeshAdd(MeshScale(tangentU, sample.x * kSoftShadowAngularRadius),
                            MeshScale(tangentV, sample.y * kSoftShadowAngularRadius))));
                float hitDistance = 0.0f;
                bool hitsBlocker = false;
                if (blockerPolygon != nullptr) {
                    for (int t = blockerPolygon->firstTriangle;
                         t < blockerPolygon->firstTriangle + blockerPolygon->triangleCount; ++t) {
                        if (MeshRayIntersectsTriangle(
                                origin, ray,
                                blockerCaster.triangles[static_cast<size_t>(t)], centerDistance,
                                hitDistance) &&
                            hitDistance > tMin) {
                            hitsBlocker = true;
                            break;
                        }
                    }
                } else if (MeshRayIntersectsTriangle(origin, ray, *blockerTriangle,
                                                     centerDistance, hitDistance) &&
                           hitDistance > tMin) {
                    hitsBlocker = true;
                }
                if (hitsBlocker) {
                    ++blocked;
                } else if (MeshRayOccluded(casters, origin, ray, centerDistance, tMin,
                                           nearPlane, false, skipCaster)) {
                    ++blocked;
                }
            }
            return 1.0f - static_cast<float>(blocked) /
                              static_cast<float>(kSoftShadowRayCount);
        }
    }
    bool anyCasterInCone = false;
    for (size_t casterIndex = 0; casterIndex < casters.size(); ++casterIndex) {
        if (static_cast<int>(casterIndex) == skipCaster) {
            continue;
        }
        const MeshShadowObject& object = casters[casterIndex];
        float maxReach = 0.0f;
        if (directional) {
            const float dx = std::max(std::fabs(object.boundsMin.x - origin.x),
                                      std::fabs(object.boundsMax.x - origin.x));
            const float dy = std::max(std::fabs(object.boundsMin.y - origin.y),
                                      std::fabs(object.boundsMax.y - origin.y));
            const float dz = std::max(std::fabs(object.boundsMin.z - origin.z),
                                      std::fabs(object.boundsMax.z - origin.z));
            maxReach = std::sqrt(dx * dx + dy * dy + dz * dz);
        } else {
            maxReach = centerDistance + emitterRadius;
        }
        const float coneRadius = maxReach * tanHalfAngle;
        const Vec3 expand{coneRadius, coneRadius, coneRadius};
        const float cullMaxDistance =
            directional ? 1.0e30f : centerDistance + emitterRadius + coneRadius;
        if (MeshRayIntersectsBounds(origin, centerRay, MeshSub(object.boundsMin, expand),
                                    MeshAdd(object.boundsMax, expand), cullMaxDistance, 0.0f)) {
            anyCasterInCone = true;
            break;
        }
    }
    if (!anyCasterInCone) {
        return 1.0f;
    }
    const Vec3 helper = std::fabs(centerRay.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f}
                                                       : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 tangentU = MeshNormalize(MeshCross(helper, centerRay));
    const Vec3 tangentV = MeshNormalize(MeshCross(centerRay, tangentU));
    const MeshShadowSampleSet& samples = MeshSoftShadowSampleSets()[sampleRotation];
    int blocked = 0;
    for (int i = 0; i < kSoftShadowRayCount; ++i) {
        const MeshShadowDiscSample& sample = samples[static_cast<size_t>(i)];
        const float ox = sample.x;
        const float oy = sample.y;
        Vec3 ray = centerRay;
        float rayDistance = centerDistance;
        if (directional) {
            ray = MeshNormalize(MeshAdd(
                centerRay, MeshAdd(MeshScale(tangentU, ox * kSoftShadowAngularRadius),
                                   MeshScale(tangentV, oy * kSoftShadowAngularRadius))));
        } else {
            const Vec3 samplePosition =
                MeshAdd(item.position, MeshAdd(MeshScale(tangentU, ox * emitterRadius),
                                               MeshScale(tangentV, oy * emitterRadius)));
            const Vec3 sampleOffset = MeshSub(samplePosition, origin);
            const float sampleDistanceSq = MeshDot(sampleOffset, sampleOffset);
            if (!(sampleDistanceSq > 1.0e-12f)) {
                ++blocked;
                continue;
            }
            rayDistance = std::sqrt(sampleDistanceSq);
            ray = MeshScale(sampleOffset, 1.0f / rayDistance);
        }
        if (MeshRayOccluded(casters, origin, ray, rayDistance, tMin, nearPlane, !directional,
                            skipCaster)) {
            ++blocked;
        }
    }
    return 1.0f - static_cast<float>(blocked) / static_cast<float>(kSoftShadowRayCount);
}

struct MeshFaceShadeLight {
    MeshLightAccum contribution{};
    // This light contributes direct light to the face and has a shadow mode
    // that can darken it.
    bool shadowCapable = false;
};

// Per-face lighting terms. Direct light is kept per scene light so projected
// shadow rays can attenuate each light independently per visible pixel, while
// the face's diffuse/specular response itself stays flat-shaded as before.
struct MeshFaceShade {
    bool fallback = false;
    Color fallbackColor{};
    Vec3 base{};
    Vec3 normal{};
    float metallic = 0.0f;
    float smoothness = 0.5f;
    float diffuseScale = 0.0f;
    float specularScale = 0.0f;
    float ambient = 0.0f;
    float rim = 0.0f;
    Vec3 indirectFill{};
    Vec3 viewDirection{};
    std::vector<MeshFaceShadeLight> lights;

    Color Evaluate(const float* visibility) const {
        return EvaluateBase(base, visibility);
    }

    // Affine lighting response of a textured pixel: the per-pixel work is
    //   colour = round(clamp(albedo * mul + add))
    // where `mul` and `add` depend only on the face, not on the sampled
    // texel. Computing them once per face keeps the textured raster pass free
    // of per-pixel pow() calls for the fallback studio light and of repeated
    // light accumulation when scene lights are present.
    void TexturedAffine(Vec3& mul, Vec3& add) const {
        Vec3 diffuseSum{};
        Vec3 specularSum{};
        float ambientTerm = 0.0f;
        float rimTerm = 0.0f;
        float specularGain = 0.0f;
        Vec3 fill{};
        if (fallback) {
            const float ambient = 0.36f + 0.05f * std::max(0.0f, normal.z);
            const Vec3 lightDirection = MeshNormalize({-0.35f, -0.55f, 0.78f});
            const float diffuse = std::max(0.0f, MeshDot(normal, lightDirection));
            const float diffuseAmount = 0.66f * diffuse * (1.0f - 0.24f * metallic);
            const Vec3 halfVector = MeshNormalize(MeshAdd(lightDirection, viewDirection));
            const float ndh = std::max(0.0f, MeshDot(normal, halfVector));
            const float shininess = 4.0f + smoothness * smoothness * 150.0f;
            const float specular = std::pow(ndh, shininess) * (0.10f + 0.62f * smoothness) *
                                   (0.40f + 0.60f * metallic);
            const float rim =
                std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                (0.045f + 0.075f * smoothness);
            ambientTerm = ambient + diffuseAmount + rim;
            rimTerm = 0.0f;
            fill = {};
            specularSum = {specular, specular, specular};
            // MeshShadeFallback applies the full studio highlight directly;
            // the lit path scales its accumulated specular through this gain.
            specularGain = 1.0f;
        } else {
            ambientTerm = ambient;
            rimTerm = rim;
            fill = indirectFill;
            specularGain = specularScale;
            for (const MeshFaceShadeLight& light : lights) {
                diffuseSum = MeshAdd(diffuseSum, light.contribution.diffuse);
                specularSum = MeshAdd(specularSum, light.contribution.specular);
            }
        }
        const float indirect = 1.0f - metallic;
        const auto channel = [&](float fillLight, float diffuse, float specular) {
            return ambientTerm + rimTerm + fillLight + diffuse * diffuseScale +
                   specular * specularGain * metallic;
        };
        mul = {channel(fill.x, diffuseSum.x, specularSum.x),
               channel(fill.y, diffuseSum.y, specularSum.y),
               channel(fill.z, diffuseSum.z, specularSum.z)};
        add = {specularSum.x * specularGain * indirect,
               specularSum.y * specularGain * indirect,
               specularSum.z * specularGain * indirect};
    }

    // Textured surfaces sample their albedo per pixel; the lighting response
    // stays the flat face response computed at the polygon centroid.
    Color EvaluateBase(const Vec3& albedo, const float* visibility) const {
        if (fallback) {
            return MeshShadeFallback(normal, viewDirection, albedo, metallic, smoothness);
        }
        MeshLightAccum accum;
        for (size_t i = 0; i < lights.size(); ++i) {
            const float factor = visibility != nullptr ? visibility[i] : 1.0f;
            if (factor <= 0.0f) {
                continue;
            }
            accum.diffuse =
                MeshAdd(accum.diffuse, MeshScale(lights[i].contribution.diffuse, factor));
            accum.specular =
                MeshAdd(accum.specular, MeshScale(lights[i].contribution.specular, factor));
        }
        Color out;
        auto channel = [&](float baseChannel, float diffuseLight, float specularLight,
                           float fillLight) {
            return baseChannel *
                       (ambient + rim + fillLight + diffuseLight * diffuseScale) +
                   specularLight * specularScale *
                       (baseChannel * metallic + (1.0f - metallic));
        };
        out.r = MeshChannel(channel(albedo.x, accum.diffuse.x, accum.specular.x, indirectFill.x));
        out.g = MeshChannel(channel(albedo.y, accum.diffuse.y, accum.specular.y, indirectFill.y));
        out.b = MeshChannel(channel(albedo.z, accum.diffuse.z, accum.specular.z, indirectFill.z));
        out.a = 255;
        return out;
    }
};

MeshFaceShade BuildMeshFaceShade(const Vec3& worldPosition, const Vec3& normal,
                                 const Vec3& viewDirection, const Vec3& base,
                                 float metallicValue, float smoothnessValue,
                                 const std::vector<MeshShadeLight>& lights) {
    MeshFaceShade shade;
    shade.base = base;
    shade.normal = normal;
    shade.viewDirection = viewDirection;
    shade.metallic = std::clamp(metallicValue, 0.0f, 1.0f);
    const float smoothness = std::clamp(smoothnessValue, 0.0f, 1.0f);
    shade.smoothness = smoothness;
    if (lights.empty()) {
        shade.fallback = true;
        shade.fallbackColor = MeshShadeFallback(normal, viewDirection, base,
                                                shade.metallic, smoothness);
        return shade;
    }
    const float shininess = 4.0f + smoothness * smoothness * 150.0f;
    shade.ambient = 0.12f + 0.035f * std::max(0.0f, normal.z);
    shade.diffuseScale = 0.66f * (1.0f - 0.24f * shade.metallic);
    shade.specularScale =
        (0.10f + 0.62f * smoothness) * (0.40f + 0.60f * shade.metallic);
    shade.rim = std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                (0.045f + 0.075f * smoothness);
    shade.lights.resize(lights.size());
    for (size_t i = 0; i < lights.size(); ++i) {
        const MeshShadeLight& item = lights[i];
        const SceneLight& light = item.light;
        MeshFaceShadeLight& entry = shade.lights[i];
        MeshAccumulateShadeLight(item, worldPosition, normal, viewDirection, shininess,
                                 entry.contribution);
        const Vec3& diffuse = entry.contribution.diffuse;
        const Vec3& specular = entry.contribution.specular;
        const float directPower = diffuse.x + diffuse.y + diffuse.z + specular.x + specular.y +
                                  specular.z;
        entry.shadowCapable = directPower > 1.0e-8f && light.type != SceneLightType::Area &&
                              light.shadowType != SceneShadowType::NoShadows &&
                              light.shadowStrength > 0.0f;
        if (light.indirectMultiplier > 0.0f) {
            // No baked lightmaps in the viewport: approximate the light's
            // bounced contribution with a soft omnidirectional fill.
            shade.indirectFill = MeshAdd(
                shade.indirectFill,
                MeshScale(light.color, light.intensity * light.indirectMultiplier * 0.025f));
        }
    }
    return shade;
}

// One rasterised surface (always one polygon for the flat path; a polygon of a
// Shade Smooth mesh for the smooth path). Smooth surfaces keep the same
// material / tint / shadow metadata, but their lighting response is evaluated
// per pixel from the interpolated vertex normal instead of being baked at the
// polygon centroid.
struct MeshShadedSurface {
    MeshFaceShade shade;
    bool needsShadows = false;
    int skipCasterIndex = -1;
    Color tintColor{};
    float tintAmount = 0.0f;
    bool textured = false;
    SceneTexturePtr texture;
    Vec3 textureMul{1.0f, 1.0f, 1.0f};
    Vec3 textureAdd{};
    Vec3 emissive{};
    bool smooth = false;
};

// Smooth surfaces cannot pre-accumulate light at a single centroid because
// the normal changes every pixel. Keep the material constants and the lights
// that may cast shadows here; EvaluateMeshSmoothSurfacePixel recomputes the
// direct response from the interpolated normal.
MeshFaceShade BuildMeshSmoothSurfaceShade(const Vec3& base, float metallicValue,
                                          float smoothnessValue,
                                          const std::vector<MeshShadeLight>& lights) {
    MeshFaceShade shade;
    shade.base = base;
    shade.metallic = std::clamp(metallicValue, 0.0f, 1.0f);
    shade.smoothness = std::clamp(smoothnessValue, 0.0f, 1.0f);
    if (lights.empty()) {
        shade.fallback = true;
        return shade;
    }
    shade.lights.resize(lights.size());
    for (size_t i = 0; i < lights.size(); ++i) {
        const SceneLight& light = lights[i].light;
        MeshFaceShadeLight& entry = shade.lights[i];
        // A smooth surface may face the light somewhere inside a polygon even
        // when its centroid is turned away, so eligibility depends only on the
        // light settings rather than on the centroid response.
        entry.shadowCapable = light.intensity > 0.0f && light.type != SceneLightType::Area &&
                              light.shadowType != SceneShadowType::NoShadows &&
                              light.shadowStrength > 0.0f;
        if (light.indirectMultiplier > 0.0f) {
            shade.indirectFill = MeshAdd(
                shade.indirectFill,
                MeshScale(light.color, light.intensity * light.indirectMultiplier * 0.025f));
        }
    }
    return shade;
}

// Per-pixel Blinn-Phong response for a Shade Smooth surface. The constants and
// accumulation mirror MeshFaceShade::EvaluateBase exactly, just evaluated with
// the pixel's interpolated normal, world position and view direction.
Color EvaluateMeshSmoothSurfacePixel(const MeshShadedSurface& surface, const Vec3& worldPosition,
                                     const Vec3& normal, const Vec3& viewDirection,
                                     const Vec3& albedo, const float* visibility,
                                     const std::vector<MeshShadeLight>& lights) {
    const MeshFaceShade& shade = surface.shade;
    const float metallic = shade.metallic;
    const float smoothness = shade.smoothness;
    Color out{};
    if (shade.fallback) {
        out = MeshShadeFallback(normal, viewDirection, albedo, metallic, smoothness);
    } else {
        const float shininess = 4.0f + smoothness * smoothness * 150.0f;
        MeshLightAccum accum;
        for (size_t i = 0; i < lights.size(); ++i) {
            const float factor = visibility != nullptr ? visibility[i] : 1.0f;
            if (factor <= 0.0f) {
                continue;
            }
            MeshLightAccum contribution;
            MeshAccumulateShadeLight(lights[i], worldPosition, normal, viewDirection, shininess,
                                     contribution);
            accum.diffuse = MeshAdd(accum.diffuse, MeshScale(contribution.diffuse, factor));
            accum.specular = MeshAdd(accum.specular, MeshScale(contribution.specular, factor));
        }
        const float ambient = 0.12f + 0.035f * std::max(0.0f, normal.z);
        const float diffuseScale = 0.66f * (1.0f - 0.24f * metallic);
        const float specularScale = (0.10f + 0.62f * smoothness) * (0.40f + 0.60f * metallic);
        const float rim = std::pow(1.0f - std::max(0.0f, MeshDot(normal, viewDirection)), 3.0f) *
                          (0.045f + 0.075f * smoothness);
        const auto channel = [&](float baseChannel, float diffuseLight, float specularLight,
                                 float fillLight) {
            return baseChannel * (ambient + rim + fillLight + diffuseLight * diffuseScale) +
                   specularLight * specularScale * (baseChannel * metallic + (1.0f - metallic));
        };
        out.r = MeshChannel(channel(albedo.x, accum.diffuse.x, accum.specular.x,
                                    shade.indirectFill.x));
        out.g = MeshChannel(channel(albedo.y, accum.diffuse.y, accum.specular.y,
                                    shade.indirectFill.y));
        out.b = MeshChannel(channel(albedo.z, accum.diffuse.z, accum.specular.z,
                                    shade.indirectFill.z));
        out.a = 255;
    }
    // Self-illumination and the translucent selection / hover tint behave the
    // same as on the flat and textured paths.
    out.r = MeshChannel(static_cast<float>(out.r) / 255.0f + surface.emissive.x);
    out.g = MeshChannel(static_cast<float>(out.g) / 255.0f + surface.emissive.y);
    out.b = MeshChannel(static_cast<float>(out.b) / 255.0f + surface.emissive.z);
    out.a = 255;
    if (surface.tintAmount > 0.0f) {
        out = Mix(out, surface.tintColor, surface.tintAmount);
    }
    return out;
}


bool PointInTriangle2D(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
    const auto edge = [&](const Vec2& u, const Vec2& v) {
        return (p.x - u.x) * (v.y - u.y) - (p.y - u.y) * (v.x - u.x);
    };
    const float e0 = edge(a, b);
    const float e1 = edge(b, c);
    const float e2 = edge(c, a);
    const bool hasNegative = e0 < -1.0e-4f || e1 < -1.0e-4f || e2 < -1.0e-4f;
    const bool hasPositive = e0 > 1.0e-4f || e1 > 1.0e-4f || e2 > 1.0e-4f;
    return !(hasNegative && hasPositive);
}

float DistanceToSegment(const Vec2& p, const Vec2& a, const Vec2& b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lengthSq = dx * dx + dy * dy;
    float t = 0.0f;
    if (lengthSq > 1.0e-8f) {
        t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSq, 0.0f, 1.0f);
    }
    const float cx = a.x + dx * t;
    const float cy = a.y + dy * t;
    return std::sqrt((p.x - cx) * (p.x - cx) + (p.y - cy) * (p.y - cy));
}

// ---------------------------------------------------------------------------
// Depth-correct Edit Mode overlay helpers
//
// The viewport is drawn with 2D primitives, so Edit Mode keeps its own small
// software depth buffer. Every rendered mesh surface is rasterised into it
// once; vertices, polygon edges and face highlights are then depth-tested
// against those surfaces instead of being drawn as an X-ray overlay.
// ---------------------------------------------------------------------------

float MeshEditScreenEdge(const Vec2& a, const Vec2& b, const Vec2& p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

float MeshEditDepthBias(float depth) {
    return std::max(0.0012f, std::fabs(depth) * 0.0018f);
}

// Two surfaces whose camera depths differ by less than this are treated as
// touching the same point. A strict float comparison lets round-off decide
// which one wins along a shared edge, which makes hidden interior faces bleed
// through as dark single-pixel speckles and makes coplanar wires flicker.
float MeshEditDepthTieTolerance(float depth) {
    return std::max(1.0e-4f, std::fabs(depth) * 5.0e-4f);
}

struct MeshEditDepthMap {
    Rect body{};
    float cell = 1.0f;
    int width = 0;
    int height = 0;
    // Every cell written during the current frame carries stamp == epoch.
    // Cells from older epochs are untouched and read as empty. This keeps
    // Reset() O(1) instead of clearing the whole viewport bitmap each time an
    // edit-mode overlay or a hover pick rebuilds the map.
    uint32_t epoch = 0;
    // Camera-space distance of the nearest rendered surface per sample.
    // Meaningful only for cells whose stamp matches the current epoch.
    std::vector<float> depth;
    // Which polygon produced that nearest surface: object id in the high 32
    // bits, polygon index in the low 32 bits. A vertex or edge ignores the
    // faces it belongs to (they touch it by definition); every other face is
    // a real occluder, which keeps silhouettes crisp without letting hidden
    // geometry show through.
    std::vector<uint64_t> owner;
    std::vector<uint32_t> stamp;
    // Whether the owning polygon faces the camera. On equal depths a
    // camera-facing exterior surface wins over the reverse side of a folded
    // or inward-extruded face, matching the shaded surface that is visible.
    std::vector<uint8_t> frontFacing;

    void Reset(const Rect& newBody, float newCell) {
        body = newBody;
        cell = std::max(0.5f, newCell);
        const int newWidth = std::max(0, static_cast<int>(std::ceil(body.w / cell)));
        const int newHeight = std::max(0, static_cast<int>(std::ceil(body.h / cell)));
        if (body.w <= 0.0f || body.h <= 0.0f || newWidth <= 0 || newHeight <= 0 ||
            newWidth > 8192 || newHeight > 8192) {
            width = 0;
            height = 0;
            return;
        }
        width = newWidth;
        height = newHeight;
        const size_t cells = static_cast<size_t>(width) * static_cast<size_t>(height);
        if (depth.size() < cells) {
            depth.resize(cells);
        }
        if (owner.size() < cells) {
            owner.resize(cells);
        }
        if (stamp.size() < cells) {
            stamp.resize(cells, 0);
        }
        if (frontFacing.size() < cells) {
            frontFacing.resize(cells, 0);
        }
        ++epoch;
        if (epoch == 0) {
            std::fill(stamp.begin(), stamp.end(), 0);
            epoch = 1;
        }
    }

    bool HasCell(size_t index) const { return stamp[index] == epoch; }

    bool Occluded(float x, float y, float elementDepth, float radius,
                  uint64_t ignoredObjectKey = 0,
                  const std::vector<int>* ignoredPolygons = nullptr,
                  const std::vector<int>* coincidentIgnoredPolygons = nullptr) const {
        if (width <= 0 || height <= 0 || depth.empty()) {
            return false;
        }
        const float fx = (x - body.x) / cell;
        const float fy = (y - body.y) / cell;
        const int reach = std::max(0, static_cast<int>(std::ceil(radius / cell)));
        const int cx = static_cast<int>(std::floor(fx));
        const int cy = static_cast<int>(std::floor(fy));
        const float bias = MeshEditDepthBias(elementDepth);
        const float nearLimit = elementDepth - bias;
        const float equalLimit = elementDepth + bias;
        for (int iy = cy - reach; iy <= cy + reach; ++iy) {
            if (iy < 0 || iy >= height) {
                continue;
            }
            for (int ix = cx - reach; ix <= cx + reach; ++ix) {
                if (ix < 0 || ix >= width) {
                    continue;
                }
                const size_t index = static_cast<size_t>(iy) * static_cast<size_t>(width) +
                                     static_cast<size_t>(ix);
                if (!HasCell(index)) {
                    continue;
                }
                const float surfaceDepth = depth[index];
                const bool strictlyNearer = surfaceDepth < nearLimit;
                // Surfaces clearly behind the element cannot hide it. Anything
                // in front, or sharing its depth inside the tolerance band, is
                // an occluder unless it is one of the element's own faces.
                if (!strictlyNearer && surfaceDepth > equalLimit) {
                    continue;
                }
                if ((owner[index] >> 32) == (ignoredObjectKey >> 32)) {
                    const int polygon = static_cast<int>(owner[index] & 0xFFFFFFFFull);
                    if (ignoredPolygons != nullptr &&
                        std::find(ignoredPolygons->begin(), ignoredPolygons->end(), polygon) !=
                            ignoredPolygons->end()) {
                        continue;
                    }
                    // A polygon merely touching one endpoint may leave a
                    // single-pixel sliver along a silhouette. Such a sliver is
                    // not a real occluder for the wire that runs past it, but
                    // a face that is genuinely nearer still hides the wire.
                    if (!strictlyNearer && coincidentIgnoredPolygons != nullptr &&
                        std::find(coincidentIgnoredPolygons->begin(),
                                  coincidentIgnoredPolygons->end(), polygon) !=
                            coincidentIgnoredPolygons->end()) {
                        continue;
                    }
                }
                return true;
            }
        }
        return false;
    }
};

void MeshEditRasterizeDepth(MeshEditDepthMap& map, const Vec2& a, const Vec2& b,
                            const Vec2& c, float za, float zb, float zc, bool perspective,
                            uint64_t ownerKey, bool frontFacing) {
    if (map.width <= 0 || map.height <= 0) {
        return;
    }
    const auto local = [&](const Vec2& p) {
        return Vec2{(p.x - map.body.x) / map.cell, (p.y - map.body.y) / map.cell};
    };
    const Vec2 la = local(a);
    const Vec2 lb = local(b);
    const Vec2 lc = local(c);
    const float area = MeshEditScreenEdge(la, lb, lc);
    if (!std::isfinite(area) || std::fabs(area) < 1.0e-6f) {
        return;
    }
    // Clipping against the near plane can leave a vertex far outside the
    // viewport. Clamp in floating point before converting to int: converting
    // an out-of-range float to int is undefined behaviour.
    const float minLx = std::min({la.x, lb.x, lc.x});
    const float maxLx = std::max({la.x, lb.x, lc.x});
    const float minLy = std::min({la.y, lb.y, lc.y});
    const float maxLy = std::max({la.y, lb.y, lc.y});
    if (!std::isfinite(minLx) || !std::isfinite(maxLx) || !std::isfinite(minLy) ||
        !std::isfinite(maxLy)) {
        return;
    }
    const float firstX = std::max(0.0f, std::floor(minLx - 0.5f));
    const float lastX =
        std::min(static_cast<float>(map.width - 1), std::ceil(maxLx - 0.5f));
    const float firstY = std::max(0.0f, std::floor(minLy - 0.5f));
    const float lastY =
        std::min(static_cast<float>(map.height - 1), std::ceil(maxLy - 0.5f));
    if (!(firstX <= lastX) || !(firstY <= lastY)) {
        return;
    }
    const int minX = static_cast<int>(firstX);
    const int maxX = static_cast<int>(lastX);
    const int minY = static_cast<int>(firstY);
    const int maxY = static_cast<int>(lastY);
    if (minX > maxX || minY > maxY) {
        return;
    }
    const float inverseArea = 1.0f / area;
    for (int iy = minY; iy <= maxY; ++iy) {
        const float py = static_cast<float>(iy) + 0.5f;
        for (int ix = minX; ix <= maxX; ++ix) {
            const float px = static_cast<float>(ix) + 0.5f;
            const Vec2 p{px, py};
            float w0 = MeshEditScreenEdge(lb, lc, p) * inverseArea;
            float w1 = MeshEditScreenEdge(lc, la, p) * inverseArea;
            float w2 = MeshEditScreenEdge(la, lb, p) * inverseArea;
            // A tiny tolerance closes seams between triangles that share an
            // edge, so no background pixel leaks through a closed surface.
            if (w0 < -1.0e-4f || w1 < -1.0e-4f || w2 < -1.0e-4f) {
                continue;
            }
            w0 = std::max(w0, 0.0f);
            w1 = std::max(w1, 0.0f);
            w2 = std::max(w2, 0.0f);
            float z = 0.0f;
            if (perspective) {
                const float inverseZ = w0 / za + w1 / zb + w2 / zc;
                if (inverseZ <= 0.0f) {
                    continue;
                }
                z = 1.0f / inverseZ;
            } else {
                z = w0 * za + w1 * zb + w2 * zc;
            }
            const size_t index =
                static_cast<size_t>(iy) * static_cast<size_t>(map.width) +
                static_cast<size_t>(ix);
            if (map.stamp[index] != map.epoch) {
                map.stamp[index] = map.epoch;
                map.depth[index] = z;
                map.owner[index] = ownerKey;
                map.frontFacing[index] = frontFacing ? 1u : 0u;
                continue;
            }
            const float current = map.depth[index];
            const float tie = MeshEditDepthTieTolerance(current);
            const bool strictlyNearer = z < current - tie;
            const bool facingWinsTie = frontFacing && map.frontFacing[index] == 0 &&
                                       z <= current + tie;
            if (strictlyNearer || facingWinsTie) {
                map.depth[index] = z;
                map.owner[index] = ownerKey;
                map.frontFacing[index] = frontFacing ? 1u : 0u;
            }
        }
    }
}

// Software z-buffer for the shaded mesh surface. Faces are drawn into a
// colour buffer with a per-pixel depth test, then emitted as flat opaque runs.
// Painter's sorting of whole triangles cannot resolve faces whose depth ranges
// interleave (for example the inside walls and bottom of an open mesh seen
// through a removed face), so occlusion is decided per pixel here instead.
struct MeshEditSolidTriangle {
    Vec2 la{};
    Vec2 lb{};
    Vec2 lc{};
    Vec3 wa{};
    Vec3 wb{};
    Vec3 wc{};
    float inverseArea = 0.0f;
    float stepX0 = 0.0f;
    float stepX1 = 0.0f;
    float stepX2 = 0.0f;
    float za = 0.0f;
    float zb = 0.0f;
    float zc = 0.0f;
    float inverseZa = 0.0f;
    float inverseZb = 0.0f;
    float inverseZc = 0.0f;
    int minX = 0;
    int maxX = -1;
    int minY = 0;
    int maxY = -1;
    uint32_t surfaceId = 0;
    Color color{};
    Vec2 uva{};
    Vec2 uvb{};
    Vec2 uvc{};
    const SceneTexture* texture = nullptr;
    Vec3 albedoTint{1.0f, 1.0f, 1.0f};
    // Affine lighting of a textured pixel (already includes the selection
    // tint): final = MeshChannel(albedoByte / 255 * lightMul + lightAdd).
    // Folding it into the parallel raster pass avoids a second full-viewport
    // pass over every pixel after rasterisation.
    Vec3 lightMul{1.0f, 1.0f, 1.0f};
    Vec3 lightAdd{};
    bool uvRepeat = true;
    bool perspective = false;
    bool frontFacing = false;
    // Shade Smooth triangles interpolate the averaged outward vertex normals
    // and evaluate lighting per pixel. Flat triangles leave `smooth` false and
    // keep the pre-shaded polygon colour in `color`.
    bool smooth = false;
    Vec3 normalA{0.0f, 0.0f, 1.0f};
    Vec3 normalB{0.0f, 0.0f, 1.0f};
    Vec3 normalC{0.0f, 0.0f, 1.0f};
};

// Projects one clipped triangle into the solid renderer's logical grid and
// precomputes the row-invariant terms. Returns false for degenerate triangles
// or triangles completely outside the viewport.
bool MeshEditPrepareSolidTriangle(MeshEditSolidTriangle& out, int width, int height, float cell,
                                  const Rect& body, const Vec2& a, const Vec2& b, const Vec2& c,
                                  float za, float zb, float zc, bool perspective, Color color,
                                  const Vec3& wa, const Vec3& wb, const Vec3& wc,
                                  uint32_t surfaceId, bool frontFacing, const Vec2& uva,
                                  const Vec2& uvb, const Vec2& uvc,
                                  const SceneTexture* texture, const Vec3& albedoTint,
                                  bool uvRepeat, const Vec3& lightMul,
                                  const Vec3& lightAdd, const Vec3& normalA,
                                  const Vec3& normalB, const Vec3& normalC, bool smooth) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    const auto local = [&](const Vec2& p) {
        return Vec2{(p.x - body.x) / cell, (p.y - body.y) / cell};
    };
    const Vec2 la = local(a);
    const Vec2 lb = local(b);
    const Vec2 lc = local(c);
    const float area = MeshEditScreenEdge(la, lb, lc);
    if (!std::isfinite(area) || std::fabs(area) < 1.0e-6f) {
        return false;
    }
    // A clipped triangle may project far past the viewport. Clamp its
    // bounding box in floating point so the int conversions below stay
    // defined even for vertices almost on the near plane.
    const float minLx = std::min({la.x, lb.x, lc.x});
    const float maxLx = std::max({la.x, lb.x, lc.x});
    const float minLy = std::min({la.y, lb.y, lc.y});
    const float maxLy = std::max({la.y, lb.y, lc.y});
    if (!std::isfinite(minLx) || !std::isfinite(maxLx) || !std::isfinite(minLy) ||
        !std::isfinite(maxLy)) {
        return false;
    }
    const float firstX = std::max(0.0f, std::floor(minLx - 0.5f));
    const float lastX = std::min(static_cast<float>(width - 1), std::ceil(maxLx - 0.5f));
    const float firstY = std::max(0.0f, std::floor(minLy - 0.5f));
    const float lastY = std::min(static_cast<float>(height - 1), std::ceil(maxLy - 0.5f));
    if (!(firstX <= lastX) || !(firstY <= lastY)) {
        return false;
    }
    const int minX = static_cast<int>(firstX);
    const int maxX = static_cast<int>(lastX);
    const int minY = static_cast<int>(firstY);
    const int maxY = static_cast<int>(lastY);
    out.la = la;
    out.lb = lb;
    out.lc = lc;
    out.wa = wa;
    out.wb = wb;
    out.wc = wc;
    out.inverseArea = 1.0f / area;
    out.stepX0 = -(lc.y - lb.y) * out.inverseArea;
    out.stepX1 = -(la.y - lc.y) * out.inverseArea;
    out.stepX2 = -(lb.y - la.y) * out.inverseArea;
    out.za = za;
    out.zb = zb;
    out.zc = zc;
    out.inverseZa = 1.0f / za;
    out.inverseZb = 1.0f / zb;
    out.inverseZc = 1.0f / zc;
    out.minX = minX;
    out.maxX = maxX;
    out.minY = minY;
    out.maxY = maxY;
    out.surfaceId = surfaceId;
    out.color = color;
    out.uva = uva;
    out.uvb = uvb;
    out.uvc = uvc;
    out.texture = texture;
    out.albedoTint = albedoTint;
    out.lightMul = lightMul;
    out.lightAdd = lightAdd;
    out.uvRepeat = uvRepeat;
    out.perspective = perspective;
    out.frontFacing = frontFacing;
    out.smooth = smooth;
    out.normalA = normalA;
    out.normalB = normalB;
    out.normalC = normalC;
    return true;
}

// State the rasteriser needs for Shade Smooth pixels: the surface table built
// for this frame and the scene lights (empty when the neutral studio fallback
// is active). Only read when a triangle has `smooth` set.
struct MeshSmoothRasterContext {
    const std::vector<MeshShadedSurface>* surfaces = nullptr;
    const std::vector<MeshShadeLight>* lights = nullptr;
    Vec3 eye{};
    Vec3 orthoViewDirection{0.0f, 0.0f, -1.0f}; // from surface towards orthographic viewer
    bool perspective = false;
};

// Rasterises one prepared triangle into a single scanline. Rows never share
// pixels, so different rows (and chunks of rows) can run concurrently and
// still produce exactly the same buffer as the original top-to-bottom,
// triangle-ordered loop: every pixel sees the same triangles in the same order
// with the same incremental barycentric arithmetic.
template <bool TrackShadows>
void MeshEditRasterizeSolidRow(const MeshEditSolidTriangle& tri, int iy, int width,
                               float* depths, Color* colors, uint32_t* surfaceIds,
                               uint8_t* frontFaces, Vec3* worldPositions, Color* albedos,
                               Vec3* normals, const MeshSmoothRasterContext* smoothContext) {
    const float py = static_cast<float>(iy) + 0.5f;
    const Vec2 rowStart{static_cast<float>(tri.minX) + 0.5f, py};
    float w0 = MeshEditScreenEdge(tri.lb, tri.lc, rowStart) * tri.inverseArea;
    float w1 = MeshEditScreenEdge(tri.lc, tri.la, rowStart) * tri.inverseArea;
    float w2 = MeshEditScreenEdge(tri.la, tri.lb, rowStart) * tri.inverseArea;
    size_t index = static_cast<size_t>(iy) * static_cast<size_t>(width) +
                   static_cast<size_t>(tri.minX);
    for (int ix = tri.minX; ix <= tri.maxX;
         ++ix, ++index, w0 += tri.stepX0, w1 += tri.stepX1, w2 += tri.stepX2) {
        // Shared edges belong to both triangles; the depth test resolves
        // the overlap so neighbouring faces never leave a background seam.
        if (w0 < -1.0e-4f || w1 < -1.0e-4f || w2 < -1.0e-4f) {
            continue;
        }
        const float c0 = std::max(w0, 0.0f);
        const float c1 = std::max(w1, 0.0f);
        const float c2 = std::max(w2, 0.0f);
        float z = 0.0f;
        float a0 = 0.0f;
        float a1 = 0.0f;
        float a2 = 0.0f;
        if (tri.perspective) {
            a0 = c0 * tri.inverseZa;
            a1 = c1 * tri.inverseZb;
            a2 = c2 * tri.inverseZc;
            const float inverseZ = a0 + a1 + a2;
            if (inverseZ <= 0.0f) {
                continue;
            }
            z = 1.0f / inverseZ;
        } else {
            z = c0 * tri.za + c1 * tri.zb + c2 * tri.zc;
        }
        const float current = depths[index];
        bool replace = !std::isfinite(current);
        if (!replace) {
            // Resolve touching surfaces like a depth buffer with a small
            // slope-independent guard band: a camera-facing exterior face
            // wins an equal-depth tie, otherwise the first face stays.
            // Without this, a hidden inner wall that crosses an outer
            // face at a shallow angle wins stray pixels through float
            // round-off and shows up as dark dots along the intersection.
            const float tie = MeshEditDepthTieTolerance(current);
            replace = z < current - tie ||
                      (tri.frontFacing && frontFaces[index] == 0 && z <= current + tie);
        }
        if (replace) {
            depths[index] = z;
            Color written = tri.color;
            Vec3 pixelWorld{};
            if (tri.smooth || TrackShadows) {
                if (tri.perspective) {
                    // Perspective-correct world position for shading and rays.
                    pixelWorld = {(tri.wa.x * a0 + tri.wb.x * a1 + tri.wc.x * a2) * z,
                                  (tri.wa.y * a0 + tri.wb.y * a1 + tri.wc.y * a2) * z,
                                  (tri.wa.z * a0 + tri.wb.z * a1 + tri.wc.z * a2) * z};
                } else {
                    pixelWorld =
                        MeshAdd(MeshAdd(MeshScale(tri.wa, c0), MeshScale(tri.wb, c1)),
                                MeshScale(tri.wc, c2));
                }
                if constexpr (TrackShadows) {
                    worldPositions[index] = pixelWorld;
                }
            }
            if (tri.smooth && smoothContext != nullptr && smoothContext->surfaces != nullptr &&
                smoothContext->lights != nullptr && tri.surfaceId < smoothContext->surfaces->size()) {
                // Shade Smooth: the vertex normals are averaged across the
                // neighbouring faces and interpolated perspective-correctly,
                // then flipped for the two-sided inside view. Lighting and
                // texture sampling are evaluated for this pixel, so a sphere
                // gets a continuous highlight instead of one flat colour per
                // triangle.
                const MeshShadedSurface& surface =
                    (*smoothContext->surfaces)[static_cast<size_t>(tri.surfaceId)];
                Vec3 normal{};
                if (tri.perspective) {
                    normal = MeshAdd(MeshAdd(MeshScale(tri.normalA, a0), MeshScale(tri.normalB, a1)),
                                     MeshScale(tri.normalC, a2));
                } else {
                    normal = MeshAdd(MeshAdd(MeshScale(tri.normalA, c0), MeshScale(tri.normalB, c1)),
                                     MeshScale(tri.normalC, c2));
                }
                normal = MeshNormalize(normal);
                if (!tri.frontFacing) {
                    normal = MeshScale(normal, -1.0f);
                }
                if (MeshDot(normal, normal) < 0.5f) {
                    normal = MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                    if (!tri.frontFacing) {
                        normal = MeshScale(normal, -1.0f);
                    }
                }
                if (normals != nullptr) {
                    normals[index] = normal;
                }
                Vec3 albedo = surface.shade.base;
                if (tri.texture != nullptr) {
                    float u = 0.0f;
                    float v = 0.0f;
                    if (tri.perspective) {
                        u = (tri.uva.x * a0 + tri.uvb.x * a1 + tri.uvc.x * a2) * z;
                        v = (tri.uva.y * a0 + tri.uvb.y * a1 + tri.uvc.y * a2) * z;
                    } else {
                        u = tri.uva.x * c0 + tri.uvb.x * c1 + tri.uvc.x * c2;
                        v = tri.uva.y * c0 + tri.uvb.y * c1 + tri.uvc.y * c2;
                    }
                    const Vec3 sample = SampleSceneTexture(*tri.texture, u, v, tri.uvRepeat);
                    Color raw{};
                    raw.r = MeshChannel(sample.x * tri.albedoTint.x);
                    raw.g = MeshChannel(sample.y * tri.albedoTint.y);
                    raw.b = MeshChannel(sample.z * tri.albedoTint.z);
                    raw.a = 255;
                    if (albedos != nullptr) {
                        albedos[index] = raw;
                    }
                    albedo = {static_cast<float>(raw.r) / 255.0f,
                              static_cast<float>(raw.g) / 255.0f,
                              static_cast<float>(raw.b) / 255.0f};
                }
                const Vec3 viewDirection =
                    smoothContext->perspective
                        ? MeshNormalize(MeshSub(smoothContext->eye, pixelWorld))
                        : smoothContext->orthoViewDirection;
                written = EvaluateMeshSmoothSurfacePixel(surface, pixelWorld, normal, viewDirection,
                                                         albedo, nullptr, *smoothContext->lights);
            } else if (tri.texture != nullptr) {
                float u = 0.0f;
                float v = 0.0f;
                if (tri.perspective) {
                    u = (tri.uva.x * a0 + tri.uvb.x * a1 + tri.uvc.x * a2) * z;
                    v = (tri.uva.y * a0 + tri.uvb.y * a1 + tri.uvc.y * a2) * z;
                } else {
                    u = tri.uva.x * c0 + tri.uvb.x * c1 + tri.uvc.x * c2;
                    v = tri.uva.y * c0 + tri.uvb.y * c1 + tri.uvc.y * c2;
                }
                const Vec3 sample = SampleSceneTexture(*tri.texture, u, v, tri.uvRepeat);
                written.r = MeshChannel(sample.x * tri.albedoTint.x);
                written.g = MeshChannel(sample.y * tri.albedoTint.y);
                written.b = MeshChannel(sample.z * tri.albedoTint.z);
                written.a = 255;
                if (albedos != nullptr) {
                    albedos[index] = written;
                }
                // Apply this face's precomputed affine lighting while the
                // sampled bytes are still in registers. `written` above is
                // the raw tinted albedo kept for shadowed-pixel recomputation.
                const Color albedoBytes = written;
                written.r = MeshChannel(static_cast<float>(albedoBytes.r) / 255.0f *
                                            tri.lightMul.x + tri.lightAdd.x);
                written.g = MeshChannel(static_cast<float>(albedoBytes.g) / 255.0f *
                                            tri.lightMul.y + tri.lightAdd.y);
                written.b = MeshChannel(static_cast<float>(albedoBytes.b) / 255.0f *
                                            tri.lightMul.z + tri.lightAdd.z);
            }
            colors[index] = written;
            frontFaces[index] = tri.frontFacing ? 1u : 0u;
            surfaceIds[index] = tri.surfaceId;
        }
    }
}

void MeshEditClearSolidRows(std::vector<float>& depths, std::vector<Color>& colors,
                            std::vector<uint32_t>& surfaceIds, std::vector<uint8_t>& frontFaces,
                            int width, int yBegin, int yEnd, bool trackShadows) {
    const size_t rowBegin = static_cast<size_t>(yBegin) * static_cast<size_t>(width);
    const size_t rowEnd = static_cast<size_t>(yEnd) * static_cast<size_t>(width);
    std::fill(depths.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              depths.begin() + static_cast<std::ptrdiff_t>(rowEnd),
              std::numeric_limits<float>::infinity());
    std::fill(colors.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              colors.begin() + static_cast<std::ptrdiff_t>(rowEnd), Color{0, 0, 0, 0});
    std::fill(frontFaces.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              frontFaces.begin() + static_cast<std::ptrdiff_t>(rowEnd),
              static_cast<uint8_t>(0));
    std::fill(surfaceIds.begin() + static_cast<std::ptrdiff_t>(rowBegin),
              surfaceIds.begin() + static_cast<std::ptrdiff_t>(rowEnd), 0xFFFFFFFFu);
}

void MeshEditRasterizeSolidTriangles(std::vector<float>& depths, std::vector<Color>& colors,
                                     std::vector<uint32_t>& surfaceIds,
                                     std::vector<uint8_t>& frontFaces,
                                     std::vector<Vec3>& worldPositions,
                                     std::vector<Color>& albedos, Vec3* normals, int width,
                                     int height,
                                     const std::vector<MeshEditSolidTriangle>& triangles,
                                     bool trackShadows, bool parallel,
                                     const MeshSmoothRasterContext* smoothContext) {
    if (width <= 0 || height <= 0) {
        return;
    }
    const size_t cells = static_cast<size_t>(width) * static_cast<size_t>(height);
    depths.resize(cells);
    colors.resize(cells);
    frontFaces.resize(cells);
    surfaceIds.resize(cells);
    albedos.resize(cells);
    if (trackShadows) {
        worldPositions.resize(cells);
    }
    const auto rasterRows = [&](int yBegin, int yEnd) {
        for (int iy = yBegin; iy < yEnd; ++iy) {
            for (const MeshEditSolidTriangle& tri : triangles) {
                if (iy < tri.minY || iy > tri.maxY) {
                    continue;
                }
                if (trackShadows) {
                    MeshEditRasterizeSolidRow<true>(
                        tri, iy, width, depths.data(), colors.data(), surfaceIds.data(),
                        frontFaces.data(), worldPositions.data(), albedos.data(), normals,
                        smoothContext);
                } else {
                    MeshEditRasterizeSolidRow<false>(
                        tri, iy, width, depths.data(), colors.data(), surfaceIds.data(),
                        frontFaces.data(), nullptr, albedos.data(), normals, smoothContext);
                }
            }
        }
    };
    if (!parallel) {
        MeshEditClearSolidRows(depths, colors, surfaceIds, frontFaces, width, 0, height,
                               trackShadows);
        rasterRows(0, height);
        return;
    }
    // Dynamic row chunks keep every worker busy even when one part of the
    // viewport is covered by far more overlapping faces than another.
    constexpr int kRowsPerChunk = 8;
    std::atomic<int> nextRow{0};
    const auto worker = [&]() {
        for (;;) {
            const int yBegin = nextRow.fetch_add(kRowsPerChunk, std::memory_order_relaxed);
            if (yBegin >= height) {
                return;
            }
            const int yEnd = std::min(height, yBegin + kRowsPerChunk);
            MeshEditClearSolidRows(depths, colors, surfaceIds, frontFaces, width, yBegin, yEnd,
                                   trackShadows);
            rasterRows(yBegin, yEnd);
        }
    };
    GlobalSceneWorkerPool().Run(worker);
}

// Which polygons touch each edge / vertex of the edited mesh. The depth map
// uses it to ignore an element's own incident faces while still testing
// against every other surface.
struct MeshEditIncidence {
    std::vector<std::vector<int>> polygonsByEdge;
    std::vector<std::vector<int>> polygonsByVertex;
    // Every polygon containing either endpoint of an edge. These are ignored
    // only for coincident-depth ownership at silhouette slivers, never for a
    // face that is genuinely in front of the edge.
    std::vector<std::vector<int>> polygonsTouchingEdgeEnds;
};

MeshEditIncidence BuildMeshEditIncidence(const SceneMesh& mesh) {
    MeshEditIncidence incidence;
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
    incidence.polygonsByEdge.resize(edges.size());
    incidence.polygonsByVertex.resize(mesh.vertices.size());
    incidence.polygonsTouchingEdgeEnds.resize(edges.size());
    std::unordered_map<uint64_t, int> edgeLookup;
    edgeLookup.reserve(edges.size() * 2);
    for (size_t i = 0; i < edges.size(); ++i) {
        const uint64_t key = (static_cast<uint64_t>(edges[i].a) << 32) | edges[i].b;
        edgeLookup.emplace(key, static_cast<int>(i));
    }
    for (size_t p = 0; p < mesh.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = mesh.polygons[p];
        if (polygon.size() < 3) {
            continue;
        }
        bool valid = true;
        for (uint32_t corner : polygon) {
            if (corner >= mesh.vertices.size()) {
                valid = false;
                break;
            }
        }
        if (!valid) {
            continue;
        }
        for (size_t i = 0; i < polygon.size(); ++i) {
            const uint32_t a = polygon[i];
            const uint32_t b = polygon[(i + 1) % polygon.size()];
            incidence.polygonsByVertex[a].push_back(static_cast<int>(p));
            const uint32_t low = std::min(a, b);
            const uint32_t high = std::max(a, b);
            const auto found =
                edgeLookup.find((static_cast<uint64_t>(low) << 32) | high);
            if (low != high && found != edgeLookup.end()) {
                incidence.polygonsByEdge[static_cast<size_t>(found->second)].push_back(
                    static_cast<int>(p));
            }
        }
    }
    for (size_t i = 0; i < edges.size(); ++i) {
        std::vector<int>& touching = incidence.polygonsTouchingEdgeEnds[i];
        if (edges[i].a < incidence.polygonsByVertex.size()) {
            touching.insert(touching.end(), incidence.polygonsByVertex[edges[i].a].begin(),
                            incidence.polygonsByVertex[edges[i].a].end());
        }
        if (edges[i].b < incidence.polygonsByVertex.size()) {
            touching.insert(touching.end(), incidence.polygonsByVertex[edges[i].b].begin(),
                            incidence.polygonsByVertex[edges[i].b].end());
        }
        std::sort(touching.begin(), touching.end());
        touching.erase(std::unique(touching.begin(), touching.end()), touching.end());
    }
    return incidence;
}

uint64_t MeshEditObjectKey(int objectId) {
    return static_cast<uint64_t>(static_cast<uint32_t>(objectId)) << 32;
}

// Owner renderer of every polygon, derived once per object from the face lists
// stored inside the renderers. Unlisted polygons fall back to the first.
std::vector<int> BuildFaceRendererOwners(const SceneObject& object) {
    if (!object.mesh.has_value() || object.meshRenderers.empty()) {
        return {};
    }
    const size_t polygonCount = object.mesh->polygons.size();
    std::vector<int> owners(polygonCount, 0);
    std::vector<bool> claimed(polygonCount, false);
    for (size_t r = 0; r < object.meshRenderers.size(); ++r) {
        for (uint32_t face : object.meshRenderers[r].faces) {
            if (face < polygonCount && !claimed[face]) {
                claimed[face] = true;
                owners[face] = static_cast<int>(r);
            }
        }
    }
    return owners;
}

void BuildMeshEditDepthMapInto(MeshEditDepthMap& map, const SceneDocument& doc,
                               int editObjectId, const SceneViewState& view, const Rect& body,
                               float cell) {
    map.Reset(body, cell);
    if (map.width <= 0 || map.height <= 0) {
        return;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(view, body);
    for (const SceneObject& object : doc.Objects()) {
        if (!object.mesh.has_value()) {
            continue;
        }
        const bool editing = editObjectId >= 0 && editObjectId == object.id;
        const bool rendered = SceneObjectHasEnabledMeshRenderer(object);
        if (!editing && !rendered) {
            continue;
        }
        const SceneMesh& mesh = *object.mesh;
        const Mat4 world = doc.WorldMatrix(object.id);
        const float determinantSign = MeshDet3(world) < 0.0f ? -1.0f : 1.0f;
        for (size_t p = 0; p < mesh.polygons.size(); ++p) {
            // Each polygon is rasterised separately so its pixels carry the
            // owning face id for the incidence-aware occlusion test and for
            // visible-only Edit Mode face fills.
            const std::vector<uint32_t>& polygon = mesh.polygons[p];
            if (polygon.size() < 3) {
                continue;
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= mesh.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }
            // Surfaces are two-sided, exactly like the shaded renderer: an
            // open mesh still draws the inside of its remaining faces. Every
            // face therefore contributes to the depth map (nearest surface
            // wins), and the map owns exactly the pixels each face draws.
            const std::vector<uint32_t> triangles =
                SceneMeshTriangulatePolygon(mesh.vertices, polygon);
            if (triangles.empty()) {
                continue;
            }
            // Geometric facing of the whole polygon, matching the shaded
            // surface. At an equal depth the exterior side owns the pixel, so
            // the hidden reverse side of a dent or folded face cannot steal it.
            Vec3 rawNormal{};
            Vec3 centroid{};
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                const Vec3 a = MeshTransformPoint(world, mesh.vertices[polygon[corner]]);
                const Vec3 b =
                    MeshTransformPoint(world, mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
                rawNormal.x += (a.y - b.y) * (a.z + b.z);
                rawNormal.y += (a.z - b.z) * (a.x + b.x);
                rawNormal.z += (a.x - b.x) * (a.y + b.y);
                centroid = MeshAdd(centroid, a);
            }
            const Vec3 outwardNormal = MeshNormalize(MeshScale(rawNormal, determinantSign));
            centroid = MeshScale(centroid, 1.0f / static_cast<float>(polygon.size()));
            const Vec3 viewDirection =
                camera.perspective ? MeshNormalize(MeshSub(camera.eye, centroid))
                                   : MeshScale(camera.forward, -1.0f);
            const bool frontFacing = MeshDot(outwardNormal, viewDirection) > 0.0001f;
            const uint64_t ownerKey = MeshEditObjectKey(object.id) | static_cast<uint32_t>(p);
            for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                const Vec3 wa = MeshTransformPoint(world, mesh.vertices[triangles[t]]);
                const Vec3 wb = MeshTransformPoint(world, mesh.vertices[triangles[t + 1]]);
                const Vec3 wc = MeshTransformPoint(world, mesh.vertices[triangles[t + 2]]);
                SceneClippedVertex clipped[4];
                const int count = SceneClipTriangleNear(camera, wa, wb, wc, clipped);
                for (int k = 1; k + 1 < count; ++k) {
                    const SceneClippedVertex& a = clipped[0];
                    const SceneClippedVertex& b = clipped[k];
                    const SceneClippedVertex& c = clipped[k + 1];
                    MeshEditRasterizeDepth(map, MeshProjectCamera(camera, a.camera),
                                           MeshProjectCamera(camera, b.camera),
                                           MeshProjectCamera(camera, c.camera), a.camera.z,
                                           b.camera.z, c.camera.z, camera.perspective, ownerKey,
                                           frontFacing);
                }
            }
        }
    }
}

bool MeshEditProjectSegment(const MeshEditCamera& camera, const Vec3& a, const Vec3& b,
                            Vec2& outA, Vec2& outB, float& depthA, float& depthB) {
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
    depthA = ca.z;
    depthB = cb.z;
    return true;
}

float MeshEditDepthAlong(float depthA, float depthB, float t, bool perspective) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (perspective) {
        const float inverse = (1.0f - t) / depthA + t / depthB;
        return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
    }
    return depthA + (depthB - depthA) * t;
}

// Returns the screen-space parameter ranges [t0, t1] along a -> b where the
// segment is in front of every rendered surface.
std::vector<std::pair<float, float>> MeshEditVisibleSpans(
    const MeshEditDepthMap& map, const MeshEditCamera& camera, const Vec2& a, const Vec2& b,
    float depthA, float depthB, uint64_t ignoredObjectKey,
    const std::vector<int>& ignoredPolygons,
    const std::vector<int>& coincidentIgnoredPolygons) {
    std::vector<std::pair<float, float>> spans;
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    const float step = std::max(0.75f, map.cell * 0.5f);
    const int samples = std::max(1, static_cast<int>(std::ceil(length / step)));
    const float radius = map.cell;
    bool inSpan = false;
    int spanStart = 0;
    for (int i = 0; i <= samples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(samples);
        const Vec2 p{a.x + dx * t, a.y + dy * t};
        const float z = MeshEditDepthAlong(depthA, depthB, t, camera.perspective);
        const bool visible = !map.Occluded(p.x, p.y, z, radius, ignoredObjectKey,
                                           &ignoredPolygons, &coincidentIgnoredPolygons);
        if (visible && !inSpan) {
            inSpan = true;
            spanStart = i;
        } else if (!visible && inSpan) {
            inSpan = false;
            const float t0 = static_cast<float>(spanStart) / static_cast<float>(samples);
            const float t1 = static_cast<float>(i - 1) / static_cast<float>(samples);
            spans.emplace_back(t0, t1);
        }
    }
    if (inSpan) {
        const float t0 = static_cast<float>(spanStart) / static_cast<float>(samples);
        spans.emplace_back(t0, 1.0f);
    }
    return spans;
}

struct MeshEditVertexView {
    std::vector<Vec2> screen;
    std::vector<float> depth;
    std::vector<bool> projected;
    // Surface visibility plus occlusion by a nearer vertex marker.
    std::vector<bool> visible;
};

MeshEditVertexView BuildMeshEditVertexView(const SceneMesh& mesh, const Mat4& world,
                                           const MeshEditCamera& camera,
                                           const MeshEditDepthMap& map,
                                           float closerVertexRadius,
                                           const MeshEditIncidence& incidence,
                                           uint64_t objectKey) {
    MeshEditVertexView view;
    const size_t count = mesh.vertices.size();
    view.screen.resize(count);
    view.depth.assign(count, 0.0f);
    view.projected.assign(count, false);
    view.visible.assign(count, false);
    for (size_t i = 0; i < count; ++i) {
        const Vec3 position = MeshTransformPoint(world, mesh.vertices[i]);
        float depth = 0.0f;
        if (!MeshProjectWorld(camera, position, view.screen[i], &depth)) {
            continue;
        }
        view.projected[i] = true;
        view.depth[i] = depth;
        // A vertex sitting on a visible surface shares that surface's depth;
        // one behind the surface is rejected by the depth comparison.
        view.visible[i] =
            !map.Occluded(view.screen[i].x, view.screen[i].y, depth, map.cell, objectKey,
                          &incidence.polygonsByVertex[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        if (!view.visible[i]) {
            continue;
        }
        for (size_t j = 0; j < count; ++j) {
            if (j == i || !view.visible[j]) {
                continue;
            }
            if (view.depth[j] >= view.depth[i] - MeshEditDepthBias(view.depth[i])) {
                continue;
            }
            const float dx = view.screen[i].x - view.screen[j].x;
            const float dy = view.screen[i].y - view.screen[j].y;
            if (dx * dx + dy * dy <= closerVertexRadius * closerVertexRadius) {
                view.visible[i] = false;
                break;
            }
        }
    }
    return view;
}

float MeshEditTriangleDepthAt(const Vec2& a, const Vec2& b, const Vec2& c, float za,
                              float zb, float zc, const Vec2& p, bool perspective) {
    const float area = MeshEditScreenEdge(a, b, c);
    if (std::fabs(area) < 1.0e-6f) {
        return std::numeric_limits<float>::max();
    }
    float w0 = MeshEditScreenEdge(b, c, p) / area;
    float w1 = MeshEditScreenEdge(c, a, p) / area;
    float w2 = MeshEditScreenEdge(a, b, p) / area;
    w0 = std::max(w0, 0.0f);
    w1 = std::max(w1, 0.0f);
    w2 = std::max(w2, 0.0f);
    if (perspective) {
        const float inverse = w0 / za + w1 / zb + w2 / zc;
        return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
    }
    return w0 * za + w1 * zb + w2 * zc;
}

size_t EditElementCount(const SceneMesh& mesh, SceneMeshSelectMode mode) {
    switch (mode) {
    case SceneMeshSelectMode::Vertex:
        return mesh.vertices.size();
    case SceneMeshSelectMode::Edge:
        return SceneMeshEdges(mesh).size();
    case SceneMeshSelectMode::Face:
        return mesh.polygons.size();
    }
    return 0;
}

const char* SelectModeName(SceneMeshSelectMode mode) {
    switch (mode) {
    case SceneMeshSelectMode::Vertex:
        return "顶点";
    case SceneMeshSelectMode::Edge:
        return "边";
    case SceneMeshSelectMode::Face:
        return "面";
    }
    return "顶点";
}

// ---------------------------------------------------------------------------
// Blender-style Extrude Region
//
// Face selection duplicates the selected polygon region along its averaged
// normal and builds side walls on the region boundary. Edges extrude into
// quads and single vertices extrude into wire edges. The original geometry
// stays in place and the newly created elements become the selection; the
// caller then runs the usual modal move (mouse, numeric input, X/Y/Z axes).
// ---------------------------------------------------------------------------

enum class MeshExtrudeKind {
    Face,
    Edge,
    Vertex,
};

struct MeshExtrudeBuild {
    bool ok = false;
    MeshExtrudeKind kind = MeshExtrudeKind::Vertex;
    int count = 0;
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
    std::set<int> selection;
    std::vector<int> movedVertices;
    Vec3 worldNormal{};
};

uint64_t MeshEdgeKey(uint32_t a, uint32_t b) {
    const uint32_t low = std::min(a, b);
    const uint32_t high = std::max(a, b);
    return (static_cast<uint64_t>(low) << 32) | high;
}

Vec3 MeshPolygonNormalLocal(const std::vector<Vec3>& vertices,
                            const std::vector<uint32_t>& polygon) {
    Vec3 normal{};
    const size_t count = polygon.size();
    for (size_t i = 0; i < count; ++i) {
        const Vec3& current = vertices[polygon[i]];
        const Vec3& next = vertices[polygon[(i + 1) % count]];
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    return normal;
}

Vec3 MeshTransformDirection(const Mat4& matrix, const Vec3& v) {
    return {matrix.m[0][0] * v.x + matrix.m[0][1] * v.y + matrix.m[0][2] * v.z,
            matrix.m[1][0] * v.x + matrix.m[1][1] * v.y + matrix.m[1][2] * v.z,
            matrix.m[2][0] * v.x + matrix.m[2][1] * v.y + matrix.m[2][2] * v.z};
}

Vec3 MeshExtrudeFallbackNormal(const Mat4& world) {
    Vec3 up = MeshNormalize(MeshTransformDirection(world, Vec3{0.0f, 0.0f, 1.0f}));
    if (MeshDot(up, up) < 0.5f) {
        up = Vec3{0.0f, 0.0f, 1.0f};
    }
    return up;
}

void MeshAssignNewPolygonToRenderer(std::vector<SceneMeshRenderer>& renderers, int rendererIndex,
                                    uint32_t polygonIndex) {
    if (renderers.empty()) {
        return;
    }
    const int index =
        std::clamp(rendererIndex, 0, static_cast<int>(renderers.size()) - 1);
    std::vector<uint32_t>& faces = renderers[static_cast<size_t>(index)].faces;
    if (std::find(faces.begin(), faces.end(), polygonIndex) == faces.end()) {
        faces.push_back(polygonIndex);
        std::sort(faces.begin(), faces.end());
    }
}

MeshExtrudeBuild BuildMeshExtrude(const SceneObject& object, SceneMeshSelectMode mode,
                                  const std::set<int>& selected, const Mat4& world) {
    MeshExtrudeBuild result;
    if (!object.mesh.has_value()) {
        return result;
    }
    const SceneMesh& old = *object.mesh;
    result.mesh = old;
    SceneMeshEnsureUVs(result.mesh);
    result.renderers = object.meshRenderers;
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    const auto ownerOf = [&owners](size_t polygon) {
        return polygon < owners.size() ? owners[polygon] : 0;
    };
    const auto finishNormal = [&](const Vec3& accumulated) {
        Vec3 normal = MeshNormalize(accumulated);
        result.worldNormal =
            MeshDot(normal, normal) < 0.5f ? MeshExtrudeFallbackNormal(world) : normal;
    };

    if (mode == SceneMeshSelectMode::Face) {
        std::vector<size_t> faces;
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < old.polygons.size() &&
                old.polygons[static_cast<size_t>(index)].size() >= 3) {
                faces.push_back(static_cast<size_t>(index));
            }
        }
        if (faces.empty()) {
            return result;
        }
        std::unordered_map<uint32_t, uint32_t> duplicate;
        std::vector<uint32_t> newVertices;
        Vec3 normal{};
        for (size_t p : faces) {
            const std::vector<uint32_t>& polygon = old.polygons[p];
            normal = MeshAdd(
                normal, MeshTransformDirection(world, MeshPolygonNormalLocal(old.vertices,
                                                                            polygon)));
            for (uint32_t corner : polygon) {
                if (corner >= old.vertices.size() || duplicate.count(corner) > 0) {
                    continue;
                }
                const uint32_t created = static_cast<uint32_t>(result.mesh.vertices.size());
                duplicate.emplace(corner, created);
                result.mesh.vertices.push_back(old.vertices[corner]);
                newVertices.push_back(created);
            }
        }
        finishNormal(normal);
        // Count how many selected polygons use each border edge. An edge used
        // once is on the region boundary (or the open border of the mesh) and
        // receives a side wall; an edge shared by two selected polygons is an
        // interior hinge and stays welded.
        std::unordered_map<uint64_t, int> edgeUse;
        for (size_t p : faces) {
            const std::vector<uint32_t>& polygon = old.polygons[p];
            for (size_t i = 0; i < polygon.size(); ++i) {
                ++edgeUse[MeshEdgeKey(polygon[i], polygon[(i + 1) % polygon.size()])];
            }
        }
        size_t boundaryEdges = 0;
        for (const auto& entry : edgeUse) {
            if (entry.second == 1) {
                ++boundaryEdges;
            }
        }
        std::vector<size_t> newFaceIndices;
        if (boundaryEdges == 0) {
            // A closed shell (the whole cube, for example) has no border to
            // grow walls from: the original faces stay as the base shell and
            // the duplicated faces form the new extruded shell.
            for (size_t p : faces) {
                std::vector<uint32_t> polygon;
                polygon.reserve(old.polygons[p].size());
                for (uint32_t corner : old.polygons[p]) {
                    polygon.push_back(duplicate[corner]);
                }
                const size_t appended = result.mesh.polygons.size();
                result.mesh.polygons.push_back(std::move(polygon));
                result.mesh.polygonUVs.push_back(result.mesh.polygonUVs[p]);
                MeshAssignNewPolygonToRenderer(result.renderers, ownerOf(p),
                                               static_cast<uint32_t>(appended));
                newFaceIndices.push_back(appended);
            }
        } else {
            // The extruded copy takes over the selected face slots so face
            // materials / renderer assignments follow the moving region.
            for (size_t p : faces) {
                std::vector<uint32_t>& polygon = result.mesh.polygons[p];
                for (uint32_t& corner : polygon) {
                    corner = duplicate[corner];
                }
                newFaceIndices.push_back(p);
            }
            for (size_t p : faces) {
                const std::vector<uint32_t>& polygon = old.polygons[p];
                const int owner = ownerOf(p);
                for (size_t i = 0; i < polygon.size(); ++i) {
                    const uint32_t a = polygon[i];
                    const uint32_t b = polygon[(i + 1) % polygon.size()];
                    if (a >= old.vertices.size() || b >= old.vertices.size() ||
                        edgeUse[MeshEdgeKey(a, b)] != 1) {
                        continue;
                    }
                    // Winding matches the source polygon, so the wall faces
                    // outward exactly like Blender's extruded side quads.
                    std::vector<uint32_t> wall{a, b, duplicate[b], duplicate[a]};
                    const uint32_t appended =
                        static_cast<uint32_t>(result.mesh.polygons.size());
                    const std::vector<uint32_t> wallCopy = wall;
                    result.mesh.polygons.push_back(std::move(wall));
                    result.mesh.polygonUVs.push_back(
                        SceneMeshDefaultFaceUVs(result.mesh.vertices, wallCopy));
                    MeshAssignNewPolygonToRenderer(result.renderers, owner, appended);
                }
            }
        }
        result.movedVertices.assign(newVertices.begin(), newVertices.end());
        if (mode == SceneMeshSelectMode::Vertex) {
            for (uint32_t vertex : newVertices) {
                result.selection.insert(static_cast<int>(vertex));
            }
        } else {
            for (size_t index : newFaceIndices) {
                result.selection.insert(static_cast<int>(index));
            }
        }
        result.kind = MeshExtrudeKind::Face;
        result.count = static_cast<int>(faces.size());
        result.ok = true;
        return result;
    }

    if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(old);
        std::vector<size_t> chosen;
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                chosen.push_back(static_cast<size_t>(index));
            }
        }
        if (chosen.empty()) {
            return result;
        }
        std::unordered_map<uint32_t, uint32_t> duplicate;
        auto duplicateVertex = [&](uint32_t vertex) {
            const auto found = duplicate.find(vertex);
            if (found != duplicate.end()) {
                return found->second;
            }
            const uint32_t created = static_cast<uint32_t>(result.mesh.vertices.size());
            duplicate.emplace(vertex, created);
            result.mesh.vertices.push_back(old.vertices[vertex]);
            return created;
        };
        Vec3 normal{};
        std::vector<std::pair<uint32_t, uint32_t>> topEdges;
        for (size_t edgeIndex : chosen) {
            const SceneMeshEdge& edge = edges[edgeIndex];
            if (edge.a >= old.vertices.size() || edge.b >= old.vertices.size()) {
                continue;
            }
            // Recover the direction the adjacent polygon walks along this
            // edge so the new quad inherits its outward winding.
            uint32_t a = edge.a;
            uint32_t b = edge.b;
            int owner = 0;
            int orientedPolygon = -1;
            for (size_t p = 0; p < old.polygons.size() && orientedPolygon < 0; ++p) {
                const std::vector<uint32_t>& polygon = old.polygons[p];
                if (polygon.size() < 3) {
                    continue;
                }
                for (size_t i = 0; i < polygon.size(); ++i) {
                    const uint32_t x = polygon[i];
                    const uint32_t y = polygon[(i + 1) % polygon.size()];
                    if ((x == edge.a && y == edge.b) || (x == edge.b && y == edge.a)) {
                        a = x;
                        b = y;
                        owner = ownerOf(p);
                        orientedPolygon = static_cast<int>(p);
                        break;
                    }
                }
            }
            if (orientedPolygon >= 0) {
                normal = MeshAdd(
                    normal, MeshTransformDirection(
                                world, MeshPolygonNormalLocal(
                                           old.vertices,
                                           old.polygons[static_cast<size_t>(orientedPolygon)])));
            }
            const uint32_t newA = duplicateVertex(a);
            const uint32_t newB = duplicateVertex(b);
            std::vector<uint32_t> quad{a, b, newB, newA};
            const uint32_t appended = static_cast<uint32_t>(result.mesh.polygons.size());
            const std::vector<uint32_t> quadCopy = quad;
            result.mesh.polygons.push_back(std::move(quad));
            result.mesh.polygonUVs.push_back(
                SceneMeshDefaultFaceUVs(result.mesh.vertices, quadCopy));
            MeshAssignNewPolygonToRenderer(result.renderers, owner, appended);
            topEdges.emplace_back(newA, newB);
        }
        if (topEdges.empty()) {
            return result;
        }
        finishNormal(normal);
        const std::vector<SceneMeshEdge> grown = SceneMeshEdges(result.mesh);
        for (const auto& top : topEdges) {
            const uint64_t key = MeshEdgeKey(top.first, top.second);
            for (size_t i = 0; i < grown.size(); ++i) {
                if (MeshEdgeKey(grown[i].a, grown[i].b) == key) {
                    result.selection.insert(static_cast<int>(i));
                    break;
                }
            }
        }
        for (const auto& entry : duplicate) {
            result.movedVertices.push_back(static_cast<int>(entry.second));
        }
        std::sort(result.movedVertices.begin(), result.movedVertices.end());
        result.kind = MeshExtrudeKind::Edge;
        result.count = static_cast<int>(topEdges.size());
        result.ok = !result.movedVertices.empty();
        return result;
    }

    // Vertex select: a complete face whose every corner is selected extrudes
    // as a solid face region (Blender flushes such a selection to the region).
    std::vector<size_t> completeFaces;
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        if (polygon.size() < 3) {
            continue;
        }
        bool all = true;
        for (uint32_t corner : polygon) {
            if (corner >= old.vertices.size() || selected.count(static_cast<int>(corner)) == 0) {
                all = false;
                break;
            }
        }
        if (all) {
            completeFaces.push_back(p);
        }
    }
    if (!completeFaces.empty()) {
        std::set<int> faceSelection;
        for (size_t p : completeFaces) {
            faceSelection.insert(static_cast<int>(p));
        }
        MeshExtrudeBuild faceResult =
            BuildMeshExtrude(object, SceneMeshSelectMode::Face, faceSelection, world);
        if (faceResult.ok) {
            // Back in Vertex select the freshly extruded corners stay selected.
            faceResult.selection.clear();
            for (int vertex : faceResult.movedVertices) {
                faceResult.selection.insert(vertex);
            }
        }
        return faceResult;
    }

    // Partial selections extrude as wire geometry: each selected vertex is
    // duplicated and joined to its original, and edges between two selected
    // vertices are duplicated as well.
    std::vector<uint32_t> selectedVertices;
    for (int index : selected) {
        if (index >= 0 && static_cast<size_t>(index) < old.vertices.size()) {
            selectedVertices.push_back(static_cast<uint32_t>(index));
        }
    }
    if (selectedVertices.empty()) {
        return result;
    }
    std::unordered_map<uint32_t, uint32_t> duplicate;
    Vec3 normal{};
    for (uint32_t vertex : selectedVertices) {
        const uint32_t created = static_cast<uint32_t>(result.mesh.vertices.size());
        duplicate.emplace(vertex, created);
        result.mesh.vertices.push_back(old.vertices[vertex]);
        result.movedVertices.push_back(static_cast<int>(created));
    }
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        if (polygon.size() < 3) {
            continue;
        }
        bool touches = false;
        for (uint32_t corner : polygon) {
            if (duplicate.count(corner) > 0) {
                touches = true;
                break;
            }
        }
        if (touches) {
            normal = MeshAdd(
                normal, MeshTransformDirection(world, MeshPolygonNormalLocal(old.vertices,
                                                                            polygon)));
        }
    }
    finishNormal(normal);
    for (uint32_t vertex : selectedVertices) {
        const uint32_t created = duplicate[vertex];
        result.mesh.wireEdges.push_back({std::min(vertex, created), std::max(vertex, created)});
    }
    for (const SceneMeshEdge& edge : SceneMeshEdges(old)) {
        const auto a = duplicate.find(edge.a);
        const auto b = duplicate.find(edge.b);
        if (a == duplicate.end() || b == duplicate.end() || a->second == b->second) {
            continue;
        }
        result.mesh.wireEdges.push_back(
            {std::min(a->second, b->second), std::max(a->second, b->second)});
    }
    for (uint32_t vertex : selectedVertices) {
        result.selection.insert(static_cast<int>(duplicate[vertex]));
    }
    result.kind = MeshExtrudeKind::Vertex;
    result.count = static_cast<int>(selectedVertices.size());
    result.ok = true;
    return result;
}

// ---------------------------------------------------------------------------
// Blender-style Subdivide
//
// The chosen edges are split into cuts + 1 segments. Unselected faces that
// share a split edge receive the new boundary vertices as n-gons, so the mesh
// stays watertight; fully split quads become a grid, triangles a barycentric
// grid, and larger n-gons a fan around their centre. Positions and UVs are
// interpolated linearly, renderer ownership is inherited from the source face,
// and the caller chooses which resulting elements stay selected.
// ---------------------------------------------------------------------------

struct MeshSubdivideBuild {
    bool ok = false;
    int cuts = 0;
    int splitEdgeCount = 0;
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
    std::set<int> selection;
};

MeshSubdivideBuild BuildMeshSubdivide(const SceneObject& object, SceneMeshSelectMode mode,
                                      const std::set<int>& selected, int requestedCuts) {
    MeshSubdivideBuild result;
    if (!object.mesh.has_value()) {
        return result;
    }
    const int cuts = std::max(requestedCuts, kSceneMeshSubdivideMinCuts);
    const int segments = cuts + 1;
    SceneMesh old = *object.mesh;
    SceneMeshEnsureUVs(old);
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    const auto ownerOf = [&owners](size_t polygon) {
        return polygon < owners.size() ? owners[polygon] : 0;
    };
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(old);

    std::set<uint64_t> selectedEdges;
    std::set<uint32_t> selectedVertices;
    std::set<size_t> selectedFaces;
    const auto addEdge = [&selectedEdges](uint32_t a, uint32_t b, size_t vertexCount) {
        if (a != b && a < vertexCount && b < vertexCount) {
            selectedEdges.insert(MeshEdgeKey(a, b));
        }
    };
    if (mode == SceneMeshSelectMode::Edge) {
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                const SceneMeshEdge& edge = edges[static_cast<size_t>(index)];
                addEdge(edge.a, edge.b, old.vertices.size());
            }
        }
    } else if (mode == SceneMeshSelectMode::Face) {
        for (int index : selected) {
            if (index < 0 || static_cast<size_t>(index) >= old.polygons.size()) {
                continue;
            }
            const std::vector<uint32_t>& polygon = old.polygons[static_cast<size_t>(index)];
            if (polygon.size() < 3) {
                continue;
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= old.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }
            for (size_t i = 0; i < polygon.size(); ++i) {
                addEdge(polygon[i], polygon[(i + 1) % polygon.size()], old.vertices.size());
            }
            selectedFaces.insert(static_cast<size_t>(index));
        }
    } else {
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < old.vertices.size()) {
                selectedVertices.insert(static_cast<uint32_t>(index));
            }
        }
        // Vertex select flushes to an edge only when both endpoints are
        // selected, matching selection conversion and Blender's edit mesh.
        for (const SceneMeshEdge& edge : edges) {
            if (selectedVertices.count(edge.a) > 0 && selectedVertices.count(edge.b) > 0) {
                addEdge(edge.a, edge.b, old.vertices.size());
            }
        }
    }
    if (selectedEdges.empty()) {
        return result;
    }

    SceneMesh next;
    next.smoothShading = old.smoothShading;
    next.vertices = old.vertices;

    // Every selected edge starts with the requested CUTS interior stations.
    // Later a full face with uneven boundary chains may add extra stations on
    // its sparser chains so its quad / triangle grid conforms; those stations
    // live in the same per-edge list, so neighbouring faces pick them up too.
    struct EdgeStation {
        float t = 0.0f; // along the edge from its lower vertex index to the higher one
        uint32_t vertex = 0;
    };
    std::map<uint64_t, std::vector<EdgeStation>> stationsByEdge;
    for (uint64_t key : selectedEdges) {
        const uint32_t low = static_cast<uint32_t>(key >> 32);
        const uint32_t high = static_cast<uint32_t>(key & 0xFFFFFFFFu);
        std::vector<EdgeStation> stations;
        stations.reserve(static_cast<size_t>(cuts));
        for (int k = 1; k <= cuts; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(segments);
            const Vec3 position =
                MeshAdd(MeshScale(old.vertices[low], 1.0f - t),
                        MeshScale(old.vertices[high], t));
            const uint32_t vertex = static_cast<uint32_t>(next.vertices.size());
            next.vertices.push_back(position);
            stations.push_back({t, vertex});
        }
        stationsByEdge.emplace(key, std::move(stations));
    }
    const auto vectorLength = [](const Vec3& v) { return std::sqrt(MeshDot(v, v)); };
    const auto lerpUV = [](const Vec2& a, const Vec2& b, float t) {
        return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
    };
    const auto faceUV = [&old](size_t p, size_t corner) {
        if (p < old.polygonUVs.size() && corner < old.polygonUVs[p].size()) {
            return old.polygonUVs[p][corner];
        }
        return Vec2{};
    };
    const auto addInteriorVertex = [&next](const Vec3& position, const Vec2&) {
        const uint32_t index = static_cast<uint32_t>(next.vertices.size());
        next.vertices.push_back(position);
        return index;
    };

    std::vector<std::vector<uint32_t>> oldToNewFaces(old.polygons.size());
    std::vector<int> newFaceOwners;
    const auto appendFace = [&](std::vector<uint32_t> polygon, std::vector<Vec2> uvs,
                                size_t source) {
        const uint32_t index = static_cast<uint32_t>(next.polygons.size());
        next.polygons.push_back(std::move(polygon));
        next.polygonUVs.push_back(std::move(uvs));
        newFaceOwners.push_back(ownerOf(source));
        oldToNewFaces[source].push_back(index);
    };

    // A chain station is one vertex along a face's boundary between two real
    // geometric corners: an old polygon vertex or a (cut / extra) station that
    // lies inside one original polygon edge.
    struct ChainStation {
        float t = 0.0f; // cumulative chord-length fraction from the chain's start corner
        uint32_t vertex = 0;
        Vec2 uv{};
    };
    struct ChainInterval {
        size_t segment = 0; // index of the old polygon edge (segment -> segment + 1)
        float local0 = 0.0f;
        float local1 = 1.0f;
    };
    struct Chain {
        std::vector<ChainStation> stations;
        std::vector<ChainInterval> intervals; // stations.size() - 1 entries
        float length = 1.0f;
    };
    struct Centre {
        Vec3 position{};
        Vec2 uv{};
        bool ok = false;
    };

    const auto buildChain = [&](size_t p, size_t startIdx, size_t endIdx) {
        Chain chain;
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        float total = 0.0f;
        {
            size_t index = startIdx;
            do {
                const size_t nextIndex = (index + 1) % n;
                total += vectorLength(
                    MeshSub(old.vertices[polygon[nextIndex]], old.vertices[polygon[index]]));
                index = nextIndex;
            } while (index != endIdx);
        }
        chain.length = total > 1.0e-12f ? total : 1.0e-12f;
        float cumulative = 0.0f;
        size_t index = startIdx;
        chain.stations.push_back({0.0f, polygon[startIdx], faceUV(p, startIdx)});
        while (index != endIdx) {
            const size_t nextIndex = (index + 1) % n;
            const uint32_t a = polygon[index];
            const uint32_t b = polygon[nextIndex];
            const float segmentLength =
                vectorLength(MeshSub(old.vertices[b], old.vertices[a]));
            const Vec2 ua = faceUV(p, index);
            const Vec2 ub = faceUV(p, nextIndex);
            float previousLocal = 0.0f;
            const auto addInterior = [&](float local, uint32_t vertex) {
                if (local <= previousLocal + 1.0e-6f || local >= 1.0f - 1.0e-6f) {
                    return;
                }
                chain.intervals.push_back({index, previousLocal, local});
                chain.stations.push_back(
                    {(cumulative + local * segmentLength) / chain.length, vertex,
                     lerpUV(ua, ub, local)});
                previousLocal = local;
            };
            if (a != b) {
                const auto found = stationsByEdge.find(MeshEdgeKey(a, b));
                if (found != stationsByEdge.end()) {
                    if (a < b) {
                        for (const EdgeStation& station : found->second) {
                            addInterior(station.t, station.vertex);
                        }
                    } else {
                        for (auto it = found->second.rbegin();
                             it != found->second.rend(); ++it) {
                            addInterior(1.0f - it->t, it->vertex);
                        }
                    }
                }
            }
            chain.intervals.push_back({index, previousLocal, 1.0f});
            cumulative += segmentLength;
            chain.stations.push_back(
                {cumulative / chain.length, b, ub});
            index = nextIndex;
        }
        return chain;
    };

    // A vertex whose adjacent edges continue in the same direction is not a
    // real corner. A quad that had one side subdivided into many points is
    // still a quad; treating those extra points as corners is what used to
    // fan the face into thin sliver polygons.
    const auto isCollinearCorner = [&](const std::vector<uint32_t>& polygon, size_t i) {
        const size_t n = polygon.size();
        const Vec3& point = old.vertices[polygon[i]];
        const Vec3& before = old.vertices[polygon[(i + n - 1) % n]];
        const Vec3& after = old.vertices[polygon[(i + 1) % n]];
        const Vec3 incoming = MeshSub(point, before);
        const Vec3 outgoing = MeshSub(after, point);
        const float inLength = vectorLength(incoming);
        const float outLength = vectorLength(outgoing);
        if (inLength <= 1.0e-7f || outLength <= 1.0e-7f) {
            return true;
        }
        const float crossLength = vectorLength(MeshCross(incoming, outgoing));
        return crossLength <= 1.0e-5f * inLength * outLength &&
               MeshDot(incoming, outgoing) > 0.0f;
    };

    const auto splitLongestInterval = [&](Chain& chain, size_t p) {
        size_t best = chain.intervals.size();
        float bestWidth = 0.0f;
        for (size_t i = 0; i < chain.intervals.size() && i + 1 < chain.stations.size(); ++i) {
            const ChainInterval& interval = chain.intervals[i];
            if (interval.local1 - interval.local0 <= 1.0e-6f) {
                continue;
            }
            const size_t n = old.polygons[p].size();
            if (old.polygons[p][interval.segment] ==
                old.polygons[p][(interval.segment + 1) % n]) {
                continue;
            }
            const float width = chain.stations[i + 1].t - chain.stations[i].t;
            if (width > bestWidth + 1.0e-12f) {
                bestWidth = width;
                best = i;
            }
        }
        if (best >= chain.intervals.size()) {
            return false;
        }
        const ChainInterval interval = chain.intervals[best];
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        const uint32_t a = polygon[interval.segment];
        const uint32_t b = polygon[(interval.segment + 1) % n];
        const float localMid = 0.5f * (interval.local0 + interval.local1);
        const float tMid = 0.5f * (chain.stations[best].t + chain.stations[best + 1].t);
        const Vec3 position = MeshAdd(MeshScale(old.vertices[a], 1.0f - localMid),
                                      MeshScale(old.vertices[b], localMid));
        const Vec2 uv = lerpUV(faceUV(p, interval.segment),
                               faceUV(p, (interval.segment + 1) % n), localMid);
        const uint32_t vertex = static_cast<uint32_t>(next.vertices.size());
        next.vertices.push_back(position);

        // Publish the new station on the old polygon edge so every adjacent
        // face receives the same boundary vertex and the mesh stays watertight.
        std::vector<EdgeStation>& list = stationsByEdge[MeshEdgeKey(a, b)];
        const float edgeT = a < b ? localMid : 1.0f - localMid;
        const auto insertAt = std::lower_bound(
            list.begin(), list.end(), edgeT,
            [](const EdgeStation& station, float value) { return station.t < value; });
        list.insert(insertAt, EdgeStation{edgeT, vertex});

        chain.stations.insert(chain.stations.begin() + static_cast<std::ptrdiff_t>(best + 1),
                              ChainStation{tMid, vertex, uv});
        chain.intervals[best].local1 = localMid;
        chain.intervals.insert(
            chain.intervals.begin() + static_cast<std::ptrdiff_t>(best + 1),
            ChainInterval{interval.segment, localMid, interval.local1});
        return true;
    };
    const auto growChain = [&](Chain& chain, size_t p, int targetSegments) {
        while (static_cast<int>(chain.stations.size()) - 1 < targetSegments) {
            if (!splitLongestInterval(chain, p)) {
                break;
            }
        }
    };

    // Pass A: detect geometric corners and grow uneven boundary chains. A
    // topological quad with m / k stations on its horizontal chains and
    // r / l on the vertical ones becomes max(m,k) x max(r,l) quads; triangles
    // equalize all three chains the same way. Extra stations on an edge are
    // visible to every later face (and to the loop builder for unselected
    // neighbours), so no T-junctions are introduced.
    struct GridPlan {
        int kind = 0; // 0 = general fill, 4 = quad grid, 3 = triangle grid
        int nu = 0;
        int nv = 0;
        std::vector<size_t> corners;
    };
    std::vector<bool> faceValid(old.polygons.size(), false);
    std::vector<bool> faceFull(old.polygons.size(), false);
    std::vector<GridPlan> plans(old.polygons.size());

    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        bool valid = polygon.size() >= 3;
        if (valid) {
            for (uint32_t corner : polygon) {
                if (corner >= old.vertices.size()) {
                    valid = false;
                    break;
                }
            }
        }
        faceValid[p] = valid;
        if (!valid) {
            continue;
        }
        bool full = true;
        for (size_t i = 0; i < polygon.size(); ++i) {
            const uint32_t a = polygon[i];
            const uint32_t b = polygon[(i + 1) % polygon.size()];
            if (a == b || selectedEdges.count(MeshEdgeKey(a, b)) == 0) {
                full = false;
                break;
            }
        }
        faceFull[p] = full;
        if (!full) {
            continue;
        }
        GridPlan plan;
        for (size_t i = 0; i < polygon.size(); ++i) {
            if (!isCollinearCorner(polygon, i)) {
                plan.corners.push_back(i);
            }
        }
        if (plan.corners.size() == 4) {
            plan.kind = 4;
            Chain chains[4];
            for (size_t k = 0; k < 4; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 4]);
            }
            plan.nu = std::max(static_cast<int>(chains[0].stations.size()) - 1,
                               static_cast<int>(chains[2].stations.size()) - 1);
            plan.nv = std::max(static_cast<int>(chains[1].stations.size()) - 1,
                               static_cast<int>(chains[3].stations.size()) - 1);
            growChain(chains[0], p, plan.nu);
            growChain(chains[2], p, plan.nu);
            growChain(chains[1], p, plan.nv);
            growChain(chains[3], p, plan.nv);
        } else if (plan.corners.size() == 3) {
            plan.kind = 3;
            Chain chains[3];
            for (size_t k = 0; k < 3; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 3]);
            }
            plan.nu = 0;
            for (int k = 0; k < 3; ++k) {
                plan.nu = std::max(plan.nu,
                                   static_cast<int>(chains[k].stations.size()) - 1);
            }
            for (int k = 0; k < 3; ++k) {
                growChain(chains[k], p, plan.nu);
            }
        }
        plans[p] = std::move(plan);
    }

    const auto ringForFace = [&](size_t p) {
        std::vector<ChainStation> ring;
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        for (size_t i = 0; i < n; ++i) {
            const uint32_t a = polygon[i];
            const uint32_t b = polygon[(i + 1) % n];
            const Vec2 ua = faceUV(p, i);
            const Vec2 ub = faceUV(p, (i + 1) % n);
            ring.push_back({0.0f, a, ua});
            if (a == b) {
                continue;
            }
            const auto found = stationsByEdge.find(MeshEdgeKey(a, b));
            if (found == stationsByEdge.end()) {
                continue;
            }
            if (a < b) {
                for (const EdgeStation& station : found->second) {
                    if (station.t <= 1.0e-7f || station.t >= 1.0f - 1.0e-7f) {
                        continue;
                    }
                    ring.push_back({0.0f, station.vertex, lerpUV(ua, ub, station.t)});
                }
            } else {
                for (auto it = found->second.rbegin(); it != found->second.rend(); ++it) {
                    const float local = 1.0f - it->t;
                    if (local <= 1.0e-7f || local >= 1.0f - 1.0e-7f) {
                        continue;
                    }
                    ring.push_back({0.0f, it->vertex, lerpUV(ua, ub, local)});
                }
            }
        }
        return ring;
    };
    const auto cleanRing = [](std::vector<ChainStation> ring) {
        std::vector<ChainStation> cleaned;
        cleaned.reserve(ring.size());
        for (const ChainStation& station : ring) {
            if (cleaned.empty() || cleaned.back().vertex != station.vertex) {
                cleaned.push_back(station);
            }
        }
        if (cleaned.size() > 1 && cleaned.front().vertex == cleaned.back().vertex) {
            cleaned.pop_back();
        }
        return cleaned;
    };
    const auto ringNormal = [&](const std::vector<ChainStation>& ring) {
        Vec3 normal{};
        for (size_t i = 1; i + 1 < ring.size(); ++i) {
            normal = MeshAdd(
                normal, MeshCross(MeshSub(next.vertices[ring[i].vertex],
                                          next.vertices[ring[0].vertex]),
                                  MeshSub(next.vertices[ring[i + 1].vertex],
                                          next.vertices[ring[0].vertex])));
        }
        return normal;
    };
    const auto ringIsConvex = [&](const std::vector<ChainStation>& ring) {
        if (ring.size() < 3) {
            return false;
        }
        const Vec3 normal = ringNormal(ring);
        const float normalLength = vectorLength(normal);
        if (normalLength <= 1.0e-14f) {
            return false;
        }
        const size_t n = ring.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec3& prev = next.vertices[ring[(i + n - 1) % n].vertex];
            const Vec3& cur = next.vertices[ring[i].vertex];
            const Vec3& nextPoint = next.vertices[ring[(i + 1) % n].vertex];
            const Vec3 incoming = MeshSub(cur, prev);
            const Vec3 outgoing = MeshSub(nextPoint, cur);
            const float inLength = vectorLength(incoming);
            const float outLength = vectorLength(outgoing);
            if (inLength <= 1.0e-9f || outLength <= 1.0e-9f) {
                continue;
            }
            const float turn = MeshDot(MeshCross(incoming, outgoing), normal);
            if (turn < -1.0e-6f * inLength * outLength * normalLength) {
                return false;
            }
        }
        return true;
    };
    const auto ringCentre = [&](const std::vector<ChainStation>& ring) {
        Centre centre;
        if (ring.size() < 3) {
            return centre;
        }
        const Vec3 origin = next.vertices[ring[0].vertex];
        const Vec3 normal = ringNormal(ring);
        if (vectorLength(normal) <= 1.0e-16f) {
            return centre;
        }
        double totalWeight = 0.0;
        Vec3 positionSum{};
        double uvX = 0.0;
        double uvY = 0.0;
        for (size_t i = 1; i + 1 < ring.size(); ++i) {
            const Vec3& a = next.vertices[ring[i].vertex];
            const Vec3& b = next.vertices[ring[i + 1].vertex];
            const double weight =
                static_cast<double>(MeshDot(MeshCross(MeshSub(a, origin), MeshSub(b, origin)),
                                            normal));
            positionSum = MeshAdd(
                positionSum,
                MeshScale(MeshAdd(MeshAdd(origin, a), b), static_cast<float>(weight / 3.0)));
            uvX += weight * (ring[0].uv.x + ring[i].uv.x + ring[i + 1].uv.x) / 3.0;
            uvY += weight * (ring[0].uv.y + ring[i].uv.y + ring[i + 1].uv.y) / 3.0;
            totalWeight += weight;
        }
        if (std::fabs(totalWeight) <= 1.0e-24) {
            return centre;
        }
        centre.position = MeshScale(positionSum, static_cast<float>(1.0 / totalWeight));
        centre.uv = {static_cast<float>(uvX / totalWeight),
                     static_cast<float>(uvY / totalWeight)};
        centre.ok = true;
        return centre;
    };

    // Clean fallback for a full face that cannot use its planned grid: one
    // polygon per real corner chain around the area centroid. Convex faces
    // never overlap; concave faces use ear clipping below instead.
    const auto appendCornerFan = [&](size_t p, const std::vector<ChainStation>& ring) {
        if (ring.size() < 3) {
            return;
        }
        const Centre centre = ringCentre(ring);
        if (!centre.ok) {
            return;
        }
        const uint32_t centreVertex = addInteriorVertex(centre.position, centre.uv);
        std::vector<size_t> cornerIndices = plans[p].corners;
        if (cornerIndices.size() < 3) {
            cornerIndices.clear();
            for (size_t i = 0; i < old.polygons[p].size(); ++i) {
                cornerIndices.push_back(i);
            }
        }
        const std::vector<uint32_t>& polygon = old.polygons[p];
        const size_t n = polygon.size();
        for (size_t k = 0; k < cornerIndices.size(); ++k) {
            const size_t start = cornerIndices[k];
            const size_t end = cornerIndices[(k + 1) % cornerIndices.size()];
            std::vector<uint32_t> sector;
            std::vector<Vec2> uvs;
            size_t index = start;
            sector.push_back(polygon[index]);
            uvs.push_back(faceUV(p, index));
            do {
                const size_t nextIndex = (index + 1) % n;
                const uint32_t a = polygon[index];
                const uint32_t b = polygon[nextIndex];
                const Vec2 ua = faceUV(p, index);
                const Vec2 ub = faceUV(p, nextIndex);
                if (a != b) {
                    const auto found = stationsByEdge.find(MeshEdgeKey(a, b));
                    if (found != stationsByEdge.end()) {
                        if (a < b) {
                            for (const EdgeStation& station : found->second) {
                                if (station.t <= 1.0e-7f || station.t >= 1.0f - 1.0e-7f) {
                                    continue;
                                }
                                sector.push_back(station.vertex);
                                uvs.push_back(lerpUV(ua, ub, station.t));
                            }
                        } else {
                            for (auto it = found->second.rbegin();
                                 it != found->second.rend(); ++it) {
                                const float local = 1.0f - it->t;
                                if (local <= 1.0e-7f || local >= 1.0f - 1.0e-7f) {
                                    continue;
                                }
                                sector.push_back(it->vertex);
                                uvs.push_back(lerpUV(ua, ub, local));
                            }
                        }
                    }
                }
                sector.push_back(b);
                uvs.push_back(ub);
                index = nextIndex;
            } while (index != end);
            sector.push_back(centreVertex);
            uvs.push_back(centre.uv);
            if (sector.size() >= 3) {
                appendFace(std::move(sector), std::move(uvs), p);
            }
        }
    };

    // Ear clipping on the best-fit plane: a topologically clean triangulation
    // of any simple (including concave) boundary, using every boundary vertex
    // and adding no new boundary points. Degenerate collinear ears are skipped.
    const auto appendEarClipped = [&](size_t p, const std::vector<ChainStation>& ring) {
        const size_t count = ring.size();
        if (count < 3) {
            return;
        }
        Vec3 newell{};
        for (size_t i = 0; i < count; ++i) {
            const Vec3& a = next.vertices[ring[i].vertex];
            const Vec3& b = next.vertices[ring[(i + 1) % count].vertex];
            newell.x += (a.y - b.y) * (a.z + b.z);
            newell.y += (a.z - b.z) * (a.x + b.x);
            newell.z += (a.x - b.x) * (a.y + b.y);
        }
        const float normalLength = vectorLength(newell);
        if (normalLength <= 1.0e-16f) {
            return;
        }
        const Vec3 normal = MeshScale(newell, 1.0f / normalLength);
        Vec3 uAxis{};
        for (size_t i = 0; i < count; ++i) {
            const Vec3 edge = MeshSub(next.vertices[ring[(i + 1) % count].vertex],
                                      next.vertices[ring[i].vertex]);
            const float length = vectorLength(edge);
            if (length > 1.0e-9f) {
                uAxis = MeshScale(edge, 1.0f / length);
                break;
            }
        }
        if (MeshDot(uAxis, uAxis) <= 0.5f) {
            return;
        }
        const Vec3 vAxis = MeshCross(normal, uAxis);
        const Vec3 origin = next.vertices[ring[0].vertex];
        std::vector<Vec2> points(count);
        float minX = 1.0e30f;
        float maxX = -1.0e30f;
        float minY = 1.0e30f;
        float maxY = -1.0e30f;
        for (size_t i = 0; i < count; ++i) {
            const Vec3 rel = MeshSub(next.vertices[ring[i].vertex], origin);
            points[i] = {MeshDot(rel, uAxis), MeshDot(rel, vAxis)};
            minX = std::min(minX, points[i].x);
            maxX = std::max(maxX, points[i].x);
            minY = std::min(minY, points[i].y);
            maxY = std::max(maxY, points[i].y);
        }
        const float span = std::max(maxX - minX, maxY - minY);
        const float epsilon = std::max(1.0e-7f, span * 1.0e-6f);
        const float areaEpsilon = epsilon * epsilon;
        const auto cross2 = [](const Vec2& a, const Vec2& b, const Vec2& c) {
            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        };
        const auto insideTriangle = [&](const Vec2& q, const Vec2& a, const Vec2& b,
                                        const Vec2& c) {
            return cross2(a, b, q) >= -epsilon && cross2(b, c, q) >= -epsilon &&
                   cross2(c, a, q) >= -epsilon;
        };
        std::vector<size_t> alive(count);
        for (size_t i = 0; i < count; ++i) {
            alive[i] = i;
        }
        // Newell's normal agrees with the ring's winding, so the projected
        // polygon is counter-clockwise; reverse only if rounding says otherwise.
        double signedArea = 0.0;
        for (size_t i = 0; i < count; ++i) {
            const Vec2& a = points[i];
            const Vec2& b = points[(i + 1) % count];
            signedArea += static_cast<double>(a.x) * b.y - static_cast<double>(a.y) * b.x;
        }
        if (signedArea < 0.0) {
            std::reverse(alive.begin(), alive.end());
        }
        const auto emitTriangle = [&](size_t ia, size_t ib, size_t ic) {
            if (cross2(points[ia], points[ib], points[ic]) <= areaEpsilon) {
                return;
            }
            appendFace({ring[ia].vertex, ring[ib].vertex, ring[ic].vertex},
                       {ring[ia].uv, ring[ib].uv, ring[ic].uv}, p);
        };
        while (alive.size() > 3) {
            bool clipped = false;
            for (size_t k = 0; k < alive.size(); ++k) {
                const size_t ia = alive[(k + alive.size() - 1) % alive.size()];
                const size_t ib = alive[k];
                const size_t ic = alive[(k + 1) % alive.size()];
                if (cross2(points[ia], points[ib], points[ic]) <= areaEpsilon) {
                    continue;
                }
                bool contains = false;
                for (size_t other : alive) {
                    if (other == ia || other == ib || other == ic) {
                        continue;
                    }
                    if (insideTriangle(points[other], points[ia], points[ib], points[ic])) {
                        contains = true;
                        break;
                    }
                }
                if (contains) {
                    continue;
                }
                emitTriangle(ia, ib, ic);
                alive.erase(alive.begin() + static_cast<std::ptrdiff_t>(k));
                clipped = true;
                break;
            }
            if (!clipped) {
                break;
            }
        }
        if (alive.size() == 3) {
            emitTriangle(alive[0], alive[1], alive[2]);
        } else {
            // Last-resort fan for a numerically stubborn residue. Only
            // non-degenerate triangles are emitted.
            for (size_t i = 1; i + 1 < alive.size(); ++i) {
                emitTriangle(alive[0], alive[i], alive[i + 1]);
            }
        }
    };

    for (size_t p = 0; p < old.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = old.polygons[p];
        if (!faceValid[p]) {
            std::vector<Vec2> uvs;
            uvs.reserve(polygon.size());
            for (size_t i = 0; i < polygon.size(); ++i) {
                uvs.push_back(faceUV(p, i));
            }
            appendFace(polygon, std::move(uvs), p);
            continue;
        }
        if (!faceFull[p]) {
            // Unselected faces keep their polygon but absorb every cut / extra
            // station on a selected border edge, in edge order.
            const std::vector<ChainStation> ring = ringForFace(p);
            std::vector<uint32_t> loop;
            std::vector<Vec2> loopUVs;
            loop.reserve(ring.size());
            loopUVs.reserve(ring.size());
            for (const ChainStation& station : ring) {
                loop.push_back(station.vertex);
                loopUVs.push_back(station.uv);
            }
            appendFace(std::move(loop), std::move(loopUVs), p);
            continue;
        }

        const GridPlan& plan = plans[p];
        if (plan.kind == 4) {
            Chain chains[4];
            for (size_t k = 0; k < 4; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 4]);
            }
            const int nu = plan.nu;
            const int nv = plan.nv;
            const bool conforming =
                static_cast<int>(chains[0].stations.size()) == nu + 1 &&
                static_cast<int>(chains[2].stations.size()) == nu + 1 &&
                static_cast<int>(chains[1].stations.size()) == nv + 1 &&
                static_cast<int>(chains[3].stations.size()) == nv + 1 && nu > 0 &&
                nv > 0;
            if (conforming) {
                const size_t columns = static_cast<size_t>(nu + 1);
                const size_t rows = static_cast<size_t>(nv + 1);
                std::vector<uint32_t> grid(columns * rows, 0);
                std::vector<Vec2> gridUV(columns * rows);
                const auto slot = [columns](int u, int v) {
                    return static_cast<size_t>(v) * columns + static_cast<size_t>(u);
                };
                const auto setSlot = [&](int u, int v, const ChainStation& station) {
                    grid[slot(u, v)] = station.vertex;
                    gridUV[slot(u, v)] = station.uv;
                };
                for (int u = 0; u <= nu; ++u) {
                    setSlot(u, 0, chains[0].stations[static_cast<size_t>(u)]);
                    setSlot(u, nv, chains[2].stations[static_cast<size_t>(nu - u)]);
                }
                for (int v = 0; v <= nv; ++v) {
                    setSlot(nu, v, chains[1].stations[static_cast<size_t>(v)]);
                    setSlot(0, v, chains[3].stations[static_cast<size_t>(nv - v)]);
                }
                const Vec3 corners[4] = {
                    old.vertices[polygon[plan.corners[0]]],
                    old.vertices[polygon[plan.corners[1]]],
                    old.vertices[polygon[plan.corners[2]]],
                    old.vertices[polygon[plan.corners[3]]],
                };
                const Vec2 cornerUVs[4] = {
                    faceUV(p, plan.corners[0]), faceUV(p, plan.corners[1]),
                    faceUV(p, plan.corners[2]), faceUV(p, plan.corners[3]),
                };
                // Interior grid lines use the average normalized position of
                // the two opposite boundary stations, so every row / column
                // connects matching stations even when an edge was grown by
                // midpoint bisection and its spacing is not uniform.
                std::vector<float> uParam(static_cast<size_t>(nu) + 1);
                std::vector<float> vParam(static_cast<size_t>(nv) + 1);
                for (int u = 0; u <= nu; ++u) {
                    const float top = chains[0].stations[static_cast<size_t>(u)].t;
                    const float bottom =
                        1.0f - chains[2].stations[static_cast<size_t>(nu - u)].t;
                    uParam[static_cast<size_t>(u)] = 0.5f * (top + bottom);
                }
                for (int v = 0; v <= nv; ++v) {
                    const float right = chains[1].stations[static_cast<size_t>(v)].t;
                    const float left =
                        1.0f - chains[3].stations[static_cast<size_t>(nv - v)].t;
                    vParam[static_cast<size_t>(v)] = 0.5f * (right + left);
                }
                for (int v = 1; v < nv; ++v) {
                    const float fv = vParam[static_cast<size_t>(v)];
                    for (int u = 1; u < nu; ++u) {
                        const float fu = uParam[static_cast<size_t>(u)];
                        const float w0 = (1.0f - fu) * (1.0f - fv);
                        const float w1 = fu * (1.0f - fv);
                        const float w2 = fu * fv;
                        const float w3 = (1.0f - fu) * fv;
                        const Vec3 position = MeshAdd(
                            MeshAdd(MeshScale(corners[0], w0), MeshScale(corners[1], w1)),
                            MeshAdd(MeshScale(corners[2], w2), MeshScale(corners[3], w3)));
                        const Vec2 uv{
                            cornerUVs[0].x * w0 + cornerUVs[1].x * w1 +
                                cornerUVs[2].x * w2 + cornerUVs[3].x * w3,
                            cornerUVs[0].y * w0 + cornerUVs[1].y * w1 +
                                cornerUVs[2].y * w2 + cornerUVs[3].y * w3,
                        };
                        grid[slot(u, v)] = addInteriorVertex(position, uv);
                        gridUV[slot(u, v)] = uv;
                    }
                }
                for (int v = 0; v < nv; ++v) {
                    for (int u = 0; u < nu; ++u) {
                        const size_t a = slot(u, v);
                        const size_t b = slot(u + 1, v);
                        const size_t c = slot(u + 1, v + 1);
                        const size_t d = slot(u, v + 1);
                        appendFace({grid[a], grid[b], grid[c], grid[d]},
                                   {gridUV[a], gridUV[b], gridUV[c], gridUV[d]}, p);
                    }
                }
                continue;
            }
        } else if (plan.kind == 3) {
            Chain chains[3];
            for (size_t k = 0; k < 3; ++k) {
                chains[k] = buildChain(p, plan.corners[k], plan.corners[(k + 1) % 3]);
            }
            const int n = plan.nu;
            const bool conforming =
                n > 0 && static_cast<int>(chains[0].stations.size()) == n + 1 &&
                static_cast<int>(chains[1].stations.size()) == n + 1 &&
                static_cast<int>(chains[2].stations.size()) == n + 1;
            if (conforming) {
                const size_t stride = static_cast<size_t>(n + 1);
                std::vector<uint32_t> triangleGrid(stride * stride, 0);
                std::vector<Vec2> triangleUV(stride * stride);
                const auto atSlot = [stride](int i, int j) {
                    return static_cast<size_t>(j) * stride + static_cast<size_t>(i);
                };
                for (int i = 0; i <= n; ++i) {
                    const ChainStation& station = chains[0].stations[static_cast<size_t>(i)];
                    triangleGrid[atSlot(i, 0)] = station.vertex;
                    triangleUV[atSlot(i, 0)] = station.uv;
                }
                for (int j = 0; j <= n; ++j) {
                    const ChainStation& station = chains[1].stations[static_cast<size_t>(j)];
                    triangleGrid[atSlot(n - j, j)] = station.vertex;
                    triangleUV[atSlot(n - j, j)] = station.uv;
                }
                for (int k = 0; k <= n; ++k) {
                    const ChainStation& station = chains[2].stations[static_cast<size_t>(k)];
                    triangleGrid[atSlot(0, n - k)] = station.vertex;
                    triangleUV[atSlot(0, n - k)] = station.uv;
                }
                const Vec3 corners[3] = {
                    old.vertices[polygon[plan.corners[0]]],
                    old.vertices[polygon[plan.corners[1]]],
                    old.vertices[polygon[plan.corners[2]]],
                };
                const Vec2 cornerUVs[3] = {
                    faceUV(p, plan.corners[0]), faceUV(p, plan.corners[1]),
                    faceUV(p, plan.corners[2]),
                };
                for (int j = 1; j < n; ++j) {
                    for (int i = 1; i + j < n; ++i) {
                        const float w1 = static_cast<float>(i) / static_cast<float>(n);
                        const float w2 = static_cast<float>(j) / static_cast<float>(n);
                        const float w0 = 1.0f - w1 - w2;
                        const Vec3 position = MeshAdd(
                            MeshAdd(MeshScale(corners[0], w0), MeshScale(corners[1], w1)),
                            MeshScale(corners[2], w2));
                        const Vec2 uv{cornerUVs[0].x * w0 + cornerUVs[1].x * w1 +
                                          cornerUVs[2].x * w2,
                                      cornerUVs[0].y * w0 + cornerUVs[1].y * w1 +
                                          cornerUVs[2].y * w2};
                        const size_t slotIndex = atSlot(i, j);
                        triangleGrid[slotIndex] = addInteriorVertex(position, uv);
                        triangleUV[slotIndex] = uv;
                    }
                }
                const auto at = [&](int i, int j) {
                    return triangleGrid[atSlot(i, j)];
                };
                const auto uvAt = [&](int i, int j) {
                    return triangleUV[atSlot(i, j)];
                };
                for (int j = 0; j < n; ++j) {
                    for (int i = 0; i + j < n; ++i) {
                        appendFace({at(i, j), at(i + 1, j), at(i, j + 1)},
                                   {uvAt(i, j), uvAt(i + 1, j), uvAt(i, j + 1)}, p);
                    }
                }
                for (int j = 1; j < n; ++j) {
                    for (int i = 1; i + j <= n; ++i) {
                        appendFace({at(i, j), at(i - 1, j), at(i, j - 1)},
                                   {uvAt(i, j), uvAt(i - 1, j), uvAt(i, j - 1)}, p);
                    }
                }
                continue;
            }
        }

        // General full-face fill (n-gons, or a planned grid that another
        // face's propagated stations made non-conforming): convex faces fan
        // from their area centroid per real corner chain; concave faces are
        // ear-clipped, so the result stays non-overlapping and watertight.
        const std::vector<ChainStation> ring = cleanRing(ringForFace(p));
        if (ring.size() < 3) {
            continue;
        }
        if (ringIsConvex(ring)) {
            appendCornerFan(p, ring);
        } else {
            appendEarClipped(p, ring);
        }
    }

    // Split wire-only edges too; all other wire edges survive untouched.
    for (const SceneMeshEdge& wire : old.wireEdges) {
        if (wire.a >= old.vertices.size() || wire.b >= old.vertices.size() ||
            wire.a == wire.b) {
            continue;
        }
        const uint64_t key = MeshEdgeKey(wire.a, wire.b);
        if (selectedEdges.count(key) == 0) {
            next.wireEdges.push_back({std::min(wire.a, wire.b), std::max(wire.a, wire.b)});
            continue;
        }
        std::vector<uint32_t> chain{wire.a};
        const auto found = stationsByEdge.find(key);
        if (found != stationsByEdge.end()) {
            if (wire.a < wire.b) {
                for (const EdgeStation& station : found->second) {
                    chain.push_back(station.vertex);
                }
            } else {
                for (auto it = found->second.rbegin(); it != found->second.rend(); ++it) {
                    chain.push_back(it->vertex);
                }
            }
        }
        chain.push_back(wire.b);
        for (size_t i = 0; i + 1 < chain.size(); ++i) {
            next.wireEdges.push_back(
                {std::min(chain[i], chain[i + 1]), std::max(chain[i], chain[i + 1])});
        }
    }

    result.renderers = object.meshRenderers;
    if (!result.renderers.empty()) {
        std::vector<std::vector<uint32_t>> owned(result.renderers.size());
        for (size_t face = 0; face < newFaceOwners.size(); ++face) {
            const int owner = std::clamp(newFaceOwners[face], 0,
                                         static_cast<int>(result.renderers.size()) - 1);
            owned[static_cast<size_t>(owner)].push_back(static_cast<uint32_t>(face));
        }
        for (size_t r = 0; r < result.renderers.size(); ++r) {
            result.renderers[r].faces = std::move(owned[r]);
        }
    }

    if (mode == SceneMeshSelectMode::Face) {
        for (size_t face : selectedFaces) {
            for (uint32_t created : oldToNewFaces[face]) {
                result.selection.insert(static_cast<int>(created));
            }
        }
    } else if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> grown = SceneMeshEdges(next);
        std::map<uint64_t, int> edgeIndex;
        for (size_t i = 0; i < grown.size(); ++i) {
            edgeIndex.emplace(MeshEdgeKey(grown[i].a, grown[i].b), static_cast<int>(i));
        }
        for (uint64_t key : selectedEdges) {
            const uint32_t low = static_cast<uint32_t>(key >> 32);
            const uint32_t high = static_cast<uint32_t>(key & 0xFFFFFFFFu);
            std::vector<uint32_t> chain{low};
            const auto found = stationsByEdge.find(key);
            if (found != stationsByEdge.end()) {
                for (const EdgeStation& station : found->second) {
                    chain.push_back(station.vertex);
                }
            }
            chain.push_back(high);
            for (size_t i = 0; i + 1 < chain.size(); ++i) {
                const auto edge = edgeIndex.find(MeshEdgeKey(chain[i], chain[i + 1]));
                if (edge != edgeIndex.end()) {
                    result.selection.insert(edge->second);
                }
            }
        }
    } else {
        for (uint32_t vertex : selectedVertices) {
            result.selection.insert(static_cast<int>(vertex));
        }
        for (const auto& entry : stationsByEdge) {
            for (const EdgeStation& station : entry.second) {
                result.selection.insert(static_cast<int>(station.vertex));
            }
        }
    }

    result.ok = true;
    result.cuts = cuts;
    result.splitEdgeCount = static_cast<int>(selectedEdges.size());
    result.mesh = std::move(next);
    return result;
}
bool HasSubdivisibleMeshSelection(const SceneMesh& mesh, SceneMeshSelectMode mode,
                                  const std::set<int>& selected) {
    if (selected.empty()) {
        return false;
    }
    if (mode == SceneMeshSelectMode::Edge) {
        return true;
    }
    if (mode == SceneMeshSelectMode::Face) {
        for (int index : selected) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.polygons.size() &&
                mesh.polygons[static_cast<size_t>(index)].size() >= 3) {
                return true;
            }
        }
        return false;
    }
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
    for (const SceneMeshEdge& edge : edges) {
        if (selected.count(static_cast<int>(edge.a)) > 0 &&
            selected.count(static_cast<int>(edge.b)) > 0) {
            return true;
        }
    }
    return false;
}

// Compact geometric glyphs for the vertex / edge / face segments. Drawing
// them from primitives keeps the toolbar sharp at every DPI without labels.
void DrawMeshSelectGlyph(DrawList& drawList, const Rect& box, SceneMeshSelectMode mode,
                         Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float dot = std::max(1.5f, size * 0.105f);
    if (mode == SceneMeshSelectMode::Vertex) {
        const Vec2 points[3] = {
            {center.x, center.y - size * 0.23f},
            {center.x - size * 0.24f, center.y + size * 0.19f},
            {center.x + size * 0.24f, center.y + size * 0.19f},
        };
        for (const Vec2& point : points) {
            drawList.AddCircle(point, dot, color, 20);
        }
    } else if (mode == SceneMeshSelectMode::Edge) {
        const Vec2 a{center.x - size * 0.23f, center.y + size * 0.21f};
        const Vec2 b{center.x + size * 0.23f, center.y - size * 0.21f};
        drawList.AddLine(a, b, std::max(1.6f, size * 0.105f), color);
        drawList.AddCircle(a, dot, color, 20);
        drawList.AddCircle(b, dot, color, 20);
    } else {
        // A solid rounded face, echoing the translucent polygon highlight.
        const float half = size * 0.28f;
        const Rect face{center.x - half, center.y - half, half * 2.0f, half * 2.0f};
        drawList.AddRoundedRect(face, std::max(1.5f, size * 0.12f), color);
    }
}

// Edit tool glyph: two offset outlines joined corner to corner, the familiar
// "push a face out" picture used by Extrude Region tools.
void DrawExtrudeGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float thickness = std::max(1.3f, size * 0.075f);
    const float side = size * 0.50f;
    const Rect lower{center.x - size * 0.46f, center.y - size * 0.02f, side, side};
    const Rect upper{center.x - size * 0.06f, center.y - size * 0.42f, side, side};
    auto corner = [](const Rect& rect, int index) {
        switch (index) {
        case 0: return Vec2{rect.x, rect.y};
        case 1: return Vec2{rect.right(), rect.y};
        case 2: return Vec2{rect.right(), rect.bottom()};
        default: return Vec2{rect.x, rect.bottom()};
        }
    };
    for (int i = 0; i < 4; ++i) {
        drawList.AddLine(corner(lower, i), corner(upper, i), thickness, color);
    }
    const float radius = std::max(1.2f, size * 0.06f);
    drawList.AddRoundedRectOutline(lower, radius, thickness, WithAlpha(color, 230));
    drawList.AddRoundedRectOutline(upper, radius, thickness, color);
}

// Edit tool glyph: a quad split into four cells, the compact picture for
// Subdivide's cut grid.
void DrawSubdivideGlyph(DrawList& drawList, const Rect& box, Color color) {
    const float size = std::min(box.w, box.h);
    const Vec2 center = box.center();
    const float side = size * 0.68f;
    const float half = side * 0.5f;
    const float thickness = std::max(1.25f, size * 0.07f);
    const Rect frame{center.x - half, center.y - half, side, side};
    const float radius = std::max(1.2f, size * 0.08f);
    drawList.AddRoundedRectOutline(frame, radius, thickness, color);
    drawList.AddLine({center.x, frame.y + thickness * 0.5f},
                     {center.x, frame.bottom() - thickness * 0.5f}, thickness, color);
    drawList.AddLine({frame.x + thickness * 0.5f, center.y},
                     {frame.right() - thickness * 0.5f, center.y}, thickness, color);
    drawList.AddCircle(center, std::max(1.1f, size * 0.065f), color, 16);
}

// Geometry of the Edit Mode tool column on the left edge of the viewport.
// The column starts below the mode capsule so both stay easy to reach.
Rect ComputeEditExtrudeButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const float x = body.x + scaled(10.0f);
    const float y = body.y + scaled(36.0f) + scaled(30.0f) + scaled(10.0f);
    // Compact tool button: the mode capsule already carries the primary
    // actions, so the extrude shortcut stays a small secondary tool.
    return {x, y, scaled(56.0f), scaled(50.0f)};
}

Rect ComputeEditSubdivideButton(const Rect& body, float scale) {
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const Rect extrude = ComputeEditExtrudeButton(body, scale);
    return {extrude.x, extrude.bottom() + scaled(8.0f), extrude.w, extrude.h};
}

// Compact floating capsule at the top-left of the 3D view. It always lists the
// three viewport modes (物体模式 / 编辑模式 / 材质设置); in Edit Mode the three
// icon-only vertex / edge / face segments follow after a hairline divider.
struct ModeCapsuleGeometry {
    Rect bar{};
    Rect segments[3]{};
    Rect tabs[3]{};
    float dividerX = 0.0f;
};

ModeCapsuleGeometry ComputeModeCapsule(const FontAtlas& fonts, float scale, const Rect& body,
                                       bool editing) {
    ModeCapsuleGeometry geometry;
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return geometry;
    }
    const auto scaled = [scale](float value) { return std::round(value * scale); };
    const int px = std::max(1, static_cast<int>(std::lround(12.0f * scale)));
    static const char* const kLabels[3] = {"物体模式", "编辑模式", "UV 材质"};
    const float height = scaled(30.0f);
    const float pad = scaled(3.0f);
    const float insetX = scaled(10.0f);
    const float icon = scaled(14.0f);
    const float iconGap = scaled(6.0f);
    const float sidePad = scaled(10.0f);
    float x = body.x + insetX;
    const float barX = x;
    const float y = body.y + scaled(36.0f);
    x += pad;
    for (int i = 0; i < 3; ++i) {
        const float textWidth = fonts.Measure(kLabels[i], kMeshFaceBold, px);
        const float width = sidePad * 2.0f + icon + iconGap + textWidth;
        geometry.segments[i] = {x, y + pad, width, height - pad * 2.0f};
        x += width;
    }
    if (editing) {
        geometry.dividerX = x + scaled(4.0f);
        x = geometry.dividerX + scaled(7.0f);
        const float tabWidth = scaled(32.0f);
        const float stride = scaled(34.0f);
        for (int i = 0; i < 3; ++i) {
            geometry.tabs[i] = {x + static_cast<float>(i) * stride, y + pad, tabWidth,
                                height - pad * 2.0f};
        }
        x += stride * 3.0f - scaled(2.0f);
    }
    geometry.bar = {barX, y, x + pad - barX, height};
    return geometry;
}

} // namespace

// ---------------------------------------------------------------------------
// Per-panel Edit Mode overlay cache
//
// Hover picking and the overlay used to rasterise the same depth map and
// re-project every wire strand twice per frame, even while nothing changed.
// The cache keeps the depth-tested geometry of the edited object and rebuilds
// it only when the camera, the viewport or the rendered geometry changes.
// Colours, hover highlights, selection fills and shortcuts stay immediate
// per-frame data and are never baked into the cache.
// ---------------------------------------------------------------------------

struct MeshEditCachedEdge {
    Vec2 a{};
    Vec2 b{};
    float depthA = 0.0f;
    float depthB = 0.0f;
    bool projected = false;
    std::vector<std::pair<float, float>> spans;
};

struct EditorWorkspace::SceneMeshEditOverlayCache {
    bool valid = false;
    int editObjectId = -1;
    Rect body{};
    float cell = 0.0f;
    float markerScale = 0.0f;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float distance = 0.0f;
    Vec3 target{};
    bool perspective = true;
    uint64_t geometryFingerprint = 0;
    MeshEditCamera camera{};
    Mat4 world{};
    uint64_t objectKey = 0;
    MeshEditDepthMap depthMap;
    MeshEditIncidence incidence;
    MeshEditVertexView vertexView;
    std::vector<SceneMeshEdge> edges;
    std::vector<MeshEditCachedEdge> edgeViews;
};

namespace {

void MeshEditFingerprintBytes(uint64_t& hash, const void* data, size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) {
        hash ^= static_cast<uint64_t>(bytes[i]);
        hash *= 1099511628211ull;
    }
}

template <typename T>
void MeshEditFingerprintValue(uint64_t& hash, const T& value) {
    MeshEditFingerprintBytes(hash, &value, sizeof(T));
}

// Content fingerprint of everything the depth map and wire overlay read from
// the document: world matrices, vertices, polygon loops and wire edges. Any
// edit, undo / redo, transform drag or material-mode geometry change alters
// it, so the cache never serves stale pixels after a mutation.
uint64_t MeshEditGeometryFingerprint(const SceneDocument& doc, int editObjectId) {
    uint64_t hash = 1469598103934665603ull;
    const std::vector<SceneObject>& objects = doc.Objects();
    const size_t objectCount = objects.size();
    MeshEditFingerprintValue(hash, objectCount);
    for (const SceneObject& object : objects) {
        const bool hasMesh = object.mesh.has_value();
        const bool editing = hasMesh && editObjectId >= 0 && object.id == editObjectId;
        const bool rendered = hasMesh && SceneObjectHasEnabledMeshRenderer(object);
        MeshEditFingerprintValue(hash, object.id);
        const unsigned flags = (hasMesh ? 1u : 0u) | (editing ? 2u : 0u) |
                               (rendered ? 4u : 0u);
        MeshEditFingerprintValue(hash, flags);
        if (!hasMesh) {
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        MeshEditFingerprintValue(hash, world);
        const SceneMesh& mesh = *object.mesh;
        const size_t vertexCount = mesh.vertices.size();
        MeshEditFingerprintValue(hash, vertexCount);
        for (const Vec3& vertex : mesh.vertices) {
            MeshEditFingerprintValue(hash, vertex.x);
            MeshEditFingerprintValue(hash, vertex.y);
            MeshEditFingerprintValue(hash, vertex.z);
        }
        const size_t polygonCount = mesh.polygons.size();
        MeshEditFingerprintValue(hash, polygonCount);
        for (const std::vector<uint32_t>& polygon : mesh.polygons) {
            const size_t cornerCount = polygon.size();
            MeshEditFingerprintValue(hash, cornerCount);
            for (uint32_t corner : polygon) {
                MeshEditFingerprintValue(hash, corner);
            }
        }
        const size_t wireCount = mesh.wireEdges.size();
        MeshEditFingerprintValue(hash, wireCount);
        for (const SceneMeshEdge& wire : mesh.wireEdges) {
            MeshEditFingerprintValue(hash, wire.a);
            MeshEditFingerprintValue(hash, wire.b);
        }
    }
    return hash;
}

bool SameRectExact(const Rect& a, const Rect& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

} // namespace

const EditorWorkspace::SceneMeshEditOverlayCache&
EditorWorkspace::EnsureSceneMeshEditOverlayCache(const Panel& panel) const {
    if (!meshEditCache_) {
        meshEditCache_ = std::make_shared<SceneMeshEditOverlayCache>();
    }
    SceneMeshEditOverlayCache& cache = *meshEditCache_;
    const SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        cache.valid = false;
        return cache;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const float cell = std::max(1.0f, scale_);
    const uint64_t fingerprint = MeshEditGeometryFingerprint(state.doc, state.editObjectId);
    if (cache.valid && cache.editObjectId == state.editObjectId &&
        cache.cell == cell && cache.markerScale == scale_ &&
        SameRectExact(cache.body, body) && cache.yaw == panel.view.yaw &&
        cache.pitch == panel.view.pitch && cache.distance == panel.view.distance &&
        cache.target.x == panel.view.target.x && cache.target.y == panel.view.target.y &&
        cache.target.z == panel.view.target.z &&
        cache.perspective == panel.view.perspective &&
        cache.geometryFingerprint == fingerprint) {
        return cache;
    }
    cache.valid = false;
    cache.editObjectId = state.editObjectId;
    cache.body = body;
    cache.cell = cell;
    cache.markerScale = scale_;
    cache.yaw = panel.view.yaw;
    cache.pitch = panel.view.pitch;
    cache.distance = panel.view.distance;
    cache.target = panel.view.target;
    cache.perspective = panel.view.perspective;
    cache.geometryFingerprint = fingerprint;
    const SceneMesh& mesh = *object->mesh;
    cache.camera = BuildMeshEditCamera(panel.view, body);
    cache.world = state.doc.WorldMatrix(object->id);
    cache.objectKey = MeshEditObjectKey(object->id);
    BuildMeshEditDepthMapInto(cache.depthMap, state.doc, state.editObjectId, panel.view, body,
                              cell);
    cache.incidence = BuildMeshEditIncidence(mesh);
    cache.vertexView =
        BuildMeshEditVertexView(mesh, cache.world, cache.camera, cache.depthMap, S(6.0f),
                                cache.incidence, cache.objectKey);
    cache.edges = SceneMeshEdges(mesh);
    cache.edgeViews.resize(cache.edges.size());
    for (size_t i = 0; i < cache.edges.size(); ++i) {
        MeshEditCachedEdge& view = cache.edgeViews[i];
        view.projected = false;
        view.spans.clear();
        const SceneMeshEdge& edge = cache.edges[i];
        if (edge.a >= mesh.vertices.size() || edge.b >= mesh.vertices.size()) {
            continue;
        }
        const Vec3 worldA = MeshTransformPoint(cache.world, mesh.vertices[edge.a]);
        const Vec3 worldB = MeshTransformPoint(cache.world, mesh.vertices[edge.b]);
        view.projected = MeshEditProjectSegment(cache.camera, worldA, worldB, view.a, view.b,
                                               view.depthA, view.depthB);
        if (view.projected) {
            view.spans = MeshEditVisibleSpans(cache.depthMap, cache.camera, view.a, view.b,
                                              view.depthA, view.depthB, cache.objectKey,
                                              cache.incidence.polygonsByEdge[i],
                                              cache.incidence.polygonsTouchingEdgeEnds[i]);
        }
    }
    cache.valid = true;
    return cache;
}

// ---------------------------------------------------------------------------
// Edit Mode lifecycle and selection conversion
// ---------------------------------------------------------------------------

bool EditorWorkspace::EnterSceneMeshEditMode(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->mesh.has_value() || object->mesh->vertices.empty() ||
        object->mesh->polygons.empty()) {
        return false;
    }
    if (state.materialMode) {
        ExitSceneMaterialMode(panel);
        // Material Mode only works on faces; entering geometry Edit Mode from
        // there starts with the regular vertex select.
        state.editSelectMode = SceneMeshSelectMode::Vertex;
    }
    panel.view.cameraPreview = SceneCameraPreviewState{};
    state.editMode = true;
    state.materialMode = false;
    state.editObjectId = state.activeObject;
    state.editSelected.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    return true;
}

void EditorWorkspace::ExitSceneMeshEditMode(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode && state.editObjectId < 0 && state.editSelected.empty()) {
        state.editHover = -1;
        return;
    }
    if (transformModal_.active && transformModal_.panelId == panel.id &&
        transformModal_.target == SceneTransformTarget::MeshVertices) {
        CancelSceneTransformModal();
    }
    state.editMode = false;
    if (!state.materialMode) {
        state.editObjectId = -1;
        state.editSelected.clear();
        state.editHover = -1;
        hoverSceneObjectId_ = -1;
        if (sceneMarquee_.meshEdit && sceneMarquee_.panelId == panel.id) {
            sceneMarquee_ = SceneMarqueeState{};
        }
    }
}

bool EditorWorkspace::ToggleSceneMeshEditMode(Panel& panel) {
    if (panel.scene.editMode) {
        ExitSceneMeshEditMode(panel);
        return false;
    }
    if (panel.scene.materialMode) {
        ExitSceneMaterialMode(panel);
    }
    return EnterSceneMeshEditMode(panel);
}

bool EditorWorkspace::SceneMeshInteractionActive(const Panel& panel) const {
    return panel.scene.editMode || panel.scene.materialMode;
}

bool EditorWorkspace::EnterSceneMaterialMode(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->mesh.has_value() || object->mesh->polygons.empty() ||
        object->meshRenderers.empty()) {
        return false;
    }
    if (state.editMode) {
        ExitSceneMeshEditMode(panel);
    }
    if (state.materialMode && state.editObjectId != state.activeObject) {
        ExitSceneMaterialMode(panel);
    }
    panel.view.cameraPreview = SceneCameraPreviewState{};
    state.editMode = false;
    state.materialMode = true;
    state.editObjectId = state.activeObject;
    // Each visit to UV materials starts on the original unit tile centred in
    // an infinite, uniform tiling of the active texture.
    panel.uvView = UvEditorView{};
    // The 3D side of 材质设置 selects faces for material assignment. The UV
    // editor keeps its own selection mode (vertices / edges / faces) and
    // starts in Face mode so it matches the 3D face selection.
    state.editSelectMode = SceneMeshSelectMode::Face;
    state.uvSelectMode = SceneMeshSelectMode::Face;
    state.uvSelected.clear();
    state.uvHover = -1;
    state.editSelected.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    return true;
}

void EditorWorkspace::ExitSceneMaterialMode(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    if (sceneUvBox_.active && sceneUvBox_.panelId == panel.id) {
        CancelSceneUvBox(panel, true);
    }
    if (transformModal_.active && transformModal_.panelId == panel.id &&
        transformModal_.target == SceneTransformTarget::UvElements) {
        CancelSceneTransformModal();
    }
    if (activeSceneUvSplitter_.panelId == panel.id) {
        activeSceneUvSplitter_ = SceneSplitterState{};
    }
    if (hoverSceneUvSplitterPanelId_ == panel.id) {
        hoverSceneUvSplitterPanelId_ = -1;
    }
    state.materialMode = false;
    state.editObjectId = -1;
    panel.uvView = UvEditorView{};
    state.editSelected.clear();
    state.editHover = -1;
    state.uvSelected.clear();
    state.uvHover = -1;
    state.uvSelectMode = SceneMeshSelectMode::Face;
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.meshEdit && sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
}

bool EditorWorkspace::SetSceneViewportMode(Panel& panel, SceneViewportMode mode) {
    SceneUiState& state = panel.scene;
    switch (mode) {
    case SceneViewportMode::Object:
        if (state.editMode) {
            ExitSceneMeshEditMode(panel);
        }
        if (state.materialMode) {
            ExitSceneMaterialMode(panel);
        }
        return !state.editMode && !state.materialMode;
    case SceneViewportMode::Edit:
        if (state.editMode) {
            return true;
        }
        if (state.materialMode) {
            ExitSceneMaterialMode(panel);
        }
        return EnterSceneMeshEditMode(panel);
    case SceneViewportMode::Material:
        if (state.materialMode) {
            return true;
        }
        return EnterSceneMaterialMode(panel);
    }
    return false;
}

void EditorWorkspace::NormalizeSceneMeshEditState(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (state.materialMode) {
        SceneObject* object = state.doc.FindObject(state.editObjectId);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty() ||
            object->meshRenderers.empty() || state.activeObject != state.editObjectId ||
            state.doc.FindObject(state.activeObject) == nullptr) {
            ExitSceneMaterialMode(panel);
            return;
        }
        state.editSelectMode = SceneMeshSelectMode::Face;
        const size_t count = object->mesh->polygons.size();
        for (auto it = state.editSelected.begin(); it != state.editSelected.end();) {
            if (*it < 0 || static_cast<size_t>(*it) >= count) {
                it = state.editSelected.erase(it);
            } else {
                ++it;
            }
        }
        if (state.editHover < 0 || static_cast<size_t>(state.editHover) >= count) {
            state.editHover = -1;
        }
        if (state.uvSelectMode == SceneMeshSelectMode::Face) {
            for (auto it = state.uvSelected.begin(); it != state.uvSelected.end();) {
                if (*it < 0 || static_cast<size_t>(*it) >= count) {
                    it = state.uvSelected.erase(it);
                } else {
                    ++it;
                }
            }
        }
        return;
    }
    if (!state.editMode) {
        state.editHover = -1;
        return;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || state.activeObject != state.editObjectId ||
        state.doc.FindObject(state.activeObject) == nullptr) {
        ExitSceneMeshEditMode(panel);
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const size_t count = EditElementCount(mesh, state.editSelectMode);
    for (auto it = state.editSelected.begin(); it != state.editSelected.end();) {
        if (*it < 0 || static_cast<size_t>(*it) >= count) {
            it = state.editSelected.erase(it);
        } else {
            ++it;
        }
    }
    if (state.editHover < 0 || static_cast<size_t>(state.editHover) >= count) {
        state.editHover = -1;
    }
}

void EditorWorkspace::ConvertSceneMeshEditSelection(Panel& panel, SceneMeshSelectMode from,
                                                    SceneMeshSelectMode to) {
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        state.editSelected.clear();
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const std::set<int> old = state.editSelected;
    std::set<int> converted;
    if (from == to) {
        converted = old;
    } else if (from == SceneMeshSelectMode::Vertex) {
        std::set<uint32_t> vertices;
        for (int index : old) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.vertices.size()) {
                vertices.insert(static_cast<uint32_t>(index));
            }
        }
        if (to == SceneMeshSelectMode::Edge) {
            const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
            for (size_t i = 0; i < edges.size(); ++i) {
                if (vertices.count(edges[i].a) > 0 && vertices.count(edges[i].b) > 0) {
                    converted.insert(static_cast<int>(i));
                }
            }
        } else {
            // A polygon is selected only when every one of its corners is.
            for (size_t i = 0; i < mesh.polygons.size(); ++i) {
                const std::vector<uint32_t>& polygon = mesh.polygons[i];
                if (polygon.size() < 3) {
                    continue;
                }
                bool all = true;
                for (uint32_t corner : polygon) {
                    if (vertices.count(corner) == 0) {
                        all = false;
                        break;
                    }
                }
                if (all) {
                    converted.insert(static_cast<int>(i));
                }
            }
        }
    } else if (from == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        std::set<uint32_t> vertices;
        for (int index : old) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                vertices.insert(edges[static_cast<size_t>(index)].a);
                vertices.insert(edges[static_cast<size_t>(index)].b);
            }
        }
        if (to == SceneMeshSelectMode::Vertex) {
            for (uint32_t vertex : vertices) {
                converted.insert(static_cast<int>(vertex));
            }
        } else {
            // A face is selected when all of its border edges are.
            for (size_t i = 0; i < mesh.polygons.size(); ++i) {
                const std::vector<uint32_t>& polygon = mesh.polygons[i];
                if (polygon.size() < 3) {
                    continue;
                }
                bool all = true;
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    const uint32_t a = std::min(polygon[corner], polygon[(corner + 1) % polygon.size()]);
                    const uint32_t b = std::max(polygon[corner], polygon[(corner + 1) % polygon.size()]);
                    int edge = -1;
                    for (size_t e = 0; e < edges.size(); ++e) {
                        if (edges[e].a == a && edges[e].b == b) {
                            edge = static_cast<int>(e);
                            break;
                        }
                    }
                    if (edge < 0 || old.count(edge) == 0) {
                        all = false;
                        break;
                    }
                }
                if (all) {
                    converted.insert(static_cast<int>(i));
                }
            }
        }
    } else {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        std::set<uint32_t> vertices;
        std::set<std::pair<uint32_t, uint32_t>> edgePairs;
        for (size_t i = 0; i < mesh.polygons.size(); ++i) {
            if (old.count(static_cast<int>(i)) == 0) {
                continue;
            }
            const std::vector<uint32_t>& polygon = mesh.polygons[i];
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                const uint32_t a = polygon[corner];
                const uint32_t b = polygon[(corner + 1) % polygon.size()];
                vertices.insert(a);
                edgePairs.insert({std::min(a, b), std::max(a, b)});
            }
        }
        if (to == SceneMeshSelectMode::Vertex) {
            for (uint32_t vertex : vertices) {
                converted.insert(static_cast<int>(vertex));
            }
        } else {
            for (size_t i = 0; i < edges.size(); ++i) {
                if (edgePairs.count({edges[i].a, edges[i].b}) > 0) {
                    converted.insert(static_cast<int>(i));
                }
            }
        }
    }
    state.editSelected = std::move(converted);
    state.editHover = -1;
}

void EditorWorkspace::SetSceneMeshEditSelectionMode(Panel& panel, SceneMeshSelectMode mode) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.editSelectMode == mode) {
        return;
    }
    ConvertSceneMeshEditSelection(panel, state.editSelectMode, mode);
    state.editSelectMode = mode;
    state.editHover = -1;
}

std::vector<int> EditorWorkspace::SceneMeshEditAffectedVertices(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    std::set<int> vertices;
    if (!state.editMode && !state.materialMode) {
        return {};
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return {};
    }
    const SceneMesh& mesh = *object->mesh;
    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.vertices.size()) {
                vertices.insert(index);
            }
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                vertices.insert(static_cast<int>(edges[static_cast<size_t>(index)].a));
                vertices.insert(static_cast<int>(edges[static_cast<size_t>(index)].b));
            }
        }
    } else {
        // Moving a selected polygon moves every corner of that face.
        for (int index : state.editSelected) {
            if (index < 0 || static_cast<size_t>(index) >= mesh.polygons.size()) {
                continue;
            }
            for (uint32_t corner : mesh.polygons[static_cast<size_t>(index)]) {
                if (corner < mesh.vertices.size()) {
                    vertices.insert(static_cast<int>(corner));
                }
            }
        }
    }
    return std::vector<int>(vertices.begin(), vertices.end());
}

bool EditorWorkspace::SceneMeshEditElementSelected(const Panel& panel, SceneMeshSelectMode mode,
                                                   int index) const {
    const SceneUiState& state = panel.scene;
    return (state.editMode || state.materialMode) && state.editSelectMode == mode &&
           state.editSelected.count(index) > 0;
}

bool EditorWorkspace::SceneEditModeActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.loaded &&
           panel->scene.editMode;
}

int EditorWorkspace::SceneEditObjectId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.editMode) {
        return -1;
    }
    return panel->scene.editObjectId;
}

bool EditorWorkspace::SceneMaterialModeActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.loaded &&
           panel->scene.materialMode;
}

int EditorWorkspace::SceneMaterialModeObjectId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return -1;
    }
    return panel->scene.editObjectId;
}

SceneMeshSelectMode EditorWorkspace::SceneMeshEditSelectionMode(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return SceneMeshSelectMode::Vertex;
    }
    if (panel->scene.materialMode) {
        // The docked UV editor has its own vertex / edge / face select mode;
        // the 3D side of Material Mode still picks whole faces.
        return panel->scene.uvSelectMode;
    }
    if (!panel->scene.editMode) {
        return SceneMeshSelectMode::Vertex;
    }
    return panel->scene.editSelectMode;
}

int EditorWorkspace::SceneMeshEditSelectedCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor ||
        (!panel->scene.editMode && !panel->scene.materialMode)) {
        return 0;
    }
    return static_cast<int>(panel->scene.editSelected.size());
}

int EditorWorkspace::SceneMeshEditSelectedVertexCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel ? static_cast<int>(SceneMeshEditAffectedVertices(*panel).size()) : 0;
}

bool EditorWorkspace::SceneMeshEditVertexSelected(int panelId, int vertexIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel) {
        return false;
    }
    const std::vector<int> affected = SceneMeshEditAffectedVertices(*panel);
    return std::find(affected.begin(), affected.end(), vertexIndex) != affected.end();
}

int EditorWorkspace::SceneEditHoveredElement(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor ||
        (!panel->scene.editMode && !panel->scene.materialMode)) {
        return -1;
    }
    return panel->scene.editHover;
}

bool EditorWorkspace::SceneMeshEditVertexVisible(int panelId, int vertexIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode || vertexIndex < 0) {
        return false;
    }
    const SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() ||
        static_cast<size_t>(vertexIndex) >= object->mesh->vertices.size()) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return false;
    }
    const SceneMeshEditOverlayCache& cache = EnsureSceneMeshEditOverlayCache(*panel);
    const size_t index = static_cast<size_t>(vertexIndex);
    return index < cache.vertexView.visible.size() && cache.vertexView.visible[index];
}

Rect EditorWorkspace::SceneModeButtonRect(int panelId) const {
    return SceneViewportModeRect(panelId, SceneViewportMode::Object);
}

Rect EditorWorkspace::SceneViewportModeRect(int panelId, SceneViewportMode mode) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    const int index = static_cast<int>(mode);
    if (index < 0 || index > 2) {
        return {};
    }
    const ModeCapsuleGeometry capsule =
        ComputeModeCapsule(fonts_, scale_, body, panel->scene.editMode);
    return capsule.segments[index];
}

Rect EditorWorkspace::SceneEditSelectModeRect(int panelId, SceneMeshSelectMode mode) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.editMode) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    const int index = static_cast<int>(mode);
    if (index < 0 || index > 2) {
        return {};
    }
    const ModeCapsuleGeometry capsule = ComputeModeCapsule(fonts_, scale_, body, true);
    return capsule.tabs[index];
}

Rect EditorWorkspace::SceneEditExtrudeButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    return ComputeEditExtrudeButton(body, scale_);
}

Rect EditorWorkspace::SceneEditSubdivideButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    return ComputeEditSubdivideButton(body, scale_);
}

std::vector<Rect> EditorWorkspace::SceneMaterialButtonRects(const Panel& panel) const {
    std::vector<Rect> rects;
    const SceneUiState& state = panel.scene;
    if (!state.materialMode || !state.loaded) {
        return rects;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || object->meshRenderers.empty()) {
        return rects;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return rects;
    }
    const ModeCapsuleGeometry capsule = ComputeModeCapsule(fonts_, scale_, body, false);
    const auto scaled = [this](float value) { return S(value); };
    const int px = Px(12.0f);
    const float height = scaled(34.0f);
    const float padX = scaled(8.0f);
    const float gap = scaled(7.0f);
    const float keySize = scaled(20.0f);
    const int keyPx = Px(10.5f);
    const float swatch = scaled(20.0f);
    const float innerGap = scaled(7.0f);
    const float maxTextWidth = scaled(144.0f);
    const float startX = capsule.bar.x;
    const float maxRight = body.right() - scaled(10.0f);
    float x = startX;
    float y = capsule.bar.bottom() + scaled(8.0f);
    rects.reserve(object->meshRenderers.size());
    for (size_t i = 0; i < object->meshRenderers.size(); ++i) {
        const SceneMeshRenderer& renderer = object->meshRenderers[i];
        const bool numbered = i < 9;
        const float textWidth =
            std::min(fonts_.Measure(renderer.id, kMeshFaceRegular, px), maxTextWidth) +
            scaled(4.0f);
        float width = padX * 2.0f + swatch + innerGap + textWidth;
        if (numbered) {
            const std::string keyText =
                Shortcuts().Display(MaterialAssignAction(static_cast<int>(i)));
            const float keyWidth =
                std::min(scaled(76.0f),
                         std::max(keySize, fonts_.Measure(keyText, kMeshFaceBold, keyPx) +
                                               scaled(8.0f)));
            width += keyWidth + innerGap;
        }
        if (x > startX && x + width > maxRight) {
            x = startX;
            y += height + gap;
        }
        rects.push_back({x, y, width, height});
        x += width + gap;
    }
    return rects;
}

Rect EditorWorkspace::SceneMaterialButtonRect(int panelId, int rendererIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || rendererIndex < 0) {
        return {};
    }
    const std::vector<Rect> rects = SceneMaterialButtonRects(*panel);
    if (static_cast<size_t>(rendererIndex) >= rects.size()) {
        return {};
    }
    return rects[static_cast<size_t>(rendererIndex)];
}

int EditorWorkspace::SceneMaterialButtonCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel) {
        return 0;
    }
    return static_cast<int>(SceneMaterialButtonRects(*panel).size());
}

std::string EditorWorkspace::SceneMaterialButtonLabel(int panelId, int rendererIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || rendererIndex < 0) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(panel->scene.editObjectId);
    if (!panel->scene.materialMode || !object ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return {};
    }
    return object->meshRenderers[static_cast<size_t>(rendererIndex)].id;
}

int EditorWorkspace::SceneMaterialHighlightedRenderer(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return -1;
    }
    const SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || object->meshRenderers.empty()) {
        return -1;
    }
    if (state.editSelected.empty()) {
        return 0;
    }
    const std::vector<int> owners = BuildFaceRendererOwners(*object);
    int common = -1;
    for (int face : state.editSelected) {
        if (face < 0 || static_cast<size_t>(face) >= owners.size()) {
            return -1;
        }
        if (common < 0) {
            common = owners[static_cast<size_t>(face)];
        } else if (common != owners[static_cast<size_t>(face)]) {
            return -1;
        }
    }
    return common;
}

bool EditorWorkspace::AssignSelectedFacesToMaterialRenderer(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded || !panel->scene.materialMode) {
        return false;
    }
    SceneUiState& state = panel->scene;
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size() ||
        state.editSelected.empty()) {
        return false;
    }
    std::vector<int> faces(state.editSelected.begin(), state.editSelected.end());
    // Assigning faces only changes ownership; appearance comes from the
    // target renderer's material file / mode and needs no texture migration.
    bool changed = false;
    if (!state.doc.AssignFacesToMeshRenderer(object->id, rendererIndex, faces, &changed)) {
        return false;
    }
    if (!changed) {
        return true;
    }
    const std::string rendererId =
        state.doc.FindObject(state.editObjectId)->meshRenderers[static_cast<size_t>(rendererIndex)].id;
    MarkSceneDirty(*panel);
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    CommitSceneHistory(*panel, "分配面材质：" + rendererId);
    return true;
}

// ---------------------------------------------------------------------------
// Projection and picking
// ---------------------------------------------------------------------------

bool EditorWorkspace::ProjectSceneMeshVertex(const Panel& panel, const SceneMesh& mesh,
                                              const Mat4& world, int vertexIndex, Vec2& out,
                                              float* depth) const {
    if (vertexIndex < 0 || static_cast<size_t>(vertexIndex) >= mesh.vertices.size()) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return false;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    const Vec3 position = MeshTransformPoint(world, mesh.vertices[static_cast<size_t>(vertexIndex)]);
    return MeshProjectWorld(camera, position, out, depth);
}

bool EditorWorkspace::SceneMeshVertexScreenPosition(int panelId, int objectId, int vertexIndex,
                                                    Vec2& out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    return ProjectSceneMeshVertex(*panel, *object->mesh, panel->scene.doc.WorldMatrix(objectId),
                                  vertexIndex, out);
}

bool EditorWorkspace::SceneMeshElementScreenPosition(int panelId, SceneMeshSelectMode mode,
                                                     int index, Vec2& out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        index < 0) {
        return false;
    }
    const int targetObjectId = (panel->scene.editMode || panel->scene.materialMode)
                                   ? panel->scene.editObjectId
                                   : panel->scene.activeObject;
    const SceneObject* object = panel->scene.doc.FindObject(targetObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const SceneMesh& mesh = *object->mesh;
    const Mat4 world = panel->scene.doc.WorldMatrix(object->id);
    if (mode == SceneMeshSelectMode::Vertex) {
        return ProjectSceneMeshVertex(*panel, mesh, world, index, out);
    }
    if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        if (static_cast<size_t>(index) >= edges.size()) {
            return false;
        }
        Vec2 a;
        Vec2 b;
        if (!ProjectSceneMeshVertex(*panel, mesh, world, static_cast<int>(edges[index].a), a) ||
            !ProjectSceneMeshVertex(*panel, mesh, world, static_cast<int>(edges[index].b), b)) {
            return false;
        }
        out = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
        return true;
    }
    // Face indices address stored polygons (quads / n-gons); the reported
    // anchor is the mean of the polygon's projected corners.
    if (static_cast<size_t>(index) >= mesh.polygons.size()) {
        return false;
    }
    const std::vector<uint32_t>& polygon = mesh.polygons[static_cast<size_t>(index)];
    if (polygon.size() < 3) {
        return false;
    }
    Vec2 sum{0.0f, 0.0f};
    for (uint32_t corner : polygon) {
        Vec2 projected;
        if (!ProjectSceneMeshVertex(*panel, mesh, world, static_cast<int>(corner), projected)) {
            return false;
        }
        sum.x += projected.x;
        sum.y += projected.y;
    }
    const float count = static_cast<float>(polygon.size());
    out = {sum.x / count, sum.y / count};
    return true;
}

int EditorWorkspace::PickSceneMeshEditElement(const Panel& panel, float x, float y,
                                              SceneMeshSelectMode mode) const {
    const SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return -1;
    }
    const SceneMesh& mesh = *object->mesh;
    // Hover picking shares the overlay's cached depth map, visibility and
    // depth-clipped wire spans instead of rebuilding them on every mouse move.
    const SceneMeshEditOverlayCache& cache = EnsureSceneMeshEditOverlayCache(panel);
    const Mat4& world = cache.world;
    const MeshEditCamera& camera = cache.camera;
    const MeshEditDepthMap& depthMap = cache.depthMap;
    const MeshEditIncidence& incidence = cache.incidence;
    const uint64_t objectKey = cache.objectKey;
    const MeshEditVertexView& vertexView = cache.vertexView;
    const Vec2 mouse{x, y};

    if (mode == SceneMeshSelectMode::Vertex) {
        int best = -1;
        float bestDistanceSq = S(10.0f) * S(10.0f);
        float bestDepth = std::numeric_limits<float>::max();
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            // Depth-tested like the overlay: hidden corners cannot be hovered
            // or clicked through the surfaces (or nearer vertices).
            if (!vertexView.visible[i]) {
                continue;
            }
            const Vec2& screen = vertexView.screen[i];
            const float depth = vertexView.depth[i];
            const float dx = screen.x - mouse.x;
            const float dy = screen.y - mouse.y;
            const float distanceSq = dx * dx + dy * dy;
            if (distanceSq < bestDistanceSq - 0.01f ||
                (std::fabs(distanceSq - bestDistanceSq) <= 0.01f && depth < bestDepth)) {
                bestDistanceSq = distanceSq;
                bestDepth = depth;
                best = static_cast<int>(i);
            }
        }
        return best;
    }
    if (mode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge>& edges = cache.edges;
        const std::vector<MeshEditCachedEdge>& projected = cache.edgeViews;
        const auto pointAt = [](const MeshEditCachedEdge& edge, float t) {
            return Vec2{edge.a.x + (edge.b.x - edge.a.x) * t,
                        edge.a.y + (edge.b.y - edge.a.y) * t};
        };
        const auto parameterAt = [](const Vec2& a, const Vec2& b, const Vec2& p) {
            const float dx = b.x - a.x;
            const float dy = b.y - a.y;
            const float lengthSq = dx * dx + dy * dy;
            if (lengthSq < 1.0e-8f) {
                return 0.0f;
            }
            return std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSq, 0.0f, 1.0f);
        };
        int best = -1;
        float bestDistance = S(7.5f);
        float bestDepth = std::numeric_limits<float>::max();
        for (size_t i = 0; i < edges.size(); ++i) {
            const MeshEditCachedEdge& edge = projected[i];
            if (!edge.projected) {
                continue;
            }
            for (const auto& span : edge.spans) {
                const Vec2 a = pointAt(edge, span.first);
                const Vec2 b = pointAt(edge, span.second);
                const float distance = DistanceToSegment(mouse, a, b);
                if (distance > bestDistance + 0.05f) {
                    continue;
                }
                const float local = parameterAt(a, b, mouse);
                const Vec2 hit{a.x + (b.x - a.x) * local, a.y + (b.y - a.y) * local};
                const float parameter = span.first + (span.second - span.first) * local;
                const float depth =
                    MeshEditDepthAlong(edge.depthA, edge.depthB, parameter, camera.perspective);
                // A nearer vertex marker hides the strand underneath it.
                bool hidden = false;
                for (size_t j = 0; j < mesh.vertices.size(); ++j) {
                    if (!vertexView.visible[j] ||
                        vertexView.depth[j] >= depth - MeshEditDepthBias(depth)) {
                        continue;
                    }
                    const float dx = vertexView.screen[j].x - hit.x;
                    const float dy = vertexView.screen[j].y - hit.y;
                    if (dx * dx + dy * dy <= S(5.0f) * S(5.0f)) {
                        hidden = true;
                        break;
                    }
                }
                // Another visible edge crossing in front also hides this one.
                for (size_t k = 0; k < edges.size() && !hidden; ++k) {
                    if (k == i || !projected[k].projected) {
                        continue;
                    }
                    for (const auto& otherSpan : projected[k].spans) {
                        const MeshEditCachedEdge& other = projected[k];
                        const Vec2 oa = pointAt(other, otherSpan.first);
                        const Vec2 ob = pointAt(other, otherSpan.second);
                        if (DistanceToSegment(hit, oa, ob) > S(1.1f)) {
                            continue;
                        }
                        const float otherLocal = parameterAt(oa, ob, hit);
                        const float otherParameter =
                            otherSpan.first + (otherSpan.second - otherSpan.first) * otherLocal;
                        const float otherDepth = MeshEditDepthAlong(
                            other.depthA, other.depthB, otherParameter, camera.perspective);
                        if (otherDepth < depth - MeshEditDepthBias(depth)) {
                            hidden = true;
                            break;
                        }
                    }
                }
                if (hidden) {
                    continue;
                }
                if (distance < bestDistance - 0.05f ||
                    (std::fabs(distance - bestDistance) <= 0.05f && depth < bestDepth)) {
                    bestDistance = distance;
                    bestDepth = depth;
                    best = static_cast<int>(i);
                }
            }
        }
        return best;
    }
    int best = -1;
    float bestDepth = std::numeric_limits<float>::max();
    for (size_t p = 0; p < mesh.polygons.size(); ++p) {
        const std::vector<uint32_t>& polygon = mesh.polygons[p];
        const std::vector<uint32_t> triangles =
            SceneMeshTriangulatePolygon(mesh.vertices, polygon);
        if (triangles.empty()) {
            continue;
        }
        // Faces are two-sided in the renderer, so either side can be picked.
        // The depth test below still rejects anything behind another surface.
        for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
            const Vec3 wa = MeshTransformPoint(world, mesh.vertices[triangles[t]]);
            const Vec3 wb = MeshTransformPoint(world, mesh.vertices[triangles[t + 1]]);
            const Vec3 wc = MeshTransformPoint(world, mesh.vertices[triangles[t + 2]]);
            // Clip against the near plane just like the surface rasteriser so
            // the visible part of a face that passes behind the camera stays
            // hoverable and selectable.
            SceneClippedVertex clipped[4];
            const int count = SceneClipTriangleNear(camera, wa, wb, wc, clipped);
            for (int k = 1; k + 1 < count; ++k) {
                const SceneClippedVertex& ca = clipped[0];
                const SceneClippedVertex& cb = clipped[k];
                const SceneClippedVertex& cc = clipped[k + 1];
                const Vec2 pa = MeshProjectCamera(camera, ca.camera);
                const Vec2 pb = MeshProjectCamera(camera, cb.camera);
                const Vec2 pc = MeshProjectCamera(camera, cc.camera);
                if (!PointInTriangle2D(mouse, pa, pb, pc)) {
                    continue;
                }
                const float depth =
                    MeshEditTriangleDepthAt(pa, pb, pc, ca.camera.z, cb.camera.z, cc.camera.z,
                                            mouse, camera.perspective);
                if (depth < bestDepth) {
                    bestDepth = depth;
                    best = static_cast<int>(p);
                }
            }
        }
    }
    // A face hidden behind any rendered surface (another object, or a nearer
    // fold of the same mesh) is not pickable in Face select.
    if (best >= 0) {
        const std::vector<int> ownFace{best};
        if (depthMap.Occluded(x, y, bestDepth, 0.0f, objectKey, &ownFace)) {
            return -1;
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
// Selection and keyboard input
// ---------------------------------------------------------------------------

void EditorWorkspace::ApplySceneMeshEditClick(Panel& panel, float x, float y, bool shift,
                                              bool ctrl) {
    SceneUiState& state = panel.scene;
    if (!state.editMode && !state.materialMode) {
        return;
    }
    const int hit = PickSceneMeshEditElement(panel, x, y, state.editSelectMode);
    if (hit < 0) {
        if (!shift && !ctrl) {
            state.editSelected.clear();
        }
        state.editHover = -1;
        return;
    }
    if (shift || ctrl) {
        if (state.editSelected.count(hit) > 0) {
            state.editSelected.erase(hit);
        } else {
            state.editSelected.insert(hit);
        }
    } else {
        state.editSelected.clear();
        state.editSelected.insert(hit);
    }
    state.editHover = hit;
    if (state.materialMode) {
        SyncSceneUvFromMaterialSelection(panel);
    }
}

void EditorWorkspace::ApplySceneMeshEditBox(Panel& panel, const Rect& box, bool shift,
                                            bool ctrl) {
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if ((!state.editMode && !state.materialMode) || !object || !object->mesh.has_value()) {
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const Mat4 world = state.doc.WorldMatrix(object->id);
    const Rect body = SceneMeshViewportBody(panel);
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    auto project = [&](int index, Vec2& out) {
        if (index < 0 || static_cast<size_t>(index) >= mesh.vertices.size()) {
            return false;
        }
        return MeshProjectWorld(camera, MeshTransformPoint(world, mesh.vertices[static_cast<size_t>(index)]),
                                out);
    };
    auto inside = [&](const Vec2& p) {
        return p.x >= box.x && p.x <= box.right() && p.y >= box.y && p.y <= box.bottom();
    };
    std::set<int> hits;
    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            Vec2 screen;
            if (project(static_cast<int>(i), screen) && inside(screen)) {
                hits.insert(static_cast<int>(i));
            }
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        for (size_t i = 0; i < edges.size(); ++i) {
            Vec2 a;
            Vec2 b;
            if (project(static_cast<int>(edges[i].a), a) &&
                project(static_cast<int>(edges[i].b), b) &&
                inside({(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f})) {
                hits.insert(static_cast<int>(i));
            }
        }
    } else {
        // Box select picks whole polygon faces by their projected anchor.
        for (size_t p = 0; p < mesh.polygons.size(); ++p) {
            const std::vector<uint32_t>& polygon = mesh.polygons[p];
            if (polygon.size() < 3) {
                continue;
            }
            Vec2 sum{0.0f, 0.0f};
            bool ok = true;
            for (uint32_t corner : polygon) {
                Vec2 projected;
                if (!project(static_cast<int>(corner), projected)) {
                    ok = false;
                    break;
                }
                sum.x += projected.x;
                sum.y += projected.y;
            }
            if (ok) {
                const float count = static_cast<float>(polygon.size());
                if (inside({sum.x / count, sum.y / count})) {
                    hits.insert(static_cast<int>(p));
                }
            }
        }
    }
    if (shift) {
        state.editSelected.insert(hits.begin(), hits.end());
    } else if (ctrl) {
        for (int hit : hits) {
            if (state.editSelected.count(hit) > 0) {
                state.editSelected.erase(hit);
            } else {
                state.editSelected.insert(hit);
            }
        }
    } else {
        state.editSelected = std::move(hits);
    }
    state.editHover = -1;
    if (state.materialMode) {
        SyncSceneUvFromMaterialSelection(panel);
    }
}

bool EditorWorkspace::TryBeginSceneMeshEditDrag(Panel& panel, const UiInput& input) {
    if ((!panel.scene.editMode && !panel.scene.materialMode) || input.mouseReleased) {
        return false;
    }
    BeginSceneViewportSelection(panel, input);
    sceneMarquee_.meshEdit = true;
    return true;
}

bool EditorWorkspace::DeleteSceneMeshEditSelection(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode) {
        return false;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || state.editSelected.empty()) {
        return false;
    }
    const SceneMesh& old = *object->mesh;
    std::vector<bool> keepVertex(old.vertices.size(), true);
    std::vector<bool> keepPolygon(old.polygons.size(), true);
    size_t removedCount = 0;

    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        // Vertices: remove every polygon that uses a selected corner, then
        // compact away the selected vertices. Other loose vertices survive,
        // just as they do when Blender deletes vertices from a plane.
        std::set<uint32_t> removedVertices;
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < old.vertices.size()) {
                removedVertices.insert(static_cast<uint32_t>(index));
            }
        }
        if (removedVertices.empty()) {
            return false;
        }
        removedCount = removedVertices.size();
        for (uint32_t index : removedVertices) {
            keepVertex[index] = false;
        }
        for (size_t p = 0; p < old.polygons.size(); ++p) {
            for (uint32_t corner : old.polygons[p]) {
                if (removedVertices.count(corner) > 0) {
                    keepPolygon[p] = false;
                    break;
                }
            }
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        // Edges: deleting an edge also deletes the faces that use it. An
        // unselected side remains; vertices left without any face disappear
        // with it instead of lingering as invisible junk.
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(old);
        std::set<std::pair<uint32_t, uint32_t>> removedEdges;
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                removedEdges.insert({edges[static_cast<size_t>(index)].a,
                                     edges[static_cast<size_t>(index)].b});
            }
        }
        if (removedEdges.empty()) {
            return false;
        }
        removedCount = removedEdges.size();
        for (size_t p = 0; p < old.polygons.size(); ++p) {
            const std::vector<uint32_t>& polygon = old.polygons[p];
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                const uint32_t rawA = polygon[corner];
                const uint32_t rawB = polygon[(corner + 1) % polygon.size()];
                const std::pair<uint32_t, uint32_t> key{std::min(rawA, rawB),
                                                        std::max(rawA, rawB)};
                if (removedEdges.count(key) > 0) {
                    keepPolygon[p] = false;
                    break;
                }
            }
        }
        std::fill(keepVertex.begin(), keepVertex.end(), false);
        for (size_t p = 0; p < old.polygons.size(); ++p) {
            if (!keepPolygon[p]) {
                continue;
            }
            for (uint32_t corner : old.polygons[p]) {
                if (corner < keepVertex.size()) {
                    keepVertex[corner] = true;
                }
            }
        }
        // Wire-only edges that were not selected survive with their vertices.
        for (const SceneMeshEdge& wire : old.wireEdges) {
            if (wire.a >= keepVertex.size() || wire.b >= keepVertex.size()) {
                continue;
            }
            if (removedEdges.count({wire.a, wire.b}) > 0) {
                continue;
            }
            keepVertex[wire.a] = true;
            keepVertex[wire.b] = true;
        }
    } else {
        // Faces: remove only the chosen polygons. Corners still shared with
        // another face stay; corners used exclusively by deleted faces go.
        std::set<size_t> removedPolygons;
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < old.polygons.size() &&
                old.polygons[static_cast<size_t>(index)].size() >= 3) {
                removedPolygons.insert(static_cast<size_t>(index));
            }
        }
        if (removedPolygons.empty()) {
            return false;
        }
        removedCount = removedPolygons.size();
        for (size_t p : removedPolygons) {
            keepPolygon[p] = false;
        }
        std::fill(keepVertex.begin(), keepVertex.end(), false);
        for (size_t p = 0; p < old.polygons.size(); ++p) {
            if (!keepPolygon[p]) {
                continue;
            }
            for (uint32_t corner : old.polygons[p]) {
                if (corner < keepVertex.size()) {
                    keepVertex[corner] = true;
                }
            }
        }
        // Deleting faces never deletes wire-only edges; keep their endpoints.
        for (const SceneMeshEdge& wire : old.wireEdges) {
            if (wire.a < keepVertex.size() && wire.b < keepVertex.size()) {
                keepVertex[wire.a] = true;
                keepVertex[wire.b] = true;
            }
        }
    }

    SceneMesh next;
    std::vector<int> remap(old.vertices.size(), -1);
    std::vector<int> oldToNewPolygon(old.polygons.size(), -1);
    for (size_t i = 0; i < old.vertices.size(); ++i) {
        if (keepVertex[i]) {
            remap[i] = static_cast<int>(next.vertices.size());
            next.vertices.push_back(old.vertices[i]);
        }
    }
    for (size_t p = 0; p < old.polygons.size(); ++p) {
        if (!keepPolygon[p] || old.polygons[p].size() < 3) {
            continue;
        }
        std::vector<uint32_t> polygon;
        polygon.reserve(old.polygons[p].size());
        bool valid = true;
        for (uint32_t corner : old.polygons[p]) {
            if (corner >= remap.size() || remap[corner] < 0) {
                valid = false;
                break;
            }
            polygon.push_back(static_cast<uint32_t>(remap[corner]));
        }
        if (valid) {
            oldToNewPolygon[p] = static_cast<int>(next.polygons.size());
            next.polygons.push_back(std::move(polygon));
            if (p < old.polygonUVs.size() &&
                old.polygonUVs[p].size() == old.polygons[p].size()) {
                next.polygonUVs.push_back(old.polygonUVs[p]);
            } else {
                next.polygonUVs.push_back(
                    SceneMeshDefaultFaceUVs(old.vertices, old.polygons[p]));
            }
        }
    }
    for (const SceneMeshEdge& wire : old.wireEdges) {
        if (wire.a >= remap.size() || wire.b >= remap.size() || remap[wire.a] < 0 ||
            remap[wire.b] < 0) {
            continue;
        }
        const uint32_t a = static_cast<uint32_t>(remap[wire.a]);
        const uint32_t b = static_cast<uint32_t>(remap[wire.b]);
        if (a == b) {
            continue;
        }
        next.wireEdges.push_back({std::min(a, b), std::max(a, b)});
    }
    *object->mesh = std::move(next);
    // Renderer face lists store polygon indices; keep them pointing at the
    // same surviving faces after vertices / edges / faces were deleted.
    RemapMeshRendererFaces(*object, oldToNewPolygon);
    state.editSelected.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    MarkSceneDirty(panel);
    std::string label;
    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        label = "删除顶点";
        if (removedCount > 1) {
            label = "删除 " + std::to_string(removedCount) + " 个顶点";
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        label = "删除边";
        if (removedCount > 1) {
            label = "删除 " + std::to_string(removedCount) + " 条边";
        }
    } else {
        label = "删除面";
        if (removedCount > 1) {
            label = "删除 " + std::to_string(removedCount) + " 个面";
        }
    }
    CommitSceneHistory(panel, label);
    NormalizeSceneMeshEditState(panel);
    return true;
}

// ---------------------------------------------------------------------------
// Extrude tool (E): topology is created immediately, then the usual modal
// transform moves only the freshly extruded vertices. Mouse travel along the
// averaged normal, numeric input and X / Y / Z axis locks all work exactly
// like the Grab / Rotate / Scale modal; Enter or LMB confirms and Esc / RMB
// restores the original mesh and renderers.
// ---------------------------------------------------------------------------

bool EditorWorkspace::TryStartSceneExtrudeModal(const UiInput& input) {
    if (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle) {
        return false;
    }
    if (!MatchesShortcut(input, ShortcutAction::MeshEditExtrude)) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (!body.contains(mouseX_, mouseY_)) {
        return false;
    }
    return StartSceneExtrudeModal(*panel);
}

bool EditorWorkspace::StartSceneExtrudeModal(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode) {
        return false;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const Mat4 world = state.doc.WorldMatrix(object->id);
    MeshExtrudeBuild built =
        BuildMeshExtrude(*object, state.editSelectMode, state.editSelected, world);
    if (!built.ok || built.movedVertices.empty()) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    Mat4 worldInverse = IdentityMat4();
    if (!InvertMat4(world, worldInverse)) {
        return false;
    }

    // Midpoint of the new region's world-space bounding box, like the pivot
    // used by Edit Mode G / R / S.
    bool haveBounds = false;
    Vec3 boundsMin{};
    Vec3 boundsMax{};
    for (int index : built.movedVertices) {
        if (index < 0 || static_cast<size_t>(index) >= built.mesh.vertices.size()) {
            continue;
        }
        const Vec3 point =
            MeshTransformPoint(world, built.mesh.vertices[static_cast<size_t>(index)]);
        if (!haveBounds) {
            boundsMin = point;
            boundsMax = point;
            haveBounds = true;
        } else {
            boundsMin = {std::min(boundsMin.x, point.x), std::min(boundsMin.y, point.y),
                         std::min(boundsMin.z, point.z)};
            boundsMax = {std::max(boundsMax.x, point.x), std::max(boundsMax.y, point.y),
                         std::max(boundsMax.z, point.z)};
        }
    }
    if (!haveBounds) {
        return false;
    }
    const Vec3 pivot = MeshScale(MeshAdd(boundsMin, boundsMax), 0.5f);
    Vec3 normal = MeshNormalize(built.worldNormal);
    if (MeshDot(normal, normal) < 0.5f) {
        normal = MeshExtrudeFallbackNormal(world);
    }

    std::string label;
    switch (built.kind) {
    case MeshExtrudeKind::Face:
        label = built.count > 1 ? "挤出 " + std::to_string(built.count) + " 个面" : "挤出面";
        break;
    case MeshExtrudeKind::Edge:
        label = built.count > 1 ? "挤出 " + std::to_string(built.count) + " 条边" : "挤出边";
        break;
    case MeshExtrudeKind::Vertex:
        label = built.count > 1 ? "挤出 " + std::to_string(built.count) + " 个顶点"
                                : "挤出顶点";
        break;
    }

    SceneTransformModalState modal;
    modal.active = true;
    modal.panelId = panel.id;
    modal.target = SceneTransformTarget::MeshVertices;
    modal.mode = SceneTransformMode::Extrude;
    modal.axis = SceneTransformAxis::None;
    modal.startMouseX = mouseX_;
    modal.startMouseY = mouseY_;
    modal.pivot = pivot;
    modal.cameraRight = camera.right;
    modal.cameraUp = camera.up;
    modal.cameraForward = camera.forward;
    if (camera.perspective) {
        const float depth = std::max(0.05f, MeshDot(MeshSub(pivot, camera.eye), camera.forward));
        modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
    } else {
        modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
    }
    modal.dirtyBefore = state.dirty;
    modal.changed = true;
    modal.meshObjectId = object->id;
    modal.meshWorld = world;
    modal.meshWorldInverse = worldInverse;
    modal.meshVertexIndices = built.movedVertices;
    for (int index : built.movedVertices) {
        modal.meshVerticesOriginal.push_back(
            built.mesh.vertices[static_cast<size_t>(index)]);
    }
    modal.extrudeNormal = normal;
    modal.extrudeOriginalMesh = *object->mesh;
    modal.extrudeOriginalRenderers = object->meshRenderers;
    modal.extrudeOriginalSelection = state.editSelected;
    modal.extrudeOriginalHover = state.editHover;
    modal.extrudeLabel = std::move(label);

    // Commit the new topology to the live document. The modal's snapshots
    // above let Esc / RMB restore it exactly.
    *object->mesh = std::move(built.mesh);
    object->meshRenderers = std::move(built.renderers);
    state.editSelected = std::move(built.selection);
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.dirty = true;
    RefreshSceneTitle(panel);
    transformModal_ = std::move(modal);
    return true;
}

// ---------------------------------------------------------------------------
// Subdivide tool (D) and its bottom cut-count bar.
//
// Opening the tool immediately previews the remembered cut count. Digits type
// a new count in the bottom bar (with a cursor, Backspace and arrow keys, just
// like the G / R / S numeric HUD); arrow keys, +/- and the wheel step it. Every
// change re-runs the operation from the untouched pre-subdivide mesh, so
// previews never compound. Enter / left click commits a single history entry;
// Esc / right click restores mesh, renderers, selection and dirty state exactly.
// ---------------------------------------------------------------------------

std::string EditorWorkspace::SceneSubdivideHudText() const {
    if (!sceneSubdivide_.active) {
        return {};
    }
    std::string status = "细分 (" +
                         Shortcuts().Display(ShortcutAction::MeshEditSubdivide) +
                         ")   切割次数 " + std::to_string(sceneSubdivide_.cuts);
    if (!sceneSubdivide_.typedCuts.empty()) {
        status += "   输入: " + SceneSubdivideNumericField();
        status += "   Enter/LMB 确认 · Esc/RMB 取消 · ←/→ 光标 · Backspace 删除 · ↑/↓ 调整";
    } else {
        status += "   Enter/LMB 确认 · Esc/RMB 取消 · ↑/↓ 或滚轮调整 · 数字键输入刀数";
    }
    return status;
}

Rect EditorWorkspace::SceneSubdivideHudRect(const Panel& panel) const {
    if (!sceneSubdivide_.active || sceneSubdivide_.panelId != panel.id) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return {};
    }
    const std::string status = SceneSubdivideHudText();
    const int hudPx = Px(13.0f);
    const float textWidth = fonts_.Measure(status, kMeshFaceRegular, hudPx);
    return {body.x + S(12.0f), body.bottom() - S(46.0f),
            std::min(textWidth + S(24.0f), std::max(S(40.0f), body.w - S(24.0f))),
            S(32.0f)};
}

Rect EditorWorkspace::SceneSubdivideBarRect() const {
    if (!sceneSubdivide_.active) {
        return {};
    }
    const Panel* panel = FindPanel(sceneSubdivide_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    return SceneSubdivideHudRect(*panel);
}

bool EditorWorkspace::TryStartSceneSubdivide(const UiInput& input) {
    if (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle) {
        return false;
    }
    if (!MatchesShortcut(input, ShortcutAction::MeshEditSubdivide)) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (!body.contains(mouseX_, mouseY_)) {
        return false;
    }
    return BeginSceneSubdivide(*panel);
}

bool EditorWorkspace::BeginSceneSubdivide(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode) {
        return false;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const int cuts = std::max(sceneSubdivideCuts_, kSceneMeshSubdivideMinCuts);
    MeshSubdivideBuild built =
        BuildMeshSubdivide(*object, state.editSelectMode, state.editSelected, cuts);
    if (!built.ok) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }

    SceneSubdivideState modal;
    modal.active = true;
    modal.panelId = panel.id;
    modal.objectId = object->id;
    modal.mode = state.editSelectMode;
    modal.cuts = cuts;
    modal.originalMesh = *object->mesh;
    modal.originalRenderers = object->meshRenderers;
    modal.originalSelection = state.editSelected;
    modal.originalHover = state.editHover;
    modal.dirtyBefore = state.dirty;

    *object->mesh = std::move(built.mesh);
    object->meshRenderers = std::move(built.renderers);
    state.editSelected = std::move(built.selection);
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.dirty = true;
    RefreshSceneTitle(panel);
    sceneSubdivideCuts_ = cuts;
    sceneSubdivide_ = std::move(modal);
    return true;
}

void EditorWorkspace::SetSceneSubdivideCuts(Panel& panel, int cuts) {
    if (!sceneSubdivide_.active || sceneSubdivide_.panelId != panel.id) {
        return;
    }
    const int clamped = std::max(cuts, kSceneMeshSubdivideMinCuts);
    if (clamped == sceneSubdivide_.cuts) {
        return;
    }
    SceneObject* object = panel.scene.doc.FindObject(sceneSubdivide_.objectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    SceneObject source = *object;
    source.mesh = sceneSubdivide_.originalMesh;
    source.meshRenderers = sceneSubdivide_.originalRenderers;
    MeshSubdivideBuild built =
        BuildMeshSubdivide(source, sceneSubdivide_.mode, sceneSubdivide_.originalSelection,
                           clamped);
    if (!built.ok) {
        return;
    }
    *object->mesh = std::move(built.mesh);
    object->meshRenderers = std::move(built.renderers);
    panel.scene.editSelected = std::move(built.selection);
    panel.scene.editHover = -1;
    panel.scene.dirty = true;
    sceneSubdivide_.cuts = clamped;
    sceneSubdivideCuts_ = clamped;
    RefreshSceneTitle(panel);
}

void EditorWorkspace::ConfirmSceneSubdivide() {
    if (!sceneSubdivide_.active) {
        return;
    }
    Panel* panel = FindPanel(sceneSubdivide_.panelId);
    const int cuts = sceneSubdivide_.cuts;
    sceneSubdivide_ = SceneSubdivideState{};
    if (panel && panel->type == PanelType::SceneEditor && panel->scene.loaded) {
        std::string label = "细分";
        if (cuts > 1) {
            label += " " + std::to_string(cuts) + " 刀";
        }
        CommitSceneHistory(*panel, label);
    }
}

void EditorWorkspace::CancelSceneSubdivide() {
    if (!sceneSubdivide_.active) {
        return;
    }
    Panel* panel = FindPanel(sceneSubdivide_.panelId);
    SceneSubdivideState finished = std::move(sceneSubdivide_);
    sceneSubdivide_ = SceneSubdivideState{};
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return;
    }
    SceneUiState& state = panel->scene;
    SceneObject* object = state.doc.FindObject(finished.objectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    *object->mesh = std::move(finished.originalMesh);
    object->meshRenderers = std::move(finished.originalRenderers);
    state.editSelected = std::move(finished.originalSelection);
    state.editHover = finished.originalHover;
    state.dirty = finished.dirtyBefore;
    RefreshSceneTitle(*panel);
}

void EditorWorkspace::UpdateSceneSubdivideInput(const UiInput& input) {
    Panel* panel = FindPanel(sceneSubdivide_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        CancelSceneSubdivide();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE) || input.mousePressedRight) {
        CancelSceneSubdivide();
        return;
    }
    const bool confirm = input.mousePressed || ContainsKey(input, GLFW_KEY_ENTER) ||
                         ContainsKey(input, GLFW_KEY_KP_ENTER);

    const auto applyTypedCuts = [&]() {
        if (sceneSubdivide_.typedCuts.empty()) {
            return;
        }
        long long parsed = 0;
        for (char digit : sceneSubdivide_.typedCuts) {
            parsed = parsed * 10 + (digit - '0');
        }
        SetSceneSubdivideCuts(*panel,
                              static_cast<int>(std::min<long long>(
                                  parsed, std::numeric_limits<int>::max())));
    };
    const auto stepCuts = [&](int delta) {
        sceneSubdivide_.typedCuts.clear();
        sceneSubdivide_.typedCursor = 0;
        const int current = sceneSubdivide_.cuts;
        if (delta > 0 && current == std::numeric_limits<int>::max()) {
            return;
        }
        SetSceneSubdivideCuts(*panel,
                              std::max(kSceneMeshSubdivideMinCuts, current + delta));
    };
    const auto clampTypedCursor = [&]() {
        sceneSubdivide_.typedCursor =
            std::min(sceneSubdivide_.typedCursor, sceneSubdivide_.typedCuts.size());
    };
    const auto insertDigit = [&](char digit) {
        std::string& text = sceneSubdivide_.typedCuts;
        size_t& cursor = sceneSubdivide_.typedCursor;
        clampTypedCursor();
        if (text.empty()) {
            // The preview starts at the remembered count, but the first typed
            // digit starts a fresh number; zero cannot start a cut count.
            if (digit == '0') {
                return;
            }
            text.assign(1, digit);
            cursor = 1;
        } else {
            std::string candidate = text;
            candidate.insert(candidate.begin() + static_cast<std::ptrdiff_t>(cursor), digit);
            long long value = 0;
            for (char typed : candidate) {
                value = value * 10 + (typed - '0');
                if (value > std::numeric_limits<int>::max()) {
                    return;
                }
            }
            text = std::move(candidate);
            ++cursor;
        }
        applyTypedCuts();
    };

    if (!input.ctrl && !input.alt) {
        // Up / Down and +/- step the preview count and leave typed text mode.
        // With no step key the bar behaves like the G / R / S numeric field:
        // Left / Right move the caret, Home / End jump, Backspace / Delete
        // remove one digit, and digits are inserted at the caret.
        int step = 0;
        for (int key : input.keys) {
            if (key == GLFW_KEY_UP || key == GLFW_KEY_KP_ADD || key == GLFW_KEY_EQUAL) {
                step = 1;
            } else if (key == GLFW_KEY_DOWN || key == GLFW_KEY_KP_SUBTRACT ||
                       key == GLFW_KEY_MINUS) {
                step = -1;
            }
        }
        if (step != 0) {
            stepCuts(step);
        } else {
            std::string& text = sceneSubdivide_.typedCuts;
            size_t& cursor = sceneSubdivide_.typedCursor;
            clampTypedCursor();
            for (int key : input.keys) {
                if (key == GLFW_KEY_LEFT) {
                    if (cursor > 0) {
                        --cursor;
                    }
                } else if (key == GLFW_KEY_RIGHT) {
                    if (cursor < text.size()) {
                        ++cursor;
                    }
                } else if (key == GLFW_KEY_HOME) {
                    cursor = 0;
                } else if (key == GLFW_KEY_END) {
                    cursor = text.size();
                } else if (key == GLFW_KEY_BACKSPACE && cursor > 0) {
                    text.erase(cursor - 1, 1);
                    --cursor;
                } else if (key == GLFW_KEY_DELETE && cursor < text.size()) {
                    text.erase(cursor, 1);
                }
            }
            clampTypedCursor();
            if (!input.chars.empty()) {
                // Real keyboards deliver printable characters through GLFW's
                // character callback and key codes through its key callback in
                // the same frame. Prefer the characters for digits so a key is
                // never inserted twice.
                for (uint32_t codepoint : input.chars) {
                    if (codepoint >= '0' && codepoint <= '9') {
                        insertDigit(static_cast<char>(codepoint));
                    }
                }
            } else {
                // Automation and synthetic input sometimes provide key codes only.
                for (int key : input.keys) {
                    if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
                        insertDigit(static_cast<char>('0' + (key - GLFW_KEY_0)));
                    } else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) {
                        insertDigit(static_cast<char>('0' + (key - GLFW_KEY_KP_0)));
                    }
                }
            }
            if (!text.empty()) {
                applyTypedCuts();
            }
        }
    }
    // Wheel over the edit viewport adjusts the cut count; the bottom bar is
    // read-only like the transform HUD, so there is no panel hit test.
    if (!input.ctrl && !input.alt && std::fabs(input.scrollY) > 0.0001f &&
        SceneMeshViewportBody(*panel).contains(input.mouseX, input.mouseY)) {
        stepCuts(input.scrollY > 0.0f ? 1 : -1);
    }
    if (confirm) {
        ConfirmSceneSubdivide();
    }
}

bool EditorWorkspace::HandleSceneMeshEditInput(const UiInput& input) {
    // The divider between the 3D view and the UV editor belongs to the
    // workspace splitters: let the generic press / drag driver own it instead
    // of starting a viewport marquee or a UV box on either side of its hit area.
    if (activeSceneUvSplitter_.panelId >= 0) {
        return false;
    }
    if (input.mousePressed && SceneMaterialUvSplitterAt(mouseX_, mouseY_) >= 0) {
        return false;
    }
    if (sceneUvBox_.active && HandleSceneMaterialUvInput(input)) {
        return true;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    // Let the generic marquee driver finish a release once a mesh-edit drag
    // has started.
    if (sceneMarquee_.pressed && sceneMarquee_.meshEdit) {
        return false;
    }
    SceneUiState& state = panel->scene;
    if (state.materialMode && HandleSceneMaterialUvInput(input)) {
        return true;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    const bool overBody = body.w > 0.0f && body.h > 0.0f && body.contains(mouseX_, mouseY_);
    bool handled = false;

    if (input.mousePressed && overBody) {
        // Mode capsule: 物体模式 | 编辑模式 | 材质设置.
        for (int i = 0; i < 3; ++i) {
            const Rect segment =
                SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
            if (segment.w > 0.0f && segment.contains(input.mouseX, input.mouseY)) {
                (void)SetSceneViewportMode(*panel, static_cast<SceneViewportMode>(i));
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                ComputeLayout();
                UpdateCursor();
                return true;
            }
        }
        if (state.editMode) {
            for (int i = 0; i < 3; ++i) {
                const Rect tab = SceneEditSelectModeRect(panel->id,
                                                        static_cast<SceneMeshSelectMode>(i));
                if (tab.w > 0.0f && tab.contains(input.mouseX, input.mouseY)) {
                    SetSceneMeshEditSelectionMode(*panel, static_cast<SceneMeshSelectMode>(i));
                    return true;
                }
            }
            const Rect extrudeButton = SceneEditExtrudeButtonRect(panel->id);
            if (extrudeButton.w > 0.0f &&
                extrudeButton.contains(input.mouseX, input.mouseY)) {
                // Left-column tool button: same operation as the E shortcut.
                (void)StartSceneExtrudeModal(*panel);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            const Rect subdivideButton = SceneEditSubdivideButtonRect(panel->id);
            if (subdivideButton.w > 0.0f &&
                subdivideButton.contains(input.mouseX, input.mouseY)) {
                // Same operator panel as the D shortcut.
                (void)BeginSceneSubdivide(*panel);
                ComputeLayout();
                UpdateCursor();
                return true;
            }
            state.editHover = -1;
            if (TryBeginSceneMeshEditDrag(*panel, input)) {
                return true;
            }
        } else if (state.materialMode) {
            const std::vector<Rect> buttons = SceneMaterialButtonRects(*panel);
            for (size_t i = 0; i < buttons.size(); ++i) {
                if (buttons[i].contains(input.mouseX, input.mouseY)) {
                    (void)AssignSelectedFacesToMaterialRenderer(panel->id,
                                                                static_cast<int>(i));
                    ComputeLayout();
                    UpdateCursor();
                    return true;
                }
            }
            state.editHover = -1;
            if (TryBeginSceneMeshEditDrag(*panel, input)) {
                return true;
            }
        }
    }

    // Every key below comes from the ShortcutManager, so rebinding an action
    // in 个性设置 takes effect immediately in Edit Mode and Material Mode.
    if (MatchesShortcut(input, ShortcutAction::MeshEditToggle)) {
        if (state.editMode) {
            ExitSceneMeshEditMode(*panel);
        } else if (state.materialMode) {
            ExitSceneMaterialMode(*panel);
        } else {
            (void)EnterSceneMeshEditMode(*panel);
        }
        handled = true;
    } else if (state.materialMode) {
        // Material Mode: 1..9 (main row only) assign the selected faces.
        for (int i = 0; i < 9; ++i) {
            if (MatchesShortcut(input, MaterialAssignAction(i))) {
                (void)AssignSelectedFacesToMaterialRenderer(panel->id, i);
                handled = true;
                break;
            }
        }
        if (!handled) {
            const SceneObject* object = state.doc.FindObject(state.editObjectId);
            const size_t faces =
                object && object->mesh.has_value() ? object->mesh->polygons.size() : 0;
            if (MatchesShortcut(input, ShortcutAction::MeshEditSelectAll, false, true)) {
                state.editSelected.clear();
                for (size_t i = 0; i < faces; ++i) {
                    state.editSelected.insert(static_cast<int>(i));
                }
                state.editHover = -1;
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::MeshEditDeselectAll)) {
                state.editSelected.clear();
                state.editHover = -1;
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::MeshEditInvertSelection)) {
                for (size_t i = 0; i < faces; ++i) {
                    const int index = static_cast<int>(i);
                    if (state.editSelected.count(index) > 0) {
                        state.editSelected.erase(index);
                    } else {
                        state.editSelected.insert(index);
                    }
                }
                state.editHover = -1;
                handled = true;
            } else if (overBody &&
                       (MatchesShortcut(input, ShortcutAction::SceneGrab) ||
                        MatchesShortcut(input, ShortcutAction::SceneRotate) ||
                        MatchesShortcut(input, ShortcutAction::SceneScale) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditExtrude) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditSubdivide) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditDelete) ||
                        MatchesShortcut(input, ShortcutAction::MeshEditDeleteAlt))) {
                // Material Mode never edits geometry or objects; consume these
                // keys as no-ops so they cannot fall through to the outliner.
                handled = true;
            }
        }
    } else if (state.editMode) {
        const SceneObject* object = state.doc.FindObject(state.editObjectId);
        const bool hasMesh = object && object->mesh.has_value();
        const size_t count =
            hasMesh ? EditElementCount(*object->mesh, state.editSelectMode) : 0;
        if (overBody && (MatchesShortcut(input, ShortcutAction::MeshEditDelete) ||
                         MatchesShortcut(input, ShortcutAction::MeshEditDeleteAlt))) {
            // Editing deleting removes mesh elements, never the active object.
            // With an empty selection this is still consumed as a no-op so
            // the outliner's object-delete shortcut cannot fire by accident.
            (void)DeleteSceneMeshEditSelection(*panel);
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectVertex)) {
            SetSceneMeshEditSelectionMode(*panel, SceneMeshSelectMode::Vertex);
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectEdge)) {
            SetSceneMeshEditSelectionMode(*panel, SceneMeshSelectMode::Edge);
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectFace)) {
            SetSceneMeshEditSelectionMode(*panel, SceneMeshSelectMode::Face);
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditSelectAll, false, true)) {
            state.editSelected.clear();
            for (size_t i = 0; i < count; ++i) {
                state.editSelected.insert(static_cast<int>(i));
            }
            state.editHover = -1;
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditDeselectAll)) {
            state.editSelected.clear();
            state.editHover = -1;
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::MeshEditInvertSelection)) {
            for (size_t i = 0; i < count; ++i) {
                const int index = static_cast<int>(i);
                if (state.editSelected.count(index) > 0) {
                    state.editSelected.erase(index);
                } else {
                    state.editSelected.insert(index);
                }
            }
            state.editHover = -1;
            handled = true;
        } else if (MatchesShortcut(input, ShortcutAction::SceneGrab) ||
                   MatchesShortcut(input, ShortcutAction::SceneRotate) ||
                   MatchesShortcut(input, ShortcutAction::SceneScale) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditExtrude) ||
                   MatchesShortcut(input, ShortcutAction::MeshEditSubdivide)) {
            // TryStartSceneTransformModal and TryStartSceneExtrudeModal already
            // had the first chance. With nothing selected these are a harmless
            // no-op instead of leaking into the outliner's type-ahead search.
            handled = true;
        }
    }
    if (handled) {
        if (state.materialMode) {
            SyncSceneUvFromMaterialSelection(*panel);
        }
        ComputeLayout();
        UpdateCursor();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Shaded software mesh renderer
// ---------------------------------------------------------------------------

namespace {

struct SceneMeshOutlineSegment {
    Vec3 a{};
    Vec3 b{};
    Color color{};
};

// Reused across frames; DrawSceneMeshObjects fills it and the separate
// DrawSceneMeshOutlines pass emits it after the depth-tested ground grid.
std::vector<SceneMeshOutlineSegment>& SceneMeshOutlineScratch() {
    static thread_local std::vector<SceneMeshOutlineSegment> outlines;
    return outlines;
}

} // namespace

void EditorWorkspace::DrawSceneMeshObjects(DrawList& drawList, const Panel& panel,
                                           SceneViewportDepthView* depthView) const {
    if (depthView != nullptr) {
        *depthView = SceneViewportDepthView{};
    }
    const SceneUiState& state = panel.scene;
    const SceneDocument& doc = state.doc;
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    const float solidCell = std::max(1.0f, scale_);
    const int solidWidth = std::max(0, static_cast<int>(std::ceil(body.w / solidCell)));
    const int solidHeight = std::max(0, static_cast<int>(std::ceil(body.h / solidCell)));
    const bool rasterValid = solidWidth > 0 && solidHeight > 0 && solidWidth <= 8192 &&
                             solidHeight <= 8192;
    const size_t solidCells =
        rasterValid ? static_cast<size_t>(solidWidth) * static_cast<size_t>(solidHeight) : 0;
    constexpr uint32_t kNoShadedSurface = 0xFFFFFFFFu;
    using ShadedSurface = MeshShadedSurface;
    // The software rasteriser owns several megabytes of per-pixel buffers.
    // Reusing them across frames keeps their pages mapped and avoids paying
    // allocation / first-touch faults every time the viewport is drawn.
    struct MeshDrawScratch {
        std::vector<float> solidDepth;
        std::vector<Color> solidColors;
        std::vector<uint32_t> solidSurfaces;
        std::vector<uint8_t> solidFrontFaces;
        std::vector<Vec3> solidWorldPositions;
        std::vector<Color> solidAlbedos;
        std::vector<Vec3> solidNormals;
        std::vector<ShadedSurface> shadedSurfaces;
        std::vector<MeshShadowObject> shadowCasters;
        std::unordered_map<int, int> shadowCasterIndexByObject;
        std::vector<float> shadowVisibility;
        std::vector<float> shadowFiltered;
        std::vector<SolidRect> solidRects;
        std::vector<std::vector<SolidRect>> solidRectChunks;
        std::vector<MeshEditSolidTriangle> solidTriangles;
        // Staging mirrors for the Vulkan shadow compute pass. Kept alongside
        // the software buffers so switching between GPU and CPU never
        // reallocates every frame.
        std::vector<GpuShadowSurface> gpuSurfaces;
        std::vector<uint32_t> gpuSurfaceShadowCapable;
        std::vector<GpuShadowLight> gpuLights;
        std::vector<GpuShadowCaster> gpuCasters;
        std::vector<GpuShadowNode> gpuNodes;
        std::vector<int> gpuOrder;
        std::vector<GpuShadowTriangle> gpuTriangles;
    };
    static thread_local MeshDrawScratch scratch;
    std::vector<float>& solidDepth = scratch.solidDepth;
    std::vector<Color>& solidColors = scratch.solidColors;
    std::vector<uint32_t>& solidSurfaces = scratch.solidSurfaces;
    std::vector<uint8_t>& solidFrontFaces = scratch.solidFrontFaces;
    std::vector<Vec3>& solidWorldPositions = scratch.solidWorldPositions;
    std::vector<Color>& solidAlbedos = scratch.solidAlbedos;
    std::vector<Vec3>& solidNormals = scratch.solidNormals;
    // The rasteriser fills (and clears) these buffers row by row so the clear
    // pass runs on all workers and stays cache-warm for the triangles that
    // follow. Only resize here; contents are produced inside the rasteriser.
    solidDepth.resize(solidCells);
    solidColors.resize(solidCells);
    solidFrontFaces.resize(solidCells);
    scratch.solidAlbedos.resize(solidCells);
    std::vector<SceneMeshOutlineSegment>& outlines = SceneMeshOutlineScratch();
    outlines.clear();
    scratch.solidRects.clear();
    scratch.solidTriangles.clear();
    const std::vector<MeshShadeLight> shadeLights = CollectMeshShadeLights(doc);
    std::vector<ShadedSurface>& shadedSurfaces = scratch.shadedSurfaces;
    shadedSurfaces.clear();
    bool anySurfaceNeedsShadows = false;
    bool anyTexturedSurface = false;
    bool anySmoothSurface = false;
    bool anySmoothSurfaceNeedsShadows = false;
    // Occluders for projected shadows: only enabled renderers that opted into
    // casting shadows contribute their world-space triangles.
    std::vector<MeshShadowObject>& shadowCasters = scratch.shadowCasters;
    shadowCasters.clear();
    std::unordered_map<int, int>& shadowCasterIndexByObject = scratch.shadowCasterIndexByObject;
    shadowCasterIndexByObject.clear();
    if (!shadeLights.empty()) {
        for (const SceneObject& object : doc.Objects()) {
            if (!object.mesh.has_value() || object.mesh->polygons.empty() ||
                object.meshRenderers.empty()) {
                continue;
            }
            const SceneMesh& mesh = *object.mesh;
            const Mat4 world = doc.WorldMatrix(object.id);
            const std::vector<int> owners = BuildFaceRendererOwners(object);
            MeshShadowObject caster;
            for (size_t polygonIndex = 0; polygonIndex < mesh.polygons.size(); ++polygonIndex) {
                // Every renderer casts and receives shadows; those old switches
                // were removed with the other per-renderer material fields.
                const int owner = polygonIndex < owners.size() ? owners[polygonIndex] : -1;
                if (owner < 0 || static_cast<size_t>(owner) >= object.meshRenderers.size()) {
                    continue;
                }
                const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
                if (polygon.size() < 3) {
                    continue;
                }
                bool polygonValid = true;
                for (uint32_t corner : polygon) {
                    if (corner >= mesh.vertices.size()) {
                        polygonValid = false;
                        break;
                    }
                }
                if (!polygonValid) {
                    continue;
                }
                const int shadowPolygonIndex = static_cast<int>(caster.polygons.size());
                const int firstVertex = static_cast<int>(caster.polygonVertices.size());
                for (uint32_t corner : polygon) {
                    caster.polygonVertices.push_back(MeshTransformPoint(world, mesh.vertices[corner]));
                }
                MeshShadowPolygon shadowPolygon;
                shadowPolygon.firstVertex = firstVertex;
                shadowPolygon.vertexCount = static_cast<int>(polygon.size());
                shadowPolygon.firstTriangle = static_cast<int>(caster.triangles.size());
                caster.polygons.push_back(shadowPolygon);
                const std::vector<uint32_t> triangles =
                    SceneMeshTriangulatePolygon(mesh.vertices, polygon);
                for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                    const uint32_t ia = triangles[t];
                    const uint32_t ib = triangles[t + 1];
                    const uint32_t ic = triangles[t + 2];
                    if (ia == ib || ib == ic || ia == ic || ia >= mesh.vertices.size() ||
                        ib >= mesh.vertices.size() || ic >= mesh.vertices.size()) {
                        continue;
                    }
                    const Vec3 wa = MeshTransformPoint(world, mesh.vertices[ia]);
                    const Vec3 wb = MeshTransformPoint(world, mesh.vertices[ib]);
                    const Vec3 wc = MeshTransformPoint(world, mesh.vertices[ic]);
                    const Vec3 normal = MeshCross(MeshSub(wb, wa), MeshSub(wc, wa));
                    if (MeshDot(normal, normal) < 1.0e-16f) {
                        continue;
                    }
                    MeshShadowTriangle shadowTriangle;
                    shadowTriangle.a = wa;
                    shadowTriangle.b = wb;
                    shadowTriangle.c = wc;
                    shadowTriangle.edge1 = MeshSub(wb, wa);
                    shadowTriangle.edge2 = MeshSub(wc, wa);
                    shadowTriangle.boundsMin = {std::min({wa.x, wb.x, wc.x}),
                                                std::min({wa.y, wb.y, wc.y}),
                                                std::min({wa.z, wb.z, wc.z})};
                    shadowTriangle.boundsMax = {std::max({wa.x, wb.x, wc.x}),
                                                std::max({wa.y, wb.y, wc.y}),
                                                std::max({wa.z, wb.z, wc.z})};
                    shadowTriangle.polygonIndex = shadowPolygonIndex;
                    caster.triangles.push_back(shadowTriangle);
                    MeshShadowObjectAddPoint(caster, wa);
                    MeshShadowObjectAddPoint(caster, wb);
                    MeshShadowObjectAddPoint(caster, wc);
                }
                caster.polygons[static_cast<size_t>(shadowPolygonIndex)].triangleCount =
                    static_cast<int>(caster.triangles.size()) -
                    caster.polygons[static_cast<size_t>(shadowPolygonIndex)].firstTriangle;
            }
            if (!caster.triangles.empty()) {
                if (MeshIsConvexClosed(mesh) && caster.triangles.size() == 12) {
                    const Vec3 extent = MeshSub(caster.boundsMax, caster.boundsMin);
                    const float epsilon =
                        1.0e-4f * std::max({1.0f, extent.x, extent.y, extent.z});
                    const auto cornerMask = [&](const Vec3& point, int& mask) {
                        mask = 0;
                        const float coordinates[3] = {point.x, point.y, point.z};
                        const float minimums[3] = {caster.boundsMin.x, caster.boundsMin.y,
                                                   caster.boundsMin.z};
                        const float maximums[3] = {caster.boundsMax.x, caster.boundsMax.y,
                                                   caster.boundsMax.z};
                        for (int axis = 0; axis < 3; ++axis) {
                            if (std::fabs(coordinates[axis] - minimums[axis]) <= epsilon) {
                                mask |= 1 << (axis * 2);
                            } else if (std::fabs(coordinates[axis] - maximums[axis]) <= epsilon) {
                                mask |= 2 << (axis * 2);
                            } else {
                                return false;
                            }
                        }
                        return true;
                    };
                    bool cornersUsed[64] = {};
                    bool isBox = true;
                    for (const MeshShadowTriangle& triangle : caster.triangles) {
                        int masks[3] = {};
                        isBox = isBox && cornerMask(triangle.a, masks[0]) &&
                                cornerMask(triangle.b, masks[1]) &&
                                cornerMask(triangle.c, masks[2]);
                        if (!isBox) {
                            break;
                        }
                        for (int mask : masks) {
                            cornersUsed[mask] = true;
                        }
                    }
                    for (int corner = 0; corner < 8 && isBox; ++corner) {
                        const int mask = ((corner & 1) ? 2 : 1) | ((corner & 2) ? 8 : 4) |
                                         ((corner & 4) ? 32 : 16);
                        isBox = cornersUsed[mask];
                    }
                caster.solidBounds = isBox;
                }
                if (!caster.solidBounds && caster.triangles.size() > 1) {
                    caster.bvhNodes.reserve(caster.triangles.size() * 2);
                    caster.bvhOrder.resize(caster.triangles.size());
                    for (size_t i = 0; i < caster.bvhOrder.size(); ++i) {
                        caster.bvhOrder[i] = static_cast<int>(i);
                    }
                    BuildMeshShadowBvh(caster, 0, static_cast<int>(caster.triangles.size()));
                }
                constexpr float kBoundsPadding = 1.0e-4f;
                caster.boundsMin = MeshSub(caster.boundsMin,
                                           {kBoundsPadding, kBoundsPadding, kBoundsPadding});
                caster.boundsMax = MeshAdd(caster.boundsMax,
                                           {kBoundsPadding, kBoundsPadding, kBoundsPadding});
                shadowCasterIndexByObject[object.id] =
                    static_cast<int>(shadowCasters.size());
                shadowCasters.push_back(std::move(caster));
            }
        }
    }
    for (const SceneObject& object : doc.Objects()) {
        if (!object.mesh.has_value() || object.mesh->polygons.empty()) {
            continue;
        }
        const bool editing = state.editMode && state.editObjectId == object.id;
        const bool material = state.materialMode && state.editObjectId == object.id;
        const bool rendered = SceneObjectHasEnabledMeshRenderer(object);
        if (!editing && !material && !rendered) {
            continue;
        }
        const SceneMeshRenderer defaultRenderer = MakeDefaultSceneMeshRenderer();
        const std::vector<int> owners = BuildFaceRendererOwners(object);
        // Resolve each renderer's material once per object (not per polygon):
        // realtime entries are cached until the material file changes, baked
        // entries until their PNGs change.
        std::vector<SceneMaterialRuntimePtr> rendererMaterials;
        rendererMaterials.reserve(object.meshRenderers.size());
        for (const SceneMeshRenderer& item : object.meshRenderers) {
            rendererMaterials.push_back(
                AcquireSceneMaterialRuntime(projectRoot_, item.materialFile, item.materialMode));
        }
        const SceneMesh& mesh = *object.mesh;
        const Mat4 world = doc.WorldMatrix(object.id);
        const float determinantSign = MeshDet3(world) < 0.0f ? -1.0f : 1.0f;
        const bool convexClosed = MeshIsConvexClosed(mesh);
        bool cullBackFaces = false;
        if (convexClosed) {
            Vec3 boundsMin{std::numeric_limits<float>::infinity(),
                           std::numeric_limits<float>::infinity(),
                           std::numeric_limits<float>::infinity()};
            Vec3 boundsMax{-std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity()};
            for (const Vec3& vertex : mesh.vertices) {
                const Vec3 point = MeshTransformPoint(world, vertex);
                boundsMin.x = std::min(boundsMin.x, point.x);
                boundsMin.y = std::min(boundsMin.y, point.y);
                boundsMin.z = std::min(boundsMin.z, point.z);
                boundsMax.x = std::max(boundsMax.x, point.x);
                boundsMax.y = std::max(boundsMax.y, point.y);
                boundsMax.z = std::max(boundsMax.z, point.z);
            }
            const bool eyeInsideBounds =
                camera.eye.x >= boundsMin.x && camera.eye.x <= boundsMax.x &&
                camera.eye.y >= boundsMin.y && camera.eye.y <= boundsMax.y &&
                camera.eye.z >= boundsMin.z && camera.eye.z <= boundsMax.z;
            cullBackFaces = !eyeInsideBounds;
        }
        const bool selected = state.selected.count(object.id) > 0 || state.activeObject == object.id;
        const bool hovered = hoverSceneObjectId_ == object.id && !editing && !material;
        // Blender-style Shade Smooth: average every face's (area-weighted
        // Newell) outward normal onto its corners. Shared vertices make the
        // normals continuous across edges, which the rasteriser interpolates
        // per pixel. Edit Mode keeps its flat per-face shading so the wire and
        // orange selection overlays stay crisp.
        const bool smoothEnabled = mesh.smoothShading && !editing;
        std::vector<Vec3> smoothVertexNormals;
        if (smoothEnabled) {
            smoothVertexNormals.assign(mesh.vertices.size(), Vec3{});
            for (const std::vector<uint32_t>& polygon : mesh.polygons) {
                if (polygon.size() < 3) {
                    continue;
                }
                bool polygonValid = true;
                for (uint32_t corner : polygon) {
                    if (corner >= mesh.vertices.size()) {
                        polygonValid = false;
                        break;
                    }
                }
                if (!polygonValid) {
                    continue;
                }
                Vec3 rawFaceNormal{};
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    const Vec3 a = MeshTransformPoint(world, mesh.vertices[polygon[corner]]);
                    const Vec3 b = MeshTransformPoint(
                        world, mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
                    rawFaceNormal.x += (a.y - b.y) * (a.z + b.z);
                    rawFaceNormal.y += (a.z - b.z) * (a.x + b.x);
                    rawFaceNormal.z += (a.x - b.x) * (a.y + b.y);
                }
                if (MeshDot(rawFaceNormal, rawFaceNormal) < 1.0e-16f) {
                    continue;
                }
                const Vec3 weightedNormal = MeshScale(rawFaceNormal, determinantSign);
                for (uint32_t corner : polygon) {
                    smoothVertexNormals[corner] =
                        MeshAdd(smoothVertexNormals[corner], weightedNormal);
                }
            }
            for (Vec3& normal : smoothVertexNormals) {
                normal = MeshNormalize(normal);
            }
        }
        std::vector<std::array<uint32_t, 3>> frontTriangles;
        // Shade one polygon as one face. Triangulation is only a rasterisation
        // detail: after editing, a quad can become non-planar, and shading its
        // two ear-clipped triangles with different normals would draw a fake
        // diagonal edge through the middle of the face. Use the n-gon's own
        // (Newell) normal and colour for every triangle instead, so a face
        // stays visibly one face just like Blender's flat-shaded solid mode.
        for (size_t polygonIndex = 0; polygonIndex < mesh.polygons.size(); ++polygonIndex) {
            const int owner = polygonIndex < owners.size() ? owners[polygonIndex] : -1;
            const SceneMeshRenderer& renderer =
                owner >= 0 && static_cast<size_t>(owner) < object.meshRenderers.size()
                    ? object.meshRenderers[static_cast<size_t>(owner)]
                    : defaultRenderer;
            const SceneMaterialRuntimePtr materialRuntime =
                owner >= 0 && static_cast<size_t>(owner) < rendererMaterials.size()
                    ? rendererMaterials[static_cast<size_t>(owner)]
                    : nullptr;
            const bool materialValid = materialRuntime && materialRuntime->valid &&
                                       materialRuntime->baseColor &&
                                       materialRuntime->baseColor->Valid();
            const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
            if (polygon.size() < 3) {
                continue;
            }
            // Bound renderers take their surface appearance exclusively from
            // the material runtime (realtime GPU evaluation or baked PNG
            // maps). Renderers without a material file (the default for every
            // newly created 形状 object) keep the previous Blender solid-mode
            // look: a neutral white material lit by the scene lights.
            Vec3 base{0.84f, 0.86f, 0.90f};
            if (materialValid) {
                base = {materialRuntime->averageBaseColor[0],
                        materialRuntime->averageBaseColor[1],
                        materialRuntime->averageBaseColor[2]};
            }
            SceneTexturePtr effectiveTexture;
            bool previewGrid = false;
            if (materialValid) {
                effectiveTexture = materialRuntime->baseColor;
            } else if (material || !TrimSceneMaterialFile(renderer.materialFile).empty()) {
                // Material Mode previews an unusable material binding with
                // the built-in UV grid. A renderer that is bound to a
                // material file keeps that same textured preview in Object
                // and Edit Mode (for example a missing/unreadable .imaterial,
                // an invalid graph, a failed GPU evaluation or a Baked
                // renderer that has not been baked yet) instead of turning
                // into an untextured flat surface after changing modes.
                // Renderers with an intentionally empty material file remain
                // on the neutral studio fallback shading.
                effectiveTexture = MakeBuiltinSceneTexture("uv_grid");
                previewGrid = true;
            }
            const bool textured = effectiveTexture != nullptr;
            (void)previewGrid;
            const Vec3 albedoTint{1.0f, 1.0f, 1.0f};
            const float materialMetallic =
                materialValid ? materialRuntime->averageMetallic : 0.0f;
            const float materialSmoothness =
                materialValid ? materialRuntime->smoothness : 0.5f;
            const Vec3 materialEmission =
                materialValid ? Vec3{materialRuntime->emissionAverage[0],
                                     materialRuntime->emissionAverage[1],
                                     materialRuntime->emissionAverage[2]}
                              : Vec3{};
            if (editing) {
                if (!materialValid) {
                    // Unmaterialed geometry keeps a neutral Edit Mode base so
                    // the wire and orange selection overlays stay readable.
                    // Materialed geometry keeps its real colour and texture.
                    base = {base.x * 0.72f + 0.16f, base.y * 0.72f + 0.16f,
                            base.z * 0.72f + 0.16f};
                }
            } else if (selected) {
                base = {base.x * 0.90f + 0.055f, base.y * 0.90f + 0.055f,
                        base.z * 0.90f + 0.055f};
            } else if (hovered) {
                base = {base.x * 0.97f + 0.035f, base.y * 0.97f + 0.035f,
                        base.z * 0.97f + 0.035f};
            }
            bool valid = true;
            for (uint32_t corner : polygon) {
                if (corner >= mesh.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }
            Vec3 rawFaceNormal{};
            Vec3 centroid{};
            for (size_t corner = 0; corner < polygon.size(); ++corner) {
                const Vec3 a = MeshTransformPoint(world, mesh.vertices[polygon[corner]]);
                const Vec3 b =
                    MeshTransformPoint(world, mesh.vertices[polygon[(corner + 1) % polygon.size()]]);
                rawFaceNormal.x += (a.y - b.y) * (a.z + b.z);
                rawFaceNormal.y += (a.z - b.z) * (a.x + b.x);
                rawFaceNormal.z += (a.x - b.x) * (a.y + b.y);
                centroid = MeshAdd(centroid, a);
            }
            if (MeshDot(rawFaceNormal, rawFaceNormal) < 1.0e-16f) {
                continue;
            }
            const Vec3 outwardNormal = MeshNormalize(MeshScale(rawFaceNormal, determinantSign));
            centroid = MeshScale(centroid, 1.0f / static_cast<float>(polygon.size()));
            const Vec3 view = camera.perspective
                                  ? MeshNormalize(MeshSub(camera.eye, centroid))
                                  : MeshScale(camera.forward, -1.0f);
            // Surfaces are two-sided. The back of an open mesh (the inside of
            // a cube with a removed face) is shaded with its normal flipped
            // toward the viewer instead of being dropped by back-face culling;
            // front-to-back ordering still lets nearer faces cover it.
            const bool frontFacing = MeshDot(outwardNormal, view) > 0.0001f;
            if (cullBackFaces && !frontFacing) {
                continue;
            }
            const Vec3 shadingNormal = frontFacing ? outwardNormal : MeshScale(outwardNormal, -1.0f);
            MeshFaceShade faceShade;
            Color faceColor{};
            if (!smoothEnabled) {
                faceShade = BuildMeshFaceShade(centroid, shadingNormal, view,
                                               textured ? albedoTint : base, materialMetallic,
                                               materialSmoothness, shadeLights);
                faceColor = textured ? Color{} : faceShade.Evaluate(nullptr);
            }
            Color tintColor{0x6F, 0xAE, 0xFF, 255};
            float tintAmount = 0.0f;
            if (!editing && !material && selected) {
                tintAmount = 0.055f;
                if (!smoothEnabled) {
                    faceColor = Mix(faceColor, tintColor, tintAmount);
                }
            }
            uint32_t surfaceIndex = kNoShadedSurface;
            Vec3 textureLightMul{1.0f, 1.0f, 1.0f};
            Vec3 textureLightAdd{};
            if (rasterValid) {
                ShadedSurface surface;
                surface.tintColor = tintColor;
                surface.tintAmount = tintAmount;
                surface.textured = textured;
                surface.texture = effectiveTexture;
                surface.emissive = materialEmission;
                surface.smooth = smoothEnabled;
                if (smoothEnabled) {
                    surface.shade = BuildMeshSmoothSurfaceShade(
                        textured ? albedoTint : base, materialMetallic, materialSmoothness,
                        shadeLights);
                    // Outward polygon normal doubles as the fallback if a
                    // vertex has no usable averaged normal.
                    surface.shade.normal = outwardNormal;
                    surface.shade.viewDirection = view;
                    anySmoothSurface = true;
                } else {
                    surface.shade = std::move(faceShade);
                }
                anyTexturedSurface = anyTexturedSurface || textured;
                if (convexClosed) {
                    const auto found = shadowCasterIndexByObject.find(object.id);
                    if (found != shadowCasterIndexByObject.end()) {
                        surface.skipCasterIndex = found->second;
                    }
                }
                if (!shadowCasters.empty()) {
                    for (const MeshFaceShadeLight& entry : surface.shade.lights) {
                        if (entry.shadowCapable) {
                            surface.needsShadows = true;
                            anySurfaceNeedsShadows = true;
                            if (smoothEnabled) {
                                anySmoothSurfaceNeedsShadows = true;
                            }
                            break;
                        }
                    }
                }
                if (textured && !smoothEnabled) {
                    surface.shade.TexturedAffine(surface.textureMul, surface.textureAdd);
                    // Fold the object-selection tint into the affine response
                    // so the parallel raster pass writes the final colour.
                    const float keep = 1.0f - tintAmount;
                    textureLightMul = {surface.textureMul.x * keep,
                                       surface.textureMul.y * keep,
                                       surface.textureMul.z * keep};
                    textureLightAdd = {
                        surface.textureAdd.x * keep +
                            (static_cast<float>(tintColor.r) / 255.0f) * tintAmount,
                        surface.textureAdd.y * keep +
                            (static_cast<float>(tintColor.g) / 255.0f) * tintAmount,
                        surface.textureAdd.z * keep +
                            (static_cast<float>(tintColor.b) / 255.0f) * tintAmount};
                    // Emission is self-lit: it bypasses scene light and shadows.
                    textureLightAdd.x += surface.emissive.x;
                    textureLightAdd.y += surface.emissive.y;
                    textureLightAdd.z += surface.emissive.z;
                }
                surfaceIndex = static_cast<uint32_t>(shadedSurfaces.size());
                shadedSurfaces.push_back(std::move(surface));
            }
            const std::vector<uint32_t> triangles =
                SceneMeshTriangulatePolygon(mesh.vertices, polygon);
            const std::vector<Vec2> fallbackUVs =
                (polygonIndex < mesh.polygonUVs.size() &&
                 mesh.polygonUVs[polygonIndex].size() == polygon.size())
                    ? std::vector<Vec2>{}
                    : SceneMeshDefaultFaceUVs(mesh.vertices, polygon);
            const std::vector<Vec2>& polygonUVs =
                fallbackUVs.empty() ? mesh.polygonUVs[polygonIndex] : fallbackUVs;
            const auto transformedUV = [&](uint32_t vertex) {
                for (size_t corner = 0; corner < polygon.size(); ++corner) {
                    if (polygon[corner] == vertex) {
                        const Vec2 uv = corner < polygonUVs.size() ? polygonUVs[corner]
                                                                   : Vec2{};
                        return uv;
                    }
                }
                return Vec2{};
            };
            for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                const uint32_t ia = triangles[t];
                const uint32_t ib = triangles[t + 1];
                const uint32_t ic = triangles[t + 2];
                if (ia == ib || ib == ic || ia == ic) {
                    continue;
                }
                const Vec3 wa = MeshTransformPoint(world, mesh.vertices[ia]);
                const Vec3 wb = MeshTransformPoint(world, mesh.vertices[ib]);
                const Vec3 wc = MeshTransformPoint(world, mesh.vertices[ic]);
                const Vec3 rawTriangleNormal = MeshCross(MeshSub(wb, wa), MeshSub(wc, wa));
                if (MeshDot(rawTriangleNormal, rawTriangleNormal) < 1.0e-16f) {
                    continue;
                }
                const Vec2 uva = textured ? transformedUV(ia) : Vec2{};
                const Vec2 uvb = textured ? transformedUV(ib) : Vec2{};
                const Vec2 uvc = textured ? transformedUV(ic) : Vec2{};
                // Averaged outward normals of the three corners. A corner
                // without a usable smooth normal falls back to the polygon's
                // own outward normal so it can never produce NaNs.
                Vec3 normalA = outwardNormal;
                Vec3 normalB = outwardNormal;
                Vec3 normalC = outwardNormal;
                if (smoothEnabled) {
                    if (ia < smoothVertexNormals.size() &&
                        MeshDot(smoothVertexNormals[ia], smoothVertexNormals[ia]) > 0.5f) {
                        normalA = smoothVertexNormals[ia];
                    }
                    if (ib < smoothVertexNormals.size() &&
                        MeshDot(smoothVertexNormals[ib], smoothVertexNormals[ib]) > 0.5f) {
                        normalB = smoothVertexNormals[ib];
                    }
                    if (ic < smoothVertexNormals.size() &&
                        MeshDot(smoothVertexNormals[ic], smoothVertexNormals[ic]) > 0.5f) {
                        normalC = smoothVertexNormals[ic];
                    }
                }
                // Keep the part of a triangle in front of the near plane. A
                // first-person camera inside a mesh has every surrounding wall
                // crossing this plane; dropping the whole triangle would leave
                // only the few faces whose corners all stay in front.
                SceneClippedVertex clipped[4];
                const int count = SceneClipTriangleNear(
                    camera, wa, wb, wc, clipped, textured ? &uva : nullptr,
                    textured ? &uvb : nullptr, textured ? &uvc : nullptr,
                    smoothEnabled ? &normalA : nullptr,
                    smoothEnabled ? &normalB : nullptr,
                    smoothEnabled ? &normalC : nullptr);
                for (int k = 1; k + 1 < count; ++k) {
                    const SceneClippedVertex& ca = clipped[0];
                    const SceneClippedVertex& cb = clipped[k];
                    const SceneClippedVertex& cc = clipped[k + 1];
                    if (rasterValid) {
                        MeshEditSolidTriangle prepared;
                        if (MeshEditPrepareSolidTriangle(
                                prepared, solidWidth, solidHeight, solidCell, body,
                                MeshProjectCamera(camera, ca.camera),
                                MeshProjectCamera(camera, cb.camera),
                                MeshProjectCamera(camera, cc.camera), ca.camera.z, cb.camera.z,
                                cc.camera.z, camera.perspective, faceColor, ca.world, cb.world,
                                cc.world, surfaceIndex, frontFacing, ca.uv, cb.uv, cc.uv,
                                textured ? effectiveTexture.get() : nullptr, albedoTint,
                                true, textureLightMul, textureLightAdd,
                                smoothEnabled ? ca.normal : normalA,
                                smoothEnabled ? cb.normal : normalB,
                                smoothEnabled ? cc.normal : normalC, smoothEnabled)) {
                            scratch.solidTriangles.push_back(prepared);
                        }
                    }
                }
                if (frontFacing) {
                    frontTriangles.push_back({ia, ib, ic});
                }
            }
        }
        if (!editing && !material && selected && !frontTriangles.empty() &&
            !panel.view.cameraPreview.active) {
            std::map<std::pair<uint32_t, uint32_t>, int> edgeUse;
            for (const auto& triangle : frontTriangles) {
                const uint32_t v[3] = {triangle[0], triangle[1], triangle[2]};
                for (int e = 0; e < 3; ++e) {
                    const uint32_t a = std::min(v[e], v[(e + 1) % 3]);
                    const uint32_t b = std::max(v[e], v[(e + 1) % 3]);
                    ++edgeUse[{a, b}];
                }
            }
            const Color outlineColor = WithAlpha(theme_.accent, 240);
            for (const auto& entry : edgeUse) {
                if (entry.second == 1) {
                    outlines.push_back(
                        {MeshTransformPoint(world, mesh.vertices[entry.first.first]),
                         MeshTransformPoint(world, mesh.vertices[entry.first.second]), outlineColor});
                }
            }
        }
    }
    MeshSmoothRasterContext smoothRasterContext;
    const MeshSmoothRasterContext* smoothRaster = nullptr;
    Vec3* solidNormalsData = nullptr;
    if (rasterValid && anySmoothSurface) {
        solidNormals.resize(solidCells);
        smoothRasterContext.surfaces = &shadedSurfaces;
        smoothRasterContext.lights = &shadeLights;
        smoothRasterContext.eye = camera.eye;
        smoothRasterContext.orthoViewDirection = MeshScale(camera.forward, -1.0f);
        smoothRasterContext.perspective = camera.perspective;
        smoothRaster = &smoothRasterContext;
        solidNormalsData = solidNormals.data();
    }
    if (rasterValid) {
        MeshEditRasterizeSolidTriangles(solidDepth, solidColors, solidSurfaces, solidFrontFaces,
                                        solidWorldPositions, scratch.solidAlbedos, solidNormalsData,
                                        solidWidth, solidHeight,
                                        scratch.solidTriangles, anySurfaceNeedsShadows,
                                        solidCells >= 180000u, smoothRaster);
    }
    if (depthView != nullptr && rasterValid) {
        // The grid is drawn right after this function while the thread-local
        // scratch depth buffer is still untouched by the next frame.
        depthView->depth = solidDepth.data();
        depthView->width = solidWidth;
        depthView->height = solidHeight;
        depthView->cell = solidCell;
        depthView->body = body;
    }
    // Textured pixels were sampled and lit in the same parallel raster pass:
    // the raw tinted albedo is kept in solidAlbedos for shadow recomputation,
    // while solidColors already holds the final lit colour.
    // Projected shadows: each visible pixel of a shadow-receiving face tests
    // visibility towards every contributing light. Only the direct light of a
    // blocked light is removed; ambient, rim and the indirect fill stay.
    if (rasterValid && anySurfaceNeedsShadows && !shadowCasters.empty() &&
        !shadeLights.empty()) {
        const size_t lightCount = shadeLights.size();
        std::vector<MeshDirectionalSoftTester> directionalTesters(lightCount);
        for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
            directionalTesters[lightIndex] =
                BuildMeshDirectionalSoftTester(shadeLights[lightIndex], shadowCasters);
        }
        std::vector<float>& shadowVisibility = scratch.shadowVisibility;
        shadowVisibility.resize(solidCells * lightCount);
        std::vector<float>& shadowFiltered = scratch.shadowFiltered;
        shadowFiltered.resize(solidCells * lightCount);
        // Raw visibility samples are independent for every (cell, light).
        // When the adaptive scheduler picks Vulkan compute, upload the coarse
        // pixel grid, BVH and lights and trace those rays in parallel on the
        // GPU.
        // The CPU still filters soft visibility and applies the final shading,
        // keeping colour quantisation and run-length emission bit-for-bit on
        // the existing code path. Any GPU failure returns false and the full
        // software ray pass below runs unchanged.
        ShadowGpuScheduler& scheduler = SceneShadowGpuScheduler();
        if (!scheduler.configured) {
            scheduler.configured = true;
            const char* force = std::getenv("INTRO_GPU_SHADOWS_ALWAYS");
            scheduler.alwaysGpu = force != nullptr && force[0] != '\0' &&
                                  std::strcmp(force, "0") != 0;
        }
        const auto rawStageStart = std::chrono::steady_clock::now();
        const bool cooldownActive =
            !scheduler.alwaysGpu && rawStageStart < scheduler.cooldownUntil;
        bool probeCpuFrame = false;
        if (!scheduler.alwaysGpu && scheduler.preferGpu && !cooldownActive) {
            if (++scheduler.gpuFramesSinceProbe >= 120) {
                // Periodically re-measure the CPU path so leaving a heavy
                // scene also releases the GPU instead of keeping a stale
                // heavy-workload decision.
                probeCpuFrame = true;
                scheduler.gpuFramesSinceProbe = 0;
            }
        }
        // The compute shader reads one normal per polygon surface. Smooth
        // surfaces need a per-pixel normal for the normal bias, so frames
        // containing them use the software ray pass below.
        const bool useGpu = !anySmoothSurfaceNeedsShadows &&
                            (scheduler.alwaysGpu ||
                             (scheduler.preferGpu && !cooldownActive && !probeCpuFrame));
        bool gpuRawVisibilityReady = false;
        if (useGpu) {
            std::vector<GpuShadowSurface>& gpuSurfaces = scratch.gpuSurfaces;
            gpuSurfaces.assign(shadedSurfaces.size(), GpuShadowSurface{});
            std::vector<uint32_t>& gpuShadowCapable = scratch.gpuSurfaceShadowCapable;
            gpuShadowCapable.assign(shadedSurfaces.size() * lightCount, 0u);
            for (size_t surfaceIndex = 0; surfaceIndex < shadedSurfaces.size();
                 ++surfaceIndex) {
                const ShadedSurface& surface = shadedSurfaces[surfaceIndex];
                GpuShadowSurface& gpuSurface = gpuSurfaces[surfaceIndex];
                gpuSurface.normal = surface.shade.normal;
                gpuSurface.skipCaster = static_cast<float>(surface.skipCasterIndex);
                gpuSurface.needsShadows = surface.needsShadows ? 1 : 0;
                if (!surface.needsShadows) {
                    continue;
                }
                for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                    const bool capable =
                        lightIndex < surface.shade.lights.size() &&
                        surface.shade.lights[lightIndex].shadowCapable;
                    gpuShadowCapable[surfaceIndex * lightCount + lightIndex] =
                        capable ? 1u : 0u;
                }
            }

            std::vector<GpuShadowLight>& gpuLights = scratch.gpuLights;
            gpuLights.resize(lightCount);
            for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                const MeshShadeLight& source = shadeLights[lightIndex];
                GpuShadowLight& target = gpuLights[lightIndex];
                target = GpuShadowLight{};
                target.position = source.position;
                target.type = static_cast<float>(static_cast<int>(source.light.type));
                target.forward = source.forward;
                target.shadowType =
                    static_cast<float>(static_cast<int>(source.light.shadowType));
                target.shadowStrength = source.light.shadowStrength;
                target.shadowBias = source.light.shadowBias;
                target.shadowNormalBias = source.light.shadowNormalBias;
                target.shadowNearPlane = source.light.shadowNearPlane;
                target.intensity = source.light.intensity;
            }

            std::vector<GpuShadowTriangle>& gpuTriangles = scratch.gpuTriangles;
            std::vector<GpuShadowNode>& gpuNodes = scratch.gpuNodes;
            std::vector<int>& gpuOrder = scratch.gpuOrder;
            std::vector<GpuShadowCaster>& gpuCasters = scratch.gpuCasters;
            gpuTriangles.clear();
            gpuNodes.clear();
            gpuOrder.clear();
            gpuCasters.clear();
            gpuCasters.reserve(shadowCasters.size());
            for (const MeshShadowObject& caster : shadowCasters) {
                GpuShadowCaster& gpuCaster = gpuCasters.emplace_back();
                gpuCaster = GpuShadowCaster{};
                gpuCaster.boundsMin = caster.boundsMin;
                gpuCaster.boundsMax = caster.boundsMax;
                gpuCaster.solidBounds = caster.solidBounds ? 1 : 0;

                gpuCaster.firstTriangle = static_cast<int>(gpuTriangles.size());
                gpuCaster.triangleCount = static_cast<int>(caster.triangles.size());
                for (const MeshShadowTriangle& triangle : caster.triangles) {
                    GpuShadowTriangle gpuTriangle;
                    gpuTriangle.a = triangle.a;
                    gpuTriangle.edge1 = triangle.edge1;
                    gpuTriangle.edge2 = triangle.edge2;
                    gpuTriangles.push_back(gpuTriangle);
                }
                gpuCaster.firstOrder = static_cast<int>(gpuOrder.size());
                gpuCaster.orderCount = static_cast<int>(caster.bvhOrder.size());
                for (int triangleIndex : caster.bvhOrder) {
                    gpuOrder.push_back(gpuCaster.firstTriangle + triangleIndex);
                }
                gpuCaster.firstNode = static_cast<int>(gpuNodes.size());
                gpuCaster.nodeCount = static_cast<int>(caster.bvhNodes.size());
                for (const MeshShadowBvhNode& node : caster.bvhNodes) {
                    GpuShadowNode gpuNode;
                    gpuNode.boundsMin = node.boundsMin;
                    gpuNode.boundsMax = node.boundsMax;
                    gpuNode.left =
                        node.left >= 0 ? gpuCaster.firstNode + node.left : -1;
                    gpuNode.right =
                        node.right >= 0 ? gpuCaster.firstNode + node.right : -1;
                    gpuNode.first = node.first;
                    gpuNode.count = node.count;
                    gpuNodes.push_back(gpuNode);
                }
            }

            GpuShadowFrame gpuFrame;
            gpuFrame.width = solidWidth;
            gpuFrame.height = solidHeight;
            gpuFrame.lightCount = static_cast<int>(lightCount);
            gpuFrame.worldPositions = solidWorldPositions.data();
            gpuFrame.pixelSurfaces = solidSurfaces.data();
            gpuFrame.surfaces = gpuSurfaces.data();
            gpuFrame.surfaceCount = static_cast<int>(gpuSurfaces.size());
            gpuFrame.surfaceShadowCapable = gpuShadowCapable.data();
            gpuFrame.lights = gpuLights.data();
            gpuFrame.casters = gpuCasters.data();
            gpuFrame.casterCount = static_cast<int>(gpuCasters.size());
            gpuFrame.nodes = gpuNodes.data();
            gpuFrame.nodeCount = static_cast<int>(gpuNodes.size());
            gpuFrame.bvhOrder = gpuOrder.data();
            gpuFrame.orderCount = static_cast<int>(gpuOrder.size());
            gpuFrame.triangles = gpuTriangles.data();
            gpuFrame.triangleCount = static_cast<int>(gpuTriangles.size());
            gpuRawVisibilityReady = ComputeGpuShadowVisibility(
                gpuFrame, shadowVisibility.data(), shadowVisibility.size());
        }
        // Shadow rays are independent per pixel. Split scanlines dynamically
        // across worker threads so large receivers with soft shadows do not
        // stall the frame on one CPU core. Each row writes only its own pixels.
        std::atomic<int> nextRow{0};
        const auto rawShadowFactor = [&](size_t index, int ix, int iy,
                                         const ShadedSurface& surface,
                                         size_t lightIndex) -> float {
            const SceneLight& light = shadeLights[lightIndex].light;
            Vec3 shadowNormal = surface.shade.normal;
            if (surface.smooth) {
                shadowNormal = index < solidNormals.size()
                                   ? solidNormals[index]
                                   : MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                if (MeshDot(shadowNormal, shadowNormal) < 0.5f) {
                    shadowNormal = MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                }
            }
            const float geometric = MeshLightVisibility(
                shadeLights[lightIndex], shadowCasters, solidWorldPositions[index],
                shadowNormal, surface.skipCasterIndex,
                MeshShadowSampleRotation(ix, iy, lightIndex),
                &directionalTesters[lightIndex]);
            const float strength = std::clamp(light.shadowStrength, 0.0f, 1.0f);
            return 1.0f - (1.0f - geometric) * strength;
        };
        bool anySoftShadowLight = false;
        for (const MeshShadeLight& item : shadeLights) {
            if (item.light.shadowType == SceneShadowType::SoftShadows) {
                anySoftShadowLight = true;
                break;
            }
        }
        const auto shadowRayWorker = [&]() {
            for (;;) {
                const int iy = nextRow.fetch_add(1, std::memory_order_relaxed);
                if (iy >= solidHeight) {
                    return;
                }
                for (int ix = 0; ix < solidWidth; ++ix) {
                    const size_t index =
                        static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                        static_cast<size_t>(ix);
                    const uint32_t surfaceId = solidSurfaces[index];
                    if (surfaceId == kNoShadedSurface || surfaceId >= shadedSurfaces.size()) {
                        continue;
                    }
                    const ShadedSurface& surface = shadedSurfaces[surfaceId];
                    if (!surface.needsShadows) {
                        continue;
                    }
                    for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                        const MeshFaceShadeLight& entry = surface.shade.lights[lightIndex];
                        if (!entry.shadowCapable) {
                            continue;
                        }
                        if (shadeLights[lightIndex].light.shadowType ==
                                SceneShadowType::SoftShadows &&
                            ((ix | iy) & 1) != 0) {
                            // Soft visibility is low-frequency: trace the
                            // stochastic rays on every second row and column,
                            // then filter and reconstruct the missing samples.
                            continue;
                        }
                        shadowVisibility[index * lightCount + lightIndex] =
                            rawShadowFactor(index, ix, iy, surface, lightIndex);
                    }
                }
            }
        };
        // Soft shadows are filtered on the coarse grid before reconstruction.
        // A 5x5 binomial kernel over coarse samples spans 9x9 screen pixels,
        // averages out the stochastic noise and keeps the penumbra smooth.
        // Neighbours on another face are ignored so shadows never bleed across
        // geometry edges.
        static constexpr int kCoarseFilterRadius = 2;
        static constexpr int kCoarseFilterWeights[5] = {1, 4, 6, 4, 1};
        const auto shadowCoarseWorker = [&]() {
            for (;;) {
                const int iy = nextRow.fetch_add(1, std::memory_order_relaxed);
                if (iy >= solidHeight) {
                    return;
                }
                if ((iy & 1) != 0) {
                    continue;
                }
                for (int ix = 0; ix < solidWidth; ix += 2) {
                    const size_t index =
                        static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                        static_cast<size_t>(ix);
                    const uint32_t surfaceId = solidSurfaces[index];
                    if (surfaceId == kNoShadedSurface || surfaceId >= shadedSurfaces.size()) {
                        continue;
                    }
                    const ShadedSurface& surface = shadedSurfaces[surfaceId];
                    if (!surface.needsShadows) {
                        continue;
                    }
                    for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                        const MeshFaceShadeLight& entry = surface.shade.lights[lightIndex];
                        if (!entry.shadowCapable ||
                            shadeLights[lightIndex].light.shadowType !=
                                SceneShadowType::SoftShadows) {
                            continue;
                        }
                        float weightedSum = 0.0f;
                        float weightTotal = 0.0f;
                        for (int dy = -kCoarseFilterRadius; dy <= kCoarseFilterRadius; ++dy) {
                            const int ny = iy + dy * 2;
                            if (ny < 0 || ny >= solidHeight) {
                                continue;
                            }
                            const int wy = kCoarseFilterWeights[dy + kCoarseFilterRadius];
                            for (int dx = -kCoarseFilterRadius; dx <= kCoarseFilterRadius; ++dx) {
                                const int nx = ix + dx * 2;
                                if (nx < 0 || nx >= solidWidth) {
                                    continue;
                                }
                                const size_t neighborIndex =
                                    static_cast<size_t>(ny) * static_cast<size_t>(solidWidth) +
                                    static_cast<size_t>(nx);
                                if (solidSurfaces[neighborIndex] != surfaceId) {
                                    continue;
                                }
                                const float weight = static_cast<float>(
                                    wy * kCoarseFilterWeights[dx + kCoarseFilterRadius]);
                                weightedSum +=
                                    weight * shadowVisibility[neighborIndex * lightCount + lightIndex];
                                weightTotal += weight;
                            }
                        }
                        shadowFiltered[index * lightCount + lightIndex] =
                            weightTotal > 0.0f
                                ? weightedSum / weightTotal
                                : shadowVisibility[index * lightCount + lightIndex];
                    }
                }
            }
        };
        // Resolve hard shadows directly and reconstruct soft visibility by
        // bilinear interpolation of the filtered coarse field. Pixels on a
        // face silhouette fall back to a full-resolution sample so one face's
        // shadow never leaks onto another.
        const auto shadowShadeWorker = [&]() {
            std::vector<float> visibility(lightCount, 1.0f);
            for (;;) {
                const int iy = nextRow.fetch_add(1, std::memory_order_relaxed);
                if (iy >= solidHeight) {
                    return;
                }
                for (int ix = 0; ix < solidWidth; ++ix) {
                    const size_t index =
                        static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                        static_cast<size_t>(ix);
                    const uint32_t surfaceId = solidSurfaces[index];
                    if (surfaceId == kNoShadedSurface || surfaceId >= shadedSurfaces.size()) {
                        continue;
                    }
                    const ShadedSurface& surface = shadedSurfaces[surfaceId];
                    if (!surface.needsShadows) {
                        continue;
                    }
                    std::fill(visibility.begin(), visibility.end(), 1.0f);
                    bool darkened = false;
                    for (size_t lightIndex = 0; lightIndex < lightCount; ++lightIndex) {
                        const MeshFaceShadeLight& entry = surface.shade.lights[lightIndex];
                        if (!entry.shadowCapable) {
                            continue;
                        }
                        if (shadeLights[lightIndex].light.shadowType !=
                            SceneShadowType::SoftShadows) {
                            // Hard shadows are already exact (one ray, 0 or 1);
                            // keep their crisp edge and full strength precision.
                            const float factor =
                                shadowVisibility[index * lightCount + lightIndex];
                            visibility[lightIndex] = factor;
                            if (factor < 0.9999f) {
                                darkened = true;
                            }
                            continue;
                        }
                        float resolved = 0.0f;
                        if (((ix | iy) & 1) == 0) {
                            resolved = shadowFiltered[index * lightCount + lightIndex];
                        } else {
                            const int x0 = ix & ~1;
                            const int y0 = iy & ~1;
                            const int x1 = (ix & 1) != 0 ? x0 + 2 : x0;
                            const int y1 = (iy & 1) != 0 ? y0 + 2 : y0;
                            const size_t row0 =
                                static_cast<size_t>(y0) * static_cast<size_t>(solidWidth);
                            bool sameFace = x1 < solidWidth && y1 < solidHeight &&
                                            solidSurfaces[row0 + static_cast<size_t>(x0)] ==
                                                surfaceId &&
                                            solidSurfaces[row0 + static_cast<size_t>(x1)] ==
                                                surfaceId;
                            const size_t row1 =
                                sameFace ? static_cast<size_t>(y1) *
                                               static_cast<size_t>(solidWidth)
                                         : 0;
                            sameFace = sameFace &&
                                       solidSurfaces[row1 + static_cast<size_t>(x0)] == surfaceId &&
                                       solidSurfaces[row1 + static_cast<size_t>(x1)] == surfaceId;
                            if (!sameFace) {
                                resolved = rawShadowFactor(index, ix, iy, surface, lightIndex);
                            } else {
                                const float v00 =
                                    shadowFiltered[(row0 + static_cast<size_t>(x0)) * lightCount +
                                                   lightIndex];
                                const float v10 =
                                    shadowFiltered[(row0 + static_cast<size_t>(x1)) * lightCount +
                                                   lightIndex];
                                const float v01 =
                                    shadowFiltered[(row1 + static_cast<size_t>(x0)) * lightCount +
                                                   lightIndex];
                                const float v11 =
                                    shadowFiltered[(row1 + static_cast<size_t>(x1)) * lightCount +
                                                   lightIndex];
                                if (x1 == x0) {
                                    resolved = 0.5f * (v00 + v01);
                                } else if (y1 == y0) {
                                    resolved = 0.5f * (v00 + v10);
                                } else {
                                    resolved = 0.25f * (v00 + v10 + v01 + v11);
                                }
                            }
                        }
                        const float quantized =
                            std::clamp(std::round(resolved * kShadowVisibilityLevels) /
                                           kShadowVisibilityLevels,
                                       0.0f, 1.0f);
                        visibility[lightIndex] = quantized;
                        if (quantized < 0.9999f) {
                            darkened = true;
                        }
                    }
                    if (!darkened) {
                        continue;
                    }
                    if (surface.smooth) {
                        // Shade Smooth surfaces must re-evaluate their
                        // per-pixel lighting response with the shadow
                        // visibility, using the same interpolated normal that
                        // the raster pass stored for this pixel.
                        Vec3 normal = index < solidNormals.size()
                                          ? solidNormals[index]
                                          : MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                        if (MeshDot(normal, normal) < 0.5f) {
                            normal = MeshUnitOr(surface.shade.normal, {0.0f, 0.0f, 1.0f});
                        }
                        const Vec3 worldPosition = solidWorldPositions[index];
                        const Vec3 viewDirection =
                            camera.perspective
                                ? MeshNormalize(MeshSub(camera.eye, worldPosition))
                                : MeshScale(camera.forward, -1.0f);
                        Vec3 albedo = surface.shade.base;
                        if (surface.textured) {
                            const Color& texel = solidAlbedos[index];
                            albedo = {static_cast<float>(texel.r) / 255.0f,
                                      static_cast<float>(texel.g) / 255.0f,
                                      static_cast<float>(texel.b) / 255.0f};
                        }
                        solidColors[index] = EvaluateMeshSmoothSurfacePixel(
                            surface, worldPosition, normal, viewDirection, albedo,
                            visibility.data(), shadeLights);
                        continue;
                    }
                    Color color;
                    if (surface.textured) {
                        const Color& albedo = solidAlbedos[index];
                        const Vec3 base{static_cast<float>(albedo.r) / 255.0f,
                                        static_cast<float>(albedo.g) / 255.0f,
                                        static_cast<float>(albedo.b) / 255.0f};
                        color = surface.shade.EvaluateBase(base, visibility.data());
                        // Re-apply self-illumination that the affine raster pass
                        // added, independent of shadow visibility.
                        color.r = MeshChannel(static_cast<float>(color.r) / 255.0f +
                                              surface.emissive.x);
                        color.g = MeshChannel(static_cast<float>(color.g) / 255.0f +
                                              surface.emissive.y);
                        color.b = MeshChannel(static_cast<float>(color.b) / 255.0f +
                                              surface.emissive.z);
                    } else {
                        color = surface.shade.Evaluate(visibility.data());
                        color.r = MeshChannel(static_cast<float>(color.r) / 255.0f +
                                              surface.emissive.x);
                        color.g = MeshChannel(static_cast<float>(color.g) / 255.0f +
                                              surface.emissive.y);
                        color.b = MeshChannel(static_cast<float>(color.b) / 255.0f +
                                              surface.emissive.z);
                    }
                    if (surface.tintAmount > 0.0f) {
                        color = Mix(color, surface.tintColor, surface.tintAmount);
                    }
                    solidColors[index] = color;
                }
            }
        };
        if (!gpuRawVisibilityReady) {
            // CPU fallback: hard and soft ray samples are traced here.
            if (solidCells < 180000u) {
                shadowRayWorker();
            } else {
                GlobalSceneWorkerPool().Run(shadowRayWorker);
            }
        }
        {
            const auto rawStageEnd = std::chrono::steady_clock::now();
            const double rawStageMs =
                std::chrono::duration<double, std::milli>(rawStageEnd - rawStageStart).count();
            const auto backoff = [](int rejectedTrials) {
                const int shift = std::clamp(rejectedTrials, 0, 3);
                return std::chrono::seconds(10 * (1 << shift));
            };
            if (useGpu && gpuRawVisibilityReady) {
                scheduler.lastGpuRawMs = rawStageMs;
                scheduler.heavyCpuFrames = 0;
                if (!scheduler.alwaysGpu) {
                    const bool slower =
                        scheduler.lastCpuRawMs > 0.0 &&
                        rawStageMs > scheduler.lastCpuRawMs * 1.15 + 0.5;
                    scheduler.slowGpuFrames = slower ? scheduler.slowGpuFrames + 1 : 0;
                    if (scheduler.slowGpuFrames >= 4) {
                        // The GPU trial lost: return to the CPU path and do
                        // not retry immediately.
                        scheduler.preferGpu = false;
                        scheduler.slowGpuFrames = 0;
                        scheduler.cooldownUntil = rawStageEnd + backoff(scheduler.rejectedTrials);
                        ++scheduler.rejectedTrials;
                    } else if (!slower) {
                        scheduler.rejectedTrials = 0;
                    }
                }
            } else {
                scheduler.lastCpuRawMs = rawStageMs;
                scheduler.slowGpuFrames = 0;
                if (useGpu) {
                    // The compute device or submission failed; the CPU result
                    // above is already complete, so only update the policy.
                    if (!scheduler.alwaysGpu) {
                        scheduler.preferGpu = false;
                        scheduler.cooldownUntil = rawStageEnd + backoff(scheduler.rejectedTrials);
                        ++scheduler.rejectedTrials;
                    }
                    scheduler.heavyCpuFrames = 0;
                } else if (probeCpuFrame) {
                    if (rawStageMs + 0.25 < scheduler.lastGpuRawMs) {
                        scheduler.preferGpu = false;
                        scheduler.cooldownUntil = rawStageEnd + backoff(scheduler.rejectedTrials);
                        ++scheduler.rejectedTrials;
                    } else {
                        scheduler.rejectedTrials = 0;
                    }
                    scheduler.heavyCpuFrames = 0;
                } else if (scheduler.alwaysGpu || cooldownActive) {
                    scheduler.heavyCpuFrames = 0;
                } else if (rawStageMs >= 12.0) {
                    if (++scheduler.heavyCpuFrames >= 2) {
                        scheduler.preferGpu = true;
                        scheduler.heavyCpuFrames = 0;
                        scheduler.gpuFramesSinceProbe = 0;
                        scheduler.slowGpuFrames = 0;
                    }
                } else {
                    scheduler.heavyCpuFrames = 0;
                }
            }
        }
        nextRow.store(0, std::memory_order_relaxed);
        if (anySoftShadowLight) {
            if (solidCells < 180000u) {
                shadowCoarseWorker();
            } else {
                GlobalSceneWorkerPool().Run(shadowCoarseWorker);
            }
            nextRow.store(0, std::memory_order_relaxed);
        }
        if (solidCells < 180000u) {
            shadowShadeWorker();
        } else {
            GlobalSceneWorkerPool().Run(shadowShadeWorker);
        }
    }
    // Textured surfaces change colour almost every pixel. Emitting each
    // pixel as a SolidRect would build millions of UI vertices per frame as
    // soon as a textured face fills the viewport (the close-up frame-rate
    // collapse). Submit the finished RGBA8 buffer as one sampled bitmap quad
    // instead; flat-only frames keep the compact run-length rectangle path.
    // Shade Smooth surfaces also change colour almost every pixel (a continuous
    // lighting gradient), so they upload the same finished RGBA8 buffer instead
    // of degenerating into thousands of single-pixel rectangles.
    if (rasterValid && (anyTexturedSurface || anySmoothSurface)) {
        drawList.AddImage({body.x, body.y, static_cast<float>(solidWidth) * solidCell,
                           static_cast<float>(solidHeight) * solidCell},
                          static_cast<uint32_t>(solidWidth), static_cast<uint32_t>(solidHeight),
                          solidColors.data());
    } else {
        // Emit the z-buffered surface as horizontal runs of identical colour.
        // Every scanline is independent; large viewports split the rows into
        // chunks processed by the worker pool and concatenate the runs in row
        // order, so the emitted geometry is identical to the serial pass.
        const auto emitRow = [&](int iy, std::vector<SolidRect>& out) {
            const float y0 = body.y + static_cast<float>(iy) * solidCell;
            const float y1 = std::min(body.bottom(), y0 + solidCell);
            if (y1 <= y0) {
                return;
            }
            int runStart = -1;
            Color runColor{};
            const auto sameColor = [](const Color& a, const Color& b) {
                return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
            };
            const auto flushRun = [&](int endX) {
                if (runStart < 0 || endX <= runStart || runColor.a == 0) {
                    return;
                }
                const float x0 = body.x + static_cast<float>(runStart) * solidCell;
                const float x1 =
                    std::min(body.right(), body.x + static_cast<float>(endX) * solidCell);
                if (x1 > x0) {
                    out.push_back({{x0, y0, x1 - x0, y1 - y0}, runColor});
                }
            };
            for (int ix = 0; ix <= solidWidth; ++ix) {
                Color color{0, 0, 0, 0};
                if (ix < solidWidth) {
                    const size_t index = static_cast<size_t>(iy) * static_cast<size_t>(solidWidth) +
                                         static_cast<size_t>(ix);
                    if (std::isfinite(solidDepth[index])) {
                        color = solidColors[index];
                    }
                }
                if (runStart < 0) {
                    if (color.a != 0) {
                        runStart = ix;
                        runColor = color;
                    }
                } else if (color.a == 0 || !sameColor(color, runColor)) {
                    flushRun(ix);
                    runStart = color.a != 0 ? ix : -1;
                    runColor = color;
                }
            }
        };
        if (solidCells >= 180000u && solidHeight >= 32) {
            constexpr int kEmitRowsPerChunk = 16;
            const int chunkCount = (solidHeight + kEmitRowsPerChunk - 1) / kEmitRowsPerChunk;
            std::vector<std::vector<SolidRect>>& chunks = scratch.solidRectChunks;
            chunks.resize(static_cast<size_t>(chunkCount));
            for (std::vector<SolidRect>& chunk : chunks) {
                chunk.clear();
            }
            std::atomic<int> nextChunk{0};
            const auto emitWorker = [&]() {
                for (;;) {
                    const int chunk = nextChunk.fetch_add(1, std::memory_order_relaxed);
                    if (chunk >= chunkCount) {
                        return;
                    }
                    const int yBegin = chunk * kEmitRowsPerChunk;
                    const int yEnd = std::min(solidHeight, yBegin + kEmitRowsPerChunk);
                    std::vector<SolidRect>& out = chunks[static_cast<size_t>(chunk)];
                    for (int iy = yBegin; iy < yEnd; ++iy) {
                        emitRow(iy, out);
                    }
                }
            };
            GlobalSceneWorkerPool().Run(emitWorker);
            size_t total = 0;
            for (const std::vector<SolidRect>& chunk : chunks) {
                total += chunk.size();
            }
            scratch.solidRects.reserve(total);
            for (const std::vector<SolidRect>& chunk : chunks) {
                scratch.solidRects.insert(scratch.solidRects.end(), chunk.begin(), chunk.end());
            }
        } else {
            for (int iy = 0; iy < solidHeight; ++iy) {
                emitRow(iy, scratch.solidRects);
            }
        }
        drawList.AddSolidRects(scratch.solidRects.data(), scratch.solidRects.size());
    }
}

void EditorWorkspace::DrawSceneMeshOutlines(DrawList& drawList, const Panel& panel) const {
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    for (const SceneMeshOutlineSegment& outline : SceneMeshOutlineScratch()) {
        Vec2 a;
        Vec2 b;
        if (MeshProjectSegment(camera, outline.a, outline.b, a, b)) {
            drawList.AddLine(a, b, S(5.0f), WithAlpha(outline.color, 34));
            drawList.AddLine(a, b, std::max(1.4f, S(1.9f)), outline.color);
        }
    }
}

// ---------------------------------------------------------------------------
// Edit Mode overlay, mode bar and status HUD
// ---------------------------------------------------------------------------

void EditorWorkspace::DrawSceneMeshEditOverlay(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    const bool editing = state.editMode;
    const bool material = state.materialMode;
    if (!editing && !material) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    // Shared, camera- and geometry-keyed cache: the overlay and hover picking
    // read the same depth-tested geometry instead of rebuilding it per frame.
    const SceneMeshEditOverlayCache& cache = EnsureSceneMeshEditOverlayCache(panel);
    const Mat4& world = cache.world;
    const MeshEditCamera& camera = cache.camera;
    const size_t vertexCount = mesh.vertices.size();
    const MeshEditDepthMap& depthMap = cache.depthMap;
    const MeshEditIncidence& incidence = cache.incidence;
    const uint64_t objectKey = cache.objectKey;
    // Unselected vertices and wire edges stay depth-tested: hidden geometry
    // is not drawn as an X-ray ghost, and a nearer vertex marker hides farther
    // ones. Selected orange elements are promoted to the foreground pass below.
    const MeshEditVertexView& vertexView = cache.vertexView;
    const std::vector<Vec2>& screen = vertexView.screen;
    const std::vector<bool>& visible = vertexView.visible;
    std::vector<bool> selectedVertices(vertexCount, false);
    const std::vector<SceneMeshEdge>& edges = cache.edges;
    std::vector<bool> selectedEdges(edges.size(), false);
    std::unordered_map<uint64_t, int> edgeLookup;
    edgeLookup.reserve(edges.size() * 2);
    for (size_t i = 0; i < edges.size(); ++i) {
        const uint64_t key = (static_cast<uint64_t>(edges[i].a) << 32) | edges[i].b;
        edgeLookup.emplace(key, static_cast<int>(i));
    }
    auto edgeIndex = [&](uint32_t a, uint32_t b) -> int {
        const uint32_t low = std::min(a, b);
        const uint32_t high = std::max(a, b);
        const auto found = edgeLookup.find((static_cast<uint64_t>(low) << 32) | high);
        return found == edgeLookup.end() ? -1 : found->second;
    };
    // Selecting a polygon highlights every corner and border edge of that
    // polygon: one quad = four vertices + four sides, never a triangulation.
    auto selectPolygon = [&](size_t polygonIndex) {
        if (polygonIndex >= mesh.polygons.size()) {
            return;
        }
        const std::vector<uint32_t>& polygon = mesh.polygons[polygonIndex];
        for (size_t corner = 0; corner < polygon.size(); ++corner) {
            const uint32_t a = polygon[corner];
            const uint32_t b = polygon[(corner + 1) % polygon.size()];
            if (a < vertexCount) {
                selectedVertices[a] = true;
            }
            const int edge = edgeIndex(a, b);
            if (edge >= 0 && static_cast<size_t>(edge) < selectedEdges.size()) {
                selectedEdges[static_cast<size_t>(edge)] = true;
            }
        }
    };
    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < vertexCount) {
                selectedVertices[static_cast<size_t>(index)] = true;
            }
        }
        for (size_t i = 0; i < edges.size(); ++i) {
            if (selectedVertices[edges[i].a] && selectedVertices[edges[i].b]) {
                selectedEdges[i] = true;
            }
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                selectedEdges[static_cast<size_t>(index)] = true;
                selectedVertices[edges[static_cast<size_t>(index)].a] = true;
                selectedVertices[edges[static_cast<size_t>(index)].b] = true;
            }
        }
    } else {
        for (int index : state.editSelected) {
            if (index >= 0) {
                selectPolygon(static_cast<size_t>(index));
            }
        }
    }
    // Translucent orange fills on selected / hovered faces sit directly over
    // the shaded mesh, before the wire and vertex overlay. The depth map
    // already knows which pixels each polygon won on screen, so tint only
    // those owned cells: a face covered part-way keeps its visible remainder
    // highlighted instead of switching its whole fill on or off from a single
    // sample point, and a hidden face tints nothing.
    if (state.editSelectMode == SceneMeshSelectMode::Face && depthMap.width > 0 &&
        depthMap.height > 0) {
        std::vector<Color> polygonFills(mesh.polygons.size(), Color{0, 0, 0, 0});
        bool anyFill = false;
        for (size_t p = 0; p < mesh.polygons.size(); ++p) {
            const bool selected = state.editSelected.count(static_cast<int>(p)) > 0;
            const bool hovered = state.editHover == static_cast<int>(p) && !selected;
            if (!selected && !hovered) {
                continue;
            }
            Color fill = material ? (selected ? kMaterialAccent : kMaterialAccentBright)
                                  : (selected ? kMeshSelectOrange : kMeshHoverOrange);
            // Material Mode keeps the tint light so the renderer colours being
            // assigned stay clearly visible under the selection outline.
            fill.a = selected ? static_cast<uint8_t>(material ? 58 : 96)
                              : static_cast<uint8_t>(material ? 32 : 58);
            polygonFills[p] = fill;
            anyFill = true;
        }
        if (anyFill) {
            const uint64_t objectBits = objectKey >> 32;
            // Only selected / hovered faces can own tint pixels. Bound the
            // scan by their projected boxes instead of walking the whole
            // viewport depth map every frame (the common case is one face).
            int minCellX = depthMap.width;
            int maxCellX = -1;
            int minCellY = depthMap.height;
            int maxCellY = -1;
            for (size_t p = 0; p < mesh.polygons.size(); ++p) {
                if (polygonFills[p].a == 0) {
                    continue;
                }
                // Clip corners against the near plane exactly like the depth
                // map: a partly clipped face can extend beyond the projection
                // of its original in-front corners, and its tint must cover
                // every depth-map cell it owns.
                const std::vector<uint32_t>& polygon = mesh.polygons[p];
                const std::vector<uint32_t> triangles =
                    SceneMeshTriangulatePolygon(mesh.vertices, polygon);
                for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
                    const uint32_t ia = triangles[t];
                    const uint32_t ib = triangles[t + 1];
                    const uint32_t ic = triangles[t + 2];
                    if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() ||
                        ic >= mesh.vertices.size()) {
                        continue;
                    }
                    SceneClippedVertex clipped[4];
                    const int count = SceneClipTriangleNear(
                        camera, MeshTransformPoint(world, mesh.vertices[ia]),
                        MeshTransformPoint(world, mesh.vertices[ib]),
                        MeshTransformPoint(world, mesh.vertices[ic]), clipped);
                    for (int k = 0; k < count; ++k) {
                        const Vec2 projected = MeshProjectCamera(camera, clipped[k].camera);
                        const float gx = (projected.x - depthMap.body.x) / depthMap.cell;
                        const float gy = (projected.y - depthMap.body.y) / depthMap.cell;
                        if (!std::isfinite(gx) || !std::isfinite(gy)) {
                            continue;
                        }
                        const float lowX = std::clamp(std::floor(gx) - 1.0f, 0.0f,
                                                      static_cast<float>(depthMap.width));
                        const float highX = std::clamp(std::ceil(gx) + 1.0f, 0.0f,
                                                       static_cast<float>(depthMap.width));
                        const float lowY = std::clamp(std::floor(gy) - 1.0f, 0.0f,
                                                      static_cast<float>(depthMap.height));
                        const float highY = std::clamp(std::ceil(gy) + 1.0f, 0.0f,
                                                       static_cast<float>(depthMap.height));
                        minCellX = std::min(minCellX, static_cast<int>(lowX));
                        maxCellX = std::max(maxCellX, static_cast<int>(highX));
                        minCellY = std::min(minCellY, static_cast<int>(lowY));
                        maxCellY = std::max(maxCellY, static_cast<int>(highY));
                    }
                }
            }
            minCellX = std::max(0, minCellX);
            minCellY = std::max(0, minCellY);
            maxCellX = std::min(depthMap.width - 1, maxCellX);
            maxCellY = std::min(depthMap.height - 1, maxCellY);
            for (int iy = minCellY; iy <= maxCellY; ++iy) {
                const float y0 = depthMap.body.y + static_cast<float>(iy) * depthMap.cell;
                const float y1 = std::min(depthMap.body.bottom(), y0 + depthMap.cell);
                if (y1 <= y0) {
                    continue;
                }
                int runPolygon = -1;
                int runStart = minCellX;
                const auto flushRun = [&](int endX) {
                    if (runPolygon < 0 || endX <= runStart) {
                        return;
                    }
                    const float x0 = depthMap.body.x + static_cast<float>(runStart) * depthMap.cell;
                    const float x1 =
                        std::min(depthMap.body.right(),
                                 depthMap.body.x + static_cast<float>(endX) * depthMap.cell);
                    if (x1 > x0) {
                        drawList.AddRect({x0, y0, x1 - x0, y1 - y0},
                                         polygonFills[static_cast<size_t>(runPolygon)]);
                    }
                };
                for (int ix = minCellX; ix <= maxCellX + 1; ++ix) {
                    int polygon = -1;
                    if (ix <= maxCellX) {
                        const size_t cellIndex =
                            static_cast<size_t>(iy) * static_cast<size_t>(depthMap.width) +
                            static_cast<size_t>(ix);
                        if (depthMap.HasCell(cellIndex)) {
                            const uint64_t owner = depthMap.owner[cellIndex];
                            if ((owner >> 32) == objectBits) {
                                const size_t index =
                                    static_cast<size_t>(owner & 0xFFFFFFFFull);
                                if (index < polygonFills.size() &&
                                    polygonFills[index].a != 0) {
                                    polygon = static_cast<int>(index);
                                }
                            }
                        }
                    }
                    if (polygon != runPolygon) {
                        flushRun(ix);
                        runPolygon = polygon;
                        runStart = ix;
                    }
                }
            }
        }
    }

    // Wire edges: first clip every polygon border against the depth map, then
    // split the visible runs into short depth-sorted chunks. Chunks nearer the
    // camera are emitted last, so a front edge or vertex naturally covers a
    // back one where they overlap on screen.
    const float wireThickness = std::max(1.2f, S(1.55f));
    const float selectedThickness = std::max(2.0f, S(2.7f));
    struct OverlayLine {
        Vec2 a{};
        Vec2 b{};
        float depth = 0.0f;
        float thickness = 1.0f;
        float glowWidth = 0.0f;
        Color color{};
        Color glow{};
        // Selected orange geometry is an editor overlay, not shaded scene
        // geometry: it is drawn after every depth-tested wire and marker.
        bool foreground = false;
    };
    struct OverlayPrimitive {
        float depth = 0.0f;
        bool foreground = false;
        bool isVertex = false;
        int vertexIndex = -1;
        OverlayLine line{};
    };
    std::vector<OverlayLine> lines;
    for (size_t i = 0; i < edges.size(); ++i) {
        const bool selected = selectedEdges[i];
        const bool hovered = state.editSelectMode == SceneMeshSelectMode::Edge &&
                             state.editHover == static_cast<int>(i);
        const MeshEditCachedEdge& view = cache.edgeViews[i];
        // Unselected wire stays depth-tested (hidden geometry is not an X-ray
        // ghost). The selected orange outline of an extrusion, however, must
        // stay readable where it coincides with, or sinks beneath, cube
        // faces: forcing it in front prevents z-fighting dotted fragments.
        const bool foreground = editing && !material && selected;
        if (!view.projected || (!foreground && view.spans.empty())) {
            continue;
        }
        const Vec2& pa = view.a;
        const Vec2& pb = view.b;
        const float depthA = view.depthA;
        const float depthB = view.depthB;
        OverlayLine style;
        style.foreground = foreground;
        style.thickness = selected ? selectedThickness : wireThickness;
        if (selected) {
            style.color = material ? (hovered ? kMaterialAccentBright : kMaterialAccent)
                                   : (hovered ? kMeshHoverOrange : kMeshSelectOrange);
            style.glowWidth = S(6.0f);
            style.glow = WithAlpha(material ? kMaterialAccent : kMeshSelectOrange, 44);
        } else if (hovered) {
            style.color = kMeshHoverOrange;
            style.glowWidth = S(5.5f);
            style.glow = WithAlpha(kMeshHoverOrange, 46);
        } else if (material) {
            const bool hoveredFaceEdge =
                state.editHover >= 0 &&
                std::find(incidence.polygonsByEdge[i].begin(),
                          incidence.polygonsByEdge[i].end(), state.editHover) !=
                    incidence.polygonsByEdge[i].end();
            if (hoveredFaceEdge) {
                style.thickness = std::max(1.6f, S(1.9f));
                style.color = kMaterialAccentBright;
                style.glowWidth = S(5.0f);
                style.glow = WithAlpha(kMaterialAccent, 40);
            } else {
                style.thickness = std::max(1.0f, S(1.1f));
                style.color = kMaterialWire;
            }
        } else {
            style.color = kMeshWireColor;
        }
        const float dx = pb.x - pa.x;
        const float dy = pb.y - pa.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        const auto appendSpan = [&](const std::pair<float, float>& span) {
            const bool pointSpan = span.second - span.first < 1.0e-6f;
            const float spanLength = length * (span.second - span.first);
            // Short chunks keep the painter's depth order accurate where two
            // strands cross at different depths.
            const int chunks =
                pointSpan ? 1
                          : std::max(1, static_cast<int>(std::ceil(spanLength / std::max(1.0f, S(8.0f)))));
            for (int chunk = 0; chunk < chunks; ++chunk) {
                const float u0 = static_cast<float>(chunk) / static_cast<float>(chunks);
                const float u1 = static_cast<float>(chunk + 1) / static_cast<float>(chunks);
                const float t0 = span.first + (span.second - span.first) * u0;
                const float t1 = span.first + (span.second - span.first) * u1;
                OverlayLine line = style;
                line.a = {pa.x + dx * t0, pa.y + dy * t0};
                line.b = {pa.x + dx * t1, pa.y + dy * t1};
                line.depth =
                    MeshEditDepthAlong(depthA, depthB, (t0 + t1) * 0.5f, camera.perspective);
                lines.push_back(line);
            }
        };
        if (foreground) {
            appendSpan({0.0f, 1.0f});
        } else {
            for (const auto& span : view.spans) {
                appendSpan(span);
            }
        }
    }
    std::vector<OverlayPrimitive> primitives;
    primitives.reserve(lines.size() + vertexCount);
    for (const OverlayLine& line : lines) {
        OverlayPrimitive primitive;
        primitive.depth = line.depth;
        primitive.foreground = line.foreground;
        primitive.line = line;
        primitives.push_back(primitive);
    }
    for (size_t i = 0; i < vertexCount && !material; ++i) {
        const bool foreground = editing && selectedVertices[i];
        if (!visible[i] && !foreground) {
            continue;
        }
        OverlayPrimitive primitive;
        primitive.depth = vertexView.depth[i];
        primitive.foreground = foreground;
        primitive.isVertex = true;
        primitive.vertexIndex = static_cast<int>(i);
        primitives.push_back(primitive);
    }
    std::stable_sort(primitives.begin(), primitives.end(),
                     [](const OverlayPrimitive& a, const OverlayPrimitive& b) {
                         if (a.foreground != b.foreground) {
                             return !a.foreground;
                         }
                         return a.depth > b.depth;
                     });
    // Painter's order: depth-tested wires and markers far to near first, then
    // the foreground selected orange outline and its vertex handles. Vertices
    // are charcoal dots with a light rim when idle, orange when selected,
    // bright orange-white when hovered.
    for (const OverlayPrimitive& primitive : primitives) {
        if (!primitive.isVertex) {
            const OverlayLine& line = primitive.line;
            if (line.glowWidth > 0.0f && line.glow.a > 0) {
                drawList.AddLineGradient(line.a, line.b, line.glowWidth, line.glow, line.glow);
            }
            drawList.AddLineGradient(line.a, line.b, line.thickness, line.color, line.color);
            continue;
        }
        const size_t i = static_cast<size_t>(primitive.vertexIndex);
        if (i >= vertexCount) {
            continue;
        }
        const bool selected = selectedVertices[i];
        const bool hovered = state.editSelectMode == SceneMeshSelectMode::Vertex &&
                             state.editHover == static_cast<int>(i);
        if (selected) {
            drawList.AddCircle(screen[i], S(8.6f), WithAlpha(kMeshSelectOrange, 48), 24);
            drawList.AddCircle(screen[i], S(5.0f), kMeshSelectOrange, 24);
            drawList.AddCircle(screen[i], S(2.0f), Color{0xFF, 0xE2, 0xB4, 245}, 18);
        } else if (hovered) {
            drawList.AddCircle(screen[i], S(6.0f), WithAlpha(kMeshHoverOrange, 92), 24);
            drawList.AddCircle(screen[i], S(4.7f), kMeshHoverOrange, 24);
            drawList.AddCircle(screen[i], S(2.0f), Color{255, 246, 232, 255}, 18);
        } else {
            drawList.AddCircle(screen[i], S(4.4f), kMeshVertexRim, 24);
            drawList.AddCircle(screen[i], S(3.2f), kMeshWireColor, 20);
        }
    }
}

void EditorWorkspace::DrawSceneMeshModeBar(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    if (!panel.scenePath.empty() && !panel.scene.loaded) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const ModeCapsuleGeometry capsule = ComputeModeCapsule(fonts_, scale_, body, state.editMode);
    if (capsule.bar.w <= 1.0f || capsule.bar.h <= 1.0f) {
        return;
    }
    const bool interactive = !actionMenu_.open && modal_.kind == ModalKind::None &&
                             propertyPopup_.kind == PropertyPopupKind::None &&
                             propertyEdit_.field == ScenePropertyField::None;
    const SceneViewportMode activeMode = state.materialMode
                                             ? SceneViewportMode::Material
                                             : (state.editMode ? SceneViewportMode::Edit
                                                               : SceneViewportMode::Object);
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    const bool canEdit = active && active->mesh.has_value() && !active->mesh->polygons.empty();
    const bool canMaterial = canEdit && !active->meshRenderers.empty();
    const bool edit = activeMode == SceneViewportMode::Edit;
    const bool material = activeMode == SceneViewportMode::Material;
    const float radius = S(9.0f);
    const float hairline = std::max(1.0f, S(1.0f));
    // One glass capsule holds all three viewport modes. Its tint follows the
    // active mode: neutral for objects, warm orange for geometry editing and
    // cool blue for material assignment.
    const Color barFill = edit ? Color{0x27, 0x21, 0x1C, 247}
                               : (material ? Color{0x18, 0x22, 0x31, 247}
                                           : Color{0x1F, 0x22, 0x29, 246});
    const Color barBorder = edit ? Color{0x8A, 0x59, 0x30, 228}
                                 : (material ? Color{0x2F, 0x5F, 0x96, 235}
                                             : Color{0x4B, 0x50, 0x5C, 228});
    drawList.AddRoundedRect(capsule.bar, radius, barFill);
    drawList.AddRoundedRectOutline(capsule.bar, radius, hairline, barBorder);

    static const char* const kLabels[3] = {"物体模式", "编辑模式", "UV 材质"};
    const int buttonPx = Px(12.0f);
    const float iconSize = S(14.0f);
    for (int i = 0; i < 3; ++i) {
        const Rect segment = capsule.segments[i];
        if (segment.w <= 1.0f) {
            continue;
        }
        const bool activeSegment = static_cast<int>(activeMode) == i;
        const bool enabled = i == 0 || (i == 1 && canEdit) || (i == 2 && canMaterial);
        const bool hovered = interactive && enabled && segment.contains(mouseX_, mouseY_);
        const float segmentRadius = S(7.0f);
        if (activeSegment) {
            const Color activeFill = i == 1   ? Color{0xE8, 0x82, 0x22, 255}
                                     : (i == 2 ? Color{0x2F, 0x7F, 0xE0, 255}
                                               : Color{0x3A, 0x3F, 0x4B, 255});
            drawList.AddRoundedRect(segment, segmentRadius, activeFill);
            const Color activeEdge = i == 1   ? Color{0xFF, 0xD4, 0xA4, 130}
                                     : (i == 2 ? Color{0xB8, 0xDA, 0xFF, 130}
                                               : Color{0x9A, 0xA3, 0xB4, 110});
            drawList.AddRoundedRectOutline(segment, segmentRadius, hairline, activeEdge);
        } else if (hovered) {
            drawList.AddRoundedRect(segment, segmentRadius, kMeshSegmentHover);
            drawList.AddRoundedRectOutline(segment, segmentRadius, hairline,
                                           Color{0x69, 0x6E, 0x7A, 205});
        }
        const Color glyphColor =
            activeSegment ? Color{255, 255, 255, 255}
                          : (enabled ? (hovered ? Color{0xF5, 0xF7, 0xFA, 255}
                                                : Color{0xC4, 0xCA, 0xD5, 238})
                                     : Color{0x74, 0x7A, 0x86, 170});
        const Rect iconBox{segment.x + S(10.0f), segment.center().y - iconSize * 0.5f,
                           iconSize, iconSize};
        if (i == 0) {
            icons::Cube(drawList, iconBox, glyphColor);
        } else if (i == 1) {
            DrawMeshSelectGlyph(drawList, iconBox, SceneMeshSelectMode::Vertex, glyphColor);
        } else {
            // Material glyph: three overlapping paint swatches.
            const Color palette[3] = {Color{0xF2, 0x7A, 0x6B, 255},
                                      Color{0xF5, 0xC5, 0x5A, 255},
                                      Color{0x5B, 0xB8, 0xFF, 255}};
            const Vec2 center = iconBox.center();
            const float alpha = enabled || activeSegment ? 1.0f : 0.45f;
            const Vec2 points[3] = {{center.x - S(3.4f), center.y + S(2.2f)},
                                    {center.x, center.y - S(3.0f)},
                                    {center.x + S(3.4f), center.y + S(2.2f)}};
            for (int c = 0; c < 3; ++c) {
                Color color = palette[c];
                color.a = static_cast<uint8_t>(std::lround(255.0f * alpha));
                drawList.AddCircle(points[c], S(3.9f), color, 20);
            }
        }
        drawList.AddText(fonts_, segment.x + S(10.0f) + iconSize + S(6.0f),
                         BaselineInRect(segment, kMeshFaceBold, buttonPx), kLabels[i],
                         kMeshFaceBold, buttonPx,
                         activeSegment ? Color{255, 255, 255, 255}
                                       : (enabled ? glyphColor
                                                  : Color{0x78, 0x7E, 0x8A, 185}));
    }

    if (state.editMode) {
        // Hairline divider between the mode segments and the vertex / edge /
        // face select tabs.
        drawList.AddRect({capsule.dividerX, capsule.bar.y + S(8.0f), hairline,
                          capsule.bar.h - S(16.0f)},
                         Color{0x6B, 0x5A, 0x4C, 150});
        for (int i = 0; i < 3; ++i) {
            const Rect tab = capsule.tabs[i];
            if (tab.w <= 1.0f) {
                continue;
            }
            const bool activeTab = static_cast<int>(state.editSelectMode) == i;
            const bool hovered = interactive && tab.contains(mouseX_, mouseY_);
            const float tabRadius = S(7.0f);
            if (activeTab) {
                drawList.AddRoundedRect(tab, tabRadius,
                                        hovered ? Color{0xFF, 0x9D, 0x3D, 255}
                                                : Color{0xE8, 0x82, 0x22, 255});
                drawList.AddRoundedRectOutline(
                    tab, tabRadius, hairline, WithAlpha(Color{0xFF, 0xD4, 0xA4, 255}, 130));
            } else if (hovered) {
                drawList.AddRoundedRect(tab, tabRadius, kMeshSegmentHover);
                drawList.AddRoundedRectOutline(tab, tabRadius, hairline,
                                               Color{0x69, 0x6E, 0x7A, 210});
            }
            const Color glyphColor =
                activeTab ? Color{255, 255, 255, 255}
                          : (hovered ? Color{0xF5, 0xF7, 0xFA, 255}
                                     : Color{0xC2, 0xC8, 0xD3, 235});
            DrawMeshSelectGlyph(drawList, tab, static_cast<SceneMeshSelectMode>(i),
                                glyphColor);
        }
    }
}

void EditorWorkspace::DrawSceneMaterialPalette(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || object->meshRenderers.empty()) {
        return;
    }
    const std::vector<Rect> buttons = SceneMaterialButtonRects(panel);
    if (buttons.empty()) {
        return;
    }
    const bool interactive = !actionMenu_.open && modal_.kind == ModalKind::None &&
                             propertyPopup_.kind == PropertyPopupKind::None &&
                             propertyEdit_.field == ScenePropertyField::None;
    const int highlighted = SceneMaterialHighlightedRenderer(panel.id);
    const int px = Px(12.0f);
    const int keyPx = Px(10.5f);
    const float hairline = std::max(1.0f, S(1.0f));
    for (size_t i = 0; i < buttons.size() && i < object->meshRenderers.size(); ++i) {
        const Rect button = buttons[i];
        const SceneMeshRenderer& renderer = object->meshRenderers[i];
        const bool active = static_cast<int>(i) == highlighted;
        const bool hovered = interactive && button.contains(mouseX_, mouseY_);
        const float radius = S(8.0f);
        const Color fill = active ? (hovered ? Color{0x24, 0x42, 0x66, 249}
                                             : Color{0x1D, 0x35, 0x53, 247})
                                  : (hovered ? Color{0x2C, 0x31, 0x3A, 247}
                                             : Color{0x21, 0x24, 0x2B, 242});
        const Color border = active ? (hovered ? kMaterialAccentBright : kMaterialAccent)
                                    : (hovered ? Color{0x7D, 0x86, 0x96, 235}
                                               : Color{0x49, 0x4E, 0x5A, 228});
        drawList.AddRoundedRect(button, radius, fill);
        drawList.AddRoundedRectOutline(button, radius, hairline, border);
        float x = button.x + S(10.0f);
        if (i < 9) {
            // Only the first nine renderers carry a shortcut; the badge shows
            // the live binding (1..9 by default, customizable in 个性设置).
            const float keySize = S(19.0f);
            const std::string keyText =
                Shortcuts().Display(MaterialAssignAction(static_cast<int>(i)));
            const float keyWidth =
                std::min(S(76.0f), std::max(keySize, fonts_.Measure(keyText, kMeshFaceBold,
                                                                     keyPx) +
                                                       S(8.0f)));
            const Rect keyRect{x, button.center().y - keySize * 0.5f, keyWidth, keySize};
            drawList.AddRoundedRect(keyRect, S(5.0f),
                                    active ? Color{0x12, 0x28, 0x42, 250}
                                           : Color{0x15, 0x18, 0x1E, 248});
            drawList.AddRoundedRectOutline(keyRect, S(5.0f), hairline,
                                           active ? WithAlpha(kMaterialAccent, 220)
                                                  : Color{0x58, 0x5F, 0x6C, 225});
            const float available = std::max(0.0f, keyWidth - S(8.0f));
            const float textWidth =
                std::min(fonts_.Measure(keyText, kMeshFaceBold, keyPx), available);
            drawList.AddTextEllipsized(
                fonts_, keyRect.center().x - textWidth * 0.5f,
                BaselineInRect(keyRect, kMeshFaceBold, keyPx), keyText, kMeshFaceBold, keyPx,
                active ? Color{0xEA, 0xF4, 0xFF, 255} : Color{0xC5, 0xCC, 0xD8, 245},
                available);
            x += keyWidth + S(6.0f);
        }
        // Blender-style material preview swatch: the assigned texture (or the
        // generated UV preview) as a tiny rounded thumbnail instead of a flat
        // colour dot, so each slot is recognisable at a glance.
        const float thumbSize = S(20.0f);
        const Rect thumbRect{x, button.center().y - thumbSize * 0.5f, thumbSize, thumbSize};
        const SceneMaterialRuntimePtr runtime = AcquireSceneMaterialRuntime(
            projectRoot_, renderer.materialFile, renderer.materialMode);
        const SceneTexturePtr thumbnail = runtime && runtime->valid && runtime->baseColor
                                              ? runtime->baseColor
                                              : MakeBuiltinSceneTexture("uv_grid");
        drawList.AddRoundedRect(thumbRect, S(4.5f), Color{0x0E, 0x11, 0x17, 250});
        if (thumbnail) {
            AddMaterialThumbnail(drawList, *thumbnail, thumbRect.inset(S(1.6f)), 16, 255);
        }
        drawList.AddRoundedRectOutline(thumbRect, S(4.5f), hairline,
                                       active ? WithAlpha(kMaterialAccentBright, 220)
                                              : Color{0x4A, 0x52, 0x62, 220});
        x += thumbSize + S(7.0f);
        const Rect textRect{x, button.y, std::max(0.0f, button.right() - S(8.0f) - x), button.h};
        if (textRect.w > 1.0f) {
            const Color textColor = active ? Color{0xF3, 0xF8, 0xFF, 255}
                                           : Color{0xDD, 0xE2, 0xEA, 245};
            drawList.AddTextEllipsized(fonts_, textRect.x,
                                       BaselineInRect(textRect, kMeshFaceRegular, px),
                                       renderer.id, kMeshFaceRegular, px, textColor, textRect.w);
        }
    }
}

// ---------------------------------------------------------------------------
// Material Mode UV workspace: docked Blender-style UV editor and UV editing
// ---------------------------------------------------------------------------

float EditorWorkspace::ClampSceneMaterialUvRatio(const Panel& panel, float ratio) const {
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f) {
        return ratio;
    }
    // Both halves keep enough room for their controls: the 3D view for the
    // camera / gizmo and the UV dock for its header, square canvas and tools.
    const float minViewport = std::min(S(320.0f), body.w * 0.35f);
    const float minDock = std::min(S(280.0f), body.w * 0.30f);
    const float lo = minDock / body.w;
    const float hi = 1.0f - minViewport / body.w;
    if (lo >= hi) {
        return 0.5f;
    }
    return std::clamp(ratio, lo, hi);
}

Rect EditorWorkspace::SceneMaterialUvPanelRect(const Panel& panel) const {
    if (!panel.scene.materialMode) {
        return {};
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    float width = 0.0f;
    if (panel.sceneMaterialUvRatio > 0.0f) {
        width = body.w * ClampSceneMaterialUvRatio(panel, panel.sceneMaterialUvRatio);
    } else {
        width = std::clamp(body.w * 0.36f, S(300.0f), S(380.0f));
        width = std::min(width, body.w * 0.52f);
    }
    return {body.right() - width, body.y, width, body.h};
}

Rect EditorWorkspace::SceneMaterialUvPanelRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvPanelRect(*panel);
}

Rect EditorWorkspace::SceneMaterialUvSplitterRect(const Panel& panel) const {
    const Rect dock = SceneMaterialUvPanelRect(panel);
    const Rect body = SceneBodyRect(panel);
    if (dock.w <= 1.0f || body.w <= 1.0f) {
        return {};
    }
    const float hitWidth = std::max(8.0f, S(8.0f));
    const Rect rect{dock.x - hitWidth * 0.5f, body.y, hitWidth, body.h};
    const float left = std::max(body.x, rect.x);
    const float right = std::min(body.right(), rect.right());
    if (right <= left) {
        return {};
    }
    return {left, rect.y, right - left, rect.h};
}

Rect EditorWorkspace::SceneMaterialUvSplitterRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvSplitterRect(*panel);
}

int EditorWorkspace::SceneMaterialUvSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
            continue;
        }
        const Rect hit = SceneMaterialUvSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneMaterialUvSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneUvSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        activeSceneUvSplitter_ = SceneSplitterState{};
        return;
    }
    const Rect body = SceneBodyRect(*panel);
    if (body.w <= 1.0f) {
        return;
    }
    const float dividerX = input.mouseX - activeSceneUvSplitter_.grabOffset;
    const float dockWidth = body.right() - dividerX;
    panel->sceneMaterialUvRatio = ClampSceneMaterialUvRatio(*panel, dockWidth / body.w);
}

Rect EditorWorkspace::SceneMeshViewportBody(const Panel& panel) const {
    const Rect body = SceneBodyRect(panel);
    const Rect uvPanel = SceneMaterialUvPanelRect(panel);
    if (uvPanel.w > 0.0f && uvPanel.x > body.x) {
        return {body.x, body.y, std::max(1.0f, uvPanel.x - body.x), body.h};
    }
    return body;
}

Rect EditorWorkspace::SceneMeshViewportRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMeshViewportBody(*panel);
}

Rect EditorWorkspace::SceneMaterialUvCanvasRect(const Panel& panel) const {
    const Rect dock = SceneMaterialUvPanelRect(panel);
    if (dock.w <= 1.0f || dock.h <= 1.0f) {
        return {};
    }
    const float headerH = S(62.0f);
    const float toolbarH = S(36.0f);
    // Two footer rows: G / R / S transform buttons above the reset / fit /
    // rotate tools, plus a little room for the shortcut hint.
    const float footerH = S(90.0f);
    const float margin = S(14.0f);
    const float availableW = std::max(S(40.0f), dock.w - margin * 2.0f);
    const float availableH =
        std::max(S(40.0f), dock.h - headerH - toolbarH - footerH - margin * 2.0f);
    const float side = std::min(availableW, availableH);
    return {dock.x + (dock.w - side) * 0.5f,
            dock.y + headerH + toolbarH + margin + std::max(0.0f, (availableH - side) * 0.5f),
            side, side};
}

Rect EditorWorkspace::SceneMaterialUvCanvasRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvCanvasRect(*panel);
}

Rect EditorWorkspace::SceneMaterialUvButtonRect(const Panel& panel, int index) const {
    const Rect dock = SceneMaterialUvPanelRect(panel);
    if (dock.w <= 1.0f || index < 0 || index > 2) {
        return {};
    }
    const float padding = S(12.0f);
    const float gap = S(6.0f);
    const float height = S(28.0f);
    const float width = std::max(S(30.0f), (dock.w - padding * 2.0f - gap * 2.0f) / 3.0f);
    return {dock.x + padding + static_cast<float>(index) * (width + gap),
            dock.bottom() - S(12.0f) - height, width, height};
}

Rect EditorWorkspace::SceneMaterialUvModeRect(int panelId, int modeIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.materialMode || modeIndex < 0 || modeIndex > 2) {
        return {};
    }
    const Rect dock = SceneMaterialUvPanelRect(*panel);
    if (dock.w <= 1.0f) {
        return {};
    }
    const float padding = S(12.0f);
    const float gap = S(5.0f);
    const float height = S(26.0f);
    const float width = std::max(S(30.0f), (dock.w - padding * 2.0f - gap * 2.0f) / 3.0f);
    return {dock.x + padding + static_cast<float>(modeIndex) * (width + gap),
            dock.y + S(62.0f) + S(5.0f), width, height};
}

Rect EditorWorkspace::SceneMaterialUvToolRect(int panelId, int toolIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.materialMode || toolIndex < 0 || toolIndex > 2) {
        return {};
    }
    const Rect button = SceneMaterialUvButtonRect(*panel, toolIndex);
    if (button.w <= 1.0f) {
        return {};
    }
    return {button.x, button.y - S(6.0f) - S(28.0f), button.w, S(28.0f)};
}

Rect EditorWorkspace::SceneMaterialUvResetRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvButtonRect(*panel, 0);
}

Rect EditorWorkspace::SceneMaterialUvFitRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvButtonRect(*panel, 1);
}

Rect EditorWorkspace::SceneMaterialUvRotateRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    return SceneMaterialUvButtonRect(*panel, 2);
}

int EditorWorkspace::SceneMaterialActiveRenderer(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return -1;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || object->meshRenderers.empty()) {
        return -1;
    }
    const int highlighted = SceneMaterialHighlightedRenderer(panel.id);
    if (highlighted >= 0 &&
        static_cast<size_t>(highlighted) < object->meshRenderers.size()) {
        return highlighted;
    }
    if (!state.editSelected.empty()) {
        const std::vector<int> owners = BuildFaceRendererOwners(*object);
        for (int face : state.editSelected) {
            if (face >= 0 && static_cast<size_t>(face) < owners.size() && owners[face] >= 0) {
                return owners[face];
            }
        }
    }
    return 0;
}

int EditorWorkspace::SceneMaterialActiveRenderer(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    return SceneMaterialActiveRenderer(*panel);
}

SceneTexturePtr EditorWorkspace::SceneMaterialActiveTexture(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return nullptr;
    }
    const SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    const int rendererIndex = SceneMaterialActiveRenderer(*panel);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return nullptr;
    }
    const SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    const SceneMaterialRuntimePtr runtime =
        AcquireSceneMaterialRuntime(projectRoot_, renderer.materialFile, renderer.materialMode);
    return runtime && runtime->valid && runtime->baseColor ? runtime->baseColor
                                                           : MakeBuiltinSceneTexture("uv_grid");
}

bool EditorWorkspace::SceneMaterialUvCornerScreenPosition(int panelId, int faceIndex,
                                                          int cornerIndex, Vec2& out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        faceIndex < 0 || cornerIndex < 0) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(panel->scene.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const SceneMesh& mesh = *object->mesh;
    if (static_cast<size_t>(faceIndex) >= mesh.polygons.size() ||
        static_cast<size_t>(cornerIndex) >= mesh.polygons[static_cast<size_t>(faceIndex)].size()) {
        return false;
    }
    const Rect canvas = SceneMaterialUvCanvasRect(*panel);
    if (canvas.w <= 1.0f) {
        return false;
    }
    Vec2 uv{};
    if (static_cast<size_t>(faceIndex) < mesh.polygonUVs.size() &&
        static_cast<size_t>(cornerIndex) < mesh.polygonUVs[static_cast<size_t>(faceIndex)].size()) {
        uv = mesh.polygonUVs[static_cast<size_t>(faceIndex)][static_cast<size_t>(cornerIndex)];
    } else {
        const std::vector<Vec2> defaults = SceneMeshDefaultFaceUVs(
            mesh.vertices, mesh.polygons[static_cast<size_t>(faceIndex)]);
        if (static_cast<size_t>(cornerIndex) < defaults.size()) {
            uv = defaults[static_cast<size_t>(cornerIndex)];
        }
    }
    out = UvEditorToCanvas(canvas, panel->uvView, uv);
    return true;
}

// ---------------------------------------------------------------------------
// UV topology: welded UV vertices and UV edges.
// ---------------------------------------------------------------------------

struct UvTopology {
    struct Edge {
        int a = 0;
        int b = 0;
    };

    std::vector<std::vector<int>> faceVerts;
    std::vector<Vec2> verts;
    std::vector<Edge> edges;
    std::vector<std::vector<int>> faceEdges;
};

UvTopology BuildUvTopology(const SceneMesh& mesh,
                           const std::vector<std::vector<Vec2>>& uvs) {
    UvTopology topology;
    const size_t faceCount = mesh.polygons.size();
    topology.faceVerts.resize(faceCount);
    std::map<std::tuple<int, long long, long long>, int> vertexLookup;
    std::map<std::pair<int, int>, int> edgeLookup;
    for (size_t p = 0; p < faceCount; ++p) {
        const size_t corners = mesh.polygons[p].size();
        topology.faceVerts[p].assign(corners, -1);
        if (p >= uvs.size() || uvs[p].size() != corners) {
            continue;
        }
        for (size_t c = 0; c < corners; ++c) {
            const Vec2& uv = uvs[p][c];
            if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
                continue;
            }
            // A UV vertex is welded across corners only when they belong to
            // the same mesh vertex and share the same UV coordinate. Separate
            // UV loops that merely touch at a coordinate stay independent,
            // while continuous faces across a shared mesh edge move together.
            const std::tuple<int, long long, long long> key{
                static_cast<int>(mesh.polygons[p][c]),
                std::llround(static_cast<double>(uv.x) * 1.0e5),
                std::llround(static_cast<double>(uv.y) * 1.0e5)};
            auto found = vertexLookup.find(key);
            int id = -1;
            if (found == vertexLookup.end()) {
                id = static_cast<int>(topology.verts.size());
                vertexLookup.emplace(key, id);
                topology.verts.push_back(uv);
            } else {
                id = found->second;
            }
            topology.faceVerts[p][c] = id;
        }
    }
    topology.faceEdges.resize(faceCount);
    for (size_t p = 0; p < faceCount; ++p) {
        const size_t corners = topology.faceVerts[p].size();
        topology.faceEdges[p].assign(corners, -1);
        if (corners < 2) {
            continue;
        }
        for (size_t c = 0; c < corners; ++c) {
            const int a = topology.faceVerts[p][c];
            const int b = topology.faceVerts[p][(c + 1) % corners];
            if (a < 0 || b < 0 || a == b) {
                continue;
            }
            const std::pair<int, int> key{std::min(a, b), std::max(a, b)};
            auto found = edgeLookup.find(key);
            int id = -1;
            if (found == edgeLookup.end()) {
                id = static_cast<int>(topology.edges.size());
                edgeLookup.emplace(key, id);
                topology.edges.push_back({key.first, key.second});
            } else {
                id = found->second;
            }
            topology.faceEdges[p][c] = id;
        }
    }
    return topology;
}

// Only the active Mesh Renderer's UV islands are shown and editable in the
// UV editor. These masks mark the faces the active renderer owns and the UV
// vertices / edges used by those faces.
struct UvVisibility {
    std::vector<bool> faces;
    std::vector<bool> verts;
    std::vector<bool> edges;
};

UvVisibility BuildUvVisibility(const SceneObject& object, const UvTopology& topology,
                               int activeRenderer) {
    UvVisibility visible;
    visible.faces.assign(topology.faceVerts.size(), false);
    visible.verts.assign(topology.verts.size(), false);
    visible.edges.assign(topology.edges.size(), false);
    const std::vector<int> owners = BuildFaceRendererOwners(object);
    for (size_t p = 0; p < topology.faceVerts.size(); ++p) {
        if (p >= owners.size() || owners[p] != activeRenderer) {
            continue;
        }
        visible.faces[p] = true;
        for (int vertex : topology.faceVerts[p]) {
            if (vertex >= 0 && static_cast<size_t>(vertex) < visible.verts.size()) {
                visible.verts[static_cast<size_t>(vertex)] = true;
            }
        }
        for (int edge : topology.faceEdges[p]) {
            if (edge >= 0 && static_cast<size_t>(edge) < visible.edges.size()) {
                visible.edges[static_cast<size_t>(edge)] = true;
            }
        }
    }
    return visible;
}

const std::vector<std::vector<Vec2>>* SceneUvDisplayLayer(
    const SceneMesh& mesh, std::vector<std::vector<Vec2>>& storage) {
    if (SceneMeshHasValidUVs(mesh)) {
        return &mesh.polygonUVs;
    }
    storage = SceneMeshDefaultUVs(mesh);
    return &storage;
}

std::vector<bool> UvVertexPreference(const UvTopology& topology, const std::set<int>& faces) {
    std::vector<bool> preferred(topology.verts.size(), false);
    for (int face : faces) {
        if (face < 0 || static_cast<size_t>(face) >= topology.faceVerts.size()) {
            continue;
        }
        for (int vertex : topology.faceVerts[static_cast<size_t>(face)]) {
            if (vertex >= 0 && static_cast<size_t>(vertex) < preferred.size()) {
                preferred[static_cast<size_t>(vertex)] = true;
            }
        }
    }
    return preferred;
}

std::vector<bool> UvEdgePreference(const UvTopology& topology, const std::set<int>& faces) {
    std::vector<bool> preferred(topology.edges.size(), false);
    for (int face : faces) {
        if (face < 0 || static_cast<size_t>(face) >= topology.faceEdges.size()) {
            continue;
        }
        for (int edge : topology.faceEdges[static_cast<size_t>(face)]) {
            if (edge >= 0 && static_cast<size_t>(edge) < preferred.size()) {
                preferred[static_cast<size_t>(edge)] = true;
            }
        }
    }
    return preferred;
}

int PickUvVertexAt(const UvTopology& topology, const Rect& canvas, const UvEditorView& view,
                   float x, float y, const std::vector<bool>* preferred = nullptr,
                   const std::vector<bool>* visible = nullptr) {
    const float radius = 10.0f;
    float best = radius * radius;
    bool bestPreferred = false;
    int hit = -1;
    for (size_t i = 0; i < topology.verts.size(); ++i) {
        if (visible && (i >= visible->size() || !(*visible)[i])) {
            continue;
        }
        const Vec2 point = UvEditorToCanvas(canvas, view, topology.verts[i]);
        const float dx = point.x - x;
        const float dy = point.y - y;
        const float distance = dx * dx + dy * dy;
        const bool isPreferred =
            preferred && i < preferred->size() && (*preferred)[i];
        if (distance > radius * radius) {
            continue;
        }
        if (hit < 0 || distance < best - 0.01f ||
            (std::fabs(distance - best) <= 0.01f && (isPreferred || !bestPreferred)) ||
            (distance <= best && !isPreferred && !bestPreferred)) {
            best = distance;
            bestPreferred = isPreferred;
            hit = static_cast<int>(i);
        }
    }
    return hit;
}

int PickUvEdgeAt(const UvTopology& topology, const Rect& canvas, const UvEditorView& view,
                 float x, float y, const std::vector<bool>* preferred = nullptr,
                 const std::vector<bool>* visible = nullptr) {
    const float radius = 8.0f;
    float best = radius;
    bool bestPreferred = false;
    int hit = -1;
    for (size_t i = 0; i < topology.edges.size(); ++i) {
        if (visible && (i >= visible->size() || !(*visible)[i])) {
            continue;
        }
        const UvTopology::Edge& edge = topology.edges[i];
        if (edge.a < 0 || edge.b < 0 ||
            static_cast<size_t>(edge.a) >= topology.verts.size() ||
            static_cast<size_t>(edge.b) >= topology.verts.size()) {
            continue;
        }
        const Vec2 a =
            UvEditorToCanvas(canvas, view, topology.verts[static_cast<size_t>(edge.a)]);
        const Vec2 b =
            UvEditorToCanvas(canvas, view, topology.verts[static_cast<size_t>(edge.b)]);
        const float distance = DistanceToSegment({x, y}, a, b);
        if (distance > radius) {
            continue;
        }
        const bool isPreferred =
            preferred && i < preferred->size() && (*preferred)[i];
        if (hit < 0 || distance < best - 0.01f ||
            (std::fabs(distance - best) <= 0.01f && (isPreferred || !bestPreferred)) ||
            (distance <= best && !isPreferred && !bestPreferred)) {
            best = distance;
            bestPreferred = isPreferred;
            hit = static_cast<int>(i);
        }
    }
    return hit;
}

int PickUvFaceAt(const UvTopology& topology, const Rect& canvas, const UvEditorView& view,
                 float x, float y, const std::vector<bool>* visible = nullptr) {
    const Vec2 mouse{x, y};
    // Later polygons are drawn on top of earlier ones, so search back to front.
    for (size_t p = topology.faceVerts.size(); p-- > 0;) {
        if (visible && (p >= visible->size() || !(*visible)[p])) {
            continue;
        }
        const std::vector<int>& corners = topology.faceVerts[p];
        if (corners.size() < 3) {
            continue;
        }
        std::vector<Vec2> points;
        points.reserve(corners.size());
        bool valid = true;
        for (int vertex : corners) {
            if (vertex < 0 || static_cast<size_t>(vertex) >= topology.verts.size()) {
                valid = false;
                break;
            }
            points.push_back(
                UvEditorToCanvas(canvas, view, topology.verts[static_cast<size_t>(vertex)]));
        }
        if (!valid) {
            continue;
        }
        for (size_t c = 1; c + 1 < points.size(); ++c) {
            if (PointInTriangle2D(mouse, points[0], points[c], points[c + 1])) {
                return static_cast<int>(p);
            }
        }
    }
    return -1;
}

bool EditorWorkspace::StartSceneUvTransformModal(Panel& panel, SceneTransformMode mode) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !panel.scene.materialMode ||
        (mode != SceneTransformMode::Grab && mode != SceneTransformMode::Rotate &&
         mode != SceneTransformMode::Scale)) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || state.uvSelected.empty()) {
        return false;
    }
    SceneMesh& mesh = *object->mesh;
    SceneMeshEnsureUVs(mesh);
    const UvTopology topology = BuildUvTopology(mesh, mesh.polygonUVs);

    std::set<int> vertexIds;
    std::set<int> faceIds;
    if (state.uvSelectMode == SceneMeshSelectMode::Vertex) {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < topology.verts.size()) {
                vertexIds.insert(index);
            }
        }
    } else if (state.uvSelectMode == SceneMeshSelectMode::Edge) {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < topology.edges.size()) {
                const UvTopology::Edge& edge = topology.edges[static_cast<size_t>(index)];
                vertexIds.insert(edge.a);
                vertexIds.insert(edge.b);
            }
        }
    } else {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < mesh.polygons.size()) {
                faceIds.insert(index);
            }
        }
    }

    std::set<std::pair<int, int>> corners;
    if (state.uvSelectMode == SceneMeshSelectMode::Vertex ||
        state.uvSelectMode == SceneMeshSelectMode::Edge) {
        if (vertexIds.empty()) {
            return false;
        }
        // Moving a UV vertex / edge moves every loop welded at that UV
        // coordinate, exactly like picking the shared point in Blender.
        for (size_t p = 0; p < topology.faceVerts.size(); ++p) {
            for (size_t c = 0; c < topology.faceVerts[p].size(); ++c) {
                if (vertexIds.count(topology.faceVerts[p][c]) > 0) {
                    corners.emplace(static_cast<int>(p), static_cast<int>(c));
                }
            }
        }
    } else {
        if (faceIds.empty()) {
            return false;
        }
        // Moving a UV face only moves that face's own loops, even when
        // another face happens to touch it at the same coordinate.
        for (int face : faceIds) {
            for (size_t c = 0; c < topology.faceVerts[static_cast<size_t>(face)].size(); ++c) {
                corners.emplace(face, static_cast<int>(c));
            }
        }
    }
    if (corners.empty()) {
        return false;
    }

    SceneTransformModalState modal;
    modal.active = true;
    modal.panelId = panel.id;
    modal.target = SceneTransformTarget::UvElements;
    modal.mode = mode;
    modal.axis = SceneTransformAxis::None;
    modal.startMouseX = mouseX_;
    modal.startMouseY = mouseY_;
    modal.dirtyBefore = state.dirty;
    modal.meshObjectId = object->id;
    bool haveBounds = false;
    Vec2 minimum{};
    Vec2 maximum{};
    for (const std::pair<int, int>& corner : corners) {
        const Vec2 uv = mesh.polygonUVs[static_cast<size_t>(corner.first)]
                                      [static_cast<size_t>(corner.second)];
        modal.uvCorners.push_back(corner);
        modal.uvOriginals.push_back(uv);
        if (!haveBounds) {
            minimum = uv;
            maximum = uv;
            haveBounds = true;
        } else {
            minimum.x = std::min(minimum.x, uv.x);
            minimum.y = std::min(minimum.y, uv.y);
            maximum.x = std::max(maximum.x, uv.x);
            maximum.y = std::max(maximum.y, uv.y);
        }
    }
    if (!haveBounds) {
        return false;
    }
    modal.uvPivot = {(minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f};
    state.editHover = -1;
    state.uvHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    transformModal_ = std::move(modal);
    return true;
}

void EditorWorkspace::ConvertSceneUvSelection(Panel& panel, SceneMeshSelectMode fromMode,
                                              SceneMeshSelectMode toMode) {
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        state.uvSelected.clear();
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    std::vector<std::vector<Vec2>> fallback;
    const UvTopology topology = BuildUvTopology(mesh, *SceneUvDisplayLayer(mesh, fallback));
    const UvVisibility visible = BuildUvVisibility(*object, topology,
                                                   SceneMaterialActiveRenderer(panel));
    const std::set<int> old = state.uvSelected;
    std::set<int> selectedVerts;
    std::set<int> selectedEdges;
    std::set<int> selectedFaces;
    if (fromMode == SceneMeshSelectMode::Vertex) {
        for (int index : old) {
            if (index >= 0 && static_cast<size_t>(index) < topology.verts.size()) {
                selectedVerts.insert(index);
            }
        }
        for (size_t e = 0; e < topology.edges.size(); ++e) {
            if (selectedVerts.count(topology.edges[e].a) > 0 &&
                selectedVerts.count(topology.edges[e].b) > 0) {
                selectedEdges.insert(static_cast<int>(e));
            }
        }
        for (size_t p = 0; p < topology.faceVerts.size(); ++p) {
            if (topology.faceVerts[p].size() < 3) {
                continue;
            }
            bool all = true;
            for (int vertex : topology.faceVerts[p]) {
                if (selectedVerts.count(vertex) == 0) {
                    all = false;
                    break;
                }
            }
            if (all) {
                selectedFaces.insert(static_cast<int>(p));
            }
        }
    } else if (fromMode == SceneMeshSelectMode::Edge) {
        for (int index : old) {
            if (index < 0 || static_cast<size_t>(index) >= topology.edges.size()) {
                continue;
            }
            selectedEdges.insert(index);
            selectedVerts.insert(topology.edges[static_cast<size_t>(index)].a);
            selectedVerts.insert(topology.edges[static_cast<size_t>(index)].b);
        }
        for (size_t p = 0; p < topology.faceEdges.size(); ++p) {
            if (topology.faceEdges[p].empty()) {
                continue;
            }
            bool all = true;
            for (int edge : topology.faceEdges[p]) {
                if (edge < 0 || selectedEdges.count(edge) == 0) {
                    all = false;
                    break;
                }
            }
            if (all) {
                selectedFaces.insert(static_cast<int>(p));
            }
        }
    } else {
        for (int index : old) {
            if (index < 0 || static_cast<size_t>(index) >= topology.faceVerts.size()) {
                continue;
            }
            if (static_cast<size_t>(index) >= visible.faces.size() ||
                !visible.faces[static_cast<size_t>(index)]) {
                continue;
            }
            selectedFaces.insert(index);
            for (int vertex : topology.faceVerts[static_cast<size_t>(index)]) {
                if (vertex >= 0) {
                    selectedVerts.insert(vertex);
                }
            }
            for (int edge : topology.faceEdges[static_cast<size_t>(index)]) {
                if (edge >= 0) {
                    selectedEdges.insert(edge);
                }
            }
        }
    }
    std::set<int> converted;
    if (toMode == SceneMeshSelectMode::Vertex) {
        converted = std::move(selectedVerts);
    } else if (toMode == SceneMeshSelectMode::Edge) {
        converted = std::move(selectedEdges);
    } else {
        converted = std::move(selectedFaces);
    }
    const std::vector<bool>& mask = toMode == SceneMeshSelectMode::Vertex
                                        ? visible.verts
                                        : (toMode == SceneMeshSelectMode::Edge ? visible.edges
                                                                               : visible.faces);
    for (auto it = converted.begin(); it != converted.end();) {
        if (*it < 0 || static_cast<size_t>(*it) >= mask.size() ||
            !mask[static_cast<size_t>(*it)]) {
            it = converted.erase(it);
        } else {
            ++it;
        }
    }
    state.uvSelected = std::move(converted);
}

void EditorWorkspace::SetSceneUvSelectionMode(Panel& panel, SceneMeshSelectMode mode) {
    SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    if (state.uvSelectMode == mode) {
        return;
    }
    ConvertSceneUvSelection(panel, state.uvSelectMode, mode);
    state.uvSelectMode = mode;
    state.uvHover = -1;
    state.editHover = -1;
}

void EditorWorkspace::SyncSceneUvFromMaterialSelection(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    if (state.uvSelectMode != SceneMeshSelectMode::Face) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        state.uvSelected.clear();
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    std::vector<std::vector<Vec2>> fallback;
    const UvTopology topology = BuildUvTopology(mesh, *SceneUvDisplayLayer(mesh, fallback));
    const UvVisibility visible = BuildUvVisibility(*object, topology,
                                                   SceneMaterialActiveRenderer(panel));
    std::set<int> selected;
    for (int face : state.editSelected) {
        if (face >= 0 && static_cast<size_t>(face) < visible.faces.size() &&
            visible.faces[static_cast<size_t>(face)]) {
            selected.insert(face);
        }
    }
    state.uvSelected = std::move(selected);
}

void EditorWorkspace::ApplySceneUvSelectionClick(Panel& panel, float x, float y, bool shift,
                                                 bool ctrl) {
    SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    std::vector<std::vector<Vec2>> fallback;
    const UvTopology topology = BuildUvTopology(mesh, *SceneUvDisplayLayer(mesh, fallback));
    const UvVisibility visible = BuildUvVisibility(*object, topology,
                                                   SceneMaterialActiveRenderer(panel));
    const Rect canvas = SceneMaterialUvCanvasRect(panel);
    const bool additive = shift || ctrl;
    if (state.uvSelectMode == SceneMeshSelectMode::Vertex) {
        const std::vector<bool> preferred = UvVertexPreference(topology, state.editSelected);
        const int hit =
            PickUvVertexAt(topology, canvas, panel.uvView, x, y, &preferred, &visible.verts);
        if (hit < 0) {
            if (!additive) {
                state.uvSelected.clear();
            }
            state.uvHover = -1;
            return;
        }
        if (additive) {
            if (state.uvSelected.count(hit) > 0) {
                state.uvSelected.erase(hit);
            } else {
                state.uvSelected.insert(hit);
            }
        } else {
            state.uvSelected = {hit};
        }
        state.uvHover = hit;
        return;
    }
    if (state.uvSelectMode == SceneMeshSelectMode::Edge) {
        const std::vector<bool> preferred = UvEdgePreference(topology, state.editSelected);
        const int hit =
            PickUvEdgeAt(topology, canvas, panel.uvView, x, y, &preferred, &visible.edges);
        if (hit < 0) {
            if (!additive) {
                state.uvSelected.clear();
            }
            state.uvHover = -1;
            return;
        }
        if (additive) {
            if (state.uvSelected.count(hit) > 0) {
                state.uvSelected.erase(hit);
            } else {
                state.uvSelected.insert(hit);
            }
        } else {
            state.uvSelected = {hit};
        }
        state.uvHover = hit;
        return;
    }
    const int face = PickUvFaceAt(topology, canvas, panel.uvView, x, y, &visible.faces);
    if (face < 0) {
        if (!additive) {
            state.uvSelected.clear();
            state.editSelected.clear();
        }
        state.uvHover = -1;
        state.editHover = -1;
        return;
    }
    if (additive) {
        if (state.uvSelected.count(face) > 0) {
            state.uvSelected.erase(face);
        } else {
            state.uvSelected.insert(face);
        }
    } else {
        state.uvSelected = {face};
    }
    // Face picks also choose the faces for material assignment so a single
    // click in the UV panel is enough to move or re-assign that face.
    state.editSelected = state.uvSelected;
    state.editSelectMode = SceneMeshSelectMode::Face;
    state.uvHover = face;
    state.editHover = -1;
}

void EditorWorkspace::CancelSceneUvBox(Panel& panel, bool restore) {
    if (restore && sceneUvBox_.active && sceneUvBox_.dragging &&
        panel.type == PanelType::SceneEditor && sceneUvBox_.panelId == panel.id) {
        panel.uvView.center = sceneUvBox_.startViewCenter;
    }
    sceneUvBox_ = SceneUvBoxState{};
}

bool EditorWorkspace::HandleSceneMaterialUvInput(const UiInput& input) {
    Panel* panel = nullptr;
    if (sceneUvBox_.active) {
        panel = FindPanel(sceneUvBox_.panelId);
        if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
            !panel->scene.materialMode) {
            sceneUvBox_ = SceneUvBoxState{};
            return false;
        }
        SceneUiState& state = panel->scene;
        if (ContainsKey(input, GLFW_KEY_ESCAPE) || input.mousePressedRight) {
            CancelSceneUvBox(*panel, true);
            state.uvHover = -1;
            return true;
        }
        if (input.mouseDown) {
            sceneUvBox_.currentX = input.mouseX;
            sceneUvBox_.currentY = input.mouseY;
            const float dx = sceneUvBox_.currentX - sceneUvBox_.startX;
            const float dy = sceneUvBox_.currentY - sceneUvBox_.startY;
            const float threshold = S(4.0f);
            if (dx * dx + dy * dy > threshold * threshold) {
                sceneUvBox_.dragging = true;
            }
            if (sceneUvBox_.dragging) {
                PanUvEditorView(panel->uvView, SceneMaterialUvCanvasRect(*panel),
                                sceneUvBox_.startViewCenter, dx, dy);
                state.uvHover = -1;
                state.editHover = -1;
            }
            return true;
        }
        if (input.mouseReleased) {
            const SceneUvBoxState box = sceneUvBox_;
            sceneUvBox_ = SceneUvBoxState{};
            if (box.dragging) {
                // Finish the pan at the release position; the view change is
                // transient and never touches the mesh or its history.
                PanUvEditorView(panel->uvView, SceneMaterialUvCanvasRect(*panel),
                                box.startViewCenter, input.mouseX - box.startX,
                                input.mouseY - box.startY);
                state.uvHover = -1;
                state.editHover = -1;
            } else {
                ApplySceneUvSelectionClick(*panel, box.startX, box.startY,
                                           box.shift || input.shift, box.ctrl || input.ctrl);
            }
            return true;
        }
        return true;
    }

    Panel* hovered = PanelAt(mouseX_, mouseY_);
    if (!hovered || hovered->type != PanelType::SceneEditor || !hovered->scene.loaded ||
        !hovered->scene.materialMode) {
        return false;
    }
    const Rect dock = SceneMaterialUvPanelRect(*hovered);
    if (dock.w <= 1.0f || !dock.contains(input.mouseX, input.mouseY)) {
        return false;
    }
    panel = hovered;
    SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    const bool hasMesh = object && object->mesh.has_value();
    const Rect canvas = SceneMaterialUvCanvasRect(*panel);

    if (input.mousePressed) {
        for (int index = 0; index < 3; ++index) {
            const Rect button = SceneMaterialUvButtonRect(*panel, index);
            if (button.w <= 1.0f || !button.contains(input.mouseX, input.mouseY)) {
                continue;
            }
            if (index == 0) {
                (void)ResetSelectedSceneUVs(panel->id);
            } else if (index == 1) {
                (void)FitSelectedSceneUVs(panel->id);
            } else {
                (void)RotateSelectedSceneUVs90(panel->id);
            }
            return true;
        }
        static const SceneTransformMode kToolModes[3] = {
            SceneTransformMode::Grab, SceneTransformMode::Rotate, SceneTransformMode::Scale};
        for (int index = 0; index < 3; ++index) {
            const Rect button = SceneMaterialUvToolRect(panel->id, index);
            if (button.w <= 1.0f || !button.contains(input.mouseX, input.mouseY)) {
                continue;
            }
            if (!StartSceneUvTransformModal(*panel, kToolModes[index])) {
                state.uvSelected.clear();
            }
            return true;
        }
        for (int index = 0; index < 3; ++index) {
            const Rect tab = SceneMaterialUvModeRect(panel->id, index);
            if (tab.w <= 1.0f || !tab.contains(input.mouseX, input.mouseY)) {
                continue;
            }
            const SceneMeshSelectMode mode =
                index == 0 ? SceneMeshSelectMode::Vertex
                           : (index == 1 ? SceneMeshSelectMode::Edge : SceneMeshSelectMode::Face);
            SetSceneUvSelectionMode(*panel, mode);
            return true;
        }
        if (canvas.w > 1.0f && canvas.inset(-S(8.0f)).contains(input.mouseX, input.mouseY)) {
            sceneUvBox_ = SceneUvBoxState{};
            sceneUvBox_.active = true;
            sceneUvBox_.panelId = panel->id;
            sceneUvBox_.startX = input.mouseX;
            sceneUvBox_.startY = input.mouseY;
            sceneUvBox_.currentX = input.mouseX;
            sceneUvBox_.currentY = input.mouseY;
            sceneUvBox_.startViewCenter = panel->uvView.center;
            sceneUvBox_.shift = input.shift;
            sceneUvBox_.ctrl = input.ctrl;
            state.uvHover = -1;
            state.editHover = -1;
            state.lastClickId = -1;
            state.lastClickTime = -10000.0;
            return true;
        }
        // A click on empty dock space (header / margins) is consumed here.
        return true;
    }

    // Wheel over the dock belongs to the UV editor, never to the 3D camera.
    // Over the canvas it zooms the infinite texture around the pointer.
    if (std::fabs(input.scrollX) > 0.0001f || std::fabs(input.scrollY) > 0.0001f) {
        if (canvas.w > 1.0f && canvas.h > 1.0f && std::fabs(input.scrollY) > 0.0001f &&
            canvas.inset(-S(8.0f)).contains(input.mouseX, input.mouseY)) {
            ZoomUvEditorView(panel->uvView, canvas, input.mouseX, input.mouseY,
                             input.scrollY);
        }
        return true;
    }

    // Keyboard shortcuts while the pointer is over the UV editor dock.
    if (!hasMesh) {
        return false;
    }
    if (MatchesShortcut(input, ShortcutAction::MeshEditSelectVertex)) {
        SetSceneUvSelectionMode(*panel, SceneMeshSelectMode::Vertex);
        return true;
    }
    if (MatchesShortcut(input, ShortcutAction::MeshEditSelectEdge)) {
        SetSceneUvSelectionMode(*panel, SceneMeshSelectMode::Edge);
        return true;
    }
    if (MatchesShortcut(input, ShortcutAction::MeshEditSelectFace)) {
        SetSceneUvSelectionMode(*panel, SceneMeshSelectMode::Face);
        return true;
    }
    const SceneMesh& mesh = *object->mesh;
    auto topology = [&]() {
        std::vector<std::vector<Vec2>> fallback;
        return BuildUvTopology(mesh, *SceneUvDisplayLayer(mesh, fallback));
    };
    if (MatchesShortcut(input, ShortcutAction::MeshEditSelectAll, false, true)) {
        const UvTopology topo = topology();
        const UvVisibility visible =
            BuildUvVisibility(*object, topo, SceneMaterialActiveRenderer(*panel));
        state.uvSelected.clear();
        if (state.uvSelectMode == SceneMeshSelectMode::Vertex) {
            for (size_t i = 0; i < topo.verts.size(); ++i) {
                if (i < visible.verts.size() && visible.verts[i]) {
                    state.uvSelected.insert(static_cast<int>(i));
                }
            }
        } else if (state.uvSelectMode == SceneMeshSelectMode::Edge) {
            for (size_t i = 0; i < topo.edges.size(); ++i) {
                if (i < visible.edges.size() && visible.edges[i]) {
                    state.uvSelected.insert(static_cast<int>(i));
                }
            }
        } else {
            for (size_t i = 0; i < mesh.polygons.size(); ++i) {
                if (i < visible.faces.size() && visible.faces[i]) {
                    state.uvSelected.insert(static_cast<int>(i));
                }
            }
            state.editSelected = state.uvSelected;
            state.editSelectMode = SceneMeshSelectMode::Face;
        }
        state.uvHover = -1;
        return true;
    }
    if (MatchesShortcut(input, ShortcutAction::MeshEditDeselectAll)) {
        state.uvSelected.clear();
        if (state.uvSelectMode == SceneMeshSelectMode::Face) {
            state.editSelected.clear();
        }
        state.uvHover = -1;
        return true;
    }
    if (MatchesShortcut(input, ShortcutAction::MeshEditInvertSelection)) {
        const UvTopology topo = topology();
        const UvVisibility visible =
            BuildUvVisibility(*object, topo, SceneMaterialActiveRenderer(*panel));
        const std::vector<bool>& mask = state.uvSelectMode == SceneMeshSelectMode::Vertex
                                            ? visible.verts
                                            : (state.uvSelectMode == SceneMeshSelectMode::Edge
                                                   ? visible.edges
                                                   : visible.faces);
        std::set<int> inverted;
        for (size_t i = 0; i < mask.size(); ++i) {
            if (mask[i] && state.uvSelected.count(static_cast<int>(i)) == 0) {
                inverted.insert(static_cast<int>(i));
            }
        }
        state.uvSelected = std::move(inverted);
        if (state.uvSelectMode == SceneMeshSelectMode::Face) {
            state.editSelected = state.uvSelected;
        }
        state.uvHover = -1;
        return true;
    }
    if (MatchesShortcut(input, ShortcutAction::SceneGrab) ||
        MatchesShortcut(input, ShortcutAction::SceneRotate) ||
        MatchesShortcut(input, ShortcutAction::SceneScale)) {
        // TryStartSceneTransformModal already had the first chance. With an
        // empty UV selection these are a consumed no-op so they never leak to
        // material assignment or the outliner.
        return true;
    }

    // Hover feedback for the element under the pointer.
    state.uvHover = -1;
    if (!transformModal_.active && canvas.w > 1.0f &&
        canvas.inset(-S(8.0f)).contains(input.mouseX, input.mouseY)) {
        const UvTopology topo = topology();
        const UvVisibility visible =
            BuildUvVisibility(*object, topo, SceneMaterialActiveRenderer(*panel));
        if (state.uvSelectMode == SceneMeshSelectMode::Vertex) {
            const std::vector<bool> preferred = UvVertexPreference(topo, state.editSelected);
            state.uvHover = PickUvVertexAt(topo, canvas, panel->uvView, input.mouseX,
                                           input.mouseY, &preferred, &visible.verts);
        } else if (state.uvSelectMode == SceneMeshSelectMode::Edge) {
            const std::vector<bool> preferred = UvEdgePreference(topo, state.editSelected);
            state.uvHover = PickUvEdgeAt(topo, canvas, panel->uvView, input.mouseX,
                                         input.mouseY, &preferred, &visible.edges);
        } else {
            state.uvHover = PickUvFaceAt(topo, canvas, panel->uvView, input.mouseX,
                                         input.mouseY, &visible.faces);
        }
    }
    // Consume hover / wheel / release over the dock so it never falls through
    // to the 3D marquee or object picking.
    return input.mousePressedRight || input.mouseReleased;
}

bool EditorWorkspace::ApplySceneMaterialUvOperation(Panel& panel, const char* label,
                                                    int operation) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !panel.scene.materialMode) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || object->mesh->polygons.empty()) {
        return false;
    }
    SceneMesh& mesh = *object->mesh;
    SceneMeshEnsureUVs(mesh);
    std::vector<int> faces;
    for (int face : state.editSelected) {
        if (face >= 0 && static_cast<size_t>(face) < mesh.polygons.size()) {
            faces.push_back(face);
        }
    }
    if (faces.empty()) {
        if (operation != 0) {
            return false;
        }
        for (size_t p = 0; p < mesh.polygons.size(); ++p) {
            faces.push_back(static_cast<int>(p));
        }
    }
    bool changed = false;
    const auto differs = [](const Vec2& a, const Vec2& b) {
        return std::fabs(a.x - b.x) > 1.0e-6f || std::fabs(a.y - b.y) > 1.0e-6f;
    };
    if (operation == 0) {
        const std::vector<std::vector<Vec2>> defaults = SceneMeshDefaultUVs(mesh);
        for (int face : faces) {
            const size_t p = static_cast<size_t>(face);
            const std::vector<Vec2>& faceDefaults =
                p < defaults.size() ? defaults[p]
                                    : SceneMeshDefaultFaceUVs(mesh.vertices, mesh.polygons[p]);
            for (size_t corner = 0; corner < faceDefaults.size(); ++corner) {
                if (differs(mesh.polygonUVs[p][corner], faceDefaults[corner])) {
                    changed = true;
                }
                mesh.polygonUVs[p][corner] = faceDefaults[corner];
            }
        }
    } else {
        Vec2 minimum{std::numeric_limits<float>::infinity(),
                     std::numeric_limits<float>::infinity()};
        Vec2 maximum{-std::numeric_limits<float>::infinity(),
                     -std::numeric_limits<float>::infinity()};
        for (int face : faces) {
            for (const Vec2& uv : mesh.polygonUVs[static_cast<size_t>(face)]) {
                minimum.x = std::min(minimum.x, uv.x);
                minimum.y = std::min(minimum.y, uv.y);
                maximum.x = std::max(maximum.x, uv.x);
                maximum.y = std::max(maximum.y, uv.y);
            }
        }
        const float spanX = maximum.x - minimum.x;
        const float spanY = maximum.y - minimum.y;
        if (!(std::max(spanX, spanY) > 1.0e-6f)) {
            return false;
        }
        const Vec2 center{(minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f};
        if (operation == 1) {
            const float factor = 1.0f / std::max(spanX, spanY);
            for (int face : faces) {
                for (Vec2& uv : mesh.polygonUVs[static_cast<size_t>(face)]) {
                    const Vec2 next{(uv.x - center.x) * factor + 0.5f,
                                    (uv.y - center.y) * factor + 0.5f};
                    if (differs(uv, next)) {
                        changed = true;
                    }
                    uv = next;
                }
            }
        } else if (operation == 2) {
            for (int face : faces) {
                for (Vec2& uv : mesh.polygonUVs[static_cast<size_t>(face)]) {
                    // 90 degrees counter-clockwise around the selection bounds.
                    const Vec2 next{center.x - (uv.y - center.y),
                                    center.y + (uv.x - center.x)};
                    if (differs(uv, next)) {
                        changed = true;
                    }
                    uv = next;
                }
            }
        }
    }
    if (!changed) {
        return false;
    }
    MarkSceneDirty(panel);
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    CommitSceneHistory(panel, label);
    return true;
}

bool EditorWorkspace::ResetSelectedSceneUVs(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && ApplySceneMaterialUvOperation(*panel, "重置 UV", 0);
}

bool EditorWorkspace::FitSelectedSceneUVs(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && ApplySceneMaterialUvOperation(*panel, "适配 UV 到 0–1", 1);
}

bool EditorWorkspace::RotateSelectedSceneUVs90(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && ApplySceneMaterialUvOperation(*panel, "旋转 UV 90°", 2);
}

SceneMeshSelectMode EditorWorkspace::SceneUvSelectionMode(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return SceneMeshSelectMode::Face;
    }
    return panel->scene.uvSelectMode;
}

int EditorWorkspace::SceneUvSelectedCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return 0;
    }
    return static_cast<int>(panel->scene.uvSelected.size());
}

bool EditorWorkspace::SceneUvElementSelected(int panelId, SceneMeshSelectMode mode,
                                             int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return false;
    }
    return panel->scene.uvSelectMode == mode && panel->scene.uvSelected.count(index) > 0;
}

int EditorWorkspace::SceneUvHoveredElement(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return -1;
    }
    return panel->scene.uvHover;
}

bool EditorWorkspace::SceneUvTransformActive(int panelId) const {
    return transformModal_.active && transformModal_.panelId == panelId &&
           transformModal_.target == SceneTransformTarget::UvElements;
}

float EditorWorkspace::SceneUvZoom(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return 1.0f;
    }
    return panel->uvView.zoom;
}

Vec2 EditorWorkspace::SceneUvViewCenter(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.materialMode) {
        return {0.5f, 0.5f};
    }
    return panel->uvView.center;
}

void EditorWorkspace::DrawSceneMaterialUvEditor(DrawList& drawList, const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    if (!state.materialMode) {
        return;
    }
    const Rect dock = SceneMaterialUvPanelRect(panel);
    const Rect canvas = SceneMaterialUvCanvasRect(panel);
    if (dock.w <= 1.0f || dock.h <= 1.0f || canvas.w <= 1.0f || canvas.h <= 1.0f) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || object->meshRenderers.empty()) {
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const int activeRenderer = SceneMaterialActiveRenderer(panel);
    const SceneMeshRenderer& renderer =
        activeRenderer >= 0 && static_cast<size_t>(activeRenderer) < object->meshRenderers.size()
            ? object->meshRenderers[static_cast<size_t>(activeRenderer)]
            : object->meshRenderers.front();
    const SceneMaterialRuntimePtr uvRuntime =
        AcquireSceneMaterialRuntime(projectRoot_, renderer.materialFile, renderer.materialMode);
    const bool materialPreview = uvRuntime && uvRuntime->valid && uvRuntime->baseColor;
    const SceneTexturePtr texture = materialPreview ? uvRuntime->baseColor
                                                    : MakeBuiltinSceneTexture("uv_grid");
    const bool transforming = transformModal_.active && transformModal_.panelId == panel.id &&
                              transformModal_.target == SceneTransformTarget::UvElements;
    const bool interactive = !actionMenu_.open && modal_.kind == ModalKind::None &&
                             propertyPopup_.kind == PropertyPopupKind::None &&
                             propertyEdit_.field == ScenePropertyField::None &&
                             draggingPanelId_ < 0 && !sceneFly_.active && !transforming;
    const int boldPx = Px(13.0f);
    const int smallPx = Px(11.0f);
    const float hairline = std::max(1.0f, S(1.0f));

    drawList.SetScissor(dock);
    drawList.AddRect(dock, Color{0x15, 0x18, 0x1F, 255});
    // The 3D view / UV editor divider is draggable; highlight it while hovered
    // or held like the other workspace splitters.
    const bool dividerActive =
        activeSceneUvSplitter_.panelId == panel.id || hoverSceneUvSplitterPanelId_ == panel.id;
    drawList.AddRect({dock.x, dock.y, dividerActive ? std::max(2.0f, S(2.0f)) : S(1.0f), dock.h},
                     dividerActive ? theme_.accent : Color{0x36, 0x43, 0x59, 255});

    // Header: title, active image name and a small UV badge.
    const Rect titleRect{dock.x + S(16.0f), dock.y + S(10.0f), dock.w - S(32.0f), S(22.0f)};
    drawList.AddRoundedRect({titleRect.x, titleRect.y + S(3.0f), S(3.0f), S(16.0f)}, S(1.5f),
                            kMaterialAccent);
    drawList.AddText(fonts_, titleRect.x + S(11.0f),
                     BaselineInRect(titleRect, kMeshFaceBold, boldPx), "UV 编辑器",
                     kMeshFaceBold, boldPx, Color{0xF2, 0xF5, 0xFA, 255});
    const std::string badge = "UV";
    const float badgeWidth = fonts_.Measure(badge, kMeshFaceBold, Px(10.0f)) + S(14.0f);
    const Rect badgeRect{titleRect.right() - badgeWidth, titleRect.y + S(2.0f), badgeWidth,
                         S(18.0f)};
    drawList.AddRoundedRect(badgeRect, S(5.0f), Color{0x1D, 0x35, 0x53, 240});
    drawList.AddRoundedRectOutline(badgeRect, S(5.0f), hairline, WithAlpha(kMaterialAccent, 170));
    const float badgeTextW = fonts_.Measure(badge, kMeshFaceBold, Px(10.0f));
    drawList.AddText(fonts_, badgeRect.center().x - badgeTextW * 0.5f,
                     BaselineInRect(badgeRect, kMeshFaceBold, Px(10.0f)), badge, kMeshFaceBold,
                     Px(10.0f), Color{0xD8, 0xEA, 0xFF, 255});
    const Rect subRect{dock.x + S(27.0f), dock.y + S(30.0f), dock.w - S(40.0f), S(20.0f)};
    std::string subtitle = "活动贴图 · " + texture->name;
    if (!materialPreview) {
        subtitle += "（预览）";
    }
    const char* selectionName = state.uvSelectMode == SceneMeshSelectMode::Vertex
                                    ? "顶点"
                                    : (state.uvSelectMode == SceneMeshSelectMode::Edge
                                           ? "边"
                                           : "面");
    subtitle += " · ";
    subtitle += selectionName;
    subtitle += " " + std::to_string(state.uvSelected.size());
    subtitle += " · " +
                std::to_string(static_cast<int>(std::lround(panel.uvView.zoom * 100.0f))) + "%";
    drawList.AddTextEllipsized(fonts_, subRect.x, BaselineInRect(subRect, kMeshFaceRegular, smallPx),
                               subtitle, kMeshFaceRegular, smallPx, Color{0x93, 0xA3, 0xBC, 255},
                               subRect.w);
    drawList.AddRect({dock.x + S(14.0f), dock.y + S(56.0f), dock.w - S(28.0f), hairline},
                     WithAlpha(Color{0x42, 0x4E, 0x66, 255}, 180));

    // Selection mode tabs: 顶点 / 边 / 面, like Blender's 1 / 2 / 3 modes.
    static const char* const kModeLabels[3] = {"顶点 1", "边 2", "面 3"};
    for (int index = 0; index < 3; ++index) {
        const Rect tab = SceneMaterialUvModeRect(panel.id, index);
        if (tab.w <= 1.0f || tab.h <= 1.0f) {
            continue;
        }
        const bool active =
            state.uvSelectMode ==
            (index == 0 ? SceneMeshSelectMode::Vertex
                        : (index == 1 ? SceneMeshSelectMode::Edge
                                      : SceneMeshSelectMode::Face));
        const bool hovered = interactive && tab.contains(mouseX_, mouseY_);
        const Color fill = active ? Color{0x22, 0x45, 0x70, 252}
                                  : (hovered ? Color{0x25, 0x2C, 0x39, 250}
                                             : Color{0x1B, 0x20, 0x2A, 248});
        drawList.AddRoundedRect(tab, S(6.0f), fill);
        drawList.AddRoundedRectOutline(
            tab, S(6.0f), hairline,
            active ? kMaterialAccentBright
                   : (hovered ? Color{0x5A, 0x6C, 0x86, 240} : Color{0x35, 0x3F, 0x51, 235}));
        const int tabPx = Px(11.0f);
        const float labelWidth = fonts_.Measure(kModeLabels[index], kMeshFaceBold, tabPx);
        const float offset = std::max(S(2.0f), (tab.w - labelWidth) * 0.5f);
        drawList.AddTextEllipsized(
            fonts_, tab.x + offset, BaselineInRect(tab, kMeshFaceBold, tabPx), kModeLabels[index],
            kMeshFaceBold, tabPx,
            active ? Color{0xF3, 0xF8, 0xFF, 255}
                   : (hovered ? Color{0xE2, 0xEA, 0xF5, 255} : Color{0x9F, 0xAD, 0xC3, 255}),
            tab.w - offset - S(2.0f));
    }

    // Canvas frame and the infinite texture plane. The active texture repeats
    // across the whole canvas; every integer-UV tile boundary gets a light
    // edge line with a dark casing so it stays visible on any texture colour.
    drawList.AddRoundedRect({canvas.x - S(4.0f), canvas.y - S(4.0f), canvas.w + S(8.0f),
                             canvas.h + S(8.0f)},
                            S(8.0f), Color{0x0B, 0x0D, 0x12, 255});
    drawList.AddRect(canvas, Color{0x1B, 0x1F, 0x28, 255});
    const UvEditorView& uvView = panel.uvView;
    if (texture) {
        AddUvEditorMosaic(drawList, texture, canvas, uvView);
    }
    const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, uvView);
    const Vec2 canvasCentre = canvas.center();
    const float halfSpanU = canvas.w * 0.5f / pixelsPerUnit;
    const float halfSpanV = canvas.h * 0.5f / pixelsPerUnit;
    const int firstTileU = static_cast<int>(std::ceil(uvView.center.x - halfSpanU - 1.0e-4f));
    const int lastTileU = static_cast<int>(std::floor(uvView.center.x + halfSpanU + 1.0e-4f));
    const int firstTileV = static_cast<int>(std::ceil(uvView.center.y - halfSpanV - 1.0e-4f));
    const int lastTileV = static_cast<int>(std::floor(uvView.center.y + halfSpanV + 1.0e-4f));
    const float tileShadowWidth = std::max(2.0f, S(2.4f));
    const float tileEdgeWidth = std::max(1.0f, S(1.2f));
    for (int tileU = firstTileU; tileU <= lastTileU; ++tileU) {
        const float x =
            canvasCentre.x + (static_cast<float>(tileU) - uvView.center.x) * pixelsPerUnit;
        drawList.AddLine({x, canvas.y}, {x, canvas.bottom()}, tileShadowWidth,
                         kUvTileEdgeShadow);
    }
    for (int tileV = firstTileV; tileV <= lastTileV; ++tileV) {
        const float y =
            canvasCentre.y - (static_cast<float>(tileV) - uvView.center.y) * pixelsPerUnit;
        drawList.AddLine({canvas.x, y}, {canvas.right(), y}, tileShadowWidth,
                         kUvTileEdgeShadow);
    }
    for (int tileU = firstTileU; tileU <= lastTileU; ++tileU) {
        const float x =
            canvasCentre.x + (static_cast<float>(tileU) - uvView.center.x) * pixelsPerUnit;
        drawList.AddLine({x, canvas.y}, {x, canvas.bottom()}, tileEdgeWidth, kUvTileEdgeColor);
    }
    for (int tileV = firstTileV; tileV <= lastTileV; ++tileV) {
        const float y =
            canvasCentre.y - (static_cast<float>(tileV) - uvView.center.y) * pixelsPerUnit;
        drawList.AddLine({canvas.x, y}, {canvas.right(), y}, tileEdgeWidth, kUvTileEdgeColor);
    }
    // Small axis hints in the lower-left and upper-left corners.
    drawList.AddText(fonts_, canvas.x + S(4.0f), canvas.bottom() - S(4.0f), "U", kMeshFaceBold,
                     Px(9.0f), WithAlpha(Color{0xF5, 0xC5, 0x5A, 255}, 190));
    drawList.AddText(fonts_, canvas.x + S(4.0f), canvas.y + S(13.0f), "V", kMeshFaceBold,
                     Px(9.0f), WithAlpha(Color{0x7A, 0xD7, 0xA6, 255}, 190));

    // UV lattice / topology from the displayed UVs (defaults are used only
    // when an imported mesh has no valid UV layer yet).
    std::vector<std::vector<Vec2>> fallbackUVs;
    const UvTopology topology =
        BuildUvTopology(mesh, *SceneUvDisplayLayer(mesh, fallbackUVs));
    const UvVisibility visible = BuildUvVisibility(*object, topology, activeRenderer);
    const size_t faceCount = mesh.polygons.size();
    const size_t vertexCount = topology.verts.size();
    const size_t edgeCount = topology.edges.size();
    std::vector<bool> selectedVertex(vertexCount, false);
    std::vector<bool> selectedEdge(edgeCount, false);
    std::vector<bool> selectedFace(faceCount, false);
    const bool faceBased = state.uvSelectMode == SceneMeshSelectMode::Face;
    if (state.uvSelectMode == SceneMeshSelectMode::Vertex) {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < vertexCount) {
                selectedVertex[static_cast<size_t>(index)] = true;
            }
        }
        for (size_t e = 0; e < edgeCount; ++e) {
            if (selectedVertex[static_cast<size_t>(topology.edges[e].a)] &&
                selectedVertex[static_cast<size_t>(topology.edges[e].b)]) {
                selectedEdge[e] = true;
            }
        }
    } else if (state.uvSelectMode == SceneMeshSelectMode::Edge) {
        for (int index : state.uvSelected) {
            if (index >= 0 && static_cast<size_t>(index) < edgeCount) {
                selectedEdge[static_cast<size_t>(index)] = true;
                selectedVertex[static_cast<size_t>(topology.edges[static_cast<size_t>(index)].a)] =
                    true;
                selectedVertex[static_cast<size_t>(topology.edges[static_cast<size_t>(index)].b)] =
                    true;
            }
        }
    } else {
        for (int index : state.uvSelected) {
            if (index < 0 || static_cast<size_t>(index) >= faceCount) {
                continue;
            }
            selectedFace[static_cast<size_t>(index)] = true;
            for (int vertex : topology.faceVerts[static_cast<size_t>(index)]) {
                if (vertex >= 0 && static_cast<size_t>(vertex) < vertexCount) {
                    selectedVertex[static_cast<size_t>(vertex)] = true;
                }
            }
            for (int edge : topology.faceEdges[static_cast<size_t>(index)]) {
                if (edge >= 0 && static_cast<size_t>(edge) < edgeCount) {
                    selectedEdge[static_cast<size_t>(edge)] = true;
                }
            }
        }
    }
    int hoveredVertex = -1;
    int hoveredEdge = -1;
    int hoveredFace = -1;
    if (interactive && state.uvHover >= 0) {
        if (state.uvSelectMode == SceneMeshSelectMode::Vertex &&
            static_cast<size_t>(state.uvHover) < vertexCount) {
            hoveredVertex = state.uvHover;
        } else if (state.uvSelectMode == SceneMeshSelectMode::Edge &&
                   static_cast<size_t>(state.uvHover) < edgeCount) {
            hoveredEdge = state.uvHover;
        } else if (faceBased && static_cast<size_t>(state.uvHover) < faceCount) {
            hoveredFace = state.uvHover;
        }
    }

    // Unselected wireframe of the active Mesh Renderer only: other renderers'
    // UV islands are not shown in this renderer's UV editor.
    for (size_t p = 0; p < faceCount; ++p) {
        if (selectedFace[p] || p >= visible.faces.size() || !visible.faces[p]) {
            continue;
        }
        const size_t corners = topology.faceVerts[p].size();
        if (corners < 2) {
            continue;
        }
        const Color wire = Color{0xDD, 0xE8, 0xFA, 196};
        for (size_t c = 0; c < corners; ++c) {
            const int a = topology.faceVerts[p][c];
            const int b = topology.faceVerts[p][(c + 1) % corners];
            if (a < 0 || b < 0 || static_cast<size_t>(a) >= vertexCount ||
                static_cast<size_t>(b) >= vertexCount) {
                continue;
            }
            drawList.AddLine(UvEditorToCanvas(canvas, uvView, topology.verts[static_cast<size_t>(a)]),
                             UvEditorToCanvas(canvas, uvView, topology.verts[static_cast<size_t>(b)]),
                             std::max(1.0f, S(1.15f)), wire);
        }
    }

    // Hovered face (Face mode): a soft lighter orange tint.
    if (hoveredFace >= 0 && static_cast<size_t>(hoveredFace) < visible.faces.size() &&
        visible.faces[static_cast<size_t>(hoveredFace)] &&
        !selectedFace[static_cast<size_t>(hoveredFace)]) {
        const std::vector<int>& corners = topology.faceVerts[static_cast<size_t>(hoveredFace)];
        if (corners.size() >= 3) {
            std::vector<Vec2> points;
            points.reserve(corners.size());
            bool valid = true;
            for (int vertex : corners) {
                if (vertex < 0 || static_cast<size_t>(vertex) >= vertexCount) {
                    valid = false;
                    break;
                }
                points.push_back(UvEditorToCanvas(canvas, uvView,
                                                  topology.verts[static_cast<size_t>(vertex)]));
            }
            if (valid) {
                drawList.AddPolygonFan(points.data(), static_cast<int>(points.size()),
                                       WithAlpha(kMeshHoverOrange, 38));
                for (size_t c = 0; c < points.size(); ++c) {
                    drawList.AddLine(points[c], points[(c + 1) % points.size()],
                                     std::max(1.5f, S(2.0f)), WithAlpha(kMeshHoverOrange, 220));
                }
            }
        }
    }

    // Selected faces: translucent orange fill like selected mesh faces in 3D.
    if (faceBased) {
        for (size_t p = 0; p < faceCount; ++p) {
            if (!selectedFace[p] || p >= visible.faces.size() || !visible.faces[p] ||
                topology.faceVerts[p].size() < 3) {
                continue;
            }
            std::vector<Vec2> points;
            points.reserve(topology.faceVerts[p].size());
            bool valid = true;
            for (int vertex : topology.faceVerts[p]) {
                if (vertex < 0 || static_cast<size_t>(vertex) >= vertexCount) {
                    valid = false;
                    break;
                }
                points.push_back(UvEditorToCanvas(canvas, uvView,
                                                  topology.verts[static_cast<size_t>(vertex)]));
            }
            if (valid) {
                drawList.AddPolygonFan(points.data(), static_cast<int>(points.size()),
                                       WithAlpha(kMeshSelectOrange, 50));
            }
        }
    }

    const auto drawEdge = [&](int edgeIndex, const Color& color, float coreWidth, float glowWidth,
                              uint8_t glowAlpha) {
        if (edgeIndex < 0 || static_cast<size_t>(edgeIndex) >= edgeCount) {
            return;
        }
        const UvTopology::Edge& edge = topology.edges[static_cast<size_t>(edgeIndex)];
        if (edge.a < 0 || edge.b < 0 || static_cast<size_t>(edge.a) >= vertexCount ||
            static_cast<size_t>(edge.b) >= vertexCount) {
            return;
        }
        const Vec2 a = UvEditorToCanvas(canvas, uvView, topology.verts[static_cast<size_t>(edge.a)]);
        const Vec2 b = UvEditorToCanvas(canvas, uvView, topology.verts[static_cast<size_t>(edge.b)]);
        if (glowWidth > 0.0f && glowAlpha > 0) {
            drawList.AddLineGradient(a, b, glowWidth, WithAlpha(color, glowAlpha),
                                     WithAlpha(color, glowAlpha));
        }
        drawList.AddLine(a, b, coreWidth, color);
    };

    // Selected UV edges: in vertex mode only edges whose both endpoints are
    // selected, in edge mode exactly the selected edges, in face mode the
    // border (and interior) edges of every selected face.
    for (size_t e = 0; e < edgeCount; ++e) {
        if (selectedEdge[e] && e < visible.edges.size() && visible.edges[e]) {
            drawEdge(static_cast<int>(e), kMeshSelectOrange, std::max(1.7f, S(2.2f)), S(5.5f), 52);
        }
    }
    if (hoveredEdge >= 0 && static_cast<size_t>(hoveredEdge) < visible.edges.size() &&
        visible.edges[static_cast<size_t>(hoveredEdge)] &&
        !selectedEdge[static_cast<size_t>(hoveredEdge)]) {
        drawEdge(hoveredEdge, kMeshHoverOrange, std::max(1.8f, S(2.4f)), S(5.5f), 46);
    }

    // Vertex markers: every UV vertex is visible in Vertex / Edge mode so it
    // is obvious what can be clicked; selected vertices are always orange.
    const bool showAllVertices =
        state.uvSelectMode == SceneMeshSelectMode::Vertex ||
        state.uvSelectMode == SceneMeshSelectMode::Edge;
    if (showAllVertices) {
        for (size_t v = 0; v < vertexCount; ++v) {
            if (v >= visible.verts.size() || !visible.verts[v] || selectedVertex[v] ||
                static_cast<int>(v) == hoveredVertex) {
                continue;
            }
            const Vec2 point = UvEditorToCanvas(canvas, uvView, topology.verts[v]);
            drawList.AddCircle(point, S(3.1f), Color{0x0C, 0x0E, 0x13, 225}, 18);
            drawList.AddCircle(point, S(2.0f), Color{0xC7, 0xD2, 0xE2, 230}, 18);
        }
    }
    for (size_t v = 0; v < vertexCount; ++v) {
        if (!selectedVertex[v] || v >= visible.verts.size() || !visible.verts[v]) {
            continue;
        }
        const Vec2 point = UvEditorToCanvas(canvas, uvView, topology.verts[v]);
        drawList.AddCircle(point, S(6.0f), Color{0x0C, 0x0E, 0x13, 235}, 20);
        drawList.AddCircle(point, S(4.2f), kMeshSelectOrange, 20);
    }
    if (hoveredVertex >= 0 && static_cast<size_t>(hoveredVertex) < vertexCount &&
        static_cast<size_t>(hoveredVertex) < visible.verts.size() &&
        visible.verts[static_cast<size_t>(hoveredVertex)]) {
        const Vec2 point =
            UvEditorToCanvas(canvas, uvView, topology.verts[static_cast<size_t>(hoveredVertex)]);
        drawList.AddCircle(point, S(6.6f), Color{0x0C, 0x0E, 0x13, 235}, 20);
        drawList.AddCircle(point, S(4.8f), kMeshHoverOrange, 20);
        drawList.AddCircle(point, S(1.8f), Color{255, 246, 230, 250}, 16);
    }

    // Hint between the canvas and the footer tools.
    const float hintTop = canvas.bottom() + S(6.0f);
    const Rect firstTool = SceneMaterialUvToolRect(panel.id, 0);
    const float footerTop = firstTool.w > 1.0f ? firstTool.y : SceneMaterialUvButtonRect(panel, 0).y;
    if (footerTop - hintTop >= S(12.0f)) {
        const std::string hint = "滚轮缩放 · 左键拖拽平移 · 1/2/3 点/边/面";
        const int hintPx = Px(10.0f);
        const Rect hintRect{dock.x + S(10.0f), hintTop, dock.w - S(20.0f), S(16.0f)};
        const float hintWidth = fonts_.Measure(hint, kMeshFaceRegular, hintPx);
        const float hintX = hintWidth <= hintRect.w ? hintRect.x + (hintRect.w - hintWidth) * 0.5f
                                                    : hintRect.x;
        drawList.AddTextEllipsized(fonts_, hintX, BaselineInRect(hintRect, kMeshFaceRegular, hintPx),
                                   hint, kMeshFaceRegular, hintPx, Color{0x7F, 0x8F, 0xA8, 255},
                                   hintRect.w);
    }

    const auto drawFooterButton = [&](const Rect& button, const std::string& label, bool active,
                                      bool hovered, bool enabled) {
        if (button.w <= 1.0f || button.h <= 1.0f) {
            return;
        }
        const Color fill = active ? Color{0x2B, 0x5C, 0x91, 252}
                                  : (hovered ? Color{0x25, 0x46, 0x6D, 250}
                                             : Color{0x1E, 0x23, 0x2D, 248});
        drawList.AddRoundedRect(button, S(7.0f), fill);
        drawList.AddRoundedRectOutline(
            button, S(7.0f), hairline,
            active ? kMaterialAccentBright
                   : (hovered ? kMaterialAccentBright : Color{0x40, 0x4A, 0x5D, 235}));
        const int buttonPx = Px(11.5f);
        const float labelWidth = fonts_.Measure(label, kMeshFaceBold, buttonPx);
        drawList.AddTextEllipsized(
            fonts_, button.center().x - std::min(labelWidth, button.w - S(8.0f)) * 0.5f,
            BaselineInRect(button, kMeshFaceBold, buttonPx), label, kMeshFaceBold, buttonPx,
            enabled ? (hovered || active ? Color{0xF5, 0xF9, 0xFF, 255}
                                         : Color{0xC9, 0xD5, 0xE6, 255})
                    : Color{0x62, 0x6C, 0x7D, 220},
            button.w - S(8.0f));
    };

    // Modal transform tools: 移动 / 旋转 / 缩放, mirroring the 3D view's G/R/S.
    const std::string toolLabels[3] = {
        "移动 " + Shortcuts().Display(ShortcutAction::SceneGrab),
        "旋转 " + Shortcuts().Display(ShortcutAction::SceneRotate),
        "缩放 " + Shortcuts().Display(ShortcutAction::SceneScale)};
    static const SceneTransformMode kToolModes[3] = {
        SceneTransformMode::Grab, SceneTransformMode::Rotate, SceneTransformMode::Scale};
    const bool hasSelection = !state.uvSelected.empty();
    for (int index = 0; index < 3; ++index) {
        const Rect button = SceneMaterialUvToolRect(panel.id, index);
        if (button.w <= 1.0f || button.h <= 1.0f) {
            continue;
        }
        const bool active = transforming && transformModal_.mode == kToolModes[index];
        const bool hovered = interactive && hasSelection && button.contains(mouseX_, mouseY_);
        drawFooterButton(button, toolLabels[index], active, hovered, hasSelection);
    }
    // UV operations: reset / fit / rotate 90 degrees.
    static const char* const kButtonLabels[3] = {"重置 UV", "适配 0–1", "旋转 90°"};
    for (int index = 0; index < 3; ++index) {
        const Rect button = SceneMaterialUvButtonRect(panel, index);
        if (button.w <= 1.0f || button.h <= 1.0f) {
            continue;
        }
        const bool enabled = index == 0 || !state.editSelected.empty();
        const bool hovered = interactive && enabled && button.contains(mouseX_, mouseY_);
        drawFooterButton(button, kButtonLabels[index], false, hovered, enabled);
    }
    // Restore the 3D viewport clip for the HUDs drawn after this dock.
    drawList.SetScissor(SceneMeshViewportBody(panel));
}

void EditorWorkspace::DrawSceneEditToolbar(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    if (!state.editMode) {
        return;
    }
    const Rect extrudeButton = SceneEditExtrudeButtonRect(panel.id);
    if (extrudeButton.w <= 1.0f || extrudeButton.h <= 1.0f) {
        return;
    }
    const Rect subdivideButton = SceneEditSubdivideButtonRect(panel.id);
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    const bool hasGeometry = object && object->mesh.has_value();
    const bool hasSelection = hasGeometry && !state.editSelected.empty();
    const bool extruding = transformModal_.active && transformModal_.panelId == panel.id &&
                           transformModal_.mode == SceneTransformMode::Extrude;
    const bool subdividing = sceneSubdivide_.active && sceneSubdivide_.panelId == panel.id;
    const bool canSubdivide =
        hasGeometry &&
        HasSubdivisibleMeshSelection(*object->mesh, state.editSelectMode, state.editSelected);
    const bool interactive = !actionMenu_.open && modal_.kind == ModalKind::None &&
                             propertyPopup_.kind == PropertyPopupKind::None &&
                             propertyEdit_.field == ScenePropertyField::None &&
                             !sceneSubdivide_.active;
    const float radius = S(9.0f);
    const float hairline = std::max(1.0f, S(1.0f));
    const auto drawToolButton = [&](const Rect& button, ShortcutAction action,
                                    const char* label, bool enabled, bool active,
                                    bool subdivideGlyph) {
        if (button.w <= 1.0f || button.h <= 1.0f) {
            return;
        }
        const bool hovered = interactive && enabled && button.contains(mouseX_, mouseY_);
        Color fill = Color{0x27, 0x21, 0x1C, 247};
        Color border = Color{0x8A, 0x59, 0x30, 228};
        Color content =
            enabled ? Color{0xF4, 0xEA, 0xDF, 248} : Color{0x8E, 0x82, 0x78, 180};
        Color keyColor =
            enabled ? Color{0xF2, 0xA6, 0x5D, 245} : Color{0x8E, 0x82, 0x78, 165};
        if (active) {
            fill = Color{0xE8, 0x82, 0x22, 255};
            border = WithAlpha(Color{0xFF, 0xD4, 0xA4, 255}, 170);
            content = Color{255, 255, 255, 255};
            keyColor = Color{255, 238, 220, 255};
        } else if (hovered) {
            fill = Color{0x35, 0x2A, 0x22, 250};
            border = Color{0xC9, 0x7C, 0x3F, 240};
            content = Color{255, 246, 236, 255};
            keyColor = Color{0xFF, 0xC0, 0x82, 255};
        }
        drawList.AddRoundedRect(button, radius, fill);
        drawList.AddRoundedRectOutline(button, radius, hairline, border);

        const float iconSize = S(18.0f);
        const Rect iconBox{button.center().x - iconSize * 0.5f, button.y + S(5.0f),
                           iconSize, iconSize};
        if (subdivideGlyph) {
            DrawSubdivideGlyph(drawList, iconBox, content);
        } else {
            DrawExtrudeGlyph(drawList, iconBox, content);
        }

        const int labelPx = Px(11.0f);
        const std::string text = label;
        const float labelWidth = fonts_.Measure(text, kMeshFaceBold, labelPx);
        const Rect labelRect{button.x, button.y + S(23.0f), button.w, S(15.0f)};
        drawList.AddText(fonts_, button.center().x - labelWidth * 0.5f,
                         BaselineInRect(labelRect, kMeshFaceBold, labelPx), text,
                         kMeshFaceBold, labelPx, content);

        const int keyPx = Px(9.0f);
        const std::string keyText = Shortcuts().Display(action);
        const Rect keyRect{button.x + S(4.0f), button.y + S(37.0f), button.w - S(8.0f),
                           S(11.0f)};
        const float keyWidth =
            std::min(fonts_.Measure(keyText, kMeshFaceRegular, keyPx), keyRect.w);
        if (keyWidth > 0.0f) {
            drawList.AddTextEllipsized(fonts_, keyRect.center().x - keyWidth * 0.5f,
                                       BaselineInRect(keyRect, kMeshFaceRegular, keyPx),
                                       keyText, kMeshFaceRegular, keyPx, keyColor,
                                       keyRect.w);
        }
    };
    drawToolButton(extrudeButton, ShortcutAction::MeshEditExtrude, "挤出", hasSelection,
                   extruding, false);
    drawToolButton(subdivideButton, ShortcutAction::MeshEditSubdivide, "细分", canSubdivide,
                   subdividing, true);
}

void EditorWorkspace::DrawSceneSubdivideHud(DrawList& drawList, const Panel& panel) {
    if (!sceneSubdivide_.active || sceneSubdivide_.panelId != panel.id) {
        return;
    }
    const Rect hud = SceneSubdivideHudRect(panel);
    if (hud.w <= 1.0f || hud.h <= 1.0f) {
        return;
    }
    // Same bottom bar as the G / R / S numeric HUD: dark rounded strip with an
    // accent hairline, identical font and padding.
    drawList.AddRoundedRect(hud, S(7.0f), Color{0x1C, 0x1C, 0x22, 235});
    drawList.AddRoundedRectOutline(hud, S(7.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 220));
    const int hudPx = Px(13.0f);
    drawList.AddTextEllipsized(fonts_, hud.x + S(12.0f),
                               BaselineInRect(hud, kMeshFaceRegular, hudPx),
                               SceneSubdivideHudText(), kMeshFaceRegular, hudPx,
                               Color{0xF4, 0xF5, 0xF8, 255}, hud.w - S(24.0f));
}

void EditorWorkspace::DrawSceneMeshHud(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    if ((!state.editMode && !state.materialMode) ||
        (state.editMode && (transformModal_.active || sceneSubdivide_.active))) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    const size_t total = EditElementCount(*object->mesh, state.editSelectMode);
    const size_t selected = state.editSelected.size();
    if (state.materialMode) {
        std::string status = "UV 材质   已选面 " + std::to_string(selected) + " / " +
                             std::to_string(object->mesh->polygons.size());
        const int highlighted = SceneMaterialHighlightedRenderer(panel.id);
        if (highlighted >= 0 &&
            static_cast<size_t>(highlighted) < object->meshRenderers.size()) {
            status += "   当前：" +
                      object->meshRenderers[static_cast<size_t>(highlighted)].id;
        } else if (selected > 0) {
            status += "   当前：多个材质";
        }
        std::string assignKeys;
        const size_t numbered = std::min<size_t>(9, object->meshRenderers.size());
        for (size_t i = 0; i < numbered; ++i) {
            if (!assignKeys.empty()) {
                assignKeys += "/";
            }
            assignKeys += Shortcuts().Display(MaterialAssignAction(static_cast<int>(i)));
        }
        status += "   " + assignKeys + " 或点击材质分配 · Shift 加选 · 拖拽框选 · " +
                  Shortcuts().Display(ShortcutAction::MeshEditSelectAll) + " 全选 · " +
                  Shortcuts().Display(ShortcutAction::MeshEditToggle) +
                  " 返回物体 · 右侧 UV 编辑器 G/R/S 变换（1/2/3 选点/边/面）";
        const int hudPx = Px(12.0f);
        const float textWidth = fonts_.Measure(status, kMeshFaceRegular, hudPx);
        const Rect hud{body.x + S(12.0f), body.bottom() - S(42.0f),
                       std::min(textWidth + S(24.0f), std::max(S(40.0f), body.w - S(24.0f))),
                       S(29.0f)};
        drawList.AddRoundedRect(hud, S(7.0f), Color{0x18, 0x1E, 0x28, 238});
        drawList.AddRoundedRectOutline(hud, S(7.0f), std::max(1.0f, S(1.0f)),
                                       WithAlpha(kMaterialAccent, 195));
        drawList.AddTextEllipsized(fonts_, hud.x + S(12.0f),
                                   BaselineInRect(hud, kMeshFaceRegular, hudPx), status,
                                   kMeshFaceRegular, hudPx, Color{0xF4, 0xF7, 0xFB, 255},
                                   hud.w - S(24.0f));
        return;
    }
    std::string status = std::string("已选") + SelectModeName(state.editSelectMode) + " " +
                         std::to_string(selected) + " / " + std::to_string(total);
    status += "   Shift 加选 · 拖拽框选 · " +
              Shortcuts().Display(ShortcutAction::MeshEditSelectAll) + " 全选 · " +
              Shortcuts().Display(ShortcutAction::MeshEditDeselectAll) + " 取消 · " +
              Shortcuts().Display(ShortcutAction::SceneGrab) + "/" +
              Shortcuts().Display(ShortcutAction::SceneRotate) + "/" +
              Shortcuts().Display(ShortcutAction::SceneScale) + " 变换 · " +
              Shortcuts().Display(ShortcutAction::MeshEditExtrude) + " 挤出 · " +
              Shortcuts().Display(ShortcutAction::MeshEditSubdivide) + " 细分 · " +
              Shortcuts().Display(ShortcutAction::MeshEditDelete) + "/" +
              Shortcuts().Display(ShortcutAction::MeshEditDeleteAlt) + " 删除 · " +
              Shortcuts().Display(ShortcutAction::MeshEditToggle) + " 退出编辑";
    const int hudPx = Px(12.0f);
    const float textWidth = fonts_.Measure(status, kMeshFaceRegular, hudPx);
    const Rect hud{body.x + S(12.0f), body.bottom() - S(42.0f),
                   std::min(textWidth + S(24.0f), std::max(S(40.0f), body.w - S(24.0f))),
                   S(29.0f)};
    drawList.AddRoundedRect(hud, S(7.0f), Color{0x1C, 0x1C, 0x22, 235});
    drawList.AddRoundedRectOutline(hud, S(7.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(kMeshSelectOrange, 185));
    drawList.AddTextEllipsized(fonts_, hud.x + S(12.0f),
                               BaselineInRect(hud, kMeshFaceRegular, hudPx), status,
                               kMeshFaceRegular, hudPx, Color{0xF4, 0xF5, 0xF8, 255},
                               hud.w - S(24.0f));
}

} // namespace intro
