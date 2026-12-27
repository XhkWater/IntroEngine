#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/common.h"
#include "ui/text_edit.h"
#include "render/theme.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

// Context menu actions of the add window's compact folder browser. The set
// mirrors the file explorer's file operations (without editing the root).
enum class AddExplorerAction : int {
    NewFile = 0,
    NewFolder = 1,
    Copy = 2,
    Cut = 3,
    Paste = 4,
    Rename = 5,
    Delete = 6,
    Refresh = 7,
    Count = 8,
};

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
    // Called after a scene file has been created on disk.
    std::function<void(const std::filesystem::path&)> onSceneCreated;
    // Called after a valid .imaterial blueprint has been created on disk.
    std::function<void(const std::filesystem::path&)> onMaterialCreated;
    // Called after a script template .cpp file has been created on disk.
    std::function<void(const std::filesystem::path&)> onScriptCreated;

    // Test/preview hook: replace the Windows Recycle Bin move.
    void SetRecycleBinHandlerForPreview(
        std::function<bool(const std::filesystem::path&)> handler) {
        recycleBinHandler_ = std::move(handler);
    }

    // Introspection helpers for previews and tests.
    int SelectedType() const { return selectedType_; }
    const std::filesystem::path& SelectedPath() const { return selectedPath_; }
    const std::filesystem::path& ProjectRoot() const { return root_; }
    const std::string& FileName() const { return name_.text; }
    Rect TypeCardRect(int index) const;
    Rect NameFieldRect() const { return layout_.nameField; }
    Rect PathFieldRect() const { return layout_.pathBar; }
    Rect ConfirmButtonRect() const { return layout_.confirmButton; }
    Rect CancelButtonRect() const { return layout_.cancelButton; }
    int FolderRowCount() const { return static_cast<int>(rows_.size()); }
    std::string FolderRowName(int index) const;
    Rect FolderRowRect(int index) const;
    Rect FolderRowChevronRect(int index) const;
    bool FolderRowSelected(int index) const;
    bool FolderRowExpanded(int index) const;
    bool NameFieldFocused() const { return nameFocused_; }
    bool PathFieldFocused() const { return pathFocused_; }
    const std::string& PathError() const { return pathError_; }
    const std::string& NameError() const { return nameError_; }
    const std::string& PathFieldTextForPreview() const { return pathEdit_.text; }
    bool ContextMenuOpen() const { return menu_.open; }
    Rect ContextMenuItemRect(AddExplorerAction action) const;
    bool ContextMenuItemEnabled(AddExplorerAction action) const;
    bool InlineEditActive() const { return inlineEdit_.kind != InlineEditKind::None; }
    std::string InlineEditText() const { return inlineEdit_.text; }
    Rect InlineEditRect() const;
    int ExplorerClipboardCount() const { return static_cast<int>(clipboardPaths_.size()); }
    bool ExplorerClipboardCut() const { return clipboardCut_; }

private:
    enum class PressKind {
        None,
        TypeCard,
        Row,
        Chevron,
        Confirm,
        Cancel,
        PathField,
        MenuItem,
    };

    enum class InlineEditKind {
        None,
        NewFile,
        NewFolder,
        Rename,
    };

    struct FolderEntry {
        std::filesystem::path path;
        std::string name;
    };

    struct FolderRow {
        std::wstring key;
        std::string name;
        bool isDirectory = true;
        bool expanded = false;
        int depth = 0;
        bool root = false;
        bool pendingCreate = false;
    };

    struct InlineEditState : TextEditState {
        InlineEditKind kind = InlineEditKind::None;
        std::filesystem::path targetPath; // New*: target folder. Rename: old path.
        std::string error;
        bool mouseSelecting = false;
    };

    struct MenuState {
        bool open = false;
        Rect rect{};
        Rect items[static_cast<int>(AddExplorerAction::Count)]{};
        bool enabled[static_cast<int>(AddExplorerAction::Count)]{};
        float anchorX = 0.0f;
        float anchorY = 0.0f;
        int pressedItem = -1;
        bool dismissPressed = false;
    };

    struct Layout {
        Rect sidebar;
        Rect sidebarTitle;
        Rect typeCards[3];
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
    void AppendPendingInlineRow();
    std::filesystem::path RowPath(const FolderRow& row) const;
    int FindRow(const std::wstring& key) const;
    int RowAt(float x, float y) const;
    int InlineEditRowIndex() const;
    Rect InlineEditFieldRect(int rowIndex) const;
    void ToggleRow(int index);
    void SelectRow(int index);
    void SelectFolderPath(const std::filesystem::path& path);
    void SelectType(int index);
    std::string RelativeDisplayPath() const;
    bool TryResolveTypedPath(const std::string& text, std::filesystem::path& out) const;
    void CommitPathEdit(bool keepOnError);
    void CancelPathEdit();
    void ConfirmAdd();
    size_t CaretFromMouse(float mouseX, const TextEditState& state, const Rect& field,
                          float scrollX, int pixelSize) const;
    void UpdatePathScroll();
    void UpdateNameScroll();
    float MaxScroll() const;
    void ClampScroll();
    void EnsureRowVisible(int rowIndex);
    void RefreshTree(const std::filesystem::path& keepSelected, bool preserveExpanded);

    // Inline name editing for new file/folder and rename.
    void ClearInlineEdit();
    void CancelInlineEdit();
    void ConfirmInlineEdit(bool blur);
    bool StartInlineNew(InlineEditKind kind);
    bool StartInlineRename();
    void UpdateInlineEditInput(const UiInput& input);

    // File operations shared with the explorer.
    void OpenContextMenu(float x, float y);
    void DismissContextMenu();
    void LayoutContextMenu();
    void UpdateContextMenuInput(const UiInput& input);
    void ExecuteContextAction(AddExplorerAction action);
    bool CanExecuteContextAction(AddExplorerAction action) const;
    void CopyOrCutSelection(bool cut);
    void PasteClipboard();
    void DeleteSelectedFolder();
    bool CanPastePathInto(const std::filesystem::path& source,
                          const std::filesystem::path& targetDirectory) const;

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
    std::string nameError_;

    bool pathFocused_ = false;
    TextEditState pathEdit_;
    float pathScrollX_ = 0.0f;
    std::string pathError_;

    std::vector<std::filesystem::path> clipboardPaths_;
    bool clipboardCut_ = false;
    std::function<bool(const std::filesystem::path&)> recycleBinHandler_;

    InlineEditState inlineEdit_;
    MenuState menu_;

    PressState press_;
    CursorType cursor_ = CursorType::Arrow;
    Layout layout_;
};

} // namespace intro
