// RunPreview: material, settings, image-picker, Add, and Package window capture.
    // Material blueprint: GPU-rendered PBR preview, node inspector and bakes.
    auto setupDefaultMaterial = [](EditorWorkspace& workspace) {
        if (MaterialEditor* editor = workspace.MaterialPanel(workspace.PanelIdAt(0))) {
            // Previews show the built-in 烤铜釉 sample; a real fresh editor
            // starts empty and only loads a material the user opens.
            editor->ResetToDefaultForPreview();
        }
    };
    EditorSceneSpec materialGraphDark;
    materialGraphDark.filename = "scene-material-nodes-dark.png";
    materialGraphDark.panels = {PanelType::MaterialGraph};
    materialGraphDark.mouseX = 0.0f;
    materialGraphDark.mouseY = 0.0f;
    materialGraphDark.setup = setupDefaultMaterial;
    editorScenes.push_back(materialGraphDark);

    EditorSceneSpec materialGraphLight;
    materialGraphLight.filename = "scene-material-nodes-light.png";
    materialGraphLight.dark = false;
    materialGraphLight.panels = {PanelType::MaterialGraph};
    materialGraphLight.mouseX = 0.0f;
    materialGraphLight.mouseY = 0.0f;
    materialGraphLight.setup = setupDefaultMaterial;
    editorScenes.push_back(materialGraphLight);

    EditorSceneSpec materialGraphRamp;
    materialGraphRamp.filename = "scene-material-nodes-ramp-dark.png";
    materialGraphRamp.panels = {PanelType::MaterialGraph};
    materialGraphRamp.mouseX = 0.0f;
    materialGraphRamp.mouseY = 0.0f;
    materialGraphRamp.setup = [](EditorWorkspace& workspace) {
        if (MaterialEditor* editor = workspace.MaterialPanel(workspace.PanelIdAt(0))) {
            editor->ResetToDefaultForPreview();
            (void)editor->SelectNodeForPreview(material::NodeType::ColorRamp);
        }
    };
    editorScenes.push_back(materialGraphRamp);

    EditorSceneSpec materialGraphBake;
    materialGraphBake.filename = "scene-material-nodes-bake-dark.png";
    materialGraphBake.panels = {PanelType::MaterialGraph};
    materialGraphBake.mouseX = 0.0f;
    materialGraphBake.mouseY = 0.0f;
    materialGraphBake.setup = setupDefaultMaterial;
    materialGraphBake.beforeRender = [&](EditorPage& page) {
        MaterialEditor* editor = page.Workspace().MaterialPanel(page.Workspace().PanelIdAt(0));
        if (!editor) {
            report << "FAIL material bake preview: no material editor\n";
            ++failures;
            return;
        }
        editor->SetRightTabForPreview(1);
        std::string bakeError;
        if (!editor->RunBakeForPreview(&bakeError)) {
            report << "FAIL material bake preview: " << bakeError << "\n";
            ++failures;
            return;
        }
        std::error_code bakeEc;
        const std::filesystem::path bakeOut = outputDir / "material-bake";
        std::filesystem::create_directories(bakeOut, bakeEc);
        for (const std::string& file : editor->BakeFiles()) {
            const std::filesystem::path source = platform::PathFromUtf8(file);
            const std::filesystem::path target = bakeOut / source.filename();
            std::filesystem::copy_file(source, target,
                                       std::filesystem::copy_options::overwrite_existing, bakeEc);
            if (bakeEc) {
                report << "FAIL material bake output copy: " << file << "\n";
                ++failures;
            }
        }
        report << "material bake: " << editor->BakeFiles().size() << " PNG map(s), 1024 px, "
               << editor->BakeMessage() << "\n";
    };
    editorScenes.push_back(materialGraphBake);

    auto setupImageMaterial = [](EditorWorkspace& workspace) {
        MaterialEditor* editor = workspace.MaterialPanel(workspace.PanelIdAt(0));
        if (!editor) {
            return;
        }
        editor->ResetToDefaultForPreview();
        int principledId = -1;
        for (const material::GraphNode& node : editor->GraphData().nodes) {
            if (node.type == material::NodeType::Principled) {
                principledId = node.id;
            }
        }
        const int imageId =
            editor->AddNodeForPreview(material::NodeType::Image, 238.0f, 292.0f);
        if (imageId >= 0 && principledId >= 0) {
            (void)editor->SetNodeImagePathForPreview(imageId, "Textures/starfall_weave.png");
            (void)editor->ConnectForPreview(imageId, 0, principledId, 0);
            (void)editor->ConnectForPreview(imageId, 1, principledId, 2);
            (void)editor->SelectNodeById(imageId);
        }
    };

    EditorSceneSpec materialGraphImage;
    materialGraphImage.filename = "scene-material-image-dark.png";
    materialGraphImage.panels = {PanelType::MaterialGraph};
    materialGraphImage.mouseX = 0.0f;
    materialGraphImage.mouseY = 0.0f;
    materialGraphImage.setup = setupImageMaterial;
    editorScenes.push_back(materialGraphImage);

    const bool materialOnlyPreview = std::getenv("INTRO_MATERIAL_PREVIEW_ONLY") != nullptr;
    for (const EditorSceneSpec& scene : editorScenes) {
        if (materialOnlyPreview && scene.filename.rfind("scene-material", 0) != 0) {
            continue;
        }
        const Theme theme = MakeTheme(scene.dark);
        if (!RenderEditorScene(renderer, editorFonts, editorPage, theme, scene,
                               workspaceProject, outputDir, report)) {
            ++failures;
        }
    }

    // The settings window is a separate top-level window; render its content at
    // its own default client size.
    renderer.Shutdown();
    // The Image Texture node's 选择图片… button opens this independent project
    // explorer window. Render its client page at the native window's default size.
    {
        FontAtlas pickerFonts;
        if (!pickerFonts.Load()) {
            report << "FAIL image picker font load\n";
            ++failures;
        } else {
            UiRenderer pickerRenderer(vulkan);
            if (!pickerRenderer.InitializeOffscreen({760, 540})) {
                report << "FAIL image picker offscreen renderer initialization\n";
                ++failures;
            } else {
                const Theme theme = MakeTheme(true);
                FilePicker imagePicker(pickerFonts);
                imagePicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
                imagePicker.SetTheme(theme);
                imagePicker.Open(FilePicker::Mode::ImageFile, workspaceProject,
                                 workspaceProject / L"Textures" / L"starfall_weave.png");
                UiInput idle;
                idle.time = 1.0;
                idle.mouseX = 300.0f;
                idle.mouseY = 330.0f;
                (void)imagePicker.Update(idle);
                DrawList pickerDraw;
                imagePicker.Draw(pickerDraw);
                const char* pickerFile = "scene-material-image-picker-dark.png";
                if (!pickerDraw.Vertices().empty() &&
                    pickerRenderer.RenderOffscreen(
                        pickerDraw, pickerFonts, theme.editorBg,
                        platform::PathToUtf8(outputDir / pickerFile))) {
                    report << "OK " << pickerFile << " (" << pickerDraw.Vertices().size()
                           << " vertices)\n";
                } else {
                    report << "FAIL " << pickerFile << " (render failed)\n";
                    ++failures;
                }
                pickerRenderer.Shutdown();
            }
        }
    }
    {
        FontAtlas settingsFonts;
        if (!settingsFonts.Load()) {
            report << "FAIL settings font load\n";
            ++failures;
        } else {
            UiRenderer settingsRenderer(vulkan);
            if (!settingsRenderer.InitializeOffscreen({760, 520})) {
                report << "FAIL settings offscreen renderer initialization\n";
                ++failures;
            } else {
                ShortcutManager previewShortcuts;
                SettingsPage settingsPage(settingsFonts, previewShortcuts);
                settingsPage.SetLanguage(CurrentLanguage());
                settingsPage.PreloadFonts();
                std::vector<SettingsSceneSpec> settingsScenes = {
                    {"settings-window-dark.png", true},
                    {"settings-window-light.png", false},
                    {"settings-window-interface-dark.png", true,
                     SettingsPage::Tab::Appearance},
                    {"settings-window-interface-light.png", false,
                     SettingsPage::Tab::Appearance},
                    {"settings-window-capture-dark.png", true,
                     SettingsPage::Tab::Shortcuts, 0,
                     static_cast<int>(ShortcutAction::Add)},
                };
                for (const SettingsSceneSpec& scene : settingsScenes) {
                    const Theme theme = MakeTheme(scene.dark);
                    if (!RenderSettingsScene(settingsRenderer, settingsFonts, settingsPage,
                                             previewShortcuts, theme, scene, outputDir,
                                             report)) {
                        ++failures;
                    }
                }
                settingsRenderer.Shutdown();
            }
        }
    }

    // The File -> Add window is another independent top-level window; render
    // its content offscreen at its default client size.
    {
        FontAtlas addFonts;
        if (!addFonts.Load()) {
            report << "FAIL add window font load\n";
            ++failures;
        } else {
            UiRenderer addRenderer(vulkan);
            if (!addRenderer.InitializeOffscreen({860, 560})) {
                report << "FAIL add window offscreen renderer initialization\n";
                ++failures;
            } else {
                auto renderAddScene = [&](const char* filename, bool dark,
                                          bool selectScript, bool openMenu) {
                    const Theme theme = MakeTheme(dark);
                    AddPage addPage(addFonts, workspaceProject);
                    addPage.SetTheme(theme);
                    addPage.SetViewport(860.0f, 560.0f, 1.0f);
                    addPage.PreloadFonts();
                    UiInput idle;
                    idle.time = 1.0;
                    idle.mouseX = 20.0f;
                    idle.mouseY = 20.0f;
                    (void)addPage.Update(idle);
                    if (selectScript) {
                        const Rect card = addPage.TypeCardRect(1);
                        UiInput down;
                        down.time = 1.1;
                        down.mouseX = card.center().x;
                        down.mouseY = card.center().y;
                        down.mouseDown = true;
                        down.mousePressed = true;
                        (void)addPage.Update(down);
                        UiInput up = down;
                        up.time = 1.15;
                        up.mouseDown = false;
                        up.mouseReleased = true;
                        (void)addPage.Update(up);
                        UiInput hover;
                        hover.time = 1.3;
                        hover.mouseX = card.center().x;
                        hover.mouseY = card.center().y;
                        (void)addPage.Update(hover);
                    }
                    if (openMenu) {
                        const Rect row = addPage.FolderRowRect(0);
                        UiInput rightDown;
                        rightDown.time = 1.4;
                        rightDown.mouseX = row.x + 90.0f;
                        rightDown.mouseY = row.center().y;
                        rightDown.mousePressedRight = true;
                        (void)addPage.Update(rightDown);
                        const Rect item = addPage.ContextMenuItemRect(
                            AddExplorerAction::NewFolder);
                        UiInput hover;
                        hover.time = 1.5;
                        hover.mouseX = item.center().x;
                        hover.mouseY = item.center().y;
                        (void)addPage.Update(hover);
                    }
                    DrawList addDraw;
                    addPage.Draw(addDraw);
                    const std::filesystem::path addPath = outputDir / filename;
                    if (!addRenderer.RenderOffscreen(addDraw, addFonts, theme.contentBg,
                                                     platform::PathToUtf8(addPath))) {
                        report << "FAIL " << filename << " (render failed)\n";
                        ++failures;
                        return;
                    }
                    report << "OK " << filename << " (" << addDraw.Vertices().size()
                           << " vertices)\n";
                };
                renderAddScene("add-dialog-dark.png", true, false, false);
                renderAddScene("add-dialog-light.png", false, true, false);
                renderAddScene("add-dialog-menu-dark.png", true, false, true);
                addRenderer.Shutdown();
            }
        }
    }

    // The File -> Package window content (Windows platform tab + 打包 button)
    // at its default 720x520 client size.
    {
        FontAtlas packageFonts;
        if (!packageFonts.Load()) {
            report << "FAIL package window font load\n";
            ++failures;
        } else {
            UiRenderer packageRenderer(vulkan);
            if (!packageRenderer.InitializeOffscreen({720, 520})) {
                report << "FAIL package window offscreen renderer initialization\n";
                ++failures;
            } else {
                auto renderPackageScene = [&](const char* filename, bool dark) {
                    const Theme theme = MakeTheme(dark);
                    PackagePage packagePage(packageFonts, workspaceProject);
                    packagePage.SetTheme(theme);
                    packagePage.SetViewport(720.0f, 520.0f, 1.0f);
                    packagePage.PreloadFonts();
                    UiInput idle;
                    idle.time = 2.0;
                    idle.mouseX = 40.0f;
                    idle.mouseY = 40.0f;
                    (void)packagePage.Update(idle);
                    DrawList packageDraw;
                    packagePage.Draw(packageDraw);
                    const std::filesystem::path packagePath = outputDir / filename;
                    if (!packageRenderer.RenderOffscreen(packageDraw, packageFonts,
                                                         theme.contentBg,
                                                         platform::PathToUtf8(packagePath))) {
                        report << "FAIL " << filename << " (render failed)\n";
                        ++failures;
                        return;
                    }
                    report << "OK " << filename << " ("
                           << packageDraw.Vertices().size() << " vertices)\n";
                };
                renderPackageScene("package-dialog-dark.png", true);
                renderPackageScene("package-dialog-light.png", false);
                packageRenderer.Shutdown();
            }
        }
    }
