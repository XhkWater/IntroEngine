// Self-test helper: concurrent project/settings store isolation.
template <typename Check>
void RunMultiInstanceStoresSelfTest(const std::filesystem::path& workRoot, Check& check) {
    std::error_code ec;
        // Two ProjectStore objects model two engine processes sharing
        // %APPDATA%\IntroEngine\projects.json. The second one stays stale in
        // memory while the first creates a project; its next mutation must
        // merge with disk instead of saving its old snapshot back.
        const std::filesystem::path sharedStoreDir = workRoot / L"multi-instance-projects";
        const std::filesystem::path parentA = workRoot / L"multi-instance-parent-a";
        const std::filesystem::path parentB = workRoot / L"multi-instance-parent-b";
        std::filesystem::remove_all(sharedStoreDir, ec);
        std::filesystem::create_directories(sharedStoreDir, ec);
        std::filesystem::create_directories(parentA, ec);
        std::filesystem::create_directories(parentB, ec);
        ProjectStore instanceA(sharedStoreDir);
        ProjectStore instanceB(sharedStoreDir);
        const bool loadedA = instanceA.Load();
        const bool loadedB = instanceB.Load();
        Project alpha;
        Project beta;
        std::string multiError;
        const bool createdAlpha =
            instanceA.CreateProject("SharedAlpha", parentA, alpha, multiError);
        // instanceB still held an empty list from before alpha existed.
        const bool createdBeta =
            instanceB.CreateProject("SharedBeta", parentB, beta, multiError);
        check(loadedA && loadedB && createdAlpha && createdBeta &&
                  !alpha.id.empty() && !beta.id.empty() && alpha.id != beta.id,
              "multi-instance project store: two instances can create projects in the shared store without losing either");
        const bool favoriteAlpha = instanceA.SetFavorite(alpha.id, true);
        const bool favoriteBeta = instanceB.SetFavorite(beta.id, true);
        const bool resizedA = (instanceA.SetNavWidth(318.0f), true);
        ProjectStore verifyStore(sharedStoreDir);
        const bool verifyLoaded = verifyStore.Load();
        const Project* storedAlpha =
            verifyLoaded ? verifyStore.FindById(alpha.id) : nullptr;
        const Project* storedBeta = verifyLoaded ? verifyStore.FindById(beta.id) : nullptr;
        check(favoriteAlpha && favoriteBeta && resizedA && verifyLoaded &&
                  verifyStore.Projects().size() == 2 && storedAlpha && storedBeta &&
                  storedAlpha->favorite && storedBeta->favorite &&
                  std::fabs(verifyStore.NavWidth() - 318.0f) < 0.01f,
              "multi-instance project store: favourites and nav width from stale instances merge with newer projects instead of overwriting them");
        const bool removedAlpha = instanceB.RemoveFromList(alpha.id);
        ProjectStore refreshedStore(sharedStoreDir);
        const bool refreshed = refreshedStore.Load();
        check(removedAlpha && refreshed && refreshedStore.Projects().size() == 1 &&
                  refreshedStore.FindById(alpha.id) == nullptr &&
                  refreshedStore.FindById(beta.id) != nullptr &&
                  std::fabs(refreshedStore.NavWidth() - 318.0f) < 0.01f,
              "multi-instance project store: removing one project keeps projects and settings written by other instances");

        // Editor stores are isolated per project. Concurrent saves for many
        // projects must keep every entry and leave no fixed-name temp files.
        const std::filesystem::path multiLayoutDir = workRoot / L"multi-instance-layout";
        std::filesystem::remove_all(multiLayoutDir, ec);
        std::filesystem::create_directories(multiLayoutDir, ec);
        const std::filesystem::path sharedLayoutFile = multiLayoutDir / L"editor_layout.json";
        constexpr int kLayoutWorkers = 6;
        constexpr int kLayoutSavesPerWorker = 10;
        std::atomic<int> layoutFailures{0};
        std::vector<std::thread> layoutThreads;
        for (int worker = 0; worker < kLayoutWorkers; ++worker) {
            layoutThreads.emplace_back([&, worker]() {
                for (int i = 0; i < kLayoutSavesPerWorker; ++i) {
                    const std::string key =
                        "project-" + std::to_string(worker) + "-" + std::to_string(i);
                    const std::string payload =
                        "{\"worker\":" + std::to_string(worker) + ",\"iteration\":" +
                        std::to_string(i) + "}";
                    if (!SaveProjectLayout(sharedLayoutFile,
                                           workRoot / platform::Utf8ToWide(key), payload)) {
                        ++layoutFailures;
                    }
                }
            });
        }
        for (std::thread& thread : layoutThreads) {
            thread.join();
        }
        bool allLayoutsPresent = true;
        for (int worker = 0; worker < kLayoutWorkers; ++worker) {
            for (int i = 0; i < kLayoutSavesPerWorker; ++i) {
                const std::string key =
                    "project-" + std::to_string(worker) + "-" + std::to_string(i);
                std::string loaded;
                if (!LoadProjectLayout(sharedLayoutFile, workRoot / platform::Utf8ToWide(key),
                                       loaded)) {
                    allLayoutsPresent = false;
                }
            }
        }
        int leftoverTempFiles = 0;
        for (const auto& entry : std::filesystem::directory_iterator(multiLayoutDir, ec)) {
            if (entry.path().filename().wstring().find(L".tmp.") != std::wstring::npos) {
                ++leftoverTempFiles;
            }
        }
        check(layoutFailures.load() == 0 && allLayoutsPresent && leftoverTempFiles == 0,
              "multi-instance editor layouts: concurrent saves for different projects preserve every per-project layout entry and leave no shared temp file");

        // Shortcut settings merge per action: two editors loaded the same file
        // each change a different action, and both changes survive.
        const std::filesystem::path sharedShortcuts = workRoot / L"multi-instance-shortcuts.json";
        std::filesystem::remove(sharedShortcuts, ec);
        KeyBinding customAdd;
        customAdd.key = GLFW_KEY_K;
        customAdd.ctrl = true;
        customAdd.shift = true;
        ShortcutManager seedShortcuts;
        seedShortcuts.SetBinding(ShortcutAction::Add, customAdd);
        const bool seeded = seedShortcuts.Save(sharedShortcuts);
        ShortcutManager shortcutInstanceA;
        ShortcutManager shortcutInstanceB;
        const bool bothLoaded = shortcutInstanceA.Load(sharedShortcuts) &&
                                shortcutInstanceB.Load(sharedShortcuts);
        KeyBinding customOpen;
        customOpen.key = GLFW_KEY_F9;
        customOpen.ctrl = true;
        KeyBinding customSave;
        customSave.key = GLFW_KEY_F10;
        customSave.shift = true;
        shortcutInstanceA.SetBinding(ShortcutAction::Open, customOpen);
        const bool savedA = shortcutInstanceA.Save(sharedShortcuts);
        shortcutInstanceB.SetBinding(ShortcutAction::Save, customSave);
        const bool savedB = shortcutInstanceB.Save(sharedShortcuts);
        ShortcutManager mergedShortcuts;
        const bool mergedLoaded = mergedShortcuts.Load(sharedShortcuts);
        check(seeded && bothLoaded && savedA && savedB && mergedLoaded &&
                  mergedShortcuts.Binding(ShortcutAction::Add) == customAdd &&
                  mergedShortcuts.Binding(ShortcutAction::Open) == customOpen &&
                  mergedShortcuts.Binding(ShortcutAction::Save) == customSave,
              "multi-instance shortcuts: saving from two instances merges changed bindings for different actions without losing either");
        // An explicit restore-defaults must still override every action,
        // including one customised by another running instance.
        shortcutInstanceA.ResetDefaults();
        const bool resetSaved = shortcutInstanceA.Save(sharedShortcuts);
        ShortcutManager resetShortcuts;
        check(resetSaved && resetShortcuts.Load(sharedShortcuts) &&
                  resetShortcuts.Binding(ShortcutAction::Add) ==
                      ShortcutManager::DefaultBinding(ShortcutAction::Add) &&
                  resetShortcuts.Binding(ShortcutAction::Open) ==
                      ShortcutManager::DefaultBinding(ShortcutAction::Open) &&
                  resetShortcuts.Binding(ShortcutAction::Save) ==
                      ShortcutManager::DefaultBinding(ShortcutAction::Save),
              "multi-instance shortcuts: an explicit restore-defaults save overrides custom bindings written by other instances");
}
