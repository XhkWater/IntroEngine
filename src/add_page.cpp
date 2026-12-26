#include "add_page.h"

#include "draw.h"
#include "font.h"
#include "icons.h"
#include "log.h"
#include "material_graph.h"
#include "platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <utility>

namespace intro {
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

bool AddPage::CanPastePathInto(const std::filesystem::path& source,
                               const std::filesystem::path& targetDirectory) const {
    if (source.empty() || targetDirectory.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(source, ec) ||
        !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }
    std::error_code typeEc;
    if (std::filesystem::is_directory(source, typeEc) &&
        PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
        return false;
    }
    if (clipboardCut_ && PathIsSame(targetDirectory, source.parent_path())) {
        return false;
    }
    return true;
}

bool AddPage::CanExecuteContextAction(AddExplorerAction action) const {
    const bool canEdit = rootValid_ && !selectedPath_.empty() &&
                         !PathIsSame(selectedPath_, root_);
    switch (action) {
    case AddExplorerAction::NewFile:
    case AddExplorerAction::NewFolder:
        return rootValid_;
    case AddExplorerAction::Copy:
    case AddExplorerAction::Cut:
    case AddExplorerAction::Rename:
    case AddExplorerAction::Delete:
        return canEdit;
    case AddExplorerAction::Paste:
        if (clipboardPaths_.empty() || !rootValid_ || selectedPath_.empty()) {
            return false;
        }
        for (const std::filesystem::path& source : clipboardPaths_) {
            if (CanPastePathInto(source, selectedPath_)) {
                return true;
            }
        }
        return false;
    case AddExplorerAction::Refresh:
        return true;
    case AddExplorerAction::Count:
        break;
    }
    return false;
}

void AddPage::OpenContextMenu(float x, float y) {
    if (!rootValid_) {
        return;
    }
    const int row = RowAt(x, y);
    if (row >= 0 && !rows_[row].pendingCreate) {
        selectedPath_ = RowPath(rows_[row]);
        if (!pathFocused_) {
            pathEdit_.text = RelativeDisplayPath();
            pathEdit_.SetCaret(pathEdit_.text.size());
            UpdatePathScroll();
            pathError_.clear();
        }
    }
    menu_ = MenuState{};
    menu_.open = true;
    menu_.anchorX = x;
    menu_.anchorY = y;
    LayoutContextMenu();
    nameFocused_ = false;
    press_ = PressState{};
}

void AddPage::DismissContextMenu() {
    menu_ = MenuState{};
    press_ = PressState{};
}

void AddPage::LayoutContextMenu() {
    if (!menu_.open) {
        return;
    }
    const float itemHeight = S(32.0f);
    const float padding = S(6.0f);
    const float separator = S(9.0f);
    const float menuWidth = std::min(S(216.0f), std::max(S(150.0f), width_ - S(12.0f)));
    float menuHeight = padding * 2.0f + itemHeight * static_cast<float>(kActionCount);
    for (int i = 0; i < kActionCount; ++i) {
        if (ActionHasSeparatorAfter(i)) {
            menuHeight += separator;
        }
    }
    float x = menu_.anchorX + S(2.0f);
    if (x + menuWidth > width_ - S(6.0f)) {
        x = menu_.anchorX - menuWidth - S(2.0f);
    }
    float y = menu_.anchorY + S(2.0f);
    if (y + menuHeight > height_ - S(6.0f)) {
        y = menu_.anchorY - menuHeight - S(2.0f);
    }
    x = std::clamp(x, S(6.0f), std::max(S(6.0f), width_ - menuWidth - S(6.0f)));
    y = std::clamp(y, S(6.0f), std::max(S(6.0f), height_ - menuHeight - S(6.0f)));
    menu_.rect = {x, y, menuWidth, menuHeight};
    float itemY = y + padding;
    for (int i = 0; i < kActionCount; ++i) {
        menu_.items[i] = {x + padding, itemY, menuWidth - padding * 2.0f, itemHeight};
        menu_.enabled[i] = CanExecuteContextAction(static_cast<AddExplorerAction>(i));
        itemY += itemHeight;
        if (ActionHasSeparatorAfter(i)) {
            itemY += separator;
        }
    }
}

void AddPage::UpdateContextMenuInput(const UiInput& input) {
    LayoutContextMenu();
    if (ContainsKey(input, GLFW_KEY_ESCAPE) || input.mousePressedRight) {
        DismissContextMenu();
        return;
    }
    if (input.mousePressed) {
        menu_.pressedItem = -1;
        menu_.dismissPressed = !menu_.rect.contains(input.mouseX, input.mouseY);
        for (int i = 0; i < kActionCount; ++i) {
            if (menu_.items[i].contains(input.mouseX, input.mouseY)) {
                menu_.pressedItem = i;
                break;
            }
        }
    }
    if (input.mouseReleased) {
        const int pressedItem = menu_.pressedItem;
        const bool dismissPressed = menu_.dismissPressed;
        menu_.pressedItem = -1;
        menu_.dismissPressed = false;
        if (pressedItem >= 0 && pressedItem < kActionCount &&
            menu_.items[pressedItem].contains(input.mouseX, input.mouseY) &&
            menu_.enabled[pressedItem]) {
            const AddExplorerAction action = static_cast<AddExplorerAction>(pressedItem);
            DismissContextMenu();
            ExecuteContextAction(action);
            return;
        }
        if (dismissPressed && !menu_.rect.contains(input.mouseX, input.mouseY)) {
            DismissContextMenu();
        }
    }
}

void AddPage::ExecuteContextAction(AddExplorerAction action) {
    switch (action) {
    case AddExplorerAction::NewFile:
        StartInlineNew(InlineEditKind::NewFile);
        break;
    case AddExplorerAction::NewFolder:
        StartInlineNew(InlineEditKind::NewFolder);
        break;
    case AddExplorerAction::Copy:
        CopyOrCutSelection(false);
        break;
    case AddExplorerAction::Cut:
        CopyOrCutSelection(true);
        break;
    case AddExplorerAction::Paste:
        PasteClipboard();
        break;
    case AddExplorerAction::Rename:
        StartInlineRename();
        break;
    case AddExplorerAction::Delete:
        DeleteSelectedFolder();
        break;
    case AddExplorerAction::Refresh:
        RefreshTree(selectedPath_, true);
        break;
    case AddExplorerAction::Count:
        break;
    }
}

Rect AddPage::ContextMenuItemRect(AddExplorerAction action) const {
    const int index = static_cast<int>(action);
    if (!menu_.open || index < 0 || index >= kActionCount) {
        return {};
    }
    return menu_.items[index];
}

bool AddPage::ContextMenuItemEnabled(AddExplorerAction action) const {
    const int index = static_cast<int>(action);
    if (!menu_.open || index < 0 || index >= kActionCount) {
        return false;
    }
    return menu_.enabled[index];
}

void AddPage::CopyOrCutSelection(bool cut) {
    if (!rootValid_ || selectedPath_.empty() || PathIsSame(selectedPath_, root_)) {
        return;
    }
    clipboardPaths_ = {selectedPath_.lexically_normal()};
    clipboardCut_ = cut;
}

void AddPage::PasteClipboard() {
    if (clipboardPaths_.empty() || !rootValid_ || selectedPath_.empty()) {
        return;
    }
    const std::filesystem::path targetDirectory = selectedPath_;
    std::error_code ec;
    if (!std::filesystem::is_directory(targetDirectory, ec)) {
        return;
    }
    const bool cut = clipboardCut_;
    std::vector<std::filesystem::path> remaining;
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& source : clipboardPaths_) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (!CanPastePathInto(source, targetDirectory)) {
            remaining.push_back(source);
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            remaining.push_back(source);
            continue;
        }
        std::error_code opEc;
        if (cut) {
            std::filesystem::rename(source, destination, opEc);
            if (opEc) {
                LogWarn("Failed to move '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                remaining.push_back(source);
                continue;
            }
        } else {
            std::filesystem::copy(source, destination,
                                  std::filesystem::copy_options::recursive, opEc);
            if (opEc) {
                LogWarn("Failed to copy '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                std::error_code cleanupEc;
                std::filesystem::remove_all(destination, cleanupEc);
                remaining.push_back(source);
                continue;
            }
            remaining.push_back(source);
        }
        destinations.push_back(destination);
    }
    clipboardPaths_ = std::move(remaining);
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    if (!destinations.empty()) {
        expanded_.insert(targetDirectory.wstring());
        RefreshTree(destinations.front(), true);
    }
}

void AddPage::DeleteSelectedFolder() {
    if (!rootValid_ || selectedPath_.empty() || PathIsSame(selectedPath_, root_)) {
        return;
    }
    const std::filesystem::path target = selectedPath_.lexically_normal();
    std::filesystem::path parent = target.parent_path();
    if (parent.empty() || !PathIsInsideOrEqualIgnoringCase(parent, root_)) {
        parent = root_;
    }
    const bool moved = recycleBinHandler_ ? recycleBinHandler_(target)
                                           : platform::MoveToRecycleBin(target);
    if (!moved) {
        return;
    }
    for (auto it = clipboardPaths_.begin(); it != clipboardPaths_.end();) {
        if (PathIsInsideOrEqualIgnoringCase(*it, target)) {
            it = clipboardPaths_.erase(it);
        } else {
            ++it;
        }
    }
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    std::wstring prefix = target.wstring();
    prefix.push_back(std::filesystem::path::preferred_separator);
    for (auto it = expanded_.begin(); it != expanded_.end();) {
        if (*it == target.wstring() ||
            (it->size() > prefix.size() &&
             _wcsnicmp(it->c_str(), prefix.c_str(), prefix.size()) == 0)) {
            it = expanded_.erase(it);
        } else {
            ++it;
        }
    }
    RefreshTree(parent, true);
}

void AddPage::HandleInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (pathFocused_) {
            CancelPathEdit();
            return;
        }
        if (onCancel) {
            onCancel();
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        if (pathFocused_) {
            CommitPathEdit(true);
            return;
        }
        ConfirmAdd();
        return;
    }

    if (nameFocused_) {
        const TextEditLimits limits{0, 120, false};
        bool edited = TextEditHandleKeys(name_, input, limits);
        edited = TextEditHandleChars(name_, input, limits) || edited;
        if (edited) {
            name_.blinkStart = time_;
            nameError_.clear();
            UpdateNameScroll();
        }
    }
    if (pathFocused_) {
        const TextEditLimits limits{0, 512, false};
        bool edited = TextEditHandleKeys(pathEdit_, input, limits);
        edited = TextEditHandleChars(pathEdit_, input, limits) || edited;
        if (edited) {
            pathEdit_.blinkStart = time_;
            pathError_.clear();
            UpdatePathScroll();
        }
    }

    if (input.mousePressedRight) {
        if (pathFocused_ && !layout_.pathBar.contains(input.mouseX, input.mouseY)) {
            CommitPathEdit(false);
        }
        if (layout_.explorer.contains(input.mouseX, input.mouseY)) {
            OpenContextMenu(input.mouseX, input.mouseY);
        }
        return;
    }

    if (!nameFocused_ && !pathFocused_) {
        if (input.ctrl && input.alt && !input.shift) {
            if (ContainsKey(input, GLFW_KEY_N)) {
                StartInlineNew(InlineEditKind::NewFile);
            } else if (ContainsKey(input, GLFW_KEY_M)) {
                StartInlineNew(InlineEditKind::NewFolder);
            }
        } else if (input.ctrl && !input.alt) {
            if (ContainsKey(input, GLFW_KEY_C) && !input.shift) {
                CopyOrCutSelection(false);
            } else if (ContainsKey(input, GLFW_KEY_X) && !input.shift) {
                CopyOrCutSelection(true);
            } else if (ContainsKey(input, GLFW_KEY_V) && !input.shift) {
                PasteClipboard();
            }
        } else if (ContainsKey(input, GLFW_KEY_F2)) {
            StartInlineRename();
        } else if (ContainsKey(input, GLFW_KEY_DELETE)) {
            DeleteSelectedFolder();
        }
    }

    if (std::fabs(input.scrollY) > 0.0001f &&
        layout_.explorer.contains(input.mouseX, input.mouseY) && MaxScroll() > 0.0f) {
        scroll_ -= input.scrollY * S(48.0f);
        ClampScroll();
    }

    if (input.mousePressed) {
        press_ = PressState{};
        int pressedCard = -1;
        for (int i = 0; i < kTypeCount; ++i) {
            if (layout_.typeCards[i].contains(input.mouseX, input.mouseY)) {
                pressedCard = i;
                break;
            }
        }
        if (pathFocused_ && !layout_.pathBar.contains(input.mouseX, input.mouseY)) {
            CommitPathEdit(false);
        }
        if (layout_.confirmButton.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Confirm;
        } else if (layout_.cancelButton.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Cancel;
        } else if (pressedCard >= 0) {
            press_.kind = PressKind::TypeCard;
            press_.index = pressedCard;
        } else if (layout_.pathBar.contains(input.mouseX, input.mouseY)) {
            nameFocused_ = false;
            if (!pathFocused_) {
                pathFocused_ = true;
                pathEdit_.SelectAll();
            } else {
                pathEdit_.SetCaret(CaretFromMouse(input.mouseX, pathEdit_, layout_.pathBar,
                                                  pathScrollX_, Px(13.0f)));
            }
            pathEdit_.blinkStart = time_;
            UpdatePathScroll();
        } else if (layout_.nameField.contains(input.mouseX, input.mouseY)) {
            pathFocused_ = false;
            nameFocused_ = true;
            name_.SetCaret(CaretFromMouse(input.mouseX, name_, layout_.nameField, nameScrollX_,
                                          Px(14.0f)));
            name_.blinkStart = time_;
            UpdateNameScroll();
        } else {
            const int row = RowAt(input.mouseX, input.mouseY);
            if (row >= 0 && !rows_[row].pendingCreate) {
                nameFocused_ = false;
                if (FolderRowChevronRect(row).contains(input.mouseX, input.mouseY)) {
                    press_.kind = PressKind::Chevron;
                } else {
                    press_.kind = PressKind::Row;
                }
                press_.index = row;
                press_.rowKey = rows_[row].key;
            } else {
                nameFocused_ = false;
            }
        }
    }

    if (input.mouseReleased) {
        const PressState pressed = press_;
        press_ = PressState{};
        CompletePress(pressed, input);
    }
}

void AddPage::CompletePress(const PressState& pressed, const UiInput& input) {
    if (pressed.kind == PressKind::None || pressed.kind == PressKind::PathField) {
        return;
    }
    if (pressed.kind == PressKind::Confirm) {
        if (layout_.confirmButton.contains(input.mouseX, input.mouseY)) {
            ConfirmAdd();
        }
        return;
    }
    if (pressed.kind == PressKind::Cancel) {
        if (layout_.cancelButton.contains(input.mouseX, input.mouseY) && onCancel) {
            onCancel();
        }
        return;
    }
    if (pressed.kind == PressKind::TypeCard) {
        if (pressed.index >= 0 && pressed.index < kTypeCount &&
            layout_.typeCards[pressed.index].contains(input.mouseX, input.mouseY)) {
            SelectType(pressed.index);
        }
        return;
    }
    const int row = FindRow(pressed.rowKey);
    if (row < 0 || rows_[row].pendingCreate) {
        return;
    }
    if (pressed.kind == PressKind::Chevron) {
        if (layout_.explorer.contains(input.mouseX, input.mouseY) &&
            FolderRowChevronRect(row).contains(input.mouseX, input.mouseY)) {
            ToggleRow(row);
        }
        return;
    }
    if (pressed.kind == PressKind::Row) {
        if (!layout_.explorer.contains(input.mouseX, input.mouseY) ||
            !FolderRowRect(row).contains(input.mouseX, input.mouseY)) {
            return;
        }
        SelectRow(row);
        const bool doubleClick = lastClickKey_ == pressed.rowKey && time_ >= lastClickTime_ &&
                                 time_ - lastClickTime_ <= 0.45;
        lastClickKey_ = pressed.rowKey;
        lastClickTime_ = time_;
        if (doubleClick) {
            ToggleRow(row);
        }
    }
}

void AddPage::UpdateCursor() {
    cursor_ = CursorType::Arrow;
    if (menu_.open) {
        for (int i = 0; i < kActionCount; ++i) {
            if (menu_.enabled[i] && menu_.items[i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        return;
    }
    if (inlineEdit_.kind != InlineEditKind::None) {
        const Rect field = InlineEditRect();
        if (field.w > 0.0f && field.h > 0.0f && field.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::IBeam;
        }
        return;
    }
    if ((layout_.nameField.contains(mouseX_, mouseY_) && !name_.text.empty()) ||
        layout_.pathBar.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::IBeam;
        return;
    }
    bool overTypeCard = false;
    for (const Rect& card : layout_.typeCards) {
        overTypeCard = overTypeCard || card.contains(mouseX_, mouseY_);
    }
    if (layout_.confirmButton.contains(mouseX_, mouseY_) ||
        layout_.cancelButton.contains(mouseX_, mouseY_) || overTypeCard) {
        cursor_ = CursorType::Hand;
        return;
    }
    const int row = RowAt(mouseX_, mouseY_);
    if (row >= 0 && !rows_[row].pendingCreate) {
        cursor_ = CursorType::Hand;
    }
}

Rect AddPage::TypeCardRect(int index) const {
    if (index < 0 || index >= kTypeCount) {
        return {};
    }
    return layout_.typeCards[index];
}

CursorType AddPage::Update(const UiInput& input) {
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    time_ = input.time;
    ComputeLayout();
    ClampScroll();
    if (inlineEdit_.kind != InlineEditKind::None) {
        UpdateInlineEditInput(input);
        ComputeLayout();
        ClampScroll();
        UpdateCursor();
        return cursor_;
    }
    if (menu_.open) {
        UpdateContextMenuInput(input);
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }
    HandleInput(input);
    ComputeLayout();
    ClampScroll();
    UpdateCursor();
    return cursor_;
}

void AddPage::Draw(DrawList& drawList) {
    ComputeLayout();
    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.contentBg);
    drawList.AddRect(layout_.sidebar, theme_.navBg);
    const float line = std::max(1.0f, S(1.0f));
    drawList.AddRect({layout_.sidebar.right() - line, 0.0f, line, height_}, theme_.divider);

    const int sidebarTitlePx = Px(15.0f);
    drawList.AddText(fonts_, layout_.sidebarTitle.x,
                     BaselineInRect(layout_.sidebarTitle, kFaceBold, sidebarTitlePx), "类型",
                     kFaceBold, sidebarTitlePx, theme_.text);

    for (int i = 0; i < kTypeCount; ++i) {
        const Rect& card = layout_.typeCards[i];
        if (card.w <= 0.0f || card.h <= 0.0f) {
            continue;
        }
        const bool selected = selectedType_ == i;
        const bool hovered = card.contains(mouseX_, mouseY_) && !menu_.open;
        Color background = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        float borderThickness = S(1.0f);
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, 0.14f);
            border = theme_.accent;
            borderThickness = S(2.0f);
        } else if (hovered) {
            background = theme_.menuHover;
            border = Mix(theme_.fieldBorder, theme_.text, 0.22f);
        }
        drawList.AddRoundedRect(card, S(14.0f), background);
        drawList.AddRoundedRectOutline(card, S(14.0f), borderThickness, border);

        const float tileSize = S(72.0f);
        const Rect tile{card.x + (card.w - tileSize) * 0.5f, card.y + S(26.0f), tileSize,
                        tileSize};
        drawList.AddRoundedRect(
            tile, S(16.0f),
            Mix(theme_.fieldBg, theme_.accent, selected ? 0.22f : 0.07f));
        if (selected) {
            drawList.AddRoundedRectOutline(tile, S(16.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 150));
        }
        const float iconInset = S(18.0f);
        const Rect iconBox = tile.inset(iconInset);
        const Color iconColor = selected ? theme_.accent : theme_.textDim;
        if (i == 0) {
            icons::Cube(drawList, iconBox, iconColor);
        } else if (i == 1) {
            icons::Code(drawList, iconBox, iconColor);
        } else {
            // Material blueprint: the same three-port node glyph as the
            // material panel's title bar.
            const Vec2 a{iconBox.x + iconBox.w * 0.20f, iconBox.y + iconBox.h * 0.30f};
            const Vec2 b{iconBox.x + iconBox.w * 0.78f, iconBox.y + iconBox.h * 0.22f};
            const Vec2 c{iconBox.x + iconBox.w * 0.48f, iconBox.y + iconBox.h * 0.80f};
            const float glyphLine = std::max(1.5f, S(1.8f));
            const float glyphNode = std::max(2.2f, S(3.0f));
            drawList.AddLine(a, b, glyphLine, iconColor);
            drawList.AddLine(a, c, glyphLine, iconColor);
            drawList.AddCircle(a, glyphNode, iconColor, 14);
            drawList.AddCircle(b, glyphNode, iconColor, 14);
            drawList.AddCircle(c, glyphNode, iconColor, 14);
        }

        const int labelPx = Px(15.0f);
        const int labelFace = selected ? kFaceBold : kFaceRegular;
        const std::string label = TypeLabel(i);
        const float labelWidth = fonts_.Measure(label, labelFace, labelPx);
        const Rect labelRect{card.x, tile.bottom() + S(14.0f), card.w, S(22.0f)};
        drawList.AddText(fonts_, card.center().x - labelWidth * 0.5f,
                         BaselineInRect(labelRect, labelFace, labelPx), label, labelFace,
                         labelPx, selected ? theme_.text : theme_.textDim);
    }

    const int headingPx = Px(15.0f);
    drawList.AddText(fonts_, layout_.locationLabel.x,
                     BaselineInRect(layout_.locationLabel, kFaceBold, headingPx), "位置",
                     kFaceBold, headingPx, theme_.text);
    if (!pathError_.empty()) {
        const int errorPx = Px(12.0f);
        const float errorWidth = fonts_.Measure(pathError_, kFaceRegular, errorPx);
        drawList.AddText(fonts_, layout_.locationLabel.right() - errorWidth,
                         BaselineInRect(layout_.locationLabel, kFaceRegular, errorPx),
                         pathError_, kFaceRegular, errorPx, theme_.danger);
    }

    drawList.AddRoundedRect(layout_.pathBar, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(
        layout_.pathBar, S(8.0f),
        pathFocused_ ? std::max(1.5f, S(1.5f)) : std::max(1.0f, S(1.0f)),
        !pathError_.empty() ? theme_.danger
                            : (pathFocused_ ? theme_.fieldBorderFocus : theme_.fieldBorder));
    {
        const Rect inner{layout_.pathBar.x + S(2.0f), layout_.pathBar.y + S(2.0f),
                         std::max(0.0f, layout_.pathBar.w - S(4.0f)),
                         std::max(0.0f, layout_.pathBar.h - S(4.0f))};
        drawList.SetScissor(inner);
        const int pathPx = Px(13.0f);
        const float padX = S(10.0f);
        const float textX = layout_.pathBar.x + padX - pathScrollX_;
        const float baseline = BaselineInRect(layout_.pathBar, kFaceRegular, pathPx);
        if (pathEdit_.text.empty()) {
            const std::string placeholder = rootValid_ ? "输入文件夹路径" : "项目目录不存在";
            drawList.AddText(fonts_, layout_.pathBar.x + padX, baseline, placeholder,
                             kFaceRegular, pathPx, theme_.textFaint);
        } else {
            if (pathFocused_ && pathEdit_.HasSelection()) {
                const float startX =
                    textX + fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.SelectionStart(),
                                                 kFaceRegular, pathPx);
                const float endX =
                    textX + fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.SelectionEnd(),
                                                 kFaceRegular, pathPx);
                if (endX > startX) {
                    drawList.AddRect({startX, layout_.pathBar.y + S(7.0f), endX - startX,
                                      layout_.pathBar.h - S(14.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            drawList.AddText(fonts_, textX, baseline, pathEdit_.text, kFaceRegular, pathPx,
                             rootValid_ ? theme_.text : theme_.textFaint);
        }
        if (pathFocused_) {
            const double blink = time_ - pathEdit_.blinkStart;
            const bool visible = blink < 0.0 || std::fmod(blink, 1.0) < 0.6;
            if (visible) {
                const float caretX =
                    textX + fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.caret,
                                                 kFaceRegular, pathPx);
                drawList.AddRect({caretX, layout_.pathBar.y + S(7.0f),
                                  std::max(1.0f, S(1.5f)), layout_.pathBar.h - S(14.0f)},
                                 theme_.accent);
            }
        }
        drawList.ResetScissor();
    }

    drawList.AddRoundedRect(layout_.explorer, S(10.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.explorer, S(10.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    const Rect explorerInner{layout_.explorer.x + S(2.0f), layout_.explorer.y + S(2.0f),
                             std::max(0.0f, layout_.explorer.w - S(4.0f)),
                             std::max(0.0f, layout_.explorer.h - S(4.0f))};
    drawList.SetScissor(explorerInner);
    const int inlineRow = InlineEditRowIndex();
    if (rows_.empty()) {
        const int emptyPx = Px(13.0f);
        const std::string emptyText = rootValid_ ? "没有可用的文件夹" : "项目目录不存在";
        const float emptyWidth = fonts_.Measure(emptyText, kFaceRegular, emptyPx);
        drawList.AddText(fonts_, layout_.explorer.center().x - emptyWidth * 0.5f,
                         BaselineInRect(layout_.explorer, kFaceRegular, emptyPx), emptyText,
                         kFaceRegular, emptyPx, theme_.textFaint);
    } else {
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const FolderRow& info = rows_[i];
            const Rect row = FolderRowRect(i);
            if (row.bottom() < layout_.explorer.y || row.y > layout_.explorer.bottom()) {
                continue;
            }
            const bool selected = FolderRowSelected(i);
            const bool hovered = !menu_.open && !info.pendingCreate &&
                                 layout_.explorer.contains(mouseX_, mouseY_) &&
                                 row.contains(mouseX_, mouseY_);
            if (selected) {
                drawList.AddRoundedRect(row, S(7.0f), theme_.navSelectedBg);
                drawList.AddRect({row.x, row.y + S(5.0f), S(2.0f), row.h - S(10.0f)},
                                 theme_.accent);
            } else if (hovered) {
                drawList.AddRoundedRect(row, S(7.0f), theme_.menuHover);
            }
            const float indent =
                row.x + S(6.0f) + static_cast<float>(info.depth) * S(16.0f);
            if (info.isDirectory && !info.pendingCreate) {
                const Rect chevron = FolderRowChevronRect(i);
                icons::Chevron(drawList, chevron.inset(S(3.0f)), info.expanded,
                               selected ? theme_.accent : theme_.textDim);
            }
            const float iconSize = S(16.0f);
            const float iconX = info.pendingCreate ? indent + S(2.0f) : indent + S(20.0f);
            const Rect iconBox{iconX, row.y + (row.h - iconSize) * 0.5f, iconSize, iconSize};
            if (info.isDirectory) {
                icons::Folder(drawList, iconBox,
                              selected ? theme_.navSelectedIcon : theme_.textDim);
            } else {
                icons::File(drawList, iconBox,
                            selected ? theme_.navSelectedIcon : theme_.textDim);
            }
            if (i == inlineRow) {
                const Rect field = InlineEditFieldRect(i);
                const bool hasError = !inlineEdit_.error.empty();
                drawList.AddRoundedRect(field, S(6.0f), theme_.fieldBg);
                drawList.AddRoundedRectOutline(
                    field, S(6.0f), std::max(1.0f, S(1.0f)),
                    hasError ? theme_.danger : theme_.fieldBorderFocus);
                const Rect inner{field.x + S(2.0f), field.y + S(1.0f),
                                 std::max(0.0f, field.w - S(4.0f)),
                                 std::max(0.0f, field.h - S(2.0f))};
                drawList.SetScissor(inner);
                const int editPx = Px(14.0f);
                const float padX = S(4.0f);
                const float textX = field.x + padX;
                const float baseline = BaselineInRect(field, kFaceRegular, editPx);
                if (inlineEdit_.HasSelection()) {
                    const float startX =
                        textX + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionStart(),
                                                     kFaceRegular, editPx);
                    const float endX =
                        textX + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionEnd(),
                                                     kFaceRegular, editPx);
                    if (endX > startX) {
                        drawList.AddRect({startX, field.y + S(4.0f), endX - startX,
                                          field.h - S(8.0f)},
                                         WithAlpha(theme_.accent, 70));
                    }
                }
                drawList.AddText(fonts_, textX, baseline, inlineEdit_.text, kFaceRegular,
                                 editPx, theme_.text);
                const double blink = time_ - inlineEdit_.blinkStart;
                if (blink < 0.0 || std::fmod(blink, 1.0) < 0.6) {
                    const float caretX =
                        textX + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.caret,
                                                     kFaceRegular, editPx);
                    drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                      field.h - S(8.0f)},
                                     theme_.accent);
                }
                drawList.ResetScissor();
            } else if (!info.pendingCreate) {
                const int rowPx = Px(13.0f);
                const float textX = iconBox.right() + S(7.0f);
                const float maxTextWidth = std::max(0.0f, row.right() - S(6.0f) - textX);
                drawList.AddTextEllipsized(
                    fonts_, textX, BaselineInRect(row, kFaceRegular, rowPx), info.name,
                    kFaceRegular, rowPx, selected ? theme_.navSelectedText : theme_.text,
                    maxTextWidth);
            }
        }
    }
    drawList.ResetScissor();

    const float maxScroll = MaxScroll();
    if (maxScroll > 0.0f) {
        const float pad = S(6.0f);
        const float visible = std::max(0.0f, layout_.explorer.h - pad * 2.0f);
        const float content = S(kFolderRowHeight) * static_cast<float>(rows_.size());
        const float thumbHeight =
            std::max(S(24.0f), visible * std::min(1.0f, visible / std::max(1.0f, content)));
        const float travel = std::max(0.0f, visible - thumbHeight);
        const float thumbY = layout_.explorer.y + pad + (scroll_ / maxScroll) * travel;
        const Rect thumb{layout_.explorer.right() - S(11.0f), thumbY, S(4.0f), thumbHeight};
        drawList.AddRoundedRect(thumb, S(2.0f), theme_.scrollThumb);
    }

    const int fieldLabelPx = Px(13.0f);
    drawList.AddText(fonts_, layout_.nameLabel.x,
                     BaselineInRect(layout_.nameLabel, kFaceRegular, fieldLabelPx), "名称",
                     kFaceRegular, fieldLabelPx, theme_.textDim);
    if (!nameError_.empty()) {
        const int errorPx = Px(12.0f);
        const float errorWidth = fonts_.Measure(nameError_, kFaceRegular, errorPx);
        drawList.AddText(fonts_, layout_.nameLabel.right() - errorWidth,
                         BaselineInRect(layout_.nameLabel, kFaceRegular, errorPx),
                         nameError_, kFaceRegular, errorPx, theme_.danger);
    }

    const Rect& field = layout_.nameField;
    drawList.AddRoundedRect(field, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(
        field, S(8.0f),
        nameFocused_ ? std::max(1.5f, S(1.5f)) : std::max(1.0f, S(1.0f)),
        nameFocused_ ? theme_.fieldBorderFocus : theme_.fieldBorder);

    const Rect fieldInner{field.x + S(2.0f), field.y + S(2.0f),
                          std::max(0.0f, field.w - S(4.0f)),
                          std::max(0.0f, field.h - S(4.0f))};
    drawList.SetScissor(fieldInner);
    {
        const int namePx = Px(14.0f);
        const float padX = S(10.0f);
        const float textX = field.x + padX - nameScrollX_;
        const float baseline = BaselineInRect(field, kFaceRegular, namePx);
        if (name_.text.empty()) {
            drawList.AddText(fonts_, field.x + padX, baseline, "输入名称", kFaceRegular,
                             namePx, theme_.textFaint);
        } else {
            if (name_.HasSelection()) {
                const float startX =
                    textX + fonts_.MeasurePrefix(name_.text, name_.SelectionStart(),
                                                 kFaceRegular, namePx);
                const float endX =
                    textX + fonts_.MeasurePrefix(name_.text, name_.SelectionEnd(),
                                                 kFaceRegular, namePx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(8.0f), endX - startX,
                                      field.h - S(16.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            drawList.AddText(fonts_, textX, baseline, name_.text, kFaceRegular, namePx,
                             theme_.text);
        }
        if (nameFocused_) {
            const double blink = time_ - name_.blinkStart;
            const bool visible = blink < 0.0 || std::fmod(blink, 1.0) < 0.6;
            if (visible) {
                const float caretX =
                    textX + fonts_.MeasurePrefix(name_.text, name_.caret, kFaceRegular,
                                                 namePx);
                drawList.AddRect({caretX, field.y + S(8.0f), std::max(1.0f, S(1.5f)),
                                  field.h - S(16.0f)},
                                 theme_.accent);
            }
        }
    }
    drawList.ResetScissor();

    const int buttonPx = Px(14.0f);
    auto drawButton = [&](const Rect& rect, const std::string& label, bool primary) {
        if (rect.w <= 0.0f || rect.h <= 0.0f) {
            return;
        }
        const bool hovered = rect.contains(mouseX_, mouseY_) && !menu_.open;
        bool pressed = false;
        if (primary) {
            pressed = press_.kind == PressKind::Confirm && hovered;
        } else {
            pressed = press_.kind == PressKind::Cancel && hovered;
        }
        Color background = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        Color textColor = theme_.text;
        if (primary) {
            background = pressed ? theme_.accentPressed
                                 : hovered ? theme_.accentHover : theme_.accent;
            border = background;
            textColor = theme_.accentText;
        } else {
            if (hovered) {
                background = theme_.menuHover;
                border = Mix(theme_.fieldBorder, theme_.text, 0.22f);
            } else if (pressed) {
                background = theme_.fieldBorder;
            }
        }
        drawList.AddRoundedRect(rect, S(8.0f), background);
        drawList.AddRoundedRectOutline(rect, S(8.0f), std::max(1.0f, S(1.0f)), border);
        const float textWidth = fonts_.Measure(label, kFaceRegular, buttonPx);
        drawList.AddText(fonts_, rect.center().x - textWidth * 0.5f,
                         BaselineInRect(rect, kFaceRegular, buttonPx), label, kFaceRegular,
                         buttonPx, textColor);
    };
    drawButton(layout_.cancelButton, "取消", false);
    drawButton(layout_.confirmButton, "确定", true);

    if (menu_.open) {
        const Rect& menu = menu_.rect;
        drawList.AddRoundedRect(menu, S(10.0f), theme_.menuBg);
        drawList.AddRoundedRectOutline(menu, S(10.0f), std::max(1.0f, S(1.0f)),
                                       theme_.menuBorder);
        const int itemPx = Px(13.0f);
        const int shortcutPx = Px(12.0f);
        for (int i = 0; i < kActionCount; ++i) {
            const Rect item = menu_.items[i];
            const bool enabled = menu_.enabled[i];
            const bool hovered = enabled && item.contains(mouseX_, mouseY_);
            const bool pressed = hovered && menu_.pressedItem == i;
            if (hovered) {
                drawList.AddRoundedRect(item, S(7.0f),
                                        pressed ? theme_.fieldBorder : theme_.menuHover);
            }
            const auto action = static_cast<AddExplorerAction>(i);
            const Color textColor = enabled ? theme_.text : theme_.textFaint;
            drawList.AddText(fonts_, item.x + S(12.0f),
                             BaselineInRect(item, kFaceRegular, itemPx),
                             ExplorerActionLabel(action), kFaceRegular, itemPx, textColor);
            const char* shortcut = ExplorerActionShortcut(action);
            if (shortcut && shortcut[0] != '\0') {
                const std::string shortcutText(shortcut);
                const float shortcutWidth =
                    fonts_.Measure(shortcutText, kFaceRegular, shortcutPx);
                drawList.AddText(fonts_, item.right() - S(10.0f) - shortcutWidth,
                                 BaselineInRect(item, kFaceRegular, shortcutPx), shortcutText,
                                 kFaceRegular, shortcutPx,
                                 enabled ? theme_.textDim : theme_.textFaint);
            }
            if (ActionHasSeparatorAfter(i)) {
                const float separatorY = item.bottom() + S(4.5f);
                drawList.AddRect({menu.x + S(8.0f), separatorY, menu.w - S(16.0f),
                                  std::max(1.0f, S(1.0f))},
                                 theme_.divider);
            }
        }
    }
}

} // namespace intro
