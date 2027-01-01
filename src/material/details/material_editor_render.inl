// Material editor rendering: nodes, wires, canvas, preview, inspector, bake, and dialogs.
Color MaterialEditor::Impl::PinColor(PinKind kind) const {
    switch (kind) {
    case PinKind::Color:
        return palette.wireColor;
    case PinKind::Vector:
        return palette.wireVector;
    case PinKind::Shader:
        return palette.wireShader;
    case PinKind::Float:
    default:
        return palette.wireFloat;
    }
}

Color MaterialEditor::Impl::WireColorFor(PinKind kind, bool selected) const {
    return selected ? palette.wireSelected : PinColor(kind);
}

void MaterialEditor::Impl::DrawCard(DrawList& dl, const Rect& rect, float radius) {
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    const float shadow = palette.dark ? S(4.0f) : S(2.0f);
    dl.AddRoundedRect({rect.x, rect.y + shadow, rect.w, rect.h}, radius, palette.cardShadow);
    dl.AddRoundedRect(rect, radius, palette.cardBg);
    dl.AddRoundedRectOutline(rect, radius, std::max(1.0f, S(1.0f)), palette.cardBorder);
}

void MaterialEditor::Impl::DrawButton(DrawList& dl, const Rect& rect, const std::string& label,
                                      Color bg, Color bgHover, Color border, Color textColor,
                                      bool hovered, bool bold) {
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    const float radius = S(8.0f);
    dl.AddRoundedRect(rect, radius, hovered ? bgHover : bg);
    if (border.a > 0) {
        dl.AddRoundedRectOutline(rect, radius, std::max(1.0f, S(1.0f)), border);
    }
    const int face = bold ? kFaceBold : kFaceRegular;
    const int px = Px(12.0f);
    const float width = fonts.Measure(label, face, px);
    dl.AddText(fonts, rect.x + (rect.w - width) * 0.5f, Baseline(rect, face, px), label, face, px,
               textColor);
}

void MaterialEditor::Impl::DrawFieldBox(DrawList& dl, const Rect& rect, bool hovered, bool focused,
                                        float normalized, Color fillTint) {
    const float radius = S(6.0f);
    dl.AddRoundedRect(rect, radius, hovered || focused ? palette.inputHover : palette.inputBg);
    const float t = std::clamp(normalized, 0.0f, 1.0f);
    if (t > 0.008f && rect.w > S(6.0f)) {
        const float fillW = std::max(S(3.0f), (rect.w - S(2.0f)) * t);
        fillTint.a = palette.dark ? 58 : 38;
        dl.AddRoundedRect({rect.x + S(1.0f), rect.y + S(1.0f), fillW, rect.h - S(2.0f)},
                          std::max(1.0f, radius - S(1.0f)), fillTint);
    }
    const Color border = focused ? palette.accent
                                 : (hovered ? palette.inputHoverBorder : palette.inputBorder);
    const float thickness = focused ? std::max(1.5f, S(1.6f)) : std::max(1.0f, S(1.0f));
    dl.AddRoundedRectOutline(rect, radius, thickness, border);
}

float MaterialEditor::Impl::DrawWrappedText(DrawList& dl, const std::string& text, float x, float top,
                                            float maxWidth, int face, int pixelSize, Color color,
                                            float lineGap) {
    if (text.empty()) {
        return top;
    }
    const char* mapped = TranslateUiText(text.c_str());
    const std::string source = mapped != text.c_str() ? std::string(mapped) : text;
    std::vector<std::string> lines;
    std::string current;
    size_t index = 0;
    while (index < source.size()) {
        const size_t next = Utf8NextIndex(source, index);
        const std::string glyph = source.substr(index, next - index);
        index = next;
        if (glyph == "\n") {
            lines.push_back(current);
            current.clear();
            continue;
        }
        const std::string candidate = current + glyph;
        if (!current.empty() && fonts.Measure(candidate, face, pixelSize) > maxWidth) {
            lines.push_back(current);
            current = glyph;
        } else {
            current = candidate;
        }
    }
    if (!current.empty() || lines.empty()) {
        lines.push_back(current);
    }
    const float lineHeight = fonts.LineHeight(face, pixelSize) + lineGap;
    float y = top;
    for (const std::string& line : lines) {
        dl.AddText(fonts, x, y + fonts.Ascent(face, pixelSize), line, face, pixelSize, color);
        y += lineHeight;
    }
    return y;
}

void MaterialEditor::Impl::DrawSmallIconChevron(DrawList& dl, Vec2 center, Color color) {
    const float w = S(3.6f);
    const float h = S(2.0f);
    const float thick = std::max(1.2f, S(1.4f));
    dl.AddLine({center.x - w, center.y - h}, {center.x, center.y + h}, thick, color);
    dl.AddLine({center.x, center.y + h}, {center.x + w, center.y - h}, thick, color);
}

void MaterialEditor::Impl::DrawSmallIconClose(DrawList& dl, Vec2 center, float size, Color color) {
    const float s = size * 0.5f;
    const float thick = std::max(1.2f, S(1.4f));
    dl.AddLine({center.x - s, center.y - s}, {center.x + s, center.y + s}, thick, color);
    dl.AddLine({center.x + s, center.y - s}, {center.x - s, center.y + s}, thick, color);
}

void MaterialEditor::Impl::DrawSmallIconCheck(DrawList& dl, const Rect& box, Color color) {
    const float thick = std::max(1.4f, S(1.8f));
    dl.AddLine({box.x + box.w * 0.22f, box.y + box.h * 0.52f},
               {box.x + box.w * 0.43f, box.y + box.h * 0.73f}, thick, color);
    dl.AddLine({box.x + box.w * 0.43f, box.y + box.h * 0.73f},
               {box.x + box.w * 0.80f, box.y + box.h * 0.28f}, thick, color);
}

void MaterialEditor::Impl::DrawNodeGlyph(DrawList& dl, const Rect& box, Color color) {
    const float thick = std::max(1.1f, S(1.25f));
    const Vec2 a{box.x + box.w * 0.22f, box.y + box.h * 0.30f};
    const Vec2 b{box.x + box.w * 0.78f, box.y + box.h * 0.24f};
    const Vec2 c{box.x + box.w * 0.50f, box.y + box.h * 0.76f};
    dl.AddLine(a, b, thick, color);
    dl.AddLine(a, c, thick, color);
    dl.AddCircle(a, S(2.1f), color, 12);
    dl.AddCircle(b, S(2.1f), color, 12);
    dl.AddCircle(c, S(2.1f), color, 12);
}

void MaterialEditor::Impl::DrawToolbarButton(DrawList& dl, const Rect& rect,
                                             const std::string& label, HitKind kind, int style) {
    if (rect.w <= S(24.0f) || rect.h <= 2.0f) {
        return;
    }
    const bool enabled = hasDocument;
    const bool hovered =
        enabled && rect.contains(mouseX, mouseY) && popupKind == PopupKind::None;
    if (!enabled) {
        DrawButton(dl, rect, label, palette.inputBg, palette.inputBg, palette.inputBorder,
                   WithAlpha(palette.textMuted, 150), false, style != 1);
        return;
    }
    if (style == 2) {
        const Color bg = rightTab == 1 ? palette.accent : Mix(palette.accent, palette.toolbarBg, 0.06f);
        DrawButton(dl, rect, label, bg, palette.accentHover, WithAlpha(palette.accentHover, 180),
                   palette.accentText, hovered, true);
    } else if (style == 0) {
        const Color bg = Mix(palette.toolbarBg, palette.accent, palette.dark ? 0.16f : 0.09f);
        const Color hoverBg = Mix(palette.toolbarBg, palette.accent, palette.dark ? 0.25f : 0.16f);
        DrawButton(dl, rect, label, bg, hoverBg, WithAlpha(palette.accent, 115),
                   palette.accentSoftText, hovered, true);
    } else {
        const Color bg = hovered ? palette.inputHover : Color{0, 0, 0, 0};
        DrawButton(dl, rect, label, bg, palette.inputHover, WithAlpha(palette.inputBorder, 190),
                   hovered ? palette.text : palette.textDim, hovered, false);
    }
    Hit hit;
    hit.kind = kind;
    hit.rect = rect;
    AddHit(hit);
}

// ---------------------------------------------------------------------------
// Canvas: wires and Blender-style nodes
// ---------------------------------------------------------------------------

void MaterialEditor::Impl::DrawWire(DrawList& dl, Vec2 from, Vec2 to, Color color, bool selected) {
    const std::vector<Vec2> points = WireCurve(from, to);
    if (points.size() < 2) {
        return;
    }
    const float base = std::max(1.7f, S(2.5f) * std::min(zoom, 1.1f));
    Color shadowColor{0, 0, 0, static_cast<uint8_t>(palette.dark ? 105 : 34)};
    if (!palette.dark) {
        shadowColor = {0x1A, 0x2C, 0x44, 34};
    }
    dl.AddPolyline(points.data(), static_cast<int>(points.size()),
                   base + (selected ? S(2.2f) : S(1.2f)), shadowColor, false);
    if (selected) {
        dl.AddPolyline(points.data(), static_cast<int>(points.size()), base + S(5.0f),
                       WithAlpha(palette.copper, palette.dark ? 55 : 44), false);
    }
    dl.AddPolyline(points.data(), static_cast<int>(points.size()), selected ? base + S(0.5f) : base,
                   color, false);
}

void MaterialEditor::Impl::DrawNodes(DrawList& dl) {
    for (const GraphNode& node : graph.nodes) {
        DrawNode(dl, node);
    }
}

void MaterialEditor::Impl::DrawNode(DrawList& dl, const GraphNode& node) {
    const Rect r = NodeScreenRect(node);
    if (r.w <= 2.0f || r.h <= 2.0f) {
        return;
    }
    const NodeDesc& info = NodeInfo(node.type);
    const float gs = scale * zoom;
    const bool selected = node.id == selectedNodeId;
    const bool hovered = node.id == hoverNodeId && dragMode != DragMode::Pan;
    const float radius = std::max(4.0f, S(9.0f) * zoom);
    dl.AddRoundedRect({r.x, r.y + std::max(2.0f, S(4.0f) * zoom), r.w, r.h}, radius,
                      palette.nodeShadow);
    const Color border = selected ? palette.copper
                                  : (hovered ? Mix(palette.nodeBorder, palette.text, 0.32f)
                                             : palette.nodeBorder);
    const float thick = selected ? std::max(1.8f, S(1.8f) * zoom)
                                 : std::max(1.1f, S(1.2f) * zoom);
    dl.AddRoundedRect(r, radius, border);
    const Rect inner = r.inset(thick);
    const float innerRadius = std::max(1.0f, radius - thick);
    dl.AddRoundedRect(inner, innerRadius, palette.nodeBody);

    const float headerH = kNodeHeaderDip * gs;
    const Rect headerRect{inner.x, inner.y, inner.w, headerH};
    const Color headerFill = hovered ? Mix(info.header, Hex(0xFFFFFF), palette.dark ? 0.075f : 0.03f)
                                     : info.header;
    dl.AddRoundedRect(headerRect, innerRadius, headerFill);
    // Square off only the lower header corners; the top follows the node radius.
    dl.AddRect({headerRect.x, headerRect.bottom() - innerRadius, headerRect.w, innerRadius},
               headerFill);
    dl.AddRect({headerRect.x + innerRadius, headerRect.bottom() - std::max(1.0f, S(1.0f)),
                headerRect.w - innerRadius * 2.0f, std::max(1.0f, S(1.0f))},
               WithAlpha(Hex(0x000000), palette.dark ? 38 : 22));
    const int titlePx = std::max(9, static_cast<int>(std::lround(13.0f * gs)));
    dl.AddTextEllipsized(fonts, headerRect.x + 13.0f * gs, Baseline(headerRect, kFaceBold, titlePx),
                         info.title, kFaceBold, titlePx, palette.nodeTitle,
                         std::max(0.0f, headerRect.w - 24.0f * gs));

    const int pinPx = std::max(9, static_cast<int>(std::lround(11.3f * gs)));
    const float labelInset = 13.0f * gs;
    const float pinR = std::max(3.0f, 4.2f * gs);
    auto drawPin = [&](int pin, bool output) {
        const NodeDesc& owner = info;
        const PinDesc& desc = output ? owner.outputs[pin] : owner.inputs[pin];
        const Vec2 center = PinCenterScreen(node, output, pin);
        const Color color = PinColor(desc.kind);
        const bool isHover = hoverPin.Valid() && hoverPin.nodeId == node.id &&
                             hoverPin.output == output && hoverPin.pin == pin;
        const bool isWireHover = wireDrag.active && wireHoverPin.Valid() &&
                                 wireHoverPin.nodeId == node.id &&
                                 wireHoverPin.output == output && wireHoverPin.pin == pin;
        const PinRef thisPin{node.id, output, pin};
        const bool candidate = wireDrag.active && WireCandidate(thisPin);
        if (candidate) {
            dl.AddRing(center, pinR * 2.15f, pinR * 1.38f,
                       WithAlpha(palette.copper, isWireHover ? 235 : (palette.dark ? 125 : 145)), 24);
        }
        if (isHover || isWireHover) {
            dl.AddCircle(center, pinR * 2.25f, WithAlpha(palette.copper, 72), 24);
        }
        if (output) {
            dl.AddCircle(center, pinR, color, 24);
            dl.AddCircle(center, pinR * 0.36f, WithAlpha(palette.nodeBody, palette.dark ? 185 : 120), 14);
        } else {
            const bool connected = LinkAtInput(graph, node.id, pin) >= 0;
            if (connected) {
                dl.AddCircle(center, pinR, color, 24);
                dl.AddCircle(center, pinR * 0.36f, WithAlpha(palette.nodeBody, palette.dark ? 125 : 80), 14);
            } else {
                dl.AddCircle(center, pinR * 1.08f, color, 24);
                dl.AddCircle(center, pinR * 0.50f, palette.nodeBody, 18);
            }
        }
    };
    for (int pin = 0; pin < info.inputCount; ++pin) {
        const float cy = r.y + (kNodeHeaderDip + 23.0f + static_cast<float>(pin) * kNodePinSpacingDip) * gs;
        const float baseline = cy + (fonts.Ascent(kFaceRegular, pinPx) -
                                     fonts.Descent(kFaceRegular, pinPx)) * 0.5f;
        dl.AddTextEllipsized(fonts, r.x + labelInset, baseline, info.inputs[pin].name, kFaceRegular,
                             pinPx, palette.nodeText,
                             std::max(0.0f, r.w - labelInset * 2.0f - fonts.Measure("返回", kFaceRegular, pinPx)));
    }
    for (int pin = 0; pin < info.outputCount; ++pin) {
        const float cy = r.y + (kNodeHeaderDip + 23.0f + static_cast<float>(pin) * kNodePinSpacingDip) * gs;
        const float baseline = cy + (fonts.Ascent(kFaceRegular, pinPx) -
                                     fonts.Descent(kFaceRegular, pinPx)) * 0.5f;
        const float width = fonts.Measure(info.outputs[pin].name, kFaceRegular, pinPx);
        dl.AddText(fonts, r.right() - labelInset - width, baseline, info.outputs[pin].name,
                   kFaceRegular, pinPx, palette.nodeText);
    }
    for (int pin = 0; pin < info.inputCount; ++pin) {
        drawPin(pin, false);
    }
    for (int pin = 0; pin < info.outputCount; ++pin) {
        drawPin(pin, true);
    }
}

void MaterialEditor::Impl::DrawCanvas(DrawList& dl) {
    if (canvasRect.w <= 1.0f || canvasRect.h <= 1.0f) {
        return;
    }
    dl.SetScissor(canvasRect);
    const int gradientBands = 24;
    for (int i = 0; i < gradientBands; ++i) {
        const float t0 = static_cast<float>(i) / static_cast<float>(gradientBands);
        const float y0 = canvasRect.y + canvasRect.h * t0;
        const float y1 = canvasRect.y + canvasRect.h * static_cast<float>(i + 1) / static_cast<float>(gradientBands);
        dl.AddRect({canvasRect.x, y0, canvasRect.w, y1 - y0 + 0.5f},
                   Mix(palette.canvasTop, palette.canvasBottom, t0));
    }
    // Dot blueprint grid, anchored to the visible graph transform.
    const float spacing = std::max(S(8.0f), S(28.0f) * zoom);
    const float radius = std::max(0.85f, S(1.05f) * std::min(1.0f, zoom + 0.05f));
    const float startX = canvasRect.x + PositiveModulo(panX, spacing);
    const float startY = canvasRect.y + PositiveModulo(panY, spacing);
    int col = 0;
    for (float x = startX; x < canvasRect.right(); x += spacing, ++col) {
        int row = 0;
        for (float y = startY; y < canvasRect.bottom(); y += spacing, ++row) {
            const bool major = (col % 4 == 0) && (row % 4 == 0);
            dl.AddCircle({x, y}, major ? radius * 1.38f : radius,
                         major ? palette.dotMajor : palette.dot, 8);
        }
    }

    // Dependencies first: wires underneath nodes.
    for (size_t i = 0; i < graph.links.size(); ++i) {
        const GraphLink& link = graph.links[i];
        const GraphNode* fromNode = FindNode(graph, link.fromNode);
        const GraphNode* toNode = FindNode(graph, link.toNode);
        if (!fromNode || !toNode) {
            continue;
        }
        const NodeDesc& fromInfo = NodeInfo(fromNode->type);
        if (link.fromPin < 0 || link.fromPin >= fromInfo.outputCount) {
            continue;
        }
        const PinKind kind = fromInfo.outputs[link.fromPin].kind;
        DrawWire(dl, PinCenterScreen(*fromNode, true, link.fromPin),
                 PinCenterScreen(*toNode, false, link.toPin),
                 WireColorFor(kind, static_cast<int>(i) == selectedLink),
                 static_cast<int>(i) == selectedLink);
    }
    if (dragMode == DragMode::Wire && wireDrag.active) {
        const GraphNode* origin = FindNode(graph, wireDrag.nodeId);
        if (origin) {
            const NodeDesc& originInfo = NodeInfo(origin->type);
            PinKind kind = PinKind::Float;
            Vec2 from{};
            Vec2 to{mouseX, mouseY};
            if (wireDrag.fromOutput) {
                if (wireDrag.pin >= 0 && wireDrag.pin < originInfo.outputCount) {
                    kind = originInfo.outputs[wireDrag.pin].kind;
                }
                from = PinCenterScreen(*origin, true, wireDrag.pin);
            } else {
                if (wireDrag.pin >= 0 && wireDrag.pin < originInfo.inputCount) {
                    kind = originInfo.inputs[wireDrag.pin].kind;
                }
                from = PinCenterScreen(*origin, false, wireDrag.pin);
                std::swap(from, to);
            }
            DrawWire(dl, from, to, WithAlpha(PinColor(kind), 225), false);
            dl.AddCircle({mouseX, mouseY}, std::max(3.2f, S(4.2f) * zoom), PinColor(kind), 18);
        }
    }
    DrawNodes(dl);
    if (!hasDocument) {
        // Centred empty state over the blueprint dots. The title bar itself is
        // owned by the workspace and is the drop / double-click target for
        // opening an .imaterial document.
        const int titlePx = Px(18.0f);
        const int hintPx = Px(12.0f);
        const std::string title = "尚未打开材质";
        const std::string hint = "双击标题栏选择 .imaterial 文件，或将材质文件拖到标题栏";
        const float titleW = fonts.Measure(title, kFaceBold, titlePx);
        const float hintW = fonts.Measure(hint, kFaceRegular, hintPx);
        const float titleH = S(28.0f);
        const float hintH = S(20.0f);
        const float top = canvasRect.y + std::max(0.0f, (canvasRect.h - titleH - hintH) * 0.5f);
        const Rect titleRect{canvasRect.x + std::max(S(12.0f), (canvasRect.w - titleW) * 0.5f),
                             top, std::max(0.0f, canvasRect.w - S(24.0f)), titleH};
        const Rect hintRect{canvasRect.x + std::max(S(12.0f), (canvasRect.w - hintW) * 0.5f),
                            top + titleH, std::max(0.0f, canvasRect.w - S(24.0f)), hintH};
        dl.AddTextEllipsized(fonts, titleRect.x, Baseline(titleRect, kFaceBold, titlePx), title,
                             kFaceBold, titlePx, palette.text, titleRect.w);
        dl.AddTextEllipsized(fonts, hintRect.x, Baseline(hintRect, kFaceRegular, hintPx), hint,
                             kFaceRegular, hintPx, palette.textMuted, hintRect.w);
    }
    dl.ResetScissor();
}

void MaterialEditor::Impl::DrawToolbar(DrawList& dl) {
    dl.AddRect(toolbarRect, palette.toolbarBg);
    const float line = std::max(1.0f, S(1.0f));
    dl.AddRect({toolbarRect.x, toolbarRect.bottom() - line, toolbarRect.w, line},
               palette.toolbarBorder);

    // Material orb: a copper-glazed coin.
    const Vec2 orb = materialOrbRect.center();
    const float orbR = materialOrbRect.w * 0.5f;
    dl.AddCircle({orb.x, orb.y + S(1.2f)}, orbR, Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 90 : 24)}, 32);
    dl.AddCircle(orb, orbR, Hex(0xC87538), 32);
    dl.AddCircle({orb.x - orbR * 0.16f, orb.y + orbR * 0.10f}, orbR * 0.62f, Hex(0x1B7775), 28);
    dl.AddCircle({orb.x - orbR * 0.34f, orb.y - orbR * 0.35f}, orbR * 0.22f,
                 WithAlpha(Hex(0xFFF3E0), palette.dark ? 120 : 95), 20);
    dl.AddRing(orb, orbR, orbR - std::max(1.0f, S(1.3f)), WithAlpha(palette.copper, 185), 36);

    const int titlePx = Px(14.0f);
    dl.AddText(fonts, titleRect.x, Baseline(titleRect, kFaceBold, titlePx), materialName, kFaceBold,
               titlePx, palette.text);
    if (hasDocument && pillRect.w > 2.0f) {
        const float pillR = pillRect.h * 0.5f;
        dl.AddRoundedRect(pillRect, pillR, WithAlpha(palette.accent, palette.dark ? 34 : 22));
        dl.AddRoundedRectOutline(pillRect, pillR, std::max(1.0f, S(1.0f)),
                                 WithAlpha(palette.accent, palette.dark ? 95 : 75));
        const int pillPx = Px(10.5f);
        const float pillTextW = fonts.Measure("主材质", kFaceRegular, pillPx);
        dl.AddText(fonts, pillRect.x + (pillRect.w - pillTextW) * 0.5f,
                   Baseline(pillRect, kFaceRegular, pillPx), "主材质", kFaceRegular, pillPx,
                   palette.accentSoftText);
    }
    DrawToolbarButton(dl, addButtonRect, "+ 添加节点", HitKind::ToolbarAdd, 0);
    DrawToolbarButton(dl, fitButtonRect, "适应画布", HitKind::ToolbarFit, 1);
    DrawToolbarButton(dl, bakeButtonRect, "烘焙贴图", HitKind::ToolbarBake, 2);
}

// ---------------------------------------------------------------------------
// Right column: live GPU preview, inspector tabs and bake settings
// ---------------------------------------------------------------------------

void MaterialEditor::Impl::DrawPreviewCard(DrawList& dl) {
    DrawCard(dl, previewCardRect, S(14.0f));
    const float inset = S(14.0f);
    const Rect inner = previewCardRect.inset(inset);
    const Rect header{inner.x, inner.y, inner.w, S(22.0f)};
    const Color stateColor = !hasDocument ? palette.textMuted
                                          : (previewAvailable
                                                 ? palette.success
                                                 : (previewError.empty() ? palette.warning
                                                                         : palette.danger));
    dl.AddCircle({header.x + S(4.0f), header.y + header.h * 0.5f}, S(3.5f), stateColor, 18);
    const int headerPx = Px(13.0f);
    dl.AddText(fonts, header.x + S(14.0f), Baseline(header, kFaceBold, headerPx), "实时预览",
               kFaceBold, headerPx, palette.text);
    const int pillPx = Px(10.0f);
    const std::string pillText = !hasDocument ? "未打开"
                                              : (previewAvailable ? "GPU 实时" : "GPU 不可用");
    const float pillW = fonts.Measure(pillText, kFaceBold, pillPx) + S(24.0f);
    const float pillH = S(21.0f);
    const Rect pill{header.right() - pillW, header.y + (header.h - pillH) * 0.5f, pillW, pillH};
    dl.AddRoundedRect(pill, pillH * 0.5f, WithAlpha(stateColor, palette.dark ? 26 : 18));
    dl.AddRoundedRectOutline(pill, pillH * 0.5f, std::max(1.0f, S(1.0f)), WithAlpha(stateColor, 100));
    dl.AddCircle({pill.x + S(10.0f), pill.center().y}, S(2.5f), stateColor, 14);
    dl.AddText(fonts, pill.x + S(17.0f), Baseline(pill, kFaceBold, pillPx), pillText, kFaceBold,
               pillPx, stateColor);

    const Rect image = previewImageRect;
    if (image.w > 2.0f && image.h > 2.0f) {
        const float frameRadius = S(12.0f);
        const float shadowY = S(3.0f);
        dl.AddRoundedRect({image.x, image.y + shadowY, image.w, image.h}, frameRadius,
                          Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 105 : 28)});
        if (!hasDocument) {
            dl.AddRoundedRect(image, frameRadius, Hex(0x0A1018));
            const int centerPx = Px(12.0f);
            const std::string centerTitle = "尚未打开材质";
            const float centerW = fonts.Measure(centerTitle, kFaceBold, centerPx);
            dl.AddText(fonts, image.x + (image.w - centerW) * 0.5f,
                       image.y + image.h * 0.5f - S(6.0f), centerTitle, kFaceBold, centerPx,
                       Hex(0xB9C6D8));
            const int hintPx = Px(10.5f);
            const std::string hint = "打开材质后显示实时预览";
            const float hintW = fonts.Measure(hint, kFaceRegular, hintPx);
            dl.AddText(fonts, image.x + (image.w - hintW) * 0.5f,
                       image.y + image.h * 0.5f + S(12.0f), hint, kFaceRegular, hintPx,
                       Hex(0x7F8FA8));
        } else if (previewAvailable && !previewPixels.empty()) {
            // The UI renderer samples bitmaps without alpha blending, so round
            // the studio preview by masking its corner pixels to the card.
            std::vector<Color> roundedPixels = previewPixels;
            const float rpx = std::max(0.0f, frameRadius * static_cast<float>(kPreviewPixelW) /
                                                 std::max(1.0f, image.w));
            const float w = static_cast<float>(kPreviewPixelW);
            const float h = static_cast<float>(kPreviewPixelH);
            for (int py = 0; py < kPreviewPixelH; ++py) {
                for (int px = 0; px < kPreviewPixelW; ++px) {
                    const float cx = static_cast<float>(px) + 0.5f;
                    const float cy = static_cast<float>(py) + 0.5f;
                    float ox = -1.0f;
                    float oy = -1.0f;
                    if (cx < rpx && cy < rpx) {
                        ox = rpx;
                        oy = rpx;
                    } else if (cx > w - rpx && cy < rpx) {
                        ox = w - rpx;
                        oy = rpx;
                    } else if (cx < rpx && cy > h - rpx) {
                        ox = rpx;
                        oy = h - rpx;
                    } else if (cx > w - rpx && cy > h - rpx) {
                        ox = w - rpx;
                        oy = h - rpx;
                    }
                    if (ox >= 0.0f) {
                        const float dx = cx - ox;
                        const float dy = cy - oy;
                        if (dx * dx + dy * dy > rpx * rpx) {
                            roundedPixels[static_cast<size_t>(py) * kPreviewPixelW + px] =
                                palette.cardBg;
                            roundedPixels[static_cast<size_t>(py) * kPreviewPixelW + px].a = 255;
                        }
                    }
                }
            }
            dl.AddImage(image, kPreviewPixelW, kPreviewPixelH, roundedPixels.data());
        } else {
            dl.AddRoundedRect(image, frameRadius, Hex(0x0A1018));
            const int centerPx = Px(12.0f);
            const std::string centerTitle =
                previewError.empty() ? "正在编译 GPU 计算管线…" : "GPU 预览不可用";
            const float centerW = fonts.Measure(centerTitle, kFaceBold, centerPx);
            dl.AddText(fonts, image.x + (image.w - centerW) * 0.5f,
                       image.y + image.h * 0.5f - S(6.0f), centerTitle, kFaceBold, centerPx,
                       previewError.empty() ? Hex(0xB9C6D8) : Hex(0xFFD1CC));
            if (!previewError.empty()) {
                const int errorPx = Px(10.5f);
                dl.AddTextEllipsized(fonts, image.x + S(18.0f),
                                     image.y + image.h * 0.5f + S(14.0f), previewError,
                                     kFaceRegular, errorPx, Hex(0xFF9A93),
                                     std::max(0.0f, image.w - S(36.0f)));
            }
        }
        dl.AddRoundedRectOutline(image, frameRadius, std::max(1.0f, S(1.1f)), palette.previewFrame);
        // A subtle glassy highlight along the upper rim of the image.
        dl.AddLine({image.x + frameRadius, image.y + S(1.3f)},
                   {image.right() - frameRadius, image.y + S(1.3f)}, std::max(1.0f, S(1.0f)),
                   WithAlpha(Hex(0xFFFFFF), palette.dark ? 24 : 75));
    }
    const float footerTop = image.bottom() + S(9.0f);
    const Rect footer{inner.x, footerTop, inner.w, S(18.0f)};
    const int footerPx = Px(10.5f);
    std::string leftText;
    Color leftColor = palette.textMuted;
    if (!hasDocument) {
        leftText = "等待打开材质文件";
        leftColor = palette.textMuted;
    } else if (previewAvailable) {
        leftText = "Vulkan Compute · " + FormatMilliseconds(previewMs) + " ms";
        leftColor = palette.successText;
        if (!gpuImageError.empty()) {
            leftText = "图片纹理异常 · 请检查图片节点";
            leftColor = palette.danger;
        }
    } else if (!previewError.empty()) {
        leftText = "实时计算不可用";
        leftColor = palette.danger;
    } else {
        leftText = "正在准备实时预览…";
    }
    const std::string rightText = hasDocument ? "640 × 400" : "";
    const float rightW = fonts.Measure(rightText, kFaceRegular, footerPx);
    const float leftMax = std::max(0.0f, footer.w - rightW - S(10.0f));
    dl.AddTextEllipsized(fonts, footer.x, Baseline(footer, kFaceRegular, footerPx), leftText,
                         kFaceRegular, footerPx, leftColor, leftMax);
    dl.AddText(fonts, footer.right() - rightW, Baseline(footer, kFaceRegular, footerPx), rightText,
               kFaceRegular, footerPx, palette.textMuted);
}

void MaterialEditor::Impl::DrawBottomTabs(DrawList& dl) {
    DrawCard(dl, bottomCardRect, S(14.0f));
    const struct TabSpec {
        Rect rect;
        const char* label;
        int index;
        HitKind kind;
    } tabs[2] = {{tabNodeRect, "节点属性", 0, HitKind::TabInspector},
                 {tabBakeRect, "烘焙", 1, HitKind::TabBake}};
    const int px = Px(12.5f);
    for (const TabSpec& tab : tabs) {
        if (tab.rect.w <= 1.0f) {
            continue;
        }
        const bool active = rightTab == tab.index;
        const bool hovered = hasDocument && tab.rect.contains(mouseX, mouseY) &&
                             popupKind == PopupKind::None;
        if (hovered && !active) {
            dl.AddRoundedRect(tab.rect.inset(S(2.0f)), S(7.0f), WithAlpha(palette.accent, palette.dark ? 24 : 16));
        }
        if (hasDocument) {
            Hit hit;
            hit.kind = tab.kind;
            hit.rect = tab.rect;
            AddHit(hit);
        }
    }
    const float separatorY = bottomCardRect.y + S(kBottomTabHeightDip) - std::max(1.0f, S(1.0f));
    dl.AddRect({bottomCardRect.x + S(12.0f), separatorY, bottomCardRect.w - S(24.0f),
                std::max(1.0f, S(1.0f))},
               palette.separator);
    for (const TabSpec& tab : tabs) {
        if (tab.rect.w <= 1.0f) {
            continue;
        }
        const bool active = rightTab == tab.index;
        const int face = active ? kFaceBold : kFaceRegular;
        const float width = fonts.Measure(tab.label, face, px);
        dl.AddText(fonts, tab.rect.x + (tab.rect.w - width) * 0.5f, Baseline(tab.rect, face, px),
                   tab.label, face, px, active ? palette.text : palette.textDim);
        if (active) {
            const float underlineW = std::min(tab.rect.w - S(24.0f), width + S(10.0f));
            dl.AddRoundedRect({tab.rect.x + (tab.rect.w - underlineW) * 0.5f,
                               separatorY - S(2.0f), underlineW, std::max(2.2f, S(2.5f))},
                              S(1.25f), palette.accent);
        }
    }
}

void MaterialEditor::Impl::DrawInspector(DrawList& dl) {
    inspectorHits.clear();
    inspectorImageDropRect = {};
    const Rect view = inspectorViewRect;
    if (view.w <= 2.0f || view.h <= 2.0f) {
        return;
    }
    dl.SetScissor(view);
    const GraphNode* constNode = FindNode(graph, selectedNodeId);
    if (!constNode) {
        const float cx = view.center().x;
        const float cy = view.y + std::min(view.h * 0.38f, S(86.0f));
        const Rect badge{cx - S(22.0f), cy - S(22.0f), S(44.0f), S(44.0f)};
        dl.AddRoundedRect(badge, S(12.0f), WithAlpha(palette.accent, palette.dark ? 26 : 18));
        dl.AddRoundedRectOutline(badge, S(12.0f), std::max(1.0f, S(1.0f)), WithAlpha(palette.accent, 85));
        DrawNodeGlyph(dl, badge.inset(S(9.0f)), palette.accentSoftText);
        const int titlePx = Px(13.5f);
        const std::string title = "选择一个节点";
        const float tw = fonts.Measure(title, kFaceBold, titlePx);
        Rect titleRect{cx - tw * 0.5f, badge.bottom() + S(14.0f), tw, S(22.0f)};
        dl.AddText(fonts, titleRect.x, Baseline(titleRect, kFaceBold, titlePx), title, kFaceBold,
                   titlePx, palette.text);
        const int hintPx = Px(11.0f);
        const std::string hint = "点击画布中的节点以调整材质参数";
        const float hw = fonts.Measure(hint, kFaceRegular, hintPx);
        Rect hintRect{cx - hw * 0.5f, titleRect.bottom() + S(5.0f), hw, S(18.0f)};
        dl.AddText(fonts, hintRect.x, Baseline(hintRect, kFaceRegular, hintPx), hint, kFaceRegular,
                   hintPx, palette.textMuted);
        dl.ResetScissor();
        rightContentHeight = view.h;
        rightScroll = 0.0f;
        return;
    }
    GraphNode& node = *FindNode(graph, selectedNodeId);
    const NodeDesc& info = NodeInfo(node.type);
    const float x = inspectorBodyRect.x + S(16.0f);
    const float right = inspectorBodyRect.right() - S(16.0f);
    float y = inspectorBodyRect.y + S(10.0f) - rightScroll;
    const float labelPx = static_cast<float>(Px(11.3f));
    const int labelFontPx = static_cast<int>(labelPx);
    const int valuePx = Px(11.0f);
    const int valueFontPx = valuePx;
    const float labelColumn = S(92.0f);
    const float fieldX = x + labelColumn;
    const float fieldW = std::max(S(40.0f), right - fieldX);
    const float rowH = S(33.0f);

    auto nodeDescription = [](NodeType type) -> const char* {
        switch (type) {
        case NodeType::TexCoord:
            return "输出表面的 UV 坐标，驱动噪波、波纹和棋盘格的纹理空间。";
        case NodeType::Mapping:
            return "平移、旋转并缩放二维纹理坐标。";
        case NodeType::Noise:
            return "多倍频分形噪波，为表面的斑驳、氧化与釉色过渡提供细节。";
        case NodeType::Voronoi:
            return "基于细胞距离的程序化纹理，适合鳞片、裂纹和镶嵌图案。";
        case NodeType::Wave:
            return "生成带状或环形的波纹图案，可叠加扭曲与细节。";
        case NodeType::Checker:
            return "交替排列的双色棋盘格，适合检查 UV 或制作拼贴。";
        case NodeType::Image:
            return "从项目或本机读取外部图片（PNG / JPG / BMP / GIF / TIFF）。颜色输出原始 sRGB 颜色，系数输出亮度；向量输入可接入映射节点。";
        case NodeType::ColorRamp:
            return "将标量映射为多段颜色渐变，可从铜锈青色过渡到暖金釉面。";
        case NodeType::MixColor:
            return "按系数混合两种颜色，支持混合、相乘、相加、滤色与叠加。";
        case NodeType::Math:
            return "执行标量运算，用于调节图案的对比度、强度与相位。";
        case NodeType::Bump:
            return "由高度变化推导切线空间法线，同时作用于实时着色与法线贴图烘焙。";
        case NodeType::Principled:
            return "物理渲染表面。基础色、金属度、粗糙度与自发光均参与 GPU 实时计算。";
        case NodeType::Output:
            return "材质的最终输出。表面连接 BSDF，高度连接用于高度贴图烘焙的标量。";
        default:
            return "";
        }
    };
    auto dragSensitivity = [&](const ParamDesc& desc) -> float {
        if (node.type == NodeType::Mapping) {
            if (desc.slot == kSlotInput0) return 0.5f;
            if (desc.slot == kSlotInput1 || desc.slot == kSlotInput2) return 0.04f;
            return 0.02f;
        }
        if (node.type == NodeType::Math) {
            return 0.15f;
        }
        if (node.type == NodeType::Noise) {
            if (desc.slot == kSlotInput0) return 0.06f;
            if (desc.slot == kSlotInput1) return 0.04f;
            if (desc.slot == kSlotInput2) return 0.005f;
            return 0.008f;
        }
        if (node.type == NodeType::Voronoi || node.type == NodeType::Checker) {
            if (desc.slot == kSlotInput0) return 0.07f;
            return 0.005f;
        }
        if (node.type == NodeType::Wave) {
            if (desc.slot == kSlotInput0) return 0.07f;
            if (desc.slot == kSlotInput1) return 0.035f;
            return 0.03f;
        }
        if (node.type == NodeType::Bump) {
            return desc.slot == kSlotInput2 ? 0.0015f : 0.006f;
        }
        if (desc.maxValue - desc.minValue > 10.0f) {
            return 0.05f;
        }
        return 0.005f;
    };
    auto linkedPill = [&](const Rect& field, int pin, bool hovered) {
        const GraphNode& current = *FindNode(graph, node.id);
        const NodeDesc& ownerInfo = NodeInfo(current.type);
        const PinKind kind = ownerInfo.inputs[pin].kind;
        dl.AddRoundedRect(field, S(6.0f), hovered ? palette.inputHover : palette.inputBg);
        dl.AddRoundedRectOutline(field, S(6.0f), std::max(1.0f, S(1.0f)),
                                 hovered ? WithAlpha(PinColor(kind), 150) : WithAlpha(PinColor(kind), 70));
        const Vec2 dot{field.x + S(12.0f), field.center().y};
        dl.AddCircle(dot, S(3.4f), PinColor(kind), 16);
        dl.AddCircle(dot, S(1.5f), palette.inputBg, 12);
        const int px = Px(11.0f);
        dl.AddText(fonts, field.x + S(22.0f), Baseline(field, kFaceRegular, px), "已连接", kFaceRegular,
                   px, Mix(PinColor(kind), palette.text, 0.22f));
        DrawSmallIconClose(dl, {field.right() - S(13.0f), field.center().y}, S(7.0f),
                           hovered ? palette.text : palette.textMuted);
        Hit hit;
        hit.kind = HitKind::LinkedDisconnect;
        hit.rect = field;
        hit.nodeId = node.id;
        hit.aux = pin;
        AddInspectorHit(hit);
    };

    // Node identity badge and compact actions.
    const Rect badge{x, y, S(34.0f), S(34.0f)};
    dl.AddRoundedRect(badge, S(9.0f), info.header);
    dl.AddCircle({badge.x + S(9.0f), badge.y + S(9.0f)}, S(7.0f), WithAlpha(Hex(0xFFFFFF), 20), 20);
    DrawNodeGlyph(dl, badge.inset(S(9.0f)), WithAlpha(Hex(0xFFFFFF), 235));
    const float actionsW = S(26.0f) * 2.0f + S(6.0f);
    Rect duplicateRect{right - actionsW, y + S(4.0f), S(26.0f), S(26.0f)};
    Rect deleteRect{right - S(26.0f), y + S(4.0f), S(26.0f), S(26.0f)};
    for (int action = 0; action < 2; ++action) {
        const Rect btn = action == 0 ? duplicateRect : deleteRect;
        const bool enabled = action == 0 ? (node.type != NodeType::Output) : true;
        const bool hov = enabled && btn.contains(mouseX, mouseY);
        dl.AddRoundedRect(btn, S(7.0f), hov ? palette.inputHover : palette.inputBg);
        dl.AddRoundedRectOutline(btn, S(7.0f), std::max(1.0f, S(1.0f)),
                                 hov ? palette.inputHoverBorder : palette.inputBorder);
        const Color ic = enabled ? (hov ? palette.text : palette.textDim) : palette.textMuted;
        if (action == 0) {
            dl.AddRoundedRectOutline({btn.x + S(7.5f), btn.y + S(9.0f), S(9.0f), S(9.0f)}, S(2.0f),
                                     S(1.15f), ic);
            dl.AddRoundedRectOutline({btn.x + S(11.0f), btn.y + S(6.5f), S(9.0f), S(9.0f)}, S(2.0f),
                                     S(1.15f), ic);
        } else {
            dl.AddLine({btn.x + S(7.5f), btn.y + S(8.5f)}, {btn.right() - S(7.5f), btn.y + S(8.5f)},
                       std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.x + S(10.5f), btn.y + S(8.5f)}, {btn.x + S(11.2f), btn.y + S(19.5f)},
                       std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.right() - S(10.5f), btn.y + S(8.5f)},
                       {btn.right() - S(11.2f), btn.y + S(19.5f)}, std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.x + S(11.2f), btn.y + S(19.5f)},
                       {btn.right() - S(11.2f), btn.y + S(19.5f)}, std::max(1.2f, S(1.35f)), ic);
            dl.AddLine({btn.x + S(13.0f), btn.y + S(6.0f)}, {btn.right() - S(13.0f), btn.y + S(6.0f)},
                       std::max(1.2f, S(1.35f)), ic);
        }
        if (enabled) {
            Hit hit;
            hit.kind = action == 0 ? HitKind::NodeDuplicate : HitKind::NodeDelete;
            hit.rect = btn;
            hit.nodeId = node.id;
            AddInspectorHit(hit);
        }
    }
    const float titleX = x + S(44.0f);
    const float titleMaxW = std::max(S(40.0f), duplicateRect.x - S(6.0f) - titleX);
    const Rect titleBox{titleX, y - S(1.0f), titleMaxW, S(22.0f)};
    const int titlePx = Px(15.0f);
    dl.AddTextEllipsized(fonts, titleX, Baseline(titleBox, kFaceBold, titlePx), info.title,
                         kFaceBold, titlePx, palette.text, titleMaxW);
    const Rect subtitleBox{titleX, y + S(20.0f), titleMaxW, S(15.0f)};
    const int subPx = Px(10.2f);
    dl.AddTextEllipsized(fonts, titleX, Baseline(subtitleBox, kFaceRegular, subPx), info.subtitle,
                         kFaceRegular, subPx, palette.textMuted, titleMaxW);
    y += S(34.0f) + S(11.0f);

    const int descPx = Px(11.3f);
    y = DrawWrappedText(dl, nodeDescription(node.type), x, y, right - x, kFaceRegular, descPx,
                        palette.textDim, S(3.2f));
    y += S(8.0f);
    dl.AddRect({x, y, right - x, std::max(1.0f, S(1.0f))}, palette.separator);
    y += S(11.0f);

    auto drawEnumRow = [&](const ParamDesc& desc) {
        const Rect row{x, y, right - x, S(34.0f)};
        const Rect field{fieldX, y + S(3.0f), fieldW, S(28.0f)};
        const bool hov = field.contains(mouseX, mouseY) || (popupKind == PopupKind::Enum &&
                                                            popupNodeId == node.id &&
                                                            popupSlot == desc.slot);
        dl.AddText(fonts, x, Baseline(row, kFaceRegular, labelFontPx), desc.label, kFaceRegular,
                   labelFontPx, palette.textDim);
        dl.AddRoundedRect(field, S(6.0f), hov ? palette.inputHover : palette.inputBg);
        dl.AddRoundedRectOutline(field, S(6.0f), hov ? std::max(1.2f, S(1.25f)) : std::max(1.0f, S(1.0f)),
                                 hov ? palette.inputHoverBorder : palette.inputBorder);
        const int count = EnumOptionCount(desc.enumKind);
        const int index = std::clamp(static_cast<int>(std::lround(node.params[static_cast<size_t>(desc.slot)])),
                                     0, std::max(count - 1, 0));
        dl.AddTextEllipsized(fonts, field.x + S(10.0f), Baseline(field, kFaceRegular, valueFontPx),
                             EnumLabel(desc.enumKind, index), kFaceRegular, valueFontPx, palette.text,
                             std::max(0.0f, field.w - S(32.0f)));
        DrawSmallIconChevron(dl, {field.right() - S(13.0f), field.center().y}, palette.textDim);
        Hit hit;
        hit.kind = HitKind::EnumField;
        hit.rect = field;
        hit.nodeId = node.id;
        hit.slot = desc.slot;
        hit.enumKind = desc.enumKind;
        AddInspectorHit(hit);
        y += S(33.0f);
    };

    auto drawFloatRow = [&](const ParamDesc& desc) {
        const Rect row{x, y, right - x, rowH};
        const Rect field{fieldX, y + (rowH - S(28.0f)) * 0.5f, fieldW, S(28.0f)};
        const bool linked = desc.pin >= 0 && IsInputConnected(graph, node.id, desc.pin);
        const bool hov = field.contains(mouseX, mouseY);
        dl.AddText(fonts, x, Baseline(row, kFaceRegular, labelFontPx), desc.label, kFaceRegular,
                   labelFontPx, linked ? palette.textMuted : palette.textDim);
        if (linked) {
            linkedPill(field, desc.pin, hov);
            y += rowH;
            return;
        }
        Hit hit;
        hit.kind = HitKind::Scalar;
        hit.rect = field;
        hit.nodeId = node.id;
        hit.slot = desc.slot;
        hit.component = -1;
        hit.minValue = desc.minValue;
        hit.maxValue = desc.maxValue;
        hit.dragPerDip = dragSensitivity(desc);
        const bool dragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, hit);
        const bool focused = editing && SameHitTarget(editHit, hit);
        const float value = node.params[static_cast<size_t>(desc.slot)];
        DrawFieldBox(dl, field, hov || dragging, focused, HitNormalized(hit, value), palette.accent);
        if (focused) {
            const float textStart = field.x + S(9.0f);
            const int editPx = valuePx;
            RawTextScope rawText;
        dl.AddText(fonts, textStart, Baseline(field, kFaceRegular, editPx), editText.text,
                       kFaceRegular, editPx, palette.text);
            const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
            if (blink) {
                const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                     kFaceRegular, editPx);
                dl.AddRect({caretX, field.y + S(6.0f), std::max(1.2f, S(1.3f)), field.h - S(12.0f)},
                           palette.accentSoftText);
            }
            if (!editError.empty()) {
                dl.AddRoundedRectOutline(field, S(6.0f), std::max(1.4f, S(1.5f)), palette.danger);
            }
        } else {
            const std::string shown = HitDisplayText(hit);
            const float tw = fonts.Measure(shown, kFaceRegular, valueFontPx);
            dl.AddText(fonts, field.right() - S(9.0f) - tw, Baseline(field, kFaceRegular, valueFontPx),
                       shown, kFaceRegular, valueFontPx, hov || dragging ? palette.text : palette.textDim);
        }
        AddInspectorHit(hit);
        y += rowH;
    };

    auto drawColorRow = [&](const ParamDesc& desc) {
        const Rect row{x, y, right - x, rowH};
        const Rect pillField{fieldX, y + (rowH - S(28.0f)) * 0.5f, fieldW, S(28.0f)};
        const bool linked = desc.pin >= 0 && IsInputConnected(graph, node.id, desc.pin);
        dl.AddText(fonts, x, Baseline(row, kFaceRegular, labelFontPx), desc.label, kFaceRegular,
                   labelFontPx, linked ? palette.textMuted : palette.textDim);
        if (linked) {
            linkedPill(pillField, desc.pin, pillField.contains(mouseX, mouseY));
            y += rowH;
            return;
        }
        const Rect swatch{x + S(49.0f), y + (rowH - S(20.0f)) * 0.5f, S(20.0f), S(20.0f)};
        const Color rgb = RgbToColor(node.params[static_cast<size_t>(desc.slot)],
                                     node.params[static_cast<size_t>(desc.slot + 1)],
                                     node.params[static_cast<size_t>(desc.slot + 2)]);
        dl.AddRoundedRect(swatch, S(6.0f), palette.inputBorder);
        dl.AddRoundedRect(swatch.inset(std::max(1.0f, S(1.3f))), S(4.5f), rgb);
        const float fieldsX = swatch.right() + S(7.0f);
        const float gap = S(4.0f);
        const float fieldWidth = std::max(S(20.0f), (right - fieldsX - gap * 2.0f) / 3.0f);
        const char* letters[3] = {"R", "G", "B"};
        const Color channelColors[3] = {
            palette.dark ? Hex(0xEB8480) : Hex(0xC44F4F),
            palette.dark ? Hex(0x64C99A) : Hex(0x16815C),
            palette.dark ? Hex(0x80A9F7) : Hex(0x3E6DCF)};
        const float fieldH = S(26.0f);
        for (int c = 0; c < 3; ++c) {
            const Rect f{fieldsX + static_cast<float>(c) * (fieldWidth + gap),
                         y + (rowH - fieldH) * 0.5f, fieldWidth, fieldH};
            Hit hit;
            hit.kind = HitKind::Scalar;
            hit.rect = f;
            hit.nodeId = node.id;
            hit.slot = desc.slot;
            hit.component = c;
            hit.minValue = 0.0f;
            hit.maxValue = 1.0f;
            hit.dragPerDip = 0.004f;
            const bool hov = f.contains(mouseX, mouseY);
            const bool dragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, hit);
            const bool focused = editing && SameHitTarget(editHit, hit);
            const float value = node.params[static_cast<size_t>(desc.slot + c)];
            DrawFieldBox(dl, f, hov || dragging, focused, value, channelColors[c]);
            const int letterPx = Px(9.3f);
            const int numberPx = Px(10.3f);
            dl.AddText(fonts, f.x + S(5.0f), Baseline(f, kFaceBold, letterPx), letters[c],
                       kFaceBold, letterPx, channelColors[c]);
            if (focused) {
                const float textStart = f.x + S(16.5f);
                RawTextScope rawText;
                dl.AddText(fonts, textStart, Baseline(f, kFaceRegular, numberPx), editText.text,
                           kFaceRegular, numberPx, palette.text);
                const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
                if (blink) {
                    const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                         kFaceRegular, numberPx);
                    dl.AddRect({caretX, f.y + S(5.0f), std::max(1.1f, S(1.2f)), f.h - S(10.0f)},
                               palette.accentSoftText);
                }
                if (!editError.empty()) {
                    dl.AddRoundedRectOutline(f, S(6.0f), std::max(1.4f, S(1.5f)), palette.danger);
                }
            } else {
                const std::string shown = FormatFloat(value, 2);
                const float tw = fonts.Measure(shown, kFaceRegular, numberPx);
                const float rightPad = S(5.0f);
                const float leftAfterLetter = f.x + S(16.5f);
                const float tx = std::max(leftAfterLetter, f.right() - rightPad - tw);
                dl.AddText(fonts, tx, Baseline(f, kFaceRegular, numberPx), shown, kFaceRegular,
                           numberPx, hov || dragging ? palette.text : palette.textDim);
            }
            AddInspectorHit(hit);
        }
        y += rowH;
    };

    auto drawImageRow = [&](const ParamDesc& desc) {
        (void)desc;
        const Rect labelRow{x, y, right - x, S(18.0f)};
        dl.AddText(fonts, x, Baseline(labelRow, kFaceRegular, labelFontPx), "图片", kFaceRegular,
                   labelFontPx, palette.textDim);
        y += S(21.0f);
        const MaterialGpuImage* image = LoadedImageForNode(node);
        const bool hasPath = !node.imagePath.empty();
        const bool reachable = NodeFeedsOutput(node.id);
        const bool failed = hasPath && image == nullptr && reachable;
        const std::filesystem::path resolved =
            hasPath ? ResolveMaterialImagePath(projectRoot, node.imagePath) : std::filesystem::path{};
        const std::string fileName =
            hasPath ? platform::PathToUtf8(resolved.filename()) : std::string();
        const float cardH = S(74.0f);
        const Rect card{x, y, right - x, cardH};
        dl.AddRoundedRect(card, S(9.0f), palette.inputBg);
        dl.AddRoundedRectOutline(card, S(9.0f), std::max(1.0f, S(1.0f)),
                                 failed ? WithAlpha(palette.danger, 180) : palette.inputBorder);
        const Rect thumb{card.x + S(9.0f), card.y + (cardH - S(56.0f)) * 0.5f, S(56.0f),
                         S(56.0f)};
        dl.AddRoundedRect(thumb, S(6.0f), palette.inputBorder);
        bool drewThumb = false;
        if (image && image >= gpuImages.data() &&
            image < gpuImages.data() + static_cast<std::ptrdiff_t>(gpuImages.size())) {
            const size_t index = static_cast<size_t>(image - gpuImages.data());
            if (index < gpuImageThumbs.size() &&
                gpuImageThumbs[index].size() == 64u * 64u) {
                const Rect inner = thumb.inset(std::max(1.0f, S(1.4f)));
                dl.AddImage(inner, 64, 64, gpuImageThumbs[index].data());
                drewThumb = true;
            }
        }
        if (!drewThumb) {
            const Vec2 c = thumb.center();
            const Color glyph = failed ? palette.danger : palette.textMuted;
            dl.AddRoundedRectOutline({c.x - S(10.0f), c.y - S(8.0f), S(20.0f), S(16.0f)}, S(3.0f),
                                     S(1.3f), WithAlpha(glyph, 190));
            dl.AddCircle({c.x - S(4.6f), c.y - S(3.2f)}, S(1.7f), WithAlpha(glyph, 200), 10);
            dl.AddLine({c.x - S(8.0f), c.y + S(5.0f)}, {c.x - S(1.8f), c.y - S(1.6f)}, S(1.3f),
                       WithAlpha(glyph, 200));
            dl.AddLine({c.x - S(1.8f), c.y - S(1.6f)}, {c.x + S(3.2f), c.y + S(2.6f)}, S(1.3f),
                       WithAlpha(glyph, 200));
            dl.AddLine({c.x + S(3.2f), c.y + S(2.6f)}, {c.x + S(8.0f), c.y - S(1.0f)}, S(1.3f),
                       WithAlpha(glyph, 200));
        }
        const float textX = thumb.right() + S(10.0f);
        const float textW = std::max(0.0f, card.right() - S(9.0f) - textX);
        const int namePx = Px(11.4f);
        const int metaPx = Px(10.0f);
        const std::string name = hasPath ? fileName : std::string(Tr("未选择图片"));
        const Rect nameRect{textX, card.y + S(13.0f), textW, S(20.0f)};
        dl.AddTextEllipsized(fonts, textX, Baseline(nameRect, kFaceBold, namePx), name, kFaceBold,
                             namePx, !hasPath ? palette.textMuted : (failed ? palette.danger : palette.text),
                             textW);
        std::string meta;
        Color metaColor = palette.textMuted;
        if (image) {
            const bool external = std::filesystem::path(node.imagePath).is_absolute();
            meta = std::to_string(image->width) + " × " + std::to_string(image->height) + " · " +
                   Tr(external ? "外部文件" : "项目内文件");
            if (!reachable) {
                meta += Tr(" · 未连接输出");
            }
            metaColor = palette.textDim;
        } else if (failed) {
            meta = "图片缺失或无法解码";
            metaColor = palette.danger;
        } else if (hasPath) {
            meta = "尚未连接到材质输出";
        } else {
            meta = "PNG / JPG / BMP / GIF / TIFF";
        }
        const Rect metaRect{textX, card.y + S(37.0f), textW, S(18.0f)};
        dl.AddTextEllipsized(fonts, textX, Baseline(metaRect, kFaceRegular, metaPx), meta,
                             kFaceRegular, metaPx, metaColor, textW);
        y = card.bottom() + S(8.0f);
        const float gap = S(6.0f);
        const float clearW = S(70.0f);
        const float buttonH = S(30.0f);
        const float chooseW = std::max(S(60.0f), right - x - (hasPath ? clearW + gap : 0.0f));
        const Rect chooseRect{x, y, chooseW, buttonH};
        // Dropping an image file anywhere on the thumbnail card or on the
        // choose button applies it to this Image Texture node.
        inspectorImageDropRect = {card.x, labelRow.y, std::max(card.w, chooseRect.w),
                                  std::max(card.bottom(), chooseRect.bottom()) - labelRow.y};
        const bool chooseHover = chooseRect.contains(mouseX, mouseY) &&
                                 popupKind == PopupKind::None;
        const Color chooseBg =
            Mix(palette.inputBg, palette.accent, palette.dark ? 0.24f : 0.14f);
        const Color chooseHoverBg =
            Mix(palette.inputBg, palette.accent, palette.dark ? 0.34f : 0.22f);
        DrawButton(dl, chooseRect, hasPath ? "更换图片…" : "选择图片…", chooseBg, chooseHoverBg,
                   WithAlpha(palette.accent, 125), palette.accentSoftText, chooseHover, true);
        Hit chooseHit;
        chooseHit.kind = HitKind::ImageChoose;
        chooseHit.rect = chooseRect;
        chooseHit.nodeId = node.id;
        AddInspectorHit(chooseHit);
        if (hasPath) {
            const Rect clearRect{right - clearW, y, clearW, buttonH};
            const bool clearHover = clearRect.contains(mouseX, mouseY) &&
                                    popupKind == PopupKind::None;
            DrawButton(dl, clearRect, "清除", clearHover ? WithAlpha(palette.danger, palette.dark ? 30 : 20)
                                                              : palette.inputBg,
                       palette.inputHover, palette.inputBorder,
                       clearHover ? palette.danger : palette.textDim, clearHover, false);
            Hit clearHit;
            clearHit.kind = HitKind::ImageClear;
            clearHit.rect = clearRect;
            clearHit.nodeId = node.id;
            AddInspectorHit(clearHit);
        }
        y += buttonH + S(8.0f);
        if (failed) {
            const std::string message =
                gpuImageError.find(node.imagePath) != std::string::npos
                    ? gpuImageError
                    : (std::string(Tr("图片纹理无法加载：")) + node.imagePath);
            y = DrawWrappedText(dl, message, x, y, right - x, kFaceRegular, Px(10.2f),
                                palette.danger, S(2.5f));
            y += S(5.0f);
        }
    };

    for (const ParamDesc& desc : info.params) {
        if (desc.kind == ParamKind::Float) {
            drawFloatRow(desc);
        } else if (desc.kind == ParamKind::Color) {
            drawColorRow(desc);
        } else if (desc.kind == ParamKind::Enum) {
            drawEnumRow(desc);
        } else if (desc.kind == ParamKind::Ramp) {
            DrawRampEditor(dl, node, x, y, right);
        } else if (desc.kind == ParamKind::Image) {
            drawImageRow(desc);
        }
    }
    if (info.params.empty()) {
        const int hintPx = Px(11.3f);
        y = DrawWrappedText(dl, "这个节点没有可调参数。将它的输出端口拖到其他节点的输入端口即可参与材质。",
                            x, y, right - x, kFaceRegular, hintPx, palette.textMuted, S(3.5f));
    }
    rightContentHeight = std::max(view.h, (y + rightScroll + S(14.0f)) - inspectorBodyRect.y);
    ClampRightScroll();
    dl.ResetScissor();
}

void MaterialEditor::Impl::DrawRampEditor(DrawList& dl, const GraphNode& node, float x, float& y,
                                          float right) {
    auto& p = node.params;
    const int stops = std::clamp(static_cast<int>(std::lround(p[kSlotRampStops])), 2, 4);
    const float innerW = right - x;
    const Rect bar{x, y, innerW, S(28.0f)};
    const float barRadius = S(8.0f);
    dl.AddRoundedRect(bar, barRadius, palette.inputBorder);
    const Rect strip = bar.inset(S(3.5f));
    dl.AddRoundedRect(strip, S(5.0f), palette.inputBg);
    const int columns = 96;
    for (int i = 0; i < columns; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(columns);
        const Vec3 rgb = RampSample(node, t);
        const float x0 = strip.x + strip.w * static_cast<float>(i) / static_cast<float>(columns);
        const float x1 = strip.x + strip.w * static_cast<float>(i + 1) / static_cast<float>(columns);
        dl.AddRect({x0, strip.y, x1 - x0 + 0.6f, strip.h}, RgbToColor(rgb.x, rgb.y, rgb.z));
    }
    dl.AddRoundedRectOutline(bar, barRadius, std::max(1.0f, S(1.0f)), palette.inputHoverBorder);
    const float handleLeft = bar.x + S(7.0f);
    const float handleSpan = std::max(1.0f, bar.w - S(14.0f));
    for (int s = 0; s < stops; ++s) {
        const float pos = p[static_cast<size_t>(kSlotRampPosition0 + s)];
        const float cx = handleLeft + handleSpan * pos;
        const Color stopColor = RgbToColor(p[static_cast<size_t>(kSlotRampColor0 + s * 3)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 1)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 2)]);
        dl.AddCircle({cx, bar.center().y}, S(6.6f), Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 120 : 55)}, 20);
        dl.AddCircle({cx, bar.center().y}, S(5.2f), stopColor, 20);
        dl.AddRing({cx, bar.center().y}, S(5.2f), S(4.0f), WithAlpha(Hex(0xFFFFFF), 235), 22);
    }
    y = bar.bottom() + S(11.0f);
    const float stopRowH = S(31.0f);
    const float swatchW = S(20.0f);
    const float gap = S(4.0f);
    const float removeW = S(20.0f);
    const float positionW = S(48.0f);
    const float fieldsX = x + swatchW + S(6.0f);
    const float rgbWidth = std::max(S(24.0f),
                                    (right - fieldsX - removeW - positionW - gap * 3.0f) / 3.0f);
    const float fieldH = S(25.0f);
    const int letterPx = Px(9.2f);
    const int numberPx = Px(10.2f);
    const Color channelColors[3] = {
        palette.dark ? Hex(0xEB8480) : Hex(0xC44F4F),
        palette.dark ? Hex(0x64C99A) : Hex(0x16815C),
        palette.dark ? Hex(0x80A9F7) : Hex(0x3E6DCF)};
    const char* letters[3] = {"R", "G", "B"};
    for (int s = 0; s < stops; ++s) {
        const Rect row{x, y, innerW, stopRowH};
        const Rect swatch{x, y + (stopRowH - swatchW) * 0.5f, swatchW, swatchW};
        const Color stopColor = RgbToColor(p[static_cast<size_t>(kSlotRampColor0 + s * 3)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 1)],
                                           p[static_cast<size_t>(kSlotRampColor0 + s * 3 + 2)]);
        dl.AddRoundedRect(swatch, S(6.0f), palette.inputBorder);
        dl.AddRoundedRect(swatch.inset(std::max(1.0f, S(1.3f))), S(4.5f), stopColor);
        // RGB triple.
        for (int c = 0; c < 3; ++c) {
            const Rect f{fieldsX + static_cast<float>(c) * (rgbWidth + gap),
                         y + (stopRowH - fieldH) * 0.5f, rgbWidth, fieldH};
            Hit hit;
            hit.kind = HitKind::RampColor;
            hit.rect = f;
            hit.nodeId = node.id;
            hit.slot = kSlotRampColor0 + s * 3 + c;
            hit.component = c;
            hit.aux = s;
            hit.minValue = 0.0f;
            hit.maxValue = 1.0f;
            hit.dragPerDip = 0.004f;
            const bool hov = f.contains(mouseX, mouseY);
            const bool dragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, hit);
            const bool focused = editing && SameHitTarget(editHit, hit);
            const float value = p[static_cast<size_t>(kSlotRampColor0 + s * 3 + c)];
            DrawFieldBox(dl, f, hov || dragging, focused, value, channelColors[c]);
            dl.AddText(fonts, f.x + S(4.5f), Baseline(f, kFaceBold, letterPx), letters[c], kFaceBold,
                       letterPx, channelColors[c]);
            if (focused) {
                const float textStart = f.x + S(14.5f);
                RawTextScope rawText;
                dl.AddText(fonts, textStart, Baseline(f, kFaceRegular, numberPx), editText.text,
                           kFaceRegular, numberPx, palette.text);
                const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
                if (blink) {
                    const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                         kFaceRegular, numberPx);
                    dl.AddRect({caretX, f.y + S(5.0f), std::max(1.0f, S(1.15f)), f.h - S(10.0f)},
                               palette.accentSoftText);
                }
                if (!editError.empty()) {
                    dl.AddRoundedRectOutline(f, S(6.0f), std::max(1.3f, S(1.5f)), palette.danger);
                }
            } else {
                const std::string shown = FormatFloat(value, 2);
                const float tw = fonts.Measure(shown, kFaceRegular, numberPx);
                const float tx = std::max(f.x + S(14.5f), f.right() - S(4.0f) - tw);
                dl.AddText(fonts, tx, Baseline(f, kFaceRegular, numberPx), shown, kFaceRegular,
                           numberPx, hov || dragging ? palette.text : palette.textDim);
            }
            AddInspectorHit(hit);
        }
        // Position.
        const float positionX = fieldsX + rgbWidth * 3.0f + gap * 3.0f;
        const Rect positionRect{positionX, y + (stopRowH - fieldH) * 0.5f, positionW, fieldH};
        Hit positionHit;
        positionHit.kind = HitKind::RampPosition;
        positionHit.rect = positionRect;
        positionHit.nodeId = node.id;
        positionHit.aux = s;
        positionHit.minValue = 0.0f;
        positionHit.maxValue = 1.0f;
        positionHit.dragPerDip = 0.0035f;
        const float position = p[static_cast<size_t>(kSlotRampPosition0 + s)];
        const bool posHover = positionRect.contains(mouseX, mouseY);
        const bool posDragging = dragMode == DragMode::Scalar && SameHitTarget(scalarDrag.hit, positionHit);
        const bool posFocused = editing && SameHitTarget(editHit, positionHit);
        DrawFieldBox(dl, positionRect, posHover || posDragging, posFocused, position, palette.accent);
        if (posFocused) {
            const float textStart = positionRect.x + S(6.0f);
            RawTextScope rawText;
            dl.AddText(fonts, textStart, Baseline(positionRect, kFaceRegular, numberPx), editText.text,
                       kFaceRegular, numberPx, palette.text);
            const bool blink = std::fmod(lastTime - static_cast<float>(editText.blinkStart), 1.0f) < 0.62f;
            if (blink) {
                const float caretX = textStart + fonts.MeasurePrefix(editText.text, editText.caret,
                                                                     kFaceRegular, numberPx);
                dl.AddRect({caretX, positionRect.y + S(5.0f), std::max(1.0f, S(1.15f)),
                            positionRect.h - S(10.0f)},
                           palette.accentSoftText);
            }
            if (!editError.empty()) {
                dl.AddRoundedRectOutline(positionRect, S(6.0f), std::max(1.3f, S(1.5f)), palette.danger);
            }
        } else {
            const std::string shown = FormatFloat(position, 2);
            const float tw = fonts.Measure(shown, kFaceRegular, numberPx);
            dl.AddText(fonts, positionRect.right() - S(5.0f) - tw,
                       Baseline(positionRect, kFaceRegular, numberPx), shown, kFaceRegular, numberPx,
                       posHover || posDragging ? palette.text : palette.textDim);
        }
        AddInspectorHit(positionHit);
        // Remove stop.
        const Rect removeRect{right - removeW, y + (stopRowH - removeW) * 0.5f, removeW, removeW};
        const bool removable = stops > 2;
        const bool removeHover = removable && removeRect.contains(mouseX, mouseY);
        if (removeHover) {
            dl.AddRoundedRect(removeRect, S(5.0f), WithAlpha(palette.danger, palette.dark ? 34 : 22));
        }
        DrawSmallIconClose(dl, removeRect.center(), S(6.8f),
                           removable ? (removeHover ? palette.danger : palette.textMuted)
                                     : WithAlpha(palette.textMuted, 70));
        if (removable) {
            Hit removeHit;
            removeHit.kind = HitKind::RampRemove;
            removeHit.rect = removeRect;
            removeHit.nodeId = node.id;
            removeHit.aux = s;
            AddInspectorHit(removeHit);
        }
        y += stopRowH + S(2.0f);
    }
    if (stops < 4) {
        const Rect addRect{x, y + S(3.0f), innerW, S(28.0f)};
        const bool hov = addRect.contains(mouseX, mouseY);
        dl.AddRoundedRect(addRect, S(7.0f), hov ? WithAlpha(palette.accent, palette.dark ? 32 : 18)
                                                  : Color{0, 0, 0, 0});
        dl.AddRoundedRectOutline(addRect, S(7.0f), std::max(1.0f, S(1.0f)),
                                 WithAlpha(palette.accent, hov ? 125 : 68));
        const int addPx = Px(11.2f);
        const std::string label = "+ 添加色标";
        const float tw = fonts.Measure(label, kFaceBold, addPx);
        dl.AddText(fonts, addRect.x + (addRect.w - tw) * 0.5f, Baseline(addRect, kFaceBold, addPx),
                   label, kFaceBold, addPx, palette.accentSoftText);
        Hit addHit;
        addHit.kind = HitKind::RampAdd;
        addHit.rect = addRect;
        addHit.nodeId = node.id;
        AddInspectorHit(addHit);
        y += S(35.0f);
    } else {
        y += S(3.0f);
    }
}

void MaterialEditor::Impl::DrawBakePanel(DrawList& dl) {
    const Rect view = inspectorViewRect;
    if (view.w <= 2.0f || view.h <= 2.0f) {
        return;
    }
    dl.SetScissor(view);
    const float x = inspectorBodyRect.x + S(16.0f);
    const float right = inspectorBodyRect.right() - S(16.0f);
    float y = inspectorBodyRect.y + S(12.0f) - rightScroll;
    const int bodyPx = Px(11.2f);
    const int labelPx = Px(10.8f);

    y = DrawWrappedText(dl, "把节点结果离线烘焙为 PNG 贴图，用于引擎或 DCC。", x, y, right - x,
                        kFaceRegular, bodyPx, palette.textMuted, S(3.0f));
    y += S(9.0f);

    // Resolution.
    Rect labelRect{x, y, right - x, S(17.0f)};
    dl.AddText(fonts, x, Baseline(labelRect, kFaceBold, labelPx), "分辨率", kFaceBold, labelPx,
               palette.textDim);
    const int currentIndex = [&]() {
        for (int i = 0; i < 4; ++i) {
            if (kBakeResolutions[i] == bakeResolution) return i;
        }
        return 2;
    }();
    dl.AddText(fonts, right - fonts.Measure("像素", kFaceRegular, labelPx),
               Baseline(labelRect, kFaceRegular, labelPx), "像素", kFaceRegular, labelPx,
               palette.textMuted);
    y += S(20.0f);
    const float resGap = S(6.0f);
    const float resW = (right - x - resGap * 3.0f) / 4.0f;
    const float resH = S(29.0f);
    for (int i = 0; i < 4; ++i) {
        const Rect f{x + static_cast<float>(i) * (resW + resGap), y, resW, resH};
        bakeResolutionRects[static_cast<size_t>(i)] = f;
        const bool active = currentIndex == i;
        const bool hov = f.contains(mouseX, mouseY) && !bakeJob.active;
        if (active) {
            dl.AddRoundedRect(f, S(7.0f), palette.accent);
        } else {
            dl.AddRoundedRect(f, S(7.0f), hov ? palette.inputHover : palette.inputBg);
            dl.AddRoundedRectOutline(f, S(7.0f), std::max(1.0f, S(1.0f)),
                                     hov ? palette.inputHoverBorder : palette.inputBorder);
        }
        const int px = Px(10.5f);
        const std::string label = std::to_string(kBakeResolutions[i]);
        const float tw = fonts.Measure(label, active ? kFaceBold : kFaceRegular, px);
        dl.AddText(fonts, f.x + (f.w - tw) * 0.5f,
                   Baseline(f, active ? kFaceBold : kFaceRegular, px), label,
                   active ? kFaceBold : kFaceRegular, px,
                   active ? palette.accentText : palette.textDim);
        Hit hit;
        hit.kind = HitKind::BakeResolution;
        hit.rect = f;
        hit.aux = kBakeResolutions[i];
        AddHit(hit);
    }
    y += resH + S(12.0f);

    // Channels.
    Rect mapLabelRect{x, y, right - x, S(17.0f)};
    dl.AddText(fonts, x, Baseline(mapLabelRect, kFaceBold, labelPx), "贴图通道", kFaceBold, labelPx,
               palette.textDim);
    const std::string enabledCount = std::to_string(
        static_cast<int>(std::count(bakeMapEnabled.begin(), bakeMapEnabled.end(), true))) + " / 6";
    dl.AddText(fonts, right - fonts.Measure(enabledCount, kFaceRegular, labelPx),
               Baseline(mapLabelRect, kFaceRegular, labelPx), enabledCount, kFaceRegular, labelPx,
               palette.textMuted);
    y += S(20.0f);
    const float chipGapX = S(7.0f);
    const float chipGapY = S(6.0f);
    const float chipW = (right - x - chipGapX) * 0.5f;
    const float chipH = S(30.0f);
    for (int i = 0; i < 6; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const Rect chip{x + static_cast<float>(col) * (chipW + chipGapX),
                        y + static_cast<float>(row) * (chipH + chipGapY), chipW, chipH};
        bakeMapRects[static_cast<size_t>(i)] = chip;
        const bool enabled = bakeMapEnabled[static_cast<size_t>(i)];
        const bool hov = chip.contains(mouseX, mouseY) && !bakeJob.active;
        if (enabled) {
            dl.AddRoundedRect(chip, S(8.0f), WithAlpha(palette.accent, palette.dark ? 28 : 18));
            dl.AddRoundedRectOutline(chip, S(8.0f), std::max(1.0f, S(1.0f)),
                                     WithAlpha(palette.accent, hov ? 170 : 115));
        } else {
            dl.AddRoundedRect(chip, S(8.0f), hov ? palette.inputHover : palette.inputBg);
            dl.AddRoundedRectOutline(chip, S(8.0f), std::max(1.0f, S(1.0f)),
                                     hov ? palette.inputHoverBorder : palette.inputBorder);
        }
        const float boxSize = S(15.0f);
        const Rect box{chip.x + S(10.0f), chip.y + (chip.h - boxSize) * 0.5f, boxSize, boxSize};
        if (enabled) {
            dl.AddRoundedRect(box, S(4.0f), palette.accent);
            DrawSmallIconCheck(dl, box, palette.accentText);
        } else {
            dl.AddRoundedRect(box, S(4.0f), palette.inputBg);
            dl.AddRoundedRectOutline(box, S(4.0f), std::max(1.0f, S(1.1f)), palette.inputHoverBorder);
        }
        const int px = Px(11.0f);
        dl.AddTextEllipsized(fonts, box.right() + S(8.0f), Baseline(chip, kFaceRegular, px),
                             kBakeMapLabels[i], kFaceRegular, px,
                             enabled ? palette.text : palette.textDim,
                             std::max(0.0f, chip.right() - box.right() - S(15.0f)));
        Hit hit;
        hit.kind = HitKind::BakeMap;
        hit.rect = chip;
        hit.aux = i;
        AddHit(hit);
    }
    y += 3.0f * chipH + 2.0f * chipGapY + S(12.0f);

    // Bake action.
    bakeStartRect = {x, y, right - x, S(35.0f)};
    const bool startHover = bakeStartRect.contains(mouseX, mouseY) && !bakeJob.active;
    const bool activeJob = bakeJob.active;
    const Color startBg = activeJob ? WithAlpha(palette.accent, 135) : palette.accent;
    DrawButton(dl, bakeStartRect,
               activeJob ? (std::string(Tr("正在烘焙 ")) + std::to_string(bakeJob.next + 1) +
                            " / " + std::to_string(bakeJob.maps.size()))
                         : Tr("开始烘焙"),
               startBg, palette.accentHover, WithAlpha(palette.accentHover, 150),
               palette.accentText, startHover, true);
    Hit startHit;
    startHit.kind = HitKind::BakeStart;
    startHit.rect = bakeStartRect;
    AddHit(startHit);
    y += bakeStartRect.h + S(9.0f);

    // Progress + result message.
    const Rect progress{x, y, right - x, S(5.0f)};
    dl.AddRoundedRect(progress, S(2.5f), palette.inputBg);
    const float progressValue = activeJob || bakeJob.hasResult ? std::clamp(bakeJob.progress, 0.0f, 1.0f)
                                                               : 0.0f;
    if (progressValue > 0.01f) {
        dl.AddRoundedRect({progress.x, progress.y, std::max(S(5.0f), progress.w * progressValue),
                           progress.h},
                          S(2.5f), bakeJob.hasError ? palette.danger
                                                     : (bakeJob.hasResult ? palette.success : palette.accent));
    }
    y += progress.h + S(7.0f);
    std::string status = bakeJob.message;
    Color statusColor = palette.textMuted;
    if (bakeJob.hasError) {
        statusColor = palette.danger;
    } else if (bakeJob.hasResult) {
        statusColor = palette.successText;
    } else if (activeJob) {
        statusColor = palette.textDim;
    } else {
        status = "输出到 Textures/Baked · RGBA → PNG";
    }
    const int statusPx = Px(10.8f);
    const Rect statusBox{x, y, right - x, S(30.0f)};
    float afterStatus = y + S(17.0f);
    if (bakeJob.hasError) {
        afterStatus = DrawWrappedText(dl, status, x, y, right - x, kFaceRegular, statusPx,
                                      statusColor, S(2.5f));
    } else {
        dl.AddTextEllipsized(fonts, x, Baseline(statusBox, kFaceRegular, statusPx), status,
                             kFaceRegular, statusPx, statusColor, right - x);
    }
    y = afterStatus;
    if (bakeJob.hasResult && !bakeJob.files.empty()) {
        y += S(7.0f);
        dl.AddRect({x, y, right - x, std::max(1.0f, S(1.0f))}, palette.separator);
        y += S(8.0f);
        for (const std::string& file : bakeJob.files) {
            const size_t slash = file.find_last_of("/\\");
            const std::string name = slash == std::string::npos ? file : file.substr(slash + 1);
            const Rect lineRect{x, y, right - x, S(16.0f)};
            dl.AddCircle({x + S(3.0f), lineRect.center().y}, S(2.1f), palette.success, 12);
            const int filePx = Px(10.3f);
            dl.AddTextEllipsized(fonts, x + S(11.0f), Baseline(lineRect, kFaceRegular, filePx), name,
                                 kFaceRegular, filePx, palette.textDim, right - x - S(11.0f));
            y += S(17.0f);
        }
    }
    rightContentHeight = std::max(view.h, (y + rightScroll + S(14.0f)) - inspectorBodyRect.y);
    ClampRightScroll();
    dl.ResetScissor();
}

void MaterialEditor::Impl::DrawStatus(DrawList& dl) {
    dl.AddRect(statusRect, palette.statusBg);
    dl.AddRect({statusRect.x, statusRect.y, statusRect.w, std::max(1.0f, S(1.0f))},
               palette.toolbarBorder);
    const int px = Px(10.8f);
    const float cy = statusRect.center().y;
    float leftX = statusRect.x + S(15.0f);
    Color dotColor = palette.success;
    std::string leftText;
    Color leftColor = palette.textMuted;
    if (!hasDocument) {
        dotColor = palette.textMuted;
        leftText = "未打开材质 · 双击标题栏或拖入 .imaterial 文件";
        leftColor = palette.textDim;
    } else if (!saveError.empty()) {
        dotColor = palette.danger;
        leftText = saveError;
        leftColor = palette.danger;
    } else if (!persisted) {
        dotColor = palette.accent;
        leftText = "新材质 · 修改后自动保存到当前材质文件";
        leftColor = palette.textDim;
    } else if (dirty) {
        dotColor = palette.warning;
        leftText = "正在保存…";
        leftColor = palette.textDim;
    } else {
        leftText = std::string(Tr("已保存 · ")) + MaterialRelativeLabel();
        leftColor = palette.textMuted;
    }
    Rect leftRect{leftX, statusRect.y, statusRect.w * 0.46f, statusRect.h};
    const float leftMax = statusRect.w * 0.42f;
    if (leftMax > fonts.Measure("已保存", kFaceRegular, px) + S(18.0f)) {
        dl.AddCircle({leftX + S(3.0f), cy}, S(3.1f), dotColor, 14);
        dl.AddTextEllipsized(fonts, leftX + S(12.0f), Baseline(leftRect, kFaceRegular, px), leftText,
                             kFaceRegular, px, leftColor, leftMax - S(12.0f));
    }
    const std::string rightText =
        hasDocument ? std::to_string(graph.nodes.size()) + Tr(" 个节点  ·  ") +
                          std::to_string(graph.links.size()) + Tr(" 条连接")
                    : std::string();
    const float rightW = fonts.Measure(rightText, kFaceRegular, px);
    const float rightX = statusRect.right() - S(15.0f) - rightW;
    if (statusRect.w > S(460.0f)) {
        dl.AddText(fonts, rightX, Baseline(statusRect, kFaceRegular, px), rightText, kFaceRegular, px,
                   palette.textMuted);
    }
    const float centerLeft = leftX + S(12.0f) + std::min(leftMax - S(12.0f),
                                                         fonts.Measure(leftText, kFaceRegular, px));
    const float centerRight = statusRect.w > S(460.0f) ? rightX - S(12.0f) : statusRect.right() - S(12.0f);
    const float centerX = std::max(centerLeft + S(12.0f), leftX + statusRect.w * 0.42f);
    const float centerW = centerRight - centerX;
    if (centerW > S(100.0f)) {
        std::string hint;
        Color hintColor = palette.textMuted;
        if (editing && !editError.empty()) {
            hint = editError;
            hintColor = palette.danger;
        } else if (!toastText.empty() && lastTime < toastUntil) {
            hint = toastText;
            hintColor = palette.copper;
        } else if (!hasDocument) {
            hint = "将 .imaterial 文件拖到标题栏，或双击标题栏选择材质文件";
            hintColor = palette.textMuted;
        } else if (dragMode == DragMode::Wire) {
            hint = "拖到兼容端口松开以连接 · Esc 取消";
            hintColor = palette.textDim;
        } else if (dragMode == DragMode::Pan) {
            hint = "平移画布中…";
            hintColor = palette.textDim;
        } else {
            hint = "拖动端口连接  ·  中键平移  ·  滚轮缩放  ·  右键添加节点";
        }
        const float tw = fonts.Measure(hint, kFaceRegular, px);
        dl.AddTextEllipsized(fonts, centerX + std::max(0.0f, (centerW - tw) * 0.5f),
                             Baseline(statusRect, kFaceRegular, px), hint, kFaceRegular, px,
                             hintColor, centerW);
    }
}

void MaterialEditor::Impl::DrawPopup(DrawList& dl) {
    if (popupKind == PopupKind::None || popupItems.empty()) {
        return;
    }
    DrawLayerScope overlay(dl, DrawLayer::Overlay);
    dl.ResetScissor();
    const float radius = S(10.0f);
    dl.AddRoundedRect({popupRect.x, popupRect.y + S(5.0f), popupRect.w, popupRect.h}, radius,
                      Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 115 : 38)});
    dl.AddRoundedRect(popupRect, radius, palette.popupBg);
    dl.AddRoundedRectOutline(popupRect, radius, std::max(1.0f, S(1.0f)), palette.popupBorder);
    for (size_t i = 0; i < popupItems.size() && i < popupValues.size(); ++i) {
        const Rect item = popupItems[i];
        const bool hovered = static_cast<int>(i) == popupHover;
        if (hovered) {
            dl.AddRoundedRect(item.inset(S(1.0f)), S(6.0f), palette.popupHover);
        }
        if (popupKind == PopupKind::AddNode) {
            const NodeType type = static_cast<NodeType>(popupValues[i]);
            const NodeDesc& info = NodeInfo(type);
            dl.AddCircle({item.x + S(14.0f), item.center().y}, S(4.1f), info.header, 18);
            dl.AddRing({item.x + S(14.0f), item.center().y}, S(5.6f), S(4.8f),
                       WithAlpha(info.header, hovered ? 150 : 55), 20);
            const int px = Px(11.8f);
            dl.AddText(fonts, item.x + S(27.0f), Baseline(item, kFaceRegular, px), info.title,
                       kFaceRegular, px, palette.text);
            const int categoryPx = Px(9.6f);
            const float cw = fonts.Measure(info.category, kFaceRegular, categoryPx);
            dl.AddText(fonts, item.right() - S(9.0f) - cw, Baseline(item, kFaceRegular, categoryPx),
                       info.category, kFaceRegular, categoryPx, palette.textMuted);
        } else if (popupKind == PopupKind::Enum) {
            const int option = popupValues[i];
            const GraphNode* node = FindNode(graph, popupNodeId);
            const int selected =
                node ? static_cast<int>(std::lround(node->params[static_cast<size_t>(popupSlot)])) : -1;
            const int px = Px(11.6f);
            if (option == selected) {
                DrawSmallIconCheck(dl, {item.x + S(6.0f), item.center().y - S(7.0f), S(14.0f), S(14.0f)},
                                   palette.accent);
            }
            dl.AddText(fonts, item.x + S(29.0f),
                       Baseline(item, option == selected ? kFaceBold : kFaceRegular, px),
                       EnumLabel(popupEnumKind, option),
                       option == selected ? kFaceBold : kFaceRegular, px,
                       option == selected ? palette.accentSoftText : palette.text);
        }
    }
}

void MaterialEditor::Impl::DrawSaveDialog(DrawList& dl) {
    if (!saveDialogOpen) {
        saveDialogRect = {};
        saveDialogInputRect = {};
        saveDialogConfirmRect = {};
        saveDialogCancelRect = {};
        return;
    }
    DrawLayerScope overlay(dl, DrawLayer::Overlay);
    dl.ResetScissor();
    dl.AddRect(bodyRect, Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 145 : 72)});
    const float width = std::min(S(430.0f), std::max(S(240.0f), bodyRect.w - S(32.0f)));
    const float height = S(188.0f);
    saveDialogRect = {bodyRect.x + (bodyRect.w - width) * 0.5f,
                      bodyRect.y + (bodyRect.h - height) * 0.5f, width, height};
    const Rect& card = saveDialogRect;
    dl.AddRoundedRect({card.x, card.y + S(5.0f), card.w, card.h}, S(12.0f),
                      Color{0, 0, 0, static_cast<uint8_t>(palette.dark ? 110 : 32)});
    dl.AddRoundedRect(card, S(12.0f), palette.cardBg);
    dl.AddRoundedRectOutline(card, S(12.0f), std::max(1.0f, S(1.0f)), palette.cardBorder);
    const float pad = S(20.0f);
    const float left = card.x + pad;
    const float right = card.right() - pad;
    const Rect titleRect{left, card.y + S(15.0f), right - left, S(24.0f)};
    dl.AddText(fonts, left, Baseline(titleRect, kFaceBold, Px(13.5f)), "保存到材质文件",
               kFaceBold, Px(13.5f), palette.text);
    const Rect hintRect{left, titleRect.bottom() + S(2.0f), right - left, S(18.0f)};
    dl.AddTextEllipsized(fonts, left, Baseline(hintRect, kFaceRegular, Px(10.4f)),
                         "保存位置：项目内任意文件夹（可输入相对路径）", kFaceRegular, Px(10.4f),
                         palette.textMuted, right - left);
    saveDialogInputRect = {left, hintRect.bottom() + S(8.0f), right - left, S(32.0f)};
    const Rect& input = saveDialogInputRect;
    dl.AddRoundedRect(input, S(7.0f), palette.inputBg);
    dl.AddRoundedRectOutline(input, S(7.0f), std::max(1.0f, S(1.25f)),
                             saveDialogError.empty() ? palette.accent : palette.danger);
    const int inputPx = Px(12.0f);
    const float textInset = S(9.0f);
    const float baseline = Baseline(input, kFaceRegular, inputPx);
    dl.SetScissor(input.inset(S(2.0f)));
    if (!saveDialogText.text.empty() && saveDialogText.HasSelection()) {
        const float startX =
            input.x + textInset + fonts.MeasurePrefix(saveDialogText.text,
                                                     saveDialogText.SelectionStart(),
                                                     kFaceRegular, inputPx);
        const float endX =
            input.x + textInset + fonts.MeasurePrefix(saveDialogText.text,
                                                     saveDialogText.SelectionEnd(),
                                                     kFaceRegular, inputPx);
        if (endX > startX) {
            dl.AddRect({startX, input.y + S(4.0f), endX - startX, input.h - S(8.0f)},
                       WithAlpha(palette.accent, 80));
        }
    }
    if (saveDialogText.text.empty()) {
        dl.AddText(fonts, input.x + textInset, baseline, "例如 forge_copper.imaterial",
                   kFaceRegular, inputPx, palette.textMuted);
    } else {
        RawTextScope rawText;
        dl.AddText(fonts, input.x + textInset, baseline, saveDialogText.text, kFaceRegular,
                   inputPx, palette.text);
    }
    const double elapsed = std::max(0.0, lastTime - saveDialogText.blinkStart);
    if (elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58) {
        const float caretX =
            input.x + textInset + fonts.MeasurePrefix(saveDialogText.text,
                                                     saveDialogText.caret, kFaceRegular, inputPx);
        dl.AddRect({caretX, input.y + S(5.0f), std::max(1.0f, S(1.5f)), input.h - S(10.0f)},
                   palette.accent);
    }
    dl.ResetScissor();
    const Rect errorRect{left, input.bottom() + S(5.0f), right - left, S(18.0f)};
    if (!saveDialogError.empty()) {
        dl.AddTextEllipsized(fonts, left, Baseline(errorRect, kFaceRegular, Px(10.5f)),
                             saveDialogError, kFaceRegular, Px(10.5f), palette.danger,
                             right - left);
    } else {
        dl.AddTextEllipsized(fonts, left, Baseline(errorRect, kFaceRegular, Px(10.5f)),
                             "Enter 保存 · Esc 取消；之后修改节点会自动保存到该文件",
                             kFaceRegular, Px(10.5f), palette.textMuted, right - left);
    }
    const float buttonH = S(32.0f);
    const float buttonY = card.bottom() - pad - buttonH;
    saveDialogCancelRect = {right - S(86.0f) - S(8.0f) - S(86.0f), buttonY, S(86.0f), buttonH};
    saveDialogConfirmRect = {right - S(86.0f), buttonY, S(86.0f), buttonH};
    DrawButton(dl, saveDialogCancelRect, "取消", palette.inputBg, palette.inputHover,
               palette.inputHover, palette.text, saveDialogCancelRect.contains(mouseX, mouseY),
               true);
    DrawButton(dl, saveDialogConfirmRect, "保存", palette.accent, palette.accentHover,
               WithAlpha(palette.accentHover, 150), palette.accentText,
               saveDialogConfirmRect.contains(mouseX, mouseY), true);
}

void MaterialEditor::Impl::DrawRightPane(DrawList& dl) {
    inspectorImageDropRect = {};
    if (!showRight || rightPaneRect.w <= 2.0f) {
        return;
    }
    dl.AddRect(rightPaneRect, palette.paneBg);
    dl.AddRect({rightPaneRect.x, rightPaneRect.y, std::max(1.0f, S(1.0f)), rightPaneRect.h},
               palette.separator);
    if (previewCardRect.h > S(40.0f)) {
        DrawPreviewCard(dl);
    }
    if (bottomCardRect.h > S(60.0f)) {
        DrawBottomTabs(dl);
        if (!hasDocument) {
            const Rect view = inspectorViewRect;
            if (view.w > S(40.0f) && view.h > S(40.0f)) {
                dl.SetScissor(view);
                const int px = Px(12.0f);
                const std::string title = "尚未打开材质";
                const int hintPx = Px(10.8f);
                const std::string hint = "打开后可查看节点属性与烘焙贴图";
                const float tw = fonts.Measure(title, kFaceBold, px);
                const float hw = fonts.Measure(hint, kFaceRegular, hintPx);
                const float cy = view.y + std::min(view.h * 0.40f, S(84.0f));
                const Rect titleRect{view.x + std::max(0.0f, (view.w - tw) * 0.5f), cy, tw,
                                     S(22.0f)};
                const Rect hintRect{view.x + std::max(0.0f, (view.w - hw) * 0.5f),
                                    cy + S(24.0f), hw, S(18.0f)};
                dl.AddTextEllipsized(fonts, titleRect.x, Baseline(titleRect, kFaceBold, px), title,
                                     kFaceBold, px, palette.textDim, view.w - S(16.0f));
                dl.AddTextEllipsized(fonts, hintRect.x, Baseline(hintRect, kFaceRegular, hintPx),
                                     hint, kFaceRegular, hintPx, palette.textMuted,
                                     view.w - S(16.0f));
                dl.ResetScissor();
            }
            rightContentHeight = inspectorViewRect.h;
            rightScroll = 0.0f;
        } else if (rightTab == 0) {
            DrawInspector(dl);
        } else {
            DrawBakePanel(dl);
        }
    }
}

void MaterialEditor::Impl::Draw(DrawList& dl, const Rect& body) {
    UpdateLayout(body);
    EnsureLoaded();
    if (previewDirty) {
        EnsurePreview();
    }
    hits.clear();
    inspectorHits.clear();
    bakeStartRect = {};
    for (Rect& rect : bakeResolutionRects) rect = {};
    for (Rect& rect : bakeMapRects) rect = {};
    DrawToolbar(dl);
    DrawCanvas(dl);
    if (showRight) {
        DrawRightPane(dl);
    }
    DrawStatus(dl);
    DrawPopup(dl);
    DrawSaveDialog(dl);
    dl.ResetScissor();
}

// ---------------------------------------------------------------------------
// Public facade
// ---------------------------------------------------------------------------
