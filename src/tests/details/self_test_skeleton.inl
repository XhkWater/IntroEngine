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
        // exposed as a scene-outliner style tree edited by dragging rows.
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
            const auto ensureBoneRow = [&](int boneIndex) {
                Rect row = treeWs.SceneBoneRowRect(treePanel, boneIndex);
                for (int attempt = 0; attempt < 40; ++attempt) {
                    row = treeWs.SceneBoneRowRect(treePanel, boneIndex);
                    if (row.w > 1.0f && row.h > 1.0f &&
                        row.y >= treeProp.y + 34.0f &&
                        row.bottom() <= treeProp.bottom() - 1.0f) {
                        break;
                    }
                    treeMouseX = treeProp.center().x;
                    treeMouseY = treeProp.center().y;
                    UiInput wheel;
                    wheel.scrollY = row.y < treeProp.y + 34.0f ? 1.0f : -1.0f;
                    treeUpdate(wheel);
                }
                return row;
            };
            const auto dragBoneRow = [&](int boneIndex, int targetBoneIndex,
                                         int* observedTarget, bool* observedValid) {
                const Rect source = ensureBoneRow(boneIndex);
                const Rect target = ensureBoneRow(targetBoneIndex);
                if (source.w <= 1.0f || target.w <= 1.0f) {
                    return false;
                }
                treeMouseX = source.center().x;
                treeMouseY = source.center().y;
                UiInput down;
                down.mouseDown = true;
                down.mousePressed = true;
                treeUpdate(down);
                // Cross the drag threshold first, then hover the target row so
                // the release goes through the real drop-target code path.
                treeMouseX = (source.center().x + target.center().x) * 0.5f;
                treeMouseY = (source.center().y + target.center().y) * 0.5f;
                UiInput move;
                move.mouseDown = true;
                treeUpdate(move);
                treeMouseX = target.center().x;
                treeMouseY = target.center().y;
                treeUpdate(move);
                if (observedTarget != nullptr) {
                    *observedTarget = treeWs.SceneBoneDropTarget();
                }
                if (observedValid != nullptr) {
                    *observedValid = treeWs.SceneBoneDropValid();
                }
                UiInput up;
                up.mouseReleased = true;
                treeUpdate(up);
                return true;
            };
            int observedTarget = -9;
            bool observedValid = false;
            const bool startedToRoot =
                dragBoneRow(1, -1, &observedTarget, &observedValid) &&
                observedTarget == -1 && observedValid;
            int parentAfterRoot = 0;
            const bool unparented =
                treeWs.SceneObjectBoneParent(treePanel, skeletonCube, 1, &parentAfterRoot) &&
                parentAfterRoot == -1;
            observedTarget = -9;
            observedValid = false;
            const bool startedToBone =
                dragBoneRow(1, 0, &observedTarget, &observedValid) &&
                observedTarget == 0 && observedValid;
            int parentAfterAttach = -1;
            const bool reparentedByDrag =
                treeWs.SceneObjectBoneParent(treePanel, skeletonCube, 1, &parentAfterAttach) &&
                parentAfterAttach == 0;
            // Bone 0 is now the parent of bone 1; dragging bone 0 onto its
            // child must highlight as invalid and leave both parents untouched.
            observedTarget = -9;
            observedValid = true;
            const bool cycleDragStarted = dragBoneRow(0, 1, &observedTarget, &observedValid);
            int parentZeroAfterCycle = -9;
            int parentOneAfterCycle = -9;
            const bool cycleRejectedByDrag =
                cycleDragStarted && observedTarget == 1 && !observedValid &&
                treeWs.SceneObjectBoneParent(treePanel, skeletonCube, 0,
                                             &parentZeroAfterCycle) &&
                treeWs.SceneObjectBoneParent(treePanel, skeletonCube, 1,
                                             &parentOneAfterCycle) &&
                parentZeroAfterCycle == -1 && parentOneAfterCycle == 0;
            check(startedToRoot && unparented && startedToBone && reparentedByDrag &&
                      cycleRejectedByDrag,
                  "骨骼树支持拖到另一根骨骼设为子骨骼、拖到根解除父级，并拒绝拖成循环");
            // Disclosure triangle: the parent's chevron hides / restores the
            // child row, while the child label stays a full extra tree step to
            // the right even though the child itself has no arrow.
            const bool childIndentedPastParent =
                treeWs.SceneBoneRowRect(treePanel, 1).w > 1.0f &&
                treeWs.SceneBoneChevronRect(treePanel, 1).w <= 1.0f &&
                treeWs.SceneBoneLabelX(treePanel, 1) -
                        treeWs.SceneBoneLabelX(treePanel, 0) >=
                    10.0f;
            const Rect parentChevron = treeWs.SceneBoneChevronRect(treePanel, 0);
            treeClick(parentChevron);
            const bool parentCollapsedAfterClick =
                treeWs.SceneBoneCollapsed(treePanel, 0);
            const bool childHiddenByChevron =
                parentChevron.w > 1.0f && parentCollapsedAfterClick &&
                treeWs.SceneBoneRowRect(treePanel, 1).w <= 1.0f &&
                treeWs.SceneBoneRowRect(treePanel, 0).w > 1.0f;
            treeClick(treeWs.SceneBoneChevronRect(treePanel, 0));
            const bool childShownAgain =
                treeWs.SceneBoneRowRect(treePanel, 1).w > 1.0f;
            const Rect rootChevron = treeWs.SceneBoneChevronRect(treePanel, -1);
            treeClick(rootChevron);
            const bool rootHidesAllBones =
                rootChevron.w > 1.0f &&
                treeWs.SceneBoneRowRect(treePanel, -1).w > 1.0f &&
                treeWs.SceneBoneRowRect(treePanel, 0).w <= 1.0f &&
                treeWs.SceneBoneRowRect(treePanel, 1).w <= 1.0f;
            treeClick(treeWs.SceneBoneChevronRect(treePanel, -1));
            const bool rootShowsBonesAgain =
                treeWs.SceneBoneRowRect(treePanel, 0).w > 1.0f &&
                treeWs.SceneBoneRowRect(treePanel, 1).w > 1.0f;
            check(childIndentedPastParent && childHiddenByChevron && childShownAgain &&
                      rootHidesAllBones && rootShowsBonesAgain,
                  "骨骼折叠箭头可隐藏 / 展开子骨骼，无箭头的子骨骼仍保持明显缩进");
        }

        // Blender-style Child Of: a bone follows another object (optionally a
        // bone on it), Set Inverse preserves the current pose, influence blends
        // between the hierarchy pose and the driven pose, and children inherit.
        SceneDocument constraintDoc;
        const int targetChild = constraintDoc.AddCubeObject(constraintDoc.RootCollection());
        SceneObject* targetChildObject = constraintDoc.FindObject(targetChild);
        targetChildObject->name = "ChildOf 目标";
        targetChildObject->transform.position = {5.0f, 0.0f, 0.0f};
        SceneBone targetChildBone;
        targetChildBone.name = "目标骨骼";
        targetChildBone.rotation = {90.0f, 0.0f, 0.0f};
        targetChildObject->bones = {targetChildBone};
        const int constraintOwner =
            constraintDoc.AddCubeObject(constraintDoc.RootCollection());
        SceneObject* constraintOwnerObject = constraintDoc.FindObject(constraintOwner);
        constraintOwnerObject->name = "ChildOf 主体";
        SceneBone constraintRoot;
        constraintRoot.name = "约束根";
        constraintRoot.head = {0.0f, 0.0f, 0.0f};
        constraintRoot.tail = {0.0f, 0.0f, 1.0f};
        SceneBone constraintChild;
        constraintChild.name = "约束子";
        constraintChild.parent = 0;
        constraintChild.head = {0.0f, 0.0f, 1.0f};
        constraintChild.tail = {0.0f, 0.0f, 2.0f};
        constraintOwnerObject->bones = {constraintRoot, constraintChild};
        SceneBoneChildOf& childOf = constraintOwnerObject->bones[0].childOf;
        childOf.enabled = true;
        childOf.targetObjectId = targetChild;
        childOf.targetBone = -1;
        childOf.influence = 1.0f;
        childOf.inverse = IdentityMat4();
        std::vector<Mat4> childOfPoses =
            SceneBonePoseMatrices(constraintDoc, constraintOwner);
        const bool childOfMovesBoneAndChild =
            childOfPoses.size() == 2 &&
            skeletonNear(skeletonTransformPoint(childOfPoses[0], constraintRoot.tail),
                         {5.0f, 0.0f, 1.0f}) &&
            skeletonNear(skeletonTransformPoint(childOfPoses[1], constraintChild.tail),
                         {5.0f, 0.0f, 2.0f});
        Mat4 childOfInverse = IdentityMat4();
        // Compute while the constraint is off: Set Inverse must choose the
        // matrix that keeps this unconstrained pose once it is enabled again.
        constraintOwnerObject->bones[0].childOf.enabled = false;
        const bool childOfInverseCall =
            SceneBoneComputeChildOfInverse(constraintDoc, constraintOwner, 0,
                                           &childOfInverse);
        constraintOwnerObject->bones[0].childOf.enabled = true;
        const bool childOfInverseComputed =
            childOfInverseCall &&
            skeletonNear({childOfInverse.m[0][3], childOfInverse.m[1][3],
                          childOfInverse.m[2][3]},
                         {-5.0f, 0.0f, 0.0f});
        constraintOwnerObject->bones[0].childOf.inverse = childOfInverse;
        childOfPoses = SceneBonePoseMatrices(constraintDoc, constraintOwner);
        const bool setInversePreservesPose =
            Mat4IsIdentity(childOfPoses[0]) && Mat4IsIdentity(childOfPoses[1]);
        constraintOwnerObject->bones[0].childOf.inverse = IdentityMat4();
        constraintOwnerObject->bones[0].childOf.influence = 0.5f;
        childOfPoses = SceneBonePoseMatrices(constraintDoc, constraintOwner);
        const bool halfInfluenceBlends =
            skeletonNear(skeletonTransformPoint(childOfPoses[0], constraintRoot.tail),
                         {2.5f, 0.0f, 1.0f});
        constraintOwnerObject->bones[0].childOf.influence = 1.0f;
        constraintOwnerObject->bones[0].childOf.inverse = IdentityMat4();
        constraintOwnerObject->bones[0].childOf.targetBone = 0;
        childOfPoses = SceneBonePoseMatrices(constraintDoc, constraintOwner);
        const bool targetBoneRotationCarried =
            skeletonNear(skeletonTransformPoint(childOfPoses[0], constraintRoot.tail),
                         {5.0f, -1.0f, 0.0f}) &&
            skeletonNear(skeletonTransformPoint(childOfPoses[1], constraintChild.tail),
                         {5.0f, -2.0f, 0.0f});
        check(childOfMovesBoneAndChild && childOfInverseComputed && setInversePreservesPose &&
                  halfInfluenceBlends && targetBoneRotationCarried,
              "Child Of 可跟随目标物体或目标骨骼，设置逆矩阵保持当前姿态，影响值支持混合并传递给子骨骼");

        const std::filesystem::path constraintPath = workRoot / L"child-of.iscene";
        constraintOwnerObject = nullptr;
        targetChildObject = nullptr;
        SceneDocument reloadedChildOfDoc;
        // Store a disabled constraint and a non-identity inverse for the UI
        // test: enabling, choosing targets and Set/Clear Inverse are driven by
        // real clicks below.
        constraintDoc.FindObject(constraintOwner)->bones[0].childOf.enabled = false;
        constraintDoc.FindObject(constraintOwner)->bones[0].childOf.targetObjectId = -1;
        constraintDoc.FindObject(constraintOwner)->bones[0].childOf.targetBone = -1;
        constraintDoc.FindObject(constraintOwner)->bones[0].childOf.influence = 1.0f;
        constraintDoc.FindObject(constraintOwner)->bones[0].childOf.inverse =
            IdentityMat4();
        const bool constraintSaved =
            constraintDoc.SaveToFile(constraintPath) &&
            reloadedChildOfDoc.LoadFromFile(constraintPath);
        const SceneObject* reloadedOwner = reloadedChildOfDoc.FindObject(constraintOwner);
        const SceneBoneChildOf reloadedUiConstraint =
            reloadedOwner ? reloadedOwner->bones[0].childOf : SceneBoneChildOf{};
        check(constraintSaved && reloadedUiConstraint.targetObjectId == -1 &&
                  !reloadedUiConstraint.enabled,
              "Child Of 约束随场景保存与加载");

        if (fontOk) {
            EditorWorkspace childOfWs(fonts, workRoot);
            childOfWs.SetViewport(1280.0f, 800.0f, 1.0f);
            childOfWs.SetTheme(MakeTheme(true));
            const int childOfPanel = childOfWs.OpenSceneEditor(constraintPath);
            double childOfTime = 200.0;
            float childOfMouseX = 16.0f;
            float childOfMouseY = 16.0f;
            const auto childOfUpdate = [&](UiInput in) {
                in.time = childOfTime;
                in.mouseX = childOfMouseX;
                in.mouseY = childOfMouseY;
                childOfTime += 0.05;
                (void)childOfWs.Update(in);
            };
            const auto childOfClick = [&](const Rect& rect) {
                if (rect.w <= 1.0f || rect.h <= 1.0f) {
                    return;
                }
                childOfMouseX = rect.center().x;
                childOfMouseY = rect.center().y;
                UiInput down;
                down.mouseDown = true;
                down.mousePressed = true;
                childOfUpdate(down);
                UiInput up;
                up.mouseReleased = true;
                childOfUpdate(up);
            };
            childOfUpdate(UiInput{});
            for (int row = 0; row < childOfWs.OutlinerRowCount(childOfPanel); ++row) {
                if (childOfWs.OutlinerRowId(childOfPanel, row) == constraintOwner) {
                    childOfClick(childOfWs.OutlinerRowRect(childOfPanel, row));
                    break;
                }
            }
            childOfUpdate(UiInput{});
            const Rect childOfProps = childOfWs.ScenePropertiesRect(childOfPanel);
            const auto ensureChildOfField = [&](ScenePropertyField fieldId) {
                Rect field = childOfWs.ScenePropertyFieldRect(childOfPanel, fieldId);
                for (int attempt = 0; attempt < 48; ++attempt) {
                    field = childOfWs.ScenePropertyFieldRect(childOfPanel, fieldId);
                    if (field.w > 1.0f && field.h > 1.0f &&
                        field.y >= childOfProps.y + 34.0f &&
                        field.bottom() <= childOfProps.bottom() - 1.0f) {
                        break;
                    }
                    childOfMouseX = childOfProps.center().x;
                    childOfMouseY = childOfProps.center().y;
                    UiInput wheel;
                    wheel.scrollY = field.y < childOfProps.y + 34.0f ? 1.0f : -1.0f;
                    childOfUpdate(wheel);
                }
                return field;
            };
            const Rect enabledField = ensureChildOfField(
                ScenePropertyField::BoneConstraintEnabled);
            childOfClick(enabledField);
            const auto chooseChildOfOption = [&](ScenePropertyField fieldId,
                                                 const std::string& label) {
                childOfClick(ensureChildOfField(fieldId));
                int option = -1;
                for (int i = 0; i < childOfWs.PropertyPopupItemCount(); ++i) {
                    if (childOfWs.PropertyPopupItemLabelAt(i) == label) {
                        option = i;
                        break;
                    }
                }
                if (option >= 0) {
                    childOfClick(childOfWs.PropertyPopupItemRect(option));
                }
            };
            chooseChildOfOption(ScenePropertyField::BoneConstraintTargetObject,
                                "ChildOf 目标");
            chooseChildOfOption(ScenePropertyField::BoneConstraintTargetBone, "目标骨骼");
            SceneBoneChildOf uiConstraint;
            const bool targetsChosen =
                childOfWs.SceneObjectBoneChildOf(childOfPanel, constraintOwner, 0,
                                                 &uiConstraint) &&
                uiConstraint.enabled && uiConstraint.targetObjectId == targetChild &&
                uiConstraint.targetBone == 0;
            // At influence 1 the bone already follows the target, so Set
            // Inverse would legitimately be the identity. Lower influence to
            // zero so the inverse has to restore the hierarchy pose.
            const Rect influenceField = ensureChildOfField(
                ScenePropertyField::BoneConstraintInfluence);
            childOfClick(influenceField);
            UiInput influenceSelectAll;
            influenceSelectAll.ctrl = true;
            influenceSelectAll.keys = {GLFW_KEY_A};
            childOfUpdate(influenceSelectAll);
            UiInput influenceZero;
            influenceZero.chars = {'0'};
            childOfUpdate(influenceZero);
            UiInput influenceEnter;
            influenceEnter.keys = {GLFW_KEY_ENTER};
            childOfUpdate(influenceEnter);
            childOfClick(ensureChildOfField(
                ScenePropertyField::BoneConstraintSetInverse));
            childOfWs.SceneObjectBoneChildOf(childOfPanel, constraintOwner, 0,
                                              &uiConstraint);
            const bool inverseSet = !Mat4IsIdentity(uiConstraint.inverse);
            childOfClick(ensureChildOfField(
                ScenePropertyField::BoneConstraintClearInverse));
            childOfWs.SceneObjectBoneChildOf(childOfPanel, constraintOwner, 0,
                                              &uiConstraint);
            const bool inverseCleared = Mat4IsIdentity(uiConstraint.inverse);
            check(targetsChosen && inverseSet && inverseCleared,
                  "属性面板可启用 Child Of、选择目标物体 / 骨骼并设置或清除逆矩阵");
        }

        // Object Mode bone-joint multi-selection: Shift/Ctrl clicks, a box
        // marquee, and one G modal moving every selected endpoint together.
        SceneDocument multiDoc;
        const int multiCube = multiDoc.AddCubeObject(multiDoc.RootCollection());
        SceneObject* multiObject = multiDoc.FindObject(multiCube);
        multiObject->name = "多选骨骼";
        SceneBone multiA;
        multiA.name = "A";
        multiA.head = {0.0f, 0.0f, 0.0f};
        multiA.tail = {3.0f, 0.0f, 0.0f};
        SceneBone multiB;
        multiB.name = "B";
        multiB.parent = 0;
        multiB.head = {3.0f, 0.0f, 0.0f};
        multiB.tail = {3.0f, 0.0f, 3.0f};
        SceneBone multiC;
        multiC.name = "C";
        multiC.head = {-3.0f, 0.0f, 0.0f};
        multiC.tail = {-3.0f, 0.0f, 2.0f};
        multiObject->bones = {multiA, multiB, multiC};
        const std::filesystem::path multiPath = workRoot / L"bone-multi.iscene";
        const bool multiSaved = multiDoc.SaveToFile(multiPath);
        if (fontOk && multiSaved) {
            EditorWorkspace multiWs(fonts, workRoot);
            multiWs.SetViewport(1280.0f, 800.0f, 1.0f);
            multiWs.SetTheme(MakeTheme(true));
            const int multiPanel = multiWs.OpenSceneEditor(multiPath);
            double multiTime = 400.0;
            float multiMouseX = 16.0f;
            float multiMouseY = 16.0f;
            const auto multiUpdate = [&](UiInput in) {
                in.time = multiTime;
                in.mouseX = multiMouseX;
                in.mouseY = multiMouseY;
                multiTime += 0.05;
                (void)multiWs.Update(in);
            };
            const auto multiClickAt = [&](float x, float y, bool shift, bool ctrl) {
                multiMouseX = x;
                multiMouseY = y;
                UiInput down;
                down.mouseDown = true;
                down.mousePressed = true;
                down.shift = shift;
                down.ctrl = ctrl;
                multiUpdate(down);
                UiInput up;
                up.mouseReleased = true;
                multiUpdate(up);
            };
            multiUpdate(UiInput{});
            for (int row = 0; row < multiWs.OutlinerRowCount(multiPanel); ++row) {
                if (multiWs.OutlinerRowId(multiPanel, row) == multiCube) {
                    const Rect rowRect = multiWs.OutlinerRowRect(multiPanel, row);
                    multiClickAt(rowRect.center().x, rowRect.center().y, false, false);
                    break;
                }
            }
            multiUpdate(UiInput{});
            Vec2 aHeadScreen{};
            Vec2 bTailScreen{};
            Vec2 cHeadScreen{};
            Vec2 cTailScreen{};
            const bool multiJointsProjected =
                multiWs.SceneBoneJointScreenPosition(multiPanel, multiCube, 0, false,
                                                     &aHeadScreen) &&
                multiWs.SceneBoneJointScreenPosition(multiPanel, multiCube, 1, true,
                                                     &bTailScreen) &&
                multiWs.SceneBoneJointScreenPosition(multiPanel, multiCube, 2, false,
                                                     &cHeadScreen) &&
                multiWs.SceneBoneJointScreenPosition(multiPanel, multiCube, 2, true,
                                                     &cTailScreen);
            multiClickAt(aHeadScreen.x, aHeadScreen.y, false, false);
            multiClickAt(bTailScreen.x, bTailScreen.y, true, false);
            std::vector<SceneBoneJointSelection> shiftJoints =
                multiWs.SceneSelectedBoneJoints(multiPanel);
            bool shiftSelectedBoth =
                shiftJoints.size() == 2 &&
                shiftJoints[0].boneIndex == 0 && !shiftJoints[0].tail &&
                shiftJoints[1].boneIndex == 1 && shiftJoints[1].tail;
            Vec3 multiAHeadBefore{};
            Vec3 multiBHeadBefore{};
            Vec3 multiBTailBefore{};
            Vec3 multiCHeadBefore{};
            Vec3 multiCTailBefore{};
            (void)multiWs.SceneObjectBoneEndpoints(multiPanel, multiCube, 0,
                                                   &multiAHeadBefore, nullptr);
            (void)multiWs.SceneObjectBoneEndpoints(multiPanel, multiCube, 1,
                                                   &multiBHeadBefore, &multiBTailBefore);
            (void)multiWs.SceneObjectBoneEndpoints(multiPanel, multiCube, 2,
                                                   &multiCHeadBefore, &multiCTailBefore);
            const Vec3 multiObjectPosition = multiWs.SceneObjectPosition(multiPanel, multiCube);
            UiInput multiGKey;
            multiGKey.keys = {GLFW_KEY_G};
            multiUpdate(multiGKey);
            const bool multiGrabStarted =
                multiWs.SceneTransformModalActive() &&
                multiWs.SceneTransformModalMode() == SceneTransformMode::Grab;
            multiClickAt(aHeadScreen.x + 32.0f, aHeadScreen.y + 14.0f, false, false);
            Vec3 multiAHeadAfter{};
            Vec3 multiBHeadAfter{};
            Vec3 multiBTailAfter{};
            Vec3 multiCHeadAfter{};
            Vec3 multiCTailAfter{};
            (void)multiWs.SceneObjectBoneEndpoints(multiPanel, multiCube, 0,
                                                   &multiAHeadAfter, nullptr);
            (void)multiWs.SceneObjectBoneEndpoints(multiPanel, multiCube, 1,
                                                   &multiBHeadAfter, &multiBTailAfter);
            (void)multiWs.SceneObjectBoneEndpoints(multiPanel, multiCube, 2,
                                                   &multiCHeadAfter, &multiCTailAfter);
            const bool multiGrabMovedBoth =
                multiGrabStarted &&
                !skeletonNear(multiAHeadAfter, multiAHeadBefore, 0.01f) &&
                !skeletonNear(multiBTailAfter, multiBTailBefore, 0.01f) &&
                skeletonNear(multiBHeadAfter, multiBHeadBefore) &&
                skeletonNear(multiCHeadAfter, multiCHeadBefore) &&
                skeletonNear(multiCTailAfter, multiCTailBefore) &&
                skeletonNear(multiWs.SceneObjectPosition(multiPanel, multiCube),
                             multiObjectPosition);

            // Plain box drag around the two endpoints of bone C. No object
            // selection changes and no other joint is touched.
            const float boxLeft = std::min(cHeadScreen.x, cTailScreen.x) - 7.0f;
            const float boxRight = std::max(cHeadScreen.x, cTailScreen.x) + 7.0f;
            const float boxTop = std::min(cHeadScreen.y, cTailScreen.y) - 7.0f;
            const float boxBottom = std::max(cHeadScreen.y, cTailScreen.y) + 7.0f;
            multiMouseX = boxLeft;
            multiMouseY = boxTop;
            UiInput multiDown;
            multiDown.mouseDown = true;
            multiDown.mousePressed = true;
            multiUpdate(multiDown);
            multiMouseX = boxRight;
            multiMouseY = boxBottom;
            UiInput multiDrag;
            multiDrag.mouseDown = true;
            multiUpdate(multiDrag);
            UiInput multiUp;
            multiUp.mouseReleased = true;
            multiUpdate(multiUp);
            std::vector<SceneBoneJointSelection> boxJoints =
                multiWs.SceneSelectedBoneJoints(multiPanel);
            bool boxSelectedC =
                boxJoints.size() == 2 &&
                ((boxJoints[0].boneIndex == 2 && !boxJoints[0].tail &&
                  boxJoints[1].boneIndex == 2 && boxJoints[1].tail) ||
                 (boxJoints[0].boneIndex == 2 && boxJoints[0].tail &&
                  boxJoints[1].boneIndex == 2 && !boxJoints[1].tail));
            check(multiJointsProjected && shiftSelectedBoth && multiGrabMovedBoth,
                  "物体模式 Shift 点选多个骨骼端点，G 同时移动所有选中端点");
            check(multiJointsProjected && boxSelectedC,
                  "物体模式框选可选中矩形内的多个骨骼端点");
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

        {
            // Pose Mode spans every skeleton in the scene. Entering from an
            // empty object picks a skeleton, selecting another skeletal
            // object retargets R, and selecting a non-skeletal object keeps
            // the previous pose target alive.
            const std::filesystem::path poseScenePath =
                workRoot / L"skeleton-whole-scene-pose.iscene";
            SceneDocument poseSceneDoc;
            const int poseCubeA =
                poseSceneDoc.AddCubeObject(poseSceneDoc.RootCollection());
            SceneObject* poseObjectA = poseSceneDoc.FindObject(poseCubeA);
            poseObjectA->name = "骨架 A";
            poseObjectA->transform.position = {-2.0f, 0.0f, 0.0f};
            poseObjectA->bones = {rootBone, childBone};
            const int poseCubeB =
                poseSceneDoc.AddCubeObject(poseSceneDoc.RootCollection());
            SceneObject* poseObjectB = poseSceneDoc.FindObject(poseCubeB);
            poseObjectB->name = "骨架 B";
            poseObjectB->transform.position = {2.0f, 0.0f, 0.0f};
            SceneBone otherRoot;
            otherRoot.name = "独立骨骼";
            otherRoot.head = {0.0f, 0.0f, -1.0f};
            otherRoot.tail = {0.0f, 0.0f, 1.0f};
            poseObjectB->bones = {otherRoot};
            const int poseEmpty =
                poseSceneDoc.AddEmptyObject(poseSceneDoc.RootCollection());
            poseSceneDoc.FindObject(poseEmpty)->name = "姿态空物体";
            const bool poseSceneSaved = poseSceneDoc.SaveToFile(poseScenePath);
            if (fontOk && poseSceneSaved) {
                EditorWorkspace wholePoseWs(fonts, workRoot);
                wholePoseWs.SetViewport(1280.0f, 800.0f, 1.0f);
                wholePoseWs.SetTheme(MakeTheme(true));
                const int wholePosePanel = wholePoseWs.OpenSceneEditor(poseScenePath);
                double wholePoseTime = 5000.0;
                float wholePoseMouseX = 640.0f;
                float wholePoseMouseY = 400.0f;
                const auto wholePoseUpdate = [&](UiInput in) {
                    in.time = wholePoseTime;
                    in.mouseX = wholePoseMouseX;
                    in.mouseY = wholePoseMouseY;
                    wholePoseTime += 0.05;
                    (void)wholePoseWs.Update(in);
                };
                const auto wholePoseClick = [&](float x, float y) {
                    wholePoseMouseX = x;
                    wholePoseMouseY = y;
                    UiInput down;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    wholePoseUpdate(down);
                    UiInput up;
                    up.mouseReleased = true;
                    wholePoseUpdate(up);
                };
                const auto findWholePoseRow = [&](int objectId) {
                    for (int row = 0; row < wholePoseWs.OutlinerRowCount(wholePosePanel); ++row) {
                        if (wholePoseWs.OutlinerRowId(wholePosePanel, row) == objectId) {
                            return row;
                        }
                    }
                    return -1;
                };
                wholePoseUpdate(UiInput{});
                const int emptyRow = findWholePoseRow(poseEmpty);
                if (emptyRow >= 0) {
                    const Rect rowRect = wholePoseWs.OutlinerRowRect(wholePosePanel, emptyRow);
                    wholePoseClick(rowRect.center().x, rowRect.center().y);
                }
                const Rect poseButton =
                    wholePoseWs.SceneViewportModeRect(wholePosePanel, SceneViewportMode::Pose);
                if (poseButton.w > 0.0f) {
                    wholePoseClick(poseButton.center().x, poseButton.center().y);
                }
                const bool poseFromEmpty =
                    wholePoseWs.ScenePoseModeActive(wholePosePanel) &&
                    wholePoseWs.ActiveObjectId(wholePosePanel) == poseCubeA &&
                    wholePoseWs.SceneSelectedBone(wholePosePanel) == 0;

                const int cubeBRow = findWholePoseRow(poseCubeB);
                if (cubeBRow >= 0) {
                    const Rect rowRect = wholePoseWs.OutlinerRowRect(wholePosePanel, cubeBRow);
                    wholePoseClick(rowRect.center().x, rowRect.center().y);
                }
                const bool poseRetargeted =
                    wholePoseWs.ScenePoseModeActive(wholePosePanel) &&
                    wholePoseWs.ActiveObjectId(wholePosePanel) == poseCubeB &&
                    wholePoseWs.SceneSelectedBone(wholePosePanel) == 0;

                const Rect wholePanelRect = wholePoseWs.PanelRect(wholePosePanel);
                const Rect wholeOutlinerRect = wholePoseWs.SceneOutlinerRect(wholePosePanel);
                const Rect wholeActionRect = wholePoseWs.SceneActionRect(wholePosePanel);
                const float wholeViewX =
                    (wholePanelRect.x + wholeOutlinerRect.x) * 0.5f;
                const float wholeViewY =
                    (wholePoseWs.PanelHeaderRect(wholePosePanel).bottom() + wholeActionRect.y) *
                    0.5f;
                Vec3 cubeABefore{};
                Vec3 cubeBBefore{};
                (void)wholePoseWs.SceneObjectBoneRotation(wholePosePanel, poseCubeA, 0,
                                                          &cubeABefore);
                (void)wholePoseWs.SceneObjectBoneRotation(wholePosePanel, poseCubeB, 0,
                                                          &cubeBBefore);
                wholePoseMouseX = wholeViewX;
                wholePoseMouseY = wholeViewY;
                UiInput wholeR;
                wholeR.keys = {GLFW_KEY_R};
                wholePoseUpdate(wholeR);
                const bool posedBModal =
                    wholePoseWs.SceneTransformModalActive() &&
                    wholePoseWs.SceneTransformModalMode() == SceneTransformMode::Rotate;
                wholePoseClick(wholeViewX + 38.0f, wholeViewY + 10.0f);
                Vec3 cubeAAfterFirst{};
                Vec3 cubeBAfterFirst{};
                (void)wholePoseWs.SceneObjectBoneRotation(wholePosePanel, poseCubeA, 0,
                                                          &cubeAAfterFirst);
                (void)wholePoseWs.SceneObjectBoneRotation(wholePosePanel, poseCubeB, 0,
                                                          &cubeBAfterFirst);
                const bool rotatedSecondSkeleton =
                    posedBModal && !skeletonNear(cubeBAfterFirst, cubeBBefore, 0.01f) &&
                    skeletonNear(cubeAAfterFirst, cubeABefore, 0.001f);

                // Clicking a non-skeletal object must not leave Pose Mode or
                // discard the selected bone from the other skeleton.
                const int emptyRowAgain = findWholePoseRow(poseEmpty);
                if (emptyRowAgain >= 0) {
                    const Rect rowRect =
                        wholePoseWs.OutlinerRowRect(wholePosePanel, emptyRowAgain);
                    wholePoseClick(rowRect.center().x, rowRect.center().y);
                }
                const bool poseSurvivesEmptySelection =
                    wholePoseWs.ScenePoseModeActive(wholePosePanel) &&
                    wholePoseWs.ActiveObjectId(wholePosePanel) == poseEmpty &&
                    wholePoseWs.SceneSelectedBone(wholePosePanel) == 0;
                wholePoseMouseX = wholeViewX;
                wholePoseMouseY = wholeViewY;
                wholePoseUpdate(wholeR);
                const bool posedAgainModal =
                    wholePoseWs.SceneTransformModalActive() &&
                    wholePoseWs.SceneTransformModalMode() == SceneTransformMode::Rotate;
                wholePoseClick(wholeViewX + 38.0f, wholeViewY + 10.0f);
                Vec3 cubeAAfterSecond{};
                Vec3 cubeBAfterSecond{};
                (void)wholePoseWs.SceneObjectBoneRotation(wholePosePanel, poseCubeA, 0,
                                                          &cubeAAfterSecond);
                (void)wholePoseWs.SceneObjectBoneRotation(wholePosePanel, poseCubeB, 0,
                                                          &cubeBAfterSecond);
                const bool keptPreviousTarget =
                    posedAgainModal &&
                    !skeletonNear(cubeBAfterSecond, cubeBAfterFirst, 0.01f) &&
                    skeletonNear(cubeAAfterSecond, cubeABefore, 0.001f);
                check(poseFromEmpty && poseRetargeted && rotatedSecondSkeleton,
                      "姿态模式 covers the whole scene: entering from an empty object works, selecting another skeleton retargets R, and only its bone rotates");
                check(poseSurvivesEmptySelection && keptPreviousTarget,
                      "姿态模式 stays active on non-skeletal objects and keeps posing the previously selected skeleton");
            }
        }
    }
