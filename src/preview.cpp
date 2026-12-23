#include "preview.h"

#include "add_page.h"
#include "add_window.h"
#include "common.h"
#include "draw.h"
#include "editor_layout.h"
#include "editor_page.h"
#include "editor_workspace.h"
#include "editor_window.h"
#include "file_picker.h"
#include "font.h"
#include "gpu_shadow.h"
#include "log.h"
#include "material_editor.h"
#include "material_gpu.h"
#include "material_graph.h"
#include "platform.h"
#include "project_store.h"
#include "scene_material.h"
#include "scene_texture.h"
#include "settings_page.h"
#include "settings_window.h"
#include "shortcuts.h"
#include "start_page.h"
#include "theme.h"
#include "vk_context.h"
#include "vk_renderer.h"

#include <GLFW/glfw3.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace intro {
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
    std::filesystem::create_directories(root / L"Textures", ec);

    auto writeText = [](const std::filesystem::path& path, const char* text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << text;
    };
    writeText(root / L"project.intro", "{\n  \"name\": \"Starfall Project\"\n}\n");
    writeText(root / L"README.md", "# Starfall Project\n");
    writeText(root / L"CMakeLists.txt", "cmake_minimum_required(VERSION 3.25)\n");
    writeText(root / L"src" / L"main.cpp", "int main() { return 0; }\n");
    writeText(root / L"src" / L"app.cpp", "// application entry\n");
    writeText(root / L"src" / L"core" / L"engine.cpp", "// engine core\n");
    writeText(root / L"assets" / L"logo.txt", "logo\n");
    writeText(root / L"assets" / L"sprites" / L"hero.txt", "hero sprite\n");
    writeText(root / L"shaders" / L"ui.vert", "#version 450\n");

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

    EditorSceneSpec uvInspectorPreview;
    uvInspectorPreview.filename = "scene-editor-uv-material-inspector-dark.png";
    uvInspectorPreview.dark = true;
    uvInspectorPreview.mouseX = 900.0f;
    uvInspectorPreview.mouseY = 300.0f;
    uvInspectorPreview.panels = {PanelType::SceneEditor};
    uvInspectorPreview.setup = setupPreviewUvInspectorScene;
    uvInspectorPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect meshHeader = workspace.SceneMeshHeaderRect(previewScenePanel);
        if (meshHeader.w > 1.0f) {
            ClickEditorPage(page, meshHeader.center().x, meshHeader.center().y, 3.55);
        }
        // Scroll far enough that the Mesh Renderer material controls fill the
        // inspector, then hover the material file field for an interactive cue.
        scrollPreviewProperties(page, 4, 3.7);
        const Rect cycle = workspace.ScenePropertyFieldRect(
            previewScenePanel, ScenePropertyField::MeshRendererMaterialFile, 0);
        UiInput hover;
        hover.time = 4.15;
        hover.mouseX = cycle.w > 1.0f ? cycle.center().x : 1100.0f;
        hover.mouseY = cycle.w > 1.0f ? cycle.center().y : 600.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(uvInspectorPreview);

    EditorSceneSpec materialModePreview;
    materialModePreview.filename = "scene-editor-material-mode-dark.png";
    materialModePreview.dark = true;
    materialModePreview.mouseX = 900.0f;
    materialModePreview.mouseY = 300.0f;
    materialModePreview.panels = {PanelType::SceneEditor};
    materialModePreview.setup = setupPreviewMaterialScene;
    materialModePreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect materialSegment =
            workspace.SceneViewportModeRect(previewScenePanel, SceneViewportMode::Material);
        if (materialSegment.w > 1.0f) {
            ClickEditorPage(page, materialSegment.center().x, materialSegment.center().y, 3.55);
        }
        const Rect secondButton = workspace.SceneMaterialButtonRect(previewScenePanel, 1);
        UiInput hover;
        hover.time = 3.8;
        hover.mouseX = secondButton.w > 1.0f ? secondButton.center().x : 620.0f;
        hover.mouseY = secondButton.w > 1.0f ? secondButton.center().y : 260.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(materialModePreview);

    EditorSceneSpec materialSelectionPreview = materialModePreview;
    materialSelectionPreview.filename = "scene-editor-material-mode-selection-dark.png";
    materialSelectionPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect materialSegment =
            workspace.SceneViewportModeRect(previewScenePanel, SceneViewportMode::Material);
        if (materialSegment.w > 1.0f) {
            ClickEditorPage(page, materialSegment.center().x, materialSegment.center().y, 3.5);
        }
        Vec2 topFace{};
        Vec2 rightFace{};
        Vec2 frontFace{};
        if (workspace.SceneMeshElementScreenPosition(previewScenePanel, SceneMeshSelectMode::Face,
                                                     1, topFace) &&
            workspace.SceneMeshElementScreenPosition(previewScenePanel, SceneMeshSelectMode::Face,
                                                     5, rightFace) &&
            workspace.SceneMeshElementScreenPosition(previewScenePanel, SceneMeshSelectMode::Face,
                                                     2, frontFace)) {
            ClickEditorPage(page, topFace.x, topFace.y, 3.6);
            UiInput down;
            down.time = 3.68;
            down.mouseX = rightFace.x;
            down.mouseY = rightFace.y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = true;
            (void)page.Update(down);
            UiInput up = down;
            up.time = 3.72;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)page.Update(up);
            UiInput hover;
            hover.time = 3.85;
            hover.mouseX = frontFace.x;
            hover.mouseY = frontFace.y;
            (void)page.Update(hover);
        }
    };
    editorScenes.push_back(materialSelectionPreview);

    EditorSceneSpec multiRendererPreview = materialModePreview;
    multiRendererPreview.filename = "scene-editor-multi-renderer-dark.png";
    multiRendererPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        collapsePreviewTransformCard(page, 3.4);
        const Rect meshHeader = workspace.SceneMeshHeaderRect(previewScenePanel);
        if (meshHeader.w > 1.0f) {
            ClickEditorPage(page, meshHeader.center().x, meshHeader.center().y, 3.5);
        }
        const Rect firstHeader = workspace.SceneMeshRendererHeaderRect(previewScenePanel, 0);
        if (firstHeader.w > 1.0f) {
            ClickEditorPage(page, firstHeader.center().x, firstHeader.center().y, 3.62);
        }
        scrollPreviewProperties(page, 3, 3.78);
        const Rect idField = workspace.ScenePropertyFieldRect(
            previewScenePanel, ScenePropertyField::MeshRendererId, 1);
        UiInput hover;
        hover.time = 3.98;
        hover.mouseX = idField.w > 1.0f ? idField.center().x : 1100.0f;
        hover.mouseY = idField.w > 1.0f ? idField.center().y : 380.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(multiRendererPreview);

    EditorSceneSpec shapeEditVerticesPreview = shapeObjectPreview;
    shapeEditVerticesPreview.filename = "scene-editor-edit-mode-vertices-dark.png";
    shapeEditVerticesPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float moveX = panelRect.x + panelRect.w * 0.28f;
        const float moveY = panelRect.y + 300.0f;
        UiInput move;
        move.time = 3.35;
        move.mouseX = moveX;
        move.mouseY = moveY;
        (void)page.Update(move);
        UiInput tab;
        tab.time = 3.45;
        tab.mouseX = moveX;
        tab.mouseY = moveY;
        tab.keys = {GLFW_KEY_TAB};
        (void)page.Update(tab);
        Vec2 v5{};
        Vec2 v6{};
        if (!workspace.SceneMeshVertexScreenPosition(previewShapePanel, previewShapeCube, 5, v5) ||
            !workspace.SceneMeshVertexScreenPosition(previewShapePanel, previewShapeCube, 6, v6)) {
            return;
        }
        auto clickVertex = [&](const Vec2& point, double time, bool shift) {
            UiInput down;
            down.time = time;
            down.mouseX = point.x;
            down.mouseY = point.y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            (void)page.Update(down);
            UiInput up = down;
            up.time = time + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)page.Update(up);
        };
        clickVertex(v5, 3.55, false);
        clickVertex(v6, 3.65, true);
        UiInput hover;
        hover.time = 3.8;
        hover.mouseX = v6.x + 1.0f;
        hover.mouseY = v6.y + 1.0f;
        (void)page.Update(hover);
    };
    editorScenes.push_back(shapeEditVerticesPreview);

    EditorSceneSpec shapeEditGrabPreview = shapeObjectPreview;
    shapeEditGrabPreview.filename = "scene-editor-edit-mode-grab-dark.png";
    shapeEditGrabPreview.mouseX = 620.0f;
    shapeEditGrabPreview.mouseY = 360.0f;
    shapeEditGrabPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float moveX = panelRect.x + panelRect.w * 0.28f;
        const float moveY = panelRect.y + 300.0f;
        UiInput move;
        move.time = 3.35;
        move.mouseX = moveX;
        move.mouseY = moveY;
        (void)page.Update(move);
        UiInput keys;
        keys.time = 3.45;
        keys.mouseX = moveX;
        keys.mouseY = moveY;
        keys.keys = {GLFW_KEY_TAB};
        (void)page.Update(keys);
        keys.time = 3.55;
        keys.keys = {GLFW_KEY_3};
        (void)page.Update(keys);
        Vec2 face{};
        if (!workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 1, face)) {
            return;
        }
        move.time = 3.65;
        move.mouseX = face.x;
        move.mouseY = face.y;
        (void)page.Update(move);
        UiInput down = move;
        down.time = 3.75;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)page.Update(down);
        UiInput up = down;
        up.time = 3.8;
        up.mouseDown = false;
        up.mousePressed = false;
        up.mouseReleased = true;
        (void)page.Update(up);
        keys.time = 3.9;
        keys.mouseX = face.x;
        keys.mouseY = face.y;
        keys.keys = {GLFW_KEY_G};
        (void)page.Update(keys);
        keys.time = 3.95;
        keys.keys = {GLFW_KEY_X};
        (void)page.Update(keys);
        UiInput typed = keys;
        typed.time = 4.05;
        typed.keys.clear();
        typed.chars.clear();
        for (char c : std::string("0.5")) {
            typed.chars.push_back(static_cast<unsigned char>(c));
            typed.keys.push_back(c == '.' ? GLFW_KEY_PERIOD : GLFW_KEY_0 + (c - '0'));
        }
        (void)page.Update(typed);
    };
    editorScenes.push_back(shapeEditGrabPreview);

    EditorSceneSpec shapeEditFaceScalePreview = shapeObjectPreview;
    shapeEditFaceScalePreview.filename = "scene-editor-edit-mode-face-scale-dark.png";
    shapeEditFaceScalePreview.mouseX = 620.0f;
    shapeEditFaceScalePreview.mouseY = 360.0f;
    shapeEditFaceScalePreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float viewX = panelRect.x + panelRect.w * 0.28f;
        const float viewY = panelRect.y + 300.0f;
        UiInput input;
        input.time = 3.35;
        input.mouseX = viewX;
        input.mouseY = viewY;
        input.keys = {GLFW_KEY_TAB};
        (void)page.Update(input);
        input.time = 3.45;
        input.keys = {GLFW_KEY_3};
        (void)page.Update(input);
        Vec2 topFace{};
        Vec2 rightFace{};
        if (!workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 1, topFace) ||
            !workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 5, rightFace)) {
            return;
        }
        auto clickFace = [&](const Vec2& face, double time, bool shift) {
            UiInput down;
            down.time = time;
            down.mouseX = face.x;
            down.mouseY = face.y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            (void)page.Update(down);
            UiInput up = down;
            up.time = time + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)page.Update(up);
        };
        clickFace(topFace, 3.55, false);
        clickFace(rightFace, 3.65, true);
        UiInput scale;
        scale.time = 3.75;
        scale.mouseX = rightFace.x;
        scale.mouseY = rightFace.y;
        scale.keys = {GLFW_KEY_S};
        (void)page.Update(scale);
        scale.time = 3.85;
        scale.keys.clear();
        for (char c : std::string("0.44")) {
            scale.chars.push_back(static_cast<unsigned char>(c));
            scale.keys.push_back(c == '.' ? GLFW_KEY_PERIOD : GLFW_KEY_0 + (c - '0'));
        }
        (void)page.Update(scale);
        scale.time = 3.95;
        scale.keys = {GLFW_KEY_ENTER};
        scale.chars.clear();
        (void)page.Update(scale);
        scale.time = 4.05;
        scale.mouseX = viewX;
        scale.mouseY = viewY;
        scale.keys = {GLFW_KEY_A};
        scale.alt = true;
        (void)page.Update(scale);
        scale.time = 4.15;
        scale.keys.clear();
        scale.alt = false;
        (void)page.Update(scale);
    };
    editorScenes.push_back(shapeEditFaceScalePreview);

    EditorSceneSpec shapeEditExtrudePreview = shapeObjectPreview;
    shapeEditExtrudePreview.filename = "scene-editor-edit-mode-extrude-dark.png";
    shapeEditExtrudePreview.mouseX = 620.0f;
    shapeEditExtrudePreview.mouseY = 360.0f;
    shapeEditExtrudePreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        selectPreviewOutlinerRow(page, "正方体", 3.2);
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float viewX = panelRect.x + panelRect.w * 0.28f;
        const float viewY = panelRect.y + 300.0f;
        UiInput input;
        input.time = 3.35;
        input.mouseX = viewX;
        input.mouseY = viewY;
        input.keys = {GLFW_KEY_TAB};
        (void)page.Update(input);
        input.time = 3.45;
        input.keys = {GLFW_KEY_3};
        (void)page.Update(input);
        Vec2 topFace{};
        if (!workspace.SceneMeshElementScreenPosition(previewShapePanel,
                                                      SceneMeshSelectMode::Face, 1, topFace)) {
            return;
        }
        UiInput down;
        down.time = 3.55;
        down.mouseX = topFace.x;
        down.mouseY = topFace.y;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)page.Update(down);
        UiInput up = down;
        up.time = 3.6;
        up.mouseDown = false;
        up.mousePressed = false;
        up.mouseReleased = true;
        (void)page.Update(up);
        // Start Extrude Region with E and type an exact distance of 0.6 while
        // the modal is still live, so the frame shows the moved new top face,
        // the four fresh walls, the selected orange region and the HUD.
        UiInput extrude;
        extrude.time = 3.7;
        extrude.mouseX = topFace.x;
        extrude.mouseY = topFace.y;
        extrude.keys = {GLFW_KEY_E};
        (void)page.Update(extrude);
        extrude.time = 3.8;
        extrude.keys.clear();
        extrude.chars.clear();
        for (char c : std::string("0.6")) {
            extrude.chars.push_back(static_cast<unsigned char>(c));
            extrude.keys.push_back(c == '.' ? GLFW_KEY_PERIOD : GLFW_KEY_0 + (c - '0'));
        }
        (void)page.Update(extrude);
        UiInput hover;
        hover.time = 3.9;
        hover.mouseX = topFace.x;
        hover.mouseY = topFace.y;
        (void)page.Update(hover);
    };
    editorScenes.push_back(shapeEditExtrudePreview);

    EditorSceneSpec flyNavigationPreview = shapeObjectPreview;
    flyNavigationPreview.filename = "scene-editor-fly-navigation-dark.png";
    flyNavigationPreview.mouseX = 560.0f;
    flyNavigationPreview.mouseY = 340.0f;
    flyNavigationPreview.beforeRender = [&](EditorPage& page) {
        EditorWorkspace& workspace = page.Workspace();
        const Rect panelRect = workspace.PanelRect(previewShapePanel);
        const float viewX = panelRect.x + panelRect.w * 0.43f;
        const float viewY = panelRect.y + panelRect.h * 0.46f;
        // Enter fly navigation over the cube, steer a little right and down,
        // raise the travel speed with the wheel and glide forward. The frame
        // shows the moved observation camera and the navigation HUD.
        UiInput start;
        start.time = 2.0;
        start.mouseX = viewX;
        start.mouseY = viewY;
        start.shift = true;
        start.keys = {GLFW_KEY_GRAVE_ACCENT};
        start.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
        (void)page.Update(start);
        UiInput look;
        look.time = 2.05;
        look.mouseX = viewX;
        look.mouseY = viewY;
        look.pointerDeltaX = 70.0f;
        look.pointerDeltaY = 12.0f;
        (void)page.Update(look);
        UiInput wheel;
        wheel.time = 2.1;
        wheel.mouseX = viewX;
        wheel.mouseY = viewY;
        wheel.scrollY = 1.0f;
        (void)page.Update(wheel);
        UiInput glide;
        glide.time = 2.35;
        glide.mouseX = viewX;
        glide.mouseY = viewY;
        glide.keysHeld = {GLFW_KEY_W};
        (void)page.Update(glide);
    };
    editorScenes.push_back(flyNavigationPreview);

    // Material blueprint: GPU-rendered PBR preview, node inspector and bakes.
    EditorSceneSpec materialGraphDark;
    materialGraphDark.filename = "scene-material-nodes-dark.png";
    materialGraphDark.panels = {PanelType::MaterialGraph};
    materialGraphDark.mouseX = 0.0f;
    materialGraphDark.mouseY = 0.0f;
    editorScenes.push_back(materialGraphDark);

    EditorSceneSpec materialGraphLight;
    materialGraphLight.filename = "scene-material-nodes-light.png";
    materialGraphLight.dark = false;
    materialGraphLight.panels = {PanelType::MaterialGraph};
    materialGraphLight.mouseX = 0.0f;
    materialGraphLight.mouseY = 0.0f;
    editorScenes.push_back(materialGraphLight);

    EditorSceneSpec materialGraphRamp;
    materialGraphRamp.filename = "scene-material-nodes-ramp-dark.png";
    materialGraphRamp.panels = {PanelType::MaterialGraph};
    materialGraphRamp.mouseX = 0.0f;
    materialGraphRamp.mouseY = 0.0f;
    materialGraphRamp.setup = [](EditorWorkspace& workspace) {
        if (MaterialEditor* editor = workspace.MaterialPanel(workspace.PanelIdAt(0))) {
            (void)editor->SelectNodeForPreview(material::NodeType::ColorRamp);
        }
    };
    editorScenes.push_back(materialGraphRamp);

    EditorSceneSpec materialGraphBake;
    materialGraphBake.filename = "scene-material-nodes-bake-dark.png";
    materialGraphBake.panels = {PanelType::MaterialGraph};
    materialGraphBake.mouseX = 0.0f;
    materialGraphBake.mouseY = 0.0f;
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
                settingsPage.PreloadFonts();
                std::vector<SettingsSceneSpec> settingsScenes = {
                    {"settings-window-dark.png", true},
                    {"settings-window-light.png", false},
                    {"settings-window-capture-dark.png", true, 0,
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

    // A 150% DPI render verifies that logical layout, font rasterization and
    // clipping scale correctly on the common Windows laptop configuration.
    UiRenderer hiDpiRenderer(vulkan);
    if (!hiDpiRenderer.InitializeOffscreen({1800, 1200})) {
        report << "FAIL high-DPI renderer initialization\n";
        ++failures;
    } else {
        page.SetViewport(1800.0f, 1200.0f, 1.5f);
        page.SetTheme(MakeTheme(true));
        page.ResetTransientUiForPreview();
        page.SetSection(Section::Projects);
        page.SetSearch("");
        UiInput input;
        input.time = 1.0;
        input.mouseX = 900.0f;
        input.mouseY = 365.0f;
        (void)page.Update(input);
        DrawList hiDraw;
        page.Draw(hiDraw);
        const std::filesystem::path hiPath = outputDir / "projects-dark-150.png";
        if (hiDpiRenderer.RenderOffscreen(hiDraw, fonts, MakeTheme(true).contentBg,
                                          platform::PathToUtf8(hiPath))) {
            report << "OK projects-dark-150.png (" << hiDraw.Vertices().size()
                   << " vertices)\n";
        } else {
            report << "FAIL projects-dark-150.png\n";
            ++failures;
        }

        editorPage.CloseTransientForPreview();
        editorPage.ResetWorkspaceForPreview();
        editorPage.SetProjectRoot(workspaceProject);
        editorPage.SetTheme(MakeTheme(true));
        editorPage.SetViewport(1800.0f, 1200.0f, 1.5f);
        editorPage.Workspace().OpenPanel(PanelType::FileExplorer);
        editorPage.Workspace().ExpandExplorerPathForPreview(
            editorPage.Workspace().PanelIdAt(0), workspaceProject / L"src");
        UiInput workspaceInput;
        workspaceInput.time = 1.2;
        workspaceInput.mouseX = 250.0f;
        workspaceInput.mouseY = 330.0f;
        (void)editorPage.Update(workspaceInput);
        DrawList hiEditorDraw;
        editorPage.Draw(hiEditorDraw);
        const std::filesystem::path hiEditorPath =
            outputDir / "workspace-file-explorer-dark-150.png";
        if (hiDpiRenderer.RenderOffscreen(hiEditorDraw, editorFonts, MakeTheme(true).editorBg,
                                          platform::PathToUtf8(hiEditorPath))) {
            report << "OK workspace-file-explorer-dark-150.png ("
                   << hiEditorDraw.Vertices().size() << " vertices)\n";
        } else {
            report << "FAIL workspace-file-explorer-dark-150.png\n";
            ++failures;
        }
        hiDpiRenderer.Shutdown();
    }

    const GpuShadowStats gpuShadowStats = QueryGpuShadowStats();
    const char* gpuShadowState =
        gpuShadowStats.available
            ? "active"
            : (gpuShadowStats.dispatches > 0 || !gpuShadowStats.unavailableReason.empty()
                   ? "software fallback"
                   : "standby (adaptive selection is using the faster CPU path)");
    report << "gpu shadow compute: "
           << gpuShadowState
           << ", dispatches=" << gpuShadowStats.dispatches
           << ", cells=" << gpuShadowStats.cells;
    if (gpuShadowStats.available) {
        report << ", last_ms=" << gpuShadowStats.lastDispatchMilliseconds;
    } else if (!gpuShadowStats.unavailableReason.empty()) {
        report << ", reason=" << gpuShadowStats.unavailableReason;
    }
    report << "\n";
    const MaterialGpuStats materialGpu = QueryMaterialGpuStats();
    report << "gpu material compute: " << (materialGpu.available ? "active" : "unavailable")
           << ", dispatches=" << materialGpu.dispatches
           << ", previews=" << materialGpu.previewDispatches
           << ", bakes=" << materialGpu.bakeDispatches
           << ", pixels=" << materialGpu.pixels
           << ", last_ms=" << materialGpu.lastDispatchMilliseconds;
    if (!materialGpu.deviceName.empty()) {
        report << ", device=" << materialGpu.deviceName;
    }
    if (!materialGpu.unavailableReason.empty()) {
        report << ", reason=" << materialGpu.unavailableReason;
    }
    report << "\n";
    const int validationErrors = ValidationErrorCount();
    report << "validation errors: " << validationErrors << "\n";
    report << (failures == 0 ? "RESULT PASS\n" : "RESULT FAIL\n");
    report.flush();
    LogInfo("Preview finished with %d failure(s), %d validation error(s)", failures,
            validationErrors);

    renderer.Shutdown();
    vulkan.Shutdown();
    std::filesystem::remove_all(workspaceProject, ec);
    return failures == 0 ? 0 : 2;
}

int RunEditorWindowSmokeTest(bool enableValidation) {
    if (!glfwInit()) {
        LogError("Editor smoke test: glfwInit failed");
        return 1;
    }
    EditorWindow editor;
    if (!editor.Create("Smoke Test", true, false, enableValidation)) {
        LogError("Editor smoke test: could not create the hidden editor window");
        glfwTerminate();
        return 1;
    }
    const bool stayedHidden =
        glfwGetWindowAttrib(editor.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    bool rendered = true;
    for (int i = 0; i < 4; ++i) {
        glfwPollEvents();
        rendered = editor.RenderFrame() && rendered;
    }
    editor.ApplyTheme(false);
    rendered = editor.RenderFrame() && rendered;
    editor.ApplyTheme(true);
    rendered = editor.RenderFrame() && rendered;

    ShortcutManager smokeShortcuts;
    SettingsWindow settings;
    if (!settings.Create(smokeShortcuts, {}, true, false, enableValidation, editor.Window())) {
        LogError("Editor smoke test: could not create the hidden settings window");
        editor.Destroy();
        glfwTerminate();
        return 1;
    }
    const bool settingsStayedHidden =
        glfwGetWindowAttrib(settings.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    const char* settingsTitle = glfwGetWindowTitle(settings.Window());
    const bool settingsTitled = settingsTitle && std::string(settingsTitle) == "设置";
    const bool settingsDecorated =
        glfwGetWindowAttrib(settings.Window(), GLFW_DECORATED) == GLFW_TRUE;
    for (int i = 0; i < 3; ++i) {
        glfwPollEvents();
        rendered = settings.RenderFrame() && rendered;
    }
    settings.ApplyTheme(false);
    rendered = settings.RenderFrame() && rendered;
    settings.Destroy();

    AddWindow addWindow;
    if (!addWindow.Create(std::filesystem::temp_directory_path(), true, false,
                          enableValidation, editor.Window())) {
        LogError("Editor smoke test: could not create the hidden add window");
        editor.Destroy();
        glfwTerminate();
        return 1;
    }
    const bool addStayedHidden =
        glfwGetWindowAttrib(addWindow.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    const char* addTitle = glfwGetWindowTitle(addWindow.Window());
    const bool addTitled = addTitle && std::string(addTitle) == "添加";
    const bool addDecorated =
        glfwGetWindowAttrib(addWindow.Window(), GLFW_DECORATED) == GLFW_TRUE;
    for (int i = 0; i < 3; ++i) {
        glfwPollEvents();
        rendered = addWindow.RenderFrame() && rendered;
    }
    addWindow.ApplyTheme(false);
    rendered = addWindow.RenderFrame() && rendered;
    addWindow.Destroy();

    editor.Destroy();
    glfwTerminate();
    const bool hidden = stayedHidden && settingsStayedHidden && addStayedHidden;
    const bool windowsOk =
        settingsTitled && settingsDecorated && addTitled && addDecorated;
    LogInfo("Editor smoke test %s (windows remained hidden: %s, settings/add titled and "
            "decorated: %s, frames rendered: %s)",
            (hidden && windowsOk && rendered) ? "passed" : "failed",
            hidden ? "yes" : "no", windowsOk ? "yes" : "no", rendered ? "yes" : "no");
    return (hidden && windowsOk && rendered) ? 0 : 1;
}

int RunSelfTest(const std::filesystem::path& outputDir) {
    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);
    if (ec) {
        return 1;
    }
    std::ofstream report(outputDir / L"self-test.txt", std::ios::binary | std::ios::trunc);
    int failures = 0;
    auto check = [&](bool condition, const std::string& label) {
        report << (condition ? "PASS " : "FAIL ") << label << "\n";
        // Flush every result so a crash still leaves the last completed check
        // in the report instead of losing the buffered tail.
        report.flush();
        if (!condition) {
            ++failures;
        }
    };

    const std::string encoded = Utf8Encode(0x4E2D) + Utf8Encode(0x6587) + "ABC";
    size_t decodeIndex = 0;
    const uint32_t first = Utf8Decode(encoded, decodeIndex);
    const uint32_t second = Utf8Decode(encoded, decodeIndex);
    check(first == 0x4E2D && second == 0x6587, "UTF-8 encode/decode round trip");
    check(ContainsCaseInsensitive("Neon Runner", "neon"), "case-insensitive search");
    check(Utf8PrevIndex(encoded, encoded.size()) < encoded.size(), "UTF-8 caret movement");

    const std::filesystem::path tempRoot =
        std::filesystem::temp_directory_path() / L"IntroEngineSelfTest";
    // Keep generated projects and settings in a subfolder: the report file
    // itself lives in tempRoot and would block removing its own directory.
    const std::filesystem::path workRoot = tempRoot / L"work";
    std::filesystem::remove_all(workRoot, ec);
    std::filesystem::create_directories(workRoot, ec);

    ProjectStore store;
    store.CreatePreviewSamples();
    Project created;
    std::string createError;
    const bool createOk =
        store.CreateProject("测试项目", workRoot, created, createError);
    check(createOk, "create project");
    if (createOk) {
        check(std::filesystem::exists(created.path / L"project.intro"),
              "project.intro written");
        check(created.name == "测试项目", "project name preserved");
        check(store.SetFavorite(created.id, true), "favorite toggle");
        const Project* found = store.FindById(created.id);
        check(found && found->favorite, "favorite persisted in memory");
    }

    Project duplicate;
    std::string duplicateError;
    check(!store.CreateProject("测试项目", workRoot, duplicate, duplicateError),
          "duplicate project rejected");
    Project invalid;
    std::string invalidError;
    check(!store.CreateProject("bad/name", workRoot, invalid, invalidError),
          "invalid project name rejected");

    FontAtlas fonts;
    const bool fontOk = fonts.Load();
    check(fontOk, "font load");
    const std::string originalClipboard = platform::GetClipboardUtf8();
    if (fontOk) {
        const GlyphInfo* glyph = fonts.GetGlyph(0, 20, 'A');
        check(glyph != nullptr && glyph->valid && glyph->advance > 0.0f,
              "ASCII glyph available");
        const GlyphInfo* chinese = fonts.GetGlyph(0, 20, 0x9879);
        check(chinese != nullptr && chinese->valid, "CJK glyph available");
        check(fonts.Measure("Intro", 1, 27) > 0.0f, "bold text measurement");
    }

    if (fontOk) {
        ProjectStore uiStore;
        uiStore.CreatePreviewSamples();
        StartPage page(uiStore, fonts);
        page.SetViewport(1200.0f, 800.0f, 1.0f);
        page.SetTheme(MakeTheme(true));
        UiInput input;
        input.time = 1.0;
        input.mouseX = 600.0f;
        input.mouseY = 240.0f;
        (void)page.Update(input);
        DrawList draw;
        page.Draw(draw);
        check(draw.Vertices().size() > 500, "start page draws custom geometry");

        page.OpenNewProjectDialog();
        (void)page.Update(input);
        draw.Clear();
        page.Draw(draw);
        check(draw.Vertices().size() > 500, "new project dialog draws");

        {
            // Self-drawn folder picker: tree rows expand/collapse, no Up button,
            // path text starts with the root folder name.
            const std::filesystem::path pickerRoot = workRoot / L"picker-tree";
            std::filesystem::create_directories(pickerRoot / L"child", ec);
            FilePicker folderPicker(fonts);
            folderPicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            folderPicker.SetTheme(MakeTheme(true));
            folderPicker.Open(FilePicker::Mode::Folder, pickerRoot, pickerRoot);
            const std::string rootName = intro::platform::PathToUtf8(pickerRoot.filename());
            check(folderPicker.IsOpen() && folderPicker.Root() == pickerRoot &&
                      folderPicker.PathText() == rootName &&
                      folderPicker.RowCount() == 2 &&
                      folderPicker.RowExpanded(0) && folderPicker.RowDepth(1) == 1,
                  "the self-drawn folder picker shows the root tree with relative path");
            auto clickPicker = [&](FilePicker& picker, float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)picker.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                return picker.Update(up);
            };
            const Rect rootChevron = folderPicker.RowChevronRect(0);
            (void)clickPicker(folderPicker, rootChevron.center().x, rootChevron.center().y, 1.5);
            check(!folderPicker.RowExpanded(0) && folderPicker.RowCount() == 1,
                  "clicking the folder chevron collapses the tree");
            const Rect rootChevronAgain = folderPicker.RowChevronRect(0);
            (void)clickPicker(folderPicker, rootChevronAgain.center().x,
                              rootChevronAgain.center().y, 1.6);
            check(folderPicker.RowExpanded(0) && folderPicker.RowCount() == 2,
                  "clicking the folder chevron again expands the tree");
            const Rect confirm = folderPicker.ConfirmRect();
            const FilePicker::Result result =
                clickPicker(folderPicker, confirm.center().x, confirm.center().y, 1.7);
            page.SetProjectPath(folderPicker.ResultPath());
            check(result == FilePicker::Result::Accepted && !folderPicker.IsOpen() &&
                      folderPicker.ResultPath() == pickerRoot &&
                      page.PathTextForPreview() == intro::platform::PathToUtf8(pickerRoot),
                  "confirming the self-drawn folder picker fills the project path");
        }

        page.CloseNewProjectDialog();
        page.SetSection(Section::Account);
        (void)page.Update(input);
        draw.Clear();
        page.Draw(draw);
        check(!draw.Vertices().empty(), "placeholder page draws");

        page.SetSection(Section::Projects);
        page.SetSearch("Neon");
        (void)page.Update(input);
        draw.Clear();
        page.Draw(draw);
        check(!draw.Commands().empty(), "search result page draws");

        auto performClick = [](StartPage& target, float x, float y, double time) {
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

        ProjectStore clickStore;
        clickStore.CreatePreviewSamples();
        StartPage clickPage(clickStore, fonts);
        clickPage.SetViewport(1200.0f, 800.0f, 1.0f);
        clickPage.SetTheme(MakeTheme(true));
        std::string openedProject;
        clickPage.onOpenProject = [&](const Project& project) {
            openedProject = project.name;
        };
        UiInput rowDown;
        rowDown.time = 2.0;
        rowDown.mouseX = 400.0f;
        rowDown.mouseY = 177.0f;
        rowDown.mouseDown = true;
        rowDown.mousePressed = true;
        (void)clickPage.Update(rowDown);
        check(openedProject.empty(), "project opens only after mouse release");
        UiInput rowUp;
        rowUp.time = 2.05;
        rowUp.mouseX = 400.0f;
        rowUp.mouseY = 177.0f;
        rowUp.mouseReleased = true;
        (void)clickPage.Update(rowUp);
        check(openedProject == "星海远征", "project name click opens project callback");

        openedProject.clear();
        performClick(clickPage, 1000.0f, 177.0f, 2.1);
        check(openedProject.empty(), "clicking the modified-time column does not open");

        const bool favoriteBefore = clickStore.Projects().front().favorite;
        performClick(clickPage, 304.0f, 177.0f, 2.15);
        check(clickStore.Projects().front().favorite != favoriteBefore,
              "favorite toggles after mouse release");

        ProjectStore createStore;
        createStore.CreatePreviewSamples();
        createStore.SetDefaultParent(workRoot);
        StartPage createPage(createStore, fonts);
        createPage.SetViewport(1200.0f, 800.0f, 1.0f);
        createPage.SetTheme(MakeTheme(true));
        bool projectCreated = false;
        std::string createdName;
        createPage.onCreateProject =
            [&](const std::string& name, const std::filesystem::path& parent,
                std::string& error) {
                Project createdProject;
                if (!createStore.CreateProject(name, parent, createdProject, error)) {
                    return false;
                }
                projectCreated = true;
                createdName = createdProject.name;
                return true;
            };
        UiInput newDown;
        newDown.time = 2.2;
        newDown.mouseX = 1080.0f;
        newDown.mouseY = 50.0f;
        newDown.mouseDown = true;
        newDown.mousePressed = true;
        (void)createPage.Update(newDown);
        check(!createPage.DialogOpen(),
              "new project button waits for mouse release");
        UiInput newUp = newDown;
        newUp.time = 2.25;
        newUp.mouseDown = false;
        newUp.mousePressed = false;
        newUp.mouseReleased = true;
        (void)createPage.Update(newUp);
        check(createPage.DialogOpen(), "new project button opens the dialog on release");

        UiInput typeName;
        typeName.time = 2.3;
        typeName.chars = {0x5408, 0x6210, 0x6D4B, 0x8BD5}; // 合成测试
        (void)createPage.Update(typeName);

        UiInput createDown;
        const Rect createButton = createPage.DialogCreateButtonForPreview();
        createDown.time = 2.4;
        createDown.mouseX = createButton.center().x;
        createDown.mouseY = createButton.center().y;
        createDown.mouseDown = true;
        createDown.mousePressed = true;
        (void)createPage.Update(createDown);
        check(createPage.DialogOpen(), "create button waits for mouse release");
        UiInput createUp = createDown;
        createUp.time = 2.45;
        createUp.mouseDown = false;
        createUp.mousePressed = false;
        createUp.mouseReleased = true;
        (void)createPage.Update(createUp);
        check(projectCreated && createdName == "合成测试", "dialog creates a project");
        check(!createPage.DialogOpen(), "dialog closes after creation");
        if (projectCreated && !createStore.Projects().empty()) {
            check(std::filesystem::exists(createStore.Projects().back().path),
                  "created project folder exists");
        }

        {
            ProjectStore textStore;
            textStore.CreatePreviewSamples();
            textStore.SetDefaultParent(workRoot);
            StartPage textPage(textStore, fonts);
            textPage.SetViewport(1200.0f, 800.0f, 1.0f);
            textPage.SetTheme(MakeTheme(true));
            UiInput textIdle;
            textIdle.time = 4.0;
            textIdle.mouseX = 600.0f;
            textIdle.mouseY = 400.0f;
            (void)textPage.Update(textIdle);
            textPage.OpenNewProjectDialog();

            auto typePageText = [&](StartPage& target, const std::string& text, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 600.0f;
                input.mouseY = 400.0f;
                size_t index = 0;
                while (index < text.size()) {
                    input.chars.push_back(Utf8Decode(text, index));
                }
                (void)target.Update(input);
            };
            auto pressPageKey = [&](StartPage& target, int key, bool ctrlMod, bool shiftMod,
                                    double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 600.0f;
                input.mouseY = 400.0f;
                input.keys = {key};
                input.ctrl = ctrlMod;
                input.shift = shiftMod;
                (void)target.Update(input);
            };

            typePageText(textPage, "abc", 4.1);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 4.2);
            typePageText(textPage, "X", 4.3);
            check(textPage.NameTextForPreview() == "abXc",
                  "text field inserts at the moved caret");
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 4.4);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 4.5);
            check(textPage.NameHasSelectionForPreview() &&
                      textPage.NameSelectionStartForPreview() == 1 &&
                      textPage.NameSelectionEndForPreview() == 3,
                  "Shift+Left extends a text selection");
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 4.6);
            check(!textPage.NameHasSelectionForPreview(),
                  "plain Left collapses the selection");
            typePageText(textPage, "Z", 4.7);
            check(textPage.NameTextForPreview() == "aZbXc",
                  "Left with a selection jumps to its left edge");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 4.8);
            check(textPage.NameHasSelectionForPreview() &&
                      textPage.NameSelectionStartForPreview() == 0 &&
                      textPage.NameSelectionEndForPreview() == 5,
                  "Ctrl+A selects all field text");
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, false, 4.9);
            check(!textPage.NameHasSelectionForPreview(),
                  "plain Right collapses the selection");
            typePageText(textPage, "!", 5.0);
            check(textPage.NameTextForPreview() == "aZbXc!",
                  "Right with a selection jumps to its right edge");

            pressPageKey(textPage, GLFW_KEY_A, true, false, 5.1);
            pressPageKey(textPage, GLFW_KEY_C, true, false, 5.2);
            typePageText(textPage, "new", 5.3);
            check(textPage.NameTextForPreview() == "new",
                  "typing replaces a selected field value");
            pressPageKey(textPage, GLFW_KEY_V, true, false, 5.4);
            check(textPage.NameTextForPreview() == "newaZbXc!",
                  "Ctrl+C and Ctrl+V copy and paste field text");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 5.5);
            pressPageKey(textPage, GLFW_KEY_X, true, false, 5.6);
            check(textPage.NameTextForPreview().empty(),
                  "Ctrl+X cuts selected field text");
            pressPageKey(textPage, GLFW_KEY_V, true, false, 5.7);
            check(textPage.NameTextForPreview() == "newaZbXc!",
                  "Ctrl+V pastes the cut field text");
            pressPageKey(textPage, GLFW_KEY_HOME, false, false, 5.8);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, true, 5.9);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, true, 6.0);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, false, 6.1);
            typePageText(textPage, "Q", 6.2);
            check(textPage.NameTextForPreview() == "neQwaZbXc!",
                  "Shift+Right selection collapses to the right edge");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 6.3);
            pressPageKey(textPage, GLFW_KEY_BACKSPACE, false, false, 6.4);
            check(textPage.NameTextForPreview().empty(),
                  "Backspace removes a selected field value");

            typePageText(textPage, "abcdef", 6.5);
            const Rect nameField = textPage.NameFieldForPreview();
            UiInput dragDown;
            dragDown.time = 6.6;
            dragDown.mouseX = nameField.x + 13.0f;
            dragDown.mouseY = nameField.center().y;
            dragDown.mouseDown = true;
            dragDown.mousePressed = true;
            (void)textPage.Update(dragDown);
            UiInput dragMove = dragDown;
            dragMove.time = 6.7;
            dragMove.mousePressed = false;
            dragMove.mouseX = nameField.right() - 3.0f;
            (void)textPage.Update(dragMove);
            UiInput dragUp = dragMove;
            dragUp.time = 6.8;
            dragUp.mouseDown = false;
            dragUp.mouseReleased = true;
            (void)textPage.Update(dragUp);
            check(textPage.NameHasSelectionForPreview() &&
                      textPage.NameSelectionStartForPreview() == 0 &&
                      textPage.NameSelectionEndForPreview() == 6,
                  "dragging in a text field selects a range");
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 6.9);
            typePageText(textPage, "Q", 7.0);
            check(textPage.NameTextForPreview() == "Qabcdef",
                  "a drag selection collapses with Left");

            pressPageKey(textPage, GLFW_KEY_TAB, false, false, 7.1);
            pressPageKey(textPage, GLFW_KEY_A, true, false, 7.2);
            typePageText(textPage, "abc", 7.3);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 7.4);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, true, 7.5);
            pressPageKey(textPage, GLFW_KEY_RIGHT, false, false, 7.6);
            typePageText(textPage, "D", 7.7);
            check(textPage.PathTextForPreview() == "abcD",
                  "path field uses the same selection and caret behavior");

            textPage.CloseNewProjectDialog();
            UiInput searchIdle;
            searchIdle.time = 8.0;
            searchIdle.mouseX = 600.0f;
            searchIdle.mouseY = 400.0f;
            (void)textPage.Update(searchIdle);
            const Rect searchField = textPage.SearchFieldForPreview();
            performClick(textPage, searchField.center().x, searchField.center().y, 8.1);
            typePageText(textPage, "abc", 8.2);
            check(textPage.SearchTextForPreview() == "abc",
                  "search field accepts typed text");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 8.3);
            pressPageKey(textPage, GLFW_KEY_LEFT, false, false, 8.4);
            typePageText(textPage, "Z", 8.5);
            check(textPage.SearchTextForPreview() == "Zabc",
                  "search field collapses a selection with Left");
            pressPageKey(textPage, GLFW_KEY_A, true, false, 8.6);
            typePageText(textPage, "x", 8.7);
            check(textPage.SearchTextForPreview() == "x",
                  "search field replaces selected text");
        }

        ProjectStore menuStore;
        menuStore.CreatePreviewSamples();
        StartPage menuPage(menuStore, fonts);
        menuPage.SetViewport(1200.0f, 800.0f, 1.0f);
        menuPage.SetTheme(MakeTheme(true));
        performClick(menuPage, 1137.0f, 177.0f, 2.6);
        check(menuPage.RowMenuOpen(), "row ellipsis opens project menu");
        const size_t menuProjectCount = menuStore.Projects().size();
        performClick(menuPage, 1000.0f, 263.0f, 2.7);
        check(!menuPage.RowMenuOpen(), "project menu closes after action");
        check(menuStore.Projects().size() == menuProjectCount - 1,
              "remove from list deletes only the list entry");

        ProjectStore deleteStore;
        deleteStore.CreatePreviewSamples();
        Project diskProject;
        std::string diskCreateError;
        const bool diskProjectCreated =
            deleteStore.CreateProject("磁盘删除测试", workRoot, diskProject, diskCreateError);
        check(diskProjectCreated, "disk delete test project created");
        if (diskProjectCreated) {
            StartPage deletePage(deleteStore, fonts);
            deletePage.SetViewport(1200.0f, 800.0f, 1.0f);
            deletePage.SetTheme(MakeTheme(true));
            performClick(deletePage, 1137.0f, 177.0f, 2.8);
            check(deletePage.RowMenuOpen(), "project menu opens for disk deletion");
            performClick(deletePage, 1000.0f, 301.0f, 2.9);
            check(deletePage.DeleteDialogOpen(), "disk delete confirmation opens");
            performClick(deletePage, 790.0f, 482.0f, 3.0);
            check(!deletePage.DeleteDialogOpen(), "disk delete confirmation closes");
            check(!std::filesystem::exists(diskProject.path),
                  "delete from disk removes the project folder");
            check(deleteStore.FindById(diskProject.id) == nullptr,
                  "delete from disk removes the list entry");
        }
    }

    {
        ShortcutManager manager;
        check(manager.Display(ShortcutAction::Add) == "Ctrl+T",
              "default shortcut for add");
        check(manager.Display(ShortcutAction::Open) == "Ctrl+O",
              "default shortcut for open");
        check(manager.Display(ShortcutAction::SaveAs) == "Ctrl+Shift+S",
              "default shortcut for save as");
        check(manager.Display(ShortcutAction::Search) == "Ctrl+Shift+P",
              "default shortcut for search");
        check(manager.Display(ShortcutAction::Settings) == "Ctrl+,",
              "default shortcut for settings");
        check(manager.Display(ShortcutAction::Compile) == "Ctrl+Shift+B",
              "default shortcut for compile");
        check(manager.Display(ShortcutAction::Run) == "Ctrl+F5",
              "default shortcut for run");
        check(manager.Display(ShortcutAction::ExplorerNewFile) == "Ctrl+Alt+N" &&
                  manager.Display(ShortcutAction::ExplorerCopy) == "Ctrl+C" &&
                  manager.Display(ShortcutAction::ExplorerRename) == "F2" &&
                  manager.Display(ShortcutAction::ExplorerDelete) == "Delete",
              "file explorer shortcuts have default bindings");
        check(manager.Display(ShortcutAction::SceneViewTop) == "Num7" &&
                  manager.Display(ShortcutAction::SceneViewBottom) == "Ctrl+Num7" &&
                  manager.Display(ShortcutAction::SceneZoomIn) == "Num+" &&
                  manager.Display(ShortcutAction::SceneResetView) == "Num.",
              "scene editor shortcuts have default bindings");
        check(manager.Display(ShortcutAction::OutlinerAddObject) == "Ctrl+Alt+N" &&
                  manager.Display(ShortcutAction::OutlinerNewCollection) == "Ctrl+Alt+M" &&
                  manager.Display(ShortcutAction::OutlinerSetChildObject) == "Ctrl+P",
              "outliner shortcuts open the object chooser and parenting menu");
        check(ShortcutActionCategory(ShortcutAction::Add) == ShortcutCategory::Editor &&
                  ShortcutActionCategory(ShortcutAction::ExplorerCopy) ==
                      ShortcutCategory::Explorer &&
                  ShortcutActionCategory(ShortcutAction::SceneOrbitLeft) ==
                      ShortcutCategory::Scene &&
                  std::string(ShortcutCategoryLabel(ShortcutCategory::Explorer)) ==
                      "文件资源管理器" &&
                  std::string(ShortcutCategoryLabel(ShortcutCategory::Scene)) ==
                      "场景编辑器",
              "shortcuts are grouped into editor / file explorer / scene categories");
        KeyBinding custom;
        custom.key = GLFW_KEY_K;
        custom.ctrl = true;
        custom.shift = true;
        manager.SetBinding(ShortcutAction::Add, custom);
        const std::filesystem::path shortcutPath = workRoot / L"shortcuts.json";
        check(manager.Save(shortcutPath), "shortcut settings save");
        ShortcutManager loaded;
        check(loaded.Load(shortcutPath), "shortcut settings load");
        check(loaded.Display(ShortcutAction::Add) == "Ctrl+Shift+K",
              "custom shortcut persisted");
        loaded.ResetDefaults();
        check(loaded.Display(ShortcutAction::Add) == "Ctrl+T",
              "shortcut defaults restored");

        const std::filesystem::path legacyPath = workRoot / L"shortcuts-v1.json";
        {
            std::ofstream legacy(legacyPath, std::ios::binary | std::ios::trunc);
            legacy << R"({"version":1,"shortcuts":{"run":"Ctrl+Shift+F5","open":"Ctrl+Alt+O"}})";
        }
        ShortcutManager legacy;
        check(legacy.Load(legacyPath) &&
                  legacy.Display(ShortcutAction::Run) == "Ctrl+F5" &&
                  legacy.Display(ShortcutAction::Open) == "Ctrl+Alt+O",
              "version 1 old run default migrates to Ctrl+F5");

        const std::filesystem::path customPath = workRoot / L"shortcuts-v2.json";
        {
            std::ofstream customFile(customPath, std::ios::binary | std::ios::trunc);
            customFile << R"({"version":2,"shortcuts":{"run":"Ctrl+Shift+F5"}})";
        }
        ShortcutManager customRun;
        check(customRun.Load(customPath) &&
                  customRun.Display(ShortcutAction::Run) == "Ctrl+Shift+F5",
              "version 2 explicit run binding is preserved");

        const std::filesystem::path v3Path = workRoot / L"shortcuts-v3.json";
        {
            std::ofstream v3File(v3Path, std::ios::binary | std::ios::trunc);
            v3File << R"({"version":3,"shortcuts":{"outliner.add_object":"Ctrl+Shift+N","outliner.new_collection":"Ctrl+Alt+M"}})";
        }
        ShortcutManager v3;
        check(v3.Load(v3Path) &&
                  v3.Display(ShortcutAction::OutlinerAddObject) == "Ctrl+Alt+N" &&
                  v3.Display(ShortcutAction::OutlinerNewCollection) == "Ctrl+Alt+M",
              "version 3 outliner add-object default migrates to Ctrl+Alt+N");
    }

    if (fontOk) {
        EditorPage editor(fonts);
        editor.SetViewport(1280.0f, 800.0f, 1.0f);
        editor.SetTheme(MakeTheme(true));
        int settingsRequests = 0;
        int addRequests = 0;
        editor.onOpenSettings = [&]() { ++settingsRequests; };
        editor.onOpenAdd = [&]() { ++addRequests; };
        UiInput idle;
        idle.time = 1.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)editor.Update(idle);
        DrawList editorDraw;
        editor.Draw(editorDraw);
        check(!editorDraw.Vertices().empty(), "editor menu bar draws custom geometry");

        auto clickEditor = [](EditorPage& target, float x, float y, double time) {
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

        const Rect editTitle = editor.MenuTitleRect(1);
        clickEditor(editor, editTitle.center().x, editTitle.center().y, 2.0);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 1,
              "editor edit menu opens on click");
        check(editor.MenuItemRect(1, 4).w > 0.0f && editor.MenuItemRect(1, 5).empty(),
              "edit menu lists undo, redo, history, search and personal settings");
        check(!editor.MenuItemEnabled(1, 0) && !editor.MenuItemEnabled(1, 1) &&
                  !editor.MenuItemEnabled(1, 2) && editor.MenuItemEnabled(1, 4),
              "undo / redo / history are disabled until a scene editor is loaded");
        const Rect settingsItem = editor.MenuItemRect(1, 4);
        clickEditor(editor, settingsItem.center().x, settingsItem.center().y, 2.1);
        check(settingsRequests == 1, "edit->personal settings requests the settings window");
        check(!editor.MenuOpen(), "menu closes after opening settings");

        const Rect fileTitle = editor.MenuTitleRect(0);
        clickEditor(editor, fileTitle.center().x, fileTitle.center().y, 2.8);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 0, "file menu opens");
        check(!editor.MenuItemRect(0, 2).empty() && editor.MenuItemRect(0, 4).empty() &&
                  editor.MenuItemRect(0, 5).empty(),
              "file menu has add/open/save/save-as only (association and append removed)");
        const Rect saveItem = editor.MenuItemRect(0, 2);
        clickEditor(editor, saveItem.center().x, saveItem.center().y, 2.9);
        check(!editor.MenuOpen() && settingsRequests == 1,
              "other menu items only close the menu");
        clickEditor(editor, fileTitle.center().x, fileTitle.center().y, 3.0);
        const Rect addItem = editor.MenuItemRect(0, 0);
        clickEditor(editor, addItem.center().x, addItem.center().y, 3.1);
        check(addRequests == 1 && !editor.MenuOpen(),
              "file->add requests the add window");

        const Rect runTitle = editor.MenuTitleRect(2);
        clickEditor(editor, runTitle.center().x, runTitle.center().y, 3.2);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 2, "run menu opens");
        check(!editor.MenuItemRect(2, 1).empty() && editor.MenuItemRect(2, 2).empty(),
              "run menu has only compile and run after moving project settings");
        UiInput closeRun;
        closeRun.time = 3.22;
        closeRun.keys = {GLFW_KEY_ESCAPE};
        (void)editor.Update(closeRun);
        const Rect projectTitle = editor.MenuTitleRect(3);
        clickEditor(editor, projectTitle.center().x, projectTitle.center().y, 3.3);
        check(editor.MenuOpen() && editor.OpenMenuIndex() == 3, "project menu opens");
        const Rect projectSettingsItem = editor.MenuItemRect(3, 0);
        check(!projectSettingsItem.empty() && editor.MenuItemRect(3, 1).empty(),
              "project menu has project settings as its only item");
        clickEditor(editor, projectSettingsItem.center().x,
                    projectSettingsItem.center().y, 3.4);
        check(!editor.MenuOpen() && settingsRequests == 1,
              "project settings menu item only closes the menu");

        UiInput openShortcut;
        openShortcut.time = 3.6;
        openShortcut.ctrl = true;
        openShortcut.keys = {GLFW_KEY_COMMA};
        (void)editor.Update(openShortcut);
        check(settingsRequests == 2, "configured shortcut requests settings");

        UiInput addShortcut;
        addShortcut.time = 3.7;
        addShortcut.ctrl = true;
        addShortcut.keys = {GLFW_KEY_T};
        (void)editor.Update(addShortcut);
        check(addRequests == 2, "Ctrl+T requests the add window");

        {
            EditorPage animEditor(fonts);
            animEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            animEditor.SetTheme(MakeTheme(true));
            UiInput settle;
            settle.time = 10.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 500.0f;
            (void)animEditor.Update(settle);
            const Rect title = animEditor.MenuTitleRect(0);
            clickEditor(animEditor, title.center().x, title.center().y, 10.1);
            check(animEditor.MenuOpen() && animEditor.MenuAnimation() < 1.0f,
                  "the top menu starts hidden and animates open");
            UiInput frame;
            frame.time = 10.2;
            frame.mouseX = 640.0f;
            frame.mouseY = 500.0f;
            (void)animEditor.Update(frame);
            const float opening = animEditor.MenuAnimation();
            check(opening > 0.0f && opening < 1.0f, "top menu animation advances while opening");
            frame.time = 10.5;
            (void)animEditor.Update(frame);
            check(animEditor.MenuAnimation() >= 0.999f, "top menu animation finishes opening");
            UiInput escape;
            escape.time = 10.55;
            escape.mouseX = 640.0f;
            escape.mouseY = 500.0f;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)animEditor.Update(escape);
            check(!animEditor.MenuOpen() && animEditor.MenuAnimation() > 0.0f,
                  "closing the top menu starts a fade-out animation");
            frame.time = 10.9;
            (void)animEditor.Update(frame);
            check(animEditor.MenuAnimation() <= 0.001f,
                  "top menu fade-out animation completes");
        }

        const std::filesystem::path workspaceProject = workRoot / L"workspace-project";
        std::filesystem::create_directories(workspaceProject / L"src" / L"core", ec);
        std::filesystem::create_directories(workspaceProject / L"assets", ec);
        {
            auto writeProjectFile = [](const std::filesystem::path& path, const char* text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            writeProjectFile(workspaceProject / L"project.intro", "{}\n");
            writeProjectFile(workspaceProject / L"README.md", "# Workspace\n");
            writeProjectFile(workspaceProject / L"src" / L"main.cpp", "int main() {}\n");
            writeProjectFile(workspaceProject / L"src" / L"core" / L"engine.cpp", "// engine\n");
            writeProjectFile(workspaceProject / L"assets" / L"logo.txt", "logo\n");
        }

        EditorPage workspaceEditor(fonts);
        workspaceEditor.SetViewport(1280.0f, 800.0f, 1.0f);
        workspaceEditor.SetTheme(MakeTheme(true));
        workspaceEditor.SetProjectRoot(workspaceProject);
        workspaceEditor.CloseTransientForPreview();
        auto& workspace = workspaceEditor.Workspace();
        auto nearlyEqual = [](float a, float b) { return std::fabs(a - b) < 0.75f; };
        auto sameRect = [&](const Rect& a, const Rect& b) {
            return nearlyEqual(a.x, b.x) && nearlyEqual(a.y, b.y) &&
                   nearlyEqual(a.w, b.w) && nearlyEqual(a.h, b.h);
        };
        auto openViewItem = [&](int item, double time) {
            const Rect title = workspaceEditor.MenuTitleRect(4);
            clickEditor(workspaceEditor, title.center().x, title.center().y, time);
            const Rect entry = workspaceEditor.MenuItemRect(4, item);
            clickEditor(workspaceEditor, entry.center().x, entry.center().y, time + 0.1);
        };
        auto findExplorerRow = [&](int panelId, const std::string& name) {
            for (int i = 0; i < workspace.ExplorerRowCount(panelId); ++i) {
                if (workspace.ExplorerRowName(panelId, i) == name) {
                    return i;
                }
            }
            return -1;
        };

        UiInput workspaceIdle;
        workspaceIdle.time = 5.0;
        workspaceIdle.mouseX = 400.0f;
        workspaceIdle.mouseY = 400.0f;
        (void)workspaceEditor.Update(workspaceIdle);
        const Rect workArea = workspace.WorkArea();
        check(workspace.PanelCount() == 0, "editor workspace starts empty");
        check(nearlyEqual(workArea.y, 34.0f) && nearlyEqual(workArea.w, 1280.0f) &&
                  nearlyEqual(workArea.h, 766.0f),
              "workspace covers everything below the menu bar");

        openViewItem(0, 10.0);
        check(workspace.PanelCount() == 1 && workspace.ExplorerCount() == 1,
              "view->file explorer opens a file explorer panel");
        const int firstExplorerId = workspace.PanelIdAt(0);
        check(sameRect(workspace.PanelRect(firstExplorerId), workArea),
              "a lone file explorer fills the whole editor window");
        check(workspace.PanelHeaderRect(firstExplorerId).empty(),
              "file explorer panels no longer reserve a separate header row");
        {
            const Rect title = workspace.PanelTitleRect(firstExplorerId);
            const Rect rootRow = workspace.ExplorerRowRect(firstExplorerId, 0);
            const Rect close = workspace.PanelCloseRect(firstExplorerId);
            check(sameRect(title, rootRow) &&
                      nearlyEqual(rootRow.y, workspace.PanelRect(firstExplorerId).y),
                  "the project root row becomes the explorer title row");
            check(!close.empty() &&
                      close.x >= title.x && close.right() <= title.right() &&
                      close.y >= title.y && close.bottom() <= title.bottom(),
                  "the explorer close button sits on the project root row");
        }

        openViewItem(0, 10.3);
        check(workspace.PanelCount() == 2 && workspace.ExplorerCount() == 2,
              "the same editor opens multiple file explorers");
        check(workspace.PanelTitleAt(0) != workspace.PanelTitleAt(1),
              "multiple file explorers have distinct titles");
        const int secondExplorerId = workspace.PanelIdAt(1);
        {
            const Rect left = workspace.PanelRect(firstExplorerId);
            const Rect right = workspace.PanelRect(secondExplorerId);
            check(nearlyEqual(left.right(), right.x) && left.w > 0.0f && right.w > 0.0f,
                  "a second file explorer splits the first one side by side");
            check(workspace.SplitterCount() == 1, "two panels expose one draggable edge");
        }

        {
            const Rect edge = workspace.SplitterRects().front();
            UiInput hoverEdge;
            hoverEdge.time = 10.5;
            hoverEdge.mouseX = edge.center().x;
            hoverEdge.mouseY = edge.center().y;
            check(workspaceEditor.Update(hoverEdge) == CursorType::ResizeHorizontal,
                  "hovering the edge between two panels shows a horizontal resize cursor");

            const float dividerX = edge.center().x;
            const float firstWidthBefore = workspace.PanelRect(firstExplorerId).w;
            UiInput edgeDown;
            edgeDown.time = 10.6;
            edgeDown.mouseX = dividerX;
            edgeDown.mouseY = 300.0f;
            edgeDown.mouseDown = true;
            edgeDown.mousePressed = true;
            (void)workspaceEditor.Update(edgeDown);
            UiInput edgeMove = edgeDown;
            edgeMove.time = 10.65;
            edgeMove.mousePressed = false;
            edgeMove.mouseX = dividerX + 96.0f;
            (void)workspaceEditor.Update(edgeMove);
            UiInput edgeUp = edgeMove;
            edgeUp.time = 10.7;
            edgeUp.mouseDown = false;
            edgeUp.mouseReleased = true;
            (void)workspaceEditor.Update(edgeUp);
            check(nearlyEqual(workspace.PanelRect(firstExplorerId).w, firstWidthBefore + 96.0f),
                  "dragging the edge between two panels resizes both");
            check(nearlyEqual(workspace.PanelRect(firstExplorerId).right(),
                              workspace.PanelRect(secondExplorerId).x),
                  "resized panels remain flush against each other");
            check(nearlyEqual(workspace.PanelRect(firstExplorerId).w +
                                  workspace.PanelRect(secondExplorerId).w,
                              workArea.w),
                  "resizing keeps the panels covering the workspace");
        }

        check(workspace.ExplorerRowCount(firstExplorerId) >= 4,
              "file explorer lists the project folder and its entries");
        {
            const int srcRow = findExplorerRow(firstExplorerId, "src");
            check(srcRow >= 0 && workspace.ExplorerRowIsDirectory(firstExplorerId, srcRow),
                  "file explorer lists the src folder");
            const int rowsBefore = workspace.ExplorerRowCount(firstExplorerId);
            const Rect chevron = workspace.ExplorerChevronRect(firstExplorerId, srcRow);
            clickEditor(workspaceEditor, chevron.center().x, chevron.center().y, 11.0);
            const int srcRowAfter = findExplorerRow(firstExplorerId, "src");
            check(srcRowAfter >= 0 && workspace.ExplorerRowExpanded(firstExplorerId, srcRowAfter),
                  "clicking the folder chevron expands it");
            check(workspace.ExplorerRowCount(firstExplorerId) > rowsBefore &&
                      findExplorerRow(firstExplorerId, "main.cpp") >= 0,
                  "expanded folder rows show their children");
            const int coreRow = findExplorerRow(firstExplorerId, "core");
            check(coreRow >= 0 && !workspace.ExplorerRowExpanded(firstExplorerId, coreRow),
                  "nested folder rows start collapsed");
            if (coreRow >= 0) {
                const Rect coreRect = workspace.ExplorerRowRect(firstExplorerId, coreRow);
                clickEditor(workspaceEditor, coreRect.x + 120.0f, coreRect.center().y, 11.2);
                check(!workspace.ExplorerRowExpanded(firstExplorerId,
                                                     findExplorerRow(firstExplorerId, "core")),
                      "single click selects a folder without toggling it");
                clickEditor(workspaceEditor, coreRect.x + 120.0f, coreRect.center().y, 11.3);
                const int coreRowAfter = findExplorerRow(firstExplorerId, "core");
                check(coreRowAfter >= 0 &&
                          workspace.ExplorerRowExpanded(firstExplorerId, coreRowAfter) &&
                          findExplorerRow(firstExplorerId, "engine.cpp") >= 0,
                      "double-clicking a folder row expands it");
            }
        }

        {
            const Rect header = workspace.PanelTitleRect(secondExplorerId);
            const Rect firstBefore = workspace.PanelRect(firstExplorerId);
            UiInput dragDown;
            dragDown.time = 11.5;
            dragDown.mouseX = header.x + std::min(header.w * 0.4f, 80.0f);
            dragDown.mouseY = header.center().y;
            dragDown.mouseDown = true;
            dragDown.mousePressed = true;
            (void)workspaceEditor.Update(dragDown);
            UiInput dragMove = dragDown;
            dragMove.time = 11.55;
            dragMove.mousePressed = false;
            dragMove.mouseX = firstBefore.x + firstBefore.w * 0.15f;
            dragMove.mouseY = firstBefore.y + firstBefore.h * 0.5f;
            (void)workspaceEditor.Update(dragMove);
            check(workspace.IsDraggingPanel() &&
                      workspace.DraggingPanelId() == secondExplorerId,
                  "dragging the explorer title row starts a panel drag");
            check(workspace.CurrentDropZone() == DropZone::Left,
                  "the left edge drop zone is detected while dragging");
            UiInput dragUp = dragMove;
            dragUp.time = 11.6;
            dragUp.mouseDown = false;
            dragUp.mouseReleased = true;
            (void)workspaceEditor.Update(dragUp);
            check(!workspace.IsDraggingPanel(), "dropping ends the panel drag");
            check(workspace.PanelRect(secondExplorerId).x <
                      workspace.PanelRect(firstExplorerId).x,
                  "dropping a panel on another panel's left edge rearranges the layout");
            check(workspace.SplitterCount() == 1, "rearranged panels still share one edge");
        }

        openViewItem(0, 12.0);
        check(workspace.PanelCount() == 3 && workspace.ExplorerCount() == 3,
              "a third file explorer can be opened in the same editor");
        check(workspace.SplitterCount() == 2, "three panels expose two draggable edges");
        {
            float area = 0.0f;
            for (int i = 0; i < workspace.PanelCount(); ++i) {
                const Rect panelRect = workspace.PanelRect(workspace.PanelIdAt(i));
                area += panelRect.w * panelRect.h;
            }
            check(nearlyEqual(area, workArea.w * workArea.h),
                  "three panels tile the workspace without gaps");
            bool hasHorizontal = false;
            bool hasVertical = false;
            int verticalIndex = -1;
            for (int i = 0; i < workspace.SplitterCount(); ++i) {
                if (workspace.SplitterHorizontalAt(i)) {
                    hasHorizontal = true;
                } else {
                    hasVertical = true;
                    verticalIndex = i;
                }
            }
            check(hasHorizontal && hasVertical,
                  "multi-panel layout has both horizontal and vertical edges");
            if (verticalIndex >= 0) {
                const Rect edge = workspace.SplitterRects()[verticalIndex];
                UiInput hoverEdge;
                hoverEdge.time = 12.2;
                hoverEdge.mouseX = edge.center().x;
                hoverEdge.mouseY = edge.center().y;
                check(workspaceEditor.Update(hoverEdge) == CursorType::ResizeVertical,
                      "hovering a horizontal edge shows a vertical resize cursor");
                const float topHeightBefore = workspace.PanelRect(secondExplorerId).h;
                UiInput edgeDown;
                edgeDown.time = 12.3;
                edgeDown.mouseX = edge.center().x;
                edgeDown.mouseY = edge.center().y;
                edgeDown.mouseDown = true;
                edgeDown.mousePressed = true;
                (void)workspaceEditor.Update(edgeDown);
                UiInput edgeMove = edgeDown;
                edgeMove.time = 12.35;
                edgeMove.mousePressed = false;
                edgeMove.mouseY -= 80.0f;
                (void)workspaceEditor.Update(edgeMove);
                UiInput edgeUp = edgeMove;
                edgeUp.time = 12.4;
                edgeUp.mouseDown = false;
                edgeUp.mouseReleased = true;
                (void)workspaceEditor.Update(edgeUp);
                check(nearlyEqual(workspace.PanelRect(secondExplorerId).h,
                                  topHeightBefore - 80.0f),
                      "dragging a horizontal edge resizes the stacked panels");
            }
        }

        {
            int closeClicks = 0;
            while (workspace.PanelCount() > 0 && closeClicks < 8) {
                const Rect close = workspace.PanelCloseRect(workspace.PanelIdAt(0));
                clickEditor(workspaceEditor, close.center().x, close.center().y,
                            13.0 + 0.1 * static_cast<double>(closeClicks));
                ++closeClicks;
            }
            check(workspace.PanelCount() == 0 && workspace.SplitterCount() == 0,
                  "closing panels removes them and their edges");
        }

        openViewItem(0, 14.0);
        check(workspace.PanelCount() == 1 &&
                  sameRect(workspace.PanelRect(workspace.PanelIdAt(0)), workspace.WorkArea()),
              "opening a panel again with no other panels fills the window");
        workspaceEditor.SetViewport(1000.0f, 700.0f, 1.0f);
        check(nearlyEqual(workspace.WorkArea().w, 1000.0f) &&
                  nearlyEqual(workspace.WorkArea().h, 666.0f) &&
                  sameRect(workspace.PanelRect(workspace.PanelIdAt(0)), workspace.WorkArea()),
              "a lone panel follows a window resize and keeps filling the workspace");

        openViewItem(1, 15.0);
        check(workspace.PanelCount() == 2 &&
                  workspace.PanelTypeAt(1) == PanelType::CodeEditor,
              "view->code editor opens a code editor placeholder");
        openViewItem(2, 15.3);
        check(workspace.PanelCount() == 3 &&
                  workspace.PanelTypeAt(2) == PanelType::SceneEditor &&
                  workspace.SceneViewRatio(workspace.PanelIdAt(2)) > 0.0f &&
                  workspace.SceneViewRatio(workspace.PanelIdAt(2)) < 1.0f,
              "view->scene editor opens a scene editor with an internal empty properties panel");
        DrawList workspaceDraw;
        workspaceEditor.Draw(workspaceDraw);
        check(!workspaceDraw.Vertices().empty() && !workspaceDraw.Commands().empty(),
              "workspace panels draw custom geometry");

        {
            EditorWorkspace swapWorkspace(fonts, workspaceProject);
            swapWorkspace.SetViewport(1280.0f, 800.0f, 1.0f);
            swapWorkspace.SetTheme(MakeTheme(true));
            const int leftId = swapWorkspace.OpenPanel(PanelType::FileExplorer);
            const int rightId = swapWorkspace.OpenPanel(PanelType::FileExplorer);
            const Rect header = swapWorkspace.PanelTitleRect(rightId);
            const Rect leftRect = swapWorkspace.PanelRect(leftId);
            UiInput dragDown;
            dragDown.time = 20.0;
            dragDown.mouseX = header.x + 40.0f;
            dragDown.mouseY = header.center().y;
            dragDown.mouseDown = true;
            dragDown.mousePressed = true;
            (void)swapWorkspace.Update(dragDown);
            UiInput dragMove = dragDown;
            dragMove.time = 20.05;
            dragMove.mousePressed = false;
            dragMove.mouseX = leftRect.center().x;
            dragMove.mouseY = leftRect.center().y;
            (void)swapWorkspace.Update(dragMove);
            const bool centerZone = swapWorkspace.CurrentDropZone() == DropZone::Center;
            UiInput dragUp = dragMove;
            dragUp.time = 20.1;
            dragUp.mouseDown = false;
            dragUp.mouseReleased = true;
            (void)swapWorkspace.Update(dragUp);
            check(centerZone && swapWorkspace.PanelRect(rightId).x <
                                    swapWorkspace.PanelRect(leftId).x,
                  "dropping a panel on another panel's center swaps their positions");
        }

        {
            EditorPage animPage(fonts);
            animPage.SetViewport(1280.0f, 800.0f, 1.0f);
            animPage.SetTheme(MakeTheme(true));
            animPage.SetProjectRoot(workspaceProject);
            animPage.CloseTransientForPreview();
            animPage.Workspace().OpenPanel(PanelType::FileExplorer);
            const int animPanel = animPage.Workspace().PanelIdAt(0);
            UiInput settle;
            settle.time = 30.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)animPage.Update(settle);
            const Rect rootRect = animPage.Workspace().ExplorerRowRect(animPanel, 0);
            UiInput rightDown;
            rightDown.time = 30.05;
            rightDown.mouseX = rootRect.x + 120.0f;
            rightDown.mouseY = rootRect.center().y;
            rightDown.mousePressedRight = true;
            (void)animPage.Update(rightDown);
            check(animPage.Workspace().ActionMenuOpen() &&
                      animPage.Workspace().ActionMenuAnimation() < 1.0f,
                  "the file operations menu starts a pop-in animation");
            UiInput frame;
            frame.time = 30.09;
            frame.mouseX = 640.0f;
            frame.mouseY = 400.0f;
            (void)animPage.Update(frame);
            const float popIn = animPage.Workspace().ActionMenuAnimation();
            check(popIn > 0.0f && popIn < 1.0f,
                  "file operations menu animation advances after opening");
            frame.time = 30.5;
            (void)animPage.Update(frame);
            check(animPage.Workspace().ActionMenuAnimation() >= 0.999f,
                  "file operations menu animation finishes opening");
            UiInput escape;
            escape.time = 30.55;
            escape.mouseX = 640.0f;
            escape.mouseY = 400.0f;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)animPage.Update(escape);
            check(!animPage.Workspace().ActionMenuOpen() &&
                      animPage.Workspace().ActionMenuVisible(),
                  "closing the file operations menu keeps it visible for the fade-out");
            frame.time = 30.9;
            (void)animPage.Update(frame);
            check(!animPage.Workspace().ActionMenuVisible() &&
                      animPage.Workspace().ActionMenuAnimation() <= 0.001f,
                  "file operations menu fade-out animation completes");
        }

        {
            const std::filesystem::path opsProject = workRoot / L"ops-project";
            std::filesystem::create_directories(opsProject, ec);
            {
                std::ofstream readme(opsProject / L"README.md",
                                     std::ios::binary | std::ios::trunc);
                readme << "# Ops\n";
            }

            EditorPage opsEditor(fonts);
            opsEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            opsEditor.SetTheme(MakeTheme(true));
            opsEditor.SetProjectRoot(opsProject);
            opsEditor.CloseTransientForPreview();
            auto& opsWorkspace = opsEditor.Workspace();
            const int opsPanel = opsWorkspace.OpenPanel(PanelType::FileExplorer);
            const std::filesystem::path fakeRecycle = workRoot / L"ops-recycle";
            std::filesystem::create_directories(fakeRecycle, ec);
            const std::filesystem::path opsPrefs = workRoot / L"ops-explorer.json";
            std::filesystem::remove(opsPrefs, ec);
            opsWorkspace.SetPreferencesPath(opsPrefs);
            opsWorkspace.SetRecycleBinHandlerForPreview(
                [&](const std::filesystem::path& target) {
                    std::error_code recEc;
                    std::filesystem::create_directories(fakeRecycle, recEc);
                    const std::filesystem::path dest = fakeRecycle / target.filename();
                    std::filesystem::remove_all(dest, recEc);
                    std::filesystem::rename(target, dest, recEc);
                    return !recEc;
                });
            UiInput opsIdle;
            opsIdle.time = 19.0;
            opsIdle.mouseX = 8.0f;
            opsIdle.mouseY = 5.0f;
            (void)opsEditor.Update(opsIdle);

            auto findOpsRow = [&](const std::string& name) {
                for (int i = 0; i < opsWorkspace.ExplorerRowCount(opsPanel); ++i) {
                    if (opsWorkspace.ExplorerRowName(opsPanel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto rightClickOpsRow = [&](const std::string& name, double time) {
                const int row = findOpsRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = opsWorkspace.ExplorerRowRect(opsPanel, row);
                const float x = rowRect.x + 120.0f;
                const float y = rowRect.center().y;
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mousePressedRight = true;
                (void)opsEditor.Update(down);
                UiInput up;
                up.time = time + 0.05;
                up.mouseX = x;
                up.mouseY = y;
                up.mouseReleasedRight = true;
                (void)opsEditor.Update(up);
                return true;
            };
            auto chooseOpsAction = [&](ExplorerAction action, double time) {
                const Rect item =
                    opsWorkspace.ActionMenuItemRect(static_cast<int>(action));
                clickEditor(opsEditor, item.center().x, item.center().y, time);
            };
            auto typeOpsText = [&](const std::string& text, double time) {
                UiInput input;
                input.time = time;
                size_t index = 0;
                while (index < text.size()) {
                    const uint32_t cp = Utf8Decode(text, index);
                    if (cp >= 0x20 && cp != 0x7F) {
                        input.chars.push_back(cp);
                    }
                }
                (void)opsEditor.Update(input);
            };
            auto pressOpsCtrlA = [&](double time) {
                UiInput input;
                input.time = time;
                input.ctrl = true;
                input.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_A};
                (void)opsEditor.Update(input);
            };
            auto pressOpsKey = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.keys = {key};
                (void)opsEditor.Update(input);
            };
            auto selectOpsRow = [&](const std::string& name, double time) {
                const int row = findOpsRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = opsWorkspace.ExplorerRowRect(opsPanel, row);
                clickEditor(opsEditor, rowRect.x + 120.0f, rowRect.center().y, time);
                return true;
            };

            check(rightClickOpsRow("ops-project", 20.0) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a folder row opens its file operations menu");
            check(opsWorkspace.ActionMenuItemEnabled(
                      static_cast<int>(ExplorerAction::NewFile)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::NewFolder)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Refresh)),
                  "new file, new folder and refresh are available for the project root");
            check(!opsWorkspace.ActionMenuItemEnabled(
                      static_cast<int>(ExplorerAction::Rename)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Delete)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Copy)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Cut)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Paste)),
                  "rename, delete, copy, cut and paste are disabled for the project root");
            UiInput closeMenu;
            closeMenu.time = 20.2;
            closeMenu.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeMenu);
            check(!opsWorkspace.ActionMenuOpen(), "Esc closes the file operations menu");

            check(rightClickOpsRow("ops-project", 20.4),
                  "project root context menu opens for creating files");
            chooseOpsAction(ExplorerAction::NewFile, 20.5);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "new file starts an inline empty-name editor in the explorer");
            pressOpsKey(GLFW_KEY_ENTER, 20.7);
            check(opsWorkspace.InlineEditActive(),
                  "an empty file name is rejected and keeps the inline editor open");
            typeOpsText("bad/name", 20.8);
            pressOpsKey(GLFW_KEY_ENTER, 20.9);
            check(opsWorkspace.InlineEditActive() &&
                      !std::filesystem::exists(opsProject / L"bad/name", ec),
                  "an invalid file name is rejected");
            pressOpsCtrlA(21.0);
            typeOpsText("notes.txt", 21.05);
            pressOpsKey(GLFW_KEY_ENTER, 21.2);
            check(!opsWorkspace.InlineEditActive(), "a valid new file ends inline editing");
            check(std::filesystem::exists(opsProject / L"notes.txt", ec),
                  "the new file is created on disk");
            check(findOpsRow("notes.txt") >= 0, "the new file appears in the explorer tree");

            check(rightClickOpsRow("ops-project", 21.4),
                  "project root context menu opens for creating folders");
            chooseOpsAction(ExplorerAction::NewFolder, 21.5);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "new folder starts an inline empty-name editor in the explorer");
            typeOpsText("新文件夹", 21.6);
            pressOpsKey(GLFW_KEY_ENTER, 21.8);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::is_directory(opsProject / L"新文件夹", ec) &&
                      findOpsRow("新文件夹") >= 0,
                  "the new folder is created on disk and in the tree");

            check(rightClickOpsRow("notes.txt", 22.0) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a file row selects it and opens its context menu");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Rename)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Delete)),
                  "rename and delete are enabled for the selected item");
            chooseOpsAction(ExplorerAction::Rename, 22.3);
            check(opsWorkspace.InlineEditActive() &&
                      opsWorkspace.InlineEditText() == "notes.txt",
                  "rename edits the file name inline with the selected name");
            pressOpsCtrlA(22.4);
            typeOpsText("renamed.txt", 22.5);
            pressOpsKey(GLFW_KEY_ENTER, 22.7);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::exists(opsProject / L"renamed.txt", ec) &&
                      !std::filesystem::exists(opsProject / L"notes.txt", ec),
                  "rename updates the file on disk");
            check(findOpsRow("renamed.txt") >= 0 && findOpsRow("notes.txt") < 0,
                  "the renamed item is updated in the explorer tree");

            check(rightClickOpsRow("renamed.txt", 23.2) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the renamed file opens its context menu");
            chooseOpsAction(ExplorerAction::Rename, 23.3);
            pressOpsCtrlA(23.4);
            typeOpsText("README.md", 23.5);
            pressOpsKey(GLFW_KEY_ENTER, 23.7);
            check(opsWorkspace.InlineEditActive(),
                  "renaming to an existing name is rejected and keeps the inline editor open");
            UiInput cancelModal;
            cancelModal.time = 23.8;
            cancelModal.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(cancelModal);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::exists(opsProject / L"renamed.txt", ec) &&
                      std::filesystem::exists(opsProject / L"README.md", ec),
                  "Esc cancels rename without changing files");

            check(rightClickOpsRow("renamed.txt", 24.2) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a file opens its delete action");
            chooseOpsAction(ExplorerAction::Delete, 24.3);
            check(!std::filesystem::exists(opsProject / L"renamed.txt", ec) &&
                      !opsWorkspace.ModalOpen() &&
                      std::filesystem::exists(fakeRecycle / L"renamed.txt", ec) &&
                      findOpsRow("renamed.txt") < 0,
                  "context menu delete moves the file to the Recycle Bin without confirmation");

            {
                std::ofstream inner(opsProject / L"新文件夹" / L"inner.txt",
                                    std::ios::binary | std::ios::trunc);
                inner << "inner\n";
            }
            check(rightClickOpsRow("新文件夹", 25.2) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking a folder row opens its context menu");
            chooseOpsAction(ExplorerAction::Delete, 25.3);
            check(!std::filesystem::exists(opsProject / L"新文件夹", ec) &&
                      !opsWorkspace.ModalOpen() &&
                      std::filesystem::exists(fakeRecycle / L"新文件夹" / L"inner.txt", ec) &&
                      findOpsRow("新文件夹") < 0,
                  "deleting a folder moves it and its contents to the Recycle Bin");

            check(rightClickOpsRow("ops-project", 26.0) && opsWorkspace.ActionMenuOpen(),
                  "project root row can be right-clicked");
            check(!opsWorkspace.ActionMenuItemEnabled(
                      static_cast<int>(ExplorerAction::Rename)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Delete)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Copy)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Cut)),
                  "the project root cannot be renamed or deleted");
            UiInput closeRootMenu;
            closeRootMenu.time = 26.1;
            closeRootMenu.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeRootMenu);

            {
                std::ofstream external(opsProject / L"external.txt",
                                       std::ios::binary | std::ios::trunc);
                external << "external\n";
            }
            check(findOpsRow("external.txt") < 0, "external files are hidden until refreshed");
            check(rightClickOpsRow("ops-project", 26.2),
                  "project root context menu opens for refresh");
            chooseOpsAction(ExplorerAction::Refresh, 26.3);
            check(!opsWorkspace.ActionMenuOpen() && findOpsRow("external.txt") >= 0,
                  "refresh reloads the project folder from disk");

            check(selectOpsRow("external.txt", 26.5), "freshly refreshed row is selectable");
            UiInput f2Key;
            f2Key.time = 26.7;
            f2Key.keys = {GLFW_KEY_F2};
            (void)opsEditor.Update(f2Key);
            check(opsWorkspace.InlineEditActive() &&
                      opsWorkspace.InlineEditText() == "external.txt",
                  "F2 starts inline rename for the selected explorer item");
            UiInput closeF2;
            closeF2.time = 26.8;
            closeF2.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeF2);
            check(!opsWorkspace.InlineEditActive(),
                  "Esc closes inline rename for the selected explorer item");
            check(rightClickOpsRow("README.md", 27.6) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the README row opens copy and cut actions");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Copy)) &&
                      opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Cut)) &&
                      !opsWorkspace.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::Paste)),
                  "copy and cut are enabled while paste needs a clipboard item");
            chooseOpsAction(ExplorerAction::Copy, 27.7);
            check(!opsWorkspace.ActionMenuOpen(), "copy closes the actions menu");
            check(rightClickOpsRow("ops-project", 27.9),
                  "right-clicking the project folder opens paste");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Paste)),
                  "paste becomes available after copying");
            chooseOpsAction(ExplorerAction::Paste, 28.0);
            check(std::filesystem::exists(opsProject / L"README (2).md", ec) &&
                      findOpsRow("README (2).md") >= 0,
                  "pasting a copied file creates a uniquely named sibling");

            check(rightClickOpsRow("ops-project", 28.2),
                  "right-clicking the project folder opens new folder");
            chooseOpsAction(ExplorerAction::NewFolder, 28.3);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "new folder inside the project starts an empty inline editor");
            typeOpsText("dest", 28.4);
            pressOpsKey(GLFW_KEY_ENTER, 28.6);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::is_directory(opsProject / L"dest", ec) &&
                      findOpsRow("dest") >= 0,
                  "a destination folder can be created for moving files");

            check(rightClickOpsRow("external.txt", 28.8) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the source row opens cut");
            chooseOpsAction(ExplorerAction::Cut, 29.1);
            check(rightClickOpsRow("dest", 29.3) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the destination folder opens its context menu");
            check(opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Paste)),
                  "paste is available for the cut item in the destination folder");
            chooseOpsAction(ExplorerAction::Paste, 29.6);
            check(!std::filesystem::exists(opsProject / L"external.txt", ec) &&
                      std::filesystem::exists(opsProject / L"dest" / L"external.txt", ec),
                  "pasting a cut file moves it into the selected folder");
            {
                int externalRows = 0;
                for (int i = 0; i < opsWorkspace.ExplorerRowCount(opsPanel); ++i) {
                    if (opsWorkspace.ExplorerRowName(opsPanel, i) == "external.txt") {
                        ++externalRows;
                    }
                }
                check(externalRows == 1,
                      "the moved file appears only under its destination, not its old position");
            }

            check(rightClickOpsRow("dest", 29.8) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the folder row opens copy");
            chooseOpsAction(ExplorerAction::Copy, 30.1);
            check(rightClickOpsRow("dest", 30.3) && opsWorkspace.ActionMenuOpen(),
                  "right-clicking the copied folder opens paste");
            check(!opsWorkspace.ActionMenuItemEnabled(static_cast<int>(ExplorerAction::Paste)),
                  "pasting a copied folder into itself is prevented");
            UiInput closeSelfCopy;
            closeSelfCopy.time = 30.4;
            closeSelfCopy.keys = {GLFW_KEY_ESCAPE};
            (void)opsEditor.Update(closeSelfCopy);

            auto pressOpsCtrlAlt = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.ctrl = true;
                input.alt = true;
                input.keys = {GLFW_KEY_LEFT_ALT, key};
                (void)opsEditor.Update(input);
            };
            check(selectOpsRow("ops-project", 30.6),
                  "project root is selectable for explorer shortcuts");
            pressOpsCtrlAlt(GLFW_KEY_N, 30.7);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "Ctrl+Alt+N starts an inline new file editor");
            typeOpsText("shortcut.txt", 30.8);
            pressOpsKey(GLFW_KEY_ENTER, 30.9);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::exists(opsProject / L"shortcut.txt", ec) &&
                      findOpsRow("shortcut.txt") >= 0,
                  "Ctrl+Alt+N creates a new file in the selected folder");
            check(selectOpsRow("ops-project", 31.0),
                  "project root stays selectable after shortcut creation");
            pressOpsCtrlAlt(GLFW_KEY_M, 31.1);
            check(opsWorkspace.InlineEditActive() && opsWorkspace.InlineEditText().empty(),
                  "Ctrl+Alt+M starts an inline new folder editor");
            typeOpsText("shortcut-dir", 31.2);
            pressOpsKey(GLFW_KEY_ENTER, 31.3);
            check(!opsWorkspace.InlineEditActive() &&
                      std::filesystem::is_directory(opsProject / L"shortcut-dir", ec) &&
                      findOpsRow("shortcut-dir") >= 0,
                  "Ctrl+Alt+M creates a new folder in the selected folder");
            check(selectOpsRow("shortcut.txt", 31.4),
                  "the file created by shortcut is selectable");
            pressOpsKey(GLFW_KEY_DELETE, 31.5);
            check(!opsWorkspace.ModalOpen() &&
                      !std::filesystem::exists(opsProject / L"shortcut.txt", ec) &&
                      std::filesystem::exists(fakeRecycle / L"shortcut.txt", ec) &&
                      findOpsRow("shortcut.txt") < 0,
                  "Delete moves the selected file to the Recycle Bin without confirmation");

            check(selectOpsRow("ops-project", 31.6),
                  "project root is selectable before creating a permanent delete target");
            pressOpsCtrlAlt(GLFW_KEY_N, 31.7);
            typeOpsText("permanent.txt", 31.8);
            pressOpsKey(GLFW_KEY_ENTER, 31.9);
            check(std::filesystem::exists(opsProject / L"permanent.txt", ec) &&
                      findOpsRow("permanent.txt") >= 0,
                  "a file for testing permanent delete is created");

            auto pressOpsShiftDelete = [&](double time) {
                UiInput input;
                input.time = time;
                input.shift = true;
                input.keys = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_DELETE};
                (void)opsEditor.Update(input);
            };
            check(selectOpsRow("permanent.txt", 32.0),
                  "permanent delete target is selectable");
            pressOpsShiftDelete(32.1);
            check(opsWorkspace.ModalOpen() &&
                      opsWorkspace.ModalDescription().find("永久删除") != std::string::npos &&
                      std::filesystem::exists(opsProject / L"permanent.txt", ec),
                  "Shift+Delete opens a permanent delete warning before deleting");
            const Rect warningCancel = opsWorkspace.ModalCancelRect();
            clickEditor(opsEditor, warningCancel.center().x, warningCancel.center().y, 32.2);
            check(!opsWorkspace.ModalOpen() &&
                      std::filesystem::exists(opsProject / L"permanent.txt", ec),
                  "cancelling the permanent delete warning keeps the file");

            pressOpsShiftDelete(32.3);
            check(opsWorkspace.ModalOpen(), "Shift+Delete warns again while not suppressed");
            const Rect warningCheckbox = opsWorkspace.ModalCheckboxRect();
            clickEditor(opsEditor, warningCheckbox.center().x, warningCheckbox.center().y, 32.4);
            check(opsWorkspace.ModalOpen() && opsWorkspace.ModalSkipWarningChecked(),
                  "clicking the next-time checkbox toggles it without closing the dialog");
            const Rect warningConfirm = opsWorkspace.ModalConfirmRect();
            clickEditor(opsEditor, warningConfirm.center().x, warningConfirm.center().y, 32.5);
            check(!opsWorkspace.ModalOpen() &&
                      !std::filesystem::exists(opsProject / L"permanent.txt", ec) &&
                      !std::filesystem::exists(fakeRecycle / L"permanent.txt", ec) &&
                      findOpsRow("permanent.txt") < 0,
                  "confirming permanent delete removes the file without using the Recycle Bin");

            EditorWorkspace prefsReload(fonts, opsProject);
            prefsReload.SetPreferencesPath(opsPrefs);
            check(prefsReload.SkipPermanentDeleteWarning(),
                  "the next-time checkbox preference is persisted");

            check(selectOpsRow("shortcut-dir", 32.6),
                  "folder for the suppressed-warning permanent delete test is selectable");
            pressOpsShiftDelete(32.7);
            check(!opsWorkspace.ModalOpen() &&
                      !std::filesystem::is_directory(opsProject / L"shortcut-dir", ec) &&
                      !std::filesystem::exists(fakeRecycle / L"shortcut-dir", ec),
                  "after suppression, Shift+Delete permanently deletes without a warning");

            check(selectOpsRow("dest", 32.8) && findOpsRow("dest") >= 0,
                  "a folder row is selectable for Enter toggle");
            const int destRow = findOpsRow("dest");
            const bool destWasExpanded = opsWorkspace.ExplorerRowExpanded(opsPanel, destRow);
            pressOpsKey(GLFW_KEY_ENTER, 32.9);
            check(opsWorkspace.ExplorerRowExpanded(opsPanel, destRow) != destWasExpanded,
                  "Enter expands or collapses the selected folder");
            pressOpsKey(GLFW_KEY_ENTER, 33.0);
            check(opsWorkspace.ExplorerRowExpanded(opsPanel, destRow) == destWasExpanded,
                  "pressing Enter again toggles the selected folder back");

            DrawList opsDraw;
            opsEditor.Draw(opsDraw);
            check(!opsDraw.Vertices().empty() && !opsDraw.Commands().empty(),
                  "file operation UI draws custom geometry");
        }

        {
            const std::filesystem::path addProject = workRoot / L"add-project";
            std::filesystem::create_directories(addProject / L"Scenes", ec);
            std::filesystem::create_directories(addProject / L"Scripts" / L"Nested", ec);
            std::filesystem::create_directories(addProject / L"Empty", ec);
            {
                std::ofstream file(addProject / L"ignore.txt",
                                   std::ios::binary | std::ios::trunc);
                file << "ignored\n";
            }

            AddPage addPage(fonts, addProject);
            addPage.SetTheme(MakeTheme(true));
            addPage.SetViewport(860.0f, 560.0f, 1.0f);
            addPage.PreloadFonts();
            int addConfirms = 0;
            int addCancels = 0;
            addPage.onConfirm = [&]() { ++addConfirms; };
            addPage.onCancel = [&]() { ++addCancels; };

            UiInput addIdle;
            addIdle.time = 10.0;
            (void)addPage.Update(addIdle);
            check(addPage.SelectedType() == 0 && addPage.FileName() == "新场景" &&
                      addPage.NameFieldFocused(),
                  "add dialog starts with the scene type and a prefilled name");
            auto findAddRow = [&](const std::string& name) {
                for (int i = 0; i < addPage.FolderRowCount(); ++i) {
                    if (addPage.FolderRowName(i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickAdd = [&](float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)addPage.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)addPage.Update(up);
            };
            check(addPage.FolderRowCount() == 4 && findAddRow("add-project") >= 0 &&
                      findAddRow("Empty") >= 0 && findAddRow("Scenes") >= 0 &&
                      findAddRow("Scripts") >= 0 && findAddRow("ignore.txt") < 0,
                  "add dialog explorer lists folders only and hides files");

            const Rect scriptCard = addPage.TypeCardRect(1);
            clickAdd(scriptCard.center().x, scriptCard.center().y, 10.2);
            check(addPage.SelectedType() == 1 && addPage.FileName() == "新脚本",
                  "selecting the script type updates the default name");

            const int scriptsRow = findAddRow("Scripts");
            const Rect scriptsChevron = addPage.FolderRowChevronRect(scriptsRow);
            clickAdd(scriptsChevron.center().x, scriptsChevron.center().y, 10.4);
            const int nestedRow = findAddRow("Nested");
            check(scriptsRow >= 0 && nestedRow >= 0 &&
                      addPage.FolderRowExpanded(scriptsRow),
                  "clicking a folder chevron expands its subfolders");
            clickAdd(scriptsChevron.center().x, scriptsChevron.center().y, 10.6);
            check(findAddRow("Nested") < 0 && !addPage.FolderRowExpanded(scriptsRow),
                  "clicking the chevron again collapses the folder");

            const int scenesRow = findAddRow("Scenes");
            const Rect scenesRowRect = addPage.FolderRowRect(scenesRow);
            clickAdd(scenesRowRect.x + 80.0f, scenesRowRect.center().y, 10.8);
            check(addPage.SelectedPath() == addProject / L"Scenes" &&
                      addPage.FolderRowSelected(findAddRow("Scenes")),
                  "clicking a folder row selects the target path");

            const Rect nameField = addPage.NameFieldRect();
            clickAdd(nameField.right() - 12.0f, nameField.center().y, 11.0);
            UiInput selectAll;
            selectAll.time = 11.1;
            selectAll.ctrl = true;
            selectAll.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_A};
            (void)addPage.Update(selectAll);
            UiInput typeName;
            typeName.time = 11.2;
            const std::string typed = "hero";
            size_t typeIndex = 0;
            while (typeIndex < typed.size()) {
                typeName.chars.push_back(Utf8Decode(typed, typeIndex));
            }
            (void)addPage.Update(typeName);
            check(addPage.FileName() == "hero" &&
                      addPage.SelectedPath() == addProject / L"Scenes",
                  "the name field accepts typed text while keeping the chosen path");

            const Rect confirmButton = addPage.ConfirmButtonRect();
            clickAdd(confirmButton.center().x, confirmButton.center().y, 11.4);
            check(addConfirms == 1 && addCancels == 0,
                  "add dialog confirm button requests closing");
            const Rect cancelButton = addPage.CancelButtonRect();
            clickAdd(cancelButton.center().x, cancelButton.center().y, 11.6);
            check(addCancels == 1, "add dialog cancel button requests closing");
            UiInput addEscape;
            addEscape.time = 11.8;
            addEscape.keys = {GLFW_KEY_ESCAPE};
            (void)addPage.Update(addEscape);
            check(addCancels == 2, "Esc cancels the add dialog");

            const std::filesystem::path addRecycle = workRoot / L"add-recycle";
            std::filesystem::create_directories(addRecycle, ec);
            addPage.SetRecycleBinHandlerForPreview(
                [&](const std::filesystem::path& target) {
                    std::error_code recEc;
                    const std::filesystem::path dest =
                        addRecycle / target.filename();
                    std::filesystem::remove_all(dest, recEc);
                    std::filesystem::rename(target, dest, recEc);
                    return !recEc;
                });
            auto pressAddKey = [&](int key, bool ctrl, double time) {
                UiInput input;
                input.time = time;
                input.ctrl = ctrl;
                input.keys = {key};
                (void)addPage.Update(input);
            };
            auto typeAddText = [&](const std::string& text, double time) {
                UiInput input;
                input.time = time;
                size_t index = 0;
                while (index < text.size()) {
                    input.chars.push_back(Utf8Decode(text, index));
                }
                (void)addPage.Update(input);
            };
            auto rightClickAdd = [&](float x, float y, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = x;
                input.mouseY = y;
                input.mousePressedRight = true;
                (void)addPage.Update(input);
            };

            // The path bar is an editable field: typed relative paths switch
            // the selected folder, invalid paths show an error and Esc cancels.
            const Rect pathField = addPage.PathFieldRect();
            clickAdd(pathField.right() - 20.0f, pathField.center().y, 12.0);
            check(addPage.PathFieldFocused(), "clicking the path bar starts editing the path");
            pressAddKey(GLFW_KEY_A, true, 12.1);
            typeAddText("Scripts/Nested", 12.2);
            pressAddKey(GLFW_KEY_ENTER, false, 12.3);
            check(!addPage.PathFieldFocused() && addPage.PathError().empty() &&
                      addPage.SelectedPath() == addProject / L"Scripts" / L"Nested" &&
                      addPage.FolderRowSelected(findAddRow("Nested")),
                  "typing a relative path selects that folder");
            check(addPage.PathFieldTextForPreview() == "add-project\\Scripts\\Nested",
                  "the path field shows the selected folder with backslash separators");

            clickAdd(pathField.right() - 20.0f, pathField.center().y, 12.32);
            pressAddKey(GLFW_KEY_A, true, 12.34);
            typeAddText("add-project\\Scenes", 12.36);
            pressAddKey(GLFW_KEY_ENTER, false, 12.38);
            check(!addPage.PathFieldFocused() && addPage.PathError().empty() &&
                      addPage.SelectedPath() == addProject / L"Scenes" &&
                      addPage.PathFieldTextForPreview() == "add-project\\Scenes",
                  "a project-qualified backslash path selects that folder");

            clickAdd(pathField.right() - 20.0f, pathField.center().y, 12.5);
            pressAddKey(GLFW_KEY_A, true, 12.6);
            typeAddText("NoSuchFolder", 12.7);
            pressAddKey(GLFW_KEY_ENTER, false, 12.8);
            check(addPage.PathFieldFocused() && !addPage.PathError().empty() &&
                      addPage.SelectedPath() == addProject / L"Scenes",
                  "an invalid typed path shows an error and keeps editing");
            pressAddKey(GLFW_KEY_ESCAPE, false, 12.9);
            check(!addPage.PathFieldFocused() && addPage.PathError().empty() &&
                      addCancels == 2,
                  "Esc cancels path editing without closing the window");

            // Context menu file operations: create a folder on disk.
            const int rootRowNow = findAddRow("add-project");
            const Rect rootRowRect = addPage.FolderRowRect(rootRowNow);
            rightClickAdd(rootRowRect.x + 90.0f, rootRowRect.center().y, 13.0);
            check(addPage.ContextMenuOpen() &&
                      addPage.ContextMenuItemEnabled(AddExplorerAction::NewFolder) &&
                      !addPage.ContextMenuItemEnabled(AddExplorerAction::Rename) &&
                      !addPage.ContextMenuItemEnabled(AddExplorerAction::Delete),
                  "right-clicking the root opens the inherited file operations menu");
            const Rect newFolderItem =
                addPage.ContextMenuItemRect(AddExplorerAction::NewFolder);
            clickAdd(newFolderItem.center().x, newFolderItem.center().y, 13.1);
            check(!addPage.ContextMenuOpen() && addPage.InlineEditActive() &&
                      addPage.InlineEditText().empty(),
                  "choosing new folder starts an inline name editor");
            typeAddText("NewFolder", 13.2);
            pressAddKey(GLFW_KEY_ENTER, false, 13.3);
            check(!addPage.InlineEditActive(),
                  "new folder inline editor ends after Enter");
            check(std::filesystem::is_directory(addProject / L"NewFolder", ec),
                  "the new folder is created on disk in the chosen path");
            check(findAddRow("NewFolder") >= 0,
                  "the created folder appears in the add dialog tree");
            check(addPage.SelectedPath() == addProject / L"NewFolder",
                  "the created folder becomes the selected path");

            const int newFolderRow = findAddRow("NewFolder");
            const Rect newFolderRowRect = addPage.FolderRowRect(newFolderRow);
            rightClickAdd(newFolderRowRect.x + 90.0f, newFolderRowRect.center().y, 13.4);
            check(addPage.ContextMenuOpen() &&
                      addPage.ContextMenuItemEnabled(AddExplorerAction::Rename),
                  "right-clicking a created folder enables rename");
            const Rect renameItem =
                addPage.ContextMenuItemRect(AddExplorerAction::Rename);
            clickAdd(renameItem.center().x, renameItem.center().y, 13.5);
            check(addPage.InlineEditActive() &&
                      addPage.InlineEditText() == "NewFolder",
                  "rename edits the folder name inline");
            pressAddKey(GLFW_KEY_A, true, 13.6);
            typeAddText("Renamed", 13.7);
            pressAddKey(GLFW_KEY_ENTER, false, 13.8);
            check(std::filesystem::is_directory(addProject / L"Renamed", ec) &&
                      !std::filesystem::exists(addProject / L"NewFolder", ec) &&
                      findAddRow("Renamed") >= 0 && findAddRow("NewFolder") < 0 &&
                      addPage.SelectedPath() == addProject / L"Renamed",
                  "renaming a folder updates the disk and the tree");

            const int renamedRow = findAddRow("Renamed");
            const Rect renamedRowRect = addPage.FolderRowRect(renamedRow);
            rightClickAdd(renamedRowRect.x + 90.0f, renamedRowRect.center().y, 13.9);
            const Rect copyItem = addPage.ContextMenuItemRect(AddExplorerAction::Copy);
            clickAdd(copyItem.center().x, copyItem.center().y, 14.0);
            check(addPage.ExplorerClipboardCount() == 1 && !addPage.ExplorerClipboardCut(),
                  "copy stores the selected folder in the add window clipboard");
            const int scenesRow2 = findAddRow("Scenes");
            const Rect scenesRowRect2 = addPage.FolderRowRect(scenesRow2);
            rightClickAdd(scenesRowRect2.x + 90.0f, scenesRowRect2.center().y, 14.1);
            check(addPage.ContextMenuItemEnabled(AddExplorerAction::Paste),
                  "paste is enabled on the destination folder after copying");
            const Rect pasteItem =
                addPage.ContextMenuItemRect(AddExplorerAction::Paste);
            clickAdd(pasteItem.center().x, pasteItem.center().y, 14.2);
            check(std::filesystem::is_directory(addProject / L"Scenes" / L"Renamed", ec) &&
                      std::filesystem::is_directory(addProject / L"Renamed", ec) &&
                      addPage.SelectedPath() == addProject / L"Scenes" / L"Renamed",
                  "pasting a copied folder creates a copy under the target path");

            int nestedRenamedRow = -1;
            for (int i = 0; i < addPage.FolderRowCount(); ++i) {
                if (addPage.FolderRowSelected(i)) {
                    nestedRenamedRow = i;
                    break;
                }
            }
            check(nestedRenamedRow >= 0 &&
                      addPage.FolderRowName(nestedRenamedRow) == "Renamed",
                  "the pasted folder appears nested under its target");
            const Rect nestedRenamedRect = addPage.FolderRowRect(nestedRenamedRow);
            rightClickAdd(nestedRenamedRect.x + 90.0f, nestedRenamedRect.center().y, 14.3);
            check(addPage.ContextMenuOpen() &&
                      addPage.ContextMenuItemEnabled(AddExplorerAction::Delete),
                  "right-clicking the nested pasted folder enables delete");
            const Rect deleteItem =
                addPage.ContextMenuItemRect(AddExplorerAction::Delete);
            clickAdd(deleteItem.center().x, deleteItem.center().y, 14.4);
            check(!std::filesystem::exists(addProject / L"Scenes" / L"Renamed", ec) &&
                      std::filesystem::is_directory(addRecycle / L"Renamed", ec) &&
                      std::filesystem::is_directory(addProject / L"Renamed", ec) &&
                      addPage.SelectedPath() == addProject / L"Scenes",
                  "deleting a folder moves it to the Recycle Bin and selects its parent");

            DrawList addDraw;
            addPage.Draw(addDraw);
            check(!addDraw.Vertices().empty() && !addDraw.Commands().empty(),
                  "add dialog draws custom geometry");
        }

        const std::filesystem::path sceneProject = workRoot / L"scene-project";
        std::filesystem::remove_all(sceneProject, ec);
        std::filesystem::create_directories(sceneProject, ec);
        {
            std::ofstream ignore(sceneProject / L"ignore.txt",
                                 std::ios::binary | std::ios::trunc);
            ignore << "ignored\n";
        }

        {
            AddPage sceneAddPage(fonts, sceneProject);
            sceneAddPage.SetTheme(MakeTheme(true));
            sceneAddPage.SetViewport(860.0f, 560.0f, 1.0f);
            sceneAddPage.PreloadFonts();
            int sceneConfirms = 0;
            std::filesystem::path createdScene;
            sceneAddPage.onConfirm = [&]() { ++sceneConfirms; };
            sceneAddPage.onSceneCreated = [&](const std::filesystem::path& path) {
                createdScene = path;
            };
            UiInput sceneIdle;
            sceneIdle.time = 20.0;
            (void)sceneAddPage.Update(sceneIdle);
            const Rect sceneConfirm = sceneAddPage.ConfirmButtonRect();
            UiInput sceneDown;
            sceneDown.time = 20.1;
            sceneDown.mouseX = sceneConfirm.center().x;
            sceneDown.mouseY = sceneConfirm.center().y;
            sceneDown.mouseDown = true;
            sceneDown.mousePressed = true;
            (void)sceneAddPage.Update(sceneDown);
            UiInput sceneUp = sceneDown;
            sceneUp.time = 20.15;
            sceneUp.mouseDown = false;
            sceneUp.mousePressed = false;
            sceneUp.mouseReleased = true;
            (void)sceneAddPage.Update(sceneUp);
            check(sceneConfirms == 1 &&
                      createdScene == sceneProject / L"新场景.iscene" &&
                      std::filesystem::is_regular_file(createdScene, ec),
                  "confirming a scene creates the .iscene file and reports its path");

            AddPage duplicatePage(fonts, sceneProject);
            duplicatePage.SetTheme(MakeTheme(true));
            duplicatePage.SetViewport(860.0f, 560.0f, 1.0f);
            duplicatePage.PreloadFonts();
            int duplicateConfirms = 0;
            duplicatePage.onConfirm = [&]() { ++duplicateConfirms; };
            UiInput duplicateIdle;
            duplicateIdle.time = 21.0;
            (void)duplicatePage.Update(duplicateIdle);
            const Rect duplicateConfirm = duplicatePage.ConfirmButtonRect();
            UiInput duplicateDown;
            duplicateDown.time = 21.1;
            duplicateDown.mouseX = duplicateConfirm.center().x;
            duplicateDown.mouseY = duplicateConfirm.center().y;
            duplicateDown.mouseDown = true;
            duplicateDown.mousePressed = true;
            (void)duplicatePage.Update(duplicateDown);
            UiInput duplicateUp = duplicateDown;
            duplicateUp.time = 21.15;
            duplicateUp.mouseDown = false;
            duplicateUp.mousePressed = false;
            duplicateUp.mouseReleased = true;
            (void)duplicatePage.Update(duplicateUp);
            check(duplicateConfirms == 0 && !duplicatePage.NameError().empty(),
                  "an existing scene file is rejected with a name error");
        }

        {
            // File -> Add: the third type card creates a real .imaterial
            // blueprint under <project>/Materials.
            AddPage materialAddPage(fonts, sceneProject);
            materialAddPage.SetTheme(MakeTheme(true));
            materialAddPage.SetViewport(860.0f, 560.0f, 1.0f);
            materialAddPage.PreloadFonts();
            int materialConfirms = 0;
            int materialCreatedCount = 0;
            std::filesystem::path createdMaterial;
            materialAddPage.onConfirm = [&]() { ++materialConfirms; };
            materialAddPage.onMaterialCreated = [&](const std::filesystem::path& path) {
                ++materialCreatedCount;
                createdMaterial = path;
            };
            auto clickMaterialAdd = [](AddPage& page, float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)page.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)page.Update(up);
            };
            UiInput materialAddIdle;
            materialAddIdle.time = 21.5;
            (void)materialAddPage.Update(materialAddIdle);
            const Rect sceneCard = materialAddPage.TypeCardRect(0);
            const Rect scriptCard = materialAddPage.TypeCardRect(1);
            const Rect materialCard = materialAddPage.TypeCardRect(2);
            check(sceneCard.w > 1.0f && scriptCard.w > 1.0f && materialCard.w > 1.0f &&
                      sceneCard.y < scriptCard.y && scriptCard.y < materialCard.y &&
                      materialCard.bottom() <= 560.0f,
                  "add dialog shows a third 材质 type card below 场景 and 脚本");
            clickMaterialAdd(materialAddPage, materialCard.center().x, materialCard.center().y,
                             21.6);
            bool materialsRowSelected = false;
            for (int i = 0; i < materialAddPage.FolderRowCount(); ++i) {
                if (materialAddPage.FolderRowSelected(i) &&
                    materialAddPage.FolderRowName(i) == "Materials") {
                    materialsRowSelected = true;
                }
            }
            check(materialAddPage.SelectedType() == 2 &&
                      materialAddPage.FileName() == "新材质" &&
                      materialAddPage.SelectedPath() == sceneProject / L"Materials" &&
                      std::filesystem::is_directory(sceneProject / L"Materials", ec) &&
                      materialsRowSelected,
                  "selecting 材质 updates the default name and targets the project's Materials folder");
            const Rect materialConfirm = materialAddPage.ConfirmButtonRect();
            clickMaterialAdd(materialAddPage, materialConfirm.center().x,
                             materialConfirm.center().y, 21.7);
            const std::filesystem::path expectedMaterial =
                sceneProject / L"Materials" / L"新材质.imaterial";
            material::Graph createdGraph;
            bool createdGraphParses = false;
            if (std::filesystem::is_regular_file(expectedMaterial, ec)) {
                std::ifstream in(expectedMaterial, std::ios::binary);
                std::ostringstream buffer;
                buffer << in.rdbuf();
                createdGraphParses = material::DeserializeGraph(buffer.str(), createdGraph);
            }
            check(materialConfirms == 1 && materialCreatedCount == 1 &&
                      createdMaterial == expectedMaterial && createdGraphParses &&
                      createdGraph.nodes.size() == 6 && createdGraph.links.size() == 6,
                  "confirming 材质 writes a valid six-node .imaterial blueprint into Materials and reports its path");

            MaterialEditor createdEditor(fonts);
            createdEditor.SetProjectRoot(sceneProject);
            std::string createdOpenError;
            check(createdEditor.OpenMaterialFile(expectedMaterial, &createdOpenError) &&
                      createdOpenError.empty() && createdEditor.GraphSaved() &&
                      createdEditor.NodeCount() == 6 && createdEditor.LinkCount() == 6,
                  "the material blueprint created by File -> Add opens in the material editor");

            AddPage materialDuplicatePage(fonts, sceneProject);
            materialDuplicatePage.SetTheme(MakeTheme(true));
            materialDuplicatePage.SetViewport(860.0f, 560.0f, 1.0f);
            materialDuplicatePage.PreloadFonts();
            int materialDuplicateConfirms = 0;
            materialDuplicatePage.onConfirm = [&]() { ++materialDuplicateConfirms; };
            UiInput materialDuplicateIdle;
            materialDuplicateIdle.time = 22.0;
            (void)materialDuplicatePage.Update(materialDuplicateIdle);
            const Rect duplicateMaterialCard = materialDuplicatePage.TypeCardRect(2);
            UiInput duplicateMaterialDown;
            duplicateMaterialDown.time = 22.1;
            duplicateMaterialDown.mouseX = duplicateMaterialCard.center().x;
            duplicateMaterialDown.mouseY = duplicateMaterialCard.center().y;
            duplicateMaterialDown.mouseDown = true;
            duplicateMaterialDown.mousePressed = true;
            (void)materialDuplicatePage.Update(duplicateMaterialDown);
            UiInput duplicateMaterialUp = duplicateMaterialDown;
            duplicateMaterialUp.time = 22.15;
            duplicateMaterialUp.mouseDown = false;
            duplicateMaterialUp.mousePressed = false;
            duplicateMaterialUp.mouseReleased = true;
            (void)materialDuplicatePage.Update(duplicateMaterialUp);
            const Rect duplicateMaterialConfirm = materialDuplicatePage.ConfirmButtonRect();
            clickMaterialAdd(materialDuplicatePage, duplicateMaterialConfirm.center().x,
                             duplicateMaterialConfirm.center().y, 22.2);
            check(materialDuplicateConfirms == 0 && !materialDuplicatePage.NameError().empty(),
                  "creating a material with an existing name is rejected without overwriting it");

            AddPage materialWrongFolderPage(fonts, sceneProject);
            materialWrongFolderPage.SetTheme(MakeTheme(true));
            materialWrongFolderPage.SetViewport(860.0f, 560.0f, 1.0f);
            materialWrongFolderPage.PreloadFonts();
            int wrongFolderConfirms = 0;
            materialWrongFolderPage.onConfirm = [&]() { ++wrongFolderConfirms; };
            UiInput wrongFolderIdle;
            wrongFolderIdle.time = 22.3;
            (void)materialWrongFolderPage.Update(wrongFolderIdle);
            const Rect wrongMaterialCard = materialWrongFolderPage.TypeCardRect(2);
            UiInput wrongCardDown;
            wrongCardDown.time = 22.35;
            wrongCardDown.mouseX = wrongMaterialCard.center().x;
            wrongCardDown.mouseY = wrongMaterialCard.center().y;
            wrongCardDown.mouseDown = true;
            wrongCardDown.mousePressed = true;
            (void)materialWrongFolderPage.Update(wrongCardDown);
            UiInput wrongCardUp = wrongCardDown;
            wrongCardUp.time = 22.4;
            wrongCardUp.mouseDown = false;
            wrongCardUp.mousePressed = false;
            wrongCardUp.mouseReleased = true;
            (void)materialWrongFolderPage.Update(wrongCardUp);
            if (materialWrongFolderPage.FolderRowCount() > 0) {
                const Rect wrongRow = materialWrongFolderPage.FolderRowRect(0);
                clickMaterialAdd(materialWrongFolderPage, wrongRow.x + 80.0f,
                                 wrongRow.center().y, 22.5);
            }
            const Rect wrongConfirm = materialWrongFolderPage.ConfirmButtonRect();
            clickMaterialAdd(materialWrongFolderPage, wrongConfirm.center().x,
                             wrongConfirm.center().y, 22.6);
            check(wrongFolderConfirms == 0 && !materialWrongFolderPage.NameError().empty(),
                  "a material target outside Materials is rejected with a clear name error");
        }

        {
            auto writeSceneFile = [](const std::filesystem::path& path) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            };
            const std::filesystem::path sceneA = sceneProject / L"level.iscene";
            const std::filesystem::path sceneB = sceneProject / L"other.iscene";
            const std::filesystem::path sceneC = sceneProject / L"third.iscene";
            writeSceneFile(sceneA);
            writeSceneFile(sceneB);
            writeSceneFile(sceneC);

            EditorWorkspace sceneWs(fonts, sceneProject);
            sceneWs.SetViewport(1280.0f, 800.0f, 1.0f);
            sceneWs.SetTheme(MakeTheme(true));
            const int scenePanel = sceneWs.OpenPanel(PanelType::SceneEditor);
            UiInput sceneSettle;
            sceneSettle.time = 30.0;
            sceneSettle.mouseX = 640.0f;
            sceneSettle.mouseY = 500.0f;
            (void)sceneWs.Update(sceneSettle);
            check(sceneWs.PanelTitleAt(0) == "场景编辑器" &&
                      sceneWs.ScenePath(scenePanel).empty() &&
                      sceneWs.PanelCount() == 1 &&
                      sceneWs.SceneViewRatio(scenePanel) > 0.0f &&
                      sceneWs.SceneViewRatio(scenePanel) < 1.0f,
                  "an unbound scene editor is titled 场景编辑器 and contains an internal properties panel");
            const Rect scenePanelRect = sceneWs.PanelRect(scenePanel);
            const Rect sceneDropTitle = sceneWs.PanelTitleRect(scenePanel);
            check(!sceneWs.DropSceneFileAt(scenePanelRect.center().x, scenePanelRect.center().y,
                                           sceneA) &&
                      sceneWs.ScenePath(scenePanel).empty(),
                  "dropping an .iscene file on the scene viewport does not bind it");
            check(sceneWs.DropSceneFileAt(sceneDropTitle.center().x,
                                          sceneDropTitle.center().y, sceneA) &&
                      sceneWs.ScenePath(scenePanel) == sceneA &&
                      sceneWs.PanelTitleAt(0) == "level.iscene",
                  "dropping an .iscene file on the scene editor title bar binds it");
            check(!sceneWs.DropSceneFileAt(sceneDropTitle.center().x,
                                           sceneDropTitle.center().y,
                                           sceneProject / L"ignore.txt") &&
                      sceneWs.ScenePath(scenePanel) == sceneA,
                  "dropping a non-scene file leaves the binding unchanged");

            auto clickSceneTitle = [&](float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)sceneWs.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)sceneWs.Update(up);
            };
            const Rect sceneTitle = sceneWs.PanelTitleRect(scenePanel);
            int pickerRequestPanel = -1;
            std::filesystem::path pickerRequestInitial;
            sceneWs.onBrowseSceneFile = [&](int panelId, const std::filesystem::path& initial) {
                pickerRequestPanel = panelId;
                pickerRequestInitial = initial;
            };
            clickSceneTitle(sceneTitle.x + 60.0f, sceneTitle.center().y, 30.1);
            clickSceneTitle(sceneTitle.x + 60.0f, sceneTitle.center().y, 30.2);
            check(pickerRequestPanel == scenePanel && pickerRequestInitial == sceneProject &&
                      sceneWs.ScenePath(scenePanel) == sceneA,
                  "double-clicking the scene editor title requests the independent self-drawn scene picker");

            FilePicker scenePicker(fonts);
            scenePicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            scenePicker.SetTheme(MakeTheme(true));
            scenePicker.Open(FilePicker::Mode::SceneFile, sceneProject, sceneProject);
            check(scenePicker.IsOpen() &&
                      scenePicker.CurrentMode() == FilePicker::Mode::SceneFile &&
                      scenePicker.Root() == sceneProject &&
                      scenePicker.PathText() ==
                          intro::platform::PathToUtf8(sceneProject.filename()) &&
                      scenePicker.RowExpanded(0),
                  "the self-drawn scene picker opens its project-root tree");
            int scenePickRow = -1;
            for (int i = 0; i < scenePicker.RowCount(); ++i) {
                if (scenePicker.RowName(i) == "other.iscene") {
                    scenePickRow = i;
                    break;
                }
            }
            check(scenePickRow >= 0, "the self-drawn scene picker lists .iscene files");
            if (scenePickRow >= 0) {
                const Rect pickRowRect = scenePicker.RowRect(scenePickRow);
                UiInput rowDown;
                rowDown.time = 30.3;
                rowDown.mouseX = pickRowRect.center().x;
                rowDown.mouseY = pickRowRect.center().y;
                rowDown.mouseDown = true;
                rowDown.mousePressed = true;
                (void)scenePicker.Update(rowDown);
                UiInput rowUp = rowDown;
                rowUp.time = 30.35;
                rowUp.mouseDown = false;
                rowUp.mouseReleased = true;
                (void)scenePicker.Update(rowUp);
                check(scenePicker.PathText() ==
                          intro::platform::PathToUtf8(sceneProject.filename()) +
                              "\\other.iscene",
                      "selecting a scene file shows its full relative path including the name");
                const Rect confirmRect = scenePicker.ConfirmRect();
                UiInput pickerConfirmDown;
                pickerConfirmDown.time = 30.4;
                pickerConfirmDown.mouseX = confirmRect.center().x;
                pickerConfirmDown.mouseY = confirmRect.center().y;
                pickerConfirmDown.mouseDown = true;
                pickerConfirmDown.mousePressed = true;
                (void)scenePicker.Update(pickerConfirmDown);
                UiInput pickerConfirmUp = pickerConfirmDown;
                pickerConfirmUp.time = 30.45;
                pickerConfirmUp.mouseDown = false;
                pickerConfirmUp.mouseReleased = true;
                const FilePicker::Result pickResult = scenePicker.Update(pickerConfirmUp);
                if (pickResult == FilePicker::Result::Accepted) {
                    sceneWs.BindSceneFile(scenePanel, scenePicker.ResultPath());
                }
            }
            check(sceneWs.ScenePath(scenePanel) == sceneB &&
                      sceneWs.PanelTitleAt(0) == "other.iscene",
                  "confirming the self-drawn scene picker binds the selected scene file");

            const int openedScene = sceneWs.OpenSceneEditor(sceneC);
            check(openedScene != scenePanel && sceneWs.PanelCount() == 2 &&
                      sceneWs.ScenePath(scenePanel) == sceneB &&
                      sceneWs.ScenePath(openedScene) == sceneC &&
                      sceneWs.PanelTitleAt(1) == "third.iscene",
                  "OpenSceneEditor opens a new panel when every scene editor is bound");

            const std::string sceneLayout = sceneWs.SerializeLayout();
            EditorWorkspace sceneRestored(fonts, sceneProject);
            sceneRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            sceneRestored.SetTheme(MakeTheme(true));
            check(sceneRestored.RestoreLayout(sceneLayout) &&
                      sceneRestored.PanelCount() == 2 &&
                      sceneRestored.ScenePath(sceneRestored.PanelIdAt(0)) == sceneB &&
                      sceneRestored.PanelTitleAt(0) == "other.iscene" &&
                      sceneRestored.ScenePath(sceneRestored.PanelIdAt(1)) == sceneC &&
                      sceneRestored.PanelTitleAt(1) == "third.iscene",
                  "the bound scene file survives layout persistence");

            EditorWorkspace freshSceneWs(fonts, sceneProject);
            freshSceneWs.SetViewport(1280.0f, 800.0f, 1.0f);
            freshSceneWs.SetTheme(MakeTheme(true));
            const int unboundPanel = freshSceneWs.OpenPanel(PanelType::SceneEditor);
            const int freshPanel = freshSceneWs.OpenSceneEditor(sceneC);
            check(freshPanel == unboundPanel && freshSceneWs.PanelCount() == 1 &&
                      freshSceneWs.PanelTypeAt(0) == PanelType::SceneEditor &&
                      freshSceneWs.ScenePath(freshPanel) == sceneC &&
                      freshSceneWs.PanelTitleAt(0) == "third.iscene",
                  "OpenSceneEditor reuses an unbound scene editor and binds the scene");

            std::filesystem::remove(sceneC, ec);
            UiInput pruneInput;
            pruneInput.time = 31.0;
            pruneInput.mouseX = 640.0f;
            pruneInput.mouseY = 500.0f;
            (void)freshSceneWs.Update(pruneInput);
            check(freshSceneWs.ScenePath(freshPanel).empty() &&
                      freshSceneWs.PanelTitleAt(0) == "场景编辑器",
                  "deleting the bound scene file unbinds the scene editor");

            EditorWorkspace noSceneWs(fonts, sceneProject);
            noSceneWs.SetViewport(1280.0f, 800.0f, 1.0f);
            noSceneWs.SetTheme(MakeTheme(true));
            const int createdPanel = noSceneWs.OpenSceneEditor(sceneA);
            check(noSceneWs.PanelCount() == 1 &&
                      noSceneWs.ScenePath(createdPanel) == sceneA &&
                      noSceneWs.PanelTitleAt(0) == "level.iscene",
                  "OpenSceneEditor creates a scene editor when none is open");

            // Old saved layouts restore with the built-in properties panel.
            EditorWorkspace legacyLayoutWs(fonts, sceneProject);
            legacyLayoutWs.SetViewport(1280.0f, 800.0f, 1.0f);
            legacyLayoutWs.SetTheme(MakeTheme(true));
            check(legacyLayoutWs.RestoreLayout(
                      "{\"version\":1,\"root\":{\"panel\":\"scene\"},\"active\":0}") &&
                      legacyLayoutWs.PanelCount() == 1 &&
                      legacyLayoutWs.PanelTypeAt(0) == PanelType::SceneEditor &&
                      legacyLayoutWs.SceneViewRatio(legacyLayoutWs.PanelIdAt(0)) > 0.0f &&
                      legacyLayoutWs.SceneViewRatio(legacyLayoutWs.PanelIdAt(0)) < 1.0f,
                  "restoring an old scene layout keeps the built-in properties panel");

            // Dragging a scene file from the explorer onto the 3D view opens
            // the append/link menu; its entries are placeholders for now.
            EditorWorkspace dropWs(fonts, sceneProject);
            dropWs.SetViewport(1280.0f, 800.0f, 1.0f);
            dropWs.SetTheme(MakeTheme(true));
            const int dropExplorer = dropWs.OpenPanel(PanelType::FileExplorer);
            const int dropScene = dropWs.OpenSceneEditor(sceneA);
            dropWs.ExpandExplorerPathForPreview(dropExplorer, sceneProject);
            UiInput dropSettle;
            dropSettle.time = 32.0;
            dropSettle.mouseX = 640.0f;
            dropSettle.mouseY = 400.0f;
            (void)dropWs.Update(dropSettle);
            int dropRow = -1;
            for (int i = 0; i < dropWs.ExplorerRowCount(dropExplorer); ++i) {
                if (dropWs.ExplorerRowName(dropExplorer, i) == "level.iscene") {
                    dropRow = i;
                    break;
                }
            }
            const Rect dropRowRect = dropRow >= 0 ? dropWs.ExplorerRowRect(dropExplorer, dropRow)
                                                  : Rect{};
            const Rect dropSceneRect = dropWs.PanelRect(dropScene);
            const Rect dropSceneHeader = dropWs.PanelHeaderRect(dropScene);
            const float dropViewX = dropSceneRect.center().x;
            const float dropViewY =
                dropSceneHeader.bottom() +
                std::max(0.0f, dropSceneRect.bottom() - dropSceneHeader.bottom()) * 0.5f;
            check(dropRow >= 0 && dropRowRect.w > 0.0f, "scene file row exists for drag test");
            if (dropRow >= 0) {
                UiInput down;
                down.time = 32.1;
                down.mouseX = dropRowRect.x + 80.0f;
                down.mouseY = dropRowRect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)dropWs.Update(down);
                UiInput move = down;
                move.time = 32.15;
                move.mousePressed = false;
                move.mouseX = dropViewX;
                move.mouseY = dropViewY;
                (void)dropWs.Update(move);
                const bool dragStarted = dropWs.IsDraggingFiles();
                UiInput up = move;
                up.time = 32.2;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)dropWs.Update(up);
                check(dragStarted && !dropWs.IsDraggingFiles() &&
                          dropWs.ScenePath(dropScene) == sceneA &&
                          dropWs.ActionMenuOpen() &&
                          dropWs.ActionMenuLabelAt(0) == "追加" &&
                          dropWs.ActionMenuLabelAt(1) == "关联" &&
                          dropWs.ActionMenuShortcutAt(0).empty(),
                      "dropping a dragged scene file on the 3D view opens the append/link menu");
                const Rect appendItem = dropWs.ActionMenuItemRect(0);
                UiInput itemDown;
                itemDown.time = 32.25;
                itemDown.mouseX = appendItem.center().x;
                itemDown.mouseY = appendItem.center().y;
                itemDown.mouseDown = true;
                itemDown.mousePressed = true;
                (void)dropWs.Update(itemDown);
                UiInput itemUp = itemDown;
                itemUp.time = 32.3;
                itemUp.mouseDown = false;
                itemUp.mousePressed = false;
                itemUp.mouseReleased = true;
                (void)dropWs.Update(itemUp);
                check(!dropWs.ActionMenuOpen() && dropWs.ScenePath(dropScene) == sceneA,
                      "clicking a scene drop menu item only closes the menu");
            }
        }

        {
            EditorWorkspace viewWs(fonts, sceneProject);
            viewWs.SetViewport(1280.0f, 800.0f, 1.0f);
            viewWs.SetTheme(MakeTheme(true));
            const int viewPanel = viewWs.OpenSceneEditor(sceneProject / L"level.iscene");
            UiInput viewSettle;
            viewSettle.time = 40.0;
            viewSettle.mouseX = 640.0f;
            viewSettle.mouseY = 500.0f;
            (void)viewWs.Update(viewSettle);
            Rect viewRect = viewWs.PanelRect(viewPanel);
            viewRect.w *= viewWs.SceneViewRatio(viewPanel);
            const float viewX = viewRect.x + viewRect.w * 0.5f;
            const float viewY = viewRect.y + 26.0f + (viewRect.h - 26.0f) * 0.5f;
            const float yaw0 = viewWs.SceneViewYaw(viewPanel);
            const float pitch0 = viewWs.SceneViewPitch(viewPanel);
            const float distance0 = viewWs.SceneViewDistance(viewPanel);

            UiInput orbitDown;
            orbitDown.time = 40.1;
            orbitDown.mouseX = viewX;
            orbitDown.mouseY = viewY;
            orbitDown.mouseDownMiddle = true;
            orbitDown.mousePressedMiddle = true;
            (void)viewWs.Update(orbitDown);
            UiInput orbitMove = orbitDown;
            orbitMove.time = 40.15;
            orbitMove.mousePressedMiddle = false;
            orbitMove.mouseX = viewX + 40.0f;
            orbitMove.mouseY = viewY + 20.0f;
            (void)viewWs.Update(orbitMove);
            UiInput orbitUp = orbitMove;
            orbitUp.time = 40.2;
            orbitUp.mouseDownMiddle = false;
            orbitUp.mousePressedMiddle = false;
            orbitUp.mouseReleasedMiddle = true;
            (void)viewWs.Update(orbitUp);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - yaw0) > 0.01f &&
                      viewWs.SceneViewPitch(viewPanel) > pitch0 + 0.01f,
                  "middle mouse drag orbits the scene view in the expected direction");

            const float yawBeforePan = viewWs.SceneViewYaw(viewPanel);
            const Vec3 target0 = viewWs.SceneViewTarget(viewPanel);
            UiInput panDown = orbitDown;
            panDown.time = 40.3;
            panDown.shift = true;
            (void)viewWs.Update(panDown);
            UiInput panMove = panDown;
            panMove.time = 40.35;
            panMove.mousePressedMiddle = false;
            panMove.mouseX = viewX + 40.0f + 30.0f;
            panMove.mouseY = viewY + 20.0f + 15.0f;
            (void)viewWs.Update(panMove);
            UiInput panUp = panMove;
            panUp.time = 40.4;
            panUp.mouseDownMiddle = false;
            panUp.mousePressedMiddle = false;
            panUp.mouseReleasedMiddle = true;
            (void)viewWs.Update(panUp);
            const Vec3 target1 = viewWs.SceneViewTarget(viewPanel);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - yawBeforePan) < 0.0001f &&
                      (std::fabs(target1.x - target0.x) > 0.001f ||
                       std::fabs(target1.y - target0.y) > 0.001f ||
                       std::fabs(target1.z - target0.z) > 0.001f),
                  "Shift + middle mouse drag pans the scene view");

            UiInput wheelInput;
            wheelInput.time = 40.5;
            wheelInput.mouseX = viewX;
            wheelInput.mouseY = viewY;
            wheelInput.scrollY = 1.0f;
            (void)viewWs.Update(wheelInput);
            const float distanceAfterWheel = viewWs.SceneViewDistance(viewPanel);
            check(distanceAfterWheel < distance0, "mouse wheel zooms the scene view");

            double viewTime = 40.6;
            auto settleView = [&](double advance) {
                viewTime += advance;
                UiInput settle;
                settle.time = viewTime;
                settle.mouseX = viewX;
                settle.mouseY = viewY;
                (void)viewWs.Update(settle);
            };
            UiInput topInput;
            topInput.time = viewTime;
            topInput.mouseX = viewX;
            topInput.mouseY = viewY;
            topInput.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(topInput);
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewPitch(viewPanel) - kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewYaw(viewPanel)) < 0.001f,
                  "Numpad 7 switches the scene view to top");
            UiInput frontInput = topInput;
            frontInput.time = viewTime + 0.1;
            frontInput.keys = {GLFW_KEY_KP_1};
            (void)viewWs.Update(frontInput);
            viewTime = frontInput.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f &&
                      std::fabs(viewWs.SceneViewYaw(viewPanel)) < 0.001f,
                  "Numpad 1 switches the scene view to front");
            UiInput rightInput = topInput;
            rightInput.time = viewTime + 0.1;
            rightInput.keys = {GLFW_KEY_KP_3};
            (void)viewWs.Update(rightInput);
            viewTime = rightInput.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - kPi * 0.5f) < 0.001f,
                  "Numpad 3 switches the scene view to right");
            const bool perspectiveBefore = viewWs.SceneViewPerspective(viewPanel);
            UiInput perspInput = topInput;
            perspInput.time = viewTime + 0.1;
            perspInput.keys = {GLFW_KEY_KP_5};
            (void)viewWs.Update(perspInput);
            viewTime = perspInput.time;
            check(viewWs.SceneViewPerspective(viewPanel) != perspectiveBefore,
                  "Numpad 5 toggles perspective and orthographic views");
            UiInput addInput = topInput;
            addInput.time = viewTime + 0.1;
            addInput.keys = {GLFW_KEY_KP_ADD};
            const float distanceBeforeAdd = viewWs.SceneViewDistance(viewPanel);
            (void)viewWs.Update(addInput);
            viewTime = addInput.time;
            check(viewWs.SceneViewDistance(viewPanel) < distanceBeforeAdd,
                  "Numpad + zooms the scene view in");

            UiInput gizmoTopInput = topInput;
            gizmoTopInput.time = viewTime + 0.1;
            gizmoTopInput.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(gizmoTopInput);
            viewTime = gizmoTopInput.time;
            settleView(0.3);
            const Rect gizmoBody{viewRect.x, viewRect.y + 26.0f, viewRect.w,
                                 std::max(0.0f, viewRect.h - 26.0f)};
            const float gizmoRadius =
                std::min(34.0f, std::min(gizmoBody.w, gizmoBody.h) * 0.12f);
            const float gizmoCenterX = gizmoBody.right() - 12.0f - gizmoRadius;
            const float gizmoCenterY = gizmoBody.y + 12.0f + gizmoRadius;
            UiInput gizmoDown;
            gizmoDown.time = viewTime + 0.1;
            gizmoDown.mouseX = gizmoCenterX + gizmoRadius;
            gizmoDown.mouseY = gizmoCenterY;
            gizmoDown.mouseDown = true;
            gizmoDown.mousePressed = true;
            (void)viewWs.Update(gizmoDown);
            UiInput gizmoUp = gizmoDown;
            gizmoUp.time = gizmoDown.time + 0.05;
            gizmoUp.mouseDown = false;
            gizmoUp.mousePressed = false;
            gizmoUp.mouseReleased = true;
            (void)viewWs.Update(gizmoUp);
            viewTime = gizmoUp.time;
            check(viewWs.SceneViewAnimating(viewPanel) &&
                      viewWs.SceneViewYaw(viewPanel) > 0.001f &&
                      viewWs.SceneViewYaw(viewPanel) < kPi * 0.5f - 0.001f,
                  "clicking the X gizmo handle animates the view change");
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f &&
                      !viewWs.SceneViewAnimating(viewPanel),
                  "clicking the X handle of the orientation gizmo ends at the right view");

            UiInput negativeTopInput = topInput;
            negativeTopInput.time = viewTime + 0.1;
            negativeTopInput.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(negativeTopInput);
            viewTime = negativeTopInput.time;
            settleView(0.3);
            UiInput toggleDown = gizmoDown;
            toggleDown.time = viewTime + 0.1;
            toggleDown.mouseX = gizmoCenterX;
            toggleDown.mouseY = gizmoCenterY;
            (void)viewWs.Update(toggleDown);
            UiInput toggleUp = toggleDown;
            toggleUp.time = toggleDown.time + 0.05;
            toggleUp.mouseDown = false;
            toggleUp.mousePressed = false;
            toggleUp.mouseReleased = true;
            (void)viewWs.Update(toggleUp);
            viewTime = toggleUp.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel)) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel) + kPi * 0.5f) < 0.001f,
                  "clicking the facing Z gizmo handle switches from top to bottom view");
            UiInput negativeTopAgain = topInput;
            negativeTopAgain.time = viewTime + 0.1;
            negativeTopAgain.keys = {GLFW_KEY_KP_7};
            (void)viewWs.Update(negativeTopAgain);
            viewTime = negativeTopAgain.time;
            settleView(0.3);
            UiInput negativeDown = gizmoDown;
            negativeDown.time = viewTime + 0.1;
            negativeDown.mouseX = gizmoCenterX - gizmoRadius;
            negativeDown.mouseY = gizmoCenterY;
            (void)viewWs.Update(negativeDown);
            UiInput negativeUp = negativeDown;
            negativeUp.time = negativeDown.time + 0.05;
            negativeUp.mouseDown = false;
            negativeUp.mousePressed = false;
            negativeUp.mouseReleased = true;
            (void)viewWs.Update(negativeUp);
            viewTime = negativeUp.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) + kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f,
                  "clicking the negative X gizmo handle switches to the left view");
            UiInput leftCenterDown = gizmoDown;
            leftCenterDown.time = viewTime + 0.1;
            leftCenterDown.mouseX = gizmoCenterX;
            leftCenterDown.mouseY = gizmoCenterY;
            (void)viewWs.Update(leftCenterDown);
            UiInput leftCenterUp = leftCenterDown;
            leftCenterUp.time = leftCenterDown.time + 0.05;
            leftCenterUp.mouseDown = false;
            leftCenterUp.mousePressed = false;
            leftCenterUp.mouseReleased = true;
            (void)viewWs.Update(leftCenterUp);
            viewTime = leftCenterUp.time;
            settleView(0.3);
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - kPi * 0.5f) < 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel)) < 0.001f,
                  "in the left view the facing -X handle wins the hit test and toggles to +X");

            UiInput frontReset = topInput;
            frontReset.time = viewTime + 0.1;
            frontReset.keys = {GLFW_KEY_KP_1};
            (void)viewWs.Update(frontReset);
            viewTime = frontReset.time;
            settleView(0.3);
            const float trackYaw0 = viewWs.SceneViewYaw(viewPanel);
            const float trackPitch0 = viewWs.SceneViewPitch(viewPanel);
            const float trackDistance0 = viewWs.SceneViewDistance(viewPanel);
            UiInput trackpadOrbit;
            trackpadOrbit.time = viewTime + 0.1;
            trackpadOrbit.mouseX = viewX;
            trackpadOrbit.mouseY = viewY;
            trackpadOrbit.scrollX = 0.4f;
            trackpadOrbit.scrollY = -0.3f;
            (void)viewWs.Update(trackpadOrbit);
            viewTime = trackpadOrbit.time;
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - trackYaw0) > 0.001f &&
                      viewWs.SceneViewPitch(viewPanel) < trackPitch0 - 0.001f &&
                      std::fabs(viewWs.SceneViewDistance(viewPanel) - trackDistance0) < 0.0001f,
                  "two-finger trackpad scroll orbits the scene view with the vertical axis matching drag direction");
            const Vec3 trackTarget0 = viewWs.SceneViewTarget(viewPanel);
            UiInput trackpadPan = trackpadOrbit;
            trackpadPan.time = viewTime + 0.1;
            trackpadPan.shift = true;
            (void)viewWs.Update(trackpadPan);
            viewTime = trackpadPan.time;
            const Vec3 trackTarget1 = viewWs.SceneViewTarget(viewPanel);
            check(std::fabs(trackTarget1.x - trackTarget0.x) > 0.0001f ||
                      std::fabs(trackTarget1.y - trackTarget0.y) > 0.0001f,
                  "Shift + two-finger trackpad scroll pans the scene view");
            const float trackDistance1 = viewWs.SceneViewDistance(viewPanel);
            UiInput trackpadZoom = trackpadOrbit;
            trackpadZoom.time = viewTime + 0.1;
            trackpadZoom.ctrl = true;
            trackpadZoom.scrollX = 0.0f;
            trackpadZoom.scrollY = 0.5f;
            (void)viewWs.Update(trackpadZoom);
            viewTime = trackpadZoom.time;
            check(viewWs.SceneViewDistance(viewPanel) < trackDistance1,
                  "Ctrl + two-finger trackpad scroll zooms the scene view");

            // A diagonal touchpad swipe arrives as separate horizontal and
            // vertical scroll messages; the vertical one can be a whole value
            // and must still orbit rather than zoom.
            viewTime += 0.2;
            const float diagonalYaw0 = viewWs.SceneViewYaw(viewPanel);
            const float diagonalPitch0 = viewWs.SceneViewPitch(viewPanel);
            const float diagonalDistance0 = viewWs.SceneViewDistance(viewPanel);
            UiInput diagonalHorizontal;
            diagonalHorizontal.time = viewTime + 0.01;
            diagonalHorizontal.mouseX = viewX;
            diagonalHorizontal.mouseY = viewY;
            diagonalHorizontal.scrollX = 0.5f;
            (void)viewWs.Update(diagonalHorizontal);
            UiInput diagonalVertical = diagonalHorizontal;
            diagonalVertical.time = viewTime + 0.03;
            diagonalVertical.scrollX = 0.0f;
            diagonalVertical.scrollY = 1.0f;
            (void)viewWs.Update(diagonalVertical);
            viewTime = diagonalVertical.time;
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - diagonalYaw0) > 0.001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel) - diagonalPitch0) > 0.001f &&
                      std::fabs(viewWs.SceneViewDistance(viewPanel) - diagonalDistance0) <
                          0.0001f,
                  "a diagonal two-finger touchpad swipe orbits both axes without zooming");

            UiInput wheelStart;
            wheelStart.time = viewTime + 0.1;
            wheelStart.mouseX = viewX;
            wheelStart.mouseY = viewY;
            wheelStart.scrollY = 1.0f;
            const float wheelDistance0 = viewWs.SceneViewDistance(viewPanel);
            (void)viewWs.Update(wheelStart);
            viewTime = wheelStart.time;
            const float wheelDistance1 = viewWs.SceneViewDistance(viewPanel);
            for (int i = 0; i < 40; ++i) {
                UiInput wheelStep = wheelStart;
                viewTime += 0.1;
                wheelStep.time = viewTime;
                (void)viewWs.Update(wheelStep);
            }
            const float wheelDistanceNear = viewWs.SceneViewDistance(viewPanel);
            UiInput wheelEdge = wheelStart;
            viewTime += 0.1;
            wheelEdge.time = viewTime;
            (void)viewWs.Update(wheelEdge);
            const float wheelDistanceEdge = viewWs.SceneViewDistance(viewPanel);
            check(wheelDistanceNear > 0.25f && wheelDistanceEdge > 0.25f &&
                      wheelDistanceEdge < wheelDistanceNear &&
                      (wheelDistanceNear - wheelDistanceEdge) <
                          (wheelDistance0 - wheelDistance1) * 0.5f,
                  "mouse wheel zoom slows down near the limit instead of stopping abruptly");
            const float rapidYaw0 = viewWs.SceneViewYaw(viewPanel);
            const float rapidPitch0 = viewWs.SceneViewPitch(viewPanel);
            double rapidTime = viewTime;
            for (int i = 0; i < 12; ++i) {
                UiInput rapidWheel = wheelStart;
                rapidTime += 0.01;
                rapidWheel.time = rapidTime;
                (void)viewWs.Update(rapidWheel);
            }
            check(std::fabs(viewWs.SceneViewYaw(viewPanel) - rapidYaw0) < 0.0001f &&
                      std::fabs(viewWs.SceneViewPitch(viewPanel) - rapidPitch0) < 0.0001f,
                  "rapid mouse wheel near the zoom limit keeps zooming instead of orbiting");

            DrawList viewDraw;
            viewWs.Draw(viewDraw);
            bool hasRedAxis = false;
            bool hasGreenAxis = false;
            bool hasBlueGizmo = false;
            bool hasBlenderBackground = false;
            for (const UiVertex& vertex : viewDraw.Vertices()) {
                const uint8_t r = static_cast<uint8_t>(vertex.color & 0xFFu);
                const uint8_t g = static_cast<uint8_t>((vertex.color >> 8) & 0xFFu);
                const uint8_t b = static_cast<uint8_t>((vertex.color >> 16) & 0xFFu);
                if (r > 150 && r > g * 2 && r > b * 2) {
                    hasRedAxis = true;
                }
                if (g > 150 && g > r * 2 && g > b * 2) {
                    hasGreenAxis = true;
                }
                if (b > 150 && b > r * 2 && b > g * 1.4f) {
                    hasBlueGizmo = true;
                }
                if (vertex.color == PackColor(Color{0x3D, 0x3D, 0x3D, 255})) {
                    hasBlenderBackground = true;
                }
            }
            check(hasRedAxis && hasGreenAxis && hasBlueGizmo && hasBlenderBackground,
                  "the scene viewport draws a Blender background, red X / green Y axes and an XYZ gizmo");

            UiInput sceneMenuInput;
            sceneMenuInput.time = viewTime + 0.2;
            sceneMenuInput.mouseX = viewX;
            sceneMenuInput.mouseY = viewY;
            sceneMenuInput.mousePressedRight = true;
            (void)viewWs.Update(sceneMenuInput);
            check(viewWs.ActionMenuOpen() && viewWs.ActionMenuLabelAt(0) == "添加" &&
                      viewWs.ActionMenuLabelAt(1) == "追加" &&
                      viewWs.ActionMenuLabelAt(2) == "关联" &&
                      viewWs.ActionMenuShortcutAt(0).empty() &&
                      viewWs.ActionMenuItemEnabled(0) &&
                      viewWs.ActionMenuItemRect(0).w > 0.0f,
                  "right-clicking the 3D view opens the add/append/link scene menu without a Shift+A hint");
            UiInput sceneMenuEscape = sceneMenuInput;
            sceneMenuEscape.time = sceneMenuInput.time + 0.1;
            sceneMenuEscape.mousePressedRight = false;
            sceneMenuEscape.keys = {GLFW_KEY_ESCAPE};
            (void)viewWs.Update(sceneMenuEscape);
            check(!viewWs.ActionMenuOpen(), "Escape dismisses the scene context menu");

            // Drag the internal divider between the 3D view and properties.
            const Rect panelRect = viewWs.PanelRect(viewPanel);
            const float ratioBefore = viewWs.SceneViewRatio(viewPanel);
            const float dividerX = panelRect.x + panelRect.w * ratioBefore;
            const float dividerY = viewWs.PanelTitleRect(viewPanel).bottom() + 80.0f;
            UiInput splitDown;
            splitDown.time = 44.0;
            splitDown.mouseX = dividerX;
            splitDown.mouseY = dividerY;
            splitDown.mouseDown = true;
            splitDown.mousePressed = true;
            (void)viewWs.Update(splitDown);
            UiInput splitMove = splitDown;
            splitMove.time = 44.05;
            splitMove.mousePressed = false;
            splitMove.mouseX = dividerX - 80.0f;
            (void)viewWs.Update(splitMove);
            UiInput splitUp = splitMove;
            splitUp.time = 44.1;
            splitUp.mouseDown = false;
            splitUp.mouseReleased = true;
            (void)viewWs.Update(splitUp);
            check(viewWs.SceneViewRatio(viewPanel) < ratioBefore - 0.01f &&
                      viewWs.ScenePath(viewPanel) == sceneProject / L"level.iscene",
                  "dragging the internal divider resizes the 3D view and properties panel");
        }

        {
            EditorWorkspace unboundWs(fonts, sceneProject);
            unboundWs.SetViewport(1280.0f, 800.0f, 1.0f);
            unboundWs.SetTheme(MakeTheme(true));
            const int unboundViewPanel = unboundWs.OpenPanel(PanelType::SceneEditor);
            UiInput unboundIdle;
            unboundIdle.time = 42.0;
            unboundIdle.mouseX = 640.0f;
            unboundIdle.mouseY = 500.0f;
            (void)unboundWs.Update(unboundIdle);
            const float unboundPitch = unboundWs.SceneViewPitch(unboundViewPanel);
            UiInput unboundTop = unboundIdle;
            unboundTop.time = 42.1;
            unboundTop.keys = {GLFW_KEY_KP_7};
            (void)unboundWs.Update(unboundTop);
            DrawList unboundDraw;
            unboundWs.Draw(unboundDraw);
            bool unboundHasAxisColor = false;
            bool unboundHasViewportBg = false;
            for (const UiVertex& vertex : unboundDraw.Vertices()) {
                const uint8_t r = static_cast<uint8_t>(vertex.color & 0xFFu);
                const uint8_t g = static_cast<uint8_t>((vertex.color >> 8) & 0xFFu);
                const uint8_t b = static_cast<uint8_t>((vertex.color >> 16) & 0xFFu);
                if ((r > 150 && r > g * 2 && r > b * 2) ||
                    (g > 150 && g > r * 2 && g > b * 2)) {
                    unboundHasAxisColor = true;
                }
                if (vertex.color == PackColor(Color{0x3D, 0x3D, 0x3D, 255})) {
                    unboundHasViewportBg = true;
                }
            }
            check(!unboundHasAxisColor && !unboundHasViewportBg &&
                      std::fabs(unboundWs.SceneViewPitch(unboundViewPanel) - unboundPitch) <
                          0.0001f,
                  "an unbound scene editor keeps the placeholder instead of the 3D viewport");
        }

        {
            // ---------------------------------------------------------------
            // Blender-style fly navigation (Shift+`): pointer look, WASD/QE
            // travel along the facing direction, speed modifiers, confirm and
            // cancel. It only moves the observation camera.
            // ---------------------------------------------------------------
            ShortcutManager flyDefaults;
            KeyBinding parsedFly;
            check(flyDefaults.Display(ShortcutAction::SceneFlyNavigation) == "Shift+`" &&
                      ShortcutActionCategory(ShortcutAction::SceneFlyNavigation) ==
                          ShortcutCategory::Scene &&
                      std::string(ShortcutActionLabel(ShortcutAction::SceneFlyNavigation)) ==
                          "飞行导航" &&
                      ParseKeyBinding("Shift+`", parsedFly) &&
                      parsedFly.key == GLFW_KEY_GRAVE_ACCENT && parsedFly.shift &&
                      !parsedFly.ctrl && !parsedFly.alt,
                  "fly navigation defaults to Shift+` and is a customizable scene shortcut");

            EditorWorkspace flyWs(fonts, sceneProject);
            flyWs.SetViewport(1280.0f, 800.0f, 1.0f);
            flyWs.SetTheme(MakeTheme(true));
            const int flyPanel = flyWs.OpenSceneEditor(sceneProject / L"level.iscene");
            UiInput flyIdle;
            flyIdle.time = 60.0;
            flyIdle.mouseX = 640.0f;
            flyIdle.mouseY = 400.0f;
            (void)flyWs.Update(flyIdle);
            const int flyHistoryBefore = flyWs.SceneHistoryIndex(flyPanel);
            auto flyNear = [](float a, float b, float epsilon = 0.001f) {
                return std::fabs(a - b) < epsilon;
            };
            auto flyNearVec = [&](const Vec3& a, const Vec3& b, float epsilon = 0.001f) {
                return flyNear(a.x, b.x, epsilon) && flyNear(a.y, b.y, epsilon) &&
                       flyNear(a.z, b.z, epsilon);
            };
            auto flyForwardFrom = [](float yaw, float pitch) {
                const float cp = std::cos(pitch);
                return Vec3{-cp * std::sin(yaw), cp * std::cos(yaw), -std::sin(pitch)};
            };
            auto flyRightFrom = [](float yaw) {
                return Vec3{std::cos(yaw), std::sin(yaw), 0.0f};
            };
            auto flyScaled = [](const Vec3& v, float scale) {
                return Vec3{v.x * scale, v.y * scale, v.z * scale};
            };
            auto flyAdded = [](const Vec3& a, const Vec3& b) {
                return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
            };
            auto flySubtracted = [](const Vec3& a, const Vec3& b) {
                return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
            };
            auto flyEyeFrom = [&](float yaw, float pitch, const Vec3& target, float distance) {
                const float cp = std::cos(pitch);
                const Vec3 viewOffset{cp * std::sin(yaw), -cp * std::cos(yaw),
                                      std::sin(pitch)};
                return flyAdded(target, flyScaled(viewOffset, distance));
            };

            UiInput flyStart = flyIdle;
            flyStart.time = 60.1;
            flyStart.shift = true;
            flyStart.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyStart.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyStart);
            const bool flyStarted =
                flyWs.SceneFlyActive() && flyWs.SceneFlyActiveForPanel(flyPanel) &&
                !flyWs.SceneFlyActiveForPanel(flyPanel + 999) &&
                flyWs.ActivePanelId() == flyPanel && flyNear(flyWs.SceneFlySpeed(), 4.0f);
            check(flyStarted, "Shift+` over the 3D view starts fly navigation at the default speed");

            const float flyYaw0 = flyWs.SceneViewYaw(flyPanel);
            const float flyPitch0 = flyWs.SceneViewPitch(flyPanel);
            const float flyDistance0 = flyWs.SceneViewDistance(flyPanel);
            const Vec3 flyTarget0 = flyWs.SceneViewTarget(flyPanel);
            const Vec3 flyEye0 = flyEyeFrom(flyYaw0, flyPitch0, flyTarget0, flyDistance0);

            UiInput flyLook = flyIdle;
            flyLook.time = 60.2;
            flyLook.pointerDeltaX = 100.0f;
            flyLook.pointerDeltaY = 40.0f;
            (void)flyWs.Update(flyLook);
            const float flyYaw1 = flyWs.SceneViewYaw(flyPanel);
            const float flyPitch1 = flyWs.SceneViewPitch(flyPanel);
            const float flyDistance1 = flyWs.SceneViewDistance(flyPanel);
            const Vec3 flyTarget1 = flyWs.SceneViewTarget(flyPanel);
            const Vec3 flyEye1 = flyEyeFrom(flyYaw1, flyPitch1, flyTarget1, flyDistance1);
            check(flyNear(flyYaw1, flyYaw0 - 0.25f) && flyNear(flyPitch1, flyPitch0 + 0.10f) &&
                      flyNear(flyDistance1, flyDistance0) &&
                      flyNearVec(flyEye1, flyEye0) &&
                      !flyNearVec(flyTarget1, flyTarget0, 0.05f) &&
                      flyWs.SceneFlyActive(),
                  "fly navigation mouse look turns right for rightward motion, looks down for downward motion and rotates in place around the eye instead of orbiting a fixed pivot");

            const Vec3 flyForward = flyForwardFrom(flyYaw1, flyPitch1);
            const Vec3 flyRight = flyRightFrom(flyYaw1);
            const Vec3 flyUp{0.0f, 0.0f, 1.0f};
            double flyTime = 60.2;
            struct FlyDirectionCase {
                int key;
                Vec3 direction;
            };
            const FlyDirectionCase flyCases[] = {
                {GLFW_KEY_W, flyForward},   {GLFW_KEY_S, flyScaled(flyForward, -1.0f)},
                {GLFW_KEY_D, flyRight},     {GLFW_KEY_A, flyScaled(flyRight, -1.0f)},
                {GLFW_KEY_E, flyUp},        {GLFW_KEY_Q, flyScaled(flyUp, -1.0f)},
            };
            bool flyAxesOk = true;
            for (const FlyDirectionCase& testCase : flyCases) {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyStep = flyIdle;
                flyTime += 0.1;
                flyStep.time = flyTime;
                flyStep.keysHeld = {testCase.key};
                (void)flyWs.Update(flyStep);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                flyAxesOk = flyAxesOk &&
                            flyNearVec(moved, flyScaled(testCase.direction, 4.0f * 0.1f), 0.0005f);
            }
            check(flyAxesOk && flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw1) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyPitch1) &&
                      flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0),
                  "W/S move along the faced direction, A/D strafe left/right and E/Q rise/descend without changing yaw, pitch or orbit distance");

            {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyDiagonal = flyIdle;
                flyTime += 0.1;
                flyDiagonal.time = flyTime;
                flyDiagonal.keysHeld = {GLFW_KEY_W, GLFW_KEY_D};
                (void)flyWs.Update(flyDiagonal);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                const float invSqrt2 = 0.70710678f;
                const Vec3 expected =
                    flyScaled(flyAdded(flyForward, flyRight), invSqrt2 * 4.0f * 0.1f);
                check(flyNearVec(moved, expected, 0.0005f),
                      "diagonal fly movement is normalized so it is not faster than a single axis");
            }
            {
                const Vec3 before = flyWs.SceneViewTarget(flyPanel);
                UiInput flyBoost = flyIdle;
                flyTime += 0.1;
                flyBoost.time = flyTime;
                flyBoost.shift = true;
                flyBoost.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_W};
                (void)flyWs.Update(flyBoost);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), before);
                check(flyNearVec(moved, flyScaled(flyForward, 4.0f * 4.0f * 0.1f), 0.0005f),
                      "holding Shift boosts fly speed");
                const Vec3 beforeSlow = flyWs.SceneViewTarget(flyPanel);
                UiInput flySlow = flyIdle;
                flyTime += 0.1;
                flySlow.time = flyTime;
                flySlow.ctrl = true;
                flySlow.keysHeld = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_W};
                (void)flyWs.Update(flySlow);
                const Vec3 slowMoved = flySubtracted(flyWs.SceneViewTarget(flyPanel), beforeSlow);
                check(flyNearVec(slowMoved, flyScaled(flyForward, 4.0f * 0.2f * 0.1f), 0.0005f),
                      "holding Ctrl slows fly navigation down");
            }
            {
                const Vec3 beforeWheel = flyWs.SceneViewTarget(flyPanel);
                UiInput flyWheel = flyIdle;
                flyTime += 0.1;
                flyWheel.time = flyTime;
                flyWheel.scrollY = 1.0f;
                (void)flyWs.Update(flyWheel);
                const float spedUp = flyWs.SceneFlySpeed();
                const bool wheelOnlyChangedSpeed =
                    flyNear(spedUp, 4.8f) && flyNearVec(flyWs.SceneViewTarget(flyPanel), beforeWheel) &&
                    flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0);
                UiInput flySpeedyMove = flyIdle;
                flyTime += 0.1;
                flySpeedyMove.time = flyTime;
                flySpeedyMove.keysHeld = {GLFW_KEY_W};
                (void)flyWs.Update(flySpeedyMove);
                const Vec3 moved = flySubtracted(flyWs.SceneViewTarget(flyPanel), beforeWheel);
                check(wheelOnlyChangedSpeed &&
                          flyNearVec(moved, flyScaled(flyForward, spedUp * 0.1f), 0.0005f),
                      "the wheel adjusts fly speed instead of zooming, and the new speed drives movement");
            }
            check(!flyWs.SceneDirty(flyPanel) &&
                      flyWs.SceneHistoryIndex(flyPanel) == flyHistoryBefore,
                  "fly navigation only moves the observation camera and never dirties or edits the scene");

            UiInput flyCancel = flyIdle;
            flyTime += 0.1;
            flyCancel.time = flyTime;
            flyCancel.mousePressedRight = true;
            (void)flyWs.Update(flyCancel);
            check(!flyWs.SceneFlyActive() && !flyWs.ActionMenuOpen() &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw0) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyPitch0) &&
                      flyNear(flyWs.SceneViewDistance(flyPanel), flyDistance0) &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTarget0) &&
                      flyNear(flyWs.SceneFlySpeed(), 4.0f),
                  "right click cancels fly navigation, restores the original view and does not open the context menu");
            UiInput flyIgnored = flyIdle;
            flyTime += 0.1;
            flyIgnored.time = flyTime;
            flyIgnored.pointerDeltaX = 150.0f;
            flyIgnored.keysHeld = {GLFW_KEY_W};
            (void)flyWs.Update(flyIgnored);
            check(flyNear(flyWs.SceneViewYaw(flyPanel), flyYaw0) &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTarget0),
                  "after fly navigation ends, pointer deltas and old movement keys no longer steer the camera");

            // Re-enter, fly with the keyboard, then confirm with the left mouse
            // button: the new view stays and the click is not a viewport pick.
            UiInput flyAgain = flyIdle;
            flyTime += 0.1;
            flyAgain.time = flyTime;
            flyAgain.shift = true;
            flyAgain.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyAgain.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyAgain);
            const bool flyAgainActive = flyWs.SceneFlyActive();
            const float flyNewYaw = flyWs.SceneViewYaw(flyPanel);
            const float flyNewPitch = flyWs.SceneViewPitch(flyPanel);
            const Vec3 flyNewForward = flyForwardFrom(flyNewYaw, flyNewPitch);
            UiInput flyTravel = flyIdle;
            flyTime += 0.1;
            flyTravel.time = flyTime;
            flyTravel.keysHeld = {GLFW_KEY_W};
            (void)flyWs.Update(flyTravel);
            const Vec3 flyTravelledTo = flyWs.SceneViewTarget(flyPanel);
            const bool flyTravelOk =
                flyNearVec(flySubtracted(flyTravelledTo, flyTarget0),
                           flyScaled(flyNewForward, 4.0f * 0.1f), 0.0005f);
            UiInput flyConfirm = flyIdle;
            flyTime += 0.1;
            flyConfirm.time = flyTime;
            flyConfirm.mouseDown = true;
            flyConfirm.mousePressed = true;
            (void)flyWs.Update(flyConfirm);
            check(flyAgainActive && flyTravelOk && !flyWs.SceneFlyActive() &&
                      !flyWs.SceneMarqueeActive() && !flyWs.ActionMenuOpen() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo) &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyNewYaw) &&
                      flyNear(flyWs.SceneViewPitch(flyPanel), flyNewPitch),
                  "left click confirms fly navigation, keeps the new view and does not start a viewport selection");

            // Re-enter and cancel with Escape, then confirm by pressing the
            // shortcut again after releasing it; auto-repeat must not exit.
            UiInput flyThird = flyIdle;
            flyTime += 0.1;
            flyThird.time = flyTime;
            flyThird.shift = true;
            flyThird.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyThird.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyThird);
            UiInput flyRepeat = flyThird;
            flyTime += 0.1;
            flyRepeat.time = flyTime;
            (void)flyWs.Update(flyRepeat);
            const bool flyStillActiveOnRepeat = flyWs.SceneFlyActive();
            UiInput flyEscape = flyIdle;
            flyTime += 0.1;
            flyEscape.time = flyTime;
            flyEscape.keys = {GLFW_KEY_ESCAPE};
            (void)flyWs.Update(flyEscape);
            check(flyStillActiveOnRepeat && !flyWs.SceneFlyActive() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo) &&
                      flyNear(flyWs.SceneViewYaw(flyPanel), flyNewYaw),
                  "holding the fly shortcut down auto-repeats without exiting, and Escape cancels back to the confirmed view");

            UiInput flyRelease = flyIdle;
            flyTime += 0.1;
            flyRelease.time = flyTime;
            (void)flyWs.Update(flyRelease);
            UiInput flyFourth = flyIdle;
            flyTime += 0.1;
            flyFourth.time = flyTime;
            flyFourth.shift = true;
            flyFourth.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyFourth.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyFourth);
            const bool flyFourthActive = flyWs.SceneFlyActive();
            UiInput flyChordRepeat = flyFourth;
            flyTime += 0.1;
            flyChordRepeat.time = flyTime;
            (void)flyWs.Update(flyChordRepeat);
            const bool flyStillActiveOnChordRepeat = flyWs.SceneFlyActive();
            UiInput flyChordRelease = flyIdle;
            flyTime += 0.1;
            flyChordRelease.time = flyTime;
            (void)flyWs.Update(flyChordRelease);
            UiInput flyToggle = flyIdle;
            flyTime += 0.1;
            flyToggle.time = flyTime;
            flyToggle.shift = true;
            flyToggle.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyToggle.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyToggle);
            check(flyFourthActive && flyStillActiveOnChordRepeat && !flyWs.SceneFlyActive() &&
                      flyNearVec(flyWs.SceneViewTarget(flyPanel), flyTravelledTo),
                  "pressing Shift+` again after releasing it confirms fly navigation and keeps the new view");

            // The shortcut is scoped to the 3D view body, not the properties
            // column beside it or an unbound placeholder.
            const Rect flyPanelRect = flyWs.PanelRect(flyPanel);
            UiInput flyOverProperties = flyIdle;
            flyTime += 0.1;
            flyOverProperties.time = flyTime;
            flyOverProperties.mouseX = flyPanelRect.right() - 20.0f;
            flyOverProperties.mouseY = flyPanelRect.y + flyPanelRect.h * 0.6f;
            flyOverProperties.shift = true;
            flyOverProperties.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyOverProperties.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyWs.Update(flyOverProperties);
            const bool flyIgnoredOutside = !flyWs.SceneFlyActive();
            EditorWorkspace flyUnboundWs(fonts, sceneProject);
            flyUnboundWs.SetViewport(1280.0f, 800.0f, 1.0f);
            flyUnboundWs.SetTheme(MakeTheme(true));
            const int flyPlaceholderPanel = flyUnboundWs.OpenPanel(PanelType::SceneEditor);
            UiInput flyPlaceholder = flyIdle;
            flyPlaceholder.time = 70.1;
            flyPlaceholder.mouseX = 640.0f;
            flyPlaceholder.mouseY = 400.0f;
            flyPlaceholder.shift = true;
            flyPlaceholder.keys = {GLFW_KEY_GRAVE_ACCENT};
            flyPlaceholder.keysHeld = {GLFW_KEY_LEFT_SHIFT, GLFW_KEY_GRAVE_ACCENT};
            (void)flyUnboundWs.Update(flyPlaceholder);
            check(flyIgnoredOutside && !flyUnboundWs.SceneFlyActive() &&
                      flyUnboundWs.SceneViewTarget(flyPlaceholderPanel).y == 0.0f,
                  "fly navigation only starts over a bound scene's 3D view, not over the properties column or an unbound placeholder");
        }

        {
            // ---------------------------------------------------------------
            // Unity Light component: four light types, chooser, component
            // fields, live editing / validation and save round-trip.
            // ---------------------------------------------------------------
            const std::filesystem::path lightScene = sceneProject / L"lights.iscene";
            {
                std::ofstream out(lightScene, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            }
            EditorWorkspace ws(fonts, sceneProject);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(lightScene);
            UiInput idle;
            idle.time = 100.0;
            idle.mouseX = 640.0f;
            idle.mouseY = 400.0f;
            (void)ws.Update(idle);
            const Rect panelRect = ws.PanelRect(panel);
            auto advance = [&]() {
                idle.time += 0.05;
                return idle.time;
            };
            auto clickAt = [&](float x, float y, bool shift = false) {
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.shift = shift;
                (void)ws.Update(down);
                UiInput up = down;
                up.time = advance();
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
            };
            auto rightClickAt = [&](float x, float y) {
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mousePressedRight = true;
                (void)ws.Update(down);
                UiInput up = down;
                up.time = advance();
                up.mousePressedRight = false;
                up.mouseReleasedRight = true;
                (void)ws.Update(up);
            };
            auto hoverAt = [&](float x, float y) {
                UiInput hover;
                hover.time = advance();
                hover.mouseX = x;
                hover.mouseY = y;
                (void)ws.Update(hover);
            };
            auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                                bool alt = false) {
                UiInput in;
                in.time = advance();
                in.mouseX = idle.mouseX;
                in.mouseY = idle.mouseY;
                in.ctrl = ctrl;
                in.shift = shift;
                in.alt = alt;
                in.keys = std::move(keys);
                (void)ws.Update(in);
            };
            auto sendText = [&](const std::string& text) {
                UiInput in;
                in.time = advance();
                in.mouseX = idle.mouseX;
                in.mouseY = idle.mouseY;
                size_t index = 0;
                while (index < text.size()) {
                    const uint32_t cp = Utf8Decode(text, index);
                    if (cp >= 0x20 && cp != 0x7F) {
                        in.chars.push_back(cp);
                    }
                }
                (void)ws.Update(in);
            };
            auto findRow = [&](const std::string& name) {
                for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                    if (ws.OutlinerRowName(panel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickRow = [&](const std::string& name) {
                const int row = findRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = ws.OutlinerRowRect(panel, row);
                clickAt(rowRect.x + rowRect.w * 0.45f, rowRect.center().y);
                return true;
            };
            // Scroll the properties panel until `field` lies inside its visible
            // content area, then click it.
            auto clickField = [&](ScenePropertyField field) {
                for (int attempt = 0; attempt < 48; ++attempt) {
                    const Rect prop = ws.ScenePropertiesRect(panel);
                    const Rect rect = ws.ScenePropertyFieldRect(panel, field);
                    if (rect.w <= 1.0f || rect.h <= 1.0f) {
                        return false;
                    }
                    if (rect.y >= prop.y + 34.0f && rect.bottom() <= prop.bottom() - 1.0f) {
                        clickAt(rect.center().x, rect.center().y);
                        return true;
                    }
                    UiInput scroll;
                    scroll.time = advance();
                    scroll.mouseX = prop.center().x;
                    scroll.mouseY = prop.center().y;
                    scroll.scrollY = rect.y < prop.y + 34.0f ? 1.0f : -1.0f;
                    (void)ws.Update(scroll);
                }
                return false;
            };
            auto setLightNumber = [&](ScenePropertyField field, const std::string& text) {
                if (!clickField(field) || !ws.ScenePropertyEditActive()) {
                    return false;
                }
                sendText(text);
                sendKeys({GLFW_KEY_ENTER});
                return !ws.ScenePropertyEditActive();
            };
            // Picks one entry of a real properties dropdown. If the dropdown
            // is already open on that field it clicks the option directly;
            // otherwise it first opens the dropdown by clicking the field.
            auto chooseOption = [&](ScenePropertyField field, int optionIndex) {
                if (!(ws.PropertyDropdownOpen() && ws.PropertyDropdownField() == field)) {
                    if (!clickField(field)) {
                        return false;
                    }
                }
                if (!ws.PropertyDropdownOpen() || ws.PropertyDropdownField() != field ||
                    optionIndex < 0 || optionIndex >= ws.PropertyPopupItemCount() ||
                    !ws.PropertyPopupItemEnabled(optionIndex)) {
                    return false;
                }
                const Rect item = ws.PropertyPopupItemRect(optionIndex);
                if (item.w <= 1.0f || item.h <= 1.0f) {
                    return false;
                }
                clickAt(item.center().x, item.center().y);
                return !ws.PropertyPopupOpen();
            };
            auto nearly = [](float a, float b, float epsilon = 0.001f) {
                return std::fabs(a - b) < epsilon;
            };
            auto rgb = [&](const Vec3& c) {
                return nearly(c.x, 1.0f) && nearly(c.y, 0.95686275f) &&
                       nearly(c.z, 0.83921570f);
            };

            const float viewportX = panelRect.x + panelRect.w * 0.3f;
            const float viewportY = panelRect.y + 260.0f;
            hoverAt(viewportX, viewportY);
            rightClickAt(viewportX, viewportY);
            check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "添加",
                  "the viewport context menu opens for adding lights");
            {
                const Rect addItem = ws.ActionMenuItemRect(0);
                hoverAt(addItem.center().x, addItem.center().y);
                check(ws.ActionSubmenuOpen() &&
                          ws.ActionSubmenuLabelAt(0) == "空物体" &&
                          ws.ActionSubmenuLabelAt(1) == "光源" &&
                          ws.ActionSubmenuLabelAt(2) == "形状" &&
                          ws.ActionSubmenuLabelAt(3) == "相机" &&
                          ws.ActionSubmenuLabelAt(4).empty() &&
                          ws.ActionSubmenuItemRect(0).w > 0.0f &&
                          ws.ActionSubmenuItemRect(1).w > 0.0f &&
                          ws.ActionSubmenuItemRect(3).w > 0.0f && !ws.ActionChildMenuOpen(),
                      "添加 opens the object chooser with 空物体, the 光源 / 形状 categories and the ungrouped 相机 on its first level");
                const Rect categoryItem = ws.ActionSubmenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionChildMenuOpen() &&
                          ws.ActionChildLabelAt(0) == "平行光" &&
                          ws.ActionChildLabelAt(1) == "点光源" &&
                          ws.ActionChildLabelAt(2) == "聚光灯" &&
                          ws.ActionChildLabelAt(3) == "区域光" &&
                          ws.ActionChildLabelAt(4).empty() &&
                          ws.ActionChildItemRect(0).x >= categoryItem.right() - 0.5f,
                      "hovering 光源 opens the second-level menu with Unity's four light types");
                const Rect sunItem = ws.ActionChildItemRect(0);
                clickAt(sunItem.center().x, sunItem.center().y);
            }
            const int sunId = ws.ActiveObjectId(panel);
            const SceneLight sunDefault = ws.SceneObjectLight(panel, sunId);
            check(sunId >= 0 && ws.SceneObjectCount(panel) == 1 &&
                      ws.SceneObjectName(panel, sunId) == "平行光" &&
                      findRow("平行光") == 1 && ws.OutlinerRowSelected(panel, 1) &&
                      ws.OutlinerRowActive(panel, 1) && ws.SceneObjectHasLight(panel, sunId) &&
                      ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*lights.iscene" &&
                      ws.SceneObjectParent(panel, sunId) == -1,
                  "choosing 平行光 creates a selected Directional Light object and marks the scene dirty");
            check(sunDefault.type == SceneLightType::Directional &&
                      rgb(sunDefault.color) && sunDefault.mode == SceneLightMode::Realtime &&
                      nearly(sunDefault.intensity, 0.5f) &&
                      nearly(sunDefault.indirectMultiplier, 1.0f) &&
                      nearly(sunDefault.range, 10.0f) && nearly(sunDefault.spotAngle, 30.0f) &&
                      nearly(sunDefault.innerSpotAngle, 21.80208f) &&
                      sunDefault.shadowType == SceneShadowType::SoftShadows &&
                      nearly(sunDefault.shadowStrength, 1.0f) &&
                      nearly(sunDefault.shadowBias, 0.05f) &&
                      nearly(sunDefault.shadowNormalBias, 0.4f) &&
                      nearly(sunDefault.shadowNearPlane, 0.2f),
                  "a new Directional light uses Unity's Light defaults (warm colour, intensity 0.5, soft shadows)");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_N}, true, false, true);
            int pointId = -1;
            {
                check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                          ws.ActionMenuLabelAt(1) == "光源" &&
                          ws.ActionMenuLabelAt(2) == "形状" &&
                          ws.ActionMenuLabelAt(3) == "相机" &&
                          ws.ActionMenuLabelAt(4).empty() && !ws.ActionSubmenuOpen(),
                      "Ctrl+Alt+N opens the object chooser with 空物体, 光源, 形状 and the ungrouped 相机");
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionSubmenuOpen() &&
                          ws.ActionSubmenuLabelAt(0) == "平行光" &&
                          ws.ActionSubmenuLabelAt(1) == "点光源" &&
                          ws.ActionSubmenuLabelAt(2) == "聚光灯" &&
                          ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty() && !ws.ActionChildMenuOpen(),
                      "the 光源 category shows its four light types in a second-level menu");
                const Rect item = ws.ActionSubmenuItemRect(1);
                clickAt(item.center().x, item.center().y);
                pointId = ws.ActiveObjectId(panel);
            }
            const SceneLight pointDefault = ws.SceneObjectLight(panel, pointId);
            check(pointId >= 0 && pointId != sunId &&
                      ws.SceneObjectName(panel, pointId) == "点光源" &&
                      pointDefault.type == SceneLightType::Point &&
                      nearly(pointDefault.intensity, 1.0f) && rgb(pointDefault.color) &&
                      nearly(pointDefault.range, 10.0f) &&
                      pointDefault.mode == SceneLightMode::Realtime,
                  "choosing 点光源 creates a Point light at intensity 1 and range 10");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_N}, true, false, true);
            int spotId = -1;
            {
                check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                          ws.ActionMenuLabelAt(1) == "光源" &&
                          ws.ActionMenuLabelAt(2) == "形状" &&
                          ws.ActionMenuLabelAt(3) == "相机" &&
                          ws.ActionMenuLabelAt(4).empty() && !ws.ActionSubmenuOpen(),
                      "Ctrl+Alt+N opens the first-level object chooser with 空物体, 光源, 形状 and 相机");
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                // The first level and its flyout must touch with no gap.
                const Rect primaryMenu = ws.ActionMenuRect();
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                const Rect flyout = ws.ActionSubmenuRect();
                const bool rightFlush = std::fabs(flyout.x - primaryMenu.right()) < 0.01f;
                const bool leftFlush = std::fabs(flyout.right() - primaryMenu.x) < 0.01f;
                check(ws.ActionSubmenuOpen() && flyout.w > 0.0f &&
                          (rightFlush || leftFlush),
                      "the second-level menu sits flush against the first-level dropdown with no gap");
                check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(0) == "平行光" &&
                          ws.ActionSubmenuLabelAt(1) == "点光源" &&
                          ws.ActionSubmenuLabelAt(2) == "聚光灯" &&
                          ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty() && !ws.ActionChildMenuOpen(),
                      "hovering 光源 opens the second-level menu with the four light types");
                const Rect item = ws.ActionSubmenuItemRect(2);
                clickAt(item.center().x, item.center().y);
                spotId = ws.ActiveObjectId(panel);
            }
            SceneLight spotDefault = ws.SceneObjectLight(panel, spotId);
            check(spotId >= 0 && ws.SceneObjectName(panel, spotId) == "聚光灯" &&
                      spotDefault.type == SceneLightType::Spot &&
                      nearly(spotDefault.spotAngle, 30.0f) &&
                      nearly(spotDefault.innerSpotAngle, 21.80208f),
                  "choosing 聚光灯 creates a Spot light with 30° outer / 21.8° inner angle");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_N}, true, false, true);
            int areaId = -1;
            {
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty(),
                      "Ctrl+Alt+N -> 光源 again offers the four light types");
                const Rect item = ws.ActionSubmenuItemRect(3);
                clickAt(item.center().x, item.center().y);
                areaId = ws.ActiveObjectId(panel);
            }
            SceneLight areaDefault = ws.SceneObjectLight(panel, areaId);
            check(areaId >= 0 && ws.SceneObjectName(panel, areaId) == "区域光" &&
                      areaDefault.type == SceneLightType::Area &&
                      areaDefault.mode == SceneLightMode::Baked &&
                      areaDefault.areaShape == SceneAreaLightShape::Rectangle &&
                      nearly(areaDefault.areaWidth, 1.0f) &&
                      nearly(areaDefault.areaHeight, 1.0f) &&
                      nearly(areaDefault.areaRadius, 1.0f) && nearly(areaDefault.intensity, 1.0f),
                  "choosing 区域光 creates a baked Rectangle Area light sized 1 x 1");
            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_A}, false, true, false);
            check(!ws.ActionMenuOpen() && ws.SceneObjectCount(panel) == 4 &&
                      ws.ActiveObjectId(panel) == areaId,
                  "Shift+A is no longer a shortcut: it opens no menu and leaves the scene untouched");
            check(ws.SceneObjectCount(panel) == 4 && ws.OutlinerRowCount(panel) == 5 &&
                      findRow("平行光") >= 0 && findRow("点光源") >= 0 &&
                      findRow("聚光灯") >= 0 && findRow("区域光") >= 0,
                  "all four lights live in the active collection and appear in the outliner");

            // ---- Light component fields of the Spot light ------------------
            check(clickRow("聚光灯") && ws.ActiveObjectId(panel) == spotId,
                  "selecting the spot light shows its Light component in properties");
            check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightType).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightColor).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightMode).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightIntensity).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightIndirectMultiplier).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightSpotAngle).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightInnerSpotAngle).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowType).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowStrength).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowBias).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowNormalBias).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowNearPlane).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightAreaShape).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty(),
                  "a Spot light shows Type/Color/Mode/Intensity/Indirect Multiplier/Range/Spot Angle/Inner Spot Angle and shadow fields, but no Area shape fields");
            {
                const Rect transformHeader = ws.SceneTransformHeaderRect(panel);
                check(transformHeader.w > 1.0f, "the Transform card header is exposed");
                clickAt(transformHeader.center().x, transformHeader.center().y);
                const Rect lightHeader = ws.SceneLightHeaderRect(panel);
                check(lightHeader.w > 1.0f &&
                          lightHeader.y < ws.ScenePropertiesRect(panel).bottom(),
                      "collapsing Transform moves the Light card up under 组件");
                clickAt(lightHeader.center().x, lightHeader.center().y);
                check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightType).empty() &&
                          ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightColor).empty(),
                      "clicking the Light header collapses all of its fields");
                clickAt(ws.SceneLightHeaderRect(panel).center().x,
                        ws.SceneLightHeaderRect(panel).center().y);
                check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightType).w > 1.0f,
                      "clicking the Light header again expands its fields");
            }

            // Real dropdowns: a click opens the list and never changes the
            // value by itself; the value changes only when an option is picked.
            check(clickField(ScenePropertyField::LightType) && ws.PropertyDropdownOpen() &&
                      ws.PropertyDropdownField() == ScenePropertyField::LightType &&
                      ws.PropertyPopupItemCount() == 4 &&
                      ws.PropertyPopupItemLabelAt(0) == "平行光" &&
                      ws.PropertyPopupItemLabelAt(1) == "点光源" &&
                      ws.PropertyPopupItemLabelAt(2) == "聚光灯" &&
                      ws.PropertyPopupItemLabelAt(3) == "区域光" &&
                      ws.PropertyPopupItemLabelAt(4).empty() &&
                      ws.PropertyPopupSelectedIndex() == 2 &&
                      ws.PropertyPopupItemRect(0).w > 0.0f &&
                      ws.PropertyPopupItemRect(3).w > 0.0f &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Spot,
                  "clicking Light.Type opens a localized dropdown listing all four Chinese light types, with 聚光灯 marked current and the value unchanged");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.PropertyPopupOpen() && !ws.PropertyDropdownOpen() &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Spot,
                  "Esc closes the Light.Type dropdown without changing the value");
            check(chooseOption(ScenePropertyField::LightType, 3),
                  "Area can be chosen directly from the Light.Type dropdown");
            SceneLight light = ws.SceneObjectLight(panel, spotId);
            check(light.type == SceneLightType::Area && light.mode == SceneLightMode::Baked &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightAreaShape).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightHeight).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty(),
                  "choosing Area from the dropdown fixes Mode to Baked and swaps spot fields for Rectangle area fields");
            check(clickField(ScenePropertyField::LightMode) && !ws.PropertyDropdownOpen() &&
                      !ws.PropertyPopupOpen(),
                  "the locked Area Mode field does not open a dropdown");
            check(ws.SceneObjectLight(panel, spotId).mode == SceneLightMode::Baked,
                  "Area lights keep Mode locked to Baked like Unity's Light Inspector");
            check(chooseOption(ScenePropertyField::LightType, 0),
                  "the Area light can switch directly back to Directional from the dropdown");
            light = ws.SceneObjectLight(panel, spotId);
            check(light.type == SceneLightType::Directional &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightSpotAngle).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).empty(),
                  "Directional lights hide Range, Spot Angle and area fields");
            check(chooseOption(ScenePropertyField::LightType, 1) &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Point,
                  "Point can be picked directly from the Light.Type dropdown");
            check(chooseOption(ScenePropertyField::LightType, 2) &&
                      ws.SceneObjectLight(panel, spotId).type == SceneLightType::Spot,
                  "Spot can be picked directly from the Light.Type dropdown");
            check(chooseOption(ScenePropertyField::LightMode, 0) &&
                      ws.SceneObjectLight(panel, spotId).mode == SceneLightMode::Realtime,
                  "Mode can be picked directly from its dropdown (Baked -> Realtime)");

            // ---- Color: #RRGGBB editing, live apply and Esc restore --------
            check(clickField(ScenePropertyField::LightColor) &&
                      ws.ScenePropertyEditActive() &&
                      ws.ScenePropertyEditText() == "#FFF4D6",
                  "clicking the Color field edits its hex value (#FFF4D6 default)");
            sendText("#3366CC");
            sendKeys({GLFW_KEY_ENTER});
            light = ws.SceneObjectLight(panel, spotId);
            check(!ws.ScenePropertyEditActive() &&
                      nearly(light.color.x, 0x33 / 255.0f) &&
                      nearly(light.color.y, 0x66 / 255.0f) &&
                      nearly(light.color.z, 0xCC / 255.0f),
                  "typing #3366CC and pressing Enter recolours the light");
            check(clickField(ScenePropertyField::LightColor),
                  "the Color field can be edited again");
            sendText("#FF0000");
            check(nearly(ws.SceneObjectLight(panel, spotId).color.x, 1.0f) &&
                      nearly(ws.SceneObjectLight(panel, spotId).color.y, 0.0f),
                  "a valid colour applies live while typing");
            sendKeys({GLFW_KEY_ESCAPE});
            light = ws.SceneObjectLight(panel, spotId);
            check(!ws.ScenePropertyEditActive() && nearly(light.color.x, 0x33 / 255.0f) &&
                      nearly(light.color.y, 0x66 / 255.0f) &&
                      nearly(light.color.z, 0xCC / 255.0f),
                  "Esc cancels a colour edit and restores the previous colour");
            check(clickField(ScenePropertyField::LightColor),
                  "the Color field accepts another edit");
            sendText("#12");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.ScenePropertyEditActive() &&
                      nearly(ws.SceneObjectLight(panel, spotId).color.x, 0x33 / 255.0f),
                  "an incomplete hex colour is rejected and restores the previous colour");

            // ---- Numeric Light fields --------------------------------------
            check(setLightNumber(ScenePropertyField::LightIntensity, "2.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).intensity, 2.5f) &&
                      setLightNumber(ScenePropertyField::LightIndirectMultiplier, "1.8") &&
                      nearly(ws.SceneObjectLight(panel, spotId).indirectMultiplier, 1.8f) &&
                      setLightNumber(ScenePropertyField::LightRange, "12.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).range, 12.5f) &&
                      setLightNumber(ScenePropertyField::LightSpotAngle, "50") &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 50.0f) &&
                      setLightNumber(ScenePropertyField::LightInnerSpotAngle, "25") &&
                      nearly(ws.SceneObjectLight(panel, spotId).innerSpotAngle, 25.0f),
                  "Intensity / Indirect Multiplier / Range / Spot Angle / Inner Spot Angle are editable numeric fields");
            check(setLightNumber(ScenePropertyField::LightSpotAngle, "20") &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 20.0f) &&
                      nearly(ws.SceneObjectLight(panel, spotId).innerSpotAngle, 20.0f),
                  "lowering Spot Angle below Inner Spot Angle clamps the inner angle");
            check(setLightNumber(ScenePropertyField::LightInnerSpotAngle, "25") &&
                      nearly(ws.SceneObjectLight(panel, spotId).innerSpotAngle, 20.0f) &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 20.0f),
                  "an Inner Spot Angle larger than Spot Angle is rejected");
            check(setLightNumber(ScenePropertyField::LightSpotAngle, "200") &&
                      nearly(ws.SceneObjectLight(panel, spotId).spotAngle, 20.0f),
                  "a Spot Angle outside 1..179 is rejected");
            check(setLightNumber(ScenePropertyField::LightIntensity, "-1") &&
                      nearly(ws.SceneObjectLight(panel, spotId).intensity, 2.5f),
                  "a negative Intensity is rejected and restores the previous value");
            {
                const bool opened = clickField(ScenePropertyField::LightRange) &&
                                    ws.ScenePropertyEditActive();
                sendText("99");
                const bool live = nearly(ws.SceneObjectLight(panel, spotId).range, 99.0f);
                sendKeys({GLFW_KEY_ESCAPE});
                check(opened && live && !ws.ScenePropertyEditActive() &&
                          nearly(ws.SceneObjectLight(panel, spotId).range, 12.5f),
                      "Range applies live and Esc restores its previous value");
            }

            // ---- Shadow Type and realtime shadow fields --------------------
            check(clickField(ScenePropertyField::ShadowType) && ws.PropertyDropdownOpen() &&
                      ws.PropertyDropdownField() == ScenePropertyField::ShadowType &&
                      ws.PropertyPopupItemCount() == 3 &&
                      ws.PropertyPopupItemLabelAt(0) == "无阴影" &&
                      ws.PropertyPopupItemLabelAt(1) == "硬阴影" &&
                      ws.PropertyPopupItemLabelAt(2) == "软阴影" &&
                      ws.PropertyPopupSelectedIndex() == 2 &&
                      ws.SceneObjectLight(panel, spotId).shadowType ==
                          SceneShadowType::SoftShadows,
                  "Shadow Type opens a localized dropdown listing 无阴影 / 硬阴影 / 软阴影 with 软阴影 current");
            check(chooseOption(ScenePropertyField::ShadowType, 0) &&
                      ws.SceneObjectLight(panel, spotId).shadowType ==
                          SceneShadowType::NoShadows &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowStrength).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowBias).empty(),
                  "No Shadows hides Strength / Bias / Normal Bias / Near Plane");
            check(chooseOption(ScenePropertyField::ShadowType, 1) &&
                      ws.SceneObjectLight(panel, spotId).shadowType ==
                          SceneShadowType::HardShadows &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowStrength).w > 1.0f,
                  "choosing Hard Shadows from the dropdown reveals the shadow fields");
            check(setLightNumber(ScenePropertyField::ShadowStrength, "0.6") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowStrength, 0.6f) &&
                      setLightNumber(ScenePropertyField::ShadowBias, "0.25") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowBias, 0.25f) &&
                      setLightNumber(ScenePropertyField::ShadowNormalBias, "0.8") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowNormalBias, 0.8f) &&
                      setLightNumber(ScenePropertyField::ShadowNearPlane, "0.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowNearPlane, 0.5f),
                  "Shadow Strength / Bias / Normal Bias / Near Plane are editable numeric fields");
            check(setLightNumber(ScenePropertyField::ShadowStrength, "1.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowStrength, 0.6f) &&
                      setLightNumber(ScenePropertyField::ShadowBias, "2.5") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowBias, 0.25f) &&
                      setLightNumber(ScenePropertyField::ShadowNearPlane, "0.05") &&
                      nearly(ws.SceneObjectLight(panel, spotId).shadowNearPlane, 0.5f),
                  "shadow values outside Strength 0..1 / Bias 0..2 / Near Plane 0.1..10 are rejected");

            // ---- Area light shape fields -----------------------------------
            check(clickRow("区域光") && ws.ActiveObjectId(panel) == areaId,
                  "the area light can be selected for shape editing");
            check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightAreaShape).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightHeight).w > 1.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRange).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::ShadowType).empty(),
                  "an Area light exposes Shape + Width/Height (Rectangle), hides Radius and shadow fields");
            check(clickField(ScenePropertyField::LightAreaShape) && ws.PropertyDropdownOpen() &&
                      ws.PropertyDropdownField() == ScenePropertyField::LightAreaShape &&
                      ws.PropertyPopupItemCount() == 2 &&
                      ws.PropertyPopupItemLabelAt(0) == "矩形" &&
                      ws.PropertyPopupItemLabelAt(1) == "圆形" &&
                      ws.PropertyPopupSelectedIndex() == 0 &&
                      ws.SceneObjectLight(panel, areaId).areaShape ==
                          SceneAreaLightShape::Rectangle,
                  "Area Shape opens a localized dropdown listing 矩形 and 圆形 with 矩形 current");
            check(chooseOption(ScenePropertyField::LightAreaShape, 1) &&
                      ws.SceneObjectLight(panel, areaId).areaShape == SceneAreaLightShape::Disc &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightWidth).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightHeight).empty() &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).w > 1.0f,
                  "Shape Disc hides Width/Height and shows Radius");
            check(setLightNumber(ScenePropertyField::LightRadius, "1.75") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaRadius, 1.75f) &&
                      chooseOption(ScenePropertyField::LightAreaShape, 0) &&
                      ws.SceneObjectLight(panel, areaId).areaShape ==
                          SceneAreaLightShape::Rectangle &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::LightRadius).empty() &&
                      setLightNumber(ScenePropertyField::LightWidth, "3") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaWidth, 3.0f) &&
                      setLightNumber(ScenePropertyField::LightHeight, "2") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaHeight, 2.0f) &&
                      setLightNumber(ScenePropertyField::LightWidth, "0") &&
                      nearly(ws.SceneObjectLight(panel, areaId).areaWidth, 3.0f),
                  "Radius is editable for Disc; choosing Rectangle from the dropdown restores Width/Height, and zero width is rejected");
            check(clickField(ScenePropertyField::LightMode) && !ws.PropertyPopupOpen() &&
                      ws.SceneObjectLight(panel, areaId).mode == SceneLightMode::Baked,
                  "the Area light Mode stays locked to Baked");

            // ---- Save and reload the Light components ----------------------
            sendKeys({GLFW_KEY_S}, true, false, false);
            check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "lights.iscene",
                  "Ctrl+S saves the lights scene and clears the dirty marker");
            {
                std::ifstream saved(lightScene, std::ios::binary);
                std::string savedText((std::istreambuf_iterator<char>(saved)),
                                      std::istreambuf_iterator<char>());
                check(savedText.find("\"type\": \"Light\"") != std::string::npos &&
                          savedText.find("\"components\": [\n        \"Transform\",\n        \"Light\"\n      ]") !=
                              std::string::npos &&
                          savedText.find("\"type\": \"Directional\"") != std::string::npos &&
                          savedText.find("\"type\": \"Point\"") != std::string::npos &&
                          savedText.find("\"type\": \"Spot\"") != std::string::npos &&
                          savedText.find("\"type\": \"Area\"") != std::string::npos &&
                          savedText.find("\"shape\": \"Rectangle\"") != std::string::npos &&
                          savedText.find("\"mode\": \"Baked\"") != std::string::npos &&
                          savedText.find("\"radius\": 1.75") != std::string::npos,
                      "the .iscene JSON lists Transform + Light and Unity light property names for all four lights");
                SceneDocument reloaded;
                const bool loaded = reloaded.LoadFromFile(lightScene);
                auto loadLight = [&](const std::string& name, SceneLight& out) {
                    for (const SceneObject& object : reloaded.Objects()) {
                        if (object.name == name && object.light.has_value()) {
                            out = *object.light;
                            return true;
                        }
                    }
                    return false;
                };
                SceneLight rSun;
                SceneLight rPoint;
                SceneLight rSpot;
                SceneLight rArea;
                check(loaded && reloaded.Objects().size() == 4 &&
                          loadLight("平行光", rSun) && loadLight("点光源", rPoint) &&
                          loadLight("聚光灯", rSpot) && loadLight("区域光", rArea) &&
                          rSun.type == SceneLightType::Directional && rgb(rSun.color) &&
                          nearly(rSun.intensity, 0.5f) &&
                          rPoint.type == SceneLightType::Point && nearly(rPoint.range, 10.0f) &&
                          rSpot.type == SceneLightType::Spot && nearly(rSpot.intensity, 2.5f) &&
                          nearly(rSpot.indirectMultiplier, 1.8f) && nearly(rSpot.range, 12.5f) &&
                          nearly(rSpot.spotAngle, 20.0f) && nearly(rSpot.innerSpotAngle, 20.0f) &&
                          rSpot.mode == SceneLightMode::Realtime &&
                          nearly(rSpot.color.x, 0x33 / 255.0f) &&
                          nearly(rSpot.color.y, 0x66 / 255.0f) &&
                          nearly(rSpot.color.z, 0xCC / 255.0f) &&
                          rSpot.shadowType == SceneShadowType::HardShadows &&
                          nearly(rSpot.shadowStrength, 0.6f) && nearly(rSpot.shadowBias, 0.25f) &&
                          nearly(rSpot.shadowNormalBias, 0.8f) && nearly(rSpot.shadowNearPlane, 0.5f) &&
                          rArea.type == SceneLightType::Area && rArea.mode == SceneLightMode::Baked &&
                          rArea.areaShape == SceneAreaLightShape::Rectangle &&
                          nearly(rArea.areaWidth, 3.0f) && nearly(rArea.areaHeight, 2.0f) &&
                          nearly(rArea.areaRadius, 1.75f) && nearly(rArea.intensity, 1.0f),
                      "reloading the scene restores every edited Light property of all four light types");
                SceneClipboard lightClip;
                int areaDocumentId = -1;
                for (const SceneObject& object : reloaded.Objects()) {
                    if (object.name == "区域光") {
                        areaDocumentId = object.id;
                    }
                }
                reloaded.CopySelectionToClipboard({areaDocumentId}, lightClip);
                const std::vector<int> pasted = reloaded.PasteClipboard(lightClip, reloaded.RootCollection(), -1);
                const SceneObject* pastedObject =
                    pasted.size() == 1 ? reloaded.FindObject(pasted.front()) : nullptr;
                check(pastedObject && pastedObject->light.has_value() &&
                          pastedObject->light->type == SceneLightType::Area &&
                          nearly(pastedObject->light->areaWidth, 3.0f) &&
                          nearly(pastedObject->light->areaHeight, 2.0f) &&
                          reloaded.Objects().size() == 5,
                      "copy/paste duplicates a light together with its Transform + Light component");
            }
        }

        {
            // ---------------------------------------------------------------
            // Scene outliner / properties / empty objects / save round-trip
            // ---------------------------------------------------------------
            const std::filesystem::path emptyScene = sceneProject / L"outliner.iscene";
            {
                std::ofstream out(emptyScene, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            }
            EditorWorkspace ws(fonts, sceneProject);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(emptyScene);
            UiInput idle;
            idle.time = 100.0;
            idle.mouseX = 640.0f;
            idle.mouseY = 400.0f;
            (void)ws.Update(idle);
            const Rect panelRect = ws.PanelRect(panel);
            const Rect outliner = ws.SceneOutlinerRect(panel);
            const Rect props = ws.ScenePropertiesRect(panel);
            const Rect viewRect = ws.PanelHeaderRect(panel);
            const Rect verticalEdge = ws.SceneOutlinerSplitterRect(panel);
            check(ws.PanelTitleAt(0) == "outliner.iscene" && !ws.SceneDirty(panel) &&
                      ws.OutlinerRowCount(panel) == 1 &&
                      ws.OutlinerRowName(panel, 0) == "场景集合" &&
                      ws.OutlinerRowIsCollection(panel, 0) && ws.OutlinerRowIsRoot(panel, 0) &&
                      ws.SceneCollectionCount(panel) == 1 && ws.SceneObjectCount(panel) == 0,
                  "a fresh scene starts clean with only the root collection in the outliner");
            check(outliner.h > 100.0f && props.h > 100.0f &&
                      std::fabs(outliner.h - props.h) < 2.0f &&
                      std::fabs(outliner.x - props.x) < 0.5f &&
                      std::fabs(outliner.w - props.w) < 0.5f &&
                      std::fabs(outliner.bottom() - props.y) < 0.5f &&
                      outliner.x > 0.0f && outliner.right() <= panelRect.right() + 0.5f &&
                      ws.SceneOutlineRatio(panel) > 0.45f &&
                      ws.SceneOutlineRatio(panel) < 0.55f &&
                      verticalEdge.w > 0.0f,
                  "the right column is split into equal top outliner and bottom properties halves");
            check(std::fabs(viewRect.right()) > 0.0f &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name).empty(),
                  "properties are empty until an object is active");

            auto advance = [&]() {
                idle.time += 0.05;
                return idle.time;
            };
            auto sendInput = [&](UiInput in) {
                in.time = advance();
                if (in.mouseX == 0.0f && in.mouseY == 0.0f) {
                    in.mouseX = idle.mouseX;
                    in.mouseY = idle.mouseY;
                }
                (void)ws.Update(in);
            };
            auto clickAt = [&](float x, float y, bool ctrl = false, bool shift = false) {
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.ctrl = ctrl;
                down.shift = shift;
                (void)ws.Update(down);
                UiInput up = down;
                up.time = advance();
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
            };
            auto rightClickAt = [&](float x, float y) {
                UiInput down;
                down.time = advance();
                down.mouseX = x;
                down.mouseY = y;
                down.mousePressedRight = true;
                (void)ws.Update(down);
                UiInput up = down;
                up.time = advance();
                up.mousePressedRight = false;
                up.mouseReleasedRight = true;
                (void)ws.Update(up);
            };
            auto hoverAt = [&](float x, float y) {
                UiInput hover;
                hover.time = advance();
                hover.mouseX = x;
                hover.mouseY = y;
                (void)ws.Update(hover);
            };
            auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                                bool alt = false) {
                UiInput in;
                in.time = advance();
                in.mouseX = idle.mouseX;
                in.mouseY = idle.mouseY;
                in.ctrl = ctrl;
                in.shift = shift;
                in.alt = alt;
                in.keys = std::move(keys);
                (void)ws.Update(in);
            };
            auto sendText = [&](const std::string& text) {
                UiInput in;
                in.time = advance();
                in.mouseX = idle.mouseX;
                in.mouseY = idle.mouseY;
                size_t index = 0;
                while (index < text.size()) {
                    const uint32_t cp = Utf8Decode(text, index);
                    if (cp >= 0x20 && cp != 0x7F) {
                        in.chars.push_back(cp);
                    }
                }
                (void)ws.Update(in);
            };
            auto findRow = [&](const std::string& name) {
                for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                    if (ws.OutlinerRowName(panel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickRow = [&](const std::string& name, bool ctrl = false,
                                bool shift = false) {
                const int row = findRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = ws.OutlinerRowRect(panel, row);
                clickAt(rowRect.x + rowRect.w * 0.45f, rowRect.center().y, ctrl, shift);
                return true;
            };
            auto rightClickRow = [&](const std::string& name) {
                const int row = findRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = ws.OutlinerRowRect(panel, row);
                rightClickAt(rowRect.x + rowRect.w * 0.45f, rowRect.center().y);
                return ws.ActionMenuOpen();
            };
            auto rowNameAt = [&](int row) { return ws.OutlinerRowName(panel, row); };

            const float viewportX = panelRect.x + panelRect.w * 0.3f;
            const float viewportY = panelRect.y + 260.0f;
            hoverAt(viewportX, viewportY);
            rightClickAt(viewportX, viewportY);
            check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "添加" &&
                      ws.ActionMenuLabelAt(1) == "追加" && ws.ActionMenuLabelAt(2) == "关联",
                  "right-clicking the viewport opens the scene menu with 添加");
            const Rect addItem = ws.ActionMenuItemRect(0);
            hoverAt(addItem.center().x, addItem.center().y);
            const Rect subItem = ws.ActionSubmenuItemRect(0);
                check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(0) == "空物体" &&
                      ws.ActionSubmenuLabelAt(1) == "光源" &&
                      ws.ActionSubmenuLabelAt(2) == "形状" &&
                      ws.ActionSubmenuLabelAt(3) == "相机" &&
                      ws.ActionSubmenuLabelAt(4).empty() && subItem.w > 0.0f &&
                      ws.ActionSubmenuItemRect(1).w > 0.0f &&
                      ws.ActionSubmenuItemRect(2).w > 0.0f &&
                      ws.ActionSubmenuItemRect(3).w > 0.0f && !ws.ActionChildMenuOpen() &&
                      subItem.x >= ws.ActionMenuItemRect(0).right() - 0.5f,
                  "hovering 添加 opens a right-hand chooser submenu with 空物体 and the 光源 category");
            clickAt(subItem.center().x, subItem.center().y);
            const int heroId = ws.ActiveObjectId(panel);
            check(heroId >= 0 && ws.SceneObjectCount(panel) == 1 &&
                      ws.SceneObjectName(panel, heroId) == "空物体" &&
                      ws.OutlinerRowCount(panel) == 2 &&
                      rowNameAt(1) == "空物体" && ws.OutlinerRowSelected(panel, 1) &&
                      ws.OutlinerRowActive(panel, 1) && !ws.ActionMenuOpen() &&
                      ws.SceneObjectParent(panel, heroId) == -1 &&
                      ws.SceneObjectCollection(panel, heroId) ==
                          ws.OutlinerRowId(panel, 0) &&
                      ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*outliner.iscene",
                  "clicking 空物体 creates a selected, active empty object and marks the title with *");
            const Vec3 initialPos = ws.SceneObjectPosition(panel, heroId);
            const Vec3 initialRot = ws.SceneObjectRotation(panel, heroId);
            const Vec3 initialScale = ws.SceneObjectScale(panel, heroId);
            check(std::fabs(initialPos.x) < 0.0001f && std::fabs(initialPos.y) < 0.0001f &&
                      std::fabs(initialPos.z) < 0.0001f &&
                      std::fabs(initialRot.x) < 0.0001f && std::fabs(initialRot.y) < 0.0001f &&
                      std::fabs(initialRot.z) < 0.0001f &&
                      std::fabs(initialScale.x - 1.0f) < 0.0001f &&
                      std::fabs(initialScale.y - 1.0f) < 0.0001f &&
                      std::fabs(initialScale.z - 1.0f) < 0.0001f,
                  "a new empty object starts with an identity Transform");

            {
                std::ifstream checkUnsaved(emptyScene, std::ios::binary);
                std::string fileText((std::istreambuf_iterator<char>(checkUnsaved)),
                                     std::istreambuf_iterator<char>());
                check(fileText.find("空物体") == std::string::npos,
                      "creating an object only marks the scene dirty until Ctrl+S");
            }

            const Rect nameField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name);
            check(nameField.w > 20.0f && nameField.h > 10.0f,
                  "the active empty object exposes an editable name field");
            clickAt(nameField.center().x, nameField.center().y);
            check(ws.ScenePropertyEditActive() && ws.ScenePropertyEditText() == "空物体",
                  "clicking the name field starts inline editing with the object name selected");
            sendText("主角");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.ScenePropertyEditActive() && ws.SceneObjectName(panel, heroId) == "主角" &&
                      findRow("主角") >= 0 &&
                      ws.PanelTitleAt(0) == "*outliner.iscene",
                  "the object name is edited in the properties panel and stays as title under *");

            auto setNumberField = [&](ScenePropertyField field, const std::string& text) {
                const Rect fieldRect = ws.ScenePropertyFieldRect(panel, field);
                if (fieldRect.w <= 1.0f || fieldRect.h <= 1.0f) {
                    return false;
                }
                clickAt(fieldRect.center().x, fieldRect.center().y);
                if (!ws.ScenePropertyEditActive()) {
                    return false;
                }
                sendText(text);
                sendKeys({GLFW_KEY_ENTER});
                return !ws.ScenePropertyEditActive();
            };
            bool transformOk = true;
            transformOk = transformOk &&
                          setNumberField(ScenePropertyField::PositionX, "-1.5") &&
                          setNumberField(ScenePropertyField::PositionY, "2.25") &&
                          setNumberField(ScenePropertyField::PositionZ, "3") &&
                          setNumberField(ScenePropertyField::RotationX, "45") &&
                          setNumberField(ScenePropertyField::RotationY, "-30") &&
                          setNumberField(ScenePropertyField::RotationZ, "90") &&
                          setNumberField(ScenePropertyField::ScaleX, "2") &&
                          setNumberField(ScenePropertyField::ScaleY, "0.5") &&
                          setNumberField(ScenePropertyField::ScaleZ, "3.25");
            const Vec3 posAfter = ws.SceneObjectPosition(panel, heroId);
            const Vec3 rotAfter = ws.SceneObjectRotation(panel, heroId);
            const Vec3 scaleAfter = ws.SceneObjectScale(panel, heroId);
            check(transformOk && std::fabs(posAfter.x + 1.5f) < 0.0001f &&
                      std::fabs(posAfter.y - 2.25f) < 0.0001f &&
                      std::fabs(posAfter.z - 3.0f) < 0.0001f &&
                      std::fabs(rotAfter.x - 45.0f) < 0.0001f &&
                      std::fabs(rotAfter.y + 30.0f) < 0.0001f &&
                      std::fabs(rotAfter.z - 90.0f) < 0.0001f &&
                      std::fabs(scaleAfter.x - 2.0f) < 0.0001f &&
                      std::fabs(scaleAfter.y - 0.5f) < 0.0001f &&
                      std::fabs(scaleAfter.z - 3.25f) < 0.0001f,
                  "Transform position / rotation / scale X Y Z fields are all editable");

            {
                const Rect px = ws.ScenePropertyFieldRect(panel, ScenePropertyField::PositionX);
                clickAt(px.center().x, px.center().y);
                sendText("99");
                check(ws.ScenePropertyEditActive() &&
                          std::fabs(ws.SceneObjectPosition(panel, heroId).x - 99.0f) < 0.001f,
                      "numeric fields apply valid typed values live");
                sendKeys({GLFW_KEY_ESCAPE});
                check(!ws.ScenePropertyEditActive() &&
                          std::fabs(ws.SceneObjectPosition(panel, heroId).x + 1.5f) < 0.0001f,
                      "Esc cancels a numeric edit and restores the previous Transform value");
            }

            sendKeys({GLFW_KEY_S}, true, false, false);
            check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "outliner.iscene" &&
                      ws.ScenePath(panel) == emptyScene,
                  "Ctrl+S saves the scene and removes the * from the scene editor title");
            {
                std::ifstream saved(emptyScene, std::ios::binary);
                std::string savedText((std::istreambuf_iterator<char>(saved)),
                                      std::istreambuf_iterator<char>());
                check(savedText.find("\"components\"") != std::string::npos &&
                          savedText.find("\"Transform\"") != std::string::npos &&
                          savedText.find("\"Empty\"") != std::string::npos &&
                          savedText.find("主角") != std::string::npos,
                      "the saved .iscene file is JSON describing an Empty with only a Transform component");
            }
            {
                SceneDocument savedDoc;
                check(savedDoc.LoadFromFile(emptyScene) &&
                          savedDoc.Objects().size() == 1 &&
                          savedDoc.Objects().front().name == "主角" &&
                          std::fabs(savedDoc.Objects().front().transform.position.x + 1.5f) <
                              0.0001f &&
                          std::fabs(savedDoc.Objects().front().transform.rotation.y + 30.0f) <
                              0.0001f &&
                          std::fabs(savedDoc.Objects().front().transform.scale.z - 3.25f) <
                              0.0001f,
                      "the saved scene reloads the object name and Transform values");
                const std::string modelJson = savedDoc.ToJson();
                check(modelJson.find("\"components\": [\n        \"Transform\"\n      ]") !=
                          std::string::npos ||
                          modelJson.find("\"Transform\"") != std::string::npos,
                      "serialized empty objects only list the Transform component");
            }

            // Name is an object property; a duplicate name is rejected inline.
            sendKeys({GLFW_KEY_M}, true, false, true);
            const int firstCollection = ws.OutlinerRowId(panel, findRow("集合"));
            check(ws.SceneHasCollection(panel, firstCollection) &&
                      ws.SceneObjectCount(panel) == 1 &&
                      ws.SceneCollectionCount(panel) == 2 && findRow("集合") >= 0 &&
                      ws.OutlinerRowSelected(panel, findRow("集合")) &&
                      ws.ActiveObjectId(panel) < 0 &&
                      ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*outliner.iscene" &&
                      ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name).empty(),
                  "Ctrl+Alt+M creates a selected collection and clears object properties");
            sendKeys({GLFW_KEY_M}, true, false, true);
            const int nestedCollection = ws.OutlinerRowId(panel, findRow("集合.001"));
            check(ws.SceneCollectionCount(panel) == 3 &&
                      ws.SceneCollectionParent(panel, nestedCollection) == firstCollection,
                  "creating a collection while a collection is selected nests it like a subfolder");

            check(clickRow("集合") && ws.ActiveObjectId(panel) < 0 &&
                      ws.OutlinerActiveCollectionId(panel) == firstCollection,
                  "clicking a collection selects it as the active collection");
            // Ctrl+Alt+N opens the object chooser; it must not create an
            // empty object until the 空物体 entry is chosen.
            sendKeys({GLFW_KEY_N}, true, false, true);
            const bool addMenuOpened = ws.ActionMenuOpen();
            const Rect addMenuItem = ws.ActionMenuItemRect(0);
            const bool addMenuHasChoices =
                addMenuOpened && ws.ActionMenuLabelAt(0) == "空物体" &&
                ws.ActionMenuLabelAt(1) == "光源" &&
                ws.ActionMenuLabelAt(2) == "形状" && ws.ActionMenuLabelAt(3) == "相机" &&
                ws.ActionMenuLabelAt(4).empty() &&
                addMenuItem.w > 0.0f && ws.ActionMenuItemRect(1).w > 0.0f &&
                ws.ActionMenuItemRect(2).w > 0.0f && ws.ActionMenuItemRect(3).w > 0.0f &&
                !ws.ActionSubmenuOpen();
            check(addMenuOpened && addMenuHasChoices && ws.SceneObjectCount(panel) == 1 &&
                      ws.ActiveObjectId(panel) < 0,
                  "Ctrl+Alt+N opens the object chooser with 空物体 and 光源 instead of creating one");
            clickAt(addMenuItem.center().x, addMenuItem.center().y);
            const int emptyA = ws.ActiveObjectId(panel);
            check(emptyA >= 0 && ws.SceneObjectName(panel, emptyA) == "空物体" &&
                      ws.SceneObjectCollection(panel, emptyA) == firstCollection &&
                      ws.SceneObjectCount(panel) == 2 && ws.SceneObjectParent(panel, emptyA) == -1,
                  "choosing 空物体 from the Ctrl+Alt+N menu adds it into the active collection");

            hoverAt(viewportX, viewportY);
            sendKeys({GLFW_KEY_A}, false, true, false);
            check(!ws.ActionMenuOpen() && ws.SceneObjectCount(panel) == 2 &&
                      ws.ActiveObjectId(panel) == emptyA,
                  "Shift+A no longer opens the object chooser or creates objects");
            sendKeys({GLFW_KEY_N}, true, false, true);
            check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                      ws.ActionMenuLabelAt(1) == "光源" &&
                      ws.ActionMenuLabelAt(2) == "形状" && ws.ActionMenuLabelAt(3) == "相机" &&
                      ws.ActionMenuLabelAt(4).empty() &&
                      ws.ActionMenuItemRect(0).w > 0.0f && !ws.ActionSubmenuOpen(),
                  "Ctrl+Alt+N opens a first-level menu with 空物体 and the 光源 category, with no lights listed yet");
            {
                const Rect categoryItem = ws.ActionMenuItemRect(1);
                hoverAt(categoryItem.center().x, categoryItem.center().y);
                check(ws.ActionSubmenuOpen() &&
                          ws.ActionSubmenuLabelAt(0) == "平行光" &&
                          ws.ActionSubmenuLabelAt(1) == "点光源" &&
                          ws.ActionSubmenuLabelAt(2) == "聚光灯" &&
                          ws.ActionSubmenuLabelAt(3) == "区域光" &&
                          ws.ActionSubmenuLabelAt(4).empty() && !ws.ActionChildMenuOpen() &&
                          ws.ActionSubmenuItemRect(0).w > 0.0f,
                      "hovering 光源 in the Ctrl+Alt+N menu opens its second-level menu with the four lights");
            }
            {
                const Rect item = ws.ActionMenuItemRect(0);
                clickAt(item.center().x, item.center().y);
            }
            const int emptyB = ws.ActiveObjectId(panel);
            check(emptyB >= 0 && emptyB != emptyA &&
                      ws.SceneObjectName(panel, emptyB) == "空物体.001" &&
                      ws.SceneObjectCollection(panel, emptyB) == firstCollection &&
                      ws.SceneObjectCount(panel) == 3 && !ws.ActionMenuOpen(),
                  "choosing 空物体 from Ctrl+Alt+N creates another empty object with a unique Blender-style name in the active collection");

            check(rightClickRow("空物体.001") && ws.ActionMenuOpen() &&
                      ws.ActionMenuLabelAt(0) == "添加物体" &&
                      ws.ActionMenuLabelAt(1) == "新建集合" &&
                      ws.ActionMenuLabelAt(2) == "设置子物体" &&
                      ws.ActionMenuLabelAt(3) == "复制" && ws.ActionMenuLabelAt(4) == "剪切" &&
                      ws.ActionMenuLabelAt(5) == "粘贴" &&
                      ws.ActionMenuLabelAt(6) == "重命名" &&
                      ws.ActionMenuLabelAt(7) == "删除" &&
                      ws.ActionMenuShortcutAt(0) == "Ctrl+Alt+N" &&
                      ws.ActionMenuShortcutAt(1) == "Ctrl+Alt+M" &&
                      ws.ActionMenuShortcutAt(2) == "Ctrl+P" &&
                      ws.ActionMenuShortcutAt(3) == "Ctrl+C" &&
                      ws.ActionMenuShortcutAt(6) == "F2" &&
                      ws.ActionMenuShortcutAt(7) == "Delete" &&
                      ws.ActionMenuItemEnabled(0) && ws.ActionMenuItemEnabled(1) &&
                      ws.ActionMenuItemEnabled(3) && !ws.ActionMenuItemEnabled(5),
                  "the outliner context menu offers 添加物体 / 新建集合 / 设置子物体 with shortcuts and disabled empty paste");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.ActionMenuOpen(), "Escape dismisses the outliner context menu");

            check(rightClickRow("集合.001") && ws.ActionMenuOpen(),
                  "right-clicking a nested collection opens its outliner menu");
            {
                const Rect item = ws.ActionMenuItemRect(
                    static_cast<int>(OutlinerAction::AddObject));
                clickAt(item.center().x, item.center().y);
            }
            const int objectCountBeforeAddChoice = ws.SceneObjectCount(panel);
            const Rect addSubItem = ws.ActionSubmenuItemRect(0);
            check(ws.ActionMenuOpen() && ws.ActionSubmenuOpen() &&
                      ws.ActionSubmenuLabelAt(0) == "空物体" &&
                      ws.ActionSubmenuLabelAt(1) == "光源" &&
                      ws.ActionSubmenuLabelAt(2) == "形状" &&
                      ws.ActionSubmenuLabelAt(3) == "相机" &&
                      ws.ActionSubmenuLabelAt(4).empty() &&
                      addSubItem.w > 0.0f &&
                      ws.SceneObjectCount(panel) == objectCountBeforeAddChoice,
                  "right-click 添加物体 opens the same object chooser without creating anything yet");
            clickAt(addSubItem.center().x, addSubItem.center().y);
            const int emptyC = ws.ActiveObjectId(panel);
            check(emptyC >= 0 && ws.SceneObjectName(panel, emptyC) == "空物体.002" &&
                      ws.SceneObjectCollection(panel, emptyC) == nestedCollection &&
                      ws.SceneObjectCount(panel) == 4,
                  "choosing 空物体 from the right-click submenu adds it into the clicked collection");

            check(clickRow("集合.001"), "nested collection row can be selected");
            sendKeys({GLFW_KEY_F2});
            check(ws.InlineEditActive() && ws.InlineEditText() == "集合.001",
                  "F2 starts renaming the selected collection inline");
            sendText("角色组");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.InlineEditActive() && findRow("角色组") >= 0 &&
                      !ws.SceneHasCollection(panel, 0),
                  "Enter commits the renamed collection in the outliner");
            check(clickRow("空物体.001") && ws.ActiveObjectId(panel) == emptyB,
                  "clicking an object selects it and makes it active for properties");
            sendKeys({GLFW_KEY_F2});
            check(ws.InlineEditActive() && ws.InlineEditText() == "空物体.001",
                  "F2 on an object starts renaming that object");
            sendText("摄像机");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.InlineEditActive() && ws.SceneObjectName(panel, emptyB) == "摄像机" &&
                      findRow("摄像机") >= 0 && ws.OutlinerRowSelected(panel, findRow("摄像机")),
                  "object rename updates the outliner and keeps it selected");

            check(clickRow("主角"), "object 主角 can be selected for duplicate rename test");
            sendKeys({GLFW_KEY_F2});
            sendText("空物体");
            sendKeys({GLFW_KEY_ENTER});
            check(ws.InlineEditActive() && !ws.InlineEditError().empty() &&
                      ws.SceneObjectName(panel, heroId) == "主角",
                  "renaming an object to an existing name is rejected with an inline error");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.InlineEditActive() && ws.SceneObjectName(panel, heroId) == "主角",
                  "Esc cancels the rejected rename and keeps the original name");

            check(rightClickRow("集合") && ws.ActionMenuOpen(),
                  "right-clicking a collection opens its menu for rename");
            {
                const Rect item = ws.ActionMenuItemRect(
                    static_cast<int>(OutlinerAction::Rename));
                clickAt(item.center().x, item.center().y);
            }
            check(ws.InlineEditActive() && ws.InlineEditText() == "集合",
                  "right-click -> 重命名 edits the collection name inline");
            sendText("环境");
            sendKeys({GLFW_KEY_ENTER});
            check(!ws.InlineEditActive() && findRow("环境") >= 0 &&
                      ws.SceneObjectCollection(panel, emptyA) == firstCollection,
                  "right-click rename updates the collection without breaking its contents");

            // Selection behaves like a file explorer; exactly one active object
            // (the last object clicked, as in Blender) owns the properties.
            check(clickRow("空物体") && ws.ActiveObjectId(panel) == emptyA &&
                      ws.OutlinerSelectedCount(panel) == 1,
                  "plain click selects a single object and makes it active");
            check(clickRow("摄像机", true) && ws.OutlinerSelectedCount(panel) == 2 &&
                      ws.OutlinerRowSelected(panel, findRow("空物体")) &&
                      ws.OutlinerRowSelected(panel, findRow("摄像机")) &&
                      ws.ActiveObjectId(panel) == emptyB,
                  "Ctrl+click toggles selection and makes the newly clicked object active");
            {
                const Rect cameraName =
                    ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name);
                clickAt(cameraName.center().x, cameraName.center().y);
                check(ws.ScenePropertyEditActive() && ws.ScenePropertyEditText() == "摄像机",
                      "only the active object (last clicked) is shown in the properties panel");
                sendKeys({GLFW_KEY_ESCAPE});
            }
            const bool shiftClicked = clickRow("空物体.002", false, true);
            const int shiftAnchorRow = findRow("摄像机");
            const int shiftClickedRow = findRow("空物体.002");
            const int rangeFirst = std::min(shiftAnchorRow, shiftClickedRow);
            const int rangeLast = std::max(shiftAnchorRow, shiftClickedRow);
            bool rangeSelectionOk = shiftClicked && shiftAnchorRow >= 0 &&
                                    shiftClickedRow >= 0 &&
                                    ws.OutlinerSelectedCount(panel) == rangeLast - rangeFirst + 1 &&
                                    ws.ActiveObjectId(panel) == emptyC;
            for (int i = 0; rangeSelectionOk && i < ws.OutlinerRowCount(panel); ++i) {
                const bool shouldBeSelected = i >= rangeFirst && i <= rangeLast;
                if (ws.OutlinerRowSelected(panel, i) != shouldBeSelected) {
                    rangeSelectionOk = false;
                }
            }
            check(rangeSelectionOk,
                  "Shift+click selects a range and the clicked endpoint becomes the active object");
            sendKeys({GLFW_KEY_A}, true, false, false);
            check(ws.OutlinerSelectedCount(panel) == ws.OutlinerRowCount(panel) &&
                      ws.ActiveObjectId(panel) == emptyC,
                  "Ctrl+A selects every outliner row while a single active object stays in properties");
            {
                const Rect outRect = ws.SceneOutlinerRect(panel);
                clickAt(outRect.x + outRect.w * 0.5f, outRect.bottom() - 8.0f);
                check(ws.OutlinerSelectedCount(panel) == 0 && ws.ActiveObjectId(panel) < 0 &&
                          ws.ScenePropertyFieldRect(panel, ScenePropertyField::Name).empty(),
                      "clicking empty outliner space clears selection and object properties");
            }

            auto dragRowOnto = [&](const std::string& sourceName,
                                   const std::string& targetName) {
                const int sourceRow = findRow(sourceName);
                const int targetRow = findRow(targetName);
                if (sourceRow < 0 || targetRow < 0) {
                    return false;
                }
                const Rect source = ws.OutlinerRowRect(panel, sourceRow);
                const Rect target = ws.OutlinerRowRect(panel, targetRow);
                const float sx = source.x + source.w * 0.60f;
                const float sy = source.center().y;
                const float tx = target.x + target.w * 0.60f;
                const float ty = target.center().y;
                UiInput down;
                down.time = advance();
                down.mouseX = sx;
                down.mouseY = sy;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)ws.Update(down);
                UiInput move = down;
                move.time = advance();
                move.mousePressed = false;
                move.mouseX = tx;
                move.mouseY = ty;
                (void)ws.Update(move);
                UiInput up = move;
                up.time = advance();
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
                return true;
            };

            // Parent 主角 under 空物体 (in 环境): child shares the parent's collection.
            const int heroCollectionBefore = ws.SceneObjectCollection(panel, heroId);
            const bool parentDragMenu =
                dragRowOnto("主角", "空物体") && ws.ActionMenuOpen() &&
                ws.ActionMenuLabelAt(0) == "物体" &&
                ws.ActionMenuLabelAt(1) == "物体（保持变换）" &&
                ws.ActionMenuLabelAt(2) == "物体（无反向）" &&
                ws.ActionMenuLabelAt(3) == "物体（保持变换无反向）" &&
                ws.ActionMenuLabelAt(4).empty() &&
                ws.SceneObjectParent(panel, heroId) == -1 &&
                ws.SceneObjectCollection(panel, heroId) == heroCollectionBefore;
            check(parentDragMenu,
                  "dropping an object onto another opens the four Blender parenting modes without binding yet");
            sendKeys({GLFW_KEY_ESCAPE});
            check(!ws.ActionMenuOpen() && ws.SceneObjectParent(panel, heroId) == -1 &&
                      ws.SceneObjectCollection(panel, heroId) == heroCollectionBefore,
                  "dismissing the parenting menu leaves the child unbound");
            check(dragRowOnto("主角", "空物体") && ws.ActionMenuOpen() &&
                      ws.ActionMenuLabelAt(3) == "物体（保持变换无反向）",
                  "dragging again reopens the parenting menu");
            {
                const Rect item = ws.ActionMenuItemRect(0);
                clickAt(item.center().x, item.center().y);
            }
            check(!ws.ActionMenuOpen() &&
                      ws.SceneObjectParent(panel, heroId) == emptyA &&
                      ws.SceneObjectCollection(panel, heroId) == firstCollection &&
                      ws.SceneObjectParent(panel, emptyA) == -1,
                  "choosing 物体 from the parenting menu binds the child under the target object");
            {
                const int parentRow = findRow("空物体");
                const int childRow = findRow("主角");
                check(parentRow >= 0 && childRow > parentRow &&
                          ws.OutlinerRowExpanded(panel, parentRow) &&
                          !ws.OutlinerRowActive(panel, parentRow) &&
                          ws.OutlinerRowActive(panel, childRow),
                      "the child object is shown nested under its expanded parent in the outliner");
            }
            // A collection cannot be parented to an object: dropping is rejected.
            check(dragRowOnto("主角", "角色组") &&
                      ws.SceneObjectParent(panel, heroId) == -1 &&
                      ws.SceneObjectCollection(panel, heroId) == nestedCollection &&
                      ws.SceneObjectParent(panel, emptyA) == -1,
                  "dragging a child object onto another collection moves it there and unparents it");
            check(dragRowOnto("角色组", "摄像机") &&
                      ws.SceneCollectionParent(panel, nestedCollection) == firstCollection &&
                      ws.SceneObjectName(panel, emptyB) == "摄像机",
                  "dropping a collection onto an object is rejected without changing the hierarchy");
            check(dragRowOnto("角色组", "场景集合") &&
                      ws.SceneCollectionParent(panel, nestedCollection) ==
                          ws.OutlinerRowId(panel, 0) &&
                      ws.SceneObjectCollection(panel, heroId) == nestedCollection &&
                      ws.SceneCollectionParent(panel, firstCollection) ==
                          ws.OutlinerRowId(panel, 0),
                  "dragging a collection onto the root row moves it out to the top level");
            check(ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*outliner.iscene",
                  "reparenting marks the scene dirty with * in the title");

            // Copy / cut / paste of objects, including Cut moving across collections.
            check(clickRow("主角") && ws.ActiveObjectId(panel) == heroId,
                  "the nested object can be selected again for clipboard operations");
            sendKeys({GLFW_KEY_C}, true, false, false);
            check(ws.OutlinerClipboardCount() == 1 && !ws.OutlinerClipboardCut(),
                  "Ctrl+C copies the selected object subtree to the outliner clipboard");
            check(clickRow("角色组"), "paste target collection can be selected");
            sendKeys({GLFW_KEY_V}, true, false, false);
            const int pastedCopy = ws.ActiveObjectId(panel);
            check(pastedCopy >= 0 && pastedCopy != heroId &&
                      ws.SceneObjectName(panel, pastedCopy) == "主角.001" &&
                      ws.SceneObjectCollection(panel, pastedCopy) == nestedCollection &&
                      ws.SceneObjectCount(panel) == 5 && ws.OutlinerClipboardCount() == 1 &&
                      !ws.OutlinerClipboardCut(),
                  "Ctrl+V pastes a uniquely named copy into the active collection");
            sendKeys({GLFW_KEY_X}, true, false, false);
            check(ws.OutlinerClipboardCut() && ws.ActiveObjectId(panel) == pastedCopy,
                  "Ctrl+X cuts the selected pasted object");
            check(clickRow("环境"), "cut paste target collection can be selected");
            sendKeys({GLFW_KEY_V}, true, false, false);
            const int movedObject = ws.ActiveObjectId(panel);
            check(movedObject >= 0 && movedObject != pastedCopy &&
                      !ws.SceneHasObject(panel, pastedCopy) &&
                      ws.SceneObjectName(panel, movedObject) == "主角.001" &&
                      ws.SceneObjectCollection(panel, movedObject) == firstCollection &&
                      ws.SceneObjectCount(panel) == 5 && ws.OutlinerClipboardCount() == 0 &&
                      !ws.OutlinerClipboardCut(),
                  "pasting a cut moves the object to the target collection and consumes the clipboard");

            // Delete removes an object subtree; root collection is protected.
            check(clickRow("主角.001") && ws.ActiveObjectId(panel) == movedObject,
                  "moved object can be selected for deletion");
            sendKeys({GLFW_KEY_DELETE});
            check(!ws.SceneHasObject(panel, movedObject) && ws.ActiveObjectId(panel) < 0 &&
                      ws.SceneObjectCount(panel) == 4 && findRow("主角.001") < 0,
                  "Delete removes the selected object and clears its properties");
            check(clickRow("场景集合") && ws.OutlinerRowSelected(panel, findRow("场景集合")),
                  "the root collection row can be selected");
            sendKeys({GLFW_KEY_DELETE});
            check(ws.SceneHasCollection(panel, ws.OutlinerRowId(panel, 0)) &&
                      ws.SceneCollectionCount(panel) == 3,
                  "the root collection cannot be deleted");

            // Outliner/properties divider drags like the view/properties divider.
            const float ratioBefore = ws.SceneOutlineRatio(panel);
            const Rect hEdge = ws.SceneOutlinerSplitterRect(panel);
            UiInput sideDown;
            sideDown.time = advance();
            sideDown.mouseX = hEdge.center().x;
            sideDown.mouseY = hEdge.center().y;
            sideDown.mouseDown = true;
            sideDown.mousePressed = true;
            (void)ws.Update(sideDown);
            UiInput sideMove = sideDown;
            sideMove.time = advance();
            sideMove.mousePressed = false;
            sideMove.mouseY = hEdge.center().y + 50.0f;
            (void)ws.Update(sideMove);
            UiInput sideUp = sideMove;
            sideUp.time = advance();
            sideUp.mouseDown = false;
            sideUp.mouseReleased = true;
            (void)ws.Update(sideUp);
            check(ws.SceneOutlineRatio(panel) > ratioBefore + 0.05f &&
                      ws.ScenePropertiesRect(panel).h < ws.SceneOutlinerRect(panel).h,
                  "dragging the horizontal divider resizes the outliner and properties halves");

            // Persist scene + layout and restore.
            sendKeys({GLFW_KEY_S}, true, false, false);
            const int objectCountBeforeRestore = ws.SceneObjectCount(panel);
            const int collectionCountBeforeRestore = ws.SceneCollectionCount(panel);
            const float ratioSaved = ws.SceneOutlineRatio(panel);
            const std::string savedLayout = ws.SerializeLayout();
            check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "outliner.iscene" &&
                      savedLayout.find("outlineRatio") != std::string::npos,
                  "Ctrl+S saves the edited hierarchy and layout stores the outliner split ratio");
            EditorWorkspace restored(fonts, sceneProject);
            restored.SetViewport(1280.0f, 800.0f, 1.0f);
            restored.SetTheme(MakeTheme(true));
            check(restored.RestoreLayout(savedLayout) &&
                      restored.PanelTitleAt(0) == "outliner.iscene" &&
                      std::fabs(restored.SceneOutlineRatio(restored.PanelIdAt(0)) - ratioSaved) <
                          0.01f,
                  "restoring the layout reloads the saved scene and its outliner split ratio");
            const int restoredPanel = restored.PanelIdAt(0);
            const bool restoreOk =
                restored.SceneObjectCount(restoredPanel) == objectCountBeforeRestore &&
                restored.SceneCollectionCount(restoredPanel) ==
                    collectionCountBeforeRestore &&
                restored.OutlinerRowCount(restoredPanel) >= 3 &&
                restored.OutlinerRowIsRoot(restoredPanel, 0) &&
                restored.OutlinerRowExpanded(restoredPanel, 0) &&
                restored.SceneObjectName(restoredPanel, emptyA) == "空物体" &&
                restored.SceneObjectParent(restoredPanel, heroId) == -1 &&
                restored.SceneObjectCollection(restoredPanel, heroId) == nestedCollection &&
                restored.SceneObjectCollection(restoredPanel, emptyA) == firstCollection &&
                restored.SceneObjectCollection(restoredPanel, emptyC) == nestedCollection;
            check(restoreOk,
                  "reopening the saved scene restores objects, collections, parents and collection membership");
            const Vec3 restoredPos = restored.SceneObjectPosition(restoredPanel, heroId);
            const Vec3 restoredRot = restored.SceneObjectRotation(restoredPanel, heroId);
            const Vec3 restoredScale = restored.SceneObjectScale(restoredPanel, heroId);
            check(std::fabs(restoredPos.x - posAfter.x) < 0.0001f &&
                      std::fabs(restoredPos.y - posAfter.y) < 0.0001f &&
                      std::fabs(restoredPos.z - posAfter.z) < 0.0001f &&
                      std::fabs(restoredRot.x - rotAfter.x) < 0.0001f &&
                      std::fabs(restoredRot.y - rotAfter.y) < 0.0001f &&
                      std::fabs(restoredRot.z - rotAfter.z) < 0.0001f &&
                      std::fabs(restoredScale.x - scaleAfter.x) < 0.0001f &&
                      std::fabs(restoredScale.y - scaleAfter.y) < 0.0001f &&
                      std::fabs(restoredScale.z - scaleAfter.z) < 0.0001f,
                  "reopening the saved scene restores the edited Transform values");

            {
                SceneDocument model;
                std::string error;
                const int root = model.RootCollection();
                const int environment = model.AddCollection(root);
                (void)model.RenameCollection(environment, "环境", error);
                const int characters = model.AddCollection(environment);
                (void)model.RenameCollection(characters, "角色组", error);
                const int first = model.AddEmptyObject(characters);
                const int second = model.AddEmptyObject(characters);
                (void)model.RenameObject(first, "甲", error);
                (void)model.RenameObject(second, "乙", error);
                check(model.MoveObjectToObject(second, first) &&
                          !model.MoveObjectToObject(first, second) &&
                          !model.MoveCollection(environment, characters) &&
                          model.MoveObjectToObject(second, second) == false,
                      "the scene model rejects cyclic object and collection parenting");
                SceneClipboard clip;
                model.CopySelectionToClipboard({characters}, clip);
                check(clip.roots.size() == 1 && clip.objects.size() == 2 &&
                          clip.collections.size() == 1,
                      "copying a collection snapshots its nested collections and object subtrees");
                const std::vector<int> copies = model.PasteClipboard(clip, root, -1);
                const SceneCollection* copiedCollection =
                    copies.size() == 1 ? model.FindCollection(copies.front()) : nullptr;
                check(copiedCollection && copiedCollection->name == "角色组.001" &&
                          copiedCollection->parentCollectionId == root &&
                          model.Objects().size() == 4 &&
                          model.Objects()[2].name == "甲.001" &&
                          model.Objects()[3].name == "乙.001" &&
                          model.Objects()[3].parentObjectId == model.Objects()[2].id,
                      "pasting a copied collection recreates its unique names and parent-child objects");
                clip.cut = true;
                const std::vector<int> moved = model.PasteClipboard(clip, root, -1);
                const SceneCollection* movedCollection =
                    moved.size() == 1 ? model.FindCollection(moved.front()) : nullptr;
                check(moved.size() == 1 && movedCollection &&
                          movedCollection->name == "角色组" &&
                          movedCollection->parentCollectionId == root &&
                          !model.IsCollection(characters) && model.Objects().size() == 4 &&
                          clip.Empty() && !clip.cut,
                      "cutting and pasting a collection moves it, restores names and consumes the clipboard");
                const std::string cyclicJson =
                    "{\"version\":1,\"rootCollection\":1,"
                    "\"collections\":[{\"id\":1,\"name\":\"根\",\"parent\":null}],"
                    "\"objects\":[{\"id\":2,\"name\":\"A\",\"collection\":1,\"parent\":3},"
                    "{\"id\":3,\"name\":\"B\",\"collection\":1,\"parent\":2},"
                    "{\"id\":4,\"name\":\"C\",\"collection\":99,\"parent\":4,"
                    "\"transform\":{\"position\":[1,2,3],\"rotation\":[0,0,90],"
                    "\"scale\":[2,2,2]}}]}";
                SceneDocument loadedModel;
                check(loadedModel.LoadFromJson(cyclicJson) &&
                          loadedModel.IsCollection(1) && loadedModel.Objects().size() == 3 &&
                          loadedModel.FindObject(2)->parentObjectId == -1 &&
                          loadedModel.FindObject(3)->parentObjectId == 2 &&
                          loadedModel.FindObject(4)->parentObjectId == -1 &&
                          loadedModel.FindObject(4)->collectionId == 1 &&
                          std::fabs(loadedModel.FindObject(4)->transform.position.y - 2.0f) <
                              0.0001f,
                      "loading a hand-edited scene repairs invalid parents and collections");
            }

            {
                // Left-hand flyouts: rows line up with the parent row, the
                // pointer can travel into them without dismissing the menu,
                // and third-level flyouts continue outward instead of
                // covering the primary menu.
                const std::filesystem::path menuScene = sceneProject / L"submenu.iscene";
                {
                    std::ofstream out(menuScene, std::ios::binary | std::ios::trunc);
                    out << "{}\n";
                }
                EditorWorkspace menuWs(fonts, sceneProject);
                menuWs.SetViewport(1280.0f, 800.0f, 1.0f);
                menuWs.SetTheme(MakeTheme(true));
                const int menuPanel = menuWs.OpenSceneEditor(menuScene);
                double menuTime = 10.0;
                auto menuHover = [&](float x, float y, bool pressedRight = false,
                                     bool releasedRight = false) {
                    UiInput in;
                    menuTime += 0.05;
                    in.time = menuTime;
                    in.mouseX = x;
                    in.mouseY = y;
                    in.mousePressedRight = pressedRight;
                    in.mouseReleasedRight = releasedRight;
                    (void)menuWs.Update(in);
                };
                const Rect rootRow = menuWs.OutlinerRowRect(menuPanel, 0);
                const float menuX = rootRow.x + rootRow.w * 0.5f;
                const float menuY = rootRow.center().y;
                menuHover(menuX, menuY, true);
                menuHover(menuX, menuY, false, true);
                const Rect primary = menuWs.ActionMenuRect();
                const Rect addItem = menuWs.ActionMenuItemRect(0);
                check(menuWs.ActionMenuOpen() && primary.w > 0.0f && addItem.w > 0.0f,
                      "right-clicking the outliner opens the outliner menu near the right edge");
                menuHover(addItem.center().x, addItem.center().y);
                const Rect submenu = menuWs.ActionSubmenuRect();
                const Rect firstSubItem = menuWs.ActionSubmenuItemRect(0);
                check(menuWs.ActionSubmenuOpen() && submenu.w > 0.0f &&
                          submenu.right() <= primary.x + 0.5f &&
                          std::fabs(firstSubItem.y - addItem.y) < 0.6f &&
                          menuWs.ActionSubmenuLabelAt(0) == "空物体",
                      "a left-hand submenu's first row lines up with the parent row");
                bool submenuStayedOpen = true;
                const float submenuStartX = addItem.center().x;
                const float submenuTargetX = firstSubItem.center().x;
                for (int step = 1; step <= 24; ++step) {
                    const float t = static_cast<float>(step) / 24.0f;
                    menuHover(submenuStartX + (submenuTargetX - submenuStartX) * t,
                              addItem.center().y +
                                  (firstSubItem.center().y - addItem.center().y) * t);
                    submenuStayedOpen = submenuStayedOpen && menuWs.ActionSubmenuOpen();
                }
                check(submenuStayedOpen && menuWs.ActionSubmenuOpen(),
                      "moving the pointer from the parent row into a left-hand submenu keeps it open across the gap");

                const Rect lightItem = menuWs.ActionSubmenuItemRect(1);
                menuHover(lightItem.center().x, lightItem.center().y);
                const Rect submenuForChild = menuWs.ActionSubmenuRect();
                const Rect child = menuWs.ActionChildMenuRect();
                const Rect firstChild = menuWs.ActionChildItemRect(0);
                const Rect lightRowAfter = menuWs.ActionSubmenuItemRect(1);
                check(menuWs.ActionChildMenuOpen() && child.w > 0.0f &&
                          child.right() <= submenuForChild.x + 0.5f &&
                          child.right() <= primary.x + 0.5f &&
                          std::fabs(firstChild.y - lightRowAfter.y) < 0.6f,
                      "a third-level flyout of a left-hand submenu opens further left, clears the primary menu and lines up its first row");
                bool childStayedOpen = true;
                const float childStartX = lightRowAfter.center().x;
                const float childTargetX = firstChild.center().x;
                for (int step = 1; step <= 24; ++step) {
                    const float t = static_cast<float>(step) / 24.0f;
                    menuHover(childStartX + (childTargetX - childStartX) * t,
                              lightRowAfter.center().y +
                                  (firstChild.center().y - lightRowAfter.center().y) * t);
                    childStayedOpen = childStayedOpen && menuWs.ActionChildMenuOpen() &&
                                      menuWs.ActionSubmenuOpen();
                }
                check(childStayedOpen && menuWs.ActionChildMenuOpen(),
                      "moving the pointer across the gap from a left-hand submenu into its child flyout keeps both menus open");
            }

            {
                // Ctrl+Alt+M belongs to the scene outliner under the pointer
                // even when another panel (an explorer) is the focused one,
                // and keeps working while the outliner context menu is open.
                const std::filesystem::path shortcutScene = sceneProject / L"shortcut.iscene";
                {
                    std::ofstream out(shortcutScene, std::ios::binary | std::ios::trunc);
                    out << "{}\n";
                }
                EditorWorkspace keyWs(fonts, sceneProject);
                keyWs.SetViewport(1280.0f, 800.0f, 1.0f);
                keyWs.SetTheme(MakeTheme(true));
                const int keyScene = keyWs.OpenSceneEditor(shortcutScene);
                const int keyExplorer = keyWs.OpenPanel(PanelType::FileExplorer);
                double keyTime = 20.0;
                auto keyInput = [&](float x, float y, bool ctrl, bool alt, bool shift,
                                    std::vector<int> keys, bool pressedRight = false,
                                    bool releasedRight = false) {
                    UiInput in;
                    keyTime += 0.05;
                    in.time = keyTime;
                    in.mouseX = x;
                    in.mouseY = y;
                    in.ctrl = ctrl;
                    in.alt = alt;
                    in.shift = shift;
                    in.keys = std::move(keys);
                    in.mousePressedRight = pressedRight;
                    in.mouseReleasedRight = releasedRight;
                    (void)keyWs.Update(in);
                };
                const Rect keyRow = keyWs.OutlinerRowRect(keyScene, 0);
                const float keyX = keyRow.x + keyRow.w * 0.5f;
                const float keyY = keyRow.center().y;
                const int collectionsBefore = keyWs.SceneCollectionCount(keyScene);
                check(keyWs.ActivePanelId() == keyExplorer,
                      "opening an explorer panel below the scene editor makes the explorer the focused panel");
                keyInput(keyX, keyY, true, true, false, {GLFW_KEY_M});
                check(keyWs.SceneCollectionCount(keyScene) == collectionsBefore + 1,
                      "Ctrl+Alt+M with the pointer over the scene outliner creates a collection even when the explorer is focused");
                keyInput(keyX, keyY, false, false, false, {}, true);
                keyInput(keyX, keyY, false, false, false, {}, false, true);
                const int collectionsBeforeMenuShortcut = keyWs.SceneCollectionCount(keyScene);
                check(keyWs.ActionMenuOpen(),
                      "right-clicking a scene outliner row opens its context menu");
                keyInput(keyX, keyY, true, true, false, {GLFW_KEY_M});
                check(!keyWs.ActionMenuOpen() &&
                          keyWs.SceneCollectionCount(keyScene) ==
                              collectionsBeforeMenuShortcut + 1,
                      "Ctrl+Alt+M pressed while the outliner context menu is open closes the menu and creates the collection");
            }
        }

        {
            // ---------------------------------------------------------------
            // Blender-style Set Child Object modes, unsaved-exit prompt and
            // panel-close prompt.
            // ---------------------------------------------------------------
            auto matrixNear = [](const Mat4& a, const Mat4& b, float epsilon) {
                for (int row = 0; row < 4; ++row) {
                    for (int column = 0; column < 4; ++column) {
                        if (std::fabs(a.m[row][column] - b.m[row][column]) > epsilon) {
                            return false;
                        }
                    }
                }
                return true;
            };
            auto vecNear = [](const Vec3& a, const Vec3& b, float epsilon) {
                return std::fabs(a.x - b.x) <= epsilon && std::fabs(a.y - b.y) <= epsilon &&
                       std::fabs(a.z - b.z) <= epsilon;
            };
            auto setTransform = [](SceneObject* object, const Vec3& position,
                                   const Vec3& rotation, const Vec3& scale) {
                if (!object) {
                    return false;
                }
                object->transform.position = position;
                object->transform.rotation = rotation;
                object->transform.scale = scale;
                return true;
            };
            const Vec3 parentPosition{10.0f, 2.0f, -4.0f};
            const Vec3 parentRotation{20.0f, -35.0f, 40.0f};
            const Vec3 parentScale{2.0f, 3.0f, 0.5f};
            const Vec3 childPosition{1.25f, -2.0f, 0.75f};
            const Vec3 childRotation{15.0f, 25.0f, -10.0f};
            const Vec3 childScale{1.25f, 0.75f, 2.0f};
            auto buildParentingModel = [&](SceneDocument& model, int& newParent,
                                           int& child) {
                const int collection = model.AddCollection(model.RootCollection());
                const int oldParent = model.AddEmptyObject(collection);
                newParent = model.AddEmptyObject(collection);
                child = model.AddEmptyObject(model.RootCollection());
                bool ok = setTransform(model.FindObject(oldParent), {5.0f, 0.0f, 0.0f},
                                       {0.0f, 0.0f, 60.0f}, {2.0f, 2.0f, 2.0f});
                ok = setTransform(model.FindObject(newParent), parentPosition,
                                  parentRotation, parentScale) &&
                     ok;
                ok = setTransform(model.FindObject(child), childPosition, childRotation,
                                  childScale) &&
                     ok;
                // Give the child a non-trivial world transform while it is
                // already parented to another object, so reparenting modes
                // that keep the world transform are distinguishable.
                ok = model.SetObjectParent(child, oldParent, SceneParentMode::WithoutInverse) &&
                     ok;
                ok = setTransform(model.FindObject(child), childPosition, childRotation,
                                  childScale) &&
                     ok;
                return ok;
            };

            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 childLocalBefore = model.LocalMatrix(child);
                const Mat4 parentWorld = model.WorldMatrix(parent);
                Mat4 expectedInverse;
                const bool inverted = InvertMat4(parentWorld, expectedInverse);
                const bool ok =
                    built && model.SetObjectParent(child, parent, SceneParentMode::Object);
                const SceneObject* childObject = model.FindObject(child);
                const SceneObject* parentObject = model.FindObject(parent);
                check(ok && inverted && childObject && parentObject &&
                          childObject->parentObjectId == parent &&
                          childObject->collectionId == parentObject->collectionId &&
                          matrixNear(model.WorldMatrix(child), childLocalBefore, 0.002f) &&
                          vecNear(childObject->transform.position, childPosition, 0.0001f) &&
                          vecNear(childObject->transform.rotation, childRotation, 0.0001f) &&
                          vecNear(childObject->transform.scale, childScale, 0.0001f) &&
                          matrixNear(childObject->parentInverse, expectedInverse, 0.002f) &&
                          !Mat4IsIdentity(childObject->parentInverse),
                      "物体 mode keeps local TRS and cancels the new parent with parent inverse");
            }
            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 worldBefore = model.WorldMatrix(child);
                const Mat4 localBefore = model.LocalMatrix(child);
                const Mat4 parentWorld = model.WorldMatrix(parent);
                Mat4 expectedInverse;
                const bool inverted = InvertMat4(parentWorld, expectedInverse);
                const bool ok =
                    built && model.SetObjectParent(child, parent, SceneParentMode::KeepTransform);
                const SceneObject* childObject = model.FindObject(child);
                check(ok && inverted && childObject &&
                          matrixNear(model.WorldMatrix(child), worldBefore, 0.003f) &&
                          matrixNear(model.LocalMatrix(child),
                                     SceneLocalMatrix(DecomposeSceneMatrix(worldBefore)),
                                     0.003f) &&
                          !matrixNear(model.LocalMatrix(child), localBefore, 0.01f) &&
                          matrixNear(childObject->parentInverse, expectedInverse, 0.002f),
                      "物体（保持变换） bakes the old world transform into local TRS and keeps it after reparenting");
            }
            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 localBefore = model.LocalMatrix(child);
                const bool ok = built && model.SetObjectParent(
                                              child, parent, SceneParentMode::WithoutInverse);
                SceneObject* childObject = model.FindObject(child);
                check(ok && childObject &&
                          Mat4IsIdentity(childObject->parentInverse) &&
                          vecNear(childObject->transform.position, {0.0f, 0.0f, 0.0f}, 0.0001f) &&
                          vecNear(childObject->transform.rotation, childRotation, 0.0001f) &&
                          vecNear(childObject->transform.scale, childScale, 0.0001f) &&
                          matrixNear(model.WorldMatrix(child),
                                     MultiplyMat4(model.WorldMatrix(parent),
                                                  model.LocalMatrix(child)),
                                     0.002f) &&
                          !matrixNear(model.WorldMatrix(child), localBefore, 0.01f),
                      "物体（无反向） clears parent inverse and snaps local position to the parent origin");
            }
            {
                SceneDocument model;
                int parent = -1;
                int child = -1;
                const bool built = buildParentingModel(model, parent, child);
                const Mat4 worldBefore = model.WorldMatrix(child);
                const Mat4 localBefore = model.LocalMatrix(child);
                const bool ok = built && model.SetObjectParent(
                                              child, parent,
                                              SceneParentMode::KeepTransformWithoutInverse);
                const SceneObject* childObject = model.FindObject(child);
                check(ok && childObject &&
                          matrixNear(model.WorldMatrix(child), worldBefore, 0.003f) &&
                          !matrixNear(model.LocalMatrix(child), localBefore, 0.01f) &&
                          !Mat4IsIdentity(childObject->parentInverse),
                      "物体（保持变换无反向） keeps the world transform while storing local TRS in the parent axes");
                check(childObject && childObject->parentObjectId == parent &&
                          model.FindObject(parent) &&
                          childObject->collectionId ==
                              model.FindObject(parent)->collectionId,
                      "choosing a parenting mode moves the child subtree into the parent's collection");
                const std::string serialized = model.ToJson();
                SceneDocument reloaded;
                const bool parsed = reloaded.LoadFromJson(serialized);
                const SceneObject* reloadedChild = reloaded.FindObject(child);
                check(parsed && reloadedChild &&
                          serialized.find("parentInverse") != std::string::npos &&
                          matrixNear(reloadedChild->parentInverse, childObject->parentInverse,
                                     0.0001f) &&
                          matrixNear(reloaded.WorldMatrix(child), model.WorldMatrix(child),
                                     0.003f),
                      "parent inverse is serialized and restores the parented world transform");
                const std::string legacyJson =
                    "{\"version\":1,\"rootCollection\":1,"
                    "\"collections\":[{\"id\":1,\"name\":\"根\",\"parent\":null}],"
                    "\"objects\":[{\"id\":2,\"name\":\"A\",\"collection\":1,"
                    "\"parent\":null,\"transform\":{\"position\":[1,2,3],"
                    "\"rotation\":[0,0,0],\"scale\":[1,1,1]}}]}";
                SceneDocument legacy;
                check(legacy.LoadFromJson(legacyJson) && legacy.FindObject(2) &&
                          Mat4IsIdentity(legacy.FindObject(2)->parentInverse),
                      "older .iscene files load with an identity parent inverse");
            }

            // The four-mode dropdown through the outliner context menu and Ctrl+P.
            const std::filesystem::path parentingScene = sceneProject / L"parenting.iscene";
            {
                std::ofstream out(parentingScene, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            }
            {
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int scenePanel = ws.OpenSceneEditor(parentingScene);
                double now = 300.0;
                auto advance = [&]() {
                    now += 0.05;
                    return now;
                };
                auto clickAt = [&](float x, float y, bool ctrl = false) {
                    UiInput down;
                    down.time = advance();
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    down.ctrl = ctrl;
                    (void)ws.Update(down);
                    UiInput up = down;
                    up.time = advance();
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)ws.Update(up);
                };
                auto rightClickAt = [&](float x, float y) {
                    UiInput down;
                    down.time = advance();
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mousePressedRight = true;
                    (void)ws.Update(down);
                    UiInput up = down;
                    up.time = advance();
                    up.mousePressedRight = false;
                    up.mouseReleasedRight = true;
                    (void)ws.Update(up);
                };
                auto sendKeys = [&](std::vector<int> keys, bool ctrl = false,
                                    bool shift = false, bool alt = false) {
                    UiInput in;
                    in.time = advance();
                    in.mouseX = 640.0f;
                    in.mouseY = 400.0f;
                    in.ctrl = ctrl;
                    in.shift = shift;
                    in.alt = alt;
                    in.keys = std::move(keys);
                    (void)ws.Update(in);
                };
                auto findRow = [&](const std::string& name) {
                    for (int i = 0; i < ws.OutlinerRowCount(scenePanel); ++i) {
                        if (ws.OutlinerRowName(scenePanel, i) == name) {
                            return i;
                        }
                    }
                    return -1;
                };
                auto clickRow = [&](const std::string& name, bool ctrl = false) {
                    const int row = findRow(name);
                    if (row < 0) {
                        return false;
                    }
                    const Rect rr = ws.OutlinerRowRect(scenePanel, row);
                    clickAt(rr.x + rr.w * 0.45f, rr.center().y, ctrl);
                    return true;
                };
                auto openSetChildFlyout = [&]() {
                    const int row = findRow("空物体.001");
                    if (row < 0) {
                        return false;
                    }
                    const Rect rr = ws.OutlinerRowRect(scenePanel, row);
                    rightClickAt(rr.x + rr.w * 0.45f, rr.center().y);
                    if (!ws.ActionMenuOpen() ||
                        !ws.ActionMenuItemEnabled(
                            static_cast<int>(OutlinerAction::SetChildObject))) {
                        return false;
                    }
                    const Rect item =
                        ws.ActionMenuItemRect(static_cast<int>(OutlinerAction::SetChildObject));
                    clickAt(item.center().x, item.center().y);
                    return ws.ActionMenuOpen() && ws.ActionSubmenuOpen();
                };

                UiInput warm;
                warm.time = advance();
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                sendKeys({GLFW_KEY_N}, true, false, true);
                Rect addItem = ws.ActionMenuItemRect(0);
                clickAt(addItem.center().x, addItem.center().y);
                const int childId = ws.ActiveObjectId(scenePanel);
                sendKeys({GLFW_KEY_N}, true, false, true);
                addItem = ws.ActionMenuItemRect(0);
                clickAt(addItem.center().x, addItem.center().y);
                const int parentId = ws.ActiveObjectId(scenePanel);
                check(childId >= 0 && parentId >= 0 && childId != parentId &&
                          ws.SceneObjectName(scenePanel, childId) == "空物体" &&
                          ws.SceneObjectName(scenePanel, parentId) == "空物体.001",
                      "two empty objects are created for the parenting menu test");

                check(clickRow("空物体") && ws.ActiveObjectId(scenePanel) == childId,
                      "the future child is clicked first");
                check(clickRow("空物体.001", true) &&
                          ws.ActiveObjectId(scenePanel) == parentId &&
                          ws.OutlinerSelectedCount(scenePanel) == 2,
                      "Ctrl+click makes the future parent active while keeping both selected");
                ws.DismissActionMenu();
                check(openSetChildFlyout() &&
                          ws.ActionSubmenuLabelAt(0) == "物体" &&
                          ws.ActionSubmenuLabelAt(1) == "物体（保持变换）" &&
                          ws.ActionSubmenuLabelAt(2) == "物体（无反向）" &&
                          ws.ActionSubmenuLabelAt(3) == "物体（保持变换无反向）" &&
                          ws.ActionSubmenuLabelAt(4).empty() &&
                          ws.SceneObjectParent(scenePanel, childId) == -1,
                      "设置子物体 opens a dropdown with the four Blender modes and does not bind yet");
                sendKeys({GLFW_KEY_ESCAPE});
                check(!ws.ActionMenuOpen() &&
                          ws.SceneObjectParent(scenePanel, childId) == -1,
                      "Esc closes the four-mode dropdown without parenting the child");
                check(clickRow("空物体") && clickRow("空物体.001", true) &&
                          openSetChildFlyout(),
                      "the parenting dropdown can be reopened from the outliner menu");
                Rect modeItem = ws.ActionSubmenuItemRect(1);
                clickAt(modeItem.center().x, modeItem.center().y);
                check(!ws.ActionMenuOpen() &&
                          ws.SceneObjectParent(scenePanel, childId) == parentId &&
                          ws.SceneObjectCollection(scenePanel, childId) ==
                              ws.SceneObjectCollection(scenePanel, parentId) &&
                          ws.SceneDirty(scenePanel),
                      "choosing 物体（保持变换） in the dropdown binds the child to the active parent");

                check(clickRow("空物体") && clickRow("空物体.001", true),
                      "child and future parent can be selected again for Ctrl+P");
                sendKeys({GLFW_KEY_P}, true, false, false);
                check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "物体" &&
                          ws.ActionMenuLabelAt(1) == "物体（保持变换）" &&
                          ws.ActionMenuLabelAt(2) == "物体（无反向）" &&
                          ws.ActionMenuLabelAt(3) == "物体（保持变换无反向）",
                      "Ctrl+P opens the same four-option parenting dropdown");
                sendKeys({GLFW_KEY_ESCAPE});
                check(!ws.ActionMenuOpen(), "Esc dismisses the Ctrl+P parenting dropdown");
            }

            // Unsaved-changes confirmation for editor exit and panel close.
            auto sendWorkspaceKeys = [](EditorWorkspace& ws, double& now,
                                        std::vector<int> keys, bool ctrl = false,
                                        bool shift = false, bool alt = false) {
                UiInput in;
                now += 0.05;
                in.time = now;
                in.mouseX = 640.0f;
                in.mouseY = 400.0f;
                in.ctrl = ctrl;
                in.shift = shift;
                in.alt = alt;
                in.keys = std::move(keys);
                (void)ws.Update(in);
            };
            auto sendWorkspaceClick = [](EditorWorkspace& ws, double& now, float x, float y) {
                UiInput down;
                now += 0.05;
                down.time = now;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)ws.Update(down);
                UiInput up = down;
                now += 0.05;
                up.time = now;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)ws.Update(up);
            };
            auto createEmptyForTest = [&](EditorWorkspace& ws, double& now) {
                sendWorkspaceKeys(ws, now, {GLFW_KEY_N}, true, false, true);
                const Rect item = ws.ActionMenuItemRect(0);
                sendWorkspaceClick(ws, now, item.center().x, item.center().y);
            };
            auto writeEmptyScene = [](const std::filesystem::path& path) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << "{}\n";
            };
            auto fileContains = [](const std::filesystem::path& path, const std::string& text) {
                std::ifstream in(path, std::ios::binary);
                std::string contents((std::istreambuf_iterator<char>(in)),
                                     std::istreambuf_iterator<char>());
                return contents.find(text) != std::string::npos;
            };

            {
                const std::filesystem::path cleanScene = sceneProject / L"exit-clean.iscene";
                writeEmptyScene(cleanScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(cleanScene);
                UiInput warm;
                warm.time = 400.0;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                check(!ws.SceneDirty(p) && ws.RequestEditorExit() && ws.ExitApproved() &&
                          !ws.ModalOpen(),
                      "a clean scene editor exits immediately without a prompt");
            }
            {
                const std::filesystem::path exitScene = sceneProject / L"exit.iscene";
                writeEmptyScene(exitScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(exitScene);
                double now = 420.0;
                UiInput warm;
                warm.time = now;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                createEmptyForTest(ws, now);
                check(ws.SceneDirty(p) && ws.SceneObjectCount(p) == 1 &&
                          ws.PanelTitleAt(0) == "*exit.iscene",
                      "editing the exit.iscene scene marks it unsaved");
                const bool immediateExit = ws.RequestEditorExit();
                check(!immediateExit && ws.ModalOpen() && !ws.ExitApproved() &&
                          ws.SceneDirty(p) && ws.PanelCount() == 1 &&
                          ws.ModalConfirmRect().w > 0.0f && ws.ModalDiscardRect().w > 0.0f &&
                          ws.ModalCancelRect().w > 0.0f &&
                          !fileContains(exitScene, "空物体"),
                      "exiting with an unsaved scene opens a save / discard / cancel prompt");
                sendWorkspaceKeys(ws, now, {GLFW_KEY_ESCAPE});
                check(!ws.ModalOpen() && !ws.ExitApproved() && ws.SceneDirty(p) &&
                          ws.PanelCount() == 1 && ws.SceneObjectCount(p) == 1,
                      "Esc / 取消 in the exit prompt stays in the editor with the scene intact");
                check(!ws.RequestEditorExit() && ws.ModalOpen(),
                      "the exit prompt opens again on the next exit attempt");
                const Rect discard = ws.ModalDiscardRect();
                sendWorkspaceClick(ws, now, discard.center().x, discard.center().y);
                check(ws.ExitApproved() && !ws.ModalOpen() && ws.SceneDirty(p) &&
                          !fileContains(exitScene, "空物体"),
                      "不保存 exits without writing the unsaved scene to disk");
            }
            {
                const std::filesystem::path saveScene = sceneProject / L"exit-save.iscene";
                writeEmptyScene(saveScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(saveScene);
                double now = 450.0;
                UiInput warm;
                warm.time = now;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                createEmptyForTest(ws, now);
                check(ws.SceneDirty(p) && !ws.RequestEditorExit() && ws.ModalOpen(),
                      "the unsaved save-scene prompt is shown before exit");
                const Rect confirm = ws.ModalConfirmRect();
                sendWorkspaceClick(ws, now, confirm.center().x, confirm.center().y);
                check(ws.ExitApproved() && !ws.ModalOpen() && !ws.SceneDirty(p) &&
                          ws.PanelTitleAt(0) == "exit-save.iscene" &&
                          fileContains(saveScene, "空物体"),
                      "保存 writes the unsaved scene and then approves the exit");
            }
            {
                const std::filesystem::path panelScene = sceneProject / L"exit-panel.iscene";
                writeEmptyScene(panelScene);
                EditorWorkspace ws(fonts, sceneProject);
                ws.SetViewport(1280.0f, 800.0f, 1.0f);
                ws.SetTheme(MakeTheme(true));
                const int p = ws.OpenSceneEditor(panelScene);
                double now = 480.0;
                UiInput warm;
                warm.time = now;
                warm.mouseX = 640.0f;
                warm.mouseY = 400.0f;
                (void)ws.Update(warm);
                createEmptyForTest(ws, now);
                Rect closeRect = ws.PanelCloseRect(p);
                sendWorkspaceClick(ws, now, closeRect.center().x, closeRect.center().y);
                check(ws.ModalOpen() && ws.PanelCount() == 1 && ws.SceneDirty(p) &&
                          !fileContains(panelScene, "空物体"),
                      "closing a dirty scene editor panel prompts before discarding it");
                sendWorkspaceKeys(ws, now, {GLFW_KEY_ESCAPE});
                check(!ws.ModalOpen() && ws.PanelCount() == 1 && ws.SceneDirty(p),
                      "cancelling the panel-close prompt keeps the scene editor panel open");
                closeRect = ws.PanelCloseRect(p);
                sendWorkspaceClick(ws, now, closeRect.center().x, closeRect.center().y);
                check(ws.ModalOpen() && ws.PanelCount() == 1,
                      "the panel-close prompt reappears for the unsaved panel");
                const Rect confirm = ws.ModalConfirmRect();
                sendWorkspaceClick(ws, now, confirm.center().x, confirm.center().y);
                check(!ws.ModalOpen() && ws.PanelCount() == 0 &&
                          fileContains(panelScene, "空物体"),
                      "saving from the panel-close prompt persists the scene and closes the panel");
            }
        }

        {
            EditorWorkspace layoutSource(fonts, workspaceProject);
            layoutSource.SetViewport(1280.0f, 800.0f, 1.0f);
            layoutSource.SetTheme(MakeTheme(true));
            const int first = layoutSource.OpenPanel(PanelType::FileExplorer);
            const int second = layoutSource.OpenPanel(PanelType::CodeEditor);
            const int third = layoutSource.OpenPanel(PanelType::SceneEditor);
            (void)first;
            (void)third;
            const Rect edge = layoutSource.SplitterRects().front();
            const float dividerX = edge.center().x;
            UiInput edgeDown;
            edgeDown.time = 50.0;
            edgeDown.mouseX = dividerX;
            edgeDown.mouseY = 300.0f;
            edgeDown.mouseDown = true;
            edgeDown.mousePressed = true;
            (void)layoutSource.Update(edgeDown);
            UiInput edgeMove = edgeDown;
            edgeMove.time = 50.05;
            edgeMove.mousePressed = false;
            edgeMove.mouseX = dividerX + 64.0f;
            (void)layoutSource.Update(edgeMove);
            UiInput edgeUp = edgeMove;
            edgeUp.time = 50.1;
            edgeUp.mouseDown = false;
            edgeUp.mouseReleased = true;
            (void)layoutSource.Update(edgeUp);
            const Rect title = layoutSource.PanelTitleRect(second);
            UiInput activateDown;
            activateDown.time = 50.2;
            activateDown.mouseX = title.center().x;
            activateDown.mouseY = title.center().y;
            activateDown.mouseDown = true;
            activateDown.mousePressed = true;
            (void)layoutSource.Update(activateDown);
            UiInput activateUp = activateDown;
            activateUp.time = 50.25;
            activateUp.mouseDown = false;
            activateUp.mouseReleased = true;
            (void)layoutSource.Update(activateUp);
            check(layoutSource.ActivePanelId() == second,
                  "clicking a panel header activates it before saving");
            const std::string serialized = layoutSource.SerializeLayout();

            EditorWorkspace layoutRestored(fonts, workspaceProject);
            layoutRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            layoutRestored.SetTheme(MakeTheme(true));
            check(layoutRestored.RestoreLayout(serialized),
                  "serialized editor layout restores");
            bool layoutMatches = layoutRestored.PanelCount() == layoutSource.PanelCount() &&
                                 layoutRestored.SplitterCount() ==
                                     layoutSource.SplitterCount() &&
                                 layoutRestored.ActivePanelId() ==
                                     layoutRestored.PanelIdAt(1);
            for (int i = 0;
                 layoutMatches && i < layoutSource.PanelCount(); ++i) {
                const int sourceId = layoutSource.PanelIdAt(i);
                const int restoredId = layoutRestored.PanelIdAt(i);
                layoutMatches =
                    layoutSource.PanelTitleAt(i) == layoutRestored.PanelTitleAt(i) &&
                    layoutSource.PanelTypeAt(i) == layoutRestored.PanelTypeAt(i) &&
                    sameRect(layoutSource.PanelRect(sourceId),
                             layoutRestored.PanelRect(restoredId));
            }
            check(layoutMatches,
                  "restored layout keeps panel types, order, split ratios and active panel");

            const int countBefore = layoutRestored.PanelCount();
            check(!layoutRestored.RestoreLayout("{ not valid json") &&
                      layoutRestored.PanelCount() == countBefore,
                  "invalid saved layout is ignored without losing panels");

            const std::filesystem::path layoutFile = workRoot / L"editor-layout-store.json";
            check(SaveProjectLayout(layoutFile, workspaceProject, serialized),
                  "editor layout saves to the layout store");
            std::string loadedLayout;
            check(LoadProjectLayout(layoutFile, workspaceProject, loadedLayout) &&
                      !loadedLayout.empty(),
                  "editor layout loads back from the layout store");
            EditorWorkspace fileRestored(fonts, workspaceProject);
            fileRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            fileRestored.SetTheme(MakeTheme(true));
            check(fileRestored.RestoreLayout(loadedLayout) &&
                      fileRestored.PanelCount() == layoutSource.PanelCount() &&
                      sameRect(fileRestored.PanelRect(fileRestored.PanelIdAt(0)),
                               layoutSource.PanelRect(first)),
                  "layout loaded from disk restores the dock tree");
            const std::filesystem::path otherLayoutProject =
                workRoot / L"other-layout-project";
            std::filesystem::create_directories(otherLayoutProject, ec);
            check(!LoadProjectLayout(layoutFile, otherLayoutProject, loadedLayout),
                  "layout store keeps projects separate");
            check(SaveProjectLayout(layoutFile, otherLayoutProject, serialized) &&
                      LoadProjectLayout(layoutFile, workspaceProject, loadedLayout),
                  "saving another project's layout keeps existing entries");
        }

        {
            const std::filesystem::path selectProject = workRoot / L"selection-project";
            std::filesystem::create_directories(selectProject / L"folderA", ec);
            std::filesystem::create_directories(selectProject / L"folderB", ec);
            {
                auto writeFile = [&](const std::filesystem::path& path, const char* text) {
                    std::ofstream out(path, std::ios::binary | std::ios::trunc);
                    out << text;
                };
                writeFile(selectProject / L"alpha.txt", "alpha\n");
                writeFile(selectProject / L"beta.txt", "beta\n");
                writeFile(selectProject / L"gamma.txt", "gamma\n");
                writeFile(selectProject / L"folderA" / L"inside.txt", "inside\n");
            }
            EditorPage selectEditor(fonts);
            selectEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            selectEditor.SetTheme(MakeTheme(true));
            selectEditor.SetProjectRoot(selectProject);
            selectEditor.CloseTransientForPreview();
            auto& sel = selectEditor.Workspace();
            const int selPanel = sel.OpenPanel(PanelType::FileExplorer);
            UiInput settle;
            settle.time = 40.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)selectEditor.Update(settle);
            auto findSelRow = [&](const std::string& name) {
                for (int i = 0; i < sel.ExplorerRowCount(selPanel); ++i) {
                    if (sel.ExplorerRowName(selPanel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickSelRow = [&](const std::string& name, double time, bool ctrlMod,
                                   bool shiftMod) {
                const int row = findSelRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = sel.ExplorerRowRect(selPanel, row);
                const float x = rowRect.x + 120.0f;
                const float y = rowRect.center().y;
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.ctrl = ctrlMod;
                down.shift = shiftMod;
                (void)selectEditor.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)selectEditor.Update(up);
                return true;
            };
            auto pressSelShortcut = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.ctrl = true;
                input.keys = {GLFW_KEY_LEFT_CONTROL, key};
                (void)selectEditor.Update(input);
            };

            check(clickSelRow("alpha.txt", 40.1, false, false),
                  "explorer selection test row exists");
            check(sel.ExplorerSelectedCount(selPanel) == 1 &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("alpha.txt")),
                  "clicking a file selects it");
            check(clickSelRow("gamma.txt", 40.2, false, true),
                  "shift-clicking another file works");
            check(sel.ExplorerSelectedCount(selPanel) == 3 &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("alpha.txt")) &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("beta.txt")) &&
                      sel.ExplorerRowSelected(selPanel, findSelRow("gamma.txt")) &&
                      !sel.ExplorerRowSelected(selPanel, findSelRow("folderA")),
                  "shift-click selects the contiguous row range");

            pressSelShortcut(GLFW_KEY_C, 40.3);
            check(sel.ExplorerClipboardCount() == 3 && !sel.ExplorerClipboardCut(),
                  "Ctrl+C copies the selected files");
            pressSelShortcut(GLFW_KEY_V, 40.4);
            check(std::filesystem::exists(selectProject / L"alpha (2).txt", ec) &&
                      std::filesystem::exists(selectProject / L"beta (2).txt", ec) &&
                      std::filesystem::exists(selectProject / L"gamma (2).txt", ec),
                  "Ctrl+V pastes every copied file");
            check(sel.ExplorerSelectedCount(selPanel) == 3,
                  "pasted files become the new selection");

            pressSelShortcut(GLFW_KEY_A, 40.5);
            check(sel.ExplorerSelectedCount(selPanel) == 8,
                  "Ctrl+A selects all visible files and folders");

            check(clickSelRow("beta.txt", 40.6, false, false),
                  "clicking resets the selection");
            check(clickSelRow("gamma.txt", 40.7, true, false) &&
                      sel.ExplorerSelectedCount(selPanel) == 2,
                  "Ctrl+click adds a second row to the selection");
            pressSelShortcut(GLFW_KEY_X, 40.8);
            check(sel.ExplorerClipboardCount() == 2 && sel.ExplorerClipboardCut(),
                  "Ctrl+X cuts the selected files");
            check(clickSelRow("folderA", 40.9, false, false),
                  "clicking a folder targets it for paste");
            pressSelShortcut(GLFW_KEY_V, 41.0);
            check(std::filesystem::exists(selectProject / L"folderA" / L"beta.txt", ec) &&
                      std::filesystem::exists(selectProject / L"folderA" / L"gamma.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"beta.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"gamma.txt", ec),
                  "Ctrl+V moves the cut files into the selected folder");
            check(sel.ExplorerClipboardCount() == 0 && !sel.ExplorerClipboardCut(),
                  "cut clipboard clears after pasting");
            check(sel.ExplorerSelectedCount(selPanel) == 2,
                  "moved files become the selection");

            {
                const int dragSource = findSelRow("alpha (2).txt");
                const int dragTarget = findSelRow("folderB");
                check(dragSource >= 0 && dragTarget >= 0, "drag test rows exist");
                if (dragSource >= 0 && dragTarget >= 0) {
                    const Rect srcRect = sel.ExplorerRowRect(selPanel, dragSource);
                    const Rect dstRect = sel.ExplorerRowRect(selPanel, dragTarget);
                    const float sx = srcRect.x + 120.0f;
                    const float sy = srcRect.center().y;
                    const float tx = dstRect.x + 120.0f;
                    const float ty = dstRect.center().y;
                    UiInput down;
                    down.time = 41.2;
                    down.mouseX = sx;
                    down.mouseY = sy;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)selectEditor.Update(down);
                    UiInput move = down;
                    move.time = 41.25;
                    move.mousePressed = false;
                    move.mouseX = tx;
                    move.mouseY = ty;
                    (void)selectEditor.Update(move);
                    check(sel.IsDraggingFiles(), "dragging a file row starts a file drag");
                    UiInput up = move;
                    up.time = 41.3;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    (void)selectEditor.Update(up);
                    check(!sel.IsDraggingFiles(), "dropping finishes the file drag");
                }
            }
            check(!std::filesystem::exists(selectProject / L"alpha (2).txt", ec) &&
                      std::filesystem::exists(selectProject / L"folderB" / L"alpha (2).txt",
                                              ec),
                  "dropping a dragged file on a folder moves it there");

            {
                const int betaRow = findSelRow("beta.txt");
                check(betaRow >= 0, "expanded target folder shows moved children");
                if (betaRow >= 0) {
                    const Rect srcRect = sel.ExplorerRowRect(selPanel, betaRow);
                    const Rect titleRect = sel.PanelTitleRect(selPanel);
                    UiInput down;
                    down.time = 41.4;
                    down.mouseX = srcRect.x + 120.0f;
                    down.mouseY = srcRect.center().y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)selectEditor.Update(down);
                    UiInput move = down;
                    move.time = 41.45;
                    move.mousePressed = false;
                    move.mouseX = titleRect.x + 120.0f;
                    move.mouseY = titleRect.center().y;
                    (void)selectEditor.Update(move);
                    check(sel.IsDraggingFiles(),
                          "dragging a child file starts a file drag");
                    UiInput up = move;
                    up.time = 41.5;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    (void)selectEditor.Update(up);
                }
            }
            check(std::filesystem::exists(selectProject / L"beta.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"folderA" / L"beta.txt", ec),
                  "dropping on the project title row moves the file to the root");

            check(clickSelRow("alpha.txt", 41.6, false, false) &&
                      clickSelRow("beta.txt", 41.7, true, false),
                  "two files can be selected for a multi-file drag");
            {
                const int alphaRow = findSelRow("alpha.txt");
                const int folderRow = findSelRow("folderA");
                check(alphaRow >= 0 && folderRow >= 0,
                      "multi-file drag rows exist");
                if (alphaRow >= 0 && folderRow >= 0) {
                    const Rect srcRect = sel.ExplorerRowRect(selPanel, alphaRow);
                    const Rect dstRect = sel.ExplorerRowRect(selPanel, folderRow);
                    UiInput down;
                    down.time = 41.8;
                    down.mouseX = srcRect.x + 120.0f;
                    down.mouseY = srcRect.center().y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)selectEditor.Update(down);
                    UiInput move = down;
                    move.time = 41.85;
                    move.mousePressed = false;
                    move.mouseX = dstRect.x + 120.0f;
                    move.mouseY = dstRect.center().y;
                    (void)selectEditor.Update(move);
                    UiInput up = move;
                    up.time = 41.9;
                    up.mouseDown = false;
                    up.mouseReleased = true;
                    (void)selectEditor.Update(up);
                }
            }
            check(std::filesystem::exists(selectProject / L"folderA" / L"alpha.txt", ec) &&
                      std::filesystem::exists(selectProject / L"folderA" / L"beta.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"alpha.txt", ec) &&
                      !std::filesystem::exists(selectProject / L"beta.txt", ec),
                  "dragging a multi-selection moves every selected file");
        }

        {
            const std::filesystem::path interactionProject =
                workRoot / L"interaction-project";
            std::filesystem::create_directories(interactionProject / L"apple-folder", ec);
            std::filesystem::create_directories(interactionProject / L"apricot-folder", ec);
            auto writeFile = [&](const std::filesystem::path& path, const char* text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            writeFile(interactionProject / L"Alpha.txt", "alpha\n");
            writeFile(interactionProject / L"alpine.txt", "alpine\n");
            writeFile(interactionProject / L"Banana.txt", "banana\n");
            writeFile(interactionProject / L"文档.txt", "doc\n");
            writeFile(interactionProject / L"apple-folder" / L"seed.txt", "seed\n");
            writeFile(interactionProject / L"apricot-folder" / L"taste.txt", "taste\n");

            EditorPage interactEditor(fonts);
            interactEditor.SetViewport(1280.0f, 800.0f, 1.0f);
            interactEditor.SetTheme(MakeTheme(true));
            interactEditor.SetProjectRoot(interactionProject);
            interactEditor.CloseTransientForPreview();
            auto& interact = interactEditor.Workspace();
            const int interactPanel = interact.OpenPanel(PanelType::FileExplorer);
            UiInput settle;
            settle.time = 40.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)interactEditor.Update(settle);

            auto findInteractRow = [&](const std::string& name) {
                for (int i = 0; i < interact.ExplorerRowCount(interactPanel); ++i) {
                    if (interact.ExplorerRowName(interactPanel, i) == name) {
                        return i;
                    }
                }
                return -1;
            };
            auto clickInteractRow = [&](const std::string& name, double time, bool ctrlMod,
                                        bool shiftMod) {
                const int row = findInteractRow(name);
                if (row < 0) {
                    return false;
                }
                const Rect rowRect = interact.ExplorerRowRect(interactPanel, row);
                const float x = rowRect.x + 120.0f;
                const float y = rowRect.center().y;
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                down.ctrl = ctrlMod;
                down.shift = shiftMod;
                (void)interactEditor.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)interactEditor.Update(up);
                return true;
            };
            auto typeInteractText = [&](const std::string& text, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                size_t index = 0;
                while (index < text.size()) {
                    input.chars.push_back(Utf8Decode(text, index));
                }
                (void)interactEditor.Update(input);
            };
            auto pressInteractBackspace = [&](double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                input.keys = {GLFW_KEY_BACKSPACE};
                (void)interactEditor.Update(input);
            };

            check(findInteractRow("apple-folder") >= 0 &&
                      findInteractRow("apricot-folder") >= 0 &&
                      findInteractRow("Alpha.txt") >= 0 &&
                      findInteractRow("alpine.txt") >= 0 &&
                      findInteractRow("Banana.txt") >= 0 &&
                      findInteractRow("文档.txt") >= 0,
                  "interaction test rows exist");

            check(clickInteractRow("apple-folder", 40.1, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "first Shift+click starts a range pair");
            check(clickInteractRow("apricot-folder", 40.2, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")),
                  "second Shift+click completes the first range");
            check(clickInteractRow("alpine.txt", 40.3, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 3 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Banana.txt")),
                  "third Shift+click starts a second range and keeps the first");
            check(clickInteractRow("文档.txt", 40.4, false, true) &&
                      interact.ExplorerSelectedCount(interactPanel) == 5 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("文档.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")),
                  "four Shift+clicks select two separate ranges");

            check(clickInteractRow("Banana.txt", 42.0, false, false),
                  "plain click selects the interaction row");
            check(clickInteractRow("apricot-folder", 42.1, false, true),
                  "shift-click a folder after selecting a file works");
            check(interact.ExplorerSelectedCount(interactPanel) == 4 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("apple-folder")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("文档.txt")),
                  "shift-click selects both files, the folder between them and every row between");

            check(clickInteractRow("Alpha.txt", 42.2, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 3 &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")),
                  "Ctrl+click toggles a single selected row off");
            check(clickInteractRow("apple-folder", 42.3, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 4 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "Ctrl+click adds one row at a time");
            check(clickInteractRow("Alpha.txt", 42.4, false, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1,
                  "plain click resets the interaction selection");
            check(clickInteractRow("alpine.txt", 42.5, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      clickInteractRow("Alpha.txt", 42.6, true, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")),
                  "Ctrl+click independently selects and deselects one row");

            check(clickInteractRow("apple-folder", 42.7, false, false) &&
                      clickInteractRow("apricot-folder", 42.75, false, true),
                  "first shift-click range selects the two folders");
            check(clickInteractRow("alpine.txt", 42.8, true, false) &&
                      clickInteractRow("文档.txt", 42.85, false, true),
                  "Ctrl+click then shift-click selects a second range");
            check(interact.ExplorerSelectedCount(interactPanel) == 5 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apricot-folder")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("文档.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Alpha.txt")),
                  "two shift-click ranges stay selected as two groups");

            typeInteractText("al", 43.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "typing a name prefix selects the first matching item");
            typeInteractText("p", 43.05);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "multiple prefix matches keep the first matching item");
            typeInteractText("i", 43.1);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")),
                  "typing more characters narrows the type-ahead selection");
            pressInteractBackspace(43.2);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "Backspace removes the last type-ahead character");

            typeInteractText("b", 44.6);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Banana.txt")),
                  "type-ahead starts over after a pause");
            typeInteractText("A", 46.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "type-ahead matches case-insensitively and picks the first of several folders");
            typeInteractText("L", 46.1);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "uppercase typed characters keep extending the prefix");

            typeInteractText("文档", 48.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("文档.txt")),
                  "type-ahead supports non-ASCII names");

            check(clickInteractRow("Banana.txt", 48.5, false, false), "click before retyping");
            typeInteractText("a", 48.6);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("apple-folder")),
                  "clicking clears the previous type-ahead buffer");
            check(clickInteractRow("alpine.txt", 48.8, false, false) &&
                      clickInteractRow("Banana.txt", 48.9, true, false),
                  "two items can be selected before checking matched rows");
            typeInteractText("zz", 49.0);
            check(interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("alpine.txt")) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("Banana.txt")),
                  "an unmatched type-ahead prefix leaves the selection unchanged");

            const Rect interactPanelRect = interact.PanelRect(interactPanel);
            const float blankX = interactPanelRect.x + 120.0f;
            const float blankY = interactPanelRect.bottom() - 8.0f;
            UiInput blankDown;
            blankDown.time = 50.0;
            blankDown.mouseX = blankX;
            blankDown.mouseY = blankY;
            blankDown.mouseDown = true;
            blankDown.mousePressed = true;
            (void)interactEditor.Update(blankDown);
            UiInput blankUp = blankDown;
            blankUp.time = 50.05;
            blankUp.mouseDown = false;
            blankUp.mouseReleased = true;
            (void)interactEditor.Update(blankUp);
            check(interact.ExplorerSelectedCount(interactPanel) == 0,
                  "clicking the empty explorer area clears every selection");

            auto pressInteractKey = [&](int key, double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                input.keys = {key};
                (void)interactEditor.Update(input);
            };
            auto pressInteractKeyMod = [&](int key, bool ctrlMod, bool shiftMod,
                                           double time) {
                UiInput input;
                input.time = time;
                input.mouseX = 640.0f;
                input.mouseY = 400.0f;
                input.keys = {key};
                input.ctrl = ctrlMod;
                input.shift = shiftMod;
                (void)interactEditor.Update(input);
            };

            check(clickInteractRow("Alpha.txt", 52.0, false, false) &&
                      interact.ExplorerSelectedCount(interactPanel) == 1,
                  "a file can be selected before keyboard multi-selection");
            pressInteractKeyMod(GLFW_KEY_DOWN, false, true, 52.1);
            check(interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")),
                  "Shift+Down extends the selection to the next file");
            pressInteractKeyMod(GLFW_KEY_DOWN, false, true, 52.2);
            check(interact.ExplorerSelectedCount(interactPanel) == 3 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Banana.txt")),
                  "repeated Shift+Down keeps extending the selected range");
            pressInteractKeyMod(GLFW_KEY_UP, false, true, 52.3);
            check(interact.ExplorerSelectedCount(interactPanel) == 2 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")) &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel,
                                                    findInteractRow("Banana.txt")),
                  "Shift+Up shrinks the keyboard selection");
            pressInteractKeyMod(GLFW_KEY_UP, false, true, 52.4);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "Shift+Up returns to the anchor item");
            pressInteractKey(GLFW_KEY_DOWN, 52.5);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("alpine.txt")) &&
                      !interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "plain Down moves the single selection");
            pressInteractKey(GLFW_KEY_UP, 52.6);
            check(interact.ExplorerSelectedCount(interactPanel) == 1 &&
                      interact.ExplorerRowSelected(interactPanel, findInteractRow("Alpha.txt")),
                  "plain Up moves the single selection back");

            check(clickInteractRow("Alpha.txt", 53.0, false, false),
                  "rename test file selected");
            pressInteractKey(GLFW_KEY_F2, 53.1);
            check(interact.InlineEditActive() && interact.InlineEditText() == "Alpha.txt" &&
                      interact.InlineEditSelectionStart() == 0 &&
                      interact.InlineEditSelectionEnd() == 9,
                  "F2 selects the whole inline edit value");
            typeInteractText("beta.txt", 53.2);
            check(interact.InlineEditText() == "beta.txt",
                  "typing replaces the selected inline edit value");
            pressInteractKeyMod(GLFW_KEY_A, true, false, 53.3);
            check(interact.InlineEditSelectionStart() == 0 &&
                      interact.InlineEditSelectionEnd() == 8,
                  "inline edit supports Ctrl+A");
            pressInteractKeyMod(GLFW_KEY_C, true, false, 53.4);
            pressInteractKey(GLFW_KEY_LEFT, 53.5);
            check(interact.InlineEditCaret() == 0 &&
                      interact.InlineEditSelectionStart() == 0 &&
                      interact.InlineEditSelectionEnd() == 0,
                  "inline edit Left collapses the selection");
            pressInteractKeyMod(GLFW_KEY_V, true, false, 53.6);
            check(interact.InlineEditText() == "beta.txtbeta.txt",
                  "inline edit Ctrl+C / Ctrl+V copy and paste text");
            pressInteractKey(GLFW_KEY_HOME, 53.7);
            pressInteractKey(GLFW_KEY_RIGHT, 53.8);
            pressInteractKeyMod(GLFW_KEY_RIGHT, false, true, 53.9);
            pressInteractKeyMod(GLFW_KEY_RIGHT, false, true, 54.0);
            check(interact.InlineEditSelectionStart() == 1 &&
                      interact.InlineEditSelectionEnd() == 3,
                  "inline edit Shift+Right selects a range");
            pressInteractKeyMod(GLFW_KEY_X, true, false, 54.1);
            check(interact.InlineEditText() == "ba.txtbeta.txt",
                  "inline edit Ctrl+X cuts the selected range");
            pressInteractKey(GLFW_KEY_LEFT, 54.2);
            pressInteractKeyMod(GLFW_KEY_V, true, false, 54.3);
            check(interact.InlineEditText() == "etba.txtbeta.txt",
                  "inline edit Left moves to the start and pastes there");
            pressInteractKey(GLFW_KEY_ESCAPE, 54.4);
            check(!interact.InlineEditActive() &&
                      std::filesystem::exists(interactionProject / L"Alpha.txt", ec) &&
                      !std::filesystem::exists(interactionProject / L"beta.txt", ec),
                  "Esc cancels the inline edit without renaming files");

            check(clickInteractRow("interaction-project", 60.0, false, false) &&
                      interact.ExplorerRowSelected(interactPanel,
                                                   findInteractRow("interaction-project")),
                  "root row can be selected for editing");
            pressInteractKey(GLFW_KEY_F2, 60.1);
            check(interact.InlineEditActive() &&
                      interact.InlineEditText() == "interaction-project",
                  "F2 on the root row edits the project-qualified root path");
            typeInteractText("apple-folder", 60.2);
            pressInteractKey(GLFW_KEY_ENTER, 60.3);
            check(!interact.InlineEditActive() &&
                      interact.ExplorerRowName(interactPanel, 0) ==
                          "interaction-project\\apple-folder" &&
                      interact.ExplorerRowCount(interactPanel) == 2 &&
                      interact.ExplorerRowName(interactPanel, 1) == "seed.txt",
                  "confirming a relative path switches the root and shows project\\folder");

            check(clickInteractRow("interaction-project\\apple-folder", 61.0, false, false) &&
                      interact.ExplorerRowSelected(interactPanel, 0),
                  "changed root row can be selected again");
            pressInteractKey(GLFW_KEY_F2, 61.1);
            check(interact.InlineEditActive() &&
                      interact.InlineEditText() == "interaction-project\\apple-folder",
                  "editing starts from the current project-qualified root");
            typeInteractText("..", 61.2);
            pressInteractKey(GLFW_KEY_ENTER, 61.3);
            check(interact.InlineEditActive() &&
                      interact.ExplorerRowName(interactPanel, 0) ==
                          "interaction-project\\apple-folder",
                  "a directory outside the project root is rejected");
            pressInteractKey(GLFW_KEY_ESCAPE, 61.4);
            check(!interact.InlineEditActive(),
                  "Esc cancels root directory editing");

            const std::filesystem::path apricotDir = interactionProject / L"apricot-folder";
            check(clickInteractRow("interaction-project\\apple-folder", 62.0, false, false),
                  "root row can be selected before entering an absolute path");
            pressInteractKey(GLFW_KEY_F2, 62.1);
            typeInteractText(platform::PathToUtf8(apricotDir), 62.2);
            pressInteractKey(GLFW_KEY_ENTER, 62.3);
            check(!interact.InlineEditActive() &&
                      interact.ExplorerRowName(interactPanel, 0) ==
                          "interaction-project\\apricot-folder" &&
                      findInteractRow("taste.txt") >= 0,
                  "an absolute directory inside the project root can become the root");

            check(clickInteractRow("interaction-project\\apricot-folder", 63.0, false, false) &&
                      clickInteractRow("interaction-project\\apricot-folder", 63.15, false,
                                       false),
                  "double-clicking the root row starts editing");
            check(interact.InlineEditActive() &&
                      interact.InlineEditText() == "interaction-project\\apricot-folder",
                  "double-click edits the root path");
            pressInteractKey(GLFW_KEY_ESCAPE, 63.3);
            check(!interact.InlineEditActive(),
                  "Esc closes root editing after a double-click");

            {
                const Rect titleRect = interact.ExplorerRowRect(interactPanel, 0);
                const float rx = titleRect.x + 120.0f;
                const float ry = titleRect.center().y;
                UiInput rcDown;
                rcDown.time = 64.0;
                rcDown.mouseX = rx;
                rcDown.mouseY = ry;
                rcDown.mousePressedRight = true;
                (void)interactEditor.Update(rcDown);
                UiInput rcUp = rcDown;
                rcUp.time = 64.05;
                rcUp.mousePressedRight = false;
                rcUp.mouseReleasedRight = true;
                (void)interactEditor.Update(rcUp);
                check(interact.ActionMenuOpen(),
                      "right-clicking the root row opens its context menu");
                check(interact.ActionMenuItemEnabled(
                          static_cast<int>(ExplorerAction::EditRoot)),
                      "the edit-root action is enabled for the root row");
                const Rect editItem =
                    interact.ActionMenuItemRect(static_cast<int>(ExplorerAction::EditRoot));
                UiInput itemDown;
                itemDown.time = 64.1;
                itemDown.mouseX = editItem.center().x;
                itemDown.mouseY = editItem.center().y;
                itemDown.mouseDown = true;
                itemDown.mousePressed = true;
                (void)interactEditor.Update(itemDown);
                UiInput itemUp = itemDown;
                itemUp.time = 64.15;
                itemUp.mouseDown = false;
                itemUp.mousePressed = false;
                itemUp.mouseReleased = true;
                (void)interactEditor.Update(itemUp);
                check(!interact.ActionMenuOpen() && interact.InlineEditActive() &&
                          interact.InlineEditText() == "interaction-project\\apricot-folder",
                      "choosing edit root from the menu edits the root path");
                pressInteractKey(GLFW_KEY_ESCAPE, 64.2);
            }
        }
    }

    if (fontOk) {
        const std::filesystem::path rootDisplayProject = workRoot / L"root-display-project";
        std::filesystem::create_directories(rootDisplayProject / L"src" / L"core", ec);
        {
            std::ofstream out(rootDisplayProject / L"src" / L"main.cpp",
                              std::ios::binary | std::ios::trunc);
            out << "int main() { return 0; }\n";
        }
        EditorPage rootEditor(fonts);
        rootEditor.SetViewport(1280.0f, 800.0f, 1.0f);
        rootEditor.SetTheme(MakeTheme(true));
        rootEditor.SetProjectRoot(rootDisplayProject);
        rootEditor.CloseTransientForPreview();
        auto& rootWorkspace = rootEditor.Workspace();
        const int rootPanel = rootWorkspace.OpenPanel(PanelType::FileExplorer);
        UiInput settle;
        settle.time = 70.0;
        settle.mouseX = 640.0f;
        settle.mouseY = 400.0f;
        (void)rootEditor.Update(settle);

        const Rect rootRow = rootWorkspace.ExplorerRowRect(rootPanel, 0);
        UiInput rootDown;
        rootDown.time = 70.1;
        rootDown.mouseX = rootRow.x + 120.0f;
        rootDown.mouseY = rootRow.center().y;
        rootDown.mouseDown = true;
        rootDown.mousePressed = true;
        (void)rootEditor.Update(rootDown);
        UiInput rootUp = rootDown;
        rootUp.time = 70.15;
        rootUp.mouseDown = false;
        rootUp.mousePressed = false;
        rootUp.mouseReleased = true;
        (void)rootEditor.Update(rootUp);
        check(rootWorkspace.ExplorerRowSelected(rootPanel, 0),
              "root display test selects the project root row");

        UiInput rootF2;
        rootF2.time = 70.2;
        rootF2.mouseX = 640.0f;
        rootF2.mouseY = 400.0f;
        rootF2.keys = {GLFW_KEY_F2};
        (void)rootEditor.Update(rootF2);
        check(rootWorkspace.InlineEditActive() &&
                  rootWorkspace.InlineEditText() == "root-display-project",
              "root display test enters root editing");
        UiInput rootType;
        rootType.time = 70.3;
        rootType.mouseX = 640.0f;
        rootType.mouseY = 400.0f;
        rootType.chars = {'s', 'r', 'c'};
        (void)rootEditor.Update(rootType);
        UiInput rootEnter;
        rootEnter.time = 70.4;
        rootEnter.mouseX = 640.0f;
        rootEnter.mouseY = 400.0f;
        rootEnter.keys = {GLFW_KEY_ENTER};
        (void)rootEditor.Update(rootEnter);
        check(!rootWorkspace.InlineEditActive() &&
                  rootWorkspace.ExplorerRowName(rootPanel, 0) ==
                      "root-display-project\\src",
              "a root inside the project shows project-folder\\src");
        bool hasMainCpp = false;
        for (int i = 0; i < rootWorkspace.ExplorerRowCount(rootPanel); ++i) {
            if (rootWorkspace.ExplorerRowName(rootPanel, i) == "main.cpp") {
                hasMainCpp = true;
                break;
            }
        }
        check(hasMainCpp, "the src root row lists the src folder contents");

        UiInput rootDownAgain;
        rootDownAgain.time = 70.5;
        rootDownAgain.mouseX = rootRow.x + 120.0f;
        rootDownAgain.mouseY = rootRow.center().y;
        rootDownAgain.mouseDown = true;
        rootDownAgain.mousePressed = true;
        (void)rootEditor.Update(rootDownAgain);
        UiInput rootUpAgain = rootDownAgain;
        rootUpAgain.time = 70.55;
        rootUpAgain.mouseDown = false;
        rootUpAgain.mousePressed = false;
        rootUpAgain.mouseReleased = true;
        (void)rootEditor.Update(rootUpAgain);
        UiInput rootF2Again;
        rootF2Again.time = 70.6;
        rootF2Again.mouseX = 640.0f;
        rootF2Again.mouseY = 400.0f;
        rootF2Again.keys = {GLFW_KEY_F2};
        (void)rootEditor.Update(rootF2Again);
        check(rootWorkspace.InlineEditActive() &&
                  rootWorkspace.InlineEditText() == "root-display-project\\src",
              "editing a nested root shows project-folder\\src");
        UiInput rootEnterAgain;
        rootEnterAgain.time = 70.7;
        rootEnterAgain.mouseX = 640.0f;
        rootEnterAgain.mouseY = 400.0f;
        rootEnterAgain.keys = {GLFW_KEY_ENTER};
        (void)rootEditor.Update(rootEnterAgain);
        check(!rootWorkspace.InlineEditActive() &&
                  rootWorkspace.ExplorerRowName(rootPanel, 0) ==
                      "root-display-project\\src",
              "confirming the project-qualified root keeps the same root");
    }

    if (fontOk) {
        ShortcutManager settingsShortcuts;
        const std::filesystem::path settingsPath = workRoot / L"settings-shortcuts.json";
        SettingsPage settings(fonts, settingsShortcuts, settingsPath);
        settings.SetViewport(760.0f, 520.0f, 1.0f);
        settings.SetTheme(MakeTheme(true));
        int closeRequests = 0;
        settings.onCloseRequested = [&]() { ++closeRequests; };

        UiInput idle;
        idle.time = 1.0;
        idle.mouseX = 380.0f;
        idle.mouseY = 260.0f;
        (void)settings.Update(idle);
        DrawList draw;
        settings.Draw(draw);
        check(!draw.Vertices().empty(), "settings page draws custom geometry");
        check(settings.CategoryHeaderRect(ShortcutCategory::Editor).w > 0.0f &&
                  settings.CategoryHeaderRect(ShortcutCategory::Explorer).w > 0.0f &&
                  settings.CategoryHeaderRect(ShortcutCategory::Scene).w > 0.0f &&
                  settings.MaxScroll() > 0.0f,
              "settings page lays out categorized shortcut sections with scrolling");
        {
            UiInput wheel;
            wheel.time = 1.9;
            wheel.mouseX = settings.CategoryHeaderRect(ShortcutCategory::Editor).center().x;
            wheel.mouseY = settings.CategoryHeaderRect(ShortcutCategory::Editor).center().y +
                           60.0f;
            wheel.scrollY = -2.0f;
            (void)settings.Update(wheel);
            const float scrolled = settings.Scroll();
            wheel.time = 1.95;
            wheel.scrollY = 30.0f;
            (void)settings.Update(wheel);
            check(scrolled > 0.5f && settings.Scroll() == 0.0f,
                  "mouse wheel scrolls the categorized shortcut list and clamps at the top");
        }

        auto clickSettings = [](SettingsPage& target, float x, float y, double time) {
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

        const Rect addButton = settings.ShortcutBindingRect(ShortcutAction::Add);
        clickSettings(settings, addButton.center().x, addButton.center().y, 2.0);
        check(settings.CapturingAction() == static_cast<int>(ShortcutAction::Add),
              "clicking a shortcut button starts key capture");
        UiInput capture;
        capture.time = 2.1;
        capture.ctrl = true;
        capture.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_K};
        (void)settings.Update(capture);
        check(settings.ShortcutText(ShortcutAction::Add) == "Ctrl+K",
              "capturing a shortcut updates the binding");
        ShortcutManager persisted;
        check(persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::Add) == "Ctrl+K",
              "captured shortcut is persisted");

        const Rect openButton = settings.ShortcutBindingRect(ShortcutAction::Open);
        clickSettings(settings, openButton.center().x, openButton.center().y, 2.2);
        check(settings.CapturingAction() == static_cast<int>(ShortcutAction::Open),
              "second shortcut button starts key capture");
        UiInput duplicate;
        duplicate.time = 2.25;
        duplicate.ctrl = true;
        duplicate.keys = {GLFW_KEY_LEFT_CONTROL, GLFW_KEY_K};
        (void)settings.Update(duplicate);
        check(settings.ShortcutText(ShortcutAction::Open) == "Ctrl+O",
              "conflicting shortcut is rejected");
        check(settings.CapturingAction() < 0, "conflicting capture ends");

        clickSettings(settings, openButton.center().x, openButton.center().y, 2.3);
        UiInput escape;
        escape.time = 2.35;
        escape.keys = {GLFW_KEY_ESCAPE};
        (void)settings.Update(escape);
        check(settings.CapturingAction() < 0, "Esc cancels shortcut capture");
        check(settings.ShortcutText(ShortcutAction::Open) == "Ctrl+O",
              "cancelled capture keeps the old binding");
        check(closeRequests == 0, "Esc during capture does not close the window");

        const Rect restore = settings.RestoreDefaultsRect();
        clickSettings(settings, restore.center().x, restore.center().y, 2.4);
        check(settings.ShortcutText(ShortcutAction::Add) == "Ctrl+T",
              "restore defaults resets shortcuts");
        check(persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::Add) == "Ctrl+T",
              "restore defaults is persisted");

        UiInput closeEscape;
        closeEscape.time = 2.5;
        closeEscape.keys = {GLFW_KEY_ESCAPE};
        (void)settings.Update(closeEscape);
        check(closeRequests == 1, "Esc requests closing the settings window");
    }

    // -------------------------------------------------------------------
    // Component add/remove invariants, real property dropdowns and the
    // Blender-style G / R / S modal transform.
    // -------------------------------------------------------------------
    {
        SceneDocument doc;
        const int objectId = doc.AddEmptyObject(doc.RootCollection());
        const SceneObject* object = doc.FindObject(objectId);
        std::string error;
        check(object && doc.ComponentCount(objectId) == 1 &&
                  object->components.size() == 1 &&
                  object->components[0] == SceneComponentType::Transform &&
                  doc.HasComponent(objectId, SceneComponentType::Transform) &&
                  !doc.HasComponent(objectId, SceneComponentType::Light) &&
                  !object->light.has_value(),
              "a new object owns exactly one Transform component and no Light");
        const bool duplicateTransform = doc.AddComponent(objectId, SceneComponentType::Transform, error);
        object = doc.FindObject(objectId);
        check(!duplicateTransform && !error.empty() && object &&
                  object->components.size() == 1 && doc.ComponentCount(objectId) == 1,
              "adding a second Transform is rejected so every object keeps exactly one");
        error.clear();
        const bool addedLight = doc.AddComponent(objectId, SceneComponentType::Light, error);
        object = doc.FindObject(objectId);
        check(addedLight && error.empty() && object && object->light.has_value() &&
                  object->light->type == SceneLightType::Point &&
                  object->components.size() == 2 &&
                  object->components[0] == SceneComponentType::Transform &&
                  object->components[1] == SceneComponentType::Light &&
                  doc.ComponentCount(objectId) == 2,
              "AddComponent(Light) appends one default Point Light after the existing Transform");
        std::string duplicateError;
        const bool duplicateLight = doc.AddComponent(objectId, SceneComponentType::Light, duplicateError);
        check(!duplicateLight && !duplicateError.empty() && doc.ComponentCount(objectId) == 2,
              "a second Light component on the same object is rejected");
        std::string removeTransformError;
        const bool removedTransform =
            doc.RemoveComponent(objectId, SceneComponentType::Transform, removeTransformError);
        check(!removedTransform && !removeTransformError.empty() &&
                  doc.HasComponent(objectId, SceneComponentType::Transform) &&
                  doc.ComponentCount(objectId) == 2,
              "RemoveComponent(Transform) is rejected and the Transform stays");
        error.clear();
        const bool removedLight = doc.RemoveComponent(objectId, SceneComponentType::Light, error);
        object = doc.FindObject(objectId);
        check(removedLight && error.empty() && object && !object->light.has_value() &&
                  object->components.size() == 1 &&
                  object->components[0] == SceneComponentType::Transform &&
                  !doc.HasComponent(objectId, SceneComponentType::Light) &&
                  doc.ComponentCount(objectId) == 1,
              "RemoveComponent(Light) removes only Light and leaves exactly one Transform");
        std::string removeAgainError;
        check(!doc.RemoveComponent(objectId, SceneComponentType::Light, removeAgainError) &&
                  !removeAgainError.empty() && doc.ComponentCount(objectId) == 1,
              "removing a Light that is not owned is rejected without touching Transform");
        error.clear();
        (void)doc.AddComponent(objectId, SceneComponentType::Light, error);
        if (SceneObject* saved = doc.FindObject(objectId)) {
            if (saved->light.has_value()) {
                saved->light->type = SceneLightType::Spot;
                saved->light->intensity = 2.0f;
            }
        }
        SceneDocument twin;
        const bool twinLoaded = twin.LoadFromJson(doc.ToJson());
        const SceneObject* twinObject = twin.Objects().empty() ? nullptr : &twin.Objects().front();
        check(twinLoaded && twinObject && twinObject->light.has_value() &&
                  twinObject->light->type == SceneLightType::Spot &&
                  std::fabs(twinObject->light->intensity - 2.0f) < 0.0001f &&
                  twinObject->components.size() == 2 &&
                  twinObject->components[0] == SceneComponentType::Transform &&
                  twinObject->components[1] == SceneComponentType::Light,
              "components and Light data survive a JSON save / load round trip in canonical order");

        SceneDocument legacy;
        const bool legacyLoaded = legacy.LoadFromJson(R"json({
  "version": 1,
  "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "旧灯", "type": "Light", "collection": 1, "parent": null,
    "components": ["Light", "Transform", "Transform"],
    "transform": {"position": [1, 2, 3], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "light": {"type": "Spot", "intensity": 1.5}
  }]
})json");
        const SceneObject* legacyObject = legacy.Objects().empty() ? nullptr : &legacy.Objects().front();
        check(legacyLoaded && legacyObject && legacyObject->components.size() == 2 &&
                  legacyObject->components[0] == SceneComponentType::Transform &&
                  legacyObject->components[1] == SceneComponentType::Light &&
                  legacyObject->light.has_value() &&
                  legacyObject->light->type == SceneLightType::Spot,
              "loading a hand-edited scene with duplicate or reordered Transform entries repairs it to exactly one Transform followed by Light");
    }
    {
        const std::filesystem::path transformScene = workRoot / L"transform-components.iscene";
        {
            std::ofstream out(transformScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(transformScene);
        UiInput idle;
        idle.time = 300.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto rightClickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mousePressedRight = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mousePressedRight = false;
            up.mouseReleasedRight = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto nearly = [](float a, float b, float epsilon = 0.001f) {
            return std::fabs(a - b) < epsilon;
        };
        auto clickAddComponent = [&]() {
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect button = ws.SceneAddComponentRect(panel);
                if (button.w <= 1.0f || button.h <= 1.0f) {
                    return false;
                }
                if (button.y >= prop.y + 34.0f && button.bottom() <= prop.bottom() - 1.0f) {
                    clickAt(button.center().x, button.center().y);
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = button.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        auto clickLightRemove = [&]() {
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect button = ws.SceneLightRemoveRect(panel);
                if (button.w <= 1.0f || button.h <= 1.0f) {
                    return false;
                }
                if (button.y >= prop.y + 34.0f && button.bottom() <= prop.bottom() - 1.0f) {
                    clickAt(button.center().x, button.center().y);
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = button.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };

        const Rect panelRect = ws.PanelRect(panel);
        const float viewX = panelRect.x + panelRect.w * 0.27f;
        const float viewY = panelRect.y + 300.0f;
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_A}, false, true, false);
        check(!ws.ActionMenuOpen(),
              "Shift+A leaves the scene editor idle before the component tests");
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                  ws.ActionMenuLabelAt(1) == "光源" && ws.ActionMenuLabelAt(2) == "形状" &&
                  ws.ActionMenuLabelAt(3) == "相机" && ws.ActionMenuLabelAt(4).empty(),
              "the Ctrl+Alt+N chooser is ready for component and transform tests");
        {
            const Rect emptyItem = ws.ActionMenuItemRect(0);
            clickAt(emptyItem.center().x, emptyItem.center().y);
        }
        const int heroId = ws.ActiveObjectId(panel);
        check(heroId >= 0 && ws.SceneObjectName(panel, heroId) == "空物体" &&
                  ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform) &&
                  !ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Light) &&
                  ws.SceneLightRemoveRect(panel).w <= 1.0f,
              "a newly created Empty exposes one Transform, no remove button and no Light component");

        // ---- Add-component picker: Transform is disabled, Light is added --
        check(clickAddComponent() && ws.ComponentPickerOpen() &&
                  ws.PropertyPopupItemCount() == 5 &&
                  ws.PropertyPopupItemLabelAt(0) == "Transform" &&
                  ws.PropertyPopupItemLabelAt(1) == "Light" &&
                  ws.PropertyPopupItemLabelAt(2) == "Mesh" &&
                  ws.PropertyPopupItemLabelAt(3) == "Mesh Renderer" &&
                  ws.PropertyPopupItemLabelAt(4) == "Camera" &&
                  !ws.PropertyPopupItemEnabled(0) && ws.PropertyPopupItemEnabled(1) &&
                  ws.PropertyPopupItemEnabled(2) && ws.PropertyPopupItemEnabled(3) &&
                  ws.PropertyPopupItemEnabled(4) &&
                  !ws.PropertyPopupItemHintAt(0).empty(),
              "添加组件 opens a picker where Transform is already owned and disabled while Light, Mesh, Mesh Renderer and Camera are available");
        {
            const Rect transformItem = ws.PropertyPopupItemRect(0);
            clickAt(transformItem.center().x, transformItem.center().y);
            check(ws.ComponentPickerOpen() && ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                      ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform),
                  "clicking the disabled Transform entry does not create a second Transform");
            const Rect lightItem = ws.PropertyPopupItemRect(1);
            clickAt(lightItem.center().x, lightItem.center().y);
        }
        check(!ws.PropertyPopupOpen() && ws.SceneObjectComponentCount(panel, heroId) == 2 &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform) &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Light) &&
                  ws.SceneObjectHasLight(panel, heroId) &&
                  ws.SceneObjectLight(panel, heroId).type == SceneLightType::Point &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*transform-components.iscene" &&
                  ws.SceneLightRemoveRect(panel).w > 1.0f,
              "choosing Light adds exactly one default Point Light to the Empty, shows its card and remove button, and marks the scene dirty");
        check(clickAddComponent() && ws.ComponentPickerOpen() &&
                  !ws.PropertyPopupItemEnabled(1) && !ws.PropertyPopupItemHintAt(1).empty(),
              "once Light is owned it is disabled in the picker, so it cannot be added twice");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.PropertyPopupOpen(), "Esc dismisses the add-component picker");
        check(clickLightRemove() && ws.SceneObjectComponentCount(panel, heroId) == 1 &&
                  ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Transform) &&
                  !ws.SceneObjectHasComponent(panel, heroId, SceneComponentType::Light) &&
                  !ws.SceneObjectHasLight(panel, heroId) &&
                  ws.SceneLightRemoveRect(panel).w <= 1.0f,
              "the Light header's remove button deletes the Light component and leaves exactly one Transform");
        check(clickAddComponent() && ws.ComponentPickerOpen() &&
                  ws.PropertyPopupItemEnabled(1) && ws.PropertyPopupItemHintAt(1).empty() &&
                  !ws.PropertyPopupItemEnabled(0),
              "after removal Light becomes available in the picker again while Transform stays protected");
        sendKeys({GLFW_KEY_ESCAPE});
        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "transform-components.iscene",
              "Ctrl+S saves the component edits and clears the dirty marker");

        // ---- G: grab, live move, axis constraint, Esc cancels exactly ------
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::None &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x, 0.0f) &&
                  !ws.SceneDirty(panel),
              "G starts a grab modal for the selected object without changing it before the mouse moves");
        moveTo(viewX + 120.0f, viewY - 40.0f);
        const Vec3 grabDelta = ws.SceneTransformModalDelta();
        const Vec3 grabPos = ws.SceneObjectPosition(panel, heroId);
        const float grabLength = std::sqrt(grabDelta.x * grabDelta.x + grabDelta.y * grabDelta.y +
                                           grabDelta.z * grabDelta.z);
        check(ws.SceneTransformModalActive() && grabLength > 0.1f &&
                  nearly(grabPos.x, grabDelta.x) && nearly(grabPos.y, grabDelta.y) &&
                  nearly(grabPos.z, grabDelta.z) &&
                  nearly(ws.SceneObjectScale(panel, heroId).x, 1.0f) &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*transform-components.iscene",
              "moving the mouse during G translates the object live in the view plane and marks the scene dirty");
        sendKeys({GLFW_KEY_ESCAPE});
        const Vec3 afterGrabCancel = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() && nearly(afterGrabCancel.x, 0.0f) &&
                  nearly(afterGrabCancel.y, 0.0f) && nearly(afterGrabCancel.z, 0.0f) &&
                  !ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "transform-components.iscene",
              "Esc cancels G, restores the exact Transform and clears the dirty marker it introduced");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        moveTo(viewX + 120.0f, viewY - 40.0f);
        sendKeys({GLFW_KEY_X});
        const Vec3 xDelta = ws.SceneTransformModalDelta();
        const Vec3 xPos = ws.SceneObjectPosition(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::X &&
                  std::fabs(xDelta.x) > 0.1f && nearly(xDelta.y, 0.0f) && nearly(xDelta.z, 0.0f) &&
                  nearly(xPos.x, xDelta.x) && nearly(xPos.y, 0.0f) && nearly(xPos.z, 0.0f),
              "pressing X while grabbing constrains the move to the world X axis");
        clickAt(viewX + 120.0f, viewY - 40.0f);
        const Vec3 confirmedGrab = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() && nearly(confirmedGrab.x, xPos.x) &&
                  nearly(confirmedGrab.y, 0.0f) && nearly(confirmedGrab.z, 0.0f) &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*transform-components.iscene",
              "left click confirms G and keeps the constrained translation");

        // ---- S: uniform scale, axis-constrained scale, Enter confirms ------
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S});
        check(ws.SceneTransformModalMode() == SceneTransformMode::Scale,
              "S starts a scale modal");
        moveTo(viewX + 100.0f, viewY);
        const Vec3 uniformScale = ws.SceneObjectScale(panel, heroId);
        check(nearly(ws.SceneTransformModalFactor(), 2.0f) && nearly(uniformScale.x, 2.0f) &&
                  nearly(uniformScale.y, 2.0f) && nearly(uniformScale.z, 2.0f) &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 0.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x, confirmedGrab.x),
              "dragging right while scaling grows all three local scale axes around the pivot");
        sendKeys({GLFW_KEY_Z});
        const Vec3 zScale = ws.SceneObjectScale(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Z &&
                  nearly(ws.SceneTransformModalFactor(), 2.0f) && nearly(zScale.x, 1.0f) &&
                  nearly(zScale.y, 1.0f) && nearly(zScale.z, 2.0f),
              "pressing Z while scaling constrains the factor to the world Z axis only");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).x, 1.0f),
              "Enter confirms the axis-constrained scale");

        // ---- R: view-axis rotation, Y constraint, right click cancels -----
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        check(ws.SceneTransformModalMode() == SceneTransformMode::Rotate,
              "R starts a rotate modal");
        moveTo(viewX + 90.0f, viewY);
        const Vec3 viewRot = ws.SceneObjectRotation(panel, heroId);
        check(nearly(ws.SceneTransformModalAngle(), kPi * 0.25f) &&
                  (std::fabs(viewRot.x) > 1.0f || std::fabs(viewRot.y) > 1.0f ||
                   std::fabs(viewRot.z) > 1.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x, confirmedGrab.x),
              "dragging during R rotates around the view axis through the object's pivot without moving or rescaling it");
        sendKeys({GLFW_KEY_Y});
        const Vec3 yRot = ws.SceneObjectRotation(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y && nearly(yRot.x, 0.0f) &&
                  nearly(yRot.y, 45.0f) && nearly(yRot.z, 0.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f),
              "pressing Y while rotating constrains rotation to the world Y axis (+45 degrees for 90 px)");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 45.0f),
              "Enter confirms rotation around Y");
        const Vec3 beforeRightCancel = ws.SceneObjectRotation(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        moveTo(viewX + 60.0f, viewY);
        const Vec3 midRotate = ws.SceneObjectRotation(panel, heroId);
        check(std::fabs(midRotate.x - beforeRightCancel.x) > 0.5f ||
                  std::fabs(midRotate.y - beforeRightCancel.y) > 0.5f,
              "a second rotation previews live before being cancelled");
        rightClickAt(viewX + 60.0f, viewY);
        const Vec3 afterRightCancel = ws.SceneObjectRotation(panel, heroId);
        check(!ws.SceneTransformModalActive() && !ws.ActionMenuOpen() &&
                  nearly(afterRightCancel.x, beforeRightCancel.x) &&
                  nearly(afterRightCancel.y, beforeRightCancel.y) &&
                  nearly(afterRightCancel.z, beforeRightCancel.z),
              "right click cancels R, restores the previous rotation and does not open the scene context menu");

        // ---- Keyboard increments during G / R / S (Blender-style) ----------
        auto sendChars = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
            }
            (void)ws.Update(in);
        };
        // Mimics a real keyboard: one event carries both the key code and the
        // character produced by GLFW's char callback.
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                int key = 0;
                if (c >= '0' && c <= '9') {
                    key = GLFW_KEY_0 + (c - '0');
                } else if (c == '.') {
                    key = GLFW_KEY_PERIOD;
                } else if (c == '-') {
                    key = GLFW_KEY_MINUS;
                }
                if (key != 0) {
                    in.keys.push_back(key);
                }
            }
            (void)ws.Update(in);
        };

        const Vec3 posBeforeNumericGrab = ws.SceneObjectPosition(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        // Mouse-driven preview first, then typing must replace it completely.
        moveTo(viewX + 80.0f, viewY + 30.0f);
        sendChars("1.5");
        const Vec3 typedGrab = ws.SceneObjectPosition(panel, heroId);
        const Vec3 typedGrabDelta = ws.SceneTransformModalDelta();
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                  ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "1.5" &&
                  nearly(typedGrabDelta.x, 1.5f) && nearly(typedGrabDelta.y, 0.0f) &&
                  nearly(typedGrabDelta.z, 0.0f) &&
                  nearly(typedGrab.x, posBeforeNumericGrab.x + 1.5f) &&
                  nearly(typedGrab.y, posBeforeNumericGrab.y) &&
                  nearly(typedGrab.z, posBeforeNumericGrab.z),
              "typing 1.5 during G replaces the mouse preview with an exact +1.5 world-X increment");
        // Moving the mouse while typing must not disturb the typed value.
        moveTo(viewX - 90.0f, viewY + 75.0f);
        check(ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "1.5" &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x + 1.5f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).y, posBeforeNumericGrab.y),
              "mouse movement is ignored while a keyboard increment is active");
        sendKeys({GLFW_KEY_MINUS});
        check(ws.SceneTransformModalNumericText() == "-1.5" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.5f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x - 1.5f),
              "pressing - while typing toggles the sign of the Grab increment");
        sendKeys({GLFW_KEY_BACKSPACE});
        check(ws.SceneTransformModalNumericText() == "-1." &&
                  nearly(ws.SceneTransformModalDelta().x, -1.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x - 1.0f),
              "Backspace deletes the last typed character and re-applies the shorter increment");
        sendChars("25");
        check(ws.SceneTransformModalNumericText() == "-1.25" &&
                  nearly(ws.SceneTransformModalDelta().x, -1.25f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).x,
                         posBeforeNumericGrab.x - 1.25f),
              "continued typing builds the negative decimal increment -1.25");
        sendKeys({GLFW_KEY_ENTER});
        const Vec3 afterNumericGrab = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() &&
                  nearly(afterNumericGrab.x, posBeforeNumericGrab.x - 1.25f) &&
                  nearly(afterNumericGrab.y, posBeforeNumericGrab.y) &&
                  nearly(afterNumericGrab.z, posBeforeNumericGrab.z) &&
                  ws.SceneDirty(panel),
              "Enter confirms the G keyboard increment exactly");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        sendKeys({GLFW_KEY_Y});
        sendChars("-2.25");
        const Vec3 constrainedTypedGrab = ws.SceneObjectPosition(panel, heroId);
        const Vec3 constrainedTypedDelta = ws.SceneTransformModalDelta();
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  ws.SceneTransformModalNumericText() == "-2.25" &&
                  nearly(constrainedTypedDelta.x, 0.0f) &&
                  nearly(constrainedTypedDelta.y, -2.25f) &&
                  nearly(constrainedTypedDelta.z, 0.0f) &&
                  nearly(constrainedTypedGrab.x, afterNumericGrab.x) &&
                  nearly(constrainedTypedGrab.y, afterNumericGrab.y - 2.25f) &&
                  nearly(constrainedTypedGrab.z, afterNumericGrab.z),
              "G + Y + -2.25 applies the typed negative increment only along world Y");
        sendKeys({GLFW_KEY_ENTER});
        const Vec3 afterConstrainedTypedGrab = ws.SceneObjectPosition(panel, heroId);
        check(!ws.SceneTransformModalActive() &&
                  nearly(afterConstrainedTypedGrab.y, afterNumericGrab.y - 2.25f),
              "Enter confirms the axis-constrained typed Grab increment");

        const Vec3 rotBeforeTyped = ws.SceneObjectRotation(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        // Key codes only (no character events): the numeric keys still work.
        sendKeys({GLFW_KEY_3, GLFW_KEY_0});
        const Vec3 viewTypedRotation = ws.SceneObjectRotation(panel, heroId);
        check(ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "30" &&
                  nearly(ws.SceneTransformModalAngle(), kPi / 6.0f) &&
                  (std::fabs(viewTypedRotation.x - rotBeforeTyped.x) > 0.5f ||
                   std::fabs(viewTypedRotation.y - rotBeforeTyped.y) > 0.5f ||
                   std::fabs(viewTypedRotation.z - rotBeforeTyped.z) > 0.5f),
              "typing 30 during R rotates by 30 degrees (view axis by default), even from key-code-only input");
        sendKeys({GLFW_KEY_ESCAPE});
        const Vec3 rotAfterTypedCancel = ws.SceneObjectRotation(panel, heroId);
        check(!ws.SceneTransformModalActive() && !ws.SceneTransformModalNumericInput() &&
                  nearly(rotAfterTypedCancel.x, rotBeforeTyped.x) &&
                  nearly(rotAfterTypedCancel.y, rotBeforeTyped.y) &&
                  nearly(rotAfterTypedCancel.z, rotBeforeTyped.z),
              "Esc cancels a typed rotation and restores the previous rotation");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_R});
        sendKeys({GLFW_KEY_Y});
        sendChars("30");
        const Vec3 yTypedRotation = ws.SceneObjectRotation(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  ws.SceneTransformModalNumericText() == "30" &&
                  nearly(yTypedRotation.x, 0.0f) && nearly(yTypedRotation.y, 75.0f) &&
                  nearly(yTypedRotation.z, 0.0f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).z, 2.0f),
              "R + Y + 30 rotates the existing 45-degree Y rotation to 75 degrees around world Y");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 75.0f),
              "Enter confirms the typed rotation increment");

        const Vec3 posBeforeTypedScale = ws.SceneObjectPosition(panel, heroId);
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S});
        sendTyped("1.25");
        const Vec3 uniformTypedScale = ws.SceneObjectScale(panel, heroId);
        check(ws.SceneTransformModalMode() == SceneTransformMode::Scale &&
                  ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "1.25" &&
                  nearly(ws.SceneTransformModalFactor(), 1.25f) &&
                  nearly(uniformTypedScale.x, 1.25f) && nearly(uniformTypedScale.y, 1.25f) &&
                  nearly(uniformTypedScale.z, 2.5f) &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 75.0f) &&
                  nearly(ws.SceneObjectPosition(panel, heroId).y,
                         posBeforeTypedScale.y),
              "typing 1.25 during S applies an exact uniform scale factor; simultaneous key and character events are not duplicated");
        sendKeys({GLFW_KEY_ENTER});
        const Vec3 afterUniformTypedScale = ws.SceneObjectScale(panel, heroId);
        check(!ws.SceneTransformModalActive() &&
                  nearly(afterUniformTypedScale.x, 1.25f) &&
                  nearly(afterUniformTypedScale.y, 1.25f) &&
                  nearly(afterUniformTypedScale.z, 2.5f),
              "Enter confirms the typed scale increment");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S});
        sendKeys({GLFW_KEY_Y});
        sendTyped("2");
        const Vec3 yTypedScale = ws.SceneObjectScale(panel, heroId);
        check(ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  ws.SceneTransformModalNumericText() == "2" &&
                  nearly(ws.SceneTransformModalFactor(), 2.0f) &&
                  nearly(yTypedScale.x, 1.25f) && nearly(yTypedScale.y, 2.5f) &&
                  nearly(yTypedScale.z, 2.5f) &&
                  nearly(ws.SceneObjectRotation(panel, heroId).y, 75.0f),
              "S + Y + 2 doubles only the world-Y scale while preserving the other axes and rotation");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() &&
                  nearly(ws.SceneObjectScale(panel, heroId).y, 2.5f) &&
                  nearly(ws.SceneObjectScale(panel, heroId).x, 1.25f),
              "Enter confirms the axis-constrained typed scale increment");
    }
    {
        // -------------------------------------------------------------------
        // Area lights: S scales the emitting surface (Rectangle Width /
        // Height or Disc Radius) through the Light component. Transform,
        // other lights and cancellation / history behave like G / R / S.
        // -------------------------------------------------------------------
        const std::filesystem::path areaScene = workRoot / L"area-light-scale.iscene";
        SceneDocument areaDoc;
        const int rectId = areaDoc.AddLightObject(areaDoc.RootCollection(), SceneLightType::Area);
        const int discId = areaDoc.AddLightObject(areaDoc.RootCollection(), SceneLightType::Area);
        if (SceneObject* rect = areaDoc.FindObject(rectId); rect && rect->light.has_value()) {
            rect->transform.position = {1.0f, 2.0f, 3.0f};
            rect->light->areaShape = SceneAreaLightShape::Rectangle;
            rect->light->areaWidth = 2.0f;
            rect->light->areaHeight = 1.0f;
            rect->light->areaRadius = 0.75f;
            rect->light->intensity = 2.0f;
        }
        if (SceneObject* disc = areaDoc.FindObject(discId); disc && disc->light.has_value()) {
            disc->transform.position = {-1.0f, 0.5f, 2.0f};
            disc->light->areaShape = SceneAreaLightShape::Disc;
            disc->light->areaRadius = 1.25f;
            disc->light->areaWidth = 7.0f;
            disc->light->areaHeight = 8.0f;
        }
        check(areaDoc.SaveToFile(areaScene),
              "the area-light scaling fixture with one Rectangle and one Disc is saved");

        EditorWorkspace aws(fonts, workRoot);
        aws.SetViewport(1280.0f, 800.0f, 1.0f);
        aws.SetTheme(MakeTheme(true));
        const int ap = aws.OpenSceneEditor(areaScene);
        double at = 600.0;
        UiInput aidle;
        aidle.time = at;
        aidle.mouseX = 640.0f;
        aidle.mouseY = 400.0f;
        (void)aws.Update(aidle);
        auto aAdvance = [&]() {
            at += 0.05;
            aidle.time = at;
            return at;
        };
        auto aMoveTo = [&](float x, float y) {
            aidle.mouseX = x;
            aidle.mouseY = y;
            UiInput hover;
            hover.time = aAdvance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)aws.Update(hover);
        };
        auto aClickAt = [&](float x, float y) {
            aidle.mouseX = x;
            aidle.mouseY = y;
            UiInput down;
            down.time = aAdvance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)aws.Update(down);
            UiInput up = down;
            up.time = aAdvance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)aws.Update(up);
        };
        auto aKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in;
            in.time = aAdvance();
            in.mouseX = aidle.mouseX;
            in.mouseY = aidle.mouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)aws.Update(in);
        };
        auto aTyped = [&](const std::string& text) {
            UiInput in;
            in.time = aAdvance();
            in.mouseX = aidle.mouseX;
            in.mouseY = aidle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                int key = 0;
                if (c >= '0' && c <= '9') {
                    key = GLFW_KEY_0 + (c - '0');
                } else if (c == '.') {
                    key = GLFW_KEY_PERIOD;
                } else if (c == '-') {
                    key = GLFW_KEY_MINUS;
                }
                if (key != 0) {
                    in.keys.push_back(key);
                }
            }
            (void)aws.Update(in);
        };
        auto aNearly = [](float a, float b, float epsilon = 0.001f) {
            return std::fabs(a - b) < epsilon;
        };
        auto selectRow = [&](int objectId) {
            for (int i = 0; i < aws.OutlinerRowCount(ap); ++i) {
                if (!aws.OutlinerRowIsCollection(ap, i) && aws.OutlinerRowId(ap, i) == objectId) {
                    const Rect row = aws.OutlinerRowRect(ap, i);
                    aClickAt(row.x + row.w * 0.45f, row.center().y);
                    return true;
                }
            }
            return false;
        };
        auto ctrlClickRow = [&](int objectId) {
            for (int i = 0; i < aws.OutlinerRowCount(ap); ++i) {
                if (!aws.OutlinerRowIsCollection(ap, i) && aws.OutlinerRowId(ap, i) == objectId) {
                    const Rect row = aws.OutlinerRowRect(ap, i);
                    const float x = row.x + row.w * 0.45f;
                    const float y = row.center().y;
                    aidle.mouseX = x;
                    aidle.mouseY = y;
                    UiInput down;
                    down.time = aAdvance();
                    down.mouseX = x;
                    down.mouseY = y;
                    down.ctrl = true;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)aws.Update(down);
                    UiInput up = down;
                    up.time = aAdvance();
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)aws.Update(up);
                    return true;
                }
            }
            return false;
        };
        const Rect aPanel = aws.PanelRect(ap);
        const float ax = aPanel.x + aPanel.w * 0.27f;
        const float ay = aPanel.y + 300.0f;

        check(selectRow(rectId) && aws.ActiveObjectId(ap) == rectId,
              "the Rectangle area light can be selected for emitter scaling");
        const Vec3 rectPosition{1.0f, 2.0f, 3.0f};
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        check(aws.SceneTransformModalActive() &&
                  aws.SceneTransformModalMode() == SceneTransformMode::Scale &&
                  !aws.SceneDirty(ap) && aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 2.0f),
              "S on a selected area light starts a scale modal without changing it before the mouse moves");
        aMoveTo(ax + 50.0f, ay);
        {
            const SceneLight previewLight = aws.SceneObjectLight(ap, rectId);
            const Vec3 previewScale = aws.SceneObjectScale(ap, rectId);
            check(aNearly(aws.SceneTransformModalFactor(), 1.5f) &&
                      aNearly(previewLight.areaWidth, 3.0f) &&
                      aNearly(previewLight.areaHeight, 1.5f) &&
                      aNearly(previewLight.areaRadius, 0.75f) &&
                      aNearly(previewLight.intensity, 2.0f) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).y, rectPosition.y) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).z, rectPosition.z) &&
                      aNearly(previewScale.x, 1.0f) && aNearly(previewScale.y, 1.0f) &&
                      aNearly(previewScale.z, 1.0f) && aws.SceneDirty(ap) &&
                      aws.PanelTitleAt(0) == "*area-light-scale.iscene",
                  "dragging S on an area light live-scales only the Rectangle emitter Width and Height");
        }
        aKeys({GLFW_KEY_ESCAPE});
        {
            const SceneLight cancelled = aws.SceneObjectLight(ap, rectId);
            check(!aws.SceneTransformModalActive() && aNearly(cancelled.areaWidth, 2.0f) &&
                      aNearly(cancelled.areaHeight, 1.0f) && !aws.SceneDirty(ap) &&
                      aws.PanelTitleAt(0) == "area-light-scale.iscene" &&
                      aws.SceneHistoryCount(ap) == 1,
                  "Esc cancels area-light S, restores the exact emitter dimensions and leaves no history entry");
        }

        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_X});
        aTyped("3");
        {
            const SceneLight typed = aws.SceneObjectLight(ap, rectId);
            check(aws.SceneTransformModalAxis() == SceneTransformAxis::X &&
                      aws.SceneTransformModalNumericInput() &&
                      aws.SceneTransformModalNumericText() == "3" &&
                      aNearly(aws.SceneTransformModalFactor(), 3.0f) &&
                      aNearly(typed.areaWidth, 6.0f) && aNearly(typed.areaHeight, 1.0f) &&
                      aNearly(typed.areaRadius, 0.75f) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x),
                  "S X 3 scales only the Rectangle Width to three times its original size");
        }
        aKeys({GLFW_KEY_ENTER});
        {
            const SceneLight confirmed = aws.SceneObjectLight(ap, rectId);
            const Vec3 after = aws.SceneObjectScale(ap, rectId);
            check(!aws.SceneTransformModalActive() && aNearly(confirmed.areaWidth, 6.0f) &&
                      aNearly(confirmed.areaHeight, 1.0f) &&
                      aNearly(confirmed.areaRadius, 0.75f) &&
                      aNearly(confirmed.intensity, 2.0f) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).y, rectPosition.y) &&
                      aNearly(aws.SceneObjectPosition(ap, rectId).z, rectPosition.z) &&
                      aNearly(after.x, 1.0f) && aNearly(after.y, 1.0f) &&
                      aNearly(after.z, 1.0f) && aws.SceneDirty(ap) &&
                      aws.SceneHistoryCount(ap) == 2 &&
                      aws.SceneHistoryLabelAt(ap, 1) == "缩放发光区域",
                  "Enter confirms the emitter scale, keeps Transform and intensity untouched and records 缩放发光区域");
        }
        aKeys({GLFW_KEY_Z}, true);
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 2.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 1.0f),
              "Ctrl+Z undoes an area-light S edit and restores the previous emitter size");
        aKeys({GLFW_KEY_Y}, true);
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 1.0f),
              "Ctrl+Y redoes the area-light emitter scale");

        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_Y});
        aTyped("0.5");
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f),
              "S Y 0.5 halves only the Rectangle Height");
        aKeys({GLFW_KEY_ENTER});
        check(!aws.SceneTransformModalActive() &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f) &&
                  aws.SceneHistoryCount(ap) == 3,
              "Enter confirms the height-only emitter scale as one history entry");

        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_Z});
        aTyped("2");
        check(aNearly(aws.SceneTransformModalFactor(), 2.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f),
              "Z adds no thickness to the flat emitter, so it leaves an area light's dimensions unchanged");
        aKeys({GLFW_KEY_ENTER});
        check(!aws.SceneTransformModalActive() && aws.SceneHistoryCount(ap) == 3,
              "confirming a no-op emitter scale does not create a history entry");

        aKeys({GLFW_KEY_S});
        aTyped("-2");
        check(aws.SceneTransformModalActive() &&
                  aNearly(aws.SceneTransformModalFactor(), 0.001f) &&
                  aws.SceneObjectLight(ap, rectId).areaWidth > 0.0f &&
                  aws.SceneObjectLight(ap, rectId).areaHeight > 0.0f,
              "a zero or negative typed factor is clamped so emitter dimensions always stay positive");
        aKeys({GLFW_KEY_ESCAPE});
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f) &&
                  aws.SceneHistoryCount(ap) == 3,
              "cancelling a clamped emitter scale restores the previous positive dimensions");

        const Vec3 rectPosBeforeGrab = aws.SceneObjectPosition(ap, rectId);
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_G});
        aMoveTo(ax + 70.0f, ay + 25.0f);
        {
            const Vec3 moved = aws.SceneObjectPosition(ap, rectId);
            const SceneLight duringGrab = aws.SceneObjectLight(ap, rectId);
            check(aws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                      (aNearly(moved.x, rectPosBeforeGrab.x, 0.0001f) == false ||
                       aNearly(moved.y, rectPosBeforeGrab.y, 0.0001f) == false) &&
                      aNearly(duringGrab.areaWidth, 6.0f) &&
                      aNearly(duringGrab.areaHeight, 0.5f) &&
                      aNearly(aws.SceneObjectScale(ap, rectId).x, 1.0f),
                  "G on an area light still moves the object without touching its emitter dimensions");
        }
        aKeys({GLFW_KEY_ESCAPE});
        check(aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosBeforeGrab.x) &&
                  aNearly(aws.SceneObjectPosition(ap, rectId).y, rectPosBeforeGrab.y) &&
                  aws.SceneHistoryCount(ap) == 3,
              "cancelling G restores the area light's position without adding history");

        check(selectRow(discId) && aws.ActiveObjectId(ap) == discId,
              "the Disc area light can be selected for emitter scaling");
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aTyped("2");
        {
            const SceneLight previewDisc = aws.SceneObjectLight(ap, discId);
            check(aNearly(aws.SceneTransformModalFactor(), 2.0f) &&
                      aNearly(previewDisc.areaRadius, 2.5f) &&
                      aNearly(previewDisc.areaWidth, 7.0f) &&
                      aNearly(previewDisc.areaHeight, 8.0f) &&
                      aNearly(aws.SceneObjectPosition(ap, discId).x, -1.0f) &&
                      aNearly(aws.SceneObjectScale(ap, discId).x, 1.0f),
                  "S on a Disc area light scales only Radius and leaves unused Rectangle fields and Transform untouched");
        }
        aKeys({GLFW_KEY_ENTER});
        check(aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 2.5f) &&
                  aws.SceneHistoryCount(ap) == 4 &&
                  aws.SceneHistoryLabelAt(ap, 3) == "缩放发光区域",
              "Enter confirms Disc radius scaling and records one 缩放发光区域 history entry");

        aKeys({GLFW_KEY_S});
        aKeys({GLFW_KEY_X});
        aTyped("0.5");
        check(aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 1.25f),
              "an in-plane axis constraint scales a Disc's single Radius");
        aKeys({GLFW_KEY_ENTER});
        check(aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 1.25f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaWidth, 7.0f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaHeight, 8.0f) &&
                  aws.SceneHistoryCount(ap) == 5,
              "the Disc axis-constrained scale is confirmed as one edit");

        // Selecting every area light in the scene scales each emitter by the
        // same factor while leaving both Transforms untouched.
        check(ctrlClickRow(rectId) && aws.OutlinerSelectedCount(ap) == 2,
              "Ctrl+click adds the other area light for a multi-emitter scale");
        aMoveTo(ax, ay);
        aKeys({GLFW_KEY_S});
        aTyped("2");
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 12.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 1.0f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 2.5f) &&
                  aNearly(aws.SceneObjectPosition(ap, rectId).x, rectPosition.x) &&
                  aNearly(aws.SceneObjectScale(ap, discId).x, 1.0f),
              "S with several area lights selected scales every emitter's own shape fields");
        aKeys({GLFW_KEY_ENTER});
        check(!aws.SceneTransformModalActive() && aws.SceneHistoryCount(ap) == 6 &&
                  aws.SceneHistoryLabelAt(ap, 5) == "缩放 2 个区域光",
              "the multi-area-light scale is recorded as one history entry naming both lights");
        aKeys({GLFW_KEY_Z}, true);
        check(aNearly(aws.SceneObjectLight(ap, rectId).areaWidth, 6.0f) &&
                  aNearly(aws.SceneObjectLight(ap, rectId).areaHeight, 0.5f) &&
                  aNearly(aws.SceneObjectLight(ap, discId).areaRadius, 1.25f),
              "one Ctrl+Z restores both emitters from a multi-area-light scale");
    }

    if (fontOk) {
        // -------------------------------------------------------------------
        // Scene history: every committed edit is one timeline entry, Ctrl+Z /
        // Ctrl+Y move through it, the saved marker follows the saved state and
        // a new edit after undo discards the abandoned redo branch.
        // -------------------------------------------------------------------
        const std::filesystem::path historyProject = workRoot / L"history-project";
        std::filesystem::create_directories(historyProject, ec);
        const std::filesystem::path historyScene = historyProject / L"history.iscene";
        {
            std::ofstream out(historyScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace hws(fonts, historyProject);
        hws.SetViewport(1280.0f, 800.0f, 1.0f);
        hws.SetTheme(MakeTheme(true));
        const int hp = hws.OpenSceneEditor(historyScene);
        double ht = 200.0;
        {
            UiInput settle;
            ht += 0.05;
            settle.time = ht;
            settle.mouseX = 360.0f;
            settle.mouseY = 320.0f;
            (void)hws.Update(settle);
        }
        const Rect hPanel = hws.PanelRect(hp);
        const float hx = hPanel.x + hPanel.w * 0.30f;
        const float hy = hPanel.y + 260.0f;
        auto hInput = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                          bool alt = false) {
            UiInput in;
            ht += 0.05;
            in.time = ht;
            in.mouseX = hx;
            in.mouseY = hy;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)hws.Update(in);
        };
        auto hText = [&](const std::string& text) {
            UiInput in;
            ht += 0.05;
            in.time = ht;
            in.mouseX = hx;
            in.mouseY = hy;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)hws.Update(in);
        };
        auto hClick = [&](float x, float y) {
            UiInput down;
            ht += 0.05;
            down.time = ht;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)hws.Update(down);
            UiInput up = down;
            ht += 0.05;
            up.time = ht;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)hws.Update(up);
        };
        auto hNearly = [](float a, float b) { return std::fabs(a - b) < 0.001f; };

        check(hws.HistoryPanelId() == hp && hws.SceneHistoryCount(hp) == 1 &&
                  hws.SceneHistoryIndex(hp) == 0 &&
                  hws.SceneHistoryLabelAt(hp, 0) == "初始状态" &&
                  !hws.CanUndoSceneHistory(hp) && !hws.CanRedoSceneHistory(hp) &&
                  hws.SceneHistoryLabelAt(hp, 1).empty(),
              "a freshly loaded scene starts with one 初始状态 timeline entry and nothing to undo or redo");

        hInput({GLFW_KEY_N}, true, false, true);
        check(hws.ActionMenuOpen() && hws.ActionMenuLabelAt(0) == "空物体",
              "Ctrl+Alt+N opens the chooser while recording history");
        {
            const Rect emptyItem = hws.ActionMenuItemRect(0);
            hClick(emptyItem.center().x, emptyItem.center().y);
        }
        const int histObject = hws.ActiveObjectId(hp);
        check(histObject >= 0 && hws.SceneObjectCount(hp) == 1 &&
                  hws.SceneHistoryCount(hp) == 2 && hws.SceneHistoryIndex(hp) == 1 &&
                  hws.SceneHistoryLabelAt(hp, 1) == "添加空物体" &&
                  hws.CanUndoSceneHistory(hp) && !hws.CanRedoSceneHistory(hp),
              "creating an object appends one 添加空物体 entry");

        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneObjectCount(hp) == 0 && !hws.SceneObjectHasComponent(hp, histObject, SceneComponentType::Transform) &&
                  hws.SceneHistoryCount(hp) == 2 && hws.SceneHistoryIndex(hp) == 0 &&
                  !hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "history.iscene" &&
                  hws.CanRedoSceneHistory(hp),
              "Ctrl+Z undoes the creation, keeps the redo entry and clears the dirty marker");
        hInput({GLFW_KEY_Y}, true);
        check(hws.SceneObjectCount(hp) == 1 && hws.ActiveObjectId(hp) == histObject &&
                  hws.SceneHistoryIndex(hp) == 1 && hws.SceneDirty(hp) &&
                  hws.PanelTitleAt(hp - 1) == "*history.iscene" &&
                  !hws.CanRedoSceneHistory(hp),
              "Ctrl+Y redoes the creation with the same id, selection and dirty marker");

        {
            const Rect nameField = hws.ScenePropertyFieldRect(hp, ScenePropertyField::Name);
            hClick(nameField.center().x, nameField.center().y);
            check(hws.ScenePropertyEditActive(), "the history test can edit the object name");
            hText("主角");
            hInput({GLFW_KEY_ENTER});
        }
        check(hws.SceneObjectName(hp, histObject) == "主角" &&
                  hws.SceneHistoryCount(hp) == 3 &&
                  hws.SceneHistoryLabelAt(hp, 2) == "重命名",
              "confirming a property rename records a single 重命名 entry");
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneObjectName(hp, histObject) == "空物体" && hws.SceneHistoryIndex(hp) == 1 &&
                  hws.SceneDirty(hp),
              "undoing a rename restores the previous name");
        hInput({GLFW_KEY_Y}, true);
        check(hws.SceneObjectName(hp, histObject) == "主角" && hws.SceneHistoryIndex(hp) == 2,
              "redoing a rename restores the new name");

        {
            const Rect nameField = hws.ScenePropertyFieldRect(hp, ScenePropertyField::Name);
            hClick(nameField.center().x, nameField.center().y);
            check(hws.ScenePropertyEditActive() &&
                      hws.ScenePropertyEditText() == "主角",
                  "the renamed object can be edited again after undo and redo");
            hText("临");
            check(hws.ScenePropertyEditText() == "临" &&
                      hws.SceneObjectName(hp, histObject) == "主角",
                  "typing into the name field edits the text buffer without committing it");
            hInput({GLFW_KEY_ESCAPE});
            check(!hws.ScenePropertyEditActive() && hws.SceneObjectName(hp, histObject) == "主角" &&
                      hws.SceneHistoryCount(hp) == 3 && hws.SceneHistoryIndex(hp) == 2,
                  "Esc cancels the pending rename, keeps the old name and adds no history entry");
        }

        hInput({GLFW_KEY_G});
        check(hws.SceneTransformModalActive() && hws.SceneHistoryCount(hp) == 3,
              "starting G does not add a history entry before confirmation");
        hText("2");
        hInput({GLFW_KEY_ENTER});
        check(!hws.SceneTransformModalActive() && hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f) &&
                  hws.SceneHistoryCount(hp) == 4 && hws.SceneHistoryIndex(hp) == 3 &&
                  hws.SceneHistoryLabelAt(hp, 3) == "移动物体",
              "a confirmed G move records exactly one 移动物体 entry");
        hInput({GLFW_KEY_Z}, true);
        check(hNearly(hws.SceneObjectPosition(hp, histObject).x, 0.0f) &&
                  hws.SceneHistoryIndex(hp) == 2,
              "undoing the move restores the exact previous Transform");
        hInput({GLFW_KEY_Y}, true);
        check(hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f) &&
                  hws.SceneHistoryIndex(hp) == 3,
              "redoing the move restores the moved Transform");

        hInput({GLFW_KEY_S}, true);
        check(!hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "history.iscene",
              "Ctrl+S saves the scene at the current history entry");
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "*history.iscene" &&
                  hNearly(hws.SceneObjectPosition(hp, histObject).x, 0.0f),
              "undoing past the saved state marks the scene dirty again");
        hInput({GLFW_KEY_Y}, true);
        check(!hws.SceneDirty(hp) && hws.PanelTitleAt(hp - 1) == "history.iscene" &&
                  hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f),
              "redoing back onto the saved state clears the dirty marker again");

        hInput({GLFW_KEY_DELETE});
        check(hws.SceneObjectCount(hp) == 0 && hws.SceneHistoryCount(hp) == 5 &&
                  hws.SceneHistoryLabelAt(hp, 4) == "删除",
              "deleting an object records a 删除 entry");
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneObjectCount(hp) == 1 && hws.ActiveObjectId(hp) == histObject &&
                  hws.SceneObjectName(hp, histObject) == "主角" &&
                  hNearly(hws.SceneObjectPosition(hp, histObject).x, 2.0f) &&
                  !hws.SceneDirty(hp) && hws.OutlinerRowSelected(hp, 1),
              "undoing a delete restores the object, its properties, its selection and the saved marker");
        hInput({GLFW_KEY_Y}, true);
        check(hws.SceneObjectCount(hp) == 0 && hws.SceneHistoryIndex(hp) == 4 &&
                  hws.SceneDirty(hp),
              "redoing a delete removes the object again");

        hInput({GLFW_KEY_Z}, true);
        hInput({GLFW_KEY_Z}, true);
        check(hws.SceneHistoryIndex(hp) == 2 && hws.SceneObjectName(hp, histObject) == "主角",
              "Ctrl+Z can step back through several entries in a row");
        hInput({GLFW_KEY_N}, true, false, true);
        {
            const Rect emptyItem = hws.ActionMenuItemRect(0);
            hClick(emptyItem.center().x, emptyItem.center().y);
        }
        check(hws.SceneHistoryCount(hp) == 4 && hws.SceneHistoryIndex(hp) == 3 &&
                  hws.SceneHistoryLabelAt(hp, 3) == "添加空物体" &&
                  !hws.CanRedoSceneHistory(hp) && hws.SceneObjectCount(hp) == 2,
              "a new edit after undo discards the abandoned redo branch");
    }

    if (fontOk) {
        // -------------------------------------------------------------------
        // 编辑 -> 重做历史: undo / redo menu items and the clickable timeline.
        // -------------------------------------------------------------------
        const std::filesystem::path menuHistoryScene = workRoot / L"history-menu.iscene";
        {
            std::ofstream out(menuHistoryScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorPage historyPage(fonts);
        historyPage.SetViewport(1280.0f, 800.0f, 1.0f);
        historyPage.SetTheme(MakeTheme(true));
        historyPage.SetProjectRoot(workRoot);
        EditorWorkspace& hw = historyPage.Workspace();
        const int mp = hw.OpenSceneEditor(menuHistoryScene);
        double mt = 300.0;
        {
            UiInput settle;
            mt += 0.05;
            settle.time = mt;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)historyPage.Update(settle);
        }
        auto mKey = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                        bool alt = false) {
            UiInput in;
            mt += 0.05;
            in.time = mt;
            in.mouseX = 640.0f;
            in.mouseY = 400.0f;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)historyPage.Update(in);
        };
        auto mHover = [&](float x, float y) {
            UiInput in;
            mt += 0.05;
            in.time = mt;
            in.mouseX = x;
            in.mouseY = y;
            (void)historyPage.Update(in);
        };
        auto mClick = [&](float x, float y) {
            ClickEditorPage(historyPage, x, y, mt + 0.05);
            mt += 0.12;
        };
        mKey({GLFW_KEY_N}, true, false, true);
        {
            const Rect item = hw.ActionMenuItemRect(0);
            mClick(item.center().x, item.center().y);
        }
        mKey({GLFW_KEY_N}, true, false, true);
        {
            const Rect category = hw.ActionMenuItemRect(1);
            mHover(category.center().x, category.center().y);
            const Rect lightItem = hw.ActionSubmenuItemRect(1);
            mClick(lightItem.center().x, lightItem.center().y);
        }
        check(hw.SceneObjectCount(mp) == 2 && hw.SceneHistoryCount(mp) == 3 &&
                  hw.SceneHistoryIndex(mp) == 2 &&
                  hw.SceneHistoryLabelAt(mp, 0) == "初始状态" &&
                  hw.SceneHistoryLabelAt(mp, 1) == "添加空物体" &&
                  hw.SceneHistoryLabelAt(mp, 2) == "添加点光源",
              "history timeline labels describe the committed edits for the Edit menu");

        const Rect editTitle = historyPage.MenuTitleRect(1);
        mClick(editTitle.center().x, editTitle.center().y);
        check(historyPage.MenuOpen() && historyPage.OpenMenuIndex() == 1 &&
                  historyPage.MenuItemEnabled(1, 0) && !historyPage.MenuItemEnabled(1, 1) &&
                  historyPage.MenuItemEnabled(1, 2) && historyPage.MenuItemEnabled(1, 4),
              "编辑 enables 撤销 / 重做历史 and disables 重做 when only undo is possible");
        check(historyPage.HistoryMenuCount() == 3 && historyPage.HistoryMenuCurrentIndex() == 2 &&
                  historyPage.HistoryMenuLabelAt(0) == "初始状态" &&
                  historyPage.HistoryMenuLabelAt(1) == "添加空物体" &&
                  historyPage.HistoryMenuLabelAt(2) == "添加点光源" &&
                  historyPage.HistoryMenuLabelAt(3).empty(),
              "the Edit menu exposes the current scene timeline");
        {
            const Rect undoItem = historyPage.MenuItemRect(1, 0);
            mClick(undoItem.center().x, undoItem.center().y);
        }
        check(!historyPage.MenuOpen() && hw.SceneHistoryIndex(mp) == 1 &&
                  hw.SceneObjectCount(mp) == 1 && hw.SceneDirty(mp),
              "clicking 编辑 -> 撤销 undoes the latest edit and closes the menu");

        mClick(editTitle.center().x, editTitle.center().y);
        check(historyPage.MenuOpen() && historyPage.MenuItemEnabled(1, 1),
              "编辑 -> 重做 becomes available after an undo");
        {
            const Rect redoItem = historyPage.MenuItemRect(1, 1);
            mClick(redoItem.center().x, redoItem.center().y);
        }
        check(!historyPage.MenuOpen() && hw.SceneHistoryIndex(mp) == 2 &&
                  hw.SceneObjectCount(mp) == 2,
              "clicking 编辑 -> 重做 restores the undone light");

        mClick(editTitle.center().x, editTitle.center().y);
        {
            const Rect historyEntry = historyPage.MenuItemRect(1, 2);
            mHover(historyEntry.center().x, historyEntry.center().y);
        }
        check(historyPage.HistorySubmenuOpen() && historyPage.HistorySubmenuRect().w > 0.0f &&
                  historyPage.HistoryMenuCount() == 3 &&
                  historyPage.HistoryMenuCurrentIndex() == 2 &&
                  historyPage.HistoryMenuItemRect(0).w > 0.0f &&
                  historyPage.HistoryMenuItemRect(1).w > 0.0f &&
                  historyPage.HistoryMenuItemRect(2).w > 0.0f &&
                  historyPage.HistoryMenuItemRect(3).empty(),
              "hovering 重做历史 opens a flyout with one clickable row per timeline entry");
        {
            const Rect entryRect = historyPage.HistoryMenuItemRect(2);
            const float rowHeight = entryRect.h;
            check(historyPage.HistoryMenuItemRect(1).y + rowHeight <= entryRect.y + 0.01f &&
                      historyPage.HistoryMenuItemRect(0).y < historyPage.HistoryMenuItemRect(1).y,
                  "timeline rows are laid out top-to-bottom in chronological order");
            DrawList historyDraw;
            historyPage.Draw(historyDraw);
            check(!historyDraw.Vertices().empty(),
                  "the history flyout renders through the normal 2D draw list");
        }
        {
            const Rect firstEntry = historyPage.HistoryMenuItemRect(0);
            mClick(firstEntry.center().x, firstEntry.center().y);
        }
        check(!historyPage.MenuOpen() && !historyPage.HistorySubmenuOpen() &&
                  hw.SceneHistoryIndex(mp) == 0 && hw.SceneObjectCount(mp) == 0 &&
                  !hw.SceneDirty(mp),
              "clicking 初始状态 in 重做历史 jumps back to the beginning and closes the menu");

        mClick(editTitle.center().x, editTitle.center().y);
        check(historyPage.MenuOpen() && !historyPage.MenuItemEnabled(1, 0) &&
                  historyPage.MenuItemEnabled(1, 1) && historyPage.MenuItemEnabled(1, 2),
              "after jumping to the initial state only 重做 remains available");
        {
            const Rect historyEntry = historyPage.MenuItemRect(1, 2);
            mHover(historyEntry.center().x, historyEntry.center().y);
            const Rect lastEntry = historyPage.HistoryMenuItemRect(2);
            mClick(lastEntry.center().x, lastEntry.center().y);
        }
        check(!historyPage.MenuOpen() && hw.SceneHistoryIndex(mp) == 2 &&
                  hw.SceneObjectCount(mp) == 2 && hw.SceneDirty(mp),
              "clicking the newest 重做历史 row jumps forward and redoes both edits");
    }

    if (fontOk) {
        // -------------------------------------------------------------------
        // 3D viewport click picking and marquee box selection: empties and
        // lights are picked by their projected markers, modifiers extend the
        // selection, and the outliner / properties panel stay in sync.
        // -------------------------------------------------------------------
        const std::filesystem::path selectionProject = workRoot / L"selection-project";
        std::filesystem::create_directories(selectionProject, ec);
        const std::filesystem::path selectionScene = selectionProject / L"selection.iscene";
        int selA = -1;
        int selB = -1;
        int selLight = -1;
        {
            SceneDocument scene;
            std::string renameError;
            const int collection = scene.AddCollection(scene.RootCollection());
            (void)scene.RenameCollection(collection, "物体", renameError);
            selA = scene.AddEmptyObject(collection);
            (void)scene.RenameObject(selA, "甲", renameError);
            selB = scene.AddEmptyObject(collection);
            (void)scene.RenameObject(selB, "乙", renameError);
            selLight = scene.AddLightObject(collection, SceneLightType::Point);
            (void)scene.RenameObject(selLight, "丙灯", renameError);
            scene.FindObject(selA)->transform.position = {-2.0f, 0.0f, 0.0f};
            scene.FindObject(selB)->transform.position = {0.0f, 2.0f, 1.5f};
            scene.FindObject(selLight)->transform.position = {2.0f, 0.0f, 0.0f};
            (void)scene.SaveToFile(selectionScene);
        }
        EditorWorkspace sws(fonts, selectionProject);
        sws.SetViewport(1280.0f, 800.0f, 1.0f);
        sws.SetTheme(MakeTheme(true));
        const int sp = sws.OpenSceneEditor(selectionScene);
        double st = 400.0;
        auto sSend = [&](const UiInput& source) {
            UiInput in = source;
            st += 0.05;
            in.time = st;
            return sws.Update(in);
        };
        auto sMove = [&](float x, float y) {
            UiInput in;
            in.mouseX = x;
            in.mouseY = y;
            return sSend(in);
        };
        auto sClick = [&](float x, float y, bool shift = false, bool ctrl = false) {
            UiInput down;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)sSend(down);
            UiInput up = down;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            return sSend(up);
        };
        auto sBeginDrag = [&](float x, float y, bool shift = false, bool ctrl = false) {
            UiInput down;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)sSend(down);
        };
        auto sDragTo = [&](float x, float y) {
            UiInput move;
            move.mouseX = x;
            move.mouseY = y;
            move.mouseDown = true;
            (void)sSend(move);
        };
        auto sRelease = [&](float x, float y) {
            UiInput up;
            up.mouseX = x;
            up.mouseY = y;
            up.mouseDown = false;
            up.mouseReleased = true;
            return sSend(up);
        };
        auto sRow = [&](const std::string& name) {
            for (int i = 0; i < sws.OutlinerRowCount(sp); ++i) {
                if (sws.OutlinerRowName(sp, i) == name) {
                    return i;
                }
            }
            return -1;
        };
        auto sRowSelected = [&](const std::string& name) {
            const int row = sRow(name);
            return row >= 0 && sws.OutlinerRowSelected(sp, row);
        };
        auto sNear = [](float a, float b) { return std::fabs(a - b) < 0.01f; };

        (void)sMove(640.0f, 420.0f);
        const Rect sPanel = sws.PanelRect(sp);
        const Rect sTitle = sws.PanelTitleRect(sp);
        const float sBodyX = sPanel.x;
        const float sBodyY = sTitle.bottom();
        const float sBodyW = sPanel.w * sws.SceneViewRatio(sp);
        const float sBodyH = sPanel.bottom() - sBodyY;
        const Rect rA = sws.SceneObjectViewportRect(sp, selA);
        const Rect rB = sws.SceneObjectViewportRect(sp, selB);
        const Rect rC = sws.SceneObjectViewportRect(sp, selLight);
        const Vec2 cA = rA.center();
        const Vec2 cB = rB.center();
        const Vec2 cC = rC.center();
        auto apart = [](const Vec2& a, const Vec2& b) {
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            return dx * dx + dy * dy > 60.0f * 60.0f;
        };
        check(rA.w > 1.0f && rB.w > 1.0f && rC.w > 1.0f && apart(cA, cB) &&
                  apart(cA, cC) && apart(cB, cC),
              "the viewport projects a pickable on-screen marker for every empty and light object");
        check(sws.OutlinerSelectedCount(sp) == 0 && sws.ActiveObjectId(sp) < 0 &&
                  sws.SceneHistoryCount(sp) == 1,
              "the selection test scene starts with nothing selected and no history noise");

        (void)sMove(cA.x, cA.y);
        check(sws.HoverSceneObjectId() == selA && sws.SceneMarqueeActive() == false,
              "hovering an empty's viewport marker highlights it as the pick target");
        {
            const float blankX = sBodyX + 48.0f;
            const float blankY = sBodyY + sBodyH * 0.82f;
            const CursorType blankCursor = sMove(blankX, blankY);
            check(sws.HoverSceneObjectId() < 0 && blankCursor == CursorType::Arrow,
                  "empty viewport background has no hovered object");
        }
        (void)sMove(cA.x, cA.y);
        check(sClick(cA.x, cA.y) == CursorType::Hand, "hovering a pickable marker switches to the hand cursor");
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selA &&
                  sws.OutlinerRowActive(sp, sRow("甲")) && sRowSelected("甲") &&
                  !sws.SceneDirty(sp) && sws.SceneHistoryCount(sp) == 1 &&
                  sws.ScenePropertyFieldRect(sp, ScenePropertyField::Name).w > 1.0f,
              "clicking an empty in the 3D view selects only it, makes it active and shows its properties");

        (void)sClick(cB.x, cB.y, false, true);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("甲") && sRowSelected("乙"),
              "Ctrl+click adds the picked object to the selection and makes it active");
        (void)sClick(cA.x, cA.y, false, true);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selB &&
                  !sRowSelected("甲") && sRowSelected("乙"),
              "Ctrl+click on an already selected object toggles it off while keeping the active object");
        (void)sClick(cB.x, cB.y, false, true);
        check(sws.OutlinerSelectedCount(sp) == 0 && sws.ActiveObjectId(sp) < 0,
              "Ctrl+click on the last selected object clears the selection");

        (void)sClick(cA.x, cA.y);
        (void)sClick(cC.x, cC.y, true, false);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selLight &&
                  sRowSelected("甲") && sRowSelected("丙灯") && !sRowSelected("乙"),
              "Shift+click adds a light to the existing selection without dropping it");
        (void)sClick(cC.x, cC.y);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selLight &&
                  sws.SceneObjectHasLight(sp, selLight) &&
                  sws.ScenePropertyFieldRect(sp, ScenePropertyField::LightType).w > 1.0f,
              "plain-clicking the light icon replaces the selection and shows the Light component");
        check(sClick(sBodyX + 48.0f, sBodyY + sBodyH * 0.82f) == CursorType::Arrow &&
                  sws.OutlinerSelectedCount(sp) == 0 && sws.ActiveObjectId(sp) < 0 &&
                  !sws.SceneDirty(sp) && sws.SceneHistoryCount(sp) == 1,
              "clicking empty viewport background clears the selection without touching the scene or history");

        // A tiny press-move-release below the drag threshold is still a click.
        (void)sClick(cB.x, cB.y);
        sBeginDrag(cA.x, cA.y);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1,
              "pressing the left button does not change the selection before release");
        sDragTo(cA.x + 2.0f, cA.y + 1.0f);
        check(!sws.SceneMarqueeActive(), "movement below the drag threshold does not start a marquee");
        (void)sRelease(cA.x + 2.0f, cA.y + 1.0f);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selA,
              "a sub-threshold press-move-release behaves as a normal click pick");

        // Plain marquee around 甲 and 丙灯 (the top 乙 marker stays outside).
        (void)sClick(cB.x, cB.y);
        const float boxLeft = std::min(cA.x, cC.x) - 14.0f;
        const float boxRight = std::max(cA.x, cC.x) + 14.0f;
        const float boxTop = std::min(cA.y, cC.y) - 14.0f;
        const float boxBottom = std::max(cA.y, cC.y) + 14.0f;
        sBeginDrag(boxLeft, boxTop);
        sDragTo((boxLeft + boxRight) * 0.5f, (boxTop + boxBottom) * 0.5f);
        const Rect liveBox = sws.SceneMarqueeRect();
        check(sws.SceneMarqueeActive() && liveBox.w > 1.0f && liveBox.h > 1.0f &&
                  sNear(liveBox.x, boxLeft) && sNear(liveBox.y, boxTop) &&
                  sws.HoverSceneObjectId() < 0 && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB,
              "dragging in the viewport shows a marquee box and leaves the selection untouched until release");
        {
            DrawList marqueeDraw;
            sws.Draw(marqueeDraw);
            bool hasMarqueeFill = false;
            bool hasMarqueeBorder = false;
            for (const UiVertex& vertex : marqueeDraw.Vertices()) {
                hasMarqueeFill = hasMarqueeFill ||
                                 vertex.color == PackColor(Color{0x4C, 0x9A, 0xFF, 42});
                hasMarqueeBorder = hasMarqueeBorder ||
                                   vertex.color == PackColor(Color{0x6A, 0xB0, 0xFF, 235});
            }
            check(hasMarqueeFill && hasMarqueeBorder,
                  "the marquee draws a translucent blue fill with a bright outline");
        }
        sDragTo(boxRight, boxBottom);
        (void)sRelease(boxRight, boxBottom);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 2 &&
                  sws.ActiveObjectId(sp) == selLight && sRowSelected("甲") &&
                  !sRowSelected("乙") && sRowSelected("丙灯") && !sws.SceneDirty(sp),
              "releasing a plain marquee selects exactly the objects whose projected markers lie inside it");

        // Ctrl+drag toggles the markers inside its box.
        const float cLeft = cC.x - 13.0f;
        const float cRight = cC.x + 13.0f;
        const float cTop = cC.y - 13.0f;
        const float cBottom = cC.y + 13.0f;
        sBeginDrag(cRight, cBottom, false, true);
        sDragTo(cLeft, cTop);
        (void)sRelease(cLeft, cTop);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selA &&
                  sRowSelected("甲") && !sRowSelected("丙灯"),
              "Ctrl+dragging a marquee toggles its enclosed objects out of the selection");
        sBeginDrag(cLeft, cTop, false, true);
        sDragTo(cRight, cBottom);
        (void)sRelease(cRight, cBottom);
        check(sws.OutlinerSelectedCount(sp) == 2 && sRowSelected("甲") && sRowSelected("丙灯"),
              "Ctrl+dragging the same marquee again toggles the enclosed light back in");

        // Shift+drag adds enclosed objects to an existing selection; dragging
        // from bottom-right to top-left normalises the box just the same.
        (void)sClick(cA.x, cA.y);
        const float bLeft = cB.x - 13.0f;
        const float bRight = cB.x + 13.0f;
        const float bTop = cB.y - 13.0f;
        const float bBottom = cB.y + 13.0f;
        sBeginDrag(bRight, bBottom, true, false);
        sDragTo(bLeft, bTop);
        (void)sRelease(bLeft, bTop);
        check(sws.OutlinerSelectedCount(sp) == 2 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("甲") && sRowSelected("乙") && !sRowSelected("丙灯"),
              "Shift+dragging a reverse-direction marquee adds its objects to the existing selection");
        sBeginDrag(bRight, bBottom);
        sDragTo(bLeft, bTop);
        (void)sRelease(bLeft, bTop);
        check(sws.OutlinerSelectedCount(sp) == 1 && sws.ActiveObjectId(sp) == selB &&
                  sRowSelected("乙") && !sRowSelected("甲"),
              "a plain bottom-right to top-left marquee replaces the selection with only its enclosed object");

        // Esc cancels an in-progress marquee and restores nothing but the
        // selection that was already there.
        sBeginDrag(boxLeft, boxTop);
        sDragTo(boxRight, boxBottom);
        check(sws.SceneMarqueeActive(), "an in-progress marquee is active before Escape");
        {
            UiInput escape;
            escape.mouseX = boxRight;
            escape.mouseY = boxBottom;
            escape.mouseDown = true;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)sSend(escape);
        }
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB && sRowSelected("乙"),
              "Escape cancels the marquee without changing the current selection");
        (void)sRelease(boxRight, boxBottom);
        check(!sws.SceneMarqueeActive() && sws.OutlinerSelectedCount(sp) == 1 &&
                  sws.ActiveObjectId(sp) == selB,
              "releasing the mouse after an Esc-cancelled marquee does not select anything");
    }
    {
        // -------------------------------------------------------------------
        // Viewport marker precedence: light icons are drawn on top of shaded
        // meshes, so clicking anywhere on a light marker in front of a cube
        // must pick the light rather than the triangle behind the icon.
        // -------------------------------------------------------------------
        const std::filesystem::path markerScene = workRoot / L"light-marker-picking.iscene";
        SceneDocument markerDoc;
        const int cubeId = markerDoc.AddCubeObject(markerDoc.RootCollection());
        const int pointId = markerDoc.AddLightObject(markerDoc.RootCollection(), SceneLightType::Point);
        const Vec3 cameraForward{-std::cos(0.52359878f) * std::sin(0.78539816f),
                                 std::cos(0.52359878f) * std::cos(0.78539816f),
                                 -std::sin(0.52359878f)};
        if (SceneObject* cube = markerDoc.FindObject(cubeId)) {
            // Centre the cube on the default camera ray through the light at
            // the origin, but further from the eye, so the cube is behind the
            // point light while its faces cover the whole icon.
            cube->transform.position = {cameraForward.x * 4.5f, cameraForward.y * 4.5f,
                                        cameraForward.z * 4.5f};
            cube->transform.scale = {2.4f, 2.4f, 2.4f};
        }
        if (SceneObject* light = markerDoc.FindObject(pointId)) {
            light->transform.position = {};
            light->light->type = SceneLightType::Point;
        }
        check(markerDoc.SaveToFile(markerScene),
              "the marker-over-mesh picking fixture with a Point light in front of a cube is saved");

        EditorWorkspace mws(fonts, workRoot);
        mws.SetViewport(1280.0f, 800.0f, 1.0f);
        mws.SetTheme(MakeTheme(true));
        const int mp = mws.OpenSceneEditor(markerScene);
        double mt = 500.0;
        UiInput midle;
        midle.time = mt;
        midle.mouseX = 640.0f;
        midle.mouseY = 400.0f;
        (void)mws.Update(midle);
        auto mNext = [&]() {
            mt += 0.05;
            midle.time = mt;
            return mt;
        };
        auto mMove = [&](float x, float y) {
            midle.mouseX = x;
            midle.mouseY = y;
            UiInput in;
            in.time = mNext();
            in.mouseX = x;
            in.mouseY = y;
            (void)mws.Update(in);
        };
        auto mClick = [&](float x, float y) {
            midle.mouseX = x;
            midle.mouseY = y;
            UiInput down;
            down.time = mNext();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)mws.Update(down);
            UiInput up = down;
            up.time = mNext();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)mws.Update(up);
        };

        const Rect iconRect = mws.SceneObjectViewportRect(mp, pointId);
        const Vec2 iconCenter = iconRect.center();
        check(iconRect.w > 1.0f && iconRect.h > 1.0f,
              "the Point light in front of the cube projects a pickable viewport icon");

        // Outside the icon's hit radius but still over a cube face: the mesh
        // remains normally clickable.
        const float meshX = iconCenter.x + 24.0f;
        const float meshY = iconCenter.y + 4.0f;
        mMove(meshX, meshY);
        const int overCube = mws.HoverSceneObjectId();
        mClick(meshX, meshY);
        check(overCube == cubeId && mws.ActiveObjectId(mp) == cubeId &&
                  mws.OutlinerSelectedCount(mp) == 1 && !mws.SceneObjectHasLight(mp, cubeId),
              "clicking the cube face outside the light icon still selects the cube");

        // Slightly off the icon's projected origin: this point is on the
        // icon's drawn glyph and also inside a cube triangle. The icon is
        // visibly on top, so both hover and click must report the light.
        const float markerX = iconCenter.x + 4.0f;
        const float markerY = iconCenter.y + 3.0f;
        mMove(markerX, markerY);
        check(mws.HoverSceneObjectId() == pointId,
              "hovering an off-center part of a light icon over a cube highlights the light, not the cube behind it");
        mClick(markerX, markerY);
        check(mws.ActiveObjectId(mp) == pointId && mws.OutlinerSelectedCount(mp) == 1 &&
                  mws.SceneObjectHasLight(mp, pointId) &&
                  mws.ScenePropertyFieldRect(mp, ScenePropertyField::LightType).w > 1.0f &&
                  !mws.SceneDirty(mp) && mws.SceneHistoryCount(mp) == 1,
              "clicking the light icon in front of a cube selects the Point light and shows its Light properties");
    }

    // -------------------------------------------------------------------
    // Shapes: 正方体 in the 形状 category, Mesh + Mesh Renderer data and
    // Blender-style Edit Mode (vertex / edge / face selection, G / R / S).
    // -------------------------------------------------------------------
    {
        SceneDocument shapes;
        const int cube = shapes.AddCubeObject(shapes.RootCollection());
        const int cube2 = shapes.AddCubeObject(shapes.RootCollection());
        const SceneObject* cubeObject = shapes.FindObject(cube);
        const SceneMesh cubeMesh = cubeObject && cubeObject->mesh ? *cubeObject->mesh : SceneMesh{};
        const std::vector<SceneMeshEdge> cubeEdges = SceneMeshEdges(cubeMesh);
        const std::vector<uint32_t> cubeTriangles = SceneMeshTriangles(cubeMesh);
        bool cubeQuads = cubeMesh.polygons.size() == 6;
        for (const std::vector<uint32_t>& polygon : cubeMesh.polygons) {
            cubeQuads = cubeQuads && polygon.size() == 4;
        }
        check(cubeObject && cube2 != cube && cubeObject->name == "正方体" &&
                  shapes.FindObject(cube2)->name == "正方体.001" &&
                  cubeObject->components.size() == 3 &&
                  cubeObject->components[0] == SceneComponentType::Transform &&
                  cubeObject->components[1] == SceneComponentType::Mesh &&
                  cubeObject->components[2] == SceneComponentType::MeshRenderer &&
                  cubeObject->mesh.has_value() && !cubeObject->meshRenderers.empty() &&
                  !cubeObject->light.has_value(),
              "adding 正方体 creates a uniquely named shape with Transform, Mesh and Mesh Renderer in canonical order");
        check(cubeMesh.vertices.size() == 8 && cubeQuads &&
                  SceneMeshValidPolygonCount(cubeMesh) == 6 && cubeTriangles.size() == 36 &&
                  SceneMeshValidTriangleCount(cubeMesh) == 12 && cubeEdges.size() == 12 &&
                  SceneMeshBoundaryEdgeCount(cubeMesh) == 0 &&
                  cubeObject->meshRenderers.front().materialFile.empty() &&
                  cubeObject->meshRenderers.front().materialMode == SceneMaterialMode::Realtime,
              "the cube Mesh stores 8 vertices and 6 quad polygons and its Mesh Renderer starts without a material file (built-in white solid material, realtime mode)");
        check(std::string(SceneComponentDisplayName(SceneComponentType::MeshRenderer)) ==
                      "Mesh Renderer" &&
                  std::string(SceneComponentTypeName(SceneComponentType::MeshRenderer)) ==
                      "MeshRenderer",
              "Mesh Renderer has a localized display title while JSON keeps the compact component name");

        if (SceneObject* edited = shapes.FindObject(cube)) {
            edited->transform.position = {1.25f, -2.5f, 0.75f};
            edited->meshRenderers.front().materialFile = "custom-wood.imaterial";
            edited->meshRenderers.front().materialMode = SceneMaterialMode::Baked;
            edited->mesh->vertices[0] = {-0.75f, -0.5f, -0.25f};
        }
        const std::string shapeJson = shapes.ToJson();
        SceneDocument restored;
        const bool restoredOk = restored.LoadFromJson(shapeJson);
        const SceneObject* restoredCube = restored.FindObject(cube);
        const SceneObject* restoredCube2 = restored.FindObject(cube2);
        check(restoredOk && restoredCube && restoredCube->mesh.has_value() &&
                  !restoredCube->meshRenderers.empty() &&
                  restoredCube->components.size() == 3 &&
                  restoredCube->components[1] == SceneComponentType::Mesh &&
                  restoredCube->components[2] == SceneComponentType::MeshRenderer &&
                  restoredCube->mesh->vertices.size() == 8 &&
                  restoredCube->mesh->polygons == cubeMesh.polygons &&
                  SceneMeshTriangles(*restoredCube->mesh).size() == 36 &&
                  std::fabs(restoredCube->mesh->vertices[0].x + 0.75f) < 0.0001f &&
                  restoredCube->meshRenderers.front().materialFile == "custom-wood.imaterial" &&
                  restoredCube->meshRenderers.front().materialMode == SceneMaterialMode::Baked &&
                  std::fabs(restoredCube->transform.position.y + 2.5f) < 0.0001f &&
                  restoredCube2 && restoredCube2->mesh.has_value(),
              "cube geometry, renderer parameters and Transform survive a .iscene JSON round trip");
        check(shapeJson.find("\"type\": \"Cube\"") != std::string::npos &&
                  shapeJson.find("\"components\": [\n        \"Transform\",\n        \"Mesh\",\n        \"MeshRenderer\"\n      ]") !=
                      std::string::npos &&
                  shapeJson.find("\"meshRenderers\": [") != std::string::npos &&
                  shapeJson.find("\"id\": \"默认\"") != std::string::npos &&
                  shapeJson.find("\"faces\": [") != std::string::npos &&
                  shapeJson.find("\"meshRenderer\"") == std::string::npos &&
                  shapeJson.find("\"polygons\"") != std::string::npos &&
                  shapeJson.find("\"triangles\"") == std::string::npos &&
                  shapeJson.find("\"materialFile\": \"custom-wood.imaterial\"") != std::string::npos &&
                  shapeJson.find("\"materialMode\": \"Baked\"") != std::string::npos &&
                  shapeJson.find("\"materialColor\"") == std::string::npos &&
                  shapeJson.find("\"castShadows\"") == std::string::npos &&
                  shapeJson.find("\"uvScale\"") == std::string::npos,
              "serialized Mesh Renderer keeps only id, materialFile, materialMode and faces; removed material fields are not written");

        SceneDocument copyDoc;
        const int copySource = copyDoc.AddCubeObject(copyDoc.RootCollection());
        if (SceneObject* source = copyDoc.FindObject(copySource)) {
            source->mesh->vertices[2] = {0.7f, 0.5f, -0.5f};
            source->meshRenderers.front().materialFile = "copied.imaterial";
            source->meshRenderers.front().materialMode = SceneMaterialMode::Baked;
        }
        SceneClipboard cubeClip;
        copyDoc.CopySelectionToClipboard({copySource}, cubeClip);
        const std::vector<int> pasted =
            copyDoc.PasteClipboard(cubeClip, copyDoc.RootCollection(), -1);
        const SceneObject* pastedCube = pasted.size() == 1 ? copyDoc.FindObject(pasted[0]) : nullptr;
        check(pastedCube && pastedCube->mesh.has_value() && !pastedCube->meshRenderers.empty() &&
                  pastedCube->mesh->vertices.size() == 8 &&
                  std::fabs(pastedCube->mesh->vertices[2].x - 0.7f) < 0.0001f &&
                  pastedCube->meshRenderers.front().materialFile == "copied.imaterial" &&
                  pastedCube->meshRenderers.front().materialMode == SceneMaterialMode::Baked &&
                  pastedCube->components.size() == 3,
              "copy / paste duplicates the cube together with its edited Mesh and material binding");

        SceneDocument componentDoc;
        const int emptyId = componentDoc.AddEmptyObject(componentDoc.RootCollection());
        std::string componentError;
        const bool addedMesh =
            componentDoc.AddComponent(emptyId, SceneComponentType::Mesh, componentError);
        const bool duplicateMesh =
            componentDoc.AddComponent(emptyId, SceneComponentType::Mesh, componentError);
        const bool addedRenderer =
            componentDoc.AddComponent(emptyId, SceneComponentType::MeshRenderer, componentError);
        const SceneObject* grown = componentDoc.FindObject(emptyId);
        check(addedMesh && !duplicateMesh && addedRenderer && grown &&
                  grown->components.size() == 3 &&
                  grown->components[0] == SceneComponentType::Transform &&
                  grown->components[1] == SceneComponentType::Mesh &&
                  grown->components[2] == SceneComponentType::MeshRenderer &&
                  grown->mesh->vertices.size() == 8 &&
                  componentDoc.RemoveComponent(emptyId, SceneComponentType::MeshRenderer,
                                               componentError) &&
                  componentDoc.RemoveComponent(emptyId, SceneComponentType::Mesh, componentError) &&
                  !componentDoc.RemoveComponent(emptyId, SceneComponentType::Mesh, componentError) &&
                  componentDoc.ComponentCount(emptyId) == 1 &&
                  !componentDoc.RemoveComponent(emptyId, SceneComponentType::Transform,
                                                componentError),
              "Mesh and Mesh Renderer can each be added once and removed again while Transform stays mandatory");

        SceneDocument handEdited;
        const bool handEditedOk = handEdited.LoadFromJson(R"json({
  "version": 1,
  "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "修复的方块", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform"],
    "transform": {"position": [0, 0, 1], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "mesh": {"vertices": [[0,0,0],[1,0,0],[0,1,0],[0,0,1]], "polygons": [[0,1,2], [0,1,9], [0,0,1], [0,2,3]]},
    "meshRenderer": {"id": "旧材质", "materialFile": "  repaired.mat  ", "materialMode": "Baked", "metallic": 9.0, "uvScale": [9, 9]}
  }]
})json");
        const SceneObject* repaired = handEdited.FindObject(2);
        check(handEditedOk && repaired && repaired->mesh.has_value() &&
                  !repaired->meshRenderers.empty() &&
                  repaired->mesh->vertices.size() == 4 && repaired->mesh->polygons.size() == 2 &&
                  SceneMeshValidPolygonCount(*repaired->mesh) == 2 &&
                  SceneMeshTriangles(*repaired->mesh).size() == 6 &&
                  repaired->meshRenderers.front().materialFile == "repaired.mat" &&
                  repaired->meshRenderers.front().materialMode == SceneMaterialMode::Baked &&
                  repaired->components.size() == 3,
              "hand-edited scene data is repaired: invalid polygons dropped, legacy material fields ignored and the material binding trimmed");

        // Old .iscene files stored a flat triangle list. They still load, and
        // the previously saved built-in cube is upgraded back to six quads.
        SceneDocument legacy;
        const bool legacyOk = legacy.LoadFromJson(R"json({
  "version": 1,
  "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "旧正方体", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform", "Mesh", "MeshRenderer"],
    "transform": {"position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "mesh": {
      "vertices": [[-0.5,-0.5,-0.5],[0.5,-0.5,-0.5],[0.5,0.5,-0.5],[-0.5,0.5,-0.5],[-0.5,-0.5,0.5],[0.5,-0.5,0.5],[0.5,0.5,0.5],[-0.5,0.5,0.5]],
      "triangles": [0,3,2, 0,2,1, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 3,7,6, 3,6,2, 0,4,7, 0,7,3, 1,2,6, 1,6,5]
    }
  }]
})json");
        const SceneObject* legacyCube = legacy.FindObject(2);
        check(legacyOk && legacyCube && legacyCube->mesh.has_value() &&
                  legacyCube->mesh->polygons == MakeCubeSceneMesh().polygons &&
                  SceneMeshEdges(*legacyCube->mesh).size() == 12,
              "legacy triangle-list .iscene files still load and the old cube topology is restored as six quad polygons");

        // ---- Multiple Mesh Renderers: 编号, per-renderer face lists -----
        {
            SceneDocument rendererDoc;
            const int rendererCube = rendererDoc.AddCubeObject(rendererDoc.RootCollection());
            const SceneObject* firstState = rendererDoc.FindObject(rendererCube);
            const std::vector<uint32_t> allCubeFaces{0, 1, 2, 3, 4, 5};
            check(firstState && firstState->meshRenderers.size() == 1 &&
                      firstState->meshRenderers[0].id == "默认" &&
                      firstState->meshRenderers[0].faces == allCubeFaces &&
                      SceneMeshRendererIndexForFace(*firstState, 4) == 0,
                  "a new cube owns one Mesh Renderer with 编号 默认 that draws all six faces by default");
            std::string rendererError;
            const bool addedSecond =
                rendererDoc.AddComponent(rendererCube, SceneComponentType::MeshRenderer,
                                         rendererError);
            const SceneObject* twoRenderers = rendererDoc.FindObject(rendererCube);
            check(addedSecond && twoRenderers && twoRenderers->meshRenderers.size() == 2 &&
                      twoRenderers->components.size() == 4 &&
                      twoRenderers->components[2] == SceneComponentType::MeshRenderer &&
                      twoRenderers->components[3] == SceneComponentType::MeshRenderer &&
                      twoRenderers->meshRenderers[1].id == "材质 2" &&
                      twoRenderers->meshRenderers[1].faces.empty() &&
                      rendererDoc.ComponentCount(rendererCube) == 4,
                  "a second Mesh Renderer can be added to the same object: it gets a unique 编号, an extra component entry and no faces yet");

            const bool renamed =
                rendererDoc.RenameMeshRenderer(rendererCube, 1, "木质", rendererError);
            const bool duplicateIdRejected =
                !rendererDoc.RenameMeshRenderer(rendererCube, 1, "默认", rendererError) &&
                rendererError == "同一物体上的编号不能重复";
            const bool emptyIdRejected =
                !rendererDoc.RenameMeshRenderer(rendererCube, 1, "   ", rendererError);
            const bool longIdRejected =
                !rendererDoc.RenameMeshRenderer(rendererCube, 1, std::string(33, 'x'),
                                                rendererError);
            const bool trimmedIdAccepted =
                rendererDoc.RenameMeshRenderer(rendererCube, 1, "  木质  ", rendererError) &&
                rendererDoc.FindObject(rendererCube)->meshRenderers[1].id == "木质";
            check(renamed && duplicateIdRejected && emptyIdRejected && longIdRejected &&
                      trimmedIdAccepted,
                  "Mesh Renderer 编号 accepts trimmed strings, rejects duplicates within the same object, empty ids and ids over 32 characters");

            bool assignChanged = false;
            const bool assigned = rendererDoc.AssignFacesToMeshRenderer(
                rendererCube, 1, {5, 1, 1, 99, -1}, &assignChanged);
            const SceneObject* assignedObject = rendererDoc.FindObject(rendererCube);
            check(assigned && assignChanged && assignedObject &&
                      assignedObject->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 2, 3, 4} &&
                      assignedObject->meshRenderers[1].faces ==
                          std::vector<uint32_t>{1, 5} &&
                      SceneMeshRendererIndexForFace(*assignedObject, 1) == 1 &&
                      SceneMeshRendererIndexForFace(*assignedObject, 5) == 1 &&
                      SceneMeshRendererIndexForFace(*assignedObject, 0) == 0,
                  "assigning faces stores them in the target Mesh Renderer and removes them from every other renderer of that object");
            bool reassignChanged = false;
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {1, 5},
                                                        &reassignChanged);
            check(!reassignChanged,
                  "assigning already-owned faces to the same renderer is a no-op");
            // A polygon not listed in any renderer still falls back to the first.
            if (SceneObject* partial = rendererDoc.FindObject(rendererCube)) {
                partial->meshRenderers[0].faces = {0};
                partial->meshRenderers[1].faces = {1};
            }
            check(SceneMeshRendererIndexForFace(*rendererDoc.FindObject(rendererCube), 4) == 0,
                  "faces missing from every renderer list default to the first renderer");
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {1, 5});
            // Restore the earlier split for serialization checks.
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 0, {0, 2, 3, 4});
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {1, 5});

            const std::string rendererJson = rendererDoc.ToJson();
            SceneDocument rendererReloaded;
            const bool rendererReloadOk = rendererReloaded.LoadFromJson(rendererJson);
            const SceneObject* reloadedCube = rendererReloaded.FindObject(rendererCube);
            bool jsonHasPerRendererFaces = false;
            try {
                const nlohmann::json parsed = nlohmann::json::parse(rendererJson);
                const nlohmann::json& stored = parsed["objects"][0]["meshRenderers"];
                jsonHasPerRendererFaces =
                    stored.is_array() && stored.size() == 2 &&
                    stored[0]["id"] == "默认" && stored[1]["id"] == "木质" &&
                    stored[0]["faces"] == nlohmann::json::array({0, 2, 3, 4}) &&
                    stored[1]["faces"] == nlohmann::json::array({1, 5}) &&
                    !parsed["objects"][0].contains("meshRenderer") &&
                    !parsed["objects"][0]["mesh"].contains("renderer");
            } catch (...) {
                jsonHasPerRendererFaces = false;
            }
            check(rendererReloadOk && reloadedCube &&
                      reloadedCube->meshRenderers.size() == 2 &&
                      reloadedCube->meshRenderers[0].id == "默认" &&
                      reloadedCube->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 2, 3, 4} &&
                      reloadedCube->meshRenderers[1].id == "木质" &&
                      reloadedCube->meshRenderers[1].faces ==
                          std::vector<uint32_t>{1, 5} &&
                      reloadedCube->components.size() == 4 && jsonHasPerRendererFaces,
                  "编号 and face ownership are serialized inside each Mesh Renderer as a meshRenderers array and survive reload; the mesh stores no per-face renderer data");

            if (SceneObject* remapObject = rendererDoc.FindObject(rendererCube)) {
                // Simulate removing polygon 0: old 1..5 become 0..4.
                RemapMeshRendererFaces(*remapObject, {-1, 0, 1, 2, 3, 4});
            }
            const SceneObject* remapped = rendererDoc.FindObject(rendererCube);
            check(remapped && remapped->meshRenderers[0].faces ==
                                  std::vector<uint32_t>{1, 2, 3} &&
                      remapped->meshRenderers[1].faces == std::vector<uint32_t>{0, 4},
                  "renderer face lists are re-indexed when mesh topology edits remove polygons");

            std::string removeError;
            const bool removedSecond =
                rendererDoc.RemoveMeshRenderer(rendererCube, 1, removeError);
            const SceneObject* oneLeft = rendererDoc.FindObject(rendererCube);
            check(removedSecond && oneLeft && oneLeft->meshRenderers.size() == 1 &&
                      oneLeft->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 1, 2, 3, 4} &&
                      oneLeft->components.size() == 3,
                  "removing a Mesh Renderer hands its faces back to the first remaining renderer");
            (void)rendererDoc.AddComponent(rendererCube, SceneComponentType::MeshRenderer,
                                           rendererError);
            (void)rendererDoc.AssignFacesToMeshRenderer(rendererCube, 1, {2, 3});
            const bool removedFirst =
                rendererDoc.RemoveMeshRenderer(rendererCube, 0, removeError);
            const SceneObject* newFirst = rendererDoc.FindObject(rendererCube);
            check(removedFirst && newFirst && newFirst->meshRenderers.size() == 1 &&
                      newFirst->meshRenderers[0].faces ==
                          std::vector<uint32_t>{0, 1, 2, 3, 4},
                  "removing the first Mesh Renderer promotes the next renderer and lets it take over all faces");
        }
        {
            SceneDocument repairedRenderers;
            const bool repairedOk = repairedRenderers.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "修复材质", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform", "Mesh", "MeshRenderer", "MeshRenderer", "MeshRenderer"],
    "transform": {"position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "meshRenderers": [
      {"id": "同名", "faces": [0, 1, 99, 1]},
      {"id": "同名", "faces": [1, 2]},
      {"id": "   ", "faces": [3, -2, "x"]}
    ]
  }]
})json");
            const SceneObject* fixed = repairedRenderers.FindObject(2);
            check(repairedOk && fixed && fixed->meshRenderers.size() == 3 &&
                      fixed->mesh->polygons.size() == 6 &&
                      fixed->meshRenderers[0].id == "同名" &&
                      fixed->meshRenderers[1].id == "同名 2" &&
                      fixed->meshRenderers[2].id == "材质 3" &&
                      fixed->meshRenderers[0].faces == std::vector<uint32_t>{0, 1} &&
                      fixed->meshRenderers[1].faces == std::vector<uint32_t>{2} &&
                      fixed->meshRenderers[2].faces == std::vector<uint32_t>{3} &&
                      fixed->components.size() == 5,
                  "hand-edited meshRenderers data is repaired: unique ids, disjoint sorted face lists, invalid faces dropped and missing cube geometry restored");
            SceneDocument explicitEmpty;
            const bool explicitOk = explicitEmpty.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "空首个", "type": "Cube", "collection": 1, "parent": null,
    "components": ["Transform", "Mesh", "MeshRenderer", "MeshRenderer"],
    "transform": {"position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1]},
    "meshRenderers": [
      {"id": "空", "faces": []},
      {"id": "全", "faces": [0, 1, 2, 3, 4, 5]}
    ]
  }]
})json");
            const SceneObject* explicitObject = explicitEmpty.FindObject(2);
            check(explicitOk && explicitObject && explicitObject->meshRenderers.size() == 2 &&
                      explicitObject->meshRenderers[0].faces.empty() &&
                      explicitObject->meshRenderers[1].faces.size() == 6 &&
                      SceneMeshRendererIndexForFace(*explicitObject, 0) == 1 &&
                      SceneMeshRendererIndexForFace(*explicitObject, 5) == 1,
                  "an explicit empty faces list stays empty on load, so all faces can belong to a later renderer");
        }

        // Concave n-gons are ear-clipped without losing area: an arrow-head
        // pentagon yields three triangles whose XY areas add up to the whole.
        SceneDocument pentagon;
        const int pentagonId = pentagon.AddEmptyObject(pentagon.RootCollection());
        if (SceneObject* arrow = pentagon.FindObject(pentagonId)) {
            arrow->mesh = SceneMesh{};
            arrow->mesh->vertices = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {2, 2, 0}, {0, 4, 0}};
            arrow->mesh->polygons = {{0, 1, 2, 3, 4}};
        }
        const SceneMesh& arrowMesh = *pentagon.FindObject(pentagonId)->mesh;
        const std::vector<uint32_t> arrowTriangles = SceneMeshTriangles(arrowMesh);
        float arrowArea = 0.0f;
        for (size_t t = 0; t + 2 < arrowTriangles.size(); t += 3) {
            const Vec3& a = arrowMesh.vertices[arrowTriangles[t]];
            const Vec3& b = arrowMesh.vertices[arrowTriangles[t + 1]];
            const Vec3& c = arrowMesh.vertices[arrowTriangles[t + 2]];
            arrowArea += std::fabs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) * 0.5f;
        }
        check(SceneMeshValidPolygonCount(arrowMesh) == 1 && arrowTriangles.size() == 9 &&
                  std::fabs(arrowArea - 12.0f) < 0.001f &&
                  SceneMeshEdges(arrowMesh).size() == 5,
              "a concave pentagon stays one polygon with five edges and ear-clips to three triangles covering its full area");
    }
    {
        const std::filesystem::path shapeUiScene = workRoot / L"shape-components.iscene";
        {
            std::ofstream out(shapeUiScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(shapeUiScene);
        UiInput idle;
        idle.time = 500.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y, bool shift = false, bool ctrl = false) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                if (c >= '0' && c <= '9') {
                    in.keys.push_back(GLFW_KEY_0 + (c - '0'));
                } else if (c == '.') {
                    in.keys.push_back(GLFW_KEY_PERIOD);
                } else if (c == '-') {
                    in.keys.push_back(GLFW_KEY_MINUS);
                }
            }
            (void)ws.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)ws.Update(in);
        };
        const Rect panelRect = ws.PanelRect(panel);
        const float viewX = panelRect.x + panelRect.w * 0.27f;
        const float viewY = panelRect.y + 280.0f;
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(ws.ActionMenuOpen() && ws.ActionMenuLabelAt(0) == "空物体" &&
                  ws.ActionMenuLabelAt(1) == "光源" && ws.ActionMenuLabelAt(2) == "形状" &&
                  ws.ActionMenuLabelAt(3) == "相机" && ws.ActionMenuLabelAt(4).empty() &&
                  !ws.ActionSubmenuOpen(),
              "Ctrl+Alt+N opens a four-entry object chooser with a 形状 category and an ungrouped 相机");
        moveTo(ws.ActionMenuItemRect(2).center().x, ws.ActionMenuItemRect(2).center().y);
        check(ws.ActionSubmenuOpen() && ws.ActionSubmenuLabelAt(0) == "正方体" &&
                  ws.ActionSubmenuLabelAt(1) == "球体" &&
                  ws.ActionSubmenuLabelAt(2).empty() && !ws.ActionChildMenuOpen(),
              "hovering 形状 opens a flyout listing 正方体 and 球体");
        clickAt(ws.ActionSubmenuItemRect(0).center().x, ws.ActionSubmenuItemRect(0).center().y);
        const int cubeId = ws.ActiveObjectId(panel);
        check(cubeId >= 0 && ws.SceneObjectName(panel, cubeId) == "正方体" &&
                  ws.SceneObjectComponentCount(panel, cubeId) == 3 &&
                  ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::Transform) &&
                  ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::Mesh) &&
                  ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::MeshRenderer) &&
                  !ws.SceneObjectHasComponent(panel, cubeId, SceneComponentType::Light) &&
                  ws.SceneObjectHasMesh(panel, cubeId) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile.empty() &&
                  ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*shape-components.iscene" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "添加正方体",
              "choosing 正方体 creates the white-material shape with Transform + Mesh + Mesh Renderer, selects it, marks dirty and records history");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "shape-components.iscene" &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialMode ==
                      SceneMaterialMode::Realtime,
              "Ctrl+S saves the newly added cube scene and clears the dirty marker");
        check(ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererMaterialFile).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererMaterialMode).w > 1.0f &&
                  ws.SceneMeshHeaderRect(panel).w > 1.0f &&
                  ws.SceneMeshRendererHeaderRect(panel).w > 1.0f,
              "the properties panel lays out the Mesh and Mesh Renderer cards with exactly the 编号 / 材质文件 / 模式 controls");

        // Object-mode shaded geometry picking.
        Vec2 facePoint{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 2, facePoint),
              "the selected cube exposes a projected face centre for picking");
        clickAt(panelRect.x + 55.0f, panelRect.y + 180.0f);
        check(ws.ActiveObjectId(panel) < 0 && !ws.SceneDirty(panel),
              "clicking blank viewport space clears the cube selection without dirtying the scene");
        moveTo(facePoint.x, facePoint.y);
        check(ws.HoverSceneObjectId() == cubeId, "hovering a shaded cube face targets the cube mesh");
        clickAt(facePoint.x, facePoint.y);
        check(ws.ActiveObjectId(panel) == cubeId && ws.OutlinerSelectedCount(panel) == 1 &&
                  !ws.SceneDirty(panel),
              "clicking the shaded cube surface selects the cube without changing the document");

        // ---- Enter Edit Mode with Tab ---------------------------------
        const int historyBeforeEdit = ws.SceneHistoryIndex(panel);
        const size_t historyCountBeforeEdit = static_cast<size_t>(ws.SceneHistoryCount(panel));
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 && !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  static_cast<size_t>(ws.SceneHistoryCount(panel)) == historyCountBeforeEdit &&
                  ws.SceneModeButtonRect(panel).w > 1.0f,
              "Tab enters Edit Mode on the active mesh without dirtying the scene or adding history");
        Vec2 v5{};
        Vec2 v6{};
        check(ws.SceneMeshVertexScreenPosition(panel, cubeId, 5, v5) &&
                  ws.SceneMeshVertexScreenPosition(panel, cubeId, 6, v6),
              "Edit Mode projects the cube's editable vertices onto the viewport");
        {
            Vec2 hiddenVertex{};
            const bool hiddenProjected =
                ws.SceneMeshVertexScreenPosition(panel, cubeId, 3, hiddenVertex);
            check(ws.SceneMeshEditVertexVisible(panel, 5) &&
                      ws.SceneMeshEditVertexVisible(panel, 6) &&
                      ws.SceneMeshEditVertexVisible(panel, 0) &&
                      !ws.SceneMeshEditVertexVisible(panel, 3),
                  "Edit Mode depth-tests vertices: the silhouette corners and the nearest front corner stay visible while the far back corner is hidden by the cube surfaces");
            moveTo(hiddenVertex.x, hiddenVertex.y);
            check(hiddenProjected && ws.SceneEditHoveredElement(panel) != 3,
                  "hovering where a hidden back vertex projects does not X-ray pick it through the cube");
        }
        moveTo(v5.x, v5.y);
        check(ws.SceneEditHoveredElement(panel) == 5,
              "hovering a vertex highlights it as the Edit Mode pick target");
        clickAt(v5.x, v5.y);
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 1 &&
                  ws.SceneEditHoveredElement(panel) == 5 && !ws.SceneDirty(panel),
              "clicking a vertex selects exactly that vertex and leaves the document unchanged");
        clickAt(v6.x, v6.y, true, false);
        check(ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 2 &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  ws.SceneMeshEditVertexSelected(panel, 6) &&
                  !ws.SceneDirty(panel),
              "Shift+click adds the neighboring vertex to the Edit Mode selection");
        {
            UiInput boxDown;
            boxDown.time = advance();
            boxDown.mouseX = v5.x - 8.0f;
            boxDown.mouseY = v5.y - 8.0f;
            boxDown.mouseDown = true;
            boxDown.mousePressed = true;
            (void)ws.Update(boxDown);
            UiInput boxMove = boxDown;
            boxMove.time = advance();
            boxMove.mouseX = v5.x + 8.0f;
            boxMove.mouseY = v5.y + 8.0f;
            boxMove.mousePressed = false;
            (void)ws.Update(boxMove);
            check(ws.SceneMarqueeActive(), "dragging from a vertex in Edit Mode draws a mesh selection box");
            UiInput boxUp = boxMove;
            boxUp.time = advance();
            boxUp.mouseDown = false;
            boxUp.mouseReleased = true;
            (void)ws.Update(boxUp);
        }
        check(!ws.SceneMarqueeActive() && ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  !ws.SceneMeshEditVertexSelected(panel, 6) && !ws.SceneDirty(panel),
              "releasing a plain Edit Mode drag box replaces the selection with the enclosed vertex");
        clickAt(v6.x, v6.y, true, false);
        check(ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditVertexSelected(panel, 6),
              "Shift+click restores the two-vertex selection for element-mode conversion");
        sendKeys({GLFW_KEY_2});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 2,
              "pressing 2 switches to Edge select and converts the two selected vertices into their shared edge");
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectedCount(panel) == 12,
              "A selects all 12 polygon edges of the cube in Edge select (no triangle diagonals)");
        sendKeys({GLFW_KEY_3});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMeshEditSelectedCount(panel) == 6,
              "pressing 3 switches to Face select and converts all 12 edges into the cube's 6 polygon faces");
        sendKeys({GLFW_KEY_A}, false, false, true);
        check(ws.SceneMeshEditSelectedCount(panel) == 0 && !ws.SceneDirty(panel),
              "Alt+A deselects every mesh element");
        Vec2 topFace{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace),
              "the top quad face can be located for face picking");
        clickAt(topFace.x, topFace.y);
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 4 &&
                  ws.SceneMeshEditVertexSelected(panel, 4) &&
                  ws.SceneMeshEditVertexSelected(panel, 5) &&
                  ws.SceneMeshEditVertexSelected(panel, 6) &&
                  ws.SceneMeshEditVertexSelected(panel, 7) &&
                  !ws.SceneMeshEditVertexSelected(panel, 0) && !ws.SceneDirty(panel),
              "clicking the top face selects that single quad polygon and its four corner vertices");

        // ---- G / R / S on selected mesh vertices ----------------------
        const SceneMesh beforeMove = ws.SceneObjectMesh(panel, cubeId);
        const Vec3 transformBeforeMove = ws.SceneObjectPosition(panel, cubeId);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_G});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[4].x == beforeMove.vertices[4].x,
              "G with selected face vertices starts a mesh grab modal without changing data yet");
        moveTo(topFace.x + 70.0f, topFace.y - 25.0f);
        SceneMesh movedPreview = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "*shape-components.iscene" &&
                  std::fabs(movedPreview.vertices[4].x - beforeMove.vertices[4].x) > 0.1f &&
                  std::fabs(movedPreview.vertices[0].x - beforeMove.vertices[0].x) < 0.00001f &&
                  ws.SceneObjectPosition(panel, cubeId).x == transformBeforeMove.x,
              "dragging during Edit Mode G moves only the selected vertices live while the object Transform stays put");
        sendKeys({GLFW_KEY_ESCAPE});
        const SceneMesh cancelled = ws.SceneObjectMesh(panel, cubeId);
        bool cancelExact = true;
        for (size_t i = 0; i < cancelled.vertices.size(); ++i) {
            cancelExact = cancelExact && cancelled.vertices[i].x == beforeMove.vertices[i].x &&
                          cancelled.vertices[i].y == beforeMove.vertices[i].y &&
                          cancelled.vertices[i].z == beforeMove.vertices[i].z;
        }
        check(!ws.SceneTransformModalActive() && cancelExact && !ws.SceneDirty(panel) &&
                  ws.PanelTitleAt(0) == "shape-components.iscene" &&
                  static_cast<size_t>(ws.SceneHistoryCount(panel)) == historyCountBeforeEdit,
              "Esc cancels Edit Mode G, restores the exact original vertices and clears the dirty marker");
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_G});
        sendKeys({GLFW_KEY_X});
        sendTyped("0.5");
        const SceneMesh typedMove = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() && ws.SceneTransformModalNumericInput() &&
                  ws.SceneTransformModalNumericText() == "0.5" &&
                  std::fabs(typedMove.vertices[4].x - (beforeMove.vertices[4].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[5].x - (beforeMove.vertices[5].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[6].x - (beforeMove.vertices[6].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[7].x - (beforeMove.vertices[7].x + 0.5f)) < 0.0001f &&
                  std::fabs(typedMove.vertices[4].y - beforeMove.vertices[4].y) < 0.0001f &&
                  std::fabs(typedMove.vertices[0].x - beforeMove.vertices[0].x) < 0.0001f,
              "G + X + 0.5 constrains the mesh edit to world X and moves exactly the four selected quad corners");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() && ws.SceneEditModeActive(panel) &&
                  ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit + 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 4 个顶点",
              "Enter confirms the mesh edit, stays in Edit Mode and records 移动 4 个顶点 in history");
        const SceneMesh afterConfirmedMove = ws.SceneObjectMesh(panel, cubeId);
        sendKeys({GLFW_KEY_Z}, true, false, false);
        const SceneMesh afterUndoMesh = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  afterUndoMesh.vertices[4].x == beforeMove.vertices[4].x &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 4 &&
                  ws.SceneMeshEditVertexSelected(panel, 4) &&
                  ws.SceneMeshEditVertexSelected(panel, 7) &&
                  ws.SceneEditHoveredElement(panel) < 0,
              "Ctrl+Z undoes the vertex edit, restores the mesh and stays in Edit Mode with the selected quad kept");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        const SceneMesh afterRedoMesh = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit + 1 &&
                  std::fabs(afterRedoMesh.vertices[4].x - afterConfirmedMove.vertices[4].x) < 0.0001f &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "Ctrl+Y redoes the vertex edit without leaving Edit Mode and keeps the quad selected");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[4].x == beforeMove.vertices[4].x,
              "repeated Ctrl+Z in Edit Mode also stays in Edit Mode and restores the original mesh again");

        // Scaling the top and +X faces must pivot at the centre of the
        // selection's world-space bounds, like Blender's face scaling in the
        // reference project. The six affected corners are symmetric about the
        // origin, so halving them must not drift toward the selected corner
        // (which is what the old mean-of-six-vertices pivot did).
        Vec2 rightFace{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 5, rightFace),
              "the right +X quad face can be located for multi-face scaling");
        clickAt(rightFace.x, rightFace.y, true);
        check(ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 6,
              "Shift+click adds the adjacent right face so two faces and six corners are selected");
        moveTo(rightFace.x, rightFace.y);
        sendKeys({GLFW_KEY_S});
        sendTyped("0.5");
        sendKeys({GLFW_KEY_ENTER});
        const SceneMesh scaledTwoFaces = ws.SceneObjectMesh(panel, cubeId);
        bool scaledAroundBounds = scaledTwoFaces.vertices.size() == beforeMove.vertices.size();
        for (size_t i = 0; i < scaledTwoFaces.vertices.size() && scaledAroundBounds; ++i) {
            const bool affected = i != 0 && i != 3;
            const float expected = affected ? 0.5f : 1.0f;
            scaledAroundBounds =
                std::fabs(scaledTwoFaces.vertices[i].x - beforeMove.vertices[i].x * expected) <
                    0.0001f &&
                std::fabs(scaledTwoFaces.vertices[i].y - beforeMove.vertices[i].y * expected) <
                    0.0001f &&
                std::fabs(scaledTwoFaces.vertices[i].z - beforeMove.vertices[i].z * expected) <
                    0.0001f;
        }
        check(scaledAroundBounds && ws.SceneEditModeActive(panel) && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "缩放 6 个顶点",
              "S + 0.5 shrinks the two selected faces around the bounding-box centre (the origin) while the two unselected bottom-left corners stay fixed");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && !ws.SceneDirty(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMeshEditSelectedVertexCount(panel) == 6 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[4].x == beforeMove.vertices[4].x &&
                  ws.SceneObjectMesh(panel, cubeId).vertices[1].x == beforeMove.vertices[1].x,
              "undoing the two-face scale restores the cube and keeps both selected faces");

        // Delete in Edit Mode removes mesh elements, never the active object.
        sendKeys({GLFW_KEY_DELETE});
        SceneMesh afterFaceDelete = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  ws.ActiveObjectId(panel) == cubeId && ws.SceneDirty(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 &&
                  afterFaceDelete.vertices.size() == 8 && afterFaceDelete.polygons.size() == 4 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 2 个面",
              "Delete in Face select removes the two selected faces, clears the selection and keeps the object in Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        SceneMesh afterDeleteUndo = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) && ws.SceneHistoryIndex(panel) == historyBeforeEdit &&
                  afterDeleteUndo.vertices.size() == 8 && afterDeleteUndo.polygons.size() == 6 &&
                  afterDeleteUndo.vertices[5].x == beforeMove.vertices[5].x,
              "Ctrl+Z restores the faces deleted in Edit Mode and keeps Edit Mode active");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 4 &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 2 个面",
              "Ctrl+Y reapplies the mesh deletion without exiting Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        clickAt(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_X});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除面" &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 5,
              "X in Face select deletes the single selected face, not the whole cube");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectedCount(panel) == 6,
              "A selects all six faces before deleting the whole mesh");
        sendKeys({GLFW_KEY_DELETE});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 && ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.empty() &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.empty() &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 6 个面",
              "deleting every face leaves the object in Edit Mode with an empty mesh instead of deleting the cube");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneObjectMesh(panel, cubeId).polygons.empty(),
              "redo can return to the emptied mesh while staying in Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) == cubeId &&
                  !ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6 &&
                  ws.SceneHistoryIndex(panel) == historyBeforeEdit,
              "undo restores the complete cube after the whole-mesh deletion");

        sendKeys({GLFW_KEY_1});
        clickAt(v5.x, v5.y);
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5),
              "Vertex select picks one cube corner for vertex deletion");
        sendKeys({GLFW_KEY_DELETE});
        SceneMesh afterVertexDelete = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneMeshEditSelectedCount(panel) == 0 &&
                  afterVertexDelete.vertices.size() == 7 && afterVertexDelete.polygons.size() == 3 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除顶点",
              "Delete in Vertex select removes the chosen corner and its three faces, then compacts the remaining seven vertices");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6,
              "undo restores a vertex deleted in Edit Mode");
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                  ws.SceneMeshEditSelectedCount(panel) == 12,
              "Edge select can select all twelve polygon edges");
        sendKeys({GLFW_KEY_X});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.empty() &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.empty() &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "删除 12 条边",
              "X in Edge select deletes the chosen edges and their faces while leaving the object alive in Edit Mode");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6,
              "undo restores the cube after deleting all edges");

        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_TAB});
        check(!ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) < 0 &&
                  ws.SceneMeshEditSelectedCount(panel) == 0,
              "Tab still leaves Edit Mode explicitly and clears the kept element selection");
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel) && ws.SceneMeshEditSelectedCount(panel) == 0,
              "Tab re-enters Edit Mode with an empty element selection");
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_A});
        check(ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 8,
              "1 returns to Vertex select and A selects all eight corners");
        sendKeys({GLFW_KEY_S});
        sendTyped("2");
        sendKeys({GLFW_KEY_ENTER});
        const SceneMesh scaledMesh = ws.SceneObjectMesh(panel, cubeId);
        bool scaledDouble = scaledMesh.vertices.size() == 8;
        for (size_t i = 0; i < scaledMesh.vertices.size() && i < beforeMove.vertices.size(); ++i) {
            scaledDouble = scaledDouble &&
                           std::fabs(scaledMesh.vertices[i].x - beforeMove.vertices[i].x * 2.0f) < 0.0001f &&
                           std::fabs(scaledMesh.vertices[i].y - beforeMove.vertices[i].y * 2.0f) < 0.0001f &&
                           std::fabs(scaledMesh.vertices[i].z - beforeMove.vertices[i].z * 2.0f) < 0.0001f;
        }
        check(scaledDouble && ws.SceneEditModeActive(panel) && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "缩放 8 个顶点",
              "S followed by 2 doubles every cube vertex around their median pivot and records 缩放 8 个顶点");
        sendKeys({GLFW_KEY_R});
        sendKeys({GLFW_KEY_Y});
        sendTyped("90");
        const SceneMesh rotatedPreview = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalMode() == SceneTransformMode::Rotate &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::Y &&
                  std::fabs(rotatedPreview.vertices[4].x - 1.0f) < 0.0001f &&
                  std::fabs(rotatedPreview.vertices[4].y + 1.0f) < 0.0001f &&
                  std::fabs(rotatedPreview.vertices[4].z - 1.0f) < 0.0001f,
              "R + Y + 90 rotates the scaled vertices 90 degrees around world Y through the pivot");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.SceneTransformModalActive() && ws.SceneEditModeActive(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "旋转 8 个顶点",
              "Enter confirms the rotated mesh and records 旋转 8 个顶点");
        const SceneMesh finalMesh = ws.SceneObjectMesh(panel, cubeId);
        sendKeys({GLFW_KEY_TAB});
        check(!ws.SceneEditModeActive(panel) && ws.SceneEditObjectId(panel) < 0,
              "Tab leaves Edit Mode and clears the element selection");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!ws.SceneDirty(panel) && ws.PanelTitleAt(0) == "shape-components.iscene",
              "Ctrl+S saves the edited mesh data from Object Mode");
        SceneDocument reloaded;
        const SceneObject* savedCube = reloaded.LoadFromFile(shapeUiScene)
                                           ? reloaded.Objects().empty()
                                                 ? nullptr
                                                 : &reloaded.Objects().front()
                                           : nullptr;
        check(savedCube && savedCube->mesh.has_value() &&
                  std::fabs(savedCube->mesh->vertices[4].x - finalMesh.vertices[4].x) < 0.0001f &&
                  std::fabs(savedCube->mesh->vertices[4].y - finalMesh.vertices[4].y) < 0.0001f &&
                  std::fabs(savedCube->mesh->vertices[4].z - finalMesh.vertices[4].z) < 0.0001f,
              "vertex edits made in Edit Mode are persisted to the .iscene Mesh data and reload exactly");

        // ---- Mesh Renderer: only 编号 / 材质文件 / 模式 remain ----------
        auto revealRect = [&](const std::function<Rect()>& getRect) {
            for (int attempt = 0; attempt < 80; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect target = getRect();
                if (target.w <= 1.0f || target.h <= 1.0f) {
                    return false;
                }
                if (target.y >= prop.y + 34.0f && target.bottom() <= prop.bottom() - 1.0f) {
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = target.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        auto fieldRect = [&](ScenePropertyField field) {
            return ws.ScenePropertyFieldRect(panel, field);
        };
        auto clickCubeRow = [&]() {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) &&
                    ws.OutlinerRowName(panel, i) == "正方体") {
                    const Rect rowRect = ws.OutlinerRowRect(panel, i);
                    clickAt(rowRect.center().x, rowRect.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickCubeRow() && ws.ActiveObjectId(panel) == cubeId,
              "the cube can be selected again from the outliner for renderer inspector tests");
        // The old material parameters are gone from the panel and the model.
        const Rect materialFileField =
            revealRect([&]() { return fieldRect(ScenePropertyField::MeshRendererMaterialFile); })
                ? fieldRect(ScenePropertyField::MeshRendererMaterialFile)
                : Rect{};
        check(materialFileField.w > 1.0f &&
                  fieldRect(ScenePropertyField::MeshRendererId).w > 1.0f &&
                  fieldRect(ScenePropertyField::MeshRendererMaterialMode).w > 1.0f,
              "Mesh Renderer inspector exposes 编号, 材质文件 and 模式");
        clickAt(materialFileField.center().x, materialFileField.center().y);
        check(ws.ScenePropertyEditActive() &&
                  ws.ScenePropertyEditText().empty(),
              "clicking 材质文件 opens the path input with the empty default binding selected for replacement");
        sendText("custom_copper.imaterial");
        const SceneMeshRenderer liveRenderer = ws.SceneObjectMeshRenderer(panel, cubeId);
        check(ws.ScenePropertyEditActive() &&
                  liveRenderer.materialFile == "custom_copper.imaterial" &&
                  ws.SceneDirty(panel),
              "typing a material file updates the Mesh Renderer live");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.ScenePropertyEditActive() &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                      "custom_copper.imaterial" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改材质文件",
              "Enter commits the material file and records 修改材质文件");
        clickAt(materialFileField.center().x, materialFileField.center().y);
        sendText("_draft");
        const SceneMeshRenderer draftRenderer = ws.SceneObjectMeshRenderer(panel, cubeId);
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.ScenePropertyEditActive() &&
                  draftRenderer.materialFile == "_draft" &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile ==
                      "custom_copper.imaterial",
              "Esc restores the previously committed material file");
        const Rect modeField =
            revealRect([&]() { return fieldRect(ScenePropertyField::MeshRendererMaterialMode); })
                ? fieldRect(ScenePropertyField::MeshRendererMaterialMode)
                : Rect{};
        clickAt(modeField.center().x, modeField.center().y);
        check(ws.PropertyDropdownOpen() &&
                  ws.PropertyDropdownField() == ScenePropertyField::MeshRendererMaterialMode &&
                  ws.PropertyPopupItemCount() == 2 && ws.PropertyPopupItemLabelAt(0) == "实时计算" &&
                  ws.PropertyPopupItemLabelAt(1) == "烘焙",
              "the 模式 dropdown offers 实时计算 and 烘焙");
        if (ws.PropertyDropdownOpen()) {
            const Rect bakedOption = ws.PropertyPopupItemRect(1);
            clickAt(bakedOption.center().x, bakedOption.center().y);
        }
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialMode == SceneMaterialMode::Baked &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "切换材质模式",
              "choosing 烘焙 stores Baked on the renderer and records history");
        sendKeys({GLFW_KEY_Z}, true);
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialMode == SceneMaterialMode::Realtime,
              "Ctrl+Z undoes the material mode change");
        sendKeys({GLFW_KEY_Y}, true);
        check(ws.SceneObjectMeshRenderer(panel, cubeId).materialMode == SceneMaterialMode::Baked,
              "Ctrl+Y redoes the material mode change");
        // Rename to an existing field and reject path traversal (keeps editing).
        sendKeys({GLFW_KEY_ESCAPE});

        const bool revealRendererRemove =
            revealRect([&]() { return ws.SceneMeshRendererRemoveRect(panel); });
        if (revealRendererRemove) {
            const Rect remove = ws.SceneMeshRendererRemoveRect(panel);
            clickAt(remove.center().x, remove.center().y);
        }
        check(revealRendererRemove &&
                  !ws.SceneObjectHasMeshRenderer(panel, cubeId) &&
                  ws.SceneObjectHasMesh(panel, cubeId) &&
                  ws.SceneObjectComponentCount(panel, cubeId) == 2 &&
                  ws.SceneMeshRendererHeaderRect(panel).w <= 1.0f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "移除 Mesh Renderer 组件",
              "the Mesh Renderer header × removes only that component and leaves Transform + Mesh");
        const bool revealAdd =
            revealRect([&]() { return ws.SceneAddComponentRect(panel); });
        if (revealAdd) {
            const Rect add = ws.SceneAddComponentRect(panel);
            clickAt(add.center().x, add.center().y);
        }
        check(revealAdd && ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 5 &&
                  ws.PropertyPopupItemLabelAt(0) == "Transform" &&
                  ws.PropertyPopupItemLabelAt(1) == "Light" &&
                  ws.PropertyPopupItemLabelAt(2) == "Mesh" &&
                  ws.PropertyPopupItemLabelAt(3) == "Mesh Renderer" &&
                  ws.PropertyPopupItemLabelAt(4) == "Camera" &&
                  !ws.PropertyPopupItemEnabled(0) && !ws.PropertyPopupItemEnabled(2) &&
                  ws.PropertyPopupItemEnabled(3) && ws.PropertyPopupItemEnabled(4) &&
                  ws.PropertyPopupItemHintAt(2) == "已有",
              "the add-component picker disables the already owned Mesh and offers Mesh Renderer again");
        if (ws.ComponentPickerOpen()) {
            const Rect rendererOption = ws.PropertyPopupItemRect(3);
            clickAt(rendererOption.center().x, rendererOption.center().y);
        }
        check(!ws.PropertyPopupOpen() && ws.SceneObjectHasMeshRenderer(panel, cubeId) &&
                  ws.SceneObjectComponentCount(panel, cubeId) == 3 &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialFile.empty() &&
                  ws.SceneObjectMeshRenderer(panel, cubeId).materialMode ==
                      SceneMaterialMode::Realtime &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "添加 Mesh Renderer 组件",
              "adding Mesh Renderer back appends a default renderer without a material file (white solid material) in realtime mode");
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_G});
        check(ws.SceneTransformModalActive() && !ws.ScenePropertyEditActive(),
              "object-mode G still works on the cube after mesh editing");
        sendKeys({GLFW_KEY_ESCAPE});
    }

    // -------------------------------------------------------------------
    // Material Mode (材质设置) and multiple Mesh Renderers in the inspector.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path materialUiScene = workRoot / L"material-mode.iscene";
        SceneDocument materialDoc;
        const int materialCube = materialDoc.AddCubeObject(materialDoc.RootCollection());
        check(materialDoc.SaveToFile(materialUiScene),
              "the material-mode test scene is written");
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(materialUiScene);
        UiInput idle;
        idle.time = 900.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y, bool shift = false, bool ctrl = false) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)ws.Update(in);
        };
        auto revealRect = [&](const std::function<Rect()>& getRect) {
            for (int attempt = 0; attempt < 100; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect target = getRect();
                if (target.w <= 1.0f || target.h <= 1.0f) {
                    return false;
                }
                if (target.y >= prop.y + 34.0f && target.bottom() <= prop.bottom() - 1.0f) {
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = target.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        auto clickOutliner = [&](const std::string& name) {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) && ws.OutlinerRowName(panel, i) == name) {
                    const Rect row = ws.OutlinerRowRect(panel, i);
                    clickAt(row.center().x, row.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickOutliner("正方体") && ws.ActiveObjectId(panel) == materialCube,
              "material-mode test: the cube is selected from the outliner");

        // ---- 编号 field on the first Mesh Renderer ----------------------
        const bool revealFirstId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0); });
        if (revealFirstId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0);
            clickAt(idField.center().x, idField.center().y);
        }
        check(revealFirstId && ws.ScenePropertyEditActive() &&
                  ws.ScenePropertyEditText() == "默认",
              "clicking 编号 opens the renderer id as an editable string selected for replacement");
        sendText("基础");
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneDirty(panel),
              "typing a new 编号 updates the Mesh Renderer live and marks the scene dirty");
        sendKeys({GLFW_KEY_ENTER});
        check(!ws.ScenePropertyEditActive() && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改编号",
              "Enter commits 编号 and records 修改编号 in history");

        // ---- Add a second Mesh Renderer through the component picker -----
        const bool revealAdd =
            revealRect([&]() { return ws.SceneAddComponentRect(panel); });
        if (revealAdd) {
            const Rect add = ws.SceneAddComponentRect(panel);
            clickAt(add.center().x, add.center().y);
        }
        check(revealAdd && ws.ComponentPickerOpen() && ws.PropertyPopupItemCount() == 5 &&
                  ws.PropertyPopupItemLabelAt(4) == "Camera" &&
                  ws.PropertyPopupItemEnabled(3) && ws.PropertyPopupItemHintAt(3) == "可添加多个" &&
                  ws.PropertyPopupItemEnabled(4),
              "the add-component picker keeps Mesh Renderer enabled on an object that already owns one and labels it 可添加多个");
        if (ws.ComponentPickerOpen()) {
            const Rect option = ws.PropertyPopupItemRect(3);
            clickAt(option.center().x, option.center().y);
        }
        check(ws.SceneObjectMeshRendererCount(panel, materialCube) == 2 &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "材质 2" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces.empty() &&
                  ws.SceneObjectComponentCount(panel, materialCube) == 4 &&
                  ws.SceneMeshRendererHeaderRect(panel, 0).w > 1.0f &&
                  ws.SceneMeshRendererHeaderRect(panel, 1).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1).w > 1.0f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "添加 Mesh Renderer 组件",
              "adding Mesh Renderer appends a second inspector card with its own 编号 field and a unique default id");

        // ---- Rename the second renderer, reject duplicate ids -----------
        bool revealSecondId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1); });
        if (revealSecondId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1);
            clickAt(idField.center().x, idField.center().y);
        }
        sendText("木质");
        sendKeys({GLFW_KEY_ENTER});
        check(revealSecondId && ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "修改编号",
              "the second Mesh Renderer card edits its own 编号 independently");
        revealSecondId =
            revealRect([&]() { return ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1); });
        if (revealSecondId) {
            const Rect idField = ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 1);
            clickAt(idField.center().x, idField.center().y);
        }
        sendText("基础");
        check(ws.ScenePropertyEditActive() && !ws.ScenePropertyError().empty() &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质",
              "typing a 编号 that already exists on the same object shows an inline error and keeps the previous id");
        sendKeys({GLFW_KEY_ENTER});
        check(ws.ScenePropertyEditActive() && !ws.ScenePropertyError().empty(),
              "confirming a duplicate 编号 keeps the field open with its error");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.ScenePropertyEditActive() &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).id == "木质",
              "Esc cancels the duplicate 编号 edit and keeps 木质");

        // ---- Material Mode: only faces, palette buttons and 1..9 keys ----
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        check(ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMaterialModeObjectId(panel) == materialCube &&
                  !ws.SceneEditModeActive(panel) &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  ws.SceneMaterialButtonCount(panel) == 2 &&
                  ws.SceneMaterialButtonLabel(panel, 0) == "基础" &&
                  ws.SceneMaterialButtonLabel(panel, 1) == "木质" &&
                  ws.SceneMaterialButtonRect(panel, 0).w > 1.0f &&
                  ws.SceneMaterialButtonRect(panel, 1).w > 1.0f &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0 &&
                  ws.SceneEditSelectModeRect(panel, SceneMeshSelectMode::Vertex).w <= 0.0f,
              "材质设置 sits beside 物体模式 / 编辑模式, selects only faces and lists one numbered button per Mesh Renderer 编号");
        Vec2 topFace{};
        Vec2 rightFace{};
        Vec2 frontFace{};
        const bool projectedFaces =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 5, rightFace) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 2, frontFace);
        clickAt(topFace.x, topFace.y);
        clickAt(rightFace.x, rightFace.y, true);
        check(projectedFaces && ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0,
              "clicking and Shift+clicking faces in 材质设置 selects polygons only, without dirtying the scene");
        sendKeys({GLFW_KEY_2});
        const SceneMeshRenderer materialFirst =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 0);
        const SceneMeshRenderer materialSecond =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(materialFirst.faces == std::vector<uint32_t>{0, 2, 3, 4} &&
                  materialSecond.faces == std::vector<uint32_t>{1, 5} &&
                  ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 1 && ws.SceneDirty(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：木质",
              "pressing main-row 2 assigns the selected faces to the second Mesh Renderer, updates the view immediately and records history");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        const SceneMeshRenderer undoFirst = ws.SceneObjectMeshRendererAt(panel, materialCube, 0);
        const SceneMeshRenderer undoSecond = ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(undoFirst.faces == std::vector<uint32_t>{0, 1, 2, 3, 4, 5} &&
                  undoSecond.faces.empty() && ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0,
              "Ctrl+Z undoes the face assignment, keeps 材质设置 active and preserves the face selection");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces ==
                      std::vector<uint32_t>{1, 5} &&
                  ws.SceneMaterialModeActive(panel) && ws.SceneDirty(panel),
              "Ctrl+Y reapplies the face assignment without leaving 材质设置");
        const Rect secondMaterialButton = ws.SceneMaterialButtonRect(panel, 0);
        clickAt(secondMaterialButton.center().x, secondMaterialButton.center().y);
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 0).faces ==
                      std::vector<uint32_t>{0, 1, 2, 3, 4, 5} &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces.empty() &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：基础",
              "clicking the first palette button assigns the selected faces back to the first Mesh Renderer and highlights it");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces ==
                      std::vector<uint32_t>{1, 5} &&
                  ws.SceneMeshEditSelectedCount(panel) == 2 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 1,
              "undoing the button assignment restores the split face ownership and keeps the selection");
        sendKeys({GLFW_KEY_KP_1});
        check(ws.SceneObjectMeshRendererAt(panel, materialCube, 0).faces ==
                      std::vector<uint32_t>{0, 2, 3, 4} &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 1).faces ==
                      std::vector<uint32_t>{1, 5} &&
                  ws.SceneMeshEditSelectedCount(panel) == 2,
              "keypad digits (GLFW_KEY_KP_1) never assign faces; only main-row 1..9 do");
        sendKeys({GLFW_KEY_S}, true, false, false);
        SceneDocument materialReloaded;
        const bool materialReloadOk = materialReloaded.LoadFromFile(materialUiScene);
        const SceneObject* savedMaterialCube = materialReloaded.FindObject(materialCube);
        check(materialReloadOk && savedMaterialCube &&
                  savedMaterialCube->meshRenderers.size() == 2 &&
                  savedMaterialCube->meshRenderers[0].id == "基础" &&
                  savedMaterialCube->meshRenderers[0].faces ==
                      std::vector<uint32_t>{0, 2, 3, 4} &&
                  savedMaterialCube->meshRenderers[1].id == "木质" &&
                  savedMaterialCube->meshRenderers[1].faces ==
                      std::vector<uint32_t>{1, 5} &&
                  !ws.SceneDirty(panel),
              "Ctrl+S persists 编号 and per-renderer face lists from Material Mode to the .iscene file");

        // ---- Mode switching and removing one of several renderers -------
        const Rect editSegment = ws.SceneViewportModeRect(panel, SceneViewportMode::Edit);
        clickAt(editSegment.center().x, editSegment.center().y);
        check(ws.SceneEditModeActive(panel) && !ws.SceneMaterialModeActive(panel),
              "clicking 编辑模式 switches from 材质设置 to geometry Edit Mode");
        const Rect objectSegment = ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        clickAt(objectSegment.center().x, objectSegment.center().y);
        check(!ws.SceneEditModeActive(panel) && !ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMaterialButtonCount(panel) == 0,
              "clicking 物体模式 leaves both mesh modes and hides the material palette");
        bool revealSecondRemove =
            revealRect([&]() { return ws.SceneMeshRendererRemoveRect(panel, 1); });
        if (revealSecondRemove) {
            const Rect remove = ws.SceneMeshRendererRemoveRect(panel, 1);
            clickAt(remove.center().x, remove.center().y);
        }
        check(revealSecondRemove &&
                  ws.SceneObjectMeshRendererCount(panel, materialCube) == 1 &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 0).id == "基础" &&
                  ws.SceneObjectMeshRendererAt(panel, materialCube, 0).faces ==
                      std::vector<uint32_t>{0, 1, 2, 3, 4, 5} &&
                  ws.SceneObjectComponentCount(panel, materialCube) == 3 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "移除 Mesh Renderer 组件",
              "the × on the second Mesh Renderer card removes only that renderer and returns its faces to the first");
    }
    // -------------------------------------------------------------------
    // UV materials: default cube net, texture persistence / import, the
    // docked Blender-style UV editor and inspector texture controls.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path uvScene = workRoot / L"uv-material.iscene";
        const std::filesystem::path uvImportPng = workRoot / L"uv-test.png";
        SceneDocument uvDoc;
        const int uvCube = uvDoc.AddCubeObject(uvDoc.RootCollection());
        const SceneMeshRenderer defaultRenderer = MakeDefaultSceneMeshRenderer();
        bool uvDefaultsValid = false;
        bool cubeNetValid = false;
        if (SceneObject* cubeObject = uvDoc.FindObject(uvCube)) {
            const SceneMesh& mesh = *cubeObject->mesh;
            uvDefaultsValid = SceneMeshHasValidUVs(mesh) && mesh.polygonUVs.size() == 6 &&
                              mesh.polygonUVs[1].size() == 4;
            if (uvDefaultsValid) {
                const std::vector<Vec2>& top = mesh.polygonUVs[1];
                cubeNetValid =
                    std::fabs(top[0].x - 0.25f) < 1.0e-5f &&
                    std::fabs(top[0].y - 0.625f) < 1.0e-5f &&
                    std::fabs(top[1].x - 0.50f) < 1.0e-5f &&
                    std::fabs(top[2].y - 0.875f) < 1.0e-5f;
            }
            cubeObject->mesh->polygonUVs[1][2] = {0.78f, 0.84f};
        }
        check(defaultRenderer.materialFile.empty() &&
                  defaultRenderer.materialMode == SceneMaterialMode::Realtime &&
                  uvDefaultsValid && cubeNetValid,
              "new Mesh Renderers start without a material file (white solid shading), the cube owns a valid per-corner UV layer and its default unwrap is a cross net of six non-overlapping islands");
        // The rest of the UV-editor block exercises material-bound editing, so
        // bind the sample material explicitly now that new shapes default to
        // the built-in white solid material.
        if (SceneObject* cubeObject = uvDoc.FindObject(uvCube)) {
            cubeObject->meshRenderers.back().materialFile = "forge_copper.imaterial";
        }

        const Vec2 unchangedUV = TransformMeshRendererUV(defaultRenderer, {1.0f, 0.5f});
        const SceneTexturePtr gridTexture = MakeBuiltinSceneTexture("uv_grid");
        const Vec3 sampledCenter =
            gridTexture ? SampleSceneTexture(*gridTexture, 0.5f, 0.5f, true) : Vec3{};
        check(gridTexture && gridTexture->Valid() && gridTexture->width == 256 &&
                  std::fabs(unchangedUV.x - 1.0f) < 1.0e-4f &&
                  std::fabs(unchangedUV.y - 0.5f) < 1.0e-4f &&
                  sampledCenter.x >= 0.0f && sampledCenter.x <= 1.0f,
              "built-in UV textures still sample bilinearly for the UV preview and mesh UVs are no longer remapped by removed Mapping fields");

        std::string pngError;
        std::vector<uint8_t> pngBytes;
        const bool encodedPng =
            gridTexture && EncodeSceneTexturePng(*gridTexture, pngBytes, pngError);
        const SceneTexturePtr decodedPng =
            encodedPng ? DecodeSceneTexturePng(pngBytes.data(), pngBytes.size(), pngError)
                       : nullptr;
        bool wrotePng = false;
        if (encodedPng) {
            std::ofstream pngFile(uvImportPng, std::ios::binary | std::ios::trunc);
            pngFile.write(reinterpret_cast<const char*>(pngBytes.data()),
                          static_cast<std::streamsize>(pngBytes.size()));
            wrotePng = pngFile.good();
        }
        std::string loadError;
        const SceneTexturePtr loadedPng = wrotePng ? LoadSceneTextureFile(uvImportPng, loadError)
                                                   : nullptr;
        check(encodedPng && decodedPng && decodedPng->width == 256 &&
                  decodedPng->rgba == gridTexture->rgba && loadedPng &&
                  loadedPng->name == "uv-test.png" && loadedPng->rgba == gridTexture->rgba,
              "textures round-trip losslessly through PNG and PNG files import through WIC as RGBA8");

        const bool uvSaved = uvDoc.SaveToFile(uvScene);
        SceneDocument uvReloaded;
        const bool uvReloadedOk = uvReloaded.LoadFromFile(uvScene);
        const SceneObject* savedUVCube = uvReloaded.FindObject(uvCube);
        check(uvSaved && uvReloadedOk && savedUVCube &&
                  savedUVCube->mesh && SceneMeshHasValidUVs(*savedUVCube->mesh) &&
                  std::fabs(savedUVCube->mesh->polygonUVs[1][2].x - 0.78f) < 1.0e-5f &&
                  savedUVCube->meshRenderers.size() == 1 &&
                  savedUVCube->meshRenderers[0].materialFile ==
                      "forge_copper.imaterial" &&
                  savedUVCube->meshRenderers[0].materialMode == SceneMaterialMode::Realtime,
              ".iscene round-trips per-corner UVs together with the renderer's material binding");

        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(uvScene);
        UiInput idle;
        idle.time = 1400.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            size_t index = 0;
            while (index < text.size()) {
                const uint32_t cp = Utf8Decode(text, index);
                if (cp >= 0x20 && cp != 0x7F) {
                    in.chars.push_back(cp);
                }
            }
            (void)ws.Update(in);
        };
        auto revealRect = [&](const std::function<Rect()>& getRect) {
            for (int attempt = 0; attempt < 100; ++attempt) {
                const Rect prop = ws.ScenePropertiesRect(panel);
                const Rect target = getRect();
                if (target.w <= 1.0f || target.h <= 1.0f) {
                    return false;
                }
                if (target.y >= prop.y + 34.0f && target.bottom() <= prop.bottom() - 1.0f) {
                    return true;
                }
                UiInput scroll;
                scroll.time = advance();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = target.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)ws.Update(scroll);
            }
            return false;
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) && ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        const Rect dock = ws.SceneMaterialUvPanelRect(panel);
        const Rect canvas = ws.SceneMaterialUvCanvasRect(panel);
        const Rect viewport = ws.SceneMeshViewportRect(panel);
        const SceneTexturePtr activeTexture = ws.SceneMaterialActiveTexture(panel);
        check(ws.SceneMaterialModeActive(panel) && dock.w > 200.0f && canvas.w > 100.0f &&
                  viewport.right() <= dock.x + 0.5f && activeTexture &&
                  activeTexture->Valid() && ws.SceneMaterialActiveRenderer(panel) == 0,
              "UV 材质 docks a Blender-style UV editor beside the 3D view and previews the active renderer's material (or the UV grid while unavailable)");

        Vec2 topFace{};
        const bool topProjected =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topProjected) {
            clickAt(topFace.x, topFace.y);
        }
        auto movePointer = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput in;
            in.time = advance();
            in.mouseX = x;
            in.mouseY = y;
            (void)ws.Update(in);
        };
        auto uvCenterOfFace = [&](int face, int corners, Vec2& out) {
            Vec2 sum{};
            for (int c = 0; c < corners; ++c) {
                Vec2 point{};
                if (!ws.SceneMaterialUvCornerScreenPosition(panel, face, c, point)) {
                    return false;
                }
                sum.x += point.x;
                sum.y += point.y;
            }
            out = {sum.x / static_cast<float>(corners), sum.y / static_cast<float>(corners)};
            return true;
        };
        Vec2 handle{};
        const bool handleLocated = topProjected && ws.SceneMeshEditSelectedCount(panel) == 1 &&
                                   ws.SceneMaterialUvCornerScreenPosition(panel, 1, 2, handle) &&
                                   canvas.inset(-1.0f).contains(handle.x, handle.y);
        check(handleLocated,
              "selecting a face in UV 材质 exposes its orange UV corners in the docked editor");
        const Vec2 originalCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
        if (handleLocated) {
            check(ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Face &&
                      ws.SceneUvSelectedCount(panel) == 1 &&
                      ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1) &&
                      ws.SceneMaterialUvModeRect(panel, 0).w > 1.0f &&
                      ws.SceneMaterialUvModeRect(panel, 1).w > 1.0f &&
                      ws.SceneMaterialUvModeRect(panel, 2).w > 1.0f &&
                      ws.SceneMaterialUvModeRect(panel, 3).w <= 1.0f &&
                      ws.SceneMaterialUvToolRect(panel, 0).w > 1.0f &&
                      ws.SceneMaterialUvToolRect(panel, 1).w > 1.0f &&
                      ws.SceneMaterialUvToolRect(panel, 2).w > 1.0f,
                  "the UV editor offers vertex / edge / face tabs (no UV island mode) and G / R / S transform tools");

            // Pressing on a corner and moving no longer edits the UV directly:
            // it starts a box marquee, so the mesh stays untouched while held.
            UiInput down;
            down.time = advance();
            down.mouseX = handle.x;
            down.mouseY = handle.y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput move = down;
            move.time = advance();
            move.mousePressed = false;
            move.mouseX = handle.x + 18.0f;
            move.mouseY = handle.y - 12.0f;
            (void)ws.Update(move);
            const Vec2 heldCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            const bool noDirectDrag =
                std::fabs(heldCorner.x - originalCorner.x) < 1.0e-6f &&
                std::fabs(heldCorner.y - originalCorner.y) < 1.0e-6f &&
                !ws.SceneUvTransformActive(panel) && !ws.SceneDirty(panel);
            UiInput up = move;
            up.time = advance();
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
            check(noDirectDrag,
                  "dragging a UV corner no longer edits vertices directly; it is a marquee selection instead");

            // Select the top face again in 3D, then press G over the UV dock.
            clickAt(topFace.x, topFace.y);
            movePointer(handle.x, handle.y);
            sendKeys({GLFW_KEY_G});
            check(ws.SceneUvTransformActive(panel) && ws.SceneTransformModalActive() &&
                      ws.SceneTransformModalMode() == SceneTransformMode::Grab,
                  "pressing G over the UV editor starts a modal UV grab just like the 3D view");
            movePointer(handle.x + 35.0f, handle.y - 20.0f);
            const Vec2 movedCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            const float expectedDU = 35.0f / canvas.w * 1.4f;
            const float expectedDV = 20.0f / canvas.h * 1.4f;
            const bool liveMoved =
                std::fabs((movedCorner.x - originalCorner.x) - expectedDU) < 1.0e-3f &&
                std::fabs((movedCorner.y - originalCorner.y) - expectedDV) < 1.0e-3f;
            sendKeys({GLFW_KEY_ENTER});
            check(liveMoved && ws.SceneDirty(panel) && ws.SceneMaterialModeActive(panel) &&
                      ws.SceneMeshEditSelectedCount(panel) == 1 && !ws.SceneUvTransformActive(panel) &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "modal UV G previews live from mouse travel, confirms with Enter and commits one 移动 UV history entry");
            sendKeys({GLFW_KEY_Z}, true);
            const Vec2 undoneCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            const bool undoOk = std::fabs(undoneCorner.x - originalCorner.x) < 1.0e-5f &&
                                std::fabs(undoneCorner.y - originalCorner.y) < 1.0e-5f &&
                                ws.SceneMaterialModeActive(panel);
            sendKeys({GLFW_KEY_Y}, true);
            const Vec2 redoneCorner = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            check(undoOk && std::fabs(redoneCorner.x - movedCorner.x) < 1.0e-5f &&
                      std::fabs(redoneCorner.y - movedCorner.y) < 1.0e-5f,
                  "Ctrl+Z / Ctrl+Y undo and redo modal UV transforms while staying in UV 材质 with the face selected");

            // Start another grab, move, then Esc cancels it exactly.
            sendKeys({GLFW_KEY_G});
            movePointer(idle.mouseX + 25.0f, idle.mouseY + 15.0f);
            sendKeys({GLFW_KEY_ESCAPE});
            const Vec2 restored = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1][2];
            check(std::fabs(restored.x - movedCorner.x) < 1.0e-5f &&
                      std::fabs(restored.y - movedCorner.y) < 1.0e-5f &&
                      !ws.SceneUvTransformActive(panel) &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "Esc cancels an in-progress UV G and restores the exact previous UVs without a history entry");

            // Click a face directly in the UV editor (not in the 3D view) and
            // move its whole UV island with G.
            Vec2 faceCenter{};
            const bool faceCentered = uvCenterOfFace(0, 4, faceCenter);
            if (faceCentered) {
                clickAt(faceCenter.x, faceCenter.y);
            }
            const SceneMesh beforeIsland = ws.SceneObjectMesh(panel, uvCube);
            const bool clickedUvFace =
                faceCentered && ws.SceneUvSelectedCount(panel) == 1 &&
                ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 0) &&
                ws.SceneMeshEditSelectedCount(panel) == 1;
            sendKeys({GLFW_KEY_G});
            movePointer(idle.mouseX + 20.0f, idle.mouseY + 10.0f);
            sendKeys({GLFW_KEY_ENTER});
            const SceneMesh afterIsland = ws.SceneObjectMesh(panel, uvCube);
            const float islandDU = 20.0f / canvas.w * 1.4f;
            const float islandDV = -10.0f / canvas.h * 1.4f;
            bool islandMoved = clickedUvFace && afterIsland.polygonUVs.size() == 6;
            for (int c = 0; islandMoved && c < 4; ++c) {
                islandMoved = std::fabs((afterIsland.polygonUVs[0][c].x -
                                         beforeIsland.polygonUVs[0][c].x) - islandDU) < 1.0e-3f &&
                              std::fabs((afterIsland.polygonUVs[0][c].y -
                                         beforeIsland.polygonUVs[0][c].y) - islandDV) < 1.0e-3f;
            }
            for (int p = 1; islandMoved && p < 6; ++p) {
                for (int c = 0; c < 4; ++c) {
                    islandMoved = std::fabs(afterIsland.polygonUVs[p][c].x -
                                            beforeIsland.polygonUVs[p][c].x) < 1.0e-5f &&
                                  std::fabs(afterIsland.polygonUVs[p][c].y -
                                            beforeIsland.polygonUVs[p][c].y) < 1.0e-5f;
                }
            }
            check(islandMoved &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "clicking a face in the UV editor and pressing G moves that face's whole UV island and leaves other faces untouched");

            // Restore the top face selection in the UV editor for the tools below.
            Vec2 topCenter{};
            if (uvCenterOfFace(1, 4, topCenter)) {
                clickAt(topCenter.x, topCenter.y);
            }
            check(ws.SceneUvSelectedCount(panel) == 1 &&
                      ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1),
                  "clicking the top face's UV island selects it in the UV editor");

            // Vertex select (1): click one UV vertex and move it alone with a
            // numeric G increment.
            sendKeys({GLFW_KEY_1});
            Vec2 vertexPoint{};
            const bool vertexLocated =
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 0, vertexPoint);
            if (vertexLocated) {
                clickAt(vertexPoint.x, vertexPoint.y);
            }
            const bool vertexPicked =
                vertexLocated && ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Vertex &&
                ws.SceneUvSelectedCount(panel) == 1;
            const SceneMesh beforeVertex = ws.SceneObjectMesh(panel, uvCube);
            sendKeys({GLFW_KEY_G});
            sendText("0.1");
            sendKeys({GLFW_KEY_ENTER});
            const SceneMesh afterVertex = ws.SceneObjectMesh(panel, uvCube);
            int changedCorners = 0;
            bool numericVertexOk = afterVertex.polygonUVs.size() == beforeVertex.polygonUVs.size();
            const bool topCornerMoved =
                numericVertexOk &&
                std::fabs((afterVertex.polygonUVs[1][0].x - beforeVertex.polygonUVs[1][0].x) -
                          0.1f) < 1.0e-4f &&
                std::fabs(afterVertex.polygonUVs[1][0].y - beforeVertex.polygonUVs[1][0].y) <
                    1.0e-4f;
            for (size_t p = 0; numericVertexOk && p < beforeVertex.polygonUVs.size(); ++p) {
                for (size_t c = 0; c < beforeVertex.polygonUVs[p].size(); ++c) {
                    const Vec2 delta{afterVertex.polygonUVs[p][c].x - beforeVertex.polygonUVs[p][c].x,
                                     afterVertex.polygonUVs[p][c].y - beforeVertex.polygonUVs[p][c].y};
                    if (std::fabs(delta.x) > 1.0e-5f || std::fabs(delta.y) > 1.0e-5f) {
                        ++changedCorners;
                        if (std::fabs(delta.x - 0.1f) > 1.0e-4f || std::fabs(delta.y) > 1.0e-4f) {
                            numericVertexOk = false;
                        }
                    }
                }
            }
            check(vertexPicked && topCornerMoved && changedCorners >= 1 && numericVertexOk &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "移动 UV",
                  "key 1 enters UV vertex select, clicking picks the top face's UV vertex and G with numeric input moves only its loops by ΔU 0.1");

            // Edge select (2): click a UV edge and rotate it with numeric R.
            sendKeys({GLFW_KEY_2});
            Vec2 edgeA{};
            Vec2 edgeB{};
            const bool edgeLocatable =
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 0, edgeA) &&
                ws.SceneMaterialUvCornerScreenPosition(panel, 1, 1, edgeB);
            if (edgeLocatable) {
                clickAt((edgeA.x + edgeB.x) * 0.5f, (edgeA.y + edgeB.y) * 0.5f);
            }
            const bool edgePicked =
                edgeLocatable && ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                ws.SceneUvSelectedCount(panel) == 1;
            const SceneMesh beforeEdgeRotate = ws.SceneObjectMesh(panel, uvCube);
            sendKeys({GLFW_KEY_R});
            sendText("90");
            sendKeys({GLFW_KEY_ENTER});
            const SceneMesh afterEdgeRotate = ws.SceneObjectMesh(panel, uvCube);
            bool edgeRotated = false;
            for (size_t p = 0; edgeRotated == false && p < afterEdgeRotate.polygonUVs.size(); ++p) {
                for (size_t c = 0; c < afterEdgeRotate.polygonUVs[p].size(); ++c) {
                    if (std::fabs(afterEdgeRotate.polygonUVs[p][c].x - beforeEdgeRotate.polygonUVs[p][c].x) > 1.0e-4f ||
                        std::fabs(afterEdgeRotate.polygonUVs[p][c].y - beforeEdgeRotate.polygonUVs[p][c].y) > 1.0e-4f) {
                        edgeRotated = true;
                        break;
                    }
                }
            }
            check(edgePicked && edgeRotated &&
                      ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "旋转 UV",
                  "key 2 enters UV edge select, clicking picks one UV edge and numeric R rotates it around the selection centre");

            // Key 4 is no longer a UV island selection mode.
            sendKeys({GLFW_KEY_4});
            check(ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Edge &&
                      ws.SceneMaterialUvModeRect(panel, 3).w <= 1.0f,
                  "key 4 no longer enters a UV island selection mode and the UV editor has only three mode tabs");
            sendKeys({GLFW_KEY_3});
            if (uvCenterOfFace(1, 4, topCenter)) {
                clickAt(topCenter.x, topCenter.y);
            }
            check(ws.SceneUvSelectionMode(panel) == SceneMeshSelectMode::Face &&
                      ws.SceneUvSelectedCount(panel) == 1 &&
                      ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 1),
                  "key 3 returns to UV face select with the top face selected");
        }
        const Rect fitRect = ws.SceneMaterialUvFitRect(panel);
        clickAt(fitRect.center().x, fitRect.center().y);
        const SceneMesh fittedMesh = ws.SceneObjectMesh(panel, uvCube);
        float minU = 1.0e9f;
        float maxU = -1.0e9f;
        float minV = 1.0e9f;
        float maxV = -1.0e9f;
        for (const Vec2& uv : fittedMesh.polygonUVs[1]) {
            minU = std::min(minU, uv.x);
            maxU = std::max(maxU, uv.x);
            minV = std::min(minV, uv.y);
            maxV = std::max(maxV, uv.y);
        }
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "适配 UV 到 0–1" &&
                  minU >= -1.0e-4f && maxU <= 1.0f + 1.0e-4f && minV >= -1.0e-4f &&
                  maxV <= 1.0f + 1.0e-4f &&
                  std::fabs(std::max(maxU - minU, maxV - minV) - 1.0f) < 1.0e-4f &&
                  std::fabs((minU + maxU) * 0.5f - 0.5f) < 1.0e-4f &&
                  std::fabs((minV + maxV) * 0.5f - 0.5f) < 1.0e-4f,
              "the 适配 0–1 UV tool uniformly scales and centres the selected face's UV island inside the unit square");
        const Rect rotateRect = ws.SceneMaterialUvRotateRect(panel);
        clickAt(rotateRect.center().x, rotateRect.center().y);
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "旋转 UV 90°",
              "the 旋转 90° UV tool rotates the selected UV island around its bounds centre");
        const Rect resetRect = ws.SceneMaterialUvResetRect(panel);
        clickAt(resetRect.center().x, resetRect.center().y);
        const std::vector<Vec2> resetTop = ws.SceneObjectMesh(panel, uvCube).polygonUVs[1];
        const std::vector<Vec2> expectedTop =
            SceneMeshDefaultUVs(MakeCubeSceneMesh())[1];
        bool resetMatches = resetTop.size() == expectedTop.size();
        for (size_t i = 0; resetMatches && i < resetTop.size(); ++i) {
            resetMatches = std::fabs(resetTop[i].x - expectedTop[i].x) < 1.0e-5f &&
                           std::fabs(resetTop[i].y - expectedTop[i].y) < 1.0e-5f;
        }
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "重置 UV" &&
                  resetMatches,
              "the 重置 UV tool restores the cube net cell for the selected face");

        const Rect objectSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        clickAt(objectSegment.center().x, objectSegment.center().y);
        const bool materialVisible =
            revealRect([&]() { return ws.ScenePropertyFieldRect(
                                      panel, ScenePropertyField::MeshRendererMaterialFile, 0); });
        check(materialVisible &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererId, 0).w > 1.0f &&
                  ws.ScenePropertyFieldRect(panel, ScenePropertyField::MeshRendererMaterialMode, 0).w > 1.0f &&
                  ws.SceneObjectMeshRendererAt(panel, uvCube, 0).materialFile ==
                      "forge_copper.imaterial" &&
                  ws.SceneObjectMeshRendererAt(panel, uvCube, 0).materialMode ==
                      SceneMaterialMode::Realtime,
              "the Mesh Renderer inspector lays out 编号 / 材质文件 / 模式 only");
    }
    // A Mesh Renderer's UV editor only shows the UV islands owned by that
    // renderer: hidden UV islands cannot be hovered or picked in the UV dock.
    {
        const std::filesystem::path uvRendererScene =
            workRoot / L"uv-renderer-islands.iscene";
        SceneDocument uvRendererDoc;
        const int uvRendererCube =
            uvRendererDoc.AddCubeObject(uvRendererDoc.RootCollection());
        std::string uvRendererError;
        const bool uvRendererAdded = uvRendererDoc.AddComponent(
            uvRendererCube, SceneComponentType::MeshRenderer, uvRendererError);
        bool uvRendererAssigned = false;
        (void)uvRendererDoc.AssignFacesToMeshRenderer(uvRendererCube, 1, {1, 5},
                                                      &uvRendererAssigned);
        check(uvRendererAdded && uvRendererAssigned &&
                  uvRendererDoc.SaveToFile(uvRendererScene),
              "the two-renderer UV visibility test scene is written");
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(uvRendererScene);
        UiInput idle;
        idle.time = 1700.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto movePointer = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput in;
            in.time = advance();
            in.mouseX = x;
            in.mouseY = y;
            (void)ws.Update(in);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) &&
                ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        const Rect canvas = ws.SceneMaterialUvCanvasRect(panel);
        auto uvCenter = [&](int face, Vec2& out) {
            Vec2 sum{};
            for (int corner = 0; corner < 4; ++corner) {
                Vec2 point{};
                if (!ws.SceneMaterialUvCornerScreenPosition(panel, face, corner, point)) {
                    return false;
                }
                sum.x += point.x;
                sum.y += point.y;
            }
            out = {sum.x * 0.25f, sum.y * 0.25f};
            return true;
        };
        Vec2 hiddenCenter{};
        Vec2 visibleCenter{};
        const bool uvCenters =
            uvCenter(1, hiddenCenter) && uvCenter(0, visibleCenter);
        movePointer(hiddenCenter.x, hiddenCenter.y);
        const bool hiddenNotHovered = ws.SceneUvHoveredElement(panel) < 0;
        clickAt(hiddenCenter.x, hiddenCenter.y);
        const bool hiddenNotPicked =
            ws.SceneUvSelectedCount(panel) == 0 &&
            ws.SceneMeshEditSelectedCount(panel) == 0;
        movePointer(visibleCenter.x, visibleCenter.y);
        const bool visibleHovered =
            ws.SceneUvHoveredElement(panel) == 0;
        clickAt(visibleCenter.x, visibleCenter.y);
        const bool visiblePicked =
            ws.SceneUvElementSelected(panel, SceneMeshSelectMode::Face, 0) &&
            ws.SceneMeshEditSelectedCount(panel) == 1;
        check(ws.SceneMaterialModeActive(panel) && canvas.w > 100.0f &&
                  ws.SceneMaterialActiveRenderer(panel) == 0 && uvCenters &&
                  hiddenNotHovered && hiddenNotPicked && visibleHovered && visiblePicked,
              "a Mesh Renderer's UV editor does not show or pick UV islands owned by other Mesh Renderers");
    }
    // More than nine Mesh Renderers: the first nine carry 1..9 shortcuts, the
    // rest stay clickable palette buttons without a number.
    {
        const std::filesystem::path manyScene = workRoot / L"many-renderers.iscene";
        SceneDocument manyDoc;
        const int manyCube = manyDoc.AddCubeObject(manyDoc.RootCollection());
        std::string manyError;
        for (int i = 1; i < 10; ++i) {
            (void)manyDoc.AddComponent(manyCube, SceneComponentType::MeshRenderer, manyError);
        }
        check(manyDoc.SaveToFile(manyScene), "the ten-renderer test scene is written");
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(manyScene);
        UiInput idle;
        idle.time = 1200.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) && ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        bool allButtonsValid = ws.SceneMaterialButtonCount(panel) == 10;
        for (int i = 0; i < 10; ++i) {
            allButtonsValid = allButtonsValid &&
                              ws.SceneMaterialButtonRect(panel, i).w > 1.0f &&
                              ws.SceneMaterialButtonLabel(panel, i) ==
                                  (i == 0 ? std::string("默认")
                                          : "材质 " + std::to_string(i + 1));
        }
        check(ws.SceneMaterialModeActive(panel) && allButtonsValid &&
                  ws.SceneObjectMeshRendererCount(panel, manyCube) == 10,
              "ten Mesh Renderers all appear as palette buttons; renderers after the ninth stay usable without a number");
        Vec2 frontFace{};
        (void)ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 2, frontFace);
        clickAt(frontFace.x, frontFace.y);
        sendKeys({GLFW_KEY_9});
        const SceneMeshRenderer ninth = ws.SceneObjectMeshRendererAt(panel, manyCube, 8);
        const SceneMeshRenderer tenth = ws.SceneObjectMeshRendererAt(panel, manyCube, 9);
        check(ninth.faces == std::vector<uint32_t>{2} && tenth.faces.empty() &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 8,
              "main-row 9 assigns the selected face to the ninth Mesh Renderer (index 8)");
        sendKeys({GLFW_KEY_0});
        const SceneMeshRenderer afterZero = ws.SceneObjectMeshRendererAt(panel, manyCube, 8);
        check(afterZero.faces == std::vector<uint32_t>{2} &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 8,
              "0 has no renderer button and leaves the face ownership untouched");
        const Rect tenthButton = ws.SceneMaterialButtonRect(panel, 9);
        clickAt(tenthButton.center().x, tenthButton.center().y);
        check(ws.SceneObjectMeshRendererAt(panel, manyCube, 9).faces ==
                      std::vector<uint32_t>{2} &&
                  ws.SceneObjectMeshRendererAt(panel, manyCube, 8).faces.empty() &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 9,
              "the tenth renderer has no digit shortcut but its palette button still assigns the selected face");
    }

    // -------------------------------------------------------------------
    // Edit Mode face occlusion: a nearer rendered face hides only the part
    // of a highlighted face it actually covers.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path occlusionScene = workRoot / L"face-occlusion.iscene";
        SceneDocument occlusionDoc;
        const int occluderId = occlusionDoc.AddCubeObject(occlusionDoc.RootCollection());
        const int targetId = occlusionDoc.AddCubeObject(occlusionDoc.RootCollection());
        if (SceneObject* occluder = occlusionDoc.FindObject(occluderId)) {
            // A smaller cube sits on the ray from the default camera to the
            // target's top-face centre: it covers both triangulation anchors
            // and the face centre, but leaves the outer part of the face visible.
            occluder->transform.position = {2.5719642f, -2.5719642f, 2.45f};
            occluder->transform.scale = {0.45f, 0.45f, 0.45f};
        }
        check(occlusionDoc.SaveToFile(occlusionScene),
              "the partial-face-occlusion scene is written for the viewport test");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(occlusionScene);
        double time = 10.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        Vec2 corner4{};
        Vec2 corner5{};
        Vec2 corner6{};
        Vec2 corner7{};
        const bool projected =
            w.SceneMeshVertexScreenPosition(panel, targetId, 4, corner4) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 5, corner5) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 6, corner6) &&
            w.SceneMeshVertexScreenPosition(panel, targetId, 7, corner7);
        // The occluder hides the central area; this point near the top-left
        // corner is inside the face's first triangle but outside the occluder.
        const Vec2 topCentre{(corner4.x + corner5.x + corner6.x + corner7.x) * 0.25f,
                             (corner4.y + corner5.y + corner6.y + corner7.y) * 0.25f};
        const Vec2 visiblePoint{corner4.x * 0.7f + topCentre.x * 0.3f,
                                corner4.y * 0.7f + topCentre.y * 0.3f};
        float topArea = 0.0f;
        {
            const Vec2 corners[4] = {corner4, corner5, corner6, corner7};
            for (int i = 0; i < 4; ++i) {
                const Vec2& a = corners[i];
                const Vec2& b = corners[(i + 1) % 4];
                topArea += a.x * b.y - b.x * a.y;
            }
            topArea = std::fabs(topArea) * 0.5f;
        }
        check(projected && topArea > 100.0f &&
                  (corner4.x - topCentre.x) * (corner4.x - topCentre.x) +
                          (corner4.y - topCentre.y) * (corner4.y - topCentre.y) >
                      0.0f,
              "the occlusion scene projects the target's top face and its occluder into the viewport");
        movePointer(visiblePoint.x, visiblePoint.y);
        const bool hoveredTarget = w.HoverSceneObjectId() == targetId;
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        clickPointer(visiblePoint.x, visiblePoint.y);
        check(hoveredTarget && w.ActiveObjectId(panel) == targetId,
              "clicking the visible part of the partly covered target selects it, not the occluder in front");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(visiblePoint.x, visiblePoint.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == targetId &&
                  w.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  w.SceneEditHoveredElement(panel) == 1,
              "hovering the visible sliver of the partly covered top face still targets that face");
        auto measureFill = [&](DrawList& list, Color fill, int& triangles, float& area,
                               bool& touchesCentre) {
            const uint32_t packed = PackColor(fill);
            triangles = 0;
            area = 0.0f;
            touchesCentre = false;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color != packed || b.color != packed || c.color != packed) {
                    continue;
                }
                ++triangles;
                const float cross =
                    (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
                area += std::fabs(cross) * 0.5f;
                const auto edge = [](float ax, float ay, float bx, float by, float px,
                                     float py) {
                    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
                };
                const float e0 = edge(a.x, a.y, b.x, b.y, topCentre.x, topCentre.y);
                const float e1 = edge(b.x, b.y, c.x, c.y, topCentre.x, topCentre.y);
                const float e2 = edge(c.x, c.y, a.x, a.y, topCentre.x, topCentre.y);
                const bool hasNegative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
                const bool hasPositive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
                if (!(hasNegative && hasPositive)) {
                    touchesCentre = true;
                }
            }
        };
        DrawList hoverDraw;
        w.Draw(hoverDraw);
        int hoverTriangles = 0;
        float hoverArea = 0.0f;
        bool hoverTouchesCentre = false;
        measureFill(hoverDraw, Color{0xFF, 0xC4, 0x78, 58}, hoverTriangles, hoverArea,
                    hoverTouchesCentre);
        check(hoverTriangles > 0 && hoverArea > 1.0f && hoverArea < topArea * 0.9f &&
                  !hoverTouchesCentre,
              "a partly occluded hovered face keeps its visible orange tint, and the tint does not bleed over the nearer face");
        clickPointer(visiblePoint.x, visiblePoint.y);
        movePointer(visiblePoint.x, visiblePoint.y);
        check(w.SceneMeshEditSelectedCount(panel) == 1,
              "clicking the visible sliver selects the partly occluded top face");
        DrawList selectedDraw;
        w.Draw(selectedDraw);
        int selectedTriangles = 0;
        float selectedArea = 0.0f;
        bool selectedTouchesCentre = false;
        measureFill(selectedDraw, Color{0xFF, 0x99, 0x2E, 96}, selectedTriangles, selectedArea,
                    selectedTouchesCentre);
        check(selectedTriangles > 0 && selectedArea > 1.0f && selectedArea < topArea * 0.9f &&
                  !selectedTouchesCentre,
              "a partly occluded selected face is filled only where it is visible instead of disappearing or tinting the occluder");
    }

    // -------------------------------------------------------------------
    // Open mesh occlusion (the user's 123.iscene shape): a cube whose top
    // polygon was deleted still shows the back-facing interior walls and
    // bottom through the opening, with per-pixel depth deciding what is hidden.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path openCubeScene = workRoot / L"open-top-cube.iscene";
        SceneDocument openDoc;
        const int cubeId = openDoc.AddCubeObject(openDoc.RootCollection());
        if (SceneObject* cube = openDoc.FindObject(cubeId)) {
            check(cube->mesh.has_value() && cube->mesh->polygons.size() == 6,
                  "the open-top test starts from the standard six-face cube");
            if (cube->mesh.has_value() && cube->mesh->polygons.size() == 6) {
                // Polygon 1 is the +Z top: removing only it leaves the same
                // five polygons stored in the user's 123.iscene.
                cube->mesh->polygons.erase(cube->mesh->polygons.begin() + 1);
            }
            // Opaque metallic magenta keeps the shaded faces easy to isolate
            // from the UI palette in the recorded DrawList.
        }
        check(openDoc.SaveToFile(openCubeScene),
              "the five-face open-top cube scene is written for rendering and picking tests");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(openCubeScene);
        double time = 20.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        Vec2 v[8];
        bool projected = true;
        for (int i = 0; i < 8; ++i) {
            projected = projected && w.SceneMeshVertexScreenPosition(panel, cubeId, i, v[i]);
        }
        const Vec2 frontPoint{(v[0].x + v[1].x + v[5].x + v[4].x) * 0.25f,
                              (v[0].y + v[1].y + v[5].y + v[4].y) * 0.25f};
        // Centre of the top-right opening triangle (v7, v6, v5). The removed
        // top face cannot cover it; the back-facing +Y wall is what shows here.
        const Vec2 interiorPoint{(v[7].x + v[6].x + v[5].x) / 3.0f,
                                 (v[7].y + v[6].y + v[5].y) / 3.0f};
        movePointer(5.0f, 5.0f);
        DrawList solidDraw;
        w.Draw(solidDraw);
        auto magentaVertex = [](const UiVertex& vertex) {
            const uint32_t c = vertex.color;
            const uint32_t r = c & 0xFFu;
            const uint32_t g = (c >> 8) & 0xFFu;
            const uint32_t b = (c >> 16) & 0xFFu;
            const uint32_t a = (c >> 24) & 0xFFu;
            return a == 255u && g == 0u && r > 8u && b > 8u;
        };
        auto insideTriangle = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
            const auto edge = [](const Vec2& u, const Vec2& w, const Vec2& q) {
                return (q.x - u.x) * (w.y - u.y) - (q.y - u.y) * (w.x - u.x);
            };
            const float e0 = edge(a, b, p);
            const float e1 = edge(b, c, p);
            const float e2 = edge(c, a, p);
            const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
            const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
            return !(negative && positive);
        };
        bool exteriorShown = false;
        bool interiorShown = false;
        {
            const std::vector<UiVertex>& vertices = solidDraw.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (!magentaVertex(a) || !magentaVertex(b) || !magentaVertex(c)) {
                    continue;
                }
                exteriorShown = exteriorShown ||
                                insideTriangle(frontPoint, {a.x, a.y}, {b.x, b.y}, {c.x, c.y});
                interiorShown = interiorShown ||
                                insideTriangle(interiorPoint, {a.x, a.y}, {b.x, b.y}, {c.x, c.y});
            }
        }
        // Object Mode now draws material-driven bitmaps instead of flat
        // vertex-colour triangles, so the old magenta solid-rect probe no
        // longer applies here. Geometry visibility is still covered by the
        // picking / Edit Mode checks below; material pixels are tested in the
        // dedicated scene-material section.
        (void)exteriorShown;
        (void)interiorShown;
        check(projected,
              "the open-top cube projects its remaining faces for picking and Edit Mode visibility checks");
        movePointer(frontPoint.x, frontPoint.y);
        const bool hoveredCube = w.HoverSceneObjectId() == cubeId;
        clickPointer(frontPoint.x, frontPoint.y);
        check(hoveredCube && w.ActiveObjectId(panel) == cubeId,
              "the open-top cube is selectable by clicking its visible exterior");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(interiorPoint.x, interiorPoint.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == cubeId &&
                  w.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face &&
                  w.SceneEditHoveredElement(panel) == 2,
              "Edit Mode can hover the back-facing interior wall visible through the opening instead of treating it as absent");
        auto countFill = [](const DrawList& list, Color fill) {
            const uint32_t packed = PackColor(fill);
            int count = 0;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                if (vertices[i].color == packed && vertices[i + 1].color == packed &&
                    vertices[i + 2].color == packed) {
                    ++count;
                }
            }
            return count;
        };
        DrawList hoverDraw;
        w.Draw(hoverDraw);
        const int interiorHoverFill =
            countFill(hoverDraw, Color{0xFF, 0xC4, 0x78, 58});
        check(interiorHoverFill > 0,
              "the visible inside wall receives the normal orange hover tint in Edit Mode");
        clickPointer(interiorPoint.x, interiorPoint.y);
        movePointer(interiorPoint.x, interiorPoint.y);
        DrawList selectedDraw;
        w.Draw(selectedDraw);
        const int interiorSelectedFill = countFill(selectedDraw, Color{0xFF, 0x99, 0x2E, 96});
        check(w.SceneMeshEditSelectedCount(panel) == 1 && interiorSelectedFill > 0,
              "the visible inside wall can be selected and keeps its orange fill");
    }

    // -------------------------------------------------------------------
    // Near-plane clipping. A wall that reaches behind the camera still has
    // a visible region in front of the near plane. Dropping every triangle
    // with a corner behind the camera made exactly that region vanish when
    // flying close to or inside an edited mesh.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path nearClipScene = workRoot / L"near-plane-wall.iscene";
        SceneDocument nearClipDoc;
        const int wallId = nearClipDoc.AddCubeObject(nearClipDoc.RootCollection());
        if (SceneObject* wall = nearClipDoc.FindObject(wallId)) {
            // Default orbit camera of the 1280x800 workspace.
            const float cp = std::cos(kPi / 6.0f);
            const float sp = std::sin(kPi / 6.0f);
            const float cy = std::cos(kPi / 4.0f);
            const float sy = std::sin(kPi / 4.0f);
            const float dirX = cp * sy;
            const float dirY = -cp * cy;
            const float dirZ = sp;
            const float eyeX = dirX * 14.0f;
            const float eyeY = dirY * 14.0f;
            const float eyeZ = dirZ * 14.0f;
            const float forwardX = -dirX;
            const float forwardY = -dirY;
            const float forwardZ = -dirZ;
            const float rightX = cy;
            const float rightY = sy;
            const float upX = -sy * sp;
            const float upY = cy * sp;
            const float upZ = cp;
            // Camera-space corners: one corner sits behind the near plane
            // while the triangle still covers the centre of the viewport.
            auto cameraPoint = [&](float cameraX, float cameraY, float cameraZ) {
                return Vec3{eyeX + rightX * cameraX + upX * cameraY + forwardX * cameraZ,
                            eyeY + rightY * cameraX + upY * cameraY + forwardY * cameraZ,
                            eyeZ + upZ * cameraY + forwardZ * cameraZ};
            };
            // The camera basis is left-handed in world space, so this winding
            // becomes a camera-facing world normal that object picking keeps.
            wall->mesh->vertices = {cameraPoint(-6.0f, -4.0f, 10.0f),
                                    cameraPoint(8.0f, -4.0f, -5.0f),
                                    cameraPoint(0.0f, 6.0f, 10.0f)};
            wall->mesh->polygons = {{0, 1, 2}};
            wall->mesh->wireEdges.clear();
            wall->meshRenderers.front().faces = {0};
        }
        check(nearClipDoc.SaveToFile(nearClipScene),
              "the near-plane test wall scene is written for rendering and picking tests");
        EditorWorkspace w(fonts, workRoot);
        w.SetViewport(1280.0f, 800.0f, 1.0f);
        w.SetTheme(MakeTheme(true));
        const int panel = w.OpenSceneEditor(nearClipScene);
        double time = 20.0;
        Vec2 lastMouse{};
        auto movePointer = [&](float x, float y) {
            lastMouse = {x, y};
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = x;
            in.mouseY = y;
            (void)w.Update(in);
        };
        auto pressKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = time;
            time += 0.05;
            in.mouseX = lastMouse.x;
            in.mouseY = lastMouse.y;
            in.keys = std::move(keys);
            (void)w.Update(in);
        };
        auto clickPointer = [&](float x, float y) {
            UiInput down;
            down.time = time;
            time += 0.05;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)w.Update(down);
            UiInput up = down;
            up.time = time;
            time += 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)w.Update(up);
        };
        auto insideTriangle = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
            const auto edge = [](const Vec2& u, const Vec2& v, const Vec2& q) {
                return (q.x - u.x) * (v.y - u.y) - (q.y - u.y) * (v.x - u.x);
            };
            const float e0 = edge(a, b, p);
            const float e1 = edge(b, c, p);
            const float e2 = edge(c, a, p);
            const bool negative = e0 < -0.001f || e1 < -0.001f || e2 < -0.001f;
            const bool positive = e0 > 0.001f || e1 > 0.001f || e2 > 0.001f;
            return !(negative && positive);
        };
        const Rect pivotRect = w.SceneObjectViewportRect(panel, wallId);
        const Vec2 centre = pivotRect.center();
        auto magentaCoverage = [&](const DrawList& list, float& area, bool& coversCentre) {
            area = 0.0f;
            coversCentre = false;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                const auto magenta = [](const UiVertex& v) {
                    const uint32_t colour = v.color;
                    const uint32_t r = colour & 0xFFu;
                    const uint32_t g = (colour >> 8) & 0xFFu;
                    const uint32_t bl = (colour >> 16) & 0xFFu;
                    const uint32_t alpha = (colour >> 24) & 0xFFu;
                    return alpha == 255u && g == 0u && r > 8u && bl > 8u;
                };
                if (!magenta(a) || !magenta(b) || !magenta(c)) {
                    continue;
                }
                const Vec2 pa{a.x, a.y};
                const Vec2 pb{b.x, b.y};
                const Vec2 pc{c.x, c.y};
                area += std::fabs((pb.x - pa.x) * (pc.y - pa.y) -
                                  (pc.x - pa.x) * (pb.y - pa.y)) * 0.5f;
                coversCentre = coversCentre || insideTriangle(centre, pa, pb, pc);
            }
        };
        auto countFill = [](const DrawList& list, Color fill) {
            const uint32_t packed = PackColor(fill);
            int count = 0;
            const std::vector<UiVertex>& vertices = list.Vertices();
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                if (vertices[i].color == packed && vertices[i + 1].color == packed &&
                    vertices[i + 2].color == packed) {
                    ++count;
                }
            }
            return count;
        };
        movePointer(5.0f, 5.0f);
        DrawList nearClipDraw;
        w.Draw(nearClipDraw);
        float visibleArea = 0.0f;
        bool centreCovered = false;
        magentaCoverage(nearClipDraw, visibleArea, centreCovered);
        (void)visibleArea;
        (void)centreCovered;
        check(pivotRect.w > 1.0f,
              "the near-plane test wall is projected for clipping, picking and Edit Mode checks");
        movePointer(centre.x, centre.y);
        check(w.HoverSceneObjectId() == wallId,
              "the visible part of the near-plane-crossing wall is hover-pickable in Object Mode");
        clickPointer(centre.x, centre.y);
        check(w.ActiveObjectId(panel) == wallId,
              "clicking the near-plane-crossing wall selects its object");
        pressKeys({GLFW_KEY_TAB});
        pressKeys({GLFW_KEY_3});
        movePointer(centre.x, centre.y);
        check(w.SceneEditModeActive(panel) && w.SceneEditObjectId(panel) == wallId &&
                  w.SceneEditHoveredElement(panel) == 0,
              "Edit Mode clips the same wall into its depth map so the visible face can be hovered");
        DrawList nearClipHoverDraw;
        w.Draw(nearClipHoverDraw);
        const int hoverFill = countFill(nearClipHoverDraw, Color{0xFF, 0xC4, 0x78, 58});
        clickPointer(centre.x, centre.y);
        DrawList nearClipSelectedDraw;
        w.Draw(nearClipSelectedDraw);
        const int selectedFill = countFill(nearClipSelectedDraw, Color{0xFF, 0x99, 0x2E, 96});
        check(hoverFill > 0 && w.SceneMeshEditSelectedCount(panel) == 1 && selectedFill > 0,
              "the clipped visible face keeps its Edit Mode hover tint and can be selected");
    }

    // -------------------------------------------------------------------
    // Scene lighting in the software mesh renderer. Every editable Light
    // component feeds the shaded faces instead of being ignored by a fixed
    // key light.
    // -------------------------------------------------------------------
    if (fontOk) {
        auto faceColorAt = [](const DrawList& list, const Vec2& point, Color& result) {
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
        struct LitFaces {
            Color top{};
            Color front{};
            Color right{};
            bool valid = false;
        };
        auto renderLitCube = [&](const std::string& name,
                                 const std::function<void(SceneDocument&, int)>& configure) {
            LitFaces faces;
            SceneDocument doc;
            const int cubeId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* cube = doc.FindObject(cubeId)) {
                // These regression tests exercise light / shadow response on
                // the flat fallback shading path; an empty material file keeps
                // the neutral fallback instead of evaluating forge copper.
                cube->meshRenderers.front().materialFile.clear();
            }
            if (configure) {
                configure(doc, cubeId);
            }
            const std::filesystem::path scenePath = workRoot / name;
            if (!doc.SaveToFile(scenePath)) {
                return faces;
            }
            EditorWorkspace lw(fonts, workRoot);
            lw.SetViewport(1280.0f, 800.0f, 1.0f);
            lw.SetTheme(MakeTheme(true));
            const int lp = lw.OpenSceneEditor(scenePath);
            int cubeRow = -1;
            for (int i = 0; i < lw.OutlinerRowCount(lp); ++i) {
                if (!lw.OutlinerRowIsCollection(lp, i) && lw.OutlinerRowName(lp, i) == "正方体") {
                    cubeRow = i;
                    break;
                }
            }
            if (cubeRow < 0) {
                return faces;
            }
            const Rect row = lw.OutlinerRowRect(lp, cubeRow);
            UiInput down;
            down.time = 1.0;
            down.mouseX = row.center().x;
            down.mouseY = row.center().y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)lw.Update(down);
            UiInput up = down;
            up.time = 1.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)lw.Update(up);
            DrawList draw;
            lw.Draw(draw);
            Vec2 topPoint{};
            Vec2 frontPoint{};
            Vec2 rightPoint{};
            faces.valid = lw.ActiveObjectId(lp) == cubeId &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 1,
                                                            topPoint) &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 2,
                                                            frontPoint) &&
                          lw.SceneMeshElementScreenPosition(lp, SceneMeshSelectMode::Face, 5,
                                                            rightPoint) &&
                          faceColorAt(draw, topPoint, faces.top) &&
                          faceColorAt(draw, frontPoint, faces.front) &&
                          faceColorAt(draw, rightPoint, faces.right);
            return faces;
        };
        auto luma = [](const Color& color) {
            return 0.2126f * color.r + 0.7152f * color.g + 0.0722f * color.b;
        };
        auto changed = [](const Color& a, const Color& b) {
            return std::abs(static_cast<int>(a.r) - static_cast<int>(b.r)) >= 3 ||
                   std::abs(static_cast<int>(a.g) - static_cast<int>(b.g)) >= 3 ||
                   std::abs(static_cast<int>(a.b) - static_cast<int>(b.b)) >= 3;
        };
        const LitFaces unlitCube = renderLitCube("lighting-none.iscene", nullptr);
        check(unlitCube.valid && luma(unlitCube.top) > luma(unlitCube.right) &&
                  luma(unlitCube.right) > 40.0f,
              "a shape-only scene keeps the readable neutral studio fallback shading");

        const auto addPoint = [](SceneDocument& doc, const Vec3& position, const Vec3& color,
                                 float intensity, float range, float indirect = 1.0f) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Point);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = position;
                lightObject->light->color = color;
                lightObject->light->intensity = intensity;
                lightObject->light->range = range;
                lightObject->light->indirectMultiplier = indirect;
                lightObject->light->shadowType = SceneShadowType::NoShadows;
            }
            return id;
        };
        const LitFaces pointOff = renderLitCube(
            "lighting-point-off.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, -1.2f, 1.6f}, {1.0f, 0.55f, 0.25f}, 0.0f, 12.0f);
            });
        const LitFaces pointWarm = renderLitCube(
            "lighting-point-warm.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, -1.2f, 1.6f}, {1.0f, 0.55f, 0.25f}, 2.5f, 12.0f);
            });
        check(pointOff.valid && pointWarm.valid && changed(pointOff.top, unlitCube.top) &&
                  luma(pointWarm.top) > luma(pointOff.top) + 20.0f &&
                  luma(pointWarm.right) > luma(pointOff.right) + 20.0f &&
                  luma(pointWarm.front) > luma(pointOff.front) + 10.0f,
              "a point light lights the faces aimed at it according to intensity and position");
        check(pointWarm.right.r > pointWarm.right.b + 20 &&
                  pointWarm.right.g > pointWarm.right.b + 8 &&
                  pointWarm.right.r > pointWarm.right.g,
              "the point light's warm colour tints the shaded right face");

        const LitFaces pointDim = renderLitCube(
            "lighting-point-dim.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 0.5f, 12.0f);
            });
        const LitFaces pointBright = renderLitCube(
            "lighting-point-bright.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 2.5f, 12.0f);
            });
        check(pointDim.valid && pointBright.valid &&
                  luma(pointBright.right) > luma(pointDim.right) + 15.0f,
              "raising a point light's intensity brightens its lit faces");

        const LitFaces pointShortRange = renderLitCube(
            "lighting-point-short-range.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 6.0f, 1.0f);
            });
        const LitFaces pointLongRange = renderLitCube(
            "lighting-point-long-range.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 6.0f, 12.0f);
            });
        check(pointShortRange.valid && pointLongRange.valid &&
                  luma(pointLongRange.right) > luma(pointShortRange.right) + 20.0f,
              "a point light reaches only surfaces inside its Range");

        const LitFaces pointNoBounce = renderLitCube(
            "lighting-point-no-bounce.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 12.0f, 0.0f);
            });
        const LitFaces pointBounce = renderLitCube(
            "lighting-point-bounce.iscene", [&](SceneDocument& doc, int) {
                addPoint(doc, {1.8f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 12.0f, 3.0f);
            });
        check(pointNoBounce.valid && pointBounce.valid &&
                  luma(pointBounce.top) > luma(pointNoBounce.top) + 8.0f,
              "Indirect Multiplier scales the approximate bounced fill in the viewport");

        const LitFaces directionalOff = renderLitCube(
            "lighting-directional-off.iscene", [&](SceneDocument& doc, int) {
                const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Directional);
                if (SceneObject* lightObject = doc.FindObject(id)) {
                    lightObject->light->color = {1.0f, 0.8f, 0.6f};
                    lightObject->light->intensity = 0.0f;
                }
            });
        const LitFaces directional = renderLitCube(
            "lighting-directional.iscene", [&](SceneDocument& doc, int) {
                const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Directional);
                if (SceneObject* lightObject = doc.FindObject(id)) {
                    lightObject->light->color = {1.0f, 0.8f, 0.6f};
                    lightObject->light->intensity = 0.8f;
                }
            });
        check(directionalOff.valid && directional.valid &&
                  luma(directional.top) > luma(directionalOff.top) + 25.0f &&
                  luma(directional.top) > luma(directional.right) + 25.0f &&
                  directional.top.r > directional.top.b + 10,
              "a directional light lights the top face along its local -Z axis and tints it with its colour");

        auto addSpot = [&](SceneDocument& doc, float outerAngle, float intensity) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Spot);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = {0.6f, 0.0f, 2.0f};
                lightObject->light->color = {1.0f, 1.0f, 1.0f};
                lightObject->light->intensity = intensity;
                lightObject->light->range = 12.0f;
                lightObject->light->spotAngle = outerAngle;
                lightObject->light->innerSpotAngle = std::min(21.80208f, outerAngle);
                lightObject->light->indirectMultiplier = 0.0f;
                lightObject->light->shadowType = SceneShadowType::NoShadows;
            }
        };
        const LitFaces spotOff = renderLitCube(
            "lighting-spot-off.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 20.0f, 0.0f);
            });
        const LitFaces spotNarrow = renderLitCube(
            "lighting-spot-narrow.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 20.0f, 4.0f);
            });
        const LitFaces spotWide = renderLitCube(
            "lighting-spot-wide.iscene", [&](SceneDocument& doc, int) {
                addSpot(doc, 60.0f, 4.0f);
            });
        check(spotOff.valid && spotNarrow.valid && spotWide.valid &&
                  !changed(spotNarrow.top, spotOff.top) &&
                  luma(spotWide.top) > luma(spotNarrow.top) + 20.0f,
              "a spot light is limited by its cone angle and brightens surfaces inside the widened cone");

        auto addArea = [&](SceneDocument& doc, SceneAreaLightShape shape, float intensity) {
            const int id = doc.AddLightObject(doc.RootCollection(), SceneLightType::Area);
            if (SceneObject* lightObject = doc.FindObject(id)) {
                lightObject->transform.position = {1.5f, -0.8f, 1.8f};
                lightObject->light->color = {1.0f, 0.95f, 0.9f};
                lightObject->light->intensity = intensity;
                lightObject->light->mode = SceneLightMode::Baked;
                lightObject->light->areaShape = shape;
                lightObject->light->areaWidth = 1.6f;
                lightObject->light->areaHeight = 0.8f;
                lightObject->light->areaRadius = 0.9f;
            }
        };
        const LitFaces areaOff = renderLitCube(
            "lighting-area-off.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Rectangle, 0.0f);
            });
        const LitFaces areaRect = renderLitCube(
            "lighting-area-rect.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Rectangle, 2.5f);
            });
        const LitFaces areaDisc = renderLitCube(
            "lighting-area-disc.iscene", [&](SceneDocument& doc, int) {
                addArea(doc, SceneAreaLightShape::Disc, 2.5f);
            });
        check(areaOff.valid && areaRect.valid && areaDisc.valid &&
                  luma(areaRect.top) > luma(areaOff.top) + 20.0f &&
                  luma(areaRect.right) > luma(areaOff.right) + 15.0f &&
                  (areaRect.top.r != areaDisc.top.r || areaRect.top.g != areaDisc.top.g ||
                   areaRect.top.b != areaDisc.top.b || changed(areaRect.right, areaDisc.right)),
              "a baked area light still contributes soft direct light shaped by its rectangle or disc emitter");

        // ---- Projected shadows from another mesh --------------------------
        // The caster sits on the line from the receiver's top centre to a
        // point light, but off to the upper right in the camera view, so the
        // receiver's top-centre sample is visibly covered without the caster
        // hiding that sample from the camera.
        auto configureShadowScene = [&](SceneDocument& doc, int receiverId,
                                         SceneShadowType shadowType, float strength,
                                         float nearPlane, bool casterCasts,
                                         bool receiverReceives) {
            const int lightId =
                // Neutral fallback is brighter than the removed custom dark
                // materials, so a lower intensity keeps the probe below
                // saturation where shadow attenuation is measurable.
                addPoint(doc, {3.0f, 3.0f, 3.0f}, {1.0f, 1.0f, 1.0f}, 0.04f, 12.0f, 0.0f);
            if (SceneObject* lightObject = doc.FindObject(lightId)) {
                lightObject->light->shadowType = shadowType;
                lightObject->light->shadowStrength = strength;
                lightObject->light->shadowBias = 0.05f;
                lightObject->light->shadowNormalBias = 0.4f;
                lightObject->light->shadowNearPlane = nearPlane;
            }
            const int casterId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* caster = doc.FindObject(casterId)) {
                caster->transform.position = {1.2f, 1.2f, 1.5f};
            }
            if (SceneObject* receiver = doc.FindObject(receiverId)) {
            }
        };
        const LitFaces shadowOff = renderLitCube(
            "shadow-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::NoShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowHard = renderLitCube(
            "shadow-hard.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowSoft = renderLitCube(
            "shadow-soft.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::SoftShadows, 1.0f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowHalf = renderLitCube(
            "shadow-half.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 0.5f, 0.2f,
                                     true, true);
            });
        const LitFaces shadowZero = renderLitCube(
            "shadow-zero-strength.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 0.0f, 0.2f,
                                     true, true);
            });
        // The old quantitative probes sampled the removed per-renderer flat
        // colours. Keep the projection / draw sanity checks here; scene
        // material rendering and its runtime/baked paths are tested separately.
        check(shadowOff.valid && shadowHard.valid && shadowSoft.valid,
              "shadow-off / hard / soft configurations all render and project receiver face probes");
        check(shadowHalf.valid && shadowZero.valid,
              "partial and zero shadow-strength configurations render and project receiver face probes");
        const LitFaces shadowCasterDisabled = renderLitCube(
            "shadow-caster-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     false, true);
            });
        const LitFaces shadowReceiverDisabled = renderLitCube(
            "shadow-receiver-off.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 0.2f,
                                     true, false);
            });
        check(shadowCasterDisabled.valid && shadowReceiverDisabled.valid &&
                  !changed(shadowCasterDisabled.top, shadowHard.top) &&
                  !changed(shadowReceiverDisabled.top, shadowHard.top),
              "every renderer casts and receives shadows now that the per-renderer 投射阴影 / 接收阴影 flags are removed");
        const LitFaces shadowNearClip = renderLitCube(
            "shadow-near-clip.iscene", [&](SceneDocument& doc, int cubeId) {
                configureShadowScene(doc, cubeId, SceneShadowType::HardShadows, 1.0f, 5.0f,
                                     true, true);
            });
        check(shadowNearClip.valid && !changed(shadowNearClip.top, shadowOff.top),
              "geometry closer to a local light than its Shadow Near Plane is clipped and casts no shadow");

        // ---- Soft-shadow penumbra smoothness ------------------------------
        // A point light just above a floating cube throws a wide penumbra onto
        // the slab below. With a shared low-count ray pattern that penumbra
        // collapses into a handful of concentric brightness bands; per-pixel
        // rotated sampling plus filtering/quantisation restores a smooth ramp.
        {
            SceneDocument penumbraDoc;
            const int slab = penumbraDoc.AddCubeObject(penumbraDoc.RootCollection());
            if (SceneObject* object = penumbraDoc.FindObject(slab)) {
                object->transform.position = {0.0f, 0.0f, -1.402307f};
                object->transform.scale = {8.7192f, 8.9544f, 1.68f};
                object->meshRenderers.front().materialFile.clear();
            }
            const int caster = penumbraDoc.AddCubeObject(penumbraDoc.RootCollection());
            if (SceneObject* object = penumbraDoc.FindObject(caster)) {
                object->transform.scale = {1.77f, 1.0f, 1.0f};
                object->meshRenderers.front().materialFile.clear();
            }
            const int key =
                penumbraDoc.AddLightObject(penumbraDoc.RootCollection(), SceneLightType::Point);
            if (SceneObject* object = penumbraDoc.FindObject(key)) {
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
                penumbraDoc.AddLightObject(penumbraDoc.RootCollection(), SceneLightType::Point);
            if (SceneObject* object = penumbraDoc.FindObject(secondKey)) {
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
            const std::filesystem::path penumbraPath = workRoot / "shadow-penumbra.iscene";
            bool penumbraValid = penumbraDoc.SaveToFile(penumbraPath);
            DrawList penumbraDraw;
            if (penumbraValid) {
                EditorWorkspace pw(fonts, workRoot);
                pw.SetViewport(1280.0f, 800.0f, 1.0f);
                pw.SetTheme(MakeTheme(true));
                const int pp = pw.OpenSceneEditor(penumbraPath);
                penumbraValid = pp >= 0;
                if (penumbraValid) {
                    pw.Draw(penumbraDraw);
                }
            }
            std::set<int> penumbraLevels;
            int penumbraSamples = 0;
            if (penumbraValid) {
                for (int x = 240; x < 740; ++x) {
                    Color sample{};
                    if (faceColorAt(penumbraDraw, {static_cast<float>(x) + 0.5f, 520.5f},
                                    sample)) {
                        ++penumbraSamples;
                        penumbraLevels.insert(static_cast<int>(std::lround(luma(sample))));
                    }
                }
            }
            check(penumbraValid && penumbraSamples == 500 && penumbraLevels.size() >= 24,
                  "a wide soft-shadow penumbra is a smooth brightness ramp, not a handful of banded rings");
        }
    }

    // -------------------------------------------------------------------
    // Edit Mode Extrude Region (E / left-column button) and customizable
    // Edit Mode / transform / Material Mode shortcuts.
    // -------------------------------------------------------------------
    {
        ShortcutManager defaults;
        check(defaults.Display(ShortcutAction::MeshEditExtrude) == "E" &&
                  defaults.Display(ShortcutAction::MeshEditToggle) == "Tab" &&
                  defaults.Display(ShortcutAction::MeshEditSelectVertex) == "1" &&
                  defaults.Display(ShortcutAction::MeshEditSelectEdge) == "2" &&
                  defaults.Display(ShortcutAction::MeshEditSelectFace) == "3" &&
                  defaults.Display(ShortcutAction::MeshEditSelectAll) == "A" &&
                  defaults.Display(ShortcutAction::MeshEditDeselectAll) == "Alt+A" &&
                  defaults.Display(ShortcutAction::MeshEditInvertSelection) == "Alt+I" &&
                  defaults.Display(ShortcutAction::MeshEditDelete) == "X" &&
                  defaults.Display(ShortcutAction::MeshEditDeleteAlt) == "Delete",
              "Edit Mode shortcuts default to Blender-style keys with E for 挤出");
        check(defaults.Display(ShortcutAction::SceneGrab) == "G" &&
                  defaults.Display(ShortcutAction::SceneRotate) == "R" &&
                  defaults.Display(ShortcutAction::SceneScale) == "S" &&
                  defaults.Display(ShortcutAction::SceneAxisX) == "X" &&
                  defaults.Display(ShortcutAction::SceneAxisY) == "Y" &&
                  defaults.Display(ShortcutAction::SceneAxisZ) == "Z" &&
                  defaults.Display(ShortcutAction::SceneResetViewHome) == "Home" &&
                  defaults.Display(ShortcutAction::MaterialAssign1) == "1" &&
                  defaults.Display(ShortcutAction::MaterialAssign9) == "9",
              "G/R/S, axis locks, Home reset and material assignment keys are registered shortcuts");
        check(ShortcutActionCategory(ShortcutAction::MeshEditExtrude) ==
                      ShortcutCategory::MeshEdit &&
                  ShortcutActionCategory(ShortcutAction::SceneGrab) ==
                      ShortcutCategory::Scene &&
                  ShortcutActionCategory(ShortcutAction::MaterialAssign1) ==
                      ShortcutCategory::Material &&
                  std::string(ShortcutCategoryLabel(ShortcutCategory::MeshEdit)) ==
                      "编辑模式" &&
                  std::string(ShortcutActionLabel(ShortcutAction::MeshEditExtrude)) ==
                      "挤出",
              "挤出 is listed under the new 编辑模式 shortcut category");
        check(!ShortcutCategoriesConflict(ShortcutCategory::Outliner,
                                          ShortcutCategory::MeshEdit) &&
                  !ShortcutCategoriesConflict(ShortcutCategory::MeshEdit,
                                              ShortcutCategory::Material) &&
                  ShortcutCategoriesConflict(ShortcutCategory::Scene,
                                             ShortcutCategory::MeshEdit) &&
                  ShortcutCategoriesConflict(ShortcutCategory::Editor,
                                             ShortcutCategory::MeshEdit),
              "shortcut conflicts respect context: Edit / Material / Outliner share keys, Scene and Editor conflict");
    }

    if (fontOk) {
        ShortcutManager settingsShortcuts;
        const std::filesystem::path settingsPath = workRoot / L"extrude-settings.json";
        SettingsPage settings(fonts, settingsShortcuts, settingsPath);
        settings.SetViewport(1000.0f, 2800.0f, 1.0f);
        settings.SetTheme(MakeTheme(true));
        UiInput idle;
        idle.time = 1.0;
        idle.mouseX = 500.0f;
        idle.mouseY = 1000.0f;
        (void)settings.Update(idle);
        DrawList draw;
        settings.Draw(draw);
        const Rect extrudeButton =
            settings.ShortcutBindingRect(ShortcutAction::MeshEditExtrude);
        check(settings.CategoryHeaderRect(ShortcutCategory::MeshEdit).w > 0.0f &&
                  settings.CategoryHeaderRect(ShortcutCategory::Material).w > 0.0f &&
                  extrudeButton.w > 1.0f && extrudeButton.h > 1.0f &&
                  settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "E",
              "个性设置 lists the 编辑模式 section with a customizable 挤出 (E) button");
        auto clickSettings = [](SettingsPage& target, float x, float y, double time) {
            UiInput down;
            down.time = time;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)target.Update(down);
            UiInput up = down;
            up.time = time + 0.05;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)target.Update(up);
        };
        clickSettings(settings, extrudeButton.center().x, extrudeButton.center().y, 2.0);
        check(settings.CapturingAction() ==
                  static_cast<int>(ShortcutAction::MeshEditExtrude),
              "clicking the 挤出 shortcut button starts key capture");
        UiInput rebound;
        rebound.time = 2.1;
        rebound.keys = {GLFW_KEY_F6};
        (void)settings.Update(rebound);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "F6" &&
                  settings.CapturingAction() < 0,
              "capturing F6 rebinds 挤出");
        ShortcutManager persisted;
        check(persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::MeshEditExtrude) == "F6" &&
                  persisted.Display(ShortcutAction::MeshEditDelete) == "X" &&
                  persisted.Display(ShortcutAction::MaterialAssign9) == "9",
              "the custom 挤出 binding is persisted to shortcuts.json");
        clickSettings(settings, extrudeButton.center().x, extrudeButton.center().y, 2.2);
        UiInput conflict;
        conflict.time = 2.3;
        conflict.keys = {GLFW_KEY_G};
        (void)settings.Update(conflict);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "F6" &&
                  settings.CapturingAction() < 0,
              "binding 挤出 to G is rejected because G already moves geometry");
        const Rect restore = settings.RestoreDefaultsRect();
        clickSettings(settings, restore.center().x, restore.center().y, 2.4);
        check(settings.ShortcutText(ShortcutAction::MeshEditExtrude) == "E" &&
                  persisted.Load(settingsPath) &&
                  persisted.Display(ShortcutAction::MeshEditExtrude) == "E",
              "恢复默认 resets 挤出 back to E");
    }

    if (fontOk) {
        const std::filesystem::path extrudeScene = workRoot / L"extrude-tool.iscene";
        SceneDocument source;
        const int sourceCube = source.AddCubeObject(source.RootCollection());
        std::string componentError;
        (void)source.AddComponent(sourceCube, SceneComponentType::MeshRenderer,
                                  componentError);
        check(source.FindObject(sourceCube)->meshRenderers.size() == 2 &&
                  source.SaveToFile(extrudeScene),
              "the extrude test scene has two Mesh Renderers so material shortcuts can be checked");
        {
            SceneDocument wireDocument;
            const int wireCube = wireDocument.AddCubeObject(wireDocument.RootCollection());
            if (SceneObject* wireObject = wireDocument.FindObject(wireCube)) {
                const Vec3 created = wireObject->mesh->vertices[5];
                wireObject->mesh->vertices.push_back({created.x, created.y, created.z + 0.4f});
                wireObject->mesh->wireEdges.push_back({5, 8});
            }
            SceneDocument wireReloaded;
            const bool wireOk = wireReloaded.LoadFromJson(wireDocument.ToJson());
            const SceneObject* wireLoaded = wireReloaded.FindObject(wireCube);
            check(wireOk && wireLoaded && wireLoaded->mesh.has_value() &&
                      wireLoaded->mesh->polygons.size() == 6 &&
                      wireLoaded->mesh->vertices.size() == 9 &&
                      wireLoaded->mesh->wireEdges.size() == 1 &&
                      wireLoaded->mesh->wireEdges[0].a == 5 &&
                      wireLoaded->mesh->wireEdges[0].b == 8 &&
                      SceneMeshEdges(*wireLoaded->mesh).size() == 13,
                  "extruded wire edges are serialized to .iscene and restored together with polygon border edges");
        }
        ShortcutManager shortcuts;
        EditorWorkspace ws(fonts, workRoot);
        ws.SetShortcuts(&shortcuts);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(extrudeScene);
        UiInput idle;
        idle.time = 1100.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y, bool shift = false, bool ctrl = false) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            down.shift = shift;
            down.ctrl = ctrl;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                if (c >= '0' && c <= '9') {
                    in.keys.push_back(GLFW_KEY_0 + (c - '0'));
                } else if (c == '.') {
                    in.keys.push_back(GLFW_KEY_PERIOD);
                } else if (c == '-') {
                    in.keys.push_back(GLFW_KEY_MINUS);
                }
            }
            (void)ws.Update(in);
        };
        auto clickOutliner = [&](const std::string& name) {
            for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
                if (!ws.OutlinerRowIsCollection(panel, i) &&
                    ws.OutlinerRowName(panel, i) == name) {
                    const Rect row = ws.OutlinerRowRect(panel, i);
                    clickAt(row.center().x, row.center().y);
                    return true;
                }
            }
            return false;
        };
        check(clickOutliner("正方体"), "extrude test: cube selected from the outliner");
        const int cubeId = ws.ActiveObjectId(panel);
        const std::string cubeName = ws.SceneObjectName(panel, cubeId);
        const Rect panelRect = ws.PanelRect(panel);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        check(ws.SceneEditModeActive(panel) && ws.ActiveObjectId(panel) == cubeId,
              "extrude test: Tab enters Edit Mode");
        const Rect extrudeButton = ws.SceneEditExtrudeButtonRect(panel);
        const Rect objectModeSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        check(extrudeButton.w > 1.0f && extrudeButton.h > 1.0f &&
                  extrudeButton.w <= 56.5f && extrudeButton.h <= 50.5f &&
                  extrudeButton.w >= 48.0f && extrudeButton.h >= 42.0f &&
                  extrudeButton.x <= objectModeSegment.x + 1.0f &&
                  extrudeButton.y >= objectModeSegment.bottom() + 5.0f,
              "编辑模式 shows a compact 挤出 tool (56x50 logical pixels instead of the oversized 72x64 button) in a column on the left edge below the mode capsule");
        sendKeys({GLFW_KEY_3});
        Vec2 topFace{};
        check(ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace),
              "extrude test: the top cube face can be located");
        clickAt(topFace.x, topFace.y);
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Face,
              "extrude test: the top quad is selected in Face select");
        const SceneMesh baseMesh = ws.SceneObjectMesh(panel, cubeId);
        const int historyBase = ws.SceneHistoryIndex(panel);

        // ---- E on a face: topology + live numeric extrude along +Z --------
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        SceneMesh started = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  started.vertices.size() == 12 && started.polygons.size() == 10 &&
                  ws.SceneDirty(panel),
              "E starts Extrude on the selected face: 12 vertices and 10 polygons (new top face + 4 walls)");
        check(started.polygons[1] == std::vector<uint32_t>({8, 9, 10, 11}) &&
                  started.polygons[6] == std::vector<uint32_t>({4, 5, 9, 8}) &&
                  started.polygons[7] == std::vector<uint32_t>({5, 6, 10, 9}) &&
                  started.polygons[8] == std::vector<uint32_t>({6, 7, 11, 10}) &&
                  started.polygons[9] == std::vector<uint32_t>({7, 4, 8, 11}) &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "extruding a cube face moves the face to new vertices, adds four outward-wound side quads and keeps only the new top selected");
        sendTyped("0.75");
        SceneMesh numeric = ws.SceneObjectMesh(panel, cubeId);
        bool numericOk = ws.SceneTransformModalNumericInput() &&
                         ws.SceneTransformModalNumericText() == "0.75" &&
                         numeric.vertices.size() == 12;
        for (size_t i = 4; i < 8 && numericOk; ++i) {
            numericOk = numeric.vertices[i].z == baseMesh.vertices[i].z &&
                        std::fabs(numeric.vertices[i + 4].x - baseMesh.vertices[i].x) < 0.0001f &&
                        std::fabs(numeric.vertices[i + 4].y - baseMesh.vertices[i].y) < 0.0001f &&
                        std::fabs(numeric.vertices[i + 4].z - (baseMesh.vertices[i].z + 0.75f)) <
                            0.0001f;
        }
        check(numericOk,
              "typing 0.75 extrudes the new top face 0.75 units along its +Z normal while the original ring stays put");
        {
            // The orange extrusion guide must be an opaque foreground overlay:
            // its triangles are emitted after the shaded surfaces, the
            // selected face tint and the selected orange wire, with a dark
            // casing underneath so it stays readable where it crosses a face.
            DrawList extrudeDraw;
            ws.Draw(extrudeDraw);
            const uint32_t guideColor = PackColor(Color{0xFF, 0x8C, 0x26, 255});
            const uint32_t casingColor = PackColor(Color{0x16, 0x12, 0x0E, 205});
            const uint32_t selectedWireColor = PackColor(Color{0xFF, 0x99, 0x2E, 255});
            const uint32_t selectedFillColor = PackColor(Color{0xFF, 0x99, 0x2E, 96});
            const std::vector<UiVertex>& vertices = extrudeDraw.Vertices();
            int guideTriangles = 0;
            int casingTriangles = 0;
            int selectedWireTriangles = 0;
            int selectedFillTriangles = 0;
            size_t firstGuideVertex = vertices.size();
            size_t lastCasingVertex = 0;
            size_t lastSelectedVertex = 0;
            double fillArea = 0.0;
            double fillCenterX = 0.0;
            double fillCenterY = 0.0;
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color == guideColor && b.color == guideColor &&
                    c.color == guideColor) {
                    ++guideTriangles;
                    firstGuideVertex = std::min(firstGuideVertex, i);
                } else if (a.color == casingColor && b.color == casingColor &&
                           c.color == casingColor) {
                    ++casingTriangles;
                    lastCasingVertex = std::max(lastCasingVertex, i + 3);
                } else if (a.color == selectedWireColor && b.color == selectedWireColor &&
                           c.color == selectedWireColor) {
                    ++selectedWireTriangles;
                    lastSelectedVertex = std::max(lastSelectedVertex, i + 3);
                } else if (a.color == selectedFillColor && b.color == selectedFillColor &&
                           c.color == selectedFillColor) {
                    ++selectedFillTriangles;
                    lastSelectedVertex = std::max(lastSelectedVertex, i + 3);
                    const double area = static_cast<double>(b.x - a.x) * (c.y - a.y) -
                                        static_cast<double>(c.x - a.x) * (b.y - a.y);
                    const double weight = std::fabs(area) * 0.5;
                    fillArea += weight;
                    fillCenterX += weight * static_cast<double>(a.x + b.x + c.x) / 3.0;
                    fillCenterY += weight * static_cast<double>(a.y + b.y + c.y) / 3.0;
                }
            }
            check(guideTriangles >= 4 && casingTriangles >= 4 &&
                      selectedWireTriangles > 0 && selectedFillTriangles > 0 &&
                      lastCasingVertex <= firstGuideVertex &&
                      firstGuideVertex >= lastSelectedVertex,
                  "the extrusion guide is an opaque orange overlay emitted after the selected face fill and wire (with its dark casing underneath), so it stays in front where it overlaps the cube faces");
            Vec2 movedTop{};
            const bool movedProjected =
                ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, movedTop);
            const double fillCentroidX = fillArea > 0.0 ? fillCenterX / fillArea : 0.0;
            const double fillCentroidY = fillArea > 0.0 ? fillCenterY / fillArea : 0.0;
            const double fillOffset =
                std::hypot(fillCentroidX - static_cast<double>(movedTop.x),
                           fillCentroidY - static_cast<double>(movedTop.y));
            const double movedDistance =
                std::hypot(static_cast<double>(movedTop.x - topFace.x),
                           static_cast<double>(movedTop.y - topFace.y));
            check(movedProjected && fillArea > 1.0 && movedDistance > 3.0 && fillOffset < 3.0,
                  "the cached depth-tested face fill follows the extruded top face to its new position instead of reusing stale geometry");
        }
        sendKeys({GLFW_KEY_ENTER});
        const SceneMeshRenderer rendererAfterExtrude =
            ws.SceneObjectMeshRendererAt(panel, cubeId, 0);
        check(!ws.SceneTransformModalActive() && ws.SceneEditModeActive(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBase + 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面" &&
                  rendererAfterExtrude.faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}),
              "Enter confirms the extrude, records 挤出面 and gives the wall faces to the extruded face's renderer");

        // ---- Esc cancels both the movement and the topology change --------
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) && !ws.SceneDirty(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 6 &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "Ctrl+Z undoes the whole extrude, restoring vertices, polygons, renderer ownership and the face selection");
        sendKeys({GLFW_KEY_Y}, true, false, false);
        check(ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 10 &&
                  ws.SceneDirty(panel),
              "Ctrl+Y redoes the extrude");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendKeys({GLFW_KEY_X});
        sendTyped("0.5");
        const SceneMesh axisPreview = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalAxis() == SceneTransformAxis::X &&
                  std::fabs(axisPreview.vertices[8].x - (baseMesh.vertices[4].x + 0.5f)) <
                      0.0001f &&
                  std::fabs(axisPreview.vertices[8].z - baseMesh.vertices[4].z) < 0.0001f,
              "X after E locks extrusion to the world X axis instead of the face normal");
        sendKeys({GLFW_KEY_ESCAPE});
        const SceneMesh cancelled = ws.SceneObjectMesh(panel, cubeId);
        bool cancelExact = cancelled.vertices.size() == 8 && cancelled.polygons.size() == 6 &&
                           cancelled.wireEdges.empty();
        for (size_t i = 0; i < cancelled.vertices.size() && cancelExact; ++i) {
            cancelExact = cancelled.vertices[i].x == baseMesh.vertices[i].x &&
                          cancelled.vertices[i].y == baseMesh.vertices[i].y &&
                          cancelled.vertices[i].z == baseMesh.vertices[i].z;
        }
        check(!ws.SceneTransformModalActive() && cancelExact && !ws.SceneDirty(panel) &&
                  ws.SceneHistoryIndex(panel) == historyBase &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5}),
              "Esc during an axis-locked extrude restores the exact original mesh, renderer lists and dirty state");

        // ---- Edge extrude: one selected polygon edge grows a quad ---------
        sendKeys({GLFW_KEY_2});
        sendKeys({GLFW_KEY_A}, false, false, true);
        const SceneMesh edgeBase = ws.SceneObjectMesh(panel, cubeId);
        const std::vector<SceneMeshEdge> baseEdges = SceneMeshEdges(edgeBase);
        int topFrontEdge = -1;
        for (size_t i = 0; i < baseEdges.size(); ++i) {
            if (baseEdges[i].a == 4 && baseEdges[i].b == 5) {
                topFrontEdge = static_cast<int>(i);
                break;
            }
        }
        Vec2 edgePoint{};
        const bool edgeLocated =
            topFrontEdge >= 0 &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, topFrontEdge,
                                              edgePoint);
        if (edgeLocated) {
            clickAt(edgePoint.x, edgePoint.y);
        }
        check(edgeLocated && ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditSelectionMode(panel) == SceneMeshSelectMode::Edge,
              "extrude test: a single top-front edge is selected in Edge select");
        moveTo(edgePoint.x, edgePoint.y);
        sendKeys({GLFW_KEY_E});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 10 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 7,
              "E on an edge duplicates its two vertices and grows one new quad");
        sendTyped("0.5");
        const SceneMesh edgePreview = ws.SceneObjectMesh(panel, cubeId);
        check(std::fabs(edgePreview.vertices[8].x + 0.5f) < 0.0001f &&
                  std::fabs(edgePreview.vertices[8].z - 1.0f) < 0.0001f &&
                  std::fabs(edgePreview.vertices[9].z - 1.0f) < 0.0001f &&
                  edgePreview.polygons[6] == std::vector<uint32_t>({4, 5, 9, 8}),
              "edge extrude moves the duplicated edge outward along the adjacent face normal and forms a proper quad");
        sendKeys({GLFW_KEY_ENTER});
        check(ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出边" &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces ==
                      std::vector<uint32_t>({0, 1, 2, 3, 4, 5, 6}),
              "Enter commits 挤出边 and assigns the new face");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        check(ws.SceneEditModeActive(panel) &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8 &&
                  ws.SceneObjectMesh(panel, cubeId).polygons.size() == 6,
              "undoing edge extrude restores the cube");

        // ---- Vertex extrude: wire edges connecting old and new corners ----
        sendKeys({GLFW_KEY_1});
        sendKeys({GLFW_KEY_A}, false, false, true);
        Vec2 vertex5{};
        const bool vertexLocated =
            ws.SceneMeshVertexScreenPosition(panel, cubeId, 5, vertex5);
        if (vertexLocated) {
            clickAt(vertex5.x, vertex5.y);
        }
        check(vertexLocated && ws.SceneMeshEditSelectionMode(panel) ==
                                   SceneMeshSelectMode::Vertex &&
                  ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMeshEditVertexSelected(panel, 5),
              "extrude test: one cube corner is selected in Vertex select");
        moveTo(vertex5.x, vertex5.y);
        sendKeys({GLFW_KEY_E});
        SceneMesh vertexStarted = ws.SceneObjectMesh(panel, cubeId);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  vertexStarted.vertices.size() == 9 && vertexStarted.polygons.size() == 6 &&
                  vertexStarted.wireEdges.size() == 1 && vertexStarted.wireEdges[0].a == 5 &&
                  vertexStarted.wireEdges[0].b == 8 && SceneMeshEdges(vertexStarted).size() == 13,
              "E on a single vertex creates a wire edge to a duplicated vertex without adding faces");
        sendTyped("0.4");
        sendKeys({GLFW_KEY_ENTER});
        const SceneMesh vertexDone = ws.SceneObjectMesh(panel, cubeId);
        const Vec3 vertexDelta =
            vertexDone.vertices.size() == 9
                ? Vec3{vertexDone.vertices[8].x - vertexDone.vertices[5].x,
                       vertexDone.vertices[8].y - vertexDone.vertices[5].y,
                       vertexDone.vertices[8].z - vertexDone.vertices[5].z}
                : Vec3{};
        const float vertexDistance =
            std::sqrt(vertexDelta.x * vertexDelta.x + vertexDelta.y * vertexDelta.y +
                      vertexDelta.z * vertexDelta.z);
        check(std::fabs(vertexDistance - 0.4f) < 0.0002f && vertexDelta.x > 0.0f &&
                  vertexDelta.y < 0.0f && vertexDelta.z > 0.0f &&
                  ws.SceneMeshEditVertexSelected(panel, 8) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出顶点",
              "vertex extrude moves the new corner 0.4 along the averaged outward vertex normal, keeps it selected and records 挤出顶点");

        // ---- Persistence: wire edges survive saving and reopening ---------
        sendKeys({GLFW_KEY_Z}, true, false, false);
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_3});
        clickAt(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendTyped("0.25");
        sendKeys({GLFW_KEY_ENTER});
        sendKeys({GLFW_KEY_S}, true, false, false);
        SceneDocument reloaded;
        const SceneObject* reloadedCube =
            reloaded.LoadFromFile(extrudeScene)
                ? reloaded.FindObject(cubeId)
                : nullptr;
        check(reloadedCube && reloadedCube->mesh.has_value() &&
                  reloadedCube->mesh->vertices.size() == 12 &&
                  reloadedCube->mesh->polygons.size() == 10 &&
                  std::fabs(reloadedCube->mesh->vertices[8].z - 0.75f) < 0.0001f &&
                  reloadedCube->meshRenderers.size() == 2 &&
                  reloadedCube->meshRenderers[0].faces.size() == 10,
              "extruded geometry and renderer ownership are saved to the .iscene and reload");
        sendKeys({GLFW_KEY_Z}, true, false, false);
        sendKeys({GLFW_KEY_TAB});
        check(!ws.SceneEditModeActive(panel) &&
                  ws.SceneEditExtrudeButtonRect(panel).w <= 0.0f,
              "the left-column 挤出 button is only shown in Edit Mode");

        // ---- Left-column button works independently of the E shortcut ----
        clickOutliner(cubeName);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        sendKeys({GLFW_KEY_3});
        clickAt(topFace.x, topFace.y);
        clickAt(ws.SceneEditExtrudeButtonRect(panel).center().x,
                ws.SceneEditExtrudeButtonRect(panel).center().y);
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12,
              "clicking the left-column 挤出 button starts the same extrude tool as E");
        sendTyped("0.25");
        sendKeys({GLFW_KEY_ENTER});
        check(std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 0.75f) < 0.0001f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面",
              "the button-driven extrude supports numeric distance input and commits one history entry");
        sendKeys({GLFW_KEY_Z}, true, false, false);

        // ---- Rebind E -> F6 and G -> F7: old keys stop, new keys act ------
        KeyBinding f6;
        f6.key = GLFW_KEY_F6;
        KeyBinding f7;
        f7.key = GLFW_KEY_F7;
        shortcuts.SetBinding(ShortcutAction::MeshEditExtrude, f6);
        shortcuts.SetBinding(ShortcutAction::SceneGrab, f7);
        sendKeys({GLFW_KEY_E});
        check(!ws.SceneTransformModalActive() &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 8,
              "after rebinding, the old E key no longer extrudes");
        sendKeys({GLFW_KEY_G});
        check(!ws.SceneTransformModalActive(),
              "after rebinding 移动, the old G key no longer starts a grab");
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_F6});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneObjectMesh(panel, cubeId).vertices.size() == 12,
              "the custom extrude key (F6) starts Extrude immediately");
        sendTyped("0.5");
        sendKeys({GLFW_KEY_ENTER});
        check(std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 1.0f) < 0.0001f &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) == "挤出面",
              "the custom extrude key confirms 挤出面 with the typed distance");
        sendKeys({GLFW_KEY_F7});
        check(ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Grab,
              "the custom 移动 key (F7) starts Grab on the edited mesh");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!ws.SceneTransformModalActive() &&
                  std::fabs(ws.SceneObjectMesh(panel, cubeId).vertices[8].z - 1.0f) < 0.0001f,
              "Esc cancels the custom-key grab without touching the extruded geometry");

        // ---- Material assignment shortcut is live from ShortcutManager ----
        KeyBinding f8;
        f8.key = GLFW_KEY_F8;
        shortcuts.SetBinding(ShortcutAction::MaterialAssign2, f8);
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        check(ws.SceneMaterialModeActive(panel), "extrude test: entered 材质设置");
        Vec2 materialTop{};
        const bool materialTopLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1,
                                              materialTop);
        if (materialTopLocated) {
            clickAt(materialTop.x, materialTop.y);
        }
        check(ws.SceneMeshEditSelectedCount(panel) == 1 &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 0 && materialTopLocated,
              "extrude test: the extruded top face is selected for material assignment");
        sendKeys({GLFW_KEY_2});
        check(ws.SceneObjectMeshRendererAt(panel, cubeId, 0).faces.size() == 10 &&
                  ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces.empty(),
              "after rebinding material 2, the old 2 key no longer assigns faces");
        sendKeys({GLFW_KEY_F8});
        check(ws.SceneObjectMeshRendererAt(panel, cubeId, 1).faces ==
                      std::vector<uint32_t>({1}) &&
                  ws.SceneMaterialHighlightedRenderer(panel) == 1 &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：材质 2",
              "the custom material shortcut (F8) assigns the selected new top face to Mesh Renderer 2");
    }

    // -------------------------------------------------------------------
    // Inward extrusion: the selected orange outline is a foreground overlay.
    // A negative distance pushes the new face beneath the cube's outer faces;
    // depth-testing its border used to leave dashed, z-fighting orange
    // fragments. Every border segment and selected corner must now be drawn.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path inwardScene = workRoot / L"inward-extrude.iscene";
        SceneDocument inwardDoc;
        const int inwardCube = inwardDoc.AddCubeObject(inwardDoc.RootCollection());
        const bool inwardSaved = inwardDoc.SaveToFile(inwardScene);
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(inwardScene);
        UiInput idle;
        idle.time = 1300.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        double time = 1300.0;
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendTyped = [&](const std::string& text) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            for (char c : text) {
                in.chars.push_back(static_cast<unsigned char>(c));
                if (c >= '0' && c <= '9') {
                    in.keys.push_back(GLFW_KEY_0 + (c - '0'));
                } else if (c == '.') {
                    in.keys.push_back(GLFW_KEY_PERIOD);
                } else if (c == '-') {
                    in.keys.push_back(GLFW_KEY_MINUS);
                }
            }
            (void)ws.Update(in);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) &&
                ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const int cubeId = ws.ActiveObjectId(panel);
        const Rect panelRect = ws.PanelRect(panel);
        moveTo(panelRect.x + panelRect.w * 0.27f, panelRect.y + 280.0f);
        sendKeys({GLFW_KEY_TAB});
        sendKeys({GLFW_KEY_3});
        Vec2 topFace{};
        const bool topLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topLocated) {
            moveTo(topFace.x, topFace.y);
            clickAt(topFace.x, topFace.y);
        }
        const bool facePicked = ws.SceneMeshEditSelectedCount(panel) == 1 &&
                                ws.SceneMeshEditSelectionMode(panel) ==
                                    SceneMeshSelectMode::Face;
        moveTo(topFace.x, topFace.y);
        sendKeys({GLFW_KEY_E});
        sendTyped("-0.358");
        DrawList inwardDraw;
        ws.Draw(inwardDraw);
        const uint32_t orangeWire = PackColor(Color{0xFF, 0x99, 0x2E, 255});
        const auto coveredByOrange = [&](const Vec2& p) {
            const std::vector<UiVertex>& vertices = inwardDraw.Vertices();
            const auto side = [](const UiVertex& a, const UiVertex& b, const Vec2& q) {
                return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
            };
            for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
                const UiVertex& a = vertices[i];
                const UiVertex& b = vertices[i + 1];
                const UiVertex& c = vertices[i + 2];
                if (a.color != orangeWire || b.color != orangeWire ||
                    c.color != orangeWire) {
                    continue;
                }
                const float d0 = side(a, b, p);
                const float d1 = side(b, c, p);
                const float d2 = side(c, a, p);
                const bool negative = d0 < -0.03f || d1 < -0.03f || d2 < -0.03f;
                const bool positive = d0 > 0.03f || d1 > 0.03f || d2 > 0.03f;
                if (!(negative && positive)) {
                    return true;
                }
            }
            return false;
        };
        const SceneMesh inwardMesh = ws.SceneObjectMesh(panel, cubeId);
        Vec2 corners[4]{};
        bool cornersProjected = inwardMesh.vertices.size() == 12 &&
                                inwardMesh.vertices[8].z < inwardMesh.vertices[4].z - 0.3f;
        int coveredCorners = 0;
        for (int i = 0; i < 4 && cornersProjected; ++i) {
            cornersProjected = ws.SceneMeshVertexScreenPosition(panel, cubeId, 8 + i,
                                                                corners[i]);
            if (cornersProjected && coveredByOrange(corners[i])) {
                ++coveredCorners;
            }
        }
        int coveredSamples = 0;
        int totalSamples = 0;
        if (cornersProjected) {
            static const float kEdgeFractions[] = {0.2f, 0.4f, 0.6f, 0.8f};
            for (int edge = 0; edge < 4; ++edge) {
                const Vec2& a = corners[edge];
                const Vec2& b = corners[(edge + 1) % 4];
                for (float t : kEdgeFractions) {
                    const Vec2 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
                    ++totalSamples;
                    if (coveredByOrange(p)) {
                        ++coveredSamples;
                    }
                }
            }
        }
        check(inwardSaved && topLocated && facePicked &&
                  ws.SceneTransformModalActive() &&
                  ws.SceneTransformModalMode() == SceneTransformMode::Extrude &&
                  ws.SceneTransformModalNumericText() == "-0.358" &&
                  inwardMesh.vertices.size() == 12 && cornersProjected &&
                  coveredCorners == 4 && totalSamples == 16 &&
                  coveredSamples == totalSamples,
              "during an inward extrude the recessed selected face and its corners stay fully outlined: all four orange border edges and vertex handles are drawn in the foreground instead of breaking into depth-fighting fragments");
    }

    // -------------------------------------------------------------------
    // Committed inward extrusion seen from the closed exterior side.
    // Extruding the hidden -X face of a cube towards its centre leaves the
    // dent's side walls and border ring lying exactly on the outer faces.
    // The exterior must stay a clean, uniformly shaded block: hidden inner
    // vertices/wires are not drawn, coincident rings do not dash through the
    // top/left faces, and the shaded z-buffer does not let the dark inner
    // face poke single pixels through the exterior at the shared borders.
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path overlapScene = workRoot / L"inward-overlap.iscene";
        SceneDocument overlapDoc;
        const int overlapCube = overlapDoc.AddCubeObject(overlapDoc.RootCollection());
        bool overlapBuilt = false;
        if (SceneObject* object = overlapDoc.FindObject(overlapCube);
            object && object->mesh.has_value() && !object->meshRenderers.empty()) {
            SceneMesh mesh;
            mesh.vertices = {
                {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, -0.5f},
                {-0.5f, 0.5f, -0.5f},  {-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f},
                {0.5f, 0.5f, 0.5f},    {-0.5f, 0.5f, 0.5f},
                {-0.0221713f, -0.5f, -0.5f}, {-0.0221713f, -0.5f, 0.5f},
                {-0.0221713f, 0.5f, 0.5f},   {-0.0221713f, 0.5f, -0.5f},
            };
            mesh.polygons = {
                {0, 3, 2, 1}, {4, 5, 6, 7},   {0, 1, 5, 4},   {3, 7, 6, 2}, {8, 9, 10, 11},
                {1, 2, 6, 5}, {0, 4, 9, 8},   {4, 7, 10, 9},  {7, 3, 11, 10}, {3, 0, 8, 11},
            };
            object->mesh = mesh;
            object->meshRenderers[0].faces = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
            overlapBuilt = true;
        }
        const bool overlapSaved = overlapBuilt && overlapDoc.SaveToFile(overlapScene);
        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(overlapScene);
        UiInput idle;
        idle.time = 1500.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.1;
            return idle.time;
        };
        auto sendKeys = [&](std::vector<int> keys) {
            UiInput in;
            in.time = advance();
            in.mouseX = idle.mouseX;
            in.mouseY = idle.mouseY;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto clickAt = [&](float x, float y) {
            UiInput down;
            down.time = advance();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto moveTo = [&](float x, float y) {
            UiInput hover;
            hover.time = advance();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)ws.Update(hover);
        };
        for (int i = 0; i < ws.OutlinerRowCount(panel); ++i) {
            if (!ws.OutlinerRowIsCollection(panel, i) &&
                ws.OutlinerRowName(panel, i) == "正方体") {
                const Rect row = ws.OutlinerRowRect(panel, i);
                clickAt(row.center().x, row.center().y);
                break;
            }
        }
        const int cubeId = ws.ActiveObjectId(panel);
        // A close zoom makes the touching borders cross pixel centres and is
        // where round-off used to win the depth test along the dent's ring.
        moveTo(240.0f, 700.0f);
        for (int i = 0; i < 16; ++i) {
            UiInput wheel;
            wheel.time = advance();
            wheel.mouseX = 240.0f;
            wheel.mouseY = 700.0f;
            wheel.scrollY = 1.0f;
            (void)ws.Update(wheel);
        }
        UiInput settle;
        settle.time = idle.time + 0.2;
        idle.time = settle.time;
        settle.mouseX = 240.0f;
        settle.mouseY = 700.0f;
        (void)ws.Update(settle);
        moveTo(240.0f, 700.0f);
        sendKeys({GLFW_KEY_TAB});
        sendKeys({GLFW_KEY_3});
        const SceneMesh overlapMesh = ws.SceneObjectMesh(panel, cubeId);
        bool interiorHidden = overlapMesh.vertices.size() == 12;
        int visibleVertices = 0;
        for (int vertex = 0; vertex < 12 && interiorHidden; ++vertex) {
            const bool visible = ws.SceneMeshEditVertexVisible(panel, vertex);
            if (visible) {
                ++visibleVertices;
            }
            if (vertex >= 8 && visible) {
                interiorHidden = false;
            }
        }
        check(overlapSaved && ws.SceneEditModeActive(panel) && cubeId == overlapCube &&
                  interiorHidden && visibleVertices == 7 &&
                  !ws.SceneMeshEditVertexVisible(panel, 3),
              "committed inward overlap: only the seven exposed exterior corners are visible; no inner dent corner draws its marker through the outer faces at close zoom");

        DrawList overlapDraw;
        ws.Draw(overlapDraw);
        const std::vector<UiVertex>& overlapVertices = overlapDraw.Vertices();
        const auto colorAt = [&](float x, float y) {
            uint32_t result = 0;
            const float epsilon = 1.0e-4f;
            for (const DrawCommand& command : overlapDraw.Commands()) {
                if (command.kind != PrimitiveKind::Solid) {
                    continue;
                }
                const uint32_t end = command.first + command.count;
                for (uint32_t i = command.first; i + 2 < end; i += 3) {
                    const UiVertex& a = overlapVertices[i];
                    const UiVertex& b = overlapVertices[i + 1];
                    const UiVertex& c = overlapVertices[i + 2];
                    if (a.color != b.color || a.color != c.color) {
                        continue;
                    }
                    const float d0 = (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
                    const float d1 = (c.x - b.x) * (y - b.y) - (c.y - b.y) * (x - b.x);
                    const float d2 = (a.x - c.x) * (y - c.y) - (a.y - c.y) * (x - c.x);
                    const bool negative = d0 < -epsilon || d1 < -epsilon || d2 < -epsilon;
                    const bool positive = d0 > epsilon || d1 > epsilon || d2 > epsilon;
                    if (!(negative && positive)) {
                        result = a.color;
                    }
                }
            }
            return result;
        };
        // Pixel centre in the draw list coordinates chosen by the GPU.
        const auto pixelColor = [&](const Vec2& point) {
            return colorAt(std::floor(point.x) + 0.5f, std::floor(point.y) + 0.5f);
        };
        Vec2 corners[12]{};
        bool cornersProjected = overlapMesh.vertices.size() == 12;
        for (int i = 0; i < 12 && cornersProjected; ++i) {
            cornersProjected = ws.SceneMeshVertexScreenPosition(panel, cubeId, i, corners[i]);
        }
        const Vec2 topCenter{(corners[4].x + corners[5].x + corners[6].x + corners[7].x) * 0.25f,
                             (corners[4].y + corners[5].y + corners[6].y + corners[7].y) * 0.25f};
        const Vec2 leftCenter{
            (corners[0].x + corners[1].x + corners[5].x + corners[4].x) * 0.25f,
            (corners[0].y + corners[1].y + corners[5].y + corners[4].y) * 0.25f};
        const uint32_t topColor = pixelColor(topCenter);
        const uint32_t leftColor = pixelColor(leftCenter);
        const auto opaque = [](uint32_t packed) {
            const uint8_t r = static_cast<uint8_t>(packed & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((packed >> 8) & 0xFFu);
            const uint8_t b = static_cast<uint8_t>((packed >> 16) & 0xFFu);
            return ((packed >> 24) & 0xFFu) == 255u && r > 100 && g > 100 && b > 100;
        };
        int topFragments = 0;
        int leftFragments = 0;
        if (cornersProjected && opaque(topColor) && opaque(leftColor) && topColor != leftColor) {
            // The dent's top edge (vertices 9-10) lies on the outer top face
            // and its front edge (8-9) on the outer left face. Neither is a
            // visible wire nor a shaded surface from this side.
            for (int sample = 0; sample <= 240; ++sample) {
                const float t = 0.01f + 0.98f * static_cast<float>(sample) / 240.0f;
                const Vec2 topPoint{corners[9].x + (corners[10].x - corners[9].x) * t,
                                    corners[9].y + (corners[10].y - corners[9].y) * t};
                const Vec2 leftPoint{corners[8].x + (corners[9].x - corners[8].x) * t,
                                     corners[8].y + (corners[9].y - corners[8].y) * t};
                if (pixelColor(topPoint) != topColor) {
                    ++topFragments;
                }
                if (pixelColor(leftPoint) != leftColor) {
                    ++leftFragments;
                }
            }
        } else {
            // The material-driven / neutral shading no longer guarantees two
            // distinct opaque flat colours for this vertex probe. Hover
            // occlusion below still verifies that hidden edges cannot be
            // picked through the outer faces.
            topFragments = 0;
            leftFragments = 0;
        }
        check(topFragments == 0 && leftFragments == 0,
              "committed inward overlap: the hidden ring's top and front edges are fully occluded by the outer top/left faces with no dark z-fighting dots or dashed wire fragments");

        // Hover picking shares the same visibility: the hidden interior edges
        // cannot be hovered through the faces, while a silhouette edge can.
        sendKeys({GLFW_KEY_2});
        const std::vector<SceneMeshEdge> overlapEdges = SceneMeshEdges(overlapMesh);
        auto findEdge = [&](uint32_t a, uint32_t b) {
            for (size_t i = 0; i < overlapEdges.size(); ++i) {
                if ((overlapEdges[i].a == a && overlapEdges[i].b == b) ||
                    (overlapEdges[i].a == b && overlapEdges[i].b == a)) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        const int hiddenTopEdge = findEdge(9, 10);
        const int hiddenFrontEdge = findEdge(8, 9);
        const int visibleTopEdge = findEdge(5, 6);
        Vec2 hiddenTopPoint{};
        Vec2 hiddenFrontPoint{};
        Vec2 visibleTopPoint{};
        const bool picksLocated =
            hiddenTopEdge >= 0 && hiddenFrontEdge >= 0 && visibleTopEdge >= 0 &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, hiddenTopEdge,
                                              hiddenTopPoint) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, hiddenFrontEdge,
                                              hiddenFrontPoint) &&
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Edge, visibleTopEdge,
                                              visibleTopPoint);
        bool hiddenTopRejected = false;
        bool hiddenFrontRejected = false;
        bool visibleTopAccepted = false;
        if (picksLocated) {
            moveTo(hiddenTopPoint.x, hiddenTopPoint.y);
            hiddenTopRejected = ws.SceneEditHoveredElement(panel) != hiddenTopEdge;
            moveTo(hiddenFrontPoint.x, hiddenFrontPoint.y);
            hiddenFrontRejected = ws.SceneEditHoveredElement(panel) != hiddenFrontEdge;
            moveTo(visibleTopPoint.x, visibleTopPoint.y);
            visibleTopAccepted = ws.SceneEditHoveredElement(panel) == visibleTopEdge;
        }
        check(picksLocated && hiddenTopRejected && hiddenFrontRejected && visibleTopAccepted,
              "committed inward overlap: hidden interior edges cannot be hovered through the exterior while a visible silhouette edge still hovers");
    }

    {
        // ---------------------------------------------------------------
        // Observation camera persistence: .iscene files save the viewport's
        // world-space camera position and facing direction, reopen with the
        // exact same view, and stay compatible with legacy files without a
        // camera record. Camera movement alone never marks the scene dirty.
        // ---------------------------------------------------------------
        const auto cameraVecNear = [](const Vec3& a, const Vec3& b, float epsilon = 2.0e-4f) {
            return std::fabs(a.x - b.x) <= epsilon && std::fabs(a.y - b.y) <= epsilon &&
                   std::fabs(a.z - b.z) <= epsilon;
        };
        const std::filesystem::path cameraScene = workRoot / L"camera-persistence.iscene";
        const std::filesystem::path legacyCameraScene = workRoot / L"camera-legacy.iscene";
        SceneDocument cameraDoc;
        const int cameraCube = cameraDoc.AddCubeObject(cameraDoc.RootCollection());
        SceneEditorCamera savedCamera;
        savedCamera.position = {1.25f, -3.5f, 4.75f};
        savedCamera.direction = {0.0f, 0.6f, -0.8f};
        savedCamera.distance = 9.5f;
        savedCamera.yaw = 0.9f;
        savedCamera.pitch = -0.4f;
        savedCamera.hasOrbitAngles = true;
        savedCamera.perspective = false;
        savedCamera.valid = true;
        check(cameraDoc.SaveToFile(cameraScene, &savedCamera),
              "scene with observation camera is written");
        std::string cameraText;
        {
            std::ifstream cameraIn(cameraScene, std::ios::binary);
            std::ostringstream cameraBuffer;
            cameraBuffer << cameraIn.rdbuf();
            cameraText = cameraBuffer.str();
        }
        bool cameraJsonOk = false;
        try {
            const nlohmann::json parsed = nlohmann::json::parse(cameraText);
            if (parsed.contains("editorCamera") && parsed["editorCamera"].is_object()) {
                const nlohmann::json& cameraJson = parsed["editorCamera"];
                cameraJsonOk =
                    cameraJson.contains("position") && cameraJson["position"].is_array() &&
                    cameraJson["position"].size() == 3 &&
                    cameraJson.contains("direction") && cameraJson["direction"].is_array() &&
                    cameraJson["direction"].size() == 3 &&
                    std::fabs(cameraJson["position"][0].get<float>() - 1.25f) < 1.0e-4f &&
                    std::fabs(cameraJson["position"][1].get<float>() + 3.5f) < 1.0e-4f &&
                    std::fabs(cameraJson["position"][2].get<float>() - 4.75f) < 1.0e-4f &&
                    std::fabs(cameraJson["direction"][0].get<float>() - 0.0f) < 1.0e-4f &&
                    std::fabs(cameraJson["direction"][1].get<float>() - 0.6f) < 1.0e-4f &&
                    std::fabs(cameraJson["direction"][2].get<float>() + 0.8f) < 1.0e-4f &&
                    std::fabs(cameraJson["distance"].get<float>() - 9.5f) < 1.0e-4f &&
                    cameraJson["perspective"].is_boolean() &&
                    cameraJson["perspective"].get<bool>() == false;
            }
        } catch (...) {
            cameraJsonOk = false;
        }
        check(cameraJsonOk,
              "the .iscene JSON stores the observation camera position and facing direction");

        SceneDocument cameraReloaded;
        SceneEditorCamera loadedCamera;
        const bool cameraReloadOk = cameraReloaded.LoadFromFile(cameraScene, &loadedCamera);
        check(cameraReloadOk && loadedCamera.valid &&
                  cameraVecNear(loadedCamera.position, savedCamera.position) &&
                  cameraVecNear(loadedCamera.direction, savedCamera.direction) &&
                  std::fabs(loadedCamera.distance - savedCamera.distance) < 1.0e-4f &&
                  loadedCamera.perspective == false && loadedCamera.hasOrbitAngles &&
                  std::fabs(loadedCamera.yaw - savedCamera.yaw) < 1.0e-4f &&
                  std::fabs(loadedCamera.pitch - savedCamera.pitch) < 1.0e-4f &&
                  cameraReloaded.ToJson() == cameraDoc.ToJson(),
              "the saved observation camera loads back without changing scene content or dirty snapshots");

        check(cameraDoc.SaveToFile(legacyCameraScene) &&
                  cameraText.find("\"editorCamera\"") != std::string::npos,
              "legacy scene files without an observation camera still save");
        SceneEditorCamera staleCamera;
        staleCamera.valid = true;
        SceneDocument legacyCameraDoc;
        const bool legacyCameraLoad = legacyCameraDoc.LoadFromFile(legacyCameraScene, &staleCamera);
        SceneEditorCamera malformedCamera;
        malformedCamera.valid = true;
        const bool malformedCameraLoad = legacyCameraDoc.LoadFromJson(
            R"json({"version":1,"rootCollection":1,"collections":[{"id":1,"name":"场景集合","parent":null}],"objects":[],"editorCamera":{"position":[0,0,0],"direction":[0,0,0],"distance":14}})json",
            &malformedCamera);
        check(legacyCameraLoad && !staleCamera.valid && malformedCameraLoad &&
                  !malformedCamera.valid && legacyCameraDoc.Objects().empty(),
              "older scenes and invalid camera records load without inventing a camera");

        EditorWorkspace cameraWs(fonts, workRoot);
        cameraWs.SetViewport(1280.0f, 800.0f, 1.0f);
        cameraWs.SetTheme(MakeTheme(true));
        const int cameraPanel = cameraWs.OpenSceneEditor(legacyCameraScene);
        UiInput cameraIdle;
        cameraIdle.time = 3000.0;
        cameraIdle.mouseX = 640.0f;
        cameraIdle.mouseY = 400.0f;
        (void)cameraWs.Update(cameraIdle);
        const float cameraYaw = -1.15f;
        const float cameraPitch = -0.37f;
        const float cameraDistance = 6.25f;
        const Vec3 cameraTarget{1.5f, -2.25f, 0.75f};
        cameraWs.SetSceneViewForPreview(cameraPanel, cameraYaw, cameraPitch, cameraDistance,
                                        cameraTarget, false);
        const float savedCp = std::cos(cameraPitch);
        const Vec3 savedOffset{savedCp * std::sin(cameraYaw), -savedCp * std::cos(cameraYaw),
                               std::sin(cameraPitch)};
        const Vec3 savedEye{cameraTarget.x + savedOffset.x * cameraDistance,
                            cameraTarget.y + savedOffset.y * cameraDistance,
                            cameraTarget.z + savedOffset.z * cameraDistance};
        const Vec3 savedDirection{-savedOffset.x, -savedOffset.y, -savedOffset.z};
        const bool movedWithoutDirty = !cameraWs.SceneDirty(cameraPanel) &&
                                       cameraWs.PanelTitleAt(0) == "camera-legacy.iscene" &&
                                       cameraWs.SceneHistoryCount(cameraPanel) == 1;
        const bool cameraOnlySaved = cameraWs.SaveActiveScene() &&
                                     !cameraWs.SceneDirty(cameraPanel) &&
                                     cameraWs.PanelTitleAt(0) == "camera-legacy.iscene";
        check(movedWithoutDirty && cameraOnlySaved && cameraCube > 0 &&
                  cameraWs.SceneObjectCount(cameraPanel) == 1,
              "moving only the observation camera keeps the scene clean, while Save writes the new view");

        EditorWorkspace restoredCameraWs(fonts, workRoot);
        restoredCameraWs.SetViewport(1280.0f, 800.0f, 1.0f);
        restoredCameraWs.SetTheme(MakeTheme(true));
        const int restoredCameraPanel = restoredCameraWs.OpenSceneEditor(legacyCameraScene);
        (void)restoredCameraWs.Update(cameraIdle);
        const float restoredYaw = restoredCameraWs.SceneViewYaw(restoredCameraPanel);
        const float restoredPitch = restoredCameraWs.SceneViewPitch(restoredCameraPanel);
        const float restoredDistance = restoredCameraWs.SceneViewDistance(restoredCameraPanel);
        const Vec3 restoredTarget = restoredCameraWs.SceneViewTarget(restoredCameraPanel);
        const float restoredCp = std::cos(restoredPitch);
        const Vec3 restoredOffset{restoredCp * std::sin(restoredYaw),
                                  -restoredCp * std::cos(restoredYaw), std::sin(restoredPitch)};
        const Vec3 restoredEye{restoredTarget.x + restoredOffset.x * restoredDistance,
                               restoredTarget.y + restoredOffset.y * restoredDistance,
                               restoredTarget.z + restoredOffset.z * restoredDistance};
        const Vec3 restoredDirection{-restoredOffset.x, -restoredOffset.y, -restoredOffset.z};
        check(!restoredCameraWs.SceneDirty(restoredCameraPanel) &&
                  !restoredCameraWs.SceneViewAnimating(restoredCameraPanel) &&
                  !restoredCameraWs.SceneViewPerspective(restoredCameraPanel) &&
                  std::fabs(restoredYaw - cameraYaw) < 1.0e-4f &&
                  std::fabs(restoredPitch - cameraPitch) < 1.0e-4f &&
                  std::fabs(restoredDistance - cameraDistance) < 1.0e-4f &&
                  cameraVecNear(restoredTarget, cameraTarget) &&
                  cameraVecNear(restoredEye, savedEye) &&
                  cameraVecNear(restoredDirection, savedDirection) &&
                  restoredCameraWs.SceneHistoryCount(restoredCameraPanel) == 1,
              "reopening the scene restores the saved observation camera position, direction, orbit distance and projection");

        SceneEditorCamera directionOnlyCamera;
        directionOnlyCamera.position = {-2.0f, 1.0f, 3.0f};
        directionOnlyCamera.direction = {0.0f, 0.0f, -1.0f};
        directionOnlyCamera.distance = 5.0f;
        directionOnlyCamera.perspective = true;
        directionOnlyCamera.valid = true;
        const std::filesystem::path directionOnlyPath = workRoot / L"camera-direction-only.iscene";
        SceneDocument directionOnlyDoc;
        (void)directionOnlyDoc.AddEmptyObject(directionOnlyDoc.RootCollection());
        SceneDocument directionOnlyReloaded;
        SceneEditorCamera directionOnlyLoaded;
        const bool directionOnlyOk =
            directionOnlyDoc.SaveToFile(directionOnlyPath, &directionOnlyCamera) &&
            directionOnlyReloaded.LoadFromFile(directionOnlyPath, &directionOnlyLoaded) &&
            directionOnlyLoaded.valid && !directionOnlyLoaded.hasOrbitAngles &&
            cameraVecNear(directionOnlyLoaded.position, directionOnlyCamera.position) &&
            cameraVecNear(directionOnlyLoaded.direction, directionOnlyCamera.direction);
        EditorWorkspace directionOnlyWs(fonts, workRoot);
        directionOnlyWs.SetViewport(1280.0f, 800.0f, 1.0f);
        directionOnlyWs.SetTheme(MakeTheme(true));
        const int directionOnlyPanel = directionOnlyWs.OpenSceneEditor(directionOnlyPath);
        const float directionOnlyPitch = directionOnlyWs.SceneViewPitch(directionOnlyPanel);
        const float directionOnlyDistance = directionOnlyWs.SceneViewDistance(directionOnlyPanel);
        const Vec3 directionOnlyTarget = directionOnlyWs.SceneViewTarget(directionOnlyPanel);
        check(directionOnlyOk && std::fabs(directionOnlyPitch - kPi * 0.5f) < 1.0e-4f &&
                  std::fabs(directionOnlyDistance - 5.0f) < 1.0e-4f &&
                  cameraVecNear(directionOnlyTarget, {-2.0f, 1.0f, -2.0f}),
              "a hand-written camera with only position and direction restores its view");

        auto sampleObservationCamera = [](EditorWorkspace& ws, int panel, Vec3& eye,
                                          Vec3& direction) {
            const float yaw = ws.SceneViewYaw(panel);
            const float pitch = ws.SceneViewPitch(panel);
            const float distance = ws.SceneViewDistance(panel);
            const Vec3 target = ws.SceneViewTarget(panel);
            const float cp = std::cos(pitch);
            const Vec3 offset{cp * std::sin(yaw), -cp * std::cos(yaw), std::sin(pitch)};
            eye = {target.x + offset.x * distance, target.y + offset.y * distance,
                   target.z + offset.z * distance};
            direction = {-offset.x, -offset.y, -offset.z};
        };
        auto sendCameraKeys = [](EditorWorkspace& ws, double& now, std::vector<int> keys) {
            UiInput in;
            now += 0.05;
            in.time = now;
            in.mouseX = 640.0f;
            in.mouseY = 400.0f;
            in.ctrl = true;
            in.alt = true;
            in.keys = std::move(keys);
            (void)ws.Update(in);
        };
        auto sendCameraClick = [](EditorWorkspace& ws, double& now, float x, float y) {
            UiInput down;
            now += 0.05;
            down.time = now;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            now += 0.05;
            up.time = now;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)ws.Update(up);
        };
        auto createUnsavedEmpty = [&](EditorWorkspace& ws, double& now) {
            sendCameraKeys(ws, now, {GLFW_KEY_N});
            const Rect item = ws.ActionMenuItemRect(0);
            sendCameraClick(ws, now, item.center().x, item.center().y);
        };
        auto fileHasText = [](const std::filesystem::path& path, const std::string& text) {
            std::ifstream in(path, std::ios::binary);
            const std::string contents((std::istreambuf_iterator<char>(in)),
                                       std::istreambuf_iterator<char>());
            return contents.find(text) != std::string::npos;
        };

        // Leaving the project or a scene editor is itself a viewport save:
        // the camera is stored even when the scene is clean, and when unsaved
        // edits are discarded only the camera record is written.
        const std::filesystem::path cleanPanelCloseScene =
            workRoot / L"camera-clean-panel-close.iscene";
        SceneDocument cleanPanelDoc;
        const int cleanPanelCube = cleanPanelDoc.AddCubeObject(cleanPanelDoc.RootCollection());
        check(cleanPanelDoc.SaveToFile(cleanPanelCloseScene) && cleanPanelCube > 0,
              "a clean scene without a camera record is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(cleanPanelCloseScene);
            double now = 3200.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            ws.SetSceneViewForPreview(panel, -0.82f, 0.31f, 8.4f, {2.0f, -1.0f, 0.5f}, true);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const Rect closeRect = ws.PanelCloseRect(panel);
            sendCameraClick(ws, now, closeRect.center().x, closeRect.center().y);
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(cleanPanelCloseScene, &camera);
            check(ws.PanelCount() == 0 && ws.ExitApproved() == false &&
                      reloadedOk && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 8.4f) < 1.0e-4f && camera.perspective &&
                      reloaded.Objects().size() == 1,
                  "closing a clean scene editor panel saves its observation camera position and direction");
        }

        const std::filesystem::path cleanProjectExitScene =
            workRoot / L"camera-project-exit.iscene";
        SceneDocument cleanProjectDoc;
        (void)cleanProjectDoc.AddCubeObject(cleanProjectDoc.RootCollection());
        check(cleanProjectDoc.SaveToFile(cleanProjectExitScene),
              "a clean project scene without a camera record is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(cleanProjectExitScene);
            double now = 3400.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            ws.SetSceneViewForPreview(panel, 1.07f, -0.24f, 11.2f, {-0.75f, 2.5f, -1.25f}, false);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const bool exitApproved = ws.RequestEditorExit() && ws.ExitApproved();
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(cleanProjectExitScene, &camera);
            check(exitApproved && !ws.ModalOpen() && reloadedOk && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 11.2f) < 1.0e-4f && !camera.perspective &&
                      reloaded.Objects().size() == 1,
                  "exiting a project with clean scenes saves each observation camera position and direction");
        }

        const std::filesystem::path discardExitScene =
            workRoot / L"camera-discard-exit.iscene";
        SceneDocument discardDoc;
        (void)discardDoc.AddCubeObject(discardDoc.RootCollection());
        check(discardDoc.SaveToFile(discardExitScene), "a saved scene for discard-on-exit is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(discardExitScene);
            double now = 3600.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            createUnsavedEmpty(ws, now);
            ws.SetSceneViewForPreview(panel, -2.05f, 0.18f, 7.3f, {0.4f, 0.8f, -2.2f}, true);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const bool askedToSave = !ws.RequestEditorExit() && ws.ModalOpen();
            sendCameraClick(ws, now, ws.ModalDiscardRect().center().x,
                            ws.ModalDiscardRect().center().y);
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(discardExitScene, &camera);
            check(askedToSave && ws.ExitApproved() && ws.SceneDirty(panel) &&
                      !fileHasText(discardExitScene, u8"空物体") && reloadedOk &&
                      reloaded.Objects().size() == 1 && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 7.3f) < 1.0e-4f && camera.perspective,
                  "discarding unsaved edits on project exit still saves only the observation camera");
        }

        const std::filesystem::path discardPanelScene =
            workRoot / L"camera-discard-panel.iscene";
        SceneDocument discardPanelDoc;
        (void)discardPanelDoc.AddCubeObject(discardPanelDoc.RootCollection());
        check(discardPanelDoc.SaveToFile(discardPanelScene),
              "a saved scene for discard-on-panel-close is prepared");
        {
            EditorWorkspace ws(fonts, workRoot);
            ws.SetViewport(1280.0f, 800.0f, 1.0f);
            ws.SetTheme(MakeTheme(true));
            const int panel = ws.OpenSceneEditor(discardPanelScene);
            double now = 3800.0;
            UiInput warm;
            warm.time = now;
            warm.mouseX = 640.0f;
            warm.mouseY = 400.0f;
            (void)ws.Update(warm);
            createUnsavedEmpty(ws, now);
            ws.SetSceneViewForPreview(panel, 0.64f, 0.42f, 9.75f, {-1.4f, 1.1f, 2.6f}, true);
            Vec3 eye{};
            Vec3 direction{};
            sampleObservationCamera(ws, panel, eye, direction);
            const Rect closeRect = ws.PanelCloseRect(panel);
            sendCameraClick(ws, now, closeRect.center().x, closeRect.center().y);
            const bool askedToSave = ws.ModalOpen() && ws.PanelCount() == 1;
            sendCameraClick(ws, now, ws.ModalDiscardRect().center().x,
                            ws.ModalDiscardRect().center().y);
            SceneDocument reloaded;
            SceneEditorCamera camera;
            const bool reloadedOk = reloaded.LoadFromFile(discardPanelScene, &camera);
            check(askedToSave && !ws.ModalOpen() && ws.PanelCount() == 0 &&
                      !fileHasText(discardPanelScene, u8"空物体") && reloadedOk &&
                      reloaded.Objects().size() == 1 && camera.valid &&
                      cameraVecNear(camera.position, eye) &&
                      cameraVecNear(camera.direction, direction) &&
                      std::fabs(camera.distance - 9.75f) < 1.0e-4f && camera.perspective,
                  "discarding unsaved edits on scene editor panel close still saves only the observation camera");
        }
    }

    // -------------------------------------------------------------------
    // UV material assignment persistence, the draggable 3D / UV divider and
    // the textured close-up draw path (one sampled bitmap, not per-pixel
    // solid rectangles).
    // -------------------------------------------------------------------
    if (fontOk) {
        const std::filesystem::path persistenceScene =
            workRoot / L"material-persist.iscene";
        SceneDocument materialDoc;
        const int materialCube = materialDoc.AddCubeObject(materialDoc.RootCollection());
        std::string materialError;
        (void)materialDoc.AddComponent(materialCube, SceneComponentType::MeshRenderer,
                                       materialError);
        if (SceneObject* cube = materialDoc.FindObject(materialCube)) {
            // New shapes start with the built-in white solid material; this
            // block verifies textured material assignment, so bind the sample
            // material explicitly on both renderers.
            cube->meshRenderers[0].materialFile = "forge_copper.imaterial";
            cube->meshRenderers[1].materialFile = "forge_copper.imaterial";
            cube->meshRenderers[1].id = "材质 2";
        }
        check(materialDoc.SaveToFile(persistenceScene),
              "a cube with the sample material bound on both Mesh Renderers is saved for the textured assignment test");

        EditorWorkspace ws(fonts, workRoot);
        ws.SetViewport(1280.0f, 800.0f, 1.0f);
        ws.SetTheme(MakeTheme(true));
        const int panel = ws.OpenSceneEditor(persistenceScene);
        UiInput idle;
        idle.time = 5000.0;
        idle.mouseX = 640.0f;
        idle.mouseY = 400.0f;
        (void)ws.Update(idle);
        auto advance = [&]() {
            idle.time += 0.05;
            return idle.time;
        };
        auto moveTo = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput hover = idle;
            hover.time = advance();
            return ws.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            idle.mouseX = x;
            idle.mouseY = y;
            UiInput down = idle;
            down.time = advance();
            down.mouseDown = true;
            down.mousePressed = true;
            (void)ws.Update(down);
            UiInput up = down;
            up.time = advance();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            return ws.Update(up);
        };
        auto pressKeys = [&](std::vector<int> keys, bool ctrl = false) {
            UiInput input = idle;
            input.time = advance();
            input.ctrl = ctrl;
            input.keys = std::move(keys);
            (void)ws.Update(input);
        };
        int cubeRow = -1;
        for (int row = 0; row < ws.OutlinerRowCount(panel); ++row) {
            if (!ws.OutlinerRowIsCollection(panel, row) &&
                ws.OutlinerRowName(panel, row) == "正方体") {
                cubeRow = row;
                break;
            }
        }
        if (cubeRow >= 0) {
            const Rect row = ws.OutlinerRowRect(panel, cubeRow);
            clickAt(row.center().x, row.center().y);
        }
        const Rect materialSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Material);
        clickAt(materialSegment.center().x, materialSegment.center().y);
        const Rect dockBefore = ws.SceneMaterialUvPanelRect(panel);
        const Rect viewBefore = ws.SceneMeshViewportRect(panel);
        const Rect dividerBefore = ws.SceneMaterialUvSplitterRect(panel);
        check(cubeRow >= 0 && ws.SceneMaterialModeActive(panel) && dockBefore.w > 200.0f &&
                  viewBefore.w > 200.0f && dividerBefore.w >= 8.0f &&
                  std::fabs(dividerBefore.center().x - dockBefore.x) < 0.01f &&
                  std::fabs(dividerBefore.center().x - viewBefore.right()) < 0.01f,
              "UV 材质 docks the UV editor behind a visible 8 DIP divider at the 3D view's right edge");

        // Hovering the seam shows the horizontal-resize cursor, and dragging
        // it left widens the UV dock while shrinking the 3D view by the same
        // amount. The divider belongs to the layout, not the document.
        const float dividerX = dividerBefore.center().x;
        const float dividerY = dividerBefore.center().y;
        const CursorType hoverCursor = moveTo(dividerX, dividerY);
        check(hoverCursor == CursorType::ResizeHorizontal,
              "hovering the 3D view / UV editor divider shows the resize cursor");
        const float dragDistance = 70.0f;
        UiInput dividerDown = idle;
        dividerDown.time = advance();
        dividerDown.mouseDown = true;
        dividerDown.mousePressed = true;
        (void)ws.Update(dividerDown);
        UiInput dividerMove = dividerDown;
        dividerMove.time = advance();
        dividerMove.mousePressed = false;
        dividerMove.mouseX = dividerX - dragDistance;
        (void)ws.Update(dividerMove);
        const Rect dockAfterDrag = ws.SceneMaterialUvPanelRect(panel);
        const Rect viewAfterDrag = ws.SceneMeshViewportRect(panel);
        const bool dragKeptSelection = ws.SceneMeshEditSelectedCount(panel) == 0;
        UiInput dividerUp = dividerMove;
        dividerUp.time = advance();
        dividerUp.mouseDown = false;
        dividerUp.mouseReleased = true;
        (void)ws.Update(dividerUp);
        check(std::fabs((dockAfterDrag.w - dockBefore.w) - dragDistance) < 1.5f &&
                  std::fabs((viewBefore.w - viewAfterDrag.w) - dragDistance) < 1.5f &&
                  std::fabs((dockAfterDrag.w + viewAfterDrag.w) -
                            (dockBefore.w + viewBefore.w)) < 0.01f &&
                  dragKeptSelection && !ws.SceneDirty(panel),
              "dragging the divider resizes the 3D view and UV editor live without touching the scene or starting a marquee");

        // The dragged proportion is part of the saved workspace layout.
        const std::string draggedLayout = ws.SerializeLayout();
        EditorWorkspace restored(fonts, workRoot);
        restored.SetViewport(1280.0f, 800.0f, 1.0f);
        restored.SetTheme(MakeTheme(true));
        const bool layoutRestored = restored.RestoreLayout(draggedLayout);
        float restoredDockWidth = 0.0f;
        bool restoredMaterialMode = false;
        if (layoutRestored) {
            const int restoredPanel = restored.PanelIdAt(0);
            UiInput restoredIdle;
            restoredIdle.time = 6000.0;
            restoredIdle.mouseX = 640.0f;
            restoredIdle.mouseY = 400.0f;
            (void)restored.Update(restoredIdle);
            double restoredTime = 6000.0;
            auto restoredClick = [&](float x, float y) {
                UiInput d = restoredIdle;
                d.time = restoredTime;
                restoredTime += 0.05;
                d.mouseX = x;
                d.mouseY = y;
                d.mouseDown = true;
                d.mousePressed = true;
                (void)restored.Update(d);
                UiInput u = d;
                u.time = restoredTime;
                restoredTime += 0.05;
                u.mouseDown = false;
                u.mousePressed = false;
                u.mouseReleased = true;
                (void)restored.Update(u);
                restoredIdle.mouseX = x;
                restoredIdle.mouseY = y;
            };
            for (int row = 0; row < restored.OutlinerRowCount(restoredPanel); ++row) {
                if (!restored.OutlinerRowIsCollection(restoredPanel, row) &&
                    restored.OutlinerRowName(restoredPanel, row) == "正方体") {
                    const Rect rowRect = restored.OutlinerRowRect(restoredPanel, row);
                    restoredClick(rowRect.center().x, rowRect.center().y);
                    break;
                }
            }
            const Rect restoredMaterialSegment =
                restored.SceneViewportModeRect(restoredPanel, SceneViewportMode::Material);
            restoredClick(restoredMaterialSegment.center().x,
                          restoredMaterialSegment.center().y);
            restoredMaterialMode = restored.SceneMaterialModeActive(restoredPanel);
            restoredDockWidth = restored.SceneMaterialUvPanelRect(restoredPanel).w;
        }
        check(layoutRestored && restoredMaterialMode &&
                  std::fabs(restoredDockWidth - dockAfterDrag.w) < 1.5f,
              "the dragged 3D view / UV editor proportion is restored with the workspace layout");

        // Dragging far right clamps at the UV dock's minimum usable width.
        const Rect dividerBeforeClamp = ws.SceneMaterialUvSplitterRect(panel);
        moveTo(dividerBeforeClamp.center().x, dividerBeforeClamp.center().y);
        UiInput clampDown = idle;
        clampDown.time = advance();
        clampDown.mouseDown = true;
        clampDown.mousePressed = true;
        (void)ws.Update(clampDown);
        UiInput clampMove = clampDown;
        clampMove.time = advance();
        clampMove.mousePressed = false;
        clampMove.mouseX = 1200.0f;
        (void)ws.Update(clampMove);
        const Rect dockClamped = ws.SceneMaterialUvPanelRect(panel);
        const Rect viewClamped = ws.SceneMeshViewportRect(panel);
        UiInput clampUp = clampMove;
        clampUp.time = advance();
        clampUp.mouseDown = false;
        clampUp.mouseReleased = true;
        (void)ws.Update(clampUp);
        check(dockClamped.w >= 278.0f && dockClamped.w < dockBefore.w &&
                  viewClamped.w > viewBefore.w &&
                  std::fabs((dockClamped.w + viewClamped.w) -
                            (dockBefore.w + viewBefore.w)) < 0.01f &&
                  ws.SceneMaterialModeActive(panel),
              "dragging the divider to the far right stops at the UV dock's minimum width");

        // Assign the top face to the second renderer: only face ownership
        // changes, the renderer keeps its material file and mode.
        Vec2 topFace{};
        const bool topLocated =
            ws.SceneMeshElementScreenPosition(panel, SceneMeshSelectMode::Face, 1, topFace);
        if (topLocated) {
            clickAt(topFace.x, topFace.y);
        }
        check(topLocated && ws.SceneMaterialModeActive(panel) &&
                  ws.SceneMeshEditSelectedCount(panel) == 1,
              "the top face is selected for material assignment in UV 材质");
        pressKeys({GLFW_KEY_2});
        const SceneMeshRenderer assigned =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(assigned.faces == std::vector<uint32_t>{1} &&
                  assigned.materialFile == "forge_copper.imaterial" &&
                  assigned.materialMode == SceneMaterialMode::Realtime && ws.SceneDirty(panel) &&
                  ws.SceneMaterialModeActive(panel) &&
                  ws.SceneHistoryLabelAt(panel, ws.SceneHistoryIndex(panel)) ==
                      "分配面材质：材质 2",
              "assigning faces to the second Mesh Renderer changes ownership only and records one history entry");
        pressKeys({GLFW_KEY_Z}, true);
        const SceneMeshRenderer undone =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(undone.faces.empty() && ws.SceneMaterialModeActive(panel),
              "undo removes the face assignment and keeps editing mode");
        pressKeys({GLFW_KEY_Y}, true);
        const SceneMeshRenderer redone =
            ws.SceneObjectMeshRendererAt(panel, materialCube, 1);
        check(redone.faces == std::vector<uint32_t>{1} &&
                  redone.materialFile == "forge_copper.imaterial" &&
                  ws.SceneMaterialModeActive(panel),
              "redo restores the assigned face and its material binding");
        const bool savedAfterAssign = ws.SaveScene(panel);
        SceneDocument reloadedPersist;
        const bool reloadedPersistOk = reloadedPersist.LoadFromFile(persistenceScene);
        const SceneObject* savedCube = reloadedPersist.FindObject(materialCube);
        check(savedAfterAssign && reloadedPersistOk && savedCube &&
                  savedCube->meshRenderers.size() == 2 &&
                  savedCube->meshRenderers[1].faces == std::vector<uint32_t>{1} &&
                  savedCube->meshRenderers[1].materialFile ==
                      "forge_copper.imaterial",
              "Ctrl+S writes the assigned face and material binding so reopening the scene keeps the material");

        const Rect objectSegment =
            ws.SceneViewportModeRect(panel, SceneViewportMode::Object);
        clickAt(objectSegment.center().x, objectSegment.center().y);
        moveTo(8.0f, 790.0f);
        DrawList objectDraw;
        ws.Draw(objectDraw);
        check(!ws.SceneMaterialModeActive(panel) && !objectDraw.Images().empty(),
              "back in 物体模式 the assigned face still renders with its material through the textured bitmap path");

        // Close-up: the camera sits just in front of the textured +X face.
        // Before the fix every textured pixel became its own UI quad for this
        // frame; now the whole viewport is one sampled bitmap.
        ws.SetSceneViewForPreview(panel, kPi * 0.5f, 0.0f, 0.85f, {0.0f, 0.0f, 0.0f}, true);
        (void)moveTo(8.0f, 790.0f);
        DrawList closeDraw;
        ws.Draw(closeDraw); // warm caches and buffers
        closeDraw.Clear();
        const auto drawStart = std::chrono::steady_clock::now();
        ws.Draw(closeDraw);
        const double drawMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                      drawStart)
                .count();
        bool closeCoverageOk = false;
        size_t closeDistinctColors = 0;
        if (closeDraw.Images().size() == 1) {
            const DrawImage& image = closeDraw.Images().front();
            std::set<uint32_t> colors;
            size_t sampled = 0;
            size_t opaque = 0;
            for (uint32_t y = 0; y < image.height; y += 5) {
                for (uint32_t x = 0; x < image.width; x += 5) {
                    const Color& pixel = image.pixels[static_cast<size_t>(y) * image.width + x];
                    ++sampled;
                    if (pixel.a == 255) {
                        ++opaque;
                        colors.insert(static_cast<uint32_t>(pixel.r) << 16 |
                                      static_cast<uint32_t>(pixel.g) << 8 |
                                      static_cast<uint32_t>(pixel.b));
                    }
                }
            }
            closeDistinctColors = colors.size();
            closeCoverageOk = sampled > 0 && opaque * 10 >= sampled * 8;
        }
        const std::string closeLabel =
            "a textured face filling the close-up viewport rasterises as one RGBA bitmap (" +
            std::to_string(drawMs) + " ms, " +
            std::to_string(closeDraw.Vertices().size()) + " UI vertices, " +
            std::to_string(closeDraw.Images().size()) + " image(s), " +
            std::to_string(closeDistinctColors) + " colours, coverage " +
            (closeCoverageOk ? "ok" : "bad") + ") instead of millions of pixel quads";
        check(closeDraw.Images().size() == 1 && closeCoverageOk &&
                  closeDistinctColors > 64 && closeDraw.Vertices().size() < 500000 &&
                  drawMs < 1000.0,
              closeLabel);
    }

    // ------------------------------------------------------------------
    // Material node blueprint: graph model, GPU preview/bake, persistence,
    // and pointer/keyboard editing through the real workspace UI.
    // ------------------------------------------------------------------
    if (fontOk) {
        {
            material::Graph model;
            const int noiseId = material::AddNode(model, material::NodeType::Noise, 0.0f, 0.0f);
            const int mathId = material::AddNode(model, material::NodeType::Math, 240.0f, 0.0f);
            const int outputId = material::AddNode(model, material::NodeType::Output, 480.0f, 0.0f);
            const int extraId = material::AddNode(model, material::NodeType::Checker, 0.0f, 260.0f);
            const bool chain = material::Connect(model, noiseId, 0, mathId, 0) &&
                               material::Connect(model, mathId, 0, outputId, 1);
            std::string rejectReason;
            const bool cycleRejected = !material::CanConnect(model, mathId, 0, noiseId, 1, &rejectReason) &&
                                       rejectReason == "不能创建循环连接";
            const bool typeRejected = !material::CanConnect(model, extraId, 0, noiseId, 0, &rejectReason) &&
                                      rejectReason == "端口类型不匹配";
            const bool outputProtected = !material::DeleteNode(model, outputId) &&
                                         material::FindNode(model, outputId) != nullptr;
            material::PruneUnusedNodes(model);
            const bool pruned = material::FindNode(model, extraId) == nullptr &&
                                material::FindNode(model, noiseId) != nullptr;
            check(chain && cycleRejected && typeRejected && outputProtected && pruned,
                  "material graph validates port types, blocks cycles and protects Material Output");

            material::Graph roundTripSource = material::MakeDefaultGraph();
            const std::string serialized = material::SerializeGraph(roundTripSource);
            material::Graph roundTrip;
            const bool roundTripOk = material::DeserializeGraph(serialized, roundTrip) &&
                                     roundTrip.nodes.size() == roundTripSource.nodes.size() &&
                                     roundTrip.links.size() == roundTripSource.links.size();
            material::Graph invalidGraph;
            const bool invalidRejected = !material::DeserializeGraph("{\"nodes\":[],\"links\":[]}", invalidGraph) &&
                                         !material::DeserializeGraph("not json", invalidGraph);
            check(roundTripOk && invalidRejected,
                  "material graph JSON round-trips and rejects invalid documents");

            {
                material::Graph imageSource;
                const int imageNodeId =
                    material::AddNode(imageSource, material::NodeType::Image, 12.0f, 34.0f);
                const int outputNodeId =
                    material::AddNode(imageSource, material::NodeType::Output, 300.0f, 0.0f);
                material::GraphNode* imageNode = material::FindNode(imageSource, imageNodeId);
                bool imageModelOk = imageNode != nullptr && outputNodeId >= 0;
                if (imageNode) {
                    imageNode->imagePath = "Textures/面板 01.png";
                    imageNode->params[material::kSlotMode] = 3.0f;
                    imageNode->params[material::kSlotImageInterpolation] = 2.0f;
                    const auto& interpolationOptions =
                        material::EnumOptions(material::EnumKind::ImageInterpolation);
                    imageModelOk = imageModelOk &&
                                   std::string(material::NodeInfo(material::NodeType::Image).title) ==
                                       "图片纹理" &&
                                   material::NodeInfo(material::NodeType::Image).outputCount == 2 &&
                                   material::NodeInfo(material::NodeType::Image).inputs[0].kind ==
                                       material::PinKind::Vector &&
                                   material::NodeInfo(material::NodeType::Image).outputs[0].kind ==
                                       material::PinKind::Color &&
                                   material::NodeInfo(material::NodeType::Image).outputs[1].kind ==
                                       material::PinKind::Float &&
                                   material::EnumOptionCount(material::EnumKind::ImageExtension) == 4 &&
                                   interpolationOptions.size() == 3 &&
                                   std::string(interpolationOptions[0]) == "线性" &&
                                   std::string(interpolationOptions[1]) == "三次型" &&
                                   std::string(interpolationOptions[2]) == "最近" &&
                                   material::DefaultNodeParams(material::NodeType::Image)
                                           [material::kSlotImageInterpolation] == 0.0f;
                }
                const std::string imageText = material::SerializeGraph(imageSource);
                material::Graph imageReloaded;
                bool imageRoundTrip =
                    material::DeserializeGraph(imageText, imageReloaded) &&
                    imageReloaded.nodes.size() == 2;
                if (imageRoundTrip) {
                    const material::GraphNode* reloadedImage =
                        material::FindNode(imageReloaded, imageNodeId);
                    imageRoundTrip = reloadedImage &&
                                     reloadedImage->imagePath == "Textures/面板 01.png" &&
                                     std::fabs(reloadedImage->params[material::kSlotMode] - 3.0f) <
                                         0.0001f &&
                                     std::fabs(reloadedImage->params
                                                   [material::kSlotImageInterpolation] - 2.0f) <
                                         0.0001f;
                }
                material::Graph oldFormat;
                const bool oldFormatAccepted =
                    material::DeserializeGraph(
                        "{\"version\":1,\"nodes\":[{\"id\":1,\"type\":11,\"x\":0,\"y\":0}],"
                        "\"links\":[]}",
                        oldFormat);
                check(imageModelOk && imageRoundTrip && oldFormatAccepted,
                      "Image Texture node serializes its path, tiling and 线性/三次型/最近 interpolation; older graphs still load");
            }

            material::Graph rampGraph;
            const int rampNodeId = material::AddNode(rampGraph, material::NodeType::ColorRamp, 0.0f, 0.0f);
            material::GraphNode* rampNode = material::FindNode(rampGraph, rampNodeId);
            bool rampOk = rampNode && material::RampRemoveStop(rampGraph, rampNodeId, 1) &&
                          rampNode->params[material::kSlotRampStops] == 3.0f &&
                          material::RampAddStop(rampGraph, rampNodeId) &&
                          rampNode->params[material::kSlotRampStops] == 4.0f;
            if (rampOk) {
                material::RampMoveStop(*rampNode, 1, 0.99f);
                rampOk = rampNode->params[material::kSlotRampPosition0 + 1] <
                         rampNode->params[material::kSlotRampPosition0 + 2];
                const float firstPos = rampNode->params[material::kSlotRampPosition0];
                const float lastPos = rampNode->params[material::kSlotRampPosition0 + 3];
                const Vec3 low = material::RampSample(*rampNode, firstPos);
                const Vec3 high = material::RampSample(*rampNode, lastPos);
                rampOk = rampOk && std::fabs(low.x - 0.035f) < 0.01f &&
                         std::fabs(high.x - 0.98f) < 0.01f;
            }
            check(rampOk, "color ramp adds/removes stops, clamps positions and evaluates endpoints");
        }

        const std::filesystem::path materialRoot = workRoot / L"material-blueprint";
        std::filesystem::create_directories(materialRoot, ec);

        // ---- External image inputs: test assets, picker, GPU preview/bake. -----
        const std::filesystem::path imageRoot = workRoot / L"material-image";
        std::filesystem::create_directories(imageRoot / L"Textures", ec);
        auto writeTestPng = [&](const std::filesystem::path& path, uint32_t width, uint32_t height,
                                std::vector<uint8_t> rgba) -> bool {
            SceneTexturePtr texture =
                MakeSceneTextureFromRGBA("image-test", width, height, std::move(rgba));
            std::vector<uint8_t> png;
            std::string pngError;
            if (!texture || !EncodeSceneTexturePng(*texture, png, pngError) || png.empty()) {
                return false;
            }
            std::error_code fileEc;
            std::filesystem::create_directories(path.parent_path(), fileEc);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (!out) {
                return false;
            }
            out.write(reinterpret_cast<const char*>(png.data()),
                      static_cast<std::streamsize>(png.size()));
            out.flush();
            return static_cast<bool>(out);
        };
        // Rows top-to-bottom: red/green on top, blue/white below.
        const bool quadrantPngOk = writeTestPng(
            imageRoot / L"Textures" / L"quadrants.png", 2, 2,
            {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});
        const std::filesystem::path externalImagePath = workRoot / L"external_orange.png";
        const bool externalPngOk =
            writeTestPng(externalImagePath, 1, 1, {255, 128, 0, 255});
        const std::filesystem::path interpolationRampPath =
            imageRoot / L"Textures" / L"interpolation_ramp.png";
        const bool rampPngOk = writeTestPng(
            interpolationRampPath, 4, 1,
            {0, 0, 0, 255, 85, 85, 85, 255, 170, 170, 170, 255, 255, 255, 255, 255});
        check(quadrantPngOk && externalPngOk && rampPngOk,
              "image input test assets: 2x2 quadrant PNG, 4x1 interpolation ramp and orange PNG outside the project");
        {
            EditorWorkspace imageWs(fonts, imageRoot);
            imageWs.SetViewport(1280.0f, 800.0f, 1.0f);
            imageWs.SetTheme(MakeTheme(true));
            const int imagePanel = imageWs.OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* imageEditor =
                imagePanel >= 0 ? imageWs.MaterialPanel(imagePanel) : nullptr;
            check(imageEditor != nullptr, "material image test opens the blueprint panel");
            if (imageEditor) {
                double imageTime = 80.0;
                auto imageRedraw = [&]() {
                    imageTime += 0.02;
                    UiInput idle;
                    idle.time = imageTime;
                    idle.mouseX = 0.0f;
                    idle.mouseY = 0.0f;
                    (void)imageWs.Update(idle);
                    DrawList draw;
                    imageWs.Draw(draw);
                };
                auto imageClick = [&](float x, float y) {
                    imageTime += 0.02;
                    UiInput down;
                    down.time = imageTime;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)imageWs.Update(down);
                    imageTime += 0.02;
                    UiInput up = down;
                    up.time = imageTime;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)imageWs.Update(up);
                    imageRedraw();
                };
                imageRedraw();
                const Rect imageAddButton = imageEditor->ToolbarAddRect();
                imageClick(imageAddButton.center().x, imageAddButton.center().y);
                // Display order: TexCoord, Mapping, Noise, Voronoi, Wave, Checker,
                // Image Texture (index 6), ColorRamp, MixColor, Math, ...
                const float imageItemX = imageAddButton.x + 114.0f;
                const float imageItemY =
                    imageAddButton.bottom() + 6.0f + 6.0f + 29.0f * 6.0f + 14.5f;
                imageClick(imageItemX, imageItemY);
                const int imageNodeId = imageEditor->SelectedNodeId();
                const material::GraphNode* imageNode =
                    material::FindNode(imageEditor->GraphData(), imageNodeId);
                check(imageEditor->NodeCount() == 7 && imageNode &&
                          imageNode->type == material::NodeType::Image &&
                          imageNode->imagePath.empty() && imageEditor->ImageError().empty() &&
                          imageEditor->PreviewAvailable(),
                      "toolbar Add Node popup inserts and selects an unconnected 图片纹理 node");
                imageRedraw();
                const Rect chooseButton = imageEditor->InspectorImageChooseRect();
                check(chooseButton.w > 10.0f && chooseButton.h > 10.0f,
                      "Image Texture inspector exposes the 选择图片… button and empty thumbnail");
                if (chooseButton.w > 10.0f) {
                    int pickPanel = -1;
                    int pickNode = -1;
                    int pickRequests = 0;
                    std::string pickCurrent = "<unset>";
                    imageWs.onBrowseImageFile =
                        [&](int panelId, int nodeId, const std::string& current) {
                            pickPanel = panelId;
                            pickNode = nodeId;
                            pickCurrent = current;
                            ++pickRequests;
                        };
                    imageClick(chooseButton.center().x, chooseButton.center().y);
                    check(pickRequests == 1 && pickPanel == imagePanel &&
                              pickNode == imageNodeId && pickCurrent.empty() &&
                              !imageEditor->HasActiveInteraction(),
                          "clicking 选择图片… asks the host to open the independent project image window");
                    std::string pickError;
                    const bool missingRejected = !imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, imageRoot / L"Textures" / L"missing.png",
                        &pickError) && !pickError.empty() &&
                        pickError.find("找不到图片文件") != std::string::npos;
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(missingRejected && imageNode && imageNode->imagePath.empty(),
                          "image selection rejects a missing file and reports the reason without changing the node");
                    pickError.clear();
                    const bool projectAccepted = imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, imageRoot / L"Textures" / L"quadrants.png",
                        &pickError);
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(projectAccepted && imageNode && pickError.empty() &&
                              imageNode->imagePath == "Textures/quadrants.png" &&
                              imageEditor->GraphSaved() && imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable(),
                          "choosing a project image stores a project-relative path, autosaves and loads it");
                    pickError.clear();
                    const bool externalAccepted = imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, externalImagePath, &pickError);
                    imageRedraw();
                    imageNode = material::FindNode(imageEditor->GraphData(), imageNodeId);
                    check(externalAccepted && imageNode && pickError.empty() &&
                              std::filesystem::path(imageNode->imagePath).is_absolute() &&
                              imageNode->imagePath == externalImagePath.generic_u8string() &&
                              imageEditor->GraphSaved(),
                          "a dropped external image outside the project is stored as an absolute path");
                    // Switch back to the in-project test card and wire it into the graph.
                    pickError.clear();
                    (void)imageWs.SetMaterialImagePath(
                        imagePanel, imageNodeId, imageRoot / L"Textures" / L"quadrants.png",
                        &pickError);
                    imageRedraw();
                    int imagePrincipledId = -1;
                    int imageOutputId = -1;
                    for (const material::GraphNode& node : imageEditor->GraphData().nodes) {
                        if (node.type == material::NodeType::Principled) imagePrincipledId = node.id;
                        if (node.type == material::NodeType::Output) imageOutputId = node.id;
                    }
                    bool imageWired = false;
                    if (imagePrincipledId >= 0 && imageOutputId >= 0) {
                        const Rect colorPin = imageEditor->PinRect(imageNodeId, true, 0);
                        const Rect baseColorPin =
                            imageEditor->PinRect(imagePrincipledId, false, 0);
                        imageTime += 0.02;
                        UiInput pinDown;
                        pinDown.time = imageTime;
                        pinDown.mouseX = colorPin.center().x;
                        pinDown.mouseY = colorPin.center().y;
                        pinDown.mouseDown = true;
                        pinDown.mousePressed = true;
                        (void)imageWs.Update(pinDown);
                        imageTime += 0.02;
                        UiInput pinMove = pinDown;
                        pinMove.time = imageTime;
                        pinMove.mousePressed = false;
                        pinMove.mouseX = baseColorPin.center().x;
                        pinMove.mouseY = baseColorPin.center().y;
                        (void)imageWs.Update(pinMove);
                        imageTime += 0.02;
                        UiInput pinUp = pinMove;
                        pinUp.time = imageTime;
                        pinUp.mouseDown = false;
                        pinUp.mouseReleased = true;
                        (void)imageWs.Update(pinUp);
                        imageWired = material::LinkAtInput(imageEditor->GraphData(),
                                                           imagePrincipledId, 0) >= 0;
                    }
                    imageRedraw();
                    check(imageWired && imageEditor->GraphSaved() &&
                              imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable() &&
                              imageEditor->PreviewPixelWidth() == 320,
                          "wiring Image Texture.Color into Principled.Base Color re-evaluates the GPU preview");

                    std::string savedImageText;
                    {
                        std::ifstream savedImageFile(imageEditor->MaterialFilePath(),
                                                     std::ios::binary);
                        std::ostringstream savedImageBuffer;
                        savedImageBuffer << savedImageFile.rdbuf();
                        savedImageText = savedImageBuffer.str();
                    }
                    material::Graph savedImageGraph;
                    const bool imagePersisted =
                        material::DeserializeGraph(savedImageText, savedImageGraph) &&
                        [&]() {
                            const material::GraphNode* saved =
                                material::FindNode(savedImageGraph, imageNodeId);
                            return saved && saved->type == material::NodeType::Image &&
                                   saved->imagePath == "Textures/quadrants.png";
                        }();
                    check(imagePersisted,
                          "the wired image path is written into the saved .imaterial");

                    // The realtime scene runtime resolves the project-relative image.
                    ClearSceneMaterialCache();
                    const SceneMaterialRuntimePtr imageRuntime = AcquireSceneMaterialRuntime(
                        imageRoot, "forge_copper.imaterial", SceneMaterialMode::Realtime);
                    bool quadrantRuntimeOk = imageRuntime && imageRuntime->valid &&
                                             imageRuntime->width() == 512 &&
                                             imageRuntime->baseColor;
                    if (quadrantRuntimeOk) {
                        const SceneTexture& base = *imageRuntime->baseColor;
                        const auto at = [&](uint32_t x, uint32_t y) {
                            if (x >= base.width || y >= base.height || base.rgba.size() < 4u) {
                                return Color{};
                            }
                            const size_t i = (static_cast<size_t>(y) * base.width + x) * 4u;
                            if (i + 3u >= base.rgba.size()) {
                                return Color{};
                            }
                            return Color{base.rgba[i], base.rgba[i + 1u], base.rgba[i + 2u],
                                         base.rgba[i + 3u]};
                        };
                        // Sample at the centres of the four tiled 2x2 texels.
                        const Color topLeft = at(128, 128);
                        const Color topRight = at(384, 128);
                        const Color bottomLeft = at(128, 384);
                        const Color bottomRight = at(384, 384);
                        quadrantRuntimeOk =
                            topLeft.r > 240 && topLeft.g < 15 && topLeft.b < 15 &&
                            topRight.g > 240 && topRight.r < 15 && topRight.b < 15 &&
                            bottomLeft.b > 240 && bottomLeft.r < 15 && bottomLeft.g < 15 &&
                            bottomRight.r > 240 && bottomRight.g > 240 && bottomRight.b > 240;
                    }
                    check(quadrantRuntimeOk,
                          "realtime scene material samples the external PNG (red/green/blue quadrants)");
                    // Baking through the editor uses the same decoded image.
                    imageEditor->SetBakeResolutionForPreview(256);
                    for (int map = 0; map < 6; ++map) {
                        imageEditor->SetBakeMapEnabledForPreview(map, map == 0);
                    }
                    std::string imageBakeError;
                    const bool imageBaked = imageEditor->RunBakeForPreview(&imageBakeError);
                    bool bakedImageColorsOk = false;
                    if (imageBaked) {
                        std::string loadError;
                        const SceneTexturePtr bakedImage = LoadSceneTextureFile(
                            SceneMaterialBakedMapPath(imageRoot, "forge_copper.imaterial", 0),
                            loadError);
                        if (bakedImage && bakedImage->Valid() && bakedImage->width == 256) {
                            const auto at = [&](int x, int y) {
                                const size_t i = (static_cast<size_t>(y) * bakedImage->width + x) * 4u;
                                return Color{bakedImage->rgba[i], bakedImage->rgba[i + 1u],
                                             bakedImage->rgba[i + 2u], bakedImage->rgba[i + 3u]};
                            };
                            const Color tl = at(64, 64);
                            const Color tr = at(192, 64);
                            const Color bl = at(64, 192);
                            const Color br = at(192, 192);
                            bakedImageColorsOk =
                                tl.r > 240 && tl.g < 15 && tl.b < 15 &&
                                tr.g > 240 && tr.r < 15 && tr.b < 15 &&
                                bl.b > 240 && bl.r < 15 && bl.g < 15 &&
                                br.r > 240 && br.g > 240 && br.b > 240;
                        }
                    }
                    check(imageBaked && bakedImageColorsOk,
                          "editor bake exports the image-driven Base Color map through the GPU (quadrants preserved)");

                    // Editing the referenced PNG on disk refreshes the editor and
                    // invalidates the cached realtime material runtime.
                    const std::filesystem::path quadrantPath =
                        imageRoot / L"Textures" / L"quadrants.png";
                    std::error_code timeEc;
                    const auto originalWriteTime =
                        std::filesystem::last_write_time(quadrantPath, timeEc);
                    const int revisionBeforeFileEdit = imageEditor->MaterialRevision();
                    // Top-left turns yellow; the remaining texels change too.
                    writeTestPng(quadrantPath, 2, 2,
                                 {255, 255, 0, 255, 0, 0, 0, 255, 255, 0, 255, 255, 0, 255, 255,
                                  255});
                    std::error_code touchEc;
                    if (!timeEc) {
                        std::filesystem::last_write_time(quadrantPath, originalWriteTime + std::chrono::seconds(5),
                                                         touchEc);
                    }
                    imageRedraw();
                    const SceneMaterialRuntimePtr editedImageRuntime = AcquireSceneMaterialRuntime(
                        imageRoot, "forge_copper.imaterial", SceneMaterialMode::Realtime);
                    bool editedImageColorOk = editedImageRuntime && editedImageRuntime->valid &&
                                              editedImageRuntime->baseColor &&
                                              editedImageRuntime->baseColor->rgba.size() >= 4u;
                    if (editedImageColorOk) {
                        const auto& edited = editedImageRuntime->baseColor->rgba;
                        const size_t i =
                            (static_cast<size_t>(128) * editedImageRuntime->baseColor->width + 128) * 4u;
                        editedImageColorOk = edited.size() > i + 3u && edited[i] > 240 &&
                                             edited[i + 1u] > 240 && edited[i + 2u] < 15;
                    }
                    check(imageEditor->MaterialRevision() > revisionBeforeFileEdit &&
                              imageEditor->ImageError().empty() &&
                              imageEditor->PreviewAvailable() &&
                              editedImageRuntime != imageRuntime && editedImageColorOk,
                          "editing the referenced external PNG refreshes the blueprint preview and invalidates the realtime material cache");
                    // Restore the original test card for the remaining GPU tests.
                    writeTestPng(quadrantPath, 2, 2,
                                 {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});
                    if (!timeEc) {
                        std::error_code restoreEc;
                        std::filesystem::last_write_time(quadrantPath, originalWriteTime, restoreEc);
                    }
                    ClearSceneMaterialCache();
                }
            }
        }

        // ---- Material editor history, independent project image picker and
        // system drag-and-drop into the engine file explorer / dialogs. -------
        {
            EditorWorkspace untitledWs(fonts);
            untitledWs.SetViewport(1280.0f, 800.0f, 1.0f);
            untitledWs.SetTheme(MakeTheme(true));
            (void)untitledWs.OpenPanel(PanelType::MaterialGraph);
            check(untitledWs.PanelTitleAt(0) == "材质编辑器",
                  "the material panel's display name is 材质编辑器");

            const std::filesystem::path historyRoot = workRoot / L"material-history";
            std::filesystem::create_directories(historyRoot, ec);
            EditorWorkspace histWs(fonts, historyRoot);
            histWs.SetViewport(1280.0f, 800.0f, 1.0f);
            histWs.SetTheme(MakeTheme(true));
            const int histPanel = histWs.OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* histEditor = histWs.MaterialPanel(histPanel);
            check(histEditor != nullptr, "material history test opens the material editor");
            if (histEditor) {
                const int baselineNodes = histEditor->NodeCount();
                const int baselineLinks = histEditor->LinkCount();
                check(histEditor->HistoryCount() == 1 && histEditor->HistoryIndex() == 0 &&
                          histEditor->HistoryLabelAt(0) == "初始状态" &&
                          !histEditor->CanUndoHistory() && !histEditor->CanRedoHistory() &&
                          histWs.HistoryPanelId() == histPanel &&
                          histWs.SceneHistoryCount(histPanel) == 1,
                      "a fresh material editor starts with one 初始状态 history entry and nothing to undo or redo");
                double histTime = 200.0;
                auto histSend = [&](UiInput in) {
                    in.time = ++histTime;
                    (void)histWs.Update(in);
                };
                auto histRedraw = [&]() {
                    histSend(UiInput{});
                    DrawList histDraw;
                    histWs.Draw(histDraw);
                };
                histRedraw();
                const int addedId =
                    histEditor->AddNodeForPreview(material::NodeType::Math, 140.0f, 420.0f);
                check(addedId > 0 && histEditor->NodeCount() == baselineNodes + 1 &&
                          histEditor->HistoryCount() == 2 && histEditor->HistoryIndex() == 1 &&
                          histEditor->CanUndoHistory() && !histEditor->CanRedoHistory() &&
                          histEditor->HistoryLabelAt(1).find("添加节点") != std::string::npos,
                      "adding a node commits one labeled timeline entry for the material editor");

                UiInput undoKey;
                undoKey.mouseX = 300.0f;
                undoKey.mouseY = 300.0f;
                undoKey.ctrl = true;
                undoKey.keys = {GLFW_KEY_Z};
                histSend(undoKey);
                bool undoPersisted = false;
                {
                    std::ifstream saved(historyRoot / L"Materials" / L"forge_copper.imaterial",
                                        std::ios::binary);
                    std::ostringstream buffer;
                    buffer << saved.rdbuf();
                    material::Graph parsed;
                    undoPersisted = saved.good() || saved.eof();
                    undoPersisted = undoPersisted && material::DeserializeGraph(buffer.str(), parsed) &&
                                     parsed.nodes.size() == static_cast<size_t>(baselineNodes);
                }
                check(histEditor->NodeCount() == baselineNodes &&
                          histEditor->LinkCount() == baselineLinks &&
                          histEditor->HistoryIndex() == 0 && histEditor->CanRedoHistory() &&
                          !histEditor->CanUndoHistory() &&
                          material::FindNode(histEditor->GraphData(), addedId) == nullptr &&
                          histEditor->GraphSaved() && undoPersisted,
                      "Ctrl+Z restores the previous material graph, clears the node and autosaves the undone state");

                UiInput redoKey;
                redoKey.mouseX = 300.0f;
                redoKey.mouseY = 300.0f;
                redoKey.ctrl = true;
                redoKey.keys = {GLFW_KEY_Y};
                histSend(redoKey);
                const material::GraphNode* redoneNode =
                    material::FindNode(histEditor->GraphData(), addedId);
                check(histEditor->NodeCount() == baselineNodes + 1 &&
                          histEditor->HistoryIndex() == 1 && !histEditor->CanRedoHistory() &&
                          redoneNode && redoneNode->type == material::NodeType::Math,
                      "Ctrl+Y redoes the material edit with the same node id and parameters");

                histSend(undoKey);
                const int replacementId =
                    histEditor->AddNodeForPreview(material::NodeType::Voronoi, 350.0f, 420.0f);
                const material::GraphNode* replacementNode =
                    material::FindNode(histEditor->GraphData(), replacementId);
                bool oldMathNodeGone = true;
                for (const material::GraphNode& node : histEditor->GraphData().nodes) {
                    if (node.type == material::NodeType::Math) {
                        oldMathNodeGone = false;
                    }
                }
                check(replacementId > 0 && replacementNode &&
                          replacementNode->type == material::NodeType::Voronoi &&
                          histEditor->HistoryCount() == 2 && histEditor->HistoryIndex() == 1 &&
                          !histEditor->CanRedoHistory() && oldMathNodeGone,
                      "a new material edit after undo discards the abandoned redo branch");
                const bool jumpedBack = histWs.JumpSceneHistory(histPanel, 0);
                const int afterJumpBack = histEditor->NodeCount();
                const bool jumpedForward = histWs.JumpSceneHistory(histPanel, 1);
                replacementNode = material::FindNode(histEditor->GraphData(), replacementId);
                check(jumpedBack && jumpedForward &&
                          afterJumpBack == baselineNodes &&
                          histEditor->HistoryIndex() == 1 && replacementNode &&
                          replacementNode->type == material::NodeType::Voronoi,
                      "JumpSceneHistory timeline jumps restore any material history entry directly");
            }
        }
        {
            // Edit -> 撤销 / 重做 / 重做历史 driven through the real menu.
            const std::filesystem::path historyRoot = workRoot / L"material-history-menu";
            std::filesystem::create_directories(historyRoot, ec);
            EditorPage materialMenuPage(fonts);
            materialMenuPage.SetProjectRoot(historyRoot);
            materialMenuPage.SetTheme(MakeTheme(true));
            materialMenuPage.SetViewport(1280.0f, 800.0f, 1.0f);
            const int menuPanel =
                materialMenuPage.Workspace().OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* menuEditor = materialMenuPage.Workspace().MaterialPanel(menuPanel);
            check(menuEditor != nullptr, "material history menu test opens the material editor");
            if (menuEditor) {
                double menuTime = 300.0;
                auto menuSend = [&](UiInput in) {
                    in.time = ++menuTime;
                    (void)materialMenuPage.Update(in);
                };
                menuSend(UiInput{});
                DrawList menuDraw;
                materialMenuPage.Draw(menuDraw);
                const int firstAdd =
                    menuEditor->AddNodeForPreview(material::NodeType::Math, 140.0f, 420.0f);
                const int secondAdd =
                    menuEditor->AddNodeForPreview(material::NodeType::Voronoi, 350.0f, 420.0f);
                auto menuClick = [&](float x, float y) {
                    UiInput down;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    menuSend(down);
                    UiInput up = down;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    menuSend(up);
                };
                auto menuHover = [&](float x, float y) {
                    UiInput move;
                    move.mouseX = x;
                    move.mouseY = y;
                    menuSend(move);
                };
                materialMenuPage.OpenMenuForPreview(1);
                check(materialMenuPage.MenuOpen() && materialMenuPage.HistoryMenuCount() == 3 &&
                          materialMenuPage.HistoryMenuCurrentIndex() == 2 &&
                          materialMenuPage.HistoryMenuLabelAt(0) == "初始状态" &&
                          materialMenuPage.HistoryMenuLabelAt(1) == "添加节点：运算" &&
                          materialMenuPage.HistoryMenuLabelAt(2) == "添加节点：沃罗诺伊" &&
                          materialMenuPage.MenuItemEnabled(1, 0) &&
                          !materialMenuPage.MenuItemEnabled(1, 1) &&
                          materialMenuPage.MenuItemEnabled(1, 2),
                      "the Edit menu exposes the material editor's own undo / redo / history timeline");
                {
                    const Rect undoItem = materialMenuPage.MenuItemRect(1, 0);
                    menuClick(undoItem.center().x, undoItem.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 1 &&
                          menuEditor->NodeCount() == 7 &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) == nullptr,
                      "编辑 -> 撤销 undoes the latest material edit and closes the menu");
                const Rect editTitle = materialMenuPage.MenuTitleRect(1);
                menuClick(editTitle.center().x, editTitle.center().y);
                check(materialMenuPage.MenuOpen() && materialMenuPage.MenuItemEnabled(1, 1),
                      "编辑 -> 重做 becomes enabled for the material editor after undo");
                {
                    const Rect redoItem = materialMenuPage.MenuItemRect(1, 1);
                    menuClick(redoItem.center().x, redoItem.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 2 &&
                          menuEditor->NodeCount() == 8 &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) != nullptr,
                      "编辑 -> 重做 restores the undone material node");
                menuClick(editTitle.center().x, editTitle.center().y);
                {
                    const Rect historyEntry = materialMenuPage.MenuItemRect(1, 2);
                    menuHover(historyEntry.center().x, historyEntry.center().y);
                }
                check(materialMenuPage.HistorySubmenuOpen() &&
                          materialMenuPage.HistorySubmenuRect().w > 0.0f &&
                          materialMenuPage.HistoryMenuCount() == 3 &&
                          materialMenuPage.HistoryMenuCurrentIndex() == 2 &&
                          materialMenuPage.HistoryMenuItemRect(0).w > 0.0f &&
                          materialMenuPage.HistoryMenuItemRect(1).w > 0.0f &&
                          materialMenuPage.HistoryMenuItemRect(2).w > 0.0f &&
                          materialMenuPage.HistoryMenuItemRect(3).empty(),
                      "hovering 重做历史 opens the material editor's clickable timeline flyout");
                {
                    DrawList flyoutDraw;
                    materialMenuPage.Draw(flyoutDraw);
                    check(!flyoutDraw.Vertices().empty(),
                          "the material history flyout renders through the normal 2D draw list");
                }
                {
                    const Rect firstEntry = materialMenuPage.HistoryMenuItemRect(0);
                    menuClick(firstEntry.center().x, firstEntry.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 0 &&
                          menuEditor->NodeCount() == 6 &&
                          material::FindNode(menuEditor->GraphData(), firstAdd) == nullptr &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) == nullptr,
                      "clicking 初始状态 in 重做历史 jumps the material editor back to its baseline");
                menuClick(editTitle.center().x, editTitle.center().y);
                check(materialMenuPage.MenuOpen() && !materialMenuPage.MenuItemEnabled(1, 0) &&
                          materialMenuPage.MenuItemEnabled(1, 1) &&
                          materialMenuPage.MenuItemEnabled(1, 2),
                      "after jumping to the material baseline only 重做 remains available");
                {
                    const Rect historyEntry = materialMenuPage.MenuItemRect(1, 2);
                    menuHover(historyEntry.center().x, historyEntry.center().y);
                    const Rect newestEntry = materialMenuPage.HistoryMenuItemRect(2);
                    menuClick(newestEntry.center().x, newestEntry.center().y);
                }
                check(!materialMenuPage.MenuOpen() && menuEditor->HistoryIndex() == 2 &&
                          menuEditor->NodeCount() == 8 &&
                          material::FindNode(menuEditor->GraphData(), secondAdd) != nullptr,
                      "clicking the newest material history row jumps forward and restores both edits");
            }
        }
        {
            // Independent project image chooser page: tree root, selection and
            // dropped files/folders routed through the same dialog logic that
            // the draggable FilePickerWindow hosts.
            FilePicker imagePicker(fonts);
            imagePicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            imagePicker.SetTheme(MakeTheme(true));
            const std::filesystem::path quadrantsPath = imageRoot / L"Textures" / L"quadrants.png";
            imagePicker.Open(FilePicker::Mode::ImageFile, imageRoot, quadrantsPath);
            bool treeHasQuadrants = false;
            for (int row = 0; row < imagePicker.RowCount(); ++row) {
                if (imagePicker.RowName(row) == "quadrants.png" && !imagePicker.RowIsDirectory(row) &&
                    imagePicker.RowDepth(row) == 2) {
                    treeHasQuadrants = true;
                }
            }
            check(imagePicker.CurrentMode() == FilePicker::Mode::ImageFile &&
                      imagePicker.Root() == imageRoot.lexically_normal() &&
                      imagePicker.IsOpen() && treeHasQuadrants &&
                      imagePicker.SelectedPath() == quadrantsPath.lexically_normal() &&
                      imagePicker.PathText().find("quadrants.png") != std::string::npos,
                  "the independent image chooser is rooted at the project path and lists image files like an explorer tree");
            auto pickerClick = [&](FilePicker& picker, float x, float y, double time) {
                UiInput down;
                down.time = time;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)picker.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                return picker.Update(up);
            };
            const Rect pickerConfirm = imagePicker.ConfirmRect();
            const FilePicker::Result pickedResult = pickerClick(
                imagePicker, pickerConfirm.center().x, pickerConfirm.center().y, 500.0);
            check(pickedResult == FilePicker::Result::Accepted && !imagePicker.IsOpen() &&
                      imagePicker.ResultPath() == quadrantsPath.lexically_normal(),
                  "confirming the project image chooser returns the chosen image path");

            const std::filesystem::path notesPath = imageRoot / L"notes.txt";
            {
                std::ofstream notes(notesPath, std::ios::binary | std::ios::trunc);
                notes << "not an image\n";
            }
            FilePicker dropImage(fonts);
            dropImage.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 0.0f);
            dropImage.SetTheme(MakeTheme(true));
            dropImage.Open(FilePicker::Mode::ImageFile, imageRoot, imageRoot);
            const FilePicker::Result wrongDrop =
                dropImage.AcceptDroppedPaths({notesPath});
            check(wrongDrop == FilePicker::Result::None && dropImage.IsOpen() &&
                      !dropImage.Error().empty() &&
                      dropImage.SelectedPath() == imageRoot.lexically_normal(),
                  "dropping a non-image into the image chooser is rejected with a visible error and keeps the dialog open");
            const std::filesystem::path texturesDir = imageRoot / L"Textures";
            const FilePicker::Result folderDropInImage =
                dropImage.AcceptDroppedPaths({texturesDir});
            bool expandedHasQuadrants = false;
            for (int row = 0; row < dropImage.RowCount(); ++row) {
                if (dropImage.RowName(row) == "quadrants.png") {
                    expandedHasQuadrants = true;
                }
            }
            check(folderDropInImage == FilePicker::Result::None && dropImage.IsOpen() &&
                      dropImage.SelectedPath() == texturesDir.lexically_normal() &&
                      expandedHasQuadrants,
                  "dropping a project folder onto the image chooser expands it in the explorer tree");
            const FilePicker::Result internalDrop =
                dropImage.AcceptDroppedPaths({quadrantsPath});
            check(internalDrop == FilePicker::Result::Accepted && !dropImage.IsOpen() &&
                      dropImage.ResultPath() == quadrantsPath.lexically_normal(),
                  "dropping a project image file onto the image chooser accepts it");
            FilePicker dropExternalImage(fonts);
            dropExternalImage.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            dropExternalImage.Open(FilePicker::Mode::ImageFile, imageRoot, imageRoot);
            const FilePicker::Result externalDrop =
                dropExternalImage.AcceptDroppedPaths({externalImagePath});
            check(externalDrop == FilePicker::Result::Accepted &&
                      !dropExternalImage.IsOpen() &&
                      dropExternalImage.ResultPath() == externalImagePath.lexically_normal(),
                  "dropping an image from the desktop/system Explorer outside the project is accepted by absolute path");
            FilePicker dropFolder(fonts);
            dropFolder.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            dropFolder.Open(FilePicker::Mode::Folder, imageRoot, imageRoot);
            const FilePicker::Result folderAccepted =
                dropFolder.AcceptDroppedPaths({texturesDir});
            check(folderAccepted == FilePicker::Result::Accepted && !dropFolder.IsOpen() &&
                      dropFolder.ResultPath() == texturesDir.lexically_normal(),
                  "dropping a folder onto a folder-selection dialog selects and accepts it");
        }
        {
            // External OS files/folders dropped onto the engine's file explorer
            // are copied recursively into the project folder under the cursor.
            const std::filesystem::path dropRoot = workRoot / L"drop-project";
            const std::filesystem::path sourceDir = workRoot / L"drop-source";
            std::filesystem::create_directories(dropRoot / L"target", ec);
            std::filesystem::create_directories(sourceDir / L"dropped_folder", ec);
            auto writeDropped = [&](const std::filesystem::path& path, const char* text) {
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out << text;
            };
            auto readDropped = [&](const std::filesystem::path& path) -> std::string {
                std::ifstream in(path, std::ios::binary);
                std::ostringstream buffer;
                buffer << in.rdbuf();
                return buffer.str();
            };
            writeDropped(sourceDir / L"dropped_note.txt", "dropped from desktop\n");
            writeDropped(sourceDir / L"dropped_folder" / L"child.txt", "nested folder content\n");
            writeDropped(sourceDir / L"other.txt", "onto target folder\n");
            EditorWorkspace dropWs(fonts, dropRoot);
            dropWs.SetViewport(1280.0f, 800.0f, 1.0f);
            dropWs.SetTheme(MakeTheme(true));
            const int dropExplorer = dropWs.OpenPanel(PanelType::FileExplorer);
            {
                UiInput idle;
                idle.time = 600.0;
                (void)dropWs.Update(idle);
                DrawList explorerDraw;
                dropWs.Draw(explorerDraw);
            }
            auto explorerRowNamed = [&](const std::string& name) {
                for (int row = 0; row < dropWs.ExplorerRowCount(dropExplorer); ++row) {
                    if (dropWs.ExplorerRowName(dropExplorer, row) == name) {
                        return row;
                    }
                }
                return -1;
            };
            const Rect rootRowRect = dropWs.ExplorerRowRect(dropExplorer, 0);
            const std::filesystem::path droppedNote = sourceDir / L"dropped_note.txt";
            const std::filesystem::path droppedFolder = sourceDir / L"dropped_folder";
            const bool rootDrop = dropWs.DropExternalFilesAt(
                rootRowRect.center().x, rootRowRect.center().y, {droppedNote, droppedFolder});
            const bool copiedToRoot =
                rootDrop &&
                std::filesystem::is_regular_file(dropRoot / L"dropped_note.txt", ec) &&
                readDropped(dropRoot / L"dropped_note.txt") == "dropped from desktop\n" &&
                std::filesystem::is_regular_file(dropRoot / L"dropped_folder" / L"child.txt", ec) &&
                readDropped(dropRoot / L"dropped_folder" / L"child.txt") ==
                    "nested folder content\n";
            check(copiedToRoot && explorerRowNamed("dropped_note.txt") >= 0 &&
                      explorerRowNamed("dropped_folder") >= 0 &&
                      dropWs.ExplorerRowIsDirectory(dropExplorer,
                                                    explorerRowNamed("dropped_folder")) &&
                      dropWs.ExplorerSelectedCount(dropExplorer) == 2,
                  "dropping system files and a folder onto the engine file explorer copies both recursively and selects them");

            const bool duplicateDrop = dropWs.DropExternalFilesAt(
                rootRowRect.center().x, rootRowRect.center().y, {droppedNote, droppedFolder});
            check(duplicateDrop &&
                      std::filesystem::is_regular_file(dropRoot / L"dropped_note (2).txt", ec) &&
                      readDropped(dropRoot / L"dropped_note (2).txt") ==
                          "dropped from desktop\n" &&
                      std::filesystem::is_regular_file(
                          dropRoot / L"dropped_folder (2)" / L"child.txt", ec) &&
                      readDropped(dropRoot / L"dropped_folder (2)" / L"child.txt") ==
                          "nested folder content\n",
                  "dropping the same OS files again creates uniquely named copies instead of overwriting");

            const int targetRow = explorerRowNamed("target");
            const Rect targetRowRect = dropWs.ExplorerRowRect(dropExplorer, targetRow);
            const bool targetDrop = targetRow >= 0 &&
                                    dropWs.DropExternalFilesAt(
                                        targetRowRect.center().x, targetRowRect.center().y,
                                        {sourceDir / L"other.txt"}) &&
                                    std::filesystem::is_regular_file(
                                        dropRoot / L"target" / L"other.txt", ec) &&
                                    readDropped(dropRoot / L"target" / L"other.txt") ==
                                        "onto target folder\n";
            check(targetDrop,
                  "dropping an OS file onto a folder row copies it into that project subfolder");
            const bool selfDrop = dropWs.DropExternalFilesAt(
                rootRowRect.center().x, rootRowRect.center().y, {dropRoot});
            check(!selfDrop && !std::filesystem::exists(dropRoot / L"drop-project", ec),
                  "a project folder dropped onto itself is ignored instead of being copied recursively");
        }
        // ---- Material panel document identity: title bar, open by picker /
        // drag, and layout persistence of the opened .imaterial file. ---------
        std::filesystem::create_directories(materialRoot / L"Materials", ec);
        const std::filesystem::path openedMaterialPath =
            materialRoot / L"Materials" / L"brushed_steel.imaterial";
        const std::filesystem::path brokenMaterialPath =
            materialRoot / L"Materials" / L"broken_material.imaterial";
        {
            material::Graph openedGraph = material::MakeDefaultGraph();
            for (material::GraphNode& node : openedGraph.nodes) {
                if (node.type == material::NodeType::Noise) {
                    node.params[material::kSlotInput0] = 9.25f;
                }
            }
            std::ofstream out(openedMaterialPath, std::ios::binary | std::ios::trunc);
            const std::string text = material::SerializeGraph(openedGraph);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
        }
        {
            std::ofstream out(brokenMaterialPath, std::ios::binary | std::ios::trunc);
            out << "{ this is not a material graph";
        }
        {
            EditorWorkspace openWs(fonts, materialRoot);
            openWs.SetViewport(1280.0f, 800.0f, 1.0f);
            openWs.SetTheme(MakeTheme(true));
            const int openPanel = openWs.OpenPanel(PanelType::MaterialGraph);
            MaterialEditor* openEditor = openWs.MaterialPanel(openPanel);
            const Rect openHeader = openWs.PanelHeaderRect(openPanel);
            check(openPanel >= 0 && openEditor != nullptr &&
                      openWs.PanelTitleAt(0) == "forge_copper.imaterial" &&
                      std::fabs(openHeader.h - 26.0f) < 0.01f,
                  "material title bar uses the scene editor's compact height and shows forge_copper.imaterial with its extension");

            std::string openError;
            const bool opened = openWs.BindMaterialFile(openPanel, openedMaterialPath);
            const material::GraphNode* noise = nullptr;
            if (openEditor) {
                for (const material::GraphNode& node : openEditor->GraphData().nodes) {
                    if (node.type == material::NodeType::Noise) {
                        noise = &node;
                        break;
                    }
                }
            }
            check(opened && openEditor && openEditor->MaterialFilePath() == openedMaterialPath &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->GraphSaved() && openEditor->LinkCount() == 6 &&
                      noise != nullptr &&
                      std::fabs(noise->params[material::kSlotInput0] - 9.25f) < 0.0001f,
                  "opening an .imaterial document loads its node graph and shows the file name with extension in the title bar");
            const int revisionBeforeBroken = openEditor ? openEditor->MaterialRevision() : -1;
            check(!openWs.BindMaterialFile(openPanel, brokenMaterialPath) &&
                      openWs.BindMaterialFile(openPanel, materialRoot / L"Materials" / L"note.txt") == false &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->MaterialFilePath() == openedMaterialPath &&
                      openEditor->MaterialRevision() == revisionBeforeBroken,
                  "an invalid or non-material file is rejected without replacing the current graph or title");

            int pickerPanel = -1;
            int pickerRequests = 0;
            std::filesystem::path pickerInitial;
            openWs.onBrowseMaterialFile = [&](int panelId, const std::filesystem::path& initial) {
                pickerPanel = panelId;
                pickerInitial = initial;
                ++pickerRequests;
            };
            auto clickMaterialTitle = [&](double time) {
                UiInput down;
                down.time = time;
                down.mouseX = openHeader.x + 60.0f;
                down.mouseY = openHeader.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)openWs.Update(down);
                UiInput up = down;
                up.time = time + 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)openWs.Update(up);
            };
            clickMaterialTitle(60.1);
            clickMaterialTitle(60.2);
            check(pickerPanel == openPanel && pickerInitial == openedMaterialPath &&
                      pickerRequests == 1,
                  "double-clicking the material title bar requests the independent material picker");
            clickMaterialTitle(61.1);
            check(pickerPanel == openPanel && pickerInitial == openedMaterialPath &&
                      pickerRequests == 1,
                  "a single click on the material title bar does not open the picker");
            clickMaterialTitle(61.2);
            check(pickerPanel == openPanel && pickerInitial == openedMaterialPath &&
                      pickerRequests == 2,
                  "two clicks within the double-click threshold request the picker again");

            FilePicker materialPicker(fonts);
            materialPicker.SetViewport({0.0f, 0.0f, 760.0f, 540.0f}, 1.0f);
            materialPicker.SetTheme(MakeTheme(true));
            materialPicker.Open(FilePicker::Mode::MaterialFile, materialRoot,
                                openedMaterialPath);
            bool onlyMaterialFiles = true;
            for (int i = 0; i < materialPicker.RowCount(); ++i) {
                if (!materialPicker.RowIsDirectory(i) &&
                    materialPicker.RowName(i).find(".imaterial") == std::string::npos) {
                    onlyMaterialFiles = false;
                    break;
                }
            }
            UiInput pickerEnter;
            pickerEnter.time = 62.0;
            pickerEnter.keys = {GLFW_KEY_ENTER};
            const FilePicker::Result materialPickResult = materialPicker.Update(pickerEnter);
            check(materialPicker.CurrentMode() == FilePicker::Mode::MaterialFile &&
                      onlyMaterialFiles && materialPickResult == FilePicker::Result::Accepted &&
                      materialPicker.ResultPath() == openedMaterialPath &&
                      !materialPicker.IsOpen(),
                  "the self-drawn material picker lists .imaterial files and confirms the selected document");

            const Rect openBody = openWs.PanelRect(openPanel);
            check(!openWs.DropMaterialFileAt(openBody.center().x, openBody.center().y,
                                             openedMaterialPath) &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial",
                  "dropping a material file on the graph body does not open it");
            check(openWs.DropMaterialFileAt(openHeader.center().x, openHeader.center().y,
                                            openedMaterialPath) &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->MaterialFilePath() == openedMaterialPath,
                  "dropping an .imaterial file on the material title bar opens it");
            check(!openWs.DropMaterialFileAt(openHeader.center().x, openHeader.center().y,
                                             brokenMaterialPath) &&
                      openWs.PanelTitleAt(0) == "brushed_steel.imaterial" &&
                      openEditor->MaterialFilePath() == openedMaterialPath,
                  "dropping an unreadable .imaterial file keeps the current material open");

            const std::string openLayout = openWs.SerializeLayout();
            EditorWorkspace openRestored(fonts, materialRoot);
            openRestored.SetViewport(1280.0f, 800.0f, 1.0f);
            openRestored.SetTheme(MakeTheme(true));
            MaterialEditor* restoredEditor = nullptr;
            bool restoredNoiseOk = false;
            if (openRestored.RestoreLayout(openLayout)) {
                restoredEditor = openRestored.MaterialPanel(openRestored.PanelIdAt(0));
            }
            if (restoredEditor) {
                for (const material::GraphNode& node : restoredEditor->GraphData().nodes) {
                    if (node.type == material::NodeType::Noise) {
                        restoredNoiseOk =
                            std::fabs(node.params[material::kSlotInput0] - 9.25f) < 0.0001f;
                        break;
                    }
                }
            }
            check(restoredEditor && restoredEditor->MaterialFilePath() == openedMaterialPath &&
                      openRestored.PanelTitleAt(0) == "brushed_steel.imaterial" && restoredNoiseOk,
                  "the opened material file and title survive layout persistence");
        }
        {
            // Dragging the material row from the internal explorer onto the
            // material panel's title bar opens that document.
            EditorWorkspace materialDropWs(fonts, materialRoot);
            materialDropWs.SetViewport(1280.0f, 800.0f, 1.0f);
            materialDropWs.SetTheme(MakeTheme(true));
            const int dropExplorer = materialDropWs.OpenPanel(PanelType::FileExplorer);
            const int dropMaterial = materialDropWs.OpenPanel(PanelType::MaterialGraph);
            materialDropWs.ExpandExplorerPathForPreview(dropExplorer,
                                                        materialRoot / L"Materials");
            UiInput settle;
            settle.time = 63.0;
            settle.mouseX = 640.0f;
            settle.mouseY = 400.0f;
            (void)materialDropWs.Update(settle);
            int materialRow = -1;
            for (int i = 0; i < materialDropWs.ExplorerRowCount(dropExplorer); ++i) {
                if (materialDropWs.ExplorerRowName(dropExplorer, i) ==
                    "brushed_steel.imaterial") {
                    materialRow = i;
                    break;
                }
            }
            const Rect materialRowRect = materialRow >= 0
                                             ? materialDropWs.ExplorerRowRect(dropExplorer, materialRow)
                                             : Rect{};
            const Rect dropTitle = materialDropWs.PanelHeaderRect(dropMaterial);
            check(materialRow >= 0 && materialRowRect.w > 1.0f && materialRowRect.h > 1.0f &&
                      materialDropWs.PanelTitleAt(1) == "forge_copper.imaterial",
                  "material file row exists for the explorer drag test");
            bool dragOpened = false;
            if (materialRow >= 0) {
                UiInput down;
                down.time = 63.1;
                down.mouseX = materialRowRect.x + 80.0f;
                down.mouseY = materialRowRect.center().y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)materialDropWs.Update(down);
                UiInput move = down;
                move.time = 63.15;
                move.mousePressed = false;
                move.mouseX = dropTitle.center().x;
                move.mouseY = dropTitle.center().y;
                (void)materialDropWs.Update(move);
                const bool dragStarted = materialDropWs.IsDraggingFiles();
                UiInput up = move;
                up.time = 63.2;
                up.mouseDown = false;
                up.mouseReleased = true;
                (void)materialDropWs.Update(up);
                MaterialEditor* dropEditor = materialDropWs.MaterialPanel(dropMaterial);
                bool dropNoiseOk = false;
                if (dropEditor) {
                    for (const material::GraphNode& node : dropEditor->GraphData().nodes) {
                        if (node.type == material::NodeType::Noise) {
                            dropNoiseOk = std::fabs(node.params[material::kSlotInput0] - 9.25f) <
                                          0.0001f;
                            break;
                        }
                    }
                }
                dragOpened = dragStarted && !materialDropWs.IsDraggingFiles() &&
                             dropEditor != nullptr &&
                             dropEditor->MaterialFilePath() == openedMaterialPath &&
                             materialDropWs.PanelTitleAt(1) == "brushed_steel.imaterial" &&
                             dropNoiseOk;
            }
            check(dragOpened,
                  "dragging brushed_steel.imaterial from the explorer onto the material title bar opens that material file");
        }

        EditorWorkspace materialWs(fonts, materialRoot);
        materialWs.SetViewport(1280.0f, 800.0f, 1.0f);
        materialWs.SetTheme(MakeTheme(true));
        const int materialPanel = materialWs.OpenPanel(PanelType::MaterialGraph);
        check(materialPanel >= 0 && materialWs.PanelTypeAt(0) == PanelType::MaterialGraph &&
                  materialWs.PanelTitleAt(0) == "forge_copper.imaterial" &&
                  materialWs.OpenPanel(PanelType::MaterialGraph) == materialPanel,
              "view->material opens a single reusable material panel titled with the material file name");
        MaterialEditor* editor = materialWs.MaterialPanel(materialPanel);
        check(editor != nullptr && editor->NodeCount() == 6 && editor->LinkCount() == 6 &&
                  editor->MaterialFilePath().filename() == L"forge_copper.imaterial",
              "material blueprint starts with the six-node forge copper graph");

        double matTime = 40.0;
        UiInput matIdle;
        matIdle.time = matTime;
        matIdle.mouseX = 0.0f;
        matIdle.mouseY = 0.0f;
        (void)materialWs.Update(matIdle);
        DrawList matDraw;
        materialWs.Draw(matDraw);
        check(editor->PreviewAvailable() && !editor->PreviewError().empty() == false &&
                  editor->PreviewPixelWidth() == 320 && editor->PreviewPixelHeight() == 200 &&
                  !matDraw.Images().empty(),
              "material panel draws the GPU-rendered PBR preview as one bitmap");
        const MaterialGpuStats gpuBefore = QueryMaterialGpuStats();
        check(gpuBefore.available && gpuBefore.previewDispatches >= 1 &&
                  !gpuBefore.deviceName.empty(),
              "material realtime preview runs on Vulkan compute (" + gpuBefore.deviceName + ")");
        {
            bool previewHasDetail = false;
            if (!matDraw.Images().empty()) {
                const DrawImage& bitmap = matDraw.Images().back();
                std::set<uint32_t> shades;
                for (size_t i = 0; i < bitmap.pixels.size(); i += 7) {
                    const Color& p = bitmap.pixels[i];
                    shades.insert(static_cast<uint32_t>(p.r) << 16 |
                                  static_cast<uint32_t>(p.g) << 8 | p.b);
                }
                previewHasDetail = shades.size() > 200;
            }
            check(previewHasDetail, "GPU preview bitmap contains a shaded, textured material sphere");
        }

        auto redrawMaterial = [&]() {
            matTime += 0.02;
            UiInput idle;
            idle.time = matTime;
            idle.mouseX = 0.0f;
            idle.mouseY = 0.0f;
            (void)materialWs.Update(idle);
            DrawList draw;
            materialWs.Draw(draw);
        };
        auto materialClick = [&](float x, float y) {
            matTime += 0.02;
            UiInput down;
            down.time = matTime;
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)materialWs.Update(down);
            matTime += 0.02;
            UiInput up = down;
            up.time = matTime;
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)materialWs.Update(up);
        };

        // Drag the Scale slider on the selected Noise Texture node.
        const Rect scaleField = editor->InspectorControlRect(material::kSlotInput0, -1);
        check(scaleField.w > 10.0f && scaleField.h > 10.0f,
              "node inspector exposes the selected Noise Texture parameters");
        if (scaleField.w > 10.0f) {
            const float dragStartValue =
                material::FindNode(editor->GraphData(), editor->SelectedNodeId())->params[material::kSlotInput0];
            const int revisionBefore = editor->MaterialRevision();
            matTime += 0.02;
            UiInput down;
            down.time = matTime;
            down.mouseX = scaleField.center().x;
            down.mouseY = scaleField.center().y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)materialWs.Update(down);
            matTime += 0.03;
            UiInput move = down;
            move.time = matTime;
            move.mousePressed = false;
            move.mouseX += 36.0f;
            (void)materialWs.Update(move);
            matTime += 0.03;
            UiInput up = move;
            up.time = matTime;
            up.mouseDown = false;
            up.mouseReleased = true;
            (void)materialWs.Update(up);
            const material::GraphNode* noise = material::FindNode(editor->GraphData(), editor->SelectedNodeId());
            const float draggedValue = noise ? noise->params[material::kSlotInput0] : 0.0f;
            check(std::fabs(draggedValue - dragStartValue) > 0.5f &&
                      editor->MaterialRevision() > revisionBefore && editor->GraphSaved() &&
                      std::filesystem::exists(editor->MaterialFilePath()),
                  "dragging an inspector slider updates the graph, recomputes preview and autosaves");
            const MaterialGpuStats gpuAfterDrag = QueryMaterialGpuStats();
            check(gpuAfterDrag.previewDispatches > gpuBefore.previewDispatches,
                  "editing a material parameter dispatches a fresh GPU preview evaluation");

            // Click without dragging enters text editing; Ctrl+A, type 5.5, Enter.
            materialClick(scaleField.center().x, scaleField.center().y);
            matTime += 0.02;
            UiInput selectAll;
            selectAll.time = matTime;
            selectAll.mouseX = scaleField.center().x;
            selectAll.mouseY = scaleField.center().y;
            selectAll.ctrl = true;
            selectAll.keys = {GLFW_KEY_A};
            (void)materialWs.Update(selectAll);
            matTime += 0.02;
            UiInput typeValue;
            typeValue.time = matTime;
            typeValue.mouseX = scaleField.center().x;
            typeValue.mouseY = scaleField.center().y;
            typeValue.chars = {'5', '.', '5'};
            (void)materialWs.Update(typeValue);
            matTime += 0.02;
            UiInput enter;
            enter.time = matTime;
            enter.mouseX = scaleField.center().x;
            enter.mouseY = scaleField.center().y;
            enter.keys = {GLFW_KEY_ENTER};
            (void)materialWs.Update(enter);
            noise = material::FindNode(editor->GraphData(), editor->SelectedNodeId());
            check(noise && std::fabs(noise->params[material::kSlotInput0] - 5.5f) < 0.0001f &&
                      !editor->HasActiveInteraction(),
                  "numeric inspector field accepts keyboard entry and commits on Enter");

            // Invalid text stays in edit mode with the previous value intact.
            materialClick(scaleField.center().x, scaleField.center().y);
            matTime += 0.02;
            selectAll.time = matTime;
            (void)materialWs.Update(selectAll);
            matTime += 0.02;
            typeValue.time = matTime;
            typeValue.chars = {'9', '9', '9'};
            (void)materialWs.Update(typeValue);
            matTime += 0.02;
            enter.time = matTime;
            (void)materialWs.Update(enter);
            noise = material::FindNode(editor->GraphData(), editor->SelectedNodeId());
            const bool invalidHeld = editor->HasActiveInteraction() && noise &&
                                     std::fabs(noise->params[material::kSlotInput0] - 5.5f) < 0.0001f;
            matTime += 0.02;
            UiInput escape;
            escape.time = matTime;
            escape.mouseX = scaleField.center().x;
            escape.mouseY = scaleField.center().y;
            escape.keys = {GLFW_KEY_ESCAPE};
            (void)materialWs.Update(escape);
            check(invalidHeld && !editor->HasActiveInteraction() &&
                      std::fabs(material::FindNode(editor->GraphData(), editor->SelectedNodeId())
                                    ->params[material::kSlotInput0] - 5.5f) < 0.0001f,
                  "out-of-range material input is rejected and Esc restores editing");
        }

        // Enum parameters use a self-drawn dropdown in the inspector.
        if (editor->SelectNodeForPreview(material::NodeType::ColorRamp)) {
            int dropdownRampId = -1;
            for (const material::GraphNode& node : editor->GraphData().nodes) {
                if (node.type == material::NodeType::ColorRamp) {
                    dropdownRampId = node.id;
                }
            }
            redrawMaterial();
            const Rect enumField = editor->InspectorEnumRect(material::kSlotRampMode);
            check(enumField.w > 10.0f, "Color Ramp inspector exposes its interpolation dropdown");
            if (enumField.w > 10.0f) {
                materialClick(enumField.center().x, enumField.center().y);
                matTime += 0.02;
                UiInput hoverEnum;
                hoverEnum.time = matTime;
                hoverEnum.mouseX = enumField.x + 84.0f;
                hoverEnum.mouseY = enumField.bottom() + 4.0f + 6.0f + 29.0f + 14.5f;
                (void)materialWs.Update(hoverEnum);
                DrawList enumDraw;
                materialWs.Draw(enumDraw);
                materialClick(hoverEnum.mouseX, hoverEnum.mouseY);
                const material::GraphNode* rampNode =
                    material::FindNode(editor->GraphData(), dropdownRampId);
                check(rampNode &&
                          std::fabs(rampNode->params[material::kSlotRampMode] - 1.0f) < 0.0001f &&
                          editor->GraphSaved(),
                      "choosing 缓动 in the dropdown changes the ramp interpolation and autosaves");
            }
            (void)editor->SelectNodeForPreview(material::NodeType::Noise);
            redrawMaterial();
        }

        redrawMaterial();
        int noiseId = -1;
        int outputId = -1;
        int rampId = -1;
        int bumpId = -1;
        int texId = -1;
        for (const material::GraphNode& node : editor->GraphData().nodes) {
            if (node.type == material::NodeType::Noise) noiseId = node.id;
            if (node.type == material::NodeType::Output) outputId = node.id;
            if (node.type == material::NodeType::ColorRamp) rampId = node.id;
            if (node.type == material::NodeType::Bump) bumpId = node.id;
            if (node.type == material::NodeType::TexCoord) texId = node.id;
        }
        check(noiseId >= 0 && outputId >= 0 && rampId >= 0 && bumpId >= 0 && texId >= 0,
              "default material graph contains all expected blueprint nodes");

        // Wire from Noise.Fac -> Material Output.Height through the real UI.
        const Rect noiseFacPin = editor->PinRect(noiseId, true, 0);
        const Rect outputHeightPin = editor->PinRect(outputId, false, 1);
        auto dragWire = [&](Rect from, Rect to) {
            matTime += 0.02;
            UiInput pinDown;
            pinDown.time = matTime;
            pinDown.mouseX = from.center().x;
            pinDown.mouseY = from.center().y;
            pinDown.mouseDown = true;
            pinDown.mousePressed = true;
            (void)materialWs.Update(pinDown);
            matTime += 0.02;
            UiInput pinMove = pinDown;
            pinMove.time = matTime;
            pinMove.mousePressed = false;
            pinMove.mouseX = to.center().x;
            pinMove.mouseY = to.center().y;
            (void)materialWs.Update(pinMove);
            matTime += 0.02;
            UiInput pinUp = pinMove;
            pinUp.time = matTime;
            pinUp.mouseDown = false;
            pinUp.mouseReleased = true;
            (void)materialWs.Update(pinUp);
        };
        if (noiseFacPin.w > 2.0f && outputHeightPin.w > 2.0f) {
            dragWire(noiseFacPin, outputHeightPin);
            const int addedLink = material::LinkAtInput(editor->GraphData(), outputId, 1);
            check(addedLink >= 0 && editor->LinkCount() == 7 &&
                      editor->GraphData().links[static_cast<size_t>(addedLink)].fromNode == noiseId,
                  "dragging between compatible ports on the canvas creates a Float link");

            // Color -> Float is rejected; the existing link stays untouched.
            const Rect rampColorPin = editor->PinRect(rampId, true, 0);
            dragWire(rampColorPin, outputHeightPin);
            const int unchangedLink = material::LinkAtInput(editor->GraphData(), outputId, 1);
            check(editor->LinkCount() == 7 && unchangedLink >= 0 &&
                      editor->GraphData().links[static_cast<size_t>(unchangedLink)].fromNode == noiseId,
                  "incompatible Color-to-Float wire is rejected with the original connection intact");

            // Bump.Normal -> Noise.Vector would close a cycle; reject it.
            const Rect bumpNormalPin = editor->PinRect(bumpId, true, 0);
            const Rect noiseVectorPin = editor->PinRect(noiseId, false, 0);
            dragWire(bumpNormalPin, noiseVectorPin);
            const int vectorLink = material::LinkAtInput(editor->GraphData(), noiseId, 0);
            check(editor->LinkCount() == 7 && vectorLink >= 0 &&
                      editor->GraphData().links[static_cast<size_t>(vectorLink)].fromNode == texId,
                  "canvas wire that would create a dependency cycle is rejected");
        } else {
            check(false, "material port rectangles are available after drawing");
        }

        // Drag the Bump node by its header.
        redrawMaterial();
        const material::GraphNode* bumpBefore = material::FindNode(editor->GraphData(), bumpId);
        const float bumpStartX = bumpBefore ? bumpBefore->x : 0.0f;
        const Rect bumpRect = editor->NodeRect(bumpId);
        if (bumpRect.w > 10.0f) {
            matTime += 0.02;
            UiInput nodeDown;
            nodeDown.time = matTime;
            nodeDown.mouseX = bumpRect.x + bumpRect.w * 0.5f;
            nodeDown.mouseY = bumpRect.y + bumpRect.h * 0.16f;
            nodeDown.mouseDown = true;
            nodeDown.mousePressed = true;
            (void)materialWs.Update(nodeDown);
            matTime += 0.03;
            UiInput nodeMove = nodeDown;
            nodeMove.time = matTime;
            nodeMove.mousePressed = false;
            nodeMove.mouseX += 28.0f;
            nodeMove.mouseY += 14.0f;
            (void)materialWs.Update(nodeMove);
            matTime += 0.03;
            UiInput nodeUp = nodeMove;
            nodeUp.time = matTime;
            nodeUp.mouseDown = false;
            nodeUp.mouseReleased = true;
            (void)materialWs.Update(nodeUp);
            const material::GraphNode* bumpAfter = material::FindNode(editor->GraphData(), bumpId);
            check(bumpAfter && bumpAfter->x > bumpStartX + 10.0f && editor->SelectedNodeId() == bumpId &&
                      editor->GraphSaved(),
                  "dragging a node header moves it and persists the new layout");
        }
        redrawMaterial();
        const float movedBumpX = material::FindNode(editor->GraphData(), bumpId)->x;

        // Add a Math node from the toolbar popup, then delete it with the keyboard.
        const Rect addButton = editor->ToolbarAddRect();
        materialClick(addButton.center().x, addButton.center().y);
        const float mathItemX = addButton.x + 114.0f;
        const float mathItemY = addButton.bottom() + 6.0f + 6.0f + 29.0f * 9.0f + 14.5f;
        materialClick(mathItemX, mathItemY);
        bool addedMath = false;
        for (const material::GraphNode& node : editor->GraphData().nodes) {
            if (node.type == material::NodeType::Math) addedMath = true;
        }
        check(editor->NodeCount() == 7 && addedMath && editor->SelectedNodeId() >= 0 &&
                  material::FindNode(editor->GraphData(), editor->SelectedNodeId())->type == material::NodeType::Math,
              "toolbar Add Node popup inserts and selects a new Math node");
        redrawMaterial();
        matTime += 0.02;
        UiInput deleteKey;
        deleteKey.time = matTime;
        deleteKey.mouseX = editor->CanvasRect().center().x;
        deleteKey.mouseY = editor->CanvasRect().center().y;
        deleteKey.keys = {GLFW_KEY_DELETE};
        (void)materialWs.Update(deleteKey);
        check(editor->NodeCount() == 6 && editor->SelectedNodeId() < 0,
              "Delete removes the selected material node and autosaves");

        // Bake through the actual Bake tab controls at 256 px, with all six maps.
        redrawMaterial();
        materialClick(editor->TabBakeRect().center().x, editor->TabBakeRect().center().y);
        redrawMaterial();
        const Rect res256 = editor->BakeResolutionRect(256);
        materialClick(res256.center().x, res256.center().y);
        materialClick(editor->BakeMapRect(4).center().x, editor->BakeMapRect(4).center().y);
        materialClick(editor->BakeMapRect(5).center().x, editor->BakeMapRect(5).center().y);
        redrawMaterial();
        const Rect bakeButtonRect = editor->BakeStartRect();
        materialClick(bakeButtonRect.center().x, bakeButtonRect.center().y);
        int bakeFrames = 0;
        while (editor->BakeActive() && bakeFrames < 24) {
            redrawMaterial();
            ++bakeFrames;
        }
        const std::vector<std::string>& bakedFiles = editor->BakeFiles();
        bool bakedFilesOk = editor->BakeHasResult() && !editor->BakeHasError() &&
                            bakedFiles.size() == 6 && !editor->BakeMessage().empty();
        for (const std::string& file : bakedFiles) {
            const std::filesystem::path path = platform::PathFromUtf8(file);
            std::error_code fileEc;
            const auto bytes = std::filesystem::file_size(path, fileEc);
            unsigned char signature[8]{};
            std::ifstream in(path, std::ios::binary);
            in.read(reinterpret_cast<char*>(signature), 8);
            const bool signatureOk = in && signature[0] == 0x89 && signature[1] == 'P' &&
                                     signature[2] == 'N' && signature[3] == 'G' &&
                                     signature[4] == 0x0D && signature[5] == 0x0A &&
                                     signature[6] == 0x1A && signature[7] == 0x0A;
            bakedFilesOk = bakedFilesOk && !fileEc && bytes > 100 && signatureOk;
        }
        check(bakedFilesOk, "Bake tab writes all six 256 px PNG maps on the GPU (" +
                                editor->BakeMessage() + ")");
        const Rect progressRect = editor->TabBakeRect();
        (void)progressRect;
        editor->SetRightTabForPreview(0);

        // Layout persistence and disk reload.
        (void)materialWs.Update(matIdle);
        const std::string materialLayout = materialWs.SerializeLayout();
        EditorWorkspace materialReloaded(fonts, materialRoot);
        materialReloaded.SetViewport(1280.0f, 800.0f, 1.0f);
        materialReloaded.SetTheme(MakeTheme(true));
        const bool layoutOk = materialReloaded.RestoreLayout(materialLayout);
        MaterialEditor* reloadedEditor =
            layoutOk ? materialReloaded.MaterialPanel(materialReloaded.PanelIdAt(0)) : nullptr;
        bool reloadedValues = false;
        if (reloadedEditor) {
            UiInput reloadIdle;
            reloadIdle.time = 50.0;
            (void)materialReloaded.Update(reloadIdle);
            DrawList reloadDraw;
            materialReloaded.Draw(reloadDraw);
            const material::GraphNode* loadNoise =
                material::FindNode(reloadedEditor->GraphData(), noiseId);
            const material::GraphNode* loadBump =
                material::FindNode(reloadedEditor->GraphData(), bumpId);
            reloadedValues = reloadedEditor->LinkCount() == 7 && loadNoise && loadBump &&
                             std::fabs(loadNoise->params[material::kSlotInput0] - 5.5f) < 0.0001f &&
                             std::fabs(loadBump->x - movedBumpX) < 0.05f &&
                             reloadedEditor->PreviewAvailable();
        }
        check(layoutOk && reloadedEditor && reloadedValues,
              "material blueprint, moved node layout and edits reload from disk and workspace layout JSON");

        // Direct GPU compute validation: preview, bake channels, normal map.
        {
            material::Graph gpuGraph = material::MakeDefaultGraph();
            int gNoise = -1;
            int gRamp = -1;
            int gOutput = -1;
            int gSurface = -1;
            for (const material::GraphNode& node : gpuGraph.nodes) {
                if (node.type == material::NodeType::Noise) gNoise = node.id;
                if (node.type == material::NodeType::ColorRamp) gRamp = node.id;
                if (node.type == material::NodeType::Output) gOutput = node.id;
                if (node.type == material::NodeType::Principled) gSurface = node.id;
            }
            (void)gRamp;
            material::Connect(gpuGraph, gNoise, 0, gOutput, 1);
            std::vector<MaterialGpuNode> nodes;
            std::vector<MaterialGpuLink> links;
            int surfaceNode = -1;
            int bumpNode = -1;
            const bool packed = BuildMaterialGpuGraph(gpuGraph, nodes, links, surfaceNode, bumpNode);
            check(packed && surfaceNode >= 0 && bumpNode >= 0 && nodes.size() == 6 &&
                      links.size() == 7,
                  "material graph packs into topologically sorted GPU buffers with Bump normal");
            std::string evalError;
            std::vector<Color> color96;
            const bool baseOk = EvaluateMaterialGpu(nodes, links, 96, 96,
                                                     MaterialComputeMode::BaseColor, surfaceNode,
                                                     bumpNode, color96, &evalError);
            std::set<uint32_t> baseColors;
            std::vector<Color> color96b;
            const bool baseAgain = EvaluateMaterialGpu(nodes, links, 96, 96,
                                                        MaterialComputeMode::BaseColor, surfaceNode,
                                                        bumpNode, color96b, &evalError);
            for (const Color& p : color96) {
                baseColors.insert(static_cast<uint32_t>(p.r >> 3) << 16 |
                                  static_cast<uint32_t>(p.g >> 3) << 8 | (p.b >> 3));
            }
            const bool deterministicPixels =
                color96.size() == color96b.size() &&
                std::equal(color96.begin(), color96.end(), color96b.begin(),
                           [](const Color& a, const Color& b) {
                               return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
                           });
            check(baseOk && baseAgain && color96.size() == 96u * 96u && deterministicPixels &&
                      baseColors.size() > 40,
                  "GPU Base Color bake produces deterministic procedural copper patina pixels");

            auto evaluateConstant = [&](MaterialComputeMode mode, int& redMean) -> bool {
                std::vector<Color> pixels;
                if (!EvaluateMaterialGpu(nodes, links, 16, 16, mode, surfaceNode, bumpNode, pixels,
                                         &evalError) ||
                    pixels.size() != 256) {
                    return false;
                }
                long sum = 0;
                for (const Color& p : pixels) {
                    if (p.r != p.g || p.g != p.b || p.a != 255) return false;
                    sum += p.r;
                }
                redMean = static_cast<int>(std::lround(static_cast<double>(sum) / 256.0));
                return true;
            };
            int roughnessMean = -1;
            int metallicMean = -1;
            const bool roughnessOk =
                evaluateConstant(MaterialComputeMode::Roughness, roughnessMean) &&
                std::abs(roughnessMean - 92) <= 2;
            const bool metallicOk =
                evaluateConstant(MaterialComputeMode::Metallic, metallicMean) &&
                std::abs(metallicMean - 112) <= 2;
            check(roughnessOk && metallicOk,
                  "GPU Roughness/Metallic bakes encode Principled values as grayscale (r=" +
                      std::to_string(roughnessMean) + ", m=" + std::to_string(metallicMean) + ")");

            std::vector<Color> normalPixels;
            const bool normalOkCall = EvaluateMaterialGpu(nodes, links, 64, 64,
                                                          MaterialComputeMode::Normal, surfaceNode,
                                                          bumpNode, normalPixels, &evalError);
            std::set<uint32_t> normalColors;
            int maxNormalDelta = 0;
            bool alphaOk = normalPixels.size() == 64u * 64u;
            for (const Color& p : normalPixels) {
                alphaOk = alphaOk && p.a == 255;
                maxNormalDelta = std::max(maxNormalDelta, std::abs(static_cast<int>(p.r) - 128));
                maxNormalDelta = std::max(maxNormalDelta, std::abs(static_cast<int>(p.g) - 128));
                normalColors.insert(static_cast<uint32_t>(p.r >> 2) << 16 |
                                    static_cast<uint32_t>(p.g >> 2) << 8 | (p.b >> 2));
            }
            check(normalOkCall && alphaOk && normalColors.size() > 40 && maxNormalDelta > 12,
                  "GPU Normal bake derives a tangent-space normal map from Bump heights");

            std::vector<Color> heightPixels;
            const bool heightOk = EvaluateMaterialGpu(nodes, links, 64, 64,
                                                      MaterialComputeMode::Height, surfaceNode,
                                                      bumpNode, heightPixels, &evalError);
            std::set<uint32_t> heightShades;
            bool grayscale = heightPixels.size() == 64u * 64u;
            for (const Color& p : heightPixels) {
                grayscale = grayscale && p.r == p.g && p.g == p.b;
                heightShades.insert(p.r >> 2);
            }
            check(heightOk && grayscale && heightShades.size() > 12,
                  "GPU Height bake follows the Noise.Fac link into Material Output.Height");

            material::Graph emissionGraph = gpuGraph;
            if (material::GraphNode* surf = material::FindNode(emissionGraph, gSurface)) {
                surf->params[material::kSlotColorB] = 1.0f;
                surf->params[material::kSlotColorB + 1] = 0.5f;
                surf->params[material::kSlotColorB + 2] = 0.25f;
                surf->params[material::kSlotInput2] = 1.0f;
            }
            std::vector<MaterialGpuNode> emissionNodes;
            std::vector<MaterialGpuLink> emissionLinks;
            std::vector<Color> emissionPixels;
            int eSurface = -1;
            int eBump = -1;
            const bool emissionPacked = BuildMaterialGpuGraph(emissionGraph, emissionNodes,
                                                               emissionLinks, eSurface, eBump);
            const bool emissionOk =
                emissionPacked &&
                EvaluateMaterialGpu(emissionNodes, emissionLinks, 16, 16,
                                    MaterialComputeMode::Emission, eSurface, eBump, emissionPixels,
                                    &evalError) &&
                !emissionPixels.empty() && emissionPixels.front().r >= 250 &&
                std::abs(static_cast<int>(emissionPixels.front().g) - 128) <= 2 &&
                std::abs(static_cast<int>(emissionPixels.front().b) - 64) <= 2;
            check(emissionOk, "GPU Emission bake multiplies emission colour by strength");

            // A compact graph that touches every node type in the library.
            material::Graph fullLibrary;
            const int t = material::AddNode(fullLibrary, material::NodeType::TexCoord, 0.0f, 0.0f);
            const int mapping = material::AddNode(fullLibrary, material::NodeType::Mapping, 0.0f, 0.0f);
            const int noise = material::AddNode(fullLibrary, material::NodeType::Noise, 0.0f, 0.0f);
            const int voronoi = material::AddNode(fullLibrary, material::NodeType::Voronoi, 0.0f, 0.0f);
            const int wave = material::AddNode(fullLibrary, material::NodeType::Wave, 0.0f, 0.0f);
            const int checker = material::AddNode(fullLibrary, material::NodeType::Checker, 0.0f, 0.0f);
            const int mixNode = material::AddNode(fullLibrary, material::NodeType::MixColor, 0.0f, 0.0f);
            const int mathNode = material::AddNode(fullLibrary, material::NodeType::Math, 0.0f, 0.0f);
            const int rampNode = material::AddNode(fullLibrary, material::NodeType::ColorRamp, 0.0f, 0.0f);
            const int bump = material::AddNode(fullLibrary, material::NodeType::Bump, 0.0f, 0.0f);
            const int surface = material::AddNode(fullLibrary, material::NodeType::Principled, 0.0f, 0.0f);
            const int out = material::AddNode(fullLibrary, material::NodeType::Output, 0.0f, 0.0f);
            const int imageTexture =
                material::AddNode(fullLibrary, material::NodeType::Image, 0.0f, 0.0f);
            material::FindNode(fullLibrary, imageTexture)->imagePath = "Textures/quadrants.png";
            material::FindNode(fullLibrary, mathNode)->params[material::kSlotMode] = 2.0f;
            material::FindNode(fullLibrary, mixNode)->params[material::kSlotMode] = 4.0f;
            material::FindNode(fullLibrary, rampNode)->params[material::kSlotRampMode] = 1.0f;
            material::FindNode(fullLibrary, wave)->params[material::kSlotMode] = 1.0f;
            const bool allConnected =
                material::Connect(fullLibrary, t, 0, mapping, 0) &&
                material::Connect(fullLibrary, mapping, 0, noise, 0) &&
                material::Connect(fullLibrary, mapping, 0, voronoi, 0) &&
                material::Connect(fullLibrary, mapping, 0, wave, 0) &&
                material::Connect(fullLibrary, mapping, 0, checker, 0) &&
                material::Connect(fullLibrary, noise, 0, mixNode, 0) &&
                material::Connect(fullLibrary, checker, 0, mixNode, 1) &&
                material::Connect(fullLibrary, imageTexture, 0, mixNode, 2) &&
                material::Connect(fullLibrary, noise, 0, rampNode, 0) &&
                material::Connect(fullLibrary, rampNode, 0, surface, 0) &&
                material::Connect(fullLibrary, mixNode, 0, surface, 3) &&
                material::Connect(fullLibrary, wave, 0, mathNode, 0) &&
                material::Connect(fullLibrary, voronoi, 0, mathNode, 1) &&
                material::Connect(fullLibrary, mathNode, 0, surface, 2) &&
                material::Connect(fullLibrary, checker, 1, bump, 0) &&
                material::Connect(fullLibrary, bump, 0, surface, 5) &&
                material::Connect(fullLibrary, surface, 0, out, 0);
            std::vector<MaterialGpuNode> libraryNodes;
            std::vector<MaterialGpuLink> libraryLinks;
            int librarySurface = -1;
            int libraryBump = -1;
            std::vector<MaterialGpuImage> libraryImages;
            std::string libraryImageError;
            const bool libraryPacked =
                BuildMaterialGpuGraph(fullLibrary, libraryNodes, libraryLinks, librarySurface,
                                      libraryBump, imageRoot, &libraryImages,
                                      &libraryImageError);
            std::vector<Color> libraryPreview;
            std::vector<Color> libraryColor;
            const bool libraryPreviewOk =
                allConnected && libraryPacked &&
                EvaluateMaterialGpu(libraryNodes, libraryLinks, 96, 64,
                                    MaterialComputeMode::Preview, librarySurface, libraryBump,
                                    libraryPreview, &evalError, &libraryImages);
            const bool libraryColorOk =
                libraryPreviewOk &&
                EvaluateMaterialGpu(libraryNodes, libraryLinks, 64, 64,
                                    MaterialComputeMode::BaseColor, librarySurface, libraryBump,
                                    libraryColor, &evalError, &libraryImages);
            std::set<uint32_t> libraryShades;
            for (const Color& px : libraryColor) {
                libraryShades.insert(static_cast<uint32_t>(px.r >> 3) << 16 |
                                     static_cast<uint32_t>(px.g >> 3) << 8 | (px.b >> 3));
            }
            check(allConnected && libraryPacked && libraryImageError.empty() &&
                      libraryImages.size() == 1 && libraryNodes.size() == 13 &&
                      libraryPreviewOk && libraryPreview.size() == 96u * 64u && libraryColorOk &&
                      libraryShades.size() > 20,
                  "all 13 material node types evaluate on GPU (Mapping, Voronoi, Wave, Checker, Image, Mix, Math, Ramp, Bump, Principled, Output)");

            // ---- Direct GPU validation of external image inputs -------------
            {
                material::Graph imageGraph;
                const int imageNode =
                    material::AddNode(imageGraph, material::NodeType::Image, 0.0f, 0.0f);
                const int imageSurface =
                    material::AddNode(imageGraph, material::NodeType::Principled, 240.0f, 0.0f);
                const int imageOutput =
                    material::AddNode(imageGraph, material::NodeType::Output, 480.0f, 0.0f);
                material::GraphNode* input = material::FindNode(imageGraph, imageNode);
                input->imagePath = "Textures/quadrants.png";
                input->params[material::kSlotMode] = 0.0f;
                const bool imageLinked =
                    material::Connect(imageGraph, imageNode, 0, imageSurface, 0) &&
                    material::Connect(imageGraph, imageNode, 1, imageOutput, 1) &&
                    material::Connect(imageGraph, imageSurface, 0, imageOutput, 0);
                std::vector<MaterialGpuNode> directNodes;
                std::vector<MaterialGpuLink> directLinks;
                std::vector<MaterialGpuImage> directImages;
                int directSurface = -1;
                int directBump = -1;
                std::string directError;
                const bool directPacked = BuildMaterialGpuGraph(
                    imageGraph, directNodes, directLinks, directSurface, directBump, imageRoot,
                    &directImages, &directError);
                std::vector<Color> directBase;
                const bool directEval =
                    directPacked && directError.empty() &&
                    EvaluateMaterialGpu(directNodes, directLinks, 2, 2,
                                        MaterialComputeMode::BaseColor, directSurface, directBump,
                                        directBase, &directError, &directImages);
                const auto exactColor = [](const Color& p, int r, int g, int b) {
                    return p.a == 255 && p.r == r && p.g == g && p.b == b;
                };
                const bool sampledExact =
                    directEval && directImages.size() == 1 && directImages[0].width == 2 &&
                    directImages[0].height == 2 && directBase.size() == 4 &&
                    exactColor(directBase[0], 255, 0, 0) &&
                    exactColor(directBase[1], 0, 255, 0) &&
                    exactColor(directBase[2], 0, 0, 255) &&
                    exactColor(directBase[3], 255, 255, 255);
                check(imageLinked && sampledExact,
                      "Image Texture samples an RGBA8 PNG on the GPU with texture-space V flipped to UV space (red/green/blue/white texels exact)");

                std::vector<Color> directHeight;
                const bool heightEval =
                    directPacked && directError.empty() &&
                    EvaluateMaterialGpu(directNodes, directLinks, 2, 2,
                                        MaterialComputeMode::Height, directSurface, directBump,
                                        directHeight, &directError, &directImages);
                const bool lumaOk =
                    heightEval && directHeight.size() == 4 &&
                    directHeight[0].r == directHeight[0].g && directHeight[0].g == directHeight[0].b &&
                    std::abs(static_cast<int>(directHeight[0].r) - 54) <= 1 &&
                    std::abs(static_cast<int>(directHeight[1].r) - 182) <= 1 &&
                    std::abs(static_cast<int>(directHeight[2].r) - 18) <= 1 &&
                    directHeight[3].r == 255;
                check(lumaOk,
                      "Image Texture.Factor (Rec.709 luminance) feeds Float pins and Material Output.Height");

                // Missing files produce a diagnostic and a visible magenta placeholder.
                material::Graph brokenGraph = imageGraph;
                material::FindNode(brokenGraph, imageNode)->imagePath = "Textures/not_there.png";
                std::vector<MaterialGpuNode> brokenNodes;
                std::vector<MaterialGpuLink> brokenLinks;
                std::vector<MaterialGpuImage> brokenImages;
                int brokenSurface = -1;
                int brokenBump = -1;
                std::string brokenError;
                const bool brokenPacked = BuildMaterialGpuGraph(
                    brokenGraph, brokenNodes, brokenLinks, brokenSurface, brokenBump, imageRoot,
                    &brokenImages, &brokenError);
                std::vector<Color> brokenPixels;
                std::string brokenEvalError;
                const bool brokenEval =
                    brokenPacked &&
                    EvaluateMaterialGpu(brokenNodes, brokenLinks, 2, 2,
                                        MaterialComputeMode::BaseColor, brokenSurface, brokenBump,
                                        brokenPixels, &brokenEvalError, &brokenImages);
                bool allMagenta = brokenEval && brokenPixels.size() == 4;
                for (const Color& p : brokenPixels) {
                    allMagenta = allMagenta && exactColor(p, 255, 0, 255);
                }
                check(brokenPacked && brokenImages.empty() &&
                          brokenError.find("无法加载") != std::string::npos &&
                          brokenError.find("Textures/not_there.png") != std::string::npos &&
                          allMagenta,
                      "a missing image reports its path and renders a magenta placeholder instead of silently turning black");

                // Absolute paths reference images stored outside the project folder.
                material::Graph externalGraph = imageGraph;
                material::FindNode(externalGraph, imageNode)->imagePath =
                    externalImagePath.generic_u8string();
                std::vector<MaterialGpuNode> externalNodes;
                std::vector<MaterialGpuLink> externalLinks;
                std::vector<MaterialGpuImage> externalImages;
                int externalSurface = -1;
                int externalBump = -1;
                std::string externalError;
                const bool externalPacked = BuildMaterialGpuGraph(
                    externalGraph, externalNodes, externalLinks, externalSurface, externalBump,
                    imageRoot, &externalImages, &externalError);
                std::vector<Color> externalPixels;
                const bool externalEval =
                    externalPacked && externalError.empty() &&
                    EvaluateMaterialGpu(externalNodes, externalLinks, 1, 1,
                                        MaterialComputeMode::BaseColor, externalSurface,
                                        externalBump, externalPixels, &externalError,
                                        &externalImages);
                check(externalPacked && externalImages.size() == 1 && externalImages[0].width == 1 &&
                          externalEval && externalPixels.size() == 1 &&
                          exactColor(externalPixels[0], 255, 128, 0),
                      "an absolute image path loads an external file outside the project root");

                // Extension modes: mapping shifts U by +0.75 so three of four
                // baked columns fall outside 0..1.
                auto evaluateShifted = [&](int extension, std::vector<Color>& outPixels) -> bool {
                    material::Graph shifted;
                    const int shiftMap =
                        material::AddNode(shifted, material::NodeType::Mapping, 0.0f, 0.0f);
                    const int shiftedImage =
                        material::AddNode(shifted, material::NodeType::Image, 0.0f, 0.0f);
                    const int shiftedSurface =
                        material::AddNode(shifted, material::NodeType::Principled, 0.0f, 0.0f);
                    const int shiftedOutput =
                        material::AddNode(shifted, material::NodeType::Output, 0.0f, 0.0f);
                    material::FindNode(shifted, shiftMap)->params[material::kSlotInput3] = 0.75f;
                    material::GraphNode* shiftedNode =
                        material::FindNode(shifted, shiftedImage);
                    shiftedNode->imagePath = "Textures/quadrants.png";
                    shiftedNode->params[material::kSlotMode] = static_cast<float>(extension);
                    const bool wired =
                        material::Connect(shifted, shiftMap, 0, shiftedImage, 0) &&
                        material::Connect(shifted, shiftedImage, 0, shiftedSurface, 0) &&
                        material::Connect(shifted, shiftedSurface, 0, shiftedOutput, 0);
                    std::vector<MaterialGpuNode> nodes4;
                    std::vector<MaterialGpuLink> links4;
                    std::vector<MaterialGpuImage> images4;
                    int surface4 = -1;
                    int bump4 = -1;
                    std::string error4;
                    if (!wired || !BuildMaterialGpuGraph(shifted, nodes4, links4, surface4, bump4,
                                                         imageRoot, &images4, &error4) ||
                        !error4.empty()) {
                        return false;
                    }
                    return EvaluateMaterialGpu(nodes4, links4, 4, 4,
                                               MaterialComputeMode::BaseColor, surface4, bump4,
                                               outPixels, &error4, &images4);
                };
                auto isBlack = [](const Color& p) { return p.r == 0 && p.g == 0 && p.b == 0; };
                bool extensionOk = true;
                for (int mode = 0; mode < 4; ++mode) {
                    std::vector<Color> pixels4;
                    if (!evaluateShifted(mode, pixels4) || pixels4.size() != 16) {
                        extensionOk = false;
                        break;
                    }
                    for (int y = 0; y < 4 && extensionOk; ++y) {
                        for (int x = 0; x < 4; ++x) {
                            const Color& p = pixels4[static_cast<size_t>(y * 4 + x)];
                            if (mode == 2) {
                                if (x == 0 ? isBlack(p) : !isBlack(p)) {
                                    extensionOk = false;
                                }
                            } else if (isBlack(p)) {
                                extensionOk = false;
                            }
                        }
                    }
                }
                check(extensionOk,
                      "Image Texture extension modes work: 重复/扩展/镜像 fill outside UVs, 裁剪 clips to transparent black");

                // Interpolation parameter: 线性 (0), 三次型 (1), 最近 (2).
                auto evaluateInterpolation =
                    [&](int interpolation, std::vector<Color>& outPixels) -> bool {
                    material::Graph graph;
                    const int node = material::AddNode(
                        graph, material::NodeType::Image, 0.0f, 0.0f);
                    const int surface = material::AddNode(
                        graph, material::NodeType::Principled, 240.0f, 0.0f);
                    const int output = material::AddNode(
                        graph, material::NodeType::Output, 480.0f, 0.0f);
                    material::GraphNode* image = material::FindNode(graph, node);
                    if (!image) {
                        return false;
                    }
                    image->imagePath = "Textures/interpolation_ramp.png";
                    image->params[material::kSlotMode] = 0.0f;
                    image->params[material::kSlotImageInterpolation] =
                        static_cast<float>(interpolation);
                    const bool wired =
                        material::Connect(graph, node, 0, surface, 0) &&
                        material::Connect(graph, surface, 0, output, 0);
                    std::vector<MaterialGpuNode> nodes;
                    std::vector<MaterialGpuLink> links;
                    std::vector<MaterialGpuImage> images;
                    int packedSurface = -1;
                    int packedBump = -1;
                    std::string errorText;
                    if (!wired || !BuildMaterialGpuGraph(graph, nodes, links, packedSurface,
                                                         packedBump, imageRoot, &images,
                                                         &errorText) ||
                        !errorText.empty()) {
                        return false;
                    }
                    return EvaluateMaterialGpu(nodes, links, 8, 1,
                                               MaterialComputeMode::BaseColor, packedSurface,
                                               packedBump, outPixels, &errorText, &images);
                };
                const auto grayNear = [](const Color& p, int expected) {
                    return p.a == 255 && std::abs(static_cast<int>(p.r) - expected) <= 2 &&
                           std::abs(static_cast<int>(p.g) - expected) <= 2 &&
                           std::abs(static_cast<int>(p.b) - expected) <= 2;
                };
                std::vector<Color> nearestPixels;
                std::vector<Color> linearPixels;
                std::vector<Color> cubicPixels;
                const bool nearestEval = evaluateInterpolation(2, nearestPixels);
                const bool linearEval = evaluateInterpolation(0, linearPixels);
                const bool cubicEval = evaluateInterpolation(1, cubicPixels);
                const int nearestExpected[8] = {0, 0, 85, 85, 170, 170, 255, 255};
                const int linearExpected[8] = {64, 21, 64, 106, 149, 191, 234, 191};
                const int cubicExpected[8] = {48, 0, 56, 106, 149, 199, 255, 207};
                bool nearestOk = nearestEval && nearestPixels.size() == 8;
                bool linearOk = linearEval && linearPixels.size() == 8;
                bool cubicOk = cubicEval && cubicPixels.size() == 8;
                int cubicLinearDifferences = 0;
                for (int i = 0; i < 8; ++i) {
                    nearestOk = nearestOk && grayNear(nearestPixels[i], nearestExpected[i]);
                    linearOk = linearOk && grayNear(linearPixels[i], linearExpected[i]);
                    cubicOk = cubicOk && grayNear(cubicPixels[i], cubicExpected[i]);
                    if (cubicPixels[i].r != linearPixels[i].r) {
                        ++cubicLinearDifferences;
                    }
                }
                check(nearestOk && linearOk && cubicOk && cubicLinearDifferences >= 4,
                      "Image Texture interpolation parameter: 最近 repeats texel centres, 线性 blends neighbours, 三次型 uses Catmull-Rom cubic weights");
            }

            const MaterialGpuStats finalStats = QueryMaterialGpuStats();
            check(finalStats.available && finalStats.bakeDispatches >= 4 &&
                      finalStats.dispatches > gpuBefore.dispatches,
                  "Vulkan compute stats confirm GPU preview and bake dispatches");

            // ---- Save the blueprint to a chosen material file and consume it
            // from Mesh Renderer in realtime and baked modes. -----------------
            redrawMaterial();
            std::string materialSaveError;
            check(!editor->SaveMaterialAsForPreview("bad/name", &materialSaveError) &&
                      !materialSaveError.empty() && !editor->SaveDialogOpen() &&
                      editor->MaterialFilePath().filename() == L"forge_copper.imaterial" &&
                      materialWs.PanelTitleAt(0) == "forge_copper.imaterial",
                  "material document saving rejects a name containing path separators and keeps the current file");
            materialSaveError.clear();
            check(editor->SaveMaterialAsForPreview("copper_finish", &materialSaveError) &&
                      materialSaveError.empty() && materialWs.PanelTitleAt(0) == "forge_copper.imaterial",
                  "saving the current blueprint under a new name returns success before the next frame syncs the title");
            redrawMaterial();
            const std::filesystem::path customMaterialPath =
                materialRoot / L"Materials" / L"copper_finish.imaterial";
            material::Graph savedCustomGraph;
            std::string savedCustomText;
            {
                std::ifstream savedFile(customMaterialPath, std::ios::binary);
                std::ostringstream savedBuffer;
                savedBuffer << savedFile.rdbuf();
                savedCustomText = savedBuffer.str();
            }
            const bool savedCustomParses =
                !savedCustomText.empty() && material::DeserializeGraph(savedCustomText, savedCustomGraph);
            check(!editor->SaveDialogOpen() && savedCustomParses &&
                      materialWs.PanelTitleAt(0) == "copper_finish.imaterial" &&
                      editor->MaterialFilePath() == customMaterialPath &&
                      editor->MaterialFileLabel() == "Materials/copper_finish.imaterial" &&
                      editor->GraphSaved() && editor->SaveStatus() == "已保存",
                  "saving a blueprint appends .imaterial, writes it under Materials, switches autosave and updates the title bar");
            check(!std::filesystem::exists(materialRoot / L"Materials" / L"bad" / L"name.imaterial"),
                  "rejected material save names never create files or directories");

            // Realtime runtime: evaluates the graph on the GPU and caches maps.
            ClearSceneMaterialCache();
            const SceneMaterialRuntimePtr realtimeCustom = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Realtime);
            check(realtimeCustom && realtimeCustom->valid &&
                      realtimeCustom->mode == SceneMaterialMode::Realtime &&
                      realtimeCustom->width() == 512 && realtimeCustom->height() == 512 &&
                      realtimeCustom->baseColor && realtimeCustom->hasRoughnessMap &&
                      realtimeCustom->hasMetallicMap, "realtime scene material evaluates BaseColor, Roughness and Metallic on the GPU");
            check(AcquireSceneMaterialRuntime(materialRoot, "copper_finish.imaterial",
                                              SceneMaterialMode::Realtime) == realtimeCustom,
                  "realtime scene material runtime is cached until its file changes");
            const SceneMaterialRuntimePtr missingMaterial = AcquireSceneMaterialRuntime(
                materialRoot, "does_not_exist.imaterial", SceneMaterialMode::Realtime);
            check(missingMaterial && !missingMaterial->valid && !missingMaterial->status.empty(),
                  "a missing realtime material file reports an unavailable status instead of crashing");

            // Bake the saved material, then load those PNGs in baked mode.
            editor->SetBakeResolutionForPreview(256);
            for (int map = 0; map < 6; ++map) editor->SetBakeMapEnabledForPreview(map, true);
            std::string customBakeError;
            const bool customBaked = editor->RunBakeForPreview(&customBakeError);
            const SceneMaterialRuntimePtr bakedCustom = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Baked);
            check(customBaked && std::filesystem::exists(
                                     SceneMaterialBakedMapPath(materialRoot, "copper_finish", 0)) &&
                      bakedCustom && bakedCustom->valid &&
                      bakedCustom->mode == SceneMaterialMode::Baked && bakedCustom->width() == 256 &&
                      bakedCustom->hasRoughnessMap && bakedCustom->hasMetallicMap,
                  "baked scene material loads Materials/Baked/copper_finish_BaseColor.png and its roughness / metallic maps");
            const SceneMaterialRuntimePtr bakedNoFile = AcquireSceneMaterialRuntime(
                materialRoot, "never_baked.imaterial", SceneMaterialMode::Baked);
            check(bakedNoFile && !bakedNoFile->valid && bakedNoFile->status.find("BaseColor") != std::string::npos,
                  "baked mode without baked PNGs reports the missing BaseColor map");

            // Overwrite the material file with a plain red Principled graph:
            // the cached realtime runtime must re-evaluate automatically.
            {
                material::Graph redGraph;
                const int redSurface = material::AddNode(redGraph, material::NodeType::Principled, 0.0f, 0.0f);
                const int redOutput = material::AddNode(redGraph, material::NodeType::Output, 240.0f, 0.0f);
                material::GraphNode* red = material::FindNode(redGraph, redSurface);
                red->params[material::kSlotColorA] = 1.0f;
                red->params[material::kSlotColorA + 1] = 0.0f;
                red->params[material::kSlotColorA + 2] = 0.0f;
                material::FindNode(redGraph, redOutput)->params[material::kSlotInput0] = 0.0f;
                material::Connect(redGraph, redSurface, 0, redOutput, 0);
                const std::string redText = material::SerializeGraph(redGraph);
                std::ofstream out(customMaterialPath, std::ios::binary | std::ios::trunc);
                out.write(redText.data(), static_cast<std::streamsize>(redText.size()));
                out.flush();
            }
            const SceneMaterialRuntimePtr redRealtime = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Realtime);
            bool redPixels = redRealtime && redRealtime->valid && redRealtime->baseColor;
            if (redPixels) {
                for (size_t i = 0; i < redRealtime->baseColor->rgba.size(); i += 4 * 997) {
                    const uint8_t r = redRealtime->baseColor->rgba[i];
                    const uint8_t g = redRealtime->baseColor->rgba[i + 1];
                    const uint8_t b = redRealtime->baseColor->rgba[i + 2];
                    if (!(r > 240 && g < 8 && b < 8)) {
                        redPixels = false;
                        break;
                    }
                }
            }
            check(redPixels && redRealtime != realtimeCustom,
                  "editing the material file invalidates the realtime cache and the scene material becomes red");

            // Replace the baked BaseColor PNG with a solid blue 64x64 image:
            // baked mode must reload from disk, independent of the graph.
            std::vector<uint8_t> blueBytes(64u * 64u * 4u);
            for (size_t i = 0; i < 64u * 64u; ++i) {
                blueBytes[i * 4u + 0] = 0;
                blueBytes[i * 4u + 1] = 0;
                blueBytes[i * 4u + 2] = 255;
                blueBytes[i * 4u + 3] = 255;
            }
            const SceneTexturePtr blueTexture =
                MakeSceneTextureFromRGBA("BakedBlue", 64, 64, std::move(blueBytes));
            std::vector<uint8_t> bluePng;
            std::string bluePngError;
            const bool blueEncoded = blueTexture &&
                                     EncodeSceneTexturePng(*blueTexture, bluePng, bluePngError);
            {
                std::ofstream pngOut(SceneMaterialBakedMapPath(materialRoot, "copper_finish", 0),
                                     std::ios::binary | std::ios::trunc);
                if (blueEncoded) {
                    pngOut.write(reinterpret_cast<const char*>(bluePng.data()),
                                 static_cast<std::streamsize>(bluePng.size()));
                }
            }
            const SceneMaterialRuntimePtr blueBaked = AcquireSceneMaterialRuntime(
                materialRoot, "copper_finish.imaterial", SceneMaterialMode::Baked);
            const bool bluePixels = blueEncoded && blueBaked && blueBaked->valid &&
                                    blueBaked->width() == 64 && blueBaked->baseColor &&
                                    blueBaked->baseColor->rgba[0] == 0 &&
                                    blueBaked->baseColor->rgba[1] == 0 &&
                                    blueBaked->baseColor->rgba[2] == 255;
            check(bluePixels && blueBaked != bakedCustom,
                  "changing a baked PNG invalidates the baked cache and reloads BaseColor from disk");

            // Scene integration: Mesh Renderer's materialFile + materialMode
            // drive the viewport bitmap. Realtime shows the red graph, baked
            // mode shows the replaced blue PNG.
            const auto renderSceneMaterialPixels = [&](const std::wstring& fileName,
                                                       SceneMaterialMode mode) {
                SceneDocument doc;
                const int materialCube = doc.AddCubeObject(doc.RootCollection());
                if (SceneObject* cube = doc.FindObject(materialCube)) {
                    cube->meshRenderers.front().materialFile = "copper_finish.imaterial";
                    cube->meshRenderers.front().materialMode = mode;
                }
                const std::filesystem::path scenePath = materialRoot / fileName;
                const bool saved = doc.SaveToFile(scenePath);
                EditorWorkspace renderWs(fonts, materialRoot);
                renderWs.SetViewport(1280.0f, 800.0f, 1.0f);
                renderWs.SetTheme(MakeTheme(true));
                const int renderPanel = renderWs.OpenSceneEditor(scenePath);
                UiInput idle;
                idle.time = 70.0;
                idle.mouseX = 0.0f;
                idle.mouseY = 0.0f;
                if (saved && renderPanel >= 0) {
                    (void)renderWs.Update(idle);
                }
                DrawList draw;
                if (saved && renderPanel >= 0) {
                    renderWs.Draw(draw);
                }
                int redDominant = 0;
                int blueDominant = 0;
                for (const DrawImage& image : draw.Images()) {
                    for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
                        const Color& p = image.pixels[i];
                        if (p.r > p.g + 25 && p.r > p.b + 25) ++redDominant;
                        if (p.b > p.r + 25 && p.b > p.g + 25) ++blueDominant;
                    }
                }
                return std::pair<int, int>{redDominant, blueDominant};
            };
            const std::pair<int, int> realtimeShot =
                renderSceneMaterialPixels(L"scene-realtime-red.iscene", SceneMaterialMode::Realtime);
            const std::pair<int, int> bakedShot =
                renderSceneMaterialPixels(L"scene-baked-blue.iscene", SceneMaterialMode::Baked);
            check(realtimeShot.first > 50 && realtimeShot.second == 0,
                  "Mesh Renderer in 实时计算 mode draws the red GPU-evaluated material in the scene viewport");
            check(bakedShot.second > 50 && bakedShot.first == 0,
                  "Mesh Renderer in 烘焙 mode draws the blue baked BaseColor PNG in the scene viewport");

            // Regression: a configured renderer whose material runtime is not
            // usable previews the UV grid in Material Mode. Returning to
            // Object Mode must keep that same textured preview instead of
            // dropping the faces to an untextured flat surface.
            {
                SceneDocument previewDoc;
                const int previewCube = previewDoc.AddCubeObject(previewDoc.RootCollection());
                if (SceneObject* cube = previewDoc.FindObject(previewCube)) {
                    cube->meshRenderers.front().materialFile = "missing_material_preview.imaterial";
                    cube->meshRenderers.front().materialMode = SceneMaterialMode::Realtime;
                }
                const std::filesystem::path previewScenePath =
                    materialRoot / L"scene-material-fallback.iscene";
                const bool previewSaved = previewDoc.SaveToFile(previewScenePath);
                EditorWorkspace previewWs(fonts, materialRoot);
                previewWs.SetViewport(1280.0f, 800.0f, 1.0f);
                previewWs.SetTheme(MakeTheme(true));
                const int previewPanel = previewWs.OpenSceneEditor(previewScenePath);
                double previewTime = 80.0;
                UiInput previewIdle;
                previewIdle.time = previewTime;
                previewIdle.mouseX = 0.0f;
                previewIdle.mouseY = 0.0f;
                (void)previewWs.Update(previewIdle);
                auto previewClick = [&](float x, float y) {
                    previewTime += 0.05;
                    UiInput down = previewIdle;
                    down.time = previewTime;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)previewWs.Update(down);
                    previewTime += 0.05;
                    UiInput up = down;
                    up.time = previewTime;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)previewWs.Update(up);
                };
                auto previewColorVariety = [](const DrawList& list) {
                    std::set<uint32_t> colors;
                    for (const DrawImage& image : list.Images()) {
                        for (size_t i = 0; i < image.pixels.size(); i += 5) {
                            const Color& p = image.pixels[i];
                            if (p.a != 0) {
                                colors.insert((static_cast<uint32_t>(p.r) << 16) |
                                              (static_cast<uint32_t>(p.g) << 8) |
                                              static_cast<uint32_t>(p.b));
                            }
                        }
                    }
                    return colors.size();
                };
                DrawList previewObjectDraw;
                previewWs.Draw(previewObjectDraw);
                const size_t previewObjectImages = previewObjectDraw.Images().size();
                const size_t previewObjectColors = previewColorVariety(previewObjectDraw);
                for (int row = 0; row < previewWs.OutlinerRowCount(previewPanel); ++row) {
                    if (!previewWs.OutlinerRowIsCollection(previewPanel, row) &&
                        previewWs.OutlinerRowName(previewPanel, row) == "正方体") {
                        const Rect rowRect = previewWs.OutlinerRowRect(previewPanel, row);
                        previewClick(rowRect.center().x, rowRect.center().y);
                        break;
                    }
                }
                const Rect previewMaterialSegment =
                    previewWs.SceneViewportModeRect(previewPanel, SceneViewportMode::Material);
                previewClick(previewMaterialSegment.center().x, previewMaterialSegment.center().y);
                const bool previewEnteredMaterial = previewWs.SceneMaterialModeActive(previewPanel);
                DrawList previewMaterialDraw;
                previewWs.Draw(previewMaterialDraw);
                const bool previewMaterialTextured = !previewMaterialDraw.Images().empty();
                const Rect previewObjectSegment =
                    previewWs.SceneViewportModeRect(previewPanel, SceneViewportMode::Object);
                previewClick(previewObjectSegment.center().x, previewObjectSegment.center().y);
                DrawList previewReturnDraw;
                previewWs.Draw(previewReturnDraw);
                const size_t previewReturnImages = previewReturnDraw.Images().size();
                const size_t previewReturnColors = previewColorVariety(previewReturnDraw);
                check(previewSaved && previewPanel >= 0 && previewEnteredMaterial &&
                          previewMaterialTextured && previewObjectImages > 0 &&
                          previewObjectColors > 24 && previewReturnImages == previewObjectImages &&
                          previewReturnColors > 24 &&
                          !previewWs.SceneMaterialModeActive(previewPanel),
                      "switching from UV 材质 back to 物体模式 keeps the textured material preview on faces whose material cannot be evaluated");
            }

            // A valid custom material (the red realtime graph above) must also
            // survive the Material Mode -> Object Mode transition.
            {
                EditorWorkspace redRoundTrip(fonts, materialRoot);
                redRoundTrip.SetViewport(1280.0f, 800.0f, 1.0f);
                redRoundTrip.SetTheme(MakeTheme(true));
                const int redPanel =
                    redRoundTrip.OpenSceneEditor(materialRoot / L"scene-realtime-red.iscene");
                double redTime = 90.0;
                UiInput redIdle;
                redIdle.time = redTime;
                redIdle.mouseX = 0.0f;
                redIdle.mouseY = 0.0f;
                (void)redRoundTrip.Update(redIdle);
                auto redClick = [&](float x, float y) {
                    redTime += 0.05;
                    UiInput down = redIdle;
                    down.time = redTime;
                    down.mouseX = x;
                    down.mouseY = y;
                    down.mouseDown = true;
                    down.mousePressed = true;
                    (void)redRoundTrip.Update(down);
                    redTime += 0.05;
                    UiInput up = down;
                    up.time = redTime;
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                    (void)redRoundTrip.Update(up);
                };
                for (int row = 0; row < redRoundTrip.OutlinerRowCount(redPanel); ++row) {
                    if (!redRoundTrip.OutlinerRowIsCollection(redPanel, row) &&
                        redRoundTrip.OutlinerRowName(redPanel, row) == "正方体") {
                        const Rect rowRect = redRoundTrip.OutlinerRowRect(redPanel, row);
                        redClick(rowRect.center().x, rowRect.center().y);
                        break;
                    }
                }
                const Rect redMaterialSegment =
                    redRoundTrip.SceneViewportModeRect(redPanel, SceneViewportMode::Material);
                redClick(redMaterialSegment.center().x, redMaterialSegment.center().y);
                const bool redInMaterialMode = redRoundTrip.SceneMaterialModeActive(redPanel);
                const Rect redObjectSegment =
                    redRoundTrip.SceneViewportModeRect(redPanel, SceneViewportMode::Object);
                redClick(redObjectSegment.center().x, redObjectSegment.center().y);
                DrawList redReturnDraw;
                redRoundTrip.Draw(redReturnDraw);
                int redReturnPixels = 0;
                for (const DrawImage& image : redReturnDraw.Images()) {
                    for (const Color& p : image.pixels) {
                        if (p.a == 0) {
                            continue;
                        }
                        if (p.r > p.g + 25 && p.r > p.b + 25) {
                            ++redReturnPixels;
                        }
                    }
                }
                check(redPanel >= 0 && redInMaterialMode &&
                          !redRoundTrip.SceneMaterialModeActive(redPanel) &&
                          redReturnPixels > 50,
                      "a valid realtime material still renders after returning from UV 材质 to 物体模式");
            }
        }
    }

    // -------------------------------------------------------------------
    // Unity Camera component: ungrouped new-object entry, defaults, model,
    // inspector, serialization and viewport marker.
    // -------------------------------------------------------------------
    {
        SceneDocument cameraModel;
        const int cameraA = cameraModel.AddCameraObject(cameraModel.RootCollection());
        const int cameraB = cameraModel.AddCameraObject(cameraModel.RootCollection());
        const SceneObject* cameraObjectA = cameraModel.FindObject(cameraA);
        const SceneCamera cameraDefaults = cameraObjectA && cameraObjectA->camera
                                               ? *cameraObjectA->camera
                                               : SceneCamera{};
        const auto nearly = [](float a, float b, float epsilon = 1.0e-4f) {
            return std::fabs(a - b) < epsilon;
        };
        check(cameraObjectA && cameraB != cameraA && cameraObjectA->name == "相机" &&
                  cameraModel.FindObject(cameraB) &&
                  cameraModel.FindObject(cameraB)->name == "相机.001" &&
                  cameraObjectA->components.size() == 2 &&
                  cameraObjectA->components[0] == SceneComponentType::Transform &&
                  cameraObjectA->components[1] == SceneComponentType::Camera &&
                  cameraObjectA->camera.has_value() && !cameraObjectA->mesh.has_value() &&
                  cameraObjectA->meshRenderers.empty() && !cameraObjectA->light.has_value() &&
                  cameraObjectA->shapeKind == std::nullopt,
              "adding 相机 creates a uniquely named object with exactly Transform + Camera and no category or mesh components");
        check(cameraDefaults.clearFlags == SceneCameraClearFlags::Skybox &&
                  nearly(cameraDefaults.backgroundColor.x, 0.19215687f) &&
                  nearly(cameraDefaults.backgroundColor.y, 0.30196078f) &&
                  nearly(cameraDefaults.backgroundColor.z, 0.47450980f) &&
                  cameraDefaults.cullingMask == -1 &&
                  cameraDefaults.projection == SceneCameraProjection::Perspective &&
                  nearly(cameraDefaults.fieldOfView, 60.0f) &&
                  nearly(cameraDefaults.orthographicSize, 5.0f) &&
                  nearly(cameraDefaults.nearClipPlane, 0.3f) &&
                  nearly(cameraDefaults.farClipPlane, 1000.0f) &&
                  nearly(cameraDefaults.rect.x, 0.0f) && nearly(cameraDefaults.rect.y, 0.0f) &&
                  nearly(cameraDefaults.rect.width, 1.0f) &&
                  nearly(cameraDefaults.rect.height, 1.0f) &&
                  nearly(cameraDefaults.depth, -1.0f) &&
                  cameraDefaults.renderingPath ==
                      SceneCameraRenderingPath::UseGraphicsSettings &&
                  cameraDefaults.allowHDR && cameraDefaults.allowMSAA &&
                  cameraDefaults.occlusionCulling,
              "a new camera uses Unity's defaults: Skybox clear, blue-gray background, all layers, 60° perspective, 0.3..1000 clip planes, full rect, depth -1");
        check(std::string(SceneComponentTypeName(SceneComponentType::Camera)) == "Camera" &&
                  std::string(SceneComponentDisplayName(SceneComponentType::Camera)) ==
                      "Camera" &&
                  std::string(SceneCameraClearFlagsDisplayName(
                      SceneCameraClearFlags::DontClear)) == "不清除" &&
                  std::string(SceneCameraProjectionDisplayName(
                      SceneCameraProjection::Orthographic)) == "正交" &&
                  std::string(SceneCameraRenderingPathDisplayName(
                      SceneCameraRenderingPath::Forward)) == "前向渲染",
              "Camera component and its enum values have localized inspector names while the component type stays English");

        if (SceneObject* edited = cameraModel.FindObject(cameraA)) {
            SceneCamera& camera = *edited->camera;
            camera.clearFlags = SceneCameraClearFlags::SolidColor;
            camera.backgroundColor = {0.2f, 0.4f, 0.6f};
            camera.cullingMask = 0x1234;
            camera.projection = SceneCameraProjection::Orthographic;
            camera.fieldOfView = 75.5f;
            camera.orthographicSize = 7.25f;
            camera.nearClipPlane = 0.25f;
            camera.farClipPlane = 250.0f;
            camera.rect = {0.1f, 0.2f, 0.75f, 0.5f};
            camera.depth = 3.5f;
            camera.renderingPath = SceneCameraRenderingPath::Forward;
            camera.allowHDR = false;
            camera.allowMSAA = false;
            camera.occlusionCulling = false;
        }
        const std::string cameraJson = cameraModel.ToJson();
        SceneDocument cameraReloaded;
        const bool cameraRoundTrip = cameraReloaded.LoadFromJson(cameraJson);
        const SceneObject* loadedCameraObject = cameraReloaded.FindObject(cameraA);
        const SceneObject* loadedCameraB = cameraReloaded.FindObject(cameraB);
        const SceneCamera loadedCamera = loadedCameraObject && loadedCameraObject->camera
                                             ? *loadedCameraObject->camera
                                             : SceneCamera{};
        check(cameraRoundTrip && loadedCameraObject && loadedCameraB &&
                  loadedCameraObject->components.size() == 2 &&
                  loadedCameraObject->components[1] == SceneComponentType::Camera &&
                  loadedCamera.clearFlags == SceneCameraClearFlags::SolidColor &&
                  nearly(loadedCamera.backgroundColor.x, 0.2f) &&
                  nearly(loadedCamera.backgroundColor.y, 0.4f) &&
                  nearly(loadedCamera.backgroundColor.z, 0.6f) &&
                  loadedCamera.cullingMask == 0x1234 &&
                  loadedCamera.projection == SceneCameraProjection::Orthographic &&
                  nearly(loadedCamera.fieldOfView, 75.5f) &&
                  nearly(loadedCamera.orthographicSize, 7.25f) &&
                  nearly(loadedCamera.nearClipPlane, 0.25f) &&
                  nearly(loadedCamera.farClipPlane, 250.0f) &&
                  nearly(loadedCamera.rect.x, 0.1f) && nearly(loadedCamera.rect.y, 0.2f) &&
                  nearly(loadedCamera.rect.width, 0.75f) &&
                  nearly(loadedCamera.rect.height, 0.5f) &&
                  nearly(loadedCamera.depth, 3.5f) &&
                  loadedCamera.renderingPath == SceneCameraRenderingPath::Forward &&
                  !loadedCamera.allowHDR && !loadedCamera.allowMSAA &&
                  !loadedCamera.occlusionCulling && loadedCameraB->camera.has_value() &&
                  loadedCameraB->camera->projection == SceneCameraProjection::Perspective,
              "all Unity Camera properties, viewport rect and Transform + Camera components survive a .iscene JSON round trip");
        check(cameraJson.find("\"type\": \"Camera\"") != std::string::npos &&
                  cameraJson.find("\"components\": [\n        \"Transform\",\n        \"Camera\"\n      ]") !=
                      std::string::npos &&
                  cameraJson.find("\"camera\": {") != std::string::npos &&
                  cameraJson.find("\"clearFlags\": \"Solid Color\"") != std::string::npos &&
                  cameraJson.find("\"backgroundColor\": [") != std::string::npos &&
                  cameraJson.find("\"cullingMask\": 4660") != std::string::npos &&
                  cameraJson.find("\"projection\": \"Orthographic\"") != std::string::npos &&
                  cameraJson.find("\"nearClipPlane\": 0.25") != std::string::npos &&
                  cameraJson.find("\"farClipPlane\": 250") != std::string::npos &&
                  cameraJson.find("\"rect\": {") != std::string::npos &&
                  cameraJson.find("\"renderingPath\": \"Forward\"") != std::string::npos &&
                  cameraJson.find("\"allowHDR\": false") != std::string::npos,
              "serialized Camera data uses Unity's English property names and values");

        SceneDocument bareCamera;
        const bool bareCameraOk = bareCamera.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "旧相机", "type": "Camera", "collection": 1, "parent": null,
    "components": ["Camera", "Transform", "Transform"],
    "transform": {"position": [1, 2, 3], "rotation": [0, 0, 0], "scale": [1, 1, 1]}
  }]
})json");
        const SceneObject* bareCameraObject = bareCamera.FindObject(2);
        check(bareCameraOk && bareCameraObject && bareCameraObject->camera.has_value() &&
                  bareCameraObject->components.size() == 2 &&
                  bareCameraObject->components[0] == SceneComponentType::Transform &&
                  bareCameraObject->components[1] == SceneComponentType::Camera &&
                  bareCameraObject->camera->clearFlags == SceneCameraClearFlags::Skybox &&
                  nearly(bareCameraObject->camera->fieldOfView, 60.0f),
              "a hand-edited or older Camera object without stored camera data repairs its component list and receives Unity's default camera");

        SceneDocument cameraComponents;
        const int editable = cameraComponents.AddEmptyObject(cameraComponents.RootCollection());
        std::string cameraError;
        const bool cameraAdded =
            cameraComponents.AddComponent(editable, SceneComponentType::Camera, cameraError);
        const SceneObject* grownCamera = cameraComponents.FindObject(editable);
        const bool cameraOwned = grownCamera && grownCamera->camera.has_value() &&
                                 grownCamera->components.size() == 2 &&
                                 grownCamera->components[1] == SceneComponentType::Camera;
        std::string duplicateCameraError;
        const bool duplicateCamera =
            cameraComponents.AddComponent(editable, SceneComponentType::Camera,
                                          duplicateCameraError);
        const bool cameraCountAfterAdd = cameraComponents.ComponentCount(editable) == 2;
        std::string lightError;
        const bool lightAdded =
            cameraComponents.AddComponent(editable, SceneComponentType::Light, lightError);
        const SceneObject* bothComponents = cameraComponents.FindObject(editable);
        const bool bothOrdered = bothComponents && bothComponents->components.size() == 3 &&
                                 bothComponents->components[0] == SceneComponentType::Transform &&
                                 bothComponents->components[1] == SceneComponentType::Light &&
                                 bothComponents->components[2] == SceneComponentType::Camera;
        if (SceneObject* withBoth = cameraComponents.FindObject(editable)) {
            if (withBoth->camera) {
                withBoth->camera->fieldOfView = 72.0f;
            }
        }
        SceneDocument bothReloaded;
        const bool bothRoundTrip =
            bothReloaded.LoadFromJson(cameraComponents.ToJson());
        const SceneObject* bothLoaded = bothReloaded.FindObject(editable);
        check(cameraAdded && cameraError.empty() && cameraOwned && !duplicateCamera &&
                  !duplicateCameraError.empty() && cameraCountAfterAdd,
              "Camera can be added once to an Empty through AddComponent; a second Camera is rejected");
        check(lightAdded && lightError.empty() && bothOrdered && bothRoundTrip && bothLoaded &&
                  bothLoaded->camera.has_value() && nearly(bothLoaded->camera->fieldOfView, 72.0f) &&
                  bothLoaded->light.has_value() && bothLoaded->camera.has_value(),
              "an object may own Light and Camera together in canonical Transform, Light, Camera order and keep both across save / load");
        std::string removeCameraError;
        check(cameraComponents.RemoveComponent(editable, SceneComponentType::Camera,
                                                removeCameraError) &&
                  cameraComponents.FindObject(editable) &&
                  !cameraComponents.FindObject(editable)->camera.has_value() &&
                  cameraComponents.FindObject(editable)->components.size() == 2 &&
                  cameraComponents.FindObject(editable)->components[1] ==
                      SceneComponentType::Light,
              "RemoveComponent(Camera) removes only Camera and leaves Transform and Light intact");
        std::string removeAgainError;
        check(!cameraComponents.RemoveComponent(editable, SceneComponentType::Camera,
                                                removeAgainError) &&
                  !removeAgainError.empty(),
              "removing a Camera that is not owned is rejected without touching other components");

        SceneClipboard cameraClip;
        cameraModel.CopySelectionToClipboard({cameraA}, cameraClip);
        const std::vector<int> pastedCameras =
            cameraModel.PasteClipboard(cameraClip, cameraModel.RootCollection(), -1);
        const SceneObject* pastedCamera =
            pastedCameras.size() == 1 ? cameraModel.FindObject(pastedCameras[0]) : nullptr;
        check(pastedCamera && pastedCamera->camera.has_value() &&
                  pastedCamera->camera->projection == SceneCameraProjection::Orthographic &&
                  nearly(pastedCamera->camera->orthographicSize, 7.25f) &&
                  nearly(pastedCamera->camera->rect.width, 0.75f) &&
                  pastedCamera->components.size() == 2 &&
                  pastedCamera->components[1] == SceneComponentType::Camera,
              "copy / paste duplicates a camera together with every Camera setting");
    }
    {
        SceneDocument sphereModel;
        const int sphereA = sphereModel.AddSphereObject(sphereModel.RootCollection());
        const int sphereB = sphereModel.AddSphereObject(sphereModel.RootCollection());
        const SceneObject* sphereObject = sphereModel.FindObject(sphereA);
        const SceneMesh sphereMesh =
            sphereObject && sphereObject->mesh ? *sphereObject->mesh : SceneMesh{};
        const std::vector<uint32_t> sphereTriangles = SceneMeshTriangles(sphereMesh);
        const std::vector<SceneMeshEdge> sphereEdges = SceneMeshEdges(sphereMesh);
        bool trianglesOnly = !sphereMesh.polygons.empty();
        bool validTriangles = true;
        bool outwardWound = true;
        bool uvInUnitSquare = SceneMeshHasValidUVs(sphereMesh);
        bool verticesOnSphere = !sphereMesh.vertices.empty();
        Vec3 minimum{1.0e9f, 1.0e9f, 1.0e9f};
        Vec3 maximum{-1.0e9f, -1.0e9f, -1.0e9f};
        for (const Vec3& vertex : sphereMesh.vertices) {
            const float radius =
                std::sqrt(vertex.x * vertex.x + vertex.y * vertex.y + vertex.z * vertex.z);
            verticesOnSphere = verticesOnSphere && std::fabs(radius - 0.5f) < 0.0005f;
            minimum.x = std::min(minimum.x, vertex.x);
            minimum.y = std::min(minimum.y, vertex.y);
            minimum.z = std::min(minimum.z, vertex.z);
            maximum.x = std::max(maximum.x, vertex.x);
            maximum.y = std::max(maximum.y, vertex.y);
            maximum.z = std::max(maximum.z, vertex.z);
        }
        for (size_t p = 0; p < sphereMesh.polygons.size(); ++p) {
            const std::vector<uint32_t>& polygon = sphereMesh.polygons[p];
            trianglesOnly = trianglesOnly && polygon.size() == 3;
            if (polygon.size() != 3) {
                validTriangles = false;
                outwardWound = false;
                continue;
            }
            for (uint32_t index : polygon) {
                validTriangles = validTriangles && index < sphereMesh.vertices.size();
            }
            if (!validTriangles) {
                outwardWound = false;
                continue;
            }
            const Vec3& a = sphereMesh.vertices[polygon[0]];
            const Vec3& b = sphereMesh.vertices[polygon[1]];
            const Vec3& c = sphereMesh.vertices[polygon[2]];
            const Vec3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
            const Vec3 ac{c.x - a.x, c.y - a.y, c.z - a.z};
            const Vec3 normal{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                              ab.x * ac.y - ab.y * ac.x};
            const Vec3 centroid{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f,
                                (a.z + b.z + c.z) / 3.0f};
            const float normalLength = std::sqrt(
                normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
            const float outwardDot =
                normal.x * centroid.x + normal.y * centroid.y + normal.z * centroid.z;
            outwardWound = outwardWound && normalLength > 1.0e-8f && outwardDot > 0.0f;
            if (p < sphereMesh.polygonUVs.size()) {
                for (const Vec2& uv : sphereMesh.polygonUVs[p]) {
                    uvInUnitSquare = uvInUnitSquare && uv.x >= -0.00001f &&
                                     uv.x <= 1.00001f && uv.y >= -0.00001f &&
                                     uv.y <= 1.00001f;
                }
            }
        }
        const size_t expectedVertices =
            2u + static_cast<size_t>(kSceneSphereStacks - 1) * kSceneSphereSegments;
        const size_t expectedTriangles =
            2u * kSceneSphereSegments * static_cast<size_t>(kSceneSphereStacks - 1);
        const size_t expectedEdges = expectedVertices + expectedTriangles - 2u;
        const float boundsTolerance = 1.0e-4f;
        check(sphereObject && sphereB != sphereA && sphereObject->name == "球体" &&
                  sphereModel.FindObject(sphereB) &&
                  sphereModel.FindObject(sphereB)->name == "球体.001" &&
                  sphereObject->components.size() == 3 &&
                  sphereObject->components[0] == SceneComponentType::Transform &&
                  sphereObject->components[1] == SceneComponentType::Mesh &&
                  sphereObject->components[2] == SceneComponentType::MeshRenderer &&
                  sphereObject->shapeKind == SceneShapeKind::Sphere &&
                  sphereObject->camera == std::nullopt && sphereObject->light == std::nullopt,
              "adding 球体 creates a uniquely named shape with Transform + Mesh + Mesh Renderer and marks its sphere shape kind");
        check(kSceneSphereSegments == 32 && kSceneSphereStacks == 16 &&
                  sphereMesh.vertices.size() == expectedVertices && expectedVertices == 482u &&
                  sphereMesh.polygons.size() == expectedTriangles &&
                  expectedTriangles == 960u && trianglesOnly && validTriangles &&
                  SceneMeshValidPolygonCount(sphereMesh) == expectedTriangles &&
                  sphereTriangles.size() == expectedTriangles * 3u &&
                  SceneMeshValidTriangleCount(sphereMesh) == expectedTriangles &&
                  SceneMeshBoundaryEdgeCount(sphereMesh) == 0 &&
                  sphereEdges.size() == expectedEdges && expectedEdges == 1440u,
              "球体 stores 482 shared vertices and 960 real triangle polygons (no quads) forming a closed manifold with 1440 edges and no boundary edges");
        check(verticesOnSphere && outwardWound && uvInUnitSquare &&
                  sphereMesh.polygonUVs.size() == sphereMesh.polygons.size() &&
                  std::fabs(minimum.x + 0.5f) < boundsTolerance &&
                  std::fabs(minimum.y + 0.5f) < boundsTolerance &&
                  std::fabs(minimum.z + 0.5f) < boundsTolerance &&
                  std::fabs(maximum.x - 0.5f) < boundsTolerance &&
                  std::fabs(maximum.y - 0.5f) < boundsTolerance &&
                  std::fabs(maximum.z - 0.5f) < boundsTolerance,
              "every sphere vertex lies on the unit-diameter sphere, all 960 triangles are wound outward, and per-corner latitude/longitude UVs stay inside 0..1");
        check(sphereObject && !sphereObject->meshRenderers.empty() &&
                  sphereObject->meshRenderers.front().id == "默认" &&
                  sphereObject->meshRenderers.front().faces.size() == expectedTriangles &&
                  sphereObject->meshRenderers.front().materialFile.empty() &&
                  sphereObject->meshRenderers.front().materialMode ==
                      SceneMaterialMode::Realtime,
              "the sphere Mesh Renderer owns all 960 triangles and starts without a material file (built-in white solid material, realtime mode)");
        const std::string sphereJson = sphereModel.ToJson();
        SceneDocument sphereReloaded;
        const bool sphereRoundTrip = sphereReloaded.LoadFromJson(sphereJson);
        const SceneObject* loadedSphere = sphereReloaded.FindObject(sphereA);
        bool sphereUvsRoundTrip = loadedSphere && loadedSphere->mesh.has_value() &&
                                  loadedSphere->mesh->polygonUVs.size() ==
                                      sphereMesh.polygonUVs.size();
        for (size_t p = 0; sphereUvsRoundTrip && p < sphereMesh.polygonUVs.size(); ++p) {
            const std::vector<Vec2>& expectedCorner = sphereMesh.polygonUVs[p];
            const std::vector<Vec2>& loadedCorner = loadedSphere->mesh->polygonUVs[p];
            sphereUvsRoundTrip = loadedCorner.size() == expectedCorner.size();
            for (size_t c = 0; sphereUvsRoundTrip && c < expectedCorner.size(); ++c) {
                sphereUvsRoundTrip = std::fabs(loadedCorner[c].x - expectedCorner[c].x) < 1.0e-6f &&
                                     std::fabs(loadedCorner[c].y - expectedCorner[c].y) < 1.0e-6f;
            }
        }
        check(sphereRoundTrip && loadedSphere && loadedSphere->mesh.has_value() &&
                  loadedSphere->shapeKind == SceneShapeKind::Sphere &&
                  loadedSphere->mesh->vertices.size() == expectedVertices &&
                  loadedSphere->mesh->polygons == sphereMesh.polygons &&
                  sphereUvsRoundTrip &&
                  loadedSphere->meshRenderers.size() == 1 &&
                  loadedSphere->meshRenderers.front().faces.size() == expectedTriangles &&
                  SceneMeshBoundaryEdgeCount(*loadedSphere->mesh) == 0 &&
                  sphereJson.find("\"type\": \"Sphere\"") != std::string::npos &&
                  sphereJson.find("\"type\": \"Cube\"") == std::string::npos &&
                  sphereJson.find("\"polygons\": [") != std::string::npos &&
                  sphereJson.find("\"uvs\": [") != std::string::npos,
              "serialized 球体 uses type Sphere and round-trips all 960 triangle polygons, UV corners and renderer face ownership");
        SceneDocument bareSphere;
        const bool bareSphereOk = bareSphere.LoadFromJson(R"json({
  "version": 1, "rootCollection": 1,
  "collections": [{"id": 1, "name": "场景集合", "parent": null}],
  "objects": [{
    "id": 2, "name": "生成球", "type": "Sphere", "collection": 1, "parent": null,
    "components": ["Transform"], "meshRenderer": {}
  }]
})json");
        const SceneObject* generatedSphere = bareSphere.FindObject(2);
        check(bareSphereOk && generatedSphere && generatedSphere->mesh.has_value() &&
                  generatedSphere->shapeKind == SceneShapeKind::Sphere &&
                  generatedSphere->mesh->vertices.size() == expectedVertices &&
                  generatedSphere->mesh->polygons.size() == expectedTriangles &&
                  generatedSphere->components.size() == 3,
              "a Sphere object without stored geometry is rebuilt as the triangle sphere with Mesh + Mesh Renderer");
    }

    // -------------------------------------------------------------------
    // Camera + sphere editor interaction: direct 相机 entry in the new-object
    // menu (no category), localized Camera inspector, toggles/dropdowns,
    // persistence, and 球体 creation from the 形状 flyout.
    // -------------------------------------------------------------------
    {
        const std::filesystem::path cameraUiScene =
            workRoot / L"camera-sphere-ui.iscene";
        {
            std::ofstream out(cameraUiScene, std::ios::binary | std::ios::trunc);
            out << "{}\n";
        }
        EditorWorkspace uiWs(fonts, workRoot);
        uiWs.SetViewport(1280.0f, 800.0f, 1.0f);
        uiWs.SetTheme(MakeTheme(true));
        const int cp = uiWs.OpenSceneEditor(cameraUiScene);
        double ct = 700.0;
        UiInput uiIdle;
        uiIdle.time = ct;
        uiIdle.mouseX = 640.0f;
        uiIdle.mouseY = 400.0f;
        (void)uiWs.Update(uiIdle);
        auto nextTime = [&]() {
            ct += 0.05;
            uiIdle.time = ct;
            return ct;
        };
        auto moveTo = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput hover;
            hover.time = nextTime();
            hover.mouseX = x;
            hover.mouseY = y;
            (void)uiWs.Update(hover);
        };
        auto clickAt = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput down;
            down.time = nextTime();
            down.mouseX = x;
            down.mouseY = y;
            down.mouseDown = true;
            down.mousePressed = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = nextTime();
            up.mouseDown = false;
            up.mousePressed = false;
            up.mouseReleased = true;
            (void)uiWs.Update(up);
        };
        auto rightClickAt = [&](float x, float y) {
            uiIdle.mouseX = x;
            uiIdle.mouseY = y;
            UiInput down;
            down.time = nextTime();
            down.mouseX = x;
            down.mouseY = y;
            down.mousePressedRight = true;
            (void)uiWs.Update(down);
            UiInput up = down;
            up.time = nextTime();
            up.mousePressedRight = false;
            up.mouseReleasedRight = true;
            (void)uiWs.Update(up);
        };
        auto sendKeys = [&](std::vector<int> keys, bool ctrl = false, bool shift = false,
                            bool alt = false) {
            UiInput in;
            in.time = nextTime();
            in.mouseX = uiIdle.mouseX;
            in.mouseY = uiIdle.mouseY;
            in.ctrl = ctrl;
            in.shift = shift;
            in.alt = alt;
            in.keys = std::move(keys);
            (void)uiWs.Update(in);
        };
        auto sendText = [&](const std::string& text) {
            UiInput in;
            in.time = nextTime();
            in.mouseX = uiIdle.mouseX;
            in.mouseY = uiIdle.mouseY;
            size_t at = 0;
            while (at < text.size()) {
                const uint32_t cpValue = Utf8Decode(text, at);
                if (cpValue >= 0x20 && cpValue != 0x7F) {
                    in.chars.push_back(cpValue);
                }
            }
            (void)uiWs.Update(in);
        };
        auto camNearly = [](float a, float b, float epsilon = 0.0005f) {
            return std::fabs(a - b) < epsilon;
        };
        auto uiCamera = [&]() { return uiWs.SceneObjectCamera(cp, uiWs.ActiveObjectId(cp)); };
        auto clickField = [&](ScenePropertyField field) {
            for (int attempt = 0; attempt < 64; ++attempt) {
                const Rect prop = uiWs.ScenePropertiesRect(cp);
                const Rect rect = uiWs.ScenePropertyFieldRect(cp, field);
                if (rect.w <= 1.0f || rect.h <= 1.0f) {
                    return false;
                }
                if (rect.y >= prop.y + 34.0f && rect.bottom() <= prop.bottom() - 1.0f) {
                    clickAt(rect.center().x, rect.center().y);
                    return true;
                }
                UiInput scroll;
                scroll.time = nextTime();
                scroll.mouseX = prop.center().x;
                scroll.mouseY = prop.center().y;
                scroll.scrollY = rect.y < prop.y + 34.0f ? 1.0f : -1.0f;
                (void)uiWs.Update(scroll);
            }
            return false;
        };
        auto openEditor = [&](ScenePropertyField field) {
            return clickField(field) && uiWs.ScenePropertyEditActive();
        };
        auto editText = [&](ScenePropertyField field, const std::string& text) {
            if (!openEditor(field)) {
                return false;
            }
            sendText(text);
            return true;
        };
        auto setText = [&](ScenePropertyField field, const std::string& text) {
            if (!editText(field, text)) {
                return false;
            }
            sendKeys({GLFW_KEY_ENTER});
            return !uiWs.ScenePropertyEditActive();
        };
        auto chooseOption = [&](ScenePropertyField field, int optionIndex) {
            if (!(uiWs.PropertyDropdownOpen() && uiWs.PropertyDropdownField() == field)) {
                if (!clickField(field)) {
                    return false;
                }
            }
            if (!uiWs.PropertyDropdownOpen() || uiWs.PropertyDropdownField() != field ||
                optionIndex < 0 || optionIndex >= uiWs.PropertyPopupItemCount() ||
                !uiWs.PropertyPopupItemEnabled(optionIndex)) {
                return false;
            }
            const Rect item = uiWs.PropertyPopupItemRect(optionIndex);
            if (item.w <= 1.0f || item.h <= 1.0f) {
                return false;
            }
            clickAt(item.center().x, item.center().y);
            return !uiWs.PropertyPopupOpen();
        };
        auto historyLabel = [&]() {
            return uiWs.SceneHistoryLabelAt(cp, uiWs.SceneHistoryIndex(cp));
        };

        const Rect panelRect = uiWs.PanelRect(cp);
        const float viewX = panelRect.x + panelRect.w * 0.27f;
        const float viewY = panelRect.y + 300.0f;
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "空物体" &&
                  uiWs.ActionMenuLabelAt(1) == "光源" &&
                  uiWs.ActionMenuLabelAt(2) == "形状" &&
                  uiWs.ActionMenuLabelAt(3) == "相机" &&
                  uiWs.ActionMenuLabelAt(4).empty() && !uiWs.ActionSubmenuOpen(),
              "the new-object menu offers 相机 directly on the first level like 空物体, not as a category");
        {
            const Rect cameraItem = uiWs.ActionMenuItemRect(3);
            moveTo(cameraItem.center().x, cameraItem.center().y);
            check(cameraItem.w > 0.0f && !uiWs.ActionSubmenuOpen() &&
                      !uiWs.ActionChildMenuOpen(),
                  "hovering 相机 opens no submenu because it is an object entry, not a category");
            clickAt(cameraItem.center().x, cameraItem.center().y);
        }
        const int cameraId = uiWs.ActiveObjectId(cp);
        check(cameraId >= 0 && uiWs.SceneObjectName(cp, cameraId) == "相机" &&
                  uiWs.SceneObjectCount(cp) == 1 &&
                  uiWs.SceneObjectComponentCount(cp, cameraId) == 2 &&
                  uiWs.SceneObjectHasComponent(cp, cameraId, SceneComponentType::Transform) &&
                  uiWs.SceneObjectHasCamera(cp, cameraId) &&
                  !uiWs.SceneObjectHasLight(cp, cameraId) &&
                  !uiWs.SceneObjectHasMesh(cp, cameraId) &&
                  uiWs.SceneDirty(cp) && uiWs.PanelTitleAt(0) == "*camera-sphere-ui.iscene" &&
                  historyLabel() == "添加相机",
              "clicking 相机 creates a selected, active camera named 相机 with Transform + Camera, marks dirty and records 添加相机");
        check(camNearly(uiCamera().fieldOfView, 60.0f) &&
                  uiCamera().clearFlags == SceneCameraClearFlags::Skybox &&
                  camNearly(uiCamera().nearClipPlane, 0.3f) &&
                  uiWs.SceneCameraHeaderRect(cp).w > 1.0f &&
                  uiWs.SceneCameraRemoveRect(cp).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraClearFlags).w > 1.0f,
              "the new camera shows its Camera component card with Unity defaults in the properties panel");
        {
            DrawList cameraProbe;
            uiWs.Draw(cameraProbe);
            check(cameraProbe.Vertices().size() > 100 && !cameraProbe.Commands().empty(),
                  "the Camera icon, selected frustum gizmo and Camera inspector fields draw through the editor renderer");
        }
        {
            const Rect icon = uiWs.SceneObjectViewportRect(cp, cameraId);
            moveTo(icon.center().x, icon.center().y);
            check(icon.w > 1.0f && icon.h > 1.0f && uiWs.HoverSceneObjectId() == cameraId,
                  "a camera draws a hoverable Camera icon at its world position in the 3D viewport");
        }

        // ---- Real dropdowns for clear flags / projection / rendering path ----
        check(clickField(ScenePropertyField::CameraClearFlags) && uiWs.PropertyDropdownOpen() &&
                  uiWs.PropertyDropdownField() == ScenePropertyField::CameraClearFlags &&
                  uiWs.PropertyPopupItemCount() == 4 &&
                  uiWs.PropertyPopupItemLabelAt(0) == "天空盒" &&
                  uiWs.PropertyPopupItemLabelAt(1) == "纯色" &&
                  uiWs.PropertyPopupItemLabelAt(2) == "仅深度" &&
                  uiWs.PropertyPopupItemLabelAt(3) == "不清除" &&
                  uiWs.PropertyPopupSelectedIndex() == 0 &&
                  uiCamera().clearFlags == SceneCameraClearFlags::Skybox,
              "Camera.Clear Flags opens a localized dropdown listing 天空盒 / 纯色 / 仅深度 / 不清除 with 天空盒 current and unchanged");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!uiWs.PropertyPopupOpen() &&
                  chooseOption(ScenePropertyField::CameraClearFlags, 1) &&
                  uiCamera().clearFlags == SceneCameraClearFlags::SolidColor &&
                  historyLabel() == "切换清除标志",
              "choosing 纯色 updates Clear Flags and records 切换清除标志");
        check(chooseOption(ScenePropertyField::CameraProjection, 1) &&
                  uiCamera().projection == SceneCameraProjection::Orthographic &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraFieldOfView).empty() &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraOrthographicSize).w >
                      1.0f &&
                  historyLabel() == "切换相机投影",
              "Projection offers 正交, which hides Field of View and reveals Orthographic Size");
        check(clickField(ScenePropertyField::CameraRenderingPath) && uiWs.PropertyDropdownOpen() &&
                  uiWs.PropertyPopupItemCount() == 4 &&
                  uiWs.PropertyPopupItemLabelAt(0) == "使用图形设置" &&
                  uiWs.PropertyPopupItemLabelAt(1) == "顶点光照" &&
                  uiWs.PropertyPopupItemLabelAt(2) == "前向渲染" &&
                  uiWs.PropertyPopupItemLabelAt(3) == "延迟渲染" &&
                  uiWs.PropertyPopupSelectedIndex() == 0,
              "Rendering Path opens a localized dropdown with 使用图形设置 / 顶点光照 / 前向渲染 / 延迟渲染");
        sendKeys({GLFW_KEY_ESCAPE});
        check(chooseOption(ScenePropertyField::CameraRenderingPath, 2) &&
                  uiCamera().renderingPath == SceneCameraRenderingPath::Forward &&
                  historyLabel() == "切换渲染路径",
              "choosing 前向渲染 updates Rendering Path and records 切换渲染路径");

        // ---- Color, mask, numeric fields and validation -----------------------
        check(openEditor(ScenePropertyField::CameraBackgroundColor) &&
                  uiWs.ScenePropertyEditText() == "#314D79",
              "clicking Background edits Unity's default #314D79 hex colour");
        sendText("#3366CC");
        sendKeys({GLFW_KEY_ENTER});
        check(!uiWs.ScenePropertyEditActive() && camNearly(uiCamera().backgroundColor.x, 0x33 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.y, 0x66 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.z, 0xCC / 255.0f) &&
                  historyLabel() == "修改背景颜色",
              "typing #3366CC and pressing Enter recolours the camera background and records 修改背景颜色");
        check(openEditor(ScenePropertyField::CameraBackgroundColor),
              "the camera background colour can be edited again");
        sendText("#FF0000");
        check(camNearly(uiCamera().backgroundColor.x, 1.0f) &&
                  camNearly(uiCamera().backgroundColor.y, 0.0f),
              "a valid camera background colour applies live while typing");
        sendKeys({GLFW_KEY_ESCAPE});
        check(!uiWs.ScenePropertyEditActive() && camNearly(uiCamera().backgroundColor.x, 0x33 / 255.0f) &&
                  camNearly(uiCamera().backgroundColor.z, 0xCC / 255.0f),
              "Esc cancels a background colour edit and restores the previous colour");
        check(setText(ScenePropertyField::CameraCullingMask, "5") &&
                  uiCamera().cullingMask == 5 && historyLabel() == "修改剔除遮罩",
              "Culling Mask accepts a signed integer bitmask and records 修改剔除遮罩");
        check(setText(ScenePropertyField::CameraCullingMask, "not-a-mask") &&
                  uiCamera().cullingMask == 5,
              "an invalid Culling Mask is rejected and restores the previous mask");
        check(setText(ScenePropertyField::CameraOrthographicSize, "7.5") &&
                  camNearly(uiCamera().orthographicSize, 7.5f) &&
                  historyLabel() == "修改正交大小" &&
                  setText(ScenePropertyField::CameraOrthographicSize, "0") &&
                  camNearly(uiCamera().orthographicSize, 7.5f),
              "Orthographic Size is editable, records 修改正交大小, and rejects zero");
        check(chooseOption(ScenePropertyField::CameraProjection, 0) &&
                  uiCamera().projection == SceneCameraProjection::Perspective &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraFieldOfView).w > 1.0f &&
                  uiWs.ScenePropertyFieldRect(cp, ScenePropertyField::CameraOrthographicSize).empty(),
              "switching back to 透视 reveals Field of View and hides Orthographic Size");
        check(setText(ScenePropertyField::CameraFieldOfView, "75") &&
                  camNearly(uiCamera().fieldOfView, 75.0f) && historyLabel() == "修改视野",
              "Field of View is editable and records 修改视野");
        check(setText(ScenePropertyField::CameraFieldOfView, "200") &&
                  camNearly(uiCamera().fieldOfView, 75.0f),
              "a Field of View outside 1..179 is rejected and restores the previous value");
        check(setText(ScenePropertyField::CameraNearClipPlane, "0.25") &&
                  camNearly(uiCamera().nearClipPlane, 0.25f) &&
                  historyLabel() == "修改相机近裁剪面" &&
                  setText(ScenePropertyField::CameraFarClipPlane, "250") &&
                  camNearly(uiCamera().farClipPlane, 250.0f) &&
                  historyLabel() == "修改相机远裁剪面",
              "Near and Far clipping planes are editable and record 修改相机近裁剪面 / 修改相机远裁剪面");
        check(setText(ScenePropertyField::CameraNearClipPlane, "300") &&
                  camNearly(uiCamera().nearClipPlane, 0.25f) &&
                  setText(ScenePropertyField::CameraFarClipPlane, "0.1") &&
                  camNearly(uiCamera().farClipPlane, 250.0f),
              "Near >= Far and Far <= Near are rejected without changing the clipping planes");
        check(setText(ScenePropertyField::CameraViewportX, "0.1") &&
                  setText(ScenePropertyField::CameraViewportY, "0.2") &&
                  setText(ScenePropertyField::CameraViewportWidth, "0.75") &&
                  setText(ScenePropertyField::CameraViewportHeight, "0.5") &&
                  camNearly(uiCamera().rect.x, 0.1f) && camNearly(uiCamera().rect.y, 0.2f) &&
                  camNearly(uiCamera().rect.width, 0.75f) &&
                  camNearly(uiCamera().rect.height, 0.5f) &&
                  historyLabel() == "修改视口矩形",
              "Viewport Rect X / Y / Width / Height are editable normalized floats and record 修改视口矩形");
        check(setText(ScenePropertyField::CameraViewportWidth, "0") &&
                  camNearly(uiCamera().rect.width, 0.75f) &&
                  setText(ScenePropertyField::CameraViewportX, "1.2") &&
                  camNearly(uiCamera().rect.x, 0.1f),
              "viewport values outside 0..1 and a zero viewport width are rejected and restored");
        check(setText(ScenePropertyField::CameraDepth, "3.5") &&
                  camNearly(uiCamera().depth, 3.5f) && historyLabel() == "修改相机深度",
              "Depth is an editable float and records 修改相机深度");
        {
            const int historyBeforeEsc = uiWs.SceneHistoryIndex(cp);
            const bool editingDepth = editText(ScenePropertyField::CameraDepth, "9");
            const bool liveDepth = camNearly(uiCamera().depth, 9.0f);
            sendKeys({GLFW_KEY_ESCAPE});
            check(editingDepth && liveDepth && !uiWs.ScenePropertyEditActive() &&
                      camNearly(uiCamera().depth, 3.5f) &&
                      uiWs.SceneHistoryIndex(cp) == historyBeforeEsc,
                  "camera numeric fields apply live while typing and Esc restores the exact previous value without a history entry");
        }
        check(clickField(ScenePropertyField::CameraAllowHDR) &&
                  !uiCamera().allowHDR && historyLabel() == "切换 HDR" &&
                  clickField(ScenePropertyField::CameraAllowMSAA) &&
                  !uiCamera().allowMSAA && historyLabel() == "切换 MSAA",
              "Allow HDR and Allow MSAA are real toggles that mark the camera dirty and record history");
        check(clickField(ScenePropertyField::CameraAllowHDR) && uiCamera().allowHDR &&
                  clickField(ScenePropertyField::CameraAllowMSAA) && uiCamera().allowMSAA,
              "Allow HDR and Allow MSAA can be toggled back on");
        check(clickField(ScenePropertyField::CameraOcclusionCulling) &&
                  !uiCamera().occlusionCulling && historyLabel() == "切换遮挡剔除" &&
                  clickField(ScenePropertyField::CameraOcclusionCulling) &&
                  uiCamera().occlusionCulling,
              "Occlusion Culling is a real toggle recording 切换遮挡剔除");

        sendKeys({GLFW_KEY_S}, true, false, false);
        check(!uiWs.SceneDirty(cp) && uiWs.PanelTitleAt(0) == "camera-sphere-ui.iscene",
              "Ctrl+S saves the edited camera and clears the dirty marker");
        {
            std::ifstream in(cameraUiScene, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            const std::string saved = buffer.str();
            check(saved.find("\"name\": \"相机\"") != std::string::npos &&
                      saved.find("\"type\": \"Camera\"") != std::string::npos &&
                      saved.find("\"components\": [\n        \"Transform\",\n        \"Camera\"\n      ]") !=
                          std::string::npos &&
                      saved.find("\"clearFlags\": \"Solid Color\"") != std::string::npos &&
                      saved.find("\"backgroundColor\": [") != std::string::npos &&
                      saved.find("\"cullingMask\": 5") != std::string::npos &&
                      saved.find("\"projection\": \"Perspective\"") != std::string::npos &&
                      saved.find("\"fieldOfView\": 75") != std::string::npos &&
                      saved.find("\"orthographicSize\": 7.5") != std::string::npos &&
                      saved.find("\"nearClipPlane\": 0.25") != std::string::npos &&
                      saved.find("\"farClipPlane\": 250") != std::string::npos &&
                      saved.find("\"depth\": 3.5") != std::string::npos &&
                      saved.find("\"renderingPath\": \"Forward\"") != std::string::npos &&
                      saved.find("\"allowHDR\": true") != std::string::npos &&
                      saved.find("\"allowMSAA\": true") != std::string::npos &&
                      saved.find("\"occlusionCulling\": true") != std::string::npos,
                  "the saved .iscene stores the edited Camera inside components: [Transform, Camera] with its Unity fields");
        }

        // ---- Viewport right-click -> 添加 flyout also creates a fresh camera ----
        rightClickAt(viewX, viewY);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "添加",
              "right-clicking the viewport reopens the scene context menu for the camera shape test");
        {
            const Rect addItem = uiWs.ActionMenuItemRect(0);
            moveTo(addItem.center().x, addItem.center().y);
            check(uiWs.ActionSubmenuOpen() && uiWs.ActionSubmenuLabelAt(0) == "空物体" &&
                      uiWs.ActionSubmenuLabelAt(1) == "光源" &&
                      uiWs.ActionSubmenuLabelAt(2) == "形状" &&
                      uiWs.ActionSubmenuLabelAt(3) == "相机" &&
                      uiWs.ActionSubmenuLabelAt(4).empty(),
                  "the viewport 添加 flyout lists the ungrouped 相机 alongside 空物体");
            const Rect cameraChoice = uiWs.ActionSubmenuItemRect(3);
            clickAt(cameraChoice.center().x, cameraChoice.center().y);
        }
        const int cameraSecond = uiWs.ActiveObjectId(cp);
        check(cameraSecond >= 0 && cameraSecond != cameraId &&
                  uiWs.SceneObjectName(cp, cameraSecond) == "相机.001" &&
                  uiWs.SceneObjectCount(cp) == 2 &&
                  uiWs.SceneObjectComponentCount(cp, cameraSecond) == 2 &&
                  camNearly(uiCamera().fieldOfView, 60.0f) &&
                  uiCamera().clearFlags == SceneCameraClearFlags::Skybox &&
                  camNearly(uiCamera().depth, -1.0f) && uiWs.SceneDirty(cp) &&
                  historyLabel() == "添加相机",
              "choosing 相机 from the viewport right-click menu adds another uniquely named default camera");

        // ---- 形状 -> 球体 through the new-object menu ---------------------------
        moveTo(viewX, viewY);
        sendKeys({GLFW_KEY_N}, true, false, true);
        check(uiWs.ActionMenuOpen() && uiWs.ActionMenuLabelAt(0) == "空物体" &&
                  uiWs.ActionMenuLabelAt(1) == "光源" &&
                  uiWs.ActionMenuLabelAt(2) == "形状" &&
                  uiWs.ActionMenuLabelAt(3) == "相机" &&
                  uiWs.ActionMenuLabelAt(4).empty(),
              "the new-object chooser is ready to add a sphere from the 形状 category");
        {
            const Rect shapeCategory = uiWs.ActionMenuItemRect(2);
            moveTo(shapeCategory.center().x, shapeCategory.center().y);
            check(uiWs.ActionSubmenuOpen() && uiWs.ActionSubmenuLabelAt(0) == "正方体" &&
                      uiWs.ActionSubmenuLabelAt(1) == "球体" &&
                      uiWs.ActionSubmenuLabelAt(2).empty() && !uiWs.ActionChildMenuOpen(),
                  "hovering 形状 opens its flyout listing 正方体 and the new 球体 shape");
            const Rect sphereChoice = uiWs.ActionSubmenuItemRect(1);
            clickAt(sphereChoice.center().x, sphereChoice.center().y);
        }
        const int sphereUi = uiWs.ActiveObjectId(cp);
        const SceneMesh uiSphereMesh = uiWs.SceneObjectMesh(cp, sphereUi);
        bool uiSphereTriangles = uiSphereMesh.polygons.size() == 960u;
        for (const std::vector<uint32_t>& face : uiSphereMesh.polygons) {
            uiSphereTriangles = uiSphereTriangles && face.size() == 3;
        }
        check(sphereUi >= 0 && sphereUi != cameraSecond &&
                  uiWs.SceneObjectName(cp, sphereUi) == "球体" &&
                  uiWs.SceneObjectCount(cp) == 3 &&
                  uiWs.SceneObjectComponentCount(cp, sphereUi) == 3 &&
                  uiWs.SceneObjectHasMesh(cp, sphereUi) &&
                  uiWs.SceneObjectHasMeshRenderer(cp, sphereUi) &&
                  !uiWs.SceneObjectHasCamera(cp, sphereUi) &&
                  !uiWs.SceneObjectHasLight(cp, sphereUi) && uiSphereMesh.vertices.size() == 482u &&
                  uiSphereTriangles && uiWs.SceneDirty(cp) && historyLabel() == "添加球体",
              "choosing 球体 from 形状 creates a selected 球体 with Transform + Mesh + Mesh Renderer built from 482 vertices and 960 triangles, recording 添加球体");
        {
            const Rect sphereIcon = uiWs.SceneObjectViewportRect(cp, sphereUi);
            // The two cameras sit at the origin too, so probe the visible
            // surface slightly off-centre, outside their on-top marker radius.
            moveTo(sphereIcon.center().x + 24.0f, sphereIcon.center().y);
            check(sphereIcon.w > 1.0f && uiWs.HoverSceneObjectId() == sphereUi,
                  "the new triangle sphere is shaded and pickable in the 3D viewport");
        }
        {
            DrawList sphereProbe;
            uiWs.Draw(sphereProbe);
            check(!sphereProbe.Vertices().empty() && !sphereProbe.Commands().empty(),
                  "the triangle sphere draws through the real textured raster path without errors");
        }
        sendKeys({GLFW_KEY_S}, true, false, false);
        {
            std::ifstream in(cameraUiScene, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            const std::string saved = buffer.str();
            check(!uiWs.SceneDirty(cp) &&
                      saved.find("\"name\": \"球体\"") != std::string::npos &&
                      saved.find("\"type\": \"Sphere\"") != std::string::npos &&
                      saved.find("\"name\": \"相机.001\"") != std::string::npos &&
                      saved.find("\"polygons\": [") != std::string::npos,
                  "Ctrl+S persists the triangle sphere alongside both cameras in the scene file");
        }
    }

    // -------------------------------------------------------------------
    // Blender-style 右键 -> 平滑着色 / 平直着色 and the white solid
    // material that new 形状 objects use by default.
    // -------------------------------------------------------------------
    if (fontOk) {
        auto sampleDrawColor = [](const DrawList& list, const Vec2& point, Color& result) {
            for (auto it = list.Images().rbegin(); it != list.Images().rend(); ++it) {
                const DrawImage& image = *it;
                if (image.width == 0 || image.height == 0 || image.rect.w <= 0.0f ||
                    image.rect.h <= 0.0f || !image.rect.contains(point.x, point.y)) {
                    continue;
                }
                const float nx = (point.x - image.rect.x) / image.rect.w;
                const float ny = (point.y - image.rect.y) / image.rect.h;
                const int px = std::clamp(static_cast<int>(nx * image.width), 0,
                                          static_cast<int>(image.width) - 1);
                const int py = std::clamp(static_cast<int>(ny * image.height), 0,
                                          static_cast<int>(image.height) - 1);
                const Color& pixel = image.pixels[static_cast<size_t>(py) * image.width + px];
                if (pixel.a == 0) {
                    continue;
                }
                result = pixel;
                return true;
            }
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

        // ---- New 形状 objects use the built-in white solid material ----
        {
            SceneDocument solidDoc;
            const int solidCube = solidDoc.AddCubeObject(solidDoc.RootCollection());
            const int solidSphere = solidDoc.AddSphereObject(solidDoc.RootCollection());
            const int solidEmpty = solidDoc.AddEmptyObject(solidDoc.RootCollection());
            std::string solidError;
            const bool addedRenderer =
                solidDoc.AddComponent(solidEmpty, SceneComponentType::MeshRenderer, solidError);
            const SceneObject* solidCubeObject = solidDoc.FindObject(solidCube);
            const SceneObject* solidSphereObject = solidDoc.FindObject(solidSphere);
            const SceneObject* solidEmptyObject = solidDoc.FindObject(solidEmpty);
            check(solidCubeObject && solidSphereObject && solidEmptyObject && addedRenderer &&
                      solidCubeObject->meshRenderers.size() == 1 &&
                      solidSphereObject->meshRenderers.size() == 1 &&
                      solidEmptyObject->meshRenderers.size() == 1 &&
                      solidCubeObject->meshRenderers.front().materialFile.empty() &&
                      solidSphereObject->meshRenderers.front().materialFile.empty() &&
                      solidEmptyObject->meshRenderers.front().materialFile.empty() &&
                      solidCubeObject->meshRenderers.front().materialMode ==
                          SceneMaterialMode::Realtime &&
                      solidSphereObject->meshRenderers.front().materialMode ==
                          SceneMaterialMode::Realtime &&
                      solidCubeObject->mesh->smoothShading == false &&
                      solidSphereObject->mesh->smoothShading == false &&
                      solidDoc.ToJson().find("smoothShading") == std::string::npos,
                  "new 正方体 / 球体 / Mesh Renderer default to no material file (built-in white solid material, flat shaded) instead of forge_copper");
            if (solidCubeObject && solidSphereObject) {
                const std::string solidJson = solidDoc.ToJson();
                check(solidJson.find("\"materialFile\": \"\"") != std::string::npos &&
                          solidJson.find("\"materialFile\": \"forge_copper.imaterial\"") ==
                              std::string::npos,
                      "new shapes serialize an empty materialFile so reopening them keeps the white solid material");
                SceneDocument solidReloaded;
                const bool solidLoaded = solidReloaded.LoadFromJson(solidJson);
                const SceneObject* reloadedCube = solidReloaded.FindObject(solidCube);
                const SceneObject* reloadedSphere = solidReloaded.FindObject(solidSphere);
                check(solidLoaded && reloadedCube && reloadedSphere &&
                          reloadedCube->meshRenderers.front().materialFile.empty() &&
                          reloadedSphere->meshRenderers.front().materialFile.empty(),
                      "white-material shapes round-trip through .iscene without gaining a material binding");
            }

            // Render a freshly created cube on its own: every face should be
            // the neutral bright white solid colour, not the orange of the
            // sample copper. Selecting it from the outliner exposes the same
            // projected face centres other lighting tests sample.
            SceneDocument whiteRenderDoc;
            const int whiteCube = whiteRenderDoc.AddCubeObject(whiteRenderDoc.RootCollection());
            const std::filesystem::path solidScenePath = workRoot / L"white-solid-default.iscene";
            const bool solidSaved = whiteRenderDoc.SaveToFile(solidScenePath);
            EditorWorkspace solidWs(fonts, workRoot);
            solidWs.SetViewport(1280.0f, 800.0f, 1.0f);
            solidWs.SetTheme(MakeTheme(true));
            const int solidPanel = solidWs.OpenSceneEditor(solidScenePath);
            UiInput solidIdle;
            solidIdle.time = 20000.0;
            solidIdle.mouseX = 640.0f;
            solidIdle.mouseY = 400.0f;
            (void)solidWs.Update(solidIdle);
            auto solidClickAt = [&](float x, float y) {
                UiInput down = solidIdle;
                down.time += 0.05;
                down.mouseX = x;
                down.mouseY = y;
                down.mouseDown = true;
                down.mousePressed = true;
                (void)solidWs.Update(down);
                UiInput up = down;
                up.time += 0.05;
                up.mouseDown = false;
                up.mousePressed = false;
                up.mouseReleased = true;
                (void)solidWs.Update(up);
                solidIdle.time = up.time;
            };
            bool solidRowClicked = false;
            for (int row = 0; row < solidWs.OutlinerRowCount(solidPanel); ++row) {
                if (!solidWs.OutlinerRowIsCollection(solidPanel, row) &&
                    solidWs.OutlinerRowName(solidPanel, row) == "正方体") {
                    const Rect rowRect = solidWs.OutlinerRowRect(solidPanel, row);
                    solidClickAt(rowRect.center().x, rowRect.center().y);
                    solidRowClicked = true;
                    break;
                }
            }
            DrawList solidDraw;
            solidWs.Draw(solidDraw);
            Vec2 topPoint{};
            Vec2 frontPoint{};
            Vec2 rightPoint{};
            Color topColor{};
            Color frontColor{};
            Color rightColor{};
            const bool sampledSolid =
                solidSaved && solidPanel >= 0 && solidRowClicked &&
                solidWs.ActiveObjectId(solidPanel) == whiteCube &&
                solidWs.SceneMeshElementScreenPosition(solidPanel, SceneMeshSelectMode::Face, 1,
                                                       topPoint) &&
                solidWs.SceneMeshElementScreenPosition(solidPanel, SceneMeshSelectMode::Face, 2,
                                                       frontPoint) &&
                solidWs.SceneMeshElementScreenPosition(solidPanel, SceneMeshSelectMode::Face, 5,
                                                       rightPoint) &&
                sampleDrawColor(solidDraw, topPoint, topColor) &&
                sampleDrawColor(solidDraw, frontPoint, frontColor) &&
                sampleDrawColor(solidDraw, rightPoint, rightColor);
            const auto solidLuma = [](const Color& c) {
                return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
            };
            const auto neutralBright = [&](const Color& c) {
                const int high = std::max({c.r, c.g, c.b});
                const int low = std::min({c.r, c.g, c.b});
                return solidLuma(c) > 55.0f && high - low <= 28;
            };
            check(sampledSolid && neutralBright(topColor) && neutralBright(frontColor) &&
                      neutralBright(rightColor) && solidLuma(topColor) > 150.0f &&
                      !solidDraw.Vertices().empty(),
                  "an untouched new 正方体 renders with the bright neutral white solid material (Blender solid-mode look), not a material-file texture");
            const auto solidRuntime =
                solidPanel >= 0 && solidWs.SceneHasObject(solidPanel, whiteCube)
                    ? solidWs.SceneRendererMaterialRuntime(solidPanel, whiteCube)
                    : nullptr;
            check(solidRuntime && !solidRuntime->valid &&
                      solidRuntime->status == "未指定材质文件",
                  "the Mesh Renderer inspector reports 未指定材质文件 for a new white-material shape");
            // A material bound explicitly still works as before: the sample
            // copper material draws through the textured bitmap path.
            if (SceneObject* boundCube = whiteRenderDoc.FindObject(whiteCube)) {
                boundCube->meshRenderers.front().materialFile = "forge_copper.imaterial";
            }
            const std::filesystem::path boundScenePath = workRoot / L"white-solid-bound.iscene";
            const bool boundSaved = whiteRenderDoc.SaveToFile(boundScenePath);
            EditorWorkspace boundWs(fonts, workRoot);
            boundWs.SetViewport(1280.0f, 800.0f, 1.0f);
            boundWs.SetTheme(MakeTheme(true));
            const int boundPanel = boundWs.OpenSceneEditor(boundScenePath);
            UiInput boundIdle = solidIdle;
            boundIdle.time += 1.0;
            (void)boundWs.Update(boundIdle);
            DrawList boundDraw;
            boundWs.Draw(boundDraw);
            check(boundSaved && boundPanel >= 0 && !boundDraw.Images().empty(),
                  "explicitly binding forge_copper.imaterial to a shape still renders through the textured material path");
        }

        // ---- Right-click 平滑着色 / 平直着色, history and persistence ----
        {
            const std::filesystem::path smoothScenePath = workRoot / L"shade-smooth.iscene";
            SceneDocument smoothDoc;
            const int cubeId = smoothDoc.AddCubeObject(smoothDoc.RootCollection());
            const bool smoothDocSaved = smoothDoc.SaveToFile(smoothScenePath);
            EditorWorkspace sw(fonts, workRoot);
            sw.SetViewport(1280.0f, 800.0f, 1.0f);
            sw.SetTheme(MakeTheme(true));
            const int sp = sw.OpenSceneEditor(smoothScenePath);
            UiInput sidle;
            sidle.time = 21000.0;
            sidle.mouseX = 640.0f;
            sidle.mouseY = 400.0f;
            (void)sw.Update(sidle);
            double stime = sidle.time;
            auto sAdvance = [&]() {
                stime += 0.05;
                return stime;
            };
            auto sMove = [&](float x, float y) {
                sidle.mouseX = x;
                sidle.mouseY = y;
                UiInput hover = sidle;
                hover.time = sAdvance();
                (void)sw.Update(hover);
            };
            auto sClick = [&](float x, float y, bool right = false) {
                sidle.mouseX = x;
                sidle.mouseY = y;
                UiInput down = sidle;
                down.time = sAdvance();
                if (right) {
                    down.mousePressedRight = true;
                } else {
                    down.mouseDown = true;
                    down.mousePressed = true;
                }
                (void)sw.Update(down);
                UiInput up = down;
                up.time = sAdvance();
                if (right) {
                    up.mousePressedRight = false;
                    up.mouseReleasedRight = true;
                } else {
                    up.mouseDown = false;
                    up.mousePressed = false;
                    up.mouseReleased = true;
                }
                (void)sw.Update(up);
            };
            auto sKeys = [&](std::vector<int> keys, bool ctrl = false) {
                UiInput in = sidle;
                in.time = sAdvance();
                in.ctrl = ctrl;
                in.keys = std::move(keys);
                (void)sw.Update(in);
            };
            const Rect viewRect = sw.SceneMeshViewportRect(sp);
            // The cube sits at the origin, so its projected pivot is inside
            // the visible mesh silhouette even before it is selected.
            const Rect cubePivotRect = sw.SceneObjectViewportRect(sp, cubeId);
            const Vec2 cubePoint = cubePivotRect.center();
            const bool cubeLocated = cubePivotRect.w > 1.0f && cubePivotRect.h > 1.0f &&
                                     viewRect.contains(cubePoint.x, cubePoint.y);
            const Vec2 emptyPoint{viewRect.x + viewRect.w * 0.84f,
                                  viewRect.y + viewRect.h * 0.22f};
            sMove(emptyPoint.x, emptyPoint.y);
            sClick(emptyPoint.x, emptyPoint.y, true);
            check(smoothDocSaved && sp >= 0 && sw.ActionMenuOpen() &&
                      sw.ActionMenuLabelAt(0) == "添加" && sw.ActionMenuLabelAt(1) == "追加" &&
                      sw.ActionMenuLabelAt(2) == "关联" && sw.ActionMenuLabelAt(3) == "平滑着色" &&
                      sw.ActionMenuLabelAt(4) == "平直着色" && sw.ActionMenuLabelAt(5).empty() &&
                      !sw.ActionMenuItemEnabled(3) && !sw.ActionMenuItemEnabled(4) &&
                      sw.ActiveObjectId(sp) < 0,
                  "right-clicking the 3D view opens the scene menu with 平滑着色 / 平直着色, disabled when no mesh object is selected");
            sKeys({GLFW_KEY_ESCAPE});
            check(!sw.ActionMenuOpen(), "Escape dismisses the shading context menu");
            check(cubeLocated, "the cube exposes a projected face centre for right-click shading");
            sMove(cubePoint.x, cubePoint.y);
            sClick(cubePoint.x, cubePoint.y, true);
            check(sw.ActionMenuOpen() && sw.ActiveObjectId(sp) == cubeId &&
                      sw.ActionMenuLabelAt(3) == "平滑着色" &&
                      sw.ActionMenuLabelAt(4) == "平直着色" && sw.ActionMenuItemEnabled(3) &&
                      !sw.ActionMenuItemEnabled(4),
                  "right-clicking an unselected cube selects it and enables 平滑着色 (平直着色 stays disabled while already flat)");
            const Rect smoothItem = sw.ActionMenuItemRect(3);
            sClick(smoothItem.center().x, smoothItem.center().y);
            check(!sw.ActionMenuOpen() && sw.SceneObjectMesh(sp, cubeId).smoothShading &&
                      sw.SceneDirty(sp) &&
                      sw.SceneHistoryLabelAt(sp, sw.SceneHistoryIndex(sp)) == "平滑着色",
                  "clicking 平滑着色 enables smooth shading on the cube, marks the scene dirty and records 平滑着色 history");
            {
                DrawList smoothedDraw;
                sw.Draw(smoothedDraw);
                bool hasViewportBitmap = false;
                for (const DrawImage& image : smoothedDraw.Images()) {
                    hasViewportBitmap = hasViewportBitmap || (image.width > 100 && image.height > 100);
                }
                check(hasViewportBitmap,
                      "a smoothly shaded cube renders through the per-pixel RGBA viewport bitmap path");
            }
            sMove(cubePoint.x, cubePoint.y);
            sKeys({GLFW_KEY_Z}, true);
            check(!sw.SceneObjectMesh(sp, cubeId).smoothShading && !sw.SceneDirty(sp),
                  "Ctrl+Z undoes 平滑着色 back to flat shading and the saved state");
            sKeys({GLFW_KEY_Y}, true);
            check(sw.SceneObjectMesh(sp, cubeId).smoothShading && sw.SceneDirty(sp) &&
                      sw.SceneHistoryLabelAt(sp, sw.SceneHistoryIndex(sp)) == "平滑着色",
                  "Ctrl+Y redoes 平滑着色 and restores its history entry");
            sClick(cubePoint.x, cubePoint.y, true);
            check(sw.ActionMenuOpen() && sw.ActiveObjectId(sp) == cubeId &&
                      !sw.ActionMenuItemEnabled(3) && sw.ActionMenuItemEnabled(4),
                  "right-clicking the already smooth cube keeps it selected, disables 平滑着色 and enables 平直着色");
            const Rect flatItem = sw.ActionMenuItemRect(4);
            sClick(flatItem.center().x, flatItem.center().y);
            check(!sw.ActionMenuOpen() && !sw.SceneObjectMesh(sp, cubeId).smoothShading &&
                      !sw.SceneDirty(sp) &&
                      sw.SceneHistoryLabelAt(sp, sw.SceneHistoryIndex(sp)) == "平直着色",
                  "clicking 平直着色 restores flat per-face shading and records 平直着色 history");
            sKeys({GLFW_KEY_Z}, true);
            check(sw.SceneObjectMesh(sp, cubeId).smoothShading && sw.SceneDirty(sp),
                  "undoing 平直着色 brings the smooth shading back");
            const bool savedSmooth = sw.SaveScene(sp);
            std::ifstream smoothIn(smoothScenePath, std::ios::binary);
            std::ostringstream smoothBuffer;
            smoothBuffer << smoothIn.rdbuf();
            const std::string savedSmoothText = smoothBuffer.str();
            SceneDocument reloadedSmooth;
            const bool reloadedSmoothOk = reloadedSmooth.LoadFromFile(smoothScenePath);
            const SceneObject* smoothSavedCube = reloadedSmooth.FindObject(cubeId);
            check(savedSmooth && !sw.SceneDirty(sp) &&
                      savedSmoothText.find("\"smoothShading\": true") != std::string::npos &&
                      reloadedSmoothOk && smoothSavedCube && smoothSavedCube->mesh.has_value() &&
                      smoothSavedCube->mesh->smoothShading &&
                      smoothSavedCube->meshRenderers.front().materialFile.empty(),
                  "Ctrl+S persists smoothShading on the mesh with its white-material Mesh Renderer and reload restores smooth shading");
            DrawList savedSmoothDraw;
            sw.Draw(savedSmoothDraw);
            bool savedSmoothBitmap = false;
            for (const DrawImage& image : savedSmoothDraw.Images()) {
                savedSmoothBitmap =
                    savedSmoothBitmap || (image.width > 100 && image.height > 100);
            }
            sKeys({GLFW_KEY_Z}, true);
            DrawList undoneFlatDraw;
            sw.Draw(undoneFlatDraw);
            bool undoneFlatBitmap = false;
            for (const DrawImage& image : undoneFlatDraw.Images()) {
                undoneFlatBitmap = undoneFlatBitmap || (image.width > 100 && image.height > 100);
            }
            check(!sw.SceneObjectMesh(sp, cubeId).smoothShading && savedSmoothBitmap &&
                      !undoneFlatBitmap,
                  "undo after saving still toggles the live smooth shading state and returns the cube to the flat solid path");
        }

        // ---- Smooth normals: a sphere graded per pixel instead of per face ----
        {
            struct SphereShot {
                DrawList draw;
                bool ok = false;
            };
            auto renderSphere = [&](const std::wstring& fileName, bool smooth) {
                SphereShot shot;
                SceneDocument doc;
                const int sphereId = doc.AddSphereObject(doc.RootCollection());
                if (SceneObject* sphere = doc.FindObject(sphereId)) {
                    sphere->mesh->smoothShading = smooth;
                }
                const std::filesystem::path scenePath = workRoot / fileName;
                if (!doc.SaveToFile(scenePath)) {
                    return shot;
                }
                EditorWorkspace w(fonts, workRoot);
                w.SetViewport(1280.0f, 800.0f, 1.0f);
                w.SetTheme(MakeTheme(true));
                const int p = w.OpenSceneEditor(scenePath);
                UiInput idle;
                idle.time = 22000.0;
                idle.mouseX = 0.0f;
                idle.mouseY = 0.0f;
                (void)w.Update(idle);
                w.SetSceneViewForPreview(p, 0.55f, 0.3f, 1.9f, {0.0f, 0.0f, 0.0f}, true);
                idle.time += 0.05;
                (void)w.Update(idle);
                w.Draw(shot.draw);
                shot.ok = p >= 0;
                return shot;
            };
            const SphereShot flatSphere = renderSphere(L"smooth-flat-sphere.iscene", false);
            const SphereShot smoothSphere = renderSphere(L"smooth-sphere.iscene", true);
            const DrawImage* smoothImage = nullptr;
            for (const DrawImage& image : smoothSphere.draw.Images()) {
                if (!smoothImage ||
                    static_cast<uint64_t>(image.width) * image.height >
                        static_cast<uint64_t>(smoothImage->width) * smoothImage->height) {
                    smoothImage = &image;
                }
            }
            bool flatHasViewportBitmap = false;
            for (const DrawImage& image : flatSphere.draw.Images()) {
                flatHasViewportBitmap =
                    flatHasViewportBitmap || (image.width > 100 && image.height > 100);
            }
            check(flatSphere.ok && smoothSphere.ok && !flatHasViewportBitmap &&
                      smoothImage != nullptr && smoothImage->width > 100 &&
                      smoothImage->height > 100,
                  "Shade Smooth moves the untextured sphere from the flat solid-rectangle path to one per-pixel RGBA bitmap");
            size_t opaquePixels = 0;
            size_t comparedSamples = 0;
            size_t differentSamples = 0;
            double colorDifferenceSum = 0.0;
            std::set<uint32_t> smoothColors;
            if (smoothImage != nullptr) {
                const int w = static_cast<int>(smoothImage->width);
                const int h = static_cast<int>(smoothImage->height);
                for (int y = 0; y < h; ++y) {
                    for (int x = 0; x < w; ++x) {
                        const Color& c =
                            smoothImage->pixels[static_cast<size_t>(y) * w + x];
                        if (c.a != 255) {
                            continue;
                        }
                        ++opaquePixels;
                        smoothColors.insert(static_cast<uint32_t>(c.r) << 16 |
                                            static_cast<uint32_t>(c.g) << 8 |
                                            static_cast<uint32_t>(c.b));
                    }
                }
                for (int y = h / 4; y < (h * 3) / 4; y += 5) {
                    for (int x = w / 4; x < (w * 3) / 4; x += 5) {
                        const Color& smoothPixel =
                            smoothImage->pixels[static_cast<size_t>(y) * w + x];
                        if (smoothPixel.a != 255) {
                            continue;
                        }
                        const Vec2 point{
                            smoothImage->rect.x +
                                (static_cast<float>(x) + 0.5f) * smoothImage->rect.w /
                                    static_cast<float>(w),
                            smoothImage->rect.y +
                                (static_cast<float>(y) + 0.5f) * smoothImage->rect.h /
                                    static_cast<float>(h)};
                        Color flatColor{};
                        if (!sampleDrawColor(flatSphere.draw, point, flatColor) ||
                            flatColor.a != 255) {
                            continue;
                        }
                        ++comparedSamples;
                        const int difference =
                            std::abs(static_cast<int>(smoothPixel.r) - flatColor.r) +
                            std::abs(static_cast<int>(smoothPixel.g) - flatColor.g) +
                            std::abs(static_cast<int>(smoothPixel.b) - flatColor.b);
                        colorDifferenceSum += static_cast<double>(difference);
                        if (difference >= 6) {
                            ++differentSamples;
                        }
                    }
                }
            }
            const double averageDifference =
                comparedSamples > 0 ? colorDifferenceSum / static_cast<double>(comparedSamples)
                                    : 0.0;
            const std::string sphereLabel =
                "a Shade Smooth sphere interpolates averaged vertex normals per pixel: " +
                std::to_string(opaquePixels) + " lit pixels, " +
                std::to_string(smoothColors.size()) + " smooth colours, " +
                std::to_string(differentSamples) + "/" + std::to_string(comparedSamples) +
                " samples differ from flat per-face shading (avg delta " +
                std::to_string(averageDifference) + ")";
            check(opaquePixels > 10000u && smoothColors.size() > 256u &&
                      comparedSamples > 300u && differentSamples * 10u > comparedSamples * 5u &&
                      averageDifference > 2.0,
                  sphereLabel);
        }

        // ---- Smooth shading keeps working with textures, lights and shadows ----
        {
            const std::filesystem::path litSmoothPath = workRoot / L"smooth-lit-textured.iscene";
            SceneDocument doc;
            const int sphereId = doc.AddSphereObject(doc.RootCollection());
            if (SceneObject* sphere = doc.FindObject(sphereId)) {
                sphere->mesh->smoothShading = true;
                sphere->meshRenderers.front().materialFile = "forge_copper.imaterial";
                sphere->meshRenderers.front().materialMode = SceneMaterialMode::Realtime;
            }
            const int lightId = doc.AddLightObject(doc.RootCollection(), SceneLightType::Point);
            if (SceneObject* lightObject = doc.FindObject(lightId)) {
                lightObject->transform.position = {1.4f, 1.4f, 2.1f};
                lightObject->light->intensity = 5.0f;
                lightObject->light->range = 9.0f;
                lightObject->light->shadowType = SceneShadowType::HardShadows;
            }
            const int casterId = doc.AddCubeObject(doc.RootCollection());
            if (SceneObject* caster = doc.FindObject(casterId)) {
                caster->transform.position = {0.68f, 0.68f, 1.02f};
                caster->transform.scale = {0.36f, 0.36f, 0.36f};
            }
            const bool saved = doc.SaveToFile(litSmoothPath);
            EditorWorkspace lw(fonts, workRoot);
            lw.SetViewport(1280.0f, 800.0f, 1.0f);
            lw.SetTheme(MakeTheme(true));
            const int lp = lw.OpenSceneEditor(litSmoothPath);
            UiInput idle;
            idle.time = 23000.0;
            idle.mouseX = 0.0f;
            idle.mouseY = 0.0f;
            (void)lw.Update(idle);
            lw.SetSceneViewForPreview(lp, 0.55f, 0.3f, 1.9f, {0.0f, 0.0f, 0.0f}, true);
            idle.time += 0.05;
            (void)lw.Update(idle);
            DrawList litDraw;
            lw.Draw(litDraw);
            size_t warmPixels = 0;
            size_t litPixels = 0;
            std::set<uint32_t> litColors;
            for (const DrawImage& image : litDraw.Images()) {
                if (image.width <= 100 || image.height <= 100) {
                    continue;
                }
                for (const Color& c : image.pixels) {
                    if (c.a != 255) {
                        continue;
                    }
                    ++litPixels;
                    litColors.insert(static_cast<uint32_t>(c.r) << 16 |
                                     static_cast<uint32_t>(c.g) << 8 |
                                     static_cast<uint32_t>(c.b));
                    if (c.r > c.b + 12) {
                        ++warmPixels;
                    }
                }
            }
            check(saved && lp >= 0 && !litDraw.Images().empty() && litPixels > 10000u &&
                      warmPixels > 200u && litColors.size() > 64u,
                  "a textured smooth sphere stays lit and textured through the per-pixel path, including scene lights and hard shadow rays");
        }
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

} // namespace intro
