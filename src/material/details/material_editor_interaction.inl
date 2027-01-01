// Pin hit testing, inline editing, wiring, popups, shortcuts, input, and baking.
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
        CommitHistory(std::string(Tr("删除节点：")) + Tr(title.c_str()));
        SetToast(std::string(Tr("已删除：")) + Tr(title.c_str()));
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
                    SetToast(std::string(Tr("已连接 · ")) + Tr(NodeInfo(FindNode(graph, toNode)->type).title));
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
            CommitHistory(std::string(Tr("添加节点：")) + Tr(NodeInfo(type).title));
            SetToast(std::string(Tr("已添加：")) + Tr(NodeInfo(type).title));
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
            CommitHistory(std::string(Tr("修改参数：")) + Tr(paramLabel.c_str()) + " → " +
                          Tr(EnumLabel(popupEnumKind, popupValues[static_cast<size_t>(index)])));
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
                CommitHistory(std::string(Tr("复制节点：")) + Tr(NodeInfo(sourceType).title));
                SetToast(std::string(Tr("已复制：")) + Tr(NodeInfo(sourceType).title));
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
                CommitHistory(std::string(Tr("移动节点：")) + Tr(title.c_str()));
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
                CommitHistory(std::string(Tr("移动节点：")) + Tr(title.c_str()));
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
        return fail(std::string(Tr("图片纹理不可用：")) + gpuImageError);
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

bool MaterialEditor::Impl::AdvanceBakeOneMap(std::string* error) {
    if (error) {
        error->clear();
    }
    if (!bakeJob.active) {
        return !bakeJob.hasError;
    }
    auto fail = [&](const std::string& message) {
        bakeJob.active = false;
        bakeJob.hasError = true;
        bakeJob.hasResult = false;
        bakeJob.message = std::string(Tr("烘焙失败：")) + message;
        if (error) {
            *error = message;
        }
        LogWarn("Material bake failed: %s", message.c_str());
        return false;
    };
    if (bakeJob.next >= bakeJob.maps.size()) {
        bakeJob.active = false;
        bakeJob.hasResult = true;
        bakeJob.progress = 1.0f;
        bakeJob.message = std::string(Tr("已烘焙 ")) + std::to_string(bakeJob.maps.size()) +
                          Tr(" 张贴图 · ") + FormatMilliseconds(bakeJob.elapsedMs) + " ms";
        return true;
    }
    const int map = bakeJob.maps[bakeJob.next];
    const int resolution = bakeJob.resolution;
    const MaterialComputeMode mode = static_cast<MaterialComputeMode>(map + 1);
    const auto started = std::chrono::steady_clock::now();
    std::vector<Color> rgba;
    std::string gpuError;
    if (!EvaluateMaterialGpu(gpuNodes, gpuLinks, resolution, resolution, mode, surfaceNode,
                             bumpNode, rgba, &gpuError, &gpuImages)) {
        return fail(gpuError.empty() ? "Vulkan 计算不可用" : gpuError);
    }
    std::vector<unsigned char> rgb(static_cast<size_t>(resolution) * resolution * 3u);
    for (size_t i = 0; i < rgba.size(); ++i) {
        rgb[i * 3u] = rgba[i].r;
        rgb[i * 3u + 1u] = rgba[i].g;
        rgb[i * 3u + 2u] = rgba[i].b;
    }
    std::vector<unsigned char> png;
    png.reserve(static_cast<size_t>(resolution) * resolution / 3u);
    if (stbi_write_png_to_func(&PngWriteMemory, &png, resolution, resolution, 3, rgb.data(),
                               resolution * 3) == 0 ||
        png.empty()) {
        return fail("PNG 编码失败");
    }
    const std::filesystem::path path = BakeFilePathNative(map);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return fail(std::string(Tr("无法写入 ")) + platform::PathToUtf8(path));
    }
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    out.flush();
    if (!out) {
        return fail(std::string(Tr("写入贴图失败：")) + platform::PathToUtf8(path));
    }
    const auto finished = std::chrono::steady_clock::now();
    bakeJob.elapsedMs += std::chrono::duration<double, std::milli>(finished - started).count();
    bakeJob.files.push_back(platform::PathToUtf8(path));
    ++bakeJob.next;
    bakeJob.progress = static_cast<float>(bakeJob.next) / static_cast<float>(bakeJob.maps.size());
    LogInfo("Baked %s (%dx%d) -> %s", kBakeMapLabels[map], resolution, resolution,
            platform::PathToUtf8(path).c_str());
    if (bakeJob.next >= bakeJob.maps.size()) {
        bakeJob.active = false;
        bakeJob.hasResult = true;
        bakeJob.hasError = false;
        bakeJob.progress = 1.0f;
        bakeJob.message = std::string(Tr("已烘焙 ")) + std::to_string(bakeJob.maps.size()) +
                          Tr(" 张贴图 · ") + FormatMilliseconds(bakeJob.elapsedMs) + " ms";
    } else {
        bakeJob.message = std::string(Tr("正在烘焙 ")) + std::to_string(bakeJob.next + 1) +
                          " / " + std::to_string(bakeJob.maps.size()) + " · " +
                          Tr(kBakeMapLabels[map]) + Tr(" 完成");
    }
    return true;
}

bool MaterialEditor::Impl::Update(const UiInput& inputIn, const Rect& body) {
    const UiInput& input = inputIn;
    lastTime = static_cast<float>(input.time);
    mouseX = input.mouseX;
    mouseY = input.mouseY;
    UpdateLayout(body);
    EnsureLoaded();
    if (!hasDocument) {
        // Empty editor: no nodes, wires, inspector controls or bake actions are
        // reachable. Pointer / wheel / key events inside the body are swallowed
        // so they cannot leak to the panels or scene view underneath.
        cursor = CursorType::Arrow;
        hoverNodeId = -1;
        hoverPin = PinRef{};
        wireHoverPin = PinRef{};
        const bool insideEmptyBody = bodyRect.contains(mouseX, mouseY);
        return insideEmptyBody &&
               (input.mousePressed || input.mousePressedRight || input.mousePressedMiddle ||
                input.mouseReleased || std::fabs(input.scrollY) > 0.0001f ||
                !input.keys.empty());
    }
    if (packedValid && ImageInputsChanged()) {
        // The referenced PNG/JPG changed on disk: re-decode and refresh the preview.
        ++graphRevision;
        previewDirty = true;
    }
    if (bakeJob.active && bakeJob.next < bakeJob.maps.size()) {
        (void)AdvanceBakeOneMap(nullptr);
    }
    if (previewDirty) {
        EnsurePreview();
    }
    cursor = CursorType::Arrow;

    if (saveDialogOpen) {
        cursor = saveDialogInputRect.contains(mouseX, mouseY) ? CursorType::IBeam
                                                               : CursorType::Arrow;
        if (input.mousePressed) {
            if (saveDialogConfirmRect.w > 1.0f &&
                saveDialogConfirmRect.contains(mouseX, mouseY)) {
                (void)CommitSaveDialog(nullptr);
            } else if (saveDialogCancelRect.w > 1.0f &&
                       saveDialogCancelRect.contains(mouseX, mouseY)) {
                CancelSaveDialog();
            } else if (saveDialogInputRect.w > 1.0f &&
                       saveDialogInputRect.contains(mouseX, mouseY)) {
                saveDialogText.SetCaret(saveDialogText.text.size());
                saveDialogText.blinkStart = lastTime;
            } else if (!saveDialogRect.contains(mouseX, mouseY)) {
                CancelSaveDialog();
            }
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            CancelSaveDialog();
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            (void)CommitSaveDialog(nullptr);
            return true;
        }
        TextEditLimits limits;
        limits.maxBytes = 150;
        limits.maxCodepoints = 64;
        limits.tabToSpace = false;
        bool changed = TextEditHandleKeys(saveDialogText, input, limits);
        changed = TextEditHandleChars(saveDialogText, input, limits) || changed;
        if (changed) {
            saveDialogError.clear();
            saveDialogText.blinkStart = lastTime;
        }
        return true;
    }

    if (popupKind != PopupKind::None) {
        popupHover = -1;
        for (size_t i = 0; i < popupItems.size(); ++i) {
            if (popupItems[i].contains(mouseX, mouseY)) {
                popupHover = static_cast<int>(i);
                break;
            }
        }
        if (input.mousePressed || input.mousePressedRight) {
            if (input.mousePressed && popupHover >= 0) {
                ActivatePopupItem(popupHover);
            }
            popupKind = PopupKind::None;
            popupHover = -1;
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
            popupKind = PopupKind::None;
            popupHover = -1;
            return true;
        }
        if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
            if (popupHover >= 0) {
                ActivatePopupItem(popupHover);
                popupKind = PopupKind::None;
            }
            return true;
        }
        cursor = popupHover >= 0 ? CursorType::Hand : CursorType::Arrow;
        return false;
    }

    if (editing) {
        if (input.mousePressed) {
            const bool insideEdit = editHit.rect.contains(mouseX, mouseY);
            if (insideEdit) {
                UpdateEditInput(input);
                return true;
            }
            const bool wasInBody = bodyRect.contains(mouseX, mouseY);
            (void)CommitTextEdit(false);
            return wasInBody;
        }
        UpdateEditInput(input);
        return true;
    }

    if (dragMode != DragMode::None) {
        UpdateDragInput(input);
        if (dragMode == DragMode::Wire) {
            wireHoverPin = PinAt(mouseX, mouseY);
        }
        return true;
    }

    const bool insideBody = bodyRect.contains(mouseX, mouseY);
    const bool insideCanvas = canvasRect.contains(mouseX, mouseY);
    const bool insidePane = showRight && rightPaneRect.contains(mouseX, mouseY);

    if (insideCanvas) {
        if (input.mousePressedMiddle) {
            panDrag = {mouseX, mouseY, panX, panY, false};
            dragMode = DragMode::Pan;
            viewManual = true;
            cursor = CursorType::Hand;
            return true;
        }
        if (input.mousePressed && ContainsHeldKey(input, GLFW_KEY_SPACE)) {
            panDrag = {mouseX, mouseY, panX, panY, true};
            dragMode = DragMode::Pan;
            viewManual = true;
            cursor = CursorType::Hand;
            return true;
        }
        if (std::fabs(input.scrollY) > 0.0001f) {
            const Vec2 graphPoint = GraphFromScreen(mouseX, mouseY);
            const float newZoom =
                std::clamp(zoom * std::pow(1.12f, input.scrollY), kMinZoom, kMaxZoom);
            if (std::fabs(newZoom - zoom) > 0.00001f) {
                zoom = newZoom;
                panX = mouseX - canvasRect.x - graphPoint.x * zoom * scale;
                panY = mouseY - canvasRect.y - graphPoint.y * zoom * scale;
                viewManual = true;
            }
            return true;
        }
    } else if (insidePane && std::fabs(input.scrollY) > 0.0001f) {
        rightScroll -= input.scrollY * S(44.0f);
        ClampRightScroll();
        return true;
    }
    if (!insideBody) {
        UpdatePointerHover(input);
        bool handled = false;
        UpdateShortcuts(input, handled);
        return false;
    }

    if (input.mousePressedRight) {
        if (insideCanvas) {
            const int nodeId = NodeAt(mouseX, mouseY);
            if (nodeId >= 0) {
                SelectNode(nodeId);
            } else {
                OpenAddPopup(mouseX, mouseY, false);
            }
        }
        return true;
    }
    if (input.mousePressed) {
        Hit* hit = HitAt(mouseX, mouseY);
        if (hit) {
            HandleHitPress(*hit);
            return true;
        }
        if (insideCanvas) {
            const PinRef pin = PinAt(mouseX, mouseY);
            if (pin.Valid()) {
                BeginWireDrag(pin);
                return true;
            }
            const int nodeId = NodeAt(mouseX, mouseY);
            if (nodeId >= 0) {
                const bool changed = selectedNodeId != nodeId;
                SelectNode(nodeId);
                if (changed) {
                    rightScroll = 0.0f;
                }
                nodeDrag = {nodeId, mouseX, mouseY, false};
                dragMode = DragMode::Node;
                cursor = CursorType::Hand;
                return true;
            }
            const int link = LinkAt(mouseX, mouseY);
            if (link >= 0) {
                selectedLink = link;
                selectedNodeId = -1;
                return true;
            }
            selectedLink = -1;
            selectedNodeId = -1;
            return true;
        }
        return true;
    }
    if (input.mouseReleased) {
        UpdatePointerHover(input);
        return false;
    }

    UpdatePointerHover(input);
    bool handled = false;
    UpdateShortcuts(input, handled);
    return handled;
}

// ---------------------------------------------------------------------------
// Drawing primitives and palette helpers
// ---------------------------------------------------------------------------
