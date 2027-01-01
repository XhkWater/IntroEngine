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

        // Layout persistence round-trips the terminal panel.
        const std::string terminalLayout = terminalWs.SerializeLayout();
        check(terminalLayout.find("terminal") != std::string::npos,
              "layout serialization records the terminal panel");
        {
            EditorWorkspace restored(fonts, terminalProject);
            restored.SetViewport(1280.0f, 800.0f, 1.0f);
            restored.SetTheme(MakeTheme(false));
            const bool restoredOk = restored.RestoreLayout(terminalLayout);
            check(restoredOk && restored.PanelCount() == 1 &&
                      restored.PanelTypeAt(0) == PanelType::Terminal &&
                      restored.TerminalPanel(restored.PanelIdAt(0)) != nullptr,
                  "restoring a layout recreates the terminal panel and its cmd session");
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
