// Knife Project-style projection cut: a selected cutter mesh is projected from
// the editor view onto the edit-mode target and partitions its faces.
    ShortcutManager projectionShortcuts;
    {
        check(projectionShortcuts.Display(ShortcutAction::MeshEditKnifeProject) == "P" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditKnifeProject)) ==
                      "投影切割" &&
                  ShortcutActionCategory(ShortcutAction::MeshEditKnifeProject) ==
                      ShortcutCategory::MeshEdit,
              "投影切割 defaults to P in the Edit Mode shortcut category");
    }

    if (fontOk) {
        const std::filesystem::path projectionScene =
            workRoot / L"projection-cut.iscene";
        SceneDocument projectionDoc;
        const int targetCube =
            projectionDoc.AddCubeObject(projectionDoc.RootCollection());
        const int cutterPlane =
            projectionDoc.AddPlaneObject(projectionDoc.RootCollection());
        if (SceneObject* cutter = projectionDoc.FindObject(cutterPlane)) {
            cutter->transform.position = {0.0f, 0.0f, 0.8f};
            cutter->transform.scale = {0.5f, 0.5f, 1.0f};
        }
        const bool projectionSaved = projectionDoc.SaveToFile(projectionScene);
        const SceneMesh cutterMeshBefore =
            projectionDoc.FindObject(cutterPlane)->mesh.value_or(SceneMesh{});

        EditorWorkspace projectionWs(fonts, workRoot);
        projectionWs.SetViewport(1280.0f, 800.0f, 1.0f);
        projectionWs.SetTheme(MakeTheme(true));
        projectionWs.SetShortcuts(&projectionShortcuts);
        const int pp = projectionWs.OpenSceneEditor(projectionScene);
        UiInput projectionIdle;
        projectionIdle.time = 3600.0;
        projectionIdle.mouseX = 640.0f;
        projectionIdle.mouseY = 400.0f;
        (void)projectionWs.Update(projectionIdle);
        double projectionTime = 3600.0;
        const auto projectionMove = [&](float x, float y) {
            projectionIdle.mouseX = x;
            projectionIdle.mouseY = y;
            UiInput hover;
            hover.time = projectionTime += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)projectionWs.Update(hover);
        };
        const auto projectionClick = [&](float x, float y, bool ctrl = false) {
            projectionMove(x, y);
            UiInput down;
            down.time = projectionTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.ctrl = ctrl;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)projectionWs.Update(down);
            UiInput up = down;
            up.time = projectionTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)projectionWs.Update(up);
        };
        const auto projectionKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in;
            in.time = projectionTime += 0.05;
            in.mouseX = projectionIdle.mouseX;
            in.mouseY = projectionIdle.mouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)projectionWs.Update(in);
        };
        const auto projectionRow = [&](const std::string& name) {
            for (int i = 0; i < projectionWs.OutlinerRowCount(pp); ++i) {
                if (!projectionWs.OutlinerRowIsCollection(pp, i) &&
                    projectionWs.OutlinerRowName(pp, i) == name) {
                    return i;
                }
            }
            return -1;
        };
        // Top view: a small plane in front of the cube projects a square onto
        // its top and bottom faces.
        projectionWs.SetSceneViewForPreview(pp, 0.0f, 1.57079633f, 5.0f,
                                            Vec3{0.0f, 0.0f, 0.0f}, false);
        (void)projectionWs.Update(projectionIdle);
        const int planeRow = projectionRow("平面");
        const int cubeRow = projectionRow("正方体");
        if (planeRow >= 0) {
            const Rect row = projectionWs.OutlinerRowRect(pp, planeRow);
            projectionClick(row.center().x, row.center().y);
        }
        if (cubeRow >= 0) {
            const Rect row = projectionWs.OutlinerRowRect(pp, cubeRow);
            projectionClick(row.center().x, row.center().y, true);
        }
        const Rect projectionPanel = projectionWs.PanelRect(pp);
        projectionMove(projectionPanel.x + projectionPanel.w * 0.27f,
                       projectionPanel.y + 300.0f);
        projectionKeys({GLFW_KEY_TAB});
        const bool projectionSetup =
            projectionSaved && planeRow >= 0 && cubeRow >= 0 &&
            projectionWs.SceneEditModeActive(pp) &&
            projectionWs.ActiveObjectId(pp) == targetCube &&
            projectionWs.SceneMeshProjectionCutAvailable(pp);
        const Rect projectionButton =
            projectionWs.SceneEditProjectionCutButtonRect(pp);
        const Rect connectButton = projectionWs.SceneEditConnectButtonRect(pp);
        const bool projectionLayout = projectionButton.w > 1.0f &&
                                      projectionButton.h > 1.0f &&
                                      projectionButton.x == connectButton.x &&
                                      projectionButton.y >= connectButton.bottom();
        const int beforeCut = projectionWs.SceneHistoryIndex(pp);
        if (projectionSetup) {
            projectionIdle.mouseX = projectionButton.center().x;
            projectionIdle.mouseY = projectionButton.center().y;
            projectionClick(projectionIdle.mouseX, projectionIdle.mouseY);
        }
        const SceneMesh projectedMesh = projectionWs.SceneObjectMesh(pp, targetCube);
        const auto triangleSurfaceArea = [](const SceneMesh& mesh) {
            double area = 0.0;
            for (const std::vector<uint32_t>& polygon : mesh.polygons) {
                const std::vector<uint32_t> triangles =
                    SceneMeshTriangulatePolygon(mesh.vertices, polygon);
                for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
                    const Vec3& a = mesh.vertices[triangles[i]];
                    const Vec3& b = mesh.vertices[triangles[i + 1]];
                    const Vec3& c = mesh.vertices[triangles[i + 2]];
                    const Vec3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
                    const Vec3 ac{c.x - a.x, c.y - a.y, c.z - a.z};
                    const Vec3 normal{ab.y * ac.z - ab.z * ac.y,
                                      ab.z * ac.x - ab.x * ac.z,
                                      ab.x * ac.y - ab.y * ac.x};
                    area += 0.5 * std::sqrt(normal.x * normal.x + normal.y * normal.y +
                                            normal.z * normal.z);
                }
            }
            return area;
        };
        const double projectedArea = triangleSurfaceArea(projectedMesh);
        const double originalArea = triangleSurfaceArea(projectionDoc.FindObject(targetCube)
                                                          ->mesh.value_or(SceneMesh{}));
        bool finiteProjected = !projectedMesh.vertices.empty();
        for (const Vec3& vertex : projectedMesh.vertices) {
            finiteProjected = finiteProjected && std::isfinite(vertex.x) &&
                              std::isfinite(vertex.y) && std::isfinite(vertex.z);
        }
        check(projectionSetup && projectionLayout && finiteProjected &&
                  projectedMesh.polygons.size() > 6 &&
                  SceneMeshValidPolygonCount(projectedMesh) ==
                      projectedMesh.polygons.size() &&
                  SceneMeshHasValidUVs(projectedMesh) &&
                  std::fabs(projectedArea - originalArea) < 1.0e-3 &&
                  projectionWs.SceneHistoryIndex(pp) == beforeCut + 1 &&
                  projectionWs.SceneHistoryLabelAt(pp, beforeCut + 1) == "投影切割",
              "投影切割 projects the selected plane from the current view onto the cube, partitions the mesh and records one 投影切割 history step");
        const SceneMesh cutterMeshAfter =
            projectionWs.SceneObjectMesh(pp, cutterPlane);
        check(cutterMeshAfter.vertices.size() == cutterMeshBefore.vertices.size() &&
                  cutterMeshAfter.polygons.size() == cutterMeshBefore.polygons.size(),
              "the cutter object is left unchanged by 投影切割");
        projectionKeys({GLFW_KEY_Z}, true);
        const SceneMesh projectionUndone = projectionWs.SceneObjectMesh(pp, targetCube);
        check(projectionUndone.vertices.size() == 8 &&
                  projectionUndone.polygons.size() == 6 &&
                  projectionWs.SceneHistoryIndex(pp) == beforeCut,
              "Ctrl+Z restores the cube in one step after 投影切割");
    }

    if (fontOk) {
        const std::filesystem::path projectionNoneScene =
            workRoot / L"projection-cut-no-cutter.iscene";
        SceneDocument noCutterDoc;
        (void)noCutterDoc.AddCubeObject(noCutterDoc.RootCollection());
        const bool noCutterSaved = noCutterDoc.SaveToFile(projectionNoneScene);
        EditorWorkspace noCutterWs(fonts, workRoot);
        noCutterWs.SetViewport(1280.0f, 800.0f, 1.0f);
        noCutterWs.SetTheme(MakeTheme(true));
        const int np = noCutterWs.OpenSceneEditor(projectionNoneScene);
        UiInput noCutterInput;
        noCutterInput.time = 3800.0;
        noCutterInput.mouseX = 640.0f;
        noCutterInput.mouseY = 400.0f;
        (void)noCutterWs.Update(noCutterInput);
        for (int i = 0; i < noCutterWs.OutlinerRowCount(np); ++i) {
            if (!noCutterWs.OutlinerRowIsCollection(np, i) &&
                noCutterWs.OutlinerRowName(np, i) == "正方体") {
                const Rect row = noCutterWs.OutlinerRowRect(np, i);
                double clickTime = 3800.0;
                for (int step = 0; step < 2; ++step) {
                    const bool down = step == 0;
                    UiInput click;
                    click.time = clickTime += 0.05;
                    click.mouseX = row.center().x;
                    click.mouseY = row.center().y;
                    click.mouseDown = down;
                    click.mousePressed = down;
                    click.mouseReleased = !down;
                    (void)noCutterWs.Update(click);
                }
                break;
            }
        }
        const Rect noCutterPanel = noCutterWs.PanelRect(np);
        UiInput enterEdit;
        enterEdit.time = 3801.0;
        enterEdit.mouseX = noCutterPanel.x + noCutterPanel.w * 0.27f;
        enterEdit.mouseY = noCutterPanel.y + 300.0f;
        enterEdit.keys = {GLFW_KEY_TAB};
        (void)noCutterWs.Update(enterEdit);
        const int noCutterHistory = noCutterWs.SceneHistoryIndex(np);
        const bool noCutterAvailable = noCutterWs.SceneMeshProjectionCutAvailable(np);
        const bool noCutterApplied = noCutterWs.ApplySceneProjectionCut(np);
        check(noCutterSaved && noCutterWs.SceneEditModeActive(np) &&
                  !noCutterAvailable && !noCutterApplied &&
                  noCutterWs.SceneObjectMesh(np, noCutterWs.ActiveObjectId(np))
                          .polygons.size() == 6 &&
                  noCutterWs.SceneHistoryIndex(np) == noCutterHistory,
              "投影切割 refuses to modify the mesh when no cutter object is selected");
    }
