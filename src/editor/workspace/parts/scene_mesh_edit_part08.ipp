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
                             !HasScenePropertyEdit() &&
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
                             !HasScenePropertyEdit() &&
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
