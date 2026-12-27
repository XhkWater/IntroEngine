            const int newFolderRow = findAddRow("NewFolder");
            const Rect newFolderRowRect = addPage.FolderRowRect(newFolderRow);
            rightClickAdd(newFolderRowRect.x + 90.0f, newFolderRowRect.center().y, 13.4);
            check(addPage.ContextMenuOpen() &&
                      addPage.ContextMenuItemEnabled(AddExplorerAction::Rename),
                  "right-clicking a created folder enables rename");
            const Rect renameItem =
                addPage.ContextMenuItemRect(AddExplorerAction::Rename);
            clickAdd(renameItem.center().x, renameItem.center().y, 13.5);
            check(addPage.InlineEditActive() &&
                      addPage.InlineEditText() == "NewFolder",
                  "rename edits the folder name inline");
            pressAddKey(GLFW_KEY_A, true, 13.6);
            typeAddText("Renamed", 13.7);
            pressAddKey(GLFW_KEY_ENTER, false, 13.8);
            check(std::filesystem::is_directory(addProject / L"Renamed", ec) &&
                      !std::filesystem::exists(addProject / L"NewFolder", ec) &&
                      findAddRow("Renamed") >= 0 && findAddRow("NewFolder") < 0 &&
                      addPage.SelectedPath() == addProject / L"Renamed",
                  "renaming a folder updates the disk and the tree");

            const int renamedRow = findAddRow("Renamed");
            const Rect renamedRowRect = addPage.FolderRowRect(renamedRow);
            rightClickAdd(renamedRowRect.x + 90.0f, renamedRowRect.center().y, 13.9);
            const Rect copyItem = addPage.ContextMenuItemRect(AddExplorerAction::Copy);
            clickAdd(copyItem.center().x, copyItem.center().y, 14.0);
            check(addPage.ExplorerClipboardCount() == 1 && !addPage.ExplorerClipboardCut(),
                  "copy stores the selected folder in the add window clipboard");
            const int scenesRow2 = findAddRow("Scenes");
            const Rect scenesRowRect2 = addPage.FolderRowRect(scenesRow2);
            rightClickAdd(scenesRowRect2.x + 90.0f, scenesRowRect2.center().y, 14.1);
            check(addPage.ContextMenuItemEnabled(AddExplorerAction::Paste),
                  "paste is enabled on the destination folder after copying");
            const Rect pasteItem =
                addPage.ContextMenuItemRect(AddExplorerAction::Paste);
            clickAdd(pasteItem.center().x, pasteItem.center().y, 14.2);
            check(std::filesystem::is_directory(addProject / L"Scenes" / L"Renamed", ec) &&
                      std::filesystem::is_directory(addProject / L"Renamed", ec) &&
                      addPage.SelectedPath() == addProject / L"Scenes" / L"Renamed",
                  "pasting a copied folder creates a copy under the target path");

            int nestedRenamedRow = -1;
            for (int i = 0; i < addPage.FolderRowCount(); ++i) {
                if (addPage.FolderRowSelected(i)) {
                    nestedRenamedRow = i;
                    break;
                }
            }
            check(nestedRenamedRow >= 0 &&
                      addPage.FolderRowName(nestedRenamedRow) == "Renamed",
                  "the pasted folder appears nested under its target");
            const Rect nestedRenamedRect = addPage.FolderRowRect(nestedRenamedRow);
            rightClickAdd(nestedRenamedRect.x + 90.0f, nestedRenamedRect.center().y, 14.3);
            check(addPage.ContextMenuOpen() &&
                      addPage.ContextMenuItemEnabled(AddExplorerAction::Delete),
                  "right-clicking the nested pasted folder enables delete");
            const Rect deleteItem =
                addPage.ContextMenuItemRect(AddExplorerAction::Delete);
            clickAdd(deleteItem.center().x, deleteItem.center().y, 14.4);
            check(!std::filesystem::exists(addProject / L"Scenes" / L"Renamed", ec) &&
                      std::filesystem::is_directory(addRecycle / L"Renamed", ec) &&
                      std::filesystem::is_directory(addProject / L"Renamed", ec) &&
                      addPage.SelectedPath() == addProject / L"Scenes",
                  "deleting a folder moves it to the Recycle Bin and selects its parent");

            DrawList addDraw;
            addPage.Draw(addDraw);
            check(!addDraw.Vertices().empty() && !addDraw.Commands().empty(),
                  "add dialog draws custom geometry");
        }

        const std::filesystem::path sceneProject = workRoot / L"scene-project";
        std::filesystem::remove_all(sceneProject, ec);
        std::filesystem::create_directories(sceneProject, ec);
        {
            std::ofstream ignore(sceneProject / L"ignore.txt",
                                 std::ios::binary | std::ios::trunc);
            ignore << "ignored\n";
        }

        {
            AddPage sceneAddPage(fonts, sceneProject);
            sceneAddPage.SetTheme(MakeTheme(true));
            sceneAddPage.SetViewport(860.0f, 560.0f, 1.0f);
            sceneAddPage.PreloadFonts();
            int sceneConfirms = 0;
            std::filesystem::path createdScene;
            sceneAddPage.onConfirm = [&]() { ++sceneConfirms; };
            sceneAddPage.onSceneCreated = [&](const std::filesystem::path& path) {
                createdScene = path;
            };
            UiInput sceneIdle;
            sceneIdle.time = 20.0;
            (void)sceneAddPage.Update(sceneIdle);
            const Rect sceneConfirm = sceneAddPage.ConfirmButtonRect();
            UiInput sceneDown;
            sceneDown.time = 20.1;
            sceneDown.mouseX = sceneConfirm.center().x;
            sceneDown.mouseY = sceneConfirm.center().y;
            sceneDown.mouseDown = true;
            sceneDown.mousePressed = true;
            (void)sceneAddPage.Update(sceneDown);
            UiInput sceneUp = sceneDown;
            sceneUp.time = 20.15;
            sceneUp.mouseDown = false;
            sceneUp.mousePressed = false;
            sceneUp.mouseReleased = true;
            (void)sceneAddPage.Update(sceneUp);
            check(sceneConfirms == 1 &&
                      createdScene == sceneProject / L"新场景.iscene" &&
                      std::filesystem::is_regular_file(createdScene, ec),
                  "confirming a scene creates the .iscene file and reports its path");

            AddPage duplicatePage(fonts, sceneProject);
            duplicatePage.SetTheme(MakeTheme(true));
            duplicatePage.SetViewport(860.0f, 560.0f, 1.0f);
            duplicatePage.PreloadFonts();
            int duplicateConfirms = 0;
            duplicatePage.onConfirm = [&]() { ++duplicateConfirms; };
            UiInput duplicateIdle;
            duplicateIdle.time = 21.0;
            (void)duplicatePage.Update(duplicateIdle);
            const Rect duplicateConfirm = duplicatePage.ConfirmButtonRect();
            UiInput duplicateDown;
            duplicateDown.time = 21.1;
            duplicateDown.mouseX = duplicateConfirm.center().x;
            duplicateDown.mouseY = duplicateConfirm.center().y;
            duplicateDown.mouseDown = true;
            duplicateDown.mousePressed = true;
            (void)duplicatePage.Update(duplicateDown);
            UiInput duplicateUp = duplicateDown;
            duplicateUp.time = 21.15;
            duplicateUp.mouseDown = false;
            duplicateUp.mousePressed = false;
            duplicateUp.mouseReleased = true;
            (void)duplicatePage.Update(duplicateUp);
            check(duplicateConfirms == 0 && !duplicatePage.NameError().empty(),
                  "an existing scene file is rejected with a name error");
        }

        {
            // File -> Add: the third type card creates a real .imaterial
            // blueprint under <project>/Materials.
            AddPage materialAddPage(fonts, sceneProject);
            materialAddPage.SetTheme(MakeTheme(true));
            materialAddPage.SetViewport(860.0f, 560.0f, 1.0f);
            materialAddPage.PreloadFonts();
            int materialConfirms = 0;
            int materialCreatedCount = 0;
            std::filesystem::path createdMaterial;
            materialAddPage.onConfirm = [&]() { ++materialConfirms; };
            materialAddPage.onMaterialCreated = [&](const std::filesystem::path& path) {
                ++materialCreatedCount;
                createdMaterial = path;
            };
            auto clickMaterialAdd = [](AddPage& page, float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)page.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)page.Update(up);
            };
            UiInput materialAddIdle;
            materialAddIdle.time = 21.5;
            (void)materialAddPage.Update(materialAddIdle);
            const Rect sceneCard = materialAddPage.TypeCardRect(0);
            const Rect scriptCard = materialAddPage.TypeCardRect(1);
            const Rect materialCard = materialAddPage.TypeCardRect(2);
            check(sceneCard.w > 1.0f && scriptCard.w > 1.0f && materialCard.w > 1.0f &&
                      sceneCard.y < scriptCard.y && scriptCard.y < materialCard.y &&
                      materialCard.bottom() <= 560.0f,
                  "add dialog shows a third 材质 type card below 场景 and 脚本");
            clickMaterialAdd(materialAddPage, materialCard.center().x, materialCard.center().y,
                             21.6);
            bool materialsRowSelected = false;
            for (int i = 0; i < materialAddPage.FolderRowCount(); ++i) {
                if (materialAddPage.FolderRowSelected(i) &&
                    materialAddPage.FolderRowName(i) == "Materials") {
                    materialsRowSelected = true;
                }
            }
            check(materialAddPage.SelectedType() == 2 &&
                      materialAddPage.FileName() == "新材质" &&
                      materialAddPage.SelectedPath() == sceneProject / L"Materials" &&
                      std::filesystem::is_directory(sceneProject / L"Materials", ec) &&
                      materialsRowSelected,
                  "selecting 材质 updates the default name and targets the project's Materials folder");
            const Rect materialConfirm = materialAddPage.ConfirmButtonRect();
            clickMaterialAdd(materialAddPage, materialConfirm.center().x,
                             materialConfirm.center().y, 21.7);
            const std::filesystem::path expectedMaterial =
                sceneProject / L"Materials" / L"新材质.imaterial";
            material::Graph createdGraph;
            bool createdGraphParses = false;
            if (std::filesystem::is_regular_file(expectedMaterial, ec)) {
                std::ifstream in(expectedMaterial, std::ios::binary);
                std::ostringstream buffer;
                buffer << in.rdbuf();
                createdGraphParses = material::DeserializeGraph(buffer.str(), createdGraph);
            }
            check(materialConfirms == 1 && materialCreatedCount == 1 &&
                      createdMaterial == expectedMaterial && createdGraphParses &&
                      createdGraph.nodes.size() == 6 && createdGraph.links.size() == 6,
                  "confirming 材质 writes a valid six-node .imaterial blueprint into Materials and reports its path");

            MaterialEditor createdEditor(fonts);
            createdEditor.SetProjectRoot(sceneProject);
            std::string createdOpenError;
            check(createdEditor.OpenMaterialFile(expectedMaterial, &createdOpenError) &&
                      createdOpenError.empty() && createdEditor.GraphSaved() &&
                      createdEditor.NodeCount() == 6 && createdEditor.LinkCount() == 6,
                  "the material blueprint created by File -> Add opens in the material editor");

            AddPage materialDuplicatePage(fonts, sceneProject);
            materialDuplicatePage.SetTheme(MakeTheme(true));
            materialDuplicatePage.SetViewport(860.0f, 560.0f, 1.0f);
            materialDuplicatePage.PreloadFonts();
            int materialDuplicateConfirms = 0;
            materialDuplicatePage.onConfirm = [&]() { ++materialDuplicateConfirms; };
            UiInput materialDuplicateIdle;
            materialDuplicateIdle.time = 22.0;
            (void)materialDuplicatePage.Update(materialDuplicateIdle);
            const Rect duplicateMaterialCard = materialDuplicatePage.TypeCardRect(2);
            UiInput duplicateMaterialDown;
            duplicateMaterialDown.time = 22.1;
            duplicateMaterialDown.mouseX = duplicateMaterialCard.center().x;
            duplicateMaterialDown.mouseY = duplicateMaterialCard.center().y;
            duplicateMaterialDown.mouseDown = true;
            duplicateMaterialDown.mousePressed = true;
            (void)materialDuplicatePage.Update(duplicateMaterialDown);
            UiInput duplicateMaterialUp = duplicateMaterialDown;
            duplicateMaterialUp.time = 22.15;
            duplicateMaterialUp.mouseDown = false;
            duplicateMaterialUp.mousePressed = false;
            duplicateMaterialUp.mouseReleased = true;
            (void)materialDuplicatePage.Update(duplicateMaterialUp);
            const Rect duplicateMaterialConfirm = materialDuplicatePage.ConfirmButtonRect();
            clickMaterialAdd(materialDuplicatePage, duplicateMaterialConfirm.center().x,
                             duplicateMaterialConfirm.center().y, 22.2);
            check(materialDuplicateConfirms == 0 && !materialDuplicatePage.NameError().empty(),
                  "creating a material with an existing name is rejected without overwriting it");

            AddPage materialWrongFolderPage(fonts, sceneProject);
            materialWrongFolderPage.SetTheme(MakeTheme(true));
            materialWrongFolderPage.SetViewport(860.0f, 560.0f, 1.0f);
            materialWrongFolderPage.PreloadFonts();
            int wrongFolderConfirms = 0;
            materialWrongFolderPage.onConfirm = [&]() { ++wrongFolderConfirms; };
            UiInput wrongFolderIdle;
            wrongFolderIdle.time = 22.3;
            (void)materialWrongFolderPage.Update(wrongFolderIdle);
            const Rect wrongMaterialCard = materialWrongFolderPage.TypeCardRect(2);
            UiInput wrongCardDown;
            wrongCardDown.time = 22.35;
            wrongCardDown.mouseX = wrongMaterialCard.center().x;
            wrongCardDown.mouseY = wrongMaterialCard.center().y;
            wrongCardDown.mouseDown = true;
            wrongCardDown.mousePressed = true;
            (void)materialWrongFolderPage.Update(wrongCardDown);
            UiInput wrongCardUp = wrongCardDown;
            wrongCardUp.time = 22.4;
            wrongCardUp.mouseDown = false;
            wrongCardUp.mousePressed = false;
            wrongCardUp.mouseReleased = true;
            (void)materialWrongFolderPage.Update(wrongCardUp);
            if (materialWrongFolderPage.FolderRowCount() > 0) {
                const Rect wrongRow = materialWrongFolderPage.FolderRowRect(0);
                clickMaterialAdd(materialWrongFolderPage, wrongRow.x + 80.0f,
                                 wrongRow.center().y, 22.5);
            }
            const Rect wrongConfirm = materialWrongFolderPage.ConfirmButtonRect();
            clickMaterialAdd(materialWrongFolderPage, wrongConfirm.center().x,
                             wrongConfirm.center().y, 22.6);
            check(wrongFolderConfirms == 0 && !materialWrongFolderPage.NameError().empty(),
                  "a material target outside Materials is rejected with a clear name error");
        }

        {
            // File -> Add: the second 脚本 card now writes a real C++ component
            // template whose class name comes from the entered file name.
            const std::filesystem::path scriptProject = workRoot / L"script-template-project";
            std::filesystem::create_directories(scriptProject / L"Scripts", ec);
            AddPage scriptTemplatePage(fonts, scriptProject);
            scriptTemplatePage.SetTheme(MakeTheme(true));
            scriptTemplatePage.SetViewport(860.0f, 560.0f, 1.0f);
            scriptTemplatePage.PreloadFonts();
            int scriptConfirms = 0;
            int scriptCreatedCount = 0;
            std::filesystem::path createdScript;
            scriptTemplatePage.onConfirm = [&]() { ++scriptConfirms; };
            scriptTemplatePage.onScriptCreated = [&](const std::filesystem::path& path) {
                ++scriptCreatedCount;
                createdScript = path;
            };
            auto clickScriptPage = [](AddPage& page, float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)page.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)page.Update(up);
            };
            auto typeScriptName = [&](AddPage& page, const std::string& text, double time) {
                const Rect field = page.NameFieldRect();
                clickScriptPage(page, field.right() - 12.0f, field.center().y, time);
                UiInput selectAll;
                selectAll.time = time + 0.1;
                selectAll.ctrl = true;
                selectAll.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_A};
                (void)page.Update(selectAll);
                UiInput typed;
                typed.time = time + 0.2;
                size_t at = 0;
                while (at < text.size()) {
                    typed.chars.push_back(Utf8Decode(text, at));
                }
                (void)page.Update(typed);
            };
            UiInput scriptIdle;
            scriptIdle.time = 23.0;
            (void)scriptTemplatePage.Update(scriptIdle);
            const Rect scriptCard = scriptTemplatePage.TypeCardRect(1);
            clickScriptPage(scriptTemplatePage, scriptCard.center().x, scriptCard.center().y,
                            23.1);
            check(scriptTemplatePage.SelectedType() == 1 &&
                      scriptTemplatePage.FileName() == "新脚本",
                  "selecting the 脚本 card updates the default name");
            for (int i = 0; i < scriptTemplatePage.FolderRowCount(); ++i) {
                if (scriptTemplatePage.FolderRowName(i) == "Scripts") {
                    const Rect row = scriptTemplatePage.FolderRowRect(i);
                    clickScriptPage(scriptTemplatePage, row.x + 80.0f, row.center().y, 23.2);
                    break;
                }
            }
            typeScriptName(scriptTemplatePage, "DemoScript", 23.3);
            check(scriptTemplatePage.SelectedPath() == scriptProject / L"Scripts" &&
                      scriptTemplatePage.FileName() == "DemoScript",
                  "the script card accepts a target folder and a class/file name");
            const Rect scriptConfirm = scriptTemplatePage.ConfirmButtonRect();
            clickScriptPage(scriptTemplatePage, scriptConfirm.center().x,
                            scriptConfirm.center().y, 23.6);
            const std::filesystem::path scriptPath =
                scriptProject / L"Scripts" / L"DemoScript.cpp";
            std::ifstream scriptIn(scriptPath, std::ios::binary);
            const std::string scriptText((std::istreambuf_iterator<char>(scriptIn)),
                                         std::istreambuf_iterator<char>());
            const std::string expectedScriptTemplate =
                "class DemoScript : public IE::Component {\n"
                "public:\n"
                "    void Start() {\n"
                "\n"
                "    }\n"
                "\n"
                "    void Update() {\n"
                "\n"
                "    }\n"
                "\n"
                "    void Destroy() {\n"
                "\n"
                "    }\n"
                "}\n";
            if (!(scriptConfirms == 1 && scriptCreatedCount == 1 &&
                  createdScript == scriptPath &&
                  std::filesystem::is_regular_file(scriptPath, ec) &&
                  scriptText == expectedScriptTemplate)) {
                report << "script template debug: confirms=" << scriptConfirms
                       << " count=" << scriptCreatedCount
                       << " created=" << platform::PathToUtf8(createdScript)
                       << " expected=" << platform::PathToUtf8(scriptPath)
                       << " exists=" << std::filesystem::exists(scriptPath, ec)
                       << " size=" << scriptText.size()
                       << " error=" << scriptTemplatePage.NameError() << "\n";
            }
            check(scriptConfirms == 1 && scriptCreatedCount == 1 &&
                      createdScript == scriptPath &&
                      std::filesystem::is_regular_file(scriptPath, ec) &&
                      scriptText == expectedScriptTemplate,
                  "confirming the 脚本 card creates DemoScript.cpp with the requested class template and reports it");

            AddPage invalidScriptPage(fonts, scriptProject);
            invalidScriptPage.SetTheme(MakeTheme(true));
            invalidScriptPage.SetViewport(860.0f, 560.0f, 1.0f);
            invalidScriptPage.PreloadFonts();
            int invalidScriptConfirms = 0;
            invalidScriptPage.onConfirm = [&]() { ++invalidScriptConfirms; };
            UiInput invalidIdle;
            invalidIdle.time = 23.7;
            (void)invalidScriptPage.Update(invalidIdle);
            const Rect invalidScriptCard = invalidScriptPage.TypeCardRect(1);
            clickScriptPage(invalidScriptPage, invalidScriptCard.center().x,
                            invalidScriptCard.center().y, 23.8);
            typeScriptName(invalidScriptPage, "bad-name", 23.9);
            const Rect invalidScriptConfirm = invalidScriptPage.ConfirmButtonRect();
            clickScriptPage(invalidScriptPage, invalidScriptConfirm.center().x,
                            invalidScriptConfirm.center().y, 24.2);
            check(invalidScriptConfirms == 0 && !invalidScriptPage.NameError().empty() &&
                      !std::filesystem::exists(scriptProject / L"bad-name.cpp", ec),
                  "a script class name that is not a valid C++ identifier is rejected");
        }

        {
            auto writeSceneFile = [](const std::filesystem::path& path) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            };
            const std::filesystem::path sceneA = sceneProject / L"level.iscene";
            const std::filesystem::path sceneB = sceneProject / L"other.iscene";
            const std::filesystem::path sceneC = sceneProject / L"third.iscene";
            writeSceneFile(sceneA);
            writeSceneFile(sceneB);
            writeSceneFile(sceneC);

            EditorWorkspace sceneWs(fonts, sceneProject);
            sceneWs.SetViewport(1280.0f, 800.0f, 1.0f);
            sceneWs.SetTheme(MakeTheme(true));
            const int scenePanel = sceneWs.OpenPanel(PanelType::SceneEditor);
            UiInput sceneSettle;
            sceneSettle.time = 30.0;
            sceneSettle.mouseX = 640.0f;
            sceneSettle.mouseY = 500.0f;
            (void)sceneWs.Update(sceneSettle);
            check(sceneWs.PanelTitleAt(0) == "场景编辑器" &&
                      sceneWs.ScenePath(scenePanel).empty() &&
                      sceneWs.PanelCount() == 1 &&
                      sceneWs.SceneViewRatio(scenePanel) > 0.0f &&
                      sceneWs.SceneViewRatio(scenePanel) < 1.0f,
                  "an unbound scene editor is titled 场景编辑器 and contains an internal properties panel");
            const Rect scenePanelRect = sceneWs.PanelRect(scenePanel);
            const Rect sceneDropTitle = sceneWs.PanelTitleRect(scenePanel);
            check(!sceneWs.DropSceneFileAt(scenePanelRect.center().x, scenePanelRect.center().y,
                                           sceneA) &&
                      sceneWs.ScenePath(scenePanel).empty(),
                  "dropping an .iscene file on the scene viewport does not bind it");
            check(sceneWs.DropSceneFileAt(sceneDropTitle.center().x,
                                          sceneDropTitle.center().y, sceneA) &&
                      sceneWs.ScenePath(scenePanel) == sceneA &&
                      sceneWs.PanelTitleAt(0) == "level.iscene",
                  "dropping an .iscene file on the scene editor title bar binds it");
            check(!sceneWs.DropSceneFileAt(sceneDropTitle.center().x,
                                           sceneDropTitle.center().y,
                                           sceneProject / L"ignore.txt") &&
                      sceneWs.ScenePath(scenePanel) == sceneA,
                  "dropping a non-scene file leaves the binding unchanged");

            auto clickSceneTitle = [&](float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)sceneWs.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)sceneWs.Update(up);
            };
            const Rect sceneTitle = sceneWs.PanelTitleRect(scenePanel);
            int pickerRequestPanel = -1;
            std::filesystem::path pickerRequestInitial;
            sceneWs.onBrowseSceneFile = [&](int panelId, const std::filesystem::path& initial) {
                pickerRequestPanel = panelId;
                pickerRequestInitial = initial;
            };
            clickSceneTitle(sceneTitle.x + 60.0f, sceneTitle.center().y, 30.1);
            clickSceneTitle(sceneTitle.x + 60.0f, sceneTitle.center().y, 30.2);
            check(pickerRequestPanel == scenePanel && pickerRequestInitial == sceneProject &&
                      sceneWs.ScenePath(scenePanel) == sceneA,
                  "double-clicking the scene editor title requests the independent self-drawn scene picker");

            FilePicker scenePicker(fonts);
            scenePicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            scenePicker.SetTheme(MakeTheme(true));
            scenePicker.Open(FilePicker::Mode::SceneFile, sceneProject, sceneProject);
            check(scenePicker.IsOpen() &&
                      scenePicker.CurrentMode() == FilePicker::Mode::SceneFile &&
                      scenePicker.Root() == sceneProject &&
                      scenePicker.PathText() ==
                          intro::platform::PathToUtf8(sceneProject.filename()) &&
                      scenePicker.RowExpanded(0),
                  "the self-drawn scene picker opens its project-root tree");
            int scenePickRow = -1;
            for (int i = 0; i < scenePicker.RowCount(); ++i) {
                if (scenePicker.RowName(i) == "other.iscene") {
                    scenePickRow = i;
                    break;
                }
            }
            check(scenePickRow >= 0, "the self-drawn scene picker lists .iscene files");
            if (scenePickRow >= 0) {
                const Rect pickRowRect = scenePicker.RowRect(scenePickRow);
                UiInput rowDown;
                rowDown.time = 30.3;
                rowDown.mouseX = pickRowRect.center().x;
                rowDown.mouseY = pickRowRect.center().y;
                rowDown.mouseDown = true;
                rowDown.mousePressed = true;
                (void)scenePicker.Update(rowDown);
                UiInput rowUp = rowDown;
                rowUp.time = 30.35;
                rowUp.mouseDown = false;
                rowUp.mouseReleased = true;
                (void)scenePicker.Update(rowUp);
                check(scenePicker.PathText() ==
                          intro::platform::PathToUtf8(sceneProject.filename()) +
                              "\\other.iscene",
                      "selecting a scene file shows its full relative path including the name");
                const Rect confirmRect = scenePicker.ConfirmRect();
                UiInput pickerConfirmDown;
                pickerConfirmDown.time = 30.4;
                pickerConfirmDown.mouseX = confirmRect.center().x;
                pickerConfirmDown.mouseY = confirmRect.center().y;
                pickerConfirmDown.mouseDown = true;
                pickerConfirmDown.mousePressed = true;
                (void)scenePicker.Update(pickerConfirmDown);
                UiInput pickerConfirmUp = pickerConfirmDown;
                pickerConfirmUp.time = 30.45;
                pickerConfirmUp.mouseDown = false;
                pickerConfirmUp.mouseReleased = true;
                const FilePicker::Result pickResult = scenePicker.Update(pickerConfirmUp);
                if (pickResult == FilePicker::Result::Accepted) {
                    sceneWs.BindSceneFile(scenePanel, scenePicker.ResultPath());
                }
            }
            check(sceneWs.ScenePath(scenePanel) == sceneB &&
                      sceneWs.PanelTitleAt(0) == "other.iscene",
                  "confirming the self-drawn scene picker binds the selected scene file");

            const int openedScene = sceneWs.OpenSceneEditor(sceneC);
            check(openedScene != scenePanel && sceneWs.PanelCount() == 2 &&
                      sceneWs.ScenePath(scenePanel) == sceneB &&
                      sceneWs.ScenePath(openedScene) == sceneC &&
                      sceneWs.PanelTitleAt(1) == "third.iscene",
                  "OpenSceneEditor opens a new panel when every scene editor is bound");

            const std::string sceneLayout = sceneWs.SerializeLayout();
            EditorWorkspace sceneRestored(fonts, sceneProject);
            sceneRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            sceneRestored.SetTheme(MakeTheme(true));
            check(sceneRestored.RestoreLayout(sceneLayout) &&
                      sceneRestored.PanelCount() == 2 &&
                      sceneRestored.ScenePath(sceneRestored.PanelIdAt(0)) == sceneB &&
                      sceneRestored.PanelTitleAt(0) == "other.iscene" &&
                      sceneRestored.ScenePath(sceneRestored.PanelIdAt(1)) == sceneC &&
                      sceneRestored.PanelTitleAt(1) == "third.iscene",
                  "the bound scene file survives layout persistence");

            EditorWorkspace freshSceneWs(fonts, sceneProject);
            freshSceneWs.SetViewport(1280.0f, 800.0f, 1.0f);
            freshSceneWs.SetTheme(MakeTheme(true));
            const int unboundPanel = freshSceneWs.OpenPanel(PanelType::SceneEditor);
            const int freshPanel = freshSceneWs.OpenSceneEditor(sceneC);
            check(freshPanel == unboundPanel && freshSceneWs.PanelCount() == 1 &&
                      freshSceneWs.PanelTypeAt(0) == PanelType::SceneEditor &&
                      freshSceneWs.ScenePath(freshPanel) == sceneC &&
                      freshSceneWs.PanelTitleAt(0) == "third.iscene",
                  "OpenSceneEditor reuses an unbound scene editor and binds the scene");

            std::filesystem::remove(sceneC, ec);
            UiInput pruneInput;
            pruneInput.time = 31.0;
            pruneInput.mouseX = 640.0f;
            pruneInput.mouseY = 500.0f;
            (void)freshSceneWs.Update(pruneInput);
            check(freshSceneWs.ScenePath(freshPanel).empty() &&
                      freshSceneWs.PanelTitleAt(0) == "场景编辑器",
                  "deleting the bound scene file unbinds the scene editor");

            EditorWorkspace noSceneWs(fonts, sceneProject);
            noSceneWs.SetViewport(1280.0f, 800.0f, 1.0f);
            noSceneWs.SetTheme(MakeTheme(true));
            const int createdPanel = noSceneWs.OpenSceneEditor(sceneA);
            check(noSceneWs.PanelCount() == 1 &&
                      noSceneWs.ScenePath(createdPanel) == sceneA &&
                      noSceneWs.PanelTitleAt(0) == "level.iscene",
                  "OpenSceneEditor creates a scene editor when none is open");

            // Old saved layouts restore with the built-in properties panel.
            EditorWorkspace legacyLayoutWs(fonts, sceneProject);
            legacyLayoutWs.SetViewport(1280.0f, 800.0f, 1.0f);
            legacyLayoutWs.SetTheme(MakeTheme(true));
            check(legacyLayoutWs.RestoreLayout(
                      "{\"version\":1,\"root\":{\"panel\":\"scene\"},\"active\":0}") &&
                      legacyLayoutWs.PanelCount() == 1 &&
                      legacyLayoutWs.PanelTypeAt(0) == PanelType::SceneEditor &&
                      legacyLayoutWs.SceneViewRatio(legacyLayoutWs.PanelIdAt(0)) > 0.0f &&
                      legacyLayoutWs.SceneViewRatio(legacyLayoutWs.PanelIdAt(0)) < 1.0f,
                  "restoring an old scene layout keeps the built-in properties panel");

            // Dropping an .iscene from the engine explorer onto the title bar
            // of an unbound (empty) scene editor must bind and open that scene.
            RunUnboundSceneTitleDropSelfTest(fonts, sceneProject, sceneA, check);

            // Dragging a scene file from the explorer onto the 3D view opens
            // the append/link menu; its entries are placeholders for now.
            EditorWorkspace dropWs(fonts, sceneProject);
            dropWs.SetViewport(1280.0f, 800.0f, 1.0f);
            dropWs.SetTheme(MakeTheme(true));
            const int dropExplorer = dropWs.OpenPanel(PanelType::FileExplorer);
            const int dropScene = dropWs.OpenSceneEditor(sceneA);
            dropWs.ExpandExplorerPathForPreview(dropExplorer, sceneProject);
            UiInput dropSettle;
            dropSettle.time = 32.0;
            dropSettle.mouseX = 640.0f;
            dropSettle.mouseY = 400.0f;
            (void)dropWs.Update(dropSettle);
            int dropRow = -1;
            for (int i = 0; i < dropWs.ExplorerRowCount(dropExplorer); ++i) {
                if (dropWs.ExplorerRowName(dropExplorer, i) == "level.iscene") {
                    dropRow = i;
                    break;
                }
            }
            const Rect dropRowRect = dropRow >= 0 ? dropWs.ExplorerRowRect(dropExplorer, dropRow)
                                                  : Rect{};
            const Rect dropSceneRect = dropWs.PanelRect(dropScene);
            const Rect dropSceneHeader = dropWs.PanelHeaderRect(dropScene);
            const float dropViewX = dropSceneRect.center().x;
            const float dropViewY =
                dropSceneHeader.bottom() +
                std::max(0.0f, dropSceneRect.bottom() - dropSceneHeader.bottom()) * 0.5f;
            check(dropRow >= 0 && dropRowRect.w > 0.0f, "scene file row exists for drag test");
            if (dropRow >= 0) {
                UiInput down;
                down.time = 32.1;
                down.mouseX = dropRowRect.x + 80.0f;
                down.mouseY = dropRowRect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)dropWs.Update(down);
                UiInput move = down;
                move.time = 32.15;
                move.mousePressed = false;
                move.mouseX = dropViewX;
                move.mouseY = dropViewY;
                (void)dropWs.Update(move);
                const bool dragStarted = dropWs.IsDraggingFiles();
                UiInput up = move;
                up.time = 32.2;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)dropWs.Update(up);
                check(dragStarted && !dropWs.IsDraggingFiles() &&
                          dropWs.ScenePath(dropScene) == sceneA &&
                          dropWs.ActionMenuOpen() &&
                          dropWs.ActionMenuLabelAt(0) == "追加" &&
                          dropWs.ActionMenuLabelAt(1) == "关联" &&
                          dropWs.ActionMenuShortcutAt(0).empty(),
                      "dropping a dragged scene file on the 3D view opens the append/link menu");
                const Rect appendItem = dropWs.ActionMenuItemRect(0);
                UiInput itemDown;
                itemDown.time = 32.25;
                itemDown.mouseX = appendItem.center().x;
                itemDown.mouseY = appendItem.center().y;
                itemDown.mouseDown = true;
                itemDown.mousePressed = true;
                (void)dropWs.Update(itemDown);
                UiInput itemUp = itemDown;
                itemUp.time = 32.3;
                itemUp.mouseDown = false;
                itemUp.mousePressed = false;
                itemUp.mouseReleased = true;
                (void)dropWs.Update(itemUp);
                check(!dropWs.ActionMenuOpen() && dropWs.ScenePath(dropScene) == sceneA,
                      "clicking a scene drop menu item only closes the menu");
            }
        }

        {
            EditorWorkspace viewWs(fonts, sceneProject);
            viewWs.SetViewport(1280.0f, 800.0f, 1.0f);
            viewWs.SetTheme(MakeTheme(true));
            const int viewPanel = viewWs.OpenSceneEditor(sceneProject / L"level.iscene");
            UiInput viewSettle;
            viewSettle.time = 40.0;
            viewSettle.mouseX = 640.0f;
            viewSettle.mouseY = 500.0f;
            (void)viewWs.Update(viewSettle);
            Rect viewRect = viewWs.PanelRect(viewPanel);
            viewRect.w *= viewWs.SceneViewRatio(viewPanel);
            const float viewX = viewRect.x + viewRect.w * 0.5f;
            const float viewY = viewRect.y + 26.0f + (viewRect.h - 26.0f) * 0.5f;
            const float yaw0 = viewWs.SceneViewYaw(viewPanel);
            const float pitch0 = viewWs.SceneViewPitch(viewPanel);
            const float distance0 = viewWs.SceneViewDistance(viewPanel);

            UiInput orbitDown;
            orbitDown.time = 40.1;
            orbitDown.mouseX = viewX;
            orbitDown.mouseY = viewY;
            orbitDown.mouseDownMiddle = true;
            orbitDown.mousePressedMiddle = true;
            (void)viewWs.Update(orbitDown);
            UiInput orbitMove = orbitDown;
            orbitMove.time = 40.15;
            orbitMove.mousePressedMiddle = false;
            orbitMove.mouseX = viewX + 40.0f;
            orbitMove.mouseY = viewY + 20.0f;
            (void)viewWs.Update(orbitMove);
            UiInput orbitUp = orbitMove;
            orbitUp.time = 40.2;
            orbitUp.mouseDownMiddle = false;
            orbitUp.mousePressedMiddle = false;
            orbitUp.mouseReleasedMiddle = true;
            (void)viewWs.Update(orbitUp);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - yaw0) > 0.01f &&
                      viewWs.SceneViewPitch(viewPanel) > pitch0 + 0.01f,
                  "middle mouse drag orbits the scene view in the expected direction");

            // Continuous grab: dragging the middle button out of the 3D view
            // wraps to the opposite edge and keeps the orbit delta continuous.
            {
                const float bodyLeft = viewRect.x;
                const float bodyRight = viewRect.x + viewRect.w;
                const float edgeX = bodyRight - 8.0f;
                const float yawBeforeWrap = viewWs.SceneViewYaw(viewPanel);
                UiInput wrapDown;
                wrapDown.time = 40.21;
                wrapDown.mouseX = edgeX;
                wrapDown.mouseY = viewY;
                wrapDown.mouseDownMiddle = true;
                wrapDown.mousePressedMiddle = true;
                (void)viewWs.Update(wrapDown);
                float warpX = 0.0f;
                float warpY = 0.0f;
                check(!viewWs.ConsumeSceneCursorWarp(&warpX, &warpY),
                      "a viewport press inside the 3D view does not request a cursor warp");
                UiInput wrapOut = wrapDown;
                wrapOut.time = 40.22;
                wrapOut.mousePressedMiddle = false;
                wrapOut.mouseX = bodyRight + 24.0f;
                (void)viewWs.Update(wrapOut);
                const bool warpRequested =
                    viewWs.ConsumeSceneCursorWarp(&warpX, &warpY);
                const float wrappedExpectedX = bodyLeft + 24.0f;
                check(warpRequested && std::fabs(warpX - wrappedExpectedX) < 0.5f &&
                          std::fabs(warpY - viewY) < 0.5f &&
                          std::fabs(viewWs.SceneViewYaw(viewPanel) -
                                    (yawBeforeWrap - 32.0f * 0.008f)) < 0.001f,
                      "middle mouse drag leaving the 3D view wraps to the opposite edge with a continuous orbit delta");
                UiInput wrapContinue = wrapOut;
                wrapContinue.time = 40.23;
                wrapContinue.mouseX = wrappedExpectedX + 10.0f;
                (void)viewWs.Update(wrapContinue);
                check(!viewWs.ConsumeSceneCursorWarp(&warpX, &warpY) &&
                          std::fabs(viewWs.SceneViewYaw(viewPanel) -
                                    (yawBeforeWrap - 42.0f * 0.008f)) < 0.001f,
                      "after wrapping, continued movement inside the 3D view keeps orbiting normally");
                UiInput wrapUp = wrapContinue;
                wrapUp.time = 40.24;
                wrapUp.mouseDownMiddle = false;
                wrapUp.mouseReleasedMiddle = true;
                (void)viewWs.Update(wrapUp);
                UiInput wrapReleasedMove = wrapContinue;
                wrapReleasedMove.time = 40.25;
                wrapReleasedMove.mouseX = bodyRight + 60.0f;
                (void)viewWs.Update(wrapReleasedMove);
                check(!viewWs.ConsumeSceneCursorWarp(&warpX, &warpY),
                      "releasing the mouse button ends 3D viewport cursor wrapping");
            }

            // Vertical orbit is not clamped at the poles: moving up/down keeps
            // lowering/raising the view and wraps a full turn around the center.
            {
                const float savedYaw = viewWs.SceneViewYaw(viewPanel);
                const float savedPitch = viewWs.SceneViewPitch(viewPanel);
                const float savedDistance = viewWs.SceneViewDistance(viewPanel);
                const Vec3 savedTarget = viewWs.SceneViewTarget(viewPanel);
                const Vec3 centerTarget{0.0f, 0.0f, 0.0f};
                viewWs.SetSceneViewForPreview(viewPanel, 0.0f, 0.0f, 10.0f, centerTarget, true);
                const float verticalStartY = viewY - 180.0f;
                UiInput vertDown;
                vertDown.time = 40.26;
                vertDown.mouseX = viewX;
                vertDown.mouseY = verticalStartY;
                vertDown.mouseDownMiddle = true;
                vertDown.mousePressedMiddle = true;
                (void)viewWs.Update(vertDown);
                bool verticalOk = true;
                for (int step = 1; step <= 3; ++step) {
                    UiInput vertMove = vertDown;
                    vertMove.time = 40.26 + 0.01 * step;
                    vertMove.mousePressedMiddle = false;
                    vertMove.mouseY = verticalStartY + 80.0f * step;
                    (void)viewWs.Update(vertMove);
                    verticalOk = verticalOk &&
                                 std::fabs(viewWs.SceneViewPitch(viewPanel) -
                                           0.64f * step) < 0.001f;
                }
                check(verticalOk && viewWs.SceneViewPitch(viewPanel) > kPi * 0.5f &&
                          std::fabs(viewWs.SceneViewYaw(viewPanel)) < 0.0001f &&
                          std::fabs(viewWs.SceneViewDistance(viewPanel) - 10.0f) < 0.0001f &&
                          std::fabs(viewWs.SceneViewTarget(viewPanel).x - centerTarget.x) <
                              0.0001f &&
                          std::fabs(viewWs.SceneViewTarget(viewPanel).y - centerTarget.y) <
                              0.0001f &&
                          std::fabs(viewWs.SceneViewTarget(viewPanel).z - centerTarget.z) <
                              0.0001f,
                      "middle mouse vertical orbit keeps raising the view past the pole while circling the same center");
                UiInput vertContinue = vertDown;
                vertContinue.time = 40.31;
                vertContinue.mousePressedMiddle = false;
                vertContinue.mouseY = verticalStartY + 400.0f;
                (void)viewWs.Update(vertContinue);
                check(std::fabs(viewWs.SceneViewPitch(viewPanel) -
                                 (3.2f - kPi * 2.0f)) < 0.001f,
                      "a full vertical turn wraps continuously around the orbit center");
                UiInput vertUp = vertContinue;
                vertUp.time = 40.32;
                vertUp.mouseDownMiddle = false;
                vertUp.mouseReleasedMiddle = true;
                (void)viewWs.Update(vertUp);
                viewWs.SetSceneViewForPreview(viewPanel, savedYaw, savedPitch, savedDistance,
                                              savedTarget, true);
            }

            const float yawBeforePan = viewWs.SceneViewYaw(viewPanel);
            const Vec3 target0 = viewWs.SceneViewTarget(viewPanel);
            UiInput panDown = orbitDown;
            panDown.time = 40.3;
            panDown.shift = true;
            (void)viewWs.Update(panDown);
            UiInput panMove = panDown;
            panMove.time = 40.35;
            panMove.mousePressedMiddle = false;
            panMove.mouseX = viewX + 40.0f + 30.0f;
            panMove.mouseY = viewY + 20.0f + 15.0f;
            (void)viewWs.Update(panMove);
            UiInput panUp = panMove;
            panUp.time = 40.4;
            panUp.mouseDownMiddle = false;
            panUp.mousePressedMiddle = false;
            panUp.mouseReleasedMiddle = true;
            (void)viewWs.Update(panUp);
            const Vec3 target1 = viewWs.SceneViewTarget(viewPanel);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - yawBeforePan) < 0.0001f &&
                      (std::fabs(target1.x - target0.x) > 0.001f ||
                       std::fabs(target1.y - target0.y) > 0.001f ||
                       std::fabs(target1.z - target0.z) > 0.001f),
                  "Shift + middle mouse drag pans the scene view");

            UiInput wheelInput;
            wheelInput.time = 40.5;
            wheelInput.mouseX = viewX;
            wheelInput.mouseY = viewY;
            wheelInput.scrollY = 1.0f;
            (void)viewWs.Update(wheelInput);
            const float distanceAfterWheel = viewWs.SceneViewDistance(viewPanel);
            check(distanceAfterWheel < distance0, "mouse wheel zooms the scene view");

            double viewTime = 40.6;
            auto settleView = [&](double advance) {
                viewTime += advance;
                UiInput settle;
                settle.time = viewTime;
                settle.mouseX = viewX;
                settle.mouseY = viewY;
                (void)viewWs.Update(settle);
            };
            UiInput topInput;
            topInput.time = viewTime;
            topInput.mouseX = viewX;
            topInput.mouseY = viewY;
            topInput.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(topInput);
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewPitch(viewPanel) - kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewYaw(viewPanel)) < 0.001f,
                  "Numpad 7 switches the scene view to top");
            UiInput frontInput = topInput;
            frontInput.time = viewTime + 0.1;
            frontInput.keys = {GLFW_KEY_KP_1};
            (void)viewWs.Update(frontInput);
            viewTime = frontInput.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f &&
                      std::fabs(viewWs.SceneViewYaw(viewPanel)) < 0.001f,
                  "Numpad 1 switches the scene view to front");
            UiInput rightInput = topInput;
            rightInput.time = viewTime + 0.1;
            rightInput.keys = {GLFW_KEY_KP_3};
            (void)viewWs.Update(rightInput);
            viewTime = rightInput.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - kPi * 0.5f) < 0.001f,
                  "Numpad 3 switches the scene view to right");
            const bool perspectiveBefore = viewWs.SceneViewPerspective(viewPanel);
            UiInput perspInput = topInput;
            perspInput.time = viewTime + 0.1;
            perspInput.keys = {GLFW_KEY_KP_5};
            (void)viewWs.Update(perspInput);
            viewTime = perspInput.time;
            check(viewWs.SceneViewPerspective(viewPanel) != perspectiveBefore,
                  "Numpad 5 toggles perspective and orthographic views");
            UiInput addInput = topInput;
            addInput.time = viewTime + 0.1;
            addInput.keys = {GLFW_KEY_KP_ADD};
            const float distanceBeforeAdd = viewWs.SceneViewDistance(viewPanel);
            (void)viewWs.Update(addInput);
            viewTime = addInput.time;
            check(viewWs.SceneViewDistance(viewPanel) < distanceBeforeAdd,
                  "Numpad + zooms the scene view in");

            UiInput gizmoTopInput = topInput;
            gizmoTopInput.time = viewTime + 0.1;
            gizmoTopInput.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(gizmoTopInput);
            viewTime = gizmoTopInput.time;
            settleView(0.3);
            const Rect gizmoBody{viewRect.x, viewRect.y + 26.0f, viewRect.w,
                                 std::max(0.0f, viewRect.h - 26.0f)};
            const float gizmoRadius =
                std::min(34.0f, std::min(gizmoBody.w, gizmoBody.h) * 0.12f);
            const float gizmoCenterX = gizmoBody.right() - 12.0f - gizmoRadius;
            const float gizmoCenterY = gizmoBody.y + 12.0f + gizmoRadius;
            UiInput gizmoDown;
            gizmoDown.time = viewTime + 0.1;
            gizmoDown.mouseX = gizmoCenterX + gizmoRadius;
            gizmoDown.mouseY = gizmoCenterY;
            gizmoDown.mouseDown = true;
            gizmoDown.mousePressed = true;
            (void)viewWs.Update(gizmoDown);
            UiInput gizmoUp = gizmoDown;
            gizmoUp.time = gizmoDown.time + 0.05;
            gizmoUp.mouseDown = false;
            gizmoUp.mousePressed = false;
            gizmoUp.mouseReleased = true;
            (void)viewWs.Update(gizmoUp);
            viewTime = gizmoUp.time;
            check(viewWs.SceneViewAnimating(viewPanel) &&
                      viewWs.SceneViewYaw(viewPanel) > 0.001f &&
                      viewWs.SceneViewYaw(viewPanel) < kPi * 0.5f - 0.001f,
                  "clicking the X gizmo handle animates the view change");
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f &&
                      !viewWs.SceneViewAnimating(viewPanel),
                  "clicking the X handle of the orientation gizmo ends at the right view");

            UiInput negativeTopInput = topInput;
            negativeTopInput.time = viewTime + 0.1;
            negativeTopInput.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(negativeTopInput);
            viewTime = negativeTopInput.time;
            settleView(0.3);
            UiInput toggleDown = gizmoDown;
            toggleDown.time = viewTime + 0.1;
            toggleDown.mouseX = gizmoCenterX;
            toggleDown.mouseY = gizmoCenterY;
            (void)viewWs.Update(toggleDown);
            UiInput toggleUp = toggleDown;
            toggleUp.time = toggleDown.time + 0.05;
            toggleUp.mouseDown = false;
            toggleUp.mousePressed = false;
            toggleUp.mouseReleased = true;
            (void)viewWs.Update(toggleUp);
            viewTime = toggleUp.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel)) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel) + kPi * 0.5f) < 0.001f,
                  "clicking the facing Z gizmo handle switches from top to bottom view");
            UiInput negativeTopAgain = topInput;
            negativeTopAgain.time = viewTime + 0.1;
            negativeTopAgain.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(negativeTopAgain);
            viewTime = negativeTopAgain.time;
            settleView(0.3);
            UiInput negativeDown = gizmoDown;
            negativeDown.time = viewTime + 0.1;
            negativeDown.mouseX = gizmoCenterX - gizmoRadius;
            negativeDown.mouseY = gizmoCenterY;
            (void)viewWs.Update(negativeDown);
            UiInput negativeUp = negativeDown;
            negativeUp.time = negativeDown.time + 0.05;
            negativeUp.mouseDown = false;
            negativeUp.mousePressed = false;
            negativeUp.mouseReleased = true;
            (void)viewWs.Update(negativeUp);
            viewTime = negativeUp.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) + kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f,
                  "clicking the negative X gizmo handle switches to the left view");
            UiInput leftCenterDown = gizmoDown;
            leftCenterDown.time = viewTime + 0.1;
            leftCenterDown.mouseX = gizmoCenterX;
            leftCenterDown.mouseY = gizmoCenterY;
            (void)viewWs.Update(leftCenterDown);
            UiInput leftCenterUp = leftCenterDown;
            leftCenterUp.time = leftCenterDown.time + 0.05;
            leftCenterUp.mouseDown = false;
            leftCenterUp.mousePressed = false;
            leftCenterUp.mouseReleased = true;
            (void)viewWs.Update(leftCenterUp);
            viewTime = leftCenterUp.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f,
                  "in the left view the facing -X handle wins the hit test and toggles to +X");

            UiInput frontReset = topInput;
            frontReset.time = viewTime + 0.1;
            frontReset.keys = {GLFW_KEY_KP_1};
            (void)viewWs.Update(frontReset);
            viewTime = frontReset.time;
            settleView(0.3);
            const float trackYaw0 = viewWs.SceneViewYaw(viewPanel);
            const float trackPitch0 = viewWs.SceneViewPitch(viewPanel);
            const float trackDistance0 = viewWs.SceneViewDistance(viewPanel);
            UiInput trackpadOrbit;
            trackpadOrbit.time = viewTime + 0.1;
            trackpadOrbit.mouseX = viewX;
            trackpadOrbit.mouseY = viewY;
            trackpadOrbit.scrollX = 0.4f;
            trackpadOrbit.scrollY = -0.3f;
            (void)viewWs.Update(trackpadOrbit);
            viewTime = trackpadOrbit.time;
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - trackYaw0) > 0.001f &&
                      viewWs.SceneViewPitch(viewPanel) < trackPitch0 - 0.001f &&
                      std::fabs(viewWs.SceneViewDistance(viewPanel) - trackDistance0) < 0.0001f,
                  "two-finger trackpad scroll orbits the scene view with the vertical axis matching drag direction");
            const Vec3 trackTarget0 = viewWs.SceneViewTarget(viewPanel);
            UiInput trackpadPan = trackpadOrbit;
            trackpadPan.time = viewTime + 0.1;
            trackpadPan.shift = true;
            (void)viewWs.Update(trackpadPan);
            viewTime = trackpadPan.time;
            const Vec3 trackTarget1 = viewWs.SceneViewTarget(viewPanel);
            check(std::fabs(trackTarget1.x - trackTarget0.x) > 0.0001f ||
                      std::fabs(trackTarget1.y - trackTarget0.y) > 0.0001f,
                  "Shift + two-finger trackpad scroll pans the scene view");
            const float trackDistance1 = viewWs.SceneViewDistance(viewPanel);
            UiInput trackpadZoom = trackpadOrbit;
            trackpadZoom.time = viewTime + 0.1;
            trackpadZoom.ctrl = true;
            trackpadZoom.scrollX = 0.0f;
            trackpadZoom.scrollY = 0.5f;
            (void)viewWs.Update(trackpadZoom);
            viewTime = trackpadZoom.time;
            check(viewWs.SceneViewDistance(viewPanel) < trackDistance1,
                  "Ctrl + two-finger trackpad scroll zooms the scene view");

            // A diagonal touchpad swipe arrives as separate horizontal and
            // vertical scroll messages; the vertical one can be a whole value
            // and must still orbit rather than zoom.
            viewTime += 0.2;
            const float diagonalYaw0 = viewWs.SceneViewYaw(viewPanel);
            const float diagonalPitch0 = viewWs.SceneViewPitch(viewPanel);
            const float diagonalDistance0 = viewWs.SceneViewDistance(viewPanel);
            UiInput diagonalHorizontal;
            diagonalHorizontal.time = viewTime + 0.01;
            diagonalHorizontal.mouseX = viewX;
            diagonalHorizontal.mouseY = viewY;
            diagonalHorizontal.scrollX = 0.5f;
            (void)viewWs.Update(diagonalHorizontal);
            UiInput diagonalVertical = diagonalHorizontal;
            diagonalVertical.time = viewTime + 0.03;
            diagonalVertical.scrollX = 0.0f;
            diagonalVertical.scrollY = 1.0f;
            (void)viewWs.Update(diagonalVertical);
            viewTime = diagonalVertical.time;
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - diagonalYaw0) > 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel) - diagonalPitch0) > 0.001f &&
                      std::fabs(viewWs.SceneViewDistance(viewPanel) - diagonalDistance0) <
                          0.0001f,
                  "a diagonal two-finger touchpad swipe orbits both axes without zooming");

            UiInput wheelStart;
            wheelStart.time = viewTime + 0.1;
            wheelStart.mouseX = viewX;
            wheelStart.mouseY = viewY;
            wheelStart.scrollY = 1.0f;
            const float wheelDistance0 = viewWs.SceneViewDistance(viewPanel);
            (void)viewWs.Update(wheelStart);
            viewTime = wheelStart.time;
            const float wheelDistance1 = viewWs.SceneViewDistance(viewPanel);
            // Each wheel notch now moves 25% closer. Roll until the view is
            // inside the old 0.05 bound; the next notch must still move closer
            // because the soft lower limit slows the approach before 0.01.
            for (int i = 0; i < 60 && viewWs.SceneViewDistance(viewPanel) > 0.05f; ++i) {
                UiInput wheelStep = wheelStart;
                viewTime += 0.1;
                wheelStep.time = viewTime;
                (void)viewWs.Update(wheelStep);
            }
            const float wheelDistanceNear = viewWs.SceneViewDistance(viewPanel);
            UiInput wheelEdge = wheelStart;
            viewTime += 0.1;
            wheelEdge.time = viewTime;
            (void)viewWs.Update(wheelEdge);
            const float wheelDistanceEdge = viewWs.SceneViewDistance(viewPanel);
            check(wheelDistanceNear > kSceneViewMinDistance &&
                      wheelDistanceEdge > kSceneViewMinDistance &&
                      wheelDistanceNear < 0.05f && wheelDistanceEdge < 0.05f &&
                      wheelDistanceEdge < wheelDistanceNear &&
                      (wheelDistanceNear - wheelDistanceEdge) <
                          (wheelDistance0 - wheelDistance1) * 0.5f,
                  "mouse wheel zoom quickly reaches the lowered focus distance (below the old 0.05 limit) and slows down only near the limit instead of stopping abruptly");
            const float rapidYaw0 = viewWs.SceneViewYaw(viewPanel);
            const float rapidPitch0 = viewWs.SceneViewPitch(viewPanel);
            double rapidTime = viewTime;
            for (int i = 0; i < 12; ++i) {
                UiInput rapidWheel = wheelStart;
                rapidTime += 0.01;
                rapidWheel.time = rapidTime;
                (void)viewWs.Update(rapidWheel);
            }
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - rapidYaw0) < 0.0001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel) - rapidPitch0) < 0.0001f,
                  "rapid mouse wheel near the zoom limit keeps zooming instead of orbiting");

            DrawList viewDraw;
            viewWs.Draw(viewDraw);
            bool hasRedAxis = false;
            bool hasGreenAxis = false;
            bool hasBlueGizmo = false;
            bool hasBlenderBackground = false;
            for (const UiVertex& vertex : viewDraw.Vertices()) {
                const uint8_t r = static_cast<uint8_t>(vertex.color & 0xFFu);
                const uint8_t g = static_cast<uint8_t>((vertex.color >> 8) & 0xFFu);
                const uint8_t b = static_cast<uint8_t>((vertex.color >> 16) & 0xFFu);
                if (r > 150 && r > g * 2 && r > b * 2) {
                    hasRedAxis = true;
                }
                if (g > 150 && g > r * 2 && g > b * 2) {
                    hasGreenAxis = true;
                }
                if (b > 150 && b > r * 2 && b > g * 1.4f) {
                    hasBlueGizmo = true;
                }
                if (vertex.color == PackColor(Color{0x3D, 0x3D, 0x3D, 255})) {
                    hasBlenderBackground = true;
                }
            }
            check(hasRedAxis && hasGreenAxis && hasBlueGizmo && hasBlenderBackground,
                  "the scene viewport draws a Blender background, red X / green Y axes and an XYZ gizmo");

            // The perspective grid's faded render distance is fixed in world
            // space and must not follow the wheel zoom.
            RunFixedGridRenderDistanceSelfTest(viewWs, viewPanel, check);
            RunGridDepthOcclusionSelfTest(fonts, workRoot, check);
            RunSceneCameraPreviewSelfTest(fonts, workRoot, check);

            UiInput sceneMenuInput;
            sceneMenuInput.time = viewTime + 0.2;
            sceneMenuInput.mouseX = viewX;
            sceneMenuInput.mouseY = viewY;
            sceneMenuInput.mousePressedRight = true;
            (void)viewWs.Update(sceneMenuInput);
            check(viewWs.ActionMenuOpen() && viewWs.ActionMenuLabelAt(0) == "添加" &&
                      viewWs.ActionMenuLabelAt(1) == "追加" &&
                      viewWs.ActionMenuLabelAt(2) == "关联" &&
                      viewWs.ActionMenuShortcutAt(0).empty() &&
                      viewWs.ActionMenuItemEnabled(0) &&
                      viewWs.ActionMenuItemRect(0).w > 0.0f,
                  "right-clicking the 3D view opens the add/append/link scene menu without a Shift+A hint");
            UiInput sceneMenuEscape = sceneMenuInput;
            sceneMenuEscape.time = sceneMenuInput.time + 0.1;
            sceneMenuEscape.mousePressedRight = false;
            sceneMenuEscape.keys = {GLFW_KEY_ESCAPE};
            (void)viewWs.Update(sceneMenuEscape);
            check(!viewWs.ActionMenuOpen(), "Escape dismisses the scene context menu");

            // Drag the internal divider between the 3D view and properties.
            const Rect panelRect = viewWs.PanelRect(viewPanel);
            const float ratioBefore = viewWs.SceneViewRatio(viewPanel);
            const float dividerX = panelRect.x + panelRect.w * ratioBefore;
            const float dividerY = viewWs.PanelTitleRect(viewPanel).bottom() + 80.0f;
            UiInput splitDown;
            splitDown.time = 44.0;
            splitDown.mouseX = dividerX;
            splitDown.mouseY = dividerY;
            splitDown.mouseDown = true;
            splitDown.mousePressed = true;
            (void)viewWs.Update(splitDown);
            UiInput splitMove = splitDown;
            splitMove.time = 44.05;
            splitMove.mousePressed = false;
            splitMove.mouseX = dividerX - 80.0f;
            (void)viewWs.Update(splitMove);
            UiInput splitUp = splitMove;
            splitUp.time = 44.1;
            splitUp.mouseDown = false;
            splitUp.mouseReleased = true;
            (void)viewWs.Update(splitUp);
            check(viewWs.SceneViewRatio(viewPanel) < ratioBefore - 0.01f &&
                      viewWs.ScenePath(viewPanel) == sceneProject / L"level.iscene",
                  "dragging the internal divider resizes the 3D view and properties panel");
        }

        {
            EditorWorkspace unboundWs(fonts, sceneProject);
            unboundWs.SetViewport(1280.0f, 800.0f, 1.0f);
            unboundWs.SetTheme(MakeTheme(true));
            const int unboundViewPanel = unboundWs.OpenPanel(PanelType::SceneEditor);
            UiInput unboundIdle;
            unboundIdle.time = 42.0;
            unboundIdle.mouseX = 640.0f;
            unboundIdle.mouseY = 500.0f;
            (void)unboundWs.Update(unboundIdle);
            const float unboundPitch = unboundWs.SceneViewPitch(unboundViewPanel);
            UiInput unboundTop = unboundIdle;
            unboundTop.time = 42.1;
            unboundTop.keys = {GLFW_KEY_KP_7};
            (void)unboundWs.Update(unboundTop);
            DrawList unboundDraw;
            unboundWs.Draw(unboundDraw);
            bool unboundHasAxisColor = false;
            bool unboundHasViewportBg = false;
            for (const UiVertex& vertex : unboundDraw.Vertices()) {
                const uint8_t r = static_cast<uint8_t>(vertex.color & 0xFFu);
                const uint8_t g = static_cast<uint8_t>((vertex.color >> 8) & 0xFFu);
                const uint8_t b = static_cast<uint8_t>((vertex.color >> 16) & 0xFFu);
                if ((r > 150 && r > g * 2 && r > b * 2) ||
                    (g > 150 && g > r * 2 && g > b * 2)) {
                    unboundHasAxisColor = true;
                }
                if (vertex.color == PackColor(Color{0x3D, 0x3D, 0x3D, 255})) {
                    unboundHasViewportBg = true;
                }
            }
            check(!unboundHasAxisColor && !unboundHasViewportBg &&
                      std::fabs(unboundWs.SceneViewPitch(unboundViewPanel) - unboundPitch) <
                          0.0001f,
                  "an unbound scene editor keeps the placeholder instead of the 3D viewport");
        }

        {
            // ---------------------------------------------------------------
            // Blender-style fly navigation (Shift+`): pointer look, WASD/QE
            // travel along the facing direction, speed modifiers, confirm and
            // cancel. It only moves the observation camera.
            // ---------------------------------------------------------------
            ShortcutManager flyDefaults;
            KeyBinding parsedFly;
            check(flyDefaults.Display(ShortcutAction::SceneFlyNavigation) == "Shift+`" &&
                      ShortcutActionCategory(ShortcutAction::SceneFlyNavigation) ==
                          ShortcutCategory::Scene &&
                      std::string(ShortcutActionLabel(ShortcutAction::SceneFlyNavigation)) ==
                          "飞行导航" &&
                      ParseKeyBinding("Shift+`", parsedFly) &&
                      parsedFly.key == GLFW_KEY_GRAVE_ACCENT && parsedFly.shift &&
                      !parsedFly.ctrl && !parsedFly.alt,
                  "fly navigation defaults to Shift+` and is a customizable scene shortcut");

            EditorWorkspace flyWs(fonts, sceneProject);
            flyWs.SetViewport(1280.0f, 800.0f, 1.0f);
            flyWs.SetTheme(MakeTheme(true));
            const int flyPanel = flyWs.OpenSceneEditor(sceneProject / L"level.iscene");
            UiInput flyIdle;
            flyIdle.time = 60.0;
            flyIdle.mouseX = 640.0f;
            flyIdle.mouseY = 400.0f;
            (void)flyWs.Update(flyIdle);
            const int flyHistoryBefore = flyWs.SceneHistoryIndex(flyPanel);
            auto flyNear = [](float a, float b, float epsilon = 0.001f) {
                return std::fabs(a - b) < epsilon;
            };
            auto flyNearVec = [&](const Vec3& a, const Vec3& b, float epsilon = 0.001f) {
                return flyNear(a.x, b.x, epsilon) && flyNear(a.y, b.y, epsilon) &&
                       flyNear(a.z, b.z, epsilon);
            };
            auto flyForwardFrom = [](float yaw, float pitch) {
                const float cp = std::cos(pitch);
                return Vec3{-cp * std::sin(yaw), cp * std::cos(yaw), -std::sin(pitch)};
            };
            auto flyRightFrom = [](float yaw) {
                return Vec3{std::cos(yaw), std::sin(yaw), 0.0f};
            };
            auto flyScaled = [](const Vec3& v, float scale) {
                return Vec3{v.x * scale, v.y * scale, v.z * scale};
            };
            auto flyAdded = [](const Vec3& a, const Vec3& b) {
                return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
            };
            auto flySubtracted = [](const Vec3& a, const Vec3& b) {
                return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
            };
            auto flyEyeFrom = [&](float yaw, float pitch, const Vec3& target, float distance) {
                const float cp = std::cos(pitch);
                const Vec3 viewOffset{cp * std::sin(yaw), -cp * std::cos(yaw),
                                      std::sin(pitch)};
                return flyAdded(target, flyScaled(viewOffset, distance));
            };

            UiInput flyStart = flyIdle;
            flyStart.time = 60.1;
            flyStart.shift = true;
            flyStart.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyStart.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyStart);
            const bool flyStarted =
                flyWs.SceneFlyActive() && flyWs.SceneFlyActiveForPanel(flyPanel) &&
                !flyWs.SceneFlyActiveForPanel(flyPanel + 999) &&
                flyWs.ActivePanelId() == flyPanel && flyNear(flyWs.SceneFlySpeed(), 4.0f);
            check(flyStarted, "Shift+` over the 3D view starts fly navigation at the default speed");

            const float flyYaw0 = flyWs.SceneViewYaw(flyPanel);
            const float flyPitch0 = flyWs.SceneViewPitch(flyPanel);
            const float flyDistance0 = flyWs.SceneViewDistance(flyPanel);
            const Vec3 flyTarget0 = flyWs.SceneViewTarget(flyPanel);
            const Vec3 flyEye0 = flyEyeFrom(flyYaw0, flyPitch0, flyTarget0, flyDistance0);

            UiInput flyLook = flyIdle;
            flyLook.time = 60.2;
            flyLook.pointerDeltaX = 100.0f;
            flyLook.pointerDeltaY = 40.0f;
            (void)flyWs.Update(flyLook);
            const float flyYaw1 = flyWs.SceneViewYaw(flyPanel);
            const float flyPitch1 = flyWs.SceneViewPitch(flyPanel);
            const float flyDistance1 = flyWs.SceneViewDistance(flyPanel);
            const Vec3 flyTarget1 = flyWs.SceneViewTarget(flyPanel);
            const Vec3 flyEye1 = flyEyeFrom(flyYaw1, flyPitch1, flyTarget1, flyDistance1);
            check(flyNear(flyYaw1, flyYaw0 - 0.25f) && flyNear(flyPitch1, flyPitch0 + 0.10f) &&
                      flyNear(flyDistance1, flyDistance0) &&
                      flyNearVec(flyEye1, flyEye0) &&
                      !flyNearVec(flyTarget1, flyTarget0, 0.05f) &&
                      flyWs.SceneFlyActive(),
                  "fly navigation mouse look turns right for rightward motion, looks down for downward motion and rotates in place around the eye instead of orbiting a fixed pivot");

            const Vec3 flyForward = flyForwardFrom(flyYaw1, flyPitch1);
            const Vec3 flyRight = flyRightFrom(flyYaw1);
            const Vec3 flyUp{0.0f, 0.0f, 1.0f};
            double flyTime = 60.2;
            struct FlyDirectionCase {
                int key;
                Vec3 direction;
            };
            const FlyDirectionCase flyCases[] = {
                {GLFW_KEY_W, flyForward},   {GLFW_KEY_S, flyScaled(flyForward, -1.0f)},
                {GLFW_KEY_D, flyRight},     {GLFW_KEY_A, flyScaled(flyRight, -1.0f)},
                {GLFW_KEY_E, flyUp},        {GLFW_KEY_Q, flyScaled(flyUp, -1.0f)},
            };
            bool flyAxesOk = true;
            for (const FlyDirectionCase& testCase : flyCases) {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyStep = flyIdle;
                flyTime += 0.1;
                flyStep.time = flyTime;
                flyStep.keysHeld = {testCase.key};
                (void)flyWs.Update(flyStep);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                flyAxesOk = flyAxesOk &&
                            flyNearVec(moved, flyScaled(testCase.direction, 4.0f * 0.1f), 0.0005f);
            }
            check(flyAxesOk && flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw1) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyPitch1) &&
                      flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0),
                  "W/S move along the faced direction, A/D strafe left/right and E/Q rise/descend without changing yaw, pitch or orbit distance");

            {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyDiagonal = flyIdle;
                flyTime += 0.1;
                flyDiagonal.time = flyTime;
                flyDiagonal.keysHeld = {GLFW_KEY_W, GLFW_KEY_D};
                (void)flyWs.Update(flyDiagonal);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                const float invSqrt2 = 0.70710678f;
                const Vec3 expected =
                    flyScaled(flyAdded(flyForward, flyRight), invSqrt2 * 4.0f * 0.1f);
                check(flyNearVec(moved, expected, 0.0005f),
                      "diagonal fly movement is normalized so it is not faster than a single axis");
            }
            {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyBoost = flyIdle;
                flyTime += 0.1;
                flyBoost.time = flyTime;
                flyBoost.shift = true;
                flyBoost.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_W};
                (void)flyWs.Update(flyBoost);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                check(flyNearVec(moved, flyScaled(flyForward, 4.0f * 4.0f * 0.1f), 0.0005f),
                      "holding Shift boosts fly speed");
                const Vec3 beforeSlow = flyWs.SceneViewTarget(flyPanel);
                UiInput flySlow = flyIdle;
                flyTime += 0.1;
                flySlow.time = flyTime;
                flySlow.ctrl = true;
                flySlow.keysHeld = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_W};
                (void)flyWs.Update(flySlow);
                const Vec3 slowMoved = flySubtracted(flyWs.SceneViewTarget(flyPanel), beforeSlow);
                check(flyNearVec(slowMoved, flyScaled(flyForward, 4.0f * 0.2f * 0.1f), 0.0005f),
                      "holding Ctrl slows fly navigation down");
            }
            {
                const Vec3 beforeWheel = flyWs.SceneViewTarget(flyPanel);
                UiInput flyWheel = flyIdle;
                flyTime += 0.1;
                flyWheel.time = flyTime;
                flyWheel.scrollY = 1.0f;
                (void)flyWs.Update(flyWheel);
                const float spedUp = flyWs.SceneFlySpeed();
                const bool wheelOnlyChangedSpeed =
                    flyNear(spedUp, 4.8f) && flyNearVec(flyWs.SceneViewTarget(flyPanel), beforeWheel) &&
                    flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0);
                UiInput flySpeedyMove = flyIdle;
                flyTime += 0.1;
                flySpeedyMove.time = flyTime;
                flySpeedyMove.keysHeld = {GLFW_KEY_W};
                (void)flyWs.Update(flySpeedyMove);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), beforeWheel);
                check(wheelOnlyChangedSpeed &&
                          flyNearVec(moved, flyScaled(flyForward, spedUp * 0.1f), 0.0005f),
                      "the wheel adjusts fly speed instead of zooming, and the new speed drives movement");
            }
            check(!flyWs.SceneDirty(flyPanel) &&
                      flyWs.SceneHistoryIndex(flyPanel) == flyHistoryBefore,
                  "fly navigation only moves the observation camera and never dirties or edits the scene");

            UiInput flyCancel = flyIdle;
            flyTime += 0.1;
            flyCancel.time = flyTime;
            flyCancel.mousePressedRight = true;
            (void)flyWs.Update(flyCancel);
            check(!flyWs.SceneFlyActive() && !flyWs.ActionMenuOpen() &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw0) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyPitch0) &&
                      flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0) &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTarget0) &&
                      flyNear(flyWs.SceneFlySpeed(), 4.0f),
                  "right click cancels fly navigation, restores the original view and does not open the context menu");
            UiInput flyIgnored = flyIdle;
            flyTime += 0.1;
            flyIgnored.time = flyTime;
            flyIgnored.pointerDeltaX = 150.0f;
            flyIgnored.keysHeld = {GLFW_KEY_W};
            (void)flyWs.Update(flyIgnored);
            check(flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw0) &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTarget0),
                  "after fly navigation ends, pointer deltas and old movement keys no longer steer the camera");

            // Re-enter, fly with the keyboard, then confirm with the left mouse
            // button: the new view stays and the click is not a viewport pick.
            UiInput flyAgain = flyIdle;
            flyTime += 0.1;
            flyAgain.time = flyTime;
            flyAgain.shift = true;
            flyAgain.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyAgain.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyAgain);
            const bool flyAgainActive = flyWs.SceneFlyActive();
            const float flyNewYaw = flyWs.SceneViewYaw(flyPanel);
            const float flyNewPitch = flyWs.SceneViewPitch(flyPanel);
            const Vec3 flyNewForward = flyForwardFrom(flyNewYaw, flyNewPitch);
            UiInput flyTravel = flyIdle;
            flyTime += 0.1;
            flyTravel.time = flyTime;
            flyTravel.keysHeld = {GLFW_KEY_W};
            (void)flyWs.Update(flyTravel);
            const Vec3 flyTravelledTo = flyWs.SceneViewTarget(flyPanel);
            const bool flyTravelOk =
                flyNearVec(flySubtracted(flyTravelledTo, flyTarget0),
                           flyScaled(flyNewForward, 4.0f * 0.1f), 0.0005f);
            UiInput flyConfirm = flyIdle;
            flyTime += 0.1;
            flyConfirm.time = flyTime;
            flyConfirm.mouseDown = true;
            flyConfirm.mousePressed = true;
            (void)flyWs.Update(flyConfirm);
            check(flyAgainActive && flyTravelOk && !flyWs.SceneFlyActive() &&
                      !flyWs.SceneMarqueeActive() && !flyWs.ActionMenuOpen() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo) &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyNewYaw) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyNewPitch),
                  "left click confirms fly navigation, keeps the new view and does not start a viewport selection");

            // Re-enter and cancel with Escape, then confirm by pressing the
            // shortcut again after releasing it; auto-repeat must not exit.
            UiInput flyThird = flyIdle;
            flyTime += 0.1;
            flyThird.time = flyTime;
            flyThird.shift = true;
            flyThird.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyThird.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyThird);
            UiInput flyRepeat = flyThird;
            flyTime += 0.1;
            flyRepeat.time = flyTime;
            (void)flyWs.Update(flyRepeat);
            const bool flyStillActiveOnRepeat = flyWs.SceneFlyActive();
            UiInput flyEscape = flyIdle;
            flyTime += 0.1;
            flyEscape.time = flyTime;
            flyEscape.keys = {GLFW_KEY_ESCAPE};
            (void)flyWs.Update(flyEscape);
            check(flyStillActiveOnRepeat && !flyWs.SceneFlyActive() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo) &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyNewYaw),
                  "holding the fly shortcut down auto-repeats without exiting, and Escape cancels back to the confirmed view");
