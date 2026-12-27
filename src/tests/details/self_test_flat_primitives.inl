// Flat primitive category: plane, circle and ring geometry, the vertex-count
// creation panel, and serialization of the new shape kinds.
    {
        SceneDocument flatDoc;
        const int rootCollection = flatDoc.RootCollection();
        const int planeId = flatDoc.AddPlaneObject(rootCollection);
        const int squareId = flatDoc.AddCircleObject(rootCollection, 4);
        const int ringId = flatDoc.AddRingObject(rootCollection, 4);
        const SceneObject* planeObject = flatDoc.FindObject(planeId);
        const SceneObject* squareObject = flatDoc.FindObject(squareId);
        const SceneObject* ringObject = flatDoc.FindObject(ringId);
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
            ringObject->name == "圆环" && ringObject->mesh->vertices.size() == 8 &&
            ringObject->mesh->polygons.size() == 4 &&
            ringObject->mesh->polygons[0].size() == 4 &&
            ringObject->meshRenderers.size() == 1 &&
            ringObject->meshRenderers[0].faces.size() == 4;
        check(planeOk && squareOk && axisAlignedSquare && ringOk,
              "平面 / 圆形 / 圆环 create editable flat meshes; four vertices give a square and a four-quad ring");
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
        check(flatSaved && flatLoadedOk && loadedPlane && loadedSquare && loadedRing &&
                  loadedPlane->shapeKind == SceneShapeKind::Plane &&
                  loadedSquare->shapeKind == SceneShapeKind::Circle &&
                  loadedRing->shapeKind == SceneShapeKind::Ring &&
                  loadedSquare->mesh && loadedSquare->mesh->vertices.size() == 4 &&
                  loadedRing->mesh && loadedRing->mesh->polygons.size() == 4,
              "the new plane / circle / ring shape types and their meshes survive a save and reload");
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
        const Rect flatPanelRect = flatWs.PanelRect(flatPanel);
        const float flatViewX = flatPanelRect.x + flatPanelRect.w * 0.3f;
        const float flatViewY = flatPanelRect.y + 260.0f;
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

        const bool circleMenuOk = chooseFlatChild(1);
        const bool circlePanelOpened = flatWs.ScenePrimitivePanelActive() &&
                                       flatWs.ScenePrimitivePanelKind() == 9 &&
                                       flatWs.ScenePrimitivePanelVertexCount() == 32;
        if (circlePanelOpened) {
            flatClick(flatWs.ScenePrimitivePanelFieldRect().center().x,
                      flatWs.ScenePrimitivePanelFieldRect().center().y);
            flatKeys({GLFW_KEY_BACKSPACE, GLFW_KEY_4});
        }
        const bool circleTyped = flatWs.ScenePrimitivePanelVertexText() == "4";
        if (circlePanelOpened) {
            flatIdle.mouseX = flatWs.ScenePrimitivePanelConfirmRect().center().x;
            flatIdle.mouseY = flatWs.ScenePrimitivePanelConfirmRect().center().y;
            flatClick(flatIdle.mouseX, flatIdle.mouseY);
        }
        const int circleObject =
            flatWs.SceneObjectCount(flatPanel) > 0 ? flatWs.ActiveObjectId(flatPanel) : -1;
        const SceneMesh circleMesh =
            circleObject >= 0 ? flatWs.SceneObjectMesh(flatPanel, circleObject) : SceneMesh{};
        check(circleMenuOk && circlePanelOpened && circleTyped &&
                  !flatWs.ScenePrimitivePanelActive() && circleObject >= 0 &&
                  flatWs.SceneObjectName(flatPanel, circleObject) == "圆形" &&
                  circleMesh.vertices.size() == 4 && circleMesh.polygons.size() == 1 &&
                  circleMesh.polygons[0].size() == 4 &&
                  flatWs.SceneHistoryLabelAt(flatPanel,
                                             flatWs.SceneHistoryIndex(flatPanel)) ==
                      "添加圆形",
              "平面 category opens the 顶点数 panel for 圆形; typing 4 and pressing 创建 adds a square and records 添加圆形");

        const bool ringMenuOk = chooseFlatChild(2);
        const bool ringPanelOpened = flatWs.ScenePrimitivePanelActive() &&
                                     flatWs.ScenePrimitivePanelKind() == 10;
        if (ringPanelOpened) {
            flatKeys({GLFW_KEY_4});
            flatIdle.mouseX = flatWs.ScenePrimitivePanelConfirmRect().center().x;
            flatIdle.mouseY = flatWs.ScenePrimitivePanelConfirmRect().center().y;
            flatClick(flatIdle.mouseX, flatIdle.mouseY);
        }
        const int ringObject =
            flatWs.SceneObjectCount(flatPanel) > 1 ? flatWs.ActiveObjectId(flatPanel) : -1;
        const SceneMesh ringMesh =
            ringObject >= 0 ? flatWs.SceneObjectMesh(flatPanel, ringObject) : SceneMesh{};
        check(ringMenuOk && ringPanelOpened && ringObject >= 0 &&
                  flatWs.SceneObjectName(flatPanel, ringObject) == "圆环" &&
                  ringMesh.vertices.size() == 8 && ringMesh.polygons.size() == 4 &&
                  flatWs.SceneHistoryLabelAt(flatPanel,
                                             flatWs.SceneHistoryIndex(flatPanel)) ==
                      "添加圆环",
              "圆环 uses the same 顶点数 panel; confirming 4 creates a square ring with four quads");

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
            flatClick(flatWs.ScenePrimitivePanelCancelRect().center().x,
                      flatWs.ScenePrimitivePanelCancelRect().center().y);
        }
        check(cancelMenuOk && !flatWs.ScenePrimitivePanelActive() &&
                  flatWs.SceneObjectCount(flatPanel) == beforeCancel,
              "取消 closes the 顶点数 panel without creating an object");
    }
