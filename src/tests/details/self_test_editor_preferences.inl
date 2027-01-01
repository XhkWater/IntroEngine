// Outliner parent modes, exit prompts, shortcuts, and settings window.
            // ---------------------------------------------------------------
            // Blender-style Set Child Object modes, unsaved-exit prompt and
            // panel-close prompt.
            // ---------------------------------------------------------------
            auto matrixNear = [](const Mat4& a, const Mat4& b, float epsilon) {
                for (int row = 0; row < 4; ++row) {
                    for (int column = 0; column < 4; ++column) {
                        if (std::fabs(a.m[row][column] - b.m[row][column]) > epsilon) {
                            return false;
                        }
                    }
                }
                return true;
            };
            auto vecNear = [](const Vec3& a, const Vec3& b, float epsilon) {
                return std::fabs(a.x - b.x) <= epsilon && std::fabs(a.y - b.y) <= epsilon &&
                       std::fabs(a.z - b.z) <= epsilon;
            };
            auto setTransform = [](SceneObject* object, const Vec3& position,
                                   const Vec3& rotation, const Vec3& scale) {
                if (!object) {
                    return false;
                }
                object->transform.position = position;
                object->transform.rotation = rotation;
                object->transform.scale = scale;
                return true;
            };
            const Vec3 parentPosition{10.0f, 2.0f, -4.0f};
            const Vec3 parentRotation{20.0f, -35.0f, 40.0f};
            const Vec3 parentScale{2.0f, 3.0f, 0.5f};
            const Vec3 childPosition{1.25f, -2.0f, 0.75f};
            const Vec3 childRotation{15.0f, 25.0f, -10.0f};
            const Vec3 childScale{1.25f, 0.75f, 2.0f};
            auto buildParentingModel = [&](SceneDocument& model, int& newParent,
                                           int& child) {
                const int collection = model.AddCollection(model.RootCollection());
                const int oldParent = model.AddEmptyObject(collection);
                newParent = model.AddEmptyObject(collection);
                child = model.AddEmptyObject(model.RootCollection());
                bool ok = setTransform(model.FindObject(oldParent), {5.0f, 0.0f, 0.0f},
                                       {0.0f, 0.0f, 60.0f}, {2.0f, 2.0f, 2.0f});
                ok = setTransform(model.FindObject(newParent), parentPosition,
                                  parentRotation, parentScale) &&
                     ok;
                ok = setTransform(model.FindObject(child), childPosition, childRotation,
                                  childScale) &&
                     ok;
                // Give the child a non-trivial world transform while it is
                // already parented to another object, so reparenting modes
                // that keep the world transform are distinguishable.
                ok = model.SetObjectParent(child, oldParent, SceneParentMode::WithoutInverse) &&
                     ok;
                ok = setTransform(model.FindObject(child), childPosition, childRotation,
                                  childScale) &&
                     ok;
                return ok;
            };

            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 childLocalBefore = model.LocalMatrix(child);
                const Mat4 parentWorld = model.WorldMatrix(parent);
                Mat4 expectedInverse;
                const bool inverted = InvertMat4(parentWorld, expectedInverse);
                const bool ok =
                    built && model.SetObjectParent(child, parent, SceneParentMode::Object);
                const SceneObject* childObject = model.FindObject(child);
                const SceneObject* parentObject = model.FindObject(parent);
                check(ok && inverted && childObject && parentObject &&
                          childObject->parentObjectId == parent &&
                          childObject->collectionId == parentObject->collectionId &&
                          matrixNear(model.WorldMatrix(child), childLocalBefore, 0.002f) &&
                          vecNear(childObject->transform.position, childPosition, 0.0001f) &&
                          vecNear(childObject->transform.rotation, childRotation, 0.0001f) &&
                          vecNear(childObject->transform.scale, childScale, 0.0001f) &&
                          matrixNear(childObject->parentInverse, expectedInverse, 0.002f) &&
                          !Mat4IsIdentity(childObject->parentInverse),
                      "物体 mode keeps local TRS and cancels the new parent with parent inverse");
            }
            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 worldBefore = model.WorldMatrix(child);
                const Mat4 localBefore = model.LocalMatrix(child);
                const Mat4 parentWorld = model.WorldMatrix(parent);
                Mat4 expectedInverse;
                const bool inverted = InvertMat4(parentWorld, expectedInverse);
                const bool ok =
                    built && model.SetObjectParent(child, parent, SceneParentMode::KeepTransform);
                const SceneObject* childObject = model.FindObject(child);
                check(ok && inverted && childObject &&
                          matrixNear(model.WorldMatrix(child), worldBefore, 0.003f) &&
                          matrixNear(model.LocalMatrix(child),
                                     SceneLocalMatrix(DecomposeSceneMatrix(worldBefore)),
                                     0.003f) &&
                          !matrixNear(model.LocalMatrix(child), localBefore, 0.01f) &&
                          matrixNear(childObject->parentInverse, expectedInverse, 0.002f),
                      "物体（保持变换） bakes the old world transform into local TRS and keeps it after reparenting");
            }
            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 localBefore = model.LocalMatrix(child);
                const bool ok = built && model.SetObjectParent(
                                              child, parent, SceneParentMode::WithoutInverse);
                SceneObject* childObject = model.FindObject(child);
                check(ok && childObject &&
                          Mat4IsIdentity(childObject->parentInverse) &&
                          vecNear(childObject->transform.position, {0.0f, 0.0f, 0.0f}, 0.0001f) &&
                          vecNear(childObject->transform.rotation, childRotation, 0.0001f) &&
                          vecNear(childObject->transform.scale, childScale, 0.0001f) &&
                          matrixNear(model.WorldMatrix(child),
                                     MultiplyMat4(model.WorldMatrix(parent),
                                                  model.LocalMatrix(child)),
                                     0.002f) &&
                          !matrixNear(model.WorldMatrix(child), localBefore, 0.01f),
                      "物体（无反向） clears parent inverse and snaps local position to the parent origin");
            }
            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 worldBefore = model.WorldMatrix(child);
                const Mat4 localBefore = model.LocalMatrix(child);
                const bool ok = built && model.SetObjectParent(
                                              child, parent,
                                              SceneParentMode::KeepTransformWithoutInverse);
                const SceneObject* childObject = model.FindObject(child);
                check(ok && childObject &&
                          matrixNear(model.WorldMatrix(child), worldBefore, 0.003f) &&
                          !matrixNear(model.LocalMatrix(child), localBefore, 0.01f) &&
                          !Mat4IsIdentity(childObject->parentInverse),
                      "物体（保持变换无反向） keeps the world transform while storing local TRS in the parent axes");
                check(childObject && childObject->parentObjectId == parent &&
                          model.FindObject(parent) &&
                          childObject->collectionId ==
                              model.FindObject(parent)->collectionId,
                      "choosing a parenting mode moves the child subtree into the parent's collection");
                const std::string serialized = model.ToJson();
                SceneDocument reloaded;
                const bool parsed = reloaded.LoadFromJson(serialized);
                const SceneObject* reloadedChild = reloaded.FindObject(child);
                check(parsed && reloadedChild &&
                          serialized.find("parentInverse") != std::string::npos &&
                          matrixNear(reloadedChild->parentInverse, childObject->parentInverse,
                                     0.0001f) &&
                          matrixNear(reloaded.WorldMatrix(child), model.WorldMatrix(child),
                                     0.003f),
                      "parent inverse is serialized and restores the parented world transform");
                const std::string legacyJson =
                    "{\"version\":1,\"rootCollection\":1,"
                    "\"collections\":[{\"id\":1,\"name\":\"根\",\"parent\":null}],"
                    "\"objects\":[{\"id\":2,\"name\":\"A\",\"collection\":1,"
                    "\"parent\":null,\"transform\":{\"position\":[1,2,3],"
                    "\"rotation\":[0,0,0],\"scale\":[1,1,1]}}]}";
                SceneDocument legacy;
                check(legacy.LoadFromJson(legacyJson) && legacy.FindObject(2) &&
                          Mat4IsIdentity(legacy.FindObject(2)->parentInverse),
                      "older .iscene files load with an identity parent inverse");
            }

            // The four-mode dropdown through the outliner context menu and Ctrl+P.
            const std::filesystem::path parentingScene = sceneProject / L"parenting.iscene";
            {
                std::ofstream out(parentingScene, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            }
            {
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int scenePanel = ws.OpenSceneEditor(parentingScene);
                double now = 300.0;
                auto advance = [&]() {
                    now += 0.05;
                    return now;
                };
                auto clickAt = [&](float x, float y, bool ctrl = false) {
                    UiInput down;
                    down.time = advance();
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    down.ctrl = ctrl;
                    (void)ws.Update(down);
                    UiInput up = down;
                    up.time = advance();
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)ws.Update(up);
                };
                auto rightClickAt = [&](float x, float y) {
                    UiInput down;
                    down.time = advance();
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mousePressedRight = true;
                    (void)ws.Update(down);
                    UiInput up = down;
                    up.time = advance();
                    up.mousePressedRight = false;
                    up.mouseReleasedRight = true;
                    (void)ws.Update(up);
                };
                auto sendKeys = [&](std::vector<int> keys, bool ctrl = false,
                                    bool shift = false, bool alt = false) {
                    UiInput in;
                    in.time = advance();
                    in.mouseX = 640.0f;
                    in.mouseY = 400.0f;
                    in.ctrl = ctrl;
                    in.shift = shift;
                    in.alt = alt;
                    in.keys = std::move(keys);
                    (void)ws.Update(in);
                };
                auto findRow = [&](const std::string& name) {
                    for (int i = 0; i < ws.OutlinerRowCount(scenePanel); ++i) {
                        if (ws.OutlinerRowName(scenePanel, i) == name) {
                            return i;
                        }
                    }
                    return -1;
                };
                auto clickRow = [&](const std::string& name, bool ctrl = false) {
                    const int row = findRow(name);
                    if (row < 0) {
                        return false;
                    }
                    const Rect rr = ws.OutlinerRowRect(scenePanel, row);
                    clickAt(rr.x + rr.w * 0.45f, rr.center().y, ctrl);
                    return true;
                };
                auto openSetChildFlyout = [&]() {
                    const int row = findRow("空物体.001");
                    if (row < 0) {
                        return false;
                    }
                    const Rect rr = ws.OutlinerRowRect(scenePanel, row);
                    rightClickAt(rr.x + rr.w * 0.45f, rr.center().y);
                    if (!ws.ActionMenuOpen() ||
                        !ws.ActionMenuItemEnabled(
                            static_cast<int>(OutlinerAction::SetChildObject))) {
                        return false;
                    }
                    const Rect item =
                        ws.ActionMenuItemRect(static_cast<int>(OutlinerAction::SetChildObject));
                    clickAt(item.center().x, item.center().y);
                    return ws.ActionMenuOpen() && ws.ActionSubmenuOpen();
                };

                UiInput warm;
                warm.time = advance();
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                sendKeys({GLFW_KEY_N}, true, false, true);
                Rect addItem = ws.ActionMenuItemRect(0);
                clickAt(addItem.center().x, addItem.center().y);
                const int childId = ws.ActiveObjectId(scenePanel);
                sendKeys({GLFW_KEY_N}, true, false, true);
                addItem = ws.ActionMenuItemRect(0);
                clickAt(addItem.center().x, addItem.center().y);
                const int parentId = ws.ActiveObjectId(scenePanel);
                check(childId >= 0 && parentId >= 0 && childId != parentId &&
                          ws.SceneObjectName(scenePanel, childId) == "空物体" &&
                          ws.SceneObjectName(scenePanel, parentId) == "空物体.001",
                      "two empty objects are created for the parenting menu test");

                check(clickRow("空物体") && ws.ActiveObjectId(scenePanel) == childId,
                      "the future child is clicked first");
                check(clickRow("空物体.001", true) &&
                          ws.ActiveObjectId(scenePanel) == parentId &&
                          ws.OutlinerSelectedCount(scenePanel) == 2,
                      "Ctrl+click makes the future parent active while keeping both selected");
                ws.DismissActionMenu();
                check(openSetChildFlyout() &&
                          ws.ActionSubmenuLabelAt(0) == "物体" &&
                          ws.ActionSubmenuLabelAt(1) == "物体（保持变换）" &&
                          ws.ActionSubmenuLabelAt(2) == "物体（无反向）" &&
                          ws.ActionSubmenuLabelAt(3) == "物体（保持变换无反向）" &&
                          ws.ActionSubmenuLabelAt(4).empty() &&
                          ws.SceneObjectParent(scenePanel, childId) == -1,
                      "设置子物体 opens a dropdown with the four Blender modes and does not bind yet");
                sendKeys({GLFW_KEY_ESCAPE});
                check(!ws.ActionMenuOpen() &&
                          ws.SceneObjectParent(scenePanel, childId) == -1,
                      "Esc closes the four-mode dropdown without parenting the child");
                check(clickRow("空物体") && clickRow("空物体.001", true) &&
                          openSetChildFlyout(),
                      "the parenting dropdown can be reopened from the outliner menu");
                Rect modeItem = ws.ActionSubmenuItemRect(1);
                clickAt(modeItem.center().x, modeItem.center().y);
                check(!ws.ActionMenuOpen() &&
                          ws.SceneObjectParent(scenePanel, childId) == parentId &&
                          ws.SceneObjectCollection(scenePanel, childId) ==
                              ws.SceneObjectCollection(scenePanel, parentId) &&
                          ws.SceneDirty(scenePanel),
                      "choosing 物体（保持变换） in the dropdown binds the child to the active parent");

                check(clickRow("空物体") && clickRow("空物体.001", true),
                      "child and future parent can be selected again for Ctrl+P");
                sendKeys({GLFW_KEY_P}, true, false, false);
                check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "物体" &&
                          ws.ActionMenuLabelAt(1) == "物体（保持变换）" &&
                          ws.ActionMenuLabelAt(2) == "物体（无反向）" &&
                          ws.ActionMenuLabelAt(3) == "物体（保持变换无反向）",
                      "Ctrl+P opens the same four-option parenting dropdown");
                sendKeys({GLFW_KEY_ESCAPE});
                check(!ws.ActionMenuOpen(), "Esc dismisses the Ctrl+P parenting dropdown");
            }

            // Unsaved-changes confirmation for editor exit and panel close.
            auto sendWorkspaceKeys = [](EditorWorkspace& ws, double& now,
                                        std::vector<int> keys, bool ctrl = false,
                                        bool shift = false, bool alt = false) {
                UiInput in;
                now += 0.05;
                in.time = now;
                in.mouseX = 640.0f;
                in.mouseY = 400.0f;
                in.ctrl = ctrl;
                in.shift = shift;
                in.alt = alt;
                in.keys = std::move(keys);
                (void)ws.Update(in);
            };
            auto sendWorkspaceClick = [](EditorWorkspace& ws, double& now, float x, float y) {
                UiInput down;
                now += 0.05;
                down.time = now;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)ws.Update(down);
                UiInput up = down;
                now += 0.05;
                up.time = now;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
            };
            auto createEmptyForTest = [&](EditorWorkspace& ws, double& now) {
                sendWorkspaceKeys(ws, now, {GLFW_KEY_N}, true, false, true);
                const Rect item = ws.ActionMenuItemRect(0);
                sendWorkspaceClick(ws, now, item.center().x, item.center().y);
            };
            auto writeEmptyScene = [](const std::filesystem::path& path) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            };
            auto fileContains = [](const std::filesystem::path& path, const std::string& text) {
                std::ifstream in(path, std::ios::binary);
                std::string contents((std::istreambuf_iterator<char>(in)),
                                     std::istreambuf_iterator<char>());
                return contents.find(text) != std::string::npos;
            };

            {
                const std::filesystem::path cleanScene = sceneProject / L"exit-clean.iscene";
                writeEmptyScene(cleanScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(cleanScene);
                UiInput warm;
                warm.time = 400.0;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                check(!ws.SceneDirty(p) && ws.RequestEditorExit() && ws.ExitApproved() &&
                          !ws.ModalOpen(),
                      "a clean scene editor exits immediately without a prompt");
            }
            {
                const std::filesystem::path exitScene = sceneProject / L"exit.iscene";
                writeEmptyScene(exitScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(exitScene);
                double now = 420.0;
                UiInput warm;
                warm.time = now;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                createEmptyForTest(ws, now);
                check(ws.SceneDirty(p) && ws.SceneObjectCount(p) == 1 &&
                          ws.PanelTitleAt(0) == "*exit.iscene",
                      "editing the exit.iscene scene marks it unsaved");
                const bool immediateExit = ws.RequestEditorExit();
                check(!immediateExit && ws.ModalOpen() && !ws.ExitApproved() &&
                          ws.SceneDirty(p) && ws.PanelCount() == 1 &&
                          ws.ModalConfirmRect().w > 0.0f && ws.ModalDiscardRect().w > 0.0f &&
                          ws.ModalCancelRect().w > 0.0f &&
                          !fileContains(exitScene, "空物体"),
                      "exiting with an unsaved scene opens a save / discard / cancel prompt");
                sendWorkspaceKeys(ws, now, {GLFW_KEY_ESCAPE});
                check(!ws.ModalOpen() && !ws.ExitApproved() && ws.SceneDirty(p) &&
                          ws.PanelCount() == 1 && ws.SceneObjectCount(p) == 1,
                      "Esc / 取消 in the exit prompt stays in the editor with the scene intact");
                check(!ws.RequestEditorExit() && ws.ModalOpen(),
                      "the exit prompt opens again on the next exit attempt");
                const Rect discard = ws.ModalDiscardRect();
                sendWorkspaceClick(ws, now, discard.center().x, discard.center().y);
                check(ws.ExitApproved() && !ws.ModalOpen() && ws.SceneDirty(p) &&
                          !fileContains(exitScene, "空物体"),
                      "不保存 exits without writing the unsaved scene to disk");
            }
            {
                const std::filesystem::path saveScene = sceneProject / L"exit-save.iscene";
                writeEmptyScene(saveScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(saveScene);
                double now = 450.0;
                UiInput warm;
                warm.time = now;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                createEmptyForTest(ws, now);
                check(ws.SceneDirty(p) && !ws.RequestEditorExit() && ws.ModalOpen(),
                      "the unsaved save-scene prompt is shown before exit");
                const Rect confirm = ws.ModalConfirmRect();
                sendWorkspaceClick(ws, now, confirm.center().x, confirm.center().y);
                check(ws.ExitApproved() && !ws.ModalOpen() && !ws.SceneDirty(p) &&
                          ws.PanelTitleAt(0) == "exit-save.iscene" &&
                          fileContains(saveScene, "空物体"),
                      "保存 writes the unsaved scene and then approves the exit");
            }
            {
                const std::filesystem::path panelScene = sceneProject / L"exit-panel.iscene";
                writeEmptyScene(panelScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(panelScene);
                double now = 480.0;
                UiInput warm;
                warm.time = now;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                createEmptyForTest(ws, now);
                Rect closeRect = ws.PanelCloseRect(p);
                sendWorkspaceClick(ws, now, closeRect.center().x, closeRect.center().y);
                check(ws.ModalOpen() && ws.PanelCount() == 1 && ws.SceneDirty(p) &&
                          !fileContains(panelScene, "空物体"),
                      "closing a dirty scene editor panel prompts before discarding it");
                sendWorkspaceKeys(ws, now, {GLFW_KEY_ESCAPE});
                check(!ws.ModalOpen() && ws.PanelCount() == 1 && ws.SceneDirty(p),
                      "cancelling the panel-close prompt keeps the scene editor panel open");
                closeRect = ws.PanelCloseRect(p);
                sendWorkspaceClick(ws, now, closeRect.center().x, closeRect.center().y);
                check(ws.ModalOpen() && ws.PanelCount() == 1,
                      "the panel-close prompt reappears for the unsaved panel");
                const Rect confirm = ws.ModalConfirmRect();
                sendWorkspaceClick(ws, now, confirm.center().x, confirm.center().y);
                check(!ws.ModalOpen() && ws.PanelCount() == 0 &&
                          fileContains(panelScene, "空物体"),
                      "saving from the panel-close prompt persists the scene and closes the panel");
            }
        }

        {
            EditorWorkspace layoutSource(fonts, workspaceProject);
            layoutSource.SetViewport(1280.0f, 800.0f, 1.0f);
            layoutSource.SetTheme(MakeTheme(true));
            const int first = layoutSource.OpenPanel(PanelType::FileExplorer);
            const int second = layoutSource.OpenPanel(PanelType::CodeEditor);
            const int third = layoutSource.OpenPanel(PanelType::SceneEditor);
            (void)first;
            (void)third;
            const Rect edge = layoutSource.SplitterRects().front();
            const float dividerX = edge.center().x;
            UiInput edgeDown;
            edgeDown.time = 50.0;
            edgeDown.mouseX = dividerX;
            edgeDown.mouseY = 300.0f;
            edgeDown.mouseDown = true;
            edgeDown.mousePressed = true;
            (void)layoutSource.Update(edgeDown);
            UiInput edgeMove = edgeDown;
            edgeMove.time = 50.05;
            edgeMove.mousePressed = false;
            edgeMove.mouseX = dividerX + 64.0f;
            (void)layoutSource.Update(edgeMove);
            UiInput edgeUp = edgeMove;
            edgeUp.time = 50.1;
            edgeUp.mouseDown = false;
            edgeUp.mouseReleased = true;
            (void)layoutSource.Update(edgeUp);
            const Rect title = layoutSource.PanelTitleRect(second);
            UiInput activateDown;
            activateDown.time = 50.2;
            activateDown.mouseX = title.center().x;
            activateDown.mouseY = title.center().y;
            activateDown.mouseDown = true;
            activateDown.mousePressed = true;
            (void)layoutSource.Update(activateDown);
            UiInput activateUp = activateDown;
            activateUp.time = 50.25;
            activateUp.mouseDown = false;
            activateUp.mouseReleased = true;
            (void)layoutSource.Update(activateUp);
            check(layoutSource.ActivePanelId() == second,
                  "clicking a panel header activates it before saving");
            const std::string serialized = layoutSource.SerializeLayout();

            EditorWorkspace layoutRestored(fonts, workspaceProject);
            layoutRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            layoutRestored.SetTheme(MakeTheme(true));
            check(layoutRestored.RestoreLayout(serialized),
                  "serialized editor layout restores");
            bool layoutMatches = layoutRestored.PanelCount() == layoutSource.PanelCount() &&
                                 layoutRestored.SplitterCount() ==
                                     layoutSource.SplitterCount() &&
                                 layoutRestored.ActivePanelId() ==
                                     layoutRestored.PanelIdAt(1);
            for (int i = 0;
                 layoutMatches && i < layoutSource.PanelCount(); ++i) {
                const int sourceId = layoutSource.PanelIdAt(i);
                const int restoredId = layoutRestored.PanelIdAt(i);
                layoutMatches =
                    layoutSource.PanelTitleAt(i) == layoutRestored.PanelTitleAt(i) &&
                    layoutSource.PanelTypeAt(i) == layoutRestored.PanelTypeAt(i) &&
                    sameRect(layoutSource.PanelRect(sourceId),
                             layoutRestored.PanelRect(restoredId));
            }
            check(layoutMatches,
                  "restored layout keeps panel types, order, split ratios and active panel");

            const int countBefore = layoutRestored.PanelCount();
            check(!layoutRestored.RestoreLayout("{ not valid json") &&
                      layoutRestored.PanelCount() == countBefore,
                  "invalid saved layout is ignored without losing panels");

            {
                const int midId = layoutRestored.PanelIdAt(1);
                const Rect header = layoutRestored.PanelHeaderRect(midId);
                UiInput middleClick;
                middleClick.time = 51.0;
                middleClick.mouseX = header.x + std::min(header.w * 0.5f, 40.0f);
                middleClick.mouseY = header.center().y;
                middleClick.mousePressedMiddle = true;
                (void)layoutRestored.Update(middleClick);
                bool midStillPresent = false;
                for (int i = 0; i < layoutRestored.PanelCount(); ++i) {
                    if (layoutRestored.PanelIdAt(i) == midId) {
                        midStillPresent = true;
                    }
                }
                check(layoutRestored.PanelCount() == countBefore - 1 && !midStillPresent,
                      "middle-clicking a panel title bar closes that panel");
            }
            {
                int explorerId = -1;
                for (int i = 0; i < layoutRestored.PanelCount(); ++i) {
                    const int id = layoutRestored.PanelIdAt(i);
                    if (layoutRestored.PanelTypeAt(i) == PanelType::FileExplorer) {
                        explorerId = id;
                        break;
                    }
                }
                const int countBeforeExplorer = layoutRestored.PanelCount();
                const Rect explorerTitle = layoutRestored.PanelTitleRect(explorerId);
                check(explorerId >= 0 && layoutRestored.PanelHeaderRect(explorerId).empty() &&
                          !explorerTitle.empty(),
                      "文件资源管理器 uses its root title row instead of a separate header");
                UiInput middleClick;
                middleClick.time = 51.2;
                middleClick.mouseX = explorerTitle.x + std::min(explorerTitle.w * 0.5f, 40.0f);
                middleClick.mouseY = explorerTitle.center().y;
                middleClick.mousePressedMiddle = true;
                (void)layoutRestored.Update(middleClick);
                bool explorerStillPresent = false;
                for (int i = 0; i < layoutRestored.PanelCount(); ++i) {
                    if (layoutRestored.PanelIdAt(i) == explorerId) {
                        explorerStillPresent = true;
                    }
                }
                check(layoutRestored.PanelCount() == countBeforeExplorer - 1 &&
                          !explorerStillPresent,
                      "middle-clicking the 文件资源管理器 title row closes that panel");
            }

            const std::filesystem::path layoutFile = workRoot / L"editor-layout-store.json";
            check(SaveProjectLayout(layoutFile, workspaceProject, serialized),
                  "editor layout saves to the layout store");
            std::string loadedLayout;
            check(LoadProjectLayout(layoutFile, workspaceProject, loadedLayout) &&
                      !loadedLayout.empty(),
                  "editor layout loads back from the layout store");
            EditorWorkspace fileRestored(fonts, workspaceProject);
            fileRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            fileRestored.SetTheme(MakeTheme(true));
            check(fileRestored.RestoreLayout(loadedLayout) &&
                      fileRestored.PanelCount() == layoutSource.PanelCount() &&
                      sameRect(fileRestored.PanelRect(fileRestored.PanelIdAt(0)),
                               layoutSource.PanelRect(first)),
                  "layout loaded from disk restores the dock tree");
            const std::filesystem::path otherLayoutProject =
                workRoot / L"other-layout-project";
            std::filesystem::create_directories(otherLayoutProject, ec);
            check(!LoadProjectLayout(layoutFile, otherLayoutProject, loadedLayout),
                  "layout store keeps projects separate");
            check(SaveProjectLayout(layoutFile, otherLayoutProject, serialized) &&
                      LoadProjectLayout(layoutFile, workspaceProject, loadedLayout),
                  "saving another project's layout keeps existing entries");
        }

        {
            const std::filesystem::path selectProject = workRoot / L"selection-project";
            std::filesystem::create_directories(selectProject / L"folderA", ec);
            std::filesystem::create_directories(selectProject / L"folderB", ec);
            {
                auto writeFile = [&](const std::filesystem::path& path, const char* text) {
                    std::ofstream out(path, std::ios::binary | std::ios::trunc);
                    out << text;
                };
                writeFile(selectProject / L"alpha.txt", "alpha\n");
                writeFile(selectProject / L"beta.txt", "beta\n");
                writeFile(selectProject / L"gamma.txt", "gamma\n");
                writeFile(selectProject / L"folderA" / L"inside.txt", "inside\n");
            }
            EditorPage selectEditor(fonts);
            selectEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            selectEditor.SetTheme(MakeTheme(true));
            selectEditor.SetProjectRoot(selectProject);
            selectEditor.CloseTransientForPreview();
            auto& sel = selectEditor.Workspace();
            const int selPanel = sel.OpenPanel(PanelType::FileExplorer);
            UiInput settle;
            settle.time = 40.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)selectEditor.Update(settle);
            auto findSelRow = [&](const std::string& name) {
                for (int i = 0; i < sel.ExplorerRowCount(selPanel); ++i) {
                    if (sel.ExplorerRowName(selPanel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickSelRow = [&](const std::string& name, double time, bool ctrlMod,
                                   bool shiftMod) {
                const int row = findSelRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = sel.ExplorerRowRect(selPanel, row);
                const float x = rowRect.x + 120.0f;
                const float y = rowRect.center().y;
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.ctrl = ctrlMod;
                down.shift = shiftMod;
                (void)selectEditor.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)selectEditor.Update(up);
                return true;
            };
            auto pressSelShortcut = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.ctrl = true;
                input.keys = {GLFW_KEY_LEFT_CONTROL, key};
                (void)selectEditor.Update(input);
            };

            check(clickSelRow("alpha.txt", 40.1, false, false),
                  "explorer selection test row exists");
            check(sel.ExplorerSelectedCount(selPanel) == 1 &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("alpha.txt")),
                  "clicking a file selects it");
            check(clickSelRow("gamma.txt", 40.2, false, true),
                  "shift-clicking another file works");
            check(sel.ExplorerSelectedCount(selPanel) == 3 &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("alpha.txt")) &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("beta.txt")) &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("gamma.txt")) &&
                      !sel.ExplorerRowSelected(selPanel, findSelRow("folderA")),
                  "shift-click selects the contiguous row range");

            pressSelShortcut(GLFW_KEY_C, 40.3);
            check(sel.ExplorerClipboardCount() == 3 && !sel.ExplorerClipboardCut(),
                  "Ctrl+C copies the selected files");
            pressSelShortcut(GLFW_KEY_V, 40.4);
            check(std::filesystem::exists(selectProject / L"alpha (2).txt", ec) &&
                      std::filesystem::exists(selectProject / L"beta (2).txt", ec) &&
                      std::filesystem::exists(selectProject / L"gamma (2).txt", ec),
                  "Ctrl+V pastes every copied file");
            check(sel.ExplorerSelectedCount(selPanel) == 3,
                  "pasted files become the new selection");

            pressSelShortcut(GLFW_KEY_A, 40.5);
            check(sel.ExplorerSelectedCount(selPanel) == 8,
                  "Ctrl+A selects all visible files and folders");

            check(clickSelRow("beta.txt", 40.6, false, false),
                  "clicking resets the selection");
            check(clickSelRow("gamma.txt", 40.7, true, false) &&
                      sel.ExplorerSelectedCount(selPanel) == 2,
                  "Ctrl+click adds a second row to the selection");
            pressSelShortcut(GLFW_KEY_X, 40.8);
            check(sel.ExplorerClipboardCount() == 2 && sel.ExplorerClipboardCut(),
                  "Ctrl+X cuts the selected files");
            check(clickSelRow("folderA", 40.9, false, false),
                  "clicking a folder targets it for paste");
            pressSelShortcut(GLFW_KEY_V, 41.0);
            check(std::filesystem::exists(selectProject / L"folderA" / L"beta.txt", ec) &&
                      std::filesystem::exists(selectProject / L"folderA" / L"gamma.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"beta.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"gamma.txt", ec),
                  "Ctrl+V moves the cut files into the selected folder");
            check(sel.ExplorerClipboardCount() == 0 && !sel.ExplorerClipboardCut(),
                  "cut clipboard clears after pasting");
            check(sel.ExplorerSelectedCount(selPanel) == 2,
                  "moved files become the selection");

            {
                const int dragSource = findSelRow("alpha (2).txt");
                const int dragTarget = findSelRow("folderB");
                check(dragSource >= 0 && dragTarget >= 0, "drag test rows exist");
                if (dragSource >= 0 && dragTarget >= 0) {
                    const Rect srcRect = sel.ExplorerRowRect(selPanel, dragSource);
                    const Rect dstRect = sel.ExplorerRowRect(selPanel, dragTarget);
                    const float sx = srcRect.x + 120.0f;
                    const float sy = srcRect.center().y;
                    const float tx = dstRect.x + 120.0f;
                    const float ty = dstRect.center().y;
                    UiInput down;
                    down.time = 41.2;
                    down.mouseX = sx;
                    down.mouseY = sy;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)selectEditor.Update(down);
                    UiInput move = down;
                    move.time = 41.25;
                    move.mousePressed = false;
                    move.mouseX = tx;
                    move.mouseY = ty;
                    (void)selectEditor.Update(move);
                    check(sel.IsDraggingFiles(), "dragging a file row starts a file drag");
                    UiInput up = move;
                    up.time = 41.3;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    (void)selectEditor.Update(up);
                    check(!sel.IsDraggingFiles(), "dropping finishes the file drag");
                }
            }
            check(!std::filesystem::exists(selectProject / L"alpha (2).txt", ec) &&
                      std::filesystem::exists(selectProject / L"folderB" / L"alpha (2).txt",
                                              ec),
                  "dropping a dragged file on a folder moves it there");

            {
                const int betaRow = findSelRow("beta.txt");
                check(betaRow >= 0, "expanded target folder shows moved children");
                if (betaRow >= 0) {
                    const Rect srcRect = sel.ExplorerRowRect(selPanel, betaRow);
                    const Rect titleRect = sel.PanelTitleRect(selPanel);
                    UiInput down;
                    down.time = 41.4;
                    down.mouseX = srcRect.x + 120.0f;
                    down.mouseY = srcRect.center().y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)selectEditor.Update(down);
                    UiInput move = down;
                    move.time = 41.45;
                    move.mousePressed = false;
                    move.mouseX = titleRect.x + 120.0f;
                    move.mouseY = titleRect.center().y;
                    (void)selectEditor.Update(move);
                    check(sel.IsDraggingFiles(),
                          "dragging a child file starts a file drag");
                    UiInput up = move;
                    up.time = 41.5;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    (void)selectEditor.Update(up);
                }
            }
            check(std::filesystem::exists(selectProject / L"beta.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"folderA" / L"beta.txt", ec),
                  "dropping on the project title row moves the file to the root");

            check(clickSelRow("alpha.txt", 41.6, false, false) &&
                      clickSelRow("beta.txt", 41.7, true, false),
                  "two files can be selected for a multi-file drag");
            {
                const int alphaRow = findSelRow("alpha.txt");
                const int folderRow = findSelRow("folderA");
                check(alphaRow >= 0 && folderRow >= 0,
                      "multi-file drag rows exist");
                if (alphaRow >= 0 && folderRow >= 0) {
                    const Rect srcRect = sel.ExplorerRowRect(selPanel, alphaRow);
                    const Rect dstRect = sel.ExplorerRowRect(selPanel, folderRow);
                    UiInput down;
                    down.time = 41.8;
                    down.mouseX = srcRect.x + 120.0f;
                    down.mouseY = srcRect.center().y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)selectEditor.Update(down);
                    UiInput move = down;
                    move.time = 41.85;
                    move.mousePressed = false;
                    move.mouseX = dstRect.x + 120.0f;
                    move.mouseY = dstRect.center().y;
                    (void)selectEditor.Update(move);
                    UiInput up = move;
                    up.time = 41.9;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    (void)selectEditor.Update(up);
                }
            }
            check(std::filesystem::exists(selectProject / L"folderA" / L"alpha.txt", ec) &&
                      std::filesystem::exists(selectProject / L"folderA" / L"beta.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"alpha.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"beta.txt", ec),
                  "dragging a multi-selection moves every selected file");
        }

        {
            const std::filesystem::path interactionProject =
                workRoot / L"interaction-project";
            std::filesystem::create_directories(interactionProject / L"apple-folder", ec);
            std::filesystem::create_directories(interactionProject / L"apricot-folder", ec);
            auto writeFile = [&](const std::filesystem::path& path, const char* text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            writeFile(interactionProject / L"Alpha.txt", "alpha\n");
            writeFile(interactionProject / L"alpine.txt", "alpine\n");
            writeFile(interactionProject / L"Banana.txt", "banana\n");
            writeFile(interactionProject / L"文档.txt", "doc\n");
            writeFile(interactionProject / L"apple-folder" / L"seed.txt", "seed\n");
            writeFile(interactionProject / L"apricot-folder" / L"taste.txt", "taste\n");

            EditorPage interactEditor(fonts);
            interactEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            interactEditor.SetTheme(MakeTheme(true));
            interactEditor.SetProjectRoot(interactionProject);
            interactEditor.CloseTransientForPreview();
            auto& interact = interactEditor.Workspace();
            const int interactPanel = interact.OpenPanel(PanelType::FileExplorer);
            UiInput settle;
            settle.time = 40.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)interactEditor.Update(settle);

            auto findInteractRow = [&](const std::string& name) {
                for (int i = 0; i < interact.ExplorerRowCount(interactPanel); ++i) {
                    if (interact.ExplorerRowName(interactPanel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickInteractRow = [&](const std::string& name, double time, bool ctrlMod,
                                        bool shiftMod) {
                const int row = findInteractRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = interact.ExplorerRowRect(interactPanel, row);
                const float x = rowRect.x + 120.0f;
                const float y = rowRect.center().y;
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.ctrl = ctrlMod;
                down.shift = shiftMod;
                (void)interactEditor.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)interactEditor.Update(up);
                return true;
            };
            auto typeInteractText = [&](const std::string& text, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                size_t index = 0;
                while (index < text.size()) {
                    input.chars.push_back(Utf8Decode(text, index));
                }
                (void)interactEditor.Update(input);
            };
            auto pressInteractBackspace = [&](double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                input.keys = {GLFW_KEY_BACKSPACE};
                (void)interactEditor.Update(input);
            };

            check(findInteractRow("apple-folder") >= 0 &&
                      findInteractRow("apricot-folder") >= 0 &&
                      findInteractRow("Alpha.txt") >= 0 &&
                      findInteractRow("alpine.txt") >= 0 &&
                      findInteractRow("Banana.txt") >= 0 &&
                      findInteractRow("文档.txt") >= 0,
                  "interaction test rows exist");

            check(clickInteractRow("apple-folder", 40.1, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "first Shift+click starts a range pair");
            check(clickInteractRow("apricot-folder", 40.2, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")),
                  "second Shift+click completes the first range");
            check(clickInteractRow("alpine.txt", 40.3, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 3 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Banana.txt")),
                  "third Shift+click starts a second range and keeps the first");
            check(clickInteractRow("文档.txt", 40.4, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 5 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("文档.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")),
                  "four Shift+clicks select two separate ranges");

            check(clickInteractRow("Banana.txt", 42.0, false, false),
                  "plain click selects the interaction row");
            check(clickInteractRow("apricot-folder", 42.1, false, true),
                  "shift-click a folder after selecting a file works");
            check(interact.ExplorerSelectedCount(interactPanel) == 4 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("apple-folder")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("文档.txt")),
                  "shift-click selects both files, the folder between them and every row between");

            check(clickInteractRow("Alpha.txt", 42.2, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 3 &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")),
                  "Ctrl+click toggles a single selected row off");
            check(clickInteractRow("apple-folder", 42.3, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 4 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "Ctrl+click adds one row at a time");
            check(clickInteractRow("Alpha.txt", 42.4, false, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1,
                  "plain click resets the interaction selection");
            check(clickInteractRow("alpine.txt", 42.5, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      clickInteractRow("Alpha.txt", 42.6, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")),
                  "Ctrl+click independently selects and deselects one row");

            check(clickInteractRow("apple-folder", 42.7, false, false) &&
                      clickInteractRow("apricot-folder", 42.75, false, true),
                  "first shift-click range selects the two folders");
            check(clickInteractRow("alpine.txt", 42.8, true, false) &&
                      clickInteractRow("文档.txt", 42.85, false, true),
                  "Ctrl+click then shift-click selects a second range");
            check(interact.ExplorerSelectedCount(interactPanel) == 5 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("文档.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")),
                  "two shift-click ranges stay selected as two groups");

            typeInteractText("al", 43.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "typing a name prefix selects the first matching item");
            typeInteractText("p", 43.05);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "multiple prefix matches keep the first matching item");
            typeInteractText("i", 43.1);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")),
                  "typing more characters narrows the type-ahead selection");
            pressInteractBackspace(43.2);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "Backspace removes the last type-ahead character");

            typeInteractText("b", 44.6);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Banana.txt")),
                  "type-ahead starts over after a pause");
            typeInteractText("A", 46.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "type-ahead matches case-insensitively and picks the first of several folders");
            typeInteractText("L", 46.1);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "uppercase typed characters keep extending the prefix");

            typeInteractText("文档", 48.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("文档.txt")),
                  "type-ahead supports non-ASCII names");

            check(clickInteractRow("Banana.txt", 48.5, false, false), "click before retyping");
            typeInteractText("a", 48.6);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "clicking clears the previous type-ahead buffer");
            check(clickInteractRow("alpine.txt", 48.8, false, false) &&
                      clickInteractRow("Banana.txt", 48.9, true, false),
                  "two items can be selected before checking matched rows");
            typeInteractText("zz", 49.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")),
                  "an unmatched type-ahead prefix leaves the selection unchanged");

            const Rect interactPanelRect = interact.PanelRect(interactPanel);
            const float blankX = interactPanelRect.x + 120.0f;
            const float blankY = interactPanelRect.bottom() - 8.0f;
            UiInput blankDown;
            blankDown.time = 50.0;
            blankDown.mouseX = blankX;
            blankDown.mouseY = blankY;
            blankDown.mouseDown = true;
            blankDown.mousePressed = true;
            (void)interactEditor.Update(blankDown);
            UiInput blankUp = blankDown;
            blankUp.time = 50.05;
            blankUp.mouseDown = false;
            blankUp.mouseReleased = true;
            (void)interactEditor.Update(blankUp);
            check(interact.ExplorerSelectedCount(interactPanel) == 0,
                  "clicking the empty explorer area clears every selection");

            auto pressInteractKey = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                input.keys = {key};
                (void)interactEditor.Update(input);
            };
            auto pressInteractKeyMod = [&](int key, bool ctrlMod, bool shiftMod,
                                           double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                input.keys = {key};
                input.ctrl = ctrlMod;
                input.shift = shiftMod;
                (void)interactEditor.Update(input);
            };

            check(clickInteractRow("Alpha.txt", 52.0, false, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1,
                  "a file can be selected before keyboard multi-selection");
            pressInteractKeyMod(GLFW_KEY_DOWN, false, true, 52.1);
            check(interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")),
                  "Shift+Down extends the selection to the next file");
            pressInteractKeyMod(GLFW_KEY_DOWN, false, true, 52.2);
            check(interact.ExplorerSelectedCount(interactPanel) == 3 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Banana.txt")),
                  "repeated Shift+Down keeps extending the selected range");
            pressInteractKeyMod(GLFW_KEY_UP, false, true, 52.3);
            check(interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Banana.txt")),
                  "Shift+Up shrinks the keyboard selection");
            pressInteractKeyMod(GLFW_KEY_UP, false, true, 52.4);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "Shift+Up returns to the anchor item");
            pressInteractKey(GLFW_KEY_DOWN, 52.5);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "plain Down moves the single selection");
            pressInteractKey(GLFW_KEY_UP, 52.6);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "plain Up moves the single selection back");

            check(clickInteractRow("Alpha.txt", 53.0, false, false),
                  "rename test file selected");
            pressInteractKey(GLFW_KEY_F2, 53.1);
            check(interact.InlineEditActive() && interact.InlineEditText() == "Alpha.txt" &&
                      interact.InlineEditSelectionStart() == 0 &&
                      interact.InlineEditSelectionEnd() == 9,
                  "F2 selects the whole inline edit value");
            typeInteractText("beta.txt", 53.2);
            check(interact.InlineEditText() == "beta.txt",
                  "typing replaces the selected inline edit value");
            pressInteractKeyMod(GLFW_KEY_A, true, false, 53.3);
            check(interact.InlineEditSelectionStart() == 0 &&
                      interact.InlineEditSelectionEnd() == 8,
                  "inline edit supports Ctrl+A");
            pressInteractKeyMod(GLFW_KEY_C, true, false, 53.4);
            pressInteractKey(GLFW_KEY_LEFT, 53.5);
            check(interact.InlineEditCaret() == 0 &&
                      interact.InlineEditSelectionStart() == 0 &&
                      interact.InlineEditSelectionEnd() == 0,
                  "inline edit Left collapses the selection");
            pressInteractKeyMod(GLFW_KEY_V, true, false, 53.6);
            check(interact.InlineEditText() == "beta.txtbeta.txt",
                  "inline edit Ctrl+C / Ctrl+V copy and paste text");
            pressInteractKey(GLFW_KEY_HOME, 53.7);
            pressInteractKey(GLFW_KEY_RIGHT, 53.8);
            pressInteractKeyMod(GLFW_KEY_RIGHT, false, true, 53.9);
            pressInteractKeyMod(GLFW_KEY_RIGHT, false, true, 54.0);
            check(interact.InlineEditSelectionStart() == 1 &&
                      interact.InlineEditSelectionEnd() == 3,
                  "inline edit Shift+Right selects a range");
            pressInteractKeyMod(GLFW_KEY_X, true, false, 54.1);
            check(interact.InlineEditText() == "ba.txtbeta.txt",
                  "inline edit Ctrl+X cuts the selected range");
            pressInteractKey(GLFW_KEY_LEFT, 54.2);
            pressInteractKeyMod(GLFW_KEY_V, true, false, 54.3);
            check(interact.InlineEditText() == "etba.txtbeta.txt",
                  "inline edit Left moves to the start and pastes there");
            pressInteractKey(GLFW_KEY_ESCAPE, 54.4);
            check(!interact.InlineEditActive() &&
                      std::filesystem::exists(interactionProject / L"Alpha.txt", ec) &&
                      !std::filesystem::exists(interactionProject / L"beta.txt", ec),
                  "Esc cancels the inline edit without renaming files");

            check(clickInteractRow("interaction-project", 60.0, false, false) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("interaction-project")),
                  "root row can be selected for editing");
            pressInteractKey(GLFW_KEY_F2, 60.1);
            check(interact.InlineEditActive() &&
                      interact.InlineEditText() == "interaction-project",
                  "F2 on the root row edits the project-qualified root path");
            typeInteractText("apple-folder", 60.2);
            pressInteractKey(GLFW_KEY_ENTER, 60.3);
            check(!interact.InlineEditActive() &&
                      interact.ExplorerRowName(interactPanel, 0) ==
                          "interaction-project\\apple-folder" &&
                      interact.ExplorerRowCount(interactPanel) == 2 &&
                      interact.ExplorerRowName(interactPanel, 1) == "seed.txt",
                  "confirming a relative path switches the root and shows project\\folder");

            check(clickInteractRow("interaction-project\\apple-folder", 61.0, false, false) &&
                      interact.ExplorerRowSelected(interactPanel, 0),
                  "changed root row can be selected again");
            pressInteractKey(GLFW_KEY_F2, 61.1);
            check(interact.InlineEditActive() &&
                      interact.InlineEditText() == "interaction-project\\apple-folder",
                  "editing starts from the current project-qualified root");
            typeInteractText("..", 61.2);
            pressInteractKey(GLFW_KEY_ENTER, 61.3);
            check(interact.InlineEditActive() &&
                      interact.ExplorerRowName(interactPanel, 0) ==
                          "interaction-project\\apple-folder",
                  "a directory outside the project root is rejected");
            pressInteractKey(GLFW_KEY_ESCAPE, 61.4);
            check(!interact.InlineEditActive(),
                  "Esc cancels root directory editing");

            const std::filesystem::path apricotDir = interactionProject / L"apricot-folder";
            check(clickInteractRow("interaction-project\\apple-folder", 62.0, false, false),
                  "root row can be selected before entering an absolute path");
            pressInteractKey(GLFW_KEY_F2, 62.1);
            typeInteractText(platform::PathToUtf8(apricotDir), 62.2);
            pressInteractKey(GLFW_KEY_ENTER, 62.3);
            check(!interact.InlineEditActive() &&
                      interact.ExplorerRowName(interactPanel, 0) ==
                          "interaction-project\\apricot-folder" &&
                      findInteractRow("taste.txt") >= 0,
                  "an absolute directory inside the project root can become the root");

            check(clickInteractRow("interaction-project\\apricot-folder", 63.0, false, false) &&
                      clickInteractRow("interaction-project\\apricot-folder", 63.15, false,
                                       false),
                  "double-clicking the root row starts editing");
            check(interact.InlineEditActive() &&
                      interact.InlineEditText() == "interaction-project\\apricot-folder",
                  "double-click edits the root path");
            pressInteractKey(GLFW_KEY_ESCAPE, 63.3);
            check(!interact.InlineEditActive(),
                  "Esc closes root editing after a double-click");

            {
                const Rect titleRect = interact.ExplorerRowRect(interactPanel, 0);
                const float rx = titleRect.x + 120.0f;
                const float ry = titleRect.center().y;
                UiInput rcDown;
                rcDown.time = 64.0;
                rcDown.mouseX = rx;
                rcDown.mouseY = ry;
                rcDown.mousePressedRight = true;
                (void)interactEditor.Update(rcDown);
                UiInput rcUp = rcDown;
                rcUp.time = 64.05;
                rcUp.mousePressedRight = false;
                rcUp.mouseReleasedRight = true;
                (void)interactEditor.Update(rcUp);
                check(interact.ActionMenuOpen(),
                      "right-clicking the root row opens its context menu");
                check(interact.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::EditRoot)),
                      "the edit-root action is enabled for the root row");
                const Rect editItem =
                    interact.ActionMenuItemRect(static_cast<int>(ExplorerAction::EditRoot));
                UiInput itemDown;
                itemDown.time = 64.1;
                itemDown.mouseX = editItem.center().x;
                itemDown.mouseY = editItem.center().y;
                itemDown.mouseDown = true;
                itemDown.mousePressed = true;
                (void)interactEditor.Update(itemDown);
                UiInput itemUp = itemDown;
                itemUp.time = 64.15;
                itemUp.mouseDown = false;
                itemUp.mousePressed = false;
                itemUp.mouseReleased = true;
                (void)interactEditor.Update(itemUp);
                check(!interact.ActionMenuOpen() && interact.InlineEditActive() &&
                          interact.InlineEditText() == "interaction-project\\apricot-folder",
                      "choosing edit root from the menu edits the root path");
                pressInteractKey(GLFW_KEY_ESCAPE, 64.2);
            }
        }
    }

    if (fontOk) {
        const std::filesystem::path rootDisplayProject = workRoot / L"root-display-project";
        std::filesystem::create_directories(rootDisplayProject / L"src" / L"core", ec);
        {
            std::ofstream out(rootDisplayProject / L"src" / L"main.cpp",
                              std::ios::binary | std::ios::trunc);
            out << "int main() { return 0; }\n";
        }
        EditorPage rootEditor(fonts);
        rootEditor.SetViewport(1280.0f, 800.0f, 1.0f);
        rootEditor.SetTheme(MakeTheme(true));
        rootEditor.SetProjectRoot(rootDisplayProject);
        rootEditor.CloseTransientForPreview();
        auto& rootWorkspace = rootEditor.Workspace();
        const int rootPanel = rootWorkspace.OpenPanel(PanelType::FileExplorer);
        UiInput settle;
        settle.time = 70.0;
        settle.mouseX = 640.0f;
        settle.mouseY = 400.0f;
        (void)rootEditor.Update(settle);

        const Rect rootRow = rootWorkspace.ExplorerRowRect(rootPanel, 0);
        UiInput rootDown;
        rootDown.time = 70.1;
        rootDown.mouseX = rootRow.x + 120.0f;
        rootDown.mouseY = rootRow.center().y;
        rootDown.mouseDown = true;
        rootDown.mousePressed = true;
        (void)rootEditor.Update(rootDown);
        UiInput rootUp = rootDown;
        rootUp.time = 70.15;
        rootUp.mouseDown = false;
        rootUp.mousePressed = false;
        rootUp.mouseReleased = true;
        (void)rootEditor.Update(rootUp);
        check(rootWorkspace.ExplorerRowSelected(rootPanel, 0),
              "root display test selects the project root row");

        UiInput rootF2;
        rootF2.time = 70.2;
        rootF2.mouseX = 640.0f;
        rootF2.mouseY = 400.0f;
        rootF2.keys = {GLFW_KEY_F2};
        (void)rootEditor.Update(rootF2);
        check(rootWorkspace.InlineEditActive() &&
                  rootWorkspace.InlineEditText() == "root-display-project",
              "root display test enters root editing");
        UiInput rootType;
        rootType.time = 70.3;
        rootType.mouseX = 640.0f;
        rootType.mouseY = 400.0f;
        rootType.chars = {'s', 'r', 'c'};
        (void)rootEditor.Update(rootType);
        UiInput rootEnter;
        rootEnter.time = 70.4;
        rootEnter.mouseX = 640.0f;
        rootEnter.mouseY = 400.0f;
        rootEnter.keys = {GLFW_KEY_ENTER};
        (void)rootEditor.Update(rootEnter);
        check(!rootWorkspace.InlineEditActive() &&
                  rootWorkspace.ExplorerRowName(rootPanel, 0) ==
                      "root-display-project\\src",
              "a root inside the project shows project-folder\\src");
        bool hasMainCpp = false;
        for (int i = 0; i < rootWorkspace.ExplorerRowCount(rootPanel); ++i) {
            if (rootWorkspace.ExplorerRowName(rootPanel, i) == "main.cpp") {
                hasMainCpp = true;
                break;
            }
        }
        check(hasMainCpp, "the src root row lists the src folder contents");

        UiInput rootDownAgain;
        rootDownAgain.time = 70.5;
        rootDownAgain.mouseX = rootRow.x + 120.0f;
        rootDownAgain.mouseY = rootRow.center().y;
        rootDownAgain.mouseDown = true;
        rootDownAgain.mousePressed = true;
        (void)rootEditor.Update(rootDownAgain);
        UiInput rootUpAgain = rootDownAgain;
        rootUpAgain.time = 70.55;
        rootUpAgain.mouseDown = false;
        rootUpAgain.mousePressed = false;
        rootUpAgain.mouseReleased = true;
        (void)rootEditor.Update(rootUpAgain);
        UiInput rootF2Again;
        rootF2Again.time = 70.6;
        rootF2Again.mouseX = 640.0f;
        rootF2Again.mouseY = 400.0f;
        rootF2Again.keys = {GLFW_KEY_F2};
        (void)rootEditor.Update(rootF2Again);
        check(rootWorkspace.InlineEditActive() &&
                  rootWorkspace.InlineEditText() == "root-display-project\\src",
              "editing a nested root shows project-folder\\src");
        UiInput rootEnterAgain;
        rootEnterAgain.time = 70.7;
        rootEnterAgain.mouseX = 640.0f;
        rootEnterAgain.mouseY = 400.0f;
        rootEnterAgain.keys = {GLFW_KEY_ENTER};
        (void)rootEditor.Update(rootEnterAgain);
        check(!rootWorkspace.InlineEditActive() &&
                  rootWorkspace.ExplorerRowName(rootPanel, 0) ==
                      "root-display-project\\src",
              "confirming the project-qualified root keeps the same root");
    }

    if (fontOk) {
        ShortcutManager settingsShortcuts;
        const std::filesystem::path settingsPath = workRoot / L"settings-shortcuts.json";
        SettingsPage settings(fonts, settingsShortcuts, settingsPath);
        settings.SetViewport(760.0f, 520.0f, 1.0f);
        settings.SetTheme(MakeTheme(true));
        settings.SetTab(SettingsPage::Tab::Shortcuts);
        int closeRequests = 0;
        settings.onCloseRequested = [&]() { ++closeRequests; };

        UiInput idle;
        idle.time = 1.0;
        idle.mouseX = 380.0f;
        idle.mouseY = 260.0f;
        (void)settings.Update(idle);
        DrawList draw;
        settings.Draw(draw);
        check(!draw.Vertices().empty(), "settings page draws custom geometry");
        check(settings.CategoryHeaderRect(ShortcutCategory::Editor).w > 0.0f &&
                  settings.CategoryHeaderRect(ShortcutCategory::Explorer).w > 0.0f &&
                  settings.CategoryHeaderRect(ShortcutCategory::Scene).w > 0.0f &&
                  settings.MaxScroll() > 0.0f,
              "settings page lays out categorized shortcut sections with scrolling");
        {
            UiInput wheel;
            wheel.time = 1.9;
            wheel.mouseX = settings.CategoryHeaderRect(ShortcutCategory::Editor).center().x;
            wheel.mouseY = settings.CategoryHeaderRect(ShortcutCategory::Editor).center().y +
                           60.0f;
            wheel.scrollY = -2.0f;
            (void)settings.Update(wheel);
            const float scrolled = settings.Scroll();
            wheel.time = 1.95;
            wheel.scrollY = 30.0f;
            (void)settings.Update(wheel);
            check(scrolled > 0.5f && settings.Scroll() == 0.0f,
                  "mouse wheel scrolls the categorized shortcut list and clamps at the top");
        }

        auto clickSettings = [](SettingsPage& target, float x, float y, double time) {
            UiInput down;
            down.time = time;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)target.Update(down);

            UiInput up;
            up.time = time + 0.05;
            up.mouseX = x;
            up.mouseY = y;
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };

        const Rect addButton = settings.ShortcutBindingRect(ShortcutAction::Add);
        clickSettings(settings, addButton.center().x, addButton.center().y, 2.0);
        check(settings.CapturingAction() == static_cast<int>(ShortcutAction::Add),
              "clicking a shortcut button starts key capture");
        UiInput capture;
        capture.time = 2.1;
        capture.ctrl = true;
        capture.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_K};
        (void)settings.Update(capture);
        check(settings.ShortcutText(ShortcutAction::Add) == "Ctrl+K",
              "capturing a shortcut updates the binding");
        ShortcutManager persisted;
        check(persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::Add) == "Ctrl+K",
              "captured shortcut is persisted");

        const Rect openButton = settings.ShortcutBindingRect(ShortcutAction::Open);
        clickSettings(settings, openButton.center().x, openButton.center().y, 2.2);
        check(settings.CapturingAction() == static_cast<int>(ShortcutAction::Open),
              "second shortcut button starts key capture");
        UiInput duplicate;
        duplicate.time = 2.25;
        duplicate.ctrl = true;
        duplicate.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_K};
        (void)settings.Update(duplicate);
        check(settings.ShortcutText(ShortcutAction::Open) == "Ctrl+O",
              "conflicting shortcut is rejected");
        check(settings.CapturingAction() < 0, "conflicting capture ends");

        clickSettings(settings, openButton.center().x, openButton.center().y, 2.3);
        UiInput escape;
        escape.time = 2.35;
        escape.keys = {GLFW_KEY_ESCAPE};
        (void)settings.Update(escape);
        check(settings.CapturingAction() < 0, "Esc cancels shortcut capture");
        check(settings.ShortcutText(ShortcutAction::Open) == "Ctrl+O",
              "cancelled capture keeps the old binding");
        check(closeRequests == 0, "Esc during capture does not close the window");

        const Rect restore = settings.RestoreDefaultsRect();
        clickSettings(settings, restore.center().x, restore.center().y, 2.4);
        check(settings.ShortcutText(ShortcutAction::Add) == "Ctrl+T",
              "restore defaults resets shortcuts");
        check(persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::Add) == "Ctrl+T",
              "restore defaults is persisted");

        UiInput closeEscape;
        closeEscape.time = 2.5;
        closeEscape.keys = {GLFW_KEY_ESCAPE};
        (void)settings.Update(closeEscape);
        check(closeRequests == 1, "Esc requests closing the settings window");
    }
