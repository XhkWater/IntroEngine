// UI components: data / serialization, visibility inheritance, HUD conversion,
// 3D billboard projection, and every interactive control.
    {
        SceneDocument doc;
        const int id = doc.AddEmptyObject(doc.RootCollection());
        std::string error;
        const bool added = doc.AddComponent(id, SceneComponentType::UIButton, error);
        SceneObject* object = doc.FindObject(id);
        check(added && object && object->ui.has_value() &&
                  object->ui->type == SceneUiWidgetType::Button &&
                  doc.HasComponent(id, SceneComponentType::UIButton) &&
                  !doc.HasComponent(id, SceneComponentType::UIText) &&
                  object->ui->text == "按钮" && object->ui->cornerRadius > 0.0f,
              "adding a UI button creates the default UI component in canonical order");
        check(!doc.AddComponent(id, SceneComponentType::UIText, error) &&
                  doc.ComponentCount(id) == 2,
              "one object owns at most one UI component");
        if (object && object->ui.has_value()) {
            SceneUiElement& ui = *object->ui;
            ui.hud = true;
            ui.hudDesignSize = {1600.0f, 900.0f};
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
        SceneDocument twin;
        const bool loaded = twin.LoadFromJson(doc.ToJson());
        const SceneObject* saved = loaded ? twin.Objects().empty() ? nullptr : &twin.Objects().front()
                                          : nullptr;
        check(loaded && saved && saved->ui.has_value() &&
                  saved->ui->type == SceneUiWidgetType::Button && saved->ui->hud &&
                  std::fabs(saved->ui->hudDesignSize.x - 1600.0f) < 1e-3f &&
                  std::fabs(saved->ui->hudDesignSize.y - 900.0f) < 1e-3f &&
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
              "all UI parameters survive a JSON save / load round trip");

        const int child = doc.AddEmptyObject(doc.RootCollection());
        if (SceneObject* parent = doc.FindObject(id)) parent->visible = false;
        doc.MoveObjectToObject(child, id);
        check(!doc.IsObjectEffectivelyVisible(id) && !doc.IsObjectEffectivelyVisible(child),
              "hiding an object hides its whole subtree from rendering and picking");
        if (SceneObject* parent = doc.FindObject(id)) parent->visible = true;
        check(doc.IsObjectEffectivelyVisible(child),
              "showing the parent restores visibility of its children");

        error.clear();
        check(doc.RemoveComponent(id, SceneComponentType::UIButton, error) &&
                  !doc.FindObject(id)->ui.has_value() &&
                  doc.RemoveComponent(id, SceneComponentType::UIText, error) == false,
              "UI components can be removed and a mismatched UI type is rejected");
    }
    {
        const std::filesystem::path uiScenePath = workRoot / L"ui-inspector.iscene";
        SceneDocument uiDoc;
        const int uiObjectId = uiDoc.AddEmptyObject(uiDoc.RootCollection());
        std::string uiError;
        (void)uiDoc.AddComponent(uiObjectId, SceneComponentType::UIButton, uiError);
        if (SceneObject* uiObject = uiDoc.FindObject(uiObjectId)) {
            uiObject->name = "开始按钮";
            uiObject->ui->text = "旧文本";
            uiObject->transform.position = {0.0f, 0.0f, 0.0f};
        }
        {
            std::ofstream out(uiScenePath, std::ios::binary | std::ios::trunc);
            out << uiDoc.ToJson();
        }
        EditorWorkspace uiWs(fonts, workRoot);
        uiWs.SetViewport(1280.0f, 1500.0f, 1.0f);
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
        int objectRow = -1;
        for (int row = 0; row < uiWs.OutlinerRowCount(uiPanel); ++row) {
            if (!uiWs.OutlinerRowIsCollection(uiPanel, row) &&
                uiWs.OutlinerRowId(uiPanel, row) == uiObjectId) {
                objectRow = row;
            }
        }
        if (objectRow >= 0) {
            const Rect rowRect = uiWs.OutlinerRowRect(uiPanel, objectRow);
            uiClick(rowRect.center().x, rowRect.center().y);
        }
        check(objectRow >= 0 && uiWs.ActiveObjectId(uiPanel) == uiObjectId &&
                  uiWs.SceneUiFieldCount(uiPanel) >= 10,
              "selecting a UI object shows its UI component card in the properties panel");
        const Rect eyeRect = uiWs.SceneObjectVisibilityRect(uiPanel);
        if (eyeRect.w > 1.0f) uiClick(eyeRect.center().x, eyeRect.center().y);
        const bool hiddenByEye = eyeRect.w > 1.0f && !uiWs.SceneObjectVisible(uiPanel, uiObjectId);
        check(hiddenByEye, "the eye button hides the active object");
        const Rect eyeRectAgain = uiWs.SceneObjectVisibilityRect(uiPanel);
        if (eyeRectAgain.w > 1.0f) uiClick(eyeRectAgain.center().x, eyeRectAgain.center().y);
        check(eyeRect.w > 1.0f && uiWs.SceneObjectVisible(uiPanel, uiObjectId),
              "clicking the eye button again shows the object");
        const Rect hudRect = uiWs.SceneUiFieldRect(uiPanel, 1);
        if (hudRect.w > 1.0f) uiClick(hudRect.center().x, hudRect.center().y);
        check(hudRect.w > 1.0f && uiWs.SceneUiFieldCount(uiPanel) >= 12 &&
                  uiWs.SceneUiFieldRect(uiPanel, 2).w > 1.0f,
              "toggling HUD mode in the UI inspector reveals the design-resolution fields");
        const Rect textRect = uiWs.SceneUiFieldRect(uiPanel, 5);
        if (textRect.w > 1.0f) {
            uiClick(textRect.center().x, textRect.center().y);
            UiInput typing;
            typing.time = uiNext();
            typing.mouseX = idle.mouseX;
            typing.mouseY = idle.mouseY;
            typing.chars = {0x5F00, 0x59CB, 0x6E38, 0x620F};
            (void)uiWs.Update(typing);
            UiInput enter;
            enter.time = uiNext();
            enter.mouseX = idle.mouseX;
            enter.mouseY = idle.mouseY;
            enter.keys = {GLFW_KEY_ENTER};
            (void)uiWs.Update(enter);
        }
        bool inspectorSaved = false;
        if (uiWs.SaveScene(uiPanel)) {
            SceneDocument savedDoc;
            if (savedDoc.LoadFromFile(uiScenePath)) {
                const SceneObject* savedUiObject = savedDoc.FindObject(uiObjectId);
                inspectorSaved = savedUiObject && savedUiObject->ui.has_value() &&
                                 savedUiObject->ui->hud &&
                                 savedUiObject->ui->text == "开始游戏";
            }
        }
        check(textRect.w > 1.0f && inspectorSaved,
              "UI text edits and HUD toggles in the inspector are saved to the scene");
    }
    {
        const Vec2 viewport{960.0f, 540.0f};
        UiWidgetCamera camera; // default eye (0,-10,0), looking +Y, Z up
        SceneDocument doc;
        const int buttonId = doc.AddEmptyObject(doc.RootCollection());
        const int inputId = doc.AddEmptyObject(doc.RootCollection());
        const int sliderId = doc.AddEmptyObject(doc.RootCollection());
        const int checkboxId = doc.AddEmptyObject(doc.RootCollection());
        std::string error;
        (void)doc.AddComponent(buttonId, SceneComponentType::UIButton, error);
        (void)doc.AddComponent(inputId, SceneComponentType::UIInputField, error);
        (void)doc.AddComponent(sliderId, SceneComponentType::UISlider, error);
        (void)doc.AddComponent(checkboxId, SceneComponentType::UICheckbox, error);
        SceneObject* buttonObject = doc.FindObject(buttonId);
        SceneObject* inputObject = doc.FindObject(inputId);
        SceneObject* sliderObject = doc.FindObject(sliderId);
        SceneObject* checkboxObject = doc.FindObject(checkboxId);
        if (buttonObject && inputObject && sliderObject && checkboxObject) {
            buttonObject->ui->hud = true;
            buttonObject->ui->hudDesignSize = {1920.0f, 1080.0f};
            buttonObject->transform.position = {-260.0f, 100.0f, 99.0f};
            buttonObject->transform.rotation = {11.0f, 22.0f, 33.0f};
            inputObject->ui->hud = true;
            inputObject->ui->hudDesignSize = {1920.0f, 1080.0f};
            inputObject->transform.position = {0.0f, 0.0f, 0.0f};
            inputObject->ui->multiline = true;
            inputObject->ui->maxLength = 8;
            sliderObject->ui->hud = true;
            sliderObject->ui->hudDesignSize = {1920.0f, 1080.0f};
            sliderObject->transform.position = {260.0f, -100.0f, 0.0f};
            sliderObject->ui->minValue = 0.0f;
            sliderObject->ui->maxValue = 10.0f;
            sliderObject->ui->value = 0.0f;
            sliderObject->ui->step = 0.0f;
            checkboxObject->ui->hud = true;
            checkboxObject->ui->hudDesignSize = {1920.0f, 1080.0f};
            checkboxObject->transform.position = {0.0f, 180.0f, 0.0f};
            checkboxObject->ui->checked = false;
        }
        UiWidgetSystem widgets;
        UiWidgetInput frame;
        widgets.Update(doc, viewport, camera, frame, 0.016f);
        Rect buttonRect;
        check(widgets.WidgetScreenRect(buttonId, buttonRect) &&
                  std::fabs(buttonRect.center().x - (480.0f - 130.0f)) < 0.05f &&
                  std::fabs(buttonRect.center().y - (270.0f - 50.0f)) < 0.05f &&
                  std::fabs(buttonRect.w - 160.0f) < 0.05f &&
                  std::fabs(buttonRect.h - 44.0f) < 0.05f,
              "HUD uniform fit uses the design resolution and ignores rotation and Z");
        check(std::fabs(widgets.LastHudScale(buttonId) - 0.5f) < 1e-4f,
              "1920x1080 HUD in a 960x540 viewport reports a 0.5 fit scale");

        if (buttonObject && inputObject && sliderObject && checkboxObject) {
            const auto clickAt = [&](float x, float y, UiWidgetInput& out, bool release) {
                out = UiWidgetInput{};
                out.mouseX = x;
                out.mouseY = y;
                out.mouseDown = !release;
                out.mousePressed = !release;
                out.mouseReleased = release;
            };
            // Button press + release on the same widget fires exactly one pulse.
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

            // World-space billboard geometry: a default button is 3.2 x 0.88
            // world units in the local XZ plane and faces the default front view.
            SceneDocument worldDoc;
            const int worldId = worldDoc.AddEmptyObject(worldDoc.RootCollection());
            (void)worldDoc.AddComponent(worldId, SceneComponentType::UIButton, error);
            if (SceneObject* worldButton = worldDoc.FindObject(worldId)) {
                worldButton->transform.position = {0.0f, 0.0f, 0.0f};
            }
            UiWidgetSystem worldWidgets;
            frame = UiWidgetInput{};
            worldWidgets.Update(worldDoc, viewport, camera, frame, 0.016f);
            Rect worldRect;
            const bool worldOk = worldWidgets.WidgetScreenRect(worldId, worldRect);
            const float focal = 270.0f / camera.tanHalfFov;
            const float expectedW = 3.2f / 10.0f * focal;
            const float expectedH = 0.88f / 10.0f * focal;
            check(worldOk && std::fabs(worldRect.center().x - 480.0f) < 0.1f &&
                      std::fabs(worldRect.center().y - 270.0f) < 0.1f &&
                      std::fabs(worldRect.w - expectedW) < 0.2f &&
                      std::fabs(worldRect.h - expectedH) < 0.2f,
                  "world UI is a perspective-projected XZ billboard facing the default front camera");
            if (SceneObject* worldButton = worldDoc.FindObject(worldId)) {
                worldButton->transform.rotation.z = 30.0f;
            }
            worldWidgets.Update(worldDoc, viewport, camera, frame, 0.016f);
            Rect rotatedRect;
            worldWidgets.WidgetScreenRect(worldId, rotatedRect);
            check(std::fabs(rotatedRect.w - worldRect.w) > 1.0f ||
                      std::fabs(rotatedRect.h - worldRect.h) > 1.0f,
                  "world UI honours Transform rotation instead of billboarding to the camera");

            // Draw pass produces a textured quad and a non-empty widget bitmap.
            DrawList list;
            UiWidgetSystem drawWidgets;
            drawWidgets.Update(doc, viewport, camera, frame, 0.016f);
            drawWidgets.Draw(doc, viewport, camera, fonts, list, workRoot, false);
            bool anyOpaquePixel = false;
            if (!list.Images().empty()) {
                for (const Color& pixel : list.Images().front().pixels) {
                    if (pixel.a > 0) {
                        anyOpaquePixel = true;
                        break;
                    }
                }
            }
            check(drawWidgets.LastDrawnWidgetCount() == 4 && !list.Images().empty() &&
                      anyOpaquePixel && !list.Vertices().empty(),
                  "HUD widgets rasterise into textured quads with visible pixels");
            Rect hiddenRect;
            if (SceneObject* hiddenButton = doc.FindObject(buttonId)) {
                hiddenButton->visible = false;
            }
            drawWidgets.Update(doc, viewport, camera, frame, 0.016f);
            check(!drawWidgets.WidgetScreenRect(buttonId, hiddenRect) &&
                      buttonObject->ui->visible,
                  "hidden UI objects are skipped by hit testing and drawing");
        }
    }
