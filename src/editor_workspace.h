#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common.h"
#include "shortcuts.h"
#include "text_edit.h"
#include "theme.h"
#include "ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;

enum class PanelType {
    FileExplorer,
    CodeEditor,
    SceneEditor,
};

enum class DropZone {
    None,
    Left,
    Right,
    Top,
    Bottom,
    Center,
};

enum class ExplorerAction {
    NewFile = 0,
    NewFolder = 1,
    Copy = 2,
    Cut = 3,
    Paste = 4,
    Rename = 5,
    Delete = 6,
    Refresh = 7,
    EditRoot = 8,
    Count = 9,
};

// Orbit camera state of a scene editor viewport.
struct SceneViewState {
    float yaw = 0.78539816f;    // radians around the world Z axis
    float pitch = 0.52359878f;  // radians above the ground plane
    float distance = 14.0f;
    Vec3 target{};
    bool perspective = true;
    bool animating = false;
    float animFromYaw = 0.0f;
    float animFromPitch = 0.0f;
    float animToYaw = 0.0f;
    float animToPitch = 0.0f;
    float animFinalYaw = 0.0f;
    float animElapsed = 0.0f;
    float animDuration = 0.22f;
    double animLastTime = 0.0;
};

// The dockable panel area below the editor menu bar.
//
// Layout is a binary split tree. Every leaf owns exactly one panel, so the
// same editor window can host any number of file explorers (and the code /
// scene placeholders). Panels can be dragged onto a panel edge to split it or
// onto its center to swap places, and every split boundary is a draggable
// splitter.
class EditorWorkspace {
public:
    explicit EditorWorkspace(FontAtlas& fonts,
                             std::filesystem::path projectRoot = {});

    void SetViewport(float width, float height, float scale);
    void SetTheme(const Theme& theme);
    void SetProjectRoot(const std::filesystem::path& root);
    void SetShortcuts(const ShortcutManager* shortcuts) { shortcuts_ = shortcuts; }
    const std::filesystem::path& Root() const { return projectRoot_; }
    // Preferences shared by editor windows (defaults to no persistence).
    void SetPreferencesPath(const std::filesystem::path& path);
    bool SkipPermanentDeleteWarning() const { return skipPermanentDeleteWarning_; }
    // Test/preview hook: replace the Windows Recycle Bin move with a custom handler.
    void SetRecycleBinHandlerForPreview(
        std::function<bool(const std::filesystem::path&)> handler) {
        recycleBinHandler_ = std::move(handler);
    }
    void PreloadFonts();

    CursorType Update(const UiInput& input);
    void Draw(DrawList& drawList);

    // Opens another panel. With no existing panels it covers the whole
    // workspace; otherwise it splits the active panel along its longer side.
    int OpenPanel(PanelType type);
    // Opens a scene editor (or reuses an existing one) and binds it to the
    // given .iscene file.
    int OpenSceneEditor(const std::filesystem::path& scenePath);
    // Binds a dropped .iscene file to the scene editor under the point.
    bool DropSceneFileAt(float x, float y, const std::filesystem::path& path);
    // Request for the host window to open the independent scene picker window.
    std::function<void(int panelId, const std::filesystem::path& initial)> onBrowseSceneFile;
    bool BindSceneFile(int panelId, const std::filesystem::path& path);
    int PanelCount() const { return static_cast<int>(panels_.size()); }
    int ExplorerCount() const;
    int SplitterCount() const { return static_cast<int>(splitters_.size()); }
    Rect WorkArea() const;
    void ResetPanelsForPreview();
    bool ExpandExplorerPathForPreview(int panelId, const std::filesystem::path& directory);
    // Dock layout persistence (panel tree, split ratios, active panel).
    std::string SerializeLayout() const;
    bool RestoreLayout(const std::string& layoutJson);

    // Introspection helpers used by previews and the self-test.
    int PanelIdAt(int index) const;
    PanelType PanelTypeAt(int index) const;
    std::string PanelTitleAt(int index) const;
    const std::filesystem::path& ScenePath(int panelId) const;
    float SceneViewYaw(int panelId) const;
    float SceneViewPitch(int panelId) const;
    float SceneViewDistance(int panelId) const;
    bool SceneViewPerspective(int panelId) const;
    float SceneViewRatio(int panelId) const;
    Vec3 SceneViewTarget(int panelId) const;
    bool SceneViewAnimating(int panelId) const;
    Rect PanelRect(int panelId) const;
    Rect PanelHeaderRect(int panelId) const;
    // Drag/title row of a panel. File explorers no longer draw a separate
    // header: their title row is the pinned project-root row.
    Rect PanelTitleRect(int panelId) const;
    Rect PanelCloseRect(int panelId) const;
    int ActivePanelId() const { return activePanelId_; }
    std::vector<Rect> SplitterRects() const;
    bool SplitterHorizontalAt(int index) const;
    bool IsDraggingPanel() const { return draggingPanelId_ >= 0; }
    int DraggingPanelId() const { return draggingPanelId_; }
    DropZone CurrentDropZone() const { return dropZone_; }
    bool IsDraggingSplitter() const { return activeSplitter_.node != nullptr; }
    bool IsDraggingFiles() const { return draggingFilesPanelId_ >= 0; }
    int ExplorerRowCount(int panelId) const;
    std::string ExplorerRowName(int panelId, int row) const;
    bool ExplorerRowIsDirectory(int panelId, int row) const;
    bool ExplorerRowExpanded(int panelId, int row) const;
    bool ExplorerRowSelected(int panelId, int row) const;
    int ExplorerSelectedCount(int panelId) const;
    int ExplorerClipboardCount() const { return static_cast<int>(clipboardPaths_.size()); }
    bool ExplorerClipboardCut() const { return clipboardCut_; }
    Rect ExplorerRowRect(int panelId, int row) const;
    Rect ExplorerChevronRect(int panelId, int row) const;
    bool ActionMenuOpen() const { return actionMenu_.open; }
    bool ActionMenuVisible() const { return actionMenu_.open || actionMenu_.anim > 0.0f; }
    float ActionMenuAnimation() const { return actionMenu_.anim; }
    Rect ActionMenuItemRect(int index) const;
    bool ActionMenuItemEnabled(int index) const;
    std::string ActionMenuLabelAt(int index) const;
    std::string ActionMenuShortcutAt(int index) const;
    void DismissActionMenu();
    bool InlineEditActive() const { return inlineEdit_.kind != InlineEditKind::None; }
    std::string InlineEditText() const { return inlineEdit_.text; }
    size_t InlineEditCaret() const { return inlineEdit_.caret; }
    size_t InlineEditSelectionStart() const { return inlineEdit_.SelectionStart(); }
    size_t InlineEditSelectionEnd() const { return inlineEdit_.SelectionEnd(); }
    Rect InlineEditRect() const;
    bool ModalOpen() const { return modal_.kind != ModalKind::None; }
    Rect ModalConfirmRect() const { return modal_.confirmRect; }
    Rect ModalCancelRect() const { return modal_.cancelRect; }
    Rect ModalCheckboxRect() const { return modal_.checkboxRect; }
    bool ModalSkipWarningChecked() const { return modal_.skipChecked; }
    std::string ModalDescription() const { return modal_.description; }

private:
    enum class PressKind {
        None,
        Header,
        ExplorerTitle,
        Close,
        Row,
        Chevron,
    };

    enum class InlineEditKind {
        None,
        NewFile,
        NewFolder,
        Rename,
        EditRoot,
    };

    enum class ModalKind {
        None,
        PermanentDeleteConfirm,
    };

    enum class ModalButton {
        None,
        Confirm,
        Cancel,
        Outside,
        Checkbox,
    };

    struct PressState {
        PressKind kind = PressKind::None;
        int panelId = -1;
        std::wstring rowKey;
        bool shift = false;
        bool ctrl = false;
    };

    struct FileEntry {
        std::filesystem::path path;
        std::string name;
        bool isDirectory = false;
    };

    struct VisibleRow {
        std::wstring key;
        std::string name;
        bool isDirectory = false;
        bool expanded = false;
        int depth = 0;
        bool root = false;
        bool pendingCreate = false;
    };

    struct ExplorerState {
        std::filesystem::path root;
        std::wstring rootKey;
        std::string rootName;
        bool hasRoot = false;
        bool rootValid = false;
        std::map<std::wstring, std::vector<FileEntry>> cache;
        std::set<std::wstring> expanded;
        std::vector<VisibleRow> rows;
        std::wstring selectedKey;
        std::set<std::wstring> selectedKeys;
        std::wstring selectionAnchorKey;
        std::set<std::wstring> rangeBaseKeys;
        bool rangeBaseValid = false;
        bool shiftAnchorPending = false;
        std::wstring lastClickKey;
        double lastClickTime = -10000.0;
        std::string typeAheadPrefix;
        double typeAheadTime = -10000.0;
        float scroll = 0.0f;
        bool rowsDirty = true;
    };

    struct Panel {
        int id = 0;
        PanelType type = PanelType::FileExplorer;
        std::string title;
        std::filesystem::path scenePath;
        float sceneViewRatio = 0.76f; // width fraction of the 3D view inside the scene editor
        double lastTitleClickTime = -10000.0;
        SceneViewState view;
        Rect rect{};
        Rect headerRect{};
        Rect closeRect{};
        ExplorerState explorer;
    };

    enum class ContextMenuKind {
        Explorer,
        Scene,
        SceneDrop,
    };

    struct ActionMenuState {
        bool open = false;
        ContextMenuKind kind = ContextMenuKind::Explorer;
        int panelId = -1;
        Rect rect{};
        Rect items[static_cast<int>(ExplorerAction::Count)]{};
        bool enabled[static_cast<int>(ExplorerAction::Count)]{};
        float anchorX = 0.0f;
        float anchorY = 0.0f;
        bool dismissPressed = false;
        int pressedItem = -1;
        float anim = 0.0f;
        float itemHover[static_cast<int>(ExplorerAction::Count)]{};
    };

    struct InlineEditState : TextEditState {
        InlineEditKind kind = InlineEditKind::None;
        int panelId = -1;
        std::filesystem::path targetPath; // Rename: old path. New entry: target directory.
        std::string error;
        float scrollX = 0.0f;
        bool mouseSelecting = false;
    };

    struct ModalState {
        ModalKind kind = ModalKind::None;
        int panelId = -1;
        std::vector<std::filesystem::path> targetPaths;
        std::string title;
        std::string description;
        std::string detail;
        std::string confirmLabel;
        std::string error;
        bool danger = false;
        bool skipChecked = false;
        Rect dialogRect{};
        Rect titleRect{};
        Rect descRect{};
        Rect errorRect{};
        Rect checkboxRect{};
        Rect confirmRect{};
        Rect cancelRect{};
    };

    struct LayoutNode {
        bool leaf = true;
        int panelId = -1;
        bool horizontal = true;
        float ratio = 0.5f;
        Rect bounds{};
        LayoutNode* parent = nullptr;
        std::unique_ptr<LayoutNode> first;
        std::unique_ptr<LayoutNode> second;
    };

    struct SplitterHit {
        LayoutNode* node = nullptr;
        bool horizontal = true;
        Rect parent{};
        Rect hit{};
        float grabOffset = 0.0f;
    };

    static std::filesystem::path NormalizeRoot(const std::filesystem::path& root);

    float S(float value) const;
    int Px(float dip) const;
    float BaselineInRect(const Rect& rect, int face, int pixelSize) const;
    const ShortcutManager& Shortcuts() const;
    bool MatchesShortcut(const UiInput& input, ShortcutAction action,
                         bool allowExtraShift = false) const;

    Panel* FindPanel(int panelId);
    const Panel* FindPanel(int panelId) const;
    Panel* PanelAt(float x, float y);
    const Panel* PanelAt(float x, float y) const;
    int PanelIndex(int panelId) const;

    LayoutNode* FindLeafNode(int panelId);
    void ComputeLayout();
    void ComputeRects(LayoutNode* node, const Rect& bounds);
    void CollectSplitters(LayoutNode* node);
    float MinNodeWidth(const LayoutNode* node) const;
    float MinNodeHeight(const LayoutNode* node) const;
    float ClampSplitRatio(const LayoutNode* node, float ratio, const Rect& bounds) const;
    std::unique_ptr<LayoutNode> DetachLeaf(int panelId);
    void SurroundLeaf(LayoutNode* leaf, std::unique_ptr<LayoutNode> sibling, bool siblingBefore,
                      bool horizontal);

    void RenumberTitles();
    void BindScene(Panel& panel, const std::filesystem::path& scenePath);
    void BrowseSceneFile(Panel& panel);
    void PruneMissingScenes();
    void ClosePanelInternal(int panelId);
    void CancelDragState();
    void AdvanceAnimations(double time);

    void InitExplorer(Panel& panel);
    void EnsureDirectoryLoaded(ExplorerState& state, const std::filesystem::path& directory);
    void RebuildExplorerRows(Panel& panel);
    void AppendExplorerRows(Panel& panel, const std::filesystem::path& directory, int depth);
    void ClampExplorerScroll(Panel& panel);
    Rect ExplorerListRect(const Panel& panel) const;
    Rect ExplorerTitleRect(const Panel& panel) const;
    void ScrollExplorer(Panel& panel, float delta);
    void ToggleExplorerRow(Panel& panel, int row);
    int FindExplorerRow(const Panel& panel, const std::wstring& key) const;
    int ExplorerRowAt(const Panel& panel, float x, float y) const;
    void HandleExplorerPress(Panel& panel, const UiInput& input);
    void CompletePress(const UiInput& input);
    const VisibleRow* SelectedExplorerRow(const Panel& panel) const;
    bool IsExplorerRowSelected(const Panel& panel, const std::wstring& key) const;
    std::vector<const VisibleRow*> SelectedExplorerRows(const Panel& panel) const;
    std::vector<std::filesystem::path> SelectedExplorerPaths(const Panel& panel) const;
    void SelectSingleExplorerRow(Panel& panel, int row);
    void ClearExplorerSelection(Panel& panel);
    void SelectExplorerRange(Panel& panel, int anchorRow, int row);
    void ToggleExplorerRowSelection(Panel& panel, int row);
    void SelectAllExplorerRows(Panel& panel);
    void PruneExplorerSelection(Panel& panel);
    void HandleExplorerTypeAhead(Panel& panel, const UiInput& input);
    void HandleExplorerArrowKey(Panel& panel, bool down, bool shift);
    void SetExplorerSelectionPaths(Panel& panel,
                                   const std::vector<std::filesystem::path>& paths);
    void RenameExplorerSelectionPaths(const std::filesystem::path& oldPath,
                                      const std::filesystem::path& newPath);
    void EraseExplorerSelectionPaths(const std::filesystem::path& path);
    bool ExplorerClipboardHas(const std::wstring& key) const;
    bool CanPastePathInto(const std::filesystem::path& source,
                          const std::filesystem::path& targetDirectory, bool cut) const;
    void CopyOrCutExplorerSelection(Panel& panel, bool cut);
    std::filesystem::path ExplorerTargetDirectory(const Panel& panel) const;
    std::filesystem::path ExplorerRowPath(const Panel& panel, const VisibleRow& row) const;
    void RefreshExplorer(Panel& panel);
    void RefreshOtherExplorers(int exceptPanelId);
    void EnsureExplorerRowVisible(Panel& panel, const std::wstring& key);

    void OpenContextMenu(Panel& panel, float x, float y);
    bool TryOpenContextMenu(float x, float y);
    void OpenSceneContextMenu(Panel& panel, float x, float y);
    bool TryOpenSceneContextMenu(float x, float y);
    void OpenSceneDropMenu(Panel& panel, float x, float y);
    int ContextMenuItemCount() const;
    const char* ContextMenuLabel(int index) const;
    const char* ContextMenuShortcut(int index) const;
    bool ContextMenuHasSeparatorAfter(int index) const;
    void LayoutActionMenu();
    void UpdateActionMenuInput(const UiInput& input);
    void ExecuteExplorerAction(Panel& panel, ExplorerAction action);
    bool StartExplorerAction(Panel& panel, ExplorerAction action);
    bool StartInlineNewEntry(Panel& panel, InlineEditKind kind);
    bool StartInlineRename(Panel& panel);
    bool StartInlineRootEdit(Panel& panel);
    void SetExplorerRoot(Panel& panel, const std::filesystem::path& root);
    void ClearInlineEdit();
    void CancelInlineEdit();
    void UpdateInlineEditInput(const UiInput& input);
    void ConfirmInlineEdit(bool blur);
    int InlineEditRowIndex(const Panel& panel) const;
    Rect ExplorerInlineEditRect(const Panel& panel, int rowIndex) const;
    TextEditLimits InlineEditLimits() const;
    size_t InlineEditCaretFromMouse(float mouseX) const;
    void RefreshInlineEditScroll();
    void AppendPendingInlineRow(Panel& panel);
    void DeleteExplorerSelection(Panel& panel, bool permanent);
    void StartPermanentDeleteModal(Panel& panel,
                                   const std::vector<std::filesystem::path>& targets);
    std::vector<std::filesystem::path> PermanentlyDeletePaths(
        Panel& panel, const std::vector<std::filesystem::path>& targets);
    void CloseModal();
    void LayoutModal();
    void UpdateModalInput(const UiInput& input);
    void ConfirmModal();
    void LoadPreferences();
    void SavePreferences() const;
    void FinishNewEntry(Panel& panel, const std::filesystem::path& target,
                        const std::filesystem::path& directory);
    void FinishRename(Panel& panel, const std::filesystem::path& oldPath,
                      const std::filesystem::path& newPath);
    void FinishDelete(Panel& panel, const std::filesystem::path& target);
    void PasteExplorerClipboard(Panel& panel);
    void FinishPaste(Panel& panel, const std::filesystem::path& targetDirectory,
                     const std::vector<std::filesystem::path>& destinations);

    int FindSplitterAt(float x, float y) const;
    void UpdateSplitterDrag(const UiInput& input);
    void UpdateDropTarget();
    void PerformDrop(int draggedId, int targetId, DropZone zone);
    bool UpdateFileDropTarget();
    void PerformFileDrop(Panel& targetPanel, const std::filesystem::path& targetDirectory);
    void UpdateHoverSplitter();
    void UpdateCursor();

    void DrawPanel(DrawList& drawList, Panel& panel);
    void DrawPanelHeader(DrawList& drawList, Panel& panel);
    void DrawSceneTitleBar(DrawList& drawList, Panel& panel);
    void DrawSceneViewport(DrawList& drawList, Panel& panel);
    void DrawSceneProperties(DrawList& drawList, Panel& panel);
    void DrawPanelCloseButton(DrawList& drawList, const Panel& panel);
    void DrawFileExplorer(DrawList& drawList, Panel& panel);
    void DrawExplorerRow(DrawList& drawList, const Panel& panel, int rowIndex, const Rect& listRect);
    void DrawPlaceholder(DrawList& drawList, const Panel& panel);
    void DrawSplitters(DrawList& drawList);
    void DrawDragOverlay(DrawList& drawList);
    void DrawFileDragOverlay(DrawList& drawList);
    void DrawActionOverlay(DrawList& drawList);
    void DrawModal(DrawList& drawList);

    enum class SceneDragMode {
        None,
        Orbit,
        Pan,
    };

    Rect SceneFullBodyRect(const Panel& panel) const;
    Rect SceneBodyRect(const Panel& panel) const;
    Rect ScenePropertyRect(const Panel& panel) const;
    float ClampSceneViewRatio(const Panel& panel, float ratio) const;
    Rect SceneSplitterRect(const Panel& panel) const;
    int SceneSplitterAt(float x, float y) const;
    void UpdateSceneSplitterDrag(const UiInput& input);
    bool SceneGizmoHit(const Panel& panel, float x, float y, Vec3& dir) const;
    void AnimateSceneViewTo(Panel& panel, float targetYaw, float targetPitch);
    void AdvanceSceneViewAnimations(double time);
    void HandleSceneViewportInput(const UiInput& input);
    void ApplySceneViewKeys(Panel& panel, const UiInput& input);

    FontAtlas& fonts_;
    const ShortcutManager* shortcuts_ = nullptr;
    ShortcutManager fallbackShortcuts_;
    Theme theme_ = MakeTheme(true);
    std::filesystem::path projectRoot_;

    float width_ = 1280.0f;
    float height_ = 800.0f;
    float scale_ = 1.0f;
    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;

    std::vector<std::unique_ptr<Panel>> panels_;
    std::unique_ptr<LayoutNode> root_;
    std::vector<SplitterHit> splitters_;
    int nextPanelId_ = 1;
    int activePanelId_ = -1;

    PressState press_;
    int draggingPanelId_ = -1;
    float headerDragStartX_ = 0.0f;
    float headerDragStartY_ = 0.0f;
    int dropTargetId_ = -1;
    DropZone dropZone_ = DropZone::None;
    int draggingFilesPanelId_ = -1;
    std::vector<std::filesystem::path> draggingFiles_;
    int fileDropPanelId_ = -1;
    std::wstring fileDropKey_;
    std::filesystem::path fileDropDir_;
    float rowDragStartX_ = 0.0f;
    float rowDragStartY_ = 0.0f;
    int sceneDragPanelId_ = -1;
    SceneDragMode sceneDragMode_ = SceneDragMode::None;
    float sceneDragLastX_ = 0.0f;
    float sceneDragLastY_ = 0.0f;
    double lastScrollEventTime_ = -1000.0;
    bool scrollGestureTrackpad_ = false;
    struct SceneSplitterState {
        int panelId = -1;
        float grabOffset = 0.0f;
    };
    SceneSplitterState activeSceneSplitter_;
    int hoverSceneSplitterPanelId_ = -1;
    float fps_ = 0.0f;
    double lastFpsTime_ = -1.0;

    SplitterHit activeSplitter_;
    int hoverSplitterIndex_ = -1;
    CursorType cursor_ = CursorType::Arrow;

    ActionMenuState actionMenu_;
    InlineEditState inlineEdit_;
    ModalState modal_;
    ModalButton modalPressed_ = ModalButton::None;
    std::filesystem::path preferencesPath_;
    bool skipPermanentDeleteWarning_ = false;
    std::function<bool(const std::filesystem::path&)> recycleBinHandler_;
    double time_ = 0.0;
    double lastAnimTime_ = 0.0;
    bool hasAnimTime_ = false;
    std::vector<std::filesystem::path> clipboardPaths_;
    bool clipboardCut_ = false;
};

} // namespace intro
