void EditorWorkspace::DrawSceneFlyHud(DrawList& drawList, const Panel& panel) {
    if (!sceneFly_.active || sceneFly_.panelId != panel.id) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return;
    }
    char speedText[32]{};
    std::snprintf(speedText, sizeof(speedText), "%.1f",
                  static_cast<double>(sceneFly_.speed));
    const std::string title = std::string("飞行导航   速度 ") + speedText +
                              " 单位/秒 · Shift 加速 · Ctrl 减速";
    const std::string hint =
        "W/A/S/D 移动 · E/Q 升降 · 鼠标 转向 · 滚轮 调速 · 左键/Enter 确认 · "
        "右键/Esc 取消";
    const int titlePx = Px(12.0f);
    const int hintPx = Px(11.0f);
    const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
    const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
    const float hudWidth =
        std::min(std::max(titleWidth, hintWidth) + S(24.0f),
                 std::max(S(40.0f), body.w - S(24.0f)));
    const Rect hud{body.x + S(12.0f), body.bottom() - S(58.0f), hudWidth, S(46.0f)};
    drawList.AddRoundedRect(hud, S(8.0f), Color{0x18, 0x1E, 0x28, 240});
    drawList.AddRoundedRectOutline(hud, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 230));
    const Rect titleRect{hud.x + S(12.0f), hud.y + S(5.0f), hud.w - S(24.0f), S(18.0f)};
    const Rect hintRect{hud.x + S(12.0f), hud.y + S(23.0f), hud.w - S(24.0f), S(17.0f)};
    if (titleRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, titleRect.x,
                                   BaselineInRect(titleRect, kFaceBold, titlePx), title,
                                   kFaceBold, titlePx, Color{0xEA, 0xF3, 0xFF, 255},
                                   titleRect.w);
    }
    if (hintRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, hintPx), hint,
                                   kFaceRegular, hintPx, Color{0xC5, 0xD0, 0xDE, 255},
                                   hintRect.w);
    }
}

void EditorWorkspace::DrawSceneCameraPreviewHud(DrawList& drawList, const Panel& panel) {
    const SceneCameraPreviewState& preview = panel.view.cameraPreview;
    if (!preview.active) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return;
    }
    std::string name;
    if (const SceneObject* object = panel.scene.doc.FindObject(preview.objectId)) {
        name = object->name;
    }
    const std::string title =
        name.empty() ? std::string("相机预览") : "相机预览  " + name;
    const std::string key = Shortcuts().Display(ShortcutAction::SceneCameraPreview);
    const std::string hint =
        (key.empty() ? std::string("相机预览快捷键") : "按 " + key) + " 或 Esc 退出预览";
    const int titlePx = Px(12.0f);
    const int hintPx = Px(11.0f);
    const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
    const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
    const float hudWidth =
        std::min(std::max(titleWidth, hintWidth) + S(24.0f),
                 std::max(S(40.0f), body.w - S(24.0f)));
    const Rect hud{body.x + S(12.0f), body.bottom() - S(58.0f), hudWidth, S(46.0f)};
    drawList.AddRoundedRect(hud, S(8.0f), Color{0x18, 0x1E, 0x28, 235});
    drawList.AddRoundedRectOutline(hud, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 230));
    const Rect titleRect{hud.x + S(12.0f), hud.y + S(5.0f), hud.w - S(24.0f), S(18.0f)};
    const Rect hintRect{hud.x + S(12.0f), hud.y + S(23.0f), hud.w - S(24.0f), S(17.0f)};
    if (titleRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, titleRect.x,
                                   BaselineInRect(titleRect, kFaceBold, titlePx), title,
                                   kFaceBold, titlePx, Color{0xEA, 0xF3, 0xFF, 255},
                                   titleRect.w);
    }
    if (hintRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, hintPx), hint,
                                   kFaceRegular, hintPx, Color{0xC5, 0xD0, 0xDE, 255},
                                   hintRect.w);
    }
}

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

    auto panel = std::make_unique<Panel>();
    panel->id = nextPanelId_++;
    panel->type = type;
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
        panel->code->onFileSaved = [this](const std::filesystem::path& savedPath) {
            HandleSavedScriptFiles(std::vector<std::filesystem::path>{savedPath});
        };
    }
    const int newId = panel->id;
    panels_.push_back(std::move(panel));
    RenumberTitles();

    if (!root_) {
        auto leaf = std::make_unique<LayoutNode>();
        leaf->leaf = true;
        leaf->panelId = newId;
        root_ = std::move(leaf);
    } else {
        LayoutNode* targetLeaf = FindLeafNode(activePanelId_);
        if (!targetLeaf) {
            for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
                if ((*it)->id == newId) {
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

    std::unique_ptr<LayoutNode> detached = DetachLeaf(panelId);
    detached.reset();

    const int index = PanelIndex(panelId);
    if (index >= 0) {
        panels_.erase(panels_.begin() + index);
    }
    if (activePanelId_ == panelId) {
        activePanelId_ = panels_.empty() ? -1 : panels_.back()->id;
    }
    if (activePanelId_ < 0 && !panels_.empty()) {
        activePanelId_ = panels_.back()->id;
    }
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
    splitters_.clear();
    nextPanelId_ = 1;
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
    ComputeLayout();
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
    outlinerDragPanelId_ = -1;
    outlinerDragIds_.clear();
    outlinerDropTargetId_ = -1;
    outlinerDropValid_ = false;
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

void EditorWorkspace::SceneContextShadeState(bool& canSmooth, bool& canFlatten) const {
    canSmooth = false;
    canFlatten = false;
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
        if (object->mesh->smoothShading) {
            canFlatten = true;
        } else {
            canSmooth = true;
        }
    }
}

int EditorWorkspace::ContextMenuItemCount() const {
    switch (actionMenu_.kind) {
    case ContextMenuKind::Scene: {
        // 添加 / 追加 / 关联 / 可用的着色操作 / 场景设置. Disabled shade
        // entries are omitted entirely instead of being shown faded out.
        bool canSmooth = false;
        bool canFlatten = false;
        SceneContextShadeState(canSmooth, canFlatten);
        return 4 + (canSmooth ? 1 : 0) + (canFlatten ? 1 : 0);
    }
    case ContextMenuKind::SceneDrop:
        return 2;
    case ContextMenuKind::SceneAdd:
        return 4;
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
        SceneContextShadeState(canSmooth, canFlatten);
        int cursor = 3;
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
        if (index == cursor) {
            return "场景设置";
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
        // actions and the scene settings entry into their own groups.
        const int count = ContextMenuItemCount();
        if (index == 2 && count > 3) {
            return true;
        }
        if (index > 2 && index == count - 2) {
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

int EditorWorkspace::ExplorerRowCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return 0;
    }
    return static_cast<int>(panel->explorer.rows.size());
}

std::string EditorWorkspace::ExplorerRowName(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return {};
    }
    return rows[row].name;
}

bool EditorWorkspace::ExplorerRowIsDirectory(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return rows[row].isDirectory;
}

bool EditorWorkspace::ExplorerRowExpanded(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return rows[row].expanded;
}

bool EditorWorkspace::ExplorerRowSelected(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return panel->explorer.selectedKeys.count(rows[row].key) > 0;
}

int EditorWorkspace::ExplorerSelectedCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return 0;
    }
    int count = 0;
    for (const VisibleRow& row : panel->explorer.rows) {
        if (!row.root && !row.pendingCreate && !row.key.empty() &&
            panel->explorer.selectedKeys.count(row.key) > 0) {
            ++count;
        }
    }
    return count;
}

Rect EditorWorkspace::ExplorerRowRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& state = panel->explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return {};
    }
    if (row == 0) {
        return ExplorerTitleRect(*panel);
    }
    const Rect list = ExplorerListRect(*panel);
    const float rowHeight = S(kExplorerRowHeight);
    return {panel->rect.x, list.y + static_cast<float>(row - 1) * rowHeight - state.scroll,
            panel->rect.w, rowHeight};
}

Rect EditorWorkspace::ExplorerChevronRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& state = panel->explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size()) ||
        !state.rows[row].isDirectory) {
        return {};
    }
    const Rect rowRect = ExplorerRowRect(panelId, row);
    const float size = S(18.0f);
    const float x = panel->rect.x + S(kExplorerBaseIndent) +
                    static_cast<float>(state.rows[row].depth) * S(kExplorerIndent) - S(2.0f);
    return {x, rowRect.y + (rowRect.h - size) * 0.5f, size, size};
}

void EditorWorkspace::InitExplorer(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state = ExplorerState{};
    state.root = projectRoot_;
    if (state.root.empty()) {
        state.rowsDirty = true;
        RebuildExplorerRows(panel);
        return;
    }
    state.rootKey = state.root.wstring();
    std::error_code ec;
    state.hasRoot = std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    state.rootName = ExplorerRootDisplayName(state.root, projectRoot_);
    if (state.rootValid) {
        state.expanded.insert(state.rootKey);
        EnsureDirectoryLoaded(state, state.root);
    }
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
}

std::vector<EditorWorkspace::FileEntry> EditorWorkspace::ReadExplorerDirectory(
    const std::filesystem::path& directory) const {
    std::vector<FileEntry> entries;
    std::error_code ec;
    std::filesystem::directory_iterator iterator(
        directory, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::directory_iterator end;
    if (!ec) {
        while (iterator != end) {
            const std::filesystem::directory_entry& entry = *iterator;
            std::error_code typeError;
            const bool isDirectory = entry.is_directory(typeError);
            if (!typeError) {
                FileEntry file;
                file.path = entry.path();
                file.name = platform::PathToUtf8(entry.path().filename());
                file.isDirectory = isDirectory;
                entries.push_back(std::move(file));
            }
            iterator.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    std::sort(entries.begin(), entries.end(), [](const FileEntry& a, const FileEntry& b) {
        if (a.isDirectory != b.isDirectory) {
            return a.isDirectory > b.isDirectory;
        }
        const std::string lowerA = ToLowerAscii(a.name);
        const std::string lowerB = ToLowerAscii(b.name);
        if (lowerA != lowerB) {
            return lowerA < lowerB;
        }
        return a.name < b.name;
    });
    return entries;
}

void EditorWorkspace::EnsureDirectoryLoaded(ExplorerState& state,
                                            const std::filesystem::path& directory) {
    const std::wstring key = directory.wstring();
    if (state.cache.find(key) != state.cache.end()) {
        return;
    }
    state.cache.emplace(key, ReadExplorerDirectory(directory));
}

void EditorWorkspace::PollExplorerChanges(double time) {
    if (lastExplorerSyncTime_ >= 0.0 && time >= lastExplorerSyncTime_ &&
        time - lastExplorerSyncTime_ < 0.2) {
        return;
    }
    lastExplorerSyncTime_ = time;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        if (SyncExplorerWithDisk(*panel)) {
            RebuildExplorerRows(*panel);
        }
    }
}

bool EditorWorkspace::SyncExplorerWithDisk(Panel& panel) {
    ExplorerState& state = panel.explorer;
    if (state.root.empty()) {
        return false;
    }
    std::error_code ec;
    const bool hasRoot = std::filesystem::exists(state.root, ec);
    const bool rootValid = hasRoot && std::filesystem::is_directory(state.root, ec);
    bool changed = false;
    if (hasRoot != state.hasRoot || rootValid != state.rootValid) {
        state.hasRoot = hasRoot;
        state.rootValid = rootValid;
        changed = true;
    }
    if (!state.rootValid) {
        if (!state.cache.empty()) {
            state.cache.clear();
            changed = true;
        }
        return changed;
    }
    // Check the root and every expanded directory. Collapsed directories are
    // rescanned when expanded, so watching them would only add I/O.
    std::vector<std::filesystem::path> directories;
    directories.push_back(state.root);
    for (auto it = state.expanded.begin(); it != state.expanded.end();) {
        if (*it == state.rootKey) {
            ++it;
            continue;
        }
        const std::filesystem::path directory(*it);
        if (std::filesystem::is_directory(directory, ec)) {
            directories.push_back(directory);
            ++it;
        } else {
            // Removed directories should not auto-expand again if recreated.
            it = state.expanded.erase(it);
            changed = true;
        }
    }
    for (const std::filesystem::path& directory : directories) {
        std::vector<FileEntry> entries = ReadExplorerDirectory(directory);
        const std::wstring key = directory.wstring();
        auto found = state.cache.find(key);
        if (found == state.cache.end()) {
            state.cache.emplace(key, std::move(entries));
            changed = true;
            continue;
        }
        const std::vector<FileEntry>& old = found->second;
        bool same = old.size() == entries.size();
        if (same) {
            for (std::size_t i = 0; i < old.size(); ++i) {
                if (old[i].isDirectory != entries[i].isDirectory ||
                    !SamePathIgnoringCase(old[i].path, entries[i].path)) {
                    same = false;
                    break;
                }
            }
        }
        if (!same) {
            found->second = std::move(entries);
            changed = true;
        }
    }
    if (changed) {
        state.rowsDirty = true;
    }
    return changed;
}

void EditorWorkspace::AppendExplorerRows(Panel& panel, const std::filesystem::path& directory,
                                         int depth) {
    ExplorerState& state = panel.explorer;
    EnsureDirectoryLoaded(state, directory);
    const auto found = state.cache.find(directory.wstring());
    if (found == state.cache.end()) {
        return;
    }
    const std::vector<FileEntry>& entries = found->second;
    for (const FileEntry& entry : entries) {
        const std::wstring key = entry.path.wstring();
        const bool expanded = entry.isDirectory && state.expanded.count(key) > 0;
        state.rows.push_back(
            {key, entry.name, entry.isDirectory, expanded, depth, false, false});
        if (expanded) {
            AppendExplorerRows(panel, entry.path, depth + 1);
        }
    }
}

void EditorWorkspace::RebuildExplorerRows(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.rows.clear();
    state.rowsDirty = false;
    if (!state.rootValid) {
        ClampExplorerScroll(panel);
        return;
    }
    const bool rootExpanded = state.expanded.count(state.rootKey) > 0;
    state.rows.push_back(
        {state.rootKey, state.rootName, true, rootExpanded, 0, true, false});
    if (rootExpanded) {
        AppendExplorerRows(panel, state.root, 1);
    }
    AppendPendingInlineRow(panel);
    PruneExplorerSelection(panel);
    ClampExplorerScroll(panel);
}

void EditorWorkspace::AppendPendingInlineRow(Panel& panel) {
    if (inlineEdit_.kind != InlineEditKind::NewFile &&
        inlineEdit_.kind != InlineEditKind::NewFolder) {
        return;
    }
    if (inlineEdit_.panelId != panel.id) {
        return;
    }
    ExplorerState& state = panel.explorer;
    if (!state.rootValid) {
        return;
    }

    const std::filesystem::path& directory = inlineEdit_.targetPath;
    int depth = 1;
    size_t insertAt = state.rows.size();
    if (directory.lexically_normal() != state.root.lexically_normal()) {
        const std::wstring key = directory.wstring();
        int directoryRow = -1;
        for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
            if (!state.rows[i].pendingCreate && state.rows[i].key == key) {
                directoryRow = i;
                break;
            }
        }
        if (directoryRow >= 0) {
            depth = state.rows[directoryRow].depth + 1;
            insertAt = static_cast<size_t>(directoryRow + 1);
            while (insertAt < state.rows.size() &&
                   state.rows[insertAt].depth > state.rows[directoryRow].depth) {
                ++insertAt;
            }
        }
    }
    VisibleRow pending;
    pending.key = kPendingEntryKey;
    pending.name = inlineEdit_.text;
    pending.isDirectory = inlineEdit_.kind == InlineEditKind::NewFolder;
    pending.depth = depth;
    pending.pendingCreate = true;
    state.rows.insert(state.rows.begin() + static_cast<std::ptrdiff_t>(insertAt),
                      std::move(pending));
}

Rect EditorWorkspace::ExplorerListRect(const Panel& panel) const {
    const float titleHeight = std::min(S(kExplorerRowHeight), panel.rect.h);
    const float top = panel.rect.y + titleHeight;
    return {panel.rect.x, top, panel.rect.w, std::max(0.0f, panel.rect.bottom() - top)};
}

Rect EditorWorkspace::ExplorerTitleRect(const Panel& panel) const {
    const float titleHeight = std::min(S(kExplorerRowHeight), panel.rect.h);
    return {panel.rect.x, panel.rect.y, panel.rect.w, std::max(0.0f, titleHeight)};
}

void EditorWorkspace::ClampExplorerScroll(Panel& panel) {
    ExplorerState& state = panel.explorer;
    const Rect list = ExplorerListRect(panel);
    const float rowHeight = S(kExplorerRowHeight);
    const float content =
        rowHeight * static_cast<float>(state.rows.empty() ? 0 : state.rows.size() - 1);
    const float maxScroll = std::max(0.0f, content - std::max(0.0f, list.h));
    state.scroll = std::clamp(state.scroll, 0.0f, maxScroll);
}
