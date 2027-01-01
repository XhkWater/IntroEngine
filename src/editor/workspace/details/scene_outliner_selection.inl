// Outliner selection, keyboard navigation, inline rename, add, copy/paste, and delete.
void EditorWorkspace::ExpandOutlinerAncestors(Panel& panel, int id) {
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    if (const SceneObject* object = doc.FindObject(id)) {
        for (int parent = object->parentObjectId; parent != -1;) {
            state.expanded.insert(parent);
            const SceneObject* parentObject = doc.FindObject(parent);
            parent = parentObject ? parentObject->parentObjectId : -1;
        }
        for (int collection = object->collectionId; collection != -1;) {
            state.expanded.insert(collection);
            const SceneCollection* info = doc.FindCollection(collection);
            collection = info ? info->parentCollectionId : -1;
        }
    } else if (const SceneCollection* collection = doc.FindCollection(id)) {
        for (int parent = collection->parentCollectionId; parent != -1;) {
            state.expanded.insert(parent);
            const SceneCollection* info = doc.FindCollection(parent);
            parent = info ? info->parentCollectionId : -1;
        }
    }
}

void EditorWorkspace::EnsureOutlinerRowVisible(Panel& panel, int id) {
    const int row = FindOutlinerRow(panel, id);
    if (row < 0) {
        return;
    }
    SceneUiState& state = panel.scene;
    const Rect list = OutlinerListRect(panel);
    const float rowHeight = S(kOutlinerRowHeight);
    const float top = static_cast<float>(row) * rowHeight;
    const float bottom = top + rowHeight;
    if (top < state.scroll) {
        state.scroll = top;
    } else if (bottom > state.scroll + list.h) {
        state.scroll = bottom - list.h;
    }
    ClampOutlinerScroll(panel);
}

void EditorWorkspace::NormalizeOutlinerSelection(Panel& panel) {
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    for (auto it = state.selected.begin(); it != state.selected.end();) {
        if (!doc.IsCollection(*it) && !doc.IsObject(*it)) {
            it = state.selected.erase(it);
        } else {
            ++it;
        }
    }
    if (state.activeObject >= 0 &&
        (!doc.IsObject(state.activeObject) || state.selected.count(state.activeObject) == 0)) {
        state.activeObject = -1;
    }
    if (state.activeObject >= 0) {
        if (const SceneObject* object = doc.FindObject(state.activeObject)) {
            state.activeCollection = object->collectionId;
        }
    }
    if (!doc.IsCollection(state.activeCollection)) {
        state.activeCollection = doc.RootCollection();
    }
    if (state.selectionAnchor != -1 && !doc.IsCollection(state.selectionAnchor) &&
        !doc.IsObject(state.selectionAnchor)) {
        state.selectionAnchor = -1;
    }
    if (propertyEdit_.panelId == panel.id && HasScenePropertyEdit() &&
        !doc.IsObject(propertyEdit_.objectId)) {
        CancelScenePropertyEdit();
    }
}

void EditorWorkspace::SelectSingleOutlinerRow(Panel& panel, int row) {
    SceneUiState& state = panel.scene;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const OutlinerRow& info = state.rows[row];
    state.selected.clear();
    state.selected.insert(info.id);
    state.selectionAnchor = info.id;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    if (info.collection) {
        state.activeObject = -1;
        state.activeCollection = info.id;
    } else if (const SceneObject* object = state.doc.FindObject(info.id)) {
        state.activeObject = info.id;
        state.activeCollection = object->collectionId;
    }
}

void EditorWorkspace::ClearOutlinerSelection(Panel& panel) {
    SceneUiState& state = panel.scene;
    state.selected.clear();
    state.selectionAnchor = -1;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    state.activeObject = -1;
    state.activeCollection = state.doc.RootCollection();
}

void EditorWorkspace::SelectOutlinerRange(Panel& panel, int anchorRow, int row) {
    SceneUiState& state = panel.scene;
    if (state.rows.empty()) {
        return;
    }
    const int lastRow = static_cast<int>(state.rows.size()) - 1;
    row = std::clamp(row, 0, lastRow);
    anchorRow = std::clamp(anchorRow < 0 ? row : anchorRow, 0, lastRow);
    const int first = std::min(anchorRow, row);
    const int last = std::max(anchorRow, row);
    state.selected.clear();
    for (int i = first; i <= last; ++i) {
        state.selected.insert(state.rows[i].id);
    }
    const OutlinerRow& target = state.rows[row];
    if (target.collection) {
        state.activeObject = -1;
        state.activeCollection = target.id;
    } else if (const SceneObject* object = state.doc.FindObject(target.id)) {
        state.activeObject = target.id;
        state.activeCollection = object->collectionId;
    }
    state.selectionAnchor = state.rows[anchorRow].id;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::ToggleOutlinerRowSelection(Panel& panel, int row) {
    SceneUiState& state = panel.scene;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const OutlinerRow& info = state.rows[row];
    const int id = info.id;
    if (state.selected.count(id) > 0) {
        state.selected.erase(id);
        if (state.activeObject == id) {
            state.activeObject = -1;
            for (int r = static_cast<int>(state.rows.size()) - 1; r >= 0; --r) {
                const OutlinerRow& candidate = state.rows[r];
                if (!candidate.collection && state.selected.count(candidate.id) > 0) {
                    state.activeObject = candidate.id;
                    if (const SceneObject* object = state.doc.FindObject(candidate.id)) {
                        state.activeCollection = object->collectionId;
                    }
                    break;
                }
            }
        }
        if (state.activeCollection == id && info.collection) {
            state.activeCollection = state.doc.RootCollection();
            if (state.activeObject >= 0) {
                if (const SceneObject* object = state.doc.FindObject(state.activeObject)) {
                    state.activeCollection = object->collectionId;
                }
            }
        }
    } else {
        state.selected.insert(id);
        if (info.collection) {
            state.activeObject = -1;
            state.activeCollection = id;
        } else if (const SceneObject* object = state.doc.FindObject(id)) {
            state.activeObject = id;
            state.activeCollection = object->collectionId;
        }
    }
    state.selectionAnchor = id;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::SelectAllOutlinerRows(Panel& panel) {
    SceneUiState& state = panel.scene;
    state.selected.clear();
    for (const OutlinerRow& row : state.rows) {
        state.selected.insert(row.id);
    }
    if (state.activeObject < 0 || state.selected.count(state.activeObject) == 0) {
        for (int r = static_cast<int>(state.rows.size()) - 1; r >= 0; --r) {
            if (!state.rows[r].collection) {
                state.activeObject = state.rows[r].id;
                if (const SceneObject* object = state.doc.FindObject(state.activeObject)) {
                    state.activeCollection = object->collectionId;
                }
                break;
            }
        }
    }
    if (state.selectionAnchor == -1 && !state.rows.empty()) {
        state.selectionAnchor = state.rows.front().id;
    }
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
}

void EditorWorkspace::SelectAllObjectsInCollection(Panel& panel, int collectionId) {
    SceneUiState& state = panel.scene;
    SceneDocument& doc = state.doc;
    if (!state.loaded || !doc.IsCollection(collectionId)) {
        return;
    }
    // Expand every nested collection as well, so the selected objects are
    // immediately visible in the outliner. Only objects enter the selection;
    // the collection rows themselves stay unselected, matching "select all
    // objects in this collection" rather than "select all outliner rows".
    std::vector<int> collections{collectionId};
    std::vector<int> objectIds;
    std::set<int> seenObjects;
    for (size_t i = 0; i < collections.size(); ++i) {
        const int current = collections[i];
        state.expanded.insert(current);
        for (int child : doc.ChildCollectionIds(current)) {
            collections.push_back(child);
        }
        for (const SceneObject& object : doc.Objects()) {
            if (object.collectionId != current || seenObjects.count(object.id) > 0) {
                continue;
            }
            // Object children share their parent's collection; include the
            // whole subtree even when a parent row is collapsed.
            for (int objectId : doc.ObjectSubtreeIds(object.id)) {
                if (seenObjects.insert(objectId).second) {
                    objectIds.push_back(objectId);
                }
            }
        }
    }
    state.selected.clear();
    for (int objectId : objectIds) {
        state.selected.insert(objectId);
    }
    state.activeObject = objectIds.empty() ? -1 : objectIds.front();
    state.activeCollection = collectionId;
    state.selectionAnchor = objectIds.empty() ? collectionId : objectIds.front();
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    if (!objectIds.empty()) {
        EnsureOutlinerRowVisible(panel, objectIds.front());
    }
    LayoutSceneProperties(panel);
}

void EditorWorkspace::ToggleOutlinerRow(Panel& panel, int row) {
    SceneUiState& state = panel.scene;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const OutlinerRow info = state.rows[row];
    if (!info.expandable) {
        return;
    }
    if (state.expanded.count(info.id) > 0) {
        state.expanded.erase(info.id);
    } else {
        state.expanded.insert(info.id);
    }
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    RebuildOutlinerRows(panel);
    ClampOutlinerScroll(panel);
}

void EditorWorkspace::HandleOutlinerPress(Panel& panel, const UiInput& input) {
    const int row = OutlinerRowAt(panel, input.mouseX, input.mouseY);
    if (row < 0) {
        if (OutlinerListRect(panel).contains(input.mouseX, input.mouseY)) {
            ClearOutlinerSelection(panel);
        }
        return;
    }
    if (panel.scene.rows[row].expandable) {
        const Rect chevron = OutlinerChevronRect(panel.id, row);
        if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::OutlinerChevron;
            press_.panelId = panel.id;
            press_.outlinerId = panel.scene.rows[row].id;
            return;
        }
    }
    press_.kind = PressKind::OutlinerRow;
    press_.panelId = panel.id;
    press_.outlinerId = panel.scene.rows[row].id;
    press_.shift = input.shift;
    press_.ctrl = input.ctrl;
    rowDragStartX_ = input.mouseX;
    rowDragStartY_ = input.mouseY;
}

void EditorWorkspace::HandleOutlinerTypeAhead(Panel& panel, const UiInput& input) {
    SceneUiState& state = panel.scene;
    if (!state.loaded || input.ctrl || input.alt) {
        return;
    }
    const double time = input.time;
    if (state.typeAheadTime > time ||
        time - state.typeAheadTime > kOutlinerTypeAheadSeconds) {
        state.typeAheadPrefix.clear();
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        state.typeAheadPrefix.clear();
        state.typeAheadTime = -10000.0;
        return;
    }
    if (ContainsKey(input, GLFW_KEY_BACKSPACE) && !state.typeAheadPrefix.empty()) {
        state.typeAheadPrefix.resize(Utf8PrevIndex(state.typeAheadPrefix,
                                                  state.typeAheadPrefix.size()));
    }
    for (uint32_t cp : input.chars) {
        if (cp < 0x20 || cp == 0x7F) {
            continue;
        }
        state.typeAheadPrefix += Utf8Encode(cp);
    }
    if (state.typeAheadPrefix.empty()) {
        return;
    }
    state.typeAheadTime = time;
    const std::string prefix = LowerAsciiCopy(state.typeAheadPrefix);
    for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
        const std::string lower = LowerAsciiCopy(state.rows[i].name);
        if (lower.size() >= prefix.size() && lower.compare(0, prefix.size(), prefix) == 0) {
            SelectSingleOutlinerRow(panel, i);
            state.lastClickId = -1;
            state.lastClickTime = -10000.0;
            EnsureOutlinerRowVisible(panel, state.rows[i].id);
            return;
        }
    }
}

void EditorWorkspace::HandleOutlinerArrowKey(Panel& panel, bool down, bool shift) {
    SceneUiState& state = panel.scene;
    if (!state.loaded || state.rows.empty()) {
        return;
    }
    const int last = static_cast<int>(state.rows.size()) - 1;
    int current = -1;
    if (state.selectionAnchor != -1) {
        current = FindOutlinerRow(panel, state.selectionAnchor);
    }
    if (current < 0 && state.activeObject >= 0) {
        current = FindOutlinerRow(panel, state.activeObject);
    }
    const int step = down ? 1 : -1;
    int target = current < 0 ? (down ? 0 : last) : current + step;
    if (target < 0 || target > last) {
        return;
    }
    if (!shift) {
        SelectSingleOutlinerRow(panel, target);
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
    } else {
        if (current < 0) {
            current = target;
        }
        int anchorRow = state.selectionAnchor == -1 ? current
                                                     : FindOutlinerRow(panel, state.selectionAnchor);
        if (anchorRow < 0) {
            anchorRow = current;
        }
        SelectOutlinerRange(panel, anchorRow, target);
        state.selectionAnchor = state.rows[anchorRow].id;
    }
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    EnsureOutlinerRowVisible(panel, state.rows[target].id);
}

int EditorWorkspace::OutlinerAddTargetCollection(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    const SceneDocument& doc = state.doc;
    if (state.selected.size() == 1) {
        const int id = *state.selected.begin();
        if (doc.IsCollection(id)) {
            return id;
        }
    }
    if (state.activeObject >= 0) {
        if (const SceneObject* object = doc.FindObject(state.activeObject)) {
            return object->collectionId;
        }
    }
    if (doc.IsCollection(state.activeCollection)) {
        return state.activeCollection;
    }
    return doc.RootCollection();
}

int EditorWorkspace::OutlinerRenameTarget(const Panel& panel) const {
    const SceneUiState& state = panel.scene;
    const SceneDocument& doc = state.doc;
    if (state.activeObject >= 0 && state.selected.count(state.activeObject) > 0 &&
        doc.IsObject(state.activeObject)) {
        return state.activeObject;
    }
    if (state.activeCollection >= 0 && state.selected.count(state.activeCollection) > 0 &&
        doc.IsCollection(state.activeCollection)) {
        return state.activeCollection;
    }
    if (state.selected.size() == 1) {
        const int id = *state.selected.begin();
        if (doc.IsCollection(id) || doc.IsObject(id)) {
            return id;
        }
    }
    for (auto it = state.rows.rbegin(); it != state.rows.rend(); ++it) {
        if (state.selected.count(it->id) > 0) {
            return it->id;
        }
    }
    return -1;
}

int EditorWorkspace::OutlinerInlineRowIndex(const Panel& panel) const {
    if (inlineEdit_.kind != InlineEditKind::SceneRename || inlineEdit_.panelId != panel.id ||
        panel.type != PanelType::SceneEditor) {
        return -1;
    }
    return FindOutlinerRow(panel, inlineEdit_.sceneTargetId);
}

Rect EditorWorkspace::OutlinerInlineEditRect(const Panel& panel, int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(panel.scene.rows.size())) {
        return {};
    }
    const OutlinerRow& row = panel.scene.rows[rowIndex];
    const Rect rowRect = OutlinerRowRect(panel.id, rowIndex);
    const float indentX = rowRect.x + S(kOutlinerBaseIndent) +
                          static_cast<float>(row.depth) * S(kOutlinerIndent);
    const float iconX = indentX + S(18.0f);
    const float textX = iconX + S(16.0f) + S(7.0f);
    const float fieldX = textX - S(4.0f);
    const float fieldRight = rowRect.right() - S(8.0f);
    return {fieldX, rowRect.y + S(2.0f), std::max(0.0f, fieldRight - fieldX),
            std::max(0.0f, rowRect.h - S(4.0f))};
}

bool EditorWorkspace::StartOutlinerRename(Panel& panel, int targetId) {
    if (targetId < 0) {
        targetId = OutlinerRenameTarget(panel);
    }
    if (targetId < 0 || !panel.scene.loaded) {
        return false;
    }
    std::string name;
    if (const SceneObject* object = panel.scene.doc.FindObject(targetId)) {
        name = object->name;
    } else if (const SceneCollection* collection = panel.scene.doc.FindCollection(targetId)) {
        name = collection->name;
    } else {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = InlineEditKind::SceneRename;
    inlineEdit_.panelId = panel.id;
    inlineEdit_.sceneTargetId = targetId;
    inlineEdit_.text = name;
    inlineEdit_.SelectAll();
    inlineEdit_.scrollX = 0.0f;
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    inlineEdit_.error.clear();
    panel.scene.lastClickId = -1;
    panel.scene.lastClickTime = -10000.0;
    EnsureOutlinerRowVisible(panel, targetId);
    return true;
}

int EditorWorkspace::AddOutlinerObject(Panel& panel, int collectionId, int choice,
                                       int vertexCount) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return -1;
    }
    SceneUiState& state = panel.scene;
    if (!state.doc.IsCollection(collectionId)) {
        collectionId = OutlinerAddTargetCollection(panel);
    }
    if (!state.doc.IsCollection(collectionId)) {
        collectionId = state.doc.RootCollection();
    }
    if (choice == 9 || choice == 10 || choice == 19) {
        if (vertexCount <= 0) {
            (void)OpenScenePrimitivePanel(panel, collectionId, choice);
            return -1;
        }
    }
    int id = -1;
    if (choice >= 11 && choice <= 17) {
        // UI category: 11 = panel, 12..17 = widgets in enum order
        // (image, text, button, checkbox, slider, input field).
        const SceneUiWidgetType uiType =
            choice == 11
                ? SceneUiWidgetType::Panel
                : static_cast<SceneUiWidgetType>(static_cast<int>(SceneUiWidgetType::Image) +
                                                 (choice - 12));
        int panelId = -1;
        const auto panelForObject = [&](int candidate) -> int {
            const SceneObject* object = state.doc.FindObject(candidate);
            if (object == nullptr) {
                return -1;
            }
            if (object->ui.has_value() && object->ui->type == SceneUiWidgetType::Panel) {
                return object->id;
            }
            return state.doc.NearestUiPanelAncestor(candidate);
        };
        if (uiType != SceneUiWidgetType::Panel) {
            panelId = panelForObject(state.activeObject);
            if (panelId < 0) {
                for (int selectedId : state.selected) {
                    panelId = panelForObject(selectedId);
                    if (panelId >= 0) {
                        break;
                    }
                }
            }
        }
        id = state.doc.AddUiObject(collectionId, uiType, panelId);
    } else if (choice == 0) {
        id = state.doc.AddEmptyObject(collectionId);
    } else if (choice >= 1 && choice <= 4) {
        id = state.doc.AddLightObject(collectionId, static_cast<SceneLightType>(choice - 1));
    } else if (choice == 5) {
        id = state.doc.AddCubeObject(collectionId);
    } else if (choice == 6) {
        id = state.doc.AddSphereObject(collectionId);
    } else if (choice == 7) {
        id = state.doc.AddCameraObject(collectionId);
    } else if (choice == 8) {
        id = state.doc.AddPlaneObject(collectionId);
    } else if (choice == 9) {
        id = state.doc.AddCircleObject(collectionId, vertexCount);
    } else if (choice == 10) {
        id = state.doc.AddRingObject(collectionId, vertexCount);
    } else if (choice == 18) {
        id = state.doc.AddCylinderObject(collectionId);
    } else if (choice == 19) {
        id = state.doc.AddConeObject(collectionId, vertexCount);
    }
    if (id < 0) {
        return -1;
    }
    state.expanded.insert(collectionId);
    state.selected.clear();
    state.selected.insert(id);
    state.activeObject = id;
    state.activeCollection = collectionId;
    state.selectionAnchor = id;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.rowsDirty = true;
    ExpandOutlinerAncestors(panel, id);
    RebuildOutlinerRows(panel);
    EnsureOutlinerRowVisible(panel, id);
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    std::string historyLabel = "添加空物体";
    if (choice == 5) {
        historyLabel = "添加正方体";
    } else if (choice == 6) {
        historyLabel = "添加球体";
    } else if (choice == 7) {
        historyLabel = "添加相机";
    } else if (choice == 8) {
        historyLabel = "添加平面";
    } else if (choice == 9) {
        historyLabel = "添加圆形";
    } else if (choice == 10) {
        historyLabel = "添加圆环";
    } else if (choice == 18) {
        historyLabel = "添加圆柱体";
    } else if (choice == 19) {
        historyLabel = "添加圆锥体";
    } else if (choice >= 1 && choice <= 4) {
        historyLabel =
            std::string(Tr("添加")) +
            (CurrentLanguage() == Language::English ? " " : "") +
            Tr(SceneLightTypeDisplayName(static_cast<SceneLightType>(choice - 1)));
    } else if (choice >= 11 && choice <= 17) {
        const SceneUiWidgetType uiType =
            choice == 11
                ? SceneUiWidgetType::Panel
                : static_cast<SceneUiWidgetType>(static_cast<int>(SceneUiWidgetType::Image) +
                                                 (choice - 12));
        historyLabel = std::string(Tr("添加")) +
                       (CurrentLanguage() == Language::English ? " " : "") +
                       Tr(SceneUiWidgetTypeDisplayName(uiType));
    }
    CommitSceneHistory(panel, historyLabel);
    return id;
}

int EditorWorkspace::AddOutlinerNewCollection(Panel& panel, int parentCollectionId) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return -1;
    }
    SceneUiState& state = panel.scene;
    if (!state.doc.IsCollection(parentCollectionId)) {
        parentCollectionId = OutlinerAddTargetCollection(panel);
    }
    if (!state.doc.IsCollection(parentCollectionId)) {
        parentCollectionId = state.doc.RootCollection();
    }
    if (state.doc.SceneCollectionIsLinked(parentCollectionId)) {
        return -1;
    }
    const int id = state.doc.AddCollection(parentCollectionId);
    state.expanded.insert(parentCollectionId);
    state.selected.clear();
    state.selected.insert(id);
    state.activeObject = -1;
    state.activeCollection = id;
    state.selectionAnchor = id;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.rowsDirty = true;
    ExpandOutlinerAncestors(panel, id);
    RebuildOutlinerRows(panel);
    EnsureOutlinerRowVisible(panel, id);
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    CommitSceneHistory(panel, "新建集合");
    return id;
}

int EditorWorkspace::AddUiObjectForPreview(int panelId, SceneUiWidgetType type) {
    Panel* panel = FindPanel(panelId);
    if (panel == nullptr || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    const int choice =
        type == SceneUiWidgetType::Panel ? 11 : 12 + static_cast<int>(type);
    return AddOutlinerObject(*panel, OutlinerAddTargetCollection(*panel), choice);
}
