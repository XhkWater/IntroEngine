#include "ui/dialogs/file_picker.h"

#include "render/draw.h"
#include "render/font.h"
#include "render/icons.h"
#include "core/i18n.h"
#include "core/platform.h"
#include "plugin/plugin_manager.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>

#include <nlohmann/json.hpp>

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

bool FilePicker::IsTextureFile(const std::filesystem::path& path) const {
    const std::string extension = LowerAscii(platform::PathToUtf8(path.extension()));
    return extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
           extension == ".bmp" || extension == ".gif" || extension == ".tif" ||
            extension == ".tiff";
}

bool FilePicker::IsMaterialFile(const std::filesystem::path& path) const {
    return LowerAscii(platform::PathToUtf8(path.extension())) == ".imaterial";
}

bool FilePicker::IsFontFile(const std::filesystem::path& path) const {
    const std::string extension = LowerAscii(platform::PathToUtf8(path.extension()));
    return extension == ".ttf" || extension == ".ttc";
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
            } else if ((mode_ == Mode::TextureFile || mode_ == Mode::ImageFile) &&
                       IsTextureFile(initialPath)) {
                selected_ = initialPath;
            } else if (mode_ == Mode::MaterialFile && IsMaterialFile(initialPath)) {
                selected_ = initialPath;
            } else if (mode_ == Mode::FontFile && IsFontFile(initialPath)) {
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
                const bool allowed =
                    mode_ == Mode::Folder ||
                    (mode_ == Mode::SceneFile && IsSceneFile(item.path())) ||
                    ((mode_ == Mode::TextureFile || mode_ == Mode::ImageFile) &&
                     IsTextureFile(item.path())) ||
                    (mode_ == Mode::MaterialFile && IsMaterialFile(item.path())) ||
                    (mode_ == Mode::FontFile && IsFontFile(item.path()));
                if (!allowed || !item.is_regular_file(entryEc)) {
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
    // The picker fills the whole native window directly; there is no inner
    // dialog card/panel layered on top of the window.
    layout_.dialog = bounds_;
    const float pad = S(20.0f);
    const float innerX = bounds_.x + pad;
    const float innerRight = bounds_.right() - pad;

    const float pathTop = bounds_.y + pad;
    const float pathHeight = S(36.0f);
    layout_.pathBar = {innerX, pathTop, innerRight - innerX, pathHeight};

    const float buttonHeight = S(36.0f);
    const float buttonY = bounds_.bottom() - S(20.0f) - buttonHeight;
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
    {
        const char* modeName = "Folder";
        switch (mode_) {
        case Mode::Folder: modeName = "Folder"; break;
        case Mode::ProjectFolder: modeName = "ProjectFolder"; break;
        case Mode::SceneFile: modeName = "SceneFile"; break;
        case Mode::TextureFile: modeName = "TextureFile"; break;
        case Mode::ImageFile: modeName = "ImageFile"; break;
        case Mode::MaterialFile: modeName = "MaterialFile"; break;
        case Mode::FontFile: modeName = "FontFile"; break;
        }
        nlohmann::json payload;
        payload["mode"] = modeName;
        payload["root"] = platform::PathToUtf8(root_);
        payload["path"] = platform::PathToUtf8(selected_);
        const std::string hooked =
            Plugins().RunHostHook("file_picker.before_accept", payload.dump());
        try {
            const nlohmann::json result = nlohmann::json::parse(hooked);
            if (result.is_object()) {
                if (result.value("cancel", false)) return Result::None;
                if (result.contains("path") && result["path"].is_string()) {
                    selected_ = platform::Utf8ToWide(result["path"].get<std::string>());
                }
            }
        } catch (...) {
        }
    }
    std::error_code ec;
    if (mode_ == Mode::Folder || mode_ == Mode::ProjectFolder) {
        if (selected_.empty() || !std::filesystem::is_directory(selected_, ec)) {
            error_ = "请选择文件夹";
            return Result::None;
        }
        if (mode_ == Mode::ProjectFolder &&
            !std::filesystem::is_regular_file(selected_ / L"project.intro", ec)) {
            error_ = "请选择包含 project.intro 的项目文件夹";
            return Result::None;
        }
        resultPath_ = selected_.lexically_normal();
        Close();
        return Result::Accepted;
    }

    if (mode_ == Mode::TextureFile) {
        if (selected_.empty()) {
            error_ = "请选择贴图文件";
            return Result::None;
        }
        if (!IsTextureFile(selected_) || !std::filesystem::is_regular_file(selected_, ec)) {
            error_ = "请选择 PNG / JPG / BMP / GIF / TIFF 图片";
            return Result::None;
        }
    } else if (mode_ == Mode::ImageFile) {
        if (selected_.empty()) {
            error_ = "请选择图片文件";
            return Result::None;
        }
        if (!IsTextureFile(selected_) || !std::filesystem::is_regular_file(selected_, ec)) {
            error_ = "请选择 PNG / JPG / BMP / GIF / TIFF 图片";
            return Result::None;
        }
    } else if (mode_ == Mode::MaterialFile) {
        if (selected_.empty()) {
            error_ = "请选择材质文件";
            return Result::None;
        }
        if (!IsMaterialFile(selected_) || !std::filesystem::is_regular_file(selected_, ec)) {
            error_ = "请选择 .imaterial 文件";
            return Result::None;
        }
    } else if (mode_ == Mode::FontFile) {
        if (selected_.empty()) {
            error_ = "请选择字体文件";
            return Result::None;
        }
        if (!IsFontFile(selected_) || !std::filesystem::is_regular_file(selected_, ec)) {
            error_ = "请选择 TTF / TTC 字体文件";
            return Result::None;
        }
    } else {
        if (selected_.empty()) {
            error_ = "请选择场景文件";
            return Result::None;
        }
        if (!IsSceneFile(selected_) || !std::filesystem::is_regular_file(selected_, ec)) {
            error_ = "请选择 .iscene 文件";
            return Result::None;
        }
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

FilePicker::Result FilePicker::AcceptDroppedPaths(
    const std::vector<std::filesystem::path>& paths) {
    if (!open_) {
        return Result::None;
    }
    error_.clear();
    std::error_code ec;
    for (const std::filesystem::path& raw : paths) {
        if (raw.empty()) {
            continue;
        }
        std::filesystem::path path = std::filesystem::absolute(raw, ec);
        if (ec) {
            ec.clear();
            path = raw;
        }
        path = path.lexically_normal();
        ec.clear();
        if (std::filesystem::is_directory(path, ec)) {
            if (mode_ == Mode::Folder || mode_ == Mode::ProjectFolder) {
                if (mode_ == Mode::ProjectFolder &&
                    !std::filesystem::is_regular_file(path / L"project.intro", ec)) {
                    error_ = "请拖入包含 project.intro 的项目文件夹";
                    continue;
                }
                selected_ = path;
                resultPath_ = path;
                Close();
                return Result::Accepted;
            }
            if (!IsInsideRoot(path)) {
                error_ = "请拖入项目文件夹内的文件；项目外文件夹无法在这里展开";
                continue;
            }
            ExpandPath(path);
            selected_ = path;
            error_.clear();
            RebuildRows();
            Layout();
            ClampScroll();
            continue;
        }
        if (!std::filesystem::is_regular_file(path, ec)) {
            error_ = "拖入的文件不存在或无法读取";
            continue;
        }
        bool allowed = false;
        switch (mode_) {
        case Mode::SceneFile:
            allowed = IsSceneFile(path);
            break;
        case Mode::MaterialFile:
            allowed = IsMaterialFile(path);
            break;
        case Mode::TextureFile:
        case Mode::ImageFile:
            allowed = IsTextureFile(path);
            break;
        case Mode::FontFile:
            allowed = IsFontFile(path);
            break;
        case Mode::Folder:
        default:
            break;
        }
        if (!allowed) {
            switch (mode_) {
            case Mode::SceneFile:
                error_ = "请拖入 .iscene 场景文件";
                break;
            case Mode::MaterialFile:
                error_ = "请拖入 .imaterial 材质文件";
                break;
            case Mode::TextureFile:
            case Mode::ImageFile:
                error_ = "请拖入 PNG / JPG / BMP / GIF / TIFF 图片";
                break;
            case Mode::FontFile:
                error_ = "请拖入 TTF / TTC 字体文件";
                break;
            case Mode::Folder:
            default:
                error_ = "请拖入文件夹";
                break;
            }
            continue;
        }
        // Files dropped from the desktop are accepted in place, including
        // images outside the project root (the material stores an absolute
        // path for those). A file inside the project also expands its folder
        // so the list shows where it came from.
        selected_ = path;
        error_.clear();
        if (IsInsideRoot(path)) {
            ExpandPath(path.parent_path());
            RebuildRows();
            Layout();
            ClampScroll();
        }
        resultPath_ = path;
        Close();
        return Result::Accepted;
    }
    return Result::None;
}

bool FilePicker::CursorIsHand(float x, float y) const {
    if (!open_) {
        return false;
    }
    if (layout_.confirm.contains(x, y) || layout_.cancel.contains(x, y)) {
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
    return RelativeDisplayPath(selected_);
}

void FilePicker::Draw(DrawList& drawList) {
    if (!open_) {
        return;
    }
    Layout();
    ClampScroll();

    drawList.AddRect(bounds_, theme_.editorBg);

    // Path bar: project folder name followed by the relative subfolders.
    drawList.AddRoundedRect(layout_.pathBar, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.pathBar, S(8.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    // Include the selected file name in the path field, not just its folder.
    const std::string displayPath = RelativeDisplayPath(selected_);
    const int pathPx = Px(13.0f);
    {
        RawTextScope rawText;
        drawList.AddTextEllipsized(fonts_, layout_.pathBar.x + S(12.0f),
                                   BaselineInRect(layout_.pathBar, kFaceRegular, pathPx),
                                   displayPath, kFaceRegular, pathPx, theme_.text,
                                   std::max(0.0f, layout_.pathBar.w - S(24.0f)));
    }

    // Folder tree / scene or material file list.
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
            RawTextScope rawText;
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
