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

int RunSelfTest(const std::filesystem::path& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    if (ec) {
        return 1;
    }
    std::ofstream report(outputDir / L"self-test.txt", std::ios::binary | std::ios::trunc);
    int failures = 0;
    auto check = [&](bool condition, const std::string& label) {
        report << (condition ? "PASS " : "FAIL ") << label << "\n";
        // Flush every result so a crash still leaves the last completed check
        // in the report instead of losing the buffered tail.
        report.flush();
        if (!condition) {
            ++failures;
        }
    };

    const std::string encoded = Utf8Encode(0x4E2D) + Utf8Encode(0x6587) + "ABC";
    size_t decodeIndex = 0;
    const uint32_t first = Utf8Decode(encoded, decodeIndex);
    const uint32_t second = Utf8Decode(encoded, decodeIndex);
    check(first == 0x4E2D && second == 0x6587, "UTF-8 encode/decode round trip");
    check(ContainsCaseInsensitive("Neon Runner", "neon"), "case-insensitive search");
    check(Utf8PrevIndex(encoded, encoded.size()) < encoded.size(), "UTF-8 caret movement");

    // C++ component parameter discovery: only public data members become
    // inspector parameters, and common declaration spellings are accepted.
    {
        const ScriptParseResult parsed = ParseScriptSource(
            "class MyComponent : public IE::Component {\n"
            "    float hiddenDefault = 1.0f;\n"
            "public:\n"
            "    float speed = 5.0f, test{5.1f};\n"
            "    IE::Vector3 offset = {1.0f, 2.0f, 3.0f};\n"
            "    float* alias = nullptr;\n"
            "private:\n"
            "    int secret = 7;\n"
            "public:\n"
            "    bool flag(true);\n"
            "    float GetSpeed() { return speed; }\n"
            "};\n",
            "Assets/Scripts/test.cpp");
        bool fieldsOk = parsed.classes.size() == 1 &&
                        parsed.classes[0].fields.size() == 4;
        if (fieldsOk) {
            const std::vector<ScriptFieldInfo>& fields = parsed.classes[0].fields;
            const auto has = [&](const char* name) {
                return std::find_if(fields.begin(), fields.end(),
                                    [&](const ScriptFieldInfo& field) {
                                        return field.name == name;
                                    }) != fields.end();
            };
            fieldsOk = has("speed") && has("test") && has("offset") && has("flag") &&
                       !has("hiddenDefault") && !has("alias") && !has("secret") &&
                       !has("GetSpeed");
            if (fieldsOk) {
                const auto testField =
                    std::find_if(fields.begin(), fields.end(), [](const ScriptFieldInfo& field) {
                        return field.name == "test";
                    });
                fieldsOk = std::fabs(testField->defaultValues[0] - 5.1f) < 1e-4f;
            }
        }
        check(fieldsOk,
              "script parser exposes only public fields with multi-declarator and brace/paren initializers");
        const ScriptParseResult structParsed = ParseScriptSource(
            "struct PlainComponent : public IE::Component {\n"
            "    int count = 3;\n"
            "private:\n"
            "    float hidden = 1.0f;\n"
            "};\n",
            "Assets/Scripts/plain.cpp");
        check(structParsed.classes.size() == 1 &&
                  structParsed.classes[0].fields.size() == 1 &&
                  structParsed.classes[0].fields[0].name == "count" &&
                  structParsed.classes[0].fields[0].type == ScriptFieldType::Int,
              "script parser treats struct members as public by default");

        const ScriptParseResult marked = ParseScriptSource(
            "class MarkedComponent : public IE::Component {\n"
            "public:\n"
            "    float plain = 1.0f;\n"
            "    IE_FIELD float speed = 5.0f;\n"
            "    IE_FIELD int count = 3;\n"
            "    IE_FIELD IE::Vector3 offset{1.0f, 2.0f, 3.0f};\n"
            "    IE_FIELD float a = 1.0f, b{2.0f};\n"
            "    float GetSpeed() { return speed; }\n"
            "};\n",
            "Assets/Scripts/marked.cpp");
        bool markedOk = marked.errors.empty() && marked.classes.size() == 1 &&
                        marked.classes[0].fields.size() == 5;
        if (markedOk) {
            const std::vector<ScriptFieldInfo>& fields = marked.classes[0].fields;
            const auto has = [&](const char* name) {
                return std::find_if(fields.begin(), fields.end(),
                                    [&](const ScriptFieldInfo& field) {
                                        return field.name == name;
                                    }) != fields.end();
            };
            markedOk = has("speed") && has("count") && has("offset") && has("a") &&
                       has("b") && !has("plain") && !has("GetSpeed");
        }
        check(markedOk,
              "IE_FIELD selects only marked public fields and accepts vector/multi-declarator forms");

        const ScriptParseResult markedPrivate = ParseScriptSource(
            "class BadMarked : public IE::Component {\n"
            "private:\n"
            "    IE_FIELD float hidden = 1.0f;\n"
            "public:\n"
            "    IE_FIELD float shown = 2.0f;\n"
            "};\n",
            "Assets/Scripts/bad-marked.cpp");
        check(!markedPrivate.errors.empty(),
              "IE_FIELD on a non-public member is reported as a parse error");

        const ScriptParseResult typed = ParseScriptSource(
            "class TypedComponent : public IE::Component {\n"
            "public:\n"
            "    IE_FIELD ::IE::Vector3 offset{1.0f, 2.0f, 3.0f};\n"
            "    IE_FIELD unsigned int count = 3;\n"
            "    IE_FIELD unsigned long long big = 4;\n"
            "    IE_FIELD short small = -2;\n"
            "    IE_FIELD long int wide = 5;\n"
            "    IE_FIELD std::int32_t i32 = 6;\n"
            "    IE_FIELD ::std::uint32_t u32 = 7;\n"
            "    IE_FIELD size_t length = 8;\n"
            "    IE_FIELD std::size_t length2 = 9;\n"
            "    IE_FIELD std::uint64_t big2 = 10;\n"
            "    IE_FIELD signed short int small2 = 11;\n"
            "};\n",
            "Assets/Scripts/typed.cpp");
        check(typed.errors.empty() && typed.classes.size() == 1 &&
                  typed.classes[0].fields.size() == 11 &&
                  typed.classes[0].fields[0].name == "offset" &&
                  typed.classes[0].fields[0].type == ScriptFieldType::Vector3 &&
                  typed.classes[0].fields[1].name == "count" &&
                  typed.classes[0].fields[1].type == ScriptFieldType::Int &&
                  typed.classes[0].fields[10].name == "small2",
              "script parser accepts ::IE::Vector3 and common integer type spellings");

        const ScriptParseResult unicodeField = ParseScriptSource(
            "class UnicodeComponent : public IE::Component {\n"
            "public:\n"
            "    IE_FIELD float 速度 = 3.0f;\n"
            "};\n",
            "Assets/Scripts/unicode.cpp");
        check(unicodeField.errors.empty() && unicodeField.classes.size() == 1 &&
                  unicodeField.classes[0].fields.size() == 1 &&
                  unicodeField.classes[0].fields[0].name == "速度",
              "script parser accepts UTF-8 identifiers as field names");

        const ScriptParseResult rawStrings = ParseScriptSource(
            "static const char* kFake = R\"(\n"
            "class Fake : public IE::Component {\n"
            "public:\n"
            "    IE_FIELD float ghost = 1.0f;\n"
            "    const char* quote = \"hello\";\n"
            "};\n"
            ")\";\n"
            "class RealComponent : public IE::Component {\n"
            "public:\n"
            "    IE_FIELD float real = 2.0f;\n"
            "};\n",
            "Assets/Scripts/raw.cpp");
        check(rawStrings.errors.empty() && rawStrings.classes.size() == 1 &&
                  rawStrings.classes[0].name == "RealComponent" &&
                  rawStrings.classes[0].fields.size() == 1 &&
                  rawStrings.classes[0].fields[0].name == "real",
              "raw string literals do not leak fake classes or fields into the parser");

        const ScriptParseResult expandedTypes = ParseScriptSource(
            "class ExpandedTypes : public IE::Component {\n"
            "public:\n"
            "    IE_FIELD IE::Vector2 uv{1.5f, -2.0f};\n"
            "    IE_FIELD IE::Vector4 tint = {-0.5f, 0.25f, 0.75f, 1.0f};\n"
            "    IE_FIELD std::string label = \"hello\\nworld\";\n"
            "    IE_FIELD ::std::string raw = R\"tag(raw \"quoted\" text)tag\";\n"
            "    IE_FIELD IE::Vector3 origin{0.0f, 0.0f, 0.0f};\n"
            "    IE_FIELD std::string empty;\n"
            "};\n",
            "Assets/Scripts/expanded.cpp");
        bool expandedOk = expandedTypes.errors.empty() &&
                          expandedTypes.classes.size() == 1 &&
                          expandedTypes.classes[0].fields.size() == 6;
        if (expandedOk) {
            const std::vector<ScriptFieldInfo>& ef = expandedTypes.classes[0].fields;
            expandedOk = ef[0].type == ScriptFieldType::Vector2 &&
                         std::fabs(ef[0].defaultValues[0] - 1.5f) < 0.0001f &&
                         std::fabs(ef[0].defaultValues[1] + 2.0f) < 0.0001f &&
                         ef[1].type == ScriptFieldType::Vector4 &&
                         std::fabs(ef[1].defaultValues[0] + 0.5f) < 0.0001f &&
                         std::fabs(ef[1].defaultValues[1] - 0.25f) < 0.0001f &&
                         std::fabs(ef[1].defaultValues[2] - 0.75f) < 0.0001f &&
                         std::fabs(ef[1].defaultValues[3] - 1.0f) < 0.0001f &&
                         ef[2].type == ScriptFieldType::String &&
                         ef[2].defaultString == "hello\nworld" &&
                         ef[3].type == ScriptFieldType::String &&
                         ef[3].defaultString == "raw \"quoted\" text" &&
                         ef[4].type == ScriptFieldType::Vector3 &&
                         ef[5].type == ScriptFieldType::String && ef[5].defaultString.empty();
        }
        check(expandedOk,
              "script parser accepts IE::Vector2 / Vector4 and std::string defaults (escapes, raw strings)");
    }

    const std::filesystem::path tempRoot =
        std::filesystem::temp_directory_path() / L"IntroEngineSelfTest";
    // Keep generated projects and settings in a subfolder: the report file
    // itself lives in tempRoot and would block removing its own directory.
    const std::filesystem::path workRoot = tempRoot / L"work";
    std::filesystem::remove_all(workRoot, ec);
    std::filesystem::create_directories(workRoot, ec);

    ProjectStore store;
    store.CreatePreviewSamples();
    Project created;
    std::string createError;
    const bool createOk =
        store.CreateProject("测试项目", workRoot, created, createError);
    check(createOk, "create project");
    if (createOk) {
        check(std::filesystem::exists(created.path / L"project.intro"),
              "project.intro written");
        check(created.name == "测试项目", "project name preserved");
        check(store.SetFavorite(created.id, true), "favorite toggle");
        const Project* found = store.FindById(created.id);
        check(found && found->favorite, "favorite persisted in memory");
    }

    Project duplicate;
    std::string duplicateError;
    check(!store.CreateProject("测试项目", workRoot, duplicate, duplicateError),
          "duplicate project rejected");
    Project invalid;
    std::string invalidError;
    check(!store.CreateProject("bad/name", workRoot, invalid, invalidError),
          "invalid project name rejected");

    FontAtlas fonts;
    const bool fontOk = fonts.Load();
    check(fontOk, "font load");
    const std::string originalClipboard = platform::GetClipboardUtf8();
    if (fontOk) {
        const GlyphInfo* glyph = fonts.GetGlyph(0, 20, 'A');
        check(glyph != nullptr && glyph->valid && glyph->advance > 0.0f,
              "ASCII glyph available");
        const GlyphInfo* chinese = fonts.GetGlyph(0, 20, 0x9879);
        check(chinese != nullptr && chinese->valid, "CJK glyph available");
        check(fonts.Measure("Intro", 1, 27) > 0.0f, "bold text measurement");
    }

    if (fontOk) {
        ProjectStore uiStore;
        uiStore.CreatePreviewSamples();
        StartPage page(uiStore, fonts);
        page.SetViewport(1200.0f, 800.0f, 1.0f);
        page.SetTheme(MakeTheme(true));
        UiInput input;
        input.time = 1.0;
        input.mouseX = 600.0f;
        input.mouseY = 240.0f;
        (void)page.Update(input);
        DrawList draw;
        page.Draw(draw);
        check(draw.Vertices().size() > 500, "start page draws custom geometry");

        page.OpenNewProjectDialog();
        (void)page.Update(input);
        draw.Clear();
        page.Draw(draw);
        check(draw.Vertices().size() > 500, "new project dialog draws");

        {
            // Self-drawn folder picker: tree rows expand/collapse, no Up button,
            // path text starts with the root folder name.
            const std::filesystem::path pickerRoot = workRoot / L"picker-tree";
            std::filesystem::create_directories(pickerRoot / L"child", ec);
            FilePicker folderPicker(fonts);
            folderPicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            folderPicker.SetTheme(MakeTheme(true));
            folderPicker.Open(FilePicker::Mode::Folder, pickerRoot, pickerRoot);
            const std::string rootName = intro::platform::PathToUtf8(pickerRoot.filename());
            check(folderPicker.IsOpen() && folderPicker.Root() == pickerRoot &&
                      folderPicker.PathText() == rootName &&
                      folderPicker.RowCount() == 2 &&
                      folderPicker.RowExpanded(0) && folderPicker.RowDepth(1) == 1,
                  "the self-drawn folder picker shows the root tree with relative path");
            auto clickPicker = [&](FilePicker& picker, float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)picker.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                return picker.Update(up);
            };
            const Rect rootChevron = folderPicker.RowChevronRect(0);
            (void)clickPicker(folderPicker, rootChevron.center().x, rootChevron.center().y, 1.5);
            check(!folderPicker.RowExpanded(0) && folderPicker.RowCount() == 1,
                  "clicking the folder chevron collapses the tree");
            const Rect rootChevronAgain = folderPicker.RowChevronRect(0);
            (void)clickPicker(folderPicker, rootChevronAgain.center().x,
                              rootChevronAgain.center().y, 1.6);
            check(folderPicker.RowExpanded(0) && folderPicker.RowCount() == 2,
                  "clicking the folder chevron again expands the tree");
            const Rect confirm = folderPicker.ConfirmRect();
            const FilePicker::Result result =
                clickPicker(folderPicker, confirm.center().x, confirm.center().y, 1.7);
            page.SetProjectPath(folderPicker.ResultPath());
            check(result == FilePicker::Result::Accepted && !folderPicker.IsOpen() &&
                      folderPicker.ResultPath() == pickerRoot &&
                      page.PathTextForPreview() == intro::platform::PathToUtf8(pickerRoot),
                  "confirming the self-drawn folder picker fills the project path");
        }

        page.CloseNewProjectDialog();
        page.SetSection(Section::Account);
        (void)page.Update(input);
        draw.Clear();
        page.Draw(draw);
        check(!draw.Vertices().empty(), "placeholder page draws");

        page.SetSection(Section::Projects);
        page.SetSearch("Neon");
        (void)page.Update(input);
        draw.Clear();
        page.Draw(draw);
        check(!draw.Commands().empty(), "search result page draws");

        auto performClick = [](StartPage& target, float x, float y, double time) {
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
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };

        ProjectStore clickStore;
        clickStore.CreatePreviewSamples();
        StartPage clickPage(clickStore, fonts);
        clickPage.SetViewport(1200.0f, 800.0f, 1.0f);
        clickPage.SetTheme(MakeTheme(true));
        std::string openedProject;
        clickPage.onOpenProject = [&](const Project& project) {
            openedProject = project.name;
        };
        UiInput rowDown;
        rowDown.time = 2.0;
        rowDown.mouseX = 400.0f;
        rowDown.mouseY = 177.0f;
        rowDown.mouseDown = true;
        rowDown.mousePressed = true;
        (void)clickPage.Update(rowDown);
        check(openedProject.empty(), "project opens only after mouse release");
        UiInput rowUp;
        rowUp.time = 2.05;
        rowUp.mouseX = 400.0f;
        rowUp.mouseY = 177.0f;
        rowUp.mouseReleased = true;
        (void)clickPage.Update(rowUp);
        check(openedProject == "星海远征", "project name click opens project callback");

        openedProject.clear();
        performClick(clickPage, 1000.0f, 177.0f, 2.1);
        check(openedProject.empty(), "clicking the modified-time column does not open");

        const bool favoriteBefore = clickStore.Projects().front().favorite;
        performClick(clickPage, 304.0f, 177.0f, 2.15);
        check(clickStore.Projects().front().favorite != favoriteBefore,
              "favorite toggles after mouse release");

        ProjectStore createStore;
        createStore.CreatePreviewSamples();
        createStore.SetDefaultParent(workRoot);
        StartPage createPage(createStore, fonts);
        createPage.SetViewport(1200.0f, 800.0f, 1.0f);
        createPage.SetTheme(MakeTheme(true));
        bool projectCreated = false;
        std::string createdName;
        createPage.onCreateProject =
            [&](const std::string& name, const std::filesystem::path& parent,
                std::string& error) {
                Project createdProject;
                if (!createStore.CreateProject(name, parent, createdProject, error)) {
                    return false;
                }
                projectCreated = true;
                createdName = createdProject.name;
                return true;
            };
        UiInput newDown;
        newDown.time = 2.2;
        newDown.mouseX = 1080.0f;
        newDown.mouseY = 50.0f;
        newDown.mouseDown = true;
        newDown.mousePressed = true;
        (void)createPage.Update(newDown);
        check(!createPage.DialogOpen(),
              "new project button waits for mouse release");
        UiInput newUp = newDown;
        newUp.time = 2.25;
        newUp.mouseDown = false;
        newUp.mousePressed = false;
        newUp.mouseReleased = true;
        (void)createPage.Update(newUp);
        check(createPage.DialogOpen(), "new project button opens the dialog on release");

        UiInput typeName;
        typeName.time = 2.3;
        typeName.chars = {0x5408, 0x6210, 0x6D4B, 0x8BD5}; // 合成测试
        (void)createPage.Update(typeName);

        UiInput createDown;
        const Rect createButton = createPage.DialogCreateButtonForPreview();
        createDown.time = 2.4;
        createDown.mouseX = createButton.center().x;
        createDown.mouseY = createButton.center().y;
        createDown.mouseDown = true;
        createDown.mousePressed = true;
        (void)createPage.Update(createDown);
        check(createPage.DialogOpen(), "create button waits for mouse release");
        UiInput createUp = createDown;
        createUp.time = 2.45;
        createUp.mouseDown = false;
        createUp.mousePressed = false;
        createUp.mouseReleased = true;
        (void)createPage.Update(createUp);
        check(projectCreated && createdName == "合成测试", "dialog creates a project");
        check(!createPage.DialogOpen(), "dialog closes after creation");
        if (projectCreated && !createStore.Projects().empty()) {
            check(std::filesystem::exists(createStore.Projects().back().path),
                  "created project folder exists");
        }

        {
            ProjectStore textStore;
            textStore.CreatePreviewSamples();
            textStore.SetDefaultParent(workRoot);
            StartPage textPage(textStore, fonts);
            textPage.SetViewport(1200.0f, 800.0f, 1.0f);
            textPage.SetTheme(MakeTheme(true));
            UiInput textIdle;
            textIdle.time = 4.0;
            textIdle.mouseX = 600.0f;
            textIdle.mouseY = 400.0f;
            (void)textPage.Update(textIdle);
            textPage.OpenNewProjectDialog();

            auto typePageText = [&](StartPage& target, const std::string& text, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 600.0f;
                input.mouseY = 400.0f;
                size_t index = 0;
                while (index < text.size()) {
                    input.chars.push_back(Utf8Decode(text, index));
                }
                (void)target.Update(input);
            };
            auto pressPageKey = [&](StartPage& target, int key, bool ctrlMod, bool shiftMod,
                                    double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 600.0f;
                input.mouseY = 400.0f;
                input.keys = {key};
                input.ctrl = ctrlMod;
                input.shift = shiftMod;
                (void)target.Update(input);
            };

            typePageText(textPage, "abc", 4.1);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 4.2);
            typePageText(textPage, "X", 4.3);
            check(textPage.NameTextForPreview() == "abXc",
                  "text field inserts at the moved caret");
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 4.4);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 4.5);
            check(textPage.NameHasSelectionForPreview() &&
                      textPage.NameSelectionStartForPreview() == 1 &&
                      textPage.NameSelectionEndForPreview() == 3,
                  "Shift+Left extends a text selection");
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 4.6);
            check(!textPage.NameHasSelectionForPreview(),
                  "plain Left collapses the selection");
            typePageText(textPage, "Z", 4.7);
            check(textPage.NameTextForPreview() == "aZbXc",
                  "Left with a selection jumps to its left edge");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 4.8);
            check(textPage.NameHasSelectionForPreview() &&
                      textPage.NameSelectionStartForPreview() == 0 &&
                      textPage.NameSelectionEndForPreview() == 5,
                  "Ctrl+A selects all field text");
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, false, 4.9);
            check(!textPage.NameHasSelectionForPreview(),
                  "plain Right collapses the selection");
            typePageText(textPage, "!", 5.0);
            check(textPage.NameTextForPreview() == "aZbXc!",
                  "Right with a selection jumps to its right edge");

            pressPageKey(textPage, GLFW_KEY_A, true, false, 5.1);
            pressPageKey(textPage, GLFW_KEY_C, true, false, 5.2);
            typePageText(textPage, "new", 5.3);
            check(textPage.NameTextForPreview() == "new",
                  "typing replaces a selected field value");
            pressPageKey(textPage, GLFW_KEY_V, true, false, 5.4);
            check(textPage.NameTextForPreview() == "newaZbXc!",
                  "Ctrl+C and Ctrl+V copy and paste field text");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 5.5);
            pressPageKey(textPage, GLFW_KEY_X, true, false, 5.6);
            check(textPage.NameTextForPreview().empty(),
                  "Ctrl+X cuts selected field text");
            pressPageKey(textPage, GLFW_KEY_V, true, false, 5.7);
            check(textPage.NameTextForPreview() == "newaZbXc!",
                  "Ctrl+V pastes the cut field text");
            pressPageKey(textPage, GLFW_KEY_HOME, false, false, 5.8);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, true, 5.9);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, true, 6.0);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, false, 6.1);
            typePageText(textPage, "Q", 6.2);
            check(textPage.NameTextForPreview() == "neQwaZbXc!",
                  "Shift+Right selection collapses to the right edge");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 6.3);
            pressPageKey(textPage, GLFW_KEY_BACKSPACE, false, false, 6.4);
            check(textPage.NameTextForPreview().empty(),
                  "Backspace removes a selected field value");

            typePageText(textPage, "abcdef", 6.5);
            const Rect nameField = textPage.NameFieldForPreview();
            UiInput dragDown;
            dragDown.time = 6.6;
            dragDown.mouseX = nameField.x + 13.0f;
            dragDown.mouseY = nameField.center().y;
            dragDown.mouseDown = true;
            dragDown.mousePressed = true;
            (void)textPage.Update(dragDown);
            UiInput dragMove = dragDown;
            dragMove.time = 6.7;
            dragMove.mousePressed = false;
            dragMove.mouseX = nameField.right() - 3.0f;
            (void)textPage.Update(dragMove);
            UiInput dragUp = dragMove;
            dragUp.time = 6.8;
            dragUp.mouseDown = false;
            dragUp.mouseReleased = true;
            (void)textPage.Update(dragUp);
            check(textPage.NameHasSelectionForPreview() &&
                      textPage.NameSelectionStartForPreview() == 0 &&
                      textPage.NameSelectionEndForPreview() == 6,
                  "dragging in a text field selects a range");
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 6.9);
            typePageText(textPage, "Q", 7.0);
            check(textPage.NameTextForPreview() == "Qabcdef",
                  "a drag selection collapses with Left");

            pressPageKey(textPage, GLFW_KEY_TAB, false, false, 7.1);
            pressPageKey(textPage, GLFW_KEY_A, true, false, 7.2);
            typePageText(textPage, "abc", 7.3);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 7.4);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 7.5);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, false, 7.6);
            typePageText(textPage, "D", 7.7);
            check(textPage.PathTextForPreview() == "abcD",
                  "path field uses the same selection and caret behavior");

            textPage.CloseNewProjectDialog();
            UiInput searchIdle;
            searchIdle.time = 8.0;
            searchIdle.mouseX = 600.0f;
            searchIdle.mouseY = 400.0f;
            (void)textPage.Update(searchIdle);
            const Rect searchField = textPage.SearchFieldForPreview();
            performClick(textPage, searchField.center().x, searchField.center().y, 8.1);
            typePageText(textPage, "abc", 8.2);
            check(textPage.SearchTextForPreview() == "abc",
                  "search field accepts typed text");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 8.3);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 8.4);
            typePageText(textPage, "Z", 8.5);
            check(textPage.SearchTextForPreview() == "Zabc",
                  "search field collapses a selection with Left");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 8.6);
            typePageText(textPage, "x", 8.7);
            check(textPage.SearchTextForPreview() == "x",
                  "search field replaces selected text");
        }

        ProjectStore menuStore;
        menuStore.CreatePreviewSamples();
        StartPage menuPage(menuStore, fonts);
        menuPage.SetViewport(1200.0f, 800.0f, 1.0f);
        menuPage.SetTheme(MakeTheme(true));
        performClick(menuPage, 1137.0f, 177.0f, 2.6);
        check(menuPage.RowMenuOpen(), "row ellipsis opens project menu");
        const size_t menuProjectCount = menuStore.Projects().size();
        performClick(menuPage, 1000.0f, 263.0f, 2.7);
        check(!menuPage.RowMenuOpen(), "project menu closes after action");
        check(menuStore.Projects().size() == menuProjectCount - 1,
              "remove from list deletes only the list entry");

        ProjectStore deleteStore;
        deleteStore.CreatePreviewSamples();
        Project diskProject;
        std::string diskCreateError;
        const bool diskProjectCreated =
            deleteStore.CreateProject("磁盘删除测试", workRoot, diskProject, diskCreateError);
        check(diskProjectCreated, "disk delete test project created");
        if (diskProjectCreated) {
            StartPage deletePage(deleteStore, fonts);
            deletePage.SetViewport(1200.0f, 800.0f, 1.0f);
            deletePage.SetTheme(MakeTheme(true));
            performClick(deletePage, 1137.0f, 177.0f, 2.8);
            check(deletePage.RowMenuOpen(), "project menu opens for disk deletion");
            performClick(deletePage, 1000.0f, 301.0f, 2.9);
            check(deletePage.DeleteDialogOpen(), "disk delete confirmation opens");
            performClick(deletePage, 790.0f, 482.0f, 3.0);
            check(!deletePage.DeleteDialogOpen(), "disk delete confirmation closes");
            check(!std::filesystem::exists(diskProject.path),
                  "delete from disk removes the project folder");
            check(deleteStore.FindById(diskProject.id) == nullptr,
                  "delete from disk removes the list entry");
        }
    }

    {
        ShortcutManager manager;
        check(manager.Display(ShortcutAction::Add) == "Ctrl+T",
              "default shortcut for add");
        check(manager.Display(ShortcutAction::Open) == "Ctrl+O",
              "default shortcut for open");
        check(manager.Display(ShortcutAction::SaveAs) == "Ctrl+Shift+S",
              "default shortcut for save as");
        check(manager.Display(ShortcutAction::Search) == "Ctrl+Shift+P",
              "default shortcut for search");
        check(manager.Display(ShortcutAction::Settings) == "Ctrl+,",
              "default shortcut for settings");
        check(manager.Display(ShortcutAction::Compile) == "Ctrl+Shift+B",
              "default shortcut for compile");
        check(manager.Display(ShortcutAction::Run) == "Ctrl+F5",
              "default shortcut for run");
        check(manager.Display(ShortcutAction::ExplorerNewFile) == "Ctrl+Alt+N" &&
                  manager.Display(ShortcutAction::ExplorerCopy) == "Ctrl+C" &&
                  manager.Display(ShortcutAction::ExplorerRename) == "F2" &&
                  manager.Display(ShortcutAction::ExplorerDelete) == "Delete",
              "file explorer shortcuts have default bindings");
        check(manager.Display(ShortcutAction::SceneViewTop) == "Num7" &&
                  manager.Display(ShortcutAction::SceneViewBottom) == "Ctrl+Num7" &&
                  manager.Display(ShortcutAction::SceneZoomIn) == "Num+" &&
                  manager.Display(ShortcutAction::SceneResetView) == "Num.",
              "scene editor shortcuts have default bindings");
        check(manager.Display(ShortcutAction::OutlinerAddObject) == "Ctrl+Alt+N" &&
                  manager.Display(ShortcutAction::OutlinerNewCollection) == "Ctrl+Alt+M" &&
                  manager.Display(ShortcutAction::OutlinerSetChildObject) == "Ctrl+P",
              "outliner shortcuts open the object chooser and parenting menu");
        check(ShortcutActionCategory(ShortcutAction::Add) == ShortcutCategory::Editor &&
                  ShortcutActionCategory(ShortcutAction::ExplorerCopy) ==
                      ShortcutCategory::Explorer &&
                  ShortcutActionCategory(ShortcutAction::SceneOrbitLeft) ==
                      ShortcutCategory::Scene &&
                  std::string(ShortcutCategoryLabel(ShortcutCategory::Explorer)) ==
                      "文件资源管理器" &&
                  std::string(ShortcutCategoryLabel(ShortcutCategory::Scene)) ==
                      "场景编辑器",
              "shortcuts are grouped into editor / file explorer / scene categories");
        KeyBinding custom;
        custom.key = GLFW_KEY_K;
        custom.ctrl = true;
        custom.shift = true;
        manager.SetBinding(ShortcutAction::Add, custom);
        const std::filesystem::path shortcutPath = workRoot / L"shortcuts.json";
        check(manager.Save(shortcutPath), "shortcut settings save");
        ShortcutManager loaded;
        check(loaded.Load(shortcutPath), "shortcut settings load");
        check(loaded.Display(ShortcutAction::Add) == "Ctrl+Shift+K",
              "custom shortcut persisted");
        loaded.ResetDefaults();
        check(loaded.Display(ShortcutAction::Add) == "Ctrl+T",
              "shortcut defaults restored");

        const std::filesystem::path legacyPath = workRoot / L"shortcuts-v1.json";
        {
            std::ofstream legacy(legacyPath, std::ios::binary | std::ios::trunc);
            legacy << R"({"version":1,"shortcuts":{"run":"Ctrl+Shift+F5","open":"Ctrl+Alt+O"}})";
        }
        ShortcutManager legacy;
        check(legacy.Load(legacyPath) &&
                  legacy.Display(ShortcutAction::Run) == "Ctrl+F5" &&
                  legacy.Display(ShortcutAction::Open) == "Ctrl+Alt+O",
              "version 1 old run default migrates to Ctrl+F5");

        const std::filesystem::path customPath = workRoot / L"shortcuts-v2.json";
        {
            std::ofstream customFile(customPath, std::ios::binary | std::ios::trunc);
            customFile << R"({"version":2,"shortcuts":{"run":"Ctrl+Shift+F5"}})";
        }
        ShortcutManager customRun;
        check(customRun.Load(customPath) &&
                  customRun.Display(ShortcutAction::Run) == "Ctrl+Shift+F5",
              "version 2 explicit run binding is preserved");

        const std::filesystem::path v3Path = workRoot / L"shortcuts-v3.json";
        {
            std::ofstream v3File(v3Path, std::ios::binary | std::ios::trunc);
            v3File << R"({"version":3,"shortcuts":{"outliner.add_object":"Ctrl+Shift+N","outliner.new_collection":"Ctrl+Alt+M"}})";
        }
        ShortcutManager v3;
        check(v3.Load(v3Path) &&
                  v3.Display(ShortcutAction::OutlinerAddObject) == "Ctrl+Alt+N" &&
                  v3.Display(ShortcutAction::OutlinerNewCollection) == "Ctrl+Alt+M",
              "version 3 outliner add-object default migrates to Ctrl+Alt+N");
    }

    // Multi-instance safety: shared per-user stores are exercised in their own
    // helper frame to keep RunSelfTest's Debug stack frame small.
    RunMultiInstanceStoresSelfTest(workRoot, check);

    if (fontOk) {
        EditorPage editor(fonts);
        editor.SetViewport(1280.0f, 800.0f, 1.0f);
        editor.SetTheme(MakeTheme(true));
        int settingsRequests = 0;
        int addRequests = 0;
        int packageRequests = 0;
        int projectSettingsRequests = 0;
        editor.onOpenSettings = [&]() { ++settingsRequests; };
        editor.onOpenAdd = [&]() { ++addRequests; };
        editor.onOpenPackage = [&]() { ++packageRequests; };
        editor.onOpenProjectSettings = [&]() { ++projectSettingsRequests; };
        UiInput idle;
        idle.time = 1.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)editor.Update(idle);
        DrawList editorDraw;
        editor.Draw(editorDraw);
        check(!editorDraw.Vertices().empty(), "editor menu bar draws custom geometry");

        auto clickEditor = [](EditorPage& target, float x, float y, double time) {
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
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };

        const Rect editTitle = editor.MenuTitleRect(1);
        clickEditor(editor, editTitle.center().x, editTitle.center().y, 2.0);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 1,
              "editor edit menu opens on click");
        check(editor.MenuItemRect(1, 4).w > 0.0f && editor.MenuItemRect(1, 5).w > 0.0f &&
                  editor.MenuItemRect(1, 6).empty(),
              "edit menu lists undo, redo, history, search, personal settings and project settings");
        check(!editor.MenuItemEnabled(1, 0) && !editor.MenuItemEnabled(1, 1) &&
                  !editor.MenuItemEnabled(1, 2) && editor.MenuItemEnabled(1, 4),
              "undo / redo / history are disabled until a scene editor is loaded");
        const Rect settingsItem = editor.MenuItemRect(1, 4);
        clickEditor(editor, settingsItem.center().x, settingsItem.center().y, 2.1);
        check(settingsRequests == 1, "edit->personal settings requests the settings window");
        check(!editor.MenuOpen(), "menu closes after opening settings");
        clickEditor(editor, editTitle.center().x, editTitle.center().y, 2.2);
        const Rect editProjectSettingsItem = editor.MenuItemRect(1, 5);
        clickEditor(editor, editProjectSettingsItem.center().x, editProjectSettingsItem.center().y,
                    2.3);
        check(projectSettingsRequests == 1 && !editor.MenuOpen(),
              "edit->project settings requests the project settings window");

        const Rect fileTitle = editor.MenuTitleRect(0);
        clickEditor(editor, fileTitle.center().x, fileTitle.center().y, 2.8);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 0, "file menu opens");
        check(!editor.MenuItemRect(0, 2).empty() && !editor.MenuItemRect(0, 4).empty() &&
                  editor.MenuItemRect(0, 5).empty(),
              "file menu has add/open/save/save-as/package only (association and append removed)");
        const Rect saveItem = editor.MenuItemRect(0, 2);
        clickEditor(editor, saveItem.center().x, saveItem.center().y, 2.9);
        check(!editor.MenuOpen() && settingsRequests == 1,
              "other menu items only close the menu");
        clickEditor(editor, fileTitle.center().x, fileTitle.center().y, 3.0);
        const Rect addItem = editor.MenuItemRect(0, 0);
        clickEditor(editor, addItem.center().x, addItem.center().y, 3.1);
        check(addRequests == 1 && !editor.MenuOpen(),
              "file->add requests the add window");
        clickEditor(editor, fileTitle.center().x, fileTitle.center().y, 3.12);
        const Rect packageItem = editor.MenuItemRect(0, 4);
        clickEditor(editor, packageItem.center().x, packageItem.center().y, 3.14);
        check(packageRequests == 1 && !editor.MenuOpen(),
              "file->package requests the package window");

        const Rect runTitle = editor.MenuTitleRect(2);
        clickEditor(editor, runTitle.center().x, runTitle.center().y, 3.2);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 2, "run menu opens");
        check(!editor.MenuItemRect(2, 1).empty() && editor.MenuItemRect(2, 2).empty(),
              "run menu has only compile and run after moving project settings");
        UiInput closeRun;
        closeRun.time = 3.22;
        closeRun.keys = {GLFW_KEY_ESCAPE};
        (void)editor.Update(closeRun);
        const Rect projectTitle = editor.MenuTitleRect(3);
        clickEditor(editor, projectTitle.center().x, projectTitle.center().y, 3.3);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 3, "project menu opens");
        const Rect projectSettingsItem = editor.MenuItemRect(3, 0);
        check(!projectSettingsItem.empty() && editor.MenuItemRect(3, 1).empty(),
              "project menu has project settings as its only item");
        clickEditor(editor, projectSettingsItem.center().x,
                    projectSettingsItem.center().y, 3.4);
        check(!editor.MenuOpen() && projectSettingsRequests == 2 && settingsRequests == 1,
              "project->project settings requests the project settings window");

        UiInput openShortcut;
        openShortcut.time = 3.6;
        openShortcut.ctrl = true;
        openShortcut.keys = {GLFW_KEY_COMMA};
        (void)editor.Update(openShortcut);
        check(settingsRequests == 2, "configured shortcut requests settings");

        UiInput addShortcut;
        addShortcut.time = 3.7;
        addShortcut.ctrl = true;
        addShortcut.keys = {GLFW_KEY_T};
        (void)editor.Update(addShortcut);
        check(addRequests == 2, "Ctrl+T requests the add window");

        {
            EditorPage animEditor(fonts);
            animEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            animEditor.SetTheme(MakeTheme(true));
            UiInput settle;
            settle.time = 10.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 500.0f;
            (void)animEditor.Update(settle);
            const Rect title = animEditor.MenuTitleRect(0);
            clickEditor(animEditor, title.center().x, title.center().y, 10.1);
            check(animEditor.MenuOpen() && animEditor.MenuAnimation() < 1.0f,
                  "the top menu starts hidden and animates open");
            UiInput frame;
            frame.time = 10.2;
            frame.mouseX = 640.0f;
            frame.mouseY = 500.0f;
            (void)animEditor.Update(frame);
            const float opening = animEditor.MenuAnimation();
            check(opening > 0.0f && opening < 1.0f, "top menu animation advances while opening");
            frame.time = 10.5;
            (void)animEditor.Update(frame);
            check(animEditor.MenuAnimation() >= 0.999f, "top menu animation finishes opening");
            UiInput escape;
            escape.time = 10.55;
            escape.mouseX = 640.0f;
            escape.mouseY = 500.0f;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)animEditor.Update(escape);
            check(!animEditor.MenuOpen() && animEditor.MenuAnimation() > 0.0f,
                  "closing the top menu starts a fade-out animation");
            frame.time = 10.9;
            (void)animEditor.Update(frame);
            check(animEditor.MenuAnimation() <= 0.001f,
                  "top menu fade-out animation completes");
        }

        // Code completion: engine API members, IE:: / std:: scopes, standard
        // library names, auto-trigger on typing, keyboard accept and Esc.
        {
            CodeEditor completionEditor(fonts);
            completionEditor.SetScale(1.0f);
            const Rect completionBody{0.0f, 0.0f, 960.0f, 620.0f};
            auto hasCompletionItem = [&](const char* label) {
                for (int i = 0; i < completionEditor.CompletionItemCount(); ++i) {
                    if (completionEditor.CompletionLabelAt(i) == label) {
                        return true;
                    }
                }
                return false;
            };

            const std::string transformSource =
                "IE::Transform* t = nullptr;\nvoid Demo() {\n    t->\n}\n";
            const std::size_t transformCaret = transformSource.find("t->") + 3;
            completionEditor.OpenBufferForPreview("complete.cpp", transformSource,
                                                   CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(transformCaret);
            completionEditor.Layout(completionBody);
            completionEditor.OpenCompletionForPreview();
            const bool transformMembers =
                completionEditor.CompletionOpen() &&
                hasCompletionItem("position") && hasCompletionItem("rotation") &&
                hasCompletionItem("forward") && hasCompletionItem("GetComponent") == false;
            DrawList completionDraw;
            completionEditor.Draw(completionDraw, completionBody);
            const bool completionDraws =
                !completionEditor.CompletionPopupRect().empty() &&
                !completionDraw.Vertices().empty();
            check(transformMembers && completionDraws,
                  "completion after t-> lists IE::Transform fields/methods and draws a popup");

            completionEditor.OpenBufferForPreview(
                "string-member.cpp", "std::string name;\nname.", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(25);
            completionEditor.OpenCompletionForPreview();
            const bool stringMembers = hasCompletionItem("substr") &&
                                       hasCompletionItem("push_back") &&
                                       hasCompletionItem("c_str") &&
                                       hasCompletionItem("Position") == false;
            const std::string autoSource =
                "void F() {\n    auto* t = GetComponent<IE::Transform>();\n    t->\n}\n";
            completionEditor.OpenBufferForPreview("auto-member.cpp", autoSource,
                                                   CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(autoSource.rfind("t->") + 3);
            completionEditor.OpenCompletionForPreview();
            const bool autoMembers = hasCompletionItem("position") &&
                                     hasCompletionItem("substr") == false;
            check(stringMembers && autoMembers,
                  "member completion infers std::string variables and auto GetComponent<T>() types");

            completionEditor.OpenBufferForPreview("scope.cpp", "IE::", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(4);
            completionEditor.OpenCompletionForPreview();
            const bool ieScope = hasCompletionItem("Vector3") &&
                                 hasCompletionItem("Transform") &&
                                 hasCompletionItem("KeyCode") &&
                                 hasCompletionItem("KEY_SPACE");

            completionEditor.OpenBufferForPreview("std.cpp", "std::", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(5);
            completionEditor.OpenCompletionForPreview();
            const bool stdScope = hasCompletionItem("vector") &&
                                  hasCompletionItem("string") &&
                                  hasCompletionItem("sort") &&
                                  hasCompletionItem("nearbyint");

            completionEditor.OpenBufferForPreview("globals.cpp", "ne", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(2);
            completionEditor.OpenCompletionForPreview();
            const bool stdGlobals = hasCompletionItem("nearbyint") &&
                                    hasCompletionItem("negate") &&
                                    hasCompletionItem("next") &&
                                    hasCompletionItem("NewScript") == false;
            check(ieScope && stdScope && stdGlobals,
                  "completion covers IE:: engine symbols, std:: names and global C++ library names");

            completionEditor.OpenBufferForPreview("accept.cpp", "std::vec", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(8);
            completionEditor.OpenCompletionForPreview();
            const bool acceptCandidate = completionEditor.CompletionOpen() &&
                                         completionEditor.CompletionSelectedIndex() == 0 &&
                                         completionEditor.CompletionLabelAt(0) == "vector";
            UiInput acceptCompletion;
            acceptCompletion.time = 200.0;
            acceptCompletion.keys = {GLFW_KEY_ENTER};
            (void)completionEditor.Update(acceptCompletion, completionBody, true);
            check(acceptCandidate && !completionEditor.CompletionOpen() &&
                      completionEditor.ActiveText() == "std::vector",
                  "Enter accepts the selected completion and replaces the typed prefix");

            completionEditor.OpenBufferForPreview("escape.cpp", "std::", CodeLanguage::Cpp);
            completionEditor.SetCaretForPreview(5);
            completionEditor.OpenCompletionForPreview();
            UiInput closeCompletion;
            closeCompletion.time = 201.0;
            closeCompletion.keys = {GLFW_KEY_ESCAPE};
            (void)completionEditor.Update(closeCompletion, completionBody, true);
            check(!completionEditor.CompletionOpen(), "Escape closes the completion popup");

            CodeEditor typingEditor(fonts);
            typingEditor.OpenBufferForPreview("typing.cpp", "", CodeLanguage::Cpp);
            UiInput typing;
            typing.time = 1.0;
            typing.chars = {'n', 'e'};
            (void)typingEditor.Update(typing, completionBody, true);
            bool typingHasNearbyint = false;
            for (int i = 0; i < typingEditor.CompletionItemCount(); ++i) {
                typingHasNearbyint =
                    typingHasNearbyint || typingEditor.CompletionLabelAt(i) == "nearbyint";
            }
            check(typingEditor.CompletionOpen() && typingHasNearbyint,
                  "typing two letters automatically opens code completion");

            // User-defined member completion: fields, methods, inherited
            // members, pointer receivers, chains, scope lookup and this->.
            const std::string memberSource =
                "struct Unit {\n"
                "    int health = 100;\n"
                "    std::string name;\n"
                "    int value = 1;\n"
                "protected:\n"
                "    int shield = 2;\n"
                "public:\n"
                "    int Health() const;\n"
                "    void Heal(int amount);\n"
                "};\n"
                "struct Holder {\n"
                "    Unit unit;\n"
                "    static int count;\n"
                "    static Holder Create();\n"
                "};\n"
                "struct Derived : public Unit {\n"
                "public:\n"
                "    int own = 1;\n"
                "    int Health() const;\n"
                "};\n"
                "Unit unit;\n"
                "Unit* p = &unit;\n"
                "Holder h;\n"
                "Derived d;\n"
                "void Test() {\n"
                "    h.unit.\n"
                "    p->\n"
                "    d.\n"
                "    Derived::\n"
                "    Unit copy = unit;\n"
                "    copy.\n"
                "}\n";
            auto findCompletion = [](const CompletionResult& completion,
                                     const char* label) -> const CompletionItem* {
                for (const CompletionItem& item : completion.items) {
                    if (item.label == label) {
                        return &item;
                    }
                }
                return nullptr;
            };
            auto completionsAt = [&](const std::string& source,
                                     std::size_t caret) {
                return CppCompletions(source, caret);
            };
            const std::size_t unitCaret = memberSource.rfind("h.unit.") + 7;
            CompletionResult unitMembers = completionsAt(memberSource, unitCaret);
            const CompletionItem* healthItem = findCompletion(unitMembers, "health");
            const CompletionItem* nameItem = findCompletion(unitMembers, "name");
            const CompletionItem* healItem = findCompletion(unitMembers, "Heal");
            check(healthItem && healthItem->kind == CompletionKind::Field &&
                      healthItem->detail == "int" && nameItem &&
                      nameItem->kind == CompletionKind::Field && healItem &&
                      healItem->kind == CompletionKind::Method &&
                      healItem->insertText == "Heal" &&
                      !findCompletion(unitMembers, "shield") &&
                      !findCompletion(unitMembers, "substr"),
                  "completion lists a user object's fields and methods without unrelated built-ins");

            const std::size_t pointerCaret = memberSource.rfind("p->") + 3;
            CompletionResult pointerMembers = completionsAt(memberSource, pointerCaret);
            const std::size_t chainCaret = memberSource.rfind("h.unit.") + 7;
            CompletionResult chain = completionsAt(memberSource, chainCaret);
            check(findCompletion(pointerMembers, "Health") &&
                      findCompletion(chain, "health") &&
                      findCompletion(chain, "Heal"),
                  "completion resolves pointer receivers and holder.unit member chains");

            const std::size_t derivedCaret = memberSource.rfind("    d.") + 6;
            CompletionResult derivedMembers = completionsAt(memberSource, derivedCaret);
            int healthCount = 0;
            const CompletionItem* derivedHealth = nullptr;
            for (const CompletionItem& item : derivedMembers.items) {
                if (item.label == "Health") {
                    ++healthCount;
                    if (!derivedHealth) {
                        derivedHealth = &item;
                    }
                }
            }
            check(findCompletion(derivedMembers, "own") &&
                      findCompletion(derivedMembers, "health") &&
                      findCompletion(derivedMembers, "Heal") &&
                      healthCount == 1 && derivedHealth &&
                      derivedHealth->detail.find("Health") != std::string::npos &&
                      !findCompletion(derivedMembers, "shield"),
                  "completion includes public inherited members and prefers the derived override");

            const std::string scopeSource =
                "struct Holder { static int count; static Holder Create(); Unit unit; };\nHolder::";
            CompletionResult staticMembers =
                completionsAt(scopeSource, scopeSource.size());
            check(findCompletion(staticMembers, "count") &&
                      findCompletion(staticMembers, "Create") &&
                      !findCompletion(staticMembers, "unit"),
                  "Type:: completion lists only static members");

            const std::string acceptSource =
                "struct Unit { int health; };\nUnit unit;\nvoid F() { unit.he }";
            const std::size_t acceptCaret = acceptSource.rfind("he }") + 2;
            CompletionResult acceptMembers = completionsAt(acceptSource, acceptCaret);
            const CompletionItem* acceptHealth = findCompletion(acceptMembers, "health");
            check(acceptHealth && acceptMembers.replaceStart == acceptCaret - 2 &&
                      acceptMembers.replaceEnd == acceptCaret &&
                      acceptMembers.prefix == "he" &&
                      acceptHealth->insertText == "health",
                  "accepting a member completion replaces only the typed member prefix");

            const std::string insideSource =
                "struct Unit { int health; protected: int shield; public: int Health() const; };\n"
                "struct Inside : public Unit {\n"
                "public:\n"
                "    int own = 1;\n"
                "    int Ping() { return he; }\n"
                "    int Safe() { return this->sh; }\n"
                "};\n";
            const std::size_t bareCaret = insideSource.rfind("he;") + 2;
            CompletionResult bareMembers = completionsAt(insideSource, bareCaret);
            const std::size_t thisCaret = insideSource.rfind("sh;") + 2;
            CompletionResult thisMembers = completionsAt(insideSource, thisCaret);
            check(findCompletion(bareMembers, "health") &&
                      findCompletion(bareMembers, "Health") &&
                      findCompletion(thisMembers, "shield"),
                  "unqualified and this-> completion include own and inherited members with member access");

            const std::string componentSource =
                "class Spin : public IE::Component {\n"
                "public:\n"
                "    void Update() {\n"
                "        Get\n"
                "        this->Get\n"
                "    }\n"
                "};\n"
                "Spin* spinPtr = nullptr;\n"
                "void Outside() { spinPtr->Get }\n";
            const std::size_t bareGetCaret = componentSource.find("        Get") + 11;
            CompletionResult bareComponentMembers =
                completionsAt(componentSource, bareGetCaret);
            const std::size_t thisGetCaret = componentSource.find("this->Get") + 9;
            CompletionResult thisComponentMembers =
                completionsAt(componentSource, thisGetCaret);
            const std::size_t pointerGetCaret = componentSource.find("spinPtr->Get") + 12;
            CompletionResult pointerComponentMembers =
                completionsAt(componentSource, pointerGetCaret);
            check(findCompletion(bareComponentMembers, "GetComponent") &&
                      findCompletion(bareComponentMembers, "GetComponents") &&
                      findCompletion(thisComponentMembers, "GetComponent") &&
                      findCompletion(thisComponentMembers, "GetComponents") &&
                      findCompletion(pointerComponentMembers, "GetComponent") &&
                      findCompletion(pointerComponentMembers, "GetComponents"),
                  "components inheriting IE::Component offer GetComponent/GetComponents completion");
        }

        const std::filesystem::path workspaceProject = workRoot / L"workspace-project";
        std::filesystem::create_directories(workspaceProject / L"src" / L"core", ec);
        std::filesystem::create_directories(workspaceProject / L"assets", ec);
        {
            auto writeProjectFile = [](const std::filesystem::path& path, const char* text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            writeProjectFile(workspaceProject / L"project.intro", "{}\n");
            writeProjectFile(workspaceProject / L"README.md", "# Workspace\n");
            writeProjectFile(workspaceProject / L"src" / L"main.cpp", "int main() {}\n");
            writeProjectFile(workspaceProject / L"src" / L"core" / L"engine.cpp", "// engine\n");
            writeProjectFile(workspaceProject / L"assets" / L"logo.txt", "logo\n");
        }

        EditorPage workspaceEditor(fonts);
        workspaceEditor.SetViewport(1280.0f, 800.0f, 1.0f);
        workspaceEditor.SetTheme(MakeTheme(true));
        workspaceEditor.SetProjectRoot(workspaceProject);
        workspaceEditor.CloseTransientForPreview();
        auto& workspace = workspaceEditor.Workspace();
        auto nearlyEqual = [](float a, float b) { return std::fabs(a - b) < 0.75f; };
        auto sameRect = [&](const Rect& a, const Rect& b) {
            return nearlyEqual(a.x, b.x) && nearlyEqual(a.y, b.y) &&
                   nearlyEqual(a.w, b.w) && nearlyEqual(a.h, b.h);
        };
        auto openViewItem = [&](int item, double time) {
            const Rect title = workspaceEditor.MenuTitleRect(4);
            clickEditor(workspaceEditor, title.center().x, title.center().y, time);
            const Rect entry = workspaceEditor.MenuItemRect(4, item);
            clickEditor(workspaceEditor, entry.center().x, entry.center().y, time + 0.1);
        };
        auto findExplorerRow = [&](int panelId, const std::string& name) {
            for (int i = 0; i < workspace.ExplorerRowCount(panelId); ++i) {
                if (workspace.ExplorerRowName(panelId, i) == name) {
                    return i;
                }
            }
            return -1;
        };
