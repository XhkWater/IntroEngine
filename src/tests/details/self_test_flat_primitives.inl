// Flat primitive category: plane, circle and ring geometry, the vertex-count
// creation panel, and serialization of the new shape kinds.
    {
        SceneDocument flatDoc;
        const int rootCollection = flatDoc.RootCollection();
        const int planeId = flatDoc.AddPlaneObject(rootCollection);
        const int squareId = flatDoc.AddCircleObject(rootCollection, 4);
        const int ringId = flatDoc.AddRingObject(rootCollection, 4);
        const int cylinderId = flatDoc.AddCylinderObject(rootCollection, 8);
        const int coneId = flatDoc.AddConeObject(rootCollection, 6);
        const SceneObject* planeObject = flatDoc.FindObject(planeId);
        const SceneObject* squareObject = flatDoc.FindObject(squareId);
        const SceneObject* ringObject = flatDoc.FindObject(ringId);
        const SceneObject* cylinderObject = flatDoc.FindObject(cylinderId);
        const SceneObject* coneObject = flatDoc.FindObject(coneId);
        const bool planeOk =
            planeObject && planeObject->mesh.has_value() &&
            planeObject->shapeKind == SceneShapeKind::Plane &&
            planeObject->name == "平面" && planeObject->mesh->vertices.size() == 4 &&
            planeObject->mesh->polygons.size() == 1 &&
            planeObject->mesh->polygons[0].size() == 4 &&
            SceneMeshHasValidUVs(*planeObject->mesh);
        const bool squareOk =
            squareObject && squareObject->mesh.has_value() &&
            squareObject->shapeKind == SceneShapeKind::Circle &&
            squareObject->mesh->vertices.size() == 4 &&
            squareObject->mesh->polygons.size() == 1 &&
            squareObject->mesh->polygons[0].size() == 4 &&
            squareObject->meshRenderers.size() == 1 &&
            squareObject->meshRenderers[0].faces == std::vector<uint32_t>{0};
        bool axisAlignedSquare = squareOk;
        if (axisAlignedSquare) {
            const std::vector<Vec3>& corners = squareObject->mesh->vertices;
            for (const Vec3& corner : corners) {
                axisAlignedSquare =
                    axisAlignedSquare && corner.z == 0.0f &&
                    std::fabs(std::fabs(corner.x) - std::fabs(corner.y)) < 1.0e-5f;
            }
            axisAlignedSquare = axisAlignedSquare &&
                                std::fabs(corners[0].x + corners[2].x) < 1.0e-5f &&
                                std::fabs(corners[0].y + corners[2].y) < 1.0e-5f;
        }
        const bool ringOk =
            ringObject && ringObject->mesh.has_value() &&
            ringObject->shapeKind == SceneShapeKind::Ring &&
            ringObject->name == "圆环" && ringObject->mesh->vertices.size() == 4 &&
            ringObject->mesh->polygons.empty() &&
            ringObject->mesh->wireEdges.size() == 4 &&
            SceneMeshEdges(*ringObject->mesh).size() == 4 &&
            ringObject->meshRenderers.size() == 1 &&
            ringObject->meshRenderers[0].faces.empty();
        bool ringClosedLoop = ringOk;
        for (int i = 0; ringClosedLoop && i < 4; ++i) {
            const SceneMeshEdge& edge = ringObject->mesh->wireEdges[static_cast<size_t>(i)];
            const uint32_t a = static_cast<uint32_t>(i);
            const uint32_t b = static_cast<uint32_t>((i + 1) % 4);
            ringClosedLoop =
                edge.a == std::min(a, b) && edge.b == std::max(a, b);
        }
        const bool cylinderOk =
            cylinderObject && cylinderObject->mesh.has_value() &&
            cylinderObject->shapeKind == SceneShapeKind::Cylinder &&
            cylinderObject->name == "圆柱体" &&
            cylinderObject->mesh->vertices.size() == 16 &&
            cylinderObject->mesh->polygons.size() == 10 &&
            cylinderObject->meshRenderers.size() == 1 &&
            cylinderObject->meshRenderers[0].faces.size() == 10 &&
            SceneMeshHasValidUVs(*cylinderObject->mesh);
        const bool coneOk =
            coneObject && coneObject->mesh.has_value() &&
            coneObject->shapeKind == SceneShapeKind::Cone &&
            coneObject->name == "圆锥体" &&
            coneObject->mesh->vertices.size() == 7 &&
            coneObject->mesh->polygons.size() == 7 &&
            coneObject->mesh->polygons.back().size() == 3 &&
            coneObject->meshRenderers.size() == 1 &&
            coneObject->meshRenderers[0].faces.size() == 7 &&
            SceneMeshHasValidUVs(*coneObject->mesh);
        check(planeOk && squareOk && axisAlignedSquare && ringOk && cylinderOk && coneOk,
              "平面 / 圆形 / 圆环 / 圆柱体 / 圆锥体 create editable meshes; the ring is a closed wire loop with no polygon faces");
        check(MakeCylinderSceneMesh(9999).vertices.size() ==
                  static_cast<size_t>(kSceneCircleMaxVertices) * 2 &&
                  MakeConeSceneMesh(1).vertices.size() ==
                      static_cast<size_t>(kSceneCircleMinVertices) + 1,
              "圆柱体 and 圆锥体 clamp their base vertex counts to 3..512");
        check(ringClosedLoop && MakeRingSceneMesh(9999).vertices.size() ==
                                    static_cast<size_t>(kSceneCircleMaxVertices) &&
                  MakeRingSceneMesh(9999).wireEdges.size() ==
                      static_cast<size_t>(kSceneCircleMaxVertices) &&
                  MakeRingSceneMesh(9999).polygons.empty(),
              "圆环 is only vertices and wire edges (n of each in a closed loop); its count clamps to 3..512");
        check(flatDoc.AddCircleObject(rootCollection, 1) >= 0 &&
                  flatDoc.FindObject(flatDoc.Objects().back().id)->mesh->vertices.size() == 3 &&
                  MakeCircleSceneMesh(9999).vertices.size() ==
                      static_cast<size_t>(kSceneCircleMaxVertices),
              "circle vertex counts are clamped to the supported 3..512 range");

        const std::filesystem::path flatScene = workRoot / L"flat-primitives.iscene";
        const bool flatSaved = flatDoc.SaveToFile(flatScene);
        SceneDocument flatLoaded;
        const bool flatLoadedOk = flatLoaded.LoadFromFile(flatScene);
        const SceneObject* loadedPlane = flatLoaded.FindObject(planeId);
        const SceneObject* loadedSquare = flatLoaded.FindObject(squareId);
        const SceneObject* loadedRing = flatLoaded.FindObject(ringId);
        const SceneObject* loadedCylinder = flatLoaded.FindObject(cylinderId);
        const SceneObject* loadedCone = flatLoaded.FindObject(coneId);
        check(flatSaved && flatLoadedOk && loadedPlane && loadedSquare && loadedRing &&
                  loadedCylinder && loadedCone &&
                  loadedPlane->shapeKind == SceneShapeKind::Plane &&
                  loadedSquare->shapeKind == SceneShapeKind::Circle &&
                  loadedRing->shapeKind == SceneShapeKind::Ring &&
                  loadedCylinder->shapeKind == SceneShapeKind::Cylinder &&
                  loadedCone->shapeKind == SceneShapeKind::Cone &&
                  loadedSquare->mesh && loadedSquare->mesh->vertices.size() == 4 &&
                  loadedRing->mesh && loadedRing->mesh->vertices.size() == 4 &&
                  loadedRing->mesh->polygons.empty() &&
                  loadedRing->mesh->wireEdges.size() == 4 &&
                  loadedCylinder->mesh && loadedCylinder->mesh->vertices.size() == 16 &&
                  loadedCylinder->mesh->polygons.size() == 10 &&
                  loadedCone->mesh && loadedCone->mesh->vertices.size() == 7 &&
                  loadedCone->mesh->polygons.size() == 7,
              "the plane / circle / wire-ring / cylinder / cone shape types and their meshes survive a save and reload");
    }

    if (fontOk) {
        const std::filesystem::path flatUiScene = workRoot / L"flat-primitives-ui.iscene";
        {
            std::ofstream out(flatUiScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace flatWs(fonts, workRoot);
        flatWs.SetViewport(1280.0f, 800.0f, 1.0f);
        flatWs.SetTheme(MakeTheme(true));
        const int flatPanel = flatWs.OpenSceneEditor(flatUiScene);
        UiInput flatIdle;
        flatIdle.time = 3400.0;
        flatIdle.mouseX = 640.0f;
        flatIdle.mouseY = 400.0f;
        (void)flatWs.Update(flatIdle);
        double flatTime = 3400.0;
        const auto flatAdvance = [&]() {
            flatTime += 0.05;
            return flatTime;
        };
        const auto flatClick = [&](float x, float y) {
            UiInput down;
            down.time = flatAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)flatWs.Update(down);
            UiInput up = down;
            up.time = flatAdvance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)flatWs.Update(up);
        };
        const auto flatRightClick = [&](float x, float y) {
            UiInput down;
            down.time = flatAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.mousePressedRight = true;
            (void)flatWs.Update(down);
            UiInput up = down;
            up.time = flatAdvance();
            up.mousePressedRight = false;
            up.mouseReleasedRight = true;
            (void)flatWs.Update(up);
        };
        const auto flatHover = [&](float x, float y) {
            UiInput hover;
            hover.time = flatAdvance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)flatWs.Update(hover);
        };
        const auto flatKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = flatAdvance();
            in.mouseX = flatIdle.mouseX;
            in.mouseY = flatIdle.mouseY;
            in.keys = std::move(keys);
            (void)flatWs.Update(in);
        };
        const auto flatChord = [&](std::vector<int> keys, bool ctrl, bool alt) {
            UiInput in;
            in.time = flatAdvance();
            in.mouseX = flatIdle.mouseX;
            in.mouseY = flatIdle.mouseY;
            in.ctrl = ctrl;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)flatWs.Update(in);
        };
        const Rect flatPanelRect = flatWs.PanelRect(flatPanel);
        const float flatViewX = flatPanelRect.x + flatPanelRect.w * 0.3f;
        const float flatViewY = flatPanelRect.y + 260.0f;
        const Rect flatViewBody = flatWs.SceneMeshViewportRect(flatPanel);
        const auto chooseFlatChild = [&](int childIndex) {
            flatRightClick(flatViewX, flatViewY);
            if (!flatWs.ActionMenuOpen()) {
                return false;
            }
            flatHover(flatWs.ActionMenuItemRect(0).center().x,
                      flatWs.ActionMenuItemRect(0).center().y);
            if (!flatWs.ActionSubmenuOpen() || flatWs.ActionSubmenuLabelAt(4) != "平面") {
                return false;
            }
            flatHover(flatWs.ActionSubmenuItemRect(4).center().x,
                      flatWs.ActionSubmenuItemRect(4).center().y);
            if (!flatWs.ActionChildMenuOpen() || flatWs.ActionChildLabelAt(0) != "平面" ||
                flatWs.ActionChildLabelAt(1) != "圆形" ||
                flatWs.ActionChildLabelAt(2) != "圆环") {
                return false;
            }
            flatClick(flatWs.ActionChildItemRect(childIndex).center().x,
                      flatWs.ActionChildItemRect(childIndex).center().y);
            return true;
        };

        const auto panelInBottomLeft = [&]() {
            const Rect panelRect = flatWs.ScenePrimitivePanelRect();
            return panelRect.w > 1.0f && panelRect.h > 1.0f &&
                   panelRect.x >= flatViewBody.x &&
                   panelRect.bottom() <= flatViewBody.bottom() + 0.01f &&
                   panelRect.x - flatViewBody.x <= 24.0f &&
                   flatViewBody.bottom() - panelRect.bottom() <= 24.0f &&
                   panelRect.center().x < flatViewBody.center().x &&
                   panelRect.center().y > flatViewBody.center().y;
        };

        const bool circleMenuOk = chooseFlatChild(1);
        const bool circlePanelOpened = flatWs.ScenePrimitivePanelActive() &&
                                       flatWs.ScenePrimitivePanelKind() == 9 &&
                                       flatWs.ScenePrimitivePanelVertexCount() == 32;
        const bool circlePanelBottomLeft = circlePanelOpened && panelInBottomLeft();
        const SceneMesh* circlePreview32 =
            flatWs.ScenePrimitivePanelPreviewMesh();
        const bool circlePreview32Ok =
            circlePreview32 != nullptr && circlePreview32->vertices.size() == 32 &&
            circlePreview32->polygons.size() == 1 &&
            circlePreview32->polygons[0].size() == 32;
        bool circleCaretInsert = false;
        bool circleCaretBackspace = false;
        if (circlePanelOpened) {
            // Left/right move the text caret; digits insert at the caret and
            // Backspace deletes the digit before it.
            flatKeys({GLFW_KEY_LEFT});
            flatKeys({GLFW_KEY_RIGHT});
            flatKeys({GLFW_KEY_5});
            circleCaretInsert = flatWs.ScenePrimitivePanelVertexText() == "352" &&
                                flatWs.ScenePrimitivePanelVertexCount() == 352;
            flatKeys({GLFW_KEY_LEFT});
            flatKeys({GLFW_KEY_BACKSPACE});
            circleCaretBackspace = flatWs.ScenePrimitivePanelVertexText() == "52" &&
                                   flatWs.ScenePrimitivePanelVertexCount() == 52;
            // Up/Down still step the count and reselect the whole value.
            flatKeys({GLFW_KEY_UP});
            flatKeys({GLFW_KEY_4});
        }
        const bool circleTyped = flatWs.ScenePrimitivePanelVertexText() == "4";
        const SceneMesh* circlePreview4 = flatWs.ScenePrimitivePanelPreviewMesh();
        const bool circlePreview4Ok =
            circlePreview4 != nullptr && circlePreview4->vertices.size() == 4 &&
            circlePreview4->polygons.size() == 1 &&
            circlePreview4->polygons[0].size() == 4;
        if (circlePanelOpened) {
            flatIdle.mouseX = flatWs.ScenePrimitivePanelRect().center().x;
            flatIdle.mouseY = flatWs.ScenePrimitivePanelRect().center().y;
            flatClick(flatIdle.mouseX, flatIdle.mouseY);
        }
        const int circleObject =
            flatWs.SceneObjectCount(flatPanel) > 0 ? flatWs.ActiveObjectId(flatPanel) : -1;
        const SceneMesh circleMesh =
            circleObject >= 0 ? flatWs.SceneObjectMesh(flatPanel, circleObject) : SceneMesh{};
        check(circleMenuOk && circlePanelOpened && circlePanelBottomLeft &&
                  circlePreview32Ok && circleCaretInsert && circleCaretBackspace &&
                  circleTyped && circlePreview4Ok &&
                  !flatWs.ScenePrimitivePanelActive() &&
                  flatWs.ScenePrimitivePanelPreviewMesh() == nullptr && circleObject >= 0 &&
                  flatWs.SceneObjectName(flatPanel, circleObject) == "圆形" &&
                  circleMesh.vertices.size() == 4 && circleMesh.polygons.size() == 1 &&
                  circleMesh.polygons[0].size() == 4 &&
                  flatWs.SceneHistoryLabelAt(flatPanel,
                                             flatWs.SceneHistoryIndex(flatPanel)) ==
                      "添加圆形",
              "圆形 uses a bottom-left single-line 顶点数 HUD with a live n-gon preview; typing 4 and left-clicking adds a square and records 添加圆形");

        const bool ringMenuOk = chooseFlatChild(2);
        const bool ringPanelOpened = flatWs.ScenePrimitivePanelActive() &&
                                     flatWs.ScenePrimitivePanelKind() == 10;
        const bool ringPanelBottomLeft = ringPanelOpened && panelInBottomLeft();
        const SceneMesh* ringPreview32 = flatWs.ScenePrimitivePanelPreviewMesh();
        const bool ringPreview32Ok =
            ringPreview32 != nullptr && ringPreview32->vertices.size() == 32 &&
            ringPreview32->polygons.empty() && ringPreview32->wireEdges.size() == 32 &&
            SceneMeshEdges(*ringPreview32).size() == 32;
        if (ringPanelOpened) {
            flatKeys({GLFW_KEY_4});
        }
        const SceneMesh* ringPreview4 = flatWs.ScenePrimitivePanelPreviewMesh();
        const bool ringPreview4Ok =
            flatWs.ScenePrimitivePanelVertexText() == "4" &&
            ringPreview4 != nullptr && ringPreview4->vertices.size() == 4 &&
            ringPreview4->polygons.empty() && ringPreview4->wireEdges.size() == 4 &&
            SceneMeshEdges(*ringPreview4).size() == 4;
        if (ringPanelOpened) {
            // The panel confirms with Enter; the live preview becomes the
            // actual wire-only ring object.
            flatKeys({GLFW_KEY_ENTER});
        }
        const int ringObject =
            flatWs.SceneObjectCount(flatPanel) > 1 ? flatWs.ActiveObjectId(flatPanel) : -1;
        const SceneMesh ringMesh =
            ringObject >= 0 ? flatWs.SceneObjectMesh(flatPanel, ringObject) : SceneMesh{};
        check(ringMenuOk && ringPanelOpened && ringPanelBottomLeft && ringPreview32Ok &&
                  ringPreview4Ok && !flatWs.ScenePrimitivePanelActive() &&
                  flatWs.ScenePrimitivePanelPreviewMesh() == nullptr && ringObject >= 0 &&
                  flatWs.SceneObjectName(flatPanel, ringObject) == "圆环" &&
                  ringMesh.vertices.size() == 4 && ringMesh.polygons.empty() &&
                  ringMesh.wireEdges.size() == 4 &&
                  SceneMeshEdges(ringMesh).size() == 4 &&
                  flatWs.SceneHistoryLabelAt(flatPanel,
                                             flatWs.SceneHistoryIndex(flatPanel)) ==
                      "添加圆环",
              "圆环 uses the bottom-left 顶点数 HUD with a live wire preview; Enter confirms 4 and creates a square wire loop with no faces");

        const int beforePlane = flatWs.SceneObjectCount(flatPanel);
        const bool planeMenuOk = chooseFlatChild(0);
        const int planeObject = flatWs.ActiveObjectId(flatPanel);
        check(planeMenuOk && !flatWs.ScenePrimitivePanelActive() &&
                  flatWs.SceneObjectCount(flatPanel) == beforePlane + 1 &&
                  flatWs.SceneObjectName(flatPanel, planeObject) == "平面" &&
                  flatWs.SceneObjectMesh(flatPanel, planeObject).polygons.size() == 1,
              "choosing 平面 creates the flat quad directly without a vertex-count panel");

        const bool cancelMenuOk = chooseFlatChild(1);
        const int beforeCancel = flatWs.SceneObjectCount(flatPanel);
        if (cancelMenuOk && flatWs.ScenePrimitivePanelActive()) {
            flatKeys({GLFW_KEY_ESCAPE});
        }
        check(cancelMenuOk && !flatWs.ScenePrimitivePanelActive() &&
                  flatWs.SceneObjectCount(flatPanel) == beforeCancel,
              "Esc closes the 顶点数 HUD without creating an object");

        // Ctrl+Alt+N (the object chooser opened from the Outliner shortcut):
        // 平面 is a category like 光源 / 形状 and must open its own flyout.
        flatHover(flatViewX, flatViewY);
        flatChord({GLFW_KEY_N}, true, true);
        const bool hotkeyChooser = flatWs.ActionMenuOpen() &&
                                   flatWs.ActionMenuLabelAt(4) == "平面";
        if (hotkeyChooser) {
            flatHover(flatWs.ActionMenuItemRect(4).center().x,
                      flatWs.ActionMenuItemRect(4).center().y);
        }
        const bool hotkeyFlatSubmenu =
            hotkeyChooser && flatWs.ActionSubmenuOpen() &&
            flatWs.ActionSubmenuLabelAt(0) == "平面" &&
            flatWs.ActionSubmenuLabelAt(1) == "圆形" &&
            flatWs.ActionSubmenuLabelAt(2) == "圆环" &&
            flatWs.ActionSubmenuLabelAt(3).empty() && !flatWs.ActionChildMenuOpen();
        const int beforeHotkeyCircle = flatWs.SceneObjectCount(flatPanel);
        if (hotkeyFlatSubmenu) {
            flatClick(flatWs.ActionSubmenuItemRect(1).center().x,
                      flatWs.ActionSubmenuItemRect(1).center().y);
        }
        const bool hotkeyCirclePanel = flatWs.ScenePrimitivePanelActive() &&
                                       flatWs.ScenePrimitivePanelKind() == 9;
        if (hotkeyCirclePanel) {
            flatKeys({GLFW_KEY_ESCAPE});
        }
        check(hotkeyChooser && hotkeyFlatSubmenu && hotkeyCirclePanel &&
                  !flatWs.ScenePrimitivePanelActive() &&
                  flatWs.SceneObjectCount(flatPanel) == beforeHotkeyCircle,
              "Ctrl+Alt+N 的平面分类 opened 平面 / 圆形 / 圆环; choosing 圆形 opens the 顶点数 panel");

        flatHover(flatViewX, flatViewY);
        flatChord({GLFW_KEY_N}, true, true);
        if (flatWs.ActionMenuOpen()) {
            flatHover(flatWs.ActionMenuItemRect(4).center().x,
                      flatWs.ActionMenuItemRect(4).center().y);
        }
        const bool hotkeyRingSubmenu = flatWs.ActionSubmenuOpen() &&
                                       flatWs.ActionSubmenuLabelAt(2) == "圆环";
        if (hotkeyRingSubmenu) {
            flatClick(flatWs.ActionSubmenuItemRect(2).center().x,
                      flatWs.ActionSubmenuItemRect(2).center().y);
        }
        const bool hotkeyRingPanel = flatWs.ScenePrimitivePanelActive() &&
                                     flatWs.ScenePrimitivePanelKind() == 10;
        if (hotkeyRingPanel) {
            flatKeys({GLFW_KEY_ESCAPE});
        }
        check(hotkeyRingSubmenu && hotkeyRingPanel && !flatWs.ScenePrimitivePanelActive(),
              "Ctrl+Alt+N 的平面分类 choosing 圆环 opens its bottom-left 顶点数 panel");

        const int beforeHotkeyPlane = flatWs.SceneObjectCount(flatPanel);
        flatHover(flatViewX, flatViewY);
        flatChord({GLFW_KEY_N}, true, true);
        if (flatWs.ActionMenuOpen()) {
            flatHover(flatWs.ActionMenuItemRect(4).center().x,
                      flatWs.ActionMenuItemRect(4).center().y);
        }
        const bool hotkeyPlaneSubmenu = flatWs.ActionSubmenuOpen() &&
                                        flatWs.ActionSubmenuLabelAt(0) == "平面";
        if (hotkeyPlaneSubmenu) {
            flatClick(flatWs.ActionSubmenuItemRect(0).center().x,
                      flatWs.ActionSubmenuItemRect(0).center().y);
        }
        const int hotkeyPlaneObject = flatWs.ActiveObjectId(flatPanel);
        check(hotkeyPlaneSubmenu && !flatWs.ScenePrimitivePanelActive() &&
                  flatWs.SceneObjectCount(flatPanel) == beforeHotkeyPlane + 1 &&
                  hotkeyPlaneObject >= 0 &&
                  flatWs.SceneObjectMesh(flatPanel, hotkeyPlaneObject).polygons.size() == 1 &&
                  flatWs.SceneObjectMesh(flatPanel, hotkeyPlaneObject).vertices.size() == 4,
              "Ctrl+Alt+N 的平面分类 choosing 平面 creates the flat quad directly");
    }

    if (fontOk) {
        // A wire-only 圆环 can be picked by its lines and edited by its
        // vertices / edges in Edit Mode; Face select has nothing to pick.
        const std::filesystem::path wireUiScene = workRoot / L"flat-ring-wire-ui.iscene";
        {
            SceneDocument ringDoc;
            (void)ringDoc.AddRingObject(ringDoc.RootCollection(), 16);
            (void)ringDoc.SaveToFile(wireUiScene);
        }
        EditorWorkspace wireWs(fonts, workRoot);
        wireWs.SetViewport(1280.0f, 800.0f, 1.0f);
        wireWs.SetTheme(MakeTheme(true));
        const int wirePanel = wireWs.OpenSceneEditor(wireUiScene);
        UiInput wireIdle;
        wireIdle.time = 5200.0;
        wireIdle.mouseX = 640.0f;
        wireIdle.mouseY = 400.0f;
        (void)wireWs.Update(wireIdle);
        double wireTime = 5200.0;
        const auto wireAdvance = [&]() {
            wireTime += 0.05;
            return wireTime;
        };
        const auto wireClick = [&](float x, float y) {
            UiInput down;
            down.time = wireAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)wireWs.Update(down);
            UiInput up = down;
            up.time = wireAdvance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)wireWs.Update(up);
            wireIdle.mouseX = x;
            wireIdle.mouseY = y;
        };
        int wireRing = -1;
        for (int row = 0; row < wireWs.OutlinerRowCount(wirePanel); ++row) {
            if (!wireWs.OutlinerRowIsCollection(wirePanel, row) &&
                wireWs.OutlinerRowName(wirePanel, row) == "圆环") {
                wireRing = wireWs.OutlinerRowId(wirePanel, row);
                break;
            }
        }
        const Rect wireBody = wireWs.SceneMeshViewportRect(wirePanel);
        wireClick(wireBody.x + 24.0f, wireBody.y + 24.0f);
        const bool wireDeselected = wireWs.ActiveObjectId(wirePanel) == -1;
        Vec2 wireVertex{};
        const bool wireLocated =
            wireRing >= 0 &&
            wireWs.SceneMeshVertexScreenPosition(wirePanel, wireRing, 0, wireVertex);
        if (wireLocated) {
            wireClick(wireVertex.x, wireVertex.y);
        }
        check(wireLocated && wireDeselected && wireWs.ActiveObjectId(wirePanel) == wireRing &&
                  wireWs.SceneMeshEditSelectedCount(wirePanel) == 0,
              "the wire-only 圆环 is picked by clicking one of its lines, not by a pivot marker");
        if (wireLocated) {
            UiInput tab;
            tab.time = wireAdvance();
            tab.mouseX = wireIdle.mouseX;
            tab.mouseY = wireIdle.mouseY;
            tab.keys = {GLFW_KEY_TAB};
            (void)wireWs.Update(tab);
        }
        const bool wireEditMode =
            wireLocated && wireWs.SceneEditModeActive(wirePanel) &&
            wireWs.ActiveObjectId(wirePanel) == wireRing;
        if (wireEditMode) {
            wireClick(wireVertex.x, wireVertex.y);
        }
        check(wireEditMode && wireWs.SceneMeshEditSelectedCount(wirePanel) == 1 &&
                  wireWs.SceneMeshEditSelectedVertexCount(wirePanel) == 1,
              "Tab enters Edit Mode on the wire-only 圆环 and its vertex can be selected");
        if (wireEditMode) {
            UiInput faceMode;
            faceMode.time = wireAdvance();
            faceMode.mouseX = wireIdle.mouseX;
            faceMode.mouseY = wireIdle.mouseY;
            faceMode.keys = {GLFW_KEY_3};
            (void)wireWs.Update(faceMode);
            wireClick(wireVertex.x, wireVertex.y);
        }
        check(wireEditMode &&
                  wireWs.SceneMeshEditSelectionMode(wirePanel) == SceneMeshSelectMode::Face &&
                  wireWs.SceneMeshEditSelectedCount(wirePanel) == 0,
              "the wire-only 圆环 has no face to select even in Face select mode");
    }
