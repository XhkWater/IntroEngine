// MaterialEditor public facade, preview/test drivers, and read-only introspection.
MaterialEditor::MaterialEditor(FontAtlas& fonts) : impl_(std::make_unique<Impl>(fonts)) {
    impl_->theme = MakeTheme(true);
    impl_->palette = MakePalette(impl_->theme);
}

MaterialEditor::~MaterialEditor() = default;

void MaterialEditor::SetTheme(const Theme& theme) {
    impl_->theme = theme;
    impl_->palette = MakePalette(theme);
}

void MaterialEditor::SetScale(float scale) {
    const float next = std::max(0.5f, scale);
    if (std::fabs(next - impl_->scale) > 0.0001f) {
        impl_->scale = next;
        impl_->viewInitialized = false;
        impl_->viewManual = false;
        impl_->lastCanvasW = -1.0f;
        impl_->lastCanvasH = -1.0f;
    }
}

void MaterialEditor::SetProjectRoot(const std::filesystem::path& root) {
    if (impl_->projectRoot == root && impl_->loaded) {
        return;
    }
    impl_->projectRoot = root;
    impl_->loaded = false;
    impl_->EnsureLoaded();
}

bool MaterialEditor::Update(const UiInput& input, const Rect& bodyRect) {
    return impl_->Update(input, bodyRect);
}

void MaterialEditor::Draw(DrawList& drawList, const Rect& bodyRect) {
    impl_->Draw(drawList, bodyRect);
}

CursorType MaterialEditor::Cursor() const { return impl_->cursor; }

bool MaterialEditor::HasActiveInteraction() const {
    return impl_->editing || impl_->dragMode != DragMode::None ||
           impl_->popupKind != PopupKind::None || impl_->wireDrag.active ||
           impl_->saveDialogOpen;
}

void MaterialEditor::ResetToDefaultForPreview() {
    impl_->EnsureLoaded();
    impl_->ResetToDefault();
}

void MaterialEditor::ResetViewForPreview() {
    impl_->viewManual = false;
    impl_->viewInitialized = false;
    impl_->FitView();
    impl_->viewInitialized = true;
}

bool MaterialEditor::SelectNodeForPreview(material::NodeType type) {
    impl_->EnsureLoaded();
    for (const material::GraphNode& node : impl_->graph.nodes) {
        if (node.type == type) {
            impl_->SelectNode(node.id);
            impl_->rightTab = 0;
            impl_->rightScroll = 0.0f;
            return true;
        }
    }
    return false;
}

bool MaterialEditor::SelectNodeById(int id) {
    impl_->EnsureLoaded();
    if (!FindNode(impl_->graph, id)) {
        return false;
    }
    impl_->SelectNode(id);
    return true;
}

void MaterialEditor::SetRightTabForPreview(int tab) {
    impl_->EnsureLoaded();
    impl_->rightTab = std::clamp(tab, 0, 1);
    impl_->rightScroll = 0.0f;
    impl_->ClampRightScroll();
}

void MaterialEditor::SetBakeResolutionForPreview(int resolution) {
    for (int candidate : kBakeResolutions) {
        if (candidate == resolution) {
            impl_->bakeResolution = resolution;
            return;
        }
    }
}

void MaterialEditor::SetBakeMapEnabledForPreview(int mapIndex, bool enabled) {
    if (mapIndex >= 0 && mapIndex < 6) {
        impl_->bakeMapEnabled[static_cast<size_t>(mapIndex)] = enabled;
    }
}

bool MaterialEditor::RecomputePreviewForPreview(std::string* error) {
    impl_->EnsureLoaded();
    impl_->previewDirty = true;
    impl_->EnsurePreview();
    if (error) {
        *error = impl_->previewError;
    }
    return impl_->previewAvailable;
}

bool MaterialEditor::StartBakeForPreview(std::string* error) {
    impl_->EnsureLoaded();
    return impl_->StartBakeInternal(error);
}

bool MaterialEditor::AdvanceBakeOneMapForPreview(std::string* error) {
    return impl_->AdvanceBakeOneMap(error);
}

bool MaterialEditor::RunBakeForPreview(std::string* error) {
    impl_->EnsureLoaded();
    if (!impl_->StartBakeInternal(error)) {
        return false;
    }
    std::string mapError;
    while (impl_->bakeJob.active && impl_->bakeJob.next < impl_->bakeJob.maps.size()) {
        if (!impl_->AdvanceBakeOneMap(&mapError)) {
            if (error) {
                *error = mapError;
            }
            return false;
        }
    }
    if (error) {
        error->clear();
    }
    return impl_->bakeJob.hasResult && !impl_->bakeJob.hasError;
}

void MaterialEditor::SetSelectedLinkForPreview(int linkIndex) {
    impl_->EnsureLoaded();
    if (linkIndex >= 0 && linkIndex < static_cast<int>(impl_->graph.links.size())) {
        impl_->selectedLink = linkIndex;
        impl_->selectedNodeId = -1;
    } else {
        impl_->selectedLink = -1;
    }
}

int MaterialEditor::AddNodeForPreview(material::NodeType type, float x, float y) {
    impl_->EnsureLoaded();
    if (!impl_->hasDocument) {
        return -1;
    }
    const int id = material::AddNode(impl_->graph, type, x, y);
    if (id >= 0) {
        impl_->TouchGraph(true);
        impl_->CommitHistory(std::string(Tr("添加节点：")) + Tr(NodeInfo(type).title));
    }
    return id;
}

bool MaterialEditor::ConnectForPreview(int fromNode, int fromPin, int toNode, int toPin) {
    impl_->EnsureLoaded();
    if (!impl_->hasDocument) {
        return false;
    }
    if (!material::Connect(impl_->graph, fromNode, fromPin, toNode, toPin)) {
        return false;
    }
    impl_->TouchGraph(true);
    impl_->CommitHistory("连接节点");
    return true;
}

bool MaterialEditor::SetNodeImagePathForPreview(int nodeId, const std::string& storedPath) {
    impl_->EnsureLoaded();
    if (!impl_->hasDocument) {
        return false;
    }
    material::GraphNode* node = material::FindNode(impl_->graph, nodeId);
    if (!node || node->type != material::NodeType::Image) {
        return false;
    }
    node->imagePath = storedPath;
    impl_->TouchGraph(true);
    impl_->CommitHistory("设置图片");
    return true;
}

void MaterialEditor::SetImagePickerHandler(ImagePickerHandler handler) {
    impl_->imagePickerHandler = std::move(handler);
}

bool MaterialEditor::SetNodeImagePath(int nodeId, const std::filesystem::path& path,
                                      std::string* error) {
    impl_->EnsureLoaded();
    return impl_->ApplyImagePath(nodeId, path, error);
}

bool MaterialEditor::SaveMaterialAs(const std::string& fileName, std::string* error) {
    impl_->EnsureLoaded();
    return impl_->SaveMaterialAs(fileName, error);
}

bool MaterialEditor::OpenMaterialFile(const std::filesystem::path& path, std::string* error) {
    impl_->EnsureLoaded();
    return impl_->OpenMaterialFile(path, error);
}

void MaterialEditor::OpenSaveDialogForPreview() {
    impl_->EnsureLoaded();
    impl_->OpenSaveDialog();
}

void MaterialEditor::SetSaveDialogTextForPreview(const std::string& text) {
    impl_->saveDialogText.text = text;
    impl_->saveDialogText.caret = text.size();
    impl_->saveDialogText.anchor = 0;
    impl_->saveDialogError.clear();
}

bool MaterialEditor::CommitSaveDialogForPreview(std::string* error) {
    return impl_->CommitSaveDialog(error);
}

void MaterialEditor::CancelSaveDialogForPreview() { impl_->CancelSaveDialog(); }

Rect MaterialEditor::InspectorImageChooseRect() const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::ImageChoose && hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

Rect MaterialEditor::InspectorImageClearRect() const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::ImageClear && hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

Rect MaterialEditor::InspectorImageDropRect() const {
    return impl_->inspectorImageDropRect.intersect(impl_->inspectorViewRect);
}



std::string MaterialEditor::ImageError() const { return impl_->gpuImageError; }

const material::Graph& MaterialEditor::GraphData() const {
    impl_->EnsureLoaded();
    return impl_->graph;
}

int MaterialEditor::NodeCount() const { return static_cast<int>(GraphData().nodes.size()); }
int MaterialEditor::LinkCount() const { return static_cast<int>(GraphData().links.size()); }
int MaterialEditor::SelectedNodeId() const { return impl_->selectedNodeId; }
int MaterialEditor::SelectedLinkIndex() const { return impl_->selectedLink; }
bool MaterialEditor::CanUndoHistory() const {
    impl_->EnsureLoaded();
    return impl_->historyIndex > 0 &&
           impl_->historyIndex < static_cast<int>(impl_->historyEntries.size());
}
bool MaterialEditor::CanRedoHistory() const {
    impl_->EnsureLoaded();
    return impl_->historyIndex >= 0 &&
           impl_->historyIndex + 1 < static_cast<int>(impl_->historyEntries.size());
}
int MaterialEditor::HistoryCount() const {
    impl_->EnsureLoaded();
    return static_cast<int>(impl_->historyEntries.size());
}
int MaterialEditor::HistoryIndex() const {
    impl_->EnsureLoaded();
    return impl_->historyIndex;
}
std::string MaterialEditor::HistoryLabelAt(int index) const {
    impl_->EnsureLoaded();
    if (index < 0 || index >= static_cast<int>(impl_->historyEntries.size())) {
        return {};
    }
    return impl_->historyEntries[static_cast<size_t>(index)].label;
}
bool MaterialEditor::UndoHistory() {
    impl_->EnsureLoaded();
    return impl_->UndoHistory();
}
bool MaterialEditor::RedoHistory() {
    impl_->EnsureLoaded();
    return impl_->RedoHistory();
}
bool MaterialEditor::JumpHistory(int index) {
    impl_->EnsureLoaded();
    if (index < 0 || index >= static_cast<int>(impl_->historyEntries.size()) ||
        index == impl_->historyIndex) {
        return index >= 0 && index < static_cast<int>(impl_->historyEntries.size());
    }
    impl_->RestoreHistory(index);
    impl_->SetToast(std::string(Tr("已恢复到：")) + impl_->historyEntries[static_cast<size_t>(index)].label);
    return true;
}
bool MaterialEditor::GraphSaved() const { return impl_->persisted && !impl_->dirty; }
bool MaterialEditor::GraphDirty() const { return impl_->dirty; }
bool MaterialEditor::HasMaterialDocument() const { return impl_->hasDocument; }

std::string MaterialEditor::SaveStatus() const {
    if (!impl_->hasDocument) {
        return "尚未打开材质";
    }
    if (!impl_->saveError.empty()) {
        return impl_->saveError;
    }
    if (!impl_->persisted) {
        return "新材质 · 尚未保存";
    }
    return impl_->dirty ? "未保存" : "已保存";
}

bool MaterialEditor::PreviewAvailable() const { return impl_->previewAvailable; }
std::string MaterialEditor::PreviewError() const { return impl_->previewError; }
double MaterialEditor::PreviewMilliseconds() const { return impl_->previewMs; }
int MaterialEditor::PreviewPixelWidth() const { return kPreviewPixelW; }
int MaterialEditor::PreviewPixelHeight() const { return kPreviewPixelH; }
int MaterialEditor::MaterialRevision() const { return impl_->graphRevision; }

Rect MaterialEditor::CanvasRect() const { return impl_->canvasRect; }
Rect MaterialEditor::RightPaneRect() const { return impl_->rightPaneRect; }

Rect MaterialEditor::NodeRect(int nodeId) const {
    const material::GraphNode* node = FindNode(impl_->graph, nodeId);
    return node ? impl_->NodeScreenRect(*node) : Rect{};
}

Rect MaterialEditor::PinRect(int nodeId, bool output, int pin) const {
    const material::GraphNode* node = FindNode(impl_->graph, nodeId);
    return node ? impl_->PinHitRect(*node, output, pin) : Rect{};
}

Rect MaterialEditor::ToolbarAddRect() const { return impl_->addButtonRect; }
Rect MaterialEditor::ToolbarFitRect() const { return impl_->fitButtonRect; }
Rect MaterialEditor::ToolbarBakeRect() const { return impl_->bakeButtonRect; }
Rect MaterialEditor::SaveDialogRect() const { return impl_->saveDialogRect; }
Rect MaterialEditor::SaveDialogInputRect() const { return impl_->saveDialogInputRect; }
Rect MaterialEditor::SaveDialogConfirmRect() const { return impl_->saveDialogConfirmRect; }
Rect MaterialEditor::SaveDialogCancelRect() const { return impl_->saveDialogCancelRect; }
bool MaterialEditor::SaveDialogOpen() const { return impl_->saveDialogOpen; }
Rect MaterialEditor::TabNodeRect() const { return impl_->tabNodeRect; }
Rect MaterialEditor::TabBakeRect() const { return impl_->tabBakeRect; }
Rect MaterialEditor::PreviewImageRect() const { return impl_->previewImageRect; }
Rect MaterialEditor::BakeStartRect() const { return impl_->bakeStartRect; }

Rect MaterialEditor::BakeResolutionRect(int resolution) const {
    for (int i = 0; i < 4; ++i) {
        if (kBakeResolutions[i] == resolution) {
            return impl_->bakeResolutionRects[static_cast<size_t>(i)];
        }
    }
    return {};
}

Rect MaterialEditor::BakeMapRect(int mapIndex) const {
    if (mapIndex < 0 || mapIndex >= 6) {
        return {};
    }
    return impl_->bakeMapRects[static_cast<size_t>(mapIndex)];
}

Rect MaterialEditor::InspectorControlRect(int slot, int component) const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::Scalar && hit.slot == slot && hit.component == component &&
            hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

Rect MaterialEditor::InspectorEnumRect(int slot) const {
    for (const Hit& hit : impl_->inspectorHits) {
        if (hit.kind == HitKind::EnumField && hit.slot == slot &&
            hit.nodeId == impl_->selectedNodeId) {
            return hit.rect;
        }
    }
    return {};
}

bool MaterialEditor::BakeActive() const { return impl_->bakeJob.active; }
bool MaterialEditor::BakeHasResult() const { return impl_->bakeJob.hasResult; }
bool MaterialEditor::BakeHasError() const { return impl_->bakeJob.hasError; }
float MaterialEditor::BakeProgress() const { return impl_->bakeJob.progress; }
std::string MaterialEditor::BakeMessage() const { return impl_->bakeJob.message; }
const std::vector<std::string>& MaterialEditor::BakeFiles() const { return impl_->bakeJob.files; }
std::filesystem::path MaterialEditor::MaterialFilePath() const {
    impl_->EnsureLoaded();
    return impl_->materialPath;
}
std::string MaterialEditor::MaterialFileLabel() const { return impl_->MaterialRelativeLabel(); }
std::filesystem::path MaterialEditor::BakeDirectory() const { return impl_->bakeDir; }
