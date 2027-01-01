// Outliner rows, drag overlay, and scene outliner drawing.
void EditorWorkspace::DrawSceneOutliner(DrawList& drawList, Panel& panel) {
    SceneUiState& state = panel.scene;
    if (state.rowsDirty) {
        RebuildOutlinerRows(panel);
    }
    const Rect outliner = SceneOutlinerRect(panel);
    if (outliner.w <= 0.0f || outliner.h <= 0.0f) {
        return;
    }
    const Rect header = OutlinerHeaderRect(panel);
    drawList.AddRect(outliner, theme_.editorBg);
    drawList.AddRect(header, theme_.navBg);
    const float line = std::max(1.0f, S(1.0f));
    drawList.AddRect({header.x, header.bottom() - line, header.w, line}, theme_.divider);
    const int headerPx = Px(12.0f);
    drawList.AddText(fonts_, header.x + S(12.0f),
                     BaselineInRect(header, kFaceBold, headerPx), "场景大纲", kFaceBold,
                     headerPx, theme_.text);

    const Rect list = OutlinerListRect(panel);
    if (list.w <= 0.0f || list.h <= 0.0f) {
        return;
    }
    drawList.SetScissor(list);
    const float rowHeight = S(kOutlinerRowHeight);
    if (rowHeight > 0.0f && !state.rows.empty()) {
        const int total = static_cast<int>(state.rows.size());
        const float top = std::max(0.0f, state.scroll);
        const int firstRow = std::clamp(static_cast<int>(std::floor(top / rowHeight)), 0, total - 1);
        const int lastRow =
            std::min(total - 1, std::max(0, static_cast<int>(std::floor((top + list.h) / rowHeight))));
        for (int row = firstRow; row <= lastRow; ++row) {
            DrawOutlinerRow(drawList, panel, row, list);
        }
    }

    if (inlineEdit_.kind == InlineEditKind::SceneRename && inlineEdit_.panelId == panel.id &&
        !inlineEdit_.error.empty()) {
        const int editRow = OutlinerInlineRowIndex(panel);
        if (editRow >= 0) {
            const Rect rowRect = OutlinerRowRect(panel.id, editRow);
            const Rect field = OutlinerInlineEditRect(panel, editRow);
            const int errorPx = Px(12.0f);
            const float errorWidth = fonts_.Measure(inlineEdit_.error, kFaceRegular, errorPx);
            const float boxWidth = std::min(std::max(S(48.0f), errorWidth + S(14.0f)),
                                            std::max(S(48.0f), list.w - S(8.0f)));
            const float boxHeight = S(24.0f);
            const float minX = list.x + S(4.0f);
            const float maxX = std::max(minX, list.right() - boxWidth - S(8.0f));
            const float boxX = std::clamp(field.x, minX, maxX);
            float boxY = rowRect.bottom() + S(2.0f);
            if (boxY + boxHeight > list.bottom() - S(2.0f)) {
                boxY = rowRect.y - boxHeight - S(2.0f);
            }
            boxY = std::max(list.y + S(2.0f), boxY);
            const Rect box{boxX, boxY, boxWidth, boxHeight};
            drawList.AddRoundedRect(box, S(5.0f), theme_.dialogBg);
            drawList.AddRoundedRectOutline(box, S(5.0f), std::max(1.0f, S(1.0f)),
                                           theme_.danger);
            drawList.AddTextEllipsized(fonts_, box.x + S(7.0f),
                                       BaselineInRect(box, kFaceRegular, errorPx), inlineEdit_.error,
                                       kFaceRegular, errorPx, theme_.danger, box.w - S(14.0f));
        }
    }

    const float content = rowHeight * static_cast<float>(state.rows.size());
    if (content > list.h + 0.5f) {
        const float trackWidth = S(6.0f);
        const float trackX = list.right() - S(6.0f) - trackWidth;
        const float trackY = list.y + S(4.0f);
        const float trackHeight = std::max(0.0f, list.h - S(8.0f));
        if (trackHeight > 0.0f && trackWidth > 0.0f) {
            drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight},
                                    trackWidth * 0.5f, WithAlpha(theme_.rowSeparator, 180));
            const float thumbHeight =
                std::min(trackHeight, std::max(S(26.0f), trackHeight * list.h / content));
            const float maxScroll = std::max(1.0f, content - list.h);
            const float thumbY =
                trackY + (trackHeight - thumbHeight) * Clamp01(state.scroll / maxScroll);
            drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight},
                                    trackWidth * 0.5f, theme_.scrollThumb);
        }
    }
    drawList.ResetScissor();
}

void EditorWorkspace::DrawOutlinerRow(DrawList& drawList, const Panel& panel, int rowIndex,
                                      const Rect& listRect) {
    const SceneUiState& state = panel.scene;
    if (rowIndex < 0 || rowIndex >= static_cast<int>(state.rows.size())) {
        return;
    }
    const OutlinerRow& row = state.rows[rowIndex];
    const float rowHeight = S(kOutlinerRowHeight);
    const Rect rowRect = OutlinerRowRect(panel.id, rowIndex);
    if (rowRect.bottom() < listRect.y || rowRect.y > listRect.bottom()) {
        return;
    }

    const bool editingRow = inlineEdit_.kind == InlineEditKind::SceneRename &&
                            inlineEdit_.panelId == panel.id &&
                            inlineEdit_.sceneTargetId == row.id;
    const bool selected = editingRow || state.selected.count(row.id) > 0;
    const bool active = OutlinerRowActive(panel.id, rowIndex);
    const bool overClose = row.root && panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         outlinerDragPanelId_ < 0 && modal_.kind == ModalKind::None &&
                         inlineEdit_.kind == InlineEditKind::None && !actionMenu_.open &&
                         !HasScenePropertyEdit() && !overClose &&
                         rowRect.contains(mouseX_, mouseY_) &&
                         listRect.contains(mouseX_, mouseY_);
    if (selected) {
        drawList.AddRect(rowRect, theme_.navSelectedBg);
        drawList.AddRect({rowRect.x, rowRect.y + S(4.0f), S(2.0f), rowRect.h - S(8.0f)},
                         theme_.accent);
    } else if (hovered) {
        drawList.AddRect(rowRect, theme_.rowHover);
    }
    if (outlinerDragPanelId_ == panel.id && outlinerDropTargetId_ == row.id &&
        outlinerDropValid_) {
        drawList.AddRect(rowRect, WithAlpha(theme_.accent, 40));
        drawList.AddRoundedRectOutline(rowRect.inset(S(1.0f)), S(4.0f),
                                       std::max(1.0f, S(1.5f)), theme_.accent);
    }

    const bool cutPending = outlinerClipboard_.cut && !outlinerClipboard_.Empty() &&
                            !row.collection && state.selected.count(row.id) > 0;
    const Color textColor =
        cutPending ? theme_.textFaint : (selected ? theme_.navSelectedText : theme_.text);
    const float indentX = rowRect.x + S(kOutlinerBaseIndent) +
                          static_cast<float>(row.depth) * S(kOutlinerIndent);
    const float iconX = indentX + S(18.0f);
    const float iconSize = std::min(S(16.0f), rowRect.h);
    const float textX = iconX + S(16.0f) + S(7.0f);
    const float maxTextWidth = std::max(0.0f, rowRect.right() - S(16.0f) - textX);
    const int textPx = Px(13.0f);
    const int textFace = (row.root || active) ? kFaceBold : kFaceRegular;

    if (row.expandable) {
        const Rect chevronRect = OutlinerChevronRect(panel.id, rowIndex);
        if (!chevronRect.empty()) {
            if (hovered && chevronRect.contains(mouseX_, mouseY_)) {
                drawList.AddRoundedRect(chevronRect, S(5.0f), WithAlpha(theme_.navHover, 200));
            }
            const float inset =
                std::min(S(3.0f), std::min(chevronRect.w, chevronRect.h) * 0.25f);
            icons::Chevron(drawList, chevronRect.inset(inset), row.expanded,
                           selected ? theme_.navSelectedText : theme_.textDim);
        }
    }
    if (iconSize > 2.0f) {
        const Rect iconBox{iconX, rowRect.y + (rowRect.h - iconSize) * 0.5f, iconSize, iconSize};
        if (row.collection) {
            icons::Folder(drawList, iconBox,
                          selected ? theme_.navSelectedIcon : theme_.accent);
        } else {
            const SceneObject* object = state.doc.FindObject(row.id);
            if (object && object->light.has_value()) {
                const Color lightIconColor =
                    cutPending ? theme_.textFaint
                               : (theme_.dark ? (selected ? Color{0xFF, 0xD9, 0x66, 255}
                                                          : Color{0xE8, 0xC2, 0x5A, 255})
                                              : Color{0xC9, 0x8A, 0x16, 255});
                switch (object->light->type) {
                case SceneLightType::Directional:
                    icons::Sun(drawList, iconBox, lightIconColor);
                    break;
                case SceneLightType::Point:
                    icons::LightBulb(drawList, iconBox, lightIconColor);
                    break;
                case SceneLightType::Spot:
                    icons::SpotLight(drawList, iconBox, lightIconColor);
                    break;
                case SceneLightType::Area:
                    icons::AreaLight(drawList, iconBox, lightIconColor);
                    break;
                }
            } else if (object && object->camera.has_value()) {
                icons::Camera(drawList, iconBox,
                              cutPending ? theme_.textFaint
                                         : (selected ? theme_.navSelectedText : theme_.accent));
            } else if (object && object->IsMeshLike()) {
                icons::Cube(drawList, iconBox,
                            cutPending ? theme_.textFaint
                                       : (selected ? theme_.navSelectedText : theme_.accent));
            } else {
                icons::Empty(drawList, iconBox,
                             cutPending ? theme_.textFaint
                                        : (selected ? theme_.navSelectedText : theme_.textDim));
            }
        }
    }

    if (editingRow) {
        const Rect field = OutlinerInlineEditRect(panel, rowIndex);
        if (field.w > 1.0f && field.h > 1.0f) {
            drawList.AddRoundedRect(field, S(4.0f), theme_.fieldBg);
            drawList.AddRoundedRectOutline(
                field, S(4.0f), std::max(1.0f, S(1.0f)),
                inlineEdit_.error.empty() ? theme_.fieldBorderFocus : theme_.danger);
            const int inputPx = Px(13.0f);
            const float padX = S(5.0f);
            RefreshInlineEditScroll();
            const float textStart = field.x + padX - inlineEdit_.scrollX;
            const float baseline = BaselineInRect(field, kFaceRegular, inputPx);
            drawList.SetScissor(field.inset(S(1.0f)));
            if (!inlineEdit_.text.empty() && inlineEdit_.HasSelection()) {
                const float startX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.SelectionStart(),
                                                     kFaceRegular, inputPx);
                const float endX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.SelectionEnd(),
                                                     kFaceRegular, inputPx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(3.0f), endX - startX, field.h - S(6.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            if (!inlineEdit_.text.empty()) {
                RawTextScope rawText;
                drawList.AddText(fonts_, textStart, baseline, inlineEdit_.text, kFaceRegular,
                                 inputPx, theme_.text);
            }
            const double elapsed = std::max(0.0, time_ - inlineEdit_.blinkStart);
            const bool caretVisible = elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
            if (caretVisible) {
                const float caretX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.caret,
                                                     kFaceRegular, inputPx);
                drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                  field.h - S(8.0f)},
                                 theme_.accent);
            }
            drawList.ResetScissor();
            drawList.SetScissor(listRect);
        }
    } else if (maxTextWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX, BaselineInRect(rowRect, textFace, textPx),
                                   row.name, textFace, textPx, textColor, maxTextWidth);
    }
}
