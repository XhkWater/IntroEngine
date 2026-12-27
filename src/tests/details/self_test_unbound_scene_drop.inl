// Self-test helper: dropping a scene onto an unbound scene panel.
namespace {

// Kept out of RunSelfTest's own stack frame: Debug builds have a small stack
// and the main self-test already carries a very large frame.
template <typename Check>
void RunUnboundSceneTitleDropSelfTest(FontAtlas& fonts,
                                      const std::filesystem::path& sceneProject,
                                      const std::filesystem::path& sceneA, Check& check) {
    // Dropping an .iscene from the engine explorer onto the title bar of an
    // unbound (empty) scene editor must bind and open that scene.
    EditorWorkspace emptyDropWs(fonts, sceneProject);
    emptyDropWs.SetViewport(1280.0f, 800.0f, 1.0f);
    emptyDropWs.SetTheme(MakeTheme(true));
    const int emptyDropExplorer = emptyDropWs.OpenPanel(PanelType::FileExplorer);
    const int emptyDropScene = emptyDropWs.OpenPanel(PanelType::SceneEditor);
    emptyDropWs.ExpandExplorerPathForPreview(emptyDropExplorer, sceneProject);
    UiInput emptyDropSettle;
    emptyDropSettle.time = 31.7;
    emptyDropSettle.mouseX = 640.0f;
    emptyDropSettle.mouseY = 400.0f;
    (void)emptyDropWs.Update(emptyDropSettle);
    check(emptyDropWs.ScenePath(emptyDropScene).empty() &&
              emptyDropWs.PanelTitleAt(1) == "场景编辑器",
          "unbound scene editor drag probe: starts without a bound scene");
    int emptyDropRow = -1;
    for (int i = 0; i < emptyDropWs.ExplorerRowCount(emptyDropExplorer); ++i) {
        if (emptyDropWs.ExplorerRowName(emptyDropExplorer, i) == "level.iscene") {
            emptyDropRow = i;
            break;
        }
    }
    const Rect emptyDropRowRect =
        emptyDropRow >= 0 ? emptyDropWs.ExplorerRowRect(emptyDropExplorer, emptyDropRow)
                          : Rect{};
    const Rect emptyDropTitle = emptyDropWs.PanelHeaderRect(emptyDropScene);
    bool emptyDropOverTitle = false;
    bool emptyDropAccepted = false;
    if (emptyDropRow >= 0 && emptyDropRowRect.w > 1.0f && emptyDropTitle.w > 1.0f) {
        UiInput down;
        down.time = 31.8;
        down.mouseX = emptyDropRowRect.x + 80.0f;
        down.mouseY = emptyDropRowRect.center().y;
        down.mouseDown = true;
        down.mousePressed = true;
        (void)emptyDropWs.Update(down);
        UiInput move = down;
        move.time = 31.85;
        move.mousePressed = false;
        move.mouseX = emptyDropTitle.center().x;
        move.mouseY = emptyDropTitle.center().y;
        (void)emptyDropWs.Update(move);
        emptyDropOverTitle = emptyDropWs.IsDraggingFiles();
        UiInput up = move;
        up.time = 31.9;
        up.mouseDown = false;
        up.mouseReleased = true;
        (void)emptyDropWs.Update(up);
        emptyDropAccepted = !emptyDropWs.IsDraggingFiles() &&
                            emptyDropWs.ScenePath(emptyDropScene) == sceneA &&
                            emptyDropWs.PanelTitleAt(1) == "level.iscene";
    }
    check(emptyDropOverTitle && emptyDropAccepted,
          "dragging level.iscene from the explorer onto the title bar of an unbound scene editor binds and opens it (no dead drop when no scene was open)");
}
