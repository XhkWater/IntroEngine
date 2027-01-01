// Fly navigation, transform modal tools, and their viewport HUDs.
void EditorWorkspace::FinishSceneFlyNavigation(bool keepView) {
    if (!sceneFly_.active) {
        return;
    }
    Panel* panel = FindPanel(sceneFly_.panelId);
    if (panel && panel->type == PanelType::SceneEditor) {
        SceneViewState& view = panel->view;
        view.animating = false;
        if (!keepView) {
            view.yaw = sceneFly_.viewBefore.yaw;
            view.pitch = sceneFly_.viewBefore.pitch;
            view.distance = sceneFly_.viewBefore.distance;
            view.target = sceneFly_.viewBefore.target;
            view.perspective = sceneFly_.viewBefore.perspective;
        }
    }
    sceneFly_ = SceneFlyState{};
}

void EditorWorkspace::CancelSceneFlyNavigation() { FinishSceneFlyNavigation(false); }

bool EditorWorkspace::ConsumeSceneCursorWarp(float* x, float* y) {
    if (!sceneWrapPendingWarp_) {
        return false;
    }
    sceneWrapPendingWarp_ = false;
    if (x != nullptr) {
        *x = sceneWrapPendingX_;
    }
    if (y != nullptr) {
        *y = sceneWrapPendingY_;
    }
    return true;
}

void EditorWorkspace::CancelScenePointerWrap() {
    sceneWrapPanelId_ = -1;
    sceneWrapButtons_ = 0;
    sceneWrapPendingWarp_ = false;
}

void EditorWorkspace::UpdateScenePointerWrap(const UiInput& input) {
    // Retire buttons that are no longer held. Presses captured in this frame
    // are added after this step so an edge-only synthetic input still starts.
    if (sceneWrapButtons_ != 0) {
        int bits = sceneWrapButtons_;
        if (!input.mouseDown) {
            bits &= ~1;
        }
        if (!input.mouseDownRight) {
            bits &= ~2;
        }
        if (!input.mouseDownMiddle) {
            bits &= ~4;
        }
        sceneWrapButtons_ = bits;
    }
    const auto pressPanel = [&](float x, float y) -> int {
        // A splitter can overlap the outer edge of SceneBodyRect by half of
        // its hit thickness.  That press belongs to the layout resize, not to
        // the 3D view: capturing it for pointer wrapping makes a rightward
        // drag jump to the opposite side of the viewport instead of resizing.
        if (input.mousePressed &&
            (FindSplitterAt(x, y) >= 0 || SceneSplitterAt(x, y) >= 0 ||
             SceneHorizontalSplitterAt(x, y) >= 0 ||
             SceneMaterialUvSplitterAt(x, y) >= 0 ||
             SceneActionSplitterAt(x, y) >= 0)) {
            return -1;
        }
        Panel* panel = PanelAt(x, y);
        if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
            !panel->scene.loaded) {
            return -1;
        }
        return SceneBodyRect(*panel).contains(x, y) ? panel->id : -1;
    };
    const auto capture = [&](bool pressed, int bit) {
        if (!pressed) {
            return;
        }
        const int id = pressPanel(mouseX_, mouseY_);
        if (id >= 0) {
            sceneWrapPanelId_ = id;
            sceneWrapButtons_ |= bit;
        }
    };
    capture(input.mousePressed, 1);
    capture(input.mousePressedRight, 2);
    capture(input.mousePressedMiddle, 4);

    int panelId = sceneWrapPanelId_;
    const bool modalActive = transformModal_.active;
    if (modalActive) {
        panelId = transformModal_.panelId;
    }
    if (sceneWrapButtons_ == 0 && !modalActive) {
        sceneWrapPanelId_ = -1;
        sceneWrapPendingWarp_ = false;
        return;
    }
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        CancelScenePointerWrap();
        return;
    }
    const Rect body = SceneBodyRect(*panel);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        sceneWrapPendingWarp_ = false;
        return;
    }
    const auto wrapAxis = [](float value, float origin, float extent) {
        const float rel = value - origin;
        if (rel >= 0.0f && rel < extent) {
            return value;
        }
        float wrapped = std::fmod(rel, extent);
        if (wrapped < 0.0f) {
            wrapped += extent;
        }
        return origin + wrapped;
    };
    const float rawX = mouseX_;
    const float rawY = mouseY_;
    const float wrappedX = wrapAxis(rawX, body.x, body.w);
    const float wrappedY = wrapAxis(rawY, body.y, body.h);
    const float shiftX = wrappedX - rawX;
    const float shiftY = wrappedY - rawY;
    if (shiftX == 0.0f && shiftY == 0.0f) {
        sceneWrapPendingWarp_ = false;
        return;
    }
    mouseX_ = wrappedX;
    mouseY_ = wrappedY;
    // Shift every stored drag anchor by the same wrap delta so movement stays
    // continuous instead of jumping by one viewport width / height.
    sceneDragLastX_ += shiftX;
    sceneDragLastY_ += shiftY;
    if (sceneMarquee_.pressed) {
        sceneMarquee_.startX += shiftX;
        sceneMarquee_.startY += shiftY;
        sceneMarquee_.currentX += shiftX;
        sceneMarquee_.currentY += shiftY;
    }
    if (sceneUvBox_.active) {
        sceneUvBox_.startX += shiftX;
        sceneUvBox_.startY += shiftY;
        sceneUvBox_.currentX += shiftX;
        sceneUvBox_.currentY += shiftY;
    }
    if (transformModal_.active) {
        transformModal_.startMouseX += shiftX;
        transformModal_.startMouseY += shiftY;
    }
    sceneWrapPendingX_ = wrappedX;
    sceneWrapPendingY_ = wrappedY;
    sceneWrapPendingWarp_ = true;
}

bool EditorWorkspace::TryStartSceneFlyNavigation(const UiInput& input) {
    if (!MatchesShortcut(input, ShortcutAction::SceneFlyNavigation)) {
        return false;
    }
    // Only start from an idle viewport: never steal the keys from a drag,
    // menu, modal operator or text field.
    if (press_.kind != PressKind::None || draggingPanelId_ >= 0 ||
        draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
        sceneDragPanelId_ >= 0 || activeSplitter_.node != nullptr ||
        activeSceneSplitter_.panelId >= 0 || activeSceneSideSplitter_.panelId >= 0 ||
        activeSceneUvSplitter_.panelId >= 0 || activeSceneActionSplitter_.panelId >= 0 ||
        sceneMarquee_.pressed) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
        return false;
    }
    if (panel->view.cameraPreview.active) {
        return false;
    }
    if (!SceneBodyRect(*panel).contains(mouseX_, mouseY_)) {
        return false;
    }
    panel->view.animating = false;
    CancelScenePointerWrap();
    sceneFly_ = SceneFlyState{};
    sceneFly_.active = true;
    sceneFly_.chordHeld = true;
    sceneFly_.panelId = panel->id;
    sceneFly_.lastTime = input.time;
    sceneFly_.speed = kSceneFlyDefaultSpeed;
    sceneFly_.anchorMouseX = mouseX_;
    sceneFly_.anchorMouseY = mouseY_;
    sceneFly_.viewBefore = panel->view;
    activePanelId_ = panel->id;
    hoverSceneObjectId_ = -1;
    panel->scene.editHover = -1;
    return true;
}

void EditorWorkspace::UpdateSceneFlyNavigation(const UiInput& input) {
    Panel* panel = FindPanel(sceneFly_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty()) {
        FinishSceneFlyNavigation(false);
        return;
    }

    const KeyBinding binding = Shortcuts().Binding(ShortcutAction::SceneFlyNavigation);
    const int chordKey = binding.Valid() ? binding.key : 0;
    const bool chordDown = MatchesShortcut(input, ShortcutAction::SceneFlyNavigation);
    const bool toggleConfirm = chordDown && !sceneFly_.chordHeld;
    if (chordKey != 0 && !chordDown && !ContainsKey(input, chordKey) &&
        !ContainsHeldKey(input, chordKey)) {
        // The shortcut confirms the view only on a fresh press after release;
        // key auto-repeat while it is still held never toggles the mode.
        sceneFly_.chordHeld = false;
    }

    if (ContainsKey(input, GLFW_KEY_ESCAPE) || input.mousePressedRight) {
        CancelSceneFlyNavigation();
        return;
    }
    if (input.mousePressed || toggleConfirm || ContainsKey(input, GLFW_KEY_ENTER) ||
        ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        FinishSceneFlyNavigation(true);
        return;
    }

    SceneViewState& view = panel->view;
    const float dpiScale = std::max(scale_, 0.5f);
    const float lookX = input.pointerDeltaX / dpiScale;
    const float lookY = input.pointerDeltaY / dpiScale;
    // Moving the mouse right turns right (clockwise yaw), moving it down
    // lowers the gaze; the two axes never couple, like a first-person camera.
    // The eye stays fixed while the head turns: changing yaw / pitch in the
    // orbit representation would otherwise circle the eye around the target
    // like a middle-mouse orbit. Re-anchor the target on the same view ray so
    // the camera really rotates in place.
    if (lookX != 0.0f || lookY != 0.0f) {
        const Vec3 eyeBefore = BuildViewportCamera(view, SceneBodyRect(*panel)).eye;
        view.yaw -= lookX * kSceneFlyLookSensitivity;
        view.pitch = std::clamp(view.pitch + lookY * kSceneFlyLookSensitivity,
                                -kSceneFlyMaxPitch, kSceneFlyMaxPitch);
        const float cp = std::cos(view.pitch);
        const Vec3 viewOffset{cp * std::sin(view.yaw), -cp * std::cos(view.yaw),
                              std::sin(view.pitch)};
        view.target = eyeBefore - viewOffset * view.distance;
    }

    if (std::fabs(input.scrollY) > 0.0001f) {
        const float steps = std::clamp(input.scrollY, -10.0f, 10.0f);
        sceneFly_.speed = std::clamp(sceneFly_.speed * std::pow(kSceneFlyWheelFactor, steps),
                                     kSceneFlyMinSpeed, kSceneFlyMaxSpeed);
    }

    float dt = static_cast<float>(input.time - sceneFly_.lastTime);
    sceneFly_.lastTime = input.time;
    if (!(dt > 0.0f)) {
        dt = 0.0f;
    }
    dt = std::min(dt, kSceneFlyMaxStepSeconds);

    auto held = [&](int key) { return ContainsKey(input, key) || ContainsHeldKey(input, key); };
    const float forward = (held(GLFW_KEY_W) ? 1.0f : 0.0f) - (held(GLFW_KEY_S) ? 1.0f : 0.0f);
    const float strafe = (held(GLFW_KEY_D) ? 1.0f : 0.0f) - (held(GLFW_KEY_A) ? 1.0f : 0.0f);
    const float lift = (held(GLFW_KEY_E) ? 1.0f : 0.0f) - (held(GLFW_KEY_Q) ? 1.0f : 0.0f);
    if (dt > 0.0f && (forward != 0.0f || strafe != 0.0f || lift != 0.0f)) {
        const ViewportCamera camera = BuildViewportCamera(view, SceneBodyRect(*panel));
        Vec3 direction = camera.forward * forward + camera.right * strafe +
                         Vec3{0.0f, 0.0f, 1.0f} * lift;
        const float length = std::sqrt(Dot(direction, direction));
        if (length > 1.0e-6f) {
            direction = direction * (1.0f / length);
            float speed = sceneFly_.speed;
            if (input.shift) {
                speed *= kSceneFlyBoost;
            }
            if (input.ctrl) {
                speed *= kSceneFlySlow;
            }
            // The orbit camera looks at target from target + dir * distance.
            // Translating the target translates the eye by the same vector
            // while the facing direction and distance stay untouched.
            view.target = view.target + direction * (speed * dt);
        }
    }
    view.animating = false;
}

// ---------------------------------------------------------------------------
// Blender-style modal transform: G (grab / move), R (rotate) and S (scale).
// The operator starts on the key press, previews live while the mouse moves,
// confirms on LMB / Enter and cancels (restoring the exact starting local
// Transforms) on RMB / Esc. X / Y / Z constrain the operation to a world axis.
// ---------------------------------------------------------------------------

bool EditorWorkspace::TryStartSceneTransformModal(const UiInput& input) {
    if (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle) {
        return false;
    }
    SceneTransformMode mode = SceneTransformMode::None;
    if (MatchesShortcut(input, ShortcutAction::SceneGrab)) {
        mode = SceneTransformMode::Grab;
    } else if (MatchesShortcut(input, ShortcutAction::SceneRotate)) {
        mode = SceneTransformMode::Rotate;
    } else if (MatchesShortcut(input, ShortcutAction::SceneScale)) {
        mode = SceneTransformMode::Scale;
    }
    if (mode == SceneTransformMode::None) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        return false;
    }
    if (panel->view.cameraPreview.active) {
        return false;
    }
    const Rect body = SceneBodyRect(*panel);
    if (!body.contains(mouseX_, mouseY_)) {
        return false;
    }
    SceneUiState& state = panel->scene;
    SceneDocument& doc = state.doc;
    if (state.colliderEditMode && !state.editMode && !state.materialMode && !state.poseMode) {
        // "编辑碰撞体": G / R / S edit the active object's Collider shape
        // (position / rotation / size) instead of its Transform.
        SceneObject* active = doc.FindObject(state.activeObject);
        const int colliderIndex =
            active != nullptr ? std::clamp(state.activeCollider, 0,
                                           std::max(0, active->ColliderCount() - 1))
                              : 0;
        const SceneCollider* activeCollider =
            active != nullptr ? active->ColliderAt(colliderIndex) : nullptr;
        if (active != nullptr && activeCollider != nullptr) {
            const SceneCollider& collider = *activeCollider;
            if (collider.shape == SceneColliderShape::Auto) {
                // An auto (mesh) collider has no independent relative
                // transform. Consume G / R / S as no-ops instead of letting
                // them fall through to an object transform.
                return true;
            }
            const Mat4 world = doc.WorldMatrix(active->id);
            const Vec3 localPivot = collider.shape == SceneColliderShape::Capsule
                                        ? collider.capsulePosition
                                        : collider.boxPosition;
            const Vec3 pivot{
                world.m[0][0] * localPivot.x + world.m[0][1] * localPivot.y +
                    world.m[0][2] * localPivot.z + world.m[0][3],
                world.m[1][0] * localPivot.x + world.m[1][1] * localPivot.y +
                    world.m[1][2] * localPivot.z + world.m[1][3],
                world.m[2][0] * localPivot.x + world.m[2][1] * localPivot.y +
                    world.m[2][2] * localPivot.z + world.m[2][3]};
            const ViewportCamera camera = BuildViewportCamera(panel->view, body);
            SceneTransformModalState modal;
            modal.active = true;
            modal.panelId = panel->id;
            modal.target = SceneTransformTarget::Collider;
            modal.mode = mode;
            modal.axis = SceneTransformAxis::None;
            modal.startMouseX = mouseX_;
            modal.startMouseY = mouseY_;
            modal.pivot = pivot;
            modal.cameraRight = camera.right;
            modal.cameraUp = camera.up;
            modal.cameraForward = camera.forward;
            if (camera.perspective) {
                const float depth = std::max(0.05f, Dot(pivot - camera.eye, camera.forward));
                modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
            } else {
                modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
            }
            modal.dirtyBefore = state.dirty;
            modal.objectIds.push_back(active->id);
            modal.originals.push_back(active->transform);
            modal.colliderObjectId = active->id;
            modal.colliderIndex = colliderIndex;
            modal.colliderOriginal = collider;
            modal.restoreCollider = true;
            transformModal_ = std::move(modal);
            return true;
        }
    }
    if (state.materialMode) {
        // Material Mode: G / R / S transforms the UV selection when the
        // pointer is over the docked UV editor. The 3D side still only
        // assigns materials and never moves geometry.
        const Rect uvDock = SceneMaterialUvPanelRect(*panel);
        if (uvDock.w > 0.0f && uvDock.contains(mouseX_, mouseY_)) {
            return StartSceneUvTransformModal(*panel, mode);
        }
        return false;
    }
    if (state.editMode) {
        // Edit Mode G / R / S acts on the selected mesh elements in world
        // space around the bounding-box center of the affected vertices,
        // then stores the result back in the object's local mesh vertices.
        const SceneObject* object = doc.FindObject(state.editObjectId);
        const std::vector<int> vertices = SceneMeshEditAffectedVertices(*panel);
        if (!object || !object->mesh.has_value() || vertices.empty()) {
            return false;
        }
        const Mat4 world = doc.WorldMatrix(object->id);
        Mat4 worldInverse = IdentityMat4();
        if (!InvertMat4(world, worldInverse)) {
            return false;
        }
        auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
            return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                            matrix.m[0][3],
                        matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                            matrix.m[1][3],
                        matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                            matrix.m[2][3]};
        };
        // Blender's Bounding Box pivot is the midpoint of the world-space
        // axis-aligned bounds of the selected vertices. This is deliberately
        // not their arithmetic mean: for two adjacent cube faces the mean
        // sits inside the selected corner, while Blender's pivot stays at
        // the centre of the selection's bounds (the world origin for the
        // top + side face pair of a unit cube).
        bool haveBounds = false;
        Vec3 boundsMin{};
        Vec3 boundsMax{};
        for (int index : vertices) {
            const Vec3 point =
                transformPoint(world, object->mesh->vertices[static_cast<size_t>(index)]);
            if (!haveBounds) {
                boundsMin = point;
                boundsMax = point;
                haveBounds = true;
            } else {
                boundsMin = {std::min(boundsMin.x, point.x), std::min(boundsMin.y, point.y),
                             std::min(boundsMin.z, point.z)};
                boundsMax = {std::max(boundsMax.x, point.x), std::max(boundsMax.y, point.y),
                             std::max(boundsMax.z, point.z)};
            }
        }
        const Vec3 pivot = (boundsMin + boundsMax) * 0.5f;
        const ViewportCamera camera = BuildViewportCamera(panel->view, body);
        SceneTransformModalState modal;
        modal.active = true;
        modal.panelId = panel->id;
        modal.target = SceneTransformTarget::MeshVertices;
        modal.mode = mode;
        modal.axis = SceneTransformAxis::None;
        modal.startMouseX = mouseX_;
        modal.startMouseY = mouseY_;
        modal.pivot = pivot;
        modal.cameraRight = camera.right;
        modal.cameraUp = camera.up;
        modal.cameraForward = camera.forward;
        if (camera.perspective) {
            const float depth = std::max(0.05f, Dot(pivot - camera.eye, camera.forward));
            modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
        } else {
            modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
        }
        modal.dirtyBefore = state.dirty;
        modal.meshObjectId = object->id;
        modal.meshWorld = world;
        modal.meshWorldInverse = worldInverse;
        modal.meshVertexIndices = vertices;
        for (int index : vertices) {
            modal.meshVerticesOriginal.push_back(object->mesh->vertices[static_cast<size_t>(index)]);
        }
        transformModal_ = std::move(modal);
        return true;
    }
    if (state.poseMode) {
        if (mode != SceneTransformMode::Rotate) {
            return false;
        }
        const SceneObject* object = doc.FindObject(state.editObjectId);
        const int boneIndex = state.selectedBone;
        if (!object || boneIndex < 0 ||
            static_cast<size_t>(boneIndex) >= object->bones.size()) {
            return false;
        }
        const std::vector<Mat4> poses = SceneBonePoseMatrices(doc, object->id);
        const SceneBone& bone = object->bones[static_cast<size_t>(boneIndex)];
        const Mat4& pose = poses[static_cast<size_t>(boneIndex)];
        const Vec3 localHead{
            pose.m[0][0] * bone.head.x + pose.m[0][1] * bone.head.y +
                pose.m[0][2] * bone.head.z + pose.m[0][3],
            pose.m[1][0] * bone.head.x + pose.m[1][1] * bone.head.y +
                pose.m[1][2] * bone.head.z + pose.m[1][3],
            pose.m[2][0] * bone.head.x + pose.m[2][1] * bone.head.y +
                pose.m[2][2] * bone.head.z + pose.m[2][3]};
        const Mat4 world = doc.WorldMatrix(object->id);
        const Vec3 pivot{
            world.m[0][0] * localHead.x + world.m[0][1] * localHead.y +
                world.m[0][2] * localHead.z + world.m[0][3],
            world.m[1][0] * localHead.x + world.m[1][1] * localHead.y +
                world.m[1][2] * localHead.z + world.m[1][3],
            world.m[2][0] * localHead.x + world.m[2][1] * localHead.y +
                world.m[2][2] * localHead.z + world.m[2][3]};
        const ViewportCamera camera = BuildViewportCamera(panel->view, body);
        SceneTransformModalState modal;
        modal.active = true;
        modal.panelId = panel->id;
        modal.target = SceneTransformTarget::PoseBone;
        modal.mode = mode;
        modal.axis = SceneTransformAxis::None;
        modal.startMouseX = mouseX_;
        modal.startMouseY = mouseY_;
        modal.pivot = pivot;
        modal.cameraRight = camera.right;
        modal.cameraUp = camera.up;
        modal.cameraForward = camera.forward;
        if (camera.perspective) {
            const float depth = std::max(0.05f, Dot(pivot - camera.eye, camera.forward));
            modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
        } else {
            modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
        }
        modal.dirtyBefore = state.dirty;
        modal.poseBoneObjectId = object->id;
        modal.poseBoneIndex = boneIndex;
        modal.poseBoneOriginalRotation = bone.rotation;
        transformModal_ = std::move(modal);
        return true;
    }
    std::vector<SceneBoneJointSelection> selectedJoints = state.selectedBoneJoints;
    if (selectedJoints.empty() && state.selectedBoneJoint.Valid()) {
        selectedJoints.push_back(state.selectedBoneJoint);
    }
    if (!selectedJoints.empty()) {
        if (mode != SceneTransformMode::Grab) {
            return false;
        }
        const SceneBoneJointSelection joint = selectedJoints.front();
        const SceneObject* object = doc.FindObject(joint.objectId);
        if (!object) {
            return false;
        }
        const std::vector<Mat4> poses = SceneBonePoseMatrices(doc, object->id);
        const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
            return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y +
                            matrix.m[0][2] * p.z + matrix.m[0][3],
                        matrix.m[1][0] * p.x + matrix.m[1][1] * p.y +
                            matrix.m[1][2] * p.z + matrix.m[1][3],
                            matrix.m[2][0] * p.x + matrix.m[2][1] * p.y +
                            matrix.m[2][2] * p.z + matrix.m[2][3]};
        };
        // Snapshot every selected endpoint, including the per-joint inverse
        // pose so all of them follow the same pointer delta at their own depth.
        std::vector<SceneBoneJointSnapshot> snapshots;
        for (const SceneBoneJointSelection& selected : selectedJoints) {
            if (selected.objectId != object->id || selected.boneIndex < 0 ||
                static_cast<size_t>(selected.boneIndex) >= object->bones.size() ||
                static_cast<size_t>(selected.boneIndex) >= poses.size()) {
                continue;
            }
            const SceneBone& selectedBone =
                object->bones[static_cast<size_t>(selected.boneIndex)];
            SceneBoneJointSnapshot snapshot;
            snapshot.objectId = object->id;
            snapshot.boneIndex = selected.boneIndex;
            snapshot.tail = selected.tail;
            snapshot.original = selected.tail ? selectedBone.tail : selectedBone.head;
            (void)InvertMat4(poses[static_cast<size_t>(selected.boneIndex)],
                             snapshot.inversePose);
            snapshots.push_back(snapshot);
        }
        if (snapshots.empty()) {
            return false;
        }
        const SceneBoneJointSnapshot& primarySnapshot = snapshots.front();
        const Mat4& primaryPose = poses[static_cast<size_t>(primarySnapshot.boneIndex)];
        const Vec3 localPoint = transformPoint(primaryPose, primarySnapshot.original);
        const Mat4 world = doc.WorldMatrix(object->id);
        const Vec3 pivot = transformPoint(world, localPoint);
        const ViewportCamera camera = BuildViewportCamera(panel->view, body);
        SceneTransformModalState modal;
        modal.active = true;
        modal.panelId = panel->id;
        modal.target = SceneTransformTarget::BoneJoint;
        modal.mode = mode;
        modal.axis = SceneTransformAxis::None;
        modal.startMouseX = mouseX_;
        modal.startMouseY = mouseY_;
        modal.pivot = pivot;
        modal.cameraRight = camera.right;
        modal.cameraUp = camera.up;
        modal.cameraForward = camera.forward;
        if (camera.perspective) {
            const float depth = std::max(0.05f, Dot(pivot - camera.eye, camera.forward));
            modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
        } else {
            modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
        }
        modal.dirtyBefore = state.dirty;
        modal.boneJointObjectId = object->id;
        modal.boneJointIndex = primarySnapshot.boneIndex;
        modal.boneJointTail = primarySnapshot.tail;
        modal.boneJointOriginal = primarySnapshot.original;
        modal.boneJointInversePose = primarySnapshot.inversePose;
        modal.boneJoints = std::move(snapshots);
        transformModal_ = std::move(modal);
        return true;
    }
    // Transform selected objects; a selected parent already moves its
    // children, so only top-level selected roots are transformed directly.
    std::vector<int> ids;
    for (const SceneObject& object : doc.Objects()) {
        if (state.selected.count(object.id) == 0 || !object.linkedSceneFile.empty()) {
            continue;
        }
        bool ancestorSelected = false;
        for (int parent = object.parentObjectId; parent != -1;) {
            if (state.selected.count(parent) > 0) {
                ancestorSelected = true;
                break;
            }
            const SceneObject* parentObject = doc.FindObject(parent);
            parent = parentObject ? parentObject->parentObjectId : -1;
        }
        if (!ancestorSelected) {
            ids.push_back(object.id);
        }
    }
    if (ids.empty() && state.activeObject >= 0 && doc.IsObject(state.activeObject) &&
        !doc.SceneObjectIsLinked(state.activeObject)) {
        ids.push_back(state.activeObject);
    }
    if (ids.empty()) {
        return false;
    }
    // UI widgets live in their owning panel's design plane. When every
    // selected object is a widget under the same panel, G / R / S operate on
    // panel-local X/Y (and in-plane rotation) instead of arbitrary world space.
    int uiPanelId = -1;
    bool uiWidgetSelection = true;
    for (int id : ids) {
        const SceneObject* object = doc.FindObject(id);
        if (!object || !object->ui.has_value() ||
            object->ui->type == SceneUiWidgetType::Panel) {
            uiWidgetSelection = false;
            break;
        }
        const int owner = doc.NearestUiPanelAncestor(id);
        if (owner < 0 || (uiPanelId >= 0 && owner != uiPanelId)) {
            uiWidgetSelection = false;
            break;
        }
        uiPanelId = owner;
    }
    bool uiPanelSelection = false;
    if (!uiWidgetSelection && ids.size() == 1) {
        const SceneObject* only = doc.FindObject(ids.front());
        if (only && only->ui.has_value() && only->ui->type == SceneUiWidgetType::Panel) {
            uiWidgetSelection = true;
            uiPanelSelection = true;
            uiPanelId = only->id;
        }
    }
    if (uiWidgetSelection && uiPanelId >= 0) {
        const SceneObject* panelObject = doc.FindObject(uiPanelId);
        if (panelObject && panelObject->ui.has_value() &&
            panelObject->ui->type == SceneUiWidgetType::Panel) {
            const Rect body = SceneBodyRect(*panel);
            const ViewportCamera camera = BuildViewportCamera(panel->view, body);
            Vec2 pivotDesign{};
            for (int id : ids) {
                const SceneObject* object = doc.FindObject(id);
                if (!object) continue;
                Vec2 offset{object->transform.position.x, object->transform.position.y};
                size_t guard = 0;
                for (int parent = object->parentObjectId;
                     parent != -1 && parent != uiPanelId && guard++ <= doc.Objects().size();) {
                    const SceneObject* node = doc.FindObject(parent);
                    if (!node) break;
                    offset.x += node->transform.position.x;
                    offset.y += node->transform.position.y;
                    parent = node->parentObjectId;
                }
                pivotDesign.x += offset.x;
                pivotDesign.y += offset.y;
            }
            pivotDesign.x /= static_cast<float>(ids.size());
            pivotDesign.y /= static_cast<float>(ids.size());
            SceneTransformModalState modal;
            modal.active = true;
            modal.panelId = panel->id;
            modal.target = SceneTransformTarget::UiObjects;
            modal.mode = mode;
            modal.axis = SceneTransformAxis::None;
            modal.startMouseX = mouseX_;
            modal.startMouseY = mouseY_;
            modal.cameraRight = camera.right;
            modal.cameraUp = camera.up;
            modal.cameraForward = camera.forward;
            modal.uiPanelId = uiPanelId;
            modal.uiPivotDesign = pivotDesign;
            modal.uiHud = panelObject->ui->hud;
            modal.uiPanelSelection = uiPanelSelection;
            modal.uiPanelScaleX =
                std::max(0.001f, std::fabs(panelObject->transform.scale.x));
            modal.uiPanelScaleY =
                std::max(0.001f, std::fabs(panelObject->transform.scale.y));
            if (modal.uiHud) {
                modal.uiFit =
                    std::min(body.w / std::max(1.0f, panelObject->ui->hudDesignSize.x),
                             body.h / std::max(1.0f, panelObject->ui->hudDesignSize.y));
                if (uiPanelSelection) {
                    // HUD panel Transform.position is a design-space offset
                    // from the anchor (not scaled by the panel size scale).
                    modal.uiPanelScaleX = 1.0f;
                    modal.uiPanelScaleY = 1.0f;
                }
                modal.pivot = {0.0f, 0.0f, 0.0f};
                modal.unitsPerPixel = 1.0f;
            } else {
                const Mat4 panelWorld = doc.WorldMatrix(uiPanelId);
                modal.uiWorldU = {panelWorld.m[0][0] * 0.01f, panelWorld.m[1][0] * 0.01f,
                                  panelWorld.m[2][0] * 0.01f};
                modal.uiWorldV = {panelWorld.m[0][2] * 0.01f, panelWorld.m[1][2] * 0.01f,
                                  panelWorld.m[2][2] * 0.01f};
                const Vec3 pivotWorld{
                    panelWorld.m[0][0] * pivotDesign.x * 0.01f +
                        panelWorld.m[0][2] * pivotDesign.y * 0.01f + panelWorld.m[0][3],
                    panelWorld.m[1][0] * pivotDesign.x * 0.01f +
                        panelWorld.m[1][2] * pivotDesign.y * 0.01f + panelWorld.m[1][3],
                    panelWorld.m[2][0] * pivotDesign.x * 0.01f +
                        panelWorld.m[2][2] * pivotDesign.y * 0.01f + panelWorld.m[2][3]};
                modal.pivot = pivotWorld;
                if (camera.perspective) {
                    const float depth = std::max(0.05f, Dot(pivotWorld - camera.eye, camera.forward));
                    modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
                } else {
                    modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
                }
            }
            modal.dirtyBefore = state.dirty;
            for (int id : ids) {
                const SceneObject* object = doc.FindObject(id);
                if (!object) continue;
                modal.objectIds.push_back(id);
                modal.originals.push_back(object->transform);
            }
            transformModal_ = std::move(modal);
            return true;
        }
    }
    // S on a selection made up only of area lights scales what the light
    // emits (Rectangle Width / Height, Disc Radius). The object's Transform
    // stays untouched, so moving or rotating the light afterwards still
    // works exactly as before. Other lights, meshes and mixed selections keep
    // the regular Transform scale below.
    bool areaEmitterScale = mode == SceneTransformMode::Scale && !ids.empty();
    if (areaEmitterScale) {
        for (int id : ids) {
            const SceneObject* object = doc.FindObject(id);
            if (!object || !object->light.has_value() ||
                object->light->type != SceneLightType::Area) {
                areaEmitterScale = false;
                break;
            }
        }
    }
    // Pivot: median of the transformed objects' world origins (Blender's
    // default Median Point pivot).
    Vec3 pivot{};
    for (int id : ids) {
        const Mat4 world = doc.WorldMatrix(id);
        pivot = pivot + Vec3{world.m[0][3], world.m[1][3], world.m[2][3]};
    }
    pivot = pivot * (1.0f / static_cast<float>(ids.size()));
    const ViewportCamera camera = BuildViewportCamera(panel->view, body);
    SceneTransformModalState modal;
    modal.active = true;
    modal.panelId = panel->id;
    modal.target = areaEmitterScale ? SceneTransformTarget::AreaLightEmitter
                                    : SceneTransformTarget::Objects;
    modal.mode = mode;
    modal.axis = SceneTransformAxis::None;
    modal.startMouseX = mouseX_;
    modal.startMouseY = mouseY_;
    modal.pivot = pivot;
    modal.cameraRight = camera.right;
    modal.cameraUp = camera.up;
    modal.cameraForward = camera.forward;
    if (camera.perspective) {
        const float depth = std::max(0.05f, Dot(pivot - camera.eye, camera.forward));
        modal.unitsPerPixel = depth / std::max(camera.focal, 1.0f);
    } else {
        modal.unitsPerPixel = 1.0f / std::max(camera.orthoScale, 1.0e-6f);
    }
    modal.dirtyBefore = state.dirty;
    for (int id : ids) {
        const SceneObject* object = doc.FindObject(id);
        if (!object) {
            continue;
        }
        modal.objectIds.push_back(id);
        modal.originals.push_back(object->transform);
        if (areaEmitterScale && object->light.has_value()) {
            modal.lightOriginals.push_back(*object->light);
        }
    }
    if (modal.objectIds.empty()) {
        return false;
    }
    transformModal_ = std::move(modal);
    return true;
}

void EditorWorkspace::ApplySceneTransformModalDelta(const Vec3& delta, float angle, float factor,
                                                    bool identityDelta) {
    if (!transformModal_.active) {
        return;
    }
    Panel* panel = FindPanel(transformModal_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
        transformModal_ = SceneTransformModalState{};
        return;
    }
    SceneUiState& state = panel->scene;
    SceneDocument& doc = state.doc;
    const Vec3 axisVector = transformModal_.axis == SceneTransformAxis::X
                                ? Vec3{1.0f, 0.0f, 0.0f}
                                : (transformModal_.axis == SceneTransformAxis::Y
                                       ? Vec3{0.0f, 1.0f, 0.0f}
                                       : (transformModal_.axis == SceneTransformAxis::Z
                                              ? Vec3{0.0f, 0.0f, 1.0f}
                                              : Vec3{}));
    Mat4 deltaMatrix = IdentityMat4();
    Vec3 appliedDelta{};
    float appliedAngle = 0.0f;
    float appliedFactor = 1.0f;
    if (transformModal_.mode == SceneTransformMode::Grab ||
        transformModal_.mode == SceneTransformMode::Extrude) {
        appliedDelta = delta;
        appliedAngle = 0.0f;
        appliedFactor = 1.0f;
        identityDelta = Dot(delta, delta) < 1.0e-16f;
        deltaMatrix = TranslationMat4(delta);
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        const Vec3 axisWorld = transformModal_.axis == SceneTransformAxis::None
                                   ? transformModal_.cameraForward
                                   : axisVector;
        appliedAngle = angle;
        appliedDelta = {};
        appliedFactor = 1.0f;
        identityDelta = std::fabs(angle) < 1.0e-9f;
        const Mat4 rotation = RotationAxisAngleMat4(axisWorld, angle);
        deltaMatrix = MultiplyMat4(
            TranslationMat4(transformModal_.pivot),
            MultiplyMat4(rotation, TranslationMat4(transformModal_.pivot * -1.0f)));
    } else {
        appliedDelta = {};
        appliedAngle = 0.0f;
        appliedFactor = factor;
        identityDelta = std::fabs(factor - 1.0f) < 1.0e-9f;
        if (transformModal_.target == SceneTransformTarget::AreaLightEmitter) {
            // Emitter dimensions must stay positive like the Light Inspector
            // fields. The mouse path already clamps to the same minimum;
            // numeric input such as "0" or a negative value is clamped too.
            appliedFactor = std::isfinite(factor) ? std::max(factor, 0.001f) : 1.0f;
            identityDelta = std::fabs(appliedFactor - 1.0f) < 1.0e-9f;
        }
        Vec3 scale{1.0f, 1.0f, 1.0f};
        if (transformModal_.axis == SceneTransformAxis::None) {
            scale = {factor, factor, factor};
        } else if (transformModal_.axis == SceneTransformAxis::X) {
            scale.x = factor;
        } else if (transformModal_.axis == SceneTransformAxis::Y) {
            scale.y = factor;
        } else {
            scale.z = factor;
        }
        deltaMatrix = MultiplyMat4(
            TranslationMat4(transformModal_.pivot),
            MultiplyMat4(ScaleMat4(scale), TranslationMat4(transformModal_.pivot * -1.0f)));
    }
    transformModal_.lastDelta = appliedDelta;
    transformModal_.lastAngle = appliedAngle;
    transformModal_.lastFactor = appliedFactor;
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        SceneObject* object = doc.FindObject(transformModal_.meshObjectId);
        bool changed = false;
        if (object && object->mesh.has_value()) {
            SceneMesh& mesh = *object->mesh;
            const Vec2 pivot = transformModal_.uvPivot;
            for (size_t i = 0; i < transformModal_.uvCorners.size(); ++i) {
                const int face = transformModal_.uvCorners[i].first;
                const int corner = transformModal_.uvCorners[i].second;
                if (face < 0 || corner < 0 ||
                    static_cast<size_t>(face) >= mesh.polygonUVs.size() ||
                    static_cast<size_t>(corner) >=
                        mesh.polygonUVs[static_cast<size_t>(face)].size() ||
                    i >= transformModal_.uvOriginals.size()) {
                    continue;
                }
                const Vec2 original = transformModal_.uvOriginals[i];
                Vec2 next = original;
                if (!identityDelta) {
                    if (transformModal_.mode == SceneTransformMode::Grab) {
                        next = {original.x + appliedDelta.x, original.y + appliedDelta.y};
                    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
                        const float c = std::cos(appliedAngle);
                        const float s = std::sin(appliedAngle);
                        const float x = original.x - pivot.x;
                        const float y = original.y - pivot.y;
                        next = {pivot.x + x * c - y * s, pivot.y + x * s + y * c};
                    } else {
                        const float sx = (transformModal_.axis == SceneTransformAxis::None ||
                                          transformModal_.axis == SceneTransformAxis::X)
                                             ? appliedFactor
                                             : 1.0f;
                        const float sy = (transformModal_.axis == SceneTransformAxis::None ||
                                          transformModal_.axis == SceneTransformAxis::Y)
                                             ? appliedFactor
                                             : 1.0f;
                        next = {pivot.x + (original.x - pivot.x) * sx,
                                pivot.y + (original.y - pivot.y) * sy};
                    }
                    if (!std::isfinite(next.x) || !std::isfinite(next.y)) {
                        next = original;
                    }
                }
                mesh.polygonUVs[static_cast<size_t>(face)][static_cast<size_t>(corner)] = next;
                if (std::fabs(next.x - original.x) > 1.0e-6f ||
                    std::fabs(next.y - original.y) > 1.0e-6f) {
                    changed = true;
                }
            }
        }
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::MeshVertices) {
        SceneObject* object = doc.FindObject(transformModal_.meshObjectId);
        bool changed = false;
        if (object && object->mesh.has_value()) {
            auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
                return Vec3{
                    matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z +
                        matrix.m[0][3],
                    matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z +
                        matrix.m[1][3],
                    matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z +
                        matrix.m[2][3]};
            };
            for (size_t i = 0; i < transformModal_.meshVertexIndices.size(); ++i) {
                const int index = transformModal_.meshVertexIndices[i];
                if (index < 0 ||
                    static_cast<size_t>(index) >= object->mesh->vertices.size()) {
                    continue;
                }
                const Vec3& original = transformModal_.meshVerticesOriginal[i];
                Vec3 next = original;
                if (!identityDelta) {
                    const Vec3 worldOriginal =
                        transformPoint(transformModal_.meshWorld, original);
                    const Vec3 worldNext = transformPoint(deltaMatrix, worldOriginal);
                    next = transformPoint(transformModal_.meshWorldInverse, worldNext);
                    if (!std::isfinite(next.x) || !std::isfinite(next.y) ||
                        !std::isfinite(next.z)) {
                        next = original;
                    }
                }
                object->mesh->vertices[static_cast<size_t>(index)] = next;
                if (std::fabs(next.x - original.x) > 1.0e-6f ||
                    std::fabs(next.y - original.y) > 1.0e-6f ||
                    std::fabs(next.z - original.z) > 1.0e-6f) {
                    changed = true;
                }
            }
        }
        // Extrude already changed the topology when it started, so even a
        // zero distance confirmation is a real, undoable edit.
        transformModal_.changed = changed || transformModal_.mode == SceneTransformMode::Extrude;
        const bool dirty = transformModal_.dirtyBefore || transformModal_.changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::Collider) {
        SceneObject* object = doc.FindObject(transformModal_.colliderObjectId);
        SceneCollider* colliderTarget =
            object != nullptr ? object->ColliderAt(transformModal_.colliderIndex) : nullptr;
        if (colliderTarget == nullptr || !transformModal_.restoreCollider) {
            transformModal_.changed = false;
            return;
        }
        const SceneCollider& original = transformModal_.colliderOriginal;
        SceneCollider next = original;
        const Mat4 world = doc.WorldMatrix(object->id);
        const auto toLocalVector = [&](const Vec3& d) {
            const float c0[3] = {world.m[0][0], world.m[1][0], world.m[2][0]};
            const float c1[3] = {world.m[0][1], world.m[1][1], world.m[2][1]};
            const float c2[3] = {world.m[0][2], world.m[1][2], world.m[2][2]};
            const float d3[3] = {d.x, d.y, d.z};
            const auto project = [&](const float c[3]) {
                const float lenSq = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
                return lenSq > 1.0e-12f ? (d3[0] * c[0] + d3[1] * c[1] + d3[2] * c[2]) / lenSq
                                        : 0.0f;
            };
            return Vec3{project(c0), project(c1), project(c2)};
        };
        if (!identityDelta) {
            if (transformModal_.mode == SceneTransformMode::Grab) {
                const Vec3 delta = toLocalVector(appliedDelta);
                Vec3& position =
                    next.shape == SceneColliderShape::Capsule ? next.capsulePosition
                                                              : next.boxPosition;
                position.x += delta.x;
                position.y += delta.y;
                position.z += delta.z;
            } else if (transformModal_.mode == SceneTransformMode::Rotate) {
                // Capsules only expose a direction axis, so rotation applies
                // to Box / Auto shapes; convert the world rotation delta into
                // the object's local frame and add it to the box Euler angles.
                if (next.shape != SceneColliderShape::Capsule) {
                    Mat4 inverse = IdentityMat4();
                    if (InvertMat4(world, inverse)) {
                        const Mat4 localDelta =
                            MultiplyMat4(MultiplyMat4(inverse, deltaMatrix), world);
                        const SceneTransform local = DecomposeSceneMatrix(localDelta);
                        next.boxRotation.x = original.boxRotation.x + local.rotation.x;
                        next.boxRotation.y = original.boxRotation.y + local.rotation.y;
                        next.boxRotation.z = original.boxRotation.z + local.rotation.z;
                    }
                }
            } else {
                const float factor = appliedFactor;
                if (next.shape == SceneColliderShape::Capsule) {
                    const int dir = static_cast<int>(original.capsuleDirection);
                    const bool scaleRadius = transformModal_.axis == SceneTransformAxis::None ||
                                             static_cast<int>(transformModal_.axis) - 1 != dir;
                    const bool scaleHeight = transformModal_.axis == SceneTransformAxis::None ||
                                             static_cast<int>(transformModal_.axis) - 1 == dir;
                    if (scaleRadius) {
                        next.capsuleRadius =
                            std::max(0.001f, original.capsuleRadius * std::max(factor, 0.0001f));
                    }
                    if (scaleHeight) {
                        next.capsuleHeight =
                            std::max(0.0f, original.capsuleHeight * std::max(factor, 0.0001f));
                    }
                } else {
                    const auto scaled = [&](float value) {
                        return std::max(0.001f, value * std::max(factor, 0.0001f));
                    };
                    if (transformModal_.axis == SceneTransformAxis::None ||
                        transformModal_.axis == SceneTransformAxis::X) {
                        next.boxScale.x = scaled(original.boxScale.x);
                    }
                    if (transformModal_.axis == SceneTransformAxis::None ||
                        transformModal_.axis == SceneTransformAxis::Y) {
                        next.boxScale.y = scaled(original.boxScale.y);
                    }
                    if (transformModal_.axis == SceneTransformAxis::None ||
                        transformModal_.axis == SceneTransformAxis::Z) {
                        next.boxScale.z = scaled(original.boxScale.z);
                    }
                }
            }
        }
        *colliderTarget = next;
        const auto sameCollider = [](const SceneCollider& a, const SceneCollider& b) {
            const auto sameVec = [](const Vec3& x, const Vec3& y) {
                return x.x == y.x && x.y == y.y && x.z == y.z;
            };
            return a.isTrigger == b.isTrigger && a.friction == b.friction &&
                   a.bounciness == b.bounciness && a.shape == b.shape &&
                   sameVec(a.boxPosition, b.boxPosition) &&
                   sameVec(a.boxRotation, b.boxRotation) &&
                   sameVec(a.boxScale, b.boxScale) &&
                   sameVec(a.capsulePosition, b.capsulePosition) &&
                   a.capsuleRadius == b.capsuleRadius &&
                   a.capsuleHeight == b.capsuleHeight &&
                   a.capsuleDirection == b.capsuleDirection;
        };
        const bool changed = !sameCollider(next, original);
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::AreaLightEmitter) {
        bool changed = false;
        const size_t count =
            std::min(transformModal_.objectIds.size(), transformModal_.lightOriginals.size());
        for (size_t i = 0; i < count; ++i) {
            SceneObject* object = doc.FindObject(transformModal_.objectIds[i]);
            if (!object || !object->light.has_value()) {
                continue;
            }
            const SceneLight& original = transformModal_.lightOriginals[i];
            SceneLight next = original;
            if (!identityDelta && transformModal_.mode == SceneTransformMode::Scale) {
                // The emitter lies in local XY: X / Y constrain a Rectangle's
                // Width / Height. A Disc has one Radius, so either in-plane
                // axis scales it uniformly. Z adds no thickness and is a
                // no-op, just like scaling an infinitely thin surface along
                // its normal.
                auto scaled = [&](float value) {
                    const float result = value * appliedFactor;
                    return std::isfinite(result) && result > 0.0f ? result : value;
                };
                if (original.areaShape == SceneAreaLightShape::Rectangle) {
                    if (transformModal_.axis == SceneTransformAxis::None ||
                        transformModal_.axis == SceneTransformAxis::X) {
                        next.areaWidth = scaled(original.areaWidth);
                    }
                    if (transformModal_.axis == SceneTransformAxis::None ||
                        transformModal_.axis == SceneTransformAxis::Y) {
                        next.areaHeight = scaled(original.areaHeight);
                    }
                } else if (transformModal_.axis != SceneTransformAxis::Z) {
                    next.areaRadius = scaled(original.areaRadius);
                }
            }
            *object->light = next;
            if (!SameSceneAreaLightDimensions(next, original)) {
                changed = true;
            }
        }
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::BoneJoint) {
        std::vector<SceneBoneJointSnapshot> snapshots = transformModal_.boneJoints;
        if (snapshots.empty()) {
            SceneBoneJointSnapshot legacy;
            legacy.objectId = transformModal_.boneJointObjectId;
            legacy.boneIndex = transformModal_.boneJointIndex;
            legacy.tail = transformModal_.boneJointTail;
            legacy.original = transformModal_.boneJointOriginal;
            legacy.inversePose = transformModal_.boneJointInversePose;
            snapshots.push_back(legacy);
        }
        const auto transformPoint = [](const Mat4& matrix, const Vec3& p) {
            return Vec3{matrix.m[0][0] * p.x + matrix.m[0][1] * p.y +
                            matrix.m[0][2] * p.z + matrix.m[0][3],
                        matrix.m[1][0] * p.x + matrix.m[1][1] * p.y +
                            matrix.m[1][2] * p.z + matrix.m[1][3],
                        matrix.m[2][0] * p.x + matrix.m[2][1] * p.y +
                            matrix.m[2][2] * p.z + matrix.m[2][3]};
        };
        bool changed = false;
        for (const SceneBoneJointSnapshot& snapshot : snapshots) {
            SceneObject* object = doc.FindObject(snapshot.objectId);
            if (!object || snapshot.boneIndex < 0 ||
                static_cast<size_t>(snapshot.boneIndex) >= object->bones.size()) {
                continue;
            }
            SceneBone& bone = object->bones[static_cast<size_t>(snapshot.boneIndex)];
            Vec3* point = snapshot.tail ? &bone.tail : &bone.head;
            Vec3 next = snapshot.original;
            if (!identityDelta) {
                const Mat4 world = doc.WorldMatrix(object->id);
                Mat4 worldInverse = IdentityMat4();
                if (InvertMat4(world, worldInverse)) {
                    const Vec3 localPoint =
                        transformPoint(worldInverse, transformModal_.pivot + appliedDelta);
                    next = transformPoint(snapshot.inversePose, localPoint);
                    if (!std::isfinite(next.x) || !std::isfinite(next.y) ||
                        !std::isfinite(next.z)) {
                        next = snapshot.original;
                    }
                }
            }
            *point = next;
            changed = changed ||
                      std::fabs(next.x - snapshot.original.x) > 1.0e-5f ||
                      std::fabs(next.y - snapshot.original.y) > 1.0e-5f ||
                      std::fabs(next.z - snapshot.original.z) > 1.0e-5f;
        }
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::PoseBone) {
        SceneObject* object = doc.FindObject(transformModal_.poseBoneObjectId);
        const int boneIndex = transformModal_.poseBoneIndex;
        if (!object || boneIndex < 0 ||
            static_cast<size_t>(boneIndex) >= object->bones.size()) {
            transformModal_.changed = false;
            return;
        }
        const Vec3 original = transformModal_.poseBoneOriginalRotation;
        Vec3 next = original;
        if (!identityDelta) {
            // Convert the view-plane rotation from world space into the
            // object-local rest space of the bone's Euler rotation.
            const Mat4 world = doc.WorldMatrix(object->id);
            Mat4 worldInverse = IdentityMat4();
            if (InvertMat4(world, worldInverse)) {
                const Mat4 localDelta =
                    MultiplyMat4(MultiplyMat4(worldInverse, deltaMatrix), world);
                SceneTransform rotationOnly;
                rotationOnly.rotation = original;
                const Mat4 rotated =
                    MultiplyMat4(localDelta, SceneLocalMatrix(rotationOnly));
                next = DecomposeSceneMatrix(rotated).rotation;
                if (!std::isfinite(next.x) || !std::isfinite(next.y) ||
                    !std::isfinite(next.z)) {
                    next = original;
                }
            }
        }
        object->bones[static_cast<size_t>(boneIndex)].rotation = next;
        const bool changed = std::fabs(next.x - original.x) > 1.0e-5f ||
                             std::fabs(next.y - original.y) > 1.0e-5f ||
                             std::fabs(next.z - original.z) > 1.0e-5f;
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::UiObjects) {
        bool changed = false;
        const Vec2 pivot = transformModal_.uiPivotDesign;
        const float cs = std::cos(appliedAngle);
        const float sn = std::sin(appliedAngle);
        for (size_t i = 0; i < transformModal_.objectIds.size(); ++i) {
            SceneObject* object = doc.FindObject(transformModal_.objectIds[i]);
            if (!object) continue;
            const SceneTransform& original = transformModal_.originals[i];
            if (identityDelta) {
                object->transform = original;
                continue;
            }
            SceneTransform next = original;
            if (transformModal_.uiPanelSelection) {
                const float sx = (transformModal_.axis == SceneTransformAxis::None ||
                                  transformModal_.axis == SceneTransformAxis::X)
                                     ? appliedFactor
                                     : 1.0f;
                const float sy = (transformModal_.axis == SceneTransformAxis::None ||
                                  transformModal_.axis == SceneTransformAxis::Y)
                                     ? appliedFactor
                                     : 1.0f;
                if (transformModal_.mode == SceneTransformMode::Grab) {
                    if (transformModal_.uiHud) {
                        next.position.x += appliedDelta.x;
                        next.position.y += appliedDelta.y;
                    } else {
                        next.position.x += transformModal_.uiWorldU.x * appliedDelta.x +
                                           transformModal_.uiWorldV.x * appliedDelta.y;
                        next.position.y += transformModal_.uiWorldU.y * appliedDelta.x +
                                           transformModal_.uiWorldV.y * appliedDelta.y;
                        next.position.z += transformModal_.uiWorldU.z * appliedDelta.x +
                                           transformModal_.uiWorldV.z * appliedDelta.y;
                    }
                } else if (transformModal_.mode == SceneTransformMode::Rotate) {
                    const float degrees =
                        appliedAngle * 180.0f / 3.14159265358979323846f;
                    if (transformModal_.uiHud) {
                        next.rotation.z = original.rotation.z + degrees;
                    } else {
                        next.rotation.y = original.rotation.y + degrees;
                    }
                } else {
                    if (transformModal_.uiHud) {
                        next.scale.x = original.scale.x * sx;
                        next.scale.y = original.scale.y * sy;
                    } else {
                        next.scale.x = original.scale.x * sx;
                        next.scale.z = original.scale.z * sy;
                    }
                }
            } else if (transformModal_.mode == SceneTransformMode::Grab) {
                next.position.x += appliedDelta.x;
                next.position.y += appliedDelta.y;
            } else if (transformModal_.mode == SceneTransformMode::Rotate) {
                const float px = original.position.x - pivot.x;
                const float py = original.position.y - pivot.y;
                next.position.x = pivot.x + px * cs - py * sn;
                next.position.y = pivot.y + px * sn + py * cs;
                next.rotation.z = original.rotation.z + appliedAngle * 180.0f / 3.14159265358979323846f;
            } else {
                const float sx = (transformModal_.axis == SceneTransformAxis::None ||
                                  transformModal_.axis == SceneTransformAxis::X)
                                     ? appliedFactor
                                     : 1.0f;
                const float sy = (transformModal_.axis == SceneTransformAxis::None ||
                                  transformModal_.axis == SceneTransformAxis::Y)
                                     ? appliedFactor
                                     : 1.0f;
                next.position.x = pivot.x + (original.position.x - pivot.x) * sx;
                next.position.y = pivot.y + (original.position.y - pivot.y) * sy;
                next.scale.x = original.scale.x * sx;
                next.scale.y = original.scale.y * sy;
            }
            const auto finite = [](float v) { return std::isfinite(v); };
            if (!finite(next.position.x) || !finite(next.position.y) ||
                !finite(next.rotation.z) || !finite(next.scale.x) || !finite(next.scale.y)) {
                next = original;
            }
            object->transform = next;
            if (!SameSceneTransform(next, original)) {
                changed = true;
            }
        }
        transformModal_.changed = changed;
        const bool dirty = transformModal_.dirtyBefore || changed;
        if (state.dirty != dirty) {
            state.dirty = dirty;
            RefreshSceneTitle(*panel);
        }
        return;
    }
    bool changed = false;
    for (size_t i = 0; i < transformModal_.objectIds.size(); ++i) {
        SceneObject* object = doc.FindObject(transformModal_.objectIds[i]);
        if (!object) {
            continue;
        }
        const SceneTransform& original = transformModal_.originals[i];
        if (identityDelta) {
            object->transform = original;
            continue;
        }
        SceneTransform next;
        if (transformModal_.mode == SceneTransformMode::Grab &&
            object->parentObjectId < 0) {
            // Root objects translate directly in world space.
            next = original;
            next.position = original.position + appliedDelta;
        } else {
            // world = parentWorld * parentInverse * local. The object's world
            // transform is moved by deltaMatrix around the pivot; convert that
            // back into a local Transform. Parents are not transformed
            // themselves here (selected ancestors are excluded above), so the
            // basis between local and world stays constant during the drag.
            Mat4 basis = IdentityMat4();
            if (object->parentObjectId >= 0 && doc.IsObject(object->parentObjectId)) {
                basis = MultiplyMat4(doc.WorldMatrix(object->parentObjectId),
                                     object->parentInverse);
            }
            Mat4 basisInverse = IdentityMat4();
            if (!InvertMat4(basis, basisInverse)) {
                basisInverse = IdentityMat4();
            }
            const Mat4 local = SceneLocalMatrix(original);
            const Mat4 localNext = MultiplyMat4(
                MultiplyMat4(MultiplyMat4(basisInverse, deltaMatrix), basis), local);
            next = DecomposeSceneMatrix(localNext);
            const auto finite = [](float v) { return std::isfinite(v); };
            if (!finite(next.position.x) || !finite(next.position.y) ||
                !finite(next.position.z) || !finite(next.rotation.x) ||
                !finite(next.rotation.y) || !finite(next.rotation.z) ||
                !finite(next.scale.x) || !finite(next.scale.y) || !finite(next.scale.z)) {
                next = original;
            }
        }
        object->transform = next;
        if (!SameSceneTransform(next, original)) {
            changed = true;
        }
    }
    transformModal_.changed = changed;
    const bool dirty = transformModal_.dirtyBefore || changed;
    if (state.dirty != dirty) {
        state.dirty = dirty;
        RefreshSceneTitle(*panel);
    }
}

void EditorWorkspace::ApplySceneTransformModalAt(float mouseX, float mouseY) {
    if (!transformModal_.active) {
        return;
    }
    const float dx = mouseX - transformModal_.startMouseX;
    const float dy = mouseY - transformModal_.startMouseY;
    const float units = transformModal_.unitsPerPixel;
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        Panel* panel = FindPanel(transformModal_.panelId);
        if (!panel || panel->type != PanelType::SceneEditor) {
            return;
        }
        const Rect canvas = SceneMaterialUvCanvasRect(*panel);
        // Screen travel maps through the current UV zoom so grabbed UV
        // vertices stay under the pointer at every zoom / pan position.
        const float pixelsPerUnit = UvEditorPixelsPerUnit(canvas, panel->uvView);
        const float du = dx / pixelsPerUnit;
        const float dv = -dy / pixelsPerUnit;
        if (transformModal_.mode == SceneTransformMode::Grab) {
            Vec2 delta{du, dv};
            if (transformModal_.axis == SceneTransformAxis::X) {
                delta.y = 0.0f; // X locks to the horizontal U axis.
            } else if (transformModal_.axis == SceneTransformAxis::Y) {
                delta.x = 0.0f; // Y locks to the vertical V axis.
            } else if (transformModal_.axis == SceneTransformAxis::Z) {
                delta = {};
            }
            ApplySceneTransformModalDelta({delta.x, delta.y, 0.0f}, 0.0f, 1.0f,
                                          std::fabs(delta.x) < 1.0e-9f &&
                                              std::fabs(delta.y) < 1.0e-9f);
        } else if (transformModal_.mode == SceneTransformMode::Rotate) {
            const float angle = dx * (kPi / 360.0f);
            ApplySceneTransformModalDelta({}, angle, 1.0f, std::fabs(angle) < 1.0e-9f);
        } else {
            const float factor = std::max(0.001f, 1.0f + dx * 0.01f);
            ApplySceneTransformModalDelta({}, 0.0f, factor, std::fabs(factor - 1.0f) < 1.0e-9f);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::UiObjects) {
        if (transformModal_.mode == SceneTransformMode::Rotate) {
            const float uiAngle = dx * (kPi / 360.0f);
            ApplySceneTransformModalDelta({}, uiAngle, 1.0f,
                                          std::fabs(uiAngle) < 1.0e-9f);
            return;
        }
        if (transformModal_.mode == SceneTransformMode::Scale) {
            const float uiFactor = std::max(0.001f, 1.0f + dx * 0.01f);
            ApplySceneTransformModalDelta({}, 0.0f, uiFactor,
                                          std::fabs(uiFactor - 1.0f) < 1.0e-9f);
            return;
        }
        Vec2 designDelta{};
        if (transformModal_.uiHud) {
            const float scaleX =
                std::max(1.0e-5f, transformModal_.uiFit * transformModal_.uiPanelScaleX);
            const float scaleY =
                std::max(1.0e-5f, transformModal_.uiFit * transformModal_.uiPanelScaleY);
            designDelta = {dx / scaleX, -dy / scaleY};
        } else {
            const float units = std::max(transformModal_.unitsPerPixel, 1.0e-8f);
            const float a = Dot(transformModal_.uiWorldU, transformModal_.cameraRight) / units;
            const float b = Dot(transformModal_.uiWorldV, transformModal_.cameraRight) / units;
            const float c = -Dot(transformModal_.uiWorldU, transformModal_.cameraUp) / units;
            const float d = -Dot(transformModal_.uiWorldV, transformModal_.cameraUp) / units;
            const float det = a * d - b * c;
            if (std::fabs(det) > 1.0e-9f) {
                designDelta = {(dx * d - b * dy) / det, (a * dy - dx * c) / det};
            } else {
                designDelta = {dx, -dy};
            }
        }
        if (transformModal_.axis == SceneTransformAxis::X) {
            designDelta.y = 0.0f;
        } else if (transformModal_.axis == SceneTransformAxis::Y) {
            designDelta.x = 0.0f;
        } else if (transformModal_.axis == SceneTransformAxis::Z) {
            designDelta = {};
        }
        ApplySceneTransformModalDelta({designDelta.x, designDelta.y, 0.0f}, 0.0f, 1.0f,
                                      std::fabs(designDelta.x) < 1.0e-9f &&
                                          std::fabs(designDelta.y) < 1.0e-9f);
        return;
    }
    Vec3 delta{};
    float angle = 0.0f;
    float factor = 1.0f;
    if (transformModal_.mode == SceneTransformMode::Extrude) {
        // Extrude moves the new region along its averaged normal. Moving the
        // mouse along that direction on screen pushes the region outward;
        // typing a number or locking X / Y / Z uses the same direction vector.
        const Vec3 direction =
            transformModal_.axis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (transformModal_.axis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (transformModal_.axis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        const float sx = Dot(direction, transformModal_.cameraRight) / std::max(units, 1.0e-8f);
        const float sy = -Dot(direction, transformModal_.cameraUp) / std::max(units, 1.0e-8f);
        const float lengthSq = sx * sx + sy * sy;
        float distance = 0.0f;
        if (lengthSq > 1.0e-6f) {
            distance = (dx * sx + dy * sy) / lengthSq;
        } else {
            // The extrude direction points straight at or away from the
            // camera. Fall back to vertical mouse travel so dragging up still
            // extrudes positively.
            distance = -dy * units;
        }
        delta = direction * distance;
        ApplySceneTransformModalDelta(delta, 0.0f, 1.0f, Dot(delta, delta) < 1.0e-16f);
    } else if (transformModal_.mode == SceneTransformMode::Grab) {
        if (transformModal_.axis == SceneTransformAxis::None) {
            // Translation parallel to the view plane through the pivot.
            delta = transformModal_.cameraRight * (dx * units) +
                    transformModal_.cameraUp * (-dy * units);
        } else {
            const Vec3 axisVector = transformModal_.axis == SceneTransformAxis::X
                                        ? Vec3{1.0f, 0.0f, 0.0f}
                                        : (transformModal_.axis == SceneTransformAxis::Y
                                               ? Vec3{0.0f, 1.0f, 0.0f}
                                               : Vec3{0.0f, 0.0f, 1.0f});
            // Project the world axis onto the screen and move along it so the
            // pivot follows the mouse as closely as possible.
            const float sx =
                Dot(axisVector, transformModal_.cameraRight) / std::max(units, 1.0e-8f);
            const float sy =
                -Dot(axisVector, transformModal_.cameraUp) / std::max(units, 1.0e-8f);
            const float lengthSq = sx * sx + sy * sy;
            float t = 0.0f;
            if (lengthSq > 1.0e-6f) {
                t = (dx * sx + dy * sy) / lengthSq;
            } else {
                // The axis points straight at the camera: fall back to
                // horizontal mouse movement.
                t = dx * units;
            }
            delta = axisVector * t;
        }
        ApplySceneTransformModalDelta(delta, 0.0f, 1.0f, Dot(delta, delta) < 1.0e-16f);
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        angle = dx * (kPi / 360.0f); // 0.5 degree per horizontal pixel
        ApplySceneTransformModalDelta({}, angle, 1.0f, std::fabs(angle) < 1.0e-9f);
    } else {
        factor = std::max(0.001f, 1.0f + dx * 0.01f);
        ApplySceneTransformModalDelta({}, 0.0f, factor, std::fabs(factor - 1.0f) < 1.0e-9f);
    }
}

void EditorWorkspace::ApplySceneTransformModalNumeric() {
    if (!transformModal_.active) {
        return;
    }
    // Parse the typed increment. Incomplete input such as "-" or "." counts
    // as zero until more characters arrive.
    double parsed = 0.0;
    const std::string& text = transformModal_.numericText;
    if (!text.empty()) {
        char* end = nullptr;
        const double candidate = std::strtod(text.c_str(), &end);
        if (end != text.c_str() && end && *end == '\0' && std::isfinite(candidate)) {
            parsed = candidate;
        }
    }
    float value = static_cast<float>(parsed);
    if (!std::isfinite(value)) {
        value = 0.0f;
    }
    Vec3 delta{};
    float angle = 0.0f;
    float factor = 1.0f;
    bool identityDelta = true;
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        if (transformModal_.mode == SceneTransformMode::Grab) {
            // Typing a number after G uses U unless Y (V) was pressed,
            // mirroring the 3D view's default numeric X increment.
            Vec2 delta{};
            if (transformModal_.axis == SceneTransformAxis::None ||
                transformModal_.axis == SceneTransformAxis::X) {
                delta.x = value;
            } else if (transformModal_.axis == SceneTransformAxis::Y) {
                delta.y = value;
            }
            ApplySceneTransformModalDelta({delta.x, delta.y, 0.0f}, 0.0f, 1.0f,
                                          std::fabs(delta.x) < 1.0e-9f &&
                                              std::fabs(delta.y) < 1.0e-9f);
        } else if (transformModal_.mode == SceneTransformMode::Rotate) {
            const float angle = value * kPi / 180.0f;
            ApplySceneTransformModalDelta({}, angle, 1.0f, std::fabs(angle) < 1.0e-9f);
        } else {
            ApplySceneTransformModalDelta({}, 0.0f, value, std::fabs(value - 1.0f) < 1.0e-9f);
        }
        return;
    }
    if (transformModal_.target == SceneTransformTarget::UiObjects) {
        if (transformModal_.mode == SceneTransformMode::Grab) {
            Vec2 designDelta{};
            if (transformModal_.axis == SceneTransformAxis::None ||
                transformModal_.axis == SceneTransformAxis::X) {
                designDelta.x = value;
            } else if (transformModal_.axis == SceneTransformAxis::Y) {
                designDelta.y = value;
            }
            ApplySceneTransformModalDelta({designDelta.x, designDelta.y, 0.0f}, 0.0f, 1.0f,
                                          std::fabs(designDelta.x) < 1.0e-9f &&
                                              std::fabs(designDelta.y) < 1.0e-9f);
        } else if (transformModal_.mode == SceneTransformMode::Rotate) {
            const float uiAngle = value * kPi / 180.0f;
            ApplySceneTransformModalDelta({}, uiAngle, 1.0f,
                                          std::fabs(uiAngle) < 1.0e-9f);
        } else {
            ApplySceneTransformModalDelta({}, 0.0f, value,
                                          std::fabs(value - 1.0f) < 1.0e-9f);
        }
        return;
    }
    if (transformModal_.mode == SceneTransformMode::Extrude) {
        const Vec3 direction =
            transformModal_.axis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (transformModal_.axis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (transformModal_.axis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        delta = direction * value;
        identityDelta = Dot(delta, delta) < 1.0e-16f;
    } else if (transformModal_.mode == SceneTransformMode::Grab) {
        if (transformModal_.axis == SceneTransformAxis::None) {
            // A bare numeric grab moves along all three world axes. Press X,
            // Y or Z explicitly to constrain the typed increment to one axis.
            delta = {value, value, value};
        } else {
            const Vec3 axisVector = transformModal_.axis == SceneTransformAxis::X
                                        ? Vec3{1.0f, 0.0f, 0.0f}
                                        : (transformModal_.axis == SceneTransformAxis::Y
                                               ? Vec3{0.0f, 1.0f, 0.0f}
                                               : Vec3{0.0f, 0.0f, 1.0f});
            delta = axisVector * value;
        }
        identityDelta = Dot(delta, delta) < 1.0e-16f;
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        // Typed rotation values are degrees around the active axis (view axis
        // when no X / Y / Z constraint is active).
        angle = value * kPi / 180.0f;
        identityDelta = std::fabs(angle) < 1.0e-9f;
    } else {
        factor = value;
        identityDelta = std::fabs(factor - 1.0f) < 1.0e-9f;
    }
    ApplySceneTransformModalDelta(delta, angle, factor, identityDelta);
}

void EditorWorkspace::ConfirmSceneTransformModal() {
    if (!transformModal_.active) {
        return;
    }
    Panel* panel = FindPanel(transformModal_.panelId);
    const bool changed = transformModal_.changed;
    const SceneTransformMode mode = transformModal_.mode;
    const size_t objectCount = transformModal_.objectIds.size();
    const bool meshTarget = transformModal_.target == SceneTransformTarget::MeshVertices;
    const bool uvTarget = transformModal_.target == SceneTransformTarget::UvElements;
    const bool areaLightTarget =
        transformModal_.target == SceneTransformTarget::AreaLightEmitter;
    const bool poseBoneTarget =
        transformModal_.target == SceneTransformTarget::PoseBone;
    const bool boneJointTarget =
        transformModal_.target == SceneTransformTarget::BoneJoint;
    const bool colliderTarget = transformModal_.target == SceneTransformTarget::Collider;
    const size_t vertexCount = transformModal_.meshVertexIndices.size();
    const std::string extrudeLabel = transformModal_.extrudeLabel;
    transformModal_ = SceneTransformModalState{};
    if (panel && changed) {
        MarkSceneDirty(*panel);
        std::string historyLabel;
        if (mode == SceneTransformMode::Extrude && !extrudeLabel.empty()) {
            historyLabel = extrudeLabel;
        } else if (uvTarget) {
            historyLabel = mode == SceneTransformMode::Grab
                               ? Tr("移动 UV")
                               : (mode == SceneTransformMode::Rotate ? Tr("旋转 UV")
                                                                    : Tr("缩放 UV"));
        } else if (poseBoneTarget) {
            historyLabel = Tr("旋转骨骼");
        } else if (boneJointTarget) {
            historyLabel = Tr("移动骨骼端点");
        } else if (areaLightTarget) {
            historyLabel = objectCount > 1
                               ? std::string(Tr("缩放 ")) + std::to_string(objectCount) +
                                     Tr(" 个区域光")
                               : std::string(Tr("缩放发光区域"));
        } else if (colliderTarget) {
            historyLabel = mode == SceneTransformMode::Grab
                               ? Tr("移动碰撞体")
                               : (mode == SceneTransformMode::Rotate ? Tr("旋转碰撞体")
                                                                    : Tr("缩放碰撞体"));
        } else if (meshTarget) {
            historyLabel = mode == SceneTransformMode::Grab
                               ? Tr("移动顶点")
                               : (mode == SceneTransformMode::Rotate ? Tr("旋转顶点")
                                                                    : Tr("缩放顶点"));
            if (vertexCount > 1) {
                historyLabel = std::string(Tr(mode == SceneTransformMode::Grab
                                                  ? "移动 "
                                                  : (mode == SceneTransformMode::Rotate
                                                         ? "旋转 "
                                                         : "缩放 "))) +
                               std::to_string(vertexCount) + Tr(" 个顶点");
            }
        } else {
            historyLabel = mode == SceneTransformMode::Grab
                               ? Tr("移动")
                               : (mode == SceneTransformMode::Rotate ? Tr("旋转") : Tr("缩放"));
            if (objectCount > 1) {
                historyLabel += " " + std::to_string(objectCount) + Tr(" 个物体");
            } else {
                historyLabel +=
                    (CurrentLanguage() == Language::English ? " " : "") + std::string(Tr("物体"));
            }
        }
        CommitSceneHistory(*panel, historyLabel);
    }
}

void EditorWorkspace::CancelSceneTransformModal() {
    if (!transformModal_.active) {
        return;
    }
    if (Panel* panel = FindPanel(transformModal_.panelId)) {
        if (panel->type == PanelType::SceneEditor && panel->scene.loaded) {
            SceneUiState& state = panel->scene;
            for (size_t i = 0; i < transformModal_.objectIds.size(); ++i) {
                if (SceneObject* object = state.doc.FindObject(transformModal_.objectIds[i])) {
                    object->transform = transformModal_.originals[i];
                    if (i < transformModal_.lightOriginals.size()) {
                        // Area-light S leaves the Transform alone and edits
                        // the Light component, so restore its exact emitter
                        // dimensions here.
                        object->light = transformModal_.lightOriginals[i];
                    }
                }
            }
            if (transformModal_.target == SceneTransformTarget::Collider &&
                transformModal_.restoreCollider) {
                if (SceneObject* object =
                        state.doc.FindObject(transformModal_.colliderObjectId)) {
                    if (object->collider.has_value()) {
                        if (SceneCollider* collider =
                                object->ColliderAt(transformModal_.colliderIndex)) {
                            *collider = transformModal_.colliderOriginal;
                        }
                    }
                }
            }
            if (transformModal_.target == SceneTransformTarget::PoseBone) {
                if (SceneObject* object =
                        state.doc.FindObject(transformModal_.poseBoneObjectId)) {
                    const int index = transformModal_.poseBoneIndex;
                    if (index >= 0 && static_cast<size_t>(index) < object->bones.size()) {
                        object->bones[static_cast<size_t>(index)].rotation =
                            transformModal_.poseBoneOriginalRotation;
                    }
                }
            }
            if (transformModal_.target == SceneTransformTarget::BoneJoint) {
                std::vector<SceneBoneJointSnapshot> snapshots = transformModal_.boneJoints;
                if (snapshots.empty()) {
                    SceneBoneJointSnapshot legacy;
                    legacy.objectId = transformModal_.boneJointObjectId;
                    legacy.boneIndex = transformModal_.boneJointIndex;
                    legacy.tail = transformModal_.boneJointTail;
                    legacy.original = transformModal_.boneJointOriginal;
                    snapshots.push_back(legacy);
                }
                for (const SceneBoneJointSnapshot& snapshot : snapshots) {
                    SceneObject* object = state.doc.FindObject(snapshot.objectId);
                    if (object && snapshot.boneIndex >= 0 &&
                        static_cast<size_t>(snapshot.boneIndex) < object->bones.size()) {
                        SceneBone& bone = object->bones[static_cast<size_t>(snapshot.boneIndex)];
                        (snapshot.tail ? bone.tail : bone.head) = snapshot.original;
                    }
                }
            }
            if (transformModal_.target == SceneTransformTarget::UvElements) {
                if (SceneObject* object = state.doc.FindObject(transformModal_.meshObjectId)) {
                    if (object->mesh.has_value()) {
                        SceneMesh& mesh = *object->mesh;
                        for (size_t i = 0; i < transformModal_.uvCorners.size(); ++i) {
                            const int face = transformModal_.uvCorners[i].first;
                            const int corner = transformModal_.uvCorners[i].second;
                            if (face >= 0 && corner >= 0 &&
                                static_cast<size_t>(face) < mesh.polygonUVs.size() &&
                                static_cast<size_t>(corner) <
                                    mesh.polygonUVs[static_cast<size_t>(face)].size() &&
                                i < transformModal_.uvOriginals.size()) {
                                mesh.polygonUVs[static_cast<size_t>(face)]
                                               [static_cast<size_t>(corner)] =
                                    transformModal_.uvOriginals[i];
                            }
                        }
                    }
                }
            }
            if (transformModal_.target == SceneTransformTarget::MeshVertices) {
                if (SceneObject* object = state.doc.FindObject(transformModal_.meshObjectId)) {
                    if (transformModal_.mode == SceneTransformMode::Extrude) {
                        // Undo the topology itself: vertices, faces, wire
                        // edges, renderer ownership and the element selection
                        // all return to their exact pre-extrude state.
                        if (object->mesh.has_value()) {
                            *object->mesh = transformModal_.extrudeOriginalMesh;
                            object->meshRenderers = transformModal_.extrudeOriginalRenderers;
                        }
                        state.editSelected = transformModal_.extrudeOriginalSelection;
                        state.editHover = transformModal_.extrudeOriginalHover;
                    } else if (object->mesh.has_value()) {
                        for (size_t i = 0; i < transformModal_.meshVertexIndices.size(); ++i) {
                            const int index = transformModal_.meshVertexIndices[i];
                            if (index >= 0 &&
                                static_cast<size_t>(index) < object->mesh->vertices.size()) {
                                object->mesh->vertices[static_cast<size_t>(index)] =
                                    transformModal_.meshVerticesOriginal[i];
                            }
                        }
                    }
                }
            }
            if (state.dirty != transformModal_.dirtyBefore) {
                state.dirty = transformModal_.dirtyBefore;
                RefreshSceneTitle(*panel);
            }
        }
    }
    transformModal_ = SceneTransformModalState{};
}

void EditorWorkspace::UpdateSceneTransformModal(const UiInput& input) {
    if (!transformModal_.active) {
        return;
    }
    Panel* panel = FindPanel(transformModal_.panelId);
    if (!panel || panel->type != PanelType::SceneEditor || panel->scenePath.empty() ||
        !panel->scene.loaded) {
        transformModal_ = SceneTransformModalState{};
        return;
    }
    if (input.mousePressedRight || ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelSceneTransformModal();
        return;
    }
    const bool confirm = input.mousePressed || ContainsKey(input, GLFW_KEY_ENTER) ||
                         ContainsKey(input, GLFW_KEY_KP_ENTER);
    if (MatchesShortcut(input, ShortcutAction::SceneAxisX)) {
        transformModal_.axis = SceneTransformAxis::X;
    } else if (MatchesShortcut(input, ShortcutAction::SceneAxisY)) {
        transformModal_.axis = SceneTransformAxis::Y;
    } else if (MatchesShortcut(input, ShortcutAction::SceneAxisZ)) {
        transformModal_.axis = SceneTransformAxis::Z;
    }
    if (!input.ctrl && !input.alt) {
        constexpr size_t kMaxNumericChars = 24;
        std::string& text = transformModal_.numericText;
        size_t& cursor = transformModal_.numericCursor;
        const auto minimumCursor = [&]() {
            return !text.empty() && text.front() == '-' ? size_t{1} : size_t{0};
        };
        const auto clampCursor = [&]() {
            if (text.empty()) {
                cursor = 0;
                return;
            }
            cursor = std::clamp(cursor, minimumCursor(), text.size());
        };
        // Escape already cancelled above; Enter confirms after applying.
        // Arrow keys move the insertion bar, Home / End jump to its ends and
        // Backspace removes the character immediately before the bar.
        for (int key : input.keys) {
            if (key == GLFW_KEY_LEFT) {
                if (cursor > minimumCursor()) {
                    --cursor;
                }
            } else if (key == GLFW_KEY_RIGHT) {
                if (cursor < text.size()) {
                    ++cursor;
                }
            } else if (key == GLFW_KEY_HOME) {
                cursor = minimumCursor();
            } else if (key == GLFW_KEY_END) {
                cursor = text.size();
            } else if (key == GLFW_KEY_BACKSPACE && cursor > 0) {
                text.erase(cursor - 1, 1);
                --cursor;
            }
        }
        clampCursor();
        // Blender-style numeric input: digits and a decimal point are inserted
        // at the bar; '-' toggles the sign of the whole value. The text stays
        // editable until the transform is confirmed or cancelled.
        const auto insertNumericChar = [&](char c) {
            if (c >= '0' && c <= '9') {
                if (text.size() < kMaxNumericChars) {
                    text.insert(text.begin() + static_cast<std::ptrdiff_t>(cursor), c);
                    ++cursor;
                }
            } else if (c == '.' || c == ',') {
                if (text.find('.') != std::string::npos) {
                    return;
                }
                if (text.empty()) {
                    text = "0.";
                    cursor = text.size();
                    return;
                }
                // Keep a leading minus attached to the number when the bar is
                // right after it. A decimal typed at the very start of an
                // unsigned number inserts the conventional "0." prefix.
                const bool afterSign = cursor == minimumCursor() && text.front() == '-';
                const bool atStart = cursor == 0;
                if (afterSign || atStart) {
                    if (text.size() + 2 > kMaxNumericChars) {
                        return;
                    }
                    const size_t insertAt = afterSign ? 1 : 0;
                    text.insert(insertAt, "0.");
                    cursor = insertAt + 2;
                } else if (text.size() < kMaxNumericChars) {
                    text.insert(text.begin() + static_cast<std::ptrdiff_t>(cursor), '.');
                    ++cursor;
                }
            } else if (c == '-') {
                if (!text.empty() && text.front() == '-') {
                    text.erase(text.begin());
                    if (cursor > 0) {
                        --cursor;
                    }
                } else if (text.size() < kMaxNumericChars) {
                    text.insert(text.begin(), '-');
                    ++cursor;
                }
            }
            clampCursor();
        };
        if (!input.chars.empty()) {
            // Real keyboards deliver printable characters through GLFW's
            // character callback and key codes through its key callback in the
            // same frame. Prefer the characters so a key is never added twice.
            for (uint32_t codepoint : input.chars) {
                if (codepoint == '\b') {
                    if (cursor > 0) {
                        text.erase(cursor - 1, 1);
                        --cursor;
                    }
                    continue;
                }
                if (codepoint > 0x7F) {
                    continue;
                }
                const char c = static_cast<char>(codepoint);
                if ((c >= '0' && c <= '9') || c == '.' || c == ',' || c == '-') {
                    insertNumericChar(c);
                }
            }
        } else {
            // Automation and synthetic input sometimes provide key codes only.
            for (int key : input.keys) {
                char c = '\0';
                if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
                    c = static_cast<char>('0' + (key - GLFW_KEY_0));
                } else if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9) {
                    c = static_cast<char>('0' + (key - GLFW_KEY_KP_0));
                } else if (key == GLFW_KEY_PERIOD || key == GLFW_KEY_KP_DECIMAL) {
                    c = '.';
                } else if (key == GLFW_KEY_MINUS || key == GLFW_KEY_KP_SUBTRACT) {
                    c = '-';
                }
                if (c != '\0') {
                    insertNumericChar(c);
                }
            }
        }
        clampCursor();
    }
    if (!transformModal_.numericText.empty()) {
        ApplySceneTransformModalNumeric();
    } else {
        ApplySceneTransformModalAt(input.mouseX, input.mouseY);
    }
    if (confirm) {
        ConfirmSceneTransformModal();
    }
}

void EditorWorkspace::DrawSceneTransformHud(DrawList& drawList, const Panel& panel) {
    if (!transformModal_.active || transformModal_.panelId != panel.id) {
        return;
    }
    if (transformModal_.target == SceneTransformTarget::UvElements) {
        // UV editor modal transform HUD: 2D guides / pivot live inside the UV
        // canvas instead of the 3D viewport.
        const Rect dock = SceneMaterialUvPanelRect(panel);
        const Rect canvas = SceneMaterialUvCanvasRect(panel);
        if (dock.w <= 1.0f || canvas.w <= 1.0f) {
            return;
        }
        drawList.SetScissor(dock);
        const bool numericInput = !transformModal_.numericText.empty();
        const bool grab = transformModal_.mode == SceneTransformMode::Grab;
        const bool rotate = transformModal_.mode == SceneTransformMode::Rotate;
        SceneTransformAxis guideAxis = transformModal_.axis;
        if (numericInput && grab && guideAxis == SceneTransformAxis::None) {
            guideAxis = SceneTransformAxis::X;
        }
        Vec2 pivot = transformModal_.uvPivot;
        if (grab) {
            pivot.x += transformModal_.lastDelta.x;
            pivot.y += transformModal_.lastDelta.y;
        }
        const Vec2 pivotScreen = UvEditorToCanvas(canvas, panel.uvView, pivot);
        if (grab) {
            if (guideAxis == SceneTransformAxis::X) {
                drawList.AddLine({canvas.x, pivotScreen.y}, {canvas.right(), pivotScreen.y},
                                 std::max(1.5f, S(1.8f)), Color{0xF5, 0xC5, 0x5A, 220});
            } else if (guideAxis == SceneTransformAxis::Y) {
                drawList.AddLine({pivotScreen.x, canvas.y}, {pivotScreen.x, canvas.bottom()},
                                 std::max(1.5f, S(1.8f)), Color{0x7A, 0xD7, 0xA6, 220});
            }
        } else if (rotate) {
            drawList.AddRing(pivotScreen, S(30.0f), std::max(1.0f, S(1.3f)),
                             WithAlpha(theme_.accent, 210), 40);
            const float c = std::cos(transformModal_.lastAngle);
            const float s = std::sin(transformModal_.lastAngle);
            const Vec2 start{pivotScreen.x + S(30.0f), pivotScreen.y};
            const Vec2 end{pivotScreen.x + c * S(30.0f),
                           pivotScreen.y - s * S(30.0f)};
            drawList.AddLine(pivotScreen, start, std::max(1.0f, S(1.2f)),
                             WithAlpha(theme_.accent, 140));
            drawList.AddLine(pivotScreen, end, std::max(1.8f, S(2.0f)),
                             Color{0xFF, 0xB2, 0x5C, 250});
        } else {
            const float factor = transformModal_.lastFactor;
            const float sx = (guideAxis == SceneTransformAxis::Y) ? 1.0f : factor;
            const float sy = (guideAxis == SceneTransformAxis::X) ? 1.0f : factor;
            const float rw = S(30.0f) * std::clamp(sx, 0.05f, 8.0f);
            const float rh = S(30.0f) * std::clamp(sy, 0.05f, 8.0f);
            const Rect guide{pivotScreen.x - rw, pivotScreen.y - rh, rw * 2.0f, rh * 2.0f};
            drawList.AddRoundedRectOutline(guide, S(3.0f), std::max(1.2f, S(1.5f)),
                                           Color{0xFF, 0xB2, 0x5C, 235});
        }
        drawList.AddCircle(pivotScreen, S(4.5f), Color{255, 255, 255, 240}, 24);
        drawList.AddRing(pivotScreen, S(7.5f), S(5.5f), WithAlpha(theme_.accent, 240), 24);
        const std::string title =
            std::string(Tr(grab ? "移动 UV" : (rotate ? "旋转 UV" : "缩放 UV"))) + " (" +
            Shortcuts().Display(grab ? ShortcutAction::SceneGrab
                                     : (rotate ? ShortcutAction::SceneRotate
                                               : ShortcutAction::SceneScale)) +
            ")";
        char buffer[256]{};
        const char* axisName = guideAxis == SceneTransformAxis::X
                                   ? "U"
                                   : (guideAxis == SceneTransformAxis::Y ? "V" : "自由");
        if (grab) {
            std::snprintf(buffer, sizeof(buffer),
                          Tr("%s   轴: %s   \xCE\x94U %.3f  \xCE\x94V %.3f"),
                          title.c_str(), axisName, static_cast<double>(transformModal_.lastDelta.x),
                          static_cast<double>(transformModal_.lastDelta.y));
        } else if (rotate) {
            std::snprintf(buffer, sizeof(buffer), "%s   %.1f\xC2\xB0", title.c_str(),
                          static_cast<double>(transformModal_.lastAngle * 180.0f / kPi));
        } else {
            std::snprintf(buffer, sizeof(buffer), Tr("%s   轴: %s   倍率 %.3f"),
                          title.c_str(), axisName,
                          static_cast<double>(transformModal_.lastFactor));
        }
        std::string status = buffer;
        if (numericInput) {
            status += std::string(Tr("   输入: ")) + SceneTransformModalNumericField();
        }
        const std::string hint =
            "Enter/LMB 确认 · Esc/RMB 取消 · X=U / Y=V 约束轴 · 数字键输入增量";
        const int titlePx = Px(11.5f);
        const int hintPx = Px(10.0f);
        const Rect info{dock.x + S(10.0f), canvas.bottom() - S(56.0f), dock.w - S(20.0f),
                        S(48.0f)};
        drawList.AddRoundedRect(info, S(7.0f), Color{0x10, 0x18, 0x26, 238});
        drawList.AddRoundedRectOutline(info, S(7.0f), std::max(1.0f, S(1.0f)),
                                       WithAlpha(theme_.accent, 220));
        const Rect statusRect{info.x + S(10.0f), info.y + S(5.0f), info.w - S(20.0f), S(18.0f)};
        const Rect hintRect{info.x + S(10.0f), info.y + S(25.0f), info.w - S(20.0f), S(16.0f)};
        drawList.AddTextEllipsized(fonts_, statusRect.x, BaselineInRect(statusRect, kFaceBold, titlePx),
                                   status, kFaceBold, titlePx, Color{0xF4, 0xF7, 0xFB, 255},
                                   statusRect.w);
        drawList.AddTextEllipsized(fonts_, hintRect.x, BaselineInRect(hintRect, kFaceRegular, hintPx),
                                   hint, kFaceRegular, hintPx, Color{0xBF, 0xCE, 0xE0, 255},
                                   hintRect.w);
        drawList.SetScissor(SceneMeshViewportBody(panel));
        return;
    }
    const Rect body = SceneBodyRect(panel);
    const ViewportCamera camera = BuildViewportCamera(panel.view, body);
    const bool numericInput = !transformModal_.numericText.empty();
    const bool extrude = transformModal_.mode == SceneTransformMode::Extrude;
    // A typed Grab without an explicit axis moves along X, Y and Z together:
    // keep the guide off and show XYZ instead of pretending the user pressed X.
    const SceneTransformAxis guideAxis = transformModal_.axis;
    const char* axisName =
        guideAxis == SceneTransformAxis::X
            ? "X"
            : (guideAxis == SceneTransformAxis::Y
                   ? "Y"
                   : (guideAxis == SceneTransformAxis::Z
                          ? "Z"
                          : (extrude ? Tr("法线")
                                     : (transformModal_.mode == SceneTransformMode::Scale
                                            ? Tr("均匀")
                                            : (numericInput &&
                                                       transformModal_.mode ==
                                                           SceneTransformMode::Grab
                                                   ? "XYZ"
                                                   : Tr("视图"))))));
    // Constraint guide through the pivot, coloured like the viewport axes.
    if (guideAxis != SceneTransformAxis::None || extrude) {
        const Vec3 axisVector =
            guideAxis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (guideAxis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (guideAxis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        const Color axisColor =
            guideAxis == SceneTransformAxis::X
                ? kSceneAxisXColor
                : (guideAxis == SceneTransformAxis::Y
                       ? kSceneAxisYColor
                       : (guideAxis == SceneTransformAxis::Z
                              ? kSceneAxisZColor
                              : Color{0xE8, 0x82, 0x22, 235}));
        const float extent = std::max(panel.view.distance * 3.0f, 8.0f);
        Vec2 a;
        Vec2 b;
        if (ProjectSceneSegment(camera, transformModal_.pivot - axisVector * extent,
                                transformModal_.pivot + axisVector * extent, a, b)) {
            if (extrude) {
                // The extrusion guide is an editor overlay, not scene geometry:
                // it is emitted after every shaded mesh surface (including the
                // faces it crosses or lies on), with an opaque orange core over
                // a dark casing so a selected face can never hide or wash it out.
                Color core = axisColor;
                core.a = 255;
                if (guideAxis == SceneTransformAxis::None) {
                    core = Color{0xFF, 0x8C, 0x26, 255};
                }
                const float coreThickness = std::max(2.2f, S(2.4f));
                const float casingThickness = coreThickness + std::max(2.0f, S(2.2f));
                drawList.AddLine(a, b, casingThickness, Color{0x16, 0x12, 0x0E, 205});
                drawList.AddLine(a, b, coreThickness, core);
            } else {
                drawList.AddLine(a, b, std::max(1.5f, S(1.8f)), WithAlpha(axisColor, 230));
            }
        }
    }
    // Pivot marker.
    const Vec3 pivotCamera = ToCameraSpace(camera, transformModal_.pivot);
    if (!camera.perspective || pivotCamera.z > 0.05f) {
        const Vec2 pivotScreen = ProjectCameraPoint(camera, pivotCamera);
        drawList.AddCircle(pivotScreen, S(4.5f), Color{255, 255, 255, 240}, 24);
        drawList.AddRing(pivotScreen, S(7.5f), S(5.5f), WithAlpha(theme_.accent, 240), 24);
    }
    char buffer[256]{};
    const bool meshTarget = transformModal_.target == SceneTransformTarget::MeshVertices;
    const bool areaLightTarget =
        transformModal_.target == SceneTransformTarget::AreaLightEmitter;
    const bool boneJointTarget =
        transformModal_.target == SceneTransformTarget::BoneJoint;
    const auto withKey = [this](const std::string& name, ShortcutAction action) {
        return std::string(Tr(name.c_str())) + " (" + Shortcuts().Display(action) + ")";
    };
    std::string title;
    if (areaLightTarget) {
        title = withKey("缩放发光区域", ShortcutAction::SceneScale);
    } else if (extrude) {
        title = withKey(transformModal_.extrudeLabel, ShortcutAction::MeshEditExtrude);
    } else if (boneJointTarget) {
        title = withKey("移动骨骼端点", ShortcutAction::SceneGrab);
    } else if (meshTarget) {
        title = withKey(transformModal_.mode == SceneTransformMode::Grab
                            ? "移动顶点"
                            : (transformModal_.mode == SceneTransformMode::Rotate ? "旋转顶点"
                                                                                 : "缩放顶点"),
                        transformModal_.mode == SceneTransformMode::Grab
                            ? ShortcutAction::SceneGrab
                            : (transformModal_.mode == SceneTransformMode::Rotate
                                   ? ShortcutAction::SceneRotate
                                   : ShortcutAction::SceneScale));
    } else {
        title = withKey(transformModal_.mode == SceneTransformMode::Grab
                            ? "移动"
                            : (transformModal_.mode == SceneTransformMode::Rotate ? "旋转"
                                                                                 : "缩放"),
                        transformModal_.mode == SceneTransformMode::Grab
                            ? ShortcutAction::SceneGrab
                            : (transformModal_.mode == SceneTransformMode::Rotate
                                   ? ShortcutAction::SceneRotate
                                   : ShortcutAction::SceneScale));
    }
    if (extrude) {
        const Vec3 direction =
            transformModal_.axis == SceneTransformAxis::X
                ? Vec3{1.0f, 0.0f, 0.0f}
                : (transformModal_.axis == SceneTransformAxis::Y
                       ? Vec3{0.0f, 1.0f, 0.0f}
                       : (transformModal_.axis == SceneTransformAxis::Z
                              ? Vec3{0.0f, 0.0f, 1.0f}
                              : transformModal_.extrudeNormal));
        const float distance = Dot(transformModal_.lastDelta, direction);
        std::snprintf(buffer, sizeof(buffer), Tr("%s   方向: %s   距离 %.3f"), title.c_str(),
                      axisName, static_cast<double>(distance));
    } else if (transformModal_.mode == SceneTransformMode::Grab) {
        std::snprintf(buffer, sizeof(buffer), Tr("%s   轴: %s   ΔX %.3f  ΔY %.3f  ΔZ %.3f"),
                      title.c_str(), axisName, static_cast<double>(transformModal_.lastDelta.x),
                      static_cast<double>(transformModal_.lastDelta.y),
                      static_cast<double>(transformModal_.lastDelta.z));
    } else if (transformModal_.mode == SceneTransformMode::Rotate) {
        std::snprintf(buffer, sizeof(buffer), Tr("%s   轴: %s   %.1f°"), title.c_str(), axisName,
                      static_cast<double>(transformModal_.lastAngle * 180.0f / kPi));
    } else {
        std::snprintf(buffer, sizeof(buffer), Tr("%s   轴: %s   倍率 %.3f"), title.c_str(),
                      axisName, static_cast<double>(transformModal_.lastFactor));
    }
    std::string status = buffer;
    const std::string axisHint = Shortcuts().Display(ShortcutAction::SceneAxisX) + "/" +
                                 Shortcuts().Display(ShortcutAction::SceneAxisY) + "/" +
                                 Shortcuts().Display(ShortcutAction::SceneAxisZ);
    if (numericInput) {
        status += std::string(Tr("   键盘输入: ")) + SceneTransformModalNumericField();
        status += std::string(Tr("   Enter/LMB 确认 · Esc/RMB 取消 · ←/→ 光标 · Backspace 删除 · ")) +
                  axisHint + Tr(" 轴");
    } else {
        status += std::string(Tr("   Enter/LMB 确认 · Esc/RMB 取消 · ")) + axisHint +
                  Tr(" 约束轴 · 数字键输入增量");
    }
    const int hudPx = Px(13.0f);
    const float textWidth = fonts_.Measure(status, kFaceRegular, hudPx);
    const Rect hud{body.x + S(12.0f), body.bottom() - S(46.0f),
                   std::min(textWidth + S(24.0f), std::max(S(40.0f), body.w - S(24.0f))),
                   S(32.0f)};
    drawList.AddRoundedRect(hud, S(7.0f), Color{0x1C, 0x1C, 0x22, 235});
    drawList.AddRoundedRectOutline(hud, S(7.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 220));
    drawList.AddTextEllipsized(fonts_, hud.x + S(12.0f),
                               BaselineInRect(hud, kFaceRegular, hudPx), status, kFaceRegular,
                               hudPx, Color{0xF4, 0xF5, 0xF8, 255}, hud.w - S(24.0f));
}

void EditorWorkspace::DrawSceneFlyHud(DrawList& drawList, const Panel& panel) {
    if (!sceneFly_.active || sceneFly_.panelId != panel.id) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return;
    }
    char speedText[32]{};
    std::snprintf(speedText, sizeof(speedText), "%.1f",
                  static_cast<double>(sceneFly_.speed));
    const std::string title = std::string(Tr("飞行导航   速度 ")) + speedText +
                              Tr(" 单位/秒 · Shift 加速 · Ctrl 减速");
    const std::string hint =
        "W/A/S/D 移动 · E/Q 升降 · 鼠标 转向 · 滚轮 调速 · 左键/Enter 确认 · "
        "右键/Esc 取消";
    const int titlePx = Px(12.0f);
    const int hintPx = Px(11.0f);
    const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
    const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
    const float hudWidth =
        std::min(std::max(titleWidth, hintWidth) + S(24.0f),
                 std::max(S(40.0f), body.w - S(24.0f)));
    const Rect hud{body.x + S(12.0f), body.bottom() - S(58.0f), hudWidth, S(46.0f)};
    drawList.AddRoundedRect(hud, S(8.0f), Color{0x18, 0x1E, 0x28, 240});
    drawList.AddRoundedRectOutline(hud, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 230));
    const Rect titleRect{hud.x + S(12.0f), hud.y + S(5.0f), hud.w - S(24.0f), S(18.0f)};
    const Rect hintRect{hud.x + S(12.0f), hud.y + S(23.0f), hud.w - S(24.0f), S(17.0f)};
    if (titleRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, titleRect.x,
                                   BaselineInRect(titleRect, kFaceBold, titlePx), title,
                                   kFaceBold, titlePx, Color{0xEA, 0xF3, 0xFF, 255},
                                   titleRect.w);
    }
    if (hintRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, hintPx), hint,
                                   kFaceRegular, hintPx, Color{0xC5, 0xD0, 0xDE, 255},
                                   hintRect.w);
    }
}

void EditorWorkspace::DrawSceneCameraPreviewHud(DrawList& drawList, const Panel& panel) {
    const SceneCameraPreviewState& preview = panel.view.cameraPreview;
    if (!preview.active) {
        return;
    }
    const Rect body = SceneBodyRect(panel);
    if (body.w <= S(40.0f) || body.h <= S(40.0f)) {
        return;
    }
    std::string name;
    if (const SceneObject* object = panel.scene.doc.FindObject(preview.objectId)) {
        name = object->name;
    }
    const std::string title =
        name.empty() ? std::string(Tr("相机预览"))
                     : std::string(Tr("相机预览  ")) + Tr(name.c_str());
    const std::string key = Shortcuts().Display(ShortcutAction::SceneCameraPreview);
    const std::string hint =
        (key.empty() ? std::string(Tr("相机预览快捷键")) : std::string(Tr("按 ")) + key) +
        Tr(" 或 Esc 退出预览");
    const int titlePx = Px(12.0f);
    const int hintPx = Px(11.0f);
    const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
    const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
    const float hudWidth =
        std::min(std::max(titleWidth, hintWidth) + S(24.0f),
                 std::max(S(40.0f), body.w - S(24.0f)));
    const Rect hud{body.x + S(12.0f), body.bottom() - S(58.0f), hudWidth, S(46.0f)};
    drawList.AddRoundedRect(hud, S(8.0f), Color{0x18, 0x1E, 0x28, 235});
    drawList.AddRoundedRectOutline(hud, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 230));
    const Rect titleRect{hud.x + S(12.0f), hud.y + S(5.0f), hud.w - S(24.0f), S(18.0f)};
    const Rect hintRect{hud.x + S(12.0f), hud.y + S(23.0f), hud.w - S(24.0f), S(17.0f)};
    if (titleRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, titleRect.x,
                                   BaselineInRect(titleRect, kFaceBold, titlePx), title,
                                   kFaceBold, titlePx, Color{0xEA, 0xF3, 0xFF, 255},
                                   titleRect.w);
    }
    if (hintRect.w > 1.0f) {
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, hintPx), hint,
                                   kFaceRegular, hintPx, Color{0xC5, 0xD0, 0xDE, 255},
                                   hintRect.w);
    }
}
