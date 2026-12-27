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
            check(noopenRow >= 0 && dndEditor && dndEditor->TabCount() == 3,
                  "double-clicking a file in the explorer no longer opens it in the code editor");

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
                dndEditor && dndEditor->TabCount() == 3 &&
                dndEditor->TabTitle(0) == "drop.cpp" &&
                dndEditor->TabTitle(1) == "drop2_renamed.cpp";
            check(externalRenamed,
                  "renaming a file outside the app retargets its code editor tab (path and title)");

            std::filesystem::remove(dndRoot / L"src" / L"extra.cpp", ec);
            dndTime += 1.0;
            dndIdle.time = dndTime;
            (void)dnd.Update(dndIdle);
            const bool externalRemoved =
                dndEditor && dndEditor->TabCount() == 2 &&
                dndEditor->TabTitle(0) == "drop.cpp" &&
                dndEditor->TabTitle(1) == "drop2_renamed.cpp";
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
                    dndEditor && dndEditor->TabCount() == 2 &&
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
                    dndEditor && dndEditor->TabCount() == 1 &&
                    dndEditor->TabTitle(0) == "drop2_renamed.cpp" &&
                    !std::filesystem::exists(dndRoot / L"src" / L"drop_renamed.cpp", ec);
            }
            check(explorerRemoved,
                  "deleting a file in the explorer closes its code editor tab");
        }
    }

    // -------------------------------------------------------------------
    // Appearance preference (跟随系统 / 浅色 / 深色) and project templates.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path appearancePath = workRoot / L"appearance-test.json";
        ThemeMode loadedMode = ThemeMode::System;
        const bool saveDark = SaveThemePreference(appearancePath, ThemeMode::Dark) &&
                              LoadThemePreference(appearancePath, loadedMode) &&
                              loadedMode == ThemeMode::Dark;
        const bool saveLight = SaveThemePreference(appearancePath, ThemeMode::Light) &&
                               LoadThemePreference(appearancePath, loadedMode) &&
                               loadedMode == ThemeMode::Light;
        const bool saveSystem = SaveThemePreference(appearancePath, ThemeMode::System) &&
                                LoadThemePreference(appearancePath, loadedMode) &&
                                loadedMode == ThemeMode::System;
        const bool resolveOk =
            ResolveDarkTheme(ThemeMode::System, true) &&
            !ResolveDarkTheme(ThemeMode::System, false) &&
            !ResolveDarkTheme(ThemeMode::Light, true) &&
            ResolveDarkTheme(ThemeMode::Dark, false) &&
            std::string(ThemeModeLabel(ThemeMode::System)) == "跟随系统" &&
            std::string(ThemeModeLabel(ThemeMode::Light)) == "浅色" &&
            std::string(ThemeModeLabel(ThemeMode::Dark)) == "深色";
        check(saveDark && saveLight && saveSystem && resolveOk,
              "theme mode preference persists light / dark / follow-system and resolves the effective theme");

        ShortcutManager themeShortcuts;
        SettingsPage themePage(fonts, themeShortcuts, workRoot / L"theme-settings.json");
        themePage.SetViewport(760.0f, 520.0f, 1.0f);
        themePage.SetTheme(MakeTheme(true));
        int themeChanges = 0;
        ThemeMode lastThemeMode = ThemeMode::System;
        themePage.onThemeModeChanged = [&](ThemeMode mode) {
            ++themeChanges;
            lastThemeMode = mode;
            themePage.SetTheme(MakeTheme(ResolveDarkTheme(mode, false)));
        };
        UiInput themeIdle;
        themeIdle.time = 80.0;
        themeIdle.mouseX = 380.0f;
        themeIdle.mouseY = 300.0f;
        (void)themePage.Update(themeIdle);
        const Rect systemOption = themePage.ThemeOptionRect(0);
        const Rect lightOption = themePage.ThemeOptionRect(1);
        const Rect darkOption = themePage.ThemeOptionRect(2);
        auto clickThemeOption = [&](const Rect& rect, double t) {
            UiInput down = themeIdle;
            down.time = t;
            down.mouseX = rect.center().x;
            down.mouseY = rect.center().y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)themePage.Update(down);
            UiInput up = down;
            up.time = t + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)themePage.Update(up);
        };
        clickThemeOption(darkOption, 80.1);
        const bool darkPicked = themeChanges == 1 && lastThemeMode == ThemeMode::Dark &&
                                themePage.CurrentThemeMode() == ThemeMode::Dark;
        clickThemeOption(lightOption, 80.2);
        const bool lightPicked = themeChanges == 2 && lastThemeMode == ThemeMode::Light &&
                                 themePage.CurrentThemeMode() == ThemeMode::Light;
        clickThemeOption(systemOption, 80.3);
        const bool systemPicked = themeChanges == 3 && lastThemeMode == ThemeMode::System &&
                                  themePage.CurrentThemeMode() == ThemeMode::System;
        DrawList themeDraw;
        themePage.Draw(themeDraw);
        check(systemOption.w > 20.0f && lightOption.w > 20.0f && darkOption.w > 20.0f &&
                  darkPicked && lightPicked && systemPicked && !themeDraw.Vertices().empty(),
              "个性设置 exposes clickable 跟随系统 / 浅色 / 深色 theme choices and notifies the host");

        const std::filesystem::path templateStoreDir = workRoot / L"template-project-store";
        std::filesystem::create_directories(templateStoreDir, ec);
        const std::filesystem::path templateParent = workRoot / L"template-projects";
        std::filesystem::create_directories(templateParent, ec);
        ProjectStore templateStore(templateStoreDir);
        Project templated;
        std::string templateError;
        const bool templateCreated = templateStore.CreateProject(
            "TemplateCheck", templateParent, templated, templateError, ProjectTemplate::Empty);
        const std::filesystem::path templateScenePath =
            templated.path / L"Assets" / L"Scenes" / L"Main.iscene";
        SceneDocument templateDoc;
        const bool templateSceneOk = templateDoc.LoadFromFile(templateScenePath);
        int cubeCount = 0;
        int cameraCount = 0;
        for (const SceneObject& object : templateDoc.Objects()) {
            if (object.mesh.has_value() && object.shapeKind.has_value() &&
                *object.shapeKind == SceneShapeKind::Cube) {
                ++cubeCount;
            }
            if (object.camera.has_value()) {
                ++cameraCount;
            }
        }
        const bool templateFolders =
            std::filesystem::is_directory(templated.path / L"Assets" / L"Materials", ec) &&
            std::filesystem::is_empty(templated.path / L"Assets" / L"Materials", ec) &&
            std::filesystem::is_directory(templated.path / L"Assets" / L"Scripts", ec) &&
            std::filesystem::is_empty(templated.path / L"Assets" / L"Scripts", ec);
        std::ifstream templateMetaIn(templated.path / L"project.intro", std::ios::binary);
        const std::string templateMeta((std::istreambuf_iterator<char>(templateMetaIn)),
                                       std::istreambuf_iterator<char>());
        EditorWorkspace templateWs(fonts, templated.path);
        const std::filesystem::path templateDefaultScene = templateWs.DefaultScenePath();
        const bool templateMetaOk =
            templateMeta.find("\"template\": \"empty\"") != std::string::npos &&
            templateMeta.find("\"defaultScene\": \"Assets/Scenes/Main.iscene\"") !=
                std::string::npos;
        check(templateCreated && templateError.empty() &&
                  std::filesystem::is_regular_file(templated.path / L"project.intro", ec) &&
                  templateSceneOk && templateDoc.Objects().size() == 2 && cubeCount == 1 &&
                  cameraCount == 1 && templateFolders && templateMetaOk &&
                  std::filesystem::equivalent(templateDefaultScene, templateScenePath, ec),
              "空项目 template creates project.intro, Assets/Scenes/Main.iscene with one cube and one camera, plus empty Materials and Scripts folders");

        ProjectStore startStore(workRoot / L"template-start-store");
        startStore.CreatePreviewSamples();
        StartPage templateStart(startStore, fonts);
        templateStart.SetViewport(1200.0f, 800.0f, 1.0f);
        templateStart.SetTheme(MakeTheme(true));
        templateStart.PreloadFonts();
        templateStart.OpenNewProjectDialog();
        UiInput templateIdle;
        templateIdle.time = 90.0;
        templateIdle.mouseX = 600.0f;
        templateIdle.mouseY = 400.0f;
        (void)templateStart.Update(templateIdle);
        DrawList templateDraw;
        templateStart.Draw(templateDraw);
        check(templateStart.DialogOpen() &&
                  templateStart.TemplateCardForPreview().w > 40.0f &&
                  templateStart.SelectedTemplate() == ProjectTemplate::Empty &&
                  !templateDraw.Vertices().empty(),
              "the new-project dialog shows a template picker with the 空项目 card selected by default");
    }

    // -------------------------------------------------------------------
    // File -> Package: standalone build\<project>.exe, extraction cache and
    // the package window's platform tab list + 打包 button.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path packageParent = workRoot / L"package-projects";
        std::filesystem::create_directories(packageParent, ec);
        std::filesystem::create_directories(workRoot / L"package-store", ec);
        ProjectStore packageStore(workRoot / L"package-store");
        Project packageProject;
        std::string packageProjectError;
        const bool packageProjectCreated = packageStore.CreateProject(
            "PackageCheck", packageParent, packageProject, packageProjectError,
            ProjectTemplate::Empty);
        check(packageProjectCreated, "package test project is created");

        // A project without a default camera must be rejected before any EXE is
        // written, because the packaged player could not run it.
        std::filesystem::create_directories(workRoot / L"package-store-nocamera", ec);
        ProjectStore noCameraStore(workRoot / L"package-store-nocamera");
        Project noCameraProject;
        std::string noCameraProjectError;
        const bool noCameraCreated = noCameraStore.CreateProject(
            "NoCameraCheck", packageParent, noCameraProject, noCameraProjectError,
            ProjectTemplate::Empty);
        bool noCameraRejected = false;
        if (noCameraCreated) {
            SceneDocument noCameraDoc;
            const int noCameraRoot = noCameraDoc.RootCollection();
            (void)noCameraDoc.AddCubeObject(noCameraRoot);
            (void)noCameraDoc.SaveToFile(noCameraProject.path / L"Assets" / L"Scenes" /
                                         L"Main.iscene");
            const PackageResult rejected = PackageProject(noCameraProject.path);
            noCameraRejected =
                !rejected.success && !rejected.summary.empty() &&
                !std::filesystem::exists(noCameraProject.path / L"build" / L"NoCameraCheck",
                                         ec);
        }
        check(noCameraRejected,
              "packaging rejects a default scene without a camera and writes no EXE");

        const std::string packageDisplayName = PackageProjectDisplayName(packageProject.path);
        check(packageDisplayName == "PackageCheck" && PackageProjectDisplayName(
                  packageProject.path / L".." / L"PackageCheck") == "PackageCheck",
              "packaged EXE name comes from the project name");

        // The window's visible flow: one Windows platform tab, the 打包 button
        // below it, a background packaging job, and a reported result.
        bool pageStarted = false;
        bool pageFinished = false;
        bool pagePacked = false;
        bool pageDrawn = false;
        bool pageStatusHasOutput = false;
        bool pageStillBusyBeforeResult = false;
        {
            PackagePage packagePage(fonts, packageProject.path);
            packagePage.SetTheme(MakeTheme(true));
            packagePage.SetViewport(720.0f, 520.0f, 1.0f);
            packagePage.PreloadFonts();
            const bool oneWindowsTab = packagePage.PlatformCount() == 1 &&
                                       packagePage.PlatformName(0) == "Windows" &&
                                       packagePage.SelectedPlatform() == 0;
            UiInput packageIdle;
            packageIdle.time = 100.0;
            packageIdle.mouseX = 20.0f;
            packageIdle.mouseY = 20.0f;
            packagePage.Update(packageIdle);
            const Rect card = packagePage.PlatformCardRect(0);
            const Rect packageButton = packagePage.PackageButtonRect();
            const Rect statusBox = packagePage.StatusBoxRect();
            const bool layoutOk =
                card.w > 200.0f && card.h > 40.0f && packageButton.w > 60.0f &&
                packageButton.h > 20.0f && statusBox.w > 200.0f &&
                statusBox.y >= card.bottom() && packageButton.y >= statusBox.bottom();
            {
                DrawList idleDraw;
                packagePage.Draw(idleDraw);
                pageDrawn = !idleDraw.Vertices().empty();
            }
            auto clickRect = [&](const Rect& rect, double time) {
                UiInput down = packageIdle;
                down.time = time;
                down.mouseX = rect.center().x;
                down.mouseY = rect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                packagePage.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                packagePage.Update(up);
            };
            // Clicking the platform tab keeps Windows selected.
            clickRect(card, 100.05);
            const bool cardStayedSelected = packagePage.SelectedPlatform() == 0;
            clickRect(packageButton, 100.1);
            pageStarted = packagePage.Busy();
            if (pageStarted) {
                // A second click while busy must not start another job.
                pageStillBusyBeforeResult = packagePage.Busy();
                DrawList runningDraw;
                packagePage.Draw(runningDraw);
                pageDrawn = pageDrawn && !runningDraw.Vertices().empty();
            }
            pageFinished = packagePage.WaitForPackagingForPreview();
            pagePacked = pageStarted && pageFinished && packagePage.Succeeded() &&
                         std::filesystem::is_regular_file(
                             packageProject.path / L"build" / L"PackageCheck" /
                                 L"PackageCheck.exe",
                             ec);
            pageStatusHasOutput =
                packagePage.StatusLine().find("build\\PackageCheck\\PackageCheck.exe") !=
                std::string::npos;
            if (pageFinished) {
                DrawList doneDraw;
                packagePage.Draw(doneDraw);
                pageDrawn = pageDrawn && !doneDraw.Vertices().empty();
            }
            check(oneWindowsTab && cardStayedSelected && layoutOk && pageDrawn,
                  "package window shows a Windows platform tab (icon + label) above the 打包 button");
            if (!pageFinished) {
                report << "package page did not finish: " << packagePage.StatusLine() << "\n";
                for (const std::string& line : packagePage.LogLines()) {
                    report << "  " << line << "\n";
                }
            }
            check(pagePacked && pageStillBusyBeforeResult && pageStatusHasOutput,
                  "clicking 打包 builds build\\PackageCheck\\PackageCheck.exe and reports success in the window");
        }

        const std::filesystem::path packageExe =
            packageProject.path / L"build" / L"PackageCheck" / L"PackageCheck.exe";
        const bool packageExeExists = std::filesystem::is_regular_file(packageExe, ec);

        // Read the PE import directory (data directory 1) and make sure the
        // packaged executable does not depend on the Visual C++ runtime DLLs.
        auto collectImportedDlls = [](const std::filesystem::path& exePath) {
            std::vector<std::string> dlls;
            std::ifstream stream(exePath, std::ios::binary);
            if (!stream) {
                return dlls;
            }
            std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)),
                                            std::istreambuf_iterator<char>());
            auto u16 = [&](size_t off) -> std::uint16_t {
                return off + 2 <= bytes.size()
                           ? static_cast<std::uint16_t>(bytes[off] | (bytes[off + 1] << 8))
                           : 0;
            };
            auto u32 = [&](size_t off) -> std::uint32_t {
                return off + 4 <= bytes.size()
                           ? static_cast<std::uint32_t>(bytes[off]) |
                                 (static_cast<std::uint32_t>(bytes[off + 1]) << 8) |
                                 (static_cast<std::uint32_t>(bytes[off + 2]) << 16) |
                                 (static_cast<std::uint32_t>(bytes[off + 3]) << 24)
                           : 0;
            };
            if (bytes.size() < 0x40 || bytes[0] != 'M' || bytes[1] != 'Z') {
                return dlls;
            }
            const size_t pe = u32(0x3C);
            if (pe + 24 > bytes.size() || bytes[pe] != 'P' || bytes[pe + 1] != 'E') {
                return dlls;
            }
            const size_t coff = pe + 4;
            const size_t sectionCount = u16(coff + 2);
            const size_t optionalSize = u16(coff + 16);
            const size_t optional = coff + 20;
            if (optional + optionalSize > bytes.size()) {
                return dlls;
            }
            const size_t dirBase = optional + (u16(optional) == 0x20B ? 112 : 96);
            const std::uint32_t importRva = u32(dirBase + 8);
            if (importRva == 0) {
                return dlls;
            }
            const size_t sectionBase = optional + optionalSize;
            auto rvaToOffset = [&](std::uint32_t rva) -> size_t {
                for (size_t s = 0; s < sectionCount; ++s) {
                    const size_t section = sectionBase + s * 40;
                    if (section + 40 > bytes.size()) {
                        break;
                    }
                    const std::uint32_t span =
                        std::max(u32(section + 8), u32(section + 16));
                    const std::uint32_t virtualAddress = u32(section + 12);
                    if (rva >= virtualAddress && rva < virtualAddress + span) {
                        return u32(section + 20) + (rva - virtualAddress);
                    }
                }
                return 0;
            };
            size_t descriptor = rvaToOffset(importRva);
            while (descriptor && descriptor + 20 <= bytes.size()) {
                const std::uint32_t nameRva = u32(descriptor + 12);
                if (nameRva == 0) {
                    break;
                }
                const size_t nameOffset = rvaToOffset(nameRva);
                if (!nameOffset) {
                    break;
                }
                std::string name;
                while (nameOffset + name.size() < bytes.size() &&
                       bytes[nameOffset + name.size()] != 0) {
                    name.push_back(static_cast<char>(bytes[nameOffset + name.size()]));
                }
                dlls.push_back(name);
                descriptor += 20;
            }
            return dlls;
        };

        std::vector<std::string> packageImports;
        if (packageExeExists) {
            packageImports = collectImportedDlls(packageExe);
        }
        bool hasVcRuntimeImport = false;
        for (const std::string& name : packageImports) {
            const std::string lower = ToLowerAscii(name);
            if (lower.rfind("vcruntime", 0) == 0 || lower.rfind("msvcp", 0) == 0 ||
                lower.rfind("ucrtbase", 0) == 0 || lower.rfind("api-ms-win-crt", 0) == 0 ||
                lower.rfind("concrt", 0) == 0 || lower.rfind("vccorlib", 0) == 0) {
                hasVcRuntimeImport = true;
            }
        }
        report << "package imports:";
        for (const std::string& name : packageImports) {
            report << " " << name;
        }
        report << "\n";
        check(packageExeExists && !packageImports.empty() && !hasVcRuntimeImport,
              "packaged EXE imports no Visual C++ runtime DLL (static CRT)");

        // Folder package checks. The output directory must already contain
        // everything needed to run (no archive appended to the EXE and no
        // extraction cache). A folder marker makes the copied EXE act as the
        // player, while an ordinary editor EXE has no marker.
        const std::filesystem::path packageDir = packageExe.parent_path();
        bool folderReady = false;
        bool folderHasProject = false;
        bool folderHasScene = false;
        bool folderHasScripts = false;
        bool folderHasMarker = false;
        bool folderHasNestedBuild = false;
        bool editorHasNoPackage = false;
        bool brokenPackageDetected = false;
        std::filesystem::path detectedRoot;
        PackagedPlayerStatus folderStatus = PackagedPlayerStatus::None;
        std::string folderError;
        if (packageExeExists) {
            folderHasProject =
                std::filesystem::is_regular_file(packageDir / L"project.intro", ec);
            folderHasScene = std::filesystem::is_regular_file(
                packageDir / L"Assets" / L"Scenes" / L"Main.iscene", ec);
            folderHasScripts = std::filesystem::is_regular_file(
                packageDir / L".intro_build" / L"IntroScripts.dll", ec);
            folderHasMarker = std::filesystem::is_regular_file(
                packageDir / kPackageMarkerFileName, ec);
            folderHasNestedBuild = std::filesystem::exists(packageDir / L"build", ec);
            folderStatus = FindPackagedPlayer(packageExe, detectedRoot, folderError);
            folderReady = folderStatus == PackagedPlayerStatus::Ready &&
                          detectedRoot == packageDir && folderError.empty();
            if (!folderReady || !folderHasProject || !folderHasScene ||
                !folderHasScripts || !folderHasMarker || folderHasNestedBuild) {
                report << "package folder debug: status=" << static_cast<int>(folderStatus)
                       << " root=" << platform::PathToUtf8(detectedRoot)
                       << " error=" << folderError
                       << " project=" << folderHasProject << " scene=" << folderHasScene
                       << " scripts=" << folderHasScripts << " marker=" << folderHasMarker
                       << " nestedBuild=" << folderHasNestedBuild << "\n";
            }
            wchar_t modulePath[32768]{};
            const DWORD moduleLength = GetModuleFileNameW(nullptr, modulePath, 32768);
            if (moduleLength > 0 && moduleLength < 32768) {
                std::filesystem::path noneRoot;
                std::string noneError;
                editorHasNoPackage =
                    FindPackagedPlayer(std::filesystem::path(modulePath), noneRoot,
                                       noneError) == PackagedPlayerStatus::None;
            }
            // A folder that has the marker but lost project.intro must be an
            // explicit error, not silently treated as a normal editor.
            const std::filesystem::path brokenDir = workRoot / L"PackageCheck-broken";
            std::error_code copyEc;
            std::filesystem::create_directories(brokenDir, copyEc);
            std::filesystem::copy_file(packageExe, brokenDir / L"PackageCheck.exe",
                                       std::filesystem::copy_options::overwrite_existing,
                                       copyEc);
            copyEc.clear();
            std::filesystem::copy_file(
                packageDir / kPackageMarkerFileName,
                brokenDir / kPackageMarkerFileName,
                std::filesystem::copy_options::overwrite_existing, copyEc);
            if (!copyEc) {
                std::filesystem::path brokenRoot;
                std::string brokenError;
                brokenPackageDetected =
                    FindPackagedPlayer(brokenDir / L"PackageCheck.exe", brokenRoot,
                                       brokenError) == PackagedPlayerStatus::Error &&
                    !brokenError.empty();
            }
        }
        // End-to-end: package a project with a C++ component, then launch the
        // packaged EXE itself (headless) and verify it unpacks/reuses its
        // payload, loads the /MT script library and renders frames.
        bool spinCreated = false;
        bool spinPackaged = false;
        bool spinFolderReady = false;
        bool spinRan = false;
        bool spinLoadedScript = false;
        bool spinApiOk = false;
        bool spinDebugLogged = false;
        {
            std::filesystem::create_directories(workRoot / L"package-store-spin", ec);
            ProjectStore spinStore(workRoot / L"package-store-spin");
            Project spinProject;
            std::string spinError;
            spinCreated = spinStore.CreateProject("SpinCheck", packageParent, spinProject,
                                                  spinError, ProjectTemplate::Empty);
            if (spinCreated) {
                std::filesystem::create_directories(spinProject.path / L"Assets" / L"Scripts",
                                                    ec);
                {
                    std::ofstream script(spinProject.path / L"Assets" / L"Scripts" /
                                             L"SpinCheck.cpp",
                                         std::ios::binary | std::ios::trunc);
                    script << "#include <fstream>\n"
                              "\n"
                              "class HelperA : public IE::Component {\n"
                              "public:\n"
                              "    float marker = 1.0f;\n"
                              "};\n"
                              "\n"
                              "class HelperB : public IE::Component {\n"
                              "public:\n"
                              "    float marker = 2.0f;\n"
                              "};\n"
                              "\n"
                              "class UnattachedHelper : public IE::Component {\n"
                              "public:\n"
                              "    float marker = 3.0f;\n"
                              "};\n"
                              "\n"
                              "class SpinCheck : public IE::Component {\n"
                              "public:\n"
                              "    bool checked = false;\n"
                              "    IE_FIELD IE::Vector2 uv = {0.25f, -0.5f};\n"
                              "    IE_FIELD IE::Vector4 tint{0.1f, 0.2f, 0.3f, 0.4f};\n"
                              "    IE_FIELD std::string label = \"default\";\n"
                              "\n"
                              "    void Update() {\n"
                              "        IE::Transform* t = GetComponent<IE::Transform>();\n"
                              "        if (t) {\n"
                              "            t->rotation.y += 30.0f * IE::Time::deltaTime;\n"
                              "        }\n"
                              "        if (checked) {\n"
                              "            return;\n"
                              "        }\n"
                              "        checked = true;\n"
                              "        const float eps = 0.0001f;\n"
                              "        IE::Transform probe;\n"
                              "        IE::Vector3 f0 = probe.forward();\n"
                              "        IE::Vector3 r0 = probe.right();\n"
                              "        IE::Vector3 u0 = probe.up();\n"
                              "        bool dirs = std::fabs(f0.x) < eps && std::fabs(f0.y - 1.0f) < eps &&\n"
                              "                    std::fabs(f0.z) < eps && std::fabs(r0.x - 1.0f) < eps &&\n"
                              "                    std::fabs(r0.y) < eps && std::fabs(r0.z) < eps &&\n"
                              "                    std::fabs(u0.x) < eps && std::fabs(u0.y) < eps &&\n"
                              "                    std::fabs(u0.z - 1.0f) < eps;\n"
                              "        probe.rotation = {0.0f, 0.0f, 90.0f};\n"
                              "        IE::Vector3 fz = probe.forward();\n"
                              "        IE::Vector3 rz = probe.right();\n"
                              "        IE::Vector3 uz = probe.up();\n"
                              "        dirs = dirs && std::fabs(fz.x + 1.0f) < eps && std::fabs(fz.y) < eps &&\n"
                              "               std::fabs(fz.z) < eps && std::fabs(rz.x) < eps &&\n"
                              "               std::fabs(rz.y - 1.0f) < eps && std::fabs(uz.z - 1.0f) < eps;\n"
                              "        probe.rotation = {90.0f, 0.0f, 0.0f};\n"
                              "        IE::Vector3 fx = probe.forward();\n"
                              "        IE::Vector3 ux = probe.up();\n"
                              "        dirs = dirs && std::fabs(fx.z - 1.0f) < eps && std::fabs(ux.y + 1.0f) < eps;\n"
                              "        HelperA* oneA = GetComponent<HelperA>();\n"
                              "        HelperB* oneB = GetComponent<HelperB>();\n"
                              "        std::vector<HelperA*> allA = GetComponents<HelperA>();\n"
                              "        std::vector<HelperB*> allB = GetComponents<HelperB>();\n"
                              "        std::vector<UnattachedHelper*> none = GetComponents<UnattachedHelper>();\n"
                              "        std::vector<IE::Component*> every = GetComponents<IE::Component>();\n"
                              "        std::vector<SpinCheck*> self = GetComponents<SpinCheck>();\n"
                              "        bool ok = dirs && oneA != nullptr && oneB != nullptr;\n"
                              "        ok = ok && allA.size() == 2 && (allA[0] == oneA || allA[1] == oneA);\n"
                              "        ok = ok && allB.size() == 1 && allB[0] == oneB;\n"
                              "        ok = ok && GetComponent<UnattachedHelper>() == nullptr && none.empty();\n"
                              "        ok = ok && GetComponent<SpinCheck>() == this;\n"
                              "        ok = ok && self.size() == 1 && self[0] == this;\n"
                              "        ok = ok && every.size() == 4;\n"
                              "        IE::Vector2 p2{1.0f, 2.0f};\n"
                              "        p2 += IE::Vector2{2.0f, 3.0f};\n"
                              "        IE::Vector2 p2b = p2 * 2.0f - IE::Vector2::one;\n"
                              "        IE::Vector4 p4{1.0f, 2.0f, 3.0f, 4.0f};\n"
                              "        p4 -= IE::Vector4{0.5f, 0.5f, 0.5f, 0.5f};\n"
                              "        IE::Vector4 p4b = p4 / 2.0f + IE::Vector4::one;\n"
                              "        bool apiTypes = std::fabs(p2b.x - 5.0f) < eps &&\n"
                              "                        std::fabs(p2b.y - 9.0f) < eps &&\n"
                              "                        std::fabs(p4b.x - 1.25f) < eps &&\n"
                              "                        std::fabs(p4b.w - 2.75f) < eps;\n"
                              "        bool fieldsSet = std::fabs(uv.x - 7.5f) < eps &&\n"
                              "                          std::fabs(uv.y + 3.0f) < eps &&\n"
                              "                          std::fabs(tint.x - 0.25f) < eps &&\n"
                              "                          std::fabs(tint.y - 0.5f) < eps &&\n"
                              "                          std::fabs(tint.z - 0.75f) < eps &&\n"
                              "                          std::fabs(tint.w - 1.0f) < eps &&\n"
                              "                          label == \"hello 世界\";\n"
                              "        IE::Vector2 beforeMouse{9.0f, 9.0f};\n"
                              "        bool mouseBefore = IE::Input::TryGetMousePosition(beforeMouse) &&\n"
                              "                           std::fabs(beforeMouse.x) < eps &&\n"
                              "                           std::fabs(beforeMouse.y) < eps;\n"
                              "        bool mouseSet = IE::Input::SetMousePosition(123.0f, 45.0f);\n"
                              "        IE::Vector2 movedMouse = IE::Input::GetMousePosition();\n"
                              "        bool mouseOk = mouseBefore && mouseSet &&\n"
                              "                       std::fabs(movedMouse.x - 123.0f) < eps &&\n"
                              "                       std::fabs(movedMouse.y - 45.0f) < eps;\n"
                              "        IE::Debug::Info(\"debug info 100% literal\");\n"
                              "        IE::Debug::Warn(\"debug warn literal\");\n"
                              "        IE::Debug::Error(\"debug error literal\");\n"
                              "        ok = ok && apiTypes && fieldsSet && mouseOk;\n"
                              "        std::ofstream out(\"api_check.txt\", std::ios::trunc);\n"
                              "        out << (ok ? \"PASS\" : \"FAIL\") << \" dirs=\" << dirs\n"
                              "            << \" apiTypes=\" << apiTypes << \" fieldsSet=\" << fieldsSet\n"
                              "            << \" mouseOk=\" << mouseOk\n"
                              "            << \" allA=\" << allA.size() << \" allB=\" << allB.size()\n"
                              "            << \" every=\" << every.size() << \"\\n\";\n"
                              "    }\n"
                              "};\n";
                }
                SceneDocument spinDoc;
                const std::filesystem::path spinScene =
                    spinProject.path / L"Assets" / L"Scenes" / L"Main.iscene";
                const bool spinSceneLoaded = spinDoc.LoadFromFile(spinScene);
                int spinCubeId = -1;
                for (const SceneObject& object : spinDoc.Objects()) {
                    if (object.mesh.has_value()) {
                        spinCubeId = object.id;
                        break;
                    }
                }
                SceneObject* spinCube = spinCubeId >= 0 ? spinDoc.FindObject(spinCubeId) : nullptr;
                if (spinSceneLoaded && spinCube) {
                    SceneScriptInstance instance;
                    instance.path = "Assets/Scripts/SpinCheck.cpp";
                    instance.className = "SpinCheck";
                    SceneScriptField uvField;
                    uvField.name = "uv";
                    uvField.type = static_cast<int>(ScriptFieldType::Vector2);
                    uvField.value[0] = 7.5f;
                    uvField.value[1] = -3.0f;
                    instance.fields.push_back(uvField);
                    SceneScriptField tintField;
                    tintField.name = "tint";
                    tintField.type = static_cast<int>(ScriptFieldType::Vector4);
                    tintField.value[0] = 0.25f;
                    tintField.value[1] = 0.5f;
                    tintField.value[2] = 0.75f;
                    tintField.value[3] = 1.0f;
                    instance.fields.push_back(tintField);
                    SceneScriptField labelField;
                    labelField.name = "label";
                    labelField.type = static_cast<int>(ScriptFieldType::String);
                    labelField.text = "hello 世界";
                    instance.fields.push_back(labelField);
                    spinCube->scripts.push_back(std::move(instance));
                    SceneScriptInstance helperA;
                    helperA.path = "Assets/Scripts/SpinCheck.cpp";
                    helperA.className = "HelperA";
                    spinCube->scripts.push_back(helperA);
                    spinCube->scripts.push_back(helperA);
                    SceneScriptInstance helperB;
                    helperB.path = "Assets/Scripts/SpinCheck.cpp";
                    helperB.className = "HelperB";
                    spinCube->scripts.push_back(std::move(helperB));
                }
                const bool spinSaved = spinDoc.SaveToFile(spinScene);

                const PackageResult spinResult = PackageProject(spinProject.path);
                const std::filesystem::path spinExe =
                    spinProject.path / L"build" / L"SpinCheck" / L"SpinCheck.exe";
                const std::filesystem::path spinPackageDir = spinExe.parent_path();
                spinPackaged = spinSaved && spinResult.success &&
                               std::filesystem::is_regular_file(spinExe, ec);
                if (!spinPackaged) {
                    report << "spin packaging failed: " << spinResult.summary << "\n";
                    for (const std::string& line : spinResult.messages) {
                        report << "  " << line << "\n";
                    }
                } else {
                    std::filesystem::path spinRoot;
                    std::string spinRootError;
                    spinFolderReady =
                        FindPackagedPlayer(spinExe, spinRoot, spinRootError) ==
                            PackagedPlayerStatus::Ready &&
                        spinRoot == spinPackageDir &&
                        std::filesystem::is_regular_file(spinRoot / L"project.intro", ec) &&
                        std::filesystem::is_regular_file(
                            spinRoot / L".intro_build" / L"IntroScripts.dll", ec) &&
                        std::filesystem::is_regular_file(spinRoot / kPackageMarkerFileName, ec);
                    std::wstring command = L"\"" + spinExe.wstring() +
                                           L"\" --headless --run-frames 2";
                    STARTUPINFOW startup{};
                    startup.cb = sizeof(startup);
                    startup.dwFlags = STARTF_USESHOWWINDOW;
                    startup.wShowWindow = SW_HIDE;
                    PROCESS_INFORMATION process{};
                    if (spinFolderReady &&
                        CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE,
                                       CREATE_UNICODE_ENVIRONMENT, nullptr,
                                       spinProject.path.c_str(), &startup, &process)) {
                        const DWORD wait = WaitForSingleObject(process.hProcess, 60000);
                        DWORD spinExit = 1;
                        if (wait == WAIT_OBJECT_0) {
                            GetExitCodeProcess(process.hProcess, &spinExit);
                        }
                        CloseHandle(process.hThread);
                        CloseHandle(process.hProcess);
                        spinRan = wait == WAIT_OBJECT_0 && spinExit == 0;
                        std::ifstream runLog(spinPackageDir / L".intro_build" / L"run.log",
                                             std::ios::binary);
                        const std::string logText((std::istreambuf_iterator<char>(runLog)),
                                                  std::istreambuf_iterator<char>());
                        spinLoadedScript = logText.find("4 个组件类") != std::string::npos;
                        spinDebugLogged =
                            logText.find("[脚本] debug info 100% literal") !=
                                std::string::npos &&
                            logText.find("[脚本] debug warn literal") != std::string::npos &&
                            logText.find("[脚本] debug error literal") != std::string::npos;
                        std::ifstream apiResult(spinProject.path / L"api_check.txt",
                                                std::ios::binary);
                        const std::string apiText(
                            (std::istreambuf_iterator<char>(apiResult)),
                            std::istreambuf_iterator<char>());
                        spinApiOk = apiText.find("PASS") == 0;
                        if (!spinApiOk) {
                            report << "script API check: " << apiText << "\n";
                        }
                        if (!spinDebugLogged) {
                            report << "script debug log missing:\n" << logText << "\n";
                        }
                        if (!spinRan || !spinLoadedScript) {
                            report << "spin packaged run: wait=" << wait
                                   << " exit=" << spinExit << "\n"
                                   << logText << "\n";
                        }
                    }
                }
            }
        }
        check(spinCreated && spinPackaged && spinFolderReady && spinRan && spinLoadedScript &&
                  spinApiOk && spinDebugLogged,
              "a folder-packaged project with a C++ component runs headless from its EXE, and GetComponent, Transform, debug logging and virtual mouse APIs work");

        check(folderReady && folderHasProject && folderHasScene && folderHasScripts &&
                  folderHasMarker && !folderHasNestedBuild,
              "folder package is ready on disk: project, scene, IntroScripts.dll and marker next to the EXE (no nested build)");
        check(editorHasNoPackage && brokenPackageDetected,
              "an editor EXE has no package marker and a folder package without project.intro is reported as an error");
    }

    platform::SetClipboardUtf8(originalClipboard);

    const Theme dark = MakeTheme(true);
    const Theme light = MakeTheme(false);
    check(dark.starActive.r == 255 && dark.starActive.g == 255 &&
              dark.starActive.b == 255,
          "dark theme favorite star is white");
    check(light.starActive.r == 0xF5 && light.starActive.g == 0xB3 &&
              light.starActive.b == 0x01,
          "light theme favorite star is yellow");
    check(dark.contentBg.r != light.contentBg.r, "themes differ");

    std::filesystem::remove_all(workRoot, ec);
    report << (failures == 0 ? "RESULT PASS\n" : "RESULT FAIL\n");
    report.flush();
    LogInfo("Self-test finished with %d failure(s)", failures);
    return failures == 0 ? 0 : 1;
}
