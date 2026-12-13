#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "common.h"
#include "project_store.h"
#include "theme.h"

namespace intro {

class DrawList;
class FontAtlas;

enum class Section {
    Projects = 0,
    Account = 1,
    Help = 2,
    Settings = 3,
};

enum class CursorType {
    Arrow,
    Hand,
    IBeam,
    ResizeHorizontal,
};

struct UiInput {
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    bool mouseDown = false;
    bool mousePressed = false;
    bool mouseReleased = false;
    float scrollY = 0.0f;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    std::vector<int> keys;
    std::vector<uint32_t> chars;
    double time = 0.0;
};

class StartPage {
public:
    StartPage(ProjectStore& store, FontAtlas& fonts);

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);
    void PreloadFonts();

    void SetSection(Section section);
    Section CurrentSection() const { return section_; }

    void OpenNewProjectDialog();
    void CloseNewProjectDialog();
    bool DialogOpen() const { return dialogOpen_; }

    void SetGearMenuOpen(bool open);
    void SetSearch(const std::string& text);
    void ShowToast(const std::string& message);

    bool RowMenuOpen() const { return rowMenuOpen_; }
    bool DeleteDialogOpen() const { return deleteDialogOpen_; }
    void OpenProjectMenuForPreview(const std::string& projectId);
    void OpenDeleteDialogForPreview(const std::string& projectId);
    void ResetTransientUiForPreview();
    Rect DialogCreateButtonForPreview() const { return layout_.createButton; }

    std::function<void(const Project&)> onOpenProject;
    std::function<bool(const std::string&, const std::filesystem::path&, std::string&)>
        onCreateProject;
    std::function<bool(const std::filesystem::path&, std::filesystem::path&)> onBrowseFolder;
    std::function<void()> onOpenStorage;
    std::function<void(const Project&)> onRevealProject;

private:
    enum class Focus {
        None,
        Search,
        Name,
        Path,
    };

    enum class ClickTarget {
        None,
        Nav,
        NewProject,
        HeaderTime,
        HeaderGear,
        RowStar,
        RowName,
        RowMore,
        GearMenuItem,
        RowMenuItem,
        DialogClose,
        DialogBrowse,
        DialogCancel,
        DialogCreate,
        DeleteCancel,
        DeleteConfirm,
        PopupDismiss,
    };

    struct PressState {
        ClickTarget target = ClickTarget::None;
        int index = -1;
        std::string projectId;
    };

    struct TextField {
        std::string text;
        size_t caret = 0;
        float scrollX = 0.0f;
        double blinkStart = 0.0;
    };

    struct RowLayout {
        Rect row;
        Rect star;
        Rect name;
        Rect time;
        Rect more;
    };

    struct Layout {
        float scale = 1.0f;
        float width = 0.0f;
        float height = 0.0f;

        Rect nav;
        Rect navResizeHandle;
        Rect intro;
        Rect navItems[4];

        Rect content;
        Rect titleRow;
        Rect title;
        Rect search;
        Rect searchInner;
        Rect newButton;
        Rect header;
        Rect headerStar;
        Rect headerName;
        Rect headerTime;
        Rect headerTimeChevron;
        Rect headerGear;
        Rect listViewport;
        float rowHeight = 0.0f;
        float maxScroll = 0.0f;
        std::vector<RowLayout> rows;

        Rect gearMenu;
        Rect gearItems[2];

        Rect rowMenu;
        Rect rowMenuItems[3];

        Rect deleteDialog;
        Rect deleteTitle;
        Rect deleteMessage;
        Rect deleteMessage2;
        Rect deletePath;
        Rect deleteError;
        Rect deleteCancel;
        Rect deleteConfirm;

        Rect dialog;
        Rect dialogClose;
        Rect dialogTitle;
        Rect nameLabel;
        Rect nameField;
        Rect pathLabel;
        Rect pathField;
        Rect browseButton;
        Rect hint;
        Rect error;
        Rect cancelButton;
        Rect createButton;
    };

    void RebuildVisible();
    void ComputeLayout();
    void UpdateCursor();

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;
    float TopBaseline(float top, int face, int pixelSize) const;
    bool MainHover(const Rect& rect) const;
    bool DialogHover(const Rect& rect) const;
    float MaxNavWidth() const;
    float EffectiveNavWidth() const;

    void HandleDialogInput(const UiInput& input);
    void HandleGearMenuInput(const UiInput& input);
    void HandleRowMenuInput(const UiInput& input);
    void HandleDeleteDialogInput(const UiInput& input);
    void HandleSearchInput(const UiInput& input);
    void HandleMainMouse(const UiInput& input);
    void HandleNavResize(const UiInput& input);

    void BeginNavResize(const UiInput& input);
    void EndNavResize();
    void SetPress(ClickTarget target, int index = -1, const std::string& projectId = {});
    void ClearPress();
    bool IsPressed(ClickTarget target, int index = -1,
                   const std::string& projectId = {}) const;
    const Project* FindVisibleProject(const std::string& projectId) const;
    int FindVisibleRowIndex(const std::string& projectId) const;
    void OpenProjectMenu(const std::string& projectId);
    void CloseProjectMenu();
    void OpenDeleteDialog(const std::string& projectId);
    void CloseDeleteDialog();
    void ConfirmDeleteProject();

    bool HandleTextFieldKeys(TextField& field, const UiInput& input, bool pathField);
    bool HandleTextFieldChars(TextField& field, const UiInput& input);
    void InsertText(TextField& field, const std::string& text, bool pathField);
    void SanitizeAndClamp(TextField& field, bool pathField);
    void SetFocus(Focus focus);
    void RefreshFieldScroll(TextField& field, const Rect& inner, int pixelSize, bool focused);
    size_t CaretFromMouse(const TextField& field, float mouseX, const Rect& inner,
                          int pixelSize) const;
    void TryCreateProject();
    void BrowseForFolder();
    void RefreshProjects();
    void DrawNav(DrawList& drawList);
    void DrawProjectsPage(DrawList& drawList);
    void DrawPlaceholderPage(DrawList& drawList);
    void DrawProjectHeader(DrawList& drawList);
    void DrawProjectRows(DrawList& drawList);
    void DrawEmptyState(DrawList& drawList, float top, float bottom);
    void DrawGearMenu(DrawList& drawList);
    void DrawRowMenu(DrawList& drawList);
    void DrawDeleteDialog(DrawList& drawList);
    void DrawNewProjectDialog(DrawList& drawList);
    void DrawTextField(DrawList& drawList, const Rect& box, TextField& field,
                       const std::string& placeholder, bool focused, int pixelSize,
                       float leftPadding, float rightPadding, bool drawBackground = true);
    void DrawFieldContents(DrawList& drawList, const Rect& inner, TextField& field,
                           const std::string& placeholder, bool focused, int pixelSize,
                           Color textColor, Color placeholderColor);
    void DrawPrimaryButton(DrawList& drawList, const Rect& rect, const std::string& label,
                           bool hover, bool pressed, bool withPlus);
    void DrawSecondaryButton(DrawList& drawList, const Rect& rect, const std::string& label,
                             bool hover, bool pressed);
    void DrawIconButton(DrawList& drawList, const Rect& rect, bool hover);
    void DrawToast(DrawList& drawList);
    float FieldInnerWidth(const Rect& box, float leftPadding, float rightPadding) const;

    ProjectStore& store_;
    FontAtlas& fonts_;
    Theme theme_ = MakeTheme(true);

    float width_ = 1200.0f;
    float height_ = 800.0f;
    float scale_ = 1.0f;

    Section section_ = Section::Projects;
    float navWidth_ = 242.0f;
    bool navDragging_ = false;
    float navDragStartMouseX_ = 0.0f;
    float navDragStartWidth_ = 0.0f;

    TextField search_;
    TextField name_;
    TextField path_;
    Focus focus_ = Focus::None;
    bool dialogOpen_ = false;
    bool gearMenuOpen_ = false;
    std::string dialogError_;
    bool rowMenuOpen_ = false;
    std::string rowMenuProjectId_;
    bool deleteDialogOpen_ = false;
    std::string deleteProjectId_;
    std::string deleteError_;
    PressState press_;

    std::vector<const Project*> visible_;
    bool sortDescending_ = true;
    float scroll_ = 0.0f;

    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;
    bool mouseDown_ = false;
    double time_ = 0.0;

    std::string toastText_;
    double toastUntil_ = 0.0;

    CursorType cursor_ = CursorType::Arrow;
    Layout layout_;
};

} // namespace intro
