namespace {

struct SceneSpec {
    std::string filename;
    bool dark = true;
    Section section = Section::Projects;
    bool newProjectDialog = false;
    bool gearMenu = false;
    std::string search;
    float mouseX = 640.0f;
    float mouseY = 400.0f;
    std::string menuProjectId;
    bool rowMenu = false;
    bool deleteConfirm = false;
};

struct EditorSceneSpec {
    std::string filename;
    bool dark = true;
    int openMenu = -1;
    int hoverMenuItem = -1;
    float mouseX = 640.0f;
    float mouseY = 420.0f;
    std::vector<PanelType> panels;
    std::function<void(EditorWorkspace&)> setup;
    std::function<void(EditorPage&)> beforeRender;
    int dragPanelIndex = -1;
    float dragTargetX = 0.0f;
    float dragTargetY = 0.0f;
};

struct SettingsSceneSpec {
    std::string filename;
    bool dark = true;
    int hoverShortcut = -1;
    int captureAction = -1;
    float mouseX = 380.0f;
    float mouseY = 260.0f;
};

std::filesystem::path CreateWorkspacePreviewProject() {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / L"IntroEnginePreviewProject";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / L"src" / L"core", ec);
    std::filesystem::create_directories(root / L"assets" / L"sprites", ec);
    std::filesystem::create_directories(root / L"shaders", ec);
    std::filesystem::create_directories(root / L"scripts", ec);
    std::filesystem::create_directories(root / L"Textures", ec);

    auto writeText = [](const std::filesystem::path& path, const char* text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << text;
    };
    writeText(root / L"project.intro", "{\n  \"name\": \"Starfall Project\"\n}\n");
    writeText(root / L"README.md",
              "# Starfall Project\n\n"
              "A small Vulkan scene editor and code workspace.\n\n"
              "## Features\n\n"
              "- Vulkan-drawn editor UI\n"
              "- Scene and material tools\n"
              "- Multi-tab code editing\n\n"
              "```cpp\n"
              "int main() {\n"
              "    return 0;\n"
              "}\n"
              "```\n\n"
              "See [documentation](docs/guide.md) for details.\n");
    writeText(root / L"CMakeLists.txt", "cmake_minimum_required(VERSION 3.25)\n");
    writeText(root / L"src" / L"main.cpp",
              "#include <iostream>\n"
              "#include <string>\n"
              "#include <vector>\n"
              "\n"
              "// Starfall sandbox entry point\n"
              "struct Player {\n"
              "    std::string name = \"Explorer\";\n"
              "    int health = 100;\n"
              "};\n"
              "\n"
              "int main() {\n"
              "    std::vector<Player> players;\n"
              "    players.push_back(Player{});\n"
              "\n"
              "    for (const Player& player : players) {\n"
              "        std::cout << player.name << \": \" << player.health << '\\n';\n"
              "    }\n"
              "\n"
              "    const int level = 42;\n"
              "    return level > 0 ? 0 : 1;\n"
              "}\n");
    writeText(root / L"src" / L"app.cpp",
              "// Application entry: owns the editor window.\n"
              "class Application {\n"
              "public:\n"
              "    bool Initialize();\n"
              "    int Run();\n"
              "};\n");
    writeText(root / L"src" / L"core" / L"engine.cpp", "// engine core\n");
    writeText(root / L"assets" / L"logo.txt", "logo\n");
    writeText(root / L"assets" / L"sprites" / L"hero.txt", "hero sprite\n");
    writeText(root / L"shaders" / L"ui.vert", "#version 450\n");
    writeText(root / L"scripts" / L"player.py",
              "\"\"\"Example gameplay script.\"\"\"\n"
              "class Player:\n"
              "    def __init__(self, name: str):\n"
              "        self.name = name\n"
              "        self.health = 100\n"
              "\n"
              "    def damage(self, amount: int) -> int:\n"
              "        self.health = max(0, self.health - amount)\n"
              "        return self.health\n");
    writeText(root / L"config.json",
              "{\n"
              "  \"name\": \"Starfall\",\n"
              "  \"version\": 1,\n"
              "  \"window\": { \"width\": 1280, \"height\": 800 },\n"
              "  \"fullscreen\": false\n"
              "}\n");

    // Sample external image for the material blueprints: a woven teal/amber
    // tile pattern with stitched seams and bright centre diamonds.
    {
        const uint32_t size = 128;
        std::vector<uint8_t> rgba(static_cast<size_t>(size) * size * 4u);
        for (uint32_t y = 0; y < size; ++y) {
            for (uint32_t x = 0; x < size; ++x) {
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(size);
                const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(size);
                const float gx = u * 8.0f;
                const float gy = v * 8.0f;
                const int ix = static_cast<int>(gx);
                const int iy = static_cast<int>(gy);
                const float fx = gx - static_cast<float>(ix);
                const float fy = gy - static_cast<float>(iy);
                const bool teal = ((ix + iy) & 1) == 0;
                float tw = std::clamp(fx * 0.62f + fy * 0.38f, 0.0f, 1.0f);
                float r = teal ? 10.0f + 48.0f * tw : 140.0f + 112.0f * tw;
                float g = teal ? 88.0f + 118.0f * tw : 48.0f + 132.0f * tw;
                float b = teal ? 112.0f + 78.0f * (1.0f - tw * 0.45f) : 18.0f + 70.0f * tw;
                const float dx = fx - 0.5f;
                const float dy = fy - 0.5f;
                const float diamond = std::fabs(dx) + std::fabs(dy);
                if (diamond < 0.11f) {
                    const float t = 1.0f - diamond / 0.11f;
                    r += (255.0f - r) * t * 0.85f;
                    g += (236.0f - g) * t * 0.85f;
                    b += (178.0f - b) * t * 0.85f;
                }
                if (fx < 0.075f || fy < 0.075f) {
                    r *= 0.42f;
                    g *= 0.42f;
                    b *= 0.42f;
                }
                if (fx > 0.925f || fy > 0.925f) {
                    r = r * 0.72f + 70.0f;
                    g = g * 0.72f + 52.0f;
                    b = b * 0.72f + 28.0f;
                }
                const size_t i = (static_cast<size_t>(y) * size + x) * 4u;
                rgba[i + 0u] = static_cast<uint8_t>(std::lround(std::clamp(r, 0.0f, 255.0f)));
                rgba[i + 1u] = static_cast<uint8_t>(std::lround(std::clamp(g, 0.0f, 255.0f)));
                rgba[i + 2u] = static_cast<uint8_t>(std::lround(std::clamp(b, 0.0f, 255.0f)));
                rgba[i + 3u] = 255;
            }
        }
        SceneTexturePtr weave =
            MakeSceneTextureFromRGBA("starfall_weave", size, size, std::move(rgba));
        std::vector<uint8_t> png;
        std::string error;
        if (weave && EncodeSceneTexturePng(*weave, png, error) && !png.empty()) {
            std::ofstream out(root / L"Textures" / L"starfall_weave.png",
                              std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(png.data()),
                      static_cast<std::streamsize>(png.size()));
        }
    }
    return root;
}

void ClickEditorPage(EditorPage& page, float x, float y, double time) {
    UiInput down;
    down.time = time;
    down.mouseX = x;
    down.mouseY = y;
    down.mouseDown = true;
    down.mousePressed = true;
    (void)page.Update(down);

    UiInput up;
    up.time = time + 0.05;
    up.mouseX = x;
    up.mouseY = y;
    up.mouseDown = false;
    up.mouseReleased = true;
    (void)page.Update(up);
}

void RightClickEditorPage(EditorPage& page, float x, float y, double time) {
    UiInput down;
    down.time = time;
    down.mouseX = x;
    down.mouseY = y;
    down.mousePressedRight = true;
    (void)page.Update(down);

    UiInput up;
    up.time = time + 0.05;
    up.mouseX = x;
    up.mouseY = y;
    up.mouseReleasedRight = true;
    (void)page.Update(up);
}

void TypeEditorText(EditorPage& page, const std::string& text, double time) {
    UiInput input;
    input.time = time;
    size_t index = 0;
    while (index < text.size()) {
        const uint32_t cp = Utf8Decode(text, index);
        if (cp >= 0x20 && cp != 0x7F) {
            input.chars.push_back(cp);
        }
    }
    (void)page.Update(input);
}

int FindExplorerRowForPreview(EditorWorkspace& workspace, int panelId,
                              const std::string& name) {
    for (int i = 0; i < workspace.ExplorerRowCount(panelId); ++i) {
        if (workspace.ExplorerRowName(panelId, i) == name) {
            return i;
        }
    }
    return -1;
}

bool RenderScene(UiRenderer& renderer, FontAtlas& fonts, StartPage& page, const Theme& theme,
                 const SceneSpec& scene, const std::filesystem::path& outputDir,
                 std::ofstream& report) {
    page.ResetTransientUiForPreview();
    page.SetSearch("");
    page.SetSection(scene.section);
    page.SetTheme(theme);
    page.SetViewport(1280.0f, 800.0f, 1.0f);
    if (!scene.search.empty()) {
        page.SetSearch(scene.search);
    }
    if (scene.newProjectDialog) {
        page.OpenNewProjectDialog();
    }
    if (scene.gearMenu) {
        page.SetGearMenuOpen(true);
    }
    if (scene.rowMenu) {
        page.OpenProjectMenuForPreview(scene.menuProjectId);
    }
    if (scene.deleteConfirm) {
        page.OpenDeleteDialogForPreview(scene.menuProjectId);
    }

    UiInput input;
    input.time = 1.0;
    input.mouseX = scene.mouseX;
    input.mouseY = scene.mouseY;
    (void)page.Update(input);

    DrawList draw;
    page.Draw(draw);
    if (draw.Vertices().empty()) {
        report << "FAIL " << scene.filename << " (empty draw list)\n";
        return false;
    }
    const std::filesystem::path path = outputDir / scene.filename;
    if (!renderer.RenderOffscreen(draw, fonts, theme.contentBg, platform::PathToUtf8(path))) {
        report << "FAIL " << scene.filename << " (render failed)\n";
        return false;
    }
    report << "OK " << scene.filename << " (" << draw.Vertices().size() << " vertices)\n";
    return true;
}

bool RenderEditorScene(UiRenderer& renderer, FontAtlas& fonts, EditorPage& page,
                       const Theme& theme, const EditorSceneSpec& scene,
                       const std::filesystem::path& projectRoot,
                       const std::filesystem::path& outputDir, std::ofstream& report) {
    page.CloseTransientForPreview();
    page.ResetWorkspaceForPreview();
    page.SetProjectRoot(projectRoot);
    page.Shortcuts().ResetDefaults();
    page.SetTheme(theme);
    page.SetViewport(1280.0f, 800.0f, 1.0f);
    for (PanelType type : scene.panels) {
        page.Workspace().OpenPanel(type);
    }
    if (scene.setup) {
        scene.setup(page.Workspace());
    }
    if (scene.openMenu >= 0) {
        page.OpenMenuForPreview(scene.openMenu);
    }

    UiInput input;
    input.time = 1.0;
    input.mouseX = 0.0f;
    input.mouseY = 0.0f;
    (void)page.Update(input);

    if (scene.hoverMenuItem >= 0 && scene.openMenu >= 0) {
        const Rect item = page.MenuItemRect(scene.openMenu, scene.hoverMenuItem);
        input.mouseX = item.center().x;
        input.mouseY = item.center().y;
    } else {
        input.mouseX = scene.mouseX;
        input.mouseY = scene.mouseY;
    }
    input.time = 1.1;
    (void)page.Update(input);

    if (scene.beforeRender) {
        scene.beforeRender(page);
    }

    if (scene.dragPanelIndex >= 0 && scene.dragPanelIndex < page.Workspace().PanelCount()) {
        const int panelId = page.Workspace().PanelIdAt(scene.dragPanelIndex);
        const Rect header = page.Workspace().PanelTitleRect(panelId);
        const float startX = header.x + std::min(header.w * 0.4f, 80.0f);
        const float startY = header.center().y;
        UiInput drag;
        drag.time = 1.2;
        drag.mouseX = startX;
        drag.mouseY = startY;
        drag.mouseDown = true;
        drag.mousePressed = true;
        (void)page.Update(drag);
        drag.time = 1.25;
        drag.mousePressed = false;
        drag.mouseX = scene.dragTargetX;
        drag.mouseY = scene.dragTargetY;
        (void)page.Update(drag);
    }

    DrawList draw;
    page.Draw(draw);
    if (draw.Vertices().empty()) {
        report << "FAIL " << scene.filename << " (empty draw list)\n";
        return false;
    }
    const std::filesystem::path path = outputDir / scene.filename;
    if (!renderer.RenderOffscreen(draw, fonts, theme.editorBg, platform::PathToUtf8(path))) {
        report << "FAIL " << scene.filename << " (render failed)\n";
        return false;
    }
    report << "OK " << scene.filename << " (" << draw.Vertices().size() << " vertices)\n";
    return true;
}

bool RenderSettingsScene(UiRenderer& renderer, FontAtlas& fonts, SettingsPage& page,
                         ShortcutManager& shortcuts, const Theme& theme,
                         const SettingsSceneSpec& scene,
                         const std::filesystem::path& outputDir, std::ofstream& report) {
    page.ResetForPreview();
    shortcuts.ResetDefaults();
    page.SetTheme(theme);
    page.SetViewport(760.0f, 520.0f, 1.0f);
    if (scene.captureAction >= 0) {
        page.StartCaptureForPreview(static_cast<ShortcutAction>(scene.captureAction));
    }

    UiInput input;
    input.time = 1.0;
    input.mouseX = 0.0f;
    input.mouseY = 0.0f;
    (void)page.Update(input);

    if (scene.hoverShortcut >= 0) {
        const Rect button =
            page.ShortcutBindingRect(static_cast<ShortcutAction>(scene.hoverShortcut));
        input.mouseX = button.center().x;
        input.mouseY = button.center().y;
    } else {
        input.mouseX = scene.mouseX;
        input.mouseY = scene.mouseY;
    }
    (void)page.Update(input);

    DrawList draw;
    page.Draw(draw);
    if (draw.Vertices().empty()) {
        report << "FAIL " << scene.filename << " (empty draw list)\n";
        return false;
    }
    const std::filesystem::path path = outputDir / scene.filename;
    if (!renderer.RenderOffscreen(draw, fonts, theme.contentBg, platform::PathToUtf8(path))) {
        report << "FAIL " << scene.filename << " (render failed)\n";
        return false;
    }
    report << "OK " << scene.filename << " (" << draw.Vertices().size() << " vertices)\n";
    return true;
}

} // namespace

int RunPreview(const std::filesystem::path& outputDir, bool enableValidation) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    if (ec) {
        LogError("Could not create preview directory '%s'",
                 platform::PathToUtf8(outputDir).c_str());
        return 1;
    }
    std::ofstream report(outputDir / L"preview-report.txt", std::ios::binary | std::ios::trunc);
    report << "Intro Engine offscreen preview\n";

    FontAtlas fonts;
    if (!fonts.Load()) {
        report << "FAIL font load\n";
        return 1;
    }
    report << "regular font: " << fonts.RegularFontPath() << "\n";
    report << "bold font: " << fonts.BoldFontPath() << "\n";

    FontAtlas editorFonts;
    if (!editorFonts.Load()) {
        report << "FAIL editor font load\n";
        return 1;
    }
    const std::filesystem::path workspaceProject = CreateWorkspacePreviewProject();

    VulkanContext vulkan;
    if (!vulkan.Initialize(nullptr, enableValidation)) {
        report << "FAIL Vulkan initialization\n";
        return 1;
    }

    UiRenderer renderer(vulkan);
    if (!renderer.InitializeOffscreen({1280, 800})) {
        report << "FAIL offscreen renderer initialization\n";
        vulkan.Shutdown();
        return 1;
    }

    ProjectStore store;
    store.CreatePreviewSamples();
    StartPage page(store, fonts);
    page.SetTheme(MakeTheme(true));
    page.SetViewport(1280.0f, 800.0f, 1.0f);
    page.PreloadFonts();

    ProjectStore emptyStore;
    StartPage emptyPage(emptyStore, fonts);
    emptyPage.SetTheme(MakeTheme(true));
    emptyPage.SetViewport(1280.0f, 800.0f, 1.0f);
    emptyPage.PreloadFonts();

    std::vector<SceneSpec> scenes = {
        {"projects-dark.png", true, Section::Projects, false, false, "", 640.0f, 243.0f},
        {"projects-light.png", false, Section::Projects, false, false, "", 1165.0f, 50.0f},
        {"account-dark.png", true, Section::Account, false, false, "", 120.0f, 228.0f},
        {"settings-light.png", false, Section::Settings, false, false, "", 120.0f, 760.0f},
        {"new-project-dark.png", true, Section::Projects, true, false, "", 840.0f, 542.0f},
        {"new-project-light.png", false, Section::Projects, true, false, "", 840.0f, 542.0f},
        {"gear-menu-dark.png", true, Section::Projects, false, true, "", 1110.0f, 165.0f},
        {"search-empty-light.png", false, Section::Projects, false, false, "zzz", 430.0f, 50.0f},
    };
    const std::string previewProjectId = store.Projects().front().id;
    SceneSpec rowMenuScene;
    rowMenuScene.filename = "row-menu-dark.png";
    rowMenuScene.dark = true;
    rowMenuScene.mouseX = 1000.0f;
    rowMenuScene.mouseY = 225.0f;
    rowMenuScene.menuProjectId = previewProjectId;
    rowMenuScene.rowMenu = true;
    scenes.push_back(rowMenuScene);

    SceneSpec deleteConfirmScene;
    deleteConfirmScene.filename = "delete-confirm-light.png";
    deleteConfirmScene.dark = false;
    deleteConfirmScene.mouseX = 790.0f;
    deleteConfirmScene.mouseY = 482.0f;
    deleteConfirmScene.menuProjectId = previewProjectId;
    deleteConfirmScene.deleteConfirm = true;
    scenes.push_back(deleteConfirmScene);

    int failures = 0;
    for (const SceneSpec& scene : scenes) {
        const Theme theme = MakeTheme(scene.dark);
        if (!RenderScene(renderer, fonts, page, theme, scene, outputDir, report)) {
            ++failures;
        }
    }

    SceneSpec empty{"empty-dark.png", true, Section::Projects, false, false, "", 640.0f, 400.0f};
    if (!RenderScene(renderer, fonts, emptyPage, MakeTheme(true), empty, outputDir, report)) {
        ++failures;
    }

    EditorPage editorPage(editorFonts);
    editorPage.PreloadFonts();
    const std::filesystem::path previewScenePath = workspaceProject / L"gameplay.iscene";
    {
        SceneDocument demo;
        const std::string error;
        const int environment = demo.AddCollection(demo.RootCollection());
        const int roles = demo.AddCollection(environment);
        const int props = demo.AddCollection(environment);
        const int lights = demo.AddCollection(demo.RootCollection());
        std::string renameError;
        (void)demo.RenameCollection(environment, "环境", renameError);
        (void)demo.RenameCollection(roles, "角色组", renameError);
        (void)demo.RenameCollection(props, "场景道具", renameError);
        (void)demo.RenameCollection(lights, "灯光", renameError);
        const int hero = demo.AddEmptyObject(roles);
        const int arm = demo.AddEmptyObject(roles);
        const int weapon = demo.AddEmptyObject(roles);
        const int camera = demo.AddEmptyObject(roles);
        const int keyLight = demo.AddLightObject(lights, SceneLightType::Spot);
        const int fillLight = demo.AddLightObject(lights, SceneLightType::Point);
        const int sunLight = demo.AddLightObject(lights, SceneLightType::Directional);
        const int windowLight = demo.AddLightObject(lights, SceneLightType::Area);
        const int prop = demo.AddEmptyObject(props);
        (void)demo.RenameObject(hero, "主角", renameError);
        (void)demo.RenameObject(arm, "手臂", renameError);
        (void)demo.RenameObject(weapon, "武器", renameError);
        (void)demo.RenameObject(camera, "摄像机", renameError);
        (void)demo.RenameObject(keyLight, "主光", renameError);
        (void)demo.RenameObject(fillLight, "补光", renameError);
        (void)demo.RenameObject(sunLight, "太阳光", renameError);
        (void)demo.RenameObject(windowLight, "窗户光", renameError);
        (void)demo.RenameObject(prop, "参考物", renameError);
        (void)demo.MoveObjectToObject(arm, hero);
        (void)demo.MoveObjectToObject(weapon, arm);
        if (SceneObject* heroObject = demo.FindObject(hero)) {
            heroObject->transform.position = {1.5f, -2.25f, 0.75f};
            heroObject->transform.rotation = {0.0f, 0.0f, 45.0f};
        }
        if (SceneObject* cameraObject = demo.FindObject(camera)) {
            cameraObject->transform.position = {4.5f, -3.0f, 2.5f};
            cameraObject->transform.rotation = {60.0f, 0.0f, 30.0f};
        }
        if (SceneObject* lightObject = demo.FindObject(keyLight)) {
            lightObject->transform.position = {-3.0f, 2.5f, 5.5f};
            lightObject->transform.rotation = {48.0f, 0.0f, -22.0f};
            lightObject->light->color = {1.0f, 0.86f, 0.66f};
            lightObject->light->intensity = 2.0f;
            lightObject->light->range = 10.5f;
            lightObject->light->spotAngle = 40.0f;
            lightObject->light->innerSpotAngle = 24.0f;
        }
        if (SceneObject* lightObject = demo.FindObject(fillLight)) {
            lightObject->transform.position = {4.0f, -2.5f, 3.5f};
            lightObject->light->color = {0.55f, 0.72f, 1.0f};
            lightObject->light->intensity = 0.8f;
            lightObject->light->range = 9.0f;
            lightObject->light->shadowType = SceneShadowType::NoShadows;
        }
        if (SceneObject* lightObject = demo.FindObject(sunLight)) {
            lightObject->transform.position = {-5.0f, -5.0f, 7.0f};
            lightObject->transform.rotation = {28.0f, 0.0f, 24.0f};
            lightObject->light->color = {1.0f, 0.90f, 0.74f};
            lightObject->light->intensity = 0.85f;
        }
        if (SceneObject* lightObject = demo.FindObject(windowLight)) {
            lightObject->transform.position = {3.5f, 3.5f, 3.0f};
            lightObject->transform.rotation = {62.0f, 0.0f, 28.0f};
            lightObject->light->color = {0.64f, 0.82f, 1.0f};
            lightObject->light->areaWidth = 3.0f;
            lightObject->light->areaHeight = 2.0f;
            lightObject->light->intensity = 1.4f;
        }
        (void)demo.SaveToFile(previewScenePath);
        (void)error;
    }
    int previewScenePanel = -1;
    auto setupPreviewScene = [&](EditorWorkspace& workspace) {
        previewScenePanel = workspace.OpenSceneEditor(previewScenePath);
    };
    // Shape showcase: two cubes built from the real Mesh / Mesh Renderer
    // components, used by the object-mode and Edit Mode preview frames.
    const std::filesystem::path previewShapePath = workspaceProject / L"shapes.iscene";
    int previewShapeCube = -1;
    {
        SceneDocument shapes;
        std::string renameError;
        previewShapeCube = shapes.AddCubeObject(shapes.RootCollection());
        const int metalCube = shapes.AddCubeObject(shapes.RootCollection());
        (void)shapes.RenameObject(metalCube, "金属方块", renameError);
        if (SceneObject* first = shapes.FindObject(previewShapeCube)) {
            first->transform.position = {-1.25f, 0.15f, 1.0f};
            first->transform.rotation = {0.0f, 0.0f, -18.0f};
            first->transform.scale = {2.0f, 2.0f, 2.0f};
        }
        if (SceneObject* second = shapes.FindObject(metalCube)) {
            second->transform.position = {2.05f, -0.55f, 0.70f};
            second->transform.rotation = {0.0f, 0.0f, 28.0f};
            second->transform.scale = {1.4f, 1.4f, 1.4f};
        }
        (void)shapes.SaveToFile(previewShapePath);
    }
    int previewShapePanel = -1;
    auto setupPreviewShapeScene = [&](EditorWorkspace& workspace) {
        previewShapePanel = workspace.OpenSceneEditor(previewShapePath);
        previewScenePanel = previewShapePanel;
    };
    // Lighting showcase: the warm point light is the only light in the scene,
    // so the shaded cube directly reflects its colour, intensity and range.
    const std::filesystem::path previewLightingPath = workspaceProject / L"lighting.iscene";
    {
        SceneDocument lit;
        const int cube = lit.AddCubeObject(lit.RootCollection());
        if (SceneObject* object = lit.FindObject(cube)) {
            object->transform.scale = {2.2f, 2.2f, 2.2f};
        }
        const int point = lit.AddLightObject(lit.RootCollection(), SceneLightType::Point);
        if (SceneObject* object = lit.FindObject(point)) {
            object->transform.position = {2.8f, -2.4f, 3.4f};
            object->light->color = {1.0f, 0.82f, 0.62f};
            object->light->intensity = 10.0f;
            object->light->range = 12.0f;
            object->light->indirectMultiplier = 0.5f;
            object->light->shadowType = SceneShadowType::NoShadows;
        }
        (void)lit.SaveToFile(previewLightingPath);
    }
    auto setupPreviewLightingScene = [&](EditorWorkspace& workspace) {
        (void)workspace.OpenSceneEditor(previewLightingPath);
    };
    // Projected-shadow showcase: a warm directional key casts the floating
    // orange cube's soft shadow onto the wide receiver platform below, while
    // a cool point fill keeps the unshadowed sides readable.
    const std::filesystem::path previewShadowPath = workspaceProject / L"shadows.iscene";
    {
        SceneDocument shadowed;
        const int platform = shadowed.AddCubeObject(shadowed.RootCollection());
        if (SceneObject* object = shadowed.FindObject(platform)) {
            object->transform.scale = {3.2f, 3.4f, 0.35f};
        }
        const int caster = shadowed.AddCubeObject(shadowed.RootCollection());
        if (SceneObject* object = shadowed.FindObject(caster)) {
            object->transform.position = {-0.55f, 0.35f, 1.75f};
            object->transform.rotation = {0.0f, 0.0f, 24.0f};
            object->transform.scale = {1.05f, 1.05f, 1.05f};
        }
        const int key = shadowed.AddLightObject(shadowed.RootCollection(),
                                                SceneLightType::Directional);
        if (SceneObject* object = shadowed.FindObject(key)) {
            object->light->color = {1.0f, 0.90f, 0.78f};
            object->light->intensity = 1.1f;
            object->light->indirectMultiplier = 0.15f;
            object->light->shadowType = SceneShadowType::SoftShadows;
            object->light->shadowStrength = 0.92f;
        }
        const int fill = shadowed.AddLightObject(shadowed.RootCollection(), SceneLightType::Point);
        if (SceneObject* object = shadowed.FindObject(fill)) {
            object->transform.position = {3.2f, -4.5f, 4.5f};
            object->light->color = {0.55f, 0.72f, 1.0f};
            object->light->intensity = 3.5f;
            object->light->range = 16.0f;
            object->light->indirectMultiplier = 0.5f;
            object->light->shadowType = SceneShadowType::NoShadows;
        }
        (void)shadowed.SaveToFile(previewShadowPath);
    }
    auto setupPreviewShadowScene = [&](EditorWorkspace& workspace) {
        (void)workspace.OpenSceneEditor(previewShadowPath);
    };
    // Wide-penumbra showcase: a point light hovers just above a floating cube
    // and casts a large soft shadow onto the slab below. The broad penumbra
    // makes discrete sampling rings obvious if soft-shadow filtering regresses.
    const std::filesystem::path previewPenumbraPath =
        workspaceProject / L"shadow-penumbra.iscene";
    {
        SceneDocument penumbra;
        const int slab = penumbra.AddCubeObject(penumbra.RootCollection());
        if (SceneObject* object = penumbra.FindObject(slab)) {
            object->transform.position = {0.0f, 0.0f, -1.402307f};
            object->transform.scale = {8.7192f, 8.9544f, 1.68f};
        }
        const int caster = penumbra.AddCubeObject(penumbra.RootCollection());
        if (SceneObject* object = penumbra.FindObject(caster)) {
            object->transform.scale = {1.77f, 1.0f, 1.0f};
        }
        const int key = penumbra.AddLightObject(penumbra.RootCollection(), SceneLightType::Point);
        if (SceneObject* object = penumbra.FindObject(key)) {
            object->transform.position = {0.115598f, -0.227638f, 1.034399f};
            object->light->color = {1.0f, 0.956863f, 0.839216f};
            object->light->intensity = 1.0f;
            object->light->range = 10.0f;
            object->light->indirectMultiplier = 1.0f;
            object->light->shadowType = SceneShadowType::SoftShadows;
            object->light->shadowStrength = 1.0f;
            object->light->shadowBias = 0.05f;
            object->light->shadowNormalBias = 0.4f;
            object->light->shadowNearPlane = 0.2f;
        }
        const int secondKey =
            penumbra.AddLightObject(penumbra.RootCollection(), SceneLightType::Point);
        if (SceneObject* object = penumbra.FindObject(secondKey)) {
            object->transform.position = {-1.184652f, -1.511382f, 0.871786f};
            object->light->color = {1.0f, 0.956863f, 0.839216f};
            object->light->intensity = 1.0f;
            object->light->range = 10.0f;
            object->light->indirectMultiplier = 1.0f;
            object->light->shadowType = SceneShadowType::SoftShadows;
            object->light->shadowStrength = 1.0f;
            object->light->shadowBias = 0.05f;
            object->light->shadowNormalBias = 0.4f;
            object->light->shadowNearPlane = 0.2f;
        }
        (void)penumbra.SaveToFile(previewPenumbraPath);
    }
    auto setupPreviewPenumbraScene = [&](EditorWorkspace& workspace) {
        (void)workspace.OpenSceneEditor(previewPenumbraPath);
    };
    // UV material showcase: one cube whose top and right faces are owned by
    // the warm 木质 renderer (wood texture) while the remaining faces keep
    // the cool 基础 renderer (UV grid). Opening it in UV 材质 shows the
    // textured cube, material thumbnails and the Blender-style UV editor.
    const std::filesystem::path previewMaterialPath =
        workspaceProject / L"material-mode.iscene";
    {
        SceneDocument material;
        const int cube = material.AddCubeObject(material.RootCollection());
        std::string materialError;
        (void)material.AddComponent(cube, SceneComponentType::MeshRenderer, materialError);
        if (SceneObject* object = material.FindObject(cube)) {
            object->transform.scale = {2.4f, 2.4f, 2.4f};
            SceneMeshRenderer& base = object->meshRenderers[0];
            base.id = "基础";
            SceneMeshRenderer& wood = object->meshRenderers[1];
            wood.id = "木质";
        }
        (void)material.AssignFacesToMeshRenderer(cube, 1, {1, 5});
        (void)material.SaveToFile(previewMaterialPath);
    }
    auto setupPreviewMaterialScene = [&](EditorWorkspace& workspace) {
        previewScenePanel = workspace.OpenSceneEditor(previewMaterialPath);
    };
    // Textured Mesh Renderer inspector showcase: a wooden cube in Object Mode
    // whose inspector is scrolled to the UV texture slot and Mapping fields.
    const std::filesystem::path previewUvInspectorPath =
        workspaceProject / L"uv-material-inspector.iscene";
    {
        SceneDocument showcase;
        const int cube = showcase.AddCubeObject(showcase.RootCollection());
        if (SceneObject* object = showcase.FindObject(cube)) {
            object->transform.scale = {2.1f, 2.1f, 2.1f};
            object->transform.rotation = {0.0f, 0.0f, 22.0f};
            SceneMeshRenderer& renderer = object->meshRenderers.front();
        }
        (void)showcase.SaveToFile(previewUvInspectorPath);
    }
    auto setupPreviewUvInspectorScene = [&](EditorWorkspace& workspace) {
        previewScenePanel = workspace.OpenSceneEditor(previewUvInspectorPath);
    };
    auto expandPreviewOutliner = [&](EditorPage& page, double baseTime,
                                     const std::vector<std::string>& names) {
        EditorWorkspace& workspace = page.Workspace();
        double time = baseTime;
        for (const std::string& name : names) {
            int row = -1;
            for (int i = 0; i < workspace.OutlinerRowCount(previewScenePanel); ++i) {
                if (workspace.OutlinerRowName(previewScenePanel, i) == name) {
                    row = i;
                    break;
                }
            }
            if (row < 0) {
                continue;
            }
            const Rect chevron = workspace.OutlinerChevronRect(previewScenePanel, row);
            if (chevron.w > 0.0f) {
                ClickEditorPage(page, chevron.center().x, chevron.center().y, time);
                time += 0.1;
            }
        }
    };
    auto selectPreviewOutlinerRow = [&](EditorPage& page, const std::string& name,
                                        double time) {
        EditorWorkspace& workspace = page.Workspace();
        for (int i = 0; i < workspace.OutlinerRowCount(previewScenePanel); ++i) {
            if (workspace.OutlinerRowName(previewScenePanel, i) == name) {
                const Rect rowRect = workspace.OutlinerRowRect(previewScenePanel, i);
                ClickEditorPage(page, rowRect.x + rowRect.w * 0.5f, rowRect.center().y, time);
                return;
            }
        }
    };
    auto collapsePreviewTransformCard = [&](EditorPage& page, double time) {
        EditorWorkspace& workspace = page.Workspace();
        const Rect header = workspace.SceneTransformHeaderRect(previewScenePanel);
        if (header.w > 1.0f && header.h > 1.0f) {
            ClickEditorPage(page, header.center().x, header.center().y, time);
        }
    };
    auto scrollPreviewProperties = [&](EditorPage& page, int steps, double time) {
        EditorWorkspace& workspace = page.Workspace();
        const Rect prop = workspace.ScenePropertiesRect(previewScenePanel);
        for (int i = 0; i < steps; ++i) {
            UiInput scroll;
            scroll.time = time + 0.05 * static_cast<double>(i);
            scroll.mouseX = prop.center().x;
            scroll.mouseY = prop.center().y;
            scroll.scrollY = -1.0f;
            (void)page.Update(scroll);
        }
    };
    std::vector<EditorSceneSpec> editorScenes = {
        {"editor-dark.png", true},
        {"editor-light.png", false},
        {"editor-file-menu-dark.png", true, 0, 2},
        {"editor-edit-menu-light.png", false, 1, 4},
        {"editor-run-menu-dark.png", true, 2, 0},
        {"editor-project-menu-dark.png", true, 3, 0},
        {"editor-view-menu-dark.png", true, 4, 0},
    };

    EditorSceneSpec singleExplorer;
    singleExplorer.filename = "workspace-file-explorer-dark.png";
    singleExplorer.mouseX = 160.0f;
    singleExplorer.mouseY = 160.0f;
    singleExplorer.panels = {PanelType::FileExplorer};
    singleExplorer.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
    };
    editorScenes.push_back(singleExplorer);

    EditorSceneSpec singleExplorerLight = singleExplorer;
    singleExplorerLight.filename = "workspace-file-explorer-light.png";
    singleExplorerLight.dark = false;
    editorScenes.push_back(singleExplorerLight);

    EditorSceneSpec twoExplorers;
    twoExplorers.filename = "workspace-two-explorers-dark.png";
    twoExplorers.mouseX = 800.0f;
    twoExplorers.mouseY = 155.0f;
    twoExplorers.panels = {PanelType::FileExplorer, PanelType::FileExplorer};
    twoExplorers.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(1),
                                               workspaceProject / L"assets");
    };
    editorScenes.push_back(twoExplorers);

    EditorSceneSpec mixedLayout;
    mixedLayout.filename = "workspace-layout-light.png";
    mixedLayout.dark = false;
    mixedLayout.mouseX = 940.0f;
    mixedLayout.mouseY = 470.0f;
    mixedLayout.panels = {PanelType::FileExplorer, PanelType::CodeEditor,
                          PanelType::SceneEditor, PanelType::FileExplorer};
    mixedLayout.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(3),
                                               workspaceProject / L"assets");
    };
    editorScenes.push_back(mixedLayout);

    EditorSceneSpec codeEditorDark;
    codeEditorDark.filename = "workspace-code-editor-dark.png";
    codeEditorDark.mouseX = 900.0f;
    codeEditorDark.mouseY = 470.0f;
    codeEditorDark.panels = {PanelType::FileExplorer, PanelType::CodeEditor};
    codeEditorDark.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
        const int codePanel = workspace.PanelIdAt(1);
        workspace.OpenCodeFile(codePanel, workspaceProject / L"src" / L"main.cpp");
        workspace.OpenCodeFile(codePanel, workspaceProject / L"src" / L"app.cpp");
        workspace.OpenCodeFile(codePanel, workspaceProject / L"README.md");
        if (CodeEditor* editor = workspace.CodePanel(codePanel)) {
            editor->SetActiveTab(0);
        }
    };
    editorScenes.push_back(codeEditorDark);

    EditorSceneSpec codeEditorLight = codeEditorDark;
    codeEditorLight.filename = "workspace-code-editor-light.png";
    codeEditorLight.dark = false;
    editorScenes.push_back(codeEditorLight);

    EditorSceneSpec codeReplaceDark = codeEditorDark;
    codeReplaceDark.filename = "workspace-code-replace-dark.png";
    codeReplaceDark.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        if (CodeEditor* editor = workspace.CodePanel(workspace.PanelIdAt(1))) {
            editor->SetFindQueryForPreview("return", false, false, false, "result");
        }
    };
    editorScenes.push_back(codeReplaceDark);

    EditorSceneSpec splitterHover;
    splitterHover.filename = "workspace-splitter-hover-dark.png";
    splitterHover.mouseX = 640.0f;
    splitterHover.mouseY = 420.0f;
    splitterHover.panels = {PanelType::FileExplorer, PanelType::FileExplorer};
    splitterHover.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
    };
    editorScenes.push_back(splitterHover);

    EditorSceneSpec dragPanel;
    dragPanel.filename = "workspace-drag-panel-dark.png";
    dragPanel.mouseX = 100.0f;
    dragPanel.mouseY = 400.0f;
    dragPanel.panels = {PanelType::FileExplorer, PanelType::FileExplorer};
    dragPanel.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
    };
    dragPanel.dragPanelIndex = 1;
    dragPanel.dragTargetX = 110.0f;
    dragPanel.dragTargetY = 420.0f;
    editorScenes.push_back(dragPanel);

    EditorSceneSpec explorerActions;
    explorerActions.filename = "workspace-file-actions-dark.png";
    explorerActions.mouseX = 640.0f;
    explorerActions.mouseY = 400.0f;
    explorerActions.panels = {PanelType::FileExplorer};
    explorerActions.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
    };
    explorerActions.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        const int panelId = workspace.PanelIdAt(0);
        const int row = FindExplorerRowForPreview(workspace, panelId, "src");
        if (row >= 0) {
            const Rect rowRect = workspace.ExplorerRowRect(panelId, row);
            RightClickEditorPage(page, rowRect.x + 120.0f, rowRect.center().y, 2.0);
        }
        if (workspace.ActionMenuOpen()) {
            const Rect item = workspace.ActionMenuItemRect(
                static_cast<int>(ExplorerAction::NewFolder));
            UiInput hover;
            hover.time = 2.4;
            hover.mouseX = item.center().x;
            hover.mouseY = item.center().y;
            (void)page.Update(hover);
        }
    };
    editorScenes.push_back(explorerActions);

    EditorSceneSpec newFileDialog;
    newFileDialog.filename = "workspace-new-file-light.png";
    newFileDialog.dark = false;
    newFileDialog.mouseX = 640.0f;
    newFileDialog.mouseY = 400.0f;
    newFileDialog.panels = {PanelType::FileExplorer};
    newFileDialog.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
    };
    newFileDialog.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        const int panelId = workspace.PanelIdAt(0);
        const Rect rootRow = workspace.ExplorerRowRect(panelId, 0);
        RightClickEditorPage(page, rootRow.x + 120.0f, rootRow.center().y, 2.0);
        if (workspace.ActionMenuOpen()) {
            const Rect item =
                workspace.ActionMenuItemRect(static_cast<int>(ExplorerAction::NewFile));
            ClickEditorPage(page, item.center().x, item.center().y, 2.2);
        }
        if (workspace.InlineEditActive()) {
            TypeEditorText(page, "player.cpp", 2.4);
            const Rect field = workspace.InlineEditRect();
            if (field.w > 0.0f) {
                UiInput hover;
                hover.time = 2.6;
                hover.mouseX = field.center().x;
                hover.mouseY = field.center().y;
                (void)page.Update(hover);
            }
        }
    };
    editorScenes.push_back(newFileDialog);

    EditorSceneSpec deletesWarning;
    deletesWarning.filename = "workspace-permanent-delete-warning-dark.png";
    deletesWarning.mouseX = 640.0f;
    deletesWarning.mouseY = 400.0f;
    deletesWarning.panels = {PanelType::FileExplorer};
    deletesWarning.setup = [&](EditorWorkspace& workspace) {
        workspace.ExpandExplorerPathForPreview(workspace.PanelIdAt(0),
                                               workspaceProject / L"src");
    };
    deletesWarning.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        const int panelId = workspace.PanelIdAt(0);
        const int row = FindExplorerRowForPreview(workspace, panelId, "README.md");
        if (row >= 0) {
            const Rect rowRect = workspace.ExplorerRowRect(panelId, row);
            ClickEditorPage(page, rowRect.x + 120.0f, rowRect.center().y, 2.0);
        }
        UiInput shiftDelete;
        shiftDelete.time = 2.2;
        shiftDelete.shift = true;
        shiftDelete.keys = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_DELETE};
        (void)page.Update(shiftDelete);
        if (workspace.ModalOpen()) {
            const Rect checkbox = workspace.ModalCheckboxRect();
            UiInput hover;
            hover.time = 2.4;
            hover.mouseX = checkbox.center().x;
            hover.mouseY = checkbox.center().y;
            (void)page.Update(hover);
        }
    };
    editorScenes.push_back(deletesWarning);

    EditorSceneSpec sceneEditorDark;
    sceneEditorDark.filename = "scene-editor-outliner-properties-dark.png";
    sceneEditorDark.dark = true;
    sceneEditorDark.mouseX = 620.0f;
    sceneEditorDark.mouseY = 360.0f;
    sceneEditorDark.panels = {PanelType::SceneEditor};
    sceneEditorDark.setup = setupPreviewScene;
    sceneEditorDark.beforeRender = [&](EditorPage& page) {
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主角", 3.2);
        UiInput hover;
        hover.time = 3.4;
        hover.mouseX = 620.0f;
        hover.mouseY = 360.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(sceneEditorDark);

    EditorSceneSpec sceneEditorLight = sceneEditorDark;
    sceneEditorLight.filename = "scene-editor-outliner-properties-light.png";
    sceneEditorLight.dark = false;
    sceneEditorLight.mouseX = 1210.0f;
    sceneEditorLight.mouseY = 640.0f;
    sceneEditorLight.beforeRender = [&](EditorPage& page) {
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "摄像机", 3.2);
        UiInput hover;
        hover.time = 3.4;
        hover.mouseX = 1210.0f;
        hover.mouseY = 640.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(sceneEditorLight);

    EditorSceneSpec sceneContextMenu;
    sceneContextMenu.filename = "scene-editor-context-submenu-dark.png";
    sceneContextMenu.dark = true;
    sceneContextMenu.mouseX = 500.0f;
    sceneContextMenu.mouseY = 300.0f;
    sceneContextMenu.panels = {PanelType::SceneEditor};
    sceneContextMenu.setup = setupPreviewScene;
    sceneContextMenu.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主角", 3.2);
        const Rect panelRect = workspace.PanelRect(previewScenePanel);
        const float x = panelRect.x + panelRect.w * 0.28f;
        const float y = panelRect.y + 300.0f;
        RightClickEditorPage(page, x, y, 3.5);
        if (workspace.ActionMenuOpen()) {
            const Rect addItem = workspace.ActionMenuItemRect(0);
            for (int i = 0; i < 3; ++i) {
                UiInput hover;
                hover.time = 3.7 + 0.12 * static_cast<double>(i);
                hover.mouseX = addItem.center().x;
                hover.mouseY = addItem.center().y;
                (void)page.Update(hover);
            }
            if (workspace.ActionSubmenuOpen()) {
                const Rect category = workspace.ActionSubmenuItemRect(1);
                for (int i = 0; i < 4; ++i) {
                    UiInput hover;
                    hover.time = 4.0 + 0.08 * static_cast<double>(i);
                    hover.mouseX = category.center().x;
                    hover.mouseY = category.center().y;
                    (void)page.Update(hover);
                }
            }
        }
    };
    editorScenes.push_back(sceneContextMenu);

    EditorSceneSpec sceneAddMenu;
    sceneAddMenu.filename = "scene-editor-add-menu-dark.png";
    sceneAddMenu.dark = true;
    sceneAddMenu.mouseX = 520.0f;
    sceneAddMenu.mouseY = 330.0f;
    sceneAddMenu.panels = {PanelType::SceneEditor};
    sceneAddMenu.setup = setupPreviewScene;
    sceneAddMenu.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "摄像机", 3.2);
        UiInput open;
        open.time = 3.5;
        open.mouseX = 520.0f;
        open.mouseY = 330.0f;
        open.ctrl = true;
        open.alt = true;
        open.keys = {GLFW_KEY_N};
        (void)page.Update(open);
        const Rect category = workspace.ActionMenuItemRect(1);
        for (int i = 0; i < 4; ++i) {
            UiInput hover;
            hover.time = 3.65 + 0.09 * static_cast<double>(i);
            hover.mouseX = category.center().x;
            hover.mouseY = category.center().y;
            (void)page.Update(hover);
        }
    };
    editorScenes.push_back(sceneAddMenu);

    EditorSceneSpec sceneHistoryMenu;
    sceneHistoryMenu.filename = "scene-editor-history-menu-dark.png";
    sceneHistoryMenu.dark = true;
    sceneHistoryMenu.mouseX = 520.0f;
    sceneHistoryMenu.mouseY = 330.0f;
    sceneHistoryMenu.panels = {PanelType::SceneEditor};
    sceneHistoryMenu.setup = setupPreviewScene;
    sceneHistoryMenu.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主角", 3.2);
        const Rect panelRect = workspace.PanelRect(previewScenePanel);
        const float vx = panelRect.x + panelRect.w * 0.30f;
        const float vy = panelRect.y + 260.0f;
        double time = 3.5;
        auto sendKeys = [&](std::vector<int> keys) {
            UiInput in;
            time += 0.06;
            in.time = time;
            in.mouseX = vx;
            in.mouseY = vy;
            in.keys = std::move(keys);
            (void)page.Update(in);
        };
        auto sendChars = [&](const char* text) {
            UiInput in;
            time += 0.06;
            in.time = time;
            in.mouseX = vx;
            in.mouseY = vy;
            for (const char* c = text; c && *c; ++c) {
                in.chars.push_back(static_cast<uint32_t>(static_cast<unsigned char>(*c)));
            }
            (void)page.Update(in);
        };
        sendKeys({GLFW_KEY_G});
        sendChars("1.5");
        sendKeys({GLFW_KEY_ENTER});
        sendKeys({GLFW_KEY_R});
        sendChars("30");
        sendKeys({GLFW_KEY_ENTER});
        sendKeys({GLFW_KEY_S});
        sendChars("1.25");
        sendKeys({GLFW_KEY_ENTER});
        const Rect editTitle = page.MenuTitleRect(1);
        ClickEditorPage(page, editTitle.center().x, editTitle.center().y, time + 0.08);
        time += 0.3;
        if (page.MenuOpen() && page.OpenMenuIndex() == 1) {
            const Rect entry = page.MenuItemRect(1, 2);
            for (int i = 0; i < 8; ++i) {
                UiInput hover;
                time += 0.06;
                hover.time = time;
                hover.mouseX = entry.center().x;
                hover.mouseY = entry.center().y;
                (void)page.Update(hover);
            }
        }
    };
    editorScenes.push_back(sceneHistoryMenu);

    EditorSceneSpec sceneSelectionMarquee;
    sceneSelectionMarquee.filename = "scene-editor-selection-marquee-dark.png";
    sceneSelectionMarquee.dark = true;
    sceneSelectionMarquee.mouseX = 520.0f;
    sceneSelectionMarquee.mouseY = 330.0f;
    sceneSelectionMarquee.panels = {PanelType::SceneEditor};
    sceneSelectionMarquee.setup = setupPreviewScene;
    sceneSelectionMarquee.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "灯光"});
        auto findId = [&](const std::string& name) {
            for (int i = 0; i < workspace.OutlinerRowCount(previewScenePanel); ++i) {
                if (!workspace.OutlinerRowIsCollection(previewScenePanel, i) &&
                    workspace.OutlinerRowName(previewScenePanel, i) == name) {
                    return workspace.OutlinerRowId(previewScenePanel, i);
                }
            }
            return -1;
        };
        const int heroId = findId("主角");
        const int fillId = findId("补光");
        const Rect heroMarker = workspace.SceneObjectViewportRect(previewScenePanel, heroId);
        const Rect fillMarker = workspace.SceneObjectViewportRect(previewScenePanel, fillId);
        if (heroMarker.w > 1.0f && fillMarker.w > 1.0f) {
            ClickEditorPage(page, heroMarker.center().x, heroMarker.center().y, 3.2);
            UiInput down;
            down.time = 3.35;
            down.mouseX = fillMarker.center().x;
            down.mouseY = fillMarker.center().y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = true;
            (void)page.Update(down);
            UiInput up = down;
            up.time = 3.40;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)page.Update(up);
        }
        // Leave a marquee mid-drag over the centre of the scene for the
        // preview frame; the two objects selected above stay highlighted.
        UiInput drag;
        drag.time = 3.55;
        drag.mouseX = 330.0f;
        drag.mouseY = 300.0f;
        drag.mouseDown = true;
        drag.mousePressed = true;
        (void)page.Update(drag);
        drag.time = 3.65;
        drag.mousePressed = false;
        drag.mouseX = 660.0f;
        drag.mouseY = 480.0f;
        (void)page.Update(drag);
    };
    editorScenes.push_back(sceneSelectionMarquee);

    EditorSceneSpec sceneOutlinerMenu;
    sceneOutlinerMenu.filename = "scene-editor-outliner-menu-dark.png";
    sceneOutlinerMenu.dark = true;
    sceneOutlinerMenu.mouseX = 640.0f;
    sceneOutlinerMenu.mouseY = 360.0f;
    sceneOutlinerMenu.panels = {PanelType::SceneEditor};
    sceneOutlinerMenu.setup = setupPreviewScene;
    sceneOutlinerMenu.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "摄像机", 3.2);
        for (int i = 0; i < workspace.OutlinerRowCount(previewScenePanel); ++i) {
            if (workspace.OutlinerRowName(previewScenePanel, i) == "摄像机") {
                const Rect rowRect = workspace.OutlinerRowRect(previewScenePanel, i);
                RightClickEditorPage(page, rowRect.x + rowRect.w * 0.55f, rowRect.center().y,
                                     3.5);
                break;
            }
        }
        if (workspace.ActionMenuOpen()) {
            const Rect item = workspace.ActionMenuItemRect(
                static_cast<int>(OutlinerAction::Rename));
            for (int i = 0; i < 3; ++i) {
                UiInput hover;
                hover.time = 3.7 + 0.1 * static_cast<double>(i);
                hover.mouseX = item.center().x;
                hover.mouseY = item.center().y;
                (void)page.Update(hover);
            }
        }
    };
    editorScenes.push_back(sceneOutlinerMenu);

    EditorSceneSpec lightSpotPreview;
    lightSpotPreview.filename = "scene-editor-light-spot-dark.png";
    lightSpotPreview.dark = true;
    lightSpotPreview.mouseX = 900.0f;
    lightSpotPreview.mouseY = 300.0f;
    lightSpotPreview.panels = {PanelType::SceneEditor};
    lightSpotPreview.setup = setupPreviewScene;
    lightSpotPreview.beforeRender = [&](EditorPage& page) {
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主光", 3.2);
        collapsePreviewTransformCard(page, 3.4);
    };
    editorScenes.push_back(lightSpotPreview);

    EditorSceneSpec lightSpotScrolledPreview = lightSpotPreview;
    lightSpotScrolledPreview.filename = "scene-editor-light-spot-scrolled-dark.png";
    lightSpotScrolledPreview.beforeRender = [&](EditorPage& page) {
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主光", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        scrollPreviewProperties(page, 4, 3.6);
    };
    editorScenes.push_back(lightSpotScrolledPreview);

    EditorSceneSpec lightAreaPreview = lightSpotPreview;
    lightAreaPreview.filename = "scene-editor-light-area-light.png";
    lightAreaPreview.dark = false;
    lightAreaPreview.mouseX = 1210.0f;
    lightAreaPreview.mouseY = 640.0f;
    lightAreaPreview.beforeRender = [&](EditorPage& page) {
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "窗户光", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        scrollPreviewProperties(page, 1, 3.6);
    };
    editorScenes.push_back(lightAreaPreview);

    EditorSceneSpec lightDropdownPreview;
    lightDropdownPreview.filename = "scene-editor-light-dropdown-dark.png";
    lightDropdownPreview.dark = true;
    lightDropdownPreview.mouseX = 900.0f;
    lightDropdownPreview.mouseY = 300.0f;
    lightDropdownPreview.panels = {PanelType::SceneEditor};
    lightDropdownPreview.setup = setupPreviewScene;
    lightDropdownPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主光", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect typeField = workspace.ScenePropertyFieldRect(
            previewScenePanel, ScenePropertyField::LightType);
        if (typeField.w > 1.0f) {
            ClickEditorPage(page, typeField.center().x, typeField.center().y, 3.6);
        }
        if (workspace.PropertyDropdownOpen()) {
            const Rect option = workspace.PropertyPopupItemRect(1);
            for (int i = 0; i < 3; ++i) {
                UiInput hover;
                hover.time = 3.8 + 0.05 * static_cast<double>(i);
                hover.mouseX = option.center().x;
                hover.mouseY = option.center().y;
                (void)page.Update(hover);
            }
        }
    };
    editorScenes.push_back(lightDropdownPreview);

    EditorSceneSpec addComponentPreview;
    addComponentPreview.filename = "scene-editor-add-component-dark.png";
    addComponentPreview.dark = true;
    addComponentPreview.mouseX = 620.0f;
    addComponentPreview.mouseY = 360.0f;
    addComponentPreview.panels = {PanelType::SceneEditor};
    addComponentPreview.setup = setupPreviewScene;
    addComponentPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主角", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect addButton = workspace.SceneAddComponentRect(previewScenePanel);
        if (addButton.w > 1.0f) {
            ClickEditorPage(page, addButton.center().x, addButton.center().y, 3.6);
        }
        if (workspace.ComponentPickerOpen()) {
            const Rect lightOption = workspace.PropertyPopupItemRect(1);
            for (int i = 0; i < 3; ++i) {
                UiInput hover;
                hover.time = 3.8 + 0.05 * static_cast<double>(i);
                hover.mouseX = lightOption.center().x;
                hover.mouseY = lightOption.center().y;
                (void)page.Update(hover);
            }
        }
    };
    editorScenes.push_back(addComponentPreview);

    EditorSceneSpec transformGrabPreview;
    transformGrabPreview.filename = "scene-editor-transform-grab-dark.png";
    transformGrabPreview.dark = true;
    transformGrabPreview.mouseX = 500.0f;
    transformGrabPreview.mouseY = 360.0f;
    transformGrabPreview.panels = {PanelType::SceneEditor};
    transformGrabPreview.setup = setupPreviewScene;
    transformGrabPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主角", 3.2);
        const Rect panelRect = workspace.PanelRect(previewScenePanel);
        const float x = panelRect.x + panelRect.w * 0.30f;
        const float y = panelRect.y + panelRect.h * 0.55f;
        auto send = [&](double time, float mx, float my, std::vector<int> keys) {
            UiInput in;
            in.time = time;
            in.mouseX = mx;
            in.mouseY = my;
            in.keys = std::move(keys);
            (void)page.Update(in);
        };
        send(3.5, x, y, {});
        send(3.6, x, y, {GLFW_KEY_G});
        send(3.7, x + 110.0f, y + 20.0f, {});
        send(3.8, x + 110.0f, y + 20.0f, {GLFW_KEY_X});
        send(3.9, x + 110.0f, y + 20.0f, {});
    };
    editorScenes.push_back(transformGrabPreview);

    EditorSceneSpec transformNumericPreview = transformGrabPreview;
    transformNumericPreview.filename = "scene-editor-transform-numeric-dark.png";
    transformNumericPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        expandPreviewOutliner(page, 2.0, {"环境", "角色组", "主角", "手臂", "灯光"});
        selectPreviewOutlinerRow(page, "主角", 3.2);
        const Rect panelRect = workspace.PanelRect(previewScenePanel);
        const float x = panelRect.x + panelRect.w * 0.30f;
        const float y = panelRect.y + panelRect.h * 0.55f;
        auto sendKeys = [&](double time, std::vector<int> keys) {
            UiInput in;
            in.time = time;
            in.mouseX = x;
            in.mouseY = y;
            in.keys = std::move(keys);
            (void)page.Update(in);
        };
        sendKeys(3.5, {});
        sendKeys(3.6, {GLFW_KEY_G});
        sendKeys(3.7, {GLFW_KEY_X});
        UiInput typed;
        typed.time = 3.8;
        typed.mouseX = x;
        typed.mouseY = y;
        for (char c : std::string("1.5")) {
            typed.chars.push_back(static_cast<unsigned char>(c));
            typed.keys.push_back(c == '.' ? GLFW_KEY_PERIOD
                                          : GLFW_KEY_0 + (c - '0'));
        }
        (void)page.Update(typed);
    };
    editorScenes.push_back(transformNumericPreview);

    EditorSceneSpec shapeObjectPreview;
    shapeObjectPreview.filename = "scene-editor-cube-dark.png";
    shapeObjectPreview.dark = true;
    shapeObjectPreview.mouseX = 900.0f;
    shapeObjectPreview.mouseY = 300.0f;
    shapeObjectPreview.panels = {PanelType::SceneEditor};
    shapeObjectPreview.setup = setupPreviewShapeScene;
    shapeObjectPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect meshHeader = workspace.SceneMeshHeaderRect(previewShapePanel);
        if (meshHeader.w > 1.0f) {
            ClickEditorPage(page, meshHeader.center().x, meshHeader.center().y, 3.55);
        }
        const Rect enabledField = workspace.ScenePropertyFieldRect(
            previewShapePanel, ScenePropertyField::MeshRendererMaterialFile);
        UiInput hover;
        hover.time = 3.95;
        hover.mouseX = enabledField.w > 1.0f ? enabledField.center().x : 1100.0f;
        hover.mouseY = enabledField.w > 1.0f ? enabledField.center().y : 380.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(shapeObjectPreview);

    EditorSceneSpec lightingPreview;
    lightingPreview.filename = "scene-editor-lighting-dark.png";
    lightingPreview.dark = true;
    lightingPreview.mouseX = 900.0f;
    lightingPreview.mouseY = 300.0f;
    lightingPreview.panels = {PanelType::SceneEditor};
    lightingPreview.setup = [&](EditorWorkspace& workspace) {
        setupPreviewLightingScene(workspace);
    };
    lightingPreview.beforeRender = [&](EditorPage& page) {
        selectPreviewOutlinerRow(page, "点光源", 3.2);
        collapsePreviewTransformCard(page, 3.4);
    };
    editorScenes.push_back(lightingPreview);

    EditorSceneSpec shadowPreview;
    shadowPreview.filename = "scene-editor-shadows-dark.png";
    shadowPreview.dark = true;
    shadowPreview.mouseX = 900.0f;
    shadowPreview.mouseY = 300.0f;
    shadowPreview.panels = {PanelType::SceneEditor};
    shadowPreview.setup = [&](EditorWorkspace& workspace) {
        setupPreviewShadowScene(workspace);
    };
    shadowPreview.beforeRender = [&](EditorPage& page) {
        selectPreviewOutlinerRow(page, "平行光", 3.2);
        collapsePreviewTransformCard(page, 3.4);
    };
    editorScenes.push_back(shadowPreview);

    EditorSceneSpec penumbraPreview;
    penumbraPreview.filename = "scene-editor-soft-penumbra-dark.png";
    penumbraPreview.dark = true;
    penumbraPreview.mouseX = 900.0f;
    penumbraPreview.mouseY = 300.0f;
    penumbraPreview.panels = {PanelType::SceneEditor};
    penumbraPreview.setup = [&](EditorWorkspace& workspace) {
        setupPreviewPenumbraScene(workspace);
    };
    penumbraPreview.beforeRender = [&](EditorPage& page) {
        selectPreviewOutlinerRow(page, "点光源", 3.2);
        collapsePreviewTransformCard(page, 3.4);
    };
    editorScenes.push_back(penumbraPreview);

    EditorSceneSpec shapeMeshPropertiesPreview = shapeObjectPreview;
    shapeMeshPropertiesPreview.filename = "scene-editor-mesh-renderer-dark.png";
    shapeMeshPropertiesPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        scrollPreviewProperties(page, 2, 3.6);
        const Rect metallicField = workspace.ScenePropertyFieldRect(
            previewShapePanel, ScenePropertyField::MeshRendererMaterialFile);
        UiInput hover;
        hover.time = 3.95;
        hover.mouseX = metallicField.w > 1.0f ? metallicField.center().x : 1100.0f;
        hover.mouseY = metallicField.w > 1.0f ? metallicField.center().y : 380.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(shapeMeshPropertiesPreview);
