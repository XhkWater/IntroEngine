// Subdivide operations, live cut count, ownership, UVs, and shortcuts.
    // -------------------------------------------------------------------
    // Edit Mode Subdivide (D / button below Extrude): face, edge and vertex
    // modes, live cut count, selection ownership, UV / renderer inheritance,
    // cancel / apply / undo and the customizable shortcut.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path subdivideScene = workRoot / L"subdivide-tool.iscene";
        SceneDocument subdivideDoc;
        const int subdivideCube = subdivideDoc.AddCubeObject(subdivideDoc.RootCollection());
        bool subdivideSceneSaved = false;
        if (SceneObject* cube = subdivideDoc.FindObject(subdivideCube);
            cube && cube->mesh.has_value() && !cube->meshRenderers.empty()) {
            SceneMeshRenderer topRenderer = cube->meshRenderers.front();
            topRenderer.id = "顶部";
            topRenderer.faces = {1};
            cube->meshRenderers.front().faces = {0, 2, 3, 4, 5};
            cube->meshRenderers.push_back(std::move(topRenderer));
            subdivideSceneSaved = subdivideDoc.SaveToFile(subdivideScene);
        }
        check(subdivideSceneSaved,
              "subdivide test: cube scene has separate top-face and body Mesh Renderers");

        ShortcutManager subdivideShortcuts;
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        ws.SetShortcuts(&subdivideShortcuts);
        const int panel = ws.OpenSceneEditor(subdivideScene);
        UiInput idle;
        idle.time = 1700.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        double time = 1700.0;
        const auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        const auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        const auto clickAt = [&](float x, float y, bool shift = false) {
            moveTo(x, y);
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.shift = shift;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        const auto sendKeys = [&](std::vector<int> keys, bool ctrl = false,
                                  bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        const auto clickOutliner = [&](const std::string& name) {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) &&
                    ws.OutlinerRowName(panel, i) == name) {
                    const Rect row = ws.OutlinerRowRect(panel, i);
                    clickAt(row.center().x, row.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickOutliner("正方体"),
              "subdivide test: cube selected from the outliner");
        const int cubeId = ws.ActiveObjectId(panel);
        const Rect panelRect = ws.PanelRect(panel);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel),
              "subdivide test: Tab enters Edit Mode");
        const Rect extrudeButton = ws.SceneEditExtrudeButtonRect(panel);
        const Rect subdivideButton = ws.SceneEditSubdivideButtonRect(panel);
        check(subdivideButton.w > 1.0f && subdivideButton.h > 1.0f &&
                  std::fabs(subdivideButton.x - extrudeButton.x) < 0.01f &&
                  std::fabs(subdivideButton.w - extrudeButton.w) < 0.01f &&
                  std::fabs(subdivideButton.h - extrudeButton.h) < 0.01f &&
                  subdivideButton.y >= extrudeButton.bottom() + 5.0f,
              "细分 sits directly below 挤出 in the Edit Mode tool column with the same compact size");
        sendKeys({GLFW_KEY_3});
        Vec2 topFace{};
        const bool topLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topLocated) {
            clickAt(topFace.x, topFace.y);
        }
        check(topLocated && ws.SceneMeshEditSelectedCount(panel) == 1,
              "subdivide test: the cube's top face is selected");
        const SceneMesh baseMesh = ws.SceneObjectMesh(panel, cubeId);
        const int baseHistory = ws.SceneHistoryIndex(panel);

        // ---- Face mode: bottom numeric bar, cancel and apply ----------------
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_D});
        SceneMesh preview1 = ws.SceneObjectMesh(panel, cubeId);
        const Rect viewport = ws.SceneMeshViewportRect(panel);
        Rect bar = ws.SceneSubdivideBarRect();
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 1 &&
                  ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneSubdivideNumericField().empty() &&
                  preview1.vertices.size() == 13 && preview1.polygons.size() == 9 &&
                  ws.SceneMeshEditSelectedCount(panel) == 4 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 4 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 5 &&
                  ws.SceneHistoryIndex(panel) == baseHistory && ws.SceneDirty(panel),
              "D previews a one-cut face subdivide: 13 vertices, 9 polygons, four selected top quads, inherited renderers and no history entry yet");
        check(bar.w > 1.0f && bar.h > 1.0f && bar.x >= viewport.x &&
                  bar.right() <= viewport.right() + 0.01f && bar.y >= viewport.y &&
                  bar.bottom() <= viewport.bottom() + 0.01f &&
                  bar.y > viewport.y + viewport.h * 0.7f &&
                  SceneMeshHasValidUVs(preview1),
              "the Subdivide cut count lives in a compact bar along the bottom of the viewport, like the G/R/S numeric HUD, with no floating operator panel");
        sendKeys({GLFW_KEY_UP});
        SceneMesh preview2 = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneSubdivideCuts() == 2 && ws.SceneSubdivideTypedCuts().empty() &&
                  preview2.vertices.size() == 20 && preview2.polygons.size() == 14 &&
                  ws.SceneMeshEditSelectedCount(panel) == 9 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 9 &&
                  SceneMeshHasValidUVs(preview2),
              "raising 切割次数 to 2 live-previews a 3x3 top grid (20 vertices, 14 polygons, 9 selected quads)");
        sendKeys({GLFW_KEY_DOWN});
        check(ws.SceneSubdivideCuts() == 1 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 13,
              "the Down key steps the live cut count back down");
        // Multi-digit cut counts are typed as one number (no ten-cut ceiling),
        // and Backspace edits that number instead of resetting the preview.
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideCuts() == 1 && ws.SceneSubdivideTypedCuts() == "1" &&
                  ws.SceneSubdivideNumericField() == "[1|]" &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 13,
              "D then 1, 2, Backspace edits the cut number in the bottom bar: 12 becomes 1 and rebuilds its preview");
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 1 &&
                  ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneSubdivideNumericField().empty(),
              "Backspace at the start of an empty cut-number field leaves the live preview active");
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_2});
        const SceneMesh preview12 = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneSubdivideCuts() == 12 && ws.SceneSubdivideTypedCuts() == "12" &&
                  ws.SceneSubdivideNumericField() == "[12|]" &&
                  preview12.vertices.size() == 200 && preview12.polygons.size() == 174 &&
                  ws.SceneMeshEditSelectedCount(panel) == 169 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 169 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 5,
              "typing 12 after D appends both digits in the bottom bar, previews a 13x13 top grid without a ten-cut cap, and shows [12|]");
        sendKeys({GLFW_KEY_BACKSPACE});
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideCuts() == 1 && ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 13,
              "backspacing the multi-digit cut count returns to one cut without cancelling the operator");
        // Left / Right / Home / End / Delete edit the digits at the caret, just
        // like the G / R / S numeric field; the preview follows every edit.
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_LEFT});
        sendKeys({GLFW_KEY_1});
        check(ws.SceneSubdivideCuts() == 12 && ws.SceneSubdivideTypedCuts() == "12" &&
                  ws.SceneSubdivideNumericCursor() == 1 &&
                  ws.SceneSubdivideNumericField() == "[1|2]",
              "Left moves the caret into the typed count and the next digit is inserted there (12 becomes 1|2)");
        sendKeys({GLFW_KEY_HOME});
        sendKeys({GLFW_KEY_DELETE});
        check(ws.SceneSubdivideCuts() == 2 && ws.SceneSubdivideTypedCuts() == "2" &&
                  ws.SceneSubdivideNumericCursor() == 0 &&
                  ws.SceneSubdivideNumericField() == "[|2]",
              "Home + Delete removes the digit after the caret and previews the remaining two-cut grid");
        sendKeys({GLFW_KEY_END});
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 2 &&
                  ws.SceneSubdivideTypedCuts().empty() &&
                  ws.SceneSubdivideNumericField().empty(),
              "deleting the last typed digit leaves the live preview at its last valid count");
        // The wheel over the edit viewport also steps the cut count.
        UiInput wheel;
        wheel.time = advance();
        wheel.mouseX = topFace.x;
        wheel.mouseY = topFace.y;
        wheel.scrollY = 1.0f;
        (void)ws.Update(wheel);
        check(ws.SceneSubdivideCuts() == 3 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 29,
              "the mouse wheel over the viewport raises the live cut count without opening a panel");
        sendKeys({GLFW_KEY_DOWN});
        check(ws.SceneSubdivideCuts() == 2, "Down steps the count back to two cuts");
        sendKeys({GLFW_KEY_ESCAPE});
        SceneMesh cancelled = ws.SceneObjectMesh(panel, cubeId);
        check(!ws.SceneSubdivideActive() && cancelled.vertices.size() == 8 &&
                  cancelled.polygons.size() == 6 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces ==
                      std::vector<uint32_t>({1}) &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 2, 3, 4, 5}) &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneHistoryIndex(panel) == baseHistory && !ws.SceneDirty(panel) &&
                  ws.SceneSubdivideBarRect().w <= 0.0f,
              "Esc cancels Subdivide, hides the bottom bar and restores the mesh, renderer face lists, selection, history and clean state exactly");
        sendKeys({GLFW_KEY_D});
        check(ws.SceneSubdivideActive() && ws.SceneSubdivideCuts() == 2,
              "reopening Subdivide remembers the last chosen cut count");
        // A plain left click inside the viewport confirms the modal operator,
        // exactly like the G/R/S HUD; no floating Apply button is needed.
        clickAt(topFace.x, topFace.y);
        SceneMesh committed = ws.SceneObjectMesh(panel, cubeId);
        check(!ws.SceneSubdivideActive() && committed.vertices.size() == 20 &&
                  committed.polygons.size() == 14 &&
                  ws.SceneMeshEditSelectedCount(panel) == 9 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.size() == 9 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 5 &&
                  ws.SceneHistoryIndex(panel) == baseHistory + 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "细分 2 刀" &&
                  SceneMeshHasValidUVs(committed),
              "a viewport click commits the selected cut count as one 细分 2 刀 history entry and keeps top-face material ownership");
        check(SceneMeshBoundaryEdgeCount(committed) == 0 &&
                  committed.polygons[1].size() == 4 &&
                  committed.polygons[10].size() == 6,
              "full quads become quads while adjacent unselected side faces stay watertight as n-gons");
        check(ws.UndoSceneHistory(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6 &&
                  ws.RedoSceneHistory(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 20,
              "the committed subdivide can be undone and redone like any other scene edit");

        // ---- Edge mode: one border edge becomes a pentagon boundary ---------
        EditorWorkspace edgeWs(fonts, workRoot);
        edgeWs.SetViewport(1280.0f, 800.0f, 1.0f);
        edgeWs.SetTheme(MakeTheme(true));
        ShortcutManager edgeShortcuts;
        edgeWs.SetShortcuts(&edgeShortcuts);
        const int edgePanel = edgeWs.OpenSceneEditor(subdivideScene);
        UiInput edgeIdle;
        edgeIdle.time = 1800.0;
        edgeIdle.mouseX = 640.0f;
        edgeIdle.mouseY = 400.0f;
        (void)edgeWs.Update(edgeIdle);
        double edgeTime = 1800.0;
        const auto edgeMove = [&](float x, float y) {
            UiInput hover;
            hover.time = edgeTime += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)edgeWs.Update(hover);
        };
        const auto edgeClick = [&](float x, float y) {
            edgeMove(x, y);
            UiInput down;
            down.time = edgeTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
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
        const auto edgeKeys = [&](std::vector<int> keys, bool alt = false) {
            UiInput in;
            in.time = edgeTime += 0.05;
            in.mouseX = edgeIdle.mouseX;
            in.mouseY = edgeIdle.mouseY;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)edgeWs.Update(in);
        };
        for (int i = 0; i < edgeWs.OutlinerRowCount(edgePanel); ++i) {
            if (!edgeWs.OutlinerRowIsCollection(edgePanel, i) &&
                edgeWs.OutlinerRowName(edgePanel, i) == "正方体") {
                const Rect row = edgeWs.OutlinerRowRect(edgePanel, i);
                edgeClick(row.center().x, row.center().y);
                break;
            }
        }
        const int edgeCube = edgeWs.ActiveObjectId(edgePanel);
        const Rect edgePanelRect = edgeWs.PanelRect(edgePanel);
        edgeMove(edgePanelRect.x + edgePanelRect.w * 0.27f, edgePanelRect.y + 280.0f);
        edgeKeys({GLFW_KEY_TAB});
        edgeKeys({GLFW_KEY_2});
        edgeKeys({GLFW_KEY_A}, true);
        const std::vector<SceneMeshEdge> baseEdges = SceneMeshEdges(baseMesh);
        int topEdgeIndex = -1;
        for (size_t i = 0; i < baseEdges.size(); ++i) {
            if ((baseEdges[i].a == 4 && baseEdges[i].b == 5) ||
                (baseEdges[i].a == 5 && baseEdges[i].b == 4)) {
                topEdgeIndex = static_cast<int>(i);
                break;
            }
        }
        Vec2 topEdgePos{};
        const bool topEdgeLocated =
            topEdgeIndex >= 0 &&
            edgeWs.SceneMeshElementScreenPosition(edgePanel, SceneMeshSelectMode::Edge,
                                                  topEdgeIndex, topEdgePos);
        if (topEdgeLocated) {
            edgeClick(topEdgePos.x, topEdgePos.y);
        }
        const int edgeBaseHistory = edgeWs.SceneHistoryIndex(edgePanel);
        check(topEdgeLocated && edgeWs.SceneMeshEditSelectedCount(edgePanel) == 1 &&
                  edgeWs.SceneMeshEditSelectionMode(edgePanel) == SceneMeshSelectMode::Edge,
              "edge test: one top border edge is selected in Edge select");
        edgeMove(topEdgePos.x, topEdgePos.y);
        edgeKeys({GLFW_KEY_D});
        check(edgeWs.SceneSubdivideActive() && edgeWs.SceneSubdivideCuts() == 1 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 9 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).polygons.size() == 6 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 2 &&
                  edgeWs.SceneHistoryIndex(edgePanel) == edgeBaseHistory,
              "D in Edge select splits the selected border edge and keeps both new segments selected");
        edgeKeys({GLFW_KEY_UP});
        check(edgeWs.SceneSubdivideCuts() == 2 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 10 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 3,
              "a two-cut edge preview adds two vertices and three selected segments, reshaping the adjacent faces as n-gons");
        edgeKeys({GLFW_KEY_ESCAPE});
        check(!edgeWs.SceneSubdivideActive() &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 8 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 1 &&
                  edgeWs.SceneHistoryIndex(edgePanel) == edgeBaseHistory,
              "cancelling the edge preview restores the original edge selection and topology");
        edgeKeys({GLFW_KEY_D});
        edgeKeys({GLFW_KEY_DOWN});
        edgeKeys({GLFW_KEY_ENTER});
        check(edgeWs.SceneObjectMesh(edgePanel, edgeCube).vertices.size() == 9 &&
                  edgeWs.SceneObjectMesh(edgePanel, edgeCube).polygons.size() == 6 &&
                  edgeWs.SceneMeshEditSelectedCount(edgePanel) == 2 &&
                  edgeWs.SceneHistoryLabelAt(edgePanel,
                                             edgeWs.SceneHistoryIndex(edgePanel)) == "细分" &&
                  edgeWs.SceneObjectMeshRendererAt(edgePanel, edgeCube, 1).faces ==
                      std::vector<uint32_t>({1}) &&
                  SceneMeshHasValidUVs(edgeWs.SceneObjectMesh(edgePanel, edgeCube)),
              "Enter commits a one-cut edge subdivide, keeping the adjacent top/side ownership and valid UVs");

        // ---- Vertex mode: two selected endpoints, then the whole mesh --------
        EditorWorkspace vertexWs(fonts, workRoot);
        vertexWs.SetViewport(1280.0f, 800.0f, 1.0f);
        vertexWs.SetTheme(MakeTheme(true));
        ShortcutManager vertexShortcuts;
        vertexWs.SetShortcuts(&vertexShortcuts);
        const int vertexPanel = vertexWs.OpenSceneEditor(subdivideScene);
        UiInput vertexIdle;
        vertexIdle.time = 1900.0;
        vertexIdle.mouseX = 640.0f;
        vertexIdle.mouseY = 400.0f;
        (void)vertexWs.Update(vertexIdle);
        double vertexTime = 1900.0;
        const auto vertexMove = [&](float x, float y) {
            UiInput hover;
            hover.time = vertexTime += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)vertexWs.Update(hover);
        };
        const auto vertexClick = [&](float x, float y, bool shift = false) {
            vertexMove(x, y);
            UiInput down;
            down.time = vertexTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.shift = shift;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)vertexWs.Update(down);
            UiInput up = down;
            up.time = vertexTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)vertexWs.Update(up);
        };
        const auto vertexKeys = [&](std::vector<int> keys, bool alt = false) {
            UiInput in;
            in.time = vertexTime += 0.05;
            in.mouseX = vertexIdle.mouseX;
            in.mouseY = vertexIdle.mouseY;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)vertexWs.Update(in);
        };
        for (int i = 0; i < vertexWs.OutlinerRowCount(vertexPanel); ++i) {
            if (!vertexWs.OutlinerRowIsCollection(vertexPanel, i) &&
                vertexWs.OutlinerRowName(vertexPanel, i) == "正方体") {
                const Rect row = vertexWs.OutlinerRowRect(vertexPanel, i);
                vertexClick(row.center().x, row.center().y);
                break;
            }
        }
        const int vertexCube = vertexWs.ActiveObjectId(vertexPanel);
        const Rect vertexPanelRect = vertexWs.PanelRect(vertexPanel);
        vertexMove(vertexPanelRect.x + vertexPanelRect.w * 0.27f,
                   vertexPanelRect.y + 280.0f);
        vertexKeys({GLFW_KEY_TAB});
        vertexKeys({GLFW_KEY_1});
        vertexKeys({GLFW_KEY_A}, true);
        Vec2 vertex4{}, vertex5{};
        const bool verticesLocated =
            vertexWs.SceneMeshVertexScreenPosition(vertexPanel, vertexCube, 4, vertex4) &&
            vertexWs.SceneMeshVertexScreenPosition(vertexPanel, vertexCube, 5, vertex5);
        if (verticesLocated) {
            vertexClick(vertex4.x, vertex4.y);
        }
        const int vertexBaseHistory = vertexWs.SceneHistoryIndex(vertexPanel);
        vertexMove(vertexPanelRect.x + vertexPanelRect.w * 0.27f,
                   vertexPanelRect.y + 280.0f);
        vertexKeys({GLFW_KEY_D});
        check(verticesLocated && !vertexWs.SceneSubdivideActive() &&
                  vertexWs.SceneObjectMesh(vertexPanel, vertexCube).vertices.size() == 8 &&
                  vertexWs.SceneHistoryIndex(vertexPanel) == vertexBaseHistory,
              "Vertex select: D on a single selected vertex is a harmless no-op because no complete edge is selected");
        if (verticesLocated) {
            vertexClick(vertex5.x, vertex5.y, true);
        }
        vertexMove(vertex4.x, vertex4.y);
        vertexKeys({GLFW_KEY_D});
        check(vertexWs.SceneSubdivideActive() &&
                  vertexWs.SceneMeshEditSelectedCount(vertexPanel) == 3 &&
                  vertexWs.SceneObjectMesh(vertexPanel, vertexCube).vertices.size() == 9 &&
                  vertexWs.SceneObjectMesh(vertexPanel, vertexCube).polygons.size() == 6,
              "Vertex select: selecting both endpoints then D subdivides their edge and keeps originals plus the new vertex selected");
        vertexKeys({GLFW_KEY_ENTER});
        check(!vertexWs.SceneSubdivideActive() &&
                  vertexWs.SceneMeshEditSelectionMode(vertexPanel) ==
                      SceneMeshSelectMode::Vertex &&
                  vertexWs.SceneMeshEditSelectedCount(vertexPanel) == 3 &&
                  vertexWs.SceneHistoryLabelAt(vertexPanel,
                                               vertexWs.SceneHistoryIndex(vertexPanel)) ==
                      "细分",
              "Enter commits the vertex-mode subdivide with the new vertex still selected");
        vertexWs.UndoSceneHistory(vertexPanel);
        vertexKeys({GLFW_KEY_A});
        vertexKeys({GLFW_KEY_D});
        vertexKeys({GLFW_KEY_3});
        vertexKeys({GLFW_KEY_ENTER});
        SceneMesh fullGrid = vertexWs.SceneObjectMesh(vertexPanel, vertexCube);
        bool gridInsideCube = fullGrid.vertices.size() == 98;
        for (const Vec3& v : fullGrid.vertices) {
            gridInsideCube = gridInsideCube && v.x >= -0.5001f && v.x <= 0.5001f &&
                             v.y >= -0.5001f && v.y <= 0.5001f && v.z >= -0.5001f &&
                             v.z <= 0.5001f;
        }
        check(gridInsideCube && fullGrid.polygons.size() == 96 &&
                  vertexWs.SceneMeshEditSelectedCount(vertexPanel) == 44 &&
                  vertexWs.SceneObjectMeshRendererAt(vertexPanel, vertexCube, 0).faces.size() ==
                      80 &&
                  vertexWs.SceneObjectMeshRendererAt(vertexPanel, vertexCube, 1).faces.size() ==
                      16 &&
                  vertexWs.SceneHistoryLabelAt(vertexPanel,
                                               vertexWs.SceneHistoryIndex(vertexPanel)) ==
                      "细分 3 刀" &&
                  SceneMeshHasValidUVs(fullGrid),
              "Vertex select + A + D + 3 cuts turns the whole cube into a 4x4 grid per face (98 vertices, 96 quads, split 80/16 across the inherited renderers)");

        // ---- Custom shortcut: D is only the default, never hard-coded --------
        vertexKeys({GLFW_KEY_ESCAPE});
        KeyBinding f10;
        f10.key = GLFW_KEY_F10;
        vertexShortcuts.SetBinding(ShortcutAction::MeshEditSubdivide, f10);
        vertexMove(vertexPanelRect.x + vertexPanelRect.w * 0.27f,
                   vertexPanelRect.y + 280.0f);
        vertexKeys({GLFW_KEY_D});
        check(!vertexWs.SceneSubdivideActive(),
              "after rebinding 细分 away from D, the old D key no longer opens the operator panel");
        vertexKeys({GLFW_KEY_F10});
        check(vertexWs.SceneSubdivideActive(),
              "the custom 细分 shortcut (F10) opens the same Subdivide operator panel");
        vertexKeys({GLFW_KEY_ESCAPE});
        vertexShortcuts.ResetDefaults();
        vertexKeys({GLFW_KEY_D});
        check(vertexWs.SceneSubdivideActive(),
              "恢复默认 brings D back as the live 细分 shortcut");
        vertexKeys({GLFW_KEY_ESCAPE});

        // ---- Fully selected triangle and pentagon topologies ----------------
        const auto runShapeSubdivide = [&](const wchar_t* fileName, const SceneMesh& shape,
                                           int cuts, int expectedVertices,
                                           int expectedPolygons, int expectedQuads,
                                           int expectedBoundary,
                                           int pickedFace,
                                           const std::string& description) {
            const std::filesystem::path shapePath = workRoot / fileName;
            SceneDocument shapeDoc;
            const int shapeObject = shapeDoc.AddCubeObject(shapeDoc.RootCollection());
            bool shapeSaved = false;
            if (SceneObject* object = shapeDoc.FindObject(shapeObject);
                object && object->mesh.has_value() && !object->meshRenderers.empty()) {
                object->mesh = shape;
                object->meshRenderers.front().faces = {0};
                shapeSaved = shapeDoc.SaveToFile(shapePath);
            }
            EditorWorkspace shapeWs(fonts, workRoot);
            shapeWs.SetViewport(1280.0f, 800.0f, 1.0f);
            shapeWs.SetTheme(MakeTheme(true));
            ShortcutManager shapeShortcuts;
            shapeWs.SetShortcuts(&shapeShortcuts);
            const int shapePanel = shapeWs.OpenSceneEditor(shapePath);
            UiInput shapeIdle;
            shapeIdle.time = 2000.0;
            shapeIdle.mouseX = 640.0f;
            shapeIdle.mouseY = 400.0f;
            (void)shapeWs.Update(shapeIdle);
            double shapeTime = 2000.0;
            const auto shapeClick = [&](float x, float y) {
                UiInput down;
                down.time = shapeTime += 0.05;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)shapeWs.Update(down);
                UiInput up = down;
                up.time = shapeTime += 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)shapeWs.Update(up);
            };
            const auto shapeKeys = [&](std::vector<int> keys, bool alt = false) {
                UiInput in;
                in.time = shapeTime += 0.05;
                in.mouseX = shapeIdle.mouseX;
                in.mouseY = shapeIdle.mouseY;
                in.alt = alt;
                in.keys = std::move(keys);
                (void)shapeWs.Update(in);
            };
            for (int i = 0; i < shapeWs.OutlinerRowCount(shapePanel); ++i) {
                if (!shapeWs.OutlinerRowIsCollection(shapePanel, i) &&
                    shapeWs.OutlinerRowName(shapePanel, i) == "正方体") {
                    const Rect row = shapeWs.OutlinerRowRect(shapePanel, i);
                    shapeClick(row.center().x, row.center().y);
                    break;
                }
            }
            const int shapeId = shapeWs.ActiveObjectId(shapePanel);
            const Rect shapePanelRect = shapeWs.PanelRect(shapePanel);
            shapeIdle.mouseX = shapePanelRect.x + shapePanelRect.w * 0.30f;
            shapeIdle.mouseY = shapePanelRect.y + 300.0f;
            UiInput hover;
            hover.time = shapeTime += 0.05;
            hover.mouseX = shapeIdle.mouseX;
            hover.mouseY = shapeIdle.mouseY;
            (void)shapeWs.Update(hover);
            shapeKeys({GLFW_KEY_TAB});
            bool pickedLocated = true;
            if (pickedFace >= 0) {
                // Face mode: click just the requested face so its neighbours
                // stay unselected and must absorb the new boundary stations.
                shapeKeys({GLFW_KEY_3});
                Vec2 facePosition{};
                pickedLocated = shapeWs.SceneMeshElementScreenPosition(
                    shapePanel, SceneMeshSelectMode::Face, pickedFace, facePosition);
                if (pickedLocated) {
                    shapeClick(facePosition.x, facePosition.y);
                }
            } else {
                shapeKeys({GLFW_KEY_A});
            }
            shapeKeys({GLFW_KEY_D});
            if (cuts == 2) {
                shapeKeys({GLFW_KEY_2});
            }
            shapeKeys({GLFW_KEY_ENTER});
            const SceneMesh result = shapeWs.SceneObjectMesh(shapePanel, shapeId);
            int quads = 0;
            for (const auto& polygon : result.polygons) {
                quads += polygon.size() == 4 ? 1 : 0;
            }
            check(shapeSaved && pickedLocated && !shapeWs.SceneSubdivideActive() &&
                      shapeWs.SceneMeshEditSelectedCount(shapePanel) > 0 &&
                      static_cast<int>(result.vertices.size()) == expectedVertices &&
                      static_cast<int>(result.polygons.size()) == expectedPolygons &&
                      quads == expectedQuads &&
                      static_cast<int>(SceneMeshBoundaryEdgeCount(result)) == expectedBoundary &&
                      SceneMeshHasValidUVs(result) &&
                      shapeWs.SceneObjectMeshRendererAt(shapePanel, shapeId, 0).faces.size() ==
                          result.polygons.size() &&
                      shapeWs.SceneHistoryLabelAt(
                          shapePanel, shapeWs.SceneHistoryIndex(shapePanel)) ==
                          (cuts == 1 ? "细分" : "细分 2 刀"),
                  description);
            return result;
        };
        SceneMesh triangle;
        triangle.vertices = {{-0.5f, -0.5f, 0.0f}, {0.5f, -0.5f, 0.0f}, {0.0f, 0.5f, 0.0f}};
        triangle.polygons = {{0, 1, 2}};
        SceneMeshResetUVs(triangle);
        runShapeSubdivide(L"subdivide-triangle.iscene", triangle, 2, 10, 9, 0, 9, -1,
                          "a fully selected triangle subdivides into a 3x3 barycentric triangle grid (10 vertices, 9 faces, shared interior edges, 9 outer boundary segments and valid UVs)");
        SceneMesh pentagon;
        for (int i = 0; i < 5; ++i) {
            const float angle = 2.0f * kPi * static_cast<float>(i) / 5.0f;
            pentagon.vertices.push_back(
                {0.5f * std::cos(angle), 0.5f * std::sin(angle), 0.0f});
        }
        pentagon.polygons = {{0, 1, 2, 3, 4}};
        SceneMeshResetUVs(pentagon);
        runShapeSubdivide(L"subdivide-pentagon.iscene", pentagon, 1, 11, 5, 5, 10, -1,
                          "a fully selected pentagon fans out from its centre into five quads with shared radial edges, 10 outer boundary segments and valid UVs");

        // ---- A quad whose top edge already carries nine extra vertices -----
        // It is still a quad. Subdividing it must not treat the collinear
        // points as corners (the old centre fan produced overlapping slivers);
        // instead the denser top chain makes the sparse bottom chain conform,
        // giving 20 x 2 clean quads that reuse every old boundary vertex.
        SceneMesh collinearQuad;
        collinearQuad.vertices = {{0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f}};
        for (int i = 0; i < 9; ++i) {
            collinearQuad.vertices.push_back({1.8f - 0.2f * static_cast<float>(i), 2.0f, 0.0f});
        }
        collinearQuad.vertices.push_back({0.0f, 2.0f, 0.0f}); // vertex 12: top-left corner
        collinearQuad.polygons = {{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}};
        SceneMeshResetUVs(collinearQuad);
        runShapeSubdivide(L"subdivide-collinear-quad.iscene", collinearQuad, 1, 63, 40, 40,
                          44, -1,
                          "a quad with nine extra vertices on one edge still subdivides into a clean 20x2 quad grid (63 vertices, 40 quads, 44 outer boundary segments) instead of a sliver fan");

        // ---- Two neighbouring quads sharing an already-subdivided edge ------
        // Both are selected: each keeps its own 2 x 4 grid, the shared chain is
        // recognised as four segments, and the sparser outer chains grow so
        // the result is 16 conforming quads with a 16-segment outer boundary.
        SceneMesh sharedChainMesh;
        sharedChainMesh.vertices = {{0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
                                    {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
                                    {3.0f, 0.0f, 0.0f}, {3.0f, 2.0f, 0.0f},
                                    {2.0f, 1.0f, 0.0f}};
        sharedChainMesh.polygons = {{0, 1, 6, 2, 3}, {1, 4, 5, 2, 6}};
        SceneMeshResetUVs(sharedChainMesh);
        runShapeSubdivide(L"subdivide-shared-chain.iscene", sharedChainMesh, 1, 25, 16, 16,
                          16, -1,
                          "two selected quads sharing a pre-subdivided edge each become a conforming 2x4 quad grid (25 vertices, 16 quads, shared interior chain, no cracks)");

        // ---- Selected face grows an edge shared with an unselected neighbour -
        // Subdividing only the top face grows its bottom chain by 18 extra
        // stations. The unselected neighbour must absorb those same stations
        // into its polygon (23 corners) so the mesh never opens a T-junction.
        SceneMesh neighbourMesh = collinearQuad;
        const uint32_t neighbourBase =
            static_cast<uint32_t>(neighbourMesh.vertices.size());
        neighbourMesh.vertices.push_back({0.0f, -1.0f, 0.0f});
        neighbourMesh.vertices.push_back({2.0f, -1.0f, 0.0f});
        neighbourMesh.polygons.push_back({0u, neighbourBase, neighbourBase + 1u, 1u});
        SceneMeshResetUVs(neighbourMesh);
        const SceneMesh grownWithNeighbour = runShapeSubdivide(
            L"subdivide-collinear-neighbour.iscene", neighbourMesh, 1, 65, 41, 40, 27, 0,
            "subdividing only the pre-split face grows its shared edge into 20 segments and leaves the unselected neighbour watertight (65 vertices, 41 faces, 27 boundary edges)");
        int largestPolygon = 0;
        for (const auto& polygon : grownWithNeighbour.polygons) {
            largestPolygon = std::max(largestPolygon, static_cast<int>(polygon.size()));
        }
        check(grownWithNeighbour.polygons.size() == 41 && largestPolygon == 23,
              "the unselected neighbour absorbs all 19 new stations on the shared edge as one 23-corner polygon, so there is no T-junction or crack");
    }
