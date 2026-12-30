// Blender-style scene Append / Link: cloning, remapping, read-only linked
// data, refresh from the source file, persistence and workspace history.
        {
            const std::filesystem::path alDir = outputDir / L"scene-append-link";
            std::error_code alEc;
            std::filesystem::remove_all(alDir, alEc);
            const std::filesystem::path alScenes = alDir / L"Assets" / L"Scenes";
            std::filesystem::create_directories(alScenes, alEc);
            const std::filesystem::path sourcePath = alScenes / L"Source.iscene";
            const std::filesystem::path linkPath = alScenes / L"Linked.iscene";

            SceneDocument source;
            const int sourceRoot = source.RootCollection();
            const int sourceCube = source.AddCubeObject(sourceRoot);
            source.FindObject(sourceCube)->name = "SourceCube";
            source.FindObject(sourceCube)->collider = MakeDefaultSceneCollider();
            source.FindObject(sourceCube)->components.push_back(SceneComponentType::Collider);
            const int sourceChild = source.AddSphereObject(sourceRoot);
            source.FindObject(sourceChild)->name = "SourceChild";
            (void)source.SetObjectParent(sourceChild, sourceCube, SceneParentMode::Object);
            const int sourceGroup = source.AddCollection(sourceRoot);
            {
                std::string renameError;
                (void)source.RenameCollection(sourceGroup, "源集合", renameError);
            }
            const int sourceItem = source.AddEmptyObject(sourceGroup);
            source.FindObject(sourceItem)->name = "SourceItem";
            {
                SceneBone bone;
                bone.name = "Bone";
                bone.childOf.enabled = true;
                bone.childOf.targetObjectId = sourceChild;
                source.FindObject(sourceCube)->bones.push_back(bone);
            }
            SceneActionClip sourceClip;
            sourceClip.name = "Orbit";
            sourceClip.tracks[sourceChild] = {{{0, 0.0f, SceneActionInterpolation::Linear, 0, {}}}};
            source.Actions().push_back(sourceClip);
            SceneEditorCamera camera;
            const bool sourceSaved = source.SaveToFile(sourcePath, &camera);

            SceneDocument appended;
            const int localCube = appended.AddCubeObject(appended.RootCollection());
            appended.FindObject(localCube)->name = "SourceCube";
            std::string appendError;
            const std::vector<int> appendedRoots =
                appended.AppendScene(source, appended.RootCollection(), -1, &appendError);
            const SceneObject* appendedCube =
                appendedRoots.size() >= 2 ? appended.FindObject(appendedRoots.back()) : nullptr;
            const SceneActionClip* appendedAction = appended.FindAction("Orbit");
            const int appendedChild =
                appendedAction != nullptr && !appendedAction->tracks.empty()
                    ? appendedAction->tracks.begin()->first
                    : -1;
            const SceneObject* appendedChildObject = appended.FindObject(appendedChild);
            bool appendedGroupFound = false;
            for (const SceneCollection& collection : appended.Collections()) {
                appendedGroupFound = appendedGroupFound || collection.name == "源集合";
            }
            bool appendedRemapOk =
                sourceSaved && appendedRoots.size() == 2 && appendedCube != nullptr &&
                appendedCube->name == "SourceCube.001" &&
                appendedCube->linkedSceneFile.empty() &&
                appendedCube->collider.has_value() && appendedChildObject != nullptr &&
                appendedChildObject->parentObjectId == appendedCube->id &&
                appendedGroupFound && appended.Actions().size() == 1;
            if (appendedRemapOk) {
                appendedRemapOk =
                    !appendedCube->bones.empty() &&
                    appendedCube->bones.front().childOf.enabled &&
                    appendedCube->bones.front().childOf.targetObjectId == appendedChild;
            }
            check(appendedRemapOk,
                  "Append copies nested collections, components, bone constraints and action tracks with remapped ids and local editable data");

            source.FindObject(sourceChild)->name = "SourceChildChanged";
            bool appendedStayedLocal = false;
            if (appendedChildObject != nullptr) {
                for (const SceneObject& object : appended.Objects()) {
                    appendedStayedLocal =
                        appendedStayedLocal ||
                        (object.id == appendedChild && object.name == "SourceChild" &&
                         object.linkedSceneFile.empty());
                }
            }

            SceneDocument linked;
            std::string linkError;
            const bool linkedOk = linked.LinkScene(source, alScenes, "Source.iscene", &linkError);
            int linkedCubeId = -1;
            int linkedRootId = -1;
            for (const SceneCollection& collection : linked.Collections()) {
                if (!collection.linkedSceneFile.empty() &&
                    collection.parentCollectionId == linked.RootCollection()) {
                    linkedRootId = collection.id;
                }
            }
            for (const SceneObject& object : linked.Objects()) {
                if (object.linkedSceneFile == "Source.iscene" && object.name == "SourceCube") {
                    linkedCubeId = object.id;
                }
            }
            std::string readOnlyError;
            const bool linkedReadOnly =
                linkedCubeId >= 0 &&
                !linked.AddComponent(linkedCubeId, SceneComponentType::Rigidbody,
                                     readOnlyError) &&
                !linked.RenameObject(linkedCubeId, "Renamed", readOnlyError) &&
                !linked.DeleteObject(linkedCubeId);
            const bool linkedSaved = linked.SaveToFile(linkPath, &camera);

            source.FindObject(sourceCube)->name = "RenamedCube";
            const int sourceLight = source.AddLightObject(sourceRoot, SceneLightType::Point);
            source.FindObject(sourceLight)->name = "LinkedLight";
            const bool sourceResaved = source.SaveToFile(sourcePath, &camera);

            SceneDocument reloaded;
            SceneEditorCamera ignoredCamera;
            const bool reloadedOk = reloaded.LoadFromFile(linkPath, &ignoredCamera);
            int reloadedLinkedObjects = 0;
            bool reloadedHasRenamed = false;
            bool reloadedHasLight = false;
            bool reloadedStillLinked = true;
            for (const SceneObject& object : reloaded.Objects()) {
                if (object.linkedSceneFile.empty()) {
                    continue;
                }
                reloadedStillLinked = reloadedStillLinked &&
                                      object.linkedSceneFile == "Source.iscene";
                ++reloadedLinkedObjects;
                reloadedHasRenamed = reloadedHasRenamed || object.name == "RenamedCube";
                reloadedHasLight = reloadedHasLight || object.name == "LinkedLight";
            }
            check(appendedStayedLocal && linkedOk && linkedRootId >= 0 && linkedReadOnly,
                  "Link creates a read-only linked root collection and Append edits never flow back into the source scene");
            check(linkedSaved && sourceResaved && reloadedOk && reloadedStillLinked &&
                      reloadedLinkedObjects == 4 && reloadedHasRenamed && reloadedHasLight,
                  "reopening a scene refreshes linked objects and collections from the changed source file");

            const std::filesystem::path project = alDir / L"Project";
            std::filesystem::create_directories(project / L"Assets" / L"Scenes", alEc);
            {
                std::ofstream metadata(project / L"project.intro",
                                       std::ios::binary | std::ios::trunc);
                metadata << "{\n  \"defaultScene\": \"Assets/Scenes/Target.iscene\"\n}\n";
            }
            SceneDocument target;
            target.AddCubeObject(target.RootCollection());
            const bool targetSaved =
                target.SaveToFile(project / L"Assets" / L"Scenes" / L"Target.iscene", &camera);
            const int workspaceBaseCount = static_cast<int>(target.Objects().size());
            const int sourceObjectCount =
                static_cast<int>(source.Objects().size()); // 4 after the first refresh edit

            EditorWorkspace linkWs(fonts, project);
            linkWs.SetViewport(1280.0f, 800.0f, 1.0f);
            linkWs.SetTheme(MakeTheme(true));
            const int linkPanel =
                linkWs.OpenSceneEditor(project / L"Assets" / L"Scenes" / L"Target.iscene");
            std::string workspaceError;
            const int appendedViaWorkspace =
                linkWs.AppendSceneFromFile(linkPanel, sourcePath, -1, &workspaceError);
            const bool appendHistoryOk =
                appendedViaWorkspace >= 0 &&
                linkWs.SceneObjectCount(linkPanel) ==
                    workspaceBaseCount + sourceObjectCount &&
                linkWs.SceneDirty(linkPanel) &&
                !linkWs.SceneObjectIsLinkedForPreview(linkPanel, appendedViaWorkspace) &&
                linkWs.SceneHistoryLabelAt(linkPanel, linkWs.SceneHistoryIndex(linkPanel))
                        .rfind("追加场景", 0) == 0;
            const bool undidAppend = linkWs.UndoSceneHistory(linkPanel);
            const bool undoCountOk =
                linkWs.SceneObjectCount(linkPanel) == workspaceBaseCount;
            const bool redidAppend = linkWs.RedoSceneHistory(linkPanel);
            const bool redoCountOk =
                linkWs.SceneObjectCount(linkPanel) ==
                workspaceBaseCount + sourceObjectCount;

            const int linkedViaWorkspace =
                linkWs.LinkSceneFromFile(linkPanel, sourcePath, &workspaceError);
            int linkedObjectViaWorkspace = -1;
            for (int row = 0; row < linkWs.OutlinerRowCount(linkPanel); ++row) {
                const int id = linkWs.OutlinerRowId(linkPanel, row);
                if (id != linkedViaWorkspace && !linkWs.OutlinerRowIsCollection(linkPanel, row) &&
                    linkWs.SceneObjectIsLinkedForPreview(linkPanel, id) &&
                    linkWs.OutlinerRowName(linkPanel, row).rfind("RenamedCube", 0) == 0) {
                    linkedObjectViaWorkspace = id;
                    break;
                }
            }
            std::string editableError;
            const bool linkedFieldBlocked =
                linkedObjectViaWorkspace < 0 ||
                !linkWs.SetSceneColliderFieldForPreview(
                    linkPanel, linkedObjectViaWorkspace, ScenePropertyField::ColliderIsTrigger,
                    1.0f, &editableError);
            check(targetSaved && appendHistoryOk && undidAppend && undoCountOk &&
                      redidAppend && redoCountOk,
                  "workspace Append imports through the history-aware command and undo/redo restores the exact object count");
            check(linkedViaWorkspace >= 0 && linkedObjectViaWorkspace >= 0 &&
                      linkedFieldBlocked &&
                      linkWs.SceneHistoryLabelAt(linkPanel, linkWs.SceneHistoryIndex(linkPanel))
                              .rfind("关联场景", 0) == 0,
                  "workspace Link creates read-only linked objects and records the link in scene history");

            // Re-link sees a freshly modified source on demand, and saving /
            // reopening the destination keeps the link alive.
            source.FindObject(sourceCube)->name = "LinkedRefreshCube";
            const int refreshedLight =
                source.AddLightObject(sourceRoot, SceneLightType::Point);
            source.FindObject(refreshedLight)->name = "RefreshLight";
            const bool sourceResavedAgain = source.SaveToFile(sourcePath, &camera);
            const bool refreshed = linkWs.RefreshLinkedScenesForPanel(linkPanel, &workspaceError);
            bool refreshedNameFound = false;
            bool refreshedLightFound = false;
            for (int row = 0; row < linkWs.OutlinerRowCount(linkPanel); ++row) {
                if (linkWs.OutlinerRowIsCollection(linkPanel, row)) {
                    continue;
                }
                const int id = linkWs.OutlinerRowId(linkPanel, row);
                if (!linkWs.SceneObjectIsLinkedForPreview(linkPanel, id)) {
                    continue;
                }
                const std::string name = linkWs.OutlinerRowName(linkPanel, row);
                refreshedNameFound = refreshedNameFound || name == "LinkedRefreshCube";
                refreshedLightFound = refreshedLightFound || name == "RefreshLight";
            }
            const bool savedLinked = linkWs.SaveScene(linkPanel);

            EditorWorkspace reopenWs(fonts, project);
            reopenWs.SetViewport(1280.0f, 800.0f, 1.0f);
            reopenWs.SetTheme(MakeTheme(true));
            const int reopenPanel =
                reopenWs.OpenSceneEditor(project / L"Assets" / L"Scenes" / L"Target.iscene");
            for (int row = 0; row < reopenWs.OutlinerRowCount(reopenPanel); ++row) {
                if (reopenWs.OutlinerRowIsCollection(reopenPanel, row) &&
                    reopenWs.OutlinerRowName(reopenPanel, row).rfind("Source", 0) == 0) {
                    (void)reopenWs.ExpandOutlinerRowForPreview(reopenPanel, row);
                }
            }
            bool reopenedLinkedName = false;
            bool reopenedLinkedLight = false;
            for (int row = 0; row < reopenWs.OutlinerRowCount(reopenPanel); ++row) {
                if (reopenWs.OutlinerRowIsCollection(reopenPanel, row)) {
                    continue;
                }
                const int id = reopenWs.OutlinerRowId(reopenPanel, row);
                if (!reopenWs.SceneObjectIsLinkedForPreview(reopenPanel, id)) {
                    continue;
                }
                const std::string name = reopenWs.OutlinerRowName(reopenPanel, row);
                reopenedLinkedName = reopenedLinkedName || name == "LinkedRefreshCube";
                reopenedLinkedLight = reopenedLinkedLight || name == "RefreshLight";
            }
            check(sourceResavedAgain && refreshed && refreshedNameFound &&
                      refreshedLightFound && savedLinked && reopenedLinkedName &&
                      reopenedLinkedLight,
                  "RefreshLinkedScenes and reopening the saved scene both keep linked data synchronized with the source file");
        }
