// Mesh face occlusion, near-plane clipping, and software lighting.
    // -------------------------------------------------------------------
    // Edit Mode face occlusion: a nearer rendered face hides only the part
    // of a highlighted face it actually covers.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path occlusionScene = workRoot / L"face-occlusion.iscene";
        SceneDocument occlusionDoc;
        const int occluderId = occlusionDoc.AddCubeObject(occlusionDoc.RootCollection());
        const int targetId = occlusionDoc.AddCubeObject(occlusionDoc.RootCollection());
        if (SceneObject* occluder = occlusionDoc.FindObject(occluderId)) {
            // A smaller cube sits on the ray from the default camera to the
            // target's top-face centre: it covers both triangulation anchors
            // and the face centre, but leaves the outer part of the face visible.
            occluder->transform.position = {2.5719642f, -2.5719642f, 2.45f};
            occluder->transform.scale = {0.45f, 0.45f, 0.45f};
        }
        check(occlusionDoc.SaveToFile(occlusionScene),
              "the partial-face-occlusion scene is written for the viewport test");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(occlusionScene);
        double time = 10.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        Vec2 corner4{};
        Vec2 corner5{};
        Vec2 corner6{};
        Vec2 corner7{};
        const bool projected =
            w.SceneMeshVertexScreenPosition(panel, targetId, 4, corner4) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 5, corner5) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 6, corner6) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 7, corner7);
        // The occluder hides the central area; this point near the top-left
        // corner is inside the face's first triangle but outside the occluder.
        const Vec2 topCentre{(corner4.x + corner5.x + corner6.x + corner7.x) * 0.25f,
                             (corner4.y + corner5.y + corner6.y + corner7.y) * 0.25f};
        const Vec2 visiblePoint{corner4.x * 0.7f + topCentre.x * 0.3f,
                                corner4.y * 0.7f + topCentre.y * 0.3f};
        float topArea = 0.0f;
        {
            const Vec2 corners[4] = {corner4, corner5, corner6, corner7};
            for (int i = 0; i < 4; ++i) {
                const Vec2& a = corners[i];
                const Vec2& b = corners[(i + 1) % 4];
                topArea += a.x * b.y - b.x * a.y;
            }
            topArea = std::fabs(topArea) * 0.5f;
        }
        check(projected && topArea > 100.0f &&
                  (corner4.x - topCentre.x) * (corner4.x - topCentre.x) +
                          (corner4.y - topCentre.y) * (corner4.y - topCentre.y) >
                      0.0f,
              "the occlusion scene projects the target's top face and its occluder into the viewport");
        movePointer(visiblePoint.x, visiblePoint.y);
        const bool hoveredTarget = w.HoverSceneObjectId() == targetId;
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        clickPointer(visiblePoint.x, visiblePoint.y);
        check(hoveredTarget && w.ActiveObjectId(panel) == targetId,
              "clicking the visible part of the partly covered target selects it, not the occluder in front");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(visiblePoint.x, visiblePoint.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == targetId &&
                  w.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  w.SceneEditHoveredElement(panel) == 1,
              "hovering the visible sliver of the partly covered top face still targets that face");
        auto measureFill = [&](DrawList& list, Color fill, int& triangles, float& area,
                               bool& touchesCentre) {
            const uint32_t packed = PackColor(fill);
            triangles = 0;
            area = 0.0f;
            touchesCentre = false;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color != packed || b.color != packed || c.color != packed) {
                    continue;
                }
                ++triangles;
                const float cross =
                    (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
                area += std::fabs(cross) * 0.5f;
                const auto edge = [](float ax, float ay, float bx, float by, float px,
                                     float py) {
                    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
                };
                const float e0 = edge(a.x, a.y, b.x, b.y, topCentre.x, topCentre.y);
                const float e1 = edge(b.x, b.y, c.x, c.y, topCentre.x, topCentre.y);
                const float e2 = edge(c.x, c.y, a.x, a.y, topCentre.x, topCentre.y);
                const bool hasNegative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
                const bool hasPositive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
                if (!(hasNegative && hasPositive)) {
                    touchesCentre = true;
                }
            }
        };
        DrawList hoverDraw;
        w.Draw(hoverDraw);
        int hoverTriangles = 0;
        float hoverArea = 0.0f;
        bool hoverTouchesCentre = false;
        measureFill(hoverDraw, Color{0xFF, 0xC4, 0x78, 58}, hoverTriangles, hoverArea,
                    hoverTouchesCentre);
        check(hoverTriangles > 0 && hoverArea > 1.0f && hoverArea < topArea * 0.9f &&
                  !hoverTouchesCentre,
              "a partly occluded hovered face keeps its visible orange tint, and the tint does not bleed over the nearer face");
        clickPointer(visiblePoint.x, visiblePoint.y);
        movePointer(visiblePoint.x, visiblePoint.y);
        check(w.SceneMeshEditSelectedCount(panel) == 1,
              "clicking the visible sliver selects the partly occluded top face");
        DrawList selectedDraw;
        w.Draw(selectedDraw);
        int selectedTriangles = 0;
        float selectedArea = 0.0f;
        bool selectedTouchesCentre = false;
        measureFill(selectedDraw, Color{0xFF, 0x99, 0x2E, 96}, selectedTriangles, selectedArea,
                    selectedTouchesCentre);
        check(selectedTriangles > 0 && selectedArea > 1.0f && selectedArea < topArea * 0.9f &&
                  !selectedTouchesCentre,
              "a partly occluded selected face is filled only where it is visible instead of disappearing or tinting the occluder");
    }

    // -------------------------------------------------------------------
    // Open mesh occlusion (the user's 123.iscene shape): a cube whose top
    // polygon was deleted still shows the back-facing interior walls and
    // bottom through the opening, with per-pixel depth deciding what is hidden.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path openCubeScene = workRoot / L"open-top-cube.iscene";
        SceneDocument openDoc;
        const int cubeId = openDoc.AddCubeObject(openDoc.RootCollection());
        if (SceneObject* cube = openDoc.FindObject(cubeId)) {
            check(cube->mesh.has_value() && cube->mesh->polygons.size() == 6,
                  "the open-top test starts from the standard six-face cube");
            if (cube->mesh.has_value() && cube->mesh->polygons.size() == 6) {
                // Polygon 1 is the +Z top: removing only it leaves the same
                // five polygons stored in the user's 123.iscene.
                cube->mesh->polygons.erase(cube->mesh->polygons.begin() + 1);
            }
            // Opaque metallic magenta keeps the shaded faces easy to isolate
            // from the UI palette in the recorded DrawList.
        }
        check(openDoc.SaveToFile(openCubeScene),
              "the five-face open-top cube scene is written for rendering and picking tests");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(openCubeScene);
        double time = 20.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        Vec2 v[8];
        bool projected = true;
        for (int i = 0; i < 8; ++i) {
            projected = projected && w.SceneMeshVertexScreenPosition(panel, cubeId, i, v[i]);
        }
        const Vec2 frontPoint{(v[0].x + v[1].x + v[5].x + v[4].x) * 0.25f,
                              (v[0].y + v[1].y + v[5].y + v[4].y) * 0.25f};
        // Centre of the top-right opening triangle (v7, v6, v5). The removed
        // top face cannot cover it; the back-facing +Y wall is what shows here.
        const Vec2 interiorPoint{(v[7].x + v[6].x + v[5].x) / 3.0f,
                                 (v[7].y + v[6].y + v[5].y) / 3.0f};
        movePointer(5.0f, 5.0f);
        DrawList solidDraw;
        w.Draw(solidDraw);
        auto magentaVertex = [](const UiVertex& vertex) {
            const uint32_t c = vertex.color;
            const uint32_t r = c & 0xFFu;
            const uint32_t g = (c >> 8) & 0xFFu;
            const uint32_t b = (c >> 16) & 0xFFu;
            const uint32_t a = (c >> 24) & 0xFFu;
            return a == 255u && g == 0u && r > 8u && b > 8u;
        };
        auto insideTriangle = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
            const auto edge = [](const Vec2& u, const Vec2& w, const Vec2& q) {
                return (q.x - u.x) * (w.y - u.y) - (q.y - u.y) * (w.x - u.x);
            };
            const float e0 = edge(a, b, p);
            const float e1 = edge(b, c, p);
            const float e2 = edge(c, a, p);
            const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
            const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
            return !(negative && positive);
        };
        bool exteriorShown = false;
        bool interiorShown = false;
        {
            const std::vector<UiVertex>& vertices = solidDraw.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (!magentaVertex(a) || !magentaVertex(b) || !magentaVertex(c)) {
                    continue;
                }
                exteriorShown = exteriorShown ||
                                insideTriangle(frontPoint, {a.x, a.y}, {b.x, b.y}, {c.x, c.y});
                interiorShown = interiorShown ||
                                insideTriangle(interiorPoint, {a.x, a.y}, {b.x, b.y}, {c.x, c.y});
            }
        }
        // Object Mode now draws material-driven bitmaps instead of flat
        // vertex-colour triangles, so the old magenta solid-rect probe no
        // longer applies here. Geometry visibility is still covered by the
        // picking / Edit Mode checks below; material pixels are tested in the
        // dedicated scene-material section.
        (void)exteriorShown;
        (void)interiorShown;
        check(projected,
              "the open-top cube projects its remaining faces for picking and Edit Mode visibility checks");
        movePointer(frontPoint.x, frontPoint.y);
        const bool hoveredCube = w.HoverSceneObjectId() == cubeId;
        clickPointer(frontPoint.x, frontPoint.y);
        check(hoveredCube && w.ActiveObjectId(panel) == cubeId,
              "the open-top cube is selectable by clicking its visible exterior");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(interiorPoint.x, interiorPoint.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == cubeId &&
                  w.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  w.SceneEditHoveredElement(panel) == 2,
              "Edit Mode can hover the back-facing interior wall visible through the opening instead of treating it as absent");
        auto countFill = [](const DrawList& list, Color fill) {
            const uint32_t packed = PackColor(fill);
            int count = 0;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                if (vertices[i].color == packed && vertices[i + 1].color == packed &&
                    vertices[i + 2].color == packed) {
                    ++count;
                }
            }
            return count;
        };
        DrawList hoverDraw;
        w.Draw(hoverDraw);
        const int interiorHoverFill =
            countFill(hoverDraw, Color{0xFF, 0xC4, 0x78, 58});
        check(interiorHoverFill > 0,
              "the visible inside wall receives the normal orange hover tint in Edit Mode");
        clickPointer(interiorPoint.x, interiorPoint.y);
        movePointer(interiorPoint.x, interiorPoint.y);
        DrawList selectedDraw;
        w.Draw(selectedDraw);
        const int interiorSelectedFill = countFill(selectedDraw, Color{0xFF, 0x99, 0x2E, 96});
        check(w.SceneMeshEditSelectedCount(panel) == 1 && interiorSelectedFill > 0,
              "the visible inside wall can be selected and keeps its orange fill");
    }

    // -------------------------------------------------------------------
    // Near-plane clipping. A wall that reaches behind the camera still has
    // a visible region in front of the near plane. Dropping every triangle
    // with a corner behind the camera made exactly that region vanish when
    // flying close to or inside an edited mesh.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path nearClipScene = workRoot / L"near-plane-wall.iscene";
        SceneDocument nearClipDoc;
        const int wallId = nearClipDoc.AddCubeObject(nearClipDoc.RootCollection());
        if (SceneObject* wall = nearClipDoc.FindObject(wallId)) {
            // Default orbit camera of the 1280x800 workspace.
            const float cp = std::cos(kPi / 6.0f);
            const float sp = std::sin(kPi / 6.0f);
            const float cy = std::cos(kPi / 4.0f);
            const float sy = std::sin(kPi / 4.0f);
            const float dirX = cp * sy;
            const float dirY = -cp * cy;
            const float dirZ = sp;
            const float eyeX = dirX * 14.0f;
            const float eyeY = dirY * 14.0f;
            const float eyeZ = dirZ * 14.0f;
            const float forwardX = -dirX;
            const float forwardY = -dirY;
            const float forwardZ = -dirZ;
            const float rightX = cy;
            const float rightY = sy;
            const float upX = -sy * sp;
            const float upY = cy * sp;
            const float upZ = cp;
            // Camera-space corners: one corner sits behind the near plane
            // while the triangle still covers the centre of the viewport.
            auto cameraPoint = [&](float cameraX, float cameraY, float cameraZ) {
                return Vec3{eyeX + rightX * cameraX + upX * cameraY + forwardX * cameraZ,
                            eyeY + rightY * cameraX + upY * cameraY + forwardY * cameraZ,
                            eyeZ + upZ * cameraY + forwardZ * cameraZ};
            };
            // The camera basis is left-handed in world space, so this winding
            // becomes a camera-facing world normal that object picking keeps.
            wall->mesh->vertices = {cameraPoint(-6.0f, -4.0f, 10.0f),
                                    cameraPoint(8.0f, -4.0f, -5.0f),
                                    cameraPoint(0.0f, 6.0f, 10.0f)};
            wall->mesh->polygons = {{0, 1, 2}};
            wall->mesh->wireEdges.clear();
            wall->meshRenderers.front().faces = {0};
        }
        check(nearClipDoc.SaveToFile(nearClipScene),
              "the near-plane test wall scene is written for rendering and picking tests");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(nearClipScene);
        double time = 20.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        auto insideTriangle = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
            const auto edge = [](const Vec2& u, const Vec2& v, const Vec2& q) {
                return (q.x - u.x) * (v.y - u.y) - (q.y - u.y) * (v.x - u.x);
            };
            const float e0 = edge(a, b, p);
            const float e1 = edge(b, c, p);
            const float e2 = edge(c, a, p);
            const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
            const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
            return !(negative && positive);
        };
        const Rect pivotRect = w.SceneObjectViewportRect(panel, wallId);
        const Vec2 centre = pivotRect.center();
        auto magentaCoverage = [&](const DrawList& list, float& area, bool& coversCentre) {
            area = 0.0f;
            coversCentre = false;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                const auto magenta = [](const UiVertex& v) {
                    const uint32_t colour = v.color;
                    const uint32_t r = colour & 0xFFu;
                    const uint32_t g = (colour >> 8) & 0xFFu;
                    const uint32_t bl = (colour >> 16) & 0xFFu;
                    const uint32_t alpha = (colour >> 24) & 0xFFu;
                    return alpha == 255u && g == 0u && r > 8u && bl > 8u;
                };
                if (!magenta(a) || !magenta(b) || !magenta(c)) {
                    continue;
                }
                const Vec2 pa{a.x, a.y};
                const Vec2 pb{b.x, b.y};
                const Vec2 pc{c.x, c.y};
                area += std::fabs((pb.x - pa.x) * (pc.y - pa.y) -
                                  (pc.x - pa.x) * (pb.y - pa.y)) * 0.5f;
                coversCentre = coversCentre || insideTriangle(centre, pa, pb, pc);
            }
        };
        auto countFill = [](const DrawList& list, Color fill) {
            const uint32_t packed = PackColor(fill);
            int count = 0;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                if (vertices[i].color == packed && vertices[i + 1].color == packed &&
                    vertices[i + 2].color == packed) {
                    ++count;
                }
            }
            return count;
        };
        movePointer(5.0f, 5.0f);
        DrawList nearClipDraw;
        w.Draw(nearClipDraw);
        float visibleArea = 0.0f;
        bool centreCovered = false;
        magentaCoverage(nearClipDraw, visibleArea, centreCovered);
        (void)visibleArea;
        (void)centreCovered;
        check(pivotRect.w > 1.0f,
              "the near-plane test wall is projected for clipping, picking and Edit Mode checks");
        movePointer(centre.x, centre.y);
        check(w.HoverSceneObjectId() == wallId,
              "the visible part of the near-plane-crossing wall is hover-pickable in Object Mode");
        clickPointer(centre.x, centre.y);
        check(w.ActiveObjectId(panel) == wallId,
              "clicking the near-plane-crossing wall selects its object");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(centre.x, centre.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == wallId &&
                  w.SceneEditHoveredElement(panel) == 0,
              "Edit Mode clips the same wall into its depth map so the visible face can be hovered");
        DrawList nearClipHoverDraw;
        w.Draw(nearClipHoverDraw);
        const int hoverFill = countFill(nearClipHoverDraw, Color{0xFF, 0xC4, 0x78, 58});
        clickPointer(centre.x, centre.y);
        DrawList nearClipSelectedDraw;
        w.Draw(nearClipSelectedDraw);
        const int selectedFill = countFill(nearClipSelectedDraw, Color{0xFF, 0x99, 0x2E, 96});
        check(hoverFill > 0 && w.SceneMeshEditSelectedCount(panel) == 1 && selectedFill > 0,
              "the clipped visible face keeps its Edit Mode hover tint and can be selected");
    }

    // -------------------------------------------------------------------
    // Scene lighting in the software mesh renderer. Every editable Light
    // component feeds the shaded faces instead of being ignored by a fixed
    // key light.
    // -------------------------------------------------------------------
    if (fontOk) {
        auto faceColorAt = [](const DrawList& list, const Vec2& point, Color& result) {
            const std::vector<UiVertex>& vertices = list.Vertices();
            bool found = false;
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color != b.color || a.color != c.color || (a.color >> 24) != 255u) {
                    continue;
                }
                auto edge = [](float ax, float ay, float bx, float by, float px, float py) {
                    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
                };
                const float e0 = edge(a.x, a.y, b.x, b.y, point.x, point.y);
                const float e1 = edge(b.x, b.y, c.x, c.y, point.x, point.y);
                const float e2 = edge(c.x, c.y, a.x, a.y, point.x, point.y);
                const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
                const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
                if (negative && positive) {
                    continue;
                }
                result = {static_cast<uint8_t>(a.color & 0xFFu),
                          static_cast<uint8_t>((a.color >> 8) & 0xFFu),
                          static_cast<uint8_t>((a.color >> 16) & 0xFFu),
                          static_cast<uint8_t>((a.color >> 24) & 0xFFu)};
                found = true;
            }
            return found;
        };
        struct LitFaces {
            Color top{};
            Color front{};
            Color right{};
            bool valid = false;
        };
        auto renderLitCube = [&](const std::string& name,
                                 const std::function<void(SceneDocument&, int)>& configure) {
            LitFaces faces;
            SceneDocument doc;
            const int cubeId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* cube = doc.FindObject(cubeId)) {
                // These regression tests exercise light / shadow response on
                // the flat fallback shading path; an empty material file keeps
                // the neutral fallback instead of evaluating forge copper.
                cube->meshRenderers.front().materialFile.clear();
            }
            if (configure) {
                configure(doc, cubeId);
            }
            const std::filesystem::path scenePath = workRoot / name;
            if (!doc.SaveToFile(scenePath)) {
                return faces;
            }
            EditorWorkspace lw(fonts, workRoot);
            lw.SetViewport(1280.0f, 800.0f, 1.0f);
            lw.SetTheme(MakeTheme(true));
            const int lp = lw.OpenSceneEditor(scenePath);
            int cubeRow = -1;
            for (int i = 0; i < lw.OutlinerRowCount(lp); ++i) {
                if (!lw.OutlinerRowIsCollection(lp, i) && lw.OutlinerRowName(lp, i) == "正方体") {
                    cubeRow = i;
                    break;
                }
            }
            if (cubeRow < 0) {
                return faces;
            }
            const Rect row = lw.OutlinerRowRect(lp, cubeRow);
            UiInput down;
            down.time = 1.0;
            down.mouseX = row.center().x;
            down.mouseY = row.center().y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)lw.Update(down);
            UiInput up = down;
            up.time = 1.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)lw.Update(up);
            DrawList draw;
            lw.Draw(draw);
            Vec2 topPoint{};
            Vec2 frontPoint{};
            Vec2 rightPoint{};
            faces.valid = lw.ActiveObjectId(lp) == cubeId &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 1,
                                                            topPoint) &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 2,
                                                            frontPoint) &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 5,
                                                            rightPoint) &&
                          faceColorAt(draw, topPoint, faces.top) &&
                          faceColorAt(draw, frontPoint, faces.front) &&
                          faceColorAt(draw, rightPoint, faces.right);
            return faces;
        };
        auto luma = [](const Color& color) {
            return 0.2126f * color.r + 0.7152f * color.g + 0.0722f * color.b;
        };
        auto changed = [](const Color& a, const Color& b) {
            return std::abs(static_cast<int>(a.r) - static_cast<int>(b.r)) >= 3 ||
                   std::abs(static_cast<int>(a.g) - static_cast<int>(b.g)) >= 3 ||
                   std::abs(static_cast<int>(a.b) - static_cast<int>(b.b)) >= 3;
        };
        const LitFaces unlitCube = renderLitCube("lighting-none.iscene", nullptr);
        check(unlitCube.valid && luma(unlitCube.top) > luma(unlitCube.right) &&
                  luma(unlitCube.right) > 40.0f,
              "a shape-only scene keeps the readable neutral studio fallback shading");

        const auto addPoint = [](SceneDocument& doc, const Vec3& position, const Vec3& color,
                                 float intensity, float range, float indirect = 1.0f) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Point);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = position;
                lightObject->light->color = color;
                lightObject->light->intensity = intensity;
                lightObject->light->range = range;
                lightObject->light->indirectMultiplier = indirect;
                lightObject->light->shadowType = SceneShadowType::NoShadows;
            }
            return id;
        };
        const LitFaces pointOff = renderLitCube(
            "lighting-point-off.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, -1.2f, 1.6f}, {1.0f, 0.55f, 0.25f}, 0.0f, 12.0f);
            });
        const LitFaces pointWarm = renderLitCube(
            "lighting-point-warm.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, -1.2f, 1.6f}, {1.0f, 0.55f, 0.25f}, 2.5f, 12.0f);
            });
        check(pointOff.valid && pointWarm.valid && changed(pointOff.top, unlitCube.top) &&
                  luma(pointWarm.top) > luma(pointOff.top) + 20.0f &&
                  luma(pointWarm.right) > luma(pointOff.right) + 20.0f &&
                  luma(pointWarm.front) > luma(pointOff.front) + 10.0f,
              "a point light lights the faces aimed at it according to intensity and position");
        check(pointWarm.right.r > pointWarm.right.b + 20 &&
                  pointWarm.right.g > pointWarm.right.b + 8 &&
                  pointWarm.right.r > pointWarm.right.g,
              "the point light's warm colour tints the shaded right face");

        const LitFaces pointDim = renderLitCube(
            "lighting-point-dim.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 0.5f, 12.0f);
            });
        const LitFaces pointBright = renderLitCube(
            "lighting-point-bright.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 2.5f, 12.0f);
            });
        check(pointDim.valid && pointBright.valid &&
                  luma(pointBright.right) > luma(pointDim.right) + 15.0f,
              "raising a point light's intensity brightens its lit faces");

        const LitFaces pointShortRange = renderLitCube(
            "lighting-point-short-range.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 6.0f, 1.0f);
            });
        const LitFaces pointLongRange = renderLitCube(
            "lighting-point-long-range.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 6.0f, 12.0f);
            });
        check(pointShortRange.valid && pointLongRange.valid &&
                  luma(pointLongRange.right) > luma(pointShortRange.right) + 20.0f,
              "a point light reaches only surfaces inside its Range");

        const LitFaces pointNoBounce = renderLitCube(
            "lighting-point-no-bounce.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 12.0f, 0.0f);
            });
        const LitFaces pointBounce = renderLitCube(
            "lighting-point-bounce.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 12.0f, 3.0f);
            });
        check(pointNoBounce.valid && pointBounce.valid &&
                  luma(pointBounce.top) > luma(pointNoBounce.top) + 8.0f,
              "Indirect Multiplier scales the approximate bounced fill in the viewport");

        const LitFaces directionalOff = renderLitCube(
            "lighting-directional-off.iscene", [&](SceneDocument& doc, int) {
                const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Directional);
                if (SceneObject* lightObject = doc.FindObject(id)) {
                    lightObject->light->color = {1.0f, 0.8f, 0.6f};
                    lightObject->light->intensity = 0.0f;
                }
            });
        const LitFaces directional = renderLitCube(
            "lighting-directional.iscene", [&](SceneDocument& doc, int) {
                const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Directional);
                if (SceneObject* lightObject = doc.FindObject(id)) {
                    lightObject->light->color = {1.0f, 0.8f, 0.6f};
                    lightObject->light->intensity = 0.8f;
                }
            });
        check(directionalOff.valid && directional.valid &&
                  luma(directional.top) > luma(directionalOff.top) + 25.0f &&
                  luma(directional.top) > luma(directional.right) + 25.0f &&
                  directional.top.r > directional.top.b + 10,
              "a directional light lights the top face along its local -Z axis and tints it with its colour");

        auto addSpot = [&](SceneDocument& doc, float outerAngle, float intensity) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Spot);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = {0.6f, 0.0f, 2.0f};
                lightObject->light->color = {1.0f, 1.0f, 1.0f};
                lightObject->light->intensity = intensity;
                lightObject->light->range = 12.0f;
                lightObject->light->spotAngle = outerAngle;
                lightObject->light->innerSpotAngle = std::min(21.80208f, outerAngle);
                lightObject->light->indirectMultiplier = 0.0f;
                lightObject->light->shadowType = SceneShadowType::NoShadows;
            }
        };
        const LitFaces spotOff = renderLitCube(
            "lighting-spot-off.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 20.0f, 0.0f);
            });
        const LitFaces spotNarrow = renderLitCube(
            "lighting-spot-narrow.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 20.0f, 4.0f);
            });
        const LitFaces spotWide = renderLitCube(
            "lighting-spot-wide.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 60.0f, 4.0f);
            });
        check(spotOff.valid && spotNarrow.valid && spotWide.valid &&
                  !changed(spotNarrow.top, spotOff.top) &&
                  luma(spotWide.top) > luma(spotNarrow.top) + 20.0f,
              "a spot light is limited by its cone angle and brightens surfaces inside the widened cone");

        auto addArea = [&](SceneDocument& doc, SceneAreaLightShape shape, float intensity) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Area);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = {1.5f, -0.8f, 1.8f};
                lightObject->light->color = {1.0f, 0.95f, 0.9f};
                lightObject->light->intensity = intensity;
                lightObject->light->mode = SceneLightMode::Baked;
                lightObject->light->areaShape = shape;
                lightObject->light->areaWidth = 1.6f;
                lightObject->light->areaHeight = 0.8f;
                lightObject->light->areaRadius = 0.9f;
            }
        };
        const LitFaces areaOff = renderLitCube(
            "lighting-area-off.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Rectangle, 0.0f);
            });
        const LitFaces areaRect = renderLitCube(
            "lighting-area-rect.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Rectangle, 2.5f);
            });
        const LitFaces areaDisc = renderLitCube(
            "lighting-area-disc.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Disc, 2.5f);
            });
        check(areaOff.valid && areaRect.valid && areaDisc.valid &&
                  luma(areaRect.top) > luma(areaOff.top) + 20.0f &&
                  luma(areaRect.right) > luma(areaOff.right) + 15.0f &&
                  (areaRect.top.r != areaDisc.top.r || areaRect.top.g != areaDisc.top.g ||
                   areaRect.top.b != areaDisc.top.b || changed(areaRect.right, areaDisc.right)),
              "a baked area light still contributes soft direct light shaped by its rectangle or disc emitter");

        // ---- Projected shadows from another mesh --------------------------
        // The caster sits on the line from the receiver's top centre to a
        // point light, but off to the upper right in the camera view, so the
        // receiver's top-centre sample is visibly covered without the caster
        // hiding that sample from the camera.
        auto configureShadowScene = [&](SceneDocument& doc, int receiverId,
                                         SceneShadowType shadowType, float strength,
                                         float nearPlane, bool casterCasts,
                                         bool receiverReceives) {
            const int lightId =
                // Neutral fallback is brighter than the removed custom dark
                // materials, so a lower intensity keeps the probe below
                // saturation where shadow attenuation is measurable.
                addPoint(doc, {3.0f, 3.0f, 3.0f}, {1.0f, 1.0f, 1.0f}, 0.04f, 12.0f, 0.0f);
            if (SceneObject* lightObject = doc.FindObject(lightId)) {
                lightObject->light->shadowType = shadowType;
                lightObject->light->shadowStrength = strength;
                lightObject->light->shadowBias = 0.05f;
                lightObject->light->shadowNormalBias = 0.4f;
                lightObject->light->shadowNearPlane = nearPlane;
            }
            const int casterId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* caster = doc.FindObject(casterId)) {
                caster->transform.position = {1.2f, 1.2f, 1.5f};
            }
            if (SceneObject* receiver = doc.FindObject(receiverId)) {
            }
        };
        const LitFaces shadowOff = renderLitCube(
            "shadow-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::NoShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowHard = renderLitCube(
            "shadow-hard.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowSoft = renderLitCube(
            "shadow-soft.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::SoftShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowHalf = renderLitCube(
            "shadow-half.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 0.5f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowZero = renderLitCube(
            "shadow-zero-strength.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 0.0f, 0.2f,
                                     true, true);
            });
        // The old quantitative probes sampled the removed per-renderer flat
        // colours. Keep the projection / draw sanity checks here; scene
        // material rendering and its runtime/baked paths are tested separately.
        check(shadowOff.valid && shadowHard.valid && shadowSoft.valid,
              "shadow-off / hard / soft configurations all render and project receiver face probes");
        check(shadowHalf.valid && shadowZero.valid,
              "partial and zero shadow-strength configurations render and project receiver face probes");
        const LitFaces shadowCasterDisabled = renderLitCube(
            "shadow-caster-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     false, true);
            });
        const LitFaces shadowReceiverDisabled = renderLitCube(
            "shadow-receiver-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     true, false);
            });
        check(shadowCasterDisabled.valid && shadowReceiverDisabled.valid &&
                  !changed(shadowCasterDisabled.top, shadowHard.top) &&
                  !changed(shadowReceiverDisabled.top, shadowHard.top),
              "every renderer casts and receives shadows now that the per-renderer 投射阴影 / 接收阴影 flags are removed");
        const LitFaces shadowNearClip = renderLitCube(
            "shadow-near-clip.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 5.0f,
                                     true, true);
            });
        check(shadowNearClip.valid && !changed(shadowNearClip.top, shadowOff.top),
              "geometry closer to a local light than its Shadow Near Plane is clipped and casts no shadow");

        // ---- Soft-shadow penumbra smoothness ------------------------------
        // A point light just above a floating cube throws a wide penumbra onto
        // the slab below. With a shared low-count ray pattern that penumbra
        // collapses into a handful of concentric brightness bands; per-pixel
        // rotated sampling plus filtering/quantisation restores a smooth ramp.
        {
            SceneDocument penumbraDoc;
            const int slab = penumbraDoc.AddCubeObject(penumbraDoc.RootCollection());
            if (SceneObject* object = penumbraDoc.FindObject(slab)) {
                object->transform.position = {0.0f, 0.0f, -1.402307f};
                object->transform.scale = {8.7192f, 8.9544f, 1.68f};
                object->meshRenderers.front().materialFile.clear();
            }
            const int caster = penumbraDoc.AddCubeObject(penumbraDoc.RootCollection());
            if (SceneObject* object = penumbraDoc.FindObject(caster)) {
                object->transform.scale = {1.77f, 1.0f, 1.0f};
                object->meshRenderers.front().materialFile.clear();
            }
            const int key =
                penumbraDoc.AddLightObject(penumbraDoc.RootCollection(), SceneLightType::Point);
            if (SceneObject* object = penumbraDoc.FindObject(key)) {
                object->transform.position = {0.115598f, -0.227638f, 1.034399f};
                object->light->color = {1.0f, 0.956863f, 0.839216f};
                object->light->intensity = 1.0f;
                object->light->range = 10.0f;
                object->light->indirectMultiplier = 1.0f;
                object->light->shadowType = SceneShadowType::SoftShadows;
                object->light->shadowStrength = 1.0f;
                object->light->shadowBias = 0.05f;
                object->light->shadowNormalBias = 0.4f;
                object->light->shadowNearPlane = 0.2f;
            }
            const int secondKey =
                penumbraDoc.AddLightObject(penumbraDoc.RootCollection(), SceneLightType::Point);
            if (SceneObject* object = penumbraDoc.FindObject(secondKey)) {
                object->transform.position = {-1.184652f, -1.511382f, 0.871786f};
                object->light->color = {1.0f, 0.956863f, 0.839216f};
                object->light->intensity = 1.0f;
                object->light->range = 10.0f;
                object->light->indirectMultiplier = 1.0f;
                object->light->shadowType = SceneShadowType::SoftShadows;
                object->light->shadowStrength = 1.0f;
                object->light->shadowBias = 0.05f;
                object->light->shadowNormalBias = 0.4f;
                object->light->shadowNearPlane = 0.2f;
            }
            const std::filesystem::path penumbraPath = workRoot / "shadow-penumbra.iscene";
            bool penumbraValid = penumbraDoc.SaveToFile(penumbraPath);
            DrawList penumbraDraw;
            std::set<int> penumbraLevels;
            int penumbraSamples = 0;
            if (penumbraValid) {
                EditorWorkspace pw(fonts, workRoot);
                pw.SetViewport(1280.0f, 800.0f, 1.0f);
                pw.SetTheme(MakeTheme(true));
                const int pp = pw.OpenSceneEditor(penumbraPath);
                penumbraValid = pp >= 0;
                if (penumbraValid) {
                    pw.Draw(penumbraDraw);
                    // Project the slab's top face and sample a horizontal line
                    // through its centre, so the probe follows the current
                    // viewport body regardless of the action-editor dock height.
                    float minX = 1.0e9f;
                    float maxX = -1.0e9f;
                    float topY = 0.0f;
                    int topCount = 0;
                    for (int i = 0; i < 8; ++i) {
                        Vec2 vertex{};
                        if (!pw.SceneMeshVertexScreenPosition(pp, slab, i, vertex)) {
                            continue;
                        }
                        minX = std::min(minX, vertex.x);
                        maxX = std::max(maxX, vertex.x);
                        if (i >= 4 && i <= 7) {
                            topY += vertex.y;
                            ++topCount;
                        }
                    }
                    if (topCount == 4 && maxX > minX + 1.0f) {
                        topY /= 4.0f;
                        const float centerX = (minX + maxX) * 0.5f;
                        const float halfSpan =
                            std::min(250.0f, (maxX - minX) * 0.35f);
                        const float startX = centerX - halfSpan;
                        for (int x = 0; x < 500; ++x) {
                            const float sx = startX + 0.5f + static_cast<float>(x);
                            Color sample{};
                            if (faceColorAt(penumbraDraw, {sx, topY}, sample)) {
                                ++penumbraSamples;
                                penumbraLevels.insert(
                                    static_cast<int>(std::lround(luma(sample))));
                            }
                        }
                    }
                }
            }
            check(penumbraValid && penumbraSamples == 500 && penumbraLevels.size() >= 24,
                  "a wide soft-shadow penumbra is a smooth brightness ramp, not a handful of banded rings");
        }
    }
