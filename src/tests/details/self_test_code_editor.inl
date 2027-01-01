// Syntax tokenizer, code-editor tabs, editing, find/replace, goto, and docked panels.
    // -------------------------------------------------------------------
    // Code editor: syntax tokenizer, tabs, editing, find/replace, goto and
    // docked panel integration.
    // -------------------------------------------------------------------
    if (fontOk) {
        auto approxEqual = [](float a, float b) { return std::fabs(a - b) < 0.75f; };
        auto sampleColor = [](const DrawList& list, const Vec2& point, Color& result) {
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
        auto hasToken = [](const std::string& line, const std::vector<CodeToken>& tokens,
                           CodeTokenKind kind, const std::string& text) {
            for (const CodeToken& token : tokens) {
                if (token.kind == kind && token.end <= line.size() &&
                    line.substr(token.start, token.end - token.start) == text) {
                    return true;
                }
            }
            return false;
        };
        bool blockState = false;
        bool fenceState = false;
        const std::string cppLine = "int main() { return 42; // hi";
        const std::vector<CodeToken> cppTokens =
            TokenizeCodeLine(cppLine, CodeLanguage::Cpp, blockState, fenceState);
        const bool cppHighlight =
            hasToken(cppLine, cppTokens, CodeTokenKind::Keyword, "int") &&
            hasToken(cppLine, cppTokens, CodeTokenKind::Function, "main") &&
            hasToken(cppLine, cppTokens, CodeTokenKind::Number, "42") &&
            hasToken(cppLine, cppTokens, CodeTokenKind::Comment, "// hi");
        const std::string pyLine = "def add(a, b): return a + b";
        const std::vector<CodeToken> pyTokens =
            TokenizeCodeLine(pyLine, CodeLanguage::Python, blockState, fenceState);
        const bool pythonHighlight =
            hasToken(pyLine, pyTokens, CodeTokenKind::Keyword, "def") &&
            hasToken(pyLine, pyTokens, CodeTokenKind::Function, "add") &&
            hasToken(pyLine, pyTokens, CodeTokenKind::Keyword, "return");
        const std::string jsonLine = "  \"name\": \"Intro\", \"count\": 2, \"ok\": true";
        const std::vector<CodeToken> jsonTokens =
            TokenizeCodeLine(jsonLine, CodeLanguage::Json, blockState, fenceState);
        const bool jsonHighlight =
            hasToken(jsonLine, jsonTokens, CodeTokenKind::Property, "\"name\"") &&
            hasToken(jsonLine, jsonTokens, CodeTokenKind::String, "\"Intro\"") &&
            hasToken(jsonLine, jsonTokens, CodeTokenKind::Number, "2") &&
            hasToken(jsonLine, jsonTokens, CodeTokenKind::Keyword, "true");
        const std::string mdHeading = "## Intro Engine";
        const std::vector<CodeToken> mdTokens =
            TokenizeCodeLine(mdHeading, CodeLanguage::Markdown, blockState, fenceState);
        const bool markdownHeading =
            hasToken(mdHeading, mdTokens, CodeTokenKind::Heading, "## Intro Engine");
        const std::string mdFence = "```cpp";
        const std::vector<CodeToken> fenceOpen =
            TokenizeCodeLine(mdFence, CodeLanguage::Markdown, blockState, fenceState);
        const std::string mdCode = "int x = 1;";
        const std::vector<CodeToken> fenceCode =
            TokenizeCodeLine(mdCode, CodeLanguage::Markdown, blockState, fenceState);
        const std::string mdClose = "```";
        const std::vector<CodeToken> fenceClose =
            TokenizeCodeLine(mdClose, CodeLanguage::Markdown, blockState, fenceState);
        const bool markdownFence =
            fenceOpen.size() == 1 && fenceOpen[0].kind == CodeTokenKind::String &&
            fenceCode.size() == 1 && fenceCode[0].kind == CodeTokenKind::String &&
            fenceClose.size() == 1 && !fenceState;
        const bool languagesDetected =
            DetectCodeLanguage(L"main.cpp") == CodeLanguage::Cpp &&
            DetectCodeLanguage(L"view.hpp") == CodeLanguage::Cpp &&
            DetectCodeLanguage(L"tool.py") == CodeLanguage::Python &&
            DetectCodeLanguage(L"project.intro.json") == CodeLanguage::Json &&
            DetectCodeLanguage(L"Main.iscene") == CodeLanguage::Json &&
            DetectCodeLanguage(L"README.md") == CodeLanguage::Markdown &&
            DetectCodeLanguage(L"scene.vert") == CodeLanguage::GLSL &&
            DetectCodeLanguage(L"panel.cs") == CodeLanguage::CSharp &&
            DetectCodeLanguage(L"app.js") == CodeLanguage::JavaScript &&
            DetectCodeLanguage(L"CMakeLists.txt") == CodeLanguage::CMake &&
            DetectCodeLanguage(L"config.yaml") == CodeLanguage::Yaml &&
            DetectCodeLanguage(L"build.bat") == CodeLanguage::Batch;
        check(cppHighlight, "code editor highlights C/C++ keywords, functions, numbers and comments");
        check(pythonHighlight, "code editor highlights Python keywords and function names");
        check(jsonHighlight, "code editor highlights JSON properties, strings, numbers and literals");
        check(markdownHeading, "code editor highlights Markdown headings");
        check(markdownFence, "code editor highlights Markdown fenced code blocks");
        check(languagesDetected, "code editor detects other mainstream languages from file extensions");

        const std::filesystem::path codeDir = workRoot / L"code-editor-tests";
        std::filesystem::create_directories(codeDir, ec);
        auto writeCode = [&](const std::filesystem::path& path, const std::string& text) {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << text;
        };
        auto readCode = [&](const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
        };
        const std::filesystem::path cppPath = codeDir / L"hello.cpp";
        const std::filesystem::path pyPath = codeDir / L"tools.py";
        writeCode(cppPath,
                  "#include <iostream>\nint main() {\n    std::cout << \"hi\";\n    return 0;\n}\n");
        writeCode(pyPath, "def add(a, b):\n    return a + b\n");

        CodeEditor editor(fonts);
        editor.SetTheme(MakeTheme(true));
        editor.SetScale(1.0f);
        editor.SetProjectRoot(codeDir);
        std::string openError;
        const bool openFirst = editor.OpenFile(cppPath, &openError);
        const bool openSecond = editor.OpenFile(pyPath, &openError);
        const Rect codeBody{0.0f, 0.0f, 820.0f, 520.0f};
        UiInput codeIdle;
        codeIdle.time = 50.0;
        codeIdle.mouseX = 400.0f;
        codeIdle.mouseY = 300.0f;
        (void)editor.Update(codeIdle, codeBody, true);
        auto dismissEditorOverlays = [&]() {
            UiInput dismiss = codeIdle;
            dismiss.time += 0.01;
            dismiss.ctrl = false;
            dismiss.alt = false;
            dismiss.chars.clear();
            dismiss.keys = {GLFW_KEY_ESCAPE};
            (void)editor.Update(dismiss, codeBody, true);
        };
        check(openFirst && openSecond && editor.TabCount() == 2 && editor.ActiveTab() == 1 &&
                  editor.TabTitle(0) == "hello.cpp" && editor.TabTitle(1) == "tools.py" &&
                  editor.ActiveLanguage() == CodeLanguage::Python,
              "code editor opens multiple files as tabs and detects the active language");

        editor.SetActiveTab(0);
        codeIdle.time = 50.1;
        (void)editor.Update(codeIdle, codeBody, true);
        editor.RequestGotoForPreview();
        UiInput gotoInput = codeIdle;
        gotoInput.time = 50.2;
        gotoInput.chars = {'4'};
        (void)editor.Update(gotoInput, codeBody, true);
        UiInput gotoEnter = gotoInput;
        gotoEnter.time = 50.3;
        gotoEnter.chars.clear();
        gotoEnter.keys = {GLFW_KEY_ENTER};
        (void)editor.Update(gotoEnter, codeBody, true);
        check(!editor.GotoOpen() && editor.ActiveLine() == 4 && editor.ActiveColumn() == 5,
              "Ctrl+G style 转到行 jumps to the requested line and first non-space column");

        UiInput findKey = codeIdle;
        findKey.time = 50.4;
        findKey.ctrl = true;
        findKey.keys = {GLFW_KEY_F};
        (void)editor.Update(findKey, codeBody, true);
        const bool openedByShortcut = editor.FindOpen() && !editor.ReplaceOpen();
        UiInput escapeKey = codeIdle;
        escapeKey.time = 50.5;
        escapeKey.keys = {GLFW_KEY_ESCAPE};
        (void)editor.Update(escapeKey, codeBody, true);
        check(openedByShortcut && !editor.FindOpen(),
              "Ctrl+F opens the in-editor find bar and Esc dismisses it");

        editor.SetFindQueryForPreview("return", false, false, false, "RETURN");
        const bool foundReturn = editor.MatchCount() == 1 &&
                                 editor.ActiveSelectedText() == "return";
        editor.ReplaceCurrentForPreview();
        const bool replacedReturn = editor.TabDirty(0) &&
                                    editor.TabText(0).find("RETURN 0") != std::string::npos;
        editor.UndoForPreview();
        const bool undoneReplace = editor.TabText(0).find("return 0") != std::string::npos;
        editor.RedoForPreview();
        editor.SetFindQueryForPreview("return (\\d+)", false, false, true, "return 10$1");
        const int regexCount = editor.ReplaceAllForPreview();
        const bool regexReplaced = regexCount == 1 &&
                                   editor.TabText(0).find("return 100") != std::string::npos;
        editor.UndoForPreview();
        const bool regexUndo =
            ToLowerAscii(editor.TabText(0)).find("return 0") != std::string::npos;
        editor.RedoForPreview();
        check(foundReturn, "find selects the first matching word");
        check(replacedReturn, "replace changes the current match and marks the tab dirty");
        check(undoneReplace, "undo restores the replaced text");
        check(regexReplaced, "regex replace-all expands $1 capture groups");
        check(regexUndo, "undo restores the text before replace-all");

        dismissEditorOverlays();
        editor.JumpToLineForPreview(2);
        editor.ToggleCommentForPreview();
        const bool commented = editor.TabText(0).find("// int main()") != std::string::npos;
        editor.ToggleCommentForPreview();
        const bool uncommented = editor.TabText(0).find("int main()") != std::string::npos;
        dismissEditorOverlays();
        UiInput saveKey = codeIdle;
        saveKey.time = 50.6;
        saveKey.ctrl = true;
        saveKey.keys = {GLFW_KEY_S};
        (void)editor.Update(saveKey, codeBody, true);
        const bool savedCpp = !editor.TabDirty(0) && readCode(cppPath) == editor.TabText(0) &&
                              readCode(cppPath).find("return 100") != std::string::npos;
        check(commented && uncommented, "Ctrl+/ toggles line comments");
        check(savedCpp, "Ctrl+S saves the active tab to disk");

        editor.OpenBufferForPreview("scratch.py", "", CodeLanguage::Python);
        codeIdle.time = 50.7;
        (void)editor.Update(codeIdle, codeBody, true);
        UiInput typed = codeIdle;
        typed.time = 50.8;
        typed.chars.clear();
        for (char c : std::string("def f():")) {
            typed.chars.push_back(static_cast<unsigned char>(c));
        }
        (void)editor.Update(typed, codeBody, true);
        UiInput enterInput = typed;
        enterInput.time = 50.9;
        enterInput.chars.clear();
        enterInput.keys = {GLFW_KEY_ENTER};
        (void)editor.Update(enterInput, codeBody, true);
        UiInput bodyInput = typed;
        bodyInput.time = 51.0;
        bodyInput.chars.clear();
        for (char c : std::string("return 1")) {
            bodyInput.chars.push_back(static_cast<unsigned char>(c));
        }
        (void)editor.Update(bodyInput, codeBody, true);
        check(editor.TabText(2) == "def f():\n    return 1" && editor.TabDirty(2),
              "typing auto-pairs brackets, auto-indents after ':' and edits the new buffer");
        const bool dirtyCloseDeferred = !editor.RequestCloseTab(2, false) &&
                                        editor.PendingDirtyCloseTab() == 2;
        (void)editor.TakePendingDirtyClose();
        editor.ForceCloseTab(2);
        DrawList codeDraw;
        editor.Draw(codeDraw, codeBody);
        check(dirtyCloseDeferred && editor.TabCount() == 2 && !codeDraw.Vertices().empty() &&
                  !codeDraw.Commands().empty(),
              "the code editor renders its tab bar, gutter, highlighted text and status bar through Vulkan primitives");

        // The line-number gutter is visually much closer to the code columns.
        const float gutterTextGap = editor.TextAreaRect().x - editor.GutterRect().right();
        check(gutterTextGap <= 8.01f,
              "the code editor line numbers sit close to the code text");

        // Ctrl+Tab / Ctrl+Shift+Tab cycle tabs (wrapping around); Ctrl+W and a
        // middle-click on a tab close it.
        editor.SetActiveTab(0);
        UiInput tabSwitch = codeIdle;
        tabSwitch.time = 51.2;
        tabSwitch.ctrl = true;
        tabSwitch.keys = {GLFW_KEY_TAB};
        (void)editor.Update(tabSwitch, codeBody, true);
        const bool nextTab = editor.ActiveTab() == 1;
        tabSwitch.time = 51.3;
        tabSwitch.shift = true;
        (void)editor.Update(tabSwitch, codeBody, true);
        const bool previousTab = editor.ActiveTab() == 0;
        check(nextTab && previousTab,
              "Ctrl+Tab and Ctrl+Shift+Tab move to the next / previous code file tab");

        editor.SetActiveTab(1);
        UiInput closeTabKey = codeIdle;
        closeTabKey.time = 51.4;
        closeTabKey.ctrl = true;
        closeTabKey.keys = {GLFW_KEY_W};
        (void)editor.Update(closeTabKey, codeBody, true);
        const bool closedByCtrlW = editor.TabCount() == 1 && editor.ActiveTitle() == "hello.cpp";
        check(closedByCtrlW, "Ctrl+W closes the active code editor tab");

        editor.OpenBufferForPreview("a.txt", "a");
        editor.OpenBufferForPreview("b.txt", "b");
        codeIdle.time = 51.5;
        (void)editor.Update(codeIdle, codeBody, true);
        UiInput middleClick = codeIdle;
        middleClick.time = 51.6;
        middleClick.mouseX = editor.TabRect(0).center().x;
        middleClick.mouseY = editor.TabRect(0).center().y;
        middleClick.mouseDownMiddle = true;
        middleClick.mousePressedMiddle = true;
        (void)editor.Update(middleClick, codeBody, true);
        check(editor.TabCount() == 2 && editor.TabTitle(0) == "a.txt" &&
                  editor.TabTitle(1) == "b.txt",
              "middle-clicking a tab in the tab bar closes it");

        // Docked code panels share the scene editor's pinned title-row height
        // and body colour, can be split like any other panel, and restore tabs.
        const std::filesystem::path wsRoot = workRoot / L"code-workspace-tests";
        std::filesystem::create_directories(wsRoot, ec);
        const std::filesystem::path wsMain = wsRoot / L"main.cpp";
        const std::filesystem::path wsReadme = wsRoot / L"readme.md";
        const std::filesystem::path wsJson = wsRoot / L"config.json";
        writeCode(wsRoot / L"project.intro", "{}\n");
        writeCode(wsMain, "int main() { return 0; }\n");
        writeCode(wsReadme, "# Workspace\n");
        writeCode(wsJson, "{ \"ok\": true }\n");
        EditorWorkspace cw(fonts, wsRoot);
        cw.SetViewport(1280.0f, 800.0f, 1.0f);
        cw.SetTheme(MakeTheme(true));
        const int cwExplorer = cw.OpenPanel(PanelType::FileExplorer);
        const int cwCode = cw.OpenPanel(PanelType::CodeEditor);
        const int cwScene = cw.OpenPanel(PanelType::SceneEditor);
        (void)cwExplorer;
        check(cw.PanelCount() == 3 && cw.SplitterCount() >= 2 &&
                  cw.OpenCodeFile(cwCode, wsMain) && cw.OpenCodeFile(cwCode, wsReadme) &&
                  cw.OpenCodeFile(cwCode, wsJson) && cw.CodePanel(cwCode)->TabCount() == 3 &&
                  cw.PanelTitleAt(1) == "config.json",
              "code editor panels participate in the dock split tree and keep multiple file tabs with the active file in the title row");
        const Rect codeHeader = cw.PanelHeaderRect(cwCode);
        const Rect sceneHeader = cw.PanelHeaderRect(cwScene);
        UiInput cwIdle;
        cwIdle.time = 60.0;
        cwIdle.mouseX = 4.0f;
        cwIdle.mouseY = 4.0f;
        (void)cw.Update(cwIdle);
        DrawList cwDraw;
        cw.Draw(cwDraw);
        Color codeHeaderColor{};
        Color sceneHeaderColor{};
        const bool sampledHeaders =
            sampleColor(cwDraw, {codeHeader.x + codeHeader.w * 0.72f, codeHeader.center().y},
                        codeHeaderColor) &&
            sampleColor(cwDraw, {sceneHeader.x + sceneHeader.w * 0.72f, sceneHeader.center().y},
                        sceneHeaderColor);
        const Theme codeTheme = MakeTheme(true);
        check(approxEqual(codeHeader.h, 26.0f) && approxEqual(codeHeader.h, sceneHeader.h) &&
                  sampledHeaders && codeHeaderColor.r == sceneHeaderColor.r &&
                  codeHeaderColor.g == sceneHeaderColor.g && codeHeaderColor.b == sceneHeaderColor.b &&
                  codeHeaderColor.r == codeTheme.editorBg.r &&
                  codeHeaderColor.g == codeTheme.editorBg.g &&
                  codeHeaderColor.b == codeTheme.editorBg.b,
              "the code editor title bar has the scene editor's 26 DIP height and background colour");
        const int secondCode = cw.OpenPanel(PanelType::CodeEditor);
        check(secondCode >= 0 && cw.PanelCount() == 4 &&
                  cw.OpenCodeFile(secondCode, wsMain) &&
                  cw.CodePanel(secondCode)->TabCount() == 1,
              "multiple independent code editor panels can be opened");
        const std::string codeLayout = cw.SerializeLayout();
        EditorWorkspace cwRestored(fonts, wsRoot);
        cwRestored.SetViewport(1280.0f, 800.0f, 1.0f);
        cwRestored.SetTheme(MakeTheme(true));
        int restoredMultiTab = 0;
        int restoredSingleTab = 0;
        if (cwRestored.RestoreLayout(codeLayout)) {
            for (int i = 0; i < cwRestored.PanelCount(); ++i) {
                const int pid = cwRestored.PanelIdAt(i);
                if (cwRestored.PanelTypeAt(i) != PanelType::CodeEditor ||
                    !cwRestored.CodePanel(pid)) {
                    continue;
                }
                const int tabCount = cwRestored.CodePanel(pid)->TabCount();
                if (tabCount == 3) {
                    ++restoredMultiTab;
                } else if (tabCount == 1) {
                    ++restoredSingleTab;
                }
            }
        }
        check(cwRestored.PanelCount() == cw.PanelCount() && restoredMultiTab == 1 &&
                  restoredSingleTab == 1,
              "saved layouts restore code panels with their open file tabs and independent dock positions");

        // Double-clicking a file in the engine explorer opens it in a code
        // panel, and closing a dirty code panel prompts before discarding.
        const std::filesystem::path dwRoot = workRoot / L"code-explorer-open";
        std::filesystem::create_directories(dwRoot, ec);
        writeCode(dwRoot / L"project.intro", "{}\n");
        writeCode(dwRoot / L"double.cpp", "int value = 7;\n");
        EditorWorkspace dw(fonts, dwRoot);
        dw.SetViewport(1280.0f, 800.0f, 1.0f);
        dw.SetTheme(MakeTheme(true));
        const int dwExplorer = dw.OpenPanel(PanelType::FileExplorer);
        UiInput dwIdle;
        dwIdle.time = 70.0;
        dwIdle.mouseX = 4.0f;
        dwIdle.mouseY = 4.0f;
        (void)dw.Update(dwIdle);
        int fileRow = -1;
        for (int row = 0; row < dw.ExplorerRowCount(dwExplorer); ++row) {
            if (!dw.ExplorerRowIsDirectory(dwExplorer, row) &&
                dw.ExplorerRowName(dwExplorer, row) == "double.cpp") {
                fileRow = row;
                break;
            }
        }
        auto clickWorkspaceAt = [&](EditorWorkspace& target, UiInput& idle, double& now, float x,
                                    float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down = idle;
            down.time = now += 0.05;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)target.Update(down);
            UiInput up = down;
            up.time = now += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };
        bool openedByDoubleClick = false;
        if (fileRow >= 0) {
            const Rect rowRect = dw.ExplorerRowRect(dwExplorer, fileRow);
            double clickTime = 70.2;
            clickWorkspaceAt(dw, dwIdle, clickTime, rowRect.center().x, rowRect.center().y);
            clickWorkspaceAt(dw, dwIdle, clickTime, rowRect.center().x, rowRect.center().y);
            for (int i = 0; i < dw.PanelCount(); ++i) {
                const int pid = dw.PanelIdAt(i);
                if (dw.PanelTypeAt(i) == PanelType::CodeEditor && dw.CodePanel(pid) &&
                    dw.CodePanel(pid)->TabCount() == 1 &&
                    dw.CodePanel(pid)->TabTitle(0) == "double.cpp") {
                    openedByDoubleClick = true;
                    break;
                }
            }
        }
        check(openedByDoubleClick,
              "double-clicking a file in the file explorer opens it in a code editor tab");
        // The double-click already created the code editor panel; use the
        // explicit API too so the dirty-prompt panel below is always present.
        (void)dw.OpenCodeFileInPanel(dwRoot / L"double.cpp");

        // Dirty close prompt integration.
        int dirtyPanelId = -1;
        for (int i = 0; i < dw.PanelCount(); ++i) {
            if (dw.PanelTypeAt(i) == PanelType::CodeEditor && dw.CodePanel(dw.PanelIdAt(i)) &&
                dw.CodePanel(dw.PanelIdAt(i))->TabCount() > 0) {
                dirtyPanelId = dw.PanelIdAt(i);
                break;
            }
        }
        bool dirtyPromptShown = false;
        if (dirtyPanelId >= 0) {
            CodeEditor* dwCode = dw.CodePanel(dirtyPanelId);
            const Rect dwText = dwCode->TextAreaRect();
            double editTime = 72.0;
            clickWorkspaceAt(dw, dwIdle, editTime, dwText.x + 40.0f, dwText.y + 30.0f);
            dwIdle.time = editTime += 0.05;
            dwIdle.mouseX = dwText.x + 40.0f;
            dwIdle.mouseY = dwText.y + 30.0f;
            dwIdle.mouseDown = false;
            dwIdle.mousePressed = false;
            dwIdle.mouseReleased = false;
            dwIdle.chars = {'/'};
            (void)dw.Update(dwIdle);
            dwIdle.chars.clear();
            const bool dirtyMade = dwCode->ActiveDirty();
            const Rect closeRect = dw.PanelCloseRect(dirtyPanelId);
            clickWorkspaceAt(dw, dwIdle, editTime, closeRect.center().x, closeRect.center().y);
            dirtyPromptShown = dirtyMade && dw.ModalOpen() && dw.PanelCount() >= 1;
            if (dirtyPromptShown) {
                UiInput cancel = dwIdle;
                cancel.mouseX = dw.ModalCancelRect().center().x;
                cancel.mouseY = dw.ModalCancelRect().center().y;
                cancel.time = editTime + 0.05;
                cancel.mouseDown = true;
                cancel.mousePressed = true;
                (void)dw.Update(cancel);
                cancel.time += 0.05;
                cancel.mouseDown = false;
                cancel.mousePressed = false;
                cancel.mouseReleased = true;
                (void)dw.Update(cancel);
            }
        }
        check(dirtyPromptShown && !dw.ModalOpen(),
              "closing a code panel with unsaved edits shows the save / discard / cancel prompt and 取消 keeps it open");

        // ---- Duplicate file names, binary placeholders, drag-and-drop and
        // splitter dragging in the code editor --------------------------------
        {
            const std::filesystem::path dupRoot = workRoot / L"code-duplicate-titles";
            std::filesystem::create_directories(dupRoot / L"src", ec);
            std::filesystem::create_directories(dupRoot / L"a" / L"src", ec);
            std::filesystem::create_directories(dupRoot / L"b" / L"src", ec);
            writeCode(dupRoot / L"src" / L"main.cpp", "int main() {}\n");
            writeCode(dupRoot / L"a" / L"src" / L"main.cpp", "int a() {}\n");
            writeCode(dupRoot / L"b" / L"src" / L"main.cpp", "int b() {}\n");
            writeCode(dupRoot / L"a" / L"only.cpp", "int a = 1;\n");
            writeCode(dupRoot / L"b" / L"only.cpp", "int b = 2;\n");
            {
                std::ofstream png(dupRoot / L"pixel.png", std::ios::binary | std::ios::trunc);
                const unsigned char pngBytes[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n',
                                                  0,    0,   0,   0x0D, 'I',  'H',  'D',  'R'};
                png.write(reinterpret_cast<const char*>(pngBytes),
                          static_cast<std::streamsize>(sizeof(pngBytes)));
            }
            CodeEditor dupEditor(fonts);
            dupEditor.SetTheme(MakeTheme(true));
            dupEditor.SetScale(1.0f);
            std::string dupError;
            const Rect dupBody{0.0f, 0.0f, 820.0f, 520.0f};
            dupEditor.OpenFile(dupRoot / L"src" / L"main.cpp", &dupError);
            const bool plainTitle = dupEditor.TabTitle(0) == "main.cpp";
            dupEditor.OpenFile(dupRoot / L"a" / L"src" / L"main.cpp", &dupError);
            const bool sameParentFallsBackToGrandparent =
                dupEditor.TabTitle(0) == "code-duplicate-titles/src/main.cpp" &&
                dupEditor.TabTitle(1) == "a/src/main.cpp";
            dupEditor.OpenFile(dupRoot / L"b" / L"src" / L"main.cpp", &dupError);
            const bool ancestorLevelAdded =
                dupEditor.TabTitle(0) == "code-duplicate-titles/src/main.cpp" &&
                dupEditor.TabTitle(1) == "a/src/main.cpp" &&
                dupEditor.TabTitle(2) == "b/src/main.cpp";
            dupEditor.OpenFile(dupRoot / L"a" / L"only.cpp", &dupError);
            dupEditor.OpenFile(dupRoot / L"b" / L"only.cpp", &dupError);
            const bool directParentShown = dupEditor.TabTitle(3) == "a/only.cpp" &&
                                           dupEditor.TabTitle(4) == "b/only.cpp";
            check(plainTitle && sameParentFallsBackToGrandparent && ancestorLevelAdded &&
                      directParentShown,
                  "tabs sharing a file name show their parent directory, adding one more ancestor level while still ambiguous");

            // Non-text files open as a tab whose body shows the placeholder.
            const bool pngOpened = dupEditor.OpenFile(dupRoot / L"pixel.png", &dupError);
            const int pngTab = dupEditor.ActiveTab();
            const bool pngUnsupported = pngOpened && dupEditor.TabUnsupported(pngTab) &&
                                        dupEditor.TabTitle(pngTab) == "pixel.png" &&
                                        dupEditor.TabText(pngTab).empty();
            UiInput pngIdle;
            pngIdle.time = 60.0;
            pngIdle.mouseX = 300.0f;
            pngIdle.mouseY = 300.0f;
            (void)dupEditor.Update(pngIdle, dupBody, true);
            pngIdle.time = 60.1;
            pngIdle.chars = {'x'};
            (void)dupEditor.Update(pngIdle, dupBody, true);
            pngIdle.chars.clear();
            DrawList pngDraw;
            dupEditor.Draw(pngDraw, dupBody);
            const bool pngReadOnly =
                dupEditor.TabText(pngTab).empty() && !dupEditor.TabDirty(pngTab) &&
                !dupEditor.SaveTab(pngTab, &dupError) && !pngDraw.Vertices().empty();
            check(pngUnsupported && pngReadOnly,
                  "a non-text file still opens as a tab and shows the 暂不支持此格式 placeholder (read-only)");
            // The placeholder has no line-number gutter: the old gutter band
            // must show the plain editor background instead of the gutter fill.
            const Rect pngGutter = dupEditor.GutterRect();
            Color pngGutterSample{};
            const Theme pngTheme = MakeTheme(true);
            const bool pngGutterSampled =
                sampleColor(pngDraw, {pngGutter.center().x, pngGutter.center().y},
                            pngGutterSample);
            const bool pngGutterHidden =
                pngGutterSampled && pngGutterSample.r == pngTheme.codeBg.r &&
                pngGutterSample.g == pngTheme.codeBg.g &&
                pngGutterSample.b == pngTheme.codeBg.b;
            check(pngGutterHidden,
                  "unsupported-format placeholders do not draw the line-number gutter");

            // Light theme reaches code editors that are already open.
            EditorWorkspace lightWs(fonts, dupRoot);
            lightWs.SetViewport(1280.0f, 800.0f, 1.0f);
            lightWs.SetTheme(MakeTheme(true));
            const int lightCode = lightWs.OpenPanel(PanelType::CodeEditor);
            lightWs.OpenCodeFile(lightCode, dupRoot / L"src" / L"main.cpp");
            UiInput lightIdle;
            lightIdle.time = 61.0;
            lightIdle.mouseX = 4.0f;
            lightIdle.mouseY = 4.0f;
            (void)lightWs.Update(lightIdle);
            const Theme lightTheme = MakeTheme(false);
            lightWs.SetTheme(lightTheme);
            (void)lightWs.Update(lightIdle);
            DrawList lightDraw;
            lightWs.Draw(lightDraw);
            Color lightSample{};
            const Rect lightArea = lightWs.CodePanel(lightCode)->TextAreaRect();
            const bool lightSampled =
                sampleColor(lightDraw,
                            {lightArea.right() - 30.0f, lightArea.y + 160.0f}, lightSample);
            check(lightSampled && lightSample.r == lightTheme.codeBg.r &&
                      lightSample.g == lightTheme.codeBg.g &&
                      lightSample.b == lightTheme.codeBg.b,
                  "switching to the light theme also restyles an already-open code editor");

            // Dragging from the explorer onto the code editor's title row or
            // body opens the file there; double-click opens it in the
            // existing code editor panel as a new tab.
            const std::filesystem::path dndRoot = workRoot / L"code-drag-drop";
            std::filesystem::create_directories(dndRoot / L"src", ec);
            writeCode(dndRoot / L"project.intro", "{}\n");
            writeCode(dndRoot / L"src" / L"drop.cpp", "int drop = 1;\n");
            writeCode(dndRoot / L"src" / L"drop2.cpp", "int drop2 = 2;\n");
            writeCode(dndRoot / L"src" / L"noopen.cpp", "int noopen = 3;\n");
            writeCode(dndRoot / L"src" / L"extra.cpp", "int extra = 4;\n");
            EditorWorkspace dnd(fonts, dndRoot);
            dnd.SetViewport(1280.0f, 800.0f, 1.0f);
            dnd.SetTheme(MakeTheme(true));
            const int dndExplorer = dnd.OpenPanel(PanelType::FileExplorer);
            const int dndCode = dnd.OpenPanel(PanelType::CodeEditor);
            dnd.ExpandExplorerPathForPreview(dndExplorer, dndRoot / L"src");
            UiInput dndIdle;
            dndIdle.time = 70.0;
            dndIdle.mouseX = 4.0f;
            dndIdle.mouseY = 4.0f;
            (void)dnd.Update(dndIdle);
            auto dndRow = [&](const std::string& name) {
                for (int row = 0; row < dnd.ExplorerRowCount(dndExplorer); ++row) {
                    if (dnd.ExplorerRowName(dndExplorer, row) == name) {
                        return row;
                    }
                }
                return -1;
            };
            double dndTime = 70.2;
            auto dragExplorerRowTo = [&](int row, float toX, float toY) {
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = dnd.ExplorerRowRect(dndExplorer, row);
                UiInput down;
                down.time = dndTime += 0.05;
                down.mouseX = rowRect.x + 80.0f;
                down.mouseY = rowRect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)dnd.Update(down);
                UiInput move = down;
                move.time = dndTime += 0.05;
                move.mousePressed = false;
                move.mouseX = toX;
                move.mouseY = toY;
                (void)dnd.Update(move);
                const bool started = dnd.IsDraggingFiles();
                UiInput up = move;
                up.time = dndTime += 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)dnd.Update(up);
                UiInput idle = dndIdle;
                idle.time = dndTime += 0.05;
                (void)dnd.Update(idle);
                dndIdle = idle;
                return started;
            };
            const Rect dndHeader = dnd.PanelHeaderRect(dndCode);
            const bool headerDragStarted =
                dragExplorerRowTo(dndRow("drop.cpp"), dndHeader.center().x, dndHeader.center().y);
            CodeEditor* dndEditor = dnd.CodePanel(dndCode);
            const bool openedOnHeader = headerDragStarted && dndEditor &&
                                        dndEditor->TabCount() == 1 &&
                                        dndEditor->TabTitle(0) == "drop.cpp";
            check(openedOnHeader,
                  "dragging a file from the explorer onto the code editor title row opens it as a tab");
            const Rect dndBodyRect = dnd.CodePanel(dndCode)->BodyRect();
            const bool bodyDragStarted =
                dragExplorerRowTo(dndRow("drop2.cpp"), dndBodyRect.center().x,
                                  dndBodyRect.center().y);
            const bool openedOnBody = bodyDragStarted && dndEditor &&
                                      dndEditor->TabCount() == 2 &&
                                      dndEditor->TabTitle(1) == "drop2.cpp";
            check(openedOnBody,
                  "dragging a file onto the code editor body also opens it as a tab (without moving the source file)");

            const bool externalDropped = dnd.DropExternalFilesAt(
                dndHeader.center().x, dndHeader.center().y,
                {dndRoot / L"src" / L"extra.cpp"});
            const bool externalOpened = externalDropped && dndEditor &&
                                        dndEditor->TabCount() == 3 &&
                                        dndEditor->TabTitle(2) == "extra.cpp";
            check(externalOpened && std::filesystem::exists(dndRoot / L"src" / L"drop.cpp"),
                  "files dropped from outside the app onto a code editor (title row or body) open there too");

            const int noopenRow = dndRow("noopen.cpp");
            if (noopenRow >= 0) {
                const Rect rowRect = dnd.ExplorerRowRect(dndExplorer, noopenRow);
                double t = dndTime += 0.1;
                clickWorkspaceAt(dnd, dndIdle, t, rowRect.center().x, rowRect.center().y);
                clickWorkspaceAt(dnd, dndIdle, t, rowRect.center().x, rowRect.center().y);
                dndIdle.time = t + 0.05;
            }
            check(noopenRow >= 0 && dndEditor && dndEditor->TabCount() == 4 &&
                      dndEditor->TabTitle(3) == "noopen.cpp",
                  "double-clicking a file in the explorer opens a new tab in the existing code editor");

            // Pressing / dragging the splitter at the code editor's side must
            // resize the dock layout, not start a text selection.
            EditorWorkspace spWs(fonts, dndRoot);
            spWs.SetViewport(1280.0f, 800.0f, 1.0f);
            spWs.SetTheme(MakeTheme(true));
            const int spExplorer = spWs.OpenPanel(PanelType::FileExplorer);
            const int spCode = spWs.OpenPanel(PanelType::CodeEditor);
            (void)spExplorer;
            spWs.OpenCodeFile(spCode, dndRoot / L"src" / L"drop.cpp");
            UiInput spIdle;
            spIdle.time = 90.0;
            spIdle.mouseX = 4.0f;
            spIdle.mouseY = 4.0f;
            (void)spWs.Update(spIdle);
            const Rect spBefore = spWs.PanelRect(spCode);
            const std::vector<Rect> splitterRects = spWs.SplitterRects();
            Rect sideSplitter{};
            float bestDistance = 1.0e9f;
            for (int i = 0; i < static_cast<int>(splitterRects.size()); ++i) {
                if (!spWs.SplitterHorizontalAt(i)) {
                    continue;
                }
                const float distance = std::fabs(splitterRects[static_cast<size_t>(i)].center().x -
                                                 spBefore.x);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    sideSplitter = splitterRects[static_cast<size_t>(i)];
                }
            }
            bool splitterDragged = false;
            Rect spAfter = spBefore;
            if (sideSplitter.w > 0.0f) {
                double spTime = 90.1;
                UiInput spDown = spIdle;
                spDown.time = spTime;
                spDown.mouseX = sideSplitter.center().x;
                spDown.mouseY = sideSplitter.center().y;
                spDown.mouseDown = true;
                spDown.mousePressed = true;
                (void)spWs.Update(spDown);
                const bool active = spWs.IsDraggingSplitter();
                UiInput spMove = spDown;
                spMove.time = spTime += 0.05;
                spMove.mousePressed = false;
                spMove.mouseX = sideSplitter.center().x - 60.0f;
                (void)spWs.Update(spMove);
                UiInput spUp = spMove;
                spUp.time = spTime += 0.05;
                spUp.mouseDown = false;
                spUp.mouseReleased = true;
                (void)spWs.Update(spUp);
                spAfter = spWs.PanelRect(spCode);
                splitterDragged = active && spAfter.w > spBefore.w + 20.0f;
            }
            check(splitterDragged,
                  "dragging the splitter on the code editor's left / right edge resizes the layout instead of selecting text");

            // File-system sync: a file renamed outside the app updates its
            // tab; a file deleted outside the app closes it.
            std::filesystem::rename(dndRoot / L"src" / L"drop2.cpp",
                                    dndRoot / L"src" / L"drop2_renamed.cpp", ec);
            dndTime += 1.0;
            dndIdle.time = dndTime;
            dndIdle.mouseX = 4.0f;
            dndIdle.mouseY = 4.0f;
            (void)dnd.Update(dndIdle);
            const bool externalRenamed =
                dndEditor && dndEditor->TabCount() == 4 &&
                dndEditor->TabTitle(0) == "drop.cpp" &&
                dndEditor->TabTitle(1) == "drop2_renamed.cpp" &&
                dndEditor->TabTitle(3) == "noopen.cpp";
            check(externalRenamed,
                  "renaming a file outside the app retargets its code editor tab (path and title)");

            std::filesystem::remove(dndRoot / L"src" / L"extra.cpp", ec);
            dndTime += 1.0;
            dndIdle.time = dndTime;
            (void)dnd.Update(dndIdle);
            const bool externalRemoved =
                dndEditor && dndEditor->TabCount() == 3 &&
                dndEditor->TabTitle(0) == "drop.cpp" &&
                dndEditor->TabTitle(1) == "drop2_renamed.cpp" &&
                dndEditor->TabTitle(2) == "noopen.cpp";
            check(externalRemoved,
                  "deleting a file outside the app closes its code editor tab");

            // The same sync through the engine's own explorer context menu.
            const std::filesystem::path fakeRecycle = workRoot / L"code-dnd-recycle";
            std::filesystem::create_directories(fakeRecycle, ec);
            dnd.SetRecycleBinHandlerForPreview([&](const std::filesystem::path& target) {
                std::error_code recycleEc;
                const std::filesystem::path destination = fakeRecycle / target.filename();
                std::filesystem::remove_all(destination, recycleEc);
                std::filesystem::rename(target, destination, recycleEc);
                return !recycleEc;
            });
            auto rightClickExplorerRow = [&](const std::string& name) {
                const int row = dndRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = dnd.ExplorerRowRect(dndExplorer, row);
                UiInput down = dndIdle;
                down.time = dndTime += 0.06;
                down.mouseX = rowRect.x + 100.0f;
                down.mouseY = rowRect.center().y;
                down.mousePressedRight = true;
                (void)dnd.Update(down);
                UiInput up = down;
                up.time = dndTime += 0.06;
                up.mousePressedRight = false;
                up.mouseReleasedRight = true;
                (void)dnd.Update(up);
                dndIdle.time = up.time;
                dndIdle.mouseX = up.mouseX;
                dndIdle.mouseY = up.mouseY;
                return dnd.ActionMenuOpen();
            };

            bool explorerRenamed = false;
            if (rightClickExplorerRow("drop.cpp")) {
                const Rect item =
                    dnd.ActionMenuItemRect(static_cast<int>(ExplorerAction::Rename));
                clickWorkspaceAt(dnd, dndIdle, dndTime, item.center().x, item.center().y);
                if (dnd.InlineEditActive() && dnd.InlineEditText() == "drop.cpp") {
                    UiInput selectAll = dndIdle;
                    selectAll.time = dndTime += 0.05;
                    selectAll.ctrl = true;
                    selectAll.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_A};
                    (void)dnd.Update(selectAll);
                    UiInput typed = dndIdle;
                    typed.time = dndTime += 0.05;
                    typed.keys.clear();
                    for (char c : std::string("drop_renamed.cpp")) {
                        typed.chars.push_back(static_cast<unsigned char>(c));
                    }
                    (void)dnd.Update(typed);
                    UiInput confirm = dndIdle;
                    confirm.time = dndTime += 0.05;
                    confirm.keys = {GLFW_KEY_ENTER};
                    (void)dnd.Update(confirm);
                    dndIdle.time = confirm.time;
                }
                explorerRenamed =
                    dndEditor && dndEditor->TabCount() == 3 &&
                    dndEditor->TabPath(0) == dndRoot / L"src" / L"drop_renamed.cpp" &&
                    dndEditor->TabTitle(0) == "drop_renamed.cpp" &&
                    std::filesystem::exists(dndRoot / L"src" / L"drop_renamed.cpp", ec);
            }
            check(explorerRenamed,
                  "renaming a file in the explorer updates the matching code editor tab and its path");

            bool explorerRemoved = false;
            if (rightClickExplorerRow("drop_renamed.cpp")) {
                const Rect item =
                    dnd.ActionMenuItemRect(static_cast<int>(ExplorerAction::Delete));
                clickWorkspaceAt(dnd, dndIdle, dndTime, item.center().x, item.center().y);
                explorerRemoved =
                    dndEditor && dndEditor->TabCount() == 2 &&
                    dndEditor->TabTitle(0) == "drop2_renamed.cpp" &&
                    dndEditor->TabTitle(1) == "noopen.cpp" &&
                    !std::filesystem::exists(dndRoot / L"src" / L"drop_renamed.cpp", ec);
            }
            check(explorerRemoved,
                  "deleting a file in the explorer closes its code editor tab");
        }
    }
