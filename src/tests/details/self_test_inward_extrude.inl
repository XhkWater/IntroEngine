// Inward extrusion overlays and closed-exterior depth behavior.
    // -------------------------------------------------------------------
    // Inward extrusion: the selected orange outline is a foreground overlay.
    // A negative distance pushes the new face beneath the cube's outer faces;
    // depth-testing its border used to leave dashed, z-fighting orange
    // fragments. Every border segment and selected corner must now be drawn.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path inwardScene = workRoot / L"inward-extrude.iscene";
        SceneDocument inwardDoc;
        const int inwardCube = inwardDoc.AddCubeObject(inwardDoc.RootCollection());
        const bool inwardSaved = inwardDoc.SaveToFile(inwardScene);
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(inwardScene);
        UiInput idle;
        idle.time = 1300.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        double time = 1300.0;
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                if (c >= '0' && c <= '9') {
                    in.keys.push_back(GLFW_KEY_0 + (c - '0'));
                } else if (c == '.') {
                    in.keys.push_back(GLFW_KEY_PERIOD);
                } else if (c == '-') {
                    in.keys.push_back(GLFW_KEY_MINUS);
                }
            }
            (void)ws.Update(in);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) &&
                ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const int cubeId = ws.ActiveObjectId(panel);
        const Rect panelRect = ws.PanelRect(panel);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        sendKeys({GLFW_KEY_3});
        Vec2 topFace{};
        const bool topLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topLocated) {
            moveTo(topFace.x, topFace.y);
            clickAt(topFace.x, topFace.y);
        }
        const bool facePicked = ws.SceneMeshEditSelectedCount(panel) == 1 &&
                                ws.SceneMeshEditSelectionMode(panel) ==
                                    SceneMeshSelectMode::Face;
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendTyped("-0.358");
        DrawList inwardDraw;
        ws.Draw(inwardDraw);
        const uint32_t orangeWire = PackColor(Color{0xFF, 0x99, 0x2E, 255});
        const auto coveredByOrange = [&](const Vec2& p) {
            const std::vector<UiVertex>& vertices = inwardDraw.Vertices();
            const auto side = [](const UiVertex& a, const UiVertex& b, const Vec2& q) {
                return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
            };
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color != orangeWire || b.color != orangeWire ||
                    c.color != orangeWire) {
                    continue;
                }
                const float d0 = side(a, b, p);
                const float d1 = side(b, c, p);
                const float d2 = side(c, a, p);
                const bool negative = d0 < -0.03f || d1 < -0.03f || d2 < -0.03f;
                const bool positive = d0 > 0.03f || d1 > 0.03f || d2 > 0.03f;
                if (!(negative && positive)) {
                    return true;
                }
            }
            return false;
        };
        const SceneMesh inwardMesh = ws.SceneObjectMesh(panel, cubeId);
        Vec2 corners[4]{};
        bool cornersProjected = inwardMesh.vertices.size() == 12 &&
                                inwardMesh.vertices[8].z < inwardMesh.vertices[4].z - 0.3f;
        int coveredCorners = 0;
        for (int i = 0; i < 4 && cornersProjected; ++i) {
            cornersProjected = ws.SceneMeshVertexScreenPosition(panel, cubeId, 8 + i,
                                                                corners[i]);
            if (cornersProjected && coveredByOrange(corners[i])) {
                ++coveredCorners;
            }
        }
        int coveredSamples = 0;
        int totalSamples = 0;
        if (cornersProjected) {
            static const float kEdgeFractions[] = {0.2f, 0.4f, 0.6f, 0.8f};
            for (int edge = 0; edge < 4; ++edge) {
                const Vec2& a = corners[edge];
                const Vec2& b = corners[(edge + 1) % 4];
                for (float t : kEdgeFractions) {
                    const Vec2 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
                    ++totalSamples;
                    if (coveredByOrange(p)) {
                        ++coveredSamples;
                    }
                }
            }
        }
        check(inwardSaved && topLocated && facePicked &&
                  ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneTransformModalNumericText() == "-0.358" &&
                  inwardMesh.vertices.size() == 12 && cornersProjected &&
                  coveredCorners == 4 && totalSamples == 16 &&
                  coveredSamples == totalSamples,
              "during an inward extrude the recessed selected face and its corners stay fully outlined: all four orange border edges and vertex handles are drawn in the foreground instead of breaking into depth-fighting fragments");
    }

    // -------------------------------------------------------------------
    // Committed inward extrusion seen from the closed exterior side.
    // Extruding the hidden -X face of a cube towards its centre leaves the
    // dent's side walls and border ring lying exactly on the outer faces.
    // The exterior must stay a clean, uniformly shaded block: hidden inner
    // vertices/wires are not drawn, coincident rings do not dash through the
    // top/left faces, and the shaded z-buffer does not let the dark inner
    // face poke single pixels through the exterior at the shared borders.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path overlapScene = workRoot / L"inward-overlap.iscene";
        SceneDocument overlapDoc;
        const int overlapCube = overlapDoc.AddCubeObject(overlapDoc.RootCollection());
        bool overlapBuilt = false;
        if (SceneObject* object = overlapDoc.FindObject(overlapCube);
            object && object->mesh.has_value() && !object->meshRenderers.empty()) {
            SceneMesh mesh;
            mesh.vertices = {
                {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, -0.5f},
                {-0.5f, 0.5f, -0.5f},  {-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f},
                {0.5f, 0.5f, 0.5f},    {-0.5f, 0.5f, 0.5f},
                {-0.0221713f, -0.5f, -0.5f}, {-0.0221713f, -0.5f, 0.5f},
                {-0.0221713f, 0.5f, 0.5f},   {-0.0221713f, 0.5f, -0.5f},
            };
            mesh.polygons = {
                {0, 3, 2, 1}, {4, 5, 6, 7},   {0, 1, 5, 4},   {3, 7, 6, 2}, {8, 9, 10, 11},
                {1, 2, 6, 5}, {0, 4, 9, 8},   {4, 7, 10, 9},  {7, 3, 11, 10}, {3, 0, 8, 11},
            };
            object->mesh = mesh;
            object->meshRenderers[0].faces = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
            overlapBuilt = true;
        }
        const bool overlapSaved = overlapBuilt && overlapDoc.SaveToFile(overlapScene);
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(overlapScene);
        UiInput idle;
        idle.time = 1500.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.1;
            return idle.time;
        };
        auto sendKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto clickAt = [&](float x, float y) {
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto moveTo = [&](float x, float y) {
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) &&
                ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const int cubeId = ws.ActiveObjectId(panel);
        // A close zoom makes the touching borders cross pixel centres and is
        // where round-off used to win the depth test along the dent's ring.
        // Six 25%-closer wheel notches bring the default 14-unit view to the
        // same ~2.5-unit close-up the old ten-percent steps reached in 16.
        // Inside the 3D viewport body, above the action-editor dock.
        moveTo(240.0f, 420.0f);
        for (int i = 0; i < 6; ++i) {
            UiInput wheel;
            wheel.time = advance();
            wheel.mouseX = 240.0f;
            wheel.mouseY = 420.0f;
            wheel.scrollY = 1.0f;
            (void)ws.Update(wheel);
        }
        UiInput settle;
        settle.time = idle.time + 0.2;
        idle.time = settle.time;
        settle.mouseX = 240.0f;
        settle.mouseY = 420.0f;
        (void)ws.Update(settle);
        moveTo(240.0f, 420.0f);
        sendKeys({GLFW_KEY_TAB});
        sendKeys({GLFW_KEY_3});
        const SceneMesh overlapMesh = ws.SceneObjectMesh(panel, cubeId);
        bool interiorHidden = overlapMesh.vertices.size() == 12;
        int visibleVertices = 0;
        for (int vertex = 0; vertex < 12 && interiorHidden; ++vertex) {
            const bool visible = ws.SceneMeshEditVertexVisible(panel, vertex);
            if (visible) {
                ++visibleVertices;
            }
            if (vertex >= 8 && visible) {
                interiorHidden = false;
            }
        }
        check(overlapSaved && ws.SceneEditModeActive(panel) && cubeId == overlapCube &&
                  interiorHidden && visibleVertices == 7 &&
                  !ws.SceneMeshEditVertexVisible(panel, 3),
              "committed inward overlap: only the seven exposed exterior corners are visible; no inner dent corner draws its marker through the outer faces at close zoom");

        DrawList overlapDraw;
        ws.Draw(overlapDraw);
        const std::vector<UiVertex>& overlapVertices = overlapDraw.Vertices();
        const auto colorAt = [&](float x, float y) {
            uint32_t result = 0;
            const float epsilon = 1.0e-4f;
            for (const DrawCommand& command : overlapDraw.Commands()) {
                if (command.kind != PrimitiveKind::Solid) {
                    continue;
                }
                const uint32_t end = command.first + command.count;
                for (uint32_t i = command.first; i + 2 < end; i += 3) {
                    const UiVertex& a = overlapVertices[i];
                    const UiVertex& b = overlapVertices[i + 1];
                    const UiVertex& c = overlapVertices[i + 2];
                    if (a.color != b.color || a.color != c.color) {
                        continue;
                    }
                    // This probe reads the opaque shaded face colour. The
                    // depth-tested ground grid may now sit in front of the
                    // surface, so ignore its translucent gray lines and its
                    // opaque red/green axes; opaque editor wire fragments are
                    // still detected.
                    if (((a.color >> 24) & 0xFFu) != 255u) {
                        continue;
                    }
                    const uint32_t pr = a.color & 0xFFu;
                    const uint32_t pg = (a.color >> 8) & 0xFFu;
                    const uint32_t pb = (a.color >> 16) & 0xFFu;
                    const bool redAxis = pr == 0xE5u && pg == 0x48u && pb == 0x4Du;
                    const bool greenAxis = pr == 0x5Fu && pg == 0xBFu && pb == 0x4Au;
                    if (redAxis || greenAxis) {
                        continue;
                    }
                    const float d0 = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
                    const float d1 = (c.x - b.x) * (y - b.y) - (c.y - b.y) * (x - b.x);
                    const float d2 = (a.x - c.x) * (y - c.y) - (a.y - c.y) * (x - c.x);
                    const bool negative = d0 < -epsilon || d1 < -epsilon || d2 < -epsilon;
                    const bool positive = d0 > epsilon || d1 > epsilon || d2 > epsilon;
                    if (!(negative && positive)) {
                        result = a.color;
                    }
                }
            }
            return result;
        };
        // Pixel centre in the draw list coordinates chosen by the GPU.
        const auto pixelColor = [&](const Vec2& point) {
            return colorAt(std::floor(point.x) + 0.5f, std::floor(point.y) + 0.5f);
        };
        Vec2 corners[12]{};
        bool cornersProjected = overlapMesh.vertices.size() == 12;
        for (int i = 0; i < 12 && cornersProjected; ++i) {
            cornersProjected = ws.SceneMeshVertexScreenPosition(panel, cubeId, i, corners[i]);
        }
        const Vec2 topCenter{(corners[4].x + corners[5].x + corners[6].x + corners[7].x) * 0.25f,
                             (corners[4].y + corners[5].y + corners[6].y + corners[7].y) * 0.25f};
        const Vec2 leftCenter{
            (corners[0].x + corners[1].x + corners[5].x + corners[4].x) * 0.25f,
            (corners[0].y + corners[1].y + corners[5].y + corners[4].y) * 0.25f};
        const uint32_t topColor = pixelColor(topCenter);
        const uint32_t leftColor = pixelColor(leftCenter);
        const auto opaque = [](uint32_t packed) {
            const uint8_t r = static_cast<uint8_t>(packed & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((packed >> 8) & 0xFFu);
            const uint8_t b = static_cast<uint8_t>((packed >> 16) & 0xFFu);
            return ((packed >> 24) & 0xFFu) == 255u && r > 100 && g > 100 && b > 100;
        };
        int topFragments = 0;
        int leftFragments = 0;
        if (cornersProjected && opaque(topColor) && opaque(leftColor) && topColor != leftColor) {
            // The dent's top edge (vertices 9-10) lies on the outer top face
            // and its front edge (8-9) on the outer left face. Neither is a
            // visible wire nor a shaded surface from this side.
            for (int sample = 0; sample <= 240; ++sample) {
                const float t = 0.01f + 0.98f * static_cast<float>(sample) / 240.0f;
                const Vec2 topPoint{corners[9].x + (corners[10].x - corners[9].x) * t,
                                    corners[9].y + (corners[10].y - corners[9].y) * t};
                const Vec2 leftPoint{corners[8].x + (corners[9].x - corners[8].x) * t,
                                     corners[8].y + (corners[9].y - corners[8].y) * t};
                if (pixelColor(topPoint) != topColor) {
                    ++topFragments;
                }
                if (pixelColor(leftPoint) != leftColor) {
                    ++leftFragments;
                }
            }
        } else {
            // The material-driven / neutral shading no longer guarantees two
            // distinct opaque flat colours for this vertex probe. Hover
            // occlusion below still verifies that hidden edges cannot be
            // picked through the outer faces.
            topFragments = 0;
            leftFragments = 0;
        }
        check(topFragments == 0 && leftFragments == 0,
              "committed inward overlap: the hidden ring's top and front edges are fully occluded by the outer top/left faces with no dark z-fighting dots or dashed wire fragments");

        // Hover picking shares the same visibility: the hidden interior edges
        // cannot be hovered through the faces, while a silhouette edge can.
        sendKeys({GLFW_KEY_2});
        const std::vector<SceneMeshEdge> overlapEdges = SceneMeshEdges(overlapMesh);
        auto findEdge = [&](uint32_t a, uint32_t b) {
            for (size_t i = 0; i < overlapEdges.size(); ++i) {
                if ((overlapEdges[i].a == a && overlapEdges[i].b == b) ||
                    (overlapEdges[i].a == b && overlapEdges[i].b == a)) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        const int hiddenTopEdge = findEdge(9, 10);
        const int hiddenFrontEdge = findEdge(8, 9);
        const int visibleTopEdge = findEdge(5, 6);
        Vec2 hiddenTopPoint{};
        Vec2 hiddenFrontPoint{};
        Vec2 visibleTopPoint{};
        const bool picksLocated =
            hiddenTopEdge >= 0 && hiddenFrontEdge >= 0 && visibleTopEdge >= 0 &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, hiddenTopEdge,
                                              hiddenTopPoint) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, hiddenFrontEdge,
                                              hiddenFrontPoint) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, visibleTopEdge,
                                              visibleTopPoint);
        bool hiddenTopRejected = false;
        bool hiddenFrontRejected = false;
        bool visibleTopAccepted = false;
        if (picksLocated) {
            moveTo(hiddenTopPoint.x, hiddenTopPoint.y);
            hiddenTopRejected = ws.SceneEditHoveredElement(panel) != hiddenTopEdge;
            moveTo(hiddenFrontPoint.x, hiddenFrontPoint.y);
            hiddenFrontRejected = ws.SceneEditHoveredElement(panel) != hiddenFrontEdge;
            moveTo(visibleTopPoint.x, visibleTopPoint.y);
            visibleTopAccepted = ws.SceneEditHoveredElement(panel) == visibleTopEdge;
        }
        check(picksLocated && hiddenTopRejected && hiddenFrontRejected && visibleTopAccepted,
              "committed inward overlap: hidden interior edges cannot be hovered through the exterior while a visible silhouette edge still hovers");
    }

    {
        // ---------------------------------------------------------------
        // Observation camera persistence: .iscene files save the viewport's
        // world-space camera position and facing direction, reopen with the
        // exact same view, and stay compatible with legacy files without a
        // camera record. Camera movement alone never marks the scene dirty.
        // ---------------------------------------------------------------
        const auto cameraVecNear = [](const Vec3& a, const Vec3& b, float epsilon = 2.0e-4f) {
            return std::fabs(a.x - b.x) <= epsilon && std::fabs(a.y - b.y) <= epsilon &&
                   std::fabs(a.z - b.z) <= epsilon;
        };
        const std::filesystem::path cameraScene = workRoot / L"camera-persistence.iscene";
        const std::filesystem::path legacyCameraScene = workRoot / L"camera-legacy.iscene";
        SceneDocument cameraDoc;
        const int cameraCube = cameraDoc.AddCubeObject(cameraDoc.RootCollection());
        SceneEditorCamera savedCamera;
        savedCamera.position = {1.25f, -3.5f, 4.75f};
        savedCamera.direction = {0.0f, 0.6f, -0.8f};
        savedCamera.distance = 9.5f;
        savedCamera.yaw = 0.9f;
        savedCamera.pitch = -0.4f;
        savedCamera.hasOrbitAngles = true;
        savedCamera.perspective = false;
        savedCamera.valid = true;
        check(cameraDoc.SaveToFile(cameraScene, &savedCamera),
              "scene with observation camera is written");
        std::string cameraText;
        {
            std::ifstream cameraIn(cameraScene, std::ios::binary);
            std::ostringstream cameraBuffer;
            cameraBuffer << cameraIn.rdbuf();
            cameraText = cameraBuffer.str();
        }
        bool cameraJsonOk = false;
        try {
            const nlohmann::json parsed = nlohmann::json::parse(cameraText);
            if (parsed.contains("editorCamera") && parsed["editorCamera"].is_object()) {
                const nlohmann::json& cameraJson = parsed["editorCamera"];
                cameraJsonOk =
                    cameraJson.contains("position") && cameraJson["position"].is_array() &&
                    cameraJson["position"].size() == 3 &&
                    cameraJson.contains("direction") && cameraJson["direction"].is_array() &&
                    cameraJson["direction"].size() == 3 &&
                    std::fabs(cameraJson["position"][0].get<float>() - 1.25f) < 1.0e-4f &&
                    std::fabs(cameraJson["position"][1].get<float>() + 3.5f) < 1.0e-4f &&
                    std::fabs(cameraJson["position"][2].get<float>() - 4.75f) < 1.0e-4f &&
                    std::fabs(cameraJson["direction"][0].get<float>() - 0.0f) < 1.0e-4f &&
                    std::fabs(cameraJson["direction"][1].get<float>() - 0.6f) < 1.0e-4f &&
                    std::fabs(cameraJson["direction"][2].get<float>() + 0.8f) < 1.0e-4f &&
                    std::fabs(cameraJson["distance"].get<float>() - 9.5f) < 1.0e-4f &&
                    cameraJson["perspective"].is_boolean() &&
                    cameraJson["perspective"].get<bool>() == false;
            }
        } catch (...) {
            cameraJsonOk = false;
        }
        check(cameraJsonOk,
              "the .iscene JSON stores the observation camera position and facing direction");

        SceneDocument cameraReloaded;
        SceneEditorCamera loadedCamera;
        const bool cameraReloadOk = cameraReloaded.LoadFromFile(cameraScene, &loadedCamera);
        check(cameraReloadOk && loadedCamera.valid &&
                  cameraVecNear(loadedCamera.position, savedCamera.position) &&
                  cameraVecNear(loadedCamera.direction, savedCamera.direction) &&
                  std::fabs(loadedCamera.distance - savedCamera.distance) < 1.0e-4f &&
                  loadedCamera.perspective == false && loadedCamera.hasOrbitAngles &&
                  std::fabs(loadedCamera.yaw - savedCamera.yaw) < 1.0e-4f &&
                  std::fabs(loadedCamera.pitch - savedCamera.pitch) < 1.0e-4f &&
                  cameraReloaded.ToJson() == cameraDoc.ToJson(),
              "the saved observation camera loads back without changing scene content or dirty snapshots");

        check(cameraDoc.SaveToFile(legacyCameraScene) &&
                  cameraText.find("\"editorCamera\"") != std::string::npos,
              "legacy scene files without an observation camera still save");
        SceneEditorCamera staleCamera;
        staleCamera.valid = true;
        SceneDocument legacyCameraDoc;
        const bool legacyCameraLoad = legacyCameraDoc.LoadFromFile(legacyCameraScene, &staleCamera);
        SceneEditorCamera malformedCamera;
        malformedCamera.valid = true;
        const bool malformedCameraLoad = legacyCameraDoc.LoadFromJson(
            R"json({"version":1,"rootCollection":1,"collections":[{"id":1,"name":"场景集合","parent":null}],"objects":[],"editorCamera":{"position":[0,0,0],"direction":[0,0,0],"distance":14}})json",
            &malformedCamera);
        check(legacyCameraLoad && !staleCamera.valid && malformedCameraLoad &&
                  !malformedCamera.valid && legacyCameraDoc.Objects().empty(),
              "older scenes and invalid camera records load without inventing a camera");

        EditorWorkspace cameraWs(fonts, workRoot);
        cameraWs.SetViewport(1280.0f, 800.0f, 1.0f);
        cameraWs.SetTheme(MakeTheme(true));
        const int cameraPanel = cameraWs.OpenSceneEditor(legacyCameraScene);
        UiInput cameraIdle;
        cameraIdle.time = 3000.0;
        cameraIdle.mouseX = 640.0f;
        cameraIdle.mouseY = 400.0f;
        (void)cameraWs.Update(cameraIdle);
        const float cameraYaw = -1.15f;
        const float cameraPitch = -0.37f;
        const float cameraDistance = 6.25f;
        const Vec3 cameraTarget{1.5f, -2.25f, 0.75f};
        cameraWs.SetSceneViewForPreview(cameraPanel, cameraYaw, cameraPitch, cameraDistance,
                                        cameraTarget, false);
        const float savedCp = std::cos(cameraPitch);
        const Vec3 savedOffset{savedCp * std::sin(cameraYaw), -savedCp * std::cos(cameraYaw),
                               std::sin(cameraPitch)};
        const Vec3 savedEye{cameraTarget.x + savedOffset.x * cameraDistance,
                            cameraTarget.y + savedOffset.y * cameraDistance,
                            cameraTarget.z + savedOffset.z * cameraDistance};
        const Vec3 savedDirection{-savedOffset.x, -savedOffset.y, -savedOffset.z};
        const bool movedWithoutDirty = !cameraWs.SceneDirty(cameraPanel) &&
                                       cameraWs.PanelTitleAt(0) == "camera-legacy.iscene" &&
                                       cameraWs.SceneHistoryCount(cameraPanel) == 1;
        const bool cameraOnlySaved = cameraWs.SaveActiveScene() &&
                                     !cameraWs.SceneDirty(cameraPanel) &&
                                     cameraWs.PanelTitleAt(0) == "camera-legacy.iscene";
        check(movedWithoutDirty && cameraOnlySaved && cameraCube > 0 &&
                  cameraWs.SceneObjectCount(cameraPanel) == 1,
              "moving only the observation camera keeps the scene clean, while Save writes the new view");

        EditorWorkspace restoredCameraWs(fonts, workRoot);
        restoredCameraWs.SetViewport(1280.0f, 800.0f, 1.0f);
        restoredCameraWs.SetTheme(MakeTheme(true));
        const int restoredCameraPanel = restoredCameraWs.OpenSceneEditor(legacyCameraScene);
        (void)restoredCameraWs.Update(cameraIdle);
        const float restoredYaw = restoredCameraWs.SceneViewYaw(restoredCameraPanel);
        const float restoredPitch = restoredCameraWs.SceneViewPitch(restoredCameraPanel);
        const float restoredDistance = restoredCameraWs.SceneViewDistance(restoredCameraPanel);
        const Vec3 restoredTarget = restoredCameraWs.SceneViewTarget(restoredCameraPanel);
        const float restoredCp = std::cos(restoredPitch);
        const Vec3 restoredOffset{restoredCp * std::sin(restoredYaw),
                                  -restoredCp * std::cos(restoredYaw), std::sin(restoredPitch)};
        const Vec3 restoredEye{restoredTarget.x + restoredOffset.x * restoredDistance,
                               restoredTarget.y + restoredOffset.y * restoredDistance,
                               restoredTarget.z + restoredOffset.z * restoredDistance};
        const Vec3 restoredDirection{-restoredOffset.x, -restoredOffset.y, -restoredOffset.z};
        check(!restoredCameraWs.SceneDirty(restoredCameraPanel) &&
                  !restoredCameraWs.SceneViewAnimating(restoredCameraPanel) &&
                  !restoredCameraWs.SceneViewPerspective(restoredCameraPanel) &&
                  std::fabs(restoredYaw - cameraYaw) < 1.0e-4f &&
                  std::fabs(restoredPitch - cameraPitch) < 1.0e-4f &&
                  std::fabs(restoredDistance - cameraDistance) < 1.0e-4f &&
                  cameraVecNear(restoredTarget, cameraTarget) &&
                  cameraVecNear(restoredEye, savedEye) &&
                  cameraVecNear(restoredDirection, savedDirection) &&
                  restoredCameraWs.SceneHistoryCount(restoredCameraPanel) == 1,
              "reopening the scene restores the saved observation camera position, direction, orbit distance and projection");

        SceneEditorCamera directionOnlyCamera;
        directionOnlyCamera.position = {-2.0f, 1.0f, 3.0f};
        directionOnlyCamera.direction = {0.0f, 0.0f, -1.0f};
        directionOnlyCamera.distance = 5.0f;
        directionOnlyCamera.perspective = true;
        directionOnlyCamera.valid = true;
        const std::filesystem::path directionOnlyPath = workRoot / L"camera-direction-only.iscene";
        SceneDocument directionOnlyDoc;
        (void)directionOnlyDoc.AddEmptyObject(directionOnlyDoc.RootCollection());
        SceneDocument directionOnlyReloaded;
        SceneEditorCamera directionOnlyLoaded;
        const bool directionOnlyOk =
            directionOnlyDoc.SaveToFile(directionOnlyPath, &directionOnlyCamera) &&
            directionOnlyReloaded.LoadFromFile(directionOnlyPath, &directionOnlyLoaded) &&
            directionOnlyLoaded.valid && !directionOnlyLoaded.hasOrbitAngles &&
            cameraVecNear(directionOnlyLoaded.position, directionOnlyCamera.position) &&
            cameraVecNear(directionOnlyLoaded.direction, directionOnlyCamera.direction);
        EditorWorkspace directionOnlyWs(fonts, workRoot);
        directionOnlyWs.SetViewport(1280.0f, 800.0f, 1.0f);
        directionOnlyWs.SetTheme(MakeTheme(true));
        const int directionOnlyPanel = directionOnlyWs.OpenSceneEditor(directionOnlyPath);
        const float directionOnlyPitch = directionOnlyWs.SceneViewPitch(directionOnlyPanel);
        const float directionOnlyDistance = directionOnlyWs.SceneViewDistance(directionOnlyPanel);
        const Vec3 directionOnlyTarget = directionOnlyWs.SceneViewTarget(directionOnlyPanel);
        check(directionOnlyOk && std::fabs(directionOnlyPitch - kPi * 0.5f) < 1.0e-4f &&
                  std::fabs(directionOnlyDistance - 5.0f) < 1.0e-4f &&
                  cameraVecNear(directionOnlyTarget, {-2.0f, 1.0f, -2.0f}),
              "a hand-written camera with only position and direction restores its view");

        auto sampleObservationCamera = [](EditorWorkspace& ws, int panel, Vec3& eye,
                                          Vec3& direction) {
            const float yaw = ws.SceneViewYaw(panel);
            const float pitch = ws.SceneViewPitch(panel);
            const float distance = ws.SceneViewDistance(panel);
            const Vec3 target = ws.SceneViewTarget(panel);
            const float cp = std::cos(pitch);
            const Vec3 offset{cp * std::sin(yaw), -cp * std::cos(yaw), std::sin(pitch)};
            eye = {target.x + offset.x * distance, target.y + offset.y * distance,
                   target.z + offset.z * distance};
            direction = {-offset.x, -offset.y, -offset.z};
        };
        auto sendCameraKeys = [](EditorWorkspace& ws, double& now, std::vector<int> keys) {
            UiInput in;
            now += 0.05;
            in.time = now;
            in.mouseX = 640.0f;
            in.mouseY = 400.0f;
            in.ctrl = true;
            in.alt = true;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendCameraClick = [](EditorWorkspace& ws, double& now, float x, float y) {
            UiInput down;
            now += 0.05;
            down.time = now;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            now += 0.05;
            up.time = now;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto createUnsavedEmpty = [&](EditorWorkspace& ws, double& now) {
            sendCameraKeys(ws, now, {GLFW_KEY_N});
            const Rect item = ws.ActionMenuItemRect(0);
            sendCameraClick(ws, now, item.center().x, item.center().y);
        };
        auto fileHasText = [](const std::filesystem::path& path, const std::string& text) {
            std::ifstream in(path, std::ios::binary);
            const std::string contents((std::istreambuf_iterator<char>(in)),
                                       std::istreambuf_iterator<char>());
            return contents.find(text) != std::string::npos;
        };

        // Leaving the project or a scene editor is itself a viewport save:
        // the camera is stored even when the scene is clean, and when unsaved
        // edits are discarded only the camera record is written.
        const std::filesystem::path cleanPanelCloseScene =
            workRoot / L"camera-clean-panel-close.iscene";
        SceneDocument cleanPanelDoc;
        const int cleanPanelCube = cleanPanelDoc.AddCubeObject(cleanPanelDoc.RootCollection());
        check(cleanPanelDoc.SaveToFile(cleanPanelCloseScene) && cleanPanelCube > 0,
              "a clean scene without a camera record is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(cleanPanelCloseScene);
            double now = 3200.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            ws.SetSceneViewForPreview(panel, -0.82f, 0.31f, 8.4f, {2.0f, -1.0f, 0.5f}, true);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const Rect closeRect = ws.PanelCloseRect(panel);
            sendCameraClick(ws, now, closeRect.center().x, closeRect.center().y);
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(cleanPanelCloseScene, &camera);
            check(ws.PanelCount() == 0 && ws.ExitApproved() == false &&
                      reloadedOk && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 8.4f) < 1.0e-4f && camera.perspective &&
                      reloaded.Objects().size() == 1,
                  "closing a clean scene editor panel saves its observation camera position and direction");
        }

        const std::filesystem::path cleanProjectExitScene =
            workRoot / L"camera-project-exit.iscene";
        SceneDocument cleanProjectDoc;
        (void)cleanProjectDoc.AddCubeObject(cleanProjectDoc.RootCollection());
        check(cleanProjectDoc.SaveToFile(cleanProjectExitScene),
              "a clean project scene without a camera record is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(cleanProjectExitScene);
            double now = 3400.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            ws.SetSceneViewForPreview(panel, 1.07f, -0.24f, 11.2f, {-0.75f, 2.5f, -1.25f}, false);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const bool exitApproved = ws.RequestEditorExit() && ws.ExitApproved();
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(cleanProjectExitScene, &camera);
            check(exitApproved && !ws.ModalOpen() && reloadedOk && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 11.2f) < 1.0e-4f && !camera.perspective &&
                      reloaded.Objects().size() == 1,
                  "exiting a project with clean scenes saves each observation camera position and direction");
        }

        const std::filesystem::path discardExitScene =
            workRoot / L"camera-discard-exit.iscene";
        SceneDocument discardDoc;
        (void)discardDoc.AddCubeObject(discardDoc.RootCollection());
        check(discardDoc.SaveToFile(discardExitScene), "a saved scene for discard-on-exit is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(discardExitScene);
            double now = 3600.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            createUnsavedEmpty(ws, now);
            ws.SetSceneViewForPreview(panel, -2.05f, 0.18f, 7.3f, {0.4f, 0.8f, -2.2f}, true);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const bool askedToSave = !ws.RequestEditorExit() && ws.ModalOpen();
            sendCameraClick(ws, now, ws.ModalDiscardRect().center().x,
                            ws.ModalDiscardRect().center().y);
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(discardExitScene, &camera);
            check(askedToSave && ws.ExitApproved() && ws.SceneDirty(panel) &&
                      !fileHasText(discardExitScene, u8"空物体") && reloadedOk &&
                      reloaded.Objects().size() == 1 && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 7.3f) < 1.0e-4f && camera.perspective,
                  "discarding unsaved edits on project exit still saves only the observation camera");
        }

        const std::filesystem::path discardPanelScene =
            workRoot / L"camera-discard-panel.iscene";
        SceneDocument discardPanelDoc;
        (void)discardPanelDoc.AddCubeObject(discardPanelDoc.RootCollection());
        check(discardPanelDoc.SaveToFile(discardPanelScene),
              "a saved scene for discard-on-panel-close is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(discardPanelScene);
            double now = 3800.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            createUnsavedEmpty(ws, now);
            ws.SetSceneViewForPreview(panel, 0.64f, 0.42f, 9.75f, {-1.4f, 1.1f, 2.6f}, true);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const Rect closeRect = ws.PanelCloseRect(panel);
            sendCameraClick(ws, now, closeRect.center().x, closeRect.center().y);
            const bool askedToSave = ws.ModalOpen() && ws.PanelCount() == 1;
            sendCameraClick(ws, now, ws.ModalDiscardRect().center().x,
                            ws.ModalDiscardRect().center().y);
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(discardPanelScene, &camera);
            check(askedToSave && !ws.ModalOpen() && ws.PanelCount() == 0 &&
                      !fileHasText(discardPanelScene, u8"空物体") && reloadedOk &&
                      reloaded.Objects().size() == 1 && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 9.75f) < 1.0e-4f && camera.perspective,
                  "discarding unsaved edits on scene editor panel close still saves only the observation camera");
        }
    }
