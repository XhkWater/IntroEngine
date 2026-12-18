#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "common.h"
#include "text_edit.h"
#include "theme.h"
#include "ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

// Content of the File -> Add window: choose a resource type on the left and
// pick a target folder + name on the right with a compact folder-only browser.
class AddPage {
public:
    explicit AddPage(FontAtlas& fonts, std::filesystem::path projectRoot = {});

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    void SetProjectRoot(const std::filesystem::path& root);
    void PreloadFonts();

    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);

    std::function<void()> onConfirm;
    std::function<void()> onCancel;

    // Introspection helpers for previews and tests.
    int SelectedType() const { return selectedType_; }
    const std::filesystem::path& SelectedPath() const { return selectedPath_; }
    const std::filesystem::path& ProjectRoot() const { return root_; }
    const std::string& FileName() const { return name_.text; }
    Rect TypeCardRect(int index) const;
    Rect NameFieldRect() const { return layout_.nameField; }
    Rect ConfirmButtonRect() const { return layout_.confirmButton; }
    Rect CancelButtonRect() const { return layout_.cancelButton; }
    int FolderRowCount() const { return static_cast<int>(rows_.size()); }
    std::string FolderRowName(int index) const;
    Rect FolderRowRect(int index) const;
    Rect FolderRowChevronRect(int index) const;
    bool FolderRowSelected(int index) const;
    bool FolderRowExpanded(int index) const;
    bool NameFieldFocused() const { return nameFocused_; }

private:
    enum class PressKind {
        None,
        TypeCard,
        Row,
        Chevron,
        Confirm,
        Cancel,
    };

    struct FolderEntry {
        std::filesystem::path path;
        std::string name;
    };

    struct FolderRow {
        std::wstring key;
        std::string name;
        bool expanded = false;
        int depth = 0;
        bool root = false;
    };

    struct Layout {
        Rect sidebar;
        Rect sidebarTitle;
        Rect typeCards[2];
        Rect locationLabel;
        Rect pathBar;
        Rect explorer;
        Rect nameLabel;
        Rect nameField;
        Rect cancelButton;
        Rect confirmButton;
    };

    struct PressState {
        PressKind kind = PressKind::None;
        int index = -1;
        std::wstring rowKey;
    };

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;

    void ComputeLayout();
    void RebuildRows();
    void EnsureDirectoryLoaded(const std::filesystem::path& directory);
    void AppendRows(const std::filesystem::path& directory, int depth);
    std::filesystem::path RowPath(const FolderRow& row) const;
    int FindRow(const std::wstring& key) const;
    int RowAt(float x, float y) const;
    void ToggleRow(int index);
    void SelectRow(int index);
    void SelectType(int index);
    std::string RelativeDisplayPath() const;
    size_t CaretFromMouse(float mouseX) const;
    void UpdateNameScroll();
    float MaxScroll() const;
    void ClampScroll();

    void HandleInput(const UiInput& input);
    void CompletePress(const PressState& pressed, const UiInput& input);
    void UpdateCursor();

    FontAtlas& fonts_;
    Theme theme_ = MakeTheme(true);
    float width_ = 860.0f;
    float height_ = 560.0f;
    float scale_ = 1.0f;
    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;
    double time_ = 0.0;

    std::filesystem::path projectRoot_;
    std::filesystem::path root_;
    std::filesystem::path selectedPath_;
    std::string rootName_;
    bool rootValid_ = false;
    std::map<std::wstring, std::vector<FolderEntry>> cache_;
    std::set<std::wstring> expanded_;
    std::vector<FolderRow> rows_;
    float scroll_ = 0.0f;
    std::wstring lastClickKey_;
    double lastClickTime_ = -10000.0;

    int selectedType_ = 0;
    bool nameFocused_ = true;
    TextEditState name_;
    float nameScrollX_ = 0.0f;

    PressState press_;
    CursorType cursor_ = CursorType::Arrow;
    Layout layout_;
};

} // namespace intro
