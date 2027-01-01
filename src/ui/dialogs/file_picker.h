#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/common.h"
#include "render/theme.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

// Self-drawn browser page in the style of the Add window's folder tree.
// Hosted by FilePickerWindow (an independent, draggable native window). It
// replaces the native Windows file/folder pickers for the start page's
// project path, the scene editor's .iscene selection and the material
// blueprint's .imaterial selection.
class FilePicker {
    struct PickerLayout;

public:
    enum class Mode {
        Folder,
        ProjectFolder,
        SceneFile,
        TextureFile,
        ImageFile,
        MaterialFile,
        FontFile,
    };

    enum class Result {
        None,
        Accepted,
        Cancelled,
    };

    explicit FilePicker(FontAtlas& fonts);

    void SetViewport(const Rect& bounds, float scale);
    void SetTheme(const Theme& theme);

    void Open(Mode mode, const std::filesystem::path& root,
              const std::filesystem::path& initial = {});
    void Close();
    bool IsOpen() const { return open_; }

    Result Update(const UiInput& input);
    // Handles files/folders dropped from Windows Explorer or the desktop.
    // Accepted files complete the dialog immediately; a dropped project
    // folder expands in the tree and becomes the current selection.
    Result AcceptDroppedPaths(const std::vector<std::filesystem::path>& paths);
    void Draw(DrawList& drawList);
    bool CursorIsHand(float x, float y) const;

    // Introspection helpers for previews and tests.
    Mode CurrentMode() const { return mode_; }
    const std::filesystem::path& Root() const { return root_; }
    const std::filesystem::path& SelectedPath() const { return selected_; }
    const std::filesystem::path& ResultPath() const { return resultPath_; }
    const std::string& Error() const { return error_; }
    int RowCount() const { return static_cast<int>(rows_.size()); }
    std::string RowName(int index) const;
    bool RowIsDirectory(int index) const;
    bool RowExpanded(int index) const;
    int RowDepth(int index) const;
    Rect RowRect(int index) const;
    Rect RowChevronRect(int index) const;
    Rect DialogRect() const;
    Rect ConfirmRect() const;
    Rect CancelRect() const;
    Rect PathRect() const;
    std::string PathText() const;
    float Scroll() const { return scroll_; }

private:
    struct Entry {
        std::filesystem::path path;
        std::string name;
        bool isDirectory = false;
    };

    struct Row {
        std::wstring key;
        std::filesystem::path path;
        std::string name;
        bool isDirectory = false;
        bool expanded = false;
        int depth = 0;
        bool root = false;
    };

    struct PickerLayout {
        Rect dialog{};
        Rect pathBar{};
        Rect list{};
        Rect listContent{};
        Rect error{};
        Rect cancel{};
        Rect confirm{};
    };

    enum class Press {
        None,
        Row,
        Chevron,
        Confirm,
        Cancel,
        Dismiss,
    };

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;

    void Layout();
    void EnsureDirectoryLoaded(const std::filesystem::path& directory);
    void AppendRows(const std::filesystem::path& directory, int depth);
    void RebuildRows();
    void ClampScroll();
    void ToggleRow(int index);
    void SelectRow(int index);
    void ExpandPath(const std::filesystem::path& path);
    std::string RelativeDisplayPath(const std::filesystem::path& directory) const;
    Result Confirm();
    bool IsSceneFile(const std::filesystem::path& path) const;
    bool IsTextureFile(const std::filesystem::path& path) const;
    bool IsMaterialFile(const std::filesystem::path& path) const;
    bool IsFontFile(const std::filesystem::path& path) const;
    bool IsInsideRoot(const std::filesystem::path& path) const;
    int RowAt(float x, float y) const;
    Rect RowRectAt(int index, float scroll) const;
    Rect RowChevronRectAt(int index, float scroll) const;

    FontAtlas& fonts_;
    Theme theme_ = MakeTheme(true);
    Rect bounds_{0.0f, 0.0f, 1280.0f, 800.0f};
    float scale_ = 1.0f;

    bool open_ = false;
    Mode mode_ = Mode::Folder;
    std::filesystem::path root_;
    std::string rootName_;
    std::map<std::wstring, std::vector<Entry>> cache_;
    std::set<std::wstring> expanded_;
    std::vector<Row> rows_;
    std::filesystem::path selected_;
    std::filesystem::path resultPath_;
    std::string error_;
    float scroll_ = 0.0f;

    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;
    Press press_ = Press::None;
    int pressedRow_ = -1;
    std::string lastClickKey_;
    double lastClickTime_ = -10000.0;

    PickerLayout layout_;
};

} // namespace intro
