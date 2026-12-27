// UV assignment persistence, 3D/UV divider, and textured close-up rendering.
    // -------------------------------------------------------------------
    // UV material assignment persistence, the draggable 3D / UV divider and
    // the textured close-up draw path (one sampled bitmap, not per-pixel
    // solid rectangles).
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path persistenceScene =
            workRoot / L"material-persist.iscene";
        SceneDocument materialDoc;
        const int materialCube = materialDoc.AddCubeObject(materialDoc.RootCollection());
        std::string materialError;
        (void)materialDoc.AddComponent(materialCube, SceneComponentType::MeshRenderer,
                                       materialError);
        if (SceneObject* cube = materialDoc.FindObject(materialCube)) {
            // New shapes start with the built-in white solid material; this
            // block verifies textured material assignment, so bind the sample
            // material explicitly on both renderers.
            cube->meshRenderers[0].materialFile = "forge_copper.imaterial";
            cube->meshRenderers[1].materialFile = "forge_copper.imaterial";
            cube->meshRenderers[1].id = "材质 2";
        }
        check(materialDoc.SaveToFile(persistenceScene),
              "a cube with the sample material bound on both Mesh Renderers is saved for the textured assignment test");

        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(persistenceScene);
        UiInput idle;
        idle.time = 5000.0;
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
            UiInput hover = idle;
            hover.time = advance();
            return ws.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down = idle;
            down.time = advance();
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            return ws.Update(up);
        };
        auto pressKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput input = idle;
            input.time = advance();
            input.ctrl = ctrl;
            input.keys = std::move(keys);
            (void)ws.Update(input);
        };
        int cubeRow = -1;
        for (int row = 0; row < ws.OutlinerRowCount(panel); ++row) {
            if (!ws.OutlinerRowIsCollection(panel, row) &&
                ws.OutlinerRowName(panel, row) == "正方体") {
                cubeRow = row;
                break;
            }
        }
        if (cubeRow >= 0) {
            const Rect row = ws.OutlinerRowRect(panel, cubeRow);
            clickAt(row.center().x, row.center().y);
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        const Rect dockBefore = ws.SceneMaterialUvPanelRect(panel);
        const Rect viewBefore = ws.SceneMeshViewportRect(panel);
        const Rect dividerBefore = ws.SceneMaterialUvSplitterRect(panel);
        check(cubeRow >= 0 && ws.SceneMaterialModeActive(panel) && dockBefore.w > 200.0f &&
                  viewBefore.w > 200.0f && dividerBefore.w >= 8.0f &&
                  std::fabs(dividerBefore.center().x - dockBefore.x) < 0.01f &&
                  std::fabs(dividerBefore.center().x - viewBefore.right()) < 0.01f,
              "UV 材质 docks the UV editor behind a visible 8 DIP divider at the 3D view's right edge");

        // Hovering the seam shows the horizontal-resize cursor, and dragging
        // it left widens the UV dock while shrinking the 3D view by the same
        // amount. The divider belongs to the layout, not the document.
        const float dividerX = dividerBefore.center().x;
        const float dividerY = dividerBefore.center().y;
        const CursorType hoverCursor = moveTo(dividerX, dividerY);
        check(hoverCursor == CursorType::ResizeHorizontal,
              "hovering the 3D view / UV editor divider shows the resize cursor");
        const float dragDistance = 70.0f;
        UiInput dividerDown = idle;
        dividerDown.time = advance();
        dividerDown.mouseDown = true;
        dividerDown.mousePressed = true;
        (void)ws.Update(dividerDown);
        UiInput dividerMove = dividerDown;
        dividerMove.time = advance();
        dividerMove.mousePressed = false;
        dividerMove.mouseX = dividerX - dragDistance;
        (void)ws.Update(dividerMove);
        const Rect dockAfterDrag = ws.SceneMaterialUvPanelRect(panel);
        const Rect viewAfterDrag = ws.SceneMeshViewportRect(panel);
        const bool dragKeptSelection = ws.SceneMeshEditSelectedCount(panel) == 0;
        UiInput dividerUp = dividerMove;
        dividerUp.time = advance();
        dividerUp.mouseDown = false;
        dividerUp.mouseReleased = true;
        (void)ws.Update(dividerUp);
        check(std::fabs((dockAfterDrag.w - dockBefore.w) - dragDistance) < 1.5f &&
                  std::fabs((viewBefore.w - viewAfterDrag.w) - dragDistance) < 1.5f &&
                  std::fabs((dockAfterDrag.w + viewAfterDrag.w) -
                            (dockBefore.w + viewBefore.w)) < 0.01f &&
                  dragKeptSelection && !ws.SceneDirty(panel),
              "dragging the divider resizes the 3D view and UV editor live without touching the scene or starting a marquee");

        // The dragged proportion is part of the saved workspace layout.
        const std::string draggedLayout = ws.SerializeLayout();
        EditorWorkspace restored(fonts, workRoot);
        restored.SetViewport(1280.0f, 800.0f, 1.0f);
        restored.SetTheme(MakeTheme(true));
        const bool layoutRestored = restored.RestoreLayout(draggedLayout);
        float restoredDockWidth = 0.0f;
        bool restoredMaterialMode = false;
        if (layoutRestored) {
            const int restoredPanel = restored.PanelIdAt(0);
            UiInput restoredIdle;
            restoredIdle.time = 6000.0;
            restoredIdle.mouseX = 640.0f;
            restoredIdle.mouseY = 400.0f;
            (void)restored.Update(restoredIdle);
            double restoredTime = 6000.0;
            auto restoredClick = [&](float x, float y) {
                UiInput d = restoredIdle;
                d.time = restoredTime;
                restoredTime += 0.05;
                d.mouseX = x;
                d.mouseY = y;
                d.mouseDown = true;
                d.mousePressed = true;
                (void)restored.Update(d);
                UiInput u = d;
                u.time = restoredTime;
                restoredTime += 0.05;
                u.mouseDown = false;
                u.mousePressed = false;
                u.mouseReleased = true;
                (void)restored.Update(u);
                restoredIdle.mouseX = x;
                restoredIdle.mouseY = y;
            };
            for (int row = 0; row < restored.OutlinerRowCount(restoredPanel); ++row) {
                if (!restored.OutlinerRowIsCollection(restoredPanel, row) &&
                    restored.OutlinerRowName(restoredPanel, row) == "正方体") {
                    const Rect rowRect = restored.OutlinerRowRect(restoredPanel, row);
                    restoredClick(rowRect.center().x, rowRect.center().y);
                    break;
                }
            }
            const Rect restoredMaterialSegment =
                restored.SceneViewportModeRect(restoredPanel, SceneViewportMode::Material);
            restoredClick(restoredMaterialSegment.center().x,
                          restoredMaterialSegment.center().y);
            restoredMaterialMode = restored.SceneMaterialModeActive(restoredPanel);
            restoredDockWidth = restored.SceneMaterialUvPanelRect(restoredPanel).w;
        }
        check(layoutRestored && restoredMaterialMode &&
                  std::fabs(restoredDockWidth - dockAfterDrag.w) < 1.5f,
              "the dragged 3D view / UV editor proportion is restored with the workspace layout");

        // Dragging far right clamps at the UV dock's minimum usable width.
        const Rect dividerBeforeClamp = ws.SceneMaterialUvSplitterRect(panel);
        moveTo(dividerBeforeClamp.center().x, dividerBeforeClamp.center().y);
        UiInput clampDown = idle;
        clampDown.time = advance();
        clampDown.mouseDown = true;
        clampDown.mousePressed = true;
        (void)ws.Update(clampDown);
        UiInput clampMove = clampDown;
        clampMove.time = advance();
        clampMove.mousePressed = false;
        clampMove.mouseX = 1200.0f;
        (void)ws.Update(clampMove);
        const Rect dockClamped = ws.SceneMaterialUvPanelRect(panel);
        const Rect viewClamped = ws.SceneMeshViewportRect(panel);
        UiInput clampUp = clampMove;
        clampUp.time = advance();
        clampUp.mouseDown = false;
        clampUp.mouseReleased = true;
        (void)ws.Update(clampUp);
        check(dockClamped.w >= 278.0f && dockClamped.w < dockBefore.w &&
                  viewClamped.w > viewBefore.w &&
                  std::fabs((dockClamped.w + viewClamped.w) -
                            (dockBefore.w + viewBefore.w)) < 0.01f &&
                  ws.SceneMaterialModeActive(panel),
              "dragging the divider to the far right stops at the UV dock's minimum width");

        // Assign the top face to the second renderer: only face ownership
        // changes, the renderer keeps its material file and mode.
        Vec2 topFace{};
        const bool topLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topLocated) {
            clickAt(topFace.x, topFace.y);
        }
        check(topLocated && ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "the top face is selected for material assignment in UV 材质");
        pressKeys({GLFW_KEY_2});
        const SceneMeshRenderer assigned =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(assigned.faces == std::vector<uint32_t>{1} &&
                  assigned.materialFile == "forge_copper.imaterial" &&
                  assigned.materialMode == SceneMaterialMode::Realtime && ws.SceneDirty(panel) &&
                  ws.SceneMaterialModeActive(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：材质 2",
              "assigning faces to the second Mesh Renderer changes ownership only and records one history entry");
        pressKeys({GLFW_KEY_Z}, true);
        const SceneMeshRenderer undone =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(undone.faces.empty() && ws.SceneMaterialModeActive(panel),
              "undo removes the face assignment and keeps editing mode");
        pressKeys({GLFW_KEY_Y}, true);
        const SceneMeshRenderer redone =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(redone.faces == std::vector<uint32_t>{1} &&
                  redone.materialFile == "forge_copper.imaterial" &&
                  ws.SceneMaterialModeActive(panel),
              "redo restores the assigned face and its material binding");
        const bool savedAfterAssign = ws.SaveScene(panel);
        SceneDocument reloadedPersist;
        const bool reloadedPersistOk = reloadedPersist.LoadFromFile(persistenceScene);
        const SceneObject* savedCube = reloadedPersist.FindObject(materialCube);
        check(savedAfterAssign && reloadedPersistOk && savedCube &&
                  savedCube->meshRenderers.size() == 2 &&
                  savedCube->meshRenderers[1].faces == std::vector<uint32_t>{1} &&
                  savedCube->meshRenderers[1].materialFile ==
                      "forge_copper.imaterial",
              "Ctrl+S writes the assigned face and material binding so reopening the scene keeps the material");

        const Rect objectSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        clickAt(objectSegment.center().x, objectSegment.center().y);
        moveTo(8.0f, 790.0f);
        DrawList objectDraw;
        ws.Draw(objectDraw);
        check(!ws.SceneMaterialModeActive(panel) && !objectDraw.Images().empty(),
              "back in 物体模式 the assigned face still renders with its material through the textured bitmap path");

        // Close-up: the camera sits just in front of the textured +X face.
        // Before the fix every textured pixel became its own UI quad for this
        // frame; now the whole viewport is one sampled bitmap.
        ws.SetSceneViewForPreview(panel, kPi * 0.5f, 0.0f, 0.85f, {0.0f, 0.0f, 0.0f}, true);
        (void)moveTo(8.0f, 790.0f);
        DrawList closeDraw;
        ws.Draw(closeDraw); // warm caches and buffers
        closeDraw.Clear();
        const auto drawStart = std::chrono::steady_clock::now();
        ws.Draw(closeDraw);
        const double drawMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                      drawStart)
                .count();
        bool closeCoverageOk = false;
        size_t closeDistinctColors = 0;
        if (closeDraw.Images().size() == 1) {
            const DrawImage& image = closeDraw.Images().front();
            std::set<uint32_t> colors;
            size_t sampled = 0;
            size_t opaque = 0;
            for (uint32_t y = 0; y < image.height; y += 5) {
                for (uint32_t x = 0; x < image.width; x += 5) {
                    const Color& pixel = image.pixels[static_cast<size_t>(y) * image.width + x];
                    ++sampled;
                    if (pixel.a == 255) {
                        ++opaque;
                        colors.insert(static_cast<uint32_t>(pixel.r) << 16 |
                                      static_cast<uint32_t>(pixel.g) << 8 |
                                      static_cast<uint32_t>(pixel.b));
                    }
                }
            }
            closeDistinctColors = colors.size();
            closeCoverageOk = sampled > 0 && opaque * 10 >= sampled * 8;
        }
        const std::string closeLabel =
            "a textured face filling the close-up viewport rasterises as one RGBA bitmap (" +
            std::to_string(drawMs) + " ms, " +
            std::to_string(closeDraw.Vertices().size()) + " UI vertices, " +
            std::to_string(closeDraw.Images().size()) + " image(s), " +
            std::to_string(closeDistinctColors) + " colours, coverage " +
            (closeCoverageOk ? "ok" : "bad") + ") instead of millions of pixel quads";
        check(closeDraw.Images().size() == 1 && closeCoverageOk &&
                  closeDistinctColors > 64 && closeDraw.Vertices().size() < 500000 &&
                  drawMs < 1000.0,
              closeLabel);
    }
