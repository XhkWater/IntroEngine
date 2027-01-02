#include "editor/workspace/editor_workspace.h"

#include "material/material_editor.h"
#include "core/i18n.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace intro {
namespace {

using json = nlohmann::json;

// Older entries are dropped once the timeline grows past this many steps.
constexpr int kMaxSceneHistoryEntries = 64;

} // namespace

// ---------------------------------------------------------------------------
// Plugin host support: read / replace the active scene document as one
// undoable history edit, and small object helpers built on SceneDocument.
// ---------------------------------------------------------------------------

int EditorWorkspace::ActiveScenePanelId() const {
    const Panel* active = FindPanel(activePanelId_);
    if (active && active->type == PanelType::SceneEditor && !active->scenePath.empty() &&
        active->scene.loaded) {
        return active->id;
    }
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            return panel->id;
        }
    }
    return -1;
}

bool EditorWorkspace::GetActiveSceneJson(std::string* out) const {
    const int panelId = ActiveScenePanelId();
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    if (out) {
        *out = panel->scene.doc.ToJson();
    }
    return true;
}

bool EditorWorkspace::SetActiveSceneJson(const std::string& json,
                                         const std::string& undoLabel, std::string* error) {
    const int panelId = ActiveScenePanelId();
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    SceneDocument replacement;
    if (!replacement.LoadFromJson(json)) {
        if (error) *error = "场景 JSON 解析失败";
        return false;
    }
    panel->scene.doc = std::move(replacement);
    panel->scene.selected.clear();
    panel->scene.activeObject = -1;
    panel->scene.activeCollection = -1;
    panel->scene.selectionAnchor = -1;
    panel->scene.expanded.clear();
    CommitSceneHistory(*panel, undoLabel.empty() ? "插件修改" : undoLabel);
    return true;
}

bool EditorWorkspace::AddSceneObjectWithHistory(const std::string& kind, int parentObjectId,
                                                const std::string& name, int* outId,
                                                std::string* error) {
    const int panelId = ActiveScenePanelId();
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    SceneDocument& doc = panel->scene.doc;
    int collectionId = doc.RootCollection();
    if (parentObjectId >= 0) {
        const SceneObject* parent = doc.FindObject(parentObjectId);
        if (!parent) {
            if (error) *error = "父物体不存在";
            return false;
        }
        collectionId = parent->collectionId;
    }
    int newId = -1;
    if (kind == "empty") {
        newId = doc.AddEmptyObject(collectionId);
    } else if (kind == "cube") {
        newId = doc.AddCubeObject(collectionId);
    } else if (kind == "sphere") {
        newId = doc.AddSphereObject(collectionId);
    } else if (kind == "plane") {
        newId = doc.AddPlaneObject(collectionId);
    } else if (kind == "circle") {
        newId = doc.AddCircleObject(collectionId);
    } else if (kind == "ring") {
        newId = doc.AddRingObject(collectionId);
    } else if (kind == "cylinder") {
        newId = doc.AddCylinderObject(collectionId);
    } else if (kind == "cone") {
        newId = doc.AddConeObject(collectionId);
    } else if (kind == "light") {
        newId = doc.AddLightObject(collectionId, SceneLightType::Point);
    } else if (kind == "camera") {
        newId = doc.AddCameraObject(collectionId);
    } else if (kind == "ui_panel") {
        newId = doc.AddUiPanelObject(collectionId);
    } else if (Plugins().HasObjectType(kind)) {
        const std::string templateJson = Plugins().ObjectTypeTemplate(kind);
        newId = doc.AddEmptyObject(collectionId);
        if (newId >= 0) {
            try {
                json patch = nlohmann::json::parse(templateJson);
                nlohmann::json full = nlohmann::json::parse(doc.ToJson());
                if (full.is_object() && full.contains("objects") &&
                    full["objects"].is_array()) {
                    for (nlohmann::json& object : full["objects"]) {
                        if (!object.is_object() || object.value("id", -1) != newId) continue;
                        patch["id"] = newId;
                        patch["collection"] = collectionId;
                        patch.erase("parent");
                        if (!patch.contains("name") || !patch["name"].is_string()) {
                            patch["name"] = object.value("name", std::string());
                        }
                        patch["type"] = kind;
                        object = patch;
                        break;
                    }
                    SceneDocument replacement;
                    if (replacement.LoadFromJson(full.dump())) {
                        doc = std::move(replacement);
                    } else {
                        doc.DeleteObject(newId);
                        newId = -1;
                    }
                }
            } catch (...) {
                doc.DeleteObject(newId);
                newId = -1;
            }
        }
        if (newId < 0) {
            if (error) *error = "插件物体类型模板无效";
            return false;
        }
    } else {
        if (error) *error = std::string(Tr("未知的物体类型：")) + kind;
        return false;
    }
    if (newId < 0) {
        if (error) *error = "创建物体失败";
        return false;
    }
    if (!name.empty()) {
        std::string renameError;
        if (!doc.RenameObject(newId, name, renameError)) {
            // Keep the generated name; not fatal.
        }
    }
    if (parentObjectId >= 0) {
        doc.MoveObjectToObject(newId, parentObjectId);
    }
    panel->scene.selected.clear();
    panel->scene.selected.insert(newId);
    panel->scene.activeObject = newId;
    panel->scene.selectionAnchor = newId;
    CommitSceneHistory(*panel, "插件添加物体");
    if (outId) *outId = newId;
    return true;
}

int EditorWorkspace::AddPluginObjectInCollection(Panel& panel, int targetCollectionId,
                                                 const std::string& typeId) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return -1;
    }
    SceneDocument& doc = panel.scene.doc;
    if (!doc.IsCollection(targetCollectionId) ||
        doc.SceneCollectionIsLinked(targetCollectionId) || !Plugins().HasObjectType(typeId)) {
        return -1;
    }
    const int newId = doc.AddEmptyObject(targetCollectionId);
    if (newId < 0) return -1;
    try {
        json patch = json::parse(Plugins().ObjectTypeTemplate(typeId));
        json full = json::parse(doc.ToJson());
        bool replaced = false;
        if (full.is_object() && full.contains("objects") && full["objects"].is_array()) {
            for (json& object : full["objects"]) {
                if (!object.is_object() || object.value("id", -1) != newId) continue;
                patch["id"] = newId;
                patch["collection"] = targetCollectionId;
                patch.erase("parent");
                if (!patch.contains("name") || !patch["name"].is_string()) {
                    patch["name"] = object.value("name", std::string());
                }
                patch["type"] = typeId;
                object = patch;
                replaced = true;
                break;
            }
            if (replaced) {
                SceneDocument replacement;
                if (replacement.LoadFromJson(full.dump())) {
                    doc = std::move(replacement);
                } else {
                    replaced = false;
                }
            }
        }
        if (!replaced) {
            doc.DeleteObject(newId);
            return -1;
        }
    } catch (...) {
        doc.DeleteObject(newId);
        return -1;
    }
    SceneUiState& state = panel.scene;
    state.expanded.insert(targetCollectionId);
    state.selected.clear();
    state.selected.insert(newId);
    state.activeObject = newId;
    state.activeCollection = targetCollectionId;
    state.selectionAnchor = newId;
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.rowsDirty = true;
    ExpandOutlinerAncestors(panel, newId);
    RebuildOutlinerRows(panel);
    EnsureOutlinerRowVisible(panel, newId);
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    CommitSceneHistory(panel, "添加插件物体");
    return newId;
}

namespace {

json PluginComponentFieldsToJson(const std::vector<SceneScriptField>& fields) {
    json result = json::object();
    for (const SceneScriptField& field : fields) {
        switch (static_cast<ScriptFieldType>(field.type)) {
        case ScriptFieldType::String:
            result[field.name] = field.text;
            break;
        case ScriptFieldType::Vector2:
            result[field.name] = {field.value[0], field.value[1]};
            break;
        case ScriptFieldType::Vector3:
        case ScriptFieldType::Vector4:
            result[field.name] = {field.value[0], field.value[1], field.value[2]};
            if (field.type == static_cast<int>(ScriptFieldType::Vector4)) {
                result[field.name].push_back(field.value[3]);
            }
            break;
        case ScriptFieldType::Bool:
            result[field.name] = field.value[0] != 0.0f;
            break;
        case ScriptFieldType::Int:
        case ScriptFieldType::GameObject:
            result[field.name] = static_cast<int>(std::lround(field.value[0]));
            break;
        case ScriptFieldType::Float:
        default:
            result[field.name] = field.value[0];
            break;
        }
    }
    return result;
}

bool ApplyPluginComponentFieldsFromJson(const json& patch,
                                        std::vector<SceneScriptField>& fields) {
    if (!patch.is_object()) return false;
    bool changed = false;
    for (SceneScriptField& field : fields) {
        const auto it = patch.find(field.name);
        if (it == patch.end()) continue;
        const ScriptFieldType type = static_cast<ScriptFieldType>(field.type);
        if (type == ScriptFieldType::String) {
            if (it->is_string()) {
                const std::string text = it->get<std::string>();
                if (text != field.text) {
                    field.text = text;
                    changed = true;
                }
            }
        } else if (type == ScriptFieldType::Vector2 || type == ScriptFieldType::Vector3 ||
                   type == ScriptFieldType::Vector4) {
            if (it->is_array()) {
                const size_t count = type == ScriptFieldType::Vector2
                                         ? 2
                                         : (type == ScriptFieldType::Vector3 ? 3 : 4);
                for (size_t i = 0; i < count && i < it->size(); ++i) {
                    if (!(*it)[i].is_number()) continue;
                    const float value = static_cast<float>((*it)[i].get<double>());
                    if (field.value[i] != value) {
                        field.value[i] = value;
                        changed = true;
                    }
                }
            }
        } else {
            float value = field.value[0];
            if (it->is_boolean()) {
                value = it->get<bool>() ? 1.0f : 0.0f;
            } else if (it->is_number()) {
                value = static_cast<float>(it->get<double>());
                if (type == ScriptFieldType::Int || type == ScriptFieldType::GameObject) {
                    value = std::round(value);
                }
                if (type == ScriptFieldType::Bool) value = value != 0.0f ? 1.0f : 0.0f;
            } else {
                continue;
            }
            if (field.value[0] != value) {
                field.value[0] = value;
                changed = true;
            }
        }
    }
    return changed;
}

} // namespace

bool EditorWorkspace::AddPluginComponentWithHistory(int objectId,
                                                    const std::string& componentId,
                                                    std::string* error) {
    Panel* panel = FindPanel(ActiveScenePanelId());
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        if (error) *error = "物体不存在";
        return false;
    }
    const ScriptClassInfo* info = Plugins().FindComponentClassInfo(componentId);
    if (!info) {
        if (error) *error = std::string(Tr("未注册的插件组件：")) + componentId;
        return false;
    }
    SceneScriptInstance instance;
    instance.path = info->sourcePath;
    instance.className = info->name;
    for (const ScriptFieldInfo& fieldInfo : info->fields) {
        SceneScriptField field;
        field.name = fieldInfo.name;
        field.type = static_cast<int>(fieldInfo.type);
        for (int i = 0; i < 4; ++i) field.value[i] = fieldInfo.defaultValues[i];
        field.text = fieldInfo.defaultString;
        instance.fields.push_back(std::move(field));
    }
    object->scripts.push_back(std::move(instance));
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, "添加插件组件");
    return true;
}

bool EditorWorkspace::RemovePluginComponentWithHistory(int objectId,
                                                       const std::string& componentId,
                                                       std::string* error) {
    Panel* panel = FindPanel(ActiveScenePanelId());
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        if (error) *error = "物体不存在";
        return false;
    }
    const std::string path = "@plugin/" + componentId;
    const size_t before = object->scripts.size();
    object->scripts.erase(
        std::remove_if(object->scripts.begin(), object->scripts.end(),
                       [&](const SceneScriptInstance& s) { return s.path == path; }),
        object->scripts.end());
    if (object->scripts.size() == before) {
        if (error) *error = "物体没有该插件组件";
        return false;
    }
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, "移除插件组件");
    return true;
}

void EditorWorkspace::UpdatePluginComponents(float dt) {
    struct Job {
        int objectId = -1;
        int instanceIndex = -1;
        std::string componentId;
        std::string fieldsJson;
    };
    for (auto& panelPtr : panels_) {
        Panel* panel = panelPtr.get();
        if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) continue;
        std::vector<Job> jobs;
        for (const SceneObject& object : panel->scene.doc.Objects()) {
            for (size_t i = 0; i < object.scripts.size(); ++i) {
                const SceneScriptInstance& script = object.scripts[i];
                if (script.path.empty() || script.className.empty() ||
                    script.path != "@plugin/" + script.className) {
                    continue;
                }
                jobs.push_back({object.id, static_cast<int>(i), script.className,
                                PluginComponentFieldsToJson(script.fields).dump()});
            }
        }
        for (const Job& job : jobs) {
            std::string resultJson;
            if (!Plugins().UpdatePluginComponent(job.componentId, job.objectId, dt,
                                                 job.fieldsJson, &resultJson)) {
                continue;
            }
            try {
                const json patch = json::parse(resultJson);
                SceneObject* object = panel->scene.doc.FindObject(job.objectId);
                if (!object || job.instanceIndex < 0 ||
                    job.instanceIndex >= static_cast<int>(object->scripts.size())) {
                    continue;
                }
                SceneScriptInstance& instance =
                    object->scripts[static_cast<size_t>(job.instanceIndex)];
                if (instance.className != job.componentId) continue;
                if (ApplyPluginComponentFieldsFromJson(patch, instance.fields)) {
                    MarkSceneDirty(*panel);
                }
            } catch (...) {
            }
        }
    }
}

bool EditorWorkspace::DeleteSceneObjectWithHistory(int objectId, std::string* error) {
    const int panelId = ActiveScenePanelId();
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    if (!panel->scene.doc.DeleteObject(objectId)) {
        if (error) *error = "物体不存在或无法删除";
        return false;
    }
    panel->scene.selected.erase(objectId);
    if (panel->scene.activeObject == objectId) {
        panel->scene.activeObject = -1;
    }
    CommitSceneHistory(*panel, "插件删除物体");
    return true;
}

bool EditorWorkspace::RenameSceneObjectWithHistory(int objectId, const std::string& newName,
                                                   std::string* error) {
    const int panelId = ActiveScenePanelId();
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    if (!panel->scene.doc.RenameObject(objectId, newName, *error)) return false;
    CommitSceneHistory(*panel, "插件重命名物体");
    return true;
}

namespace {

bool ResolvePluginComponentType(const std::string& name, SceneComponentType* out) {
    auto normalize = [](std::string text) {
        std::string result;
        for (char c : text) {
            if (c == ' ' || c == '_' || c == '-') continue;
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            result.push_back(c);
        }
        return result;
    };
    const std::string wanted = normalize(name);
    static const SceneComponentType kTypes[] = {
        SceneComponentType::Transform, SceneComponentType::Mesh,
        SceneComponentType::MeshRenderer, SceneComponentType::Light,
        SceneComponentType::Camera, SceneComponentType::UIImage,
        SceneComponentType::UIText, SceneComponentType::UIButton,
        SceneComponentType::UICheckbox, SceneComponentType::UISlider,
        SceneComponentType::UIInputField, SceneComponentType::UIPanel,
        SceneComponentType::Collider, SceneComponentType::Rigidbody,
    };
    for (SceneComponentType type : kTypes) {
        if (normalize(SceneComponentTypeName(type)) == wanted) {
            if (out) *out = type;
            return true;
        }
    }
    return false;
}

} // namespace

bool EditorWorkspace::AddSceneComponentWithHistory(int objectId, const std::string& componentName,
                                                   std::string* error) {
    const int panelId = ActiveScenePanelId();
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    SceneComponentType type = SceneComponentType::Transform;
    if (!ResolvePluginComponentType(componentName, &type)) {
        if (error) *error = std::string(Tr("未知的组件类型：")) + componentName;
        return false;
    }
    std::string addError;
    if (!panel->scene.doc.AddComponent(objectId, type, addError)) {
        if (error) *error = addError;
        return false;
    }
    CommitSceneHistory(*panel, "插件添加组件");
    return true;
}

bool EditorWorkspace::RemoveSceneComponentWithHistory(int objectId,
                                                       const std::string& componentName,
                                                       std::string* error) {
    const int panelId = ActiveScenePanelId();
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        if (error) *error = "没有打开的场景编辑器";
        return false;
    }
    SceneComponentType type = SceneComponentType::Transform;
    if (!ResolvePluginComponentType(componentName, &type)) {
        if (error) *error = std::string(Tr("未知的组件类型：")) + componentName;
        return false;
    }
    std::string removeError;
    if (!panel->scene.doc.RemoveComponent(objectId, type, removeError)) {
        if (error) *error = removeError;
        return false;
    }
    CommitSceneHistory(*panel, "插件移除组件");
    return true;
}

std::vector<int> EditorWorkspace::ActiveSceneSelectedObjectIds() const {
    std::vector<int> ids;
    const Panel* panel = FindPanel(ActiveScenePanelId());
    if (!panel || panel->type != PanelType::SceneEditor) {
        return ids;
    }
    for (int id : panel->scene.selected) {
        if (id >= 0 && panel->scene.doc.IsObject(id)) {
            ids.push_back(id);
        }
    }
    return ids;
}

bool EditorWorkspace::SelectSceneObject(int objectId) {
    Panel* panel = FindPanel(ActiveScenePanelId());
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded || objectId < 0 ||
        !panel->scene.doc.IsObject(objectId)) {
        return false;
    }
    panel->scene.selected.clear();
    panel->scene.selected.insert(objectId);
    panel->scene.activeObject = objectId;
    panel->scene.selectionAnchor = objectId;
    return true;
}

std::string EditorWorkspace::PanelListJson() const {
    // Documented v3 shape: comma separated "panelId:type" tokens such as
    // "3:scene,4:com.example.panel". Plugin panels report their registered type
    // id so a plugin can find and re-activate its own existing instances.
    std::string out;
    bool first = true;
    for (int i = 0; i < PanelCount(); ++i) {
        const int panelId = PanelIdAt(i);
        const PanelType type = PanelTypeAt(i);
        std::string name = "unknown";
        if (type == PanelType::SceneEditor) name = "scene";
        else if (type == PanelType::CodeEditor) name = "code";
        else if (type == PanelType::FileExplorer) name = "explorer";
        else if (type == PanelType::MaterialGraph) name = "material";
        else if (type == PanelType::Terminal) name = "terminal";
        else if (type == PanelType::Plugin) {
            const Panel* panel = FindPanel(panelId);
            name = panel && !panel->pluginTypeId.empty() ? panel->pluginTypeId : "plugin";
        }
        if (!first) out += ",";
        first = false;
        out += std::to_string(panelId) + ":" + name;
    }
    return out;
}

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
