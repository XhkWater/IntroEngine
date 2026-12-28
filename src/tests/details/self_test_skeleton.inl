    // Skeleton pose propagation, automatic skinning, and Blender-style pose mode.
    {
        const auto skeletonTransformPoint = [](const Mat4& matrix, const Vec3& p) {
            return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y +
                            matrix.m[0][2] * p.z + matrix.m[0][3],
                        matrix.m[1][0] * p.x + matrix.m[1][1] * p.y +
                            matrix.m[1][2] * p.z + matrix.m[1][3],
                        matrix.m[2][0] * p.x + matrix.m[2][1] * p.y +
                            matrix.m[2][2] * p.z + matrix.m[2][3]};
        };
        const auto skeletonNear = [](const Vec3& a, const Vec3& b,
                                     float tolerance = 0.001f) {
            return std::fabs(a.x - b.x) <= tolerance &&
                   std::fabs(a.y - b.y) <= tolerance &&
                   std::fabs(a.z - b.z) <= tolerance;
        };
        SceneBone rootBone;
        rootBone.name = "根骨骼";
        rootBone.head = {0.0f, 0.0f, -1.0f};
        rootBone.tail = {0.0f, 0.0f, 0.0f};
        SceneBone childBone;
        childBone.name = "子骨骼";
        childBone.parent = 0;
        childBone.head = {0.0f, 0.0f, 0.0f};
        childBone.tail = {0.0f, 0.0f, 1.0f};
        std::vector<SceneBone> skeleton{rootBone, childBone};
        const std::vector<Mat4> restPoses = SceneBonePoseMatrices(skeleton);
        bool restIdentity = restPoses.size() == 2;
        for (const Mat4& pose : restPoses) {
            restIdentity = restIdentity && Mat4IsIdentity(pose);
        }
        skeleton[0].rotation = {90.0f, 0.0f, 0.0f};
        const std::vector<Mat4> parentPoses = SceneBonePoseMatrices(skeleton);
        const Vec3 carriedHead =
            skeletonTransformPoint(parentPoses[1], skeleton[1].head);
        const Vec3 carriedTail =
            skeletonTransformPoint(parentPoses[1], skeleton[1].tail);
        check(restIdentity && skeletonNear(carriedHead, {0.0f, -1.0f, -1.0f}) &&
                  skeletonNear(carriedTail, {0.0f, -2.0f, -1.0f}),
              "posing a parent bone carries its child bone's head and tail");

        skeleton[0].rotation = {0.0f, 0.0f, 0.0f};
        skeleton[1].rotation = {90.0f, 0.0f, 0.0f};
        const std::vector<Mat4> childPoses = SceneBonePoseMatrices(skeleton);
        check(skeletonNear(skeletonTransformPoint(childPoses[1], skeleton[1].head),
                           {0.0f, 0.0f, 0.0f}) &&
                  skeletonNear(skeletonTransformPoint(childPoses[1], skeleton[1].tail),
                               {0.0f, -1.0f, 0.0f}),
              "a child bone rotates around its own rest head");

        SceneObject skinned;
        skinned.id = 7;
        skinned.name = "蒙皮立方体";
        skinned.mesh = MakeCubeSceneMesh();
        skinned.bones = {rootBone, childBone};
        skinned.bones[0].rotation = {90.0f, 0.0f, 0.0f};
        const std::vector<Vec3> posedRoot = SceneDeformedMeshVertices(skinned);
        bool rootDeformsEntireMesh =
            posedRoot.size() == skinned.mesh->vertices.size();
        for (size_t i = 0; i < posedRoot.size() && rootDeformsEntireMesh; ++i) {
            const Vec3& rest = skinned.mesh->vertices[i];
            // Root bone pivot is (0, 0, -1): rotate around X by +90 degrees.
            rootDeformsEntireMesh =
                skeletonNear(posedRoot[i], {rest.x, -(rest.z + 1.0f), rest.y - 1.0f});
        }
        check(rootDeformsEntireMesh,
              "rotating the root bone carries its own vertices and the child-bound vertices through the child bone");

        skinned.bones[0].rotation = {0.0f, 0.0f, 0.0f};
        skinned.bones[1].rotation = {90.0f, 0.0f, 0.0f};
        const std::vector<Vec3> posedChild = SceneDeformedMeshVertices(skinned);
        bool childDeformsUpperVertices = posedChild.size() == skinned.mesh->vertices.size();
        bool lowerStayed = false;
        bool upperMoved = false;
        for (size_t i = 0; i < posedChild.size() && childDeformsUpperVertices; ++i) {
            const Vec3& rest = skinned.mesh->vertices[i];
            if (rest.z < -0.1f) {
                lowerStayed = lowerStayed || skeletonNear(posedChild[i], rest);
            } else if (rest.z > 0.1f) {
                upperMoved = upperMoved ||
                             skeletonNear(posedChild[i], {rest.x, -rest.z, rest.y});
            }
        }
        check(childDeformsUpperVertices && lowerStayed && upperMoved,
              "posing only a child bone deforms the vertices nearest it without moving the parent's vertices");

        SceneDocument skeletonDoc;
        const int skeletonCube = skeletonDoc.AddCubeObject(skeletonDoc.RootCollection());
        SceneObject* skeletonObject = skeletonDoc.FindObject(skeletonCube);
        skeletonObject->bones = skinned.bones;
        skeletonObject->bones[0].rotation = {25.0f, 10.0f, 0.0f};
        const std::filesystem::path skeletonPath = workRoot / L"skeleton.iscene";
        SceneDocument reloadedSkeleton;
        const bool skeletonSaved =
            skeletonDoc.SaveToFile(skeletonPath) &&
            reloadedSkeleton.LoadFromFile(skeletonPath);
        const SceneObject* reloadedObject =
            reloadedSkeleton.FindObject(skeletonCube);
        check(skeletonSaved && reloadedObject && reloadedObject->bones.size() == 2 &&
                  reloadedObject->bones[1].parent == 0 &&
                  skeletonNear(reloadedObject->bones[0].rotation,
                               {25.0f, 10.0f, 0.0f}),
              "bone hierarchy and pose rotations survive saving and reloading the scene");

        // Reparenting keeps rest coordinates, rejects parent cycles, and is
        // exposed as a scene-outliner style tree with a parent chooser.
        std::vector<SceneBone> reparented = skinned.bones;
        reparented[1].rotation = {0.0f, 0.0f, 0.0f};
        const bool cycleRejected = !SceneBoneSetParent(reparented, 0, 1) &&
                                   reparented[0].parent == -1;
        const bool detached = SceneBoneSetParent(reparented, 1, -1) &&
                              reparented[1].parent == -1 &&
                              skeletonNear(reparented[1].head, skinned.bones[1].head) &&
                              skeletonNear(reparented[1].tail, skinned.bones[1].tail);
        reparented[0].rotation = {90.0f, 0.0f, 0.0f};
        const std::vector<Mat4> detachedPoses = SceneBonePoseMatrices(reparented);
        const bool detachedIgnoresFormerParent =
            skeletonNear(skeletonTransformPoint(detachedPoses[1], reparented[1].tail),
                         {0.0f, 0.0f, 1.0f});
        const bool attachedAgain = SceneBoneSetParent(reparented, 1, 0) &&
                                   reparented[1].parent == 0;
        check(cycleRejected && detached && detachedIgnoresFormerParent && attachedAgain,
              "骨骼可重新设置父子级，阻止循环，并立即按新父子关系传递姿态");

        if (fontOk) {
            EditorWorkspace treeWs(fonts, workRoot);
            treeWs.SetViewport(1280.0f, 800.0f, 1.0f);
            treeWs.SetTheme(MakeTheme(true));
            const int treePanel = treeWs.OpenSceneEditor(skeletonPath);
            double treeTime = 100.0;
            float treeMouseX = 16.0f;
            float treeMouseY = 16.0f;
            const auto treeUpdate = [&](UiInput in) {
                in.time = treeTime;
                in.mouseX = treeMouseX;
                in.mouseY = treeMouseY;
                treeTime += 0.05;
                (void)treeWs.Update(in);
            };
            const auto treeClick = [&](const Rect& rect) {
                if (rect.w <= 1.0f || rect.h <= 1.0f) {
                    return;
                }
                treeMouseX = rect.center().x;
                treeMouseY = rect.center().y;
                UiInput down;
                down.mouseDown = true;
                down.mousePressed = true;
                treeUpdate(down);
                UiInput up;
                up.mouseReleased = true;
                treeUpdate(up);
            };
            treeUpdate(UiInput{});
            int treeRow = -1;
            for (int row = 0; row < treeWs.OutlinerRowCount(treePanel); ++row) {
                if (treeWs.OutlinerRowId(treePanel, row) == skeletonCube) {
                    treeRow = row;
                }
            }
            if (treeRow >= 0) {
                treeClick(treeWs.OutlinerRowRect(treePanel, treeRow));
            }
            treeUpdate(UiInput{});
            Rect childRow = treeWs.SceneBoneRowRect(treePanel, 1);
            const Rect treeProp = treeWs.ScenePropertiesRect(treePanel);
            for (int attempt = 0; attempt < 40; ++attempt) {
                childRow = treeWs.SceneBoneRowRect(treePanel, 1);
                if (childRow.w > 1.0f && childRow.h > 1.0f &&
                    childRow.y >= treeProp.y + 34.0f &&
                    childRow.bottom() <= treeProp.bottom() - 1.0f) {
                    break;
                }
                treeMouseX = treeProp.center().x;
                treeMouseY = treeProp.center().y;
                UiInput wheel;
                wheel.scrollY = childRow.y < treeProp.y + 34.0f ? 1.0f : -1.0f;
                treeUpdate(wheel);
            }
            treeClick(childRow);
            Rect parentButton = treeWs.SceneBoneParentButtonRect(treePanel);
            for (int attempt = 0; attempt < 40; ++attempt) {
                parentButton = treeWs.SceneBoneParentButtonRect(treePanel);
                if (parentButton.w > 1.0f && parentButton.h > 1.0f &&
                    parentButton.y >= treeProp.y + 34.0f &&
                    parentButton.bottom() <= treeProp.bottom() - 1.0f) {
                    break;
                }
                treeMouseX = treeProp.center().x;
                treeMouseY = treeProp.center().y;
                UiInput wheel;
                wheel.scrollY = parentButton.y < treeProp.y + 34.0f ? 1.0f : -1.0f;
                treeUpdate(wheel);
            }
            treeClick(parentButton);
            const bool pickerOpen = treeWs.BoneParentPickerOpen() &&
                                    treeWs.PropertyPopupItemCount() == 2 &&
                                    treeWs.PropertyPopupItemLabelAt(0) == "设为根骨骼" &&
                                    treeWs.PropertyPopupItemLabelAt(1) == "根骨骼";
            const Rect rootOption = treeWs.PropertyPopupItemRect(0);
            treeClick(rootOption);
            int parentAfterRoot = 0;
            const bool unparented =
                treeWs.SceneObjectBoneParent(treePanel, skeletonCube, 1, &parentAfterRoot) &&
                parentAfterRoot == -1;
            treeClick(treeWs.SceneBoneParentButtonRect(treePanel));
            const bool pickerReopened = treeWs.BoneParentPickerOpen() &&
                                        treeWs.PropertyPopupItemCount() == 2;
            treeClick(treeWs.PropertyPopupItemRect(1));
            int parentAfterAttach = -1;
            const bool reparentedThroughUi =
                treeWs.SceneObjectBoneParent(treePanel, skeletonCube, 1, &parentAfterAttach) &&
                parentAfterAttach == 0;
            check(pickerOpen && unparented && pickerReopened && reparentedThroughUi,
                  "骨骼树和父级选择器可在属性面板中解除 / 重新设置父骨骼");
        }

        if (fontOk) {
            EditorWorkspace poseWs(fonts, workRoot);
            poseWs.SetViewport(1280.0f, 800.0f, 1.0f);
            poseWs.SetTheme(MakeTheme(true));
            const int posePanel = poseWs.OpenSceneEditor(skeletonPath);
            double poseTime = 3000.0;
            float poseMouseX = 640.0f;
            float poseMouseY = 400.0f;
            const auto poseUpdate = [&](UiInput in) {
                in.time = poseTime;
                in.mouseX = poseMouseX;
                in.mouseY = poseMouseY;
                poseTime += 0.05;
                (void)poseWs.Update(in);
            };
            const auto poseClick = [&](float x, float y) {
                poseMouseX = x;
                poseMouseY = y;
                UiInput down;
                down.mouseDown = true;
                down.mousePressed = true;
                poseUpdate(down);
                UiInput up;
                up.mouseReleased = true;
                poseUpdate(up);
            };
            const auto poseKeys = [&](std::vector<int> keys) {
                UiInput in;
                in.keys = std::move(keys);
                poseUpdate(in);
            };
            const auto poseText = [&](const std::string& text) {
                UiInput in;
                for (unsigned char c : text) {
                    in.chars.push_back(static_cast<uint32_t>(c));
                }
                poseUpdate(in);
            };
            UiInput poseIdle;
            poseUpdate(poseIdle);
            int poseRow = -1;
            for (int row = 0; row < poseWs.OutlinerRowCount(posePanel); ++row) {
                if (poseWs.OutlinerRowId(posePanel, row) == skeletonCube) {
                    poseRow = row;
                }
            }
            if (poseRow >= 0) {
                const Rect rowRect = poseWs.OutlinerRowRect(posePanel, poseRow);
                poseClick(rowRect.x + rowRect.w * 0.45f, rowRect.center().y);
            }
            const Rect poseModeRect =
                poseWs.SceneViewportModeRect(posePanel, SceneViewportMode::Pose);
            if (poseModeRect.w > 0.0f) {
                poseClick(poseModeRect.center().x, poseModeRect.center().y);
            }
            const bool poseEntered = poseWs.ScenePoseModeActive(posePanel) &&
                                     poseWs.SceneSelectedBone(posePanel) == 0;
            // R starts a Blender-style rotation modal for the selected bone;
            // moving the pointer previews it and a left click confirms.
            const Rect posePanelRect = poseWs.PanelRect(posePanel);
            const Rect poseOutlinerRect = poseWs.SceneOutlinerRect(posePanel);
            const Rect poseActionRect = poseWs.SceneActionRect(posePanel);
            const float poseViewX = (posePanelRect.x + poseOutlinerRect.x) * 0.5f;
            const float poseViewY =
                (poseWs.PanelHeaderRect(posePanel).bottom() + poseActionRect.y) * 0.5f;
            poseMouseX = poseViewX;
            poseMouseY = poseViewY;
            poseKeys({GLFW_KEY_R});
            const bool poseModalStarted =
                poseWs.SceneTransformModalActive() &&
                poseWs.SceneTransformModalMode() == SceneTransformMode::Rotate;
            Vec3 beforeBoneR{};
            (void)poseWs.SceneObjectBoneRotation(posePanel, skeletonCube, 0, &beforeBoneR);
            poseClick(poseViewX + 36.0f, poseViewY + 8.0f);
            Vec3 afterBoneR{};
            (void)poseWs.SceneObjectBoneRotation(posePanel, skeletonCube, 0, &afterBoneR);
            check(poseModalStarted && !poseWs.SceneTransformModalActive() &&
                      (std::fabs(afterBoneR.x - beforeBoneR.x) > 0.01f ||
                       std::fabs(afterBoneR.y - beforeBoneR.y) > 0.01f ||
                       std::fabs(afterBoneR.z - beforeBoneR.z) > 0.01f),
                  "姿态模式 R rotates the selected bone interactively and LMB confirms the pose");
            Rect boneRotationX =
                poseWs.ScenePropertyFieldRect(posePanel, ScenePropertyField::BoneRotationX);
            for (int attempt = 0; attempt < 48; ++attempt) {
                const Rect prop = poseWs.ScenePropertiesRect(posePanel);
                if (boneRotationX.w > 1.0f && boneRotationX.h > 1.0f &&
                    boneRotationX.y >= prop.y + 34.0f &&
                    boneRotationX.bottom() <= prop.bottom() - 1.0f) {
                    break;
                }
                poseMouseX = prop.center().x;
                poseMouseY = prop.center().y;
                UiInput wheel;
                wheel.scrollY = boneRotationX.y < prop.y + 34.0f ? 1.0f : -1.0f;
                poseUpdate(wheel);
                boneRotationX =
                    poseWs.ScenePropertyFieldRect(posePanel, ScenePropertyField::BoneRotationX);
            }
            if (boneRotationX.w > 0.0f) {
                poseClick(boneRotationX.center().x, boneRotationX.center().y);
                UiInput selectAll;
                selectAll.ctrl = true;
                selectAll.keys = {GLFW_KEY_A};
                poseUpdate(selectAll);
                poseText("90");
                poseKeys({GLFW_KEY_ENTER});
            }
            Vec3 posedRotation{};
            const bool rotationRead = poseWs.SceneObjectBoneRotation(
                posePanel, skeletonCube, 0, &posedRotation);
            const std::vector<Vec3> uiDeformed =
                poseWs.SceneObjectDeformedVertices(posePanel, skeletonCube);
            const SceneMesh restCube = MakeCubeSceneMesh();
            bool poseChangedMesh = uiDeformed.size() == restCube.vertices.size();
            bool anyVertexMoved = false;
            for (size_t i = 0; i < uiDeformed.size() && poseChangedMesh; ++i) {
                anyVertexMoved = anyVertexMoved ||
                                 !skeletonNear(uiDeformed[i], restCube.vertices[i]);
            }
            check(poseEntered, "姿态模式 can be entered from the viewport mode capsule");
            check(boneRotationX.w > 0.0f && rotationRead &&
                      std::fabs(posedRotation.x - 90.0f) < 0.01f,
                  "姿态模式 exposes editable bone rotation fields in the inspector");
            check(poseChangedMesh && anyVertexMoved,
                  "rotating a bone in the 姿态模式 inspector deforms the mesh");
            if (const Rect objectModeRect =
                    poseWs.SceneViewportModeRect(posePanel, SceneViewportMode::Object);
                objectModeRect.w > 0.0f) {
                poseClick(objectModeRect.center().x, objectModeRect.center().y);
            }
            check(!poseWs.ScenePoseModeActive(posePanel),
                  "switching back to 物体模式 leaves 姿态模式");

            // Object Mode: click the child bone's tail joint, press G, and
            // drag. Only that rest endpoint changes; the object Transform and
            // every other joint stay untouched.
            poseUpdate(poseIdle);
            Vec2 jointScreen{};
            const bool jointProjected = poseWs.SceneBoneJointScreenPosition(
                posePanel, skeletonCube, 1, true, &jointScreen);
            Vec3 rootHeadBefore{};
            Vec3 rootTailBefore{};
            Vec3 childHeadBefore{};
            Vec3 childTailBefore{};
            (void)poseWs.SceneObjectBoneEndpoints(posePanel, skeletonCube, 0,
                                                  &rootHeadBefore, &rootTailBefore);
            (void)poseWs.SceneObjectBoneEndpoints(posePanel, skeletonCube, 1,
                                                  &childHeadBefore, &childTailBefore);
            const Vec3 objectPositionBefore =
                poseWs.SceneObjectPosition(posePanel, skeletonCube);
            const Vec3 objectRotationBefore =
                poseWs.SceneObjectRotation(posePanel, skeletonCube);
            const Vec3 objectScaleBefore =
                poseWs.SceneObjectScale(posePanel, skeletonCube);
            poseClick(jointScreen.x, jointScreen.y);
            const SceneBoneJointSelection jointSelection =
                poseWs.SceneSelectedBoneJoint(posePanel);
            const bool jointPicked =
                jointProjected && jointSelection.Valid() &&
                jointSelection.objectId == skeletonCube &&
                jointSelection.boneIndex == 1 && jointSelection.tail;
            poseKeys({GLFW_KEY_G});
            const bool jointGrabStarted =
                poseWs.SceneTransformModalActive() &&
                poseWs.SceneTransformModalMode() == SceneTransformMode::Grab;
            const float jointDragX = jointScreen.x + 36.0f;
            const float jointDragY = jointScreen.y + 18.0f;
            poseClick(jointDragX, jointDragY);
            Vec3 rootHeadAfter{};
            Vec3 rootTailAfter{};
            Vec3 childHeadAfter{};
            Vec3 childTailAfter{};
            (void)poseWs.SceneObjectBoneEndpoints(posePanel, skeletonCube, 0,
                                                  &rootHeadAfter, &rootTailAfter);
            (void)poseWs.SceneObjectBoneEndpoints(posePanel, skeletonCube, 1,
                                                  &childHeadAfter, &childTailAfter);
            Vec2 jointScreenAfter{};
            const bool jointProjectedAfter = poseWs.SceneBoneJointScreenPosition(
                posePanel, skeletonCube, 1, true, &jointScreenAfter);
            const bool jointFollowedPointer =
                jointProjectedAfter &&
                std::hypot(jointScreenAfter.x - jointDragX,
                           jointScreenAfter.y - jointDragY) < 2.0f;
            const Vec3 objectPositionAfter =
                poseWs.SceneObjectPosition(posePanel, skeletonCube);
            const Vec3 objectRotationAfter =
                poseWs.SceneObjectRotation(posePanel, skeletonCube);
            const Vec3 objectScaleAfter =
                poseWs.SceneObjectScale(posePanel, skeletonCube);
            check(jointPicked,
                  "物体模式 picking a bone's head / tail dot selects that exact joint");
            check(jointGrabStarted && !poseWs.SceneTransformModalActive() &&
                      !skeletonNear(childTailAfter, childTailBefore, 0.01f) &&
                      jointFollowedPointer &&
                      skeletonNear(rootHeadAfter, rootHeadBefore) &&
                      skeletonNear(rootTailAfter, rootTailBefore) &&
                      skeletonNear(childHeadAfter, childHeadBefore),
                  "物体模式 G moves only the selected bone joint to the pointer and leaves the other endpoints untouched");
            check(skeletonNear(objectPositionAfter, objectPositionBefore) &&
                      skeletonNear(objectRotationAfter, objectRotationBefore) &&
                      skeletonNear(objectScaleAfter, objectScaleBefore),
                  "grabbing a bone joint in 物体模式 never moves or rotates the object it is attached to");
        }
    }
