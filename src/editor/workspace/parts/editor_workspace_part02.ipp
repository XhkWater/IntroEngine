void EditorWorkspace::CollectSplitters(LayoutNode* node) {
    if (!node || node->leaf) {
        return;
    }
    const Rect& bounds = node->bounds;
    if (bounds.w > 0.0f && bounds.h > 0.0f) {
        const float ratio = ClampSplitRatio(node, node->ratio, bounds);
        const float hitSize = S(8.0f);
        if (node->horizontal) {
            const float dividerX = bounds.x + bounds.w * ratio;
            const float width = std::min(hitSize, bounds.w);
            splitters_.push_back({node, true, bounds,
                                  {dividerX - width * 0.5f, bounds.y, width, bounds.h},
                                  0.0f});
        } else {
            const float dividerY = bounds.y + bounds.h * ratio;
            const float height = std::min(hitSize, bounds.h);
            splitters_.push_back({node, false, bounds,
                                  {bounds.x, dividerY - height * 0.5f, bounds.w, height},
                                  0.0f});
        }
    }
    CollectSplitters(node->first.get());
    CollectSplitters(node->second.get());
}

std::unique_ptr<EditorWorkspace::LayoutNode> EditorWorkspace::DetachLeaf(int panelId) {
    LayoutNode* leaf = FindLeafNode(panelId);
    if (!leaf) {
        return nullptr;
    }
    LayoutNode* parent = leaf->parent;
    if (!parent) {
        leaf->parent = nullptr;
        return std::move(root_);
    }
    LayoutNode* grand = parent->parent;
    const bool parentWasFirst = grand && grand->first.get() == parent;
    const bool leafWasFirst = parent->first.get() == leaf;

    std::unique_ptr<LayoutNode> leafHolder;
    std::unique_ptr<LayoutNode> sibling;
    if (leafWasFirst) {
        leafHolder = std::move(parent->first);
        sibling = std::move(parent->second);
    } else {
        leafHolder = std::move(parent->second);
        sibling = std::move(parent->first);
    }
    leafHolder->parent = nullptr;
    sibling->parent = grand;
    if (!grand) {
        root_ = std::move(sibling);
    } else if (parentWasFirst) {
        grand->first = std::move(sibling);
    } else {
        grand->second = std::move(sibling);
    }
    return leafHolder;
}

void EditorWorkspace::SurroundLeaf(LayoutNode* leaf, std::unique_ptr<LayoutNode> sibling,
                                   bool siblingBefore, bool horizontal) {
    if (!leaf || !sibling) {
        return;
    }
    LayoutNode* parent = leaf->parent;
    const bool leafWasFirst = parent && parent->first.get() == leaf;

    std::unique_ptr<LayoutNode> leafHolder;
    if (!parent) {
        leafHolder = std::move(root_);
    } else if (leafWasFirst) {
        leafHolder = std::move(parent->first);
    } else {
        leafHolder = std::move(parent->second);
    }

    auto split = std::make_unique<LayoutNode>();
    split->leaf = false;
    split->horizontal = horizontal;
    split->ratio = 0.5f;
    split->parent = parent;
    leafHolder->parent = split.get();
    sibling->parent = split.get();
    if (siblingBefore) {
        split->first = std::move(sibling);
        split->second = std::move(leafHolder);
    } else {
        split->first = std::move(leafHolder);
        split->second = std::move(sibling);
    }

    if (!parent) {
        root_ = std::move(split);
    } else if (leafWasFirst) {
        parent->first = std::move(split);
    } else {
        parent->second = std::move(split);
    }
}

void EditorWorkspace::RenumberTitles() {
    int counts[4] = {0, 0, 0, 0};
    for (auto& panel : panels_) {
        const int typeIndex = static_cast<int>(panel->type);
        ++counts[typeIndex];
        if (panel->type == PanelType::SceneEditor) {
            panel->title = ScenePanelTitle(*panel);
            continue;
        }
        if (panel->type == PanelType::MaterialGraph) {
            const std::filesystem::path materialPath =
                panel->material ? panel->material->MaterialFilePath()
                                : std::filesystem::path{};
            panel->title = materialPath.empty()
                               ? std::string(PanelBaseLabel(panel->type))
                               : platform::PathToUtf8(materialPath.filename());
            continue;
        }
        if (panel->type == PanelType::CodeEditor) {
            if (panel->code && panel->code->TabCount() > 0) {
                panel->title = panel->code->ActiveTitle();
                continue;
            }
        }
        std::string title = PanelBaseLabel(panel->type);
        if (counts[typeIndex] > 1) {
            title += " " + std::to_string(counts[typeIndex]);
        }
        panel->title = std::move(title);
    }
}

void EditorWorkspace::BindScene(Panel& panel, const std::filesystem::path& scenePath) {
    if (panel.type != PanelType::SceneEditor || scenePath.empty()) {
        return;
    }
    if (!panel.scenePath.empty()) {
        // Binding another file leaves the previous scene editor view.
        (void)PersistSceneEditorCamera(panel);
    }
    panel.scenePath = scenePath.lexically_normal();
    CancelScenePropertyEdit();
    ClearInlineEdit();
    if (outlinerDragPanelId_ == panel.id) {
        outlinerDragPanelId_ = -1;
        outlinerDragIds_.clear();
        outlinerDropTargetId_ = -1;
        outlinerDropValid_ = false;
    }
    if (sceneMarquee_.panelId == panel.id) {
        sceneMarquee_ = SceneMarqueeState{};
    }
    hoverSceneObjectId_ = -1;
    LoadSceneDocument(panel);
    RenumberTitles();
}

void EditorWorkspace::PruneMissingScenes() {
    bool changed = false;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
            continue;
        }
        std::error_code ec;
        if (!std::filesystem::is_regular_file(panel->scenePath, ec)) {
            if (propertyEdit_.panelId == panel->id) {
                propertyEdit_ = PropertyEditState{};
            }
            if (inlineEdit_.panelId == panel->id) {
                ClearInlineEdit();
            }
            if (outlinerDragPanelId_ == panel->id) {
                outlinerDragPanelId_ = -1;
                outlinerDragIds_.clear();
                outlinerDropTargetId_ = -1;
                outlinerDropValid_ = false;
            }
            panel->scenePath.clear();
            ResetSceneState(*panel);
            panel->lastTitleClickTime = -10000.0;
            changed = true;
        }
    }
    if (changed) {
        RenumberTitles();
    }
}

void EditorWorkspace::BrowseSceneFile(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !onBrowseSceneFile) {
        return;
    }
    std::filesystem::path initial = projectRoot_;
    if (!panel.scenePath.empty() && !panel.scenePath.parent_path().empty()) {
        initial = panel.scenePath.parent_path();
    }
    onBrowseSceneFile(panel.id, initial);
}

void EditorWorkspace::BrowseMaterialFile(Panel& panel) {
    if (panel.type != PanelType::MaterialGraph || !panel.material || !onBrowseMaterialFile) {
        return;
    }
    std::filesystem::path initial = panel.material->MaterialFilePath();
    std::error_code ec;
    if (initial.empty()) {
        initial = projectRoot_ / L"Materials";
    } else if (!std::filesystem::is_regular_file(initial, ec)) {
        // The built-in example is virtual until saved; start in Materials/.
        initial = initial.parent_path();
    }
    onBrowseMaterialFile(panel.id, initial);
}

void EditorWorkspace::BrowseSceneMaterialFile(Panel& panel, int rendererIndex) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded ||
        !onBrowseSceneMaterialFile) {
        return;
    }
    SceneObject* object = panel.scene.doc.FindObject(panel.scene.activeObject);
    if (!object || rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return;
    }
    const SceneMeshRenderer& renderer =
        object->meshRenderers[static_cast<size_t>(rendererIndex)];
    std::filesystem::path initial = projectRoot_.empty()
                                        ? std::filesystem::path{}
                                        : (projectRoot_ / L"Materials");
    std::error_code ec;
    const std::filesystem::path resolved =
        ResolveSceneMaterialPath(projectRoot_, renderer.materialFile);
    if (!resolved.empty() && std::filesystem::is_regular_file(resolved, ec)) {
        initial = resolved;
    } else if (!resolved.empty() &&
               std::filesystem::is_directory(resolved.parent_path(), ec)) {
        initial = resolved.parent_path();
    }
    onBrowseSceneMaterialFile(panel.id, panel.scene.activeObject, rendererIndex, initial);
}

bool EditorWorkspace::SetSceneMeshRendererMaterialFile(
    int panelId, int objectId, int rendererIndex, const std::filesystem::path& path,
    std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        return fail("场景编辑器不可用");
    }
    SceneObject* object = panel->scene.doc.FindObject(objectId);
    if (!object) {
        return fail("物体已不存在");
    }
    if (rendererIndex < 0 ||
        static_cast<size_t>(rendererIndex) >= object->meshRenderers.size()) {
        return fail("Mesh Renderer 已不存在");
    }
    std::error_code ec;
    if (!IsMaterialFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return fail("请选择 .imaterial 材质文件");
    }
    std::filesystem::path absolute = std::filesystem::absolute(path, ec);
    if (ec) {
        absolute = path;
    }
    absolute = absolute.lexically_normal();
    std::string stored = absolute.generic_u8string();
    if (!projectRoot_.empty()) {
        const std::filesystem::path root = projectRoot_.lexically_normal();
        if (PathIsInsideOrEqualIgnoringCase(absolute, root / L"Materials")) {
            stored = absolute.lexically_relative(root).generic_u8string();
        }
    }
    SceneMeshRenderer& renderer = object->meshRenderers[static_cast<size_t>(rendererIndex)];
    if (renderer.materialFile == stored) {
        return true;
    }
    renderer.materialFile = stored;
    if (propertyEdit_.panelId == panelId && propertyEdit_.objectId == objectId &&
        propertyEdit_.rendererIndex == rendererIndex &&
        propertyEdit_.field == ScenePropertyField::MeshRendererMaterialFile) {
        propertyEdit_ = PropertyEditState{};
    }
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, "修改材质文件");
    LogInfo("Assigned material '%s' to Mesh Renderer %d of object %d",
            platform::PathToUtf8(absolute).c_str(), rendererIndex, objectId);
    return true;
}

bool EditorWorkspace::BindSceneFile(int panelId, const std::filesystem::path& path) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    std::error_code ec;
    if (!IsSceneFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    activePanelId_ = panel->id;
    BindScene(*panel, path);
    return true;
}

bool EditorWorkspace::BindMaterialFile(int panelId, const std::filesystem::path& path) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::MaterialGraph || !panel->material) {
        return false;
    }
    std::error_code ec;
    if (!IsMaterialFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    std::string error;
    if (!panel->material->OpenMaterialFile(path, &error)) {
        return false;
    }
    activePanelId_ = panel->id;
    // Clear any pending title double-click so opening via drag/dialog does not
    // pair with an earlier single click on the title.
    panel->lastTitleClickTime = -10000.0;
    RenumberTitles();
    return true;
}

bool EditorWorkspace::SetMaterialImagePath(int panelId, int nodeId,
                                           const std::filesystem::path& path,
                                           std::string* error) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::MaterialGraph || !panel->material) {
        if (error) {
            *error = "材质编辑器已关闭";
        }
        return false;
    }
    activePanelId_ = panel->id;
    return panel->material->SetNodeImagePath(nodeId, path, error);
}

int EditorWorkspace::OpenSceneEditor(const std::filesystem::path& scenePath) {
    ComputeLayout();
    Panel* target = nullptr;
    if (Panel* active = FindPanel(activePanelId_)) {
        if (active->type == PanelType::SceneEditor && active->scenePath.empty()) {
            target = active;
        }
    }
    if (!target) {
        for (auto& panel : panels_) {
            if (panel->type == PanelType::SceneEditor && panel->scenePath.empty()) {
                target = panel.get();
                break;
            }
        }
    }
    int panelId = -1;
    if (!target) {
        panelId = OpenPanel(PanelType::SceneEditor);
        target = FindPanel(panelId);
    } else {
        panelId = target->id;
    }
    if (target) {
        activePanelId_ = target->id;
        if (!scenePath.empty() && IsSceneFilePath(scenePath)) {
            BindScene(*target, scenePath);
        }
    }
    RefreshOtherExplorers(-1);
    ComputeLayout();
    return panelId;
}

bool EditorWorkspace::DropSceneFileAt(float x, float y, const std::filesystem::path& path) {
    ComputeLayout();
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::SceneEditor ||
        !panel->headerRect.contains(x, y)) {
        return false;
    }
    std::error_code ec;
    if (!IsSceneFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    BindScene(*panel, path);
    // Clear any pending title double-click so opening via drop does not pair
    // with an earlier single click on the title.
    panel->lastTitleClickTime = -10000.0;
    activePanelId_ = panel->id;
    return true;
}

bool EditorWorkspace::DropMaterialFileAt(float x, float y, const std::filesystem::path& path) {
    ComputeLayout();
    Panel* panel = PanelAt(x, y);
    if (!panel || panel->type != PanelType::MaterialGraph ||
        !panel->rect.contains(x, y)) {
        return false;
    }
    std::error_code ec;
    if (!IsMaterialFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    return BindMaterialFile(panel->id, path);
}

bool EditorWorkspace::DropScriptFileOnSceneObjectAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded || paths.empty()) {
        return false;
    }
    const int hitObject = PickSceneObject(panel, x, y);
    if (hitObject < 0) {
        return false;
    }
    for (const std::filesystem::path& source : paths) {
        std::error_code ec;
        if (!IsScriptFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
            continue;
        }
        return AttachScriptFileToSceneObject(panel, hitObject, source);
    }
    return false;
}

bool EditorWorkspace::AttachScriptFileForPreview(int panelId, int objectId,
                                                 const std::filesystem::path& source) {
    Panel* panel = FindPanel(panelId);
    return panel && AttachScriptFileToSceneObject(*panel, objectId, source);
}

bool EditorWorkspace::AttachScriptFileToSceneObject(Panel& panel, int objectId,
                                                    const std::filesystem::path& source) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(objectId);
    if (!object) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(source, ec)) {
        return false;
    }

    // Scripts dropped from outside the project are copied into Assets/Scripts
    // first, so the scene always references a project-relative file. Files
    // already inside the project keep their own path instead of being copied
    // into a numbered duplicate.
    std::filesystem::path storedPath = source;
    const std::filesystem::path scriptsDir = projectRoot_ / L"Assets" / L"Scripts";
    if (!PathIsInsideOrEqualIgnoringCase(source, projectRoot_)) {
        std::filesystem::create_directories(scriptsDir, ec);
        const std::filesystem::path destination = UniqueCopyTarget(source, scriptsDir);
        if (destination.empty()) {
            LogWarn("Could not copy dropped script '%s' into Assets/Scripts",
                    platform::PathToUtf8(source).c_str());
            return false;
        }
        std::filesystem::copy_file(source, destination,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            LogWarn("Could not copy dropped script '%s': %s",
                    platform::PathToUtf8(source).c_str(), ec.message().c_str());
            return false;
        }
        storedPath = destination;
    }

    std::ifstream scriptIn(storedPath, std::ios::binary);
    if (!scriptIn) {
        LogWarn("Could not read script '%s'", platform::PathToUtf8(storedPath).c_str());
        return false;
    }
    std::ostringstream scriptBuffer;
    scriptBuffer << scriptIn.rdbuf();
    std::filesystem::path relativePath = std::filesystem::relative(storedPath, projectRoot_, ec);
    if (ec || relativePath.empty()) {
        relativePath = storedPath.filename();
    }
    std::string relative = platform::PathToUtf8(relativePath.generic_wstring());
    const intro::ScriptParseResult parsed =
        intro::ParseScriptSource(scriptBuffer.str(), relative);
    if (!parsed.errors.empty()) {
        lastScriptBuild_ = intro::ScriptBuildResult{};
        lastScriptBuild_.success = false;
        lastScriptBuild_.summary = "脚本解析失败";
        scriptDebugLog_.clear();
        for (const std::string& error : parsed.errors) {
            lastScriptBuild_.messages.push_back({intro::ScriptMessage::Kind::Error, error});
            scriptDebugLog_.push_back("[错误] " + error);
            LogWarn("Script parse error: %s", error.c_str());
        }
        InvalidateScriptInfoCache();
        return false;
    }

    int attached = 0;
    for (const intro::ScriptClassInfo& cls : parsed.classes) {
        bool duplicate = false;
        for (const SceneScriptInstance& existing : object->scripts) {
            if (existing.path == relative && existing.className == cls.name) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            continue;
        }
        SceneScriptInstance instance;
        instance.path = relative;
        instance.className = cls.name;
        for (const intro::ScriptFieldInfo& fieldInfo : cls.fields) {
            SceneScriptField field;
            field.name = fieldInfo.name;
            field.type = static_cast<int>(fieldInfo.type);
            for (int i = 0; i < 4; ++i) {
                field.value[i] = fieldInfo.defaultValues[i];
            }
            field.text = fieldInfo.defaultString;
            instance.fields.push_back(std::move(field));
        }
        object->scripts.push_back(std::move(instance));
        ++attached;
    }
    InvalidateScriptInfoCache();
    if (attached == 0) {
        LogInfo("Script '%s' is already attached to object %d", relative.c_str(), objectId);
        return false;
    }
    MarkSceneDirty(panel);
    CommitSceneHistory(panel, "挂载脚本组件");
    activePanelId_ = panel.id;
    LogInfo("Attached %d script component(s) from '%s' to '%s'", attached, relative.c_str(),
            object->name.c_str());
    CompileProjectScriptsForPanel(panel);
    return true;
}

void EditorWorkspace::CompileProjectScriptsForPanel(Panel& panel) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    CompileProjectScriptsForDocument(panel.scene.doc);
}

void EditorWorkspace::CompileProjectScriptsForDocument(const SceneDocument& doc) {
    InvalidateScriptInfoCache();
    lastScriptBuild_ = intro::CompileProjectScripts(projectRoot_, doc);
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back("[" + lastScriptBuild_.summary + "]");
    for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
        std::string line;
        if (message.kind == intro::ScriptMessage::Kind::Error) {
            line = "[错误] " + message.text;
        } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
            line = "[警告] " + message.text;
        } else {
            line = "[信息] " + message.text;
        }
        scriptDebugLog_.push_back(line);
        if (message.kind == intro::ScriptMessage::Kind::Error) {
            LogWarn("Script compile error: %s", message.text.c_str());
        } else {
            LogInfo("Script compile: %s", message.text.c_str());
        }
    }

    // The player always starts the project's default scene through that
    // scene's default camera. Block "编译" (and therefore "运行") when there is
    // no such scene or camera, instead of letting the player fail at startup.
    // Prefer the in-memory copy so an explicit default-camera change works
    // before the scene has been saved again.
    const auto addRunBlockingError = [&](const std::string& text) {
        if (lastScriptBuild_.summary.empty() ||
            lastScriptBuild_.summary.rfind("编译成功", 0) == 0) {
            lastScriptBuild_.summary = "编译失败：默认场景未就绪";
        }
        lastScriptBuild_.success = false;
        lastScriptBuild_.messages.push_back({intro::ScriptMessage::Kind::Error, text});
        scriptDebugLog_.push_back("[错误] " + text);
        LogWarn("Script compile blocked: %s", text.c_str());
    };
    const std::filesystem::path defaultScene = DefaultScenePath();
    if (defaultScene.empty()) {
        addRunBlockingError("项目没有默认场景，无法运行；请先在项目中添加场景并设置默认场景");
    } else {
        const SceneDocument* defaultDoc = nullptr;
        SceneDocument loadedDefault;
        for (const auto& panel : panels_) {
            if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
                SamePathIgnoringCase(panel->scenePath, defaultScene)) {
                defaultDoc = &panel->scene.doc;
                break;
            }
        }
        if (!defaultDoc) {
            if (loadedDefault.LoadFromFile(defaultScene)) {
                defaultDoc = &loadedDefault;
            } else {
                addRunBlockingError("默认场景加载失败：" +
                                    platform::PathToUtf8(defaultScene));
            }
        }
        if (defaultDoc && defaultDoc->DefaultCameraId() < 0) {
            addRunBlockingError("默认场景 " +
                                platform::PathToUtf8(defaultScene.filename()) +
                                " 没有默认相机，无法运行；请在场景属性中设置默认相机后重新编译");
        }
    }

    if (!scriptDebugLog_.empty()) {
        scriptDebugLog_.front() = "[" + lastScriptBuild_.summary + "]";
    }
    LogInfo("Script build finished: %s", lastScriptBuild_.summary.c_str());
    ShowScriptOutput(0);
}

void EditorWorkspace::CompileLoadedSceneScripts(bool showOnFailure) {
    InvalidateScriptInfoCache();
    std::vector<const SceneDocument*> documents;
    for (const auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
            documents.push_back(&panel->scene.doc);
        }
    }
    lastScriptBuild_ = intro::CompileProjectScripts(projectRoot_, documents);
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back("[" + lastScriptBuild_.summary + "]");
    for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
        std::string line;
        if (message.kind == intro::ScriptMessage::Kind::Error) {
            line = "[错误] " + message.text;
            LogWarn("Script compile error: %s", message.text.c_str());
        } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
            line = "[警告] " + message.text;
            LogInfo("Script compile: %s", message.text.c_str());
        } else {
            line = "[信息] " + message.text;
            LogInfo("Script compile: %s", message.text.c_str());
        }
        scriptDebugLog_.push_back(std::move(line));
    }
    if (!scriptDebugLog_.empty()) {
        scriptDebugLog_.front() = "[" + lastScriptBuild_.summary + "]";
    }
    LogInfo("Script rebuild finished: %s", lastScriptBuild_.summary.c_str());
    if (!lastScriptBuild_.success && showOnFailure) {
        ShowScriptOutput(0);
    }
}

void EditorWorkspace::RemoveScriptComponentsForDeletedPaths(
    const std::vector<std::filesystem::path>& targets) {
    if (projectRoot_.empty() || targets.empty()) {
        return;
    }
    std::error_code rootError;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, rootError).lexically_normal();
    if (rootError) {
        return;
    }
    std::vector<std::filesystem::path> normalizedTargets;
    for (const std::filesystem::path& target : targets) {
        if (target.empty()) {
            continue;
        }
        std::error_code targetError;
        std::filesystem::path absolute = std::filesystem::absolute(target, targetError);
        if (targetError) {
            absolute = target;
        }
        normalizedTargets.push_back(absolute.lexically_normal());
    }
    if (normalizedTargets.empty()) {
        return;
    }

    bool removedAny = false;
    std::vector<std::string> removedRelativePaths;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        struct PendingRemoval {
            int objectId = -1;
            std::vector<std::string> scriptPaths;
        };
        std::vector<PendingRemoval> removals;
        for (const SceneObject& snapshot : panel->scene.doc.Objects()) {
            PendingRemoval removal;
            removal.objectId = snapshot.id;
            for (const SceneScriptInstance& script : snapshot.scripts) {
                if (script.path.empty()) {
                    continue;
                }
                const std::filesystem::path scriptPath =
                    (root / platform::PathFromUtf8(script.path)).lexically_normal();
                for (const std::filesystem::path& target : normalizedTargets) {
                    if (PathIsSame(scriptPath, target) ||
                        PathIsInsideOrEqualIgnoringCase(scriptPath, target)) {
                        removal.scriptPaths.push_back(script.path);
                        break;
                    }
                }
            }
            if (!removal.scriptPaths.empty()) {
                removals.push_back(std::move(removal));
            }
        }
        if (removals.empty()) {
            continue;
        }
        if (propertyEdit_.scriptInstance >= 0) {
            CancelScenePropertyEdit();
        }
        bool panelChanged = false;
        for (const PendingRemoval& removal : removals) {
            SceneObject* object = panel->scene.doc.FindObject(removal.objectId);
            if (!object) {
                continue;
            }
            const size_t before = object->scripts.size();
            object->scripts.erase(
                std::remove_if(object->scripts.begin(), object->scripts.end(),
                               [&](const SceneScriptInstance& script) {
                                   const std::filesystem::path scriptPath =
                                       (root / platform::PathFromUtf8(script.path))
                                           .lexically_normal();
                                   for (const std::filesystem::path& target :
                                        normalizedTargets) {
                                       if (PathIsSame(scriptPath, target) ||
                                           PathIsInsideOrEqualIgnoringCase(scriptPath, target)) {
                                           return true;
                                       }
                                   }
                                   return false;
                               }),
                object->scripts.end());
            if (object->scripts.size() != before) {
                panelChanged = true;
                removedAny = true;
                for (const std::string& path : removal.scriptPaths) {
                    if (std::find(removedRelativePaths.begin(), removedRelativePaths.end(),
                                  path) == removedRelativePaths.end()) {
                        removedRelativePaths.push_back(path);
                    }
                }
            }
        }
        if (panelChanged) {
            MarkSceneDirty(*panel);
            CommitSceneHistory(*panel, "移除脚本组件");
        }
    }
    if (!removedAny) {
        return;
    }
    for (const std::string& path : removedRelativePaths) {
        scriptDiskState_.erase(path);
    }
    InvalidateScriptInfoCache();
    CompileLoadedSceneScripts(true);
}

void EditorWorkspace::ShowScriptOutput(int tab) {
    scriptOutputVisible_ = true;
    scriptOutputTab_ = std::clamp(tab, 0, 1);
    scriptOutputScroll_ = 0.0f;
}

EditorWorkspace::ScriptDiskState EditorWorkspace::ReadScriptDiskState(
    const std::filesystem::path& path) {
    EditorWorkspace::ScriptDiskState state;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
        return state;
    }
    state.writeTime = (static_cast<std::uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) |
                      static_cast<std::uint64_t>(info.ftLastWriteTime.dwLowDateTime);
    state.size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) |
                 static_cast<std::uint64_t>(info.nFileSizeLow);
    return state;
}

void EditorWorkspace::RemountSceneScriptFields(
    const std::vector<intro::ScriptClassInfo>& classes) {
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
                const intro::ScriptClassInfo* info = nullptr;
                for (const intro::ScriptClassInfo& cls : classes) {
                    if (cls.name == script.className &&
                        PathIsSame(platform::PathFromUtf8(cls.sourcePath),
                                   platform::PathFromUtf8(script.path))) {
                        info = &cls;
                        break;
                    }
                }
                if (!info) {
                    continue;
                }
                std::vector<SceneScriptField> merged;
                merged.reserve(info->fields.size());
                for (const intro::ScriptFieldInfo& fieldInfo : info->fields) {
                    SceneScriptField field;
                    field.name = fieldInfo.name;
                    field.type = static_cast<int>(fieldInfo.type);
                    for (int k = 0; k < 4; ++k) {
                        field.value[k] = fieldInfo.defaultValues[k];
                    }
                    field.text = fieldInfo.defaultString;
                    // Preserve inspector values only when both name and type
                    // are unchanged; a type change starts from the new default.
                    for (const SceneScriptField& old : script.fields) {
                        if (old.name != field.name) {
                            continue;
                        }
                        if (old.type == field.type || old.type < 0) {
                            for (int k = 0; k < 4; ++k) {
                                field.value[k] = old.value[k];
                            }
                            if (field.type == static_cast<int>(intro::ScriptFieldType::String)) {
                                field.text = old.text;
                            }
                        }
                        break;
                    }
                    merged.push_back(std::move(field));
                }
                bool same = merged.size() == script.fields.size();
                if (same) {
                    for (size_t i = 0; i < merged.size(); ++i) {
                        const SceneScriptField& a = merged[i];
                        const SceneScriptField& b = script.fields[i];
                        if (a.name != b.name || a.type != b.type ||
                            a.value[0] != b.value[0] || a.value[1] != b.value[1] ||
                            a.value[2] != b.value[2] || a.value[3] != b.value[3] ||
                            a.text != b.text) {
                            same = false;
                            break;
                        }
                    }
                }
                if (!same) {
                    script.fields = std::move(merged);
                    panelChanged = true;
                }
            }
        }
        if (panelChanged) {
            MarkSceneDirty(*panel);
        }
    }
}

void EditorWorkspace::HandleSavedScriptFiles(
    const std::vector<std::filesystem::path>& savedPaths) {
    if (projectRoot_.empty() || savedPaths.empty()) {
        return;
    }
    std::error_code rootError;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, rootError).lexically_normal();
    if (rootError) {
        return;
    }
    for (const std::filesystem::path& saved : savedPaths) {
        if (saved.empty() || !IsScriptFilePath(saved)) {
            continue;
        }
        std::error_code ec;
        const std::filesystem::path absolute =
            std::filesystem::absolute(saved, ec).lexically_normal();
        if (ec || !PathIsInsideOrEqualIgnoringCase(absolute, root)) {
            continue;
        }
        const std::filesystem::path relative =
            std::filesystem::relative(absolute, root, ec).lexically_normal();
        if (ec || relative.empty() || relative.begin()->wstring() == L"..") {
            continue;
        }
        const std::string relativeUtf8 = platform::PathToUtf8(relative.generic_wstring());
        scriptDiskState_[relativeUtf8] = ReadScriptDiskState(absolute);
        bool attached = false;
        for (const auto& panel : panels_) {
            if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
                continue;
            }
            for (const SceneObject& object : panel->scene.doc.Objects()) {
                for (const SceneScriptInstance& script : object.scripts) {
                    if (PathIsSame(platform::PathFromUtf8(script.path), relative)) {
                        attached = true;
                        break;
                    }
                }
                if (attached) {
                    break;
                }
            }
            if (attached) {
                break;
            }
        }
        // Saving a stand-alone helper file not attached to any loaded scene
        // does not schedule a rebuild.
        if (attached) {
            pendingScriptSyncPaths_.insert(relativeUtf8);
        }
    }
    if (pendingScriptSyncPaths_.empty()) {
        return;
    }
    RequestPendingScriptSync();
}

void EditorWorkspace::RequestPendingScriptSync() {
    if (pendingScriptSyncPaths_.empty() || !editorWindowFocused_) {
        return;
    }
    Panel* active = FindPanel(activePanelId_);
    if (!active || active->type != PanelType::SceneEditor || !active->scene.loaded) {
        return;
    }
    FlushPendingScriptSync();
}

void EditorWorkspace::FlushPendingScriptSync() {
    if (pendingScriptSyncPaths_.empty() || !editorWindowFocused_) {
        return;
    }
    Panel* active = FindPanel(activePanelId_);
    if (!active || active->type != PanelType::SceneEditor || !active->scene.loaded) {
        return;
    }
    if (propertyEdit_.scriptInstance >= 0) {
        ConfirmScenePropertyEdit(true);
    }
    const size_t pendingCount = pendingScriptSyncPaths_.size();
    pendingScriptSyncPaths_.clear();
    LogInfo("Rebuilding %zu pending script file(s) after scene focus",
            pendingCount);
    CompileLoadedSceneScripts(true);
    // Only a successful compile may remount components. A failed build keeps
    // the previous field metadata so user-edited inspector values survive.
    if (lastScriptBuild_.success) {
        RemountSceneScriptFields(lastScriptBuild_.classes);
    }
}

void EditorWorkspace::NotifyEditorWindowFocus(bool focused) {
    if (editorWindowFocused_ == focused) {
        return;
    }
    editorWindowFocused_ = focused;
    if (focused) {
        RequestPendingScriptSync();
    }
}

void EditorWorkspace::FocusPanelForPreview(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel) {
        return;
    }
    activePanelId_ = panelId;
    editorWindowFocused_ = true;
    lastFocusedScenePanelId_ =
        panel->type == PanelType::SceneEditor && panel->scene.loaded ? panel->id : -1;
    RequestPendingScriptSync();
}

void EditorWorkspace::PollScriptFileChanges(double time) {
    if (projectRoot_.empty()) {
        return;
    }
    if (lastScriptDiskPollTime_ >= 0.0 && time >= lastScriptDiskPollTime_ &&
        time - lastScriptDiskPollTime_ < 0.4) {
        return;
    }
    lastScriptDiskPollTime_ = time;
    std::error_code rootError;
    const std::filesystem::path root =
        std::filesystem::absolute(projectRoot_, rootError).lexically_normal();
    if (rootError) {
        return;
    }
    // A first sighting normally only seeds the baseline, but the scene may
    // carry stale fields if the script was changed before the poller saw it
    // (for example while the scene was closed). Queue those for remount.
    auto sourceDiffersFromScene = [](const std::filesystem::path& absolute,
                                     const SceneScriptInstance& script) {
        std::ifstream input(absolute, std::ios::binary);
        if (!input) {
            return false;
        }
        std::ostringstream buffer;
        buffer << input.rdbuf();
        const intro::ScriptParseResult parsed =
            intro::ParseScriptSource(buffer.str(), script.path);
        if (!parsed.errors.empty()) {
            return true;
        }
        const intro::ScriptClassInfo* info = nullptr;
        for (const intro::ScriptClassInfo& cls : parsed.classes) {
            if (cls.name == script.className) {
                info = &cls;
                break;
            }
        }
        if (!info || info->fields.size() != script.fields.size()) {
            return true;
        }
        // Saved scenes serialize script fields alphabetically, so compare the
        // metadata by field name rather than by declaration order.
        for (const intro::ScriptFieldInfo& parsedField : info->fields) {
            const SceneScriptField* sceneField = nullptr;
            for (const SceneScriptField& field : script.fields) {
                if (field.name == parsedField.name) {
                    sceneField = &field;
                    break;
                }
            }
            if (!sceneField ||
                sceneField->type != static_cast<int>(parsedField.type)) {
                return true;
            }
        }
        return false;
    };
    std::vector<std::filesystem::path> changed;
    std::vector<std::filesystem::path> deleted;
    for (const auto& panel : panels_) {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        for (const SceneObject& object : panel->scene.doc.Objects()) {
            for (const SceneScriptInstance& script : object.scripts) {
                if (script.path.empty()) {
                    continue;
                }
                const std::filesystem::path absolute =
                    (root / platform::PathFromUtf8(script.path)).lexically_normal();
                const ScriptDiskState state = ReadScriptDiskState(absolute);
                const auto it = scriptDiskState_.find(script.path);
                if (state.writeTime == 0 && state.size == 0) {
                    // A file present on an earlier poll that has disappeared was
                    // deleted or moved externally. Never-before-seen missing
                    // files stay untouched until an explicit compile.
                    if (it != scriptDiskState_.end() && it->second.writeTime != 0 &&
                        std::find(deleted.begin(), deleted.end(), absolute) == deleted.end()) {
                        deleted.push_back(absolute);
                    }
                    continue;
                }
                if (it == scriptDiskState_.end()) {
                    // First sighting seeds the baseline; only fields that
                    // already disagree with the current source schedule a sync.
                    scriptDiskState_[script.path] = state;
                    if (sourceDiffersFromScene(absolute, script) &&
                        std::find(changed.begin(), changed.end(), absolute) ==
                            changed.end()) {
                        changed.push_back(absolute);
                    }
                    continue;
                }
                if (it->second.writeTime == state.writeTime &&
                    it->second.size == state.size) {
                    continue;
                }
                scriptDiskState_[script.path] = state;
                if (std::find(changed.begin(), changed.end(), absolute) == changed.end()) {
                    changed.push_back(absolute);
                }
            }
        }
    }
    if (!changed.empty()) {
        HandleSavedScriptFiles(changed);
    }
    if (!deleted.empty()) {
        RemoveScriptComponentsForDeletedPaths(deleted);
    }
}

void EditorWorkspace::CompileProjectScriptsFromMenu() {
    const std::filesystem::path defaultScene = DefaultScenePath();
    Panel* target = nullptr;
    for (auto& panel : panels_) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
            SamePathIgnoringCase(panel->scenePath, defaultScene)) {
            target = panel.get();
            break;
        }
    }
    if (target) {
        CompileProjectScriptsForPanel(*target);
        return;
    }
    SceneDocument defaultDoc;
    if (!defaultScene.empty() && defaultDoc.LoadFromFile(defaultScene)) {
        CompileProjectScriptsForDocument(defaultDoc);
        return;
    }
    lastScriptBuild_ = intro::ScriptBuildResult{};
    lastScriptBuild_.success = false;
    lastScriptBuild_.summary = "编译失败";
    lastScriptBuild_.messages.push_back(
        {intro::ScriptMessage::Kind::Error,
         defaultScene.empty() ? "项目没有默认场景，无法确定要编译和运行的场景"
                              : "默认场景加载失败：" + platform::PathToUtf8(defaultScene)});
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back("[编译失败] " + lastScriptBuild_.messages.back().text);
    ShowScriptOutput(0);
}

void EditorWorkspace::AppendRunLogLine(const std::string& rawLine) {
    std::string line = rawLine;
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line.empty()) {
        return;
    }
    // The player already starts its semantic lines with [运行] / [警告] /
    // [错误]; preserve those so the debug tab can colour them.
    if (line.front() != '[') {
        line = "[运行] " + line;
    }
    scriptDebugLog_.push_back(std::move(line));
}

void EditorWorkspace::PollRunProcessLog() {
    if (runLogPath_.empty()) {
        return;
    }

    std::ifstream input(runLogPath_, std::ios::binary);
    if (input) {
        input.seekg(0, std::ios::end);
        const std::streamoff end = input.tellg();
        if (end >= 0) {
            const std::uint64_t size = static_cast<std::uint64_t>(end);
            if (size < runLogOffset_) {
                // The player truncates run.log when it starts. Start over on
                // the fresh file instead of waiting for it to catch up.
                runLogOffset_ = 0;
                runLogPending_.clear();
            }
            if (size > runLogOffset_) {
                input.seekg(static_cast<std::streamoff>(runLogOffset_), std::ios::beg);
                std::string chunk(static_cast<size_t>(size - runLogOffset_), '\0');
                input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
                const size_t read = static_cast<size_t>(input.gcount());
                runLogOffset_ += read;
                runLogPending_.append(chunk.data(), read);
                size_t newline = 0;
                while ((newline = runLogPending_.find('\n')) != std::string::npos) {
                    AppendRunLogLine(runLogPending_.substr(0, newline));
                    runLogPending_.erase(0, newline + 1);
                }
            }
        }
    }

    if (!runProcess_) {
        return;
    }
    if (WaitForSingleObject(static_cast<HANDLE>(runProcess_), 0) != WAIT_OBJECT_0) {
        return;
    }
    DWORD exitCode = 0;
    if (!GetExitCodeProcess(static_cast<HANDLE>(runProcess_), &exitCode)) {
        exitCode = 1;
    }
    if (!runLogPending_.empty()) {
        AppendRunLogLine(runLogPending_);
        runLogPending_.clear();
    }
    CloseHandle(static_cast<HANDLE>(runProcess_));
    runProcess_ = nullptr;
    scriptDebugLog_.push_back("[运行] 运行进程已退出（退出码 " +
                              std::to_string(static_cast<unsigned long>(exitCode)) + "）");
    if (exitCode != 0) {
        scriptDebugLog_.push_back(
            "[错误] 运行进程异常退出（退出码 " +
            std::to_string(static_cast<unsigned long>(exitCode)) +
            "），请查看上方日志");
    }
}

void EditorWorkspace::RunProjectScriptsFromMenu() {
    if (runProcess_) {
        if (WaitForSingleObject(static_cast<HANDLE>(runProcess_), 0) == WAIT_TIMEOUT) {
            scriptDebugLog_.push_back("[运行] 已有一个运行窗口正在运行，请先关闭它再重新运行");
            ShowScriptOutput(1);
            return;
        }
        CloseHandle(static_cast<HANDLE>(runProcess_));
        runProcess_ = nullptr;
    }

    // Always rebuild the default scene's scripts first. A failed compile
    // (including a missing default camera) leaves the output tab visible and
    // never launches a stale DLL.
    CompileProjectScriptsFromMenu();
    if (!lastScriptBuild_.success) {
        return;
    }

    std::error_code ec;
    const std::filesystem::path runRoot =
        std::filesystem::absolute(projectRoot_, ec).lexically_normal();
    if (ec) {
        scriptDebugLog_.push_back("[错误] 无法解析项目目录，不能启动运行窗口");
        ShowScriptOutput(1);
        return;
    }

    wchar_t modulePath[32768]{};
    const DWORD moduleLength = GetModuleFileNameW(nullptr, modulePath, 32768);
    if (moduleLength == 0 || moduleLength >= 32768) {
        scriptDebugLog_.push_back("[错误] 无法取得编辑器可执行文件路径，不能启动运行窗口");
        ShowScriptOutput(1);
        return;
    }

    const std::filesystem::path buildDir = runRoot / L".intro_build";
    std::filesystem::create_directories(buildDir, ec);
    const std::filesystem::path logPath = buildDir / L"run.log";
    {
        // Remove the previous run's log before the player opens a fresh one.
        // Its process may still be starting, so truncating here prevents the
        // debug tab from briefly replaying old run lines.
        std::ofstream truncate(logPath, std::ios::binary | std::ios::trunc);
    }
    runLogPath_ = logPath;
    runLogOffset_ = 0;
    runLogPending_.clear();

    std::wstring command = L"\"" + std::wstring(modulePath) + L"\" --run \"" +
                           runRoot.wstring() + L"\"";
    // Automation hook for the smoke harness: launch the real player normally
    // on the desktop, or (when this is set to a frame count) create the same
    // window hidden for N frames so launch + log streaming can be verified
    // without popping anything up. Unset in normal use.
    wchar_t hiddenFrames[32]{};
    const DWORD hiddenFramesLength = GetEnvironmentVariableW(
        L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", hiddenFrames, 32);
    if (hiddenFramesLength > 0 && hiddenFramesLength < 32) {
        const int frames = _wtoi(hiddenFrames);
        if (frames > 0) {
            command += L" --headless --run-frames " + std::to_wstring(frames);
        }
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    // The player's GLFW window is created hidden and shown without activating
    // it; the editor never steals focus for a run.
    startup.wShowWindow = SW_SHOWNOACTIVATE;
    PROCESS_INFORMATION process{};
    const BOOL started =
        CreateProcessW(std::wstring(modulePath).c_str(), command.data(), nullptr, nullptr,
                       FALSE, CREATE_UNICODE_ENVIRONMENT, nullptr, runRoot.c_str(),
                       &startup, &process);
    if (!started) {
        const DWORD error = GetLastError();
        scriptDebugLog_.push_back("[错误] 无法启动运行窗口（Win32 错误 " +
                                  std::to_string(static_cast<unsigned long>(error)) + "）");
        ShowScriptOutput(1);
        return;
    }
    CloseHandle(process.hThread);
    runProcess_ = process.hProcess;
    scriptDebugLog_.push_back("[运行] 已启动运行窗口，正在读取 .intro_build/run.log…");
    ShowScriptOutput(1);
}

EditorWorkspace::ScriptOutputLayout EditorWorkspace::ComputeScriptOutputLayout() const {
    const Rect work = WorkArea();
    ScriptOutputLayout layout;
    const float w = std::min(S(720.0f), std::max(S(260.0f), work.w - S(24.0f)));
    const float h = std::min(S(212.0f), std::max(S(120.0f), work.h - S(24.0f)));
    layout.drawer = {work.right() - w - S(12.0f), work.bottom() - h - S(12.0f), w, h};
    layout.header = {layout.drawer.x, layout.drawer.y, w, S(38.0f)};
    layout.tabCompile = {layout.drawer.x + S(68.0f), layout.drawer.y + S(7.0f), S(58.0f),
                         S(24.0f)};
    layout.tabDebug = {layout.tabCompile.right() + S(4.0f), layout.drawer.y + S(7.0f),
                       S(58.0f), S(24.0f)};
    layout.close = {layout.drawer.right() - S(30.0f), layout.drawer.y + S(8.0f), S(22.0f),
                    S(22.0f)};
    layout.content = {layout.drawer.x + S(14.0f), layout.header.bottom() + S(6.0f),
                      layout.drawer.w - S(28.0f), std::max(0.0f, layout.drawer.h - S(50.0f))};
    return layout;
}

void EditorWorkspace::UpdateScriptOutputInput(const UiInput& input) {
    const ScriptOutputLayout layout = ComputeScriptOutputLayout();
    if (input.mousePressed) {
        if (layout.tabCompile.contains(input.mouseX, input.mouseY)) {
            scriptOutputTab_ = 0;
            scriptOutputScroll_ = 0.0f;
        } else if (layout.tabDebug.contains(input.mouseX, input.mouseY)) {
            scriptOutputTab_ = 1;
            scriptOutputScroll_ = 0.0f;
        } else if (layout.close.contains(input.mouseX, input.mouseY)) {
            scriptOutputVisible_ = false;
        }
    }
    if (std::fabs(input.scrollY) > 0.001f && layout.content.contains(input.mouseX, input.mouseY)) {
        scriptOutputScroll_ = std::max(0.0f, scriptOutputScroll_ - input.scrollY * 3.0f);
    }
}

void EditorWorkspace::DrawScriptOutput(DrawList& drawList) {
    if (!scriptOutputVisible_) {
        return;
    }
    const ScriptOutputLayout layout = ComputeScriptOutputLayout();
    const Rect drawer = layout.drawer;
    if (drawer.w <= 1.0f || drawer.h <= 1.0f) {
        return;
    }
    // Soft shadow, surface and hairline border.
    drawList.AddRoundedRect({drawer.x + S(2.0f), drawer.y + S(8.0f), drawer.w, drawer.h},
                            S(12.0f), WithAlpha(theme_.shadow, 70));
    drawList.AddRoundedRect(drawer, S(12.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(drawer, S(12.0f), std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);
    drawList.AddRect({drawer.x + S(1.0f), layout.header.bottom() - S(1.0f),
                      drawer.w - S(2.0f), std::max(1.0f, S(1.0f))}, theme_.divider);

    const int titlePx = Px(13.0f);
    drawList.AddText(fonts_, drawer.x + S(14.0f),
                     BaselineInRect(layout.header, kFaceBold, titlePx), "输出", kFaceBold,
                     titlePx, theme_.text);

    const int tabPx = Px(12.0f);
    auto drawTab = [&](const Rect& rect, const char* label, int index) {
        const bool active = scriptOutputTab_ == index;
        const bool hovered = drawer.contains(mouseX_, mouseY_) &&
                             rect.contains(mouseX_, mouseY_);
        if (active) {
            drawList.AddRoundedRect(rect, S(6.0f), Mix(theme_.fieldBg, theme_.accent, 0.16f));
            drawList.AddRoundedRectOutline(rect, S(6.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 170));
        } else if (hovered) {
            drawList.AddRoundedRect(rect, S(6.0f), theme_.rowHover);
        }
        const float textWidth = fonts_.Measure(label, active ? kFaceBold : kFaceRegular, tabPx);
        drawList.AddText(fonts_, rect.center().x - textWidth * 0.5f,
                         BaselineInRect(rect, active ? kFaceBold : kFaceRegular, tabPx), label,
                         active ? kFaceBold : kFaceRegular, tabPx,
                         active ? theme_.accent : theme_.textDim);
    };
    drawTab(layout.tabCompile, "编译", 0);
    drawTab(layout.tabDebug, "调试", 1);

    const bool closeHover = drawer.contains(mouseX_, mouseY_) &&
                            layout.close.contains(mouseX_, mouseY_);
    if (closeHover) {
        drawList.AddRoundedRect(layout.close, S(5.0f), theme_.rowHover);
    }
    icons::Close(drawList, layout.close.inset(S(4.0f)),
                 closeHover ? theme_.text : theme_.textDim);

    // Collect the visible lines with a semantic colour.
    struct Line {
        std::string text;
        Color color;
    };
    std::vector<Line> lines;
    if (scriptOutputTab_ == 0) {
        if (lastScriptBuild_.summary.empty() && lastScriptBuild_.messages.empty()) {
            lines.push_back(
                {"尚无编译记录。将 .cpp 拖到场景物体上，或使用 运行 → 编译。", theme_.textFaint});
        } else {
            if (!lastScriptBuild_.summary.empty()) {
                lines.push_back({lastScriptBuild_.summary,
                                 lastScriptBuild_.success ? Color{0x3F, 0xB9, 0x50, 255}
                                                          : theme_.danger});
            }
            for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
                Color color = theme_.textDim;
                std::string prefix;
                if (message.kind == intro::ScriptMessage::Kind::Error) {
                    color = theme_.danger;
                    prefix = "错误  ";
                } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
                    color = Color{0xE6, 0xA2, 0x3C, 255};
                    prefix = "警告  ";
                } else {
                    prefix = "信息  ";
                }
                lines.push_back({prefix + message.text, color});
            }
        }
    } else {
        if (scriptDebugLog_.empty()) {
            lines.push_back({"暂无调试信息。运行场景后，脚本日志会显示在这里。", theme_.textFaint});
        } else {
            for (const std::string& entry : scriptDebugLog_) {
                Color color = theme_.textDim;
                if (entry.rfind("[错误]", 0) == 0 || entry.rfind("[编译失败]", 0) == 0) {
                    color = theme_.danger;
                } else if (entry.rfind("[警告]", 0) == 0) {
                    color = Color{0xE6, 0xA2, 0x3C, 255};
                } else if (entry.rfind("[运行]", 0) == 0) {
                    color = theme_.accent;
                }
                lines.push_back({entry, color});
            }
        }
    }
    const Rect content = layout.content;
    const float lineH = S(20.0f);
    const int visibleLines = std::max(1, static_cast<int>(content.h / lineH));
    const float maxScroll =
        static_cast<float>(std::max(0, static_cast<int>(lines.size()) - visibleLines));
    scriptOutputScroll_ = std::clamp(scriptOutputScroll_, 0.0f, maxScroll);
    drawList.SetScissor(content);
    const int px = Px(12.0f);
    const int first = static_cast<int>(scriptOutputScroll_);
    for (int row = 0; row < visibleLines && first + row < static_cast<int>(lines.size());
         ++row) {
        const Line& line = lines[static_cast<size_t>(first + row)];
        const Rect rowRect{content.x, content.y + static_cast<float>(row) * lineH, content.w,
                           lineH};
        drawList.AddTextEllipsized(fonts_, rowRect.x,
                                   BaselineInRect(rowRect, kFaceRegular, px), line.text,
                                   kFaceRegular, px, line.color, rowRect.w - S(8.0f));
    }
    drawList.ResetScissor();
    if (maxScroll > 0.0f) {
        const float trackX = content.right() + S(4.0f);
        const float trackTop = content.y;
        const float trackH = content.h;
        drawList.AddRoundedRect({trackX, trackTop, S(3.0f), trackH}, S(1.5f),
                                WithAlpha(theme_.divider, 130));
        const float thumbH = std::max(S(16.0f), trackH * static_cast<float>(visibleLines) /
                                                          static_cast<float>(lines.size()));
        const float thumbY =
            trackTop + (trackH - thumbH) * (scriptOutputScroll_ / maxScroll);
        drawList.AddRoundedRect({trackX, thumbY, S(3.0f), thumbH}, S(1.5f), theme_.textDim);
    }
}
