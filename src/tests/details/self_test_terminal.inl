// Embedded terminal panel (hidden ConPTY cmd + VT emulator), 运行 -> 运行服务器
// menu visibility, and multi-instance player runs.
    if (fontOk) {
        const std::filesystem::path terminalProject = workRoot / L"terminal-project";
        std::filesystem::create_directories(terminalProject / L"src", ec);
        {
            std::ofstream metadata(terminalProject / L"project.intro",
                                   std::ios::binary | std::ios::trunc);
            metadata << "{\"name\":\"TerminalCheck\"}\n";
        }

        // Pure VT emulator checks (no child process).
        {
            Terminal emulator(fonts);
            emulator.FeedForPreview("hello \x1b[31mred\x1b[0m\r\nsecond line\r\n\xe4\xb8\xad\xe6\x96\x87");
            const std::string screen = emulator.ScreenText();
            check(screen.find("hello red") != std::string::npos &&
                      screen.find("second line") != std::string::npos &&
                      screen.find("\xe4\xb8\xad\xe6\x96\x87") != std::string::npos,
                  "the terminal emulator parses SGR colours, line breaks and wide CJK text");
        }

        EditorPage terminalPage(fonts, workRoot / L"terminal-settings.json");
        terminalPage.SetViewport(1280.0f, 800.0f, 1.0f);
        terminalPage.SetTheme(MakeTheme(false));
        terminalPage.SetProjectRoot(terminalProject);
        auto& terminalWs = terminalPage.Workspace();
        auto clickTerminalUi = [](EditorPage& target, float x, float y, double time) {
            UiInput down;
            down.time = time;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)target.Update(down);

            UiInput up;
            up.time = time + 0.05;
            up.mouseX = x;
            up.mouseY = y;
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };
        UiInput terminalIdle;
        terminalIdle.time = 399.0;
        terminalIdle.mouseX = 640.0f;
        terminalIdle.mouseY = 400.0f;
        (void)terminalPage.Update(terminalIdle);

        // 视图 -> 终端 (item 4, after scene editor and material editor).
        const Rect viewTitle = terminalPage.MenuTitleRect(4);
        clickTerminalUi(terminalPage, viewTitle.center().x, viewTitle.center().y, 400.0);
        const Rect terminalItem = terminalPage.MenuItemRect(4, 4);
        check(!terminalItem.empty(), "视图 menu lists 终端 below the material editor");
        clickTerminalUi(terminalPage, terminalItem.center().x, terminalItem.center().y, 400.1);
        const int terminalId = terminalWs.PanelCount() == 1 ? terminalWs.PanelIdAt(0) : -1;
        Terminal* terminal = terminalWs.TerminalPanel(terminalId);
        check(terminalId >= 0 && terminal != nullptr &&
                  terminalWs.PanelTypeAt(0) == PanelType::Terminal &&
                  terminalWs.PanelTitleAt(0) == "终端",
              "view->terminal opens an embedded 终端 panel at the editor level");
        const std::filesystem::path expectedCwd =
            std::filesystem::weakly_canonical(terminalProject, ec);
        const std::filesystem::path actualCwd =
            terminal ? std::filesystem::weakly_canonical(terminal->WorkingDirectory(), ec)
                     : std::filesystem::path();
        check(terminal && terminal->Started() && terminal->Running() &&
                  actualCwd == expectedCwd && terminal->LastError().empty(),
              "the terminal panel starts a hidden cmd session whose cwd is the project root");

        // The panel is drawn by the engine's own 2D draw list.
        {
            DrawList terminalDraw;
            terminalPage.Draw(terminalDraw);
            check(!terminalDraw.Vertices().empty(),
                  "the terminal panel renders through the engine draw list");
        }

        // Typing into the focused terminal reaches the real hidden cmd.exe.
        const std::filesystem::path probeFile = terminalProject / L"terminal_probe.txt";
        std::error_code probeEc;
        std::filesystem::remove(probeFile, probeEc);
        const std::string command = "echo hello>terminal_probe.txt";
        UiInput typeCommand;
        typeCommand.time = 401.0;
        typeCommand.mouseX = 640.0f;
        typeCommand.mouseY = 400.0f;
        for (unsigned char ch : command) {
            typeCommand.chars.push_back(ch);
        }
        (void)terminalPage.Update(typeCommand);
        UiInput pressEnter;
        pressEnter.time = 401.1;
        pressEnter.mouseX = 640.0f;
        pressEnter.mouseY = 400.0f;
        pressEnter.keys = {GLFW_KEY_ENTER};
        (void)terminalPage.Update(pressEnter);
        bool probeWritten = false;
        std::string probeText;
        for (int i = 0; i < 200 && !probeWritten; ++i) {
            terminalIdle.time += 0.05;
            (void)terminalPage.Update(terminalIdle);
            std::ifstream probe(probeFile, std::ios::binary);
            if (probe) {
                std::getline(probe, probeText);
                probeWritten = probeText.find("hello") != std::string::npos;
            }
            if (!probeWritten) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
        }
        check(probeWritten,
              "typed commands are forwarded to the hidden cmd.exe running in the project root");

        // VS Code-style right-hand tab list: add a second terminal, switch
        // between sessions, type into the new session and close a tab.
        check(terminalWs.TerminalTabCount(terminalId) == 1 &&
                  terminalWs.ActiveTerminalTab(terminalId) == 0,
              "a new terminal panel starts with one cmd tab");
        const Rect tabsRect = terminalWs.TerminalTabsRect(terminalId);
        const Rect addRect = terminalWs.TerminalAddButtonRect(terminalId);
        const Rect firstTabRect = terminalWs.TerminalTabRect(terminalId, 0);
        const Rect firstCloseRect = terminalWs.TerminalTabCloseRect(terminalId, 0);
        check(tabsRect.w > 60.0f &&
                  tabsRect.right() <= terminalWs.PanelRect(terminalId).right() + 0.5f &&
                  !firstTabRect.empty() && firstTabRect.right() <= tabsRect.right() &&
                  !addRect.empty() && addRect.y >= firstTabRect.bottom() &&
                  firstCloseRect.x > firstTabRect.x &&
                  firstCloseRect.right() <= firstTabRect.right(),
              "the terminal panel reserves a right-hand tab strip with tab and add rows");
        clickTerminalUi(terminalPage, addRect.center().x, addRect.center().y, 402.0);
        Terminal* firstTerminal = terminalWs.TerminalTab(terminalId, 0);
        Terminal* secondTerminal = terminalWs.TerminalTab(terminalId, 1);
        check(terminalWs.TerminalTabCount(terminalId) == 2 &&
                  terminalWs.ActiveTerminalTab(terminalId) == 1 &&
                  firstTerminal != nullptr && secondTerminal != nullptr &&
                  firstTerminal != secondTerminal && secondTerminal->Running() &&
                  std::filesystem::weakly_canonical(secondTerminal->WorkingDirectory(), ec) ==
                      expectedCwd,
              "新建终端 adds a second hidden cmd session tab and activates it");

        const std::filesystem::path probeFile2 = terminalProject / L"terminal_probe2.txt";
        std::filesystem::remove(probeFile2, probeEc);
        const std::string command2 = "echo second>terminal_probe2.txt";
        UiInput typeSecond;
        typeSecond.time = 402.2;
        typeSecond.mouseX = 640.0f;
        typeSecond.mouseY = 400.0f;
        for (unsigned char ch : command2) {
            typeSecond.chars.push_back(ch);
        }
        (void)terminalPage.Update(typeSecond);
        UiInput pressEnterSecond;
        pressEnterSecond.time = 402.3;
        pressEnterSecond.mouseX = 640.0f;
        pressEnterSecond.mouseY = 400.0f;
        pressEnterSecond.keys = {GLFW_KEY_ENTER};
        (void)terminalPage.Update(pressEnterSecond);
        bool probe2Written = false;
        for (int i = 0; i < 200 && !probe2Written; ++i) {
            terminalIdle.time += 0.05;
            (void)terminalPage.Update(terminalIdle);
            std::ifstream probe(probeFile2, std::ios::binary);
            if (probe) {
                std::string line;
                std::getline(probe, line);
                probe2Written = line.find("second") != std::string::npos;
            }
            if (!probe2Written) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
        }
        check(probe2Written,
              "typing after adding a tab reaches the newly created hidden cmd session");

        const Rect tab0 = terminalWs.TerminalTabRect(terminalId, 0);
        const Rect tab1 = terminalWs.TerminalTabRect(terminalId, 1);
        clickTerminalUi(terminalPage, tab0.center().x, tab0.center().y, 403.0);
        check(terminalWs.ActiveTerminalTab(terminalId) == 0 &&
                  terminalWs.TerminalPanel(terminalId) == firstTerminal &&
                  !tab1.empty() && tab1.y >= tab0.bottom(),
              "clicking a tab switches the active terminal session");

        // Layout persistence round-trips the terminal panel and its tabs.
        const std::string terminalLayout = terminalWs.SerializeLayout();
        check(terminalLayout.find("terminal") != std::string::npos &&
                  terminalLayout.find("\"terminals\":2") != std::string::npos &&
                  terminalLayout.find("\"activeTerminal\":0") != std::string::npos,
              "layout serialization records the terminal panel, tab count and active tab");

        // Clicking the close cross removes that tab while the panel stays.
        const Rect secondClose = terminalWs.TerminalTabCloseRect(terminalId, 1);
        clickTerminalUi(terminalPage, secondClose.center().x, secondClose.center().y, 403.2);
        check(terminalWs.TerminalTabCount(terminalId) == 1 &&
                  terminalWs.ActiveTerminalTab(terminalId) == 0 &&
                  terminalWs.PanelCount() == 1 &&
                  terminalWs.TerminalPanel(terminalId) == firstTerminal,
              "clicking a tab's close cross removes that terminal tab");

        {
            EditorWorkspace restored(fonts, terminalProject);
            restored.SetViewport(1280.0f, 800.0f, 1.0f);
            restored.SetTheme(MakeTheme(false));
            const bool restoredOk = restored.RestoreLayout(terminalLayout);
            const int restoredPanel = restored.PanelCount() > 0 ? restored.PanelIdAt(0) : -1;
            check(restoredOk && restored.PanelCount() == 1 &&
                      restored.PanelTypeAt(0) == PanelType::Terminal &&
                      restored.TerminalTabCount(restoredPanel) == 2 &&
                      restored.ActiveTerminalTab(restoredPanel) == 0 &&
                      restored.TerminalTab(restoredPanel, 0) != nullptr &&
                      restored.TerminalTab(restoredPanel, 1) != nullptr &&
                      restored.TerminalTab(restoredPanel, 0) !=
                          restored.TerminalTab(restoredPanel, 1),
                  "restoring a layout recreates the terminal panel with both cmd sessions");
            const bool closedSecond = restored.CloseTerminalTab(restoredPanel, 1);
            const bool keptOpen = restored.PanelCount() == 1 &&
                                  restored.TerminalTabCount(restoredPanel) == 1 &&
                                  restored.TerminalTab(restoredPanel, 0) != nullptr;
            const bool closedLast = restored.CloseTerminalTab(restoredPanel, 0);
            check(closedSecond && keptOpen && closedLast && restored.PanelCount() == 0,
                  "closing terminal tabs keeps the panel until the last tab closes it");
        }

        // 运行 -> 运行服务器 appears only after a server package exists.
        const std::filesystem::path serverDir =
            terminalProject / L"build" / L"win64" / L"server";
        std::filesystem::create_directories(serverDir, ec);
        auto writeStub = [](const std::filesystem::path& path) {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << "stub\n";
        };
        writeStub(serverDir / L"TerminalCheck.exe");
        writeStub(serverDir / kPackageMarkerFileName);
        writeStub(serverDir / L"project.intro");
        check(HasPackagedServerOutput(terminalProject) &&
                  terminalWs.HasPackagedServerPackage(),
              "build\\win64\\server with the packaged marker is detected as a server package");
        std::string missingServerError;
        check(!RunPackagedServerOutput(workRoot / L"no-server-project", &missingServerError) &&
                  missingServerError == "尚未打包服务器版本",
              "运行服务器 refuses to launch when no server package exists");

        EditorPage serverPage(fonts, workRoot / L"server-settings.json");
        serverPage.SetViewport(1280.0f, 800.0f, 1.0f);
        serverPage.SetTheme(MakeTheme(false));
        serverPage.SetProjectRoot(terminalProject);
        UiInput serverIdle;
        serverIdle.time = 420.0;
        serverIdle.mouseX = 640.0f;
        serverIdle.mouseY = 400.0f;
        (void)serverPage.Update(serverIdle);
        const Rect serverRunTitle = serverPage.MenuTitleRect(2);
        clickTerminalUi(serverPage, serverRunTitle.center().x, serverRunTitle.center().y, 420.1);
        const Rect compileItem = serverPage.MenuItemRect(2, 0);
        const Rect runItem = serverPage.MenuItemRect(2, 1);
        const Rect runServerItem = serverPage.MenuItemRect(2, 2);
        check(!compileItem.empty() && !runItem.empty() && !runServerItem.empty() &&
                  runServerItem.y > runItem.y,
              "运行 menu shows 运行服务器 below 运行 once a server package has been built");
        check(serverPage.MenuItemRect(2, 3).empty(),
              "运行 menu has no extra items after 运行服务器");
    }
