// Preview/test fixture setup, offscreen render helpers, and sample editor/settings scenes.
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
    SettingsPage::Tab tab = SettingsPage::Tab::Shortcuts;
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
    page.SetTab(scene.tab);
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
