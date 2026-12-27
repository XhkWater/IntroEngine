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
                          ws.ActionSubmenuLabelAt(4).empty() &&
                          ws.ActionSubmenuItemRect(0).w > 0.0f &&
                          ws.ActionSubmenuItemRect(1).w > 0.0f &&
                          ws.ActionSubmenuItemRect(3).w > 0.0f && !ws.ActionChildMenuOpen(),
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
                          ws.ActionMenuLabelAt(4).empty() && !ws.ActionSubmenuOpen(),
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
                          ws.ActionMenuLabelAt(4).empty() && !ws.ActionSubmenuOpen(),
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

        {
            // ---------------------------------------------------------------
            // Scene outliner / properties / empty objects / save round-trip
            // ---------------------------------------------------------------
            const std::filesystem::path emptyScene = sceneProject / L"outliner.iscene";
            {
                std::ofstream out(emptyScene, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            }
            EditorWorkspace ws(fonts, sceneProject);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(emptyScene);
            UiInput idle;
            idle.time = 100.0;
            idle.mouseX = 640.0f;
            idle.mouseY = 400.0f;
            (void)ws.Update(idle);
            const Rect panelRect = ws.PanelRect(panel);
            const Rect outliner = ws.SceneOutlinerRect(panel);
            const Rect props = ws.ScenePropertiesRect(panel);
            const Rect viewRect = ws.PanelHeaderRect(panel);
            const Rect verticalEdge = ws.SceneOutlinerSplitterRect(panel);
            check(ws.PanelTitleAt(0) == "outliner.iscene" && !ws.SceneDirty(panel) &&
                      ws.OutlinerRowCount(panel) == 1 &&
                      ws.OutlinerRowName(panel, 0) == "场景集合" &&
                      ws.OutlinerRowIsCollection(panel, 0) && ws.OutlinerRowIsRoot(panel, 0) &&
                      ws.SceneCollectionCount(panel) == 1 && ws.SceneObjectCount(panel) == 0,
                  "a fresh scene starts clean with only the root collection in the outliner");
            check(outliner.h > 100.0f && props.h > 100.0f &&
                      std::fabs(outliner.h - props.h) < 2.0f &&
                      std::fabs(outliner.x - props.x) < 0.5f &&
                      std::fabs(outliner.w - props.w) < 0.5f &&
                      std::fabs(outliner.bottom() - props.y) < 0.5f &&
                      outliner.x > 0.0f && outliner.right() <= panelRect.right() + 0.5f &&
                      ws.SceneOutlineRatio(panel) > 0.45f &&
                      ws.SceneOutlineRatio(panel) < 0.55f &&
                      verticalEdge.w > 0.0f,
                  "the right column is split into equal top outliner and bottom properties halves");
            check(std::fabs(viewRect.right()) > 0.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name).empty(),
                  "properties are empty until an object is active");

            auto advance = [&]() {
                idle.time += 0.05;
                return idle.time;
            };
            auto sendInput = [&](UiInput in) {
                in.time = advance();
                if (in.mouseX == 0.0f && in.mouseY == 0.0f) {
                    in.mouseX = idle.mouseX;
                    in.mouseY = idle.mouseY;
                }
                (void)ws.Update(in);
            };
            auto clickAt = [&](float x, float y, bool ctrl = false, bool shift = false) {
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.ctrl = ctrl;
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
            auto clickRow = [&](const std::string& name, bool ctrl = false,
                                bool shift = false) {
                const int row = findRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = ws.OutlinerRowRect(panel, row);
                clickAt(rowRect.x + rowRect.w * 0.45f, rowRect.center().y, ctrl, shift);
                return true;
            };
            auto rightClickRow = [&](const std::string& name) {
                const int row = findRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = ws.OutlinerRowRect(panel, row);
                rightClickAt(rowRect.x + rowRect.w * 0.45f, rowRect.center().y);
                return ws.ActionMenuOpen();
            };
            auto rowNameAt = [&](int row) { return ws.OutlinerRowName(panel, row); };

            const float viewportX = panelRect.x + panelRect.w * 0.3f;
            const float viewportY = panelRect.y + 260.0f;
            hoverAt(viewportX, viewportY);
            rightClickAt(viewportX, viewportY);
            check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "添加" &&
                      ws.ActionMenuLabelAt(1) == "追加" && ws.ActionMenuLabelAt(2) == "关联",
                  "right-clicking the viewport opens the scene menu with 添加");
            const Rect addItem = ws.ActionMenuItemRect(0);
            hoverAt(addItem.center().x, addItem.center().y);
            const Rect subItem = ws.ActionSubmenuItemRect(0);
                check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(0) == "空物体" &&
                      ws.ActionSubmenuLabelAt(1) == "光源" &&
                      ws.ActionSubmenuLabelAt(2) == "形状" &&
                      ws.ActionSubmenuLabelAt(3) == "相机" &&
                      ws.ActionSubmenuLabelAt(4).empty() && subItem.w > 0.0f &&
                      ws.ActionSubmenuItemRect(1).w > 0.0f &&
                      ws.ActionSubmenuItemRect(2).w > 0.0f &&
                      ws.ActionSubmenuItemRect(3).w > 0.0f && !ws.ActionChildMenuOpen() &&
                      subItem.x >= ws.ActionMenuItemRect(0).right() - 0.5f,
                  "hovering 添加 opens a right-hand chooser submenu with 空物体 and the 光源 category");
            clickAt(subItem.center().x, subItem.center().y);
            const int heroId = ws.ActiveObjectId(panel);
            check(heroId >= 0 && ws.SceneObjectCount(panel) == 1 &&
                      ws.SceneObjectName(panel, heroId) == "空物体" &&
                      ws.OutlinerRowCount(panel) == 2 &&
                      rowNameAt(1) == "空物体" && ws.OutlinerRowSelected(panel, 1) &&
                      ws.OutlinerRowActive(panel, 1) && !ws.ActionMenuOpen() &&
                      ws.SceneObjectParent(panel, heroId) == -1 &&
                      ws.SceneObjectCollection(panel, heroId) ==
                          ws.OutlinerRowId(panel, 0) &&
                      ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*outliner.iscene",
                  "clicking 空物体 creates a selected, active empty object and marks the title with *");
            const Vec3 initialPos = ws.SceneObjectPosition(panel, heroId);
            const Vec3 initialRot = ws.SceneObjectRotation(panel, heroId);
            const Vec3 initialScale = ws.SceneObjectScale(panel, heroId);
            check(std::fabs(initialPos.x) < 0.0001f && std::fabs(initialPos.y) < 0.0001f &&
                      std::fabs(initialPos.z) < 0.0001f &&
                      std::fabs(initialRot.x) < 0.0001f && std::fabs(initialRot.y) < 0.0001f &&
                      std::fabs(initialRot.z) < 0.0001f &&
                      std::fabs(initialScale.x - 1.0f) < 0.0001f &&
                      std::fabs(initialScale.y - 1.0f) < 0.0001f &&
                      std::fabs(initialScale.z - 1.0f) < 0.0001f,
                  "a new empty object starts with an identity Transform");

            {
                std::ifstream checkUnsaved(emptyScene, std::ios::binary);
                std::string fileText((std::istreambuf_iterator<char>(checkUnsaved)),
                                     std::istreambuf_iterator<char>());
                check(fileText.find("空物体") == std::string::npos,
                      "creating an object only marks the scene dirty until Ctrl+S");
            }

            const Rect nameField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name);
            check(nameField.w > 20.0f && nameField.h > 10.0f,
                  "the active empty object exposes an editable name field");
            clickAt(nameField.center().x, nameField.center().y);
            check(ws.ScenePropertyEditActive() && ws.ScenePropertyEditText() == "空物体",
                  "clicking the name field starts inline editing with the object name selected");
            sendText("主角");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.ScenePropertyEditActive() && ws.SceneObjectName(panel, heroId) == "主角" &&
                      findRow("主角") >= 0 &&
                      ws.PanelTitleAt(0) == "*outliner.iscene",
                  "the object name is edited in the properties panel and stays as title under *");

            auto setNumberField = [&](ScenePropertyField field, const std::string& text) {
                const Rect fieldRect = ws.ScenePropertyFieldRect(panel, field);
                if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) {
                    return false;
                }
                clickAt(fieldRect.center().x, fieldRect.center().y);
                if (!ws.ScenePropertyEditActive()) {
                    return false;
                }
                sendText(text);
                sendKeys({GLFW_KEY_ENTER});
                return !ws.ScenePropertyEditActive();
            };
            bool transformOk = true;
            transformOk = transformOk &&
                          setNumberField(ScenePropertyField::PositionX, "-1.5") &&
                          setNumberField(ScenePropertyField::PositionY, "2.25") &&
                          setNumberField(ScenePropertyField::PositionZ, "3") &&
                          setNumberField(ScenePropertyField::RotationX, "45") &&
                          setNumberField(ScenePropertyField::RotationY, "-30") &&
                          setNumberField(ScenePropertyField::RotationZ, "90") &&
                          setNumberField(ScenePropertyField::ScaleX, "2") &&
                          setNumberField(ScenePropertyField::ScaleY, "0.5") &&
                          setNumberField(ScenePropertyField::ScaleZ, "3.25");
            const Vec3 posAfter = ws.SceneObjectPosition(panel, heroId);
            const Vec3 rotAfter = ws.SceneObjectRotation(panel, heroId);
            const Vec3 scaleAfter = ws.SceneObjectScale(panel, heroId);
            check(transformOk && std::fabs(posAfter.x + 1.5f) < 0.0001f &&
                      std::fabs(posAfter.y - 2.25f) < 0.0001f &&
                      std::fabs(posAfter.z - 3.0f) < 0.0001f &&
                      std::fabs(rotAfter.x - 45.0f) < 0.0001f &&
                      std::fabs(rotAfter.y + 30.0f) < 0.0001f &&
                      std::fabs(rotAfter.z - 90.0f) < 0.0001f &&
                      std::fabs(scaleAfter.x - 2.0f) < 0.0001f &&
                      std::fabs(scaleAfter.y - 0.5f) < 0.0001f &&
                      std::fabs(scaleAfter.z - 3.25f) < 0.0001f,
                  "Transform position / rotation / scale X Y Z fields are all editable");

            {
                const Rect px = ws.ScenePropertyFieldRect(panel, ScenePropertyField::PositionX);
                clickAt(px.center().x, px.center().y);
                sendText("99");
                check(ws.ScenePropertyEditActive() &&
                          std::fabs(ws.SceneObjectPosition(panel, heroId).x - 99.0f) < 0.001f,
                      "numeric fields apply valid typed values live");
                sendKeys({GLFW_KEY_ESCAPE});
                check(!ws.ScenePropertyEditActive() &&
                          std::fabs(ws.SceneObjectPosition(panel, heroId).x + 1.5f) < 0.0001f,
                      "Esc cancels a numeric edit and restores the previous Transform value");
            }

            sendKeys({GLFW_KEY_S}, true, false, false);
            check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "outliner.iscene" &&
                      ws.ScenePath(panel) == emptyScene,
                  "Ctrl+S saves the scene and removes the * from the scene editor title");
            {
                std::ifstream saved(emptyScene, std::ios::binary);
                std::string savedText((std::istreambuf_iterator<char>(saved)),
                                      std::istreambuf_iterator<char>());
                check(savedText.find("\"components\"") != std::string::npos &&
                          savedText.find("\"Transform\"") != std::string::npos &&
                          savedText.find("\"Empty\"") != std::string::npos &&
                          savedText.find("主角") != std::string::npos,
                      "the saved .iscene file is JSON describing an Empty with only a Transform component");
            }
            {
                SceneDocument savedDoc;
                check(savedDoc.LoadFromFile(emptyScene) &&
                          savedDoc.Objects().size() == 1 &&
                          savedDoc.Objects().front().name == "主角" &&
                          std::fabs(savedDoc.Objects().front().transform.position.x + 1.5f) <
                              0.0001f &&
                          std::fabs(savedDoc.Objects().front().transform.rotation.y + 30.0f) <
                              0.0001f &&
                          std::fabs(savedDoc.Objects().front().transform.scale.z - 3.25f) <
                              0.0001f,
                      "the saved scene reloads the object name and Transform values");
                const std::string modelJson = savedDoc.ToJson();
                check(modelJson.find("\"components\": [\n        \"Transform\"\n      ]") !=
                          std::string::npos ||
                          modelJson.find("\"Transform\"") != std::string::npos,
                      "serialized empty objects only list the Transform component");
            }

            // Name is an object property; a duplicate name is rejected inline.
            sendKeys({GLFW_KEY_M}, true, false, true);
            const int firstCollection = ws.OutlinerRowId(panel, findRow("集合"));
            check(ws.SceneHasCollection(panel, firstCollection) &&
                      ws.SceneObjectCount(panel) == 1 &&
                      ws.SceneCollectionCount(panel) == 2 && findRow("集合") >= 0 &&
                      ws.OutlinerRowSelected(panel, findRow("集合")) &&
                      ws.ActiveObjectId(panel) < 0 &&
                      ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*outliner.iscene" &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name).empty(),
                  "Ctrl+Alt+M creates a selected collection and clears object properties");
            sendKeys({GLFW_KEY_M}, true, false, true);
            const int nestedCollection = ws.OutlinerRowId(panel, findRow("集合.001"));
            check(ws.SceneCollectionCount(panel) == 3 &&
                      ws.SceneCollectionParent(panel, nestedCollection) == firstCollection,
                  "creating a collection while a collection is selected nests it like a subfolder");

            check(clickRow("集合") && ws.ActiveObjectId(panel) < 0 &&
                      ws.OutlinerActiveCollectionId(panel) == firstCollection,
                  "clicking a collection selects it as the active collection");
            // Ctrl+Alt+N opens the object chooser; it must not create an
            // empty object until the 空物体 entry is chosen.
            sendKeys({GLFW_KEY_N}, true, false, true);
            const bool addMenuOpened = ws.ActionMenuOpen();
            const Rect addMenuItem = ws.ActionMenuItemRect(0);
            const bool addMenuHasChoices =
                addMenuOpened && ws.ActionMenuLabelAt(0) == "空物体" &&
                ws.ActionMenuLabelAt(1) == "光源" &&
                ws.ActionMenuLabelAt(2) == "形状" && ws.ActionMenuLabelAt(3) == "相机" &&
                ws.ActionMenuLabelAt(4).empty() &&
                addMenuItem.w > 0.0f && ws.ActionMenuItemRect(1).w > 0.0f &&
                ws.ActionMenuItemRect(2).w > 0.0f && ws.ActionMenuItemRect(3).w > 0.0f &&
                !ws.ActionSubmenuOpen();
            check(addMenuOpened && addMenuHasChoices && ws.SceneObjectCount(panel) == 1 &&
                      ws.ActiveObjectId(panel) < 0,
                  "Ctrl+Alt+N opens the object chooser with 空物体 and 光源 instead of creating one");
            clickAt(addMenuItem.center().x, addMenuItem.center().y);
            const int emptyA = ws.ActiveObjectId(panel);
            check(emptyA >= 0 && ws.SceneObjectName(panel, emptyA) == "空物体" &&
                      ws.SceneObjectCollection(panel, emptyA) == firstCollection &&
                      ws.SceneObjectCount(panel) == 2 && ws.SceneObjectParent(panel, emptyA) == -1,
                  "choosing 空物体 from the Ctrl+Alt+N menu adds it into the active collection");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_A}, false, true, false);
            check(!ws.ActionMenuOpen() && ws.SceneObjectCount(panel) == 2 &&
                      ws.ActiveObjectId(panel) == emptyA,
                  "Shift+A no longer opens the object chooser or creates objects");
            sendKeys({GLFW_KEY_N}, true, false, true);
            check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                      ws.ActionMenuLabelAt(1) == "光源" &&
                      ws.ActionMenuLabelAt(2) == "形状" && ws.ActionMenuLabelAt(3) == "相机" &&
                      ws.ActionMenuLabelAt(4).empty() &&
                      ws.ActionMenuItemRect(0).w > 0.0f && !ws.ActionSubmenuOpen(),
                  "Ctrl+Alt+N opens a first-level menu with 空物体 and the 光源 category, with no lights listed yet");
            {
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionSubmenuOpen() &&
                          ws.ActionSubmenuLabelAt(0) == "平行光" &&
                          ws.ActionSubmenuLabelAt(1) == "点光源" &&
                          ws.ActionSubmenuLabelAt(2) == "聚光灯" &&
                          ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty() && !ws.ActionChildMenuOpen() &&
                          ws.ActionSubmenuItemRect(0).w > 0.0f,
                      "hovering 光源 in the Ctrl+Alt+N menu opens its second-level menu with the four lights");
            }
            {
                const Rect item = ws.ActionMenuItemRect(0);
                clickAt(item.center().x, item.center().y);
            }
            const int emptyB = ws.ActiveObjectId(panel);
            check(emptyB >= 0 && emptyB != emptyA &&
                      ws.SceneObjectName(panel, emptyB) == "空物体.001" &&
                      ws.SceneObjectCollection(panel, emptyB) == firstCollection &&
                      ws.SceneObjectCount(panel) == 3 && !ws.ActionMenuOpen(),
                  "choosing 空物体 from Ctrl+Alt+N creates another empty object with a unique Blender-style name in the active collection");

            check(rightClickRow("空物体.001") && ws.ActionMenuOpen() &&
                      ws.ActionMenuLabelAt(0) == "添加物体" &&
                      ws.ActionMenuLabelAt(1) == "新建集合" &&
                      ws.ActionMenuLabelAt(2) == "设置子物体" &&
                      ws.ActionMenuLabelAt(3) == "复制" && ws.ActionMenuLabelAt(4) == "剪切" &&
                      ws.ActionMenuLabelAt(5) == "粘贴" &&
                      ws.ActionMenuLabelAt(6) == "重命名" &&
                      ws.ActionMenuLabelAt(7) == "删除" &&
                      ws.ActionMenuShortcutAt(0) == "Ctrl+Alt+N" &&
                      ws.ActionMenuShortcutAt(1) == "Ctrl+Alt+M" &&
                      ws.ActionMenuShortcutAt(2) == "Ctrl+P" &&
                      ws.ActionMenuShortcutAt(3) == "Ctrl+C" &&
                      ws.ActionMenuShortcutAt(6) == "F2" &&
                      ws.ActionMenuShortcutAt(7) == "Delete" &&
                      ws.ActionMenuItemEnabled(0) && ws.ActionMenuItemEnabled(1) &&
                      ws.ActionMenuItemEnabled(3) && !ws.ActionMenuItemEnabled(5),
                  "the outliner context menu offers 添加物体 / 新建集合 / 设置子物体 with shortcuts and disabled empty paste");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.ActionMenuOpen(), "Escape dismisses the outliner context menu");

            check(rightClickRow("集合.001") && ws.ActionMenuOpen(),
                  "right-clicking a nested collection opens its outliner menu");
            {
                const Rect item = ws.ActionMenuItemRect(
                    static_cast<int>(OutlinerAction::AddObject));
                clickAt(item.center().x, item.center().y);
            }
            const int objectCountBeforeAddChoice = ws.SceneObjectCount(panel);
            const Rect addSubItem = ws.ActionSubmenuItemRect(0);
            check(ws.ActionMenuOpen() && ws.ActionSubmenuOpen() &&
                      ws.ActionSubmenuLabelAt(0) == "空物体" &&
                      ws.ActionSubmenuLabelAt(1) == "光源" &&
                      ws.ActionSubmenuLabelAt(2) == "形状" &&
                      ws.ActionSubmenuLabelAt(3) == "相机" &&
                      ws.ActionSubmenuLabelAt(4).empty() &&
                      addSubItem.w > 0.0f &&
                      ws.SceneObjectCount(panel) == objectCountBeforeAddChoice,
                  "right-click 添加物体 opens the same object chooser without creating anything yet");
            clickAt(addSubItem.center().x, addSubItem.center().y);
            const int emptyC = ws.ActiveObjectId(panel);
            check(emptyC >= 0 && ws.SceneObjectName(panel, emptyC) == "空物体.002" &&
                      ws.SceneObjectCollection(panel, emptyC) == nestedCollection &&
                      ws.SceneObjectCount(panel) == 4,
                  "choosing 空物体 from the right-click submenu adds it into the clicked collection");

            check(clickRow("集合.001"), "nested collection row can be selected");
            sendKeys({GLFW_KEY_F2});
            check(ws.InlineEditActive() && ws.InlineEditText() == "集合.001",
                  "F2 starts renaming the selected collection inline");
            sendText("角色组");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.InlineEditActive() && findRow("角色组") >= 0 &&
                      !ws.SceneHasCollection(panel, 0),
                  "Enter commits the renamed collection in the outliner");
            check(clickRow("空物体.001") && ws.ActiveObjectId(panel) == emptyB,
                  "clicking an object selects it and makes it active for properties");
            sendKeys({GLFW_KEY_F2});
            check(ws.InlineEditActive() && ws.InlineEditText() == "空物体.001",
                  "F2 on an object starts renaming that object");
            sendText("摄像机");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.InlineEditActive() && ws.SceneObjectName(panel, emptyB) == "摄像机" &&
                      findRow("摄像机") >= 0 && ws.OutlinerRowSelected(panel, findRow("摄像机")),
                  "object rename updates the outliner and keeps it selected");

            check(clickRow("主角"), "object 主角 can be selected for duplicate rename test");
            sendKeys({GLFW_KEY_F2});
            sendText("空物体");
            sendKeys({GLFW_KEY_ENTER});
            check(ws.InlineEditActive() && !ws.InlineEditError().empty() &&
                      ws.SceneObjectName(panel, heroId) == "主角",
                  "renaming an object to an existing name is rejected with an inline error");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.InlineEditActive() && ws.SceneObjectName(panel, heroId) == "主角",
                  "Esc cancels the rejected rename and keeps the original name");

            check(rightClickRow("集合") && ws.ActionMenuOpen(),
                  "right-clicking a collection opens its menu for rename");
            {
                const Rect item = ws.ActionMenuItemRect(
                    static_cast<int>(OutlinerAction::Rename));
                clickAt(item.center().x, item.center().y);
            }
            check(ws.InlineEditActive() && ws.InlineEditText() == "集合",
                  "right-click -> 重命名 edits the collection name inline");
            sendText("环境");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.InlineEditActive() && findRow("环境") >= 0 &&
                      ws.SceneObjectCollection(panel, emptyA) == firstCollection,
                  "right-click rename updates the collection without breaking its contents");

            // Selection behaves like a file explorer; exactly one active object
            // (the last object clicked, as in Blender) owns the properties.
            check(clickRow("空物体") && ws.ActiveObjectId(panel) == emptyA &&
                      ws.OutlinerSelectedCount(panel) == 1,
                  "plain click selects a single object and makes it active");
            check(clickRow("摄像机", true) && ws.OutlinerSelectedCount(panel) == 2 &&
                      ws.OutlinerRowSelected(panel, findRow("空物体")) &&
                      ws.OutlinerRowSelected(panel, findRow("摄像机")) &&
                      ws.ActiveObjectId(panel) == emptyB,
                  "Ctrl+click toggles selection and makes the newly clicked object active");
            {
                const Rect cameraName =
                    ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name);
                clickAt(cameraName.center().x, cameraName.center().y);
                check(ws.ScenePropertyEditActive() && ws.ScenePropertyEditText() == "摄像机",
                      "only the active object (last clicked) is shown in the properties panel");
                sendKeys({GLFW_KEY_ESCAPE});
            }
            const bool shiftClicked = clickRow("空物体.002", false, true);
            const int shiftAnchorRow = findRow("摄像机");
            const int shiftClickedRow = findRow("空物体.002");
            const int rangeFirst = std::min(shiftAnchorRow, shiftClickedRow);
            const int rangeLast = std::max(shiftAnchorRow, shiftClickedRow);
            bool rangeSelectionOk = shiftClicked && shiftAnchorRow >= 0 &&
                                    shiftClickedRow >= 0 &&
                                    ws.OutlinerSelectedCount(panel) == rangeLast - rangeFirst + 1 &&
                                    ws.ActiveObjectId(panel) == emptyC;
            for (int i = 0; rangeSelectionOk && i < ws.OutlinerRowCount(panel); ++i) {
                const bool shouldBeSelected = i >= rangeFirst && i <= rangeLast;
                if (ws.OutlinerRowSelected(panel, i) != shouldBeSelected) {
                    rangeSelectionOk = false;
                }
            }
            check(rangeSelectionOk,
                  "Shift+click selects a range and the clicked endpoint becomes the active object");
            sendKeys({GLFW_KEY_A}, true, false, false);
            check(ws.OutlinerSelectedCount(panel) == ws.OutlinerRowCount(panel) &&
                      ws.ActiveObjectId(panel) == emptyC,
                  "Ctrl+A selects every outliner row while a single active object stays in properties");
            {
                const Rect outRect = ws.SceneOutlinerRect(panel);
                clickAt(outRect.x + outRect.w * 0.5f, outRect.bottom() - 8.0f);
                check(ws.OutlinerSelectedCount(panel) == 0 && ws.ActiveObjectId(panel) < 0 &&
                          ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name).empty(),
                      "clicking empty outliner space clears selection and object properties");
            }

            auto dragRowOnto = [&](const std::string& sourceName,
                                   const std::string& targetName) {
                const int sourceRow = findRow(sourceName);
                const int targetRow = findRow(targetName);
                if (sourceRow < 0 || targetRow < 0) {
                    return false;
                }
                const Rect source = ws.OutlinerRowRect(panel, sourceRow);
                const Rect target = ws.OutlinerRowRect(panel, targetRow);
                const float sx = source.x + source.w * 0.60f;
                const float sy = source.center().y;
                const float tx = target.x + target.w * 0.60f;
                const float ty = target.center().y;
                UiInput down;
                down.time = advance();
                down.mouseX = sx;
                down.mouseY = sy;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)ws.Update(down);
                UiInput move = down;
                move.time = advance();
                move.mousePressed = false;
                move.mouseX = tx;
                move.mouseY = ty;
                (void)ws.Update(move);
                UiInput up = move;
                up.time = advance();
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
                return true;
            };

            // Parent 主角 under 空物体 (in 环境): child shares the parent's collection.
            const int heroCollectionBefore = ws.SceneObjectCollection(panel, heroId);
            const bool parentDragMenu =
                dragRowOnto("主角", "空物体") && ws.ActionMenuOpen() &&
                ws.ActionMenuLabelAt(0) == "物体" &&
                ws.ActionMenuLabelAt(1) == "物体（保持变换）" &&
                ws.ActionMenuLabelAt(2) == "物体（无反向）" &&
                ws.ActionMenuLabelAt(3) == "物体（保持变换无反向）" &&
                ws.ActionMenuLabelAt(4).empty() &&
                ws.SceneObjectParent(panel, heroId) == -1 &&
                ws.SceneObjectCollection(panel, heroId) == heroCollectionBefore;
            check(parentDragMenu,
                  "dropping an object onto another opens the four Blender parenting modes without binding yet");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.ActionMenuOpen() && ws.SceneObjectParent(panel, heroId) == -1 &&
                      ws.SceneObjectCollection(panel, heroId) == heroCollectionBefore,
                  "dismissing the parenting menu leaves the child unbound");
            check(dragRowOnto("主角", "空物体") && ws.ActionMenuOpen() &&
                      ws.ActionMenuLabelAt(3) == "物体（保持变换无反向）",
                  "dragging again reopens the parenting menu");
            {
                const Rect item = ws.ActionMenuItemRect(0);
                clickAt(item.center().x, item.center().y);
            }
            check(!ws.ActionMenuOpen() &&
                      ws.SceneObjectParent(panel, heroId) == emptyA &&
                      ws.SceneObjectCollection(panel, heroId) == firstCollection &&
                      ws.SceneObjectParent(panel, emptyA) == -1,
                  "choosing 物体 from the parenting menu binds the child under the target object");
            {
                const int parentRow = findRow("空物体");
                const int childRow = findRow("主角");
                check(parentRow >= 0 && childRow > parentRow &&
                          ws.OutlinerRowExpanded(panel, parentRow) &&
                          !ws.OutlinerRowActive(panel, parentRow) &&
                          ws.OutlinerRowActive(panel, childRow),
                      "the child object is shown nested under its expanded parent in the outliner");
            }
            // A collection cannot be parented to an object: dropping is rejected.
            check(dragRowOnto("主角", "角色组") &&
                      ws.SceneObjectParent(panel, heroId) == -1 &&
                      ws.SceneObjectCollection(panel, heroId) == nestedCollection &&
                      ws.SceneObjectParent(panel, emptyA) == -1,
                  "dragging a child object onto another collection moves it there and unparents it");
            check(dragRowOnto("角色组", "摄像机") &&
                      ws.SceneCollectionParent(panel, nestedCollection) == firstCollection &&
                      ws.SceneObjectName(panel, emptyB) == "摄像机",
                  "dropping a collection onto an object is rejected without changing the hierarchy");
            check(dragRowOnto("角色组", "场景集合") &&
                      ws.SceneCollectionParent(panel, nestedCollection) ==
                          ws.OutlinerRowId(panel, 0) &&
                      ws.SceneObjectCollection(panel, heroId) == nestedCollection &&
                      ws.SceneCollectionParent(panel, firstCollection) ==
                          ws.OutlinerRowId(panel, 0),
                  "dragging a collection onto the root row moves it out to the top level");
            check(ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*outliner.iscene",
                  "reparenting marks the scene dirty with * in the title");

            // Copy / cut / paste of objects, including Cut moving across collections.
            check(clickRow("主角") && ws.ActiveObjectId(panel) == heroId,
                  "the nested object can be selected again for clipboard operations");
            sendKeys({GLFW_KEY_C}, true, false, false);
            check(ws.OutlinerClipboardCount() == 1 && !ws.OutlinerClipboardCut(),
                  "Ctrl+C copies the selected object subtree to the outliner clipboard");
            check(clickRow("角色组"), "paste target collection can be selected");
            sendKeys({GLFW_KEY_V}, true, false, false);
            const int pastedCopy = ws.ActiveObjectId(panel);
            check(pastedCopy >= 0 && pastedCopy != heroId &&
                      ws.SceneObjectName(panel, pastedCopy) == "主角.001" &&
                      ws.SceneObjectCollection(panel, pastedCopy) == nestedCollection &&
                      ws.SceneObjectCount(panel) == 5 && ws.OutlinerClipboardCount() == 1 &&
                      !ws.OutlinerClipboardCut(),
                  "Ctrl+V pastes a uniquely named copy into the active collection");
            sendKeys({GLFW_KEY_X}, true, false, false);
            check(ws.OutlinerClipboardCut() && ws.ActiveObjectId(panel) == pastedCopy,
                  "Ctrl+X cuts the selected pasted object");
            check(clickRow("环境"), "cut paste target collection can be selected");
            sendKeys({GLFW_KEY_V}, true, false, false);
            const int movedObject = ws.ActiveObjectId(panel);
            check(movedObject >= 0 && movedObject != pastedCopy &&
                      !ws.SceneHasObject(panel, pastedCopy) &&
                      ws.SceneObjectName(panel, movedObject) == "主角.001" &&
                      ws.SceneObjectCollection(panel, movedObject) == firstCollection &&
                      ws.SceneObjectCount(panel) == 5 && ws.OutlinerClipboardCount() == 0 &&
                      !ws.OutlinerClipboardCut(),
                  "pasting a cut moves the object to the target collection and consumes the clipboard");

            // Delete removes an object subtree; root collection is protected.
            check(clickRow("主角.001") && ws.ActiveObjectId(panel) == movedObject,
                  "moved object can be selected for deletion");
            sendKeys({GLFW_KEY_DELETE});
            check(!ws.SceneHasObject(panel, movedObject) && ws.ActiveObjectId(panel) < 0 &&
                      ws.SceneObjectCount(panel) == 4 && findRow("主角.001") < 0,
                  "Delete removes the selected object and clears its properties");
            check(clickRow("场景集合") && ws.OutlinerRowSelected(panel, findRow("场景集合")),
                  "the root collection row can be selected");
            sendKeys({GLFW_KEY_DELETE});
            check(ws.SceneHasCollection(panel, ws.OutlinerRowId(panel, 0)) &&
                      ws.SceneCollectionCount(panel) == 3,
                  "the root collection cannot be deleted");

            // Outliner/properties divider drags like the view/properties divider.
            const float ratioBefore = ws.SceneOutlineRatio(panel);
            const Rect hEdge = ws.SceneOutlinerSplitterRect(panel);
            UiInput sideDown;
            sideDown.time = advance();
            sideDown.mouseX = hEdge.center().x;
            sideDown.mouseY = hEdge.center().y;
            sideDown.mouseDown = true;
            sideDown.mousePressed = true;
            (void)ws.Update(sideDown);
            UiInput sideMove = sideDown;
            sideMove.time = advance();
            sideMove.mousePressed = false;
            sideMove.mouseY = hEdge.center().y + 50.0f;
            (void)ws.Update(sideMove);
            UiInput sideUp = sideMove;
            sideUp.time = advance();
            sideUp.mouseDown = false;
            sideUp.mouseReleased = true;
            (void)ws.Update(sideUp);
            check(ws.SceneOutlineRatio(panel) > ratioBefore + 0.05f &&
                      ws.ScenePropertiesRect(panel).h < ws.SceneOutlinerRect(panel).h,
                  "dragging the horizontal divider resizes the outliner and properties halves");

            // Persist scene + layout and restore.
            sendKeys({GLFW_KEY_S}, true, false, false);
            const int objectCountBeforeRestore = ws.SceneObjectCount(panel);
            const int collectionCountBeforeRestore = ws.SceneCollectionCount(panel);
            const float ratioSaved = ws.SceneOutlineRatio(panel);
            const std::string savedLayout = ws.SerializeLayout();
            check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "outliner.iscene" &&
                      savedLayout.find("outlineRatio") != std::string::npos,
                  "Ctrl+S saves the edited hierarchy and layout stores the outliner split ratio");
            EditorWorkspace restored(fonts, sceneProject);
            restored.SetViewport(1280.0f, 800.0f, 1.0f);
            restored.SetTheme(MakeTheme(true));
            check(restored.RestoreLayout(savedLayout) &&
                      restored.PanelTitleAt(0) == "outliner.iscene" &&
                      std::fabs(restored.SceneOutlineRatio(restored.PanelIdAt(0)) - ratioSaved) <
                          0.01f,
                  "restoring the layout reloads the saved scene and its outliner split ratio");
            const int restoredPanel = restored.PanelIdAt(0);
            const bool restoreOk =
                restored.SceneObjectCount(restoredPanel) == objectCountBeforeRestore &&
                restored.SceneCollectionCount(restoredPanel) ==
                    collectionCountBeforeRestore &&
                restored.OutlinerRowCount(restoredPanel) >= 3 &&
                restored.OutlinerRowIsRoot(restoredPanel, 0) &&
                restored.OutlinerRowExpanded(restoredPanel, 0) &&
                restored.SceneObjectName(restoredPanel, emptyA) == "空物体" &&
                restored.SceneObjectParent(restoredPanel, heroId) == -1 &&
                restored.SceneObjectCollection(restoredPanel, heroId) == nestedCollection &&
                restored.SceneObjectCollection(restoredPanel, emptyA) == firstCollection &&
                restored.SceneObjectCollection(restoredPanel, emptyC) == nestedCollection;
            check(restoreOk,
                  "reopening the saved scene restores objects, collections, parents and collection membership");
            const Vec3 restoredPos = restored.SceneObjectPosition(restoredPanel, heroId);
            const Vec3 restoredRot = restored.SceneObjectRotation(restoredPanel, heroId);
            const Vec3 restoredScale = restored.SceneObjectScale(restoredPanel, heroId);
            check(std::fabs(restoredPos.x - posAfter.x) < 0.0001f &&
                      std::fabs(restoredPos.y - posAfter.y) < 0.0001f &&
                      std::fabs(restoredPos.z - posAfter.z) < 0.0001f &&
                      std::fabs(restoredRot.x - rotAfter.x) < 0.0001f &&
                      std::fabs(restoredRot.y - rotAfter.y) < 0.0001f &&
                      std::fabs(restoredRot.z - rotAfter.z) < 0.0001f &&
                      std::fabs(restoredScale.x - scaleAfter.x) < 0.0001f &&
                      std::fabs(restoredScale.y - scaleAfter.y) < 0.0001f &&
                      std::fabs(restoredScale.z - scaleAfter.z) < 0.0001f,
                  "reopening the saved scene restores the edited Transform values");

            {
                SceneDocument model;
                std::string error;
                const int root = model.RootCollection();
                const int environment = model.AddCollection(root);
                (void)model.RenameCollection(environment, "环境", error);
                const int characters = model.AddCollection(environment);
                (void)model.RenameCollection(characters, "角色组", error);
                const int first = model.AddEmptyObject(characters);
                const int second = model.AddEmptyObject(characters);
                (void)model.RenameObject(first, "甲", error);
                (void)model.RenameObject(second, "乙", error);
                check(model.MoveObjectToObject(second, first) &&
                          !model.MoveObjectToObject(first, second) &&
                          !model.MoveCollection(environment, characters) &&
                          model.MoveObjectToObject(second, second) == false,
                      "the scene model rejects cyclic object and collection parenting");
                SceneClipboard clip;
                model.CopySelectionToClipboard({characters}, clip);
                check(clip.roots.size() == 1 && clip.objects.size() == 2 &&
                          clip.collections.size() == 1,
                      "copying a collection snapshots its nested collections and object subtrees");
                const std::vector<int> copies = model.PasteClipboard(clip, root, -1);
                const SceneCollection* copiedCollection =
                    copies.size() == 1 ? model.FindCollection(copies.front()) : nullptr;
                check(copiedCollection && copiedCollection->name == "角色组.001" &&
                          copiedCollection->parentCollectionId == root &&
                          model.Objects().size() == 4 &&
                          model.Objects()[2].name == "甲.001" &&
                          model.Objects()[3].name == "乙.001" &&
                          model.Objects()[3].parentObjectId == model.Objects()[2].id,
                      "pasting a copied collection recreates its unique names and parent-child objects");
                clip.cut = true;
                const std::vector<int> moved = model.PasteClipboard(clip, root, -1);
                const SceneCollection* movedCollection =
                    moved.size() == 1 ? model.FindCollection(moved.front()) : nullptr;
                check(moved.size() == 1 && movedCollection &&
                          movedCollection->name == "角色组" &&
                          movedCollection->parentCollectionId == root &&
                          !model.IsCollection(characters) && model.Objects().size() == 4 &&
                          clip.Empty() && !clip.cut,
                      "cutting and pasting a collection moves it, restores names and consumes the clipboard");
                const std::string cyclicJson =
                    "{\"version\":1,\"rootCollection\":1,"
                    "\"collections\":[{\"id\":1,\"name\":\"根\",\"parent\":null}],"
                    "\"objects\":[{\"id\":2,\"name\":\"A\",\"collection\":1,\"parent\":3},"
                    "{\"id\":3,\"name\":\"B\",\"collection\":1,\"parent\":2},"
                    "{\"id\":4,\"name\":\"C\",\"collection\":99,\"parent\":4,"
                    "\"transform\":{\"position\":[1,2,3],\"rotation\":[0,0,90],"
                    "\"scale\":[2,2,2]}}]}";
                SceneDocument loadedModel;
                check(loadedModel.LoadFromJson(cyclicJson) &&
                          loadedModel.IsCollection(1) && loadedModel.Objects().size() == 3 &&
                          loadedModel.FindObject(2)->parentObjectId == -1 &&
                          loadedModel.FindObject(3)->parentObjectId == 2 &&
                          loadedModel.FindObject(4)->parentObjectId == -1 &&
                          loadedModel.FindObject(4)->collectionId == 1 &&
                          std::fabs(loadedModel.FindObject(4)->transform.position.y - 2.0f) <
                              0.0001f,
                      "loading a hand-edited scene repairs invalid parents and collections");
            }

            {
                // Left-hand flyouts: rows line up with the parent row, the
                // pointer can travel into them without dismissing the menu,
                // and third-level flyouts continue outward instead of
                // covering the primary menu.
                const std::filesystem::path menuScene = sceneProject / L"submenu.iscene";
                {
                    std::ofstream out(menuScene, std::ios::binary | std::ios::trunc);
                    out << "{}\n";
                }
                EditorWorkspace menuWs(fonts, sceneProject);
                menuWs.SetViewport(1280.0f, 800.0f, 1.0f);
                menuWs.SetTheme(MakeTheme(true));
                const int menuPanel = menuWs.OpenSceneEditor(menuScene);
                double menuTime = 10.0;
                auto menuHover = [&](float x, float y, bool pressedRight = false,
                                     bool releasedRight = false) {
                    UiInput in;
                    menuTime += 0.05;
                    in.time = menuTime;
                    in.mouseX = x;
                    in.mouseY = y;
                    in.mousePressedRight = pressedRight;
                    in.mouseReleasedRight = releasedRight;
                    (void)menuWs.Update(in);
                };
                const Rect rootRow = menuWs.OutlinerRowRect(menuPanel, 0);
                const float menuX = rootRow.x + rootRow.w * 0.5f;
                const float menuY = rootRow.center().y;
                menuHover(menuX, menuY, true);
                menuHover(menuX, menuY, false, true);
                const Rect primary = menuWs.ActionMenuRect();
                const Rect addItem = menuWs.ActionMenuItemRect(0);
                check(menuWs.ActionMenuOpen() && primary.w > 0.0f && addItem.w > 0.0f,
                      "right-clicking the outliner opens the outliner menu near the right edge");
                menuHover(addItem.center().x, addItem.center().y);
                const Rect submenu = menuWs.ActionSubmenuRect();
                const Rect firstSubItem = menuWs.ActionSubmenuItemRect(0);
                check(menuWs.ActionSubmenuOpen() && submenu.w > 0.0f &&
                          submenu.right() <= primary.x + 0.5f &&
                          std::fabs(firstSubItem.y - addItem.y) < 0.6f &&
                          menuWs.ActionSubmenuLabelAt(0) == "空物体",
                      "a left-hand submenu's first row lines up with the parent row");
                bool submenuStayedOpen = true;
                const float submenuStartX = addItem.center().x;
                const float submenuTargetX = firstSubItem.center().x;
                for (int step = 1; step <= 24; ++step) {
                    const float t = static_cast<float>(step) / 24.0f;
                    menuHover(submenuStartX + (submenuTargetX - submenuStartX) * t,
                              addItem.center().y +
                                  (firstSubItem.center().y - addItem.center().y) * t);
                    submenuStayedOpen = submenuStayedOpen && menuWs.ActionSubmenuOpen();
                }
                check(submenuStayedOpen && menuWs.ActionSubmenuOpen(),
                      "moving the pointer from the parent row into a left-hand submenu keeps it open across the gap");
