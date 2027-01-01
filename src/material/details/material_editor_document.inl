// Material load/save, history, image inputs, preview evaluation, and scroll state.
void MaterialEditor::Impl::EnsureLoaded() {
    if (loaded) {
        return;
    }
    loaded = true;
    // A fresh material editor starts without a document: it must never open
    // (or autosave to) a project material until the user explicitly chooses one
    // by double-clicking the title bar, dropping an .imaterial onto it, or
    // creating a material through 添加.
    hasDocument = false;
    materialPath.clear();
    materialFileStem.clear();
    materialName = "未打开材质";
    bakeDir = projectRoot.empty() ? std::filesystem::path{}
                                  : (projectRoot / L"Textures" / L"Baked");
    graph = Graph{};
    graphRevision = std::max(1, graphRevision + 1);
    previewDirty = false;
    selectedLink = -1;
    selectedNodeId = -1;
    persisted = false;
    dirty = false;
    saveError.clear();
    ResetHistory();
    viewInitialized = false;
    viewManual = false;
    rightScroll = 0.0f;
    rightTab = 0;
    dragMode = DragMode::None;
    editing = false;
    popupKind = PopupKind::None;
    wireDrag = WireDragState{};
    packedRevision = -1;
    packedValid = false;
    gpuImages.clear();
    gpuImageThumbs.clear();
    gpuImageError.clear();
    imageStamps.clear();
    previewAvailable = false;
    previewError.clear();
    previewPixels.clear();
    bakeJob = BakeJob{};
    saveDialogOpen = false;
    saveDialogError.clear();
    saveDialogText = TextEditState{};
}

void MaterialEditor::Impl::ResetToDefault() {
    hasDocument = true;
    materialPath = projectRoot.empty()
                       ? std::filesystem::path{}
                       : (projectRoot / L"forge_copper.imaterial");
    materialFileStem = "forge_copper";
    materialName = "烤铜釉";
    graph = MakeDefaultGraph();
    graphRevision = std::max(1, graphRevision + 1);
    previewDirty = true;
    selectedLink = -1;
    selectedNodeId = -1;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Noise) {
            selectedNodeId = node.id;
            break;
        }
    }
    ResetHistory();
    rightScroll = 0.0f;
    rightTab = 0;
    editing = false;
    dragMode = DragMode::None;
    popupKind = PopupKind::None;
    wireDrag = WireDragState{};
    viewInitialized = false;
    viewManual = false;
    packedRevision = -1;
    packedValid = false;
    gpuImages.clear();
    gpuImageThumbs.clear();
    gpuImageError.clear();
    imageStamps.clear();
    dirty = true;
    saveError.clear();
    if (hasDocument && !materialPath.empty()) {
        SaveGraph();
    }
}

bool MaterialEditor::Impl::SaveGraph() {
    if (!hasDocument || materialPath.empty()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(materialPath.parent_path(), ec);
    if (ec) {
        saveError = "无法创建材质目录";
        dirty = true;
        return false;
    }
    std::ofstream file(materialPath, std::ios::binary | std::ios::trunc);
    if (!file) {
        saveError = "无法写入材质文件";
        dirty = true;
        LogWarn("Could not open material file for writing: '%s'",
                platform::PathToUtf8(materialPath).c_str());
        return false;
    }
    const std::string text = SerializeGraph(graph);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file) {
        saveError = "保存材质文件失败";
        dirty = true;
        return false;
    }
    persisted = true;
    dirty = false;
    saveError.clear();
    return true;
}

std::string MaterialEditor::Impl::MaterialRelativeLabel() const {
    if (materialPath.empty()) {
        return {};
    }
    if (!projectRoot.empty()) {
        std::error_code ec;
        const std::filesystem::path relative = std::filesystem::relative(materialPath, projectRoot, ec);
        if (!ec && !relative.empty()) {
            const std::string generic = relative.generic_u8string();
            if (generic.rfind("..", 0) != 0) {
                return generic;
            }
        }
    }
    return platform::PathToUtf8(materialPath);
}

bool MaterialEditor::Impl::SaveMaterialAs(const std::string& fileName, std::string* error) {
    auto fail = [&](const std::string& message) {
        saveError = message;
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    if (projectRoot.empty()) {
        return fail("未打开项目，无法保存材质文件");
    }
    if (!hasDocument) {
        return fail("尚未打开材质");
    }
    std::string name = TrimSceneMaterialFile(fileName);
    if (name.empty()) {
        return fail("请输入材质文件名");
    }
    const std::filesystem::path requested = platform::PathFromUtf8(name);
    if (requested.empty() || requested.filename().empty()) {
        return fail("材质文件名无效或过长");
    }
    // Relative paths may live in any project folder. Validate each path
    // component instead of restricting materials to one directory.
    for (const std::filesystem::path& part : requested.relative_path()) {
        const std::string partUtf8 = platform::PathToUtf8(part.wstring());
        if (partUtf8.empty() || partUtf8 == "." || partUtf8 == "..") {
            return fail("材质文件名无效或过长");
        }
        if (partUtf8.size() > 120) {
            return fail("材质文件名无效或过长");
        }
        for (const unsigned char c : partUtf8) {
            if (c < 0x20 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
                c == '>' || c == '|') {
                return fail("材质文件名包含无效字符");
            }
        }
    }
    const std::string extension = LowerAscii(platform::PathToUtf8(requested.extension()));
    if (!extension.empty() && extension != ".imaterial") {
        return fail("材质文件扩展名必须为 .imaterial");
    }
    std::filesystem::path target = requested.is_absolute() ? requested : (projectRoot / requested);
    if (extension.empty()) {
        target += L".imaterial";
    }
    target = target.lexically_normal();
    std::error_code ec;
    if (!requested.is_absolute()) {
        const std::filesystem::path root = std::filesystem::absolute(projectRoot, ec).lexically_normal();
        if (ec) {
            return fail("无法解析项目目录");
        }
        target = std::filesystem::absolute(target, ec).lexically_normal();
        const std::filesystem::path relative = target.lexically_relative(root);
        if (ec || relative.empty() || *relative.begin() == L"..") {
            return fail("材质文件必须保存在项目文件夹内");
        }
    }
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        return fail("无法创建材质目录");
    }
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    if (!file) {
        return fail("无法写入材质文件");
    }
    const std::string text = SerializeGraph(graph);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file) {
        return fail("保存材质文件失败");
    }
    materialPath = target;
    materialFileStem = SceneMaterialFileStem(name);
    materialName = materialFileStem == "forge_copper" ? "烤铜釉" : materialFileStem;
    persisted = true;
    dirty = false;
    saveError.clear();
    SetToast(std::string(Tr("已保存材质：")) + MaterialRelativeLabel());
    LogInfo("Material saved as: %s", platform::PathToUtf8(target).c_str());
    return true;
}

bool MaterialEditor::Impl::OpenMaterialFile(const std::filesystem::path& path, std::string* error) {
    auto fail = [&](const std::string& message) {
        SetToast(message);
        LogWarn("Could not open material file: %s", message.c_str());
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    const std::filesystem::path normalized = path.lexically_normal();
    if (normalized.empty() ||
        LowerAscii(platform::PathToUtf8(normalized.extension())) != ".imaterial") {
        return fail("请选择 .imaterial 材质文件");
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(normalized, ec)) {
        return fail(std::string(Tr("找不到材质文件：")) + platform::PathToUtf8(normalized.filename()));
    }
    std::ifstream file(normalized, std::ios::binary);
    if (!file) {
        return fail(std::string(Tr("无法读取材质文件：")) + platform::PathToUtf8(normalized.filename()));
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    Graph loaded;
    if (!DeserializeGraph(buffer.str(), loaded)) {
        return fail(std::string(Tr("材质文件无法解析：")) + platform::PathToUtf8(normalized.filename()));
    }

    materialPath = normalized;
    hasDocument = true;
    materialFileStem = SceneMaterialFileStem(platform::PathToUtf8(normalized.filename()));
    materialName = materialFileStem == "forge_copper" ? "烤铜釉" : materialFileStem;
    graph = std::move(loaded);
    graphRevision = std::max(1, graphRevision + 1);
    previewDirty = true;
    persisted = true;
    dirty = false;
    saveError.clear();
    selectedLink = -1;
    selectedNodeId = -1;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Noise) {
            selectedNodeId = node.id;
            break;
        }
    }
    if (selectedNodeId < 0 && !graph.nodes.empty()) {
        selectedNodeId = graph.nodes.front().id;
    }
    ResetHistory();
    viewInitialized = false;
    viewManual = false;
    rightScroll = 0.0f;
    rightTab = 0;
    dragMode = DragMode::None;
    editing = false;
    popupKind = PopupKind::None;
    wireDrag = WireDragState{};
    packedRevision = -1;
    packedValid = false;
    gpuImages.clear();
    gpuImageThumbs.clear();
    gpuImageError.clear();
    imageStamps.clear();
    previewAvailable = false;
    previewError.clear();
    previewPixels.clear();
    bakeJob = BakeJob{};
    saveDialogOpen = false;
    saveDialogError.clear();
    saveDialogText = TextEditState{};
    SetToast(std::string(Tr("已打开材质：")) + platform::PathToUtf8(normalized.filename()));
    LogInfo("Material opened: %s", platform::PathToUtf8(normalized).c_str());
    return true;
}

void MaterialEditor::Impl::OpenSaveDialog() {
    saveDialogOpen = true;
    saveDialogText = TextEditState{};
    saveDialogText.text = materialPath.empty() ? std::string("forge_copper.imaterial")
                                               : MaterialRelativeLabel();
    saveDialogText.SelectAll();
    saveDialogText.blinkStart = lastTime;
    saveDialogError.clear();
}

void MaterialEditor::Impl::CancelSaveDialog() {
    saveDialogOpen = false;
    saveDialogError.clear();
    saveDialogText = TextEditState{};
}

bool MaterialEditor::Impl::CommitSaveDialog(std::string* error) {
    std::string message;
    if (!SaveMaterialAs(saveDialogText.text, &message)) {
        saveDialogError = message;
        if (error) {
            *error = message;
        }
        return false;
    }
    CancelSaveDialog();
    if (error) {
        error->clear();
    }
    return true;
}

// ---------------------------------------------------------------------------
// External image selection (hosted by the independent project image window)
// ---------------------------------------------------------------------------

bool MaterialEditor::Impl::ApplyImagePath(int nodeId, const std::filesystem::path& path,
                                          std::string* error) {
    auto fail = [&](const std::string& message) {
        SetToast(message);
        if (error) {
            *error = message;
        }
        return false;
    };
    if (error) {
        error->clear();
    }
    GraphNode* node = FindNode(graph, nodeId);
    if (!node || node->type != NodeType::Image) {
        return fail("所选图片节点已不存在");
    }
    if (path.empty()) {
        return fail("请选择图片文件");
    }
    const std::filesystem::path resolved =
        ResolveMaterialImagePath(projectRoot, platform::PathToUtf8(path));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(resolved, ec)) {
        return fail(std::string(Tr("找不到图片文件：")) + platform::PathToUtf8(path));
    }
    if (!HasSupportedImageExtension(resolved)) {
        return fail("不支持的图片格式（支持 PNG / JPG / BMP / GIF / TIFF）");
    }
    std::string loadError;
    SceneTexturePtr texture = LoadSceneTextureFile(resolved, loadError);
    if (!texture || !texture->Valid()) {
        return fail(loadError.empty() ? std::string(Tr("无法读取图片"))
                                      : std::string(Tr("无法读取图片：")) + loadError);
    }
    const std::string stored = StoredImagePathFor(projectRoot, resolved);
    const bool changed = node->imagePath != stored;
    if (changed) {
        node->imagePath = stored;
        TouchGraph(true);
        CommitHistory(std::string(Tr("设置图片：")) + platform::PathToUtf8(resolved.filename()));
        SetToast(std::string(Tr("已设置图片：")) + platform::PathToUtf8(resolved.filename()) + " · " +
                 std::to_string(texture->width) + "×" + std::to_string(texture->height));
    } else {
        SetToast("图片未变化");
    }
    if (error) {
        error->clear();
    }
    return true;
}
void MaterialEditor::Impl::TouchGraph(bool persist) {
    ++graphRevision;
    previewDirty = true;
    dirty = true;
    if (persist) {
        SaveGraph();
    }
}

void MaterialEditor::Impl::ResetHistory() {
    historyEntries.clear();
    historyIndex = -1;
    HistoryEntry baseline;
    baseline.graph = graph;
    baseline.selectedNodeId = selectedNodeId;
    baseline.selectedLink = selectedLink;
    baseline.label = "初始状态";
    historyEntries.push_back(std::move(baseline));
    historyIndex = 0;
}

void MaterialEditor::Impl::CommitHistory(const std::string& label) {
    if (historyIndex < 0 || historyIndex >= static_cast<int>(historyEntries.size())) {
        ResetHistory();
        return;
    }
    const HistoryEntry& previous = historyEntries[static_cast<size_t>(historyIndex)];
    if (SerializeGraph(previous.graph) == SerializeGraph(graph)) {
        // The edit was a no-op (for example a field committed with its old
        // value): keep the existing timeline and do not add a duplicate row.
        return;
    }
    HistoryEntry entry;
    entry.graph = graph;
    entry.selectedNodeId = selectedNodeId;
    entry.selectedLink = selectedLink;
    entry.label = label.empty() ? "编辑材质" : label;
    // A new edit after undo discards the abandoned redo branch.
    if (historyIndex + 1 < static_cast<int>(historyEntries.size())) {
        historyEntries.resize(static_cast<size_t>(historyIndex + 1));
    }
    historyEntries.push_back(std::move(entry));
    historyIndex = static_cast<int>(historyEntries.size()) - 1;
    if (static_cast<int>(historyEntries.size()) > kMaxMaterialHistoryEntries) {
        const int drop = static_cast<int>(historyEntries.size()) - kMaxMaterialHistoryEntries;
        historyEntries.erase(historyEntries.begin(),
                             historyEntries.begin() + static_cast<std::ptrdiff_t>(drop));
        historyIndex -= drop;
    }
}

void MaterialEditor::Impl::RestoreHistory(int index) {
    if (index < 0 || index >= static_cast<int>(historyEntries.size())) {
        return;
    }
    if (index == historyIndex) {
        return;
    }
    editing = false;
    editError.clear();
    editText = TextEditState{};
    dragMode = DragMode::None;
    nodeDrag = NodeDragState{};
    scalarDrag = ScalarDragState{};
    wireDrag = WireDragState{};
    popupKind = PopupKind::None;
    popupHover = -1;
    const HistoryEntry& entry = historyEntries[static_cast<size_t>(index)];
    graph = entry.graph;
    selectedNodeId = FindNode(graph, entry.selectedNodeId) ? entry.selectedNodeId : -1;
    selectedLink = entry.selectedLink >= 0 && entry.selectedLink < static_cast<int>(graph.links.size())
                       ? entry.selectedLink
                       : -1;
    historyIndex = index;
    ++graphRevision;
    previewDirty = true;
    dirty = true;
    SaveGraph();
}

bool MaterialEditor::Impl::UndoHistory() {
    if (historyIndex <= 0 || historyIndex >= static_cast<int>(historyEntries.size())) {
        return false;
    }
    RestoreHistory(historyIndex - 1);
    SetToast(std::string(Tr("已撤销：")) + historyEntries[static_cast<size_t>(historyIndex)].label);
    return true;
}

bool MaterialEditor::Impl::RedoHistory() {
    if (historyIndex < 0 ||
        historyIndex + 1 >= static_cast<int>(historyEntries.size())) {
        return false;
    }
    RestoreHistory(historyIndex + 1);
    SetToast(std::string(Tr("已重做：")) + historyEntries[static_cast<size_t>(historyIndex)].label);
    return true;
}

std::string MaterialEditor::Impl::ParamLabelForSlot(NodeType type, int slot) const {
    for (const ParamDesc& desc : NodeInfo(type).params) {
        if (desc.slot == slot && desc.kind != ParamKind::Ramp) {
            return desc.label;
        }
    }
    return "参数";
}

std::string MaterialEditor::Impl::HitHistoryLabel(const Hit& hit) const {
    const GraphNode* node = FindNode(graph, hit.nodeId);
    const std::string nodeTitle = node ? NodeInfo(node->type).title : "节点";
    switch (hit.kind) {
    case HitKind::Scalar:
        return std::string(Tr("调整参数：")) + Tr(nodeTitle.c_str()) + " · " +
               Tr(node ? ParamLabelForSlot(node->type, hit.slot).c_str() : "参数");
    case HitKind::RampPosition:
        return "调整色带色标位置";
    case HitKind::RampColor:
        return "调整色带颜色";
    default:
        return std::string(Tr("编辑")) + Tr(nodeTitle.c_str());
    }
}

void MaterialEditor::Impl::EnsurePacked() {
    if (packedRevision == graphRevision && packedValid) {
        return;
    }
    gpuImageError.clear();
    packedValid = BuildMaterialGpuGraph(graph, gpuNodes, gpuLinks, surfaceNode, bumpNode,
                                        projectRoot, &gpuImages, &gpuImageError);
    BuildImageThumbnails();
    RecordImageStamps();
    packedRevision = graphRevision;
}

void MaterialEditor::Impl::BuildImageThumbnails() {
    constexpr int kThumb = 64;
    gpuImageThumbs.clear();
    gpuImageThumbs.reserve(gpuImages.size());
    for (const MaterialGpuImage& image : gpuImages) {
        std::vector<Color> thumb(static_cast<size_t>(kThumb) * kThumb, Color{0x0A, 0x10, 0x18, 255});
        if (image.width == 0 || image.height == 0 ||
            image.rgba.size() != static_cast<size_t>(image.width) * image.height * 4u) {
            gpuImageThumbs.push_back(std::move(thumb));
            continue;
        }
        const float scale = std::min(static_cast<float>(kThumb) / static_cast<float>(image.width),
                                     static_cast<float>(kThumb) / static_cast<float>(image.height));
        const int drawW = std::max(1, static_cast<int>(std::lround(image.width * scale)));
        const int drawH = std::max(1, static_cast<int>(std::lround(image.height * scale)));
        const int offsetX = (kThumb - drawW) / 2;
        const int offsetY = (kThumb - drawH) / 2;
        for (int y = 0; y < drawH; ++y) {
            const uint32_t sy = std::min(image.height - 1u,
                                         static_cast<uint32_t>(y * image.height / drawH));
            for (int x = 0; x < drawW; ++x) {
                const uint32_t sx = std::min(image.width - 1u,
                                             static_cast<uint32_t>(x * image.width / drawW));
                const size_t src = (static_cast<size_t>(sy) * image.width + sx) * 4u;
                Color pixel{image.rgba[src], image.rgba[src + 1u], image.rgba[src + 2u], 255};
                thumb[static_cast<size_t>(offsetY + y) * kThumb + offsetX + x] = pixel;
            }
        }
        gpuImageThumbs.push_back(std::move(thumb));
    }
}

void MaterialEditor::Impl::RecordImageStamps() {
    imageStamps.clear();
    for (const GraphNode& node : graph.nodes) {
        if (node.type != NodeType::Image || node.imagePath.empty()) {
            continue;
        }
        ImageFileStamp stamp;
        stamp.path = ResolveMaterialImagePath(projectRoot, node.imagePath);
        std::error_code ec;
        stamp.exists = std::filesystem::is_regular_file(stamp.path, ec);
        if (stamp.exists) {
            const auto writeTime = std::filesystem::last_write_time(stamp.path, ec);
            if (!ec) {
                stamp.writeTime = writeTime;
                stamp.size = std::filesystem::file_size(stamp.path, ec);
            }
            if (ec) {
                stamp.exists = false;
            }
        }
        imageStamps.push_back(std::move(stamp));
    }
}

bool MaterialEditor::Impl::ImageInputsChanged() const {
    for (const ImageFileStamp& stamp : imageStamps) {
        std::error_code ec;
        const bool exists = std::filesystem::is_regular_file(stamp.path, ec);
        if (ec || exists != stamp.exists) {
            return true;
        }
        if (!exists) {
            continue;
        }
        const auto writeTime = std::filesystem::last_write_time(stamp.path, ec);
        if (ec || writeTime != stamp.writeTime) {
            return true;
        }
        const std::uintmax_t size = std::filesystem::file_size(stamp.path, ec);
        if (ec || size != stamp.size) {
            return true;
        }
    }
    return false;
}

const MaterialGpuImage* MaterialEditor::Impl::LoadedImageForNode(const GraphNode& node) const {
    if (node.type != NodeType::Image || node.imagePath.empty()) {
        return nullptr;
    }
    const std::string key = ResolveMaterialImagePath(projectRoot, node.imagePath).generic_u8string();
    const std::string lowerKey = LowerAscii(key);
    for (const MaterialGpuImage& image : gpuImages) {
        if (LowerAscii(image.sourcePath) == lowerKey) {
            return &image;
        }
    }
    return nullptr;
}

bool MaterialEditor::Impl::NodeFeedsOutput(int nodeId) const {
    std::set<int> visited;
    std::vector<int> stack{nodeId};
    while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        if (!visited.insert(current).second) {
            continue;
        }
        const GraphNode* node = FindNode(graph, current);
        if (node && node->type == NodeType::Output) {
            return true;
        }
        for (const GraphLink& link : graph.links) {
            if (link.fromNode == current) {
                stack.push_back(link.toNode);
            }
        }
    }
    return false;
}

void MaterialEditor::Impl::EnsurePreview() {
    if (!previewDirty && !previewPixels.empty()) {
        return;
    }
    if (!hasDocument) {
        previewAvailable = false;
        previewError.clear();
        previewPixels.clear();
        previewDirty = false;
        return;
    }
    EnsurePacked();
    if (!packedValid) {
        previewAvailable = false;
        previewError = "材质没有有效的输出节点";
        previewPixels.clear();
        previewDirty = false;
        return;
    }
    const int width = kPreviewPixelW * kPreviewSuperSample;
    const int height = kPreviewPixelH * kPreviewSuperSample;
    std::vector<Color> full;
    std::string error;
    const bool ok = EvaluateMaterialGpu(gpuNodes, gpuLinks, width, height,
                                         MaterialComputeMode::Preview, surfaceNode, bumpNode,
                                         full, &error, &gpuImages);
    if (!ok) {
        previewAvailable = false;
        previewError = error.empty() ? "GPU 预览不可用" : error;
        previewPixels.clear();
        previewDirty = false;
        return;
    }
    previewPixels.assign(static_cast<size_t>(kPreviewPixelW) * kPreviewPixelH, Color{});
    for (int y = 0; y < kPreviewPixelH; ++y) {
        for (int x = 0; x < kPreviewPixelW; ++x) {
            unsigned int r = 0;
            unsigned int g = 0;
            unsigned int b = 0;
            for (int oy = 0; oy < kPreviewSuperSample; ++oy) {
                for (int ox = 0; ox < kPreviewSuperSample; ++ox) {
                    const Color& c = full[static_cast<size_t>(y * kPreviewSuperSample + oy) * width +
                                              static_cast<size_t>(x * kPreviewSuperSample + ox)];
                    r += c.r;
                    g += c.g;
                    b += c.b;
                }
            }
            const int samples = kPreviewSuperSample * kPreviewSuperSample;
            previewPixels[static_cast<size_t>(y) * kPreviewPixelW + x] = {
                static_cast<uint8_t>((r + samples / 2) / samples),
                static_cast<uint8_t>((g + samples / 2) / samples),
                static_cast<uint8_t>((b + samples / 2) / samples), 255};
        }
    }
    previewAvailable = true;
    previewError.clear();
    previewDirty = false;
    previewMs = QueryMaterialGpuStats().lastDispatchMilliseconds;
}

void MaterialEditor::Impl::FitView() {
    if (canvasRect.w <= 1.0f || canvasRect.h <= 1.0f || graph.nodes.empty()) {
        panX = 24.0f;
        panY = 20.0f;
        zoom = 1.0f;
        return;
    }
    float minX = 1.0e9f;
    float minY = 1.0e9f;
    float maxX = -1.0e9f;
    float maxY = -1.0e9f;
    for (const GraphNode& node : graph.nodes) {
        const Rect r = NodeDipRect(node);
        minX = std::min(minX, r.x);
        minY = std::min(minY, r.y);
        maxX = std::max(maxX, r.right());
        maxY = std::max(maxY, r.bottom());
    }
    const float graphW = std::max(1.0f, maxX - minX);
    const float graphH = std::max(1.0f, maxY - minY);
    const float margin = 34.0f;
    const float fitX = (canvasRect.w / scale - margin * 2.0f) / graphW;
    const float fitY = (canvasRect.h / scale - margin * 2.0f) / graphH;
    zoom = std::clamp(std::min({fitX, fitY, 1.05f}), kMinZoom, kMaxZoom);
    panX = (canvasRect.w - graphW * scale * zoom) * 0.5f - minX * scale * zoom;
    panY = (canvasRect.h - graphH * scale * zoom) * 0.5f - minY * scale * zoom;
}
