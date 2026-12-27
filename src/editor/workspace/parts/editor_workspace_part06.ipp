void EditorWorkspace::ScrollExplorer(Panel& panel, float delta) {
    panel.explorer.scroll += delta;
    ClampExplorerScroll(panel);
}

int EditorWorkspace::FindExplorerRow(const Panel& panel, const std::wstring& key) const {
    const auto& rows = panel.explorer.rows;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (rows[i].key == key) {
            return i;
        }
    }
    return -1;
}

int EditorWorkspace::ExplorerRowAt(const Panel& panel, float x, float y) const {
    if (panel.explorer.rows.empty()) {
        return -1;
    }
    const Rect title = ExplorerTitleRect(panel);
    if (title.contains(x, y)) {
        if (panel.closeRect.w > 0.0f && panel.closeRect.contains(x, y)) {
            return -1;
        }
        return 0;
    }
    const Rect list = ExplorerListRect(panel);
    if (!list.contains(x, y)) {
        return -1;
    }
    const float rowHeight = S(kExplorerRowHeight);
    if (rowHeight <= 0.0f) {
        return -1;
    }
    const float localY = y - list.y + panel.explorer.scroll;
    const int row = static_cast<int>(std::floor(localY / rowHeight)) + 1;
    if (row < 0 || row >= static_cast<int>(panel.explorer.rows.size())) {
        return -1;
    }
    return row;
}

void EditorWorkspace::ToggleExplorerRow(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const VisibleRow info = state.rows[row];
    if (!info.isDirectory) {
        return;
    }
    if (state.expanded.count(info.key) > 0) {
        state.expanded.erase(info.key);
    } else {
        state.expanded.insert(info.key);
        const std::filesystem::path directory =
            info.root ? state.root : std::filesystem::path(info.key);
        EnsureDirectoryLoaded(state, directory);
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    RebuildExplorerRows(panel);
}

void EditorWorkspace::HandleExplorerPress(Panel& panel, const UiInput& input) {
    const int row = ExplorerRowAt(panel, input.mouseX, input.mouseY);
    if (row < 0) {
        if (ExplorerListRect(panel).contains(input.mouseX, input.mouseY)) {
            ClearExplorerSelection(panel);
        }
        return;
    }
    if (panel.explorer.rows[row].isDirectory) {
        const Rect chevron = ExplorerChevronRect(panel.id, row);
        if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Chevron;
            press_.panelId = panel.id;
            press_.rowKey = panel.explorer.rows[row].key;
            return;
        }
    }
    press_.kind = PressKind::Row;
    press_.panelId = panel.id;
    press_.rowKey = panel.explorer.rows[row].key;
    press_.shift = input.shift;
    press_.ctrl = input.ctrl;
    rowDragStartX_ = input.mouseX;
    rowDragStartY_ = input.mouseY;
}

void EditorWorkspace::CompletePress(const UiInput& input) {
    if (press_.kind == PressKind::Header) {
        Panel* headerPanel = FindPanel(press_.panelId);
        if (headerPanel &&
            (headerPanel->type == PanelType::SceneEditor ||
             headerPanel->type == PanelType::MaterialGraph) &&
            headerPanel->headerRect.contains(input.mouseX, input.mouseY) &&
            !headerPanel->closeRect.contains(input.mouseX, input.mouseY)) {
            const bool doubleClick =
                input.time >= headerPanel->lastTitleClickTime &&
                input.time - headerPanel->lastTitleClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                headerPanel->lastTitleClickTime = -10000.0;
                if (headerPanel->type == PanelType::SceneEditor) {
                    BrowseSceneFile(*headerPanel);
                } else {
                    BrowseMaterialFile(*headerPanel);
                }
            } else {
                headerPanel->lastTitleClickTime = input.time;
            }
        }
        return;
    }
    Panel* panel = FindPanel(press_.panelId);
    if (!panel) {
        return;
    }
    switch (press_.kind) {
    case PressKind::Close:
        if (panel->closeRect.contains(input.mouseX, input.mouseY)) {
            // A dirty scene editor asks before its document is discarded.
            (void)RequestClosePanel(panel->id);
        }
        break;
    case PressKind::ExplorerTitle: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        if (!ExplorerTitleRect(*panel).contains(input.mouseX, input.mouseY) ||
            panel->closeRect.contains(input.mouseX, input.mouseY)) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row != 0) {
            break;
        }
        ExplorerState& state = panel->explorer;
        const VisibleRow info = state.rows[row];
        SelectSingleExplorerRow(*panel, row);
        const bool doubleClick =
            info.isDirectory && state.lastClickKey == info.key &&
            input.time >= state.lastClickTime &&
            input.time - state.lastClickTime <= kDoubleClickSeconds;
        if (doubleClick) {
            state.lastClickKey.clear();
            state.lastClickTime = -10000.0;
            if (info.root) {
                StartInlineRootEdit(*panel);
            } else {
                ToggleExplorerRow(*panel, row);
            }
        } else {
            state.lastClickKey = info.key;
            state.lastClickTime = input.time;
        }
        break;
    }
    case PressKind::Chevron: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row >= 0) {
            const Rect chevron = ExplorerChevronRect(panel->id, row);
            if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
                ToggleExplorerRow(*panel, row);
            }
        }
        break;
    }
    case PressKind::Row: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row >= 0 && ExplorerListRect(*panel).contains(input.mouseX, input.mouseY) &&
            ExplorerRowRect(panel->id, row).contains(input.mouseX, input.mouseY)) {
            ExplorerState& state = panel->explorer;
            const VisibleRow info = state.rows[row];
            if (press_.shift) {
                int anchorRow = FindExplorerRow(*panel, state.selectionAnchorKey);
                if (state.shiftAnchorPending && anchorRow >= 0) {
                    // The second Shift+click of a pair completes the range
                    // started by the first one, keeping earlier groups.
                    SelectExplorerRange(*panel, anchorRow, row);
                    state.shiftAnchorPending = false;
                    state.selectionAnchorKey.clear();
                    state.rangeBaseKeys.clear();
                    state.rangeBaseValid = false;
                } else if (anchorRow >= 0) {
                    // A plain or Ctrl click left an anchor: Shift+click
                    // extends from it once, then the next Shift+click starts
                    // a fresh range pair.
                    SelectExplorerRange(*panel, anchorRow, row);
                    state.shiftAnchorPending = false;
                    state.selectionAnchorKey.clear();
                    state.rangeBaseKeys.clear();
                    state.rangeBaseValid = false;
                } else {
                    // First Shift+click of a pair: remember the anchor and
                    // keep already completed groups selected.
                    state.rangeBaseKeys = state.selectedKeys;
                    state.rangeBaseValid = !state.rangeBaseKeys.empty();
                    state.selectedKeys.clear();
                    for (const std::wstring& key : state.rangeBaseKeys) {
                        state.selectedKeys.insert(key);
                    }
                    const std::wstring key = state.rows[row].key;
                    if (!key.empty()) {
                        state.selectedKeys.insert(key);
                        state.selectedKey = key;
                        state.selectionAnchorKey = key;
                        state.shiftAnchorPending = true;
                    }
                }
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                break;
            }
            if (press_.ctrl) {
                ToggleExplorerRowSelection(*panel, row);
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                break;
            }
            SelectSingleExplorerRow(*panel, row);
            const bool doubleClick =
                state.lastClickKey == info.key &&
                input.time >= state.lastClickTime &&
                input.time - state.lastClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                if (info.isDirectory) {
                    ToggleExplorerRow(*panel, row);
                }
                // Files are opened by dragging them onto a code editor (title
                // row or body); double-clicking a file no longer opens it.
            } else {
                state.lastClickKey = info.key;
                state.lastClickTime = input.time;
            }
        }
        break;
    }
    case PressKind::OutlinerChevron: {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            break;
        }
        const int row = FindOutlinerRow(*panel, press_.outlinerId);
        if (row >= 0) {
            const Rect chevron = OutlinerChevronRect(panel->id, row);
            if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
                ToggleOutlinerRow(*panel, row);
            }
        }
        break;
    }
    case PressKind::OutlinerRow: {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            break;
        }
        const int row = FindOutlinerRow(*panel, press_.outlinerId);
        if (row >= 0 && OutlinerListRect(*panel).contains(input.mouseX, input.mouseY) &&
            OutlinerRowRect(panel->id, row).contains(input.mouseX, input.mouseY)) {
            SceneUiState& state = panel->scene;
            const OutlinerRow info = state.rows[row];
            if (press_.shift) {
                int anchorRow = state.selectionAnchor >= 0
                                    ? FindOutlinerRow(*panel, state.selectionAnchor)
                                    : -1;
                if (anchorRow < 0) {
                    anchorRow = row;
                }
                SelectOutlinerRange(*panel, anchorRow, row);
                state.selectionAnchor = state.rows[anchorRow].id;
                break;
            }
            if (press_.ctrl) {
                ToggleOutlinerRowSelection(*panel, row);
                break;
            }
            SelectSingleOutlinerRow(*panel, row);
            const bool doubleClick =
                info.expandable && state.lastClickId == info.id &&
                input.time >= state.lastClickTime &&
                input.time - state.lastClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                ToggleOutlinerRow(*panel, row);
            } else {
                state.lastClickId = info.id;
                state.lastClickTime = input.time;
            }
        }
        break;
    }
    default:
        break;
    }
}

int EditorWorkspace::FindSplitterAt(float x, float y) const {
    for (int i = 0; i < static_cast<int>(splitters_.size()); ++i) {
        if (splitters_[i].hit.contains(x, y)) {
            return i;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSplitterDrag(const UiInput& input) {
    LayoutNode* node = activeSplitter_.node;
    if (!node || node->leaf) {
        activeSplitter_ = SplitterHit{};
        return;
    }
    const Rect bounds = activeSplitter_.parent;
    float ratio = node->ratio;
    if (activeSplitter_.horizontal) {
        if (bounds.w <= 0.0f) {
            return;
        }
        const float position = input.mouseX - activeSplitter_.grabOffset;
        ratio = (position - bounds.x) / bounds.w;
    } else {
        if (bounds.h <= 0.0f) {
            return;
        }
        const float position = input.mouseY - activeSplitter_.grabOffset;
        ratio = (position - bounds.y) / bounds.h;
    }
    node->ratio = ClampSplitRatio(node, ratio, bounds);
}

void EditorWorkspace::UpdateDropTarget() {
    dropTargetId_ = -1;
    dropZone_ = DropZone::None;
    if (draggingPanelId_ < 0) {
        return;
    }
    Panel* target = nullptr;
    for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
        if ((*it)->id == draggingPanelId_) {
            continue;
        }
        if ((*it)->rect.contains(mouseX_, mouseY_)) {
            target = it->get();
            break;
        }
    }
    if (!target) {
        return;
    }
    const Rect& rect = target->rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const float left = (mouseX_ - rect.x) / rect.w;
    const float right = (rect.right() - mouseX_) / rect.w;
    const float top = (mouseY_ - rect.y) / rect.h;
    const float bottom = (rect.bottom() - mouseY_) / rect.h;
    const float nearest = std::min(std::min(left, right), std::min(top, bottom));
    DropZone zone = DropZone::Center;
    if (nearest < 0.25f) {
        if (nearest == left) {
            zone = DropZone::Left;
        } else if (nearest == right) {
            zone = DropZone::Right;
        } else if (nearest == top) {
            zone = DropZone::Top;
        } else {
            zone = DropZone::Bottom;
        }
    }
    dropTargetId_ = target->id;
    dropZone_ = zone;
}

void EditorWorkspace::PerformDrop(int draggedId, int targetId, DropZone zone) {
    if (draggedId == targetId || targetId < 0 || zone == DropZone::None) {
        return;
    }
    LayoutNode* draggedLeaf = FindLeafNode(draggedId);
    LayoutNode* targetLeaf = FindLeafNode(targetId);
    if (!draggedLeaf || !targetLeaf) {
        return;
    }
    if (zone == DropZone::Center) {
        std::swap(draggedLeaf->panelId, targetLeaf->panelId);
        activePanelId_ = draggedId;
        ComputeLayout();
        return;
    }
    if (!FindLeafNode(targetId)) {
        return;
    }
    std::unique_ptr<LayoutNode> draggedHolder = DetachLeaf(draggedId);
    if (!draggedHolder) {
        return;
    }
    const bool horizontal = zone == DropZone::Left || zone == DropZone::Right;
    const bool before = zone == DropZone::Left || zone == DropZone::Top;
    SurroundLeaf(targetLeaf, std::move(draggedHolder), before, horizontal);
    activePanelId_ = draggedId;
    ComputeLayout();
}

bool EditorWorkspace::UpdateFileDropTarget() {
    fileDropPanelId_ = -1;
    fileDropKey_.clear();
    fileDropDir_.clear();
    fileDropKind_ = FileDropKind::None;
    fileDropRendererIndex_ = -1;
    fileDropObjectId_ = -1;
    fileDropNodeId_ = -1;
    if (draggingFilesPanelId_ < 0 || draggingFiles_.empty()) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel) {
        return false;
    }
    auto singleValidFile = [&](bool (*accept)(const std::filesystem::path&))
        -> const std::filesystem::path* {
        if (draggingFiles_.size() != 1) {
            return nullptr;
        }
        const std::filesystem::path& source = draggingFiles_.front();
        std::error_code sourceEc;
        if (!accept(source) || !std::filesystem::is_regular_file(source, sourceEc)) {
            return nullptr;
        }
        return &source;
    };
    if (panel->type == PanelType::SceneEditor) {
        // Binding a scene only accepts drops on the scene editor's title bar.
        // This must be checked before the loaded-document guard: an unbound
        // scene editor has no scene yet, and dropping an .iscene onto its
        // title is exactly how the user opens the first scene in it.
        if (panel->headerRect.contains(mouseX_, mouseY_) &&
            singleValidFile(IsSceneFilePath) != nullptr) {
            fileDropPanelId_ = panel->id;
            fileDropKind_ = FileDropKind::ScenePanel;
            return true;
        }
        if (!panel->scene.loaded) {
            return false;
        }
        // A C++ script dropped on an object in the 3D view attaches to it and
        // starts a script build.
        if (singleValidFile(IsScriptFilePath) != nullptr) {
            const int hitObject = PickSceneObject(*panel, mouseX_, mouseY_);
            if (hitObject >= 0) {
                fileDropPanelId_ = panel->id;
                fileDropKind_ = FileDropKind::SceneScript;
                fileDropObjectId_ = hitObject;
                return true;
            }
        }
        // A material file dropped on a Mesh Renderer's read-only filename or
        // its 选择 button assigns that material to the renderer.
        if (singleValidFile(IsMaterialFilePath) != nullptr) {
            ClampScenePropertiesScroll(*panel);
            SceneUiState& state = panel->scene;
            const SceneObject* object = state.doc.FindObject(state.activeObject);
            const Rect prop = ScenePropertiesRect(*panel);
            if (object && prop.w > 0.0f && prop.contains(mouseX_, mouseY_)) {
                for (size_t r = 0; r < object->meshRenderers.size() &&
                                   r < state.propertyLayout.meshRenderers.size();
                     ++r) {
                    const SceneMeshRendererLayout& rendererLayout =
                        state.propertyLayout.meshRenderers[r];
                    const Rect& field = rendererLayout.fields[static_cast<int>(
                        ScenePropertyField::MeshRendererMaterialFile)];
                    const Rect& button = rendererLayout.materialFileButton;
                    if ((field.w > 1.0f && field.h > 1.0f && field.contains(mouseX_, mouseY_)) ||
                        (button.w > 1.0f && button.h > 1.0f &&
                         button.contains(mouseX_, mouseY_))) {
                        fileDropPanelId_ = panel->id;
                        fileDropKind_ = FileDropKind::SceneRendererMaterial;
                        fileDropRendererIndex_ = static_cast<int>(r);
                        fileDropObjectId_ = state.activeObject;
                        return true;
                    }
                }
            }
        }
        return false;
    }
    if (panel->type == PanelType::MaterialGraph) {
        if (!panel->material) {
            return false;
        }
        // An image file dropped on the Image Texture node's inspector card or
        // its choose button becomes that node's image.
        if (singleValidFile(IsImageFilePath) != nullptr) {
            const Rect target = panel->material->InspectorImageDropRect();
            if (target.w > 1.0f && target.h > 1.0f && target.contains(mouseX_, mouseY_)) {
                fileDropPanelId_ = panel->id;
                fileDropKind_ = FileDropKind::MaterialImage;
                fileDropNodeId_ = panel->material->SelectedNodeId();
                return true;
            }
        }
        // A material file can be dropped anywhere on the material panel,
        // including the toolbar, node canvas and inspector pane.
        if (singleValidFile(IsMaterialFilePath) != nullptr) {
            fileDropPanelId_ = panel->id;
            fileDropKind_ = FileDropKind::MaterialPanel;
            return true;
        }
        return false;
    }
    if (panel->type == PanelType::CodeEditor) {
        if (!panel->code) {
            return false;
        }
        // Dropping files on the title row or anywhere in the editor body opens
        // them as tabs in this code editor. Non-text files are accepted too.
        if (!panel->headerRect.contains(mouseX_, mouseY_) &&
            !CodeBodyRect(*panel).contains(mouseX_, mouseY_)) {
            return false;
        }
        bool anyRegularFile = false;
        for (const std::filesystem::path& source : draggingFiles_) {
            std::error_code sourceEc;
            if (std::filesystem::is_regular_file(source, sourceEc)) {
                anyRegularFile = true;
                break;
            }
        }
        if (!anyRegularFile) {
            return false;
        }
        fileDropPanelId_ = panel->id;
        fileDropKind_ = FileDropKind::CodePanel;
        return true;
    }
    if (panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    const int row = ExplorerRowAt(*panel, mouseX_, mouseY_);
    if (row < 0) {
        return false;
    }
    const VisibleRow& info = panel->explorer.rows[row];
    if (!info.isDirectory || info.pendingCreate) {
        return false;
    }
    const std::filesystem::path directory =
        info.root ? panel->explorer.root : std::filesystem::path(info.key);
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return false;
    }
    bool anyValid = false;
    for (const std::filesystem::path& source : draggingFiles_) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (PathIsSame(directory, source.parent_path()) ||
            PathIsInsideOrEqualIgnoringCase(directory, source)) {
            continue;
        }
        anyValid = true;
        break;
    }
    if (!anyValid) {
        return false;
    }
    fileDropPanelId_ = panel->id;
    fileDropKind_ = FileDropKind::ExplorerDirectory;
    fileDropKey_ = info.key;
    fileDropDir_ = directory;
    return true;
}

void EditorWorkspace::PerformFileDrop(Panel& targetPanel,
                                      const std::filesystem::path& targetDirectory) {
    if (draggingFiles_.empty() || targetPanel.type != PanelType::FileExplorer ||
        !targetPanel.explorer.rootValid) {
        return;
    }
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return;
    }
    const std::vector<std::filesystem::path> sources = TopLevelPaths(draggingFiles_);
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& source : sources) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (PathIsSame(targetDirectory, source.parent_path()) ||
            PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            continue;
        }
        std::error_code moveEc;
        std::filesystem::rename(source, destination, moveEc);
        if (moveEc) {
            LogWarn("Failed to move '%s' to '%s': %s", platform::PathToUtf8(source).c_str(),
                    platform::PathToUtf8(destination).c_str(), moveEc.message().c_str());
            continue;
        }
        for (auto& other : panels_) {
            if (other->type == PanelType::FileExplorer) {
                EraseExpandedPrefix(other->explorer.expanded, source);
            }
        }
        EraseExplorerSelectionPaths(source);
        SyncCodeTabsForRename(source, destination);
        SyncScriptPathsForRename(source, destination);
        destinations.push_back(destination);
    }
    if (!destinations.empty()) {
        FinishPaste(targetPanel, targetDirectory, destinations);
    }
}

void EditorWorkspace::UpdateHoverSplitter() {
    hoverSplitterIndex_ = (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0)
                              ? -1
                              : FindSplitterAt(mouseX_, mouseY_);
    hoverSceneSplitterPanelId_ = (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0)
                                     ? -1
                                     : SceneSplitterAt(mouseX_, mouseY_);
    hoverSceneSideSplitterPanelId_ =
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0)
            ? -1
            : SceneHorizontalSplitterAt(mouseX_, mouseY_);
    hoverSceneUvSplitterPanelId_ =
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0)
            ? -1
            : SceneMaterialUvSplitterAt(mouseX_, mouseY_);
}

void EditorWorkspace::UpdateCursor() {
    if (inlineEdit_.kind != InlineEditKind::None) {
        const Rect field = InlineEditRect();
        cursor_ = (field.w > 0.0f && field.h > 0.0f &&
                   field.contains(mouseX_, mouseY_))
                      ? CursorType::IBeam
                      : CursorType::Arrow;
        return;
    }
    if (HasScenePropertyEdit()) {
        const Panel* editPanel = FindPanel(propertyEdit_.panelId);
        Rect field;
        if (editPanel && editPanel->type == PanelType::SceneEditor) {
            field = ScenePropertyEditFieldRect(*editPanel);
        }
        cursor_ = (field.w > 0.0f && field.h > 0.0f && field.contains(mouseX_, mouseY_))
                      ? CursorType::IBeam
                      : CursorType::Arrow;
        return;
    }
    if (modal_.kind != ModalKind::None) {
        if (modal_.confirmRect.contains(mouseX_, mouseY_) ||
            modal_.cancelRect.contains(mouseX_, mouseY_) ||
            modal_.discardRect.contains(mouseX_, mouseY_) ||
            (modal_.kind == ModalKind::PermanentDeleteConfirm &&
             modal_.checkboxRect.contains(mouseX_, mouseY_))) {
            cursor_ = CursorType::Hand;
        } else {
            cursor_ = CursorType::Arrow;
        }
        return;
    }
    if (actionMenu_.open) {
        for (int i = 0; i < ContextMenuItemCount(); ++i) {
            if (actionMenu_.enabled[i] &&
                actionMenu_.items[i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        if (actionMenu_.submenuOpen) {
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (actionMenu_.submenuEnabled[i] &&
                    actionMenu_.submenuItems[i].contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
        }
        cursor_ = CursorType::Arrow;
        return;
    }
    if (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (sceneMarquee_.pressed) {
        cursor_ = sceneMarquee_.dragging ? CursorType::Hand : CursorType::Arrow;
        return;
    }
    if (sceneUvBox_.active) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (sceneDragPanelId_ >= 0) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (activeSceneSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (activeSceneSideSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    if (activeSceneUvSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (activeSplitter_.node) {
        cursor_ = activeSplitter_.horizontal ? CursorType::ResizeHorizontal
                                             : CursorType::ResizeVertical;
        return;
    }
    if (hoverSplitterIndex_ >= 0 && hoverSplitterIndex_ < static_cast<int>(splitters_.size())) {
        cursor_ = splitters_[hoverSplitterIndex_].horizontal ? CursorType::ResizeHorizontal
                                                             : CursorType::ResizeVertical;
        return;
    }
    if (hoverSceneSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (hoverSceneSideSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    if (hoverSceneUvSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel) {
        cursor_ = CursorType::Arrow;
        return;
    }
    if (panel->closeRect.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (panel->type == PanelType::MaterialGraph && panel->material) {
        const Rect materialBody = MaterialBodyArea(panel->rect, panel->headerRect);
        if (materialBody.contains(mouseX_, mouseY_)) {
            cursor_ = panel->material->Cursor();
            return;
        }
    }
    if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty()) {
        if (sceneSubdivide_.active) {
            // The cut count is typed, not clicked: keep the plain arrow cursor
            // while the modal bottom bar owns the input.
            cursor_ = CursorType::Arrow;
            return;
        }
        Vec3 gizmoDir;
        if (SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
            cursor_ = CursorType::Hand;
            return;
        }
        if (panel->scene.loaded) {
            for (int i = 0; i < 3; ++i) {
                const Rect segment =
                    SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
                if (segment.w > 0.0f && segment.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
            if (panel->scene.editMode) {
                for (int i = 0; i < 3; ++i) {
                    const Rect tab =
                        SceneEditSelectModeRect(panel->id, static_cast<SceneMeshSelectMode>(i));
                    if (tab.w > 0.0f && tab.contains(mouseX_, mouseY_)) {
                        cursor_ = CursorType::Hand;
                        return;
                    }
                }
                const Rect extrude = SceneEditExtrudeButtonRect(panel->id);
                if (extrude.w > 0.0f && extrude.contains(mouseX_, mouseY_) &&
                    !panel->scene.editSelected.empty()) {
                    cursor_ = CursorType::Hand;
                    return;
                }
                const Rect subdivide = SceneEditSubdivideButtonRect(panel->id);
                if (subdivide.w > 0.0f && subdivide.contains(mouseX_, mouseY_) &&
                    !panel->scene.editSelected.empty()) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
            if (panel->scene.materialMode) {
                for (int i = 0;; ++i) {
                    const Rect button = SceneMaterialButtonRect(panel->id, i);
                    if (button.w <= 0.0f || button.h <= 0.0f) {
                        break;
                    }
                    if (button.contains(mouseX_, mouseY_)) {
                        cursor_ = CursorType::Hand;
                        return;
                    }
                }
                const Rect uvPanel = SceneMaterialUvPanelRect(panel->id);
                if (uvPanel.w > 0.0f && uvPanel.contains(mouseX_, mouseY_)) {
                    bool overButton = false;
                    for (int index = 0; index < 3; ++index) {
                        const Rect button = index == 0   ? SceneMaterialUvResetRect(panel->id)
                                             : index == 1 ? SceneMaterialUvFitRect(panel->id)
                                                          : SceneMaterialUvRotateRect(panel->id);
                        if (button.w > 1.0f && button.contains(mouseX_, mouseY_)) {
                            overButton = true;
                            break;
                        }
                    }
                    for (int index = 0; index < 3 && !overButton; ++index) {
                        const Rect button = SceneMaterialUvToolRect(panel->id, index);
                        overButton = button.w > 1.0f && button.contains(mouseX_, mouseY_);
                    }
                    for (int index = 0; index < 3 && !overButton; ++index) {
                        const Rect tab = SceneMaterialUvModeRect(panel->id, index);
                        overButton = tab.w > 1.0f && tab.contains(mouseX_, mouseY_);
                    }
                    const Rect uvCanvas = SceneMaterialUvCanvasRect(panel->id);
                    const bool overCanvas =
                        uvCanvas.w > 1.0f && uvCanvas.h > 1.0f &&
                        uvCanvas.inset(-S(8.0f)).contains(mouseX_, mouseY_);
                    cursor_ = (overButton || overCanvas) ? CursorType::Hand : CursorType::Arrow;
                    return;
                }
            }
            if (SceneBodyRect(*panel).contains(mouseX_, mouseY_) &&
                hoverSceneObjectId_ >= 0) {
                cursor_ = CursorType::Hand;
                return;
            }
            if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
                cursor_ = OutlinerRowAt(*panel, mouseX_, mouseY_) >= 0 ? CursorType::Hand
                                                                      : CursorType::Arrow;
                return;
            }
            if (ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
                const SceneUiState& state = panel->scene;
                bool interactive = state.propertyLayout.componentsHeader.contains(mouseX_, mouseY_) ||
                                   (state.componentsExpanded &&
                                    state.propertyLayout.transformHeader.contains(mouseX_, mouseY_));
                for (int i = 0; !interactive && i < static_cast<int>(ScenePropertyField::Count); ++i) {
                    const Rect field = state.propertyLayout.fields[i];
                    if (field.w > 1.0f && field.h > 1.0f &&
                        field.contains(mouseX_, mouseY_)) {
                        interactive = true;
                    }
                }
                for (size_t r = 0; !interactive &&
                                   r < state.propertyLayout.meshRenderers.size(); ++r) {
                    const SceneMeshRendererLayout& layout =
                        state.propertyLayout.meshRenderers[r];
                    if ((layout.header.w > 1.0f &&
                         layout.header.contains(mouseX_, mouseY_)) ||
                        (layout.removeButton.w > 1.0f &&
                         layout.removeButton.contains(mouseX_, mouseY_))) {
                        interactive = true;
                        break;
                    }
                    for (int i = 0; i < static_cast<int>(ScenePropertyField::Count); ++i) {
                        const Rect& field = layout.fields[i];
                        if (field.w > 1.0f && field.h > 1.0f &&
                            field.contains(mouseX_, mouseY_)) {
                            interactive = true;
                            break;
                        }
                    }
                }
                cursor_ = interactive ? CursorType::Hand : CursorType::Arrow;
                return;
            }
        }
    }
    if (panel->type == PanelType::FileExplorer) {
        if (ExplorerTitleRect(*panel).contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Arrow;
            return;
        }
        const int row = ExplorerRowAt(*panel, mouseX_, mouseY_);
        if (row >= 0) {
            cursor_ = CursorType::Hand;
            return;
        }
    } else if (panel->type == PanelType::CodeEditor && panel->code) {
        panel->code->UpdateCursorAt(mouseX_, mouseY_);
        cursor_ = panel->code->Cursor();
        return;
    } else if (panel->headerRect.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Arrow;
        return;
    }
    cursor_ = CursorType::Arrow;
}

const EditorWorkspace::VisibleRow* EditorWorkspace::SelectedExplorerRow(
    const Panel& panel) const {
    if (panel.type != PanelType::FileExplorer) {
        return nullptr;
    }
    const ExplorerState& state = panel.explorer;
    if (state.selectedKey.empty()) {
        return nullptr;
    }
    for (const VisibleRow& row : state.rows) {
        if (!row.key.empty() && row.key == state.selectedKey) {
            return &row;
        }
    }
    return nullptr;
}

std::filesystem::path EditorWorkspace::ExplorerRowPath(const Panel& panel,
                                                       const VisibleRow& row) const {
    return row.root ? panel.explorer.root : std::filesystem::path(row.key);
}

bool EditorWorkspace::IsExplorerRowSelected(const Panel& panel,
                                            const std::wstring& key) const {
    return !key.empty() && panel.explorer.selectedKeys.count(key) > 0;
}

std::vector<const EditorWorkspace::VisibleRow*> EditorWorkspace::SelectedExplorerRows(
    const Panel& panel) const {
    std::vector<const VisibleRow*> rows;
    if (panel.type != PanelType::FileExplorer) {
        return rows;
    }
    for (const VisibleRow& row : panel.explorer.rows) {
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (panel.explorer.selectedKeys.count(row.key) > 0) {
            rows.push_back(&row);
        }
    }
    return rows;
}

std::vector<std::filesystem::path> EditorWorkspace::SelectedExplorerPaths(
    const Panel& panel) const {
    std::vector<std::filesystem::path> paths;
    if (panel.type != PanelType::FileExplorer) {
        return paths;
    }
    for (const VisibleRow& row : panel.explorer.rows) {
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (panel.explorer.selectedKeys.count(row.key) > 0) {
            paths.push_back(ExplorerRowPath(panel, row));
        }
    }
    return TopLevelPaths(paths);
}

void EditorWorkspace::SelectSingleExplorerRow(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const std::wstring key = state.rows[row].key;
    if (key.empty()) {
        return;
    }
    state.selectedKeys.clear();
    state.selectedKeys.insert(key);
    state.selectedKey = key;
    state.selectionAnchorKey = key;
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
}

void EditorWorkspace::ClearExplorerSelection(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.selectedKeys.clear();
    state.selectedKey.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::SelectExplorerRange(Panel& panel, int anchorRow, int row) {
    ExplorerState& state = panel.explorer;
    if (state.rows.empty()) {
        return;
    }
    const int lastRow = static_cast<int>(state.rows.size()) - 1;
    if (lastRow < 1) {
        return;
    }
    row = std::clamp(row, 1, lastRow);
    anchorRow = std::clamp(anchorRow <= 0 ? 1 : anchorRow, 1, lastRow);
    const int first = std::min(anchorRow, row);
    const int last = std::max(anchorRow, row);
    state.selectedKeys.clear();
    if (state.rangeBaseValid) {
        for (const std::wstring& key : state.rangeBaseKeys) {
            if (!key.empty() && FindExplorerRow(panel, key) >= 0) {
                state.selectedKeys.insert(key);
            }
        }
    }
    for (int i = first; i <= last && i <= lastRow; ++i) {
        if (state.rows[i].pendingCreate || state.rows[i].key.empty()) {
            continue;
        }
        state.selectedKeys.insert(state.rows[i].key);
    }
    if (!state.rows[row].key.empty()) {
        state.selectedKey = state.rows[row].key;
    }
    if (row < 1 || row > lastRow) {
        state.selectedKey.clear();
    }
}

void EditorWorkspace::ToggleExplorerRowSelection(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 1 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const std::wstring key = state.rows[row].key;
    if (key.empty()) {
        return;
    }
    const bool wasSelected = state.selectedKeys.count(key) > 0;
    if (wasSelected) {
        state.selectedKeys.erase(key);
        if (state.selectedKey == key) {
            state.selectedKey = state.selectedKeys.empty()
                                    ? std::wstring{}
                                    : *state.selectedKeys.begin();
        }
        state.selectionAnchorKey = key;
    } else {
        state.selectedKeys.insert(key);
        state.selectedKey = key;
        state.selectionAnchorKey = key;
    }
    state.rangeBaseKeys = state.selectedKeys;
    state.rangeBaseValid = !state.rangeBaseKeys.empty();
    state.shiftAnchorPending = false;
}

void EditorWorkspace::HandleExplorerTypeAhead(Panel& panel, const UiInput& input) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || input.ctrl || input.alt) {
        return;
    }

    const double time = input.time;
    if (state.typeAheadTime > time ||
        time - state.typeAheadTime > kExplorerTypeAheadSeconds) {
        state.typeAheadPrefix.clear();
    }

    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        state.typeAheadPrefix.clear();
        state.typeAheadTime = -10000.0;
        return;
    }
    if (ContainsKey(input, GLFW_KEY_BACKSPACE) && !state.typeAheadPrefix.empty()) {
        const size_t previous = Utf8PrevIndex(state.typeAheadPrefix, state.typeAheadPrefix.size());
        state.typeAheadPrefix.resize(previous);
    }
    for (uint32_t cp : input.chars) {
        if (cp < 0x20 || cp == 0x7F) {
            continue;
        }
        if (Utf8CodepointCount(state.typeAheadPrefix) >= kExplorerTypeAheadMaxCodepoints) {
            break;
        }
        state.typeAheadPrefix += Utf8Encode(cp);
    }
    if (state.typeAheadPrefix.empty()) {
        return;
    }

    state.typeAheadTime = time;
    int matchRow = -1;
    for (int i = 1; i < static_cast<int>(state.rows.size()); ++i) {
        const VisibleRow& row = state.rows[i];
        if (row.root || row.pendingCreate || row.key.empty()) {
            continue;
        }
        if (StartsWithIgnoreCase(row.name, state.typeAheadPrefix)) {
            matchRow = i;
            break;
        }
    }
    if (matchRow < 0) {
        return;
    }
    SelectSingleExplorerRow(panel, matchRow);
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    EnsureExplorerRowVisible(panel, state.selectedKey);
}

void EditorWorkspace::HandleExplorerArrowKey(Panel& panel, bool down, bool shift) {
    ExplorerState& state = panel.explorer;
    if (!state.rootValid || state.rows.empty()) {
        return;
    }
    const int last = static_cast<int>(state.rows.size()) - 1;
    auto selectable = [&](int row) {
        if (row < 0 || row > last) {
            return false;
        }
        return !state.rows[row].pendingCreate && !state.rows[row].key.empty();
    };
    const int current =
        state.selectedKey.empty() ? -1 : FindExplorerRow(panel, state.selectedKey);
    const int step = down ? 1 : -1;

    if (current < 0) {
        int target = down ? 1 : last;
        if (target > last) {
            target = last;
        }
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        SelectSingleExplorerRow(panel, target);
        EnsureExplorerRowVisible(panel, state.selectedKey);
    } else if (!shift) {
        int target = current + step;
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        SelectSingleExplorerRow(panel, target);
        EnsureExplorerRowVisible(panel, state.selectedKey);
    } else {
        if (last < 1) {
            return;
        }
        int target = current + step;
        while (target >= 0 && target <= last && !selectable(target)) {
            target += step;
        }
        if (target < 0 || target > last) {
            return;
        }
        int anchorRow = state.selectionAnchorKey.empty()
                            ? current
                            : FindExplorerRow(panel, state.selectionAnchorKey);
        if (anchorRow < 0) {
            anchorRow = current;
        }
        const int effectiveAnchor = std::clamp(anchorRow, 1, last);
        const int effectiveTarget = std::clamp(target, 1, last);
        state.rangeBaseKeys.clear();
        state.rangeBaseValid = false;
        state.shiftAnchorPending = false;
        SelectExplorerRange(panel, effectiveAnchor, effectiveTarget);
        state.selectionAnchorKey = state.rows[anchorRow].key;
        state.selectedKey = state.rows[effectiveTarget].key;
        EnsureExplorerRowVisible(panel, state.selectedKey);
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.typeAheadPrefix.clear();
    state.typeAheadTime = -10000.0;
}

void EditorWorkspace::SelectAllExplorerRows(Panel& panel) {
    ExplorerState& state = panel.explorer;
    const bool keepFocus =
        !state.selectedKey.empty() && FindExplorerRow(panel, state.selectedKey) > 0;
    state.selectedKeys.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    for (int i = 1; i < static_cast<int>(state.rows.size()); ++i) {
        const VisibleRow& row = state.rows[i];
        if (row.pendingCreate || row.key.empty()) {
            continue;
        }
        state.selectedKeys.insert(row.key);
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = row.key;
        }
    }
    if (!keepFocus) {
        state.selectedKey = state.selectedKeys.empty()
                                ? std::wstring{}
                                : *state.selectedKeys.begin();
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
}

void EditorWorkspace::PruneExplorerSelection(Panel& panel) {
    ExplorerState& state = panel.explorer;
    std::set<std::wstring> valid;
    for (const VisibleRow& row : state.rows) {
        if (!row.pendingCreate && !row.key.empty()) {
            valid.insert(row.key);
        }
    }
    for (auto it = state.selectedKeys.begin(); it != state.selectedKeys.end();) {
        if (valid.count(*it) == 0) {
            it = state.selectedKeys.erase(it);
        } else {
            ++it;
        }
    }
    if (!state.selectedKey.empty() && state.selectedKeys.count(state.selectedKey) == 0) {
        state.selectedKey =
            state.selectedKeys.empty() ? std::wstring{} : *state.selectedKeys.begin();
    }
    if (!state.selectionAnchorKey.empty() && valid.count(state.selectionAnchorKey) == 0) {
        state.selectionAnchorKey.clear();
        state.shiftAnchorPending = false;
    }
    for (auto it = state.rangeBaseKeys.begin(); it != state.rangeBaseKeys.end();) {
        if (valid.count(*it) == 0) {
            it = state.rangeBaseKeys.erase(it);
        } else {
            ++it;
        }
    }
    if (state.rangeBaseKeys.empty()) {
        state.rangeBaseValid = false;
    }
}

void EditorWorkspace::SetExplorerSelectionPaths(
    Panel& panel, const std::vector<std::filesystem::path>& paths) {
    ExplorerState& state = panel.explorer;
    state.selectedKeys.clear();
    state.selectedKey.clear();
    state.selectionAnchorKey.clear();
    state.rangeBaseKeys.clear();
    state.rangeBaseValid = false;
    state.shiftAnchorPending = false;
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    for (const std::filesystem::path& path : paths) {
        const std::wstring key = path.wstring();
        if (FindExplorerRow(panel, key) < 0) {
            continue;
        }
        state.selectedKeys.insert(key);
        state.selectedKey = key;
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = key;
        }
    }
}

void EditorWorkspace::RenameExplorerSelectionPaths(const std::filesystem::path& oldPath,
                                                   const std::filesystem::path& newPath) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        ExplorerState& state = panel->explorer;
        std::set<std::wstring> updated;
        for (const std::wstring& key : state.selectedKeys) {
            updated.insert(TranslatePathPrefix(std::filesystem::path(key), oldPath, newPath)
                               .wstring());
        }
        state.selectedKeys = std::move(updated);
        if (!state.selectedKey.empty()) {
            state.selectedKey =
                TranslatePathPrefix(std::filesystem::path(state.selectedKey), oldPath, newPath)
                    .wstring();
        }
        if (!state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey =
                TranslatePathPrefix(std::filesystem::path(state.selectionAnchorKey), oldPath,
                                    newPath)
                    .wstring();
        }
        if (state.rangeBaseValid) {
            std::set<std::wstring> updatedBase;
            for (const std::wstring& key : state.rangeBaseKeys) {
                updatedBase.insert(
                    TranslatePathPrefix(std::filesystem::path(key), oldPath, newPath).wstring());
            }
            state.rangeBaseKeys = std::move(updatedBase);
        }
    }
}

void EditorWorkspace::EraseExplorerSelectionPaths(const std::filesystem::path& path) {
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        ExplorerState& state = panel->explorer;
        for (auto it = state.selectedKeys.begin(); it != state.selectedKeys.end();) {
            if (PathIsInsideOrEqualIgnoringCase(std::filesystem::path(*it), path)) {
                it = state.selectedKeys.erase(it);
            } else {
                ++it;
            }
        }
        if (!state.selectedKey.empty() &&
            PathIsInsideOrEqualIgnoringCase(std::filesystem::path(state.selectedKey), path)) {
            state.selectedKey.clear();
        }
        if (!state.selectionAnchorKey.empty() &&
            PathIsInsideOrEqualIgnoringCase(std::filesystem::path(state.selectionAnchorKey),
                                            path)) {
            state.selectionAnchorKey.clear();
            state.shiftAnchorPending = false;
        }
        for (auto it = state.rangeBaseKeys.begin(); it != state.rangeBaseKeys.end();) {
            if (PathIsInsideOrEqualIgnoringCase(std::filesystem::path(*it), path)) {
                it = state.rangeBaseKeys.erase(it);
            } else {
                ++it;
            }
        }
        if (state.rangeBaseKeys.empty()) {
            state.rangeBaseValid = false;
        }
        if (state.selectedKey.empty() && !state.selectedKeys.empty()) {
            state.selectedKey =
                state.selectedKeys.empty() ? std::wstring{} : *state.selectedKeys.begin();
        }
    }
}

bool EditorWorkspace::ExplorerClipboardHas(const std::wstring& key) const {
    if (key.empty()) {
        return false;
    }
    const std::filesystem::path rowPath(key);
    for (const std::filesystem::path& clip : clipboardPaths_) {
        if (SamePathIgnoringCase(rowPath, clip)) {
            return true;
        }
    }
    return false;
}

bool EditorWorkspace::CanPastePathInto(const std::filesystem::path& source,
                                       const std::filesystem::path& targetDirectory,
                                       bool cut) const {
    if (source.empty() || targetDirectory.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(source, ec) ||
        !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }
    std::error_code typeEc;
    if (std::filesystem::is_directory(source, typeEc) &&
        PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
        return false;
    }
    if (cut && PathIsSame(targetDirectory, source.parent_path())) {
        return false;
    }
    return true;
}

void EditorWorkspace::CopyOrCutExplorerSelection(Panel& panel, bool cut) {
    const std::vector<std::filesystem::path> paths = SelectedExplorerPaths(panel);
    if (paths.empty()) {
        return;
    }
    clipboardPaths_ = paths;
    clipboardCut_ = cut;
    clipboardSequenceAtCopy_ = platform::ClipboardSequenceNumber();
}
