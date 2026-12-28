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
    if (!state.doc.FindObject(state.activeObject)) {
        return;
    }
    if (state.componentsExpanded && state.propertyLayout.boneHeader.w > 1.0f &&
        state.propertyLayout.boneHeader.contains(input.mouseX, input.mouseY)) {
        state.bonesExpanded = !state.bonesExpanded;
        state.lastClickId = -1;
        state.lastClickTime = -10000.0;
        ClampScenePropertiesScroll(panel);
        return;
    }
    if (state.componentsExpanded && state.bonesExpanded) {
        if (state.propertyLayout.boneAddButton.w > 1.0f &&
            state.propertyLayout.boneAddButton.contains(input.mouseX, input.mouseY)) {
            if (SceneObject* object = state.doc.FindObject(state.activeObject)) {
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
            if (SceneObject* object = state.doc.FindObject(state.activeObject)) {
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
                const int depth = b < state.propertyLayout.boneRowDepth.size()
                                      ? state.propertyLayout.boneRowDepth[b]
                                      : 0;
                const Rect& row = state.propertyLayout.boneRows[b];
                const Rect chevron{row.x + S(8.0f) + static_cast<float>(depth) * S(13.0f),
                                   row.center().y - S(9.0f), S(18.0f), S(18.0f)};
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
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                return;
            }
        }
        if (state.propertyLayout.boneParentButton.w > 1.0f &&
            state.propertyLayout.boneParentButton.contains(input.mouseX, input.mouseY)) {
            OpenBoneParentPicker(panel, state.propertyLayout.boneParentButton);
            return;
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

namespace {
std::vector<int> BoneParentPickerChoices(const std::vector<SceneBone>& bones, int boneIndex) {
    std::vector<int> choices;
    if (boneIndex < 0 || static_cast<size_t>(boneIndex) >= bones.size()) {
        return choices;
    }
    const int currentParent = bones[static_cast<size_t>(boneIndex)].parent;
    for (size_t candidate = 0; candidate < bones.size(); ++candidate) {
        const int index = static_cast<int>(candidate);
        if (index == boneIndex) {
            continue;
        }
        if (index == currentParent ||
            SceneBoneCanSetParent(bones, boneIndex, index)) {
            choices.push_back(index);
        }
    }
    return choices;
}
} // namespace

void EditorWorkspace::OpenBoneParentPicker(Panel& panel, Rect anchor) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    SceneUiState& state = panel.scene;
    const SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || state.selectedBone < 0 ||
        static_cast<size_t>(state.selectedBone) >= object->bones.size()) {
        return;
    }
    const std::vector<int> choices =
        BoneParentPickerChoices(object->bones, state.selectedBone);
    // The popup has a fixed slot count. Keep 根 plus as many valid parents as
    // fit; skeletons beyond this size can still be edited through the scene
    // file or by first simplifying other branches.
    const int room = std::min<int>(static_cast<int>(choices.size()),
                                   kMaxPropertyPopupItems - 1);
    propertyPopup_ = PropertyPopupState{};
    propertyPopup_.kind = PropertyPopupKind::BoneParentPicker;
    propertyPopup_.panelId = panel.id;
    propertyPopup_.objectId = state.activeObject;
    propertyPopup_.anchor = anchor;
    propertyPopup_.labels[0] = "设为根骨骼";
    propertyPopup_.enabled[0] = true;
    propertyPopup_.selectedIndex = object->bones[static_cast<size_t>(state.selectedBone)].parent < 0
                                       ? 0
                                       : -1;
    propertyPopup_.itemCount = 1;
    for (int i = 0; i < room; ++i) {
        const int boneIndex = choices[static_cast<size_t>(i)];
        propertyPopup_.boneChoices.push_back(boneIndex);
        propertyPopup_.labels[1 + i] = object->bones[static_cast<size_t>(boneIndex)].name;
        propertyPopup_.hints[1 + i] =
            boneIndex == object->bones[static_cast<size_t>(state.selectedBone)].parent
                ? "当前"
                : "";
        propertyPopup_.enabled[1 + i] = true;
        if (boneIndex == object->bones[static_cast<size_t>(state.selectedBone)].parent) {
            propertyPopup_.selectedIndex = 1 + i;
        }
        ++propertyPopup_.itemCount;
    }
    LayoutPropertyPopup();
}

bool EditorWorkspace::ApplyBoneParentChoice(Panel& panel, int optionIndex) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || state.selectedBone < 0 ||
        static_cast<size_t>(state.selectedBone) >= object->bones.size() ||
        optionIndex < 0) {
        return false;
    }
    int newParent = -1;
    if (optionIndex > 0) {
        const std::vector<int> choices =
            BoneParentPickerChoices(object->bones, state.selectedBone);
        if (static_cast<size_t>(optionIndex - 1) >= choices.size()) {
            return false;
        }
        newParent = choices[static_cast<size_t>(optionIndex - 1)];
    }
    if (!SceneBoneSetParent(object->bones, state.selectedBone, newParent)) {
        return optionIndex == 0 &&
               object->bones[static_cast<size_t>(state.selectedBone)].parent < 0;
    }
    state.collapsedBones.clear();
    MarkSceneDirty(panel);
    LayoutSceneProperties(panel);
    ClampScenePropertiesScroll(panel);
    CommitSceneHistory(panel, "修改骨骼父级");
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
    if (!object) {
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
