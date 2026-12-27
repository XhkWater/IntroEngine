        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!uiWs.SceneDirty(cp) && uiWs.PanelTitleAt(0) == "camera-sphere-ui.iscene",
              "Ctrl+S saves the edited camera and clears the dirty marker");
        {
            std::ifstream in(cameraUiScene, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            const std::string saved = buffer.str();
            check(saved.find("\"name\": \"相机\"") != std::string::npos &&
                      saved.find("\"type\": \"Camera\"") != std::string::npos &&
                      saved.find("\"components\": [\n        \"Transform\",\n        \"Camera\"\n      ]") !=
                          std::string::npos &&
                      saved.find("\"backgroundColor\": [") != std::string::npos &&
                      saved.find("\"projection\": \"Perspective\"") != std::string::npos &&
                      saved.find("\"fieldOfView\": 75") != std::string::npos &&
                      saved.find("\"orthographicSize\": 7.5") != std::string::npos &&
                      saved.find("\"nearClipPlane\": 0.25") != std::string::npos &&
                      saved.find("\"farClipPlane\": 250") != std::string::npos &&
                      saved.find("\"clearFlags\"") == std::string::npos &&
                      saved.find("\"cullingMask\"") == std::string::npos &&
                      saved.find("\"depth\"") == std::string::npos &&
                      saved.find("\"renderingPath\"") == std::string::npos &&
                      saved.find("\"allowHDR\"") == std::string::npos &&
                      saved.find("\"allowMSAA\"") == std::string::npos &&
                      saved.find("\"occlusionCulling\"") == std::string::npos,
                  "the saved .iscene stores the edited Camera inside components: [Transform, Camera] with only the kept camera fields");
        }

        // ---- Viewport right-click -> 添加 flyout also creates a fresh camera ----
        rightClickAt(viewX, viewY);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "添加",
              "right-clicking the viewport reopens the scene context menu for the camera shape test");
        {
            const Rect addItem = uiWs.ActionMenuItemRect(0);
            moveTo(addItem.center().x, addItem.center().y);
            check(uiWs.ActionSubmenuOpen() && uiWs.ActionSubmenuLabelAt(0) == "空物体" &&
                      uiWs.ActionSubmenuLabelAt(1) == "光源" &&
                      uiWs.ActionSubmenuLabelAt(2) == "形状" &&
                      uiWs.ActionSubmenuLabelAt(3) == "相机" &&
                      uiWs.ActionSubmenuLabelAt(4).empty(),
                  "the viewport 添加 flyout lists the ungrouped 相机 alongside 空物体");
            const Rect cameraChoice = uiWs.ActionSubmenuItemRect(3);
            clickAt(cameraChoice.center().x, cameraChoice.center().y);
        }
        const int cameraSecond = uiWs.ActiveObjectId(cp);
        check(cameraSecond >= 0 && cameraSecond != cameraId &&
                  uiWs.SceneObjectName(cp, cameraSecond) == "相机.001" &&
                  uiWs.SceneObjectCount(cp) == 2 &&
                  uiWs.SceneObjectComponentCount(cp, cameraSecond) == 2 &&
                  camNearly(uiCamera().fieldOfView, 60.0f) &&
                  camNearly(uiCamera().nearClipPlane, 0.3f) && uiWs.SceneDirty(cp) &&
                  historyLabel() == "添加相机",
              "choosing 相机 from the viewport right-click menu adds another uniquely named default camera");

        // ---- 形状 -> 球体 through the new-object menu ---------------------------
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "空物体" &&
                  uiWs.ActionMenuLabelAt(1) == "光源" &&
                  uiWs.ActionMenuLabelAt(2) == "形状" &&
                  uiWs.ActionMenuLabelAt(3) == "相机" &&
                  uiWs.ActionMenuLabelAt(4).empty(),
              "the new-object chooser is ready to add a sphere from the 形状 category");
        {
            const Rect shapeCategory = uiWs.ActionMenuItemRect(2);
            moveTo(shapeCategory.center().x, shapeCategory.center().y);
            check(uiWs.ActionSubmenuOpen() && uiWs.ActionSubmenuLabelAt(0) == "正方体" &&
                      uiWs.ActionSubmenuLabelAt(1) == "球体" &&
                      uiWs.ActionSubmenuLabelAt(2).empty() && !uiWs.ActionChildMenuOpen(),
                  "hovering 形状 opens its flyout listing 正方体 and the new 球体 shape");
            const Rect sphereChoice = uiWs.ActionSubmenuItemRect(1);
            clickAt(sphereChoice.center().x, sphereChoice.center().y);
        }
        const int sphereUi = uiWs.ActiveObjectId(cp);
        const SceneMesh uiSphereMesh = uiWs.SceneObjectMesh(cp, sphereUi);
        bool uiSphereTriangles = uiSphereMesh.polygons.size() == 960u;
        for (const std::vector<uint32_t>& face : uiSphereMesh.polygons) {
            uiSphereTriangles = uiSphereTriangles && face.size() == 3;
        }
        check(sphereUi >= 0 && sphereUi != cameraSecond &&
                  uiWs.SceneObjectName(cp, sphereUi) == "球体" &&
                  uiWs.SceneObjectCount(cp) == 3 &&
                  uiWs.SceneObjectComponentCount(cp, sphereUi) == 3 &&
                  uiWs.SceneObjectHasMesh(cp, sphereUi) &&
                  uiWs.SceneObjectHasMeshRenderer(cp, sphereUi) &&
                  !uiWs.SceneObjectHasCamera(cp, sphereUi) &&
                  !uiWs.SceneObjectHasLight(cp, sphereUi) && uiSphereMesh.vertices.size() == 482u &&
                  uiSphereTriangles && uiWs.SceneDirty(cp) && historyLabel() == "添加球体",
              "choosing 球体 from 形状 creates a selected 球体 with Transform + Mesh + Mesh Renderer built from 482 vertices and 960 triangles, recording 添加球体");
        {
            const Rect sphereIcon = uiWs.SceneObjectViewportRect(cp, sphereUi);
            // The two cameras sit at the origin too, so probe the visible
            // surface slightly off-centre, outside their on-top marker radius.
            moveTo(sphereIcon.center().x + 24.0f, sphereIcon.center().y);
            check(sphereIcon.w > 1.0f && uiWs.HoverSceneObjectId() == sphereUi,
                  "the new triangle sphere is shaded and pickable in the 3D viewport");
        }
        {
            DrawList sphereProbe;
            uiWs.Draw(sphereProbe);
            check(!sphereProbe.Vertices().empty() && !sphereProbe.Commands().empty(),
                  "the triangle sphere draws through the real textured raster path without errors");
        }
        sendKeys({GLFW_KEY_S}, true, false, false);
        {
            std::ifstream in(cameraUiScene, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            const std::string saved = buffer.str();
            check(!uiWs.SceneDirty(cp) &&
                      saved.find("\"name\": \"球体\"") != std::string::npos &&
                      saved.find("\"type\": \"Sphere\"") != std::string::npos &&
                      saved.find("\"name\": \"相机.001\"") != std::string::npos &&
                      saved.find("\"polygons\": [") != std::string::npos,
                  "Ctrl+S persists the triangle sphere alongside both cameras in the scene file");
        }
    }

    // -------------------------------------------------------------------
    // Blender-style 右键 -> 平滑着色 / 平直着色 and the white solid
    // material that new 形状 objects use by default.
    // -------------------------------------------------------------------
    if (fontOk) {
        auto sampleDrawColor = [](const DrawList& list, const Vec2& point, Color& result) {
            for (auto it = list.Images().rbegin(); it != list.Images().rend(); ++it) {
                const DrawImage& image = *it;
                if (image.width == 0 || image.height == 0 || image.rect.w <= 0.0f ||
                    image.rect.h <= 0.0f || !image.rect.contains(point.x, point.y)) {
                    continue;
                }
                const float nx = (point.x - image.rect.x) / image.rect.w;
                const float ny = (point.y - image.rect.y) / image.rect.h;
                const int px = std::clamp(static_cast<int>(nx * image.width), 0,
                                          static_cast<int>(image.width) - 1);
                const int py = std::clamp(static_cast<int>(ny * image.height), 0,
                                          static_cast<int>(image.height) - 1);
                const Color& pixel = image.pixels[static_cast<size_t>(py) * image.width + px];
                if (pixel.a == 0) {
                    continue;
                }
                result = pixel;
                return true;
            }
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

        // ---- New 形状 objects use the built-in white solid material ----
        {
            SceneDocument solidDoc;
            const int solidCube = solidDoc.AddCubeObject(solidDoc.RootCollection());
            const int solidSphere = solidDoc.AddSphereObject(solidDoc.RootCollection());
            const int solidEmpty = solidDoc.AddEmptyObject(solidDoc.RootCollection());
            std::string solidError;
            const bool addedRenderer =
                solidDoc.AddComponent(solidEmpty, SceneComponentType::MeshRenderer, solidError);
            const SceneObject* solidCubeObject = solidDoc.FindObject(solidCube);
            const SceneObject* solidSphereObject = solidDoc.FindObject(solidSphere);
            const SceneObject* solidEmptyObject = solidDoc.FindObject(solidEmpty);
            check(solidCubeObject && solidSphereObject && solidEmptyObject && addedRenderer &&
                      solidCubeObject->meshRenderers.size() == 1 &&
                      solidSphereObject->meshRenderers.size() == 1 &&
                      solidEmptyObject->meshRenderers.size() == 1 &&
                      solidCubeObject->meshRenderers.front().materialFile.empty() &&
                      solidSphereObject->meshRenderers.front().materialFile.empty() &&
                      solidEmptyObject->meshRenderers.front().materialFile.empty() &&
                      solidCubeObject->meshRenderers.front().materialMode ==
                          SceneMaterialMode::Realtime &&
                      solidSphereObject->meshRenderers.front().materialMode ==
                          SceneMaterialMode::Realtime &&
                      solidCubeObject->mesh->smoothShading == false &&
                      solidSphereObject->mesh->smoothShading == false &&
                      solidDoc.ToJson().find("smoothShading") == std::string::npos,
                  "new 正方体 / 球体 / Mesh Renderer default to no material file (built-in white solid material, flat shaded) instead of forge_copper");
            if (solidCubeObject && solidSphereObject) {
                const std::string solidJson = solidDoc.ToJson();
                check(solidJson.find("\"materialFile\": \"\"") != std::string::npos &&
                          solidJson.find("\"materialFile\": \"forge_copper.imaterial\"") ==
                              std::string::npos,
                      "new shapes serialize an empty materialFile so reopening them keeps the white solid material");
                SceneDocument solidReloaded;
                const bool solidLoaded = solidReloaded.LoadFromJson(solidJson);
                const SceneObject* reloadedCube = solidReloaded.FindObject(solidCube);
                const SceneObject* reloadedSphere = solidReloaded.FindObject(solidSphere);
                check(solidLoaded && reloadedCube && reloadedSphere &&
                          reloadedCube->meshRenderers.front().materialFile.empty() &&
                          reloadedSphere->meshRenderers.front().materialFile.empty(),
                      "white-material shapes round-trip through .iscene without gaining a material binding");
            }

            // Render a freshly created cube on its own: every face should be
            // the neutral bright white solid colour, not the orange of the
            // sample copper. Selecting it from the outliner exposes the same
            // projected face centres other lighting tests sample.
            SceneDocument whiteRenderDoc;
            const int whiteCube = whiteRenderDoc.AddCubeObject(whiteRenderDoc.RootCollection());
            const std::filesystem::path solidScenePath = workRoot / L"white-solid-default.iscene";
            const bool solidSaved = whiteRenderDoc.SaveToFile(solidScenePath);
            EditorWorkspace solidWs(fonts, workRoot);
            solidWs.SetViewport(1280.0f, 800.0f, 1.0f);
            solidWs.SetTheme(MakeTheme(true));
            const int solidPanel = solidWs.OpenSceneEditor(solidScenePath);
            UiInput solidIdle;
            solidIdle.time = 20000.0;
            solidIdle.mouseX = 640.0f;
            solidIdle.mouseY = 400.0f;
            (void)solidWs.Update(solidIdle);
            auto solidClickAt = [&](float x, float y) {
                UiInput down = solidIdle;
                down.time += 0.05;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)solidWs.Update(down);
                UiInput up = down;
                up.time += 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)solidWs.Update(up);
                solidIdle.time = up.time;
            };
            bool solidRowClicked = false;
            for (int row = 0; row < solidWs.OutlinerRowCount(solidPanel); ++row) {
                if (!solidWs.OutlinerRowIsCollection(solidPanel, row) &&
                    solidWs.OutlinerRowName(solidPanel, row) == "正方体") {
                    const Rect rowRect = solidWs.OutlinerRowRect(solidPanel, row);
                    solidClickAt(rowRect.center().x, rowRect.center().y);
                    solidRowClicked = true;
                    break;
                }
            }
            DrawList solidDraw;
            solidWs.Draw(solidDraw);
            Vec2 topPoint{};
            Vec2 frontPoint{};
            Vec2 rightPoint{};
            Color topColor{};
            Color frontColor{};
            Color rightColor{};
            const bool sampledSolid =
                solidSaved && solidPanel >= 0 && solidRowClicked &&
                solidWs.ActiveObjectId(solidPanel) == whiteCube &&
                solidWs.SceneMeshElementScreenPosition(solidPanel, SceneMeshSelectMode::Face, 1,
                                                       topPoint) &&
                solidWs.SceneMeshElementScreenPosition(solidPanel, SceneMeshSelectMode::Face, 2,
                                                       frontPoint) &&
                solidWs.SceneMeshElementScreenPosition(solidPanel, SceneMeshSelectMode::Face, 5,
                                                       rightPoint) &&
                sampleDrawColor(solidDraw, topPoint, topColor) &&
                sampleDrawColor(solidDraw, frontPoint, frontColor) &&
                sampleDrawColor(solidDraw, rightPoint, rightColor);
            const auto solidLuma = [](const Color& c) {
                return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
            };
            const auto neutralBright = [&](const Color& c) {
                const int high = std::max({c.r, c.g, c.b});
                const int low = std::min({c.r, c.g, c.b});
                return solidLuma(c) > 55.0f && high - low <= 28;
            };
            check(sampledSolid && neutralBright(topColor) && neutralBright(frontColor) &&
                      neutralBright(rightColor) && solidLuma(topColor) > 150.0f &&
                      !solidDraw.Vertices().empty(),
                  "an untouched new 正方体 renders with the bright neutral white solid material (Blender solid-mode look), not a material-file texture");
            const auto solidRuntime =
                solidPanel >= 0 && solidWs.SceneHasObject(solidPanel, whiteCube)
                    ? solidWs.SceneRendererMaterialRuntime(solidPanel, whiteCube)
                    : nullptr;
            check(solidRuntime && !solidRuntime->valid &&
                      solidRuntime->status == "未指定材质文件",
                  "the Mesh Renderer inspector reports 未指定材质文件 for a new white-material shape");
            // A material bound explicitly still works as before: the sample
            // copper material draws through the textured bitmap path.
            if (SceneObject* boundCube = whiteRenderDoc.FindObject(whiteCube)) {
                boundCube->meshRenderers.front().materialFile = "forge_copper.imaterial";
            }
            const std::filesystem::path boundScenePath = workRoot / L"white-solid-bound.iscene";
            const bool boundSaved = whiteRenderDoc.SaveToFile(boundScenePath);
            EditorWorkspace boundWs(fonts, workRoot);
            boundWs.SetViewport(1280.0f, 800.0f, 1.0f);
            boundWs.SetTheme(MakeTheme(true));
            const int boundPanel = boundWs.OpenSceneEditor(boundScenePath);
            UiInput boundIdle = solidIdle;
            boundIdle.time += 1.0;
            (void)boundWs.Update(boundIdle);
            DrawList boundDraw;
            boundWs.Draw(boundDraw);
            check(boundSaved && boundPanel >= 0 && !boundDraw.Images().empty(),
                  "explicitly binding forge_copper.imaterial to a shape still renders through the textured material path");
            double boundTime = boundIdle.time;
            const auto boundMoveTo = [&](float x, float y) {
                boundIdle.mouseX = x;
                boundIdle.mouseY = y;
                UiInput hover = boundIdle;
                hover.time = boundTime += 0.05;
                (void)boundWs.Update(hover);
            };
            const auto boundClickAt = [&](float x, float y) {
                boundMoveTo(x, y);
                UiInput down = boundIdle;
                down.time = boundTime += 0.05;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)boundWs.Update(down);
                UiInput up = down;
                up.time = boundTime += 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)boundWs.Update(up);
            };
            const auto boundKeys = [&](std::vector<int> keys) {
                UiInput in = boundIdle;
                in.time = boundTime += 0.05;
                in.keys = std::move(keys);
                (void)boundWs.Update(in);
            };
            for (int row = 0; row < boundWs.OutlinerRowCount(boundPanel); ++row) {
                if (!boundWs.OutlinerRowIsCollection(boundPanel, row) &&
                    boundWs.OutlinerRowName(boundPanel, row) == "正方体") {
                    const Rect rowRect = boundWs.OutlinerRowRect(boundPanel, row);
                    boundClickAt(rowRect.center().x, rowRect.center().y);
                    break;
                }
            }
            DrawList boundObjectDraw;
            if (boundPanel >= 0) {
                boundWs.Draw(boundObjectDraw);
            }
            Vec2 boundTop{};
            Color boundObjectColor{};
            Color boundEditColor{};
            const bool boundProjected =
                boundPanel >= 0 && boundWs.ActiveObjectId(boundPanel) == whiteCube &&
                boundWs.SceneMeshElementScreenPosition(boundPanel, SceneMeshSelectMode::Face, 1,
                                                       boundTop) &&
                sampleDrawColor(boundObjectDraw, boundTop, boundObjectColor);
            const Rect boundPanelRect = boundPanel >= 0 ? boundWs.PanelRect(boundPanel) : Rect{};
            boundMoveTo(boundPanelRect.x + boundPanelRect.w * 0.27f,
                        boundPanelRect.y + 280.0f);
            boundKeys({GLFW_KEY_TAB});
            DrawList boundEditDraw;
            if (boundPanel >= 0) {
                boundWs.Draw(boundEditDraw);
            }
            const bool boundEditMode =
                boundPanel >= 0 && boundWs.SceneEditModeActive(boundPanel) &&
                boundWs.SceneEditObjectId(boundPanel) == whiteCube;
            const bool boundEditSample =
                sampleDrawColor(boundEditDraw, boundTop, boundEditColor);
            const auto materialColored = [](const Color& color) {
                const int high = std::max({color.r, color.g, color.b});
                const int low = std::min({color.r, color.g, color.b});
                return high - low > 25;
            };
            check(boundProjected && boundEditMode && boundEditSample &&
                      !boundEditDraw.Images().empty() && materialColored(boundObjectColor) &&
                      materialColored(boundEditColor),
                  "entering Edit Mode keeps a material-bound object textured and coloured through the material bitmap path instead of replacing it with an untextured neutral surface");
        }

        // ---- Right-click 平滑着色 / 平直着色, history and persistence ----
        {
            const std::filesystem::path smoothScenePath = workRoot / L"shade-smooth.iscene";
            SceneDocument smoothDoc;
            const int cubeId = smoothDoc.AddCubeObject(smoothDoc.RootCollection());
            const bool smoothDocSaved = smoothDoc.SaveToFile(smoothScenePath);
            EditorWorkspace sw(fonts, workRoot);
            sw.SetViewport(1280.0f, 800.0f, 1.0f);
            sw.SetTheme(MakeTheme(true));
            const int sp = sw.OpenSceneEditor(smoothScenePath);
            UiInput sidle;
            sidle.time = 21000.0;
            sidle.mouseX = 640.0f;
            sidle.mouseY = 400.0f;
            (void)sw.Update(sidle);
            double stime = sidle.time;
            auto sAdvance = [&]() {
                stime += 0.05;
                return stime;
            };
            auto sMove = [&](float x, float y) {
                sidle.mouseX = x;
                sidle.mouseY = y;
                UiInput hover = sidle;
                hover.time = sAdvance();
                (void)sw.Update(hover);
            };
            auto sClick = [&](float x, float y, bool right = false) {
                sidle.mouseX = x;
                sidle.mouseY = y;
                UiInput down = sidle;
                down.time = sAdvance();
                if (right) {
                    down.mousePressedRight = true;
                } else {
                    down.mouseDown = true;
                    down.mousePressed = true;
                }
                (void)sw.Update(down);
                UiInput up = down;
                up.time = sAdvance();
                if (right) {
                    up.mousePressedRight = false;
                    up.mouseReleasedRight = true;
                } else {
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                }
                (void)sw.Update(up);
            };
            auto sKeys = [&](std::vector<int> keys, bool ctrl = false) {
                UiInput in = sidle;
                in.time = sAdvance();
                in.ctrl = ctrl;
                in.keys = std::move(keys);
                (void)sw.Update(in);
            };
            const Rect viewRect = sw.SceneMeshViewportRect(sp);
            // The cube sits at the origin, so its projected pivot is inside
            // the visible mesh silhouette even before it is selected.
            const Rect cubePivotRect = sw.SceneObjectViewportRect(sp, cubeId);
            const Vec2 cubePoint = cubePivotRect.center();
            const bool cubeLocated = cubePivotRect.w > 1.0f && cubePivotRect.h > 1.0f &&
                                     viewRect.contains(cubePoint.x, cubePoint.y);
            const Vec2 emptyPoint{viewRect.x + viewRect.w * 0.84f,
                                  viewRect.y + viewRect.h * 0.22f};
            int sceneSettingsPanel = -1;
            sw.onOpenSceneSettings = [&](int panelId) { sceneSettingsPanel = panelId; };
            sMove(emptyPoint.x, emptyPoint.y);
            sClick(emptyPoint.x, emptyPoint.y, true);
            check(smoothDocSaved && sp >= 0 && sw.ActionMenuOpen() &&
                      sw.ActionMenuLabelAt(0) == "添加" && sw.ActionMenuLabelAt(1) == "追加" &&
                      sw.ActionMenuLabelAt(2) == "关联" &&
                      sw.ActionMenuLabelAt(3) == "场景设置" &&
                      sw.ActionMenuLabelAt(4).empty() && sw.ActionMenuItemEnabled(3) &&
                      sw.ActiveObjectId(sp) < 0,
                  "right-clicking the 3D view hides unavailable 平滑着色 / 平直着色 entries and lists 场景设置");
            const Rect emptySettingsItem = sw.ActionMenuItemRect(3);
            sClick(emptySettingsItem.center().x, emptySettingsItem.center().y);
            check(!sw.ActionMenuOpen() && sceneSettingsPanel == sp,
                  "clicking 场景设置 in the scene context menu requests the scene settings window");
            check(cubeLocated, "the cube exposes a projected face centre for right-click shading");
            sMove(cubePoint.x, cubePoint.y);
            sClick(cubePoint.x, cubePoint.y, true);
            check(sw.ActionMenuOpen() && sw.ActiveObjectId(sp) == cubeId &&
                      sw.ActionMenuLabelAt(3) == "平滑着色" &&
                      sw.ActionMenuLabelAt(4) == "场景设置" &&
                      sw.ActionMenuItemEnabled(3) && sw.ActionMenuLabelAt(5).empty(),
                  "right-clicking an unselected flat cube selects it and shows only 平滑着色 before 场景设置");
            const Rect smoothItem = sw.ActionMenuItemRect(3);
            sClick(smoothItem.center().x, smoothItem.center().y);
            check(!sw.ActionMenuOpen() && sw.SceneObjectMesh(sp, cubeId).smoothShading &&
                      sw.SceneDirty(sp) &&
                      sw.SceneHistoryLabelAt(sp, sw.SceneHistoryIndex(sp)) == "平滑着色",
                  "clicking 平滑着色 enables smooth shading on the cube, marks the scene dirty and records 平滑着色 history");
            {
                DrawList smoothedDraw;
                sw.Draw(smoothedDraw);
                bool hasViewportBitmap = false;
                for (const DrawImage& image : smoothedDraw.Images()) {
                    hasViewportBitmap = hasViewportBitmap || (image.width > 100 && image.height > 100);
                }
                check(hasViewportBitmap,
                      "a smoothly shaded cube renders through the per-pixel RGBA viewport bitmap path");
            }
            sMove(cubePoint.x, cubePoint.y);
            sKeys({GLFW_KEY_Z}, true);
            check(!sw.SceneObjectMesh(sp, cubeId).smoothShading && !sw.SceneDirty(sp),
                  "Ctrl+Z undoes 平滑着色 back to flat shading and the saved state");
            sKeys({GLFW_KEY_Y}, true);
            check(sw.SceneObjectMesh(sp, cubeId).smoothShading && sw.SceneDirty(sp) &&
                      sw.SceneHistoryLabelAt(sp, sw.SceneHistoryIndex(sp)) == "平滑着色",
                  "Ctrl+Y redoes 平滑着色 and restores its history entry");
            sClick(cubePoint.x, cubePoint.y, true);
            check(sw.ActionMenuOpen() && sw.ActiveObjectId(sp) == cubeId &&
                      sw.ActionMenuLabelAt(3) == "平直着色" &&
                      sw.ActionMenuLabelAt(4) == "场景设置" && sw.ActionMenuItemEnabled(3),
                  "right-clicking the already smooth cube hides 平滑着色 and shows only 平直着色 before 场景设置");
            const Rect flatItem = sw.ActionMenuItemRect(3);
            sClick(flatItem.center().x, flatItem.center().y);
            check(!sw.ActionMenuOpen() && !sw.SceneObjectMesh(sp, cubeId).smoothShading &&
                      !sw.SceneDirty(sp) &&
                      sw.SceneHistoryLabelAt(sp, sw.SceneHistoryIndex(sp)) == "平直着色",
                  "clicking 平直着色 restores flat per-face shading and records 平直着色 history");
            sKeys({GLFW_KEY_Z}, true);
            check(sw.SceneObjectMesh(sp, cubeId).smoothShading && sw.SceneDirty(sp),
                  "undoing 平直着色 brings the smooth shading back");
            const bool savedSmooth = sw.SaveScene(sp);
            std::ifstream smoothIn(smoothScenePath, std::ios::binary);
            std::ostringstream smoothBuffer;
            smoothBuffer << smoothIn.rdbuf();
            const std::string savedSmoothText = smoothBuffer.str();
            SceneDocument reloadedSmooth;
            const bool reloadedSmoothOk = reloadedSmooth.LoadFromFile(smoothScenePath);
            const SceneObject* smoothSavedCube = reloadedSmooth.FindObject(cubeId);
            check(savedSmooth && !sw.SceneDirty(sp) &&
                      savedSmoothText.find("\"smoothShading\": true") != std::string::npos &&
                      reloadedSmoothOk && smoothSavedCube && smoothSavedCube->mesh.has_value() &&
                      smoothSavedCube->mesh->smoothShading &&
                      smoothSavedCube->meshRenderers.front().materialFile.empty(),
                  "Ctrl+S persists smoothShading on the mesh with its white-material Mesh Renderer and reload restores smooth shading");
            DrawList savedSmoothDraw;
            sw.Draw(savedSmoothDraw);
            bool savedSmoothBitmap = false;
            for (const DrawImage& image : savedSmoothDraw.Images()) {
                savedSmoothBitmap =
                    savedSmoothBitmap || (image.width > 100 && image.height > 100);
            }
            sKeys({GLFW_KEY_Z}, true);
            DrawList undoneFlatDraw;
            sw.Draw(undoneFlatDraw);
            bool undoneFlatBitmap = false;
            for (const DrawImage& image : undoneFlatDraw.Images()) {
                undoneFlatBitmap = undoneFlatBitmap || (image.width > 100 && image.height > 100);
            }
            check(!sw.SceneObjectMesh(sp, cubeId).smoothShading && savedSmoothBitmap &&
                      !undoneFlatBitmap,
                  "undo after saving still toggles the live smooth shading state and returns the cube to the flat solid path");
        }

        // ---- Scene settings: default camera fallback, override and persistence ----
        {
            SceneDocument cameraDoc;
            const bool noCameraDefault = cameraDoc.DefaultCameraId() < 0 &&
                                         cameraDoc.FirstCameraObjectId() < 0;
            const int firstCamera = cameraDoc.AddCameraObject(cameraDoc.RootCollection());
            const int secondCamera = cameraDoc.AddCameraObject(cameraDoc.RootCollection());
            if (SceneObject* camera = cameraDoc.FindObject(secondCamera)) {
                camera->name = "主相机";
            }
            const bool firstCameraFallback =
                cameraDoc.DefaultCameraId() == firstCamera &&
                cameraDoc.ExplicitDefaultCameraId() < 0;
            bool cameraChanged = false;
            const bool explicitSet = cameraDoc.SetDefaultCameraId(secondCamera, &cameraChanged);
            const bool invalidIgnored = !cameraDoc.SetDefaultCameraId(999999);
            SceneDocument reloadedCameraDoc;
            const std::string cameraJson = cameraDoc.ToJson();
            const bool cameraReloaded = reloadedCameraDoc.LoadFromJson(cameraJson);
            check(noCameraDefault && firstCameraFallback && explicitSet && cameraChanged &&
                      invalidIgnored &&
                      cameraJson.find("\"defaultCamera\": " + std::to_string(secondCamera)) !=
                          std::string::npos &&
                      cameraReloaded && reloadedCameraDoc.DefaultCameraId() == secondCamera &&
                      reloadedCameraDoc.ExplicitDefaultCameraId() == secondCamera,
                  "scene default camera falls back to the first created camera, supports an explicit override and persists defaultCamera");

            const std::filesystem::path cameraScenePath = workRoot / L"default-camera.iscene";
            const bool cameraSceneSaved = cameraDoc.SaveToFile(cameraScenePath);
            EditorWorkspace cameraWs(fonts, workRoot);
            cameraWs.SetViewport(1280.0f, 800.0f, 1.0f);
            cameraWs.SetTheme(MakeTheme(true));
            const int cameraPanel = cameraWs.OpenSceneEditor(cameraScenePath);
            const std::vector<int> cameraIds = cameraWs.SceneCameraObjectIds(cameraPanel);
            const bool cameraWorkspaceDefaults =
                cameraPanel >= 0 && cameraWs.SceneDefaultCameraId(cameraPanel) == secondCamera &&
                cameraWs.SceneDefaultCameraName(cameraPanel) == "主相机" &&
                cameraIds.size() == 2 && cameraIds[0] == firstCamera &&
                cameraIds[1] == secondCamera;
            const bool cameraSwitched = cameraWs.SetSceneDefaultCamera(cameraPanel, firstCamera) &&
                                        cameraWs.SceneDefaultCameraId(cameraPanel) == firstCamera &&
                                        cameraWs.SceneDirty(cameraPanel) &&
                                        cameraWs.SceneHistoryLabelAt(
                                            cameraPanel, cameraWs.SceneHistoryIndex(cameraPanel)) ==
                                            "设置默认相机";
            check(cameraSceneSaved && cameraWorkspaceDefaults && cameraSwitched,
                  "scene settings workspace API lists camera objects and switches the default camera with history");
        }

        // ---- Project settings: default scene fallback first added and persistence ----
        {
            const std::filesystem::path projectRoot = workRoot / L"default-scene-project";
            std::error_code projectEc;
            std::filesystem::create_directories(projectRoot, projectEc);
            {
                std::ofstream meta(projectRoot / L"project.intro", std::ios::binary | std::ios::trunc);
                meta << "{\n  \"name\": \"Default Scene Project\"\n}\n";
            }
            const std::filesystem::path firstScene = projectRoot / L"first.iscene";
            const std::filesystem::path secondScene = projectRoot / L"second.iscene";
            SceneDocument firstDoc;
            firstDoc.AddCubeObject(firstDoc.RootCollection());
            SceneDocument secondDoc;
            secondDoc.AddSphereObject(secondDoc.RootCollection());
            const bool scenesWritten = firstDoc.SaveToFile(firstScene) &&
                                       secondDoc.SaveToFile(secondScene);
            std::error_code timeEc;
            const auto now = std::filesystem::file_time_type::clock::now();
            std::filesystem::last_write_time(firstScene, now - std::chrono::hours(2), timeEc);
            std::filesystem::last_write_time(secondScene, now - std::chrono::hours(1), timeEc);

            EditorWorkspace projectWs(fonts, projectRoot);
            const bool firstSceneDefault = projectWs.DefaultScenePath() == firstScene ||
                                           std::filesystem::equivalent(projectWs.DefaultScenePath(),
                                                                       firstScene, projectEc);
            const bool sceneSet = projectWs.SetDefaultScenePath(secondScene);
            const bool sceneOverride = std::filesystem::equivalent(
                projectWs.DefaultScenePath(), secondScene, projectEc);
            const bool invalidSceneIgnored =
                !projectWs.SetDefaultScenePath(projectRoot / L"project.intro");
            bool metadataPreserved = false;
            bool storedRelative = false;
            {
                std::ifstream metaIn(projectRoot / L"project.intro", std::ios::binary);
                if (metaIn) {
                    std::ostringstream buffer;
                    buffer << metaIn.rdbuf();
                    const std::string text = buffer.str();
                    metadataPreserved = text.find("Default Scene Project") != std::string::npos;
                    storedRelative = text.find("\"defaultScene\": \"second.iscene\"") !=
                                     std::string::npos;
                }
            }
            EditorWorkspace reloadedProjectWs(fonts, projectRoot);
            const bool persistence = std::filesystem::equivalent(
                reloadedProjectWs.DefaultScenePath(), secondScene, projectEc);
            check(scenesWritten && firstSceneDefault && sceneSet && sceneOverride &&
                      invalidSceneIgnored && metadataPreserved && storedRelative && persistence,
                  "project default scene falls back to the first added scene, persists defaultScene in project.intro and preserves metadata");
        }

        // ---- Smooth normals: a sphere graded per pixel instead of per face ----
        {
            struct SphereShot {
                DrawList draw;
                bool ok = false;
            };
            auto renderSphere = [&](const std::wstring& fileName, bool smooth) {
                SphereShot shot;
                SceneDocument doc;
                const int sphereId = doc.AddSphereObject(doc.RootCollection());
                if (SceneObject* sphere = doc.FindObject(sphereId)) {
                    sphere->mesh->smoothShading = smooth;
                }
                const std::filesystem::path scenePath = workRoot / fileName;
                if (!doc.SaveToFile(scenePath)) {
                    return shot;
                }
                EditorWorkspace w(fonts, workRoot);
                w.SetViewport(1280.0f, 800.0f, 1.0f);
                w.SetTheme(MakeTheme(true));
                const int p = w.OpenSceneEditor(scenePath);
                UiInput idle;
                idle.time = 22000.0;
                idle.mouseX = 0.0f;
                idle.mouseY = 0.0f;
                (void)w.Update(idle);
                w.SetSceneViewForPreview(p, 0.55f, 0.3f, 1.9f, {0.0f, 0.0f, 0.0f}, true);
                idle.time += 0.05;
                (void)w.Update(idle);
                w.Draw(shot.draw);
                shot.ok = p >= 0;
                return shot;
            };
            const SphereShot flatSphere = renderSphere(L"smooth-flat-sphere.iscene", false);
            const SphereShot smoothSphere = renderSphere(L"smooth-sphere.iscene", true);
            const DrawImage* smoothImage = nullptr;
            for (const DrawImage& image : smoothSphere.draw.Images()) {
                if (!smoothImage ||
                    static_cast<uint64_t>(image.width) * image.height >
                        static_cast<uint64_t>(smoothImage->width) * smoothImage->height) {
                    smoothImage = &image;
                }
            }
            bool flatHasViewportBitmap = false;
            for (const DrawImage& image : flatSphere.draw.Images()) {
                flatHasViewportBitmap =
                    flatHasViewportBitmap || (image.width > 100 && image.height > 100);
            }
            check(flatSphere.ok && smoothSphere.ok && !flatHasViewportBitmap &&
                      smoothImage != nullptr && smoothImage->width > 100 &&
                      smoothImage->height > 100,
                  "Shade Smooth moves the untextured sphere from the flat solid-rectangle path to one per-pixel RGBA bitmap");
            size_t opaquePixels = 0;
            size_t comparedSamples = 0;
            size_t differentSamples = 0;
            double colorDifferenceSum = 0.0;
            std::set<uint32_t> smoothColors;
            if (smoothImage != nullptr) {
                const int w = static_cast<int>(smoothImage->width);
                const int h = static_cast<int>(smoothImage->height);
                for (int y = 0; y < h; ++y) {
                    for (int x = 0; x < w; ++x) {
                        const Color& c =
                            smoothImage->pixels[static_cast<size_t>(y) * w + x];
                        if (c.a != 255) {
                            continue;
                        }
                        ++opaquePixels;
                        smoothColors.insert(static_cast<uint32_t>(c.r) << 16 |
                                            static_cast<uint32_t>(c.g) << 8 |
                                            static_cast<uint32_t>(c.b));
                    }
                }
                for (int y = h / 4; y < (h * 3) / 4; y += 5) {
                    for (int x = w / 4; x < (w * 3) / 4; x += 5) {
                        const Color& smoothPixel =
                            smoothImage->pixels[static_cast<size_t>(y) * w + x];
                        if (smoothPixel.a != 255) {
                            continue;
                        }
                        const Vec2 point{
                            smoothImage->rect.x +
                                (static_cast<float>(x) + 0.5f) * smoothImage->rect.w /
                                    static_cast<float>(w),
                            smoothImage->rect.y +
                                (static_cast<float>(y) + 0.5f) * smoothImage->rect.h /
                                    static_cast<float>(h)};
                        Color flatColor{};
                        if (!sampleDrawColor(flatSphere.draw, point, flatColor) ||
                            flatColor.a != 255) {
                            continue;
                        }
                        ++comparedSamples;
                        const int difference =
                            std::abs(static_cast<int>(smoothPixel.r) - flatColor.r) +
                            std::abs(static_cast<int>(smoothPixel.g) - flatColor.g) +
                            std::abs(static_cast<int>(smoothPixel.b) - flatColor.b);
                        colorDifferenceSum += static_cast<double>(difference);
                        if (difference >= 6) {
                            ++differentSamples;
                        }
                    }
                }
            }
            const double averageDifference =
                comparedSamples > 0 ? colorDifferenceSum / static_cast<double>(comparedSamples)
                                    : 0.0;
            const std::string sphereLabel =
                "a Shade Smooth sphere interpolates averaged vertex normals per pixel: " +
                std::to_string(opaquePixels) + " lit pixels, " +
                std::to_string(smoothColors.size()) + " smooth colours, " +
                std::to_string(differentSamples) + "/" + std::to_string(comparedSamples) +
                " samples differ from flat per-face shading (avg delta " +
                std::to_string(averageDifference) + ")";
            check(opaquePixels > 10000u && smoothColors.size() > 256u &&
                      comparedSamples > 300u && differentSamples * 10u > comparedSamples * 5u &&
                      averageDifference > 2.0,
                  sphereLabel);
        }

        // ---- Smooth shading keeps working with textures, lights and shadows ----
        {
            const std::filesystem::path litSmoothPath = workRoot / L"smooth-lit-textured.iscene";
            SceneDocument doc;
            const int sphereId = doc.AddSphereObject(doc.RootCollection());
            if (SceneObject* sphere = doc.FindObject(sphereId)) {
                sphere->mesh->smoothShading = true;
                sphere->meshRenderers.front().materialFile = "forge_copper.imaterial";
                sphere->meshRenderers.front().materialMode = SceneMaterialMode::Realtime;
            }
            const int lightId = doc.AddLightObject(doc.RootCollection(), SceneLightType::Point);
            if (SceneObject* lightObject = doc.FindObject(lightId)) {
                lightObject->transform.position = {1.4f, 1.4f, 2.1f};
                lightObject->light->intensity = 5.0f;
                lightObject->light->range = 9.0f;
                lightObject->light->shadowType = SceneShadowType::HardShadows;
            }
            const int casterId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* caster = doc.FindObject(casterId)) {
                caster->transform.position = {0.68f, 0.68f, 1.02f};
                caster->transform.scale = {0.36f, 0.36f, 0.36f};
            }
            const bool saved = doc.SaveToFile(litSmoothPath);
            EditorWorkspace lw(fonts, workRoot);
            lw.SetViewport(1280.0f, 800.0f, 1.0f);
            lw.SetTheme(MakeTheme(true));
            const int lp = lw.OpenSceneEditor(litSmoothPath);
            UiInput idle;
            idle.time = 23000.0;
            idle.mouseX = 0.0f;
            idle.mouseY = 0.0f;
            (void)lw.Update(idle);
            lw.SetSceneViewForPreview(lp, 0.55f, 0.3f, 1.9f, {0.0f, 0.0f, 0.0f}, true);
            idle.time += 0.05;
            (void)lw.Update(idle);
            DrawList litDraw;
            lw.Draw(litDraw);
            size_t warmPixels = 0;
            size_t litPixels = 0;
            std::set<uint32_t> litColors;
            for (const DrawImage& image : litDraw.Images()) {
                if (image.width <= 100 || image.height <= 100) {
                    continue;
                }
                for (const Color& c : image.pixels) {
                    if (c.a != 255) {
                        continue;
                    }
                    ++litPixels;
                    litColors.insert(static_cast<uint32_t>(c.r) << 16 |
                                     static_cast<uint32_t>(c.g) << 8 |
                                     static_cast<uint32_t>(c.b));
                    if (c.r > c.b + 12) {
                        ++warmPixels;
                    }
                }
            }
            check(saved && lp >= 0 && !litDraw.Images().empty() && litPixels > 10000u &&
                      warmPixels > 200u && litColors.size() > 64u,
                  "a textured smooth sphere stays lit and textured through the per-pixel path, including scene lights and hard shadow rays");
        }
    }

    // -------------------------------------------------------------------
    // Code editor: syntax tokenizer, tabs, editing, find/replace, goto and
    // docked panel integration.
    // -------------------------------------------------------------------
    if (fontOk) {
        auto approxEqual = [](float a, float b) { return std::fabs(a - b) < 0.75f; };
        auto sampleColor = [](const DrawList& list, const Vec2& point, Color& result) {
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
        auto hasToken = [](const std::string& line, const std::vector<CodeToken>& tokens,
                           CodeTokenKind kind, const std::string& text) {
            for (const CodeToken& token : tokens) {
                if (token.kind == kind && token.end <= line.size() &&
                    line.substr(token.start, token.end - token.start) == text) {
                    return true;
                }
            }
            return false;
        };
        bool blockState = false;
        bool fenceState = false;
        const std::string cppLine = "int main() { return 42; // hi";
        const std::vector<CodeToken> cppTokens =
            TokenizeCodeLine(cppLine, CodeLanguage::Cpp, blockState, fenceState);
        const bool cppHighlight =
            hasToken(cppLine, cppTokens, CodeTokenKind::Keyword, "int") &&
            hasToken(cppLine, cppTokens, CodeTokenKind::Function, "main") &&
            hasToken(cppLine, cppTokens, CodeTokenKind::Number, "42") &&
            hasToken(cppLine, cppTokens, CodeTokenKind::Comment, "// hi");
        const std::string pyLine = "def add(a, b): return a + b";
        const std::vector<CodeToken> pyTokens =
            TokenizeCodeLine(pyLine, CodeLanguage::Python, blockState, fenceState);
        const bool pythonHighlight =
            hasToken(pyLine, pyTokens, CodeTokenKind::Keyword, "def") &&
            hasToken(pyLine, pyTokens, CodeTokenKind::Function, "add") &&
            hasToken(pyLine, pyTokens, CodeTokenKind::Keyword, "return");
        const std::string jsonLine = "  \"name\": \"Intro\", \"count\": 2, \"ok\": true";
        const std::vector<CodeToken> jsonTokens =
            TokenizeCodeLine(jsonLine, CodeLanguage::Json, blockState, fenceState);
        const bool jsonHighlight =
            hasToken(jsonLine, jsonTokens, CodeTokenKind::Property, "\"name\"") &&
            hasToken(jsonLine, jsonTokens, CodeTokenKind::String, "\"Intro\"") &&
            hasToken(jsonLine, jsonTokens, CodeTokenKind::Number, "2") &&
            hasToken(jsonLine, jsonTokens, CodeTokenKind::Keyword, "true");
        const std::string mdHeading = "## Intro Engine";
        const std::vector<CodeToken> mdTokens =
            TokenizeCodeLine(mdHeading, CodeLanguage::Markdown, blockState, fenceState);
        const bool markdownHeading =
            hasToken(mdHeading, mdTokens, CodeTokenKind::Heading, "## Intro Engine");
        const std::string mdFence = "```cpp";
        const std::vector<CodeToken> fenceOpen =
            TokenizeCodeLine(mdFence, CodeLanguage::Markdown, blockState, fenceState);
        const std::string mdCode = "int x = 1;";
        const std::vector<CodeToken> fenceCode =
            TokenizeCodeLine(mdCode, CodeLanguage::Markdown, blockState, fenceState);
        const std::string mdClose = "```";
        const std::vector<CodeToken> fenceClose =
            TokenizeCodeLine(mdClose, CodeLanguage::Markdown, blockState, fenceState);
        const bool markdownFence =
            fenceOpen.size() == 1 && fenceOpen[0].kind == CodeTokenKind::String &&
            fenceCode.size() == 1 && fenceCode[0].kind == CodeTokenKind::String &&
            fenceClose.size() == 1 && !fenceState;
        const bool languagesDetected =
            DetectCodeLanguage(L"main.cpp") == CodeLanguage::Cpp &&
            DetectCodeLanguage(L"view.hpp") == CodeLanguage::Cpp &&
            DetectCodeLanguage(L"tool.py") == CodeLanguage::Python &&
            DetectCodeLanguage(L"project.intro.json") == CodeLanguage::Json &&
            DetectCodeLanguage(L"Main.iscene") == CodeLanguage::Json &&
            DetectCodeLanguage(L"README.md") == CodeLanguage::Markdown &&
            DetectCodeLanguage(L"scene.vert") == CodeLanguage::GLSL &&
            DetectCodeLanguage(L"panel.cs") == CodeLanguage::CSharp &&
            DetectCodeLanguage(L"app.js") == CodeLanguage::JavaScript &&
            DetectCodeLanguage(L"CMakeLists.txt") == CodeLanguage::CMake &&
            DetectCodeLanguage(L"config.yaml") == CodeLanguage::Yaml &&
            DetectCodeLanguage(L"build.bat") == CodeLanguage::Batch;
        check(cppHighlight, "code editor highlights C/C++ keywords, functions, numbers and comments");
        check(pythonHighlight, "code editor highlights Python keywords and function names");
        check(jsonHighlight, "code editor highlights JSON properties, strings, numbers and literals");
        check(markdownHeading, "code editor highlights Markdown headings");
        check(markdownFence, "code editor highlights Markdown fenced code blocks");
        check(languagesDetected, "code editor detects other mainstream languages from file extensions");

        const std::filesystem::path codeDir = workRoot / L"code-editor-tests";
        std::filesystem::create_directories(codeDir, ec);
        auto writeCode = [&](const std::filesystem::path& path, const std::string& text) {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << text;
        };
        auto readCode = [&](const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
        };
        const std::filesystem::path cppPath = codeDir / L"hello.cpp";
        const std::filesystem::path pyPath = codeDir / L"tools.py";
        writeCode(cppPath,
                  "#include <iostream>\nint main() {\n    std::cout << \"hi\";\n    return 0;\n}\n");
        writeCode(pyPath, "def add(a, b):\n    return a + b\n");

        CodeEditor editor(fonts);
        editor.SetTheme(MakeTheme(true));
        editor.SetScale(1.0f);
        editor.SetProjectRoot(codeDir);
        std::string openError;
        const bool openFirst = editor.OpenFile(cppPath, &openError);
        const bool openSecond = editor.OpenFile(pyPath, &openError);
        const Rect codeBody{0.0f, 0.0f, 820.0f, 520.0f};
        UiInput codeIdle;
        codeIdle.time = 50.0;
        codeIdle.mouseX = 400.0f;
        codeIdle.mouseY = 300.0f;
        (void)editor.Update(codeIdle, codeBody, true);
        auto dismissEditorOverlays = [&]() {
            UiInput dismiss = codeIdle;
            dismiss.time += 0.01;
            dismiss.ctrl = false;
            dismiss.alt = false;
            dismiss.chars.clear();
            dismiss.keys = {GLFW_KEY_ESCAPE};
            (void)editor.Update(dismiss, codeBody, true);
        };
        check(openFirst && openSecond && editor.TabCount() == 2 && editor.ActiveTab() == 1 &&
                  editor.TabTitle(0) == "hello.cpp" && editor.TabTitle(1) == "tools.py" &&
                  editor.ActiveLanguage() == CodeLanguage::Python,
              "code editor opens multiple files as tabs and detects the active language");

        editor.SetActiveTab(0);
        codeIdle.time = 50.1;
        (void)editor.Update(codeIdle, codeBody, true);
        editor.RequestGotoForPreview();
        UiInput gotoInput = codeIdle;
        gotoInput.time = 50.2;
        gotoInput.chars = {'4'};
        (void)editor.Update(gotoInput, codeBody, true);
        UiInput gotoEnter = gotoInput;
        gotoEnter.time = 50.3;
        gotoEnter.chars.clear();
        gotoEnter.keys = {GLFW_KEY_ENTER};
        (void)editor.Update(gotoEnter, codeBody, true);
        check(!editor.GotoOpen() && editor.ActiveLine() == 4 && editor.ActiveColumn() == 5,
              "Ctrl+G style 转到行 jumps to the requested line and first non-space column");

        UiInput findKey = codeIdle;
        findKey.time = 50.4;
        findKey.ctrl = true;
        findKey.keys = {GLFW_KEY_F};
        (void)editor.Update(findKey, codeBody, true);
        const bool openedByShortcut = editor.FindOpen() && !editor.ReplaceOpen();
        UiInput escapeKey = codeIdle;
        escapeKey.time = 50.5;
        escapeKey.keys = {GLFW_KEY_ESCAPE};
        (void)editor.Update(escapeKey, codeBody, true);
        check(openedByShortcut && !editor.FindOpen(),
              "Ctrl+F opens the in-editor find bar and Esc dismisses it");

        editor.SetFindQueryForPreview("return", false, false, false, "RETURN");
        const bool foundReturn = editor.MatchCount() == 1 &&
                                 editor.ActiveSelectedText() == "return";
        editor.ReplaceCurrentForPreview();
        const bool replacedReturn = editor.TabDirty(0) &&
                                    editor.TabText(0).find("RETURN 0") != std::string::npos;
        editor.UndoForPreview();
        const bool undoneReplace = editor.TabText(0).find("return 0") != std::string::npos;
        editor.RedoForPreview();
        editor.SetFindQueryForPreview("return (\\d+)", false, false, true, "return 10$1");
        const int regexCount = editor.ReplaceAllForPreview();
        const bool regexReplaced = regexCount == 1 &&
                                   editor.TabText(0).find("return 100") != std::string::npos;
        editor.UndoForPreview();
        const bool regexUndo =
            ToLowerAscii(editor.TabText(0)).find("return 0") != std::string::npos;
        editor.RedoForPreview();
        check(foundReturn, "find selects the first matching word");
        check(replacedReturn, "replace changes the current match and marks the tab dirty");
        check(undoneReplace, "undo restores the replaced text");
        check(regexReplaced, "regex replace-all expands $1 capture groups");
        check(regexUndo, "undo restores the text before replace-all");

        dismissEditorOverlays();
        editor.JumpToLineForPreview(2);
        editor.ToggleCommentForPreview();
        const bool commented = editor.TabText(0).find("// int main()") != std::string::npos;
        editor.ToggleCommentForPreview();
        const bool uncommented = editor.TabText(0).find("int main()") != std::string::npos;
        dismissEditorOverlays();
        UiInput saveKey = codeIdle;
        saveKey.time = 50.6;
        saveKey.ctrl = true;
        saveKey.keys = {GLFW_KEY_S};
        (void)editor.Update(saveKey, codeBody, true);
        const bool savedCpp = !editor.TabDirty(0) && readCode(cppPath) == editor.TabText(0) &&
                              readCode(cppPath).find("return 100") != std::string::npos;
        check(commented && uncommented, "Ctrl+/ toggles line comments");
        check(savedCpp, "Ctrl+S saves the active tab to disk");

        editor.OpenBufferForPreview("scratch.py", "", CodeLanguage::Python);
        codeIdle.time = 50.7;
        (void)editor.Update(codeIdle, codeBody, true);
        UiInput typed = codeIdle;
        typed.time = 50.8;
        typed.chars.clear();
        for (char c : std::string("def f():")) {
            typed.chars.push_back(static_cast<unsigned char>(c));
        }
        (void)editor.Update(typed, codeBody, true);
        UiInput enterInput = typed;
        enterInput.time = 50.9;
        enterInput.chars.clear();
        enterInput.keys = {GLFW_KEY_ENTER};
        (void)editor.Update(enterInput, codeBody, true);
        UiInput bodyInput = typed;
        bodyInput.time = 51.0;
        bodyInput.chars.clear();
        for (char c : std::string("return 1")) {
            bodyInput.chars.push_back(static_cast<unsigned char>(c));
        }
        (void)editor.Update(bodyInput, codeBody, true);
        check(editor.TabText(2) == "def f():\n    return 1" && editor.TabDirty(2),
              "typing auto-pairs brackets, auto-indents after ':' and edits the new buffer");
        const bool dirtyCloseDeferred = !editor.RequestCloseTab(2, false) &&
                                        editor.PendingDirtyCloseTab() == 2;
        (void)editor.TakePendingDirtyClose();
        editor.ForceCloseTab(2);
        DrawList codeDraw;
        editor.Draw(codeDraw, codeBody);
        check(dirtyCloseDeferred && editor.TabCount() == 2 && !codeDraw.Vertices().empty() &&
                  !codeDraw.Commands().empty(),
              "the code editor renders its tab bar, gutter, highlighted text and status bar through Vulkan primitives");

        // The line-number gutter is visually much closer to the code columns.
        const float gutterTextGap = editor.TextAreaRect().x - editor.GutterRect().right();
        check(gutterTextGap <= 8.01f,
              "the code editor line numbers sit close to the code text");

        // Ctrl+Tab / Ctrl+Shift+Tab cycle tabs (wrapping around); Ctrl+W and a
        // middle-click on a tab close it.
        editor.SetActiveTab(0);
        UiInput tabSwitch = codeIdle;
        tabSwitch.time = 51.2;
        tabSwitch.ctrl = true;
        tabSwitch.keys = {GLFW_KEY_TAB};
        (void)editor.Update(tabSwitch, codeBody, true);
        const bool nextTab = editor.ActiveTab() == 1;
        tabSwitch.time = 51.3;
        tabSwitch.shift = true;
        (void)editor.Update(tabSwitch, codeBody, true);
        const bool previousTab = editor.ActiveTab() == 0;
        check(nextTab && previousTab,
              "Ctrl+Tab and Ctrl+Shift+Tab move to the next / previous code file tab");

        editor.SetActiveTab(1);
        UiInput closeTabKey = codeIdle;
        closeTabKey.time = 51.4;
        closeTabKey.ctrl = true;
        closeTabKey.keys = {GLFW_KEY_W};
        (void)editor.Update(closeTabKey, codeBody, true);
        const bool closedByCtrlW = editor.TabCount() == 1 && editor.ActiveTitle() == "hello.cpp";
        check(closedByCtrlW, "Ctrl+W closes the active code editor tab");

        editor.OpenBufferForPreview("a.txt", "a");
        editor.OpenBufferForPreview("b.txt", "b");
        codeIdle.time = 51.5;
        (void)editor.Update(codeIdle, codeBody, true);
        UiInput middleClick = codeIdle;
        middleClick.time = 51.6;
        middleClick.mouseX = editor.TabRect(0).center().x;
        middleClick.mouseY = editor.TabRect(0).center().y;
        middleClick.mouseDownMiddle = true;
        middleClick.mousePressedMiddle = true;
        (void)editor.Update(middleClick, codeBody, true);
        check(editor.TabCount() == 2 && editor.TabTitle(0) == "a.txt" &&
                  editor.TabTitle(1) == "b.txt",
              "middle-clicking a tab in the tab bar closes it");

        // Docked code panels share the scene editor's pinned title-row height
        // and body colour, can be split like any other panel, and restore tabs.
        const std::filesystem::path wsRoot = workRoot / L"code-workspace-tests";
        std::filesystem::create_directories(wsRoot, ec);
        const std::filesystem::path wsMain = wsRoot / L"main.cpp";
        const std::filesystem::path wsReadme = wsRoot / L"readme.md";
        const std::filesystem::path wsJson = wsRoot / L"config.json";
        writeCode(wsRoot / L"project.intro", "{}\n");
        writeCode(wsMain, "int main() { return 0; }\n");
        writeCode(wsReadme, "# Workspace\n");
        writeCode(wsJson, "{ \"ok\": true }\n");
        EditorWorkspace cw(fonts, wsRoot);
        cw.SetViewport(1280.0f, 800.0f, 1.0f);
        cw.SetTheme(MakeTheme(true));
        const int cwExplorer = cw.OpenPanel(PanelType::FileExplorer);
        const int cwCode = cw.OpenPanel(PanelType::CodeEditor);
        const int cwScene = cw.OpenPanel(PanelType::SceneEditor);
        (void)cwExplorer;
        check(cw.PanelCount() == 3 && cw.SplitterCount() >= 2 &&
                  cw.OpenCodeFile(cwCode, wsMain) && cw.OpenCodeFile(cwCode, wsReadme) &&
                  cw.OpenCodeFile(cwCode, wsJson) && cw.CodePanel(cwCode)->TabCount() == 3 &&
                  cw.PanelTitleAt(1) == "config.json",
              "code editor panels participate in the dock split tree and keep multiple file tabs with the active file in the title row");
        const Rect codeHeader = cw.PanelHeaderRect(cwCode);
        const Rect sceneHeader = cw.PanelHeaderRect(cwScene);
        UiInput cwIdle;
        cwIdle.time = 60.0;
        cwIdle.mouseX = 4.0f;
        cwIdle.mouseY = 4.0f;
        (void)cw.Update(cwIdle);
        DrawList cwDraw;
        cw.Draw(cwDraw);
        Color codeHeaderColor{};
        Color sceneHeaderColor{};
        const bool sampledHeaders =
            sampleColor(cwDraw, {codeHeader.x + codeHeader.w * 0.72f, codeHeader.center().y},
                        codeHeaderColor) &&
            sampleColor(cwDraw, {sceneHeader.x + sceneHeader.w * 0.72f, sceneHeader.center().y},
                        sceneHeaderColor);
        const Theme codeTheme = MakeTheme(true);
        check(approxEqual(codeHeader.h, 26.0f) && approxEqual(codeHeader.h, sceneHeader.h) &&
                  sampledHeaders && codeHeaderColor.r == sceneHeaderColor.r &&
                  codeHeaderColor.g == sceneHeaderColor.g && codeHeaderColor.b == sceneHeaderColor.b &&
                  codeHeaderColor.r == codeTheme.editorBg.r &&
                  codeHeaderColor.g == codeTheme.editorBg.g &&
                  codeHeaderColor.b == codeTheme.editorBg.b,
              "the code editor title bar has the scene editor's 26 DIP height and background colour");
        const int secondCode = cw.OpenPanel(PanelType::CodeEditor);
        check(secondCode >= 0 && cw.PanelCount() == 4 &&
                  cw.OpenCodeFile(secondCode, wsMain) &&
                  cw.CodePanel(secondCode)->TabCount() == 1,
              "multiple independent code editor panels can be opened");
        const std::string codeLayout = cw.SerializeLayout();
        EditorWorkspace cwRestored(fonts, wsRoot);
        cwRestored.SetViewport(1280.0f, 800.0f, 1.0f);
        cwRestored.SetTheme(MakeTheme(true));
        int restoredMultiTab = 0;
        int restoredSingleTab = 0;
        if (cwRestored.RestoreLayout(codeLayout)) {
            for (int i = 0; i < cwRestored.PanelCount(); ++i) {
                const int pid = cwRestored.PanelIdAt(i);
                if (cwRestored.PanelTypeAt(i) != PanelType::CodeEditor ||
                    !cwRestored.CodePanel(pid)) {
                    continue;
                }
                const int tabCount = cwRestored.CodePanel(pid)->TabCount();
                if (tabCount == 3) {
                    ++restoredMultiTab;
                } else if (tabCount == 1) {
                    ++restoredSingleTab;
                }
            }
        }
        check(cwRestored.PanelCount() == cw.PanelCount() && restoredMultiTab == 1 &&
                  restoredSingleTab == 1,
              "saved layouts restore code panels with their open file tabs and independent dock positions");

        // Double-clicking a file in the engine explorer opens it in a code
        // panel, and closing a dirty code panel prompts before discarding.
        const std::filesystem::path dwRoot = workRoot / L"code-explorer-open";
        std::filesystem::create_directories(dwRoot, ec);
        writeCode(dwRoot / L"project.intro", "{}\n");
        writeCode(dwRoot / L"double.cpp", "int value = 7;\n");
        EditorWorkspace dw(fonts, dwRoot);
        dw.SetViewport(1280.0f, 800.0f, 1.0f);
        dw.SetTheme(MakeTheme(true));
        const int dwExplorer = dw.OpenPanel(PanelType::FileExplorer);
        UiInput dwIdle;
        dwIdle.time = 70.0;
        dwIdle.mouseX = 4.0f;
        dwIdle.mouseY = 4.0f;
        (void)dw.Update(dwIdle);
        int fileRow = -1;
        for (int row = 0; row < dw.ExplorerRowCount(dwExplorer); ++row) {
            if (!dw.ExplorerRowIsDirectory(dwExplorer, row) &&
                dw.ExplorerRowName(dwExplorer, row) == "double.cpp") {
                fileRow = row;
                break;
            }
        }
        auto clickWorkspaceAt = [&](EditorWorkspace& target, UiInput& idle, double& now, float x,
                                    float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down = idle;
            down.time = now += 0.05;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)target.Update(down);
            UiInput up = down;
            up.time = now += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };
        bool openedByDoubleClick = false;
        if (fileRow >= 0) {
            const Rect rowRect = dw.ExplorerRowRect(dwExplorer, fileRow);
            double clickTime = 70.2;
            clickWorkspaceAt(dw, dwIdle, clickTime, rowRect.center().x, rowRect.center().y);
            clickWorkspaceAt(dw, dwIdle, clickTime, rowRect.center().x, rowRect.center().y);
            for (int i = 0; i < dw.PanelCount(); ++i) {
                const int pid = dw.PanelIdAt(i);
                if (dw.PanelTypeAt(i) == PanelType::CodeEditor && dw.CodePanel(pid) &&
                    dw.CodePanel(pid)->TabCount() == 1 &&
                    dw.CodePanel(pid)->TabTitle(0) == "double.cpp") {
                    openedByDoubleClick = true;
                    break;
                }
            }
        }
        check(!openedByDoubleClick,
              "double-clicking a file in the file explorer no longer opens it in a code editor");
        // Files now reach the code editor by being dragged onto it (tested
        // below); create the dirty-prompt panel through the explicit API here.
        (void)dw.OpenCodeFileInPanel(dwRoot / L"double.cpp");

        // Dirty close prompt integration.
        int dirtyPanelId = -1;
        for (int i = 0; i < dw.PanelCount(); ++i) {
            if (dw.PanelTypeAt(i) == PanelType::CodeEditor && dw.CodePanel(dw.PanelIdAt(i)) &&
                dw.CodePanel(dw.PanelIdAt(i))->TabCount() > 0) {
                dirtyPanelId = dw.PanelIdAt(i);
                break;
            }
        }
        bool dirtyPromptShown = false;
        if (dirtyPanelId >= 0) {
            CodeEditor* dwCode = dw.CodePanel(dirtyPanelId);
            const Rect dwText = dwCode->TextAreaRect();
            double editTime = 72.0;
            clickWorkspaceAt(dw, dwIdle, editTime, dwText.x + 40.0f, dwText.y + 30.0f);
            dwIdle.time = editTime += 0.05;
            dwIdle.mouseX = dwText.x + 40.0f;
            dwIdle.mouseY = dwText.y + 30.0f;
            dwIdle.mouseDown = false;
            dwIdle.mousePressed = false;
            dwIdle.mouseReleased = false;
            dwIdle.chars = {'/'};
            (void)dw.Update(dwIdle);
            dwIdle.chars.clear();
            const bool dirtyMade = dwCode->ActiveDirty();
            const Rect closeRect = dw.PanelCloseRect(dirtyPanelId);
            clickWorkspaceAt(dw, dwIdle, editTime, closeRect.center().x, closeRect.center().y);
            dirtyPromptShown = dirtyMade && dw.ModalOpen() && dw.PanelCount() >= 1;
            if (dirtyPromptShown) {
                UiInput cancel = dwIdle;
                cancel.mouseX = dw.ModalCancelRect().center().x;
                cancel.mouseY = dw.ModalCancelRect().center().y;
                cancel.time = editTime + 0.05;
                cancel.mouseDown = true;
                cancel.mousePressed = true;
                (void)dw.Update(cancel);
                cancel.time += 0.05;
                cancel.mouseDown = false;
                cancel.mousePressed = false;
                cancel.mouseReleased = true;
                (void)dw.Update(cancel);
            }
        }
        check(dirtyPromptShown && !dw.ModalOpen(),
              "closing a code panel with unsaved edits shows the save / discard / cancel prompt and 取消 keeps it open");

        // ---- Duplicate file names, binary placeholders, drag-and-drop and
        // splitter dragging in the code editor --------------------------------
        {
            const std::filesystem::path dupRoot = workRoot / L"code-duplicate-titles";
            std::filesystem::create_directories(dupRoot / L"src", ec);
            std::filesystem::create_directories(dupRoot / L"a" / L"src", ec);
            std::filesystem::create_directories(dupRoot / L"b" / L"src", ec);
            writeCode(dupRoot / L"src" / L"main.cpp", "int main() {}\n");
            writeCode(dupRoot / L"a" / L"src" / L"main.cpp", "int a() {}\n");
            writeCode(dupRoot / L"b" / L"src" / L"main.cpp", "int b() {}\n");
            writeCode(dupRoot / L"a" / L"only.cpp", "int a = 1;\n");
            writeCode(dupRoot / L"b" / L"only.cpp", "int b = 2;\n");
            {
                std::ofstream png(dupRoot / L"pixel.png", std::ios::binary | std::ios::trunc);
                const unsigned char pngBytes[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n',
                                                  0,    0,   0,   0x0D, 'I',  'H',  'D',  'R'};
                png.write(reinterpret_cast<const char*>(pngBytes),
                          static_cast<std::streamsize>(sizeof(pngBytes)));
            }
            CodeEditor dupEditor(fonts);
            dupEditor.SetTheme(MakeTheme(true));
            dupEditor.SetScale(1.0f);
            std::string dupError;
            const Rect dupBody{0.0f, 0.0f, 820.0f, 520.0f};
            dupEditor.OpenFile(dupRoot / L"src" / L"main.cpp", &dupError);
            const bool plainTitle = dupEditor.TabTitle(0) == "main.cpp";
            dupEditor.OpenFile(dupRoot / L"a" / L"src" / L"main.cpp", &dupError);
            const bool sameParentFallsBackToGrandparent =
                dupEditor.TabTitle(0) == "code-duplicate-titles/src/main.cpp" &&
                dupEditor.TabTitle(1) == "a/src/main.cpp";
            dupEditor.OpenFile(dupRoot / L"b" / L"src" / L"main.cpp", &dupError);
            const bool ancestorLevelAdded =
                dupEditor.TabTitle(0) == "code-duplicate-titles/src/main.cpp" &&
                dupEditor.TabTitle(1) == "a/src/main.cpp" &&
                dupEditor.TabTitle(2) == "b/src/main.cpp";
            dupEditor.OpenFile(dupRoot / L"a" / L"only.cpp", &dupError);
            dupEditor.OpenFile(dupRoot / L"b" / L"only.cpp", &dupError);
            const bool directParentShown = dupEditor.TabTitle(3) == "a/only.cpp" &&
                                           dupEditor.TabTitle(4) == "b/only.cpp";
            check(plainTitle && sameParentFallsBackToGrandparent && ancestorLevelAdded &&
                      directParentShown,
                  "tabs sharing a file name show their parent directory, adding one more ancestor level while still ambiguous");

            // Non-text files open as a tab whose body shows the placeholder.
            const bool pngOpened = dupEditor.OpenFile(dupRoot / L"pixel.png", &dupError);
            const int pngTab = dupEditor.ActiveTab();
            const bool pngUnsupported = pngOpened && dupEditor.TabUnsupported(pngTab) &&
                                        dupEditor.TabTitle(pngTab) == "pixel.png" &&
                                        dupEditor.TabText(pngTab).empty();
            UiInput pngIdle;
            pngIdle.time = 60.0;
            pngIdle.mouseX = 300.0f;
            pngIdle.mouseY = 300.0f;
            (void)dupEditor.Update(pngIdle, dupBody, true);
            pngIdle.time = 60.1;
            pngIdle.chars = {'x'};
            (void)dupEditor.Update(pngIdle, dupBody, true);
            pngIdle.chars.clear();
            DrawList pngDraw;
            dupEditor.Draw(pngDraw, dupBody);
            const bool pngReadOnly =
                dupEditor.TabText(pngTab).empty() && !dupEditor.TabDirty(pngTab) &&
                !dupEditor.SaveTab(pngTab, &dupError) && !pngDraw.Vertices().empty();
            check(pngUnsupported && pngReadOnly,
                  "a non-text file still opens as a tab and shows the 暂不支持此格式 placeholder (read-only)");
            // The placeholder has no line-number gutter: the old gutter band
            // must show the plain editor background instead of the gutter fill.
            const Rect pngGutter = dupEditor.GutterRect();
            Color pngGutterSample{};
            const Theme pngTheme = MakeTheme(true);
            const bool pngGutterSampled =
                sampleColor(pngDraw, {pngGutter.center().x, pngGutter.center().y},
                            pngGutterSample);
            const bool pngGutterHidden =
                pngGutterSampled && pngGutterSample.r == pngTheme.codeBg.r &&
                pngGutterSample.g == pngTheme.codeBg.g &&
                pngGutterSample.b == pngTheme.codeBg.b;
            check(pngGutterHidden,
                  "unsupported-format placeholders do not draw the line-number gutter");

            // Light theme reaches code editors that are already open.
            EditorWorkspace lightWs(fonts, dupRoot);
            lightWs.SetViewport(1280.0f, 800.0f, 1.0f);
            lightWs.SetTheme(MakeTheme(true));
            const int lightCode = lightWs.OpenPanel(PanelType::CodeEditor);
            lightWs.OpenCodeFile(lightCode, dupRoot / L"src" / L"main.cpp");
            UiInput lightIdle;
            lightIdle.time = 61.0;
            lightIdle.mouseX = 4.0f;
            lightIdle.mouseY = 4.0f;
            (void)lightWs.Update(lightIdle);
            const Theme lightTheme = MakeTheme(false);
            lightWs.SetTheme(lightTheme);
            (void)lightWs.Update(lightIdle);
            DrawList lightDraw;
            lightWs.Draw(lightDraw);
            Color lightSample{};
            const Rect lightArea = lightWs.CodePanel(lightCode)->TextAreaRect();
            const bool lightSampled =
                sampleColor(lightDraw,
                            {lightArea.right() - 30.0f, lightArea.y + 160.0f}, lightSample);
            check(lightSampled && lightSample.r == lightTheme.codeBg.r &&
                      lightSample.g == lightTheme.codeBg.g &&
                      lightSample.b == lightTheme.codeBg.b,
                  "switching to the light theme also restyles an already-open code editor");

            // Dragging from the explorer onto the code editor's title row or
            // body opens the file there; double-click no longer opens files.
            const std::filesystem::path dndRoot = workRoot / L"code-drag-drop";
            std::filesystem::create_directories(dndRoot / L"src", ec);
            writeCode(dndRoot / L"project.intro", "{}\n");
            writeCode(dndRoot / L"src" / L"drop.cpp", "int drop = 1;\n");
            writeCode(dndRoot / L"src" / L"drop2.cpp", "int drop2 = 2;\n");
            writeCode(dndRoot / L"src" / L"noopen.cpp", "int noopen = 3;\n");
            writeCode(dndRoot / L"src" / L"extra.cpp", "int extra = 4;\n");
            EditorWorkspace dnd(fonts, dndRoot);
            dnd.SetViewport(1280.0f, 800.0f, 1.0f);
            dnd.SetTheme(MakeTheme(true));
            const int dndExplorer = dnd.OpenPanel(PanelType::FileExplorer);
            const int dndCode = dnd.OpenPanel(PanelType::CodeEditor);
            dnd.ExpandExplorerPathForPreview(dndExplorer, dndRoot / L"src");
            UiInput dndIdle;
            dndIdle.time = 70.0;
            dndIdle.mouseX = 4.0f;
            dndIdle.mouseY = 4.0f;
            (void)dnd.Update(dndIdle);
            auto dndRow = [&](const std::string& name) {
                for (int row = 0; row < dnd.ExplorerRowCount(dndExplorer); ++row) {
                    if (dnd.ExplorerRowName(dndExplorer, row) == name) {
                        return row;
                    }
                }
                return -1;
            };
            double dndTime = 70.2;
            auto dragExplorerRowTo = [&](int row, float toX, float toY) {
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = dnd.ExplorerRowRect(dndExplorer, row);
                UiInput down;
                down.time = dndTime += 0.05;
                down.mouseX = rowRect.x + 80.0f;
                down.mouseY = rowRect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)dnd.Update(down);
                UiInput move = down;
                move.time = dndTime += 0.05;
                move.mousePressed = false;
                move.mouseX = toX;
                move.mouseY = toY;
                (void)dnd.Update(move);
                const bool started = dnd.IsDraggingFiles();
                UiInput up = move;
                up.time = dndTime += 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)dnd.Update(up);
                UiInput idle = dndIdle;
                idle.time = dndTime += 0.05;
                (void)dnd.Update(idle);
                dndIdle = idle;
                return started;
            };
            const Rect dndHeader = dnd.PanelHeaderRect(dndCode);
            const bool headerDragStarted =
                dragExplorerRowTo(dndRow("drop.cpp"), dndHeader.center().x, dndHeader.center().y);
            CodeEditor* dndEditor = dnd.CodePanel(dndCode);
            const bool openedOnHeader = headerDragStarted && dndEditor &&
                                        dndEditor->TabCount() == 1 &&
                                        dndEditor->TabTitle(0) == "drop.cpp";
            check(openedOnHeader,
                  "dragging a file from the explorer onto the code editor title row opens it as a tab");
            const Rect dndBodyRect = dnd.CodePanel(dndCode)->BodyRect();
            const bool bodyDragStarted =
                dragExplorerRowTo(dndRow("drop2.cpp"), dndBodyRect.center().x,
                                  dndBodyRect.center().y);
            const bool openedOnBody = bodyDragStarted && dndEditor &&
                                      dndEditor->TabCount() == 2 &&
                                      dndEditor->TabTitle(1) == "drop2.cpp";
            check(openedOnBody,
                  "dragging a file onto the code editor body also opens it as a tab (without moving the source file)");
