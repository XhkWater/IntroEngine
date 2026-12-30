// Extrude Region and customizable edit-mode shortcuts.
    // -------------------------------------------------------------------
    // Edit Mode Extrude Region (E / left-column button) and customizable
    // Edit Mode / transform / Material Mode shortcuts.
    // -------------------------------------------------------------------
    {
        ShortcutManager defaults;
        check(defaults.Display(ShortcutAction::MeshEditExtrude) == "E" &&
                  defaults.Display(ShortcutAction::MeshEditToggle) == "Tab" &&
                  defaults.Display(ShortcutAction::MeshEditSelectVertex) == "1" &&
                  defaults.Display(ShortcutAction::MeshEditSelectEdge) == "2" &&
                  defaults.Display(ShortcutAction::MeshEditSelectFace) == "3" &&
                  defaults.Display(ShortcutAction::MeshEditSelectAll) == "A" &&
                  defaults.Display(ShortcutAction::MeshEditDeselectAll) == "Alt+A" &&
                  defaults.Display(ShortcutAction::MeshEditInvertSelection) == "Alt+I" &&
                  defaults.Display(ShortcutAction::MeshEditSubdivide) == "D" &&
                  defaults.Display(ShortcutAction::MeshEditDelete) == "X" &&
                  defaults.Display(ShortcutAction::MeshEditDeleteAlt) == "Delete",
              "Edit Mode shortcuts default to Blender-style keys with E for 挤出 and D for 细分");
        check(defaults.Display(ShortcutAction::SceneGrab) == "G" &&
                  defaults.Display(ShortcutAction::SceneRotate) == "R" &&
                  defaults.Display(ShortcutAction::SceneScale) == "S" &&
                  defaults.Display(ShortcutAction::SceneAxisX) == "X" &&
                  defaults.Display(ShortcutAction::SceneAxisY) == "Y" &&
                  defaults.Display(ShortcutAction::SceneAxisZ) == "Z" &&
                  defaults.Display(ShortcutAction::SceneResetViewHome) == "Home" &&
                  defaults.Display(ShortcutAction::MaterialAssign1) == "1" &&
                  defaults.Display(ShortcutAction::MaterialAssign9) == "9",
              "G/R/S, axis locks, Home reset and material assignment keys are registered shortcuts");
        check(ShortcutActionCategory(ShortcutAction::MeshEditExtrude) ==
                      ShortcutCategory::MeshEdit &&
                  ShortcutActionCategory(ShortcutAction::SceneGrab) ==
                      ShortcutCategory::Scene &&
                  ShortcutActionCategory(ShortcutAction::MaterialAssign1) ==
                      ShortcutCategory::Material &&
                  std::string(ShortcutCategoryLabel(ShortcutCategory::MeshEdit)) ==
                      "编辑模式" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditExtrude)) ==
                      "挤出" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditSubdivide)) ==
                      "细分" &&
                  ShortcutActionCategory(ShortcutAction::MeshEditSubdivide) ==
                      ShortcutCategory::MeshEdit,
              "挤出 and 细分 are listed under the 编辑模式 shortcut category");
        check(!ShortcutCategoriesConflict(ShortcutCategory::Outliner,
                                          ShortcutCategory::MeshEdit) &&
                  !ShortcutCategoriesConflict(ShortcutCategory::MeshEdit,
                                              ShortcutCategory::Material) &&
                  ShortcutCategoriesConflict(ShortcutCategory::Scene,
                                             ShortcutCategory::MeshEdit) &&
                  ShortcutCategoriesConflict(ShortcutCategory::Editor,
                                             ShortcutCategory::MeshEdit),
              "shortcut conflicts respect context: Edit / Material / Outliner share keys, Scene and Editor conflict");
    }

    if (fontOk) {
        ShortcutManager settingsShortcuts;
        const std::filesystem::path settingsPath = workRoot / L"extrude-settings.json";
        SettingsPage settings(fonts, settingsShortcuts, settingsPath);
        settings.SetViewport(1000.0f, 2800.0f, 1.0f);
        settings.SetTheme(MakeTheme(true));
        settings.SetTab(SettingsPage::Tab::Shortcuts);
        UiInput idle;
        idle.time = 1.0;
        idle.mouseX = 500.0f;
        idle.mouseY = 1000.0f;
        (void)settings.Update(idle);
        DrawList draw;
        settings.Draw(draw);
        const Rect extrudeButton =
            settings.ShortcutBindingRect(ShortcutAction::MeshEditExtrude);
        check(settings.CategoryHeaderRect(ShortcutCategory::MeshEdit).w > 0.0f &&
                  settings.CategoryHeaderRect(ShortcutCategory::Material).w > 0.0f &&
                  extrudeButton.w > 1.0f && extrudeButton.h > 1.0f &&
                  settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "E" &&
                  settings.ShortcutBindingRect(ShortcutAction::MeshEditSubdivide).w > 1.0f &&
                  settings.ShortcutText(ShortcutAction::MeshEditSubdivide) == "D",
              "个性设置 lists the 编辑模式 section with customizable 挤出 (E) and 细分 (D) buttons");
        auto clickSettings = [](SettingsPage& target, float x, float y, double time) {
            UiInput down;
            down.time = time;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)target.Update(down);
            UiInput up = down;
            up.time = time + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };
        clickSettings(settings, extrudeButton.center().x, extrudeButton.center().y, 2.0);
        check(settings.CapturingAction() ==
                  static_cast<int>(ShortcutAction::MeshEditExtrude),
              "clicking the 挤出 shortcut button starts key capture");
        UiInput rebound;
        rebound.time = 2.1;
        rebound.keys = {GLFW_KEY_F6};
        (void)settings.Update(rebound);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "F6" &&
                  settings.CapturingAction() < 0,
              "capturing F6 rebinds 挤出");
        ShortcutManager persisted;
        check(persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::MeshEditExtrude) == "F6" &&
                  persisted.Display(ShortcutAction::MeshEditDelete) == "X" &&
                  persisted.Display(ShortcutAction::MaterialAssign9) == "9",
              "the custom 挤出 binding is persisted to shortcuts.json");
        clickSettings(settings, extrudeButton.center().x, extrudeButton.center().y, 2.2);
        UiInput conflict;
        conflict.time = 2.3;
        conflict.keys = {GLFW_KEY_G};
        (void)settings.Update(conflict);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "F6" &&
                  settings.CapturingAction() < 0,
              "binding 挤出 to G is rejected because G already moves geometry");
        const Rect restore = settings.RestoreDefaultsRect();
        clickSettings(settings, restore.center().x, restore.center().y, 2.4);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "E" &&
                  persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::MeshEditExtrude) == "E",
              "恢复默认 resets 挤出 back to E");
    }

    if (fontOk) {
        const std::filesystem::path extrudeScene = workRoot / L"extrude-tool.iscene";
        SceneDocument source;
        const int sourceCube = source.AddCubeObject(source.RootCollection());
        std::string componentError;
        (void)source.AddComponent(sourceCube, SceneComponentType::MeshRenderer,
                                  componentError);
        check(source.FindObject(sourceCube)->meshRenderers.size() == 2 &&
                  source.SaveToFile(extrudeScene),
              "the extrude test scene has two Mesh Renderers so material shortcuts can be checked");
        {
            SceneDocument wireDocument;
            const int wireCube = wireDocument.AddCubeObject(wireDocument.RootCollection());
            if (SceneObject* wireObject = wireDocument.FindObject(wireCube)) {
                const Vec3 created = wireObject->mesh->vertices[5];
                wireObject->mesh->vertices.push_back({created.x, created.y, created.z + 0.4f});
                wireObject->mesh->wireEdges.push_back({5, 8});
            }
            SceneDocument wireReloaded;
            const bool wireOk = wireReloaded.LoadFromJson(wireDocument.ToJson());
            const SceneObject* wireLoaded = wireReloaded.FindObject(wireCube);
            check(wireOk && wireLoaded && wireLoaded->mesh.has_value() &&
                      wireLoaded->mesh->polygons.size() == 6 &&
                      wireLoaded->mesh->vertices.size() == 9 &&
                      wireLoaded->mesh->wireEdges.size() == 1 &&
                      wireLoaded->mesh->wireEdges[0].a == 5 &&
                      wireLoaded->mesh->wireEdges[0].b == 8 &&
                      SceneMeshEdges(*wireLoaded->mesh).size() == 13,
                  "extruded wire edges are serialized to .iscene and restored together with polygon border edges");
        }
        ShortcutManager shortcuts;
        EditorWorkspace ws(fonts, workRoot);
        ws.SetShortcuts(&shortcuts);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(extrudeScene);
        UiInput idle;
        idle.time = 1100.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y, bool shift = false, bool ctrl = false) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                if (c >= '0' && c <= '9') {
                    in.keys.push_back(GLFW_KEY_0 + (c - '0'));
                } else if (c == '.') {
                    in.keys.push_back(GLFW_KEY_PERIOD);
                } else if (c == '-') {
                    in.keys.push_back(GLFW_KEY_MINUS);
                }
            }
            (void)ws.Update(in);
        };
        auto clickOutliner = [&](const std::string& name) {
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
        check(clickOutliner("正方体"), "extrude test: cube selected from the outliner");
        const int cubeId = ws.ActiveObjectId(panel);
        const std::string cubeName = ws.SceneObjectName(panel, cubeId);
        const Rect panelRect = ws.PanelRect(panel);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId,
              "extrude test: Tab enters Edit Mode");
        const Rect extrudeButton = ws.SceneEditExtrudeButtonRect(panel);
        const Rect objectModeSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        check(extrudeButton.w > 1.0f && extrudeButton.h > 1.0f &&
                  extrudeButton.w <= 56.5f && extrudeButton.h <= 50.5f &&
                  extrudeButton.w >= 48.0f && extrudeButton.h >= 42.0f &&
                  extrudeButton.x <= objectModeSegment.x + 1.0f &&
                  extrudeButton.y >= objectModeSegment.bottom() + 5.0f,
              "编辑模式 shows a compact 挤出 tool (56x50 logical pixels instead of the oversized 72x64 button) in a column on the left edge below the mode capsule");
        sendKeys({GLFW_KEY_3});
        Vec2 topFace{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace),
              "extrude test: the top cube face can be located");
        clickAt(topFace.x, topFace.y);
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face,
              "extrude test: the top quad is selected in Face select");
        const SceneMesh baseMesh = ws.SceneObjectMesh(panel, cubeId);
        const int historyBase = ws.SceneHistoryIndex(panel);

        // ---- E on a face: topology + live numeric extrude along +Z --------
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        SceneMesh started = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  started.vertices.size() == 12 && started.polygons.size() == 10 &&
                  ws.SceneDirty(panel),
              "E starts Extrude on the selected face: 12 vertices and 10 polygons (new top face + 4 walls)");
        check(started.polygons[1] == std::vector<uint32_t>({8, 9, 10, 11}) &&
                  started.polygons[6] == std::vector<uint32_t>({4, 5, 9, 8}) &&
                  started.polygons[7] == std::vector<uint32_t>({5, 6, 10, 9}) &&
                  started.polygons[8] == std::vector<uint32_t>({6, 7, 11, 10}) &&
                  started.polygons[9] == std::vector<uint32_t>({7, 4, 8, 11}) &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "extruding a cube face moves the face to new vertices, adds four outward-wound side quads and keeps only the new top selected");
        sendTyped("0.75");
        SceneMesh numeric = ws.SceneObjectMesh(panel, cubeId);
        bool numericOk = ws.SceneTransformModalNumericInput() &&
                         ws.SceneTransformModalNumericText() == "0.75" &&
                         numeric.vertices.size() == 12;
        for (size_t i = 4; i < 8 && numericOk; ++i) {
            numericOk = numeric.vertices[i].z == baseMesh.vertices[i].z &&
                        std::fabs(numeric.vertices[i + 4].x - baseMesh.vertices[i].x) < 0.0001f &&
                        std::fabs(numeric.vertices[i + 4].y - baseMesh.vertices[i].y) < 0.0001f &&
                        std::fabs(numeric.vertices[i + 4].z - (baseMesh.vertices[i].z + 0.75f)) <
                            0.0001f;
        }
        check(numericOk,
              "typing 0.75 extrudes the new top face 0.75 units along its +Z normal while the original ring stays put");
        {
            // The orange extrusion guide must be an opaque foreground overlay:
            // its triangles are emitted after the shaded surfaces, the
            // selected face tint and the selected orange wire, with a dark
            // casing underneath so it stays readable where it crosses a face.
            DrawList extrudeDraw;
            ws.Draw(extrudeDraw);
            const uint32_t guideColor = PackColor(Color{0xFF, 0x8C, 0x26, 255});
            const uint32_t casingColor = PackColor(Color{0x16, 0x12, 0x0E, 205});
            const uint32_t selectedWireColor = PackColor(Color{0xFF, 0x99, 0x2E, 255});
            const uint32_t selectedFillColor = PackColor(Color{0xFF, 0x99, 0x2E, 96});
            const std::vector<UiVertex>& vertices = extrudeDraw.Vertices();
            int guideTriangles = 0;
            int casingTriangles = 0;
            int selectedWireTriangles = 0;
            int selectedFillTriangles = 0;
            size_t firstGuideVertex = vertices.size();
            size_t lastCasingVertex = 0;
            size_t lastSelectedVertex = 0;
            double fillArea = 0.0;
            double fillCenterX = 0.0;
            double fillCenterY = 0.0;
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color == guideColor && b.color == guideColor &&
                    c.color == guideColor) {
                    ++guideTriangles;
                    firstGuideVertex = std::min(firstGuideVertex, i);
                } else if (a.color == casingColor && b.color == casingColor &&
                           c.color == casingColor) {
                    ++casingTriangles;
                    lastCasingVertex = std::max(lastCasingVertex, i + 3);
                } else if (a.color == selectedWireColor && b.color == selectedWireColor &&
                           c.color == selectedWireColor) {
                    ++selectedWireTriangles;
                    lastSelectedVertex = std::max(lastSelectedVertex, i + 3);
                } else if (a.color == selectedFillColor && b.color == selectedFillColor &&
                           c.color == selectedFillColor) {
                    ++selectedFillTriangles;
                    lastSelectedVertex = std::max(lastSelectedVertex, i + 3);
                    const double area = static_cast<double>(b.x - a.x) * (c.y - a.y) -
                                        static_cast<double>(c.x - a.x) * (b.y - a.y);
                    const double weight = std::fabs(area) * 0.5;
                    fillArea += weight;
                    fillCenterX += weight * static_cast<double>(a.x + b.x + c.x) / 3.0;
                    fillCenterY += weight * static_cast<double>(a.y + b.y + c.y) / 3.0;
                }
            }
            check(guideTriangles >= 4 && casingTriangles >= 4 &&
                      selectedWireTriangles > 0 && selectedFillTriangles > 0 &&
                      lastCasingVertex <= firstGuideVertex &&
                      firstGuideVertex >= lastSelectedVertex,
                  "the extrusion guide is an opaque orange overlay emitted after the selected face fill and wire (with its dark casing underneath), so it stays in front where it overlaps the cube faces");
            Vec2 movedTop{};
            const bool movedProjected =
                ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, movedTop);
            const double fillCentroidX = fillArea > 0.0 ? fillCenterX / fillArea : 0.0;
            const double fillCentroidY = fillArea > 0.0 ? fillCenterY / fillArea : 0.0;
            const double fillOffset =
                std::hypot(fillCentroidX - static_cast<double>(movedTop.x),
                           fillCentroidY - static_cast<double>(movedTop.y));
            const double movedDistance =
                std::hypot(static_cast<double>(movedTop.x - topFace.x),
                           static_cast<double>(movedTop.y - topFace.y));
            check(movedProjected && fillArea > 1.0 && movedDistance > 3.0 && fillOffset < 3.0,
                  "the cached depth-tested face fill follows the extruded top face to its new position instead of reusing stale geometry");
        }
        sendKeys({GLFW_KEY_ENTER});
        const SceneMeshRenderer rendererAfterExtrude =
            ws.SceneObjectMeshRendererAt(panel, cubeId, 0);
        check(!ws.SceneTransformModalActive() && ws.SceneEditModeActive(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBase + 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面" &&
                  rendererAfterExtrude.faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}),
              "Enter confirms the extrude, records 挤出面 and gives the wall faces to the extruded face's renderer");

        // ---- Esc cancels both the movement and the topology change --------
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && !ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 6 &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "Ctrl+Z undoes the whole extrude, restoring vertices, polygons, renderer ownership and the face selection");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 10 &&
                  ws.SceneDirty(panel),
              "Ctrl+Y redoes the extrude");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendKeys({GLFW_KEY_X});
        sendTyped("0.5");
        const SceneMesh axisPreview = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::X &&
                  std::fabs(axisPreview.vertices[8].x - (baseMesh.vertices[4].x + 0.5f)) <
                      0.0001f &&
                  std::fabs(axisPreview.vertices[8].z - baseMesh.vertices[4].z) < 0.0001f,
              "X after E locks extrusion to the world X axis instead of the face normal");
        sendKeys({GLFW_KEY_ESCAPE});
        const SceneMesh cancelled = ws.SceneObjectMesh(panel, cubeId);
        bool cancelExact = cancelled.vertices.size() == 8 && cancelled.polygons.size() == 6 &&
                           cancelled.wireEdges.empty();
        for (size_t i = 0; i < cancelled.vertices.size() && cancelExact; ++i) {
            cancelExact = cancelled.vertices[i].x == baseMesh.vertices[i].x &&
                          cancelled.vertices[i].y == baseMesh.vertices[i].y &&
                          cancelled.vertices[i].z == baseMesh.vertices[i].z;
        }
        check(!ws.SceneTransformModalActive() && cancelExact && !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBase &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5}),
              "Esc during an axis-locked extrude restores the exact original mesh, renderer lists and dirty state");

        // ---- Edge extrude: one selected polygon edge grows a quad ---------
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_A}, false, false, true);
        const SceneMesh edgeBase = ws.SceneObjectMesh(panel, cubeId);
        const std::vector<SceneMeshEdge> baseEdges = SceneMeshEdges(edgeBase);
        int topFrontEdge = -1;
        for (size_t i = 0; i < baseEdges.size(); ++i) {
            if (baseEdges[i].a == 4 && baseEdges[i].b == 5) {
                topFrontEdge = static_cast<int>(i);
                break;
            }
        }
        Vec2 edgePoint{};
        const bool edgeLocated =
            topFrontEdge >= 0 &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, topFrontEdge,
                                              edgePoint);
        if (edgeLocated) {
            clickAt(edgePoint.x, edgePoint.y);
        }
        check(edgeLocated && ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Edge,
              "extrude test: a single top-front edge is selected in Edge select");
        moveTo(edgePoint.x, edgePoint.y);
        sendKeys({GLFW_KEY_E});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 10 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 7,
              "E on an edge duplicates its two vertices and grows one new quad");
        sendTyped("0.5");
        const SceneMesh edgePreview = ws.SceneObjectMesh(panel, cubeId);
        check(std::fabs(edgePreview.vertices[8].x + 0.5f) < 0.0001f &&
                  std::fabs(edgePreview.vertices[8].z - 1.0f) < 0.0001f &&
                  std::fabs(edgePreview.vertices[9].z - 1.0f) < 0.0001f &&
                  edgePreview.polygons[6] == std::vector<uint32_t>({4, 5, 9, 8}),
              "edge extrude moves the duplicated edge outward along the adjacent face normal and forms a proper quad");
        sendKeys({GLFW_KEY_ENTER});
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出边" &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5, 6}),
              "Enter commits 挤出边 and assigns the new face");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6,
              "undoing edge extrude restores the cube");

        // ---- Vertex extrude: wire edges connecting old and new corners ----
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_A}, false, false, true);
        Vec2 vertex5{};
        const bool vertexLocated =
            ws.SceneMeshVertexScreenPosition(panel, cubeId, 5, vertex5);
        if (vertexLocated) {
            clickAt(vertex5.x, vertex5.y);
        }
        check(vertexLocated && ws.SceneMeshEditSelectionMode(panel) ==
                                   SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5),
              "extrude test: one cube corner is selected in Vertex select");
        moveTo(vertex5.x, vertex5.y);
        sendKeys({GLFW_KEY_E});
        SceneMesh vertexStarted = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  vertexStarted.vertices.size() == 9 && vertexStarted.polygons.size() == 6 &&
                  vertexStarted.wireEdges.size() == 1 && vertexStarted.wireEdges[0].a == 5 &&
                  vertexStarted.wireEdges[0].b == 8 && SceneMeshEdges(vertexStarted).size() == 13,
              "E on a single vertex creates a wire edge to a duplicated vertex without adding faces");
        sendTyped("0.4");
        sendKeys({GLFW_KEY_ENTER});
        const SceneMesh vertexDone = ws.SceneObjectMesh(panel, cubeId);
        const Vec3 vertexDelta =
            vertexDone.vertices.size() == 9
                ? Vec3{vertexDone.vertices[8].x - vertexDone.vertices[5].x,
                       vertexDone.vertices[8].y - vertexDone.vertices[5].y,
                       vertexDone.vertices[8].z - vertexDone.vertices[5].z}
                : Vec3{};
        const float vertexDistance =
            std::sqrt(vertexDelta.x * vertexDelta.x + vertexDelta.y * vertexDelta.y +
                      vertexDelta.z * vertexDelta.z);
        check(std::fabs(vertexDistance - 0.4f) < 0.0002f && vertexDelta.x > 0.0f &&
                  vertexDelta.y < 0.0f && vertexDelta.z > 0.0f &&
                  ws.SceneMeshEditVertexSelected(panel, 8) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出顶点",
              "vertex extrude moves the new corner 0.4 along the averaged outward vertex normal, keeps it selected and records 挤出顶点");

        // ---- Persistence: wire edges survive saving and reopening ---------
        sendKeys({GLFW_KEY_Z}, true, false, false);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_3});
        clickAt(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendTyped("0.25");
        sendKeys({GLFW_KEY_ENTER});
        sendKeys({GLFW_KEY_S}, true, false, false);
        SceneDocument reloaded;
        const SceneObject* reloadedCube =
            reloaded.LoadFromFile(extrudeScene)
                ? reloaded.FindObject(cubeId)
                : nullptr;
        check(reloadedCube && reloadedCube->mesh.has_value() &&
                  reloadedCube->mesh->vertices.size() == 12 &&
                  reloadedCube->mesh->polygons.size() == 10 &&
                  std::fabs(reloadedCube->mesh->vertices[8].z - 0.75f) < 0.0001f &&
                  reloadedCube->meshRenderers.size() == 2 &&
                  reloadedCube->meshRenderers[0].faces.size() == 10,
              "extruded geometry and renderer ownership are saved to the .iscene and reload");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        sendKeys({GLFW_KEY_TAB});
        check(!ws.SceneEditModeActive(panel) &&
                  ws.SceneEditExtrudeButtonRect(panel).w <= 0.0f,
              "the left-column 挤出 button is only shown in Edit Mode");

        // ---- Left-column button works independently of the E shortcut ----
        clickOutliner(cubeName);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        sendKeys({GLFW_KEY_3});
        clickAt(topFace.x, topFace.y);
        clickAt(ws.SceneEditExtrudeButtonRect(panel).center().x,
                ws.SceneEditExtrudeButtonRect(panel).center().y);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12,
              "clicking the left-column 挤出 button starts the same extrude tool as E");
        sendTyped("0.25");
        sendKeys({GLFW_KEY_ENTER});
        check(std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 0.75f) < 0.0001f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面",
              "the button-driven extrude supports numeric distance input and commits one history entry");
        sendKeys({GLFW_KEY_Z}, true, false, false);

        // ---- Rebind E -> F6 and G -> F7: old keys stop, new keys act ------
        KeyBinding f6;
        f6.key = GLFW_KEY_F6;
        KeyBinding f7;
        f7.key = GLFW_KEY_F7;
        shortcuts.SetBinding(ShortcutAction::MeshEditExtrude, f6);
        shortcuts.SetBinding(ShortcutAction::SceneGrab, f7);
        sendKeys({GLFW_KEY_E});
        check(!ws.SceneTransformModalActive() &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8,
              "after rebinding, the old E key no longer extrudes");
        sendKeys({GLFW_KEY_G});
        check(!ws.SceneTransformModalActive(),
              "after rebinding 移动, the old G key no longer starts a grab");
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_F6});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12,
              "the custom extrude key (F6) starts Extrude immediately");
        sendTyped("0.5");
        sendKeys({GLFW_KEY_ENTER});
        check(std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 1.0f) < 0.0001f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面",
              "the custom extrude key confirms 挤出面 with the typed distance");
        sendKeys({GLFW_KEY_F7});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab,
              "the custom 移动 key (F7) starts Grab on the edited mesh");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.SceneTransformModalActive() &&
                  std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 1.0f) < 0.0001f,
              "Esc cancels the custom-key grab without touching the extruded geometry");

        // ---- Material assignment shortcut is live from ShortcutManager ----
        KeyBinding f8;
        f8.key = GLFW_KEY_F8;
        shortcuts.SetBinding(ShortcutAction::MaterialAssign2, f8);
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        check(ws.SceneMaterialModeActive(panel), "extrude test: entered 材质设置");
        Vec2 materialTop{};
        const bool materialTopLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1,
                                              materialTop);
        if (materialTopLocated) {
            clickAt(materialTop.x, materialTop.y);
        }
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0 && materialTopLocated,
              "extrude test: the extruded top face is selected for material assignment");
        sendKeys({GLFW_KEY_2});
        check(ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 10 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.empty(),
              "after rebinding material 2, the old 2 key no longer assigns faces");
        sendKeys({GLFW_KEY_F8});
        check(ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces ==
                      std::vector<uint32_t>({1}) &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：材质 2",
              "the custom material shortcut (F8) assigns the selected new top face to Mesh Renderer 2");
    }
