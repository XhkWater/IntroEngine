// Add-page layout, folder-tree loading, row navigation, and type selection.
AddPage::AddPage(FontAtlas& fonts, std::filesystem::path projectRoot)
    : fonts_(fonts), projectRoot_(NormalizeRoot(projectRoot)) {
    selectedType_ = 0;
    name_.text = DefaultNameForType(selectedType_);
    name_.SelectAll();
    SetProjectRoot(projectRoot_);
}

void AddPage::SetViewport(float width, float height, float scale) {
    width_ = std::max(1.0f, width);
    height_ = std::max(1.0f, height);
    scale_ = std::max(0.5f, scale);
    ComputeLayout();
    ClampScroll();
}

void AddPage::SetTheme(const Theme& theme) { theme_ = theme; }

float AddPage::S(float value) const { return std::round(value * scale_); }

int AddPage::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float AddPage::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

void AddPage::PreloadFonts() {
    const float dips[] = {12.0f, 13.0f, 14.0f, 15.0f, 16.0f};
    for (float dip : dips) {
        const int px = Px(dip);
        fonts_.PrebakeAscii(kFaceRegular, px);
        fonts_.PrebakeAscii(kFaceBold, px);
    }
}

void AddPage::SetProjectRoot(const std::filesystem::path& root) {
    projectRoot_ = NormalizeRoot(root);
    root_ = projectRoot_;
    rootName_.clear();
    rootValid_ = false;
    selectedPath_.clear();
    cache_.clear();
    expanded_.clear();
    rows_.clear();
    scroll_ = 0.0f;
    lastClickKey_.clear();
    lastClickTime_ = -10000.0;
    press_ = PressState{};
    inlineEdit_ = InlineEditState{};
    menu_ = MenuState{};
    clipboardPaths_.clear();
    clipboardCut_ = false;
    pathFocused_ = false;
    pathError_.clear();
    nameError_.clear();
    pathScrollX_ = 0.0f;
    nameScrollX_ = 0.0f;

    std::error_code ec;
    rootValid_ = !root_.empty() && std::filesystem::is_directory(root_, ec);
    if (rootValid_) {
        rootName_ = platform::PathToUtf8(root_.filename());
        if (rootName_.empty()) {
            rootName_ = platform::PathToUtf8(root_);
        }
        selectedPath_ = root_;
        expanded_.insert(root_.wstring());
        EnsureDirectoryLoaded(root_);
    }
    RebuildRows();
    pathEdit_.text = RelativeDisplayPath();
    pathEdit_.SetCaret(pathEdit_.text.size());
}

void AddPage::ComputeLayout() {
    Layout layout;
    const float sidebarWidth =
        std::min(S(204.0f), std::max(S(172.0f), width_ * 0.24f));
    layout.sidebar = {0.0f, 0.0f, sidebarWidth, height_};
    layout.sidebarTitle = {S(22.0f), S(20.0f), sidebarWidth - S(44.0f), S(24.0f)};

    const float cardWidth = std::min(S(kTypeCardWidth), sidebarWidth - S(36.0f));
    const float cardHeight = S(kTypeCardHeight);
    const float cardX = (sidebarWidth - cardWidth) * 0.5f;
    for (int i = 0; i < kTypeCount; ++i) {
        layout.typeCards[i] = {cardX,
                               S(58.0f) + static_cast<float>(i) * (cardHeight + S(kTypeCardGap)),
                               cardWidth, cardHeight};
    }

    const float rightX = sidebarWidth + S(24.0f);
    const float rightWidth = std::max(S(240.0f), width_ - rightX - S(24.0f));
    const float buttonHeight = S(36.0f);
    const float confirmWidth = S(92.0f);
    const float cancelWidth = S(84.0f);
    const float gap = S(10.0f);
    const float buttonY = height_ - S(20.0f) - buttonHeight;
    layout.confirmButton = {rightX + rightWidth - confirmWidth, buttonY, confirmWidth,
                            buttonHeight};
    layout.cancelButton = {layout.confirmButton.x - gap - cancelWidth, buttonY, cancelWidth,
                           buttonHeight};

    const float nameHeight = S(36.0f);
    const float nameY = buttonY - S(18.0f) - nameHeight;
    layout.nameField = {rightX, nameY, rightWidth, nameHeight};
    layout.nameLabel = {rightX, nameY - S(24.0f), rightWidth, S(18.0f)};

    layout.locationLabel = {rightX, S(20.0f), rightWidth, S(20.0f)};
    layout.pathBar = {rightX, layout.locationLabel.bottom() + S(6.0f), rightWidth, S(32.0f)};
    const float explorerTop = layout.pathBar.bottom() + S(12.0f);
    const float explorerBottom = layout.nameLabel.y - S(12.0f);
    layout.explorer = {rightX, explorerTop, rightWidth,
                       std::max(S(120.0f), explorerBottom - explorerTop)};
    layout_ = layout;
}

void AddPage::EnsureDirectoryLoaded(const std::filesystem::path& directory) {
    const std::wstring key = directory.wstring();
    if (cache_.find(key) != cache_.end()) {
        return;
    }
    std::vector<FolderEntry> entries;
    std::error_code ec;
    std::filesystem::directory_iterator iterator(
        directory, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::directory_iterator end;
    if (!ec) {
        while (iterator != end) {
            std::error_code typeError;
            const bool isDirectory = iterator->is_directory(typeError);
            if (!typeError && isDirectory) {
                FolderEntry entry;
                entry.path = iterator->path();
                entry.name = platform::PathToUtf8(entry.path.filename());
                entries.push_back(std::move(entry));
            }
            iterator.increment(ec);
            if (ec) {
                break;
            }
        }
    }
    std::sort(entries.begin(), entries.end(), [](const FolderEntry& a, const FolderEntry& b) {
        const std::string lowerA = ToLowerAscii(a.name);
        const std::string lowerB = ToLowerAscii(b.name);
        if (lowerA != lowerB) {
            return lowerA < lowerB;
        }
        return a.name < b.name;
    });
    cache_.emplace(key, std::move(entries));
}

void AddPage::AppendRows(const std::filesystem::path& directory, int depth) {
    if (depth > 24) {
        return;
    }
    EnsureDirectoryLoaded(directory);
    const auto found = cache_.find(directory.wstring());
    if (found == cache_.end()) {
        return;
    }
    const std::vector<FolderEntry>& entries = found->second;
    for (const FolderEntry& entry : entries) {
        const std::wstring key = entry.path.wstring();
        const bool expanded = expanded_.count(key) > 0;
        rows_.push_back({key, entry.name, true, expanded, depth, false, false});
        if (expanded) {
            AppendRows(entry.path, depth + 1);
        }
    }
}

void AddPage::AppendPendingInlineRow() {
    if (inlineEdit_.kind != InlineEditKind::NewFile &&
        inlineEdit_.kind != InlineEditKind::NewFolder) {
        return;
    }
    if (!rootValid_ || inlineEdit_.targetPath.empty()) {
        return;
    }
    const std::filesystem::path& directory = inlineEdit_.targetPath;
    int depth = 1;
    size_t insertAt = rows_.size();
    if (!PathIsSame(directory, root_)) {
        const std::wstring key = directory.wstring();
        int directoryRow = -1;
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            if (!rows_[i].pendingCreate && rows_[i].key == key) {
                directoryRow = i;
                break;
            }
        }
        if (directoryRow >= 0) {
            depth = rows_[directoryRow].depth + 1;
            insertAt = static_cast<size_t>(directoryRow + 1);
            while (insertAt < rows_.size() &&
                   rows_[insertAt].depth > rows_[directoryRow].depth) {
                ++insertAt;
            }
        }
    }
    FolderRow pending;
    pending.key = kPendingEntryKey;
    pending.name.clear();
    pending.isDirectory = inlineEdit_.kind == InlineEditKind::NewFolder;
    pending.expanded = false;
    pending.depth = depth;
    pending.root = false;
    pending.pendingCreate = true;
    rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(insertAt), std::move(pending));
}

void AddPage::RebuildRows() {
    rows_.clear();
    if (!rootValid_) {
        scroll_ = 0.0f;
        return;
    }
    const bool rootExpanded = expanded_.count(root_.wstring()) > 0;
    rows_.push_back({root_.wstring(), rootName_, true, rootExpanded, 0, true, false});
    if (rootExpanded) {
        AppendRows(root_, 1);
    }
    AppendPendingInlineRow();
    ClampScroll();
}

std::filesystem::path AddPage::RowPath(const FolderRow& row) const {
    if (row.pendingCreate || row.key == kPendingEntryKey) {
        return {};
    }
    return row.root ? root_ : std::filesystem::path(row.key);
}

int AddPage::FindRow(const std::wstring& key) const {
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        if (rows_[i].key == key) {
            return i;
        }
    }
    return -1;
}

Rect AddPage::FolderRowRect(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return {};
    }
    const float pad = S(6.0f);
    const float rowHeight = S(kFolderRowHeight);
    const float listX = layout_.explorer.x + pad;
    const float listY = layout_.explorer.y + pad;
    const float listWidth = std::max(0.0f, layout_.explorer.w - pad * 2.0f - S(8.0f));
    return {listX, listY - scroll_ + rowHeight * static_cast<float>(index), listWidth,
            rowHeight};
}

Rect AddPage::FolderRowChevronRect(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return {};
    }
    const Rect row = FolderRowRect(index);
    const float size = S(18.0f);
    const float x = row.x + S(6.0f) + static_cast<float>(rows_[index].depth) * S(16.0f);
    return {x, row.y + (row.h - size) * 0.5f, size, size};
}

int AddPage::InlineEditRowIndex() const {
    if (inlineEdit_.kind == InlineEditKind::None) {
        return -1;
    }
    if (inlineEdit_.kind == InlineEditKind::NewFile ||
        inlineEdit_.kind == InlineEditKind::NewFolder) {
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            if (rows_[i].pendingCreate) {
                return i;
            }
        }
        return -1;
    }
    const std::wstring key = inlineEdit_.targetPath.wstring();
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        if (!rows_[i].pendingCreate && rows_[i].key == key) {
            return i;
        }
    }
    return -1;
}

Rect AddPage::InlineEditFieldRect(int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows_.size())) {
        return {};
    }
    const FolderRow& row = rows_[rowIndex];
    const Rect rowRect = FolderRowRect(rowIndex);
    const float indent =
        rowRect.x + S(6.0f) + static_cast<float>(row.depth) * S(16.0f);
    const float textX = indent + S(20.0f) + S(16.0f) + S(7.0f);
    const float fieldX = textX - S(4.0f);
    const float fieldRight = rowRect.right() - S(6.0f);
    return {fieldX, rowRect.y + S(2.0f), std::max(0.0f, fieldRight - fieldX),
            std::max(0.0f, rowRect.h - S(4.0f))};
}

Rect AddPage::InlineEditRect() const {
    const int row = InlineEditRowIndex();
    if (row < 0) {
        return {};
    }
    return InlineEditFieldRect(row);
}

int AddPage::RowAt(float x, float y) const {
    if (!layout_.explorer.contains(x, y)) {
        return -1;
    }
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        if (FolderRowRect(i).contains(x, y)) {
            return i;
        }
    }
    return -1;
}

std::string AddPage::FolderRowName(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return {};
    }
    return rows_[index].name;
}

bool AddPage::FolderRowSelected(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size()) || rows_[index].pendingCreate) {
        return false;
    }
    return PathIsSame(RowPath(rows_[index]), selectedPath_);
}

bool AddPage::FolderRowExpanded(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return false;
    }
    return rows_[index].expanded;
}

void AddPage::SelectRow(int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size()) || rows_[index].pendingCreate) {
        return;
    }
    selectedPath_ = RowPath(rows_[index]);
    if (!pathFocused_) {
        pathEdit_.text = RelativeDisplayPath();
        pathEdit_.SetCaret(pathEdit_.text.size());
        UpdatePathScroll();
        pathError_.clear();
    }
}

void AddPage::SelectFolderPath(const std::filesystem::path& path) {
    if (!rootValid_) {
        return;
    }
    std::filesystem::path normalized = path.lexically_normal();
    if (!PathIsInsideOrEqualIgnoringCase(normalized, root_)) {
        normalized = root_;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(normalized, ec)) {
        normalized = root_;
    }
    selectedPath_ = normalized;
    expanded_.insert(root_.wstring());
    if (!PathIsSame(normalized, root_)) {
        const std::filesystem::path relative = normalized.lexically_relative(root_);
        std::filesystem::path current = root_;
        for (const std::filesystem::path& part : relative) {
            current /= part;
            if (std::filesystem::is_directory(current, ec)) {
                EnsureDirectoryLoaded(current);
                expanded_.insert(current.wstring());
            }
        }
    }
    EnsureDirectoryLoaded(normalized);
    RebuildRows();
    pathEdit_.text = RelativeDisplayPath();
    pathEdit_.SetCaret(pathEdit_.text.size());
    UpdatePathScroll();
    pathError_.clear();
    const int row = FindRow(selectedPath_.wstring());
    if (row >= 0) {
        EnsureRowVisible(row);
    }
}

void AddPage::ToggleRow(int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size()) || rows_[index].pendingCreate) {
        return;
    }
    const std::filesystem::path path = RowPath(rows_[index]);
    const std::wstring key = rows_[index].key;
    if (expanded_.count(key) > 0) {
        expanded_.erase(key);
        if (PathIsInsideOrEqualIgnoringCase(selectedPath_, path) &&
            !PathIsSame(selectedPath_, path)) {
            selectedPath_ = path;
        }
    } else {
        expanded_.insert(key);
        EnsureDirectoryLoaded(path);
    }
    lastClickKey_.clear();
    lastClickTime_ = -10000.0;
    RebuildRows();
    if (!pathFocused_) {
        pathEdit_.text = RelativeDisplayPath();
        pathEdit_.SetCaret(pathEdit_.text.size());
        UpdatePathScroll();
    }
    const int selectedRow = FindRow(selectedPath_.wstring());
    if (selectedRow >= 0) {
        EnsureRowVisible(selectedRow);
    }
}

void AddPage::SelectType(int index) {
    if (index < 0 || index >= kTypeCount || selectedType_ == index) {
        return;
    }
    const std::string previousDefault = DefaultNameForType(selectedType_);
    selectedType_ = index;
    nameError_.clear();
    if (name_.text.empty() || name_.text == previousDefault) {
        name_.text = DefaultNameForType(selectedType_);
        name_.SelectAll();
        name_.blinkStart = time_;
        nameScrollX_ = 0.0f;
    }
    if (index == kTypeMaterial && rootValid_) {
        // Materials belong in <project>/Materials so Mesh Renderer can bind
        // the new file by its project-relative material name. Selecting the
        // type prepares that folder and makes it the target shown on the right.
        std::error_code ec;
        const std::filesystem::path materials = root_ / L"Materials";
        std::filesystem::create_directories(materials, ec);
        if (std::filesystem::is_directory(materials, ec)) {
            pathFocused_ = false;
            RefreshTree(materials, true);
        }
    }
}

std::string AddPage::RelativeDisplayPath() const {
    if (!rootValid_) {
        return {};
    }
    if (PathIsSame(selectedPath_, root_)) {
        return rootName_;
    }
    const std::filesystem::path relative = selectedPath_.lexically_relative(root_);
    if (relative.empty() || relative.native() == L".") {
        return rootName_;
    }
    if (relative.native().rfind(L"..", 0) == 0) {
        return platform::PathToUtf8(selectedPath_);
    }
    std::string out = rootName_;
    for (const std::filesystem::path& part : relative) {
        out += '\\';
        out += platform::PathToUtf8(part);
    }
    return out;
}
