// RunPreview: 150% DPI capture and final preview report.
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
