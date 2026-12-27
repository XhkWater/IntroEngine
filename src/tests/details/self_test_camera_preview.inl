// Self-test helper: camera preview projection and editor behavior.
template <typename Check>
void RunSceneCameraPreviewSelfTest(FontAtlas& fonts, const std::filesystem::path& workRoot,
                                   Check& check) {
    ShortcutManager cameraPreviewDefaults;
    check(cameraPreviewDefaults.Binding(ShortcutAction::SceneCameraPreview).key ==
                  GLFW_KEY_PERIOD &&
              cameraPreviewDefaults.Display(ShortcutAction::SceneCameraPreview) == "." &&
              ShortcutActionCategory(ShortcutAction::SceneCameraPreview) ==
                  ShortcutCategory::Scene,
          "the camera preview command is a Scene shortcut bound to '.' by default");

    // Vanilla Unity camera moved to (0,-4,0) and pitched +90 degrees about X:
    // its local -Z then looks along world +Y toward the cube at the origin,
    // local +X stays world right and local +Y becomes world up (+Z).
    const Vec3 cameraPosition{0.0f, -4.0f, 0.0f};
    const Vec3 cameraRotation{90.0f, 0.0f, 0.0f};
    SceneDocument perspectiveDoc;
    perspectiveDoc.Reset();
    const int perspectiveCube = perspectiveDoc.AddCubeObject(perspectiveDoc.RootCollection());
    const int perspectiveCamera =
        perspectiveDoc.AddCameraObject(perspectiveDoc.RootCollection());
    SceneObject* cameraObject = perspectiveDoc.FindObject(perspectiveCamera);
    SceneObject* cubeObject = perspectiveDoc.FindObject(perspectiveCube);
    if (!cameraObject || !cameraObject->camera.has_value() || !cubeObject ||
        !cubeObject->mesh.has_value()) {
        check(false, "camera preview fixture creates a cube and a Camera object");
        return;
    }
    cameraObject->transform.position = cameraPosition;
    cameraObject->transform.rotation = cameraRotation;
    SceneCamera& perspectiveCameraData = *cameraObject->camera;
    perspectiveCameraData.fieldOfView = 60.0f;
    perspectiveCameraData.backgroundColor = {0.1f, 0.8f, 0.3f};
    std::vector<Vec3> cubeWorldVertices;
    {
        const Mat4 cubeWorld = perspectiveDoc.WorldMatrix(perspectiveCube);
        for (const Vec3& vertex : cubeObject->mesh->vertices) {
            cubeWorldVertices.push_back(
                {cubeWorld.m[0][0] * vertex.x + cubeWorld.m[0][1] * vertex.y +
                     cubeWorld.m[0][2] * vertex.z + cubeWorld.m[0][3],
                 cubeWorld.m[1][0] * vertex.x + cubeWorld.m[1][1] * vertex.y +
                     cubeWorld.m[1][2] * vertex.z + cubeWorld.m[1][3],
                 cubeWorld.m[2][0] * vertex.x + cubeWorld.m[2][1] * vertex.y +
                     cubeWorld.m[2][2] * vertex.z + cubeWorld.m[2][3]});
        }
    }
    const std::filesystem::path perspectivePath =
        workRoot / L"camera-preview-perspective.iscene";
    const bool perspectiveSaved = perspectiveDoc.SaveToFile(perspectivePath);

    EditorWorkspace ws(fonts, workRoot);
    ws.SetViewport(1280.0f, 800.0f, 1.0f);
    ws.SetTheme(MakeTheme(true));
    const int panel = ws.OpenSceneEditor(perspectivePath);
    auto clickAt = [&](EditorWorkspace& target, float x, float y, double time) {
        UiInput down;
        down.time = time;
        down.mouseX = x;
        down.mouseY = y;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)target.Update(down);
        UiInput up;
        up.time = time + 0.05;
        up.mouseX = x;
        up.mouseY = y;
        up.mouseReleased = true;
        (void)target.Update(up);
    };
    auto tapKey = [&](EditorWorkspace& target, int key, float x, float y, double time) {
        UiInput input;
        input.time = time;
        input.mouseX = x;
        input.mouseY = y;
        input.keys.push_back(key);
        if (key == GLFW_KEY_PERIOD) {
            input.chars.push_back('.');
        }
        (void)target.Update(input);
    };
    auto activateOutlinerObject = [&](EditorWorkspace& target, int panelId, int objectId,
                                      double time) {
        for (int row = 0; row < target.OutlinerRowCount(panelId); ++row) {
            if (!target.OutlinerRowIsCollection(panelId, row) &&
                target.OutlinerRowId(panelId, row) == objectId) {
                const Rect rowRect = target.OutlinerRowRect(panelId, row);
                clickAt(target, rowRect.center().x, rowRect.center().y, time);
                return target.ActiveObjectId(panelId) == objectId;
            }
        }
        return false;
    };
    UiInput idle;
    idle.time = 0.5;
    idle.mouseX = 640.0f;
    idle.mouseY = 400.0f;
    (void)ws.Update(idle);
    Rect viewport = ws.SceneMeshViewportRect(panel);
    const float viewX = viewport.center().x;
    const float viewY = viewport.center().y;

    const bool cubeSelected =
        perspectiveSaved && panel >= 0 &&
        activateOutlinerObject(ws, panel, perspectiveCube, 1.0);
    const float yawBefore = ws.SceneViewYaw(panel);
    const float pitchBefore = ws.SceneViewPitch(panel);
    const float distanceBefore = ws.SceneViewDistance(panel);
    const Vec3 targetBefore = ws.SceneViewTarget(panel);
    const bool perspectiveBefore = ws.SceneViewPerspective(panel);
    tapKey(ws, GLFW_KEY_PERIOD, viewX, viewY, 1.2);
    check(cubeSelected && !ws.SceneCameraPreviewActive(panel) &&
              ws.SceneCameraPreviewObject(panel) == -1 &&
              ws.SceneViewYaw(panel) == yawBefore &&
              ws.SceneViewPitch(panel) == pitchBefore &&
              ws.SceneViewDistance(panel) == distanceBefore &&
              ws.SceneViewPerspective(panel) == perspectiveBefore,
          "pressing '.' with a non-camera active object does not enter preview or alter the orbit view");

    const bool cameraSelected = activateOutlinerObject(ws, panel, perspectiveCamera, 2.0);
    const float yaw0 = ws.SceneViewYaw(panel);
    const float pitch0 = ws.SceneViewPitch(panel);
    const float distance0 = ws.SceneViewDistance(panel);
    const Vec3 target0 = ws.SceneViewTarget(panel);
    const bool perspective0 = ws.SceneViewPerspective(panel);
    tapKey(ws, GLFW_KEY_PERIOD, viewX, viewY, 2.2);
    const bool entered = ws.SceneCameraPreviewActive(panel) &&
                         ws.SceneCameraPreviewObject(panel) == perspectiveCamera;
    check(cameraSelected && entered && ws.SceneViewYaw(panel) == yaw0 &&
              ws.SceneViewPitch(panel) == pitch0 &&
              ws.SceneViewDistance(panel) == distance0 &&
              ws.SceneViewTarget(panel).x == target0.x &&
              ws.SceneViewTarget(panel).y == target0.y &&
              ws.SceneViewTarget(panel).z == target0.z &&
              ws.SceneViewPerspective(panel) == perspective0 && !ws.SceneDirty(panel),
          "pressing '.' with a selected Camera enters a transient preview without changing or dirtying the editor camera");

    // Expected perspective projection from the Camera component's Transform
    // and 60 degree vertical FOV. The orbit camera's 45 degree lens would put
    // every off-axis cube vertex at a clearly different pixel.
    viewport = ws.SceneMeshViewportRect(panel);
    const float focal =
        std::max(1.0f, viewport.h * 0.5f / std::tan(60.0f * 0.5f * kPi / 180.0f));
    float maxPerspectiveError = 0.0f;
    size_t projectedCubeVertices = 0;
    for (size_t i = 0; i < cubeWorldVertices.size(); ++i) {
        const Vec3 rel{cubeWorldVertices[i].x - cameraPosition.x,
                       cubeWorldVertices[i].y - cameraPosition.y,
                       cubeWorldVertices[i].z - cameraPosition.z};
        const float cx = rel.x;
        const float cy = rel.z;
        const float cz = rel.y;
        if (cz <= perspectiveCameraData.nearClipPlane) {
            continue;
        }
        const Vec2 expected{viewport.center().x + cx / cz * focal,
                            viewport.center().y - cy / cz * focal};
        Vec2 actual{};
        if (ws.SceneMeshVertexScreenPosition(panel, perspectiveCube, static_cast<int>(i),
                                             actual)) {
            ++projectedCubeVertices;
            maxPerspectiveError =
                std::max(maxPerspectiveError,
                         std::max(std::fabs(actual.x - expected.x),
                                  std::fabs(actual.y - expected.y)));
        }
    }
    check(projectedCubeVertices == cubeWorldVertices.size() &&
              maxPerspectiveError < 0.05f,
          "camera preview projects the scene through the Camera Transform and its 60 degree perspective FOV (max pixel error " +
              std::to_string(maxPerspectiveError) + ")");

    DrawList previewDraw;
    ws.Draw(previewDraw);
    const uint8_t bgR = static_cast<uint8_t>(std::lround(0.1f * 255.0f));
    const uint8_t bgG = static_cast<uint8_t>(std::lround(0.8f * 255.0f));
    const uint8_t bgB = static_cast<uint8_t>(std::lround(0.3f * 255.0f));
    const uint32_t previewBackground =
        PackColor(Color{bgR, bgG, bgB, 255});
    size_t backgroundVertices = 0;
    size_t editorGridOrGizmoVertices = 0;
    for (const UiVertex& vertex : previewDraw.Vertices()) {
        const uint8_t r = static_cast<uint8_t>(vertex.color & 0xFFu);
        const uint8_t g = static_cast<uint8_t>((vertex.color >> 8) & 0xFFu);
        const uint8_t b = static_cast<uint8_t>((vertex.color >> 16) & 0xFFu);
        const bool inViewport = vertex.x >= viewport.x - 0.5f &&
                                vertex.x <= viewport.right() + 0.5f &&
                                vertex.y >= viewport.y - 0.5f &&
                                vertex.y <= viewport.bottom() + 0.5f;
        if (inViewport && vertex.color == previewBackground) {
            ++backgroundVertices;
        }
        if (inViewport &&
            ((r == 0xE5 && g == 0x48 && b == 0x4D) ||
             (r == 0x5F && g == 0xBF && b == 0x4A))) {
            ++editorGridOrGizmoVertices;
        }
    }
    check(backgroundVertices > 0 && editorGridOrGizmoVertices == 0,
          "camera preview paints the Camera background colour and hides the editor grid and orientation gizmo");

    // View navigation gestures are ignored while looking through the camera.
    UiInput viewportGesture;
    viewportGesture.time = 3.0;
    viewportGesture.mouseX = viewX;
    viewportGesture.mouseY = viewY;
    viewportGesture.scrollY = 1.0f;
    viewportGesture.keys.push_back(GLFW_KEY_G);
    viewportGesture.keys.push_back(GLFW_KEY_KP_4);
    (void)ws.Update(viewportGesture);
    check(ws.SceneCameraPreviewActive(panel) &&
              ws.SceneCameraPreviewObject(panel) == perspectiveCamera &&
              !ws.SceneTransformModalActive() && ws.SceneViewYaw(panel) == yaw0 &&
              ws.SceneViewPitch(panel) == pitch0 &&
              ws.SceneViewDistance(panel) == distance0 && !ws.SceneDirty(panel),
          "while previewing, orbit/zoom keys, wheel zoom and G do not move the hidden editor camera or start a transform");

    tapKey(ws, GLFW_KEY_PERIOD, viewX, viewY, 3.2);
    check(!ws.SceneCameraPreviewActive(panel) && ws.SceneCameraPreviewObject(panel) == -1 &&
              ws.ActiveObjectId(panel) == perspectiveCamera &&
              ws.SceneViewYaw(panel) == yaw0 && ws.SceneViewPitch(panel) == pitch0 &&
              ws.SceneViewDistance(panel) == distance0 &&
              ws.SceneViewTarget(panel).x == target0.x &&
              ws.SceneViewTarget(panel).y == target0.y &&
              ws.SceneViewTarget(panel).z == target0.z &&
              ws.SceneViewPerspective(panel) == perspective0,
          "pressing '.' again exits the preview and restores the unchanged orbit view");

    tapKey(ws, GLFW_KEY_PERIOD, viewX, viewY, 3.4);
    const bool reentered = ws.SceneCameraPreviewActive(panel);
    tapKey(ws, GLFW_KEY_ESCAPE, viewX, viewY, 3.6);
    check(reentered && !ws.SceneCameraPreviewActive(panel) &&
              ws.ActiveObjectId(panel) == perspectiveCamera &&
              ws.SceneViewYaw(panel) == yaw0 && ws.SceneViewPitch(panel) == pitch0 &&
              ws.SceneViewDistance(panel) == distance0,
          "Esc leaves camera preview without clearing the selected camera or moving the orbit view");

    // Orthographic Camera with a non-default orthographicSize and a normalized
    // sub-viewport rect: the ortho scale comes from half the rect height and
    // the image centres inside the letterboxed Camera frame.
    SceneDocument orthoDoc;
    orthoDoc.Reset();
    const int orthoCube = orthoDoc.AddCubeObject(orthoDoc.RootCollection());
    const int orthoCamera = orthoDoc.AddCameraObject(orthoDoc.RootCollection());
    SceneObject* orthoObject = orthoDoc.FindObject(orthoCamera);
    if (!orthoObject || !orthoObject->camera.has_value()) {
        check(false, "camera preview orthographic fixture creates a Camera object");
        return;
    }
    orthoObject->transform.position = cameraPosition;
    orthoObject->transform.rotation = cameraRotation;
    SceneCamera& orthoData = *orthoObject->camera;
    orthoData.projection = SceneCameraProjection::Orthographic;
    orthoData.orthographicSize = 2.0f;
    orthoData.rect = {0.25f, 0.25f, 0.5f, 0.5f};
    const std::filesystem::path orthoPath = workRoot / L"camera-preview-ortho.iscene";
    const bool orthoSaved = orthoDoc.SaveToFile(orthoPath);
    EditorWorkspace orthoWs(fonts, workRoot);
    orthoWs.SetViewport(1280.0f, 800.0f, 1.0f);
    orthoWs.SetTheme(MakeTheme(true));
    const int orthoPanel = orthoWs.OpenSceneEditor(orthoPath);
    UiInput orthoIdle;
    orthoIdle.time = 0.5;
    orthoIdle.mouseX = 640.0f;
    orthoIdle.mouseY = 400.0f;
    (void)orthoWs.Update(orthoIdle);
    const Rect orthoViewport = orthoWs.SceneMeshViewportRect(orthoPanel);
    const float orthoYaw0 = orthoWs.SceneViewYaw(orthoPanel);
    const bool orthoCameraSelected =
        orthoSaved && orthoPanel >= 0 &&
        activateOutlinerObject(orthoWs, orthoPanel, orthoCamera, 1.0);
    tapKey(orthoWs, GLFW_KEY_PERIOD, orthoViewport.center().x, orthoViewport.center().y, 1.2);
    const bool orthoEntered = orthoWs.SceneCameraPreviewActive(orthoPanel) &&
                              orthoWs.SceneCameraPreviewObject(orthoPanel) == orthoCamera;
    const Rect orthoFrame{orthoViewport.x + 0.25f * orthoViewport.w,
                          orthoViewport.y + 0.25f * orthoViewport.h,
                          0.5f * orthoViewport.w, 0.5f * orthoViewport.h};
    const float orthoScale = orthoFrame.h * 0.5f / 2.0f;
    float maxOrthoError = 0.0f;
    size_t projectedOrthoVertices = 0;
    const SceneObject* orthoCubeObject = orthoDoc.FindObject(orthoCube);
    if (orthoCameraSelected && orthoEntered && orthoCubeObject &&
        orthoCubeObject->mesh.has_value()) {
        const Mat4 cubeWorld = orthoDoc.WorldMatrix(orthoCube);
        for (size_t i = 0; i < orthoCubeObject->mesh->vertices.size(); ++i) {
            const Vec3& vertex = orthoCubeObject->mesh->vertices[i];
            const Vec3 world{cubeWorld.m[0][0] * vertex.x + cubeWorld.m[0][1] * vertex.y +
                                 cubeWorld.m[0][2] * vertex.z + cubeWorld.m[0][3],
                             cubeWorld.m[1][0] * vertex.x + cubeWorld.m[1][1] * vertex.y +
                                 cubeWorld.m[1][2] * vertex.z + cubeWorld.m[1][3],
                             cubeWorld.m[2][0] * vertex.x + cubeWorld.m[2][1] * vertex.y +
                                 cubeWorld.m[2][2] * vertex.z + cubeWorld.m[2][3]};
            const Vec2 expected{orthoFrame.center().x + world.x * orthoScale,
                                orthoFrame.center().y - world.z * orthoScale};
            Vec2 actual{};
            if (orthoWs.SceneMeshVertexScreenPosition(
                    orthoPanel, orthoCube, static_cast<int>(i), actual)) {
                ++projectedOrthoVertices;
                maxOrthoError =
                    std::max(maxOrthoError,
                             std::max(std::fabs(actual.x - expected.x),
                                      std::fabs(actual.y - expected.y)));
            }
        }
    }
    check(orthoCameraSelected && orthoEntered &&
              projectedOrthoVertices == cubeWorldVertices.size() && maxOrthoError < 0.05f,
          "camera preview honours Orthographic projection, orthographicSize and the normalized viewport rect (max pixel error " +
              std::to_string(maxOrthoError) + ")");

    const bool switchedAway =
        activateOutlinerObject(orthoWs, orthoPanel, orthoCube, 2.0);
    check(switchedAway && !orthoWs.SceneCameraPreviewActive(orthoPanel) &&
              orthoWs.SceneCameraPreviewObject(orthoPanel) == -1 &&
              orthoWs.ActiveObjectId(orthoPanel) == orthoCube &&
              orthoWs.SceneViewYaw(orthoPanel) == orthoYaw0,
          "selecting a different object ends camera preview and returns to the unchanged orbit view");
}

} // namespace
