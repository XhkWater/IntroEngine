// Scene discovery, panel bookkeeping, split layout tree, and splitter calculations.
namespace {

uint64_t SceneFileOrderTime(const std::filesystem::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
        const uint64_t created =
            (static_cast<uint64_t>(info.ftCreationTime.dwHighDateTime) << 32) |
            static_cast<uint64_t>(info.ftCreationTime.dwLowDateTime);
        if (created != 0) {
            return created;
        }
    }
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(path, ec);
    if (ec) {
        return 0;
    }
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());
}

std::string ProjectSceneStorageString(const std::filesystem::path& root,
                                      const std::filesystem::path& path) {
    std::error_code ec;
    const std::filesystem::path absolutePath = std::filesystem::absolute(path, ec);
    const std::filesystem::path normalizedPath =
        ec ? path.lexically_normal() : absolutePath.lexically_normal();
    std::filesystem::path stored = normalizedPath;
    if (PathIsInsideOrEqual(normalizedPath, root)) {
        stored = normalizedPath.lexically_relative(root.lexically_normal());
    }
    std::string text = platform::PathToUtf8(stored);
    std::replace(text.begin(), text.end(), '\\', '/');
    return text;
}

} // namespace

std::vector<std::filesystem::path> EditorWorkspace::ProjectSceneFiles() const {
    std::vector<std::filesystem::path> scenes;
    if (projectRoot_.empty()) {
        return scenes;
    }
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(
        projectRoot_, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::recursive_directory_iterator end;
    if (!ec) {
        while (it != end) {
            std::error_code entryEc;
            const std::filesystem::directory_entry& entry = *it;
            if (entry.is_regular_file(entryEc) && IsSceneFilePath(entry.path())) {
                scenes.push_back(entry.path().lexically_normal());
            }
            it.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    std::sort(scenes.begin(), scenes.end(),
              [](const std::filesystem::path& a, const std::filesystem::path& b) {
                  const uint64_t timeA = SceneFileOrderTime(a);
                  const uint64_t timeB = SceneFileOrderTime(b);
                  if (timeA != timeB) {
                      return timeA < timeB;
                  }
                  const std::string nameA = platform::PathToUtf8(a);
                  const std::string nameB = platform::PathToUtf8(b);
                  return nameA < nameB;
              });
    return scenes;
}

std::filesystem::path EditorWorkspace::DefaultScenePath() const {
    if (projectRoot_.empty()) {
        return {};
    }
    const std::filesystem::path metadataPath = projectRoot_ / L"project.intro";
    std::ifstream input(metadataPath, std::ios::binary);
    if (input) {
        try {
            const json metadata = json::parse(input);
            if (metadata.is_object() && metadata.contains("defaultScene") &&
                metadata["defaultScene"].is_string()) {
                std::filesystem::path stored =
                    platform::PathFromUtf8(metadata["defaultScene"].get<std::string>());
                if (stored.is_relative()) {
                    stored = projectRoot_ / stored;
                }
                stored = stored.lexically_normal();
                std::error_code ec;
                if (IsSceneFilePath(stored) && std::filesystem::is_regular_file(stored, ec)) {
                    return stored;
                }
            }
        } catch (...) {
        }
    }
    const std::vector<std::filesystem::path> scenes = ProjectSceneFiles();
    return scenes.empty() ? std::filesystem::path{} : scenes.front();
}

bool EditorWorkspace::SetDefaultScenePath(const std::filesystem::path& path) {
    if (projectRoot_.empty() || path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!IsSceneFilePath(path) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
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
    metadata["defaultScene"] = ProjectSceneStorageString(projectRoot_, path);
    std::string error;
    if (!platform::WriteFileAtomically(metadataPath, metadata.dump(2) + "\n", &error)) {
        LogWarn("Could not save project default scene to '%s': %s",
                platform::PathToUtf8(metadataPath).c_str(), error.c_str());
        return false;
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

EditorWorkspace::~EditorWorkspace() {
    if (scriptCompileThread_.joinable()) {
        scriptCompileThread_.join();
    }
    if (runProcess_) {
        CloseHandle(static_cast<HANDLE>(runProcess_));
        runProcess_ = nullptr;
    }
}

MaterialEditor* EditorWorkspace::MaterialPanel(int panelId) {
    Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::MaterialGraph ? panel->material.get() : nullptr;
}

const MaterialEditor* EditorWorkspace::MaterialPanel(int panelId) const {
    const Panel* panel = FindPanel(panelId);
    return panel && panel->type == PanelType::MaterialGraph ? panel->material.get() : nullptr;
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
    const float top = S(kEditorMenuBarHeight);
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
    if (!root_) {
        return nullptr;
    }
    std::vector<LayoutNode*> stack;
    stack.push_back(root_.get());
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
    if (root_) {
        ComputeRects(root_.get(), WorkArea());
        CollectSplitters(root_.get());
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
            panel->type == PanelType::CodeEditor) {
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

void EditorWorkspace::CollectSplitters(LayoutNode* node) {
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
                                  0.0f});
        } else {
            const float dividerY = bounds.y + bounds.h * ratio;
            const float height = std::min(hitSize, bounds.h);
            splitters_.push_back({node, false, bounds,
                                  {bounds.x, dividerY - height * 0.5f, bounds.w, height},
                                  0.0f});
        }
    }
    CollectSplitters(node->first.get());
    CollectSplitters(node->second.get());
}

std::unique_ptr<EditorWorkspace::LayoutNode> EditorWorkspace::DetachLeaf(int panelId) {
    LayoutNode* leaf = FindLeafNode(panelId);
    if (!leaf) {
        return nullptr;
    }
    LayoutNode* parent = leaf->parent;
    if (!parent) {
        leaf->parent = nullptr;
        return std::move(root_);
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
        root_ = std::move(sibling);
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
    LayoutNode* parent = leaf->parent;
    const bool leafWasFirst = parent && parent->first.get() == leaf;

    std::unique_ptr<LayoutNode> leafHolder;
    if (!parent) {
        leafHolder = std::move(root_);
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
        root_ = std::move(split);
    } else if (leafWasFirst) {
        parent->first = std::move(split);
    } else {
        parent->second = std::move(split);
    }
}

void EditorWorkspace::RenumberTitles() {
    int counts[4] = {0, 0, 0, 0};
    for (auto& panel : panels_) {
        // Plugin panels keep the title chosen by their plugin (default or via
        // panel_set_title) and are not part of the built-in numbering. They
        // must also never index the four-entry built-in type counter: doing so
        // writes counts[4] past the end of the stack array.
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
