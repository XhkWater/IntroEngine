// Scene-editor view-orientation gizmo must remain clickable while Edit Mode
// and UV Material Mode own the surrounding viewport input.
    if (fontOk) {
        const std::filesystem::path viewScene = workRoot / L"editor-view-gizmo.iscene";
        SceneDocument viewDoc;
        (void)viewDoc.AddCubeObject(viewDoc.RootCollection());
        const bool viewSaved = viewDoc.SaveToFile(viewScene);

        ShortcutManager viewShortcuts;
        EditorWorkspace viewWs(fonts, workRoot);
        viewWs.SetViewport(1280.0f, 800.0f, 1.0f);
        viewWs.SetTheme(MakeTheme(true));
        viewWs.SetShortcuts(&viewShortcuts);
        const int vp = viewWs.OpenSceneEditor(viewScene);
        UiInput viewInput;
        viewInput.time = 3000.0;
        viewInput.mouseX = 640.0f;
        viewInput.mouseY = 400.0f;
        (void)viewWs.Update(viewInput);
        double viewTime = 3000.0;
        const auto viewMove = [&](float x, float y) {
            viewInput.mouseX = x;
            viewInput.mouseY = y;
            UiInput hover;
            hover.time = viewTime += 0.05;
            hover.mouseX = x;
            hover.mouseY = y;
            (void)viewWs.Update(hover);
        };
        const auto viewClick = [&](float x, float y) {
            viewMove(x, y);
            UiInput down;
            down.time = viewTime += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)viewWs.Update(down);
            UiInput up = down;
            up.time = viewTime += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)viewWs.Update(up);
        };
        const auto viewKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = viewTime += 0.05;
            in.mouseX = viewInput.mouseX;
            in.mouseY = viewInput.mouseY;
            in.keys = std::move(keys);
            (void)viewWs.Update(in);
        };
        const auto viewAdvance = [&]() {
            for (int i = 0; i < 16; ++i) {
                UiInput frame;
                frame.time = viewTime += 0.05;
                frame.mouseX = viewInput.mouseX;
                frame.mouseY = viewInput.mouseY;
                (void)viewWs.Update(frame);
            }
        };
        const auto gizmoAxisPoint = [&](float axisX, float axisY, float axisZ) {
            const Rect body = viewWs.SceneMeshViewportRect(vp);
            const float radius = std::min(34.0f, std::min(body.w, body.h) * 0.12f);
            const float yaw = viewWs.SceneViewYaw(vp);
            const float pitch = viewWs.SceneViewPitch(vp);
            const float cp = std::cos(pitch);
            const float sp = std::sin(pitch);
            const float cy = std::cos(yaw);
            const float sy = std::sin(yaw);
            const float dotRight = axisX * cy + axisY * sy;
            const float dotUp =
                axisX * (-sy * sp) + axisY * (cy * sp) + axisZ * cp;
            return Vec2{body.right() - 12.0f - radius + dotRight * radius,
                        body.y + 12.0f + radius - dotUp * radius};
        };

        bool viewCubeClicked = false;
        for (int i = 0; i < viewWs.OutlinerRowCount(vp); ++i) {
            if (!viewWs.OutlinerRowIsCollection(vp, i) &&
                viewWs.OutlinerRowName(vp, i) == "正方体") {
                const Rect row = viewWs.OutlinerRowRect(vp, i);
                viewClick(row.center().x, row.center().y);
                viewCubeClicked = true;
                break;
            }
        }
        const Rect viewPanelRect = viewWs.PanelRect(vp);
        viewMove(viewPanelRect.x + viewPanelRect.w * 0.27f, viewPanelRect.y + 300.0f);
        viewKeys({GLFW_KEY_TAB});
        const Vec2 editXHandle = gizmoAxisPoint(1.0f, 0.0f, 0.0f);
        viewClick(editXHandle.x, editXHandle.y);
        const bool editGizmoStarted = viewWs.SceneViewAnimating(vp);
        viewAdvance();
        const float editYaw = viewWs.SceneViewYaw(vp);
        const float editPitch = viewWs.SceneViewPitch(vp);
        check(viewSaved && viewCubeClicked && viewWs.SceneEditModeActive(vp) &&
                  editGizmoStarted &&
                  std::fabs(editYaw - 1.57079633f) < 0.02f &&
                  std::fabs(editPitch) < 0.02f,
              "clicking a view-orientation axis in Edit Mode enters the +X side view without editing the mesh");

        const Rect materialTab =
            viewWs.SceneViewportModeRect(vp, SceneViewportMode::Material);
        viewClick(materialTab.center().x, materialTab.center().y);
        const Vec2 materialYHandle = gizmoAxisPoint(0.0f, 1.0f, 0.0f);
        viewClick(materialYHandle.x, materialYHandle.y);
        const bool materialGizmoStarted = viewWs.SceneViewAnimating(vp);
        viewAdvance();
        check(viewWs.SceneMaterialModeActive(vp) && materialGizmoStarted &&
                  std::fabs(viewWs.SceneViewYaw(vp) - 3.14159265f) < 0.02f &&
                  std::fabs(viewWs.SceneViewPitch(vp)) < 0.02f,
              "clicking a view-orientation axis in UV Material Mode enters the +Y side view without changing UVs or mesh data");
    }

// A layout splitter overlapping the view edge must resize the scene editor
// instead of starting the viewport's wrap-to-the-opposite-side gesture.
    if (fontOk) {
        const std::filesystem::path splitScene = workRoot / L"editor-splitter-wrap.iscene";
        SceneDocument splitDoc;
        (void)splitDoc.AddCubeObject(splitDoc.RootCollection());
        const bool splitSaved = splitDoc.SaveToFile(splitScene);

        EditorWorkspace splitWs(fonts, workRoot);
        splitWs.SetViewport(1280.0f, 800.0f, 1.0f);
        splitWs.SetTheme(MakeTheme(true));
        const int sp = splitWs.OpenSceneEditor(splitScene);
        UiInput splitInput;
        splitInput.time = 3200.0;
        splitInput.mouseX = 640.0f;
        splitInput.mouseY = 400.0f;
        (void)splitWs.Update(splitInput);
        const float ratioBefore = splitWs.SceneViewRatio(sp);
        const Rect splitViewportBefore = splitWs.SceneMeshViewportRect(sp);
        // The splitter is centred on the view's right edge.  Press two pixels
        // inside that edge: the old wrap capture claimed this layout press.
        splitInput.time += 0.05;
        splitInput.mouseX = splitViewportBefore.right() - 2.0f;
        splitInput.mouseY = splitViewportBefore.center().y;
        splitInput.mouseDown = true;
        splitInput.mousePressed = true;
        (void)splitWs.Update(splitInput);
        UiInput splitMove = splitInput;
        splitMove.time += 0.05;
        splitMove.mousePressed = false;
        splitMove.mouseX = splitViewportBefore.right() + 40.0f;
        (void)splitWs.Update(splitMove);
        float splitWarpX = 0.0f;
        float splitWarpY = 0.0f;
        const bool splitWarped =
            splitWs.ConsumeSceneCursorWarp(&splitWarpX, &splitWarpY);
        const float ratioAfter = splitWs.SceneViewRatio(sp);
        UiInput splitUp = splitMove;
        splitUp.time += 0.05;
        splitUp.mouseDown = false;
        splitUp.mouseReleased = true;
        (void)splitWs.Update(splitUp);
        check(splitSaved && ratioAfter > ratioBefore + 0.015f && !splitWarped &&
                  std::fabs(splitWs.SceneViewRatio(sp) - ratioAfter) < 0.001f,
              "dragging a scene layout splitter that overlaps the view edge resizes it to the right instead of wrapping to the opposite edge");
    }
