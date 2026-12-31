// Component add/remove, property dropdowns, and G/R/S transform modals.
    // -------------------------------------------------------------------
    // Component add/remove invariants, real property dropdowns and the
    // Blender-style G / R / S modal transform.
    // -------------------------------------------------------------------
    {
        SceneDocument doc;
        const int objectId = doc.AddEmptyObject(doc.RootCollection());
        const SceneObject* object = doc.FindObject(objectId);
        std::string error;
        check(object && doc.ComponentCount(objectId) == 1 &&
                  object->components.size() == 1 &&
                  object->components[0] == SceneComponentType::Transform &&
                  doc.HasComponent(objectId, SceneComponentType::Transform) &&
                  !doc.HasComponent(objectId, SceneComponentType::Light) &&
                  !object->light.has_value(),
              "a new object owns exactly one Transform component and no Light");
        const bool duplicateTransform = doc.AddComponent(objectId, SceneComponentType::Transform, error);
        object = doc.FindObject(objectId);
        check(!duplicateTransform && !error.empty() && object &&
                  object->components.size() == 1 && doc.ComponentCount(objectId) == 1,
              "adding a second Transform is rejected so every object keeps exactly one");
        error.clear();
        const bool addedLight = doc.AddComponent(objectId, SceneComponentType::Light, error);
        object = doc.FindObject(objectId);
        check(addedLight && error.empty() && object && object->light.has_value() &&
                  object->light->type == SceneLightType::Point &&
                  object->components.size() == 2 &&
                  object->components[0] == SceneComponentType::Transform &&
                  object->components[1] == SceneComponentType::Light &&
                  doc.ComponentCount(objectId) == 2,
              "AddComponent(Light) appends one default Point Light after the existing Transform");
        std::string duplicateError;
        const bool duplicateLight = doc.AddComponent(objectId, SceneComponentType::Light, duplicateError);
        check(!duplicateLight && !duplicateError.empty() && doc.ComponentCount(objectId) == 2,
              "a second Light component on the same object is rejected");
        std::string removeTransformError;
        const bool removedTransform =
            doc.RemoveComponent(objectId, SceneComponentType::Transform, removeTransformError);
        check(!removedTransform && !removeTransformError.empty() &&
                  doc.HasComponent(objectId, SceneComponentType::Transform) &&
                  doc.ComponentCount(objectId) == 2,
              "RemoveComponent(Transform) is rejected and the Transform stays");
        error.clear();
        const bool removedLight = doc.RemoveComponent(objectId, SceneComponentType::Light, error);
        object = doc.FindObject(objectId);
        check(removedLight && error.empty() && object && !object->light.has_value() &&
                  object->components.size() == 1 &&
                  object->components[0] == SceneComponentType::Transform &&
                  !doc.HasComponent(objectId, SceneComponentType::Light) &&
                  doc.ComponentCount(objectId) == 1,
              "RemoveComponent(Light) removes only Light and leaves exactly one Transform");
        std::string removeAgainError;
        check(!doc.RemoveComponent(objectId, SceneComponentType::Light, removeAgainError) &&
                  !removeAgainError.empty() && doc.ComponentCount(objectId) == 1,
              "removing a Light that is not owned is rejected without touching Transform");
        error.clear();
        (void)doc.AddComponent(objectId, SceneComponentType::Light, error);
        if (SceneObject* saved = doc.FindObject(objectId)) {
            if (saved->light.has_value()) {
                saved->light->type = SceneLightType::Spot;
                saved->light->intensity = 2.0f;
            }
        }
        SceneDocument twin;
        const bool twinLoaded = twin.LoadFromJson(doc.ToJson());
        const SceneObject* twinObject = twin.Objects().empty() ? nullptr : &twin.Objects().front();
        check(twinLoaded && twinObject && twinObject->light.has_value() &&
                  twinObject->light->type == SceneLightType::Spot &&
                  std::fabs(twinObject->light->intensity - 2.0f) < 0.0001f &&
                  twinObject->components.size() == 2 &&
                  twinObject->components[0] == SceneComponentType::Transform &&
                  twinObject->components[1] == SceneComponentType::Light,
              "components and Light data survive a JSON save / load round trip in canonical order");

        SceneDocument legacy;
        const bool legacyLoaded = legacy.LoadFromJson(R"json({
  "version": 1,
  "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "旧灯", "type": "Light", "collection": 1, "parent": null,
    "components": ["Light", "Transform", "Transform"],
    "transform": {"position": [1, 2, 3], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "light": {"type": "Spot", "intensity": 1.5}
  }]
})json");
        const SceneObject* legacyObject = legacy.Objects().empty() ? nullptr : &legacy.Objects().front();
        check(legacyLoaded && legacyObject && legacyObject->components.size() == 2 &&
                  legacyObject->components[0] == SceneComponentType::Transform &&
                  legacyObject->components[1] == SceneComponentType::Light &&
                  legacyObject->light.has_value() &&
                  legacyObject->light->type == SceneLightType::Spot,
              "loading a hand-edited scene with duplicate or reordered Transform entries repairs it to exactly one Transform followed by Light");
    }
    {
        const std::filesystem::path transformScene = workRoot / L"transform-components.iscene";
        {
            std::ofstream out(transformScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(transformScene);
        UiInput idle;
        idle.time = 300.0;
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
        auto rightClickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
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
        auto nearly = [](float a, float b, float epsilon = 0.001f) {
            return std::fabs(a - b) < epsilon;
        };
        auto clickAddComponent = [&]() {
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect button = ws.SceneAddComponentRect(panel);
                if (button.w <= 1.0f || button.h <= 1.0f) {
                    return false;
                }
                if (button.y >= prop.y + 34.0f && button.bottom() <= prop.bottom() - 1.0f) {
                    clickAt(button.center().x, button.center().y);
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = button.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        auto clickLightRemove = [&]() {
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect button = ws.SceneLightRemoveRect(panel);
                if (button.w <= 1.0f || button.h <= 1.0f) {
                    return false;
                }
                if (button.y >= prop.y + 34.0f && button.bottom() <= prop.bottom() - 1.0f) {
                    clickAt(button.center().x, button.center().y);
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = button.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };

        const Rect panelRect = ws.PanelRect(panel);
        const float viewX = panelRect.x + panelRect.w * 0.27f;
        const float viewY = panelRect.y + 300.0f;
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_A}, false, true, false);
        check(!ws.ActionMenuOpen(),
              "Shift+A leaves the scene editor idle before the component tests");
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                  ws.ActionMenuLabelAt(1) == "光源" && ws.ActionMenuLabelAt(2) == "形状" &&
                  ws.ActionMenuLabelAt(3) == "相机" && ws.ActionMenuLabelAt(4) == "平面" &&
                  ws.ActionMenuLabelAt(5) == "UI" && ws.ActionMenuLabelAt(6).empty(),
              "the Ctrl+Alt+N chooser is ready for component and transform tests");
        {
            const Rect emptyItem = ws.ActionMenuItemRect(0);
            clickAt(emptyItem.center().x, emptyItem.center().y);
        }
        const int heroId = ws.ActiveObjectId(panel);
        check(heroId >= 0 && ws.SceneObjectName(panel, heroId) == "空物体" &&
                  ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform) &&
                  !ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Light) &&
                  ws.SceneLightRemoveRect(panel).w <= 1.0f,
              "a newly created Empty exposes one Transform, no remove button and no Light component");

        // ---- Add-component picker: Transform is disabled, Light is added --
        check(clickAddComponent() && ws.ComponentPickerOpen() &&
                  ws.PropertyPopupItemCount() == 14 &&
                  ws.PropertyPopupItemLabelAt(0) == "Transform" &&
                  ws.PropertyPopupItemLabelAt(1) == "Light" &&
                  ws.PropertyPopupItemLabelAt(2) == "Mesh" &&
                  ws.PropertyPopupItemLabelAt(3) == "Mesh Renderer" &&
                  ws.PropertyPopupItemLabelAt(4) == "Camera" &&
                  ws.PropertyPopupItemLabelAt(5) == "UI 图片" &&
                  ws.PropertyPopupItemLabelAt(7) == "UI 按钮" &&
                  ws.PropertyPopupItemLabelAt(10) == "UI 输入框" &&
                  ws.PropertyPopupItemLabelAt(11) == "UI 面板" &&
                  ws.PropertyPopupItemLabelAt(12) == "Collider" &&
                  ws.PropertyPopupItemLabelAt(13) == "Rigidbody" &&
                  !ws.PropertyPopupItemEnabled(0) && ws.PropertyPopupItemEnabled(1) &&
                  ws.PropertyPopupItemEnabled(2) && ws.PropertyPopupItemEnabled(3) &&
                  ws.PropertyPopupItemEnabled(4) && ws.PropertyPopupItemEnabled(7) &&
                  ws.PropertyPopupItemEnabled(11) &&
                  ws.PropertyPopupItemEnabled(12) && ws.PropertyPopupItemEnabled(13) &&
                  !ws.PropertyPopupItemHintAt(0).empty(),
              "添加组件 opens a picker where Transform is already owned and disabled while Light, Mesh, Mesh Renderer, Camera and UI types are available");
        {
            const Rect transformItem = ws.PropertyPopupItemRect(0);
            clickAt(transformItem.center().x, transformItem.center().y);
            check(ws.ComponentPickerOpen() && ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                      ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform),
                  "clicking the disabled Transform entry does not create a second Transform");
            const Rect lightItem = ws.PropertyPopupItemRect(1);
            clickAt(lightItem.center().x, lightItem.center().y);
        }
        check(!ws.PropertyPopupOpen() && ws.SceneObjectComponentCount(panel, heroId) == 2 &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform) &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Light) &&
                  ws.SceneObjectHasLight(panel, heroId) &&
                  ws.SceneObjectLight(panel, heroId).type == SceneLightType::Point &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*transform-components.iscene" &&
                  ws.SceneLightRemoveRect(panel).w > 1.0f,
              "choosing Light adds exactly one default Point Light to the Empty, shows its card and remove button, and marks the scene dirty");
        check(clickAddComponent() && ws.ComponentPickerOpen() &&
                  !ws.PropertyPopupItemEnabled(1) && !ws.PropertyPopupItemHintAt(1).empty(),
              "once Light is owned it is disabled in the picker, so it cannot be added twice");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.PropertyPopupOpen(), "Esc dismisses the add-component picker");
        check(clickLightRemove() && ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform) &&
                  !ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Light) &&
                  !ws.SceneObjectHasLight(panel, heroId) &&
                  ws.SceneLightRemoveRect(panel).w <= 1.0f,
              "the Light header's remove button deletes the Light component and leaves exactly one Transform");
        check(clickAddComponent() && ws.ComponentPickerOpen() &&
                  ws.PropertyPopupItemEnabled(1) && ws.PropertyPopupItemHintAt(1).empty() &&
                  !ws.PropertyPopupItemEnabled(0),
              "after removal Light becomes available in the picker again while Transform stays protected");
        {
            const auto typeSearch = [&](const std::string& text) {
                UiInput typing;
                typing.time = advance();
                typing.mouseX = idle.mouseX;
                typing.mouseY = idle.mouseY;
                typing.chars.assign(text.begin(), text.end());
                (void)ws.Update(typing);
            };
            const auto backspaceSearch = [&](int count) {
                for (int i = 0; i < count; ++i) {
                    sendKeys({GLFW_KEY_BACKSPACE});
                }
            };
            check(ws.PropertyPopupSearchRect().w > 1.0f &&
                      ws.ComponentPickerSearchText().empty(),
                  "the add-component picker exposes a focused text search field");
            typeSearch("col");
            check(ws.ComponentPickerSearchText() == "col" &&
                      ws.PropertyPopupItemCount() == 1 &&
                      ws.PropertyPopupItemLabelAt(0) == "Collider" &&
                      ws.PropertyPopupItemEnabled(0),
                  "typing col filters the component picker to the repeatable Collider entry");
            backspaceSearch(3);
            typeSearch("ui");
            check(ws.PropertyPopupItemCount() == 7 &&
                      ws.PropertyPopupItemLabelAt(0).rfind("UI", 0) == 0,
                  "searching ui lists all seven UI component types");
            backspaceSearch(2);
            typeSearch("zzz");
            sendKeys({GLFW_KEY_ENTER});
            check(ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 0 &&
                      ws.SceneObjectComponentCount(panel, heroId) == 1,
                  "a search with no matches shows an empty result without adding a component");
            backspaceSearch(3);
            typeSearch("light");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.ComponentPickerOpen() &&
                      ws.SceneObjectComponentCount(panel, heroId) == 2 &&
                      ws.SceneObjectHasComponent(panel, heroId,
                                                 SceneComponentType::Light),
                  "Enter accepts the filtered component and adds it to the active object");
            (void)ws.UndoSceneHistory(panel);
            check(ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                      !ws.SceneObjectHasComponent(panel, heroId,
                                                  SceneComponentType::Light),
                  "undo removes the component added through the picker search");
            (void)clickAddComponent();
        }
        sendKeys({GLFW_KEY_ESCAPE});
        {
            const auto filterAndAdd = [&](const std::string& text) {
                if (!clickAddComponent()) {
                    return false;
                }
                UiInput typing;
                typing.time = advance();
                typing.mouseX = idle.mouseX;
                typing.mouseY = idle.mouseY;
                typing.chars.assign(text.begin(), text.end());
                (void)ws.Update(typing);
                sendKeys({GLFW_KEY_ENTER});
                return true;
            };
            const bool firstCollider = filterAndAdd("col");
            const bool firstCount =
                ws.SceneObjectComponentCount(panel, heroId) == 2 &&
                ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Collider);
            const bool secondPicker = clickAddComponent();
            UiInput typing;
            typing.time = advance();
            typing.mouseX = idle.mouseX;
            typing.mouseY = idle.mouseY;
            typing.chars = {'c', 'o', 'l'};
            (void)ws.Update(typing);
            const bool colliderRepeatable =
                ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 1 &&
                ws.PropertyPopupItemLabelAt(0) == "Collider" &&
                ws.PropertyPopupItemEnabled(0) &&
                ws.PropertyPopupItemHintAt(0) == "可添加多个";
            sendKeys({GLFW_KEY_ENTER});
            check(firstCollider && firstCount && secondPicker && colliderRepeatable &&
                      ws.SceneObjectComponentCount(panel, heroId) == 3 &&
                      ws.SceneObjectHasComponent(panel, heroId,
                                                 SceneComponentType::Collider),
                  "the searchable picker keeps Collider enabled after it is owned and adds multiple Colliders to one object");
            (void)ws.UndoSceneHistory(panel);
            (void)ws.UndoSceneHistory(panel);
            check(ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                      !ws.SceneObjectHasComponent(panel, heroId,
                                                  SceneComponentType::Collider),
              "undo removes the two Colliders added through repeated picker searches");
        }
        {
            // The search editor sits under the result rows and behaves like a
            // regular single-line editor (selection, clipboard, undo/redo,
            // caret movement and double-click word selection).
            const bool pickerOpen = clickAddComponent();
            const Rect searchRect = ws.PropertyPopupSearchRect();
            const int rowCount = ws.PropertyPopupItemCount();
            const Rect lastRow = ws.PropertyPopupItemRect(rowCount - 1);
            check(pickerOpen && searchRect.h > 1.0f && rowCount == 14 &&
                      searchRect.y > lastRow.bottom() && ws.ComponentPickerSearchFocused() &&
                      ws.ComponentPickerSearchCaret() == 0u &&
                      ws.ComponentPickerSearchAnchor() == 0u,
                  "add-component search box sits at the bottom of the picker and opens focused");

            const std::string previousClipboard = platform::GetClipboardUtf8();
            (void)platform::SetClipboardUtf8("unused");
            const auto typeText = [&](const std::string& text) {
                UiInput typing;
                typing.time = advance();
                typing.mouseX = idle.mouseX;
                typing.mouseY = idle.mouseY;
                typing.chars.assign(text.begin(), text.end());
                (void)ws.Update(typing);
            };
            typeText("light");
            check(ws.ComponentPickerSearchText() == "light" &&
                      ws.ComponentPickerSearchCaret() == 5u &&
                      ws.PropertyPopupItemCount() == 1,
                  "typing in the bottom search editor filters the picker");

            sendKeys({GLFW_KEY_A}, true);
            check(ws.ComponentPickerSearchAnchor() == 0u &&
                      ws.ComponentPickerSearchCaret() == 5u,
                  "Ctrl+A selects the whole search query");
            sendKeys({GLFW_KEY_C}, true);
            check(platform::GetClipboardUtf8() == "light",
                  "Ctrl+C copies the selected component search text");
            sendKeys({GLFW_KEY_X}, true);
            check(ws.ComponentPickerSearchText().empty() &&
                      ws.PropertyPopupItemCount() == 14 &&
                      ws.ComponentPickerSearchCaret() == 0u,
                  "Ctrl+X cuts the selected search text and restores all components");
            sendKeys({GLFW_KEY_V}, true);
            check(ws.ComponentPickerSearchText() == "light" &&
                      ws.PropertyPopupItemCount() == 1,
                  "Ctrl+V pastes into the component search and re-filters results");
            sendKeys({GLFW_KEY_Z}, true);
            check(ws.ComponentPickerSearchText().empty(),
                  "Ctrl+Z undoes the search edit");
            sendKeys({GLFW_KEY_Y}, true);
            check(ws.ComponentPickerSearchText() == "light",
                  "Ctrl+Y redoes the search edit");

            sendKeys({GLFW_KEY_HOME});
            typeText("x");
            check(ws.ComponentPickerSearchText() == "xlight" &&
                      ws.ComponentPickerSearchCaret() == 1u,
                  "Home moves the search caret to the start");
            sendKeys({GLFW_KEY_END});
            typeText("z");
            check(ws.ComponentPickerSearchText() == "xlightz",
                  "End moves the search caret to the end");
            sendKeys({GLFW_KEY_LEFT, GLFW_KEY_BACKSPACE});
            check(ws.ComponentPickerSearchText() == "xlighz",
                  "Left plus Backspace deletes one character at the caret");
            sendKeys({GLFW_KEY_DELETE});
            check(ws.ComponentPickerSearchText() == "xligh",
                  "Delete removes the character after the caret");
            sendKeys({GLFW_KEY_Z}, true);
            check(ws.ComponentPickerSearchText() == "xlighz",
                  "undo covers keyboard deletion at the caret");

            // Double-click inside the field selects the current word; typing
            // replaces it and shows the seven UI component types.
            const Rect liveSearchRect = ws.PropertyPopupSearchRect();
            clickAt(liveSearchRect.center().x, liveSearchRect.center().y);
            clickAt(liveSearchRect.center().x, liveSearchRect.center().y);
            typeText("ui");
            check(ws.ComponentPickerSearchText() == "ui" &&
                      ws.PropertyPopupItemCount() == 7,
                  "double-click selects a search word and typing replaces it");
            (void)platform::SetClipboardUtf8(previousClipboard);
            sendKeys({GLFW_KEY_ESCAPE});
        }
        {
            // Plugin-registered components are part of the same add-component
            // picker. The in-process test definition follows the exact code
            // path used for DLL components without touching user plugin data.
            const std::string testComponent = "self_test.spinner";
            const bool registered = Plugins().RegisterTestComponent(
                testComponent, "SelfTest Spinner",
                R"([{"name":"speed","type":"float","default":2.0},{"name":"running","type":"bool","default":true}])");
            check(registered, "the self-test registers a plugin-style component definition");
            if (registered) {
                const bool opened = clickAddComponent();
                check(opened && ws.ComponentPickerOpen() &&
                          ws.PropertyPopupItemCount() == 15 &&
                          ws.PropertyPopupItemLabelAt(14) == "SelfTest Spinner" &&
                          ws.PropertyPopupItemEnabled(14) &&
                          ws.PropertyPopupItemHintAt(14).empty(),
                      "the add-component picker appends a registered plugin component after the built-ins");
                UiInput typing;
                typing.time = advance();
                typing.mouseX = idle.mouseX;
                typing.mouseY = idle.mouseY;
                typing.chars.assign({'s', 'e', 'l', 'f', 't', 'e', 's', 't'});
                (void)ws.Update(typing);
                check(ws.ComponentPickerOpen() &&
                          ws.PropertyPopupItemCount() == 1 &&
                          ws.PropertyPopupItemLabelAt(0) == "SelfTest Spinner" &&
                          ws.PropertyPopupItemEnabled(0),
                      "searching the picker finds a plugin component by its display label");
                sendKeys({GLFW_KEY_ENTER});
                std::string sceneWithPlugin;
                (void)ws.GetActiveSceneJson(&sceneWithPlugin);
                check(!ws.ComponentPickerOpen() &&
                          sceneWithPlugin.find("\"@plugin/" + testComponent + "\"") !=
                              std::string::npos,
                      "Enter on a plugin component adds its serialized @plugin instance");
                (void)clickAddComponent();
                check(ws.ComponentPickerOpen() &&
                          ws.PropertyPopupItemCount() == 15 &&
                          !ws.PropertyPopupItemEnabled(14) &&
                          ws.PropertyPopupItemHintAt(14) == "已有",
                      "an owned plugin component is disabled in the picker with the 已有 hint");
                sendKeys({GLFW_KEY_ESCAPE});
                (void)ws.UndoSceneHistory(panel);
                std::string sceneAfterUndo;
                (void)ws.GetActiveSceneJson(&sceneAfterUndo);
                check(sceneAfterUndo.find("\"@plugin/" + testComponent + "\"") ==
                          std::string::npos,
                      "undo removes the plugin component added through the picker");
                (void)clickAddComponent();
                UiInput idSearch;
                idSearch.time = advance();
                idSearch.mouseX = idle.mouseX;
                idSearch.mouseY = idle.mouseY;
                idSearch.chars.assign(testComponent.begin(), testComponent.end());
                (void)ws.Update(idSearch);
                check(ws.ComponentPickerOpen() &&
                          ws.PropertyPopupItemCount() == 1 &&
                          ws.PropertyPopupItemLabelAt(0) == "SelfTest Spinner",
                      "the plugin component id is searchable in the picker");
                sendKeys({GLFW_KEY_ESCAPE});
                check(Plugins().UnregisterTestComponent(testComponent),
                      "the self-test component definition unregisters cleanly");
                (void)clickAddComponent();
                check(ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 14 &&
                          ws.PropertyPopupItemLabelAt(13) == "Rigidbody",
                      "unregistering the plugin component restores the built-in-only picker");
                sendKeys({GLFW_KEY_ESCAPE});
            }
        }
        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "transform-components.iscene",
              "Ctrl+S saves the component edits and clears the dirty marker");

        // ---- G: grab, live move, axis constraint, Esc cancels exactly ------
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::None &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x, 0.0f) &&
                  !ws.SceneDirty(panel),
              "G starts a grab modal for the selected object without changing it before the mouse moves");
        moveTo(viewX + 120.0f, viewY - 40.0f);
        const Vec3 grabDelta = ws.SceneTransformModalDelta();
        const Vec3 grabPos = ws.SceneObjectPosition(panel, heroId);
        const float grabLength = std::sqrt(grabDelta.x * grabDelta.x + grabDelta.y * grabDelta.y +
                                           grabDelta.z * grabDelta.z);
        check(ws.SceneTransformModalActive() && grabLength > 0.1f &&
                  nearly(grabPos.x, grabDelta.x) && nearly(grabPos.y, grabDelta.y) &&
                  nearly(grabPos.z, grabDelta.z) &&
                  nearly(ws.SceneObjectScale(panel, heroId).x, 1.0f) &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*transform-components.iscene",
              "moving the mouse during G translates the object live in the view plane and marks the scene dirty");
        sendKeys({GLFW_KEY_ESCAPE});
        const Vec3 afterGrabCancel = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() && nearly(afterGrabCancel.x, 0.0f) &&
                  nearly(afterGrabCancel.y, 0.0f) && nearly(afterGrabCancel.z, 0.0f) &&
                  !ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "transform-components.iscene",
              "Esc cancels G, restores the exact Transform and clears the dirty marker it introduced");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        moveTo(viewX + 120.0f, viewY - 40.0f);
        sendKeys({GLFW_KEY_X});
        const Vec3 xDelta = ws.SceneTransformModalDelta();
        const Vec3 xPos = ws.SceneObjectPosition(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::X &&
                  std::fabs(xDelta.x) > 0.1f && nearly(xDelta.y, 0.0f) && nearly(xDelta.z, 0.0f) &&
                  nearly(xPos.x, xDelta.x) && nearly(xPos.y, 0.0f) && nearly(xPos.z, 0.0f),
              "pressing X while grabbing constrains the move to the world X axis");
        clickAt(viewX + 120.0f, viewY - 40.0f);
        const Vec3 confirmedGrab = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() && nearly(confirmedGrab.x, xPos.x) &&
                  nearly(confirmedGrab.y, 0.0f) && nearly(confirmedGrab.z, 0.0f) &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*transform-components.iscene",
              "left click confirms G and keeps the constrained translation");

        // ---- S: uniform scale, axis-constrained scale, Enter confirms ------
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S});
        check(ws.SceneTransformModalMode() == SceneTransformMode::Scale,
              "S starts a scale modal");
        moveTo(viewX + 100.0f, viewY);
        const Vec3 uniformScale = ws.SceneObjectScale(panel, heroId);
        check(nearly(ws.SceneTransformModalFactor(), 2.0f) && nearly(uniformScale.x, 2.0f) &&
                  nearly(uniformScale.y, 2.0f) && nearly(uniformScale.z, 2.0f) &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 0.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x, confirmedGrab.x),
              "dragging right while scaling grows all three local scale axes around the pivot");
        sendKeys({GLFW_KEY_Z});
        const Vec3 zScale = ws.SceneObjectScale(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Z &&
                  nearly(ws.SceneTransformModalFactor(), 2.0f) && nearly(zScale.x, 1.0f) &&
                  nearly(zScale.y, 1.0f) && nearly(zScale.z, 2.0f),
              "pressing Z while scaling constrains the factor to the world Z axis only");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).x, 1.0f),
              "Enter confirms the axis-constrained scale");

        // ---- R: view-axis rotation, Y constraint, right click cancels -----
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        check(ws.SceneTransformModalMode() == SceneTransformMode::Rotate,
              "R starts a rotate modal");
        moveTo(viewX + 90.0f, viewY);
        const Vec3 viewRot = ws.SceneObjectRotation(panel, heroId);
        check(nearly(ws.SceneTransformModalAngle(), kPi * 0.25f) &&
                  (std::fabs(viewRot.x) > 1.0f || std::fabs(viewRot.y) > 1.0f ||
                   std::fabs(viewRot.z) > 1.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x, confirmedGrab.x),
              "dragging during R rotates around the view axis through the object's pivot without moving or rescaling it");
        sendKeys({GLFW_KEY_Y});
        const Vec3 yRot = ws.SceneObjectRotation(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y && nearly(yRot.x, 0.0f) &&
                  nearly(yRot.y, 45.0f) && nearly(yRot.z, 0.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f),
              "pressing Y while rotating constrains rotation to the world Y axis (+45 degrees for 90 px)");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 45.0f),
              "Enter confirms rotation around Y");
        const Vec3 beforeRightCancel = ws.SceneObjectRotation(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        moveTo(viewX + 60.0f, viewY);
        const Vec3 midRotate = ws.SceneObjectRotation(panel, heroId);
        check(std::fabs(midRotate.x - beforeRightCancel.x) > 0.5f ||
                  std::fabs(midRotate.y - beforeRightCancel.y) > 0.5f,
              "a second rotation previews live before being cancelled");
        rightClickAt(viewX + 60.0f, viewY);
        const Vec3 afterRightCancel = ws.SceneObjectRotation(panel, heroId);
        check(!ws.SceneTransformModalActive() && !ws.ActionMenuOpen() &&
                  nearly(afterRightCancel.x, beforeRightCancel.x) &&
                  nearly(afterRightCancel.y, beforeRightCancel.y) &&
                  nearly(afterRightCancel.z, beforeRightCancel.z),
              "right click cancels R, restores the previous rotation and does not open the scene context menu");

        // ---- Keyboard increments during G / R / S (Blender-style) ----------
        auto sendChars = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
            }
            (void)ws.Update(in);
        };
        // Mimics a real keyboard: one event carries both the key code and the
        // character produced by GLFW's char callback.
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                int key = 0;
                if (c >= '0' && c <= '9') {
                    key = GLFW_KEY_0 + (c - '0');
                } else if (c == '.') {
                    key = GLFW_KEY_PERIOD;
                } else if (c == '-') {
                    key = GLFW_KEY_MINUS;
                }
                if (key != 0) {
                    in.keys.push_back(key);
                }
            }
            (void)ws.Update(in);
        };

        const Vec3 posBeforeNumericGrab = ws.SceneObjectPosition(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        // Mouse-driven preview first, then typing must replace it completely.
        moveTo(viewX + 80.0f, viewY + 30.0f);
        sendChars("1.5");
        const Vec3 typedGrab = ws.SceneObjectPosition(panel, heroId);
        const Vec3 typedGrabDelta = ws.SceneTransformModalDelta();
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                  ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "1.5" &&
                  ws.SceneTransformModalNumericField() == "[1.5|]" &&
                  ws.SceneTransformModalNumericCursor() == 3 &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::None &&
                  nearly(typedGrabDelta.x, 1.5f) && nearly(typedGrabDelta.y, 1.5f) &&
                  nearly(typedGrabDelta.z, 1.5f) &&
                  nearly(typedGrab.x, posBeforeNumericGrab.x + 1.5f) &&
                  nearly(typedGrab.y, posBeforeNumericGrab.y + 1.5f) &&
                  nearly(typedGrab.z, posBeforeNumericGrab.z + 1.5f),
              "typing 1.5 during G replaces the mouse preview with an exact +1.5 increment on X, Y and Z and shows the inline field [1.5|]");
        // Moving the mouse while typing must not disturb the typed value.
        moveTo(viewX - 90.0f, viewY + 75.0f);
        check(ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "1.5" &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x + 1.5f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).y,
                         posBeforeNumericGrab.y + 1.5f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).z,
                         posBeforeNumericGrab.z + 1.5f),
              "mouse movement is ignored while a keyboard increment is active");
        sendKeys({GLFW_KEY_MINUS});
        check(ws.SceneTransformModalNumericText() == "-1.5" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.5f) &&
                  nearly(ws.SceneTransformModalDelta().y, -1.5f) &&
                  nearly(ws.SceneTransformModalDelta().z, -1.5f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x - 1.5f) &&
                  ws.SceneTransformModalNumericField() == "[-1.5|]",
              "pressing - while typing toggles the sign of the Grab increment without adding an X constraint");
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneTransformModalNumericText() == "-1." &&
                  nearly(ws.SceneTransformModalDelta().x, -1.0f) &&
                  nearly(ws.SceneTransformModalDelta().y, -1.0f) &&
                  nearly(ws.SceneTransformModalDelta().z, -1.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x - 1.0f),
              "Backspace deletes the last typed character and re-applies the shorter increment");
        sendChars("25");
        check(ws.SceneTransformModalNumericText() == "-1.25" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.25f) &&
                  nearly(ws.SceneTransformModalDelta().y, -1.25f) &&
                  nearly(ws.SceneTransformModalDelta().z, -1.25f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x - 1.25f) &&
                  ws.SceneTransformModalNumericField() == "[-1.25|]",
              "continued typing builds the negative decimal increment -1.25");
        sendKeys({GLFW_KEY_LEFT, GLFW_KEY_LEFT});
        check(ws.SceneTransformModalNumericCursor() == 3 &&
                  ws.SceneTransformModalNumericField() == "[-1.|25]" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.25f),
              "Left moves the modal numeric cursor across typed digits and the decimal point without changing or cancelling the current increment");
        sendChars("3");
        check(ws.SceneTransformModalNumericText() == "-1.325" &&
                  ws.SceneTransformModalNumericField() == "[-1.3|25]" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.325f) &&
                  nearly(ws.SceneTransformModalDelta().y, -1.325f) &&
                  nearly(ws.SceneTransformModalDelta().z, -1.325f),
              "typing in the middle of the modal field inserts at the bar instead of appending at the end");
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneTransformModalNumericText() == "-1.25" &&
                  ws.SceneTransformModalNumericField() == "[-1.|25]" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.25f),
              "Backspace deletes the character before the moved bar and re-applies the resulting number -1.25");
        sendKeys({GLFW_KEY_RIGHT, GLFW_KEY_RIGHT});
        check(ws.SceneTransformModalNumericCursor() == 5 &&
                  ws.SceneTransformModalNumericField() == "[-1.25|]" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.25f),
              "Right moves the numeric cursor back to the end and restores the full typed increment");
        sendKeys({GLFW_KEY_ENTER});
        const Vec3 afterNumericGrab = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() &&
                  nearly(afterNumericGrab.x, posBeforeNumericGrab.x - 1.25f) &&
                  nearly(afterNumericGrab.y, posBeforeNumericGrab.y - 1.25f) &&
                  nearly(afterNumericGrab.z, posBeforeNumericGrab.z - 1.25f) &&
                  ws.SceneDirty(panel),
              "Enter confirms the G keyboard increment exactly on all three axes");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        sendKeys({GLFW_KEY_Y});
        sendChars("-2.25");
        const Vec3 constrainedTypedGrab = ws.SceneObjectPosition(panel, heroId);
        const Vec3 constrainedTypedDelta = ws.SceneTransformModalDelta();
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  ws.SceneTransformModalNumericText() == "-2.25" &&
                  nearly(constrainedTypedDelta.x, 0.0f) &&
                  nearly(constrainedTypedDelta.y, -2.25f) &&
                  nearly(constrainedTypedDelta.z, 0.0f) &&
                  nearly(constrainedTypedGrab.x, afterNumericGrab.x) &&
                  nearly(constrainedTypedGrab.y, afterNumericGrab.y - 2.25f) &&
                  nearly(constrainedTypedGrab.z, afterNumericGrab.z),
              "G + Y + -2.25 applies the typed negative increment only along world Y");
        sendKeys({GLFW_KEY_ENTER});
        const Vec3 afterConstrainedTypedGrab = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() &&
                  nearly(afterConstrainedTypedGrab.y, afterNumericGrab.y - 2.25f),
              "Enter confirms the axis-constrained typed Grab increment");

        const Vec3 rotBeforeTyped = ws.SceneObjectRotation(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        // Key codes only (no character events): the numeric keys still work.
        sendKeys({GLFW_KEY_3, GLFW_KEY_0});
        const Vec3 viewTypedRotation = ws.SceneObjectRotation(panel, heroId);
        check(ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "30" &&
                  nearly(ws.SceneTransformModalAngle(), kPi / 6.0f) &&
                  (std::fabs(viewTypedRotation.x - rotBeforeTyped.x) > 0.5f ||
                   std::fabs(viewTypedRotation.y - rotBeforeTyped.y) > 0.5f ||
                   std::fabs(viewTypedRotation.z - rotBeforeTyped.z) > 0.5f),
              "typing 30 during R rotates by 30 degrees (view axis by default), even from key-code-only input");
        sendKeys({GLFW_KEY_ESCAPE});
        const Vec3 rotAfterTypedCancel = ws.SceneObjectRotation(panel, heroId);
        check(!ws.SceneTransformModalActive() && !ws.SceneTransformModalNumericInput() &&
                  nearly(rotAfterTypedCancel.x, rotBeforeTyped.x) &&
                  nearly(rotAfterTypedCancel.y, rotBeforeTyped.y) &&
                  nearly(rotAfterTypedCancel.z, rotBeforeTyped.z),
              "Esc cancels a typed rotation and restores the previous rotation");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        sendKeys({GLFW_KEY_Y});
        sendChars("30");
        const Vec3 yTypedRotation = ws.SceneObjectRotation(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  ws.SceneTransformModalNumericText() == "30" &&
                  nearly(yTypedRotation.x, 0.0f) && nearly(yTypedRotation.y, 75.0f) &&
                  nearly(yTypedRotation.z, 0.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f),
              "R + Y + 30 rotates the existing 45-degree Y rotation to 75 degrees around world Y");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 75.0f),
              "Enter confirms the typed rotation increment");

        const Vec3 posBeforeTypedScale = ws.SceneObjectPosition(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S});
        sendTyped("1.25");
        const Vec3 uniformTypedScale = ws.SceneObjectScale(panel, heroId);
        check(ws.SceneTransformModalMode() == SceneTransformMode::Scale &&
                  ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "1.25" &&
                  nearly(ws.SceneTransformModalFactor(), 1.25f) &&
                  nearly(uniformTypedScale.x, 1.25f) && nearly(uniformTypedScale.y, 1.25f) &&
                  nearly(uniformTypedScale.z, 2.5f) &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 75.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).y,
                         posBeforeTypedScale.y),
              "typing 1.25 during S applies an exact uniform scale factor; simultaneous key and character events are not duplicated");
        sendKeys({GLFW_KEY_ENTER});
        const Vec3 afterUniformTypedScale = ws.SceneObjectScale(panel, heroId);
        check(!ws.SceneTransformModalActive() &&
                  nearly(afterUniformTypedScale.x, 1.25f) &&
                  nearly(afterUniformTypedScale.y, 1.25f) &&
                  nearly(afterUniformTypedScale.z, 2.5f),
              "Enter confirms the typed scale increment");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S});
        sendKeys({GLFW_KEY_Y});
        sendTyped("2");
        const Vec3 yTypedScale = ws.SceneObjectScale(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  ws.SceneTransformModalNumericText() == "2" &&
                  nearly(ws.SceneTransformModalFactor(), 2.0f) &&
                  nearly(yTypedScale.x, 1.25f) && nearly(yTypedScale.y, 2.5f) &&
                  nearly(yTypedScale.z, 2.5f) &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 75.0f),
              "S + Y + 2 doubles only the world-Y scale while preserving the other axes and rotation");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectScale(panel, heroId).y, 2.5f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).x, 1.25f),
              "Enter confirms the axis-constrained typed scale increment");
    }
    {
        // -------------------------------------------------------------------
        // Area lights: S scales the emitting surface (Rectangle Width /
        // Height or Disc Radius) through the Light component. Transform,
        // other lights and cancellation / history behave like G / R / S.
        // -------------------------------------------------------------------
        const std::filesystem::path areaScene = workRoot / L"area-light-scale.iscene";
        SceneDocument areaDoc;
        const int rectId = areaDoc.AddLightObject(areaDoc.RootCollection(), SceneLightType::Area);
        const int discId = areaDoc.AddLightObject(areaDoc.RootCollection(), SceneLightType::Area);
        if (SceneObject* rect = areaDoc.FindObject(rectId); rect && rect->light.has_value()) {
            rect->transform.position = {1.0f, 2.0f, 3.0f};
            rect->light->areaShape = SceneAreaLightShape::Rectangle;
            rect->light->areaWidth = 2.0f;
            rect->light->areaHeight = 1.0f;
            rect->light->areaRadius = 0.75f;
            rect->light->intensity = 2.0f;
        }
        if (SceneObject* disc = areaDoc.FindObject(discId); disc && disc->light.has_value()) {
            disc->transform.position = {-1.0f, 0.5f, 2.0f};
            disc->light->areaShape = SceneAreaLightShape::Disc;
            disc->light->areaRadius = 1.25f;
            disc->light->areaWidth = 7.0f;
            disc->light->areaHeight = 8.0f;
        }
        check(areaDoc.SaveToFile(areaScene),
              "the area-light scaling fixture with one Rectangle and one Disc is saved");

        EditorWorkspace aws(fonts, workRoot);
        aws.SetViewport(1280.0f, 800.0f, 1.0f);
        aws.SetTheme(MakeTheme(true));
        const int ap = aws.OpenSceneEditor(areaScene);
        double at = 600.0;
        UiInput aidle;
        aidle.time = at;
        aidle.mouseX = 640.0f;
        aidle.mouseY = 400.0f;
        (void)aws.Update(aidle);
        auto aAdvance = [&]() {
            at += 0.05;
            aidle.time = at;
            return at;
        };
        auto aMoveTo = [&](float x, float y) {
            aidle.mouseX = x;
            aidle.mouseY = y;
            UiInput hover;
            hover.time = aAdvance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)aws.Update(hover);
        };
        auto aClickAt = [&](float x, float y) {
            aidle.mouseX = x;
            aidle.mouseY = y;
            UiInput down;
            down.time = aAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)aws.Update(down);
            UiInput up = down;
            up.time = aAdvance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)aws.Update(up);
        };
        auto aKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in;
            in.time = aAdvance();
            in.mouseX = aidle.mouseX;
            in.mouseY = aidle.mouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)aws.Update(in);
        };
        auto aTyped = [&](const std::string& text) {
            UiInput in;
            in.time = aAdvance();
            in.mouseX = aidle.mouseX;
            in.mouseY = aidle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                int key = 0;
                if (c >= '0' && c <= '9') {
                    key = GLFW_KEY_0 + (c - '0');
                } else if (c == '.') {
                    key = GLFW_KEY_PERIOD;
                } else if (c == '-') {
                    key = GLFW_KEY_MINUS;
                }
                if (key != 0) {
                    in.keys.push_back(key);
                }
            }
            (void)aws.Update(in);
        };
        auto aNearly = [](float a, float b, float epsilon = 0.001f) {
            return std::fabs(a - b) < epsilon;
        };
        auto selectRow = [&](int objectId) {
            for (int i = 0; i < aws.OutlinerRowCount(ap); ++i) {
                if (!aws.OutlinerRowIsCollection(ap, i) && aws.OutlinerRowId(ap, i) == objectId) {
                    const Rect row = aws.OutlinerRowRect(ap, i);
                    aClickAt(row.x + row.w * 0.45f, row.center().y);
                    return true;
                }
            }
            return false;
        };
        auto ctrlClickRow = [&](int objectId) {
            for (int i = 0; i < aws.OutlinerRowCount(ap); ++i) {
                if (!aws.OutlinerRowIsCollection(ap, i) && aws.OutlinerRowId(ap, i) == objectId) {
                    const Rect row = aws.OutlinerRowRect(ap, i);
                    const float x = row.x + row.w * 0.45f;
                    const float y = row.center().y;
                    aidle.mouseX = x;
                    aidle.mouseY = y;
                    UiInput down;
                    down.time = aAdvance();
                    down.mouseX = x;
                    down.mouseY = y;
                    down.ctrl = true;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)aws.Update(down);
                    UiInput up = down;
                    up.time = aAdvance();
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)aws.Update(up);
                    return true;
                }
            }
            return false;
        };
        const Rect aPanel = aws.PanelRect(ap);
        const float ax = aPanel.x + aPanel.w * 0.27f;
        const float ay = aPanel.y + 300.0f;

        check(selectRow(rectId) && aws.ActiveObjectId(ap) == rectId,
              "the Rectangle area light can be selected for emitter scaling");
        const Vec3 rectPosition{1.0f, 2.0f, 3.0f};
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        check(aws.SceneTransformModalActive() &&
                  aws.SceneTransformModalMode() == SceneTransformMode::Scale &&
                  !aws.SceneDirty(ap) && aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 2.0f),
              "S on a selected area light starts a scale modal without changing it before the mouse moves");
        aMoveTo(ax + 50.0f, ay);
        {
            const SceneLight previewLight = aws.SceneObjectLight(ap, rectId);
            const Vec3 previewScale = aws.SceneObjectScale(ap, rectId);
            check(aNearly(aws.SceneTransformModalFactor(), 1.5f) &&
                      aNearly(previewLight.areaWidth, 3.0f) &&
                      aNearly(previewLight.areaHeight, 1.5f) &&
                      aNearly(previewLight.areaRadius, 0.75f) &&
                      aNearly(previewLight.intensity, 2.0f) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).y, rectPosition.y) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).z, rectPosition.z) &&
                      aNearly(previewScale.x, 1.0f) && aNearly(previewScale.y, 1.0f) &&
                      aNearly(previewScale.z, 1.0f) && aws.SceneDirty(ap) &&
                      aws.PanelTitleAt(0) == "*area-light-scale.iscene",
                  "dragging S on an area light live-scales only the Rectangle emitter Width and Height");
        }
        aKeys({GLFW_KEY_ESCAPE});
        {
            const SceneLight cancelled = aws.SceneObjectLight(ap, rectId);
            check(!aws.SceneTransformModalActive() && aNearly(cancelled.areaWidth, 2.0f) &&
                      aNearly(cancelled.areaHeight, 1.0f) && !aws.SceneDirty(ap) &&
                      aws.PanelTitleAt(0) == "area-light-scale.iscene" &&
                      aws.SceneHistoryCount(ap) == 1,
                  "Esc cancels area-light S, restores the exact emitter dimensions and leaves no history entry");
        }

        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_X});
        aTyped("3");
        {
            const SceneLight typed = aws.SceneObjectLight(ap, rectId);
            check(aws.SceneTransformModalAxis() == SceneTransformAxis::X &&
                      aws.SceneTransformModalNumericInput() &&
                      aws.SceneTransformModalNumericText() == "3" &&
                      aNearly(aws.SceneTransformModalFactor(), 3.0f) &&
                      aNearly(typed.areaWidth, 6.0f) && aNearly(typed.areaHeight, 1.0f) &&
                      aNearly(typed.areaRadius, 0.75f) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x),
                  "S X 3 scales only the Rectangle Width to three times its original size");
        }
        aKeys({GLFW_KEY_ENTER});
        {
            const SceneLight confirmed = aws.SceneObjectLight(ap, rectId);
            const Vec3 after = aws.SceneObjectScale(ap, rectId);
            check(!aws.SceneTransformModalActive() && aNearly(confirmed.areaWidth, 6.0f) &&
                      aNearly(confirmed.areaHeight, 1.0f) &&
                      aNearly(confirmed.areaRadius, 0.75f) &&
                      aNearly(confirmed.intensity, 2.0f) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).y, rectPosition.y) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).z, rectPosition.z) &&
                      aNearly(after.x, 1.0f) && aNearly(after.y, 1.0f) &&
                      aNearly(after.z, 1.0f) && aws.SceneDirty(ap) &&
                      aws.SceneHistoryCount(ap) == 2 &&
                      aws.SceneHistoryLabelAt(ap, 1) == "缩放发光区域",
                  "Enter confirms the emitter scale, keeps Transform and intensity untouched and records 缩放发光区域");
        }
        aKeys({GLFW_KEY_Z}, true);
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 2.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 1.0f),
              "Ctrl+Z undoes an area-light S edit and restores the previous emitter size");
        aKeys({GLFW_KEY_Y}, true);
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 1.0f),
              "Ctrl+Y redoes the area-light emitter scale");

        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_Y});
        aTyped("0.5");
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f),
              "S Y 0.5 halves only the Rectangle Height");
        aKeys({GLFW_KEY_ENTER});
        check(!aws.SceneTransformModalActive() &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f) &&
                  aws.SceneHistoryCount(ap) == 3,
              "Enter confirms the height-only emitter scale as one history entry");

        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_Z});
        aTyped("2");
        check(aNearly(aws.SceneTransformModalFactor(), 2.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f),
              "Z adds no thickness to the flat emitter, so it leaves an area light's dimensions unchanged");
        aKeys({GLFW_KEY_ENTER});
        check(!aws.SceneTransformModalActive() && aws.SceneHistoryCount(ap) == 3,
              "confirming a no-op emitter scale does not create a history entry");

        aKeys({GLFW_KEY_S});
        aTyped("-2");
        check(aws.SceneTransformModalActive() &&
                  aNearly(aws.SceneTransformModalFactor(), 0.001f) &&
                  aws.SceneObjectLight(ap, rectId).areaWidth > 0.0f &&
                  aws.SceneObjectLight(ap, rectId).areaHeight > 0.0f,
              "a zero or negative typed factor is clamped so emitter dimensions always stay positive");
        aKeys({GLFW_KEY_ESCAPE});
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f) &&
                  aws.SceneHistoryCount(ap) == 3,
              "cancelling a clamped emitter scale restores the previous positive dimensions");

        const Vec3 rectPosBeforeGrab = aws.SceneObjectPosition(ap, rectId);
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_G});
        aMoveTo(ax + 70.0f, ay + 25.0f);
        {
            const Vec3 moved = aws.SceneObjectPosition(ap, rectId);
            const SceneLight duringGrab = aws.SceneObjectLight(ap, rectId);
            check(aws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                      (aNearly(moved.x, rectPosBeforeGrab.x, 0.0001f) == false ||
                       aNearly(moved.y, rectPosBeforeGrab.y, 0.0001f) == false) &&
                      aNearly(duringGrab.areaWidth, 6.0f) &&
                      aNearly(duringGrab.areaHeight, 0.5f) &&
                      aNearly(aws.SceneObjectScale(ap, rectId).x, 1.0f),
                  "G on an area light still moves the object without touching its emitter dimensions");
        }
        aKeys({GLFW_KEY_ESCAPE});
        check(aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosBeforeGrab.x) &&
                  aNearly(aws.SceneObjectPosition(ap, rectId).y, rectPosBeforeGrab.y) &&
                  aws.SceneHistoryCount(ap) == 3,
              "cancelling G restores the area light's position without adding history");

        check(selectRow(discId) && aws.ActiveObjectId(ap) == discId,
              "the Disc area light can be selected for emitter scaling");
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aTyped("2");
        {
            const SceneLight previewDisc = aws.SceneObjectLight(ap, discId);
            check(aNearly(aws.SceneTransformModalFactor(), 2.0f) &&
                      aNearly(previewDisc.areaRadius, 2.5f) &&
                      aNearly(previewDisc.areaWidth, 7.0f) &&
                      aNearly(previewDisc.areaHeight, 8.0f) &&
                      aNearly(aws.SceneObjectPosition(ap, discId).x, -1.0f) &&
                      aNearly(aws.SceneObjectScale(ap, discId).x, 1.0f),
                  "S on a Disc area light scales only Radius and leaves unused Rectangle fields and Transform untouched");
        }
        aKeys({GLFW_KEY_ENTER});
        check(aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 2.5f) &&
                  aws.SceneHistoryCount(ap) == 4 &&
                  aws.SceneHistoryLabelAt(ap, 3) == "缩放发光区域",
              "Enter confirms Disc radius scaling and records one 缩放发光区域 history entry");

        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_X});
        aTyped("0.5");
        check(aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 1.25f),
              "an in-plane axis constraint scales a Disc's single Radius");
        aKeys({GLFW_KEY_ENTER});
        check(aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 1.25f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaWidth, 7.0f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaHeight, 8.0f) &&
                  aws.SceneHistoryCount(ap) == 5,
              "the Disc axis-constrained scale is confirmed as one edit");

        // Selecting every area light in the scene scales each emitter by the
        // same factor while leaving both Transforms untouched.
        check(ctrlClickRow(rectId) && aws.OutlinerSelectedCount(ap) == 2,
              "Ctrl+click adds the other area light for a multi-emitter scale");
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aTyped("2");
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 12.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 1.0f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 2.5f) &&
                  aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x) &&
                  aNearly(aws.SceneObjectScale(ap, discId).x, 1.0f),
              "S with several area lights selected scales every emitter's own shape fields");
        aKeys({GLFW_KEY_ENTER});
        check(!aws.SceneTransformModalActive() && aws.SceneHistoryCount(ap) == 6 &&
                  aws.SceneHistoryLabelAt(ap, 5) == "缩放 2 个区域光",
              "the multi-area-light scale is recorded as one history entry naming both lights");
        aKeys({GLFW_KEY_Z}, true);
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 1.25f),
              "one Ctrl+Z restores both emitters from a multi-area-light scale");
    }

    if (fontOk) {
        // -------------------------------------------------------------------
        // Scene history: every committed edit is one timeline entry, Ctrl+Z /
        // Ctrl+Y move through it, the saved marker follows the saved state and
        // a new edit after undo discards the abandoned redo branch.
        // -------------------------------------------------------------------
        const std::filesystem::path historyProject = workRoot / L"history-project";
        std::filesystem::create_directories(historyProject, ec);
        const std::filesystem::path historyScene = historyProject / L"history.iscene";
        {
            std::ofstream out(historyScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace hws(fonts, historyProject);
        hws.SetViewport(1280.0f, 800.0f, 1.0f);
        hws.SetTheme(MakeTheme(true));
        const int hp = hws.OpenSceneEditor(historyScene);
        double ht = 200.0;
        {
            UiInput settle;
            ht += 0.05;
            settle.time = ht;
            settle.mouseX = 360.0f;
            settle.mouseY = 320.0f;
            (void)hws.Update(settle);
        }
        const Rect hPanel = hws.PanelRect(hp);
        const float hx = hPanel.x + hPanel.w * 0.30f;
        const float hy = hPanel.y + 260.0f;
        auto hInput = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                          bool alt = false) {
            UiInput in;
            ht += 0.05;
            in.time = ht;
            in.mouseX = hx;
            in.mouseY = hy;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)hws.Update(in);
        };
        auto hText = [&](const std::string& text) {
            UiInput in;
            ht += 0.05;
            in.time = ht;
            in.mouseX = hx;
            in.mouseY = hy;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)hws.Update(in);
        };
        auto hClick = [&](float x, float y) {
            UiInput down;
            ht += 0.05;
            down.time = ht;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)hws.Update(down);
            UiInput up = down;
            ht += 0.05;
            up.time = ht;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)hws.Update(up);
        };
        auto hNearly = [](float a, float b) { return std::fabs(a - b) < 0.001f; };

        check(hws.HistoryPanelId() == hp && hws.SceneHistoryCount(hp) == 1 &&
                  hws.SceneHistoryIndex(hp) == 0 &&
                  hws.SceneHistoryLabelAt(hp, 0) == "初始状态" &&
                  !hws.CanUndoSceneHistory(hp) && !hws.CanRedoSceneHistory(hp) &&
                  hws.SceneHistoryLabelAt(hp, 1).empty(),
              "a freshly loaded scene starts with one 初始状态 timeline entry and nothing to undo or redo");

        hInput({GLFW_KEY_N}, true, false, true);
        check(hws.ActionMenuOpen() && hws.ActionMenuLabelAt(0) == "空物体",
              "Ctrl+Alt+N opens the chooser while recording history");
        {
            const Rect emptyItem = hws.ActionMenuItemRect(0);
            hClick(emptyItem.center().x, emptyItem.center().y);
        }
        const int histObject = hws.ActiveObjectId(hp);
        check(histObject >= 0 && hws.SceneObjectCount(hp) == 1 &&
                  hws.SceneHistoryCount(hp) == 2 && hws.SceneHistoryIndex(hp) == 1 &&
                  hws.SceneHistoryLabelAt(hp, 1) == "添加空物体" &&
                  hws.CanUndoSceneHistory(hp) && !hws.CanRedoSceneHistory(hp),
              "creating an object appends one 添加空物体 entry");

        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneObjectCount(hp) == 0 && !hws.SceneObjectHasComponent(hp, histObject, SceneComponentType::Transform) &&
                  hws.SceneHistoryCount(hp) == 2 && hws.SceneHistoryIndex(hp) == 0 &&
                  !hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "history.iscene" &&
                  hws.CanRedoSceneHistory(hp),
              "Ctrl+Z undoes the creation, keeps the redo entry and clears the dirty marker");
        hInput({GLFW_KEY_Y}, true);
        check(hws.SceneObjectCount(hp) == 1 && hws.ActiveObjectId(hp) == histObject &&
                  hws.SceneHistoryIndex(hp) == 1 && hws.SceneDirty(hp) &&
                  hws.PanelTitleAt(hp - 1) == "*history.iscene" &&
                  !hws.CanRedoSceneHistory(hp),
              "Ctrl+Y redoes the creation with the same id, selection and dirty marker");

        {
            const Rect nameField = hws.ScenePropertyFieldRect(hp, ScenePropertyField::Name);
            hClick(nameField.center().x, nameField.center().y);
            check(hws.ScenePropertyEditActive(), "the history test can edit the object name");
            hText("主角");
            hInput({GLFW_KEY_ENTER});
        }
        check(hws.SceneObjectName(hp, histObject) == "主角" &&
                  hws.SceneHistoryCount(hp) == 3 &&
                  hws.SceneHistoryLabelAt(hp, 2) == "重命名",
              "confirming a property rename records a single 重命名 entry");
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneObjectName(hp, histObject) == "空物体" && hws.SceneHistoryIndex(hp) == 1 &&
                  hws.SceneDirty(hp),
              "undoing a rename restores the previous name");
        hInput({GLFW_KEY_Y}, true);
        check(hws.SceneObjectName(hp, histObject) == "主角" && hws.SceneHistoryIndex(hp) == 2,
              "redoing a rename restores the new name");

        {
            const Rect nameField = hws.ScenePropertyFieldRect(hp, ScenePropertyField::Name);
            hClick(nameField.center().x, nameField.center().y);
            check(hws.ScenePropertyEditActive() &&
                      hws.ScenePropertyEditText() == "主角",
                  "the renamed object can be edited again after undo and redo");
            hText("临");
            check(hws.ScenePropertyEditText() == "临" &&
                      hws.SceneObjectName(hp, histObject) == "主角",
                  "typing into the name field edits the text buffer without committing it");
            hInput({GLFW_KEY_ESCAPE});
            check(!hws.ScenePropertyEditActive() && hws.SceneObjectName(hp, histObject) == "主角" &&
                      hws.SceneHistoryCount(hp) == 3 && hws.SceneHistoryIndex(hp) == 2,
                  "Esc cancels the pending rename, keeps the old name and adds no history entry");
        }

        hInput({GLFW_KEY_G});
        check(hws.SceneTransformModalActive() && hws.SceneHistoryCount(hp) == 3,
              "starting G does not add a history entry before confirmation");
        hText("2");
        hInput({GLFW_KEY_ENTER});
        check(!hws.SceneTransformModalActive() && hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f) &&
                  hws.SceneHistoryCount(hp) == 4 && hws.SceneHistoryIndex(hp) == 3 &&
                  hws.SceneHistoryLabelAt(hp, 3) == "移动物体",
              "a confirmed G move records exactly one 移动物体 entry");
        hInput({GLFW_KEY_Z}, true);
        check(hNearly(hws.SceneObjectPosition(hp, histObject).x, 0.0f) &&
                  hws.SceneHistoryIndex(hp) == 2,
              "undoing the move restores the exact previous Transform");
        hInput({GLFW_KEY_Y}, true);
        check(hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f) &&
                  hws.SceneHistoryIndex(hp) == 3,
              "redoing the move restores the moved Transform");

        hInput({GLFW_KEY_S}, true);
        check(!hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "history.iscene",
              "Ctrl+S saves the scene at the current history entry");
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "*history.iscene" &&
                  hNearly(hws.SceneObjectPosition(hp, histObject).x, 0.0f),
              "undoing past the saved state marks the scene dirty again");
        hInput({GLFW_KEY_Y}, true);
        check(!hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "history.iscene" &&
                  hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f),
              "redoing back onto the saved state clears the dirty marker again");

        hInput({GLFW_KEY_DELETE});
        check(hws.SceneObjectCount(hp) == 0 && hws.SceneHistoryCount(hp) == 5 &&
                  hws.SceneHistoryLabelAt(hp, 4) == "删除",
              "deleting an object records a 删除 entry");
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneObjectCount(hp) == 1 && hws.ActiveObjectId(hp) == histObject &&
                  hws.SceneObjectName(hp, histObject) == "主角" &&
                  hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f) &&
                  !hws.SceneDirty(hp) && hws.OutlinerRowSelected(hp, 1),
              "undoing a delete restores the object, its properties, its selection and the saved marker");
        hInput({GLFW_KEY_Y}, true);
        check(hws.SceneObjectCount(hp) == 0 && hws.SceneHistoryIndex(hp) == 4 &&
                  hws.SceneDirty(hp),
              "redoing a delete removes the object again");

        hInput({GLFW_KEY_Z}, true);
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneHistoryIndex(hp) == 2 && hws.SceneObjectName(hp, histObject) == "主角",
              "Ctrl+Z can step back through several entries in a row");
        hInput({GLFW_KEY_N}, true, false, true);
        {
            const Rect emptyItem = hws.ActionMenuItemRect(0);
            hClick(emptyItem.center().x, emptyItem.center().y);
        }
        check(hws.SceneHistoryCount(hp) == 4 && hws.SceneHistoryIndex(hp) == 3 &&
                  hws.SceneHistoryLabelAt(hp, 3) == "添加空物体" &&
                  !hws.CanRedoSceneHistory(hp) && hws.SceneObjectCount(hp) == 2,
              "a new edit after undo discards the abandoned redo branch");
    }

    if (fontOk) {
        // -------------------------------------------------------------------
        // 编辑 -> 重做历史: undo / redo menu items and the clickable timeline.
        // -------------------------------------------------------------------
        const std::filesystem::path menuHistoryScene = workRoot / L"history-menu.iscene";
        {
            std::ofstream out(menuHistoryScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorPage historyPage(fonts);
        historyPage.SetViewport(1280.0f, 800.0f, 1.0f);
        historyPage.SetTheme(MakeTheme(true));
        historyPage.SetProjectRoot(workRoot);
        EditorWorkspace& hw = historyPage.Workspace();
        const int mp = hw.OpenSceneEditor(menuHistoryScene);
        double mt = 300.0;
        {
            UiInput settle;
            mt += 0.05;
            settle.time = mt;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)historyPage.Update(settle);
        }
        auto mKey = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                        bool alt = false) {
            UiInput in;
            mt += 0.05;
            in.time = mt;
            in.mouseX = 640.0f;
            in.mouseY = 400.0f;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)historyPage.Update(in);
        };
        auto mHover = [&](float x, float y) {
            UiInput in;
            mt += 0.05;
            in.time = mt;
            in.mouseX = x;
            in.mouseY = y;
            (void)historyPage.Update(in);
        };
        auto mClick = [&](float x, float y) {
            ClickEditorPage(historyPage, x, y, mt + 0.05);
            mt += 0.12;
        };
        mKey({GLFW_KEY_N}, true, false, true);
        {
            const Rect item = hw.ActionMenuItemRect(0);
            mClick(item.center().x, item.center().y);
        }
        mKey({GLFW_KEY_N}, true, false, true);
        {
            const Rect category = hw.ActionMenuItemRect(1);
            mHover(category.center().x, category.center().y);
            const Rect lightItem = hw.ActionSubmenuItemRect(1);
            mClick(lightItem.center().x, lightItem.center().y);
        }
        check(hw.SceneObjectCount(mp) == 2 && hw.SceneHistoryCount(mp) == 3 &&
                  hw.SceneHistoryIndex(mp) == 2 &&
                  hw.SceneHistoryLabelAt(mp, 0) == "初始状态" &&
                  hw.SceneHistoryLabelAt(mp, 1) == "添加空物体" &&
                  hw.SceneHistoryLabelAt(mp, 2) == "添加点光源",
              "history timeline labels describe the committed edits for the Edit menu");

        const Rect editTitle = historyPage.MenuTitleRect(1);
        mClick(editTitle.center().x, editTitle.center().y);
        check(historyPage.MenuOpen() && historyPage.OpenMenuIndex() == 1 &&
                  historyPage.MenuItemEnabled(1, 0) && !historyPage.MenuItemEnabled(1, 1) &&
                  historyPage.MenuItemEnabled(1, 2) && historyPage.MenuItemEnabled(1, 4),
              "编辑 enables 撤销 / 重做历史 and disables 重做 when only undo is possible");
        check(historyPage.HistoryMenuCount() == 3 && historyPage.HistoryMenuCurrentIndex() == 2 &&
                  historyPage.HistoryMenuLabelAt(0) == "初始状态" &&
                  historyPage.HistoryMenuLabelAt(1) == "添加空物体" &&
                  historyPage.HistoryMenuLabelAt(2) == "添加点光源" &&
                  historyPage.HistoryMenuLabelAt(3).empty(),
              "the Edit menu exposes the current scene timeline");
        {
            const Rect undoItem = historyPage.MenuItemRect(1, 0);
            mClick(undoItem.center().x, undoItem.center().y);
        }
        check(!historyPage.MenuOpen() && hw.SceneHistoryIndex(mp) == 1 &&
                  hw.SceneObjectCount(mp) == 1 && hw.SceneDirty(mp),
              "clicking 编辑 -> 撤销 undoes the latest edit and closes the menu");

        mClick(editTitle.center().x, editTitle.center().y);
        check(historyPage.MenuOpen() && historyPage.MenuItemEnabled(1, 1),
              "编辑 -> 重做 becomes available after an undo");
        {
            const Rect redoItem = historyPage.MenuItemRect(1, 1);
            mClick(redoItem.center().x, redoItem.center().y);
        }
        check(!historyPage.MenuOpen() && hw.SceneHistoryIndex(mp) == 2 &&
                  hw.SceneObjectCount(mp) == 2,
              "clicking 编辑 -> 重做 restores the undone light");

        mClick(editTitle.center().x, editTitle.center().y);
        {
            const Rect historyEntry = historyPage.MenuItemRect(1, 2);
            mHover(historyEntry.center().x, historyEntry.center().y);
        }
        check(historyPage.HistorySubmenuOpen() && historyPage.HistorySubmenuRect().w > 0.0f &&
                  historyPage.HistoryMenuCount() == 3 &&
                  historyPage.HistoryMenuCurrentIndex() == 2 &&
                  historyPage.HistoryMenuItemRect(0).w > 0.0f &&
                  historyPage.HistoryMenuItemRect(1).w > 0.0f &&
                  historyPage.HistoryMenuItemRect(2).w > 0.0f &&
                  historyPage.HistoryMenuItemRect(3).empty(),
              "hovering 重做历史 opens a flyout with one clickable row per timeline entry");
        {
            const Rect entryRect = historyPage.HistoryMenuItemRect(2);
            const float rowHeight = entryRect.h;
            check(historyPage.HistoryMenuItemRect(1).y + rowHeight <= entryRect.y + 0.01f &&
                      historyPage.HistoryMenuItemRect(0).y < historyPage.HistoryMenuItemRect(1).y,
                  "timeline rows are laid out top-to-bottom in chronological order");
            DrawList historyDraw;
            historyPage.Draw(historyDraw);
            bool sawOverlay = false;
            bool overlayStillOnTop = true;
            for (const DrawCommand& command : historyDraw.Commands()) {
                if (command.layer == DrawLayer::Overlay) {
                    sawOverlay = true;
                } else if (sawOverlay) {
                    overlayStillOnTop = false;
                }
            }
            check(!historyDraw.Vertices().empty() && sawOverlay && overlayStillOnTop,
                  "the history flyout renders through the normal 2D draw list in the overlay layer above plugin panels");
        }
        {
            const Rect firstEntry = historyPage.HistoryMenuItemRect(0);
            mClick(firstEntry.center().x, firstEntry.center().y);
        }
        check(!historyPage.MenuOpen() && !historyPage.HistorySubmenuOpen() &&
                  hw.SceneHistoryIndex(mp) == 0 && hw.SceneObjectCount(mp) == 0 &&
                  !hw.SceneDirty(mp),
              "clicking 初始状态 in 重做历史 jumps back to the beginning and closes the menu");

        mClick(editTitle.center().x, editTitle.center().y);
        check(historyPage.MenuOpen() && !historyPage.MenuItemEnabled(1, 0) &&
                  historyPage.MenuItemEnabled(1, 1) && historyPage.MenuItemEnabled(1, 2),
              "after jumping to the initial state only 重做 remains available");
        {
            const Rect historyEntry = historyPage.MenuItemRect(1, 2);
            mHover(historyEntry.center().x, historyEntry.center().y);
            const Rect lastEntry = historyPage.HistoryMenuItemRect(2);
            mClick(lastEntry.center().x, lastEntry.center().y);
        }
        check(!historyPage.MenuOpen() && hw.SceneHistoryIndex(mp) == 2 &&
                  hw.SceneObjectCount(mp) == 2 && hw.SceneDirty(mp),
              "clicking the newest 重做历史 row jumps forward and redoes both edits");
    }

    if (fontOk) {
        // -------------------------------------------------------------------
        // 3D viewport click picking and marquee box selection: empties and
        // lights are picked by their projected markers, modifiers extend the
        // selection, and the outliner / properties panel stay in sync.
        // -------------------------------------------------------------------
        const std::filesystem::path selectionProject = workRoot / L"selection-project";
        std::filesystem::create_directories(selectionProject, ec);
        const std::filesystem::path selectionScene = selectionProject / L"selection.iscene";
        int selA = -1;
        int selB = -1;
        int selLight = -1;
        {
            SceneDocument scene;
            std::string renameError;
            const int collection = scene.AddCollection(scene.RootCollection());
            (void)scene.RenameCollection(collection, "物体", renameError);
            selA = scene.AddEmptyObject(collection);
            (void)scene.RenameObject(selA, "甲", renameError);
            selB = scene.AddEmptyObject(collection);
            (void)scene.RenameObject(selB, "乙", renameError);
            selLight = scene.AddLightObject(collection, SceneLightType::Point);
            (void)scene.RenameObject(selLight, "丙灯", renameError);
            scene.FindObject(selA)->transform.position = {-2.0f, 0.0f, 0.0f};
            scene.FindObject(selB)->transform.position = {0.0f, 2.0f, 1.5f};
            scene.FindObject(selLight)->transform.position = {2.0f, 0.0f, 0.0f};
            (void)scene.SaveToFile(selectionScene);
        }
        EditorWorkspace sws(fonts, selectionProject);
        sws.SetViewport(1280.0f, 800.0f, 1.0f);
        sws.SetTheme(MakeTheme(true));
        const int sp = sws.OpenSceneEditor(selectionScene);
        double st = 400.0;
        auto sSend = [&](const UiInput& source) {
            UiInput in = source;
            st += 0.05;
            in.time = st;
            return sws.Update(in);
        };
        auto sMove = [&](float x, float y) {
            UiInput in;
            in.mouseX = x;
            in.mouseY = y;
            return sSend(in);
        };
        auto sClick = [&](float x, float y, bool shift = false, bool ctrl = false) {
            UiInput down;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)sSend(down);
            UiInput up = down;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            return sSend(up);
        };
        auto sBeginDrag = [&](float x, float y, bool shift = false, bool ctrl = false) {
            UiInput down;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)sSend(down);
        };
        auto sDragTo = [&](float x, float y) {
            UiInput move;
            move.mouseX = x;
            move.mouseY = y;
            move.mouseDown = true;
            (void)sSend(move);
        };
        auto sRelease = [&](float x, float y) {
            UiInput up;
            up.mouseX = x;
            up.mouseY = y;
            up.mouseDown = false;
            up.mouseReleased = true;
            return sSend(up);
        };
        auto sRow = [&](const std::string& name) {
            for (int i = 0; i < sws.OutlinerRowCount(sp); ++i) {
                if (sws.OutlinerRowName(sp, i) == name) {
                    return i;
                }
            }
            return -1;
        };
        auto sRowSelected = [&](const std::string& name) {
            const int row = sRow(name);
            return row >= 0 && sws.OutlinerRowSelected(sp, row);
        };
        auto sNear = [](float a, float b) { return std::fabs(a - b) < 0.01f; };

        (void)sMove(640.0f, 420.0f);
        const Rect sPanel = sws.PanelRect(sp);
        const Rect sTitle = sws.PanelTitleRect(sp);
        const float sBodyX = sPanel.x;
        const float sBodyY = sTitle.bottom();
        const float sBodyW = sPanel.w * sws.SceneViewRatio(sp);
        const float sBodyH = sPanel.bottom() - sBodyY;
        const Rect rA = sws.SceneObjectViewportRect(sp, selA);
        const Rect rB = sws.SceneObjectViewportRect(sp, selB);
        const Rect rC = sws.SceneObjectViewportRect(sp, selLight);
        const Vec2 cA = rA.center();
        const Vec2 cB = rB.center();
        const Vec2 cC = rC.center();
        auto apart = [](const Vec2& a, const Vec2& b) {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            return dx * dx + dy * dy > 60.0f * 60.0f;
        };
        check(rA.w > 1.0f && rB.w > 1.0f && rC.w > 1.0f && apart(cA, cB) &&
                  apart(cA, cC) && apart(cB, cC),
              "the viewport projects a pickable on-screen marker for every empty and light object");
        check(sws.OutlinerSelectedCount(sp) == 0 && sws.ActiveObjectId(sp) < 0 &&
                  sws.SceneHistoryCount(sp) == 1,
              "the selection test scene starts with nothing selected and no history noise");

        (void)sMove(cA.x, cA.y);
        check(sws.HoverSceneObjectId() == selA && sws.SceneMarqueeActive() == false,
              "hovering an empty's viewport marker highlights it as the pick target");
        {
            const float blankX = sBodyX + 48.0f;
            // Stay inside the viewport body above the action-editor dock.
            const float blankY = sBodyY + sBodyH * 0.52f;
            const CursorType blankCursor = sMove(blankX, blankY);
            check(sws.HoverSceneObjectId() < 0 && blankCursor == CursorType::Arrow,
                  "empty viewport background has no hovered object");
        }
        (void)sMove(cA.x, cA.y);
        check(sClick(cA.x, cA.y) == CursorType::Hand, "hovering a pickable marker switches to the hand cursor");
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selA &&
                  sws.OutlinerRowActive(sp, sRow("甲")) && sRowSelected("甲") &&
                  !sws.SceneDirty(sp) && sws.SceneHistoryCount(sp) == 1 &&
                  sws.ScenePropertyFieldRect(sp, ScenePropertyField::Name).w > 1.0f,
              "clicking an empty in the 3D view selects only it, makes it active and shows its properties");

        (void)sClick(cB.x, cB.y, false, true);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("甲") && sRowSelected("乙"),
              "Ctrl+click adds the picked object to the selection and makes it active");
        (void)sClick(cA.x, cA.y, false, true);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selB &&
                  !sRowSelected("甲") && sRowSelected("乙"),
              "Ctrl+click on an already selected object toggles it off while keeping the active object");
        (void)sClick(cB.x, cB.y, false, true);
        check(sws.OutlinerSelectedCount(sp) == 0 && sws.ActiveObjectId(sp) < 0,
              "Ctrl+click on the last selected object clears the selection");

        (void)sClick(cA.x, cA.y);
        (void)sClick(cC.x, cC.y, true, false);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selLight &&
                  sRowSelected("甲") && sRowSelected("丙灯") && !sRowSelected("乙"),
              "Shift+click adds a light to the existing selection without dropping it");
        (void)sClick(cC.x, cC.y);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selLight &&
                  sws.SceneObjectHasLight(sp, selLight) &&
                  sws.ScenePropertyFieldRect(sp, ScenePropertyField::LightType).w > 1.0f,
              "plain-clicking the light icon replaces the selection and shows the Light component");
        check(sClick(sBodyX + 48.0f, sBodyY + sBodyH * 0.52f) == CursorType::Arrow &&
                  sws.OutlinerSelectedCount(sp) == 0 && sws.ActiveObjectId(sp) < 0 &&
                  !sws.SceneDirty(sp) && sws.SceneHistoryCount(sp) == 1,
              "clicking empty viewport background clears the selection without touching the scene or history");

        // A tiny press-move-release below the drag threshold is still a click.
        (void)sClick(cB.x, cB.y);
        sBeginDrag(cA.x, cA.y);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1,
              "pressing the left button does not change the selection before release");
        sDragTo(cA.x + 2.0f, cA.y + 1.0f);
        check(!sws.SceneMarqueeActive(), "movement below the drag threshold does not start a marquee");
        (void)sRelease(cA.x + 2.0f, cA.y + 1.0f);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selA,
              "a sub-threshold press-move-release behaves as a normal click pick");

        // Plain marquee around 甲 and 丙灯 (the top 乙 marker stays outside).
        (void)sClick(cB.x, cB.y);
        const float boxLeft = std::min(cA.x, cC.x) - 14.0f;
        const float boxRight = std::max(cA.x, cC.x) + 14.0f;
        const float boxTop = std::min(cA.y, cC.y) - 14.0f;
        const float boxBottom = std::max(cA.y, cC.y) + 14.0f;
        sBeginDrag(boxLeft, boxTop);
        sDragTo((boxLeft + boxRight) * 0.5f, (boxTop + boxBottom) * 0.5f);
        const Rect liveBox = sws.SceneMarqueeRect();
        check(sws.SceneMarqueeActive() && liveBox.w > 1.0f && liveBox.h > 1.0f &&
                  sNear(liveBox.x, boxLeft) && sNear(liveBox.y, boxTop) &&
                  sws.HoverSceneObjectId() < 0 && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB,
              "dragging in the viewport shows a marquee box and leaves the selection untouched until release");
        {
            DrawList marqueeDraw;
            sws.Draw(marqueeDraw);
            bool hasMarqueeFill = false;
            bool hasMarqueeBorder = false;
            for (const UiVertex& vertex : marqueeDraw.Vertices()) {
                hasMarqueeFill = hasMarqueeFill ||
                                 vertex.color == PackColor(Color{0x4C, 0x9A, 0xFF, 42});
                hasMarqueeBorder = hasMarqueeBorder ||
                                   vertex.color == PackColor(Color{0x6A, 0xB0, 0xFF, 235});
            }
            check(hasMarqueeFill && hasMarqueeBorder,
                  "the marquee draws a translucent blue fill with a bright outline");
        }
        sDragTo(boxRight, boxBottom);
        (void)sRelease(boxRight, boxBottom);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 2 &&
                  sws.ActiveObjectId(sp) == selLight && sRowSelected("甲") &&
                  !sRowSelected("乙") && sRowSelected("丙灯") && !sws.SceneDirty(sp),
              "releasing a plain marquee selects exactly the objects whose projected markers lie inside it");

        // Ctrl+drag toggles the markers inside its box.
        const float cLeft = cC.x - 13.0f;
        const float cRight = cC.x + 13.0f;
        const float cTop = cC.y - 13.0f;
        const float cBottom = cC.y + 13.0f;
        sBeginDrag(cRight, cBottom, false, true);
        sDragTo(cLeft, cTop);
        (void)sRelease(cLeft, cTop);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selA &&
                  sRowSelected("甲") && !sRowSelected("丙灯"),
              "Ctrl+dragging a marquee toggles its enclosed objects out of the selection");
        sBeginDrag(cLeft, cTop, false, true);
        sDragTo(cRight, cBottom);
        (void)sRelease(cRight, cBottom);
        check(sws.OutlinerSelectedCount(sp) == 2 && sRowSelected("甲") && sRowSelected("丙灯"),
              "Ctrl+dragging the same marquee again toggles the enclosed light back in");

        // Shift+drag adds enclosed objects to an existing selection; dragging
        // from bottom-right to top-left normalises the box just the same.
        (void)sClick(cA.x, cA.y);
        const float bLeft = cB.x - 13.0f;
        const float bRight = cB.x + 13.0f;
        const float bTop = cB.y - 13.0f;
        const float bBottom = cB.y + 13.0f;
        sBeginDrag(bRight, bBottom, true, false);
        sDragTo(bLeft, bTop);
        (void)sRelease(bLeft, bTop);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("甲") && sRowSelected("乙") && !sRowSelected("丙灯"),
              "Shift+dragging a reverse-direction marquee adds its objects to the existing selection");
        sBeginDrag(bRight, bBottom);
        sDragTo(bLeft, bTop);
        (void)sRelease(bLeft, bTop);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("乙") && !sRowSelected("甲"),
              "a plain bottom-right to top-left marquee replaces the selection with only its enclosed object");

        // Esc cancels an in-progress marquee and restores nothing but the
        // selection that was already there.
        sBeginDrag(boxLeft, boxTop);
        sDragTo(boxRight, boxBottom);
        check(sws.SceneMarqueeActive(), "an in-progress marquee is active before Escape");
        {
            UiInput escape;
            escape.mouseX = boxRight;
            escape.mouseY = boxBottom;
            escape.mouseDown = true;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)sSend(escape);
        }
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB && sRowSelected("乙"),
              "Escape cancels the marquee without changing the current selection");
        (void)sRelease(boxRight, boxBottom);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB,
              "releasing the mouse after an Esc-cancelled marquee does not select anything");
    }
    {
        // -------------------------------------------------------------------
        // Viewport marker precedence: light icons are drawn on top of shaded
        // meshes, so clicking anywhere on a light marker in front of a cube
        // must pick the light rather than the triangle behind the icon.
        // -------------------------------------------------------------------
        const std::filesystem::path markerScene = workRoot / L"light-marker-picking.iscene";
        SceneDocument markerDoc;
        const int cubeId = markerDoc.AddCubeObject(markerDoc.RootCollection());
        const int pointId = markerDoc.AddLightObject(markerDoc.RootCollection(), SceneLightType::Point);
        const Vec3 cameraForward{-std::cos(0.52359878f) * std::sin(0.78539816f),
                                 std::cos(0.52359878f) * std::cos(0.78539816f),
                                 -std::sin(0.52359878f)};
        if (SceneObject* cube = markerDoc.FindObject(cubeId)) {
            // Centre the cube on the default camera ray through the light at
            // the origin, but further from the eye, so the cube is behind the
            // point light while its faces cover the whole icon.
            cube->transform.position = {cameraForward.x * 4.5f, cameraForward.y * 4.5f,
                                        cameraForward.z * 4.5f};
            cube->transform.scale = {2.4f, 2.4f, 2.4f};
        }
        if (SceneObject* light = markerDoc.FindObject(pointId)) {
            light->transform.position = {};
            light->light->type = SceneLightType::Point;
        }
        check(markerDoc.SaveToFile(markerScene),
              "the marker-over-mesh picking fixture with a Point light in front of a cube is saved");

        EditorWorkspace mws(fonts, workRoot);
        mws.SetViewport(1280.0f, 800.0f, 1.0f);
        mws.SetTheme(MakeTheme(true));
        const int mp = mws.OpenSceneEditor(markerScene);
        double mt = 500.0;
        UiInput midle;
        midle.time = mt;
        midle.mouseX = 640.0f;
        midle.mouseY = 400.0f;
        (void)mws.Update(midle);
        auto mNext = [&]() {
            mt += 0.05;
            midle.time = mt;
            return mt;
        };
        auto mMove = [&](float x, float y) {
            midle.mouseX = x;
            midle.mouseY = y;
            UiInput in;
            in.time = mNext();
            in.mouseX = x;
            in.mouseY = y;
            (void)mws.Update(in);
        };
        auto mClick = [&](float x, float y) {
            midle.mouseX = x;
            midle.mouseY = y;
            UiInput down;
            down.time = mNext();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)mws.Update(down);
            UiInput up = down;
            up.time = mNext();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)mws.Update(up);
        };

        const Rect iconRect = mws.SceneObjectViewportRect(mp, pointId);
        const Vec2 iconCenter = iconRect.center();
        check(iconRect.w > 1.0f && iconRect.h > 1.0f,
              "the Point light in front of the cube projects a pickable viewport icon");

        // Outside the icon's hit radius but still over a cube face: the mesh
        // remains normally clickable.
        const float meshX = iconCenter.x + 24.0f;
        const float meshY = iconCenter.y + 4.0f;
        mMove(meshX, meshY);
        const int overCube = mws.HoverSceneObjectId();
        mClick(meshX, meshY);
        check(overCube == cubeId && mws.ActiveObjectId(mp) == cubeId &&
                  mws.OutlinerSelectedCount(mp) == 1 && !mws.SceneObjectHasLight(mp, cubeId),
              "clicking the cube face outside the light icon still selects the cube");

        // Slightly off the icon's projected origin: this point is on the
        // icon's drawn glyph and also inside a cube triangle. The icon is
        // visibly on top, so both hover and click must report the light.
        const float markerX = iconCenter.x + 4.0f;
        const float markerY = iconCenter.y + 3.0f;
        mMove(markerX, markerY);
        check(mws.HoverSceneObjectId() == pointId,
              "hovering an off-center part of a light icon over a cube highlights the light, not the cube behind it");
        mClick(markerX, markerY);
        check(mws.ActiveObjectId(mp) == pointId && mws.OutlinerSelectedCount(mp) == 1 &&
                  mws.SceneObjectHasLight(mp, pointId) &&
                  mws.ScenePropertyFieldRect(mp, ScenePropertyField::LightType).w > 1.0f &&
                  !mws.SceneDirty(mp) && mws.SceneHistoryCount(mp) == 1,
              "clicking the light icon in front of a cube selects the Point light and shows its Light properties");
    }
