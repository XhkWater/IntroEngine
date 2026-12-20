#include "editor_workspace.h"

#include "draw.h"
#include "font.h"
#include "icons.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace intro {
namespace {

constexpr int kMeshFaceRegular = 0;
constexpr int kMeshFaceBold = 1;

// Blender's Edit Mode uses warm orange for selected mesh elements. The
// viewport has a fixed dark background, so these colours deliberately do not
// follow the light / dark application theme.
const Color kMeshSelectOrange{0xFF, 0x99, 0x2E, 255};
const Color kMeshHoverOrange{0xFF, 0xC4, 0x78, 255};
const Color kMeshWireColor{0x12, 0x14, 0x19, 242};
const Color kMeshVertexRim{0xEC, 0xEF, 0xF4, 225};
const Color kMeshBarFill{0x20, 0x21, 0x25, 238};
const Color kMeshBarBorder{0x54, 0x56, 0x5C, 220};

struct MeshEditCamera {
    Vec3 eye{};
    Vec3 forward{};
    Vec3 right{};
    Vec3 up{};
    Vec2 center{};
    float focal = 1.0f;
    float orthoScale = 1.0f;
    bool perspective = true;
};

Vec3 MeshAdd(const Vec3& a, const Vec3& b);
Vec3 MeshScale(const Vec3& v, float s);

MeshEditCamera BuildMeshEditCamera(const SceneViewState& view, const Rect& body) {
    MeshEditCamera camera;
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
    if (camera.perspective && cameraPoint.z < 0.05f) {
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
        constexpr float kNear = 0.05f;
        if (ca.z < kNear && cb.z < kNear) {
            return false;
        }
        if (ca.z < kNear) {
            const float t = (kNear - ca.z) / (cb.z - ca.z);
            ca = MeshAdd(ca, MeshScale(MeshSub(cb, ca), t));
        }
        if (cb.z < kNear) {
            const float t = (kNear - cb.z) / (ca.z - cb.z);
            cb = MeshAdd(cb, MeshScale(MeshSub(ca, cb), t));
        }
    }
    outA = MeshProjectCamera(camera, ca);
    outB = MeshProjectCamera(camera, cb);
    return true;
}

uint8_t MeshChannel(float value) {
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

Color MeshShade(const Vec3& normal, const Vec3& viewDirection, const Vec3& base,
                const SceneMeshRenderer& renderer) {
    // A fixed key light travelling from the upper front-left of the default
    // view keeps the three visible cube sides readable without affecting the
    // editable scene lights.
    const Vec3 lightDirection = MeshNormalize({-0.35f, -0.55f, 0.78f});
    const float diffuse = std::max(0.0f, MeshDot(normal, lightDirection));
    const float metallic = std::clamp(renderer.metallic, 0.0f, 1.0f);
    const float smoothness = std::clamp(renderer.smoothness, 0.0f, 1.0f);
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

size_t EditElementCount(const SceneMesh& mesh, SceneMeshSelectMode mode) {
    switch (mode) {
    case SceneMeshSelectMode::Vertex:
        return mesh.vertices.size();
    case SceneMeshSelectMode::Edge:
        return SceneMeshEdges(mesh).size();
    case SceneMeshSelectMode::Face:
        return SceneMeshValidTriangleCount(mesh);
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

} // namespace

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
        object->mesh->triangles.size() < 3) {
        return false;
    }
    state.editMode = true;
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
    state.editObjectId = -1;
    state.editSelected.clear();
    state.editHover = -1;
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.meshEdit && sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
}

bool EditorWorkspace::ToggleSceneMeshEditMode(Panel& panel) {
    if (panel.scene.editMode) {
        ExitSceneMeshEditMode(panel);
        return false;
    }
    return EnterSceneMeshEditMode(panel);
}

void EditorWorkspace::NormalizeSceneMeshEditState(Panel& panel) {
    SceneUiState& state = panel.scene;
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
            // Walk the stored list skipping invalid triangles so indices stay
            // those of the rendered triangle list.
            size_t validIndex = 0;
            for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
                const uint32_t a = mesh.triangles[t * 3];
                const uint32_t b = mesh.triangles[t * 3 + 1];
                const uint32_t c = mesh.triangles[t * 3 + 2];
                if (a >= mesh.vertices.size() || b >= mesh.vertices.size() ||
                    c >= mesh.vertices.size() || a == b || b == c || a == c) {
                    continue;
                }
                if (vertices.count(a) > 0 && vertices.count(b) > 0 &&
                    vertices.count(c) > 0) {
                    converted.insert(static_cast<int>(validIndex));
                }
                ++validIndex;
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
            auto edgeIndex = [&](uint32_t a, uint32_t b) -> int {
                const uint32_t low = std::min(a, b);
                const uint32_t high = std::max(a, b);
                for (size_t i = 0; i < edges.size(); ++i) {
                    if (edges[i].a == low && edges[i].b == high) {
                        return static_cast<int>(i);
                    }
                }
                return -1;
            };
            size_t validIndex = 0;
            for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
                const uint32_t a = mesh.triangles[t * 3];
                const uint32_t b = mesh.triangles[t * 3 + 1];
                const uint32_t c = mesh.triangles[t * 3 + 2];
                if (a >= mesh.vertices.size() || b >= mesh.vertices.size() ||
                    c >= mesh.vertices.size() || a == b || b == c || a == c) {
                    continue;
                }
                const int e0 = edgeIndex(a, b);
                const int e1 = edgeIndex(b, c);
                const int e2 = edgeIndex(c, a);
                if (e0 >= 0 && e1 >= 0 && e2 >= 0 && old.count(e0) > 0 &&
                    old.count(e1) > 0 && old.count(e2) > 0) {
                    converted.insert(static_cast<int>(validIndex));
                }
                ++validIndex;
            }
        }
    } else {
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        std::set<uint32_t> vertices;
        std::set<std::pair<uint32_t, uint32_t>> edgePairs;
        size_t validIndex = 0;
        for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
            const uint32_t a = mesh.triangles[t * 3];
            const uint32_t b = mesh.triangles[t * 3 + 1];
            const uint32_t c = mesh.triangles[t * 3 + 2];
            if (a >= mesh.vertices.size() || b >= mesh.vertices.size() ||
                c >= mesh.vertices.size() || a == b || b == c || a == c) {
                continue;
            }
            if (old.count(static_cast<int>(validIndex)) > 0) {
                vertices.insert(a);
                vertices.insert(b);
                vertices.insert(c);
                for (const auto& pair : {std::make_pair(a, b), std::make_pair(b, c),
                                         std::make_pair(c, a)}) {
                    edgePairs.insert({std::min(pair.first, pair.second),
                                      std::max(pair.first, pair.second)});
                }
            }
            ++validIndex;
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
    if (!state.editMode) {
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
        size_t validIndex = 0;
        for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
            const uint32_t a = mesh.triangles[t * 3];
            const uint32_t b = mesh.triangles[t * 3 + 1];
            const uint32_t c = mesh.triangles[t * 3 + 2];
            if (a >= mesh.vertices.size() || b >= mesh.vertices.size() ||
                c >= mesh.vertices.size() || a == b || b == c || a == c) {
                continue;
            }
            if (state.editSelected.count(static_cast<int>(validIndex)) > 0) {
                vertices.insert(static_cast<int>(a));
                vertices.insert(static_cast<int>(b));
                vertices.insert(static_cast<int>(c));
            }
            ++validIndex;
        }
    }
    return std::vector<int>(vertices.begin(), vertices.end());
}

bool EditorWorkspace::SceneMeshEditElementSelected(const Panel& panel, SceneMeshSelectMode mode,
                                                   int index) const {
    const SceneUiState& state = panel.scene;
    return state.editMode && state.editSelectMode == mode && state.editSelected.count(index) > 0;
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

SceneMeshSelectMode EditorWorkspace::SceneMeshEditSelectionMode(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.editMode) {
        return SceneMeshSelectMode::Vertex;
    }
    return panel->scene.editSelectMode;
}

int EditorWorkspace::SceneMeshEditSelectedCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.editMode) {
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
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.editMode) {
        return -1;
    }
    return panel->scene.editHover;
}

Rect EditorWorkspace::SceneModeButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return {};
    }
    const Rect body = SceneBodyRect(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    return {body.x + S(10.0f), body.y + S(36.0f), S(92.0f), S(28.0f)};
}

Rect EditorWorkspace::SceneEditSelectModeRect(int panelId, SceneMeshSelectMode mode) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.editMode) {
        return {};
    }
    const Rect base = SceneModeButtonRect(panelId);
    if (base.w <= 0.0f) {
        return {};
    }
    const int index = static_cast<int>(mode);
    if (index < 0 || index > 2) {
        return {};
    }
    const float widths[3] = {S(68.0f), S(58.0f), S(58.0f)};
    float x = base.right() + S(8.0f);
    for (int i = 0; i < index; ++i) {
        x += widths[i] + S(4.0f);
    }
    return {x, base.y, widths[index], base.h};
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
    const Rect body = SceneBodyRect(panel);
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
    const int targetObjectId =
        panel->scene.editMode ? panel->scene.editObjectId : panel->scene.activeObject;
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
    size_t validIndex = 0;
    for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
        const uint32_t a = mesh.triangles[t * 3];
        const uint32_t b = mesh.triangles[t * 3 + 1];
        const uint32_t c = mesh.triangles[t * 3 + 2];
        if (a >= mesh.vertices.size() || b >= mesh.vertices.size() ||
            c >= mesh.vertices.size() || a == b || b == c || a == c) {
            continue;
        }
        if (static_cast<int>(validIndex) == index) {
            Vec2 pa;
            Vec2 pb;
            Vec2 pc;
            if (!ProjectSceneMeshVertex(*panel, mesh, world, static_cast<int>(a), pa) ||
                !ProjectSceneMeshVertex(*panel, mesh, world, static_cast<int>(b), pb) ||
                !ProjectSceneMeshVertex(*panel, mesh, world, static_cast<int>(c), pc)) {
                return false;
            }
            out = {(pa.x + pb.x + pc.x) / 3.0f, (pa.y + pb.y + pc.y) / 3.0f};
            return true;
        }
        ++validIndex;
    }
    return false;
}

int EditorWorkspace::PickSceneMeshEditElement(const Panel& panel, float x, float y,
                                              SceneMeshSelectMode mode) const {
    const SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return -1;
    }
    const SceneMesh& mesh = *object->mesh;
    const Mat4 world = state.doc.WorldMatrix(object->id);
    const Rect body = SceneBodyRect(panel);
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    const Vec2 mouse{x, y};

    if (mode == SceneMeshSelectMode::Vertex) {
        int best = -1;
        float bestDistanceSq = S(10.0f) * S(10.0f);
        float bestDepth = std::numeric_limits<float>::max();
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            Vec2 screen;
            float depth = 0.0f;
            if (!MeshProjectWorld(camera, MeshTransformPoint(world, mesh.vertices[i]), screen,
                                  &depth)) {
                continue;
            }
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
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        int best = -1;
        float bestDistance = S(7.5f);
        float bestDepth = std::numeric_limits<float>::max();
        for (size_t i = 0; i < edges.size(); ++i) {
            const Vec3 a = MeshTransformPoint(world, mesh.vertices[edges[i].a]);
            const Vec3 b = MeshTransformPoint(world, mesh.vertices[edges[i].b]);
            Vec2 pa;
            Vec2 pb;
            if (!MeshProjectSegment(camera, a, b, pa, pb)) {
                continue;
            }
            const float distance = DistanceToSegment(mouse, pa, pb);
            const float depth = MeshToCamera(camera, MeshScale(MeshAdd(a, b), 0.5f)).z;
            if (distance < bestDistance - 0.05f ||
                (std::fabs(distance - bestDistance) <= 0.05f && depth < bestDepth)) {
                bestDistance = distance;
                bestDepth = depth;
                best = static_cast<int>(i);
            }
        }
        return best;
    }
    int best = -1;
    float bestDepth = std::numeric_limits<float>::max();
    size_t validIndex = 0;
    const float determinantSign = MeshDet3(world) < 0.0f ? -1.0f : 1.0f;
    for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
        const uint32_t ia = mesh.triangles[t * 3];
        const uint32_t ib = mesh.triangles[t * 3 + 1];
        const uint32_t ic = mesh.triangles[t * 3 + 2];
        if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() ||
            ic >= mesh.vertices.size() || ia == ib || ib == ic || ia == ic) {
            continue;
        }
        const Vec3 wa = MeshTransformPoint(world, mesh.vertices[ia]);
        const Vec3 wb = MeshTransformPoint(world, mesh.vertices[ib]);
        const Vec3 wc = MeshTransformPoint(world, mesh.vertices[ic]);
        const Vec3 normal =
            MeshNormalize(MeshScale(MeshCross(MeshSub(wb, wa), MeshSub(wc, wa)), determinantSign));
        const Vec3 centroid = MeshScale(MeshAdd(MeshAdd(wa, wb), wc), 1.0f / 3.0f);
        const Vec3 view = MeshNormalize(MeshSub(camera.eye, centroid));
        if (MeshDot(normal, view) <= 0.0f) {
            ++validIndex;
            continue;
        }
        Vec2 pa;
        Vec2 pb;
        Vec2 pc;
        float da = 0.0f;
        float db = 0.0f;
        float dc = 0.0f;
        if (MeshProjectWorld(camera, wa, pa, &da) && MeshProjectWorld(camera, wb, pb, &db) &&
            MeshProjectWorld(camera, wc, pc, &dc) &&
            PointInTriangle2D(mouse, pa, pb, pc)) {
            const float depth = (da + db + dc) / 3.0f;
            if (depth < bestDepth) {
                bestDepth = depth;
                best = static_cast<int>(validIndex);
            }
        }
        ++validIndex;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Selection and keyboard input
// ---------------------------------------------------------------------------

void EditorWorkspace::ApplySceneMeshEditClick(Panel& panel, float x, float y, bool shift,
                                              bool ctrl) {
    SceneUiState& state = panel.scene;
    if (!state.editMode) {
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
}

void EditorWorkspace::ApplySceneMeshEditBox(Panel& panel, const Rect& box, bool shift,
                                            bool ctrl) {
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!state.editMode || !object || !object->mesh.has_value()) {
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const Mat4 world = state.doc.WorldMatrix(object->id);
    const Rect body = SceneBodyRect(panel);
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
        size_t validIndex = 0;
        for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
            const uint32_t a = mesh.triangles[t * 3];
            const uint32_t b = mesh.triangles[t * 3 + 1];
            const uint32_t c = mesh.triangles[t * 3 + 2];
            if (a >= mesh.vertices.size() || b >= mesh.vertices.size() ||
                c >= mesh.vertices.size() || a == b || b == c || a == c) {
                continue;
            }
            Vec2 pa;
            Vec2 pb;
            Vec2 pc;
            if (project(static_cast<int>(a), pa) && project(static_cast<int>(b), pb) &&
                project(static_cast<int>(c), pc) &&
                inside({(pa.x + pb.x + pc.x) / 3.0f, (pa.y + pb.y + pc.y) / 3.0f})) {
                hits.insert(static_cast<int>(validIndex));
            }
            ++validIndex;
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
}

bool EditorWorkspace::TryBeginSceneMeshEditDrag(Panel& panel, const UiInput& input) {
    if (!panel.scene.editMode || input.mouseReleased) {
        return false;
    }
    BeginSceneViewportSelection(panel, input);
    sceneMarquee_.meshEdit = true;
    return true;
}

bool EditorWorkspace::HandleSceneMeshEditInput(const UiInput& input) {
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
    const Rect body = SceneBodyRect(*panel);
    const bool overBody = body.w > 0.0f && body.h > 0.0f && body.contains(mouseX_, mouseY_);
    bool handled = false;

    if (input.mousePressed && overBody) {
        const Rect modeButton = SceneModeButtonRect(panel->id);
        if (modeButton.w > 0.0f && modeButton.contains(input.mouseX, input.mouseY)) {
            (void)ToggleSceneMeshEditMode(*panel);
            state.lastClickId = -1;
            state.lastClickTime = -10000.0;
            return true;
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
            state.editHover = -1;
            if (TryBeginSceneMeshEditDrag(*panel, input)) {
                return true;
            }
        }
    }

    for (int key : input.keys) {
        if (key == GLFW_KEY_TAB && !input.ctrl && !input.alt) {
            if (state.editMode) {
                ExitSceneMeshEditMode(*panel);
            } else {
                (void)EnterSceneMeshEditMode(*panel);
            }
            handled = true;
            break;
        }
        if (!state.editMode || (input.ctrl && key != GLFW_KEY_A)) {
            continue;
        }
        if (!input.ctrl && !input.alt) {
            if (key == GLFW_KEY_1 || key == GLFW_KEY_2 || key == GLFW_KEY_3) {
                SetSceneMeshEditSelectionMode(
                    *panel, key == GLFW_KEY_1 ? SceneMeshSelectMode::Vertex
                                              : (key == GLFW_KEY_2 ? SceneMeshSelectMode::Edge
                                                                   : SceneMeshSelectMode::Face));
                handled = true;
                break;
            }
            if (key == GLFW_KEY_G || key == GLFW_KEY_R || key == GLFW_KEY_S) {
                // TryStartSceneTransformModal already had the first chance.
                // With nothing selected these are a harmless no-op instead of
                // leaking into the outliner's type-ahead search.
                handled = true;
                break;
            }
        }
        if (key == GLFW_KEY_A) {
            state.editSelected.clear();
            state.editHover = -1;
            if (!input.alt) {
                const SceneObject* object = state.doc.FindObject(state.editObjectId);
                if (object && object->mesh.has_value()) {
                    const size_t count = EditElementCount(*object->mesh, state.editSelectMode);
                    for (size_t i = 0; i < count; ++i) {
                        state.editSelected.insert(static_cast<int>(i));
                    }
                }
            }
            handled = true;
            break;
        }
        if (key == GLFW_KEY_I && input.alt) {
            const SceneObject* object = state.doc.FindObject(state.editObjectId);
            if (object && object->mesh.has_value()) {
                const size_t count = EditElementCount(*object->mesh, state.editSelectMode);
                for (size_t i = 0; i < count; ++i) {
                    const int index = static_cast<int>(i);
                    if (state.editSelected.count(index) > 0) {
                        state.editSelected.erase(index);
                    } else {
                        state.editSelected.insert(index);
                    }
                }
            }
            state.editHover = -1;
            handled = true;
            break;
        }
    }
    if (handled) {
        ComputeLayout();
        UpdateCursor();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Shaded software mesh renderer
// ---------------------------------------------------------------------------

void EditorWorkspace::DrawSceneMeshObjects(DrawList& drawList, const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    const SceneDocument& doc = state.doc;
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    struct FaceDraw {
        Vec2 points[3];
        float depth = 0.0f;
        Color color{};
    };
    struct OutlineDraw {
        Vec3 a{};
        Vec3 b{};
        Color color{};
    };
    std::vector<FaceDraw> faces;
    std::vector<OutlineDraw> outlines;
    for (const SceneObject& object : doc.Objects()) {
        if (!object.mesh.has_value() || object.mesh->triangles.size() < 3) {
            continue;
        }
        const bool editing = state.editMode && state.editObjectId == object.id;
        const bool rendered = object.meshRenderer.has_value() && object.meshRenderer->enabled;
        if (!editing && !rendered) {
            continue;
        }
        const SceneMeshRenderer defaultRenderer = MakeDefaultSceneMeshRenderer();
        const SceneMeshRenderer& renderer =
            object.meshRenderer.has_value() ? *object.meshRenderer : defaultRenderer;
        const SceneMesh& mesh = *object.mesh;
        const Mat4 world = doc.WorldMatrix(object.id);
        const float determinantSign = MeshDet3(world) < 0.0f ? -1.0f : 1.0f;
        const bool selected = state.selected.count(object.id) > 0 || state.activeObject == object.id;
        const bool hovered = hoverSceneObjectId_ == object.id && !editing;
        Vec3 base = renderer.materialColor;
        if (editing) {
            // Edit Mode keeps the object's material hue but pulls very dark
            // materials toward Blender's neutral grey so the wire overlay and
            // orange selection remain readable.
            base = {base.x * 0.72f + 0.16f, base.y * 0.72f + 0.16f, base.z * 0.72f + 0.16f};
        } else if (selected) {
            base = {base.x * 0.90f + 0.055f, base.y * 0.90f + 0.055f, base.z * 0.90f + 0.055f};
        } else if (hovered) {
            base = {base.x * 0.97f + 0.035f, base.y * 0.97f + 0.035f, base.z * 0.97f + 0.035f};
        }
        std::vector<std::array<uint32_t, 3>> frontTriangles;
        for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
            const uint32_t ia = mesh.triangles[t * 3];
            const uint32_t ib = mesh.triangles[t * 3 + 1];
            const uint32_t ic = mesh.triangles[t * 3 + 2];
            if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() ||
                ic >= mesh.vertices.size() || ia == ib || ib == ic || ia == ic) {
                continue;
            }
            const Vec3 wa = MeshTransformPoint(world, mesh.vertices[ia]);
            const Vec3 wb = MeshTransformPoint(world, mesh.vertices[ib]);
            const Vec3 wc = MeshTransformPoint(world, mesh.vertices[ic]);
            const Vec3 rawNormal = MeshCross(MeshSub(wb, wa), MeshSub(wc, wa));
            if (MeshDot(rawNormal, rawNormal) < 1.0e-16f) {
                continue;
            }
            const Vec3 normal = MeshNormalize(MeshScale(rawNormal, determinantSign));
            const Vec3 centroid = MeshScale(MeshAdd(MeshAdd(wa, wb), wc), 1.0f / 3.0f);
            const Vec3 view = camera.perspective
                                  ? MeshNormalize(MeshSub(camera.eye, centroid))
                                  : MeshScale(camera.forward, -1.0f);
            if (MeshDot(normal, view) <= 0.0001f) {
                continue;
            }
            Vec2 pa;
            Vec2 pb;
            Vec2 pc;
            float da = 0.0f;
            float db = 0.0f;
            float dc = 0.0f;
            if (!MeshProjectWorld(camera, wa, pa, &da) || !MeshProjectWorld(camera, wb, pb, &db) ||
                !MeshProjectWorld(camera, wc, pc, &dc)) {
                continue;
            }
            FaceDraw draw;
            draw.points[0] = pa;
            draw.points[1] = pb;
            draw.points[2] = pc;
            draw.depth = (da + db + dc) / 3.0f;
            draw.color = MeshShade(normal, view, base, renderer);
            if (!editing && selected) {
                draw.color = Mix(draw.color, Color{0x6F, 0xAE, 0xFF, 255}, 0.055f);
            }
            faces.push_back(draw);
            frontTriangles.push_back({ia, ib, ic});
        }
        if (!editing && selected && !frontTriangles.empty()) {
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
    std::stable_sort(faces.begin(), faces.end(),
                     [](const FaceDraw& a, const FaceDraw& b) { return a.depth > b.depth; });
    for (const FaceDraw& face : faces) {
        drawList.AddPolygonFan(face.points, 3, face.color);
    }
    for (const OutlineDraw& outline : outlines) {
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
    if (!state.editMode) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const SceneMesh& mesh = *object->mesh;
    const Mat4 world = state.doc.WorldMatrix(object->id);
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    const size_t vertexCount = mesh.vertices.size();
    std::vector<Vec2> screen(vertexCount);
    std::vector<bool> visible(vertexCount, false);
    std::vector<bool> selectedVertices(vertexCount, false);
    for (size_t i = 0; i < vertexCount; ++i) {
        const Vec3 position = MeshTransformPoint(world, mesh.vertices[i]);
        visible[i] = MeshProjectWorld(camera, position, screen[i]);
    }
    const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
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
    auto selectFace = [&](uint32_t a, uint32_t b, uint32_t c) {
        selectedVertices[a] = true;
        selectedVertices[b] = true;
        selectedVertices[c] = true;
        for (int edge : {edgeIndex(a, b), edgeIndex(b, c), edgeIndex(c, a)}) {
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
    }
    const float determinantSign = MeshDet3(world) < 0.0f ? -1.0f : 1.0f;
    // Translucent orange fills on selected / hovered faces sit directly over
    // the shaded mesh, before the wire and vertex overlay.
    size_t validIndex = 0;
    for (size_t t = 0; t * 3 + 2 < mesh.triangles.size(); ++t) {
        const uint32_t a = mesh.triangles[t * 3];
        const uint32_t b = mesh.triangles[t * 3 + 1];
        const uint32_t c = mesh.triangles[t * 3 + 2];
        if (a >= vertexCount || b >= vertexCount || c >= vertexCount || a == b || b == c ||
            a == c) {
            continue;
        }
        const bool selected = state.editSelectMode == SceneMeshSelectMode::Face &&
                              state.editSelected.count(static_cast<int>(validIndex)) > 0;
        const bool hovered = state.editSelectMode == SceneMeshSelectMode::Face &&
                             state.editHover == static_cast<int>(validIndex) && !selected;
        if (selected && state.editSelectMode == SceneMeshSelectMode::Face) {
            selectFace(a, b, c);
        }
        if ((selected || hovered) && visible[a] && visible[b] && visible[c]) {
            const Vec3 wa = MeshTransformPoint(world, mesh.vertices[a]);
            const Vec3 wb = MeshTransformPoint(world, mesh.vertices[b]);
            const Vec3 wc = MeshTransformPoint(world, mesh.vertices[c]);
            const Vec3 normal = MeshNormalize(
                MeshScale(MeshCross(MeshSub(wb, wa), MeshSub(wc, wa)), determinantSign));
            const Vec3 centroid = MeshScale(MeshAdd(MeshAdd(wa, wb), wc), 1.0f / 3.0f);
            const Vec3 view = camera.perspective
                                  ? MeshNormalize(MeshSub(camera.eye, centroid))
                                  : MeshScale(camera.forward, -1.0f);
            const bool front = MeshDot(normal, view) > 0.0f;
            const Vec2 points[3] = {screen[a], screen[b], screen[c]};
            Color fill = selected ? kMeshSelectOrange : kMeshHoverOrange;
            fill.a = selected ? static_cast<uint8_t>(front ? 92 : 26)
                              : static_cast<uint8_t>(front ? 56 : 16);
            drawList.AddPolygonFan(points, 3, fill);
        }
        ++validIndex;
    }

    // Wire edges: dark for untouched topology, orange for selected edges.
    // Draw unselected edges first so selected strands stay on top.
    const float wireThickness = std::max(1.2f, S(1.55f));
    const float selectedThickness = std::max(2.0f, S(2.7f));
    for (size_t i = 0; i < edges.size(); ++i) {
        if (selectedEdges[i] || !visible[edges[i].a] || !visible[edges[i].b]) {
            continue;
        }
        const bool hovered = state.editSelectMode == SceneMeshSelectMode::Edge &&
                             state.editHover == static_cast<int>(i);
        if (hovered) {
            drawList.AddLine(screen[edges[i].a], screen[edges[i].b], S(5.5f),
                             WithAlpha(kMeshHoverOrange, 46));
        }
        drawList.AddLine(screen[edges[i].a], screen[edges[i].b], wireThickness,
                         hovered ? kMeshHoverOrange : kMeshWireColor);
    }
    for (size_t i = 0; i < edges.size(); ++i) {
        if (!selectedEdges[i] || !visible[edges[i].a] || !visible[edges[i].b]) {
            continue;
        }
        const bool hovered = state.editSelectMode == SceneMeshSelectMode::Edge &&
                             state.editHover == static_cast<int>(i);
        drawList.AddLine(screen[edges[i].a], screen[edges[i].b], S(6.0f),
                         WithAlpha(kMeshSelectOrange, 44));
        drawList.AddLine(screen[edges[i].a], screen[edges[i].b], selectedThickness,
                         hovered ? kMeshHoverOrange : kMeshSelectOrange);
    }

    // Vertices: charcoal dots with a light rim when idle, orange when
    // selected, bright orange-white when hovered.
    for (size_t i = 0; i < vertexCount; ++i) {
        if (!visible[i]) {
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
    const Rect modeButton = SceneModeButtonRect(panel.id);
    if (modeButton.w <= 1.0f || modeButton.h <= 1.0f) {
        return;
    }
    const bool edit = state.editMode;
    const bool interactive = !actionMenu_.open && modal_.kind == ModalKind::None &&
                             propertyPopup_.kind == PropertyPopupKind::None;
    const bool modeHovered =
        interactive && modeButton.contains(mouseX_, mouseY_);
    const int buttonPx = Px(12.0f);
    const float radius = S(6.0f);
    drawList.AddRoundedRect(
        modeButton, radius,
        edit ? (modeHovered ? Color{0xFF, 0xA9, 0x42, 255} : Color{0xE8, 0x80, 0x1C, 248})
             : (modeHovered ? Color{0x2C, 0x2E, 0x34, 245} : kMeshBarFill));
    drawList.AddRoundedRectOutline(
        modeButton, radius, std::max(1.0f, S(1.0f)),
        edit ? WithAlpha(Color{0xFF, 0xC0, 0x7A, 255}, 210)
             : (modeHovered ? Color{0x8B, 0x90, 0x9C, 235} : kMeshBarBorder));
    const std::string modeLabel = edit ? "编辑模式" : "物体模式";
    const float modeWidth = fonts_.Measure(modeLabel, kMeshFaceBold, buttonPx);
    drawList.AddText(fonts_, modeButton.center().x - modeWidth * 0.5f,
                     BaselineInRect(modeButton, kMeshFaceBold, buttonPx), modeLabel,
                     kMeshFaceBold, buttonPx, Color{255, 255, 255, 255});

    if (edit) {
        static const char* const kLabels[3] = {"顶点 1", "边 2", "面 3"};
        const int tabPx = Px(12.0f);
        for (int i = 0; i < 3; ++i) {
            const Rect tab =
                SceneEditSelectModeRect(panel.id, static_cast<SceneMeshSelectMode>(i));
            if (tab.w <= 1.0f) {
                continue;
            }
            const bool active = static_cast<int>(state.editSelectMode) == i;
            const bool hovered = interactive && tab.contains(mouseX_, mouseY_);
            drawList.AddRoundedRect(
                tab, S(6.0f),
                active ? Color{0xD9, 0x75, 0x19, 250}
                       : (hovered ? Color{0x3B, 0x3E, 0x46, 245} : kMeshBarFill));
            drawList.AddRoundedRectOutline(
                tab, S(6.0f), std::max(1.0f, S(1.0f)),
                active ? WithAlpha(kMeshHoverOrange, 200)
                       : (hovered ? Color{0x7B, 0x80, 0x8B, 230} : kMeshBarBorder));
            const float labelWidth = fonts_.Measure(kLabels[i], kMeshFaceBold, tabPx);
            drawList.AddText(fonts_, tab.center().x - labelWidth * 0.5f,
                             BaselineInRect(tab, kMeshFaceBold, tabPx), kLabels[i],
                             kMeshFaceBold, tabPx,
                             active ? Color{255, 255, 255, 255}
                                    : Color{0xE2, 0xE5, 0xEB, 240});
        }
    } else {
        const SceneObject* active = state.doc.FindObject(state.activeObject);
        const bool canEdit = active && active->mesh.has_value();
        const std::string hint =
            canEdit ? "Tab 进入编辑模式" : "选择网格物体后按 Tab 编辑";
        const int hintPx = Px(11.5f);
        const float hintWidth = fonts_.Measure(hint, kMeshFaceRegular, hintPx);
        const Rect hintRect{modeButton.right() + S(8.0f), modeButton.y + S(1.0f),
                            hintWidth + S(20.0f), modeButton.h - S(2.0f)};
        if (hintRect.right() < panel.rect.right() - S(4.0f)) {
            drawList.AddRoundedRect(hintRect, S(6.0f), Color{0x20, 0x21, 0x25, 188});
            drawList.AddText(fonts_, hintRect.x + S(10.0f),
                             BaselineInRect(hintRect, kMeshFaceRegular, hintPx), hint,
                             kMeshFaceRegular, hintPx,
                             canEdit ? Color{0xF2, 0xF4, 0xF8, 235}
                                     : Color{0xC8, 0xCD, 0xD6, 180});
        }
    }
}

void EditorWorkspace::DrawSceneMeshHud(DrawList& drawList, const Panel& panel) {
    const SceneUiState& state = panel.scene;
    if (!state.editMode || transformModal_.active) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    const size_t total = EditElementCount(*object->mesh, state.editSelectMode);
    const size_t selected = state.editSelected.size();
    std::string status = std::string("已选") + SelectModeName(state.editSelectMode) + " " +
                         std::to_string(selected) + " / " + std::to_string(total);
    status += "   Shift 加选 · 拖拽框选 · A 全选 · Alt+A 取消 · G/R/S 变换 · Tab 退出编辑";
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
