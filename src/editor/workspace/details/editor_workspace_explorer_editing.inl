// Explorer action execution, inline create/rename/delete, modal handling, and paste confirmation.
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
                    ? std::string(Tr("确定要永久删除文件夹 “")) + selected->name +
                          Tr("” 及其中的所有内容吗？")
                    : std::string(Tr("确定要永久删除文件 “")) + selected->name + Tr("” 吗？");
        } else {
            const std::string name = platform::PathToUtf8(targets.front().filename());
            std::error_code ec;
            const bool isDirectory = std::filesystem::is_directory(targets.front(), ec);
            modal.description =
                isDirectory
                    ? std::string(Tr("确定要永久删除文件夹 “")) + name +
                          Tr("” 及其中的所有内容吗？")
                    : std::string(Tr("确定要永久删除文件 “")) + name + Tr("” 吗？");
        }
    } else {
        modal.description = std::string(Tr("确定要永久删除选中的 ")) +
                            std::to_string(targets.size()) + Tr(" 个项目吗？");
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

void EditorWorkspace::DiscardModal() {
    if (modal_.kind == ModalKind::UnsavedCodeChanges) {
        const int panelId = modal_.panelId;
        const int tabIndex = modal_.codeTabIndex;
        CloseModal();
        if (panelId < 0) {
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
    if (modal_.kind != ModalKind::UnsavedSceneChanges) {
        CloseModal();
        return;
    }
    const int panelId = modal_.panelId;
    CloseModal();
    if (panelId < 0) {
        // Unsaved document edits are discarded, but the observation camera
        // is view state and is still stored for the next open.
        PersistSceneEditorCamerasOnExit();
        if (HasDirtyCodePanels()) {
            StartUnsavedCodeExitModal();
        } else {
            exitApproved_ = true;
        }
    } else {
        ClosePanelInternal(panelId);
    }
}

TextEditLimits EditorWorkspace::InlineEditLimits() const {
    TextEditLimits limits;
    limits.maxCodepoints = inlineEdit_.kind == InlineEditKind::EditRoot
                               ? kMaxRootPathCodepoints
                               : kMaxEntryNameCodepoints;
    limits.tabToSpace = false;
    return limits;
}

size_t EditorWorkspace::InlineEditCaretFromMouse(float mouseX) const {
    const Rect field = InlineEditRect();
    if (field.w <= 0.0f || field.h <= 0.0f) {
        return inlineEdit_.caret;
    }
    const int inputPx = Px(13.0f);
    const float padX = S(5.0f);
    const float local = mouseX - field.x - padX + inlineEdit_.scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t index = 0;
    size_t best = 0;
    float bestDistance = local;
    while (index < inlineEdit_.text.size()) {
        const size_t next = Utf8NextIndex(inlineEdit_.text, index);
        const float width =
            fonts_.MeasurePrefix(inlineEdit_.text, next, kFaceRegular, inputPx);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
}

void EditorWorkspace::RefreshInlineEditScroll() {
    const Rect field = InlineEditRect();
    if (field.w <= 0.0f || field.h <= 0.0f) {
        inlineEdit_.scrollX = 0.0f;
        return;
    }
    const int inputPx = Px(13.0f);
    const float padX = S(5.0f);
    const float maxWidth = std::max(0.0f, field.w - padX * 2.0f);
    const float caretX =
        fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.caret, kFaceRegular, inputPx);
    if (caretX - inlineEdit_.scrollX > maxWidth) {
        inlineEdit_.scrollX = caretX - maxWidth;
    } else if (caretX - inlineEdit_.scrollX < 0.0f) {
        inlineEdit_.scrollX = caretX;
    }
    const float textWidth = fonts_.Measure(inlineEdit_.text, kFaceRegular, inputPx);
    const float maxScroll = std::max(0.0f, textWidth - maxWidth);
    inlineEdit_.scrollX = std::clamp(inlineEdit_.scrollX, 0.0f, maxScroll);
}

void EditorWorkspace::UpdateInlineEditInput(const UiInput& input) {
    if (inlineEdit_.kind == InlineEditKind::None) {
        return;
    }

    if (input.mousePressed || input.mousePressedRight) {
        const Rect field = InlineEditRect();
        if (!input.mousePressedRight && field.w > 0.0f && field.h > 0.0f &&
            field.contains(input.mouseX, input.mouseY)) {
            const size_t clicked = InlineEditCaretFromMouse(input.mouseX);
            if (input.shift) {
                inlineEdit_.caret = clicked;
            } else {
                inlineEdit_.SetCaret(clicked);
            }
            inlineEdit_.blinkStart = time_;
            inlineEdit_.mouseSelecting = true;
            RefreshInlineEditScroll();
            return;
        }
        inlineEdit_.mouseSelecting = false;
        ConfirmInlineEdit(true);
        return;
    }

    if (input.mouseReleased) {
        inlineEdit_.mouseSelecting = false;
    }
    if (inlineEdit_.mouseSelecting && input.mouseDown) {
        inlineEdit_.caret = InlineEditCaretFromMouse(input.mouseX);
        inlineEdit_.blinkStart = time_;
    }

    if (input.keys.empty() && input.chars.empty()) {
        RefreshInlineEditScroll();
        return;
    }
    if (inlineEdit_.kind == InlineEditKind::SceneRename &&
        MatchesShortcut(input, ShortcutAction::Save)) {
        const int panelId = inlineEdit_.panelId;
        ConfirmInlineEdit(false);
        if (inlineEdit_.kind == InlineEditKind::None) {
            if (Panel* target = FindPanel(panelId)) {
                (void)SaveScenePanel(*target);
            }
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        inlineEdit_.mouseSelecting = false;
        CancelInlineEdit();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        inlineEdit_.mouseSelecting = false;
        ConfirmInlineEdit(false);
        return;
    }

    const std::string beforeText = inlineEdit_.text;
    const size_t beforeCaret = inlineEdit_.caret;
    const size_t beforeAnchor = inlineEdit_.anchor;
    const TextEditLimits limits = InlineEditLimits();
    bool changed = TextEditHandleKeys(inlineEdit_, input, limits);
    changed = TextEditHandleChars(inlineEdit_, input, limits) || changed;
    if (inlineEdit_.text != beforeText || inlineEdit_.caret != beforeCaret ||
        inlineEdit_.anchor != beforeAnchor) {
        inlineEdit_.blinkStart = time_;
    }
    if (changed) {
        inlineEdit_.error.clear();
    }
    RefreshInlineEditScroll();
}

void EditorWorkspace::FinishNewEntry(Panel& panel, const std::filesystem::path& target,
                                     const std::filesystem::path& directory) {
    ExplorerState& state = panel.explorer;
    state.cache.clear();
    state.expanded.insert(directory.wstring());
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    SetExplorerSelectionPaths(panel, {target});
    EnsureExplorerRowVisible(panel, state.selectedKey);
    RefreshOtherExplorers(panel.id);
}

void EditorWorkspace::FinishRename(Panel& panel, const std::filesystem::path& oldPath,
                                   const std::filesystem::path& newPath) {
    ExplorerState& state = panel.explorer;
    for (std::filesystem::path& clip : clipboardPaths_) {
        clip = TranslatePathPrefix(clip, oldPath, newPath);
    }
    RenameExplorerSelectionPaths(oldPath, newPath);
    state.cache.clear();
    EraseExpandedPrefix(state.expanded, oldPath);
    if (newPath.has_parent_path()) {
        state.expanded.insert(newPath.parent_path().wstring());
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    const std::wstring newKey = newPath.wstring();
    if (FindExplorerRow(panel, newKey) >= 0) {
        state.selectedKeys.insert(newKey);
        state.selectedKey = newKey;
        if (state.selectionAnchorKey.empty()) {
            state.selectionAnchorKey = newKey;
        }
    }
    EnsureExplorerRowVisible(panel, state.selectedKey);
    RefreshOtherExplorers(panel.id);
    SyncCodeTabsForRename(oldPath, newPath);
    SyncScriptPathsForRename(oldPath, newPath);
}

void EditorWorkspace::FinishDelete(Panel& panel, const std::filesystem::path& target) {
    RemoveScriptComponentsForDeletedPaths({target});
    ExplorerState& state = panel.explorer;
    for (auto it = clipboardPaths_.begin(); it != clipboardPaths_.end();) {
        if (PathIsInsideOrEqualIgnoringCase(*it, target)) {
            it = clipboardPaths_.erase(it);
        } else {
            ++it;
        }
    }
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    EraseExplorerSelectionPaths(target);
    state.cache.clear();
    EraseExpandedPrefix(state.expanded, target);
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    ClampExplorerScroll(panel);
    RefreshOtherExplorers(panel.id);
    SyncCodeTabsForRemoval(target);
}

void EditorWorkspace::SyncScriptPathsForRename(const std::filesystem::path& oldPath,
                                               const std::filesystem::path& newPath) {
    if (projectRoot_.empty() || oldPath.empty() || newPath.empty()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, ec).lexically_normal();
    if (ec) {
        return;
    }
    const std::filesystem::path oldAbsolute =
        std::filesystem::absolute(oldPath, ec).lexically_normal();
    if (ec) {
        return;
    }
    const std::filesystem::path newAbsolute =
        std::filesystem::absolute(newPath, ec).lexically_normal();
    if (ec) {
        return;
    }
    std::vector<std::filesystem::path> movedScripts;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        bool panelChanged = false;
        for (const SceneObject& snapshot : panel->scene.doc.Objects()) {
            SceneObject* object = panel->scene.doc.FindObject(snapshot.id);
            if (!object) {
                continue;
            }
            for (SceneScriptInstance& script : object->scripts) {
                if (script.path.empty()) {
                    continue;
                }
                const std::filesystem::path scriptAbsolute =
                    (root / platform::PathFromUtf8(script.path)).lexically_normal();
                const std::filesystem::path mapped =
                    TranslatePathPrefix(scriptAbsolute, oldAbsolute, newAbsolute).lexically_normal();
                if (SamePathIgnoringCase(mapped, scriptAbsolute)) {
                    continue;
                }
                std::error_code relativeEc;
                const std::filesystem::path relative =
                    std::filesystem::relative(mapped, root, relativeEc).lexically_normal();
                if (relativeEc || relative.empty() || relative.begin()->wstring() == L"..") {
                    continue;
                }
                scriptDiskState_.erase(script.path);
                script.path = platform::PathToUtf8(relative.generic_wstring());
                movedScripts.push_back(mapped);
                panelChanged = true;
            }
        }
        if (panelChanged) {
            MarkSceneDirty(*panel);
            CommitSceneHistory(*panel, "重命名脚本");
        }
    }
    if (!movedScripts.empty()) {
        HandleSavedScriptFiles(movedScripts);
    }
}

void EditorWorkspace::SyncCodeTabsForRename(const std::filesystem::path& oldPath,
                                            const std::filesystem::path& newPath) {
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            changed = panel->code->NotifyFilesRenamed(oldPath, newPath) > 0 || changed;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::SyncCodeTabsForRemoval(const std::filesystem::path& path) {
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            changed = panel->code->NotifyFilesRemoved(path) > 0 || changed;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::PruneCodeFiles() {
    if (time_ - lastCodeFileSyncTime_ < 0.4) {
        return;
    }
    lastCodeFileSyncTime_ = time_;
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::CodeEditor && panel->code) {
            changed = panel->code->SyncMissingFiles(projectRoot_) > 0 || changed;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::FinishPaste(Panel& panel, const std::filesystem::path& targetDirectory,
                                  const std::vector<std::filesystem::path>& destinations) {
    ExplorerState& state = panel.explorer;
    state.cache.clear();
    if (!targetDirectory.empty()) {
        state.expanded.insert(targetDirectory.wstring());
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
    SetExplorerSelectionPaths(panel, destinations);
    EnsureExplorerRowVisible(panel, state.selectedKey);
    RefreshOtherExplorers(panel.id);
}

void EditorWorkspace::PasteExplorerClipboard(Panel& panel) {
    if (panel.type != PanelType::FileExplorer || !panel.explorer.rootValid) {
        return;
    }
    const std::filesystem::path targetDirectory = ExplorerTargetDirectory(panel);
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return;
    }
    const uint32_t sequence = platform::ClipboardSequenceNumber();
    const bool internalUnchanged =
        !clipboardPaths_.empty() && sequence == clipboardSequenceAtCopy_;
    const bool systemChangedSinceInternal =
        clipboardSequenceAtCopy_ == 0 || sequence != clipboardSequenceAtCopy_;
    if (!internalUnchanged && systemChangedSinceInternal) {
        const std::vector<std::filesystem::path> external = platform::GetClipboardFilePaths();
        if (!external.empty()) {
            // Files/folders copied or cut in Windows Explorer are pasted as
            // recursive copies with unique names; the system clipboard is
            // left untouched so the user can paste them again.
            clipboardPaths_.clear();
            clipboardCut_ = false;
            clipboardSequenceAtCopy_ = 0;
            const std::vector<std::filesystem::path> sources = TopLevelPaths(external);
            std::vector<std::filesystem::path> destinations;
            for (const std::filesystem::path& rawSource : sources) {
                std::filesystem::path source = rawSource;
                std::error_code absoluteEc;
                const std::filesystem::path absolute =
                    std::filesystem::absolute(source, absoluteEc);
                if (!absoluteEc) {
                    source = absolute.lexically_normal();
                }
                std::error_code sourceEc;
                if (!std::filesystem::exists(source, sourceEc)) {
                    continue;
                }
                if (PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
                    // Never paste a folder into itself or one of its descendants.
                    continue;
                }
                const std::filesystem::path destination =
                    UniqueCopyTarget(source, targetDirectory);
                if (destination.empty()) {
                    continue;
                }
                std::error_code copyEc;
                std::filesystem::copy(source, destination,
                                      std::filesystem::copy_options::recursive, copyEc);
                if (copyEc) {
                    LogWarn("Failed to paste '%s' to '%s': %s",
                            platform::PathToUtf8(source).c_str(),
                            platform::PathToUtf8(destination).c_str(), copyEc.message().c_str());
                    std::error_code cleanupEc;
                    std::filesystem::remove_all(destination, cleanupEc);
                    continue;
                }
                destinations.push_back(destination);
            }
            if (!destinations.empty()) {
                FinishPaste(panel, targetDirectory, destinations);
                LogInfo("Pasted %zu item(s) from the system clipboard into '%s'",
                        destinations.size(), platform::PathToUtf8(targetDirectory).c_str());
            }
            return;
        }
    }
    if (clipboardPaths_.empty()) {
        return;
    }
    const bool cut = clipboardCut_;
    const std::vector<std::filesystem::path> sources = TopLevelPaths(clipboardPaths_);
    std::vector<std::filesystem::path> destinations;
    std::vector<std::filesystem::path> remaining;
    for (const std::filesystem::path& source : sources) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (!CanPastePathInto(source, targetDirectory, cut)) {
            remaining.push_back(source);
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            remaining.push_back(source);
            continue;
        }
        std::error_code opEc;
        if (cut) {
            std::filesystem::rename(source, destination, opEc);
            if (opEc) {
                LogWarn("Failed to move '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                remaining.push_back(source);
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
        } else {
            std::filesystem::copy(source, destination,
                                  std::filesystem::copy_options::recursive, opEc);
            if (opEc) {
                LogWarn("Failed to copy '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                std::error_code cleanupEc;
                std::filesystem::remove_all(destination, cleanupEc);
                remaining.push_back(source);
                continue;
            }
            remaining.push_back(source);
        }
        destinations.push_back(destination);
    }
    clipboardPaths_ = std::move(remaining);
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    if (!destinations.empty()) {
        FinishPaste(panel, targetDirectory, destinations);
    }
}

void EditorWorkspace::ConfirmInlineEdit(bool blur) {
    if (inlineEdit_.kind == InlineEditKind::None) {
        return;
    }
    Panel* panel = FindPanel(inlineEdit_.panelId);
    if (inlineEdit_.kind == InlineEditKind::SceneRename) {
        if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            ClearInlineEdit();
            return;
        }
        const int targetId = inlineEdit_.sceneTargetId;
        const std::string newName = inlineEdit_.text;
        std::string previousName;
        if (const SceneObject* object = panel->scene.doc.FindObject(targetId)) {
            previousName = object->name;
        } else if (const SceneCollection* collection = panel->scene.doc.FindCollection(targetId)) {
            previousName = collection->name;
        } else {
            ClearInlineEdit();
            return;
        }
        std::string error;
        bool renamed = false;
        if (panel->scene.doc.FindObject(targetId)) {
            renamed = panel->scene.doc.RenameObject(targetId, newName, error);
        } else {
            renamed = panel->scene.doc.RenameCollection(targetId, newName, error);
        }
        if (!renamed) {
            if (blur) {
                ClearInlineEdit();
            } else {
                inlineEdit_.error = error.empty() ? "重命名失败" : error;
            }
            return;
        }
        ClearInlineEdit();
        const SceneObject* renamedObject = panel->scene.doc.FindObject(targetId);
        const SceneCollection* renamedCollection = panel->scene.doc.FindCollection(targetId);
        const std::string finalName =
            renamedObject ? renamedObject->name
                          : (renamedCollection ? renamedCollection->name : previousName);
        if (finalName != previousName) {
            MarkSceneDirty(*panel);
            panel->scene.rowsDirty = true;
            RebuildOutlinerRows(*panel);
            EnsureOutlinerRowVisible(*panel, targetId);
            // Renaming through the inline outliner editor already committed
            // the new name, so an open name field must not overwrite it with
            // stale text on blur.
            if (propertyEdit_.panelId == panel->id &&
                propertyEdit_.objectId == targetId &&
                propertyEdit_.field == ScenePropertyField::Name) {
                propertyEdit_ = PropertyEditState{};
            }
            CommitSceneHistory(*panel, "重命名");
        }
        (void)panel->scene.lastClickTime;
        return;
    }
    if (!panel || panel->type != PanelType::FileExplorer) {
        ClearInlineEdit();
        return;
    }

    auto fail = [&](std::string message) {
        if (blur) {
            CancelInlineEdit();
        } else {
            inlineEdit_.error = std::move(message);
        }
    };

    const InlineEditKind kind = inlineEdit_.kind;
    if (kind == InlineEditKind::EditRoot) {
        const std::string trimmed = TrimAscii(inlineEdit_.text);
        if (trimmed.empty()) {
            fail("根目录路径不能为空");
            return;
        }
        const std::filesystem::path typed = platform::PathFromUtf8(trimmed);
        if (typed.empty()) {
            fail("根目录路径无效");
            return;
        }
        std::filesystem::path candidate;
        if (typed.is_absolute()) {
            candidate = NormalizeRoot(typed);
        } else {
            // Accept both paths relative to the project root ("src") and the
            // project-qualified form shown in the editor
            // ("MyProject\src", relative to the project's parent folder).
            bool projectQualified = false;
            if (!projectRoot_.empty() && !projectRoot_.filename().empty()) {
                const std::filesystem::path first = *typed.begin();
                if (SamePathIgnoringCase(first, projectRoot_.filename()) &&
                    !projectRoot_.parent_path().empty()) {
                    projectQualified = true;
                }
            }
            candidate = NormalizeRoot(projectQualified ? (projectRoot_.parent_path() / typed)
                                                       : (projectRoot_ / typed));
        }
        if (projectRoot_.empty() ||
            !PathIsInsideOrEqualIgnoringCase(candidate, projectRoot_)) {
            fail("根目录必须位于项目根目录内");
            return;
        }
        std::error_code ec;
        if (!std::filesystem::is_directory(candidate, ec)) {
            fail("目标目录不存在");
            return;
        }
        ClearInlineEdit();
        SetExplorerRoot(*panel, candidate);
        return;
    }

    std::string error;
    if (!ValidateEntryName(inlineEdit_.text, error)) {
        fail(std::move(error));
        return;
    }

    const std::filesystem::path namePath = platform::PathFromUtf8(inlineEdit_.text);
    if (kind == InlineEditKind::NewFile || kind == InlineEditKind::NewFolder) {
        const std::filesystem::path directory = inlineEdit_.targetPath;
        std::error_code ec;
        if (directory.empty() || !std::filesystem::is_directory(directory, ec)) {
            fail("目标文件夹不存在");
            return;
        }
        const std::filesystem::path target = directory / namePath;
        if (std::filesystem::exists(target, ec)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        if (kind == InlineEditKind::NewFile) {
            std::ofstream file(target, std::ios::binary);
            if (!file) {
                LogWarn("Failed to create file '%s'", platform::PathToUtf8(target).c_str());
                fail("无法创建文件（请检查名称或权限）");
                return;
            }
        } else if (!std::filesystem::create_directory(target, ec) || ec) {
            LogWarn("Failed to create folder '%s': %s", platform::PathToUtf8(target).c_str(),
                    ec.message().c_str());
            fail("无法创建文件夹（请检查名称或权限）");
            return;
        }
        ClearInlineEdit();
        FinishNewEntry(*panel, target, directory);
        return;
    }

    if (kind == InlineEditKind::Rename) {
        const std::filesystem::path oldPath = inlineEdit_.targetPath;
        std::error_code ec;
        if (!std::filesystem::exists(oldPath, ec)) {
            fail("原文件或文件夹已不存在");
            return;
        }
        const std::filesystem::path newPath = oldPath.parent_path() / namePath;
        if (newPath == oldPath) {
            CancelInlineEdit();
            return;
        }
        if (std::filesystem::exists(newPath, ec) && !SamePathIgnoringCase(oldPath, newPath)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        std::filesystem::rename(oldPath, newPath, ec);
        if (ec) {
            LogWarn("Failed to rename '%s' to '%s': %s", platform::PathToUtf8(oldPath).c_str(),
                    platform::PathToUtf8(newPath).c_str(), ec.message().c_str());
            fail("重命名失败（请检查权限或名称冲突）");
            return;
        }
        ClearInlineEdit();
        FinishRename(*panel, oldPath, newPath);
    }
}
