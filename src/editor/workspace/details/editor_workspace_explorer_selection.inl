// Explorer row selection, clipboard actions, and context/action menu input.
const EditorWorkspace::VisibleRow* EditorWorkspace::SelectedExplorerRow(
    const Panel& panel) const {
    if (panel.type != PanelType::FileExplorer) {
        return nullptr;
    }
    const ExplorerState& state = panel.explorer;
    if (state.selectedKey.empty()) {
        return nullptr;
    }
    for (const VisibleRow& row : state.rows) {
        if (!row.key.empty() && row.key == state.selectedKey) {
            return &row;
        }
    }
    return nullptr;
}

std::filesystem::path EditorWorkspace::ExplorerRowPath(const Panel& panel,
                                                       const VisibleRow& row) const {
    return row.root ? panel.explorer.root : std::filesystem::path(row.key);
}

bool EditorWorkspace::IsExplorerRowSelected(const Panel& panel,
                                            const std::wstring& key) const {
    return !key.empty() && panel.explorer.selectedKeys.count(key) > 0;
}

std::vector<const EditorWorkspace::VisibleRow*> EditorWorkspace::SelectedExplorerRows(
    const Panel& panel) const {
    std::vector<const VisibleRow*> rows;
    if (panel.type != PanelType::FileExplorer) {
        return rows;
    }
    for (const VisibleRow& row : panel.explorer.rows) {
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (panel.explorer.selectedKeys.count(row.key) > 0) {
            rows.push_back(&row);
        }
    }
    return rows;
}

std::vector<std::filesystem::path> EditorWorkspace::SelectedExplorerPaths(
    const Panel& panel) const {
    std::vector<std::filesystem::path> paths;
    if (panel.type != PanelType::FileExplorer) {
        return paths;
    }
    for (const VisibleRow& row : panel.explorer.rows) {
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (panel.explorer.selectedKeys.count(row.key) > 0) {
            paths.push_back(ExplorerRowPath(panel, row));
        }
    }
    return TopLevelPaths(paths);
}

void EditorWorkspace::SelectSingleExplorerRow(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const std::wstring key = state.rows[row].key;
    if (key.empty()) {
        return;
    }
    state.selectedKeys.clear();
    state.selectedKeys.insert(key);
    state.selectedKey = key;
    state.selectionAnchorKey = key;
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
}

void EditorWorkspace::ClearExplorerSelection(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.selectedKeys.clear();
    state.selectedKey.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::SelectExplorerRange(Panel& panel, int anchorRow, int row) {
    ExplorerState& state = panel.explorer;
    if (state.rows.empty()) {
        return;
    }
    const int lastRow = static_cast<int>(state.rows.size()) - 1;
    if (lastRow < 1) {
        return;
    }
    row = std::clamp(row, 1, lastRow);
    anchorRow = std::clamp(anchorRow <= 0 ? 1 : anchorRow, 1, lastRow);
    const int first = std::min(anchorRow, row);
    const int last = std::max(anchorRow, row);
    state.selectedKeys.clear();
    if (state.rangeBaseValid) {
        for (const std::wstring& key : state.rangeBaseKeys) {
            if (!key.empty() && FindExplorerRow(panel, key) >= 0) {
                state.selectedKeys.insert(key);
            }
        }
    }
    for (int i = first; i <= last && i <= lastRow; ++i) {
        if (state.rows[i].pendingCreate || state.rows[i].key.empty()) {
            continue;
        }
        state.selectedKeys.insert(state.rows[i].key);
    }
    if (!state.rows[row].key.empty()) {
        state.selectedKey = state.rows[row].key;
    }
    if (row < 1 || row > lastRow) {
        state.selectedKey.clear();
    }
}

void EditorWorkspace::ToggleExplorerRowSelection(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 1 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const std::wstring key = state.rows[row].key;
    if (key.empty()) {
        return;
    }
    const bool wasSelected = state.selectedKeys.count(key) > 0;
    if (wasSelected) {
        state.selectedKeys.erase(key);
        if (state.selectedKey == key) {
            state.selectedKey = state.selectedKeys.empty()
                                    ? std::wstring{}
                                    : *state.selectedKeys.begin();
        }
        state.selectionAnchorKey = key;
    } else {
        state.selectedKeys.insert(key);
        state.selectedKey = key;
        state.selectionAnchorKey = key;
    }
    state.rangeBaseKeys = state.selectedKeys;
    state.rangeBaseValid = !state.rangeBaseKeys.empty();
    state.shiftAnchorPending = false;
}

void EditorWorkspace::HandleExplorerTypeAhead(Panel& panel, const UiInput& input) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || input.ctrl || input.alt) {
        return;
    }

    const double time = input.time;
    if (state.typeAheadTime > time ||
        time - state.typeAheadTime > kExplorerTypeAheadSeconds) {
        state.typeAheadPrefix.clear();
    }

    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        state.typeAheadPrefix.clear();
        state.typeAheadTime = -10000.0;
        return;
    }
    if (ContainsKey(input, GLFW_KEY_BACKSPACE) && !state.typeAheadPrefix.empty()) {
        const size_t previous = Utf8PrevIndex(state.typeAheadPrefix, state.typeAheadPrefix.size());
        state.typeAheadPrefix.resize(previous);
    }
    for (uint32_t cp : input.chars) {
        if (cp < 0x20 || cp == 0x7F) {
            continue;
        }
        if (Utf8CodepointCount(state.typeAheadPrefix) >= kExplorerTypeAheadMaxCodepoints) {
            break;
        }
        state.typeAheadPrefix += Utf8Encode(cp);
    }
    if (state.typeAheadPrefix.empty()) {
        return;
    }

    state.typeAheadTime = time;
    int matchRow = -1;
    for (int i = 1; i < static_cast<int>(state.rows.size()); ++i) {
        const VisibleRow& row = state.rows[i];
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (StartsWithIgnoreCase(row.name, state.typeAheadPrefix)) {
            matchRow = i;
            break;
        }
    }
    if (matchRow < 0) {
        return;
    }
    SelectSingleExplorerRow(panel, matchRow);
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    EnsureExplorerRowVisible(panel, state.selectedKey);
}

void EditorWorkspace::HandleExplorerArrowKey(Panel& panel, bool down, bool shift) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || state.rows.empty()) {
        return;
    }
    const int last = static_cast<int>(state.rows.size()) - 1;
    auto selectable = [&](int row) {
        if (row < 0 || row > last) {
            return false;
        }
        return !state.rows[row].pendingCreate && !state.rows[row].key.empty();
    };
    const int current =
        state.selectedKey.empty() ? -1 : FindExplorerRow(panel, state.selectedKey);
    const int step = down ? 1 : -1;

    if (current < 0) {
        int target = down ? 1 : last;
        if (target > last) {
            target = last;
        }
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        SelectSingleExplorerRow(panel, target);
        EnsureExplorerRowVisible(panel, state.selectedKey);
    } else if (!shift) {
        int target = current + step;
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        SelectSingleExplorerRow(panel, target);
        EnsureExplorerRowVisible(panel, state.selectedKey);
    } else {
        if (last < 1) {
            return;
        }
        int target = current + step;
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        int anchorRow = state.selectionAnchorKey.empty()
                            ? current
                            : FindExplorerRow(panel, state.selectionAnchorKey);
        if (anchorRow < 0) {
            anchorRow = current;
        }
        const int effectiveAnchor = std::clamp(anchorRow, 1, last);
        const int effectiveTarget = std::clamp(target, 1, last);
        state.rangeBaseKeys.clear();
        state.rangeBaseValid = false;
        state.shiftAnchorPending = false;
        SelectExplorerRange(panel, effectiveAnchor, effectiveTarget);
        state.selectionAnchorKey = state.rows[anchorRow].key;
        state.selectedKey = state.rows[effectiveTarget].key;
        EnsureExplorerRowVisible(panel, state.selectedKey);
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
}

void EditorWorkspace::SelectAllExplorerRows(Panel& panel) {
    ExplorerState& state = panel.explorer;
    const bool keepFocus =
        !state.selectedKey.empty() && FindExplorerRow(panel, state.selectedKey) > 0;
    state.selectedKeys.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    for (int i = 1; i < static_cast<int>(state.rows.size()); ++i) {
        const VisibleRow& row = state.rows[i];
        if (row.pendingCreate || row.key.empty()) {
            continue;
        }
        state.selectedKeys.insert(row.key);
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = row.key;
        }
    }
    if (!keepFocus) {
        state.selectedKey = state.selectedKeys.empty()
                                ? std::wstring{}
                                : *state.selectedKeys.begin();
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::PruneExplorerSelection(Panel& panel) {
    ExplorerState& state = panel.explorer;
    std::set<std::wstring> valid;
    for (const VisibleRow& row : state.rows) {
        if (!row.pendingCreate && !row.key.empty()) {
            valid.insert(row.key);
        }
    }
    for (auto it = state.selectedKeys.begin(); it != state.selectedKeys.end();) {
        if (valid.count(*it) == 0) {
            it = state.selectedKeys.erase(it);
        } else {
            ++it;
        }
    }
    if (!state.selectedKey.empty() && state.selectedKeys.count(state.selectedKey) == 0) {
        state.selectedKey =
            state.selectedKeys.empty() ? std::wstring{} : *state.selectedKeys.begin();
    }
    if (!state.selectionAnchorKey.empty() && valid.count(state.selectionAnchorKey) == 0) {
        state.selectionAnchorKey.clear();
        state.shiftAnchorPending = false;
    }
    for (auto it = state.rangeBaseKeys.begin(); it != state.rangeBaseKeys.end();) {
        if (valid.count(*it) == 0) {
            it = state.rangeBaseKeys.erase(it);
        } else {
            ++it;
        }
    }
    if (state.rangeBaseKeys.empty()) {
        state.rangeBaseValid = false;
    }
}

void EditorWorkspace::SetExplorerSelectionPaths(
    Panel& panel, const std::vector<std::filesystem::path>& paths) {
    ExplorerState& state = panel.explorer;
    state.selectedKeys.clear();
    state.selectedKey.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    for (const std::filesystem::path& path : paths) {
        const std::wstring key = path.wstring();
        if (FindExplorerRow(panel, key) < 0) {
            continue;
        }
        state.selectedKeys.insert(key);
        state.selectedKey = key;
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = key;
        }
    }
}

void EditorWorkspace::RenameExplorerSelectionPaths(const std::filesystem::path& oldPath,
                                                   const std::filesystem::path& newPath) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        ExplorerState& state = panel->explorer;
        std::set<std::wstring> updated;
        for (const std::wstring& key : state.selectedKeys) {
            updated.insert(TranslatePathPrefix(std::filesystem::path(key), oldPath, newPath)
                               .wstring());
        }
        state.selectedKeys = std::move(updated);
        if (!state.selectedKey.empty()) {
            state.selectedKey =
                TranslatePathPrefix(std::filesystem::path(state.selectedKey), oldPath, newPath)
                    .wstring();
        }
        if (!state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey =
                TranslatePathPrefix(std::filesystem::path(state.selectionAnchorKey), oldPath,
                                    newPath)
                    .wstring();
        }
        if (state.rangeBaseValid) {
            std::set<std::wstring> updatedBase;
            for (const std::wstring& key : state.rangeBaseKeys) {
                updatedBase.insert(
                    TranslatePathPrefix(std::filesystem::path(key), oldPath, newPath).wstring());
            }
            state.rangeBaseKeys = std::move(updatedBase);
        }
    }
}

void EditorWorkspace::EraseExplorerSelectionPaths(const std::filesystem::path& path) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        ExplorerState& state = panel->explorer;
        for (auto it = state.selectedKeys.begin(); it != state.selectedKeys.end();) {
            if (PathIsInsideOrEqualIgnoringCase(std::filesystem::path(*it), path)) {
                it = state.selectedKeys.erase(it);
            } else {
                ++it;
            }
        }
        if (!state.selectedKey.empty() &&
            PathIsInsideOrEqualIgnoringCase(std::filesystem::path(state.selectedKey), path)) {
            state.selectedKey.clear();
        }
        if (!state.selectionAnchorKey.empty() &&
            PathIsInsideOrEqualIgnoringCase(std::filesystem::path(state.selectionAnchorKey),
                                            path)) {
            state.selectionAnchorKey.clear();
            state.shiftAnchorPending = false;
        }
        for (auto it = state.rangeBaseKeys.begin(); it != state.rangeBaseKeys.end();) {
            if (PathIsInsideOrEqualIgnoringCase(std::filesystem::path(*it), path)) {
                it = state.rangeBaseKeys.erase(it);
            } else {
                ++it;
            }
        }
        if (state.rangeBaseKeys.empty()) {
            state.rangeBaseValid = false;
        }
        if (state.selectedKey.empty() && !state.selectedKeys.empty()) {
            state.selectedKey =
                state.selectedKeys.empty() ? std::wstring{} : *state.selectedKeys.begin();
        }
    }
}

bool EditorWorkspace::ExplorerClipboardHas(const std::wstring& key) const {
    if (key.empty()) {
        return false;
    }
    const std::filesystem::path rowPath(key);
    for (const std::filesystem::path& clip : clipboardPaths_) {
        if (SamePathIgnoringCase(rowPath, clip)) {
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::CanPastePathInto(const std::filesystem::path& source,
                                       const std::filesystem::path& targetDirectory,
                                       bool cut) const {
    if (source.empty() || targetDirectory.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(source, ec) ||
        !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }
    std::error_code typeEc;
    if (std::filesystem::is_directory(source, typeEc) &&
        PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
        return false;
    }
    if (cut && PathIsSame(targetDirectory, source.parent_path())) {
        return false;
    }
    return true;
}

void EditorWorkspace::CopyOrCutExplorerSelection(Panel& panel, bool cut) {
    const std::vector<std::filesystem::path> paths = SelectedExplorerPaths(panel);
    if (paths.empty()) {
        return;
    }
    clipboardPaths_ = paths;
    clipboardCut_ = cut;
    clipboardSequenceAtCopy_ = platform::ClipboardSequenceNumber();
}

std::filesystem::path EditorWorkspace::ExplorerTargetDirectory(const Panel& panel) const {
    const ExplorerState& state = panel.explorer;
    const VisibleRow* selected = SelectedExplorerRow(panel);
    if (!selected) {
        return state.root;
    }
    const std::filesystem::path selectedPath = ExplorerRowPath(panel, *selected);
    if (selected->isDirectory) {
        return selectedPath;
    }
    return selectedPath.parent_path();
}

void EditorWorkspace::RefreshExplorer(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.cache.clear();
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    if (state.root.empty()) {
        state.hasRoot = false;
        state.rootValid = false;
        state.rowsDirty = true;
        RebuildExplorerRows(panel);
        return;
    }
    std::error_code ec;
    state.hasRoot = std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    if (!state.selectedKey.empty() && FindExplorerRow(panel, state.selectedKey) < 0) {
        state.selectedKey.clear();
    }
    ClampExplorerScroll(panel);
}

void EditorWorkspace::RefreshOtherExplorers(int exceptPanelId) {
    for (auto& panel : panels_) {
        if (panel->id != exceptPanelId && panel->type == PanelType::FileExplorer) {
            RefreshExplorer(*panel);
        }
    }
}

void EditorWorkspace::EnsureExplorerRowVisible(Panel& panel, const std::wstring& key) {
    const int row = FindExplorerRow(panel, key);
    if (row <= 0) {
        return;
    }
    ExplorerState& state = panel.explorer;
    const Rect list = ExplorerListRect(panel);
    const float rowHeight = S(kExplorerRowHeight);
    const float top = static_cast<float>(row - 1) * rowHeight;
    const float bottom = top + rowHeight;
    if (top < state.scroll) {
        state.scroll = top;
    } else if (bottom > state.scroll + list.h) {
        state.scroll = bottom - list.h;
    }
    ClampExplorerScroll(panel);
}

void EditorWorkspace::OpenContextMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::FileExplorer) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::Explorer;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    LayoutActionMenu();
}

void EditorWorkspace::OpenSceneContextMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::Scene;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    actionMenu_.contextCollectionId =
        panel.scene.doc.IsCollection(panel.scene.activeCollection)
            ? panel.scene.activeCollection
            : panel.scene.doc.RootCollection();
    LayoutActionMenu();
}

void EditorWorkspace::OpenSceneDropMenu(Panel& panel, float x, float y,
                                        const std::filesystem::path& scenePath) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::SceneDrop;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    actionMenu_.sceneDropPath = scenePath;
    LayoutActionMenu();
}

bool EditorWorkspace::TryOpenSceneContextMenu(float x, float y) {
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !SceneBodyRect(*panel).contains(x, y)) {
        return false;
    }
    activePanelId_ = panel->id;
    press_ = PressState{};
    // Like Blender, right-clicking a rendered mesh that is not selected yet
    // makes it the selection so the context-menu actions (平滑着色 / 平直着色)
    // apply to the object under the pointer. Right-clicking empty space or an
    // already selected object keeps the current (possibly multi-object)
    // selection untouched.
    SceneUiState& state = panel->scene;
    if (state.loaded && !state.editMode && !state.materialMode) {
        const int hit = PickSceneObject(*panel, x, y);
        if (hit >= 0 && state.selected.count(hit) == 0) {
            const SceneObject* object = state.doc.FindObject(hit);
            const bool shadedMesh =
                object && object->mesh.has_value() && !object->mesh->polygons.empty() &&
                SceneObjectHasEnabledMeshRenderer(*object);
            const bool wireMesh =
                object && object->mesh.has_value() && object->mesh->polygons.empty() &&
                !object->mesh->wireEdges.empty();
            if (shadedMesh || wireMesh) {
                FinalizeSceneViewportSelection(*panel, {hit}, hit);
            }
        }
    }
    OpenSceneContextMenu(*panel, x, y);
    return actionMenu_.open;
}

std::vector<int> EditorWorkspace::SceneCameraObjectIds(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    std::vector<int> ids;
    for (const SceneObject& object : panel->scene.doc.Objects()) {
        if (object.camera.has_value()) {
            ids.push_back(object.id);
        }
    }
    return ids;
}

int EditorWorkspace::SceneDefaultCameraId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    return panel->scene.doc.DefaultCameraId();
}

std::string EditorWorkspace::SceneDefaultCameraName(int panelId) const {
    const int id = SceneDefaultCameraId(panelId);
    return id >= 0 ? SceneObjectName(panelId, id) : std::string();
}

bool EditorWorkspace::SetSceneDefaultCamera(int panelId, int objectId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    SceneDocument& doc = panel->scene.doc;
    const SceneObject* object = doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        return false;
    }
    // Choosing the automatic first camera does not change the resolved default
    // and does not need an explicit override or a history entry.
    if (doc.ExplicitDefaultCameraId() < 0 && doc.DefaultCameraId() == objectId) {
        return false;
    }
    bool changed = false;
    if (!doc.SetDefaultCameraId(objectId, &changed) || !changed) {
        return false;
    }
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, "设置默认相机");
    return true;
}

bool EditorWorkspace::SetSelectedSceneObjectsSmoothShading(int panelId, bool smooth) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    SceneUiState& state = panel->scene;
    // Edit Mode and UV 材质 mode are transient element / face modes; Shade
    // Smooth is an Object Mode operation, exactly like in Blender.
    if (state.editMode || state.materialMode) {
        return false;
    }
    std::set<int> targets = state.selected;
    if (state.activeObject >= 0) {
        targets.insert(state.activeObject);
    }
    bool changed = false;
    for (int id : targets) {
        SceneObject* object = state.doc.FindObject(id);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty()) {
            continue;
        }
        if (object->mesh->smoothShading != smooth ||
            object->mesh->autoSmoothAngle != 0.0f) {
            object->mesh->smoothShading = smooth;
            object->mesh->autoSmoothAngle = 0.0f;
            changed = true;
        }
    }
    if (!changed) {
        return false;
    }
    CommitSceneHistory(*panel, smooth ? "平滑着色" : "平直着色");
    return true;
}

bool EditorWorkspace::SetSelectedSceneObjectsAutoSmoothShading(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    SceneUiState& state = panel->scene;
    if (state.editMode || state.materialMode) {
        return false;
    }
    std::set<int> targets = state.selected;
    if (state.activeObject >= 0) {
        targets.insert(state.activeObject);
    }
    bool changed = false;
    for (int id : targets) {
        SceneObject* object = state.doc.FindObject(id);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty()) {
            continue;
        }
        if (!object->mesh->smoothShading ||
            object->mesh->autoSmoothAngle != kSceneMeshAutoSmoothAngle) {
            object->mesh->smoothShading = true;
            object->mesh->autoSmoothAngle = kSceneMeshAutoSmoothAngle;
            changed = true;
        }
    }
    if (!changed) {
        return false;
    }
    CommitSceneHistory(*panel, "自动平滑着色");
    return true;
}

bool EditorWorkspace::TryOpenContextMenu(float x, float y) {
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const int row = ExplorerRowAt(*panel, x, y);
    if (row < 0) {
        return false;
    }
    ExplorerState& state = panel->explorer;
    const std::wstring clickedKey = state.rows[row].key;
    if (row == 0 || state.selectedKeys.count(clickedKey) == 0) {
        SelectSingleExplorerRow(*panel, row);
    } else {
        state.selectedKey = clickedKey;
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    activePanelId_ = panel->id;
    press_ = PressState{};
    OpenContextMenu(*panel, x, y);
    return actionMenu_.open;
}

void EditorWorkspace::LayoutActionMenu() {
    if (!actionMenu_.open) {
        return;
    }
    Panel* panel = FindPanel(actionMenu_.panelId);
    const bool explorerMenu = actionMenu_.kind == ContextMenuKind::Explorer;
    const bool sceneMenu = !explorerMenu;
    const bool outlinerMenu = actionMenu_.kind == ContextMenuKind::Outliner;
    const bool outlinerParentMenu = actionMenu_.kind == ContextMenuKind::OutlinerParent;
    const bool validPanel =
        panel && (explorerMenu
                      ? panel->type == PanelType::FileExplorer
                      : (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
                         (outlinerMenu || actionMenu_.kind == ContextMenuKind::SceneAdd ||
                                  outlinerParentMenu
                              ? panel->scene.loaded
                              : true)));
    if (!validPanel) {
        DismissActionMenu();
        return;
    }
    const int count = ContextMenuItemCount();
    const float itemHeight = S(32.0f);
    const float padding = S(6.0f);
    const float separator = S(9.0f);
    const float preferredWidth =
        actionMenu_.kind == ContextMenuKind::SceneAdd
            ? 168.0f
            : (outlinerParentMenu ? 232.0f : (outlinerMenu ? 214.0f : 196.0f));
    const float menuWidth =
        std::min(S(preferredWidth), std::max(S(120.0f), width_ - S(12.0f)));
    float menuHeight = padding * 2.0f + itemHeight * static_cast<float>(count);
    for (int i = 0; i < count; ++i) {
        if (ContextMenuHasSeparatorAfter(i)) {
            menuHeight += separator;
        }
    }
    const Rect area = WorkArea();
    float x = actionMenu_.anchorX + S(2.0f);
    if (x + menuWidth > area.right() - S(6.0f)) {
        x = actionMenu_.anchorX - menuWidth - S(2.0f);
    }
    float y = actionMenu_.anchorY + S(2.0f);
    if (y + menuHeight > area.bottom() - S(6.0f)) {
        y = actionMenu_.anchorY - menuHeight - S(2.0f);
    }
    const float minX = area.x + S(6.0f);
    const float maxX = std::max(minX, area.right() - menuWidth - S(6.0f));
    const float minY = area.y + S(4.0f);
    const float maxY = std::max(minY, area.bottom() - menuHeight - S(6.0f));
    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);
    actionMenu_.rect = {x, y, menuWidth, menuHeight};
    float itemY = y + padding;
    for (int i = 0; i < kMaxActionMenuItems; ++i) {
        actionMenu_.items[i] = {};
        actionMenu_.enabled[i] = false;
    }
    for (int i = 0; i < kMaxSubmenuItems; ++i) {
        actionMenu_.submenuItems[i] = {};
        actionMenu_.submenuEnabled[i] = false;
        actionMenu_.childItems[i] = {};
        actionMenu_.childEnabled[i] = false;
    }
    for (int i = 0; i < count; ++i) {
        actionMenu_.items[i] = {x + padding, itemY, menuWidth - padding * 2.0f, itemHeight};
        itemY += itemHeight;
        if (ContextMenuHasSeparatorAfter(i)) {
            itemY += separator;
        }
    }
    const int subCount = ContextMenuSubmenuCount();
    if (actionMenu_.submenuOpen && subCount > 0 && actionMenu_.submenuParentItem >= 0 &&
        actionMenu_.submenuParentItem < count) {
        float desiredSubWidth = S(156.0f);
        for (int i = 0; i < subCount; ++i) {
            desiredSubWidth =
                std::max(desiredSubWidth,
                         fonts_.Measure(ContextMenuSubmenuLabel(i), kFaceRegular, Px(13.0f)) +
                             S(34.0f));
        }
        const float subWidth =
            std::min(desiredSubWidth, std::max(S(100.0f), width_ - S(12.0f)));
        const float subHeight = padding * 2.0f + itemHeight * static_cast<float>(subCount);
        // Flyouts sit flush against the panel they come from, so the first and
        // second level read as one connected surface instead of two floating
        // panels separated by a slit.
        float subX = actionMenu_.rect.right();
        if (subX + subWidth > area.right() - S(6.0f)) {
            subX = actionMenu_.rect.x - subWidth;
        }
        subX = std::clamp(subX, area.x + S(4.0f),
                          std::max(area.x + S(4.0f), area.right() - subWidth - S(6.0f)));
        // Line the submenu's first row up with the parent item's row. The
        // panel frame has its own top padding, so subtract it from the
        // anchor row instead of aligning the two frames.
        float subY = actionMenu_.items[actionMenu_.submenuParentItem].y - padding;
        subY = std::clamp(subY, area.y + S(4.0f),
                          std::max(area.y + S(4.0f), area.bottom() - subHeight - S(6.0f)));
        actionMenu_.submenuRect = {subX, subY, subWidth, subHeight};
        float subItemY = subY + padding;
        for (int i = 0; i < subCount; ++i) {
            actionMenu_.submenuItems[i] = {subX + padding, subItemY,
                                           subWidth - padding * 2.0f, itemHeight};
            actionMenu_.submenuEnabled[i] = true;
            subItemY += itemHeight;
        }
        const int childCount = ContextMenuChildCount();
        if (actionMenu_.childOpen && childCount > 0 &&
            actionMenu_.childParentSubItem >= 0 &&
            actionMenu_.childParentSubItem < subCount) {
            float desiredChildWidth = S(148.0f);
            for (int i = 0; i < childCount; ++i) {
                desiredChildWidth =
                    std::max(desiredChildWidth,
                             fonts_.Measure(ContextMenuChildLabel(i), kFaceRegular, Px(13.0f)) +
                                 S(34.0f));
            }
            const float childWidth =
                std::min(desiredChildWidth, std::max(S(100.0f), width_ - S(12.0f)));
            const float childHeight =
                padding * 2.0f + itemHeight * static_cast<float>(childCount);
            // Keep the third-level flyout on the far side of the submenu
            // from the primary menu. When the submenu had to open to the
            // left, opening the child to the right would draw it on top of
            // the primary menu instead of continuing outward to the left.
            const bool submenuLeftOfPrimary =
                actionMenu_.submenuRect.right() <= actionMenu_.rect.x + S(0.5f);
            float childX = S(0.0f);
            if (submenuLeftOfPrimary) {
                childX = actionMenu_.submenuRect.x - childWidth;
            } else {
                childX = actionMenu_.submenuRect.right();
                if (childX + childWidth > area.right() - S(6.0f)) {
                    childX = actionMenu_.submenuRect.x - childWidth;
                }
            }
            childX = std::clamp(childX, area.x + S(4.0f),
                                std::max(area.x + S(4.0f),
                                         area.right() - childWidth - S(6.0f)));
            float childY =
                actionMenu_.submenuItems[actionMenu_.childParentSubItem].y - padding;
            childY = std::clamp(childY, area.y + S(4.0f),
                                std::max(area.y + S(4.0f),
                                         area.bottom() - childHeight - S(6.0f)));
            actionMenu_.childRect = {childX, childY, childWidth, childHeight};
            float childItemY = childY + padding;
            for (int i = 0; i < childCount; ++i) {
                actionMenu_.childItems[i] = {childX + padding, childItemY,
                                             childWidth - padding * 2.0f, itemHeight};
                actionMenu_.childEnabled[i] = true;
                childItemY += itemHeight;
            }
        } else {
            actionMenu_.childRect = {};
        }
    } else {
        actionMenu_.submenuRect = {};
        actionMenu_.childRect = {};
    }
    if (outlinerMenu) {
        SceneUiState& state = panel->scene;
        const bool canEdit = OutlinerCanEditSelection(*panel);
        actionMenu_.enabled[static_cast<int>(OutlinerAction::AddObject)] = true;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::NewCollection)] = true;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::SetChildObject)] =
            !actionMenu_.parentChildIds.empty() && actionMenu_.parentTargetId >= 0;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Copy)] = canEdit;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Cut)] = canEdit;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Paste)] =
            !outlinerClipboard_.Empty();
        actionMenu_.enabled[static_cast<int>(OutlinerAction::SelectAll)] =
            panel->scene.doc.IsCollection(actionMenu_.contextCollectionId) &&
            (actionMenu_.contextRowId == actionMenu_.contextCollectionId ||
             actionMenu_.contextRowId < 0);
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Rename)] =
            OutlinerRenameTarget(*panel) >= 0;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Delete)] = canEdit;
        (void)state;
        return;
    }
    if (sceneMenu) {
        if (outlinerParentMenu) {
            for (int i = 0; i < count; ++i) {
                actionMenu_.enabled[i] = !actionMenu_.parentChildIds.empty() &&
                                         actionMenu_.parentTargetId >= 0;
            }
            return;
        }
        for (int i = 0; i < count; ++i) {
            actionMenu_.enabled[i] = true;
        }
        if (actionMenu_.kind == ContextMenuKind::Scene) {
            // Unavailable shade actions are omitted from the menu entirely
            // (ContextMenuItemCount / ContextMenuLabel), so every visible
            // entry is enabled.
            for (int i = 0; i < count; ++i) {
                actionMenu_.enabled[i] = true;
            }
        }
        return;
    }
    const VisibleRow* selected = SelectedExplorerRow(*panel);
    const std::vector<std::filesystem::path> selectedPaths = SelectedExplorerPaths(*panel);
    const bool canEdit = !selectedPaths.empty();
    const bool canRename = SelectedExplorerRows(*panel).size() == 1 && selected &&
                           !selected->root;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::NewFile)] = panel->explorer.rootValid;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::NewFolder)] = panel->explorer.rootValid;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Copy)] = canEdit;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Cut)] = canEdit;
    bool canPaste = false;
    if (!clipboardPaths_.empty() && panel->explorer.rootValid) {
        const std::filesystem::path targetDirectory = ExplorerTargetDirectory(*panel);
        for (const std::filesystem::path& source : clipboardPaths_) {
            if (CanPastePathInto(source, targetDirectory, clipboardCut_)) {
                canPaste = true;
                break;
            }
        }
    }
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Paste)] = canPaste;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Rename)] = canRename;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Delete)] = canEdit;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Refresh)] = true;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::EditRoot)] =
        panel->explorer.rootValid && selected && selected->root;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::ShowInExplorer)] =
        selected != nullptr && (selected->root ? panel->explorer.rootValid : !selectedPaths.empty());
}

void EditorWorkspace::UpdateActionMenuInput(const UiInput& input) {
    Panel* panel = FindPanel(actionMenu_.panelId);
    if (!panel) {
        DismissActionMenu();
        return;
    }
    LayoutActionMenu();
    if (!actionMenu_.open) {
        return;
    }
    // Keyboard shortcuts keep working while their context menu is still on
    // screen (for example pressing Ctrl+Alt+M right after opening the
    // outliner menu instead of clicking the entry).
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        if (MatchesShortcut(input, ShortcutAction::OutlinerNewCollection)) {
            Panel* target = panel;
            const int targetCollection = actionMenu_.contextCollectionId;
            DismissActionMenu();
            if (target) {
                (void)AddOutlinerNewCollection(*target, targetCollection);
            }
            return;
        }
        if (MatchesShortcut(input, ShortcutAction::OutlinerAddObject)) {
            Panel* target = panel;
            const float x = mouseX_;
            const float y = mouseY_;
            DismissActionMenu();
            if (target) {
                OpenOutlinerObjectMenu(*target, x, y);
            }
            return;
        }
    } else if (actionMenu_.kind == ContextMenuKind::Explorer) {
        if (MatchesShortcut(input, ShortcutAction::ExplorerNewFile) ||
            MatchesShortcut(input, ShortcutAction::ExplorerNewFolder)) {
            const bool newFile = MatchesShortcut(input, ShortcutAction::ExplorerNewFile);
            Panel* target = panel;
            DismissActionMenu();
            if (target) {
                (void)StartExplorerAction(*target, newFile ? ExplorerAction::NewFile
                                                           : ExplorerAction::NewFolder);
            }
            return;
        }
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        DismissActionMenu();
        return;
    }
    const float mx = input.mouseX;
    const float my = input.mouseY;
    auto inside = [&](const Rect& rect) {
        return rect.w > 0.0f && rect.h > 0.0f && rect.contains(mx, my);
    };
    const bool hasSubmenus = actionMenu_.kind == ContextMenuKind::Scene ||
                             actionMenu_.kind == ContextMenuKind::SceneAdd ||
                             actionMenu_.kind == ContextMenuKind::Outliner;
    if (hasSubmenus) {
        int desiredParent = -1;
        for (int i = 0; i < ContextMenuItemCount(); ++i) {
            if (ContextMenuItemHasSubmenu(i) && inside(actionMenu_.items[i])) {
                desiredParent = i;
                break;
            }
        }
        if (actionMenu_.submenuOpen && actionMenu_.submenuParentItem >= 0 &&
            actionMenu_.submenuParentItem < ContextMenuItemCount()) {
            const Rect anchor = actionMenu_.items[actionMenu_.submenuParentItem];
            const Rect submenu = actionMenu_.submenuRect;
            const bool overSub = inside(submenu);
            // Corridor between the hovered primary row and the submenu.
            // The submenu may open on either side of the primary menu, so
            // the bridge has to start at the submenu's real edge instead of
            // assuming it is always on the right. Otherwise the gap between
            // a left-hand submenu and the primary menu belongs to neither
            // rect, and the submenu closes just before the pointer reaches it.
            bool overBridge = false;
            if (submenu.w > 0.0f && submenu.h > 0.0f && anchor.w > 0.0f) {
                const float yMin = std::min(anchor.y, submenu.y) - S(4.0f);
                const float yMax =
                    std::max(anchor.bottom(), submenu.bottom()) + S(4.0f);
                if (submenu.x >= anchor.right() - S(1.0f)) {
                    overBridge = mx >= anchor.right() - S(6.0f) &&
                                 mx <= submenu.x + S(2.0f) &&
                                 my >= yMin && my <= yMax;
                } else if (submenu.right() <= anchor.x + S(1.0f)) {
                    overBridge = mx >= submenu.right() - S(2.0f) &&
                                 mx <= anchor.x + S(6.0f) &&
                                 my >= yMin && my <= yMax;
                }
            }
            const bool overChild =
                actionMenu_.childOpen && inside(actionMenu_.childRect);
            if (overSub || overBridge || overChild) {
                desiredParent = actionMenu_.submenuParentItem;
            }
        }
        if (desiredParent >= 0) {
            if (!actionMenu_.submenuOpen ||
                actionMenu_.submenuParentItem != desiredParent) {
                actionMenu_.submenuOpen = true;
                actionMenu_.submenuParentItem = desiredParent;
                actionMenu_.pressedSubmenuItem = -1;
                actionMenu_.childOpen = false;
                actionMenu_.childParentSubItem = -1;
                actionMenu_.pressedChildItem = -1;
                LayoutActionMenu();
            }
        } else if (actionMenu_.submenuOpen) {
            actionMenu_.submenuOpen = false;
            actionMenu_.submenuParentItem = -1;
            actionMenu_.pressedSubmenuItem = -1;
            actionMenu_.childOpen = false;
            actionMenu_.childParentSubItem = -1;
            actionMenu_.pressedChildItem = -1;
            LayoutActionMenu();
        }
        // Third level: the four light types under the 光源 category entry of
        // the object chooser.
        if (actionMenu_.submenuOpen && ContextMenuSubmenuCount() > 0) {
            int desiredChildParent = -1;
            if (actionMenu_.childOpen && actionMenu_.childParentSubItem >= 0 &&
                actionMenu_.childParentSubItem < ContextMenuSubmenuCount()) {
                const Rect anchor = actionMenu_.submenuItems[actionMenu_.childParentSubItem];
                const bool overChild = inside(actionMenu_.childRect);
                const bool verticalOverlap =
                    my >= std::min(anchor.y, actionMenu_.childRect.y) - S(4.0f) &&
                    my <= std::max(anchor.bottom(), actionMenu_.childRect.bottom()) + S(4.0f);
                const bool horizontalBridge =
                    actionMenu_.childRect.x >= actionMenu_.submenuRect.right() - S(1.0f)
                        ? (mx >= actionMenu_.submenuRect.right() - S(6.0f) &&
                           mx <= actionMenu_.childRect.x + S(2.0f))
                        : (mx <= actionMenu_.submenuRect.x + S(6.0f) &&
                           mx >= actionMenu_.childRect.right() - S(2.0f));
                if (overChild || (verticalOverlap && horizontalBridge)) {
                    desiredChildParent = actionMenu_.childParentSubItem;
                }
            }
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (ContextMenuSubmenuItemHasChild(i) && inside(actionMenu_.submenuItems[i])) {
                    desiredChildParent = i;
                    break;
                }
            }
            if (desiredChildParent >= 0) {
                if (!actionMenu_.childOpen ||
                    actionMenu_.childParentSubItem != desiredChildParent) {
                    actionMenu_.childOpen = true;
                    actionMenu_.childParentSubItem = desiredChildParent;
                    actionMenu_.pressedChildItem = -1;
                    LayoutActionMenu();
                }
            } else if (actionMenu_.childOpen) {
                actionMenu_.childOpen = false;
                actionMenu_.childParentSubItem = -1;
                actionMenu_.pressedChildItem = -1;
                LayoutActionMenu();
            }
        } else if (actionMenu_.childOpen) {
            actionMenu_.childOpen = false;
            actionMenu_.childParentSubItem = -1;
            actionMenu_.pressedChildItem = -1;
            LayoutActionMenu();
        }
    }
    if (input.mousePressed) {
        const bool inPrimary = inside(actionMenu_.rect);
        const bool inSubmenu = actionMenu_.submenuOpen && inside(actionMenu_.submenuRect);
        const bool inChild = actionMenu_.childOpen && inside(actionMenu_.childRect);
        actionMenu_.dismissPressed = !inPrimary && !inSubmenu && !inChild;
        actionMenu_.pressedItem = -1;
        actionMenu_.pressedSubmenuItem = -1;
        actionMenu_.pressedChildItem = -1;
        if (inChild) {
            for (int i = 0; i < ContextMenuChildCount(); ++i) {
                if (inside(actionMenu_.childItems[i])) {
                    actionMenu_.pressedChildItem = i;
                    break;
                }
            }
        } else if (inSubmenu) {
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (inside(actionMenu_.submenuItems[i])) {
                    if (ContextMenuSubmenuItemHasChild(i)) {
                        // Clicking 光源 opens its right-hand light flyout.
                        actionMenu_.childOpen = true;
                        actionMenu_.childParentSubItem = i;
                        actionMenu_.pressedChildItem = -1;
                        LayoutActionMenu();
                    } else {
                        actionMenu_.pressedSubmenuItem = i;
                    }
                    break;
                }
            }
        } else if (inPrimary) {
            for (int i = 0; i < ContextMenuItemCount(); ++i) {
                if (inside(actionMenu_.items[i])) {
                    if (ContextMenuItemHasSubmenu(i)) {
                        // Clicking a submenu entry opens its right-hand flyout.
                        actionMenu_.submenuOpen = true;
                        actionMenu_.submenuParentItem = i;
                        actionMenu_.pressedSubmenuItem = -1;
                        actionMenu_.childOpen = false;
                        actionMenu_.childParentSubItem = -1;
                        actionMenu_.pressedChildItem = -1;
                        LayoutActionMenu();
                    } else {
                        actionMenu_.pressedItem = i;
                    }
                    break;
                }
            }
        }
    }
    if (input.mouseReleased) {
        const bool dismissPressed = actionMenu_.dismissPressed;
        const int pressedItem = actionMenu_.pressedItem;
        const int pressedSubmenuItem = actionMenu_.pressedSubmenuItem;
        const int pressedChildItem = actionMenu_.pressedChildItem;
        actionMenu_.dismissPressed = false;
        actionMenu_.pressedItem = -1;
        actionMenu_.pressedSubmenuItem = -1;
        actionMenu_.pressedChildItem = -1;
        const bool inPrimary = inside(actionMenu_.rect);
        const bool inSubmenu = actionMenu_.submenuOpen && inside(actionMenu_.submenuRect);
        const bool inChild = actionMenu_.childOpen && inside(actionMenu_.childRect);
        if (dismissPressed && !inPrimary && !inSubmenu && !inChild) {
            DismissActionMenu();
            return;
        }
        if (pressedChildItem >= 0 && pressedChildItem < ContextMenuChildCount() &&
            actionMenu_.childItems[pressedChildItem].contains(mx, my) &&
            actionMenu_.childEnabled[pressedChildItem]) {
            // Child menu entries: 光源 lists the four lights (1..4), 形状
            // lists 正方体 / 球体 (5..6) and 平面 lists 平面 / 圆形 / 圆环
            // (8..10).  Circle and Ring open their 顶点数 panel first.
            int choice = -1;
            if (actionMenu_.childParentSubItem == 2) {
                switch (pressedChildItem) {
                case 0:
                    choice = 5;
                    break;
                case 1:
                    choice = 6;
                    break;
                case 2:
                    choice = 18;
                    break;
                case 3:
                    choice = 19;
                    break;
                default:
                    break;
                }
            } else if (actionMenu_.childParentSubItem == 4) {
                choice = pressedChildItem == 0 ? 8
                                               : (pressedChildItem == 1
                                                      ? 9
                                                      : (pressedChildItem == 2 ? 10 : -1));
            } else if (actionMenu_.childParentSubItem == 5) {
                choice = pressedChildItem >= 0 && pressedChildItem < 7
                             ? 11 + pressedChildItem
                             : -1;
            } else {
                choice = 1 + pressedChildItem;
            }
            if (actionMenu_.childParentSubItem >= 6) {
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                const std::string typeId = PluginObjectTypeIdForMenu(
                    actionMenu_.childParentSubItem - 6, pressedChildItem);
                DismissActionMenu();
                if (targetPanel && !typeId.empty()) {
                    (void)AddPluginObjectInCollection(*targetPanel, targetCollection, typeId);
                }
                return;
            }
            const int targetCollection = actionMenu_.contextCollectionId;
            Panel* targetPanel = FindPanel(actionMenu_.panelId);
            DismissActionMenu();
            if (targetPanel && choice >= 0) {
                ExecuteSceneAdd(*targetPanel, targetCollection, choice);
            }
            return;
        }
        if (pressedSubmenuItem >= 0 && pressedSubmenuItem < ContextMenuSubmenuCount() &&
            actionMenu_.submenuItems[pressedSubmenuItem].contains(mx, my) &&
            actionMenu_.submenuEnabled[pressedSubmenuItem]) {
            const ContextMenuKind kind = actionMenu_.kind;
            const int parentItem = actionMenu_.submenuParentItem;
            if (kind == ContextMenuKind::SceneAdd) {
                // Ctrl+Alt+N opens the object chooser: 光源 directly lists the
                // four lights, 形状 lists 正方体 / 球体 and 平面 lists
                // 平面 / 圆形 / 圆环.
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                int choice = -1;
                if (parentItem == 1) {
                    choice = pressedSubmenuItem >= 0 && pressedSubmenuItem < 4
                                 ? 1 + pressedSubmenuItem
                                 : -1;
                } else if (parentItem == 2) {
                    switch (pressedSubmenuItem) {
                    case 0:
                        choice = 5;
                        break;
                    case 1:
                        choice = 6;
                        break;
                    case 2:
                        choice = 18;
                        break;
                    case 3:
                        choice = 19;
                        break;
                    default:
                        break;
                    }
                } else if (parentItem == 4) {
                    // 平面 lists 平面 / 圆形 / 圆环.  Circle and Ring open
                    // their 顶点数 panel with the default requested count.
                    choice = pressedSubmenuItem >= 0 && pressedSubmenuItem < 3
                                 ? 8 + pressedSubmenuItem
                                 : -1;
                } else if (parentItem == 5) {
                    // UI lists 面板 and the six widgets.
                    choice = pressedSubmenuItem >= 0 && pressedSubmenuItem < 7
                                 ? 11 + pressedSubmenuItem
                                 : -1;
                }
                if (parentItem >= 6) {
                    const std::string typeId = PluginObjectTypeIdForMenu(
                        parentItem - 6, pressedSubmenuItem);
                    DismissActionMenu();
                    if (targetPanel && !typeId.empty()) {
                        (void)AddPluginObjectInCollection(*targetPanel, targetCollection,
                                                          typeId);
                    }
                    return;
                }
                DismissActionMenu();
                if (targetPanel && choice >= 0) {
                    ExecuteSceneAdd(*targetPanel, targetCollection, choice);
                }
            } else if (kind == ContextMenuKind::Scene ||
                       (kind == ContextMenuKind::Outliner &&
                        parentItem == static_cast<int>(OutlinerAction::AddObject))) {
                // Object chooser submenu: entry 0 is 空物体 and entry 3 is the
                // ungrouped 相机. Entries 1/2/4 (光源 / 形状 / 平面) are
                // handled by the child flyout above.
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel && (pressedSubmenuItem == 0 || pressedSubmenuItem == 3)) {
                    ExecuteSceneAdd(*targetPanel, targetCollection,
                                    pressedSubmenuItem == 0 ? 0 : 7);
                }
            } else if ((kind == ContextMenuKind::Outliner &&
                        parentItem == static_cast<int>(OutlinerAction::SetChildObject)) ||
                       kind == ContextMenuKind::OutlinerParent) {
                const SceneParentMode mode = static_cast<SceneParentMode>(pressedSubmenuItem);
                const int parentId = actionMenu_.parentTargetId;
                const std::vector<int> childIds = actionMenu_.parentChildIds;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    (void)ApplyOutlinerParentMode(*targetPanel, parentId, childIds, mode);
                }
            }
            return;
        }
        switch (actionMenu_.kind) {
        case ContextMenuKind::Scene: {
            const int count = ContextMenuItemCount();
            bool canSmooth = false;
            bool canFlatten = false;
            bool canAutoSmooth = false;
            SceneContextShadeState(canSmooth, canFlatten, canAutoSmooth);
            const bool canJoin = SceneSelectionCanJoin(actionMenu_.panelId);
            const int joinIndex = 3;
            const int debugHudIndex = 3 + (canJoin ? 1 : 0) + SceneContextShadeCount();
            const int settingsIndex = debugHudIndex + 1;
            const int resetViewIndex = count - 1;
            if (pressedItem >= 1 && pressedItem < count &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                if (pressedItem == 1 || pressedItem == 2) {
                    const int targetPanel = actionMenu_.panelId;
                    const bool link = pressedItem == 2;
                    DismissActionMenu();
                    if (onPickSceneReference) {
                        std::filesystem::path initial;
                        if (Panel* target = FindPanel(targetPanel)) {
                            initial = target->scenePath.parent_path();
                        }
                        onPickSceneReference(targetPanel, link, initial);
                    }
                    return;
                }
                if (canJoin && pressedItem == joinIndex) {
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    (void)JoinSelectedSceneObjects(targetPanel);
                    return;
                }
                if (pressedItem == settingsIndex) {
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    if (onOpenSceneSettings) {
                        onOpenSceneSettings(targetPanel);
                    }
                    return;
                }
                if (pressedItem == debugHudIndex) {
                    Panel* target = FindPanel(actionMenu_.panelId);
                    DismissActionMenu();
                    if (target != nullptr && target->type == PanelType::SceneEditor) {
                        target->view.debugHud = !target->view.debugHud;
                    }
                    return;
                }
                if (pressedItem == resetViewIndex) {
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    if (Panel* target = FindPanel(targetPanel);
                        target != nullptr && target->type == PanelType::SceneEditor) {
                        ResetSceneView(*target);
                    }
                    return;
                }
                if (pressedItem >= 3 + (canJoin ? 1 : 0)) {
                    // The visible shade entries are packed in this fixed order
                    // after 添加 / 追加 / 关联 / [合并]: 平滑着色, 平直着色,
                    // 自动平滑着色. Each unavailable entry is omitted.
                    int shadeAction = -1;
                    int cursor = 3 + (canJoin ? 1 : 0);
                    if (canSmooth) {
                        if (pressedItem == cursor) {
                            shadeAction = 0;
                        }
                        ++cursor;
                    }
                    if (canFlatten) {
                        if (pressedItem == cursor) {
                            shadeAction = 1;
                        }
                        ++cursor;
                    }
                    if (canAutoSmooth) {
                        if (pressedItem == cursor) {
                            shadeAction = 2;
                        }
                        ++cursor;
                    }
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    if (Panel* target = FindPanel(targetPanel)) {
                        if (shadeAction == 0) {
                            (void)SetSelectedSceneObjectsSmoothShading(target->id, true);
                        } else if (shadeAction == 1) {
                            (void)SetSelectedSceneObjectsSmoothShading(target->id, false);
                        } else if (shadeAction == 2) {
                            (void)SetSelectedSceneObjectsAutoSmoothShading(target->id);
                        }
                    }
                    return;
                }
                DismissActionMenu();
            }
            return;
        }
        case ContextMenuKind::SceneAdd: {
            if ((pressedItem == 0 || pressedItem == 3) && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    ExecuteSceneAdd(*targetPanel, targetCollection, pressedItem == 0 ? 0 : 7);
                }
            }
            return;
        }
        case ContextMenuKind::Outliner: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const OutlinerAction action = static_cast<OutlinerAction>(pressedItem);
                DismissActionMenu();
                if (Panel* targetPanel = FindPanel(panel->id)) {
                    ExecuteOutlinerAction(*targetPanel, action);
                }
            }
            return;
        }
        case ContextMenuKind::OutlinerParent: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const SceneParentMode mode = static_cast<SceneParentMode>(pressedItem);
                const int parentId = actionMenu_.parentTargetId;
                const std::vector<int> childIds = actionMenu_.parentChildIds;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    (void)ApplyOutlinerParentMode(*targetPanel, parentId, childIds, mode);
                }
            }
            return;
        }
        case ContextMenuKind::SceneDrop: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const int targetPanelId = actionMenu_.panelId;
                const std::filesystem::path sourcePath = actionMenu_.sceneDropPath;
                const bool link = pressedItem == 1;
                DismissActionMenu();
                Panel* target = FindPanel(targetPanelId);
                if (target != nullptr && target->type == PanelType::SceneEditor &&
                    !sourcePath.empty()) {
                    std::string error;
                    if (link) {
                        (void)LinkSceneFromFile(target->id, sourcePath, &error);
                    } else {
                        int targetCollection = target->scene.activeCollection;
                        if (!target->scene.doc.IsCollection(targetCollection) ||
                            target->scene.doc.SceneCollectionIsLinked(targetCollection)) {
                            targetCollection = target->scene.doc.RootCollection();
                        }
                        (void)AppendSceneFromFile(target->id, sourcePath, targetCollection,
                                                  &error);
                    }
                    if (!error.empty()) {
                        LogWarn("Scene drop failed: %s", error.c_str());
                    }
                }
            }
            return;
        }
        case ContextMenuKind::Explorer:
            break;
        }
        if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
            actionMenu_.items[pressedItem].contains(mx, my) &&
            actionMenu_.enabled[pressedItem]) {
            const ExplorerAction action = static_cast<ExplorerAction>(pressedItem);
            DismissActionMenu();
            ExecuteExplorerAction(*panel, action);
        }
    }
}

void EditorWorkspace::ExecuteExplorerAction(Panel& panel, ExplorerAction action) {
    if (panel.type != PanelType::FileExplorer) {
        return;
    }
    if (action == ExplorerAction::Refresh) {
        RefreshExplorer(panel);
        return;
    }
    if (action == ExplorerAction::Copy || action == ExplorerAction::Cut) {
        CopyOrCutExplorerSelection(panel, action == ExplorerAction::Cut);
        return;
    }
    if (action == ExplorerAction::Paste) {
        PasteExplorerClipboard(panel);
        return;
    }
    if (action == ExplorerAction::ShowInExplorer) {
        const std::vector<std::filesystem::path> paths = SelectedExplorerPaths(panel);
        if (!paths.empty()) {
            platform::RevealInExplorer(paths.front());
        } else if (panel.explorer.rootValid) {
            platform::RevealInExplorer(panel.explorer.root);
        }
        return;
    }
    StartExplorerAction(panel, action);
}

bool EditorWorkspace::StartExplorerAction(Panel& panel, ExplorerAction action) {
    {
        const char* actionName = "unknown";
        switch (action) {
        case ExplorerAction::NewFile: actionName = "new_file"; break;
        case ExplorerAction::NewFolder: actionName = "new_folder"; break;
        case ExplorerAction::Copy: actionName = "copy"; break;
        case ExplorerAction::Cut: actionName = "cut"; break;
        case ExplorerAction::Paste: actionName = "paste"; break;
        case ExplorerAction::Rename: actionName = "rename"; break;
        case ExplorerAction::Delete: actionName = "delete"; break;
        case ExplorerAction::Refresh: actionName = "refresh"; break;
        case ExplorerAction::EditRoot: actionName = "edit_root"; break;
        case ExplorerAction::ShowInExplorer: actionName = "show_in_explorer"; break;
        default: break;
        }
        nlohmann::json payload;
        payload["panel"] = panel.id;
        payload["action"] = actionName;
        nlohmann::json paths = nlohmann::json::array();
        for (const std::filesystem::path& path : SelectedExplorerPaths(panel)) {
            paths.push_back(platform::PathToUtf8(path));
        }
        payload["paths"] = std::move(paths);
        const std::string hooked =
            Plugins().RunHostHook("explorer.before_action", payload.dump());
        try {
            const nlohmann::json result = nlohmann::json::parse(hooked);
            if (result.is_object() && result.value("cancel", false)) return false;
        } catch (...) {
        }
    }
    switch (action) {
    case ExplorerAction::NewFile:
        return StartInlineNewEntry(panel, InlineEditKind::NewFile);
    case ExplorerAction::NewFolder:
        return StartInlineNewEntry(panel, InlineEditKind::NewFolder);
    case ExplorerAction::Rename:
        return StartInlineRename(panel);
    case ExplorerAction::Delete:
        DeleteExplorerSelection(panel, false);
        return true;
    case ExplorerAction::Copy:
    case ExplorerAction::Cut:
    case ExplorerAction::Paste:
    case ExplorerAction::Refresh:
        break;
    case ExplorerAction::EditRoot:
        return StartInlineRootEdit(panel);
    case ExplorerAction::ShowInExplorer:
        break;
    case ExplorerAction::Count:
        break;
    }
    return false;
}
