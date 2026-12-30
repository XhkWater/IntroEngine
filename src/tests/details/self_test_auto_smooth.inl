// Blender-style Object -> Shade Auto Smooth: angle-split corner normals,
// context-menu integration, history and .iscene persistence.
    if (fontOk) {
        {
            const auto bentStrip = [](float degrees) {
                SceneMesh mesh;
                const float radians = degrees * kPi / 180.0f;
                mesh.vertices = {{-1.0f, 0.0f, 0.0f},
                                 {1.0f, 0.0f, 0.0f},
                                 {-1.0f, -1.0f, 0.0f},
                                 {1.0f, -1.0f, 0.0f},
                                 {-1.0f, std::cos(radians), std::sin(radians)},
                                 {1.0f, std::cos(radians), std::sin(radians)}};
                // Two quads share the edge v0-v1. Their face normals differ by
                // exactly `degrees`: one lies flat in XY, the other bends up.
                mesh.polygons = {{2, 3, 1, 0}, {0, 1, 5, 4}};
                SceneMeshEnsureUVs(mesh);
                mesh.smoothShading = true;
                mesh.autoSmoothAngle = kSceneMeshAutoSmoothAngle;
                return mesh;
            };
            const auto dot3 = [](const Vec3& a, const Vec3& b) {
                return a.x * b.x + a.y * b.y + a.z * b.z;
            };
            const SceneMesh gentle = bentStrip(20.0f);
            const std::vector<std::vector<Vec3>> gentleNormals =
                SceneMeshShadingNormals(gentle, IdentityMat4());
            const bool gentleValid = gentleNormals.size() == 2 &&
                                     gentleNormals[0].size() == 4 &&
                                     gentleNormals[1].size() == 4;
            check(gentleValid &&
                      dot3(gentleNormals[0][2], gentleNormals[1][1]) > 0.9999f &&
                      dot3(gentleNormals[0][3], gentleNormals[1][0]) > 0.9999f,
                  "Shade Auto Smooth averages shared-edge corner normals across a 20 degree bend with the default 30 degree threshold");

            const SceneMesh sharp = bentStrip(45.0f);
            const std::vector<std::vector<Vec3>> sharpNormals =
                SceneMeshShadingNormals(sharp, IdentityMat4());
            const bool sharpValid = sharpNormals.size() == 2 &&
                                    sharpNormals[0].size() == 4 &&
                                    sharpNormals[1].size() == 4;
            check(sharpValid &&
                      dot3(sharpNormals[0][2], sharpNormals[1][1]) < 0.9f &&
                      dot3(sharpNormals[0][3], sharpNormals[1][0]) < 0.9f &&
                      dot3(sharpNormals[0][2], sharpNormals[0][0]) > 0.9999f &&
                      dot3(sharpNormals[1][1], sharpNormals[1][2]) > 0.9999f,
                  "Shade Auto Smooth splits corner normals across a 45 degree bend above the default 30 degree threshold");

            SceneMesh autoCube = MakeCubeSceneMesh();
            autoCube.smoothShading = true;
            autoCube.autoSmoothAngle = kSceneMeshAutoSmoothAngle;
            const std::vector<std::vector<Vec3>> cubeNormals =
                SceneMeshShadingNormals(autoCube, IdentityMat4());
            bool cubeFaceWise = cubeNormals.size() == autoCube.polygons.size();
            for (size_t p = 0; cubeFaceWise && p < cubeNormals.size(); ++p) {
                cubeFaceWise = cubeNormals[p].size() == autoCube.polygons[p].size();
                for (size_t c = 0; cubeFaceWise && c < cubeNormals[p].size(); ++c) {
                    cubeFaceWise = dot3(cubeNormals[p][c], cubeNormals[p][0]) > 0.9999f;
                }
            }
            for (size_t p = 0; cubeFaceWise && p < cubeNormals.size(); ++p) {
                for (size_t q = p + 1; cubeFaceWise && q < cubeNormals.size(); ++q) {
                    cubeFaceWise = dot3(cubeNormals[p][0], cubeNormals[q][0]) < 0.5f;
                }
            }
            check(cubeFaceWise,
                  "Shade Auto Smooth keeps all six 90 degree cube edges hard (each face keeps its own normal)");
            SceneMesh flatCube = autoCube;
            flatCube.smoothShading = false;
            flatCube.autoSmoothAngle = 0.0f;
            check(SceneMeshShadingNormals(flatCube, IdentityMat4()).empty(),
                  "flat shaded meshes still use per-face normals and return no smooth corner normals");
        }

        {
            const std::filesystem::path autoScenePath =
                workRoot / L"shade-auto-smooth.iscene";
            SceneDocument autoDoc;
            const int cubeId = autoDoc.AddCubeObject(autoDoc.RootCollection());
            const bool autoDocSaved = autoDoc.SaveToFile(autoScenePath);
            EditorWorkspace aw(fonts, workRoot);
            aw.SetViewport(1280.0f, 800.0f, 1.0f);
            aw.SetTheme(MakeTheme(true));
            const int ap = aw.OpenSceneEditor(autoScenePath);
            UiInput aidle;
            aidle.time = 24000.0;
            aidle.mouseX = 640.0f;
            aidle.mouseY = 400.0f;
            (void)aw.Update(aidle);
            double atime = aidle.time;
            auto aAdvance = [&]() {
                atime += 0.05;
                return atime;
            };
            auto aMove = [&](float x, float y) {
                aidle.mouseX = x;
                aidle.mouseY = y;
                UiInput hover = aidle;
                hover.time = aAdvance();
                (void)aw.Update(hover);
            };
            auto aClick = [&](float x, float y, bool right = false) {
                aidle.mouseX = x;
                aidle.mouseY = y;
                UiInput down = aidle;
                down.time = aAdvance();
                if (right) {
                    down.mousePressedRight = true;
                } else {
                    down.mouseDown = true;
                    down.mousePressed = true;
                }
                (void)aw.Update(down);
                UiInput up = down;
                up.time = aAdvance();
                if (right) {
                    up.mousePressedRight = false;
                    up.mouseReleasedRight = true;
                } else {
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                }
                (void)aw.Update(up);
            };
            auto aKeys = [&](std::vector<int> keys, bool ctrl = false) {
                UiInput in = aidle;
                in.time = aAdvance();
                in.ctrl = ctrl;
                in.keys = std::move(keys);
                (void)aw.Update(in);
            };
            const Rect viewRect = aw.SceneMeshViewportRect(ap);
            const Rect pivotRect = aw.SceneObjectViewportRect(ap, cubeId);
            const Vec2 cubePoint = pivotRect.center();
            const bool cubeLocated = pivotRect.w > 1.0f && pivotRect.h > 1.0f &&
                                     viewRect.contains(cubePoint.x, cubePoint.y);
            aMove(cubePoint.x, cubePoint.y);
            aClick(cubePoint.x, cubePoint.y, true);
            const bool flatMenu = aw.ActionMenuOpen() &&
                                  aw.ActiveObjectId(ap) == cubeId &&
                                  aw.ActionMenuLabelAt(3) == "平滑着色" &&
                                  aw.ActionMenuLabelAt(4) == "自动平滑着色" &&
                                  aw.ActionMenuLabelAt(5) == "关闭调试HUD" &&
                                  aw.ActionMenuLabelAt(6) == "场景设置" &&
                                  aw.ActionMenuLabelAt(7) == "重置视角" &&
                                  aw.ActionMenuItemEnabled(4) &&
                                  aw.ActionMenuLabelAt(8).empty();
            const Rect autoItem = aw.ActionMenuItemRect(4);
            aClick(autoItem.center().x, autoItem.center().y);
            const SceneMesh autoMesh = aw.SceneObjectMesh(ap, cubeId);
            check(autoDocSaved && ap >= 0 && cubeLocated && flatMenu &&
                      !aw.ActionMenuOpen() && autoMesh.smoothShading &&
                      std::fabs(autoMesh.autoSmoothAngle - kSceneMeshAutoSmoothAngle) <
                          1.0e-4f &&
                      aw.SceneDirty(ap) &&
                      aw.SceneHistoryLabelAt(ap, aw.SceneHistoryIndex(ap)) ==
                          "自动平滑着色",
                  "right-click menu offers 自动平滑着色; choosing it enables 30 degree auto smoothing, marks the scene dirty and records 自动平滑着色 history");

            aMove(cubePoint.x, cubePoint.y);
            aClick(cubePoint.x, cubePoint.y, true);
            const bool autoMenu = aw.ActionMenuOpen() &&
                                  aw.ActionMenuLabelAt(3) == "平滑着色" &&
                                  aw.ActionMenuLabelAt(4) == "平直着色" &&
                                  aw.ActionMenuLabelAt(5) == "关闭调试HUD" &&
                                  aw.ActionMenuLabelAt(6) == "场景设置" &&
                                  aw.ActionMenuLabelAt(7) == "重置视角" &&
                                  aw.ActionMenuLabelAt(8).empty();
            check(autoMenu,
                  "an auto-smoothed mesh hides 自动平滑着色 and offers both plain 平滑着色 and 平直着色");
            aKeys({GLFW_KEY_ESCAPE});
            aKeys({GLFW_KEY_Z}, true);
            const SceneMesh undoneAuto = aw.SceneObjectMesh(ap, cubeId);
            check(!aw.ActionMenuOpen() && !undoneAuto.smoothShading &&
                      undoneAuto.autoSmoothAngle == 0.0f && !aw.SceneDirty(ap),
                  "Ctrl+Z undoes 自动平滑着色 back to the saved flat mesh");
            aKeys({GLFW_KEY_Y}, true);
            const SceneMesh redoneAuto = aw.SceneObjectMesh(ap, cubeId);
            check(redoneAuto.smoothShading &&
                      std::fabs(redoneAuto.autoSmoothAngle - kSceneMeshAutoSmoothAngle) <
                          1.0e-4f &&
                      aw.SceneDirty(ap),
                  "Ctrl+Y redoes 自动平滑着色 and restores its angle and history entry");

            const bool saved = aw.SaveScene(ap);
            SceneDocument reloaded;
            const bool reloadedOk = reloaded.LoadFromFile(autoScenePath);
            const SceneObject* reloadedCube = reloaded.FindObject(cubeId);
            check(saved && !aw.SceneDirty(ap) && reloadedOk && reloadedCube &&
                      reloadedCube->mesh.has_value() &&
                      reloadedCube->mesh->smoothShading &&
                      std::fabs(reloadedCube->mesh->autoSmoothAngle -
                                kSceneMeshAutoSmoothAngle) < 1.0e-4f,
                  "Ctrl+S persists smoothShading with autoSmoothAngle and reload restores Shade Auto Smooth");

            const bool switchedToPlain =
                aw.SetSelectedSceneObjectsSmoothShading(ap, true) &&
                aw.SceneObjectMesh(ap, cubeId).smoothShading &&
                aw.SceneObjectMesh(ap, cubeId).autoSmoothAngle == 0.0f;
            check(switchedToPlain,
                  "choosing plain 平滑着色 clears the auto-smooth angle so the whole mesh is smoothly shaded");
            aKeys({GLFW_KEY_Z}, true);
            const SceneMesh restoredAuto = aw.SceneObjectMesh(ap, cubeId);
            check(restoredAuto.smoothShading &&
                      std::fabs(restoredAuto.autoSmoothAngle - kSceneMeshAutoSmoothAngle) <
                          1.0e-4f,
                  "undo after switching back to plain smooth restores the auto-smooth angle");
        }
    }
