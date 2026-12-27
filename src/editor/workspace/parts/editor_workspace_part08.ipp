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

bool EditorWorkspace::ExpandExplorerPathForPreview(int panelId,
                                                   const std::filesystem::path& directory) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return false;
    }
    ExplorerState& state = panel->explorer;
    state.expanded.insert(directory.wstring());
    EnsureDirectoryLoaded(state, directory);
    RebuildExplorerRows(*panel);
    return true;
}

EditorWorkspace::Panel* EditorWorkspace::ShortcutTargetPanel() {
    // Keyboard shortcuts act on the panel under the pointer first (like
    // Blender editors), falling back to the focused panel. This keeps scene
    // outliner shortcuts working after clicking or right-clicking in another
    // panel (for example an explorer beside the scene editor) without
    // requiring an extra click inside the outliner first.
    if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
        if (hovered->type == PanelType::FileExplorer ||
            hovered->type == PanelType::SceneEditor) {
            return hovered;
        }
    }
    return FindPanel(activePanelId_);
}

bool EditorWorkspace::HandleCodeEditorInput(const UiInput& input) {
    if (input.mousePressedRight) {
        return false;
    }
    // A press on a panel divider is a layout drag, never a caret placement or
    // text-selection gesture. Let the splitter handler below start the resize.
    if (input.mousePressed && FindSplitterAt(mouseX_, mouseY_) >= 0) {
        return false;
    }
    Panel* pressedBodyCode = nullptr;
    if (input.mousePressed) {
        Panel* hit = PanelAt(mouseX_, mouseY_);
        if (hit && hit->type == PanelType::CodeEditor && hit->code &&
            CodeBodyRect(*hit).contains(mouseX_, mouseY_)) {
            pressedBodyCode = hit;
        }
    }
    Panel* target = pressedBodyCode ? pressedBodyCode : FindPanel(activePanelId_);
    if (!target || target->type != PanelType::CodeEditor || !target->code) {
        return false;
    }
    if (input.mousePressed && !pressedBodyCode) {
        // The press belongs to another panel or to this panel's drag title row.
        target->code->NotifyFocusLost();
        return false;
    }
    if (pressedBodyCode) {
        activePanelId_ = target->id;
    }
    const bool handled = target->code->Update(input, CodeBodyRect(*target), true);
    if (!handled) {
        return false;
    }
    RenumberTitles();
    ComputeLayout();
    LayoutActionMenu();
    LayoutModal();
    hoverSplitterIndex_ = -1;
    const int dirtyTab = target->code->TakePendingDirtyClose();
    if (dirtyTab >= 0) {
        StartUnsavedCodeModal(*target, dirtyTab);
    }
    cursor_ = target->code->Cursor();
    return true;
}

CursorType EditorWorkspace::Update(const UiInput& input) {
    PollRunProcessLog();
    {
        Panel* focusedPanel = FindPanel(activePanelId_);
        const int focusedSceneId =
            focusedPanel && focusedPanel->type == PanelType::SceneEditor &&
                    focusedPanel->scene.loaded
                ? focusedPanel->id
                : -1;
        if (focusedSceneId != lastFocusedScenePanelId_) {
            lastFocusedScenePanelId_ = focusedSceneId;
            if (focusedSceneId >= 0) {
                RequestPendingScriptSync();
            }
        }
    }
    PollScriptFileChanges(input.time);
    PollExplorerChanges(input.time);
    if (!pendingScriptSyncPaths_.empty()) {
        // Flush as soon as the window and a loaded scene editor are focused,
        // independently of how the panel/window focus transition happened.
        RequestPendingScriptSync();
    }
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    hoverSceneObjectId_ = -1;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor) {
            panel->scene.editHover = -1;
            panel->scene.uvHover = -1;
        }
    }
    time_ = input.time;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor) {
            RefreshSceneCameraPreview(*panel);
        }
    }
    if (lastFpsTime_ >= 0.0) {
        const double dt = input.time - lastFpsTime_;
        if (dt > 1.0e-4 && dt < 2.0) {
            const float instant = static_cast<float>(1.0 / dt);
            fps_ = fps_ <= 0.0f ? instant : fps_ + (instant - fps_) * 0.15f;
        }
    }
    lastFpsTime_ = input.time;
    if (sceneFly_.active) {
        // The pointer is captured while flying, so absolute cursor coordinates
        // are virtual and unrelated to the UI. Keep the UI anchored where the
        // mode started and consume every event in the navigation handler.
        mouseX_ = sceneFly_.anchorMouseX;
        mouseY_ = sceneFly_.anchorMouseY;
        hoverSceneObjectId_ = -1;
        for (auto& panel : panels_) {
            if (panel->type == PanelType::SceneEditor) {
                panel->scene.editHover = -1;
                panel->scene.uvHover = -1;
            }
        }
        UpdateSceneFlyNavigation(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        cursor_ = CursorType::Arrow;
        return cursor_;
    }
    AdvanceSceneViewAnimations(input.time);
    PruneMissingScenes();
    PruneCodeFiles();
    ComputeLayout();
    UpdateScenePointerWrap(input);
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer && panel->explorer.rowsDirty) {
            RebuildExplorerRows(*panel);
        } else if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
            NormalizeSceneMeshEditState(*panel);
            if (panel->scene.rowsDirty) {
                RebuildOutlinerRows(*panel);
            }
            ClampScenePropertiesScroll(*panel);
            ClampOutlinerScroll(*panel);
        }
    }
    LayoutActionMenu();
    LayoutModal();
    AdvanceAnimations(input.time);

    if (inlineEdit_.kind != InlineEditKind::None) {
        UpdateInlineEditInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (HasScenePropertyEdit()) {
        UpdateScenePropertyEditInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (propertyPopup_.kind != PropertyPopupKind::None) {
        UpdatePropertyPopupInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (modal_.kind != ModalKind::None) {
        UpdateModalInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (scriptOutputVisible_) {
        const ScriptOutputLayout outputLayout = ComputeScriptOutputLayout();
        if (outputLayout.drawer.contains(input.mouseX, input.mouseY)) {
            UpdateScriptOutputInput(input);
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            hoverSplitterIndex_ = -1;
            cursor_ = (outputLayout.tabCompile.contains(mouseX_, mouseY_) ||
                       outputLayout.tabDebug.contains(mouseX_, mouseY_) ||
                       outputLayout.close.contains(mouseX_, mouseY_))
                          ? CursorType::Hand
                          : CursorType::Arrow;
            return cursor_;
        }
    }

    if (actionMenu_.open) {
        if (input.mousePressedRight) {
            DismissActionMenu();
            if (!TryOpenContextMenu(mouseX_, mouseY_) &&
                !TryOpenOutlinerContextMenu(mouseX_, mouseY_)) {
                (void)TryOpenSceneContextMenu(mouseX_, mouseY_);
            }
        } else {
            UpdateActionMenuInput(input);
        }
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (sceneSubdivide_.active) {
        UpdateSceneSubdivideInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (transformModal_.active) {
        UpdateSceneTransformModal(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneTransformModal(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneExtrudeModal(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneSubdivide(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneFlyNavigation(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        cursor_ = CursorType::Arrow;
        return cursor_;
    }

    if (HandleSceneMeshEditInput(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    HandleSceneViewportInput(input);

    if (ContainsKey(input, GLFW_KEY_ESCAPE) &&
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
         sceneDragPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
         activeSplitter_.node != nullptr || activeSceneSplitter_.panelId >= 0 ||
         activeSceneSideSplitter_.panelId >= 0 || activeSceneUvSplitter_.panelId >= 0 ||
         sceneMarquee_.pressed ||
         press_.kind != PressKind::None)) {
        CancelDragState();
    }

    if (press_.kind == PressKind::None && MatchesShortcut(input, ShortcutAction::Save)) {
        Panel* target = nullptr;
        if (Panel* active = FindPanel(activePanelId_)) {
            if (active->type == PanelType::SceneEditor && !active->scenePath.empty() &&
                active->scene.loaded) {
                target = active;
            }
        }
        if (!target) {
            if (Panel* hovered = PanelAt(mouseX_, mouseY_)) {
                if (hovered->type == PanelType::SceneEditor && !hovered->scenePath.empty() &&
                    hovered->scene.loaded) {
                    target = hovered;
                }
            }
        }
        if (target) {
            (void)SaveScenePanel(*target);
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            UpdateHoverSplitter();
            UpdateCursor();
            return cursor_;
        }
    }

    // Scene editing history: Ctrl+Z undoes and Ctrl+Y redoes the latest
    // committed edit of the scene editor under the pointer (or the focused
    // one). Text fields and modal transforms consume their own keys first, so
    // these only fire between committed edits.
    if (press_.kind == PressKind::None && draggingPanelId_ < 0 &&
        draggingFilesPanelId_ < 0 && outlinerDragPanelId_ < 0 &&
        activeSplitter_.node == nullptr && activeSceneSplitter_.panelId < 0 &&
        activeSceneSideSplitter_.panelId < 0 && activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        const bool sceneHistoryTarget =
            panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded;
        const bool materialHistoryTarget =
            panel && panel->type == PanelType::MaterialGraph && panel->material;
        if (sceneHistoryTarget || materialHistoryTarget) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::Undo)) {
                handled = UndoSceneHistory(panel->id);
            } else if (MatchesShortcut(input, ShortcutAction::Redo)) {
                handled = RedoSceneHistory(panel->id);
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::FileExplorer) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::ExplorerNewFile)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                handled = StartExplorerAction(*panel, ExplorerAction::NewFile);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerNewFolder)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                handled = StartExplorerAction(*panel, ExplorerAction::NewFolder);
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        outlinerDragPanelId_ < 0 && activeSplitter_.node == nullptr &&
        activeSceneSplitter_.panelId < 0 && activeSceneSideSplitter_.panelId < 0 &&
        activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::OutlinerAddObject)) {
                // Like Blender's add menu: choose an object type first; no
                // object is created until an entry is clicked.
                float x = mouseX_;
                float y = mouseY_;
                if (!SceneFullBodyRect(*panel).contains(x, y)) {
                    const Rect outliner = SceneOutlinerRect(*panel);
                    x = outliner.center().x;
                    y = outliner.center().y;
                }
                press_ = PressState{};
                OpenOutlinerObjectMenu(*panel, x, y);
                handled = actionMenu_.open;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerNewCollection)) {
                handled = AddOutlinerNewCollection(*panel, -1) >= 0;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerSetChildObject)) {
                handled = TryOpenOutlinerParentMenu(*panel, mouseX_, mouseY_);
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::FileExplorer) {
            if (MatchesShortcut(input, ShortcutAction::ExplorerSelectAll)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                SelectAllExplorerRows(*panel);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerCopy)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                ExecuteExplorerAction(*panel, ExplorerAction::Copy);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerCut)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                ExecuteExplorerAction(*panel, ExplorerAction::Cut);
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerPaste)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                ExecuteExplorerAction(*panel, ExplorerAction::Paste);
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        outlinerDragPanelId_ < 0 && activeSplitter_.node == nullptr &&
        activeSceneSplitter_.panelId < 0 && activeSceneSideSplitter_.panelId < 0 &&
        activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::OutlinerSelectAll)) {
                SelectAllOutlinerRows(*panel);
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerCopy)) {
                CopyOrCutOutlinerSelection(*panel, false);
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerCut)) {
                CopyOrCutOutlinerSelection(*panel, true);
                handled = true;
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerPaste)) {
                PasteOutlinerClipboard(*panel);
                handled = true;
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::FileExplorer) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::ExplorerRename)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                const VisibleRow* selected = SelectedExplorerRow(*panel);
                if (selected) {
                    if (selected->root) {
                        StartInlineRootEdit(*panel);
                    } else {
                        StartInlineRename(*panel);
                    }
                    handled = inlineEdit_.kind != InlineEditKind::None;
                }
            } else if (MatchesShortcut(input, ShortcutAction::ExplorerDelete, true)) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
                if (!SelectedExplorerPaths(*panel).empty()) {
                    DeleteExplorerSelection(*panel, input.shift);
                    handled = true;
                }
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        outlinerDragPanelId_ < 0 && activeSplitter_.node == nullptr &&
        activeSceneSplitter_.panelId < 0 && activeSceneSideSplitter_.panelId < 0 &&
        activeSceneUvSplitter_.panelId < 0) {
        Panel* panel = ShortcutTargetPanel();
        if (panel && panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
            panel->scene.loaded) {
            bool handled = false;
            if (MatchesShortcut(input, ShortcutAction::OutlinerRename)) {
                handled = StartOutlinerRename(*panel, -1);
            } else if (MatchesShortcut(input, ShortcutAction::OutlinerDelete, true)) {
                if (OutlinerCanEditSelection(*panel)) {
                    DeleteOutlinerSelection(*panel);
                    handled = true;
                }
            }
            if (handled) {
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    if ((ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) &&
        !input.ctrl && !input.alt && draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr && press_.kind == PressKind::None &&
        !input.mousePressed && !input.mousePressedRight) {
        Panel* panel = FindPanel(activePanelId_);
        if (panel && panel->type == PanelType::FileExplorer) {
            const VisibleRow* selected = SelectedExplorerRow(*panel);
            if (selected && selected->isDirectory) {
                const std::wstring key = selected->key;
                const int row = FindExplorerRow(*panel, key);
                if (row >= 0) {
                    panel->explorer.typeAheadPrefix.clear();
                    panel->explorer.typeAheadTime = -10000.0;
                    ToggleExplorerRow(*panel, row);
                }
            } else if (selected) {
                const std::filesystem::path path = ExplorerRowPath(*panel, *selected);
                (void)OpenCodeFileInPanel(path);
            }
        } else if (panel && panel->type == PanelType::SceneEditor &&
                   !panel->scenePath.empty() && panel->scene.loaded) {
            const SceneUiState& state = panel->scene;
            int targetId = -1;
            if (state.activeObject >= 0 && state.selected.count(state.activeObject) > 0) {
                targetId = state.activeObject;
            } else if (state.activeCollection >= 0 &&
                       state.selected.count(state.activeCollection) > 0) {
                targetId = state.activeCollection;
            }
            const int row = targetId >= 0 ? FindOutlinerRow(*panel, targetId) : -1;
            if (row >= 0 && state.rows[row].expandable) {
                panel->scene.typeAheadPrefix.clear();
                panel->scene.typeAheadTime = -10000.0;
                ToggleOutlinerRow(*panel, row);
            }
        }
    }

    if ((ContainsKey(input, GLFW_KEY_UP) || ContainsKey(input, GLFW_KEY_DOWN)) &&
        !input.ctrl && !input.alt && draggingPanelId_ < 0 &&
        draggingFilesPanelId_ < 0 && activeSplitter_.node == nullptr &&
        press_.kind == PressKind::None && !input.mousePressed && !input.mousePressedRight) {
        Panel* panel = FindPanel(activePanelId_);
        if (panel && panel->type == PanelType::FileExplorer) {
            for (int key : input.keys) {
                if (key == GLFW_KEY_UP) {
                    HandleExplorerArrowKey(*panel, false, input.shift);
                } else if (key == GLFW_KEY_DOWN) {
                    HandleExplorerArrowKey(*panel, true, input.shift);
                }
            }
        } else if (panel && panel->type == PanelType::SceneEditor &&
                   !panel->scenePath.empty() && panel->scene.loaded) {
            for (int key : input.keys) {
                if (key == GLFW_KEY_UP) {
                    HandleOutlinerArrowKey(*panel, false, input.shift);
                } else if (key == GLFW_KEY_DOWN) {
                    HandleOutlinerArrowKey(*panel, true, input.shift);
                }
            }
        }
    }

    const bool explorerTypeAheadInput =
        !input.chars.empty() || ContainsKey(input, GLFW_KEY_BACKSPACE) ||
        ContainsKey(input, GLFW_KEY_ESCAPE);
    if (explorerTypeAheadInput && draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        activeSplitter_.node == nullptr && press_.kind == PressKind::None &&
        !input.mousePressed && !input.mousePressedRight && !input.ctrl && !input.alt) {
        Panel* panel = FindPanel(activePanelId_);
        if (panel && panel->type == PanelType::FileExplorer) {
            HandleExplorerTypeAhead(*panel, input);
        } else if (panel && panel->type == PanelType::SceneEditor &&
                   !panel->scenePath.empty() && panel->scene.loaded) {
            HandleOutlinerTypeAhead(*panel, input);
        }
    }

    // Material blueprint panels own their pointer/keyboard editing (wires,
    // sliders, text fields, popup menus). A handled event short-circuits the
    // workspace handlers below so the two editors never react to one gesture.
    const bool materialGestureFree =
        draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 && outlinerDragPanelId_ < 0 &&
        activeSplitter_.node == nullptr && activeSceneSplitter_.panelId < 0 &&
        activeSceneSideSplitter_.panelId < 0 && activeSceneUvSplitter_.panelId < 0 &&
        press_.kind == PressKind::None && inlineEdit_.kind == InlineEditKind::None &&
        !HasScenePropertyEdit() &&
        propertyPopup_.kind == PropertyPopupKind::None && modal_.kind == ModalKind::None &&
        !actionMenu_.open && !transformModal_.active;
    if (materialGestureFree) {
        for (auto& materialPanel : panels_) {
            if (materialPanel->type != PanelType::MaterialGraph || !materialPanel->material) {
                continue;
            }
            const Rect materialBody = MaterialBodyArea(materialPanel->rect, materialPanel->headerRect);
            if (input.mousePressed && materialBody.contains(mouseX_, mouseY_)) {
                activePanelId_ = materialPanel->id;
            }
            const bool handled = materialPanel->material->Update(input, materialBody);
            if (handled) {
                RenumberTitles();
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                cursor_ = materialPanel->material->Cursor();
                return cursor_;
            }
        }
        // Saving the blueprint under another file name switches its autosave
        // target; keep the panel title (file name with extension) in sync.
        RenumberTitles();
        if (HandleCodeEditorInput(input)) {
            return cursor_;
        }
    }

    if (input.mousePressedRight) {
        CancelDragState();
        for (auto& panel : panels_) {
            if (panel->type == PanelType::FileExplorer) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
            }
        }
        if (TryOpenContextMenu(mouseX_, mouseY_) ||
            TryOpenOutlinerContextMenu(mouseX_, mouseY_) ||
            TryOpenSceneContextMenu(mouseX_, mouseY_)) {
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            hoverSplitterIndex_ = -1;
            UpdateCursor();
            return cursor_;
        }
    }

    if (input.mousePressed) {
        CancelDragState();
        for (auto& panel : panels_) {
            if (panel->type == PanelType::FileExplorer) {
                panel->explorer.typeAheadPrefix.clear();
                panel->explorer.typeAheadTime = -10000.0;
            }
        }
        const int splitterIndex = FindSplitterAt(mouseX_, mouseY_);
        const int sceneSplitPanel = splitterIndex >= 0 ? -1 : SceneSplitterAt(mouseX_, mouseY_);
        const int sceneSideSplitPanel =
            (splitterIndex >= 0 || sceneSplitPanel >= 0) ? -1
                                                         : SceneHorizontalSplitterAt(mouseX_, mouseY_);
        const int sceneUvSplitPanel =
            (splitterIndex >= 0 || sceneSplitPanel >= 0 || sceneSideSplitPanel >= 0)
                ? -1
                : SceneMaterialUvSplitterAt(mouseX_, mouseY_);
        if (splitterIndex >= 0) {
            activeSplitter_ = splitters_[splitterIndex];
            if (activeSplitter_.horizontal) {
                const float dividerX =
                    activeSplitter_.hit.x + activeSplitter_.hit.w * 0.5f;
                activeSplitter_.grabOffset = mouseX_ - dividerX;
            } else {
                const float dividerY =
                    activeSplitter_.hit.y + activeSplitter_.hit.h * 0.5f;
                activeSplitter_.grabOffset = mouseY_ - dividerY;
            }
        } else if (sceneSplitPanel >= 0) {
            if (Panel* panel = FindPanel(sceneSplitPanel)) {
                activePanelId_ = panel->id;
                const Rect full = SceneFullBodyRect(*panel);
                const float dividerX =
                    full.x + full.w * ClampSceneViewRatio(*panel, panel->sceneViewRatio);
                activeSceneSplitter_.panelId = panel->id;
                activeSceneSplitter_.grabOffset = mouseX_ - dividerX;
            }
        } else if (sceneSideSplitPanel >= 0) {
            if (Panel* panel = FindPanel(sceneSideSplitPanel)) {
                activePanelId_ = panel->id;
                const float dividerY = SceneOutlinerRect(*panel).bottom();
                activeSceneSideSplitter_.panelId = panel->id;
                activeSceneSideSplitter_.grabOffset = mouseY_ - dividerY;
            }
        } else if (sceneUvSplitPanel >= 0) {
            if (Panel* panel = FindPanel(sceneUvSplitPanel)) {
                activePanelId_ = panel->id;
                const Rect dock = SceneMaterialUvPanelRect(*panel);
                activeSceneUvSplitter_.panelId = panel->id;
                activeSceneUvSplitter_.grabOffset = mouseX_ - dock.x;
            }
        } else if (Panel* panel = PanelAt(mouseX_, mouseY_)) {
            activePanelId_ = panel->id;
            if (panel->closeRect.contains(mouseX_, mouseY_)) {
                press_.kind = PressKind::Close;
                press_.panelId = panel->id;
            } else if (panel->headerRect.contains(mouseX_, mouseY_)) {
                press_.kind = PressKind::Header;
                press_.panelId = panel->id;
                headerDragStartX_ = mouseX_;
                headerDragStartY_ = mouseY_;
            } else if (panel->type == PanelType::FileExplorer &&
                       ExplorerTitleRect(*panel).contains(mouseX_, mouseY_)) {
                bool chevronPressed = false;
                if (!panel->explorer.rows.empty() &&
                    panel->explorer.rows[0].isDirectory) {
                    const Rect chevron = ExplorerChevronRect(panel->id, 0);
                    if (!chevron.empty() && chevron.contains(mouseX_, mouseY_)) {
                        press_.kind = PressKind::Chevron;
                        press_.panelId = panel->id;
                        press_.rowKey = panel->explorer.rows[0].key;
                        chevronPressed = true;
                    }
                }
                if (!chevronPressed) {
                    press_.kind = PressKind::ExplorerTitle;
                    press_.panelId = panel->id;
                    press_.rowKey = panel->explorer.rows.empty()
                                        ? std::wstring{}
                                        : panel->explorer.rows[0].key;
                    headerDragStartX_ = mouseX_;
                    headerDragStartY_ = mouseY_;
                }
            } else if (panel->type == PanelType::FileExplorer) {
                HandleExplorerPress(*panel, input);
            } else if (panel->type == PanelType::SceneEditor &&
                       !panel->scenePath.empty() && panel->scene.loaded) {
                if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
                    HandleOutlinerPress(*panel, input);
                } else if (ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
                    HandleScenePropertiesPress(*panel, input);
                } else if (SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
                    Vec3 gizmoDir;
                    if (!panel->view.cameraPreview.active &&
                        !SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
                        BeginSceneViewportSelection(*panel, input);
                    }
                }
            }
        }
    }
