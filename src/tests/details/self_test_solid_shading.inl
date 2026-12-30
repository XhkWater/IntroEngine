// Smooth/flat shading commands and white solid-material behavior.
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
                      sw.ActionMenuLabelAt(3) == "关闭调试HUD" &&
                      sw.ActionMenuLabelAt(4) == "场景设置" &&
                      sw.ActionMenuLabelAt(5) == "重置视角" &&
                      sw.ActionMenuLabelAt(6).empty() && sw.ActionMenuItemEnabled(4) &&
                      sw.ActiveObjectId(sp) < 0,
                  "right-clicking the 3D view hides unavailable 平滑着色 / 平直着色 entries and lists 场景设置");
            const Rect emptySettingsItem = sw.ActionMenuItemRect(4);
            sClick(emptySettingsItem.center().x, emptySettingsItem.center().y);
            check(!sw.ActionMenuOpen() && sceneSettingsPanel == sp,
                  "clicking 场景设置 in the scene context menu requests the scene settings window");
            sw.SetSceneViewForPreview(sp, 1.3f, -0.2f, 31.0f, {3.0f, 4.0f, 5.0f}, true);
            sMove(emptyPoint.x, emptyPoint.y);
            sClick(emptyPoint.x, emptyPoint.y, true);
            int resetViewItem = -1;
            for (int item = 0; item < 16; ++item) {
                if (sw.ActionMenuLabelAt(item) == "重置视角") {
                    resetViewItem = item;
                    break;
                }
            }
            bool resetClicked = false;
            if (resetViewItem >= 0) {
                const Rect resetRect = sw.ActionMenuItemRect(resetViewItem);
                if (resetRect.w > 1.0f && resetRect.h > 1.0f) {
                    sClick(resetRect.center().x, resetRect.center().y);
                    resetClicked = true;
                }
            }
            check(resetClicked && !sw.ActionMenuOpen() &&
                      std::fabs(sw.SceneViewYaw(sp) - 0.78539816f) < 1.0e-4f &&
                      std::fabs(sw.SceneViewPitch(sp) - 0.52359878f) < 1.0e-4f &&
                      std::fabs(sw.SceneViewDistance(sp) - 14.0f) < 1.0e-4f &&
                      sw.SceneViewTarget(sp).x == 0.0f &&
                      sw.SceneViewTarget(sp).y == 0.0f &&
                      sw.SceneViewTarget(sp).z == 0.0f &&
                      !sw.SceneViewAnimating(sp),
                  "the scene context menu's 重置视角 restores the default orbit, target and distance");
            check(cubeLocated, "the cube exposes a projected face centre for right-click shading");
            sMove(cubePoint.x, cubePoint.y);
            sClick(cubePoint.x, cubePoint.y, true);
            check(sw.ActionMenuOpen() && sw.ActiveObjectId(sp) == cubeId &&
                      sw.ActionMenuLabelAt(3) == "平滑着色" &&
                      sw.ActionMenuLabelAt(4) == "自动平滑着色" &&
                      sw.ActionMenuLabelAt(5) == "关闭调试HUD" &&
                      sw.ActionMenuLabelAt(6) == "场景设置" &&
                      sw.ActionMenuLabelAt(7) == "重置视角" &&
                      sw.ActionMenuItemEnabled(3) && sw.ActionMenuItemEnabled(4) &&
                      sw.ActionMenuLabelAt(8).empty(),
                  "right-clicking an unselected flat cube selects it and shows 平滑着色 then 自动平滑着色 before 场景设置");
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
                      sw.ActionMenuLabelAt(4) == "自动平滑着色" &&
                      sw.ActionMenuLabelAt(5) == "关闭调试HUD" &&
                      sw.ActionMenuLabelAt(6) == "场景设置" &&
                      sw.ActionMenuLabelAt(7) == "重置视角" && sw.ActionMenuItemEnabled(3),
                  "right-clicking the already smooth cube hides 平滑着色 and shows 平直着色 then 自动平滑着色 before 场景设置");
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
