std::filesystem::path EditorWorkspace::ExplorerTargetDirectory(const Panel& panel) const {
    const ExplorerState& state = panel.explorer;
    const VisibleRow* selected = SelectedExplorerRow(panel);
    if (!selected) {
        return state.root;
    }
    const std::filesystem::path selectedPath = ExplorerRowPath(panel, *selected);
    if (selected->isDirectory) {
        return selectedPath;
    }
    return selectedPath.parent_path();
}

void EditorWorkspace::RefreshExplorer(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.cache.clear();
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    if (state.root.empty()) {
        state.hasRoot = false;
        state.rootValid = false;
        state.rowsDirty = true;
        RebuildExplorerRows(panel);
        return;
    }
    std::error_code ec;
    state.hasRoot = std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    if (!state.selectedKey.empty() && FindExplorerRow(panel, state.selectedKey) < 0) {
        state.selectedKey.clear();
    }
    ClampExplorerScroll(panel);
}

void EditorWorkspace::RefreshOtherExplorers(int exceptPanelId) {
    for (auto& panel : panels_) {
        if (panel->id != exceptPanelId && panel->type == PanelType::FileExplorer) {
            RefreshExplorer(*panel);
        }
    }
}

void EditorWorkspace::EnsureExplorerRowVisible(Panel& panel, const std::wstring& key) {
    const int row = FindExplorerRow(panel, key);
    if (row <= 0) {
        return;
    }
    ExplorerState& state = panel.explorer;
    const Rect list = ExplorerListRect(panel);
    const float rowHeight = S(kExplorerRowHeight);
    const float top = static_cast<float>(row - 1) * rowHeight;
    const float bottom = top + rowHeight;
    if (top < state.scroll) {
        state.scroll = top;
    } else if (bottom > state.scroll + list.h) {
        state.scroll = bottom - list.h;
    }
    ClampExplorerScroll(panel);
}

void EditorWorkspace::OpenContextMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::FileExplorer) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::Explorer;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    LayoutActionMenu();
}

void EditorWorkspace::OpenSceneContextMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::Scene;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    actionMenu_.contextCollectionId =
        panel.scene.doc.IsCollection(panel.scene.activeCollection)
            ? panel.scene.activeCollection
            : panel.scene.doc.RootCollection();
    LayoutActionMenu();
}

void EditorWorkspace::OpenSceneDropMenu(Panel& panel, float x, float y) {
    DismissActionMenu();
    if (panel.type != PanelType::SceneEditor || panel.scenePath.empty()) {
        return;
    }
    actionMenu_ = ActionMenuState{};
    actionMenu_.open = true;
    actionMenu_.kind = ContextMenuKind::SceneDrop;
    actionMenu_.panelId = panel.id;
    actionMenu_.anchorX = x;
    actionMenu_.anchorY = y;
    LayoutActionMenu();
}

bool EditorWorkspace::TryOpenSceneContextMenu(float x, float y) {
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !SceneBodyRect(*panel).contains(x, y)) {
        return false;
    }
    activePanelId_ = panel->id;
    press_ = PressState{};
    // Like Blender, right-clicking a rendered mesh that is not selected yet
    // makes it the selection so the context-menu actions (平滑着色 / 平直着色)
    // apply to the object under the pointer. Right-clicking empty space or an
    // already selected object keeps the current (possibly multi-object)
    // selection untouched.
    SceneUiState& state = panel->scene;
    if (state.loaded && !state.editMode && !state.materialMode) {
        const int hit = PickSceneObject(*panel, x, y);
        if (hit >= 0 && state.selected.count(hit) == 0) {
            const SceneObject* object = state.doc.FindObject(hit);
            if (object && object->mesh.has_value() && !object->mesh->polygons.empty() &&
                SceneObjectHasEnabledMeshRenderer(*object)) {
                FinalizeSceneViewportSelection(*panel, {hit}, hit);
            }
        }
    }
    OpenSceneContextMenu(*panel, x, y);
    return actionMenu_.open;
}

std::vector<int> EditorWorkspace::SceneCameraObjectIds(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return {};
    }
    std::vector<int> ids;
    for (const SceneObject& object : panel->scene.doc.Objects()) {
        if (object.camera.has_value()) {
            ids.push_back(object.id);
        }
    }
    return ids;
}

int EditorWorkspace::SceneDefaultCameraId(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return -1;
    }
    return panel->scene.doc.DefaultCameraId();
}

std::string EditorWorkspace::SceneDefaultCameraName(int panelId) const {
    const int id = SceneDefaultCameraId(panelId);
    return id >= 0 ? SceneObjectName(panelId, id) : std::string();
}

bool EditorWorkspace::SetSceneDefaultCamera(int panelId, int objectId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return false;
    }
    SceneDocument& doc = panel->scene.doc;
    const SceneObject* object = doc.FindObject(objectId);
    if (!object || !object->camera.has_value()) {
        return false;
    }
    // Choosing the automatic first camera does not change the resolved default
    // and does not need an explicit override or a history entry.
    if (doc.ExplicitDefaultCameraId() < 0 && doc.DefaultCameraId() == objectId) {
        return false;
    }
    bool changed = false;
    if (!doc.SetDefaultCameraId(objectId, &changed) || !changed) {
        return false;
    }
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, "设置默认相机");
    return true;
}

bool EditorWorkspace::SetSelectedSceneObjectsSmoothShading(int panelId, bool smooth) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    SceneUiState& state = panel->scene;
    // Edit Mode and UV 材质 mode are transient element / face modes; Shade
    // Smooth is an Object Mode operation, exactly like in Blender.
    if (state.editMode || state.materialMode) {
        return false;
    }
    std::set<int> targets = state.selected;
    if (state.activeObject >= 0) {
        targets.insert(state.activeObject);
    }
    bool changed = false;
    for (int id : targets) {
        SceneObject* object = state.doc.FindObject(id);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty()) {
            continue;
        }
        if (object->mesh->smoothShading != smooth) {
            object->mesh->smoothShading = smooth;
            changed = true;
        }
    }
    if (!changed) {
        return false;
    }
    CommitSceneHistory(*panel, smooth ? "平滑着色" : "平直着色");
    return true;
}

bool EditorWorkspace::TryOpenContextMenu(float x, float y) {
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const int row = ExplorerRowAt(*panel, x, y);
    if (row < 0) {
        return false;
    }
    ExplorerState& state = panel->explorer;
    const std::wstring clickedKey = state.rows[row].key;
    if (row == 0 || state.selectedKeys.count(clickedKey) == 0) {
        SelectSingleExplorerRow(*panel, row);
    } else {
        state.selectedKey = clickedKey;
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    activePanelId_ = panel->id;
    press_ = PressState{};
    OpenContextMenu(*panel, x, y);
    return actionMenu_.open;
}

void EditorWorkspace::LayoutActionMenu() {
    if (!actionMenu_.open) {
        return;
    }
    Panel* panel = FindPanel(actionMenu_.panelId);
    const bool explorerMenu = actionMenu_.kind == ContextMenuKind::Explorer;
    const bool sceneMenu = !explorerMenu;
    const bool outlinerMenu = actionMenu_.kind == ContextMenuKind::Outliner;
    const bool outlinerParentMenu = actionMenu_.kind == ContextMenuKind::OutlinerParent;
    const bool validPanel =
        panel && (explorerMenu
                      ? panel->type == PanelType::FileExplorer
                      : (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
                         (outlinerMenu || actionMenu_.kind == ContextMenuKind::SceneAdd ||
                                  outlinerParentMenu
                              ? panel->scene.loaded
                              : true)));
    if (!validPanel) {
        DismissActionMenu();
        return;
    }
    const int count = ContextMenuItemCount();
    const float itemHeight = S(32.0f);
    const float padding = S(6.0f);
    const float separator = S(9.0f);
    const float preferredWidth =
        actionMenu_.kind == ContextMenuKind::SceneAdd
            ? 168.0f
            : (outlinerParentMenu ? 232.0f : (outlinerMenu ? 214.0f : 196.0f));
    const float menuWidth =
        std::min(S(preferredWidth), std::max(S(120.0f), width_ - S(12.0f)));
    float menuHeight = padding * 2.0f + itemHeight * static_cast<float>(count);
    for (int i = 0; i < count; ++i) {
        if (ContextMenuHasSeparatorAfter(i)) {
            menuHeight += separator;
        }
    }
    const Rect area = WorkArea();
    float x = actionMenu_.anchorX + S(2.0f);
    if (x + menuWidth > area.right() - S(6.0f)) {
        x = actionMenu_.anchorX - menuWidth - S(2.0f);
    }
    float y = actionMenu_.anchorY + S(2.0f);
    if (y + menuHeight > area.bottom() - S(6.0f)) {
        y = actionMenu_.anchorY - menuHeight - S(2.0f);
    }
    const float minX = area.x + S(6.0f);
    const float maxX = std::max(minX, area.right() - menuWidth - S(6.0f));
    const float minY = area.y + S(4.0f);
    const float maxY = std::max(minY, area.bottom() - menuHeight - S(6.0f));
    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);
    actionMenu_.rect = {x, y, menuWidth, menuHeight};
    float itemY = y + padding;
    for (int i = 0; i < kMaxActionMenuItems; ++i) {
        actionMenu_.items[i] = {};
        actionMenu_.enabled[i] = false;
    }
    for (int i = 0; i < kMaxSubmenuItems; ++i) {
        actionMenu_.submenuItems[i] = {};
        actionMenu_.submenuEnabled[i] = false;
        actionMenu_.childItems[i] = {};
        actionMenu_.childEnabled[i] = false;
    }
    for (int i = 0; i < count; ++i) {
        actionMenu_.items[i] = {x + padding, itemY, menuWidth - padding * 2.0f, itemHeight};
        itemY += itemHeight;
        if (ContextMenuHasSeparatorAfter(i)) {
            itemY += separator;
        }
    }
    const int subCount = ContextMenuSubmenuCount();
    if (actionMenu_.submenuOpen && subCount > 0 && actionMenu_.submenuParentItem >= 0 &&
        actionMenu_.submenuParentItem < count) {
        float desiredSubWidth = S(156.0f);
        for (int i = 0; i < subCount; ++i) {
            desiredSubWidth =
                std::max(desiredSubWidth,
                         fonts_.Measure(ContextMenuSubmenuLabel(i), kFaceRegular, Px(13.0f)) +
                             S(34.0f));
        }
        const float subWidth =
            std::min(desiredSubWidth, std::max(S(100.0f), width_ - S(12.0f)));
        const float subHeight = padding * 2.0f + itemHeight * static_cast<float>(subCount);
        // Flyouts sit flush against the panel they come from, so the first and
        // second level read as one connected surface instead of two floating
        // panels separated by a slit.
        float subX = actionMenu_.rect.right();
        if (subX + subWidth > area.right() - S(6.0f)) {
            subX = actionMenu_.rect.x - subWidth;
        }
        subX = std::clamp(subX, area.x + S(4.0f),
                          std::max(area.x + S(4.0f), area.right() - subWidth - S(6.0f)));
        // Line the submenu's first row up with the parent item's row. The
        // panel frame has its own top padding, so subtract it from the
        // anchor row instead of aligning the two frames.
        float subY = actionMenu_.items[actionMenu_.submenuParentItem].y - padding;
        subY = std::clamp(subY, area.y + S(4.0f),
                          std::max(area.y + S(4.0f), area.bottom() - subHeight - S(6.0f)));
        actionMenu_.submenuRect = {subX, subY, subWidth, subHeight};
        float subItemY = subY + padding;
        for (int i = 0; i < subCount; ++i) {
            actionMenu_.submenuItems[i] = {subX + padding, subItemY,
                                           subWidth - padding * 2.0f, itemHeight};
            actionMenu_.submenuEnabled[i] = true;
            subItemY += itemHeight;
        }
        const int childCount = ContextMenuChildCount();
        if (actionMenu_.childOpen && childCount > 0 &&
            actionMenu_.childParentSubItem >= 0 &&
            actionMenu_.childParentSubItem < subCount) {
            float desiredChildWidth = S(148.0f);
            for (int i = 0; i < childCount; ++i) {
                desiredChildWidth =
                    std::max(desiredChildWidth,
                             fonts_.Measure(ContextMenuChildLabel(i), kFaceRegular, Px(13.0f)) +
                                 S(34.0f));
            }
            const float childWidth =
                std::min(desiredChildWidth, std::max(S(100.0f), width_ - S(12.0f)));
            const float childHeight =
                padding * 2.0f + itemHeight * static_cast<float>(childCount);
            // Keep the third-level flyout on the far side of the submenu
            // from the primary menu. When the submenu had to open to the
            // left, opening the child to the right would draw it on top of
            // the primary menu instead of continuing outward to the left.
            const bool submenuLeftOfPrimary =
                actionMenu_.submenuRect.right() <= actionMenu_.rect.x + S(0.5f);
            float childX = S(0.0f);
            if (submenuLeftOfPrimary) {
                childX = actionMenu_.submenuRect.x - childWidth;
            } else {
                childX = actionMenu_.submenuRect.right();
                if (childX + childWidth > area.right() - S(6.0f)) {
                    childX = actionMenu_.submenuRect.x - childWidth;
                }
            }
            childX = std::clamp(childX, area.x + S(4.0f),
                                std::max(area.x + S(4.0f),
                                         area.right() - childWidth - S(6.0f)));
            float childY =
                actionMenu_.submenuItems[actionMenu_.childParentSubItem].y - padding;
            childY = std::clamp(childY, area.y + S(4.0f),
                                std::max(area.y + S(4.0f),
                                         area.bottom() - childHeight - S(6.0f)));
            actionMenu_.childRect = {childX, childY, childWidth, childHeight};
            float childItemY = childY + padding;
            for (int i = 0; i < childCount; ++i) {
                actionMenu_.childItems[i] = {childX + padding, childItemY,
                                             childWidth - padding * 2.0f, itemHeight};
                actionMenu_.childEnabled[i] = true;
                childItemY += itemHeight;
            }
        } else {
            actionMenu_.childRect = {};
        }
    } else {
        actionMenu_.submenuRect = {};
        actionMenu_.childRect = {};
    }
    if (outlinerMenu) {
        SceneUiState& state = panel->scene;
        const bool canEdit = OutlinerCanEditSelection(*panel);
        actionMenu_.enabled[static_cast<int>(OutlinerAction::AddObject)] = true;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::NewCollection)] = true;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::SetChildObject)] =
            !actionMenu_.parentChildIds.empty() && actionMenu_.parentTargetId >= 0;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Copy)] = canEdit;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Cut)] = canEdit;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Paste)] =
            !outlinerClipboard_.Empty();
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Rename)] =
            OutlinerRenameTarget(*panel) >= 0;
        actionMenu_.enabled[static_cast<int>(OutlinerAction::Delete)] = canEdit;
        (void)state;
        return;
    }
    if (sceneMenu) {
        if (outlinerParentMenu) {
            for (int i = 0; i < count; ++i) {
                actionMenu_.enabled[i] = !actionMenu_.parentChildIds.empty() &&
                                         actionMenu_.parentTargetId >= 0;
            }
            return;
        }
        for (int i = 0; i < count; ++i) {
            actionMenu_.enabled[i] = true;
        }
        if (actionMenu_.kind == ContextMenuKind::Scene) {
            // Unavailable shade actions are omitted from the menu entirely
            // (ContextMenuItemCount / ContextMenuLabel), so every visible
            // entry is enabled.
            for (int i = 0; i < count; ++i) {
                actionMenu_.enabled[i] = true;
            }
        }
        return;
    }
    const VisibleRow* selected = SelectedExplorerRow(*panel);
    const std::vector<std::filesystem::path> selectedPaths = SelectedExplorerPaths(*panel);
    const bool canEdit = !selectedPaths.empty();
    const bool canRename = SelectedExplorerRows(*panel).size() == 1 && selected &&
                           !selected->root;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::NewFile)] = panel->explorer.rootValid;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::NewFolder)] = panel->explorer.rootValid;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Copy)] = canEdit;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Cut)] = canEdit;
    bool canPaste = false;
    if (!clipboardPaths_.empty() && panel->explorer.rootValid) {
        const std::filesystem::path targetDirectory = ExplorerTargetDirectory(*panel);
        for (const std::filesystem::path& source : clipboardPaths_) {
            if (CanPastePathInto(source, targetDirectory, clipboardCut_)) {
                canPaste = true;
                break;
            }
        }
    }
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Paste)] = canPaste;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Rename)] = canRename;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Delete)] = canEdit;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::Refresh)] = true;
    actionMenu_.enabled[static_cast<int>(ExplorerAction::EditRoot)] =
        panel->explorer.rootValid && selected && selected->root;
}

void EditorWorkspace::UpdateActionMenuInput(const UiInput& input) {
    Panel* panel = FindPanel(actionMenu_.panelId);
    if (!panel) {
        DismissActionMenu();
        return;
    }
    LayoutActionMenu();
    if (!actionMenu_.open) {
        return;
    }
    // Keyboard shortcuts keep working while their context menu is still on
    // screen (for example pressing Ctrl+Alt+M right after opening the
    // outliner menu instead of clicking the entry).
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        if (MatchesShortcut(input, ShortcutAction::OutlinerNewCollection)) {
            Panel* target = panel;
            const int targetCollection = actionMenu_.contextCollectionId;
            DismissActionMenu();
            if (target) {
                (void)AddOutlinerNewCollection(*target, targetCollection);
            }
            return;
        }
        if (MatchesShortcut(input, ShortcutAction::OutlinerAddObject)) {
            Panel* target = panel;
            const float x = mouseX_;
            const float y = mouseY_;
            DismissActionMenu();
            if (target) {
                OpenOutlinerObjectMenu(*target, x, y);
            }
            return;
        }
    } else if (actionMenu_.kind == ContextMenuKind::Explorer) {
        if (MatchesShortcut(input, ShortcutAction::ExplorerNewFile) ||
            MatchesShortcut(input, ShortcutAction::ExplorerNewFolder)) {
            const bool newFile = MatchesShortcut(input, ShortcutAction::ExplorerNewFile);
            Panel* target = panel;
            DismissActionMenu();
            if (target) {
                (void)StartExplorerAction(*target, newFile ? ExplorerAction::NewFile
                                                           : ExplorerAction::NewFolder);
            }
            return;
        }
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        DismissActionMenu();
        return;
    }
    const float mx = input.mouseX;
    const float my = input.mouseY;
    auto inside = [&](const Rect& rect) {
        return rect.w > 0.0f && rect.h > 0.0f && rect.contains(mx, my);
    };
    const bool hasSubmenus = actionMenu_.kind == ContextMenuKind::Scene ||
                             actionMenu_.kind == ContextMenuKind::SceneAdd ||
                             actionMenu_.kind == ContextMenuKind::Outliner;
    if (hasSubmenus) {
        int desiredParent = -1;
        for (int i = 0; i < ContextMenuItemCount(); ++i) {
            if (ContextMenuItemHasSubmenu(i) && inside(actionMenu_.items[i])) {
                desiredParent = i;
                break;
            }
        }
        if (actionMenu_.submenuOpen && actionMenu_.submenuParentItem >= 0 &&
            actionMenu_.submenuParentItem < ContextMenuItemCount()) {
            const Rect anchor = actionMenu_.items[actionMenu_.submenuParentItem];
            const Rect submenu = actionMenu_.submenuRect;
            const bool overSub = inside(submenu);
            // Corridor between the hovered primary row and the submenu.
            // The submenu may open on either side of the primary menu, so
            // the bridge has to start at the submenu's real edge instead of
            // assuming it is always on the right. Otherwise the gap between
            // a left-hand submenu and the primary menu belongs to neither
            // rect, and the submenu closes just before the pointer reaches it.
            bool overBridge = false;
            if (submenu.w > 0.0f && submenu.h > 0.0f && anchor.w > 0.0f) {
                const float yMin = std::min(anchor.y, submenu.y) - S(4.0f);
                const float yMax =
                    std::max(anchor.bottom(), submenu.bottom()) + S(4.0f);
                if (submenu.x >= anchor.right() - S(1.0f)) {
                    overBridge = mx >= anchor.right() - S(6.0f) &&
                                 mx <= submenu.x + S(2.0f) &&
                                 my >= yMin && my <= yMax;
                } else if (submenu.right() <= anchor.x + S(1.0f)) {
                    overBridge = mx >= submenu.right() - S(2.0f) &&
                                 mx <= anchor.x + S(6.0f) &&
                                 my >= yMin && my <= yMax;
                }
            }
            const bool overChild =
                actionMenu_.childOpen && inside(actionMenu_.childRect);
            if (overSub || overBridge || overChild) {
                desiredParent = actionMenu_.submenuParentItem;
            }
        }
        if (desiredParent >= 0) {
            if (!actionMenu_.submenuOpen ||
                actionMenu_.submenuParentItem != desiredParent) {
                actionMenu_.submenuOpen = true;
                actionMenu_.submenuParentItem = desiredParent;
                actionMenu_.pressedSubmenuItem = -1;
                actionMenu_.childOpen = false;
                actionMenu_.childParentSubItem = -1;
                actionMenu_.pressedChildItem = -1;
                LayoutActionMenu();
            }
        } else if (actionMenu_.submenuOpen) {
            actionMenu_.submenuOpen = false;
            actionMenu_.submenuParentItem = -1;
            actionMenu_.pressedSubmenuItem = -1;
            actionMenu_.childOpen = false;
            actionMenu_.childParentSubItem = -1;
            actionMenu_.pressedChildItem = -1;
            LayoutActionMenu();
        }
        // Third level: the four light types under the 光源 category entry of
        // the object chooser.
        if (actionMenu_.submenuOpen && ContextMenuSubmenuCount() > 0) {
            int desiredChildParent = -1;
            if (actionMenu_.childOpen && actionMenu_.childParentSubItem >= 0 &&
                actionMenu_.childParentSubItem < ContextMenuSubmenuCount()) {
                const Rect anchor = actionMenu_.submenuItems[actionMenu_.childParentSubItem];
                const bool overChild = inside(actionMenu_.childRect);
                const bool verticalOverlap =
                    my >= std::min(anchor.y, actionMenu_.childRect.y) - S(4.0f) &&
                    my <= std::max(anchor.bottom(), actionMenu_.childRect.bottom()) + S(4.0f);
                const bool horizontalBridge =
                    actionMenu_.childRect.x >= actionMenu_.submenuRect.right() - S(1.0f)
                        ? (mx >= actionMenu_.submenuRect.right() - S(6.0f) &&
                           mx <= actionMenu_.childRect.x + S(2.0f))
                        : (mx <= actionMenu_.submenuRect.x + S(6.0f) &&
                           mx >= actionMenu_.childRect.right() - S(2.0f));
                if (overChild || (verticalOverlap && horizontalBridge)) {
                    desiredChildParent = actionMenu_.childParentSubItem;
                }
            }
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (ContextMenuSubmenuItemHasChild(i) && inside(actionMenu_.submenuItems[i])) {
                    desiredChildParent = i;
                    break;
                }
            }
            if (desiredChildParent >= 0) {
                if (!actionMenu_.childOpen ||
                    actionMenu_.childParentSubItem != desiredChildParent) {
                    actionMenu_.childOpen = true;
                    actionMenu_.childParentSubItem = desiredChildParent;
                    actionMenu_.pressedChildItem = -1;
                    LayoutActionMenu();
                }
            } else if (actionMenu_.childOpen) {
                actionMenu_.childOpen = false;
                actionMenu_.childParentSubItem = -1;
                actionMenu_.pressedChildItem = -1;
                LayoutActionMenu();
            }
        } else if (actionMenu_.childOpen) {
            actionMenu_.childOpen = false;
            actionMenu_.childParentSubItem = -1;
            actionMenu_.pressedChildItem = -1;
            LayoutActionMenu();
        }
    }
    if (input.mousePressed) {
        const bool inPrimary = inside(actionMenu_.rect);
        const bool inSubmenu = actionMenu_.submenuOpen && inside(actionMenu_.submenuRect);
        const bool inChild = actionMenu_.childOpen && inside(actionMenu_.childRect);
        actionMenu_.dismissPressed = !inPrimary && !inSubmenu && !inChild;
        actionMenu_.pressedItem = -1;
        actionMenu_.pressedSubmenuItem = -1;
        actionMenu_.pressedChildItem = -1;
        if (inChild) {
            for (int i = 0; i < ContextMenuChildCount(); ++i) {
                if (inside(actionMenu_.childItems[i])) {
                    actionMenu_.pressedChildItem = i;
                    break;
                }
            }
        } else if (inSubmenu) {
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (inside(actionMenu_.submenuItems[i])) {
                    if (ContextMenuSubmenuItemHasChild(i)) {
                        // Clicking 光源 opens its right-hand light flyout.
                        actionMenu_.childOpen = true;
                        actionMenu_.childParentSubItem = i;
                        actionMenu_.pressedChildItem = -1;
                        LayoutActionMenu();
                    } else {
                        actionMenu_.pressedSubmenuItem = i;
                    }
                    break;
                }
            }
        } else if (inPrimary) {
            for (int i = 0; i < ContextMenuItemCount(); ++i) {
                if (inside(actionMenu_.items[i])) {
                    if (ContextMenuItemHasSubmenu(i)) {
                        // Clicking a submenu entry opens its right-hand flyout.
                        actionMenu_.submenuOpen = true;
                        actionMenu_.submenuParentItem = i;
                        actionMenu_.pressedSubmenuItem = -1;
                        actionMenu_.childOpen = false;
                        actionMenu_.childParentSubItem = -1;
                        actionMenu_.pressedChildItem = -1;
                        LayoutActionMenu();
                    } else {
                        actionMenu_.pressedItem = i;
                    }
                    break;
                }
            }
        }
    }
    if (input.mouseReleased) {
        const bool dismissPressed = actionMenu_.dismissPressed;
        const int pressedItem = actionMenu_.pressedItem;
        const int pressedSubmenuItem = actionMenu_.pressedSubmenuItem;
        const int pressedChildItem = actionMenu_.pressedChildItem;
        actionMenu_.dismissPressed = false;
        actionMenu_.pressedItem = -1;
        actionMenu_.pressedSubmenuItem = -1;
        actionMenu_.pressedChildItem = -1;
        const bool inPrimary = inside(actionMenu_.rect);
        const bool inSubmenu = actionMenu_.submenuOpen && inside(actionMenu_.submenuRect);
        const bool inChild = actionMenu_.childOpen && inside(actionMenu_.childRect);
        if (dismissPressed && !inPrimary && !inSubmenu && !inChild) {
            DismissActionMenu();
            return;
        }
        if (pressedChildItem >= 0 && pressedChildItem < ContextMenuChildCount() &&
            actionMenu_.childItems[pressedChildItem].contains(mx, my) &&
            actionMenu_.childEnabled[pressedChildItem]) {
            // Child menu entries: 光源 lists the four lights (choices 1..4),
            // 形状 lists 正方体 (choice 5) and 球体 (choice 6).
            const int choice =
                actionMenu_.childParentSubItem == 2
                    ? (pressedChildItem == 0 ? 5 : (pressedChildItem == 1 ? 6 : -1))
                    : 1 + pressedChildItem;
            const int targetCollection = actionMenu_.contextCollectionId;
            Panel* targetPanel = FindPanel(actionMenu_.panelId);
            DismissActionMenu();
            if (targetPanel && choice >= 0) {
                ExecuteSceneAdd(*targetPanel, targetCollection, choice);
            }
            return;
        }
        if (pressedSubmenuItem >= 0 && pressedSubmenuItem < ContextMenuSubmenuCount() &&
            actionMenu_.submenuItems[pressedSubmenuItem].contains(mx, my) &&
            actionMenu_.submenuEnabled[pressedSubmenuItem]) {
            const ContextMenuKind kind = actionMenu_.kind;
            const int parentItem = actionMenu_.submenuParentItem;
            if (kind == ContextMenuKind::SceneAdd) {
                // Ctrl+Alt+N opens the object chooser: 光源 directly lists the
                // four lights and 形状 directly lists 正方体 / 球体.
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                int choice = -1;
                if (parentItem == 1) {
                    choice = pressedSubmenuItem >= 0 && pressedSubmenuItem < 4
                                 ? 1 + pressedSubmenuItem
                                 : -1;
                } else if (parentItem == 2) {
                    choice = pressedSubmenuItem == 0
                                 ? 5
                                 : (pressedSubmenuItem == 1 ? 6 : -1);
                }
                DismissActionMenu();
                if (targetPanel && choice >= 0) {
                    ExecuteSceneAdd(*targetPanel, targetCollection, choice);
                }
            } else if (kind == ContextMenuKind::Scene ||
                       (kind == ContextMenuKind::Outliner &&
                        parentItem == static_cast<int>(OutlinerAction::AddObject))) {
                // Object chooser submenu: entry 0 is 空物体 and entry 3 is the
                // ungrouped 相机. Entries 1 (光源) and 2 (形状) are handled by
                // the child flyout above.
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel && (pressedSubmenuItem == 0 || pressedSubmenuItem == 3)) {
                    ExecuteSceneAdd(*targetPanel, targetCollection,
                                    pressedSubmenuItem == 0 ? 0 : 7);
                }
            } else if ((kind == ContextMenuKind::Outliner &&
                        parentItem == static_cast<int>(OutlinerAction::SetChildObject)) ||
                       kind == ContextMenuKind::OutlinerParent) {
                const SceneParentMode mode = static_cast<SceneParentMode>(pressedSubmenuItem);
                const int parentId = actionMenu_.parentTargetId;
                const std::vector<int> childIds = actionMenu_.parentChildIds;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    (void)ApplyOutlinerParentMode(*targetPanel, parentId, childIds, mode);
                }
            }
            return;
        }
        switch (actionMenu_.kind) {
        case ContextMenuKind::Scene: {
            const int count = ContextMenuItemCount();
            bool canSmooth = false;
            bool canFlatten = false;
            SceneContextShadeState(canSmooth, canFlatten);
            if (pressedItem >= 1 && pressedItem < count &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                if (pressedItem == count - 1) {
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    if (onOpenSceneSettings) {
                        onOpenSceneSettings(targetPanel);
                    }
                    return;
                }
                if (pressedItem >= 3) {
                    const bool smooth = canSmooth && pressedItem == 3;
                    const int targetPanel = actionMenu_.panelId;
                    DismissActionMenu();
                    if (Panel* target = FindPanel(targetPanel)) {
                        (void)SetSelectedSceneObjectsSmoothShading(target->id, smooth);
                    }
                    return;
                }
                // "追加" and "关联" remain placeholders.
                DismissActionMenu();
            }
            return;
        }
        case ContextMenuKind::SceneAdd: {
            if ((pressedItem == 0 || pressedItem == 3) && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const int targetCollection = actionMenu_.contextCollectionId;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    ExecuteSceneAdd(*targetPanel, targetCollection, pressedItem == 0 ? 0 : 7);
                }
            }
            return;
        }
        case ContextMenuKind::Outliner: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const OutlinerAction action = static_cast<OutlinerAction>(pressedItem);
                DismissActionMenu();
                if (Panel* targetPanel = FindPanel(panel->id)) {
                    ExecuteOutlinerAction(*targetPanel, action);
                }
            }
            return;
        }
        case ContextMenuKind::OutlinerParent: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                const SceneParentMode mode = static_cast<SceneParentMode>(pressedItem);
                const int parentId = actionMenu_.parentTargetId;
                const std::vector<int> childIds = actionMenu_.parentChildIds;
                Panel* targetPanel = FindPanel(actionMenu_.panelId);
                DismissActionMenu();
                if (targetPanel) {
                    (void)ApplyOutlinerParentMode(*targetPanel, parentId, childIds, mode);
                }
            }
            return;
        }
        case ContextMenuKind::SceneDrop: {
            if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
                actionMenu_.items[pressedItem].contains(mx, my) &&
                actionMenu_.enabled[pressedItem]) {
                DismissActionMenu();
            }
            return;
        }
        case ContextMenuKind::Explorer:
            break;
        }
        if (pressedItem >= 0 && pressedItem < ContextMenuItemCount() &&
            actionMenu_.items[pressedItem].contains(mx, my) &&
            actionMenu_.enabled[pressedItem]) {
            const ExplorerAction action = static_cast<ExplorerAction>(pressedItem);
            DismissActionMenu();
            ExecuteExplorerAction(*panel, action);
        }
    }
}

void EditorWorkspace::ExecuteExplorerAction(Panel& panel, ExplorerAction action) {
    if (panel.type != PanelType::FileExplorer) {
        return;
    }
    if (action == ExplorerAction::Refresh) {
        RefreshExplorer(panel);
        return;
    }
    if (action == ExplorerAction::Copy || action == ExplorerAction::Cut) {
        CopyOrCutExplorerSelection(panel, action == ExplorerAction::Cut);
        return;
    }
    if (action == ExplorerAction::Paste) {
        PasteExplorerClipboard(panel);
        return;
    }
    StartExplorerAction(panel, action);
}

bool EditorWorkspace::StartExplorerAction(Panel& panel, ExplorerAction action) {
    switch (action) {
    case ExplorerAction::NewFile:
        return StartInlineNewEntry(panel, InlineEditKind::NewFile);
    case ExplorerAction::NewFolder:
        return StartInlineNewEntry(panel, InlineEditKind::NewFolder);
    case ExplorerAction::Rename:
        return StartInlineRename(panel);
    case ExplorerAction::Delete:
        DeleteExplorerSelection(panel, false);
        return true;
    case ExplorerAction::Copy:
    case ExplorerAction::Cut:
    case ExplorerAction::Paste:
    case ExplorerAction::Refresh:
        break;
    case ExplorerAction::EditRoot:
        return StartInlineRootEdit(panel);
    case ExplorerAction::Count:
        break;
    }
    return false;
}

int EditorWorkspace::InlineEditRowIndex(const Panel& panel) const {
    if (inlineEdit_.kind == InlineEditKind::None || inlineEdit_.panelId != panel.id ||
        panel.type != PanelType::FileExplorer) {
        return -1;
    }
    const auto& rows = panel.explorer.rows;
    if (inlineEdit_.kind == InlineEditKind::EditRoot) {
        return panel.explorer.rootValid && !rows.empty() ? 0 : -1;
    }
    if (inlineEdit_.kind == InlineEditKind::NewFile ||
        inlineEdit_.kind == InlineEditKind::NewFolder) {
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            if (rows[i].pendingCreate) {
                return i;
            }
        }
        return -1;
    }
    const std::wstring key = inlineEdit_.targetPath.wstring();
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (!rows[i].pendingCreate && rows[i].key == key) {
            return i;
        }
    }
    return -1;
}

Rect EditorWorkspace::ExplorerInlineEditRect(const Panel& panel, int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(panel.explorer.rows.size())) {
        return {};
    }
    const VisibleRow& row = panel.explorer.rows[rowIndex];
    const Rect rowRect = ExplorerRowRect(panel.id, rowIndex);
    const float indentX = rowRect.x + S(kExplorerBaseIndent) +
                          static_cast<float>(row.depth) * S(kExplorerIndent);
    const float iconX = indentX + S(18.0f);
    const float textX = iconX + S(16.0f) + S(7.0f);
    const float fieldX = textX - S(4.0f);
    float fieldRight = rowRect.right() - S(8.0f);
    if (row.root && panel.closeRect.w > 0.0f) {
        fieldRight = std::min(fieldRight, panel.closeRect.x - S(8.0f));
    }
    const float fieldWidth = std::max(0.0f, fieldRight - fieldX);
    return {fieldX, rowRect.y + S(2.0f), fieldWidth, std::max(0.0f, rowRect.h - S(4.0f))};
}

Rect EditorWorkspace::InlineEditRect() const {
    const Panel* panel = FindPanel(inlineEdit_.panelId);
    if (!panel) {
        return {};
    }
    if (inlineEdit_.kind == InlineEditKind::SceneRename &&
        panel->type == PanelType::SceneEditor) {
        const int row = OutlinerInlineRowIndex(*panel);
        if (row < 0) {
            return {};
        }
        return OutlinerInlineEditRect(*panel, row);
    }
    if (panel->type != PanelType::FileExplorer) {
        return {};
    }
    const int row = InlineEditRowIndex(*panel);
    if (row < 0) {
        return {};
    }
    return ExplorerInlineEditRect(*panel, row);
}

void EditorWorkspace::ClearInlineEdit() { inlineEdit_ = InlineEditState{}; }

void EditorWorkspace::CancelInlineEdit() {
    const int panelId = inlineEdit_.panelId;
    const bool hadPendingRow = inlineEdit_.kind == InlineEditKind::NewFile ||
                               inlineEdit_.kind == InlineEditKind::NewFolder;
    ClearInlineEdit();
    if (hadPendingRow) {
        Panel* panel = FindPanel(panelId);
        if (panel && panel->type == PanelType::FileExplorer) {
            panel->explorer.rowsDirty = true;
            RebuildExplorerRows(*panel);
            ClampExplorerScroll(*panel);
        }
    }
}

bool EditorWorkspace::StartInlineNewEntry(Panel& panel, InlineEditKind kind) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid) {
        return false;
    }
    const std::filesystem::path targetDirectory = ExplorerTargetDirectory(panel);
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = kind;
    inlineEdit_.panelId = panel.id;
    inlineEdit_.targetPath = targetDirectory;
    inlineEdit_.text.clear();
    inlineEdit_.SetCaret(0);
    inlineEdit_.scrollX = 0.0f;
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;

    state.expanded.insert(targetDirectory.wstring());
    EnsureDirectoryLoaded(state, targetDirectory);
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    const int row = InlineEditRowIndex(panel);
    if (row < 0) {
        ClearInlineEdit();
        return false;
    }
    EnsureExplorerRowVisible(panel, state.rows[row].key);
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    return true;
}

bool EditorWorkspace::StartInlineRename(Panel& panel) {
    const VisibleRow* selected = SelectedExplorerRow(panel);
    if (!selected || selected->root) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = InlineEditKind::Rename;
    inlineEdit_.panelId = panel.id;
    inlineEdit_.targetPath = ExplorerRowPath(panel, *selected);
    inlineEdit_.text = selected->name;
    inlineEdit_.SelectAll();
    inlineEdit_.scrollX = 0.0f;
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    EnsureExplorerRowVisible(panel, selected->key);
    return true;
}

bool EditorWorkspace::StartInlineRootEdit(Panel& panel) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || state.root.empty()) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = InlineEditKind::EditRoot;
    inlineEdit_.panelId = panel.id;
    inlineEdit_.targetPath = state.root;
    std::string text;
    if (!projectRoot_.empty() &&
        PathIsInsideOrEqualIgnoringCase(state.root, projectRoot_)) {
        // Show the same project-qualified name as the explorer root row
        // (for example "MyProject\src") while editing.
        text = ExplorerRootDisplayName(state.root, projectRoot_);
    }
    if (text.empty()) {
        text = platform::PathToUtf8(state.root);
    }
    inlineEdit_.text = std::move(text);
    inlineEdit_.SelectAll();
    inlineEdit_.scrollX = 0.0f;
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    return true;
}

void EditorWorkspace::SetExplorerRoot(Panel& panel, const std::filesystem::path& root) {
    const std::filesystem::path normalized = NormalizeRoot(root);
    ExplorerState& state = panel.explorer;
    state = ExplorerState{};
    state.root = normalized;
    state.rootKey = state.root.wstring();
    state.rootName = ExplorerRootDisplayName(state.root, projectRoot_);
    std::error_code ec;
    state.hasRoot = !state.root.empty() && std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    if (state.rootValid) {
        state.expanded.insert(state.rootKey);
        EnsureDirectoryLoaded(state, state.root);
    }
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    ClampExplorerScroll(panel);
}

std::vector<std::filesystem::path> EditorWorkspace::PermanentlyDeletePaths(
    Panel& panel, const std::vector<std::filesystem::path>& targets) {
    std::vector<std::filesystem::path> failed;
    for (const std::filesystem::path& target : targets) {
        if (target.empty() || PathIsSame(target, panel.explorer.root)) {
            continue;
        }
        std::error_code ec;
        if (std::filesystem::exists(target, ec)) {
            const bool isDirectory = std::filesystem::is_directory(target, ec);
            if (isDirectory) {
                std::filesystem::remove_all(target, ec);
            } else {
                std::filesystem::remove(target, ec);
            }
            if (ec) {
                LogWarn("Failed to permanently delete '%s': %s",
                        platform::PathToUtf8(target).c_str(), ec.message().c_str());
                failed.push_back(target);
                continue;
            }
        }
        FinishDelete(panel, target);
    }
    return failed;
}

void EditorWorkspace::DeleteExplorerSelection(Panel& panel, bool permanent) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid) {
        return;
    }
    const std::vector<std::filesystem::path> targets = SelectedExplorerPaths(panel);
    if (targets.empty() || targets.front().empty()) {
        return;
    }
    if (permanent) {
        if (!skipPermanentDeleteWarning_) {
            StartPermanentDeleteModal(panel, targets);
            return;
        }
        (void)PermanentlyDeletePaths(panel, targets);
        return;
    }
    std::vector<std::filesystem::path> recycled;
    for (const std::filesystem::path& target : targets) {
        if (target.empty() || PathIsSame(target, state.root)) {
            continue;
        }
        std::error_code existsEc;
        if (std::filesystem::exists(target, existsEc)) {
            const bool moved = recycleBinHandler_ ? recycleBinHandler_(target)
                                                   : platform::MoveToRecycleBin(target);
            if (!moved) {
                LogWarn("Failed to move '%s' to the Recycle Bin",
                        platform::PathToUtf8(target).c_str());
                continue;
            }
        }
        recycled.push_back(target);
    }
    for (const std::filesystem::path& target : recycled) {
        FinishDelete(panel, target);
    }
}

void EditorWorkspace::StartPermanentDeleteModal(
    Panel& panel, const std::vector<std::filesystem::path>& targets) {
    if (targets.empty() || targets.front().empty()) {
        return;
    }
    ModalState modal;
    modal.kind = ModalKind::PermanentDeleteConfirm;
    modal.panelId = panel.id;
    modal.targetPaths = targets;
    modal.title = "永久删除";
    if (targets.size() == 1) {
        const VisibleRow* selected = SelectedExplorerRow(panel);
        if (selected && !selected->root) {
            modal.description =
                selected->isDirectory
                    ? "确定要永久删除文件夹 “" + selected->name + "” 及其中的所有内容吗？"
                    : "确定要永久删除文件 “" + selected->name + "” 吗？";
        } else {
            const std::string name = platform::PathToUtf8(targets.front().filename());
            std::error_code ec;
            const bool isDirectory = std::filesystem::is_directory(targets.front(), ec);
            modal.description =
                isDirectory
                    ? "确定要永久删除文件夹 “" + name + "” 及其中的所有内容吗？"
                    : "确定要永久删除文件 “" + name + "” 吗？";
        }
    } else {
        modal.description =
            "确定要永久删除选中的 " + std::to_string(targets.size()) + " 个项目吗？";
    }
    modal.detail = "此操作无法撤销。";
    modal.confirmLabel = "永久删除";
    modal.danger = true;
    modal_ = std::move(modal);
    modalPressed_ = ModalButton::None;
    LayoutModal();
}

void EditorWorkspace::CloseModal() {
    modal_ = ModalState{};
    modalPressed_ = ModalButton::None;
}

void EditorWorkspace::LayoutModal() {
    if (modal_.kind == ModalKind::None) {
        return;
    }
    const Rect area = WorkArea();
    const float dialogWidth = std::min(S(modal_.kind == ModalKind::UnsavedSceneChanges ||
                                                modal_.kind == ModalKind::UnsavedCodeChanges
                                            ? 480.0f
                                            : 440.0f),
                                       std::max(S(260.0f), area.w - S(24.0f)));
    const float dialogHeight =
        std::min(S(196.0f), std::max(S(176.0f), area.h - S(16.0f)));
    modal_.dialogRect = {area.x + (area.w - dialogWidth) * 0.5f,
                         area.y + std::max(S(8.0f), (area.h - dialogHeight) * 0.5f),
                         dialogWidth, dialogHeight};
    const Rect& dialog = modal_.dialogRect;
    const float padding = S(20.0f);
    modal_.titleRect = {dialog.x + padding, dialog.y + S(16.0f), dialog.w - padding * 2.0f,
                        S(24.0f)};
    modal_.descRect = {dialog.x + padding, modal_.titleRect.bottom() + S(2.0f),
                       dialog.w - padding * 2.0f, S(24.0f)};
    modal_.errorRect = {dialog.x + padding, modal_.descRect.bottom() + S(2.0f),
                        dialog.w - padding * 2.0f, S(18.0f)};
    modal_.checkboxRect = {dialog.x + padding, modal_.errorRect.bottom() + S(6.0f),
                           S(200.0f), S(24.0f)};
    const float buttonHeight = S(32.0f);
    const float buttonY = dialog.bottom() - padding - buttonHeight;
    const float confirmWidth = S(96.0f);
    const float cancelWidth = S(72.0f);
    const float gap = S(10.0f);
    modal_.confirmRect = {dialog.right() - padding - confirmWidth, buttonY, confirmWidth,
                          buttonHeight};
    modal_.discardRect = {};
    if (modal_.kind == ModalKind::UnsavedSceneChanges ||
        modal_.kind == ModalKind::UnsavedCodeChanges) {
        const float discardWidth = S(88.0f);
        modal_.discardRect = {modal_.confirmRect.x - gap - discardWidth, buttonY, discardWidth,
                              buttonHeight};
        modal_.cancelRect = {modal_.discardRect.x - gap - cancelWidth, buttonY, cancelWidth,
                             buttonHeight};
    } else {
        modal_.cancelRect = {modal_.confirmRect.x - gap - cancelWidth, buttonY, cancelWidth,
                             buttonHeight};
    }
}

void EditorWorkspace::UpdateModalInput(const UiInput& input) {
    LayoutModal();
    const bool unsavedPrompt = modal_.kind == ModalKind::UnsavedSceneChanges ||
                               modal_.kind == ModalKind::UnsavedCodeChanges;
    if (input.mousePressed) {
        if (modal_.confirmRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Confirm;
        } else if (modal_.cancelRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Cancel;
        } else if (unsavedPrompt && modal_.discardRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Discard;
        } else if (!unsavedPrompt &&
                   modal_.checkboxRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Checkbox;
        } else if (!modal_.dialogRect.contains(input.mouseX, input.mouseY)) {
            modalPressed_ = ModalButton::Outside;
        } else {
            modalPressed_ = ModalButton::None;
        }
    }
    if (input.mouseReleased) {
        const ModalButton pressed = modalPressed_;
        modalPressed_ = ModalButton::None;
        if (pressed == ModalButton::Confirm &&
            modal_.confirmRect.contains(input.mouseX, input.mouseY)) {
            ConfirmModal();
            return;
        }
        if (pressed == ModalButton::Cancel &&
            modal_.cancelRect.contains(input.mouseX, input.mouseY)) {
            CloseModal();
            return;
        }
        if (pressed == ModalButton::Discard &&
            modal_.discardRect.contains(input.mouseX, input.mouseY)) {
            DiscardModal();
            return;
        }
        if (pressed == ModalButton::Checkbox &&
            !unsavedPrompt &&
            modal_.checkboxRect.contains(input.mouseX, input.mouseY)) {
            modal_.skipChecked = !modal_.skipChecked;
            return;
        }
        if (pressed == ModalButton::Outside &&
            !modal_.dialogRect.contains(input.mouseX, input.mouseY)) {
            CloseModal();
            return;
        }
    }
    if (input.keys.empty() && input.chars.empty()) {
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CloseModal();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        ConfirmModal();
        return;
    }
    if (!unsavedPrompt && ContainsKey(input, GLFW_KEY_SPACE)) {
        modal_.skipChecked = !modal_.skipChecked;
        return;
    }
}

void EditorWorkspace::ConfirmModal() {
    if (modal_.kind == ModalKind::UnsavedCodeChanges) {
        const bool exitRequest = modal_.panelId < 0;
        const int panelId = modal_.panelId;
        const int tabIndex = modal_.codeTabIndex;
        bool allSaved = true;
        if (exitRequest) {
            for (auto& panel : panels_) {
                if (panel->type == PanelType::CodeEditor && panel->code &&
                    !SaveCodePanelTabs(*panel)) {
                    allSaved = false;
                }
            }
        } else if (Panel* target = FindPanel(panelId)) {
            if (target->type != PanelType::CodeEditor || !target->code) {
                CloseModal();
                return;
            }
            allSaved = SaveCodePanelTabs(*target, tabIndex >= 0 ? tabIndex : -1);
        }
        if (!allSaved) {
            modal_.error = "保存失败（请检查文件是否可写）";
            LayoutModal();
            return;
        }
        CloseModal();
        if (exitRequest) {
            PersistSceneEditorCamerasOnExit();
            exitApproved_ = true;
            return;
        }
        if (Panel* target = FindPanel(panelId)) {
            if (target->type == PanelType::CodeEditor && target->code) {
                if (tabIndex >= 0) {
                    target->code->ForceCloseTab(tabIndex);
                    RenumberTitles();
                    ComputeLayout();
                } else {
                    ClosePanelInternal(panelId);
                }
            }
        }
        return;
    }
    if (modal_.kind == ModalKind::UnsavedSceneChanges) {
        const bool exitRequest = modal_.panelId < 0;
        std::vector<int> targets;
        if (exitRequest) {
            for (const auto& panel : panels_) {
                if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
                    panel->scene.loaded && panel->scene.dirty) {
                    targets.push_back(panel->id);
                }
            }
        } else if (FindPanel(modal_.panelId)) {
            targets.push_back(modal_.panelId);
        }
        bool allSaved = true;
        for (int panelId : targets) {
            Panel* target = FindPanel(panelId);
            if (!target || target->type != PanelType::SceneEditor ||
                target->scenePath.empty() || !target->scene.loaded) {
                continue;
            }
            if (target->scene.dirty && !SaveScenePanel(*target)) {
                allSaved = false;
            }
        }
        if (!allSaved) {
            modal_.error = "保存失败（请检查文件是否可写）";
            LayoutModal();
            return;
        }
        const int panelId = modal_.panelId;
        CloseModal();
        if (exitRequest) {
            PersistSceneEditorCamerasOnExit();
            if (HasDirtyCodePanels()) {
                StartUnsavedCodeExitModal();
            } else {
                exitApproved_ = true;
            }
        } else if (panelId >= 0) {
            ClosePanelInternal(panelId);
        }
        return;
    }
    if (modal_.kind != ModalKind::PermanentDeleteConfirm) {
        CloseModal();
        return;
    }
    Panel* panel = FindPanel(modal_.panelId);
    if (!panel || panel->type != PanelType::FileExplorer || !panel->explorer.rootValid ||
        modal_.targetPaths.empty()) {
        CloseModal();
        return;
    }
    if (modal_.skipChecked && !skipPermanentDeleteWarning_) {
        skipPermanentDeleteWarning_ = true;
        SavePreferences();
    }
    const std::vector<std::filesystem::path> failed =
        PermanentlyDeletePaths(*panel, modal_.targetPaths);
    if (!failed.empty()) {
        modal_.targetPaths = failed;
        modal_.error = "删除失败（请检查权限或文件是否被占用）";
        LayoutModal();
        return;
    }
    CloseModal();
}
