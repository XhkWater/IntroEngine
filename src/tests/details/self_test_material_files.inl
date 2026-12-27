// Material history, image picker, and OS/explorer drag-and-drop.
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
