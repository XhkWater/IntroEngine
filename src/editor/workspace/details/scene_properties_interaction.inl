// Property click/key handling, dropdown/component pickers, and add/remove actions.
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
    const SceneObject* activeObject = state.doc.FindObject(state.activeObject);
    if (!activeObject) {
        return;
    }
    const bool allowsBones = !activeObject->ui.has_value();
    if (state.propertyLayout.visibilityButton.w > 1.0f &&
        state.propertyLayout.visibilityButton.contains(input.mouseX, input.mouseY)) {
        (void)ToggleActiveObjectVisibility(panel);
        return;
    }
    if (allowsBones && state.componentsExpanded &&
        state.propertyLayout.boneHeader.w > 1.0f &&
        state.propertyLayout.boneHeader.contains(input.mouseX, input.mouseY)) {
        state.bonesExpanded = !state.bonesExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (allowsBones && state.componentsExpanded && state.bonesExpanded) {
        if (state.propertyLayout.boneAddButton.w > 1.0f &&
            state.propertyLayout.boneAddButton.contains(input.mouseX, input.mouseY)) {
            if (SceneObject* object = state.doc.FindObject(state.activeObject);
                object && !object->ui.has_value()) {
                CancelScenePropertyEdit();
                SceneBone bone;
                bone.name = "骨骼 " + std::to_string(object->bones.size() + 1);
                bone.parent = state.selectedBone;
                if (state.selectedBone >= 0 &&
                    static_cast<size_t>(state.selectedBone) < object->bones.size()) {
                    bone.head = object->bones[static_cast<size_t>(state.selectedBone)].tail;
                    bone.tail = {bone.head.x, bone.head.y, bone.head.z + 1.0f};
                }
                object->bones.push_back(std::move(bone));
                state.selectedBone = static_cast<int>(object->bones.size()) - 1;
                state.collapsedBones.erase(-1);
                if (state.selectedBone >= 0) {
                    state.collapsedBones.erase(state.selectedBone);
                }
                MarkSceneDirty(panel);
                CommitSceneHistory(panel, "添加骨骼");
                ClampScenePropertiesScroll(panel);
            }
            return;
        }
        if (state.propertyLayout.boneRemoveButton.w > 1.0f &&
            state.propertyLayout.boneRemoveButton.contains(input.mouseX, input.mouseY)) {
            if (SceneObject* object = state.doc.FindObject(state.activeObject);
                object && !object->ui.has_value()) {
                const int index = state.selectedBone;
                if (index >= 0 && static_cast<size_t>(index) < object->bones.size()) {
                    CancelScenePropertyEdit();
                    object->bones.erase(object->bones.begin() + index);
                    for (SceneBone& bone : object->bones) {
                        if (bone.parent == index) {
                            bone.parent = -1;
                        } else if (bone.parent > index) {
                            --bone.parent;
                        }
                    }
                    state.selectedBone =
                        object->bones.empty()
                            ? -1
                            : std::min(index, static_cast<int>(object->bones.size()) - 1);
                    state.collapsedBones.clear();
                    MarkSceneDirty(panel);
                    CommitSceneHistory(panel, "删除骨骼");
                    ClampScenePropertiesScroll(panel);
                }
            }
            return;
        }
        for (size_t b = 0; b < state.propertyLayout.boneRows.size(); ++b) {
            if (state.propertyLayout.boneRows[b].h > 1.0f &&
                state.propertyLayout.boneRows[b].contains(input.mouseX, input.mouseY)) {
                const int boneIndex = b < state.propertyLayout.boneRowBones.size()
                                          ? state.propertyLayout.boneRowBones[b]
                                          : -1;
                const Rect& row = state.propertyLayout.boneRows[b];
                const Rect chevron = BoneRowChevronRect(panel, b);
                if (boneIndex == -1) {
                    // Clicking the disclosure triangle next to 根 folds or
                    // unfolds every root bone's branch.
                    if (state.collapsedBones.count(-1) == 0) {
                        state.collapsedBones.clear();
                        state.collapsedBones.insert(-1);
                    } else {
                        state.collapsedBones.clear();
                    }
                    ClampScenePropertiesScroll(panel);
                    return;
                }
                const SceneObject* activeObject = state.doc.FindObject(state.activeObject);
                bool hasChildren = false;
                if (activeObject) {
                    for (const SceneBone& candidate : activeObject->bones) {
                        if (candidate.parent == boneIndex) {
                            hasChildren = true;
                            break;
                        }
                    }
                }
                if (hasChildren && chevron.contains(input.mouseX, input.mouseY)) {
                    if (state.collapsedBones.count(boneIndex) == 0) {
                        state.collapsedBones.insert(boneIndex);
                    } else {
                        state.collapsedBones.erase(boneIndex);
                    }
                    ClampScenePropertiesScroll(panel);
                    return;
                }
                state.selectedBone = boneIndex;
                // Keep the press pending so a drag past the panel's threshold
                // can turn this tree row into a reparent operation. A release
                // without movement is still just a bone selection.
                press_.kind = PressKind::BoneRow;
                press_.panelId = panel.id;
                press_.boneIndex = boneIndex;
                rowDragStartX_ = input.mouseX;
                rowDragStartY_ = input.mouseY;
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                return;
            }
        }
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
    if (state.componentsExpanded && state.propertyLayout.colliderEditShapeButton.w > 1.0f &&
        state.propertyLayout.colliderEditShapeButton.contains(input.mouseX, input.mouseY)) {
        CancelScenePropertyEdit();
        state.colliderEditMode = !state.colliderEditMode;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        LayoutSceneProperties(panel);
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded) {
        for (size_t i = 0; i < state.propertyLayout.colliderRemoveButtons.size(); ++i) {
            const Rect removeButton = state.propertyLayout.colliderRemoveButtons[i];
            if (removeButton.w > 1.0f && removeButton.h > 1.0f &&
                removeButton.contains(input.mouseX, input.mouseY)) {
                std::string error;
                if (state.doc.RemoveCollider(state.activeObject, static_cast<int>(i),
                                             error)) {
                    const SceneObject* object = state.doc.FindObject(state.activeObject);
                    state.activeCollider =
                        std::min(state.activeCollider,
                                 std::max(0, (object ? object->ColliderCount() : 1) - 1));
                    MarkSceneDirty(panel);
                    LayoutSceneProperties(panel);
                    ClampScenePropertiesScroll(panel);
                    CommitSceneHistory(panel, "移除 Collider 组件");
                }
                return;
            }
        }
    }
    if (state.componentsExpanded && state.propertyLayout.rigidbodyRemoveButton.w > 1.0f &&
        state.propertyLayout.rigidbodyRemoveButton.contains(input.mouseX, input.mouseY)) {
        (void)RemoveSceneComponentFromActiveObject(panel, SceneComponentType::Rigidbody);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.meshRemoveButton.w > 1.0f &&
        state.propertyLayout.meshRemoveButton.contains(input.mouseX, input.mouseY)) {
        (void)RemoveSceneComponentFromActiveObject(panel, SceneComponentType::Mesh);
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.ui.removeButton.w > 1.0f &&
        state.propertyLayout.ui.removeButton.contains(input.mouseX, input.mouseY)) {
        if (const SceneObject* uiObject = state.doc.FindObject(state.activeObject);
            uiObject && uiObject->ui.has_value()) {
            (void)RemoveSceneComponentFromActiveObject(
                panel, SceneUiComponentType(uiObject->ui->type));
        }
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
    if (state.componentsExpanded) {
        for (size_t i = 0; i < state.propertyLayout.colliderHeaders.size(); ++i) {
            const Rect header = state.propertyLayout.colliderHeaders[i];
            if (header.w > 0.0f && header.contains(input.mouseX, input.mouseY)) {
                CancelScenePropertyEdit();
                if (state.activeCollider == static_cast<int>(i)) {
                    state.colliderExpanded = !state.colliderExpanded;
                } else {
                    state.activeCollider = static_cast<int>(i);
                    state.colliderExpanded = true;
                }
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                LayoutSceneProperties(panel);
                ClampScenePropertiesScroll(panel);
                return;
            }
        }
    }
    if (state.componentsExpanded && state.propertyLayout.rigidbodyHeader.w > 0.0f &&
        state.propertyLayout.rigidbodyHeader.contains(input.mouseX, input.mouseY)) {
        state.rigidbodyExpanded = !state.rigidbodyExpanded;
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
    for (const SceneUiFieldLayout& fieldLayout : state.propertyLayout.ui.fields) {
        const SceneUiField field = static_cast<SceneUiField>(fieldLayout.field);
        if (fieldLayout.pickerButton.w > 1.0f && fieldLayout.pickerButton.h > 1.0f &&
            fieldLayout.pickerButton.contains(input.mouseX, input.mouseY)) {
            if (onBrowseSceneUiFile) {
                SceneObject* object = state.doc.FindObject(state.activeObject);
                if (object != nullptr && object->ui.has_value()) {
                    std::filesystem::path initial = projectRoot_ /
                        (field == SceneUiField::ImageFile ? L"Assets" : L"Assets");
                    const std::string& stored = field == SceneUiField::ImageFile
                                                    ? object->ui->imageFile
                                                    : object->ui->fontFile;
                    if (!stored.empty()) {
                        std::filesystem::path resolved =
                            std::filesystem::path(platform::Utf8ToWide(stored));
                        if (resolved.is_relative()) resolved = projectRoot_ / resolved;
                        std::error_code ec;
                        if (std::filesystem::is_regular_file(resolved, ec)) {
                            initial = resolved;
                        } else if (std::filesystem::is_directory(resolved.parent_path(), ec)) {
                            initial = resolved.parent_path();
                        }
                    }
                    onBrowseSceneUiFile(panel.id, object->id,
                                        field == SceneUiField::FontFile, initial);
                }
            }
            return;
        }
        if (fieldLayout.rect.w <= 1.0f || fieldLayout.rect.h <= 1.0f ||
            !fieldLayout.rect.contains(input.mouseX, input.mouseY)) {
            continue;
        }
        SceneObject* object = state.doc.FindObject(state.activeObject);
        if (object == nullptr || !object->ui.has_value()) return;
        const SceneUiEditKind editKind = SceneUiFieldEditKind(field);
        if (editKind == SceneUiEditKind::Toggle) {
            CancelScenePropertyEdit();
            const bool enabled = ToggleSceneUiField(*object->ui, field);
            MarkSceneDirty(panel);
            LayoutSceneProperties(panel);
            ClampScenePropertiesScroll(panel);
            CommitSceneHistory(panel, field == SceneUiField::Visible
                                          ? (enabled ? "显示 UI 控件" : "隐藏 UI 控件")
                                          : "修改 UI 属性");
        } else if (editKind == SceneUiEditKind::Choice) {
            CancelScenePropertyEdit();
            OpenUiDropdown(panel, static_cast<int>(field));
        } else {
            StartSceneUiFieldEdit(panel, fieldLayout.field);
        }
        return;
    }
    for (int index = 0; index < static_cast<int>(ScenePropertyField::Count); ++index) {
        const Rect fieldRect = state.propertyLayout.fields[index];
        if (fieldRect.w > 1.0f && fieldRect.h > 1.0f &&
            fieldRect.contains(input.mouseX, input.mouseY)) {
            const ScenePropertyField field = static_cast<ScenePropertyField>(index);
            if (field == ScenePropertyField::BoneConstraintEnabled) {
                (void)ToggleBoneChildOfConstraint(panel);
            } else if (field == ScenePropertyField::BoneConstraintSetInverse) {
                (void)ApplyBoneChildOfInverse(panel, false);
            } else if (field == ScenePropertyField::BoneConstraintClearInverse) {
                (void)ApplyBoneChildOfInverse(panel, true);
            } else if (IsSceneEnumField(field)) {
                // A real dropdown: clicking opens the list of choices anchored
                // below the field. The value only changes when an option is
                // picked.
                OpenPropertyDropdown(panel, field);
            } else if (IsSceneBoolField(field)) {
                CancelScenePropertyEdit();
                SceneObject* object = state.doc.FindObject(state.activeObject);
                if (object == nullptr) {
                    return;
                }
                bool toggled = false;
                SceneCollider* activeCollider =
                    object->ColliderAt(state.activeCollider);
                if (field == ScenePropertyField::ColliderIsTrigger &&
                    activeCollider != nullptr) {
                    activeCollider->isTrigger = !activeCollider->isTrigger;
                    toggled = true;
                } else if (field == ScenePropertyField::RigidbodyUseGravity &&
                           object->rigidbody.has_value()) {
                    object->rigidbody->useGravity = !object->rigidbody->useGravity;
                    toggled = true;
                } else if (field == ScenePropertyField::RigidbodyInterpolate &&
                           object->rigidbody.has_value()) {
                    object->rigidbody->interpolate = !object->rigidbody->interpolate;
                    toggled = true;
                }
                if (toggled) {
                    MarkSceneDirty(panel);
                    LayoutSceneProperties(panel);
                    ClampScenePropertiesScroll(panel);
                    CommitSceneHistory(panel, ScenePropertyHistoryLabel(field));
                }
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
    if (!object || !object->linkedSceneFile.empty()) {
        return;
    }
    const int index = static_cast<int>(field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return;
    }
    if (field == ScenePropertyField::BoneConstraintTargetObject ||
        field == ScenePropertyField::BoneConstraintTargetBone) {
        if (state.selectedBone < 0 ||
            static_cast<size_t>(state.selectedBone) >= object->bones.size()) {
            return;
        }
        const SceneBone& bone = object->bones[static_cast<size_t>(state.selectedBone)];
        propertyPopup_ = PropertyPopupState{};
        propertyPopup_.kind = PropertyPopupKind::Dropdown;
        propertyPopup_.panelId = panel.id;
        propertyPopup_.objectId = state.activeObject;
        propertyPopup_.field = field;
        propertyPopup_.anchor = state.propertyLayout.fields[index];
        propertyPopup_.itemCount = 0;
        propertyPopup_.selectedIndex = 0;
        auto addOption = [&](const std::string& label, int choice, bool selected) {
            if (propertyPopup_.itemCount >= kMaxPropertyPopupItems) {
                return;
            }
            const int slot = propertyPopup_.itemCount++;
            propertyPopup_.labels[slot] = label;
            propertyPopup_.enabled[slot] = true;
            propertyPopup_.hints[slot] = selected ? "当前" : "";
            propertyPopup_.boneChoices.push_back(choice);
            if (selected) {
                propertyPopup_.selectedIndex = slot;
            }
        };
        if (field == ScenePropertyField::BoneConstraintTargetObject) {
            addOption("无", -1, bone.childOf.targetObjectId < 0 ||
                                       !state.doc.IsObject(bone.childOf.targetObjectId));
            // Put the current target in the first list slot so it is always
            // visible even when the scene has more than eight objects.
            if (state.doc.IsObject(bone.childOf.targetObjectId)) {
                if (const SceneObject* target =
                        state.doc.FindObject(bone.childOf.targetObjectId)) {
                    addOption(target->name, target->id, true);
                }
            }
            for (const SceneObject& candidate : state.doc.Objects()) {
                if (candidate.id != bone.childOf.targetObjectId) {
                    addOption(candidate.name, candidate.id, false);
                }
            }
        } else {
            const SceneObject* target = state.doc.FindObject(bone.childOf.targetObjectId);
            const bool hasBone =
                target && bone.childOf.targetBone >= 0 &&
                static_cast<size_t>(bone.childOf.targetBone) < target->bones.size();
            addOption("整个物体", -1, !hasBone);
            if (hasBone) {
                addOption(target->bones[static_cast<size_t>(bone.childOf.targetBone)].name,
                          bone.childOf.targetBone, true);
            }
            if (target) {
                for (size_t b = 0; b < target->bones.size(); ++b) {
                    if (hasBone && static_cast<int>(b) == bone.childOf.targetBone) {
                        continue;
                    }
                    addOption(target->bones[b].name, static_cast<int>(b), false);
                }
            }
        }
        LayoutPropertyPopup();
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
    } else if (IsColliderEnumField(field)) {
        if (!object->collider.has_value()) {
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
        current = SceneEnumCurrentIndex(*object, field, state.activeCollider);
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
    if (!object || !object->linkedSceneFile.empty()) {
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
    propertyPopup_.searchFocused = true;
    const SceneComponentType* types = kComponentPickerTypes;
    propertyPopup_.itemCount = kComponentPickerCount;
    const bool hasUi = object->ui.has_value();
    for (int i = 0; i < kComponentPickerCount; ++i) {
        const bool owned = state.doc.HasComponent(state.activeObject, types[i]);
        propertyPopup_.labels[i] = SceneComponentDisplayName(types[i]);
        if (types[i] == SceneComponentType::MeshRenderer ||
            types[i] == SceneComponentType::Collider) {
            // Mesh Renderer / Collider are repeatable: every click appends.
            propertyPopup_.enabled[i] = true;
            propertyPopup_.hints[i] = owned ? "可添加多个" : "";
        } else {
            const bool uiType = SceneComponentIsUi(types[i]);
            propertyPopup_.enabled[i] = types[i] != SceneComponentType::Transform && !owned &&
                                        !(uiType && hasUi);
            propertyPopup_.hints[i] = types[i] == SceneComponentType::Transform
                                          ? "已有（唯一）"
                                          : (uiType && hasUi ? "已有 UI 组件" : (owned ? "已有" : ""));
        }
    }
    propertyPopup_.selectedIndex = -1;
    LayoutPropertyPopup();
}

void EditorWorkspace::OpenUiDropdown(Panel& panel, int uiField) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || uiField != static_cast<int>(SceneUiField::HudAnchor)) {
        return;
    }
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->ui.has_value() || !object->linkedSceneFile.empty() ||
        !object->ui->hud) {
        return;
    }
    Rect anchor{};
    for (const SceneUiFieldLayout& field : state.propertyLayout.ui.fields) {
        if (field.field == uiField) {
            anchor = field.rect;
            break;
        }
    }
    if (anchor.w <= 1.0f || anchor.h <= 1.0f) {
        return;
    }
    propertyPopup_ = PropertyPopupState{};
    propertyPopup_.kind = PropertyPopupKind::Dropdown;
    propertyPopup_.panelId = panel.id;
    propertyPopup_.objectId = state.activeObject;
    propertyPopup_.field = ScenePropertyField::None;
    propertyPopup_.uiField = uiField;
    propertyPopup_.anchor = anchor;
    propertyPopup_.itemCount = static_cast<int>(SceneUiHudAnchor::Center) + 1;
    propertyPopup_.selectedIndex = std::clamp(object->ui->hudAnchor, 0,
                                               static_cast<int>(SceneUiHudAnchor::Center));
    for (int i = 0; i < propertyPopup_.itemCount; ++i) {
        propertyPopup_.labels[i] = SceneUiHudAnchorDisplayName(i);
        propertyPopup_.enabled[i] = true;
    }
    LayoutPropertyPopup();
}

void EditorWorkspace::CancelBoneDrag() {
    boneDragPanelId_ = -1;
    boneDragObjectId_ = -1;
    boneDragIndex_ = -1;
    boneDropTargetIndex_ = -2;
    boneDropValid_ = false;
}

void EditorWorkspace::UpdateBoneDropTarget() {
    boneDropTargetIndex_ = -2;
    boneDropValid_ = false;
    Panel* panel = FindPanel(boneDragPanelId_);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->scene.activeObject != boneDragObjectId_) {
        return;
    }
    SceneUiState& state = panel->scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || boneDragIndex_ < 0 ||
        static_cast<size_t>(boneDragIndex_) >= object->bones.size() ||
        !state.componentsExpanded || !state.bonesExpanded) {
        return;
    }
    const ScenePropertyLayout& layout = state.propertyLayout;
    int target = -2;
    for (size_t row = 0;
         row < layout.boneRows.size() && row < layout.boneRowBones.size(); ++row) {
        if (layout.boneRows[row].contains(mouseX_, mouseY_)) {
            target = layout.boneRowBones[row];
            break;
        }
    }
    if (target == -2) {
        return;
    }
    boneDropTargetIndex_ = target;
    // Dropping on 根 clears the parent. Dropping on a bone must be a real
    // change and must not make the dragged bone an ancestor of itself.
    boneDropValid_ = target == -1
                         ? object->bones[static_cast<size_t>(boneDragIndex_)].parent != -1
                         : SceneBoneCanSetParent(object->bones, boneDragIndex_, target);
}

bool EditorWorkspace::PerformBoneDrop(Panel& panel, int boneIndex, int parentBone) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !SceneBoneSetParent(object->bones, boneIndex, parentBone)) {
        return false;
    }
    // Reveal the new parent branch and keep the dragged bone as the active
    // bone so its hierarchy/constraint card stays in view after the drop.
    state.collapsedBones.clear();
    state.selectedBone = boneIndex;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, "设置骨骼父级");
    return true;
}

bool EditorWorkspace::ToggleBoneChildOfConstraint(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || state.selectedBone < 0 ||
        static_cast<size_t>(state.selectedBone) >= object->bones.size()) {
        return false;
    }
    SceneBoneChildOf& constraint =
        object->bones[static_cast<size_t>(state.selectedBone)].childOf;
    constraint.enabled = !constraint.enabled;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, constraint.enabled ? "启用 Child Of 约束"
                                                : "停用 Child Of 约束");
    return true;
}

bool EditorWorkspace::ApplyBoneChildOfInverse(Panel& panel, bool clear) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || state.selectedBone < 0 ||
        static_cast<size_t>(state.selectedBone) >= object->bones.size()) {
        return false;
    }
    SceneBoneChildOf& constraint =
        object->bones[static_cast<size_t>(state.selectedBone)].childOf;
    if (clear) {
        if (Mat4IsIdentity(constraint.inverse)) {
            return true;
        }
        constraint.inverse = IdentityMat4();
    } else {
        Mat4 inverse = IdentityMat4();
        if (!SceneBoneComputeChildOfInverse(state.doc, object->id, state.selectedBone,
                                            &inverse)) {
            return false;
        }
        constraint.inverse = inverse;
    }
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, clear ? "清除 Child Of 逆矩阵" : "设置 Child Of 逆矩阵");
    return true;
}

bool EditorWorkspace::SetScenePropertyEnum(Panel& panel, ScenePropertyField field,
                                           int optionIndex, int rendererIndex,
                                           const std::vector<int>* boneChoices) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || !IsSceneEnumField(field)) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->linkedSceneFile.empty()) {
        return false;
    }
    if (field == ScenePropertyField::BoneConstraintTargetObject ||
        field == ScenePropertyField::BoneConstraintTargetBone) {
        if (state.selectedBone < 0 ||
            static_cast<size_t>(state.selectedBone) >= object->bones.size() ||
            boneChoices == nullptr || optionIndex < 0 ||
            static_cast<size_t>(optionIndex) >= boneChoices->size()) {
            return false;
        }
        SceneBoneChildOf& constraint =
            object->bones[static_cast<size_t>(state.selectedBone)].childOf;
        const int choice = (*boneChoices)[static_cast<size_t>(optionIndex)];
        if (field == ScenePropertyField::BoneConstraintTargetObject) {
            if (choice >= 0 && !state.doc.IsObject(choice)) {
                return false;
            }
            if (constraint.targetObjectId == choice) {
                return true;
            }
            constraint.targetObjectId = choice;
            constraint.targetBone = -1;
        } else {
            const SceneObject* target = state.doc.FindObject(constraint.targetObjectId);
            if (choice >= 0 &&
                (!target || static_cast<size_t>(choice) >= target->bones.size())) {
                return false;
            }
            if (constraint.targetBone == choice) {
                return true;
            }
            constraint.targetBone = choice;
        }
        MarkSceneDirty(panel);
        LayoutSceneProperties(panel);
        ClampScenePropertiesScroll(panel);
        state.typeAheadPrefix.clear();
        CommitSceneHistory(panel, "修改 Child Of 约束");
        return true;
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
    if (IsColliderEnumField(field)) {
        SceneCollider* collider = object->ColliderAt(state.activeCollider);
        if (collider == nullptr) {
            return false;
        }
        const int current =
            SceneEnumCurrentIndex(*object, field, state.activeCollider);
        if (optionIndex == current) {
            return true;
        }
        if (field == ScenePropertyField::ColliderShape) {
            collider->shape = static_cast<SceneColliderShape>(optionIndex);
            if (collider->shape == SceneColliderShape::Auto) {
                // Auto follows the mesh exactly. Drop any stale cube offsets
                // so switching back to Cube starts from the mesh bounds.
                collider->boxPosition = {};
                collider->boxRotation = {};
                collider->boxScale = {1.0f, 1.0f, 1.0f};
            }
        } else {
            collider->capsuleDirection = static_cast<SceneCapsuleDirection>(optionIndex);
        }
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

bool EditorWorkspace::SetSceneUiEnum(Panel& panel, int uiField, int optionIndex) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded || uiField != static_cast<int>(SceneUiField::HudAnchor) ||
        optionIndex < 0 || optionIndex > static_cast<int>(SceneUiHudAnchor::Center)) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->ui.has_value() || !object->linkedSceneFile.empty() ||
        !object->ui->hud) {
        return false;
    }
    if (object->ui->hudAnchor == optionIndex) {
        return true;
    }
    object->ui->hudAnchor = optionIndex;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    state.typeAheadPrefix.clear();
    CommitSceneHistory(panel, "修改 HUD 锚点");
    return true;
}

bool EditorWorkspace::AddComponentToActiveObject(Panel& panel, SceneComponentType type) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    const SceneObject* activeBefore = state.doc.FindObject(state.activeObject);
    if (activeBefore == nullptr || !activeBefore->linkedSceneFile.empty()) {
        return false;
    }
    int oldParent = -1;
    if (const SceneObject* active = state.doc.FindObject(state.activeObject)) {
        oldParent = active->parentObjectId;
    }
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
    } else if (type == SceneComponentType::Collider) {
        state.colliderExpanded = true;
    } else if (type == SceneComponentType::Rigidbody) {
        state.rigidbodyExpanded = true;
    }
    const SceneObject* activeAfter = state.doc.FindObject(state.activeObject);
    if (type == SceneComponentType::Collider && activeAfter != nullptr) {
        state.activeCollider = std::max(0, activeAfter->ColliderCount() - 1);
    }
    if (activeAfter != nullptr && activeAfter->parentObjectId != oldParent) {
        state.expanded.insert(activeAfter->parentObjectId);
        state.rowsDirty = true;
        ExpandOutlinerAncestors(panel, state.activeObject);
        RebuildOutlinerRows(panel);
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
    } else if (SceneComponentIsUi(type)) {
        label = type == SceneComponentType::UIPanel ? "添加 UI 面板组件" : "添加 UI 组件";
    } else if (type == SceneComponentType::Collider) {
        label = "添加 Collider 组件";
    } else if (type == SceneComponentType::Rigidbody) {
        label = "添加 Rigidbody 组件";
    }
    CommitSceneHistory(panel, label);
    return true;
}

bool EditorWorkspace::ToggleActiveObjectVisibility(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty() ||
        !panel.scene.loaded) {
        return false;
    }
    SceneObject* object = panel.scene.doc.FindObject(panel.scene.activeObject);
    if (object == nullptr || !object->linkedSceneFile.empty()) return false;
    CancelScenePropertyEdit();
    object->visible = !object->visible;
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, object->visible ? "显示物体" : "隐藏物体");
    return true;
}

bool EditorWorkspace::SetSceneUiFile(int panelId, int objectId, int fieldIndex,
                                     const std::filesystem::path& path, std::string* error) {
    const auto fail = [&](const std::string& message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (error != nullptr) error->clear();
    Panel* panel = FindPanel(panelId);
    if (panel == nullptr || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return fail("场景编辑器不可用");
    }
    SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (object == nullptr || !object->ui.has_value()) return fail("UI 组件已不存在");
    if (panel->scene.activeObject != objectId) return fail("当前物体已更改");
    if (fieldIndex != static_cast<int>(SceneUiField::ImageFile) &&
        fieldIndex != static_cast<int>(SceneUiField::FontFile)) {
        return fail("该属性不是文件");
    }
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
        return fail("文件不存在");
    }
    const std::filesystem::path absolute = std::filesystem::absolute(path, ec).lexically_normal();
    if (ec) return fail("无法解析文件路径");
    std::string stored = platform::PathToUtf8(absolute);
    if (!projectRoot_.empty()) {
        const std::filesystem::path relative = absolute.lexically_relative(projectRoot_);
        const std::wstring relativeText = relative.native();
        if (!relative.empty() && relativeText.rfind(L"..", 0) != 0) {
            stored = platform::PathToUtf8(relative);
        }
    }
    if (HasScenePropertyEdit() && propertyEdit_.panelId == panelId &&
        propertyEdit_.objectId == objectId) {
        CancelScenePropertyEdit();
    }
    if (fieldIndex == static_cast<int>(SceneUiField::ImageFile)) {
        object->ui->imageFile = stored;
    } else {
        object->ui->fontFile = stored;
    }
    MarkSceneDirty(*panel);
    LayoutSceneProperties(*panel);
    ClampScenePropertiesScroll(*panel);
    CommitSceneHistory(*panel, "选择 UI 文件");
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
    } else if (SceneComponentIsUi(type)) {
        label = "移除 UI 组件";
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
