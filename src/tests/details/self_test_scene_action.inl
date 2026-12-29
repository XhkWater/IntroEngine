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

    {
        // Action clips are SceneDocument data now: they survive a JSON round
        // trip and the shared sampler drives transform and bone channels.
        SceneDocument clipDoc;
        const int clipRoot = clipDoc.AddEmptyObject(clipDoc.RootCollection());
        const int clipChild = clipDoc.AddEmptyObject(clipDoc.RootCollection());
        SceneObject* rootObject = clipDoc.FindObject(clipRoot);
        rootObject->name = "ClipRoot";
        clipDoc.FindObject(clipChild)->name = "ClipChild";
        clipDoc.FindObject(clipChild)->parentObjectId = clipRoot;
        SceneBone bone;
        bone.name = "Arm";
        rootObject->bones.push_back(bone);

        SceneActionClip walk;
        walk.name = "Walk";
        walk.fps = 30;
        walk.endFrame = 30;
        std::vector<std::vector<SceneActionKeyframe>> rootChannels(
            static_cast<size_t>(SceneActionChannelCountForBones(1)));
        rootChannels[0].push_back(
            {0, 1.0f, SceneActionInterpolation::Linear, 0, std::string()});
        rootChannels[0].push_back(
            {30, 31.0f, SceneActionInterpolation::Linear, 0, std::string()});
        rootChannels[4].push_back(
            {0, 0.0f, SceneActionInterpolation::Sine, 2, std::string()});
        rootChannels[4].push_back(
            {30, 90.0f, SceneActionInterpolation::Linear, 0, std::string()});
        rootChannels[9].push_back(
            {0, 0.0f, SceneActionInterpolation::Linear, 0, std::string()});
        rootChannels[9].push_back(
            {30, 60.0f, SceneActionInterpolation::Linear, 0, std::string()});
        walk.tracks[clipRoot] = std::move(rootChannels);
        std::vector<std::vector<SceneActionKeyframe>> childChannels(
            static_cast<size_t>(SceneActionChannelCountForBones(0)));
        childChannels[0].push_back(
            {0, 3.0f, SceneActionInterpolation::Linear, 0, std::string()});
        childChannels[0].push_back(
            {30, 6.0f, SceneActionInterpolation::Linear, 0, std::string()});
        walk.tracks[clipChild] = std::move(childChannels);
        clipDoc.Actions().push_back(std::move(walk));

        const std::filesystem::path clipPath =
            workRoot / L"action-runtime-roundtrip.iscene";
        const bool clipSaved = clipDoc.SaveToFile(clipPath);
        SceneDocument loadedClipDoc;
        const bool clipLoaded = loadedClipDoc.LoadFromFile(clipPath);
        const SceneActionClip* loadedWalk = loadedClipDoc.FindAction("Walk");
        const std::vector<int> subtree = loadedClipDoc.ObjectSubtreeIds(clipRoot);
        bool applied = false;
        if (loadedWalk != nullptr) {
            applied = SceneActionApplyToObjects(loadedClipDoc, *loadedWalk, 15.0, subtree);
        }
        const SceneObject* loadedRoot = loadedClipDoc.FindObject(clipRoot);
        const SceneObject* loadedChild = loadedClipDoc.FindObject(clipChild);
        const bool clipRoundTrip =
            clipSaved && clipLoaded && loadedWalk != nullptr &&
            loadedWalk->fps == 30 && loadedWalk->endFrame == 30 &&
            loadedWalk->tracks.size() == 2 && subtree.size() == 2 &&
            loadedWalk->tracks.count(clipRoot) == 1 &&
            loadedWalk->tracks.at(clipRoot).size() == 12 &&
            loadedWalk->tracks.at(clipRoot)[4].size() == 2 &&
            loadedWalk->tracks.at(clipRoot)[4][0].interpolation ==
                SceneActionInterpolation::Sine &&
            loadedWalk->tracks.at(clipRoot)[4][0].easing == 2;
        const float expectedRotationY =
            90.0f * static_cast<float>(SceneActionCurveFactor(
                        0.5, SceneActionInterpolation::Sine, 2, std::string()));
        check(clipRoundTrip,
              "action clips are saved with the scene and reload fps, range, channels and interpolation");
        check(applied && loadedRoot != nullptr && loadedChild != nullptr &&
                  std::fabs(loadedRoot->transform.position.x - 16.0f) < 0.01f &&
                  std::fabs(loadedRoot->transform.rotation.y - expectedRotationY) < 0.05f &&
                  std::fabs(loadedRoot->bones[0].rotation.x - 30.0f) < 0.01f &&
                  std::fabs(loadedChild->transform.position.x - 4.5f) < 0.01f,
              "runtime action sampling recursively drives transform and bone channels");
        (void)loadedClipDoc;
    }

    {
        // IE.h wiring: GameObject action methods and IE::Action helpers forward
        // the root object, clip name and loop flag to the host callbacks.
        SceneDocument apiDoc;
        const int apiRoot = apiDoc.AddEmptyObject(apiDoc.RootCollection());
        SceneActionClip apiClip;
        apiClip.name = "Walk";
        apiClip.tracks[apiRoot];
        apiDoc.Actions().push_back(std::move(apiClip));
        const int apiCollection = apiDoc.AddCollection(apiDoc.RootCollection());
        apiDoc.FindCollection(apiCollection)->name = "Group";
        struct ActionApiState {
            SceneDocument* doc = nullptr;
            int playingRoot = -1;
            int playCalls = 0;
            int stopCalls = 0;
            int stopAllCalls = 0;
            int collectionPlayCalls = 0;
            int collectionStopCalls = 0;
            int lastCollectionId = -1;
            bool lastLoop = false;
            bool lastRecursive = true;
            bool lastCollectionLoop = false;
        };
        static ActionApiState actionState;
        actionState = ActionApiState{};
        actionState.doc = &apiDoc;
        IE::Detail::GameObjectApi actionApi{};
        actionApi.PlayAction = [](int objectId, const char* actionName, bool loop,
                                  bool recursive) {
            if (actionState.doc == nullptr || actionName == nullptr ||
                actionState.doc->FindAction(actionName) == nullptr ||
                !actionState.doc->IsObject(objectId)) {
                return false;
            }
            actionState.playingRoot = objectId;
            actionState.lastLoop = loop;
            actionState.lastRecursive = recursive;
            actionState.playCalls += 1;
            return true;
        };
        actionApi.StopAction = [](int objectId) {
            if (actionState.playingRoot != objectId) {
                return false;
            }
            actionState.playingRoot = -1;
            actionState.stopCalls += 1;
            return true;
        };
        actionApi.IsActionPlaying = [](int objectId) {
            return actionState.playingRoot == objectId;
        };
        actionApi.HasAction = [](const char* actionName) {
            return actionState.doc != nullptr && actionName != nullptr &&
                   actionState.doc->FindAction(actionName) != nullptr;
        };
        actionApi.StopAllActions = []() {
            actionState.playingRoot = -1;
            actionState.stopAllCalls += 1;
        };
        actionApi.PlayActionCollection = [](int collectionId, const char* actionName,
                                            bool loop) {
            if (actionState.doc == nullptr || actionName == nullptr ||
                actionState.doc->FindAction(actionName) == nullptr ||
                !actionState.doc->IsCollection(collectionId)) {
                return false;
            }
            actionState.lastCollectionId = collectionId;
            actionState.lastCollectionLoop = loop;
            actionState.collectionPlayCalls += 1;
            return true;
        };
        actionApi.StopActionCollection = [](int collectionId) {
            if (actionState.doc == nullptr ||
                !actionState.doc->IsCollection(collectionId)) {
                return false;
            }
            actionState.lastCollectionId = collectionId;
            actionState.collectionStopCalls += 1;
            return true;
        };
        actionApi.FindCollection = [](const char* name, int) -> int {
            if (actionState.doc == nullptr || name == nullptr) {
                return -1;
            }
            for (const SceneCollection& collection : actionState.doc->Collections()) {
                if (collection.name == name) {
                    return collection.id;
                }
            }
            return -1;
        };
        const IE::Detail::GameObjectApi* previousActionApi =
            IE::Detail::g_gameObjectApi;
        IE::Detail::g_gameObjectApi = &actionApi;
        const IE::GameObject handle(apiRoot);
        const bool playViaObject =
            handle.PlayAction("Walk", false) && actionState.playCalls == 1 &&
            actionState.playingRoot == apiRoot && !actionState.lastLoop &&
            actionState.lastRecursive &&
            handle.IsActionPlaying();
        const bool stopViaAction = IE::Action::IsPlaying(handle) &&
                                   IE::Action::Stop(handle) &&
                                   actionState.stopCalls == 1 &&
                                   !handle.IsActionPlaying();
        const bool playViaNamespace =
            IE::Action::Play(handle, "Walk") && actionState.lastLoop &&
            actionState.lastRecursive &&
            handle.IsActionPlaying();
        const bool nonRecursiveForwarded =
            IE::Action::Play(handle, "Walk", true, false) &&
            actionState.playCalls == 3 && !actionState.lastRecursive;
        const bool hasClip =
            IE::Action::Exists("Walk") && !IE::Action::Exists("Missing");
        const bool invalidPlay = !handle.PlayAction("Missing") &&
                                 !handle.PlayAction("");
        const bool collectionById =
            IE::Action::PlayCollection(apiCollection, "Walk", false) &&
            actionState.collectionPlayCalls == 1 &&
            actionState.lastCollectionId == apiCollection &&
            !actionState.lastCollectionLoop &&
            IE::Action::StopCollection(apiCollection) &&
            actionState.collectionStopCalls == 1;
        const bool collectionByName =
            IE::Action::PlayCollection("Group", "Walk") &&
            actionState.collectionPlayCalls == 2 &&
            actionState.lastCollectionId == apiCollection &&
            actionState.lastCollectionLoop &&
            IE::Action::StopCollection("Group") &&
            actionState.collectionStopCalls == 2;
        const bool invalidCollection =
            !IE::Action::PlayCollection("Missing", "Walk") &&
            !IE::Action::PlayCollection(-1, "Walk") &&
            actionState.collectionPlayCalls == 2;
        IE::Action::StopAll();
        const bool stopAllWorked = actionState.stopAllCalls == 1 &&
                                   !IE::Action::IsPlaying(handle);
        IE::Detail::g_gameObjectApi = previousActionApi;
        check(playViaObject && stopViaAction && playViaNamespace && hasClip &&
                  invalidPlay && stopAllWorked && nonRecursiveForwarded &&
                  collectionById && collectionByName && invalidCollection,
              "IE::Action and GameObject methods forward recursive play, collection play/stop and queries to the host");
    }

    {
        // A user script using the new action API must compile through the
        // generated glue (this also checks kScriptApiVersion matching).
        const std::filesystem::path actionScriptRoot =
            workRoot / L"action-script-project";
        std::error_code actionEc;
        std::filesystem::create_directories(
            actionScriptRoot / L"Assets" / L"Scripts", actionEc);
        {
            std::ofstream file(actionScriptRoot / L"Assets" / L"Scripts" /
                                   L"ActionProbe.cpp",
                               std::ios::binary | std::ios::trunc);
            file << "class ActionProbe : public IE::Component {\n"
                    "public:\n"
                    "    IE_FIELD std::string clip = \"Walk\";\n"
                    "    void Start() {\n"
                    "        IE::GameObject target = IE::Scene::FindObject(\"Cube\");\n"
                    "        if (target.PlayAction(clip)) target.StopAction();\n"
                    "        if (IE::Action::Play(target, clip, false)) IE::Action::Stop(target);\n"
                    "        if (IE::Action::Play(target, clip, true, false)) target.StopAction();\n"
                    "        (void)IE::Action::PlayCollection(\"Group\", clip, false);\n"
                    "        (void)IE::Action::StopCollection(\"Group\");\n"
                    "        (void)IE::Action::Exists(clip);\n"
                    "        (void)IE::Action::IsPlaying(target);\n"
                    "        IE::Action::StopAll();\n"
                    "    }\n"
                    "};\n";
        }
        SceneDocument actionScriptDoc;
        const int probeObject =
            actionScriptDoc.AddCubeObject(actionScriptDoc.RootCollection());
        SceneScriptInstance probe;
        probe.path = "Assets/Scripts/ActionProbe.cpp";
        probe.className = "ActionProbe";
        actionScriptDoc.FindObject(probeObject)->scripts.push_back(probe);
        const ScriptBuildResult actionScriptBuild =
            CompileProjectScripts(actionScriptRoot, actionScriptDoc);
        check(actionScriptBuild.success && actionScriptBuild.didCompile,
              "a user script using IE::Action compiles against the runtime API");
    }

    {
        // End-to-end: the hidden player ticks a real compiled script that
        // starts clips by name. The runtime must apply frame 0 immediately,
        // recurse into children, drive looping and finish non-looping clips.
        const std::filesystem::path actionProject =
            tempRoot / L"action-player-e2e";
        std::error_code actionEc;
        std::filesystem::remove_all(actionProject, actionEc);
        std::filesystem::create_directories(
            actionProject / L"Assets" / L"Scenes", actionEc);
        std::filesystem::create_directories(
            actionProject / L"Assets" / L"Scripts", actionEc);
        {
            std::ofstream meta(actionProject / L"project.intro",
                               std::ios::binary | std::ios::trunc);
            meta << "{\n  \"name\": \"ActionApiCheck\",\n"
                    "  \"defaultScene\": \"Assets/Scenes/Main.iscene\"\n}\n";
        }
        const std::filesystem::path actionScriptPath =
            actionProject / L"Assets" / L"Scripts" / L"ActionPlaybackProbe.cpp";
        {
            std::ofstream file(actionScriptPath, std::ios::binary | std::ios::trunc);
            file << "class ActionPlaybackProbe : public IE::Component {\n"
                    "public:\n"
                    "    int frames = 0;\n"
                    "    void Start() {\n"
                    "        IE::GameObject root = IE::Scene::FindObject(\"ClipRoot\");\n"
                    "        IE::GameObject child = IE::Scene::FindObject(\"ClipChild\");\n"
                    "        IE::GameObject fast = IE::Scene::FindObject(\"FastRoot\");\n"
                    "        IE::GameObject spin = IE::Scene::FindObject(\"SpinRoot\");\n"
                    "        IE::Debug::Info(\"WALK_PLAY \" + std::to_string(root.PlayAction(\"Walk\", false)));\n"
                    "        IE::Debug::Info(\"WALK_FRAME0 \" + std::to_string(root.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(child.GetComponent<IE::Transform>()->position.x));\n"
                    "        IE::Debug::Info(\"FAST_PLAY \" + std::to_string(fast.PlayAction(\"Fast\", false)));\n"
                    "        IE::Debug::Info(\"SPIN_PLAY \" + std::to_string(spin.PlayAction(\"Spin\", true)));\n"
                    "        IE::GameObject groupA = IE::Scene::FindObject(\"GroupA\");\n"
                    "        IE::GameObject groupChild = IE::Scene::FindObject(\"GroupChild\");\n"
                    "        IE::GameObject groupB = IE::Scene::FindObject(\"GroupB\");\n"
                    "        const bool groupPlayed = IE::Action::PlayCollection(\"Group\", \"GroupMove\", false);\n"
                    "        IE::Debug::Info(\"GROUP_PLAY \" + std::to_string(groupPlayed));\n"
                    "        IE::Debug::Info(\"GROUP_FRAME0 \" + std::to_string(groupA.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(groupChild.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(groupB.GetComponent<IE::Transform>()->position.x));\n"
                    "    }\n"
                    "    void Update() {\n"
                    "        frames += 1;\n"
                    "        IE::GameObject root = IE::Scene::FindObject(\"ClipRoot\");\n"
                    "        IE::GameObject child = IE::Scene::FindObject(\"ClipChild\");\n"
                    "        if (frames == 1) {\n"
                    "            IE::Debug::Info(\"WALK_FRAME1 \" + std::to_string(root.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(child.GetComponent<IE::Transform>()->position.x));\n"
                    "            const bool stopped = root.StopAction();\n"
                    "            const bool stillPlaying = root.IsActionPlaying();\n"
                    "            IE::Debug::Info(\"WALK_STOP \" + std::to_string(stopped) + \" \" + std::to_string(stillPlaying));\n"
                    "        }\n"
                    "        if (frames == 2) {\n"
                    "            IE::GameObject shallow = IE::Scene::FindObject(\"ShallowRoot\");\n"
                    "            IE::GameObject shallowChild = IE::Scene::FindObject(\"ShallowChild\");\n"
                    "            shallow.GetComponent<IE::Transform>()->position.x = 0.0f;\n"
                    "            shallowChild.GetComponent<IE::Transform>()->position.x = 0.0f;\n"
                    "            const bool shallowPlayed = shallow.PlayAction(\"Shallow\", false, false);\n"
                    "            IE::Debug::Info(\"SHALLOW_NOW \" + std::to_string(shallowPlayed) + \" \" + std::to_string(shallow.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(shallowChild.GetComponent<IE::Transform>()->position.x));\n"
                    "        }\n"
                    "        if (frames == 3) {\n"
                    "            IE::GameObject shallow = IE::Scene::FindObject(\"ShallowRoot\");\n"
                    "            IE::GameObject shallowChild = IE::Scene::FindObject(\"ShallowChild\");\n"
                    "            IE::Debug::Info(\"SHALLOW_NEXT \" + std::to_string(shallow.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(shallowChild.GetComponent<IE::Transform>()->position.x));\n"
                    "            shallow.StopAction();\n"
                    "            shallowChild.GetComponent<IE::Transform>()->position.x = 0.0f;\n"
                    "            const bool recursivePlayed = shallow.PlayAction(\"Shallow\", false, true);\n"
                    "            IE::Debug::Info(\"SHALLOW_REC \" + std::to_string(recursivePlayed) + \" \" + std::to_string(shallow.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(shallowChild.GetComponent<IE::Transform>()->position.x));\n"
                    "            shallow.StopAction();\n"
                    "        }\n"
                    "        if (frames == 20) {\n"
                    "            IE::GameObject fast = IE::Scene::FindObject(\"FastRoot\");\n"
                    "            IE::GameObject spin = IE::Scene::FindObject(\"SpinRoot\");\n"
                    "            IE::Debug::Info(\"END fast=\" + std::to_string(fast.IsActionPlaying()) + \" fastx=\" + std::to_string(fast.GetComponent<IE::Transform>()->position.x) + \" spin=\" + std::to_string(spin.IsActionPlaying()) + \" spinx=\" + std::to_string(spin.GetComponent<IE::Transform>()->position.x));\n"
                    "            IE::GameObject groupA = IE::Scene::FindObject(\"GroupA\");\n"
                    "            IE::GameObject groupChild = IE::Scene::FindObject(\"GroupChild\");\n"
                    "            IE::GameObject groupB = IE::Scene::FindObject(\"GroupB\");\n"
                    "            IE::Debug::Info(\"GROUP_END \" + std::to_string(groupA.IsActionPlaying()) + \" \" + std::to_string(groupB.IsActionPlaying()) + \" \" + std::to_string(groupA.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(groupChild.GetComponent<IE::Transform>()->position.x) + \" \" + std::to_string(groupB.GetComponent<IE::Transform>()->position.x));\n"
                    "            const bool groupStopped = IE::Action::StopCollection(\"Group\");\n"
                    "            const bool groupAStill = groupA.IsActionPlaying();\n"
                    "            const bool groupBStill = groupB.IsActionPlaying();\n"
                    "            IE::Debug::Info(\"GROUP_STOP \" + std::to_string(groupStopped) + \" \" + std::to_string(groupAStill) + \" \" + std::to_string(groupBStill));\n"
                    "        }\n"
                    "    }\n"
                    "};\n";
        }
        SceneDocument actionE2eDoc;
        const int e2eCollection = actionE2eDoc.RootCollection();
        const int clipRoot = actionE2eDoc.AddEmptyObject(e2eCollection);
        const int clipChild = actionE2eDoc.AddEmptyObject(e2eCollection);
        const int fastRoot = actionE2eDoc.AddEmptyObject(e2eCollection);
        const int spinRoot = actionE2eDoc.AddEmptyObject(e2eCollection);
        const int shallowRoot = actionE2eDoc.AddEmptyObject(e2eCollection);
        const int shallowChild = actionE2eDoc.AddEmptyObject(e2eCollection);
        const int groupCollection = actionE2eDoc.AddCollection(e2eCollection);
        const int groupA = actionE2eDoc.AddEmptyObject(groupCollection);
        const int groupChild = actionE2eDoc.AddEmptyObject(groupCollection);
        const int groupB = actionE2eDoc.AddEmptyObject(groupCollection);
        actionE2eDoc.AddCameraObject(e2eCollection);
        actionE2eDoc.FindCollection(groupCollection)->name = "Group";
        actionE2eDoc.FindObject(clipRoot)->name = "ClipRoot";
        actionE2eDoc.FindObject(clipChild)->name = "ClipChild";
        actionE2eDoc.FindObject(clipChild)->parentObjectId = clipRoot;
        actionE2eDoc.FindObject(fastRoot)->name = "FastRoot";
        actionE2eDoc.FindObject(spinRoot)->name = "SpinRoot";
        actionE2eDoc.FindObject(shallowRoot)->name = "ShallowRoot";
        actionE2eDoc.FindObject(shallowChild)->name = "ShallowChild";
        actionE2eDoc.FindObject(shallowChild)->parentObjectId = shallowRoot;
        actionE2eDoc.FindObject(groupA)->name = "GroupA";
        actionE2eDoc.FindObject(groupChild)->name = "GroupChild";
        actionE2eDoc.FindObject(groupChild)->parentObjectId = groupA;
        actionE2eDoc.FindObject(groupB)->name = "GroupB";
        SceneScriptInstance actionProbe;
        actionProbe.path = "Assets/Scripts/ActionPlaybackProbe.cpp";
        actionProbe.className = "ActionPlaybackProbe";
        actionE2eDoc.FindObject(clipRoot)->scripts.push_back(actionProbe);
        const auto addConstantTrack = [&](SceneActionClip& clip, int objectId,
                                          int channel, float value) {
            clip.tracks[objectId].resize(
                static_cast<size_t>(SceneActionChannelCountForBones(0)));
            clip.tracks[objectId][channel].push_back(
                {0, value, SceneActionInterpolation::Linear, 0, std::string()});
            clip.tracks[objectId][channel].push_back(
                {clip.endFrame, value, SceneActionInterpolation::Linear, 0,
                 std::string()});
        };
        SceneActionClip walkClip;
        walkClip.name = "Walk";
        walkClip.fps = 24;
        walkClip.endFrame = 120;
        addConstantTrack(walkClip, clipRoot, 0, 42.0f);
        addConstantTrack(walkClip, clipChild, 0, 7.0f);
        SceneActionClip fastClip;
        fastClip.name = "Fast";
        fastClip.fps = 240;
        fastClip.endFrame = 1;
        addConstantTrack(fastClip, fastRoot, 0, 5.0f);
        SceneActionClip spinClip;
        spinClip.name = "Spin";
        spinClip.fps = 240;
        spinClip.endFrame = 1;
        addConstantTrack(spinClip, spinRoot, 0, 9.0f);
        SceneActionClip shallowClip;
        shallowClip.name = "Shallow";
        shallowClip.fps = 24;
        shallowClip.endFrame = 120;
        addConstantTrack(shallowClip, shallowRoot, 0, 21.0f);
        addConstantTrack(shallowClip, shallowChild, 0, 22.0f);
        SceneActionClip groupClip;
        groupClip.name = "GroupMove";
        groupClip.fps = 24;
        groupClip.endFrame = 120;
        addConstantTrack(groupClip, groupA, 0, 11.0f);
        addConstantTrack(groupClip, groupChild, 0, 12.0f);
        addConstantTrack(groupClip, groupB, 0, 13.0f);
        actionE2eDoc.Actions().push_back(std::move(walkClip));
        actionE2eDoc.Actions().push_back(std::move(fastClip));
        actionE2eDoc.Actions().push_back(std::move(spinClip));
        actionE2eDoc.Actions().push_back(std::move(shallowClip));
        actionE2eDoc.Actions().push_back(std::move(groupClip));
        const std::filesystem::path actionScenePath =
            actionProject / L"Assets" / L"Scenes" / L"Main.iscene";
        const bool actionE2eSaved = actionE2eDoc.SaveToFile(actionScenePath);
        const ScriptBuildResult actionE2eBuild =
            CompileProjectScripts(actionProject, actionE2eDoc);
        const int actionE2eExit =
            actionE2eBuild.success
                ? RunPlayer(actionProject, true, 30, std::filesystem::path(), false)
                : -1;
        std::ifstream actionRunLog(actionProject / L".intro_build" / L"run.log",
                                   std::ios::binary);
        const std::string actionRunText((std::istreambuf_iterator<char>(actionRunLog)),
                                        std::istreambuf_iterator<char>());
        const auto hasRunText = [&](const char* text) {
            return actionRunText.find(text) != std::string::npos;
        };
        const bool actionE2eStarted =
            hasRunText("WALK_PLAY 1") &&
            hasRunText("WALK_FRAME0 42.000000 7.000000") &&
            hasRunText("FAST_PLAY 1") && hasRunText("SPIN_PLAY 1");
        const bool actionE2eWalk =
            hasRunText("WALK_FRAME1 42.000000 7.000000") &&
            hasRunText("WALK_STOP 1 0");
        const bool actionE2eEnd =
            hasRunText("END fast=0 fastx=5.000000 spin=1 spinx=9.000000");
        const bool actionE2eShallow =
            hasRunText("SHALLOW_NOW 1 21.000000 0.000000") &&
            hasRunText("SHALLOW_NEXT 21.000000 0.000000") &&
            hasRunText("SHALLOW_REC 1 21.000000 22.000000");
        const bool actionE2eCollection =
            hasRunText("GROUP_PLAY 1") &&
            hasRunText("GROUP_FRAME0 11.000000 12.000000 13.000000") &&
            hasRunText("GROUP_END 1 1 11.000000 12.000000 13.000000") &&
            hasRunText("GROUP_STOP 1 0 0");
        check(actionE2eSaved && actionE2eBuild.success && actionE2eExit == 0 &&
                  actionE2eStarted && actionE2eWalk && actionE2eEnd &&
                  actionE2eShallow && actionE2eCollection,
              "player runtime recursively plays clips, honors recursive=false, plays/stops collections, finishes non-looping clips and keeps looping clips alive");
    }
