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
        bakeJob.message = "烘焙失败：" + message;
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
        bakeJob.message = "已烘焙 " + std::to_string(bakeJob.maps.size()) + " 张贴图 · " +
                          FormatMilliseconds(bakeJob.elapsedMs) + " ms";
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
        return fail("无法写入 " + platform::PathToUtf8(path));
    }
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    out.flush();
    if (!out) {
        return fail("写入贴图失败：" + platform::PathToUtf8(path));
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
        bakeJob.message = "已烘焙 " + std::to_string(bakeJob.maps.size()) + " 张贴图 · " +
                          FormatMilliseconds(bakeJob.elapsedMs) + " ms";
    } else {
        bakeJob.message = "正在烘焙 " + std::to_string(bakeJob.next + 1) + " / " +
                          std::to_string(bakeJob.maps.size()) + " · " + kBakeMapLabels[map] +
                          " 完成";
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
    std::vector<std::string> lines;
    std::string current;
    size_t index = 0;
    while (index < text.size()) {
        const size_t next = Utf8NextIndex(text, index);
        const std::string glyph = text.substr(index, next - index);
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
