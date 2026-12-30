// Edit Mode Separate (P): Selected / By Material / By Loose Parts.
    if (fontOk) {
        ShortcutManager sepShortcuts;
        check(sepShortcuts.Display(ShortcutAction::MeshEditSeparate) == "P" &&
                  sepShortcuts.Display(ShortcutAction::MeshEditKnifeProject) == "Shift+P" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditSeparate)) ==
                      "分离",
              "分离 defaults to P and 投影切割 moved to Shift+P");

        // ---- Selected: separate one cube face into a new object ------------
        const std::filesystem::path sepScene = workRoot / L"separate-selected.iscene";
        SceneDocument sepDoc;
        const int sepCube = sepDoc.AddCubeObject(sepDoc.RootCollection());
        const bool sepSaved = sepDoc.SaveToFile(sepScene);
        EditorWorkspace sepWs(fonts, workRoot);
        sepWs.SetViewport(1280.0f, 800.0f, 1.0f);
        sepWs.SetTheme(MakeTheme(true));
        sepWs.SetShortcuts(&sepShortcuts);
        const int sp = sepWs.OpenSceneEditor(sepScene);
        UiInput sepIdle;
        sepIdle.time = 4200.0;
        sepIdle.mouseX = 640.0f;
        sepIdle.mouseY = 400.0f;
        (void)sepWs.Update(sepIdle);
        double sepTime = 4200.0;
        const auto sepMove = [&](float x, float y) {
            UiInput hover;
            hover.time = sepTime += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            sepIdle.mouseX = x;
            sepIdle.mouseY = y;
            (void)sepWs.Update(hover);
        };
        const auto sepClick = [&](float x, float y, bool ctrl = false) {
            sepMove(x, y);
            UiInput down;
            down.time = sepTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.ctrl = ctrl;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)sepWs.Update(down);
            UiInput up = down;
            up.time = sepTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)sepWs.Update(up);
        };
        const auto sepKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in;
            in.time = sepTime += 0.05;
            in.mouseX = sepIdle.mouseX;
            in.mouseY = sepIdle.mouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)sepWs.Update(in);
        };
        const auto sepRow = [&](int panelId, const std::string& name) {
            for (int i = 0; i < sepWs.OutlinerRowCount(panelId); ++i) {
                if (!sepWs.OutlinerRowIsCollection(panelId, i) &&
                    sepWs.OutlinerRowName(panelId, i) == name) {
                    return i;
                }
            }
            return -1;
        };
        const int sepCubeRow = sepRow(sp, "正方体");
        if (sepCubeRow >= 0) {
            const Rect row = sepWs.OutlinerRowRect(sp, sepCubeRow);
            sepClick(row.center().x, row.center().y);
        }
        const Rect sepPanel = sepWs.PanelRect(sp);
        sepWs.SetSceneViewForPreview(sp, 0.0f, 1.57079633f, 5.0f, Vec3{}, false);
        sepMove(sepPanel.x + sepPanel.w * 0.27f, sepPanel.y + 300.0f);
        sepKeys({GLFW_KEY_TAB});
        sepKeys({GLFW_KEY_3});
        Vec2 sepTopFace{};
        const bool sepFacePos =
            sepWs.SceneMeshElementScreenPosition(sp, SceneMeshSelectMode::Face, 1, sepTopFace);
        sepClick(sepTopFace.x, sepTopFace.y);
        const bool sepOneFace = sepFacePos && sepWs.SceneEditModeActive(sp) &&
                                sepWs.SceneMeshEditSelectedCount(sp) == 1;
        // P opens the three-item Separate menu.
        sepKeys({GLFW_KEY_P});
        const bool sepMenu =
            sepWs.SceneMeshSeparateMenuOpen() &&
            sepWs.SceneMeshSeparateMenuItemCount() == 3 &&
            sepWs.SceneMeshSeparateMenuItemLabel(sp, 0) == "选中项" &&
            sepWs.SceneMeshSeparateMenuItemLabel(sp, 1) == "按材质" &&
            sepWs.SceneMeshSeparateMenuItemLabel(sp, 2) == "按松散块";
        {
            DrawList sepDraw;
            sepWs.Draw(sepDraw);
            check(sepMenu && !sepDraw.Vertices().empty(),
                  "P opens the 选中项 / 按材质 / 按松散块 menu above the viewport");
        }
        const Rect sepItem0 = sepWs.SceneMeshSeparateMenuItemRect(sp, 0);
        sepClick(sepItem0.center().x, sepItem0.center().y);
        const int sepNewId = [&]() {
            for (int i = 0; i < sepWs.OutlinerRowCount(sp); ++i) {
                if (!sepWs.OutlinerRowIsCollection(sp, i)) {
                    const int id = sepWs.OutlinerRowId(sp, i);
                    if (id != sepCube) {
                        return id;
                    }
                }
            }
            return -1;
        }();
        const SceneMesh sepSourceMesh = sepWs.SceneObjectMesh(sp, sepCube);
        const SceneMesh sepNewMesh =
            sepNewId >= 0 ? sepWs.SceneObjectMesh(sp, sepNewId) : SceneMesh{};
        check(sepSaved && sepOneFace && sepWs.SceneObjectCount(sp) == 2 &&
                  sepNewId >= 0 && !sepWs.SceneMeshSeparateMenuOpen() &&
                  sepSourceMesh.polygons.size() == 5 && sepSourceMesh.vertices.size() == 8 &&
                  sepNewMesh.polygons.size() == 1 && sepNewMesh.vertices.size() == 4 &&
                  SceneMeshValidPolygonCount(sepNewMesh) == 1 &&
                  SceneMeshHasValidUVs(sepSourceMesh) && SceneMeshHasValidUVs(sepNewMesh) &&
                  sepWs.SceneHistoryLabelAt(sp, sepWs.SceneHistoryIndex(sp)) == "分离",
              "选中项 moves the selected face into a new object and records 分离");
        sepKeys({GLFW_KEY_Z}, true);
        check(sepWs.SceneObjectCount(sp) == 1 &&
                  sepWs.SceneObjectMesh(sp, sepCube).polygons.size() == 6,
              "undo restores the cube after 分离");

        // ---- By Material: two renderers on one cube ------------------------
        const std::filesystem::path sepMatScene = workRoot / L"separate-material.iscene";
        SceneDocument sepMatDoc;
        const int sepMatCube = sepMatDoc.AddCubeObject(sepMatDoc.RootCollection());
        if (SceneObject* object = sepMatDoc.FindObject(sepMatCube); object && object->mesh) {
            object->meshRenderers.clear();
            SceneMeshRenderer first = MakeDefaultSceneMeshRenderer();
            first.id = "默认";
            first.materialFile = "red.mat";
            first.faces = {0, 1, 2};
            SceneMeshRenderer second = MakeDefaultSceneMeshRenderer();
            second.id = "材质 2";
            second.materialFile = "blue.mat";
            second.faces = {3, 4, 5};
            object->meshRenderers = {first, second};
            object->components.push_back(SceneComponentType::MeshRenderer);
        }
        const bool sepMatSaved = sepMatDoc.SaveToFile(sepMatScene);
        EditorWorkspace sepMatWs(fonts, workRoot);
        sepMatWs.SetViewport(1280.0f, 800.0f, 1.0f);
        sepMatWs.SetTheme(MakeTheme(true));
        sepMatWs.SetShortcuts(&sepShortcuts);
        const int mp = sepMatWs.OpenSceneEditor(sepMatScene);
        UiInput sepMatIdle;
        sepMatIdle.time = 4500.0;
        sepMatIdle.mouseX = 640.0f;
        sepMatIdle.mouseY = 400.0f;
        (void)sepMatWs.Update(sepMatIdle);
        double sepMatTime = 4500.0;
        const auto sepMatClick = [&](float x, float y) {
            UiInput down;
            down.time = sepMatTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)sepMatWs.Update(down);
            UiInput up = down;
            up.time = sepMatTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)sepMatWs.Update(up);
        };
        const auto sepMatKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = sepMatTime += 0.05;
            in.mouseX = sepMatIdle.mouseX;
            in.mouseY = sepMatIdle.mouseY;
            in.keys = std::move(keys);
            (void)sepMatWs.Update(in);
        };
        for (int i = 0; i < sepMatWs.OutlinerRowCount(mp); ++i) {
            if (!sepMatWs.OutlinerRowIsCollection(mp, i) &&
                sepMatWs.OutlinerRowName(mp, i) == "正方体") {
                const Rect row = sepMatWs.OutlinerRowRect(mp, i);
                sepMatClick(row.center().x, row.center().y);
                break;
            }
        }
        const Rect sepMatPanel = sepMatWs.PanelRect(mp);
        sepMatIdle.mouseX = sepMatPanel.x + sepMatPanel.w * 0.27f;
        sepMatIdle.mouseY = sepMatPanel.y + 300.0f;
        sepMatKeys({GLFW_KEY_TAB});
        sepMatKeys({GLFW_KEY_P});
        const Rect sepMatItem = sepMatWs.SceneMeshSeparateMenuItemRect(mp, 1);
        sepMatClick(sepMatItem.center().x, sepMatItem.center().y);
        int sepMatNewId = -1;
        int sepMatCount = 0;
        for (int i = 0; i < sepMatWs.OutlinerRowCount(mp); ++i) {
            if (!sepMatWs.OutlinerRowIsCollection(mp, i)) {
                const int id = sepMatWs.OutlinerRowId(mp, i);
                ++sepMatCount;
                if (id != sepMatCube) {
                    sepMatNewId = id;
                }
            }
        }
        const SceneMesh sepMatSource = sepMatWs.SceneObjectMesh(mp, sepMatCube);
        const SceneMesh sepMatNew =
            sepMatNewId >= 0 ? sepMatWs.SceneObjectMesh(mp, sepMatNewId) : SceneMesh{};
        const SceneMeshRenderer sepMatSourceR =
            sepMatWs.SceneObjectMeshRendererAt(mp, sepMatCube, 0);
        const SceneMeshRenderer sepMatNewR =
            sepMatNewId >= 0
                ? sepMatWs.SceneObjectMeshRendererAt(mp, sepMatNewId, 0)
                : SceneMeshRenderer{};
        check(sepMatSaved && sepMatWs.SceneObjectCount(mp) == 2 && sepMatCount == 2 &&
                  sepMatNewId >= 0 && sepMatSource.polygons.size() == 3 &&
                  sepMatNew.polygons.size() == 3 &&
                  sepMatWs.SceneObjectMeshRendererCount(mp, sepMatCube) == 1 &&
                  sepMatWs.SceneObjectMeshRendererCount(mp, sepMatNewId) == 1 &&
                  sepMatSourceR.materialFile == "red.mat" &&
                  sepMatNewR.materialFile == "blue.mat",
              "按材质 splits the two renderer material groups into separate objects");
        UiInput sepMatUndo;
        sepMatUndo.time = sepMatTime += 0.05;
        sepMatUndo.mouseX = sepMatIdle.mouseX;
        sepMatUndo.mouseY = sepMatIdle.mouseY;
        sepMatUndo.ctrl = true;
        sepMatUndo.keys = {GLFW_KEY_Z};
        (void)sepMatWs.Update(sepMatUndo);
        check(sepMatWs.SceneObjectCount(mp) == 1 &&
                  sepMatWs.SceneObjectMesh(mp, sepMatCube).polygons.size() == 6 &&
                  sepMatWs.SceneObjectMeshRendererCount(mp, sepMatCube) == 2,
              "undo restores both renderer slots after 按材质");

        // ---- By Loose Parts: two disconnected quads ------------------------
        const std::filesystem::path sepLooseScene = workRoot / L"separate-loose.iscene";
        SceneDocument sepLooseDoc;
        const int sepLooseCube = sepLooseDoc.AddCubeObject(sepLooseDoc.RootCollection());
        SceneMesh looseMesh;
        looseMesh.vertices = {{-1.0f, -0.5f, 0.0f}, {0.0f, -0.5f, 0.0f},
                              {0.0f, 0.5f, 0.0f},   {-1.0f, 0.5f, 0.0f},
                              {1.0f, -0.5f, 0.0f},  {2.0f, -0.5f, 0.0f},
                              {2.0f, 0.5f, 0.0f},   {1.0f, 0.5f, 0.0f}};
        looseMesh.polygons = {{0, 1, 2, 3}, {4, 5, 6, 7}};
        SceneMeshResetUVs(looseMesh);
        if (SceneObject* object = sepLooseDoc.FindObject(sepLooseCube);
            object && object->mesh) {
            object->mesh = looseMesh;
            object->meshRenderers[0].faces = {0, 1};
        }
        const bool sepLooseSaved = sepLooseDoc.SaveToFile(sepLooseScene);
        EditorWorkspace sepLooseWs(fonts, workRoot);
        sepLooseWs.SetViewport(1280.0f, 800.0f, 1.0f);
        sepLooseWs.SetTheme(MakeTheme(true));
        sepLooseWs.SetShortcuts(&sepShortcuts);
        const int lp = sepLooseWs.OpenSceneEditor(sepLooseScene);
        UiInput sepLooseIdle;
        sepLooseIdle.time = 4800.0;
        sepLooseIdle.mouseX = 640.0f;
        sepLooseIdle.mouseY = 400.0f;
        (void)sepLooseWs.Update(sepLooseIdle);
        double sepLooseTime = 4800.0;
        const auto sepLooseClick = [&](float x, float y) {
            UiInput down;
            down.time = sepLooseTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)sepLooseWs.Update(down);
            UiInput up = down;
            up.time = sepLooseTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)sepLooseWs.Update(up);
        };
        const auto sepLooseKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = sepLooseTime += 0.05;
            in.mouseX = sepLooseIdle.mouseX;
            in.mouseY = sepLooseIdle.mouseY;
            in.keys = std::move(keys);
            (void)sepLooseWs.Update(in);
        };
        for (int i = 0; i < sepLooseWs.OutlinerRowCount(lp); ++i) {
            if (!sepLooseWs.OutlinerRowIsCollection(lp, i) &&
                sepLooseWs.OutlinerRowName(lp, i) == "正方体") {
                const Rect row = sepLooseWs.OutlinerRowRect(lp, i);
                sepLooseClick(row.center().x, row.center().y);
                break;
            }
        }
        const Rect sepLoosePanel = sepLooseWs.PanelRect(lp);
        sepLooseIdle.mouseX = sepLoosePanel.x + sepLoosePanel.w * 0.27f;
        sepLooseIdle.mouseY = sepLoosePanel.y + 300.0f;
        sepLooseKeys({GLFW_KEY_TAB});
        sepLooseKeys({GLFW_KEY_P});
        const Rect sepLooseItem = sepLooseWs.SceneMeshSeparateMenuItemRect(lp, 2);
        sepLooseClick(sepLooseItem.center().x, sepLooseItem.center().y);
        int sepLooseNewId = -1;
        int sepLooseCount = 0;
        for (int i = 0; i < sepLooseWs.OutlinerRowCount(lp); ++i) {
            if (!sepLooseWs.OutlinerRowIsCollection(lp, i)) {
                const int id = sepLooseWs.OutlinerRowId(lp, i);
                ++sepLooseCount;
                if (id != sepLooseCube) {
                    sepLooseNewId = id;
                }
            }
        }
        const SceneMesh sepLooseSource = sepLooseWs.SceneObjectMesh(lp, sepLooseCube);
        const SceneMesh sepLooseNew =
            sepLooseNewId >= 0 ? sepLooseWs.SceneObjectMesh(lp, sepLooseNewId) : SceneMesh{};
        check(sepLooseSaved && sepLooseWs.SceneObjectCount(lp) == 2 &&
                  sepLooseCount == 2 && sepLooseNewId >= 0 &&
                  sepLooseSource.polygons.size() == 1 && sepLooseNew.polygons.size() == 1 &&
                  sepLooseSource.vertices.size() == 4 && sepLooseNew.vertices.size() == 4 &&
                  SceneMeshHasValidUVs(sepLooseSource) && SceneMeshHasValidUVs(sepLooseNew),
              "按松散块 splits two disconnected quads into two objects");
    }
