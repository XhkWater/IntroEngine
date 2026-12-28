    // Action editor: editable FPS, standard text editing for action names,
    // multi-object keyframing/playback, key selection, and T function curves.
    if (fontOk) {
        const std::filesystem::path actionScenePath =
            workRoot / L"scene-action-ui.iscene";
        SceneDocument actionDoc;
        const int actionRoot = actionDoc.RootCollection();
        const int actionA = actionDoc.AddPlaneObject(actionRoot);
        const int actionB = actionDoc.AddPlaneObject(actionRoot);
        const int actionC = actionDoc.AddPlaneObject(actionRoot);
        actionDoc.FindObject(actionA)->name = "A";
        actionDoc.FindObject(actionB)->name = "B";
        actionDoc.FindObject(actionC)->name = "C";
        const bool actionSceneSaved = actionDoc.SaveToFile(actionScenePath);

        EditorWorkspace actionWs(fonts, workRoot);
        actionWs.SetViewport(1280.0f, 800.0f, 1.0f);
        actionWs.SetTheme(MakeTheme(true));
        const int actionPanel = actionWs.OpenSceneEditor(actionScenePath);
        UiInput actionIdle;
        actionIdle.time = 5000.0;
        actionIdle.mouseX = 640.0f;
        actionIdle.mouseY = 400.0f;
        (void)actionWs.Update(actionIdle);
        double actionTime = 5000.0;
        float actionMouseX = 640.0f;
        float actionMouseY = 400.0f;
        const auto actionNextTime = [&]() {
            actionTime += 0.05;
            return actionTime;
        };
        const auto actionClick = [&](float x, float y, bool ctrl = false,
                                     bool shift = false) {
            actionMouseX = x;
            actionMouseY = y;
            UiInput down;
            down.time = actionNextTime();
            down.mouseX = x;
            down.mouseY = y;
            down.ctrl = ctrl;
            down.shift = shift;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)actionWs.Update(down);
            UiInput up = down;
            up.time = actionNextTime();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)actionWs.Update(up);
        };
        const auto actionCenterClick = [&](const Rect& rect, bool ctrl = false,
                                           bool shift = false) {
            if (rect.w > 0.0f && rect.h > 0.0f) {
                actionClick(rect.center().x, rect.center().y, ctrl, shift);
                return true;
            }
            return false;
        };
        const auto actionKeys = [&](std::vector<int> keys, bool ctrl = false,
                                    bool shift = false) {
            UiInput in;
            in.time = actionNextTime();
            in.mouseX = actionMouseX;
            in.mouseY = actionMouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.keys = std::move(keys);
            (void)actionWs.Update(in);
        };
        const auto actionText = [&](const std::string& text) {
            UiInput in;
            in.time = actionNextTime();
            in.mouseX = actionMouseX;
            in.mouseY = actionMouseY;
            for (unsigned char c : text) {
                in.chars.push_back(static_cast<uint32_t>(c));
            }
            (void)actionWs.Update(in);
        };
        const auto actionAdvance = [&](double seconds) {
            actionTime += seconds;
            UiInput in;
            in.time = actionTime;
            in.mouseX = actionMouseX;
            in.mouseY = actionMouseY;
            (void)actionWs.Update(in);
        };
        const auto actionRowForId = [&](int id) {
            for (int row = 0; row < actionWs.OutlinerRowCount(actionPanel); ++row) {
                if (actionWs.OutlinerRowId(actionPanel, row) == id) {
                    return row;
                }
            }
            return -1;
        };
        const auto actionCloseEnough = [](float value, float expected,
                                          float tolerance = 0.06f) {
            return std::fabs(value - expected) <= tolerance;
        };
        check(actionSceneSaved && actionPanel >= 0 &&
                  actionWs.SceneObjectCount(actionPanel) == 3 &&
                  actionWs.SceneActionRect(actionPanel).h > 1.0f,
              "action editor UI fixture opens with three objects and a visible dock");

        // 1) FPS is an editable text field (select-all + overwrite, clamping,
        // digits-only filtering), not a pair of +/- buttons.
        check(actionWs.CreateSceneAction(actionPanel, "Sprint") &&
                  actionWs.SceneActionFps(actionPanel) == 24,
              "a named action starts with the default 24 FPS");
        const Rect fpsRect = actionWs.SceneActionControlRect(actionPanel, "fps");
        actionCenterClick(fpsRect);
        actionKeys({GLFW_KEY_A}, true);
        actionText("60");
        actionKeys({GLFW_KEY_ENTER});
        const bool fpsEdited =
            actionWs.SceneActionFps(actionPanel) == 60 &&
            actionWs.SceneActionFpsForAction(actionPanel, "Sprint") == 60;
        actionCenterClick(fpsRect);
        actionKeys({GLFW_KEY_A}, true);
        actionText("999");
        actionKeys({GLFW_KEY_ENTER});
        const bool fpsClampedHigh = actionWs.SceneActionFps(actionPanel) == 240;
        actionCenterClick(fpsRect);
        actionKeys({GLFW_KEY_A}, true);
        actionText("0");
        actionKeys({GLFW_KEY_ENTER});
        const bool fpsClampedLow = actionWs.SceneActionFps(actionPanel) == 1;
        actionCenterClick(fpsRect);
        actionKeys({GLFW_KEY_A}, true);
        actionText("abc");
        actionKeys({GLFW_KEY_ENTER});
        const bool fpsDigitsOnly = actionWs.SceneActionFps(actionPanel) == 1;
        check(fpsRect.w > 1.0f && fpsEdited && fpsClampedHigh && fpsClampedLow &&
                  fpsDigitsOnly,
              "FPS field accepts typed digits, clamps to 1..240, and ignores non-digits");
        (void)actionWs.SetSceneActionFps(actionPanel, 60);
        const double rulerStepAt60 = actionWs.SceneActionRulerStep(actionPanel);
        (void)actionWs.SetSceneActionFps(actionPanel, 24);
        const double rulerStepAt24 = actionWs.SceneActionRulerStep(actionPanel);
        check(rulerStepAt60 > 0.0 && rulerStepAt24 > 0.0 &&
                  actionCloseEnough(static_cast<float>(rulerStepAt60), 0.2f, 0.001f) &&
                  actionCloseEnough(static_cast<float>(rulerStepAt24), 0.5f, 0.001f),
              "time ruler major step follows the action FPS (24 FPS: 0.5s, 60 FPS: 0.2s)");
        (void)actionWs.SetSceneActionFps(actionPanel, 24);

        // 2) Rename uses the shared TextEditState: Ctrl+A / Shift+Left / cut /
        // paste / mouse drag selection, plus Enter/Esc and duplicate rejection.
        const Rect renameButton = actionWs.SceneActionControlRect(actionPanel, "rename");
        actionCenterClick(renameButton);
        actionKeys({GLFW_KEY_A}, true);
        actionText("Run");
        actionKeys({GLFW_KEY_ENTER});
        const bool renameTyped = actionWs.SceneActionName(actionPanel) == "Run";

        actionCenterClick(renameButton);
        actionKeys({GLFW_KEY_RIGHT});
        actionKeys({GLFW_KEY_LEFT}, false, true);
        actionKeys({GLFW_KEY_X}, true);
        actionKeys({GLFW_KEY_END});
        actionKeys({GLFW_KEY_V}, true);
        actionKeys({GLFW_KEY_ENTER});
        const bool renameSelectionClipboard =
            actionWs.SceneActionName(actionPanel) == "Run";

        actionCenterClick(renameButton);
        const Rect renameField = actionWs.SceneActionControlRect(actionPanel, "action");
        actionMouseX = renameField.right() - 7.0f;
        actionMouseY = renameField.center().y;
        {
            UiInput down;
            down.time = actionNextTime();
            down.mouseX = actionMouseX;
            down.mouseY = actionMouseY;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)actionWs.Update(down);
            UiInput drag = down;
            drag.time = actionNextTime();
            drag.mousePressed = false;
            drag.mouseX = renameField.x + 7.0f;
            (void)actionWs.Update(drag);
            UiInput up = drag;
            up.time = actionNextTime();
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)actionWs.Update(up);
        }
        actionMouseX = renameField.center().x;
        actionMouseY = renameField.center().y;
        actionText("Sprint");
        actionKeys({GLFW_KEY_ENTER});
        const bool renameMouseSelection =
            actionWs.SceneActionName(actionPanel) == "Sprint";

        (void)actionWs.CreateSceneAction(actionPanel, "Idle");
        actionCenterClick(renameButton);
        actionKeys({GLFW_KEY_A}, true);
        actionText("Sprint");
        actionKeys({GLFW_KEY_ENTER});
        const bool duplicateRejected = actionWs.SceneActionName(actionPanel) == "Idle";
        actionKeys({GLFW_KEY_ESCAPE});
        check(renameTyped && renameSelectionClipboard && renameMouseSelection &&
                  duplicateRejected && actionWs.SceneActionName(actionPanel) == "Idle",
              "action rename supports select-all, Shift selection, cut/paste, mouse drag selection and duplicate rejection");
        (void)actionWs.SelectSceneAction(actionPanel, "Sprint");

        // 3) Multi-select in the outliner and insert keys for every selected
        // object with I/关键帧.
        const int rowA = actionRowForId(actionA);
        const int rowB = actionRowForId(actionB);
        if (rowA >= 0 && rowB >= 0) {
            const Rect rectA = actionWs.OutlinerRowRect(actionPanel, rowA);
            const Rect rectB = actionWs.OutlinerRowRect(actionPanel, rowB);
            actionClick(rectA.x + rectA.w * 0.45f, rectA.center().y);
            actionClick(rectB.x + rectB.w * 0.45f, rectB.center().y, true);
        }
        const bool actionMultiSelected =
            rowA >= 0 && rowB >= 0 && actionWs.OutlinerSelectedCount(actionPanel) == 2 &&
            actionWs.ActiveObjectId(actionPanel) == actionB;
        actionCenterClick(actionWs.SceneActionControlRect(actionPanel, "key"));
        const int sprintOneFrameCount = actionWs.SceneActionKeyframeCount(actionPanel);
        check(actionMultiSelected && actionWs.SceneActionName(actionPanel) == "Sprint" &&
                  sprintOneFrameCount == 18,
              "inserting at frame 0 keys all 9 channels of both multi-selected objects");

        // 4) UI playback follows both the chosen action (Idle, not the first
        // clip) and the viewport/outliner multi-selection (A and B, not C).
        (void)actionWs.SelectSceneAction(actionPanel, "Idle");
        (void)actionWs.SetSceneObjectTransformForPreview(actionPanel, actionA,
                                                         {10.0f, 0.0f, 0.0f},
                                                         {0.0f, 0.0f, 0.0f},
                                                         {1.0f, 1.0f, 1.0f});
        (void)actionWs.SetSceneObjectTransformForPreview(actionPanel, actionB,
                                                         {10.0f, 0.0f, 0.0f},
                                                         {0.0f, 0.0f, 0.0f},
                                                         {1.0f, 1.0f, 1.0f});
        actionCenterClick(actionWs.SceneActionControlRect(actionPanel, "key"));
        const int idleFrameZeroCount = actionWs.SceneActionKeyframeCount(actionPanel);

        const Rect timeline = actionWs.SceneActionTimelineRect(actionPanel);
        const float frame24X = timeline.x + timeline.w * (24.0f / 120.0f);
        actionClick(frame24X, timeline.y + 2.0f);
        (void)actionWs.SetSceneObjectTransformForPreview(actionPanel, actionA,
                                                         {20.0f, 0.0f, 0.0f},
                                                         {0.0f, 0.0f, 0.0f},
                                                         {1.0f, 1.0f, 1.0f});
        (void)actionWs.SetSceneObjectTransformForPreview(actionPanel, actionB,
                                                         {20.0f, 0.0f, 0.0f},
                                                         {0.0f, 0.0f, 0.0f},
                                                         {1.0f, 1.0f, 1.0f});
        actionCenterClick(actionWs.SceneActionControlRect(actionPanel, "key"));
        const int idleTwoFrameCount = actionWs.SceneActionKeyframeCount(actionPanel);
        for (int i = 0; i < 4; ++i) {
            actionKeys({GLFW_KEY_LEFT}, false, true);
        }
        const bool idleScrubbedToStart =
            actionCloseEnough(static_cast<float>(actionWs.SceneActionPlayhead(actionPanel)),
                              0.0f) &&
            actionCloseEnough(actionWs.SceneObjectPosition(actionPanel, actionA).x, 10.0f) &&
            actionCloseEnough(actionWs.SceneObjectPosition(actionPanel, actionB).x, 10.0f);

        actionCenterClick(actionWs.SceneActionControlRect(actionPanel, "play"));
        const bool idlePlaying = actionWs.SceneActionPlaying(actionPanel);
        actionAdvance(0.25);
        actionAdvance(0.25);
        const float playheadMid =
            static_cast<float>(actionWs.SceneActionPlayhead(actionPanel));
        const Vec3 midA = actionWs.SceneObjectPosition(actionPanel, actionA);
        const Vec3 midB = actionWs.SceneObjectPosition(actionPanel, actionB);
        const Vec3 midC = actionWs.SceneObjectPosition(actionPanel, actionC);
        actionCenterClick(actionWs.SceneActionControlRect(actionPanel, "play"));
        const bool idlePaused = !actionWs.SceneActionPlaying(actionPanel);
        check(idleFrameZeroCount == 18 && idleTwoFrameCount == 36 &&
                  idleScrubbedToStart && idlePlaying && idlePaused &&
                  playheadMid > 11.0f && playheadMid < 13.0f &&
                  actionCloseEnough(midA.x, 15.0f, 0.3f) &&
                  actionCloseEnough(midB.x, 15.0f, 0.3f) &&
                  actionCloseEnough(midC.x, 0.0f),
              "UI playback plays the selected action on every selected object (A and B) and skips unselected C");

        // 5) Select two same-channel keys, press T, pick a Blender easing
        // preset and easing direction, then apply a typed custom equation.
        const Rect keyB0 = actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 0);
        const Rect keyB24 = actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 24);
        actionCenterClick(keyB0);
        actionCenterClick(keyB24, false, true);
        const bool twoKeysSelected =
            actionWs.SceneActionSelectedKeyframeCount(actionPanel) == 2;
        actionKeys({GLFW_KEY_T});
        const bool curveOpened = actionWs.SceneActionCurveEditorOpen(actionPanel);
        const bool presetPicked =
            actionCenterClick(actionWs.SceneActionCurvePresetRect(actionPanel, 3));
        const bool easingPicked =
            actionCenterClick(actionWs.SceneActionCurveEasingRect(actionPanel, 2));
        const bool sineApplied =
            actionCenterClick(actionWs.SceneActionCurveApplyRect(actionPanel)) &&
            !actionWs.SceneActionCurveEditorOpen(actionPanel);
        const SceneActionInterpolation sineInterp =
            actionWs.SceneActionKeyframeInterpolation(actionPanel, actionB, 0, 0);
        const int sineEasing = actionWs.SceneActionKeyframeEasing(actionPanel, actionB, 0, 0);
        const SceneActionInterpolation secondKeyInterp =
            actionWs.SceneActionKeyframeInterpolation(actionPanel, actionB, 0, 24);

        actionClick(timeline.x + timeline.w * (12.0f / 120.0f), timeline.y + 2.0f);
        const float sineMidX = actionWs.SceneObjectPosition(actionPanel, actionB).x;
        const float sineMidAX = actionWs.SceneObjectPosition(actionPanel, actionA).x;
        const float expectedSineMid = 10.0f + 10.0f * 0.70710678f;
        check(twoKeysSelected && curveOpened && presetPicked && easingPicked &&
                  sineApplied && sineInterp == SceneActionInterpolation::Sine &&
                  sineEasing == 2 && secondKeyInterp == SceneActionInterpolation::Linear &&
                  actionCloseEnough(sineMidX, expectedSineMid, 0.12f) &&
                  actionCloseEnough(sineMidAX, 15.0f, 0.12f),
              "T opens the curve editor for two selected keys; Sine/Ease Out applies only to the A->B segment and both objects sample it");

        actionCenterClick(actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 0));
        actionCenterClick(actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 24),
                          false, true);
        actionKeys({GLFW_KEY_T});
        const bool customPicked =
            actionCenterClick(actionWs.SceneActionCurvePresetRect(actionPanel, 13));
        actionText("t+");
        actionKeys({GLFW_KEY_ENTER});
        const bool invalidStayedOpen = actionWs.SceneActionCurveEditorOpen(actionPanel) &&
                                       actionWs.SceneActionKeyframeInterpolation(
                                           actionPanel, actionB, 0, 0) ==
                                           SceneActionInterpolation::Sine;
        actionKeys({GLFW_KEY_A}, true);
        actionText("0.5+0.5*t");
        actionKeys({GLFW_KEY_ENTER});
        const bool customApplied =
            !actionWs.SceneActionCurveEditorOpen(actionPanel) &&
            actionWs.SceneActionKeyframeInterpolation(actionPanel, actionB, 0, 0) ==
                SceneActionInterpolation::Custom &&
            actionWs.SceneActionKeyframeEquation(actionPanel, actionB, 0, 0) ==
                "0.5+0.5*t";
        actionClick(timeline.x + timeline.w * (12.0f / 120.0f), timeline.y + 2.0f);
        const float customMidBX = actionWs.SceneObjectPosition(actionPanel, actionB).x;
        const float customMidAX = actionWs.SceneObjectPosition(actionPanel, actionA).x;
        check(customPicked && invalidStayedOpen && customApplied &&
                  actionCloseEnough(customMidBX, 17.5f, 0.12f) &&
                  actionCloseEnough(customMidAX, 15.0f, 0.12f),
              "custom equation input rejects invalid syntax, applies 0.5+0.5*t, and evaluates it for both selected objects");

        // 6) Delete removes every selected keyframe (across keys) without
        // touching other channels or the other selected object's track.
        const int keysBeforeDelete = actionWs.SceneActionKeyframeCount(actionPanel);
        actionCenterClick(actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 0));
        actionCenterClick(actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 24),
                          false, true);
        const bool deleteKeysSelected =
            actionWs.SceneActionSelectedKeyframeCount(actionPanel) == 2;
        actionKeys({GLFW_KEY_DELETE});
        const int keysAfterDelete = actionWs.SceneActionKeyframeCount(actionPanel);
        const bool deletedBoth =
            actionWs.SceneActionSelectedKeyframeCount(actionPanel) == 0 &&
            actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 0).w <= 0.0f &&
            actionWs.SceneActionKeyframeRect(actionPanel, actionB, 0, 24).w <= 0.0f;
        const bool otherKeysRemain =
            actionWs.SceneActionKeyframeRect(actionPanel, actionA, 0, 0).w > 0.0f &&
            actionWs.SceneActionKeyframeRect(actionPanel, actionB, 1, 0).w > 0.0f;
        check(deleteKeysSelected && keysBeforeDelete == 36 && keysAfterDelete == 34 &&
                  deletedBoth && otherKeysRemain,
              "Delete removes all selected keyframes and leaves other channels and objects intact");

        (void)platform::SetClipboardUtf8(originalClipboard);
    }

    // Action end frame and script API playback targets: a collection, an
    // explicit object set, a single object, and recursive parent -> children.
    if (fontOk) {
        const std::filesystem::path targetsScenePath =
            workRoot / L"scene-action-targets.iscene";
        SceneDocument targetDoc;
        const int targetRoot = targetDoc.RootCollection();
        const int targetGroup = targetDoc.AddCollection(targetRoot);
        targetDoc.FindCollection(targetGroup)->name = "角色组";
        const int targetNested = targetDoc.AddCollection(targetGroup);
        targetDoc.FindCollection(targetNested)->name = "队友";
        const int targetOutside = targetDoc.AddCollection(targetRoot);
        targetDoc.FindCollection(targetOutside)->name = "外部";
        const int targetParent = targetDoc.AddCubeObject(targetGroup);
        targetDoc.FindObject(targetParent)->name = "父物体";
        const int targetChild = targetDoc.AddCubeObject(targetGroup);
        targetDoc.FindObject(targetChild)->name = "子物体";
        (void)targetDoc.SetObjectParent(targetChild, targetParent, SceneParentMode::Object);
        const int targetNestedObject = targetDoc.AddCubeObject(targetNested);
        targetDoc.FindObject(targetNestedObject)->name = "嵌套物体";
        const int targetOutsider = targetDoc.AddCubeObject(targetOutside);
        targetDoc.FindObject(targetOutsider)->name = "外部物体";
        const bool targetsSceneSaved = targetDoc.SaveToFile(targetsScenePath);

        EditorWorkspace targetWs(fonts, workRoot);
        targetWs.SetViewport(1280.0f, 800.0f, 1.0f);
        targetWs.SetTheme(MakeTheme(true));
        const int targetPanel = targetWs.OpenSceneEditor(targetsScenePath);
        double targetTime = 6000.0;
        float targetMouseX = 640.0f;
        float targetMouseY = 400.0f;
        const auto targetAdvance = [&](double seconds) {
            targetTime += seconds;
            UiInput in;
            in.time = targetTime;
            in.mouseX = targetMouseX;
            in.mouseY = targetMouseY;
            (void)targetWs.Update(in);
        };
        const auto targetClick = [&](float x, float y, bool ctrl = false) {
            targetMouseX = x;
            targetMouseY = y;
            UiInput down;
            down.time = targetTime + 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.ctrl = ctrl;
            down.mouseDown = true;
            down.mousePressed = true;
            targetTime = down.time;
            (void)targetWs.Update(down);
            UiInput up = down;
            up.time = targetTime + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            targetTime = up.time;
            (void)targetWs.Update(up);
        };
        const auto targetKeys = [&](std::vector<int> keys, bool ctrl = false) {
            targetTime += 0.05;
            UiInput in;
            in.time = targetTime;
            in.mouseX = targetMouseX;
            in.mouseY = targetMouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)targetWs.Update(in);
        };
        const auto targetText = [&](const std::string& text) {
            targetTime += 0.05;
            UiInput in;
            in.time = targetTime;
            in.mouseX = targetMouseX;
            in.mouseY = targetMouseY;
            for (unsigned char c : text) {
                in.chars.push_back(static_cast<uint32_t>(c));
            }
            (void)targetWs.Update(in);
        };
        const auto targetRowForName = [&](const std::string& name) {
            for (int row = 0; row < targetWs.OutlinerRowCount(targetPanel); ++row) {
                if (targetWs.OutlinerRowName(targetPanel, row) == name) {
                    return row;
                }
            }
            return -1;
        };
        const auto targetSelectCollection = [&](const std::string& name) {
            const int row = targetRowForName(name);
            if (row < 0) {
                return false;
            }
            const Rect rect = targetWs.OutlinerRowRect(targetPanel, row);
            UiInput rightDown;
            rightDown.time = targetTime + 0.05;
            rightDown.mouseX = rect.center().x;
            rightDown.mouseY = rect.center().y;
            rightDown.mousePressedRight = true;
            targetTime = rightDown.time;
            (void)targetWs.Update(rightDown);
            UiInput rightUp = rightDown;
            rightUp.time = targetTime + 0.05;
            rightUp.mousePressedRight = false;
            rightUp.mouseReleasedRight = true;
            targetTime = rightUp.time;
            (void)targetWs.Update(rightUp);
            const Rect selectAllItem = targetWs.ActionMenuItemRect(
                static_cast<int>(OutlinerAction::SelectAll));
            if (!targetWs.ActionMenuOpen() || selectAllItem.w <= 1.0f) {
                return false;
            }
            targetClick(selectAllItem.center().x, selectAllItem.center().y);
            return true;
        };
        targetAdvance(0.0);
        (void)targetWs.SelectSceneAction(targetPanel, "Walk");
        const bool targetSceneLoaded = targetsSceneSaved && targetPanel >= 0 &&
                                       targetWs.SceneObjectCount(targetPanel) == 4;
        (void)targetWs.CreateSceneAction(targetPanel, "Walk");
        const Rect targetTimeline = targetWs.SceneActionTimelineRect(targetPanel);
        const Rect targetKeyButton = targetWs.SceneActionControlRect(targetPanel, "key");
        const auto targetSetPosition = [&](int objectId, float x) {
            (void)targetWs.SetSceneObjectTransformForPreview(
                targetPanel, objectId, {x, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
                {1.0f, 1.0f, 1.0f});
        };
        const auto targetScrub = [&](float frame) {
            targetClick(targetTimeline.x + targetTimeline.w * (frame / 120.0f),
                        targetTimeline.y + 2.0f);
        };
        const auto targetInsertKey = [&]() {
            targetClick(targetKeyButton.center().x, targetKeyButton.center().y);
        };

        // Collection -> 选择全部 selects 父物体, 子物体 and 嵌套物体 (not 外部物体).
        const bool targetGroupSelected = targetSelectCollection("角色组");
        targetSetPosition(targetParent, 1.0f);
        targetSetPosition(targetChild, 1.0f);
        targetSetPosition(targetNestedObject, 1.0f);
        targetScrub(0.0f);
        targetInsertKey();
        targetScrub(24.0f);
        targetSetPosition(targetParent, 5.0f);
        targetSetPosition(targetChild, 5.0f);
        targetSetPosition(targetNestedObject, 5.0f);
        targetInsertKey();

        // Give the outsider its own track so playback-target isolation is observable.
        const bool targetOutsideSelected = targetSelectCollection("外部");
        targetScrub(0.0f);
        targetSetPosition(targetOutsider, 2.0f);
        targetInsertKey();
        targetScrub(24.0f);
        targetSetPosition(targetOutsider, 7.0f);
        targetInsertKey();
        const auto targetContains = [](const std::vector<int>& ids, int id) {
            return std::find(ids.begin(), ids.end(), id) != ids.end();
        };

        targetSetPosition(targetParent, 50.0f);
        targetSetPosition(targetChild, 50.0f);
        targetSetPosition(targetNestedObject, 50.0f);
        targetSetPosition(targetOutsider, 50.0f);
        const bool collectionPlayed =
            targetWs.PlaySceneActionOnCollection(targetPanel, "Walk", targetGroup);
        const std::vector<int> collectionTargets =
            targetWs.SceneActionPlaybackTargets(targetPanel);
        check(targetSceneLoaded && collectionPlayed &&
                  targetContains(collectionTargets, targetParent) &&
                  targetContains(collectionTargets, targetChild) &&
                  targetContains(collectionTargets, targetNestedObject) &&
                  !targetContains(collectionTargets, targetOutsider) &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetParent).x - 1.0f) <
                      0.01f &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetChild).x - 1.0f) <
                      0.01f &&
                  std::fabs(
                      targetWs.SceneObjectPosition(targetPanel, targetNestedObject).x -
                      1.0f) < 0.01f &&
                  std::fabs(
                      targetWs.SceneObjectPosition(targetPanel, targetOutsider).x - 50.0f) <
                      0.01f,
              "PlaySceneActionOnCollection plays every object in the collection and nested collections, including child objects, but not outsiders");
        targetAdvance(0.25);
        targetAdvance(0.25);
        check(std::fabs(targetWs.SceneObjectPosition(targetPanel, targetParent).x - 2.0f) <
                  0.08f &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetChild).x - 2.0f) <
                      0.08f &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetOutsider).x - 50.0f) <
                      0.01f,
              "collection playback advances the collection's object tracks while ignoring outsiders");
        targetWs.StopSceneAction(targetPanel);

        targetSetPosition(targetNestedObject, 50.0f);
        targetSetPosition(targetOutsider, 50.0f);
        const bool manualPlayed = targetWs.PlaySceneActionOnObjects(
            targetPanel, "Walk", {targetParent, targetOutsider});
        const std::vector<int> manualTargets =
            targetWs.SceneActionPlaybackTargets(targetPanel);
        check(manualPlayed && targetContains(manualTargets, targetParent) &&
                  targetContains(manualTargets, targetChild) &&
                  targetContains(manualTargets, targetOutsider) &&
                  !targetContains(manualTargets, targetNestedObject) &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetParent).x - 1.0f) <
                      0.01f &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetChild).x - 1.0f) <
                      0.01f &&
                  std::fabs(
                      targetWs.SceneObjectPosition(targetPanel, targetOutsider).x - 2.0f) <
                      0.01f &&
                  std::fabs(
                      targetWs.SceneObjectPosition(targetPanel, targetNestedObject).x - 50.0f) <
                      0.01f,
              "PlaySceneActionOnObjects plays manually supplied objects, recursively includes their children, and leaves other objects alone");
        targetWs.StopSceneAction(targetPanel);

        targetSetPosition(targetParent, 50.0f);
        const bool childOnlyPlayed =
            targetWs.PlaySceneActionOnObject(targetPanel, "Walk", targetChild);
        const std::vector<int> childOnlyTargets =
            targetWs.SceneActionPlaybackTargets(targetPanel);
        check(childOnlyPlayed && targetContains(childOnlyTargets, targetChild) &&
                  !targetContains(childOnlyTargets, targetParent) &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetChild).x - 1.0f) <
                      0.01f &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetParent).x - 50.0f) <
                      0.01f,
              "playing a child object does not play its parent");
        targetWs.StopSceneAction(targetPanel);

        targetSetPosition(targetParent, 50.0f);
        targetSetPosition(targetNestedObject, 50.0f);
        const bool parentPlayed =
            targetWs.PlaySceneAction(targetPanel, "Walk", targetParent);
        const std::vector<int> parentTargets =
            targetWs.SceneActionPlaybackTargets(targetPanel);
        check(parentPlayed && targetContains(parentTargets, targetParent) &&
                  targetContains(parentTargets, targetChild) &&
                  !targetContains(parentTargets, targetNestedObject) &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetParent).x - 1.0f) <
                      0.01f &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetChild).x - 1.0f) <
                      0.01f &&
                  std::fabs(
                      targetWs.SceneObjectPosition(targetPanel, targetNestedObject).x - 50.0f) <
                      0.01f,
              "PlaySceneAction on a parent recursively plays all of its child objects");
        targetWs.StopSceneAction(targetPanel);

        // 3) The end-frame field uses the same select-all / digits / clamping
        // behavior as FPS, and changes the per-action playback range.
        const Rect endRect = targetWs.SceneActionControlRect(targetPanel, "end");
        targetClick(endRect.center().x, endRect.center().y);
        targetKeys({GLFW_KEY_A}, true);
        targetText("16");
        targetKeys({GLFW_KEY_ENTER});
        const bool endEdited = targetWs.SceneActionEndFrame(targetPanel) == 16 &&
                               targetWs.SceneActionEndFrameForAction(targetPanel, "Walk") ==
                                   16;
        targetClick(endRect.center().x, endRect.center().y);
        targetKeys({GLFW_KEY_A}, true);
        targetText("999");
        targetKeys({GLFW_KEY_ENTER});
        const bool endClampedHigh = targetWs.SceneActionEndFrame(targetPanel) == 120;
        targetClick(endRect.center().x, endRect.center().y);
        targetKeys({GLFW_KEY_A}, true);
        targetText("0");
        targetKeys({GLFW_KEY_ENTER});
        const bool endClampedLow = targetWs.SceneActionEndFrame(targetPanel) == 1;
        targetClick(endRect.center().x, endRect.center().y);
        targetKeys({GLFW_KEY_A}, true);
        targetText("abc");
        targetKeys({GLFW_KEY_ENTER});
        const bool endDigitsOnly = targetWs.SceneActionEndFrame(targetPanel) == 1;
        check(endRect.w > 1.0f && endEdited && endClampedHigh && endClampedLow &&
                  endDigitsOnly,
              "the action end-frame field accepts typed digits, clamps to 1..120, and ignores non-digits");
        (void)targetWs.SetSceneActionEndFrame(targetPanel, 24);
        const bool endApi =
            targetWs.SceneActionEndFrame(targetPanel) == 24 &&
            targetWs.SetSceneActionEndFrameForAction(targetPanel, "Walk", 18) &&
            targetWs.SceneActionEndFrameForAction(targetPanel, "Walk") == 18;
        (void)targetWs.SetSceneActionEndFrame(targetPanel, 24);
        check(endApi, "end-frame API stores a separate range for each named action");

        // 4) Playback loops at the configured end frame instead of at a key's
        // last frame or a hard-coded 48/120-frame duration.
        targetSetPosition(targetParent, 50.0f);
        targetSetPosition(targetChild, 50.0f);
        targetSetPosition(targetNestedObject, 50.0f);
        const bool loopStart =
            targetWs.PlaySceneActionOnCollection(targetPanel, "Walk", targetGroup);
        for (int i = 0; i < 6; ++i) {
            targetAdvance(0.25);
        }
        const float loopedPlayhead =
            static_cast<float>(targetWs.SceneActionPlayhead(targetPanel));
        check(loopStart && targetWs.SceneActionPlaying(targetPanel) &&
                  loopedPlayhead >= 0.0f && loopedPlayhead < 24.0f &&
                  std::fabs(targetWs.SceneObjectPosition(targetPanel, targetParent).x -
                            (1.0f + 4.0f * loopedPlayhead / 24.0f)) < 0.15f,
              "action playback wraps around at the custom end frame and samples the looped playhead");
        targetWs.StopSceneAction(targetPanel);

        (void)targetWs.SetSceneActionEndFrame(targetPanel, 120);
        (void)targetWs.PlaySceneActionOnCollection(targetPanel, "Walk", targetGroup);
        for (int i = 0; i < 12; ++i) {
            targetAdvance(0.25);
        }
        const double playheadBeforeShrink = targetWs.SceneActionPlayhead(targetPanel);
        (void)targetWs.SetSceneActionEndFrame(targetPanel, 24);
        check(playheadBeforeShrink > 24.0 &&
                  std::fabs(static_cast<float>(targetWs.SceneActionPlayhead(targetPanel)) -
                            24.0f) < 0.01f,
              "lowering the end frame below the playhead clamps the playhead to the new end");
        targetWs.StopSceneAction(targetPanel);
    }
