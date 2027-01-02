// Scene/material binding, drops, script attachment/compilation, and script sync.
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
        outlinerDragUnselectedRowId_ = -1;
        outlinerDropScriptPanelId_ = -1;
        outlinerDropScriptInstance_ = -1;
        outlinerDropScriptField_ = -1;
        outlinerDropScriptValid_ = false;
    }
    if (boneDragPanelId_ == panel.id) {
        CancelBoneDrag();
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
                outlinerDragUnselectedRowId_ = -1;
                outlinerDropScriptPanelId_ = -1;
                outlinerDropScriptInstance_ = -1;
                outlinerDropScriptField_ = -1;
                outlinerDropScriptValid_ = false;
            }
            if (boneDragPanelId_ == panel->id) {
                CancelBoneDrag();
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
        initial = projectRoot_;
    } else if (!std::filesystem::is_regular_file(initial, ec)) {
        // The built-in example is virtual until saved; start at the project.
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
                                        : projectRoot_;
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
        if (PathIsInsideOrEqualIgnoringCase(absolute, root)) {
            const std::filesystem::path relative = absolute.lexically_relative(root);
            if (!relative.empty() && *relative.begin() != L"..") {
                stored = relative.generic_u8string();
            }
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

bool EditorWorkspace::SceneObjectIsLinkedForPreview(int panelId, int objectId) const {
    const Panel* panel = FindPanel(panelId);
    return panel != nullptr && panel->type == PanelType::SceneEditor &&
           panel->scene.doc.SceneObjectIsLinked(objectId);
}

int EditorWorkspace::AppendSceneFromFile(int panelId, const std::filesystem::path& sourcePath,
                                         int targetCollectionId, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error != nullptr) {
            *error = message;
        }
        return -1;
    };
    if (error != nullptr) {
        error->clear();
    }
    Panel* panel = FindPanel(panelId);
    if (panel == nullptr || panel->type != PanelType::SceneEditor ||
        panel->scenePath.empty() || !panel->scene.loaded) {
        return fail("场景编辑器不可用");
    }
    std::error_code ec;
    const std::filesystem::path absoluteSource =
        std::filesystem::absolute(sourcePath, ec).lexically_normal();
    if (ec || !IsSceneFilePath(absoluteSource) ||
        !std::filesystem::is_regular_file(absoluteSource, ec)) {
        return fail("请选择存在的 .iscene 场景文件");
    }
    const std::filesystem::path absoluteScene =
        std::filesystem::absolute(panel->scenePath, ec).lexically_normal();
    if (ec || absoluteScene == absoluteSource) {
        return fail("不能把场景追加到自身");
    }
    if (!panel->scene.doc.IsCollection(targetCollectionId) ||
        panel->scene.doc.SceneCollectionIsLinked(targetCollectionId)) {
        targetCollectionId = panel->scene.doc.RootCollection();
    }
    SceneDocument source;
    SceneEditorCamera ignoredCamera;
    if (!source.LoadFromFile(absoluteSource, &ignoredCamera)) {
        return fail("无法读取源场景");
    }
    std::string message;
    const std::vector<int> newRoots =
        panel->scene.doc.AppendScene(source, targetCollectionId, -1, &message);
    if (newRoots.empty()) {
        return fail(message.empty() ? "追加场景失败" : message);
    }
    SceneUiState& state = panel->scene;
    state.expanded.insert(state.doc.RootCollection());
    for (int id : newRoots) {
        state.expanded.insert(id);
        if (state.doc.IsObject(id)) {
            state.selected.insert(id);
        }
    }
    state.activeObject = -1;
    for (auto it = state.selected.begin(); it != state.selected.end();) {
        if (!state.doc.IsObject(*it)) {
            it = state.selected.erase(it);
        } else {
            ++it;
        }
    }
    state.activeCollection = targetCollectionId;
    state.rowsDirty = true;
    RebuildOutlinerRows(*panel);
    ClampOutlinerScroll(*panel);
    MarkSceneDirty(*panel);
    LayoutSceneProperties(*panel);
    ClampScenePropertiesScroll(*panel);
    CommitSceneHistory(*panel, std::string(Tr("追加场景：")) + absoluteSource.stem().string());
    LogInfo("Appended scene '%s' into '%s'", platform::PathToUtf8(absoluteSource).c_str(),
            platform::PathToUtf8(panel->scenePath).c_str());
    return newRoots.front();
}

int EditorWorkspace::LinkSceneFromFile(int panelId, const std::filesystem::path& sourcePath,
                                       std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error != nullptr) {
            *error = message;
        }
        return -1;
    };
    if (error != nullptr) {
        error->clear();
    }
    Panel* panel = FindPanel(panelId);
    if (panel == nullptr || panel->type != PanelType::SceneEditor ||
        panel->scenePath.empty() || !panel->scene.loaded) {
        return fail("场景编辑器不可用");
    }
    std::error_code ec;
    const std::filesystem::path absoluteScene =
        std::filesystem::absolute(panel->scenePath, ec).lexically_normal();
    const std::filesystem::path sceneDirectory = absoluteScene.parent_path();
    const std::filesystem::path absoluteSource =
        std::filesystem::absolute(sourcePath, ec).lexically_normal();
    if (ec || !IsSceneFilePath(absoluteSource) ||
        !std::filesystem::is_regular_file(absoluteSource, ec)) {
        return fail("请选择存在的 .iscene 场景文件");
    }
    if (absoluteScene == absoluteSource) {
        return fail("不能关联场景自身");
    }
    const std::filesystem::path relative = absoluteSource.lexically_relative(sceneDirectory);
    const std::filesystem::path referencePath =
        relative.empty() ? absoluteSource : relative;
    const std::string reference = platform::PathToUtf8(referencePath);
    SceneDocument source;
    SceneEditorCamera ignoredCamera;
    if (!source.LoadFromFile(absoluteSource, &ignoredCamera)) {
        return fail("无法读取源场景");
    }
    std::string message;
    if (!panel->scene.doc.LinkScene(source, sceneDirectory, reference, &message)) {
        return fail(message.empty() ? "关联场景失败" : message);
    }
    SceneUiState& state = panel->scene;
    int linkedRoot = -1;
    for (const SceneCollection& collection : state.doc.Collections()) {
        if (collection.parentCollectionId == state.doc.RootCollection() &&
            collection.linkedSceneFile == reference) {
            linkedRoot = collection.id;
            break;
        }
    }
    if (linkedRoot < 0) {
        return fail("关联场景未生成集合");
    }
    state.expanded.insert(state.doc.RootCollection());
    state.expanded.insert(linkedRoot);
    state.rowsDirty = true;
    RebuildOutlinerRows(*panel);
    ClampOutlinerScroll(*panel);
    MarkSceneDirty(*panel);
    CommitSceneHistory(*panel, std::string(Tr("关联场景：")) + absoluteSource.stem().string());
    LogInfo("Linked scene '%s' into '%s'", platform::PathToUtf8(absoluteSource).c_str(),
            platform::PathToUtf8(panel->scenePath).c_str());
    return linkedRoot;
}

bool EditorWorkspace::RefreshLinkedScenesForPanel(int panelId, std::string* error) {
    Panel* panel = FindPanel(panelId);
    if (panel == nullptr || panel->type != PanelType::SceneEditor ||
        panel->scenePath.empty() || !panel->scene.loaded) {
        if (error != nullptr) {
            *error = "场景编辑器不可用";
        }
        return false;
    }
    if (panel->scene.doc.LinkedSceneFiles().empty()) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    const std::filesystem::path absoluteScene =
        std::filesystem::absolute(panel->scenePath).lexically_normal();
    const std::string before = panel->scene.doc.ToJson();
    std::string message;
    const bool ok =
        panel->scene.doc.RefreshLinkedScenes(absoluteScene.parent_path(), &message);
    if (panel->scene.doc.ToJson() != before) {
        panel->scene.rowsDirty = true;
        RebuildOutlinerRows(*panel);
        NormalizeOutlinerSelection(*panel);
        MarkSceneDirty(*panel);
        LayoutSceneProperties(*panel);
        ClampScenePropertiesScroll(*panel);
        CommitSceneHistory(*panel, "刷新关联场景");
    }
    if (error != nullptr) {
        *error = message;
    }
    return ok;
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
    const int hitObject = SceneScriptDropTargetObject(panel, x, y);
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

int EditorWorkspace::SceneScriptDropTargetObject(Panel& panel, float x, float y) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return -1;
    }
    const int hitObject = PickSceneObject(panel, x, y);
    if (hitObject >= 0) {
        return hitObject;
    }
    if (panel.scene.rowsDirty) {
        RebuildOutlinerRows(panel);
    }
    const int row = OutlinerRowAt(panel, x, y);
    if (row < 0 || row >= static_cast<int>(panel.scene.rows.size())) {
        return -1;
    }
    const OutlinerRow& info = panel.scene.rows[static_cast<size_t>(row)];
    return info.collection ? -1 : info.id;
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
            scriptDebugLog_.push_back(std::string(Tr("[错误] ")) + error);
            LogWarn("Script parse error: %s", error.c_str());
        }
        InvalidateScriptInfoCache();
        return false;
    }

    bool hasNewClass = false;
    for (const intro::ScriptClassInfo& cls : parsed.classes) {
        bool duplicate = false;
        for (const SceneScriptInstance& existing : object->scripts) {
            if (existing.path == relative && existing.className == cls.name) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            hasNewClass = true;
            break;
        }
    }
    if (!hasNewClass) {
        LogInfo("Script '%s' is already attached to object %d", relative.c_str(), objectId);
        return false;
    }

    // Compile the candidate script before attaching it. The component is
    // staged in the job and only added to the scene after the build succeeds,
    // so a compile error never leaves a broken component behind.
    ScriptCompileJob job;
    AppendSceneScriptPaths(state.doc, job.scriptPaths);
    if (std::find(job.scriptPaths.begin(), job.scriptPaths.end(), relative) ==
        job.scriptPaths.end()) {
        job.scriptPaths.push_back(relative);
    }
    job.attachments.push_back({panel.id, objectId, relative});
    LogInfo("Compiling script '%s' before attaching it to '%s'", relative.c_str(),
            object->name.c_str());
    EnqueueScriptCompile(std::move(job));
    activePanelId_ = panel.id;
    return true;
}

void EditorWorkspace::AppendSceneScriptPaths(const SceneDocument& doc,
                                             std::vector<std::string>& out) const {
    for (const SceneObject& object : doc.Objects()) {
        for (const SceneScriptInstance& script : object.scripts) {
            if (!script.path.empty() && script.path.rfind("@plugin/", 0) != 0 &&
                std::find(out.begin(), out.end(), script.path) == out.end()) {
                out.push_back(script.path);
            }
        }
    }
}

bool EditorWorkspace::SetSceneColliderEditModeForPreview(int panelId, bool enabled) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor) {
        return false;
    }
    panel->scene.colliderEditMode = enabled;
    return true;
}

void EditorWorkspace::EnqueueScriptCompile(ScriptCompileJob job) {
    // A queued attach has not reached the scene document yet, so its script
    // path is not part of the fresh snapshot above. Include every earlier
    // staged attachment too; otherwise a build that starts after another
    // attach succeeds could silently omit that newly attached script.
    const auto addPendingAttachmentPaths = [&](const ScriptCompileJob& other) {
        for (const PendingScriptAttachment& attachment : other.attachments) {
            if (!attachment.relativePath.empty() &&
                std::find(job.scriptPaths.begin(), job.scriptPaths.end(),
                          attachment.relativePath) == job.scriptPaths.end()) {
                job.scriptPaths.push_back(attachment.relativePath);
            }
        }
    };
    if (scriptCompileRunning_) {
        addPendingAttachmentPaths(runningScriptCompileJob_);
    }
    for (const ScriptCompileJob& queued : scriptCompileQueue_) {
        addPendingAttachmentPaths(queued);
    }
    // Show the output drawer immediately so "正在编译…" is visible while the
    // background worker runs.
    ShowScriptOutput(0);
    scriptCompileQueue_.push_back(std::move(job));
    StartNextScriptCompile();
}

void EditorWorkspace::StartNextScriptCompile() {
    if (scriptCompileRunning_ || scriptCompileQueue_.empty()) {
        return;
    }
    if (scriptCompileThread_.joinable()) {
        scriptCompileThread_.join();
    }
    runningScriptCompileJob_ = std::move(scriptCompileQueue_.front());
    scriptCompileQueue_.pop_front();
    auto worker = std::make_shared<ScriptCompileWorker>();
    const std::filesystem::path root = projectRoot_;
    const std::vector<std::string> paths = runningScriptCompileJob_.scriptPaths;
    scriptCompileWorker_ = worker;
    scriptCompileRunning_ = true;
    // The worker only receives the project root and a snapshot of the script
    // paths; it never touches the scene documents or any editor state.
    scriptCompileThread_ = std::thread([worker, root, paths]() {
        intro::ScriptBuildResult built = intro::CompileProjectScriptPaths(root, paths);
        {
            std::lock_guard<std::mutex> lock(worker->mutex);
            worker->result = std::move(built);
        }
        worker->finished.store(true);
    });
    LogInfo("Script compile started in the background");
}

void EditorWorkspace::PollScriptCompile() {
    if (!scriptCompileRunning_ || !scriptCompileWorker_ ||
        !scriptCompileWorker_->finished.load()) {
        return;
    }
    if (scriptCompileThread_.joinable()) {
        scriptCompileThread_.join();
    }
    intro::ScriptBuildResult built;
    {
        std::lock_guard<std::mutex> lock(scriptCompileWorker_->mutex);
        built = std::move(scriptCompileWorker_->result);
    }
    scriptCompileWorker_.reset();
    scriptCompileRunning_ = false;
    ScriptCompileJob finishedJob = std::move(runningScriptCompileJob_);
    runningScriptCompileJob_ = ScriptCompileJob{};
    ApplyScriptCompileResult(finishedJob, std::move(built));
    StartNextScriptCompile();
}

void EditorWorkspace::WaitForScriptCompileForPreview(int timeoutMs) {
    const auto start = std::chrono::steady_clock::now();
    PollScriptCompile();
    while (scriptCompileRunning_ || !scriptCompileQueue_.empty()) {
        if (std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start)
                .count() >= timeoutMs) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        PollScriptCompile();
    }
}

void EditorWorkspace::ApplyPendingScriptAttachments(
    const intro::ScriptBuildResult& build,
    const std::vector<PendingScriptAttachment>& attachments) {
    if (!build.success) {
        return;
    }
    std::vector<int> changedPanels;
    for (const PendingScriptAttachment& pending : attachments) {
        Panel* panel = FindPanel(pending.panelId);
        if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            continue;
        }
        SceneObject* object = panel->scene.doc.FindObject(pending.objectId);
        if (!object) {
            continue;
        }
        int attached = 0;
        for (const intro::ScriptClassInfo& cls : build.classes) {
            if (cls.sourcePath != pending.relativePath) {
                continue;
            }
            bool duplicate = false;
            for (const SceneScriptInstance& existing : object->scripts) {
                if (existing.path == pending.relativePath && existing.className == cls.name) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                continue;
            }
            SceneScriptInstance instance;
            instance.path = pending.relativePath;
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
        if (attached == 0) {
            continue;
        }
        InvalidateScriptInfoCache();
        MarkSceneDirty(*panel);
        CommitSceneHistory(*panel, "挂载脚本组件");
        if (std::find(changedPanels.begin(), changedPanels.end(), panel->id) ==
            changedPanels.end()) {
            changedPanels.push_back(panel->id);
        }
        LogInfo("Attached %d script component(s) from '%s' to '%s'", attached,
                pending.relativePath.c_str(), object->name.c_str());
    }
    if (!changedPanels.empty()) {
        activePanelId_ = changedPanels.back();
    }
}

void EditorWorkspace::ApplyScriptCompileResult(const ScriptCompileJob& job,
                                               intro::ScriptBuildResult&& built) {
    lastScriptBuild_ = std::move(built);
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back("[" + lastScriptBuild_.summary + "]");
    for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
        std::string line;
        if (message.kind == intro::ScriptMessage::Kind::Error) {
            line = std::string(Tr("[错误] ")) + message.text;
        } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
            line = std::string(Tr("[警告] ")) + message.text;
        } else {
            line = std::string(Tr("[信息] ")) + message.text;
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
    if (job.validateDefaultScene) {
        const auto addRunBlockingError = [&](const std::string& text) {
            if (lastScriptBuild_.summary.empty() ||
                lastScriptBuild_.summary.rfind("编译成功", 0) == 0) {
                lastScriptBuild_.summary = "编译失败：默认场景未就绪";
            }
            lastScriptBuild_.success = false;
            lastScriptBuild_.messages.push_back({intro::ScriptMessage::Kind::Error, text});
            scriptDebugLog_.push_back(std::string(Tr("[错误] ")) + text);
            LogWarn("Script compile blocked: %s", text.c_str());
        };
        const std::filesystem::path defaultScene = DefaultScenePath();
        if (defaultScene.empty()) {
            addRunBlockingError(
                "项目没有默认场景，无法运行；请先在项目中添加场景并设置默认场景");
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
                    addRunBlockingError(std::string(Tr("默认场景加载失败：")) +
                                        platform::PathToUtf8(defaultScene));
                }
            }
            if (defaultDoc && defaultDoc->DefaultCameraId() < 0) {
                addRunBlockingError(
                    std::string(Tr("默认场景 ")) +
                    platform::PathToUtf8(defaultScene.filename()) +
                    Tr(" 没有默认相机，无法运行；请在场景属性中设置默认相机后重新编译"));
            }
        }
    }

    if (!scriptDebugLog_.empty()) {
        scriptDebugLog_.front() = "[" + lastScriptBuild_.summary + "]";
    }
    LogInfo("Script build finished: %s", lastScriptBuild_.summary.c_str());

    if (lastScriptBuild_.success) {
        if (!job.attachments.empty()) {
            ApplyPendingScriptAttachments(lastScriptBuild_, job.attachments);
        }
        if (job.runOnSuccess) {
            LaunchPlayerProcess(job.renderOnSuccess);
        }
    }
}

void EditorWorkspace::CompileProjectScriptsForPanel(
    Panel& panel, const std::vector<std::string>& extraScriptPaths) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded) {
        return;
    }
    ScriptCompileJob job;
    AppendSceneScriptPaths(panel.scene.doc, job.scriptPaths);
    for (const std::string& path : extraScriptPaths) {
        if (!path.empty() && std::find(job.scriptPaths.begin(), job.scriptPaths.end(), path) ==
                                 job.scriptPaths.end()) {
            job.scriptPaths.push_back(path);
        }
    }
    EnqueueScriptCompile(std::move(job));
}

void EditorWorkspace::CompileProjectScriptsForDocument(const SceneDocument& doc) {
    ScriptCompileJob job;
    AppendSceneScriptPaths(doc, job.scriptPaths);
    EnqueueScriptCompile(std::move(job));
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
            line = std::string(Tr("[错误] ")) + message.text;
            LogWarn("Script compile error: %s", message.text.c_str());
        } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
            line = std::string(Tr("[警告] ")) + message.text;
            LogInfo("Script compile: %s", message.text.c_str());
        } else {
            line = std::string(Tr("[信息] ")) + message.text;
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
    // Never block the UI thread behind a background compile. The pending
    // paths stay queued; Update retries once the worker has finished.
    if (scriptCompileRunning_) {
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
                if (script.path.empty() || script.path.rfind("@plugin/", 0) == 0) {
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
    (void)QueueDefaultSceneCompile(false);
}

bool EditorWorkspace::QueueDefaultSceneCompile(bool runOnSuccess, bool renderOnSuccess) {
    const std::filesystem::path defaultScene = DefaultScenePath();
    std::vector<SceneDocument> loadedScenes;
    const std::vector<std::filesystem::path> includedScenes = ProjectIncludedScenes();
    loadedScenes.reserve(includedScenes.size());
    std::vector<const SceneDocument*> docs;
    bool defaultLoaded = false;
    for (const std::filesystem::path& scenePath : includedScenes) {
        const SceneDocument* source = nullptr;
        for (const auto& panel : panels_) {
            if (panel->type == PanelType::SceneEditor && panel->scene.loaded &&
                SamePathIgnoringCase(panel->scenePath, scenePath)) {
                source = &panel->scene.doc;
                break;
            }
        }
        if (!source) {
            loadedScenes.emplace_back();
            if (loadedScenes.back().LoadFromFile(scenePath)) {
                source = &loadedScenes.back();
            } else {
                loadedScenes.pop_back();
            }
        }
        if (source) {
            docs.push_back(source);
            if (SamePathIgnoringCase(scenePath, defaultScene)) {
                defaultLoaded = true;
            }
        }
    }
    if (defaultLoaded) {
        ScriptCompileJob job;
        for (const SceneDocument* doc : docs) {
            AppendSceneScriptPaths(*doc, job.scriptPaths);
        }
        job.validateDefaultScene = true;
        job.runOnSuccess = runOnSuccess;
        job.renderOnSuccess = renderOnSuccess;
        EnqueueScriptCompile(std::move(job));
        return true;
    }
    lastScriptBuild_ = intro::ScriptBuildResult{};
    lastScriptBuild_.success = false;
    lastScriptBuild_.summary = "编译失败";
    lastScriptBuild_.messages.push_back(
        {intro::ScriptMessage::Kind::Error,
         defaultScene.empty() ? "项目没有默认场景，无法确定要编译和运行的场景"
                              : std::string(Tr("默认场景加载失败：")) +
                                    platform::PathToUtf8(defaultScene)});
    scriptDebugLog_.clear();
    scriptDebugLog_.push_back(std::string(Tr("[编译失败] ")) + lastScriptBuild_.messages.back().text);
    ShowScriptOutput(0);
    return false;
}
