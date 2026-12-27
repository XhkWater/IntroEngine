                    std::string savedImageText;
                    {
                        std::ifstream savedImageFile(imageEditor->MaterialFilePath(),
                                                     std::ios::binary);
                        std::ostringstream savedImageBuffer;
                        savedImageBuffer << savedImageFile.rdbuf();
                        savedImageText = savedImageBuffer.str();
                    }
                    material::Graph savedImageGraph;
                    const bool imagePersisted =
                        material::DeserializeGraph(savedImageText, savedImageGraph) &&
                        [&]() {
                            const material::GraphNode* saved =
                                material::FindNode(savedImageGraph, imageNodeId);
                            return saved && saved->type == material::NodeType::Image &&
                                   saved->imagePath == "Textures/quadrants.png";
                        }();
                    check(imagePersisted,
                          "the wired image path is written into the saved .imaterial");

                    // The realtime scene runtime resolves the project-relative image.
                    ClearSceneMaterialCache();
                    const SceneMaterialRuntimePtr imageRuntime = AcquireSceneMaterialRuntime(
                        imageRoot, "forge_copper.imaterial", SceneMaterialMode::Realtime);
                    bool quadrantRuntimeOk = imageRuntime && imageRuntime->valid &&
                                             imageRuntime->width() == 512 &&
                                             imageRuntime->baseColor;
                    if (quadrantRuntimeOk) {
                        const SceneTexture& base = *imageRuntime->baseColor;
                        const auto at = [&](uint32_t x, uint32_t y) {
                            if (x >= base.width || y >= base.height || base.rgba.size() < 4u) {
                                return Color{};
                            }
                            const size_t i = (static_cast<size_t>(y) * base.width + x) * 4u;
                            if (i + 3u >= base.rgba.size()) {
                                return Color{};
                            }
                            return Color{base.rgba[i], base.rgba[i + 1u], base.rgba[i + 2u],
                                         base.rgba[i + 3u]};
                        };
                        // Sample at the centres of the four tiled 2x2 texels.
                        const Color topLeft = at(128, 128);
                        const Color topRight = at(384, 128);
                        const Color bottomLeft = at(128, 384);
                        const Color bottomRight = at(384, 384);
                        quadrantRuntimeOk =
                            topLeft.r > 240 && topLeft.g < 15 && topLeft.b < 15 &&
                            topRight.g > 240 && topRight.r < 15 && topRight.b < 15 &&
                            bottomLeft.b > 240 && bottomLeft.r < 15 && bottomLeft.g < 15 &&
                            bottomRight.r > 240 && bottomRight.g > 240 && bottomRight.b > 240;
                    }
                    check(quadrantRuntimeOk,
                          "realtime scene material samples the external PNG (red/green/blue quadrants)");
                    // Baking through the editor uses the same decoded image.
                    imageEditor->SetBakeResolutionForPreview(256);
                    for (int map = 0; map < 6; ++map) {
                        imageEditor->SetBakeMapEnabledForPreview(map, map == 0);
                    }
                    std::string imageBakeError;
                    const bool imageBaked = imageEditor->RunBakeForPreview(&imageBakeError);
                    bool bakedImageColorsOk = false;
                    if (imageBaked) {
                        std::string loadError;
                        const SceneTexturePtr bakedImage = LoadSceneTextureFile(
                            SceneMaterialBakedMapPath(imageRoot, "forge_copper.imaterial", 0),
                            loadError);
                        if (bakedImage && bakedImage->Valid() && bakedImage->width == 256) {
                            const auto at = [&](int x, int y) {
                                const size_t i = (static_cast<size_t>(y) * bakedImage->width + x) * 4u;
                                return Color{bakedImage->rgba[i], bakedImage->rgba[i + 1u],
                                             bakedImage->rgba[i + 2u], bakedImage->rgba[i + 3u]};
                            };
                            const Color tl = at(64, 64);
                            const Color tr = at(192, 64);
                            const Color bl = at(64, 192);
                            const Color br = at(192, 192);
                            bakedImageColorsOk =
                                tl.r > 240 && tl.g < 15 && tl.b < 15 &&
                                tr.g > 240 && tr.r < 15 && tr.b < 15 &&
                                bl.b > 240 && bl.r < 15 && bl.g < 15 &&
                                br.r > 240 && br.g > 240 && br.b > 240;
                        }
                    }
                    check(imageBaked && bakedImageColorsOk,
                          "editor bake exports the image-driven Base Color map through the GPU (quadrants preserved)");

                    // Editing the referenced PNG on disk refreshes the editor and
                    // invalidates the cached realtime material runtime.
                    const std::filesystem::path quadrantPath =
                        imageRoot / L"Textures" / L"quadrants.png";
                    std::error_code timeEc;
                    const auto originalWriteTime =
                        std::filesystem::last_write_time(quadrantPath, timeEc);
                    const int revisionBeforeFileEdit = imageEditor->MaterialRevision();
                    // Top-left turns yellow; the remaining texels change too.
                    writeTestPng(quadrantPath, 2, 2,
                                 {255, 255, 0, 255, 0, 0, 0, 255, 255, 0, 255, 255, 0, 255, 255,
                                  255});
                    std::error_code touchEc;
                    if (!timeEc) {
                        std::filesystem::last_write_time(quadrantPath, originalWriteTime + std::chrono::seconds(5),
                                                         touchEc);
                    }
                    imageRedraw();
                    const SceneMaterialRuntimePtr editedImageRuntime = AcquireSceneMaterialRuntime(
                        imageRoot, "forge_copper.imaterial", SceneMaterialMode::Realtime);
                    bool editedImageColorOk = editedImageRuntime && editedImageRuntime->valid &&
                                              editedImageRuntime->baseColor &&
                                              editedImageRuntime->baseColor->rgba.size() >= 4u;
                    if (editedImageColorOk) {
                        const auto& edited = editedImageRuntime->baseColor->rgba;
                        const size_t i =
                            (static_cast<size_t>(128) * editedImageRuntime->baseColor->width + 128) * 4u;
                        editedImageColorOk = edited.size() > i + 3u && edited[i] > 240 &&
                                             edited[i + 1u] > 240 && edited[i + 2u] < 15;
                    }
                    check(imageEditor->MaterialRevision() > revisionBeforeFileEdit &&
                              imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable() &&
                              editedImageRuntime != imageRuntime && editedImageColorOk,
                          "editing the referenced external PNG refreshes the blueprint preview and invalidates the realtime material cache");
                    // Restore the original test card for the remaining GPU tests.
                    writeTestPng(quadrantPath, 2, 2,
                                 {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});
                    if (!timeEc) {
                        std::error_code restoreEc;
                        std::filesystem::last_write_time(quadrantPath, originalWriteTime, restoreEc);
                    }
                    ClearSceneMaterialCache();
                }
            }
        }

        // ---- Material editor history, independent project image picker and
        // system drag-and-drop into the engine file explorer / dialogs. -------
        {
            EditorWorkspace untitledWs(fonts);
            untitledWs.SetViewport(1280.0f, 800.0f, 1.0f);
            untitledWs.SetTheme(MakeTheme(true));
            const int untitledPanel = untitledWs.OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* untitledEditor = untitledWs.MaterialPanel(untitledPanel);
            check(untitledWs.PanelTitleAt(0) == "材质编辑器" && untitledEditor &&
                      !untitledEditor->HasMaterialDocument() &&
                      untitledEditor->NodeCount() == 0 && untitledEditor->LinkCount() == 0 &&
                      untitledEditor->MaterialFilePath().empty() &&
                      untitledEditor->HistoryCount() == 1 && !untitledEditor->PreviewAvailable() &&
                      untitledEditor->PreviewError().empty() &&
                      untitledEditor->AddNodeForPreview(material::NodeType::Math, 10.0f, 10.0f) < 0,
                  "a fresh material editor opens with no material document, no nodes and inert editing until an .imaterial file is opened");

            const std::filesystem::path historyRoot = workRoot / L"material-history";
            std::filesystem::create_directories(historyRoot, ec);
            EditorWorkspace histWs(fonts, historyRoot);
            histWs.SetViewport(1280.0f, 800.0f, 1.0f);
            histWs.SetTheme(MakeTheme(true));
            const int histPanel = histWs.OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* histEditor = histWs.MaterialPanel(histPanel);
            check(histEditor != nullptr, "material history test opens the material editor");
            if (histEditor) {
                histEditor->ResetToDefaultForPreview();
                const int baselineNodes = histEditor->NodeCount();
                const int baselineLinks = histEditor->LinkCount();
                check(histEditor->HistoryCount() == 1 && histEditor->HistoryIndex() == 0 &&
                          histEditor->HistoryLabelAt(0) == "初始状态" &&
                          !histEditor->CanUndoHistory() && !histEditor->CanRedoHistory() &&
                          histWs.HistoryPanelId() == histPanel &&
                          histWs.SceneHistoryCount(histPanel) == 1,
                      "a fresh material editor starts with one 初始状态 history entry and nothing to undo or redo");
                double histTime = 200.0;
                auto histSend = [&](UiInput in) {
                    in.time = ++histTime;
                    (void)histWs.Update(in);
                };
                auto histRedraw = [&]() {
                    histSend(UiInput{});
                    DrawList histDraw;
                    histWs.Draw(histDraw);
                };
                histRedraw();
                const int addedId =
                    histEditor->AddNodeForPreview(material::NodeType::Math, 140.0f, 420.0f);
                check(addedId > 0 && histEditor->NodeCount() == baselineNodes + 1 &&
                          histEditor->HistoryCount() == 2 && histEditor->HistoryIndex() == 1 &&
                          histEditor->CanUndoHistory() && !histEditor->CanRedoHistory() &&
                          histEditor->HistoryLabelAt(1).find("添加节点") != std::string::npos,
                      "adding a node commits one labeled timeline entry for the material editor");

                UiInput undoKey;
                undoKey.mouseX = 300.0f;
                undoKey.mouseY = 300.0f;
                undoKey.ctrl = true;
                undoKey.keys = {GLFW_KEY_Z};
                histSend(undoKey);
                bool undoPersisted = false;
                {
                    std::ifstream saved(historyRoot / L"Materials" / L"forge_copper.imaterial",
                                        std::ios::binary);
                    std::ostringstream buffer;
                    buffer << saved.rdbuf();
                    material::Graph parsed;
                    undoPersisted = saved.good() || saved.eof();
                    undoPersisted = undoPersisted && material::DeserializeGraph(buffer.str(), parsed) &&
                                     parsed.nodes.size() == static_cast<size_t>(baselineNodes);
                }
                check(histEditor->NodeCount() == baselineNodes &&
                          histEditor->LinkCount() == baselineLinks &&
                          histEditor->HistoryIndex() == 0 && histEditor->CanRedoHistory() &&
                          !histEditor->CanUndoHistory() &&
                          material::FindNode(histEditor->GraphData(), addedId) == nullptr &&
                          histEditor->GraphSaved() && undoPersisted,
                      "Ctrl+Z restores the previous material graph, clears the node and autosaves the undone state");

                UiInput redoKey;
                redoKey.mouseX = 300.0f;
                redoKey.mouseY = 300.0f;
                redoKey.ctrl = true;
                redoKey.keys = {GLFW_KEY_Y};
                histSend(redoKey);
                const material::GraphNode* redoneNode =
                    material::FindNode(histEditor->GraphData(), addedId);
                check(histEditor->NodeCount() == baselineNodes + 1 &&
                          histEditor->HistoryIndex() == 1 && !histEditor->CanRedoHistory() &&
                          redoneNode && redoneNode->type == material::NodeType::Math,
                      "Ctrl+Y redoes the material edit with the same node id and parameters");

                histSend(undoKey);
                const int replacementId =
                    histEditor->AddNodeForPreview(material::NodeType::Voronoi, 350.0f, 420.0f);
                const material::GraphNode* replacementNode =
                    material::FindNode(histEditor->GraphData(), replacementId);
                bool oldMathNodeGone = true;
                for (const material::GraphNode& node : histEditor->GraphData().nodes) {
                    if (node.type == material::NodeType::Math) {
                        oldMathNodeGone = false;
                    }
                }
                check(replacementId > 0 && replacementNode &&
                          replacementNode->type == material::NodeType::Voronoi &&
                          histEditor->HistoryCount() == 2 && histEditor->HistoryIndex() == 1 &&
                          !histEditor->CanRedoHistory() && oldMathNodeGone,
                      "a new material edit after undo discards the abandoned redo branch");
                const bool jumpedBack = histWs.JumpSceneHistory(histPanel, 0);
                const int afterJumpBack = histEditor->NodeCount();
                const bool jumpedForward = histWs.JumpSceneHistory(histPanel, 1);
                replacementNode = material::FindNode(histEditor->GraphData(), replacementId);
                check(jumpedBack && jumpedForward &&
                          afterJumpBack == baselineNodes &&
                          histEditor->HistoryIndex() == 1 && replacementNode &&
                          replacementNode->type == material::NodeType::Voronoi,
                      "JumpSceneHistory timeline jumps restore any material history entry directly");
            }
        }
        {
            // Edit -> 撤销 / 重做 / 重做历史 driven through the real menu.
            const std::filesystem::path historyRoot = workRoot / L"material-history-menu";
            std::filesystem::create_directories(historyRoot, ec);
            EditorPage materialMenuPage(fonts);
            materialMenuPage.SetProjectRoot(historyRoot);
            materialMenuPage.SetTheme(MakeTheme(true));
            materialMenuPage.SetViewport(1280.0f, 800.0f, 1.0f);
            const int menuPanel =
                materialMenuPage.Workspace().OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* menuEditor = materialMenuPage.Workspace().MaterialPanel(menuPanel);
            check(menuEditor != nullptr, "material history menu test opens the material editor");
            if (menuEditor) {
                menuEditor->ResetToDefaultForPreview();
                double menuTime = 300.0;
                auto menuSend = [&](UiInput in) {
                    in.time = ++menuTime;
                    (void)materialMenuPage.Update(in);
                };
                menuSend(UiInput{});
                DrawList menuDraw;
                materialMenuPage.Draw(menuDraw);
                const int firstAdd =
                    menuEditor->AddNodeForPreview(material::NodeType::Math, 140.0f, 420.0f);
                const int secondAdd =
                    menuEditor->AddNodeForPreview(material::NodeType::Voronoi, 350.0f, 420.0f);
                auto menuClick = [&](float x, float y) {
                    UiInput down;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    menuSend(down);
                    UiInput up = down;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    menuSend(up);
                };
                auto menuHover = [&](float x, float y) {
                    UiInput move;
                    move.mouseX = x;
                    move.mouseY = y;
                    menuSend(move);
                };
                materialMenuPage.OpenMenuForPreview(1);
                check(materialMenuPage.MenuOpen() && materialMenuPage.HistoryMenuCount() == 3 &&
                          materialMenuPage.HistoryMenuCurrentIndex() == 2 &&
                          materialMenuPage.HistoryMenuLabelAt(0) == "初始状态" &&
                          materialMenuPage.HistoryMenuLabelAt(1) == "添加节点：运算" &&
                          materialMenuPage.HistoryMenuLabelAt(2) == "添加节点：沃罗诺伊" &&
                          materialMenuPage.MenuItemEnabled(1, 0) &&
                          !materialMenuPage.MenuItemEnabled(1, 1) &&
                          materialMenuPage.MenuItemEnabled(1, 2),
                      "the Edit menu exposes the material editor's own undo / redo / history timeline");
                {
                    const Rect undoItem = materialMenuPage.MenuItemRect(1, 0);
                    menuClick(undoItem.center().x, undoItem.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 1 &&
                          menuEditor->NodeCount() == 7 &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) == nullptr,
                      "编辑 -> 撤销 undoes the latest material edit and closes the menu");
                const Rect editTitle = materialMenuPage.MenuTitleRect(1);
                menuClick(editTitle.center().x, editTitle.center().y);
                check(materialMenuPage.MenuOpen() && materialMenuPage.MenuItemEnabled(1, 1),
                      "编辑 -> 重做 becomes enabled for the material editor after undo");
                {
                    const Rect redoItem = materialMenuPage.MenuItemRect(1, 1);
                    menuClick(redoItem.center().x, redoItem.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 2 &&
                          menuEditor->NodeCount() == 8 &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) != nullptr,
                      "编辑 -> 重做 restores the undone material node");
                menuClick(editTitle.center().x, editTitle.center().y);
                {
                    const Rect historyEntry = materialMenuPage.MenuItemRect(1, 2);
                    menuHover(historyEntry.center().x, historyEntry.center().y);
                }
                check(materialMenuPage.HistorySubmenuOpen() &&
                          materialMenuPage.HistorySubmenuRect().w > 0.0f &&
                          materialMenuPage.HistoryMenuCount() == 3 &&
                          materialMenuPage.HistoryMenuCurrentIndex() == 2 &&
                          materialMenuPage.HistoryMenuItemRect(0).w > 0.0f &&
                          materialMenuPage.HistoryMenuItemRect(1).w > 0.0f &&
                          materialMenuPage.HistoryMenuItemRect(2).w > 0.0f &&
                          materialMenuPage.HistoryMenuItemRect(3).empty(),
                      "hovering 重做历史 opens the material editor's clickable timeline flyout");
                {
                    DrawList flyoutDraw;
                    materialMenuPage.Draw(flyoutDraw);
                    check(!flyoutDraw.Vertices().empty(),
                          "the material history flyout renders through the normal 2D draw list");
                }
                {
                    const Rect firstEntry = materialMenuPage.HistoryMenuItemRect(0);
                    menuClick(firstEntry.center().x, firstEntry.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 0 &&
                          menuEditor->NodeCount() == 6 &&
                          material::FindNode(menuEditor->GraphData(), firstAdd) == nullptr &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) == nullptr,
                      "clicking 初始状态 in 重做历史 jumps the material editor back to its baseline");
                menuClick(editTitle.center().x, editTitle.center().y);
                check(materialMenuPage.MenuOpen() && !materialMenuPage.MenuItemEnabled(1, 0) &&
                          materialMenuPage.MenuItemEnabled(1, 1) &&
                          materialMenuPage.MenuItemEnabled(1, 2),
                      "after jumping to the material baseline only 重做 remains available");
                {
                    const Rect historyEntry = materialMenuPage.MenuItemRect(1, 2);
                    menuHover(historyEntry.center().x, historyEntry.center().y);
                    const Rect newestEntry = materialMenuPage.HistoryMenuItemRect(2);
                    menuClick(newestEntry.center().x, newestEntry.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 2 &&
                          menuEditor->NodeCount() == 8 &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) != nullptr,
                      "clicking the newest material history row jumps forward and restores both edits");
            }
        }
        {
            // Independent project image chooser page: tree root, selection and
            // dropped files/folders routed through the same dialog logic that
            // the draggable FilePickerWindow hosts.
            FilePicker imagePicker(fonts);
            imagePicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            imagePicker.SetTheme(MakeTheme(true));
            const std::filesystem::path quadrantsPath = imageRoot / L"Textures" / L"quadrants.png";
            imagePicker.Open(FilePicker::Mode::ImageFile, imageRoot, quadrantsPath);
            bool treeHasQuadrants = false;
            for (int row = 0; row < imagePicker.RowCount(); ++row) {
                if (imagePicker.RowName(row) == "quadrants.png" && !imagePicker.RowIsDirectory(row) &&
                    imagePicker.RowDepth(row) == 2) {
                    treeHasQuadrants = true;
                }
            }
            check(imagePicker.CurrentMode() == FilePicker::Mode::ImageFile &&
                      imagePicker.Root() == imageRoot.lexically_normal() &&
                      imagePicker.IsOpen() && treeHasQuadrants &&
                      imagePicker.SelectedPath() == quadrantsPath.lexically_normal() &&
                      imagePicker.PathText().find("quadrants.png") != std::string::npos,
                  "the independent image chooser is rooted at the project path and lists image files like an explorer tree");
            auto pickerClick = [&](FilePicker& picker, float x, float y, double time) {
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
            const Rect pickerConfirm = imagePicker.ConfirmRect();
            const FilePicker::Result pickedResult = pickerClick(
                imagePicker, pickerConfirm.center().x, pickerConfirm.center().y, 500.0);
            check(pickedResult == FilePicker::Result::Accepted && !imagePicker.IsOpen() &&
                      imagePicker.ResultPath() == quadrantsPath.lexically_normal(),
                  "confirming the project image chooser returns the chosen image path");

            const std::filesystem::path notesPath = imageRoot / L"notes.txt";
            {
                std::ofstream notes(notesPath, std::ios::binary | std::ios::trunc);
                notes << "not an image\n";
            }
            FilePicker dropImage(fonts);
            dropImage.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 0.0f);
            dropImage.SetTheme(MakeTheme(true));
            dropImage.Open(FilePicker::Mode::ImageFile, imageRoot, imageRoot);
            const FilePicker::Result wrongDrop =
                dropImage.AcceptDroppedPaths({notesPath});
            check(wrongDrop == FilePicker::Result::None && dropImage.IsOpen() &&
                      !dropImage.Error().empty() &&
                      dropImage.SelectedPath() == imageRoot.lexically_normal(),
                  "dropping a non-image into the image chooser is rejected with a visible error and keeps the dialog open");
            const std::filesystem::path texturesDir = imageRoot / L"Textures";
            const FilePicker::Result folderDropInImage =
                dropImage.AcceptDroppedPaths({texturesDir});
            bool expandedHasQuadrants = false;
            for (int row = 0; row < dropImage.RowCount(); ++row) {
                if (dropImage.RowName(row) == "quadrants.png") {
                    expandedHasQuadrants = true;
                }
            }
            check(folderDropInImage == FilePicker::Result::None && dropImage.IsOpen() &&
                      dropImage.SelectedPath() == texturesDir.lexically_normal() &&
                      expandedHasQuadrants,
                  "dropping a project folder onto the image chooser expands it in the explorer tree");
            const FilePicker::Result internalDrop =
                dropImage.AcceptDroppedPaths({quadrantsPath});
            check(internalDrop == FilePicker::Result::Accepted && !dropImage.IsOpen() &&
                      dropImage.ResultPath() == quadrantsPath.lexically_normal(),
                  "dropping a project image file onto the image chooser accepts it");
            FilePicker dropExternalImage(fonts);
            dropExternalImage.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            dropExternalImage.Open(FilePicker::Mode::ImageFile, imageRoot, imageRoot);
            const FilePicker::Result externalDrop =
                dropExternalImage.AcceptDroppedPaths({externalImagePath});
            check(externalDrop == FilePicker::Result::Accepted &&
                      !dropExternalImage.IsOpen() &&
                      dropExternalImage.ResultPath() == externalImagePath.lexically_normal(),
                  "dropping an image from the desktop/system Explorer outside the project is accepted by absolute path");
            FilePicker dropFolder(fonts);
            dropFolder.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            dropFolder.Open(FilePicker::Mode::Folder, imageRoot, imageRoot);
            const FilePicker::Result folderAccepted =
                dropFolder.AcceptDroppedPaths({texturesDir});
            check(folderAccepted == FilePicker::Result::Accepted && !dropFolder.IsOpen() &&
                      dropFolder.ResultPath() == texturesDir.lexically_normal(),
                  "dropping a folder onto a folder-selection dialog selects and accepts it");
        }
        {
            // External OS files/folders dropped onto the engine's file explorer
            // are copied recursively into the project folder under the cursor.
            const std::filesystem::path dropRoot = workRoot / L"drop-project";
            const std::filesystem::path sourceDir = workRoot / L"drop-source";
            std::filesystem::create_directories(dropRoot / L"target", ec);
            std::filesystem::create_directories(sourceDir / L"dropped_folder", ec);
            auto writeDropped = [&](const std::filesystem::path& path, const char* text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            auto readDropped = [&](const std::filesystem::path& path) -> std::string {
                std::ifstream in(path, std::ios::binary);
                std::ostringstream buffer;
                buffer << in.rdbuf();
                return buffer.str();
            };
            writeDropped(sourceDir / L"dropped_note.txt", "dropped from desktop\n");
            writeDropped(sourceDir / L"dropped_folder" / L"child.txt", "nested folder content\n");
            writeDropped(sourceDir / L"other.txt", "onto target folder\n");
            EditorWorkspace dropWs(fonts, dropRoot);
            dropWs.SetViewport(1280.0f, 800.0f, 1.0f);
            dropWs.SetTheme(MakeTheme(true));
            const int dropExplorer = dropWs.OpenPanel(PanelType::FileExplorer);
            {
                UiInput idle;
                idle.time = 600.0;
                (void)dropWs.Update(idle);
                DrawList explorerDraw;
                dropWs.Draw(explorerDraw);
            }
            auto explorerRowNamed = [&](const std::string& name) {
                for (int row = 0; row < dropWs.ExplorerRowCount(dropExplorer); ++row) {
                    if (dropWs.ExplorerRowName(dropExplorer, row) == name) {
                        return row;
                    }
                }
                return -1;
            };
            const Rect rootRowRect = dropWs.ExplorerRowRect(dropExplorer, 0);
            const std::filesystem::path droppedNote = sourceDir / L"dropped_note.txt";
            const std::filesystem::path droppedFolder = sourceDir / L"dropped_folder";
            const bool rootDrop = dropWs.DropExternalFilesAt(
                rootRowRect.center().x, rootRowRect.center().y, {droppedNote, droppedFolder});
            const bool copiedToRoot =
                rootDrop &&
                std::filesystem::is_regular_file(dropRoot / L"dropped_note.txt", ec) &&
                readDropped(dropRoot / L"dropped_note.txt") == "dropped from desktop\n" &&
                std::filesystem::is_regular_file(dropRoot / L"dropped_folder" / L"child.txt", ec) &&
                readDropped(dropRoot / L"dropped_folder" / L"child.txt") ==
                    "nested folder content\n";
            check(copiedToRoot && explorerRowNamed("dropped_note.txt") >= 0 &&
                      explorerRowNamed("dropped_folder") >= 0 &&
                      dropWs.ExplorerRowIsDirectory(dropExplorer,
                                                    explorerRowNamed("dropped_folder")) &&
                      dropWs.ExplorerSelectedCount(dropExplorer) == 2,
                  "dropping system files and a folder onto the engine file explorer copies both recursively and selects them");

            const bool duplicateDrop = dropWs.DropExternalFilesAt(
                rootRowRect.center().x, rootRowRect.center().y, {droppedNote, droppedFolder});
            check(duplicateDrop &&
                      std::filesystem::is_regular_file(dropRoot / L"dropped_note (2).txt", ec) &&
                      readDropped(dropRoot / L"dropped_note (2).txt") ==
                          "dropped from desktop\n" &&
                      std::filesystem::is_regular_file(
                          dropRoot / L"dropped_folder (2)" / L"child.txt", ec) &&
                      readDropped(dropRoot / L"dropped_folder (2)" / L"child.txt") ==
                          "nested folder content\n",
                  "dropping the same OS files again creates uniquely named copies instead of overwriting");

            const int targetRow = explorerRowNamed("target");
            const Rect targetRowRect = dropWs.ExplorerRowRect(dropExplorer, targetRow);
            const bool targetDrop = targetRow >= 0 &&
                                    dropWs.DropExternalFilesAt(
                                        targetRowRect.center().x, targetRowRect.center().y,
                                        {sourceDir / L"other.txt"}) &&
                                    std::filesystem::is_regular_file(
                                        dropRoot / L"target" / L"other.txt", ec) &&
                                    readDropped(dropRoot / L"target" / L"other.txt") ==
                                        "onto target folder\n";
            check(targetDrop,
                  "dropping an OS file onto a folder row copies it into that project subfolder");
            const bool selfDrop = dropWs.DropExternalFilesAt(
                rootRowRect.center().x, rootRowRect.center().y, {dropRoot});
            check(!selfDrop && !std::filesystem::exists(dropRoot / L"drop-project", ec),
                  "a project folder dropped onto itself is ignored instead of being copied recursively");

            // ---- Ctrl+V pastes files/folders copied in Windows Explorer -----
            const std::filesystem::path pasteRoot = workRoot / L"clipboard-paste";
            const std::filesystem::path pasteSource = workRoot / L"clipboard-source";
            std::filesystem::create_directories(pasteRoot, ec);
            std::filesystem::create_directories(pasteSource / L"pasted_folder", ec);
            writeDropped(pasteSource / L"pasted.txt", "pasted from windows explorer\n");
            writeDropped(pasteSource / L"pasted_folder" / L"nested.txt",
                         "nested pasted folder\n");
            auto setClipboardFiles =
                [](const std::vector<std::filesystem::path>& paths) -> bool {
                std::wstring list;
                for (const std::filesystem::path& path : paths) {
                    list += path.wstring();
                    list.push_back(L'\0');
                }
                list.push_back(L'\0');
                const SIZE_T bytes =
                    sizeof(DROPFILES) + list.size() * sizeof(wchar_t);
                HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
                if (!memory) {
                    return false;
                }
                auto* drop = static_cast<DROPFILES*>(GlobalLock(memory));
                if (!drop) {
                    GlobalFree(memory);
                    return false;
                }
                drop->pFiles = sizeof(DROPFILES);
                drop->fWide = TRUE;
                memcpy(reinterpret_cast<char*>(drop) + sizeof(DROPFILES), list.data(),
                       list.size() * sizeof(wchar_t));
                GlobalUnlock(memory);
                bool clipboardOpened = false;
                for (int attempt = 0; attempt < 20 && !clipboardOpened; ++attempt) {
                    clipboardOpened = OpenClipboard(nullptr) != 0;
                    if (!clipboardOpened) {
                        Sleep(1);
                    }
                }
                if (!clipboardOpened) {
                    GlobalFree(memory);
                    return false;
                }
                if (!EmptyClipboard()) {
                    CloseClipboard();
                    GlobalFree(memory);
                    return false;
                }
                if (!SetClipboardData(CF_HDROP, memory)) {
                    CloseClipboard();
                    GlobalFree(memory);
                    return false;
                }
                CloseClipboard();
                return true;
            };
            const std::vector<std::filesystem::path> copiedInExplorer = {
                pasteSource / L"pasted.txt", pasteSource / L"pasted_folder"};
            const bool clipboardFilesSet = setClipboardFiles(copiedInExplorer);
            EditorWorkspace pasteWs(fonts, pasteRoot);
            pasteWs.SetViewport(1280.0f, 800.0f, 1.0f);
            pasteWs.SetTheme(MakeTheme(true));
            const int pasteExplorer = pasteWs.OpenPanel(PanelType::FileExplorer);
            UiInput pasteSettle;
            pasteSettle.time = 610.0;
            pasteSettle.mouseX = 640.0f;
            pasteSettle.mouseY = 400.0f;
            (void)pasteWs.Update(pasteSettle);
            DrawList pasteDraw;
            pasteWs.Draw(pasteDraw);
            auto pasteRowNamed = [&](const std::string& name) {
                for (int row = 0; row < pasteWs.ExplorerRowCount(pasteExplorer); ++row) {
                    if (pasteWs.ExplorerRowName(pasteExplorer, row) == name) {
                        return row;
                    }
                }
                return -1;
            };
            auto sendPasteKey = [&](double time) {
                UiInput pasteKey;
                pasteKey.time = time;
                pasteKey.mouseX = 640.0f;
                pasteKey.mouseY = 400.0f;
                pasteKey.ctrl = true;
                pasteKey.keys = {GLFW_KEY_V};
                (void)pasteWs.Update(pasteKey);
            };
            auto clickPasteRow = [&](int row, double time) {
                const Rect rect = pasteWs.ExplorerRowRect(pasteExplorer, row);
                UiInput down;
                down.time = time;
                down.mouseX = rect.center().x;
                down.mouseY = rect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)pasteWs.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)pasteWs.Update(up);
            };
            sendPasteKey(611.0);
            const std::vector<std::filesystem::path> clipboardAfterPaste =
                platform::GetClipboardFilePaths();
            check(clipboardFilesSet && clipboardAfterPaste.size() == copiedInExplorer.size() &&
                      std::filesystem::is_regular_file(pasteRoot / L"pasted.txt", ec) &&
                      readDropped(pasteRoot / L"pasted.txt") ==
                          "pasted from windows explorer\n" &&
                      std::filesystem::is_regular_file(
                          pasteRoot / L"pasted_folder" / L"nested.txt", ec) &&
                      readDropped(pasteRoot / L"pasted_folder" / L"nested.txt") ==
                          "nested pasted folder\n" &&
                      pasteRowNamed("pasted.txt") >= 0 &&
                      pasteRowNamed("pasted_folder") >= 0 &&
                      pasteWs.ExplorerSelectedCount(pasteExplorer) == 2,
                  "Ctrl+V in the engine file explorer pastes files and folders copied from Windows Explorer, copies them recursively and keeps the system clipboard intact");
            const Rect pasteRootRow = pasteWs.ExplorerRowRect(pasteExplorer, 0);
            clickPasteRow(0, 612.0);
            sendPasteKey(613.0);
            check(pasteRootRow.w > 1.0f &&
                      std::filesystem::is_regular_file(pasteRoot / L"pasted (2).txt", ec) &&
                      readDropped(pasteRoot / L"pasted (2).txt") ==
                          "pasted from windows explorer\n" &&
                      std::filesystem::is_regular_file(
                          pasteRoot / L"pasted_folder (2)" / L"nested.txt", ec) &&
                      readDropped(pasteRoot / L"pasted_folder (2)" / L"nested.txt") ==
                          "nested pasted folder\n" &&
                      pasteRowNamed("pasted (2).txt") >= 0 &&
                      pasteRowNamed("pasted_folder (2)") >= 0,
                  "pasting the same Windows Explorer clipboard again creates uniquely named copies instead of overwriting");

            // ---- Dragging files from the engine explorer onto every file ----
            // ---- picker: Mesh Renderer material field and image texture ----
            std::error_code internalEc;
            const std::filesystem::path internalDragRoot =
                workRoot / L"internal-drag-project";
            std::filesystem::create_directories(internalDragRoot / L"Materials", internalEc);
            const std::filesystem::path draggedMaterial =
                internalDragRoot / L"Materials" / L"dragged_copper.imaterial";
            {
                std::ofstream out(draggedMaterial, std::ios::binary | std::ios::trunc);
                const std::string text =
                    material::SerializeGraph(material::MakeDefaultGraph());
                out.write(text.data(), static_cast<std::streamsize>(text.size()));
            }
            const std::filesystem::path draggedImage =
                internalDragRoot / L"drag_image.png";
            const bool draggedImageWritten =
                writeTestPng(draggedImage, 1, 1, {255, 128, 0, 255});
            const std::filesystem::path internalDragScene =
                internalDragRoot / L"internal_drag.iscene";
            SceneDocument internalDragDoc;
            const int internalDragCube =
                internalDragDoc.AddCubeObject(internalDragDoc.RootCollection());
            const bool internalDragSceneSaved = internalDragDoc.SaveToFile(internalDragScene);
            {
                EditorWorkspace idragWs(fonts, internalDragRoot);
                idragWs.SetViewport(1280.0f, 800.0f, 1.0f);
                idragWs.SetTheme(MakeTheme(true));
                const int scenePanel = idragWs.OpenSceneEditor(internalDragScene);
                const int explorerPanel = idragWs.OpenPanel(PanelType::FileExplorer);
                idragWs.ExpandExplorerPathForPreview(explorerPanel,
                                                     internalDragRoot / L"Materials");
                double dragTime = 700.0;
                auto dragUpdate = [&](UiInput& in) {
                    in.time = ++dragTime;
                    (void)idragWs.Update(in);
                };
                UiInput dragIdle;
                dragIdle.mouseX = 640.0f;
                dragIdle.mouseY = 400.0f;
                dragUpdate(dragIdle);
                DrawList dragDraw;
                idragWs.Draw(dragDraw);
                auto clickInternal = [&](float x, float y) {
                    UiInput down;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    dragUpdate(down);
                    UiInput up = down;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    dragUpdate(up);
                };
                int cubeRow = -1;
                for (int row = 0; row < idragWs.OutlinerRowCount(scenePanel); ++row) {
                    if (!idragWs.OutlinerRowIsCollection(scenePanel, row) &&
                        idragWs.OutlinerRowName(scenePanel, row) == "正方体") {
                        cubeRow = row;
                        break;
                    }
                }
                if (cubeRow >= 0) {
                    const Rect cubeRowRect = idragWs.OutlinerRowRect(scenePanel, cubeRow);
                    clickInternal(cubeRowRect.center().x, cubeRowRect.center().y);
                }
                dragIdle.time = dragTime;
                (void)idragWs.Update(dragIdle);
                dragDraw.Clear();
                idragWs.Draw(dragDraw);
                int materialRow = -1;
                for (int row = 0; row < idragWs.ExplorerRowCount(explorerPanel); ++row) {
                    if (idragWs.ExplorerRowName(explorerPanel, row) ==
                        "dragged_copper.imaterial") {
                        materialRow = row;
                        break;
                    }
                }
                const Rect materialRowRect =
                    materialRow >= 0 ? idragWs.ExplorerRowRect(explorerPanel, materialRow)
                                     : Rect{};
                Rect materialButtonRect{};
                for (int attempt = 0; attempt < 80; ++attempt) {
                    materialButtonRect =
                        idragWs.SceneMeshRendererMaterialButtonRect(scenePanel, 0);
                    const Rect prop = idragWs.ScenePropertiesRect(scenePanel);
                    if (materialButtonRect.w <= 1.0f || materialButtonRect.h <= 1.0f ||
                        (materialButtonRect.y >= prop.y + 2.0f &&
                         materialButtonRect.bottom() <= prop.bottom() - 1.0f)) {
                        break;
                    }
                    UiInput scroll;
                    scroll.mouseX = prop.center().x;
                    scroll.mouseY = prop.center().y;
                    scroll.scrollY = materialButtonRect.y < prop.y + 2.0f ? 1.0f : -1.0f;
                    dragUpdate(scroll);
                }
                const Rect materialProp = idragWs.ScenePropertiesRect(scenePanel);
                const bool materialButtonVisible =
                    materialButtonRect.w > 1.0f &&
                    materialButtonRect.y >= materialProp.y + 2.0f &&
                    materialButtonRect.bottom() <= materialProp.bottom() - 1.0f;
                bool internalMaterialDragStarted = false;
                if (materialRow >= 0 && materialRowRect.w > 1.0f &&
                    materialButtonVisible) {
                    UiInput down;
                    down.mouseX = materialRowRect.x + 80.0f;
                    down.mouseY = materialRowRect.center().y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    dragUpdate(down);
                    UiInput move = down;
                    move.mousePressed = false;
                    move.mouseX = materialButtonRect.center().x;
                    move.mouseY = materialButtonRect.center().y;
                    dragUpdate(move);
                    internalMaterialDragStarted = idragWs.IsDraggingFiles();
                    DrawList dragOverlay;
                    idragWs.Draw(dragOverlay);
                    UiInput up = move;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    dragUpdate(up);
                }
                check(internalDragSceneSaved && idragWs.ActiveObjectId(scenePanel) ==
                                                  internalDragCube,
                      "internal material drag probe: scene loads and the cube is the active object");
                check(materialRow >= 0 && materialRowRect.w > 1.0f &&
                          materialButtonVisible,
                      "internal material drag probe: explorer row and 选择 button rects exist");
                check(internalMaterialDragStarted && !idragWs.IsDraggingFiles(),
                      "internal material drag probe: drag starts and ends");
                check(idragWs.SceneObjectMeshRenderer(scenePanel, internalDragCube)
                              .materialFile == "Materials/dragged_copper.imaterial",
                      "dragging an .imaterial row from the engine file explorer onto a Mesh Renderer's 选择 button binds it to that renderer");
                check(idragWs.SceneHistoryLabelAt(scenePanel,
                                                  idragWs.SceneHistoryIndex(scenePanel)) ==
                          "修改材质文件",
                      "binding a dragged .imaterial row records one 修改材质文件 history step");
            }
            {
                EditorWorkspace mdragWs(fonts, internalDragRoot);
                mdragWs.SetViewport(1800.0f, 1000.0f, 1.0f);
                mdragWs.SetTheme(MakeTheme(true));
                const int materialPanel = mdragWs.OpenPanel(PanelType::MaterialGraph);
                const int explorerPanel = mdragWs.OpenPanel(PanelType::FileExplorer);
                MaterialEditor* dragEditor = mdragWs.MaterialPanel(materialPanel);
                bool internalImageAdded = false;
                int dragImageNodeId = -1;
                if (dragEditor) {
                    dragEditor->ResetToDefaultForPreview();
                    dragImageNodeId = dragEditor->AddNodeForPreview(
                        material::NodeType::Image, 180.0f, 430.0f);
                    internalImageAdded =
                        dragImageNodeId >= 0 && dragEditor->SelectNodeById(dragImageNodeId);
                }
                double dragTime = 760.0;
                auto dragUpdate = [&](UiInput& in) {
                    in.time = ++dragTime;
                    (void)mdragWs.Update(in);
                };
                UiInput dragIdle;
                dragIdle.mouseX = 700.0f;
                dragIdle.mouseY = 420.0f;
                dragUpdate(dragIdle);
                DrawList dragDraw;
                mdragWs.Draw(dragDraw);
                int imageRow = -1;
                for (int row = 0; row < mdragWs.ExplorerRowCount(explorerPanel); ++row) {
                    if (mdragWs.ExplorerRowName(explorerPanel, row) == "drag_image.png") {
                        imageRow = row;
                        break;
                    }
                }
                const Rect imageRowRect =
                    imageRow >= 0 ? mdragWs.ExplorerRowRect(explorerPanel, imageRow) : Rect{};
                const Rect imageDropRect =
                    dragEditor ? dragEditor->InspectorImageDropRect() : Rect{};
                bool internalImageDragStarted = false;
                if (dragEditor && imageRowRect.w > 1.0f && imageDropRect.w > 1.0f) {
                    UiInput down;
                    down.mouseX = imageRowRect.x + 80.0f;
                    down.mouseY = imageRowRect.center().y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    dragUpdate(down);
                    UiInput move = down;
                    move.mousePressed = false;
                    move.mouseX = imageDropRect.center().x;
                    move.mouseY = imageDropRect.center().y;
                    dragUpdate(move);
                    internalImageDragStarted = mdragWs.IsDraggingFiles();
                    DrawList dragOverlay;
                    mdragWs.Draw(dragOverlay);
                    UiInput up = move;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    dragUpdate(up);
                }
                const material::GraphNode* draggedNode =
                    dragEditor && internalImageAdded
                        ? material::FindNode(dragEditor->GraphData(), dragImageNodeId)
                        : nullptr;
                check(draggedImageWritten && internalImageAdded && internalImageDragStarted &&
                          !mdragWs.IsDraggingFiles() && draggedNode &&
                          draggedNode->imagePath == "drag_image.png" &&
                          dragEditor->GraphSaved() && dragEditor->ImageError().empty(),
                      "dragging an image row from the engine file explorer onto the Image Texture inspector applies it to that node");
            }
        }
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
