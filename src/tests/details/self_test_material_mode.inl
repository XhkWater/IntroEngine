// Material mode and multiple mesh renderers in the inspector.
    // -------------------------------------------------------------------
    // Material Mode (材质设置) and multiple Mesh Renderers in the inspector.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path materialUiScene = workRoot / L"material-mode.iscene";
        SceneDocument materialDoc;
        const int materialCube = materialDoc.AddCubeObject(materialDoc.RootCollection());
        check(materialDoc.SaveToFile(materialUiScene),
              "the material-mode test scene is written");
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(materialUiScene);
        UiInput idle;
        idle.time = 900.0;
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
        auto clickOutliner = [&](const std::string& name) {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) && ws.OutlinerRowName(panel, i) == name) {
                    const Rect row = ws.OutlinerRowRect(panel, i);
                    clickAt(row.center().x, row.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickOutliner("正方体") && ws.ActiveObjectId(panel) == materialCube,
              "material-mode test: the cube is selected from the outliner");

        // ---- 编号 field on the first Mesh Renderer ----------------------
        const bool revealFirstId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0); });
        if (revealFirstId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0);
            clickAt(idField.center().x, idField.center().y);
        }
        check(revealFirstId && ws.ScenePropertyEditActive() &&
                  ws.ScenePropertyEditText() == "默认",
              "clicking 编号 opens the renderer id as an editable string selected for replacement");
        sendText("基础");
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneDirty(panel),
              "typing a new 编号 updates the Mesh Renderer live and marks the scene dirty");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.ScenePropertyEditActive() && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改编号",
              "Enter commits 编号 and records 修改编号 in history");

        // ---- Add a second Mesh Renderer through the component picker -----
        const bool revealAdd =
            revealRect([&]() { return ws.SceneAddComponentRect(panel); });
        if (revealAdd) {
            const Rect add = ws.SceneAddComponentRect(panel);
            clickAt(add.center().x, add.center().y);
        }
        check(revealAdd && ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 14 &&
                  ws.PropertyPopupItemLabelAt(4) == "Camera" &&
                  ws.PropertyPopupItemLabelAt(10) == "UI 输入框" &&
                  ws.PropertyPopupItemLabelAt(11) == "UI 面板" &&
                  ws.PropertyPopupItemLabelAt(12) == "Collider" &&
                  ws.PropertyPopupItemLabelAt(13) == "Rigidbody" &&
                  ws.PropertyPopupItemEnabled(3) && ws.PropertyPopupItemHintAt(3) == "可添加多个" &&
                  ws.PropertyPopupItemEnabled(4),
              "the add-component picker keeps Mesh Renderer enabled on an object that already owns one and labels it 可添加多个");
        if (ws.ComponentPickerOpen()) {
            const Rect option = ws.PropertyPopupItemRect(3);
            clickAt(option.center().x, option.center().y);
        }
        check(ws.SceneObjectMeshRendererCount(panel, materialCube) == 2 &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "材质 2" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces.empty() &&
                  ws.SceneObjectComponentCount(panel, materialCube) == 4 &&
                  ws.SceneMeshRendererHeaderRect(panel, 0).w > 1.0f &&
                  ws.SceneMeshRendererHeaderRect(panel, 1).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1).w > 1.0f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "添加 Mesh Renderer 组件",
              "adding Mesh Renderer appends a second inspector card with its own 编号 field and a unique default id");

        // ---- Rename the second renderer, reject duplicate ids -----------
        bool revealSecondId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1); });
        if (revealSecondId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1);
            clickAt(idField.center().x, idField.center().y);
        }
        sendText("木质");
        sendKeys({GLFW_KEY_ENTER});
        check(revealSecondId && ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改编号",
              "the second Mesh Renderer card edits its own 编号 independently");
        revealSecondId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1); });
        if (revealSecondId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1);
            clickAt(idField.center().x, idField.center().y);
        }
        sendText("基础");
        check(ws.ScenePropertyEditActive() && !ws.ScenePropertyError().empty() &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质",
              "typing a 编号 that already exists on the same object shows an inline error and keeps the previous id");
        sendKeys({GLFW_KEY_ENTER});
        check(ws.ScenePropertyEditActive() && !ws.ScenePropertyError().empty(),
              "confirming a duplicate 编号 keeps the field open with its error");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.ScenePropertyEditActive() &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质",
              "Esc cancels the duplicate 编号 edit and keeps 木质");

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
