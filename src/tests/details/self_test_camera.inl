// Camera component model, inspector, serialization, viewport marker, and editor interactions.
    // -------------------------------------------------------------------
    // Unity Camera component: ungrouped new-object entry, defaults, model,
    // inspector, serialization and viewport marker.
    // -------------------------------------------------------------------
    {
        SceneDocument cameraModel;
        const int cameraA = cameraModel.AddCameraObject(cameraModel.RootCollection());
        const int cameraB = cameraModel.AddCameraObject(cameraModel.RootCollection());
        const SceneObject* cameraObjectA = cameraModel.FindObject(cameraA);
        const SceneCamera cameraDefaults = cameraObjectA && cameraObjectA->camera
                                               ? *cameraObjectA->camera
                                               : SceneCamera{};
        const auto nearly = [](float a, float b, float epsilon = 1.0e-4f) {
            return std::fabs(a - b) < epsilon;
        };
        check(cameraObjectA && cameraB != cameraA && cameraObjectA->name == "相机" &&
                  cameraModel.FindObject(cameraB) &&
                  cameraModel.FindObject(cameraB)->name == "相机.001" &&
                  cameraObjectA->components.size() == 2 &&
                  cameraObjectA->components[0] == SceneComponentType::Transform &&
                  cameraObjectA->components[1] == SceneComponentType::Camera &&
                  cameraObjectA->camera.has_value() && !cameraObjectA->mesh.has_value() &&
                  cameraObjectA->meshRenderers.empty() && !cameraObjectA->light.has_value() &&
                  cameraObjectA->shapeKind == std::nullopt,
              "adding 相机 creates a uniquely named object with exactly Transform + Camera and no category or mesh components");
        check(nearly(cameraDefaults.backgroundColor.x, 0.19215687f) &&
                  nearly(cameraDefaults.backgroundColor.y, 0.30196078f) &&
                  nearly(cameraDefaults.backgroundColor.z, 0.47450980f) &&
                  cameraDefaults.projection == SceneCameraProjection::Perspective &&
                  nearly(cameraDefaults.fieldOfView, 60.0f) &&
                  nearly(cameraDefaults.orthographicSize, 5.0f) &&
                  nearly(cameraDefaults.nearClipPlane, 0.3f) &&
                  nearly(cameraDefaults.farClipPlane, 1000.0f) &&
                  nearly(cameraDefaults.rect.x, 0.0f) && nearly(cameraDefaults.rect.y, 0.0f) &&
                  nearly(cameraDefaults.rect.width, 1.0f) &&
                  nearly(cameraDefaults.rect.height, 1.0f),
              "a new camera uses Unity's defaults: blue-gray background, 60° perspective, 0.3..1000 clip planes, full rect");
        check(std::string(SceneComponentTypeName(SceneComponentType::Camera)) == "Camera" &&
                  std::string(SceneComponentDisplayName(SceneComponentType::Camera)) ==
                      "Camera" &&
                  std::string(SceneCameraProjectionDisplayName(
                      SceneCameraProjection::Orthographic)) == "正交",
              "Camera component and its enum values have localized inspector names while the component type stays English");

        if (SceneObject* edited = cameraModel.FindObject(cameraA)) {
            SceneCamera& camera = *edited->camera;
            camera.backgroundColor = {0.2f, 0.4f, 0.6f};
            camera.projection = SceneCameraProjection::Orthographic;
            camera.fieldOfView = 75.5f;
            camera.orthographicSize = 7.25f;
            camera.nearClipPlane = 0.25f;
            camera.farClipPlane = 250.0f;
            camera.rect = {0.1f, 0.2f, 0.75f, 0.5f};
        }
        const std::string cameraJson = cameraModel.ToJson();
        SceneDocument cameraReloaded;
        const bool cameraRoundTrip = cameraReloaded.LoadFromJson(cameraJson);
        const SceneObject* loadedCameraObject = cameraReloaded.FindObject(cameraA);
        const SceneObject* loadedCameraB = cameraReloaded.FindObject(cameraB);
        const SceneCamera loadedCamera = loadedCameraObject && loadedCameraObject->camera
                                             ? *loadedCameraObject->camera
                                             : SceneCamera{};
        check(cameraRoundTrip && loadedCameraObject && loadedCameraB &&
                  loadedCameraObject->components.size() == 2 &&
                  loadedCameraObject->components[1] == SceneComponentType::Camera &&
                  nearly(loadedCamera.backgroundColor.x, 0.2f) &&
                  nearly(loadedCamera.backgroundColor.y, 0.4f) &&
                  nearly(loadedCamera.backgroundColor.z, 0.6f) &&
                  loadedCamera.projection == SceneCameraProjection::Orthographic &&
                  nearly(loadedCamera.fieldOfView, 75.5f) &&
                  nearly(loadedCamera.orthographicSize, 7.25f) &&
                  nearly(loadedCamera.nearClipPlane, 0.25f) &&
                  nearly(loadedCamera.farClipPlane, 250.0f) &&
                  nearly(loadedCamera.rect.x, 0.1f) && nearly(loadedCamera.rect.y, 0.2f) &&
                  nearly(loadedCamera.rect.width, 0.75f) &&
                  nearly(loadedCamera.rect.height, 0.5f) &&
                  loadedCameraB->camera.has_value() &&
                  loadedCameraB->camera->projection == SceneCameraProjection::Perspective,
              "all Camera properties, viewport rect and Transform + Camera components survive a .iscene JSON round trip");
        check(cameraJson.find("\"type\": \"Camera\"") != std::string::npos &&
                  cameraJson.find("\"components\": [\n        \"Transform\",\n        \"Camera\"\n      ]") !=
                      std::string::npos &&
                  cameraJson.find("\"camera\": {") != std::string::npos &&
                  cameraJson.find("\"backgroundColor\": [") != std::string::npos &&
                  cameraJson.find("\"projection\": \"Orthographic\"") != std::string::npos &&
                  cameraJson.find("\"nearClipPlane\": 0.25") != std::string::npos &&
                  cameraJson.find("\"farClipPlane\": 250") != std::string::npos &&
                  cameraJson.find("\"rect\": {") != std::string::npos &&
                  cameraJson.find("\"clearFlags\"") == std::string::npos &&
                  cameraJson.find("\"cullingMask\"") == std::string::npos &&
                  cameraJson.find("\"depth\"") == std::string::npos &&
                  cameraJson.find("\"renderingPath\"") == std::string::npos &&
                  cameraJson.find("\"allowHDR\"") == std::string::npos &&
                  cameraJson.find("\"allowMSAA\"") == std::string::npos &&
                  cameraJson.find("\"occlusionCulling\"") == std::string::npos,
              "serialized Camera data uses Unity's English property names and omits the removed unused fields");

        SceneDocument bareCamera;
        const bool bareCameraOk = bareCamera.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "旧相机", "type": "Camera", "collection": 1, "parent": null,
    "components": ["Camera", "Transform", "Transform"],
    "transform": {"position": [1, 2, 3], "rotation": [0, 0, 0], "scale": [1, 1, 1]}
  }]
})json");
        const SceneObject* bareCameraObject = bareCamera.FindObject(2);
        check(bareCameraOk && bareCameraObject && bareCameraObject->camera.has_value() &&
                  bareCameraObject->components.size() == 2 &&
                  bareCameraObject->components[0] == SceneComponentType::Transform &&
                  bareCameraObject->components[1] == SceneComponentType::Camera &&
                  nearly(bareCameraObject->camera->fieldOfView, 60.0f),
              "a hand-edited or older Camera object without stored camera data repairs its component list and receives Unity's default camera");

        SceneDocument cameraComponents;
        const int editable = cameraComponents.AddEmptyObject(cameraComponents.RootCollection());
        std::string cameraError;
        const bool cameraAdded =
            cameraComponents.AddComponent(editable, SceneComponentType::Camera, cameraError);
        const SceneObject* grownCamera = cameraComponents.FindObject(editable);
        const bool cameraOwned = grownCamera && grownCamera->camera.has_value() &&
                                 grownCamera->components.size() == 2 &&
                                 grownCamera->components[1] == SceneComponentType::Camera;
        std::string duplicateCameraError;
        const bool duplicateCamera =
            cameraComponents.AddComponent(editable, SceneComponentType::Camera,
                                          duplicateCameraError);
        const bool cameraCountAfterAdd = cameraComponents.ComponentCount(editable) == 2;
        std::string lightError;
        const bool lightAdded =
            cameraComponents.AddComponent(editable, SceneComponentType::Light, lightError);
        const SceneObject* bothComponents = cameraComponents.FindObject(editable);
        const bool bothOrdered = bothComponents && bothComponents->components.size() == 3 &&
                                 bothComponents->components[0] == SceneComponentType::Transform &&
                                 bothComponents->components[1] == SceneComponentType::Light &&
                                 bothComponents->components[2] == SceneComponentType::Camera;
        if (SceneObject* withBoth = cameraComponents.FindObject(editable)) {
            if (withBoth->camera) {
                withBoth->camera->fieldOfView = 72.0f;
            }
        }
        SceneDocument bothReloaded;
        const bool bothRoundTrip =
            bothReloaded.LoadFromJson(cameraComponents.ToJson());
        const SceneObject* bothLoaded = bothReloaded.FindObject(editable);
        check(cameraAdded && cameraError.empty() && cameraOwned && !duplicateCamera &&
                  !duplicateCameraError.empty() && cameraCountAfterAdd,
              "Camera can be added once to an Empty through AddComponent; a second Camera is rejected");
        check(lightAdded && lightError.empty() && bothOrdered && bothRoundTrip && bothLoaded &&
                  bothLoaded->camera.has_value() && nearly(bothLoaded->camera->fieldOfView, 72.0f) &&
                  bothLoaded->light.has_value() && bothLoaded->camera.has_value(),
              "an object may own Light and Camera together in canonical Transform, Light, Camera order and keep both across save / load");
        std::string removeCameraError;
        check(cameraComponents.RemoveComponent(editable, SceneComponentType::Camera,
                                                removeCameraError) &&
                  cameraComponents.FindObject(editable) &&
                  !cameraComponents.FindObject(editable)->camera.has_value() &&
                  cameraComponents.FindObject(editable)->components.size() == 2 &&
                  cameraComponents.FindObject(editable)->components[1] ==
                      SceneComponentType::Light,
              "RemoveComponent(Camera) removes only Camera and leaves Transform and Light intact");
        std::string removeAgainError;
        check(!cameraComponents.RemoveComponent(editable, SceneComponentType::Camera,
                                                removeAgainError) &&
                  !removeAgainError.empty(),
              "removing a Camera that is not owned is rejected without touching other components");

        SceneClipboard cameraClip;
        cameraModel.CopySelectionToClipboard({cameraA}, cameraClip);
        const std::vector<int> pastedCameras =
            cameraModel.PasteClipboard(cameraClip, cameraModel.RootCollection(), -1);
        const SceneObject* pastedCamera =
            pastedCameras.size() == 1 ? cameraModel.FindObject(pastedCameras[0]) : nullptr;
        check(pastedCamera && pastedCamera->camera.has_value() &&
                  pastedCamera->camera->projection == SceneCameraProjection::Orthographic &&
                  nearly(pastedCamera->camera->orthographicSize, 7.25f) &&
                  nearly(pastedCamera->camera->rect.width, 0.75f) &&
                  pastedCamera->components.size() == 2 &&
                  pastedCamera->components[1] == SceneComponentType::Camera,
              "copy / paste duplicates a camera together with every Camera setting");
    }
    {
        SceneDocument sphereModel;
        const int sphereA = sphereModel.AddSphereObject(sphereModel.RootCollection());
        const int sphereB = sphereModel.AddSphereObject(sphereModel.RootCollection());
        const SceneObject* sphereObject = sphereModel.FindObject(sphereA);
        const SceneMesh sphereMesh =
            sphereObject && sphereObject->mesh ? *sphereObject->mesh : SceneMesh{};
        const std::vector<uint32_t> sphereTriangles = SceneMeshTriangles(sphereMesh);
        const std::vector<SceneMeshEdge> sphereEdges = SceneMeshEdges(sphereMesh);
        bool trianglesOnly = !sphereMesh.polygons.empty();
        bool validTriangles = true;
        bool outwardWound = true;
        bool uvInUnitSquare = SceneMeshHasValidUVs(sphereMesh);
        bool verticesOnSphere = !sphereMesh.vertices.empty();
        Vec3 minimum{1.0e9f, 1.0e9f, 1.0e9f};
        Vec3 maximum{-1.0e9f, -1.0e9f, -1.0e9f};
        for (const Vec3& vertex : sphereMesh.vertices) {
            const float radius =
                std::sqrt(vertex.x * vertex.x + vertex.y * vertex.y + vertex.z * vertex.z);
            verticesOnSphere = verticesOnSphere && std::fabs(radius - 0.5f) < 0.0005f;
            minimum.x = std::min(minimum.x, vertex.x);
            minimum.y = std::min(minimum.y, vertex.y);
            minimum.z = std::min(minimum.z, vertex.z);
            maximum.x = std::max(maximum.x, vertex.x);
            maximum.y = std::max(maximum.y, vertex.y);
            maximum.z = std::max(maximum.z, vertex.z);
        }
        for (size_t p = 0; p < sphereMesh.polygons.size(); ++p) {
            const std::vector<uint32_t>& polygon = sphereMesh.polygons[p];
            trianglesOnly = trianglesOnly && polygon.size() == 3;
            if (polygon.size() != 3) {
                validTriangles = false;
                outwardWound = false;
                continue;
            }
            for (uint32_t index : polygon) {
                validTriangles = validTriangles && index < sphereMesh.vertices.size();
            }
            if (!validTriangles) {
                outwardWound = false;
                continue;
            }
            const Vec3& a = sphereMesh.vertices[polygon[0]];
            const Vec3& b = sphereMesh.vertices[polygon[1]];
            const Vec3& c = sphereMesh.vertices[polygon[2]];
            const Vec3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
            const Vec3 ac{c.x - a.x, c.y - a.y, c.z - a.z};
            const Vec3 normal{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                              ab.x * ac.y - ab.y * ac.x};
            const Vec3 centroid{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f,
                                (a.z + b.z + c.z) / 3.0f};
            const float normalLength = std::sqrt(
                normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
            const float outwardDot =
                normal.x * centroid.x + normal.y * centroid.y + normal.z * centroid.z;
            outwardWound = outwardWound && normalLength > 1.0e-8f && outwardDot > 0.0f;
            if (p < sphereMesh.polygonUVs.size()) {
                for (const Vec2& uv : sphereMesh.polygonUVs[p]) {
                    uvInUnitSquare = uvInUnitSquare && uv.x >= -0.00001f &&
                                     uv.x <= 1.00001f && uv.y >= -0.00001f &&
                                     uv.y <= 1.00001f;
                }
            }
        }
        const size_t expectedVertices =
            2u + static_cast<size_t>(kSceneSphereStacks - 1) * kSceneSphereSegments;
        const size_t expectedTriangles =
            2u * kSceneSphereSegments * static_cast<size_t>(kSceneSphereStacks - 1);
        const size_t expectedEdges = expectedVertices + expectedTriangles - 2u;
        const float boundsTolerance = 1.0e-4f;
        check(sphereObject && sphereB != sphereA && sphereObject->name == "球体" &&
                  sphereModel.FindObject(sphereB) &&
                  sphereModel.FindObject(sphereB)->name == "球体.001" &&
                  sphereObject->components.size() == 3 &&
                  sphereObject->components[0] == SceneComponentType::Transform &&
                  sphereObject->components[1] == SceneComponentType::Mesh &&
                  sphereObject->components[2] == SceneComponentType::MeshRenderer &&
                  sphereObject->shapeKind == SceneShapeKind::Sphere &&
                  sphereObject->camera == std::nullopt && sphereObject->light == std::nullopt,
              "adding 球体 creates a uniquely named shape with Transform + Mesh + Mesh Renderer and marks its sphere shape kind");
        check(kSceneSphereSegments == 32 && kSceneSphereStacks == 16 &&
                  sphereMesh.vertices.size() == expectedVertices && expectedVertices == 482u &&
                  sphereMesh.polygons.size() == expectedTriangles &&
                  expectedTriangles == 960u && trianglesOnly && validTriangles &&
                  SceneMeshValidPolygonCount(sphereMesh) == expectedTriangles &&
                  sphereTriangles.size() == expectedTriangles * 3u &&
                  SceneMeshValidTriangleCount(sphereMesh) == expectedTriangles &&
                  SceneMeshBoundaryEdgeCount(sphereMesh) == 0 &&
                  sphereEdges.size() == expectedEdges && expectedEdges == 1440u,
              "球体 stores 482 shared vertices and 960 real triangle polygons (no quads) forming a closed manifold with 1440 edges and no boundary edges");
        check(verticesOnSphere && outwardWound && uvInUnitSquare &&
                  sphereMesh.polygonUVs.size() == sphereMesh.polygons.size() &&
                  std::fabs(minimum.x + 0.5f) < boundsTolerance &&
                  std::fabs(minimum.y + 0.5f) < boundsTolerance &&
                  std::fabs(minimum.z + 0.5f) < boundsTolerance &&
                  std::fabs(maximum.x - 0.5f) < boundsTolerance &&
                  std::fabs(maximum.y - 0.5f) < boundsTolerance &&
                  std::fabs(maximum.z - 0.5f) < boundsTolerance,
              "every sphere vertex lies on the unit-diameter sphere, all 960 triangles are wound outward, and per-corner latitude/longitude UVs stay inside 0..1");
        check(sphereObject && !sphereObject->meshRenderers.empty() &&
                  sphereObject->meshRenderers.front().id == "默认" &&
                  sphereObject->meshRenderers.front().faces.size() == expectedTriangles &&
                  sphereObject->meshRenderers.front().materialFile.empty() &&
                  sphereObject->meshRenderers.front().materialMode ==
                      SceneMaterialMode::Realtime,
              "the sphere Mesh Renderer owns all 960 triangles and starts without a material file (built-in white solid material, realtime mode)");
        const std::string sphereJson = sphereModel.ToJson();
        SceneDocument sphereReloaded;
        const bool sphereRoundTrip = sphereReloaded.LoadFromJson(sphereJson);
        const SceneObject* loadedSphere = sphereReloaded.FindObject(sphereA);
        bool sphereUvsRoundTrip = loadedSphere && loadedSphere->mesh.has_value() &&
                                  loadedSphere->mesh->polygonUVs.size() ==
                                      sphereMesh.polygonUVs.size();
        for (size_t p = 0; sphereUvsRoundTrip && p < sphereMesh.polygonUVs.size(); ++p) {
            const std::vector<Vec2>& expectedCorner = sphereMesh.polygonUVs[p];
            const std::vector<Vec2>& loadedCorner = loadedSphere->mesh->polygonUVs[p];
            sphereUvsRoundTrip = loadedCorner.size() == expectedCorner.size();
            for (size_t c = 0; sphereUvsRoundTrip && c < expectedCorner.size(); ++c) {
                sphereUvsRoundTrip = std::fabs(loadedCorner[c].x - expectedCorner[c].x) < 1.0e-6f &&
                                     std::fabs(loadedCorner[c].y - expectedCorner[c].y) < 1.0e-6f;
            }
        }
        check(sphereRoundTrip && loadedSphere && loadedSphere->mesh.has_value() &&
                  loadedSphere->shapeKind == SceneShapeKind::Sphere &&
                  loadedSphere->mesh->vertices.size() == expectedVertices &&
                  loadedSphere->mesh->polygons == sphereMesh.polygons &&
                  sphereUvsRoundTrip &&
                  loadedSphere->meshRenderers.size() == 1 &&
                  loadedSphere->meshRenderers.front().faces.size() == expectedTriangles &&
                  SceneMeshBoundaryEdgeCount(*loadedSphere->mesh) == 0 &&
                  sphereJson.find("\"type\": \"Sphere\"") != std::string::npos &&
                  sphereJson.find("\"type\": \"Cube\"") == std::string::npos &&
                  sphereJson.find("\"polygons\": [") != std::string::npos &&
                  sphereJson.find("\"uvs\": [") != std::string::npos,
              "serialized 球体 uses type Sphere and round-trips all 960 triangle polygons, UV corners and renderer face ownership");
        SceneDocument bareSphere;
        const bool bareSphereOk = bareSphere.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "生成球", "type": "Sphere", "collection": 1, "parent": null,
    "components": ["Transform"], "meshRenderer": {}
  }]
})json");
        const SceneObject* generatedSphere = bareSphere.FindObject(2);
        check(bareSphereOk && generatedSphere && generatedSphere->mesh.has_value() &&
                  generatedSphere->shapeKind == SceneShapeKind::Sphere &&
                  generatedSphere->mesh->vertices.size() == expectedVertices &&
                  generatedSphere->mesh->polygons.size() == expectedTriangles &&
                  generatedSphere->components.size() == 3,
              "a Sphere object without stored geometry is rebuilt as the triangle sphere with Mesh + Mesh Renderer");
    }

    // -------------------------------------------------------------------
    // Camera + sphere editor interaction: direct 相机 entry in the new-object
    // menu (no category), localized Camera inspector, toggles/dropdowns,
    // persistence, and 球体 creation from the 形状 flyout.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path cameraUiScene =
            workRoot / L"camera-sphere-ui.iscene";
        {
            std::ofstream out(cameraUiScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace uiWs(fonts, workRoot);
        uiWs.SetViewport(1280.0f, 800.0f, 1.0f);
        uiWs.SetTheme(MakeTheme(true));
        const int cp = uiWs.OpenSceneEditor(cameraUiScene);
        double ct = 700.0;
        UiInput uiIdle;
        uiIdle.time = ct;
        uiIdle.mouseX = 640.0f;
        uiIdle.mouseY = 400.0f;
        (void)uiWs.Update(uiIdle);
        auto nextTime = [&]() {
            ct += 0.05;
            uiIdle.time = ct;
            return ct;
        };
        auto moveTo = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput hover;
            hover.time = nextTime();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)uiWs.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput down;
            down.time = nextTime();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = nextTime();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)uiWs.Update(up);
        };
        auto rightClickAt = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput down;
            down.time = nextTime();
            down.mouseX = x;
            down.mouseY = y;
            down.mousePressedRight = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = nextTime();
            up.mousePressedRight = false;
            up.mouseReleasedRight = true;
            (void)uiWs.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = nextTime();
            in.mouseX = uiIdle.mouseX;
            in.mouseY = uiIdle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)uiWs.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = nextTime();
            in.mouseX = uiIdle.mouseX;
            in.mouseY = uiIdle.mouseY;
            size_t at = 0;
            while (at < text.size()) {
                const uint32_t cpValue = Utf8Decode(text, at);
                if (cpValue >= 0x20 && cpValue != 0x7F) {
                    in.chars.push_back(cpValue);
                }
            }
            (void)uiWs.Update(in);
        };
        auto camNearly = [](float a, float b, float epsilon = 0.0005f) {
            return std::fabs(a - b) < epsilon;
        };
        auto uiCamera = [&]() { return uiWs.SceneObjectCamera(cp, uiWs.ActiveObjectId(cp)); };
        auto clickField = [&](ScenePropertyField field) {
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = uiWs.ScenePropertiesRect(cp);
                const Rect rect = uiWs.ScenePropertyFieldRect(cp, field);
                if (rect.w <= 1.0f || rect.h <= 1.0f) {
                    return false;
                }
                if (rect.y >= prop.y + 34.0f && rect.bottom() <= prop.bottom() - 1.0f) {
                    clickAt(rect.center().x, rect.center().y);
                    return true;
                }
                UiInput scroll;
                scroll.time = nextTime();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = rect.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)uiWs.Update(scroll);
            }
            return false;
        };
        auto openEditor = [&](ScenePropertyField field) {
            return clickField(field) && uiWs.ScenePropertyEditActive();
        };
        auto editText = [&](ScenePropertyField field, const std::string& text) {
            if (!openEditor(field)) {
                return false;
            }
            sendText(text);
            return true;
        };
        auto setText = [&](ScenePropertyField field, const std::string& text) {
            if (!editText(field, text)) {
                return false;
            }
            sendKeys({GLFW_KEY_ENTER});
            return !uiWs.ScenePropertyEditActive();
        };
        auto chooseOption = [&](ScenePropertyField field, int optionIndex) {
            if (!(uiWs.PropertyDropdownOpen() && uiWs.PropertyDropdownField() == field)) {
                if (!clickField(field)) {
                    return false;
                }
            }
            if (!uiWs.PropertyDropdownOpen() || uiWs.PropertyDropdownField() != field ||
                optionIndex < 0 || optionIndex >= uiWs.PropertyPopupItemCount() ||
                !uiWs.PropertyPopupItemEnabled(optionIndex)) {
                return false;
            }
            const Rect item = uiWs.PropertyPopupItemRect(optionIndex);
            if (item.w <= 1.0f || item.h <= 1.0f) {
                return false;
            }
            clickAt(item.center().x, item.center().y);
            return !uiWs.PropertyPopupOpen();
        };
        auto historyLabel = [&]() {
            return uiWs.SceneHistoryLabelAt(cp, uiWs.SceneHistoryIndex(cp));
        };

        const Rect panelRect = uiWs.PanelRect(cp);
        const float viewX = panelRect.x + panelRect.w * 0.27f;
        const float viewY = panelRect.y + 300.0f;
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "空物体" &&
                  uiWs.ActionMenuLabelAt(1) == "光源" &&
                  uiWs.ActionMenuLabelAt(2) == "形状" &&
                  uiWs.ActionMenuLabelAt(3) == "相机" &&
                  uiWs.ActionMenuLabelAt(4) == "平面" && !uiWs.ActionSubmenuOpen(),
              "the new-object menu offers 相机 directly on the first level like 空物体, not as a category");
        {
            const Rect cameraItem = uiWs.ActionMenuItemRect(3);
            moveTo(cameraItem.center().x, cameraItem.center().y);
            check(cameraItem.w > 0.0f && !uiWs.ActionSubmenuOpen() &&
                      !uiWs.ActionChildMenuOpen(),
                  "hovering 相机 opens no submenu because it is an object entry, not a category");
            clickAt(cameraItem.center().x, cameraItem.center().y);
        }
        const int cameraId = uiWs.ActiveObjectId(cp);
        check(cameraId >= 0 && uiWs.SceneObjectName(cp, cameraId) == "相机" &&
                  uiWs.SceneObjectCount(cp) == 1 &&
                  uiWs.SceneObjectComponentCount(cp, cameraId) == 2 &&
                  uiWs.SceneObjectHasComponent(cp, cameraId, SceneComponentType::Transform) &&
                  uiWs.SceneObjectHasCamera(cp, cameraId) &&
                  !uiWs.SceneObjectHasLight(cp, cameraId) &&
                  !uiWs.SceneObjectHasMesh(cp, cameraId) &&
                  uiWs.SceneDirty(cp) && uiWs.PanelTitleAt(0) == "*camera-sphere-ui.iscene" &&
                  historyLabel() == "添加相机",
              "clicking 相机 creates a selected, active camera named 相机 with Transform + Camera, marks dirty and records 添加相机");
        check(camNearly(uiCamera().fieldOfView, 60.0f) &&
                  camNearly(uiCamera().nearClipPlane, 0.3f) &&
                  uiWs.SceneCameraHeaderRect(cp).w > 1.0f &&
                  uiWs.SceneCameraRemoveRect(cp).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraBackgroundColor).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraProjection).w > 1.0f,
              "the new camera shows its Camera component card with Unity defaults in the properties panel");
        {
            DrawList cameraProbe;
            uiWs.Draw(cameraProbe);
            check(cameraProbe.Vertices().size() > 100 && !cameraProbe.Commands().empty(),
                  "the Camera icon, selected frustum gizmo and Camera inspector fields draw through the editor renderer");
        }
        {
            const Rect icon = uiWs.SceneObjectViewportRect(cp, cameraId);
            moveTo(icon.center().x, icon.center().y);
            check(icon.w > 1.0f && icon.h > 1.0f && uiWs.HoverSceneObjectId() == cameraId,
                  "a camera draws a hoverable Camera icon at its world position in the 3D viewport");
        }

        // ---- Projection dropdown -------------------------------------------
        check(chooseOption(ScenePropertyField::CameraProjection, 1) &&
                  uiCamera().projection == SceneCameraProjection::Orthographic &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraFieldOfView).empty() &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraOrthographicSize).w >
                      1.0f &&
                  historyLabel() == "切换相机投影",
              "Projection offers 正交, which hides Field of View and reveals Orthographic Size");

        // ---- Color, numeric fields and validation -----------------------------
        check(openEditor(ScenePropertyField::CameraBackgroundColor) &&
                  uiWs.ScenePropertyEditText() == "#314D79",
              "clicking Background edits Unity's default #314D79 hex colour");
        sendText("#3366CC");
        sendKeys({GLFW_KEY_ENTER});
        check(!uiWs.ScenePropertyEditActive() && camNearly(uiCamera().backgroundColor.x, 0x33 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.y, 0x66 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.z, 0xCC / 255.0f) &&
                  historyLabel() == "修改背景颜色",
              "typing #3366CC and pressing Enter recolours the camera background and records 修改背景颜色");
        check(openEditor(ScenePropertyField::CameraBackgroundColor),
              "the camera background colour can be edited again");
        sendText("#FF0000");
        check(camNearly(uiCamera().backgroundColor.x, 1.0f) &&
                  camNearly(uiCamera().backgroundColor.y, 0.0f),
              "a valid camera background colour applies live while typing");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!uiWs.ScenePropertyEditActive() && camNearly(uiCamera().backgroundColor.x, 0x33 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.z, 0xCC / 255.0f),
              "Esc cancels a background colour edit and restores the previous colour");
        check(setText(ScenePropertyField::CameraOrthographicSize, "7.5") &&
                  camNearly(uiCamera().orthographicSize, 7.5f) &&
                  historyLabel() == "修改正交大小" &&
                  setText(ScenePropertyField::CameraOrthographicSize, "0") &&
                  camNearly(uiCamera().orthographicSize, 7.5f),
              "Orthographic Size is editable, records 修改正交大小, and rejects zero");
        check(chooseOption(ScenePropertyField::CameraProjection, 0) &&
                  uiCamera().projection == SceneCameraProjection::Perspective &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraFieldOfView).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraOrthographicSize).empty(),
              "switching back to 透视 reveals Field of View and hides Orthographic Size");
        check(setText(ScenePropertyField::CameraFieldOfView, "75") &&
                  camNearly(uiCamera().fieldOfView, 75.0f) && historyLabel() == "修改视野",
              "Field of View is editable and records 修改视野");
        check(setText(ScenePropertyField::CameraFieldOfView, "200") &&
                  camNearly(uiCamera().fieldOfView, 75.0f),
              "a Field of View outside 1..179 is rejected and restores the previous value");
        check(setText(ScenePropertyField::CameraNearClipPlane, "0.25") &&
                  camNearly(uiCamera().nearClipPlane, 0.25f) &&
                  historyLabel() == "修改相机近裁剪面" &&
                  setText(ScenePropertyField::CameraFarClipPlane, "250") &&
                  camNearly(uiCamera().farClipPlane, 250.0f) &&
                  historyLabel() == "修改相机远裁剪面",
              "Near and Far clipping planes are editable and record 修改相机近裁剪面 / 修改相机远裁剪面");
        check(setText(ScenePropertyField::CameraNearClipPlane, "300") &&
                  camNearly(uiCamera().nearClipPlane, 0.25f) &&
                  setText(ScenePropertyField::CameraFarClipPlane, "0.1") &&
                  camNearly(uiCamera().farClipPlane, 250.0f),
              "Near >= Far and Far <= Near are rejected without changing the clipping planes");
        check(setText(ScenePropertyField::CameraViewportX, "0.1") &&
                  setText(ScenePropertyField::CameraViewportY, "0.2") &&
                  setText(ScenePropertyField::CameraViewportWidth, "0.75") &&
                  setText(ScenePropertyField::CameraViewportHeight, "0.5") &&
                  camNearly(uiCamera().rect.x, 0.1f) && camNearly(uiCamera().rect.y, 0.2f) &&
                  camNearly(uiCamera().rect.width, 0.75f) &&
                  camNearly(uiCamera().rect.height, 0.5f) &&
                  historyLabel() == "修改视口矩形",
              "Viewport Rect X / Y / Width / Height are editable normalized floats and record 修改视口矩形");
        check(setText(ScenePropertyField::CameraViewportWidth, "0") &&
                  camNearly(uiCamera().rect.width, 0.75f) &&
                  setText(ScenePropertyField::CameraViewportX, "1.2") &&
                  camNearly(uiCamera().rect.x, 0.1f),
              "viewport values outside 0..1 and a zero viewport width are rejected and restored");
        {
            const int historyBeforeEsc = uiWs.SceneHistoryIndex(cp);
            const bool editingNear = editText(ScenePropertyField::CameraNearClipPlane, "0.5");
            const bool liveNear = camNearly(uiCamera().nearClipPlane, 0.5f);
            sendKeys({GLFW_KEY_ESCAPE});
            check(editingNear && liveNear && !uiWs.ScenePropertyEditActive() &&
                      camNearly(uiCamera().nearClipPlane, 0.25f) &&
                      uiWs.SceneHistoryIndex(cp) == historyBeforeEsc,
                  "camera numeric fields apply live while typing and Esc restores the exact previous value without a history entry");
        }

        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!uiWs.SceneDirty(cp) && uiWs.PanelTitleAt(0) == "camera-sphere-ui.iscene",
              "Ctrl+S saves the edited camera and clears the dirty marker");
        {
            std::ifstream in(cameraUiScene, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            const std::string saved = buffer.str();
            check(saved.find("\"name\": \"相机\"") != std::string::npos &&
                      saved.find("\"type\": \"Camera\"") != std::string::npos &&
                      saved.find("\"components\": [\n        \"Transform\",\n        \"Camera\"\n      ]") !=
                          std::string::npos &&
                      saved.find("\"backgroundColor\": [") != std::string::npos &&
                      saved.find("\"projection\": \"Perspective\"") != std::string::npos &&
                      saved.find("\"fieldOfView\": 75") != std::string::npos &&
                      saved.find("\"orthographicSize\": 7.5") != std::string::npos &&
                      saved.find("\"nearClipPlane\": 0.25") != std::string::npos &&
                      saved.find("\"farClipPlane\": 250") != std::string::npos &&
                      saved.find("\"clearFlags\"") == std::string::npos &&
                      saved.find("\"cullingMask\"") == std::string::npos &&
                      saved.find("\"depth\"") == std::string::npos &&
                      saved.find("\"renderingPath\"") == std::string::npos &&
                      saved.find("\"allowHDR\"") == std::string::npos &&
                      saved.find("\"allowMSAA\"") == std::string::npos &&
                      saved.find("\"occlusionCulling\"") == std::string::npos,
                  "the saved .iscene stores the edited Camera inside components: [Transform, Camera] with only the kept camera fields");
        }

        // ---- Viewport right-click -> 添加 flyout also creates a fresh camera ----
        rightClickAt(viewX, viewY);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "添加",
              "right-clicking the viewport reopens the scene context menu for the camera shape test");
        {
            const Rect addItem = uiWs.ActionMenuItemRect(0);
            moveTo(addItem.center().x, addItem.center().y);
            check(uiWs.ActionSubmenuOpen() && uiWs.ActionSubmenuLabelAt(0) == "空物体" &&
                      uiWs.ActionSubmenuLabelAt(1) == "光源" &&
                      uiWs.ActionSubmenuLabelAt(2) == "形状" &&
                      uiWs.ActionSubmenuLabelAt(3) == "相机" &&
                      uiWs.ActionSubmenuLabelAt(4) == "平面",
                  "the viewport 添加 flyout lists the ungrouped 相机 alongside 空物体");
            const Rect cameraChoice = uiWs.ActionSubmenuItemRect(3);
            clickAt(cameraChoice.center().x, cameraChoice.center().y);
        }
        const int cameraSecond = uiWs.ActiveObjectId(cp);
        check(cameraSecond >= 0 && cameraSecond != cameraId &&
                  uiWs.SceneObjectName(cp, cameraSecond) == "相机.001" &&
                  uiWs.SceneObjectCount(cp) == 2 &&
                  uiWs.SceneObjectComponentCount(cp, cameraSecond) == 2 &&
                  camNearly(uiCamera().fieldOfView, 60.0f) &&
                  camNearly(uiCamera().nearClipPlane, 0.3f) && uiWs.SceneDirty(cp) &&
                  historyLabel() == "添加相机",
              "choosing 相机 from the viewport right-click menu adds another uniquely named default camera");

        // ---- 形状 -> 球体 through the new-object menu ---------------------------
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "空物体" &&
                  uiWs.ActionMenuLabelAt(1) == "光源" &&
                  uiWs.ActionMenuLabelAt(2) == "形状" &&
                  uiWs.ActionMenuLabelAt(3) == "相机" &&
                  uiWs.ActionMenuLabelAt(4) == "平面",
              "the new-object chooser is ready to add a sphere from the 形状 category");
        {
            const Rect shapeCategory = uiWs.ActionMenuItemRect(2);
            moveTo(shapeCategory.center().x, shapeCategory.center().y);
            check(uiWs.ActionSubmenuOpen() && uiWs.ActionSubmenuLabelAt(0) == "正方体" &&
                      uiWs.ActionSubmenuLabelAt(1) == "球体" &&
                      uiWs.ActionSubmenuLabelAt(2) == "圆柱体" &&
                      uiWs.ActionSubmenuLabelAt(3) == "圆锥体" &&
                      uiWs.ActionSubmenuLabelAt(4).empty() && !uiWs.ActionChildMenuOpen(),
                  "hovering 形状 opens its flyout listing 正方体 / 球体 / 圆柱体 / 圆锥体");
            const Rect sphereChoice = uiWs.ActionSubmenuItemRect(1);
            clickAt(sphereChoice.center().x, sphereChoice.center().y);
        }
        const int sphereUi = uiWs.ActiveObjectId(cp);
        const SceneMesh uiSphereMesh = uiWs.SceneObjectMesh(cp, sphereUi);
        bool uiSphereTriangles = uiSphereMesh.polygons.size() == 960u;
        for (const std::vector<uint32_t>& face : uiSphereMesh.polygons) {
            uiSphereTriangles = uiSphereTriangles && face.size() == 3;
        }
        check(sphereUi >= 0 && sphereUi != cameraSecond &&
                  uiWs.SceneObjectName(cp, sphereUi) == "球体" &&
                  uiWs.SceneObjectCount(cp) == 3 &&
                  uiWs.SceneObjectComponentCount(cp, sphereUi) == 3 &&
                  uiWs.SceneObjectHasMesh(cp, sphereUi) &&
                  uiWs.SceneObjectHasMeshRenderer(cp, sphereUi) &&
                  !uiWs.SceneObjectHasCamera(cp, sphereUi) &&
                  !uiWs.SceneObjectHasLight(cp, sphereUi) && uiSphereMesh.vertices.size() == 482u &&
                  uiSphereTriangles && uiWs.SceneDirty(cp) && historyLabel() == "添加球体",
              "choosing 球体 from 形状 creates a selected 球体 with Transform + Mesh + Mesh Renderer built from 482 vertices and 960 triangles, recording 添加球体");
        {
            const Rect sphereIcon = uiWs.SceneObjectViewportRect(cp, sphereUi);
            // The two cameras sit at the origin too, so probe the visible
            // surface slightly off-centre, outside their on-top marker radius
            // (12 px) but inside the projected sphere silhouette.
            moveTo(sphereIcon.center().x + 16.0f, sphereIcon.center().y);
            check(sphereIcon.w > 1.0f && uiWs.HoverSceneObjectId() == sphereUi,
                  "the new triangle sphere is shaded and pickable in the 3D viewport");
        }
        {
            DrawList sphereProbe;
            uiWs.Draw(sphereProbe);
            check(!sphereProbe.Vertices().empty() && !sphereProbe.Commands().empty(),
                  "the triangle sphere draws through the real textured raster path without errors");
        }
        sendKeys({GLFW_KEY_S}, true, false, false);
        {
            std::ifstream in(cameraUiScene, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            const std::string saved = buffer.str();
            check(!uiWs.SceneDirty(cp) &&
                      saved.find("\"name\": \"球体\"") != std::string::npos &&
                      saved.find("\"type\": \"Sphere\"") != std::string::npos &&
                      saved.find("\"name\": \"相机.001\"") != std::string::npos &&
                      saved.find("\"polygons\": [") != std::string::npos,
                  "Ctrl+S persists the triangle sphere alongside both cameras in the scene file");
        }
    }
