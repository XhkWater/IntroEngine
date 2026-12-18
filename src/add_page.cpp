#include "add_page.h"

#include "draw.h"
#include "font.h"
#include "icons.h"
#include "platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <utility>

namespace intro {
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

constexpr float kTypeCardWidth = 148.0f;
constexpr float kTypeCardHeight = 148.0f;
constexpr float kFolderRowHeight = 28.0f;
constexpr int kTypeCount = 2;

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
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

const char* TypeLabel(int index) { return index == 0 ? "场景" : "脚本"; }

const char* DefaultNameForType(int index) {
    return index == 0 ? "新场景" : "新脚本";
}

bool IsSameOrDescendant(const std::filesystem::path& child,
                        const std::filesystem::path& parent) {
    const std::filesystem::path relative = child.lexically_normal().lexically_relative(
        parent.lexically_normal());
    if (relative.empty()) {
        return false;
    }
    const std::wstring native = relative.native();
    if (native == L".") {
        return true;
    }
    return native.rfind(L"..", 0) != 0;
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
}

void AddPage::ComputeLayout() {
    Layout layout;
    const float padding = S(24.0f);
    const float sidebarWidth =
        std::min(S(204.0f), std::max(S(172.0f), width_ * 0.24f));
    layout.sidebar = {0.0f, 0.0f, sidebarWidth, height_};
    layout.sidebarTitle = {S(22.0f), S(20.0f), sidebarWidth - S(44.0f), S(24.0f)};

    const float cardWidth = std::min(S(kTypeCardWidth), sidebarWidth - S(36.0f));
    const float cardHeight = S(kTypeCardHeight);
    const float cardX = (sidebarWidth - cardWidth) * 0.5f;
    for (int i = 0; i < kTypeCount; ++i) {
        layout.typeCards[i] = {cardX, S(58.0f) + static_cast<float>(i) * (cardHeight + S(16.0f)),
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
        rows_.push_back({key, entry.name, expanded, depth, false});
        if (expanded) {
            AppendRows(entry.path, depth + 1);
        }
    }
}

void AddPage::RebuildRows() {
    rows_.clear();
    if (!rootValid_) {
        scroll_ = 0.0f;
        return;
    }
    const bool rootExpanded = expanded_.count(root_.wstring()) > 0;
    rows_.push_back({root_.wstring(), rootName_, rootExpanded, 0, true});
    if (rootExpanded) {
        AppendRows(root_, 1);
    }
    ClampScroll();
}

std::filesystem::path AddPage::RowPath(const FolderRow& row) const {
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
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return false;
    }
    return RowPath(rows_[index]).lexically_normal() == selectedPath_.lexically_normal();
}

bool AddPage::FolderRowExpanded(int index) const {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return false;
    }
    return rows_[index].expanded;
}

void AddPage::SelectRow(int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return;
    }
    selectedPath_ = RowPath(rows_[index]);
}

void AddPage::ToggleRow(int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size())) {
        return;
    }
    const std::filesystem::path path = RowPath(rows_[index]);
    const std::wstring key = rows_[index].key;
    if (expanded_.count(key) > 0) {
        expanded_.erase(key);
        if (IsSameOrDescendant(selectedPath_, path) &&
            selectedPath_.lexically_normal() != path.lexically_normal()) {
            // Keep the selection visible when its ancestor folder is collapsed.
            selectedPath_ = path;
        }
    } else {
        expanded_.insert(key);
        EnsureDirectoryLoaded(path);
    }
    lastClickKey_.clear();
    lastClickTime_ = -10000.0;
    RebuildRows();
}

void AddPage::SelectType(int index) {
    if (index < 0 || index >= kTypeCount || selectedType_ == index) {
        return;
    }
    const std::string previousDefault = DefaultNameForType(selectedType_);
    selectedType_ = index;
    if (name_.text.empty() || name_.text == previousDefault) {
        name_.text = DefaultNameForType(selectedType_);
        name_.SelectAll();
        name_.blinkStart = time_;
        nameScrollX_ = 0.0f;
    }
}

std::string AddPage::RelativeDisplayPath() const {
    if (!rootValid_) {
        return {};
    }
    if (selectedPath_.lexically_normal() == root_.lexically_normal()) {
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
        out += " / ";
        out += platform::PathToUtf8(part);
    }
    return out;
}

size_t AddPage::CaretFromMouse(float mouseX) const {
    const int px = Px(14.0f);
    const float padX = S(10.0f);
    const float local = mouseX - (layout_.nameField.x + padX) + nameScrollX_;
    if (local <= 0.0f) {
        return 0;
    }
    size_t index = 0;
    size_t best = 0;
    float bestDistance = local;
    while (index < name_.text.size()) {
        const size_t next = Utf8NextIndex(name_.text, index);
        const float width = fonts_.MeasurePrefix(name_.text, next, kFaceRegular, px);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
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

void AddPage::HandleInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (onCancel) {
            onCancel();
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        if (onConfirm) {
            onConfirm();
        }
        return;
    }

    if (nameFocused_) {
        const TextEditLimits limits{0, 120, false};
        bool edited = TextEditHandleKeys(name_, input, limits);
        edited = TextEditHandleChars(name_, input, limits) || edited;
        if (edited) {
            name_.blinkStart = time_;
            UpdateNameScroll();
        }
    }

    if (std::fabs(input.scrollY) > 0.0001f &&
        layout_.explorer.contains(input.mouseX, input.mouseY) && MaxScroll() > 0.0f) {
        scroll_ -= input.scrollY * S(48.0f);
        ClampScroll();
    }

    if (input.mousePressed) {
        press_ = PressState{};
        if (layout_.confirmButton.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Confirm;
        } else if (layout_.cancelButton.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Cancel;
        } else if (layout_.typeCards[0].contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::TypeCard;
            press_.index = 0;
        } else if (layout_.typeCards[1].contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::TypeCard;
            press_.index = 1;
        } else if (layout_.nameField.contains(input.mouseX, input.mouseY)) {
            nameFocused_ = true;
            name_.SetCaret(CaretFromMouse(input.mouseX));
            name_.blinkStart = time_;
            UpdateNameScroll();
        } else {
            const int row = RowAt(input.mouseX, input.mouseY);
            if (row >= 0) {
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
                if (!layout_.explorer.contains(input.mouseX, input.mouseY)) {
                    // Clicking empty window chrome drops focus from the name field.
                }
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
    if (pressed.kind == PressKind::None) {
        return;
    }
    if (pressed.kind == PressKind::Confirm) {
        if (layout_.confirmButton.contains(input.mouseX, input.mouseY) && onConfirm) {
            onConfirm();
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
    if (row < 0) {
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
    if (layout_.nameField.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::IBeam;
        return;
    }
    if (layout_.confirmButton.contains(mouseX_, mouseY_) ||
        layout_.cancelButton.contains(mouseX_, mouseY_) ||
        layout_.typeCards[0].contains(mouseX_, mouseY_) ||
        layout_.typeCards[1].contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::Hand;
        return;
    }
    const int row = RowAt(mouseX_, mouseY_);
    if (row >= 0) {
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
        const bool hovered = card.contains(mouseX_, mouseY_);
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
        } else {
            icons::Code(drawList, iconBox, iconColor);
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

    drawList.AddRoundedRect(layout_.pathBar, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.pathBar, S(8.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    {
        const float iconSize = S(16.0f);
        const Rect iconBox{layout_.pathBar.x + S(10.0f),
                           layout_.pathBar.y + (layout_.pathBar.h - iconSize) * 0.5f,
                           iconSize, iconSize};
        icons::Folder(drawList, iconBox, rootValid_ ? theme_.accent : theme_.textFaint);
        const int pathPx = Px(13.0f);
        const float textX = iconBox.right() + S(8.0f);
        const float maxWidth = std::max(0.0f, layout_.pathBar.right() - S(10.0f) - textX);
        const std::string pathText =
            rootValid_ ? RelativeDisplayPath() : std::string("未找到项目目录");
        drawList.AddTextEllipsized(
            fonts_, textX, BaselineInRect(layout_.pathBar, kFaceRegular, pathPx), pathText,
            kFaceRegular, pathPx, rootValid_ ? theme_.text : theme_.textFaint, maxWidth);
    }

    drawList.AddRoundedRect(layout_.explorer, S(10.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.explorer, S(10.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    const Rect explorerInner{layout_.explorer.x + S(2.0f), layout_.explorer.y + S(2.0f),
                             std::max(0.0f, layout_.explorer.w - S(4.0f)),
                             std::max(0.0f, layout_.explorer.h - S(4.0f))};
    drawList.SetScissor(explorerInner);
    if (rows_.empty()) {
        const int emptyPx = Px(13.0f);
        const std::string emptyText =
            rootValid_ ? "没有可用的文件夹" : "项目目录不存在";
        const float emptyWidth = fonts_.Measure(emptyText, kFaceRegular, emptyPx);
        drawList.AddText(fonts_, layout_.explorer.center().x - emptyWidth * 0.5f,
                         BaselineInRect(layout_.explorer, kFaceRegular, emptyPx),
                         emptyText, kFaceRegular, emptyPx, theme_.textFaint);
    } else {
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const Rect row = FolderRowRect(i);
            if (row.bottom() < layout_.explorer.y || row.y > layout_.explorer.bottom()) {
                continue;
            }
            const bool selected = FolderRowSelected(i);
            const bool hovered = layout_.explorer.contains(mouseX_, mouseY_) &&
                                 row.contains(mouseX_, mouseY_);
            if (selected) {
                drawList.AddRoundedRect(row, S(7.0f), theme_.navSelectedBg);
                drawList.AddRect({row.x, row.y + S(5.0f), S(2.0f), row.h - S(10.0f)},
                                 theme_.accent);
            } else if (hovered) {
                drawList.AddRoundedRect(row, S(7.0f), theme_.menuHover);
            }
            const Rect chevron = FolderRowChevronRect(i);
            icons::Chevron(drawList, chevron.inset(S(3.0f)), rows_[i].expanded,
                           selected ? theme_.accent : theme_.textDim);
            const float indent =
                row.x + S(6.0f) + static_cast<float>(rows_[i].depth) * S(16.0f);
            const float iconSize = S(16.0f);
            const Rect folderIcon{indent + S(20.0f), row.y + (row.h - iconSize) * 0.5f,
                                  iconSize, iconSize};
            icons::Folder(drawList, folderIcon,
                          selected ? theme_.navSelectedIcon : theme_.textDim);
            const int rowPx = Px(13.0f);
            const float textX = folderIcon.right() + S(7.0f);
            const float maxTextWidth = std::max(0.0f, row.right() - S(6.0f) - textX);
            drawList.AddTextEllipsized(
                fonts_, textX, BaselineInRect(row, kFaceRegular, rowPx), rows_[i].name,
                kFaceRegular, rowPx, selected ? theme_.navSelectedText : theme_.text,
                maxTextWidth);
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
        const float thumbY =
            layout_.explorer.y + pad + (scroll_ / maxScroll) * travel;
        const Rect thumb{layout_.explorer.right() - S(11.0f), thumbY, S(4.0f), thumbHeight};
        drawList.AddRoundedRect(thumb, S(2.0f), theme_.scrollThumb);
    }

    const int fieldLabelPx = Px(13.0f);
    drawList.AddText(fonts_, layout_.nameLabel.x,
                     BaselineInRect(layout_.nameLabel, kFaceRegular, fieldLabelPx), "名称",
                     kFaceRegular, fieldLabelPx, theme_.textDim);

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
        const bool hovered = rect.contains(mouseX_, mouseY_);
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
}

} // namespace intro
