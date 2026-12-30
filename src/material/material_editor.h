#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/common.h"
#include "material/material_graph.h"
#include "core/ui_types.h"

namespace intro {

class DrawList;
class FontAtlas;
struct Theme;

// Self-contained Blender-style material blueprint panel. It owns the graph
// document, GPU preview state, inspector widgets and the bake job. The
// workspace only forwards input and draws the panel chrome.
class MaterialEditor {
public:
    explicit MaterialEditor(FontAtlas& fonts);
    ~MaterialEditor();
    MaterialEditor(const MaterialEditor&) = delete;
    MaterialEditor& operator=(const MaterialEditor&) = delete;

    void SetTheme(const Theme& theme);
    void SetScale(float scale);
    void SetProjectRoot(const std::filesystem::path& root);

    // Returns true when the editor consumed the pointer or keyboard event.
    bool Update(const UiInput& input, const Rect& bodyRect);
    void Draw(DrawList& drawList, const Rect& bodyRect);
    CursorType Cursor() const;
    bool HasActiveInteraction() const;

    // Introspection / interaction hooks shared by previews and the self-test.
    void ResetToDefaultForPreview();
    void ResetViewForPreview();
    bool SelectNodeForPreview(material::NodeType type);
    bool SelectNodeById(int id);
    void SetRightTabForPreview(int tab);
    void SetBakeResolutionForPreview(int resolution);
    void SetBakeMapEnabledForPreview(int mapIndex, bool enabled);
    bool RecomputePreviewForPreview(std::string* error = nullptr);
    bool StartBakeForPreview(std::string* error = nullptr);
    bool AdvanceBakeOneMapForPreview(std::string* error = nullptr);
    bool RunBakeForPreview(std::string* error = nullptr);
    void SetSelectedLinkForPreview(int linkIndex);
    // Graph-editing hooks used by offscreen previews of the node editor.
    int AddNodeForPreview(material::NodeType type, float x, float y);
    bool ConnectForPreview(int fromNode, int fromPin, int toNode, int toPin);
    bool SetNodeImagePathForPreview(int nodeId, const std::string& storedPath);
    // The Image Texture inspector's 选择图片… button asks the host window to
    // open its independent project file picker (never an in-panel dialog).
    using ImagePickerHandler = std::function<void(int nodeId, const std::string& currentStoredPath)>;
    void SetImagePickerHandler(ImagePickerHandler handler);
    // Applies an image chosen in the host picker. `path` may be project-relative
    // or absolute; project files are stored relative, external ones absolute.
    bool SetNodeImagePath(int nodeId, const std::filesystem::path& path, std::string* error = nullptr);
    // Saves the current graph to <fileName> (the ".imaterial" suffix is added
    // when omitted) and switches autosave to it. Relative paths resolve from
    // the project root and may live in any project folder; absolute paths are
    // accepted as well.
    bool SaveMaterialAs(const std::string& fileName, std::string* error = nullptr);
    // Opens an existing .imaterial document and makes it the autosave target.
    // On failure the currently open graph is left untouched and error explains
    // why (wrong extension, missing/unreadable file or invalid document).
    bool OpenMaterialFile(const std::filesystem::path& path, std::string* error = nullptr);
    bool SaveMaterialAsForPreview(const std::string& fileName, std::string* error = nullptr) {
        return SaveMaterialAs(fileName, error);
    }
    void OpenSaveDialogForPreview();
    void SetSaveDialogTextForPreview(const std::string& text);
    bool CommitSaveDialogForPreview(std::string* error = nullptr);
    void CancelSaveDialogForPreview();
    Rect InspectorImageChooseRect() const;
    Rect InspectorImageClearRect() const;
    // The Image Texture inspector's 图片 property row, thumbnail card and
    // 选择图片…/更换图片… button.
    // Files dropped inside this rectangle are applied to the node.
    Rect InspectorImageDropRect() const;
    std::string ImageError() const;

    const material::Graph& GraphData() const;
    int NodeCount() const;
    int LinkCount() const;
    int SelectedNodeId() const;
    int SelectedLinkIndex() const;
    // Material graph editing history (shared with 编辑 -> 撤销 / 重做 / 重做历史).
    bool CanUndoHistory() const;
    bool CanRedoHistory() const;
    int HistoryCount() const;
    int HistoryIndex() const;
    std::string HistoryLabelAt(int index) const;
    bool UndoHistory();
    bool RedoHistory();
    bool JumpHistory(int index);
    bool GraphSaved() const;
    bool GraphDirty() const;
    // False until a material file is explicitly opened (or created through the
    // add-material flow): a fresh material editor never opens any material.
    bool HasMaterialDocument() const;
    std::string SaveStatus() const;
    bool PreviewAvailable() const;
    std::string PreviewError() const;
    double PreviewMilliseconds() const;
    int PreviewPixelWidth() const;
    int PreviewPixelHeight() const;
    int MaterialRevision() const;

    Rect CanvasRect() const;
    Rect RightPaneRect() const;
    Rect NodeRect(int nodeId) const;
    Rect PinRect(int nodeId, bool output, int pin) const;
    Rect ToolbarAddRect() const;
    Rect ToolbarFitRect() const;
    Rect ToolbarBakeRect() const;
    Rect SaveDialogRect() const;
    Rect SaveDialogInputRect() const;
    Rect SaveDialogConfirmRect() const;
    Rect SaveDialogCancelRect() const;
    bool SaveDialogOpen() const;
    Rect TabNodeRect() const;
    Rect TabBakeRect() const;
    Rect PreviewImageRect() const;
    Rect BakeStartRect() const;
    Rect BakeResolutionRect(int resolution) const;
    Rect BakeMapRect(int mapIndex) const;
    Rect InspectorControlRect(int slot, int component = -1) const;
    Rect InspectorEnumRect(int slot) const;

    bool BakeActive() const;
    bool BakeHasResult() const;
    bool BakeHasError() const;
    float BakeProgress() const;
    std::string BakeMessage() const;
    const std::vector<std::string>& BakeFiles() const;
    std::filesystem::path MaterialFilePath() const;
    std::string MaterialFileLabel() const;
    std::filesystem::path BakeDirectory() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace intro
