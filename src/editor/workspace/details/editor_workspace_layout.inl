// Scene discovery, panel bookkeeping, split layout tree, and splitter calculations.

std::string EditorWorkspace::ProjectName() const {
    if (projectRoot_.empty()) {
        return {};
    }
    std::string name = ReadProjectName(projectRoot_);
    if (name.empty()) {
        name = platform::PathToUtf8(projectRoot_.filename());
    }
    return name;
}

bool EditorWorkspace::SetProjectName(const std::string& name, std::string* error) {
    const auto fail = [&](const std::string& message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (projectRoot_.empty()) {
        return fail("项目路径无效");
    }
    const std::string trimmed = TrimAscii(name);
    const std::string validation = ValidateProjectName(trimmed);
    if (!validation.empty()) {
        return fail(validation);
    }
    const std::filesystem::path metadataPath = projectRoot_ / L"project.intro";
    json metadata = json::object();
    std::error_code ec;
    if (std::filesystem::is_regular_file(metadataPath, ec)) {
        std::ifstream input(metadataPath, std::ios::binary);
        if (input) {
            try {
                const json parsed = json::parse(input);
                if (parsed.is_object()) {
                    metadata = parsed;
                }
            } catch (...) {
            }
        }
    }
    metadata["name"] = trimmed;
    std::string writeError;
    if (!platform::WriteFileAtomically(metadataPath, metadata.dump(2) + "\n", &writeError)) {
        return fail(std::string(Tr("无法写入 project.intro：")) + writeError);
    }
    if (error) {
        error->clear();
    }
    return true;
}

std::vector<std::filesystem::path> EditorWorkspace::ProjectSceneFiles() const {
    return ListProjectSceneFiles(projectRoot_);
}

std::filesystem::path EditorWorkspace::DefaultScenePath() const {
    return LoadProjectSceneList(projectRoot_).defaultScene;
}

std::vector<std::filesystem::path> EditorWorkspace::ProjectIncludedScenes() const {
    return LoadProjectSceneList(projectRoot_).includedScenes;
}

bool EditorWorkspace::ProjectSceneIsIncluded(const std::filesystem::path& path) const {
    return ProjectSceneListContains(ProjectIncludedScenes(), path);
}

bool EditorWorkspace::SetDefaultScenePath(const std::filesystem::path& path) {
    if (projectRoot_.empty() || path.empty()) {
        return false;
    }
    if (!ProjectSceneListContains(ProjectSceneFiles(), path)) {
        return false;
    }
    ProjectSceneList list = LoadProjectSceneList(projectRoot_);
    if (!ProjectSceneListContains(list.includedScenes, path)) {
        list.includedScenes.push_back(path);
    }
    return SaveProjectSceneList(projectRoot_, path, list.includedScenes);
}

bool EditorWorkspace::AddProjectIncludedScene(const std::filesystem::path& path,
                                              std::string* error) {
    const auto fail = [&](const char* text) {
        if (error) {
            *error = text;
        }
        return false;
    };
    if (!ProjectSceneListContains(ProjectSceneFiles(), path)) {
        return fail("只能添加项目内存在的 .iscene 场景文件");
    }
    ProjectSceneList list = LoadProjectSceneList(projectRoot_);
    if (ProjectSceneListContains(list.includedScenes, path)) {
        return fail("该场景已在包含场景列表中");
    }
    list.includedScenes.push_back(path);
    std::string saveError;
    if (!SaveProjectSceneList(projectRoot_, list.defaultScene, list.includedScenes,
                              &saveError)) {
        return fail(saveError.c_str());
    }
    if (error) {
        error->clear();
    }
    return true;
}

bool EditorWorkspace::RemoveProjectIncludedScene(const std::filesystem::path& path,
                                                 std::string* error) {
    const auto fail = [&](const char* text) {
        if (error) {
            *error = text;
        }
        return false;
    };
    ProjectSceneList list = LoadProjectSceneList(projectRoot_);
    const int index = FindProjectSceneIndex(list.includedScenes, path);
    if (index < 0) {
        return fail("该场景不在包含场景列表中");
    }
    if (SameProjectScenePath(list.defaultScene, path)) {
        return fail("默认场景必须保留在包含场景列表中");
    }
    list.includedScenes.erase(list.includedScenes.begin() + index);
    std::string saveError;
    if (!SaveProjectSceneList(projectRoot_, list.defaultScene, list.includedScenes,
                              &saveError)) {
        return fail(saveError.c_str());
    }
    if (error) {
        error->clear();
    }
    return true;
}

float EditorWorkspace::ProjectFixedInterval() const {
    constexpr float kDefaultInterval = 0.02f;
    if (projectRoot_.empty()) {
        return kDefaultInterval;
    }
    const std::filesystem::path metadataPath = projectRoot_ / L"project.intro";
    std::ifstream input(metadataPath, std::ios::binary);
    if (!input) {
        return kDefaultInterval;
    }
    try {
        const json metadata = json::parse(input);
        if (metadata.is_object() && metadata.contains("fixedTimestep") &&
            metadata["fixedTimestep"].is_number()) {
            const double value = metadata["fixedTimestep"].get<double>();
            if (std::isfinite(value) && value > 0.0) {
                return static_cast<float>(std::clamp(value, 0.001, 10.0));
            }
        }
    } catch (...) {
    }
    return kDefaultInterval;
}

bool EditorWorkspace::SetProjectFixedInterval(float seconds) {
    if (projectRoot_.empty() || !std::isfinite(seconds) || !(seconds > 0.0f)) {
        return false;
    }
    seconds = std::clamp(seconds, 0.001f, 10.0f);
    const std::filesystem::path metadataPath = projectRoot_ / L"project.intro";
    json metadata = json::object();
    {
        std::ifstream input(metadataPath, std::ios::binary);
        if (input) {
            try {
                const json parsed = json::parse(input);
                if (parsed.is_object()) {
                    metadata = parsed;
                }
            } catch (...) {
            }
        }
    }
    metadata["fixedTimestep"] = static_cast<double>(seconds);
    std::string error;
    if (!platform::WriteFileAtomically(metadataPath, metadata.dump(2) + "\n", &error)) {
        LogWarn("Could not save project fixed timestep to '%s': %s",
                platform::PathToUtf8(metadataPath).c_str(), error.c_str());
        return false;
    }
    return true;
}

namespace {

int ReadProjectIntegerSetting(const std::filesystem::path& root, const char* key, int fallback,
                              int minimum, int maximum) {
    if (root.empty()) {
        return fallback;
    }
    std::ifstream input(root / L"project.intro", std::ios::binary);
    if (!input) {
        return fallback;
    }
    try {
        const json metadata = json::parse(input);
        if (metadata.is_object() && metadata.contains(key) && metadata[key].is_number()) {
            const double value = metadata[key].get<double>();
            if (std::isfinite(value)) {
                return std::clamp(static_cast<int>(std::lround(value)), minimum, maximum);
            }
        }
    } catch (...) {
    }
    return fallback;
}

bool WriteProjectIntegerSetting(const std::filesystem::path& root, const char* key, int value,
                                const char* label) {
    if (root.empty()) {
        return false;
    }
    const std::filesystem::path metadataPath = root / L"project.intro";
    json metadata = json::object();
    {
        std::ifstream input(metadataPath, std::ios::binary);
        if (input) {
            try {
                const json parsed = json::parse(input);
                if (parsed.is_object()) {
                    metadata = parsed;
                }
            } catch (...) {
            }
        }
    }
    metadata[key] = value;
    std::string error;
    if (!platform::WriteFileAtomically(metadataPath, metadata.dump(2) + "\n", &error)) {
        LogWarn("Could not save project %s to '%s': %s", label,
                platform::PathToUtf8(metadataPath).c_str(), error.c_str());
        return false;
    }
    return true;
}

} // namespace

int EditorWorkspace::ProjectRenderFps() const {
    return ReadProjectIntegerSetting(projectRoot_, "renderFps", 30, 1, 240);
}

bool EditorWorkspace::SetProjectRenderFps(int fps) {
    if (fps < 1 || fps > 240) {
        return false;
    }
    return WriteProjectIntegerSetting(projectRoot_, "renderFps", fps, "render FPS");
}

int EditorWorkspace::ProjectRenderEndFrame() const {
    return ReadProjectIntegerSetting(projectRoot_, "renderEndFrame", 300, 1, 100000);
}

bool EditorWorkspace::SetProjectRenderEndFrame(int endFrame) {
    if (endFrame < 1 || endFrame > 100000) {
        return false;
    }
    return WriteProjectIntegerSetting(projectRoot_, "renderEndFrame", endFrame,
                                      "render end frame");
}

EditorWorkspace::~EditorWorkspace() {
    if (scriptCompileThread_.joinable()) {
        scriptCompileThread_.join();
    }
    for (void* handle : runProcesses_) {
        CloseHandle(static_cast<HANDLE>(handle));
    }
    runProcesses_.clear();
}

MaterialEditor* EditorWorkspace::MaterialPanel(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::MaterialGraph ? panel->material.get() : nullptr;
}

const MaterialEditor* EditorWorkspace::MaterialPanel(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::MaterialGraph ? panel->material.get() : nullptr;
}

Terminal* EditorWorkspace::TerminalPanel(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal || panel->terminals.empty()) {
        return nullptr;
    }
    const int index = std::clamp(panel->activeTerminal, 0,
                                 static_cast<int>(panel->terminals.size()) - 1);
    return panel->terminals[static_cast<size_t>(index)].terminal.get();
}

const Terminal* EditorWorkspace::TerminalPanel(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal || panel->terminals.empty()) {
        return nullptr;
    }
    const int index = std::clamp(panel->activeTerminal, 0,
                                 static_cast<int>(panel->terminals.size()) - 1);
    return panel->terminals[static_cast<size_t>(index)].terminal.get();
}

int EditorWorkspace::TerminalTabCount(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal
               ? static_cast<int>(panel->terminals.size())
               : 0;
}

Terminal* EditorWorkspace::TerminalTab(int panelId, int index) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal || index < 0 ||
        index >= static_cast<int>(panel->terminals.size())) {
        return nullptr;
    }
    return panel->terminals[static_cast<size_t>(index)].terminal.get();
}

const Terminal* EditorWorkspace::TerminalTab(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal || index < 0 ||
        index >= static_cast<int>(panel->terminals.size())) {
        return nullptr;
    }
    return panel->terminals[static_cast<size_t>(index)].terminal.get();
}

int EditorWorkspace::ActiveTerminalTab(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal || panel->terminals.empty()) {
        return -1;
    }
    return std::clamp(panel->activeTerminal, 0,
                      static_cast<int>(panel->terminals.size()) - 1);
}

void EditorWorkspace::AddTerminalSessionToPanel(Panel& panel) {
    auto terminal = std::make_unique<Terminal>(fonts_);
    terminal->SetScale(scale_);
    std::error_code terminalEc;
    const std::filesystem::path terminalCwd =
        projectRoot_.empty() ? std::filesystem::current_path(terminalEc) : projectRoot_;
    if (!terminalCwd.empty()) {
        terminal->Start(terminalCwd);
    }
    Panel::TerminalSession session;
    const int number = panel.nextTerminalNumber++;
    session.title = number <= 1 ? std::string(Tr("终端")) : std::string(Tr("终端 ")) + std::to_string(number);
    session.terminal = std::move(terminal);
    panel.terminals.push_back(std::move(session));
}

int EditorWorkspace::AddTerminalTab(int panelId) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal) {
        return -1;
    }
    if (static_cast<int>(panel->terminals.size()) >= kMaxTerminalTabs) {
        return -1;
    }
    AddTerminalSessionToPanel(*panel);
    panel->activeTerminal = static_cast<int>(panel->terminals.size()) - 1;
    activePanelId_ = panelId;
    EnsureTerminalTabVisible(*panel);
    return panel->activeTerminal;
}

bool EditorWorkspace::SelectTerminalTab(int panelId, int index) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal || index < 0 ||
        index >= static_cast<int>(panel->terminals.size())) {
        return false;
    }
    panel->activeTerminal = index;
    activePanelId_ = panelId;
    EnsureTerminalTabVisible(*panel);
    return true;
}

bool EditorWorkspace::CloseTerminalTab(int panelId, int index) {
    Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal || index < 0 ||
        index >= static_cast<int>(panel->terminals.size())) {
        return false;
    }
    if (panel->terminals.size() <= 1) {
        ClosePanelInternal(panelId);
        return true;
    }
    panel->terminals.erase(panel->terminals.begin() + index);
    if (panel->activeTerminal >= static_cast<int>(panel->terminals.size())) {
        panel->activeTerminal = static_cast<int>(panel->terminals.size()) - 1;
    } else if (panel->activeTerminal > index) {
        --panel->activeTerminal;
    }
    EnsureTerminalTabVisible(*panel);
    return true;
}

EditorWorkspace::TerminalTabLayout EditorWorkspace::ComputeTerminalTabLayout(
    const Panel& panel) const {
    TerminalTabLayout layout;
    const Rect body = MaterialBodyArea(panel.rect, panel.headerRect);
    if (body.w <= 1.0f || body.h <= 1.0f) {
        return layout;
    }
    layout.body = body;
    layout.content = body;
    const int count = static_cast<int>(panel.terminals.size());
    if (count <= 0) {
        return layout;
    }
    // Right-hand vertical tab strip (VS Code style). Keep a minimum content
    // width so the terminal stays usable in narrow splits. The strip width is
    // driven by the draggable divider (a fraction of the body width).
    const float maxWidth = std::max(0.0f, body.w - S(180.0f));
    float stripWidth = std::min(S(142.0f), maxWidth);
    if (panel.terminalTabsRatio > 0.0f) {
        stripWidth = std::clamp(body.w * panel.terminalTabsRatio, S(84.0f),
                                std::max(S(84.0f), maxWidth));
        stripWidth = std::min(stripWidth, maxWidth);
    }
    if (stripWidth < S(72.0f)) {
        return layout;
    }
    layout.strip = {body.right() - stripWidth, body.y, stripWidth, body.h};
    layout.content = {body.x, body.y, body.w - stripWidth, body.h};
    layout.divider = {layout.strip.x - S(3.5f), body.y, S(7.0f), body.h};

    const float padX = S(6.0f);
    const float padY = S(6.0f);
    const float rowH = S(28.0f);
    const float gap = S(2.0f);
    const float addH = S(26.0f);
    const float closeSize = S(20.0f);
    const float available = layout.strip.h - padY * 2.0f - addH - gap;
    const int visibleRows =
        std::max(1, static_cast<int>(std::floor((available + gap) / (rowH + gap))));
    const int maxScroll = std::max(0, count - visibleRows);
    const int first = std::clamp(panel.terminalTabScroll, 0, maxScroll);
    layout.firstTab = first;
    layout.visibleRows = visibleRows;
    layout.totalTabs = count;
    const bool needScroll = count > visibleRows;
    const float rightPad = needScroll ? S(14.0f) : padX;

    float y = layout.strip.y + padY;
    for (int i = first; i < count && static_cast<int>(layout.tabs.size()) < visibleRows; ++i) {
        const Rect row{layout.strip.x + padX, y, layout.strip.w - padX - rightPad, rowH};
        if (row.bottom() > layout.strip.bottom() - padY) {
            break;
        }
        layout.tabs.push_back(row);
        layout.closes.push_back({row.right() - closeSize - S(2.0f),
                                 row.y + (row.h - closeSize) * 0.5f, closeSize, closeSize});
        y = row.bottom() + gap;
    }
    const Rect addButton{layout.strip.x + padX, y, layout.strip.w - padX - rightPad, addH};
    if (addButton.bottom() <= layout.strip.bottom() - padY) {
        layout.addButton = addButton;
    }
    if (needScroll && !layout.tabs.empty()) {
        const float trackW = S(6.0f);
        layout.scrollbarTrack = {layout.strip.right() - S(4.0f) - trackW,
                                 layout.strip.y + padY, trackW,
                                 layout.strip.h - padY * 2.0f};
        const float trackH = layout.scrollbarTrack.h;
        const float thumbH = std::min(
            trackH, std::max(S(26.0f), trackH * static_cast<float>(visibleRows) /
                                            static_cast<float>(count)));
        const float frac =
            maxScroll > 0 ? static_cast<float>(first) / static_cast<float>(maxScroll) : 0.0f;
        const float thumbY =
            layout.scrollbarTrack.y + (trackH - thumbH) * std::clamp(frac, 0.0f, 1.0f);
        layout.scrollbarThumb = {layout.scrollbarTrack.x, thumbY, trackW, thumbH};
    }
    return layout;
}

void EditorWorkspace::EnsureTerminalTabVisible(Panel& panel) {
    if (panel.terminals.empty()) {
        panel.terminalTabScroll = 0;
        return;
    }
    const TerminalTabLayout layout = ComputeTerminalTabLayout(panel);
    const int visible = std::max(1, layout.visibleRows);
    const int count = static_cast<int>(panel.terminals.size());
    const int maxScroll = std::max(0, count - visible);
    int scroll = std::clamp(panel.terminalTabScroll, 0, maxScroll);
    const int active = std::clamp(panel.activeTerminal, 0, count - 1);
    if (active < scroll) {
        scroll = active;
    } else if (active >= scroll + visible) {
        scroll = active - visible + 1;
    }
    panel.terminalTabScroll = std::clamp(scroll, 0, maxScroll);
}

std::string EditorWorkspace::TerminalTabTitleFor(const Panel& panel, int index) const {
    if (index < 0 || index >= static_cast<int>(panel.terminals.size())) {
        return {};
    }
    const Panel::TerminalSession& session = panel.terminals[static_cast<size_t>(index)];
    if (!session.terminal) {
        return session.title;
    }
    const std::filesystem::path cwd = session.terminal->WorkingDirectory();
    if (cwd.empty()) {
        return session.title;
    }
    const std::filesystem::path normalizedCwd = cwd.lexically_normal();
    if (projectRoot_.empty()) {
        const std::string name = platform::PathToUtf8(normalizedCwd.filename());
        return name.empty() ? session.title : name;
    }
    const std::filesystem::path normalizedRoot = projectRoot_.lexically_normal();
    std::string rootName = projectDisplayName_;
    if (rootName.empty()) {
        rootName = platform::PathToUtf8(normalizedRoot.filename());
    }
    if (rootName.empty()) {
        rootName = "项目";
    }
    std::string rootText = platform::PathToUtf8(normalizedRoot);
    std::string cwdText = platform::PathToUtf8(normalizedCwd);
    auto trimSeparators = [](std::string& text) {
        while (text.size() > 3 && (text.back() == '\\' || text.back() == '/')) {
            text.pop_back();
        }
    };
    trimSeparators(rootText);
    trimSeparators(cwdText);
    auto lower = [](std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        return text;
    };
    const std::string rootLower = lower(rootText);
    const std::string cwdLower = lower(cwdText);
    if (cwdLower == rootLower) {
        return rootName;
    }
    if (cwdLower.size() > rootLower.size() &&
        cwdLower.compare(0, rootLower.size(), rootLower) == 0 &&
        (cwdLower[rootLower.size()] == '\\' || cwdLower[rootLower.size()] == '/')) {
        return cwdText.substr(rootLower.size() + 1);
    }
    const std::string name = platform::PathToUtf8(normalizedCwd.filename());
    return name.empty() ? cwdText : name;
}

Rect EditorWorkspace::TerminalTabsRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal ? ComputeTerminalTabLayout(*panel).strip
                                                       : Rect{};
}

Rect EditorWorkspace::TerminalTabRect(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal) {
        return {};
    }
    const TerminalTabLayout layout = ComputeTerminalTabLayout(*panel);
    const int slot = index - layout.firstTab;
    if (slot < 0 || slot >= static_cast<int>(layout.tabs.size())) {
        return {};
    }
    return layout.tabs[static_cast<size_t>(slot)];
}

Rect EditorWorkspace::TerminalTabCloseRect(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    if (!panel || panel->type != PanelType::Terminal) {
        return {};
    }
    const TerminalTabLayout layout = ComputeTerminalTabLayout(*panel);
    const int slot = index - layout.firstTab;
    if (slot < 0 || slot >= static_cast<int>(layout.closes.size())) {
        return {};
    }
    return layout.closes[static_cast<size_t>(slot)];
}

Rect EditorWorkspace::TerminalAddButtonRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal ? ComputeTerminalTabLayout(*panel).addButton
                                                       : Rect{};
}

Rect EditorWorkspace::TerminalTabsDividerRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal ? ComputeTerminalTabLayout(*panel).divider
                                                       : Rect{};
}

Rect EditorWorkspace::TerminalTabScrollbarRect(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal
               ? ComputeTerminalTabLayout(*panel).scrollbarThumb
               : Rect{};
}

int EditorWorkspace::TerminalTabFirstVisible(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal
               ? ComputeTerminalTabLayout(*panel).firstTab
               : 0;
}

float EditorWorkspace::TerminalTabsRatio(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal ? panel->terminalTabsRatio : 0.0f;
}

std::string EditorWorkspace::TerminalTabTitle(int panelId, int index) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::Terminal
               ? TerminalTabTitleFor(*panel, index)
               : std::string();
}

void EditorWorkspace::PreloadFonts() {
    const float dips[] = {11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 16.0f};
    for (float dip : dips) {
        const int px = Px(dip);
        fonts_.PrebakeAscii(kFaceRegular, px);
        fonts_.PrebakeAscii(kFaceBold, px);
        fonts_.PrebakeAscii(FontAtlas::kFaceMono, px);
    }
}

Rect EditorWorkspace::WorkArea() const {
    // Floating windows have no menu bar: their panels fill the client area.
    const float top = targetContainer_ == 0 ? S(kEditorMenuBarHeight) : 0.0f;
    return {0.0f, top, width_, std::max(0.0f, height_ - top)};
}

EditorWorkspace::Panel* EditorWorkspace::FindPanel(int panelId) {
    for (auto& panel : panels_) {
        if (panel->id == panelId) {
            return panel.get();
        }
    }
    return nullptr;
}

const EditorWorkspace::Panel* EditorWorkspace::FindPanel(int panelId) const {
    for (const auto& panel : panels_) {
        if (panel->id == panelId) {
            return panel.get();
        }
    }
    return nullptr;
}

EditorWorkspace::Panel* EditorWorkspace::PanelAt(float x, float y) {
    for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
        if ((*it)->rect.contains(x, y)) {
            return it->get();
        }
    }
    return nullptr;
}

const EditorWorkspace::Panel* EditorWorkspace::PanelAt(float x, float y) const {
    for (auto it = panels_.rbegin(); it != panels_.rend(); ++it) {
        if ((*it)->rect.contains(x, y)) {
            return it->get();
        }
    }
    return nullptr;
}

int EditorWorkspace::PanelIndex(int panelId) const {
    for (int i = 0; i < static_cast<int>(panels_.size()); ++i) {
        if (panels_[i]->id == panelId) {
            return i;
        }
    }
    return -1;
}

EditorWorkspace::LayoutNode* EditorWorkspace::FindLeafNode(int panelId) {
    const Panel* panel = FindPanel(panelId);
    if (!panel) {
        return nullptr;
    }
    LayoutNode* root = nullptr;
    if (panel->containerId == 0) {
        root = root_.get();
    } else {
        auto it = floatingContainers_.find(panel->containerId);
        if (it != floatingContainers_.end()) {
            root = it->second.root.get();
        }
    }
    if (!root) {
        return nullptr;
    }
    std::vector<LayoutNode*> stack;
    stack.push_back(root);
    while (!stack.empty()) {
        LayoutNode* node = stack.back();
        stack.pop_back();
        if (!node) {
            continue;
        }
        if (node->leaf) {
            if (node->panelId == panelId) {
                return node;
            }
            continue;
        }
        if (node->first) {
            stack.push_back(node->first.get());
        }
        if (node->second) {
            stack.push_back(node->second.get());
        }
    }
    return nullptr;
}

void EditorWorkspace::ComputeLayout() {
    splitters_.clear();
    for (auto& panel : panels_) {
        panel->rect = {};
        panel->headerRect = {};
        panel->closeRect = {};
    }
    if (targetContainer_ == 0) {
        if (root_) {
            ComputeRects(root_.get(), WorkArea());
            CollectSplitters(root_.get(), 0);
        }
    } else {
        auto it = floatingContainers_.find(targetContainer_);
        if (it != floatingContainers_.end() && it->second.root) {
            const Rect bounds{0.0f, 0.0f, width_, height_};
            ComputeRects(it->second.root.get(), bounds);
            CollectSplitters(it->second.root.get(), targetContainer_);
        }
    }
    for (auto& panel : panels_) {
        const Rect& rect = panel->rect;
        if (rect.w <= 0.0f || rect.h <= 0.0f) {
            continue;
        }
        if (panel->type == PanelType::FileExplorer) {
            // File explorers have no separate header: the pinned project-root
            // row doubles as the title bar, so the close button lives there.
            panel->headerRect = {};
            const float titleHeight = std::min(S(kExplorerRowHeight), rect.h);
            const float closeSize =
                std::min(S(26.0f), std::max(0.0f, titleHeight - S(2.0f)));
            if (closeSize > 0.0f) {
                panel->closeRect = {rect.right() - S(5.0f) - closeSize,
                                    rect.y + (titleHeight - closeSize) * 0.5f, closeSize,
                                    closeSize};
            }
            continue;
        }
        if (panel->type == PanelType::SceneEditor || panel->type == PanelType::MaterialGraph ||
            panel->type == PanelType::CodeEditor || panel->type == PanelType::Terminal) {
            // The scene editor, material blueprint and code editor share one
            // short pinned title row like the explorer's root row: same
            // background colour and 26 DIP height, with an icon on the left
            // and the document name on the right.
            const float titleHeight = std::min(S(kExplorerRowHeight), rect.h);
            panel->headerRect = {rect.x, rect.y, rect.w, std::max(0.0f, titleHeight)};
            const float closeSize =
                std::min(S(26.0f), std::max(0.0f, titleHeight - S(2.0f)));
            if (closeSize > 0.0f) {
                panel->closeRect = {rect.right() - S(5.0f) - closeSize,
                                    rect.y + (titleHeight - closeSize) * 0.5f, closeSize,
                                    closeSize};
            }
            continue;
        }
        const float headerHeight = std::min(S(kPanelHeaderHeight), rect.h);
        panel->headerRect = {rect.x, rect.y, rect.w, headerHeight};
        const float closeSize = std::min(S(26.0f), std::max(0.0f, headerHeight - S(2.0f)));
        if (closeSize > 0.0f) {
            panel->closeRect = {rect.right() - S(5.0f) - closeSize,
                                rect.y + (headerHeight - closeSize) * 0.5f, closeSize,
                                closeSize};
        }
    }
}

void EditorWorkspace::ComputeRects(LayoutNode* node, const Rect& bounds) {
    if (!node) {
        return;
    }
    node->bounds = bounds;
    if (node->leaf) {
        if (Panel* panel = FindPanel(node->panelId)) {
            panel->rect = bounds;
        }
        return;
    }
    const float ratio = ClampSplitRatio(node, node->ratio, bounds);
    if (node->horizontal) {
        const float firstWidth = bounds.w * ratio;
        const Rect firstRect{bounds.x, bounds.y, firstWidth, bounds.h};
        const Rect secondRect{bounds.x + firstWidth, bounds.y,
                              std::max(0.0f, bounds.w - firstWidth), bounds.h};
        ComputeRects(node->first.get(), firstRect);
        ComputeRects(node->second.get(), secondRect);
    } else {
        const float firstHeight = bounds.h * ratio;
        const Rect firstRect{bounds.x, bounds.y, bounds.w, firstHeight};
        const Rect secondRect{bounds.x, bounds.y + firstHeight, bounds.w,
                              std::max(0.0f, bounds.h - firstHeight)};
        ComputeRects(node->first.get(), firstRect);
        ComputeRects(node->second.get(), secondRect);
    }
}

float EditorWorkspace::MinNodeWidth(const LayoutNode* node) const {
    if (!node) {
        return 0.0f;
    }
    if (node->leaf) {
        return S(kMinPanelWidth);
    }
    if (node->horizontal) {
        return MinNodeWidth(node->first.get()) + MinNodeWidth(node->second.get());
    }
    return std::max(MinNodeWidth(node->first.get()), MinNodeWidth(node->second.get()));
}

float EditorWorkspace::MinNodeHeight(const LayoutNode* node) const {
    if (!node) {
        return 0.0f;
    }
    if (node->leaf) {
        return S(kMinPanelHeight);
    }
    if (node->horizontal) {
        return std::max(MinNodeHeight(node->first.get()), MinNodeHeight(node->second.get()));
    }
    return MinNodeHeight(node->first.get()) + MinNodeHeight(node->second.get());
}

float EditorWorkspace::ClampSplitRatio(const LayoutNode* node, float ratio,
                                       const Rect& bounds) const {
    if (!node || node->leaf) {
        return 0.5f;
    }
    const float total = node->horizontal ? bounds.w : bounds.h;
    if (total <= 0.0f) {
        return 0.5f;
    }
    float clamped = std::clamp(ratio, 0.05f, 0.95f);
    const float firstMin =
        (node->horizontal ? MinNodeWidth(node->first.get()) : MinNodeHeight(node->first.get())) /
        total;
    const float secondMin =
        (node->horizontal ? MinNodeWidth(node->second.get()) : MinNodeHeight(node->second.get())) /
        total;
    if (firstMin + secondMin <= 1.0f) {
        return std::clamp(clamped, firstMin, 1.0f - secondMin);
    }
    const float sum = firstMin + secondMin;
    if (sum > 0.0f) {
        return firstMin / sum;
    }
    return 0.5f;
}

void EditorWorkspace::CollectSplitters(LayoutNode* node, int containerId) {
    if (!node || node->leaf) {
        return;
    }
    const Rect& bounds = node->bounds;
    if (bounds.w > 0.0f && bounds.h > 0.0f) {
        const float ratio = ClampSplitRatio(node, node->ratio, bounds);
        const float hitSize = S(8.0f);
        if (node->horizontal) {
            const float dividerX = bounds.x + bounds.w * ratio;
            const float width = std::min(hitSize, bounds.w);
            splitters_.push_back({node, true, bounds,
                                  {dividerX - width * 0.5f, bounds.y, width, bounds.h},
                                  0.0f, containerId});
        } else {
            const float dividerY = bounds.y + bounds.h * ratio;
            const float height = std::min(hitSize, bounds.h);
            splitters_.push_back({node, false, bounds,
                                  {bounds.x, dividerY - height * 0.5f, bounds.w, height},
                                  0.0f, containerId});
        }
    }
    CollectSplitters(node->first.get(), containerId);
    CollectSplitters(node->second.get(), containerId);
}

std::unique_ptr<EditorWorkspace::LayoutNode> EditorWorkspace::DetachLeaf(int panelId) {
    LayoutNode* leaf = FindLeafNode(panelId);
    if (!leaf) {
        return nullptr;
    }
    const Panel* panel = FindPanel(panelId);
    const int containerId = panel ? panel->containerId : 0;
    auto& containerRoot = RootForContainer(containerId);
    LayoutNode* parent = leaf->parent;
    if (!parent) {
        leaf->parent = nullptr;
        return std::move(containerRoot);
    }
    LayoutNode* grand = parent->parent;
    const bool parentWasFirst = grand && grand->first.get() == parent;
    const bool leafWasFirst = parent->first.get() == leaf;

    std::unique_ptr<LayoutNode> leafHolder;
    std::unique_ptr<LayoutNode> sibling;
    if (leafWasFirst) {
        leafHolder = std::move(parent->first);
        sibling = std::move(parent->second);
    } else {
        leafHolder = std::move(parent->second);
        sibling = std::move(parent->first);
    }
    leafHolder->parent = nullptr;
    sibling->parent = grand;
    if (!grand) {
        containerRoot = std::move(sibling);
    } else if (parentWasFirst) {
        grand->first = std::move(sibling);
    } else {
        grand->second = std::move(sibling);
    }
    return leafHolder;
}

void EditorWorkspace::SurroundLeaf(LayoutNode* leaf, std::unique_ptr<LayoutNode> sibling,
                                   bool siblingBefore, bool horizontal) {
    if (!leaf || !sibling) {
        return;
    }
    // The split tree belongs to the container of the panels being joined.
    int containerId = 0;
    if (const Panel* siblingPanel = sibling->leaf ? FindPanel(sibling->panelId) : nullptr) {
        containerId = siblingPanel->containerId;
    } else if (const Panel* leafPanel = leaf->leaf ? FindPanel(leaf->panelId) : nullptr) {
        containerId = leafPanel->containerId;
    }
    auto& containerRoot = RootForContainer(containerId);
    LayoutNode* parent = leaf->parent;
    const bool leafWasFirst = parent && parent->first.get() == leaf;

    std::unique_ptr<LayoutNode> leafHolder;
    if (!parent) {
        leafHolder = std::move(containerRoot);
    } else if (leafWasFirst) {
        leafHolder = std::move(parent->first);
    } else {
        leafHolder = std::move(parent->second);
    }

    auto split = std::make_unique<LayoutNode>();
    split->leaf = false;
    split->horizontal = horizontal;
    split->ratio = 0.5f;
    split->parent = parent;
    leafHolder->parent = split.get();
    sibling->parent = split.get();
    if (siblingBefore) {
        split->first = std::move(sibling);
        split->second = std::move(leafHolder);
    } else {
        split->first = std::move(leafHolder);
        split->second = std::move(sibling);
    }

    if (!parent) {
        containerRoot = std::move(split);
    } else if (leafWasFirst) {
        parent->first = std::move(split);
    } else {
        parent->second = std::move(split);
    }
}

void EditorWorkspace::RenumberTitles() {
    int counts[5] = {0, 0, 0, 0, 0};
    for (auto& panel : panels_) {
        // Plugin panels keep the title chosen by their plugin (default or via
        // panel_set_title) and are not part of the built-in numbering. They
        // must also never index the built-in type counter: doing so writes
        // past the end of the stack array.
        if (panel->type == PanelType::Plugin) {
            continue;
        }
        const int typeIndex = static_cast<int>(panel->type);
        ++counts[typeIndex];
        if (panel->type == PanelType::SceneEditor) {
            panel->title = ScenePanelTitle(*panel);
            continue;
        }
        if (panel->type == PanelType::MaterialGraph) {
            const std::filesystem::path materialPath =
                panel->material ? panel->material->MaterialFilePath()
                                : std::filesystem::path{};
            panel->title = materialPath.empty()
                               ? std::string(PanelBaseLabel(panel->type))
                               : platform::PathToUtf8(materialPath.filename());
            continue;
        }
        if (panel->type == PanelType::CodeEditor) {
            if (panel->code && panel->code->TabCount() > 0) {
                panel->title = panel->code->ActiveTitle();
                continue;
            }
        }
        std::string title = PanelBaseLabel(panel->type);
        if (counts[typeIndex] > 1) {
            title += " " + std::to_string(counts[typeIndex]);
        }
        panel->title = std::move(title);
    }
}
