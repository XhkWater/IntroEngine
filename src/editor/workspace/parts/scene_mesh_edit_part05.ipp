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
