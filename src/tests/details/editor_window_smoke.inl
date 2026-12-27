// RunEditorWindowSmokeTest: hidden editor-window lifecycle and basic rendering check.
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

    PackageWindow packageWindow;
    if (!packageWindow.Create(std::filesystem::temp_directory_path(), true, false,
                              enableValidation, editor.Window())) {
        LogError("Editor smoke test: could not create the hidden package window");
        editor.Destroy();
        glfwTerminate();
        return 1;
    }
    const bool packageStayedHidden =
        glfwGetWindowAttrib(packageWindow.Window(), GLFW_VISIBLE) == GLFW_FALSE;
    const char* packageTitle = glfwGetWindowTitle(packageWindow.Window());
    const bool packageTitled = packageTitle && std::string(packageTitle) == "打包";
    const bool packageDecorated =
        glfwGetWindowAttrib(packageWindow.Window(), GLFW_DECORATED) == GLFW_TRUE;
    for (int i = 0; i < 3; ++i) {
        glfwPollEvents();
        rendered = packageWindow.RenderFrame() && rendered;
    }
    packageWindow.ApplyTheme(false);
    rendered = packageWindow.RenderFrame() && rendered;
    packageWindow.Destroy();

    editor.Destroy();
    glfwTerminate();
    const bool hidden =
        stayedHidden && settingsStayedHidden && addStayedHidden && packageStayedHidden;
    const bool windowsOk = settingsTitled && settingsDecorated && addTitled && addDecorated &&
                           packageTitled && packageDecorated;
    LogInfo("Editor smoke test %s (windows remained hidden: %s, settings/add/package titled "
            "and decorated: %s, frames rendered: %s)",
            (hidden && windowsOk && rendered) ? "passed" : "failed",
            hidden ? "yes" : "no", windowsOk ? "yes" : "no", rendered ? "yes" : "no");
    return (hidden && windowsOk && rendered) ? 0 : 1;
}
