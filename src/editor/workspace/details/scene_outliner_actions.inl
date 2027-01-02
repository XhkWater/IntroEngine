// Outliner drag/drop, parent assignment, and context-menu action definitions.
namespace {

// Plugin object categories are appended after the six built-in chooser
// entries (空物体 / 光源 / 形状 / 相机 / 平面 / UI). Both the chooser and the
// flyouts are bounded by the host's fixed submenu arrays.
constexpr int kBuiltinSceneAddChoices = 6;
constexpr int kMaxPluginCategoriesInMenu = 8;
constexpr int kMaxPluginTypesPerCategory = 8;

int PluginObjectCategoryUiCount() {
    return std::min(static_cast<int>(Plugins().ObjectCategories().size()),
                    kMaxPluginCategoriesInMenu);
}

std::vector<PluginObjectTypeInfo> PluginObjectTypesForCategory(int categoryIndex) {
    std::vector<PluginObjectTypeInfo> result;
    const std::vector<PluginObjectCategoryInfo> categories = Plugins().ObjectCategories();
    if (categoryIndex < 0 || categoryIndex >= static_cast<int>(categories.size()) ||
        categoryIndex >= kMaxPluginCategoriesInMenu) {
        return result;
    }
    const std::string& categoryId = categories[static_cast<size_t>(categoryIndex)].id;
    for (const PluginObjectTypeInfo& type : Plugins().ObjectTypes()) {
        if (type.categoryId != categoryId) continue;
        result.push_back(type);
        if (static_cast<int>(result.size()) >= kMaxPluginTypesPerCategory) break;
    }
    return result;
}

const char* PluginObjectTypeLabel(int categoryIndex, int typeIndex) {
    static std::string label;
    const std::vector<PluginObjectTypeInfo> types =
        PluginObjectTypesForCategory(categoryIndex);
    if (typeIndex < 0 || typeIndex >= static_cast<int>(types.size())) {
        label.clear();
    } else {
        label = types[static_cast<size_t>(typeIndex)].label;
    }
    return label.c_str();
}

std::string PluginObjectTypeId(int categoryIndex, int typeIndex) {
    const std::vector<PluginObjectTypeInfo> types =
        PluginObjectTypesForCategory(categoryIndex);
    if (typeIndex < 0 || typeIndex >= static_cast<int>(types.size())) return {};
    return types[static_cast<size_t>(typeIndex)].id;
}

} // namespace

void EditorWorkspace::ExecuteSceneAdd(Panel& panel, int targetCollectionId, int choice) {
    if (panel.scene.doc.SceneCollectionIsLinked(targetCollectionId)) {
        return;
    }
    (void)AddOutlinerObject(panel, targetCollectionId, choice);
}

bool EditorWorkspace::OutlinerCanEditSelection(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    for (int id : state.selected) {
        if (id == state.doc.RootCollection()) {
            continue;
        }
        if (state.doc.IsObject(id) || state.doc.IsCollection(id)) {
            return true;
        }
    }
    return false;
}

void EditorWorkspace::CopyOrCutOutlinerSelection(Panel& panel, bool cut) {
    if (!panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    if (state.rowsDirty) {
        RebuildOutlinerRows(panel);
    }
    std::vector<int> ids;
    for (const OutlinerRow& row : state.rows) {
        if (row.id != state.doc.RootCollection() && state.selected.count(row.id) > 0) {
            ids.push_back(row.id);
        }
    }
    if (ids.empty()) {
        return;
    }
    if (cut) {
        for (int id : ids) {
            if (panel.scene.doc.SceneObjectIsLinked(id) ||
                panel.scene.doc.SceneCollectionIsLinked(id)) {
                return;
            }
        }
    }
    SceneClipboard clip;
    state.doc.CopySelectionToClipboard(ids, clip);
    if (clip.Empty()) {
        return;
    }
    clip.cut = cut;
    outlinerClipboard_ = std::move(clip);
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::PasteOutlinerClipboard(Panel& panel) {
    if (!panel.scene.loaded || outlinerClipboard_.Empty()) {
        return;
    }
    SceneUiState& state = panel.scene;
    int targetCollection = OutlinerAddTargetCollection(panel);
    if (!state.doc.IsCollection(targetCollection)) {
        targetCollection = state.doc.RootCollection();
    }
    const std::vector<int> newRoots = state.doc.PasteClipboard(outlinerClipboard_, targetCollection, -1);
    if (newRoots.empty()) {
        return;
    }
    state.selected.clear();
    for (int id : newRoots) {
        state.selected.insert(id);
    }
    state.selectionAnchor = newRoots.back();
    state.activeObject = -1;
    state.activeCollection = targetCollection;
    for (int id : newRoots) {
        state.expanded.insert(targetCollection);
        ExpandOutlinerAncestors(panel, id);
        if (state.doc.IsCollection(id)) {
            state.activeCollection = id;
            state.activeObject = -1;
        } else if (!state.doc.IsObject(id)) {
            continue;
        }
    }
    for (int id : newRoots) {
        if (state.doc.IsObject(id)) {
            state.activeObject = id;
            if (const SceneObject* object = state.doc.FindObject(id)) {
                state.activeCollection = object->collectionId;
            }
        }
    }
    state.expanded.insert(targetCollection);
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    EnsureOutlinerRowVisible(panel, newRoots.front());
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    CommitSceneHistory(panel, "粘贴");
}

bool EditorWorkspace::SceneSelectionCanJoin(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->scene.editMode || panel->scene.materialMode) {
        return false;
    }
    int meshCount = 0;
    for (int id : panel->scene.selected) {
        const SceneObject* object = panel->scene.doc.FindObject(id);
        if (object && object->mesh.has_value()) {
            ++meshCount;
        }
    }
    return meshCount >= 2;
}

bool EditorWorkspace::JoinSelectedSceneObjects(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || !SceneSelectionCanJoin(panelId)) {
        return false;
    }
    SceneUiState& state = panel->scene;
    SceneDocument& doc = state.doc;
    std::vector<int> sourceIds;
    for (const SceneObject& object : doc.Objects()) {
        if (state.selected.count(object.id) > 0 && object.mesh.has_value()) {
            sourceIds.push_back(object.id);
        }
    }
    if (sourceIds.size() < 2) {
        return false;
    }
    int targetId = -1;
    const SceneObject* active = doc.FindObject(state.activeObject);
    if (state.selected.count(state.activeObject) > 0 && active &&
        active->mesh.has_value()) {
        targetId = state.activeObject;
    } else {
        targetId = sourceIds.front();
    }
    SceneObject* target = doc.FindObject(targetId);
    if (!target || !target->mesh.has_value()) {
        return false;
    }
    Mat4 targetWorldInverse = IdentityMat4();
    if (!InvertMat4(doc.WorldMatrix(targetId), targetWorldInverse)) {
        return false;
    }
    auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
        return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y +
                        matrix.m[0][2] * p.z + matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y +
                        matrix.m[1][2] * p.z + matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y +
                        matrix.m[2][2] * p.z + matrix.m[2][3]};
    };
    const std::set<int> sourceSet(sourceIds.begin(), sourceIds.end());
    // If the target is a descendant of a source, detach it first so deleting
    // that source's subtree cannot remove the merged result.
    for (int sourceId : sourceIds) {
        if (sourceId == targetId || !doc.IsAncestorObject(sourceId, targetId)) {
            continue;
        }
        const Mat4 preservedWorld = doc.WorldMatrix(targetId);
        if (doc.ClearObjectParent(targetId)) {
            if (SceneObject* detached = doc.FindObject(targetId)) {
                detached->transform = DecomposeSceneMatrix(preservedWorld);
                detached->parentInverse = IdentityMat4();
            }
        }
        break;
    }
    // Preserve unselected children of the source objects by moving them under
    // the surviving target with their world transforms intact.
    for (int sourceId : sourceIds) {
        if (sourceId == targetId) {
            continue;
        }
        const std::vector<int> children = doc.ChildObjectIds(sourceId);
        for (int childId : children) {
            if (childId == targetId || sourceSet.count(childId) > 0) {
                continue;
            }
            (void)doc.SetObjectParent(childId, targetId, SceneParentMode::KeepTransform);
        }
    }
    target = doc.FindObject(targetId);
    SceneMesh& targetMesh = *target->mesh;
    SceneMeshEnsureUVs(targetMesh);
    size_t existingRenderers = target->meshRenderers.size();
    for (int sourceId : sourceIds) {
        if (sourceId == targetId) {
            continue;
        }
        SceneObject* source = doc.FindObject(sourceId);
        if (!source || !source->mesh.has_value()) {
            continue;
        }
        SceneMesh& sourceMesh = *source->mesh;
        SceneMeshEnsureUVs(sourceMesh);
        const Mat4 relative =
            MultiplyMat4(targetWorldInverse, doc.WorldMatrix(sourceId));
        const uint32_t vertexBase = static_cast<uint32_t>(targetMesh.vertices.size());
        const uint32_t polygonBase = static_cast<uint32_t>(targetMesh.polygons.size());
        targetMesh.vertices.reserve(targetMesh.vertices.size() +
                                    sourceMesh.vertices.size());
        for (const Vec3& vertex : sourceMesh.vertices) {
            targetMesh.vertices.push_back(transformPoint(relative, vertex));
        }
        for (size_t p = 0; p < sourceMesh.polygons.size(); ++p) {
            std::vector<uint32_t> polygon = sourceMesh.polygons[p];
            for (uint32_t& index : polygon) {
                index += vertexBase;
            }
            targetMesh.polygons.push_back(std::move(polygon));
            if (p < sourceMesh.polygonUVs.size()) {
                targetMesh.polygonUVs.push_back(sourceMesh.polygonUVs[p]);
            }
        }
        for (const SceneMeshEdge& edge : sourceMesh.wireEdges) {
            targetMesh.wireEdges.push_back(
                {edge.a + vertexBase, edge.b + vertexBase});
        }
        if (!source->meshRenderers.empty()) {
            std::vector<std::vector<uint32_t>> ownedFaces(source->meshRenderers.size());
            for (size_t p = 0; p < sourceMesh.polygons.size(); ++p) {
                const int owner = SceneMeshRendererIndexForFace(*source, p);
                if (owner >= 0 &&
                    static_cast<size_t>(owner) < ownedFaces.size()) {
                    ownedFaces[static_cast<size_t>(owner)].push_back(
                        polygonBase + static_cast<uint32_t>(p));
                }
            }
            for (size_t r = 0; r < source->meshRenderers.size(); ++r) {
                SceneMeshRenderer clone = source->meshRenderers[r];
                clone.id = SceneObjectUniqueMeshRendererId(*target, clone.id);
                clone.faces = std::move(ownedFaces[r]);
                target->meshRenderers.push_back(std::move(clone));
            }
        }
    }
    target = doc.FindObject(targetId);
    while (target->components.size() > 0 &&
           existingRenderers < target->meshRenderers.size()) {
        auto insertAt = std::find_if(
            target->components.begin(), target->components.end(),
            [](SceneComponentType type) {
                return type != SceneComponentType::Transform &&
                       type != SceneComponentType::Mesh &&
                       type != SceneComponentType::MeshRenderer;
            });
        target->components.insert(insertAt, SceneComponentType::MeshRenderer);
        ++existingRenderers;
    }
    for (int sourceId : sourceIds) {
        if (sourceId != targetId) {
            (void)doc.DeleteObject(sourceId);
        }
    }
    target = doc.FindObject(targetId);
    if (!target) {
        return false;
    }
    state.selected.clear();
    state.selected.insert(targetId);
    state.selectionAnchor = targetId;
    state.activeObject = targetId;
    state.activeCollection = target->collectionId;
    ExpandOutlinerAncestors(*panel, targetId);
    state.rowsDirty = true;
    RebuildOutlinerRows(*panel);
    EnsureOutlinerRowVisible(*panel, targetId);
    MarkSceneDirty(*panel);
    LayoutSceneProperties(*panel);
    CommitSceneHistory(*panel, "合并");
    return true;
}

void EditorWorkspace::DeleteOutlinerSelection(Panel& panel) {
    if (!panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    if (state.rowsDirty) {
        RebuildOutlinerRows(panel);
    }
    std::vector<int> ids;
    int fallbackCollection = doc.RootCollection();
    for (const OutlinerRow& row : state.rows) {
        if (row.id == doc.RootCollection() || state.selected.count(row.id) == 0) {
            continue;
        }
        ids.push_back(row.id);
        if (row.collection) {
            if (const SceneCollection* info = doc.FindCollection(row.id)) {
                if (doc.IsCollection(info->parentCollectionId)) {
                    fallbackCollection = info->parentCollectionId;
                }
            }
        } else if (const SceneObject* object = doc.FindObject(row.id)) {
            fallbackCollection = object->collectionId;
        }
    }
    const std::vector<int> top = doc.TopLevelIds(ids);
    if (top.empty()) {
        return;
    }
    bool removed = false;
    for (int id : top) {
        if (doc.IsObject(id)) {
            removed = doc.DeleteObject(id) || removed;
        } else if (doc.IsCollection(id)) {
            removed = doc.DeleteCollection(id) || removed;
        }
    }
    if (!removed) {
        return;
    }
    for (auto it = state.expanded.begin(); it != state.expanded.end();) {
        if (!doc.IsCollection(*it) && !doc.IsObject(*it)) {
            it = state.expanded.erase(it);
        } else {
            ++it;
        }
    }
    state.selected.clear();
    state.activeObject = -1;
    state.selectionAnchor = -1;
    state.activeCollection = doc.IsCollection(fallbackCollection) ? fallbackCollection
                                                                   : doc.RootCollection();
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    ClampOutlinerScroll(panel);
    NormalizeOutlinerSelection(panel);
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    CommitSceneHistory(panel, "删除");
}

void EditorWorkspace::ExecuteOutlinerAction(Panel& panel, OutlinerAction action) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    const int contextCollection = panel.scene.doc.IsCollection(actionMenu_.contextCollectionId)
                                      ? actionMenu_.contextCollectionId
                                      : -1;
    switch (action) {
    case OutlinerAction::AddObject:
        (void)AddOutlinerObject(panel, contextCollection >= 0
                                           ? contextCollection
                                           : OutlinerAddTargetCollection(panel),
                                0);
        break;
    case OutlinerAction::NewCollection:
        (void)AddOutlinerNewCollection(panel, contextCollection >= 0
                                                  ? contextCollection
                                                  : OutlinerAddTargetCollection(panel));
        break;
    case OutlinerAction::SetChildObject:
        // This entry opens the parenting-mode flyout through the context menu;
        // it never parents anything without a mode being chosen.
        break;
    case OutlinerAction::Copy:
        CopyOrCutOutlinerSelection(panel, false);
        break;
    case OutlinerAction::Cut:
        CopyOrCutOutlinerSelection(panel, true);
        break;
    case OutlinerAction::Paste:
        PasteOutlinerClipboard(panel);
        break;
    case OutlinerAction::SelectAll:
        if (contextCollection >= 0) {
            SelectAllObjectsInCollection(panel, contextCollection);
        }
        break;
    case OutlinerAction::Rename: {
        int target = OutlinerRenameTarget(panel);
        if (target < 0 && actionMenu_.contextRowId >= 0) {
            target = actionMenu_.contextRowId;
        }
        (void)StartOutlinerRename(panel, target);
        break;
    }
    case OutlinerAction::Delete:
        DeleteOutlinerSelection(panel);
        break;
    case OutlinerAction::Count:
        break;
    }
}

// ---------------------------------------------------------------------------
// Outliner drag and drop: move objects into collections, parent objects to
// objects, and nest collections just like folders.
// ---------------------------------------------------------------------------

std::vector<int> EditorWorkspace::TopLevelOutlinerIds(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    std::vector<int> ids;
    for (const OutlinerRow& row : state.rows) {
        if (row.id != state.doc.RootCollection() && state.selected.count(row.id) > 0) {
            ids.push_back(row.id);
        }
    }
    return state.doc.TopLevelIds(ids);
}

void EditorWorkspace::StartOutlinerDrag(Panel& panel) {
    SceneUiState& state = panel.scene;
    if (!state.loaded) {
        return;
    }
    const int row = FindOutlinerRow(panel, press_.outlinerId);
    if (row < 0) {
        return;
    }
    const int rowId = state.rows[row].id;
    if (rowId == state.doc.RootCollection()) {
        return;
    }
    std::vector<int> ids;
    bool selectOnOutlinerDrop = false;
    if (state.selected.count(rowId) == 0) {
        // Drag just the pressed row without switching the active object: the
        // inspector must keep showing the object whose field is the target.
        ids = state.doc.TopLevelIds({rowId});
        selectOnOutlinerDrop = true;
    } else {
        ids = TopLevelOutlinerIds(panel);
    }
    if (ids.empty()) {
        return;
    }
    outlinerDragPanelId_ = panel.id;
    outlinerDragIds_ = ids;
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    outlinerDragUnselectedRowId_ = selectOnOutlinerDrop ? rowId : -1;
    outlinerDropScriptPanelId_ = -1;
    outlinerDropScriptInstance_ = -1;
    outlinerDropScriptField_ = -1;
    outlinerDropScriptValid_ = false;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    UpdateOutlinerDropTarget();
}

void EditorWorkspace::StartSceneViewObjectDrag(Panel& panel, int objectId) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded ||
        !panel.scene.doc.IsObject(objectId)) {
        return;
    }
    outlinerDragPanelId_ = panel.id;
    outlinerDragIds_ = {objectId};
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    outlinerDragUnselectedRowId_ = -1;
    outlinerDropScriptPanelId_ = -1;
    outlinerDropScriptInstance_ = -1;
    outlinerDropScriptField_ = -1;
    outlinerDropScriptValid_ = false;
    panel.scene.lastClickId = -1;
    panel.scene.lastClickTime = -10000.0;
    panel.scene.typeAheadPrefix.clear();
    UpdateOutlinerDropTarget();
}

bool EditorWorkspace::CanDropOutlinerSelectionOn(const Panel& panel, int targetId) const {
    const SceneUiState& state = panel.scene;
    const SceneDocument& doc = state.doc;
    if (outlinerDragPanelId_ != panel.id || outlinerDragIds_.empty()) {
        return false;
    }
    if (doc.IsCollection(targetId)) {
        for (int id : outlinerDragIds_) {
            if (const SceneCollection* collection = doc.FindCollection(id)) {
                if (collection->parentCollectionId != targetId &&
                    doc.CanMoveCollection(id, targetId)) {
                    return true;
                }
            } else if (SceneObject* object = const_cast<SceneDocument&>(doc).FindObject(id)) {
                if ((object->collectionId != targetId || object->parentObjectId != -1) &&
                    doc.SubtreeUiValidUnderParent(id, -1)) {
                    return true;
                }
            }
        }
        return false;
    }
    if (const SceneObject* target = doc.FindObject(targetId)) {
        for (int id : outlinerDragIds_) {
            if (const SceneObject* object = doc.FindObject(id)) {
                if (!doc.CanMoveObjectToObject(id, targetId)) {
                    continue;
                }
                if (object->parentObjectId == targetId &&
                    object->collectionId == target->collectionId) {
                    continue;
                }
                return true;
            }
        }
    }
    return false;
}

void EditorWorkspace::UpdateOutlinerDropTarget() {
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    outlinerDropScriptPanelId_ = -1;
    outlinerDropScriptInstance_ = -1;
    outlinerDropScriptField_ = -1;
    outlinerDropScriptValid_ = false;
    Panel* panel = FindPanel(outlinerDragPanelId_);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        outlinerDragIds_.empty()) {
        return;
    }
    // A dragged object can be dropped onto a GameObject script field in the
    // inspector of the same scene panel.
    const int draggedId = outlinerDragIds_.front();
    SceneUiState& state = panel->scene;
    if (state.doc.IsObject(draggedId) &&
        ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
        const SceneObject* active = state.doc.FindObject(state.activeObject);
        if (active != nullptr) {
            for (const SceneScriptLayout& scriptLayout : state.propertyLayout.scripts) {
                for (const SceneScriptFieldLayout& fieldLayout : scriptLayout.fields) {
                    if (fieldLayout.type !=
                            static_cast<int>(intro::ScriptFieldType::GameObject) ||
                        fieldLayout.component != -1 ||
                        !fieldLayout.rect.contains(mouseX_, mouseY_) ||
                        fieldLayout.instance < 0 || fieldLayout.field < 0 ||
                        static_cast<size_t>(fieldLayout.instance) >= active->scripts.size()) {
                        continue;
                    }
                    const SceneScriptInstance& script =
                        active->scripts[static_cast<size_t>(fieldLayout.instance)];
                    if (static_cast<size_t>(fieldLayout.field) >= script.fields.size()) {
                        continue;
                    }
                    outlinerDropScriptPanelId_ = panel->id;
                    outlinerDropScriptInstance_ = fieldLayout.instance;
                    outlinerDropScriptField_ = fieldLayout.field;
                    outlinerDropScriptValid_ = true;
                    return;
                }
            }
        }
    }
    if (!OutlinerListRect(*panel).contains(mouseX_, mouseY_)) {
        return;
    }
    const int row = OutlinerRowAt(*panel, mouseX_, mouseY_);
    const int targetId = row >= 0 ? panel->scene.rows[row].id
                                  : panel->scene.doc.RootCollection();
    outlinerDropTargetId_ = targetId;
    outlinerDropValid_ = CanDropOutlinerSelectionOn(*panel, targetId);
}

void EditorWorkspace::AssignObjectToScriptField(Panel& panel, int instanceIndex,
                                                int fieldIndex, int objectId) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (object == nullptr || !state.doc.IsObject(objectId) || instanceIndex < 0 ||
        instanceIndex >= static_cast<int>(object->scripts.size())) {
        return;
    }
    SceneScriptInstance& script = object->scripts[static_cast<size_t>(instanceIndex)];
    if (fieldIndex < 0 || fieldIndex >= static_cast<int>(script.fields.size())) {
        return;
    }
    if (ScriptFieldType(script, fieldIndex) !=
        static_cast<int>(intro::ScriptFieldType::GameObject)) {
        return;
    }
    SceneScriptField& field = script.fields[static_cast<size_t>(fieldIndex)];
    const float value = static_cast<float>(objectId);
    if (field.value[0] == value && field.value[1] == 0.0f && field.value[2] == 0.0f &&
        field.value[3] == 0.0f) {
        return;
    }
    field.value[0] = value;
    field.value[1] = 0.0f;
    field.value[2] = 0.0f;
    field.value[3] = 0.0f;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    CommitSceneHistory(panel, std::string(Tr("脚本属性 ")) + field.name);
}

void EditorWorkspace::PerformOutlinerDrop(Panel& panel, int targetId) {
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    if (!state.loaded || outlinerDragPanelId_ != panel.id) {
        return;
    }
    if (!CanDropOutlinerSelectionOn(panel, targetId)) {
        return;
    }
    const std::vector<int> ids = outlinerDragIds_;
    bool changed = false;
    for (int id : ids) {
        if (doc.IsCollection(id)) {
            if (doc.IsCollection(targetId) && doc.CanMoveCollection(id, targetId)) {
                changed = doc.MoveCollection(id, targetId) || changed;
            }
        } else if (doc.IsObject(id)) {
            if (doc.IsObject(targetId)) {
                if (doc.CanMoveObjectToObject(id, targetId)) {
                    changed = doc.MoveObjectToObject(id, targetId) || changed;
                }
            } else if (doc.IsCollection(targetId)) {
                changed = doc.MoveObjectToCollection(id, targetId) || changed;
            }
        }
    }
    if (!changed) {
        return;
    }
    state.expanded.insert(targetId);
    ExpandOutlinerAncestors(panel, targetId);
    if (doc.IsObject(targetId)) {
        const SceneObject* target = doc.FindObject(targetId);
        if (target) {
            for (int c = target->collectionId; c != -1;) {
                state.expanded.insert(c);
                const SceneCollection* info = doc.FindCollection(c);
                c = info ? info->parentCollectionId : -1;
            }
        }
    }
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    NormalizeOutlinerSelection(panel);
    if (!ids.empty()) {
        EnsureOutlinerRowVisible(panel, ids.front());
    }
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    CommitSceneHistory(panel, "移动");
}

void EditorWorkspace::DrawOutlinerDragOverlay(DrawList& drawList) {
    if (outlinerDragPanelId_ < 0 || outlinerDragIds_.empty()) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    const std::string label =
        outlinerDragIds_.size() > 1
            ? std::string(Tr("移动 ")) + std::to_string(outlinerDragIds_.size()) + Tr(" 项")
            : std::string(Tr("移动"));
    const int px = Px(12.0f);
    const float textWidth = fonts_.Measure(label, kFaceRegular, px);
    const float width = std::max(S(86.0f), textWidth + S(30.0f));
    const float height = S(28.0f);
    const Rect area = WorkArea();
    float x = mouseX_ + S(14.0f);
    float y = mouseY_ + S(14.0f);
    if (x + width > area.right() - S(6.0f)) {
        x = mouseX_ - width - S(10.0f);
    }
    if (y + height > area.bottom() - S(6.0f)) {
        y = mouseY_ - height - S(10.0f);
    }
    const Rect chip{std::max(area.x + S(4.0f), x), std::max(area.y + S(4.0f), y), width,
                    height};
    drawList.AddRoundedRect(chip, S(8.0f), WithAlpha(theme_.menuBg, 235));
    drawList.AddRoundedRectOutline(chip, S(8.0f), std::max(1.0f, S(1.0f)),
                                   outlinerDropValid_ ? theme_.accent : theme_.menuBorder);
    drawList.AddText(fonts_, chip.x + S(12.0f),
                     BaselineInRect(chip, kFaceRegular, px), label, kFaceRegular, px,
                     theme_.text);
}

// ---------------------------------------------------------------------------
// Context menus: outliner operations, Shift+A "空物体" menu and the Add submenu
// ---------------------------------------------------------------------------

bool EditorWorkspace::ContextMenuItemHasSubmenu(int index) const {
    if (actionMenu_.kind == ContextMenuKind::Scene) {
        return index == 0;
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd) {
        // Level 1: 空物体 and 相机 are ungrouped objects listed directly;
        // 光源, 形状, 平面 and UI open flyouts with their concrete objects.
        return index == 1 || index == 2 || index == 4 || index == 5;
    }
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        return index == static_cast<int>(OutlinerAction::AddObject) ||
               index == static_cast<int>(OutlinerAction::SetChildObject);
    }
    return false;
}

int EditorWorkspace::ContextMenuSubmenuCount() const {
    if (actionMenu_.kind == ContextMenuKind::SceneAdd) {
        if (actionMenu_.submenuParentItem == 1) {
            return 4;
        }
        if (actionMenu_.submenuParentItem == 2) {
            return 4;
        }
        if (actionMenu_.submenuParentItem == 4) {
            return 3;
        }
        if (actionMenu_.submenuParentItem == 5) {
            return 7;
        }
        if (actionMenu_.submenuParentItem >= kBuiltinSceneAddChoices) {
            return static_cast<int>(PluginObjectTypesForCategory(
                       actionMenu_.submenuParentItem - kBuiltinSceneAddChoices).size());
        }
    }
    if (actionMenu_.kind == ContextMenuKind::Scene && actionMenu_.submenuParentItem == 0) {
        return kBuiltinSceneAddChoices + PluginObjectCategoryUiCount();
    }
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        if (actionMenu_.submenuParentItem == static_cast<int>(OutlinerAction::AddObject)) {
            return kBuiltinSceneAddChoices + PluginObjectCategoryUiCount();
        }
        if (actionMenu_.submenuParentItem == static_cast<int>(OutlinerAction::SetChildObject)) {
            return 4;
        }
    }
    return 0;
}

const char* EditorWorkspace::SceneAddChoiceLabel(int index) const {
    if (index >= kBuiltinSceneAddChoices) {
        static std::string pluginLabel;
        const std::vector<PluginObjectCategoryInfo> categories = Plugins().ObjectCategories();
        const int categoryIndex = index - kBuiltinSceneAddChoices;
        if (categoryIndex >= 0 && categoryIndex < PluginObjectCategoryUiCount() &&
            categoryIndex < static_cast<int>(categories.size())) {
            pluginLabel = categories[static_cast<size_t>(categoryIndex)].label;
            return pluginLabel.c_str();
        }
        return "";
    }
    switch (index) {
    case 0:
        return "空物体";
    case 1:
        return "光源";
    case 2:
        return "形状";
    case 3:
        return "相机";
    case 4:
        return "平面";
    case 5:
        return "UI";
    default:
        return "";
    }
}

const char* EditorWorkspace::ContextMenuChildLabel(int index) const {
    if (actionMenu_.childParentSubItem >= kBuiltinSceneAddChoices) {
        return PluginObjectTypeLabel(actionMenu_.childParentSubItem - kBuiltinSceneAddChoices,
                                     index);
    }
    if (actionMenu_.childParentSubItem == 5) {
        static const char* const kUiLabels[] = {"面板",     "图片",   "文本", "按钮",
                                                "复选框", "滑动条", "输入框"};
        return index >= 0 && index < 7 ? kUiLabels[index] : "";
    }
    if (actionMenu_.childParentSubItem == 2) {
        switch (index) {
        case 0:
            return "正方体";
        case 1:
            return "球体";
        case 2:
            return "圆柱体";
        case 3:
            return "圆锥体";
        default:
            return "";
        }
    }
    if (actionMenu_.childParentSubItem == 4) {
        switch (index) {
        case 0:
            return "平面";
        case 1:
            return "圆形";
        case 2:
            return "圆环";
        default:
            return "";
        }
    }
    switch (index) {
    case 0:
        return "平行光";
    case 1:
        return "点光源";
    case 2:
        return "聚光灯";
    case 3:
        return "区域光";
    default:
        return "";
    }
}

const char* EditorWorkspace::ContextMenuSubmenuLabel(int index) const {
    if (actionMenu_.kind == ContextMenuKind::SceneAdd &&
        actionMenu_.submenuParentItem >= kBuiltinSceneAddChoices) {
        return PluginObjectTypeLabel(actionMenu_.submenuParentItem - kBuiltinSceneAddChoices,
                                     index);
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd &&
        actionMenu_.submenuParentItem == 1) {
        return ContextMenuChildLabel(index);
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd &&
        actionMenu_.submenuParentItem == 2) {
        switch (index) {
        case 0:
            return "正方体";
        case 1:
            return "球体";
        case 2:
            return "圆柱体";
        case 3:
            return "圆锥体";
        default:
            return "";
        }
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd &&
        actionMenu_.submenuParentItem == 4) {
        return index == 0 ? "平面" : (index == 1 ? "圆形" : (index == 2 ? "圆环" : ""));
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd &&
        actionMenu_.submenuParentItem == 5) {
        static const char* const kUiLabels[] = {"面板",     "图片",   "文本", "按钮",
                                                "复选框", "滑动条", "输入框"};
        return index >= 0 && index < 7 ? kUiLabels[index] : "";
    }
    if (actionMenu_.kind == ContextMenuKind::Outliner &&
        actionMenu_.submenuParentItem == static_cast<int>(OutlinerAction::SetChildObject)) {
        switch (index) {
        case 0:
            return "物体";
        case 1:
            return "物体（保持变换）";
        case 2:
            return "物体（无反向）";
        case 3:
            return "物体（保持变换无反向）";
        default:
            return "";
        }
    }
    return SceneAddChoiceLabel(index);
}

bool EditorWorkspace::ContextMenuSubmenuItemHasChild(int index) const {
    const bool chooserSubmenu =
        (actionMenu_.kind == ContextMenuKind::Scene && actionMenu_.submenuParentItem == 0) ||
        (actionMenu_.kind == ContextMenuKind::Outliner &&
         actionMenu_.submenuParentItem == static_cast<int>(OutlinerAction::AddObject));
    // Entries 1, 2, 4 and 5 are the 光源 / 形状 / 平面 / UI categories;
    // 0 空物体 and 3 相机 are created directly without a category.
    return chooserSubmenu &&
           (index == 1 || index == 2 || index == 4 || index == 5 ||
            (index >= kBuiltinSceneAddChoices &&
             index < kBuiltinSceneAddChoices + PluginObjectCategoryUiCount()));
}

std::string EditorWorkspace::PluginObjectTypeIdForMenu(int categoryIndex,
                                                       int typeIndex) const {
    return PluginObjectTypeId(categoryIndex, typeIndex);
}

int EditorWorkspace::ContextMenuChildCount() const {
    if (!actionMenu_.submenuOpen || actionMenu_.childParentSubItem < 0 ||
        !ContextMenuSubmenuItemHasChild(actionMenu_.childParentSubItem)) {
        return 0;
    }
    if (actionMenu_.childParentSubItem >= kBuiltinSceneAddChoices) {
        return static_cast<int>(PluginObjectTypesForCategory(
                   actionMenu_.childParentSubItem - kBuiltinSceneAddChoices).size());
    }
    if (actionMenu_.childParentSubItem == 2) {
        return 4;
    }
    if (actionMenu_.childParentSubItem == 4) {
        return 3;
    }
    if (actionMenu_.childParentSubItem == 5) {
        return 7;
    }
    return 4;
}

Rect EditorWorkspace::ActionSubmenuItemRect(int index) const {
    if (!ActionSubmenuOpen() || index < 0 || index >= ContextMenuSubmenuCount()) {
        return {};
    }
    return actionMenu_.submenuItems[index];
}

std::string EditorWorkspace::ActionSubmenuLabelAt(int index) const {
    if (index < 0 || index >= ContextMenuSubmenuCount()) {
        return {};
    }
    return ContextMenuSubmenuLabel(index);
}

Rect EditorWorkspace::ActionChildItemRect(int index) const {
    if (!ActionChildMenuOpen() || index < 0 || index >= ContextMenuChildCount()) {
        return {};
    }
    return actionMenu_.childItems[index];
}

std::string EditorWorkspace::ActionChildLabelAt(int index) const {
    if (!ActionChildMenuOpen() || index < 0 || index >= ContextMenuChildCount()) {
        return {};
    }
    return ContextMenuChildLabel(index);
}

void EditorWorkspace::OpenOutlinerContextMenu(Panel& panel, float x, float y, int rowId,
                                              int targetCollectionId) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    activePanelId_ = panel.id;
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::Outliner;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    actionMenu_.contextRowId = rowId;
    actionMenu_.contextCollectionId = panel.scene.doc.IsCollection(targetCollectionId)
                                          ? targetCollectionId
                                          : panel.scene.doc.RootCollection();
    if (!CollectOutlinerParentAssignment(panel, actionMenu_.parentTargetId,
                                         actionMenu_.parentChildIds)) {
        actionMenu_.parentTargetId = -1;
        actionMenu_.parentChildIds.clear();
    }
    LayoutActionMenu();
}

bool EditorWorkspace::CollectOutlinerParentAssignment(const Panel& panel, int& parentId,
                                                      std::vector<int>& childIds) const {
    parentId = -1;
    childIds.clear();
    const SceneUiState& state = panel.scene;
    const SceneDocument& doc = state.doc;
    if (!state.loaded || state.activeObject < 0 || !doc.IsObject(state.activeObject)) {
        return false;
    }
    const int candidateParent = state.activeObject;
    for (const OutlinerRow& row : state.rows) {
        if (row.collection || row.id == candidateParent) {
            continue;
        }
        if (state.selected.count(row.id) == 0 || !doc.IsObject(row.id)) {
            continue;
        }
        if (!doc.CanMoveObjectToObject(row.id, candidateParent)) {
            continue;
        }
        childIds.push_back(row.id);
    }
    if (childIds.empty()) {
        return false;
    }
    parentId = candidateParent;
    return true;
}

void EditorWorkspace::OpenOutlinerObjectMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    activePanelId_ = panel.id;
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::SceneAdd;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    const int target = OutlinerAddTargetCollection(panel);
    actionMenu_.contextCollectionId = panel.scene.doc.IsCollection(target)
                                          ? target
                                          : panel.scene.doc.RootCollection();
    LayoutActionMenu();
}

void EditorWorkspace::OpenOutlinerParentMenu(Panel& panel, float x, float y, int parentId,
                                             std::vector<int> childIds) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || childIds.empty()) {
        return;
    }
    DismissActionMenu();
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::OutlinerParent;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    actionMenu_.parentTargetId = parentId;
    actionMenu_.parentChildIds = std::move(childIds);
    LayoutActionMenu();
}

bool EditorWorkspace::TryOpenOutlinerParentMenu(Panel& panel, float x, float y) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    int parentId = -1;
    std::vector<int> childIds;
    if (!CollectOutlinerParentAssignment(panel, parentId, childIds)) {
        return false;
    }
    if (!SceneFullBodyRect(panel).contains(x, y)) {
        const Rect outliner = SceneOutlinerRect(panel);
        x = outliner.center().x;
        y = outliner.center().y;
    }
    activePanelId_ = panel.id;
    OpenOutlinerParentMenu(panel, x, y, parentId, std::move(childIds));
    return actionMenu_.open;
}

bool EditorWorkspace::ApplyOutlinerParentMode(Panel& panel, int parentId,
                                              const std::vector<int>& childIds,
                                              SceneParentMode mode) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    if (!doc.IsObject(parentId) || childIds.empty()) {
        return false;
    }
    if (state.rowsDirty) {
        RebuildOutlinerRows(panel);
    }
    bool changed = false;
    std::vector<int> applied;
    for (int childId : childIds) {
        if (childId == parentId || !doc.IsObject(childId)) {
            continue;
        }
        if (doc.SetObjectParent(childId, parentId, mode)) {
            changed = true;
            applied.push_back(childId);
        }
    }
    if (!changed) {
        return false;
    }
    state.expanded.insert(parentId);
    ExpandOutlinerAncestors(panel, parentId);
    for (int childId : applied) {
        ExpandOutlinerAncestors(panel, childId);
    }
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    NormalizeOutlinerSelection(panel);
    EnsureOutlinerRowVisible(panel, parentId);
    if (!applied.empty()) {
        EnsureOutlinerRowVisible(panel, applied.front());
    }
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    CommitSceneHistory(panel, "设置父级");
    return true;
}

bool EditorWorkspace::TryOpenOutlinerContextMenu(float x, float y) {
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    SceneUiState& state = panel->scene;
    if (state.rowsDirty) {
        RebuildOutlinerRows(*panel);
    }
    const Rect list = OutlinerListRect(*panel);
    if (!list.contains(x, y)) {
        return false;
    }
    const int row = OutlinerRowAt(*panel, x, y);
    int rowId = -1;
    int targetCollection = state.doc.IsCollection(state.activeCollection)
                               ? state.activeCollection
                               : state.doc.RootCollection();
    if (row >= 0) {
        const OutlinerRow info = state.rows[row];
        rowId = info.id;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        state.typeAheadPrefix.clear();
        if (state.selected.count(info.id) == 0) {
            SelectSingleOutlinerRow(*panel, row);
        } else {
            state.selectionAnchor = info.id;
            if (info.collection) {
                state.activeObject = -1;
                state.activeCollection = info.id;
            } else if (const SceneObject* object = state.doc.FindObject(info.id)) {
                state.activeObject = info.id;
                state.activeCollection = object->collectionId;
            }
        }
        if (info.collection) {
            targetCollection = info.id;
        } else if (const SceneObject* object = state.doc.FindObject(info.id)) {
            targetCollection = object->collectionId;
        }
    } else {
        // Right-clicking empty space below the rows keeps the current
        // selection and adds new items to the active collection.
        if (state.doc.IsCollection(state.activeCollection)) {
            targetCollection = state.activeCollection;
        }
    }
    activePanelId_ = panel->id;
    press_ = PressState{};
    OpenOutlinerContextMenu(*panel, x, y, rowId, targetCollection);
    return actionMenu_.open;
}

// ---------------------------------------------------------------------------
// Outliner drawing
// ---------------------------------------------------------------------------
