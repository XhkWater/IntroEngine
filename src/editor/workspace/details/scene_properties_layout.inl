// Property-panel layout, scroll clamping, field rectangles, and edit startup.
void EditorWorkspace::LayoutSceneProperties(Panel& panel) {
    SceneUiState& state = panel.scene;
    ScenePropertyLayout layout;
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f) {
        state.propertyLayout = layout;
        return;
    }
    const float padX = S(12.0f);
    const float contentW = std::max(0.0f, prop.w - padX * 2.0f);
    const float innerLeft = prop.x + padX + S(8.0f);
    const float innerRight = prop.x + padX + contentW - S(8.0f);
    const float innerW = std::max(0.0f, innerRight - innerLeft);
    const float labelCol = std::min(S(62.0f), innerW * 0.30f);
    const float fieldsX = innerLeft + labelCol;
    const float baseTop = prop.y + S(8.0f) - state.propertiesScroll;
    float y = baseTop + S(24.0f) + S(6.0f);
    const SceneObject* active =
        state.loaded ? state.doc.FindObject(state.activeObject) : nullptr;
    if (active) {
        if (state.meshRendererExpanded.size() != active->meshRenderers.size()) {
            state.meshRendererExpanded.resize(active->meshRenderers.size(), true);
        }
        const float visibilitySize = S(28.0f);
        layout.visibilityButton = {innerRight - visibilitySize, y, visibilitySize, visibilitySize};
        layout.nameField = {fieldsX, y,
                            std::max(0.0f, innerRight - fieldsX - visibilitySize - S(6.0f)),
                            S(28.0f)};
        layout.fields[static_cast<int>(ScenePropertyField::Name)] = layout.nameField;
        y = layout.nameField.bottom() + S(10.0f);
        layout.componentsHeader = {prop.x + padX, y, contentW, S(24.0f)};
        y = layout.componentsHeader.bottom() + S(4.0f);
        if (state.componentsExpanded) {
            const float headerH = S(36.0f);
            const float rowH = S(24.0f);
            const float step = S(29.0f);
            const float removeSize = S(22.0f);
            const auto placeHeader = [&](Rect& header, Rect& removeButton) {
                header = {innerLeft, y + S(6.0f), innerW, S(24.0f)};
                removeButton = {header.right() - removeSize - S(2.0f),
                                header.center().y - removeSize * 0.5f, removeSize, removeSize};
            };

            // ---- Transform (always owned, never removable) ----------------
            layout.transformHeader = {innerLeft, y + S(6.0f), innerW, S(24.0f)};
            float bottom = y + headerH;
            if (state.transformExpanded) {
                float rowY = layout.transformHeader.bottom() + S(4.0f);
                const float gap = S(4.0f);
                const float fieldW = std::max(S(24.0f), (innerRight - fieldsX - gap * 2.0f) / 3.0f);
                for (int row = 0; row < 3; ++row) {
                    for (int column = 0; column < 3; ++column) {
                        const int index = 1 + row * 3 + column;
                        layout.fields[index] = {fieldsX + static_cast<float>(column) * (fieldW + gap),
                                                rowY, fieldW, rowH};
                    }
                    rowY += step;
                }
                bottom = rowY - step + rowH + S(8.0f);
            } else {
                bottom = layout.transformHeader.bottom() + S(8.0f);
            }
            layout.transformCard = {prop.x + padX, y, contentW, std::max(headerH, bottom - y)};
            y = bottom;

            // ---- Mesh (read-only topology statistics) ---------------------
            if (active->mesh.has_value()) {
                y += S(8.0f);
                placeHeader(layout.meshHeader, layout.meshRemoveButton);
                float meshBottom = y + headerH;
                if (state.meshExpanded) {
                    const float infoStep = S(27.0f);
                    const float rowY = layout.meshHeader.bottom() + S(5.0f);
                    const float infoHeight = infoStep * 3.0f + rowH + S(4.0f);
                    layout.meshInfo = {innerLeft, rowY, innerW, infoHeight};
                    meshBottom = rowY + infoHeight + S(6.0f);
                } else {
                    meshBottom = layout.meshHeader.bottom() + S(8.0f);
                }
                layout.meshCard = {prop.x + padX, y, contentW,
                                   std::max(headerH, meshBottom - y)};
                y = meshBottom;
            }

            // ---- Mesh Renderers (one card per renderer, in order) ---------
            for (size_t rendererIndex = 0; rendererIndex < active->meshRenderers.size();
                 ++rendererIndex) {
                y += S(8.0f);
                SceneMeshRendererLayout rendererLayout;
                placeHeader(rendererLayout.header, rendererLayout.removeButton);
                float rendererBottom = y + headerH;
                if (state.meshRendererExpanded[rendererIndex]) {
                    float rowY = rendererLayout.header.bottom() + S(4.0f);
                    const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                    const float buttonW = std::min(S(54.0f), fieldW);
                    const float buttonGap = S(6.0f);
                    for (const SceneMeshRendererRow& row : BuildSceneMeshRendererRows()) {
                        if (row.field == ScenePropertyField::MeshRendererMaterialFile) {
                            const Rect button{fieldsX + fieldW - buttonW, rowY, buttonW, rowH};
                            rendererLayout.materialFileButton = button;
                            rendererLayout.fields[static_cast<int>(row.field)] = {
                                fieldsX, rowY,
                                std::max(0.0f, fieldW - buttonW - buttonGap), rowH};
                        } else {
                            rendererLayout.fields[static_cast<int>(row.field)] = {
                                fieldsX, rowY, fieldW, rowH};
                        }
                        rowY += step;
                    }
                    // Status line: resolved material / evaluation feedback.
                    rendererLayout.statusText = {fieldsX, rowY - S(2.0f), fieldW, S(20.0f)};
                    rendererBottom = rendererLayout.statusText.bottom() + S(6.0f);
                } else {
                    rendererBottom = rendererLayout.header.bottom() + S(8.0f);
                }
                rendererLayout.card = {prop.x + padX, y, contentW,
                                       std::max(headerH, rendererBottom - y)};
                layout.meshRenderers.push_back(rendererLayout);
                y = rendererBottom;
            }

            // ---- Light (Unity-style Light component) ----------------------
            if (active->light.has_value()) {
                y += S(8.0f);
                placeHeader(layout.lightHeader, layout.lightRemoveButton);
                float lightBottom = y + headerH;
                if (state.lightExpanded) {
                    float rowY = layout.lightHeader.bottom() + S(4.0f);
                    const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                    for (const SceneLightRow& row : BuildSceneLightRows(*active)) {
                        layout.fields[static_cast<int>(row.field)] = {fieldsX, rowY, fieldW, rowH};
                        rowY += step;
                    }
                    lightBottom = rowY - step + rowH + S(8.0f);
                } else {
                    lightBottom = layout.lightHeader.bottom() + S(8.0f);
                }
                layout.lightCard = {prop.x + padX, y, contentW,
                                    std::max(headerH, lightBottom - y)};
                y = lightBottom;
            }
            // ---- Camera (Unity-style Camera component) ----------------------
            if (active->camera.has_value()) {
                y += S(8.0f);
                placeHeader(layout.cameraHeader, layout.cameraRemoveButton);
                float cameraBottom = y + headerH;
                if (state.cameraExpanded) {
                    float rowY = layout.cameraHeader.bottom() + S(4.0f);
                    const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                    for (const SceneCameraRow& row : BuildSceneCameraRows(*active)) {
                        layout.fields[static_cast<int>(row.field)] = {fieldsX, rowY, fieldW, rowH};
                        rowY += step;
                    }
                    cameraBottom = rowY - step + rowH + S(8.0f);
                } else {
                    cameraBottom = layout.cameraHeader.bottom() + S(8.0f);
                }
                layout.cameraCard = {prop.x + padX, y, contentW,
                                     std::max(headerH, cameraBottom - y)};
                y = cameraBottom;
            }
            // ---- Colliders (one or more Unity-style physics shapes) -------
            // Every Collider gets its own header row; the selected row shows
            // its editable fields. This keeps the existing field ids while
            // allowing repeatable Collider components on one object.
            const int colliderCount = active->ColliderCount();
            if (colliderCount > 0) {
                state.activeCollider =
                    std::clamp(state.activeCollider, 0, colliderCount - 1);
                y += S(8.0f);
                const float groupTop = y;
                const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                const float gap = S(4.0f);
                layout.colliderHeaders.clear();
                layout.colliderRemoveButtons.clear();
                layout.colliderHeader = {};
                layout.colliderRemoveButton = {};
                layout.colliderEditShapeButton = {};
                for (int colliderIndex = 0; colliderIndex < colliderCount;
                     ++colliderIndex) {
                    Rect header;
                    Rect removeButton;
                    placeHeader(header, removeButton);
                    layout.colliderHeaders.push_back(header);
                    layout.colliderRemoveButtons.push_back(removeButton);
                    y = header.bottom() + S(3.0f);
                    if (colliderIndex != state.activeCollider) {
                        continue;
                    }
                    layout.colliderHeader = header;
                    layout.colliderRemoveButton = removeButton;
                    layout.colliderEditShapeButton = {
                        removeButton.x - S(88.0f), header.y + S(1.0f), S(84.0f),
                        S(22.0f)};
                    if (!state.colliderExpanded) {
                        continue;
                    }
                    float rowY = header.bottom() + S(4.0f);
                    for (const SceneLightRow& row :
                         BuildSceneColliderRows(*active, colliderIndex)) {
                        const ScenePropertyField base = ScenePropertyVectorBase(row.field);
                        if (base != ScenePropertyField::None) {
                            const float cellW =
                                std::max(S(18.0f), (fieldW - gap * 2.0f) / 3.0f);
                            for (int axis = 0; axis < 3; ++axis) {
                                const ScenePropertyField field =
                                    static_cast<ScenePropertyField>(
                                        static_cast<int>(base) + axis);
                                layout.fields[static_cast<int>(field)] = {
                                    fieldsX + static_cast<float>(axis) * (cellW + gap),
                                    rowY, cellW, rowH};
                            }
                        } else {
                            layout.fields[static_cast<int>(row.field)] = {
                                fieldsX, rowY, fieldW, rowH};
                        }
                        rowY += step;
                    }
                    y = rowY - step + rowH + S(5.0f);
                }
                const float cardHeight = std::max(headerH, y - groupTop);
                layout.colliderCard = {prop.x + padX, groupTop, contentW, cardHeight};
                y = groupTop + cardHeight;
            }
            // ---- Rigidbody (mass / drag / gravity) ----------------------
            if (active->rigidbody.has_value()) {
                y += S(8.0f);
                placeHeader(layout.rigidbodyHeader, layout.rigidbodyRemoveButton);
                float rigidbodyBottom = y + headerH;
                if (state.rigidbodyExpanded) {
                    float rowY = layout.rigidbodyHeader.bottom() + S(4.0f);
                    const float fieldW = std::max(S(24.0f), innerRight - fieldsX);
                    for (const SceneLightRow& row : BuildSceneRigidbodyRows(*active)) {
                        layout.fields[static_cast<int>(row.field)] = {fieldsX, rowY, fieldW, rowH};
                        rowY += step;
                    }
                    rigidbodyBottom = rowY - step + rowH + S(8.0f);
                } else {
                    rigidbodyBottom = layout.rigidbodyHeader.bottom() + S(8.0f);
                }
                layout.rigidbodyCard = {prop.x + padX, y, contentW,
                                        std::max(headerH, rigidbodyBottom - y)};
                y = rigidbodyBottom;
            }
            // ---- Attached C++ script components ---------------------------
            for (size_t scriptIndex = 0; scriptIndex < active->scripts.size(); ++scriptIndex) {
                const SceneScriptInstance& script = active->scripts[scriptIndex];
                y += S(8.0f);
                SceneScriptLayout scriptLayout;
                placeHeader(scriptLayout.header, scriptLayout.removeButton);
                float scriptBottom = scriptLayout.header.bottom();
                float rowY = scriptLayout.header.bottom() + S(4.0f);
                const float rowW = std::max(S(24.0f), innerRight - fieldsX);
                const float gap = S(4.0f);
                bool anyField = false;
                for (size_t fieldIndex = 0; fieldIndex < script.fields.size(); ++fieldIndex) {
                    anyField = true;
                    const int type = ScriptFieldType(script, static_cast<int>(fieldIndex));
                    int components = 1;
                    if (type == static_cast<int>(intro::ScriptFieldType::Vector2)) {
                        components = 2;
                    } else if (type == static_cast<int>(intro::ScriptFieldType::Vector3)) {
                        components = 3;
                    } else if (type == static_cast<int>(intro::ScriptFieldType::Vector4)) {
                        components = 4;
                    }
                    if (components > 1) {
                        const float vectorW = std::max(
                            S(18.0f),
                            (rowW - gap * static_cast<float>(components - 1)) /
                                static_cast<float>(components));
                        for (int component = 0; component < components; ++component) {
                            SceneScriptFieldLayout fieldLayout;
                            fieldLayout.instance = static_cast<int>(scriptIndex);
                            fieldLayout.field = static_cast<int>(fieldIndex);
                            fieldLayout.component = component;
                            fieldLayout.type = type;
                            fieldLayout.rect = {
                                fieldsX + static_cast<float>(component) * (vectorW + gap), rowY,
                                vectorW, rowH};
                            scriptLayout.fields.push_back(fieldLayout);
                        }
                    } else {
                        SceneScriptFieldLayout fieldLayout;
                        fieldLayout.instance = static_cast<int>(scriptIndex);
                        fieldLayout.field = static_cast<int>(fieldIndex);
                        fieldLayout.component = -1;
                        fieldLayout.type = type;
                        fieldLayout.rect = {fieldsX, rowY, rowW, rowH};
                        scriptLayout.fields.push_back(fieldLayout);
                    }
                    rowY += step;
                }
                if (anyField) {
                    scriptBottom = rowY - step + rowH + S(6.0f);
                } else {
                    scriptBottom = scriptLayout.header.bottom() + S(8.0f);
                }
                scriptLayout.card = {prop.x + padX, y, contentW,
                                     std::max(headerH, scriptBottom - y)};
                layout.scripts.push_back(std::move(scriptLayout));
                y = scriptBottom;
            }
            // ---- UI component (at most one per object) --------------------
            if (active->ui.has_value()) {
                y += S(8.0f);
                SceneUiLayout uiLayout;
                placeHeader(uiLayout.header, uiLayout.removeButton);
                float uiBottom = uiLayout.header.bottom();
                float rowY = uiLayout.header.bottom() + S(4.0f);
                const float rowW = std::max(S(24.0f), innerRight - fieldsX);
                const float gap = S(6.0f);
                const float rowGap = S(5.0f);
                const float pickerW = std::min(S(54.0f), rowW);
                float uiFieldsBottom = uiLayout.header.bottom();
                for (const SceneUiRow& row : BuildSceneUiRows(*active)) {
                    SceneUiFieldLayout field;
                    field.field = static_cast<int>(row.field);
                    field.type = SceneUiFieldTypeCode(row.field);
                    const float fieldHeight =
                        SceneUiFieldIsMultilineText(*active->ui, row.field) ? S(84.0f) : rowH;
                    if (SceneUiFieldEditKind(row.field) == SceneUiEditKind::File) {
                        field.pickerButton = {fieldsX + rowW - pickerW, rowY, pickerW, rowH};
                        field.rect = {fieldsX, rowY,
                                      std::max(0.0f, rowW - pickerW - gap), rowH};
                    } else {
                        field.rect = {fieldsX, rowY, rowW, fieldHeight};
                    }
                    uiLayout.fields.push_back(field);
                    uiFieldsBottom = rowY + fieldHeight;
                    rowY += fieldHeight + rowGap;
                }
                if (!uiLayout.fields.empty()) {
                    uiBottom = uiFieldsBottom + S(8.0f);
                } else {
                    uiBottom = uiLayout.header.bottom() + S(8.0f);
                }
                uiLayout.card = {prop.x + padX, y, contentW,
                                 std::max(headerH, uiBottom - y)};
                layout.ui = uiLayout;
                y = uiBottom;
            }
            // ---- Skeleton (bones stored on the object) --------------------
            // UI objects cannot own bones, so omit the skeleton card entirely.
            if (!active->ui.has_value()) {
            y += S(8.0f);
            placeHeader(layout.boneHeader, layout.boneRemoveButton);
            // In Pose Mode the selected bone may belong to another skeleton
            // while a non-skeletal object is active in the outliner; keep that
            // pose target intact until the user picks another skeleton.
            if (!state.poseMode) {
                if (active->bones.empty() || state.selectedBone < 0 ||
                    static_cast<size_t>(state.selectedBone) >= active->bones.size()) {
                    state.selectedBone = active->bones.empty() ? -1 : 0;
                }
            } else if (state.editObjectId == active->id &&
                       state.selectedBone >= static_cast<int>(active->bones.size())) {
                state.selectedBone = -1;
            }
            float boneBottom = y + headerH;
            if (state.bonesExpanded) {
                float rowY = layout.boneHeader.bottom() + S(4.0f);
                // Scene-outliner style tree: a synthetic 根 row first, followed
                // by depth-first children. Collapsed parents hide their whole
                // subtree while every bone remains reachable from a root.
                std::vector<int> boneOrder;
                std::vector<int> boneDepths;
                std::vector<uint8_t> boneSeen(active->bones.size(), 0);
                std::function<void(int, int)> visitBone = [&](int index, int depth) {
                    if (index < 0 || static_cast<size_t>(index) >= active->bones.size() ||
                        boneSeen[static_cast<size_t>(index)] != 0) {
                        return;
                    }
                    boneSeen[static_cast<size_t>(index)] = 1;
                    boneOrder.push_back(index);
                    boneDepths.push_back(depth);
                    if (state.collapsedBones.count(index) > 0) {
                        return;
                    }
                    for (size_t child = 0; child < active->bones.size(); ++child) {
                        if (active->bones[child].parent == index) {
                            visitBone(static_cast<int>(child), depth + 1);
                        }
                    }
                };
                if (state.collapsedBones.count(-1) == 0) {
                    for (size_t root = 0; root < active->bones.size(); ++root) {
                        const int parent = active->bones[root].parent;
                        if (parent < 0 || static_cast<size_t>(parent) >= active->bones.size() ||
                            parent == static_cast<int>(root)) {
                            visitBone(static_cast<int>(root), 0);
                        }
                    }
                    // Do NOT walk every remaining bone as a fallback root here:
                    // a child skipped because an ancestor is collapsed would
                    // come straight back as a top-level row, making the
                    // disclosure triangle look broken. Valid skeletons always
                    // reach every bone from a root, and cycle-producing edits /
                    // loads are rejected before they reach the layout.
                }
                layout.boneRows.push_back({innerLeft, rowY, innerW, rowH});
                layout.boneRowBones.push_back(-1);
                layout.boneRowDepth.push_back(0);
                rowY += step;
                for (size_t b = 0; b < boneOrder.size(); ++b) {
                    layout.boneRows.push_back({innerLeft, rowY, innerW, rowH});
                    layout.boneRowBones.push_back(boneOrder[b]);
                    layout.boneRowDepth.push_back(boneDepths[b]);
                    rowY += step;
                }
                if (state.selectedBone >= 0 &&
                    static_cast<size_t>(state.selectedBone) < active->bones.size()) {
                    const float gap = S(4.0f);
                    const float fieldW = std::max(
                        S(24.0f), (innerRight - fieldsX - gap * 2.0f) / 3.0f);
                    for (int row = 0; row < 3; ++row) {
                        for (int column = 0; column < 3; ++column) {
                            const int index = static_cast<int>(
                                                  ScenePropertyField::BoneHeadX) +
                                              row * 3 + column;
                            layout.fields[index] = {
                                fieldsX + static_cast<float>(column) * (fieldW + gap),
                                rowY, fieldW, rowH};
                        }
                        rowY += step;
                    }
                    // Blender-style Child Of constraint editor. It sits in the
                    // same card as the selected bone so the hierarchy and the
                    // constraint that can override it stay visually together.
                    const SceneBone& selectedBone =
                        active->bones[static_cast<size_t>(state.selectedBone)];
                    layout.boneConstraintToggle = {fieldsX, rowY,
                                                   std::max(S(40.0f), innerRight - fieldsX),
                                                   rowH};
                    layout.fields[static_cast<int>(
                        ScenePropertyField::BoneConstraintEnabled)] =
                        layout.boneConstraintToggle;
                    rowY += step;
                    if (selectedBone.childOf.enabled) {
                        layout.boneTargetObjectButton = {
                            fieldsX, rowY, std::max(S(40.0f), innerRight - fieldsX), rowH};
                        layout.fields[static_cast<int>(
                            ScenePropertyField::BoneConstraintTargetObject)] =
                            layout.boneTargetObjectButton;
                        rowY += step;
                        layout.boneTargetBoneButton = {
                            fieldsX, rowY, std::max(S(40.0f), innerRight - fieldsX), rowH};
                        layout.fields[static_cast<int>(
                            ScenePropertyField::BoneConstraintTargetBone)] =
                            layout.boneTargetBoneButton;
                        rowY += step;
                        layout.fields[static_cast<int>(
                            ScenePropertyField::BoneConstraintInfluence)] = {
                            fieldsX, rowY, std::max(S(40.0f), innerRight - fieldsX), rowH};
                        rowY += step;
                        const float buttonGap = S(4.0f);
                        const float buttonW =
                            std::max(S(30.0f),
                                     (innerRight - fieldsX - buttonGap) * 0.5f);
                        layout.boneSetInverseButton = {fieldsX, rowY, buttonW, rowH};
                        layout.boneClearInverseButton = {
                            fieldsX + buttonW + buttonGap, rowY,
                            std::max(S(30.0f), innerRight - fieldsX - buttonW - buttonGap),
                            rowH};
                        layout.fields[static_cast<int>(
                            ScenePropertyField::BoneConstraintSetInverse)] =
                            layout.boneSetInverseButton;
                        layout.fields[static_cast<int>(
                            ScenePropertyField::BoneConstraintClearInverse)] =
                            layout.boneClearInverseButton;
                        rowY += step;
                    }
                }
                layout.boneAddButton = {innerLeft, rowY, innerW, S(26.0f)};
                // One faint instruction line keeps drag-to-parent discoverable
                // without adding another control to the card.
                boneBottom = layout.boneAddButton.bottom() + S(22.0f);
            } else {
                boneBottom = layout.boneHeader.bottom() + S(8.0f);
            }
            layout.boneCard = {prop.x + padX, y, contentW,
                               std::max(headerH, boneBottom - y)};
            y = boneBottom;
            }

            // Add-component button sits under the last component card.
            y += S(10.0f);
            layout.addComponentButton = {innerLeft, y, innerW, S(30.0f)};
            y = layout.addComponentButton.bottom() + S(8.0f);
        }
    }
    const float used = y - baseTop;
    layout.contentHeight = active ? used + S(18.0f) : std::max(prop.h, used + S(10.0f));
    state.propertyLayout = layout;
}

void EditorWorkspace::ClampScenePropertiesScroll(Panel& panel) {
    SceneUiState& state = panel.scene;
    LayoutSceneProperties(panel);
    const Rect prop = ScenePropertiesRect(panel);
    const float maxScroll = std::max(0.0f, state.propertyLayout.contentHeight - std::max(0.0f, prop.h));
    const float clamped = std::clamp(state.propertiesScroll, 0.0f, maxScroll);
    if (std::fabs(clamped - state.propertiesScroll) > 0.01f) {
        state.propertiesScroll = clamped;
        LayoutSceneProperties(panel);
    } else {
        state.propertiesScroll = clamped;
    }
}

Rect EditorWorkspace::BoneRowChevronRect(const Panel& panel, size_t rowIndex) const {
    const ScenePropertyLayout& layout = panel.scene.propertyLayout;
    if (rowIndex >= layout.boneRows.size() || rowIndex >= layout.boneRowDepth.size()) {
        return {};
    }
    const Rect& row = layout.boneRows[rowIndex];
    // Every depth reserves a full 16 px arrow slot before the label and adds
    // a compact 12 px tree step. A child without its own arrow therefore still
    // sits clearly to the right of its parent's label instead of sliding back
    // under the arrow.
    const float slotX =
        row.x + S(8.0f) + static_cast<float>(layout.boneRowDepth[rowIndex]) * S(12.0f);
    return {slotX, row.center().y - S(9.0f), S(16.0f), S(18.0f)};
}

float EditorWorkspace::BoneRowLabelX(const Panel& panel, size_t rowIndex) const {
    const ScenePropertyLayout& layout = panel.scene.propertyLayout;
    if (rowIndex >= layout.boneRows.size() || rowIndex >= layout.boneRowDepth.size()) {
        return 0.0f;
    }
    return BoneRowChevronRect(panel, rowIndex).x + S(16.0f);
}

Rect EditorWorkspace::SceneBoneRowRect(int panelId, int boneIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    for (size_t i = 0; i < layout.boneRows.size() && i < layout.boneRowBones.size(); ++i) {
        if (layout.boneRowBones[i] == boneIndex) {
            return layout.boneRows[i];
        }
    }
    return {};
}

Rect EditorWorkspace::SceneBoneChevronRect(int panelId, int boneIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return {};
    }
    const SceneObject* object =
        panel->scene.doc.FindObject(panel->scene.activeObject);
    if (boneIndex == -1) {
        if (!object || object->bones.empty()) {
            return {};
        }
    } else {
        if (!object || boneIndex < 0 ||
            static_cast<size_t>(boneIndex) >= object->bones.size()) {
            return {};
        }
        bool hasChildren = false;
        for (const SceneBone& candidate : object->bones) {
            if (candidate.parent == boneIndex) {
                hasChildren = true;
                break;
            }
        }
        if (!hasChildren) {
            return {};
        }
    }
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    for (size_t i = 0; i < layout.boneRowBones.size(); ++i) {
        if (layout.boneRowBones[i] == boneIndex) {
            return BoneRowChevronRect(*panel, i);
        }
    }
    return {};
}

float EditorWorkspace::SceneBoneLabelX(int panelId, int boneIndex) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return 0.0f;
    }
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    for (size_t i = 0; i < layout.boneRowBones.size(); ++i) {
        if (layout.boneRowBones[i] == boneIndex) {
            return BoneRowLabelX(*panel, i);
        }
    }
    return 0.0f;
}

bool EditorWorkspace::SceneBoneCollapsed(int panelId, int boneIndex) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::SceneEditor &&
           panel->scene.collapsedBones.count(boneIndex) > 0;
}

bool EditorWorkspace::SceneObjectBoneParent(int panelId, int objectId, int boneIndex,
                                            int* parent) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || boneIndex < 0 ||
        static_cast<size_t>(boneIndex) >= object->bones.size()) {
        return false;
    }
    if (parent != nullptr) {
        *parent = object->bones[static_cast<size_t>(boneIndex)].parent;
    }
    return true;
}

bool EditorWorkspace::SceneObjectBoneChildOf(int panelId, int objectId, int boneIndex,
                                             SceneBoneChildOf* constraint) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object || boneIndex < 0 ||
        static_cast<size_t>(boneIndex) >= object->bones.size()) {
        return false;
    }
    if (constraint != nullptr) {
        *constraint = object->bones[static_cast<size_t>(boneIndex)].childOf;
    }
    return true;
}

void EditorWorkspace::ScrollSceneProperties(Panel& panel, float delta) {
    panel.scene.propertiesScroll += delta;
    ClampScenePropertiesScroll(panel);
}

Rect EditorWorkspace::ScenePropertyFieldRect(const Panel& panel, ScenePropertyField field,
                                             int rendererIndex) const {
    const int index = static_cast<int>(field);
    if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
        return {};
    }
    const ScenePropertyLayout& layout = panel.scene.propertyLayout;
    if (IsMeshRendererField(field)) {
        if (rendererIndex < 0 ||
            static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
            return {};
        }
        return layout.meshRenderers[static_cast<size_t>(rendererIndex)].fields[index];
    }
    return layout.fields[index];
}

Rect EditorWorkspace::ScenePropertyFieldRect(int panelId, ScenePropertyField field,
                                             int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return ScenePropertyFieldRect(*panel, field, rendererIndex);
}

Rect EditorWorkspace::SceneMeshRendererMaterialButtonRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (rendererIndex < 0 || static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].materialFileButton;
}

Rect EditorWorkspace::SceneTransformHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.transformHeader;
}

Rect EditorWorkspace::SceneObjectVisibilityRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) return {};
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.visibilityButton;
}

bool EditorWorkspace::SceneObjectVisible(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) return false;
    const SceneObject* object = panel->scene.doc.FindObject(objectId);
    return object != nullptr && object->visible;
}

int EditorWorkspace::SceneUiFieldCount(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) return 0;
    ClampScenePropertiesScroll(*panel);
    return static_cast<int>(panel->scene.propertyLayout.ui.fields.size());
}

Rect EditorWorkspace::SceneUiFieldRect(int panelId, int field) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) return {};
    ClampScenePropertiesScroll(*panel);
    for (const SceneUiFieldLayout& item : panel->scene.propertyLayout.ui.fields) {
        if (item.field == field) return item.rect;
    }
    return {};
}

Rect EditorWorkspace::SceneLightHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.lightHeader;
}

Rect EditorWorkspace::SceneCameraHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.cameraHeader;
}

Rect EditorWorkspace::SceneMeshHeaderRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.meshHeader;
}

Rect EditorWorkspace::SceneMeshRendererHeaderRect(int panelId, int rendererIndex) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    const ScenePropertyLayout& layout = panel->scene.propertyLayout;
    if (rendererIndex < 0 || static_cast<size_t>(rendererIndex) >= layout.meshRenderers.size()) {
        return {};
    }
    return layout.meshRenderers[static_cast<size_t>(rendererIndex)].header;
}

Rect EditorWorkspace::SceneAddComponentRect(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    ClampScenePropertiesScroll(*panel);
    return panel->scene.propertyLayout.addComponentButton;
}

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
        IsMeshRendererToggle(field) || IsSceneBoolField(field)) {
        return;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->linkedSceneFile.empty()) {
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
    propertyEdit_.boneIndex = state.selectedBone;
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
    if (IsColliderField(field)) {
        SceneCollider* collider = object->ColliderAt(state.activeCollider);
        if (collider == nullptr) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
        propertyEdit_.colliderIndex = state.activeCollider;
        propertyEdit_.restoreCollider = true;
        propertyEdit_.originalCollider = *collider;
    }
    if (IsRigidbodyField(field)) {
        if (!object->rigidbody.has_value()) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
        propertyEdit_.restoreRigidbody = true;
        propertyEdit_.originalRigidbody = *object->rigidbody;
    }
    if (IsBoneField(field)) {
        if (propertyEdit_.boneIndex < 0 ||
            static_cast<size_t>(propertyEdit_.boneIndex) >= object->bones.size()) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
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
    } else if (IsColliderField(field)) {
        const float value = SceneColliderFieldValue(*object->collider, field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    } else if (IsRigidbodyField(field)) {
        const float value = SceneRigidbodyFieldValue(*object->rigidbody, field);
        propertyEdit_.originalValue = value;
        propertyEdit_.text = FormatSceneNumber(value);
        propertyEdit_.originalText = propertyEdit_.text;
    } else {
        const float value = SceneFieldValue(*object, field, propertyEdit_.boneIndex);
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
    } else if (type == static_cast<int>(intro::ScriptFieldType::GameObject)) {
        const int objectId = static_cast<int>(field.value[element]);
        const SceneObject* referenced =
            objectId >= 0 ? state.doc.FindObject(objectId) : nullptr;
        propertyEdit_.text = referenced != nullptr ? referenced->name : std::string();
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

void EditorWorkspace::StartSceneUiFieldEdit(Panel& panel, int fieldIndex) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) return;
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object || !object->ui.has_value() ||
        fieldIndex < 0 || fieldIndex > static_cast<int>(SceneUiField::ShowValue)) {
        return;
    }
    const SceneUiField field = static_cast<SceneUiField>(fieldIndex);
    SceneUiFieldLayout layoutField;
    bool found = false;
    for (const SceneUiFieldLayout& candidate : state.propertyLayout.ui.fields) {
        if (candidate.field == fieldIndex) {
            layoutField = candidate;
            found = true;
            break;
        }
    }
    if (!found || layoutField.rect.w <= 1.0f || layoutField.rect.h <= 1.0f) return;
    const SceneUiEditKind editKind = SceneUiFieldEditKind(field);
    if (editKind == SceneUiEditKind::Toggle || editKind == SceneUiEditKind::Choice) return;
    propertyEdit_ = PropertyEditState{};
    propertyEdit_.field = ScenePropertyField::None;
    propertyEdit_.panelId = panel.id;
    propertyEdit_.objectId = state.activeObject;
    propertyEdit_.scriptInstance = -2;
    propertyEdit_.scriptField = fieldIndex;
    propertyEdit_.dirtyBefore = state.dirty;
    propertyEdit_.blinkStart = time_;
    propertyEdit_.scrollX = 0.0f;
    propertyEdit_.scrollY = 0.0f;
    propertyEdit_.restoreUi = true;
    propertyEdit_.originalUi = *object->ui;
    propertyEdit_.text = SceneUiFieldDisplay(*object->ui, field);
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
    if (scriptPath.rfind("@plugin/", 0) == 0) {
        // Plugin components reuse the script-component storage and inspector.
        return Plugins().FindComponentClassInfo(className);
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
            stored <= static_cast<int>(intro::ScriptFieldType::GameObject)) {
            return stored;
        }
    }
    return static_cast<int>(intro::ScriptFieldType::Float);
}

Rect EditorWorkspace::ScenePropertyEditFieldRect(const Panel& panel) const {
    if (propertyEdit_.scriptInstance == -2) {
        for (const SceneUiFieldLayout& field : panel.scene.propertyLayout.ui.fields) {
            if (field.field == propertyEdit_.scriptField) {
                return field.rect;
            }
        }
        return {};
    }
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
