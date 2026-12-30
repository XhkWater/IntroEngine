// UI panels and widgets: data / serialization, panel parenting invariants,
// legacy migration, 2D panel-relative layout, HUD / world panels, editor
// creation and inspector editing, and every interactive control.
    {
        SceneDocument doc;
        const int panelId = doc.AddUiPanelObject(doc.RootCollection());
        const SceneObject* panel = doc.FindObject(panelId);
        check(panelId >= 0 && panel != nullptr && panel->name == "UI 面板" &&
                  panel->ui.has_value() && panel->ui->type == SceneUiWidgetType::Panel &&
                  doc.HasComponent(panelId, SceneComponentType::UIPanel) &&
                  std::fabs(panel->ui->panelSize.x - 960.0f) < 1e-3f &&
                  std::fabs(panel->ui->panelSize.y - 540.0f) < 1e-3f && !panel->ui->hud,
              "a UI panel object owns the UIPanel component with default size and world placement");
        const int id = doc.AddUiObject(doc.RootCollection(), SceneUiWidgetType::Button, panelId);
        SceneObject* object = doc.FindObject(id);
        check(id >= 0 && object != nullptr && object->name == "UI 按钮" &&
                  object->ui.has_value() && object->ui->type == SceneUiWidgetType::Button &&
                  object->parentObjectId == panelId &&
                  doc.NearestUiPanelAncestor(id) == panelId &&
                  doc.HasComponent(id, SceneComponentType::UIButton) &&
                  !doc.HasComponent(id, SceneComponentType::UIText) &&
                  object->ui->text == "按钮" && object->ui->cornerRadius > 0.0f,
              "UI widgets are created as panel children in the UI category");
        std::string error;
        check(!doc.AddComponent(id, SceneComponentType::UIText, error) &&
                  doc.ComponentCount(id) == 2,
              "one object owns at most one UI component");
        if (object && object->ui.has_value() && panel != nullptr) {
            SceneUiElement& ui = *object->ui;
            ui.text = "开始游戏";
            ui.imageFile = "Assets/图片.png";
            ui.fontFile = "Assets/字体.ttf";
            ui.fontSize = 44.0f;
            ui.backgroundColor = {12, 34, 56, 200};
            ui.textColor = {250, 240, 230, 255};
            ui.hoverColor = {70, 80, 90, 255};
            ui.pressedColor = {10, 20, 30, 255};
            ui.accentColor = {1, 2, 3, 4};
            ui.cornerRadius = 22.0f;
            ui.padding = 18.0f;
            ui.opacity = 0.75f;
            ui.checked = true;
            ui.value = 3.5f;
            ui.minValue = -2.0f;
            ui.maxValue = 8.0f;
            ui.step = 0.5f;
            ui.multiline = true;
            ui.password = true;
            ui.maxLength = 31;
            ui.inputText = "输入内容";
        }
        if (SceneObject* editablePanel = doc.FindObject(panelId)) {
            editablePanel->ui->hud = true;
            editablePanel->ui->hudDesignSize = {1600.0f, 900.0f};
            editablePanel->ui->panelSize = {800.0f, 450.0f};
            editablePanel->ui->backgroundColor = {12, 34, 56, 200};
            editablePanel->ui->cornerRadius = 22.0f;
            editablePanel->ui->opacity = 0.75f;
        }
        SceneDocument twin;
        const bool loaded = twin.LoadFromJson(doc.ToJson());
        const SceneObject* saved = loaded ? twin.FindObject(id) : nullptr;
        const SceneObject* savedPanel = loaded ? twin.FindObject(panelId) : nullptr;
        check(loaded && saved && saved->ui.has_value() && savedPanel &&
                  savedPanel->ui.has_value() &&
                  savedPanel->ui->type == SceneUiWidgetType::Panel && savedPanel->ui->hud &&
                  std::fabs(savedPanel->ui->hudDesignSize.x - 1600.0f) < 1e-3f &&
                  std::fabs(savedPanel->ui->panelSize.y - 450.0f) < 1e-3f &&
                  savedPanel->ui->backgroundColor.a == 200 &&
                  savedPanel->ui->backgroundColor.g == 34 &&
                  saved->parentObjectId == panelId && saved->ui->type == SceneUiWidgetType::Button &&
                  !saved->ui->hud &&
                  saved->ui->text == "开始游戏" && saved->ui->imageFile == "Assets/图片.png" &&
                  saved->ui->fontFile == "Assets/字体.ttf" &&
                  std::fabs(saved->ui->fontSize - 44.0f) < 1e-3f &&
                  saved->ui->backgroundColor.r == 12 && saved->ui->backgroundColor.a == 200 &&
                  saved->ui->textColor.g == 240 && saved->ui->hoverColor.b == 90 &&
                  saved->ui->pressedColor.r == 10 && saved->ui->accentColor.a == 4 &&
                  std::fabs(saved->ui->cornerRadius - 22.0f) < 1e-3f &&
                  std::fabs(saved->ui->opacity - 0.75f) < 1e-3f && saved->ui->checked &&
                  std::fabs(saved->ui->value - 3.5f) < 1e-3f &&
                  std::fabs(saved->ui->minValue + 2.0f) < 1e-3f &&
                  std::fabs(saved->ui->maxValue - 8.0f) < 1e-3f &&
                  std::fabs(saved->ui->step - 0.5f) < 1e-3f && saved->ui->multiline &&
                  saved->ui->password && saved->ui->maxLength == 31 &&
                  saved->ui->inputText == "输入内容" &&
                  saved->components.size() == 2 &&
                  saved->components[1] == SceneComponentType::UIButton,
              "all UI widget / panel parameters survive a JSON save / load round trip");
        if (savedPanel != nullptr && savedPanel->ui.has_value()) {
            // Backwards compatibility: old scenes stored HUD on each widget.
            nlohmann::json legacy = nlohmann::json::object();
            legacy["version"] = 1;
            legacy["rootCollection"] = 1;
            legacy["collections"] = nlohmann::json::array(
                {{{"id", 1}, {"name", "场景"}, {"parent", nullptr}}});
            nlohmann::json oldObject = nlohmann::json::object();
            oldObject["id"] = 2;
            oldObject["name"] = "旧按钮";
            oldObject["type"] = "Empty";
            oldObject["collection"] = 1;
            oldObject["parent"] = nullptr;
            oldObject["components"] = nlohmann::json::array({"Transform", "UIButton"});
            oldObject["transform"] = {{"position", {-50.0f, 30.0f, 0.0f}},
                                      {"rotation", {0.0f, 0.0f, 0.0f}},
                                      {"scale", {1.0f, 1.0f, 1.0f}}};
            oldObject["ui"] = {{"type", "UIButton"}, {"hud", true},
                               {"hudDesignSize", {1600.0f, 900.0f}}, {"text", "旧按钮"}};
            legacy["objects"] = nlohmann::json::array({oldObject});
            SceneDocument legacyDoc;
            const bool migrated = legacyDoc.LoadFromJson(legacy.dump());
            const SceneObject* oldButton = migrated ? legacyDoc.FindObject(2) : nullptr;
            const int oldPanelId =
                oldButton != nullptr ? legacyDoc.NearestUiPanelAncestor(2) : -1;
            const SceneObject* oldPanel =
                oldPanelId >= 0 ? legacyDoc.FindObject(oldPanelId) : nullptr;
            check(migrated && oldButton && oldPanel && oldPanel->ui.has_value() &&
                      oldPanel->ui->type == SceneUiWidgetType::Panel && oldPanel->ui->hud &&
                      std::fabs(oldPanel->ui->hudDesignSize.x - 1600.0f) < 1e-3f &&
                      std::fabs(oldPanel->ui->panelSize.y - 900.0f) < 1e-3f &&
                      std::fabs(oldButton->transform.position.x + 50.0f) < 1e-3f &&
                      std::fabs(oldButton->transform.position.y - 30.0f) < 1e-3f &&
                      !oldButton->ui->hud,
                  "legacy HUD widgets migrate into a HUD panel while keeping their layout");
        }

        check(!doc.RemoveComponent(panelId, SceneComponentType::UIPanel, error) &&
                  doc.FindObject(panelId)->ui.has_value(),
              "a panel with UI children cannot lose its UIPanel component");
        check(!doc.ClearObjectParent(id) &&
                  doc.FindObject(id)->parentObjectId == panelId &&
                  !doc.MoveObjectToCollection(id, doc.RootCollection()) &&
                  doc.FindObject(id)->parentObjectId == panelId,
              "UI widgets cannot be unparented or moved out of their panel");
        const int plain = doc.AddEmptyObject(doc.RootCollection());
        check(!doc.SetObjectParent(id, plain, SceneParentMode::Object) &&
                  doc.FindObject(id)->parentObjectId == panelId,
              "a UI widget cannot be reparented under a non-panel object");
        const int otherPanel = doc.AddUiPanelObject(doc.RootCollection());
        check(doc.SetObjectParent(id, otherPanel, SceneParentMode::Object) &&
                  doc.NearestUiPanelAncestor(id) == otherPanel,
              "a UI widget can be moved to another panel");
        error.clear();
        check(doc.RemoveComponent(id, SceneComponentType::UIButton, error) &&
                  !doc.FindObject(id)->ui.has_value() &&
                  doc.RemoveComponent(otherPanel, SceneComponentType::UIPanel, error),
              "UI components can be removed once they no longer have children");

        SceneDocument autoDoc;
        const int emptyId = autoDoc.AddEmptyObject(autoDoc.RootCollection());
        error.clear();
        const bool autoAdded = autoDoc.AddComponent(emptyId, SceneComponentType::UIButton, error);
        const int autoPanelId = autoDoc.NearestUiPanelAncestor(emptyId);
        const SceneObject* autoPanel =
            autoPanelId >= 0 ? autoDoc.FindObject(autoPanelId) : nullptr;
        check(autoAdded && autoPanel && autoPanel->ui.has_value() &&
                  autoPanel->ui->type == SceneUiWidgetType::Panel &&
                  autoDoc.FindObject(emptyId)->parentObjectId == autoPanelId,
              "adding a UI widget component without a panel auto-creates and parents one");
    }
    {
        const std::filesystem::path uiScenePath = workRoot / L"ui-inspector.iscene";
        SceneDocument uiDoc;
        const int uiPanelId = uiDoc.AddUiPanelObject(uiDoc.RootCollection());
        const int uiObjectId =
            uiDoc.AddUiObject(uiDoc.RootCollection(), SceneUiWidgetType::Button, uiPanelId);
        if (SceneObject* panel = uiDoc.FindObject(uiPanelId)) {
            panel->ui->panelSize = {900.0f, 500.0f};
            panel->ui->backgroundColor = {10, 20, 30, 255};
        }
        if (SceneObject* uiObject = uiDoc.FindObject(uiObjectId)) {
            uiObject->ui->text = "旧文本";
            uiObject->transform.position = {25.0f, -40.0f, 0.0f};
        }
        {
            std::ofstream out(uiScenePath, std::ios::binary | std::ios::trunc);
            out << uiDoc.ToJson();
        }
        EditorWorkspace uiWs(fonts, workRoot);
        uiWs.SetViewport(1280.0f, 2000.0f, 1.0f);
        uiWs.SetTheme(MakeTheme(true));
        const int uiPanel = uiWs.OpenSceneEditor(uiScenePath);
        UiInput idle;
        idle.time = 700.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)uiWs.Update(idle);
        const auto uiNext = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        const auto uiClick = [&](float x, float y) {
            UiInput down;
            down.time = uiNext();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = uiNext();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)uiWs.Update(up);
        };
        const auto findRow = [&](int wantedId) {
            for (int row = 0; row < uiWs.OutlinerRowCount(uiPanel); ++row) {
                if (!uiWs.OutlinerRowIsCollection(uiPanel, row) &&
                    uiWs.OutlinerRowId(uiPanel, row) == wantedId) {
                    return row;
                }
            }
            return -1;
        };
        const auto typeText = [&](const char* text, bool enter) {
            UiInput typing;
            typing.time = uiNext();
            typing.mouseX = idle.mouseX;
            typing.mouseY = idle.mouseY;
            const std::string input(text);
            size_t cursor = 0;
            while (cursor < input.size()) {
                typing.chars.push_back(Utf8Decode(input, cursor));
            }
            (void)uiWs.Update(typing);
            if (enter) {
                UiInput confirm;
                confirm.time = uiNext();
                confirm.mouseX = idle.mouseX;
                confirm.mouseY = idle.mouseY;
                confirm.keys = {GLFW_KEY_ENTER};
                (void)uiWs.Update(confirm);
            }
        };

        int panelRow = findRow(uiPanelId);
        if (panelRow >= 0) {
            const Rect chevron = uiWs.OutlinerChevronRect(uiPanel, panelRow);
            if (chevron.w > 1.0f) {
                uiClick(chevron.center().x, chevron.center().y);
            }
        }
        panelRow = findRow(uiPanelId);
        if (panelRow >= 0) {
            const Rect rowRect = uiWs.OutlinerRowRect(uiPanel, panelRow);
            uiClick(rowRect.center().x, rowRect.center().y);
        }
        check(panelRow >= 0 && uiWs.ActiveObjectId(uiPanel) == uiPanelId &&
                  uiWs.SceneUiFieldCount(uiPanel) == 7,
              "selecting a panel shows its visible/HUD/size/background/corner/opacity fields");
        const Rect hudRect = uiWs.SceneUiFieldRect(uiPanel, 1);
        if (hudRect.w > 1.0f) uiClick(hudRect.center().x, hudRect.center().y);
        check(hudRect.w > 1.0f && uiWs.SceneUiFieldCount(uiPanel) == 11,
              "enabling HUD on the panel reveals its design-resolution fields");
        // SceneUiField::HudAnchor == 26 (the inspector row order differs
        // from the enum's numeric order).
        const Rect anchorRect = uiWs.SceneUiFieldRect(uiPanel, 26);
        if (anchorRect.w > 1.0f) {
            uiClick(anchorRect.center().x, anchorRect.center().y);
        }
        const bool anchorDropdown =
            uiWs.PropertyDropdownOpen() && uiWs.PropertyDropdownField() == ScenePropertyField::None &&
            uiWs.PropertyDropdownUiField() == 26 && uiWs.PropertyPopupItemCount() == 7 &&
            uiWs.PropertyPopupItemLabelAt(0) == "左上" &&
            uiWs.PropertyPopupItemLabelAt(5) == "右下" &&
            uiWs.PropertyPopupItemLabelAt(6) == "居中" &&
            uiWs.PropertyPopupSelectedIndex() == 0;
        if (anchorDropdown) {
            const Rect centeredOption = uiWs.PropertyPopupItemRect(6);
            if (centeredOption.w > 1.0f && centeredOption.h > 1.0f) {
                uiClick(centeredOption.center().x, centeredOption.center().y);
            }
        }
        check(anchorDropdown && !uiWs.PropertyPopupOpen(),
              "the HUD anchor control opens a seven-option dropdown with 居中 instead of cycling on click");
        const Rect widthRect = uiWs.SceneUiFieldRect(uiPanel, 4);
        if (widthRect.w > 1.0f) {
            uiClick(widthRect.center().x, widthRect.center().y);
            typeText("800", true);
        }
        const Rect backgroundRect = uiWs.SceneUiFieldRect(uiPanel, 11);
        if (backgroundRect.w > 1.0f) {
            uiClick(backgroundRect.center().x, backgroundRect.center().y);
            typeText("#11223380", true);
        }
        const int buttonRow = findRow(uiObjectId);
        if (buttonRow >= 0) {
            const Rect rowRect = uiWs.OutlinerRowRect(uiPanel, buttonRow);
            uiClick(rowRect.center().x, rowRect.center().y);
        }
        check(buttonRow >= 0 && uiWs.ActiveObjectId(uiPanel) == uiObjectId &&
                  uiWs.SceneUiFieldCount(uiPanel) == 11,
              "a widget inspector has no HUD fields and shows its own content fields");
        const Rect textRect = uiWs.SceneUiFieldRect(uiPanel, 7);
        if (textRect.w > 1.0f) {
            uiClick(textRect.center().x, textRect.center().y);
            typeText("开始游戏", true);
        }
        bool inspectorPanelOk = false;
        bool inspectorButtonOk = false;
        if (uiWs.SaveScene(uiPanel)) {
            SceneDocument savedDoc;
            if (savedDoc.LoadFromFile(uiScenePath)) {
                const SceneObject* savedPanel = savedDoc.FindObject(uiPanelId);
                const SceneObject* savedUiObject = savedDoc.FindObject(uiObjectId);
                inspectorPanelOk =
                    savedPanel && savedPanel->ui.has_value() && savedPanel->ui->hud &&
                    savedPanel->ui->hudAnchor == static_cast<int>(SceneUiHudAnchor::Center) &&
                    std::fabs(savedPanel->ui->panelSize.x - 800.0f) < 1e-3f &&
                    savedPanel->ui->backgroundColor.r == 0x11 &&
                    savedPanel->ui->backgroundColor.g == 0x22 &&
                    savedPanel->ui->backgroundColor.b == 0x33 &&
                    savedPanel->ui->backgroundColor.a == 0x80;
                inspectorButtonOk = savedUiObject && savedUiObject->ui.has_value() &&
                                    savedUiObject->ui->text == "开始游戏" &&
                                    savedUiObject->parentObjectId == uiPanelId;
            }
        }
        check(textRect.w > 1.0f && inspectorPanelOk,
              "panel HUD/background/size edits in the inspector are saved");
        check(textRect.w > 1.0f && inspectorButtonOk,
              "widget text edits in the inspector are saved and keep the panel parent");

        // "调试HUD" lives in the scene viewport context menu and toggles the
        // editor-only HUD drawing flag without touching scene data.
        const Rect panelRect = uiWs.PanelRect(uiPanel);
        const float menuX = panelRect.x + panelRect.w * 0.2f;
        const float menuY = panelRect.y + panelRect.h * 0.5f;
        const auto rightClick = [&](float x, float y) {
            UiInput down;
            down.time = uiNext();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDownRight = true;
            down.mousePressedRight = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = uiNext();
            up.mouseDownRight = false;
            up.mousePressedRight = false;
            up.mouseReleasedRight = true;
            (void)uiWs.Update(up);
        };
        const auto clickMenuLabel = [&](const char* label) {
            const int menuPanel = uiPanel;
            for (int item = 0; item < 16; ++item) {
                if (uiWs.ActionMenuLabelAt(item) == label) {
                    const Rect itemRect = uiWs.ActionMenuItemRect(item);
                    if (itemRect.w > 1.0f && itemRect.h > 1.0f) {
                        uiClick(itemRect.center().x, itemRect.center().y);
                        return true;
                    }
                }
            }
            (void)menuPanel;
            return false;
        };
        check(uiWs.SceneDebugHudEnabled(uiPanel), "debug HUD is enabled in the scene editor by default");
        rightClick(menuX, menuY);
        const bool menuOpened = uiWs.ActionMenuOpen();
        const bool disabled = clickMenuLabel("关闭调试HUD");
        check(menuOpened && disabled && !uiWs.SceneDebugHudEnabled(uiPanel),
              "the scene viewport context menu turns the debug HUD off");
        rightClick(menuX, menuY);
        const bool reenabled = clickMenuLabel("开启调试HUD");
        check(reenabled && uiWs.SceneDebugHudEnabled(uiPanel),
              "the scene viewport context menu turns the debug HUD back on");

        // Ctrl+Alt+N opens the object chooser. Its "UI" category lists a panel
        // and every widget; creating a button here must reuse the active panel.
        const auto uiMove = [&](float x, float y) {
            UiInput move;
            move.time = uiNext();
            move.mouseX = x;
            move.mouseY = y;
            (void)uiWs.Update(move);
        };
        uiMove(menuX, menuY);
        UiInput chooserChord;
        chooserChord.time = uiNext();
        chooserChord.mouseX = menuX;
        chooserChord.mouseY = menuY;
        chooserChord.ctrl = true;
        chooserChord.alt = true;
        chooserChord.keys = {GLFW_KEY_N};
        (void)uiWs.Update(chooserChord);
        const bool chooserReady = uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(5) == "UI";
        const Rect uiCategoryItem = uiWs.ActionMenuItemRect(5);
        if (uiCategoryItem.w > 1.0f) {
            uiMove(uiCategoryItem.center().x, uiCategoryItem.center().y);
        }
        const bool uiSubmenuReady =
            uiWs.ActionSubmenuOpen() && uiWs.ActionSubmenuLabelAt(0) == "面板" &&
            uiWs.ActionSubmenuLabelAt(1) == "图片" && uiWs.ActionSubmenuLabelAt(2) == "文本" &&
            uiWs.ActionSubmenuLabelAt(3) == "按钮" && uiWs.ActionSubmenuLabelAt(4) == "复选框" &&
            uiWs.ActionSubmenuLabelAt(5) == "滑动条" &&
            uiWs.ActionSubmenuLabelAt(6) == "输入框" &&
            uiWs.ActionSubmenuLabelAt(7).empty();
        if (uiSubmenuReady) {
            const Rect buttonChoice = uiWs.ActionSubmenuItemRect(3);
            uiClick(buttonChoice.center().x, buttonChoice.center().y);
        }
        const int hotkeyButtonId = uiWs.ActiveObjectId(uiPanel);
        check(chooserReady && uiSubmenuReady && hotkeyButtonId >= 0 &&
                  hotkeyButtonId != uiObjectId &&
                  uiWs.SceneObjectHasComponent(uiPanel, hotkeyButtonId,
                                               SceneComponentType::UIButton) &&
                  uiWs.SceneObjectParent(uiPanel, hotkeyButtonId) == uiPanelId &&
                  uiWs.SceneHistoryLabelAt(uiPanel, uiWs.SceneHistoryIndex(uiPanel)) ==
                      "添加UI 按钮",
              "Ctrl+Alt+N opens the UI category and creates a widget under the active panel");

        // Direct creation through the "UI" category.
        const int newPanelId = uiWs.AddUiObjectForPreview(uiPanel, SceneUiWidgetType::Panel);
        const int newButtonId = uiWs.AddUiObjectForPreview(uiPanel, SceneUiWidgetType::Button);
        check(newPanelId >= 0 && newButtonId >= 0 &&
                  uiWs.SceneObjectHasComponent(uiPanel, newPanelId,
                                               SceneComponentType::UIPanel) &&
                  uiWs.SceneObjectHasComponent(uiPanel, newButtonId,
                                               SceneComponentType::UIButton) &&
                  uiWs.SceneObjectParent(uiPanel, newButtonId) == newPanelId,
              "the UI category creates panels and widgets already parented to a panel");
    }
    {
        const Vec2 viewport{960.0f, 540.0f};
        UiWidgetCamera camera; // default eye (0,-10,0), looking +Y, Z up
        SceneDocument doc;
        const int panelId = doc.AddUiPanelObject(doc.RootCollection());
        SceneObject* panelObject = doc.FindObject(panelId);
        if (panelObject && panelObject->ui.has_value()) {
            panelObject->ui->hud = true;
            panelObject->ui->hudDesignSize = {1920.0f, 1080.0f};
            panelObject->ui->panelSize = {960.0f, 540.0f};
            panelObject->transform.position = {100.0f, 50.0f, 37.0f};
            panelObject->ui->backgroundColor = {10, 20, 30, 128};
        }
        std::string error;
        const int buttonId = doc.AddUiObject(doc.RootCollection(), SceneUiWidgetType::Button,
                                             panelId);
        const int inputId = doc.AddUiObject(doc.RootCollection(), SceneUiWidgetType::InputField,
                                            panelId);
        const int sliderId = doc.AddUiObject(doc.RootCollection(), SceneUiWidgetType::Slider,
                                             panelId);
        const int checkboxId = doc.AddUiObject(doc.RootCollection(), SceneUiWidgetType::Checkbox,
                                               panelId);
        SceneObject* buttonObject = doc.FindObject(buttonId);
        SceneObject* inputObject = doc.FindObject(inputId);
        SceneObject* sliderObject = doc.FindObject(sliderId);
        SceneObject* checkboxObject = doc.FindObject(checkboxId);
        if (buttonObject && inputObject && sliderObject && checkboxObject) {
            buttonObject->transform.position = {-260.0f, 100.0f, 99.0f};
            buttonObject->transform.rotation = {11.0f, 22.0f, 33.0f};
            inputObject->transform.position = {0.0f, 0.0f, 0.0f};
            inputObject->ui->multiline = true;
            inputObject->ui->maxLength = 8;
            sliderObject->transform.position = {260.0f, -100.0f, 0.0f};
            sliderObject->ui->minValue = 0.0f;
            sliderObject->ui->maxValue = 10.0f;
            sliderObject->ui->value = 0.0f;
            sliderObject->ui->step = 0.0f;
            checkboxObject->transform.position = {0.0f, 180.0f, 0.0f};
            checkboxObject->ui->checked = false;
        }
        UiWidgetSystem widgets;
        UiWidgetInput frame;
        widgets.Update(doc, viewport, camera, frame, 0.016f);
        // 1920x1080 design space fitted into 960x540 gives scale 0.5. The
        // default TopLeft anchor puts the panel at (50, -25) -> centre (290, 110).
        // The button at (-260, +100) lands at (160, 60) and rotates about Z by 33°.
        const float buttonAngle = 33.0f * 3.14159265358979323846f / 180.0f;
        const float buttonBoxW = (320.0f * std::fabs(std::cos(buttonAngle)) +
                                  88.0f * std::fabs(std::sin(buttonAngle))) * 0.5f;
        const float buttonBoxH = (320.0f * std::fabs(std::sin(buttonAngle)) +
                                  88.0f * std::fabs(std::cos(buttonAngle))) * 0.5f;
        Rect buttonRect;
        check(widgets.WidgetScreenRect(buttonId, buttonRect) &&
                  std::fabs(buttonRect.center().x - 160.0f) < 0.05f &&
                  std::fabs(buttonRect.center().y - 60.0f) < 0.05f &&
                  std::fabs(buttonRect.w - buttonBoxW) < 0.05f &&
                  std::fabs(buttonRect.h - buttonBoxH) < 0.05f,
              "HUD widgets use 2D X/Y relative to their top-left anchored panel and rotate around Z");
        check(std::fabs(widgets.LastHudScale(buttonId) - 0.5f) < 1e-4f &&
                  std::fabs(widgets.LastHudScale(panelId) - 0.5f) < 1e-4f,
              "a 1920x1080 HUD panel in a 960x540 viewport reports a 0.5 fit scale");
        Rect panelRect;
        check(widgets.WidgetScreenRect(panelId, panelRect) &&
                  std::fabs(panelRect.center().x - 290.0f) < 0.05f &&
                  std::fabs(panelRect.center().y - 110.0f) < 0.05f &&
                  std::fabs(panelRect.w - 480.0f) < 0.05f &&
                  std::fabs(panelRect.h - 270.0f) < 0.05f,
              "the HUD panel rectangle uses its top-left anchor, design size, fit scale and offset");
        if (SceneObject* centeredPanelObject = doc.FindObject(panelId);
            centeredPanelObject && centeredPanelObject->ui.has_value()) {
            centeredPanelObject->ui->hudAnchor = static_cast<int>(SceneUiHudAnchor::Center);
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            Rect centeredRect;
            const bool centeredOk = widgets.WidgetScreenRect(panelId, centeredRect) &&
                                    std::fabs(centeredRect.center().x - 530.0f) < 0.05f &&
                                    std::fabs(centeredRect.center().y - 245.0f) < 0.05f;
            centeredPanelObject->ui->hudAnchor = static_cast<int>(SceneUiHudAnchor::TopLeft);
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(centeredOk,
                  "the 居中 HUD anchor centres the panel in the viewport before applying its Transform offset");
        }

        if (buttonObject && inputObject && sliderObject && checkboxObject) {
            const auto clickAt = [&](float x, float y, UiWidgetInput& out, bool release) {
                out = UiWidgetInput{};
                out.mouseX = x;
                out.mouseY = y;
                out.mouseDown = !release;
                out.mousePressed = !release;
                out.mouseReleased = release;
            };
            clickAt(buttonRect.center().x, buttonRect.center().y, frame, false);
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(!widgets.WasClicked(buttonId), "a button press alone does not report a click");
            clickAt(buttonRect.center().x, buttonRect.center().y, frame, true);
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(widgets.WasClicked(buttonId), "releasing a pressed button reports WasClicked");
            frame = UiWidgetInput{};
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(!widgets.WasClicked(buttonId), "the button click pulse lasts one script tick");

            Rect inputRect;
            widgets.WidgetScreenRect(inputId, inputRect);
            clickAt(inputRect.center().x, inputRect.center().y, frame, false);
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            frame = UiWidgetInput{};
            frame.chars = {0x4F60, 0x597D, 0x41};
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(inputObject->ui->inputText == "你好A" &&
                      inputObject->ui->inputText.size() == 7,
                  "typing UTF-8 characters updates the focused input field text");
            frame = UiWidgetInput{};
            frame.keys = {GLFW_KEY_BACKSPACE};
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            frame = UiWidgetInput{};
            frame.keys = {GLFW_KEY_ENTER};
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            frame = UiWidgetInput{};
            frame.chars = {'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J'};
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            const std::string clipped = inputObject->ui->inputText;
            check(clipped == "你好\nBCDEF",
                  "multiline input accepts newline / characters and enforces maxLength");

            Rect sliderRect;
            widgets.WidgetScreenRect(sliderId, sliderRect);
            frame = UiWidgetInput{};
            frame.mouseX = sliderRect.right() - 4.0f;
            frame.mouseY = sliderRect.center().y;
            frame.mouseDown = true;
            frame.mousePressed = true;
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(sliderObject->ui->value > 9.0f && widgets.IsDragging(sliderId),
                  "pressing / dragging a slider maps the pointer onto its min..max range");
            frame = UiWidgetInput{};
            frame.mouseX = sliderRect.x + sliderRect.w * 0.5f;
            frame.mouseY = sliderRect.center().y;
            frame.mouseDown = true;
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(sliderObject->ui->value > 2.0f && sliderObject->ui->value < 8.0f,
                  "dragging the slider updates its value continuously");
            frame = UiWidgetInput{};
            frame.mouseX = sliderRect.x + sliderRect.w * 0.5f;
            frame.mouseY = sliderRect.center().y;
            frame.mouseReleased = true;
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(widgets.WasClicked(sliderId) && !widgets.IsDragging(sliderId),
                  "releasing a slider drag finishes the interaction and reports a click");

            Rect checkRect;
            widgets.WidgetScreenRect(checkboxId, checkRect);
            const bool before = checkboxObject->ui->checked;
            clickAt(checkRect.center().x, checkRect.center().y, frame, false);
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            clickAt(checkRect.center().x, checkRect.center().y, frame, true);
            widgets.Update(doc, viewport, camera, frame, 0.016f);
            check(checkboxObject->ui->checked != before && widgets.WasClicked(checkboxId),
                  "clicking a checkbox toggles checked and reports WasClicked");

            // Draw pass: one panel background bitmap + four widget bitmaps.
            frame = UiWidgetInput{};
            DrawList list;
            UiWidgetSystem drawWidgets;
            drawWidgets.Update(doc, viewport, camera, frame, 0.016f);
            drawWidgets.Draw(doc, viewport, camera, fonts, list, workRoot, false);
            bool anyOpaquePixel = false;
            for (const auto& image : list.Images()) {
                for (const Color& pixel : image.pixels) {
                    if (pixel.a > 0) {
                        anyOpaquePixel = true;
                        break;
                    }
                }
                if (anyOpaquePixel) break;
            }
            check(drawWidgets.LastDrawnPanelCount() == 1 &&
                      drawWidgets.LastDrawnWidgetCount() == 4 && anyOpaquePixel,
                  "HUD panels and widgets rasterise into textured quads with visible pixels");
            DrawList noHudList;
            drawWidgets.Draw(doc, viewport, camera, fonts, noHudList, workRoot, false,
                             {0.0f, 0.0f}, false);
            check(drawWidgets.LastDrawnPanelCount() == 0 &&
                      drawWidgets.LastDrawnWidgetCount() == 0 &&
                      noHudList.Images().empty(),
                  "drawHud=false skips HUD panels and their widgets");
            Rect hiddenRect;
            if (SceneObject* hiddenPanel = doc.FindObject(panelId)) {
                hiddenPanel->visible = false;
            }
            drawWidgets.Update(doc, viewport, camera, frame, 0.016f);
            check(!drawWidgets.WidgetScreenRect(buttonId, hiddenRect) &&
                      buttonObject->ui->visible,
                  "hiding the panel hides every widget below it from hit testing and drawing");
            if (SceneObject* hiddenPanel = doc.FindObject(panelId)) {
                hiddenPanel->visible = true;
            }

            // World-space panel: 1 design pixel = 0.01 world units. A 960x540
            // panel at the origin is 9.6 x 5.4 world units in the local XZ plane.
            SceneDocument worldDoc;
            const int worldPanelId = worldDoc.AddUiPanelObject(worldDoc.RootCollection());
            if (SceneObject* worldPanel = worldDoc.FindObject(worldPanelId)) {
                worldPanel->ui->panelSize = {960.0f, 540.0f};
                worldPanel->ui->cornerRadius = 0.0f;
                worldPanel->transform.position = {0.0f, 0.0f, 0.0f};
            }
            const int worldId = worldDoc.AddUiObject(worldDoc.RootCollection(),
                                                      SceneUiWidgetType::Button, worldPanelId);
            if (SceneObject* worldButton = worldDoc.FindObject(worldId)) {
                worldButton->transform.position = {0.0f, 0.0f, 0.0f};
                worldButton->transform.rotation = {40.0f, 50.0f, 60.0f};
            }
            UiWidgetSystem worldWidgets;
            frame = UiWidgetInput{};
            worldWidgets.Update(worldDoc, viewport, camera, frame, 0.016f);
            Rect worldRect;
            const bool worldOk = worldWidgets.WidgetScreenRect(worldId, worldRect);
            const float focal = 270.0f / camera.tanHalfFov;
            const float worldAngle = 60.0f * 3.14159265358979323846f / 180.0f;
            const float expectedW =
                (3.2f * std::fabs(std::cos(worldAngle)) +
                 0.88f * std::fabs(std::sin(worldAngle))) / 10.0f * focal;
            const float expectedH =
                (3.2f * std::fabs(std::sin(worldAngle)) +
                 0.88f * std::fabs(std::cos(worldAngle))) / 10.0f * focal;
            check(worldOk && std::fabs(worldRect.center().x - 480.0f) < 0.1f &&
                      std::fabs(worldRect.center().y - 270.0f) < 0.1f &&
                      std::fabs(worldRect.w - expectedW) < 0.2f &&
                      std::fabs(worldRect.h - expectedH) < 0.2f,
                  "world UI is laid out on its panel's XZ plane and honours the widget rotation");
            if (SceneObject* worldPanel = worldDoc.FindObject(worldPanelId)) {
                worldPanel->transform.rotation.z = 30.0f;
            }
            worldWidgets.Update(worldDoc, viewport, camera, frame, 0.016f);
            Rect rotatedRect;
            worldWidgets.WidgetScreenRect(worldId, rotatedRect);
            check(std::fabs(rotatedRect.w - worldRect.w) > 1.0f ||
                      std::fabs(rotatedRect.h - worldRect.h) > 1.0f,
                  "world UI honours its panel's Transform rotation");
            DrawList worldList;
            worldWidgets.Draw(worldDoc, viewport, camera, fonts, worldList, workRoot, false,
                              {0.0f, 0.0f}, false);
            check(worldWidgets.LastDrawnPanelCount() == 1 &&
                      worldWidgets.LastDrawnWidgetCount() == 1,
                  "drawHud=false still draws world-space panels and their widgets");
        }
    }
    {
        // InputField editing: caret placement, selection, clipboard and
        // persisted bounds; Slider value visibility.
        const Vec2 viewport{960.0f, 540.0f};
        UiWidgetCamera camera;
        SceneDocument doc;
        const int panelId = doc.AddUiPanelObject(doc.RootCollection());
        if (SceneObject* panelObject = doc.FindObject(panelId)) {
            panelObject->ui->hud = true;
            panelObject->ui->hudDesignSize = {960.0f, 540.0f};
            panelObject->ui->panelSize = {960.0f, 540.0f};
            panelObject->ui->backgroundColor = {10, 20, 30, 255};
        }
        const int inputId = doc.AddUiObject(doc.RootCollection(), SceneUiWidgetType::InputField,
                                            panelId);
        const int sliderId = doc.AddUiObject(doc.RootCollection(), SceneUiWidgetType::Slider,
                                             panelId);
        SceneObject* input = doc.FindObject(inputId);
        SceneObject* slider = doc.FindObject(sliderId);
        if (input != nullptr && slider != nullptr && input->ui.has_value() &&
            slider->ui.has_value()) {
            input->transform.position = {0.0f, 40.0f, 0.0f};
            input->ui->padding = 16.0f;
            input->ui->fontSize = 24.0f;
            input->ui->maxLength = 64;
            input->ui->inputText = "hello world";
            slider->transform.position = {0.0f, -150.0f, 0.0f};
            slider->ui->showValue = false;
            slider->ui->value = 5.0f;
            UiWidgetSystem widgets;
            const auto send = [&](UiWidgetInput next, float dt = 0.016f) {
                widgets.Update(doc, viewport, camera, next, dt, &fonts, workRoot);
            };
            send(UiWidgetInput{});
            Rect inputRect;
            check(widgets.WidgetScreenRect(inputId, inputRect) &&
                      std::fabs(inputRect.w - 420.0f) < 0.1f &&
                      std::fabs(inputRect.h - 72.0f) < 0.1f,
                  "InputField is laid out from its draggable text bounds");
            const auto click = [&](float x, float y, float dt = 0.016f) {
                UiWidgetInput press;
                press.mouseX = x;
                press.mouseY = y;
                press.mouseDown = true;
                press.mousePressed = true;
                send(press, dt);
                UiWidgetInput release;
                release.mouseX = x;
                release.mouseY = y;
                release.mouseReleased = true;
                send(release, dt);
            };
            const std::string savedClipboard = platform::GetClipboardUtf8();
            click(inputRect.x + 19.0f, inputRect.center().y);
            UiWidgetInput frame;
            frame.chars = {'>'};
            send(frame);
            check(input->ui->inputText == ">hello world",
                  "clicking an InputField places the caret at the clicked character");

            frame = UiWidgetInput{};
            frame.keys = {GLFW_KEY_A, GLFW_KEY_C};
            frame.ctrl = true;
            send(frame);
            check(platform::GetClipboardUtf8() == ">hello world",
                  "Ctrl+A then Ctrl+C copies all InputField text");
            frame = UiWidgetInput{};
            frame.keys = {GLFW_KEY_A, GLFW_KEY_X};
            frame.ctrl = true;
            send(frame);
            check(input->ui->inputText.empty(),
                  "Ctrl+X cuts the selected InputField text");
            frame = UiWidgetInput{};
            frame.keys = {GLFW_KEY_V};
            frame.ctrl = true;
            send(frame);
            check(input->ui->inputText == ">hello world",
                  "Ctrl+V pastes clipboard text into an InputField");
            frame = UiWidgetInput{};
            frame.keys = {GLFW_KEY_LEFT, GLFW_KEY_LEFT, GLFW_KEY_LEFT, GLFW_KEY_LEFT,
                          GLFW_KEY_LEFT};
            frame.shift = true;
            send(frame);
            frame = UiWidgetInput{};
            frame.chars = {'!'};
            send(frame);
            check(input->ui->inputText == ">hello !",
                  "Shift+Left extends the selection and typing replaces it");
            (void)platform::SetClipboardUtf8(savedClipboard);

            // Drag selection: press at the start and sweep to the right edge.
            input->ui->inputText = "drag me";
            send(UiWidgetInput{}, 1.0f);
            UiWidgetInput drag;
            drag.mouseX = inputRect.x + 19.0f;
            drag.mouseY = inputRect.center().y;
            drag.mouseDown = true;
            drag.mousePressed = true;
            send(drag);
            drag.mousePressed = false;
            drag.mouseX = inputRect.right() - 16.0f;
            send(drag);
            UiWidgetInput up;
            up.mouseX = drag.mouseX;
            up.mouseY = drag.mouseY;
            up.mouseReleased = true;
            send(up);
            frame = UiWidgetInput{};
            frame.chars = {'D'};
            send(frame);
            check(input->ui->inputText == "D",
                  "dragging across an InputField selects the swept text");

            // Double-click selects a word; triple-click selects everything.
            input->ui->inputText = "alpha beta";
            send(UiWidgetInput{}, 1.0f);
            click(inputRect.right() - 20.0f, inputRect.center().y, 0.02f);
            click(inputRect.right() - 20.0f, inputRect.center().y, 0.02f);
            frame = UiWidgetInput{};
            frame.chars = {'B'};
            send(frame);
            check(input->ui->inputText == "alpha B",
                  "double-clicking selects one word of an InputField");
            input->ui->inputText = "one two three";
            send(UiWidgetInput{}, 1.0f);
            click(inputRect.right() - 20.0f, inputRect.center().y, 0.02f);
            click(inputRect.right() - 20.0f, inputRect.center().y, 0.02f);
            click(inputRect.right() - 20.0f, inputRect.center().y, 0.02f);
            frame = UiWidgetInput{};
            frame.chars = {'Z'};
            send(frame);
            check(input->ui->inputText == "Z",
                  "triple-clicking selects all InputField text");

            // Multiline layout: clicking the first visual line must not jump
            // to the end of the whole text.
            input->ui->multiline = true;
            input->ui->textRectTopLeft = {-210.0f, 90.0f};
            input->ui->textRectBottomRight = {210.0f, -90.0f};
            input->ui->inputText = "one\ntwo";
            send(UiWidgetInput{}, 1.0f);
            Rect multilineRect;
            widgets.WidgetScreenRect(inputId, multilineRect);
            click(multilineRect.x + 19.0f, multilineRect.y + 26.0f);
            frame = UiWidgetInput{};
            frame.chars = {'1'};
            send(frame);
            check(input->ui->inputText == "1one\ntwo",
                  "clicking the first line of a multiline InputField edits that line");
            const std::string editInput = input->ui->inputText;
            frame = UiWidgetInput{};
            frame.keys = {GLFW_KEY_END};
            send(frame);
            frame = UiWidgetInput{};
            frame.chars = {'2'};
            send(frame);
            check(input->ui->inputText == "1one2\ntwo" &&
                      input->ui->inputText != editInput,
                  "End moves the InputField caret to the end of the current line");

            // Slider: the numeric readout can be hidden and survives saving.
            const auto sliderChecksum = [&](bool showValue) {
                slider->ui->showValue = showValue;
                DrawList list;
                UiWidgetSystem drawer;
                drawer.Update(doc, viewport, camera, UiWidgetInput{}, 0.016f, &fonts, workRoot);
                drawer.Draw(doc, viewport, camera, fonts, list, workRoot, false);
                uint64_t hash = 1469598103934665603ull;
                for (const auto& image : list.Images()) {
                    for (const Color& pixel : image.pixels) {
                        hash ^= (static_cast<uint64_t>(pixel.r) << 24) ^
                                (static_cast<uint64_t>(pixel.g) << 16) ^
                                (static_cast<uint64_t>(pixel.b) << 8) ^ pixel.a;
                        hash *= 1099511628211ull;
                    }
                }
                return hash;
            };
            const uint64_t withValue = sliderChecksum(true);
            const uint64_t withoutValue = sliderChecksum(false);
            check(withValue != withoutValue,
                  "Slider showValue toggles the top-right numeric readout");
            slider->ui->showValue = false;
            input->ui->textRectTopLeft = {-180.0f, 80.0f};
            input->ui->textRectBottomRight = {200.0f, -70.0f};
            SceneDocument loaded;
            const bool loadedOk = loaded.LoadFromJson(doc.ToJson());
            const SceneObject* savedInput = loadedOk ? loaded.FindObject(inputId) : nullptr;
            const SceneObject* savedSlider = loadedOk ? loaded.FindObject(sliderId) : nullptr;
            check(loadedOk && savedInput && savedInput->ui.has_value() &&
                      savedSlider && savedSlider->ui.has_value() &&
                      std::fabs(savedInput->ui->textRectTopLeft.x + 180.0f) < 1e-3f &&
                      std::fabs(savedInput->ui->textRectBottomRight.y + 70.0f) < 1e-3f &&
                      !savedSlider->ui->showValue,
                  "InputField bounds and Slider showValue survive a JSON save / load round trip");
        }
    }
