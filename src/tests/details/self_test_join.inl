// Object Mode multi-select Join / Merge (Blender-style Ctrl+J) and its
// context-menu visibility rules.
    if (fontOk) {
        const std::filesystem::path joinProject = workRoot / L"join-project";
        std::error_code joinEc;
        std::filesystem::create_directories(joinProject, joinEc);
        const std::filesystem::path joinScenePath = joinProject / L"join.iscene";
        {
            SceneDocument joinDoc;
            const int first = joinDoc.AddCubeObject(joinDoc.RootCollection());
            const int second = joinDoc.AddCubeObject(joinDoc.RootCollection());
            std::string joinError;
            (void)joinDoc.RenameObject(first, "方块甲", joinError);
            (void)joinDoc.RenameObject(second, "方块乙", joinError);
            if (SceneObject* object = joinDoc.FindObject(first)) {
                object->transform.position = {0.0f, 0.0f, 0.0f};
            }
            if (SceneObject* object = joinDoc.FindObject(second)) {
                object->transform.position = {2.0f, 0.0f, 0.0f};
                object->transform.scale = {2.0f, 2.0f, 2.0f};
                if (!object->meshRenderers.empty()) {
                    object->meshRenderers[0].materialFile = "metal.mat";
                }
            }
            check(joinDoc.SaveToFile(joinScenePath), "join test scene saves");
        }
        EditorWorkspace joinWs(fonts, joinProject);
        joinWs.SetViewport(1280.0f, 800.0f, 1.0f);
        joinWs.SetTheme(MakeTheme(true));
        const int joinPanel = joinWs.OpenSceneEditor(joinScenePath);
        const Rect joinPanelRect = joinWs.PanelRect(joinPanel);
        const float joinViewX = joinPanelRect.x + joinPanelRect.w * 0.3f;
        const float joinViewY = joinPanelRect.y + 280.0f;
        double joinTime = 7600.0;
        auto joinAdvance = [&]() {
            joinTime += 0.05;
            return joinTime;
        };
        auto joinClick = [&](float x, float y, bool ctrl) {
            UiInput down;
            down.time = joinAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.ctrl = ctrl;
            (void)joinWs.Update(down);
            UiInput up = down;
            up.time = joinAdvance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)joinWs.Update(up);
        };
        auto joinRightClick = [&](float x, float y) {
            UiInput down;
            down.time = joinAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.mousePressedRight = true;
            (void)joinWs.Update(down);
            UiInput up = down;
            up.time = joinAdvance();
            up.mousePressedRight = false;
            up.mouseReleasedRight = true;
            (void)joinWs.Update(up);
        };
        auto joinKeys = [&](std::vector<int> keys, bool ctrl) {
            UiInput in;
            in.time = joinAdvance();
            in.mouseX = joinViewX;
            in.mouseY = joinViewY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)joinWs.Update(in);
        };
        auto joinRow = [&](const std::string& name) {
            for (int i = 0; i < joinWs.OutlinerRowCount(joinPanel); ++i) {
                if (joinWs.OutlinerRowName(joinPanel, i) == name) {
                    return i;
                }
            }
            return -1;
        };
        auto joinClickRow = [&](const std::string& name, bool ctrl) {
            const int row = joinRow(name);
            if (row < 0) {
                return false;
            }
            const Rect rect = joinWs.OutlinerRowRect(joinPanel, row);
            joinClick(rect.x + rect.w * 0.45f, rect.center().y, ctrl);
            return true;
        };
        auto joinMenuHasLabel = [&](const std::string& label) {
            for (int i = 0; i < 16; ++i) {
                const std::string text = joinWs.ActionMenuLabelAt(i);
                if (text.empty()) {
                    break;
                }
                if (text == label) {
                    return true;
                }
            }
            return false;
        };

        const bool joinSingleSelected = joinClickRow("方块乙", false);
        joinRightClick(joinViewX, joinViewY);
        const bool joinHiddenForSingle =
            joinWs.ActionMenuOpen() && !joinMenuHasLabel("合并") &&
            joinWs.ActionMenuLabelAt(3) != "合并";
        joinWs.DismissActionMenu();

        const bool joinBothSelected = joinClickRow("方块甲", true);
        const bool joinEligible = joinWs.SceneSelectionCanJoin(joinPanel);
        joinRightClick(joinViewX, joinViewY);
        const bool joinMenuShown =
            joinWs.ActionMenuOpen() && joinWs.ActionMenuLabelAt(0) == "添加" &&
            joinWs.ActionMenuLabelAt(1) == "追加" &&
            joinWs.ActionMenuLabelAt(2) == "关联" &&
            joinWs.ActionMenuLabelAt(3) == "合并" &&
            joinWs.ActionMenuShortcutAt(3) == "Ctrl+J";
        if (joinMenuShown) {
            const Rect mergeItem = joinWs.ActionMenuItemRect(3);
            joinClick(mergeItem.center().x, mergeItem.center().y, false);
        }
        const int joinMergedId = joinWs.ActiveObjectId(joinPanel);
        const SceneMesh joinMergedMesh = joinWs.SceneObjectMesh(joinPanel, joinMergedId);
        const SceneMeshRenderer joinSecondRenderer =
            joinWs.SceneObjectMeshRendererAt(joinPanel, joinMergedId, 1);
        Vec3 joinMin{1.0e9f, 1.0e9f, 1.0e9f};
        Vec3 joinMax{-1.0e9f, -1.0e9f, -1.0e9f};
        for (const Vec3& vertex : joinMergedMesh.vertices) {
            joinMin.x = std::min(joinMin.x, vertex.x);
            joinMin.y = std::min(joinMin.y, vertex.y);
            joinMin.z = std::min(joinMin.z, vertex.z);
            joinMax.x = std::max(joinMax.x, vertex.x);
            joinMax.y = std::max(joinMax.y, vertex.y);
            joinMax.z = std::max(joinMax.z, vertex.z);
        }
        check(joinSingleSelected && joinHiddenForSingle,
              "合并 is hidden for a single selection");
        check(joinSingleSelected && joinBothSelected && joinEligible && joinMenuShown,
              "合并 is hidden for one mesh and shown for multi-selected meshes with Ctrl+J");
        check(joinWs.SceneObjectCount(joinPanel) == 1,
              "合并 merges selected objects into one");
        check(joinMergedMesh.vertices.size() == 16 && joinMergedMesh.polygons.size() == 12,
              "合并 appends source mesh vertices and polygons");
        check(std::fabs(joinMin.x + 0.5f) < 0.0001f &&
                  std::fabs(joinMax.x - 3.0f) < 0.0001f,
              "合并 bakes source world transforms into active local space");
        check(joinWs.SceneObjectMeshRendererCount(joinPanel, joinMergedId) == 2 &&
                  joinSecondRenderer.materialFile == "metal.mat" &&
                  joinSecondRenderer.faces ==
                      std::vector<uint32_t>{6, 7, 8, 9, 10, 11},
              "合并 copies renderer material bindings and remaps face ownership");
        check(joinWs.ActiveObjectId(joinPanel) == joinMergedId &&
                  joinWs.SceneObjectName(joinPanel, joinMergedId) == "方块甲" &&
                  joinWs.OutlinerSelectedCount(joinPanel) == 1 &&
                  joinWs.SceneHistoryLabelAt(joinPanel,
                                             joinWs.SceneHistoryIndex(joinPanel)) == "合并" &&
                  joinWs.SceneDirty(joinPanel),
              "合并 selects the active target, records history and marks dirty");

        const bool joinUndone = joinWs.UndoSceneHistory(joinPanel) &&
                                joinWs.SceneObjectCount(joinPanel) == 2;
        check(joinUndone, "Ctrl+Z undoes 合并 and restores both source objects");

        const bool joinReselectA = joinClickRow("方块乙", false);
        const bool joinReselectB = joinClickRow("方块甲", true);
        UiInput joinHover;
        joinHover.time = joinAdvance();
        joinHover.mouseX = joinViewX;
        joinHover.mouseY = joinViewY;
        (void)joinWs.Update(joinHover);
        joinKeys({GLFW_KEY_J}, true);
        check(joinReselectA && joinReselectB && joinWs.SceneObjectCount(joinPanel) == 1 &&
                  joinWs.ActiveObjectId(joinPanel) >= 0 &&
                  joinWs.SceneObjectName(joinPanel, joinWs.ActiveObjectId(joinPanel)) ==
                      "方块甲" &&
                  joinWs.SceneHistoryLabelAt(joinPanel,
                                             joinWs.SceneHistoryIndex(joinPanel)) == "合并",
              "Ctrl+J in Object Mode performs the same 合并 operation");
    }
