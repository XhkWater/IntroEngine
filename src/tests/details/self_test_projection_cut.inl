// Knife Project-style projection cut: a selected cutter mesh is projected from
// the editor view onto the edit-mode target and partitions its faces.
    ShortcutManager projectionShortcuts;
    {
        check(projectionShortcuts.Display(ShortcutAction::MeshEditKnifeProject) == "Shift+P" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditKnifeProject)) ==
                      "投影切割" &&
                  ShortcutActionCategory(ShortcutAction::MeshEditKnifeProject) ==
                      ShortcutCategory::MeshEdit &&
                  projectionShortcuts.Display(ShortcutAction::MeshEditSeparate) == "P" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditSeparate)) == "分离" &&
                  ShortcutActionCategory(ShortcutAction::MeshEditSeparate) ==
                      ShortcutCategory::MeshEdit,
              "投影切割 defaults to Shift+P and 分离 to P in the Edit Mode shortcut category");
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
        // Top view: a small plane in front of the cube projects a square only
        // onto the visible top face, never through to the hidden bottom face.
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
        int hiddenBottomPolygons = 0;
        std::set<uint32_t> hiddenBottomVertices;
        for (const std::vector<uint32_t>& polygon : projectedMesh.polygons) {
            bool onBottom = true;
            for (uint32_t index : polygon) {
                if (index >= projectedMesh.vertices.size() ||
                    std::fabs(projectedMesh.vertices[index].z + 0.5f) > 1.0e-4f) {
                    onBottom = false;
                    break;
                }
                hiddenBottomVertices.insert(index);
            }
            if (onBottom) {
                ++hiddenBottomPolygons;
            }
        }
        check(hiddenBottomPolygons == 1 && hiddenBottomVertices.size() == 4,
              "a top-view plane cutter leaves the hidden bottom face uncut");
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

    if (fontOk) {
        // A wire-only cutter (the built-in 圆环 has no polygon faces) closes
        // into a projected outline. Its loop must behave like a filled cutter
        // region instead of being ignored by the availability check and the
        // triangle-only projector.
        const std::filesystem::path ringScenePath =
            workRoot / L"projection-cut-wire-ring.iscene";
        SceneDocument ringDoc;
        const int ringTarget = ringDoc.AddCubeObject(ringDoc.RootCollection());
        const int ringCutter = ringDoc.AddRingObject(ringDoc.RootCollection(), 24);
        if (SceneObject* ring = ringDoc.FindObject(ringCutter)) {
            ring->transform.position = {0.0f, 0.0f, 0.8f};
            ring->transform.scale = {0.55f, 0.55f, 1.0f};
        }
        const SceneMesh ringBefore = ringDoc.FindObject(ringCutter)->mesh.value_or(SceneMesh{});
        const SceneMesh ringTargetBefore =
            ringDoc.FindObject(ringTarget)->mesh.value_or(SceneMesh{});
        const bool ringSaved = ringDoc.SaveToFile(ringScenePath);
        EditorWorkspace ringWs(fonts, workRoot);
        ringWs.SetViewport(1280.0f, 800.0f, 1.0f);
        ringWs.SetTheme(MakeTheme(true));
        const int rp = ringWs.OpenSceneEditor(ringScenePath);
        UiInput ringIdle;
        ringIdle.time = 3900.0;
        ringIdle.mouseX = 640.0f;
        ringIdle.mouseY = 400.0f;
        (void)ringWs.Update(ringIdle);
        double ringTime = 3900.0;
        const auto ringMove = [&](float x, float y) {
            ringIdle.mouseX = x;
            ringIdle.mouseY = y;
            UiInput hover = ringIdle;
            hover.time = ringTime += 0.05;
            (void)ringWs.Update(hover);
        };
        const auto ringClick = [&](float x, float y, bool ctrl = false) {
            ringMove(x, y);
            UiInput down = ringIdle;
            down.time = ringTime += 0.05;
            down.ctrl = ctrl;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ringWs.Update(down);
            UiInput up = down;
            up.time = ringTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ringWs.Update(up);
        };
        const auto ringKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in = ringIdle;
            in.time = ringTime += 0.05;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)ringWs.Update(in);
        };
        const auto ringRow = [&](const std::string& name) {
            for (int i = 0; i < ringWs.OutlinerRowCount(rp); ++i) {
                if (!ringWs.OutlinerRowIsCollection(rp, i) &&
                    ringWs.OutlinerRowName(rp, i) == name) {
                    return i;
                }
            }
            return -1;
        };
        ringWs.SetSceneViewForPreview(rp, 0.0f, 1.57079633f, 5.0f, Vec3{0.0f, 0.0f, 0.0f},
                                      false);
        (void)ringWs.Update(ringIdle);
        const int cutterRow = ringRow("圆环");
        const int targetRow = ringRow("正方体");
        if (cutterRow >= 0) {
            const Rect row = ringWs.OutlinerRowRect(rp, cutterRow);
            ringClick(row.center().x, row.center().y);
        }
        if (targetRow >= 0) {
            const Rect row = ringWs.OutlinerRowRect(rp, targetRow);
            ringClick(row.center().x, row.center().y, true);
        }
        const Rect ringPanel = ringWs.PanelRect(rp);
        ringMove(ringPanel.x + ringPanel.w * 0.27f, ringPanel.y + 300.0f);
        ringKeys({GLFW_KEY_TAB});
        // Re-assert the orthographic top view after the mode/selection
        // interactions above: this is the view the regression screenshot uses.
        ringWs.SetSceneViewForPreview(rp, 0.0f, 1.57079633f, 5.0f,
                                      Vec3{0.0f, 0.0f, 0.0f}, false);
        const bool ringSetup = ringSaved && cutterRow >= 0 && targetRow >= 0 &&
                               ringWs.SceneEditModeActive(rp) &&
                               ringWs.ActiveObjectId(rp) == ringTarget;
        const bool ringAvailable = ringWs.SceneMeshProjectionCutAvailable(rp);
        const Rect ringButton = ringWs.SceneEditProjectionCutButtonRect(rp);
        const int ringBeforeCut = ringWs.SceneHistoryIndex(rp);
        const bool ringApplied = ringSetup && ringAvailable &&
                                 ringButton.w > 1.0f && ringButton.h > 1.0f &&
                                 ringWs.ApplySceneProjectionCut(rp);
        const SceneMesh ringProjected = ringWs.SceneObjectMesh(rp, ringTarget);
        const auto ringArea = [](const SceneMesh& mesh) {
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
                    const Vec3 n{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                                 ab.x * ac.y - ab.y * ac.x};
                    area += 0.5 * std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                }
            }
            return area;
        };
        const double projectedRingArea = ringArea(ringProjected);
        const double originalRingArea = ringArea(ringTargetBefore);
        const SceneMesh ringAfter =
            ringWs.SceneObjectMesh(rp, ringCutter);
        int topPolygonCount = 0;
        std::set<uint32_t> topVertices;
        std::map<uint64_t, int> topEdgeUses;
        for (const std::vector<uint32_t>& polygon : ringProjected.polygons) {
            bool onTop = true;
            for (uint32_t index : polygon) {
                if (index >= ringProjected.vertices.size() ||
                    std::fabs(ringProjected.vertices[index].z - 0.5f) > 1.0e-4f) {
                    onTop = false;
                    break;
                }
            }
            if (!onTop) {
                continue;
            }
            ++topPolygonCount;
            for (size_t i = 0; i < polygon.size(); ++i) {
                const uint32_t a = polygon[i];
                const uint32_t b = polygon[(i + 1) % polygon.size()];
                topVertices.insert(a);
                const uint32_t low = std::min(a, b);
                const uint32_t high = std::max(a, b);
                ++topEdgeUses[(static_cast<uint64_t>(low) << 32) | high];
            }
        }
        int bottomPolygonCount = 0;
        std::set<uint32_t> bottomVertices;
        for (const std::vector<uint32_t>& polygon : ringProjected.polygons) {
            bool onBottom = true;
            for (uint32_t index : polygon) {
                if (index >= ringProjected.vertices.size() ||
                    std::fabs(ringProjected.vertices[index].z + 0.5f) > 1.0e-4f) {
                    onBottom = false;
                    break;
                }
                bottomVertices.insert(index);
            }
            if (onBottom) {
                ++bottomPolygonCount;
            }
        }
        int topBoundaryEdges = 0;
        int topInteriorEdges = 0;
        int topNonManifoldEdges = 0;
        for (const auto& [key, uses] : topEdgeUses) {
            (void)key;
            if (uses == 1) {
                ++topBoundaryEdges;
            } else if (uses == 2) {
                ++topInteriorEdges;
            } else {
                ++topNonManifoldEdges;
            }
        }
        check(ringSetup && ringAvailable && ringApplied &&
                  ringProjected.polygons.size() > 6 &&
                  SceneMeshValidPolygonCount(ringProjected) ==
                      ringProjected.polygons.size() &&
                  SceneMeshHasValidUVs(ringProjected) &&
                  std::fabs(projectedRingArea - originalRingArea) < 1.0e-3 &&
                  ringAfter.vertices.size() == ringBefore.vertices.size() &&
                  ringAfter.wireEdges.size() == ringBefore.wireEdges.size() &&
                  ringAfter.polygons.empty() &&
                  ringWs.SceneHistoryLabelAt(rp, ringBeforeCut + 1) == "投影切割",
              "a wire-only 圆环 becomes a usable projection cutter and partitions the cube without altering the cutter");
        check(topPolygonCount == 3 && topVertices.size() == 28 &&
                  topEdgeUses.size() == 30 && topBoundaryEdges == 4 &&
                  topInteriorEdges == 26 && topNonManifoldEdges == 0 &&
                  ringProjected.polygons.size() == 8 &&
                  ringProjected.vertices.size() == 32 &&
                  bottomPolygonCount == 1 && bottomVertices.size() == 4,
              "a centered ring cuts only the visible cube top into one clean inner n-gon and two outer regions; uncut side/bottom faces stay original quads (topPolys=" +
                  std::to_string(topPolygonCount) + ", topVerts=" +
                  std::to_string(topVertices.size()) + ", topEdges=" +
                  std::to_string(topEdgeUses.size()) + ", boundary=" +
                  std::to_string(topBoundaryEdges) + ", interior=" +
                  std::to_string(topInteriorEdges) + ", nonManifold=" +
                  std::to_string(topNonManifoldEdges) + ", totalPolys=" +
                  std::to_string(ringProjected.polygons.size()) + ", totalVerts=" +
                  std::to_string(ringProjected.vertices.size()) + ", bottomPolys=" +
                  std::to_string(bottomPolygonCount) + ", bottomVerts=" +
                  std::to_string(bottomVertices.size()) + ")");
        ringKeys({GLFW_KEY_Z}, true);
        const SceneMesh ringUndone = ringWs.SceneObjectMesh(rp, ringTarget);
        check(ringUndone.vertices.size() == 8 && ringUndone.polygons.size() == 6,
              "Ctrl+Z restores the cube after a wire-loop projection cut");
    }

    if (fontOk) {
        // An open wire chain has no interior to fill. Its projected segments
        // must still cut boundary-to-boundary chords across the target.
        const std::filesystem::path edgeScenePath =
            workRoot / L"projection-cut-wire-edge.iscene";
        SceneDocument edgeDoc;
        const int edgeTarget = edgeDoc.AddCubeObject(edgeDoc.RootCollection());
        const int edgeCutter = edgeDoc.AddRingObject(edgeDoc.RootCollection(), 3);
        if (SceneObject* cutter = edgeDoc.FindObject(edgeCutter)) {
            SceneMesh edgeMesh;
            edgeMesh.vertices = {{-0.75f, 0.0f, 0.8f}, {0.75f, 0.0f, 0.8f}};
            edgeMesh.wireEdges = {{0, 1}};
            cutter->mesh = std::move(edgeMesh);
        }
        const SceneMesh edgeTargetBefore =
            edgeDoc.FindObject(edgeTarget)->mesh.value_or(SceneMesh{});
        const bool edgeSaved = edgeDoc.SaveToFile(edgeScenePath);
        EditorWorkspace edgeWs(fonts, workRoot);
        edgeWs.SetViewport(1280.0f, 800.0f, 1.0f);
        edgeWs.SetTheme(MakeTheme(true));
        const int ep = edgeWs.OpenSceneEditor(edgeScenePath);
        UiInput edgeIdle;
        edgeIdle.time = 4000.0;
        edgeIdle.mouseX = 640.0f;
        edgeIdle.mouseY = 400.0f;
        (void)edgeWs.Update(edgeIdle);
        double edgeTime = 4000.0;
        const auto edgeMove = [&](float x, float y) {
            edgeIdle.mouseX = x;
            edgeIdle.mouseY = y;
            UiInput hover = edgeIdle;
            hover.time = edgeTime += 0.05;
            (void)edgeWs.Update(hover);
        };
        const auto edgeClick = [&](float x, float y, bool ctrl = false) {
            edgeMove(x, y);
            UiInput down = edgeIdle;
            down.time = edgeTime += 0.05;
            down.ctrl = ctrl;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)edgeWs.Update(down);
            UiInput up = down;
            up.time = edgeTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)edgeWs.Update(up);
        };
        const auto edgeKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in = edgeIdle;
            in.time = edgeTime += 0.05;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)edgeWs.Update(in);
        };
        const auto edgeRow = [&](const std::string& name) {
            for (int i = 0; i < edgeWs.OutlinerRowCount(ep); ++i) {
                if (!edgeWs.OutlinerRowIsCollection(ep, i) &&
                    edgeWs.OutlinerRowName(ep, i) == name) {
                    return i;
                }
            }
            return -1;
        };
        edgeWs.SetSceneViewForPreview(ep, 0.0f, 1.57079633f, 5.0f, Vec3{0.0f, 0.0f, 0.0f},
                                      false);
        (void)edgeWs.Update(edgeIdle);
        const int edgeCutterRow = edgeRow("圆环");
        const int edgeTargetRow = edgeRow("正方体");
        if (edgeCutterRow >= 0) {
            const Rect row = edgeWs.OutlinerRowRect(ep, edgeCutterRow);
            edgeClick(row.center().x, row.center().y);
        }
        if (edgeTargetRow >= 0) {
            const Rect row = edgeWs.OutlinerRowRect(ep, edgeTargetRow);
            edgeClick(row.center().x, row.center().y, true);
        }
        const Rect edgePanel = edgeWs.PanelRect(ep);
        edgeMove(edgePanel.x + edgePanel.w * 0.27f, edgePanel.y + 300.0f);
        edgeKeys({GLFW_KEY_TAB});
        const bool edgeSetup = edgeSaved && edgeCutterRow >= 0 && edgeTargetRow >= 0 &&
                               edgeWs.SceneEditModeActive(ep) &&
                               edgeWs.ActiveObjectId(ep) == edgeTarget &&
                               edgeWs.SceneMeshProjectionCutAvailable(ep);
        const bool edgeApplied = edgeSetup && edgeWs.ApplySceneProjectionCut(ep);
        const SceneMesh edgeProjected = edgeWs.SceneObjectMesh(ep, edgeTarget);
        const auto edgeArea = [](const SceneMesh& mesh) {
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
                    const Vec3 n{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                                 ab.x * ac.y - ab.y * ac.x};
                    area += 0.5 * std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                }
            }
            return area;
        };
        check(edgeSetup && edgeApplied && edgeProjected.polygons.size() > 6 &&
                  SceneMeshValidPolygonCount(edgeProjected) ==
                      edgeProjected.polygons.size() &&
                  SceneMeshHasValidUVs(edgeProjected) &&
                  std::fabs(edgeArea(edgeProjected) - edgeArea(edgeTargetBefore)) <
                      1.0e-3 &&
                  edgeWs.SceneHistoryLabelAt(ep, edgeWs.SceneHistoryIndex(ep)) ==
                      "投影切割",
              "an open wire edge projects as a boundary-to-boundary chord and cuts the cube");
        edgeKeys({GLFW_KEY_Z}, true);
        check(edgeWs.SceneObjectMesh(ep, edgeTarget).polygons.size() == 6,
              "Ctrl+Z restores the cube after an open wire-edge projection cut");
    }
