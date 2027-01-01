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

        const Language previousLanguage = CurrentLanguage();
        const bool languageOk = [&]() {
            Language loaded = Language::English;
            const bool savedEnglish = SaveLanguagePreference(appearancePath, Language::English) &&
                                      LoadLanguagePreference(appearancePath, loaded) &&
                                      loaded == Language::English;
            ThemeMode keptMode = ThemeMode::Dark;
            const bool keptTheme =
                LoadThemePreference(appearancePath, keptMode) && keptMode == ThemeMode::System;
            SetCurrentLanguage(Language::English);
            const bool translated = std::string(Tr("帮助")) == "Help" &&
                                    std::string(ThemeModeLabel(ThemeMode::System)) ==
                                        "Follow System" &&
                                    std::string(LanguageLabel(Language::English)) == "English";
            SetCurrentLanguage(Language::Chinese);
            const bool chinese = std::string(Tr("帮助")) == "帮助" &&
                                 std::string(ThemeModeLabel(ThemeMode::System)) == "跟随系统";
            const bool savedChinese =
                SaveLanguagePreference(appearancePath, Language::Chinese) &&
                LoadLanguagePreference(appearancePath, loaded) &&
                loaded == Language::Chinese;
            return savedEnglish && keptTheme && translated && chinese && savedChinese;
        }();
        SetCurrentLanguage(previousLanguage);
        check(languageOk,
              "language preference persists alongside themeMode and translates UI labels");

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

        // 个性设置 → 界面: language dropdown (English / 简体中文) and translated labels.
        {
            const Language savedLanguage = CurrentLanguage();
            int languageChanges = 0;
            Language lastLanguage = Language::Chinese;
            themePage.onLanguageChanged = [&](Language language) {
                ++languageChanges;
                lastLanguage = language;
                themePage.SetLanguage(language);
                SetCurrentLanguage(language);
            };
            auto clickAt = [&](float x, float y, double t) {
                UiInput down = themeIdle;
                down.time = t;
                down.mouseX = x;
                down.mouseY = y;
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
            themePage.SetTab(SettingsPage::Tab::Appearance);
            (void)themePage.Update(themeIdle);
            const Rect dropdown = themePage.LanguageDropdownRect();
            clickAt(dropdown.center().x, dropdown.center().y, 81.0);
            (void)themePage.Update(themeIdle);
            const Rect englishOption = themePage.LanguageOptionRect(0);
            clickAt(englishOption.center().x, englishOption.center().y, 81.1);
            (void)themePage.Update(themeIdle);
            const bool englishPicked = languageChanges == 1 &&
                                       lastLanguage == Language::English &&
                                       themePage.CurrentLanguage() == Language::English &&
                                       std::string(Tr("界面")) == "Interface" &&
                                       std::string(ThemeModeLabel(ThemeMode::Dark)) == "Dark";
            clickAt(dropdown.center().x, dropdown.center().y, 81.2);
            (void)themePage.Update(themeIdle);
            const Rect chineseOption2 = themePage.LanguageOptionRect(1);
            clickAt(chineseOption2.center().x, chineseOption2.center().y, 81.3);
            (void)themePage.Update(themeIdle);
            const bool chinesePicked = languageChanges == 2 &&
                                       lastLanguage == Language::Chinese &&
                                       themePage.CurrentLanguage() == Language::Chinese &&
                                       std::string(Tr("界面")) == "界面";
            DrawList languageDraw;
            themePage.Draw(languageDraw);
            check(dropdown.w > 40.0f && englishOption.w > 20.0f &&
                      chineseOption2.w > 20.0f &&
                      englishPicked && chinesePicked && !languageDraw.Vertices().empty(),
                  "个性设置 界面分类 exposes a 语言 dropdown switching between English and 简体中文");
            SetCurrentLanguage(savedLanguage);
            themePage.SetLanguage(savedLanguage);
            themePage.onLanguageChanged = nullptr;
        }

        // Start page settings section: theme choices, language dropdown, and help page.
        {
            const Language savedLanguage = CurrentLanguage();
            ProjectStore settingsStore(workRoot / L"template-start-settings-store");
            settingsStore.CreatePreviewSamples();
            StartPage settingsStart(settingsStore, fonts);
            settingsStart.SetViewport(1200.0f, 800.0f, 1.0f);
            settingsStart.SetTheme(MakeTheme(true));
            settingsStart.PreloadFonts();
            std::string pickedTheme;
            Language pickedLanguage = Language::Chinese;
            settingsStart.onThemeSelectionChanged = [&](const std::string& selection) {
                pickedTheme = selection;
            };
            settingsStart.onLanguageChanged = [&](Language language) {
                pickedLanguage = language;
                settingsStart.SetLanguage(language);
                SetCurrentLanguage(language);
            };
            settingsStart.SetSection(Section::Settings);
            UiInput idle;
            idle.time = 82.0;
            idle.mouseX = 600.0f;
            idle.mouseY = 400.0f;
            (void)settingsStart.Update(idle);
            auto clickStart = [&](float x, float y, double t) {
                UiInput down = idle;
                down.time = t;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)settingsStart.Update(down);
                UiInput up = down;
                up.time = t + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)settingsStart.Update(up);
            };
            const Rect darkCard = settingsStart.ThemeOptionRect(2);
            clickStart(darkCard.center().x, darkCard.center().y, 82.1);
            const bool startThemePicked = pickedTheme == "dark" &&
                                          settingsStart.ThemeSelection() == "dark";
            const Rect startDropdown = settingsStart.LanguageDropdownRect();
            clickStart(startDropdown.center().x, startDropdown.center().y, 82.2);
            (void)settingsStart.Update(idle);
            const Rect startEnglish = settingsStart.LanguageOptionRect(0);
            clickStart(startEnglish.center().x, startEnglish.center().y, 82.3);
            const bool startLanguagePicked =
                pickedLanguage == Language::English &&
                settingsStart.CurrentLanguage() == Language::English &&
                std::string(Tr("主题")) == "Theme" && std::string(Tr("语言")) == "Language";
            DrawList settingsDraw;
            settingsStart.Draw(settingsDraw);
            settingsStart.SetSection(Section::Help);
            DrawList helpDraw;
            settingsStart.Draw(helpDraw);
            const std::string helpEmail = Tr("帮助邮箱：2292088327@qq.com");
            const bool helpOk =
                helpEmail.find("2292088327@qq.com") != std::string::npos &&
                !helpDraw.Vertices().empty();
            check(darkCard.w > 20.0f && startDropdown.w > 40.0f && startThemePicked &&
                      startLanguagePicked && !settingsDraw.Vertices().empty() && helpOk,
                  "起始页 设置 shows 主题 / 语言 options and 帮助 shows the support email");
            SetCurrentLanguage(savedLanguage);
            settingsStart.SetLanguage(savedLanguage);
        }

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
