// View panel shortcuts (F1..F5), Alt+F5 运行服务器, configurable code editor
// shortcuts, and file activation on explorer double-click.
    if (fontOk) {
        // ---- Default bindings and 个性设置 → 快捷键 coverage ----
        {
            ShortcutManager panelShortcuts;
            check(panelShortcuts.Display(ShortcutAction::ViewExplorer) == "F1" &&
                      panelShortcuts.Display(ShortcutAction::ViewCode) == "F2" &&
                      panelShortcuts.Display(ShortcutAction::ViewScene) == "F3" &&
                      panelShortcuts.Display(ShortcutAction::ViewMaterial) == "F4" &&
                      panelShortcuts.Display(ShortcutAction::ViewTerminal) == "F5" &&
                      panelShortcuts.Display(ShortcutAction::RunServer) == "Alt+F5",
                  "view panels default to F1..F5 and 运行服务器 defaults to Alt+F5");
            check(panelShortcuts.Display(ShortcutAction::CodeFind) == "Ctrl+F" &&
                      panelShortcuts.Display(ShortcutAction::CodeReplace) == "Ctrl+H" &&
                      panelShortcuts.Display(ShortcutAction::CodeGotoLine) == "Ctrl+G" &&
                      panelShortcuts.Display(ShortcutAction::CodeToggleComment) == "Ctrl+/" &&
                      panelShortcuts.Display(ShortcutAction::CodeCompletion) == "Ctrl+Space" &&
                      panelShortcuts.Display(ShortcutAction::CodeFindNext) == "F3" &&
                      panelShortcuts.Display(ShortcutAction::CodeCloseTab) == "Ctrl+W" &&
                      panelShortcuts.Display(ShortcutAction::CodeNextTab) == "Ctrl+Tab" &&
                      panelShortcuts.Display(ShortcutAction::CodePrevTab) == "Ctrl+Shift+Tab",
                  "previously hardcoded code editor commands have configurable defaults");
            check(ShortcutActionCategory(ShortcutAction::ViewExplorer) ==
                      ShortcutCategory::View &&
                      ShortcutActionCategory(ShortcutAction::RunServer) ==
                          ShortcutCategory::Editor &&
                      std::string(ShortcutCategoryLabel(ShortcutCategory::View)) == "视图" &&
                      std::string(ShortcutActionId(ShortcutAction::ViewTerminal)) ==
                          "view.terminal" &&
                      std::string(ShortcutActionLabel(ShortcutAction::RunServer)) ==
                          "运行服务器" &&
                      !ShortcutCategoriesConflict(ShortcutCategory::View,
                                                  ShortcutCategory::Explorer),
                  "view shortcuts get their own settings category and do not shadow explorer keys");

            ShortcutManager settingsShortcuts;
            SettingsPage settings(fonts, settingsShortcuts);
            settings.SetViewport(760.0f, 520.0f, 1.0f);
            settings.SetTheme(MakeTheme(true));
            settings.SetTab(SettingsPage::Tab::Shortcuts);
            UiInput settingsIdle;
            settingsIdle.time = 1.0;
            settingsIdle.mouseX = 380.0f;
            settingsIdle.mouseY = 260.0f;
            (void)settings.Update(settingsIdle);
            check(settings.ShortcutBindingRect(ShortcutAction::ViewExplorer).w > 1.0f &&
                      settings.ShortcutBindingRect(ShortcutAction::ViewTerminal).w > 1.0f &&
                      settings.ShortcutBindingRect(ShortcutAction::RunServer).w > 1.0f &&
                      settings.ShortcutBindingRect(ShortcutAction::CodeFind).w > 1.0f &&
                      settings.ShortcutText(ShortcutAction::RunServer) == "Alt+F5",
                  "个性设置 shortcut list exposes the new view, run-server and code bindings");
        }

        // ---- F1..F5 open the corresponding 视图 panels ----
        {
            const std::filesystem::path shortcutProject = workRoot / L"view-shortcut-project";
            std::filesystem::create_directories(shortcutProject, ec);
            {
                std::ofstream metadata(shortcutProject / L"project.intro",
                                       std::ios::binary | std::ios::trunc);
                metadata << "{}\n";
            }
            EditorPage shortcutPage(fonts);
            shortcutPage.SetViewport(1280.0f, 800.0f, 1.0f);
            shortcutPage.SetTheme(MakeTheme(false));
            shortcutPage.SetProjectRoot(shortcutProject);
            auto& ws = shortcutPage.Workspace();
            auto pressKey = [&](int key, double time, bool ctrl = false, bool alt = false) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                input.ctrl = ctrl;
                input.alt = alt;
                input.keys = {key};
                (void)shortcutPage.Update(input);
            };
            const PanelType expectedTypes[5] = {
                PanelType::FileExplorer, PanelType::CodeEditor, PanelType::SceneEditor,
                PanelType::MaterialGraph, PanelType::Terminal,
            };
            for (int i = 0; i < 5; ++i) {
                pressKey(GLFW_KEY_F1 + i, 10.0 + static_cast<double>(i));
                check(ws.PanelCount() == i + 1 &&
                          ws.PanelTypeAt(i) == expectedTypes[i],
                      "F1..F5 open 文件资源管理器 / 代码编辑器 / 场景编辑器 / 材质编辑器 / 终端");
            }
            check(shortcutPage.ShortcutText(ShortcutAction::RunServer) == "Alt+F5",
                  "运行服务器 menu command displays its Alt+F5 shortcut");

            // Customising the view binding takes effect immediately.
            ShortcutManager& manager = shortcutPage.Shortcuts();
            KeyBinding custom;
            custom.key = GLFW_KEY_E;
            custom.ctrl = true;
            custom.alt = true;
            manager.SetBinding(ShortcutAction::ViewExplorer, custom);
            const int countBefore = ws.PanelCount();
            pressKey(GLFW_KEY_F1, 20.0);
            const bool ignoredOldBinding = ws.PanelCount() == countBefore;
            pressKey(GLFW_KEY_E, 20.2, true, true);
            check(ignoredOldBinding && ws.PanelCount() == countBefore + 1 &&
                      ws.PanelTypeAt(ws.PanelCount() - 1) == PanelType::FileExplorer,
                  "view panel shortcuts follow custom bindings from 个性设置");
        }

        // ---- Alt+F5 invokes 运行 -> 运行服务器 ----
        {
            const std::filesystem::path altProject = workRoot / L"alt-f5-project";
            std::filesystem::create_directories(altProject / L"build" / L"server" / L"win64",
                                                ec);
            {
                std::ofstream metadata(altProject / L"project.intro",
                                       std::ios::binary | std::ios::trunc);
                metadata << "{\"name\":\"AltF5\"}\n";
            }
            const std::filesystem::path serverDir =
                altProject / L"build" / L"server" / L"win64";
            auto writeStub = [](const std::filesystem::path& path) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << "not a real executable\n";
            };
            writeStub(serverDir / L"AltF5.exe");
            writeStub(serverDir / kPackageMarkerFileName);
            writeStub(serverDir / L"project.intro");

            EditorPage altPage(fonts);
            altPage.SetViewport(1280.0f, 800.0f, 1.0f);
            altPage.SetTheme(MakeTheme(false));
            altPage.SetProjectRoot(altProject);
            UiInput idle;
            idle.time = 30.0;
            idle.mouseX = 640.0f;
            idle.mouseY = 400.0f;
            (void)altPage.Update(idle);
            altPage.OpenMenuForPreview(2);
            check(!altPage.MenuItemRect(2, 2).empty() && !altPage.MenuItemRect(2, 3).empty(),
                  "渲染 and 运行服务器 appear in the 运行 menu when the server package exists");
            altPage.CloseTransientForPreview();

            UiInput altF5;
            altF5.time = 30.2;
            altF5.mouseX = 640.0f;
            altF5.mouseY = 400.0f;
            altF5.alt = true;
            altF5.keys = {GLFW_KEY_F5};
            (void)altPage.Update(altF5);
            bool runServerTriggered = false;
            for (const std::string& line : altPage.Workspace().ScriptDebugLogLines()) {
                if (line.find("无法启动打包后的服务器程序") != std::string::npos) {
                    runServerTriggered = true;
                }
            }
            check(runServerTriggered,
                  "Alt+F5 invokes 运行服务器 (launching the packaged server)");
        }

        // ---- Double-click activation in the file explorer ----
        {
            const std::filesystem::path openRoot = workRoot / L"explorer-activate";
            std::filesystem::create_directories(openRoot / L"Assets" / L"Scenes", ec);
            std::filesystem::create_directories(openRoot / L"Assets" / L"Materials", ec);
            {
                std::ofstream metadata(openRoot / L"project.intro",
                                       std::ios::binary | std::ios::trunc);
                metadata << "{\"name\":\"ExplorerActivate\"}\n";
                std::ofstream cpp(openRoot / L"demo.cpp", std::ios::binary | std::ios::trunc);
                cpp << "int demo = 1;\n";
                std::ofstream cpp2(openRoot / L"extra.cpp", std::ios::binary | std::ios::trunc);
                cpp2 << "int extra = 2;\n";
                std::ofstream exe(openRoot / L"tool.exe", std::ios::binary | std::ios::trunc);
                exe << "stub\n";
                SceneDocument scene;
                (void)scene.AddCameraObject(scene.RootCollection());
                (void)scene.SaveToFile(openRoot / L"Assets" / L"Scenes" / L"Level.iscene");
                std::ofstream material(
                    openRoot / L"Assets" / L"Materials" / L"brushed.imaterial",
                    std::ios::binary | std::ios::trunc);
                const std::string graph = material::SerializeGraph(material::MakeDefaultGraph());
                material.write(graph.data(), static_cast<std::streamsize>(graph.size()));
            }
            EditorWorkspace ws(fonts, openRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int explorerId = ws.OpenPanel(PanelType::FileExplorer);
            double now = 40.0;
            UiInput idle;
            idle.time = now;
            idle.mouseX = 4.0f;
            idle.mouseY = 4.0f;
            (void)ws.Update(idle);
            (void)ws.ExpandExplorerPathForPreview(explorerId, openRoot / L"Assets");
            (void)ws.ExpandExplorerPathForPreview(explorerId, openRoot / L"Assets" / L"Scenes");
            (void)ws.ExpandExplorerPathForPreview(explorerId, openRoot / L"Assets" / L"Materials");
            (void)ws.Update(idle);
            auto findRow = [&](const std::string& name) {
                for (int i = 0; i < ws.ExplorerRowCount(explorerId); ++i) {
                    if (ws.ExplorerRowName(explorerId, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto doubleClickRow = [&](int row) {
                if (row < 0) {
                    return;
                }
                const Rect rect = ws.ExplorerRowRect(explorerId, row);
                for (int click = 0; click < 2; ++click) {
                    UiInput down;
                    down.time = now += 0.05;
                    down.mouseX = rect.center().x;
                    down.mouseY = rect.center().y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)ws.Update(down);
                    UiInput up = down;
                    up.time = now += 0.05;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)ws.Update(up);
                }
            };
            auto findPanel = [&](PanelType type) {
                for (int i = 0; i < ws.PanelCount(); ++i) {
                    if (ws.PanelTypeAt(i) == type) {
                        return ws.PanelIdAt(i);
                    }
                }
                return -1;
            };

            // Other files -> create a code editor + tab.
            doubleClickRow(findRow("demo.cpp"));
            const int codeId = findPanel(PanelType::CodeEditor);
            check(codeId >= 0 && ws.CodePanel(codeId) &&
                      ws.CodePanel(codeId)->TabCount() == 1 &&
                      ws.CodePanel(codeId)->TabTitle(0) == "demo.cpp",
                  "double-clicking a regular file creates a code editor and opens the file");

            // .imaterial -> open and bind the singleton material editor.
            doubleClickRow(findRow("brushed.imaterial"));
            const int materialId = findPanel(PanelType::MaterialGraph);
            std::string materialTitle;
            for (int i = 0; i < ws.PanelCount(); ++i) {
                if (ws.PanelIdAt(i) == materialId) {
                    materialTitle = ws.PanelTitleAt(i);
                }
            }
            check(materialId >= 0 && ws.MaterialPanel(materialId) &&
                      materialTitle == "brushed.imaterial" &&
                      ws.CodePanel(codeId)->TabCount() == 1,
                  "double-clicking an .imaterial binds the material editor without adding a code tab");

            // .iscene -> create a new scene editor bound to that scene.
            doubleClickRow(findRow("Level.iscene"));
            const int sceneId = findPanel(PanelType::SceneEditor);
            check(sceneId >= 0 && ws.ScenePath(sceneId) == openRoot / L"Assets" / L"Scenes" /
                                                               L"Level.iscene",
                  "double-clicking an .iscene creates a scene editor bound to that scene");

            // .exe -> launch directly (hooked in tests so no window pops up).
            std::filesystem::path launchedExe;
            ws.launchExecutableHandler = [&](const std::filesystem::path& path) {
                launchedExe = path;
                return true;
            };
            doubleClickRow(findRow("tool.exe"));
            check(launchedExe == openRoot / L"tool.exe",
                  "double-clicking an .exe launches that executable directly");

            // Another regular file -> a new tab in the existing code editor.
            doubleClickRow(findRow("extra.cpp"));
            check(ws.CodePanel(codeId) && ws.CodePanel(codeId)->TabCount() == 2 &&
                      ws.CodePanel(codeId)->TabTitle(1) == "extra.cpp" &&
                      findPanel(PanelType::CodeEditor) == codeId,
                  "double-clicking another file opens a new tab in the existing code editor");
        }
    }
