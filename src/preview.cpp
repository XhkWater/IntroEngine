#include "preview.h"

#include "common.h"
#include "draw.h"
#include "editor_window.h"
#include "font.h"
#include "log.h"
#include "platform.h"
#include "project_store.h"
#include "start_page.h"
#include "theme.h"
#include "vk_context.h"
#include "vk_renderer.h"

#include <GLFW/glfw3.h>

#include <fstream>
#include <functional>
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

    // A 150% DPI render verifies that logical layout, font rasterization and
    // clipping scale correctly on the common Windows laptop configuration.
    renderer.Shutdown();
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
        hiDpiRenderer.Shutdown();
    }

    const int validationErrors = ValidationErrorCount();
    report << "validation errors: " << validationErrors << "\n";
    report << (failures == 0 ? "RESULT PASS\n" : "RESULT FAIL\n");
    report.flush();
    LogInfo("Preview finished with %d failure(s), %d validation error(s)", failures,
            validationErrors);

    renderer.Shutdown();
    vulkan.Shutdown();
    return failures == 0 ? 0 : 2;
}

int RunEditorWindowSmokeTest() {
    if (!glfwInit()) {
        LogError("Editor smoke test: glfwInit failed");
        return 1;
    }
    EditorWindow editor;
    if (!editor.Create("Smoke Test", true, false)) {
        LogError("Editor smoke test: could not create the hidden editor window");
        glfwTerminate();
        return 1;
    }
    const bool stayedHidden =
        glfwGetWindowAttrib(editor.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    for (int i = 0; i < 4; ++i) {
        glfwPollEvents();
    }
    editor.ApplyTheme(false);
    editor.ApplyTheme(true);
    editor.Destroy();
    glfwTerminate();
    LogInfo("Editor placeholder smoke test %s (window remained hidden)",
            stayedHidden ? "passed" : "failed");
    return stayedHidden ? 0 : 1;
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
    std::filesystem::remove_all(tempRoot, ec);
    std::filesystem::create_directories(tempRoot, ec);

    ProjectStore store;
    store.CreatePreviewSamples();
    Project created;
    std::string createError;
    const bool createOk =
        store.CreateProject("测试项目", tempRoot, created, createError);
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
    check(!store.CreateProject("测试项目", tempRoot, duplicate, duplicateError),
          "duplicate project rejected");
    Project invalid;
    std::string invalidError;
    check(!store.CreateProject("bad/name", tempRoot, invalid, invalidError),
          "invalid project name rejected");

    FontAtlas fonts;
    const bool fontOk = fonts.Load();
    check(fontOk, "font load");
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
        createStore.SetDefaultParent(tempRoot);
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
            deleteStore.CreateProject("磁盘删除测试", tempRoot, diskProject, diskCreateError);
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

    const Theme dark = MakeTheme(true);
    const Theme light = MakeTheme(false);
    check(dark.starActive.r == 255 && dark.starActive.g == 255 &&
              dark.starActive.b == 255,
          "dark theme favorite star is white");
    check(light.starActive.r == 0xF5 && light.starActive.g == 0xB3 &&
              light.starActive.b == 0x01,
          "light theme favorite star is yellow");
    check(dark.contentBg.r != light.contentBg.r, "themes differ");

    std::filesystem::remove_all(tempRoot, ec);
    report << (failures == 0 ? "RESULT PASS\n" : "RESULT FAIL\n");
    report.flush();
    LogInfo("Self-test finished with %d failure(s)", failures);
    return failures == 0 ? 0 : 1;
}

} // namespace intro
