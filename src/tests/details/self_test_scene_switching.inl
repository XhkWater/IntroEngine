// Project scene list (项目设置 > 包含场景) and IE::Scene::SwitchTo self-tests.
template <typename Check>
void RunSceneSwitchingSelfTest(const std::filesystem::path& workRoot, FontAtlas& fonts,
                               Check& check) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path project = workRoot / L"scene-switch-project";
    fs::remove_all(project, ec);
    fs::create_directories(project / L"Assets" / L"Scenes", ec);
    fs::create_directories(project / L"Assets" / L"Scripts", ec);

    auto saveScene = [](const fs::path& path, bool sphere, const char* scriptClass) {
        SceneDocument doc;
        const int root = doc.RootCollection();
        if (sphere) {
            (void)doc.AddSphereObject(root);
        } else {
            (void)doc.AddCubeObject(root);
        }
        if (scriptClass != nullptr) {
            const int probe = doc.AddEmptyObject(root);
            doc.FindObject(probe)->name = scriptClass;
            SceneScriptInstance script;
            script.path = "Assets/Scripts/SceneSwitchProbe.cpp";
            script.className = scriptClass;
            doc.FindObject(probe)->scripts.push_back(std::move(script));
        }
        (void)doc.AddCameraObject(root);
        return doc.SaveToFile(path);
    };

    const char* probeSource = R"SW(
class SceneSwitchProbe : public IE::Component {
public:
    inline static int runs = 0;
    int frames = 0;
    void Start() {
        runs++;
        IE::Debug::Info("SCENE_MAIN_START " + std::to_string(runs) + " " +
                        IE::Scene::CurrentScene() + " " +
                        (IE::Scene::IsIncluded("Assets/Scenes/Main.iscene") ? "1" : "0") +
                        (IE::Scene::IsIncluded("Assets/Scenes/Level2.iscene") ? "1" : "0") +
                        (IE::Scene::IsIncluded("Assets/Scenes/Bonus.iscene") ? "1" : "0"));
        if (runs == 1) {
            const bool accepted = IE::Scene::SwitchTo("Bonus.iscene");
            IE::Debug::Info("SCENE_BONUS_SWITCH " + std::to_string(accepted ? 1 : 0));
        }
    }
    void Update() {
        frames++;
        if (runs == 1 && frames == 2) {
            const bool accepted = IE::Scene::SwitchTo("./Assets/Scenes/Level2.iscene");
            IE::Debug::Info("SCENE_MAIN_ACCEPT " + std::to_string(accepted ? 1 : 0));
        } else if (runs == 2 && frames == 1) {
            IE::Debug::Info("SCENE_RETURN " + IE::Scene::CurrentScene());
            IE::Debug::Info("SCENE_QUIT " + std::to_string(IE::Application::Quit() ? 1 : 0));
        }
    }
};
class LevelProbe : public IE::Component {
public:
    int frames = 0;
    void Start() {
        IE::Debug::Info("SCENE_LEVEL_START " + IE::Scene::CurrentScene() + " " +
                        (IE::Scene::IsIncluded("Level2.iscene") ? "1" : "0"));
    }
    void Update() {
        frames++;
        if (frames == 2) {
            const bool accepted = IE::Scene::SwitchTo("Main.iscene");
            IE::Debug::Info("SCENE_LEVEL_ACCEPT " + std::to_string(accepted ? 1 : 0));
        }
    }
};
)SW";
    {
        std::ofstream script(project / L"Assets" / L"Scripts" / L"SceneSwitchProbe.cpp",
                             std::ios::binary | std::ios::trunc);
        script << probeSource;
    }
    const fs::path mainScene = project / L"Assets" / L"Scenes" / L"Main.iscene";
    const fs::path levelScene = project / L"Assets" / L"Scenes" / L"Level2.iscene";
    const fs::path bonusScene = project / L"Assets" / L"Scenes" / L"Bonus.iscene";
    const bool scenesSaved = saveScene(mainScene, false, "SceneSwitchProbe") &&
                             saveScene(levelScene, true, "LevelProbe") &&
                             saveScene(bonusScene, false, nullptr);
    {
        std::ofstream metadata(project / L"project.intro", std::ios::binary | std::ios::trunc);
        metadata << "{\n"
                    "  \"name\": \"Scene Switching Project\",\n"
                    "  \"defaultScene\": \"Assets/Scenes/Main.iscene\",\n"
                    "  \"includedScenes\": [\"Assets/Scenes/Main.iscene\", "
                    "\"Assets/Scenes/Level2.iscene\", "
                    "\"build/win64/client/Assets/Scenes/Main.iscene\", "
                    "\"build/win64/server/Assets/Scenes/Main.iscene\"],\n"
                    "  \"custom\": \"keep-me\"\n"
                    "}\n";
    }
    const fs::path buildScene = project / L"build" / L"win64" / L"client" / L"Assets" /
                                L"Scenes" / L"Main.iscene";
    (void)saveScene(buildScene, false, nullptr);
    const fs::path buildServerScene = project / L"build" / L"win64" / L"server" /
                                      L"Assets" / L"Scenes" / L"Main.iscene";
    (void)saveScene(buildServerScene, false, nullptr);

    // ---- Editable project name (project.intro "name") -------------------
    EditorWorkspace nameWs(fonts, project);
    check(nameWs.ProjectName() == "Scene Switching Project" &&
              PackageProjectDisplayName(project) == "Scene Switching Project",
          "项目设置 reads the project name from project.intro");
    std::string nameError;
    check(!nameWs.SetProjectName("Bad/Name", &nameError) &&
              !nameError.empty() &&
              nameWs.SetProjectName("  Renamed Project  ", &nameError) &&
              nameError.empty() &&
              ReadProjectName(project) == "Renamed Project" &&
              nameWs.ProjectName() == "Renamed Project" &&
              PackageProjectDisplayName(project) == "Renamed Project",
          "项目设置 edits and persists the project name while rejecting illegal characters");
    check(nameWs.SetProjectName("Scene Switching Project") &&
              nameWs.ProjectName() == "Scene Switching Project",
          "restoring the original project name keeps packaging names stable");

    // ---- Shared project.intro scene-list rules --------------------------
    ProjectSceneList listed = LoadProjectSceneList(project);
    check(!ProjectSceneListContains(ListProjectSceneFiles(project), buildScene) &&
              !ProjectSceneListContains(listed.includedScenes, buildScene) &&
              !ProjectSceneListContains(listed.includedScenes, buildServerScene),
          "scenes under the build folder are ignored by 包含场景");
    check(scenesSaved && listed.includedScenes.size() == 2 &&
              SameProjectScenePath(listed.defaultScene, mainScene) &&
              !ProjectSceneListContains(listed.includedScenes, bonusScene),
          "includedScenes reads project-relative scenes and excludes Bonus.iscene");
    EditorWorkspace ws(fonts, project);
    std::string listError;
    check(ws.ProjectSceneIsIncluded(mainScene) && ws.ProjectSceneIsIncluded(levelScene) &&
              !ws.ProjectSceneIsIncluded(bonusScene),
          "included scene membership is available to project settings and packaging");
    check(!ws.RemoveProjectIncludedScene(mainScene, &listError) &&
              listError.find("默认场景") != std::string::npos &&
              ws.ProjectIncludedScenes().size() == 2,
          "the default scene cannot be removed from 包含场景");
    check(ws.RemoveProjectIncludedScene(levelScene, &listError) &&
              ws.ProjectIncludedScenes().size() == 1 &&
              ws.AddProjectIncludedScene(levelScene, &listError) &&
              ws.ProjectIncludedScenes().size() == 2 &&
              !ws.AddProjectIncludedScene(levelScene, &listError),
          "included scenes can be removed and added without duplicates");
    check(!ws.AddProjectIncludedScene(project / L"project.intro", &listError),
          "adding a non-.iscene file to 包含场景 is rejected");
    check(ws.SetDefaultScenePath(bonusScene) &&
              ws.ProjectSceneIsIncluded(bonusScene) &&
              ws.ProjectIncludedScenes().size() == 3 &&
              !ws.RemoveProjectIncludedScene(bonusScene, &listError),
          "changing the default scene automatically includes it and protects it");
    check(ws.SetDefaultScenePath(mainScene) &&
              ws.RemoveProjectIncludedScene(bonusScene, &listError) &&
              ws.ProjectIncludedScenes().size() == 2,
          "a former default scene can be removed after another scene becomes default");
    {
        std::ifstream metadata(project / L"project.intro", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(metadata)),
                               std::istreambuf_iterator<char>());
        check(text.find("\"custom\": \"keep-me\"") != std::string::npos &&
                  text.find("\"includedScenes\"") != std::string::npos,
              "saving the scene list preserves unrelated project.intro metadata");
    }
    EditorWorkspace reloaded(fonts, project);
    check(SameProjectScenePath(reloaded.DefaultScenePath(), mainScene) &&
              reloaded.ProjectIncludedScenes().size() == 2 &&
              reloaded.ProjectSceneIsIncluded(levelScene),
          "included scenes and default scene persist across reloads");

    const fs::path legacy = workRoot / L"scene-list-legacy";
    fs::remove_all(legacy, ec);
    fs::create_directories(legacy / L"Levels", ec);
    SceneDocument legacyA;
    SceneDocument legacyB;
    legacyA.AddCubeObject(legacyA.RootCollection());
    legacyB.AddCubeObject(legacyB.RootCollection());
    const fs::path legacyAFile = legacy / L"Levels" / L"A.iscene";
    const fs::path legacyBFile = legacy / L"Levels" / L"B.iscene";
    (void)legacyA.SaveToFile(legacyAFile);
    (void)legacyB.SaveToFile(legacyBFile);
    {
        std::ofstream metadata(legacy / L"project.intro", std::ios::binary | std::ios::trunc);
        metadata << "{ \"name\": \"Legacy\" }\n";
    }
    const ProjectSceneList legacyList = LoadProjectSceneList(legacy);
    check(legacyList.includedScenes.size() == 2 &&
              ProjectSceneListContains(legacyList.includedScenes, legacyAFile) &&
              ProjectSceneListContains(legacyList.includedScenes, legacyBFile) &&
              !legacyList.defaultScene.empty() &&
              ProjectSceneListContains(legacyList.includedScenes, legacyList.defaultScene),
          "older projects without includedScenes include every existing scene and its default");

    // ---- End-to-end native script API and scene switching ---------------
    SceneDocument mainDoc;
    SceneDocument levelDoc;
    SceneDocument bonusDoc;
    const bool docsLoaded = mainDoc.LoadFromFile(mainScene) &&
                            levelDoc.LoadFromFile(levelScene) &&
                            bonusDoc.LoadFromFile(bonusScene);
    std::vector<const SceneDocument*> docs{&mainDoc, &levelDoc};
    const ScriptBuildResult build = CompileProjectScripts(project, docs);
    const int exitCode =
        docsLoaded && build.success ? RunPlayer(project, true, 40) : -1;
    std::ifstream runLog(project / L".intro_build" / L"run.log", std::ios::binary);
    const std::string log((std::istreambuf_iterator<char>(runLog)),
                          std::istreambuf_iterator<char>());
    const auto has = [&](const char* text) { return log.find(text) != std::string::npos; };
    check(build.success && docsLoaded && exitCode == 0,
          "included scenes compile their scripts together and the hidden player exits cleanly");
    check(has("SCENE_MAIN_START 1 Assets/Scenes/Main.iscene 110") &&
              has("SCENE_BONUS_SWITCH 0"),
          "IE::Scene::IsIncluded and SwitchTo expose only scenes in 包含场景");
    check(has("SCENE_MAIN_ACCEPT 1") &&
              has("SCENE_LEVEL_START Assets/Scenes/Level2.iscene 1") &&
              has("SCENE_LEVEL_ACCEPT 1"),
          "IE::Scene::SwitchTo swaps from Main to Level2 and accepts level file names");
    check(has("SCENE_MAIN_START 2 Assets/Scenes/Main.iscene 110") &&
              has("SCENE_RETURN Assets/Scenes/Main.iscene") && has("SCENE_QUIT 1"),
          "switching back reloads the first scene with fresh components and CurrentScene updated");
    check(log.find("[运行] 切换场景：Assets/Scenes/Level2.iscene") != std::string::npos &&
              log.find("[运行] 切换场景：Assets/Scenes/Main.iscene") != std::string::npos,
          "the player log records both accepted scene transitions");

    // ---- Hidden project-settings window layout ---------------------------
    // showWindow=false keeps the window completely hidden; no desktop focus or
    // input is used. It verifies the list rows and the protected default row.
    if (glfwInit()) {
        ValueSettingsWindow settings;
        settings.getNameDisplayValue = []() { return std::string("Scene Switching Project"); };
        settings.getDisplayValue = []() { return std::string("Assets/Scenes/Main.iscene"); };
        settings.getFixedDisplayValue = []() { return std::string("0.02"); };
        settings.getRenderFpsDisplayValue = []() { return std::string("30"); };
        settings.getRenderEndFrameDisplayValue = []() { return std::string("300"); };
        settings.onSetRenderFps = [](int fps) { return fps >= 1 && fps <= 240; };
        settings.onSetRenderEndFrame = [](int frame) {
            return frame >= 1 && frame <= 100000;
        };
        settings.getIncludedScenes = []() {
            std::vector<ValueSettingsChoice> items;
            for (const char* name : {"Assets/Scenes/Main.iscene", "Assets/Scenes/Level2.iscene",
                                     "Assets/Scenes/Extra.iscene"}) {
                ValueSettingsChoice choice;
                choice.name = name;
                choice.selected = items.empty();
                items.push_back(std::move(choice));
            }
            return items;
        };
        int removeRequests = 0;
        int addRequests = 0;
        settings.onRemoveIncludedScene = [&](const std::string& scene) {
            ++removeRequests;
            return scene == "Assets/Scenes/Level2.iscene";
        };
        settings.onAddIncluded = [&]() { ++addRequests; };
        bool settingsOk = false;
        if (settings.Create(ValueSettingsKind::ProjectDefaultScene, true, false, false,
                            nullptr)) {
            (void)settings.RenderFrame();
            const bool generalOk =
                settings.ProjectTab() == ProjectSettingsTab::General &&
                !settings.SidebarRect().empty() &&
                !settings.ProjectTabRect(ProjectSettingsTab::General).empty() &&
                !settings.ProjectTabRect(ProjectSettingsTab::GameRender).empty() &&
                settings.SidebarRect().contains(
                    settings.ProjectTabRect(ProjectSettingsTab::General).center().x,
                    settings.ProjectTabRect(ProjectSettingsTab::General).center().y) &&
                settings.SidebarRect().contains(
                    settings.ProjectTabRect(ProjectSettingsTab::GameRender).center().x,
                    settings.ProjectTabRect(ProjectSettingsTab::GameRender).center().y) &&
                settings.ProjectTabRect(ProjectSettingsTab::General).bottom() <=
                    settings.ProjectTabRect(ProjectSettingsTab::GameRender).y + 0.5f &&
                settings.IncludedSceneRowCount() == 3 &&
                settings.IncludedSceneRemoveRect(0).empty() &&
                !settings.IncludedSceneRemoveRect(1).empty() &&
                !settings.IncludedSceneAddRect().empty() &&
                !settings.ProjectNameRect().empty() &&
                !settings.ProjectNameEditing() &&
                settings.ProjectNameRect().x >= settings.SidebarRect().right() - 0.5f &&
                settings.ProjectNameRect().bottom() <=
                    settings.DefaultSceneSelectRect().y + 0.5f &&
                !settings.DefaultSceneSelectRect().empty() &&
                !settings.IncludedSceneHintRect().empty() &&
                settings.FixedHintRect().empty() && settings.RenderFpsRect().empty() &&
                settings.RenderEndFrameRect().empty() && settings.SceneMessage().empty() &&
                removeRequests == 0 && addRequests == 0;
            settings.SetProjectTab(ProjectSettingsTab::GameRender);
            (void)settings.RenderFrame();
            const bool renderOk =
                settings.ProjectTab() == ProjectSettingsTab::GameRender &&
                settings.ProjectNameRect().empty() &&
                settings.DefaultSceneSelectRect().empty() &&
                settings.IncludedSceneAddRect().empty() &&
                settings.IncludedSceneRowCount() == 0 &&
                !settings.FixedHintRect().empty() && !settings.RenderFpsRect().empty() &&
                !settings.RenderEndFrameRect().empty() &&
                settings.RenderFpsRect().y < settings.FixedHintRect().y &&
                settings.RenderEndFrameRect().x > settings.RenderFpsRect().x &&
                settings.RenderEndFrameRect().y <= settings.RenderFpsRect().y + 0.5f &&
                settings.RenderFpsRect().bottom() <=
                    settings.FixedHintRect().y + 0.5f &&
                settings.RenderFpsRect().x >= settings.SidebarRect().right() - 0.5f;
            settings.SetProjectTab(ProjectSettingsTab::General);
            (void)settings.RenderFrame();
            const bool backOk =
                settings.ProjectTab() == ProjectSettingsTab::General &&
                settings.IncludedSceneRowCount() == 3 && !settings.ProjectNameRect().empty() &&
                settings.RenderFpsRect().empty();
            settingsOk = generalOk && renderOk && backOk;
            settings.Destroy();
        }
        check(settingsOk,
              "hidden 项目设置 splits 通用 (项目名 / 默认场景 / 包含场景) and 游戏/渲染 (FixedUpdate / 渲染 FPS / 渲染结束帧) into left tabs and right panels");
    }
}
