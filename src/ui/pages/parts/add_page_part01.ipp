namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

constexpr float kTypeCardWidth = 148.0f;
constexpr float kTypeCardHeight = 136.0f;
constexpr float kTypeCardGap = 12.0f;
constexpr float kFolderRowHeight = 28.0f;
constexpr int kTypeCount = 3;
constexpr int kTypeScript = 1;
constexpr int kTypeMaterial = 2;
constexpr int kActionCount = static_cast<int>(AddExplorerAction::Count);
constexpr const wchar_t* kPendingEntryKey = L"\x0001add-inline-entry";

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

std::string TrimSpaces(const std::string& text) {
    size_t begin = 0;
    size_t end = text.size();
    auto isSpace = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (begin < end && isSpace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && isSpace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::filesystem::path NormalizeRoot(const std::filesystem::path& root) {
    if (root.empty()) {
        return {};
    }
    std::filesystem::path normalized = root.lexically_normal();
    while (!normalized.has_filename() && normalized.has_parent_path() &&
           normalized != normalized.root_path()) {
        normalized = normalized.parent_path();
    }
    return normalized;
}

const char* TypeLabel(int index) {
    switch (index) {
    case 0:
        return "场景";
    case 1:
        return "脚本";
    case kTypeMaterial:
        return "材质";
    default:
        return "";
    }
}

const char* DefaultNameForType(int index) {
    switch (index) {
    case 0:
        return "新场景";
    case 1:
        return "新脚本";
    case kTypeMaterial:
        return "新材质";
    default:
        return "";
    }
}

bool IsValidScriptClassName(const std::string& name) {
    if (name.empty()) {
        return false;
    }
    for (size_t i = 0; i < name.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        const bool first = i == 0;
        const bool asciiOk =
            first ? (std::isalpha(c) != 0 || c == '_')
                  : (std::isalnum(c) != 0 || c == '_');
        // Match the scripting tokenizer: bytes >= 0x80 are UTF-8 identifier
        // bytes, so names such as “新脚本” / “旋转器” are allowed.
        if (!asciiOk && c < 0x80) {
            return false;
        }
    }
    return true;
}

std::string BuildScriptTemplate(const std::string& className) {
    return "class " + className + " : public IE::Component {\n" +
           "public:\n" +
           "    void Start() {\n" +
           "\n" +
           "    }\n" +
           "\n" +
           "    void Update() {\n" +
           "\n" +
           "    }\n" +
           "\n" +
           "    void Destroy() {\n" +
           "\n" +
           "    }\n" +
           "}\n";
}

const char* ExplorerActionLabel(AddExplorerAction action) {
    switch (action) {
    case AddExplorerAction::NewFile:
        return "新建文件";
    case AddExplorerAction::NewFolder:
        return "新建文件夹";
    case AddExplorerAction::Copy:
        return "复制";
    case AddExplorerAction::Cut:
        return "剪切";
    case AddExplorerAction::Paste:
        return "粘贴";
    case AddExplorerAction::Rename:
        return "重命名";
    case AddExplorerAction::Delete:
        return "删除";
    case AddExplorerAction::Refresh:
        return "刷新";
    case AddExplorerAction::Count:
        break;
    }
    return "";
}

const char* ExplorerActionShortcut(AddExplorerAction action) {
    switch (action) {
    case AddExplorerAction::NewFile:
        return "Ctrl+Alt+N";
    case AddExplorerAction::NewFolder:
        return "Ctrl+Alt+M";
    case AddExplorerAction::Copy:
        return "Ctrl+C";
    case AddExplorerAction::Cut:
        return "Ctrl+X";
    case AddExplorerAction::Paste:
        return "Ctrl+V";
    case AddExplorerAction::Rename:
        return "F2";
    case AddExplorerAction::Delete:
        return "Delete";
    case AddExplorerAction::Refresh:
        return "";
    case AddExplorerAction::Count:
        break;
    }
    return "";
}

bool ActionHasSeparatorAfter(int index) {
    return index == static_cast<int>(AddExplorerAction::NewFolder) ||
           index == static_cast<int>(AddExplorerAction::Paste) ||
           index == static_cast<int>(AddExplorerAction::Delete);
}

bool ValidateEntryName(const std::string& name, std::string& error) {
    if (name.empty()) {
        error = "名称不能为空";
        return false;
    }
    if (name == "." || name == "..") {
        error = "名称无效";
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            error = "名称包含无效字符";
            return false;
        }
    }
    if (name.back() == ' ' || name.back() == '.') {
        error = "名称不能以空格或点结尾";
        return false;
    }
    const std::wstring wide = platform::Utf8ToWide(name);
    if (wide.empty()) {
        error = "名称无效";
        return false;
    }
    if (wide.size() > 255) {
        error = "名称过长";
        return false;
    }
    const size_t dot = name.find('.');
    const std::string base = ToLowerAscii(name.substr(0, dot));
    static const char* kReservedNames[] = {"con",  "prn",  "aux",  "nul",  "com1", "com2",
                                           "com3", "com4", "com5", "com6", "com7", "com8",
                                           "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5",
                                           "lpt6", "lpt7", "lpt8", "lpt9"};
    for (const char* reserved : kReservedNames) {
        if (base == reserved) {
            error = "该名称为系统保留名称";
            return false;
        }
    }
    error.clear();
    return true;
}

bool SamePathIgnoringCase(const std::filesystem::path& a, const std::filesystem::path& b) {
    return _wcsicmp(a.wstring().c_str(), b.wstring().c_str()) == 0;
}

bool PathIsSame(const std::filesystem::path& a, const std::filesystem::path& b) {
    return SamePathIgnoringCase(a.lexically_normal(), b.lexically_normal());
}

bool PathIsInsideOrEqualIgnoringCase(const std::filesystem::path& candidate,
                                     const std::filesystem::path& directory) {
    const std::wstring candidateKey = candidate.lexically_normal().wstring();
    const std::wstring directoryKey = directory.lexically_normal().wstring();
    if (PathIsSame(candidate, directory)) {
        return true;
    }
    std::wstring prefix = directoryKey;
    prefix.push_back(std::filesystem::path::preferred_separator);
    if (candidateKey.size() <= prefix.size()) {
        return false;
    }
    return _wcsnicmp(candidateKey.c_str(), prefix.c_str(), prefix.size()) == 0;
}

std::filesystem::path TranslatePathPrefix(const std::filesystem::path& path,
                                          const std::filesystem::path& oldPrefix,
                                          const std::filesystem::path& newPrefix) {
    if (PathIsSame(path, oldPrefix)) {
        return newPrefix;
    }
    const std::wstring key = path.lexically_normal().wstring();
    const std::wstring oldKey = oldPrefix.lexically_normal().wstring();
    const std::wstring newKey = newPrefix.lexically_normal().wstring();
    std::wstring prefix = oldKey;
    prefix.push_back(std::filesystem::path::preferred_separator);
    if (key.size() > prefix.size() && _wcsnicmp(key.c_str(), prefix.c_str(), prefix.size()) == 0) {
        return std::filesystem::path(newKey + key.substr(oldKey.size()));
    }
    return path;
}

std::filesystem::path UniqueCopyTarget(const std::filesystem::path& source,
                                       const std::filesystem::path& directory) {
    std::error_code ec;
    const std::filesystem::path direct = directory / source.filename();
    if (!std::filesystem::exists(direct, ec)) {
        return direct;
    }
    const bool isDirectory = std::filesystem::is_directory(source, ec);
    const std::filesystem::path stem = source.stem();
    const std::filesystem::path extension = source.extension();
    for (int index = 2; index < 1000; ++index) {
        std::filesystem::path name;
        if (isDirectory) {
            name = source.filename().wstring() + L" (" + std::to_wstring(index) + L")";
        } else {
            name = stem.wstring() + L" (" + std::to_wstring(index) + L")" +
                   extension.wstring();
        }
        const std::filesystem::path candidate = directory / name;
        if (!std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    return {};
}

} // namespace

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

bool AddPage::TryResolveTypedPath(const std::string& text,
                                  std::filesystem::path& out) const {
    if (!rootValid_) {
        return false;
    }
    std::string raw = TrimSpaces(text);
    if (raw.empty() || raw == ".") {
        out = root_;
        return true;
    }
    for (char& c : raw) {
        if (c == '\\') {
            c = '/';
        }
    }
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= raw.size()) {
        const size_t slash = raw.find('/', start);
        std::string part =
            raw.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        part = TrimSpaces(part);
        if (!part.empty()) {
            parts.push_back(std::move(part));
        }
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    if (parts.empty()) {
        out = root_;
        return true;
    }

    const std::string& first = parts.front();
    const bool driveAbsolute =
        first.size() >= 2 && first[1] == ':' &&
        std::isalpha(static_cast<unsigned char>(first[0]));
    const bool absolute = driveAbsolute || raw[0] == '/';
    std::filesystem::path candidate;
    if (absolute) {
        candidate = platform::PathFromUtf8(raw);
    } else {
        size_t index = 0;
        if (ToLowerAscii(parts[0]) == ToLowerAscii(rootName_)) {
            index = 1;
        }
        candidate = root_;
        for (; index < parts.size(); ++index) {
            candidate /= platform::PathFromUtf8(parts[index]);
        }
    }
    candidate = candidate.lexically_normal();
    if (!PathIsInsideOrEqualIgnoringCase(candidate, root_)) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(candidate, ec)) {
        return false;
    }
    out = candidate;
    return true;
}

void AddPage::CommitPathEdit(bool keepOnError) {
    std::filesystem::path resolved;
    if (!TryResolveTypedPath(pathEdit_.text, resolved)) {
        pathError_ = "路径不存在或不在项目内";
        if (!keepOnError) {
            CancelPathEdit();
        }
        return;
    }
    pathFocused_ = false;
    pathError_.clear();
    SelectFolderPath(resolved);
}

void AddPage::CancelPathEdit() {
    pathFocused_ = false;
    pathError_.clear();
    pathScrollX_ = 0.0f;
    pathEdit_.text = RelativeDisplayPath();
    pathEdit_.SetCaret(pathEdit_.text.size());
}

void AddPage::ConfirmAdd() {
    const bool materialType = selectedType_ == kTypeMaterial;
    const bool scriptType = selectedType_ == kTypeScript;
    if (!rootValid_ || selectedPath_.empty()) {
        nameError_ = "目标文件夹不可用";
        return;
    }
    std::filesystem::path targetDirectory = selectedPath_;
    if (materialType) {
        // Material blueprints live under <project>/Materials so a Mesh
        // Renderer can reference them by project-relative material name.
        std::error_code dirEc;
        const std::filesystem::path materials = root_ / L"Materials";
        std::filesystem::create_directories(materials, dirEc);
        if (dirEc || !std::filesystem::is_directory(materials, dirEc)) {
            nameError_ = "无法创建 Materials 文件夹";
            return;
        }
        if (!PathIsInsideOrEqualIgnoringCase(targetDirectory, materials)) {
            nameError_ = "材质需保存在 Materials 文件夹中";
            return;
        }
    }
    const std::string base = TrimSpaces(name_.text);
    if (base.empty()) {
        nameError_ = "名称不能为空";
        return;
    }
    std::string fileName = base;
    const std::string lowerName = ToLowerAscii(fileName);
    const std::string suffix = materialType ? ".imaterial" : (scriptType ? ".cpp" : ".iscene");
    const bool hasSuffix = lowerName.size() >= suffix.size() &&
                           lowerName.compare(lowerName.size() - suffix.size(), suffix.size(),
                                             suffix) == 0;
    if (!hasSuffix) {
        fileName += suffix;
    }
    std::string error;
    if (!ValidateEntryName(fileName, error)) {
        nameError_ = error;
        return;
    }
    const std::filesystem::path target =
        (targetDirectory / platform::PathFromUtf8(fileName)).lexically_normal();
    if (!PathIsInsideOrEqualIgnoringCase(target, root_)) {
        nameError_ = "路径不在项目内";
        return;
    }
    std::error_code ec;
    if (std::filesystem::exists(target, ec)) {
        nameError_ = "同名文件已存在";
        return;
    }
    std::string scriptClassName;
    if (scriptType) {
        scriptClassName = fileName.size() > suffix.size()
                              ? fileName.substr(0, fileName.size() - suffix.size())
                              : fileName;
        if (!IsValidScriptClassName(scriptClassName)) {
            nameError_ = "脚本类名必须是合法的 C++ 标识符";
            return;
        }
    }
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) {
        nameError_ = "无法创建文件";
        return;
    }
    if (materialType) {
        // Real starting blueprint: the same six-node forge-copper example
        // loaded by the material editor, so the new document renders at once.
        const std::string text = material::SerializeGraph(material::MakeDefaultGraph());
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    } else if (scriptType) {
        const std::string text = BuildScriptTemplate(scriptClassName);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    } else {
        out << "{}\n";
    }
    out.close();
    if (!out) {
        nameError_ = "无法创建文件";
        return;
    }
    nameError_.clear();
    if (materialType) {
        if (onMaterialCreated) {
            onMaterialCreated(target);
        }
    } else if (scriptType) {
        if (onScriptCreated) {
            onScriptCreated(target);
        }
    } else {
        if (onSceneCreated) {
            onSceneCreated(target);
        }
    }
    if (onConfirm) {
        onConfirm();
    }
}

size_t AddPage::CaretFromMouse(float mouseX, const TextEditState& state, const Rect& field,
                               float scrollX, int pixelSize) const {
    const float padX = S(10.0f);
    const float local = mouseX - (field.x + padX) + scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t index = 0;
    size_t best = 0;
    float bestDistance = local;
    while (index < state.text.size()) {
        const size_t next = Utf8NextIndex(state.text, index);
        const float width = fonts_.MeasurePrefix(state.text, next, kFaceRegular, pixelSize);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
}

void AddPage::UpdatePathScroll() {
    const int px = Px(13.0f);
    const float padX = S(10.0f);
    const float available = std::max(0.0f, layout_.pathBar.w - padX * 2.0f);
    const float caretX = fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.caret, kFaceRegular, px);
    if (caretX - pathScrollX_ > available) {
        pathScrollX_ = caretX - available;
    } else if (caretX - pathScrollX_ < 0.0f) {
        pathScrollX_ = caretX;
    }
    const float total = fonts_.Measure(pathEdit_.text, kFaceRegular, px);
    pathScrollX_ = std::clamp(pathScrollX_, 0.0f, std::max(0.0f, total - available));
}

void AddPage::UpdateNameScroll() {
    const int px = Px(14.0f);
    const float padX = S(10.0f);
    const float available = std::max(0.0f, layout_.nameField.w - padX * 2.0f);
    const float caretX = fonts_.MeasurePrefix(name_.text, name_.caret, kFaceRegular, px);
    if (caretX - nameScrollX_ > available) {
        nameScrollX_ = caretX - available;
    } else if (caretX - nameScrollX_ < 0.0f) {
        nameScrollX_ = caretX;
    }
    const float total = fonts_.Measure(name_.text, kFaceRegular, px);
    nameScrollX_ = std::clamp(nameScrollX_, 0.0f, std::max(0.0f, total - available));
}

float AddPage::MaxScroll() const {
    const float pad = S(6.0f);
    const float rowHeight = S(kFolderRowHeight);
    const float visible = std::max(0.0f, layout_.explorer.h - pad * 2.0f);
    const float content = rowHeight * static_cast<float>(rows_.size());
    return std::max(0.0f, content - visible);
}

void AddPage::ClampScroll() { scroll_ = std::clamp(scroll_, 0.0f, MaxScroll()); }

void AddPage::EnsureRowVisible(int rowIndex) {
    if (rowIndex < 0) {
        return;
    }
    const float pad = S(6.0f);
    const float rowHeight = S(kFolderRowHeight);
    const float visible = std::max(0.0f, layout_.explorer.h - pad * 2.0f);
    const float top = rowHeight * static_cast<float>(rowIndex);
    const float bottom = top + rowHeight;
    if (top < scroll_) {
        scroll_ = top;
    } else if (bottom > scroll_ + visible) {
        scroll_ = bottom - visible;
    }
    ClampScroll();
}

void AddPage::RefreshTree(const std::filesystem::path& keepSelected, bool preserveExpanded) {
    cache_.clear();
    if (!preserveExpanded) {
        expanded_.clear();
    }
    std::error_code ec;
    rootValid_ = !root_.empty() && std::filesystem::is_directory(root_, ec);
    std::filesystem::path target = keepSelected;
    if (!rootValid_) {
        selectedPath_.clear();
        rows_.clear();
        scroll_ = 0.0f;
        pathEdit_.text.clear();
        return;
    }
    rootName_ = platform::PathToUtf8(root_.filename());
    if (rootName_.empty()) {
        rootName_ = platform::PathToUtf8(root_);
    }
    expanded_.insert(root_.wstring());
    EnsureDirectoryLoaded(root_);
    if (target.empty() || !PathIsInsideOrEqualIgnoringCase(target, root_) ||
        !std::filesystem::is_directory(target, ec)) {
        target = root_;
    }
    SelectFolderPath(target);
}

void AddPage::ClearInlineEdit() { inlineEdit_ = InlineEditState{}; }

void AddPage::CancelInlineEdit() {
    const bool hadPending = inlineEdit_.kind == InlineEditKind::NewFile ||
                            inlineEdit_.kind == InlineEditKind::NewFolder;
    ClearInlineEdit();
    if (hadPending) {
        RebuildRows();
    } else {
        RebuildRows();
    }
    const int row = FindRow(selectedPath_.wstring());
    if (row >= 0) {
        EnsureRowVisible(row);
    }
}

bool AddPage::StartInlineNew(InlineEditKind kind) {
    if (!rootValid_) {
        return false;
    }
    const std::filesystem::path target =
        selectedPath_.empty() ? root_ : selectedPath_.lexically_normal();
    std::error_code ec;
    if (!std::filesystem::is_directory(target, ec)) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = kind;
    inlineEdit_.targetPath = target;
    inlineEdit_.text.clear();
    inlineEdit_.SetCaret(0);
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    expanded_.insert(target.wstring());
    EnsureDirectoryLoaded(target);
    RebuildRows();
    const int row = InlineEditRowIndex();
    if (row < 0) {
        ClearInlineEdit();
        RebuildRows();
        return false;
    }
    EnsureRowVisible(row);
    lastClickKey_.clear();
    lastClickTime_ = -10000.0;
    return true;
}

bool AddPage::StartInlineRename() {
    if (!rootValid_ || selectedPath_.empty() || PathIsSame(selectedPath_, root_)) {
        return false;
    }
    const std::wstring key = selectedPath_.lexically_normal().wstring();
    const int row = FindRow(key);
    if (row < 0 || rows_[row].pendingCreate) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = InlineEditKind::Rename;
    inlineEdit_.targetPath = selectedPath_.lexically_normal();
    inlineEdit_.text = rows_[row].name;
    inlineEdit_.SelectAll();
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    EnsureRowVisible(row);
    return true;
}

void AddPage::UpdateInlineEditInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelInlineEdit();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        ConfirmInlineEdit(false);
        return;
    }
    const int row = InlineEditRowIndex();
    if (row >= 0) {
        const Rect field = InlineEditFieldRect(row);
        if (input.mousePressed) {
            if (field.contains(input.mouseX, input.mouseY)) {
                inlineEdit_.mouseSelecting = true;
                inlineEdit_.SetCaret(CaretFromMouse(input.mouseX, inlineEdit_, field, 0.0f,
                                                    Px(14.0f)));
                inlineEdit_.blinkStart = time_;
            } else {
                if (inlineEdit_.text.empty()) {
                    CancelInlineEdit();
                } else {
                    ConfirmInlineEdit(true);
                }
                return;
            }
        }
        if (input.mouseReleased) {
            inlineEdit_.mouseSelecting = false;
        }
    }
    const TextEditLimits limits{0, 120, false};
    bool edited = TextEditHandleKeys(inlineEdit_, input, limits);
    edited = TextEditHandleChars(inlineEdit_, input, limits) || edited;
    if (edited) {
        inlineEdit_.error.clear();
        inlineEdit_.blinkStart = time_;
    }
}

void AddPage::ConfirmInlineEdit(bool blur) {
    if (inlineEdit_.kind == InlineEditKind::None) {
        return;
    }
    auto fail = [&](const std::string& message) {
        if (blur) {
            CancelInlineEdit();
        } else {
            inlineEdit_.error = message;
        }
    };

    const InlineEditKind kind = inlineEdit_.kind;
    std::string error;
    if (!ValidateEntryName(inlineEdit_.text, error)) {
        fail(error);
        return;
    }
    std::error_code ec;
    if (kind == InlineEditKind::NewFile || kind == InlineEditKind::NewFolder) {
        const std::filesystem::path directory = inlineEdit_.targetPath;
        const std::filesystem::path target =
            directory / platform::PathFromUtf8(inlineEdit_.text);
        if (!std::filesystem::is_directory(directory, ec)) {
            fail("目标文件夹已不存在");
            return;
        }
        if (std::filesystem::exists(target, ec)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        if (kind == InlineEditKind::NewFolder) {
            if (!std::filesystem::create_directory(target, ec) || ec) {
                LogWarn("Failed to create folder '%s': %s",
                        platform::PathToUtf8(target).c_str(), ec.message().c_str());
                fail("创建文件夹失败（请检查权限）");
                return;
            }
            ClearInlineEdit();
            selectedPath_ = target.lexically_normal();
            cache_.clear();
            expanded_.insert(selectedPath_.wstring());
            expanded_.insert(directory.wstring());
            SelectFolderPath(selectedPath_);
            return;
        }
        {
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            if (!out) {
                LogWarn("Failed to create file '%s'", platform::PathToUtf8(target).c_str());
                fail("创建文件失败（请检查权限）");
                return;
            }
        }
        ClearInlineEdit();
        expanded_.insert(directory.wstring());
        RefreshTree(directory, true);
        return;
    }
    if (kind == InlineEditKind::Rename) {
        const std::filesystem::path oldPath = inlineEdit_.targetPath;
        const std::filesystem::path target =
            oldPath.parent_path() / platform::PathFromUtf8(inlineEdit_.text);
        if (PathIsSame(oldPath, target)) {
            ClearInlineEdit();
            const int row = FindRow(selectedPath_.wstring());
            if (row >= 0) {
                EnsureRowVisible(row);
            }
            return;
        }
        if (!std::filesystem::exists(oldPath, ec)) {
            fail("原文件夹已不存在");
            return;
        }
        if (std::filesystem::exists(target, ec)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        std::filesystem::rename(oldPath, target, ec);
        if (ec) {
            LogWarn("Failed to rename '%s' to '%s': %s",
                    platform::PathToUtf8(oldPath).c_str(),
                    platform::PathToUtf8(target).c_str(), ec.message().c_str());
            fail("重命名失败（请检查权限或名称冲突）");
            return;
        }
        const std::filesystem::path newSelected =
            TranslatePathPrefix(selectedPath_, oldPath, target.lexically_normal());
        ClearInlineEdit();
        RefreshTree(newSelected, true);
        return;
    }
}
