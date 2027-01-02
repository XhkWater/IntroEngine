// Scene viewport state, projection/hit testing, selection, and viewport input.
namespace {
bool SameBoneJoint(const SceneBoneJointSelection& a, const SceneBoneJointSelection& b) {
    return a.objectId == b.objectId && a.boneIndex == b.boneIndex && a.tail == b.tail;
}

bool ContainsBoneJoint(const std::vector<SceneBoneJointSelection>& joints,
                       const SceneBoneJointSelection& joint) {
    for (const SceneBoneJointSelection& item : joints) {
        if (SameBoneJoint(item, joint)) {
            return true;
        }
    }
    return false;
}
} // namespace

const std::filesystem::path& EditorWorkspace::ScenePath(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    static const std::filesystem::path kEmpty;
    return panel && panel->type == PanelType::SceneEditor ? panel->scenePath : kEmpty;
}

float EditorWorkspace::SceneViewYaw(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.yaw : 0.0f;
}

float EditorWorkspace::SceneViewPitch(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.pitch : 0.0f;
}

float EditorWorkspace::SceneViewDistance(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.distance : 0.0f;
}

bool EditorWorkspace::SceneViewPerspective(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.perspective : false;
}

float EditorWorkspace::SceneViewRatio(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0.0f;
    }
    return ClampSceneViewRatio(*panel, panel->sceneViewRatio);
}

Vec3 EditorWorkspace::SceneViewTarget(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? panel->view.target : Vec3{};
}

bool EditorWorkspace::SceneViewAnimating(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->view.animating;
}

bool EditorWorkspace::SceneCameraPreviewActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor &&
           panel->view.cameraPreview.active;
}

bool EditorWorkspace::SceneDebugHudEnabled(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->view.debugHud;
}

bool EditorWorkspace::SetSceneDebugHudEnabled(int panelId, bool enabled) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    panel->view.debugHud = enabled;
    return true;
}

int EditorWorkspace::SceneCameraPreviewObject(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor ||
        !panel->view.cameraPreview.active) {
        return -1;
    }
    return panel->view.cameraPreview.objectId;
}

void EditorWorkspace::SetSceneViewForPreview(int panelId, float yaw, float pitch, float distance,
                                             const Vec3& target, bool perspective) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    SceneViewState& view = panel->view;
    view.animating = false;
    view.yaw = yaw;
    view.pitch = std::clamp(pitch, -kPi * 0.5f, kPi * 0.5f);
    view.distance = std::max(0.01f, distance);
    view.target = target;
    view.perspective = perspective;
}

void EditorWorkspace::AnimateSceneViewTo(Panel& panel, float targetYaw, float targetPitch) {
    SceneViewState& view = panel.view;
    float delta = targetYaw - view.yaw;
    while (delta > kPi) {
        delta -= 2.0f * kPi;
    }
    while (delta < -kPi) {
        delta += 2.0f * kPi;
    }
    view.animating = true;
    view.animFromYaw = view.yaw;
    view.animFromPitch = view.pitch;
    view.animToYaw = view.yaw + delta;
    view.animToPitch = std::clamp(targetPitch, -kPi * 0.5f, kPi * 0.5f);
    view.animFinalYaw = targetYaw;
    view.animElapsed = 0.0f;
    view.animLastTime = time_;
}

void EditorWorkspace::ResetSceneView(Panel& panel) {
    if (panel.type != PanelType::SceneEditor) {
        return;
    }
    SceneViewState& view = panel.view;
    view.animating = false;
    view.yaw = 0.78539816f;
    view.pitch = 0.52359878f;
    view.target = {};
    view.distance = 14.0f;
}

void EditorWorkspace::AdvanceSceneViewAnimations(double time) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->view.animating) {
            continue;
        }
        SceneViewState& view = panel->view;
        const float dt = static_cast<float>(std::max(0.0, time - view.animLastTime));
        view.animLastTime = time;
        view.animElapsed += dt;
        const float progress =
            view.animDuration > 0.0f
                ? std::clamp(view.animElapsed / view.animDuration, 0.0f, 1.0f)
                : 1.0f;
        const float eased = progress * progress * (3.0f - 2.0f * progress);
        if (progress >= 1.0f) {
            view.yaw = view.animFinalYaw;
            view.pitch = view.animToPitch;
            view.animating = false;
        } else {
            view.yaw = view.animFromYaw + (view.animToYaw - view.animFromYaw) * eased;
            view.pitch = view.animFromPitch + (view.animToPitch - view.animFromPitch) * eased;
        }
    }
}

Rect EditorWorkspace::SceneFullBodyRect(const Panel& panel) const {
    const float top = panel.headerRect.bottom();
    const float dockHeight = SceneActionDockHeight(panel);
    return {panel.rect.x, top, panel.rect.w,
            std::max(0.0f, panel.rect.bottom() - top - dockHeight)};
}

float EditorWorkspace::ClampSceneViewRatio(const Panel& panel, float ratio) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f) {
        return 0.5f;
    }
    // Keep both the 3D view and the properties panel usable in narrow panels.
    const float minView = std::min(S(160.0f), full.w * 0.4f);
    const float minProperties = std::min(S(160.0f), full.w * 0.4f);
    const float lo = minView / full.w;
    const float hi = 1.0f - minProperties / full.w;
    if (lo >= hi) {
        return 0.5f;
    }
    return std::clamp(ratio, lo, hi);
}

Rect EditorWorkspace::SceneBodyRect(const Panel& panel) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return full;
    }
    const float ratio = ClampSceneViewRatio(panel, panel.sceneViewRatio);
    return {full.x, full.y, full.w * ratio, full.h};
}

Rect EditorWorkspace::ScenePropertyRect(const Panel& panel) const {
    return ScenePropertiesRect(panel);
}

Rect EditorWorkspace::SceneSplitterRect(const Panel& panel) const {
    const Rect full = SceneFullBodyRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return {};
    }
    const float dividerX =
        full.x + full.w * ClampSceneViewRatio(panel, panel.sceneViewRatio);
    const float width = S(8.0f);
    return {dividerX - width * 0.5f, full.y, width, full.h};
}

int EditorWorkspace::SceneSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor) {
            continue;
        }
        const Rect hit = SceneSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        activeSceneSplitter_ = SceneSplitterState{};
        return;
    }
    const Rect full = SceneFullBodyRect(*panel);
    if (full.w <= 0.0f) {
        return;
    }
    const float dividerX = input.mouseX - activeSceneSplitter_.grabOffset;
    const float raw = (dividerX - full.x) / full.w;
    panel->sceneViewRatio = ClampSceneViewRatio(*panel, raw);
}

bool EditorWorkspace::SceneGizmoHit(const Panel& panel, float x, float y, Vec3& dir) const {
    if (panel.view.cameraPreview.active) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    const float radius = std::min(S(34.0f), std::min(body.w, body.h) * 0.12f);
    if (radius <= S(12.0f)) {
        return false;
    }
    const Vec2 center{body.right() - S(12.0f) - radius, body.y + S(12.0f) + radius};
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    struct GizmoAxis {
        Vec3 dir;
        bool positive;
    };
    const GizmoAxis axes[6] = {
        {{1.0f, 0.0f, 0.0f}, true},  {{-1.0f, 0.0f, 0.0f}, false},
        {{0.0f, 1.0f, 0.0f}, true},  {{0.0f, -1.0f, 0.0f}, false},
        {{0.0f, 0.0f, 1.0f}, true},  {{0.0f, 0.0f, -1.0f}, false},
    };
    const float cp = std::cos(panel.view.pitch);
    const Vec3 viewDir{cp * std::sin(panel.view.yaw), -cp * std::cos(panel.view.yaw),
                       std::sin(panel.view.pitch)};
    float bestDistance = 1.0e9f;
    float bestDepth = -1.0e9f;
    bool found = false;
    for (const GizmoAxis& axis : axes) {
        const Vec2 pos{center.x + Dot(axis.dir, camera.right) * radius,
                       center.y - Dot(axis.dir, camera.up) * radius};
        const float hitRadius = S(11.0f);
        const float dx = x - pos.x;
        const float dy = y - pos.y;
        const float distance = dx * dx + dy * dy;
        if (distance > hitRadius * hitRadius) {
            continue;
        }
        // When the two ends of an axis overlap (viewing straight down that
        // axis), the handle facing the camera wins instead of the positive one.
        const float depth = Dot(axis.dir, viewDir);
        if (distance < bestDistance - 0.01f ||
            (distance <= bestDistance + 0.01f && depth > bestDepth)) {
            bestDistance = distance;
            bestDepth = depth;
            dir = axis.dir;
            found = true;
        }
    }
    return found;
}

// ---------------------------------------------------------------------------
// 3D viewport object picking and marquee selection.
// ---------------------------------------------------------------------------

bool EditorWorkspace::SceneMarqueeActive() const {
    return sceneMarquee_.pressed && sceneMarquee_.dragging;
}

Rect EditorWorkspace::SceneMarqueeRect() const {
    if (!sceneMarquee_.pressed || !sceneMarquee_.dragging) {
        return {};
    }
    const Panel* panel = FindPanel(sceneMarquee_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const Rect body = SceneBodyRect(*panel);
    const float left = std::clamp(std::min(sceneMarquee_.startX, sceneMarquee_.currentX),
                                  body.x, body.right());
    const float right = std::clamp(std::max(sceneMarquee_.startX, sceneMarquee_.currentX),
                                   body.x, body.right());
    const float top = std::clamp(std::min(sceneMarquee_.startY, sceneMarquee_.currentY),
                                 body.y, body.bottom());
    const float bottom = std::clamp(std::max(sceneMarquee_.startY, sceneMarquee_.currentY),
                                    body.y, body.bottom());
    return {left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}

bool EditorWorkspace::SceneObjectScreenPosition(const Panel& panel, int objectId, Vec2& out,
                                                float& depth) const {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    const SceneDocument& doc = panel.scene.doc;
    if (!doc.IsObject(objectId)) {
        return false;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return false;
    }
    const Mat4 world = doc.WorldMatrix(objectId);
    const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const Vec3 cameraPoint = ToCameraSpace(camera, position);
    if (camera.perspective && cameraPoint.z < 0.05f) {
        return false;
    }
    out = ProjectCameraPoint(camera, cameraPoint);
    depth = cameraPoint.z;
    return true;
}

float EditorWorkspace::SceneObjectIconSize(const Panel& panel,
                                           const SceneObject& object) const {
    const SceneUiState& state = panel.scene;
    const bool selected =
        state.selected.count(object.id) > 0 || state.activeObject == object.id;
    const bool hovered = hoverSceneObjectId_ == object.id;
    if (object.light.has_value() || object.camera.has_value()) {
        return selected ? S(26.0f) : (hovered ? S(23.0f) : S(21.0f));
    }
    // Empties get a compact Blender-like plain-axes marker so they can be
    // seen and clicked directly in the viewport.
    return selected ? S(24.0f) : (hovered ? S(22.0f) : S(19.0f));
}

Rect EditorWorkspace::SceneObjectViewportRect(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        return {};
    }
    Vec2 center{};
    float depth = 0.0f;
    if (!SceneObjectScreenPosition(*panel, objectId, center, depth)) {
        return {};
    }
    const float size = SceneObjectIconSize(*panel, *object);
    return {center.x - size * 0.5f, center.y - size * 0.5f, size, size};
}

int EditorWorkspace::PickSceneObject(const Panel& panel, float x, float y,
                                     Vec3* hitPoint) const {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return -1;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f || !body.contains(x, y)) {
        return -1;
    }
    const SceneDocument& doc = panel.scene.doc;
    // UI panels and widgets paint above the shaded scene, so pick them first
    // using the same geometry and layer ordering as the renderer.
    const int uiHit = sceneUiWidgets_.HitTest(doc, x, y);
    if (uiHit >= 0) {
        if (hitPoint != nullptr) {
            const Mat4 world = doc.WorldMatrix(uiHit);
            *hitPoint = {world.m[0][3], world.m[1][3], world.m[2][3]};
        }
        return uiHit;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    // Markers (lights, empties and unrendered meshes) are drawn after all
    // shaded geometry and therefore sit on top of it, without a depth test.
    // Keep marker and mesh hits separate so a visible marker always wins over
    // a face behind it; within each group pick by on-screen distance / depth.
    int bestMarkerId = -1;
    float bestMarkerDistanceSq = 1.0e30f;
    float bestMarkerDepth = 1.0e30f;
    Vec3 bestMarkerWorld{};
    auto betterMarker = [&](float distanceSq, float depth, int id, const Vec3& world) {
        if (distanceSq < bestMarkerDistanceSq - 0.01f ||
            (std::fabs(distanceSq - bestMarkerDistanceSq) <= 0.01f &&
             depth < bestMarkerDepth - 0.0001f)) {
            bestMarkerDistanceSq = distanceSq;
            bestMarkerDepth = depth;
            bestMarkerId = id;
            bestMarkerWorld = world;
        }
    };
    int bestMeshId = -1;
    float bestMeshDepth = 1.0e30f;
    Vec3 bestMeshWorld{};
    // Reconstructs the world-space point that projected onto (x, y) at the
    // given camera-forward depth, for both perspective and orthographic views.
    const auto worldAtScreen = [&](float depth) {
        Vec3 cameraPoint{};
        if (camera.perspective) {
            cameraPoint.x = (x - camera.center.x) / camera.focal * depth;
            cameraPoint.y = -(y - camera.center.y) / camera.focal * depth;
        } else {
            cameraPoint.x = (x - camera.center.x) / camera.orthoScale;
            cameraPoint.y = -(y - camera.center.y) / camera.orthoScale;
        }
        cameraPoint.z = depth;
        return camera.eye + camera.right * cameraPoint.x + camera.up * cameraPoint.y +
               camera.forward * cameraPoint.z;
    };
    auto insideTriangle = [](float px, float py, const Vec2& a, const Vec2& b, const Vec2& c) {
        auto edge = [&](const Vec2& u, const Vec2& v) {
            return (px - u.x) * (v.y - u.y) - (py - u.y) * (v.x - u.x);
        };
        const float e0 = edge(a, b);
        const float e1 = edge(b, c);
        const float e2 = edge(c, a);
        const bool negative = e0 < -1.0e-4f || e1 < -1.0e-4f || e2 < -1.0e-4f;
        const bool positive = e0 > 1.0e-4f || e1 > 1.0e-4f || e2 > 1.0e-4f;
        return !(negative && positive);
    };
    auto hitDepth = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c, float za,
                       float zb, float zc, bool perspective) {
        const auto edge = [](const Vec2& u, const Vec2& v, const Vec2& q) {
            return (v.x - u.x) * (q.y - u.y) - (v.y - u.y) * (q.x - u.x);
        };
        const float area = edge(a, b, c);
        if (std::fabs(area) < 1.0e-8f) {
            return std::numeric_limits<float>::max();
        }
        const float w0 = std::max(0.0f, edge(b, c, p) / area);
        const float w1 = std::max(0.0f, edge(c, a, p) / area);
        const float w2 = std::max(0.0f, edge(a, b, p) / area);
        if (!perspective) {
            return w0 * za + w1 * zb + w2 * zc;
        }
        const float inverse = w0 / za + w1 / zb + w2 / zc;
        return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
    };
    int bestWireId = -1;
    float bestWireDepth = 1.0e30f;
    float bestWireDistanceSq = 1.0e30f;
    for (const SceneObject& object : doc.Objects()) {
        if (!doc.IsObjectEffectivelyVisible(object.id)) {
            continue;
        }
        if (object.mesh.has_value() && object.mesh->polygons.empty() &&
            !object.mesh->wireEdges.empty()) {
            // Wire-only meshes (圆环) are picked against their projected
            // wire edges, with a small screen-space tolerance, instead of the
            // pivot marker used for empty / unrendered objects.
            SceneMesh posedMesh;
            if (!object.bones.empty()) {
                posedMesh = *object.mesh;
                posedMesh.vertices = SceneDeformedMeshVertices(doc, object);
            }
            const SceneMesh& mesh = object.bones.empty() ? *object.mesh : posedMesh;
            const Mat4 world = doc.WorldMatrix(object.id);
            auto transformPoint = [&](const Vec3& p) {
                return Vec3{world.m[0][0] * p.x + world.m[0][1] * p.y + world.m[0][2] * p.z + world.m[0][3],
                            world.m[1][0] * p.x + world.m[1][1] * p.y + world.m[1][2] * p.z + world.m[1][3],
                            world.m[2][0] * p.x + world.m[2][1] * p.y + world.m[2][2] * p.z + world.m[2][3]};
            };
            const float hitRadius = S(7.0f);
            for (const SceneMeshEdge& edge : mesh.wireEdges) {
                if (edge.a == edge.b || edge.a >= mesh.vertices.size() ||
                    edge.b >= mesh.vertices.size()) {
                    continue;
                }
                Vec2 a{};
                Vec2 b{};
                float depthA = 0.0f;
                float depthB = 0.0f;
                if (!ProjectSceneSegmentWithDepth(camera, transformPoint(mesh.vertices[edge.a]),
                                                  transformPoint(mesh.vertices[edge.b]), a, b,
                                                  depthA, depthB, 0.05f)) {
                    continue;
                }
                const float dx = b.x - a.x;
                const float dy = b.y - a.y;
                const float lengthSq = dx * dx + dy * dy;
                const float t = lengthSq > 1.0e-8f
                                    ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / lengthSq,
                                                 0.0f, 1.0f)
                                    : 0.0f;
                const float nearestX = a.x + dx * t;
                const float nearestY = a.y + dy * t;
                const float distanceSq =
                    (x - nearestX) * (x - nearestX) + (y - nearestY) * (y - nearestY);
                if (distanceSq > hitRadius * hitRadius) {
                    continue;
                }
                const float depth =
                    camera.perspective
                        ? 1.0f / std::max(1.0e-6f, (1.0f - t) / depthA + t / depthB)
                        : depthA + (depthB - depthA) * t;
                if (bestWireId < 0 || depth < bestWireDepth - 0.0001f ||
                    (std::fabs(depth - bestWireDepth) <= 0.0001f &&
                     distanceSq < bestWireDistanceSq - 0.01f)) {
                    bestWireId = object.id;
                    bestWireDepth = depth;
                    bestWireDistanceSq = distanceSq;
                }
            }
            continue;
        }
        // Shaded meshes are picked against their actual projected triangles,
        // not just a marker at the pivot.
        if (object.mesh.has_value() && SceneObjectHasEnabledMeshRenderer(object) &&
            SceneMeshValidTriangleCount(*object.mesh) > 0) {
            SceneMesh posedMesh;
            if (!object.bones.empty()) {
                posedMesh = *object.mesh;
                posedMesh.vertices = SceneDeformedMeshVertices(doc, object);
            }
            const SceneMesh& mesh = object.bones.empty() ? *object.mesh : posedMesh;
            const Mat4 world = doc.WorldMatrix(object.id);
            const auto determinant = [&]() {
                return world.m[0][0] * (world.m[1][1] * world.m[2][2] -
                                        world.m[1][2] * world.m[2][1]) -
                       world.m[0][1] * (world.m[1][0] * world.m[2][2] -
                                        world.m[1][2] * world.m[2][0]) +
                       world.m[0][2] * (world.m[1][0] * world.m[2][1] -
                                        world.m[1][1] * world.m[2][0]);
            };
            const float determinantSign = determinant() < 0.0f ? -1.0f : 1.0f;
            // Polygons are triangulated only for this hit test; a concave face
            // still counts only where its own surface is.
            const std::vector<uint32_t> triangles = SceneMeshTriangles(mesh);
            for (size_t t = 0; t * 3 + 2 < triangles.size(); ++t) {
                const uint32_t ia = triangles[t * 3];
                const uint32_t ib = triangles[t * 3 + 1];
                const uint32_t ic = triangles[t * 3 + 2];
                if (ia >= mesh.vertices.size() || ib >= mesh.vertices.size() ||
                    ic >= mesh.vertices.size() || ia == ib || ib == ic || ia == ic) {
                    continue;
                }
                const Mat4& m = world;
                auto transformPoint = [&](const Vec3& p) {
                    return Vec3{m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
                                m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
                                m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3]};
                };
                const Vec3 wa = transformPoint(mesh.vertices[ia]);
                const Vec3 wb = transformPoint(mesh.vertices[ib]);
                const Vec3 wc = transformPoint(mesh.vertices[ic]);
                Vec3 normal = Cross(wb - wa, wc - wa);
                const float normalLength = std::sqrt(Dot(normal, normal));
                if (normalLength < 1.0e-8f) {
                    continue;
                }
                normal = normal * (determinantSign / normalLength);
                const Vec3 centroid = (wa + wb + wc) * (1.0f / 3.0f);
                Vec3 toEye = camera.eye - centroid;
                const float eyeLength = std::sqrt(Dot(toEye, toEye));
                if (eyeLength < 1.0e-8f || Dot(normal, toEye) <= 0.0f) {
                    continue;
                }
                // Clip against the near plane before hit-testing: the visible
                // part of a wall that extends behind the camera is still part
                // of the object under the pointer.
                SceneClippedVertex clipped[4];
                const int count = SceneClipTriangleNear(camera, wa, wb, wc, clipped);
                for (int k = 1; k + 1 < count; ++k) {
                    const SceneClippedVertex& ca = clipped[0];
                    const SceneClippedVertex& cb = clipped[k];
                    const SceneClippedVertex& cc = clipped[k + 1];
                    const Vec2 pa = ProjectCameraPoint(camera, ca.camera);
                    const Vec2 pb = ProjectCameraPoint(camera, cb.camera);
                    const Vec2 pc = ProjectCameraPoint(camera, cc.camera);
                    if (!insideTriangle(x, y, pa, pb, pc)) {
                        continue;
                    }
                    const float depth = hitDepth({x, y}, pa, pb, pc, ca.camera.z, cb.camera.z,
                                                 cc.camera.z, camera.perspective);
                    if (bestMeshId < 0 || depth < bestMeshDepth - 0.0001f) {
                        bestMeshDepth = depth;
                        bestMeshId = object.id;
                        bestMeshWorld = worldAtScreen(depth);
                    }
                }
            }
            continue;
        }
        const Mat4 world = doc.WorldMatrix(object.id);
        const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
        const Vec3 cameraPoint = ToCameraSpace(camera, position);
        if (camera.perspective && cameraPoint.z < 0.05f) {
            continue;
        }
        const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
        const float iconSize = SceneObjectIconSize(panel, object);
        const float hitRadius = std::max(iconSize * 0.5f, S(12.0f));
        const float dx = x - screen.x;
        const float dy = y - screen.y;
        const float distanceSq = dx * dx + dy * dy;
        if (distanceSq > hitRadius * hitRadius) {
            continue;
        }
        // Nearest marker to the pointer wins; overlapping markers fall back
        // to the one closest to the camera (the visually front-most icon).
        betterMarker(distanceSq, cameraPoint.z, object.id, position);
    }
    if (bestMarkerId >= 0) {
        if (hitPoint != nullptr) {
            *hitPoint = bestMarkerWorld;
        }
        return bestMarkerId;
    }
    if (bestWireId >= 0 &&
        (bestMeshId < 0 || bestWireDepth < bestMeshDepth - 0.0001f)) {
        if (hitPoint != nullptr) {
            *hitPoint = worldAtScreen(bestWireDepth);
        }
        return bestWireId;
    }
    if (bestMeshId >= 0 && hitPoint != nullptr) {
        *hitPoint = bestMeshWorld;
    }
    return bestMeshId;
}

void EditorWorkspace::UpdateSceneViewportHover() {
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.pressed) {
        return;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return;
    }
    if (panel->view.cameraPreview.active) {
        return;
    }
    if (!SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
        return;
    }
    if (panel->scene.materialMode) {
        const Rect uvPanel = SceneMaterialUvPanelRect(panel->id);
        if (uvPanel.w > 0.0f && uvPanel.contains(mouseX_, mouseY_)) {
            panel->scene.editHover = -1;
            return;
        }
    }
    Vec3 gizmoDir;
    if (SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
        return;
    }
    for (int i = 0; i < kSceneViewportModeCount; ++i) {
        const Rect segment =
            SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
        if (segment.w > 0.0f && segment.contains(mouseX_, mouseY_)) {
            return;
        }
    }
    if (panel->scene.poseMode) {
        return;
    }
    if (panel->scene.editMode || panel->scene.materialMode) {
        for (int i = 0; i < 3; ++i) {
            const Rect tab =
                SceneEditSelectModeRect(panel->id, static_cast<SceneMeshSelectMode>(i));
            if (tab.w > 0.0f && tab.contains(mouseX_, mouseY_)) {
                return;
            }
        }
        if (panel->scene.materialMode) {
            for (int i = 0;; ++i) {
                const Rect button = SceneMaterialButtonRect(panel->id, i);
                if (button.w <= 0.0f || button.h <= 0.0f) {
                    break;
                }
                if (button.contains(mouseX_, mouseY_)) {
                    return;
                }
            }
        }
        const SceneMeshSelectMode selectMode =
            panel->scene.materialMode ? SceneMeshSelectMode::Face
                                      : panel->scene.editSelectMode;
        panel->scene.editHover = PickSceneMeshEditElement(
            *panel, mouseX_, mouseY_, selectMode);
        if (panel->scene.editHover >= 0) {
            hoverSceneObjectId_ = panel->scene.editObjectId;
        }
        return;
    }
    hoverSceneObjectId_ = PickSceneObject(*panel, mouseX_, mouseY_);
}

bool EditorWorkspace::SceneUiPointToWidgetLocal(const Panel& panel, const SceneObject& widget,
                                                float x, float y, Vec2& out) const {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded ||
        !widget.ui.has_value()) {
        return false;
    }
    const SceneDocument& doc = panel.scene.doc;
    const int panelId = doc.NearestUiPanelAncestor(widget.id);
    const SceneObject* panelObject = doc.FindObject(panelId);
    if (!panelObject || !panelObject->ui.has_value() ||
        panelObject->ui->type != SceneUiWidgetType::Panel) {
        return false;
    }
    Vec2 offset{widget.transform.position.x, widget.transform.position.y};
    size_t guard = 0;
    for (int parent = widget.parentObjectId;
         parent != -1 && parent != panelObject->id && guard++ <= doc.Objects().size();) {
        const SceneObject* node = doc.FindObject(parent);
        if (node == nullptr) break;
        offset.x += node->transform.position.x;
        offset.y += node->transform.position.y;
        parent = node->parentObjectId;
    }
    const float panelScaleX = std::max(0.001f, std::fabs(panelObject->transform.scale.x));
    const float panelScaleY = std::max(0.001f, std::fabs(panelObject->transform.scale.y));
    Vec2 designAbs{};
    if (panelObject->ui->hud) {
        Vec2 panelCorners[4]{};
        if (!sceneUiWidgets_.WidgetQuad(panelId, panelCorners)) {
            return false;
        }
        const Rect body = SceneBodyRect(panel);
        const float fit =
            std::min(body.w / std::max(1.0f, panelObject->ui->hudDesignSize.x),
                     body.h / std::max(1.0f, panelObject->ui->hudDesignSize.y));
        const float centerX = (panelCorners[0].x + panelCorners[2].x) * 0.5f;
        const float centerY = (panelCorners[0].y + panelCorners[2].y) * 0.5f;
        const float panelAngle =
            panelObject->transform.rotation.z * 3.14159265358979323846f / 180.0f;
        const float pc = std::cos(panelAngle);
        const float ps = std::sin(panelAngle);
        const float rx = (x - centerX) / std::max(1.0e-5f, fit);
        const float ry = -(y - centerY) / std::max(1.0e-5f, fit);
        const float ux = rx * pc + ry * ps;
        const float uy = -rx * ps + ry * pc;
        designAbs.x = ux / std::max(1.0e-5f, panelScaleX);
        designAbs.y = uy / std::max(1.0e-5f, panelScaleY);
    } else {
        const Rect body = SceneBodyRect(panel);
        const ViewportCamera camera = BuildViewportCamera(panel.view, body);
        const Mat4 world = doc.WorldMatrix(panelId);
        Mat4 worldInverse = IdentityMat4();
        if (!InvertMat4(world, worldInverse)) {
            return false;
        }
        const Vec3 planePoint{world.m[0][3], world.m[1][3], world.m[2][3]};
        const Vec3 normal{world.m[0][1], world.m[1][1], world.m[2][1]};
        Vec3 rayOrigin{};
        Vec3 rayDirection{};
        if (camera.perspective) {
            const float cx = (x - camera.center.x) / std::max(1.0e-5f, camera.focal);
            const float cy = -(y - camera.center.y) / std::max(1.0e-5f, camera.focal);
            rayOrigin = camera.eye;
            rayDirection = camera.right * cx + camera.up * cy + camera.forward;
        } else {
            const float cx = (x - camera.center.x) / std::max(1.0e-5f, camera.orthoScale);
            const float cy = -(y - camera.center.y) / std::max(1.0e-5f, camera.orthoScale);
            rayOrigin = camera.eye + camera.right * cx + camera.up * cy;
            rayDirection = camera.forward;
        }
        const float denom = Dot(normal, rayDirection);
        if (std::fabs(denom) < 1.0e-8f) {
            return false;
        }
        const float t = Dot(planePoint - rayOrigin, normal) / denom;
        const Vec3 hit = rayOrigin + rayDirection * t;
        const Vec3 local{worldInverse.m[0][0] * hit.x + worldInverse.m[0][1] * hit.y +
                             worldInverse.m[0][2] * hit.z + worldInverse.m[0][3],
                         worldInverse.m[1][0] * hit.x + worldInverse.m[1][1] * hit.y +
                             worldInverse.m[1][2] * hit.z + worldInverse.m[1][3],
                         worldInverse.m[2][0] * hit.x + worldInverse.m[2][1] * hit.y +
                             worldInverse.m[2][2] * hit.z + worldInverse.m[2][3]};
        designAbs = {local.x * 100.0f, local.z * 100.0f};
    }
    const float scaleX = std::max(0.0001f, std::fabs(widget.transform.scale.x));
    const float scaleY = std::max(0.0001f, std::fabs(widget.transform.scale.y));
    const float angle = widget.transform.rotation.z * 3.14159265358979323846f / 180.0f;
    const float cs = std::cos(angle);
    const float sn = std::sin(angle);
    const float relX = designAbs.x - offset.x;
    const float relY = designAbs.y - offset.y;
    out.x = (relX * cs + relY * sn) / scaleX;
    out.y = (-relX * sn + relY * cs) / scaleY;
    return true;
}

bool EditorWorkspace::TryStartSceneUiTextResize(Panel& panel, const UiInput& input) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) return false;
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->ui.has_value() ||
        (object->ui->type != SceneUiWidgetType::Text &&
         object->ui->type != SceneUiWidgetType::InputField)) {
        return false;
    }
    if (state.selected.count(object->id) == 0) {
        return false;
    }
    Vec2 corners[4]{};
    if (!sceneUiWidgets_.WidgetQuad(object->id, corners)) {
        return false;
    }
    const float radius = S(10.0f);
    const float radiusSq = radius * radius;
    const float dx0 = input.mouseX - corners[0].x;
    const float dy0 = input.mouseY - corners[0].y;
    const float dx2 = input.mouseX - corners[2].x;
    const float dy2 = input.mouseY - corners[2].y;
    const float d0 = dx0 * dx0 + dy0 * dy0;
    const float d2 = dx2 * dx2 + dy2 * dy2;
    int corner = -1;
    if (d0 <= radiusSq || d2 <= radiusSq) {
        corner = d0 <= d2 ? 0 : 2;
    }
    if (corner < 0) return false;
    const int panelObjectId = state.doc.NearestUiPanelAncestor(object->id);
    if (panelObjectId < 0) return false;
    CancelScenePropertyEdit();
    sceneMarquee_ = SceneMarqueeState{};
    sceneUiTextResize_ = SceneUiTextResizeState{};
    sceneUiTextResize_.active = true;
    sceneUiTextResize_.panelId = panel.id;
    sceneUiTextResize_.objectId = object->id;
    sceneUiTextResize_.corner = corner == 0 ? 0 : 1;
    sceneUiTextResize_.originalUi = *object->ui;
    sceneUiTextResize_.layoutUi = *object->ui;
    sceneUiTextResize_.dirtyBefore = state.dirty;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    return true;
}

void EditorWorkspace::CancelSceneUiTextResize() {
    if (!sceneUiTextResize_.active) return;
    SceneUiTextResizeState resize = sceneUiTextResize_;
    sceneUiTextResize_ = SceneUiTextResizeState{};
    Panel* panel = FindPanel(resize.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) return;
    if (SceneObject* object = panel->scene.doc.FindObject(resize.objectId)) {
        if (object->ui.has_value()) {
            *object->ui = resize.originalUi;
        }
    }
    const bool dirty = resize.dirtyBefore;
    if (panel->scene.dirty != dirty) {
        panel->scene.dirty = dirty;
        RefreshSceneTitle(*panel);
    }
}

void EditorWorkspace::UpdateSceneUiTextResize(const UiInput& input) {
    if (!sceneUiTextResize_.active) return;
    Panel* panel = FindPanel(sceneUiTextResize_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        sceneUiTextResize_ = SceneUiTextResizeState{};
        return;
    }
    SceneObject* object = panel->scene.doc.FindObject(sceneUiTextResize_.objectId);
    if (!object || !object->ui.has_value()) {
        sceneUiTextResize_ = SceneUiTextResizeState{};
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE) || input.mousePressedRight) {
        CancelSceneUiTextResize();
        return;
    }
    if (input.mouseDown) {
        Vec2 local{};
        if (SceneUiPointToWidgetLocal(*panel, *object, input.mouseX, input.mouseY, local)) {
            SceneUiElement& ui = *object->ui;
            const float minSize = 16.0f;
            if (sceneUiTextResize_.corner == 0) {
                ui.textRectTopLeft.x =
                    std::min(local.x, ui.textRectBottomRight.x - minSize);
                ui.textRectTopLeft.y =
                    std::max(local.y, ui.textRectBottomRight.y + minSize);
            } else {
                ui.textRectBottomRight.x =
                    std::max(local.x, ui.textRectTopLeft.x + minSize);
                ui.textRectBottomRight.y =
                    std::min(local.y, ui.textRectTopLeft.y - minSize);
            }
            NormalizeSceneUiElement(ui);
            const SceneUiElement& original = sceneUiTextResize_.originalUi;
            sceneUiTextResize_.changed =
                std::fabs(ui.textRectTopLeft.x - original.textRectTopLeft.x) > 1.0e-4f ||
                std::fabs(ui.textRectTopLeft.y - original.textRectTopLeft.y) > 1.0e-4f ||
                std::fabs(ui.textRectBottomRight.x - original.textRectBottomRight.x) > 1.0e-4f ||
                std::fabs(ui.textRectBottomRight.y - original.textRectBottomRight.y) > 1.0e-4f;
        }
    }
    if (input.mouseReleased || !input.mouseDown) {
        const bool changed = sceneUiTextResize_.changed;
        const bool dirtyBefore = sceneUiTextResize_.dirtyBefore;
        if (!input.mouseReleased && !changed) {
            // Lost button state without an up edge: restore cleanly.
            CancelSceneUiTextResize();
            return;
        }
        sceneUiTextResize_ = SceneUiTextResizeState{};
        if (changed) {
            MarkSceneDirty(*panel);
            CommitSceneHistory(*panel, "调整文本框");
        } else {
            const bool dirty = dirtyBefore;
            if (panel->scene.dirty != dirty) {
                panel->scene.dirty = dirty;
                RefreshSceneTitle(*panel);
            }
        }
    }
}

void EditorWorkspace::BeginSceneViewportSelection(Panel& panel, const UiInput& input) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    if (TryStartSceneUiTextResize(panel, input)) {
        return;
    }
    sceneMarquee_ = SceneMarqueeState{};
    sceneMarquee_.pressed = true;
    sceneMarquee_.panelId = panel.id;
    sceneMarquee_.startX = input.mouseX;
    sceneMarquee_.startY = input.mouseY;
    sceneMarquee_.currentX = input.mouseX;
    sceneMarquee_.currentY = input.mouseY;
    sceneMarquee_.shift = input.shift;
    sceneMarquee_.ctrl = input.ctrl;
    if (!panel.scene.editMode && !panel.scene.materialMode && !panel.scene.poseMode &&
        !PickSceneBoneJointAt(panel, input.mouseX, input.mouseY).Valid()) {
        sceneMarquee_.objectId = PickSceneObject(panel, input.mouseX, input.mouseY);
    }
}

void EditorWorkspace::UpdateSceneViewportSelection(const UiInput& input) {
    if (!sceneMarquee_.pressed || !PanelBelongsToTarget(sceneMarquee_.panelId)) {
        return;
    }
    Panel* panel = FindPanel(sceneMarquee_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        sceneMarquee_ = SceneMarqueeState{};
        return;
    }
    if (input.mouseDown) {
        if (!sceneMarquee_.dragging) {
            const float dx = mouseX_ - sceneMarquee_.startX;
            const float dy = mouseY_ - sceneMarquee_.startY;
            const float threshold = S(kPanelDragThreshold);
            if (dx * dx + dy * dy >= threshold * threshold) {
                if (sceneMarquee_.objectId >= 0 && !panel->scene.editMode &&
                    !panel->scene.materialMode && !panel->scene.poseMode) {
                    const int draggedObjectId = sceneMarquee_.objectId;
                    sceneMarquee_ = SceneMarqueeState{};
                    StartSceneViewObjectDrag(*panel, draggedObjectId);
                    return;
                }
                sceneMarquee_.dragging = true;
            }
        }
        if (sceneMarquee_.dragging) {
            const Rect body = SceneBodyRect(*panel);
            sceneMarquee_.currentX = std::clamp(mouseX_, body.x, body.right());
            sceneMarquee_.currentY = std::clamp(mouseY_, body.y, body.bottom());
        }
    } else if (!input.mouseReleased) {
        // The button was released outside the window or focus was lost.
        sceneMarquee_ = SceneMarqueeState{};
    }
}

void EditorWorkspace::FinishSceneViewportSelection(const UiInput& input) {
    if (!sceneMarquee_.pressed || !input.mouseReleased ||
        !PanelBelongsToTarget(sceneMarquee_.panelId)) {
        return;
    }
    SceneMarqueeState finished = sceneMarquee_;
    sceneMarquee_ = SceneMarqueeState{};
    Panel* panel = FindPanel(finished.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return;
    }
    if (finished.meshEdit) {
        if (!panel->scene.editMode && !panel->scene.materialMode) {
            return;
        }
        if (finished.dragging) {
            const Rect body = SceneBodyRect(*panel);
            finished.currentX = std::clamp(input.mouseX, body.x, body.right());
            finished.currentY = std::clamp(input.mouseY, body.y, body.bottom());
            const float left = std::min(finished.startX, finished.currentX);
            const float right = std::max(finished.startX, finished.currentX);
            const float top = std::min(finished.startY, finished.currentY);
            const float bottom = std::max(finished.startY, finished.currentY);
            ApplySceneMeshEditBox(*panel, {left, top, right - left, bottom - top},
                                  finished.shift, finished.ctrl);
        } else {
            ApplySceneMeshEditClick(*panel, finished.currentX, finished.currentY,
                                    finished.shift, finished.ctrl);
        }
        return;
    }
    if (finished.dragging) {
        const Rect body = SceneBodyRect(*panel);
        finished.currentX = std::clamp(input.mouseX, body.x, body.right());
        finished.currentY = std::clamp(input.mouseY, body.y, body.bottom());
        const float left = std::min(finished.startX, finished.currentX);
        const float right = std::max(finished.startX, finished.currentX);
        const float top = std::min(finished.startY, finished.currentY);
        const float bottom = std::max(finished.startY, finished.currentY);
        ApplySceneViewportMarquee(*panel, {left, top, right - left, bottom - top},
                                  finished.shift, finished.ctrl);
    } else {
        ApplySceneViewportClick(*panel, finished.startX, finished.startY, finished.shift,
                                finished.ctrl);
    }
}

void EditorWorkspace::FinalizeSceneViewportSelection(Panel& panel,
                                                     const std::set<int>& selection,
                                                     int activeObject) {
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    std::set<int> valid;
    for (int id : selection) {
        if (doc.IsObject(id)) {
            valid.insert(id);
        }
    }
    int active = -1;
    if (activeObject >= 0 && valid.count(activeObject) > 0) {
        active = activeObject;
    } else if (!valid.empty()) {
        active = *valid.rbegin();
    }
    state.selected = valid;
    state.activeObject = active;
    state.selectedBoneJoint = SceneBoneJointSelection{};
    state.selectedBoneJoints.clear();
    state.activeCollection = doc.RootCollection();
    state.selectionAnchor = active >= 0 ? active : -1;
    if (active >= 0) {
        if (const SceneObject* object = doc.FindObject(active)) {
            state.activeCollection = object->collectionId;
        }
        ExpandOutlinerAncestors(panel, active);
    }
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    if (active >= 0) {
        EnsureOutlinerRowVisible(panel, active);
    } else {
        ClampOutlinerScroll(panel);
    }
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
}

void EditorWorkspace::ApplySceneViewportClick(Panel& panel, float x, float y, bool shift,
                                              bool ctrl) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    if (state.poseMode) {
        // Pose Mode picks bones from every skeleton in the scene rather than
        // replacing the object selection and leaving the mode. A picked bone
        // makes its owner active so the inspector shows the same skeleton.
        const SceneBoneJointSelection picked = PickSceneBoneAt(panel, x, y);
        if (picked.Valid()) {
            if (state.activeObject != picked.objectId ||
                state.editObjectId != picked.objectId) {
                FinalizeSceneViewportSelection(panel, {picked.objectId}, picked.objectId);
            }
            state.editObjectId = picked.objectId;
            state.selectedBone = picked.boneIndex;
        } else {
            state.selectedBone = -1;
        }
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        return;
    }
    if (!state.editMode && !state.materialMode && !state.poseMode) {
        // Object Mode joint picking has priority over the owning mesh so a
        // bone's head / tail dot can be grabbed directly in the viewport.
        // Shift adds joints and Ctrl toggles them, matching the object marquee.
        const SceneBoneJointSelection joint = PickSceneBoneJointAt(panel, x, y);
        if (joint.Valid()) {
            if ((shift || ctrl) && state.activeObject == joint.objectId &&
                state.selected.count(joint.objectId) > 0) {
                std::vector<SceneBoneJointSelection>& joints = state.selectedBoneJoints;
                if (state.selectedBoneJoint.Valid() && joints.empty()) {
                    joints.push_back(state.selectedBoneJoint);
                }
                const bool already = ContainsBoneJoint(joints, joint);
                if (ctrl && already) {
                    joints.erase(std::remove_if(joints.begin(), joints.end(),
                                                [&](const SceneBoneJointSelection& item) {
                                                    return SameBoneJoint(item, joint);
                                                }),
                                 joints.end());
                } else if (!already) {
                    joints.push_back(joint);
                }
                state.selectedBoneJoint =
                    joints.empty() ? SceneBoneJointSelection{} : joints.back();
                state.selectedBone =
                    state.selectedBoneJoint.Valid() ? state.selectedBoneJoint.boneIndex : -1;
            } else {
                FinalizeSceneViewportSelection(panel, {joint.objectId}, joint.objectId);
                state.selectedBoneJoint = joint;
                state.selectedBoneJoints = {joint};
                state.selectedBone = joint.boneIndex;
            }
            state.lastClickId = -1;
            state.lastClickTime = -10000.0;
            return;
        }
    }
    const int hit = PickSceneObject(panel, x, y);
    if (hit < 0) {
        if (shift || ctrl) {
            return; // Additive clicks on empty space keep the current selection.
        }
        FinalizeSceneViewportSelection(panel, {}, -1);
        return;
    }
    const SceneObject* object = doc.FindObject(hit);
    if (!object) {
        return;
    }
    std::set<int> base;
    for (int id : state.selected) {
        if (doc.IsObject(id)) {
            base.insert(id);
        }
    }
    if (ctrl) {
        // Ctrl+click toggles the picked object and makes a newly added object
        // active. Removing the active object falls back to another selection.
        if (base.count(hit) > 0) {
            base.erase(hit);
            const int active = base.count(state.activeObject) > 0 ? state.activeObject : -1;
            FinalizeSceneViewportSelection(panel, base, active);
        } else {
            base.insert(hit);
            FinalizeSceneViewportSelection(panel, base, hit);
        }
        return;
    }
    if (shift) {
        // Shift+click adds the object without dropping the existing objects
        // and makes it the active object shown in the properties panel.
        base.insert(hit);
        FinalizeSceneViewportSelection(panel, base, hit);
        return;
    }
    base.clear();
    base.insert(hit);
    FinalizeSceneViewportSelection(panel, base, hit);
}

SceneBoneJointSelection EditorWorkspace::PickSceneBoneAt(const Panel& panel, float x,
                                                         float y) const {
    SceneBoneJointSelection result;
    if (!panel.scene.poseMode || !panel.scene.loaded) {
        return result;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return result;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
        return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                        matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                        matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                        matrix.m[2][3]};
    };
    float bestDistanceSq = S(9.0f) * S(9.0f);
    float bestDepth = 1.0e30f;
    for (const SceneObject& object : panel.scene.doc.Objects()) {
        if (object.bones.empty()) {
            continue;
        }
        const Mat4 world = panel.scene.doc.WorldMatrix(object.id);
        const std::vector<Mat4> poses = SceneBonePoseMatrices(panel.scene.doc, object.id);
        for (size_t b = 0; b < object.bones.size(); ++b) {
            const Vec3 worldHead =
                transformPoint(world, transformPoint(poses[b], object.bones[b].head));
            const Vec3 worldTail =
                transformPoint(world, transformPoint(poses[b], object.bones[b].tail));
            Vec2 a{};
            Vec2 c{};
            float depthA = 0.0f;
            float depthB = 0.0f;
            if (!ProjectSceneSegmentWithDepth(camera, worldHead, worldTail, a, c, depthA,
                                              depthB, 0.05f)) {
                continue;
            }
            const float dx = c.x - a.x;
            const float dy = c.y - a.y;
            const float lengthSq = dx * dx + dy * dy;
            const float t =
                lengthSq > 1.0e-8f
                    ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / lengthSq, 0.0f, 1.0f)
                    : 0.0f;
            const float nearestX = a.x + dx * t;
            const float nearestY = a.y + dy * t;
            const float distanceSq =
                (x - nearestX) * (x - nearestX) + (y - nearestY) * (y - nearestY);
            if (distanceSq > S(9.0f) * S(9.0f)) {
                continue;
            }
            const float depth = depthA + (depthB - depthA) * t;
            if (distanceSq < bestDistanceSq - 0.01f ||
                (std::fabs(distanceSq - bestDistanceSq) <= 0.01f && depth < bestDepth)) {
                bestDistanceSq = distanceSq;
                bestDepth = depth;
                result = {object.id, static_cast<int>(b), false};
            }
        }
    }
    return result;
}

SceneBoneJointSelection EditorWorkspace::PickSceneBoneJointAt(const Panel& panel, float x,
                                                               float y) const {
    SceneBoneJointSelection result;
    if (!panel.scene.loaded || panel.scene.editMode || panel.scene.materialMode ||
        panel.scene.poseMode || panel.view.cameraPreview.active) {
        return result;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return result;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
        return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                        matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                        matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                        matrix.m[2][3]};
    };
    const float hitRadiusSq = S(9.0f) * S(9.0f);
    float bestDistanceSq = hitRadiusSq;
    float bestDepth = 1.0e30f;
    for (const SceneObject& object : panel.scene.doc.Objects()) {
        if (object.bones.empty()) {
            continue;
        }
        const std::vector<Mat4> poses = SceneBonePoseMatrices(panel.scene.doc, object.id);
        const Mat4 world = panel.scene.doc.WorldMatrix(object.id);
        for (size_t b = 0; b < object.bones.size(); ++b) {
            const SceneBone& bone = object.bones[b];
            for (int end = 0; end < 2; ++end) {
                const bool tail = end == 1;
                const Vec3 local =
                    transformPoint(poses[b], tail ? bone.tail : bone.head);
                const Vec3 worldPoint = transformPoint(world, local);
                const Vec3 cameraPoint = ToCameraSpace(camera, worldPoint);
                if (camera.perspective && cameraPoint.z < 0.05f) {
                    continue;
                }
                const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
                const float dx = screen.x - x;
                const float dy = screen.y - y;
                const float distanceSq = dx * dx + dy * dy;
                if (distanceSq > hitRadiusSq) {
                    continue;
                }
                if (distanceSq < bestDistanceSq - 0.01f ||
                    (std::fabs(distanceSq - bestDistanceSq) <= 0.01f &&
                     cameraPoint.z < bestDepth)) {
                    bestDistanceSq = distanceSq;
                    bestDepth = cameraPoint.z;
                    result = {object.id, static_cast<int>(b), tail};
                }
            }
        }
    }
    return result;
}

bool EditorWorkspace::SceneBoneJointScreenPosition(int panelId, int objectId, int boneIndex,
                                                   bool tail, Vec2* out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.doc.IsObject(objectId)) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || boneIndex < 0 ||
        static_cast<size_t>(boneIndex) >= object->bones.size()) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    const ViewportCamera camera = BuildViewportCamera(panel->view, body);
    const std::vector<Mat4> poses = SceneBonePoseMatrices(panel->scene.doc, objectId);
    const SceneBone& bone = object->bones[static_cast<size_t>(boneIndex)];
    const Vec3 rest = tail ? bone.tail : bone.head;
    const Mat4& pose = poses[static_cast<size_t>(boneIndex)];
    const Mat4 world = panel->scene.doc.WorldMatrix(objectId);
    const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
        return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                        matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                        matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                        matrix.m[2][3]};
    };
    const Vec3 worldPoint = transformPoint(world, transformPoint(pose, rest));
    const Vec3 cameraPoint = ToCameraSpace(camera, worldPoint);
    if (camera.perspective && cameraPoint.z < 0.05f) {
        return false;
    }
    if (out != nullptr) {
        *out = ProjectCameraPoint(camera, cameraPoint);
    }
    return true;
}

void EditorWorkspace::ApplySceneViewportMarquee(Panel& panel, const Rect& box, bool shift,
                                                bool ctrl) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    if (state.poseMode) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    // Object Mode: a box around bone joints selects those joints first. If it
    // contains none, the same drag remains the existing object marquee.
    if (!state.editMode && !state.materialMode) {
        const SceneObject* activeObject = doc.FindObject(state.activeObject);
        if (activeObject && !activeObject->bones.empty() &&
            state.selected.count(activeObject->id) > 0) {
            const Mat4 world = doc.WorldMatrix(activeObject->id);
            const std::vector<Mat4> poses =
                SceneBonePoseMatrices(doc, activeObject->id);
            const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
                return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y +
                                matrix.m[0][2] * p.z + matrix.m[0][3],
                            matrix.m[1][0] * p.x + matrix.m[1][1] * p.y +
                                matrix.m[1][2] * p.z + matrix.m[1][3],
                            matrix.m[2][0] * p.x + matrix.m[2][1] * p.y +
                                matrix.m[2][2] * p.z + matrix.m[2][3]};
            };
            struct JointHit {
                SceneBoneJointSelection joint;
                float depth = 0.0f;
            };
            std::vector<JointHit> hits;
            for (size_t b = 0; b < activeObject->bones.size() && b < poses.size(); ++b) {
                const SceneBone& bone = activeObject->bones[b];
                for (int end = 0; end < 2; ++end) {
                    const bool tail = end == 1;
                    const Vec3 jointLocal =
                        transformPoint(poses[b], tail ? bone.tail : bone.head);
                    const Vec3 cameraPoint =
                        ToCameraSpace(camera, transformPoint(world, jointLocal));
                    if (camera.perspective && cameraPoint.z < 0.05f) {
                        continue;
                    }
                    const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
                    if (screen.x >= box.x && screen.x <= box.right() &&
                        screen.y >= box.y && screen.y <= box.bottom()) {
                        hits.push_back({{activeObject->id, static_cast<int>(b), tail},
                                        cameraPoint.z});
                    }
                }
            }
            if (!hits.empty()) {
                std::sort(hits.begin(), hits.end(), [](const JointHit& a, const JointHit& b) {
                    if (std::fabs(a.depth - b.depth) > 0.0001f) {
                        return a.depth < b.depth;
                    }
                    if (a.joint.boneIndex != b.joint.boneIndex) {
                        return a.joint.boneIndex < b.joint.boneIndex;
                    }
                    return a.joint.tail < b.joint.tail;
                });
                std::vector<SceneBoneJointSelection> joints;
                if ((shift || ctrl) &&
                    (state.selectedBoneJoints.empty() ||
                     (state.selectedBoneJoints.front().objectId == activeObject->id))) {
                    joints = state.selectedBoneJoints;
                    if (joints.empty() && state.selectedBoneJoint.Valid()) {
                        joints.push_back(state.selectedBoneJoint);
                    }
                }
                for (const JointHit& hit : hits) {
                    const bool already = ContainsBoneJoint(joints, hit.joint);
                    if (ctrl) {
                        if (already) {
                            joints.erase(
                                std::remove_if(joints.begin(), joints.end(),
                                               [&](const SceneBoneJointSelection& item) {
                                                   return SameBoneJoint(item, hit.joint);
                                               }),
                                joints.end());
                        } else {
                            joints.push_back(hit.joint);
                        }
                    } else if (!already) {
                        joints.push_back(hit.joint);
                    }
                }
                if (!joints.empty()) {
                    const bool frontSelected = ContainsBoneJoint(joints, hits.front().joint);
                    state.selectedBoneJoints = joints;
                    state.selectedBoneJoint =
                        frontSelected ? hits.front().joint : joints.back();
                    state.selectedBone = state.selectedBoneJoint.boneIndex;
                } else {
                    state.selectedBoneJoints.clear();
                    state.selectedBoneJoint = SceneBoneJointSelection{};
                    state.selectedBone = -1;
                }
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                return;
            }
        }
    }
    struct Hit {
        int id = -1;
        float depth = 0.0f;
    };
    std::vector<Hit> hits;
    for (const SceneObject& object : doc.Objects()) {
        const Mat4 world = doc.WorldMatrix(object.id);
        const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
        const Vec3 cameraPoint = ToCameraSpace(camera, position);
        if (camera.perspective && cameraPoint.z < 0.05f) {
            continue;
        }
        const Vec2 screen = ProjectCameraPoint(camera, cameraPoint);
        // A box selects every object whose projected pivot / marker centre
        // lies inside it, including objects behind fully enclosing boxes that
        // are hidden under collapsed outliner branches.
        if (screen.x >= box.x && screen.x <= box.right() && screen.y >= box.y &&
            screen.y <= box.bottom()) {
            hits.push_back({object.id, cameraPoint.z});
        }
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (std::fabs(a.depth - b.depth) > 0.0001f) {
            return a.depth < b.depth;
        }
        return a.id < b.id;
    });
    std::set<int> result;
    for (int id : state.selected) {
        if (doc.IsObject(id)) {
            result.insert(id);
        }
    }
    if (shift) {
        for (const Hit& hit : hits) {
            result.insert(hit.id);
        }
    } else if (ctrl) {
        for (const Hit& hit : hits) {
            if (result.count(hit.id) > 0) {
                result.erase(hit.id);
            } else {
                result.insert(hit.id);
            }
        }
    } else {
        result.clear();
        for (const Hit& hit : hits) {
            result.insert(hit.id);
        }
    }
    const int frontmost = hits.empty() ? -1 : hits.front().id;
    int active = -1;
    if (shift) {
        active = frontmost >= 0 ? frontmost
                                : (result.count(state.activeObject) > 0 ? state.activeObject
                                                                        : -1);
    } else if (ctrl) {
        if (result.empty()) {
            active = -1;
        } else if (result.count(state.activeObject) > 0) {
            active = state.activeObject;
        } else if (frontmost >= 0 && result.count(frontmost) > 0) {
            active = frontmost;
        } else {
            active = -1; // Finalize falls back to another selected object.
        }
    } else {
        active = frontmost;
    }
    FinalizeSceneViewportSelection(panel, result, active);
}

void EditorWorkspace::ApplySceneViewKeys(Panel& panel, const UiInput& input) {
    SceneViewState& view = panel.view;
    if (view.cameraPreview.active && ContainsKey(input, GLFW_KEY_ESCAPE)) {
        view.cameraPreview = SceneCameraPreviewState{};
        return;
    }
    if (MatchesShortcut(input, ShortcutAction::SceneCameraPreview)) {
        const bool wasActive = view.cameraPreview.active;
        ToggleSceneCameraPreview(panel);
        // Only consume the key when it actually toggled the preview, so an
        // older custom binding sharing '.' (for example 复位视角) still works
        // when there is no selected camera to look through.
        if (wasActive || view.cameraPreview.active) {
            return;
        }
    }
    if (view.cameraPreview.active) {
        // A preview is a read-only look through the scene Camera: orbit,
        // pan, zoom and axis shortcuts must not change the hidden editor view
        // or the camera being previewed.
        return;
    }
    const float step = kPi / 12.0f; // 15 degrees per key, like Blender's numpad orbit.
    const Rect body = SceneBodyRect(panel);
    const ViewportCamera camera = BuildViewportCamera(view, body);
    const float panStep = std::max(0.1f, view.distance * 0.08f);
    if (MatchesShortcut(input, ShortcutAction::ScenePerspective, true)) {
        view.perspective = !view.perspective;
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewFront, true)) {
        AnimateSceneViewTo(panel, 0.0f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewBack, true)) {
        AnimateSceneViewTo(panel, kPi, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewRight, true)) {
        AnimateSceneViewTo(panel, kPi * 0.5f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewLeft, true)) {
        AnimateSceneViewTo(panel, -kPi * 0.5f, 0.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewTop, true)) {
        AnimateSceneViewTo(panel, 0.0f, kPi * 0.5f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneViewBottom, true)) {
        AnimateSceneViewTo(panel, 0.0f, -kPi * 0.5f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitLeft, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target + camera.right * panStep;
        } else {
            view.yaw += step;
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitRight, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target - camera.right * panStep;
        } else {
            view.yaw -= step;
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitUp, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target + camera.up * panStep;
        } else {
            view.pitch = WrapSceneOrbitPitch(view.pitch + step);
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneOrbitDown, true)) {
        view.animating = false;
        if (input.shift) {
            view.target = view.target - camera.up * panStep;
        } else {
            view.pitch = WrapSceneOrbitPitch(view.pitch - step);
        }
    }
    if (MatchesShortcut(input, ShortcutAction::SceneZoomIn, true)) {
        view.animating = false;
        ZoomSceneViewDistance(view, 1.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneZoomOut, true)) {
        view.animating = false;
        ZoomSceneViewDistance(view, -1.0f);
    }
    if (MatchesShortcut(input, ShortcutAction::SceneResetView, true) ||
        MatchesShortcut(input, ShortcutAction::SceneResetViewHome, true)) {
        ResetSceneView(panel);
    }
}

void EditorWorkspace::ToggleSceneCameraPreview(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    SceneViewState& view = panel.view;
    if (view.cameraPreview.active) {
        view.cameraPreview = SceneCameraPreviewState{};
        return;
    }
    if (!panel.scene.loaded || panel.scene.editMode || panel.scene.materialMode) {
        return;
    }
    const SceneUiState& state = panel.scene;
    const int objectId = state.activeObject;
    if (objectId < 0 || state.selected.count(objectId) == 0) {
        return;
    }
    const SceneObject* object = state.doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        return;
    }
    if (sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    if (sceneDragPanelId_ == panel.id) {
        sceneDragPanelId_ = -1;
        sceneDragMode_ = SceneDragMode::None;
    }
    view.animating = false;
    view.cameraPreview = SceneCameraPreviewState{};
    view.cameraPreview.active = true;
    view.cameraPreview.objectId = objectId;
    RefreshSceneCameraPreview(panel);
}

void EditorWorkspace::RefreshSceneCameraPreview(Panel& panel) {
    if (panel.type != PanelType::SceneEditor) {
        return;
    }
    SceneCameraPreviewState& preview = panel.view.cameraPreview;
    if (!preview.active) {
        return;
    }
    const auto endPreview = [&]() { preview = SceneCameraPreviewState{}; };
    if (panel.scenePath.empty() || !panel.scene.loaded) {
        endPreview();
        return;
    }
    const SceneUiState& state = panel.scene;
    const int objectId = preview.objectId;
    // Edit / UV Material modes own the viewport for mesh editing; switching to
    // them ends the look-through preview. Changing the selection away from the
    // previewed camera (or removing its Camera component) does the same.
    if (state.editMode || state.materialMode || state.activeObject != objectId ||
        state.selected.count(objectId) == 0) {
        endPreview();
        return;
    }
    const SceneObject* object = state.doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        endPreview();
        return;
    }
    const auto normalize = [](const Vec3& value) {
        const float length = std::sqrt(Dot(value, value));
        return length > 1.0e-8f && std::isfinite(length) ? value * (1.0f / length) : Vec3{};
    };
    const Mat4 world = state.doc.WorldMatrix(objectId);
    const Vec3 rawRight{world.m[0][0], world.m[1][0], world.m[2][0]};
    const Vec3 rawUp{world.m[0][1], world.m[1][1], world.m[2][1]};
    const Vec3 rawBack{world.m[0][2], world.m[1][2], world.m[2][2]};
    // Camera convention: local -Z looks forward, +Y is up. Normalize the
    // Transform columns so object scale only affects the frustum drawing and
    // never stretches the rendered image.
    Vec3 forward = normalize(rawBack * -1.0f);
    if (Dot(forward, forward) < 0.5f) {
        forward = {0.0f, 0.0f, -1.0f};
    }
    Vec3 right = normalize(rawRight - forward * Dot(rawRight, forward));
    if (Dot(right, right) < 0.5f) {
        right = normalize(Cross(forward, rawUp));
    }
    if (Dot(right, right) < 0.5f) {
        right = {1.0f, 0.0f, 0.0f};
    }
    Vec3 up = normalize(Cross(right, forward));
    if (Dot(up, up) < 0.5f) {
        up = {0.0f, 1.0f, 0.0f};
    }
    const auto finiteOr = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };
    const SceneCamera& camera = *object->camera;
    preview.eye = {world.m[0][3], world.m[1][3], world.m[2][3]};
    preview.right = right;
    preview.up = up;
    preview.forward = forward;
    preview.perspective = camera.projection != SceneCameraProjection::Orthographic;
    const float fov =
        std::clamp(finiteOr(camera.fieldOfView, 60.0f), 1.0f, 179.0f);
    preview.tanHalfFov =
        std::max(1.0e-4f, std::tan(fov * 0.5f * kPi / 180.0f));
    preview.orthoSize =
        std::max(finiteOr(camera.orthographicSize, 5.0f), 1.0e-4f);
    preview.nearPlane =
        std::max(finiteOr(camera.nearClipPlane, kSceneNearPlane), 1.0e-4f);
    preview.background = {finiteOr(camera.backgroundColor.x, 0.19215687f),
                          finiteOr(camera.backgroundColor.y, 0.30196078f),
                          finiteOr(camera.backgroundColor.z, 0.47450980f)};
    preview.viewportX = finiteOr(camera.rect.x, 0.0f);
    preview.viewportY = finiteOr(camera.rect.y, 0.0f);
    preview.viewportWidth = finiteOr(camera.rect.width, 1.0f);
    preview.viewportHeight = finiteOr(camera.rect.height, 1.0f);
}

void EditorWorkspace::HandleSceneViewportInput(const UiInput& input) {
    Panel* scenePanel = nullptr;
    if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
        if (hovered->type == PanelType::SceneEditor && !hovered->scenePath.empty()) {
            scenePanel = hovered;
        }
    } else if (Panel* active = FindPanel(activePanelId_)) {
        if (active->type == PanelType::SceneEditor && !active->scenePath.empty()) {
            scenePanel = active;
        }
    }
    if (scenePanel && !input.keys.empty()) {
        ApplySceneViewKeys(*scenePanel, input);
    }

    if (input.mousePressed) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active) {
            Vec3 dir;
            if (SceneGizmoHit(*panel, mouseX_, mouseY_, dir)) {
                activePanelId_ = panel->id;
                // Clicking the handle that already faces the camera switches
                // to the opposite view, like Blender's orientation gizmo.
                const SceneViewState& view = panel->view;
                const float cp = std::cos(view.pitch);
                const Vec3 viewDir{cp * std::sin(view.yaw), -cp * std::cos(view.yaw),
                                   std::sin(view.pitch)};
                if (Dot(dir, viewDir) > 0.9f) {
                    dir = dir * -1.0f;
                }
                if (std::fabs(dir.x) > 0.5f) {
                    AnimateSceneViewTo(*panel, dir.x > 0.0f ? kPi * 0.5f : -kPi * 0.5f,
                                       0.0f);
                } else if (std::fabs(dir.y) > 0.5f) {
                    AnimateSceneViewTo(*panel, dir.y > 0.0f ? kPi : 0.0f, 0.0f);
                } else {
                    AnimateSceneViewTo(*panel, 0.0f,
                                       dir.z > 0.0f ? kPi * 0.5f : -kPi * 0.5f);
                }
            }
        }
    }

    if (input.mousePressedMiddle) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active &&
            SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
            activePanelId_ = panel->id;
            panel->view.animating = false;
            sceneDragPanelId_ = panel->id;
            sceneDragMode_ = input.shift ? SceneDragMode::Pan : SceneDragMode::Orbit;
            sceneDragLastX_ = mouseX_;
            sceneDragLastY_ = mouseY_;
        }
    }
    if (sceneDragPanelId_ >= 0) {
        Panel* panel = FindPanel(sceneDragPanelId_);
        if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
            sceneDragPanelId_ = -1;
            sceneDragMode_ = SceneDragMode::None;
        } else if (input.mouseDownMiddle) {
            const float dx = mouseX_ - sceneDragLastX_;
            const float dy = mouseY_ - sceneDragLastY_;
            sceneDragLastX_ = mouseX_;
            sceneDragLastY_ = mouseY_;
            if (std::fabs(dx) > 0.0001f || std::fabs(dy) > 0.0001f) {
                panel->view.animating = false;
                if (sceneDragMode_ == SceneDragMode::Orbit) {
                    panel->view.yaw -= dx * 0.008f;
                    panel->view.pitch =
                        WrapSceneOrbitPitch(panel->view.pitch + dy * 0.008f);
                } else if (sceneDragMode_ == SceneDragMode::Pan) {
                    const ViewportCamera camera =
                        BuildViewportCamera(panel->view, SceneBodyRect(*panel));
                    const float panScale =
                        panel->view.distance / std::max(camera.focal, 1.0f);
                    panel->view.target = panel->view.target -
                                         camera.right * (dx * panScale) +
                                         camera.up * (dy * panScale);
                }
            }
        } else {
            sceneDragPanelId_ = -1;
            sceneDragMode_ = SceneDragMode::None;
        }
    }

    const bool hasScroll =
        std::fabs(input.scrollX) > 0.0001f || std::fabs(input.scrollY) > 0.0001f;
    if (hasScroll && sceneDragPanelId_ < 0) {
        Panel* panel = PanelAt(mouseX_, mouseY_);
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            !panel->view.cameraPreview.active &&
            SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
            const double dt = input.time - lastScrollEventTime_;
            lastScrollEventTime_ = input.time;
            // A mouse wheel gives whole vertical lines only (no horizontal
            // component), while a trackpad reports fractional values or a
            // horizontal axis. Windows delivers the two axes of a diagonal
            // touchpad swipe as separate messages, so a trackpad gesture stays
            // active for the following vertical events of the same swipe.
            // Wheel clicks arriving in quick succession keep their own state
            // and therefore never turn into an orbit near the zoom limit.
            const float wheelFraction =
                std::fabs(input.scrollY) - std::floor(std::fabs(input.scrollY));
            const bool trackpadSignal =
                std::fabs(input.scrollX) > 0.0001f || wheelFraction > 0.01f;
            if (trackpadSignal) {
                scrollGestureTrackpad_ = true;
            } else if (dt < 0.0 || dt > 0.08) {
                scrollGestureTrackpad_ = false;
            }
            SceneViewState& view = panel->view;
            view.animating = false;
            // Wheel zoom is anchored to the shaded surface under the pointer.
            // Advancing both the eye and the orbit target toward that point
            // keeps it under the cursor while the view closes in, like
            // Blender's zoom-to-mouse. This also walks a panned orbit pivot
            // back onto the hovered object, so zooming in can never stall with
            // the object merely off-axis while the distance is already tiny.
            const auto zoomTowardPointer = [&](float amount) {
                if (amount <= 0.0f || !view.perspective) {
                    ZoomSceneViewDistance(view, amount);
                    return;
                }
                const float before = view.distance;
                Vec3 anchor{};
                const bool hasAnchor =
                    PickSceneObject(*panel, mouseX_, mouseY_, &anchor) >= 0;
                if (!hasAnchor || before <= 1.0e-8f) {
                    ZoomSceneViewDistance(view, amount);
                    return;
                }
                const float cp = std::cos(view.pitch);
                const float sp = std::sin(view.pitch);
                const Vec3 offset{cp * std::sin(view.yaw), -cp * std::cos(view.yaw), sp};
                const Vec3 eyeBefore = view.target + offset * before;
                ZoomSceneViewDistance(view, amount);
                float progress = 1.0f - view.distance / before;
                if (progress < 1.0e-4f) {
                    // Already at the near limit: keep walking the pivot and
                    // eye toward the hovered surface by the nominal step.
                    progress = 1.0f - std::pow(kSceneZoomInStepFactor, amount);
                }
                progress = Clamp01(progress);
                view.target = eyeBefore + (anchor - eyeBefore) * progress - offset * view.distance;
            };
            if (scrollGestureTrackpad_) {
                // Blender trackpad gestures: two-finger drag orbits, Shift
                // + two-finger drag pans and Ctrl + two-finger drag zooms.
                if (input.shift) {
                    const ViewportCamera camera =
                        BuildViewportCamera(view, SceneBodyRect(*panel));
                    const float panScale =
                        view.distance / std::max(camera.focal, 1.0f);
                    const float panPixels = 28.0f;
                    view.target = view.target -
                                  camera.right * (input.scrollX * panPixels * panScale) +
                                  camera.up * (input.scrollY * panPixels * panScale);
                } else if (input.ctrl) {
                    zoomTowardPointer(input.scrollY);
                } else {
                    view.yaw -= input.scrollX * 0.06f;
                    view.pitch = WrapSceneOrbitPitch(view.pitch + input.scrollY * 0.06f);
                }
            } else {
                zoomTowardPointer(input.scrollY);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Blender-style Fly Navigation (Shift+` by default).
//
// While the mode is active the host window hides and captures the pointer and
// feeds relative motion through UiInput::pointerDeltaX/Y. The pointer steers
// the camera's facing direction (yaw / pitch), W / S travel along that facing
// direction, A / D strafe horizontally, E / Q rise and descend along world Z,
// and the wheel changes travel speed. Only the observation camera changes:
// nothing is selected, transformed, or written to the scene document.
// ---------------------------------------------------------------------------
