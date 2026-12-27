#include "editor_workspace.h"

#include "draw.h"
#include "font.h"
#include "icons.h"
#include "log.h"
#include "platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <utility>

namespace intro {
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

int EditorWorkspace::AddOutlinerObject(Panel& panel, int collectionId, int choice) {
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
    int id = -1;
    if (choice == 0) {
        id = state.doc.AddEmptyObject(collectionId);
    } else if (choice >= 1 && choice <= 4) {
        id = state.doc.AddLightObject(collectionId, static_cast<SceneLightType>(choice - 1));
    } else if (choice == 5) {
        id = state.doc.AddCubeObject(collectionId);
    } else if (choice == 6) {
        id = state.doc.AddSphereObject(collectionId);
    } else if (choice == 7) {
        id = state.doc.AddCameraObject(collectionId);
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
    } else if (choice >= 1 && choice <= 4) {
        historyLabel =
            std::string("添加") +
            SceneLightTypeDisplayName(static_cast<SceneLightType>(choice - 1));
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

void EditorWorkspace::ExecuteSceneAdd(Panel& panel, int targetCollectionId, int choice) {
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
    if (state.selected.count(state.rows[row].id) == 0) {
        SelectSingleOutlinerRow(panel, row);
    }
    const std::vector<int> ids = TopLevelOutlinerIds(panel);
    if (ids.empty()) {
        return;
    }
    outlinerDragPanelId_ = panel.id;
    outlinerDragIds_ = ids;
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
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
                if (object->collectionId != targetId || object->parentObjectId != -1) {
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
    Panel* panel = FindPanel(outlinerDragPanelId_);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        outlinerDragIds_.empty()) {
        outlinerDropTargetId_ = -1;
        outlinerDropValid_ = false;
        return;
    }
    if (!OutlinerListRect(*panel).contains(mouseX_, mouseY_)) {
        outlinerDropTargetId_ = -1;
        outlinerDropValid_ = false;
        return;
    }
    const int row = OutlinerRowAt(*panel, mouseX_, mouseY_);
    const int targetId = row >= 0 ? panel->scene.rows[row].id
                                  : panel->scene.doc.RootCollection();
    outlinerDropTargetId_ = targetId;
    outlinerDropValid_ = CanDropOutlinerSelectionOn(*panel, targetId);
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
    const std::string label =
        outlinerDragIds_.size() > 1
            ? "移动 " + std::to_string(outlinerDragIds_.size()) + " 项"
            : "移动";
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
        // Level 1: 空物体 and 相机 (appended after the existing categories) are
        // ungrouped objects listed directly; 光源 and 形状 open flyouts with
        // their concrete objects.
        return index == 1 || index == 2;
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
            return 2;
        }
    }
    if (actionMenu_.kind == ContextMenuKind::Scene && actionMenu_.submenuParentItem == 0) {
        return 4;
    }
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        if (actionMenu_.submenuParentItem == static_cast<int>(OutlinerAction::AddObject)) {
            return 4;
        }
        if (actionMenu_.submenuParentItem == static_cast<int>(OutlinerAction::SetChildObject)) {
            return 4;
        }
    }
    return 0;
}

const char* EditorWorkspace::SceneAddChoiceLabel(int index) const {
    switch (index) {
    case 0:
        return "空物体";
    case 1:
        return "光源";
    case 2:
        return "形状";
    case 3:
        return "相机";
    default:
        return "";
    }
}

const char* EditorWorkspace::ContextMenuChildLabel(int index) const {
    if (actionMenu_.childParentSubItem == 2) {
        return index == 0 ? "正方体" : (index == 1 ? "球体" : "");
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
        actionMenu_.submenuParentItem == 1) {
        return ContextMenuChildLabel(index);
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd &&
        actionMenu_.submenuParentItem == 2) {
        return index == 0 ? "正方体" : (index == 1 ? "球体" : "");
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
    // Entries 1 and 2 are the 光源 and 形状 categories; 0 空物体 and 3 相机
    // are created directly without a category.
    return chooserSubmenu && (index == 1 || index == 2);
}

int EditorWorkspace::ContextMenuChildCount() const {
    if (!actionMenu_.submenuOpen || actionMenu_.childParentSubItem < 0 ||
        !ContextMenuSubmenuItemHasChild(actionMenu_.childParentSubItem)) {
        return 0;
    }
    if (actionMenu_.childParentSubItem == 2) {
        return 2;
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

void EditorWorkspace::DrawSceneOutliner(DrawList& drawList, Panel& panel) {
    SceneUiState& state = panel.scene;
    if (state.rowsDirty) {
        RebuildOutlinerRows(panel);
    }
    const Rect outliner = SceneOutlinerRect(panel);
    if (outliner.w <= 0.0f || outliner.h <= 0.0f) {
        return;
    }
    const Rect header = OutlinerHeaderRect(panel);
    drawList.AddRect(outliner, theme_.editorBg);
    drawList.AddRect(header, theme_.navBg);
    const float line = std::max(1.0f, S(1.0f));
    drawList.AddRect({header.x, header.bottom() - line, header.w, line}, theme_.divider);
    const int headerPx = Px(12.0f);
    drawList.AddText(fonts_, header.x + S(12.0f),
                     BaselineInRect(header, kFaceBold, headerPx), "场景大纲", kFaceBold,
                     headerPx, theme_.text);

    const Rect list = OutlinerListRect(panel);
    if (list.w <= 0.0f || list.h <= 0.0f) {
        return;
    }
    drawList.SetScissor(list);
    const float rowHeight = S(kOutlinerRowHeight);
    if (rowHeight > 0.0f && !state.rows.empty()) {
        const int total = static_cast<int>(state.rows.size());
        const float top = std::max(0.0f, state.scroll);
        const int firstRow = std::clamp(static_cast<int>(std::floor(top / rowHeight)), 0, total - 1);
        const int lastRow =
            std::min(total - 1, std::max(0, static_cast<int>(std::floor((top + list.h) / rowHeight))));
        for (int row = firstRow; row <= lastRow; ++row) {
            DrawOutlinerRow(drawList, panel, row, list);
        }
    }

    if (inlineEdit_.kind == InlineEditKind::SceneRename && inlineEdit_.panelId == panel.id &&
        !inlineEdit_.error.empty()) {
        const int editRow = OutlinerInlineRowIndex(panel);
        if (editRow >= 0) {
            const Rect rowRect = OutlinerRowRect(panel.id, editRow);
            const Rect field = OutlinerInlineEditRect(panel, editRow);
            const int errorPx = Px(12.0f);
            const float errorWidth = fonts_.Measure(inlineEdit_.error, kFaceRegular, errorPx);
            const float boxWidth = std::min(std::max(S(48.0f), errorWidth + S(14.0f)),
                                            std::max(S(48.0f), list.w - S(8.0f)));
            const float boxHeight = S(24.0f);
            const float minX = list.x + S(4.0f);
            const float maxX = std::max(minX, list.right() - boxWidth - S(8.0f));
            const float boxX = std::clamp(field.x, minX, maxX);
            float boxY = rowRect.bottom() + S(2.0f);
            if (boxY + boxHeight > list.bottom() - S(2.0f)) {
                boxY = rowRect.y - boxHeight - S(2.0f);
            }
            boxY = std::max(list.y + S(2.0f), boxY);
            const Rect box{boxX, boxY, boxWidth, boxHeight};
            drawList.AddRoundedRect(box, S(5.0f), theme_.dialogBg);
            drawList.AddRoundedRectOutline(box, S(5.0f), std::max(1.0f, S(1.0f)),
                                           theme_.danger);
            drawList.AddTextEllipsized(fonts_, box.x + S(7.0f),
                                       BaselineInRect(box, kFaceRegular, errorPx), inlineEdit_.error,
                                       kFaceRegular, errorPx, theme_.danger, box.w - S(14.0f));
        }
    }

    const float content = rowHeight * static_cast<float>(state.rows.size());
    if (content > list.h + 0.5f) {
        const float trackWidth = S(6.0f);
        const float trackX = list.right() - S(6.0f) - trackWidth;
        const float trackY = list.y + S(4.0f);
        const float trackHeight = std::max(0.0f, list.h - S(8.0f));
        if (trackHeight > 0.0f && trackWidth > 0.0f) {
            drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight},
                                    trackWidth * 0.5f, WithAlpha(theme_.rowSeparator, 180));
            const float thumbHeight =
                std::min(trackHeight, std::max(S(26.0f), trackHeight * list.h / content));
            const float maxScroll = std::max(1.0f, content - list.h);
            const float thumbY =
                trackY + (trackHeight - thumbHeight) * Clamp01(state.scroll / maxScroll);
            drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight},
                                    trackWidth * 0.5f, theme_.scrollThumb);
        }
    }
    drawList.ResetScissor();
}

void EditorWorkspace::DrawOutlinerRow(DrawList& drawList, const Panel& panel, int rowIndex,
                                      const Rect& listRect) {
    const SceneUiState& state = panel.scene;
    if (rowIndex < 0 || rowIndex >= static_cast<int>(state.rows.size())) {
        return;
    }
    const OutlinerRow& row = state.rows[rowIndex];
    const float rowHeight = S(kOutlinerRowHeight);
    const Rect rowRect = OutlinerRowRect(panel.id, rowIndex);
    if (rowRect.bottom() < listRect.y || rowRect.y > listRect.bottom()) {
        return;
    }

    const bool editingRow = inlineEdit_.kind == InlineEditKind::SceneRename &&
                            inlineEdit_.panelId == panel.id &&
                            inlineEdit_.sceneTargetId == row.id;
    const bool selected = editingRow || state.selected.count(row.id) > 0;
    const bool active = OutlinerRowActive(panel.id, rowIndex);
    const bool overClose = row.root && panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         outlinerDragPanelId_ < 0 && modal_.kind == ModalKind::None &&
                         inlineEdit_.kind == InlineEditKind::None && !actionMenu_.open &&
                         !HasScenePropertyEdit() && !overClose &&
                         rowRect.contains(mouseX_, mouseY_) &&
                         listRect.contains(mouseX_, mouseY_);
    if (selected) {
        drawList.AddRect(rowRect, theme_.navSelectedBg);
        drawList.AddRect({rowRect.x, rowRect.y + S(4.0f), S(2.0f), rowRect.h - S(8.0f)},
                         theme_.accent);
    } else if (hovered) {
        drawList.AddRect(rowRect, theme_.rowHover);
    }
    if (outlinerDragPanelId_ == panel.id && outlinerDropTargetId_ == row.id &&
        outlinerDropValid_) {
        drawList.AddRect(rowRect, WithAlpha(theme_.accent, 40));
        drawList.AddRoundedRectOutline(rowRect.inset(S(1.0f)), S(4.0f),
                                       std::max(1.0f, S(1.5f)), theme_.accent);
    }

    const bool cutPending = outlinerClipboard_.cut && !outlinerClipboard_.Empty() &&
                            !row.collection && state.selected.count(row.id) > 0;
    const Color textColor =
        cutPending ? theme_.textFaint : (selected ? theme_.navSelectedText : theme_.text);
    const float indentX = rowRect.x + S(kOutlinerBaseIndent) +
                          static_cast<float>(row.depth) * S(kOutlinerIndent);
    const float iconX = indentX + S(18.0f);
    const float iconSize = std::min(S(16.0f), rowRect.h);
    const float textX = iconX + S(16.0f) + S(7.0f);
    const float maxTextWidth = std::max(0.0f, rowRect.right() - S(16.0f) - textX);
    const int textPx = Px(13.0f);
    const int textFace = (row.root || active) ? kFaceBold : kFaceRegular;

    if (row.expandable) {
        const Rect chevronRect = OutlinerChevronRect(panel.id, rowIndex);
        if (!chevronRect.empty()) {
            if (hovered && chevronRect.contains(mouseX_, mouseY_)) {
                drawList.AddRoundedRect(chevronRect, S(5.0f), WithAlpha(theme_.navHover, 200));
            }
            const float inset =
                std::min(S(3.0f), std::min(chevronRect.w, chevronRect.h) * 0.25f);
            icons::Chevron(drawList, chevronRect.inset(inset), row.expanded,
                           selected ? theme_.navSelectedText : theme_.textDim);
        }
    }
    if (iconSize > 2.0f) {
        const Rect iconBox{iconX, rowRect.y + (rowRect.h - iconSize) * 0.5f, iconSize, iconSize};
        if (row.collection) {
            icons::Folder(drawList, iconBox,
                          selected ? theme_.navSelectedIcon : theme_.accent);
        } else {
            const SceneObject* object = state.doc.FindObject(row.id);
            if (object && object->light.has_value()) {
                const Color lightIconColor =
                    cutPending ? theme_.textFaint
                               : (theme_.dark ? (selected ? Color{0xFF, 0xD9, 0x66, 255}
                                                          : Color{0xE8, 0xC2, 0x5A, 255})
                                              : Color{0xC9, 0x8A, 0x16, 255});
                switch (object->light->type) {
                case SceneLightType::Directional:
                    icons::Sun(drawList, iconBox, lightIconColor);
                    break;
                case SceneLightType::Point:
                    icons::LightBulb(drawList, iconBox, lightIconColor);
                    break;
                case SceneLightType::Spot:
                    icons::SpotLight(drawList, iconBox, lightIconColor);
                    break;
                case SceneLightType::Area:
                    icons::AreaLight(drawList, iconBox, lightIconColor);
                    break;
                }
            } else if (object && object->camera.has_value()) {
                icons::Camera(drawList, iconBox,
                              cutPending ? theme_.textFaint
                                         : (selected ? theme_.navSelectedText : theme_.accent));
            } else if (object && object->IsMeshLike()) {
                icons::Cube(drawList, iconBox,
                            cutPending ? theme_.textFaint
                                       : (selected ? theme_.navSelectedText : theme_.accent));
            } else {
                icons::Empty(drawList, iconBox,
                             cutPending ? theme_.textFaint
                                        : (selected ? theme_.navSelectedText : theme_.textDim));
            }
        }
    }

    if (editingRow) {
        const Rect field = OutlinerInlineEditRect(panel, rowIndex);
        if (field.w > 1.0f && field.h > 1.0f) {
            drawList.AddRoundedRect(field, S(4.0f), theme_.fieldBg);
            drawList.AddRoundedRectOutline(
                field, S(4.0f), std::max(1.0f, S(1.0f)),
                inlineEdit_.error.empty() ? theme_.fieldBorderFocus : theme_.danger);
            const int inputPx = Px(13.0f);
            const float padX = S(5.0f);
            RefreshInlineEditScroll();
            const float textStart = field.x + padX - inlineEdit_.scrollX;
            const float baseline = BaselineInRect(field, kFaceRegular, inputPx);
            drawList.SetScissor(field.inset(S(1.0f)));
            if (!inlineEdit_.text.empty() && inlineEdit_.HasSelection()) {
                const float startX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.SelectionStart(),
                                                     kFaceRegular, inputPx);
                const float endX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.SelectionEnd(),
                                                     kFaceRegular, inputPx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(3.0f), endX - startX, field.h - S(6.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            if (!inlineEdit_.text.empty()) {
                drawList.AddText(fonts_, textStart, baseline, inlineEdit_.text, kFaceRegular,
                                 inputPx, theme_.text);
            }
            const double elapsed = std::max(0.0, time_ - inlineEdit_.blinkStart);
            const bool caretVisible = elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
            if (caretVisible) {
                const float caretX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.caret,
                                                     kFaceRegular, inputPx);
                drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                  field.h - S(8.0f)},
                                 theme_.accent);
            }
            drawList.ResetScissor();
            drawList.SetScissor(listRect);
        }
    } else if (maxTextWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX, BaselineInRect(rowRect, textFace, textPx),
                                   row.name, textFace, textPx, textColor, maxTextWidth);
    }
}

} // namespace intro
