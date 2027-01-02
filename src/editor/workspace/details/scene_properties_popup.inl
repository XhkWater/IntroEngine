// Property popup layout/input and text-edit apply/cancel/confirm flow.
void EditorWorkspace::RefreshComponentPickerFilter() {
    if (propertyPopup_.kind != PropertyPopupKind::ComponentPicker) {
        return;
    }
    const auto normalized = [](std::string text) {
        std::size_t begin = 0;
        while (begin < text.size() &&
               std::isspace(static_cast<unsigned char>(text[begin]))) {
            ++begin;
        }
        std::size_t end = text.size();
        while (end > begin &&
               std::isspace(static_cast<unsigned char>(text[end - 1]))) {
            --end;
        }
        text = text.substr(begin, end - begin);
        for (char& c : text) {
            const unsigned char u = static_cast<unsigned char>(c);
            if (u >= 'A' && u <= 'Z') {
                c = static_cast<char>(u - 'A' + 'a');
            }
        }
        return text;
    };
    const std::string query = normalized(propertyPopup_.search.text);
    std::vector<int>& filtered = propertyPopup_.pickerFiltered;
    filtered.clear();
    for (int i = 0; i < static_cast<int>(propertyPopup_.pickerEntries.size()); ++i) {
        const PropertyPopupState::PickerEntry& entry = propertyPopup_.pickerEntries[i];
        const bool labelMatches = normalized(entry.label).find(query) != std::string::npos;
        const bool idMatches = !entry.componentId.empty() &&
                               normalized(entry.componentId).find(query) != std::string::npos;
        if (query.empty() || labelMatches || idMatches) filtered.push_back(i);
    }
    const auto selectedMatches = [&]() {
        return propertyPopup_.pickerSelected >= 0 &&
               propertyPopup_.pickerSelected <
                   static_cast<int>(propertyPopup_.pickerEntries.size()) &&
               propertyPopup_.pickerEntries[propertyPopup_.pickerSelected].enabled &&
               std::find(filtered.begin(), filtered.end(), propertyPopup_.pickerSelected) !=
                   filtered.end();
    };
    if (!selectedMatches()) {
        propertyPopup_.pickerSelected = -1;
        for (int index : filtered) {
            if (propertyPopup_.pickerEntries[index].enabled) {
                propertyPopup_.pickerSelected = index;
                break;
            }
        }
    }
    const int visibleLimit = kMaxPropertyPopupItems;
    propertyPopup_.pickerScroll =
        std::clamp(propertyPopup_.pickerScroll, 0,
                   std::max(0, static_cast<int>(filtered.size()) - visibleLimit));
    int selectedPos = -1;
    for (int i = 0; i < static_cast<int>(filtered.size()); ++i) {
        if (filtered[i] == propertyPopup_.pickerSelected) {
            selectedPos = i;
            break;
        }
    }
    if (selectedPos >= 0) {
        if (selectedPos < propertyPopup_.pickerScroll) {
            propertyPopup_.pickerScroll = selectedPos;
        } else if (selectedPos >= propertyPopup_.pickerScroll + visibleLimit) {
            propertyPopup_.pickerScroll = selectedPos - visibleLimit + 1;
        }
    }
    const int count = std::min(visibleLimit,
                               static_cast<int>(filtered.size()) - propertyPopup_.pickerScroll);
    for (int i = 0; i < count; ++i) {
        const PropertyPopupState::PickerEntry& entry =
            propertyPopup_.pickerEntries[filtered[propertyPopup_.pickerScroll + i]];
        propertyPopup_.labels[i] = entry.label;
        propertyPopup_.hints[i] = entry.hint;
        propertyPopup_.enabled[i] = entry.enabled;
        propertyPopup_.pickerIndex[i] = filtered[propertyPopup_.pickerScroll + i];
    }
    for (int i = std::max(0, count); i < kMaxPropertyPopupItems; ++i) {
        propertyPopup_.labels[i].clear();
        propertyPopup_.hints[i].clear();
        propertyPopup_.enabled[i] = false;
        propertyPopup_.pickerIndex[i] = -1;
    }
    propertyPopup_.itemCount = std::max(0, count);
    propertyPopup_.selectedIndex =
        selectedPos >= 0 && selectedPos >= propertyPopup_.pickerScroll
            ? selectedPos - propertyPopup_.pickerScroll
            : -1;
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
        if (propertyPopup_.uiField >= 0) {
            if (propertyPopup_.uiField != static_cast<int>(SceneUiField::HudAnchor) ||
                !object->ui.has_value() || !object->ui->hud) {
                ClosePropertyPopup();
                return;
            }
            bool found = false;
            for (const SceneUiFieldLayout& field : state.propertyLayout.ui.fields) {
                if (field.field == propertyPopup_.uiField) {
                    anchor = field.rect;
                    found = true;
                    break;
                }
            }
            if (!found) {
                ClosePropertyPopup();
                return;
            }
            propertyPopup_.selectedIndex = std::clamp(
                object->ui->hudAnchor, 0, static_cast<int>(SceneUiHudAnchor::Center));
        } else {
        const int index = static_cast<int>(propertyPopup_.field);
        if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count) ||
            !IsSceneEnumField(propertyPopup_.field)) {
            ClosePropertyPopup();
            return;
        }
        if (propertyPopup_.field == ScenePropertyField::BoneConstraintTargetObject ||
            propertyPopup_.field == ScenePropertyField::BoneConstraintTargetBone) {
            if (state.selectedBone < 0 ||
                static_cast<size_t>(state.selectedBone) >= object->bones.size()) {
                ClosePropertyPopup();
                return;
            }
            // Dynamic option lists were filled by OpenPropertyDropdown; only
            // the anchor follows the current layout here.
            anchor = state.propertyLayout.fields[index];
        } else if (propertyPopup_.field == ScenePropertyField::MeshRendererMaterialMode) {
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
        } else if (IsColliderEnumField(propertyPopup_.field)) {
            // Collider shape / capsule direction: anchor to the field the user
            // clicked. Without this branch the popup falls through to the
            // light-only path below and closes immediately on an object that
            // has a Collider but no Light.
            if (object->ColliderAt(state.activeCollider) == nullptr) {
                ClosePropertyPopup();
                return;
            }
            anchor = state.propertyLayout.fields[index];
            propertyPopup_.selectedIndex =
                SceneEnumCurrentIndex(*object, propertyPopup_.field, state.activeCollider);
        } else {
            if (!object->light.has_value()) {
                ClosePropertyPopup();
                return;
            }
            anchor = state.propertyLayout.fields[index];
            propertyPopup_.selectedIndex = SceneEnumCurrentIndex(*object, propertyPopup_.field);
        }
        }
    } else {
        anchor = state.propertyLayout.addComponentButton;
        const bool hasUi = object->ui.has_value();
        std::vector<PropertyPopupState::PickerEntry>& entries = propertyPopup_.pickerEntries;
        entries.clear();
        for (int i = 0; i < kComponentPickerCount; ++i) {
            const SceneComponentType type = kComponentPickerTypes[i];
            const bool owned = state.doc.HasComponent(propertyPopup_.objectId, type);
            PropertyPopupState::PickerEntry entry;
            entry.label = SceneComponentDisplayName(type);
            entry.type = type;
            if (type == SceneComponentType::MeshRenderer ||
                type == SceneComponentType::Collider) {
                // Keep the repeatable Mesh Renderer / Collider entries in
                // sync every time the picker is laid out.
                entry.enabled = true;
                entry.hint = owned ? "可添加多个" : "";
            } else {
                const bool uiType = SceneComponentIsUi(type);
                entry.enabled =
                    type != SceneComponentType::Transform && !owned &&
                    !(uiType && hasUi);
                entry.hint =
                    type == SceneComponentType::Transform
                        ? "已有（唯一）"
                        : (uiType && hasUi ? "已有 UI 组件" : (owned ? "已有" : ""));
            }
            entries.push_back(std::move(entry));
        }
        // Plugin-registered components are real addable component types.
        // Append them after the built-in entries in registration order.
        for (const PluginComponentInfo& component : Plugins().ComponentTypes()) {
            PropertyPopupState::PickerEntry entry;
            entry.label = component.label.empty() ? component.id : component.label;
            entry.componentId = component.id;
            entry.enabled = !SceneObjectHasPluginComponent(*object, component.id);
            entry.hint = entry.enabled ? "" : "已有";
            entries.push_back(std::move(entry));
        }
        RefreshComponentPickerFilter();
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
    const bool picker = propertyPopup_.kind == PropertyPopupKind::ComponentPicker;
    const float searchHeight = picker ? S(28.0f) : 0.0f;
    const float searchGap = picker ? S(5.0f) : 0.0f;
    const float emptyHeight = picker && count == 0 ? itemHeight : 0.0f;
    // The search editor lives at the bottom of the picker. Rows stay in their
    // familiar top-down order and never jump when the search box gains focus.
    const float rowsHeight = emptyHeight + itemHeight * static_cast<float>(count);
    const float popupHeight = padding * 2.0f + rowsHeight + searchGap + searchHeight;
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
    propertyPopup_.searchRect = picker
                                    ? Rect{x + padding,
                                           y + padding + rowsHeight + searchGap,
                                           popupWidth - padding * 2.0f, searchHeight}
                                    : Rect{};
    for (int i = 0; i < kMaxPropertyPopupItems; ++i) {
        propertyPopup_.items[i] = {};
    }
    for (int i = 0; i < count; ++i) {
        propertyPopup_.items[i] = {x + padding,
                                   y + padding + itemHeight * static_cast<float>(i),
                                   popupWidth - padding * 2.0f, itemHeight};
    }
}

size_t EditorWorkspace::ComponentPickerSearchCaretFromMouse(float mouseX) const {
    const Rect search = propertyPopup_.searchRect;
    if (search.w <= 1.0f) {
        return propertyPopup_.search.caret;
    }
    const int pixelSize = Px(13.0f);
    const float innerLeft = search.x + S(9.0f);
    const float local = mouseX - innerLeft + propertyPopup_.searchScrollX;
    if (local <= 0.0f) {
        return 0;
    }
    const std::string& text = propertyPopup_.search.text;
    size_t index = 0;
    size_t best = 0;
    float bestDistance = std::fabs(local);
    while (index < text.size()) {
        const size_t next = Utf8NextIndex(text, index);
        const float width = fonts_.MeasurePrefix(text, next, kFaceRegular, pixelSize);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
}

void EditorWorkspace::RefreshComponentPickerSearchScroll(float innerWidth) {
    PropertyPopupState& popup = propertyPopup_;
    if (popup.kind != PropertyPopupKind::ComponentPicker) {
        return;
    }
    const int pixelSize = Px(13.0f);
    const float textWidth =
        fonts_.MeasurePrefix(popup.search.text, popup.search.text.size(), kFaceRegular,
                             pixelSize);
    const float caretX =
        fonts_.MeasurePrefix(popup.search.text, popup.search.caret, kFaceRegular, pixelSize);
    const float maxScroll = std::max(0.0f, textWidth - std::max(1.0f, innerWidth) + S(2.0f));
    if (popup.searchFocused) {
        if (caretX - popup.searchScrollX > innerWidth - S(2.0f)) {
            popup.searchScrollX = caretX - innerWidth + S(2.0f);
        } else if (caretX - popup.searchScrollX < 0.0f) {
            popup.searchScrollX = caretX;
        }
    }
    popup.searchScrollX = std::clamp(popup.searchScrollX, 0.0f, maxScroll);
}

void EditorWorkspace::HandleComponentPickerSearchInput(const UiInput& input) {
    PropertyPopupState& popup = propertyPopup_;
    if (popup.kind != PropertyPopupKind::ComponentPicker) {
        return;
    }
    const TextEditLimits limits{};
    const float innerWidth = std::max(0.0f, popup.searchRect.w - S(18.0f));
    const bool searchHovered = popup.searchRect.w > 1.0f &&
                               popup.searchRect.contains(input.mouseX, input.mouseY);
    bool changed = false;
    bool caretMoved = false;

    // Mouse caret placement, drag selection and double-click word selection
    // follow the same single-line conventions as the editor's other fields.
    if (input.mousePressed && searchHovered) {
        popup.searchFocused = true;
        popup.searchMouseSelecting = true;
        popup.searchBlinkStart = input.time;
        const size_t hit = ComponentPickerSearchCaretFromMouse(input.mouseX);
        const bool doubleClick = popup.lastSearchClickTime >= 0.0 &&
                                 input.time - popup.lastSearchClickTime <= 0.36 &&
                                 std::fabs(input.mouseX - popup.lastSearchClickX) <= S(5.0f);
        if (doubleClick && !popup.search.text.empty()) {
            popup.search.SetCaret(hit);
            TextEditSelectWord(popup.search, hit);
            popup.searchMouseSelecting = false;
        } else if (input.shift) {
            popup.search.caret = hit;
        } else {
            popup.search.SetCaret(hit);
        }
        popup.lastSearchClickTime = input.time;
        popup.lastSearchClickX = input.mouseX;
        caretMoved = true;
    } else if (popup.searchMouseSelecting && input.mouseDown && !input.mousePressed) {
        popup.search.caret = ComponentPickerSearchCaretFromMouse(input.mouseX);
        popup.searchBlinkStart = input.time;
        caretMoved = true;
    }
    if (!input.mouseDown) {
        popup.searchMouseSelecting = false;
    }

    bool undo = false;
    bool redo = false;
    if (input.ctrl) {
        for (int key : input.keys) {
            if (key == GLFW_KEY_Z) {
                undo = !input.shift;
                redo = input.shift;
            } else if (key == GLFW_KEY_Y) {
                redo = true;
            }
        }
    }

    const std::string before = popup.search.text;
    if (undo && !popup.searchUndo.empty()) {
        popup.searchRedo.push_back(before);
        popup.search.text = popup.searchUndo.back();
        popup.searchUndo.pop_back();
        popup.search.SetCaret(popup.search.text.size());
        changed = true;
    } else if (redo && !popup.searchRedo.empty()) {
        popup.searchUndo.push_back(before);
        popup.search.text = popup.searchRedo.back();
        popup.searchRedo.pop_back();
        popup.search.SetCaret(popup.search.text.size());
        changed = true;
    } else {
        bool edited = TextEditHandleKeys(popup.search, input, limits);
        edited = TextEditHandleChars(popup.search, input, limits) || edited;
        if (popup.search.text != before) {
            if (popup.searchUndo.empty() || popup.searchUndo.back() != before) {
                popup.searchUndo.push_back(before);
                if (popup.searchUndo.size() > 64) {
                    popup.searchUndo.erase(popup.searchUndo.begin());
                }
            }
            popup.searchRedo.clear();
            changed = true;
        }
        caretMoved = caretMoved || edited || popup.search.HasSelection() ||
                     input.keys.size() > 0;
    }

    if (changed) {
        popup.searchFocused = true;
        popup.searchBlinkStart = input.time;
        popup.pressedItem = -1;
        RefreshComponentPickerFilter();
        LayoutPropertyPopup();
    }
    if (changed || caretMoved) {
        RefreshComponentPickerSearchScroll(innerWidth);
    }

    // Up / Down drive the result list, while text editing keys have already
    // been offered to the single-line editor above.
    if (ContainsKey(input, GLFW_KEY_DOWN) || ContainsKey(input, GLFW_KEY_UP)) {
        const int count = static_cast<int>(popup.pickerFiltered.size());
        if (count > 0) {
            const int direction = ContainsKey(input, GLFW_KEY_DOWN) ? 1 : -1;
            int selected = popup.pickerSelected;
            int pos = -1;
            for (int i = 0; i < count; ++i) {
                if (popup.pickerFiltered[i] == selected) {
                    pos = i;
                    break;
                }
            }
            int next = pos;
            for (int step = 0; step < count; ++step) {
                next = (next + direction + count) % count;
                const PropertyPopupState::PickerEntry& entry =
                    popup.pickerEntries[popup.pickerFiltered[next]];
                if (entry.enabled) {
                    popup.pickerSelected = popup.pickerFiltered[next];
                    RefreshComponentPickerFilter();
                    break;
                }
            }
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        const int item = popup.selectedIndex;
        if (item < 0 || item >= popup.itemCount || !popup.enabled[item]) {
            return;
        }
        const int sourceIndex = popup.pickerIndex[item];
        if (sourceIndex < 0 ||
            sourceIndex >= static_cast<int>(popup.pickerEntries.size())) {
            return;
        }
        const PropertyPopupState::PickerEntry picked = popup.pickerEntries[sourceIndex];
        Panel* panel = FindPanel(popup.panelId);
        ClosePropertyPopup();
        if (panel && panel->type == PanelType::SceneEditor) {
            if (!picked.componentId.empty()) {
                (void)AddPluginComponentToActiveObject(*panel, picked.componentId);
            } else {
                (void)AddComponentToActiveObject(*panel, picked.type);
            }
        }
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
    if (propertyPopup_.kind == PropertyPopupKind::ComponentPicker) {
        HandleComponentPickerSearchInput(input);
        if (propertyPopup_.kind != PropertyPopupKind::ComponentPicker) {
            return;
        }
        // A press in the search field belongs to the text editor, not to a
        // result row underneath it.
        if (input.mousePressed && propertyPopup_.searchRect.contains(input.mouseX, input.mouseY)) {
            return;
        }
        if (input.mousePressed) {
            propertyPopup_.searchFocused = false;
        }
    }
    if (input.mousePressedRight) {
        ClosePropertyPopup();
        return;
    }
    const bool wheelMoved = std::fabs(input.scrollX) > 0.0001f ||
                            std::fabs(input.scrollY) > 0.0001f;
    if (wheelMoved) {
        const int filteredCount = static_cast<int>(propertyPopup_.pickerFiltered.size());
        if (propertyPopup_.kind == PropertyPopupKind::ComponentPicker &&
            filteredCount > kMaxPropertyPopupItems) {
            // Keep the searchable component list open while the wheel scrolls
            // through entries that do not fit in the visible window.
            const float delta = std::fabs(input.scrollY) > 0.0001f ? input.scrollY
                                                                  : input.scrollX;
            int next = std::clamp(propertyPopup_.pickerScroll + (delta < 0.0f ? 1 : -1),
                                  0, filteredCount - kMaxPropertyPopupItems);
            while (next >= 0 && next < filteredCount) {
                const int source = propertyPopup_.pickerFiltered[next];
                if (propertyPopup_.pickerEntries[source].enabled) {
                    propertyPopup_.pickerSelected = source;
                    propertyPopup_.pickerScroll = next;
                    RefreshComponentPickerFilter();
                    return;
                }
                next += delta < 0.0f ? 1 : -1;
            }
            return;
        }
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
        if (propertyPopup_.kind == PropertyPopupKind::ComponentPicker &&
            propertyPopup_.searchRect.w > 1.0f &&
            propertyPopup_.searchRect.contains(mx, my)) {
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
        const int sourceIndex =
            item >= 0 && item < static_cast<int>(propertyPopup_.pickerIndex.size())
                ? propertyPopup_.pickerIndex[item]
                : -1;
        propertyPopup_.pressedItem = -1;
        if (item < 0 || item >= propertyPopup_.itemCount ||
            !propertyPopup_.items[item].contains(mx, my) ||
            !propertyPopup_.enabled[item]) {
            return;
        }
        const PropertyPopupKind kind = propertyPopup_.kind;
        const ScenePropertyField field = propertyPopup_.field;
        const int uiField = propertyPopup_.uiField;
        const int rendererIndex = propertyPopup_.rendererIndex;
        const std::vector<int> boneChoices = propertyPopup_.boneChoices;
        PropertyPopupState::PickerEntry picked;
        if (kind == PropertyPopupKind::ComponentPicker && sourceIndex >= 0 &&
            sourceIndex < static_cast<int>(propertyPopup_.pickerEntries.size())) {
            picked = propertyPopup_.pickerEntries[sourceIndex];
        }
        Panel* panel = FindPanel(propertyPopup_.panelId);
        ClosePropertyPopup();
        if (!panel || panel->type != PanelType::SceneEditor) {
            return;
        }
        if (kind == PropertyPopupKind::Dropdown) {
            if (uiField >= 0) {
                (void)SetSceneUiEnum(*panel, uiField, item);
            } else {
                (void)SetScenePropertyEnum(*panel, field, item, rendererIndex, &boneChoices);
            }
        } else if (kind == PropertyPopupKind::ComponentPicker) {
            if (!picked.componentId.empty()) {
                (void)AddPluginComponentToActiveObject(*panel, picked.componentId);
            } else {
                (void)AddComponentToActiveObject(*panel, picked.type);
            }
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
        if (type == static_cast<int>(intro::ScriptFieldType::GameObject)) {
            const size_t first = text.find_first_not_of(" \t\r\n");
            const size_t last = text.find_last_not_of(" \t\r\n");
            const std::string trimmed =
                first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
            int objectId = -1;
            if (!trimmed.empty()) {
                std::string lowered;
                lowered.reserve(trimmed.size());
                for (char c : trimmed) {
                    lowered.push_back(
                        static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                }
                if (lowered != "none" && lowered != "null") {
                    char* end = nullptr;
                    const long parsed = std::strtol(trimmed.c_str(), &end, 10);
                    const bool numeric =
                        end != trimmed.c_str() && end != nullptr && *end == '\0';
                    if (numeric) {
                        if (parsed >= 0 && state.doc.IsObject(static_cast<int>(parsed))) {
                            objectId = static_cast<int>(parsed);
                        }
                    } else {
                        for (const SceneObject& candidate : state.doc.Objects()) {
                            if (candidate.name == trimmed) {
                                objectId = candidate.id;
                                break;
                            }
                        }
                    }
                    if (objectId < 0) {
                        if (reportError) {
                            propertyEdit_.error = "物体不存在";
                        }
                        return false;
                    }
                }
            }
            propertyEdit_.error.clear();
            field.value[0] = static_cast<float>(objectId);
            field.value[1] = 0.0f;
            field.value[2] = 0.0f;
            field.value[3] = 0.0f;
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
    if (IsColliderField(propertyEdit_.field)) {
        SceneCollider* collider = object->ColliderAt(propertyEdit_.colliderIndex);
        if (collider == nullptr) {
            return false;
        }
        float value = 0.0f;
        if (!ParseSceneNumber(text, value)) {
            if (reportError) {
                propertyEdit_.error = "请输入有效数字";
            }
            return false;
        }
        std::string validationError;
        if (!SetSceneColliderFieldValue(*collider, propertyEdit_.field, value,
                                        validationError)) {
            if (reportError) {
                propertyEdit_.error = validationError.empty() ? "数值超出允许范围"
                                                              : validationError;
            }
            return false;
        }
        propertyEdit_.error.clear();
        const bool changed = propertyEdit_.restoreCollider &&
                             !SameSceneColliderValues(*collider,
                                                      propertyEdit_.originalCollider);
        const bool shouldDirty = propertyEdit_.dirtyBefore || changed;
        if (state.dirty != shouldDirty) {
            state.dirty = shouldDirty;
            RefreshSceneTitle(panel);
        }
        return true;
    }
    if (IsRigidbodyField(propertyEdit_.field)) {
        if (!object->rigidbody.has_value()) {
            return false;
        }
        SceneRigidbody& rigidbody = *object->rigidbody;
        float value = 0.0f;
        if (!ParseSceneNumber(text, value)) {
            if (reportError) {
                propertyEdit_.error = "请输入有效数字";
            }
            return false;
        }
        std::string validationError;
        if (!SetSceneRigidbodyFieldValue(rigidbody, propertyEdit_.field, value,
                                         validationError)) {
            if (reportError) {
                propertyEdit_.error = validationError.empty() ? "数值超出允许范围"
                                                              : validationError;
            }
            return false;
        }
        propertyEdit_.error.clear();
        const bool changed =
            propertyEdit_.restoreRigidbody &&
            !SameSceneRigidbodyValues(rigidbody, propertyEdit_.originalRigidbody);
        const bool shouldDirty = propertyEdit_.dirtyBefore || changed;
        if (state.dirty != shouldDirty) {
            state.dirty = shouldDirty;
            RefreshSceneTitle(panel);
        }
        return true;
    }
    if (propertyEdit_.scriptInstance == -2) {
        if (!object->ui.has_value() || propertyEdit_.scriptField < 0 ||
            propertyEdit_.scriptField > static_cast<int>(SceneUiField::ShowValue)) {
            return false;
        }
        std::string error;
        if (!SetSceneUiFieldText(*object->ui,
                                 static_cast<SceneUiField>(propertyEdit_.scriptField), text,
                                 error)) {
            if (reportError) {
                propertyEdit_.error = error;
            }
            return false;
        }
        propertyEdit_.error.clear();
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
    const float previous =
        SceneFieldValue(*object, propertyEdit_.field, propertyEdit_.boneIndex);
    if (value != previous) {
        SetSceneFieldValue(*object, propertyEdit_.field, value, propertyEdit_.boneIndex);
    }
    const bool shouldDirty =
        propertyEdit_.dirtyBefore || value != propertyEdit_.originalValue;
    if (state.dirty != shouldDirty) {
        state.dirty = shouldDirty;
        RefreshSceneTitle(panel);
    }
    return true;
}

void EditorWorkspace::CancelScenePropertyEdit() {
    if (!HasScenePropertyEdit()) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (Panel* panel = FindPanel(propertyEdit_.panelId)) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
            (propertyEdit_.scriptInstance >= 0 || propertyEdit_.scriptInstance == -2 ||
             propertyEdit_.field == ScenePropertyField::Name ||
             IsTransformField(propertyEdit_.field) || IsLightField(propertyEdit_.field) ||
             IsCameraField(propertyEdit_.field) || IsBoneField(propertyEdit_.field) ||
             IsColliderField(propertyEdit_.field) ||
             IsRigidbodyField(propertyEdit_.field) ||
             IsMeshRendererField(propertyEdit_.field))) {
            if (SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId)) {
                if (propertyEdit_.scriptInstance >= 0) {
                    if (propertyEdit_.scriptInstance < static_cast<int>(object->scripts.size())) {
                        SceneScriptInstance& script =
                            object->scripts[static_cast<size_t>(propertyEdit_.scriptInstance)];
                        if (propertyEdit_.scriptField >= 0 &&
                            propertyEdit_.scriptField < static_cast<int>(script.fields.size())) {
                            SceneScriptField& field =
                                script.fields[static_cast<size_t>(propertyEdit_.scriptField)];
                            for (int i = 0; i < 4; ++i) {
                                field.value[i] = propertyEdit_.originalScriptValue[i];
                            }
                            field.text = propertyEdit_.originalScriptText;
                        }
                    }
                } else if (propertyEdit_.scriptInstance == -2) {
                    if (propertyEdit_.restoreUi && object->ui.has_value()) {
                        *object->ui = propertyEdit_.originalUi;
                    }
                } else if (propertyEdit_.field == ScenePropertyField::Name) {
                    // The name field renames live while typing; Esc must put
                    // the old name back instead of leaving a half-typed name.
                    if (object->name != propertyEdit_.originalText) {
                        std::string ignored;
                        if (panel->scene.doc.RenameObject(propertyEdit_.objectId,
                                                          propertyEdit_.originalText, ignored)) {
                            panel->scene.rowsDirty = true;
                            RebuildOutlinerRows(*panel);
                            EnsureOutlinerRowVisible(*panel, propertyEdit_.objectId);
                        }
                    }
                } else if (IsLightField(propertyEdit_.field)) {
                    if (propertyEdit_.restoreLight && object->light.has_value()) {
                        *object->light = propertyEdit_.originalLight;
                    }
                } else if (IsCameraField(propertyEdit_.field)) {
                    if (propertyEdit_.restoreCamera && object->camera.has_value()) {
                        *object->camera = propertyEdit_.originalCamera;
                    }
                } else if (IsColliderField(propertyEdit_.field)) {
                    SceneCollider* collider =
                        object->ColliderAt(propertyEdit_.colliderIndex);
                    if (propertyEdit_.restoreCollider && collider != nullptr) {
                        *collider = propertyEdit_.originalCollider;
                    }
                } else if (IsRigidbodyField(propertyEdit_.field)) {
                    if (propertyEdit_.restoreRigidbody && object->rigidbody.has_value()) {
                        *object->rigidbody = propertyEdit_.originalRigidbody;
                    }
                } else if (IsMeshRendererField(propertyEdit_.field)) {
                    if (propertyEdit_.restoreMeshRenderer &&
                        propertyEdit_.rendererIndex >= 0 &&
                        static_cast<size_t>(propertyEdit_.rendererIndex) <
                            object->meshRenderers.size()) {
                        object->meshRenderers[static_cast<size_t>(propertyEdit_.rendererIndex)] =
                            propertyEdit_.originalMeshRenderer;
                    }
                } else if (SceneFieldValue(*object, propertyEdit_.field,
                                           propertyEdit_.boneIndex) !=
                           propertyEdit_.originalValue) {
                    SetSceneFieldValue(*object, propertyEdit_.field,
                                       propertyEdit_.originalValue,
                                       propertyEdit_.boneIndex);
                }
            }
            const bool shouldDirty = propertyEdit_.dirtyBefore;
            if (panel->scene.dirty != shouldDirty) {
                panel->scene.dirty = shouldDirty;
                RefreshSceneTitle(*panel);
            }
        }
    }
    propertyEdit_ = PropertyEditState{};
}

void EditorWorkspace::ConfirmScenePropertyEdit(bool blur) {
    if (!HasScenePropertyEdit()) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (propertyEdit_.scriptInstance >= 0) {
        if (ApplyScenePropertyText(*panel, propertyEdit_.text, true)) {
            const SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId);
            bool changed = false;
            std::string label = "脚本属性";
            if (object && propertyEdit_.scriptInstance < static_cast<int>(object->scripts.size())) {
                const SceneScriptInstance& script =
                    object->scripts[static_cast<size_t>(propertyEdit_.scriptInstance)];
                if (propertyEdit_.scriptField >= 0 &&
                    propertyEdit_.scriptField < static_cast<int>(script.fields.size())) {
                    const SceneScriptField& field =
                        script.fields[static_cast<size_t>(propertyEdit_.scriptField)];
                    const int type = ScriptFieldType(script, propertyEdit_.scriptField);
                    if (type == static_cast<int>(intro::ScriptFieldType::String)) {
                        changed = field.text != propertyEdit_.originalScriptText;
                    } else {
                        int components = 1;
                        if (type == static_cast<int>(intro::ScriptFieldType::Vector2)) {
                            components = 2;
                        } else if (type == static_cast<int>(intro::ScriptFieldType::Vector3)) {
                            components = 3;
                        } else if (type == static_cast<int>(intro::ScriptFieldType::Vector4)) {
                            components = 4;
                        }
                        const bool singleComponent = propertyEdit_.scriptComponent >= 0 &&
                                                     propertyEdit_.scriptComponent < components;
                        const int first = singleComponent ? propertyEdit_.scriptComponent : 0;
                        const int last = singleComponent ? first : components - 1;
                        for (int i = first; i <= last; ++i) {
                            changed = changed ||
                                      field.value[i] != propertyEdit_.originalScriptValue[i];
                        }
                    }
                    label = std::string(Tr("脚本属性 ")) + field.name;
                }
            }
            propertyEdit_ = PropertyEditState{};
            ClampScenePropertiesScroll(*panel);
            if (changed) {
                CommitSceneHistory(*panel, label);
            } else {
                SyncSceneDirtyFromSaved(*panel);
            }
        } else if (blur) {
            propertyEdit_ = PropertyEditState{};
        } else {
            RefreshScenePropertyEditScroll();
        }
        return;
    }
    if (propertyEdit_.field == ScenePropertyField::Name) {
        if (ApplyScenePropertyText(*panel, propertyEdit_.text, true)) {
            const SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId);
            const bool changed = object && object->name != propertyEdit_.originalText;
            propertyEdit_ = PropertyEditState{};
            ClampScenePropertiesScroll(*panel);
            if (changed) {
                CommitSceneHistory(*panel, ScenePropertyHistoryLabel(ScenePropertyField::Name));
            } else {
                SyncSceneDirtyFromSaved(*panel);
            }
        } else if (blur) {
            propertyEdit_ = PropertyEditState{};
        }
        return;
    }
    if (ApplyScenePropertyText(*panel, propertyEdit_.text, true)) {
        const ScenePropertyField field = propertyEdit_.field;
        const bool uiEdit = propertyEdit_.scriptInstance == -2;
        const SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId);
        bool changed = false;
        if (object) {
            if (uiEdit) {
                changed = propertyEdit_.restoreUi && object->ui.has_value() &&
                          !SameSceneUiValues(*object->ui, propertyEdit_.originalUi);
            } else if (IsLightField(field)) {
                changed = propertyEdit_.restoreLight && object->light.has_value() &&
                          !SameLightValues(*object->light, propertyEdit_.originalLight);
            } else if (IsCameraField(field)) {
                changed = propertyEdit_.restoreCamera && object->camera.has_value() &&
                          !SameCameraValues(*object->camera, propertyEdit_.originalCamera);
            } else if (IsColliderField(field)) {
                const SceneCollider* collider =
                    object->ColliderAt(propertyEdit_.colliderIndex);
                changed = propertyEdit_.restoreCollider && collider != nullptr &&
                          !SameSceneColliderValues(*collider,
                                                   propertyEdit_.originalCollider);
            } else if (IsRigidbodyField(field)) {
                changed = propertyEdit_.restoreRigidbody && object->rigidbody.has_value() &&
                          !SameSceneRigidbodyValues(*object->rigidbody,
                                                    propertyEdit_.originalRigidbody);
            } else if (IsMeshRendererField(field)) {
                changed = propertyEdit_.restoreMeshRenderer &&
                          propertyEdit_.rendererIndex >= 0 &&
                          static_cast<size_t>(propertyEdit_.rendererIndex) <
                              object->meshRenderers.size() &&
                          !SameMeshRendererValues(
                              object->meshRenderers[static_cast<size_t>(propertyEdit_.rendererIndex)],
                                                  propertyEdit_.originalMeshRenderer);
            } else {
                changed = SceneFieldValue(*object, field, propertyEdit_.boneIndex) !=
                          propertyEdit_.originalValue;
            }
        }
        propertyEdit_ = PropertyEditState{};
        ClampScenePropertiesScroll(*panel);
        if (changed) {
            CommitSceneHistory(*panel, uiEdit ? "修改 UI 属性" : ScenePropertyHistoryLabel(field));
        } else {
            SyncSceneDirtyFromSaved(*panel);
        }
    } else if (propertyEdit_.field == ScenePropertyField::MeshRendererId && !blur) {
        // Keep an invalid / duplicate 编号 open with its red error instead of
        // silently discarding what the user typed.
        RefreshScenePropertyEditScroll();
    } else {
        CancelScenePropertyEdit();
        ClampScenePropertiesScroll(*panel);
    }
}

void EditorWorkspace::RefreshScenePropertyEditScroll() {
    if (!HasScenePropertyEdit()) {
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return;
    }
    Rect field;
    float inset = 0.0f;
    const int index = static_cast<int>(propertyEdit_.field);
    if (propertyEdit_.scriptInstance >= 0 || propertyEdit_.scriptInstance == -2) {
        field = ScenePropertyEditFieldRect(*panel);
        inset = S(8.0f);
    } else {
        if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
            return;
        }
        field = ScenePropertyFieldRect(*panel, propertyEdit_.field, propertyEdit_.rendererIndex);
        inset = S(TextInsetForField(*this, propertyEdit_.field));
    }
    if (field.w <= 1.0f || field.h <= 1.0f) {
        propertyEdit_.scrollX = 0.0f;
        propertyEdit_.scrollY = 0.0f;
        return;
    }
    const int inputPx = Px(13.0f);
    const float maxWidth = std::max(0.0f, field.w - inset - S(8.0f));
    bool multiline = false;
    if (propertyEdit_.scriptInstance == -2 && propertyEdit_.field == ScenePropertyField::None) {
        const SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId);
        if (object && object->ui.has_value()) {
            multiline = SceneUiFieldIsMultilineText(
                *object->ui, static_cast<SceneUiField>(propertyEdit_.scriptField));
        }
    }
    if (multiline) {
        const float lineHeight = static_cast<float>(inputPx) * 1.35f;
        const float topPad = S(5.0f);
        const size_t caret = std::min(propertyEdit_.caret, propertyEdit_.text.size());
        size_t lineStart = caret;
        if (caret > 0) {
            const size_t newline = propertyEdit_.text.rfind('\n', caret - 1);
            lineStart = newline == std::string::npos ? 0 : newline + 1;
        }
        const size_t lineEnd = [&]() {
            const size_t newline = propertyEdit_.text.find('\n', caret);
            return newline == std::string::npos ? propertyEdit_.text.size() : newline;
        }();
        const std::string lineText = propertyEdit_.text.substr(lineStart, lineEnd - lineStart);
        const size_t lineCaret = caret - lineStart;
        const float caretX =
            fonts_.MeasurePrefix(lineText, lineCaret, kFaceRegular, inputPx);
        if (caretX - propertyEdit_.scrollX > maxWidth) {
            propertyEdit_.scrollX = caretX - maxWidth;
        } else if (caretX - propertyEdit_.scrollX < 0.0f) {
            propertyEdit_.scrollX = caretX;
        }
        const float lineWidth = fonts_.Measure(lineText, kFaceRegular, inputPx);
        propertyEdit_.scrollX =
            std::clamp(propertyEdit_.scrollX, 0.0f, std::max(0.0f, lineWidth - maxWidth));
        int lineIndex = 0;
        for (size_t i = 0; i < lineStart; ++i) {
            if (propertyEdit_.text[i] == '\n') ++lineIndex;
        }
        int lineCount = 1;
        for (char c : propertyEdit_.text) {
            if (c == '\n') ++lineCount;
        }
        const float visibleHeight = std::max(lineHeight, field.h - topPad * 2.0f);
        const float caretTop = static_cast<float>(lineIndex) * lineHeight;
        if (caretTop - propertyEdit_.scrollY < 0.0f) {
            propertyEdit_.scrollY = caretTop;
        } else if (caretTop + lineHeight - propertyEdit_.scrollY > visibleHeight) {
            propertyEdit_.scrollY = caretTop + lineHeight - visibleHeight;
        }
        const float totalHeight = static_cast<float>(lineCount) * lineHeight;
        propertyEdit_.scrollY = std::clamp(
            propertyEdit_.scrollY, 0.0f, std::max(0.0f, totalHeight - visibleHeight));
        return;
    }
    propertyEdit_.scrollY = 0.0f;
    std::string displayText = propertyEdit_.text;
    for (char& c : displayText) {
        if (c == '\n' || c == '\r') c = ' ';
    }
    const float caretX =
        fonts_.MeasurePrefix(displayText, propertyEdit_.caret, kFaceRegular, inputPx);
    if (caretX - propertyEdit_.scrollX > maxWidth) {
        propertyEdit_.scrollX = caretX - maxWidth;
    } else if (caretX - propertyEdit_.scrollX < 0.0f) {
        propertyEdit_.scrollX = caretX;
    }
    const float textWidth = fonts_.Measure(displayText, kFaceRegular, inputPx);
    propertyEdit_.scrollX =
        std::clamp(propertyEdit_.scrollX, 0.0f, std::max(0.0f, textWidth - maxWidth));
}

size_t EditorWorkspace::ScenePropertyEditCaretFromMouse(float mouseX, float mouseY) const {
    const Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !HasScenePropertyEdit()) {
        return propertyEdit_.caret;
    }
    Rect field;
    float inset = 0.0f;
    const int index = static_cast<int>(propertyEdit_.field);
    if (propertyEdit_.scriptInstance >= 0 || propertyEdit_.scriptInstance == -2) {
        field = ScenePropertyEditFieldRect(*panel);
        inset = S(8.0f);
    } else {
        if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
            return propertyEdit_.caret;
        }
        field = ScenePropertyFieldRect(*panel, propertyEdit_.field, propertyEdit_.rendererIndex);
        inset = S(TextInsetForField(*this, propertyEdit_.field));
    }
    if (field.w <= 1.0f || field.h <= 1.0f) {
        return propertyEdit_.caret;
    }
    const int inputPx = Px(13.0f);
    bool multiline = false;
    if (propertyEdit_.scriptInstance == -2 && propertyEdit_.field == ScenePropertyField::None) {
        const SceneObject* object = panel->scene.doc.FindObject(propertyEdit_.objectId);
        if (object && object->ui.has_value()) {
            multiline = SceneUiFieldIsMultilineText(
                *object->ui, static_cast<SceneUiField>(propertyEdit_.scriptField));
        }
    }
    if (multiline) {
        const float lineHeight = static_cast<float>(inputPx) * 1.35f;
        const float topPad = S(5.0f);
        const float localY = mouseY - field.y - topPad + propertyEdit_.scrollY;
        int lineCount = 1;
        for (char c : propertyEdit_.text) {
            if (c == '\n') ++lineCount;
        }
        const int lineIndex = std::clamp(
            static_cast<int>(std::floor(localY / std::max(1.0f, lineHeight))), 0, lineCount - 1);
        size_t lineStart = 0;
        int currentLine = 0;
        while (currentLine < lineIndex) {
            const size_t newline = propertyEdit_.text.find('\n', lineStart);
            if (newline == std::string::npos) break;
            lineStart = newline + 1;
            ++currentLine;
        }
        const size_t lineEndPos = propertyEdit_.text.find('\n', lineStart);
        const size_t lineEnd =
            lineEndPos == std::string::npos ? propertyEdit_.text.size() : lineEndPos;
        const std::string lineText =
            propertyEdit_.text.substr(lineStart, lineEnd - lineStart);
        const float localX = mouseX - field.x - inset + propertyEdit_.scrollX;
        if (localX <= 0.0f) return lineStart;
        size_t cursor = 0;
        size_t best = 0;
        float bestDistance = localX;
        while (cursor < lineText.size()) {
            const size_t next = Utf8NextIndex(lineText, cursor);
            const float width = fonts_.MeasurePrefix(lineText, next, kFaceRegular, inputPx);
            const float distance = std::fabs(localX - width);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = next;
            }
            cursor = next;
        }
        return lineStart + best;
    }
    const float local = mouseX - field.x - inset + propertyEdit_.scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t cursor = 0;
    size_t best = 0;
    float bestDistance = local;
    while (cursor < propertyEdit_.text.size()) {
        const size_t next = Utf8NextIndex(propertyEdit_.text, cursor);
        const float width =
            fonts_.MeasurePrefix(propertyEdit_.text, next, kFaceRegular, inputPx);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        cursor = next;
    }
    return best;
}

void EditorWorkspace::UpdateScenePropertyEditInput(const UiInput& input) {
    if (!HasScenePropertyEdit()) {
        return;
    }
    Panel* panel = FindPanel(propertyEdit_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        propertyEdit_ = PropertyEditState{};
        return;
    }
    if (propertyEdit_.scriptInstance != -2 && propertyEdit_.scriptInstance < 0) {
        const int index = static_cast<int>(propertyEdit_.field);
        if (index < 0 || index >= static_cast<int>(ScenePropertyField::Count)) {
            propertyEdit_ = PropertyEditState{};
            return;
        }
    }
    if (input.mousePressed || input.mousePressedRight) {
        const Rect field = ScenePropertyEditFieldRect(*panel);
        if (!input.mousePressedRight && field.w > 0.0f && field.h > 0.0f &&
            field.contains(input.mouseX, input.mouseY)) {
            const size_t clicked =
                ScenePropertyEditCaretFromMouse(input.mouseX, input.mouseY);
            if (input.shift) {
                propertyEdit_.caret = clicked;
            } else {
                propertyEdit_.SetCaret(clicked);
            }
            propertyEdit_.blinkStart = time_;
            propertyEdit_.mouseSelecting = true;
            RefreshScenePropertyEditScroll();
            return;
        }
        propertyEdit_.mouseSelecting = false;
        ConfirmScenePropertyEdit(true);
        return;
    }
    if (input.mouseReleased) {
        propertyEdit_.mouseSelecting = false;
    }
    if (propertyEdit_.mouseSelecting && input.mouseDown) {
        propertyEdit_.caret = ScenePropertyEditCaretFromMouse(input.mouseX, input.mouseY);
        propertyEdit_.blinkStart = time_;
        RefreshScenePropertyEditScroll();
    }

    if (MatchesShortcut(input, ShortcutAction::Save)) {
        ConfirmScenePropertyEdit(false);
        if (propertyEdit_.scriptInstance != -2 && propertyEdit_.field == ScenePropertyField::None) {
            if (Panel* target = FindPanel(panel->id)) {
                (void)SaveScenePanel(*target);
            }
        } else {
            RefreshScenePropertyEditScroll();
        }
        return;
    }

    if (input.keys.empty() && input.chars.empty()) {
        RefreshScenePropertyEditScroll();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        propertyEdit_.mouseSelecting = false;
        CancelScenePropertyEdit();
        ClampScenePropertiesScroll(*panel);
        return;
    }
    bool multilineText = false;
    if (propertyEdit_.scriptInstance == -2 && propertyEdit_.field == ScenePropertyField::None) {
        const SceneObject* editObject =
            panel->scene.doc.FindObject(propertyEdit_.objectId);
        if (editObject && editObject->ui.has_value()) {
            multilineText = SceneUiFieldIsMultilineText(
                *editObject->ui, static_cast<SceneUiField>(propertyEdit_.scriptField));
        }
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        propertyEdit_.mouseSelecting = false;
        if (multilineText && !input.ctrl) {
            const size_t start = propertyEdit_.SelectionStart();
            const size_t end = propertyEdit_.SelectionEnd();
            propertyEdit_.text.erase(start, end - start);
            propertyEdit_.text.insert(start, "\n");
            propertyEdit_.caret = start + 1;
            propertyEdit_.anchor = propertyEdit_.caret;
            propertyEdit_.blinkStart = time_;
            propertyEdit_.error.clear();
            const bool ok = ApplyScenePropertyText(*panel, propertyEdit_.text, false);
            (void)ok;
            RefreshScenePropertyEditScroll();
            return;
        }
        ConfirmScenePropertyEdit(false);
        return;
    }

    const std::string beforeText = propertyEdit_.text;
    const size_t beforeCaret = propertyEdit_.caret;
    const size_t beforeAnchor = propertyEdit_.anchor;
    TextEditLimits limits;
    limits.maxCodepoints = propertyEdit_.scriptInstance == -2
                               ? 4096
                               : (propertyEdit_.field == ScenePropertyField::Name ? 120 : 32);
    limits.tabToSpace = false;
    limits.allowNewline = multilineText;
    bool changed = TextEditHandleKeys(propertyEdit_, input, limits);
    changed = TextEditHandleChars(propertyEdit_, input, limits) || changed;
    if (propertyEdit_.text != beforeText || propertyEdit_.caret != beforeCaret ||
        propertyEdit_.anchor != beforeAnchor) {
        propertyEdit_.blinkStart = time_;
    }
    if (changed) {
        propertyEdit_.error.clear();
        if (propertyEdit_.field != ScenePropertyField::Name) {
            (void)ApplyScenePropertyText(*panel, propertyEdit_.text, false);
        }
    }
    RefreshScenePropertyEditScroll();
}

// ---------------------------------------------------------------------------
// Properties drawing
// ---------------------------------------------------------------------------
