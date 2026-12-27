Rect EditorWorkspace::SceneLightRemoveRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.lightRemoveButton;
}

Rect EditorWorkspace::SceneCameraRemoveRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.cameraRemoveButton;
}

Rect EditorWorkspace::SceneMeshRemoveRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.meshRemoveButton;
}

Rect EditorWorkspace::SceneMeshRendererRemoveRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (rendererIndex < 0 || static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].removeButton;
}

std::shared_ptr<const SceneMaterialRuntime> EditorWorkspace::SceneRendererMaterialRuntime(
    int panelId, int objectId, int rendererIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return nullptr;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return nullptr;
    }
    const SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    return AcquireSceneMaterialRuntime(projectRoot_, renderer.materialFile, renderer.materialMode);
}

void EditorWorkspace::StartScenePropertyEdit(Panel& panel, ScenePropertyField field,
                                             int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded ||
        field == ScenePropertyField::None || IsSceneEnumField(field) ||
        IsMeshRendererToggle(field)) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return;
    }
    const Rect fieldRect = ScenePropertyFieldRect(panel, field, rendererIndex);
    if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) {
        return;
    }
    propertyEdit_ = PropertyEditState{};
    propertyEdit_.field = field;
    propertyEdit_.panelId = panel.id;
    propertyEdit_.objectId = state.activeObject;
    propertyEdit_.rendererIndex = rendererIndex;
    propertyEdit_.dirtyBefore = state.dirty;
    propertyEdit_.blinkStart = time_;
    propertyEdit_.mouseSelecting = false;
    propertyEdit_.scrollX = 0.0f;
    if (IsLightField(field)) {
        if (!object->light.has_value()) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
        // Light edits remember the whole component so Esc (or a rejected
        // value) restores it exactly, including inner-angle clamping.
        propertyEdit_.restoreLight = true;
        propertyEdit_.originalLight = *object->light;
    }
    if (IsCameraField(field)) {
        if (!object->camera.has_value()) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
        // Camera edits snapshot the whole component so Esc / rejected values
        // restore every field, including related near/far and rect values.
        propertyEdit_.restoreCamera = true;
        propertyEdit_.originalCamera = *object->camera;
    }
    if (IsMeshRendererField(field)) {
        if (rendererIndex < 0 ||
            static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
        propertyEdit_.restoreMeshRenderer = true;
        propertyEdit_.originalMeshRenderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    }
    if (field == ScenePropertyField::Name) {
        propertyEdit_.text = object->name;
        propertyEdit_.originalText = object->name;
    } else if (field == ScenePropertyField::LightColor) {
        propertyEdit_.text = FormatLightHexColor(object->light->color);
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (field == ScenePropertyField::CameraBackgroundColor) {
        propertyEdit_.text = FormatLightHexColor(object->camera->backgroundColor);
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (field == ScenePropertyField::MeshRendererMaterialFile) {
        propertyEdit_.text =
            object->meshRenderers[static_cast<size_t>(rendererIndex)].materialFile;
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (field == ScenePropertyField::MeshRendererId) {
        propertyEdit_.text = object->meshRenderers[static_cast<size_t>(rendererIndex)].id;
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (IsMeshRendererField(field)) {
        const float value = SceneMeshRendererFieldValue(
            object->meshRenderers[static_cast<size_t>(rendererIndex)], field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (IsCameraField(field)) {
        const float value = SceneCameraFieldValue(*object->camera, field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    } else {
        const float value = SceneFieldValue(*object, field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    }
    propertyEdit_.SelectAll();
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    RefreshScenePropertyEditScroll();
}

void EditorWorkspace::StartSceneScriptFieldEdit(Panel& panel, int instanceIndex, int fieldIndex,
                                                int component,
                                                SceneScriptFieldLayout layoutField) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || instanceIndex < 0 ||
        static_cast<size_t>(instanceIndex) >= object->scripts.size()) {
        return;
    }
    SceneScriptInstance& script = object->scripts[static_cast<size_t>(instanceIndex)];
    if (fieldIndex < 0 || static_cast<size_t>(fieldIndex) >= script.fields.size()) {
        return;
    }
    if (layoutField.rect.w <= 1.0f || layoutField.rect.h <= 1.0f) {
        return;
    }
    SceneScriptField& field = script.fields[static_cast<size_t>(fieldIndex)];
    const int element = component >= 0 && component < 4 ? component : 0;
    propertyEdit_ = PropertyEditState{};
    propertyEdit_.field = ScenePropertyField::None;
    propertyEdit_.panelId = panel.id;
    propertyEdit_.objectId = state.activeObject;
    propertyEdit_.scriptInstance = instanceIndex;
    propertyEdit_.scriptField = fieldIndex;
    propertyEdit_.scriptComponent = component;
    propertyEdit_.dirtyBefore = state.dirty;
    propertyEdit_.blinkStart = time_;
    propertyEdit_.mouseSelecting = false;
    propertyEdit_.scrollX = 0.0f;
    for (int i = 0; i < 4; ++i) {
        propertyEdit_.originalScriptValue[i] = field.value[i];
    }
    propertyEdit_.originalScriptText = field.text;
    propertyEdit_.originalValue = field.value[element];
    const int type = layoutField.type;
    if (type == static_cast<int>(intro::ScriptFieldType::Bool)) {
        propertyEdit_.text = field.value[element] != 0.0f ? "true" : "false";
    } else if (type == static_cast<int>(intro::ScriptFieldType::Int)) {
        propertyEdit_.text = std::to_string(static_cast<int>(field.value[element]));
    } else if (type == static_cast<int>(intro::ScriptFieldType::String)) {
        propertyEdit_.text = field.text;
    } else {
        propertyEdit_.text = FormatSceneNumber(field.value[element]);
    }
    propertyEdit_.originalText = propertyEdit_.text;
    propertyEdit_.SelectAll();
    state.lastClickId = -1;
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    RefreshScenePropertyEditScroll();
}

const intro::ScriptClassInfo* EditorWorkspace::FindScriptClassInfo(const std::string& scriptPath,
                                                                   const std::string& className) {
    if (scriptPath.empty()) {
        return nullptr;
    }
    if (scriptInfoParsed_.find(scriptPath) == scriptInfoParsed_.end()) {
        scriptInfoParsed_[scriptPath] = true;
        intro::ScriptParseResult parsed;
        const std::filesystem::path abs =
            projectRoot_ / platform::Utf8ToWide(scriptPath);
        std::ifstream in(abs, std::ios::binary);
        if (in) {
            std::ostringstream buffer;
            buffer << in.rdbuf();
            parsed = intro::ParseScriptSource(buffer.str(), scriptPath);
        }
        scriptInfoCache_[scriptPath] = std::move(parsed);
    }
    const auto it = scriptInfoCache_.find(scriptPath);
    if (it == scriptInfoCache_.end()) {
        return nullptr;
    }
    for (const intro::ScriptClassInfo& cls : it->second.classes) {
        if (cls.name == className) {
            return &cls;
        }
    }
    return nullptr;
}

int EditorWorkspace::ScriptFieldType(const SceneScriptInstance& script, int fieldIndex) {
    if (fieldIndex >= 0 && static_cast<size_t>(fieldIndex) < script.fields.size()) {
        const intro::ScriptClassInfo* cls = FindScriptClassInfo(script.path, script.className);
        if (cls && static_cast<size_t>(fieldIndex) < cls->fields.size()) {
            return static_cast<int>(cls->fields[static_cast<size_t>(fieldIndex)].type);
        }
        const int stored = script.fields[static_cast<size_t>(fieldIndex)].type;
        if (stored >= static_cast<int>(intro::ScriptFieldType::Float) &&
            stored <= static_cast<int>(intro::ScriptFieldType::Vector4)) {
            return stored;
        }
    }
    return static_cast<int>(intro::ScriptFieldType::Float);
}

Rect EditorWorkspace::ScenePropertyEditFieldRect(const Panel& panel) const {
    if (propertyEdit_.scriptInstance >= 0) {
        const ScenePropertyLayout& layout = panel.scene.propertyLayout;
        if (propertyEdit_.scriptInstance < static_cast<int>(layout.scripts.size())) {
            const SceneScriptLayout& scriptLayout =
                layout.scripts[static_cast<size_t>(propertyEdit_.scriptInstance)];
            for (const SceneScriptFieldLayout& field : scriptLayout.fields) {
                if (field.field == propertyEdit_.scriptField &&
                    ((propertyEdit_.scriptComponent < 0 && field.component < 0) ||
                     field.component == propertyEdit_.scriptComponent)) {
                    return field.rect;
                }
            }
        }
        return {};
    }
    if (propertyEdit_.field == ScenePropertyField::None) {
        return {};
    }
    return ScenePropertyFieldRect(panel, propertyEdit_.field, propertyEdit_.rendererIndex);
}

void EditorWorkspace::HandleScenePropertiesPress(Panel& panel, const UiInput& input) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (!prop.contains(input.mouseX, input.mouseY)) {
        return;
    }
    if (!state.doc.FindObject(state.activeObject)) {
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.lightRemoveButton.w > 1.0f &&
        state.propertyLayout.lightRemoveButton.contains(input.mouseX, input.mouseY)) {
        (void)RemoveLightFromActiveObject(panel);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.cameraRemoveButton.w > 1.0f &&
        state.propertyLayout.cameraRemoveButton.contains(input.mouseX, input.mouseY)) {
        (void)RemoveCameraFromActiveObject(panel);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.meshRemoveButton.w > 1.0f &&
        state.propertyLayout.meshRemoveButton.contains(input.mouseX, input.mouseY)) {
        (void)RemoveSceneComponentFromActiveObject(panel, SceneComponentType::Mesh);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.addComponentButton.w > 1.0f &&
        state.propertyLayout.addComponentButton.contains(input.mouseX, input.mouseY)) {
        OpenComponentPicker(panel);
        return;
    }
    if (state.propertyLayout.componentsHeader.contains(input.mouseX, input.mouseY)) {
        state.componentsExpanded = !state.componentsExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded &&
        state.propertyLayout.transformHeader.contains(input.mouseX, input.mouseY)) {
        state.transformExpanded = !state.transformExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.meshHeader.w > 1.0f &&
        state.propertyLayout.meshHeader.contains(input.mouseX, input.mouseY)) {
        state.meshExpanded = !state.meshExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded) {
        for (size_t r = 0; r < state.propertyLayout.meshRenderers.size(); ++r) {
            const SceneMeshRendererLayout& rendererLayout =
                state.propertyLayout.meshRenderers[r];
            if (rendererLayout.removeButton.w > 1.0f &&
                rendererLayout.removeButton.contains(input.mouseX, input.mouseY)) {
                (void)RemoveMeshRendererFromActiveObject(panel, static_cast<int>(r));
                return;
            }
            if (rendererLayout.header.w > 1.0f &&
                rendererLayout.header.contains(input.mouseX, input.mouseY)) {
                if (r < state.meshRendererExpanded.size()) {
                    state.meshRendererExpanded[r] = !state.meshRendererExpanded[r];
                }
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                ClampScenePropertiesScroll(panel);
                return;
            }
            // Old texture / Mapping controls were removed. The card only has
            // the generic 编号 / 材质文件 / 模式 fields handled below.
        }
    }
    if (state.componentsExpanded && state.propertyLayout.lightHeader.w > 0.0f &&
        state.propertyLayout.lightHeader.contains(input.mouseX, input.mouseY)) {
        state.lightExpanded = !state.lightExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.cameraHeader.w > 0.0f &&
        state.propertyLayout.cameraHeader.contains(input.mouseX, input.mouseY)) {
        state.cameraExpanded = !state.cameraExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    for (size_t scriptIndex = 0; scriptIndex < state.propertyLayout.scripts.size();
         ++scriptIndex) {
        const SceneScriptLayout& scriptLayout = state.propertyLayout.scripts[scriptIndex];
        if (scriptLayout.removeButton.w > 1.0f &&
            scriptLayout.removeButton.contains(input.mouseX, input.mouseY)) {
            SceneObject* object = state.doc.FindObject(state.activeObject);
            if (object && scriptIndex < object->scripts.size()) {
                CancelScenePropertyEdit();
                object->scripts.erase(object->scripts.begin() +
                                      static_cast<std::ptrdiff_t>(scriptIndex));
                MarkSceneDirty(panel);
                CommitSceneHistory(panel, "移除脚本组件");
            }
            return;
        }
        for (const SceneScriptFieldLayout& fieldLayout : scriptLayout.fields) {
            if (fieldLayout.rect.w <= 1.0f || fieldLayout.rect.h <= 1.0f ||
                !fieldLayout.rect.contains(input.mouseX, input.mouseY)) {
                continue;
            }
            StartSceneScriptFieldEdit(panel, fieldLayout.instance, fieldLayout.field,
                                      fieldLayout.component, fieldLayout);
            return;
        }
    }
    for (int index = 0; index < static_cast<int>(ScenePropertyField::Count); ++index) {
        const Rect fieldRect = state.propertyLayout.fields[index];
        if (fieldRect.w > 1.0f && fieldRect.h > 1.0f &&
            fieldRect.contains(input.mouseX, input.mouseY)) {
            const ScenePropertyField field = static_cast<ScenePropertyField>(index);
            if (IsSceneEnumField(field)) {
                // A real dropdown: clicking opens the list of choices anchored
                // below the field. The value only changes when an option is
                // picked.
                OpenPropertyDropdown(panel, field);
            } else if (IsMeshRendererToggle(field)) {
                (void)ToggleSceneMeshRendererFlag(panel, field);
            } else {
                StartScenePropertyEdit(panel, field);
            }
            return;
        }
    }
    if (state.componentsExpanded) {
        for (size_t r = 0; r < state.propertyLayout.meshRenderers.size(); ++r) {
            const SceneMeshRendererLayout& rendererLayout =
                state.propertyLayout.meshRenderers[r];
            for (const SceneMeshRendererRow& row : BuildSceneMeshRendererRows()) {
                const Rect fieldRect = rendererLayout.fields[static_cast<int>(row.field)];
                if (row.field == ScenePropertyField::MeshRendererMaterialFile) {
                    // The filename on the left is read-only; material files
                    // are chosen through the button on the right.
                    const Rect button = rendererLayout.materialFileButton;
                    if (button.w > 1.0f && button.h > 1.0f &&
                        button.contains(input.mouseX, input.mouseY)) {
                        BrowseSceneMaterialFile(panel, static_cast<int>(r));
                        return;
                    }
                    continue;
                }
                if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f ||
                    !fieldRect.contains(input.mouseX, input.mouseY)) {
                    continue;
                }
                if (row.field == ScenePropertyField::MeshRendererMaterialMode) {
                    OpenPropertyDropdown(panel, row.field, static_cast<int>(r));
                } else {
                    StartScenePropertyEdit(panel, row.field, static_cast<int>(r));
                }
                return;
            }
        }
    }
}

void EditorWorkspace::ClosePropertyPopup() { propertyPopup_ = PropertyPopupState{}; }

void EditorWorkspace::OpenPropertyDropdown(Panel& panel, ScenePropertyField field,
                                            int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !IsSceneEnumField(field)) {
        return;
    }
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return;
    }
    const int index = static_cast<int>(field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return;
    }
    Rect fieldRect{};
    if (field == ScenePropertyField::MeshRendererMaterialMode) {
        if (rendererIndex < 0 ||
            static_cast<size_t>(rendererIndex) >= state.propertyLayout.meshRenderers.size()) {
            return;
        }
        fieldRect = state.propertyLayout.meshRenderers[static_cast<size_t>(rendererIndex)]
                        .fields[index];
    } else if (IsCameraField(field)) {
        if (!object->camera.has_value() || !IsCameraEnumField(field)) {
            return;
        }
        fieldRect = state.propertyLayout.fields[index];
    } else {
        if (!object->light.has_value()) {
            return;
        }
        fieldRect = state.propertyLayout.fields[index];
        const SceneLight& light = *object->light;
        if (field == ScenePropertyField::LightMode && light.type == SceneLightType::Area) {
            return; // Area lights are fixed to Baked, like Unity's Inspector.
        }
        if (field == ScenePropertyField::LightAreaShape && light.type != SceneLightType::Area) {
            return;
        }
        if (field == ScenePropertyField::ShadowType && light.type == SceneLightType::Area) {
            return;
        }
    }
    if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) {
        return;
    }
    const int count = SceneEnumOptionCount(field);
    if (count <= 0 || count > kMaxPropertyPopupItems) {
        return;
    }
    propertyPopup_ = PropertyPopupState{};
    propertyPopup_.kind = PropertyPopupKind::Dropdown;
    propertyPopup_.panelId = panel.id;
    propertyPopup_.objectId = state.activeObject;
    propertyPopup_.rendererIndex = rendererIndex;
    propertyPopup_.field = field;
    propertyPopup_.anchor = fieldRect;
    int current = -1;
    if (field == ScenePropertyField::MeshRendererMaterialMode) {
        current = rendererIndex >= 0 &&
                          static_cast<size_t>(rendererIndex) < object->meshRenderers.size()
                      ? static_cast<int>(
                            object->meshRenderers[static_cast<size_t>(rendererIndex)].materialMode)
                      : -1;
    } else {
        current = SceneEnumCurrentIndex(*object, field);
    }
    propertyPopup_.selectedIndex = current;
    propertyPopup_.itemCount = count;
    for (int i = 0; i < count; ++i) {
        propertyPopup_.labels[i] = SceneEnumOptionLabel(field, i);
        propertyPopup_.enabled[i] = true;
    }
    LayoutPropertyPopup();
}

void EditorWorkspace::OpenComponentPicker(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return;
    }
    const Rect anchor = state.propertyLayout.addComponentButton;
    if (anchor.w <= 1.0f || anchor.h <= 1.0f) {
        return;
    }
    propertyPopup_ = PropertyPopupState{};
    propertyPopup_.kind = PropertyPopupKind::ComponentPicker;
    propertyPopup_.panelId = panel.id;
    propertyPopup_.objectId = state.activeObject;
    propertyPopup_.field = ScenePropertyField::None;
    propertyPopup_.anchor = anchor;
    const SceneComponentType* types = kComponentPickerTypes;
    propertyPopup_.itemCount = kComponentPickerCount;
    for (int i = 0; i < kComponentPickerCount; ++i) {
        const bool owned = state.doc.HasComponent(state.activeObject, types[i]);
        propertyPopup_.labels[i] = SceneComponentDisplayName(types[i]);
        if (types[i] == SceneComponentType::MeshRenderer) {
            // Mesh Renderer is repeatable: every click appends another one.
            propertyPopup_.enabled[i] = true;
            propertyPopup_.hints[i] = owned ? "可添加多个" : "";
        } else {
            propertyPopup_.enabled[i] = types[i] != SceneComponentType::Transform && !owned;
            propertyPopup_.hints[i] =
                types[i] == SceneComponentType::Transform ? "已有（唯一）" : (owned ? "已有" : "");
        }
    }
    propertyPopup_.selectedIndex = -1;
    LayoutPropertyPopup();
}

bool EditorWorkspace::SetScenePropertyEnum(Panel& panel, ScenePropertyField field,
                                           int optionIndex, int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !IsSceneEnumField(field)) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return false;
    }
    const int count = SceneEnumOptionCount(field);
    if (optionIndex < 0 || optionIndex >= count) {
        return false;
    }
    if (field == ScenePropertyField::MeshRendererMaterialMode) {
        if (rendererIndex < 0 ||
            static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
            return false;
        }
        SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
        const SceneMaterialMode mode =
            optionIndex == 0 ? SceneMaterialMode::Realtime : SceneMaterialMode::Baked;
        if (renderer.materialMode == mode) {
            return true;
        }
        renderer.materialMode = mode;
        MarkSceneDirty(panel);
        LayoutSceneProperties(panel);
        ClampScenePropertiesScroll(panel);
        state.typeAheadPrefix.clear();
        CommitSceneHistory(panel, ScenePropertyHistoryLabel(field));
        return true;
    }
    if (IsCameraField(field)) {
        if (!object->camera.has_value() || !IsCameraEnumField(field)) {
            return false;
        }
        SceneCamera& camera = *object->camera;
        const int current = SceneEnumCurrentIndex(*object, field);
        if (optionIndex == current) {
            return true;
        }
        if (field != ScenePropertyField::CameraProjection) {
            return false;
        }
        camera.projection = static_cast<SceneCameraProjection>(optionIndex);
        MarkSceneDirty(panel);
        LayoutSceneProperties(panel);
        ClampScenePropertiesScroll(panel);
        state.typeAheadPrefix.clear();
        CommitSceneHistory(panel, ScenePropertyHistoryLabel(field));
        return true;
    }
    if (!object->light.has_value()) {
        return false;
    }
    SceneLight& light = *object->light;
    const int current = SceneEnumCurrentIndex(*object, field);
    if (optionIndex == current) {
        return true;
    }
    switch (field) {
    case ScenePropertyField::LightType:
        light.type = static_cast<SceneLightType>(optionIndex);
        if (light.type == SceneLightType::Area) {
            light.mode = SceneLightMode::Baked;
        }
        break;
    case ScenePropertyField::LightMode:
        if (light.type == SceneLightType::Area) {
            return false;
        }
        light.mode = static_cast<SceneLightMode>(optionIndex);
        break;
    case ScenePropertyField::LightAreaShape:
        if (light.type != SceneLightType::Area) {
            return false;
        }
        light.areaShape = static_cast<SceneAreaLightShape>(optionIndex);
        break;
    case ScenePropertyField::ShadowType:
        if (light.type == SceneLightType::Area) {
            return false;
        }
        light.shadowType = static_cast<SceneShadowType>(optionIndex);
        break;
    default:
        return false;
    }
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    state.typeAheadPrefix.clear();
    CommitSceneHistory(panel, ScenePropertyHistoryLabel(field));
    return true;
}

bool EditorWorkspace::AddComponentToActiveObject(Panel& panel, SceneComponentType type) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    std::string error;
    if (!state.doc.AddComponent(state.activeObject, type, error)) {
        return false;
    }
    state.componentsExpanded = true;
    if (type == SceneComponentType::Light) {
        state.lightExpanded = true;
    } else if (type == SceneComponentType::Camera) {
        state.cameraExpanded = true;
    } else if (type == SceneComponentType::Mesh) {
        state.meshExpanded = true;
    } else if (type == SceneComponentType::MeshRenderer) {
        state.meshRendererExpanded.push_back(true);
    }
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    const char* label = "添加组件";
    if (type == SceneComponentType::Light) {
        label = "添加光源组件";
    } else if (type == SceneComponentType::Camera) {
        label = "添加相机组件";
    } else if (type == SceneComponentType::Mesh) {
        label = "添加 Mesh 组件";
    } else if (type == SceneComponentType::MeshRenderer) {
        label = "添加 Mesh Renderer 组件";
    }
    CommitSceneHistory(panel, label);
    return true;
}

bool EditorWorkspace::RemoveSceneComponentFromActiveObject(Panel& panel,
                                                          SceneComponentType type) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    std::string error;
    if (!state.doc.RemoveComponent(state.activeObject, type, error)) {
        return false;
    }
    if (type == SceneComponentType::Mesh) {
        ExitSceneMeshEditMode(panel);
        ExitSceneMaterialMode(panel);
    } else if (type == SceneComponentType::MeshRenderer) {
        if (!state.meshRendererExpanded.empty()) {
            state.meshRendererExpanded.pop_back();
        }
        const SceneObject* active = state.doc.FindObject(state.activeObject);
        if (!active || active->meshRenderers.empty()) {
            ExitSceneMaterialMode(panel);
        }
    }
    state.componentsExpanded = true;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    const char* label = "移除 Mesh Renderer 组件";
    if (type == SceneComponentType::Light) {
        label = "移除光源组件";
    } else if (type == SceneComponentType::Camera) {
        label = "移除相机组件";
    } else if (type == SceneComponentType::Mesh) {
        label = "移除 Mesh 组件";
    }
    CommitSceneHistory(panel, label);
    return true;
}

bool EditorWorkspace::RemoveMeshRendererFromActiveObject(Panel& panel, int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    std::string error;
    if (!state.doc.RemoveMeshRenderer(state.activeObject, rendererIndex, error)) {
        return false;
    }
    if (rendererIndex >= 0 &&
        static_cast<size_t>(rendererIndex) < state.meshRendererExpanded.size()) {
        state.meshRendererExpanded.erase(state.meshRendererExpanded.begin() + rendererIndex);
    }
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    if (!active || active->meshRenderers.empty()) {
        ExitSceneMaterialMode(panel);
    }
    state.componentsExpanded = true;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, "移除 Mesh Renderer 组件");
    return true;
}

bool EditorWorkspace::RemoveLightFromActiveObject(Panel& panel) {
    return RemoveSceneComponentFromActiveObject(panel, SceneComponentType::Light);
}

bool EditorWorkspace::RemoveCameraFromActiveObject(Panel& panel) {
    return RemoveSceneComponentFromActiveObject(panel, SceneComponentType::Camera);
}

bool EditorWorkspace::ToggleSceneMeshRendererFlag(Panel& panel, ScenePropertyField field,
                                                  int rendererIndex) {
    (void)rendererIndex;
    (void)panel;
    (void)field;
    return false;
}

void EditorWorkspace::LayoutPropertyPopup() {
    if (propertyPopup_.kind == PropertyPopupKind::None) {
        return;
    }
    Panel* panel = FindPanel(propertyPopup_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        ClosePropertyPopup();
        return;
    }
    SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || state.activeObject != propertyPopup_.objectId) {
        ClosePropertyPopup();
        return;
    }
    Rect anchor{};
    if (propertyPopup_.kind == PropertyPopupKind::Dropdown) {
        const int index = static_cast<int>(propertyPopup_.field);
        if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count) ||
            !IsSceneEnumField(propertyPopup_.field)) {
            ClosePropertyPopup();
            return;
        }
        if (propertyPopup_.field == ScenePropertyField::MeshRendererMaterialMode) {
            const int rendererIndex = propertyPopup_.rendererIndex;
            if (rendererIndex < 0 ||
                static_cast<size_t>(rendererIndex) >= object->meshRenderers.size() ||
                static_cast<size_t>(rendererIndex) >= state.propertyLayout.meshRenderers.size()) {
                ClosePropertyPopup();
                return;
            }
            anchor = state.propertyLayout.meshRenderers[static_cast<size_t>(rendererIndex)]
                         .fields[index];
            propertyPopup_.selectedIndex = static_cast<int>(
                object->meshRenderers[static_cast<size_t>(rendererIndex)].materialMode);
        } else if (IsCameraField(propertyPopup_.field)) {
            if (!object->camera.has_value() || !IsCameraEnumField(propertyPopup_.field)) {
                ClosePropertyPopup();
                return;
            }
            anchor = state.propertyLayout.fields[index];
            propertyPopup_.selectedIndex = SceneEnumCurrentIndex(*object, propertyPopup_.field);
        } else {
            if (!object->light.has_value()) {
                ClosePropertyPopup();
                return;
            }
            anchor = state.propertyLayout.fields[index];
            propertyPopup_.selectedIndex = SceneEnumCurrentIndex(*object, propertyPopup_.field);
        }
    } else {
        anchor = state.propertyLayout.addComponentButton;
        const SceneComponentType* types = kComponentPickerTypes;
        for (int i = 0; i < kComponentPickerCount; ++i) {
            const bool owned = state.doc.HasComponent(propertyPopup_.objectId, types[i]);
            if (types[i] == SceneComponentType::MeshRenderer) {
                // Keep the repeatable Mesh Renderer entry in sync every time
                // the picker is laid out.
                propertyPopup_.enabled[i] = true;
                propertyPopup_.hints[i] = owned ? "可添加多个" : "";
            } else {
                propertyPopup_.enabled[i] =
                    types[i] != SceneComponentType::Transform && !owned;
                propertyPopup_.hints[i] = types[i] == SceneComponentType::Transform
                                              ? "已有（唯一）"
                                              : (owned ? "已有" : "");
            }
        }
    }
    if (anchor.w <= 1.0f || anchor.h <= 1.0f) {
        ClosePropertyPopup();
        return;
    }
    propertyPopup_.anchor = anchor;
    const int count = std::clamp(propertyPopup_.itemCount, 0, kMaxPropertyPopupItems);
    const float itemHeight = S(30.0f);
    const float padding = S(5.0f);
    const float gap = S(2.0f);
    const float labelPxSize = 13.0f;
    const int labelPx = Px(labelPxSize);
    const int hintPx = Px(11.0f);
    float desiredWidth = std::max(anchor.w, S(132.0f));
    for (int i = 0; i < count; ++i) {
        const float labelWidth =
            fonts_.Measure(propertyPopup_.labels[i], kFaceRegular, labelPx);
        float hintWidth = 0.0f;
        if (!propertyPopup_.hints[i].empty()) {
            hintWidth = fonts_.Measure(propertyPopup_.hints[i], kFaceRegular, hintPx) + S(14.0f);
        }
        const float checkWidth =
            propertyPopup_.kind == PropertyPopupKind::Dropdown ? S(26.0f) : 0.0f;
        desiredWidth = std::max(desiredWidth, labelWidth + hintWidth + checkWidth + S(30.0f));
    }
    const Rect area = WorkArea();
    const float maxWidth = std::max(S(100.0f), area.w - S(12.0f));
    const float popupWidth = std::min(desiredWidth, maxWidth);
    const float popupHeight = padding * 2.0f + itemHeight * static_cast<float>(count);
    float x = anchor.x;
    x = std::clamp(x, area.x + S(6.0f),
                   std::max(area.x + S(6.0f), area.right() - popupWidth - S(6.0f)));
    float y = anchor.bottom() + gap;
    if (y + popupHeight > area.bottom() - S(6.0f)) {
        y = anchor.y - popupHeight - gap;
    }
    y = std::clamp(y, area.y + S(4.0f),
                   std::max(area.y + S(4.0f), area.bottom() - popupHeight - S(6.0f)));
    propertyPopup_.rect = {x, y, popupWidth, popupHeight};
    for (int i = 0; i < kMaxPropertyPopupItems; ++i) {
        propertyPopup_.items[i] = {};
    }
    for (int i = 0; i < count; ++i) {
        propertyPopup_.items[i] = {x + padding, y + padding + itemHeight * static_cast<float>(i),
                                   popupWidth - padding * 2.0f, itemHeight};
    }
}

void EditorWorkspace::UpdatePropertyPopupInput(const UiInput& input) {
    if (propertyPopup_.kind == PropertyPopupKind::None) {
        return;
    }
    LayoutPropertyPopup();
    if (propertyPopup_.kind == PropertyPopupKind::None) {
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        ClosePropertyPopup();
        return;
    }
    if (input.mousePressedRight) {
        ClosePropertyPopup();
        return;
    }
    if (std::fabs(input.scrollX) > 0.0001f || std::fabs(input.scrollY) > 0.0001f) {
        ClosePropertyPopup();
        return;
    }
    const float mx = input.mouseX;
    const float my = input.mouseY;
    if (input.mousePressed) {
        propertyPopup_.pressedItem = -1;
        if (!propertyPopup_.rect.contains(mx, my)) {
            ClosePropertyPopup();
            return;
        }
        for (int i = 0; i < propertyPopup_.itemCount; ++i) {
            if (propertyPopup_.items[i].contains(mx, my)) {
                if (propertyPopup_.enabled[i]) {
                    propertyPopup_.pressedItem = i;
                }
                break;
            }
        }
    }
    if (input.mouseReleased) {
        const int item = propertyPopup_.pressedItem;
        propertyPopup_.pressedItem = -1;
        if (item < 0 || item >= propertyPopup_.itemCount ||
            !propertyPopup_.items[item].contains(mx, my) ||
            !propertyPopup_.enabled[item]) {
            return;
        }
        const PropertyPopupKind kind = propertyPopup_.kind;
        const ScenePropertyField field = propertyPopup_.field;
        const int rendererIndex = propertyPopup_.rendererIndex;
        Panel* panel = FindPanel(propertyPopup_.panelId);
        ClosePropertyPopup();
        if (!panel || panel->type != PanelType::SceneEditor) {
            return;
        }
        if (kind == PropertyPopupKind::Dropdown) {
            (void)SetScenePropertyEnum(*panel, field, item, rendererIndex);
        } else if (kind == PropertyPopupKind::ComponentPicker) {
            const SceneComponentType type =
                item >= 0 && item < kComponentPickerCount
                    ? kComponentPickerTypes[item]
                    : SceneComponentType::Transform;
            (void)AddComponentToActiveObject(*panel, type);
        }
    }
}

Rect EditorWorkspace::PropertyPopupItemRect(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return {};
    }
    return propertyPopup_.items[index];
}

std::string EditorWorkspace::PropertyPopupItemLabelAt(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return {};
    }
    return propertyPopup_.labels[index];
}

std::string EditorWorkspace::PropertyPopupItemHintAt(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return {};
    }
    return propertyPopup_.hints[index];
}

bool EditorWorkspace::PropertyPopupItemEnabled(int index) const {
    if (propertyPopup_.kind == PropertyPopupKind::None || index < 0 ||
        index >= propertyPopup_.itemCount || index >= kMaxPropertyPopupItems) {
        return false;
    }
    return propertyPopup_.enabled[index];
}

bool EditorWorkspace::ApplyScenePropertyText(Panel& panel, const std::string& text,
                                             bool reportError) {
    if (!HasScenePropertyEdit() || panel.type != PanelType::SceneEditor ||
        !panel.scene.loaded || propertyEdit_.panelId != panel.id) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(propertyEdit_.objectId);
    if (!object) {
        return false;
    }
    if (propertyEdit_.scriptInstance >= 0) {
        if (propertyEdit_.scriptInstance >= static_cast<int>(object->scripts.size())) {
            return false;
        }
        SceneScriptInstance& script =
            object->scripts[static_cast<size_t>(propertyEdit_.scriptInstance)];
        if (propertyEdit_.scriptField < 0 ||
            propertyEdit_.scriptField >= static_cast<int>(script.fields.size())) {
            return false;
        }
        SceneScriptField& field = script.fields[static_cast<size_t>(propertyEdit_.scriptField)];
        const int type = ScriptFieldType(script, propertyEdit_.scriptField);
        if (type == static_cast<int>(intro::ScriptFieldType::String)) {
            field.text = text;
            propertyEdit_.error.clear();
            return true;
        }
        const int element = propertyEdit_.scriptComponent >= 0 &&
                                    propertyEdit_.scriptComponent < 4
                                ? propertyEdit_.scriptComponent
                                : 0;
        float value = 0.0f;
        if (type == static_cast<int>(intro::ScriptFieldType::Bool)) {
            std::string lowered;
            for (char c : text) {
                if (std::isspace(static_cast<unsigned char>(c)) == 0) {
                    lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                }
            }
            if (lowered == "true" || lowered == "1") {
                value = 1.0f;
            } else if (lowered == "false" || lowered == "0") {
                value = 0.0f;
            } else {
                if (reportError) {
                    propertyEdit_.error = "请输入 true 或 false";
                }
                return false;
            }
        } else {
            if (!ParseSceneNumber(text, value)) {
                if (reportError) {
                    propertyEdit_.error = "请输入有效数字";
                }
                return false;
            }
            if (type == static_cast<int>(intro::ScriptFieldType::Int)) {
                value = static_cast<float>(static_cast<int>(std::lround(value)));
            }
        }
        propertyEdit_.error.clear();
        field.value[element] = value;
        return true;
    }
    if (propertyEdit_.field == ScenePropertyField::Name) {
        const std::string previous = object->name;
        std::string error;
        if (!state.doc.RenameObject(propertyEdit_.objectId, text, error)) {
            if (reportError) {
                propertyEdit_.error = error.empty() ? "名称无效" : error;
            }
            return false;
        }
        propertyEdit_.error.clear();
        const SceneObject* renamed = state.doc.FindObject(propertyEdit_.objectId);
        if (renamed && renamed->name != previous) {
            MarkSceneDirty(panel);
            state.rowsDirty = true;
            RebuildOutlinerRows(panel);
            EnsureOutlinerRowVisible(panel, propertyEdit_.objectId);
        }
        return true;
    }
    if (IsMeshRendererField(propertyEdit_.field)) {
        if (propertyEdit_.rendererIndex < 0 ||
            static_cast<size_t>(propertyEdit_.rendererIndex) >= object->meshRenderers.size()) {
            return false;
        }
        SceneMeshRenderer& renderer =
            object->meshRenderers[static_cast<size_t>(propertyEdit_.rendererIndex)];
        if (propertyEdit_.field == ScenePropertyField::MeshRendererId) {
            std::string error;
            if (!state.doc.RenameMeshRenderer(propertyEdit_.objectId,
                                              propertyEdit_.rendererIndex, text, error)) {
                propertyEdit_.error = error.empty() ? "编号无效" : error;
                return false;
            }
            propertyEdit_.error.clear();
        } else if (propertyEdit_.field == ScenePropertyField::MeshRendererMaterialFile) {
            const std::string trimmed = TrimSceneMaterialFile(text);
            if (trimmed.size() > 260) {
                if (reportError) {
                    propertyEdit_.error = "材质文件名过长";
                }
                return false;
            }
            for (const char c : trimmed) {
                if (static_cast<unsigned char>(c) < 0x20) {
                    if (reportError) {
                        propertyEdit_.error = "材质文件名包含无效字符";
                    }
                    return false;
                }
            }
            if (!trimmed.empty() &&
                ResolveSceneMaterialPath(projectRoot_, trimmed).empty()) {
                if (reportError) {
                    propertyEdit_.error = "材质文件路径无效";
                }
                return false;
            }
            propertyEdit_.error.clear();
            renderer.materialFile = trimmed;
        } else {
            if (reportError) {
                propertyEdit_.error = "不支持的属性";
            }
            return false;
        }
        const bool changed = propertyEdit_.restoreMeshRenderer &&
                             !SameMeshRendererValues(renderer,
                                                     propertyEdit_.originalMeshRenderer);
        const bool shouldDirty = propertyEdit_.dirtyBefore || changed;
        if (state.dirty != shouldDirty) {
            state.dirty = shouldDirty;
            RefreshSceneTitle(panel);
        }
        return true;
    }
    if (IsLightField(propertyEdit_.field)) {
        if (!object->light.has_value()) {
            return false;
        }
        SceneLight& light = *object->light;
        if (propertyEdit_.field == ScenePropertyField::LightColor) {
            Vec3 color;
            if (!ParseLightHexColor(text, color)) {
                if (reportError) {
                    propertyEdit_.error = "请输入 #RRGGBB 颜色";
                }
                return false;
            }
            propertyEdit_.error.clear();
            light.color = color;
        } else {
            float value = 0.0f;
            if (!ParseSceneNumber(text, value)) {
                if (reportError) {
                    propertyEdit_.error = "请输入有效数字";
                }
                return false;
            }
            std::string validationError;
            if (!SetSceneLightFieldValue(light, propertyEdit_.field, value, validationError)) {
                if (reportError) {
                    propertyEdit_.error = validationError.empty() ? "数值超出允许范围"
                                                                  : validationError;
                }
                return false;
            }
            propertyEdit_.error.clear();
        }
        const bool changed =
            propertyEdit_.restoreLight && !SameLightValues(light, propertyEdit_.originalLight);
        const bool shouldDirty = propertyEdit_.dirtyBefore || changed;
        if (state.dirty != shouldDirty) {
            state.dirty = shouldDirty;
            RefreshSceneTitle(panel);
        }
        return true;
    }
    if (IsCameraField(propertyEdit_.field)) {
        if (!object->camera.has_value()) {
            return false;
        }
        SceneCamera& camera = *object->camera;
        if (propertyEdit_.field == ScenePropertyField::CameraBackgroundColor) {
            Vec3 color;
            if (!ParseLightHexColor(text, color)) {
                if (reportError) {
                    propertyEdit_.error = "请输入 #RRGGBB 颜色";
                }
                return false;
            }
            propertyEdit_.error.clear();
            camera.backgroundColor = color;
        } else {
            float value = 0.0f;
            if (!ParseSceneNumber(text, value)) {
                if (reportError) {
                    propertyEdit_.error = "请输入有效数字";
                }
                return false;
            }
            std::string validationError;
            if (!SetSceneCameraFieldValue(camera, propertyEdit_.field, value, validationError)) {
                if (reportError) {
                    propertyEdit_.error = validationError.empty() ? "数值超出允许范围"
                                                                  : validationError;
                }
                return false;
            }
            propertyEdit_.error.clear();
        }
        const bool changed =
            propertyEdit_.restoreCamera && !SameCameraValues(camera, propertyEdit_.originalCamera);
        const bool shouldDirty = propertyEdit_.dirtyBefore || changed;
        if (state.dirty != shouldDirty) {
            state.dirty = shouldDirty;
            RefreshSceneTitle(panel);
        }
        return true;
    }
    float value = 0.0f;
    if (!ParseSceneNumber(text, value)) {
        if (reportError) {
            propertyEdit_.error = "请输入有效数字";
        }
        return false;
    }
    propertyEdit_.error.clear();
    const float previous = SceneFieldValue(*object, propertyEdit_.field);
    if (value != previous) {
        SetSceneFieldValue(*object, propertyEdit_.field, value);
    }
    const bool shouldDirty =
        propertyEdit_.dirtyBefore || value != propertyEdit_.originalValue;
    if (state.dirty != shouldDirty) {
        state.dirty = shouldDirty;
        RefreshSceneTitle(panel);
    }
    return true;
}
