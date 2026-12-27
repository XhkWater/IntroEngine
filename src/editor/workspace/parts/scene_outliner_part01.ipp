namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;
constexpr float kOutlinerRowHeight = 26.0f;
constexpr float kOutlinerHeaderHeight = 30.0f;
constexpr float kOutlinerBaseIndent = 10.0f;
constexpr float kOutlinerIndent = 14.0f;
constexpr double kOutlinerDoubleClickSeconds = 0.45;
constexpr double kOutlinerTypeAheadSeconds = 1.0;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

std::string LowerAsciiCopy(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool NameLess(const std::string& a, int idA, const std::string& b, int idB) {
    const std::string la = LowerAsciiCopy(a);
    const std::string lb = LowerAsciiCopy(b);
    if (la != lb) {
        return la < lb;
    }
    if (a != b) {
        return a < b;
    }
    return idA < idB;
}

const char* OutlinerActionLabel(OutlinerAction action) {
    switch (action) {
    case OutlinerAction::AddObject:
        return "添加物体";
    case OutlinerAction::NewCollection:
        return "新建集合";
    case OutlinerAction::SetChildObject:
        return "设置子物体";
    case OutlinerAction::Copy:
        return "复制";
    case OutlinerAction::Cut:
        return "剪切";
    case OutlinerAction::Paste:
        return "粘贴";
    case OutlinerAction::Rename:
        return "重命名";
    case OutlinerAction::Delete:
        return "删除";
    case OutlinerAction::Count:
        break;
    }
    return "";
}

ShortcutAction OutlinerShortcutAction(OutlinerAction action) {
    switch (action) {
    case OutlinerAction::AddObject:
        return ShortcutAction::OutlinerAddObject;
    case OutlinerAction::NewCollection:
        return ShortcutAction::OutlinerNewCollection;
    case OutlinerAction::SetChildObject:
        return ShortcutAction::OutlinerSetChildObject;
    case OutlinerAction::Copy:
        return ShortcutAction::OutlinerCopy;
    case OutlinerAction::Cut:
        return ShortcutAction::OutlinerCut;
    case OutlinerAction::Paste:
        return ShortcutAction::OutlinerPaste;
    case OutlinerAction::Rename:
        return ShortcutAction::OutlinerRename;
    case OutlinerAction::Delete:
        return ShortcutAction::OutlinerDelete;
    default:
        return ShortcutAction::Count;
    }
}

bool OutlinerHasSeparatorAfter(int index) {
    return index == static_cast<int>(OutlinerAction::NewCollection) ||
           index == static_cast<int>(OutlinerAction::Paste);
}

SceneEditorCamera CaptureSceneEditorCamera(const SceneViewState& view) {
    SceneEditorCamera camera;
    const float cp = std::cos(view.pitch);
    const float sp = std::sin(view.pitch);
    const float cy = std::cos(view.yaw);
    const float sy = std::sin(view.yaw);
    const Vec3 offset{cp * sy, -cp * cy, sp};
    camera.position = {view.target.x + offset.x * view.distance,
                       view.target.y + offset.y * view.distance,
                       view.target.z + offset.z * view.distance};
    camera.direction = {-offset.x, -offset.y, -offset.z};
    camera.distance = view.distance;
    camera.yaw = view.yaw;
    camera.pitch = view.pitch;
    camera.hasOrbitAngles = true;
    camera.perspective = view.perspective;
    camera.valid = std::isfinite(camera.position.x) && std::isfinite(camera.position.y) &&
                   std::isfinite(camera.position.z) && std::isfinite(camera.direction.x) &&
                   std::isfinite(camera.direction.y) && std::isfinite(camera.direction.z) &&
                   std::isfinite(camera.distance) && camera.distance > 0.0f;
    return camera;
}

void ApplySceneEditorCamera(SceneViewState& view, const SceneEditorCamera& camera) {
    if (!camera.valid) {
        return;
    }
    float yaw = camera.yaw;
    float pitch = camera.pitch;
    if (!camera.hasOrbitAngles) {
        // Hand-written files may provide only position + direction. Derive the
        // equivalent orbit angles from the facing vector.
        const Vec3 orbitOffset{-camera.direction.x, -camera.direction.y,
                               -camera.direction.z};
        const float horizontal = std::sqrt(orbitOffset.x * orbitOffset.x +
                                           orbitOffset.y * orbitOffset.y);
        yaw = std::atan2(orbitOffset.x, -orbitOffset.y);
        pitch = std::atan2(orbitOffset.z, horizontal);
    }
    view.animating = false;
    view.animFromYaw = 0.0f;
    view.animFromPitch = 0.0f;
    view.animToYaw = 0.0f;
    view.animToPitch = 0.0f;
    view.animFinalYaw = 0.0f;
    view.animElapsed = 0.0f;
    view.animLastTime = 0.0;
    view.yaw = yaw;
    view.pitch = std::clamp(pitch, -kPi * 0.5f, kPi * 0.5f);
    view.distance = camera.distance;
    view.perspective = camera.perspective;
    // The orbit eye is target + viewOffset * distance and viewOffset is
    // -direction, so target = eye + direction * distance.
    view.target = {camera.position.x + camera.direction.x * camera.distance,
                   camera.position.y + camera.direction.y * camera.distance,
                   camera.position.z + camera.direction.z * camera.distance};
}

bool SameSceneEditorCamera(const SceneEditorCamera& a, const SceneEditorCamera& b) {
    if (a.valid != b.valid || a.perspective != b.perspective) {
        return false;
    }
    if (!a.valid) {
        return true;
    }
    const auto closeEnough = [](float x, float y, float epsilon = 1.0e-4f) {
        return std::fabs(x - y) <= epsilon;
    };
    return closeEnough(a.position.x, b.position.x) &&
           closeEnough(a.position.y, b.position.y) &&
           closeEnough(a.position.z, b.position.z) &&
           closeEnough(a.direction.x, b.direction.x) &&
           closeEnough(a.direction.y, b.direction.y) &&
           closeEnough(a.direction.z, b.direction.z) &&
           closeEnough(a.distance, b.distance) &&
           (!a.hasOrbitAngles || !b.hasOrbitAngles ||
            (closeEnough(a.yaw, b.yaw) && closeEnough(a.pitch, b.pitch)));
}

} // namespace

// ---------------------------------------------------------------------------
// Scene document binding, titles and persistence
// ---------------------------------------------------------------------------

std::string EditorWorkspace::ScenePanelTitle(const Panel& panel) const {
    if (panel.scenePath.empty()) {
        return "场景编辑器";
    }
    const std::filesystem::path filename = panel.scenePath.filename();
    std::string name = platform::PathToUtf8(filename.empty() ? panel.scenePath : filename);
    if (panel.scene.dirty) {
        name.insert(name.begin(), '*');
    }
    return name;
}

void EditorWorkspace::RefreshSceneTitle(Panel& panel) {
    if (panel.type == PanelType::SceneEditor) {
        panel.title = ScenePanelTitle(panel);
    }
}

void EditorWorkspace::ResetSceneState(Panel& panel) {
    panel.scene = SceneUiState{};
    panel.view.cameraPreview = SceneCameraPreviewState{};
    panel.scene.doc.Reset();
    panel.scene.activeCollection = panel.scene.doc.RootCollection();
    propertyEdit_ = PropertyEditState{};
    propertyPopup_ = PropertyPopupState{};
    transformModal_ = SceneTransformModalState{};
    if (sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    hoverSceneObjectId_ = -1;
}

void EditorWorkspace::LoadSceneDocument(Panel& panel) {
    panel.scene = SceneUiState{};
    panel.view.cameraPreview = SceneCameraPreviewState{};
    propertyEdit_ = PropertyEditState{};
    propertyPopup_ = PropertyPopupState{};
    transformModal_ = SceneTransformModalState{};
    SceneEditorCamera loadedCamera;
    if (!panel.scenePath.empty()) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(panel.scenePath, ec)) {
            if (!panel.scene.doc.LoadFromFile(panel.scenePath, &loadedCamera)) {
                LogWarn("Scene '%s' is empty or unreadable; starting from a fresh scene",
                        platform::PathToUtf8(panel.scenePath).c_str());
            }
        } else {
            panel.scene.doc.Reset();
        }
    }
    if (loadedCamera.valid) {
        ApplySceneEditorCamera(panel.view, loadedCamera);
        panel.scene.savedEditorCamera = CaptureSceneEditorCamera(panel.view);
    }
    // Older scenes did not record field types; the script source is the
    // authority for them. Refreshing here keeps bool / Vector fields (even a
    // legacy vector that was saved as a single number) serialized correctly
    // without marking the document dirty.
    for (const SceneObject& objectRef : panel.scene.doc.Objects()) {
        SceneObject* object = panel.scene.doc.FindObject(objectRef.id);
        if (!object) {
            continue;
        }
        for (SceneScriptInstance& script : object->scripts) {
            const intro::ScriptClassInfo* cls =
                FindScriptClassInfo(script.path, script.className);
            if (!cls) {
                continue;
            }
            for (size_t i = 0; i < script.fields.size() && i < cls->fields.size(); ++i) {
                if (script.fields[i].name == cls->fields[i].name) {
                    script.fields[i].type = static_cast<int>(cls->fields[i].type);
                }
            }
        }
    }
    panel.scene.loaded = true;
    panel.scene.dirty = false;
    panel.scene.activeObject = -1;
    panel.scene.activeCollection = panel.scene.doc.RootCollection();
    panel.scene.expanded.insert(panel.scene.doc.RootCollection());
    panel.scene.rowsDirty = true;
    panel.scene.scroll = 0.0f;
    panel.scene.propertiesScroll = 0.0f;
    RebuildOutlinerRows(panel);
    ClampOutlinerScroll(panel);
    ResetSceneHistory(panel, "初始状态");
    RefreshSceneTitle(panel);
}

void EditorWorkspace::MarkSceneDirty(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    if (!panel.scene.dirty) {
        panel.scene.dirty = true;
        RefreshSceneTitle(panel);
    }
}

bool EditorWorkspace::SaveScenePanel(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    const SceneEditorCamera camera = CaptureSceneEditorCamera(panel.view);
    const bool cameraChanged =
        !SameSceneEditorCamera(panel.scene.savedEditorCamera, camera);
    if (!panel.scene.dirty && !cameraChanged) {
        return true;
    }
    if (!panel.scene.doc.SaveToFile(panel.scenePath, &camera)) {
        LogWarn("Failed to save scene '%s'", platform::PathToUtf8(panel.scenePath).c_str());
        return false;
    }
    panel.scene.dirty = false;
    panel.scene.savedEditorCamera = camera;
    panel.scene.history.savedSnapshot = panel.scene.doc.ToJson();
    RefreshSceneTitle(panel);
    LogInfo("Saved scene '%s'", platform::PathToUtf8(panel.scenePath).c_str());
    return true;
}

bool EditorWorkspace::PersistSceneEditorCamera(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    const SceneEditorCamera camera = CaptureSceneEditorCamera(panel.view);
    if (SameSceneEditorCamera(panel.scene.savedEditorCamera, camera)) {
        return true;
    }
    if (!SceneDocument::SaveEditorCameraOnly(panel.scenePath, camera)) {
        LogWarn("Failed to save the observation camera of scene '%s'",
                platform::PathToUtf8(panel.scenePath).c_str());
        return false;
    }
    // The document is not rewritten, so its dirty flag and history stay as
    // they were; only the camera last known to be on disk changes.
    panel.scene.savedEditorCamera = camera;
    return true;
}

void EditorWorkspace::PersistSceneEditorCamerasOnExit() {
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor) {
            (void)PersistSceneEditorCamera(*panel);
        }
    }
}

bool EditorWorkspace::SceneDirty(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor && panel->scene.dirty;
}

bool EditorWorkspace::SaveScene(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel ? SaveScenePanel(*panel) : false;
}

bool EditorWorkspace::SaveActiveScene() {
    if (Panel* active = FindPanel(activePanelId_)) {
        if (active->type == PanelType::SceneEditor && !active->scenePath.empty()) {
            return SaveScenePanel(*active);
        }
    }
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.dirty) {
            return SaveScenePanel(*panel);
        }
    }
    return false;
}

bool EditorWorkspace::RequestEditorExit() {
    if (exitApproved_) {
        return true;
    }
    if (HasScenePropertyEdit()) {
        ConfirmScenePropertyEdit(true);
    }
    if ((modal_.kind == ModalKind::UnsavedSceneChanges ||
         modal_.kind == ModalKind::UnsavedCodeChanges) &&
        modal_.panelId < 0) {
        return false; // The exit prompt is already on screen.
    }
    std::vector<const Panel*> dirtyPanels;
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded && panel->scene.dirty) {
            dirtyPanels.push_back(panel.get());
        }
    }
    if (dirtyPanels.empty()) {
        if (HasDirtyCodePanels()) {
            CloseModal();
            StartUnsavedCodeExitModal();
            return false;
        }
        CloseModal();
        // Leaving the project also remembers every scene's current view.
        PersistSceneEditorCamerasOnExit();
        exitApproved_ = true;
        return true;
    }
    auto displayName = [](const Panel& panel) {
        const std::filesystem::path filename = panel.scenePath.filename();
        return platform::PathToUtf8(filename.empty() ? panel.scenePath : filename);
    };
    ModalState modal;
    modal.kind = ModalKind::UnsavedSceneChanges;
    modal.panelId = -1; // Prompt for the whole editor: all dirty scenes are saved or discarded.
    modal.title = "未保存的场景";
    if (dirtyPanels.size() == 1) {
        modal.description = "场景 “" + displayName(*dirtyPanels.front()) + "” 有未保存的更改。";
    } else {
        std::string names;
        for (size_t i = 0; i < dirtyPanels.size(); ++i) {
            if (i > 0) {
                names += "、";
            }
            names += displayName(*dirtyPanels[i]);
        }
        modal.description =
            "有 " + std::to_string(dirtyPanels.size()) + " 个场景有未保存的更改：" + names + "。";
    }
    modal.detail = "是否在退出前保存更改？";
    modal.confirmLabel = "保存";
    modal_ = std::move(modal);
    modalPressed_ = ModalButton::None;
    LayoutModal();
    return false;
}

bool EditorWorkspace::RequestClosePanel(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel) {
        return false;
    }
    if (panel->type == PanelType::CodeEditor && panel->code && CodeDirty(panelId)) {
        StartUnsavedCodeModal(*panel, -1);
        return false;
    }
    if (panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded || !panel->scene.dirty) {
        ClosePanelInternal(panelId);
        return true;
    }
    if (propertyEdit_.panelId == panelId && HasScenePropertyEdit()) {
        ConfirmScenePropertyEdit(true);
    }
    const std::filesystem::path filename = panel->scenePath.filename();
    ModalState modal;
    modal.kind = ModalKind::UnsavedSceneChanges;
    modal.panelId = panelId; // Prompt for closing only this dirty scene panel.
    modal.title = "未保存的场景";
    modal.description = "场景 “" +
                        platform::PathToUtf8(filename.empty() ? panel->scenePath : filename) +
                        "” 有未保存的更改。";
    modal.detail = "是否在关闭前保存更改？";
    modal.confirmLabel = "保存";
    modal_ = std::move(modal);
    modalPressed_ = ModalButton::None;
    LayoutModal();
    return false;
}

// ---------------------------------------------------------------------------
// Right-hand column geometry: outliner above, properties below
// ---------------------------------------------------------------------------

Rect EditorWorkspace::SceneSideRect(const Panel& panel) const {
    const Rect full = SceneFullBodyRect(panel);
    const Rect view = SceneBodyRect(panel);
    return {view.right(), full.y, std::max(0.0f, full.w - view.w), full.h};
}

float EditorWorkspace::ClampSceneOutlineRatio(const Panel& panel, float ratio) const {
    const Rect side = SceneSideRect(panel);
    if (side.h <= 0.0f) {
        return 0.5f;
    }
    const float minTop = std::min(S(96.0f), side.h * 0.4f);
    const float minBottom = std::min(S(128.0f), side.h * 0.4f);
    const float lo = minTop / side.h;
    const float hi = 1.0f - minBottom / side.h;
    if (lo >= hi) {
        return 0.5f;
    }
    return std::clamp(ratio, lo, hi);
}

Rect EditorWorkspace::SceneOutlinerRect(const Panel& panel) const {
    const Rect side = SceneSideRect(panel);
    if (side.w <= 0.0f || side.h <= 0.0f) {
        return side;
    }
    const float ratio = ClampSceneOutlineRatio(panel, panel.sceneOutlineRatio);
    return {side.x, side.y, side.w, side.h * ratio};
}

Rect EditorWorkspace::ScenePropertiesRect(const Panel& panel) const {
    const Rect side = SceneSideRect(panel);
    const Rect outliner = SceneOutlinerRect(panel);
    return {side.x, outliner.bottom(), side.w, std::max(0.0f, side.bottom() - outliner.bottom())};
}

Rect EditorWorkspace::SceneHorizontalSplitterRect(const Panel& panel) const {
    const Rect side = SceneSideRect(panel);
    if (side.w <= 0.0f || side.h <= 0.0f) {
        return {};
    }
    const float dividerY = SceneOutlinerRect(panel).bottom();
    const float thickness = S(8.0f);
    return {side.x, dividerY - thickness * 0.5f, side.w, thickness};
}

int EditorWorkspace::SceneHorizontalSplitterAt(float x, float y) const {
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
            continue;
        }
        const Rect hit = SceneHorizontalSplitterRect(*panel);
        if (hit.w > 0.0f && hit.h > 0.0f && hit.contains(x, y)) {
            return panel->id;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSceneHorizontalSplitterDrag(const UiInput& input) {
    Panel* panel = FindPanel(activeSceneSideSplitter_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        activeSceneSideSplitter_ = SceneSideSplitterState{};
        return;
    }
    const Rect side = SceneSideRect(*panel);
    if (side.h <= 0.0f) {
        return;
    }
    const float dividerY = input.mouseY - activeSceneSideSplitter_.grabOffset;
    const float raw = (dividerY - side.y) / side.h;
    panel->sceneOutlineRatio = ClampSceneOutlineRatio(*panel, raw);
}

float EditorWorkspace::SceneOutlineRatio(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0.0f;
    }
    return ClampSceneOutlineRatio(*panel, panel->sceneOutlineRatio);
}

Rect EditorWorkspace::SceneOutlinerRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? SceneOutlinerRect(*panel) : Rect{};
}

Rect EditorWorkspace::ScenePropertiesRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? ScenePropertiesRect(*panel) : Rect{};
}

Rect EditorWorkspace::SceneOutlinerSplitterRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor ? SceneHorizontalSplitterRect(*panel)
                                                          : Rect{};
}

// ---------------------------------------------------------------------------
// Outliner rows and introspection
// ---------------------------------------------------------------------------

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
