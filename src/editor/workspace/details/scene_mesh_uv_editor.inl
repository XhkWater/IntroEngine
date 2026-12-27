// UV topology, picking, transforms, selection sync, and UV material operations.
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
