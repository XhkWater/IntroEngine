// File-explorer layout, disk scanning/polling, navigation, drops, and cursor updates.
int EditorWorkspace::ExplorerRowCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return 0;
    }
    return static_cast<int>(panel->explorer.rows.size());
}

std::string EditorWorkspace::ExplorerRowName(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return {};
    }
    return rows[row].name;
}

bool EditorWorkspace::ExplorerRowIsDirectory(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return rows[row].isDirectory;
}

bool EditorWorkspace::ExplorerRowExpanded(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return rows[row].expanded;
}

bool EditorWorkspace::ExplorerRowSelected(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return false;
    }
    const auto& rows = panel->explorer.rows;
    if (row < 0 || row >= static_cast<int>(rows.size())) {
        return false;
    }
    return panel->explorer.selectedKeys.count(rows[row].key) > 0;
}

int EditorWorkspace::ExplorerSelectedCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return 0;
    }
    int count = 0;
    for (const VisibleRow& row : panel->explorer.rows) {
        if (!row.root && !row.pendingCreate && !row.key.empty() &&
            panel->explorer.selectedKeys.count(row.key) > 0) {
            ++count;
        }
    }
    return count;
}

Rect EditorWorkspace::ExplorerRowRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& state = panel->explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return {};
    }
    if (row == 0) {
        return ExplorerTitleRect(*panel);
    }
    const Rect list = ExplorerListRect(*panel);
    const float rowHeight = S(kExplorerRowHeight);
    return {panel->rect.x, list.y + static_cast<float>(row - 1) * rowHeight - state.scroll,
            panel->rect.w, rowHeight};
}

Rect EditorWorkspace::ExplorerChevronRect(int panelId, int row) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::FileExplorer) {
        return {};
    }
    const auto& state = panel->explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size()) ||
        !state.rows[row].isDirectory) {
        return {};
    }
    const Rect rowRect = ExplorerRowRect(panelId, row);
    const float size = S(18.0f);
    const float x = panel->rect.x + S(kExplorerBaseIndent) +
                    static_cast<float>(state.rows[row].depth) * S(kExplorerIndent) - S(2.0f);
    return {x, rowRect.y + (rowRect.h - size) * 0.5f, size, size};
}

void EditorWorkspace::InitExplorer(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state = ExplorerState{};
    state.root = projectRoot_;
    if (state.root.empty()) {
        state.rowsDirty = true;
        RebuildExplorerRows(panel);
        return;
    }
    state.rootKey = state.root.wstring();
    std::error_code ec;
    state.hasRoot = std::filesystem::exists(state.root, ec);
    state.rootValid = state.hasRoot && std::filesystem::is_directory(state.root, ec);
    state.rootName = ExplorerRootDisplayName(state.root, projectRoot_);
    if (state.rootValid) {
        state.expanded.insert(state.rootKey);
        EnsureDirectoryLoaded(state, state.root);
    }
    state.rowsDirty = true;
    RebuildExplorerRows(panel);
}

std::vector<EditorWorkspace::FileEntry> EditorWorkspace::ReadExplorerDirectory(
    const std::filesystem::path& directory) const {
    std::vector<FileEntry> entries;
    std::error_code ec;
    std::filesystem::directory_iterator iterator(
        directory, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::directory_iterator end;
    if (!ec) {
        while (iterator != end) {
            const std::filesystem::directory_entry& entry = *iterator;
            std::error_code typeError;
            const bool isDirectory = entry.is_directory(typeError);
            if (!typeError) {
                FileEntry file;
                file.path = entry.path();
                file.name = platform::PathToUtf8(entry.path().filename());
                file.isDirectory = isDirectory;
                entries.push_back(std::move(file));
            }
            iterator.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    std::sort(entries.begin(), entries.end(), [](const FileEntry& a, const FileEntry& b) {
        if (a.isDirectory != b.isDirectory) {
            return a.isDirectory > b.isDirectory;
        }
        const std::string lowerA = ToLowerAscii(a.name);
        const std::string lowerB = ToLowerAscii(b.name);
        if (lowerA != lowerB) {
            return lowerA < lowerB;
        }
        return a.name < b.name;
    });
    return entries;
}

void EditorWorkspace::EnsureDirectoryLoaded(ExplorerState& state,
                                            const std::filesystem::path& directory) {
    const std::wstring key = directory.wstring();
    if (state.cache.find(key) != state.cache.end()) {
        return;
    }
    state.cache.emplace(key, ReadExplorerDirectory(directory));
}

void EditorWorkspace::PollExplorerChanges(double time) {
    if (lastExplorerSyncTime_ >= 0.0 && time >= lastExplorerSyncTime_ &&
        time - lastExplorerSyncTime_ < 0.2) {
        return;
    }
    lastExplorerSyncTime_ = time;
    for (auto& panel : panels_) {
        if (panel->type != PanelType::FileExplorer) {
            continue;
        }
        if (SyncExplorerWithDisk(*panel)) {
            RebuildExplorerRows(*panel);
        }
    }
}

bool EditorWorkspace::SyncExplorerWithDisk(Panel& panel) {
    ExplorerState& state = panel.explorer;
    if (state.root.empty()) {
        return false;
    }
    std::error_code ec;
    const bool hasRoot = std::filesystem::exists(state.root, ec);
    const bool rootValid = hasRoot && std::filesystem::is_directory(state.root, ec);
    bool changed = false;
    if (hasRoot != state.hasRoot || rootValid != state.rootValid) {
        state.hasRoot = hasRoot;
        state.rootValid = rootValid;
        changed = true;
    }
    if (!state.rootValid) {
        if (!state.cache.empty()) {
            state.cache.clear();
            changed = true;
        }
        return changed;
    }
    // Check the root and every expanded directory. Collapsed directories are
    // rescanned when expanded, so watching them would only add I/O.
    std::vector<std::filesystem::path> directories;
    directories.push_back(state.root);
    for (auto it = state.expanded.begin(); it != state.expanded.end();) {
        if (*it == state.rootKey) {
            ++it;
            continue;
        }
        const std::filesystem::path directory(*it);
        if (std::filesystem::is_directory(directory, ec)) {
            directories.push_back(directory);
            ++it;
        } else {
            // Removed directories should not auto-expand again if recreated.
            it = state.expanded.erase(it);
            changed = true;
        }
    }
    for (const std::filesystem::path& directory : directories) {
        std::vector<FileEntry> entries = ReadExplorerDirectory(directory);
        const std::wstring key = directory.wstring();
        auto found = state.cache.find(key);
        if (found == state.cache.end()) {
            state.cache.emplace(key, std::move(entries));
            changed = true;
            continue;
        }
        const std::vector<FileEntry>& old = found->second;
        bool same = old.size() == entries.size();
        if (same) {
            for (std::size_t i = 0; i < old.size(); ++i) {
                if (old[i].isDirectory != entries[i].isDirectory ||
                    !SamePathIgnoringCase(old[i].path, entries[i].path)) {
                    same = false;
                    break;
                }
            }
        }
        if (!same) {
            found->second = std::move(entries);
            changed = true;
        }
    }
    if (changed) {
        state.rowsDirty = true;
    }
    return changed;
}

void EditorWorkspace::AppendExplorerRows(Panel& panel, const std::filesystem::path& directory,
                                         int depth) {
    ExplorerState& state = panel.explorer;
    EnsureDirectoryLoaded(state, directory);
    const auto found = state.cache.find(directory.wstring());
    if (found == state.cache.end()) {
        return;
    }
    const std::vector<FileEntry>& entries = found->second;
    for (const FileEntry& entry : entries) {
        const std::wstring key = entry.path.wstring();
        const bool expanded = entry.isDirectory && state.expanded.count(key) > 0;
        state.rows.push_back(
            {key, entry.name, entry.isDirectory, expanded, depth, false, false});
        if (expanded) {
            AppendExplorerRows(panel, entry.path, depth + 1);
        }
    }
}

void EditorWorkspace::RebuildExplorerRows(Panel& panel) {
    ExplorerState& state = panel.explorer;
    state.rows.clear();
    state.rowsDirty = false;
    if (!state.rootValid) {
        ClampExplorerScroll(panel);
        return;
    }
    const bool rootExpanded = state.expanded.count(state.rootKey) > 0;
    state.rows.push_back(
        {state.rootKey, state.rootName, true, rootExpanded, 0, true, false});
    if (rootExpanded) {
        AppendExplorerRows(panel, state.root, 1);
    }
    AppendPendingInlineRow(panel);
    PruneExplorerSelection(panel);
    ClampExplorerScroll(panel);
}

void EditorWorkspace::AppendPendingInlineRow(Panel& panel) {
    if (inlineEdit_.kind != InlineEditKind::NewFile &&
        inlineEdit_.kind != InlineEditKind::NewFolder) {
        return;
    }
    if (inlineEdit_.panelId != panel.id) {
        return;
    }
    ExplorerState& state = panel.explorer;
    if (!state.rootValid) {
        return;
    }

    const std::filesystem::path& directory = inlineEdit_.targetPath;
    int depth = 1;
    size_t insertAt = state.rows.size();
    if (directory.lexically_normal() != state.root.lexically_normal()) {
        const std::wstring key = directory.wstring();
        int directoryRow = -1;
        for (int i = 0; i < static_cast<int>(state.rows.size()); ++i) {
            if (!state.rows[i].pendingCreate && state.rows[i].key == key) {
                directoryRow = i;
                break;
            }
        }
        if (directoryRow >= 0) {
            depth = state.rows[directoryRow].depth + 1;
            insertAt = static_cast<size_t>(directoryRow + 1);
            while (insertAt < state.rows.size() &&
                   state.rows[insertAt].depth > state.rows[directoryRow].depth) {
                ++insertAt;
            }
        }
    }
    VisibleRow pending;
    pending.key = kPendingEntryKey;
    pending.name = inlineEdit_.text;
    pending.isDirectory = inlineEdit_.kind == InlineEditKind::NewFolder;
    pending.depth = depth;
    pending.pendingCreate = true;
    state.rows.insert(state.rows.begin() + static_cast<std::ptrdiff_t>(insertAt),
                      std::move(pending));
}

Rect EditorWorkspace::ExplorerListRect(const Panel& panel) const {
    const float titleHeight = std::min(S(kExplorerRowHeight), panel.rect.h);
    const float top = panel.rect.y + titleHeight;
    return {panel.rect.x, top, panel.rect.w, std::max(0.0f, panel.rect.bottom() - top)};
}

Rect EditorWorkspace::ExplorerTitleRect(const Panel& panel) const {
    const float titleHeight = std::min(S(kExplorerRowHeight), panel.rect.h);
    return {panel.rect.x, panel.rect.y, panel.rect.w, std::max(0.0f, titleHeight)};
}

void EditorWorkspace::ClampExplorerScroll(Panel& panel) {
    ExplorerState& state = panel.explorer;
    const Rect list = ExplorerListRect(panel);
    const float rowHeight = S(kExplorerRowHeight);
    const float content =
        rowHeight * static_cast<float>(state.rows.empty() ? 0 : state.rows.size() - 1);
    const float maxScroll = std::max(0.0f, content - std::max(0.0f, list.h));
    state.scroll = std::clamp(state.scroll, 0.0f, maxScroll);
}

void EditorWorkspace::ScrollExplorer(Panel& panel, float delta) {
    panel.explorer.scroll += delta;
    ClampExplorerScroll(panel);
}

int EditorWorkspace::FindExplorerRow(const Panel& panel, const std::wstring& key) const {
    const auto& rows = panel.explorer.rows;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (rows[i].key == key) {
            return i;
        }
    }
    return -1;
}

int EditorWorkspace::ExplorerRowAt(const Panel& panel, float x, float y) const {
    if (panel.explorer.rows.empty()) {
        return -1;
    }
    const Rect title = ExplorerTitleRect(panel);
    if (title.contains(x, y)) {
        if (panel.closeRect.w > 0.0f && panel.closeRect.contains(x, y)) {
            return -1;
        }
        return 0;
    }
    const Rect list = ExplorerListRect(panel);
    if (!list.contains(x, y)) {
        return -1;
    }
    const float rowHeight = S(kExplorerRowHeight);
    if (rowHeight <= 0.0f) {
        return -1;
    }
    const float localY = y - list.y + panel.explorer.scroll;
    const int row = static_cast<int>(std::floor(localY / rowHeight)) + 1;
    if (row < 0 || row >= static_cast<int>(panel.explorer.rows.size())) {
        return -1;
    }
    return row;
}

void EditorWorkspace::ToggleExplorerRow(Panel& panel, int row) {
    ExplorerState& state = panel.explorer;
    if (row < 0 || row >= static_cast<int>(state.rows.size())) {
        return;
    }
    const VisibleRow info = state.rows[row];
    if (!info.isDirectory) {
        return;
    }
    if (state.expanded.count(info.key) > 0) {
        state.expanded.erase(info.key);
    } else {
        state.expanded.insert(info.key);
        const std::filesystem::path directory =
            info.root ? state.root : std::filesystem::path(info.key);
        EnsureDirectoryLoaded(state, directory);
    }
    state.lastClickKey.clear();
    state.lastClickTime = -10000.0;
    RebuildExplorerRows(panel);
}

void EditorWorkspace::HandleExplorerPress(Panel& panel, const UiInput& input) {
    const int row = ExplorerRowAt(panel, input.mouseX, input.mouseY);
    if (row < 0) {
        if (ExplorerListRect(panel).contains(input.mouseX, input.mouseY)) {
            ClearExplorerSelection(panel);
        }
        return;
    }
    if (panel.explorer.rows[row].isDirectory) {
        const Rect chevron = ExplorerChevronRect(panel.id, row);
        if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Chevron;
            press_.panelId = panel.id;
            press_.rowKey = panel.explorer.rows[row].key;
            return;
        }
    }
    press_.kind = PressKind::Row;
    press_.panelId = panel.id;
    press_.rowKey = panel.explorer.rows[row].key;
    press_.shift = input.shift;
    press_.ctrl = input.ctrl;
    rowDragStartX_ = input.mouseX;
    rowDragStartY_ = input.mouseY;
}

bool EditorWorkspace::OpenPathFromExplorer(const std::filesystem::path& rawPath) {
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::absolute(rawPath, ec).lexically_normal();
    if (ec || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    std::string extension = platform::PathToUtf8(path.extension());
    for (char& ch : extension) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    if (extension == ".exe") {
        // Run the executable directly with its own folder as the working dir.
        if (launchExecutableHandler) {
            return launchExecutableHandler(path);
        }
        std::wstring commandLine = L"\"" + path.wstring() + L"\"";
        const std::filesystem::path workDir = path.parent_path();
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                            workDir.empty() ? nullptr : workDir.c_str(), &startup, &process)) {
            LogWarn("Could not launch executable '%s' (Win32 error %lu)",
                    platform::PathToUtf8(path).c_str(),
                    static_cast<unsigned long>(GetLastError()));
            return false;
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    }
    if (IsSceneFilePath(path)) {
        // Always create a fresh scene editor panel bound to the double-clicked
        // scene file.
        const int panelId = OpenPanel(PanelType::SceneEditor);
        Panel* panel = FindPanel(panelId);
        if (!panel) {
            return false;
        }
        activePanelId_ = panelId;
        BindScene(*panel, path);
        RefreshOtherExplorers(-1);
        ComputeLayout();
        return true;
    }
    if (IsMaterialFilePath(path)) {
        // The material editor is a singleton: reuse it when open, otherwise
        // create it, then bind the double-clicked material file.
        int panelId = -1;
        for (auto& existing : panels_) {
            if (existing->type == PanelType::MaterialGraph && existing->material) {
                panelId = existing->id;
                break;
            }
        }
        if (panelId < 0) {
            panelId = OpenPanel(PanelType::MaterialGraph);
        }
        if (panelId < 0) {
            return false;
        }
        const bool bound = BindMaterialFile(panelId, path);
        ComputeLayout();
        return bound;
    }
    // Any other file opens as a tab in an existing code editor, or creates a
    // new code editor panel first when none exists.
    const int panelId = OpenCodeFileInPanel(path);
    if (panelId >= 0) {
        ComputeLayout();
    }
    return panelId >= 0;
}

void EditorWorkspace::CompletePress(const UiInput& input) {
    if (press_.kind == PressKind::Header) {
        Panel* headerPanel = FindPanel(press_.panelId);
        if (headerPanel &&
            (headerPanel->type == PanelType::SceneEditor ||
             headerPanel->type == PanelType::MaterialGraph) &&
            headerPanel->headerRect.contains(input.mouseX, input.mouseY) &&
            !headerPanel->closeRect.contains(input.mouseX, input.mouseY)) {
            const bool doubleClick =
                input.time >= headerPanel->lastTitleClickTime &&
                input.time - headerPanel->lastTitleClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                headerPanel->lastTitleClickTime = -10000.0;
                if (headerPanel->type == PanelType::SceneEditor) {
                    BrowseSceneFile(*headerPanel);
                } else {
                    BrowseMaterialFile(*headerPanel);
                }
            } else {
                headerPanel->lastTitleClickTime = input.time;
            }
        }
        return;
    }
    Panel* panel = FindPanel(press_.panelId);
    if (!panel) {
        return;
    }
    switch (press_.kind) {
    case PressKind::Close:
        if (panel->closeRect.contains(input.mouseX, input.mouseY)) {
            // A dirty scene editor asks before its document is discarded.
            (void)RequestClosePanel(panel->id);
        }
        break;
    case PressKind::ExplorerTitle: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        if (!ExplorerTitleRect(*panel).contains(input.mouseX, input.mouseY) ||
            panel->closeRect.contains(input.mouseX, input.mouseY)) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row != 0) {
            break;
        }
        ExplorerState& state = panel->explorer;
        const VisibleRow info = state.rows[row];
        SelectSingleExplorerRow(*panel, row);
        const bool doubleClick =
            info.isDirectory && state.lastClickKey == info.key &&
            input.time >= state.lastClickTime &&
            input.time - state.lastClickTime <= kDoubleClickSeconds;
        if (doubleClick) {
            state.lastClickKey.clear();
            state.lastClickTime = -10000.0;
            if (info.root) {
                StartInlineRootEdit(*panel);
            } else {
                ToggleExplorerRow(*panel, row);
            }
        } else {
            state.lastClickKey = info.key;
            state.lastClickTime = input.time;
        }
        break;
    }
    case PressKind::Chevron: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row >= 0) {
            const Rect chevron = ExplorerChevronRect(panel->id, row);
            if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
                ToggleExplorerRow(*panel, row);
            }
        }
        break;
    }
    case PressKind::Row: {
        if (panel->type != PanelType::FileExplorer) {
            break;
        }
        const int row = FindExplorerRow(*panel, press_.rowKey);
        if (row >= 0 && ExplorerListRect(*panel).contains(input.mouseX, input.mouseY) &&
            ExplorerRowRect(panel->id, row).contains(input.mouseX, input.mouseY)) {
            ExplorerState& state = panel->explorer;
            const VisibleRow info = state.rows[row];
            if (press_.shift) {
                int anchorRow = FindExplorerRow(*panel, state.selectionAnchorKey);
                if (state.shiftAnchorPending && anchorRow >= 0) {
                    // The second Shift+click of a pair completes the range
                    // started by the first one, keeping earlier groups.
                    SelectExplorerRange(*panel, anchorRow, row);
                    state.shiftAnchorPending = false;
                    state.selectionAnchorKey.clear();
                    state.rangeBaseKeys.clear();
                    state.rangeBaseValid = false;
                } else if (anchorRow >= 0) {
                    // A plain or Ctrl click left an anchor: Shift+click
                    // extends from it once, then the next Shift+click starts
                    // a fresh range pair.
                    SelectExplorerRange(*panel, anchorRow, row);
                    state.shiftAnchorPending = false;
                    state.selectionAnchorKey.clear();
                    state.rangeBaseKeys.clear();
                    state.rangeBaseValid = false;
                } else {
                    // First Shift+click of a pair: remember the anchor and
                    // keep already completed groups selected.
                    state.rangeBaseKeys = state.selectedKeys;
                    state.rangeBaseValid = !state.rangeBaseKeys.empty();
                    state.selectedKeys.clear();
                    for (const std::wstring& key : state.rangeBaseKeys) {
                        state.selectedKeys.insert(key);
                    }
                    const std::wstring key = state.rows[row].key;
                    if (!key.empty()) {
                        state.selectedKeys.insert(key);
                        state.selectedKey = key;
                        state.selectionAnchorKey = key;
                        state.shiftAnchorPending = true;
                    }
                }
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                break;
            }
            if (press_.ctrl) {
                ToggleExplorerRowSelection(*panel, row);
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                break;
            }
            SelectSingleExplorerRow(*panel, row);
            const bool doubleClick =
                state.lastClickKey == info.key &&
                input.time >= state.lastClickTime &&
                input.time - state.lastClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                state.lastClickKey.clear();
                state.lastClickTime = -10000.0;
                if (info.isDirectory) {
                    ToggleExplorerRow(*panel, row);
                } else {
                    (void)OpenPathFromExplorer(ExplorerRowPath(*panel, info));
                }
            } else {
                state.lastClickKey = info.key;
                state.lastClickTime = input.time;
            }
        }
        break;
    }
    case PressKind::OutlinerChevron: {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            break;
        }
        const int row = FindOutlinerRow(*panel, press_.outlinerId);
        if (row >= 0) {
            const Rect chevron = OutlinerChevronRect(panel->id, row);
            if (!chevron.empty() && chevron.contains(input.mouseX, input.mouseY)) {
                ToggleOutlinerRow(*panel, row);
            }
        }
        break;
    }
    case PressKind::OutlinerRow: {
        if (panel->type != PanelType::SceneEditor || !panel->scene.loaded) {
            break;
        }
        const int row = FindOutlinerRow(*panel, press_.outlinerId);
        if (row >= 0 && OutlinerListRect(*panel).contains(input.mouseX, input.mouseY) &&
            OutlinerRowRect(panel->id, row).contains(input.mouseX, input.mouseY)) {
            SceneUiState& state = panel->scene;
            const OutlinerRow info = state.rows[row];
            if (press_.shift) {
                int anchorRow = state.selectionAnchor >= 0
                                    ? FindOutlinerRow(*panel, state.selectionAnchor)
                                    : -1;
                if (anchorRow < 0) {
                    anchorRow = row;
                }
                SelectOutlinerRange(*panel, anchorRow, row);
                state.selectionAnchor = state.rows[anchorRow].id;
                break;
            }
            if (press_.ctrl) {
                ToggleOutlinerRowSelection(*panel, row);
                break;
            }
            SelectSingleOutlinerRow(*panel, row);
            const bool doubleClick =
                info.expandable && state.lastClickId == info.id &&
                input.time >= state.lastClickTime &&
                input.time - state.lastClickTime <= kDoubleClickSeconds;
            if (doubleClick) {
                state.lastClickId = -1;
                state.lastClickTime = -10000.0;
                ToggleOutlinerRow(*panel, row);
            } else {
                state.lastClickId = info.id;
                state.lastClickTime = input.time;
            }
        }
        break;
    }
    default:
        break;
    }
}

int EditorWorkspace::FindSplitterAt(float x, float y) const {
    for (int i = 0; i < static_cast<int>(splitters_.size()); ++i) {
        if (splitters_[i].hit.contains(x, y)) {
            return i;
        }
    }
    return -1;
}

void EditorWorkspace::UpdateSplitterDrag(const UiInput& input) {
    LayoutNode* node = activeSplitter_.node;
    if (!node || node->leaf) {
        activeSplitter_ = SplitterHit{};
        return;
    }
    const Rect bounds = activeSplitter_.parent;
    float ratio = node->ratio;
    if (activeSplitter_.horizontal) {
        if (bounds.w <= 0.0f) {
            return;
        }
        const float position = input.mouseX - activeSplitter_.grabOffset;
        ratio = (position - bounds.x) / bounds.w;
    } else {
        if (bounds.h <= 0.0f) {
            return;
        }
        const float position = input.mouseY - activeSplitter_.grabOffset;
        ratio = (position - bounds.y) / bounds.h;
    }
    node->ratio = ClampSplitRatio(node, ratio, bounds);
}

void EditorWorkspace::UpdateDropTarget() {
    dropTargetId_ = -1;
    dropZone_ = DropZone::None;
    if (draggingPanelId_ < 0) {
        return;
    }
    Panel* target = nullptr;
    for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
        if ((*it)->id == draggingPanelId_) {
            continue;
        }
        if ((*it)->rect.contains(mouseX_, mouseY_)) {
            target = it->get();
            break;
        }
    }
    if (!target) {
        return;
    }
    const Rect& rect = target->rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const float left = (mouseX_ - rect.x) / rect.w;
    const float right = (rect.right() - mouseX_) / rect.w;
    const float top = (mouseY_ - rect.y) / rect.h;
    const float bottom = (rect.bottom() - mouseY_) / rect.h;
    const float nearest = std::min(std::min(left, right), std::min(top, bottom));
    DropZone zone = DropZone::Center;
    if (nearest < 0.25f) {
        if (nearest == left) {
            zone = DropZone::Left;
        } else if (nearest == right) {
            zone = DropZone::Right;
        } else if (nearest == top) {
            zone = DropZone::Top;
        } else {
            zone = DropZone::Bottom;
        }
    }
    dropTargetId_ = target->id;
    dropZone_ = zone;
}

void EditorWorkspace::PerformDrop(int draggedId, int targetId, DropZone zone) {
    if (draggedId == targetId || targetId < 0 || zone == DropZone::None) {
        return;
    }
    LayoutNode* draggedLeaf = FindLeafNode(draggedId);
    LayoutNode* targetLeaf = FindLeafNode(targetId);
    if (!draggedLeaf || !targetLeaf) {
        return;
    }
    if (zone == DropZone::Center) {
        std::swap(draggedLeaf->panelId, targetLeaf->panelId);
        activePanelId_ = draggedId;
        ComputeLayout();
        return;
    }
    if (!FindLeafNode(targetId)) {
        return;
    }
    std::unique_ptr<LayoutNode> draggedHolder = DetachLeaf(draggedId);
    if (!draggedHolder) {
        return;
    }
    const bool horizontal = zone == DropZone::Left || zone == DropZone::Right;
    const bool before = zone == DropZone::Left || zone == DropZone::Top;
    SurroundLeaf(targetLeaf, std::move(draggedHolder), before, horizontal);
    activePanelId_ = draggedId;
    ComputeLayout();
}

bool EditorWorkspace::UpdateFileDropTarget() {
    fileDropPanelId_ = -1;
    fileDropKey_.clear();
    fileDropDir_.clear();
    fileDropKind_ = FileDropKind::None;
    fileDropRendererIndex_ = -1;
    fileDropObjectId_ = -1;
    fileDropNodeId_ = -1;
    if (draggingFilesPanelId_ < 0 || draggingFiles_.empty()) {
        return false;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel) {
        return false;
    }
    auto singleValidFile = [&](bool (*accept)(const std::filesystem::path&))
        -> const std::filesystem::path* {
        if (draggingFiles_.size() != 1) {
            return nullptr;
        }
        const std::filesystem::path& source = draggingFiles_.front();
        std::error_code sourceEc;
        if (!accept(source) || !std::filesystem::is_regular_file(source, sourceEc)) {
            return nullptr;
        }
        return &source;
    };
    if (panel->type == PanelType::SceneEditor) {
        // Binding a scene only accepts drops on the scene editor's title bar.
        // This must be checked before the loaded-document guard: an unbound
        // scene editor has no scene yet, and dropping an .iscene onto its
        // title is exactly how the user opens the first scene in it.
        if (panel->headerRect.contains(mouseX_, mouseY_) &&
            singleValidFile(IsSceneFilePath) != nullptr) {
            fileDropPanelId_ = panel->id;
            fileDropKind_ = FileDropKind::ScenePanel;
            return true;
        }
        if (!panel->scene.loaded) {
            return false;
        }
        // A C++ script dropped on an object in the 3D view or on an object row
        // in the scene outliner compiles first and then attaches to it.
        if (singleValidFile(IsScriptFilePath) != nullptr) {
            const int hitObject = SceneScriptDropTargetObject(*panel, mouseX_, mouseY_);
            if (hitObject >= 0) {
                fileDropPanelId_ = panel->id;
                fileDropKind_ = FileDropKind::SceneScript;
                fileDropObjectId_ = hitObject;
                return true;
            }
        }
        // A material file dropped on a Mesh Renderer's read-only filename or
        // its 选择 button assigns that material to the renderer.
        if (singleValidFile(IsMaterialFilePath) != nullptr) {
            ClampScenePropertiesScroll(*panel);
            SceneUiState& state = panel->scene;
            const SceneObject* object = state.doc.FindObject(state.activeObject);
            const Rect prop = ScenePropertiesRect(*panel);
            if (object && prop.w > 0.0f && prop.contains(mouseX_, mouseY_)) {
                for (size_t r = 0; r < object->meshRenderers.size() &&
                                   r < state.propertyLayout.meshRenderers.size();
                     ++r) {
                    const SceneMeshRendererLayout& rendererLayout =
                        state.propertyLayout.meshRenderers[r];
                    const Rect& field = rendererLayout.fields[static_cast<int>(
                        ScenePropertyField::MeshRendererMaterialFile)];
                    const Rect& button = rendererLayout.materialFileButton;
                    if ((field.w > 1.0f && field.h > 1.0f && field.contains(mouseX_, mouseY_)) ||
                        (button.w > 1.0f && button.h > 1.0f &&
                         button.contains(mouseX_, mouseY_))) {
                        fileDropPanelId_ = panel->id;
                        fileDropKind_ = FileDropKind::SceneRendererMaterial;
                        fileDropRendererIndex_ = static_cast<int>(r);
                        fileDropObjectId_ = state.activeObject;
                        return true;
                    }
                }
            }
        }
        return false;
    }
    if (panel->type == PanelType::MaterialGraph) {
        if (!panel->material) {
            return false;
        }
        // An image file dropped on the Image Texture node's inspector card or
        // its choose button becomes that node's image.
        if (singleValidFile(IsImageFilePath) != nullptr) {
            const Rect target = panel->material->InspectorImageDropRect();
            if (target.w > 1.0f && target.h > 1.0f && target.contains(mouseX_, mouseY_)) {
                fileDropPanelId_ = panel->id;
                fileDropKind_ = FileDropKind::MaterialImage;
                fileDropNodeId_ = panel->material->SelectedNodeId();
                return true;
            }
        }
        // A material file can be dropped anywhere on the material panel,
        // including the toolbar, node canvas and inspector pane.
        if (singleValidFile(IsMaterialFilePath) != nullptr) {
            fileDropPanelId_ = panel->id;
            fileDropKind_ = FileDropKind::MaterialPanel;
            return true;
        }
        return false;
    }
    if (panel->type == PanelType::CodeEditor) {
        if (!panel->code) {
            return false;
        }
        // Dropping files on the title row or anywhere in the editor body opens
        // them as tabs in this code editor. Non-text files are accepted too.
        if (!panel->headerRect.contains(mouseX_, mouseY_) &&
            !CodeBodyRect(*panel).contains(mouseX_, mouseY_)) {
            return false;
        }
        bool anyRegularFile = false;
        for (const std::filesystem::path& source : draggingFiles_) {
            std::error_code sourceEc;
            if (std::filesystem::is_regular_file(source, sourceEc)) {
                anyRegularFile = true;
                break;
            }
        }
        if (!anyRegularFile) {
            return false;
        }
        fileDropPanelId_ = panel->id;
        fileDropKind_ = FileDropKind::CodePanel;
        return true;
    }
    if (panel->type != PanelType::FileExplorer || !panel->explorer.rootValid) {
        return false;
    }
    const int row = ExplorerRowAt(*panel, mouseX_, mouseY_);
    if (row < 0) {
        return false;
    }
    const VisibleRow& info = panel->explorer.rows[row];
    if (!info.isDirectory || info.pendingCreate) {
        return false;
    }
    const std::filesystem::path directory =
        info.root ? panel->explorer.root : std::filesystem::path(info.key);
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        return false;
    }
    bool anyValid = false;
    for (const std::filesystem::path& source : draggingFiles_) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (PathIsSame(directory, source.parent_path()) ||
            PathIsInsideOrEqualIgnoringCase(directory, source)) {
            continue;
        }
        anyValid = true;
        break;
    }
    if (!anyValid) {
        return false;
    }
    fileDropPanelId_ = panel->id;
    fileDropKind_ = FileDropKind::ExplorerDirectory;
    fileDropKey_ = info.key;
    fileDropDir_ = directory;
    return true;
}

void EditorWorkspace::PerformFileDrop(Panel& targetPanel,
                                      const std::filesystem::path& targetDirectory) {
    if (draggingFiles_.empty() || targetPanel.type != PanelType::FileExplorer ||
        !targetPanel.explorer.rootValid) {
        return;
    }
    std::error_code ec;
    if (targetDirectory.empty() || !std::filesystem::is_directory(targetDirectory, ec)) {
        return;
    }
    const std::vector<std::filesystem::path> sources = TopLevelPaths(draggingFiles_);
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& source : sources) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (PathIsSame(targetDirectory, source.parent_path()) ||
            PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            continue;
        }
        std::error_code moveEc;
        std::filesystem::rename(source, destination, moveEc);
        if (moveEc) {
            LogWarn("Failed to move '%s' to '%s': %s", platform::PathToUtf8(source).c_str(),
                    platform::PathToUtf8(destination).c_str(), moveEc.message().c_str());
            continue;
        }
        for (auto& other : panels_) {
            if (other->type == PanelType::FileExplorer) {
                EraseExpandedPrefix(other->explorer.expanded, source);
            }
        }
        EraseExplorerSelectionPaths(source);
        SyncCodeTabsForRename(source, destination);
        SyncScriptPathsForRename(source, destination);
        destinations.push_back(destination);
    }
    if (!destinations.empty()) {
        FinishPaste(targetPanel, targetDirectory, destinations);
    }
}

void EditorWorkspace::UpdateHoverSplitter() {
    hoverSplitterIndex_ = (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0)
                              ? -1
                              : FindSplitterAt(mouseX_, mouseY_);
    hoverSceneSplitterPanelId_ = (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0)
                                     ? -1
                                     : SceneSplitterAt(mouseX_, mouseY_);
    hoverSceneSideSplitterPanelId_ =
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
         boneDragPanelId_ >= 0)
            ? -1
            : SceneHorizontalSplitterAt(mouseX_, mouseY_);
    hoverSceneUvSplitterPanelId_ =
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
         boneDragPanelId_ >= 0)
            ? -1
            : SceneMaterialUvSplitterAt(mouseX_, mouseY_);
    hoverSceneActionSplitterPanelId_ =
        (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
         boneDragPanelId_ >= 0)
            ? -1
            : SceneActionSplitterAt(mouseX_, mouseY_);
}

void EditorWorkspace::UpdateCursor() {
    if (inlineEdit_.kind != InlineEditKind::None) {
        const Rect field = InlineEditRect();
        cursor_ = (field.w > 0.0f && field.h > 0.0f &&
                   field.contains(mouseX_, mouseY_))
                      ? CursorType::IBeam
                      : CursorType::Arrow;
        return;
    }
    if (HasScenePropertyEdit()) {
        const Panel* editPanel = FindPanel(propertyEdit_.panelId);
        Rect field;
        if (editPanel && editPanel->type == PanelType::SceneEditor) {
            field = ScenePropertyEditFieldRect(*editPanel);
        }
        cursor_ = (field.w > 0.0f && field.h > 0.0f && field.contains(mouseX_, mouseY_))
                      ? CursorType::IBeam
                      : CursorType::Arrow;
        return;
    }
    if (propertyPopup_.kind == PropertyPopupKind::ComponentPicker) {
        cursor_ = (propertyPopup_.searchRect.w > 1.0f &&
                   propertyPopup_.searchRect.contains(mouseX_, mouseY_))
                      ? CursorType::IBeam
                      : CursorType::Arrow;
        return;
    }
    for (const auto& scenePanel : panels_) {
        if (scenePanel->type != PanelType::SceneEditor || !scenePanel->scene.loaded) {
            continue;
        }
        const SceneActionState& action = scenePanel->sceneAction;
        if (!action.renaming && !action.fpsEditing && !action.curveEditor.open) {
            continue;
        }
        const SceneObject* object =
            scenePanel->scene.doc.FindObject(scenePanel->scene.activeObject);
        const int boneCount = object ? static_cast<int>(object->bones.size()) : 0;
        const SceneActionLayoutRects layout = ComputeSceneActionLayout(
            SceneActionDockRect(*scenePanel), scale_, action.collapsed, boneCount);
        if (action.curveEditor.open) {
            const SceneActionCurveLayoutRects curve =
                ComputeSceneActionCurveLayout(layout, scenePanel->rect, scale_);
            cursor_ = CursorType::Arrow;
            if (action.curveEditor.interpolation == SceneActionInterpolation::Custom &&
                curve.equationField.w > 0.0f &&
                curve.equationField.contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::IBeam;
            } else {
                bool overButton = curve.closeButton.contains(mouseX_, mouseY_) ||
                                  curve.applyButton.contains(mouseX_, mouseY_) ||
                                  curve.equationField.contains(mouseX_, mouseY_);
                for (int i = 0; i < kSceneActionCurvePresetCount && !overButton; ++i) {
                    overButton = curve.presets[i].contains(mouseX_, mouseY_);
                }
                if (!overButton && SceneActionIsEasingCurve(action.curveEditor.interpolation)) {
                    for (int i = 0; i < kSceneActionEasingCount; ++i) {
                        overButton = curve.easingButtons[i].contains(mouseX_, mouseY_);
                        if (overButton) {
                            break;
                        }
                    }
                }
                if (overButton) {
                    cursor_ = CursorType::Hand;
                }
            }
            return;
        }
        if (action.renaming) {
            cursor_ = layout.valid && layout.actionButton.contains(mouseX_, mouseY_)
                          ? CursorType::IBeam
                          : CursorType::Arrow;
            return;
        }
        if (action.fpsEditing) {
            cursor_ = layout.valid && layout.fpsValue.contains(mouseX_, mouseY_)
                          ? CursorType::IBeam
                          : CursorType::Arrow;
            return;
        }
    }
    if (modal_.kind != ModalKind::None) {
        if (modal_.confirmRect.contains(mouseX_, mouseY_) ||
            modal_.cancelRect.contains(mouseX_, mouseY_) ||
            modal_.discardRect.contains(mouseX_, mouseY_) ||
            (modal_.kind == ModalKind::PermanentDeleteConfirm &&
             modal_.checkboxRect.contains(mouseX_, mouseY_))) {
            cursor_ = CursorType::Hand;
        } else {
            cursor_ = CursorType::Arrow;
        }
        return;
    }
    if (actionMenu_.open) {
        for (int i = 0; i < ContextMenuItemCount(); ++i) {
            if (actionMenu_.enabled[i] &&
                actionMenu_.items[i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        if (actionMenu_.submenuOpen) {
            for (int i = 0; i < ContextMenuSubmenuCount(); ++i) {
                if (actionMenu_.submenuEnabled[i] &&
                    actionMenu_.submenuItems[i].contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
        }
        cursor_ = CursorType::Arrow;
        return;
    }
    if (draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 || outlinerDragPanelId_ >= 0 ||
        boneDragPanelId_ >= 0) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (sceneMarquee_.pressed) {
        cursor_ = sceneMarquee_.dragging ? CursorType::Hand : CursorType::Arrow;
        return;
    }
    if (sceneUvBox_.active) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (sceneDragPanelId_ >= 0) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (activeSceneSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (activeSceneSideSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    if (activeSceneUvSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (activeSceneActionSplitter_.panelId >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    if (activeSplitter_.node) {
        cursor_ = activeSplitter_.horizontal ? CursorType::ResizeHorizontal
                                             : CursorType::ResizeVertical;
        return;
    }
    if (hoverSplitterIndex_ >= 0 && hoverSplitterIndex_ < static_cast<int>(splitters_.size())) {
        cursor_ = splitters_[hoverSplitterIndex_].horizontal ? CursorType::ResizeHorizontal
                                                             : CursorType::ResizeVertical;
        return;
    }
    if (hoverSceneSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (hoverSceneSideSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    if (hoverSceneUvSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeHorizontal;
        return;
    }
    if (hoverSceneActionSplitterPanelId_ >= 0) {
        cursor_ = CursorType::ResizeVertical;
        return;
    }
    Panel* panel = PanelAt(mouseX_, mouseY_);
    if (!panel) {
        cursor_ = CursorType::Arrow;
        return;
    }
    if (panel->closeRect.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Hand;
        return;
    }
    if (panel->type == PanelType::MaterialGraph && panel->material) {
        const Rect materialBody = MaterialBodyArea(panel->rect, panel->headerRect);
        if (materialBody.contains(mouseX_, mouseY_)) {
            cursor_ = panel->material->Cursor();
            return;
        }
    }
    if (panel->type == PanelType::SceneEditor && !panel->scenePath.empty()) {
        if (scenePrimitivePanel_.active) {
            // The primitive HUD is a live text field: show the I-beam just
            // like the G / R / S numeric bar.
            cursor_ = CursorType::IBeam;
            return;
        }
        if (sceneSubdivide_.active) {
            // The cut count is typed, not clicked: keep the plain arrow cursor
            // while the modal bottom bar owns the input.
            cursor_ = CursorType::Arrow;
            return;
        }
        if (sceneKnife_.active || sceneDeleteMenu_.open || sceneSeparateMenu_.open) {
            cursor_ = CursorType::Arrow;
            return;
        }
        Vec3 gizmoDir;
        if (SceneGizmoHit(*panel, mouseX_, mouseY_, gizmoDir)) {
            cursor_ = CursorType::Hand;
            return;
        }
        if (panel->scene.loaded) {
            for (int i = 0; i < kSceneViewportModeCount; ++i) {
                const Rect segment =
                    SceneViewportModeRect(panel->id, static_cast<SceneViewportMode>(i));
                if (segment.w > 0.0f && segment.contains(mouseX_, mouseY_)) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
            if (panel->scene.editMode) {
                for (int i = 0; i < 3; ++i) {
                    const Rect tab =
                        SceneEditSelectModeRect(panel->id, static_cast<SceneMeshSelectMode>(i));
                    if (tab.w > 0.0f && tab.contains(mouseX_, mouseY_)) {
                        cursor_ = CursorType::Hand;
                        return;
                    }
                }
                const Rect extrude = SceneEditExtrudeButtonRect(panel->id);
                if (extrude.w > 0.0f && extrude.contains(mouseX_, mouseY_) &&
                    !panel->scene.editSelected.empty()) {
                    cursor_ = CursorType::Hand;
                    return;
                }
                const Rect subdivide = SceneEditSubdivideButtonRect(panel->id);
                if (subdivide.w > 0.0f && subdivide.contains(mouseX_, mouseY_) &&
                    !panel->scene.editSelected.empty()) {
                    cursor_ = CursorType::Hand;
                    return;
                }
            }
            if (panel->scene.materialMode) {
                for (int i = 0;; ++i) {
                    const Rect button = SceneMaterialButtonRect(panel->id, i);
                    if (button.w <= 0.0f || button.h <= 0.0f) {
                        break;
                    }
                    if (button.contains(mouseX_, mouseY_)) {
                        cursor_ = CursorType::Hand;
                        return;
                    }
                }
                const Rect uvPanel = SceneMaterialUvPanelRect(panel->id);
                if (uvPanel.w > 0.0f && uvPanel.contains(mouseX_, mouseY_)) {
                    bool overButton = false;
                    for (int index = 0; index < 3; ++index) {
                        const Rect button = index == 0   ? SceneMaterialUvResetRect(panel->id)
                                             : index == 1 ? SceneMaterialUvFitRect(panel->id)
                                                          : SceneMaterialUvRotateRect(panel->id);
                        if (button.w > 1.0f && button.contains(mouseX_, mouseY_)) {
                            overButton = true;
                            break;
                        }
                    }
                    for (int index = 0; index < 3 && !overButton; ++index) {
                        const Rect button = SceneMaterialUvToolRect(panel->id, index);
                        overButton = button.w > 1.0f && button.contains(mouseX_, mouseY_);
                    }
                    for (int index = 0; index < 3 && !overButton; ++index) {
                        const Rect tab = SceneMaterialUvModeRect(panel->id, index);
                        overButton = tab.w > 1.0f && tab.contains(mouseX_, mouseY_);
                    }
                    const Rect uvCanvas = SceneMaterialUvCanvasRect(panel->id);
                    const bool overCanvas =
                        uvCanvas.w > 1.0f && uvCanvas.h > 1.0f &&
                        uvCanvas.inset(-S(8.0f)).contains(mouseX_, mouseY_);
                    cursor_ = (overButton || overCanvas) ? CursorType::Hand : CursorType::Arrow;
                    return;
                }
            }
            if (SceneBodyRect(*panel).contains(mouseX_, mouseY_) &&
                hoverSceneObjectId_ >= 0) {
                cursor_ = CursorType::Hand;
                return;
            }
            if (SceneOutlinerRect(*panel).contains(mouseX_, mouseY_)) {
                cursor_ = OutlinerRowAt(*panel, mouseX_, mouseY_) >= 0 ? CursorType::Hand
                                                                      : CursorType::Arrow;
                return;
            }
            if (ScenePropertiesRect(*panel).contains(mouseX_, mouseY_)) {
                const SceneUiState& state = panel->scene;
                bool interactive = state.propertyLayout.componentsHeader.contains(mouseX_, mouseY_) ||
                                   (state.componentsExpanded &&
                                    state.propertyLayout.transformHeader.contains(mouseX_, mouseY_));
                for (int i = 0; !interactive && i < static_cast<int>(ScenePropertyField::Count); ++i) {
                    const Rect field = state.propertyLayout.fields[i];
                    if (field.w > 1.0f && field.h > 1.0f &&
                        field.contains(mouseX_, mouseY_)) {
                        interactive = true;
                    }
                }
                for (size_t r = 0; !interactive &&
                                   r < state.propertyLayout.meshRenderers.size(); ++r) {
                    const SceneMeshRendererLayout& layout =
                        state.propertyLayout.meshRenderers[r];
                    if ((layout.header.w > 1.0f &&
                         layout.header.contains(mouseX_, mouseY_)) ||
                        (layout.removeButton.w > 1.0f &&
                         layout.removeButton.contains(mouseX_, mouseY_))) {
                        interactive = true;
                        break;
                    }
                    for (int i = 0; i < static_cast<int>(ScenePropertyField::Count); ++i) {
                        const Rect& field = layout.fields[i];
                        if (field.w > 1.0f && field.h > 1.0f &&
                            field.contains(mouseX_, mouseY_)) {
                            interactive = true;
                            break;
                        }
                    }
                }
                cursor_ = interactive ? CursorType::Hand : CursorType::Arrow;
                return;
            }
        }
    }
    if (panel->type == PanelType::FileExplorer) {
        if (ExplorerTitleRect(*panel).contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::Arrow;
            return;
        }
        const int row = ExplorerRowAt(*panel, mouseX_, mouseY_);
        if (row >= 0) {
            cursor_ = CursorType::Hand;
            return;
        }
    } else if (panel->type == PanelType::CodeEditor && panel->code) {
        panel->code->UpdateCursorAt(mouseX_, mouseY_);
        cursor_ = panel->code->Cursor();
        return;
    } else if (panel->headerRect.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Arrow;
        return;
    }
    cursor_ = CursorType::Arrow;
}
