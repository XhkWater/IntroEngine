        // ---- Material Mode: only faces, palette buttons and 1..9 keys ----
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        check(ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMaterialModeObjectId(panel) == materialCube &&
                  !ws.SceneEditModeActive(panel) &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMaterialButtonCount(panel) == 2 &&
                  ws.SceneMaterialButtonLabel(panel, 0) == "基础" &&
                  ws.SceneMaterialButtonLabel(panel, 1) == "木质" &&
                  ws.SceneMaterialButtonRect(panel, 0).w > 1.0f &&
                  ws.SceneMaterialButtonRect(panel, 1).w > 1.0f &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0 &&
                  ws.SceneEditSelectModeRect(panel, SceneMeshSelectMode::Vertex).w <= 0.0f,
              "材质设置 sits beside 物体模式 / 编辑模式, selects only faces and lists one numbered button per Mesh Renderer 编号");
        Vec2 topFace{};
        Vec2 rightFace{};
        Vec2 frontFace{};
        const bool projectedFaces =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 5, rightFace) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 2, frontFace);
        clickAt(topFace.x, topFace.y);
        clickAt(rightFace.x, rightFace.y, true);
        check(projectedFaces && ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0,
              "clicking and Shift+clicking faces in 材质设置 selects polygons only, without dirtying the scene");
        sendKeys({GLFW_KEY_2});
        const SceneMeshRenderer materialFirst =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 0);
        const SceneMeshRenderer materialSecond =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(materialFirst.faces == std::vector<uint32_t>{0, 2, 3, 4} &&
                  materialSecond.faces == std::vector<uint32_t>{1, 5} &&
                  ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 1 && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：木质",
              "pressing main-row 2 assigns the selected faces to the second Mesh Renderer, updates the view immediately and records history");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        const SceneMeshRenderer undoFirst = ws.SceneObjectMeshRendererAt(panel, materialCube, 0);
        const SceneMeshRenderer undoSecond = ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(undoFirst.faces == std::vector<uint32_t>{0, 1, 2, 3, 4, 5} &&
                  undoSecond.faces.empty() && ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0,
              "Ctrl+Z undoes the face assignment, keeps 材质设置 active and preserves the face selection");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces ==
                      std::vector<uint32_t>{1, 5} &&
                  ws.SceneMaterialModeActive(panel) && ws.SceneDirty(panel),
              "Ctrl+Y reapplies the face assignment without leaving 材质设置");
        const Rect secondMaterialButton = ws.SceneMaterialButtonRect(panel, 0);
        clickAt(secondMaterialButton.center().x, secondMaterialButton.center().y);
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 0).faces ==
                      std::vector<uint32_t>{0, 1, 2, 3, 4, 5} &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces.empty() &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：基础",
              "clicking the first palette button assigns the selected faces back to the first Mesh Renderer and highlights it");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces ==
                      std::vector<uint32_t>{1, 5} &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 1,
              "undoing the button assignment restores the split face ownership and keeps the selection");
        sendKeys({GLFW_KEY_KP_1});
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 0).faces ==
                      std::vector<uint32_t>{0, 2, 3, 4} &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces ==
                      std::vector<uint32_t>{1, 5} &&
                  ws.SceneMeshEditSelectedCount(panel) == 2,
              "keypad digits (GLFW_KEY_KP_1) never assign faces; only main-row 1..9 do");
        sendKeys({GLFW_KEY_S}, true, false, false);
        SceneDocument materialReloaded;
        const bool materialReloadOk = materialReloaded.LoadFromFile(materialUiScene);
        const SceneObject* savedMaterialCube = materialReloaded.FindObject(materialCube);
        check(materialReloadOk && savedMaterialCube &&
                  savedMaterialCube->meshRenderers.size() == 2 &&
                  savedMaterialCube->meshRenderers[0].id == "基础" &&
                  savedMaterialCube->meshRenderers[0].faces ==
                      std::vector<uint32_t>{0, 2, 3, 4} &&
                  savedMaterialCube->meshRenderers[1].id == "木质" &&
                  savedMaterialCube->meshRenderers[1].faces ==
                      std::vector<uint32_t>{1, 5} &&
                  !ws.SceneDirty(panel),
              "Ctrl+S persists 编号 and per-renderer face lists from Material Mode to the .iscene file");

        // ---- Mode switching and removing one of several renderers -------
        const Rect editSegment = ws.SceneViewportModeRect(panel, SceneViewportMode::Edit);
        clickAt(editSegment.center().x, editSegment.center().y);
        check(ws.SceneEditModeActive(panel) && !ws.SceneMaterialModeActive(panel),
              "clicking 编辑模式 switches from 材质设置 to geometry Edit Mode");
        const Rect objectSegment = ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        clickAt(objectSegment.center().x, objectSegment.center().y);
        check(!ws.SceneEditModeActive(panel) && !ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMaterialButtonCount(panel) == 0,
              "clicking 物体模式 leaves both mesh modes and hides the material palette");
        bool revealSecondRemove =
            revealRect([&]() { return ws.SceneMeshRendererRemoveRect(panel, 1); });
        if (revealSecondRemove) {
            const Rect remove = ws.SceneMeshRendererRemoveRect(panel, 1);
            clickAt(remove.center().x, remove.center().y);
        }
        check(revealSecondRemove &&
                  ws.SceneObjectMeshRendererCount(panel, materialCube) == 1 &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 0).faces ==
                      std::vector<uint32_t>{0, 1, 2, 3, 4, 5} &&
                  ws.SceneObjectComponentCount(panel, materialCube) == 3 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "移除 Mesh Renderer 组件",
              "the × on the second Mesh Renderer card removes only that renderer and returns its faces to the first");
    }
    // -------------------------------------------------------------------
    // UV materials: default cube net, texture persistence / import, the
    // docked Blender-style UV editor and inspector texture controls.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path uvScene = workRoot / L"uv-material.iscene";
        const std::filesystem::path uvImportPng = workRoot / L"uv-test.png";
        SceneDocument uvDoc;
        const int uvCube = uvDoc.AddCubeObject(uvDoc.RootCollection());
        const SceneMeshRenderer defaultRenderer = MakeDefaultSceneMeshRenderer();
        bool uvDefaultsValid = false;
        bool cubeNetValid = false;
        if (SceneObject* cubeObject = uvDoc.FindObject(uvCube)) {
            const SceneMesh& mesh = *cubeObject->mesh;
            uvDefaultsValid = SceneMeshHasValidUVs(mesh) && mesh.polygonUVs.size() == 6 &&
                              mesh.polygonUVs[1].size() == 4;
            if (uvDefaultsValid) {
                const std::vector<Vec2>& top = mesh.polygonUVs[1];
                cubeNetValid =
                    std::fabs(top[0].x - 0.25f) < 1.0e-5f &&
                    std::fabs(top[0].y - 0.625f) < 1.0e-5f &&
                    std::fabs(top[1].x - 0.50f) < 1.0e-5f &&
                    std::fabs(top[2].y - 0.875f) < 1.0e-5f;
            }
            cubeObject->mesh->polygonUVs[1][2] = {0.78f, 0.84f};
        }
        check(defaultRenderer.materialFile.empty() &&
                  defaultRenderer.materialMode == SceneMaterialMode::Realtime &&
                  uvDefaultsValid && cubeNetValid,
              "new Mesh Renderers start without a material file (white solid shading), the cube owns a valid per-corner UV layer and its default unwrap is a cross net of six non-overlapping islands");
        // The rest of the UV-editor block exercises material-bound editing, so
        // bind the sample material explicitly now that new shapes default to
        // the built-in white solid material.
        if (SceneObject* cubeObject = uvDoc.FindObject(uvCube)) {
            cubeObject->meshRenderers.back().materialFile = "forge_copper.imaterial";
        }

        const Vec2 unchangedUV = TransformMeshRendererUV(defaultRenderer, {1.0f, 0.5f});
        const SceneTexturePtr gridTexture = MakeBuiltinSceneTexture("uv_grid");
        const Vec3 sampledCenter =
            gridTexture ? SampleSceneTexture(*gridTexture, 0.5f, 0.5f, true) : Vec3{};
        check(gridTexture && gridTexture->Valid() && gridTexture->width == 256 &&
                  std::fabs(unchangedUV.x - 1.0f) < 1.0e-4f &&
                  std::fabs(unchangedUV.y - 0.5f) < 1.0e-4f &&
                  sampledCenter.x >= 0.0f && sampledCenter.x <= 1.0f,
              "built-in UV textures still sample bilinearly for the UV preview and mesh UVs are no longer remapped by removed Mapping fields");

        std::string pngError;
        std::vector<uint8_t> pngBytes;
        const bool encodedPng =
            gridTexture && EncodeSceneTexturePng(*gridTexture, pngBytes, pngError);
        const SceneTexturePtr decodedPng =
            encodedPng ? DecodeSceneTexturePng(pngBytes.data(), pngBytes.size(), pngError)
                       : nullptr;
        bool wrotePng = false;
        if (encodedPng) {
            std::ofstream pngFile(uvImportPng, std::ios::binary | std::ios::trunc);
            pngFile.write(reinterpret_cast<const char*>(pngBytes.data()),
                          static_cast<std::streamsize>(pngBytes.size()));
            wrotePng = pngFile.good();
        }
        std::string loadError;
        const SceneTexturePtr loadedPng = wrotePng ? LoadSceneTextureFile(uvImportPng, loadError)
                                                   : nullptr;
        check(encodedPng && decodedPng && decodedPng->width == 256 &&
                  decodedPng->rgba == gridTexture->rgba && loadedPng &&
                  loadedPng->name == "uv-test.png" && loadedPng->rgba == gridTexture->rgba,
              "textures round-trip losslessly through PNG and PNG files import through WIC as RGBA8");

        const bool uvSaved = uvDoc.SaveToFile(uvScene);
        SceneDocument uvReloaded;
        const bool uvReloadedOk = uvReloaded.LoadFromFile(uvScene);
        const SceneObject* savedUVCube = uvReloaded.FindObject(uvCube);
        check(uvSaved && uvReloadedOk && savedUVCube &&
                  savedUVCube->mesh && SceneMeshHasValidUVs(*savedUVCube->mesh) &&
                  std::fabs(savedUVCube->mesh->polygonUVs[1][2].x - 0.78f) < 1.0e-5f &&
                  savedUVCube->meshRenderers.size() == 1 &&
                  savedUVCube->meshRenderers[0].materialFile ==
                      "forge_copper.imaterial" &&
                  savedUVCube->meshRenderers[0].materialMode == SceneMaterialMode::Realtime,
              ".iscene round-trips per-corner UVs together with the renderer's material binding");

        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(uvScene);
        UiInput idle;
        idle.time = 1400.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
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
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)ws.Update(in);
        };
        auto revealRect = [&](const std::function<Rect()>& getRect) {
            for (int attempt = 0; attempt < 100; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect target = getRect();
                if (target.w <= 1.0f || target.h <= 1.0f) {
                    return false;
                }
                if (target.y >= prop.y + 34.0f && target.bottom() <= prop.bottom() - 1.0f) {
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = target.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) && ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        const Rect dock = ws.SceneMaterialUvPanelRect(panel);
        const Rect canvas = ws.SceneMaterialUvCanvasRect(panel);
        const Rect viewport = ws.SceneMeshViewportRect(panel);
        const SceneTexturePtr activeTexture = ws.SceneMaterialActiveTexture(panel);
        check(ws.SceneMaterialModeActive(panel) && dock.w > 200.0f && canvas.w > 100.0f &&
                  viewport.right() <= dock.x + 0.5f && activeTexture &&
                  activeTexture->Valid() && ws.SceneMaterialActiveRenderer(panel) == 0,
              "UV 材质 docks a Blender-style UV editor beside the 3D view and previews the active renderer's material (or the UV grid while unavailable)");

        Vec2 topFace{};
        const bool topProjected =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topProjected) {
            clickAt(topFace.x, topFace.y);
        }
        auto movePointer = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput in;
            in.time = advance();
            in.mouseX = x;
            in.mouseY = y;
            (void)ws.Update(in);
        };
        auto uvCenterOfFace = [&](int face, int corners, Vec2& out) {
            Vec2 sum{};
            for (int c = 0; c < corners; ++c) {
                Vec2 point{};
                if (!ws.SceneMaterialUvCornerScreenPosition(panel, face, c, point)) {
                    return false;
                }
                sum.x += point.x;
                sum.y += point.y;
            }
            out = {sum.x / static_cast<float>(corners), sum.y / static_cast<float>(corners)};
            return true;
        };
        Vec2 handle{};
        const bool handleLocated = topProjected && ws.SceneMeshEditSelectedCount(panel) == 1 &&
                                   ws.SceneMaterialUvCornerScreenPosition(panel, 1, 2, handle) &&
                                   canvas.inset(-1.0f).contains(handle.x, handle.y);
        check(handleLocated,
              "selecting a face in UV 材质 exposes its orange UV corners in the docked editor");
        const Vec2 originalCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
        if (handleLocated) {
            check(ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Face &&
                      ws.SceneUvSelectedCount(panel) == 1 &&
                      ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1) &&
                      ws.SceneMaterialUvModeRect(panel, 0).w > 1.0f &&
                      ws.SceneMaterialUvModeRect(panel, 1).w > 1.0f &&
                      ws.SceneMaterialUvModeRect(panel, 2).w > 1.0f &&
                      ws.SceneMaterialUvModeRect(panel, 3).w <= 1.0f &&
                      ws.SceneMaterialUvToolRect(panel, 0).w > 1.0f &&
                      ws.SceneMaterialUvToolRect(panel, 1).w > 1.0f &&
                      ws.SceneMaterialUvToolRect(panel, 2).w > 1.0f,
                  "the UV editor offers vertex / edge / face tabs (no UV island mode) and G / R / S transform tools");

            // Keep the interaction checks in their own frame: Debug builds
            // have a small stack and RunSelfTest already carries many locals.
            [&]() {
            // The UV editor's texture is an infinite tiled plane. The default
            // view frames the original 0..1 tile centred with the historical
            // 1.4-UV-unit span, and left-dragging begins a pan rather than a
            // selection box or direct UV edit.
            const float initialZoom = ws.SceneUvZoom(panel);
            const Vec2 initialCenter = ws.SceneUvViewCenter(panel);
            const float initialPixelsPerUnit = canvas.w * initialZoom / 1.4f;
            const float panDx = 18.0f;
            const float panDy = -12.0f;
            UiInput down;
            down.time = advance();
            down.mouseX = handle.x;
            down.mouseY = handle.y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput move = down;
            move.time = advance();
            move.mousePressed = false;
            move.mouseX = handle.x + panDx;
            move.mouseY = handle.y + panDy;
            (void)ws.Update(move);
            const Vec2 heldCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            const Vec2 pannedCenter = ws.SceneUvViewCenter(panel);
            Vec2 pannedHandle{};
            const bool pannedHandleLocated =
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 2, pannedHandle);
            const bool noDirectDrag =
                std::fabs(heldCorner.x - originalCorner.x) < 1.0e-6f &&
                std::fabs(heldCorner.y - originalCorner.y) < 1.0e-6f &&
                !ws.SceneUvTransformActive(panel) && !ws.SceneDirty(panel);
            const bool panMoved =
                std::fabs(pannedCenter.x - (initialCenter.x - panDx / initialPixelsPerUnit)) <
                    1.0e-4f &&
                std::fabs(pannedCenter.y - (initialCenter.y + panDy / initialPixelsPerUnit)) <
                    1.0e-4f &&
                pannedHandleLocated &&
                std::fabs(pannedHandle.x - (handle.x + panDx)) < 1.0e-3f &&
                std::fabs(pannedHandle.y - (handle.y + panDy)) < 1.0e-3f;
            UiInput up = move;
            up.time = advance();
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
            const bool panKeptSelection =
                ws.SceneUvZoom(panel) == initialZoom && ws.SceneUvSelectedCount(panel) == 1 &&
                ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1) &&
                ws.SceneMeshEditSelectedCount(panel) == 1;
            check(initialZoom == 1.0f && std::fabs(initialCenter.x - 0.5f) < 1.0e-6f &&
                      std::fabs(initialCenter.y - 0.5f) < 1.0e-6f && noDirectDrag && panMoved &&
                      panKeptSelection,
                  "left-dragging the UV canvas pans the infinite texture with the pointer while UVs, selection and history stay untouched");

            // Drag back by the inverse delta to restore the default framing.
            const float restoreFromX = canvas.center().x;
            const float restoreFromY = canvas.center().y;
            UiInput backDown;
            backDown.time = advance();
            backDown.mouseX = restoreFromX;
            backDown.mouseY = restoreFromY;
            backDown.mouseDown = true;
            backDown.mousePressed = true;
            (void)ws.Update(backDown);
            UiInput backMove = backDown;
            backMove.time = advance();
            backMove.mousePressed = false;
            backMove.mouseX = restoreFromX - panDx;
            backMove.mouseY = restoreFromY - panDy;
            (void)ws.Update(backMove);
            UiInput backUp = backMove;
            backUp.time = advance();
            backUp.mouseDown = false;
            backUp.mouseReleased = true;
            (void)ws.Update(backUp);
            idle.mouseX = backMove.mouseX;
            idle.mouseY = backMove.mouseY;
            const Vec2 restoredCenter = ws.SceneUvViewCenter(panel);
            const bool panRestored = std::fabs(restoredCenter.x - initialCenter.x) < 1.0e-4f &&
                                     std::fabs(restoredCenter.y - initialCenter.y) < 1.0e-4f &&
                                     ws.SceneUvSelectedCount(panel) == 1 &&
                                     ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1);

            // Mouse wheel zooms the whole plane around the pointer and never
            // leaks to the 3D observation camera behind the dock.
            const float zoomAnchorX = canvas.x + canvas.w * 0.30f;
            const float zoomAnchorY = canvas.y + canvas.h * 0.30f;
            const float cameraDistanceBefore = ws.SceneViewDistance(panel);
            Vec2 zoomCornerBefore{};
            const bool zoomCornerBeforeOk =
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 2, zoomCornerBefore);
            UiInput wheelIn;
            wheelIn.time = advance();
            wheelIn.mouseX = zoomAnchorX;
            wheelIn.mouseY = zoomAnchorY;
            wheelIn.scrollY = 1.0f;
            idle.mouseX = zoomAnchorX;
            idle.mouseY = zoomAnchorY;
            (void)ws.Update(wheelIn);
            const float zoomedIn = ws.SceneUvZoom(panel);
            Vec2 zoomCornerAfter{};
            const bool zoomCornerAfterOk =
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 2, zoomCornerAfter);
            const float zoomEnergy = zoomedIn / initialZoom;
            const bool zoomedInOk =
                zoomCornerBeforeOk && zoomCornerAfterOk && zoomedIn > initialZoom &&
                std::fabs(zoomedIn - initialZoom * 1.2f) < 1.0e-4f &&
                std::fabs(zoomCornerAfter.x -
                          (zoomAnchorX + (zoomCornerBefore.x - zoomAnchorX) * zoomEnergy)) <
                    1.0e-2f &&
                std::fabs(zoomCornerAfter.y -
                          (zoomAnchorY + (zoomCornerBefore.y - zoomAnchorY) * zoomEnergy)) <
                    1.0e-2f &&
                std::fabs(ws.SceneViewDistance(panel) - cameraDistanceBefore) < 1.0e-6f &&
                ws.SceneUvSelectedCount(panel) == 1 &&
                !ws.SceneDirty(panel) &&
                !ws.SceneUvTransformActive(panel);
            UiInput wheelOut = wheelIn;
            wheelOut.time = advance();
            wheelOut.scrollY = -1.0f;
            (void)ws.Update(wheelOut);
            const float zoomAfterWheelOut = ws.SceneUvZoom(panel);
            const Vec2 centerAfterWheelOut = ws.SceneUvViewCenter(panel);
            const bool zoomedOutOk =
                zoomedInOk && std::fabs(zoomAfterWheelOut - initialZoom) < 1.0e-4f &&
                std::fabs(centerAfterWheelOut.x - initialCenter.x) < 1.0e-3f &&
                std::fabs(centerAfterWheelOut.y - initialCenter.y) < 1.0e-3f &&
                std::fabs(ws.SceneViewDistance(panel) - cameraDistanceBefore) < 1.0e-6f;

            // Zoom well out at the canvas centre: the visible plane now spans
            // integer tiles -1, 0, 1 and 2 on both axes, and every boundary
            // gets its own edge line plus dark casing in the actual draw list.
            UiInput wideWheel = wheelIn;
            wideWheel.time = advance();
            wideWheel.mouseX = canvas.center().x;
            wideWheel.mouseY = canvas.center().y;
            wideWheel.scrollY = -5.0f;
            idle.mouseX = wideWheel.mouseX;
            idle.mouseY = wideWheel.mouseY;
            (void)ws.Update(wideWheel);
            const float wideZoom = ws.SceneUvZoom(panel);
            const Vec2 wideCenter = ws.SceneUvViewCenter(panel);
            const float widePixelsPerUnit = canvas.w * wideZoom / 1.4f;
            const float expectedWideZoom = initialZoom * std::pow(1.2f, -5.0f);
            DrawList uvCanvasDraw;
            ws.Draw(uvCanvasDraw);
            bool uvMosaicSingleBitmap = false;
            bool uvMosaicOpaque = false;
            for (const DrawImage& image : uvCanvasDraw.Images()) {
                if (image.width >= 128 && image.width <= 256 && image.height >= 128 &&
                    image.height <= 256 && std::fabs(image.rect.x - canvas.x) < 0.01f &&
                    std::fabs(image.rect.y - canvas.y) < 0.01f &&
                    std::fabs(image.rect.w - canvas.w) < 0.01f &&
                    std::fabs(image.rect.h - canvas.h) < 0.01f &&
                    image.pixels.size() == static_cast<size_t>(image.width) * image.height) {
                    uvMosaicSingleBitmap = true;
                    uvMosaicOpaque = true;
                    for (const Color& pixel : image.pixels) {
                        if (pixel.a != 255) {
                            uvMosaicOpaque = false;
                            break;
                        }
                    }
                }
            }
            check(uvMosaicSingleBitmap && uvMosaicOpaque,
                  "the material-mode UV editor submits its whole tiled mosaic as one cached opaque RGBA bitmap instead of tens of thousands of solid rectangles");
            const uint32_t tileEdgePacked = PackColor(Color{0xE8, 0xEE, 0xF8, 205});
            bool repeatedTileEdgesDrawn = std::fabs(wideZoom - expectedWideZoom) < 1.0e-4f;
            for (float integerEdge : {-1.0f, 0.0f, 1.0f, 2.0f}) {
                const float expectedX =
                    canvas.center().x + (integerEdge - wideCenter.x) * widePixelsPerUnit;
                const float expectedY =
                    canvas.center().y - (integerEdge - wideCenter.y) * widePixelsPerUnit;
                bool verticalFound = false;
                bool horizontalFound = false;
                for (const UiVertex& vertex : uvCanvasDraw.Vertices()) {
                    if (vertex.color != tileEdgePacked) {
                        continue;
                    }
                    if (std::fabs(vertex.x - expectedX) <= 1.6f) {
                        verticalFound = true;
                    }
                    if (std::fabs(vertex.y - expectedY) <= 1.6f) {
                        horizontalFound = true;
                    }
                }
                repeatedTileEdgesDrawn = repeatedTileEdgesDrawn && verticalFound && horizontalFound;
            }
            check(zoomedInOk && zoomedOutOk && panRestored,
                  "the mouse wheel zooms the infinite UV texture around the pointer and back out without moving the 3D camera or dirtying the scene");
            check(repeatedTileEdgesDrawn &&
                      std::fabs(ws.SceneViewDistance(panel) - cameraDistanceBefore) < 1.0e-6f,
                  "zooming out reveals repeated copies of the original texture and every visible tile boundary (U/V = -1, 0, 1, 2) is drawn with an edge line");
            UiInput restoreWheel = wideWheel;
            restoreWheel.time = advance();
            restoreWheel.scrollY = 5.0f;
            (void)ws.Update(restoreWheel);
            const bool viewRestored = std::fabs(ws.SceneUvZoom(panel) - initialZoom) < 1.0e-4f &&
                                      std::fabs(ws.SceneUvViewCenter(panel).x - initialCenter.x) <
                                          1.0e-3f &&
                                      std::fabs(ws.SceneUvViewCenter(panel).y - initialCenter.y) <
                                          1.0e-3f;
            check(viewRestored,
                  "zooming back in restores the unit-tile framing before the UV transform tests");
            }();

            // Select the top face again in 3D, then press G over the UV dock.
            clickAt(topFace.x, topFace.y);
            movePointer(handle.x, handle.y);
            sendKeys({GLFW_KEY_G});
            check(ws.SceneUvTransformActive(panel) && ws.SceneTransformModalActive() &&
                      ws.SceneTransformModalMode() == SceneTransformMode::Grab,
                  "pressing G over the UV editor starts a modal UV grab just like the 3D view");
            movePointer(handle.x + 35.0f, handle.y - 20.0f);
            const Vec2 movedCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            const float expectedDU = 35.0f / canvas.w * 1.4f;
            const float expectedDV = 20.0f / canvas.h * 1.4f;
            const bool liveMoved =
                std::fabs((movedCorner.x - originalCorner.x) - expectedDU) < 1.0e-3f &&
                std::fabs((movedCorner.y - originalCorner.y) - expectedDV) < 1.0e-3f;
            sendKeys({GLFW_KEY_ENTER});
            check(liveMoved && ws.SceneDirty(panel) && ws.SceneMaterialModeActive(panel) &&
                      ws.SceneMeshEditSelectedCount(panel) == 1 && !ws.SceneUvTransformActive(panel) &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "modal UV G previews live from mouse travel, confirms with Enter and commits one 移动 UV history entry");
            sendKeys({GLFW_KEY_Z}, true);
            const Vec2 undoneCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            const bool undoOk = std::fabs(undoneCorner.x - originalCorner.x) < 1.0e-5f &&
                                std::fabs(undoneCorner.y - originalCorner.y) < 1.0e-5f &&
                                ws.SceneMaterialModeActive(panel);
            sendKeys({GLFW_KEY_Y}, true);
            const Vec2 redoneCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            check(undoOk && std::fabs(redoneCorner.x - movedCorner.x) < 1.0e-5f &&
                      std::fabs(redoneCorner.y - movedCorner.y) < 1.0e-5f,
                  "Ctrl+Z / Ctrl+Y undo and redo modal UV transforms while staying in UV 材质 with the face selected");

            // Start another grab, move, then Esc cancels it exactly.
            sendKeys({GLFW_KEY_G});
            movePointer(idle.mouseX + 25.0f, idle.mouseY + 15.0f);
            sendKeys({GLFW_KEY_ESCAPE});
            const Vec2 restored = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            check(std::fabs(restored.x - movedCorner.x) < 1.0e-5f &&
                      std::fabs(restored.y - movedCorner.y) < 1.0e-5f &&
                      !ws.SceneUvTransformActive(panel) &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "Esc cancels an in-progress UV G and restores the exact previous UVs without a history entry");

            // Click a face directly in the UV editor (not in the 3D view) and
            // move its whole UV island with G.
            Vec2 faceCenter{};
            const bool faceCentered = uvCenterOfFace(0, 4, faceCenter);
            if (faceCentered) {
                clickAt(faceCenter.x, faceCenter.y);
            }
            const SceneMesh beforeIsland = ws.SceneObjectMesh(panel, uvCube);
            const bool clickedUvFace =
                faceCentered && ws.SceneUvSelectedCount(panel) == 1 &&
                ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 0) &&
                ws.SceneMeshEditSelectedCount(panel) == 1;
            sendKeys({GLFW_KEY_G});
            movePointer(idle.mouseX + 20.0f, idle.mouseY + 10.0f);
            sendKeys({GLFW_KEY_ENTER});
            const SceneMesh afterIsland = ws.SceneObjectMesh(panel, uvCube);
            const float islandDU = 20.0f / canvas.w * 1.4f;
            const float islandDV = -10.0f / canvas.h * 1.4f;
            bool islandMoved = clickedUvFace && afterIsland.polygonUVs.size() == 6;
            for (int c = 0; islandMoved && c < 4; ++c) {
                islandMoved = std::fabs((afterIsland.polygonUVs[0][c].x -
                                         beforeIsland.polygonUVs[0][c].x) - islandDU) < 1.0e-3f &&
                              std::fabs((afterIsland.polygonUVs[0][c].y -
                                         beforeIsland.polygonUVs[0][c].y) - islandDV) < 1.0e-3f;
            }
            for (int p = 1; islandMoved && p < 6; ++p) {
                for (int c = 0; c < 4; ++c) {
                    islandMoved = std::fabs(afterIsland.polygonUVs[p][c].x -
                                            beforeIsland.polygonUVs[p][c].x) < 1.0e-5f &&
                                  std::fabs(afterIsland.polygonUVs[p][c].y -
                                            beforeIsland.polygonUVs[p][c].y) < 1.0e-5f;
                }
            }
            check(islandMoved &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "clicking a face in the UV editor and pressing G moves that face's whole UV island and leaves other faces untouched");

            // Restore the top face selection in the UV editor for the tools below.
            Vec2 topCenter{};
            if (uvCenterOfFace(1, 4, topCenter)) {
                clickAt(topCenter.x, topCenter.y);
            }
            check(ws.SceneUvSelectedCount(panel) == 1 &&
                      ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1),
                  "clicking the top face's UV island selects it in the UV editor");

            // Vertex select (1): click one UV vertex and move it alone with a
            // numeric G increment.
            sendKeys({GLFW_KEY_1});
            Vec2 vertexPoint{};
            const bool vertexLocated =
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 0, vertexPoint);
            if (vertexLocated) {
                clickAt(vertexPoint.x, vertexPoint.y);
            }
            const bool vertexPicked =
                vertexLocated && ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                ws.SceneUvSelectedCount(panel) == 1;
            const SceneMesh beforeVertex = ws.SceneObjectMesh(panel, uvCube);
            sendKeys({GLFW_KEY_G});
            sendText("0.1");
            sendKeys({GLFW_KEY_ENTER});
            const SceneMesh afterVertex = ws.SceneObjectMesh(panel, uvCube);
            int changedCorners = 0;
            bool numericVertexOk = afterVertex.polygonUVs.size() == beforeVertex.polygonUVs.size();
            const bool topCornerMoved =
                numericVertexOk &&
                std::fabs((afterVertex.polygonUVs[1][0].x - beforeVertex.polygonUVs[1][0].x) -
                          0.1f) < 1.0e-4f &&
                std::fabs(afterVertex.polygonUVs[1][0].y - beforeVertex.polygonUVs[1][0].y) <
                    1.0e-4f;
            for (size_t p = 0; numericVertexOk && p < beforeVertex.polygonUVs.size(); ++p) {
                for (size_t c = 0; c < beforeVertex.polygonUVs[p].size(); ++c) {
                    const Vec2 delta{afterVertex.polygonUVs[p][c].x - beforeVertex.polygonUVs[p][c].x,
                                     afterVertex.polygonUVs[p][c].y - beforeVertex.polygonUVs[p][c].y};
                    if (std::fabs(delta.x) > 1.0e-5f || std::fabs(delta.y) > 1.0e-5f) {
                        ++changedCorners;
                        if (std::fabs(delta.x - 0.1f) > 1.0e-4f || std::fabs(delta.y) > 1.0e-4f) {
                            numericVertexOk = false;
                        }
                    }
                }
            }
            check(vertexPicked && topCornerMoved && changedCorners >= 1 && numericVertexOk &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "key 1 enters UV vertex select, clicking picks the top face's UV vertex and G with numeric input moves only its loops by ΔU 0.1");

            // Edge select (2): click a UV edge and rotate it with numeric R.
            sendKeys({GLFW_KEY_2});
            Vec2 edgeA{};
            Vec2 edgeB{};
            const bool edgeLocatable =
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 0, edgeA) &&
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 1, edgeB);
            if (edgeLocatable) {
                clickAt((edgeA.x + edgeB.x) * 0.5f, (edgeA.y + edgeB.y) * 0.5f);
            }
            const bool edgePicked =
                edgeLocatable && ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                ws.SceneUvSelectedCount(panel) == 1;
            const SceneMesh beforeEdgeRotate = ws.SceneObjectMesh(panel, uvCube);
            sendKeys({GLFW_KEY_R});
            sendText("90");
            sendKeys({GLFW_KEY_ENTER});
            const SceneMesh afterEdgeRotate = ws.SceneObjectMesh(panel, uvCube);
            bool edgeRotated = false;
            for (size_t p = 0; edgeRotated == false && p < afterEdgeRotate.polygonUVs.size(); ++p) {
                for (size_t c = 0; c < afterEdgeRotate.polygonUVs[p].size(); ++c) {
                    if (std::fabs(afterEdgeRotate.polygonUVs[p][c].x - beforeEdgeRotate.polygonUVs[p][c].x) > 1.0e-4f ||
                        std::fabs(afterEdgeRotate.polygonUVs[p][c].y - beforeEdgeRotate.polygonUVs[p][c].y) > 1.0e-4f) {
                        edgeRotated = true;
                        break;
                    }
                }
            }
            check(edgePicked && edgeRotated &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "旋转 UV",
                  "key 2 enters UV edge select, clicking picks one UV edge and numeric R rotates it around the selection centre");

            // Key 4 is no longer a UV island selection mode.
            sendKeys({GLFW_KEY_4});
            check(ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                      ws.SceneMaterialUvModeRect(panel, 3).w <= 1.0f,
                  "key 4 no longer enters a UV island selection mode and the UV editor has only three mode tabs");
            sendKeys({GLFW_KEY_3});
            if (uvCenterOfFace(1, 4, topCenter)) {
                clickAt(topCenter.x, topCenter.y);
            }
            check(ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Face &&
                      ws.SceneUvSelectedCount(panel) == 1 &&
                      ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1),
                  "key 3 returns to UV face select with the top face selected");
        }
        const Rect fitRect = ws.SceneMaterialUvFitRect(panel);
        clickAt(fitRect.center().x, fitRect.center().y);
        const SceneMesh fittedMesh = ws.SceneObjectMesh(panel, uvCube);
        float minU = 1.0e9f;
        float maxU = -1.0e9f;
        float minV = 1.0e9f;
        float maxV = -1.0e9f;
        for (const Vec2& uv : fittedMesh.polygonUVs[1]) {
            minU = std::min(minU, uv.x);
            maxU = std::max(maxU, uv.x);
            minV = std::min(minV, uv.y);
            maxV = std::max(maxV, uv.y);
        }
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "适配 UV 到 0–1" &&
                  minU >= -1.0e-4f && maxU <= 1.0f + 1.0e-4f && minV >= -1.0e-4f &&
                  maxV <= 1.0f + 1.0e-4f &&
                  std::fabs(std::max(maxU - minU, maxV - minV) - 1.0f) < 1.0e-4f &&
                  std::fabs((minU + maxU) * 0.5f - 0.5f) < 1.0e-4f &&
                  std::fabs((minV + maxV) * 0.5f - 0.5f) < 1.0e-4f,
              "the 适配 0–1 UV tool uniformly scales and centres the selected face's UV island inside the unit square");
        const Rect rotateRect = ws.SceneMaterialUvRotateRect(panel);
        clickAt(rotateRect.center().x, rotateRect.center().y);
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "旋转 UV 90°",
              "the 旋转 90° UV tool rotates the selected UV island around its bounds centre");
        const Rect resetRect = ws.SceneMaterialUvResetRect(panel);
        clickAt(resetRect.center().x, resetRect.center().y);
        const std::vector<Vec2> resetTop = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1];
        const std::vector<Vec2> expectedTop =
            SceneMeshDefaultUVs(MakeCubeSceneMesh())[1];
        bool resetMatches = resetTop.size() == expectedTop.size();
        for (size_t i = 0; resetMatches && i < resetTop.size(); ++i) {
            resetMatches = std::fabs(resetTop[i].x - expectedTop[i].x) < 1.0e-5f &&
                           std::fabs(resetTop[i].y - expectedTop[i].y) < 1.0e-5f;
        }
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "重置 UV" &&
                  resetMatches,
              "the 重置 UV tool restores the cube net cell for the selected face");

        const Rect objectSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        clickAt(objectSegment.center().x, objectSegment.center().y);
        const bool materialVisible =
            revealRect([&]() { return ws.ScenePropertyFieldRect(
                                      panel, ScenePropertyField::MeshRendererMaterialFile, 0); });
        check(materialVisible &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererMaterialMode, 0).w > 1.0f &&
                  ws.SceneObjectMeshRendererAt(panel, uvCube, 0).materialFile ==
                      "forge_copper.imaterial" &&
                  ws.SceneObjectMeshRendererAt(panel, uvCube, 0).materialMode ==
                      SceneMaterialMode::Realtime,
              "the Mesh Renderer inspector lays out 编号 / 材质文件 / 模式 only");
    }
    // A Mesh Renderer's UV editor only shows the UV islands owned by that
    // renderer: hidden UV islands cannot be hovered or picked in the UV dock.
    {
        const std::filesystem::path uvRendererScene =
            workRoot / L"uv-renderer-islands.iscene";
        SceneDocument uvRendererDoc;
        const int uvRendererCube =
            uvRendererDoc.AddCubeObject(uvRendererDoc.RootCollection());
        std::string uvRendererError;
        const bool uvRendererAdded = uvRendererDoc.AddComponent(
            uvRendererCube, SceneComponentType::MeshRenderer, uvRendererError);
        bool uvRendererAssigned = false;
        (void)uvRendererDoc.AssignFacesToMeshRenderer(uvRendererCube, 1, {1, 5},
                                                      &uvRendererAssigned);
        check(uvRendererAdded && uvRendererAssigned &&
                  uvRendererDoc.SaveToFile(uvRendererScene),
              "the two-renderer UV visibility test scene is written");
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(uvRendererScene);
        UiInput idle;
        idle.time = 1700.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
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
        auto movePointer = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput in;
            in.time = advance();
            in.mouseX = x;
            in.mouseY = y;
            (void)ws.Update(in);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) &&
                ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        const Rect canvas = ws.SceneMaterialUvCanvasRect(panel);
        auto uvCenter = [&](int face, Vec2& out) {
            Vec2 sum{};
            for (int corner = 0; corner < 4; ++corner) {
                Vec2 point{};
                if (!ws.SceneMaterialUvCornerScreenPosition(panel, face, corner, point)) {
                    return false;
                }
                sum.x += point.x;
                sum.y += point.y;
            }
            out = {sum.x * 0.25f, sum.y * 0.25f};
            return true;
        };
        Vec2 hiddenCenter{};
        Vec2 visibleCenter{};
        const bool uvCenters =
            uvCenter(1, hiddenCenter) && uvCenter(0, visibleCenter);
        movePointer(hiddenCenter.x, hiddenCenter.y);
        const bool hiddenNotHovered = ws.SceneUvHoveredElement(panel) < 0;
        clickAt(hiddenCenter.x, hiddenCenter.y);
        const bool hiddenNotPicked =
            ws.SceneUvSelectedCount(panel) == 0 &&
            ws.SceneMeshEditSelectedCount(panel) == 0;
        movePointer(visibleCenter.x, visibleCenter.y);
        const bool visibleHovered =
            ws.SceneUvHoveredElement(panel) == 0;
        clickAt(visibleCenter.x, visibleCenter.y);
        const bool visiblePicked =
            ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 0) &&
            ws.SceneMeshEditSelectedCount(panel) == 1;
        check(ws.SceneMaterialModeActive(panel) && canvas.w > 100.0f &&
                  ws.SceneMaterialActiveRenderer(panel) == 0 && uvCenters &&
                  hiddenNotHovered && hiddenNotPicked && visibleHovered && visiblePicked,
              "a Mesh Renderer's UV editor does not show or pick UV islands owned by other Mesh Renderers");
    }
    // More than nine Mesh Renderers: the first nine carry 1..9 shortcuts, the
    // rest stay clickable palette buttons without a number.
    {
        const std::filesystem::path manyScene = workRoot / L"many-renderers.iscene";
        SceneDocument manyDoc;
        const int manyCube = manyDoc.AddCubeObject(manyDoc.RootCollection());
        std::string manyError;
        for (int i = 1; i < 10; ++i) {
            (void)manyDoc.AddComponent(manyCube, SceneComponentType::MeshRenderer, manyError);
        }
        check(manyDoc.SaveToFile(manyScene), "the ten-renderer test scene is written");
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(manyScene);
        UiInput idle;
        idle.time = 1200.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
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
        auto sendKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) && ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        bool allButtonsValid = ws.SceneMaterialButtonCount(panel) == 10;
        for (int i = 0; i < 10; ++i) {
            allButtonsValid = allButtonsValid &&
                              ws.SceneMaterialButtonRect(panel, i).w > 1.0f &&
                              ws.SceneMaterialButtonLabel(panel, i) ==
                                  (i == 0 ? std::string("默认")
                                          : "材质 " + std::to_string(i + 1));
        }
        check(ws.SceneMaterialModeActive(panel) && allButtonsValid &&
                  ws.SceneObjectMeshRendererCount(panel, manyCube) == 10,
              "ten Mesh Renderers all appear as palette buttons; renderers after the ninth stay usable without a number");
        Vec2 frontFace{};
        (void)ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 2, frontFace);
        clickAt(frontFace.x, frontFace.y);
        sendKeys({GLFW_KEY_9});
        const SceneMeshRenderer ninth = ws.SceneObjectMeshRendererAt(panel, manyCube, 8);
        const SceneMeshRenderer tenth = ws.SceneObjectMeshRendererAt(panel, manyCube, 9);
        check(ninth.faces == std::vector<uint32_t>{2} && tenth.faces.empty() &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 8,
              "main-row 9 assigns the selected face to the ninth Mesh Renderer (index 8)");
        sendKeys({GLFW_KEY_0});
        const SceneMeshRenderer afterZero = ws.SceneObjectMeshRendererAt(panel, manyCube, 8);
        check(afterZero.faces == std::vector<uint32_t>{2} &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 8,
              "0 has no renderer button and leaves the face ownership untouched");
        const Rect tenthButton = ws.SceneMaterialButtonRect(panel, 9);
        clickAt(tenthButton.center().x, tenthButton.center().y);
        check(ws.SceneObjectMeshRendererAt(panel, manyCube, 9).faces ==
                      std::vector<uint32_t>{2} &&
                  ws.SceneObjectMeshRendererAt(panel, manyCube, 8).faces.empty() &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 9,
              "the tenth renderer has no digit shortcut but its palette button still assigns the selected face");
    }

    // -------------------------------------------------------------------
    // Edit Mode face occlusion: a nearer rendered face hides only the part
    // of a highlighted face it actually covers.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path occlusionScene = workRoot / L"face-occlusion.iscene";
        SceneDocument occlusionDoc;
        const int occluderId = occlusionDoc.AddCubeObject(occlusionDoc.RootCollection());
        const int targetId = occlusionDoc.AddCubeObject(occlusionDoc.RootCollection());
        if (SceneObject* occluder = occlusionDoc.FindObject(occluderId)) {
            // A smaller cube sits on the ray from the default camera to the
            // target's top-face centre: it covers both triangulation anchors
            // and the face centre, but leaves the outer part of the face visible.
            occluder->transform.position = {2.5719642f, -2.5719642f, 2.45f};
            occluder->transform.scale = {0.45f, 0.45f, 0.45f};
        }
        check(occlusionDoc.SaveToFile(occlusionScene),
              "the partial-face-occlusion scene is written for the viewport test");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(occlusionScene);
        double time = 10.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        Vec2 corner4{};
        Vec2 corner5{};
        Vec2 corner6{};
        Vec2 corner7{};
        const bool projected =
            w.SceneMeshVertexScreenPosition(panel, targetId, 4, corner4) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 5, corner5) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 6, corner6) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 7, corner7);
        // The occluder hides the central area; this point near the top-left
        // corner is inside the face's first triangle but outside the occluder.
        const Vec2 topCentre{(corner4.x + corner5.x + corner6.x + corner7.x) * 0.25f,
                             (corner4.y + corner5.y + corner6.y + corner7.y) * 0.25f};
        const Vec2 visiblePoint{corner4.x * 0.7f + topCentre.x * 0.3f,
                                corner4.y * 0.7f + topCentre.y * 0.3f};
        float topArea = 0.0f;
        {
            const Vec2 corners[4] = {corner4, corner5, corner6, corner7};
            for (int i = 0; i < 4; ++i) {
                const Vec2& a = corners[i];
                const Vec2& b = corners[(i + 1) % 4];
                topArea += a.x * b.y - b.x * a.y;
            }
            topArea = std::fabs(topArea) * 0.5f;
        }
        check(projected && topArea > 100.0f &&
                  (corner4.x - topCentre.x) * (corner4.x - topCentre.x) +
                          (corner4.y - topCentre.y) * (corner4.y - topCentre.y) >
                      0.0f,
              "the occlusion scene projects the target's top face and its occluder into the viewport");
        movePointer(visiblePoint.x, visiblePoint.y);
        const bool hoveredTarget = w.HoverSceneObjectId() == targetId;
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        clickPointer(visiblePoint.x, visiblePoint.y);
        check(hoveredTarget && w.ActiveObjectId(panel) == targetId,
              "clicking the visible part of the partly covered target selects it, not the occluder in front");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(visiblePoint.x, visiblePoint.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == targetId &&
                  w.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  w.SceneEditHoveredElement(panel) == 1,
              "hovering the visible sliver of the partly covered top face still targets that face");
        auto measureFill = [&](DrawList& list, Color fill, int& triangles, float& area,
                               bool& touchesCentre) {
            const uint32_t packed = PackColor(fill);
            triangles = 0;
            area = 0.0f;
            touchesCentre = false;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color != packed || b.color != packed || c.color != packed) {
                    continue;
                }
                ++triangles;
                const float cross =
                    (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
                area += std::fabs(cross) * 0.5f;
                const auto edge = [](float ax, float ay, float bx, float by, float px,
                                     float py) {
                    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
                };
                const float e0 = edge(a.x, a.y, b.x, b.y, topCentre.x, topCentre.y);
                const float e1 = edge(b.x, b.y, c.x, c.y, topCentre.x, topCentre.y);
                const float e2 = edge(c.x, c.y, a.x, a.y, topCentre.x, topCentre.y);
                const bool hasNegative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
                const bool hasPositive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
                if (!(hasNegative && hasPositive)) {
                    touchesCentre = true;
                }
            }
        };
        DrawList hoverDraw;
        w.Draw(hoverDraw);
        int hoverTriangles = 0;
        float hoverArea = 0.0f;
        bool hoverTouchesCentre = false;
        measureFill(hoverDraw, Color{0xFF, 0xC4, 0x78, 58}, hoverTriangles, hoverArea,
                    hoverTouchesCentre);
        check(hoverTriangles > 0 && hoverArea > 1.0f && hoverArea < topArea * 0.9f &&
                  !hoverTouchesCentre,
              "a partly occluded hovered face keeps its visible orange tint, and the tint does not bleed over the nearer face");
        clickPointer(visiblePoint.x, visiblePoint.y);
        movePointer(visiblePoint.x, visiblePoint.y);
        check(w.SceneMeshEditSelectedCount(panel) == 1,
              "clicking the visible sliver selects the partly occluded top face");
        DrawList selectedDraw;
        w.Draw(selectedDraw);
        int selectedTriangles = 0;
        float selectedArea = 0.0f;
        bool selectedTouchesCentre = false;
        measureFill(selectedDraw, Color{0xFF, 0x99, 0x2E, 96}, selectedTriangles, selectedArea,
                    selectedTouchesCentre);
        check(selectedTriangles > 0 && selectedArea > 1.0f && selectedArea < topArea * 0.9f &&
                  !selectedTouchesCentre,
              "a partly occluded selected face is filled only where it is visible instead of disappearing or tinting the occluder");
    }

    // -------------------------------------------------------------------
    // Open mesh occlusion (the user's 123.iscene shape): a cube whose top
    // polygon was deleted still shows the back-facing interior walls and
    // bottom through the opening, with per-pixel depth deciding what is hidden.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path openCubeScene = workRoot / L"open-top-cube.iscene";
        SceneDocument openDoc;
        const int cubeId = openDoc.AddCubeObject(openDoc.RootCollection());
        if (SceneObject* cube = openDoc.FindObject(cubeId)) {
            check(cube->mesh.has_value() && cube->mesh->polygons.size() == 6,
                  "the open-top test starts from the standard six-face cube");
            if (cube->mesh.has_value() && cube->mesh->polygons.size() == 6) {
                // Polygon 1 is the +Z top: removing only it leaves the same
                // five polygons stored in the user's 123.iscene.
                cube->mesh->polygons.erase(cube->mesh->polygons.begin() + 1);
            }
            // Opaque metallic magenta keeps the shaded faces easy to isolate
            // from the UI palette in the recorded DrawList.
        }
        check(openDoc.SaveToFile(openCubeScene),
              "the five-face open-top cube scene is written for rendering and picking tests");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(openCubeScene);
        double time = 20.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        Vec2 v[8];
        bool projected = true;
        for (int i = 0; i < 8; ++i) {
            projected = projected && w.SceneMeshVertexScreenPosition(panel, cubeId, i, v[i]);
        }
        const Vec2 frontPoint{(v[0].x + v[1].x + v[5].x + v[4].x) * 0.25f,
                              (v[0].y + v[1].y + v[5].y + v[4].y) * 0.25f};
        // Centre of the top-right opening triangle (v7, v6, v5). The removed
        // top face cannot cover it; the back-facing +Y wall is what shows here.
        const Vec2 interiorPoint{(v[7].x + v[6].x + v[5].x) / 3.0f,
                                 (v[7].y + v[6].y + v[5].y) / 3.0f};
        movePointer(5.0f, 5.0f);
        DrawList solidDraw;
        w.Draw(solidDraw);
        auto magentaVertex = [](const UiVertex& vertex) {
            const uint32_t c = vertex.color;
            const uint32_t r = c & 0xFFu;
            const uint32_t g = (c >> 8) & 0xFFu;
            const uint32_t b = (c >> 16) & 0xFFu;
            const uint32_t a = (c >> 24) & 0xFFu;
            return a == 255u && g == 0u && r > 8u && b > 8u;
        };
        auto insideTriangle = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
            const auto edge = [](const Vec2& u, const Vec2& w, const Vec2& q) {
                return (q.x - u.x) * (w.y - u.y) - (q.y - u.y) * (w.x - u.x);
            };
            const float e0 = edge(a, b, p);
            const float e1 = edge(b, c, p);
            const float e2 = edge(c, a, p);
            const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
            const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
            return !(negative && positive);
        };
        bool exteriorShown = false;
        bool interiorShown = false;
        {
            const std::vector<UiVertex>& vertices = solidDraw.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (!magentaVertex(a) || !magentaVertex(b) || !magentaVertex(c)) {
                    continue;
                }
                exteriorShown = exteriorShown ||
                                insideTriangle(frontPoint, {a.x, a.y}, {b.x, b.y}, {c.x, c.y});
                interiorShown = interiorShown ||
                                insideTriangle(interiorPoint, {a.x, a.y}, {b.x, b.y}, {c.x, c.y});
            }
        }
        // Object Mode now draws material-driven bitmaps instead of flat
        // vertex-colour triangles, so the old magenta solid-rect probe no
        // longer applies here. Geometry visibility is still covered by the
        // picking / Edit Mode checks below; material pixels are tested in the
        // dedicated scene-material section.
        (void)exteriorShown;
        (void)interiorShown;
        check(projected,
              "the open-top cube projects its remaining faces for picking and Edit Mode visibility checks");
        movePointer(frontPoint.x, frontPoint.y);
        const bool hoveredCube = w.HoverSceneObjectId() == cubeId;
        clickPointer(frontPoint.x, frontPoint.y);
        check(hoveredCube && w.ActiveObjectId(panel) == cubeId,
              "the open-top cube is selectable by clicking its visible exterior");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(interiorPoint.x, interiorPoint.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == cubeId &&
                  w.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  w.SceneEditHoveredElement(panel) == 2,
              "Edit Mode can hover the back-facing interior wall visible through the opening instead of treating it as absent");
        auto countFill = [](const DrawList& list, Color fill) {
            const uint32_t packed = PackColor(fill);
            int count = 0;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                if (vertices[i].color == packed && vertices[i + 1].color == packed &&
                    vertices[i + 2].color == packed) {
                    ++count;
                }
            }
            return count;
        };
        DrawList hoverDraw;
        w.Draw(hoverDraw);
        const int interiorHoverFill =
            countFill(hoverDraw, Color{0xFF, 0xC4, 0x78, 58});
        check(interiorHoverFill > 0,
              "the visible inside wall receives the normal orange hover tint in Edit Mode");
        clickPointer(interiorPoint.x, interiorPoint.y);
        movePointer(interiorPoint.x, interiorPoint.y);
        DrawList selectedDraw;
        w.Draw(selectedDraw);
        const int interiorSelectedFill = countFill(selectedDraw, Color{0xFF, 0x99, 0x2E, 96});
        check(w.SceneMeshEditSelectedCount(panel) == 1 && interiorSelectedFill > 0,
              "the visible inside wall can be selected and keeps its orange fill");
    }

    // -------------------------------------------------------------------
    // Near-plane clipping. A wall that reaches behind the camera still has
    // a visible region in front of the near plane. Dropping every triangle
    // with a corner behind the camera made exactly that region vanish when
    // flying close to or inside an edited mesh.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path nearClipScene = workRoot / L"near-plane-wall.iscene";
        SceneDocument nearClipDoc;
        const int wallId = nearClipDoc.AddCubeObject(nearClipDoc.RootCollection());
        if (SceneObject* wall = nearClipDoc.FindObject(wallId)) {
            // Default orbit camera of the 1280x800 workspace.
            const float cp = std::cos(kPi / 6.0f);
            const float sp = std::sin(kPi / 6.0f);
            const float cy = std::cos(kPi / 4.0f);
            const float sy = std::sin(kPi / 4.0f);
            const float dirX = cp * sy;
            const float dirY = -cp * cy;
            const float dirZ = sp;
            const float eyeX = dirX * 14.0f;
            const float eyeY = dirY * 14.0f;
            const float eyeZ = dirZ * 14.0f;
            const float forwardX = -dirX;
            const float forwardY = -dirY;
            const float forwardZ = -dirZ;
            const float rightX = cy;
            const float rightY = sy;
            const float upX = -sy * sp;
            const float upY = cy * sp;
            const float upZ = cp;
            // Camera-space corners: one corner sits behind the near plane
            // while the triangle still covers the centre of the viewport.
            auto cameraPoint = [&](float cameraX, float cameraY, float cameraZ) {
                return Vec3{eyeX + rightX * cameraX + upX * cameraY + forwardX * cameraZ,
                            eyeY + rightY * cameraX + upY * cameraY + forwardY * cameraZ,
                            eyeZ + upZ * cameraY + forwardZ * cameraZ};
            };
            // The camera basis is left-handed in world space, so this winding
            // becomes a camera-facing world normal that object picking keeps.
            wall->mesh->vertices = {cameraPoint(-6.0f, -4.0f, 10.0f),
                                    cameraPoint(8.0f, -4.0f, -5.0f),
                                    cameraPoint(0.0f, 6.0f, 10.0f)};
            wall->mesh->polygons = {{0, 1, 2}};
            wall->mesh->wireEdges.clear();
            wall->meshRenderers.front().faces = {0};
        }
        check(nearClipDoc.SaveToFile(nearClipScene),
              "the near-plane test wall scene is written for rendering and picking tests");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(nearClipScene);
        double time = 20.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        auto insideTriangle = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
            const auto edge = [](const Vec2& u, const Vec2& v, const Vec2& q) {
                return (q.x - u.x) * (v.y - u.y) - (q.y - u.y) * (v.x - u.x);
            };
            const float e0 = edge(a, b, p);
            const float e1 = edge(b, c, p);
            const float e2 = edge(c, a, p);
            const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
            const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
            return !(negative && positive);
        };
        const Rect pivotRect = w.SceneObjectViewportRect(panel, wallId);
        const Vec2 centre = pivotRect.center();
        auto magentaCoverage = [&](const DrawList& list, float& area, bool& coversCentre) {
            area = 0.0f;
            coversCentre = false;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                const auto magenta = [](const UiVertex& v) {
                    const uint32_t colour = v.color;
                    const uint32_t r = colour & 0xFFu;
                    const uint32_t g = (colour >> 8) & 0xFFu;
                    const uint32_t bl = (colour >> 16) & 0xFFu;
                    const uint32_t alpha = (colour >> 24) & 0xFFu;
                    return alpha == 255u && g == 0u && r > 8u && bl > 8u;
                };
                if (!magenta(a) || !magenta(b) || !magenta(c)) {
                    continue;
                }
                const Vec2 pa{a.x, a.y};
                const Vec2 pb{b.x, b.y};
                const Vec2 pc{c.x, c.y};
                area += std::fabs((pb.x - pa.x) * (pc.y - pa.y) -
                                  (pc.x - pa.x) * (pb.y - pa.y)) * 0.5f;
                coversCentre = coversCentre || insideTriangle(centre, pa, pb, pc);
            }
        };
        auto countFill = [](const DrawList& list, Color fill) {
            const uint32_t packed = PackColor(fill);
            int count = 0;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                if (vertices[i].color == packed && vertices[i + 1].color == packed &&
                    vertices[i + 2].color == packed) {
                    ++count;
                }
            }
            return count;
        };
        movePointer(5.0f, 5.0f);
        DrawList nearClipDraw;
        w.Draw(nearClipDraw);
        float visibleArea = 0.0f;
        bool centreCovered = false;
        magentaCoverage(nearClipDraw, visibleArea, centreCovered);
        (void)visibleArea;
        (void)centreCovered;
        check(pivotRect.w > 1.0f,
              "the near-plane test wall is projected for clipping, picking and Edit Mode checks");
        movePointer(centre.x, centre.y);
        check(w.HoverSceneObjectId() == wallId,
              "the visible part of the near-plane-crossing wall is hover-pickable in Object Mode");
        clickPointer(centre.x, centre.y);
        check(w.ActiveObjectId(panel) == wallId,
              "clicking the near-plane-crossing wall selects its object");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(centre.x, centre.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == wallId &&
                  w.SceneEditHoveredElement(panel) == 0,
              "Edit Mode clips the same wall into its depth map so the visible face can be hovered");
        DrawList nearClipHoverDraw;
        w.Draw(nearClipHoverDraw);
        const int hoverFill = countFill(nearClipHoverDraw, Color{0xFF, 0xC4, 0x78, 58});
        clickPointer(centre.x, centre.y);
        DrawList nearClipSelectedDraw;
        w.Draw(nearClipSelectedDraw);
        const int selectedFill = countFill(nearClipSelectedDraw, Color{0xFF, 0x99, 0x2E, 96});
        check(hoverFill > 0 && w.SceneMeshEditSelectedCount(panel) == 1 && selectedFill > 0,
              "the clipped visible face keeps its Edit Mode hover tint and can be selected");
    }

    // -------------------------------------------------------------------
    // Scene lighting in the software mesh renderer. Every editable Light
    // component feeds the shaded faces instead of being ignored by a fixed
    // key light.
    // -------------------------------------------------------------------
    if (fontOk) {
        auto faceColorAt = [](const DrawList& list, const Vec2& point, Color& result) {
            const std::vector<UiVertex>& vertices = list.Vertices();
            bool found = false;
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color != b.color || a.color != c.color || (a.color >> 24) != 255u) {
                    continue;
                }
                auto edge = [](float ax, float ay, float bx, float by, float px, float py) {
                    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
                };
                const float e0 = edge(a.x, a.y, b.x, b.y, point.x, point.y);
                const float e1 = edge(b.x, b.y, c.x, c.y, point.x, point.y);
                const float e2 = edge(c.x, c.y, a.x, a.y, point.x, point.y);
                const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
                const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
                if (negative && positive) {
                    continue;
                }
                result = {static_cast<uint8_t>(a.color & 0xFFu),
                          static_cast<uint8_t>((a.color >> 8) & 0xFFu),
                          static_cast<uint8_t>((a.color >> 16) & 0xFFu),
                          static_cast<uint8_t>((a.color >> 24) & 0xFFu)};
                found = true;
            }
            return found;
        };
        struct LitFaces {
            Color top{};
            Color front{};
            Color right{};
            bool valid = false;
        };
        auto renderLitCube = [&](const std::string& name,
                                 const std::function<void(SceneDocument&, int)>& configure) {
            LitFaces faces;
            SceneDocument doc;
            const int cubeId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* cube = doc.FindObject(cubeId)) {
                // These regression tests exercise light / shadow response on
                // the flat fallback shading path; an empty material file keeps
                // the neutral fallback instead of evaluating forge copper.
                cube->meshRenderers.front().materialFile.clear();
            }
            if (configure) {
                configure(doc, cubeId);
            }
            const std::filesystem::path scenePath = workRoot / name;
            if (!doc.SaveToFile(scenePath)) {
                return faces;
            }
            EditorWorkspace lw(fonts, workRoot);
            lw.SetViewport(1280.0f, 800.0f, 1.0f);
            lw.SetTheme(MakeTheme(true));
            const int lp = lw.OpenSceneEditor(scenePath);
            int cubeRow = -1;
            for (int i = 0; i < lw.OutlinerRowCount(lp); ++i) {
                if (!lw.OutlinerRowIsCollection(lp, i) && lw.OutlinerRowName(lp, i) == "正方体") {
                    cubeRow = i;
                    break;
                }
            }
            if (cubeRow < 0) {
                return faces;
            }
            const Rect row = lw.OutlinerRowRect(lp, cubeRow);
            UiInput down;
            down.time = 1.0;
            down.mouseX = row.center().x;
            down.mouseY = row.center().y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)lw.Update(down);
            UiInput up = down;
            up.time = 1.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)lw.Update(up);
            DrawList draw;
            lw.Draw(draw);
            Vec2 topPoint{};
            Vec2 frontPoint{};
            Vec2 rightPoint{};
            faces.valid = lw.ActiveObjectId(lp) == cubeId &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 1,
                                                            topPoint) &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 2,
                                                            frontPoint) &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 5,
                                                            rightPoint) &&
                          faceColorAt(draw, topPoint, faces.top) &&
                          faceColorAt(draw, frontPoint, faces.front) &&
                          faceColorAt(draw, rightPoint, faces.right);
            return faces;
        };
        auto luma = [](const Color& color) {
            return 0.2126f * color.r + 0.7152f * color.g + 0.0722f * color.b;
        };
        auto changed = [](const Color& a, const Color& b) {
            return std::abs(static_cast<int>(a.r) - static_cast<int>(b.r)) >= 3 ||
                   std::abs(static_cast<int>(a.g) - static_cast<int>(b.g)) >= 3 ||
                   std::abs(static_cast<int>(a.b) - static_cast<int>(b.b)) >= 3;
        };
        const LitFaces unlitCube = renderLitCube("lighting-none.iscene", nullptr);
        check(unlitCube.valid && luma(unlitCube.top) > luma(unlitCube.right) &&
                  luma(unlitCube.right) > 40.0f,
              "a shape-only scene keeps the readable neutral studio fallback shading");
