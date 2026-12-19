#include "file_picker.h"

#include "draw.h"
#include "font.h"
#include "icons.h"
#include "platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;
constexpr double kDoubleClickSeconds = 0.45;
constexpr float kRowHeight = 30.0f;
constexpr float kIndent = 16.0f;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

std::string LowerAscii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

bool SamePath(const std::filesystem::path& a, const std::filesystem::path& b) {
    return a.lexically_normal() == b.lexically_normal();
}

bool IsInsideOrEqual(const std::filesystem::path& candidate,
                     const std::filesystem::path& root) {
    if (SamePath(candidate, root)) {
        return true;
    }
    const std::filesystem::path rel = candidate.lexically_normal().lexically_relative(
        root.lexically_normal());
    if (rel.empty()) {
        return false;
    }
    const std::filesystem::path first = *rel.begin();
    return first != L"..";
}

} // namespace

FilePicker::FilePicker(FontAtlas& fonts) : fonts_(fonts) {}

void FilePicker::SetViewport(const Rect& bounds, float scale) {
    bounds_ = bounds;
    scale_ = std::max(0.5f, scale);
    if (open_) {
        Layout();
        ClampScroll();
    }
}

void FilePicker::SetTheme(const Theme& theme) { theme_ = theme; }

float FilePicker::S(float value) const { return std::round(value * scale_); }

int FilePicker::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float FilePicker::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

bool FilePicker::IsSceneFile(const std::filesystem::path& path) const {
    return LowerAscii(platform::PathToUtf8(path.extension())) == ".iscene";
}

bool FilePicker::IsInsideRoot(const std::filesystem::path& path) const {
    if (root_.empty() || path.empty()) {
        return false;
    }
    return IsInsideOrEqual(path, root_);
}

void FilePicker::Open(Mode mode, const std::filesystem::path& root,
                      const std::filesystem::path& initial) {
    mode_ = mode;
    open_ = true;
    selected_.clear();
    resultPath_.clear();
    error_.clear();
    scroll_ = 0.0f;
    press_ = Press::None;
    pressedRow_ = -1;
    lastClickKey_.clear();
    lastClickTime_ = -10000.0;
    cache_.clear();
    expanded_.clear();
    rows_.clear();

    std::error_code ec;
    std::filesystem::path candidate = root;
    if (!candidate.empty() && std::filesystem::is_regular_file(candidate, ec)) {
        candidate = candidate.parent_path();
    }
    while (!candidate.empty() && !std::filesystem::is_directory(candidate, ec)) {
        const std::filesystem::path parent = candidate.parent_path();
        if (parent == candidate) {
            candidate.clear();
            break;
        }
        candidate = parent;
    }
    if (candidate.empty()) {
        const std::filesystem::path cwd = std::filesystem::current_path(ec);
        if (!ec && std::filesystem::is_directory(cwd, ec)) {
            candidate = cwd;
        }
    }
    root_ = candidate.lexically_normal();
    rootName_ = platform::PathToUtf8(root_.filename());
    if (rootName_.empty()) {
        rootName_ = platform::PathToUtf8(root_);
    }
    selected_ = root_;
    expanded_.insert(root_.wstring());

    std::filesystem::path initialPath = initial;
    if (!initialPath.empty()) {
        initialPath = initialPath.lexically_normal();
        if (!std::filesystem::is_regular_file(initialPath, ec) &&
            !std::filesystem::is_directory(initialPath, ec)) {
            initialPath.clear();
        }
    }
    if (!initialPath.empty() && IsInsideRoot(initialPath)) {
        if (std::filesystem::is_regular_file(initialPath, ec)) {
            if (mode_ == Mode::SceneFile && IsSceneFile(initialPath)) {
                selected_ = initialPath;
            }
            initialPath = initialPath.parent_path();
        } else {
            selected_ = initialPath;
        }
        ExpandPath(initialPath);
    }
    RebuildRows();
    Layout();
    ClampScroll();
}

void FilePicker::Close() {
    open_ = false;
    press_ = Press::None;
    pressedRow_ = -1;
}

void FilePicker::EnsureDirectoryLoaded(const std::filesystem::path& directory) {
    const std::wstring key = directory.wstring();
    if (cache_.find(key) != cache_.end()) {
        return;
    }
    std::vector<Entry> entries;
    std::error_code ec;
    std::filesystem::directory_iterator it(
        directory, std::filesystem::directory_options::skip_permission_denied, ec);
    if (!ec) {
        for (const auto& item : it) {
            std::error_code entryEc;
            const bool isDirectory = item.is_directory(entryEc);
            if (!isDirectory) {
                if (mode_ != Mode::SceneFile || !IsSceneFile(item.path()) ||
                    !item.is_regular_file(entryEc)) {
                    continue;
                }
            }
            const std::filesystem::path filename = item.path().filename();
            if (filename.empty()) {
                continue;
            }
            entries.push_back({item.path(), platform::PathToUtf8(filename), isDirectory});
        }
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.isDirectory != b.isDirectory) {
            return a.isDirectory;
        }
        const std::string lowerA = LowerAscii(a.name);
        const std::string lowerB = LowerAscii(b.name);
        if (lowerA != lowerB) {
            return lowerA < lowerB;
        }
        return a.name < b.name;
    });
    cache_.emplace(key, std::move(entries));
}

void FilePicker::AppendRows(const std::filesystem::path& directory, int depth) {
    if (depth > 24) {
        return;
    }
    EnsureDirectoryLoaded(directory);
    const auto found = cache_.find(directory.wstring());
    if (found == cache_.end()) {
        return;
    }
    for (const Entry& entry : found->second) {
        const std::wstring key = entry.path.wstring();
        const bool expanded = entry.isDirectory && expanded_.count(key) > 0;
        rows_.push_back({key, entry.path, entry.name, entry.isDirectory, expanded, depth, false});
        if (expanded) {
            AppendRows(entry.path, depth + 1);
        }
    }
}

void FilePicker::RebuildRows() {
    rows_.clear();
    if (root_.empty()) {
        scroll_ = 0.0f;
        return;
    }
    const bool rootExpanded = expanded_.count(root_.wstring()) > 0;
    rows_.push_back({root_.wstring(), root_, rootName_, true, rootExpanded, 0, true});
    if (rootExpanded) {
        AppendRows(root_, 1);
    }
    ClampScroll();
}

void FilePicker::ExpandPath(const std::filesystem::path& path) {
    if (root_.empty() || !IsInsideRoot(path)) {
        return;
    }
    expanded_.insert(root_.wstring());
    const std::filesystem::path relative =
        path.lexically_normal().lexically_relative(root_.lexically_normal());
    std::filesystem::path current = root_;
    for (const std::filesystem::path& part : relative) {
        if (part.empty() || part == L".") {
            continue;
        }
        current /= part;
        std::error_code ec;
        if (std::filesystem::is_directory(current, ec)) {
            EnsureDirectoryLoaded(current);
            expanded_.insert(current.wstring());
        }
    }
}

void FilePicker::ToggleRow(int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size()) || !rows_[index].isDirectory) {
        return;
    }
    const std::wstring key = rows_[index].key;
    const std::filesystem::path path = rows_[index].path;
    if (expanded_.count(key) > 0) {
        expanded_.erase(key);
        if (IsInsideRoot(selected_) && IsInsideOrEqual(selected_, path) &&
            !SamePath(selected_, path)) {
            selected_ = path;
        }
    } else {
        expanded_.insert(key);
        EnsureDirectoryLoaded(path);
    }
    RebuildRows();
}

void FilePicker::SelectRow(int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return;
    }
    selected_ = rows_[index].path;
    error_.clear();
}

std::string FilePicker::RelativeDisplayPath(const std::filesystem::path& directory) const {
    std::string display = rootName_;
    if (root_.empty() || directory.empty()) {
        return display;
    }
    std::filesystem::path target = directory.lexically_normal();
    if (!IsInsideRoot(target)) {
        return display;
    }
    const std::filesystem::path relative = target.lexically_relative(root_.lexically_normal());
    for (const std::filesystem::path& part : relative) {
        const std::string piece = platform::PathToUtf8(part);
        if (piece.empty() || piece == ".") {
            continue;
        }
        if (!display.empty()) {
            display += '\\';
        }
        display += piece;
    }
    return display;
}

void FilePicker::ClampScroll() {
    const float content = static_cast<float>(rows_.size()) * S(kRowHeight);
    const float maxScroll = std::max(0.0f, content - layout_.listContent.h);
    scroll_ = std::clamp(scroll_, 0.0f, maxScroll);
}

void FilePicker::Layout() {
    const float margin = S(16.0f);
    const float dialogWidth = std::max(S(280.0f), bounds_.w - margin * 2.0f);
    const float dialogHeight = std::max(S(240.0f), bounds_.h - margin * 2.0f);
    const float dialogX = bounds_.x + (bounds_.w - dialogWidth) * 0.5f;
    const float dialogY = bounds_.y + (bounds_.h - dialogHeight) * 0.5f;
    layout_.dialog = {dialogX, dialogY, dialogWidth, dialogHeight};

    const float pad = S(20.0f);
    const float innerX = dialogX + pad;
    const float innerRight = dialogX + dialogWidth - pad;
    layout_.title = {innerX, dialogY + S(16.0f), innerRight - innerX - S(36.0f), S(28.0f)};
    layout_.close = {innerRight - S(28.0f), dialogY + S(14.0f), S(28.0f), S(28.0f)};

    const float pathTop = layout_.title.bottom() + S(12.0f);
    const float pathHeight = S(36.0f);
    layout_.pathBar = {innerX, pathTop, innerRight - innerX, pathHeight};

    const float buttonHeight = S(36.0f);
    const float buttonY = dialogY + dialogHeight - S(20.0f) - buttonHeight;
    const float confirmWidth = S(88.0f);
    const float cancelWidth = S(76.0f);
    layout_.confirm = {innerRight - confirmWidth, buttonY, confirmWidth, buttonHeight};
    layout_.cancel = {layout_.confirm.x - S(10.0f) - cancelWidth, buttonY, cancelWidth,
                      buttonHeight};
    layout_.error = {innerX, buttonY - S(26.0f), innerRight - innerX, S(20.0f)};

    const float listTop = layout_.pathBar.bottom() + S(12.0f);
    const float listBottom = layout_.error.y - S(6.0f);
    layout_.list = {innerX, listTop, innerRight - innerX,
                    std::max(S(60.0f), listBottom - listTop)};
    layout_.listContent = layout_.list.inset(S(4.0f));
}

Rect FilePicker::RowRectAt(int index, float scroll) const {
    const float rowHeight = S(kRowHeight);
    return {layout_.listContent.x,
            layout_.listContent.y + rowHeight * static_cast<float>(index) - scroll,
            layout_.listContent.w, rowHeight};
}

Rect FilePicker::RowChevronRectAt(int index, float scroll) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return {};
    }
    const Rect row = RowRectAt(index, scroll);
    const float size = S(16.0f);
    const float indent = S(6.0f) + static_cast<float>(rows_[static_cast<size_t>(index)].depth) *
                                          S(kIndent);
    return {row.x + indent, row.y + (row.h - size) * 0.5f, size, size};
}

Rect FilePicker::RowRect(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return {};
    }
    return RowRectAt(index, scroll_);
}

Rect FilePicker::RowChevronRect(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return {};
    }
    return RowChevronRectAt(index, scroll_);
}

int FilePicker::RowAt(float x, float y) const {
    if (!layout_.listContent.contains(x, y)) {
        return -1;
    }
    const float rowHeight = S(kRowHeight);
    if (rowHeight <= 0.0f) {
        return -1;
    }
    const int index = static_cast<int>(
        std::floor((y - layout_.listContent.y + scroll_) / rowHeight));
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return -1;
    }
    return index;
}

FilePicker::Result FilePicker::Confirm() {
    std::error_code ec;
    if (mode_ == Mode::Folder) {
        if (selected_.empty() || !std::filesystem::is_directory(selected_, ec)) {
            error_ = "请选择文件夹";
            return Result::None;
        }
        resultPath_ = selected_.lexically_normal();
        Close();
        return Result::Accepted;
    }

    if (selected_.empty()) {
        error_ = "请选择场景文件";
        return Result::None;
    }
    if (!IsSceneFile(selected_) || !std::filesystem::is_regular_file(selected_, ec)) {
        error_ = "请选择 .iscene 文件";
        return Result::None;
    }
    resultPath_ = selected_.lexically_normal();
    Close();
    return Result::Accepted;
}

FilePicker::Result FilePicker::Update(const UiInput& input) {
    if (!open_) {
        return Result::None;
    }
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    Layout();
    ClampScroll();

    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        Close();
        return Result::Cancelled;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        const Result result = Confirm();
        if (result != Result::None) {
            return result;
        }
    }
    if (std::fabs(input.scrollY) > 0.0001f && layout_.list.contains(mouseX_, mouseY_)) {
        scroll_ -= input.scrollY * S(48.0f);
        ClampScroll();
    }

    if (input.mousePressed) {
        press_ = Press::None;
        pressedRow_ = -1;
        if (!layout_.dialog.contains(mouseX_, mouseY_)) {
            press_ = Press::Dismiss;
        } else if (layout_.close.contains(mouseX_, mouseY_)) {
            press_ = Press::Close;
        } else if (layout_.confirm.contains(mouseX_, mouseY_)) {
            press_ = Press::Confirm;
        } else if (layout_.cancel.contains(mouseX_, mouseY_)) {
            press_ = Press::Cancel;
        } else {
            const int row = RowAt(mouseX_, mouseY_);
            if (row >= 0) {
                const Rect chevron = RowChevronRectAt(row, scroll_);
                if (rows_[static_cast<size_t>(row)].isDirectory &&
                    chevron.contains(mouseX_, mouseY_)) {
                    press_ = Press::Chevron;
                } else {
                    press_ = Press::Row;
                }
                pressedRow_ = row;
            }
        }
    }

    if (input.mouseReleased) {
        const Press released = press_;
        const int pressedRow = pressedRow_;
        press_ = Press::None;
        pressedRow_ = -1;
        switch (released) {
        case Press::Dismiss:
            if (!layout_.dialog.contains(mouseX_, mouseY_)) {
                Close();
                return Result::Cancelled;
            }
            break;
        case Press::Close:
            if (layout_.close.contains(mouseX_, mouseY_)) {
                Close();
                return Result::Cancelled;
            }
            break;
        case Press::Cancel:
            if (layout_.cancel.contains(mouseX_, mouseY_)) {
                Close();
                return Result::Cancelled;
            }
            break;
        case Press::Confirm:
            if (layout_.confirm.contains(mouseX_, mouseY_)) {
                const Result result = Confirm();
                if (result != Result::None) {
                    return result;
                }
            }
            break;
        case Press::Chevron: {
            const int row = RowAt(mouseX_, mouseY_);
            if (row >= 0 && row == pressedRow) {
                ToggleRow(row);
            }
            break;
        }
        case Press::Row: {
            const int row = RowAt(mouseX_, mouseY_);
            if (row >= 0 && row == pressedRow &&
                row < static_cast<int>(rows_.size())) {
                const Row& info = rows_[static_cast<size_t>(row)];
                const std::string key = platform::PathToUtf8(info.path);
                const bool doubleClick =
                    key == lastClickKey_ && input.time >= lastClickTime_ &&
                    input.time - lastClickTime_ <= kDoubleClickSeconds;
                if (doubleClick) {
                    lastClickKey_.clear();
                    lastClickTime_ = -10000.0;
                    if (info.isDirectory) {
                        ToggleRow(row);
                    } else {
                        selected_ = info.path;
                        error_.clear();
                        const Result result = Confirm();
                        if (result != Result::None) {
                            return result;
                        }
                    }
                } else {
                    lastClickKey_ = key;
                    lastClickTime_ = input.time;
                    SelectRow(row);
                }
            }
            break;
        }
        case Press::None:
            break;
        }
    }
    return Result::None;
}

bool FilePicker::CursorIsHand(float x, float y) const {
    if (!open_) {
        return false;
    }
    if (layout_.close.contains(x, y) || layout_.confirm.contains(x, y) ||
        layout_.cancel.contains(x, y)) {
        return true;
    }
    const int row = RowAt(x, y);
    if (row < 0) {
        return false;
    }
    if (rows_[static_cast<size_t>(row)].isDirectory &&
        RowChevronRectAt(row, scroll_).contains(x, y)) {
        return true;
    }
    return true;
}

std::string FilePicker::RowName(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return {};
    }
    return rows_[static_cast<size_t>(index)].name;
}

bool FilePicker::RowIsDirectory(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return false;
    }
    return rows_[static_cast<size_t>(index)].isDirectory;
}

bool FilePicker::RowExpanded(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return false;
    }
    return rows_[static_cast<size_t>(index)].expanded;
}

int FilePicker::RowDepth(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return -1;
    }
    return rows_[static_cast<size_t>(index)].depth;
}

Rect FilePicker::DialogRect() const { return layout_.dialog; }
Rect FilePicker::ConfirmRect() const { return layout_.confirm; }
Rect FilePicker::CancelRect() const { return layout_.cancel; }
Rect FilePicker::PathRect() const { return layout_.pathBar; }

std::string FilePicker::PathText() const {
    std::error_code ec;
    const std::filesystem::path displayDir =
        (!selected_.empty() && std::filesystem::is_regular_file(selected_, ec))
            ? selected_.parent_path()
            : selected_;
    return RelativeDisplayPath(displayDir);
}

void FilePicker::Draw(DrawList& drawList) {
    if (!open_) {
        return;
    }
    Layout();
    ClampScroll();

    drawList.AddRect(bounds_, theme_.editorBg);
    const float radius = S(14.0f);
    drawList.AddRoundedRect(layout_.dialog, radius, theme_.dialogBg);
    drawList.AddRoundedRectOutline(layout_.dialog, radius, std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);

    const int titlePx = Px(16.0f);
    const char* title = mode_ == Mode::Folder ? "选择项目路径" : "选择场景文件";
    drawList.AddText(fonts_, layout_.title.x,
                     BaselineInRect(layout_.title, kFaceBold, titlePx), title, kFaceBold,
                     titlePx, theme_.text);

    const bool closeHover = layout_.close.contains(mouseX_, mouseY_);
    if (closeHover) {
        drawList.AddRoundedRect(layout_.close, S(7.0f), theme_.menuHover);
    }
    icons::Close(drawList, layout_.close.inset(S(8.0f)),
                 closeHover ? theme_.text : theme_.textDim);

    // Path bar: project folder name followed by the relative subfolders.
    drawList.AddRoundedRect(layout_.pathBar, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.pathBar, S(8.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    const std::filesystem::path displayDir =
        (!selected_.empty() && !rows_.empty() && selected_ != root_ &&
         std::filesystem::is_regular_file(selected_))
            ? selected_.parent_path()
            : selected_;
    const std::string displayPath = RelativeDisplayPath(displayDir);
    const int pathPx = Px(13.0f);
    drawList.AddTextEllipsized(fonts_, layout_.pathBar.x + S(12.0f),
                               BaselineInRect(layout_.pathBar, kFaceRegular, pathPx),
                               displayPath, kFaceRegular, pathPx, theme_.text,
                               std::max(0.0f, layout_.pathBar.w - S(24.0f)));

    // Folder tree / scene file list.
    drawList.AddRoundedRect(layout_.list, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.list, S(8.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    drawList.SetScissor(layout_.listContent);
    const float rowHeight = S(kRowHeight);
    const float contentHeight = rowHeight * static_cast<float>(rows_.size());
    const int firstRow =
        std::max(0, static_cast<int>(std::floor(scroll_ / std::max(rowHeight, 1.0f))));
    const int lastRow =
        std::min(static_cast<int>(rows_.size()) - 1,
                 static_cast<int>(std::floor(
                     (scroll_ + layout_.listContent.h) / std::max(rowHeight, 1.0f))));
    const int hoverRow = RowAt(mouseX_, mouseY_);
    const int rowPx = Px(13.0f);
    for (int i = firstRow; i <= lastRow; ++i) {
        const Row& info = rows_[static_cast<size_t>(i)];
        const Rect row = RowRectAt(i, scroll_);
        const bool isSelected = SamePath(info.path, selected_);
        if (isSelected) {
            drawList.AddRoundedRect(row.inset(S(1.0f)), S(6.0f),
                                    WithAlpha(theme_.accent, 45));
        } else if (i == hoverRow && press_ != Press::Dismiss) {
            drawList.AddRoundedRect(row.inset(S(1.0f)), S(6.0f), theme_.menuHover);
        }
        float x = row.x + S(6.0f) + static_cast<float>(info.depth) * S(kIndent);
        if (info.isDirectory) {
            const Rect chevron = RowChevronRectAt(i, scroll_);
            icons::Chevron(drawList, chevron.inset(S(3.0f)), info.expanded,
                           isSelected ? theme_.accent : theme_.textDim);
        }
        x += S(16.0f);
        const float iconSize = S(16.0f);
        const Rect iconBox{x, row.y + (row.h - iconSize) * 0.5f, iconSize, iconSize};
        if (info.isDirectory) {
            icons::Folder(drawList, iconBox, isSelected ? theme_.accent : theme_.textDim);
        } else {
            icons::File(drawList, iconBox, isSelected ? theme_.accent : theme_.textDim);
        }
        const float textX = iconBox.right() + S(8.0f);
        const float textWidth = std::max(0.0f, row.right() - S(12.0f) - textX);
        if (textWidth > 0.0f) {
            drawList.AddTextEllipsized(fonts_, textX,
                                       BaselineInRect(row, kFaceRegular, rowPx), info.name,
                                       kFaceRegular, rowPx,
                                       info.isDirectory ? theme_.text : theme_.textDim,
                                       textWidth);
        }
    }
    if (rows_.empty()) {
        const int emptyPx = Px(13.0f);
        const std::string emptyText = "项目文件夹不存在";
        const float width = fonts_.Measure(emptyText, kFaceRegular, emptyPx);
        const Rect emptyRect{layout_.listContent.x, layout_.listContent.y,
                             layout_.listContent.w, layout_.listContent.h};
        drawList.AddText(fonts_, emptyRect.center().x - width * 0.5f,
                         BaselineInRect(emptyRect, kFaceRegular, emptyPx), emptyText,
                         kFaceRegular, emptyPx, theme_.textFaint);
    }
    drawList.ResetScissor();

    if (contentHeight > layout_.listContent.h + 0.5f) {
        const float trackWidth = S(6.0f);
        const float trackX = layout_.list.right() - S(7.0f) - trackWidth;
        const float trackY = layout_.list.y + S(5.0f);
        const float trackHeight = std::max(0.0f, layout_.list.h - S(10.0f));
        const float maxScroll = std::max(1.0f, contentHeight - layout_.listContent.h);
        const float thumbHeight =
            std::max(S(24.0f),
                     trackHeight * (layout_.listContent.h / std::max(contentHeight, 1.0f)));
        const float travel = std::max(0.0f, trackHeight - thumbHeight);
        const float thumbY = trackY + travel * std::clamp(scroll_ / maxScroll, 0.0f, 1.0f);
        if (trackHeight > 0.0f) {
            drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight},
                                    trackWidth * 0.5f, WithAlpha(theme_.divider, 150));
            drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight},
                                    trackWidth * 0.5f, theme_.textDim);
        }
    }

    if (!error_.empty()) {
        const int errorPx = Px(12.0f);
        drawList.AddTextEllipsized(fonts_, layout_.error.x,
                                   BaselineInRect(layout_.error, kFaceRegular, errorPx),
                                   error_, kFaceRegular, errorPx, theme_.danger,
                                   layout_.error.w);
    }

    const int buttonPx = Px(13.0f);
    const bool cancelHover = layout_.cancel.contains(mouseX_, mouseY_);
    const bool cancelPressed = press_ == Press::Cancel && cancelHover;
    drawList.AddRoundedRect(layout_.cancel, S(8.0f),
                            cancelPressed ? theme_.menuHover
                                          : (cancelHover ? theme_.menuHover : theme_.fieldBg));
    drawList.AddRoundedRectOutline(layout_.cancel, S(8.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    const std::string cancelLabel = "取消";
    const float cancelWidth = fonts_.Measure(cancelLabel, kFaceRegular, buttonPx);
    drawList.AddText(fonts_, layout_.cancel.center().x - cancelWidth * 0.5f,
                     BaselineInRect(layout_.cancel, kFaceRegular, buttonPx), cancelLabel,
                     kFaceRegular, buttonPx, theme_.text);

    const bool confirmHover = layout_.confirm.contains(mouseX_, mouseY_);
    const bool confirmPressed = press_ == Press::Confirm && confirmHover;
    const Color confirmBg = confirmPressed
                                ? theme_.accentPressed
                                : (confirmHover ? theme_.accentHover : theme_.accent);
    drawList.AddRoundedRect(layout_.confirm, S(8.0f), confirmBg);
    const std::string confirmLabel = "确定";
    const float confirmWidth = fonts_.Measure(confirmLabel, kFaceRegular, buttonPx);
    drawList.AddText(fonts_, layout_.confirm.center().x - confirmWidth * 0.5f,
                     BaselineInRect(layout_.confirm, kFaceRegular, buttonPx), confirmLabel,
                     kFaceRegular, buttonPx, theme_.accentText);
}

} // namespace intro
