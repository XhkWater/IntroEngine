// Edit/Material mode state, selection, picking, transforms, and extrude/subdivide modals.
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
    if (!object || !object->linkedSceneFile.empty() || !object->mesh.has_value() ||
        object->mesh->vertices.empty() ||
        (object->mesh->polygons.empty() && object->mesh->wireEdges.empty())) {
        return false;
    }
    if (state.materialMode) {
        ExitSceneMaterialMode(panel);
        // Material Mode only works on faces; entering geometry Edit Mode from
        // there starts with the regular vertex select.
        state.editSelectMode = SceneMeshSelectMode::Vertex;
    }
    if (state.poseMode) {
        ExitScenePoseMode(panel);
    }
    panel.view.cameraPreview = SceneCameraPreviewState{};
    state.selectedBoneJoint = SceneBoneJointSelection{};
    state.selectedBoneJoints.clear();
    state.editMode = true;
    state.materialMode = false;
    state.editObjectId = state.activeObject;
    state.editSelected.clear();
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    return true;
}

void EditorWorkspace::ExitSceneMeshEditMode(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (sceneKnife_.active && sceneKnife_.panelId == panel.id) {
        CancelSceneKnife();
    }
    if (sceneDeleteMenu_.open && sceneDeleteMenu_.panelId == panel.id) {
        CloseSceneMeshDeleteMenu();
    }
    if (sceneSeparateMenu_.open && sceneSeparateMenu_.panelId == panel.id) {
        CloseSceneMeshSeparateMenu();
    }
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
        state.editSelectOrder.clear();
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
    if (!object || !object->linkedSceneFile.empty() || !object->mesh.has_value() ||
        object->mesh->polygons.empty() ||
        object->meshRenderers.empty()) {
        return false;
    }
    if (state.editMode) {
        ExitSceneMeshEditMode(panel);
    }
    if (state.poseMode) {
        ExitScenePoseMode(panel);
    }
    if (state.materialMode && state.editObjectId != state.activeObject) {
        ExitSceneMaterialMode(panel);
    }
    panel.view.cameraPreview = SceneCameraPreviewState{};
    state.selectedBoneJoint = SceneBoneJointSelection{};
    state.selectedBoneJoints.clear();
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
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    return true;
}

void EditorWorkspace::ExitSceneMaterialMode(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (sceneKnife_.active && sceneKnife_.panelId == panel.id) {
        CancelSceneKnife();
    }
    if (sceneDeleteMenu_.open && sceneDeleteMenu_.panelId == panel.id) {
        CloseSceneMeshDeleteMenu();
    }
    if (sceneSeparateMenu_.open && sceneSeparateMenu_.panelId == panel.id) {
        CloseSceneMeshSeparateMenu();
    }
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
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.uvSelected.clear();
    state.uvHover = -1;
    state.uvSelectMode = SceneMeshSelectMode::Face;
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.meshEdit && sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
}

bool EditorWorkspace::EnterScenePoseMode(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    int poseObjectId = -1;
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    if (active && !active->bones.empty() && active->linkedSceneFile.empty()) {
        poseObjectId = active->id;
    } else {
        for (const SceneObject& candidate : state.doc.Objects()) {
            if (!candidate.bones.empty() && candidate.linkedSceneFile.empty()) {
                poseObjectId = candidate.id;
                break;
            }
        }
    }
    if (poseObjectId < 0) {
        return false;
    }
    if (state.editMode) {
        ExitSceneMeshEditMode(panel);
    }
    if (state.materialMode) {
        ExitSceneMaterialMode(panel);
    }
    if (state.activeObject != poseObjectId) {
        // Entering Pose Mode from a mesh, light or empty picks a skeleton in
        // this scene as the target instead of rejecting the mode.
        FinalizeSceneViewportSelection(panel, {poseObjectId}, poseObjectId);
    }
    SceneObject* object = state.doc.FindObject(poseObjectId);
    if (!object || object->bones.empty()) {
        return false;
    }
    panel.view.cameraPreview = SceneCameraPreviewState{};
    state.selectedBoneJoint = SceneBoneJointSelection{};
    state.selectedBoneJoints.clear();
    state.poseMode = true;
    state.editObjectId = poseObjectId;
    if (state.selectedBone < 0 ||
        static_cast<size_t>(state.selectedBone) >= object->bones.size()) {
        state.selectedBone = 0;
    }
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    return true;
}

void EditorWorkspace::ExitScenePoseMode(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (transformModal_.active && transformModal_.panelId == panel.id &&
        transformModal_.target == SceneTransformTarget::PoseBone) {
        CancelSceneTransformModal();
    }
    if (!state.poseMode) {
        return;
    }
    state.poseMode = false;
    state.editObjectId = -1;
    state.selectedBone = -1;
    hoverSceneObjectId_ = -1;
    if (sceneMarquee_.pressed && sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
}

bool EditorWorkspace::ScenePoseModeActive(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.poseMode;
}

int EditorWorkspace::SceneSelectedBone(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.poseMode
               ? panel->scene.selectedBone
               : -1;
}

bool EditorWorkspace::SceneObjectBoneRotation(int panelId, int objectId, int boneIndex,
                                              Vec3* out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || boneIndex < 0 ||
        static_cast<size_t>(boneIndex) >= object->bones.size()) {
        return false;
    }
    if (out != nullptr) {
        *out = object->bones[static_cast<size_t>(boneIndex)].rotation;
    }
    return true;
}

std::vector<Vec3> EditorWorkspace::SceneObjectDeformedVertices(int panelId,
                                                              int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? SceneDeformedMeshVertices(panel->scene.doc, *object) : std::vector<Vec3>{};
}

SceneBoneJointSelection EditorWorkspace::SceneSelectedBoneJoint(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor
               ? panel->scene.selectedBoneJoint
               : SceneBoneJointSelection{};
}

int EditorWorkspace::SceneSelectedBoneJointCount(int panelId) const {
    const std::vector<SceneBoneJointSelection> joints = SceneSelectedBoneJoints(panelId);
    return static_cast<int>(joints.size());
}

std::vector<SceneBoneJointSelection> EditorWorkspace::SceneSelectedBoneJoints(
    int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    std::vector<SceneBoneJointSelection> joints = panel->scene.selectedBoneJoints;
    if (joints.empty() && panel->scene.selectedBoneJoint.Valid()) {
        joints.push_back(panel->scene.selectedBoneJoint);
    }
    return joints;
}

bool EditorWorkspace::SceneObjectBoneEndpoints(int panelId, int objectId, int boneIndex,
                                               Vec3* head, Vec3* tail) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || boneIndex < 0 ||
        static_cast<size_t>(boneIndex) >= object->bones.size()) {
        return false;
    }
    const SceneBone& bone = object->bones[static_cast<size_t>(boneIndex)];
    if (head != nullptr) {
        *head = bone.head;
    }
    if (tail != nullptr) {
        *tail = bone.tail;
    }
    return true;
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
        if (state.poseMode) {
            ExitScenePoseMode(panel);
        }
        return !state.editMode && !state.materialMode && !state.poseMode;
    case SceneViewportMode::Edit:
        if (state.editMode) {
            return true;
        }
        if (state.materialMode) {
            ExitSceneMaterialMode(panel);
        }
        if (state.poseMode) {
            ExitScenePoseMode(panel);
        }
        return EnterSceneMeshEditMode(panel);
    case SceneViewportMode::Material:
        if (state.materialMode) {
            return true;
        }
        return EnterSceneMaterialMode(panel);
    case SceneViewportMode::Pose:
        if (state.poseMode) {
            return true;
        }
        return EnterScenePoseMode(panel);
    }
    return false;
}

void EditorWorkspace::NormalizeSceneMeshEditState(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (state.poseMode) {
        // Pose Mode belongs to the whole scene, not to the active object.
        // Selecting another skeletal object retargets the selected bone; a
        // non-skeletal active object leaves the current pose target alone.
        const SceneObject* active = state.doc.FindObject(state.activeObject);
        if (active && !active->bones.empty() && state.editObjectId != active->id) {
            state.editObjectId = active->id;
            state.selectedBone = 0;
        }
        SceneObject* object = state.doc.FindObject(state.editObjectId);
        if (!object || object->bones.empty()) {
            int fallbackObjectId = -1;
            for (const SceneObject& candidate : state.doc.Objects()) {
                if (!candidate.bones.empty()) {
                    fallbackObjectId = candidate.id;
                    break;
                }
            }
            object = fallbackObjectId >= 0 ? state.doc.FindObject(fallbackObjectId)
                                           : nullptr;
            if (!object) {
                ExitScenePoseMode(panel);
                return;
            }
            state.editObjectId = object->id;
            state.selectedBone = 0;
        }
        if (state.selectedBone >= static_cast<int>(object->bones.size())) {
            state.selectedBone = -1;
        }
        return;
    }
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
        if (state.selectedBoneJoints.empty() && state.selectedBoneJoint.Valid()) {
            state.selectedBoneJoints.push_back(state.selectedBoneJoint);
        }
        for (auto it = state.selectedBoneJoints.begin();
             it != state.selectedBoneJoints.end();) {
            const SceneObject* object = state.doc.FindObject(it->objectId);
            const bool valid = object && state.activeObject == it->objectId &&
                               it->boneIndex >= 0 &&
                               static_cast<size_t>(it->boneIndex) < object->bones.size();
            if (!valid) {
                it = state.selectedBoneJoints.erase(it);
            } else {
                ++it;
            }
        }
        if (!state.selectedBoneJoints.empty()) {
            state.selectedBoneJoint = state.selectedBoneJoints.back();
        } else {
            state.selectedBoneJoint = SceneBoneJointSelection{};
        }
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
    if (state.editSelectMode != SceneMeshSelectMode::Vertex) {
        state.editSelectOrder.clear();
    } else {
        std::vector<int> kept;
        kept.reserve(state.editSelectOrder.size());
        for (int index : state.editSelectOrder) {
            if (index >= 0 && static_cast<size_t>(index) < count &&
                state.editSelected.count(index) > 0 &&
                std::find(kept.begin(), kept.end(), index) == kept.end()) {
                kept.push_back(index);
            }
        }
        state.editSelectOrder = std::move(kept);
    }
}

void EditorWorkspace::ConvertSceneMeshEditSelection(Panel& panel, SceneMeshSelectMode from,
                                                    SceneMeshSelectMode to) {
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        state.editSelected.clear();
        state.editSelectOrder.clear();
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
    state.editSelectOrder.clear();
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
    if (index < 0 || index >= kSceneViewportModeCount) {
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

Rect EditorWorkspace::SceneEditKnifeButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    return ComputeEditKnifeButton(body, scale_);
}

Rect EditorWorkspace::SceneEditConnectButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    return ComputeEditConnectButton(body, scale_);
}

Rect EditorWorkspace::SceneEditProjectionCutButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    return ComputeEditProjectionCutButton(body, scale_);
}

Rect EditorWorkspace::SceneEditSeparateButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return {};
    }
    return ComputeEditSeparateButton(body, scale_);
}

bool EditorWorkspace::SceneMeshProjectionCutAvailable(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    const SceneUiState& state = panel->scene;
    const SceneObject* target = state.doc.FindObject(state.editObjectId);
    if (!target || !target->mesh.has_value() || target->mesh->polygons.empty()) {
        return false;
    }
    for (int id : state.selected) {
        if (id == state.editObjectId) {
            continue;
        }
        const SceneObject* cutter = state.doc.FindObject(id);
        if (cutter && cutter->mesh.has_value() && !cutter->mesh->vertices.empty() &&
            (!cutter->mesh->polygons.empty() || !cutter->mesh->wireEdges.empty())) {
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::ApplySceneProjectionCut(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded || !panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    SceneUiState& state = panel->scene;
    SceneObject* target = state.doc.FindObject(state.editObjectId);
    if (!target || !target->mesh.has_value() || target->mesh->polygons.empty()) {
        return false;
    }
    std::vector<const SceneObject*> cutters;
    for (int id : state.selected) {
        if (id == state.editObjectId) {
            continue;
        }
        const SceneObject* cutter = state.doc.FindObject(id);
        if (cutter && cutter->mesh.has_value() && !cutter->mesh->vertices.empty() &&
            (!cutter->mesh->polygons.empty() || !cutter->mesh->wireEdges.empty())) {
            cutters.push_back(cutter);
        }
    }
    if (cutters.empty()) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel->view, body);
    const Mat4 world = state.doc.WorldMatrix(target->id);
    MeshProjectionCutBuild built = BuildMeshProjectionCut(
        *target, state.doc, cutters, state.editSelectMode, camera, world);
    if (!built.ok) {
        return false;
    }
    *target->mesh = std::move(built.mesh);
    target->meshRenderers = std::move(built.renderers);
    state.editSelected = std::move(built.selection);
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.dirty = true;
    RefreshSceneTitle(*panel);
    CommitSceneHistory(*panel, "投影切割");
    NormalizeSceneMeshEditState(*panel);
    return true;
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
    CommitSceneHistory(*panel, std::string(Tr("分配面材质：")) + rendererId);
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
            state.editSelectOrder.clear();
        }
        state.editHover = -1;
        return;
    }
    const bool wasSelected = state.editSelected.count(hit) > 0;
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
    if (state.editSelectMode == SceneMeshSelectMode::Vertex && !state.materialMode) {
        if (shift || ctrl) {
            if (wasSelected) {
                state.editSelectOrder.erase(
                    std::remove(state.editSelectOrder.begin(), state.editSelectOrder.end(), hit),
                    state.editSelectOrder.end());
            } else if (std::find(state.editSelectOrder.begin(), state.editSelectOrder.end(),
                                 hit) == state.editSelectOrder.end()) {
                state.editSelectOrder.push_back(hit);
            }
        } else {
            state.editSelectOrder.clear();
            state.editSelectOrder.push_back(hit);
        }
    } else {
        state.editSelectOrder.clear();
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
    // A box selection has no click order, so only a single hit carries a
    // usable selection history for Connect Vertex Path.
    state.editSelectOrder.clear();
    if (state.editSelectMode == SceneMeshSelectMode::Vertex && state.editSelected.size() == 1) {
        state.editSelectOrder.push_back(*state.editSelected.begin());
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
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    MarkSceneDirty(panel);
    std::string label;
    if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
        label = "删除顶点";
        if (removedCount > 1) {
            label = std::string(Tr("删除 ")) + std::to_string(removedCount) + Tr(" 个顶点");
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        label = "删除边";
        if (removedCount > 1) {
            label = std::string(Tr("删除 ")) + std::to_string(removedCount) + Tr(" 条边");
        }
    } else {
        label = "删除面";
        if (removedCount > 1) {
            label = std::string(Tr("删除 ")) + std::to_string(removedCount) + Tr(" 个面");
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
        label = built.count > 1
                    ? std::string(Tr("挤出 ")) + std::to_string(built.count) + Tr(" 个面")
                    : std::string(Tr("挤出面"));
        break;
    case MeshExtrudeKind::Edge:
        label = built.count > 1
                    ? std::string(Tr("挤出 ")) + std::to_string(built.count) + Tr(" 条边")
                    : std::string(Tr("挤出边"));
        break;
    case MeshExtrudeKind::Vertex:
        label = built.count > 1
                    ? std::string(Tr("挤出 ")) + std::to_string(built.count) + Tr(" 个顶点")
                    : std::string(Tr("挤出顶点"));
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
    state.editSelectOrder.clear();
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
    std::string status = std::string(Tr("细分 (")) +
                         Shortcuts().Display(ShortcutAction::MeshEditSubdivide) +
                         Tr(")   切割次数 ") + std::to_string(sceneSubdivide_.cuts);
    if (!sceneSubdivide_.typedCuts.empty()) {
        status += std::string(Tr("   输入: ")) + SceneSubdivideNumericField();
        status += Tr("   Enter/LMB 确认 · Esc/RMB 取消 · ←/→ 光标 · Backspace 删除 · ↑/↓ 调整");
    } else {
        status += Tr("   Enter/LMB 确认 · Esc/RMB 取消 · ↑/↓ 或滚轮调整 · 数字键输入刀数");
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
    state.editSelectOrder.clear();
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
    panel.scene.editSelectOrder.clear();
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
            label += " " + std::to_string(cuts) + Tr(" 刀");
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

// ---------------------------------------------------------------------------
// Blender-style Knife topology tool (K)
//
// The session only collects cut points; the mesh is replaced when the cut is
// confirmed. Clicking a visible vertex snaps exactly to it, clicking a visible
// edge inserts a point on that edge, and clicking elsewhere places a free
// point. Enter / Space / double click / clicking the first point applies the
// cut, Backspace or Ctrl+Z removes the last point, Esc cancels and right click
// finishes the current path and starts a new one. Shift snaps to the middle
// of an edge, Ctrl temporarily disables snapping and V toggles X-ray cutting
// through hidden faces.
// ---------------------------------------------------------------------------

bool EditorWorkspace::TryStartSceneKnife(const UiInput& input) {
    if (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle) {
        return false;
    }
    if (input.ctrl || input.alt) {
        return false;
    }
    if (!MatchesShortcut(input, ShortcutAction::MeshEditKnife)) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded || !panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (!body.contains(mouseX_, mouseY_)) {
        return false;
    }
    return BeginSceneKnife(*panel);
}

bool EditorWorkspace::BeginSceneKnife(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode) {
        return false;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() || object->mesh->vertices.empty()) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    if (sceneDeleteMenu_.open) {
        CloseSceneMeshDeleteMenu();
    }
    if (sceneSeparateMenu_.open) {
        CloseSceneMeshSeparateMenu();
    }
    SceneKnifeState modal;
    modal.active = true;
    modal.panelId = panel.id;
    modal.objectId = object->id;
    modal.originalMesh = *object->mesh;
    modal.originalRenderers = object->meshRenderers;
    modal.originalSelection = state.editSelected;
    modal.originalHover = state.editHover;
    modal.dirtyBefore = state.dirty;
    sceneKnife_ = std::move(modal);
    state.editHover = -1;
    return true;
}

bool EditorWorkspace::PickSceneKnifePoint(const Panel& panel, float x, float y,
                                          SceneKnifePoint& out, bool snapMidpoint,
                                          bool freeMode) const {
    if (freeMode) {
        return false;
    }
    const SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const SceneMesh& mesh = *object->mesh;
    const SceneMeshEditOverlayCache& cache = EnsureSceneMeshEditOverlayCache(panel);
    const std::vector<SceneMeshEdge>& edges = cache.edges;
    const std::vector<MeshEditCachedEdge>& views = cache.edgeViews;
    const Vec2 mouse{x, y};
    const auto pointAt = [](const MeshEditCachedEdge& view, float t) {
        return Vec2{view.a.x + (view.b.x - view.a.x) * t,
                    view.a.y + (view.b.y - view.a.y) * t};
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
    const auto makeEdgePoint = [&](int edgeIndex, float parameter, const Vec2& hit) {
        const SceneMeshEdge& edge = edges[static_cast<size_t>(edgeIndex)];
        out = SceneKnifePoint{};
        out.onEdge = true;
        out.edgeKey = MeshEdgeKey(edge.a, edge.b);
        out.edgeT = edge.a < edge.b ? parameter : 1.0f - parameter;
        out.local = MeshAdd(MeshScale(mesh.vertices[edge.a], 1.0f - parameter),
                            MeshScale(mesh.vertices[edge.b], parameter));
        out.screen = hit;
    };

    if (snapMidpoint) {
        int bestEdge = -1;
        float bestDistance = S(24.0f);
        float bestDepth = std::numeric_limits<float>::max();
        Vec2 bestHit{};
        for (size_t i = 0; i < edges.size(); ++i) {
            const SceneMeshEdge& edge = edges[i];
            if (edge.a >= mesh.vertices.size() || edge.b >= mesh.vertices.size()) {
                continue;
            }
            const MeshEditCachedEdge& view = views[i];
            if (!view.projected) {
                continue;
            }
            // Snap to the real 3D midpoint of the edge, projected into the view.
            const Vec3 midLocal = MeshAdd(MeshScale(mesh.vertices[edge.a], 0.5f),
                                          MeshScale(mesh.vertices[edge.b], 0.5f));
            Vec2 midpoint{};
            float midDepth = 0.0f;
            if (!MeshProjectWorld(cache.camera,
                                  MeshTransformPoint(cache.world, midLocal), midpoint,
                                  &midDepth)) {
                continue;
            }
            bool midpointVisible = false;
            for (const auto& span : view.spans) {
                const Vec2 a = pointAt(view, span.first);
                const Vec2 b = pointAt(view, span.second);
                if (DistanceToSegment(midpoint, a, b) <= S(1.5f)) {
                    midpointVisible = true;
                    break;
                }
            }
            if (!midpointVisible) {
                continue;
            }
            const float dx = midpoint.x - mouse.x;
            const float dy = midpoint.y - mouse.y;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (distance < bestDistance - 0.05f ||
                (std::fabs(distance - bestDistance) <= 0.05f && midDepth < bestDepth)) {
                bestDistance = distance;
                bestDepth = midDepth;
                bestEdge = static_cast<int>(i);
                bestHit = midpoint;
            }
        }
        if (bestEdge >= 0) {
            makeEdgePoint(bestEdge, 0.5f, bestHit);
            return true;
        }
    }

    int bestVertex = -1;
    float bestDistanceSq = S(9.0f) * S(9.0f);
    float bestDepth = std::numeric_limits<float>::max();
    for (size_t i = 0; i < mesh.vertices.size(); ++i) {
        if (!cache.vertexView.visible[i]) {
            continue;
        }
        const Vec2& screen = cache.vertexView.screen[i];
        const float dx = screen.x - mouse.x;
        const float dy = screen.y - mouse.y;
        const float distanceSq = dx * dx + dy * dy;
        const float depth = cache.vertexView.depth[i];
        if (distanceSq < bestDistanceSq - 0.01f ||
            (std::fabs(distanceSq - bestDistanceSq) <= 0.01f && depth < bestDepth)) {
            bestDistanceSq = distanceSq;
            bestDepth = depth;
            bestVertex = static_cast<int>(i);
        }
    }
    if (bestVertex >= 0) {
        out = SceneKnifePoint{};
        out.onVertex = true;
        out.vertex = static_cast<uint32_t>(bestVertex);
        out.local = mesh.vertices[static_cast<size_t>(bestVertex)];
        out.screen = cache.vertexView.screen[static_cast<size_t>(bestVertex)];
        return true;
    }

    int bestEdge = -1;
    float bestDistance = S(8.0f);
    float bestParameter = 0.0f;
    float bestEdgeDepth = std::numeric_limits<float>::max();
    Vec2 bestHit{};
    for (size_t i = 0; i < edges.size(); ++i) {
        const MeshEditCachedEdge& view = views[i];
        if (!view.projected) {
            continue;
        }
        for (const auto& span : view.spans) {
            const Vec2 a = pointAt(view, span.first);
            const Vec2 b = pointAt(view, span.second);
            const float distance = DistanceToSegment(mouse, a, b);
            if (distance > bestDistance + 0.05f) {
                continue;
            }
            const float local = parameterAt(a, b, mouse);
            const Vec2 hit{a.x + (b.x - a.x) * local, a.y + (b.y - a.y) * local};
            const float parameter = span.first + (span.second - span.first) * local;
            const float depth = MeshEditDepthAlong(view.depthA, view.depthB, parameter,
                                                   cache.camera.perspective);
            if (distance < bestDistance - 0.05f ||
                (std::fabs(distance - bestDistance) <= 0.05f && depth < bestEdgeDepth)) {
                bestDistance = distance;
                bestEdgeDepth = depth;
                bestEdge = static_cast<int>(i);
                bestParameter = parameter;
                bestHit = hit;
            }
        }
    }
    if (bestEdge >= 0) {
        // Convert the screen-space crossing parameter to the linear parameter
        // along the 3D edge so the placed point is exactly on the edge and the
        // cut station interpolates positions / UVs perspective-correctly.
        float localParameter = bestParameter;
        const MeshEditCachedEdge& view = views[static_cast<size_t>(bestEdge)];
        if (cache.camera.perspective && view.depthA > 1.0e-6f && view.depthB > 1.0e-6f) {
            const float w = (1.0f - bestParameter) / view.depthA +
                            bestParameter / view.depthB;
            if (w > 1.0e-12f) {
                localParameter = (bestParameter / view.depthB) / w;
            }
        }
        makeEdgePoint(bestEdge, localParameter, bestHit);
        return true;
    }
    return false;
}

bool EditorWorkspace::ConfirmSceneKnife(bool closeLoop) {
    if (!sceneKnife_.active) {
        return false;
    }
    SceneKnifeState finished = std::move(sceneKnife_);
    sceneKnife_ = SceneKnifeState{};
    Panel* panel = FindPanel(finished.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    SceneUiState& state = panel->scene;
    SceneObject* object = state.doc.FindObject(finished.objectId);
    if (!object || !object->mesh.has_value() || !state.editMode ||
        state.editObjectId != finished.objectId || finished.points.size() < 2) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel->view, body);
    const Mat4 world = state.doc.WorldMatrix(object->id);
    const SceneMeshEditOverlayCache& cache = EnsureSceneMeshEditOverlayCache(*panel);
    MeshKnifeCutView view;
    view.depthMap = &cache.depthMap;
    view.objectKey = cache.objectKey;
    view.occlude = !finished.xray;
    MeshKnifeBuild built = BuildMeshKnife(*object, finished.points, closeLoop,
                                          state.editSelectMode, camera, world, view);
    if (!built.ok) {
        return false;
    }
    *object->mesh = std::move(built.mesh);
    object->meshRenderers = std::move(built.renderers);
    state.editSelected = std::move(built.selection);
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.dirty = true;
    RefreshSceneTitle(*panel);
    std::string label = "裁切";
    if (built.cutCount > 1) {
        label += " " + std::to_string(built.cutCount) + Tr(" 刀");
    }
    CommitSceneHistory(*panel, label);
    return true;
}

void EditorWorkspace::CancelSceneKnife() {
    sceneKnife_ = SceneKnifeState{};
}

void EditorWorkspace::UpdateSceneKnifeInput(const UiInput& input) {
    Panel* panel = FindPanel(sceneKnife_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        CancelSceneKnife();
        return;
    }
    SceneUiState& state = panel->scene;
    SceneObject* object = state.doc.FindObject(sceneKnife_.objectId);
    if (!object || !object->mesh.has_value() || !state.editMode ||
        state.editObjectId != sceneKnife_.objectId) {
        CancelSceneKnife();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelSceneKnife();
        return;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    const bool overBody = body.w > 0.0f && body.h > 0.0f &&
                          body.contains(input.mouseX, input.mouseY);

    if (!input.ctrl && !input.alt && ContainsKey(input, GLFW_KEY_V)) {
        sceneKnife_.xray = !sceneKnife_.xray;
    }
    if ((ContainsKey(input, GLFW_KEY_BACKSPACE) ||
         (input.ctrl && ContainsKey(input, GLFW_KEY_Z))) &&
        !sceneKnife_.points.empty()) {
        sceneKnife_.points.pop_back();
        sceneKnife_.lastClickTime = -10000.0;
    }
    const bool confirmKey = ContainsKey(input, GLFW_KEY_ENTER) ||
                            ContainsKey(input, GLFW_KEY_KP_ENTER) ||
                            ContainsKey(input, GLFW_KEY_SPACE);

    sceneKnife_.hoverValid = false;
    sceneKnife_.hoverOnFirst = false;
    SceneKnifePoint hover{};
    if (overBody &&
        PickSceneKnifePoint(*panel, input.mouseX, input.mouseY, hover, input.shift,
                            input.ctrl)) {
        sceneKnife_.hoverValid = true;
        sceneKnife_.hover = hover;
    }
    if (overBody && sceneKnife_.points.size() >= 3) {
        const Vec2 first = sceneKnife_.points.front().screen;
        const float dx = input.mouseX - first.x;
        const float dy = input.mouseY - first.y;
        if (dx * dx + dy * dy <= S(9.0f) * S(9.0f)) {
            sceneKnife_.hoverOnFirst = true;
        }
    }

    if (input.mousePressed) {
        // Double click closes the loop back to the first point and applies.
        if (sceneKnife_.points.size() >= 2 && input.time - sceneKnife_.lastClickTime <= 0.35 &&
            std::fabs(input.mouseX - sceneKnife_.lastClickX) <= S(5.0f) &&
            std::fabs(input.mouseY - sceneKnife_.lastClickY) <= S(5.0f)) {
            (void)ConfirmSceneKnife(true);
            return;
        }
        if (sceneKnife_.hoverOnFirst) {
            (void)ConfirmSceneKnife(true);
            return;
        }
        if (overBody) {
            SceneKnifePoint point{};
            if (!PickSceneKnifePoint(*panel, input.mouseX, input.mouseY, point, input.shift,
                                     input.ctrl)) {
                point = SceneKnifePoint{};
                point.screen = {input.mouseX, input.mouseY};
            }
            bool duplicate = false;
            if (!sceneKnife_.points.empty()) {
                const Vec2& last = sceneKnife_.points.back().screen;
                const float dx = last.x - point.screen.x;
                const float dy = last.y - point.screen.y;
                duplicate = dx * dx + dy * dy <= S(3.0f) * S(3.0f);
            }
            if (!duplicate) {
                sceneKnife_.points.push_back(point);
            }
            sceneKnife_.lastClickTime = input.time;
            sceneKnife_.lastClickX = input.mouseX;
            sceneKnife_.lastClickY = input.mouseY;
        }
        return;
    }
    // Freehand drag: while the button is held, crossing another visible edge
    // adds that edge point to the path, like Blender's knife drag-cut.
    if (input.mouseDown && !input.mousePressed && !sceneKnife_.points.empty() &&
        overBody) {
        SceneKnifePoint point{};
        if (PickSceneKnifePoint(*panel, input.mouseX, input.mouseY, point, input.shift,
                                input.ctrl)) {
            const Vec2& last = sceneKnife_.points.back().screen;
            const float dx = last.x - point.screen.x;
            const float dy = last.y - point.screen.y;
            if (dx * dx + dy * dy > S(4.0f) * S(4.0f)) {
                sceneKnife_.points.push_back(point);
                sceneKnife_.lastClickTime = -10000.0;
            }
        }
    }
    if (input.mousePressedRight) {
        // Right click finishes the current path and starts a new cut, like
        // Blender's Knife; with fewer than two points it leaves the tool.
        if (sceneKnife_.points.size() >= 2 && ConfirmSceneKnife(false)) {
            (void)BeginSceneKnife(*panel);
        } else {
            CancelSceneKnife();
        }
        return;
    }
    if (confirmKey) {
        if (sceneKnife_.points.size() >= 2) {
            (void)ConfirmSceneKnife(false);
        }
    }
}

std::string EditorWorkspace::SceneKnifeHudText() const {
    if (!sceneKnife_.active) {
        return {};
    }
    std::string status = std::string(Tr("裁切 (")) +
                         Shortcuts().Display(ShortcutAction::MeshEditKnife) +
                         Tr(")   切割点 ") + std::to_string(sceneKnife_.points.size());
    if (sceneKnife_.xray) {
        status += Tr("   X 射线：开");
    }
    status += Tr("   Enter/双击 确认 · 点击起点闭合 · Backspace 撤销 · Esc 取消 · "
                 "Shift 中点吸附 · Ctrl 关闭吸附 · V X射线");
    return status;
}

Rect EditorWorkspace::SceneKnifeHudRect(const Panel& panel) const {
    if (!sceneKnife_.active || sceneKnife_.panelId != panel.id) {
        return {};
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return {};
    }
    const std::string status = SceneKnifeHudText();
    const int hudPx = Px(13.0f);
    const float textWidth = fonts_.Measure(status, kMeshFaceRegular, hudPx);
    return {body.x + S(12.0f), body.bottom() - S(46.0f),
            std::min(textWidth + S(24.0f), std::max(S(40.0f), body.w - S(24.0f))),
            S(32.0f)};
}

void EditorWorkspace::DrawSceneKnifeOverlay(DrawList& drawList, const Panel& panel) {
    if (!sceneKnife_.active || sceneKnife_.panelId != panel.id) {
        return;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return;
    }
    drawList.SetScissor(body);
    const Color line{0x9C, 0xE8, 0x5A, 255};
    const Color glow{0x9C, 0xE8, 0x5A, 46};
    const Color rubber{0xFF, 0xFF, 0xFF, 210};
    const auto& points = sceneKnife_.points;
    for (size_t i = 0; i + 1 < points.size(); ++i) {
        drawList.AddLineGradient(points[i].screen, points[i + 1].screen, S(6.0f), glow, glow);
        drawList.AddLineGradient(points[i].screen, points[i + 1].screen,
                                 std::max(1.6f, S(2.0f)), line, line);
    }
    if (!points.empty() && body.contains(mouseX_, mouseY_)) {
        Vec2 end{mouseX_, mouseY_};
        if (sceneKnife_.hoverOnFirst) {
            end = points.front().screen;
        } else if (sceneKnife_.hoverValid) {
            end = sceneKnife_.hover.screen;
        }
        const Vec2 start = points.back().screen;
        if (std::fabs(start.x - end.x) + std::fabs(start.y - end.y) > 0.5f) {
            drawList.AddLineGradient(start, end, std::max(1.2f, S(1.5f)), rubber, rubber);
        }
    }
    const auto drawHandle = [&](const Vec2& p, float size, const Color& fill,
                                const Color& rim) {
        const Rect box{p.x - size * 0.5f, p.y - size * 0.5f, size, size};
        drawList.AddRect({box.x - 1.0f, box.y - 1.0f, box.w + 2.0f, box.h + 2.0f}, rim);
        drawList.AddRect(box, fill);
    };
    for (const SceneKnifePoint& point : points) {
        drawHandle(point.screen, std::max(5.0f, S(6.0f)), line,
                   Color{0x10, 0x18, 0x0C, 255});
    }
    if (!points.empty() && sceneKnife_.hoverOnFirst) {
        drawList.AddCircle(points.front().screen, S(10.0f), WithAlpha(line, 90), 24);
    }
    if (sceneKnife_.hoverValid && !sceneKnife_.hoverOnFirst) {
        drawHandle(sceneKnife_.hover.screen, std::max(5.0f, S(6.0f)),
                   Color{0xFF, 0xFF, 0xFF, 235}, line);
    }
    drawList.SetScissor(body);
}

void EditorWorkspace::DrawSceneKnifeHud(DrawList& drawList, const Panel& panel) {
    if (!sceneKnife_.active || sceneKnife_.panelId != panel.id) {
        return;
    }
    const Rect hud = SceneKnifeHudRect(panel);
    if (hud.w <= 1.0f || hud.h <= 1.0f) {
        return;
    }
    drawList.AddRoundedRect(hud, S(7.0f), Color{0x14, 0x1C, 0x10, 238});
    drawList.AddRoundedRectOutline(hud, S(7.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(Color{0x9C, 0xE8, 0x5A, 255}, 220));
    const int hudPx = Px(13.0f);
    drawList.AddTextEllipsized(fonts_, hud.x + S(12.0f),
                               BaselineInRect(hud, kMeshFaceRegular, hudPx),
                               SceneKnifeHudText(), kMeshFaceRegular, hudPx,
                               Color{0xF2, 0xFA, 0xEC, 255}, hud.w - S(24.0f));
}

// ---------------------------------------------------------------------------
// Blender-style Connect Vertex Path (J)
//
// Two selected vertices are connected by an edge; when they do not share a
// face the straight line between them splits the faces it crosses, exactly
// like a two-point knife cut (independent of occlusion). With more vertices
// the click order is followed; when every consecutive pair is already
// connected the path is closed, like Blender's operator.
// ---------------------------------------------------------------------------

bool EditorWorkspace::TryStartSceneConnectVertexPath(const UiInput& input) {
    if (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle) {
        return false;
    }
    if (input.ctrl || input.alt) {
        return false;
    }
    if (!MatchesShortcut(input, ShortcutAction::MeshEditConnectVertexPath)) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded || !panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(*panel);
    if (!body.contains(mouseX_, mouseY_)) {
        return false;
    }
    return ConnectSceneMeshVertexPath(*panel);
}

bool EditorWorkspace::TryStartSceneProjectionCut(const UiInput& input) {
    if (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle ||
        input.ctrl || input.alt) {
        return false;
    }
    if (!MatchesShortcut(input, ShortcutAction::MeshEditKnifeProject)) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded || !panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    if (!SceneMeshViewportBody(*panel).contains(mouseX_, mouseY_)) {
        return false;
    }
    (void)ApplySceneProjectionCut(panel->id);
    return true;
}

bool EditorWorkspace::ConnectSceneMeshVertexPath(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode ||
        state.editSelectMode != SceneMeshSelectMode::Vertex) {
        return false;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const size_t vertexCount = object->mesh->vertices.size();
    std::vector<int> ordered;
    if (state.editSelected.size() == 2) {
        for (int index : state.editSelected) {
            if (index >= 0 && static_cast<size_t>(index) < vertexCount) {
                ordered.push_back(index);
            }
        }
    } else if (state.editSelected.size() > 2) {
        if (state.editSelectOrder.size() != state.editSelected.size()) {
            return false; // no usable selection order (Blender reports the same)
        }
        for (int index : state.editSelectOrder) {
            if (index < 0 || static_cast<size_t>(index) >= vertexCount ||
                state.editSelected.count(index) == 0) {
                return false;
            }
            ordered.push_back(index);
        }
    }
    if (ordered.size() < 2) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    const MeshEditCamera camera = BuildMeshEditCamera(panel.view, body);
    const Mat4 world = state.doc.WorldMatrix(object->id);
    SceneObject working = *object;

    const auto hasEdge = [](const SceneMesh& mesh, uint32_t a, uint32_t b) {
        if (a == b) {
            return true;
        }
        const uint64_t key = MeshEdgeKey(a, b);
        const std::vector<SceneMeshEdge> edges = SceneMeshEdges(mesh);
        for (const SceneMeshEdge& edge : edges) {
            if (MeshEdgeKey(edge.a, edge.b) == key) {
                return true;
            }
        }
        return false;
    };
    const auto isWireVertex = [](const SceneMesh& mesh, uint32_t vertex) {
        for (const std::vector<uint32_t>& polygon : mesh.polygons) {
            for (uint32_t corner : polygon) {
                if (corner == vertex) {
                    return false;
                }
            }
        }
        return true;
    };
    bool anyWire = false;
    for (int index : ordered) {
        if (isWireVertex(*working.mesh, static_cast<uint32_t>(index))) {
            anyWire = true;
        }
    }
    MeshKnifeCutView view;
    view.occlude = false;
    std::set<int> selection;
    int changed = 0;
    const auto connectPair = [&](uint32_t a, uint32_t b) -> bool {
        if (a == b) {
            return false;
        }
        if (hasEdge(*working.mesh, a, b)) {
            selection.insert(static_cast<int>(a));
            selection.insert(static_cast<int>(b));
            return false;
        }
        if (anyWire) {
            working.mesh->wireEdges.push_back({std::min(a, b), std::max(a, b)});
            selection.insert(static_cast<int>(a));
            selection.insert(static_cast<int>(b));
            return true;
        }
        // Both vertices on the same face: split that face (and every other
        // shared face) directly along the chord, like Blender's connect-pair
        // operator. This never cuts unrelated hidden faces.
        std::vector<size_t> sharedFaces;
        for (size_t p = 0; p < working.mesh->polygons.size(); ++p) {
            const std::vector<uint32_t>& poly = working.mesh->polygons[p];
            bool hasA = false;
            bool hasB = false;
            for (uint32_t corner : poly) {
                hasA = hasA || corner == a;
                hasB = hasB || corner == b;
            }
            if (hasA && hasB) {
                sharedFaces.push_back(p);
            }
        }
        if (!sharedFaces.empty()) {
            bool changedHere = false;
            for (size_t p : sharedFaces) {
                const std::vector<int> owners = BuildFaceRendererOwners(working);
                const int owner = p < owners.size() ? owners[p] : 0;
                const size_t newIndex = SplitMeshPolygonAlongChord(*working.mesh, p, a, b);
                if (newIndex == std::numeric_limits<size_t>::max()) {
                    continue;
                }
                MeshAssignNewPolygonToRenderer(working.meshRenderers, owner,
                                               static_cast<uint32_t>(newIndex));
                selection.insert(static_cast<int>(a));
                selection.insert(static_cast<int>(b));
                changedHere = true;
            }
            return changedHere;
        }
        std::vector<SceneKnifePoint> points(2);
        points[0].onVertex = true;
        points[0].vertex = a;
        points[0].local = working.mesh->vertices[a];
        points[1].onVertex = true;
        points[1].vertex = b;
        points[1].local = working.mesh->vertices[b];
        MeshKnifeBuild built = BuildMeshKnife(working, points, false,
                                              SceneMeshSelectMode::Vertex, camera, world, view);
        if (!built.ok) {
            return false;
        }
        *working.mesh = std::move(built.mesh);
        working.meshRenderers = std::move(built.renderers);
        selection.insert(built.selection.begin(), built.selection.end());
        return true;
    };
    for (size_t i = 0; i + 1 < ordered.size(); ++i) {
        if (connectPair(static_cast<uint32_t>(ordered[i]),
                        static_cast<uint32_t>(ordered[i + 1]))) {
            ++changed;
        }
    }
    if (changed == 0) {
        // Existing loops: close the selection, like Blender.
        if (connectPair(static_cast<uint32_t>(ordered.back()),
                        static_cast<uint32_t>(ordered.front()))) {
            ++changed;
        }
    }
    if (changed == 0) {
        return false;
    }
    *object->mesh = std::move(*working.mesh);
    object->meshRenderers = std::move(working.meshRenderers);
    state.editSelected = std::move(selection);
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.dirty = true;
    RefreshSceneTitle(panel);
    CommitSceneHistory(panel, "连接顶点");
    NormalizeSceneMeshEditState(panel);
    return true;
}

// ---------------------------------------------------------------------------
// Delete menu for Edge / Face selections: 删除 (the original delete) or
// 融并边 / 融并面 (Blender's Dissolve Edges / Dissolve Faces).
// ---------------------------------------------------------------------------

bool EditorWorkspace::OpenSceneMeshDeleteMenu(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode || state.editSelected.empty() ||
        state.editSelectMode == SceneMeshSelectMode::Vertex) {
        return false;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    if (sceneSeparateMenu_.open) {
        CloseSceneMeshSeparateMenu();
    }
    SceneDeleteMenuState menu;
    menu.open = true;
    menu.panelId = panel.id;
    menu.mode = state.editSelectMode;
    const float width = S(176.0f);
    const float itemHeight = S(30.0f);
    const float padding = S(4.0f);
    const float height = itemHeight * 2.0f + padding * 2.0f;
    float x = mouseX_ + S(6.0f);
    float y = mouseY_ + S(6.0f);
    x = std::clamp(x, body.x + S(4.0f),
                   std::max(body.x + S(4.0f), body.right() - width - S(4.0f)));
    y = std::clamp(y, body.y + S(4.0f),
                   std::max(body.y + S(4.0f), body.bottom() - height - S(4.0f)));
    menu.rect = {x, y, width, height};
    menu.items[0] = {x + padding, y + padding, width - padding * 2.0f, itemHeight};
    menu.items[1] = {x + padding, y + padding + itemHeight, width - padding * 2.0f,
                     itemHeight};
    menu.hoverItem = -1;
    sceneDeleteMenu_ = menu;
    return true;
}

void EditorWorkspace::CloseSceneMeshDeleteMenu() {
    sceneDeleteMenu_ = SceneDeleteMenuState{};
}

Rect EditorWorkspace::SceneDeleteMenuItemRect(const Panel& panel, int index) const {
    if (!sceneDeleteMenu_.open || sceneDeleteMenu_.panelId != panel.id || index < 0 ||
        index > 1) {
        return {};
    }
    return sceneDeleteMenu_.items[index];
}

Rect EditorWorkspace::SceneMeshDeleteMenuItemRect(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    return SceneDeleteMenuItemRect(*panel, index);
}

std::string EditorWorkspace::SceneMeshDeleteMenuItemLabel(int panelId, int index) const {
    if (!sceneDeleteMenu_.open || sceneDeleteMenu_.panelId != panelId) {
        return {};
    }
    if (index == 0) {
        return "删除";
    }
    if (index == 1) {
        return sceneDeleteMenu_.mode == SceneMeshSelectMode::Edge ? "融并边" : "融并面";
    }
    return {};
}

bool EditorWorkspace::ApplySceneMeshDeleteMenuItem(Panel& panel, int index) {
    if (index == 0) {
        return DeleteSceneMeshEditSelection(panel);
    }
    if (index == 1) {
        return DissolveSceneMeshEditSelection(panel);
    }
    return false;
}

void EditorWorkspace::UpdateSceneDeleteMenuInput(const UiInput& input) {
    Panel* panel = FindPanel(sceneDeleteMenu_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode) {
        CloseSceneMeshDeleteMenu();
        return;
    }
    SceneUiState& state = panel->scene;
    if (state.editSelectMode != sceneDeleteMenu_.mode || state.editSelected.empty()) {
        CloseSceneMeshDeleteMenu();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseSceneMeshDeleteMenu();
        return;
    }
    sceneDeleteMenu_.hoverItem = -1;
    for (int i = 0; i < 2; ++i) {
        if (sceneDeleteMenu_.items[i].contains(input.mouseX, input.mouseY)) {
            sceneDeleteMenu_.hoverItem = i;
        }
    }
    if (input.mousePressedRight) {
        CloseSceneMeshDeleteMenu();
        return;
    }
    if (input.mousePressed) {
        if (sceneDeleteMenu_.hoverItem >= 0) {
            const int item = sceneDeleteMenu_.hoverItem;
            CloseSceneMeshDeleteMenu();
            (void)ApplySceneMeshDeleteMenuItem(*panel, item);
        } else {
            CloseSceneMeshDeleteMenu();
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        const int item = sceneDeleteMenu_.hoverItem >= 0 ? sceneDeleteMenu_.hoverItem : 0;
        CloseSceneMeshDeleteMenu();
        (void)ApplySceneMeshDeleteMenuItem(*panel, item);
    }
}

// ---------------------------------------------------------------------------
// Split menu (P): Selected / By Material / By Loose Parts.
// ---------------------------------------------------------------------------

namespace {

struct SceneSeparatePart {
    SceneMesh mesh;
    std::vector<SceneMeshRenderer> renderers;
};

// Builds a compact mesh from a subset of the source polygons / wires plus
// optional extra vertices, cloning only the requested renderer slots and
// assigning every included face explicitly to its owner.
SceneSeparatePart ExtractSceneSeparatePart(
    const SceneMesh& sourceMesh, const std::vector<SceneMeshRenderer>& sourceRenderers,
    const std::vector<int>& faceOwners, const std::vector<uint32_t>& polygons,
    const std::vector<SceneMeshEdge>& wires, const std::vector<uint32_t>& extraVertices,
    const std::vector<int>& rendererIndices) {
    SceneSeparatePart part;
    part.mesh.smoothShading = sourceMesh.smoothShading;
    part.mesh.autoSmoothAngle = sourceMesh.autoSmoothAngle;
    std::vector<int> vertexMap(sourceMesh.vertices.size(), -1);
    const auto useVertex = [&](uint32_t oldIndex) -> uint32_t {
        int& mapped = vertexMap[oldIndex];
        if (mapped < 0) {
            mapped = static_cast<int>(part.mesh.vertices.size());
            part.mesh.vertices.push_back(sourceMesh.vertices[oldIndex]);
        }
        return static_cast<uint32_t>(mapped);
    };
    for (uint32_t polygonIndex : polygons) {
        if (polygonIndex >= sourceMesh.polygons.size()) {
            continue;
        }
        const std::vector<uint32_t>& polygon = sourceMesh.polygons[polygonIndex];
        std::vector<uint32_t> remapped;
        remapped.reserve(polygon.size());
        for (uint32_t corner : polygon) {
            if (corner >= sourceMesh.vertices.size()) {
                remapped.clear();
                break;
            }
            remapped.push_back(useVertex(corner));
        }
        if (remapped.empty()) {
            continue;
        }
        part.mesh.polygons.push_back(remapped);
        if (polygonIndex < sourceMesh.polygonUVs.size() &&
            sourceMesh.polygonUVs[polygonIndex].size() == polygon.size()) {
            part.mesh.polygonUVs.push_back(sourceMesh.polygonUVs[polygonIndex]);
        } else {
            part.mesh.polygonUVs.push_back(
                SceneMeshDefaultFaceUVs(part.mesh.vertices, remapped));
        }
    }
    for (const SceneMeshEdge& wire : wires) {
        if (wire.a >= sourceMesh.vertices.size() || wire.b >= sourceMesh.vertices.size() ||
            wire.a == wire.b) {
            continue;
        }
        part.mesh.wireEdges.push_back({useVertex(wire.a), useVertex(wire.b)});
    }
    for (uint32_t vertexIndex : extraVertices) {
        if (vertexIndex < sourceMesh.vertices.size()) {
            (void)useVertex(vertexIndex);
        }
    }
    for (int rendererIndex : rendererIndices) {
        if (rendererIndex < 0 ||
            static_cast<size_t>(rendererIndex) >= sourceRenderers.size()) {
            continue;
        }
        SceneMeshRenderer clone = sourceRenderers[static_cast<size_t>(rendererIndex)];
        clone.faces.clear();
        part.renderers.push_back(std::move(clone));
    }
    // Assign renderer faces from the compacted polygon list (skipped invalid
    // polygons shift indices, so map old->new explicitly).
    if (!part.renderers.empty()) {
        std::vector<int> oldToNew(sourceMesh.polygons.size(), -1);
        size_t next = 0;
        for (uint32_t polygonIndex : polygons) {
            if (polygonIndex >= sourceMesh.polygons.size()) {
                continue;
            }
            const std::vector<uint32_t>& polygon = sourceMesh.polygons[polygonIndex];
            bool valid = !polygon.empty();
            for (uint32_t corner : polygon) {
                if (corner >= sourceMesh.vertices.size()) {
                    valid = false;
                    break;
                }
            }
            if (!valid) {
                continue;
            }
            oldToNew[polygonIndex] = static_cast<int>(next++);
        }
        for (size_t r = 0; r < part.renderers.size(); ++r) {
            const int sourceIndex = rendererIndices[r];
            for (uint32_t polygonIndex : polygons) {
                if (polygonIndex >= oldToNew.size() || oldToNew[polygonIndex] < 0) {
                    continue;
                }
                const int owner = polygonIndex < faceOwners.size()
                                      ? faceOwners[polygonIndex]
                                      : (sourceRenderers.empty() ? -1 : 0);
                if (owner == sourceIndex) {
                    part.renderers[r].faces.push_back(
                        static_cast<uint32_t>(oldToNew[polygonIndex]));
                }
            }
        }
    }
    return part;
}

std::vector<int> SeparateUsedRendererIndices(const std::vector<int>& faceOwners,
                                             const std::vector<uint32_t>& polygons,
                                             size_t rendererCount) {
    std::vector<int> indices;
    if (rendererCount == 0) {
        return indices;
    }
    for (uint32_t polygonIndex : polygons) {
        int owner = 0;
        if (polygonIndex < faceOwners.size() && faceOwners[polygonIndex] >= 0 &&
            static_cast<size_t>(faceOwners[polygonIndex]) < rendererCount) {
            owner = faceOwners[polygonIndex];
        }
        if (std::find(indices.begin(), indices.end(), owner) == indices.end()) {
            indices.push_back(owner);
        }
    }
    if (indices.empty()) {
        indices.push_back(0);
    }
    std::sort(indices.begin(), indices.end());
    return indices;
}

} // namespace

bool EditorWorkspace::OpenSceneMeshSeparateMenu(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode) {
        return false;
    }
    const SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value() ||
        (object->mesh->vertices.empty() && object->mesh->polygons.empty() &&
         object->mesh->wireEdges.empty())) {
        return false;
    }
    const Rect body = SceneMeshViewportBody(panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return false;
    }
    if (sceneDeleteMenu_.open) {
        CloseSceneMeshDeleteMenu();
    }
    SceneSeparateMenuState menu;
    menu.open = true;
    menu.panelId = panel.id;
    const float width = S(192.0f);
    const float itemHeight = S(30.0f);
    const float padding = S(4.0f);
    const float height = itemHeight * 3.0f + padding * 2.0f;
    float x = mouseX_ + S(6.0f);
    float y = mouseY_ + S(6.0f);
    x = std::clamp(x, body.x + S(4.0f),
                   std::max(body.x + S(4.0f), body.right() - width - S(4.0f)));
    y = std::clamp(y, body.y + S(4.0f),
                   std::max(body.y + S(4.0f), body.bottom() - height - S(4.0f)));
    menu.rect = {x, y, width, height};
    for (int i = 0; i < 3; ++i) {
        menu.items[i] = {x + padding, y + padding + itemHeight * i,
                         width - padding * 2.0f, itemHeight};
    }
    menu.hoverItem = -1;
    sceneSeparateMenu_ = menu;
    return true;
}

void EditorWorkspace::CloseSceneMeshSeparateMenu() {
    sceneSeparateMenu_ = SceneSeparateMenuState{};
}

Rect EditorWorkspace::SceneSeparateMenuItemRect(const Panel& panel, int index) const {
    if (!sceneSeparateMenu_.open || sceneSeparateMenu_.panelId != panel.id || index < 0 ||
        index > 2) {
        return {};
    }
    return sceneSeparateMenu_.items[index];
}

Rect EditorWorkspace::SceneMeshSeparateMenuItemRect(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    return SceneSeparateMenuItemRect(*panel, index);
}

std::string EditorWorkspace::SceneMeshSeparateMenuItemLabel(int panelId, int index) const {
    if (!sceneSeparateMenu_.open || sceneSeparateMenu_.panelId != panelId) {
        return {};
    }
    switch (index) {
    case 0:
        return "选中项";
    case 1:
        return "按材质";
    case 2:
        return "按松散块";
    default:
        return {};
    }
}

bool EditorWorkspace::ApplySceneMeshSeparateMenuItem(Panel& panel, int index) {
    if (index < 0 || index > 2) {
        return false;
    }
    return SeparateSceneMeshEditSelection(panel, index);
}

void EditorWorkspace::UpdateSceneMeshSeparateMenuInput(const UiInput& input) {
    Panel* panel = FindPanel(sceneSeparateMenu_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        !panel->scene.editMode || panel->scene.materialMode) {
        CloseSceneMeshSeparateMenu();
        return;
    }
    const SceneObject* object = panel->scene.doc.FindObject(panel->scene.editObjectId);
    if (!object || !object->mesh.has_value()) {
        CloseSceneMeshSeparateMenu();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseSceneMeshSeparateMenu();
        return;
    }
    sceneSeparateMenu_.hoverItem = -1;
    for (int i = 0; i < 3; ++i) {
        if (sceneSeparateMenu_.items[i].contains(input.mouseX, input.mouseY)) {
            sceneSeparateMenu_.hoverItem = i;
        }
    }
    if (input.mousePressedRight) {
        CloseSceneMeshSeparateMenu();
        return;
    }
    if (input.mousePressed) {
        if (sceneSeparateMenu_.hoverItem >= 0) {
            const int item = sceneSeparateMenu_.hoverItem;
            CloseSceneMeshSeparateMenu();
            (void)ApplySceneMeshSeparateMenuItem(*panel, item);
        } else {
            CloseSceneMeshSeparateMenu();
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        const int item = sceneSeparateMenu_.hoverItem >= 0 ? sceneSeparateMenu_.hoverItem : 0;
        CloseSceneMeshSeparateMenu();
        (void)ApplySceneMeshSeparateMenuItem(*panel, item);
    }
}

void EditorWorkspace::DrawSceneMeshSeparateMenu(DrawList& drawList, const Panel& panel) {
    if (!sceneSeparateMenu_.open || sceneSeparateMenu_.panelId != panel.id) {
        return;
    }
    const Rect rect = sceneSeparateMenu_.rect;
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    drawList.AddRect({rect.x + S(2.0f), rect.y + S(4.0f), rect.w, rect.h},
                     Color{0, 0, 0, 70});
    drawList.AddRoundedRect(rect, S(7.0f), Color{0x1F, 0x1B, 0x18, 250});
    drawList.AddRoundedRectOutline(rect, S(7.0f), std::max(1.0f, S(1.0f)),
                                   Color{0x8A, 0x59, 0x30, 235});
    static const char* const kLabels[3] = {"选中项", "按材质", "按松散块"};
    static const char* const kHints[3] = {"Selected", "By Material", "By Loose Parts"};
    const int labelPx = Px(12.5f);
    for (int i = 0; i < 3; ++i) {
        const Rect item = sceneSeparateMenu_.items[i];
        const bool hovered = sceneSeparateMenu_.hoverItem == i;
        if (hovered) {
            drawList.AddRoundedRect(item, S(5.0f), Color{0xE8, 0x82, 0x22, 255});
        }
        const Color color = hovered ? Color{255, 255, 255, 255}
                                    : Color{0xF4, 0xEA, 0xDF, 248};
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kMeshFaceBold, labelPx), kLabels[i],
                         kMeshFaceBold, labelPx, color);
        const int hintPx = Px(10.0f);
        const float hintWidth = fonts_.Measure(kHints[i], kMeshFaceRegular, hintPx);
        if (hintWidth < item.w - S(84.0f)) {
            drawList.AddText(fonts_, item.right() - S(10.0f) - hintWidth,
                             BaselineInRect(item, kMeshFaceRegular, hintPx), kHints[i],
                             kMeshFaceRegular, hintPx, WithAlpha(color, 150));
        }
    }
}

bool EditorWorkspace::SeparateSceneMeshEditSelection(Panel& panel, int mode) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode || mode < 0 || mode > 2) {
        return false;
    }
    const SceneObject* liveObject = state.doc.FindObject(state.editObjectId);
    if (!liveObject || !liveObject->mesh.has_value()) {
        return false;
    }
    const SceneObject original = *liveObject;
    SceneMesh sourceMesh = *original.mesh;
    SceneMeshEnsureUVs(sourceMesh);
    const size_t polygonCount = sourceMesh.polygons.size();
    const size_t wireCount = sourceMesh.wireEdges.size();
    SceneObject ownerCarrier = original;
    ownerCarrier.mesh = sourceMesh;
    std::vector<int> faceOwners = BuildFaceRendererOwners(ownerCarrier);
    if (faceOwners.size() < polygonCount) {
        faceOwners.resize(polygonCount, 0);
    }
    const size_t rendererCount = original.meshRenderers.size();

    struct SplitPart {
        std::vector<uint32_t> polygons;
        std::vector<SceneMeshEdge> wires;
        std::vector<uint32_t> extraVertices;
        std::vector<int> rendererIndices;
    };
    SplitPart sourcePart;
    std::vector<SplitPart> newParts;

    if (mode == 0) {
        // Selected elements.
        if (state.editSelected.empty()) {
            return false;
        }
        std::set<uint32_t> movedPolygons;
        std::set<uint32_t> movedWires;
        std::vector<uint32_t> movedExtras;
        if (state.editSelectMode == SceneMeshSelectMode::Face) {
            for (int index : state.editSelected) {
                if (index >= 0 && static_cast<size_t>(index) < polygonCount) {
                    movedPolygons.insert(static_cast<uint32_t>(index));
                }
            }
        } else if (state.editSelectMode == SceneMeshSelectMode::Vertex) {
            std::set<uint32_t> selectedVertices;
            for (int index : state.editSelected) {
                if (index >= 0 &&
                    static_cast<size_t>(index) < sourceMesh.vertices.size()) {
                    selectedVertices.insert(static_cast<uint32_t>(index));
                    movedExtras.push_back(static_cast<uint32_t>(index));
                }
            }
            if (selectedVertices.empty()) {
                return false;
            }
            for (size_t p = 0; p < polygonCount; ++p) {
                const std::vector<uint32_t>& poly = sourceMesh.polygons[p];
                bool allSelected = !poly.empty();
                for (uint32_t corner : poly) {
                    if (selectedVertices.count(corner) == 0) {
                        allSelected = false;
                        break;
                    }
                }
                if (allSelected) {
                    movedPolygons.insert(static_cast<uint32_t>(p));
                }
            }
            for (size_t w = 0; w < wireCount; ++w) {
                const SceneMeshEdge& wire = sourceMesh.wireEdges[w];
                if (selectedVertices.count(wire.a) > 0 &&
                    selectedVertices.count(wire.b) > 0) {
                    movedWires.insert(static_cast<uint32_t>(w));
                }
            }
        } else {
            // Edge mode: selected wire edges plus faces whose entire border is
            // selected (e.g. all four edges of a cube face).
            const std::vector<SceneMeshEdge> edges = SceneMeshEdges(sourceMesh);
            std::set<uint64_t> selectedKeys;
            for (int index : state.editSelected) {
                if (index >= 0 && static_cast<size_t>(index) < edges.size()) {
                    selectedKeys.insert(MeshEdgeKey(edges[static_cast<size_t>(index)].a,
                                                    edges[static_cast<size_t>(index)].b));
                }
            }
            if (selectedKeys.empty()) {
                return false;
            }
            for (size_t p = 0; p < polygonCount; ++p) {
                const std::vector<uint32_t>& poly = sourceMesh.polygons[p];
                if (poly.size() < 3) {
                    continue;
                }
                bool allEdges = true;
                for (size_t i = 0; i < poly.size(); ++i) {
                    if (selectedKeys.count(
                            MeshEdgeKey(poly[i], poly[(i + 1) % poly.size()])) == 0) {
                        allEdges = false;
                        break;
                    }
                }
                if (allEdges) {
                    movedPolygons.insert(static_cast<uint32_t>(p));
                }
            }
            for (size_t w = 0; w < wireCount; ++w) {
                const SceneMeshEdge& wire = sourceMesh.wireEdges[w];
                if (selectedKeys.count(MeshEdgeKey(wire.a, wire.b)) > 0) {
                    movedWires.insert(static_cast<uint32_t>(w));
                }
            }
        }
        if (movedPolygons.empty() && movedWires.empty() && movedExtras.empty()) {
            return false;
        }
        for (uint32_t p = 0; p < polygonCount; ++p) {
            if (movedPolygons.count(p) == 0) {
                sourcePart.polygons.push_back(p);
            }
        }
        for (size_t w = 0; w < wireCount; ++w) {
            if (movedWires.count(static_cast<uint32_t>(w)) == 0) {
                sourcePart.wires.push_back(sourceMesh.wireEdges[w]);
            }
        }
        SplitPart moved;
        moved.polygons.assign(movedPolygons.begin(), movedPolygons.end());
        for (uint32_t w : movedWires) {
            moved.wires.push_back(sourceMesh.wireEdges[w]);
        }
        moved.extraVertices = std::move(movedExtras);
        moved.rendererIndices =
            SeparateUsedRendererIndices(faceOwners, moved.polygons, rendererCount);
        newParts.push_back(std::move(moved));
        for (size_t r = 0; r < rendererCount; ++r) {
            sourcePart.rendererIndices.push_back(static_cast<int>(r));
        }
        if (rendererCount == 0) {
            sourcePart.rendererIndices.push_back(0);
        }
    } else if (mode == 1) {
        // By Material: one object per renderer / material slot with faces.
        std::map<int, std::vector<uint32_t>> groups;
        std::vector<int> ownerOrder;
        for (size_t p = 0; p < polygonCount; ++p) {
            const int owner = static_cast<size_t>(p) < faceOwners.size()
                                  ? faceOwners[p]
                                  : 0;
            if (groups.find(owner) == groups.end()) {
                ownerOrder.push_back(owner);
            }
            groups[owner].push_back(static_cast<uint32_t>(p));
        }
        if (groups.size() < 2) {
            return false;
        }
        const int primary = ownerOrder.front();
        sourcePart.polygons = groups[primary];
        sourcePart.wires = sourceMesh.wireEdges;
        sourcePart.rendererIndices.push_back(primary);
        for (size_t i = 1; i < ownerOrder.size(); ++i) {
            SplitPart part;
            const int owner = ownerOrder[i];
            part.polygons = groups[owner];
            part.rendererIndices.push_back(owner);
            newParts.push_back(std::move(part));
        }
    } else {
        // By Loose Parts: connected components over shared vertices.
        const size_t vertexCount = sourceMesh.vertices.size();
        if (vertexCount == 0) {
            return false;
        }
        std::vector<uint32_t> parent(vertexCount);
        for (size_t i = 0; i < vertexCount; ++i) {
            parent[i] = static_cast<uint32_t>(i);
        }
        const auto findRoot = [&](uint32_t v) {
            uint32_t root = v;
            while (parent[root] != root) {
                root = parent[root];
            }
            while (parent[v] != root) {
                const uint32_t next = parent[v];
                parent[v] = root;
                v = next;
            }
            return root;
        };
        const auto unite = [&](uint32_t a, uint32_t b) {
            if (a >= vertexCount || b >= vertexCount) {
                return;
            }
            const uint32_t ra = findRoot(a);
            const uint32_t rb = findRoot(b);
            if (ra != rb) {
                parent[rb] = ra;
            }
        };
        for (const std::vector<uint32_t>& poly : sourceMesh.polygons) {
            for (uint32_t corner : poly) {
                if (corner < vertexCount && !poly.empty()) {
                    unite(poly.front(), corner);
                }
            }
        }
        for (const SceneMeshEdge& wire : sourceMesh.wireEdges) {
            unite(wire.a, wire.b);
        }
        std::map<uint32_t, SplitPart> components;
        for (size_t p = 0; p < polygonCount; ++p) {
            if (sourceMesh.polygons[p].empty()) {
                continue;
            }
            const uint32_t corner = sourceMesh.polygons[p].front();
            if (corner >= vertexCount) {
                continue;
            }
            components[findRoot(corner)].polygons.push_back(static_cast<uint32_t>(p));
        }
        for (const SceneMeshEdge& wire : sourceMesh.wireEdges) {
            if (wire.a >= vertexCount) {
                continue;
            }
            components[findRoot(wire.a)].wires.push_back(wire);
        }
        for (uint32_t v = 0; v < vertexCount; ++v) {
            components[findRoot(v)].extraVertices.push_back(v);
        }
        if (components.size() < 2) {
            return false;
        }
        // Keep the largest component (polygon count, then wire count, then
        // vertex count) as the original object.
        uint32_t primaryRoot = components.begin()->first;
        size_t bestScore = 0;
        for (const auto& entry : components) {
            const SplitPart& part = entry.second;
            const size_t score = part.polygons.size() * 1000000u +
                                 part.wires.size() * 1000u +
                                 std::min<size_t>(part.extraVertices.size(), 999u);
            if (score > bestScore) {
                bestScore = score;
                primaryRoot = entry.first;
            }
        }
        sourcePart = components[primaryRoot];
        sourcePart.rendererIndices =
            SeparateUsedRendererIndices(faceOwners, sourcePart.polygons, rendererCount);
        for (size_t r = 0; r < rendererCount; ++r) {
            if (std::find(sourcePart.rendererIndices.begin(),
                          sourcePart.rendererIndices.end(),
                          static_cast<int>(r)) == sourcePart.rendererIndices.end()) {
                sourcePart.rendererIndices.push_back(static_cast<int>(r));
            }
        }
        std::sort(sourcePart.rendererIndices.begin(), sourcePart.rendererIndices.end());
        for (const auto& entry : components) {
            if (entry.first == primaryRoot) {
                continue;
            }
            SplitPart part = entry.second;
            part.rendererIndices =
                SeparateUsedRendererIndices(faceOwners, part.polygons, rendererCount);
            newParts.push_back(std::move(part));
        }
    }

    if (newParts.empty()) {
        return false;
    }

    SceneSeparatePart sourceExtracted = ExtractSceneSeparatePart(
        sourceMesh, original.meshRenderers, faceOwners, sourcePart.polygons,
        sourcePart.wires, sourcePart.extraVertices, sourcePart.rendererIndices);
    if (sourceExtracted.renderers.empty()) {
        sourceExtracted.renderers.push_back(MakeDefaultSceneMeshRenderer());
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object) {
        return false;
    }
    *object->mesh = std::move(sourceExtracted.mesh);
    object->meshRenderers = std::move(sourceExtracted.renderers);

    std::vector<int> createdIds;
    for (const SplitPart& part : newParts) {
        SceneSeparatePart extracted = ExtractSceneSeparatePart(
            sourceMesh, original.meshRenderers, faceOwners, part.polygons, part.wires,
            part.extraVertices, part.rendererIndices);
        if (extracted.renderers.empty()) {
            extracted.renderers.push_back(MakeDefaultSceneMeshRenderer());
        }
        const int createdId = state.doc.AddMeshObject(
            original.collectionId, original.name, extracted.mesh, extracted.renderers);
        if (SceneObject* created = state.doc.FindObject(createdId)) {
            created->transform = original.transform;
            created->parentObjectId = original.parentObjectId;
            created->parentInverse = original.parentInverse;
            created->visible = original.visible;
            created->shapeKind = original.shapeKind;
        }
        createdIds.push_back(createdId);
    }

    for (int id : createdIds) {
        state.selected.insert(id);
    }
    state.editSelected.clear();
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.dirty = true;
    state.rowsDirty = true;
    RefreshSceneTitle(panel);
    RebuildOutlinerRows(panel);
    CommitSceneHistory(panel, "分离");
    NormalizeSceneMeshEditState(panel);
    return true;
}

void EditorWorkspace::DrawSceneMeshDeleteMenu(DrawList& drawList, const Panel& panel) {
    if (!sceneDeleteMenu_.open || sceneDeleteMenu_.panelId != panel.id) {
        return;
    }
    const Rect rect = sceneDeleteMenu_.rect;
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    drawList.AddRect({rect.x + S(2.0f), rect.y + S(4.0f), rect.w, rect.h},
                     Color{0, 0, 0, 70});
    drawList.AddRoundedRect(rect, S(7.0f), Color{0x1F, 0x1B, 0x18, 250});
    drawList.AddRoundedRectOutline(rect, S(7.0f), std::max(1.0f, S(1.0f)),
                                   Color{0x8A, 0x59, 0x30, 235});
    const int labelPx = Px(12.5f);
    for (int i = 0; i < 2; ++i) {
        const Rect item = sceneDeleteMenu_.items[i];
        const bool hovered = sceneDeleteMenu_.hoverItem == i;
        if (hovered) {
            drawList.AddRoundedRect(item, S(5.0f), Color{0xE8, 0x82, 0x22, 255});
        }
        const std::string label =
            i == 0 ? "删除"
                   : (sceneDeleteMenu_.mode == SceneMeshSelectMode::Edge ? "融并边"
                                                                         : "融并面");
        const Color color = hovered ? Color{255, 255, 255, 255}
                                    : Color{0xF4, 0xEA, 0xDF, 248};
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kMeshFaceBold, labelPx), label, kMeshFaceBold,
                         labelPx, color);
        const char* hint = i == 0
                               ? "Delete"
                               : (sceneDeleteMenu_.mode == SceneMeshSelectMode::Edge
                                      ? "Dissolve Edges"
                                      : "Dissolve Faces");
        const int hintPx = Px(10.0f);
        const float hintWidth = fonts_.Measure(hint, kMeshFaceRegular, hintPx);
        if (hintWidth < item.w - S(80.0f)) {
            drawList.AddText(fonts_, item.right() - S(10.0f) - hintWidth,
                             BaselineInRect(item, kMeshFaceRegular, hintPx), hint,
                             kMeshFaceRegular, hintPx, WithAlpha(color, 150));
        }
    }
}

bool EditorWorkspace::DissolveSceneMeshEditSelection(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.editMode || state.materialMode || state.editSelected.empty()) {
        return false;
    }
    SceneObject* object = state.doc.FindObject(state.editObjectId);
    if (!object || !object->mesh.has_value()) {
        return false;
    }
    MeshDissolveBuild built;
    std::string label;
    if (state.editSelectMode == SceneMeshSelectMode::Edge) {
        built = BuildMeshDissolveEdges(*object, state.editSelected);
        label = "融并边";
        if (built.ok) {
            // In Edge select mode the boundary edges of the merged face(s)
            // become the selection, like Blender's face-to-edge flush.
            std::set<uint64_t> keys;
            for (int face : built.mergedFaces) {
                if (face < 0 ||
                    static_cast<size_t>(face) >= built.mesh.polygons.size()) {
                    continue;
                }
                const std::vector<uint32_t>& poly =
                    built.mesh.polygons[static_cast<size_t>(face)];
                for (size_t i = 0; i < poly.size(); ++i) {
                    keys.insert(MeshEdgeKey(poly[i], poly[(i + 1) % poly.size()]));
                }
            }
            std::set<int> edgeSelection;
            const std::vector<SceneMeshEdge> edges = SceneMeshEdges(built.mesh);
            for (size_t i = 0; i < edges.size(); ++i) {
                if (keys.count(MeshEdgeKey(edges[i].a, edges[i].b)) > 0) {
                    edgeSelection.insert(static_cast<int>(i));
                }
            }
            built.mergedFaces = std::move(edgeSelection);
        }
    } else if (state.editSelectMode == SceneMeshSelectMode::Face) {
        built = BuildMeshDissolveFaces(*object, state.editSelected);
        label = "融并面";
    } else {
        return false;
    }
    if (!built.ok) {
        return false;
    }
    *object->mesh = std::move(built.mesh);
    object->meshRenderers = std::move(built.renderers);
    state.editSelected = std::move(built.mergedFaces);
    state.editSelectOrder.clear();
    state.editHover = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.dirty = true;
    RefreshSceneTitle(panel);
    CommitSceneHistory(panel, label);
    NormalizeSceneMeshEditState(panel);
    return true;
}
