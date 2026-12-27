// Material document identity, navigation, inspector editing, wiring, baking, and reload.
        // ---- Material panel document identity: title bar, open by picker /
        // drag, and layout persistence of the opened .imaterial file. ---------
        std::filesystem::create_directories(materialRoot / L"Materials", ec);
        const std::filesystem::path openedMaterialPath =
            materialRoot / L"Materials" / L"brushed_steel.imaterial";
        const std::filesystem::path bodyMaterialPath =
            materialRoot / L"Materials" / L"body_material.imaterial";
        const std::filesystem::path brokenMaterialPath =
            materialRoot / L"Materials" / L"broken_material.imaterial";
        {
            material::Graph openedGraph = material::MakeDefaultGraph();
            for (material::GraphNode& node : openedGraph.nodes) {
                if (node.type == material::NodeType::Noise) {
                    node.params[material::kSlotInput0] = 9.25f;
                }
            }
            std::ofstream out(openedMaterialPath, std::ios::binary | std::ios::trunc);
            const std::string text = material::SerializeGraph(openedGraph);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
        }
        {
            material::Graph bodyGraph = material::MakeDefaultGraph();
            for (material::GraphNode& node : bodyGraph.nodes) {
                if (node.type == material::NodeType::Noise) {
                    node.params[material::kSlotInput0] = 3.5f;
                }
            }
            std::ofstream out(bodyMaterialPath, std::ios::binary | std::ios::trunc);
            const std::string text = material::SerializeGraph(bodyGraph);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
        }
        {
            std::ofstream out(brokenMaterialPath, std::ios::binary | std::ios::trunc);
            out << "{ this is not a material graph";
        }
        {
            EditorWorkspace openWs(fonts, materialRoot);
            openWs.SetViewport(1280.0f, 800.0f, 1.0f);
            openWs.SetTheme(MakeTheme(true));
            const int openPanel = openWs.OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* openEditor = openWs.MaterialPanel(openPanel);
            const Rect openHeader = openWs.PanelHeaderRect(openPanel);
            check(openPanel >= 0 && openEditor != nullptr &&
                      openWs.PanelTitleAt(0) == "材质编辑器" &&
                      !openEditor->HasMaterialDocument() && openEditor->NodeCount() == 0 &&
                      std::fabs(openHeader.h - 26.0f) < 0.01f,
                  "an unbound material panel uses the compact title row and shows the empty 材质编辑器 name instead of opening a default material");

            std::string openError;
            const bool opened = openWs.BindMaterialFile(openPanel, openedMaterialPath);
            const material::GraphNode* noise = nullptr;
            if (openEditor) {
                for (const material::GraphNode& node : openEditor->GraphData().nodes) {
                    if (node.type == material::NodeType::Noise) {
                        noise = &node;
                        break;
                    }
                }
            }
            check(opened && openEditor && openEditor->MaterialFilePath() == openedMaterialPath &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->GraphSaved() && openEditor->LinkCount() == 6 &&
                      noise != nullptr &&
                      std::fabs(noise->params[material::kSlotInput0] - 9.25f) < 0.0001f,
                  "opening an .imaterial document loads its node graph and shows the file name with extension in the title bar");
            const int revisionBeforeBroken = openEditor ? openEditor->MaterialRevision() : -1;
            check(!openWs.BindMaterialFile(openPanel, brokenMaterialPath) &&
                      openWs.BindMaterialFile(openPanel, materialRoot / L"Materials" / L"note.txt") == false &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->MaterialFilePath() == openedMaterialPath &&
                      openEditor->MaterialRevision() == revisionBeforeBroken,
                  "an invalid or non-material file is rejected without replacing the current graph or title");

            int pickerPanel = -1;
            int pickerRequests = 0;
            std::filesystem::path pickerInitial;
            openWs.onBrowseMaterialFile = [&](int panelId, const std::filesystem::path& initial) {
                pickerPanel = panelId;
                pickerInitial = initial;
                ++pickerRequests;
            };
            auto clickMaterialTitle = [&](double time) {
                UiInput down;
                down.time = time;
                down.mouseX = openHeader.x + 60.0f;
                down.mouseY = openHeader.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)openWs.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)openWs.Update(up);
            };
            clickMaterialTitle(60.1);
            clickMaterialTitle(60.2);
            check(pickerPanel == openPanel && pickerInitial == openedMaterialPath &&
                      pickerRequests == 1,
                  "double-clicking the material title bar requests the independent material picker");
            clickMaterialTitle(61.1);
            check(pickerPanel == openPanel && pickerInitial == openedMaterialPath &&
                      pickerRequests == 1,
                  "a single click on the material title bar does not open the picker");
            clickMaterialTitle(61.2);
            check(pickerPanel == openPanel && pickerInitial == openedMaterialPath &&
                      pickerRequests == 2,
                  "two clicks within the double-click threshold request the picker again");

            FilePicker materialPicker(fonts);
            materialPicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            materialPicker.SetTheme(MakeTheme(true));
            materialPicker.Open(FilePicker::Mode::MaterialFile, materialRoot,
                                openedMaterialPath);
            bool onlyMaterialFiles = true;
            for (int i = 0; i < materialPicker.RowCount(); ++i) {
                if (!materialPicker.RowIsDirectory(i) &&
                    materialPicker.RowName(i).find(".imaterial") == std::string::npos) {
                    onlyMaterialFiles = false;
                    break;
                }
            }
            UiInput pickerEnter;
            pickerEnter.time = 62.0;
            pickerEnter.keys = {GLFW_KEY_ENTER};
            const FilePicker::Result materialPickResult = materialPicker.Update(pickerEnter);
            check(materialPicker.CurrentMode() == FilePicker::Mode::MaterialFile &&
                      onlyMaterialFiles && materialPickResult == FilePicker::Result::Accepted &&
                      materialPicker.ResultPath() == openedMaterialPath &&
                      !materialPicker.IsOpen(),
                  "the self-drawn material picker lists .imaterial files and confirms the selected document");

            const Rect openPanelRect = openWs.PanelRect(openPanel);
            const Rect openBody{openPanelRect.x, openHeader.bottom(), openPanelRect.w,
                                openPanelRect.h - openHeader.h};
            check(openBody.h > 100.0f &&
                      openWs.DropExternalFilesAt(openBody.center().x, openBody.center().y,
                                                 {bodyMaterialPath}) &&
                      openWs.PanelTitleAt(0) == "body_material.imaterial" &&
                      openEditor->MaterialFilePath() == bodyMaterialPath,
                  "dropping an .imaterial file anywhere on the material panel opens it");
            check(!openWs.DropMaterialFileAt(openBody.center().x, openBody.center().y,
                                             brokenMaterialPath) &&
                      openWs.PanelTitleAt(0) == "body_material.imaterial" &&
                      openEditor->MaterialFilePath() == bodyMaterialPath,
                  "an unreadable material dropped on the panel body keeps the current material open");
            check(openWs.DropMaterialFileAt(openHeader.center().x, openHeader.center().y,
                                            openedMaterialPath) &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->MaterialFilePath() == openedMaterialPath,
                  "dropping an .imaterial file on the material title bar opens it");
            check(!openWs.DropMaterialFileAt(openHeader.center().x, openHeader.center().y,
                                             brokenMaterialPath) &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->MaterialFilePath() == openedMaterialPath,
                  "dropping an unreadable .imaterial file keeps the current material open");

            const std::string openLayout = openWs.SerializeLayout();
            EditorWorkspace openRestored(fonts, materialRoot);
            openRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            openRestored.SetTheme(MakeTheme(true));
            MaterialEditor* restoredEditor = nullptr;
            bool restoredNoiseOk = false;
            if (openRestored.RestoreLayout(openLayout)) {
                restoredEditor = openRestored.MaterialPanel(openRestored.PanelIdAt(0));
            }
            if (restoredEditor) {
                for (const material::GraphNode& node : restoredEditor->GraphData().nodes) {
                    if (node.type == material::NodeType::Noise) {
                        restoredNoiseOk =
                            std::fabs(node.params[material::kSlotInput0] - 9.25f) < 0.0001f;
                        break;
                    }
                }
            }
            check(restoredEditor && restoredEditor->MaterialFilePath() == openedMaterialPath &&
                      openRestored.PanelTitleAt(0) == "brushed_steel.imaterial" && restoredNoiseOk,
                  "the opened material file and title survive layout persistence");
        }
        {
            // Dragging the material row from the internal explorer onto the
            // material panel's title bar opens that document.
            EditorWorkspace materialDropWs(fonts, materialRoot);
            materialDropWs.SetViewport(1280.0f, 800.0f, 1.0f);
            materialDropWs.SetTheme(MakeTheme(true));
            const int dropExplorer = materialDropWs.OpenPanel(PanelType::FileExplorer);
            const int dropMaterial = materialDropWs.OpenPanel(PanelType::MaterialGraph);
            materialDropWs.ExpandExplorerPathForPreview(dropExplorer,
                                                        materialRoot / L"Materials");
            UiInput settle;
            settle.time = 63.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)materialDropWs.Update(settle);
            int materialRow = -1;
            int bodyMaterialRow = -1;
            for (int i = 0; i < materialDropWs.ExplorerRowCount(dropExplorer); ++i) {
                if (materialDropWs.ExplorerRowName(dropExplorer, i) ==
                    "brushed_steel.imaterial") {
                    materialRow = i;
                } else if (materialDropWs.ExplorerRowName(dropExplorer, i) ==
                           "body_material.imaterial") {
                    bodyMaterialRow = i;
                }
            }
            const Rect materialRowRect = materialRow >= 0
                                             ? materialDropWs.ExplorerRowRect(dropExplorer, materialRow)
                                             : Rect{};
            const Rect bodyMaterialRowRect =
                bodyMaterialRow >= 0
                    ? materialDropWs.ExplorerRowRect(dropExplorer, bodyMaterialRow)
                    : Rect{};
            const Rect dropTitle = materialDropWs.PanelHeaderRect(dropMaterial);
            check(materialRow >= 0 && materialRowRect.w > 1.0f && materialRowRect.h > 1.0f &&
                      materialDropWs.PanelTitleAt(1) == "材质编辑器",
                  "material file row exists for the explorer drag test");
            bool dragOpened = false;
            if (materialRow >= 0) {
                UiInput down;
                down.time = 63.1;
                down.mouseX = materialRowRect.x + 80.0f;
                down.mouseY = materialRowRect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)materialDropWs.Update(down);
                UiInput move = down;
                move.time = 63.15;
                move.mousePressed = false;
                move.mouseX = dropTitle.center().x;
                move.mouseY = dropTitle.center().y;
                (void)materialDropWs.Update(move);
                const bool dragStarted = materialDropWs.IsDraggingFiles();
                UiInput up = move;
                up.time = 63.2;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)materialDropWs.Update(up);
                MaterialEditor* dropEditor = materialDropWs.MaterialPanel(dropMaterial);
                bool dropNoiseOk = false;
                if (dropEditor) {
                    for (const material::GraphNode& node : dropEditor->GraphData().nodes) {
                        if (node.type == material::NodeType::Noise) {
                            dropNoiseOk = std::fabs(node.params[material::kSlotInput0] - 9.25f) <
                                          0.0001f;
                            break;
                        }
                    }
                }
                dragOpened = dragStarted && !materialDropWs.IsDraggingFiles() &&
                             dropEditor != nullptr &&
                             dropEditor->MaterialFilePath() == openedMaterialPath &&
                             materialDropWs.PanelTitleAt(1) == "brushed_steel.imaterial" &&
                             dropNoiseOk;
            }
            check(dragOpened,
                  "dragging brushed_steel.imaterial from the explorer onto the material title bar opens that material file");

            const Rect dropPanelRect = materialDropWs.PanelRect(dropMaterial);
            const Rect dropBodyRect{dropPanelRect.x, dropTitle.bottom(), dropPanelRect.w,
                                    dropPanelRect.h - dropTitle.h};
            bool bodyDragOpened = false;
            if (bodyMaterialRow >= 0 && bodyMaterialRowRect.h > 1.0f &&
                dropBodyRect.h > 100.0f) {
                UiInput bodyDown;
                bodyDown.time = 63.3;
                bodyDown.mouseX = bodyMaterialRowRect.x + 80.0f;
                bodyDown.mouseY = bodyMaterialRowRect.center().y;
                bodyDown.mouseDown = true;
                bodyDown.mousePressed = true;
                (void)materialDropWs.Update(bodyDown);
                UiInput bodyMove = bodyDown;
                bodyMove.time = 63.35;
                bodyMove.mousePressed = false;
                bodyMove.mouseX = dropBodyRect.center().x;
                bodyMove.mouseY = dropBodyRect.center().y;
                (void)materialDropWs.Update(bodyMove);
                const bool bodyDragStarted = materialDropWs.IsDraggingFiles();
                UiInput bodyUp = bodyMove;
                bodyUp.time = 63.4;
                bodyUp.mouseDown = false;
                bodyUp.mouseReleased = true;
                (void)materialDropWs.Update(bodyUp);
                MaterialEditor* bodyEditor = materialDropWs.MaterialPanel(dropMaterial);
                bodyDragOpened =
                    bodyDragStarted && !materialDropWs.IsDraggingFiles() && bodyEditor &&
                    bodyEditor->MaterialFilePath() == bodyMaterialPath &&
                    materialDropWs.PanelTitleAt(1) == "body_material.imaterial";
            }
            check(bodyDragOpened,
                  "dragging an .imaterial from the explorer onto the material panel body binds it there");
        }

        EditorWorkspace materialWs(fonts, materialRoot);
        materialWs.SetViewport(1280.0f, 800.0f, 1.0f);
        materialWs.SetTheme(MakeTheme(true));
        const int materialPanel = materialWs.OpenPanel(PanelType::MaterialGraph);
        check(materialPanel >= 0 && materialWs.PanelTypeAt(0) == PanelType::MaterialGraph &&
                  materialWs.PanelTitleAt(0) == "材质编辑器" &&
                  materialWs.OpenPanel(PanelType::MaterialGraph) == materialPanel,
              "view->material opens a single reusable, initially empty material panel titled 材质编辑器");
        MaterialEditor* editor = materialWs.MaterialPanel(materialPanel);
        check(editor != nullptr && !editor->HasMaterialDocument() && editor->NodeCount() == 0 &&
                  editor->MaterialFilePath().empty(),
              "opening the material editor from 视图 does not open any material by default");
        if (editor) {
            editor->ResetToDefaultForPreview();
        }
        check(editor != nullptr && editor->NodeCount() == 6 && editor->LinkCount() == 6 &&
                  editor->MaterialFilePath().filename() == L"forge_copper.imaterial",
              "after explicitly opening the sample material the six-node forge copper graph is available for editing");

        double matTime = 40.0;
        UiInput matIdle;
        matIdle.time = matTime;
        matIdle.mouseX = 0.0f;
        matIdle.mouseY = 0.0f;
        (void)materialWs.Update(matIdle);
        DrawList matDraw;
        materialWs.Draw(matDraw);
        check(editor->PreviewAvailable() && !editor->PreviewError().empty() == false &&
                  editor->PreviewPixelWidth() == 320 && editor->PreviewPixelHeight() == 200 &&
                  !matDraw.Images().empty(),
              "material panel draws the GPU-rendered PBR preview as one bitmap");
        const MaterialGpuStats gpuBefore = QueryMaterialGpuStats();
        check(gpuBefore.available && gpuBefore.previewDispatches >= 1 &&
                  !gpuBefore.deviceName.empty(),
              "material realtime preview runs on Vulkan compute (" + gpuBefore.deviceName + ")");
        {
            bool previewHasDetail = false;
            if (!matDraw.Images().empty()) {
                const DrawImage& bitmap = matDraw.Images().back();
                std::set<uint32_t> shades;
                for (size_t i = 0; i < bitmap.pixels.size(); i += 7) {
                    const Color& p = bitmap.pixels[i];
                    shades.insert(static_cast<uint32_t>(p.r) << 16 |
                                  static_cast<uint32_t>(p.g) << 8 | p.b);
                }
                previewHasDetail = shades.size() > 200;
            }
            check(previewHasDetail, "GPU preview bitmap contains a shaded, textured material sphere");
        }

        auto redrawMaterial = [&]() {
            matTime += 0.02;
            UiInput idle;
            idle.time = matTime;
            idle.mouseX = 0.0f;
            idle.mouseY = 0.0f;
            (void)materialWs.Update(idle);
            DrawList draw;
            materialWs.Draw(draw);
        };
        auto materialClick = [&](float x, float y) {
            matTime += 0.02;
            UiInput down;
            down.time = matTime;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)materialWs.Update(down);
            matTime += 0.02;
            UiInput up = down;
            up.time = matTime;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)materialWs.Update(up);
        };

        // Drag the Scale slider on the selected Noise Texture node.
        const Rect scaleField = editor->InspectorControlRect(material::kSlotInput0, -1);
        check(scaleField.w > 10.0f && scaleField.h > 10.0f,
              "node inspector exposes the selected Noise Texture parameters");
        if (scaleField.w > 10.0f) {
            const float dragStartValue =
                material::FindNode(editor->GraphData(), editor->SelectedNodeId())->params[material::kSlotInput0];
            const int revisionBefore = editor->MaterialRevision();
            matTime += 0.02;
            UiInput down;
            down.time = matTime;
            down.mouseX = scaleField.center().x;
            down.mouseY = scaleField.center().y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)materialWs.Update(down);
            matTime += 0.03;
            UiInput move = down;
            move.time = matTime;
            move.mousePressed = false;
            move.mouseX += 36.0f;
            (void)materialWs.Update(move);
            matTime += 0.03;
            UiInput up = move;
            up.time = matTime;
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)materialWs.Update(up);
            const material::GraphNode* noise = material::FindNode(editor->GraphData(), editor->SelectedNodeId());
            const float draggedValue = noise ? noise->params[material::kSlotInput0] : 0.0f;
            check(std::fabs(draggedValue - dragStartValue) > 0.5f &&
                      editor->MaterialRevision() > revisionBefore && editor->GraphSaved() &&
                      std::filesystem::exists(editor->MaterialFilePath()),
                  "dragging an inspector slider updates the graph, recomputes preview and autosaves");
            const MaterialGpuStats gpuAfterDrag = QueryMaterialGpuStats();
            check(gpuAfterDrag.previewDispatches > gpuBefore.previewDispatches,
                  "editing a material parameter dispatches a fresh GPU preview evaluation");

            // Click without dragging enters text editing; Ctrl+A, type 5.5, Enter.
            materialClick(scaleField.center().x, scaleField.center().y);
            matTime += 0.02;
            UiInput selectAll;
            selectAll.time = matTime;
            selectAll.mouseX = scaleField.center().x;
            selectAll.mouseY = scaleField.center().y;
            selectAll.ctrl = true;
            selectAll.keys = {GLFW_KEY_A};
            (void)materialWs.Update(selectAll);
            matTime += 0.02;
            UiInput typeValue;
            typeValue.time = matTime;
            typeValue.mouseX = scaleField.center().x;
            typeValue.mouseY = scaleField.center().y;
            typeValue.chars = {'5', '.', '5'};
            (void)materialWs.Update(typeValue);
            matTime += 0.02;
            UiInput enter;
            enter.time = matTime;
            enter.mouseX = scaleField.center().x;
            enter.mouseY = scaleField.center().y;
            enter.keys = {GLFW_KEY_ENTER};
            (void)materialWs.Update(enter);
            noise = material::FindNode(editor->GraphData(), editor->SelectedNodeId());
            check(noise && std::fabs(noise->params[material::kSlotInput0] - 5.5f) < 0.0001f &&
                      !editor->HasActiveInteraction(),
                  "numeric inspector field accepts keyboard entry and commits on Enter");

            // Invalid text stays in edit mode with the previous value intact.
            materialClick(scaleField.center().x, scaleField.center().y);
            matTime += 0.02;
            selectAll.time = matTime;
            (void)materialWs.Update(selectAll);
            matTime += 0.02;
            typeValue.time = matTime;
            typeValue.chars = {'9', '9', '9'};
            (void)materialWs.Update(typeValue);
            matTime += 0.02;
            enter.time = matTime;
            (void)materialWs.Update(enter);
            noise = material::FindNode(editor->GraphData(), editor->SelectedNodeId());
            const bool invalidHeld = editor->HasActiveInteraction() && noise &&
                                     std::fabs(noise->params[material::kSlotInput0] - 5.5f) < 0.0001f;
            matTime += 0.02;
            UiInput escape;
            escape.time = matTime;
            escape.mouseX = scaleField.center().x;
            escape.mouseY = scaleField.center().y;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)materialWs.Update(escape);
            check(invalidHeld && !editor->HasActiveInteraction() &&
                      std::fabs(material::FindNode(editor->GraphData(), editor->SelectedNodeId())
                                    ->params[material::kSlotInput0] - 5.5f) < 0.0001f,
                  "out-of-range material input is rejected and Esc restores editing");
        }

        // Enum parameters use a self-drawn dropdown in the inspector.
        if (editor->SelectNodeForPreview(material::NodeType::ColorRamp)) {
            int dropdownRampId = -1;
            for (const material::GraphNode& node : editor->GraphData().nodes) {
                if (node.type == material::NodeType::ColorRamp) {
                    dropdownRampId = node.id;
                }
            }
            redrawMaterial();
            const Rect enumField = editor->InspectorEnumRect(material::kSlotRampMode);
            check(enumField.w > 10.0f, "Color Ramp inspector exposes its interpolation dropdown");
            if (enumField.w > 10.0f) {
                materialClick(enumField.center().x, enumField.center().y);
                matTime += 0.02;
                UiInput hoverEnum;
                hoverEnum.time = matTime;
                hoverEnum.mouseX = enumField.x + 84.0f;
                hoverEnum.mouseY = enumField.bottom() + 4.0f + 6.0f + 29.0f + 14.5f;
                (void)materialWs.Update(hoverEnum);
                DrawList enumDraw;
                materialWs.Draw(enumDraw);
                materialClick(hoverEnum.mouseX, hoverEnum.mouseY);
                const material::GraphNode* rampNode =
                    material::FindNode(editor->GraphData(), dropdownRampId);
                check(rampNode &&
                          std::fabs(rampNode->params[material::kSlotRampMode] - 1.0f) < 0.0001f &&
                          editor->GraphSaved(),
                      "choosing 缓动 in the dropdown changes the ramp interpolation and autosaves");
            }
            (void)editor->SelectNodeForPreview(material::NodeType::Noise);
            redrawMaterial();
        }

        redrawMaterial();
        int noiseId = -1;
        int outputId = -1;
        int rampId = -1;
        int bumpId = -1;
        int texId = -1;
        for (const material::GraphNode& node : editor->GraphData().nodes) {
            if (node.type == material::NodeType::Noise) noiseId = node.id;
            if (node.type == material::NodeType::Output) outputId = node.id;
            if (node.type == material::NodeType::ColorRamp) rampId = node.id;
            if (node.type == material::NodeType::Bump) bumpId = node.id;
            if (node.type == material::NodeType::TexCoord) texId = node.id;
        }
        check(noiseId >= 0 && outputId >= 0 && rampId >= 0 && bumpId >= 0 && texId >= 0,
              "default material graph contains all expected blueprint nodes");

        // Wire from Noise.Fac -> Material Output.Height through the real UI.
        const Rect noiseFacPin = editor->PinRect(noiseId, true, 0);
        const Rect outputHeightPin = editor->PinRect(outputId, false, 1);
        auto dragWire = [&](Rect from, Rect to) {
            matTime += 0.02;
            UiInput pinDown;
            pinDown.time = matTime;
            pinDown.mouseX = from.center().x;
            pinDown.mouseY = from.center().y;
            pinDown.mouseDown = true;
            pinDown.mousePressed = true;
            (void)materialWs.Update(pinDown);
            matTime += 0.02;
            UiInput pinMove = pinDown;
            pinMove.time = matTime;
            pinMove.mousePressed = false;
            pinMove.mouseX = to.center().x;
            pinMove.mouseY = to.center().y;
            (void)materialWs.Update(pinMove);
            matTime += 0.02;
            UiInput pinUp = pinMove;
            pinUp.time = matTime;
            pinUp.mouseDown = false;
            pinUp.mouseReleased = true;
            (void)materialWs.Update(pinUp);
        };
        if (noiseFacPin.w > 2.0f && outputHeightPin.w > 2.0f) {
            dragWire(noiseFacPin, outputHeightPin);
            const int addedLink = material::LinkAtInput(editor->GraphData(), outputId, 1);
            check(addedLink >= 0 && editor->LinkCount() == 7 &&
                      editor->GraphData().links[static_cast<size_t>(addedLink)].fromNode == noiseId,
                  "dragging between compatible ports on the canvas creates a Float link");

            // Color -> Float is rejected; the existing link stays untouched.
            const Rect rampColorPin = editor->PinRect(rampId, true, 0);
            dragWire(rampColorPin, outputHeightPin);
            const int unchangedLink = material::LinkAtInput(editor->GraphData(), outputId, 1);
            check(editor->LinkCount() == 7 && unchangedLink >= 0 &&
                      editor->GraphData().links[static_cast<size_t>(unchangedLink)].fromNode == noiseId,
                  "incompatible Color-to-Float wire is rejected with the original connection intact");

            // Bump.Normal -> Noise.Vector would close a cycle; reject it.
            const Rect bumpNormalPin = editor->PinRect(bumpId, true, 0);
            const Rect noiseVectorPin = editor->PinRect(noiseId, false, 0);
            dragWire(bumpNormalPin, noiseVectorPin);
            const int vectorLink = material::LinkAtInput(editor->GraphData(), noiseId, 0);
            check(editor->LinkCount() == 7 && vectorLink >= 0 &&
                      editor->GraphData().links[static_cast<size_t>(vectorLink)].fromNode == texId,
                  "canvas wire that would create a dependency cycle is rejected");
        } else {
            check(false, "material port rectangles are available after drawing");
        }

        // Drag the Bump node by its header.
        redrawMaterial();
        const material::GraphNode* bumpBefore = material::FindNode(editor->GraphData(), bumpId);
        const float bumpStartX = bumpBefore ? bumpBefore->x : 0.0f;
        const Rect bumpRect = editor->NodeRect(bumpId);
        if (bumpRect.w > 10.0f) {
            matTime += 0.02;
            UiInput nodeDown;
            nodeDown.time = matTime;
            nodeDown.mouseX = bumpRect.x + bumpRect.w * 0.5f;
            nodeDown.mouseY = bumpRect.y + bumpRect.h * 0.16f;
            nodeDown.mouseDown = true;
            nodeDown.mousePressed = true;
            (void)materialWs.Update(nodeDown);
            matTime += 0.03;
            UiInput nodeMove = nodeDown;
            nodeMove.time = matTime;
            nodeMove.mousePressed = false;
            nodeMove.mouseX += 28.0f;
            nodeMove.mouseY += 14.0f;
            (void)materialWs.Update(nodeMove);
            matTime += 0.03;
            UiInput nodeUp = nodeMove;
            nodeUp.time = matTime;
            nodeUp.mouseDown = false;
            nodeUp.mouseReleased = true;
            (void)materialWs.Update(nodeUp);
            const material::GraphNode* bumpAfter = material::FindNode(editor->GraphData(), bumpId);
            check(bumpAfter && bumpAfter->x > bumpStartX + 10.0f && editor->SelectedNodeId() == bumpId &&
                      editor->GraphSaved(),
                  "dragging a node header moves it and persists the new layout");
        }
        redrawMaterial();
        const float movedBumpX = material::FindNode(editor->GraphData(), bumpId)->x;

        // Add a Math node from the toolbar popup, then delete it with the keyboard.
        const Rect addButton = editor->ToolbarAddRect();
        materialClick(addButton.center().x, addButton.center().y);
        const float mathItemX = addButton.x + 114.0f;
        const float mathItemY = addButton.bottom() + 6.0f + 6.0f + 29.0f * 9.0f + 14.5f;
        materialClick(mathItemX, mathItemY);
        bool addedMath = false;
        for (const material::GraphNode& node : editor->GraphData().nodes) {
            if (node.type == material::NodeType::Math) addedMath = true;
        }
        check(editor->NodeCount() == 7 && addedMath && editor->SelectedNodeId() >= 0 &&
                  material::FindNode(editor->GraphData(), editor->SelectedNodeId())->type == material::NodeType::Math,
              "toolbar Add Node popup inserts and selects a new Math node");
        redrawMaterial();
        matTime += 0.02;
        UiInput deleteKey;
        deleteKey.time = matTime;
        deleteKey.mouseX = editor->CanvasRect().center().x;
        deleteKey.mouseY = editor->CanvasRect().center().y;
        deleteKey.keys = {GLFW_KEY_DELETE};
        (void)materialWs.Update(deleteKey);
        check(editor->NodeCount() == 6 && editor->SelectedNodeId() < 0,
              "Delete removes the selected material node and autosaves");

        // Bake through the actual Bake tab controls at 256 px, with all six maps.
        redrawMaterial();
        materialClick(editor->TabBakeRect().center().x, editor->TabBakeRect().center().y);
        redrawMaterial();
        const Rect res256 = editor->BakeResolutionRect(256);
        materialClick(res256.center().x, res256.center().y);
        materialClick(editor->BakeMapRect(4).center().x, editor->BakeMapRect(4).center().y);
        materialClick(editor->BakeMapRect(5).center().x, editor->BakeMapRect(5).center().y);
        redrawMaterial();
        const Rect bakeButtonRect = editor->BakeStartRect();
        materialClick(bakeButtonRect.center().x, bakeButtonRect.center().y);
        int bakeFrames = 0;
        while (editor->BakeActive() && bakeFrames < 24) {
            redrawMaterial();
            ++bakeFrames;
        }
        const std::vector<std::string>& bakedFiles = editor->BakeFiles();
        bool bakedFilesOk = editor->BakeHasResult() && !editor->BakeHasError() &&
                            bakedFiles.size() == 6 && !editor->BakeMessage().empty();
        for (const std::string& file : bakedFiles) {
            const std::filesystem::path path = platform::PathFromUtf8(file);
            std::error_code fileEc;
            const auto bytes = std::filesystem::file_size(path, fileEc);
            unsigned char signature[8]{};
            std::ifstream in(path, std::ios::binary);
            in.read(reinterpret_cast<char*>(signature), 8);
            const bool signatureOk = in && signature[0] == 0x89 && signature[1] == 'P' &&
                                     signature[2] == 'N' && signature[3] == 'G' &&
                                     signature[4] == 0x0D && signature[5] == 0x0A &&
                                     signature[6] == 0x1A && signature[7] == 0x0A;
            bakedFilesOk = bakedFilesOk && !fileEc && bytes > 100 && signatureOk;
        }
        check(bakedFilesOk, "Bake tab writes all six 256 px PNG maps on the GPU (" +
                                editor->BakeMessage() + ")");
        const Rect progressRect = editor->TabBakeRect();
        (void)progressRect;
        editor->SetRightTabForPreview(0);

        // Layout persistence and disk reload.
        (void)materialWs.Update(matIdle);
        const std::string materialLayout = materialWs.SerializeLayout();
        EditorWorkspace materialReloaded(fonts, materialRoot);
        materialReloaded.SetViewport(1280.0f, 800.0f, 1.0f);
        materialReloaded.SetTheme(MakeTheme(true));
        const bool layoutOk = materialReloaded.RestoreLayout(materialLayout);
        MaterialEditor* reloadedEditor =
            layoutOk ? materialReloaded.MaterialPanel(materialReloaded.PanelIdAt(0)) : nullptr;
        bool reloadedValues = false;
        if (reloadedEditor) {
            UiInput reloadIdle;
            reloadIdle.time = 50.0;
            (void)materialReloaded.Update(reloadIdle);
            DrawList reloadDraw;
            materialReloaded.Draw(reloadDraw);
            const material::GraphNode* loadNoise =
                material::FindNode(reloadedEditor->GraphData(), noiseId);
            const material::GraphNode* loadBump =
                material::FindNode(reloadedEditor->GraphData(), bumpId);
            reloadedValues = reloadedEditor->LinkCount() == 7 && loadNoise && loadBump &&
                             std::fabs(loadNoise->params[material::kSlotInput0] - 5.5f) < 0.0001f &&
                             std::fabs(loadBump->x - movedBumpX) < 0.05f &&
                             reloadedEditor->PreviewAvailable();
        }
        check(layoutOk && reloadedEditor && reloadedValues,
              "material blueprint, moved node layout and edits reload from disk and workspace layout JSON");
