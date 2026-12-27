    EditorSceneSpec uvInspectorPreview;
    uvInspectorPreview.filename = "scene-editor-uv-material-inspector-dark.png";
    uvInspectorPreview.dark = true;
    uvInspectorPreview.mouseX = 900.0f;
    uvInspectorPreview.mouseY = 300.0f;
    uvInspectorPreview.panels = {PanelType::SceneEditor};
    uvInspectorPreview.setup = setupPreviewUvInspectorScene;
    uvInspectorPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect meshHeader = workspace.SceneMeshHeaderRect(previewScenePanel);
        if (meshHeader.w > 1.0f) {
            ClickEditorPage(page, meshHeader.center().x, meshHeader.center().y, 3.55);
        }
        // Scroll far enough that the Mesh Renderer material controls fill the
        // inspector, then hover the material file field for an interactive cue.
        scrollPreviewProperties(page, 4, 3.7);
        const Rect cycle = workspace.ScenePropertyFieldRect(
            previewScenePanel, ScenePropertyField::MeshRendererMaterialFile, 0);
        UiInput hover;
        hover.time = 4.15;
        hover.mouseX = cycle.w > 1.0f ? cycle.center().x : 1100.0f;
        hover.mouseY = cycle.w > 1.0f ? cycle.center().y : 600.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(uvInspectorPreview);

    EditorSceneSpec materialModePreview;
    materialModePreview.filename = "scene-editor-material-mode-dark.png";
    materialModePreview.dark = true;
    materialModePreview.mouseX = 900.0f;
    materialModePreview.mouseY = 300.0f;
    materialModePreview.panels = {PanelType::SceneEditor};
    materialModePreview.setup = setupPreviewMaterialScene;
    materialModePreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect materialSegment =
            workspace.SceneViewportModeRect(previewScenePanel, SceneViewportMode::Material);
        if (materialSegment.w > 1.0f) {
            ClickEditorPage(page, materialSegment.center().x, materialSegment.center().y, 3.55);
        }
        const Rect secondButton = workspace.SceneMaterialButtonRect(previewScenePanel, 1);
        UiInput hover;
        hover.time = 3.8;
        hover.mouseX = secondButton.w > 1.0f ? secondButton.center().x : 620.0f;
        hover.mouseY = secondButton.w > 1.0f ? secondButton.center().y : 260.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(materialModePreview);

    EditorSceneSpec materialSelectionPreview = materialModePreview;
    materialSelectionPreview.filename = "scene-editor-material-mode-selection-dark.png";
    materialSelectionPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect materialSegment =
            workspace.SceneViewportModeRect(previewScenePanel, SceneViewportMode::Material);
        if (materialSegment.w > 1.0f) {
            ClickEditorPage(page, materialSegment.center().x, materialSegment.center().y, 3.5);
        }
        Vec2 topFace{};
        Vec2 rightFace{};
        Vec2 frontFace{};
        if (workspace.SceneMeshElementScreenPosition(previewScenePanel, SceneMeshSelectMode::Face,
                                                     1, topFace) &&
            workspace.SceneMeshElementScreenPosition(previewScenePanel, SceneMeshSelectMode::Face,
                                                     5, rightFace) &&
            workspace.SceneMeshElementScreenPosition(previewScenePanel, SceneMeshSelectMode::Face,
                                                     2, frontFace)) {
            ClickEditorPage(page, topFace.x, topFace.y, 3.6);
            UiInput down;
            down.time = 3.68;
            down.mouseX = rightFace.x;
            down.mouseY = rightFace.y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = true;
            (void)page.Update(down);
            UiInput up = down;
            up.time = 3.72;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)page.Update(up);
            UiInput hover;
            hover.time = 3.85;
            hover.mouseX = frontFace.x;
            hover.mouseY = frontFace.y;
            (void)page.Update(hover);
        }
    };
    editorScenes.push_back(materialSelectionPreview);

    EditorSceneSpec multiRendererPreview = materialModePreview;
    multiRendererPreview.filename = "scene-editor-multi-renderer-dark.png";
    multiRendererPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect meshHeader = workspace.SceneMeshHeaderRect(previewScenePanel);
        if (meshHeader.w > 1.0f) {
            ClickEditorPage(page, meshHeader.center().x, meshHeader.center().y, 3.5);
        }
        const Rect firstHeader = workspace.SceneMeshRendererHeaderRect(previewScenePanel, 0);
        if (firstHeader.w > 1.0f) {
            ClickEditorPage(page, firstHeader.center().x, firstHeader.center().y, 3.62);
        }
        scrollPreviewProperties(page, 3, 3.78);
        const Rect idField = workspace.ScenePropertyFieldRect(
            previewScenePanel, ScenePropertyField::MeshRendererId, 1);
        UiInput hover;
        hover.time = 3.98;
        hover.mouseX = idField.w > 1.0f ? idField.center().x : 1100.0f;
        hover.mouseY = idField.w > 1.0f ? idField.center().y : 380.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(multiRendererPreview);

    EditorSceneSpec shapeEditVerticesPreview = shapeObjectPreview;
    shapeEditVerticesPreview.filename = "scene-editor-edit-mode-vertices-dark.png";
    shapeEditVerticesPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float moveX = panelRect.x + panelRect.w * 0.28f;
        const float moveY = panelRect.y + 300.0f;
        UiInput move;
        move.time = 3.35;
        move.mouseX = moveX;
        move.mouseY = moveY;
        (void)page.Update(move);
        UiInput tab;
        tab.time = 3.45;
        tab.mouseX = moveX;
        tab.mouseY = moveY;
        tab.keys = {GLFW_KEY_TAB};
        (void)page.Update(tab);
        Vec2 v5{};
        Vec2 v6{};
        if (!workspace.SceneMeshVertexScreenPosition(previewShapePanel, previewShapeCube, 5, v5) ||
            !workspace.SceneMeshVertexScreenPosition(previewShapePanel, previewShapeCube, 6, v6)) {
            return;
        }
        auto clickVertex = [&](const Vec2& point, double time, bool shift) {
            UiInput down;
            down.time = time;
            down.mouseX = point.x;
            down.mouseY = point.y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            (void)page.Update(down);
            UiInput up = down;
            up.time = time + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)page.Update(up);
        };
        clickVertex(v5, 3.55, false);
        clickVertex(v6, 3.65, true);
        UiInput hover;
        hover.time = 3.8;
        hover.mouseX = v6.x + 1.0f;
        hover.mouseY = v6.y + 1.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(shapeEditVerticesPreview);

    EditorSceneSpec shapeEditGrabPreview = shapeObjectPreview;
    shapeEditGrabPreview.filename = "scene-editor-edit-mode-grab-dark.png";
    shapeEditGrabPreview.mouseX = 620.0f;
    shapeEditGrabPreview.mouseY = 360.0f;
    shapeEditGrabPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float moveX = panelRect.x + panelRect.w * 0.28f;
        const float moveY = panelRect.y + 300.0f;
        UiInput move;
        move.time = 3.35;
        move.mouseX = moveX;
        move.mouseY = moveY;
        (void)page.Update(move);
        UiInput keys;
        keys.time = 3.45;
        keys.mouseX = moveX;
        keys.mouseY = moveY;
        keys.keys = {GLFW_KEY_TAB};
        (void)page.Update(keys);
        keys.time = 3.55;
        keys.keys = {GLFW_KEY_3};
        (void)page.Update(keys);
        Vec2 face{};
        if (!workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 1, face)) {
            return;
        }
        move.time = 3.65;
        move.mouseX = face.x;
        move.mouseY = face.y;
        (void)page.Update(move);
        UiInput down = move;
        down.time = 3.75;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)page.Update(down);
        UiInput up = down;
        up.time = 3.8;
        up.mouseDown = false;
        up.mousePressed = false;
        up.mouseReleased = true;
        (void)page.Update(up);
        keys.time = 3.9;
        keys.mouseX = face.x;
        keys.mouseY = face.y;
        keys.keys = {GLFW_KEY_G};
        (void)page.Update(keys);
        keys.time = 3.95;
        keys.keys = {GLFW_KEY_X};
        (void)page.Update(keys);
        UiInput typed = keys;
        typed.time = 4.05;
        typed.keys.clear();
        typed.chars.clear();
        for (char c : std::string("0.5")) {
            typed.chars.push_back(static_cast<unsigned char>(c));
            typed.keys.push_back(c == '.' ? GLFW_KEY_PERIOD : GLFW_KEY_0 + (c - '0'));
        }
        (void)page.Update(typed);
    };
    editorScenes.push_back(shapeEditGrabPreview);

    EditorSceneSpec shapeEditFaceScalePreview = shapeObjectPreview;
    shapeEditFaceScalePreview.filename = "scene-editor-edit-mode-face-scale-dark.png";
    shapeEditFaceScalePreview.mouseX = 620.0f;
    shapeEditFaceScalePreview.mouseY = 360.0f;
    shapeEditFaceScalePreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float viewX = panelRect.x + panelRect.w * 0.28f;
        const float viewY = panelRect.y + 300.0f;
        UiInput input;
        input.time = 3.35;
        input.mouseX = viewX;
        input.mouseY = viewY;
        input.keys = {GLFW_KEY_TAB};
        (void)page.Update(input);
        input.time = 3.45;
        input.keys = {GLFW_KEY_3};
        (void)page.Update(input);
        Vec2 topFace{};
        Vec2 rightFace{};
        if (!workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 1, topFace) ||
            !workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 5, rightFace)) {
            return;
        }
        auto clickFace = [&](const Vec2& face, double time, bool shift) {
            UiInput down;
            down.time = time;
            down.mouseX = face.x;
            down.mouseY = face.y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            (void)page.Update(down);
            UiInput up = down;
            up.time = time + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)page.Update(up);
        };
        clickFace(topFace, 3.55, false);
        clickFace(rightFace, 3.65, true);
        UiInput scale;
        scale.time = 3.75;
        scale.mouseX = rightFace.x;
        scale.mouseY = rightFace.y;
        scale.keys = {GLFW_KEY_S};
        (void)page.Update(scale);
        scale.time = 3.85;
        scale.keys.clear();
        for (char c : std::string("0.44")) {
            scale.chars.push_back(static_cast<unsigned char>(c));
            scale.keys.push_back(c == '.' ? GLFW_KEY_PERIOD : GLFW_KEY_0 + (c - '0'));
        }
        (void)page.Update(scale);
        scale.time = 3.95;
        scale.keys = {GLFW_KEY_ENTER};
        scale.chars.clear();
        (void)page.Update(scale);
        scale.time = 4.05;
        scale.mouseX = viewX;
        scale.mouseY = viewY;
        scale.keys = {GLFW_KEY_A};
        scale.alt = true;
        (void)page.Update(scale);
        scale.time = 4.15;
        scale.keys.clear();
        scale.alt = false;
        (void)page.Update(scale);
    };
    editorScenes.push_back(shapeEditFaceScalePreview);

    EditorSceneSpec shapeEditExtrudePreview = shapeObjectPreview;
    shapeEditExtrudePreview.filename = "scene-editor-edit-mode-extrude-dark.png";
    shapeEditExtrudePreview.mouseX = 620.0f;
    shapeEditExtrudePreview.mouseY = 360.0f;
    shapeEditExtrudePreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float viewX = panelRect.x + panelRect.w * 0.28f;
        const float viewY = panelRect.y + 300.0f;
        UiInput input;
        input.time = 3.35;
        input.mouseX = viewX;
        input.mouseY = viewY;
        input.keys = {GLFW_KEY_TAB};
        (void)page.Update(input);
        input.time = 3.45;
        input.keys = {GLFW_KEY_3};
        (void)page.Update(input);
        Vec2 topFace{};
        if (!workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 1, topFace)) {
            return;
        }
        UiInput down;
        down.time = 3.55;
        down.mouseX = topFace.x;
        down.mouseY = topFace.y;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)page.Update(down);
        UiInput up = down;
        up.time = 3.6;
        up.mouseDown = false;
        up.mousePressed = false;
        up.mouseReleased = true;
        (void)page.Update(up);
        // Start Extrude Region with E and type an exact distance of 0.6 while
        // the modal is still live, so the frame shows the moved new top face,
        // the four fresh walls, the selected orange region and the HUD.
        UiInput extrude;
        extrude.time = 3.7;
        extrude.mouseX = topFace.x;
        extrude.mouseY = topFace.y;
        extrude.keys = {GLFW_KEY_E};
        (void)page.Update(extrude);
        extrude.time = 3.8;
        extrude.keys.clear();
        extrude.chars.clear();
        for (char c : std::string("0.6")) {
            extrude.chars.push_back(static_cast<unsigned char>(c));
            extrude.keys.push_back(c == '.' ? GLFW_KEY_PERIOD : GLFW_KEY_0 + (c - '0'));
        }
        (void)page.Update(extrude);
        UiInput hover;
        hover.time = 3.9;
        hover.mouseX = topFace.x;
        hover.mouseY = topFace.y;
        (void)page.Update(hover);
    };
    editorScenes.push_back(shapeEditExtrudePreview);

    EditorSceneSpec shapeEditSubdividePreview = shapeObjectPreview;
    shapeEditSubdividePreview.filename = "scene-editor-edit-mode-subdivide-dark.png";
    shapeEditSubdividePreview.mouseX = 620.0f;
    shapeEditSubdividePreview.mouseY = 360.0f;
    shapeEditSubdividePreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float viewX = panelRect.x + panelRect.w * 0.28f;
        const float viewY = panelRect.y + 300.0f;
        UiInput input;
        input.time = 3.35;
        input.mouseX = viewX;
        input.mouseY = viewY;
        input.keys = {GLFW_KEY_TAB};
        (void)page.Update(input);
        input.time = 3.45;
        input.keys = {GLFW_KEY_3};
        (void)page.Update(input);
        Vec2 topFace{};
        if (!workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 1, topFace)) {
            return;
        }
        UiInput down;
        down.time = 3.55;
        down.mouseX = topFace.x;
        down.mouseY = topFace.y;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)page.Update(down);
        UiInput up = down;
        up.time = 3.6;
        up.mouseDown = false;
        up.mousePressed = false;
        up.mouseReleased = true;
        (void)page.Update(up);
        // Subdivide the top face and type 2 into the live cut bar so the frame
        // shows the 3x3 quad grid, its four polygon borders turned into
        // pentagons on the sides, the selected 细分 button and the inline
        // numeric cut field at the bottom of the viewport.
        UiInput subdivide;
        subdivide.time = 3.7;
        subdivide.mouseX = topFace.x;
        subdivide.mouseY = topFace.y;
        subdivide.keys = {GLFW_KEY_D};
        (void)page.Update(subdivide);
        subdivide.time = 3.8;
        subdivide.keys = {GLFW_KEY_2};
        (void)page.Update(subdivide);
        UiInput hover;
        hover.time = 3.9;
        hover.mouseX = 620.0f;
        hover.mouseY = 360.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(shapeEditSubdividePreview);

    EditorSceneSpec flyNavigationPreview = shapeObjectPreview;
    flyNavigationPreview.filename = "scene-editor-fly-navigation-dark.png";
    flyNavigationPreview.mouseX = 560.0f;
    flyNavigationPreview.mouseY = 340.0f;
    flyNavigationPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float viewX = panelRect.x + panelRect.w * 0.43f;
        const float viewY = panelRect.y + panelRect.h * 0.46f;
        // Enter fly navigation over the cube, steer a little right and down,
        // raise the travel speed with the wheel and glide forward. The frame
        // shows the moved observation camera and the navigation HUD.
        UiInput start;
        start.time = 2.0;
        start.mouseX = viewX;
        start.mouseY = viewY;
        start.shift = true;
        start.keys = {GLFW_KEY_GRAVE_ACCENT};
        start.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
        (void)page.Update(start);
        UiInput look;
        look.time = 2.05;
        look.mouseX = viewX;
        look.mouseY = viewY;
        look.pointerDeltaX = 70.0f;
        look.pointerDeltaY = 12.0f;
        (void)page.Update(look);
        UiInput wheel;
        wheel.time = 2.1;
        wheel.mouseX = viewX;
        wheel.mouseY = viewY;
        wheel.scrollY = 1.0f;
        (void)page.Update(wheel);
        UiInput glide;
        glide.time = 2.35;
        glide.mouseX = viewX;
        glide.mouseY = viewY;
        glide.keysHeld = {GLFW_KEY_W};
        (void)page.Update(glide);
    };
    editorScenes.push_back(flyNavigationPreview);

    // Material blueprint: GPU-rendered PBR preview, node inspector and bakes.
    auto setupDefaultMaterial = [](EditorWorkspace& workspace) {
        if (MaterialEditor* editor = workspace.MaterialPanel(workspace.PanelIdAt(0))) {
            // Previews show the built-in 烤铜釉 sample; a real fresh editor
            // starts empty and only loads a material the user opens.
            editor->ResetToDefaultForPreview();
        }
    };
    EditorSceneSpec materialGraphDark;
    materialGraphDark.filename = "scene-material-nodes-dark.png";
    materialGraphDark.panels = {PanelType::MaterialGraph};
    materialGraphDark.mouseX = 0.0f;
    materialGraphDark.mouseY = 0.0f;
    materialGraphDark.setup = setupDefaultMaterial;
    editorScenes.push_back(materialGraphDark);

    EditorSceneSpec materialGraphLight;
    materialGraphLight.filename = "scene-material-nodes-light.png";
    materialGraphLight.dark = false;
    materialGraphLight.panels = {PanelType::MaterialGraph};
    materialGraphLight.mouseX = 0.0f;
    materialGraphLight.mouseY = 0.0f;
    materialGraphLight.setup = setupDefaultMaterial;
    editorScenes.push_back(materialGraphLight);

    EditorSceneSpec materialGraphRamp;
    materialGraphRamp.filename = "scene-material-nodes-ramp-dark.png";
    materialGraphRamp.panels = {PanelType::MaterialGraph};
    materialGraphRamp.mouseX = 0.0f;
    materialGraphRamp.mouseY = 0.0f;
    materialGraphRamp.setup = [](EditorWorkspace& workspace) {
        if (MaterialEditor* editor = workspace.MaterialPanel(workspace.PanelIdAt(0))) {
            editor->ResetToDefaultForPreview();
            (void)editor->SelectNodeForPreview(material::NodeType::ColorRamp);
        }
    };
    editorScenes.push_back(materialGraphRamp);

    EditorSceneSpec materialGraphBake;
    materialGraphBake.filename = "scene-material-nodes-bake-dark.png";
    materialGraphBake.panels = {PanelType::MaterialGraph};
    materialGraphBake.mouseX = 0.0f;
    materialGraphBake.mouseY = 0.0f;
    materialGraphBake.setup = setupDefaultMaterial;
    materialGraphBake.beforeRender = [&](EditorPage& page) {
        MaterialEditor* editor = page.Workspace().MaterialPanel(page.Workspace().PanelIdAt(0));
        if (!editor) {
            report << "FAIL material bake preview: no material editor\n";
            ++failures;
            return;
        }
        editor->SetRightTabForPreview(1);
        std::string bakeError;
        if (!editor->RunBakeForPreview(&bakeError)) {
            report << "FAIL material bake preview: " << bakeError << "\n";
            ++failures;
            return;
        }
        std::error_code bakeEc;
        const std::filesystem::path bakeOut = outputDir / "material-bake";
        std::filesystem::create_directories(bakeOut, bakeEc);
        for (const std::string& file : editor->BakeFiles()) {
            const std::filesystem::path source = platform::PathFromUtf8(file);
            const std::filesystem::path target = bakeOut / source.filename();
            std::filesystem::copy_file(source, target,
                                       std::filesystem::copy_options::overwrite_existing, bakeEc);
            if (bakeEc) {
                report << "FAIL material bake output copy: " << file << "\n";
                ++failures;
            }
        }
        report << "material bake: " << editor->BakeFiles().size() << " PNG map(s), 1024 px, "
               << editor->BakeMessage() << "\n";
    };
    editorScenes.push_back(materialGraphBake);

    auto setupImageMaterial = [](EditorWorkspace& workspace) {
        MaterialEditor* editor = workspace.MaterialPanel(workspace.PanelIdAt(0));
        if (!editor) {
            return;
        }
        editor->ResetToDefaultForPreview();
        int principledId = -1;
        for (const material::GraphNode& node : editor->GraphData().nodes) {
            if (node.type == material::NodeType::Principled) {
                principledId = node.id;
            }
        }
        const int imageId =
            editor->AddNodeForPreview(material::NodeType::Image, 238.0f, 292.0f);
        if (imageId >= 0 && principledId >= 0) {
            (void)editor->SetNodeImagePathForPreview(imageId, "Textures/starfall_weave.png");
            (void)editor->ConnectForPreview(imageId, 0, principledId, 0);
            (void)editor->ConnectForPreview(imageId, 1, principledId, 2);
            (void)editor->SelectNodeById(imageId);
        }
    };

    EditorSceneSpec materialGraphImage;
    materialGraphImage.filename = "scene-material-image-dark.png";
    materialGraphImage.panels = {PanelType::MaterialGraph};
    materialGraphImage.mouseX = 0.0f;
    materialGraphImage.mouseY = 0.0f;
    materialGraphImage.setup = setupImageMaterial;
    editorScenes.push_back(materialGraphImage);

    const bool materialOnlyPreview = std::getenv("INTRO_MATERIAL_PREVIEW_ONLY") != nullptr;
    for (const EditorSceneSpec& scene : editorScenes) {
        if (materialOnlyPreview && scene.filename.rfind("scene-material", 0) != 0) {
            continue;
        }
        const Theme theme = MakeTheme(scene.dark);
        if (!RenderEditorScene(renderer, editorFonts, editorPage, theme, scene,
                               workspaceProject, outputDir, report)) {
            ++failures;
        }
    }

    // The settings window is a separate top-level window; render its content at
    // its own default client size.
    renderer.Shutdown();
    // The Image Texture node's 选择图片… button opens this independent project
    // explorer window. Render its client page at the native window's default size.
    {
        FontAtlas pickerFonts;
        if (!pickerFonts.Load()) {
            report << "FAIL image picker font load\n";
            ++failures;
        } else {
            UiRenderer pickerRenderer(vulkan);
            if (!pickerRenderer.InitializeOffscreen({760, 540})) {
                report << "FAIL image picker offscreen renderer initialization\n";
                ++failures;
            } else {
                const Theme theme = MakeTheme(true);
                FilePicker imagePicker(pickerFonts);
                imagePicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
                imagePicker.SetTheme(theme);
                imagePicker.Open(FilePicker::Mode::ImageFile, workspaceProject,
                                 workspaceProject / L"Textures" / L"starfall_weave.png");
                UiInput idle;
                idle.time = 1.0;
                idle.mouseX = 300.0f;
                idle.mouseY = 330.0f;
                (void)imagePicker.Update(idle);
                DrawList pickerDraw;
                imagePicker.Draw(pickerDraw);
                const char* pickerFile = "scene-material-image-picker-dark.png";
                if (!pickerDraw.Vertices().empty() &&
                    pickerRenderer.RenderOffscreen(
                        pickerDraw, pickerFonts, theme.editorBg,
                        platform::PathToUtf8(outputDir / pickerFile))) {
                    report << "OK " << pickerFile << " (" << pickerDraw.Vertices().size()
                           << " vertices)\n";
                } else {
                    report << "FAIL " << pickerFile << " (render failed)\n";
                    ++failures;
                }
                pickerRenderer.Shutdown();
            }
        }
    }
    {
        FontAtlas settingsFonts;
        if (!settingsFonts.Load()) {
            report << "FAIL settings font load\n";
            ++failures;
        } else {
            UiRenderer settingsRenderer(vulkan);
            if (!settingsRenderer.InitializeOffscreen({760, 520})) {
                report << "FAIL settings offscreen renderer initialization\n";
                ++failures;
            } else {
                ShortcutManager previewShortcuts;
                SettingsPage settingsPage(settingsFonts, previewShortcuts);
                settingsPage.PreloadFonts();
                std::vector<SettingsSceneSpec> settingsScenes = {
                    {"settings-window-dark.png", true},
                    {"settings-window-light.png", false},
                    {"settings-window-capture-dark.png", true, 0,
                     static_cast<int>(ShortcutAction::Add)},
                };
                for (const SettingsSceneSpec& scene : settingsScenes) {
                    const Theme theme = MakeTheme(scene.dark);
                    if (!RenderSettingsScene(settingsRenderer, settingsFonts, settingsPage,
                                             previewShortcuts, theme, scene, outputDir,
                                             report)) {
                        ++failures;
                    }
                }
                settingsRenderer.Shutdown();
            }
        }
    }

    // The File -> Add window is another independent top-level window; render
    // its content offscreen at its default client size.
    {
        FontAtlas addFonts;
        if (!addFonts.Load()) {
            report << "FAIL add window font load\n";
            ++failures;
        } else {
            UiRenderer addRenderer(vulkan);
            if (!addRenderer.InitializeOffscreen({860, 560})) {
                report << "FAIL add window offscreen renderer initialization\n";
                ++failures;
            } else {
                auto renderAddScene = [&](const char* filename, bool dark,
                                          bool selectScript, bool openMenu) {
                    const Theme theme = MakeTheme(dark);
                    AddPage addPage(addFonts, workspaceProject);
                    addPage.SetTheme(theme);
                    addPage.SetViewport(860.0f, 560.0f, 1.0f);
                    addPage.PreloadFonts();
                    UiInput idle;
                    idle.time = 1.0;
                    idle.mouseX = 20.0f;
                    idle.mouseY = 20.0f;
                    (void)addPage.Update(idle);
                    if (selectScript) {
                        const Rect card = addPage.TypeCardRect(1);
                        UiInput down;
                        down.time = 1.1;
                        down.mouseX = card.center().x;
                        down.mouseY = card.center().y;
                        down.mouseDown = true;
                        down.mousePressed = true;
                        (void)addPage.Update(down);
                        UiInput up = down;
                        up.time = 1.15;
                        up.mouseDown = false;
                        up.mouseReleased = true;
                        (void)addPage.Update(up);
                        UiInput hover;
                        hover.time = 1.3;
                        hover.mouseX = card.center().x;
                        hover.mouseY = card.center().y;
                        (void)addPage.Update(hover);
                    }
                    if (openMenu) {
                        const Rect row = addPage.FolderRowRect(0);
                        UiInput rightDown;
                        rightDown.time = 1.4;
                        rightDown.mouseX = row.x + 90.0f;
                        rightDown.mouseY = row.center().y;
                        rightDown.mousePressedRight = true;
                        (void)addPage.Update(rightDown);
                        const Rect item = addPage.ContextMenuItemRect(
                            AddExplorerAction::NewFolder);
                        UiInput hover;
                        hover.time = 1.5;
                        hover.mouseX = item.center().x;
                        hover.mouseY = item.center().y;
                        (void)addPage.Update(hover);
                    }
                    DrawList addDraw;
                    addPage.Draw(addDraw);
                    const std::filesystem::path addPath = outputDir / filename;
                    if (!addRenderer.RenderOffscreen(addDraw, addFonts, theme.contentBg,
                                                     platform::PathToUtf8(addPath))) {
                        report << "FAIL " << filename << " (render failed)\n";
                        ++failures;
                        return;
                    }
                    report << "OK " << filename << " (" << addDraw.Vertices().size()
                           << " vertices)\n";
                };
                renderAddScene("add-dialog-dark.png", true, false, false);
                renderAddScene("add-dialog-light.png", false, true, false);
                renderAddScene("add-dialog-menu-dark.png", true, false, true);
                addRenderer.Shutdown();
            }
        }
    }

    // The File -> Package window content (Windows platform tab + 打包 button)
    // at its default 720x520 client size.
    {
        FontAtlas packageFonts;
        if (!packageFonts.Load()) {
            report << "FAIL package window font load\n";
            ++failures;
        } else {
            UiRenderer packageRenderer(vulkan);
            if (!packageRenderer.InitializeOffscreen({720, 520})) {
                report << "FAIL package window offscreen renderer initialization\n";
                ++failures;
            } else {
                auto renderPackageScene = [&](const char* filename, bool dark) {
                    const Theme theme = MakeTheme(dark);
                    PackagePage packagePage(packageFonts, workspaceProject);
                    packagePage.SetTheme(theme);
                    packagePage.SetViewport(720.0f, 520.0f, 1.0f);
                    packagePage.PreloadFonts();
                    UiInput idle;
                    idle.time = 2.0;
                    idle.mouseX = 40.0f;
                    idle.mouseY = 40.0f;
                    (void)packagePage.Update(idle);
                    DrawList packageDraw;
                    packagePage.Draw(packageDraw);
                    const std::filesystem::path packagePath = outputDir / filename;
                    if (!packageRenderer.RenderOffscreen(packageDraw, packageFonts,
                                                         theme.contentBg,
                                                         platform::PathToUtf8(packagePath))) {
                        report << "FAIL " << filename << " (render failed)\n";
                        ++failures;
                        return;
                    }
                    report << "OK " << filename << " ("
                           << packageDraw.Vertices().size() << " vertices)\n";
                };
                renderPackageScene("package-dialog-dark.png", true);
                renderPackageScene("package-dialog-light.png", false);
                packageRenderer.Shutdown();
            }
        }
    }

    // A 150% DPI render verifies that logical layout, font rasterization and
    // clipping scale correctly on the common Windows laptop configuration.
    UiRenderer hiDpiRenderer(vulkan);
    if (!hiDpiRenderer.InitializeOffscreen({1800, 1200})) {
        report << "FAIL high-DPI renderer initialization\n";
        ++failures;
    } else {
        page.SetViewport(1800.0f, 1200.0f, 1.5f);
        page.SetTheme(MakeTheme(true));
        page.ResetTransientUiForPreview();
        page.SetSection(Section::Projects);
        page.SetSearch("");
        UiInput input;
        input.time = 1.0;
        input.mouseX = 900.0f;
        input.mouseY = 365.0f;
        (void)page.Update(input);
        DrawList hiDraw;
        page.Draw(hiDraw);
        const std::filesystem::path hiPath = outputDir / "projects-dark-150.png";
        if (hiDpiRenderer.RenderOffscreen(hiDraw, fonts, MakeTheme(true).contentBg,
                                          platform::PathToUtf8(hiPath))) {
            report << "OK projects-dark-150.png (" << hiDraw.Vertices().size()
                   << " vertices)\n";
        } else {
            report << "FAIL projects-dark-150.png\n";
            ++failures;
        }

        editorPage.CloseTransientForPreview();
        editorPage.ResetWorkspaceForPreview();
        editorPage.SetProjectRoot(workspaceProject);
        editorPage.SetTheme(MakeTheme(true));
        editorPage.SetViewport(1800.0f, 1200.0f, 1.5f);
        editorPage.Workspace().OpenPanel(PanelType::FileExplorer);
        editorPage.Workspace().ExpandExplorerPathForPreview(
            editorPage.Workspace().PanelIdAt(0), workspaceProject / L"src");
        UiInput workspaceInput;
        workspaceInput.time = 1.2;
        workspaceInput.mouseX = 250.0f;
        workspaceInput.mouseY = 330.0f;
        (void)editorPage.Update(workspaceInput);
        DrawList hiEditorDraw;
        editorPage.Draw(hiEditorDraw);
        const std::filesystem::path hiEditorPath =
            outputDir / "workspace-file-explorer-dark-150.png";
        if (hiDpiRenderer.RenderOffscreen(hiEditorDraw, editorFonts, MakeTheme(true).editorBg,
                                          platform::PathToUtf8(hiEditorPath))) {
            report << "OK workspace-file-explorer-dark-150.png ("
                   << hiEditorDraw.Vertices().size() << " vertices)\n";
        } else {
            report << "FAIL workspace-file-explorer-dark-150.png\n";
            ++failures;
        }
        hiDpiRenderer.Shutdown();
    }

    const GpuShadowStats gpuShadowStats = QueryGpuShadowStats();
    const char* gpuShadowState =
        gpuShadowStats.available
            ? "active"
            : (gpuShadowStats.dispatches > 0 || !gpuShadowStats.unavailableReason.empty()
                   ? "software fallback"
                   : "standby (adaptive selection is using the faster CPU path)");
    report << "gpu shadow compute: "
           << gpuShadowState
           << ", dispatches=" << gpuShadowStats.dispatches
           << ", cells=" << gpuShadowStats.cells;
    if (gpuShadowStats.available) {
        report << ", last_ms=" << gpuShadowStats.lastDispatchMilliseconds;
    } else if (!gpuShadowStats.unavailableReason.empty()) {
        report << ", reason=" << gpuShadowStats.unavailableReason;
    }
    report << "\n";
    const MaterialGpuStats materialGpu = QueryMaterialGpuStats();
    report << "gpu material compute: " << (materialGpu.available ? "active" : "unavailable")
           << ", dispatches=" << materialGpu.dispatches
           << ", previews=" << materialGpu.previewDispatches
           << ", bakes=" << materialGpu.bakeDispatches
           << ", pixels=" << materialGpu.pixels
           << ", last_ms=" << materialGpu.lastDispatchMilliseconds;
    if (!materialGpu.deviceName.empty()) {
        report << ", device=" << materialGpu.deviceName;
    }
    if (!materialGpu.unavailableReason.empty()) {
        report << ", reason=" << materialGpu.unavailableReason;
    }
    report << "\n";
    const int validationErrors = ValidationErrorCount();
    report << "validation errors: " << validationErrors << "\n";
    report << (failures == 0 ? "RESULT PASS\n" : "RESULT FAIL\n");
    report.flush();
    LogInfo("Preview finished with %d failure(s), %d validation error(s)", failures,
            validationErrors);

    renderer.Shutdown();
    vulkan.Shutdown();
    std::filesystem::remove_all(workspaceProject, ec);
    return failures == 0 ? 0 : 2;
}

int RunEditorWindowSmokeTest(bool enableValidation) {
    if (!glfwInit()) {
        LogError("Editor smoke test: glfwInit failed");
        return 1;
    }
    EditorWindow editor;
    if (!editor.Create("Smoke Test", true, false, enableValidation)) {
        LogError("Editor smoke test: could not create the hidden editor window");
        glfwTerminate();
        return 1;
    }
    const bool stayedHidden =
        glfwGetWindowAttrib(editor.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    bool rendered = true;
    for (int i = 0; i < 4; ++i) {
        glfwPollEvents();
        rendered = editor.RenderFrame() && rendered;
    }
    editor.ApplyTheme(false);
    rendered = editor.RenderFrame() && rendered;
    editor.ApplyTheme(true);
    rendered = editor.RenderFrame() && rendered;

    ShortcutManager smokeShortcuts;
    SettingsWindow settings;
    if (!settings.Create(smokeShortcuts, {}, true, false, enableValidation, editor.Window())) {
        LogError("Editor smoke test: could not create the hidden settings window");
        editor.Destroy();
        glfwTerminate();
        return 1;
    }
    const bool settingsStayedHidden =
        glfwGetWindowAttrib(settings.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    const char* settingsTitle = glfwGetWindowTitle(settings.Window());
    const bool settingsTitled = settingsTitle && std::string(settingsTitle) == "设置";
    const bool settingsDecorated =
        glfwGetWindowAttrib(settings.Window(), GLFW_DECORATED) == GLFW_TRUE;
    for (int i = 0; i < 3; ++i) {
        glfwPollEvents();
        rendered = settings.RenderFrame() && rendered;
    }
    settings.ApplyTheme(false);
    rendered = settings.RenderFrame() && rendered;
    settings.Destroy();

    AddWindow addWindow;
    if (!addWindow.Create(std::filesystem::temp_directory_path(), true, false,
                          enableValidation, editor.Window())) {
        LogError("Editor smoke test: could not create the hidden add window");
        editor.Destroy();
        glfwTerminate();
        return 1;
    }
    const bool addStayedHidden =
        glfwGetWindowAttrib(addWindow.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    const char* addTitle = glfwGetWindowTitle(addWindow.Window());
    const bool addTitled = addTitle && std::string(addTitle) == "添加";
    const bool addDecorated =
        glfwGetWindowAttrib(addWindow.Window(), GLFW_DECORATED) == GLFW_TRUE;
    for (int i = 0; i < 3; ++i) {
        glfwPollEvents();
        rendered = addWindow.RenderFrame() && rendered;
    }
    addWindow.ApplyTheme(false);
    rendered = addWindow.RenderFrame() && rendered;
    addWindow.Destroy();

    PackageWindow packageWindow;
    if (!packageWindow.Create(std::filesystem::temp_directory_path(), true, false,
                              enableValidation, editor.Window())) {
        LogError("Editor smoke test: could not create the hidden package window");
        editor.Destroy();
        glfwTerminate();
        return 1;
    }
    const bool packageStayedHidden =
        glfwGetWindowAttrib(packageWindow.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    const char* packageTitle = glfwGetWindowTitle(packageWindow.Window());
    const bool packageTitled = packageTitle && std::string(packageTitle) == "打包";
    const bool packageDecorated =
        glfwGetWindowAttrib(packageWindow.Window(), GLFW_DECORATED) == GLFW_TRUE;
    for (int i = 0; i < 3; ++i) {
        glfwPollEvents();
        rendered = packageWindow.RenderFrame() && rendered;
    }
    packageWindow.ApplyTheme(false);
    rendered = packageWindow.RenderFrame() && rendered;
    packageWindow.Destroy();

    editor.Destroy();
    glfwTerminate();
    const bool hidden =
        stayedHidden && settingsStayedHidden && addStayedHidden && packageStayedHidden;
    const bool windowsOk = settingsTitled && settingsDecorated && addTitled && addDecorated &&
                           packageTitled && packageDecorated;
    LogInfo("Editor smoke test %s (windows remained hidden: %s, settings/add/package titled "
            "and decorated: %s, frames rendered: %s)",
            (hidden && windowsOk && rendered) ? "passed" : "failed",
            hidden ? "yes" : "no", windowsOk ? "yes" : "no", rendered ? "yes" : "no");
    return (hidden && windowsOk && rendered) ? 0 : 1;
}

namespace {

// Kept out of RunSelfTest's own stack frame: Debug builds have a small stack
// and the main self-test already carries a very large frame.
template <typename Check>
void RunUnboundSceneTitleDropSelfTest(FontAtlas& fonts,
                                      const std::filesystem::path& sceneProject,
                                      const std::filesystem::path& sceneA, Check& check) {
    // Dropping an .iscene from the engine explorer onto the title bar of an
    // unbound (empty) scene editor must bind and open that scene.
    EditorWorkspace emptyDropWs(fonts, sceneProject);
    emptyDropWs.SetViewport(1280.0f, 800.0f, 1.0f);
    emptyDropWs.SetTheme(MakeTheme(true));
    const int emptyDropExplorer = emptyDropWs.OpenPanel(PanelType::FileExplorer);
    const int emptyDropScene = emptyDropWs.OpenPanel(PanelType::SceneEditor);
    emptyDropWs.ExpandExplorerPathForPreview(emptyDropExplorer, sceneProject);
    UiInput emptyDropSettle;
    emptyDropSettle.time = 31.7;
    emptyDropSettle.mouseX = 640.0f;
    emptyDropSettle.mouseY = 400.0f;
    (void)emptyDropWs.Update(emptyDropSettle);
    check(emptyDropWs.ScenePath(emptyDropScene).empty() &&
              emptyDropWs.PanelTitleAt(1) == "场景编辑器",
          "unbound scene editor drag probe: starts without a bound scene");
    int emptyDropRow = -1;
    for (int i = 0; i < emptyDropWs.ExplorerRowCount(emptyDropExplorer); ++i) {
        if (emptyDropWs.ExplorerRowName(emptyDropExplorer, i) == "level.iscene") {
            emptyDropRow = i;
            break;
        }
    }
    const Rect emptyDropRowRect =
        emptyDropRow >= 0 ? emptyDropWs.ExplorerRowRect(emptyDropExplorer, emptyDropRow)
                          : Rect{};
    const Rect emptyDropTitle = emptyDropWs.PanelHeaderRect(emptyDropScene);
    bool emptyDropOverTitle = false;
    bool emptyDropAccepted = false;
    if (emptyDropRow >= 0 && emptyDropRowRect.w > 1.0f && emptyDropTitle.w > 1.0f) {
        UiInput down;
        down.time = 31.8;
        down.mouseX = emptyDropRowRect.x + 80.0f;
        down.mouseY = emptyDropRowRect.center().y;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)emptyDropWs.Update(down);
        UiInput move = down;
        move.time = 31.85;
        move.mousePressed = false;
        move.mouseX = emptyDropTitle.center().x;
        move.mouseY = emptyDropTitle.center().y;
        (void)emptyDropWs.Update(move);
        emptyDropOverTitle = emptyDropWs.IsDraggingFiles();
        UiInput up = move;
        up.time = 31.9;
        up.mouseDown = false;
        up.mouseReleased = true;
        (void)emptyDropWs.Update(up);
        emptyDropAccepted = !emptyDropWs.IsDraggingFiles() &&
                            emptyDropWs.ScenePath(emptyDropScene) == sceneA &&
                            emptyDropWs.PanelTitleAt(1) == "level.iscene";
    }
    check(emptyDropOverTitle && emptyDropAccepted,
          "dragging level.iscene from the explorer onto the title bar of an unbound scene editor binds and opens it (no dead drop when no scene was open)");
}

template <typename Check>
void RunFixedGridRenderDistanceSelfTest(EditorWorkspace& viewWs, int viewPanel, Check& check) {
    // The perspective grid's faded render distance is a world-space constant:
    // zooming the orbit camera must not change the emitted grid colours
    // (which encode depth fade and extent).
    const float savedYaw = viewWs.SceneViewYaw(viewPanel);
    const float savedPitch = viewWs.SceneViewPitch(viewPanel);
    const float savedDistance = viewWs.SceneViewDistance(viewPanel);
    const Vec3 savedTarget = viewWs.SceneViewTarget(viewPanel);
    const bool savedPerspective = viewWs.SceneViewPerspective(viewPanel);
    // Keep the eye and orientation identical and only move the orbit pivot
    // along the view ray, so any colour change can only come from the grid
    // depending on view.distance.
    const float gridYaw = 0.65f;
    const float gridPitch = 0.42f;
    const Vec3 gridDir{std::cos(gridPitch) * std::sin(gridYaw),
                       -std::cos(gridPitch) * std::cos(gridYaw), std::sin(gridPitch)};
    const Vec3 gridEye{gridDir.x * 15.0f, gridDir.y * 15.0f, gridDir.z * 15.0f};
    auto axisXColors = [&](float distance) {
        const Vec3 pivot{gridEye.x - gridDir.x * distance, gridEye.y - gridDir.y * distance,
                         gridEye.z - gridDir.z * distance};
        viewWs.SetSceneViewForPreview(viewPanel, gridYaw, gridPitch, distance, pivot, true);
        DrawList gridDraw;
        viewWs.Draw(gridDraw);
        std::vector<uint32_t> colors;
        for (const UiVertex& vertex : gridDraw.Vertices()) {
            const uint8_t r = static_cast<uint8_t>(vertex.color & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((vertex.color >> 8) & 0xFFu);
            const uint8_t b = static_cast<uint8_t>((vertex.color >> 16) & 0xFFu);
            if (r == 0xE5 && g == 0x48 && b == 0x4D) {
                colors.push_back(vertex.color);
            }
        }
        std::sort(colors.begin(), colors.end());
        return colors;
    };
    const std::vector<uint32_t> zoomedOutAxisColors = axisXColors(30.0f);
    const std::vector<uint32_t> zoomedInAxisColors = axisXColors(2.0f);
    {
        viewWs.SetSceneViewForPreview(viewPanel, 0.55f, 0.3f, kSceneViewMinDistance,
                                      {0.0f, 0.0f, 0.0f}, true);
        DrawList closeDraw;
        viewWs.Draw(closeDraw);
        size_t grayGrid = 0;
        size_t finiteGrayGrid = 0;
        float maxAbs = 0.0f;
        for (const UiVertex& vertex : closeDraw.Vertices()) {
            const uint32_t r = vertex.color & 0xFFu;
            const uint32_t g = (vertex.color >> 8) & 0xFFu;
            const uint32_t b = (vertex.color >> 16) & 0xFFu;
            const uint32_t a = (vertex.color >> 24) & 0xFFu;
            if (r == g && g == b && (r == 0xC8u || r == 0xD2u) && a > 0 && a < 255) {
                ++grayGrid;
                if (std::isfinite(vertex.x) && std::isfinite(vertex.y)) {
                    ++finiteGrayGrid;
                    maxAbs = std::max(maxAbs, std::max(std::fabs(vertex.x), std::fabs(vertex.y)));
                }
            }
        }
        // Drawing every fine level out to the fixed world render distance
        // emitted over 100k grid vertices here and piled their
        // translucent lines into a white band near the horizon. The
        // density-limited LOD keeps the close-zoom grid far smaller and finite.
        // At the lowered 0.01 minimum the eye is closer to the ground, so the
        // fixed 0.5-unit cells cover fewer projected lines than at 0.02, but
        // the geometry stays finite, bounded and substantial.
        check(grayGrid > 500 && grayGrid < 80000 && finiteGrayGrid == grayGrid &&
                  std::isfinite(maxAbs),
              "at the closest zoom the perspective grid stays finite and bounded instead of piling sub-pixel lines into a bright horizon");
        viewWs.SetSceneViewForPreview(viewPanel, 2.394f, 0.082f, kSceneViewMinDistance,
                                      {0.98f, 1.06f, 0.57f}, true);
        DrawList grazingDraw;
        viewWs.Draw(grazingDraw);
        size_t grazingGray = 0;
        size_t grazingFinite = 0;
        for (const UiVertex& vertex : grazingDraw.Vertices()) {
            const uint32_t r = vertex.color & 0xFFu;
            const uint32_t g = (vertex.color >> 8) & 0xFFu;
            const uint32_t b = (vertex.color >> 16) & 0xFFu;
            const uint32_t a = (vertex.color >> 24) & 0xFFu;
            if (r == g && g == b && (r == 0xC8u || r == 0xD2u) && a > 0 && a < 255) {
                ++grazingGray;
                if (std::isfinite(vertex.x) && std::isfinite(vertex.y)) {
                    ++grazingFinite;
                }
            }
        }
        // Looking almost horizontally across the ground from a low, closely
        // zoomed eye is the worst case for the grid: the fine LOD levels crowd
        // together right below the horizon. With the old 1.25 px spacing limit
        // those rows beat against the pixel raster into wavy moire bands; this
        // view emitted 279k grid vertices then. The 4 px decimal ladder keeps
        // every emitted level cleanly separated, and each level crossfades
        // from faint minor lines to a bold major grid as the finer level fades
        // out, so no dense rows ripple and no hard LOD patches appear. The
        // fixed 0.5-unit minimum cell also stops the closest zoom from
        // spawning ever finer sub-grids, so the emitted geometry stays small.
        check(grazingGray > 4000 && grazingGray < 40000 &&
                  grazingFinite == grazingGray,
              "a low grazing close-zoom view keeps the perspective grid to cleanly separated LOD levels (no dense sub-pixel rows that ripple into moire)");
    }
    viewWs.SetSceneViewForPreview(viewPanel, savedYaw, savedPitch, savedDistance, savedTarget,
                                  savedPerspective);
    check(!zoomedOutAxisColors.empty() && zoomedOutAxisColors == zoomedInAxisColors,
          "the perspective 3D view grid keeps a fixed world-space render distance and depth fade when the wheel changes zoom instead of growing or shrinking with the camera distance");
}

template <typename Check>
void RunGridDepthOcclusionSelfTest(FontAtlas& fonts, const std::filesystem::path& workRoot,
                                   Check& check) {
    // The XY ground grid is a depth-tested overlay: geometry above the ground
    // hides grid lines behind it, while grid lines in front of geometry below
    // the ground stay visible and are emitted after the shaded surfaces.
    struct GridProbe {
        size_t grayVertices = 0;
        size_t firstGrayVertex = std::numeric_limits<size_t>::max();
        size_t visibleGrayTriangles = 0;
        size_t totalVertices = 0;
        bool loaded = false;
    };
    const auto writeScene = [&](const wchar_t* name, bool addCube, Vec3 position, Vec3 scale) {
        const std::filesystem::path path = workRoot / name;
        SceneDocument document;
        if (addCube) {
            const int cube = document.AddCubeObject(document.RootCollection());
            if (SceneObject* object = document.FindObject(cube)) {
                object->transform.position = position;
                object->transform.scale = scale;
            }
        }
        (void)document.SaveToFile(path);
        return path;
    };
    const std::filesystem::path emptyPath = writeScene(L"grid-depth-empty.iscene", false, {},
                                                       {});
    // Entirely below the ground: the z=0 grid plane is in front of every
    // pixel of this cube, so no grid line may be removed.
    const std::filesystem::path belowPath = writeScene(
        L"grid-depth-below.iscene", true, {0.0f, 0.0f, -2.0f}, {4.0f, 4.0f, 1.0f});
    // A huge slab floating above the ground covers the whole view: every
    // ground pixel is behind it, so every gray grid line must be hidden.
    const std::filesystem::path abovePath = writeScene(
        L"grid-depth-above.iscene", true, {0.0f, 0.0f, 3.0f}, {24.0f, 24.0f, 1.0f});
    const auto probe = [&](const std::filesystem::path& path) {
        GridProbe result;
        EditorWorkspace workspace(fonts, workRoot);
        workspace.SetViewport(1280.0f, 800.0f, 1.0f);
        workspace.SetTheme(MakeTheme(true));
        const int panel = workspace.OpenSceneEditor(path);
        if (panel < 0) {
            return result;
        }
        UiInput idle;
        idle.time = 10.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)workspace.Update(idle);
        workspace.SetSceneViewForPreview(panel, 0.65f, 1.15f, 12.0f, {0.0f, 0.0f, 0.0f}, true);
        DrawList draw;
        workspace.Draw(draw);
        result.loaded = true;
        const std::vector<UiVertex>& vertices = draw.Vertices();
        result.totalVertices = vertices.size();
        for (size_t i = 0; i < vertices.size(); ++i) {
            const uint32_t color = vertices[i].color;
            const uint32_t r = color & 0xFFu;
            const uint32_t g = (color >> 8) & 0xFFu;
            const uint32_t b = (color >> 16) & 0xFFu;
            const uint32_t a = (color >> 24) & 0xFFu;
            if (r == g && g == b && (r == 0xC8u || r == 0xD2u) && a > 0u && a < 255u) {
                if (result.firstGrayVertex == std::numeric_limits<size_t>::max()) {
                    result.firstGrayVertex = i;
                }
                ++result.grayVertices;
            }
        }
        // Emitted grid geometry extends far beyond the viewport (the GPU
        // scissor clips it). Count only gray line triangles whose bounding box
        // overlaps the viewport so the occlusion check measures what can
        // actually be seen.
        const auto isGridGray = [](uint32_t color) {
            const uint32_t r = color & 0xFFu;
            const uint32_t g = (color >> 8) & 0xFFu;
            const uint32_t b = (color >> 16) & 0xFFu;
            return r == g && g == b && (r == 0xC8u || r == 0xD2u);
        };
        for (const DrawCommand& command : draw.Commands()) {
            if (command.kind != PrimitiveKind::Solid || !command.clip) {
                continue;
            }
            const Rect& scissor = command.scissor;
            const uint32_t end = command.first + command.count;
            for (uint32_t i = command.first; i + 2 < end; i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (!isGridGray(a.color) || !isGridGray(b.color) || !isGridGray(c.color)) {
                    continue;
                }
                if (((a.color | b.color | c.color) >> 24) == 0u) {
                    continue;
                }
                const float minX = std::min({a.x, b.x, c.x});
                const float maxX = std::max({a.x, b.x, c.x});
                const float minY = std::min({a.y, b.y, c.y});
                const float maxY = std::max({a.y, b.y, c.y});
                if (maxX > scissor.x + 0.5f && minX < scissor.right() - 0.5f &&
                    maxY > scissor.y + 0.5f && minY < scissor.bottom() - 0.5f) {
                    ++result.visibleGrayTriangles;
                }
            }
        }
        return result;
    };
    const GridProbe empty = probe(emptyPath);
    const GridProbe below = probe(belowPath);
    const GridProbe above = probe(abovePath);
    check(empty.loaded && below.loaded && above.loaded && empty.visibleGrayTriangles > 100 &&
              below.visibleGrayTriangles == empty.visibleGrayTriangles &&
              below.firstGrayVertex > empty.firstGrayVertex &&
              above.visibleGrayTriangles == 0,
          "the 3D view grid is depth-tested against shaded geometry: a slab above the ground hides every grid line behind it (" +
              std::to_string(above.visibleGrayTriangles) + " visible gray triangles of " +
              std::to_string(above.grayVertices) + " emitted vertices), while the grid in front of a cube below the ground stays complete (" +
              std::to_string(below.visibleGrayTriangles) + " vs " +
              std::to_string(empty.visibleGrayTriangles) +
              ") and is emitted after the mesh surfaces [first empty=" +
                  std::to_string(empty.firstGrayVertex) + " below=" +
                  std::to_string(below.firstGrayVertex) + " above=" +
                  std::to_string(above.firstGrayVertex) + " total=" +
                  std::to_string(empty.totalVertices) + "/" +
                  std::to_string(below.totalVertices) + "/" +
                  std::to_string(above.totalVertices) + "]");

    // Regression for a panned orbit pivot restored at the near limit (the
    // saved 123.iscene state): the camera is already 0.01 from a target several
    // units away from the cube, so shrinking the distance further is
    // impossible and plain pivot zoom can never enlarge the cube. Wheel zoom
    // must anchor to the surface under the cursor and walk the pivot/eye
    // toward it until the cube fills the view again.
    const std::filesystem::path anchorPath =
        writeScene(L"zoom-anchor-recovery.iscene", true, {0.0f, 0.0f, 0.0f},
                   {1.0f, 1.0f, 1.0f});
    EditorWorkspace anchorWs(fonts, workRoot);
    anchorWs.SetViewport(1280.0f, 800.0f, 1.0f);
    anchorWs.SetTheme(MakeTheme(true));
    const int anchorCubeId = anchorWs.OpenSceneEditor(anchorPath);
    int anchorCube = -1;
    for (int i = 0; i < anchorWs.OutlinerRowCount(anchorCubeId); ++i) {
        if (!anchorWs.OutlinerRowIsCollection(anchorCubeId, i) &&
            anchorWs.OutlinerRowName(anchorCubeId, i) == "正方体") {
            anchorCube = i;
            break;
        }
    }
    const int anchorObjectId =
        anchorCube >= 0 ? anchorWs.OutlinerRowId(anchorCubeId, anchorCube) : -1;
    UiInput anchorIdle;
    anchorIdle.time = 20.0;
    anchorIdle.mouseX = 640.0f;
    anchorIdle.mouseY = 400.0f;
    (void)anchorWs.Update(anchorIdle);
    const Vec3 pannedTarget{1.76589f, -2.61798f, 1.90614f};
    anchorWs.SetSceneViewForPreview(anchorCubeId, 13.2311907f, 0.53579569f, 0.01f,
                                    pannedTarget, true);
    Vec2 cubeCentre{};
    int projectedVertices = 0;
    for (int i = 0; i < 8; ++i) {
        Vec2 vertex{};
        if (anchorWs.SceneMeshVertexScreenPosition(anchorCubeId, anchorObjectId, i, vertex)) {
            cubeCentre.x += vertex.x;
            cubeCentre.y += vertex.y;
            ++projectedVertices;
        }
    }
    const float beforeTargetDistance = std::sqrt(
        pannedTarget.x * pannedTarget.x + pannedTarget.y * pannedTarget.y +
        pannedTarget.z * pannedTarget.z);
    const bool projectedAnchor = projectedVertices == 8;
    if (projectedAnchor) {
        cubeCentre.x /= static_cast<float>(projectedVertices);
        cubeCentre.y /= static_cast<float>(projectedVertices);
        for (int i = 0; i < 10; ++i) {
            UiInput wheel;
            wheel.time = anchorIdle.time + 0.1 * static_cast<double>(i + 1);
            wheel.mouseX = cubeCentre.x;
            wheel.mouseY = cubeCentre.y;
            wheel.scrollY = 1.0f;
            (void)anchorWs.Update(wheel);
        }
    }
    const Vec3 recoveredTarget = anchorWs.SceneViewTarget(anchorCubeId);
    const float afterTargetDistance = std::sqrt(
        recoveredTarget.x * recoveredTarget.x + recoveredTarget.y * recoveredTarget.y +
        recoveredTarget.z * recoveredTarget.z);
    check(projectedAnchor && anchorObjectId >= 0 && beforeTargetDistance > 3.0f &&
              afterTargetDistance < 1.0f &&
              std::fabs(anchorWs.SceneViewDistance(anchorCubeId) - kSceneViewMinDistance) <
                  1.0e-5f,
          "wheel zoom on a cube with a panned pivot at the 0.01 near limit walks the orbit target back onto the hovered surface instead of stalling off-axis (pivot distance " +
              std::to_string(beforeTargetDistance) + " -> " +
              std::to_string(afterTargetDistance) + ")");
}

template <typename Check>
void RunMultiInstanceStoresSelfTest(const std::filesystem::path& workRoot, Check& check) {
    std::error_code ec;
        // Two ProjectStore objects model two engine processes sharing
        // %APPDATA%\IntroEngine\projects.json. The second one stays stale in
        // memory while the first creates a project; its next mutation must
        // merge with disk instead of saving its old snapshot back.
        const std::filesystem::path sharedStoreDir = workRoot / L"multi-instance-projects";
        const std::filesystem::path parentA = workRoot / L"multi-instance-parent-a";
        const std::filesystem::path parentB = workRoot / L"multi-instance-parent-b";
        std::filesystem::remove_all(sharedStoreDir, ec);
        std::filesystem::create_directories(sharedStoreDir, ec);
        std::filesystem::create_directories(parentA, ec);
        std::filesystem::create_directories(parentB, ec);
        ProjectStore instanceA(sharedStoreDir);
        ProjectStore instanceB(sharedStoreDir);
        const bool loadedA = instanceA.Load();
        const bool loadedB = instanceB.Load();
        Project alpha;
        Project beta;
        std::string multiError;
        const bool createdAlpha =
            instanceA.CreateProject("SharedAlpha", parentA, alpha, multiError);
        // instanceB still held an empty list from before alpha existed.
        const bool createdBeta =
            instanceB.CreateProject("SharedBeta", parentB, beta, multiError);
        check(loadedA && loadedB && createdAlpha && createdBeta &&
                  !alpha.id.empty() && !beta.id.empty() && alpha.id != beta.id,
              "multi-instance project store: two instances can create projects in the shared store without losing either");
        const bool favoriteAlpha = instanceA.SetFavorite(alpha.id, true);
        const bool favoriteBeta = instanceB.SetFavorite(beta.id, true);
        const bool resizedA = (instanceA.SetNavWidth(318.0f), true);
        ProjectStore verifyStore(sharedStoreDir);
        const bool verifyLoaded = verifyStore.Load();
        const Project* storedAlpha =
            verifyLoaded ? verifyStore.FindById(alpha.id) : nullptr;
        const Project* storedBeta = verifyLoaded ? verifyStore.FindById(beta.id) : nullptr;
        check(favoriteAlpha && favoriteBeta && resizedA && verifyLoaded &&
                  verifyStore.Projects().size() == 2 && storedAlpha && storedBeta &&
                  storedAlpha->favorite && storedBeta->favorite &&
                  std::fabs(verifyStore.NavWidth() - 318.0f) < 0.01f,
              "multi-instance project store: favourites and nav width from stale instances merge with newer projects instead of overwriting them");
        const bool removedAlpha = instanceB.RemoveFromList(alpha.id);
        ProjectStore refreshedStore(sharedStoreDir);
        const bool refreshed = refreshedStore.Load();
        check(removedAlpha && refreshed && refreshedStore.Projects().size() == 1 &&
                  refreshedStore.FindById(alpha.id) == nullptr &&
                  refreshedStore.FindById(beta.id) != nullptr &&
                  std::fabs(refreshedStore.NavWidth() - 318.0f) < 0.01f,
              "multi-instance project store: removing one project keeps projects and settings written by other instances");

        // Editor stores are isolated per project. Concurrent saves for many
        // projects must keep every entry and leave no fixed-name temp files.
        const std::filesystem::path multiLayoutDir = workRoot / L"multi-instance-layout";
        std::filesystem::remove_all(multiLayoutDir, ec);
        std::filesystem::create_directories(multiLayoutDir, ec);
        const std::filesystem::path sharedLayoutFile = multiLayoutDir / L"editor_layout.json";
        constexpr int kLayoutWorkers = 6;
        constexpr int kLayoutSavesPerWorker = 10;
        std::atomic<int> layoutFailures{0};
        std::vector<std::thread> layoutThreads;
        for (int worker = 0; worker < kLayoutWorkers; ++worker) {
            layoutThreads.emplace_back([&, worker]() {
                for (int i = 0; i < kLayoutSavesPerWorker; ++i) {
                    const std::string key =
                        "project-" + std::to_string(worker) + "-" + std::to_string(i);
                    const std::string payload =
                        "{\"worker\":" + std::to_string(worker) + ",\"iteration\":" +
                        std::to_string(i) + "}";
                    if (!SaveProjectLayout(sharedLayoutFile,
                                           workRoot / platform::Utf8ToWide(key), payload)) {
                        ++layoutFailures;
                    }
                }
            });
        }
        for (std::thread& thread : layoutThreads) {
            thread.join();
        }
        bool allLayoutsPresent = true;
        for (int worker = 0; worker < kLayoutWorkers; ++worker) {
            for (int i = 0; i < kLayoutSavesPerWorker; ++i) {
                const std::string key =
                    "project-" + std::to_string(worker) + "-" + std::to_string(i);
                std::string loaded;
                if (!LoadProjectLayout(sharedLayoutFile, workRoot / platform::Utf8ToWide(key),
                                       loaded)) {
                    allLayoutsPresent = false;
                }
            }
        }
        int leftoverTempFiles = 0;
        for (const auto& entry : std::filesystem::directory_iterator(multiLayoutDir, ec)) {
            if (entry.path().filename().wstring().find(L".tmp.") != std::wstring::npos) {
                ++leftoverTempFiles;
            }
        }
        check(layoutFailures.load() == 0 && allLayoutsPresent && leftoverTempFiles == 0,
              "multi-instance editor layouts: concurrent saves for different projects preserve every per-project layout entry and leave no shared temp file");

        // Shortcut settings merge per action: two editors loaded the same file
        // each change a different action, and both changes survive.
        const std::filesystem::path sharedShortcuts = workRoot / L"multi-instance-shortcuts.json";
        std::filesystem::remove(sharedShortcuts, ec);
        KeyBinding customAdd;
        customAdd.key = GLFW_KEY_K;
        customAdd.ctrl = true;
        customAdd.shift = true;
        ShortcutManager seedShortcuts;
        seedShortcuts.SetBinding(ShortcutAction::Add, customAdd);
        const bool seeded = seedShortcuts.Save(sharedShortcuts);
        ShortcutManager shortcutInstanceA;
        ShortcutManager shortcutInstanceB;
        const bool bothLoaded = shortcutInstanceA.Load(sharedShortcuts) &&
                                shortcutInstanceB.Load(sharedShortcuts);
        KeyBinding customOpen;
        customOpen.key = GLFW_KEY_F9;
        customOpen.ctrl = true;
        KeyBinding customSave;
        customSave.key = GLFW_KEY_F10;
        customSave.shift = true;
        shortcutInstanceA.SetBinding(ShortcutAction::Open, customOpen);
        const bool savedA = shortcutInstanceA.Save(sharedShortcuts);
        shortcutInstanceB.SetBinding(ShortcutAction::Save, customSave);
        const bool savedB = shortcutInstanceB.Save(sharedShortcuts);
        ShortcutManager mergedShortcuts;
        const bool mergedLoaded = mergedShortcuts.Load(sharedShortcuts);
        check(seeded && bothLoaded && savedA && savedB && mergedLoaded &&
                  mergedShortcuts.Binding(ShortcutAction::Add) == customAdd &&
                  mergedShortcuts.Binding(ShortcutAction::Open) == customOpen &&
                  mergedShortcuts.Binding(ShortcutAction::Save) == customSave,
              "multi-instance shortcuts: saving from two instances merges changed bindings for different actions without losing either");
        // An explicit restore-defaults must still override every action,
        // including one customised by another running instance.
        shortcutInstanceA.ResetDefaults();
        const bool resetSaved = shortcutInstanceA.Save(sharedShortcuts);
        ShortcutManager resetShortcuts;
        check(resetSaved && resetShortcuts.Load(sharedShortcuts) &&
                  resetShortcuts.Binding(ShortcutAction::Add) ==
                      ShortcutManager::DefaultBinding(ShortcutAction::Add) &&
                  resetShortcuts.Binding(ShortcutAction::Open) ==
                      ShortcutManager::DefaultBinding(ShortcutAction::Open) &&
                  resetShortcuts.Binding(ShortcutAction::Save) ==
                      ShortcutManager::DefaultBinding(ShortcutAction::Save),
              "multi-instance shortcuts: an explicit restore-defaults save overrides custom bindings written by other instances");
}
