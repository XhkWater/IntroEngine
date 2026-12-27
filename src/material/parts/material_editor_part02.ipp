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

void MaterialEditor::Impl::ClampRightScroll() {
    const float viewport = inspectorBodyRect.h;
    const float maxScroll = std::max(0.0f, rightContentHeight - viewport);
    rightScroll = std::clamp(rightScroll, 0.0f, maxScroll);
}

void MaterialEditor::Impl::UpdateLayout(const Rect& body) {
    bodyRect = body;
    const float toolbarH = std::min(S(kToolbarHeightDip), body.h);
    const float statusH = std::min(S(kStatusHeightDip), std::max(0.0f, body.h - toolbarH));
    toolbarRect = {body.x, body.y, body.w, toolbarH};
    statusRect = {body.x, body.bottom() - statusH, body.w, statusH};
    contentRect = {body.x, body.y + toolbarH, body.w,
                   std::max(0.0f, body.h - toolbarH - statusH)};
    const float logicalWidth = body.w / std::max(scale, 0.01f);
    showRight = logicalWidth >= 660.0f && contentRect.h > S(190.0f);
    if (showRight) {
        const float rightWidthDip = std::clamp(logicalWidth * 0.268f, 276.0f, 326.0f);
        const float rw = std::min(contentRect.w, S(rightWidthDip));
        rightPaneRect = {contentRect.right() - rw, contentRect.y, rw, contentRect.h};
        canvasRect = {contentRect.x, contentRect.y, contentRect.w - rw, contentRect.h};
    } else {
        rightPaneRect = {};
        canvasRect = contentRect;
    }
    if (!viewInitialized ||
        (!viewManual && (std::fabs(canvasRect.w - lastCanvasW) > 0.5f ||
                         std::fabs(canvasRect.h - lastCanvasH) > 0.5f))) {
        FitView();
        viewInitialized = true;
    }
    lastCanvasW = canvasRect.w;
    lastCanvasH = canvasRect.h;

    // Toolbar geometry (hit-testing mirrors drawing).
    const float cy = toolbarRect.center().y;
    float x = toolbarRect.x + S(18.0f);
    materialOrbRect = {x, cy - S(12.0f), S(24.0f), S(24.0f)};
    x += S(34.0f);
    const int titlePx = Px(14.0f);
    const float titleW = fonts.Measure(materialName, kFaceBold, titlePx);
    titleRect = {x, cy - S(14.0f), titleW + S(3.0f), S(28.0f)};
    x += titleW;
    const int pillPx = Px(10.5f);
    const float pillW = fonts.Measure("主材质", kFaceRegular, pillPx) + S(18.0f);
    pillRect = {x + S(11.0f), cy - S(10.0f), pillW, S(20.0f)};
    x = pillRect.right() + S(22.0f);
    const float buttonH = S(30.0f);
    addButtonRect = {x, cy - buttonH * 0.5f, S(116.0f), buttonH};
    fitButtonRect = {addButtonRect.right() + S(8.0f), cy - buttonH * 0.5f, S(82.0f), buttonH};
    bakeButtonRect = {};
    if (showRight) {
        bakeButtonRect = {toolbarRect.right() - S(16.0f) - S(110.0f), cy - buttonH * 0.5f,
                          S(110.0f), buttonH};
    }
    if (pillRect.right() + S(14.0f) > addButtonRect.x) {
        pillRect = {};
    }
    if (fitButtonRect.right() + S(12.0f) > toolbarRect.right() - S(12.0f)) {
        fitButtonRect = {};
    }
    if (addButtonRect.right() > toolbarRect.right() - S(8.0f)) {
        addButtonRect.w = std::max(0.0f, toolbarRect.right() - addButtonRect.x - S(8.0f));
    }

    previewCardRect = {};
    previewImageRect = {};
    bottomCardRect = {};
    inspectorBodyRect = {};
    inspectorViewRect = {};
    tabNodeRect = {};
    tabBakeRect = {};
    if (showRight) {
        const float marginX = S(14.0f);
        const float top = rightPaneRect.y + S(12.0f);
        const float cardW = rightPaneRect.w - marginX * 2.0f;
        const float innerInset = S(14.0f);
        const float imgW = cardW - innerInset * 2.0f;
        const float imgH = imgW / kPreviewAspect;
        const float headerH = S(22.0f);
        const float footerH = S(18.0f);
        const float cardH = innerInset + headerH + S(10.0f) + imgH + S(9.0f) + footerH + innerInset;
        previewCardRect = {rightPaneRect.x + marginX, top, cardW, cardH};
        previewImageRect = {previewCardRect.x + innerInset,
                            previewCardRect.y + innerInset + headerH + S(10.0f), imgW, imgH};
        const float bottomY = previewCardRect.bottom() + S(12.0f);
        bottomCardRect = {previewCardRect.x, bottomY, cardW,
                          std::max(0.0f, rightPaneRect.bottom() - S(12.0f) - bottomY)};
        inspectorBodyRect = {bottomCardRect.x + S(1.0f),
                             bottomCardRect.y + S(kBottomTabHeightDip), bottomCardRect.w - S(2.0f),
                             std::max(0.0f, bottomCardRect.h - S(kBottomTabHeightDip))};
        inspectorViewRect = inspectorBodyRect;
        tabNodeRect = {bottomCardRect.x + S(12.0f), bottomCardRect.y + S(6.0f), S(88.0f),
                       S(32.0f)};
        tabBakeRect = {tabNodeRect.right() + S(2.0f), tabNodeRect.y, S(70.0f), S(32.0f)};
    }
    ClampRightScroll();
}

// ---------------------------------------------------------------------------
// Document values and editor hit targets
// ---------------------------------------------------------------------------

void MaterialEditor::Impl::SelectNode(int id) {
    if (FindNode(graph, id) == nullptr) {
        return;
    }
    selectedNodeId = id;
    selectedLink = -1;
}

void MaterialEditor::Impl::SetToast(const std::string& text) {
    toastText = text;
    toastUntil = lastTime + 2.8f;
}

PinRef MaterialEditor::Impl::PinAt(float x, float y) const {
    for (auto it = graph.nodes.rbegin(); it != graph.nodes.rend(); ++it) {
        const NodeDesc& info = NodeInfo(it->type);
        for (int pin = 0; pin < info.outputCount; ++pin) {
            if (PinHitRect(*it, true, pin).contains(x, y)) {
                return {it->id, true, pin};
            }
        }
        for (int pin = 0; pin < info.inputCount; ++pin) {
            if (PinHitRect(*it, false, pin).contains(x, y)) {
                return {it->id, false, pin};
            }
        }
    }
    return {};
}

int MaterialEditor::Impl::NodeAt(float x, float y) const {
    for (auto it = graph.nodes.rbegin(); it != graph.nodes.rend(); ++it) {
        const Rect r = NodeScreenRect(*it);
        if (r.contains(x, y)) {
            return it->id;
        }
    }
    return -1;
}

std::vector<Vec2> MaterialEditor::Impl::WireCurve(Vec2 from, Vec2 to) const {
    const float dx = std::max(std::fabs(to.x - from.x) * 0.5f, S(44.0f) * std::min(zoom, 1.1f));
    const Vec2 c1{from.x + dx, from.y};
    const Vec2 c2{to.x - dx, to.y};
    std::vector<Vec2> points;
    points.reserve(29);
    for (int i = 0; i <= 28; ++i) {
        points.push_back(CubicPoint(from, c1, c2, to, static_cast<float>(i) / 28.0f));
    }
    return points;
}

int MaterialEditor::Impl::LinkAt(float x, float y) const {
    int best = -1;
    float bestDistance = std::max(S(6.5f), S(4.0f) * zoom);
    for (size_t i = 0; i < graph.links.size(); ++i) {
        const GraphLink& link = graph.links[i];
        const GraphNode* fromNode = FindNode(graph, link.fromNode);
        const GraphNode* toNode = FindNode(graph, link.toNode);
        if (!fromNode || !toNode) {
            continue;
        }
        const std::vector<Vec2> points =
            WireCurve(PinCenterScreen(*fromNode, true, link.fromPin),
                      PinCenterScreen(*toNode, false, link.toPin));
        for (size_t j = 1; j < points.size(); ++j) {
            const float d = DistanceToSegment({x, y}, points[j - 1], points[j]);
            if (d < bestDistance) {
                bestDistance = d;
                best = static_cast<int>(i);
            }
        }
    }
    return best;
}

const Hit* MaterialEditor::Impl::HitAt(float x, float y) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->rect.contains(x, y)) {
            return &(*it);
        }
    }
    return nullptr;
}

Hit* MaterialEditor::Impl::HitAt(float x, float y) {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->rect.contains(x, y)) {
            return &(*it);
        }
    }
    return nullptr;
}

bool MaterialEditor::Impl::SameHitTarget(const Hit& a, const Hit& b) const {
    return a.kind == b.kind && a.nodeId == b.nodeId && a.slot == b.slot &&
           a.component == b.component && a.aux == b.aux;
}

float MaterialEditor::Impl::CurrentHitValue(const Hit& hit) const {
    const GraphNode* node = FindNode(graph, hit.nodeId);
    if (!node) {
        return 0.0f;
    }
    switch (hit.kind) {
    case HitKind::Scalar:
        if (hit.component >= 0) {
            return node->params[static_cast<size_t>(hit.slot + hit.component)];
        }
        return node->params[static_cast<size_t>(hit.slot)];
    case HitKind::RampPosition:
        return node->params[static_cast<size_t>(kSlotRampPosition0 + hit.aux)];
    case HitKind::RampColor:
        return node->params[static_cast<size_t>(kSlotRampColor0 + hit.aux * 3 + hit.component)];
    default:
        return 0.0f;
    }
}

std::string MaterialEditor::Impl::HitDisplayText(const Hit& hit) const {
    const float value = CurrentHitValue(hit);
    if (hit.kind == HitKind::RampPosition) {
        return FormatFloat(value, 2);
    }
    if (!std::isfinite(value)) {
        return "0.00";
    }
    return FormatFloat(value, 2);
}

float MaterialEditor::Impl::HitNormalized(const Hit& hit, float value) const {
    const float range = hit.maxValue - hit.minValue;
    if (range <= 0.000001f) {
        return 0.0f;
    }
    return std::clamp((value - hit.minValue) / range, 0.0f, 1.0f);
}

bool MaterialEditor::Impl::ApplyHitValue(const Hit& hit, float value, int decimals) {
    GraphNode* node = FindNode(graph, hit.nodeId);
    if (!node) {
        return false;
    }
    const float factor = std::pow(10.0f, static_cast<float>(decimals));
    const float rounded = std::round(value * factor) / factor;
    switch (hit.kind) {
    case HitKind::Scalar: {
        const float clamped = std::clamp(rounded, hit.minValue, hit.maxValue);
        if (hit.component >= 0) {
            node->params[static_cast<size_t>(hit.slot + hit.component)] = clamped;
        } else {
            node->params[static_cast<size_t>(hit.slot)] = clamped;
        }
        return true;
    }
    case HitKind::RampPosition:
        RampMoveStop(*node, hit.aux, rounded);
        return true;
    case HitKind::RampColor:
        node->params[static_cast<size_t>(kSlotRampColor0 + hit.aux * 3 + hit.component)] =
            std::clamp(rounded, 0.0f, 1.0f);
        return true;
    default:
        return false;
    }
}

void MaterialEditor::Impl::BeginTextEdit(const Hit& hit) {
    editing = true;
    editHit = hit;
    editError.clear();
    editText = TextEditState{};
    editText.text = FormatEditableFloat(CurrentHitValue(hit));
    editText.caret = editText.text.size();
    editText.anchor = editText.caret;
    editText.blinkStart = lastTime;
}

void MaterialEditor::Impl::CancelTextEdit() {
    editing = false;
    editError.clear();
    editText = TextEditState{};
}

bool MaterialEditor::Impl::CommitTextEdit(bool keepEditingOnError) {
    if (!editing) {
        return true;
    }
    float value = 0.0f;
    bool valid = ParseFiniteFloat(editText.text, value);
    if (valid) {
        if (editHit.kind == HitKind::RampPosition) {
            valid = value >= 0.0f && value <= 1.0f;
        } else {
            valid = value >= editHit.minValue - 0.0001f && value <= editHit.maxValue + 0.0001f;
        }
    }
    if (!valid) {
        if (keepEditingOnError) {
            editError = "超出范围或不是有效数字";
            return false;
        }
        CancelTextEdit();
        return false;
    }
    if (!ApplyHitValue(editHit, value, 4)) {
        CancelTextEdit();
        return false;
    }
    const Hit committed = editHit;
    editing = false;
    editError.clear();
    editText = TextEditState{};
    TouchGraph(true);
    CommitHistory(HitHistoryLabel(committed));
    return true;
}

void MaterialEditor::Impl::UpdateShortcuts(const UiInput& input, bool& handled) {
    if (editing || popupKind != PopupKind::None) {
        return;
    }
    const bool insideBody = bodyRect.contains(mouseX, mouseY);
    if (!insideBody) {
        return;
    }
    if (input.ctrl && !input.alt) {
        if (ContainsKey(input, GLFW_KEY_Z) && !input.shift) {
            if (UndoHistory()) {
                handled = true;
                return;
            }
        } else if (ContainsKey(input, GLFW_KEY_Y)) {
            if (RedoHistory()) {
                handled = true;
                return;
            }
        }
    }
    if (!input.ctrl && !input.alt) {
        if (ContainsKey(input, GLFW_KEY_DELETE) || ContainsKey(input, GLFW_KEY_BACKSPACE)) {
            if (selectedNodeId >= 0 || selectedLink >= 0) {
                DeleteSelection();
                handled = true;
                return;
            }
        }
        if (input.shift && ContainsKey(input, GLFW_KEY_A) && canvasRect.contains(mouseX, mouseY)) {
            OpenAddPopup(mouseX, mouseY, false);
            handled = true;
            return;
        }
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (wireDrag.active) {
            wireDrag = WireDragState{};
            handled = true;
        } else if (dragMode == DragMode::Node || dragMode == DragMode::Scalar) {
            dragMode = DragMode::None;
            handled = true;
        } else if (selectedLink >= 0 || selectedNodeId >= 0) {
            selectedLink = -1;
            selectedNodeId = -1;
            handled = true;
        }
    }
}

void MaterialEditor::Impl::DeleteSelection() {
    if (selectedLink >= 0) {
        if (RemoveLink(graph, selectedLink)) {
            selectedLink = -1;
            TouchGraph(true);
            CommitHistory("删除连接");
            SetToast("已删除连接");
        }
        selectedLink = -1;
        return;
    }
    GraphNode* node = FindNode(graph, selectedNodeId);
    if (!node) {
        selectedNodeId = -1;
        return;
    }
    if (node->type == NodeType::Output) {
        SetToast("材质输出节点不可删除");
        return;
    }
    const std::string title = NodeInfo(node->type).title;
    if (DeleteNode(graph, selectedNodeId)) {
        selectedNodeId = -1;
        selectedLink = -1;
        TouchGraph(true);
        CommitHistory("删除节点：" + title);
        SetToast("已删除：" + title);
    }
}

bool MaterialEditor::Impl::WireCandidate(const PinRef& candidate) const {
    if (!wireDrag.active || !candidate.Valid()) {
        return false;
    }
    const GraphNode* origin = FindNode(graph, wireDrag.nodeId);
    const GraphNode* target = FindNode(graph, candidate.nodeId);
    if (!origin || !target) {
        return false;
    }
    if (candidate.nodeId == wireDrag.nodeId) {
        return false;
    }
    const NodeDesc& originInfo = NodeInfo(origin->type);
    const NodeDesc& targetInfo = NodeInfo(target->type);
    if (wireDrag.fromOutput) {
        if (candidate.output || candidate.pin < 0 || candidate.pin >= targetInfo.inputCount ||
            wireDrag.pin < 0 || wireDrag.pin >= originInfo.outputCount) {
            return false;
        }
        return PinKindCompatible(originInfo.outputs[wireDrag.pin].kind,
                                 targetInfo.inputs[candidate.pin].kind) &&
               CanConnect(graph, origin->id, wireDrag.pin, target->id, candidate.pin);
    }
    if (!candidate.output || candidate.pin < 0 || candidate.pin >= targetInfo.outputCount ||
        wireDrag.pin < 0 || wireDrag.pin >= originInfo.inputCount) {
        return false;
    }
    return PinKindCompatible(targetInfo.outputs[candidate.pin].kind,
                             originInfo.inputs[wireDrag.pin].kind) &&
           CanConnect(graph, target->id, candidate.pin, origin->id, wireDrag.pin);
}

void MaterialEditor::Impl::BeginWireDrag(const PinRef& origin) {
    const GraphNode* node = FindNode(graph, origin.nodeId);
    if (!node) {
        return;
    }
    wireDrag = WireDragState{};
    if (origin.output) {
        wireDrag = {true, true, origin.nodeId, origin.pin};
        dragMode = DragMode::Wire;
        selectedLink = -1;
        return;
    }
    const int existing = LinkAtInput(graph, origin.nodeId, origin.pin);
    if (existing >= 0) {
        const GraphLink link = graph.links[static_cast<size_t>(existing)];
        RemoveLink(graph, existing);
        selectedLink = -1;
        wireDrag = {true, true, link.fromNode, link.fromPin};
        dragMode = DragMode::Wire;
        TouchGraph(false);
    } else {
        wireDrag = {true, false, origin.nodeId, origin.pin};
        dragMode = DragMode::Wire;
        selectedLink = -1;
    }
}

void MaterialEditor::Impl::FinishWireDrag(const UiInput& input) {
    const PinRef target = PinAt(input.mouseX, input.mouseY);
    std::string error;
    bool connected = false;
    if (target.Valid() && target.nodeId != wireDrag.nodeId) {
        int fromNode = -1;
        int fromPin = -1;
        int toNode = -1;
        int toPin = -1;
        if (wireDrag.fromOutput && !target.output) {
            fromNode = wireDrag.nodeId;
            fromPin = wireDrag.pin;
            toNode = target.nodeId;
            toPin = target.pin;
        } else if (!wireDrag.fromOutput && target.output) {
            fromNode = target.nodeId;
            fromPin = target.pin;
            toNode = wireDrag.nodeId;
            toPin = wireDrag.pin;
        }
        if (fromNode >= 0) {
            if (CanConnect(graph, fromNode, fromPin, toNode, toPin, &error)) {
                connected = Connect(graph, fromNode, fromPin, toNode, toPin);
                if (connected) {
                    selectedNodeId = toNode;
                    selectedLink = -1;
                    TouchGraph(true);
                    CommitHistory("连接节点");
                    SetToast("已连接 · " + std::string(NodeInfo(FindNode(graph, toNode)->type).title));
                }
            } else if (!error.empty()) {
                SetToast(error);
            }
        }
    }
    if (!connected) {
        if (dirty) {
            SaveGraph();
        }
        // Re-routing an input detaches its old wire while the drag is in
        // progress; cancelling or dropping on empty canvas is still an edit.
        CommitHistory("断开连接");
    }
    wireDrag = WireDragState{};
    if (dragMode == DragMode::Wire) {
        dragMode = DragMode::None;
    }
}

void MaterialEditor::Impl::OpenAddPopup(float x, float y, bool fromToolbar) {
    popupKind = PopupKind::AddNode;
    popupEnumKind = EnumKind::None;
    popupNodeId = -1;
    popupSlot = -1;
    popupItems.clear();
    popupValues.clear();
    popupHover = -1;
    bool hasOutput = false;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Output) {
            hasOutput = true;
        }
    }
    const float itemH = S(29.0f);
    const float pad = S(6.0f);
    const float width = S(228.0f);
    for (int i = 0; i < static_cast<int>(NodeType::Count); ++i) {
        if (i == static_cast<int>(NodeType::Image)) {
            continue; // Presented with the other texture nodes below.
        }
        const NodeType type = static_cast<NodeType>(i);
        if (type == NodeType::Output && hasOutput) {
            continue;
        }
        popupValues.push_back(i);
        if (type == NodeType::Checker) {
            popupValues.push_back(static_cast<int>(NodeType::Image));
        }
    }
    const float height = pad * 2.0f + itemH * static_cast<float>(popupValues.size());
    float px = x;
    float py = y;
    if (fromToolbar) {
        px = addButtonRect.x;
        py = addButtonRect.bottom() + S(6.0f);
        const Vec2 center = GraphFromScreen(canvasRect.center().x, canvasRect.center().y);
        pendingAddX = center.x - kNodeWidthDip * 0.5f;
        pendingAddY = center.y - 72.0f / std::max(zoom, 0.01f);
    } else {
        px = x - S(14.0f);
        py = y - S(10.0f);
        const Vec2 point = GraphFromScreen(x, y);
        pendingAddX = point.x - 36.0f / std::max(zoom, 0.01f);
        pendingAddY = point.y - 20.0f / std::max(zoom, 0.01f);
    }
    px = std::clamp(px, bodyRect.x + S(8.0f), std::max(bodyRect.x + S(8.0f), bodyRect.right() - S(8.0f) - width));
    py = std::clamp(py, bodyRect.y + S(8.0f), std::max(bodyRect.y + S(8.0f), bodyRect.bottom() - S(8.0f) - height));
    popupRect = {px, py, width, height};
    for (size_t i = 0; i < popupValues.size(); ++i) {
        popupItems.push_back({px + S(5.0f), py + pad + itemH * static_cast<float>(i), width - S(10.0f), itemH});
    }
}

void MaterialEditor::Impl::OpenEnumPopup(const Hit& hit) {
    const GraphNode* node = FindNode(graph, hit.nodeId);
    if (!node) {
        return;
    }
    popupKind = PopupKind::Enum;
    popupEnumKind = hit.enumKind;
    popupNodeId = hit.nodeId;
    popupSlot = hit.slot;
    popupItems.clear();
    popupValues.clear();
    popupHover = -1;
    const int count = EnumOptionCount(hit.enumKind);
    const float itemH = S(29.0f);
    const float pad = S(6.0f);
    const float width = S(168.0f);
    for (int i = 0; i < count; ++i) {
        popupValues.push_back(i);
    }
    const float height = pad * 2.0f + itemH * static_cast<float>(count);
    float px = std::clamp(hit.rect.x, bodyRect.x + S(8.0f),
                          std::max(bodyRect.x + S(8.0f), bodyRect.right() - S(8.0f) - width));
    float py = hit.rect.bottom() + S(4.0f);
    if (py + height > bodyRect.bottom() - S(8.0f)) {
        py = hit.rect.y - S(4.0f) - height;
    }
    py = std::clamp(py, bodyRect.y + S(8.0f),
                    std::max(bodyRect.y + S(8.0f), bodyRect.bottom() - S(8.0f) - height));
    popupRect = {px, py, width, height};
    for (int i = 0; i < count; ++i) {
        popupItems.push_back({px + S(5.0f), py + pad + itemH * static_cast<float>(i), width - S(10.0f), itemH});
    }
}

void MaterialEditor::Impl::ActivatePopupItem(int index) {
    if (index < 0 || index >= static_cast<int>(popupValues.size())) {
        return;
    }
    if (popupKind == PopupKind::AddNode) {
        const NodeType type = static_cast<NodeType>(popupValues[static_cast<size_t>(index)]);
        const int id = AddNode(graph, type, pendingAddX, pendingAddY);
        if (id >= 0) {
            selectedNodeId = id;
            selectedLink = -1;
            rightTab = 0;
            rightScroll = 0.0f;
            TouchGraph(true);
            CommitHistory("添加节点：" + std::string(NodeInfo(type).title));
            SetToast("已添加：" + std::string(NodeInfo(type).title));
        } else {
            SetToast("无法添加节点");
        }
    } else if (popupKind == PopupKind::Enum) {
        GraphNode* node = FindNode(graph, popupNodeId);
        if (node) {
            const float value = static_cast<float>(popupValues[static_cast<size_t>(index)]);
            const std::string paramLabel = ParamLabelForSlot(node->type, popupSlot);
            node->params[static_cast<size_t>(popupSlot)] = value;
            TouchGraph(true);
            CommitHistory("修改参数：" + paramLabel + " → " +
                          EnumLabel(popupEnumKind, popupValues[static_cast<size_t>(index)]));
        }
    }
}

void MaterialEditor::Impl::HandleHitPress(const Hit& hit) {
    switch (hit.kind) {
    case HitKind::ToolbarAdd:
        OpenAddPopup(addButtonRect.x, addButtonRect.bottom() + S(6.0f), true);
        break;
    case HitKind::ToolbarFit:
        viewManual = false;
        viewInitialized = false;
        FitView();
        viewInitialized = true;
        SetToast("已适应画布");
        break;
    case HitKind::ToolbarBake:
        if (showRight) {
            rightTab = 1;
            rightScroll = 0.0f;
            ClampRightScroll();
        }
        break;
    case HitKind::TabInspector:
        rightTab = 0;
        rightScroll = 0.0f;
        ClampRightScroll();
        break;
    case HitKind::TabBake:
        rightTab = 1;
        rightScroll = 0.0f;
        ClampRightScroll();
        break;
    case HitKind::NodeDuplicate: {
        const GraphNode* source = FindNode(graph, hit.nodeId);
        if (source && source->type != NodeType::Output) {
            const NodeType sourceType = source->type;
            const int copy = DuplicateNode(graph, hit.nodeId, 28.0f);
            if (copy >= 0) {
                selectedNodeId = copy;
                selectedLink = -1;
                rightScroll = 0.0f;
                TouchGraph(true);
                CommitHistory("复制节点：" + std::string(NodeInfo(sourceType).title));
                SetToast(std::string("已复制：") + NodeInfo(sourceType).title);
            }
        }
        break;
    }
    case HitKind::NodeDelete:
        selectedNodeId = hit.nodeId;
        selectedLink = -1;
        DeleteSelection();
        break;
    case HitKind::LinkedDisconnect:
        if (hit.aux >= 0) {
            DisconnectInput(graph, hit.nodeId, hit.aux);
            TouchGraph(true);
            CommitHistory("断开连接");
            SetToast("已断开连接");
        }
        break;
    case HitKind::EnumField:
        OpenEnumPopup(hit);
        break;
    case HitKind::ImageChoose:
        if (imagePickerHandler) {
            const GraphNode* imageNode = FindNode(graph, hit.nodeId);
            if (imageNode && imageNode->type == NodeType::Image) {
                imagePickerHandler(hit.nodeId, imageNode->imagePath);
            }
        } else {
            SetToast("无法打开图片选择窗口");
        }
        break;
    case HitKind::ImageClear: {
        GraphNode* node = FindNode(graph, hit.nodeId);
        if (node && node->type == NodeType::Image && !node->imagePath.empty()) {
            node->imagePath.clear();
            TouchGraph(true);
            CommitHistory("清除图片");
            SetToast("已清除图片");
        }
        break;
    }
    case HitKind::RampAdd:
        if (RampAddStop(graph, hit.nodeId)) {
            TouchGraph(true);
            CommitHistory("添加色带色标");
        }
        break;
    case HitKind::RampRemove:
        if (RampRemoveStop(graph, hit.nodeId, hit.aux)) {
            TouchGraph(true);
            CommitHistory("删除色带色标");
        }
        break;
    case HitKind::Scalar:
    case HitKind::RampPosition:
    case HitKind::RampColor:
        scalarDrag.hit = hit;
        scalarDrag.startMouseX = mouseX;
        scalarDrag.startValue = CurrentHitValue(hit);
        scalarDrag.moved = false;
        dragMode = DragMode::Scalar;
        break;
    case HitKind::BakeResolution:
        if (!bakeJob.active) {
            bakeResolution = hit.aux;
        }
        break;
    case HitKind::BakeMap:
        if (!bakeJob.active && hit.aux >= 0 && hit.aux < 6) {
            bakeMapEnabled[static_cast<size_t>(hit.aux)] =
                !bakeMapEnabled[static_cast<size_t>(hit.aux)];
        }
        break;
    case HitKind::BakeStart: {
        std::string error;
        if (!StartBakeInternal(&error) && !error.empty()) {
            SetToast(error);
        }
        break;
    }
    case HitKind::None:
    default:
        break;
    }
}

void MaterialEditor::Impl::UpdateEditInput(const UiInput& input) {
    cursor = editHit.rect.contains(input.mouseX, input.mouseY) ? CursorType::IBeam : CursorType::Arrow;
    if (input.mousePressed) {
        if (editHit.rect.contains(input.mouseX, input.mouseY)) {
            editText.SetCaret(editText.text.size());
            editError.clear();
            return;
        }
        (void)CommitTextEdit(false);
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelTextEdit();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER) ||
        ContainsKey(input, GLFW_KEY_TAB)) {
        (void)CommitTextEdit(true);
        return;
    }
    TextEditLimits limits;
    limits.maxBytes = 32;
    limits.maxCodepoints = 32;
    limits.tabToSpace = true;
    bool changed = TextEditHandleKeys(editText, input, limits);
    changed = TextEditHandleChars(editText, input, limits) || changed;
    if (changed) {
        editError.clear();
        editText.blinkStart = lastTime;
    }
}

void MaterialEditor::Impl::UpdateDragInput(const UiInput& input) {
    if (dragMode == DragMode::Pan) {
        panX = panDrag.startPanX + (input.mouseX - panDrag.startMouseX);
        panY = panDrag.startPanY + (input.mouseY - panDrag.startMouseY);
        cursor = CursorType::Hand;
        if (!input.mouseDownMiddle && !(panDrag.spaceHeld && input.mouseDown)) {
            dragMode = DragMode::None;
            panDrag = PanDragState{};
        }
        return;
    }
    if (dragMode == DragMode::Node) {
        GraphNode* node = FindNode(graph, nodeDrag.nodeId);
        if (!node || !input.mouseDown) {
            if (nodeDrag.moved) {
                const std::string title = node ? std::string(NodeInfo(node->type).title) : std::string("节点");
                if (dirty) {
                    SaveGraph();
                }
                CommitHistory("移动节点：" + title);
            }
            dragMode = DragMode::None;
            nodeDrag = NodeDragState{};
            return;
        }
        const float dx = input.mouseX - nodeDrag.lastMouseX;
        const float dy = input.mouseY - nodeDrag.lastMouseY;
        if (!nodeDrag.moved &&
            std::hypot(input.mouseX - (nodeDrag.lastMouseX), input.mouseY - (nodeDrag.lastMouseY)) > 0.01f) {
            // Threshold is evaluated from the press point stored as the drag
            // anchor; small hand jitter must not move the node.
            if (std::fabs(dx) + std::fabs(dy) >= std::max(1.5f, S(2.5f))) {
                nodeDrag.moved = true;
            }
        }
        if (nodeDrag.moved) {
            node->x += dx / std::max(scale * zoom, 0.01f);
            node->y += dy / std::max(scale * zoom, 0.01f);
            node->x = std::clamp(node->x, -4000.0f, 4000.0f);
            node->y = std::clamp(node->y, -4000.0f, 4000.0f);
            nodeDrag.lastMouseX = input.mouseX;
            nodeDrag.lastMouseY = input.mouseY;
            ++graphRevision;
            previewDirty = true;
            dirty = true;
        }
        cursor = CursorType::Hand;
        if (input.mouseReleased) {
            if (nodeDrag.moved) {
                const std::string title = std::string(NodeInfo(node->type).title);
                SaveGraph();
                CommitHistory("移动节点：" + title);
            }
            dragMode = DragMode::None;
            nodeDrag = NodeDragState{};
        }
        return;
    }
    if (dragMode == DragMode::Wire) {
        cursor = CursorType::Hand;
        if (input.mousePressedRight || ContainsKey(input, GLFW_KEY_ESCAPE)) {
            if (dirty) {
                SaveGraph();
            }
            CommitHistory("断开连接");
            wireDrag = WireDragState{};
            dragMode = DragMode::None;
            return;
        }
        if (input.mouseReleased) {
            FinishWireDrag(input);
        } else if (!input.mouseDown) {
            // Synthetic release without the down flag.
            if (wireDrag.active) {
                wireDrag = WireDragState{};
            }
            if (dirty) {
                SaveGraph();
            }
            CommitHistory("断开连接");
            dragMode = DragMode::None;
        }
        return;
    }
    if (dragMode == DragMode::Scalar) {
        cursor = CursorType::Hand;
        if (input.mouseDown) {
            const float dx = input.mouseX - scalarDrag.startMouseX;
            if (!scalarDrag.moved && std::fabs(dx) >= std::max(1.5f, S(2.5f))) {
                scalarDrag.moved = true;
            }
            if (scalarDrag.moved) {
                const float delta = dx / std::max(scale, 0.01f) * scalarDrag.hit.dragPerDip;
                const float next = std::clamp(scalarDrag.startValue + delta,
                                              scalarDrag.hit.minValue, scalarDrag.hit.maxValue);
                if (ApplyHitValue(scalarDrag.hit, next, 3)) {
                    ++graphRevision;
                    previewDirty = true;
                    dirty = true;
                }
            }
            return;
        }
        if (input.mouseReleased) {
            if (scalarDrag.moved) {
                const std::string label = HitHistoryLabel(scalarDrag.hit);
                SaveGraph();
                CommitHistory(label);
            } else {
                BeginTextEdit(scalarDrag.hit);
            }
            dragMode = DragMode::None;
            scalarDrag = ScalarDragState{};
            return;
        }
        if (scalarDrag.moved) {
            const std::string label = HitHistoryLabel(scalarDrag.hit);
            if (dirty) {
                SaveGraph();
            }
            CommitHistory(label);
        }
        dragMode = DragMode::None;
        scalarDrag = ScalarDragState{};
    }
}

void MaterialEditor::Impl::UpdatePointerHover(const UiInput& input) {
    hoverNodeId = -1;
    hoverPin = {};
    wireHoverPin = {};
    const bool insideBody = bodyRect.contains(input.mouseX, input.mouseY);
    if (!insideBody) {
        return;
    }
    if (canvasRect.contains(input.mouseX, input.mouseY)) {
        hoverPin = PinAt(input.mouseX, input.mouseY);
        if (!hoverPin.Valid()) {
            hoverNodeId = NodeAt(input.mouseX, input.mouseY);
        }
        cursor = (hoverPin.Valid() || hoverNodeId >= 0) ? CursorType::Hand : CursorType::Arrow;
        if (wireDrag.active) {
            wireHoverPin = PinAt(input.mouseX, input.mouseY);
        }
        return;
    }
    const Hit* hit = HitAt(input.mouseX, input.mouseY);
    if (hit) {
        cursor = (hit->kind == HitKind::Scalar || hit->kind == HitKind::RampPosition ||
                  hit->kind == HitKind::RampColor)
                     ? CursorType::Hand
                     : CursorType::Hand;
    }
}

// ---------------------------------------------------------------------------
// Baking (one texture map per UI frame so progress is visible)
// ---------------------------------------------------------------------------

std::filesystem::path MaterialEditor::Impl::BakeFilePathNative(int mapIndex) const {
    const std::string fileName = materialFileStem + "_" + kBakeMapSuffixes[mapIndex] + ".png";
    return bakeDir / platform::PathFromUtf8(fileName);
}

std::string MaterialEditor::Impl::BakeFilePath(int mapIndex) const {
    return platform::PathToUtf8(BakeFilePathNative(mapIndex));
}

bool MaterialEditor::Impl::StartBakeInternal(std::string* error) {
    auto fail = [&](const std::string& message) {
        bakeJob = BakeJob{};
        bakeJob.hasError = true;
        bakeJob.message = message;
        if (error) {
            *error = message;
        }
        return false;
    };
    if (bakeJob.active) {
        if (error) {
            error->clear();
        }
        return true;
    }
    if (error) {
        error->clear();
    }
    if (!hasDocument) {
        return fail("尚未打开材质");
    }
    std::vector<int> maps;
    for (int i = 0; i < 6; ++i) {
        if (bakeMapEnabled[static_cast<size_t>(i)]) {
            maps.push_back(i);
        }
    }
    if (maps.empty()) {
        return fail("请至少选择一张贴图");
    }
    if (projectRoot.empty()) {
        return fail("未打开项目目录，无法写入烘焙贴图");
    }
    EnsurePacked();
    if (!packedValid) {
        return fail("材质没有有效的输出节点");
    }
    if (!gpuImageError.empty()) {
        return fail("图片纹理不可用：" + gpuImageError);
    }
    std::error_code ec;
    std::filesystem::create_directories(bakeDir, ec);
    if (ec) {
        return fail("无法创建烘焙输出目录");
    }
    BakeJob job;
    job.active = true;
    job.maps = std::move(maps);
    job.resolution = bakeResolution;
    job.message = "正在准备 GPU 烘焙…";
    bakeJob = std::move(job);
    LogInfo("Material bake started: %s, %zu map(s), %d px", materialName.c_str(),
            bakeJob.maps.size(), bakeJob.resolution);
    return true;
}
