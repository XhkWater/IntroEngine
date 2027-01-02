// Panel open/close, layout serialization/restoration, animations, and scene menus.
int EditorWorkspace::OpenPanel(PanelType type) {
    ComputeLayout();
    if (type == PanelType::MaterialGraph) {
        for (const auto& existing : panels_) {
            if (existing->type == PanelType::MaterialGraph) {
                activePanelId_ = existing->id;
                return existing->id;
            }
        }
    }
    if (type == PanelType::Terminal) {
        for (const auto& existing : panels_) {
            if (existing->type == PanelType::Terminal) {
                activePanelId_ = existing->id;
                return existing->id;
            }
        }
    }

    auto panel = std::make_unique<Panel>();
    panel->id = nextPanelId_++;
    panel->type = type;
    panel->containerId = targetContainer_;
    if (type == PanelType::MaterialGraph) {
        panel->material = std::make_unique<MaterialEditor>(fonts_);
        panel->material->SetTheme(theme_);
        panel->material->SetScale(scale_);
        panel->material->SetProjectRoot(projectRoot_);
        const int materialPanelId = panel->id;
        panel->material->SetImagePickerHandler(
            [this, materialPanelId](int nodeId, const std::string& currentStoredPath) {
                if (onBrowseImageFile) {
                    onBrowseImageFile(materialPanelId, nodeId, currentStoredPath);
                }
            });
    }
    if (type == PanelType::CodeEditor) {
        panel->code = std::make_unique<CodeEditor>(fonts_);
        panel->code->SetTheme(theme_);
        panel->code->SetScale(scale_);
        panel->code->SetProjectRoot(projectRoot_);
        panel->code->SetShortcuts(shortcuts_);
        panel->code->onFileSaved = [this](const std::filesystem::path& savedPath) {
            HandleSavedScriptFiles(std::vector<std::filesystem::path>{savedPath});
        };
    }
    if (type == PanelType::Terminal) {
        AddTerminalSessionToPanel(*panel);
    }
    const int newId = panel->id;
    panels_.push_back(std::move(panel));
    RenumberTitles();

    auto& containerRoot = RootForContainer(targetContainer_);
    if (!containerRoot) {
        auto leaf = std::make_unique<LayoutNode>();
        leaf->leaf = true;
        leaf->panelId = newId;
        containerRoot = std::move(leaf);
    } else {
        LayoutNode* targetLeaf = FindLeafNode(activePanelId_);
        if (!targetLeaf || !PanelBelongsToTarget(activePanelId_)) {
            targetLeaf = nullptr;
            for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
                if ((*it)->id == newId || (*it)->containerId != targetContainer_) {
                    continue;
                }
                targetLeaf = FindLeafNode((*it)->id);
                if (targetLeaf) {
                    break;
                }
            }
        }
        if (targetLeaf) {
            const Rect bounds = targetLeaf->bounds;
            const bool horizontal = bounds.w >= bounds.h * 1.15f;
            auto newLeaf = std::make_unique<LayoutNode>();
            newLeaf->leaf = true;
            newLeaf->panelId = newId;
            SurroundLeaf(targetLeaf, std::move(newLeaf), false, horizontal);
        }
    }

    activePanelId_ = newId;
    ComputeLayout();
    if (Panel* created = FindPanel(newId)) {
        if (created->type == PanelType::FileExplorer) {
            InitExplorer(*created);
        }
    }
    return newId;
}

int EditorWorkspace::OpenPluginPanel(const std::string& typeId, const std::string& title,
                                     bool activate) {
    if (typeId.empty() || !Plugins().HasPanelType(typeId)) return -1;
    ComputeLayout();
    auto panel = std::make_unique<Panel>();
    panel->id = nextPanelId_++;
    panel->type = PanelType::Plugin;
    panel->pluginTypeId = typeId;
    panel->title = title;
    panel->containerId = targetContainer_;
    const int newId = panel->id;
    panels_.push_back(std::move(panel));
    auto& containerRoot = RootForContainer(targetContainer_);
    if (!containerRoot) {
        auto leaf = std::make_unique<LayoutNode>();
        leaf->leaf = true;
        leaf->panelId = newId;
        containerRoot = std::move(leaf);
    } else {
        LayoutNode* targetLeaf = FindLeafNode(activePanelId_);
        if (!targetLeaf || !PanelBelongsToTarget(activePanelId_)) {
            targetLeaf = nullptr;
            for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
                if ((*it)->id == newId || (*it)->containerId != targetContainer_) continue;
                targetLeaf = FindLeafNode((*it)->id);
                if (targetLeaf) break;
            }
        }
        if (targetLeaf) {
            const Rect bounds = targetLeaf->bounds;
            const bool horizontal = bounds.w >= bounds.h * 1.15f;
            auto newLeaf = std::make_unique<LayoutNode>();
            newLeaf->leaf = true;
            newLeaf->panelId = newId;
            SurroundLeaf(targetLeaf, std::move(newLeaf), false, horizontal);
        }
    }
    if (activate) activePanelId_ = newId;
    ComputeLayout();
    json payload;
    payload["panel"] = newId;
    payload["type"] = typeId;
    payload["title"] = title;
    Plugins().DispatchPanelEvent("plugin_panel_opened", payload.dump());
    return newId;
}

bool EditorWorkspace::ClosePluginPanel(int panelId) {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Plugin) return false;
    const std::string typeId = panel->pluginTypeId;
    ClosePanelInternal(panelId);
    json payload;
    payload["panel"] = panelId;
    payload["type"] = typeId;
    Plugins().DispatchPanelEvent("plugin_panel_closed", payload.dump());
    return true;
}

void EditorWorkspace::ClosePluginPanelsByType(const std::string& typeId) {
    std::vector<int> ids;
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::Plugin && panel->pluginTypeId == typeId) {
            ids.push_back(panel->id);
        }
    }
    for (int id : ids) ClosePluginPanel(id);
}

bool EditorWorkspace::SetPluginPanelTitle(int panelId, const std::string& title) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Plugin || title.empty()) return false;
    panel->title = title;
    return true;
}

bool EditorWorkspace::ActivatePluginPanel(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Plugin) return false;
    activePanelId_ = panelId;
    ComputeLayout();
    return true;
}

std::vector<PluginPanelSurface> EditorWorkspace::PluginPanelSurfaces() const {
    std::vector<PluginPanelSurface> surfaces;
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::Plugin) continue;
        const float top = panel->headerRect.h > 0.0f ? panel->headerRect.bottom() : panel->rect.y;
        PluginPanelSurface surface;
        surface.panelId = panel->id;
        surface.typeId = panel->pluginTypeId;
        surface.x = panel->rect.x;
        surface.y = top;
        surface.width = panel->rect.w;
        surface.height = std::max(0.0f, panel->rect.bottom() - top);
        surface.active = panel->id == activePanelId_;
        if (surface.width > 0.0f && surface.height > 0.0f) surfaces.push_back(std::move(surface));
    }
    return surfaces;
}

void EditorWorkspace::ClosePanelInternal(int panelId) {
    Panel* closing = FindPanel(panelId);
    if (!closing) {
        return;
    }
    if (closing->type == PanelType::SceneEditor) {
        // Closing a scene editor keeps its observation camera for the next
        // open. Only the camera record is written when the document itself
        // is clean or its unsaved edits are being discarded.
        (void)PersistSceneEditorCamera(*closing);
    }
    if (activeSceneSplitter_.panelId == panelId) {
        activeSceneSplitter_ = SceneSplitterState{};
    }
    if (hoverSceneSplitterPanelId_ == panelId) {
        hoverSceneSplitterPanelId_ = -1;
    }
    if (activeSceneUvSplitter_.panelId == panelId) {
        activeSceneUvSplitter_ = SceneSplitterState{};
    }
    if (hoverSceneUvSplitterPanelId_ == panelId) {
        hoverSceneUvSplitterPanelId_ = -1;
    }
    if (activeSceneActionSplitter_.panelId == panelId) {
        activeSceneActionSplitter_ = SceneSideSplitterState{};
    }
    if (hoverSceneActionSplitterPanelId_ == panelId) {
        hoverSceneActionSplitterPanelId_ = -1;
    }
    if (draggingPanelId_ == panelId) {
        draggingPanelId_ = -1;
        dropTargetId_ = -1;
        dropZone_ = DropZone::None;
    }
    if (press_.panelId == panelId) {
        press_ = PressState{};
    }
    if (actionMenu_.panelId == panelId) {
        DismissActionMenu();
    }
    if (inlineEdit_.panelId == panelId) {
        ClearInlineEdit();
    }
    if (modal_.panelId == panelId) {
        CloseModal();
    }
    if (sceneDragPanelId_ == panelId) {
        sceneDragPanelId_ = -1;
        sceneDragMode_ = SceneDragMode::None;
    }
    if (sceneMarquee_.panelId == panelId) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    hoverSceneObjectId_ = -1;
    activeSplitter_ = SplitterHit{};
    hoverSplitterIndex_ = -1;

    const int closingContainer = closing->containerId;
    std::unique_ptr<LayoutNode> detached = DetachLeaf(panelId);
    detached.reset();
    if (closingContainer != 0) {
        auto container = floatingContainers_.find(closingContainer);
        if (container != floatingContainers_.end() && !container->second.root) {
            floatingContainers_.erase(container);
            activePanelByContainer_.erase(closingContainer);
        }
    }

    const int index = PanelIndex(panelId);
    if (index >= 0) {
        panels_.erase(panels_.begin() + index);
    }
    if (activePanelId_ == panelId) {
        activePanelId_ = -1;
        for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
            if ((*it)->containerId == targetContainer_) {
                activePanelId_ = (*it)->id;
                break;
            }
        }
        if (activePanelId_ < 0 && !panels_.empty()) {
            activePanelId_ = panels_.back()->id;
        }
    }
    if (activePanelId_ < 0 && !panels_.empty()) {
        activePanelId_ = panels_.back()->id;
    }
    activePanelByContainer_[targetContainer_] = activePanelId_;
    RenumberTitles();
    ComputeLayout();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            ClampExplorerScroll(*panel);
        }
    }
}

void EditorWorkspace::ResetPanelsForPreview() {
    panels_.clear();
    root_.reset();
    floatingContainers_.clear();
    activePanelByContainer_.clear();
    splitters_.clear();
    nextPanelId_ = 1;
    nextContainerId_ = 1;
    targetContainer_ = 0;
    activePanelId_ = -1;
    press_ = PressState{};
    draggingPanelId_ = -1;
    dropTargetId_ = -1;
    dropZone_ = DropZone::None;
    draggingFilesPanelId_ = -1;
    draggingFiles_.clear();
    fileDropPanelId_ = -1;
    fileDropKey_.clear();
    fileDropDir_.clear();
    fileDropKind_ = FileDropKind::None;
    fileDropRendererIndex_ = -1;
    fileDropObjectId_ = -1;
    fileDropNodeId_ = -1;
    rowDragStartX_ = 0.0f;
    rowDragStartY_ = 0.0f;
    sceneDragPanelId_ = -1;
    sceneDragMode_ = SceneDragMode::None;
    sceneDragLastX_ = 0.0f;
    sceneDragLastY_ = 0.0f;
    lastScrollEventTime_ = -1000.0;
    scrollGestureTrackpad_ = false;
    activeSceneSplitter_ = SceneSplitterState{};
    hoverSceneSplitterPanelId_ = -1;
    activeSceneSideSplitter_ = SceneSideSplitterState{};
    hoverSceneSideSplitterPanelId_ = -1;
    activeSceneUvSplitter_ = SceneSplitterState{};
    hoverSceneUvSplitterPanelId_ = -1;
    activeSceneActionSplitter_ = SceneSideSplitterState{};
    hoverSceneActionSplitterPanelId_ = -1;
    fps_ = 0.0f;
    lastFpsTime_ = -1.0;
    activeSplitter_ = SplitterHit{};
    hoverSplitterIndex_ = -1;
    cursor_ = CursorType::Arrow;
    actionMenu_ = ActionMenuState{};
    inlineEdit_ = InlineEditState{};
    modal_ = ModalState{};
    modalPressed_ = ModalButton::None;
    time_ = 0.0;
    lastAnimTime_ = 0.0;
    hasAnimTime_ = false;
    clipboardPaths_.clear();
    clipboardCut_ = false;
    clipboardSequenceAtCopy_ = 0;
    outlinerClipboard_ = SceneClipboard{};
    propertyEdit_ = PropertyEditState{};
    propertyPopup_ = PropertyPopupState{};
    transformModal_ = SceneTransformModalState{};
    sceneMarquee_ = SceneMarqueeState{};
    hoverSceneObjectId_ = -1;
    outlinerDragPanelId_ = -1;
    outlinerDragIds_.clear();
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    outlinerDragUnselectedRowId_ = -1;
    outlinerDropScriptPanelId_ = -1;
    outlinerDropScriptInstance_ = -1;
    outlinerDropScriptField_ = -1;
    outlinerDropScriptValid_ = false;
    CancelBoneDrag();
    ComputeLayout();
}

void EditorWorkspace::CancelPanelDrag() {
    if (draggingPanelId_ >= 0) {
        draggingPanelId_ = -1;
        dropTargetId_ = -1;
        dropZone_ = DropZone::None;
        press_ = PressState{};
    }
}

void EditorWorkspace::CancelDragState() {
    press_ = PressState{};
    draggingPanelId_ = -1;
    dropTargetId_ = -1;
    dropZone_ = DropZone::None;
    draggingFilesPanelId_ = -1;
    draggingFiles_.clear();
    fileDropPanelId_ = -1;
    fileDropKey_.clear();
    fileDropDir_.clear();
    fileDropKind_ = FileDropKind::None;
    fileDropRendererIndex_ = -1;
    fileDropObjectId_ = -1;
    fileDropNodeId_ = -1;
    sceneDragPanelId_ = -1;
    sceneDragMode_ = SceneDragMode::None;
    activeSplitter_ = SplitterHit{};
    activeSceneSplitter_ = SceneSplitterState{};
    hoverSceneSplitterPanelId_ = -1;
    activeSceneSideSplitter_ = SceneSideSplitterState{};
    hoverSceneSideSplitterPanelId_ = -1;
    activeSceneUvSplitter_ = SceneSplitterState{};
    hoverSceneUvSplitterPanelId_ = -1;
    activeSceneActionSplitter_ = SceneSideSplitterState{};
    hoverSceneActionSplitterPanelId_ = -1;
    outlinerDragPanelId_ = -1;
    outlinerDragIds_.clear();
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
    outlinerDragUnselectedRowId_ = -1;
    outlinerDropScriptPanelId_ = -1;
    outlinerDropScriptInstance_ = -1;
    outlinerDropScriptField_ = -1;
    outlinerDropScriptValid_ = false;
    CancelBoneDrag();
    sceneMarquee_ = SceneMarqueeState{};
    hoverSceneObjectId_ = -1;
}

std::string EditorWorkspace::SerializeLayout() const {
    int activeLeaf = -1;
    int leafIndex = 0;
    std::function<json(const LayoutNode*)> encode = [&](const LayoutNode* node) -> json {
        if (!node) {
            return nullptr;
        }
        if (node->leaf) {
            const Panel* panel = FindPanel(node->panelId);
            if (!panel) {
                return nullptr;
            }
            json leaf;
            switch (panel->type) {
            case PanelType::FileExplorer:
                leaf["panel"] = "explorer";
                break;
            case PanelType::CodeEditor:
                leaf["panel"] = "code";
                if (panel->code) {
                    json files = json::array();
                    int activeFile = 0;
                    for (int i = 0; i < panel->code->TabCount(); ++i) {
                        const std::filesystem::path path = panel->code->TabPath(i);
                        if (path.empty()) {
                            continue;
                        }
                        if (i == panel->code->ActiveTab()) {
                            activeFile = static_cast<int>(files.size());
                        }
                        files.push_back(platform::PathToUtf8(path));
                    }
                    if (!files.empty()) {
                        leaf["files"] = std::move(files);
                        leaf["activeFile"] = activeFile;
                    }
                }
                break;
            case PanelType::SceneEditor:
                leaf["panel"] = "scene";
                if (!panel->scenePath.empty()) {
                    leaf["scene"] = platform::PathToUtf8(panel->scenePath);
                }
                leaf["viewRatio"] = panel->sceneViewRatio;
                leaf["outlineRatio"] = panel->sceneOutlineRatio;
                leaf["materialUvRatio"] = panel->sceneMaterialUvRatio;
                break;
            case PanelType::MaterialGraph:
                leaf["panel"] = "material";
                if (panel->material) {
                    const std::filesystem::path materialPath =
                        panel->material->MaterialFilePath();
                    if (!materialPath.empty()) {
                        leaf["material"] = platform::PathToUtf8(materialPath);
                    }
                }
                break;
            case PanelType::Terminal:
                leaf["panel"] = "terminal";
                leaf["terminals"] = static_cast<int>(panel->terminals.size());
                leaf["activeTerminal"] = panel->activeTerminal;
                if (panel->terminalTabsRatio > 0.0f) {
                    leaf["tabsRatio"] = panel->terminalTabsRatio;
                }
                break;
            case PanelType::Plugin:
                break;
            }
            if (node->panelId == activePanelId_) {
                activeLeaf = leafIndex;
            }
            ++leafIndex;
            return leaf;
        }
        json split;
        split["split"] = node->horizontal ? "h" : "v";
        split["ratio"] = node->ratio;
        split["first"] = encode(node->first.get());
        split["second"] = encode(node->second.get());
        return split;
    };

    json document;
    document["version"] = 1;
    document["root"] = root_ ? encode(root_.get()) : json(nullptr);
    document["active"] = activeLeaf;
    return document.dump();
}

bool EditorWorkspace::RestoreLayout(const std::string& layoutJson) {
    json document;
    try {
        document = json::parse(layoutJson);
    } catch (...) {
        return false;
    }
    if (!document.is_object()) {
        return false;
    }
    if (!document.contains("root")) {
        return false;
    }
    if (document["root"].is_null()) {
        ResetPanelsForPreview();
        return true;
    }

    struct ParsedNode {
        bool leaf = false;
        PanelType type = PanelType::FileExplorer;
        std::filesystem::path scenePath;
        std::filesystem::path materialPath;
        std::vector<std::filesystem::path> codeFiles;
        int activeCodeTab = 0;
        int terminalCount = 1;
        int activeTerminal = 0;
        float terminalTabsRatio = 0.0f;
        float viewRatio = 0.76f;
        float outlineRatio = 0.5f;
        float materialUvRatio = -1.0f;
        bool horizontal = true;
        float ratio = 0.5f;
        std::unique_ptr<ParsedNode> first;
        std::unique_ptr<ParsedNode> second;
    };

    bool valid = true;
    int leafCount = 0;
    std::function<std::unique_ptr<ParsedNode>(const json&, int)> parse =
        [&](const json& nodeJson, int depth) -> std::unique_ptr<ParsedNode> {
        if (!valid || depth > 32 || !nodeJson.is_object()) {
            valid = false;
            return nullptr;
        }
        auto node = std::make_unique<ParsedNode>();
        if (nodeJson.contains("panel")) {
            if (!nodeJson["panel"].is_string()) {
                valid = false;
                return nullptr;
            }
            const std::string type = nodeJson["panel"].get<std::string>();
            node->leaf = true;
            if (type == "explorer") {
                node->type = PanelType::FileExplorer;
            } else if (type == "code") {
                node->type = PanelType::CodeEditor;
                if (nodeJson.contains("files") && nodeJson["files"].is_array()) {
                    for (const json& file : nodeJson["files"]) {
                        if (file.is_string()) {
                            node->codeFiles.push_back(
                                platform::PathFromUtf8(file.get<std::string>()));
                        }
                    }
                }
                if (nodeJson.contains("activeFile") && nodeJson["activeFile"].is_number_integer()) {
                    node->activeCodeTab = nodeJson["activeFile"].get<int>();
                }
            } else if (type == "scene") {
                node->type = PanelType::SceneEditor;
                if (nodeJson.contains("scene") && nodeJson["scene"].is_string()) {
                    node->scenePath =
                        platform::PathFromUtf8(nodeJson["scene"].get<std::string>());
                }
                if (nodeJson.contains("viewRatio") && nodeJson["viewRatio"].is_number()) {
                    node->viewRatio =
                        std::clamp(nodeJson["viewRatio"].get<float>(), 0.05f, 0.95f);
                }
                if (nodeJson.contains("outlineRatio") && nodeJson["outlineRatio"].is_number()) {
                    node->outlineRatio =
                        std::clamp(nodeJson["outlineRatio"].get<float>(), 0.05f, 0.95f);
                }
                if (nodeJson.contains("materialUvRatio") &&
                    nodeJson["materialUvRatio"].is_number()) {
                    const float ratio = nodeJson["materialUvRatio"].get<float>();
                    if (ratio > 0.0f) {
                        node->materialUvRatio = std::clamp(ratio, 0.05f, 0.95f);
                    }
                }
            } else if (type == "material") {
                node->type = PanelType::MaterialGraph;
                if (nodeJson.contains("material") && nodeJson["material"].is_string()) {
                    node->materialPath =
                        platform::PathFromUtf8(nodeJson["material"].get<std::string>());
                }
            } else if (type == "terminal") {
                node->type = PanelType::Terminal;
                if (nodeJson.contains("terminals") && nodeJson["terminals"].is_number_integer()) {
                    node->terminalCount =
                        std::clamp(nodeJson["terminals"].get<int>(), 1, kMaxTerminalTabs);
                }
                if (nodeJson.contains("activeTerminal") &&
                    nodeJson["activeTerminal"].is_number_integer()) {
                    node->activeTerminal = nodeJson["activeTerminal"].get<int>();
                }
                if (nodeJson.contains("tabsRatio") && nodeJson["tabsRatio"].is_number()) {
                    const float ratio = nodeJson["tabsRatio"].get<float>();
                    if (ratio > 0.0f) {
                        node->terminalTabsRatio = std::clamp(ratio, 0.05f, 0.6f);
                    }
                }
            } else {
                valid = false;
                return nullptr;
            }
            if (++leafCount > 64) {
                valid = false;
                return nullptr;
            }
            return node;
        }
        if (!nodeJson.contains("split") || !nodeJson["split"].is_string() ||
            !nodeJson.contains("ratio") || !nodeJson["ratio"].is_number() ||
            !nodeJson.contains("first") || !nodeJson.contains("second")) {
            valid = false;
            return nullptr;
        }
        const std::string split = nodeJson["split"].get<std::string>();
        if (split != "h" && split != "v") {
            valid = false;
            return nullptr;
        }
        node->leaf = false;
        node->horizontal = split == "h";
        node->ratio = std::clamp(nodeJson["ratio"].get<float>(), 0.05f, 0.95f);
        node->first = parse(nodeJson["first"], depth + 1);
        node->second = parse(nodeJson["second"], depth + 1);
        if (!valid || !node->first || !node->second) {
            valid = false;
            return nullptr;
        }
        return node;
    };

    std::unique_ptr<ParsedNode> parsed = parse(document["root"], 0);
    if (!valid || !parsed) {
        return false;
    }
    int activeIndex = -1;
    if (document.contains("active") && document["active"].is_number_integer()) {
        activeIndex = document["active"].get<int>();
    }

    ResetPanelsForPreview();
    int leafOrdinal = 0;
    int activePanelId = -1;
    std::function<std::unique_ptr<LayoutNode>(ParsedNode*)> build =
        [&](ParsedNode* parsedNode) -> std::unique_ptr<LayoutNode> {
        auto node = std::make_unique<LayoutNode>();
        if (parsedNode->leaf) {
            auto panel = std::make_unique<Panel>();
            panel->id = nextPanelId_++;
            panel->type = parsedNode->type;
            if (panel->type == PanelType::MaterialGraph) {
                panel->material = std::make_unique<MaterialEditor>(fonts_);
                panel->material->SetTheme(theme_);
                panel->material->SetScale(scale_);
                panel->material->SetProjectRoot(projectRoot_);
                const int materialPanelId = panel->id;
                panel->material->SetImagePickerHandler(
                    [this, materialPanelId](int nodeId, const std::string& currentStoredPath) {
                        if (onBrowseImageFile) {
                            onBrowseImageFile(materialPanelId, nodeId, currentStoredPath);
                        }
                    });
                if (!parsedNode->materialPath.empty()) {
                    std::error_code materialEc;
                    if (IsMaterialFilePath(parsedNode->materialPath) &&
                        std::filesystem::is_regular_file(parsedNode->materialPath, materialEc)) {
                        std::string materialError;
                        if (!panel->material->OpenMaterialFile(parsedNode->materialPath,
                                                               &materialError)) {
                            LogWarn("Could not restore material panel document '%s': %s",
                                    platform::PathToUtf8(parsedNode->materialPath).c_str(),
                                    materialError.c_str());
                        }
                    }
                }
            }
            if (panel->type == PanelType::SceneEditor) {
                panel->sceneViewRatio = parsedNode->viewRatio;
                panel->sceneOutlineRatio = parsedNode->outlineRatio;
                panel->sceneMaterialUvRatio = parsedNode->materialUvRatio;
                if (!parsedNode->scenePath.empty()) {
                    std::error_code sceneEc;
                    if (IsSceneFilePath(parsedNode->scenePath) &&
                        std::filesystem::is_regular_file(parsedNode->scenePath, sceneEc)) {
                        panel->scenePath = parsedNode->scenePath.lexically_normal();
                    }
                }
            }
            if (panel->type == PanelType::CodeEditor) {
                panel->code = std::make_unique<CodeEditor>(fonts_);
                panel->code->SetTheme(theme_);
                panel->code->SetScale(scale_);
                panel->code->SetProjectRoot(projectRoot_);
                panel->code->SetShortcuts(shortcuts_);
                panel->code->onFileSaved = [this](const std::filesystem::path& savedPath) {
                    HandleSavedScriptFiles(std::vector<std::filesystem::path>{savedPath});
                };
                for (const std::filesystem::path& file : parsedNode->codeFiles) {
                    std::string error;
                    if (!panel->code->OpenFile(file, &error)) {
                        LogWarn("Could not restore code panel file '%s': %s",
                                platform::PathToUtf8(file).c_str(), error.c_str());
                    }
                }
                if (panel->code->TabCount() > 0) {
                    panel->code->SetActiveTab(
                        std::clamp(parsedNode->activeCodeTab, 0, panel->code->TabCount() - 1));
                }
            }
            if (panel->type == PanelType::Terminal) {
                for (int i = 0; i < parsedNode->terminalCount; ++i) {
                    AddTerminalSessionToPanel(*panel);
                }
                panel->activeTerminal =
                    std::clamp(parsedNode->activeTerminal, 0,
                               std::max(0, static_cast<int>(panel->terminals.size()) - 1));
                panel->terminalTabsRatio = parsedNode->terminalTabsRatio;
            }
            const int id = panel->id;
            panels_.push_back(std::move(panel));
            node->leaf = true;
            node->panelId = id;
            if (leafOrdinal == activeIndex) {
                activePanelId = id;
            }
            ++leafOrdinal;
            return node;
        }
        node->leaf = false;
        node->horizontal = parsedNode->horizontal;
        node->ratio = parsedNode->ratio;
        node->first = build(parsedNode->first.get());
        node->second = build(parsedNode->second.get());
        if (node->first) {
            node->first->parent = node.get();
        }
        if (node->second) {
            node->second->parent = node.get();
        }
        return node;
    };
    root_ = build(parsed.get());
    RenumberTitles();
    activePanelId_ = activePanelId >= 0 ? activePanelId
                                        : (panels_.empty() ? -1 : panels_.front()->id);
    ComputeLayout();
    for (auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            InitExplorer(*panel);
        } else if (panel->type == PanelType::SceneEditor) {
            if (!panel->scenePath.empty()) {
                LoadSceneDocument(*panel);
            } else {
                ResetSceneState(*panel);
            }
        } else if (panel->type == PanelType::Terminal) {
            EnsureTerminalTabVisible(*panel);
        }
    }
    RenumberTitles();
    return true;
}

void EditorWorkspace::AdvanceAnimations(double time) {
    float dt = 0.0f;
    if (!hasAnimTime_) {
        dt = 0.25f;
        hasAnimTime_ = true;
    } else {
        dt = static_cast<float>(std::clamp(time - lastAnimTime_, 0.0, 0.25));
    }
    lastAnimTime_ = time;

    const int count = ContextMenuItemCount();
    actionMenu_.anim = Approach(actionMenu_.anim, actionMenu_.open ? 1.0f : 0.0f, dt,
                                actionMenu_.open ? kMenuOpenSeconds : kMenuCloseSeconds);
    for (int i = 0; i < count; ++i) {
        const bool hovered = actionMenu_.open && actionMenu_.enabled[i] &&
                             actionMenu_.items[i].contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None;
        actionMenu_.itemHover[i] =
            Approach(actionMenu_.itemHover[i], hovered ? 1.0f : 0.0f, dt, kMenuHoverSeconds);
    }
    const bool submenuShown = actionMenu_.open && actionMenu_.submenuOpen &&
                              ContextMenuSubmenuCount() > 0;
    actionMenu_.submenuAnim =
        Approach(actionMenu_.submenuAnim, submenuShown ? 1.0f : 0.0f, dt,
                 submenuShown ? kMenuOpenSeconds : kMenuCloseSeconds);
    const int subCount = ContextMenuSubmenuCount();
    for (int i = 0; i < subCount; ++i) {
        const bool hovered = submenuShown && actionMenu_.enabled[i] &&
                             actionMenu_.submenuItems[i].contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None;
        actionMenu_.submenuItemHover[i] =
            Approach(actionMenu_.submenuItemHover[i], hovered ? 1.0f : 0.0f, dt,
                     kMenuHoverSeconds);
    }
    const bool childShown =
        actionMenu_.open && actionMenu_.submenuOpen && actionMenu_.childOpen &&
        ContextMenuChildCount() > 0;
    actionMenu_.childAnim =
        Approach(actionMenu_.childAnim, childShown ? 1.0f : 0.0f, dt,
                 childShown ? kMenuOpenSeconds : kMenuCloseSeconds);
    const int childCount = ContextMenuChildCount();
    for (int i = 0; i < childCount; ++i) {
        const bool hovered = childShown && actionMenu_.childEnabled[i] &&
                             actionMenu_.childItems[i].contains(mouseX_, mouseY_) &&
                             modal_.kind == ModalKind::None;
        actionMenu_.childItemHover[i] =
            Approach(actionMenu_.childItemHover[i], hovered ? 1.0f : 0.0f, dt,
                     kMenuHoverSeconds);
    }
    if (!actionMenu_.open && actionMenu_.anim <= 0.001f) {
        actionMenu_ = ActionMenuState{};
    }
}

int EditorWorkspace::ExplorerCount() const {
    int count = 0;
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::FileExplorer) {
            ++count;
        }
    }
    return count;
}

int EditorWorkspace::PanelIdAt(int index) const {
    if (index < 0 || index >= static_cast<int>(panels_.size())) {
        return -1;
    }
    return panels_[index]->id;
}

PanelType EditorWorkspace::PanelTypeAt(int index) const {
    if (index < 0 || index >= static_cast<int>(panels_.size())) {
        return PanelType::FileExplorer;
    }
    return panels_[index]->type;
}

std::string EditorWorkspace::PanelTitleAt(int index) const {
    if (index < 0 || index >= static_cast<int>(panels_.size())) {
        return {};
    }
    return panels_[index]->title;
}

Rect EditorWorkspace::PanelRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel ? panel->rect : Rect{};
}

Rect EditorWorkspace::PanelHeaderRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel ? panel->headerRect : Rect{};
}

Rect EditorWorkspace::PanelTitleRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel) {
        return {};
    }
    if (panel->type == PanelType::FileExplorer) {
        return ExplorerTitleRect(*panel);
    }
    return panel->headerRect;
}

Rect EditorWorkspace::PanelCloseRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel ? panel->closeRect : Rect{};
}

void EditorWorkspace::SceneContextShadeState(bool& canSmooth, bool& canFlatten,
                                             bool& canAutoSmooth) const {
    canSmooth = false;
    canFlatten = false;
    canAutoSmooth = false;
    const Panel* panel = FindPanel(actionMenu_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded ||
        panel->scene.editMode || panel->scene.materialMode) {
        return;
    }
    const SceneUiState& state = panel->scene;
    std::set<int> targets = state.selected;
    if (state.activeObject >= 0) {
        targets.insert(state.activeObject);
    }
    for (int id : targets) {
        const SceneObject* object = state.doc.FindObject(id);
        if (!object || !object->mesh.has_value() || object->mesh->polygons.empty()) {
            continue;
        }
        const bool smooth = object->mesh->smoothShading;
        const bool autoSmooth = smooth && object->mesh->autoSmoothAngle > 0.0f;
        // Keep the existing "hide a shading action that would do nothing"
        // behaviour. Auto Smooth is reachable from both plain modes, and each
        // plain mode can replace an auto-smooth mesh.
        if (!smooth || autoSmooth) {
            canSmooth = true;
        }
        if (smooth) {
            canFlatten = true;
        }
        if (!autoSmooth) {
            canAutoSmooth = true;
        }
    }
}

int EditorWorkspace::SceneContextShadeCount() const {
    bool canSmooth = false;
    bool canFlatten = false;
    bool canAutoSmooth = false;
    SceneContextShadeState(canSmooth, canFlatten, canAutoSmooth);
    return (canSmooth ? 1 : 0) + (canFlatten ? 1 : 0) + (canAutoSmooth ? 1 : 0);
}

int EditorWorkspace::ContextMenuItemCount() const {
    switch (actionMenu_.kind) {
    case ContextMenuKind::Scene: {
        // 添加 / 追加 / 关联 / [合并] / 可用的着色操作 / 调试HUD开关 / 场景设置 / 重置视角.
        // Merge is shown only when at least two mesh objects are selected.
        // Disabled shade entries are omitted entirely instead of being shown
        // faded out. The debug-HUD entry is always present.
        return 3 + (SceneSelectionCanJoin(actionMenu_.panelId) ? 1 : 0) +
               SceneContextShadeCount() + 3;
    }
    case ContextMenuKind::SceneDrop:
        return 2;
    case ContextMenuKind::SceneAdd:
        return 6;
    case ContextMenuKind::OutlinerParent:
        return 4;
    case ContextMenuKind::Outliner:
        return static_cast<int>(OutlinerAction::Count);
    case ContextMenuKind::Explorer:
        break;
    }
    return static_cast<int>(ExplorerAction::Count);
}

const char* EditorWorkspace::ContextMenuLabel(int index) const {
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        if (index < 0 || index >= static_cast<int>(OutlinerAction::Count)) {
            return "";
        }
        switch (static_cast<OutlinerAction>(index)) {
        case OutlinerAction::AddObject:
            return "添加物体";
        case OutlinerAction::NewCollection:
            return "新建集合";
        case OutlinerAction::SetChildObject:
            return "设置子物体";
        case OutlinerAction::Copy:
            return "复制";
        case OutlinerAction::Cut:
            return "剪切";
        case OutlinerAction::Paste:
            return "粘贴";
        case OutlinerAction::SelectAll:
            return "选择全部";
        case OutlinerAction::Rename:
            return "重命名";
        case OutlinerAction::Delete:
            return "删除";
        case OutlinerAction::Count:
            break;
        }
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::SceneAdd) {
        return SceneAddChoiceLabel(index);
    }
    if (actionMenu_.kind == ContextMenuKind::OutlinerParent) {
        switch (index) {
        case 0:
            return "物体";
        case 1:
            return "物体（保持变换）";
        case 2:
            return "物体（无反向）";
        case 3:
            return "物体（保持变换无反向）";
        default:
            return "";
        }
    }
    if (actionMenu_.kind == ContextMenuKind::Scene) {
        if (index == 0) {
            return "添加";
        }
        if (index == 1) {
            return "追加";
        }
        if (index == 2) {
            return "关联";
        }
        bool canSmooth = false;
        bool canFlatten = false;
        bool canAutoSmooth = false;
        SceneContextShadeState(canSmooth, canFlatten, canAutoSmooth);
        int cursor = 3;
        if (SceneSelectionCanJoin(actionMenu_.panelId)) {
            if (index == cursor) {
                return "合并";
            }
            ++cursor;
        }
        if (canSmooth) {
            if (index == cursor) {
                return "平滑着色";
            }
            ++cursor;
        }
        if (canFlatten) {
            if (index == cursor) {
                return "平直着色";
            }
            ++cursor;
        }
        if (canAutoSmooth) {
            if (index == cursor) {
                return "自动平滑着色";
            }
            ++cursor;
        }
        if (index == cursor) {
            const Panel* panel = FindPanel(actionMenu_.panelId);
            return panel != nullptr && panel->view.debugHud ? "关闭调试HUD" : "开启调试HUD";
        }
        ++cursor;
        if (index == cursor) {
            return "场景设置";
        }
        ++cursor;
        if (index == cursor) {
            return "重置视角";
        }
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::SceneDrop) {
        switch (index) {
        case 0:
            return "追加";
        case 1:
            return "关联";
        default:
            return "";
        }
    }
    if (index < 0 || index >= static_cast<int>(ExplorerAction::Count)) {
        return "";
    }
    return ExplorerActionLabel(static_cast<ExplorerAction>(index));
}

const char* EditorWorkspace::ContextMenuShortcut(int index) const {
    if (actionMenu_.kind == ContextMenuKind::Outliner ||
        actionMenu_.kind == ContextMenuKind::SceneAdd ||
        actionMenu_.kind == ContextMenuKind::OutlinerParent) {
        // Outliner shortcuts are resolved live from the ShortcutManager so
        // rebinding them in Settings updates the context menu as well.
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::Scene) {
        return "";
    }
    if (actionMenu_.kind == ContextMenuKind::SceneDrop) {
        return "";
    }
    if (index < 0 || index >= static_cast<int>(ExplorerAction::Count)) {
        return "";
    }
    return ExplorerActionShortcut(static_cast<ExplorerAction>(index));
}

bool EditorWorkspace::ContextMenuHasSeparatorAfter(int index) const {
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        return index == static_cast<int>(OutlinerAction::NewCollection) ||
               index == static_cast<int>(OutlinerAction::Paste);
    }
    if (actionMenu_.kind == ContextMenuKind::Scene) {
        // Separate the file-style placeholder entries, the mesh shading
        // actions, the debug-HUD switch and the scene settings entry.
        const int count = ContextMenuItemCount();
        if (index == 2 && count > 3) {
            return true;
        }
        const int joinCount = SceneSelectionCanJoin(actionMenu_.panelId) ? 1 : 0;
        const int debugHudIndex = 3 + joinCount + SceneContextShadeCount();
        if (debugHudIndex > 3 + joinCount && index == debugHudIndex - 1) {
            return true;
        }
        if (index == debugHudIndex) {
            return true;
        }
        if (index == debugHudIndex + 1) {
            return true;
        }
        return false;
    }
    if (actionMenu_.kind != ContextMenuKind::Explorer) {
        return false;
    }
    return ActionHasSeparatorAfter(index);
}

Rect EditorWorkspace::ActionMenuItemRect(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return {};
    }
    return actionMenu_.items[index];
}

bool EditorWorkspace::ActionMenuItemEnabled(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return false;
    }
    return actionMenu_.enabled[index];
}

std::string EditorWorkspace::ActionMenuLabelAt(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return {};
    }
    return ContextMenuLabel(index);
}

std::string EditorWorkspace::ActionMenuShortcutAt(int index) const {
    if (index < 0 || index >= ContextMenuItemCount()) {
        return {};
    }
    if (actionMenu_.kind == ContextMenuKind::Scene &&
        index == ContextMenuItemCount() - 1) {
        return Shortcuts().Display(ShortcutAction::SceneResetView);
    }
    if (actionMenu_.kind == ContextMenuKind::Scene &&
        SceneSelectionCanJoin(actionMenu_.panelId) && index == 3) {
        return Shortcuts().Display(ShortcutAction::SceneJoin);
    }
    if (actionMenu_.kind == ContextMenuKind::Outliner) {
        switch (static_cast<OutlinerAction>(index)) {
        case OutlinerAction::AddObject:
            return Shortcuts().Display(ShortcutAction::OutlinerAddObject);
        case OutlinerAction::NewCollection:
            return Shortcuts().Display(ShortcutAction::OutlinerNewCollection);
        case OutlinerAction::SetChildObject:
            return Shortcuts().Display(ShortcutAction::OutlinerSetChildObject);
        case OutlinerAction::Copy:
            return Shortcuts().Display(ShortcutAction::OutlinerCopy);
        case OutlinerAction::Cut:
            return Shortcuts().Display(ShortcutAction::OutlinerCut);
        case OutlinerAction::Paste:
            return Shortcuts().Display(ShortcutAction::OutlinerPaste);
        case OutlinerAction::SelectAll:
            return {};
        case OutlinerAction::Rename:
            return Shortcuts().Display(ShortcutAction::OutlinerRename);
        case OutlinerAction::Delete:
            return Shortcuts().Display(ShortcutAction::OutlinerDelete);
        case OutlinerAction::Count:
            break;
        }
        return {};
    }
    return ContextMenuShortcut(index);
}

void EditorWorkspace::DismissActionMenu() {
    if (!actionMenu_.open) {
        if (actionMenu_.anim <= 0.001f) {
            actionMenu_ = ActionMenuState{};
        }
        return;
    }
    // Keep the menu geometry around while it fades out.
    actionMenu_.open = false;
    actionMenu_.pressedItem = -1;
    actionMenu_.dismissPressed = false;
    if (actionMenu_.anim <= 0.001f) {
        actionMenu_ = ActionMenuState{};
    }
}

std::vector<Rect> EditorWorkspace::SplitterRects() const {
    std::vector<Rect> rects;
    rects.reserve(splitters_.size());
    for (const SplitterHit& splitter : splitters_) {
        rects.push_back(splitter.hit);
    }
    return rects;
}

bool EditorWorkspace::SplitterHorizontalAt(int index) const {
    if (index < 0 || index >= static_cast<int>(splitters_.size())) {
        return false;
    }
    return splitters_[index].horizontal;
}
