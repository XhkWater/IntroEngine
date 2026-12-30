// Hierarchical outliner rows, scrolling, and scene-object query helpers.
bool EditorWorkspace::OutlinerRowHasChildren(const Panel& panel, const OutlinerRow& row) const {
    if (row.collection) {
        return true;
    }
    return !panel.scene.doc.ChildObjectIds(row.id).empty();
}

void EditorWorkspace::AppendOutlinerObject(Panel& panel, int objectId, int depth) {
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(objectId);
    if (!object) {
        return;
    }
    std::vector<int> children = state.doc.ChildObjectIds(objectId);
    std::sort(children.begin(), children.end(), [&](int a, int b) {
        const SceneObject* oa = state.doc.FindObject(a);
        const SceneObject* ob = state.doc.FindObject(b);
        if (!oa || !ob) {
            return a < b;
        }
        return NameLess(oa->name, oa->id, ob->name, ob->id);
    });
    OutlinerRow row;
    row.collection = false;
    row.id = objectId;
    row.name = object->name;
    row.root = false;
    row.expandable = !children.empty();
    row.expanded = row.expandable && state.expanded.count(objectId) > 0;
    row.depth = depth;
    state.rows.push_back(std::move(row));
    if (state.rows.back().expanded) {
        for (int child : children) {
            AppendOutlinerObject(panel, child, depth + 1);
        }
    }
}

void EditorWorkspace::AppendOutlinerCollection(Panel& panel, int collectionId, int depth) {
    SceneUiState& state = panel.scene;
    const SceneCollection* collection = state.doc.FindCollection(collectionId);
    if (!collection) {
        return;
    }
    OutlinerRow row;
    row.collection = true;
    row.id = collectionId;
    row.name = collection->name;
    row.root = collectionId == state.doc.RootCollection();
    row.expandable = true;
    row.expanded = state.expanded.count(collectionId) > 0;
    row.depth = depth;
    state.rows.push_back(std::move(row));
    if (!state.rows.back().expanded) {
        return;
    }
    std::vector<int> childCollections = state.doc.ChildCollectionIds(collectionId);
    std::sort(childCollections.begin(), childCollections.end(), [&](int a, int b) {
        const SceneCollection* ca = state.doc.FindCollection(a);
        const SceneCollection* cb = state.doc.FindCollection(b);
        if (!ca || !cb) {
            return a < b;
        }
        return NameLess(ca->name, ca->id, cb->name, cb->id);
    });
    for (int child : childCollections) {
        AppendOutlinerCollection(panel, child, depth + 1);
    }
    std::vector<int> objects = state.doc.RootObjectIdsInCollection(collectionId);
    std::sort(objects.begin(), objects.end(), [&](int a, int b) {
        const SceneObject* oa = state.doc.FindObject(a);
        const SceneObject* ob = state.doc.FindObject(b);
        if (!oa || !ob) {
            return a < b;
        }
        return NameLess(oa->name, oa->id, ob->name, ob->id);
    });
    for (int objectId : objects) {
        AppendOutlinerObject(panel, objectId, depth + 1);
    }
}

void EditorWorkspace::RebuildOutlinerRows(Panel& panel) {
    SceneUiState& state = panel.scene;
    state.rows.clear();
    if (state.loaded) {
        AppendOutlinerCollection(panel, state.doc.RootCollection(), 0);
    }
    state.rowsDirty = false;
}

Rect EditorWorkspace::OutlinerHeaderRect(const Panel& panel) const {
    const Rect outliner = SceneOutlinerRect(panel);
    const float height = std::min(S(kOutlinerHeaderHeight), outliner.h);
    return {outliner.x, outliner.y, outliner.w, std::max(0.0f, height)};
}

Rect EditorWorkspace::OutlinerListRect(const Panel& panel) const {
    const Rect outliner = SceneOutlinerRect(panel);
    const Rect header = OutlinerHeaderRect(panel);
    return {outliner.x, header.bottom(), outliner.w,
            std::max(0.0f, outliner.bottom() - header.bottom())};
}

void EditorWorkspace::ClampOutlinerScroll(Panel& panel) {
    SceneUiState& state = panel.scene;
    const Rect list = OutlinerListRect(panel);
    const float content = S(kOutlinerRowHeight) * static_cast<float>(state.rows.size());
    const float maxScroll = std::max(0.0f, content - std::max(0.0f, list.h));
    state.scroll = std::clamp(state.scroll, 0.0f, maxScroll);
}

void EditorWorkspace::ScrollOutliner(Panel& panel, float delta) {
    panel.scene.scroll += delta;
    ClampOutlinerScroll(panel);
}

int EditorWorkspace::FindOutlinerRow(const Panel& panel, int id) const {
    const auto& rows = panel.scene.rows;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (rows[i].id == id) {
            return i;
        }
    }
    return -1;
}

Rect EditorWorkspace::OutlinerRowRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const auto& state = panel->scene;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return {};
    }
    const Rect list = OutlinerListRect(*panel);
    const float rowHeight = S(kOutlinerRowHeight);
    return {list.x, list.y + static_cast<float>(row) * rowHeight - state.scroll, list.w, rowHeight};
}

Rect EditorWorkspace::OutlinerChevronRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const auto& state = panel->scene;
    if (row < 0 || row >= static_cast<int>(state.rows.size()) || !state.rows[row].expandable) {
        return {};
    }
    const Rect rowRect = OutlinerRowRect(panelId, row);
    const float size = S(18.0f);
    const float x = rowRect.x + S(kOutlinerBaseIndent) +
                    static_cast<float>(state.rows[row].depth) * S(kOutlinerIndent) - S(2.0f);
    return {x, rowRect.y + (rowRect.h - size) * 0.5f, size, size};
}

int EditorWorkspace::OutlinerRowAt(const Panel& panel, float x, float y) const {
    const SceneUiState& state = panel.scene;
    if (!state.loaded || state.rows.empty()) {
        return -1;
    }
    const Rect list = OutlinerListRect(panel);
    if (!list.contains(x, y)) {
        return -1;
    }
    const float rowHeight = S(kOutlinerRowHeight);
    if (rowHeight <= 0.0f) {
        return -1;
    }
    const float localY = y - list.y + state.scroll;
    if (localY < 0.0f) {
        return -1;
    }
    const int row = static_cast<int>(std::floor(localY / rowHeight));
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return -1;
    }
    return row;
}

int EditorWorkspace::OutlinerRowCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return 0;
    }
    return static_cast<int>(panel->scene.rows.size());
}

int EditorWorkspace::OutlinerRowId(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        row < 0 || row >= static_cast<int>(panel->scene.rows.size())) {
        return -1;
    }
    return panel->scene.rows[row].id;
}

std::string EditorWorkspace::OutlinerRowName(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        row < 0 || row >= static_cast<int>(panel->scene.rows.size())) {
        return {};
    }
    return panel->scene.rows[row].name;
}

bool EditorWorkspace::OutlinerRowIsCollection(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        row < 0 || row >= static_cast<int>(panel->scene.rows.size())) {
        return false;
    }
    return panel->scene.rows[row].collection;
}

bool EditorWorkspace::OutlinerRowIsRoot(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        row < 0 || row >= static_cast<int>(panel->scene.rows.size())) {
        return false;
    }
    return panel->scene.rows[row].root;
}

bool EditorWorkspace::OutlinerRowExpanded(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        row < 0 || row >= static_cast<int>(panel->scene.rows.size())) {
        return false;
    }
    return panel->scene.rows[row].expanded;
}

bool EditorWorkspace::OutlinerRowSelected(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        row < 0 || row >= static_cast<int>(panel->scene.rows.size())) {
        return false;
    }
    return panel->scene.selected.count(panel->scene.rows[row].id) > 0;
}

bool EditorWorkspace::OutlinerRowActive(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        row < 0 || row >= static_cast<int>(panel->scene.rows.size())) {
        return false;
    }
    const SceneUiState& state = panel->scene;
    const OutlinerRow& info = state.rows[row];
    if (info.collection) {
        return state.activeObject < 0 && state.activeCollection == info.id;
    }
    return state.activeObject == info.id;
}

int EditorWorkspace::OutlinerSelectedCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return 0;
    }
    return static_cast<int>(panel->scene.selected.size());
}

int EditorWorkspace::ActiveObjectId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    const SceneDocument& doc = panel->scene.doc;
    return doc.IsObject(panel->scene.activeObject) ? panel->scene.activeObject : -1;
}

int EditorWorkspace::OutlinerActiveCollectionId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    const SceneDocument& doc = panel->scene.doc;
    return doc.IsCollection(panel->scene.activeCollection) ? panel->scene.activeCollection
                                                           : doc.RootCollection();
}

int EditorWorkspace::SceneObjectCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return 0;
    }
    return static_cast<int>(panel->scene.doc.Objects().size());
}

int EditorWorkspace::SceneObjectScriptCount(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return 0;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? static_cast<int>(object->scripts.size()) : 0;
}

bool EditorWorkspace::SceneObjectRigidbodyForPreview(int panelId, int objectId,
                                                     SceneRigidbody* out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || !object->rigidbody.has_value()) {
        return false;
    }
    if (out) {
        *out = *object->rigidbody;
    }
    return true;
}

bool EditorWorkspace::SceneObjectColliderForPreview(int panelId, int objectId,
                                                    SceneCollider* out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || !object->collider.has_value()) {
        return false;
    }
    if (out) {
        *out = *object->collider;
    }
    return true;
}

bool EditorWorkspace::SceneObjectScriptFieldForPreview(
    int panelId, int objectId, int scriptIndex, const std::string& fieldName,
    SceneScriptField* out) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || scriptIndex < 0 ||
        scriptIndex >= static_cast<int>(object->scripts.size())) {
        return false;
    }
    for (const SceneScriptField& field : object->scripts[scriptIndex].fields) {
        if (field.name == fieldName) {
            if (out) {
                *out = field;
            }
            return true;
        }
    }
    return false;
}

int EditorWorkspace::SceneCollectionCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return 0;
    }
    return static_cast<int>(panel->scene.doc.Collections().size());
}

bool EditorWorkspace::SceneHasObject(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.loaded &&
           panel->scene.doc.IsObject(objectId);
}

bool EditorWorkspace::SceneHasCollection(int panelId, int collectionId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.loaded &&
           panel->scene.doc.IsCollection(collectionId);
}

std::string EditorWorkspace::SceneObjectName(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? object->name : std::string{};
}

int EditorWorkspace::SceneObjectParent(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? object->parentObjectId : -1;
}

int EditorWorkspace::SceneObjectCollection(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? object->collectionId : -1;
}

int EditorWorkspace::SceneCollectionParent(int panelId, int collectionId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    const SceneCollection* collection = panel->scene.doc.FindCollection(collectionId);
    return collection ? collection->parentCollectionId : -1;
}

Vec3 EditorWorkspace::SceneObjectPosition(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? object->transform.position : Vec3{};
}

Vec3 EditorWorkspace::SceneObjectRotation(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? object->transform.rotation : Vec3{};
}

Vec3 EditorWorkspace::SceneObjectScale(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? object->transform.scale : Vec3{};
}

Mat4 EditorWorkspace::SceneObjectParentInverse(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return IdentityMat4();
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object ? object->parentInverse : IdentityMat4();
}

Mat4 EditorWorkspace::SceneObjectWorldMatrix(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return IdentityMat4();
    }
    return panel->scene.doc.WorldMatrix(objectId);
}

bool EditorWorkspace::SceneObjectHasLight(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object && object->light.has_value();
}

SceneLight EditorWorkspace::SceneObjectLight(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::SceneEditor && panel->scene.loaded) {
        const SceneObject* object = panel->scene.doc.FindObject(objectId);
        if (object && object->light.has_value()) {
            return *object->light;
        }
    }
    return MakeDefaultSceneLight(SceneLightType::Point);
}

bool EditorWorkspace::SceneObjectHasCamera(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object && object->camera.has_value();
}

SceneCamera EditorWorkspace::SceneObjectCamera(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::SceneEditor && panel->scene.loaded) {
        const SceneObject* object = panel->scene.doc.FindObject(objectId);
        if (object && object->camera.has_value()) {
            return *object->camera;
        }
    }
    return MakeDefaultSceneCamera();
}

bool EditorWorkspace::SceneObjectHasMesh(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object && object->mesh.has_value();
}

SceneMesh EditorWorkspace::SceneObjectMesh(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::SceneEditor && panel->scene.loaded) {
        const SceneObject* object = panel->scene.doc.FindObject(objectId);
        if (object && object->mesh.has_value()) {
            return *object->mesh;
        }
    }
    return {};
}

bool EditorWorkspace::SceneObjectHasMeshRenderer(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object && !object->meshRenderers.empty();
}

SceneMeshRenderer EditorWorkspace::SceneObjectMeshRenderer(int panelId, int objectId) const {
    return SceneObjectMeshRendererAt(panelId, objectId, 0);
}

int EditorWorkspace::SceneObjectMeshRendererCount(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::SceneEditor && panel->scene.loaded) {
        const SceneObject* object = panel->scene.doc.FindObject(objectId);
        if (object) {
            return static_cast<int>(object->meshRenderers.size());
        }
    }
    return 0;
}

SceneMeshRenderer EditorWorkspace::SceneObjectMeshRendererAt(int panelId, int objectId,
                                                             int rendererIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::SceneEditor && panel->scene.loaded) {
        const SceneObject* object = panel->scene.doc.FindObject(objectId);
        if (object && rendererIndex >= 0 &&
            static_cast<size_t>(rendererIndex) < object->meshRenderers.size()) {
            return object->meshRenderers[static_cast<size_t>(rendererIndex)];
        }
    }
    return MakeDefaultSceneMeshRenderer();
}

bool EditorWorkspace::SceneObjectHasComponent(int panelId, int objectId,
                                              SceneComponentType type) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    return panel->scene.doc.HasComponent(objectId, type);
}

int EditorWorkspace::SceneObjectComponentCount(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return 0;
    }
    return panel->scene.doc.ComponentCount(objectId);
}
