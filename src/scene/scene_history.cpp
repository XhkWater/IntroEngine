#include "editor/workspace/editor_workspace.h"

#include "material/material_editor.h"

#include <algorithm>
#include <utility>

namespace intro {
namespace {

// Older entries are dropped once the timeline grows past this many steps.
constexpr int kMaxSceneHistoryEntries = 64;

} // namespace

// ---------------------------------------------------------------------------
// Scene editing history: snapshot stack, undo / redo and the timeline shown by
// 编辑 -> 重做历史.
// ---------------------------------------------------------------------------

int EditorWorkspace::HistoryPanelId() const {
    if (const Panel* active = FindPanel(activePanelId_)) {
        if (active->type == PanelType::SceneEditor && !active->scenePath.empty() &&
            active->scene.loaded) {
            return active->id;
        }
        if (active->type == PanelType::MaterialGraph && active->material) {
            return active->id;
        }
    }
    // The Edit menu stays useful when keyboard focus is on another panel.
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            return panel->id;
        }
    }
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::MaterialGraph && panel->material) {
            return panel->id;
        }
    }
    return -1;
}

EditorWorkspace::SceneHistoryState EditorWorkspace::CaptureSceneHistoryState(
    const Panel& panel) const {
    SceneHistoryState state;
    const SceneUiState& ui = panel.scene;
    state.doc = ui.doc;
    state.selected = ui.selected;
    state.activeObject = ui.activeObject;
    state.activeCollection = ui.activeCollection;
    state.selectionAnchor = ui.selectionAnchor;
    state.expanded = ui.expanded;
    state.scroll = ui.scroll;
    state.propertiesScroll = ui.propertiesScroll;
    return state;
}

void EditorWorkspace::ResetSceneHistory(Panel& panel, const std::string& baselineLabel) {
    if (panel.type != PanelType::SceneEditor) {
        return;
    }
    SceneUiState& state = panel.scene;
    state.history = SceneHistory{};
    const std::string snapshot = state.doc.ToJson();
    state.history.savedSnapshot = snapshot;
    SceneHistoryEntry baseline;
    baseline.state = CaptureSceneHistoryState(panel);
    baseline.label = baselineLabel;
    baseline.snapshot = snapshot;
    state.history.entries.push_back(std::move(baseline));
    state.history.index = 0;
}

void EditorWorkspace::SyncSceneDirtyFromSaved(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    const bool dirty = state.doc.ToJson() != state.history.savedSnapshot;
    if (state.dirty != dirty) {
        state.dirty = dirty;
        RefreshSceneTitle(panel);
    }
}

void EditorWorkspace::CommitSceneHistory(Panel& panel, const std::string& label) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneHistory& history = state.history;
    const std::string snapshot = state.doc.ToJson();
    if (history.index >= 0 && history.index < static_cast<int>(history.entries.size()) &&
        history.entries[static_cast<size_t>(history.index)].snapshot == snapshot) {
        // Nothing actually changed (for example a field committed with its
        // original value): do not add a duplicate timeline row.
        SyncSceneDirtyFromSaved(panel);
        return;
    }
    SceneHistoryEntry entry;
    entry.state = CaptureSceneHistoryState(panel);
    entry.label = label;
    entry.snapshot = snapshot;
    if (history.index < 0) {
        history.entries.clear();
        history.index = 0;
    }
    // A new edit after undo discards the abandoned redo branch.
    if (history.index + 1 < static_cast<int>(history.entries.size())) {
        history.entries.resize(static_cast<size_t>(history.index + 1));
    }
    history.entries.push_back(std::move(entry));
    history.index = static_cast<int>(history.entries.size()) - 1;
    if (static_cast<int>(history.entries.size()) > kMaxSceneHistoryEntries) {
        const int drop = static_cast<int>(history.entries.size()) - kMaxSceneHistoryEntries;
        history.entries.erase(history.entries.begin(),
                              history.entries.begin() + static_cast<std::ptrdiff_t>(drop));
        history.index -= drop;
    }
    SyncSceneDirtyFromSaved(panel);
}

bool EditorWorkspace::CanUndoSceneHistory(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->CanUndoHistory();
    }
    return panel && panel->type == PanelType::SceneEditor && panel->scene.loaded &&
           panel->scene.history.index > 0;
}

bool EditorWorkspace::CanRedoSceneHistory(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->CanRedoHistory();
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneHistory& history = panel->scene.history;
    return history.index >= 0 &&
           history.index + 1 < static_cast<int>(history.entries.size());
}

int EditorWorkspace::SceneHistoryCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->HistoryCount();
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return 0;
    }
    return static_cast<int>(panel->scene.history.entries.size());
}

int EditorWorkspace::SceneHistoryIndex(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->HistoryIndex();
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    return panel->scene.history.index;
}

std::string EditorWorkspace::SceneHistoryLabelAt(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->HistoryLabelAt(index);
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    const SceneHistory& history = panel->scene.history;
    if (index < 0 || index >= static_cast<int>(history.entries.size())) {
        return {};
    }
    return history.entries[static_cast<size_t>(index)].label;
}

void EditorWorkspace::RestoreSceneHistoryEntry(Panel& panel, int index) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneHistory& history = state.history;
    if (index < 0 || index >= static_cast<int>(history.entries.size())) {
        return;
    }
    // Any in-progress edit belongs to the state being left behind.
    if (propertyEdit_.panelId == panel.id) {
        propertyEdit_ = PropertyEditState{};
    }
    if (propertyPopup_.panelId == panel.id) {
        ClosePropertyPopup();
    }
    if (inlineEdit_.panelId == panel.id) {
        ClearInlineEdit();
    }
    if (transformModal_.panelId == panel.id) {
        transformModal_ = SceneTransformModalState{};
    }
    if (sceneKnife_.active && sceneKnife_.panelId == panel.id) {
        CancelSceneKnife();
    }
    if (sceneDeleteMenu_.open && sceneDeleteMenu_.panelId == panel.id) {
        CloseSceneMeshDeleteMenu();
    }
    if (sceneSeparateMenu_.open && sceneSeparateMenu_.panelId == panel.id) {
        CloseSceneMeshSeparateMenu();
    }
    if (sceneUvBox_.active && sceneUvBox_.panelId == panel.id) {
        sceneUvBox_ = SceneUvBoxState{};
    }
    if (actionMenu_.panelId == panel.id) {
        DismissActionMenu();
    }
    // Edit Mode is a transient view state, not a history entry. Remember the
    // object being edited so undo / redo does not drop the user back into
    // Object Mode when that object still exists in the restored document.
    const bool wasEditingMesh = state.editMode;
    const bool wasSettingMaterials = state.materialMode;
    const int editedObjectId = state.editObjectId;

    const SceneHistoryEntry& entry = history.entries[static_cast<size_t>(index)];
    state.doc = entry.state.doc;
    state.selected = entry.state.selected;
    state.activeObject = entry.state.activeObject;
    state.activeCollection = entry.state.activeCollection;
    state.selectionAnchor = entry.state.selectionAnchor;
    state.expanded = entry.state.expanded;
    state.scroll = entry.state.scroll;
    state.propertiesScroll = entry.state.propertiesScroll;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
    if (wasEditingMesh) {
        const SceneObject* editedObject = state.doc.FindObject(editedObjectId);
        if (editedObject && editedObject->mesh.has_value()) {
            // Stay in Edit Mode on the same object. The element selection is
            // kept too (for example the quad selected before G), then clamped
            // or pruned below if the restored mesh has fewer elements.
            // An emptied mesh stays in Edit Mode as well: undoing / redoing a
            // Delete that removed every element must not silently switch back
            // to Object Mode.
            state.editMode = true;
            state.editObjectId = editedObjectId;
            if (state.activeObject != editedObjectId) {
                state.activeObject = editedObjectId;
                state.selected.insert(editedObjectId);
            }
            state.editHover = -1;
            NormalizeSceneMeshEditState(panel);
        } else {
            // Undo stepped past the edited mesh itself; Edit Mode cannot stay
            // active without an editable object, so leave it cleanly.
            ExitSceneMeshEditMode(panel);
        }
    } else if (wasSettingMaterials) {
        const SceneObject* editedObject = state.doc.FindObject(editedObjectId);
        if (editedObject && editedObject->mesh.has_value() &&
            !editedObject->mesh->polygons.empty() && !editedObject->meshRenderers.empty()) {
            // Material Mode is transient like Edit Mode: undo / redo keeps the
            // user in 材质设置 on the same object with its face selection.
            state.editMode = false;
            state.materialMode = true;
            state.editObjectId = editedObjectId;
            state.editSelectMode = SceneMeshSelectMode::Face;
            if (state.activeObject != editedObjectId) {
                state.activeObject = editedObjectId;
                state.selected.insert(editedObjectId);
            }
            state.editHover = -1;
            NormalizeSceneMeshEditState(panel);
        } else {
            ExitSceneMaterialMode(panel);
        }
    }
    state.expanded.insert(state.doc.RootCollection());
    for (auto it = state.expanded.begin(); it != state.expanded.end();) {
        if (!state.doc.IsCollection(*it) && !state.doc.IsObject(*it)) {
            it = state.expanded.erase(it);
        } else {
            ++it;
        }
    }
    state.rowsDirty = true;
    RebuildOutlinerRows(panel);
    NormalizeOutlinerSelection(panel);
    ClampOutlinerScroll(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    history.index = index;
    SyncSceneDirtyFromSaved(panel);
}

bool EditorWorkspace::UndoSceneHistory(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->UndoHistory();
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->scene.history.index <= 0) {
        return false;
    }
    RestoreSceneHistoryEntry(*panel, panel->scene.history.index - 1);
    return true;
}

bool EditorWorkspace::RedoSceneHistory(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->RedoHistory();
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const int next = panel->scene.history.index + 1;
    if (next >= static_cast<int>(panel->scene.history.entries.size())) {
        return false;
    }
    RestoreSceneHistoryEntry(*panel, next);
    return true;
}

bool EditorWorkspace::JumpSceneHistory(int panelId, int index) {
    Panel* panel = FindPanel(panelId);
    if (panel && panel->type == PanelType::MaterialGraph && panel->material) {
        return panel->material->JumpHistory(index);
    }
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    const SceneHistory& history = panel->scene.history;
    if (index < 0 || index >= static_cast<int>(history.entries.size())) {
        return false;
    }
    if (index == history.index) {
        return true;
    }
    RestoreSceneHistoryEntry(*panel, index);
    return true;
}

} // namespace intro
