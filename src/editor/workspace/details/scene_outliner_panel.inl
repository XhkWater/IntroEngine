// Outliner helpers, scene load/save/close flow, and sidebar geometry.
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
    case OutlinerAction::SelectAll:
        return "选择全部";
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
    case OutlinerAction::SelectAll:
        return ShortcutAction::Count;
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
        return Tr("场景编辑器");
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
    panel.sceneAction = SceneActionState{};
    panel.view.cameraPreview = SceneCameraPreviewState{};
    panel.scene.doc.Reset();
    panel.scene.activeCollection = panel.scene.doc.RootCollection();
    propertyEdit_ = PropertyEditState{};
    propertyPopup_ = PropertyPopupState{};
    transformModal_ = SceneTransformModalState{};
    if (scenePrimitivePanel_.active && scenePrimitivePanel_.panelId == panel.id) {
        CancelScenePrimitivePanel();
    }
    if (sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    hoverSceneObjectId_ = -1;
}

void EditorWorkspace::LoadSceneDocument(Panel& panel) {
    panel.scene = SceneUiState{};
    panel.sceneAction = SceneActionState{};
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
            for (SceneScriptField& field : script.fields) {
                for (const intro::ScriptFieldInfo& info : cls->fields) {
                    if (field.name == info.name) {
                        field.type = static_cast<int>(info.type);
                        break;
                    }
                }
            }
        }
    }
    panel.scene.loaded = true;
    panel.scene.dirty = false;
    panel.sceneAction.currentAction =
        panel.scene.doc.Actions().empty() ? -1 : 0;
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
        modal.description = std::string(Tr("场景 “")) + displayName(*dirtyPanels.front()) +
                            Tr("” 有未保存的更改。");
    } else {
        std::string names;
        for (size_t i = 0; i < dirtyPanels.size(); ++i) {
            if (i > 0) {
                names += Tr("、");
            }
            names += displayName(*dirtyPanels[i]);
        }
        modal.description = std::string(Tr("有 ")) + std::to_string(dirtyPanels.size()) +
                            Tr(" 个场景有未保存的更改：") + names + Tr("。");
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
    modal.description = std::string(Tr("场景 “")) +
                        platform::PathToUtf8(filename.empty() ? panel->scenePath : filename) +
                        Tr("” 有未保存的更改。");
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
