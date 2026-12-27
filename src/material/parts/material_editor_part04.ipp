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
        const std::string name = hasPath ? fileName : std::string("未选择图片");
        const Rect nameRect{textX, card.y + S(13.0f), textW, S(20.0f)};
        dl.AddTextEllipsized(fonts, textX, Baseline(nameRect, kFaceBold, namePx), name, kFaceBold,
                             namePx, !hasPath ? palette.textMuted : (failed ? palette.danger : palette.text),
                             textW);
        std::string meta;
        Color metaColor = palette.textMuted;
        if (image) {
            const bool external = std::filesystem::path(node.imagePath).is_absolute();
            meta = std::to_string(image->width) + " × " + std::to_string(image->height) + " · " +
                   (external ? "外部文件" : "项目内文件");
            if (!reachable) {
                meta += " · 未连接输出";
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
                    : ("图片纹理无法加载：" + node.imagePath);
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
               activeJob ? ("正在烘焙 " + std::to_string(bakeJob.next + 1) + " / " +
                            std::to_string(bakeJob.maps.size()))
                         : "开始烘焙",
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
        leftText = "新材质 · 修改后自动保存到 Materials";
        leftColor = palette.textDim;
    } else if (dirty) {
        dotColor = palette.warning;
        leftText = "正在保存…";
        leftColor = palette.textDim;
    } else {
        leftText = "已保存 · " + MaterialRelativeLabel();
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
        hasDocument ? std::to_string(graph.nodes.size()) + " 个节点  ·  " +
                          std::to_string(graph.links.size()) + " 条连接"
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
                         "保存位置：项目目录 / Materials", kFaceRegular, Px(10.4f),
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
        impl_->CommitHistory("添加节点：" + std::string(NodeInfo(type).title));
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
    impl_->SetToast("已恢复到：" + impl_->historyEntries[static_cast<size_t>(index)].label);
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
