        (void)sClick(cA.x, cA.y);
        (void)sClick(cC.x, cC.y, true, false);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selLight &&
                  sRowSelected("甲") && sRowSelected("丙灯") && !sRowSelected("乙"),
              "Shift+click adds a light to the existing selection without dropping it");
        (void)sClick(cC.x, cC.y);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selLight &&
                  sws.SceneObjectHasLight(sp, selLight) &&
                  sws.ScenePropertyFieldRect(sp, ScenePropertyField::LightType).w > 1.0f,
              "plain-clicking the light icon replaces the selection and shows the Light component");
        check(sClick(sBodyX + 48.0f, sBodyY + sBodyH * 0.82f) == CursorType::Arrow &&
                  sws.OutlinerSelectedCount(sp) == 0 && sws.ActiveObjectId(sp) < 0 &&
                  !sws.SceneDirty(sp) && sws.SceneHistoryCount(sp) == 1,
              "clicking empty viewport background clears the selection without touching the scene or history");

        // A tiny press-move-release below the drag threshold is still a click.
        (void)sClick(cB.x, cB.y);
        sBeginDrag(cA.x, cA.y);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1,
              "pressing the left button does not change the selection before release");
        sDragTo(cA.x + 2.0f, cA.y + 1.0f);
        check(!sws.SceneMarqueeActive(), "movement below the drag threshold does not start a marquee");
        (void)sRelease(cA.x + 2.0f, cA.y + 1.0f);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selA,
              "a sub-threshold press-move-release behaves as a normal click pick");

        // Plain marquee around 甲 and 丙灯 (the top 乙 marker stays outside).
        (void)sClick(cB.x, cB.y);
        const float boxLeft = std::min(cA.x, cC.x) - 14.0f;
        const float boxRight = std::max(cA.x, cC.x) + 14.0f;
        const float boxTop = std::min(cA.y, cC.y) - 14.0f;
        const float boxBottom = std::max(cA.y, cC.y) + 14.0f;
        sBeginDrag(boxLeft, boxTop);
        sDragTo((boxLeft + boxRight) * 0.5f, (boxTop + boxBottom) * 0.5f);
        const Rect liveBox = sws.SceneMarqueeRect();
        check(sws.SceneMarqueeActive() && liveBox.w > 1.0f && liveBox.h > 1.0f &&
                  sNear(liveBox.x, boxLeft) && sNear(liveBox.y, boxTop) &&
                  sws.HoverSceneObjectId() < 0 && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB,
              "dragging in the viewport shows a marquee box and leaves the selection untouched until release");
        {
            DrawList marqueeDraw;
            sws.Draw(marqueeDraw);
            bool hasMarqueeFill = false;
            bool hasMarqueeBorder = false;
            for (const UiVertex& vertex : marqueeDraw.Vertices()) {
                hasMarqueeFill = hasMarqueeFill ||
                                 vertex.color == PackColor(Color{0x4C, 0x9A, 0xFF, 42});
                hasMarqueeBorder = hasMarqueeBorder ||
                                   vertex.color == PackColor(Color{0x6A, 0xB0, 0xFF, 235});
            }
            check(hasMarqueeFill && hasMarqueeBorder,
                  "the marquee draws a translucent blue fill with a bright outline");
        }
        sDragTo(boxRight, boxBottom);
        (void)sRelease(boxRight, boxBottom);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 2 &&
                  sws.ActiveObjectId(sp) == selLight && sRowSelected("甲") &&
                  !sRowSelected("乙") && sRowSelected("丙灯") && !sws.SceneDirty(sp),
              "releasing a plain marquee selects exactly the objects whose projected markers lie inside it");

        // Ctrl+drag toggles the markers inside its box.
        const float cLeft = cC.x - 13.0f;
        const float cRight = cC.x + 13.0f;
        const float cTop = cC.y - 13.0f;
        const float cBottom = cC.y + 13.0f;
        sBeginDrag(cRight, cBottom, false, true);
        sDragTo(cLeft, cTop);
        (void)sRelease(cLeft, cTop);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selA &&
                  sRowSelected("甲") && !sRowSelected("丙灯"),
              "Ctrl+dragging a marquee toggles its enclosed objects out of the selection");
        sBeginDrag(cLeft, cTop, false, true);
        sDragTo(cRight, cBottom);
        (void)sRelease(cRight, cBottom);
        check(sws.OutlinerSelectedCount(sp) == 2 && sRowSelected("甲") && sRowSelected("丙灯"),
              "Ctrl+dragging the same marquee again toggles the enclosed light back in");

        // Shift+drag adds enclosed objects to an existing selection; dragging
        // from bottom-right to top-left normalises the box just the same.
        (void)sClick(cA.x, cA.y);
        const float bLeft = cB.x - 13.0f;
        const float bRight = cB.x + 13.0f;
        const float bTop = cB.y - 13.0f;
        const float bBottom = cB.y + 13.0f;
        sBeginDrag(bRight, bBottom, true, false);
        sDragTo(bLeft, bTop);
        (void)sRelease(bLeft, bTop);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("甲") && sRowSelected("乙") && !sRowSelected("丙灯"),
              "Shift+dragging a reverse-direction marquee adds its objects to the existing selection");
        sBeginDrag(bRight, bBottom);
        sDragTo(bLeft, bTop);
        (void)sRelease(bLeft, bTop);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("乙") && !sRowSelected("甲"),
              "a plain bottom-right to top-left marquee replaces the selection with only its enclosed object");

        // Esc cancels an in-progress marquee and restores nothing but the
        // selection that was already there.
        sBeginDrag(boxLeft, boxTop);
        sDragTo(boxRight, boxBottom);
        check(sws.SceneMarqueeActive(), "an in-progress marquee is active before Escape");
        {
            UiInput escape;
            escape.mouseX = boxRight;
            escape.mouseY = boxBottom;
            escape.mouseDown = true;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)sSend(escape);
        }
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB && sRowSelected("乙"),
              "Escape cancels the marquee without changing the current selection");
        (void)sRelease(boxRight, boxBottom);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB,
              "releasing the mouse after an Esc-cancelled marquee does not select anything");
    }
    {
        // -------------------------------------------------------------------
        // Viewport marker precedence: light icons are drawn on top of shaded
        // meshes, so clicking anywhere on a light marker in front of a cube
        // must pick the light rather than the triangle behind the icon.
        // -------------------------------------------------------------------
        const std::filesystem::path markerScene = workRoot / L"light-marker-picking.iscene";
        SceneDocument markerDoc;
        const int cubeId = markerDoc.AddCubeObject(markerDoc.RootCollection());
        const int pointId = markerDoc.AddLightObject(markerDoc.RootCollection(), SceneLightType::Point);
        const Vec3 cameraForward{-std::cos(0.52359878f) * std::sin(0.78539816f),
                                 std::cos(0.52359878f) * std::cos(0.78539816f),
                                 -std::sin(0.52359878f)};
        if (SceneObject* cube = markerDoc.FindObject(cubeId)) {
            // Centre the cube on the default camera ray through the light at
            // the origin, but further from the eye, so the cube is behind the
            // point light while its faces cover the whole icon.
            cube->transform.position = {cameraForward.x * 4.5f, cameraForward.y * 4.5f,
                                        cameraForward.z * 4.5f};
            cube->transform.scale = {2.4f, 2.4f, 2.4f};
        }
        if (SceneObject* light = markerDoc.FindObject(pointId)) {
            light->transform.position = {};
            light->light->type = SceneLightType::Point;
        }
        check(markerDoc.SaveToFile(markerScene),
              "the marker-over-mesh picking fixture with a Point light in front of a cube is saved");

        EditorWorkspace mws(fonts, workRoot);
        mws.SetViewport(1280.0f, 800.0f, 1.0f);
        mws.SetTheme(MakeTheme(true));
        const int mp = mws.OpenSceneEditor(markerScene);
        double mt = 500.0;
        UiInput midle;
        midle.time = mt;
        midle.mouseX = 640.0f;
        midle.mouseY = 400.0f;
        (void)mws.Update(midle);
        auto mNext = [&]() {
            mt += 0.05;
            midle.time = mt;
            return mt;
        };
        auto mMove = [&](float x, float y) {
            midle.mouseX = x;
            midle.mouseY = y;
            UiInput in;
            in.time = mNext();
            in.mouseX = x;
            in.mouseY = y;
            (void)mws.Update(in);
        };
        auto mClick = [&](float x, float y) {
            midle.mouseX = x;
            midle.mouseY = y;
            UiInput down;
            down.time = mNext();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)mws.Update(down);
            UiInput up = down;
            up.time = mNext();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)mws.Update(up);
        };

        const Rect iconRect = mws.SceneObjectViewportRect(mp, pointId);
        const Vec2 iconCenter = iconRect.center();
        check(iconRect.w > 1.0f && iconRect.h > 1.0f,
              "the Point light in front of the cube projects a pickable viewport icon");

        // Outside the icon's hit radius but still over a cube face: the mesh
        // remains normally clickable.
        const float meshX = iconCenter.x + 24.0f;
        const float meshY = iconCenter.y + 4.0f;
        mMove(meshX, meshY);
        const int overCube = mws.HoverSceneObjectId();
        mClick(meshX, meshY);
        check(overCube == cubeId && mws.ActiveObjectId(mp) == cubeId &&
                  mws.OutlinerSelectedCount(mp) == 1 && !mws.SceneObjectHasLight(mp, cubeId),
              "clicking the cube face outside the light icon still selects the cube");

        // Slightly off the icon's projected origin: this point is on the
        // icon's drawn glyph and also inside a cube triangle. The icon is
        // visibly on top, so both hover and click must report the light.
        const float markerX = iconCenter.x + 4.0f;
        const float markerY = iconCenter.y + 3.0f;
        mMove(markerX, markerY);
        check(mws.HoverSceneObjectId() == pointId,
              "hovering an off-center part of a light icon over a cube highlights the light, not the cube behind it");
        mClick(markerX, markerY);
        check(mws.ActiveObjectId(mp) == pointId && mws.OutlinerSelectedCount(mp) == 1 &&
                  mws.SceneObjectHasLight(mp, pointId) &&
                  mws.ScenePropertyFieldRect(mp, ScenePropertyField::LightType).w > 1.0f &&
                  !mws.SceneDirty(mp) && mws.SceneHistoryCount(mp) == 1,
              "clicking the light icon in front of a cube selects the Point light and shows its Light properties");
    }

    // -------------------------------------------------------------------
    // Shapes: 正方体 in the 形状 category, Mesh + Mesh Renderer data and
    // Blender-style Edit Mode (vertex / edge / face selection, G / R / S).
    // -------------------------------------------------------------------
    {
        SceneDocument shapes;
        const int cube = shapes.AddCubeObject(shapes.RootCollection());
        const int cube2 = shapes.AddCubeObject(shapes.RootCollection());
        const SceneObject* cubeObject = shapes.FindObject(cube);
        const SceneMesh cubeMesh = cubeObject && cubeObject->mesh ? *cubeObject->mesh : SceneMesh{};
        const std::vector<SceneMeshEdge> cubeEdges = SceneMeshEdges(cubeMesh);
        const std::vector<uint32_t> cubeTriangles = SceneMeshTriangles(cubeMesh);
        bool cubeQuads = cubeMesh.polygons.size() == 6;
        for (const std::vector<uint32_t>& polygon : cubeMesh.polygons) {
            cubeQuads = cubeQuads && polygon.size() == 4;
        }
        check(cubeObject && cube2 != cube && cubeObject->name == "正方体" &&
                  shapes.FindObject(cube2)->name == "正方体.001" &&
                  cubeObject->components.size() == 3 &&
                  cubeObject->components[0] == SceneComponentType::Transform &&
                  cubeObject->components[1] == SceneComponentType::Mesh &&
                  cubeObject->components[2] == SceneComponentType::MeshRenderer &&
                  cubeObject->mesh.has_value() && !cubeObject->meshRenderers.empty() &&
                  !cubeObject->light.has_value(),
              "adding 正方体 creates a uniquely named shape with Transform, Mesh and Mesh Renderer in canonical order");
        check(cubeMesh.vertices.size() == 8 && cubeQuads &&
                  SceneMeshValidPolygonCount(cubeMesh) == 6 && cubeTriangles.size() == 36 &&
                  SceneMeshValidTriangleCount(cubeMesh) == 12 && cubeEdges.size() == 12 &&
                  SceneMeshBoundaryEdgeCount(cubeMesh) == 0 &&
                  cubeObject->meshRenderers.front().materialFile.empty() &&
                  cubeObject->meshRenderers.front().materialMode == SceneMaterialMode::Realtime,
              "the cube Mesh stores 8 vertices and 6 quad polygons and its Mesh Renderer starts without a material file (built-in white solid material, realtime mode)");
        check(std::string(SceneComponentDisplayName(SceneComponentType::MeshRenderer)) ==
                      "Mesh Renderer" &&
                  std::string(SceneComponentTypeName(SceneComponentType::MeshRenderer)) ==
                      "MeshRenderer",
              "Mesh Renderer has a localized display title while JSON keeps the compact component name");

        if (SceneObject* edited = shapes.FindObject(cube)) {
            edited->transform.position = {1.25f, -2.5f, 0.75f};
            edited->meshRenderers.front().materialFile = "custom-wood.imaterial";
            edited->meshRenderers.front().materialMode = SceneMaterialMode::Baked;
            edited->mesh->vertices[0] = {-0.75f, -0.5f, -0.25f};
        }
        const std::string shapeJson = shapes.ToJson();
        SceneDocument restored;
        const bool restoredOk = restored.LoadFromJson(shapeJson);
        const SceneObject* restoredCube = restored.FindObject(cube);
        const SceneObject* restoredCube2 = restored.FindObject(cube2);
        check(restoredOk && restoredCube && restoredCube->mesh.has_value() &&
                  !restoredCube->meshRenderers.empty() &&
                  restoredCube->components.size() == 3 &&
                  restoredCube->components[1] == SceneComponentType::Mesh &&
                  restoredCube->components[2] == SceneComponentType::MeshRenderer &&
                  restoredCube->mesh->vertices.size() == 8 &&
                  restoredCube->mesh->polygons == cubeMesh.polygons &&
                  SceneMeshTriangles(*restoredCube->mesh).size() == 36 &&
                  std::fabs(restoredCube->mesh->vertices[0].x + 0.75f) < 0.0001f &&
                  restoredCube->meshRenderers.front().materialFile == "custom-wood.imaterial" &&
                  restoredCube->meshRenderers.front().materialMode == SceneMaterialMode::Baked &&
                  std::fabs(restoredCube->transform.position.y + 2.5f) < 0.0001f &&
                  restoredCube2 && restoredCube2->mesh.has_value(),
              "cube geometry, renderer parameters and Transform survive a .iscene JSON round trip");
        check(shapeJson.find("\"type\": \"Cube\"") != std::string::npos &&
                  shapeJson.find("\"components\": [\n        \"Transform\",\n        \"Mesh\",\n        \"MeshRenderer\"\n      ]") !=
                      std::string::npos &&
                  shapeJson.find("\"meshRenderers\": [") != std::string::npos &&
                  shapeJson.find("\"id\": \"默认\"") != std::string::npos &&
                  shapeJson.find("\"faces\": [") != std::string::npos &&
                  shapeJson.find("\"meshRenderer\"") == std::string::npos &&
                  shapeJson.find("\"polygons\"") != std::string::npos &&
                  shapeJson.find("\"triangles\"") == std::string::npos &&
                  shapeJson.find("\"materialFile\": \"custom-wood.imaterial\"") != std::string::npos &&
                  shapeJson.find("\"materialMode\": \"Baked\"") != std::string::npos &&
                  shapeJson.find("\"materialColor\"") == std::string::npos &&
                  shapeJson.find("\"castShadows\"") == std::string::npos &&
                  shapeJson.find("\"uvScale\"") == std::string::npos,
              "serialized Mesh Renderer keeps only id, materialFile, materialMode and faces; removed material fields are not written");

        SceneDocument copyDoc;
        const int copySource = copyDoc.AddCubeObject(copyDoc.RootCollection());
        if (SceneObject* source = copyDoc.FindObject(copySource)) {
            source->mesh->vertices[2] = {0.7f, 0.5f, -0.5f};
            source->meshRenderers.front().materialFile = "copied.imaterial";
            source->meshRenderers.front().materialMode = SceneMaterialMode::Baked;
        }
        SceneClipboard cubeClip;
        copyDoc.CopySelectionToClipboard({copySource}, cubeClip);
        const std::vector<int> pasted =
            copyDoc.PasteClipboard(cubeClip, copyDoc.RootCollection(), -1);
        const SceneObject* pastedCube = pasted.size() == 1 ? copyDoc.FindObject(pasted[0]) : nullptr;
        check(pastedCube && pastedCube->mesh.has_value() && !pastedCube->meshRenderers.empty() &&
                  pastedCube->mesh->vertices.size() == 8 &&
                  std::fabs(pastedCube->mesh->vertices[2].x - 0.7f) < 0.0001f &&
                  pastedCube->meshRenderers.front().materialFile == "copied.imaterial" &&
                  pastedCube->meshRenderers.front().materialMode == SceneMaterialMode::Baked &&
                  pastedCube->components.size() == 3,
              "copy / paste duplicates the cube together with its edited Mesh and material binding");

        SceneDocument componentDoc;
        const int emptyId = componentDoc.AddEmptyObject(componentDoc.RootCollection());
        std::string componentError;
        const bool addedMesh =
            componentDoc.AddComponent(emptyId, SceneComponentType::Mesh, componentError);
        const bool duplicateMesh =
            componentDoc.AddComponent(emptyId, SceneComponentType::Mesh, componentError);
        const bool addedRenderer =
            componentDoc.AddComponent(emptyId, SceneComponentType::MeshRenderer, componentError);
        const SceneObject* grown = componentDoc.FindObject(emptyId);
        check(addedMesh && !duplicateMesh && addedRenderer && grown &&
                  grown->components.size() == 3 &&
                  grown->components[0] == SceneComponentType::Transform &&
                  grown->components[1] == SceneComponentType::Mesh &&
                  grown->components[2] == SceneComponentType::MeshRenderer &&
                  grown->mesh->vertices.size() == 8 &&
                  componentDoc.RemoveComponent(emptyId, SceneComponentType::MeshRenderer,
                                               componentError) &&
                  componentDoc.RemoveComponent(emptyId, SceneComponentType::Mesh, componentError) &&
                  !componentDoc.RemoveComponent(emptyId, SceneComponentType::Mesh, componentError) &&
                  componentDoc.ComponentCount(emptyId) == 1 &&
                  !componentDoc.RemoveComponent(emptyId, SceneComponentType::Transform,
                                                componentError),
              "Mesh and Mesh Renderer can each be added once and removed again while Transform stays mandatory");

        SceneDocument handEdited;
        const bool handEditedOk = handEdited.LoadFromJson(R"json({
  "version": 1,
  "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "修复的方块", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform"],
    "transform": {"position": [0, 0, 1], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "mesh": {"vertices": [[0,0,0],[1,0,0],[0,1,0],[0,0,1]], "polygons": [[0,1,2], [0,1,9], [0,0,1], [0,2,3]]},
    "meshRenderer": {"id": "旧材质", "materialFile": "  repaired.mat  ", "materialMode": "Baked", "metallic": 9.0, "uvScale": [9, 9]}
  }]
})json");
        const SceneObject* repaired = handEdited.FindObject(2);
        check(handEditedOk && repaired && repaired->mesh.has_value() &&
                  !repaired->meshRenderers.empty() &&
                  repaired->mesh->vertices.size() == 4 && repaired->mesh->polygons.size() == 2 &&
                  SceneMeshValidPolygonCount(*repaired->mesh) == 2 &&
                  SceneMeshTriangles(*repaired->mesh).size() == 6 &&
                  repaired->meshRenderers.front().materialFile == "repaired.mat" &&
                  repaired->meshRenderers.front().materialMode == SceneMaterialMode::Baked &&
                  repaired->components.size() == 3,
              "hand-edited scene data is repaired: invalid polygons dropped, legacy material fields ignored and the material binding trimmed");

        // Old .iscene files stored a flat triangle list. They still load, and
        // the previously saved built-in cube is upgraded back to six quads.
        SceneDocument legacy;
        const bool legacyOk = legacy.LoadFromJson(R"json({
  "version": 1,
  "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "旧正方体", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform", "Mesh", "MeshRenderer"],
    "transform": {"position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "mesh": {
      "vertices": [[-0.5,-0.5,-0.5],[0.5,-0.5,-0.5],[0.5,0.5,-0.5],[-0.5,0.5,-0.5],[-0.5,-0.5,0.5],[0.5,-0.5,0.5],[0.5,0.5,0.5],[-0.5,0.5,0.5]],
      "triangles": [0,3,2, 0,2,1, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 3,7,6, 3,6,2, 0,4,7, 0,7,3, 1,2,6, 1,6,5]
    }
  }]
})json");
        const SceneObject* legacyCube = legacy.FindObject(2);
        check(legacyOk && legacyCube && legacyCube->mesh.has_value() &&
                  legacyCube->mesh->polygons == MakeCubeSceneMesh().polygons &&
                  SceneMeshEdges(*legacyCube->mesh).size() == 12,
              "legacy triangle-list .iscene files still load and the old cube topology is restored as six quad polygons");

        // ---- Multiple Mesh Renderers: 编号, per-renderer face lists -----
        {
            SceneDocument rendererDoc;
            const int rendererCube = rendererDoc.AddCubeObject(rendererDoc.RootCollection());
            const SceneObject* firstState = rendererDoc.FindObject(rendererCube);
            const std::vector<uint32_t> allCubeFaces{0, 1, 2, 3, 4, 5};
            check(firstState && firstState->meshRenderers.size() == 1 &&
                      firstState->meshRenderers[0].id == "默认" &&
                      firstState->meshRenderers[0].faces == allCubeFaces &&
                      SceneMeshRendererIndexForFace(*firstState, 4) == 0,
                  "a new cube owns one Mesh Renderer with 编号 默认 that draws all six faces by default");
            std::string rendererError;
            const bool addedSecond =
                rendererDoc.AddComponent(rendererCube, SceneComponentType::MeshRenderer,
                                         rendererError);
            const SceneObject* twoRenderers = rendererDoc.FindObject(rendererCube);
            check(addedSecond && twoRenderers && twoRenderers->meshRenderers.size() == 2 &&
                      twoRenderers->components.size() == 4 &&
                      twoRenderers->components[2] == SceneComponentType::MeshRenderer &&
                      twoRenderers->components[3] == SceneComponentType::MeshRenderer &&
                      twoRenderers->meshRenderers[1].id == "材质 2" &&
                      twoRenderers->meshRenderers[1].faces.empty() &&
                      rendererDoc.ComponentCount(rendererCube) == 4,
                  "a second Mesh Renderer can be added to the same object: it gets a unique 编号, an extra component entry and no faces yet");

            const bool renamed =
                rendererDoc.RenameMeshRenderer(rendererCube, 1, "木质", rendererError);
            const bool duplicateIdRejected =
                !rendererDoc.RenameMeshRenderer(rendererCube, 1, "默认", rendererError) &&
                rendererError == "同一物体上的编号不能重复";
            const bool emptyIdRejected =
                !rendererDoc.RenameMeshRenderer(rendererCube, 1, "   ", rendererError);
            const bool longIdRejected =
                !rendererDoc.RenameMeshRenderer(rendererCube, 1, std::string(33, 'x'),
                                                rendererError);
            const bool trimmedIdAccepted =
                rendererDoc.RenameMeshRenderer(rendererCube, 1, "  木质  ", rendererError) &&
                rendererDoc.FindObject(rendererCube)->meshRenderers[1].id == "木质";
            check(renamed && duplicateIdRejected && emptyIdRejected && longIdRejected &&
                      trimmedIdAccepted,
                  "Mesh Renderer 编号 accepts trimmed strings, rejects duplicates within the same object, empty ids and ids over 32 characters");

            bool assignChanged = false;
            const bool assigned = rendererDoc.AssignFacesToMeshRenderer(
                rendererCube, 1, {5, 1, 1, 99, -1}, &assignChanged);
            const SceneObject* assignedObject = rendererDoc.FindObject(rendererCube);
            check(assigned && assignChanged && assignedObject &&
                      assignedObject->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 2, 3, 4} &&
                      assignedObject->meshRenderers[1].faces ==
                          std::vector<uint32_t>{1, 5} &&
                      SceneMeshRendererIndexForFace(*assignedObject, 1) == 1 &&
                      SceneMeshRendererIndexForFace(*assignedObject, 5) == 1 &&
                      SceneMeshRendererIndexForFace(*assignedObject, 0) == 0,
                  "assigning faces stores them in the target Mesh Renderer and removes them from every other renderer of that object");
            bool reassignChanged = false;
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {1, 5},
                                                        &reassignChanged);
            check(!reassignChanged,
                  "assigning already-owned faces to the same renderer is a no-op");
            // A polygon not listed in any renderer still falls back to the first.
            if (SceneObject* partial = rendererDoc.FindObject(rendererCube)) {
                partial->meshRenderers[0].faces = {0};
                partial->meshRenderers[1].faces = {1};
            }
            check(SceneMeshRendererIndexForFace(*rendererDoc.FindObject(rendererCube), 4) == 0,
                  "faces missing from every renderer list default to the first renderer");
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {1, 5});
            // Restore the earlier split for serialization checks.
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 0, {0, 2, 3, 4});
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {1, 5});

            const std::string rendererJson = rendererDoc.ToJson();
            SceneDocument rendererReloaded;
            const bool rendererReloadOk = rendererReloaded.LoadFromJson(rendererJson);
            const SceneObject* reloadedCube = rendererReloaded.FindObject(rendererCube);
            bool jsonHasPerRendererFaces = false;
            try {
                const nlohmann::json parsed = nlohmann::json::parse(rendererJson);
                const nlohmann::json& stored = parsed["objects"][0]["meshRenderers"];
                jsonHasPerRendererFaces =
                    stored.is_array() && stored.size() == 2 &&
                    stored[0]["id"] == "默认" && stored[1]["id"] == "木质" &&
                    stored[0]["faces"] == nlohmann::json::array({0, 2, 3, 4}) &&
                    stored[1]["faces"] == nlohmann::json::array({1, 5}) &&
                    !parsed["objects"][0].contains("meshRenderer") &&
                    !parsed["objects"][0]["mesh"].contains("renderer");
            } catch (...) {
                jsonHasPerRendererFaces = false;
            }
            check(rendererReloadOk && reloadedCube &&
                      reloadedCube->meshRenderers.size() == 2 &&
                      reloadedCube->meshRenderers[0].id == "默认" &&
                      reloadedCube->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 2, 3, 4} &&
                      reloadedCube->meshRenderers[1].id == "木质" &&
                      reloadedCube->meshRenderers[1].faces ==
                          std::vector<uint32_t>{1, 5} &&
                      reloadedCube->components.size() == 4 && jsonHasPerRendererFaces,
                  "编号 and face ownership are serialized inside each Mesh Renderer as a meshRenderers array and survive reload; the mesh stores no per-face renderer data");

            if (SceneObject* remapObject = rendererDoc.FindObject(rendererCube)) {
                // Simulate removing polygon 0: old 1..5 become 0..4.
                RemapMeshRendererFaces(*remapObject, {-1, 0, 1, 2, 3, 4});
            }
            const SceneObject* remapped = rendererDoc.FindObject(rendererCube);
            check(remapped && remapped->meshRenderers[0].faces ==
                                  std::vector<uint32_t>{1, 2, 3} &&
                      remapped->meshRenderers[1].faces == std::vector<uint32_t>{0, 4},
                  "renderer face lists are re-indexed when mesh topology edits remove polygons");

            std::string removeError;
            const bool removedSecond =
                rendererDoc.RemoveMeshRenderer(rendererCube, 1, removeError);
            const SceneObject* oneLeft = rendererDoc.FindObject(rendererCube);
            check(removedSecond && oneLeft && oneLeft->meshRenderers.size() == 1 &&
                      oneLeft->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 1, 2, 3, 4} &&
                      oneLeft->components.size() == 3,
                  "removing a Mesh Renderer hands its faces back to the first remaining renderer");
            (void)rendererDoc.AddComponent(rendererCube, SceneComponentType::MeshRenderer,
                                           rendererError);
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {2, 3});
            const bool removedFirst =
                rendererDoc.RemoveMeshRenderer(rendererCube, 0, removeError);
            const SceneObject* newFirst = rendererDoc.FindObject(rendererCube);
            check(removedFirst && newFirst && newFirst->meshRenderers.size() == 1 &&
                      newFirst->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 1, 2, 3, 4},
                  "removing the first Mesh Renderer promotes the next renderer and lets it take over all faces");
        }
        {
            SceneDocument repairedRenderers;
            const bool repairedOk = repairedRenderers.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "修复材质", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform", "Mesh", "MeshRenderer", "MeshRenderer", "MeshRenderer"],
    "transform": {"position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "meshRenderers": [
      {"id": "同名", "faces": [0, 1, 99, 1]},
      {"id": "同名", "faces": [1, 2]},
      {"id": "   ", "faces": [3, -2, "x"]}
    ]
  }]
})json");
            const SceneObject* fixed = repairedRenderers.FindObject(2);
            check(repairedOk && fixed && fixed->meshRenderers.size() == 3 &&
                      fixed->mesh->polygons.size() == 6 &&
                      fixed->meshRenderers[0].id == "同名" &&
                      fixed->meshRenderers[1].id == "同名 2" &&
                      fixed->meshRenderers[2].id == "材质 3" &&
                      fixed->meshRenderers[0].faces == std::vector<uint32_t>{0, 1} &&
                      fixed->meshRenderers[1].faces == std::vector<uint32_t>{2} &&
                      fixed->meshRenderers[2].faces == std::vector<uint32_t>{3} &&
                      fixed->components.size() == 5,
                  "hand-edited meshRenderers data is repaired: unique ids, disjoint sorted face lists, invalid faces dropped and missing cube geometry restored");
            SceneDocument explicitEmpty;
            const bool explicitOk = explicitEmpty.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "空首个", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform", "Mesh", "MeshRenderer", "MeshRenderer"],
    "transform": {"position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "meshRenderers": [
      {"id": "空", "faces": []},
      {"id": "全", "faces": [0, 1, 2, 3, 4, 5]}
    ]
  }]
})json");
            const SceneObject* explicitObject = explicitEmpty.FindObject(2);
            check(explicitOk && explicitObject && explicitObject->meshRenderers.size() == 2 &&
                      explicitObject->meshRenderers[0].faces.empty() &&
                      explicitObject->meshRenderers[1].faces.size() == 6 &&
                      SceneMeshRendererIndexForFace(*explicitObject, 0) == 1 &&
                      SceneMeshRendererIndexForFace(*explicitObject, 5) == 1,
                  "an explicit empty faces list stays empty on load, so all faces can belong to a later renderer");
        }

        // Concave n-gons are ear-clipped without losing area: an arrow-head
        // pentagon yields three triangles whose XY areas add up to the whole.
        SceneDocument pentagon;
        const int pentagonId = pentagon.AddEmptyObject(pentagon.RootCollection());
        if (SceneObject* arrow = pentagon.FindObject(pentagonId)) {
            arrow->mesh = SceneMesh{};
            arrow->mesh->vertices = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {2, 2, 0}, {0, 4, 0}};
            arrow->mesh->polygons = {{0, 1, 2, 3, 4}};
        }
        const SceneMesh& arrowMesh = *pentagon.FindObject(pentagonId)->mesh;
        const std::vector<uint32_t> arrowTriangles = SceneMeshTriangles(arrowMesh);
        float arrowArea = 0.0f;
        for (size_t t = 0; t + 2 < arrowTriangles.size(); t += 3) {
            const Vec3& a = arrowMesh.vertices[arrowTriangles[t]];
            const Vec3& b = arrowMesh.vertices[arrowTriangles[t + 1]];
            const Vec3& c = arrowMesh.vertices[arrowTriangles[t + 2]];
            arrowArea += std::fabs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) * 0.5f;
        }
        check(SceneMeshValidPolygonCount(arrowMesh) == 1 && arrowTriangles.size() == 9 &&
                  std::fabs(arrowArea - 12.0f) < 0.001f &&
                  SceneMeshEdges(arrowMesh).size() == 5,
              "a concave pentagon stays one polygon with five edges and ear-clips to three triangles covering its full area");
    }
    {
        const std::filesystem::path shapeUiScene = workRoot / L"shape-components.iscene";
        {
            std::ofstream out(shapeUiScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(shapeUiScene);
        UiInput idle;
        idle.time = 500.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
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
        auto clickAt = [&](float x, float y, bool shift = false, bool ctrl = false) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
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
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)ws.Update(in);
        };
        const Rect panelRect = ws.PanelRect(panel);
        const float viewX = panelRect.x + panelRect.w * 0.27f;
        const float viewY = panelRect.y + 280.0f;
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                  ws.ActionMenuLabelAt(1) == "光源" && ws.ActionMenuLabelAt(2) == "形状" &&
                  ws.ActionMenuLabelAt(3) == "相机" && ws.ActionMenuLabelAt(4).empty() &&
                  !ws.ActionSubmenuOpen(),
              "Ctrl+Alt+N opens a four-entry object chooser with a 形状 category and an ungrouped 相机");
        moveTo(ws.ActionMenuItemRect(2).center().x, ws.ActionMenuItemRect(2).center().y);
        check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(0) == "正方体" &&
                  ws.ActionSubmenuLabelAt(1) == "球体" &&
                  ws.ActionSubmenuLabelAt(2).empty() && !ws.ActionChildMenuOpen(),
              "hovering 形状 opens a flyout listing 正方体 and 球体");
        clickAt(ws.ActionSubmenuItemRect(0).center().x, ws.ActionSubmenuItemRect(0).center().y);
        const int cubeId = ws.ActiveObjectId(panel);
        check(cubeId >= 0 && ws.SceneObjectName(panel, cubeId) == "正方体" &&
                  ws.SceneObjectComponentCount(panel, cubeId) == 3 &&
                  ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::Transform) &&
                  ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::Mesh) &&
                  ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::MeshRenderer) &&
                  !ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::Light) &&
                  ws.SceneObjectHasMesh(panel, cubeId) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile.empty() &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*shape-components.iscene" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "添加正方体",
              "choosing 正方体 creates the white-material shape with Transform + Mesh + Mesh Renderer, selects it, marks dirty and records history");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "shape-components.iscene" &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialMode ==
                      SceneMaterialMode::Realtime,
              "Ctrl+S saves the newly added cube scene and clears the dirty marker");
        check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererMaterialFile).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererMaterialMode).w > 1.0f &&
                  ws.SceneMeshHeaderRect(panel).w > 1.0f &&
                  ws.SceneMeshRendererHeaderRect(panel).w > 1.0f,
              "the properties panel lays out the Mesh and Mesh Renderer cards with exactly the 编号 / 材质文件 / 模式 controls");

        // Object-mode shaded geometry picking.
        Vec2 facePoint{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 2, facePoint),
              "the selected cube exposes a projected face centre for picking");
        clickAt(panelRect.x + 55.0f, panelRect.y + 180.0f);
        check(ws.ActiveObjectId(panel) < 0 && !ws.SceneDirty(panel),
              "clicking blank viewport space clears the cube selection without dirtying the scene");
        moveTo(facePoint.x, facePoint.y);
        check(ws.HoverSceneObjectId() == cubeId, "hovering a shaded cube face targets the cube mesh");
        clickAt(facePoint.x, facePoint.y);
        check(ws.ActiveObjectId(panel) == cubeId && ws.OutlinerSelectedCount(panel) == 1 &&
                  !ws.SceneDirty(panel),
              "clicking the shaded cube surface selects the cube without changing the document");

        // ---- Enter Edit Mode with Tab ---------------------------------
        const int historyBeforeEdit = ws.SceneHistoryIndex(panel);
        const size_t historyCountBeforeEdit = static_cast<size_t>(ws.SceneHistoryCount(panel));
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 && !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  static_cast<size_t>(ws.SceneHistoryCount(panel)) == historyCountBeforeEdit &&
                  ws.SceneModeButtonRect(panel).w > 1.0f,
              "Tab enters Edit Mode on the active mesh without dirtying the scene or adding history");
        Vec2 v5{};
        Vec2 v6{};
        check(ws.SceneMeshVertexScreenPosition(panel, cubeId, 5, v5) &&
                  ws.SceneMeshVertexScreenPosition(panel, cubeId, 6, v6),
              "Edit Mode projects the cube's editable vertices onto the viewport");
        {
            Vec2 hiddenVertex{};
            const bool hiddenProjected =
                ws.SceneMeshVertexScreenPosition(panel, cubeId, 3, hiddenVertex);
            check(ws.SceneMeshEditVertexVisible(panel, 5) &&
                      ws.SceneMeshEditVertexVisible(panel, 6) &&
                      ws.SceneMeshEditVertexVisible(panel, 0) &&
                      !ws.SceneMeshEditVertexVisible(panel, 3),
                  "Edit Mode depth-tests vertices: the silhouette corners and the nearest front corner stay visible while the far back corner is hidden by the cube surfaces");
            moveTo(hiddenVertex.x, hiddenVertex.y);
            check(hiddenProjected && ws.SceneEditHoveredElement(panel) != 3,
                  "hovering where a hidden back vertex projects does not X-ray pick it through the cube");
        }
        moveTo(v5.x, v5.y);
        check(ws.SceneEditHoveredElement(panel) == 5,
              "hovering a vertex highlights it as the Edit Mode pick target");
        clickAt(v5.x, v5.y);
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 1 &&
                  ws.SceneEditHoveredElement(panel) == 5 && !ws.SceneDirty(panel),
              "clicking a vertex selects exactly that vertex and leaves the document unchanged");
        clickAt(v6.x, v6.y, true, false);
        check(ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 2 &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  ws.SceneMeshEditVertexSelected(panel, 6) &&
                  !ws.SceneDirty(panel),
              "Shift+click adds the neighboring vertex to the Edit Mode selection");
        {
            UiInput boxDown;
            boxDown.time = advance();
            boxDown.mouseX = v5.x - 8.0f;
            boxDown.mouseY = v5.y - 8.0f;
            boxDown.mouseDown = true;
            boxDown.mousePressed = true;
            (void)ws.Update(boxDown);
            UiInput boxMove = boxDown;
            boxMove.time = advance();
            boxMove.mouseX = v5.x + 8.0f;
            boxMove.mouseY = v5.y + 8.0f;
            boxMove.mousePressed = false;
            (void)ws.Update(boxMove);
            check(ws.SceneMarqueeActive(), "dragging from a vertex in Edit Mode draws a mesh selection box");
            UiInput boxUp = boxMove;
            boxUp.time = advance();
            boxUp.mouseDown = false;
            boxUp.mouseReleased = true;
            (void)ws.Update(boxUp);
        }
        check(!ws.SceneMarqueeActive() && ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  !ws.SceneMeshEditVertexSelected(panel, 6) && !ws.SceneDirty(panel),
              "releasing a plain Edit Mode drag box replaces the selection with the enclosed vertex");
        clickAt(v6.x, v6.y, true, false);
        check(ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditVertexSelected(panel, 6),
              "Shift+click restores the two-vertex selection for element-mode conversion");
        sendKeys({GLFW_KEY_2});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 2,
              "pressing 2 switches to Edge select and converts the two selected vertices into their shared edge");
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectedCount(panel) == 12,
              "A selects all 12 polygon edges of the cube in Edge select (no triangle diagonals)");
        sendKeys({GLFW_KEY_3});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMeshEditSelectedCount(panel) == 6,
              "pressing 3 switches to Face select and converts all 12 edges into the cube's 6 polygon faces");
        sendKeys({GLFW_KEY_A}, false, false, true);
        check(ws.SceneMeshEditSelectedCount(panel) == 0 && !ws.SceneDirty(panel),
              "Alt+A deselects every mesh element");
        Vec2 topFace{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace),
              "the top quad face can be located for face picking");
        clickAt(topFace.x, topFace.y);
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 4 &&
                  ws.SceneMeshEditVertexSelected(panel, 4) &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  ws.SceneMeshEditVertexSelected(panel, 6) &&
                  ws.SceneMeshEditVertexSelected(panel, 7) &&
                  !ws.SceneMeshEditVertexSelected(panel, 0) && !ws.SceneDirty(panel),
              "clicking the top face selects that single quad polygon and its four corner vertices");

        // ---- G / R / S on selected mesh vertices ----------------------
        const SceneMesh beforeMove = ws.SceneObjectMesh(panel, cubeId);
        const Vec3 transformBeforeMove = ws.SceneObjectPosition(panel, cubeId);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_G});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[4].x == beforeMove.vertices[4].x,
              "G with selected face vertices starts a mesh grab modal without changing data yet");
        moveTo(topFace.x + 70.0f, topFace.y - 25.0f);
        SceneMesh movedPreview = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*shape-components.iscene" &&
                  std::fabs(movedPreview.vertices[4].x - beforeMove.vertices[4].x) > 0.1f &&
                  std::fabs(movedPreview.vertices[0].x - beforeMove.vertices[0].x) < 0.00001f &&
                  ws.SceneObjectPosition(panel, cubeId).x == transformBeforeMove.x,
              "dragging during Edit Mode G moves only the selected vertices live while the object Transform stays put");
        sendKeys({GLFW_KEY_ESCAPE});
        const SceneMesh cancelled = ws.SceneObjectMesh(panel, cubeId);
        bool cancelExact = true;
        for (size_t i = 0; i < cancelled.vertices.size(); ++i) {
            cancelExact = cancelExact && cancelled.vertices[i].x == beforeMove.vertices[i].x &&
                          cancelled.vertices[i].y == beforeMove.vertices[i].y &&
                          cancelled.vertices[i].z == beforeMove.vertices[i].z;
        }
        check(!ws.SceneTransformModalActive() && cancelExact && !ws.SceneDirty(panel) &&
                  ws.PanelTitleAt(0) == "shape-components.iscene" &&
                  static_cast<size_t>(ws.SceneHistoryCount(panel)) == historyCountBeforeEdit,
              "Esc cancels Edit Mode G, restores the exact original vertices and clears the dirty marker");
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_G});
        sendKeys({GLFW_KEY_X});
        sendTyped("0.5");
        const SceneMesh typedMove = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() && ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "0.5" &&
                  std::fabs(typedMove.vertices[4].x - (beforeMove.vertices[4].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[5].x - (beforeMove.vertices[5].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[6].x - (beforeMove.vertices[6].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[7].x - (beforeMove.vertices[7].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[4].y - beforeMove.vertices[4].y) < 0.0001f &&
                  std::fabs(typedMove.vertices[0].x - beforeMove.vertices[0].x) < 0.0001f,
              "G + X + 0.5 constrains the mesh edit to world X and moves exactly the four selected quad corners");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() && ws.SceneEditModeActive(panel) &&
                  ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit + 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 4 个顶点",
              "Enter confirms the mesh edit, stays in Edit Mode and records 移动 4 个顶点 in history");
        const SceneMesh afterConfirmedMove = ws.SceneObjectMesh(panel, cubeId);
        sendKeys({GLFW_KEY_Z}, true, false, false);
        const SceneMesh afterUndoMesh = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  afterUndoMesh.vertices[4].x == beforeMove.vertices[4].x &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 4 &&
                  ws.SceneMeshEditVertexSelected(panel, 4) &&
                  ws.SceneMeshEditVertexSelected(panel, 7) &&
                  ws.SceneEditHoveredElement(panel) < 0,
              "Ctrl+Z undoes the vertex edit, restores the mesh and stays in Edit Mode with the selected quad kept");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        const SceneMesh afterRedoMesh = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit + 1 &&
                  std::fabs(afterRedoMesh.vertices[4].x - afterConfirmedMove.vertices[4].x) < 0.0001f &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "Ctrl+Y redoes the vertex edit without leaving Edit Mode and keeps the quad selected");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[4].x == beforeMove.vertices[4].x,
              "repeated Ctrl+Z in Edit Mode also stays in Edit Mode and restores the original mesh again");

        // Scaling the top and +X faces must pivot at the centre of the
        // selection's world-space bounds, like Blender's face scaling in the
        // reference project. The six affected corners are symmetric about the
        // origin, so halving them must not drift toward the selected corner
        // (which is what the old mean-of-six-vertices pivot did).
        Vec2 rightFace{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 5, rightFace),
              "the right +X quad face can be located for multi-face scaling");
        clickAt(rightFace.x, rightFace.y, true);
        check(ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 6,
              "Shift+click adds the adjacent right face so two faces and six corners are selected");
        moveTo(rightFace.x, rightFace.y);
        sendKeys({GLFW_KEY_S});
        sendTyped("0.5");
        sendKeys({GLFW_KEY_ENTER});
        const SceneMesh scaledTwoFaces = ws.SceneObjectMesh(panel, cubeId);
        bool scaledAroundBounds = scaledTwoFaces.vertices.size() == beforeMove.vertices.size();
        for (size_t i = 0; i < scaledTwoFaces.vertices.size() && scaledAroundBounds; ++i) {
            const bool affected = i != 0 && i != 3;
            const float expected = affected ? 0.5f : 1.0f;
            scaledAroundBounds =
                std::fabs(scaledTwoFaces.vertices[i].x - beforeMove.vertices[i].x * expected) <
                    0.0001f &&
                std::fabs(scaledTwoFaces.vertices[i].y - beforeMove.vertices[i].y * expected) <
                    0.0001f &&
                std::fabs(scaledTwoFaces.vertices[i].z - beforeMove.vertices[i].z * expected) <
                    0.0001f;
        }
        check(scaledAroundBounds && ws.SceneEditModeActive(panel) && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "缩放 6 个顶点",
              "S + 0.5 shrinks the two selected faces around the bounding-box centre (the origin) while the two unselected bottom-left corners stay fixed");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && !ws.SceneDirty(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 6 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[4].x == beforeMove.vertices[4].x &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[1].x == beforeMove.vertices[1].x,
              "undoing the two-face scale restores the cube and keeps both selected faces");

        // Delete in Edit Mode removes mesh elements, never the active object.
        sendKeys({GLFW_KEY_DELETE});
        SceneMesh afterFaceDelete = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  ws.ActiveObjectId(panel) == cubeId && ws.SceneDirty(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 &&
                  afterFaceDelete.vertices.size() == 8 && afterFaceDelete.polygons.size() == 4 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 2 个面",
              "Delete in Face select removes the two selected faces, clears the selection and keeps the object in Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        SceneMesh afterDeleteUndo = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) && ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  afterDeleteUndo.vertices.size() == 8 && afterDeleteUndo.polygons.size() == 6 &&
                  afterDeleteUndo.vertices[5].x == beforeMove.vertices[5].x,
              "Ctrl+Z restores the faces deleted in Edit Mode and keeps Edit Mode active");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 4 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 2 个面",
              "Ctrl+Y reapplies the mesh deletion without exiting Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        clickAt(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_X});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除面" &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 5,
              "X in Face select deletes the single selected face, not the whole cube");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectedCount(panel) == 6,
              "A selects all six faces before deleting the whole mesh");
        sendKeys({GLFW_KEY_DELETE});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 && ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.empty() &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.empty() &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 6 个面",
              "deleting every face leaves the object in Edit Mode with an empty mesh instead of deleting the cube");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneObjectMesh(panel, cubeId).polygons.empty(),
              "redo can return to the emptied mesh while staying in Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6 &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit,
              "undo restores the complete cube after the whole-mesh deletion");

        sendKeys({GLFW_KEY_1});
        clickAt(v5.x, v5.y);
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5),
              "Vertex select picks one cube corner for vertex deletion");
        sendKeys({GLFW_KEY_DELETE});
        SceneMesh afterVertexDelete = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 &&
                  afterVertexDelete.vertices.size() == 7 && afterVertexDelete.polygons.size() == 3 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除顶点",
              "Delete in Vertex select removes the chosen corner and its three faces, then compacts the remaining seven vertices");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6,
              "undo restores a vertex deleted in Edit Mode");
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                  ws.SceneMeshEditSelectedCount(panel) == 12,
              "Edge select can select all twelve polygon edges");
        sendKeys({GLFW_KEY_X});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.empty() &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.empty() &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 12 条边",
              "X in Edge select deletes the chosen edges and their faces while leaving the object alive in Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6,
              "undo restores the cube after deleting all edges");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_TAB});
        check(!ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) < 0 &&
                  ws.SceneMeshEditSelectedCount(panel) == 0,
              "Tab still leaves Edit Mode explicitly and clears the kept element selection");
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel) && ws.SceneMeshEditSelectedCount(panel) == 0,
              "Tab re-enters Edit Mode with an empty element selection");
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 8,
              "1 returns to Vertex select and A selects all eight corners");
        sendKeys({GLFW_KEY_S});
        sendTyped("2");
        sendKeys({GLFW_KEY_ENTER});
        const SceneMesh scaledMesh = ws.SceneObjectMesh(panel, cubeId);
        bool scaledDouble = scaledMesh.vertices.size() == 8;
        for (size_t i = 0; i < scaledMesh.vertices.size() && i < beforeMove.vertices.size(); ++i) {
            scaledDouble = scaledDouble &&
                           std::fabs(scaledMesh.vertices[i].x - beforeMove.vertices[i].x * 2.0f) < 0.0001f &&
                           std::fabs(scaledMesh.vertices[i].y - beforeMove.vertices[i].y * 2.0f) < 0.0001f &&
                           std::fabs(scaledMesh.vertices[i].z - beforeMove.vertices[i].z * 2.0f) < 0.0001f;
        }
        check(scaledDouble && ws.SceneEditModeActive(panel) && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "缩放 8 个顶点",
              "S followed by 2 doubles every cube vertex around their median pivot and records 缩放 8 个顶点");
        sendKeys({GLFW_KEY_R});
        sendKeys({GLFW_KEY_Y});
        sendTyped("90");
        const SceneMesh rotatedPreview = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalMode() == SceneTransformMode::Rotate &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  std::fabs(rotatedPreview.vertices[4].x - 1.0f) < 0.0001f &&
                  std::fabs(rotatedPreview.vertices[4].y + 1.0f) < 0.0001f &&
                  std::fabs(rotatedPreview.vertices[4].z - 1.0f) < 0.0001f,
              "R + Y + 90 rotates the scaled vertices 90 degrees around world Y through the pivot");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() && ws.SceneEditModeActive(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "旋转 8 个顶点",
              "Enter confirms the rotated mesh and records 旋转 8 个顶点");
        const SceneMesh finalMesh = ws.SceneObjectMesh(panel, cubeId);
        sendKeys({GLFW_KEY_TAB});
        check(!ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) < 0,
              "Tab leaves Edit Mode and clears the element selection");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "shape-components.iscene",
              "Ctrl+S saves the edited mesh data from Object Mode");
        SceneDocument reloaded;
        const SceneObject* savedCube = reloaded.LoadFromFile(shapeUiScene)
                                           ? reloaded.Objects().empty()
                                                 ? nullptr
                                                 : &reloaded.Objects().front()
                                           : nullptr;
        check(savedCube && savedCube->mesh.has_value() &&
                  std::fabs(savedCube->mesh->vertices[4].x - finalMesh.vertices[4].x) < 0.0001f &&
                  std::fabs(savedCube->mesh->vertices[4].y - finalMesh.vertices[4].y) < 0.0001f &&
                  std::fabs(savedCube->mesh->vertices[4].z - finalMesh.vertices[4].z) < 0.0001f,
              "vertex edits made in Edit Mode are persisted to the .iscene Mesh data and reload exactly");

        // ---- Mesh Renderer: only 编号 / 材质文件 / 模式 remain ----------
        auto revealRect = [&](const std::function<Rect()>& getRect) {
            for (int attempt = 0; attempt < 80; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect target = getRect();
                if (target.w <= 1.0f || target.h <= 1.0f) {
                    return false;
                }
                if (target.y >= prop.y + 34.0f && target.bottom() <= prop.bottom() - 1.0f) {
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = target.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        auto fieldRect = [&](ScenePropertyField field) {
            return ws.ScenePropertyFieldRect(panel, field);
        };
        auto clickCubeRow = [&]() {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) &&
                    ws.OutlinerRowName(panel, i) == "正方体") {
                    const Rect rowRect = ws.OutlinerRowRect(panel, i);
                    clickAt(rowRect.center().x, rowRect.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickCubeRow() && ws.ActiveObjectId(panel) == cubeId,
              "the cube can be selected again from the outliner for renderer inspector tests");
        // The old material parameters are gone from the panel and the model.
        const Rect materialFileField =
            revealRect([&]() { return fieldRect(ScenePropertyField::MeshRendererMaterialFile); })
                ? fieldRect(ScenePropertyField::MeshRendererMaterialFile)
                : Rect{};
        const bool revealMaterialButton =
            revealRect([&]() { return ws.SceneMeshRendererMaterialButtonRect(panel); });
        const Rect materialFileButton =
            revealMaterialButton ? ws.SceneMeshRendererMaterialButtonRect(panel) : Rect{};
        check(materialFileField.w > 1.0f &&
                  materialFileButton.w > 1.0f &&
                  materialFileButton.x >= materialFileField.right() &&
                  materialFileButton.y == materialFileField.y &&
                  materialFileButton.h == materialFileField.h &&
                  fieldRect(ScenePropertyField::MeshRendererId).w > 1.0f &&
                  fieldRect(ScenePropertyField::MeshRendererMaterialMode).w > 1.0f,
              "Mesh Renderer inspector exposes 编号, a read-only 材质文件 filename field with a 选择 button to its right, and 模式");
        int materialPickPanel = -1;
        int materialPickObject = -1;
        int materialPickRenderer = -1;
        int materialPickRequests = 0;
        std::filesystem::path materialPickInitial;
        ws.onBrowseSceneMaterialFile = [&](int panelId, int objectId, int rendererIndex,
                                           const std::filesystem::path& initial) {
            materialPickPanel = panelId;
            materialPickObject = objectId;
            materialPickRenderer = rendererIndex;
            materialPickInitial = initial;
            ++materialPickRequests;
        };
        clickAt(materialFileField.center().x, materialFileField.center().y);
        check(!ws.ScenePropertyEditActive() && materialPickRequests == 0 &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile.empty(),
              "clicking the filename display on the left stays read-only and does not open the picker");
        if (materialFileButton.w > 1.0f) {
            clickAt(materialFileButton.center().x, materialFileButton.center().y);
        }
        check(materialPickRequests == 1 && materialPickPanel == panel &&
                  materialPickObject == cubeId && materialPickRenderer == 0 &&
                  materialPickInitial == workRoot / L"Materials" &&
                  !ws.ScenePropertyEditActive(),
              "clicking the 选择 button on the right requests the material picker for that renderer");
        std::filesystem::create_directories(workRoot / L"Materials", ec);
        const std::filesystem::path selectedMaterial =
            workRoot / L"Materials" / L"selected_copper.imaterial";
        {
            std::ofstream out(selectedMaterial, std::ios::binary | std::ios::trunc);
            const std::string text = material::SerializeGraph(material::MakeDefaultGraph());
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
        }
        std::string materialPickError;
        const bool materialFileSet = ws.SetSceneMeshRendererMaterialFile(
            panel, cubeId, 0, selectedMaterial, &materialPickError);
        check(materialFileSet && materialPickError.empty() &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                      "Materials/selected_copper.imaterial" &&
                  ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改材质文件",
              "choosing a project material stores its project-relative path, dirties the scene and records 修改材质文件");
        const int materialHistoryIndex = ws.SceneHistoryIndex(panel);
        check(ws.SetSceneMeshRendererMaterialFile(panel, cubeId, 0, selectedMaterial,
                                                  &materialPickError) &&
                  ws.SceneHistoryIndex(panel) == materialHistoryIndex,
              "choosing the already bound material does not add a duplicate history entry");
        materialPickError.clear();
        const bool rejectedMaterial = !ws.SetSceneMeshRendererMaterialFile(
            panel, cubeId, 0, workRoot / L"Materials" / L"note.txt", &materialPickError);
        check(rejectedMaterial && !materialPickError.empty() &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                      "Materials/selected_copper.imaterial" &&
                  ws.SceneHistoryIndex(panel) == materialHistoryIndex,
              "a non-.imaterial file is rejected without changing the renderer or history");
        sendKeys({GLFW_KEY_Z}, true);
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialFile.empty(),
              "Ctrl+Z undoes the chosen material file");
        sendKeys({GLFW_KEY_Y}, true);
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                  "Materials/selected_copper.imaterial",
              "Ctrl+Y redoes the chosen material file");
        const std::filesystem::path droppedMaterial =
            workRoot / L"Materials" / L"dropped_copper.imaterial";
        {
            std::ofstream out(droppedMaterial, std::ios::binary | std::ios::trunc);
            const std::string text = material::SerializeGraph(material::MakeDefaultGraph());
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
        }
        const bool droppedOnMaterialName = ws.DropExternalFilesAt(
            materialFileField.center().x, materialFileField.center().y, {droppedMaterial});
        check(droppedOnMaterialName &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                      "Materials/dropped_copper.imaterial" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改材质文件",
              "dropping an .imaterial file from Windows Explorer on the filename field binds it to that Mesh Renderer");
        const int historyBeforeRejectedDrop = ws.SceneHistoryIndex(panel);
        const std::filesystem::path notMaterial = workRoot / L"Materials" / L"note.txt";
        {
            std::ofstream out(notMaterial, std::ios::binary | std::ios::trunc);
            out << "not a material";
        }
        check(!ws.DropExternalFilesAt(materialFileButton.center().x,
                                      materialFileButton.center().y, {notMaterial}) &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                      "Materials/dropped_copper.imaterial" &&
                  ws.SceneHistoryIndex(panel) == historyBeforeRejectedDrop,
              "dropping a non-material file on the 选择 button is ignored without changing the binding or history");
        sendKeys({GLFW_KEY_Z}, true);
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                  "Materials/selected_copper.imaterial",
              "Ctrl+Z undoes the material bound by dropping a file");
        const bool droppedOnMaterialButton = ws.DropExternalFilesAt(
            materialFileButton.center().x, materialFileButton.center().y, {droppedMaterial});
        check(droppedOnMaterialButton &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                      "Materials/dropped_copper.imaterial" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改材质文件",
              "dropping an .imaterial file on the 选择 button also binds it as an undoable edit");
        const Rect modeField =
            revealRect([&]() { return fieldRect(ScenePropertyField::MeshRendererMaterialMode); })
                ? fieldRect(ScenePropertyField::MeshRendererMaterialMode)
                : Rect{};
        clickAt(modeField.center().x, modeField.center().y);
        check(ws.PropertyDropdownOpen() &&
                  ws.PropertyDropdownField() == ScenePropertyField::MeshRendererMaterialMode &&
                  ws.PropertyPopupItemCount() == 2 && ws.PropertyPopupItemLabelAt(0) == "实时计算" &&
                  ws.PropertyPopupItemLabelAt(1) == "烘焙",
              "the 模式 dropdown offers 实时计算 and 烘焙");
        if (ws.PropertyDropdownOpen()) {
            const Rect bakedOption = ws.PropertyPopupItemRect(1);
            clickAt(bakedOption.center().x, bakedOption.center().y);
        }
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialMode == SceneMaterialMode::Baked &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "切换材质模式",
              "choosing 烘焙 stores Baked on the renderer and records history");
        sendKeys({GLFW_KEY_Z}, true);
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialMode == SceneMaterialMode::Realtime,
              "Ctrl+Z undoes the material mode change");
        sendKeys({GLFW_KEY_Y}, true);
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialMode == SceneMaterialMode::Baked,
              "Ctrl+Y redoes the material mode change");
        // Rename to an existing field and reject path traversal (keeps editing).
        sendKeys({GLFW_KEY_ESCAPE});

        const bool revealRendererRemove =
            revealRect([&]() { return ws.SceneMeshRendererRemoveRect(panel); });
        if (revealRendererRemove) {
            const Rect remove = ws.SceneMeshRendererRemoveRect(panel);
            clickAt(remove.center().x, remove.center().y);
        }
        check(revealRendererRemove &&
                  !ws.SceneObjectHasMeshRenderer(panel, cubeId) &&
                  ws.SceneObjectHasMesh(panel, cubeId) &&
                  ws.SceneObjectComponentCount(panel, cubeId) == 2 &&
                  ws.SceneMeshRendererHeaderRect(panel).w <= 1.0f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "移除 Mesh Renderer 组件",
              "the Mesh Renderer header × removes only that component and leaves Transform + Mesh");
        const bool revealAdd =
            revealRect([&]() { return ws.SceneAddComponentRect(panel); });
        if (revealAdd) {
            const Rect add = ws.SceneAddComponentRect(panel);
            clickAt(add.center().x, add.center().y);
        }
        check(revealAdd && ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 5 &&
                  ws.PropertyPopupItemLabelAt(0) == "Transform" &&
                  ws.PropertyPopupItemLabelAt(1) == "Light" &&
                  ws.PropertyPopupItemLabelAt(2) == "Mesh" &&
                  ws.PropertyPopupItemLabelAt(3) == "Mesh Renderer" &&
                  ws.PropertyPopupItemLabelAt(4) == "Camera" &&
                  !ws.PropertyPopupItemEnabled(0) && !ws.PropertyPopupItemEnabled(2) &&
                  ws.PropertyPopupItemEnabled(3) && ws.PropertyPopupItemEnabled(4) &&
                  ws.PropertyPopupItemHintAt(2) == "已有",
              "the add-component picker disables the already owned Mesh and offers Mesh Renderer again");
        if (ws.ComponentPickerOpen()) {
            const Rect rendererOption = ws.PropertyPopupItemRect(3);
            clickAt(rendererOption.center().x, rendererOption.center().y);
        }
        check(!ws.PropertyPopupOpen() && ws.SceneObjectHasMeshRenderer(panel, cubeId) &&
                  ws.SceneObjectComponentCount(panel, cubeId) == 3 &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile.empty() &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialMode ==
                      SceneMaterialMode::Realtime &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "添加 Mesh Renderer 组件",
              "adding Mesh Renderer back appends a default renderer without a material file (white solid material) in realtime mode");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        check(ws.SceneTransformModalActive() && !ws.ScenePropertyEditActive(),
              "object-mode G still works on the cube after mesh editing");
        sendKeys({GLFW_KEY_ESCAPE});
    }

    // -------------------------------------------------------------------
    // Material Mode (材质设置) and multiple Mesh Renderers in the inspector.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path materialUiScene = workRoot / L"material-mode.iscene";
        SceneDocument materialDoc;
        const int materialCube = materialDoc.AddCubeObject(materialDoc.RootCollection());
        check(materialDoc.SaveToFile(materialUiScene),
              "the material-mode test scene is written");
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(materialUiScene);
        UiInput idle;
        idle.time = 900.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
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
        auto clickAt = [&](float x, float y, bool shift = false, bool ctrl = false) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)ws.Update(in);
        };
        auto revealRect = [&](const std::function<Rect()>& getRect) {
            for (int attempt = 0; attempt < 100; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect target = getRect();
                if (target.w <= 1.0f || target.h <= 1.0f) {
                    return false;
                }
                if (target.y >= prop.y + 34.0f && target.bottom() <= prop.bottom() - 1.0f) {
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = target.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        auto clickOutliner = [&](const std::string& name) {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) && ws.OutlinerRowName(panel, i) == name) {
                    const Rect row = ws.OutlinerRowRect(panel, i);
                    clickAt(row.center().x, row.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickOutliner("正方体") && ws.ActiveObjectId(panel) == materialCube,
              "material-mode test: the cube is selected from the outliner");

        // ---- 编号 field on the first Mesh Renderer ----------------------
        const bool revealFirstId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0); });
        if (revealFirstId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0);
            clickAt(idField.center().x, idField.center().y);
        }
        check(revealFirstId && ws.ScenePropertyEditActive() &&
                  ws.ScenePropertyEditText() == "默认",
              "clicking 编号 opens the renderer id as an editable string selected for replacement");
        sendText("基础");
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneDirty(panel),
              "typing a new 编号 updates the Mesh Renderer live and marks the scene dirty");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.ScenePropertyEditActive() && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改编号",
              "Enter commits 编号 and records 修改编号 in history");

        // ---- Add a second Mesh Renderer through the component picker -----
        const bool revealAdd =
            revealRect([&]() { return ws.SceneAddComponentRect(panel); });
        if (revealAdd) {
            const Rect add = ws.SceneAddComponentRect(panel);
            clickAt(add.center().x, add.center().y);
        }
        check(revealAdd && ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 5 &&
                  ws.PropertyPopupItemLabelAt(4) == "Camera" &&
                  ws.PropertyPopupItemEnabled(3) && ws.PropertyPopupItemHintAt(3) == "可添加多个" &&
                  ws.PropertyPopupItemEnabled(4),
              "the add-component picker keeps Mesh Renderer enabled on an object that already owns one and labels it 可添加多个");
        if (ws.ComponentPickerOpen()) {
            const Rect option = ws.PropertyPopupItemRect(3);
            clickAt(option.center().x, option.center().y);
        }
        check(ws.SceneObjectMeshRendererCount(panel, materialCube) == 2 &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "材质 2" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces.empty() &&
                  ws.SceneObjectComponentCount(panel, materialCube) == 4 &&
                  ws.SceneMeshRendererHeaderRect(panel, 0).w > 1.0f &&
                  ws.SceneMeshRendererHeaderRect(panel, 1).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1).w > 1.0f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "添加 Mesh Renderer 组件",
              "adding Mesh Renderer appends a second inspector card with its own 编号 field and a unique default id");

        // ---- Rename the second renderer, reject duplicate ids -----------
        bool revealSecondId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1); });
        if (revealSecondId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1);
            clickAt(idField.center().x, idField.center().y);
        }
        sendText("木质");
        sendKeys({GLFW_KEY_ENTER});
        check(revealSecondId && ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改编号",
              "the second Mesh Renderer card edits its own 编号 independently");
        revealSecondId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1); });
        if (revealSecondId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1);
            clickAt(idField.center().x, idField.center().y);
        }
        sendText("基础");
        check(ws.ScenePropertyEditActive() && !ws.ScenePropertyError().empty() &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质",
              "typing a 编号 that already exists on the same object shows an inline error and keeps the previous id");
        sendKeys({GLFW_KEY_ENTER});
        check(ws.ScenePropertyEditActive() && !ws.ScenePropertyError().empty(),
              "confirming a duplicate 编号 keeps the field open with its error");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.ScenePropertyEditActive() &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质",
              "Esc cancels the duplicate 编号 edit and keeps 木质");
