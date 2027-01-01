// Script build/run menu actions, process-log polling, and the script output panel.
namespace {
// Log lines keep their Chinese prefixes internally (colour classification and
// dedup rely on them); only the displayed text is localized.
std::string LocalizedLogEntry(const std::string& entry) {
    const char* full = Tr(entry.c_str());
    if (full != entry.c_str()) {
        return full;
    }
    static const char* kPrefixes[] = {"[错误] ", "[警告] ", "[信息] ", "[编译失败] ",
                                      "[运行] ", "[错误]",  "[警告]",  "[信息]",
                                      "[编译失败]", "[运行]"};
    for (const char* prefix : kPrefixes) {
        const size_t length = std::string(prefix).size();
        if (entry.compare(0, length, prefix) == 0) {
            return std::string(Tr(prefix)) + entry.substr(length);
        }
    }
    return entry;
}
} // namespace

void EditorWorkspace::AppendRunLogLine(const std::string& rawLine) {
    std::string line = rawLine;
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line.empty()) {
        return;
    }
    // The player already starts its semantic lines with [运行] / [警告] /
    // [错误]; preserve those so the debug tab can colour them.
    if (line.front() != '[') {
        line = std::string(Tr("[运行] ")) + line;
    }
    scriptDebugLog_.push_back(std::move(line));
}

void EditorWorkspace::PollRunProcessLog() {
    if (runLogPath_.empty()) {
        return;
    }

    std::ifstream input(runLogPath_, std::ios::binary);
    if (input) {
        input.seekg(0, std::ios::end);
        const std::streamoff end = input.tellg();
        if (end >= 0) {
            const std::uint64_t size = static_cast<std::uint64_t>(end);
            if (size < runLogOffset_) {
                // The player truncates run.log when it starts. Start over on
                // the fresh file instead of waiting for it to catch up.
                runLogOffset_ = 0;
                runLogPending_.clear();
            }
            if (size > runLogOffset_) {
                input.seekg(static_cast<std::streamoff>(runLogOffset_), std::ios::beg);
                std::string chunk(static_cast<size_t>(size - runLogOffset_), '\0');
                input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
                const size_t read = static_cast<size_t>(input.gcount());
                runLogOffset_ += read;
                runLogPending_.append(chunk.data(), read);
                size_t newline = 0;
                while ((newline = runLogPending_.find('\n')) != std::string::npos) {
                    AppendRunLogLine(runLogPending_.substr(0, newline));
                    runLogPending_.erase(0, newline + 1);
                }
            }
        }
    }

    if (runProcesses_.empty()) {
        return;
    }
    for (size_t i = 0; i < runProcesses_.size();) {
        HANDLE process = static_cast<HANDLE>(runProcesses_[i]);
        if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) {
            ++i;
            continue;
        }
        DWORD exitCode = 0;
        if (!GetExitCodeProcess(process, &exitCode)) {
            exitCode = 1;
        }
        CloseHandle(process);
        runProcesses_.erase(runProcesses_.begin() + static_cast<std::ptrdiff_t>(i));
        if (runProcesses_.empty() && !runLogPending_.empty()) {
            AppendRunLogLine(runLogPending_);
            runLogPending_.clear();
        }
        scriptDebugLog_.push_back(std::string(Tr("[运行] 运行进程已退出（退出码 ")) +
                                  std::to_string(static_cast<unsigned long>(exitCode)) + Tr("）"));
        if (exitCode != 0) {
            scriptDebugLog_.push_back(
                std::string(Tr("[错误] 运行进程异常退出（退出码 ")) +
                std::to_string(static_cast<unsigned long>(exitCode)) +
                Tr("），请查看上方日志"));
        }
    }
}

void EditorWorkspace::RunProjectScriptsFromMenu() {
    // Every 运行 click starts a fresh compile + player launch. Multiple run
    // windows may be open at the same time.
    // Always rebuild the default scene's scripts first (on a worker thread so
    // the editor stays responsive). A failed compile (including a missing
    // default camera) leaves the output tab visible and never launches a
    // stale DLL; the player is launched from ApplyScriptCompileResult after a
    // successful build.
    if (!QueueDefaultSceneCompile(true)) {
        return;
    }
}

void EditorWorkspace::RenderProjectScriptsFromMenu() {
    // Same flow as 运行 (rebuild the default scene's scripts first), but the
    // player is launched with --render to write the MP4 instead of only
    // presenting frames on screen.
    if (!QueueDefaultSceneCompile(true, true)) {
        return;
    }
}

void EditorWorkspace::LaunchPlayerProcess(bool renderMode) {
    std::error_code ec;
    const std::filesystem::path runRoot =
        std::filesystem::absolute(projectRoot_, ec).lexically_normal();
    if (ec) {
        scriptDebugLog_.push_back("[错误] 无法解析项目目录，不能启动运行窗口");
        ShowScriptOutput(1);
        return;
    }

    wchar_t modulePath[32768]{};
    const DWORD moduleLength = GetModuleFileNameW(nullptr, modulePath, 32768);
    if (moduleLength == 0 || moduleLength >= 32768) {
        scriptDebugLog_.push_back("[错误] 无法取得编辑器可执行文件路径，不能启动运行窗口");
        ShowScriptOutput(1);
        return;
    }

    const std::filesystem::path buildDir = runRoot / L".intro_build";
    std::filesystem::create_directories(buildDir, ec);
    const std::filesystem::path logPath = buildDir / L"run.log";
    {
        // Remove the previous run's log before the player opens a fresh one.
        // Its process may still be starting, so truncating here prevents the
        // debug tab from briefly replaying old run lines.
        std::ofstream truncate(logPath, std::ios::binary | std::ios::trunc);
    }
    runLogPath_ = logPath;
    runLogOffset_ = 0;
    runLogPending_.clear();

    std::wstring command = L"\"" + std::wstring(modulePath) + L"\" --run \"" +
                           runRoot.wstring() + L"\"";
    if (renderMode) {
        command += L" --render";
    }
    // Automation hook for the smoke harness: launch the real player normally
    // on the desktop, or (when this is set to a frame count) create the same
    // window hidden for N frames so launch + log streaming can be verified
    // without popping anything up. Unset in normal use.
    wchar_t hiddenFrames[32]{};
    const DWORD hiddenFramesLength = GetEnvironmentVariableW(
        L"INTRO_ENGINE_RUN_HEADLESS_FRAMES", hiddenFrames, 32);
    if (hiddenFramesLength > 0 && hiddenFramesLength < 32) {
        const int frames = _wtoi(hiddenFrames);
        if (frames > 0) {
            command += L" --headless --run-frames " + std::to_wstring(frames);
        }
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    // The player's GLFW window is created hidden and shown without activating
    // it; the editor never steals focus for a run.
    startup.wShowWindow = SW_SHOWNOACTIVATE;
    PROCESS_INFORMATION process{};
    const BOOL started =
        CreateProcessW(std::wstring(modulePath).c_str(), command.data(), nullptr, nullptr,
                       FALSE, CREATE_UNICODE_ENVIRONMENT, nullptr, runRoot.c_str(),
                       &startup, &process);
    if (!started) {
        const DWORD error = GetLastError();
        scriptDebugLog_.push_back(std::string(Tr("[错误] 无法启动运行窗口（Win32 错误 ")) +
                                  std::to_string(static_cast<unsigned long>(error)) + Tr("）"));
        ShowScriptOutput(1);
        return;
    }
    CloseHandle(process.hThread);
    runProcesses_.push_back(process.hProcess);
    scriptDebugLog_.push_back(renderMode
                                  ? "[运行] 已启动渲染窗口，正在读取 .intro_build/run.log…"
                                  : "[运行] 已启动运行窗口，正在读取 .intro_build/run.log…");
    ShowScriptOutput(1);
}

bool EditorWorkspace::HasPackagedServerPackage() const {
    return intro::HasPackagedServerOutput(projectRoot_);
}

void EditorWorkspace::RunServerFromMenu() {
    std::string error;
    if (!intro::RunPackagedServerOutput(projectRoot_, &error)) {
        scriptDebugLog_.push_back(std::string(Tr("[错误] ")) +
                                  (error.empty() ? Tr("无法启动打包后的服务器程序") : error));
        ShowScriptOutput(1);
        return;
    }
    scriptDebugLog_.push_back("[运行] 已启动打包后的服务器程序（build\\server\\win64）");
    ShowScriptOutput(1);
}

EditorWorkspace::ScriptOutputLayout EditorWorkspace::ComputeScriptOutputLayout() const {
    const Rect work = WorkArea();
    ScriptOutputLayout layout;
    const float w = std::min(S(720.0f), std::max(S(260.0f), work.w - S(24.0f)));
    const float h = std::min(S(212.0f), std::max(S(120.0f), work.h - S(24.0f)));
    layout.drawer = {work.right() - w - S(12.0f), work.bottom() - h - S(12.0f), w, h};
    layout.header = {layout.drawer.x, layout.drawer.y, w, S(38.0f)};
    layout.tabCompile = {layout.drawer.x + S(68.0f), layout.drawer.y + S(7.0f), S(58.0f),
                         S(24.0f)};
    layout.tabDebug = {layout.tabCompile.right() + S(4.0f), layout.drawer.y + S(7.0f),
                       S(58.0f), S(24.0f)};
    layout.close = {layout.drawer.right() - S(30.0f), layout.drawer.y + S(8.0f), S(22.0f),
                    S(22.0f)};
    layout.content = {layout.drawer.x + S(14.0f), layout.header.bottom() + S(6.0f),
                      layout.drawer.w - S(28.0f), std::max(0.0f, layout.drawer.h - S(50.0f))};
    return layout;
}

void EditorWorkspace::UpdateScriptOutputInput(const UiInput& input) {
    const ScriptOutputLayout layout = ComputeScriptOutputLayout();
    if (input.mousePressed) {
        if (layout.tabCompile.contains(input.mouseX, input.mouseY)) {
            scriptOutputTab_ = 0;
            scriptOutputScroll_ = 0.0f;
        } else if (layout.tabDebug.contains(input.mouseX, input.mouseY)) {
            scriptOutputTab_ = 1;
            scriptOutputScroll_ = 0.0f;
        } else if (layout.close.contains(input.mouseX, input.mouseY)) {
            scriptOutputVisible_ = false;
        }
    }
    if (std::fabs(input.scrollY) > 0.001f && layout.content.contains(input.mouseX, input.mouseY)) {
        scriptOutputScroll_ = std::max(0.0f, scriptOutputScroll_ - input.scrollY * 3.0f);
    }
}

void EditorWorkspace::DrawScriptOutput(DrawList& drawList) {
    if (!scriptOutputVisible_) {
        return;
    }
    const ScriptOutputLayout layout = ComputeScriptOutputLayout();
    const Rect drawer = layout.drawer;
    if (drawer.w <= 1.0f || drawer.h <= 1.0f) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    // Soft shadow, surface and hairline border.
    drawList.AddRoundedRect({drawer.x + S(2.0f), drawer.y + S(8.0f), drawer.w, drawer.h},
                            S(12.0f), WithAlpha(theme_.shadow, 70));
    drawList.AddRoundedRect(drawer, S(12.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(drawer, S(12.0f), std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);
    drawList.AddRect({drawer.x + S(1.0f), layout.header.bottom() - S(1.0f),
                      drawer.w - S(2.0f), std::max(1.0f, S(1.0f))}, theme_.divider);

    const int titlePx = Px(13.0f);
    drawList.AddText(fonts_, drawer.x + S(14.0f),
                     BaselineInRect(layout.header, kFaceBold, titlePx), "输出", kFaceBold,
                     titlePx, theme_.text);

    const int tabPx = Px(12.0f);
    auto drawTab = [&](const Rect& rect, const char* label, int index) {
        const bool active = scriptOutputTab_ == index;
        const bool hovered = drawer.contains(mouseX_, mouseY_) &&
                             rect.contains(mouseX_, mouseY_);
        if (active) {
            drawList.AddRoundedRect(rect, S(6.0f), Mix(theme_.fieldBg, theme_.accent, 0.16f));
            drawList.AddRoundedRectOutline(rect, S(6.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 170));
        } else if (hovered) {
            drawList.AddRoundedRect(rect, S(6.0f), theme_.rowHover);
        }
        const float textWidth = fonts_.Measure(label, active ? kFaceBold : kFaceRegular, tabPx);
        drawList.AddText(fonts_, rect.center().x - textWidth * 0.5f,
                         BaselineInRect(rect, active ? kFaceBold : kFaceRegular, tabPx), label,
                         active ? kFaceBold : kFaceRegular, tabPx,
                         active ? theme_.accent : theme_.textDim);
    };
    drawTab(layout.tabCompile, "编译", 0);
    drawTab(layout.tabDebug, "调试", 1);

    const bool closeHover = drawer.contains(mouseX_, mouseY_) &&
                            layout.close.contains(mouseX_, mouseY_);
    if (closeHover) {
        drawList.AddRoundedRect(layout.close, S(5.0f), theme_.rowHover);
    }
    icons::Close(drawList, layout.close.inset(S(4.0f)),
                 closeHover ? theme_.text : theme_.textDim);

    // Collect the visible lines with a semantic colour.
    struct Line {
        std::string text;
        Color color;
    };
    std::vector<Line> lines;
    if (scriptOutputTab_ == 0) {
        if (scriptCompileRunning_) {
            lines.push_back({"正在后台编译脚本…", theme_.accent});
        }
        if (lastScriptBuild_.summary.empty() && lastScriptBuild_.messages.empty()) {
            lines.push_back(
                {"尚无编译记录。将 .cpp 拖到场景物体上，或使用 运行 → 编译。", theme_.textFaint});
        } else {
            if (!lastScriptBuild_.summary.empty()) {
                lines.push_back({lastScriptBuild_.summary,
                                 lastScriptBuild_.success ? Color{0x3F, 0xB9, 0x50, 255}
                                                          : theme_.danger});
            }
            for (const intro::ScriptMessage& message : lastScriptBuild_.messages) {
                Color color = theme_.textDim;
                std::string prefix;
                if (message.kind == intro::ScriptMessage::Kind::Error) {
                    color = theme_.danger;
                    prefix = Tr("错误  ");
                } else if (message.kind == intro::ScriptMessage::Kind::Warning) {
                    color = Color{0xE6, 0xA2, 0x3C, 255};
                    prefix = Tr("警告  ");
                } else {
                    prefix = Tr("信息  ");
                }
                lines.push_back({prefix + message.text, color});
            }
        }
    } else {
        if (scriptDebugLog_.empty()) {
            lines.push_back({"暂无调试信息。运行场景后，脚本日志会显示在这里。", theme_.textFaint});
        } else {
            for (const std::string& entry : scriptDebugLog_) {
                Color color = theme_.textDim;
                const bool isError = entry.rfind("[错误]", 0) == 0 ||
                                     entry.rfind("[编译失败]", 0) == 0 ||
                                     entry.rfind("[Error]", 0) == 0 ||
                                     entry.rfind("[Compile Failed]", 0) == 0;
                if (isError) {
                    color = theme_.danger;
                } else if (entry.rfind("[警告]", 0) == 0 || entry.rfind("[Warning]", 0) == 0) {
                    color = Color{0xE6, 0xA2, 0x3C, 255};
                } else if (entry.rfind("[运行]", 0) == 0 || entry.rfind("[Run]", 0) == 0) {
                    color = theme_.accent;
                }
                lines.push_back({LocalizedLogEntry(entry), color});
            }
        }
    }
    const Rect content = layout.content;
    const float lineH = S(20.0f);
    const int px = Px(12.0f);
    const float wrapWidth = std::max(S(24.0f), content.w - S(8.0f));
    // Compiler diagnostics are often much wider than the output drawer. Wrap
    // them into visual rows (by UTF-8 codepoint) instead of truncating them
    // with an ellipsis so the complete error stays readable when scrolling.
    std::vector<Line> displayLines;
    displayLines.reserve(lines.size());
    for (const Line& line : lines) {
        size_t start = 0;
        for (;;) {
            const size_t newline = line.text.find('\n', start);
            const size_t end = newline == std::string::npos ? line.text.size() : newline;
            const std::string_view paragraph(line.text.data() + start, end - start);
            if (paragraph.empty()) {
                displayLines.push_back({std::string(), line.color});
            } else {
                std::string row;
                size_t cursor = 0;
                while (cursor < paragraph.size()) {
                    const size_t next = Utf8NextIndex(paragraph, cursor);
                    std::string candidate = row;
                    candidate.append(paragraph.substr(cursor, next - cursor));
                    if (!row.empty() &&
                        fonts_.Measure(candidate, kFaceRegular, px) > wrapWidth) {
                        displayLines.push_back({std::move(row), line.color});
                        row.assign(paragraph.substr(cursor, next - cursor));
                    } else {
                        row.swap(candidate);
                    }
                    cursor = next;
                }
                if (!row.empty()) {
                    displayLines.push_back({std::move(row), line.color});
                }
            }
            if (newline == std::string::npos) {
                break;
            }
            start = newline + 1;
        }
    }
    const int visibleLines = std::max(1, static_cast<int>(content.h / lineH));
    const float maxScroll =
        static_cast<float>(std::max(0, static_cast<int>(displayLines.size()) - visibleLines));
    scriptOutputScroll_ = std::clamp(scriptOutputScroll_, 0.0f, maxScroll);
    drawList.SetScissor(content);
    const int first = static_cast<int>(scriptOutputScroll_);
    for (int row = 0; row < visibleLines && first + row < static_cast<int>(displayLines.size());
         ++row) {
        const Line& line = displayLines[static_cast<size_t>(first + row)];
        const Rect rowRect{content.x, content.y + static_cast<float>(row) * lineH, content.w,
                           lineH};
        drawList.AddText(fonts_, rowRect.x,
                         BaselineInRect(rowRect, kFaceRegular, px), line.text,
                         kFaceRegular, px, line.color);
    }
    drawList.ResetScissor();
    if (maxScroll > 0.0f) {
        const float trackX = content.right() + S(4.0f);
        const float trackTop = content.y;
        const float trackH = content.h;
        drawList.AddRoundedRect({trackX, trackTop, S(3.0f), trackH}, S(1.5f),
                                WithAlpha(theme_.divider, 130));
        const float thumbH = std::max(S(16.0f), trackH * static_cast<float>(visibleLines) /
                                                          static_cast<float>(displayLines.size()));
        const float thumbY =
            trackTop + (trackH - thumbH) * (scriptOutputScroll_ / maxScroll);
        drawList.AddRoundedRect({trackX, thumbY, S(3.0f), thumbH}, S(1.5f), theme_.textDim);
    }
}

bool EditorWorkspace::DropMaterialFileOnSceneRendererAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::SceneEditor || !panel.scene.loaded || paths.empty()) {
        return false;
    }
    SceneUiState& state = panel.scene;
    SceneObject* object = state.doc.FindObject(state.activeObject);
    if (!object) {
        return false;
    }
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f || !prop.contains(x, y)) {
        return false;
    }
    for (size_t r = 0; r < object->meshRenderers.size() &&
                       r < state.propertyLayout.meshRenderers.size();
         ++r) {
        const SceneMeshRendererLayout& rendererLayout =
            state.propertyLayout.meshRenderers[r];
        const Rect& field =
            rendererLayout.fields[static_cast<int>(ScenePropertyField::MeshRendererMaterialFile)];
        const Rect& button = rendererLayout.materialFileButton;
        const bool onField = field.w > 1.0f && field.h > 1.0f && field.contains(x, y);
        const bool onButton = button.w > 1.0f && button.h > 1.0f && button.contains(x, y);
        if (!onField && !onButton) {
            continue;
        }
        for (const std::filesystem::path& source : paths) {
            std::error_code ec;
            if (!IsMaterialFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
                continue;
            }
            std::string error;
            if (SetSceneMeshRendererMaterialFile(panel.id, state.activeObject,
                                                 static_cast<int>(r), source, &error)) {
                return true;
            }
            LogWarn("Could not apply dropped material '%s': %s",
                    platform::PathToUtf8(source).c_str(), error.c_str());
            return false;
        }
        return false;
    }
    return false;
}

bool EditorWorkspace::DropImageFileOnMaterialInspectorAt(
    Panel& panel, float x, float y, const std::vector<std::filesystem::path>& paths) {
    if (panel.type != PanelType::MaterialGraph || !panel.material || paths.empty()) {
        return false;
    }
    const Rect target = panel.material->InspectorImageDropRect();
    if (target.w <= 1.0f || target.h <= 1.0f || !target.contains(x, y)) {
        return false;
    }
    const int nodeId = panel.material->SelectedNodeId();
    for (const std::filesystem::path& source : paths) {
        std::error_code ec;
        if (!IsImageFilePath(source) || !std::filesystem::is_regular_file(source, ec)) {
            continue;
        }
        std::string error;
        if (SetMaterialImagePath(panel.id, nodeId, source, &error)) {
            return true;
        }
        LogWarn("Could not apply dropped image '%s': %s",
                platform::PathToUtf8(source).c_str(), error.c_str());
        return false;
    }
    return false;
}

bool EditorWorkspace::DropExternalFilesAt(float x, float y,
                                          const std::vector<std::filesystem::path>& paths) {
    ComputeLayout();
    if (paths.empty()) {
        return false;
    }
    Panel* panel = PanelAt(x, y);
    if (panel && panel->type == PanelType::CodeEditor && panel->code) {
        // Files dropped from Windows Explorer / the desktop onto a code
        // editor's title row or body open as tabs in that panel.
        bool openedAny = false;
        for (const std::filesystem::path& source : paths) {
            std::error_code sourceEc;
            if (!std::filesystem::is_regular_file(source, sourceEc)) {
                continue;
            }
            std::string error;
            if (panel->code->OpenFile(source, &error)) {
                openedAny = true;
            } else {
                LogWarn("Could not open dropped code file '%s': %s",
                        platform::PathToUtf8(source).c_str(), error.c_str());
            }
        }
        if (openedAny) {
            activePanelId_ = panel->id;
            RenumberTitles();
            return true;
        }
        return false;
    }
    if (panel && panel->type == PanelType::SceneEditor &&
        DropMaterialFileOnSceneRendererAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::SceneEditor &&
        DropScriptFileOnSceneObjectAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::MaterialGraph &&
        DropImageFileOnMaterialInspectorAt(*panel, x, y, paths)) {
        activePanelId_ = panel->id;
        return true;
    }
    if (panel && panel->type == PanelType::MaterialGraph && paths.size() == 1 &&
        DropMaterialFileAt(x, y, paths.front())) {
        return true;
    }
    if (!panel || panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    // Dropping onto a folder row copies into that folder; dropping onto a file
    // row (or blank space) uses its parent / the explorer's current target.
    std::filesystem::path targetDirectory;
    const int row = ExplorerRowAt(*panel, x, y);
    if (row >= 0 && row < static_cast<int>(panel->explorer.rows.size())) {
        const VisibleRow& info = panel->explorer.rows[static_cast<size_t>(row)];
        if (!info.pendingCreate) {
            const std::filesystem::path rowPath =
                info.root ? panel->explorer.root : std::filesystem::path(info.key);
            targetDirectory = info.isDirectory ? rowPath : rowPath.parent_path();
        }
    }
    if (targetDirectory.empty()) {
        targetDirectory = ExplorerTargetDirectory(*panel);
    }
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }

    const std::vector<std::filesystem::path> sources = TopLevelPaths(paths);
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& rawSource : sources) {
        std::filesystem::path source = rawSource;
        std::error_code absoluteEc;
        const std::filesystem::path absolute = std::filesystem::absolute(source, absoluteEc);
        if (!absoluteEc) {
            source = absolute.lexically_normal();
        }
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            LogWarn("Dropped path does not exist: '%s'",
                    platform::PathToUtf8(source).c_str());
            continue;
        }
        // Never copy a folder into itself, and skip items already sitting in
        // the destination folder (that would only create a ' (2)' duplicate).
        if (PathIsInsideOrEqualIgnoringCase(targetDirectory, source) ||
            PathIsSame(targetDirectory, source.parent_path())) {
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            continue;
        }
        std::error_code copyEc;
        std::filesystem::copy(source, destination,
                              std::filesystem::copy_options::recursive, copyEc);
        if (copyEc) {
            LogWarn("Failed to copy dropped '%s' to '%s': %s",
                    platform::PathToUtf8(source).c_str(),
                    platform::PathToUtf8(destination).c_str(),
                    copyEc.message().c_str());
            std::error_code cleanupEc;
            std::filesystem::remove_all(destination, cleanupEc);
            continue;
        }
        destinations.push_back(destination);
    }
    if (destinations.empty()) {
        return false;
    }
    FinishPaste(*panel, targetDirectory, destinations);
    LogInfo("Imported %zu dropped item(s) into '%s'", destinations.size(),
            platform::PathToUtf8(targetDirectory).c_str());
    return true;
}
