// Fly navigation and Unity Light component editing.
        {
            // ---------------------------------------------------------------
            // Blender-style fly navigation (Shift+`): pointer look, WASD/QE
            // travel along the facing direction, speed modifiers, confirm and
            // cancel. It only moves the observation camera.
            // ---------------------------------------------------------------
            ShortcutManager flyDefaults;
            KeyBinding parsedFly;
            check(flyDefaults.Display(ShortcutAction::SceneFlyNavigation) == "Shift+`" &&
                      ShortcutActionCategory(ShortcutAction::SceneFlyNavigation) ==
                          ShortcutCategory::Scene &&
                      std::string(ShortcutActionLabel(ShortcutAction::SceneFlyNavigation)) ==
                          "飞行导航" &&
                      ParseKeyBinding("Shift+`", parsedFly) &&
                      parsedFly.key == GLFW_KEY_GRAVE_ACCENT && parsedFly.shift &&
                      !parsedFly.ctrl && !parsedFly.alt,
                  "fly navigation defaults to Shift+` and is a customizable scene shortcut");

            EditorWorkspace flyWs(fonts, sceneProject);
            flyWs.SetViewport(1280.0f, 800.0f, 1.0f);
            flyWs.SetTheme(MakeTheme(true));
            const int flyPanel = flyWs.OpenSceneEditor(sceneProject / L"level.iscene");
            UiInput flyIdle;
            flyIdle.time = 60.0;
            flyIdle.mouseX = 640.0f;
            flyIdle.mouseY = 400.0f;
            (void)flyWs.Update(flyIdle);
            const int flyHistoryBefore = flyWs.SceneHistoryIndex(flyPanel);
            auto flyNear = [](float a, float b, float epsilon = 0.001f) {
                return std::fabs(a - b) < epsilon;
            };
            auto flyNearVec = [&](const Vec3& a, const Vec3& b, float epsilon = 0.001f) {
                return flyNear(a.x, b.x, epsilon) && flyNear(a.y, b.y, epsilon) &&
                       flyNear(a.z, b.z, epsilon);
            };
            auto flyForwardFrom = [](float yaw, float pitch) {
                const float cp = std::cos(pitch);
                return Vec3{-cp * std::sin(yaw), cp * std::cos(yaw), -std::sin(pitch)};
            };
            auto flyRightFrom = [](float yaw) {
                return Vec3{std::cos(yaw), std::sin(yaw), 0.0f};
            };
            auto flyScaled = [](const Vec3& v, float scale) {
                return Vec3{v.x * scale, v.y * scale, v.z * scale};
            };
            auto flyAdded = [](const Vec3& a, const Vec3& b) {
                return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
            };
            auto flySubtracted = [](const Vec3& a, const Vec3& b) {
                return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
            };
            auto flyEyeFrom = [&](float yaw, float pitch, const Vec3& target, float distance) {
                const float cp = std::cos(pitch);
                const Vec3 viewOffset{cp * std::sin(yaw), -cp * std::cos(yaw),
                                      std::sin(pitch)};
                return flyAdded(target, flyScaled(viewOffset, distance));
            };

            UiInput flyStart = flyIdle;
            flyStart.time = 60.1;
            flyStart.shift = true;
            flyStart.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyStart.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyStart);
            const bool flyStarted =
                flyWs.SceneFlyActive() && flyWs.SceneFlyActiveForPanel(flyPanel) &&
                !flyWs.SceneFlyActiveForPanel(flyPanel + 999) &&
                flyWs.ActivePanelId() == flyPanel && flyNear(flyWs.SceneFlySpeed(), 4.0f);
            check(flyStarted, "Shift+` over the 3D view starts fly navigation at the default speed");

            const float flyYaw0 = flyWs.SceneViewYaw(flyPanel);
            const float flyPitch0 = flyWs.SceneViewPitch(flyPanel);
            const float flyDistance0 = flyWs.SceneViewDistance(flyPanel);
            const Vec3 flyTarget0 = flyWs.SceneViewTarget(flyPanel);
            const Vec3 flyEye0 = flyEyeFrom(flyYaw0, flyPitch0, flyTarget0, flyDistance0);

            UiInput flyLook = flyIdle;
            flyLook.time = 60.2;
            flyLook.pointerDeltaX = 100.0f;
            flyLook.pointerDeltaY = 40.0f;
            (void)flyWs.Update(flyLook);
            const float flyYaw1 = flyWs.SceneViewYaw(flyPanel);
            const float flyPitch1 = flyWs.SceneViewPitch(flyPanel);
            const float flyDistance1 = flyWs.SceneViewDistance(flyPanel);
            const Vec3 flyTarget1 = flyWs.SceneViewTarget(flyPanel);
            const Vec3 flyEye1 = flyEyeFrom(flyYaw1, flyPitch1, flyTarget1, flyDistance1);
            check(flyNear(flyYaw1, flyYaw0 - 0.25f) && flyNear(flyPitch1, flyPitch0 + 0.10f) &&
                      flyNear(flyDistance1, flyDistance0) &&
                      flyNearVec(flyEye1, flyEye0) &&
                      !flyNearVec(flyTarget1, flyTarget0, 0.05f) &&
                      flyWs.SceneFlyActive(),
                  "fly navigation mouse look turns right for rightward motion, looks down for downward motion and rotates in place around the eye instead of orbiting a fixed pivot");

            const Vec3 flyForward = flyForwardFrom(flyYaw1, flyPitch1);
            const Vec3 flyRight = flyRightFrom(flyYaw1);
            const Vec3 flyUp{0.0f, 0.0f, 1.0f};
            double flyTime = 60.2;
            struct FlyDirectionCase {
                int key;
                Vec3 direction;
            };
            const FlyDirectionCase flyCases[] = {
                {GLFW_KEY_W, flyForward},   {GLFW_KEY_S, flyScaled(flyForward, -1.0f)},
                {GLFW_KEY_D, flyRight},     {GLFW_KEY_A, flyScaled(flyRight, -1.0f)},
                {GLFW_KEY_E, flyUp},        {GLFW_KEY_Q, flyScaled(flyUp, -1.0f)},
            };
            bool flyAxesOk = true;
            for (const FlyDirectionCase& testCase : flyCases) {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyStep = flyIdle;
                flyTime += 0.1;
                flyStep.time = flyTime;
                flyStep.keysHeld = {testCase.key};
                (void)flyWs.Update(flyStep);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                flyAxesOk = flyAxesOk &&
                            flyNearVec(moved, flyScaled(testCase.direction, 4.0f * 0.1f), 0.0005f);
            }
            check(flyAxesOk && flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw1) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyPitch1) &&
                      flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0),
                  "W/S move along the faced direction, A/D strafe left/right and E/Q rise/descend without changing yaw, pitch or orbit distance");

            {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyDiagonal = flyIdle;
                flyTime += 0.1;
                flyDiagonal.time = flyTime;
                flyDiagonal.keysHeld = {GLFW_KEY_W, GLFW_KEY_D};
                (void)flyWs.Update(flyDiagonal);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                const float invSqrt2 = 0.70710678f;
                const Vec3 expected =
                    flyScaled(flyAdded(flyForward, flyRight), invSqrt2 * 4.0f * 0.1f);
                check(flyNearVec(moved, expected, 0.0005f),
                      "diagonal fly movement is normalized so it is not faster than a single axis");
            }
            {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyBoost = flyIdle;
                flyTime += 0.1;
                flyBoost.time = flyTime;
                flyBoost.shift = true;
                flyBoost.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_W};
                (void)flyWs.Update(flyBoost);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                check(flyNearVec(moved, flyScaled(flyForward, 4.0f * 4.0f * 0.1f), 0.0005f),
                      "holding Shift boosts fly speed");
                const Vec3 beforeSlow = flyWs.SceneViewTarget(flyPanel);
                UiInput flySlow = flyIdle;
                flyTime += 0.1;
                flySlow.time = flyTime;
                flySlow.ctrl = true;
                flySlow.keysHeld = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_W};
                (void)flyWs.Update(flySlow);
                const Vec3 slowMoved = flySubtracted(flyWs.SceneViewTarget(flyPanel), beforeSlow);
                check(flyNearVec(slowMoved, flyScaled(flyForward, 4.0f * 0.2f * 0.1f), 0.0005f),
                      "holding Ctrl slows fly navigation down");
            }
            {
                const Vec3 beforeWheel = flyWs.SceneViewTarget(flyPanel);
                UiInput flyWheel = flyIdle;
                flyTime += 0.1;
                flyWheel.time = flyTime;
                flyWheel.scrollY = 1.0f;
                (void)flyWs.Update(flyWheel);
                const float spedUp = flyWs.SceneFlySpeed();
                const bool wheelOnlyChangedSpeed =
                    flyNear(spedUp, 4.8f) && flyNearVec(flyWs.SceneViewTarget(flyPanel), beforeWheel) &&
                    flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0);
                UiInput flySpeedyMove = flyIdle;
                flyTime += 0.1;
                flySpeedyMove.time = flyTime;
                flySpeedyMove.keysHeld = {GLFW_KEY_W};
                (void)flyWs.Update(flySpeedyMove);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), beforeWheel);
                check(wheelOnlyChangedSpeed &&
                          flyNearVec(moved, flyScaled(flyForward, spedUp * 0.1f), 0.0005f),
                      "the wheel adjusts fly speed instead of zooming, and the new speed drives movement");
            }
            check(!flyWs.SceneDirty(flyPanel) &&
                      flyWs.SceneHistoryIndex(flyPanel) == flyHistoryBefore,
                  "fly navigation only moves the observation camera and never dirties or edits the scene");

            UiInput flyCancel = flyIdle;
            flyTime += 0.1;
            flyCancel.time = flyTime;
            flyCancel.mousePressedRight = true;
            (void)flyWs.Update(flyCancel);
            check(!flyWs.SceneFlyActive() && !flyWs.ActionMenuOpen() &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw0) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyPitch0) &&
                      flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0) &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTarget0) &&
                      flyNear(flyWs.SceneFlySpeed(), 4.0f),
                  "right click cancels fly navigation, restores the original view and does not open the context menu");
            UiInput flyIgnored = flyIdle;
            flyTime += 0.1;
            flyIgnored.time = flyTime;
            flyIgnored.pointerDeltaX = 150.0f;
            flyIgnored.keysHeld = {GLFW_KEY_W};
            (void)flyWs.Update(flyIgnored);
            check(flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw0) &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTarget0),
                  "after fly navigation ends, pointer deltas and old movement keys no longer steer the camera");

            // Re-enter, fly with the keyboard, then confirm with the left mouse
            // button: the new view stays and the click is not a viewport pick.
            UiInput flyAgain = flyIdle;
            flyTime += 0.1;
            flyAgain.time = flyTime;
            flyAgain.shift = true;
            flyAgain.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyAgain.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyAgain);
            const bool flyAgainActive = flyWs.SceneFlyActive();
            const float flyNewYaw = flyWs.SceneViewYaw(flyPanel);
            const float flyNewPitch = flyWs.SceneViewPitch(flyPanel);
            const Vec3 flyNewForward = flyForwardFrom(flyNewYaw, flyNewPitch);
            UiInput flyTravel = flyIdle;
            flyTime += 0.1;
            flyTravel.time = flyTime;
            flyTravel.keysHeld = {GLFW_KEY_W};
            (void)flyWs.Update(flyTravel);
            const Vec3 flyTravelledTo = flyWs.SceneViewTarget(flyPanel);
            const bool flyTravelOk =
                flyNearVec(flySubtracted(flyTravelledTo, flyTarget0),
                           flyScaled(flyNewForward, 4.0f * 0.1f), 0.0005f);
            UiInput flyConfirm = flyIdle;
            flyTime += 0.1;
            flyConfirm.time = flyTime;
            flyConfirm.mouseDown = true;
            flyConfirm.mousePressed = true;
            (void)flyWs.Update(flyConfirm);
            check(flyAgainActive && flyTravelOk && !flyWs.SceneFlyActive() &&
                      !flyWs.SceneMarqueeActive() && !flyWs.ActionMenuOpen() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo) &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyNewYaw) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyNewPitch),
                  "left click confirms fly navigation, keeps the new view and does not start a viewport selection");

            // Re-enter and cancel with Escape, then confirm by pressing the
            // shortcut again after releasing it; auto-repeat must not exit.
            UiInput flyThird = flyIdle;
            flyTime += 0.1;
            flyThird.time = flyTime;
            flyThird.shift = true;
            flyThird.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyThird.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyThird);
            UiInput flyRepeat = flyThird;
            flyTime += 0.1;
            flyRepeat.time = flyTime;
            (void)flyWs.Update(flyRepeat);
            const bool flyStillActiveOnRepeat = flyWs.SceneFlyActive();
            UiInput flyEscape = flyIdle;
            flyTime += 0.1;
            flyEscape.time = flyTime;
            flyEscape.keys = {GLFW_KEY_ESCAPE};
            (void)flyWs.Update(flyEscape);
            check(flyStillActiveOnRepeat && !flyWs.SceneFlyActive() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo) &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyNewYaw),
                  "holding the fly shortcut down auto-repeats without exiting, and Escape cancels back to the confirmed view");

            UiInput flyRelease = flyIdle;
            flyTime += 0.1;
            flyRelease.time = flyTime;
            (void)flyWs.Update(flyRelease);
            UiInput flyFourth = flyIdle;
            flyTime += 0.1;
            flyFourth.time = flyTime;
            flyFourth.shift = true;
            flyFourth.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyFourth.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyFourth);
            const bool flyFourthActive = flyWs.SceneFlyActive();
            UiInput flyChordRepeat = flyFourth;
            flyTime += 0.1;
            flyChordRepeat.time = flyTime;
            (void)flyWs.Update(flyChordRepeat);
            const bool flyStillActiveOnChordRepeat = flyWs.SceneFlyActive();
            UiInput flyChordRelease = flyIdle;
            flyTime += 0.1;
            flyChordRelease.time = flyTime;
            (void)flyWs.Update(flyChordRelease);
            UiInput flyToggle = flyIdle;
            flyTime += 0.1;
            flyToggle.time = flyTime;
            flyToggle.shift = true;
            flyToggle.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyToggle.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyToggle);
            check(flyFourthActive && flyStillActiveOnChordRepeat && !flyWs.SceneFlyActive() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo),
                  "pressing Shift+` again after releasing it confirms fly navigation and keeps the new view");

            // The shortcut is scoped to the 3D view body, not the properties
            // column beside it or an unbound placeholder.
            const Rect flyPanelRect = flyWs.PanelRect(flyPanel);
            UiInput flyOverProperties = flyIdle;
            flyTime += 0.1;
            flyOverProperties.time = flyTime;
            flyOverProperties.mouseX = flyPanelRect.right() - 20.0f;
            flyOverProperties.mouseY = flyPanelRect.y + flyPanelRect.h * 0.6f;
            flyOverProperties.shift = true;
            flyOverProperties.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyOverProperties.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyOverProperties);
            const bool flyIgnoredOutside = !flyWs.SceneFlyActive();
            EditorWorkspace flyUnboundWs(fonts, sceneProject);
            flyUnboundWs.SetViewport(1280.0f, 800.0f, 1.0f);
            flyUnboundWs.SetTheme(MakeTheme(true));
            const int flyPlaceholderPanel = flyUnboundWs.OpenPanel(PanelType::SceneEditor);
            UiInput flyPlaceholder = flyIdle;
            flyPlaceholder.time = 70.1;
            flyPlaceholder.mouseX = 640.0f;
            flyPlaceholder.mouseY = 400.0f;
            flyPlaceholder.shift = true;
            flyPlaceholder.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyPlaceholder.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyUnboundWs.Update(flyPlaceholder);
            check(flyIgnoredOutside && !flyUnboundWs.SceneFlyActive() &&
                      flyUnboundWs.SceneViewTarget(flyPlaceholderPanel).y == 0.0f,
                  "fly navigation only starts over a bound scene's 3D view, not over the properties column or an unbound placeholder");
        }

        {
            // ---------------------------------------------------------------
            // Unity Light component: four light types, chooser, component
            // fields, live editing / validation and save round-trip.
            // ---------------------------------------------------------------
            const std::filesystem::path lightScene = sceneProject / L"lights.iscene";
            {
                std::ofstream out(lightScene, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            }
            EditorWorkspace ws(fonts, sceneProject);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(lightScene);
            UiInput idle;
            idle.time = 100.0;
            idle.mouseX = 640.0f;
            idle.mouseY = 400.0f;
            (void)ws.Update(idle);
            const Rect panelRect = ws.PanelRect(panel);
            auto advance = [&]() {
                idle.time += 0.05;
                return idle.time;
            };
            auto clickAt = [&](float x, float y, bool shift = false) {
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.shift = shift;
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
            auto hoverAt = [&](float x, float y) {
                UiInput hover;
                hover.time = advance();
                hover.mouseX = x;
                hover.mouseY = y;
                (void)ws.Update(hover);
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
            auto findRow = [&](const std::string& name) {
                for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                    if (ws.OutlinerRowName(panel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickRow = [&](const std::string& name) {
                const int row = findRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = ws.OutlinerRowRect(panel, row);
                clickAt(rowRect.x + rowRect.w * 0.45f, rowRect.center().y);
                return true;
            };
            // Scroll the properties panel until `field` lies inside its visible
            // content area, then click it.
            auto clickField = [&](ScenePropertyField field) {
                for (int attempt = 0; attempt < 48; ++attempt) {
                    const Rect prop = ws.ScenePropertiesRect(panel);
                    const Rect rect = ws.ScenePropertyFieldRect(panel, field);
                    if (rect.w <= 1.0f || rect.h <= 1.0f) {
                        return false;
                    }
                    if (rect.y >= prop.y + 34.0f && rect.bottom() <= prop.bottom() - 1.0f) {
                        clickAt(rect.center().x, rect.center().y);
                        return true;
                    }
                    UiInput scroll;
                    scroll.time = advance();
                    scroll.mouseX = prop.center().x;
                    scroll.mouseY = prop.center().y;
                    scroll.scrollY = rect.y < prop.y + 34.0f ? 1.0f : -1.0f;
                    (void)ws.Update(scroll);
                }
                return false;
            };
            auto setLightNumber = [&](ScenePropertyField field, const std::string& text) {
                if (!clickField(field) || !ws.ScenePropertyEditActive()) {
                    return false;
                }
                sendText(text);
                sendKeys({GLFW_KEY_ENTER});
                return !ws.ScenePropertyEditActive();
            };
            // Picks one entry of a real properties dropdown. If the dropdown
            // is already open on that field it clicks the option directly;
            // otherwise it first opens the dropdown by clicking the field.
            auto chooseOption = [&](ScenePropertyField field, int optionIndex) {
                if (!(ws.PropertyDropdownOpen() && ws.PropertyDropdownField() == field)) {
                    if (!clickField(field)) {
                        return false;
                    }
                }
                if (!ws.PropertyDropdownOpen() || ws.PropertyDropdownField() != field ||
                    optionIndex < 0 || optionIndex >= ws.PropertyPopupItemCount() ||
                    !ws.PropertyPopupItemEnabled(optionIndex)) {
                    return false;
                }
                const Rect item = ws.PropertyPopupItemRect(optionIndex);
                if (item.w <= 1.0f || item.h <= 1.0f) {
                    return false;
                }
                clickAt(item.center().x, item.center().y);
                return !ws.PropertyPopupOpen();
            };
            auto nearly = [](float a, float b, float epsilon = 0.001f) {
                return std::fabs(a - b) < epsilon;
            };
            auto rgb = [&](const Vec3& c) {
                return nearly(c.x, 1.0f) && nearly(c.y, 0.95686275f) &&
                       nearly(c.z, 0.83921570f);
            };

            const float viewportX = panelRect.x + panelRect.w * 0.3f;
            const float viewportY = panelRect.y + 260.0f;
            hoverAt(viewportX, viewportY);
            rightClickAt(viewportX, viewportY);
            check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "添加",
                  "the viewport context menu opens for adding lights");
            {
                const Rect addItem = ws.ActionMenuItemRect(0);
                hoverAt(addItem.center().x, addItem.center().y);
                check(ws.ActionSubmenuOpen() &&
                          ws.ActionSubmenuLabelAt(0) == "空物体" &&
                          ws.ActionSubmenuLabelAt(1) == "光源" &&
                          ws.ActionSubmenuLabelAt(2) == "形状" &&
                          ws.ActionSubmenuLabelAt(3) == "相机" &&
                          ws.ActionSubmenuLabelAt(4) == "平面" &&
                          ws.ActionSubmenuItemRect(0).w > 0.0f &&
                          ws.ActionSubmenuItemRect(1).w > 0.0f &&
                          ws.ActionSubmenuItemRect(3).w > 0.0f &&
                          ws.ActionSubmenuItemRect(4).w > 0.0f && !ws.ActionChildMenuOpen(),
                      "添加 opens the object chooser with 空物体, the 光源 / 形状 categories and the ungrouped 相机 on its first level");
                const Rect categoryItem = ws.ActionSubmenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionChildMenuOpen() &&
                          ws.ActionChildLabelAt(0) == "平行光" &&
                          ws.ActionChildLabelAt(1) == "点光源" &&
                          ws.ActionChildLabelAt(2) == "聚光灯" &&
                          ws.ActionChildLabelAt(3) == "区域光" &&
                          ws.ActionChildLabelAt(4).empty() &&
                          ws.ActionChildItemRect(0).x >= categoryItem.right() - 0.5f,
                      "hovering 光源 opens the second-level menu with Unity's four light types");
                const Rect sunItem = ws.ActionChildItemRect(0);
                clickAt(sunItem.center().x, sunItem.center().y);
            }
            const int sunId = ws.ActiveObjectId(panel);
            const SceneLight sunDefault = ws.SceneObjectLight(panel, sunId);
            check(sunId >= 0 && ws.SceneObjectCount(panel) == 1 &&
                      ws.SceneObjectName(panel, sunId) == "平行光" &&
                      findRow("平行光") == 1 && ws.OutlinerRowSelected(panel, 1) &&
                      ws.OutlinerRowActive(panel, 1) && ws.SceneObjectHasLight(panel, sunId) &&
                      ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*lights.iscene" &&
                      ws.SceneObjectParent(panel, sunId) == -1,
                  "choosing 平行光 creates a selected Directional Light object and marks the scene dirty");
            check(sunDefault.type == SceneLightType::Directional &&
                      rgb(sunDefault.color) && sunDefault.mode == SceneLightMode::Realtime &&
                      nearly(sunDefault.intensity, 0.5f) &&
                      nearly(sunDefault.indirectMultiplier, 1.0f) &&
                      nearly(sunDefault.range, 10.0f) && nearly(sunDefault.spotAngle, 30.0f) &&
                      nearly(sunDefault.innerSpotAngle, 21.80208f) &&
                      sunDefault.shadowType == SceneShadowType::SoftShadows &&
                      nearly(sunDefault.shadowStrength, 1.0f) &&
                      nearly(sunDefault.shadowBias, 0.05f) &&
                      nearly(sunDefault.shadowNormalBias, 0.4f) &&
                      nearly(sunDefault.shadowNearPlane, 0.2f),
                  "a new Directional light uses Unity's Light defaults (warm colour, intensity 0.5, soft shadows)");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_N}, true, false, true);
            int pointId = -1;
            {
                check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                          ws.ActionMenuLabelAt(1) == "光源" &&
                          ws.ActionMenuLabelAt(2) == "形状" &&
                          ws.ActionMenuLabelAt(3) == "相机" &&
                          ws.ActionMenuLabelAt(4) == "平面" && !ws.ActionSubmenuOpen(),
                      "Ctrl+Alt+N opens the object chooser with 空物体, 光源, 形状 and the ungrouped 相机");
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionSubmenuOpen() &&
                          ws.ActionSubmenuLabelAt(0) == "平行光" &&
                          ws.ActionSubmenuLabelAt(1) == "点光源" &&
                          ws.ActionSubmenuLabelAt(2) == "聚光灯" &&
                          ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty() && !ws.ActionChildMenuOpen(),
                      "the 光源 category shows its four light types in a second-level menu");
                const Rect item = ws.ActionSubmenuItemRect(1);
                clickAt(item.center().x, item.center().y);
                pointId = ws.ActiveObjectId(panel);
            }
            const SceneLight pointDefault = ws.SceneObjectLight(panel, pointId);
            check(pointId >= 0 && pointId != sunId &&
                      ws.SceneObjectName(panel, pointId) == "点光源" &&
                      pointDefault.type == SceneLightType::Point &&
                      nearly(pointDefault.intensity, 1.0f) && rgb(pointDefault.color) &&
                      nearly(pointDefault.range, 10.0f) &&
                      pointDefault.mode == SceneLightMode::Realtime,
                  "choosing 点光源 creates a Point light at intensity 1 and range 10");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_N}, true, false, true);
            int spotId = -1;
            {
                check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                          ws.ActionMenuLabelAt(1) == "光源" &&
                          ws.ActionMenuLabelAt(2) == "形状" &&
                          ws.ActionMenuLabelAt(3) == "相机" &&
                          ws.ActionMenuLabelAt(4) == "平面" && !ws.ActionSubmenuOpen(),
                      "Ctrl+Alt+N opens the first-level object chooser with 空物体, 光源, 形状 and 相机");
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                // The first level and its flyout must touch with no gap.
                const Rect primaryMenu = ws.ActionMenuRect();
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                const Rect flyout = ws.ActionSubmenuRect();
                const bool rightFlush = std::fabs(flyout.x - primaryMenu.right()) < 0.01f;
                const bool leftFlush = std::fabs(flyout.right() - primaryMenu.x) < 0.01f;
                check(ws.ActionSubmenuOpen() && flyout.w > 0.0f &&
                          (rightFlush || leftFlush),
                      "the second-level menu sits flush against the first-level dropdown with no gap");
                check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(0) == "平行光" &&
                          ws.ActionSubmenuLabelAt(1) == "点光源" &&
                          ws.ActionSubmenuLabelAt(2) == "聚光灯" &&
                          ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty() && !ws.ActionChildMenuOpen(),
                      "hovering 光源 opens the second-level menu with the four light types");
                const Rect item = ws.ActionSubmenuItemRect(2);
                clickAt(item.center().x, item.center().y);
                spotId = ws.ActiveObjectId(panel);
            }
            SceneLight spotDefault = ws.SceneObjectLight(panel, spotId);
            check(spotId >= 0 && ws.SceneObjectName(panel, spotId) == "聚光灯" &&
                      spotDefault.type == SceneLightType::Spot &&
                      nearly(spotDefault.spotAngle, 30.0f) &&
                      nearly(spotDefault.innerSpotAngle, 21.80208f),
                  "choosing 聚光灯 creates a Spot light with 30° outer / 21.8° inner angle");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_N}, true, false, true);
            int areaId = -1;
            {
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty(),
                      "Ctrl+Alt+N -> 光源 again offers the four light types");
                const Rect item = ws.ActionSubmenuItemRect(3);
                clickAt(item.center().x, item.center().y);
                areaId = ws.ActiveObjectId(panel);
            }
            SceneLight areaDefault = ws.SceneObjectLight(panel, areaId);
            check(areaId >= 0 && ws.SceneObjectName(panel, areaId) == "区域光" &&
                      areaDefault.type == SceneLightType::Area &&
                      areaDefault.mode == SceneLightMode::Baked &&
                      areaDefault.areaShape == SceneAreaLightShape::Rectangle &&
                      nearly(areaDefault.areaWidth, 1.0f) &&
                      nearly(areaDefault.areaHeight, 1.0f) &&
                      nearly(areaDefault.areaRadius, 1.0f) && nearly(areaDefault.intensity, 1.0f),
                  "choosing 区域光 creates a baked Rectangle Area light sized 1 x 1");
            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_A}, false, true, false);
            check(!ws.ActionMenuOpen() && ws.SceneObjectCount(panel) == 4 &&
                      ws.ActiveObjectId(panel) == areaId,
                  "Shift+A is no longer a shortcut: it opens no menu and leaves the scene untouched");
            check(ws.SceneObjectCount(panel) == 4 && ws.OutlinerRowCount(panel) == 5 &&
                      findRow("平行光") >= 0 && findRow("点光源") >= 0 &&
                      findRow("聚光灯") >= 0 && findRow("区域光") >= 0,
                  "all four lights live in the active collection and appear in the outliner");

            // ---- Light component fields of the Spot light ------------------
            check(clickRow("聚光灯") && ws.ActiveObjectId(panel) == spotId,
                  "selecting the spot light shows its Light component in properties");
            check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightType).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightColor).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightMode).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightIntensity).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightIndirectMultiplier).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightSpotAngle).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightInnerSpotAngle).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowType).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowStrength).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowBias).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowNormalBias).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowNearPlane).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightAreaShape).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty(),
                  "a Spot light shows Type/Color/Mode/Intensity/Indirect Multiplier/Range/Spot Angle/Inner Spot Angle and shadow fields, but no Area shape fields");
            {
                const Rect transformHeader = ws.SceneTransformHeaderRect(panel);
                check(transformHeader.w > 1.0f, "the Transform card header is exposed");
                clickAt(transformHeader.center().x, transformHeader.center().y);
                const Rect lightHeader = ws.SceneLightHeaderRect(panel);
                check(lightHeader.w > 1.0f &&
                          lightHeader.y < ws.ScenePropertiesRect(panel).bottom(),
                      "collapsing Transform moves the Light card up under 组件");
                clickAt(lightHeader.center().x, lightHeader.center().y);
                check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightType).empty() &&
                          ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightColor).empty(),
                      "clicking the Light header collapses all of its fields");
                clickAt(ws.SceneLightHeaderRect(panel).center().x,
                        ws.SceneLightHeaderRect(panel).center().y);
                check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightType).w > 1.0f,
                      "clicking the Light header again expands its fields");
            }

            // Real dropdowns: a click opens the list and never changes the
            // value by itself; the value changes only when an option is picked.
            check(clickField(ScenePropertyField::LightType) && ws.PropertyDropdownOpen() &&
                      ws.PropertyDropdownField() == ScenePropertyField::LightType &&
                      ws.PropertyPopupItemCount() == 4 &&
                      ws.PropertyPopupItemLabelAt(0) == "平行光" &&
                      ws.PropertyPopupItemLabelAt(1) == "点光源" &&
                      ws.PropertyPopupItemLabelAt(2) == "聚光灯" &&
                      ws.PropertyPopupItemLabelAt(3) == "区域光" &&
                      ws.PropertyPopupItemLabelAt(4).empty() &&
                      ws.PropertyPopupSelectedIndex() == 2 &&
                      ws.PropertyPopupItemRect(0).w > 0.0f &&
                      ws.PropertyPopupItemRect(3).w > 0.0f &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Spot,
                  "clicking Light.Type opens a localized dropdown listing all four Chinese light types, with 聚光灯 marked current and the value unchanged");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.PropertyPopupOpen() && !ws.PropertyDropdownOpen() &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Spot,
                  "Esc closes the Light.Type dropdown without changing the value");
            check(chooseOption(ScenePropertyField::LightType, 3),
                  "Area can be chosen directly from the Light.Type dropdown");
            SceneLight light = ws.SceneObjectLight(panel, spotId);
            check(light.type == SceneLightType::Area && light.mode == SceneLightMode::Baked &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightAreaShape).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightHeight).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty(),
                  "choosing Area from the dropdown fixes Mode to Baked and swaps spot fields for Rectangle area fields");
            check(clickField(ScenePropertyField::LightMode) && !ws.PropertyDropdownOpen() &&
                      !ws.PropertyPopupOpen(),
                  "the locked Area Mode field does not open a dropdown");
            check(ws.SceneObjectLight(panel, spotId).mode == SceneLightMode::Baked,
                  "Area lights keep Mode locked to Baked like Unity's Light Inspector");
            check(chooseOption(ScenePropertyField::LightType, 0),
                  "the Area light can switch directly back to Directional from the dropdown");
            light = ws.SceneObjectLight(panel, spotId);
            check(light.type == SceneLightType::Directional &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightSpotAngle).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).empty(),
                  "Directional lights hide Range, Spot Angle and area fields");
            check(chooseOption(ScenePropertyField::LightType, 1) &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Point,
                  "Point can be picked directly from the Light.Type dropdown");
            check(chooseOption(ScenePropertyField::LightType, 2) &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Spot,
                  "Spot can be picked directly from the Light.Type dropdown");
            check(chooseOption(ScenePropertyField::LightMode, 0) &&
                      ws.SceneObjectLight(panel, spotId).mode == SceneLightMode::Realtime,
                  "Mode can be picked directly from its dropdown (Baked -> Realtime)");

            // ---- Color: #RRGGBB editing, live apply and Esc restore --------
            check(clickField(ScenePropertyField::LightColor) &&
                      ws.ScenePropertyEditActive() &&
                      ws.ScenePropertyEditText() == "#FFF4D6",
                  "clicking the Color field edits its hex value (#FFF4D6 default)");
            sendText("#3366CC");
            sendKeys({GLFW_KEY_ENTER});
            light = ws.SceneObjectLight(panel, spotId);
            check(!ws.ScenePropertyEditActive() &&
                      nearly(light.color.x, 0x33 / 255.0f) &&
                      nearly(light.color.y, 0x66 / 255.0f) &&
                      nearly(light.color.z, 0xCC / 255.0f),
                  "typing #3366CC and pressing Enter recolours the light");
            check(clickField(ScenePropertyField::LightColor),
                  "the Color field can be edited again");
            sendText("#FF0000");
            check(nearly(ws.SceneObjectLight(panel, spotId).color.x, 1.0f) &&
                      nearly(ws.SceneObjectLight(panel, spotId).color.y, 0.0f),
                  "a valid colour applies live while typing");
            sendKeys({GLFW_KEY_ESCAPE});
            light = ws.SceneObjectLight(panel, spotId);
            check(!ws.ScenePropertyEditActive() && nearly(light.color.x, 0x33 / 255.0f) &&
                      nearly(light.color.y, 0x66 / 255.0f) &&
                      nearly(light.color.z, 0xCC / 255.0f),
                  "Esc cancels a colour edit and restores the previous colour");
            check(clickField(ScenePropertyField::LightColor),
                  "the Color field accepts another edit");
            sendText("#12");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.ScenePropertyEditActive() &&
                      nearly(ws.SceneObjectLight(panel, spotId).color.x, 0x33 / 255.0f),
                  "an incomplete hex colour is rejected and restores the previous colour");

            // ---- Numeric Light fields --------------------------------------
            check(setLightNumber(ScenePropertyField::LightIntensity, "2.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).intensity, 2.5f) &&
                      setLightNumber(ScenePropertyField::LightIndirectMultiplier, "1.8") &&
                      nearly(ws.SceneObjectLight(panel, spotId).indirectMultiplier, 1.8f) &&
                      setLightNumber(ScenePropertyField::LightRange, "12.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).range, 12.5f) &&
                      setLightNumber(ScenePropertyField::LightSpotAngle, "50") &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 50.0f) &&
                      setLightNumber(ScenePropertyField::LightInnerSpotAngle, "25") &&
                      nearly(ws.SceneObjectLight(panel, spotId).innerSpotAngle, 25.0f),
                  "Intensity / Indirect Multiplier / Range / Spot Angle / Inner Spot Angle are editable numeric fields");
            check(setLightNumber(ScenePropertyField::LightSpotAngle, "20") &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 20.0f) &&
                      nearly(ws.SceneObjectLight(panel, spotId).innerSpotAngle, 20.0f),
                  "lowering Spot Angle below Inner Spot Angle clamps the inner angle");
            check(setLightNumber(ScenePropertyField::LightInnerSpotAngle, "25") &&
                      nearly(ws.SceneObjectLight(panel, spotId).innerSpotAngle, 20.0f) &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 20.0f),
                  "an Inner Spot Angle larger than Spot Angle is rejected");
            check(setLightNumber(ScenePropertyField::LightSpotAngle, "200") &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 20.0f),
                  "a Spot Angle outside 1..179 is rejected");
            check(setLightNumber(ScenePropertyField::LightIntensity, "-1") &&
                      nearly(ws.SceneObjectLight(panel, spotId).intensity, 2.5f),
                  "a negative Intensity is rejected and restores the previous value");
            {
                const bool opened = clickField(ScenePropertyField::LightRange) &&
                                    ws.ScenePropertyEditActive();
                sendText("99");
                const bool live = nearly(ws.SceneObjectLight(panel, spotId).range, 99.0f);
                sendKeys({GLFW_KEY_ESCAPE});
                check(opened && live && !ws.ScenePropertyEditActive() &&
                          nearly(ws.SceneObjectLight(panel, spotId).range, 12.5f),
                      "Range applies live and Esc restores its previous value");
            }

            // ---- Shadow Type and realtime shadow fields --------------------
            check(clickField(ScenePropertyField::ShadowType) && ws.PropertyDropdownOpen() &&
                      ws.PropertyDropdownField() == ScenePropertyField::ShadowType &&
                      ws.PropertyPopupItemCount() == 3 &&
                      ws.PropertyPopupItemLabelAt(0) == "无阴影" &&
                      ws.PropertyPopupItemLabelAt(1) == "硬阴影" &&
                      ws.PropertyPopupItemLabelAt(2) == "软阴影" &&
                      ws.PropertyPopupSelectedIndex() == 2 &&
                      ws.SceneObjectLight(panel, spotId).shadowType ==
                          SceneShadowType::SoftShadows,
                  "Shadow Type opens a localized dropdown listing 无阴影 / 硬阴影 / 软阴影 with 软阴影 current");
            check(chooseOption(ScenePropertyField::ShadowType, 0) &&
                      ws.SceneObjectLight(panel, spotId).shadowType ==
                          SceneShadowType::NoShadows &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowStrength).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowBias).empty(),
                  "No Shadows hides Strength / Bias / Normal Bias / Near Plane");
            check(chooseOption(ScenePropertyField::ShadowType, 1) &&
                      ws.SceneObjectLight(panel, spotId).shadowType ==
                          SceneShadowType::HardShadows &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowStrength).w > 1.0f,
                  "choosing Hard Shadows from the dropdown reveals the shadow fields");
            check(setLightNumber(ScenePropertyField::ShadowStrength, "0.6") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowStrength, 0.6f) &&
                      setLightNumber(ScenePropertyField::ShadowBias, "0.25") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowBias, 0.25f) &&
                      setLightNumber(ScenePropertyField::ShadowNormalBias, "0.8") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowNormalBias, 0.8f) &&
                      setLightNumber(ScenePropertyField::ShadowNearPlane, "0.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowNearPlane, 0.5f),
                  "Shadow Strength / Bias / Normal Bias / Near Plane are editable numeric fields");
            check(setLightNumber(ScenePropertyField::ShadowStrength, "1.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowStrength, 0.6f) &&
                      setLightNumber(ScenePropertyField::ShadowBias, "2.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowBias, 0.25f) &&
                      setLightNumber(ScenePropertyField::ShadowNearPlane, "0.05") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowNearPlane, 0.5f),
                  "shadow values outside Strength 0..1 / Bias 0..2 / Near Plane 0.1..10 are rejected");

            // ---- Area light shape fields -----------------------------------
            check(clickRow("区域光") && ws.ActiveObjectId(panel) == areaId,
                  "the area light can be selected for shape editing");
            check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightAreaShape).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightHeight).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowType).empty(),
                  "an Area light exposes Shape + Width/Height (Rectangle), hides Radius and shadow fields");
            check(clickField(ScenePropertyField::LightAreaShape) && ws.PropertyDropdownOpen() &&
                      ws.PropertyDropdownField() == ScenePropertyField::LightAreaShape &&
                      ws.PropertyPopupItemCount() == 2 &&
                      ws.PropertyPopupItemLabelAt(0) == "矩形" &&
                      ws.PropertyPopupItemLabelAt(1) == "圆形" &&
                      ws.PropertyPopupSelectedIndex() == 0 &&
                      ws.SceneObjectLight(panel, areaId).areaShape ==
                          SceneAreaLightShape::Rectangle,
                  "Area Shape opens a localized dropdown listing 矩形 and 圆形 with 矩形 current");
            check(chooseOption(ScenePropertyField::LightAreaShape, 1) &&
                      ws.SceneObjectLight(panel, areaId).areaShape == SceneAreaLightShape::Disc &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightHeight).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).w > 1.0f,
                  "Shape Disc hides Width/Height and shows Radius");
            check(setLightNumber(ScenePropertyField::LightRadius, "1.75") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaRadius, 1.75f) &&
                      chooseOption(ScenePropertyField::LightAreaShape, 0) &&
                      ws.SceneObjectLight(panel, areaId).areaShape ==
                          SceneAreaLightShape::Rectangle &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty() &&
                      setLightNumber(ScenePropertyField::LightWidth, "3") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaWidth, 3.0f) &&
                      setLightNumber(ScenePropertyField::LightHeight, "2") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaHeight, 2.0f) &&
                      setLightNumber(ScenePropertyField::LightWidth, "0") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaWidth, 3.0f),
                  "Radius is editable for Disc; choosing Rectangle from the dropdown restores Width/Height, and zero width is rejected");
            check(clickField(ScenePropertyField::LightMode) && !ws.PropertyPopupOpen() &&
                      ws.SceneObjectLight(panel, areaId).mode == SceneLightMode::Baked,
                  "the Area light Mode stays locked to Baked");

            // ---- Save and reload the Light components ----------------------
            sendKeys({GLFW_KEY_S}, true, false, false);
            check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "lights.iscene",
                  "Ctrl+S saves the lights scene and clears the dirty marker");
            {
                std::ifstream saved(lightScene, std::ios::binary);
                std::string savedText((std::istreambuf_iterator<char>(saved)),
                                      std::istreambuf_iterator<char>());
                check(savedText.find("\"type\": \"Light\"") != std::string::npos &&
                          savedText.find("\"components\": [\n        \"Transform\",\n        \"Light\"\n      ]") !=
                              std::string::npos &&
                          savedText.find("\"type\": \"Directional\"") != std::string::npos &&
                          savedText.find("\"type\": \"Point\"") != std::string::npos &&
                          savedText.find("\"type\": \"Spot\"") != std::string::npos &&
                          savedText.find("\"type\": \"Area\"") != std::string::npos &&
                          savedText.find("\"shape\": \"Rectangle\"") != std::string::npos &&
                          savedText.find("\"mode\": \"Baked\"") != std::string::npos &&
                          savedText.find("\"radius\": 1.75") != std::string::npos,
                      "the .iscene JSON lists Transform + Light and Unity light property names for all four lights");
                SceneDocument reloaded;
                const bool loaded = reloaded.LoadFromFile(lightScene);
                auto loadLight = [&](const std::string& name, SceneLight& out) {
                    for (const SceneObject& object : reloaded.Objects()) {
                        if (object.name == name && object.light.has_value()) {
                            out = *object.light;
                            return true;
                        }
                    }
                    return false;
                };
                SceneLight rSun;
                SceneLight rPoint;
                SceneLight rSpot;
                SceneLight rArea;
                check(loaded && reloaded.Objects().size() == 4 &&
                          loadLight("平行光", rSun) && loadLight("点光源", rPoint) &&
                          loadLight("聚光灯", rSpot) && loadLight("区域光", rArea) &&
                          rSun.type == SceneLightType::Directional && rgb(rSun.color) &&
                          nearly(rSun.intensity, 0.5f) &&
                          rPoint.type == SceneLightType::Point && nearly(rPoint.range, 10.0f) &&
                          rSpot.type == SceneLightType::Spot && nearly(rSpot.intensity, 2.5f) &&
                          nearly(rSpot.indirectMultiplier, 1.8f) && nearly(rSpot.range, 12.5f) &&
                          nearly(rSpot.spotAngle, 20.0f) && nearly(rSpot.innerSpotAngle, 20.0f) &&
                          rSpot.mode == SceneLightMode::Realtime &&
                          nearly(rSpot.color.x, 0x33 / 255.0f) &&
                          nearly(rSpot.color.y, 0x66 / 255.0f) &&
                          nearly(rSpot.color.z, 0xCC / 255.0f) &&
                          rSpot.shadowType == SceneShadowType::HardShadows &&
                          nearly(rSpot.shadowStrength, 0.6f) && nearly(rSpot.shadowBias, 0.25f) &&
                          nearly(rSpot.shadowNormalBias, 0.8f) && nearly(rSpot.shadowNearPlane, 0.5f) &&
                          rArea.type == SceneLightType::Area && rArea.mode == SceneLightMode::Baked &&
                          rArea.areaShape == SceneAreaLightShape::Rectangle &&
                          nearly(rArea.areaWidth, 3.0f) && nearly(rArea.areaHeight, 2.0f) &&
                          nearly(rArea.areaRadius, 1.75f) && nearly(rArea.intensity, 1.0f),
                      "reloading the scene restores every edited Light property of all four light types");
                SceneClipboard lightClip;
                int areaDocumentId = -1;
                for (const SceneObject& object : reloaded.Objects()) {
                    if (object.name == "区域光") {
                        areaDocumentId = object.id;
                    }
                }
                reloaded.CopySelectionToClipboard({areaDocumentId}, lightClip);
                const std::vector<int> pasted = reloaded.PasteClipboard(lightClip, reloaded.RootCollection(), -1);
                const SceneObject* pastedObject =
                    pasted.size() == 1 ? reloaded.FindObject(pasted.front()) : nullptr;
                check(pastedObject && pastedObject->light.has_value() &&
                          pastedObject->light->type == SceneLightType::Area &&
                          nearly(pastedObject->light->areaWidth, 3.0f) &&
                          nearly(pastedObject->light->areaHeight, 2.0f) &&
                          reloaded.Objects().size() == 5,
                      "copy/paste duplicates a light together with its Transform + Light component");
            }
        }
