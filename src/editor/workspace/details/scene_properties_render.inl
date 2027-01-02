// Scene properties panel, popup, and action submenu drawing.
void EditorWorkspace::DrawScenePropertiesPanel(DrawList& drawList, Panel& panel) {
    SceneUiState& state = panel.scene;
    ClampScenePropertiesScroll(panel);
    const Rect prop = ScenePropertiesRect(panel);
    if (prop.w <= 0.0f || prop.h <= 0.0f) {
        return;
    }
    drawList.AddRect(prop, theme_.editorBg);
    const float padX = S(12.0f);
    const int titlePx = Px(13.0f);
    const Rect titleRect{prop.x + padX, prop.y + S(6.0f), std::max(0.0f, prop.w - padX * 2.0f),
                         S(24.0f)};
    drawList.AddTextEllipsized(fonts_, titleRect.x,
                               BaselineInRect(titleRect, kFaceBold, titlePx), "属性", kFaceBold,
                               titlePx, theme_.text, titleRect.w);

    const float clipTop = titleRect.bottom() + S(2.0f);
    const Rect contentClip{prop.x, clipTop, prop.w, std::max(0.0f, prop.bottom() - clipTop)};
    const int bodyPx = Px(12.0f);
    const int inputPx = Px(13.0f);
    drawList.SetScissor(contentClip);

    if (!state.loaded || panel.scenePath.empty()) {
        const Rect hintRect{prop.x + padX, clipTop + S(8.0f), std::max(0.0f, prop.w - padX * 2.0f),
                            S(24.0f)};
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, bodyPx), "尚未创建场景",
                                   kFaceRegular, bodyPx, theme_.textFaint, hintRect.w);
        drawList.ResetScissor();
        return;
    }
    const SceneObject* active = state.doc.FindObject(state.activeObject);
    if (!active) {
        const Rect hintRect{prop.x + padX, clipTop + S(8.0f), std::max(0.0f, prop.w - padX * 2.0f),
                            S(24.0f)};
        drawList.AddTextEllipsized(fonts_, hintRect.x,
                                   BaselineInRect(hintRect, kFaceRegular, bodyPx), "未选择物体",
                                   kFaceRegular, bodyPx, theme_.textFaint, hintRect.w);
        drawList.ResetScissor();
        return;
    }
    const ScenePropertyLayout& layout = state.propertyLayout;
    const bool overlayOpen = actionMenu_.open || draggingPanelId_ >= 0 || draggingFilesPanelId_ >= 0 ||
                             outlinerDragPanelId_ >= 0 || boneDragPanelId_ >= 0 ||
                             modal_.kind != ModalKind::None ||
                             inlineEdit_.kind != InlineEditKind::None ||
                             HasScenePropertyEdit() ||
                             propertyPopup_.kind != PropertyPopupKind::None;

    auto fieldEditing = [&](ScenePropertyField field, int rendererIndex = 0) {
        return propertyEdit_.field == field && propertyEdit_.panelId == panel.id &&
               propertyEdit_.objectId == active->id &&
               propertyEdit_.rendererIndex == rendererIndex;
    };
    auto drawInputField = [&](const Rect& field, bool editing, float inset,
                              const std::string& displayText, bool allowMultiline = false) {
        Color border = editing ? (propertyEdit_.error.empty() ? theme_.fieldBorderFocus
                                                              : theme_.danger)
                               : theme_.fieldBorder;
        drawList.AddRoundedRect(field, S(5.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)), border);
        bool multilineEdit = false;
        if (editing && propertyEdit_.scriptInstance == -2 &&
            propertyEdit_.field == ScenePropertyField::None && active &&
            active->ui.has_value()) {
            multilineEdit = SceneUiFieldIsMultilineText(
                *active->ui, static_cast<SceneUiField>(propertyEdit_.scriptField));
        }
        const float lineHeight = static_cast<float>(inputPx) * 1.35f;
        const float topPad = S(5.0f);
        if (editing) {
            RefreshScenePropertyEditScroll();
            drawList.SetScissor(field.inset(S(1.0f)));
            const double elapsed = std::max(0.0, time_ - propertyEdit_.blinkStart);
            const bool caretVisible = elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
            if (multilineEdit) {
                std::vector<std::pair<size_t, size_t>> lines;
                size_t lineBegin = 0;
                while (lineBegin <= propertyEdit_.text.size()) {
                    const size_t newline = propertyEdit_.text.find('\n', lineBegin);
                    const size_t lineEnd = newline == std::string::npos
                                               ? propertyEdit_.text.size()
                                               : newline;
                    lines.emplace_back(lineBegin, lineEnd);
                    if (newline == std::string::npos) break;
                    lineBegin = newline + 1;
                }
                const float textStart = field.x + inset - propertyEdit_.scrollX;
                for (size_t i = 0; i < lines.size(); ++i) {
                    const size_t lineBeginPos = lines[i].first;
                    const size_t lineEndPos = lines[i].second;
                    const std::string lineText =
                        propertyEdit_.text.substr(lineBeginPos, lineEndPos - lineBeginPos);
                    const float lineTop =
                        field.y + topPad + static_cast<float>(i) * lineHeight - propertyEdit_.scrollY;
                    if (lineTop + lineHeight < field.y - S(2.0f) ||
                        lineTop > field.bottom() + S(2.0f)) {
                        continue;
                    }
                    if (propertyEdit_.HasSelection()) {
                        const size_t selStart = propertyEdit_.SelectionStart();
                        const size_t selEnd = propertyEdit_.SelectionEnd();
                        const size_t overlapStart = std::max(selStart, lineBeginPos);
                        const size_t overlapEnd = std::min(selEnd, lineEndPos);
                        if (overlapEnd > overlapStart) {
                            const float startX =
                                textStart + fonts_.MeasurePrefix(lineText,
                                                                 overlapStart - lineBeginPos,
                                                                 kFaceRegular, inputPx);
                            const float endX =
                                textStart + fonts_.MeasurePrefix(lineText,
                                                                 overlapEnd - lineBeginPos,
                                                                 kFaceRegular, inputPx);
                            if (endX > startX) {
                                drawList.AddRect({startX, lineTop + S(1.0f), endX - startX,
                                                  lineHeight - S(1.0f)},
                                                 WithAlpha(theme_.accent, 70));
                            }
                        }
                    }
                    if (!lineText.empty()) {
                        RawTextScope rawText;
                        drawList.AddText(fonts_, textStart,
                                         lineTop + fonts_.Ascent(kFaceRegular, inputPx),
                                         lineText, kFaceRegular, inputPx, theme_.text);
                    }
                }
                if (caretVisible) {
                    size_t caret = std::min(propertyEdit_.caret, propertyEdit_.text.size());
                    size_t caretLineStart = caret;
                    if (caret > 0) {
                        const size_t newline = propertyEdit_.text.rfind('\n', caret - 1);
                        caretLineStart = newline == std::string::npos ? 0 : newline + 1;
                    }
                    const size_t newline = propertyEdit_.text.find('\n', caret);
                    const size_t caretLineEnd =
                        newline == std::string::npos ? propertyEdit_.text.size() : newline;
                    const std::string caretLine =
                        propertyEdit_.text.substr(caretLineStart,
                                                  caretLineEnd - caretLineStart);
                    const size_t caretLineIndex = static_cast<size_t>(
                        std::count(propertyEdit_.text.begin(),
                                   propertyEdit_.text.begin() +
                                       static_cast<std::ptrdiff_t>(caretLineStart),
                                   '\n'));
                    const float caretX =
                        textStart + fonts_.MeasurePrefix(caretLine, caret - caretLineStart,
                                                         kFaceRegular, inputPx);
                    const float caretTop =
                        field.y + topPad + static_cast<float>(caretLineIndex) * lineHeight -
                        propertyEdit_.scrollY;
                    drawList.AddRect({caretX, caretTop, std::max(1.0f, S(1.5f)),
                                      lineHeight - S(2.0f)},
                                     theme_.accent);
                }
            } else {
                std::string editText = propertyEdit_.text;
                for (char& c : editText) {
                    if (c == '\n' || c == '\r') c = ' ';
                }
                const float textStart = field.x + inset - propertyEdit_.scrollX;
                const float baseline = BaselineInRect(field, kFaceRegular, inputPx);
                if (!editText.empty() && propertyEdit_.HasSelection()) {
                    const float startX =
                        textStart + fonts_.MeasurePrefix(editText,
                                                         propertyEdit_.SelectionStart(),
                                                         kFaceRegular, inputPx);
                    const float endX =
                        textStart + fonts_.MeasurePrefix(editText,
                                                         propertyEdit_.SelectionEnd(),
                                                         kFaceRegular, inputPx);
                    if (endX > startX) {
                        drawList.AddRect({startX, field.y + S(3.0f), endX - startX,
                                          field.h - S(6.0f)},
                                         WithAlpha(theme_.accent, 70));
                    }
                }
                if (!editText.empty()) {
                    RawTextScope rawText;
                    drawList.AddText(fonts_, textStart, baseline, editText, kFaceRegular,
                                     inputPx, theme_.text);
                }
                if (caretVisible) {
                    const float caretX =
                        textStart + fonts_.MeasurePrefix(editText, propertyEdit_.caret,
                                                         kFaceRegular, inputPx);
                    drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                      field.h - S(8.0f)},
                                     theme_.accent);
                }
            }
            drawList.ResetScissor();
            drawList.SetScissor(contentClip);
        } else if (allowMultiline) {
            drawList.SetScissor(field.inset(S(1.0f)));
            const float textStart = field.x + inset;
            size_t lineBegin = 0;
            float lineTop = field.y + topPad;
            while (lineBegin <= displayText.size() && lineTop < field.bottom()) {
                const size_t newline = displayText.find('\n', lineBegin);
                const size_t lineEnd = newline == std::string::npos
                                           ? displayText.size()
                                           : newline;
                const std::string lineText = displayText.substr(lineBegin, lineEnd - lineBegin);
                if (!lineText.empty()) {
                    drawList.AddText(fonts_, textStart,
                                     lineTop + fonts_.Ascent(kFaceRegular, inputPx),
                                     lineText, kFaceRegular, inputPx, theme_.text);
                }
                if (newline == std::string::npos) break;
                lineBegin = newline + 1;
                lineTop += lineHeight;
            }
            drawList.ResetScissor();
            drawList.SetScissor(contentClip);
        } else {
            const float maxWidth = std::max(0.0f, field.w - inset - S(6.0f));
            if (maxWidth > 0.0f) {
                drawList.AddTextEllipsized(fonts_, field.x + inset,
                                           BaselineInRect(field, kFaceRegular, inputPx), displayText,
                                           kFaceRegular, inputPx, theme_.text, maxWidth);
            }
        }
    };
    auto drawEditableField = [&](const Rect& field, ScenePropertyField fieldId,
                                 const std::string& displayText, int rendererIndex = 0) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        if (fieldId == ScenePropertyField::LightColor && active->light.has_value()) {
            // Unity-style Color swatch: the editable value beside it is the
            // hex colour (#RRGGBB) and updates the swatch live.
            const float swatchSize = std::min(S(14.0f), field.h - S(8.0f));
            const Rect swatch{field.x + S(7.0f), field.y + (field.h - swatchSize) * 0.5f,
                              swatchSize, swatchSize};
            drawList.AddRoundedRect(swatch, S(3.0f),
                                    SceneLightSwatchColor(*active->light));
            drawList.AddRoundedRectOutline(swatch, S(3.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.textDim, 190));
        } else if (fieldId == ScenePropertyField::CameraBackgroundColor &&
                   active->camera.has_value()) {
            const float swatchSize = std::min(S(14.0f), field.h - S(8.0f));
            const Rect swatch{field.x + S(7.0f), field.y + (field.h - swatchSize) * 0.5f,
                              swatchSize, swatchSize};
            drawList.AddRoundedRect(swatch, S(3.0f),
                                    SceneRgbSwatchColor(active->camera->backgroundColor));
            drawList.AddRoundedRectOutline(swatch, S(3.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.textDim, 190));
        }
        drawInputField(field, fieldEditing(fieldId, rendererIndex),
                       S(TextInsetForField(*this, fieldId)), displayText);
    };
    auto drawScriptField = [&](const SceneScriptFieldLayout& scriptField, const Rect& field,
                               const std::string& displayText, bool dropHighlight = false) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        const bool editing = propertyEdit_.scriptInstance == scriptField.instance &&
                             propertyEdit_.scriptField == scriptField.field &&
                             propertyEdit_.scriptComponent == scriptField.component &&
                             propertyEdit_.panelId == panel.id &&
                             propertyEdit_.objectId == active->id;
        drawInputField(field, editing, S(8.0f), displayText);
        if (dropHighlight) {
            drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.5f)),
                                           theme_.accent);
        }
    };
    auto drawOptionField = [&](const Rect& field, const std::string& displayText, bool locked,
                               ScenePropertyField fieldId = ScenePropertyField::None,
                               int uiFieldId = -1) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        const bool popupOpenHere = propertyPopup_.kind == PropertyPopupKind::Dropdown &&
                                   propertyPopup_.panelId == panel.id &&
                                   propertyPopup_.field == fieldId &&
                                   propertyPopup_.uiField == uiFieldId;
        const bool hovered = !locked && !overlayOpen && field.contains(mouseX_, mouseY_);
        drawList.AddRoundedRect(field, S(5.0f),
                                popupOpenHere
                                    ? Mix(theme_.fieldBg, theme_.accent, 0.16f)
                                    : (hovered ? Mix(theme_.fieldBg, theme_.accent, 0.10f)
                                               : theme_.fieldBg));
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                       (hovered || popupOpenHere) ? theme_.fieldBorderFocus
                                                                  : theme_.fieldBorder);
        const float inset = S(9.0f);
        const float reservedRight = locked ? S(8.0f) : S(24.0f);
        const float maxWidth = std::max(0.0f, field.w - inset - reservedRight);
        if (maxWidth > 0.0f) {
            drawList.AddTextEllipsized(fonts_, field.x + inset,
                                       BaselineInRect(field, kFaceRegular, inputPx), displayText,
                                       kFaceRegular, inputPx,
                                       locked ? theme_.textDim : theme_.text, maxWidth);
        }
        if (!locked) {
            const Vec2 center{field.right() - S(13.0f), field.center().y};
            const Vec2 arrow[3] = {{center.x - S(3.5f), center.y - S(2.0f)},
                                   {center.x, center.y + S(2.0f)},
                                   {center.x + S(3.5f), center.y - S(2.0f)}};
            drawList.AddPolyline(arrow, 3, std::max(1.0f, S(1.4f)),
                                 (hovered || popupOpenHere) ? theme_.text : theme_.textDim);
        }
    };
    auto drawUiField = [&](const SceneUiFieldLayout& uiField, const std::string& displayText) {
        if (uiField.rect.w <= 1.0f || uiField.rect.h <= 1.0f) return;
        const SceneUiField field = static_cast<SceneUiField>(uiField.field);
        if (SceneUiFieldEditKind(field) == SceneUiEditKind::Choice) {
            drawOptionField(uiField.rect, displayText, false, ScenePropertyField::None,
                            uiField.field);
            return;
        }
        const bool editing = propertyEdit_.scriptInstance == -2 &&
                             propertyEdit_.scriptField == uiField.field &&
                             propertyEdit_.panelId == panel.id &&
                             propertyEdit_.objectId == active->id;
        const bool multiline = active && active->ui.has_value() &&
                               SceneUiFieldIsMultilineText(
                                   *active->ui, field);
        drawInputField(uiField.rect, editing, S(8.0f), displayText, multiline);
    };
    // Read-only file name on the left plus a 选择 button on the right.
    auto drawMaterialFileField = [&](const Rect& field, const Rect& button,
                                     const std::string& fileName) {
        if (field.w > 1.0f && field.h > 1.0f) {
            drawList.AddRoundedRect(field, S(5.0f), theme_.fieldBg);
            drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                           theme_.fieldBorder);
            const bool empty = fileName.empty();
            const std::string shown = empty ? std::string(Tr("未指定材质文件")) : fileName;
            const float inset = S(9.0f);
            const float maxWidth = std::max(0.0f, field.w - inset - S(6.0f));
            if (maxWidth > 0.0f) {
                drawList.AddTextEllipsized(fonts_, field.x + inset,
                                           BaselineInRect(field, kFaceRegular, inputPx), shown,
                                           kFaceRegular, inputPx,
                                           empty ? theme_.textFaint : theme_.text, maxWidth);
            }
        }
        if (button.w > 1.0f && button.h > 1.0f) {
            const bool hovered = !overlayOpen && button.contains(mouseX_, mouseY_);
            const Color base = Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.16f : 0.10f);
            const Color hover = Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.32f : 0.22f);
            drawList.AddRoundedRect(button, S(5.0f), hovered ? hover : base);
            drawList.AddRoundedRectOutline(button, S(5.0f), std::max(1.0f, S(1.0f)),
                                           hovered ? theme_.fieldBorderFocus
                                                   : WithAlpha(theme_.accent, 150));
            const std::string label = "选择";
            const float textWidth = fonts_.Measure(label, kFaceRegular, inputPx);
            const float textX = button.x + std::max(0.0f, (button.w - textWidth) * 0.5f);
            drawList.AddText(fonts_, textX,
                             BaselineInRect(button, kFaceRegular, inputPx), label,
                             kFaceRegular, inputPx, theme_.text);
        }
    };
    auto drawToggleField = [&](const Rect& field, bool enabledValue) {
        if (field.w <= 1.0f || field.h <= 1.0f) {
            return;
        }
        const bool hovered = !overlayOpen && field.contains(mouseX_, mouseY_);
        drawList.AddRoundedRect(field, S(5.0f),
                                hovered ? Mix(theme_.fieldBg, theme_.accent, 0.10f)
                                        : theme_.fieldBg);
        drawList.AddRoundedRectOutline(field, S(5.0f), std::max(1.0f, S(1.0f)),
                                       hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const float boxSize = std::min(S(15.0f), field.h - S(8.0f));
        const Rect box{field.x + S(8.0f), field.y + (field.h - boxSize) * 0.5f, boxSize,
                       boxSize};
        if (enabledValue) {
            drawList.AddRoundedRect(box, S(3.5f), theme_.accent);
            icons::Check(drawList, box.inset(S(1.0f)),
                         theme_.dark ? Color{0x10, 0x18, 0x22, 255}
                                     : Color{255, 255, 255, 255});
        } else {
            drawList.AddRoundedRect(box, S(3.5f), theme_.fieldBg);
            drawList.AddRoundedRectOutline(box, S(3.5f), std::max(1.0f, S(1.25f)),
                                           hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
        }
        drawList.AddText(fonts_, box.right() + S(9.0f),
                         BaselineInRect(field, kFaceRegular, inputPx),
                         enabledValue ? "开启" : "关闭", kFaceRegular, inputPx,
                         enabledValue ? theme_.text : theme_.textDim);
    };

    // Object name: an object property, not a component.
    const Rect nameRowLabel{prop.x + padX, layout.nameField.y, std::max(0.0f, layout.nameField.x - prop.x - padX),
                            layout.nameField.h};
    drawList.AddTextEllipsized(fonts_, nameRowLabel.x,
                               BaselineInRect(nameRowLabel, kFaceRegular, bodyPx), "名称",
                               kFaceRegular, bodyPx, theme_.textDim, nameRowLabel.w);
    drawEditableField(layout.nameField, ScenePropertyField::Name, active->name);
    if (layout.visibilityButton.w > 1.0f && layout.visibilityButton.h > 1.0f) {
        const Rect eye = layout.visibilityButton;
        const bool hoveredEye = !overlayOpen && eye.contains(mouseX_, mouseY_);
        drawList.AddRoundedRect(eye, S(5.0f),
                                hoveredEye ? Mix(theme_.fieldBg, theme_.accent, 0.14f)
                                           : theme_.fieldBg);
        drawList.AddRoundedRectOutline(eye, S(5.0f), std::max(1.0f, S(1.0f)),
                                       hoveredEye ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const Color eyeColor = active->visible ? theme_.text : theme_.textFaint;
        const Vec2 center = eye.center();
        const float rx = S(8.0f);
        const float ry = S(4.5f);
        Vec2 upper[13];
        Vec2 lower[13];
        for (int i = 0; i <= 12; ++i) {
            const float t = kPi * static_cast<float>(i) / 12.0f;
            upper[i] = {center.x - std::cos(t) * rx, center.y - std::sin(t) * ry};
            lower[i] = {center.x - std::cos(t) * rx, center.y + std::sin(t) * ry};
        }
        const float stroke = std::max(1.1f, S(1.25f));
        drawList.AddPolyline(upper, 13, stroke, eyeColor);
        drawList.AddPolyline(lower, 13, stroke, eyeColor);
        drawList.AddCircle(center, ry * 0.85f, eyeColor, 20);
        if (active->visible) {
            drawList.AddCircle(center, ry * 0.34f, theme_.fieldBg, 16);
        } else {
            drawList.AddLine({center.x - rx * 0.9f, center.y + ry * 0.95f},
                             {center.x + rx * 0.9f, center.y - ry * 0.95f},
                             std::max(1.4f, S(1.6f)), theme_.danger);
        }
    }

    // "组件" category.
    const Rect componentsHeader = layout.componentsHeader;
    const bool componentsHover = !overlayOpen && componentsHeader.w > 0.0f &&
                                 componentsHeader.contains(mouseX_, mouseY_);
    if (componentsHover) {
        drawList.AddRoundedRect(componentsHeader.inset(S(1.0f)), S(5.0f), theme_.rowHover);
    }
    const float chevronSize = S(16.0f);
    const Rect componentsChevron{componentsHeader.x + S(2.0f),
                                 componentsHeader.center().y - chevronSize * 0.5f, chevronSize,
                                 chevronSize};
    icons::Chevron(drawList, componentsChevron, state.componentsExpanded, theme_.textDim);
    drawList.AddText(fonts_, componentsHeader.x + S(22.0f),
                     BaselineInRect(componentsHeader, kFaceBold, bodyPx), "组件", kFaceBold,
                     bodyPx, theme_.text);
    {
        const bool linked = !active->linkedSceneFile.empty();
        const std::string countText =
            linked ? "关联 · 只读" : std::to_string(active->components.size());
        const float countWidth = fonts_.Measure(countText, kFaceRegular, bodyPx);
        drawList.AddText(fonts_, componentsHeader.right() - S(8.0f) - countWidth,
                         BaselineInRect(componentsHeader, kFaceRegular, bodyPx), countText,
                         kFaceRegular, bodyPx, theme_.textFaint);
    }

    if (state.componentsExpanded) {
        const Rect card = layout.transformCard;
        if (card.w > 1.0f && card.h > 1.0f) {
            drawList.AddRoundedRect(card, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(card, S(7.0f), std::max(1.0f, S(1.0f)), theme_.divider);
        }
        const Rect header = layout.transformHeader;
        const bool headerHover = !overlayOpen && header.w > 0.0f &&
                                 header.contains(mouseX_, mouseY_);
        const Rect transformChevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                    chevronSize, chevronSize};
        icons::Chevron(drawList, transformChevron, state.transformExpanded, theme_.textDim);
        drawList.AddText(fonts_, header.x + S(22.0f),
                         BaselineInRect(header, kFaceBold, titlePx), "Transform", kFaceBold,
                         titlePx, headerHover ? theme_.text : theme_.text);
        const float transformWidth = fonts_.Measure("Transform", kFaceBold, titlePx);
        const Rect subRect{header.x + S(22.0f) + transformWidth + S(8.0f), header.y,
                           std::max(0.0f, header.right() - (header.x + S(22.0f) + transformWidth + S(8.0f))),
                           header.h};
        if (subRect.w > 0.0f) {
            drawList.AddTextEllipsized(fonts_, subRect.x,
                                       BaselineInRect(subRect, kFaceRegular, bodyPx),
                                       active->linkedSceneFile.empty() ? "变换" : "只读关联",
                                       kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
        }
        if (state.transformExpanded) {
            static const char* kRowLabels[3] = {"位置", "旋转 (°)", "缩放"};
            for (int row = 0; row < 3; ++row) {
                const Rect firstField = layout.fields[1 + row * 3];
                if (firstField.w <= 1.0f || firstField.h <= 1.0f) {
                    break;
                }
                const Rect labelRect{
                    prop.x + padX + S(8.0f), firstField.y,
                    std::max(0.0f, firstField.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                    firstField.h};
                if (labelRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, labelRect.x,
                                               BaselineInRect(labelRect, kFaceRegular, bodyPx),
                                               kRowLabels[row], kFaceRegular, bodyPx,
                                               theme_.textDim, labelRect.w);
                }
                for (int column = 0; column < 3; ++column) {
                    const ScenePropertyField fieldId =
                        static_cast<ScenePropertyField>(1 + row * 3 + column);
                    const int index = static_cast<int>(fieldId);
                    const Rect field = layout.fields[index];
                    if (field.w <= 1.0f || field.h <= 1.0f) {
                        continue;
                    }
                    drawEditableField(field, fieldId, FormatSceneNumber(SceneFieldValue(*active, fieldId)));
                    const char* axisLabel = column == 0 ? "X" : (column == 1 ? "Y" : "Z");
                    const Rect axisRect{field.x + S(7.0f), field.y, S(12.0f), field.h};
                    const int axisPx = Px(11.0f);
                    drawList.AddText(fonts_, axisRect.x,
                                     BaselineInRect(axisRect, kFaceBold, axisPx), axisLabel,
                                     kFaceBold, axisPx, AxisColorForTheme(theme_, column));
                }
            }
        }
        if (active->mesh.has_value() && layout.meshCard.w > 1.0f) {
            // Mesh component card: shows the stored geometry summary used by
            // Edit Mode (counts are derived from the real vertex / index data).
            const Rect meshCard = layout.meshCard;
            drawList.AddRoundedRect(meshCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(meshCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect header = layout.meshHeader;
            if (header.w > 0.0f && header.h > 0.0f) {
                const bool headerHover = !overlayOpen && header.contains(mouseX_, mouseY_);
                const Rect chevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, state.meshExpanded,
                               headerHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, header.x + S(22.0f),
                                 BaselineInRect(header, kFaceBold, titlePx), "Mesh", kFaceBold,
                                 titlePx, theme_.text);
                const float titleWidth = fonts_.Measure("Mesh", kFaceBold, titlePx);
                const float subX = header.x + S(22.0f) + titleWidth + S(8.0f);
                const Rect removeButton = layout.meshRemoveButton;
                const float subRight = removeButton.w > 1.0f ? removeButton.x - S(4.0f)
                                                             : header.right();
                const Rect subRect{subX, header.y, std::max(0.0f, subRight - subX), header.h};
                if (subRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, subRect.x,
                                               BaselineInRect(subRect, kFaceRegular, bodyPx),
                                               "网格", kFaceRegular, bodyPx, theme_.textFaint,
                                               subRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
            }
            if (state.meshExpanded && layout.meshInfo.w > 1.0f) {
                const SceneMesh& mesh = *active->mesh;
                Vec3 minimum{};
                Vec3 maximum{};
                if (!mesh.vertices.empty()) {
                    minimum = mesh.vertices.front();
                    maximum = minimum;
                    for (const Vec3& vertex : mesh.vertices) {
                        minimum.x = std::min(minimum.x, vertex.x);
                        minimum.y = std::min(minimum.y, vertex.y);
                        minimum.z = std::min(minimum.z, vertex.z);
                        maximum.x = std::max(maximum.x, vertex.x);
                        maximum.y = std::max(maximum.y, vertex.y);
                        maximum.z = std::max(maximum.z, vertex.z);
                    }
                }
                struct MeshInfoRow {
                    const char* label;
                    std::string value;
                };
                const std::vector<MeshInfoRow> rows = {
                    {"顶点", std::to_string(mesh.vertices.size())},
                    {"面", std::to_string(SceneMeshValidPolygonCount(mesh))},
                    {"三角形", std::to_string(SceneMeshValidTriangleCount(mesh))},
                    {"边", std::to_string(SceneMeshEdges(mesh).size())},
                    {"边界大小", FormatSceneNumber(maximum.x - minimum.x) + " × " +
                                     FormatSceneNumber(maximum.y - minimum.y) + " × " +
                                     FormatSceneNumber(maximum.z - minimum.z)},
                };
                const float infoStep = S(27.0f);
                const Rect info = layout.meshInfo;
                for (size_t row = 0; row < rows.size(); ++row) {
                    const float rowY = info.y + static_cast<float>(row) * infoStep;
                    if (rowY + S(24.0f) > info.bottom() + S(1.0f)) {
                        break;
                    }
                    const Rect rowRect{info.x + S(4.0f), rowY, std::max(0.0f, info.w - S(8.0f)),
                                       S(24.0f)};
                    if (row > 0) {
                        drawList.AddRect({rowRect.x, rowRect.y - S(1.5f), rowRect.w,
                                          std::max(1.0f, S(1.0f))},
                                         WithAlpha(theme_.divider, 120));
                    }
                    drawList.AddText(fonts_, rowRect.x + S(4.0f),
                                     BaselineInRect(rowRect, kFaceRegular, bodyPx),
                                     rows[row].label, kFaceRegular, bodyPx, theme_.textDim);
                    const float valueWidth =
                        fonts_.Measure(rows[row].value, kFaceRegular, inputPx);
                    drawList.AddText(fonts_, std::max(rowRect.x + S(4.0f),
                                                     rowRect.right() - S(5.0f) - valueWidth),
                                     BaselineInRect(rowRect, kFaceRegular, inputPx),
                                     rows[row].value, kFaceRegular, inputPx, theme_.text);
                }
            }
        }
        for (size_t rendererIndex = 0; rendererIndex < active->meshRenderers.size();
             ++rendererIndex) {
            if (rendererIndex >= layout.meshRenderers.size()) {
                break;
            }
            const SceneMeshRendererLayout& rendererLayout = layout.meshRenderers[rendererIndex];
            if (rendererLayout.card.w <= 1.0f) {
                continue;
            }
            // One Mesh Renderer card per renderer, reduced to 编号 / 材质文件 / 模式.
            const Rect rendererCard = rendererLayout.card;
            drawList.AddRoundedRect(rendererCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(rendererCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const SceneMeshRenderer& renderer = active->meshRenderers[rendererIndex];
            const bool expanded = rendererIndex < state.meshRendererExpanded.size()
                                      ? state.meshRendererExpanded[rendererIndex]
                                      : true;
            const Rect header = rendererLayout.header;
            if (header.w > 0.0f && header.h > 0.0f) {
                const bool headerHover = !overlayOpen && header.contains(mouseX_, mouseY_);
                const Rect chevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, expanded,
                               headerHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, header.x + S(22.0f),
                                 BaselineInRect(header, kFaceBold, titlePx), "Mesh Renderer",
                                 kFaceBold, titlePx, theme_.text);
                const float titleWidth = fonts_.Measure("Mesh Renderer", kFaceBold, titlePx);
                const float subX = header.x + S(22.0f) + titleWidth + S(8.0f);
                const Rect removeButton = rendererLayout.removeButton;
                const float subRight = removeButton.w > 1.0f ? removeButton.x - S(4.0f)
                                                             : header.right();
                const Rect subRect{subX, header.y, std::max(0.0f, subRight - subX), header.h};
                if (subRect.w > 0.0f) {
                    const std::string subtitle =
                        "#" + std::to_string(rendererIndex + 1) + " · " + renderer.id;
                    drawList.AddTextEllipsized(fonts_, subRect.x,
                                               BaselineInRect(subRect, kFaceRegular, bodyPx),
                                               subtitle, kFaceRegular, bodyPx, theme_.textFaint,
                                               subRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
                if (expanded) {
                    for (const SceneMeshRendererRow& row : BuildSceneMeshRendererRows()) {
                        const Rect field = rendererLayout.fields[static_cast<int>(row.field)];
                        if (field.w <= 1.0f || field.h <= 1.0f) {
                            continue;
                        }
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), field.y,
                            std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            field.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                        if (row.field == ScenePropertyField::MeshRendererMaterialMode) {
                            drawOptionField(field,
                                            FormatMeshRendererFieldValue(renderer, row.field),
                                            false, row.field);
                        } else if (row.field ==
                                   ScenePropertyField::MeshRendererMaterialFile) {
                            const std::string trimmed = TrimSceneMaterialFile(renderer.materialFile);
                            std::string fileName;
                            if (!trimmed.empty()) {
                                const std::filesystem::path storedPath =
                                    platform::PathFromUtf8(trimmed);
                                const std::filesystem::path name = storedPath.filename();
                                fileName = platform::PathToUtf8(name.empty() ? storedPath : name);
                            }
                            drawMaterialFileField(field, rendererLayout.materialFileButton,
                                                  fileName);
                        } else {
                            drawEditableField(field, row.field,
                                              FormatMeshRendererFieldValue(renderer, row.field),
                                              static_cast<int>(rendererIndex));
                        }
                    }
                    // Evaluation status: GPU realtime result, baked atlas or the
                    // reason the material cannot currently be used.
                    const SceneMaterialRuntimePtr runtime = AcquireSceneMaterialRuntime(
                        projectRoot_, renderer.materialFile, renderer.materialMode);
                    std::string status = runtime ? runtime->status : std::string(Tr("材质不可用"));
                    if (runtime && runtime->valid && runtime->mode == SceneMaterialMode::Baked &&
                        renderer.materialMode == SceneMaterialMode::Baked) {
                        const std::string badged = std::string(Tr("已加载 · ")) + status;
                        status = badged;
                    }
                    Color statusColor = theme_.textFaint;
                    if (runtime && runtime->valid) {
                        statusColor = theme_.dark ? Color{0x7D, 0xD3, 0x9A, 255}
                                                  : Color{0x1E, 0x7A, 0x46, 255};
                    } else if (!renderer.materialFile.empty()) {
                        statusColor = theme_.danger;
                    }
                    const Rect statusRect = rendererLayout.statusText;
                    if (statusRect.w > 1.0f && statusRect.h > 1.0f) {
                        const int statusPx = Px(9.8f);
                        drawList.AddTextEllipsized(
                            fonts_, statusRect.x,
                            BaselineInRect(statusRect, kFaceRegular, statusPx), status,
                            kFaceRegular, statusPx, statusColor, statusRect.w);
                    }
                }
            }
        }
        if (active->light.has_value() && layout.lightCard.w > 1.0f) {
            // Light component card: same chrome as Transform, followed by
            // the Unity Light Inspector fields that apply to this light.
            const Rect lightCard = layout.lightCard;
            drawList.AddRoundedRect(lightCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(lightCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect lightHeader = layout.lightHeader;
            if (lightHeader.w > 0.0f && lightHeader.h > 0.0f) {
                const bool lightHeaderHover =
                    !overlayOpen && lightHeader.contains(mouseX_, mouseY_);
                const Rect lightChevron{lightHeader.x + S(2.0f),
                                        lightHeader.center().y - chevronSize * 0.5f,
                                        chevronSize, chevronSize};
                icons::Chevron(drawList, lightChevron, state.lightExpanded,
                               lightHeaderHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, lightHeader.x + S(22.0f),
                                 BaselineInRect(lightHeader, kFaceBold, titlePx), "Light",
                                 kFaceBold, titlePx, theme_.text);
                const float lightTitleWidth = fonts_.Measure("Light", kFaceBold, titlePx);
                const float lightSubX = lightHeader.x + S(22.0f) + lightTitleWidth + S(8.0f);
                const Rect removeButton = layout.lightRemoveButton;
                const float subRight =
                    removeButton.w > 1.0f ? removeButton.x - S(4.0f) : lightHeader.right();
                const Rect lightSubRect{lightSubX, lightHeader.y,
                                        std::max(0.0f, subRight - lightSubX),
                                        lightHeader.h};
                if (lightSubRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, lightSubRect.x,
                                               BaselineInRect(lightSubRect, kFaceRegular, bodyPx),
                                               "光源", kFaceRegular, bodyPx, theme_.textFaint,
                                               lightSubRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover = !overlayOpen &&
                                             removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
                if (state.lightExpanded) {
                    for (const SceneLightRow& row : BuildSceneLightRows(*active)) {
                        const Rect field = layout.fields[static_cast<int>(row.field)];
                        if (field.w <= 1.0f || field.h <= 1.0f) {
                            continue;
                        }
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), field.y,
                            std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            field.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                        const std::string display =
                            FormatLightFieldValue(*active->light, row.field);
                        if (IsLightEnumField(row.field)) {
                            const bool locked = row.field == ScenePropertyField::LightMode &&
                                                active->light->type == SceneLightType::Area;
                            drawOptionField(field, display, locked, row.field);
                        } else {
                            drawEditableField(field, row.field, display);
                        }
                    }
                }
            }
        }
        if (active->camera.has_value() && layout.cameraCard.w > 1.0f) {
            // Camera component card: same chrome as Transform / Light, with
            // the localized Unity Camera Inspector fields.
            const Rect cameraCard = layout.cameraCard;
            drawList.AddRoundedRect(cameraCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(cameraCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect cameraHeader = layout.cameraHeader;
            if (cameraHeader.w > 0.0f && cameraHeader.h > 0.0f) {
                const bool cameraHeaderHover =
                    !overlayOpen && cameraHeader.contains(mouseX_, mouseY_);
                const Rect cameraChevron{cameraHeader.x + S(2.0f),
                                         cameraHeader.center().y - chevronSize * 0.5f,
                                         chevronSize, chevronSize};
                icons::Chevron(drawList, cameraChevron, state.cameraExpanded,
                               cameraHeaderHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, cameraHeader.x + S(22.0f),
                                 BaselineInRect(cameraHeader, kFaceBold, titlePx), "Camera",
                                 kFaceBold, titlePx, theme_.text);
                const float cameraTitleWidth =
                    fonts_.Measure("Camera", kFaceBold, titlePx);
                const float cameraSubX = cameraHeader.x + S(22.0f) + cameraTitleWidth + S(8.0f);
                const Rect removeButton = layout.cameraRemoveButton;
                const float subRight =
                    removeButton.w > 1.0f ? removeButton.x - S(4.0f) : cameraHeader.right();
                const Rect cameraSubRect{cameraSubX, cameraHeader.y,
                                         std::max(0.0f, subRight - cameraSubX),
                                         cameraHeader.h};
                if (cameraSubRect.w > 0.0f) {
                    drawList.AddTextEllipsized(fonts_, cameraSubRect.x,
                                               BaselineInRect(cameraSubRect, kFaceRegular, bodyPx),
                                               "相机", kFaceRegular, bodyPx, theme_.textFaint,
                                               cameraSubRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover = !overlayOpen &&
                                             removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
                if (state.cameraExpanded) {
                    for (const SceneCameraRow& row : BuildSceneCameraRows(*active)) {
                        const Rect field = layout.fields[static_cast<int>(row.field)];
                        if (field.w <= 1.0f || field.h <= 1.0f) {
                            continue;
                        }
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), field.y,
                            std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            field.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                        const std::string display =
                            FormatCameraFieldValue(*active->camera, row.field);
                        if (IsCameraEnumField(row.field)) {
                            drawOptionField(field, display, false, row.field);
                        } else {
                            drawEditableField(field, row.field, display);
                        }
                    }
                }
            }
        }
        if (active->ColliderCount() > 0 && layout.colliderCard.w > 1.0f) {
            // Collider component cards: one header row per Collider; the
            // selected card expands its trigger flag, friction / bounciness
            // and shape parameters. The layout stores the selected card's
            // fields in the shared ScenePropertyField slots.
            const Rect colliderCard = layout.colliderCard;
            drawList.AddRoundedRect(colliderCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(colliderCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const int activeColliderIndex =
                std::clamp(state.activeCollider, 0, active->ColliderCount() - 1);
            const SceneCollider* activeCollider =
                active->ColliderAt(activeColliderIndex);
            for (size_t colliderIndex = 0;
                 colliderIndex < layout.colliderHeaders.size() &&
                 colliderIndex < layout.colliderRemoveButtons.size();
                 ++colliderIndex) {
                const Rect colliderHeader = layout.colliderHeaders[colliderIndex];
                const Rect removeButton = layout.colliderRemoveButtons[colliderIndex];
                if (colliderHeader.w <= 0.0f || colliderHeader.h <= 0.0f) {
                    continue;
                }
                const bool selected =
                    static_cast<int>(colliderIndex) == activeColliderIndex;
                const bool headerHover =
                    !overlayOpen && colliderHeader.contains(mouseX_, mouseY_);
                const Rect chevron{colliderHeader.x + S(2.0f),
                                   colliderHeader.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron,
                               selected ? state.colliderExpanded : false,
                               headerHover ? theme_.text : theme_.textDim);
                const std::string title =
                    colliderIndex == 0 ? std::string("Collider")
                                       : "Collider " + std::to_string(colliderIndex + 1);
                drawList.AddText(fonts_, colliderHeader.x + S(22.0f),
                                 BaselineInRect(colliderHeader, kFaceBold, titlePx), title,
                                 kFaceBold, titlePx,
                                 selected ? theme_.text : theme_.textDim);
                const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
                const float subX = colliderHeader.x + S(22.0f) + titleWidth + S(8.0f);
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
                if (!selected) {
                    const Rect subRect{subX, colliderHeader.y,
                                       std::max(0.0f, removeButton.x - S(4.0f) - subX),
                                       colliderHeader.h};
                    if (subRect.w > 0.0f) {
                        drawList.AddTextEllipsized(
                            fonts_, subRect.x, BaselineInRect(subRect, kFaceRegular, bodyPx),
                            "碰撞体", kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
                    }
                    continue;
                }
                const Rect editShapeButton = layout.colliderEditShapeButton;
                if (editShapeButton.w > 1.0f && editShapeButton.h > 1.0f) {
                    const bool editHover =
                        !overlayOpen && editShapeButton.contains(mouseX_, mouseY_);
                    const Color editBg =
                        state.colliderEditMode
                            ? Mix(theme_.fieldBg, theme_.accent, 0.45f)
                            : (editHover ? Mix(theme_.fieldBg, theme_.accent, 0.25f)
                                         : Mix(theme_.fieldBg, theme_.accent, 0.12f));
                    drawList.AddRoundedRect(editShapeButton, S(5.0f), editBg);
                    drawList.AddRoundedRectOutline(
                        editShapeButton, S(5.0f), std::max(1.0f, S(1.0f)),
                        state.colliderEditMode ? theme_.accent
                                               : WithAlpha(theme_.accent, 150));
                    const std::string editLabel = "G/R/S 编辑";
                    const float editTextW =
                        fonts_.Measure(editLabel, kFaceRegular, inputPx);
                    drawList.AddText(
                        fonts_,
                        editShapeButton.x +
                            std::max(0.0f, (editShapeButton.w - editTextW) * 0.5f),
                        BaselineInRect(editShapeButton, kFaceRegular, inputPx), editLabel,
                        kFaceRegular, inputPx, theme_.text);
                }
                const float subRight =
                    editShapeButton.w > 1.0f
                        ? editShapeButton.x - S(4.0f)
                        : (removeButton.w > 1.0f ? removeButton.x - S(4.0f)
                                                 : colliderHeader.right());
                const Rect subRect{subX, colliderHeader.y,
                                   std::max(0.0f, subRight - subX), colliderHeader.h};
                if (subRect.w > 0.0f) {
                    const std::string subtitle =
                        std::string(Tr("碰撞体 ")) + std::to_string(activeColliderIndex + 1) + " / " +
                        std::to_string(active->ColliderCount());
                    drawList.AddTextEllipsized(
                        fonts_, subRect.x, BaselineInRect(subRect, kFaceRegular, bodyPx),
                        subtitle, kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
                }
            }
            if (activeCollider != nullptr && state.colliderExpanded) {
                for (const SceneLightRow& row :
                     BuildSceneColliderRows(*active, activeColliderIndex)) {
                    const ScenePropertyField base = ScenePropertyVectorBase(row.field);
                    if (base != ScenePropertyField::None) {
                        const Rect firstField = layout.fields[static_cast<int>(base)];
                        if (firstField.w <= 1.0f || firstField.h <= 1.0f) continue;
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), firstField.y,
                            std::max(0.0f,
                                     firstField.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            firstField.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                        for (int axis = 0; axis < 3; ++axis) {
                            const ScenePropertyField field = static_cast<ScenePropertyField>(
                                static_cast<int>(base) + axis);
                            const Rect fieldRect = layout.fields[static_cast<int>(field)];
                            drawEditableField(fieldRect, field,
                                              FormatColliderFieldValue(*activeCollider, field));
                        }
                        continue;
                    }
                    const Rect field = layout.fields[static_cast<int>(row.field)];
                    if (field.w <= 1.0f || field.h <= 1.0f) continue;
                    const Rect labelRect{
                        prop.x + padX + S(8.0f), field.y,
                        std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                        field.h};
                    if (labelRect.w > 0.0f) {
                        drawList.AddTextEllipsized(
                            fonts_, labelRect.x,
                            BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                            kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                    }
                    if (IsColliderEnumField(row.field)) {
                        drawOptionField(
                            field, FormatColliderFieldValue(*activeCollider, row.field), false,
                            row.field);
                    } else if (row.field == ScenePropertyField::ColliderIsTrigger) {
                        drawToggleField(field, activeCollider->isTrigger);
                    } else {
                        drawEditableField(
                            field, row.field,
                            FormatColliderFieldValue(*activeCollider, row.field));
                    }
                }
            }
        }
        if (active->rigidbody.has_value() && layout.rigidbodyCard.w > 1.0f) {
            // Rigidbody component card: mass, drag and gravity switch.
            const Rect rigidbodyCard = layout.rigidbodyCard;
            drawList.AddRoundedRect(rigidbodyCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(rigidbodyCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect rigidbodyHeader = layout.rigidbodyHeader;
            if (rigidbodyHeader.w > 0.0f && rigidbodyHeader.h > 0.0f) {
                const bool headerHover =
                    !overlayOpen && rigidbodyHeader.contains(mouseX_, mouseY_);
                const Rect chevron{rigidbodyHeader.x + S(2.0f),
                                   rigidbodyHeader.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, state.rigidbodyExpanded,
                               headerHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, rigidbodyHeader.x + S(22.0f),
                                 BaselineInRect(rigidbodyHeader, kFaceBold, titlePx),
                                 "Rigidbody", kFaceBold, titlePx, theme_.text);
                const float titleWidth = fonts_.Measure("Rigidbody", kFaceBold, titlePx);
                const float subX = rigidbodyHeader.x + S(22.0f) + titleWidth + S(8.0f);
                const Rect removeButton = layout.rigidbodyRemoveButton;
                const float subRight =
                    removeButton.w > 1.0f ? removeButton.x - S(4.0f) : rigidbodyHeader.right();
                const Rect subRect{subX, rigidbodyHeader.y, std::max(0.0f, subRight - subX),
                                   rigidbodyHeader.h};
                if (subRect.w > 0.0f) {
                    drawList.AddTextEllipsized(
                        fonts_, subRect.x, BaselineInRect(subRect, kFaceRegular, bodyPx), "刚体",
                        kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
                if (state.rigidbodyExpanded) {
                    for (const SceneLightRow& row : BuildSceneRigidbodyRows(*active)) {
                        const Rect field = layout.fields[static_cast<int>(row.field)];
                        if (field.w <= 1.0f || field.h <= 1.0f) continue;
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), field.y,
                            std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            field.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), row.label,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                        if (row.field == ScenePropertyField::RigidbodyUseGravity) {
                            drawToggleField(field, active->rigidbody->useGravity);
                        } else if (row.field == ScenePropertyField::RigidbodyInterpolate) {
                            drawToggleField(field, active->rigidbody->interpolate);
                        } else {
                            drawEditableField(field, row.field,
                                              FormatRigidbodyFieldValue(*active->rigidbody,
                                                                        row.field));
                        }
                    }
                }
            }
        }
        // Attached C++ script components.
        for (size_t scriptIndex = 0;
             scriptIndex < active->scripts.size() && scriptIndex < layout.scripts.size();
             ++scriptIndex) {
            const SceneScriptInstance& script = active->scripts[scriptIndex];
            const SceneScriptLayout& scriptLayout = layout.scripts[scriptIndex];
            if (scriptLayout.card.w <= 1.0f || scriptLayout.card.h <= 1.0f) {
                continue;
            }
            drawList.AddRoundedRect(scriptLayout.card, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(scriptLayout.card, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect header = scriptLayout.header;
            if (header.w > 0.0f && header.h > 0.0f) {
                const bool headerHover = !overlayOpen && header.contains(mouseX_, mouseY_);
                const Rect chevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, true,
                               headerHover ? theme_.text : theme_.textDim);
                const std::string title = script.className.empty() ? script.path : script.className;
                drawList.AddTextEllipsized(fonts_, header.x + S(22.0f),
                                           BaselineInRect(header, kFaceBold, titlePx), title,
                                           kFaceBold, titlePx, theme_.text,
                                           std::max(0.0f, header.w - S(30.0f)));
                const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
                const float subX = header.x + S(22.0f) + titleWidth + S(8.0f);
                const Rect removeButton = scriptLayout.removeButton;
                const float subRight =
                    removeButton.w > 1.0f ? removeButton.x - S(4.0f) : header.right();
                const Rect subRect{subX, header.y, std::max(0.0f, subRight - subX), header.h};
                if (subRect.w > S(4.0f)) {
                    drawList.AddTextEllipsized(fonts_, subRect.x,
                                               BaselineInRect(subRect, kFaceRegular, bodyPx),
                                               script.path, kFaceRegular, bodyPx,
                                               theme_.textFaint, subRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
            }
            for (const SceneScriptFieldLayout& fieldLayout : scriptLayout.fields) {
                if (fieldLayout.instance < 0 ||
                    static_cast<size_t>(fieldLayout.instance) >= active->scripts.size()) {
                    continue;
                }
                const SceneScriptInstance& owner =
                    active->scripts[static_cast<size_t>(fieldLayout.instance)];
                if (fieldLayout.field < 0 ||
                    static_cast<size_t>(fieldLayout.field) >= owner.fields.size()) {
                    continue;
                }
                const SceneScriptField& field =
                    owner.fields[static_cast<size_t>(fieldLayout.field)];
                const int element = fieldLayout.component >= 0 && fieldLayout.component < 4
                                        ? fieldLayout.component
                                        : 0;
                if (fieldLayout.component <= 0) {
                    const Rect labelRect{prop.x + padX + S(8.0f), fieldLayout.rect.y,
                                         std::max(0.0f, fieldLayout.rect.x -
                                                            (prop.x + padX + S(8.0f)) - S(4.0f)),
                                         fieldLayout.rect.h};
                    if (labelRect.w > 0.0f) {
                        drawList.AddTextEllipsized(
                            fonts_, labelRect.x,
                            BaselineInRect(labelRect, kFaceRegular, bodyPx), field.name,
                            kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                    }
                }
                std::string display;
                if (fieldLayout.type == static_cast<int>(intro::ScriptFieldType::Bool)) {
                    display = field.value[element] != 0.0f ? "true" : "false";
                } else if (fieldLayout.type == static_cast<int>(intro::ScriptFieldType::Int)) {
                    display = std::to_string(static_cast<int>(field.value[element]));
                } else if (fieldLayout.type ==
                           static_cast<int>(intro::ScriptFieldType::GameObject)) {
                    const int objectId = static_cast<int>(field.value[element]);
                    const SceneObject* referenced =
                        objectId >= 0 ? state.doc.FindObject(objectId) : nullptr;
                    display = referenced != nullptr ? referenced->name : std::string(Tr("无"));
                } else if (fieldLayout.type ==
                           static_cast<int>(intro::ScriptFieldType::String)) {
                    display = field.text;
                } else {
                    display = FormatSceneNumber(field.value[element]);
                }
                const bool dropHighlight =
                    outlinerDragPanelId_ >= 0 && outlinerDropScriptValid_ &&
                    outlinerDropScriptPanelId_ == panel.id &&
                    outlinerDropScriptInstance_ == fieldLayout.instance &&
                    outlinerDropScriptField_ == fieldLayout.field;
                drawScriptField(fieldLayout, fieldLayout.rect, display, dropHighlight);
            }
        }
        if (active->ui.has_value() && layout.ui.card.w > 1.0f && layout.ui.card.h > 1.0f) {
            const SceneUiElement& ui = *active->ui;
            drawList.AddRoundedRect(layout.ui.card, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(layout.ui.card, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect header = layout.ui.header;
            if (header.w > 0.0f && header.h > 0.0f) {
                const bool headerHover = !overlayOpen && header.contains(mouseX_, mouseY_);
                const Rect chevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, true,
                               headerHover ? theme_.text : theme_.textDim);
                const std::string title = SceneUiWidgetTypeDisplayName(ui.type);
                drawList.AddTextEllipsized(fonts_, header.x + S(22.0f),
                                           BaselineInRect(header, kFaceBold, titlePx), title,
                                           kFaceBold, titlePx, theme_.text, S(150.0f));
                const float titleWidth = fonts_.Measure(title, kFaceBold, titlePx);
                const float subX = header.x + S(22.0f) + titleWidth + S(8.0f);
                const Rect removeButton = layout.ui.removeButton;
                const float subRight =
                    removeButton.w > 1.0f ? removeButton.x - S(4.0f) : header.right();
                const Rect subRect{subX, header.y, std::max(0.0f, subRight - subX), header.h};
                if (subRect.w > S(4.0f)) {
                    const std::string subLabel =
                        ui.type == SceneUiWidgetType::Panel
                            ? (ui.hud ? "HUD · 屏幕空间" : "世界空间")
                            : std::string(Tr("面板子物体"));
                    drawList.AddTextEllipsized(fonts_, subRect.x,
                                               BaselineInRect(subRect, kFaceRegular, bodyPx),
                                               subLabel,
                                               kFaceRegular, bodyPx, theme_.textFaint, subRect.w);
                }
                if (removeButton.w > 1.0f && removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
            }
            const std::vector<SceneUiRow> rows = BuildSceneUiRows(*active);
            for (size_t i = 0; i < layout.ui.fields.size(); ++i) {
                const SceneUiFieldLayout& fieldLayout = layout.ui.fields[i];
                const SceneUiField field = static_cast<SceneUiField>(fieldLayout.field);
                const std::string label =
                    i < rows.size() && static_cast<int>(rows[i].field) == fieldLayout.field
                        ? rows[i].label
                        : std::string();
                if (fieldLayout.rect.w > 1.0f) {
                    const bool multilineField = SceneUiFieldIsMultilineText(ui, field);
                    const Rect labelRect{
                        prop.x + padX + S(8.0f), fieldLayout.rect.y,
                        std::max(0.0f, fieldLayout.rect.x -
                                           (prop.x + padX + S(8.0f)) - S(4.0f)),
                        multilineField ? std::min(fieldLayout.rect.h, S(24.0f))
                                       : fieldLayout.rect.h};
                    if (labelRect.w > 0.0f) {
                        drawList.AddTextEllipsized(
                            fonts_, labelRect.x,
                            BaselineInRect(labelRect, kFaceRegular, bodyPx), label,
                            kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                    }
                }
                const std::string display = SceneUiFieldDisplay(ui, field);
                const SceneUiEditKind kind = SceneUiFieldEditKind(field);
                if (kind == SceneUiEditKind::Toggle) {
                    const bool enabledValue =
                        display == "显示" || display == "开启" || display == "选中";
                    drawToggleField(fieldLayout.rect, enabledValue);
                } else if (kind == SceneUiEditKind::File) {
                    if (fieldLayout.rect.w > 1.0f && fieldLayout.rect.h > 1.0f) {
                        drawList.AddRoundedRect(fieldLayout.rect, S(5.0f), theme_.fieldBg);
                        drawList.AddRoundedRectOutline(fieldLayout.rect, S(5.0f),
                                                       std::max(1.0f, S(1.0f)),
                                                       theme_.fieldBorder);
                        std::string shown = "未指定";
                        if (!display.empty()) {
                            shown = platform::WideToUtf8(
                                std::filesystem::path(platform::Utf8ToWide(display))
                                    .filename()
                                    .wstring());
                        }
                        const float maxWidth =
                            std::max(0.0f, fieldLayout.rect.w - S(8.0f) - S(6.0f));
                        if (maxWidth > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, fieldLayout.rect.x + S(8.0f),
                                BaselineInRect(fieldLayout.rect, kFaceRegular, inputPx), shown,
                                kFaceRegular, inputPx,
                                display.empty() ? theme_.textFaint : theme_.text, maxWidth);
                        }
                    }
                    if (fieldLayout.pickerButton.w > 1.0f && fieldLayout.pickerButton.h > 1.0f) {
                        const Rect button = fieldLayout.pickerButton;
                        const bool hovered = !overlayOpen && button.contains(mouseX_, mouseY_);
                        const Color base =
                            Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.16f : 0.10f);
                        const Color hover =
                            Mix(theme_.fieldBg, theme_.accent, theme_.dark ? 0.32f : 0.22f);
                        drawList.AddRoundedRect(button, S(5.0f), hovered ? hover : base);
                        drawList.AddRoundedRectOutline(
                            button, S(5.0f), std::max(1.0f, S(1.0f)),
                            hovered ? theme_.fieldBorderFocus : WithAlpha(theme_.accent, 150));
                        const std::string pickLabel = "选择";
                        const float pickWidth =
                            fonts_.Measure(pickLabel, kFaceRegular, inputPx);
                        drawList.AddText(
                            fonts_, button.x + std::max(0.0f, (button.w - pickWidth) * 0.5f),
                            BaselineInRect(button, kFaceRegular, inputPx), pickLabel,
                            kFaceRegular, inputPx, theme_.text);
                    }
                } else {
                    drawUiField(fieldLayout, display);
                }
            }
        }
        // Skeleton card: bone list, selected bone head/tail fields, add button.
        if (layout.boneCard.w > 1.0f && layout.boneCard.h > 1.0f) {
            drawList.AddRoundedRect(layout.boneCard, S(7.0f), WithAlpha(theme_.navBg, 150));
            drawList.AddRoundedRectOutline(layout.boneCard, S(7.0f), std::max(1.0f, S(1.0f)),
                                           theme_.divider);
            const Rect header = layout.boneHeader;
            if (header.w > 0.0f && header.h > 0.0f) {
                const bool headerHover = !overlayOpen && header.contains(mouseX_, mouseY_);
                const Rect chevron{header.x + S(2.0f), header.center().y - chevronSize * 0.5f,
                                   chevronSize, chevronSize};
                icons::Chevron(drawList, chevron, state.bonesExpanded,
                               headerHover ? theme_.text : theme_.textDim);
                drawList.AddText(fonts_, header.x + S(22.0f),
                                 BaselineInRect(header, kFaceBold, titlePx), "骨骼", kFaceBold,
                                 titlePx, theme_.text);
                const float titleWidth = fonts_.Measure("骨骼", kFaceBold, titlePx);
                const std::string countText =
                    std::to_string(active->bones.size()) + Tr(" 根");
                const Rect countRect{header.x + S(22.0f) + titleWidth + S(8.0f), header.y,
                                     S(64.0f), header.h};
                drawList.AddTextEllipsized(fonts_, countRect.x,
                                           BaselineInRect(countRect, kFaceRegular, bodyPx),
                                           countText, kFaceRegular, bodyPx, theme_.textFaint,
                                           countRect.w);
                const Rect removeButton = layout.boneRemoveButton;
                if (state.selectedBone >= 0 && removeButton.w > 1.0f &&
                    removeButton.h > 1.0f) {
                    const bool removeHover =
                        !overlayOpen && removeButton.contains(mouseX_, mouseY_);
                    if (removeHover) {
                        drawList.AddRoundedRect(removeButton, S(5.0f),
                                                WithAlpha(theme_.danger, 34));
                    }
                    icons::Close(drawList, removeButton.inset(S(5.0f)),
                                 removeHover ? theme_.danger : theme_.textDim);
                }
            }
            if (state.bonesExpanded) {
                for (size_t b = 0; b < layout.boneRows.size() &&
                                   b < layout.boneRowBones.size(); ++b) {
                    const Rect& row = layout.boneRows[b];
                    const int boneIndex = layout.boneRowBones[b];
                    const bool isRootRow = boneIndex < 0;
                    const bool selected = !isRootRow && state.selectedBone == boneIndex;
                    if (selected) {
                        drawList.AddRoundedRect(row, S(4.0f),
                                                WithAlpha(theme_.accent, 46));
                        drawList.AddRect({row.x, row.y, S(2.0f), row.h}, theme_.accent);
                    } else if (!overlayOpen && row.contains(mouseX_, mouseY_)) {
                            drawList.AddRoundedRect(row, S(4.0f),
                                                    WithAlpha(theme_.rowHover, 150));
                    }
                    const bool dropHere =
                        boneDragPanelId_ == panel.id && boneDropTargetIndex_ == boneIndex;
                    if (dropHere) {
                        const Color highlight =
                            boneDropValid_ ? theme_.accent : theme_.danger;
                        drawList.AddRoundedRect(row, S(4.0f),
                                                WithAlpha(highlight, boneDropValid_ ? 52 : 34));
                        drawList.AddRoundedRectOutline(row, S(4.0f),
                                                       std::max(1.0f, S(1.3f)), highlight);
                    }
                    bool hasChildren = false;
                    if (isRootRow) {
                        hasChildren = !active->bones.empty();
                    } else {
                        for (const SceneBone& candidate : active->bones) {
                            if (candidate.parent == boneIndex) {
                                hasChildren = true;
                                break;
                            }
                        }
                    }
                    if (hasChildren) {
                        const bool collapsed = state.collapsedBones.count(boneIndex) > 0;
                        const Rect hit = BoneRowChevronRect(panel, b);
                        const Rect chevron{hit.x + S(3.0f), hit.center().y - S(5.0f),
                                           S(10.0f), S(10.0f)};
                        icons::Chevron(drawList, chevron, !collapsed,
                                       selected ? theme_.accent : theme_.textDim);
                    }
                    std::string label = isRootRow
                                            ? std::string(Tr("根"))
                                            : active->bones[static_cast<size_t>(boneIndex)].name;
                    const float textX = BoneRowLabelX(panel, b);
                    drawList.AddTextEllipsized(
                        fonts_, textX,
                        BaselineInRect(row, kFaceRegular, bodyPx), label, kFaceRegular,
                        bodyPx, selected ? theme_.accent
                                         : (isRootRow ? theme_.textFaint : theme_.textDim),
                        std::max(0.0f, row.right() - S(8.0f) - textX));
                }
                if (state.selectedBone >= 0 &&
                    static_cast<size_t>(state.selectedBone) < active->bones.size()) {
                    static const char* kBoneRowLabels[3] = {"起点", "终点", "姿态"};
                    for (int row = 0; row < 3; ++row) {
                        const int firstIndex =
                            static_cast<int>(ScenePropertyField::BoneHeadX) + row * 3;
                        const Rect firstField = layout.fields[firstIndex];
                        if (firstField.w <= 1.0f || firstField.h <= 1.0f) {
                            break;
                        }
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), firstField.y,
                            std::max(0.0f,
                                     firstField.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            firstField.h};
                        if (labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx),
                                kBoneRowLabels[row], kFaceRegular, bodyPx, theme_.textDim,
                                labelRect.w);
                        }
                        for (int column = 0; column < 3; ++column) {
                            const ScenePropertyField fieldId =
                                static_cast<ScenePropertyField>(firstIndex + column);
                            const Rect field = layout.fields[static_cast<int>(fieldId)];
                            if (field.w <= 1.0f || field.h <= 1.0f) {
                                continue;
                            }
                            drawEditableField(
                                field, fieldId,
                                FormatSceneNumber(SceneFieldValue(
                                    *active, fieldId, state.selectedBone)));
                        }
                    }
                    const SceneBone& constraintBone =
                        active->bones[static_cast<size_t>(state.selectedBone)];
                    const SceneBoneChildOf& constraint = constraintBone.childOf;
                    const auto drawBoneRowLabel = [&](ScenePropertyField fieldId,
                                                      const char* text) {
                        const Rect field = layout.fields[static_cast<int>(fieldId)];
                        const Rect labelRect{
                            prop.x + padX + S(8.0f), field.y,
                            std::max(0.0f, field.x - (prop.x + padX + S(8.0f)) - S(4.0f)),
                            field.h};
                        if (field.w > 1.0f && labelRect.w > 0.0f) {
                            drawList.AddTextEllipsized(
                                fonts_, labelRect.x,
                                BaselineInRect(labelRect, kFaceRegular, bodyPx), text,
                                kFaceRegular, bodyPx, theme_.textDim, labelRect.w);
                        }
                    };
                    const Rect toggleField = layout.fields[static_cast<int>(
                        ScenePropertyField::BoneConstraintEnabled)];
                    if (toggleField.w > 1.0f && toggleField.h > 1.0f) {
                        const bool hovered =
                            !overlayOpen && toggleField.contains(mouseX_, mouseY_);
                        drawList.AddRoundedRect(
                            toggleField, S(5.0f),
                            hovered ? Mix(theme_.fieldBg, theme_.accent, 0.10f)
                                    : WithAlpha(theme_.fieldBg, 180));
                        drawList.AddRoundedRectOutline(
                            toggleField, S(5.0f), std::max(1.0f, S(1.0f)),
                            hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
                        const float boxSize = S(14.0f);
                        const Rect box{toggleField.x + S(8.0f),
                                       toggleField.center().y - boxSize * 0.5f, boxSize,
                                       boxSize};
                        drawList.AddRoundedRect(
                            box, S(3.0f),
                            constraint.enabled ? theme_.accent : theme_.fieldBg);
                        drawList.AddRoundedRectOutline(
                            box, S(3.0f), std::max(1.0f, S(1.0f)),
                            constraint.enabled ? theme_.accent : theme_.fieldBorder);
                        if (constraint.enabled) {
                            icons::Check(drawList, box.inset(S(2.5f)), theme_.accentText);
                        }
                        drawList.AddText(
                            fonts_, toggleField.x + S(30.0f),
                            BaselineInRect(toggleField, kFaceRegular, bodyPx),
                            "Child Of 约束", kFaceRegular, bodyPx,
                            constraint.enabled ? theme_.text : theme_.textDim);
                        const std::string badge = constraint.enabled ? "已启用" : "未启用";
                        drawList.AddTextEllipsized(
                            fonts_, toggleField.right() - S(8.0f) -
                                        fonts_.Measure(badge, kFaceRegular, bodyPx),
                            BaselineInRect(toggleField, kFaceRegular, bodyPx), badge,
                            kFaceRegular, bodyPx,
                            constraint.enabled ? theme_.accent : theme_.textFaint,
                            S(70.0f));
                    }
                    if (constraint.enabled) {
                        const SceneObject* target =
                            state.doc.FindObject(constraint.targetObjectId);
                        drawBoneRowLabel(ScenePropertyField::BoneConstraintTargetObject,
                                         "目标");
                        drawOptionField(
                            layout.fields[static_cast<int>(
                                ScenePropertyField::BoneConstraintTargetObject)],
                            target ? Tr(target->name.c_str()) : std::string(Tr("无")), false,
                            ScenePropertyField::BoneConstraintTargetObject);
                        drawBoneRowLabel(ScenePropertyField::BoneConstraintTargetBone,
                                         "目标骨骼");
                        const std::string targetBoneName =
                            target && constraint.targetBone >= 0 &&
                                    static_cast<size_t>(constraint.targetBone) <
                                        target->bones.size()
                                ? target->bones[static_cast<size_t>(constraint.targetBone)].name
                                : std::string(Tr("整个物体"));
                        drawOptionField(
                            layout.fields[static_cast<int>(
                                ScenePropertyField::BoneConstraintTargetBone)],
                            targetBoneName, false,
                            ScenePropertyField::BoneConstraintTargetBone);
                        drawBoneRowLabel(ScenePropertyField::BoneConstraintInfluence,
                                         "影响");
                        const Rect influenceField = layout.fields[static_cast<int>(
                            ScenePropertyField::BoneConstraintInfluence)];
                        if (influenceField.w > 1.0f && influenceField.h > 1.0f) {
                            drawEditableField(
                                influenceField, ScenePropertyField::BoneConstraintInfluence,
                                FormatSceneNumber(constraint.influence));
                        }
                        const auto drawConstraintButton = [&](ScenePropertyField fieldId,
                                                              const char* label) {
                            const Rect button = layout.fields[static_cast<int>(fieldId)];
                            if (button.w <= 1.0f || button.h <= 1.0f) {
                                return;
                            }
                            const bool hovered =
                                !overlayOpen && button.contains(mouseX_, mouseY_);
                            drawList.AddRoundedRect(
                                button, S(5.0f),
                                hovered ? Mix(theme_.fieldBg, theme_.accent, 0.12f)
                                        : WithAlpha(theme_.fieldBg, 170));
                            drawList.AddRoundedRectOutline(
                                button, S(5.0f), std::max(1.0f, S(1.0f)),
                                hovered ? theme_.fieldBorderFocus : theme_.fieldBorder);
                            const float textWidth = fonts_.Measure(label, kFaceRegular, bodyPx);
                            drawList.AddText(
                                fonts_,
                                button.x + std::max(S(4.0f), (button.w - textWidth) * 0.5f),
                                BaselineInRect(button, kFaceRegular, bodyPx), label,
                                kFaceRegular, bodyPx,
                                hovered ? theme_.text : theme_.textDim);
                        };
                        drawConstraintButton(ScenePropertyField::BoneConstraintSetInverse,
                                             "设置逆矩阵");
                        drawConstraintButton(ScenePropertyField::BoneConstraintClearInverse,
                                             "清除逆矩阵");
                    }
                }
                const Rect addBone = layout.boneAddButton;
                if (addBone.w > 1.0f && addBone.h > 1.0f) {
                    const bool addHover = !overlayOpen && addBone.contains(mouseX_, mouseY_);
                    drawList.AddRoundedRect(addBone, S(6.0f),
                                            addHover
                                                ? Mix(theme_.fieldBg, theme_.accent, 0.12f)
                                                : WithAlpha(theme_.fieldBg, 170));
                    drawList.AddRoundedRectOutline(
                        addBone, S(6.0f), std::max(1.0f, S(1.0f)),
                        addHover ? theme_.fieldBorderFocus : theme_.fieldBorder);
                    const float plusSize = S(12.0f);
                    const Rect plusRect{addBone.x + S(10.0f),
                                        addBone.center().y - plusSize * 0.5f, plusSize,
                                        plusSize};
                    icons::Plus(drawList, plusRect, addHover ? theme_.accent : theme_.textDim);
                    drawList.AddText(fonts_, addBone.x + S(30.0f),
                                     BaselineInRect(addBone, kFaceRegular, bodyPx),
                                     "添加骨骼", kFaceRegular, bodyPx,
                                     addHover ? theme_.text : theme_.textDim);
                    const Rect hintRect{addBone.x + S(2.0f),
                                        addBone.bottom() + S(3.0f), addBone.w - S(4.0f),
                                        S(16.0f)};
                    drawList.AddTextEllipsized(
                        fonts_, hintRect.x,
                        BaselineInRect(hintRect, kFaceRegular, bodyPx),
                        "拖动骨骼到另一根骨骼上设置父级 · 拖到「根」解除",
                        kFaceRegular, bodyPx, theme_.textFaint, hintRect.w);
                }
            }
        }
        // Add-component affordance below the last component card.
        const Rect addButton = layout.addComponentButton;
        if (addButton.w > 1.0f && addButton.h > 1.0f) {
            const bool linked = !active->linkedSceneFile.empty();
            const bool addHover =
                !linked && !overlayOpen && addButton.contains(mouseX_, mouseY_);
            drawList.AddRoundedRect(addButton, S(6.0f),
                                    addHover ? Mix(theme_.fieldBg, theme_.accent, 0.12f)
                                             : WithAlpha(theme_.fieldBg, 170));
            drawList.AddRoundedRectOutline(addButton, S(6.0f), std::max(1.0f, S(1.0f)),
                                           addHover ? theme_.fieldBorderFocus
                                                    : theme_.fieldBorder);
            const float plusSize = S(13.0f);
            const Rect plusRect{addButton.x + S(10.0f),
                                addButton.center().y - plusSize * 0.5f, plusSize, plusSize};
            icons::Plus(drawList, plusRect, addHover ? theme_.accent : theme_.textDim);
            drawList.AddText(fonts_, addButton.x + S(30.0f),
                             BaselineInRect(addButton, kFaceRegular, bodyPx),
                             linked ? "关联场景（只读）" : "添加组件",
                             kFaceRegular, bodyPx, addHover ? theme_.text : theme_.textDim);
        }
    }
    drawList.ResetScissor();

    if (HasScenePropertyEdit() && propertyEdit_.panelId == panel.id &&
        propertyEdit_.objectId == active->id && !propertyEdit_.error.empty()) {
        const int errorPx = Px(12.0f);
        const Rect field = ScenePropertyEditFieldRect(panel);
        const float errorWidth = fonts_.Measure(propertyEdit_.error, kFaceRegular, errorPx);
        const float boxWidth =
            std::min(std::max(S(48.0f), errorWidth + S(14.0f)),
                     std::max(S(48.0f), prop.right() - field.x - S(8.0f)));
        const float boxHeight = S(22.0f);
        float boxY = field.bottom() + S(2.0f);
        if (boxY + boxHeight > prop.bottom() - S(2.0f)) {
            boxY = field.y - boxHeight - S(2.0f);
        }
        const Rect box{field.x, boxY, boxWidth, boxHeight};
        drawList.AddRoundedRect(box, S(5.0f), theme_.dialogBg);
        drawList.AddRoundedRectOutline(box, S(5.0f), std::max(1.0f, S(1.0f)), theme_.danger);
        drawList.AddTextEllipsized(fonts_, box.x + S(7.0f),
                                   BaselineInRect(box, kFaceRegular, errorPx), propertyEdit_.error,
                                   kFaceRegular, errorPx, theme_.danger, box.w - S(14.0f));
    }
    DrawPropertyPopup(drawList, panel);
    DrawBoneDragOverlay(drawList, panel);
}

void EditorWorkspace::DrawPropertyPopup(DrawList& drawList, const Panel& panel) {
    if (propertyPopup_.kind == PropertyPopupKind::None || propertyPopup_.panelId != panel.id) {
        return;
    }
    const Rect popup = propertyPopup_.rect;
    if (popup.w <= 0.0f || popup.h <= 0.0f) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    const float radius = S(9.0f);
    const float border = std::max(1.0f, S(1.0f));
    // Soft drop shadow, then the menu surface.
    drawList.AddRoundedRect({popup.x + S(1.0f), popup.y + S(3.0f), popup.w, popup.h}, radius,
                            theme_.shadow);
    drawList.AddRoundedRect(popup, radius, theme_.menuBg);
    drawList.AddRoundedRectOutline(popup, radius, border, theme_.menuBorder);
    const int itemPx = Px(13.0f);
    const int hintPx = Px(11.0f);
    if (propertyPopup_.kind == PropertyPopupKind::ComponentPicker &&
        propertyPopup_.searchRect.w > 1.0f && propertyPopup_.searchRect.h > 1.0f) {
        const Rect search = propertyPopup_.searchRect;
        drawList.AddRoundedRect(search, S(6.0f), theme_.fieldBg);
        drawList.AddRoundedRectOutline(
            search, S(6.0f), std::max(1.0f, S(1.0f)),
            propertyPopup_.searchFocused ? theme_.fieldBorderFocus : theme_.fieldBorder);
        const Rect inner = search.inset(S(9.0f), S(1.0f), S(9.0f), S(1.0f));
        const TextEditState& editor = propertyPopup_.search;
        if (inner.w > 1.0f) {
            const float textWidth =
                fonts_.MeasurePrefix(editor.text, editor.text.size(), kFaceRegular, itemPx);
            const float caretX =
                fonts_.MeasurePrefix(editor.text, editor.caret, kFaceRegular, itemPx);
            const float maxScroll = std::max(0.0f, textWidth - inner.w + S(2.0f));
            propertyPopup_.searchScrollX =
                std::clamp(propertyPopup_.searchScrollX, 0.0f, maxScroll);
            const float originX = inner.x - propertyPopup_.searchScrollX;
            drawList.SetScissor(inner);
            if (editor.HasSelection()) {
                const float startX =
                    originX + fonts_.MeasurePrefix(editor.text, editor.SelectionStart(),
                                                   kFaceRegular, itemPx);
                const float endX =
                    originX + fonts_.MeasurePrefix(editor.text, editor.SelectionEnd(),
                                                   kFaceRegular, itemPx);
                drawList.AddRect({startX, search.y + S(4.0f),
                                  std::max(0.0f, endX - startX), search.h - S(8.0f)},
                                 WithAlpha(theme_.accent, 90));
            }
            const float baseline = BaselineInRect(search, kFaceRegular, itemPx);
            if (editor.text.empty()) {
                drawList.AddText(fonts_, inner.x, baseline, "搜索组件...", kFaceRegular,
                                 itemPx, theme_.textFaint);
            } else {
                RawTextScope rawText;
                drawList.AddText(fonts_, originX, baseline, editor.text, kFaceRegular,
                                 itemPx, theme_.text);
            }
            if (propertyPopup_.searchFocused) {
                const double elapsed =
                    std::fmod(std::max(0.0, time_ - propertyPopup_.searchBlinkStart), 1.05);
                if (elapsed < 0.62) {
                    drawList.AddRect({originX + caretX, search.y + S(5.0f),
                                      std::max(1.0f, S(1.4f)), search.h - S(10.0f)},
                                     theme_.text);
                }
            }
            drawList.ResetScissor();
        }
        if (propertyPopup_.itemCount == 0) {
            const Rect emptyRect{popup.x + S(10.0f), search.y - S(34.0f),
                                 popup.w - S(20.0f), S(30.0f)};
            drawList.AddTextEllipsized(fonts_, emptyRect.x,
                                       BaselineInRect(emptyRect, kFaceRegular, itemPx),
                                       "无匹配组件", kFaceRegular, itemPx, theme_.textFaint,
                                       emptyRect.w);
        }
    }
    for (int i = 0; i < propertyPopup_.itemCount && i < kMaxPropertyPopupItems; ++i) {
        const Rect item = propertyPopup_.items[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        const bool enabled = propertyPopup_.enabled[i];
        const bool hovered = enabled && item.contains(mouseX_, mouseY_);
        const bool pressed = hovered && propertyPopup_.pressedItem == i;
        const bool selected = propertyPopup_.kind == PropertyPopupKind::Dropdown &&
                              propertyPopup_.selectedIndex == i;
        if (pressed) {
            drawList.AddRoundedRect(item, S(6.0f), WithAlpha(theme_.accent, 80));
        } else if (hovered) {
            drawList.AddRoundedRect(item, S(6.0f),
                                    WithAlpha(theme_.menuHover, 235));
        } else if (selected) {
            drawList.AddRoundedRect(item, S(6.0f), WithAlpha(theme_.accent, 24));
        }
        const Color textColor =
            enabled ? (selected ? theme_.accent : theme_.text) : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(11.0f),
                         BaselineInRect(item, kFaceRegular, itemPx), propertyPopup_.labels[i],
                         kFaceRegular, itemPx, textColor);
        const std::string& hint = propertyPopup_.hints[i];
        if (!hint.empty()) {
            const float hintWidth = fonts_.Measure(hint, kFaceRegular, hintPx);
            drawList.AddText(fonts_, item.right() - S(10.0f) - hintWidth,
                             BaselineInRect(item, kFaceRegular, hintPx), hint, kFaceRegular,
                             hintPx, theme_.textFaint);
        }
        if (selected) {
            const float checkSize = S(14.0f);
            const Rect checkRect{item.right() - checkSize - S(10.0f),
                                 item.center().y - checkSize * 0.5f, checkSize, checkSize};
            icons::Check(drawList, checkRect, theme_.accent);
        }
    }
}

void EditorWorkspace::DrawBoneDragOverlay(DrawList& drawList, const Panel& panel) {
    if (boneDragPanelId_ != panel.id || boneDragIndex_ < 0) {
        return;
    }
    const SceneObject* object = panel.scene.doc.FindObject(boneDragObjectId_);
    if (!object || static_cast<size_t>(boneDragIndex_) >= object->bones.size()) {
        return;
    }
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
    const SceneBone& dragged = object->bones[static_cast<size_t>(boneDragIndex_)];
    std::string label;
    Color border = theme_.menuBorder;
    Color textColor = theme_.text;
    if (boneDropTargetIndex_ == -2) {
        label = std::string(Tr("拖动「")) + dragged.name + Tr("」到目标骨骼");
    } else if (boneDropTargetIndex_ == -1) {
        label = boneDropValid_ ? "设为根骨骼（无父级）" : "已经是根骨骼";
        border = boneDropValid_ ? theme_.accent : theme_.menuBorder;
        textColor = boneDropValid_ ? theme_.text : theme_.textDim;
    } else if (boneDropTargetIndex_ >= 0 &&
               static_cast<size_t>(boneDropTargetIndex_) < object->bones.size()) {
        const std::string& parentName =
            object->bones[static_cast<size_t>(boneDropTargetIndex_)].name;
        label = boneDropValid_ ? std::string(Tr("设为「")) + parentName + Tr("」的子骨骼")
                               : std::string(Tr("不能把「")) + parentName + Tr("」设为父级");
        border = boneDropValid_ ? theme_.accent : theme_.danger;
        textColor = boneDropValid_ ? theme_.text : theme_.danger;
    } else {
        return;
    }
    const int px = Px(12.0f);
    const float textWidth = fonts_.Measure(label, kFaceRegular, px);
    const float width = std::max(S(120.0f), textWidth + S(32.0f));
    const float height = S(30.0f);
    const Rect area = WorkArea();
    float x = mouseX_ + S(14.0f);
    float y = mouseY_ + S(16.0f);
    if (x + width > area.right() - S(6.0f)) {
        x = mouseX_ - width - S(10.0f);
    }
    if (y + height > area.bottom() - S(6.0f)) {
        y = mouseY_ - height - S(10.0f);
    }
    const Rect chip{std::max(area.x + S(4.0f), x), std::max(area.y + S(4.0f), y), width,
                    height};
    drawList.AddRoundedRect({chip.x + S(1.0f), chip.y + S(2.0f), chip.w, chip.h}, S(8.0f),
                            WithAlpha(theme_.shadow, 180));
    drawList.AddRoundedRect(chip, S(8.0f), WithAlpha(theme_.menuBg, 242));
    drawList.AddRoundedRectOutline(chip, S(8.0f), std::max(1.0f, S(1.0f)), border);
    drawList.AddTextEllipsized(fonts_, chip.x + S(13.0f),
                               BaselineInRect(chip, kFaceRegular, px), label, kFaceRegular, px,
                               textColor, chip.w - S(26.0f));
}

void EditorWorkspace::DrawActionSubmenu(DrawList& drawList, float alpha, float slide) {
    if (!actionMenu_.open || !actionMenu_.submenuOpen || ContextMenuSubmenuCount() <= 0) {
        return;
    }
    const float subAnimation = EaseOutCubic(actionMenu_.submenuAnim);
    if (subAnimation <= 0.001f) {
        return;
    }
    Rect menu = actionMenu_.submenuRect;
    if (menu.w <= 0.0f || menu.h <= 0.0f) {
        return;
    }
    menu.y -= slide;
    const float subAlpha = alpha * subAnimation;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, subAlpha));
    drawList.AddRoundedRectOutline(menu, radius, border, WithOpacity(theme_.menuBorder, subAlpha));
    const int itemPx = Px(13.0f);
    const int subCount = ContextMenuSubmenuCount();
    for (int i = 0; i < subCount; ++i) {
        Rect item = actionMenu_.submenuItems[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool enabled = actionMenu_.submenuEnabled[i];
        const bool pressed = enabled && actionMenu_.pressedSubmenuItem == i;
        const float hover = pressed ? 1.0f : EaseOutCubic(actionMenu_.submenuItemHover[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230), hover * subAlpha));
        }
        const Color textColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kFaceRegular, itemPx), ContextMenuSubmenuLabel(i),
                         kFaceRegular, itemPx, WithOpacity(textColor, subAlpha));
        if (ContextMenuSubmenuItemHasChild(i)) {
            const std::string arrow = ">";
            const float arrowWidth = fonts_.Measure(arrow, kFaceBold, Px(12.0f));
            drawList.AddText(fonts_, item.right() - S(12.0f) - arrowWidth,
                             BaselineInRect(item, kFaceBold, Px(12.0f)), arrow, kFaceBold,
                             Px(12.0f), WithOpacity(theme_.textDim, subAlpha));
        }
    }
}

void EditorWorkspace::DrawActionChildSubmenu(DrawList& drawList, float alpha, float slide) {
    if (!actionMenu_.open || !actionMenu_.childOpen || ContextMenuChildCount() <= 0) {
        return;
    }
    const float childAnimation = EaseOutCubic(actionMenu_.childAnim);
    if (childAnimation <= 0.001f) {
        return;
    }
    Rect menu = actionMenu_.childRect;
    if (menu.w <= 0.0f || menu.h <= 0.0f) {
        return;
    }
    menu.y -= slide;
    const float childAlpha = alpha * childAnimation;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, childAlpha));
    drawList.AddRoundedRectOutline(menu, radius, border,
                                   WithOpacity(theme_.menuBorder, childAlpha));
    const int itemPx = Px(13.0f);
    const int childCount = ContextMenuChildCount();
    for (int i = 0; i < childCount; ++i) {
        Rect item = actionMenu_.childItems[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool enabled = actionMenu_.childEnabled[i];
        const bool pressed = enabled && actionMenu_.pressedChildItem == i;
        const float hover = pressed ? 1.0f : EaseOutCubic(actionMenu_.childItemHover[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230),
                                                hover * childAlpha));
        }
        const Color textColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kFaceRegular, itemPx),
                         ContextMenuChildLabel(i), kFaceRegular, itemPx,
                         WithOpacity(textColor, childAlpha));
    }
}
