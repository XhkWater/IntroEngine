// Workspace shortcut routing, code-editor input, and the main update loop.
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
    PollScriptCompile();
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
    // Overlays opened in the other window (main vs. floating panel) are
    // dismissed as soon as this window receives a pointer press, so a menu or
    // inline field left open there can never swallow input in this window.
    if (input.mousePressed || input.mousePressedRight) {
        if (actionMenu_.open && !PanelBelongsToTarget(actionMenu_.panelId)) {
            DismissActionMenu();
        }
        if (propertyPopup_.kind != PropertyPopupKind::None &&
            !PanelBelongsToTarget(propertyPopup_.panelId)) {
            propertyPopup_ = PropertyPopupState{};
        }
        if (inlineEdit_.kind != InlineEditKind::None &&
            !PanelBelongsToTarget(inlineEdit_.panelId)) {
            ClearInlineEdit();
        }
        if (HasScenePropertyEdit() && !PanelBelongsToTarget(propertyEdit_.panelId)) {
            ConfirmScenePropertyEdit(true);
        }
    }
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
    if (sceneFly_.active && PanelBelongsToTarget(sceneFly_.panelId)) {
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
        if (!PanelBelongsToTarget(panel->id)) {
            continue;
        }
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

    // Middle-clicking a panel's title bar closes that panel (VS Code style).
    // Handle it before sub-editors and overlays so it works even while another
    // editor owns keyboard focus or an inline edit is active.
    if (input.mousePressedMiddle) {
        if (Panel* panel = PanelAt(mouseX_, mouseY_)) {
            // File explorers have no separate headerRect: their pinned root row
            // doubles as the title bar (see ComputeLayout / ExplorerTitleRect).
            const Rect titleBar = panel->type == PanelType::FileExplorer
                                      ? ExplorerTitleRect(*panel)
                                      : panel->headerRect;
            if (titleBar.contains(mouseX_, mouseY_)) {
                CancelDragState();
                ClosePanelInternal(panel->id);
                RenumberTitles();
                ComputeLayout();
                LayoutActionMenu();
                LayoutModal();
                hoverSplitterIndex_ = -1;
                UpdateCursor();
                return cursor_;
            }
        }
    }

    AdvanceAnimations(input.time);
    UpdateSceneActionPlayback(input.time);

    if (HandleSceneActionOverlayInput(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (inlineEdit_.kind != InlineEditKind::None &&
        PanelBelongsToTarget(inlineEdit_.panelId)) {
        UpdateInlineEditInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (HasScenePropertyEdit() && PanelBelongsToTarget(propertyEdit_.panelId)) {
        UpdateScenePropertyEditInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (propertyPopup_.kind != PropertyPopupKind::None &&
        PanelBelongsToTarget(propertyPopup_.panelId)) {
        UpdatePropertyPopupInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (modal_.kind != ModalKind::None && PanelBelongsToTarget(modal_.panelId)) {
        UpdateModalInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (scriptOutputVisible_ && targetContainer_ == 0) {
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

    if (actionMenu_.open && PanelBelongsToTarget(actionMenu_.panelId)) {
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

    // Embedded terminal panels own their pointer / keyboard input. Each panel
    // hosts one or more hidden cmd sessions shown as VS Code-style tabs on the
    // right edge; the active terminal receives keys, clicking a terminal body
    // focuses it, and background sessions keep draining their ConPTY output.
    for (size_t panelIndex = 0; panelIndex < panels_.size(); ++panelIndex) {
        Panel* terminalPanel = panels_[panelIndex].get();
        if (terminalPanel->type != PanelType::Terminal || terminalPanel->terminals.empty() ||
            !PanelBelongsToTarget(terminalPanel->id)) {
            continue;
        }
        const TerminalTabLayout tabs = ComputeTerminalTabLayout(*terminalPanel);
        if (tabs.content.w <= 1.0f || tabs.content.h <= 1.0f) {
            continue;
        }
        const int panelId = terminalPanel->id;
        auto pollTerminalSessions = [&]() {
            UiInput pollInput;
            pollInput.time = input.time;
            pollInput.mouseX = -100000.0f;
            pollInput.mouseY = -100000.0f;
            for (auto& session : terminalPanel->terminals) {
                if (session.terminal) {
                    (void)session.terminal->Update(pollInput, tabs.content, false);
                }
            }
        };

        // Dragging the vertical tab-list scrollbar thumb.
        if (terminalPanel->terminalTabScrollDragging) {
            if (input.mouseDown) {
                const int maxScroll =
                    std::max(0, tabs.totalTabs - std::max(1, tabs.visibleRows));
                const float trackSpan = tabs.scrollbarTrack.h - tabs.scrollbarThumb.h;
                if (trackSpan > 0.5f) {
                    const float deltaY = mouseY_ - terminalPanel->terminalTabDragStartY;
                    const int delta = static_cast<int>(
                        std::lround(deltaY / trackSpan * static_cast<float>(maxScroll)));
                    terminalPanel->terminalTabScroll =
                        std::clamp(terminalPanel->terminalTabDragStartScroll + delta, 0,
                                   maxScroll);
                }
                pollTerminalSessions();
                cursor_ = CursorType::Arrow;
                return cursor_;
            }
            terminalPanel->terminalTabScrollDragging = false;
        }

        // Draggable divider between the terminal content and the tab strip.
        bool dividerCursor = false;
        if (terminalTabsResizePanel_ == panelId) {
            if (input.mouseDown) {
                const float maxWidth = std::max(S(84.0f), tabs.body.w - S(180.0f));
                const float width = std::clamp(tabs.body.right() - mouseX_, S(84.0f), maxWidth);
                if (tabs.body.w > 1.0f) {
                    terminalPanel->terminalTabsRatio =
                        std::clamp(width / tabs.body.w, 0.05f, 0.6f);
                }
                pollTerminalSessions();
                cursor_ = CursorType::ResizeHorizontal;
                return cursor_;
            }
            terminalTabsResizePanel_ = -1;
        } else if (tabs.divider.w > 1.0f && tabs.divider.contains(mouseX_, mouseY_)) {
            dividerCursor = true;
            if (input.mousePressed) {
                terminalTabsResizePanel_ = panelId;
                pollTerminalSessions();
                cursor_ = CursorType::ResizeHorizontal;
                return cursor_;
            }
        }
        if (dividerCursor) {
            pollTerminalSessions();
            cursor_ = CursorType::ResizeHorizontal;
            return cursor_;
        }

        // Mouse wheel over the tab strip scrolls the vertical tab list.
        if (tabs.strip.w > 1.0f && tabs.strip.contains(mouseX_, mouseY_) &&
            std::fabs(input.scrollY) > 0.0001f) {
            int delta = static_cast<int>(std::lround(input.scrollY * 3.0f));
            if (delta == 0) {
                delta = input.scrollY > 0.0f ? 1 : -1;
            }
            const int maxScroll = std::max(0, tabs.totalTabs - std::max(1, tabs.visibleRows));
            terminalPanel->terminalTabScroll =
                std::clamp(tabs.firstTab - delta, 0, maxScroll);
            pollTerminalSessions();
            cursor_ = CursorType::Arrow;
            return cursor_;
        }

        // Right-hand tab strip: select a session, close one (the last close
        // closes the panel), add a new hidden cmd session or drag the scrollbar.
        if (tabs.strip.w > 1.0f && input.mousePressed &&
            tabs.strip.contains(mouseX_, mouseY_)) {
            if (tabs.scrollbarTrack.w > 1.0f && tabs.scrollbarTrack.contains(mouseX_, mouseY_)) {
                const int maxScroll =
                    std::max(0, tabs.totalTabs - std::max(1, tabs.visibleRows));
                if (tabs.scrollbarThumb.contains(mouseX_, mouseY_)) {
                    terminalPanel->terminalTabScrollDragging = true;
                    terminalPanel->terminalTabDragStartY = mouseY_;
                    terminalPanel->terminalTabDragStartScroll = tabs.firstTab;
                } else {
                    const float trackSpan = tabs.scrollbarTrack.h - tabs.scrollbarThumb.h;
                    if (trackSpan > 0.5f) {
                        const float frac = (mouseY_ - tabs.scrollbarTrack.y -
                                            tabs.scrollbarThumb.h * 0.5f) / trackSpan;
                        terminalPanel->terminalTabScroll =
                            std::clamp(static_cast<int>(std::lround(frac * maxScroll)), 0,
                                       maxScroll);
                    }
                }
                pollTerminalSessions();
                cursor_ = CursorType::Arrow;
                return cursor_;
            }
            bool handledTabs = false;
            bool closedPanel = false;
            for (int slot = 0; slot < static_cast<int>(tabs.tabs.size()); ++slot) {
                const int index = tabs.firstTab + slot;
                if (index < 0 || index >= static_cast<int>(terminalPanel->terminals.size())) {
                    continue;
                }
                if (tabs.closes[static_cast<size_t>(slot)].contains(mouseX_, mouseY_)) {
                    if (terminalPanel->terminals.size() > 1) {
                        terminalPanel->terminals.erase(terminalPanel->terminals.begin() + index);
                        if (terminalPanel->activeTerminal >=
                            static_cast<int>(terminalPanel->terminals.size())) {
                            terminalPanel->activeTerminal =
                                static_cast<int>(terminalPanel->terminals.size()) - 1;
                        } else if (terminalPanel->activeTerminal > index) {
                            --terminalPanel->activeTerminal;
                        }
                        activePanelId_ = panelId;
                    } else {
                        ClosePanelInternal(panelId);
                        closedPanel = true;
                    }
                    handledTabs = true;
                    break;
                }
                if (tabs.tabs[static_cast<size_t>(slot)].contains(mouseX_, mouseY_)) {
                    terminalPanel->activeTerminal = index;
                    activePanelId_ = panelId;
                    handledTabs = true;
                    break;
                }
            }
            if (!handledTabs && tabs.addButton.w > 1.0f && tabs.addButton.h > 1.0f &&
                tabs.addButton.contains(mouseX_, mouseY_)) {
                if (static_cast<int>(terminalPanel->terminals.size()) < kMaxTerminalTabs) {
                    AddTerminalSessionToPanel(*terminalPanel);
                    terminalPanel->activeTerminal =
                        static_cast<int>(terminalPanel->terminals.size()) - 1;
                    activePanelId_ = panelId;
                }
                handledTabs = true;
            }
            if (!handledTabs) {
                // Clicking empty strip space only focuses the terminal panel.
                activePanelId_ = panelId;
            }
            if (!closedPanel) {
                EnsureTerminalTabVisible(*terminalPanel);
            }
            RenumberTitles();
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            hoverSplitterIndex_ = -1;
            cursor_ = CursorType::Arrow;
            return cursor_;
        }

        const int activeIndex =
            std::clamp(terminalPanel->activeTerminal, 0,
                       static_cast<int>(terminalPanel->terminals.size()) - 1);
        bool terminalFocused = terminalPanel->id == activePanelId_;
        if (input.mousePressed && tabs.content.contains(mouseX_, mouseY_) && !terminalFocused) {
            activePanelId_ = terminalPanel->id;
            terminalFocused = true;
        }
        // Background sessions keep polling their ConPTY output and follow the
        // current content rectangle so switching tabs never shows a stale grid.
        UiInput pollInput;
        pollInput.time = input.time;
        pollInput.mouseX = -100000.0f;
        pollInput.mouseY = -100000.0f;
        for (int i = 0; i < static_cast<int>(terminalPanel->terminals.size()); ++i) {
            if (i == activeIndex) {
                continue;
            }
            Terminal* background =
                terminalPanel->terminals[static_cast<size_t>(i)].terminal.get();
            if (background) {
                (void)background->Update(pollInput, tabs.content, false);
            }
        }
        Terminal* activeTerminal =
            terminalPanel->terminals[static_cast<size_t>(activeIndex)].terminal.get();
        if (activeTerminal && activeTerminal->Update(input, tabs.content, terminalFocused)) {
            RenumberTitles();
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            hoverSplitterIndex_ = -1;
            cursor_ = tabs.content.contains(mouseX_, mouseY_) ? CursorType::IBeam
                                                             : CursorType::Arrow;
            return cursor_;
        }
        if (tabs.strip.w > 1.0f && tabs.strip.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Arrow;
            return cursor_;
        }
    }

    if (sceneSubdivide_.active && PanelBelongsToTarget(sceneSubdivide_.panelId)) {
        UpdateSceneSubdivideInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (sceneKnife_.active && PanelBelongsToTarget(sceneKnife_.panelId)) {
        UpdateSceneKnifeInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (sceneDeleteMenu_.open && PanelBelongsToTarget(sceneDeleteMenu_.panelId)) {
        UpdateSceneDeleteMenuInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (sceneSeparateMenu_.open && PanelBelongsToTarget(sceneSeparateMenu_.panelId)) {
        UpdateSceneMeshSeparateMenuInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (scenePrimitivePanel_.active && PanelBelongsToTarget(scenePrimitivePanel_.panelId)) {
        UpdateScenePrimitivePanelInput(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (sceneUiTextResize_.active && PanelBelongsToTarget(sceneUiTextResize_.panelId)) {
        UpdateSceneUiTextResize(input);
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (transformModal_.active && PanelBelongsToTarget(transformModal_.panelId)) {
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

    if (TryStartSceneKnife(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneConnectVertexPath(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (TryStartSceneProjectionCut(input)) {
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

    if (HandleSceneActionKeys(input)) {
        ComputeLayout();
        LayoutActionMenu();
        LayoutModal();
        hoverSplitterIndex_ = -1;
        UpdateCursor();
        return cursor_;
    }

    if (ContainsKey(input, GLFW_KEY_ESCAPE) &&
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
         sceneDragPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
         activeSplitter_.node != nullptr || activeSceneSplitter_.panelId >= 0 ||
         activeSceneSideSplitter_.panelId >= 0 || activeSceneUvSplitter_.panelId >= 0 ||
         activeSceneActionSplitter_.panelId >= 0 || sceneMarquee_.pressed ||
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
        activeSceneSideSplitter_.panelId < 0 && activeSceneUvSplitter_.panelId < 0 &&
        activeSceneActionSplitter_.panelId < 0) {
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
        activeSceneUvSplitter_.panelId < 0 && activeSceneActionSplitter_.panelId < 0) {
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
        activeSceneUvSplitter_.panelId < 0 && activeSceneActionSplitter_.panelId < 0) {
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
        activeSceneUvSplitter_.panelId < 0 && activeSceneActionSplitter_.panelId < 0) {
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
                (void)OpenPathFromExplorer(path);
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

    // 视图 menu shortcuts (F1..F5 by default) open panels from anywhere the
    // key was not consumed locally (F2 still renames in the explorer/outliner).
    if (draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
        outlinerDragPanelId_ < 0 && activeSplitter_.node == nullptr &&
        activeSceneSplitter_.panelId < 0 && activeSceneSideSplitter_.panelId < 0 &&
        activeSceneUvSplitter_.panelId < 0 && activeSceneActionSplitter_.panelId < 0 &&
        press_.kind == PressKind::None && !input.mousePressed && !input.mousePressedRight) {
        PanelType viewPanel = PanelType::FileExplorer;
        bool openViewPanel = false;
        if (MatchesShortcut(input, ShortcutAction::ViewExplorer)) {
            viewPanel = PanelType::FileExplorer;
            openViewPanel = true;
        } else if (MatchesShortcut(input, ShortcutAction::ViewCode)) {
            viewPanel = PanelType::CodeEditor;
            openViewPanel = true;
        } else if (MatchesShortcut(input, ShortcutAction::ViewScene)) {
            viewPanel = PanelType::SceneEditor;
            openViewPanel = true;
        } else if (MatchesShortcut(input, ShortcutAction::ViewMaterial)) {
            viewPanel = PanelType::MaterialGraph;
            openViewPanel = true;
        } else if (MatchesShortcut(input, ShortcutAction::ViewTerminal)) {
            viewPanel = PanelType::Terminal;
            openViewPanel = true;
        }
        if (openViewPanel) {
            (void)OpenPanel(viewPanel);
            ComputeLayout();
            LayoutActionMenu();
            LayoutModal();
            hoverSplitterIndex_ = -1;
            UpdateCursor();
            return cursor_;
        }
    }

    // Material blueprint panels own their pointer/keyboard editing (wires,
    // sliders, text fields, popup menus). A handled event short-circuits the
    // workspace handlers below so the two editors never react to one gesture.
    const bool materialGestureFree =
        draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 && outlinerDragPanelId_ < 0 &&
        activeSplitter_.node == nullptr && activeSceneSplitter_.panelId < 0 &&
        activeSceneSideSplitter_.panelId < 0 && activeSceneUvSplitter_.panelId < 0 &&
        activeSceneActionSplitter_.panelId < 0 &&
        press_.kind == PressKind::None && inlineEdit_.kind == InlineEditKind::None &&
        !HasScenePropertyEdit() &&
        propertyPopup_.kind == PropertyPopupKind::None && modal_.kind == ModalKind::None &&
        !actionMenu_.open && !transformModal_.active;
    if (materialGestureFree) {
        for (auto& materialPanel : panels_) {
            if (materialPanel->type != PanelType::MaterialGraph || !materialPanel->material ||
                !PanelBelongsToTarget(materialPanel->id)) {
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
            // Clicking anywhere outside an open action dropdown (selector or
            // list) dismisses it before the click reaches its target.
            if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
                panel->sceneAction.actionDropdownOpen) {
                const SceneObject* object =
                    panel->scene.doc.FindObject(panel->scene.activeObject);
                const int boneCount =
                    object ? static_cast<int>(object->bones.size()) : 0;
                const SceneActionLayoutRects layout = ComputeSceneActionLayout(
                    SceneActionDockRect(*panel), scale_, panel->sceneAction.collapsed,
                    boneCount);
                const int count =
                    static_cast<int>(panel->scene.doc.Actions().size());
                const int first =
                    SceneActionDropdownFirstIndex(panel->sceneAction, count);
                const int visible =
                    std::min(count - first, kSceneActionDropdownMaxItems);
                const Rect panelRect =
                    layout.valid ? SceneActionDropdownPanelRect(layout, scale_, visible)
                                 : Rect{};
                const bool onButton = layout.valid &&
                                      layout.actionButton.contains(mouseX_, mouseY_);
                const bool onList = panelRect.w > 0.0f &&
                                    panelRect.contains(mouseX_, mouseY_);
                if (!onButton && !onList) {
                    panel->sceneAction.actionDropdownOpen = false;
                }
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
        const int sceneActionSplitPanel =
            (splitterIndex >= 0 || sceneSplitPanel >= 0 || sceneSideSplitPanel >= 0 ||
             sceneUvSplitPanel >= 0)
                ? -1
                : SceneActionSplitterAt(mouseX_, mouseY_);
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
        } else if (sceneActionSplitPanel >= 0) {
            if (Panel* panel = FindPanel(sceneActionSplitPanel)) {
                activePanelId_ = panel->id;
                const Rect dock = SceneActionDockRect(*panel);
                activeSceneActionSplitter_.panelId = panel->id;
                activeSceneActionSplitter_.grabOffset = mouseY_ - dock.y;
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
                const Rect actionDock = SceneActionDockRect(*panel);
                if (actionDock.w > 0.0f && actionDock.contains(mouseX_, mouseY_)) {
                    HandleSceneActionPress(*panel, input);
                } else if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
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

    // Each window only drives the splitters it owns. A floating window's
    // update pass must never clear or resize a splitter that the main window
    // is currently dragging (and vice versa).
    if (activeSceneSplitter_.panelId >= 0 &&
        PanelBelongsToTarget(activeSceneSplitter_.panelId)) {
        if (input.mouseDown) {
            UpdateSceneSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSceneSplitter_ = SceneSplitterState{};
        }
    }
    if (activeSplitter_.node && activeSplitter_.containerId == targetContainer_) {
        if (input.mouseDown) {
            UpdateSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSplitter_ = SplitterHit{};
        }
    }
    if (activeSceneSideSplitter_.panelId >= 0 &&
        PanelBelongsToTarget(activeSceneSideSplitter_.panelId)) {
        if (input.mouseDown) {
            UpdateSceneHorizontalSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSceneSideSplitter_ = SceneSideSplitterState{};
        }
    }
    if (activeSceneUvSplitter_.panelId >= 0 &&
        PanelBelongsToTarget(activeSceneUvSplitter_.panelId)) {
        if (input.mouseDown) {
            UpdateSceneMaterialUvSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSceneUvSplitter_ = SceneSplitterState{};
        }
    }
    if (activeSceneActionSplitter_.panelId >= 0 &&
        PanelBelongsToTarget(activeSceneActionSplitter_.panelId)) {
        if (input.mouseDown) {
            UpdateSceneActionSplitterDrag(input);
        } else if (!input.mouseReleased) {
            activeSceneActionSplitter_ = SceneSideSplitterState{};
        }
    }
    for (auto& actionPanel : panels_) {
        if (actionPanel->type != PanelType::SceneEditor || !actionPanel->sceneAction.scrubbing ||
            !PanelBelongsToTarget(actionPanel->id)) {
            continue;
        }
        if (input.mouseDown) {
            const SceneActionLayoutRects layout = ComputeSceneActionLayout(
                SceneActionDockRect(*actionPanel), scale_, actionPanel->sceneAction.collapsed);
            if (layout.timeline.w > 0.0f) {
                actionPanel->sceneAction.playhead =
                    SceneActionFrameAtX(layout.timeline, mouseX_);
                ApplySceneActionAnimation(*actionPanel);
            }
        } else {
            // The button-up frame itself (and any later idle frame) ends the
            // drag; otherwise the next click would keep scrubbing.
            actionPanel->sceneAction.scrubbing = false;
        }
    }

    if ((press_.kind == PressKind::Header || press_.kind == PressKind::ExplorerTitle) &&
        input.mouseDown) {
        const float dx = mouseX_ - headerDragStartX_;
        const float dy = mouseY_ - headerDragStartY_;
        const float threshold = S(kPanelDragThreshold);
        if (dx * dx + dy * dy >= threshold * threshold) {
            if (Panel* panel = FindPanel(press_.panelId)) {
                draggingPanelId_ = panel->id;
                headerDragGrabX_ = headerDragStartX_ - panel->rect.x;
                headerDragGrabY_ = headerDragStartY_ - panel->rect.y;
                press_ = PressState{};
            }
        }
    }

    // Dragging a panel title row out of its window (or into another window)
    // tears the panel out immediately: a new floating window takes over under
    // the pointer and keeps following it until the button is released, where
    // it docks into whichever window is under the pointer.
    if (draggingPanelId_ >= 0 && input.mouseDown) {
        const bool outsideViewport = mouseX_ < 0.0f || mouseY_ < 0.0f ||
                                     mouseX_ > width_ || mouseY_ > height_;
        const bool overOtherWindow =
            !outsideViewport && onCursorOverOtherWindow &&
            onCursorOverOtherWindow(targetContainer_) >= 0;
        if (outsideViewport || overOtherWindow) {
            const int draggedId = draggingPanelId_;
            const float grabX = headerDragGrabX_;
            const float grabY = headerDragGrabY_;
            const Panel* dragged = FindPanel(draggedId);
            const float panelWidth = dragged ? dragged->rect.w : 0.0f;
            const float panelHeight = dragged ? dragged->rect.h : 0.0f;
            draggingPanelId_ = -1;
            dropTargetId_ = -1;
            dropZone_ = DropZone::None;
            press_ = PressState{};
            const int newContainer = CreateFloatingContainer(draggedId);
            if (newContainer >= 0 && onFloatPanelRequested) {
                onFloatPanelRequested(draggedId, newContainer, grabX, grabY, panelWidth,
                                      panelHeight, true);
            }
        }
    }

    if (press_.kind == PressKind::Row && input.mouseDown) {
        const float dx = mouseX_ - rowDragStartX_;
        const float dy = mouseY_ - rowDragStartY_;
        const float threshold = S(kPanelDragThreshold);
        if (dx * dx + dy * dy >= threshold * threshold) {
            if (Panel* panel = FindPanel(press_.panelId)) {
                if (panel->type == PanelType::FileExplorer) {
                    const int row = FindExplorerRow(*panel, press_.rowKey);
                    if (row >= 1 &&
                        panel->explorer.selectedKeys.count(press_.rowKey) == 0) {
                        SelectSingleExplorerRow(*panel, row);
                    }
                    draggingFiles_ = SelectedExplorerPaths(*panel);
                    if (!draggingFiles_.empty()) {
                        draggingFilesPanelId_ = panel->id;
                        UpdateFileDropTarget();
                    }
                }
                press_ = PressState{};
            }
        }
    }

    if (press_.kind == PressKind::OutlinerRow && input.mouseDown &&
        outlinerDragPanelId_ < 0) {
        const float dx = mouseX_ - rowDragStartX_;
        const float dy = mouseY_ - rowDragStartY_;
        const float threshold = S(kPanelDragThreshold);
        if (dx * dx + dy * dy >= threshold * threshold) {
            if (Panel* panel = FindPanel(press_.panelId)) {
                if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
                    StartOutlinerDrag(*panel);
                }
            }
            press_ = PressState{};
        }
    }

    if (press_.kind == PressKind::BoneRow && input.mouseDown &&
        boneDragPanelId_ < 0) {
        const float dx = mouseX_ - rowDragStartX_;
        const float dy = mouseY_ - rowDragStartY_;
        const float threshold = S(kPanelDragThreshold);
        if (dx * dx + dy * dy >= threshold * threshold) {
            if (Panel* panel = FindPanel(press_.panelId)) {
                if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
                    boneDragPanelId_ = panel->id;
                    boneDragObjectId_ = panel->scene.activeObject;
                    boneDragIndex_ = press_.boneIndex;
                    boneDropTargetIndex_ = -2;
                    boneDropValid_ = false;
                    UpdateBoneDropTarget();
                }
            }
            press_ = PressState{};
        }
    }

    if (draggingPanelId_ >= 0 && (input.mouseDown || input.mouseReleased)) {
        UpdateDropTarget();
    }
    if (draggingFilesPanelId_ >= 0 && (input.mouseDown || input.mouseReleased)) {
        UpdateFileDropTarget();
    }
    if (outlinerDragPanelId_ >= 0 && (input.mouseDown || input.mouseReleased)) {
        UpdateOutlinerDropTarget();
    }
    if (boneDragPanelId_ >= 0 && (input.mouseDown || input.mouseReleased)) {
        UpdateBoneDropTarget();
    }

    UpdateSceneViewportSelection(input);
    if (input.mouseReleased) {
        FinishSceneViewportSelection(input);
    }

    if (std::fabs(input.scrollY) > 0.0001f && draggingPanelId_ < 0 &&
        draggingFilesPanelId_ < 0 && boneDragPanelId_ < 0 &&
        activeSplitter_.node == nullptr) {
        if (Panel* panel = PanelAt(mouseX_, mouseY_)) {
            if (panel->type == PanelType::FileExplorer) {
                ScrollExplorer(*panel, -input.scrollY * S(64.0f));
            } else if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty() &&
                       panel->scene.loaded) {
                if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
                    ScrollOutliner(*panel, -input.scrollY * S(64.0f));
                } else if (ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
                    ScrollSceneProperties(*panel, -input.scrollY * S(48.0f));
                }
            }
        }
    }

    if (input.mouseReleased) {
        if (activeSceneSplitter_.panelId >= 0) {
            activeSceneSplitter_ = SceneSplitterState{};
            press_ = PressState{};
        } else if (activeSceneSideSplitter_.panelId >= 0) {
            activeSceneSideSplitter_ = SceneSideSplitterState{};
            press_ = PressState{};
        } else if (activeSceneUvSplitter_.panelId >= 0) {
            activeSceneUvSplitter_ = SceneSplitterState{};
            press_ = PressState{};
        } else if (activeSceneActionSplitter_.panelId >= 0) {
            activeSceneActionSplitter_ = SceneSideSplitterState{};
            press_ = PressState{};
        } else if (activeSplitter_.node) {
            activeSplitter_ = SplitterHit{};
            press_ = PressState{};
        } else if (draggingPanelId_ >= 0) {
            const int draggedId = draggingPanelId_;
            const int targetId = dropTargetId_;
            const DropZone zone = dropZone_;
            const float grabX = headerDragGrabX_;
            const float grabY = headerDragGrabY_;
            draggingPanelId_ = -1;
            dropTargetId_ = -1;
            dropZone_ = DropZone::None;
            press_ = PressState{};
            // Releasing outside this window (or over another window) tears the
            // panel out: the host either docks it into the window under the
            // pointer or opens a new floating window for it.
            const bool outsideViewport = mouseX_ < 0.0f || mouseY_ < 0.0f ||
                                         mouseX_ > width_ || mouseY_ > height_;
            const bool overOtherWindow =
                !outsideViewport && onCursorOverOtherWindow &&
                onCursorOverOtherWindow(targetContainer_) >= 0;
            if (outsideViewport || overOtherWindow) {
                const Panel* dragged = FindPanel(draggedId);
                const float panelWidth = dragged ? dragged->rect.w : 0.0f;
                const float panelHeight = dragged ? dragged->rect.h : 0.0f;
                const int newContainer = CreateFloatingContainer(draggedId);
                if (newContainer >= 0 && onFloatPanelRequested) {
                    onFloatPanelRequested(draggedId, newContainer, grabX, grabY, panelWidth,
                                          panelHeight, false);
                }
            } else if (targetId >= 0 && zone != DropZone::None) {
                PerformDrop(draggedId, targetId, zone);
            }
        } else if (draggingFilesPanelId_ >= 0) {
            const int targetPanelId = fileDropPanelId_;
            const std::filesystem::path targetDir = fileDropDir_;
            const FileDropKind targetKind = fileDropKind_;
            const int targetRendererIndex = fileDropRendererIndex_;
            const int targetObjectId = fileDropObjectId_;
            const int targetNodeId = fileDropNodeId_;
            fileDropPanelId_ = -1;
            fileDropKey_.clear();
            fileDropDir_.clear();
            fileDropKind_ = FileDropKind::None;
            fileDropRendererIndex_ = -1;
            fileDropObjectId_ = -1;
            fileDropNodeId_ = -1;
            Panel* sceneViewDropPanel = nullptr;
            const bool singleSceneFile =
                draggingFiles_.size() == 1 && IsSceneFilePath(draggingFiles_.front());
            if (targetPanelId >= 0) {
                if (Panel* targetPanel = FindPanel(targetPanelId)) {
                    if (targetKind == FileDropKind::SceneRendererMaterial &&
                        targetPanel->type == PanelType::SceneEditor) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsMaterialFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                std::string error;
                                if (SetSceneMeshRendererMaterialFile(
                                        targetPanel->id, targetObjectId, targetRendererIndex,
                                        source, &error)) {
                                    activePanelId_ = targetPanel->id;
                                } else {
                                    LogWarn("Could not assign dragged material '%s': %s",
                                            platform::PathToUtf8(source).c_str(), error.c_str());
                                }
                                break;
                            }
                        }
                    } else if (targetKind == FileDropKind::SceneScript &&
                               targetPanel->type == PanelType::SceneEditor) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsScriptFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                if (AttachScriptFileToSceneObject(*targetPanel, targetObjectId,
                                                                  source)) {
                                    activePanelId_ = targetPanel->id;
                                }
                                break;
                            }
                        }
                    } else if (targetKind == FileDropKind::MaterialImage &&
                               targetPanel->type == PanelType::MaterialGraph &&
                               targetPanel->material) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsImageFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                std::string error;
                                if (!SetMaterialImagePath(targetPanel->id, targetNodeId, source,
                                                          &error)) {
                                    LogWarn("Could not apply dragged image '%s': %s",
                                            platform::PathToUtf8(source).c_str(), error.c_str());
                                }
                                break;
                            }
                        }
                    } else if (targetKind == FileDropKind::CodePanel &&
                               targetPanel->type == PanelType::CodeEditor &&
                               targetPanel->code) {
                        // Files dragged from the explorer onto a code editor
                        // open as tabs there (the double-click shortcut is
                        // intentionally gone).
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (!std::filesystem::is_regular_file(source, sourceEc)) {
                                continue;
                            }
                            std::string error;
                            if (targetPanel->code->OpenFile(source, &error)) {
                                activePanelId_ = targetPanel->id;
                            } else {
                                LogWarn("Could not open dropped code file '%s': %s",
                                        platform::PathToUtf8(source).c_str(), error.c_str());
                            }
                        }
                    } else if (targetPanel->type == PanelType::SceneEditor) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsSceneFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                BindScene(*targetPanel, source);
                                activePanelId_ = targetPanel->id;
                                break;
                            }
                        }
                    } else if (targetPanel->type == PanelType::MaterialGraph) {
                        for (const std::filesystem::path& source : draggingFiles_) {
                            std::error_code sourceEc;
                            if (IsMaterialFilePath(source) &&
                                std::filesystem::is_regular_file(source, sourceEc)) {
                                BindMaterialFile(targetPanel->id, source);
                                break;
                            }
                        }
                    } else if (targetPanel->type == PanelType::FileExplorer &&
                               !targetDir.empty()) {
                        PerformFileDrop(*targetPanel, targetDir);
                    }
                }
            } else if (singleSceneFile) {
                const std::filesystem::path droppedScene = draggingFiles_.front();
                // Dropping a scene file on the 3D view opens the append/link
                // menu instead of binding the panel.
                if (Panel* panel = PanelAt(mouseX_, mouseY_)) {
                    if (panel->type == PanelType::SceneEditor &&
                        !panel->scenePath.empty() &&
                        SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
                        sceneViewDropPanel = panel;
                        actionMenu_.sceneDropPath = droppedScene;
                    }
                }
            }
            draggingFilesPanelId_ = -1;
            draggingFiles_.clear();
            press_ = PressState{};
            if (sceneViewDropPanel) {
                activePanelId_ = sceneViewDropPanel->id;
                OpenSceneDropMenu(*sceneViewDropPanel, mouseX_, mouseY_,
                                  actionMenu_.sceneDropPath);
            }
        } else if (boneDragPanelId_ >= 0) {
            const int dragPanelId = boneDragPanelId_;
            const int draggedBone = boneDragIndex_;
            const int targetBone = boneDropTargetIndex_;
            const bool valid = boneDropValid_;
            CancelBoneDrag();
            press_ = PressState{};
            Panel* dragPanel = FindPanel(dragPanelId);
            if (valid && dragPanel && dragPanel->type == PanelType::SceneEditor) {
                (void)PerformBoneDrop(*dragPanel, draggedBone, targetBone);
            }
        } else if (outlinerDragPanelId_ >= 0) {
            const int dragPanelId = outlinerDragPanelId_;
            const int targetId = outlinerDropTargetId_;
            const bool valid = outlinerDropValid_;
            const int scriptPanelId = outlinerDropScriptPanelId_;
            const int scriptInstance = outlinerDropScriptInstance_;
            const int scriptField = outlinerDropScriptField_;
            const bool scriptValid = outlinerDropScriptValid_;
            const int unselectedRowId = outlinerDragUnselectedRowId_;
            const int draggedObjectId =
                outlinerDragIds_.empty() ? -1 : outlinerDragIds_.front();
            Panel* dragPanel = FindPanel(dragPanelId);
            if (!scriptValid && unselectedRowId >= 0 && dragPanel &&
                dragPanel->type == PanelType::SceneEditor) {
                const int row = FindOutlinerRow(*dragPanel, unselectedRowId);
                if (row >= 0) {
                    SelectSingleOutlinerRow(*dragPanel, row);
                }
            }
            int pendingParentId = -1;
            std::vector<int> pendingParentChildren;
            if (scriptValid) {
                if (Panel* target = FindPanel(scriptPanelId)) {
                    AssignObjectToScriptField(*target, scriptInstance, scriptField,
                                              draggedObjectId);
                }
            } else if (valid && dragPanel && dragPanel->type == PanelType::SceneEditor) {
                SceneDocument& doc = dragPanel->scene.doc;
                if (doc.IsObject(targetId)) {
                    // Dropping objects onto an object is "Set Child Object":
                    // show the four Blender modes and bind only after one is
                    // chosen. Nothing changes while the menu is open.
                    const SceneObject* targetObject = doc.FindObject(targetId);
                    for (int id : outlinerDragIds_) {
                        const SceneObject* child = doc.FindObject(id);
                        if (!child || !doc.CanMoveObjectToObject(id, targetId)) {
                            continue;
                        }
                        if (child->parentObjectId == targetId && targetObject &&
                            child->collectionId == targetObject->collectionId) {
                            continue;
                        }
                        pendingParentChildren.push_back(id);
                    }
                    if (!pendingParentChildren.empty()) {
                        pendingParentId = targetId;
                    }
                } else {
                    PerformOutlinerDrop(*dragPanel, targetId);
                }
            }
            outlinerDragPanelId_ = -1;
            outlinerDragIds_.clear();
            outlinerDropTargetId_ = -1;
            outlinerDropValid_ = false;
            outlinerDragUnselectedRowId_ = -1;
            outlinerDropScriptPanelId_ = -1;
            outlinerDropScriptInstance_ = -1;
            outlinerDropScriptField_ = -1;
            outlinerDropScriptValid_ = false;
            press_ = PressState{};
            if (pendingParentId >= 0 && !pendingParentChildren.empty()) {
                if (Panel* targetPanel = FindPanel(dragPanelId)) {
                    OpenOutlinerParentMenu(*targetPanel, mouseX_, mouseY_, pendingParentId,
                                           std::move(pendingParentChildren));
                }
            }
        } else if (press_.kind != PressKind::None) {
            CompletePress(input);
            press_ = PressState{};
        }
    }

    PruneMissingScenes();
    PruneCodeFiles();
    ComputeLayout();
    LayoutActionMenu();
    LayoutModal();
    UpdateHoverSplitter();
    UpdateSceneViewportHover();
    UpdateCursor();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor) {
            RefreshSceneCameraPreview(*panel);
        }
    }
    return cursor_;
}
