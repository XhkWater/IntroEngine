// Appearance preferences and project templates.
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

        DrawList layerDraw;
        layerDraw.AddRect({0.0f, 0.0f, 8.0f, 8.0f}, Color{255, 255, 255, 255});
        {
            DrawLayerScope overlay(layerDraw, DrawLayer::Overlay);
            layerDraw.AddRect({1.0f, 1.0f, 8.0f, 8.0f}, Color{255, 255, 255, 255});
        }
        layerDraw.AddRect({2.0f, 2.0f, 8.0f, 8.0f}, Color{255, 255, 255, 255});
        const bool layerCommandsOk =
            layerDraw.Commands().size() == 3 &&
            layerDraw.Commands()[0].layer == DrawLayer::Base &&
            layerDraw.Commands()[1].layer == DrawLayer::Overlay &&
            layerDraw.Commands()[2].layer == DrawLayer::Base;
        check(layerCommandsOk,
              "DrawLayerScope places menus and popups in the overlay layer and restores the base layer");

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
            !std::filesystem::exists(templated.path / L"Assets" / L"Materials", ec) &&
            !std::filesystem::exists(templated.path / L"Materials", ec) &&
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
              "空项目 template creates project.intro, Assets/Scenes/Main.iscene with one cube and one camera, plus an empty Scripts folder and no Materials folder");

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
