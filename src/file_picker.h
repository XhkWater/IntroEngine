#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "common.h"
#include "theme.h"
#include "ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

// Self-drawn modal browser in the style of the Add window's folder browser.
// Replaces the native Windows file/folder pickers for both the start page's
// project path and the scene editor's .iscene selection.
class FilePicker {
    struct PickerLayout;

public:
    enum class Mode {
        Folder,
        SceneFile,
    };

    enum class Result {
        None,
        Accepted,
        Cancelled,
    };

    explicit FilePicker(FontAtlas& fonts);

    void SetViewport(const Rect& bounds, float scale);
    void SetTheme(const Theme& theme);

    void Open(Mode mode, const std::filesystem::path& initial);
    void Close();
    bool IsOpen() const { return open_; }

    Result Update(const UiInput& input);
    void Draw(DrawList& drawList);
    bool CursorIsHand(float x, float y) const;

    // Introspection helpers for previews and tests.
    Mode CurrentMode() const { return mode_; }
    const std::filesystem::path& CurrentDirectory() const { return directory_; }
    const std::filesystem::path& SelectedPath() const { return selected_; }
    const std::filesystem::path& ResultPath() const { return resultPath_; }
    const std::string& Error() const { return error_; }
    int RowCount() const { return static_cast<int>(entries_.size()); }
    std::string RowName(int index) const;
    bool RowIsDirectory(int index) const;
    Rect RowRect(int index) const;
    Rect DialogRect() const { return layout_.dialog; }
    Rect ConfirmRect() const { return layout_.confirm; }
    Rect CancelRect() const { return layout_.cancel; }
    Rect UpRect() const { return layout_.up; }
    Rect PathRect() const { return layout_.pathBar; }
    float Scroll() const { return scroll_; }

private:
    struct Entry {
        std::filesystem::path path;
        std::string name;
        bool isDirectory = false;
    };

    struct PickerLayout {
        Rect dialog{};
        Rect title{};
        Rect close{};
        Rect pathBar{};
        Rect up{};
        Rect list{};
        Rect listContent{};
        Rect error{};
        Rect cancel{};
        Rect confirm{};
    };

    enum class Press {
        None,
        Row,
        Up,
        Confirm,
        Cancel,
        Close,
        Dismiss,
    };

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;

    void Layout();
    void Refresh();
    void ClampScroll();
    void Navigate(const std::filesystem::path& directory);
    void GoUp();
    Result Confirm();
    bool IsSceneFile(const std::filesystem::path& path) const;
    int RowAt(float x, float y) const;
    Rect RowRectAt(int index, float scroll) const;

    FontAtlas& fonts_;
    Theme theme_ = MakeTheme(true);
    Rect bounds_{0.0f, 0.0f, 1280.0f, 800.0f};
    float scale_ = 1.0f;

    bool open_ = false;
    Mode mode_ = Mode::Folder;
    std::filesystem::path directory_;
    std::filesystem::path selected_;
    std::filesystem::path resultPath_;
    std::vector<Entry> entries_;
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
