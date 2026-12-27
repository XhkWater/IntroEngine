        // Blender-style marquee feedback: translucent blue fill with a crisp
        // border, drawn above the gizmos and clipped to the 3D view.
        if (sceneMarquee_.pressed && sceneMarquee_.dragging &&
            sceneMarquee_.panelId == panel.id) {
            const Rect box = SceneMarqueeRect();
            if (box.w > 0.0f || box.h > 0.0f) {
                if (sceneMarquee_.meshEdit) {
                    drawList.AddRect(box, Color{0xFF, 0x99, 0x2E, 34});
                    drawList.AddRoundedRectOutline(box, S(1.5f), std::max(1.0f, S(1.4f)),
                                                   Color{0xFF, 0xB4, 0x5C, 245});
                } else {
                    drawList.AddRect(box, Color{0x4C, 0x9A, 0xFF, 42});
                    drawList.AddRoundedRectOutline(box, S(1.5f), std::max(1.0f, S(1.4f)),
                                                   Color{0x6A, 0xB0, 0xFF, 235});
                }
            }
        }
    }

    // Edit Mode draws its wireframe and orange element selection above the
    // shaded surfaces, then the mode toolbar / status sits above the scene.
    DrawSceneMeshEditOverlay(drawList, panel);

    // Blender-style orientation gizmo in the top-right corner: coloured X/Y/Z
    // handles plus darker opposite handles, sorted back to front.
    const float gizmoRadius = std::min(S(34.0f), std::min(body.w, body.h) * 0.12f);
    if (gizmoRadius > S(12.0f)) {
        const Vec2 gizmoCenter{body.right() - S(12.0f) - gizmoRadius,
                               body.y + S(12.0f) + gizmoRadius};
        struct GizmoAxis {
            Vec3 dir;
            Color color;
            const char* label;
            bool positive;
        };
        const GizmoAxis axes[6] = {
            {{1.0f, 0.0f, 0.0f}, kSceneAxisXColor, "X", true},
            {{0.0f, 1.0f, 0.0f}, kSceneAxisYColor, "Y", true},
            {{0.0f, 0.0f, 1.0f}, kSceneAxisZColor, "Z", true},
            {{-1.0f, 0.0f, 0.0f}, kSceneAxisXColor, "-X", false},
            {{0.0f, -1.0f, 0.0f}, kSceneAxisYColor, "-Y", false},
            {{0.0f, 0.0f, -1.0f}, kSceneAxisZColor, "-Z", false},
        };
        auto handlePosition = [&](const Vec3& dir) {
            return Vec2{gizmoCenter.x + Dot(dir, camera.right) * gizmoRadius,
                        gizmoCenter.y - Dot(dir, camera.up) * gizmoRadius};
        };
        for (int i = 0; i < 3; ++i) {
            drawList.AddLine(gizmoCenter, handlePosition(axes[i].dir),
                             std::max(1.0f, S(1.2f)), WithAlpha(axes[i].color, 220));
        }
        const float gizmoCp = std::cos(panel.view.pitch);
        const Vec3 viewDir{gizmoCp * std::sin(panel.view.yaw),
                           -gizmoCp * std::cos(panel.view.yaw),
                           std::sin(panel.view.pitch)};
        int order[6] = {0, 1, 2, 3, 4, 5};
        // Far handles first, the handle facing the camera last so it sits on top.
        std::sort(order, order + 6, [&](int a, int b) {
            return Dot(axes[a].dir, camera.forward) > Dot(axes[b].dir, camera.forward);
        });
        Vec3 hoveredDir{};
        const bool gizmoHovered =
            !sceneFly_.active && SceneGizmoHit(panel, mouseX_, mouseY_, hoveredDir);
        for (int index : order) {
            const GizmoAxis& axis = axes[index];
            const Vec2 pos = handlePosition(axis.dir);
            const float radius = S(9.0f);
            const bool hovered =
                gizmoHovered && Dot(axis.dir, hoveredDir) > 0.5f;
            // Whichever end of an axis faces the camera is drawn as the solid,
            // labelled handle (so viewing from -X shows a solid "-X" handle
            // instead of the hidden +X one covering it). Edge-on pairs keep the
            // positive handle solid.
            const float facing = Dot(axis.dir, viewDir);
            const bool front = facing > 0.001f ||
                               (std::fabs(facing) <= 0.001f && axis.positive);
            auto drawLabel = [&](const char* text) {
                const int labelPx = Px(11.0f);
                const std::string label = text;
                const float width = fonts_.Measure(label, kFaceBold, labelPx);
                const Rect labelRect{pos.x - radius, pos.y - radius, radius * 2.0f,
                                     radius * 2.0f};
                drawList.AddText(fonts_, pos.x - width * 0.5f,
                                 BaselineInRect(labelRect, kFaceBold, labelPx), label,
                                 kFaceBold, labelPx, Color{255, 255, 255, 255});
            };
            if (front) {
                drawList.AddCircle(pos, radius, axis.color, 32);
                drawLabel(axis.label);
            } else {
                drawList.AddCircle(pos, radius, WithAlpha(axis.color, hovered ? 170 : 90), 24);
                drawList.AddRing(pos, radius, radius - std::max(1.0f, S(1.3f)),
                                 WithAlpha(axis.color, hovered ? 255 : 210), 24);
                if (hovered) {
                    drawLabel(axis.label);
                }
            }
        }
    }
    // FPS counter in the top-left corner of the viewport.
    {
        const int fpsPx = Px(12.0f);
        const std::string fpsText =
            "FPS: " + std::to_string(static_cast<int>(std::lround(fps_)));
        const Rect fpsRect{body.x + S(10.0f), body.y + S(8.0f), S(180.0f), S(22.0f)};
        drawList.AddText(fonts_, fpsRect.x,
                         BaselineInRect(fpsRect, kFaceBold, fpsPx), fpsText,
                         kFaceBold, fpsPx, Color{255, 255, 255, 255});
    }
    DrawSceneMeshModeBar(drawList, panel);
    DrawSceneEditToolbar(drawList, panel);
    DrawSceneMaterialPalette(drawList, panel);
    if (!sceneFly_.active) {
        DrawSceneMeshHud(drawList, panel);
    }
    DrawSceneMaterialUvEditor(drawList, panel);
    DrawSceneTransformHud(drawList, panel);
    DrawSceneFlyHud(drawList, panel);
    DrawSceneSubdivideHud(drawList, panel);
    drawList.ResetScissor();
}

void EditorWorkspace::DrawPanelHeader(DrawList& drawList, Panel& panel) {
    const Rect& header = panel.headerRect;
    if (header.w <= 0.0f || header.h <= 0.0f) {
        return;
    }
    drawList.AddRect(header, theme_.navBg);
    const float line = std::max(1.0f, S(1.0f));
    drawList.AddRect({header.x, header.bottom() - line, header.w, line}, theme_.divider);

    const float iconSize = std::min(S(16.0f), header.h);
    const Rect iconBox{header.x + S(12.0f), header.y + (header.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    const Color iconColor = theme_.textDim;
    switch (panel.type) {
    case PanelType::FileExplorer:
        icons::Folder(drawList, iconBox, iconColor);
        break;
    case PanelType::CodeEditor:
        icons::Code(drawList, iconBox, iconColor);
        break;
    case PanelType::SceneEditor:
        icons::Cube(drawList, iconBox, iconColor);
        break;
    case PanelType::MaterialGraph: {
        const Vec2 a{iconBox.x + iconBox.w * 0.20f, iconBox.y + iconBox.h * 0.30f};
        const Vec2 b{iconBox.x + iconBox.w * 0.78f, iconBox.y + iconBox.h * 0.22f};
        const Vec2 c{iconBox.x + iconBox.w * 0.48f, iconBox.y + iconBox.h * 0.80f};
        const float line = std::max(1.2f, S(1.3f));
        drawList.AddLine(a, b, line, iconColor);
        drawList.AddLine(a, c, line, iconColor);
        drawList.AddCircle(a, S(2.4f), iconColor, 12);
        drawList.AddCircle(b, S(2.4f), iconColor, 12);
        drawList.AddCircle(c, S(2.4f), iconColor, 12);
        break;
    }
    }

    const float titleX = iconBox.right() + S(8.0f);
    float titleRight = header.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - titleX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, titleX, BaselineInRect(header, kFaceRegular, titlePx),
                                   panel.title, kFaceRegular, titlePx, theme_.text, titleWidth);
    }
}

void EditorWorkspace::DrawPanelCloseButton(DrawList& drawList, const Panel& panel) {
    const bool overlayOpen = modal_.kind != ModalKind::None || actionMenu_.open ||
                             inlineEdit_.kind != InlineEditKind::None;
    if (panel.closeRect.w > 2.0f && panel.closeRect.h > 2.0f) {
        const bool closeHover = draggingPanelId_ < 0 && !overlayOpen &&
                                panel.closeRect.contains(mouseX_, mouseY_);
        const bool closePressed =
            press_.kind == PressKind::Close && press_.panelId == panel.id;
        if (closeHover || closePressed) {
            drawList.AddRoundedRect(panel.closeRect, S(6.0f),
                                    closePressed ? theme_.menuHover
                                                 : WithAlpha(theme_.navHover, 235));
        }
        const float inset = std::min(S(7.0f), std::min(panel.closeRect.w, panel.closeRect.h) * 0.3f);
        icons::Close(drawList, panel.closeRect.inset(inset),
                     (closeHover || closePressed) ? theme_.text : theme_.textDim);
    }
}

void EditorWorkspace::DrawFileExplorer(DrawList& drawList, Panel& panel) {
    ExplorerState& state = panel.explorer;
    if (state.rowsDirty) {
        RebuildExplorerRows(panel);
    }
    const float rowHeight = S(kExplorerRowHeight);
    if (state.rootValid && !state.rows.empty()) {
        const Rect title = ExplorerTitleRect(panel);
        if (title.w > 0.0f && title.h > 0.0f) {
            drawList.SetScissor(title);
            DrawExplorerRow(drawList, panel, 0, title);
            drawList.ResetScissor();
        }
    }
    const Rect list = ExplorerListRect(panel);
    if (list.w <= 0.0f || list.h <= 0.0f) {
        return;
    }

    if (!state.rootValid) {
        drawList.SetScissor(list);
        const int titlePx = Px(14.0f);
        const std::string title = state.root.empty()
                                      ? "未打开项目文件夹"
                                      : (state.hasRoot ? "无法读取项目文件夹"
                                                       : "项目文件夹不存在");
        const float titleWidth = fonts_.Measure(title, kFaceRegular, titlePx);
        const Rect titleRect{list.x, list.y + list.h * 0.5f - S(28.0f), list.w, S(24.0f)};
        if (list.w > S(20.0f)) {
            const float titleX = list.x + std::max(S(10.0f), (list.w - titleWidth) * 0.5f);
            drawList.AddTextEllipsized(fonts_, titleX,
                                       BaselineInRect(titleRect, kFaceRegular, titlePx), title,
                                       kFaceRegular, titlePx, theme_.textDim,
                                       std::max(0.0f, list.w - S(20.0f)));
        }
        if (!state.root.empty()) {
            const int subPx = Px(12.0f);
            const float subWidth = fonts_.Measure(platform::PathToUtf8(state.root),
                                                  kFaceRegular, subPx);
            const float maxSubWidth = std::max(0.0f, list.w - S(24.0f));
            const float visibleWidth = std::min(subWidth, maxSubWidth);
            const Rect subRect{list.x, titleRect.bottom() + S(2.0f), list.w, S(22.0f)};
            const float subX = list.x + std::max(S(12.0f), (list.w - visibleWidth) * 0.5f);
            drawList.AddTextEllipsized(fonts_, subX, BaselineInRect(subRect, kFaceRegular, subPx),
                                       platform::PathToUtf8(state.root), kFaceRegular, subPx,
                                       theme_.textFaint, maxSubWidth);
        }
        drawList.ResetScissor();
        return;
    }

    drawList.SetScissor(list);
    if (rowHeight > 0.0f && state.rows.size() > 1) {
        const int contentRows = static_cast<int>(state.rows.size()) - 1;
        const float top = std::max(0.0f, state.scroll);
        const int firstRow =
            std::clamp(static_cast<int>(std::floor(top / rowHeight)), 0, contentRows - 1);
        const int lastRow = std::min(
            contentRows - 1, std::max(0, static_cast<int>(std::floor((top + list.h) / rowHeight))));
        for (int row = firstRow; row <= lastRow; ++row) {
            // Row offset 0 is the pinned project-root title row.
            const int rowIndex = row + 1;
            if (rowIndex >= static_cast<int>(state.rows.size())) {
                break;
            }
            DrawExplorerRow(drawList, panel, rowIndex, list);
        }
    }

    if (inlineEdit_.kind != InlineEditKind::None && inlineEdit_.panelId == panel.id &&
        !inlineEdit_.error.empty()) {
        const int editRow = InlineEditRowIndex(panel);
        if (editRow >= 0) {
            const Rect rowRect = ExplorerRowRect(panel.id, editRow);
            const Rect field = ExplorerInlineEditRect(panel, editRow);
            const int errorPx = Px(12.0f);
            const float errorWidth = fonts_.Measure(inlineEdit_.error, kFaceRegular, errorPx);
            const float boxWidth = std::min(
                std::max(S(48.0f), errorWidth + S(14.0f)), std::max(S(48.0f), list.w - S(8.0f)));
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
            drawList.AddTextEllipsized(
                fonts_, box.x + S(7.0f),
                BaselineInRect(box, kFaceRegular, errorPx), inlineEdit_.error,
                kFaceRegular, errorPx, theme_.danger, box.w - S(14.0f));
        }
    }

    const float content = rowHeight *
                          static_cast<float>(state.rows.size() > 0 ? state.rows.size() - 1 : 0);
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

void EditorWorkspace::DrawExplorerRow(DrawList& drawList, const Panel& panel, int rowIndex,
                                      const Rect& listRect) {
    const ExplorerState& state = panel.explorer;
    if (rowIndex < 0 || rowIndex >= static_cast<int>(state.rows.size())) {
        return;
    }
    const VisibleRow& row = state.rows[rowIndex];
    const float rowHeight = S(kExplorerRowHeight);
    const Rect rowRect = ExplorerRowRect(panel.id, rowIndex);
    if (rowRect.bottom() < listRect.y || rowRect.y > listRect.bottom()) {
        return;
    }

    const bool editingRow = inlineEdit_.kind != InlineEditKind::None &&
                            inlineEdit_.panelId == panel.id &&
                            InlineEditRowIndex(panel) == rowIndex;
    const bool selected =
        editingRow || IsExplorerRowSelected(panel, row.key);
    const bool overClose = row.root && panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None &&
                         inlineEdit_.kind == InlineEditKind::None && !actionMenu_.open &&
                         !overClose &&
                         rowRect.contains(mouseX_, mouseY_) &&
                         listRect.contains(mouseX_, mouseY_);
    if (selected) {
        drawList.AddRect(rowRect, theme_.navSelectedBg);
        drawList.AddRect({rowRect.x, rowRect.y + S(4.0f), S(2.0f), rowRect.h - S(8.0f)},
                         theme_.accent);
    } else if (hovered) {
        drawList.AddRect(rowRect, theme_.rowHover);
    }

    const bool cutPending = clipboardCut_ && !clipboardPaths_.empty() &&
                            ExplorerClipboardHas(row.key);
    const Color textColor =
        cutPending ? theme_.textFaint : (selected ? theme_.navSelectedText : theme_.text);
    const float indentX = rowRect.x + S(kExplorerBaseIndent) +
                          static_cast<float>(row.depth) * S(kExplorerIndent);
    const float iconX = indentX + S(18.0f);
    const float iconSize = std::min(S(16.0f), rowRect.h);
    const float textX = iconX + S(16.0f) + S(7.0f);
    float maxTextWidth = std::max(0.0f, rowRect.right() - S(16.0f) - textX);
    if (row.root && panel.closeRect.w > 0.0f) {
        maxTextWidth = std::max(0.0f, panel.closeRect.x - S(8.0f) - textX);
    }
    const int textPx = Px(13.0f);
    const int textFace = row.root ? kFaceBold : kFaceRegular;

    if (row.isDirectory) {
        const Rect chevronRect = ExplorerChevronRect(panel.id, rowIndex);
        if (!chevronRect.empty()) {
            if (hovered && chevronRect.contains(mouseX_, mouseY_)) {
                drawList.AddRoundedRect(chevronRect, S(5.0f), WithAlpha(theme_.navHover, 200));
            }
            const float inset = std::min(S(3.0f), std::min(chevronRect.w, chevronRect.h) * 0.25f);
            icons::Chevron(drawList, chevronRect.inset(inset), row.expanded,
                           cutPending ? theme_.textFaint
                                      : (selected ? theme_.navSelectedText : theme_.textDim));
        }
        if (iconSize > 2.0f) {
            const Rect iconBox{iconX, rowRect.y + (rowRect.h - iconSize) * 0.5f, iconSize,
                               iconSize};
            icons::Folder(drawList, iconBox,
                          cutPending ? theme_.textFaint
                                     : (selected ? theme_.navSelectedIcon : theme_.accent));
        }
    } else if (iconSize > 2.0f) {
        const float fileSize = std::min(S(15.0f), rowRect.h);
        const Rect iconBox{iconX, rowRect.y + (rowRect.h - fileSize) * 0.5f, fileSize, fileSize};
        icons::File(drawList, iconBox,
                    cutPending ? theme_.textFaint
                               : (selected ? theme_.navSelectedText : theme_.textDim));
    }

    if (editingRow) {
        const Rect field = ExplorerInlineEditRect(panel, rowIndex);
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
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionStart(),
                                                     kFaceRegular, inputPx);
                const float endX =
                    textStart + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionEnd(),
                                                     kFaceRegular, inputPx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(3.0f), endX - startX,
                                      field.h - S(6.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            if (!inlineEdit_.text.empty()) {
                drawList.AddText(fonts_, textStart, baseline, inlineEdit_.text,
                                 kFaceRegular, inputPx, theme_.text);
            }
            const double elapsed = std::max(0.0, time_ - inlineEdit_.blinkStart);
            const bool caretVisible =
                elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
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
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(rowRect, textFace, textPx), row.name, textFace,
                                   textPx, textColor, maxTextWidth);
    }
}

void EditorWorkspace::DrawPlaceholder(DrawList& drawList, const Panel& panel) {
    const Rect& rect = panel.rect;
    const float top = panel.headerRect.bottom();
    const Rect body = panel.type == PanelType::SceneEditor
                          ? SceneBodyRect(panel)
                          : Rect{rect.x, top, rect.w, std::max(0.0f, rect.bottom() - top)};
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    drawList.SetScissor(body);

    const float centerY = body.y + body.h * 0.5f;
    const float iconSize = std::min(S(44.0f), std::min(body.w, body.h) * 0.3f);
    if (iconSize > S(10.0f)) {
        const Rect iconBox{body.x + (body.w - iconSize) * 0.5f,
                           centerY - S(34.0f) - iconSize * 0.5f, iconSize, iconSize};
        if (panel.type == PanelType::CodeEditor) {
            icons::Code(drawList, iconBox, theme_.textFaint);
        } else {
            icons::Cube(drawList, iconBox, theme_.textFaint);
        }
    }

    auto drawCentered = [&](const std::string& text, int face, int pixelSize, Color color,
                            float lineY, float lineHeight) {
        if (body.w <= S(16.0f)) {
            return;
        }
        const Rect lineRect{body.x, lineY, body.w, lineHeight};
        const float width = fonts_.Measure(text, face, pixelSize);
        const float maxWidth = body.w - S(16.0f);
        if (width <= maxWidth) {
            const float x = body.x + std::max(S(8.0f), (body.w - width) * 0.5f);
            drawList.AddText(fonts_, x, BaselineInRect(lineRect, face, pixelSize), text, face,
                             pixelSize, color);
        } else {
            drawList.AddTextEllipsized(fonts_, body.x + S(8.0f),
                                       BaselineInRect(lineRect, face, pixelSize), text, face,
                                       pixelSize, color, maxWidth);
        }
    };

    const int titlePx = Px(15.0f);
    const int subPx = Px(12.0f);
    const std::string title = PanelBaseLabel(panel.type);
    std::string subtitle;
    if (panel.type == PanelType::CodeEditor) {
        subtitle = "尚未打开文件";
    } else if (panel.type == PanelType::SceneEditor && !panel.scenePath.empty()) {
        subtitle = platform::PathToUtf8(panel.scenePath);
    } else {
        subtitle = "尚未创建场景";
    }
    const float titleY = centerY - S(4.0f);
    drawCentered(title, kFaceRegular, titlePx, theme_.textDim, titleY, S(26.0f));
    drawCentered(subtitle, kFaceRegular, subPx, theme_.textFaint, titleY + S(28.0f), S(20.0f));

    drawList.ResetScissor();
}

void EditorWorkspace::DrawSplitters(DrawList& drawList) {
    for (int i = 0; i < static_cast<int>(splitters_.size()); ++i) {
        const SplitterHit& splitter = splitters_[i];
        if (!splitter.node || splitter.node->bounds.w <= 0.0f ||
            splitter.node->bounds.h <= 0.0f) {
            continue;
        }
        const bool hovered =
            draggingPanelId_ < 0 &&
            (i == hoverSplitterIndex_ ||
             (activeSplitter_.node != nullptr && activeSplitter_.node == splitter.node));
        const Color color = hovered ? theme_.accent : theme_.divider;
        const float thickness = hovered ? std::max(2.0f, S(2.0f)) : std::max(1.0f, S(1.0f));
        const Rect& bounds = splitter.node->bounds;
        const float ratio = ClampSplitRatio(splitter.node, splitter.node->ratio, bounds);
        if (splitter.horizontal) {
            const float x = bounds.x + bounds.w * ratio;
            drawList.AddRect({x - thickness * 0.5f, bounds.y, thickness, bounds.h}, color);
        } else {
            const float y = bounds.y + bounds.h * ratio;
            drawList.AddRect({bounds.x, y - thickness * 0.5f, bounds.w, thickness}, color);
        }
    }
}

void EditorWorkspace::DrawDragOverlay(DrawList& drawList) {
    if (dropTargetId_ >= 0 && dropZone_ != DropZone::None) {
        const Panel* target = FindPanel(dropTargetId_);
        if (target && target->rect.w > S(12.0f) && target->rect.h > S(12.0f)) {
            const Rect& rect = target->rect;
            const float pad = S(5.0f);
            const float innerW = std::max(0.0f, rect.w - pad * 2.0f);
            const float innerH = std::max(0.0f, rect.h - pad * 2.0f);
            Rect highlight = rect.inset(pad);
            bool showLabel = true;
            const char* label = "";
            switch (dropZone_) {
            case DropZone::Left:
                highlight = {rect.x + pad, rect.y + pad, innerW * 0.5f, innerH};
                label = "停靠到左侧";
                break;
            case DropZone::Right:
                highlight = {rect.x + pad + innerW * 0.5f, rect.y + pad, innerW * 0.5f, innerH};
                label = "停靠到右侧";
                break;
            case DropZone::Top:
                highlight = {rect.x + pad, rect.y + pad, innerW, innerH * 0.5f};
                label = "停靠到上方";
                break;
            case DropZone::Bottom:
                highlight = {rect.x + pad, rect.y + pad + innerH * 0.5f, innerW, innerH * 0.5f};
                label = "停靠到下方";
                break;
            case DropZone::Center:
                highlight = rect.inset(pad);
                label = "交换位置";
                break;
            default:
                showLabel = false;
                break;
            }
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                const float radius = S(6.0f);
                drawList.AddRoundedRect(highlight, radius, WithAlpha(theme_.accent, 48));
                drawList.AddRoundedRectOutline(highlight, radius, std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 230));
                const int labelPx = Px(12.0f);
                const float textWidth = fonts_.Measure(label, kFaceRegular, labelPx);
                const float pillWidth = textWidth + S(20.0f);
                const float pillHeight = S(26.0f);
                if (showLabel && pillWidth < highlight.w - S(8.0f) &&
                    pillHeight < highlight.h - S(8.0f)) {
                    const Rect pill{highlight.center().x - pillWidth * 0.5f,
                                    highlight.center().y - pillHeight * 0.5f, pillWidth,
                                    pillHeight};
                    drawList.AddRoundedRect(pill, pillHeight * 0.5f, theme_.accent);
                    drawList.AddText(fonts_, pill.x + S(10.0f),
                                     BaselineInRect(pill, kFaceRegular, labelPx), label,
                                     kFaceRegular, labelPx, theme_.accentText);
                }
            }
        }
    }

    const Panel* dragged = FindPanel(draggingPanelId_);
    if (!dragged) {
        return;
    }
    const float ghostWidth = S(228.0f);
    const float ghostHeight = S(34.0f);
    float ghostX = mouseX_ + S(12.0f);
    float ghostY = mouseY_ + S(10.0f);
    if (ghostX + ghostWidth > width_ - S(6.0f)) {
        ghostX = mouseX_ - S(12.0f) - ghostWidth;
    }
    if (ghostY + ghostHeight > height_ - S(6.0f)) {
        ghostY = height_ - S(6.0f) - ghostHeight;
    }
    ghostX = std::max(S(6.0f), ghostX);
    ghostY = std::max(S(6.0f), ghostY);
    const float maxGhostWidth = std::max(0.0f, width_ - ghostX - S(4.0f));
    const Rect ghost{ghostX, ghostY, std::min(ghostWidth, maxGhostWidth),
                     std::min(ghostHeight, std::max(0.0f, height_ - ghostY - S(4.0f)))};
    if (ghost.w <= 0.0f || ghost.h <= 0.0f) {
        return;
    }
    drawList.AddRoundedRect(ghost, S(8.0f), WithAlpha(theme_.menuBg, 245));
    drawList.AddRoundedRectOutline(ghost, S(8.0f), std::max(1.0f, S(1.0f)), theme_.menuBorder);

    const float iconSize = std::min(S(16.0f), ghost.h);
    const Rect iconBox{ghost.x + S(10.0f), ghost.y + (ghost.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    switch (dragged->type) {
    case PanelType::FileExplorer:
        icons::Folder(drawList, iconBox, theme_.textDim);
        break;
    case PanelType::CodeEditor:
        icons::Code(drawList, iconBox, theme_.textDim);
        break;
    case PanelType::SceneEditor:
        icons::Cube(drawList, iconBox, theme_.textDim);
        break;
    }
    const float titleX = iconBox.right() + S(8.0f);
    const float titleWidth = std::max(0.0f, ghost.right() - S(10.0f) - titleX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, titleX, BaselineInRect(ghost, kFaceRegular, titlePx),
                                   dragged->title, kFaceRegular, titlePx, theme_.text,
                                   titleWidth);
    }
}

void EditorWorkspace::DrawFileDragOverlay(DrawList& drawList) {
    if (draggingFilesPanelId_ < 0 || draggingFiles_.empty()) {
        return;
    }
    bool dropTargetsScene = false;
    bool dropTargetsMaterial = false;
    if (fileDropPanelId_ >= 0) {
        Panel* target = FindPanel(fileDropPanelId_);
        if (target && fileDropKind_ == FileDropKind::SceneRendererMaterial &&
            target->type == PanelType::SceneEditor) {
            const SceneUiState& state = target->scene;
            const int index = fileDropRendererIndex_;
            if (index >= 0 &&
                static_cast<size_t>(index) < state.propertyLayout.meshRenderers.size()) {
                const SceneMeshRendererLayout& rendererLayout =
                    state.propertyLayout.meshRenderers[static_cast<size_t>(index)];
                const Rect& field = rendererLayout.fields[static_cast<int>(
                    ScenePropertyField::MeshRendererMaterialFile)];
                const Rect& button = rendererLayout.materialFileButton;
                if (field.w > 1.0f && button.w > 1.0f) {
                    const Rect highlight{field.x - S(2.0f), field.y - S(2.0f),
                                         button.right() - field.x + S(4.0f),
                                         std::max(field.h, button.h) + S(4.0f)};
                    drawList.SetScissor(target->rect);
                    drawList.AddRoundedRect(highlight, S(7.0f), WithAlpha(theme_.accent, 45));
                    drawList.AddRoundedRectOutline(highlight, S(7.0f),
                                                   std::max(2.0f, S(2.0f)),
                                                   WithAlpha(theme_.accent, 235));
                    drawList.ResetScissor();
                }
            }
        } else if (target && fileDropKind_ == FileDropKind::SceneScript &&
                   target->type == PanelType::SceneEditor) {
            const Rect highlight = SceneBodyRect(*target).inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(7.0f), WithAlpha(theme_.accent, 30));
                drawList.AddRoundedRectOutline(highlight, S(7.0f), std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && fileDropKind_ == FileDropKind::MaterialImage &&
                   target->type == PanelType::MaterialGraph && target->material) {
            const Rect targetRect = target->material->InspectorImageDropRect();
            const Rect highlight = targetRect.inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(7.0f), WithAlpha(theme_.accent, 40));
                drawList.AddRoundedRectOutline(highlight, S(7.0f), std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && fileDropKind_ == FileDropKind::CodePanel &&
                   target->type == PanelType::CodeEditor) {
            // Highlight the whole code panel (title row + editor body) to show
            // that the file will be opened in this panel.
            const Rect highlight = target->rect.inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(6.0f), WithAlpha(theme_.accent, 35));
                drawList.AddRoundedRectOutline(highlight, S(6.0f), std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && (target->type == PanelType::SceneEditor ||
                              target->type == PanelType::MaterialGraph)) {
            dropTargetsScene = target->type == PanelType::SceneEditor;
            dropTargetsMaterial = target->type == PanelType::MaterialGraph;
            const Rect highlight = dropTargetsMaterial
                                       ? target->rect.inset(S(2.0f))
                                       : target->headerRect.inset(S(2.0f));
            if (highlight.w > 1.0f && highlight.h > 1.0f) {
                drawList.SetScissor(target->rect);
                drawList.AddRoundedRect(highlight, S(6.0f),
                                        WithAlpha(theme_.accent, 45));
                drawList.AddRoundedRectOutline(highlight, S(6.0f),
                                               std::max(2.0f, S(2.0f)),
                                               WithAlpha(theme_.accent, 235));
                drawList.ResetScissor();
            }
        } else if (target && target->type == PanelType::FileExplorer &&
                   !fileDropKey_.empty()) {
            const int row = FindExplorerRow(*target, fileDropKey_);
            if (row >= 0) {
                const Rect rowRect = ExplorerRowRect(target->id, row);
                const Rect clipRect =
                    row == 0 ? ExplorerTitleRect(*target) : ExplorerListRect(*target);
                const Rect highlight = rowRect.intersect(clipRect).inset(S(2.0f));
                if (highlight.w > 1.0f && highlight.h > 1.0f) {
                    drawList.SetScissor(target->rect);
                    drawList.AddRoundedRect(highlight, S(5.0f),
                                            WithAlpha(theme_.accent, 55));
                    drawList.AddRoundedRectOutline(highlight, S(5.0f),
                                                   std::max(2.0f, S(2.0f)),
                                                   WithAlpha(theme_.accent, 235));
                    drawList.ResetScissor();
                }
            }
        }
    }

    const int count = static_cast<int>(draggingFiles_.size());
    const bool sceneDrop = dropTargetsScene && count == 1 &&
                           IsSceneFilePath(draggingFiles_.front());
    const bool materialDrop = dropTargetsMaterial && count == 1 &&
                              IsMaterialFilePath(draggingFiles_.front());
    std::string label;
    if (fileDropKind_ == FileDropKind::SceneRendererMaterial) {
        label = "指定材质 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (fileDropKind_ == FileDropKind::MaterialImage) {
        label = "设置图片 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (fileDropKind_ == FileDropKind::CodePanel) {
        label = count == 1
                    ? "打开 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”"
                    : "打开 " + std::to_string(count) + " 个文件";
    } else if (sceneDrop) {
        label = "绑定 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (materialDrop) {
        label = "打开 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    } else if (count > 1) {
        label = "移动 " + std::to_string(count) + " 个项目";
    } else {
        label = "移动 “" + platform::PathToUtf8(draggingFiles_.front().filename()) + "”";
    }
    const int labelPx = Px(12.0f);
    const float maxLabelWidth = std::max(S(40.0f), width_ - S(12.0f) - S(24.0f));
    const std::string displayLabel =
        drawList.Ellipsize(fonts_, label, kFaceRegular, labelPx, maxLabelWidth);
    const float textWidth = fonts_.Measure(displayLabel, kFaceRegular, labelPx);
    const float pillWidth = textWidth + S(24.0f);
    const float pillHeight = S(28.0f);
    float x = mouseX_ + S(14.0f);
    float y = mouseY_ + S(12.0f);
    if (x + pillWidth > width_ - S(6.0f)) {
        x = mouseX_ - S(14.0f) - pillWidth;
    }
    if (y + pillHeight > height_ - S(6.0f)) {
        y = height_ - S(6.0f) - pillHeight;
    }
    x = std::max(S(6.0f), x);
    y = std::max(S(6.0f), y);
    const Rect pill{x, y, pillWidth, pillHeight};
    drawList.AddRoundedRect(pill, S(8.0f), WithAlpha(theme_.menuBg, 245));
    drawList.AddRoundedRectOutline(pill, S(8.0f), std::max(1.0f, S(1.0f)),
                                   WithAlpha(theme_.accent, 200));
    drawList.AddText(fonts_, pill.x + S(12.0f),
                     BaselineInRect(pill, kFaceRegular, labelPx), displayLabel, kFaceRegular,
                     labelPx, theme_.text);
}

void EditorWorkspace::DrawActionOverlay(DrawList& drawList) {
    if (modal_.kind != ModalKind::None) {
        return;
    }
    if (!actionMenu_.open && actionMenu_.anim <= 0.001f) {
        return;
    }

    const float alpha = EaseOutCubic(actionMenu_.anim);
    if (alpha <= 0.001f) {
        return;
    }
    const float slide = (1.0f - alpha) * S(7.0f);
    Rect menu = actionMenu_.rect;
    if (menu.w <= 0.0f || menu.h <= 0.0f) {
        return;
    }
    menu.y -= slide;
    const float radius = S(10.0f);
    const float border = std::max(1.0f, S(1.0f));
    drawList.AddRoundedRect(menu, radius, WithOpacity(theme_.menuBg, alpha));
    drawList.AddRoundedRectOutline(menu, radius, border, WithOpacity(theme_.menuBorder, alpha));

    const int itemPx = Px(13.0f);
    const int shortcutPx = Px(12.0f);
    for (int i = 0; i < ContextMenuItemCount(); ++i) {
        Rect item = actionMenu_.items[i];
        if (item.w <= 0.0f || item.h <= 0.0f) {
            continue;
        }
        item.y -= slide;
        const bool enabled = actionMenu_.enabled[i];
        const bool pressed = enabled && actionMenu_.pressedItem == i;
        const float hover = pressed ? 1.0f : EaseOutCubic(actionMenu_.itemHover[i]);
        if (hover > 0.001f) {
            drawList.AddRoundedRect(item, S(7.0f),
                                    WithOpacity(WithAlpha(theme_.menuHover, 230), hover * alpha));
        }
        const Color textColor = enabled ? theme_.text : theme_.textFaint;
        drawList.AddText(fonts_, item.x + S(12.0f),
                         BaselineInRect(item, kFaceRegular, itemPx),
                         ContextMenuLabel(i), kFaceRegular,
                         itemPx, WithOpacity(textColor, alpha));
        const bool hasSubmenuArrow = ContextMenuItemHasSubmenu(i);
        const std::string shortcutText = ActionMenuShortcutAt(i);
        if (!shortcutText.empty()) {
            const float shortcutWidth = fonts_.Measure(shortcutText, kFaceRegular, shortcutPx);
            const Color shortcutColor = enabled ? theme_.textDim : theme_.textFaint;
            const float shortcutRight = item.right() - (hasSubmenuArrow ? S(24.0f) : S(10.0f));
            drawList.AddText(fonts_, shortcutRight - shortcutWidth,
                             BaselineInRect(item, kFaceRegular, shortcutPx), shortcutText,
                             kFaceRegular, shortcutPx, WithOpacity(shortcutColor, alpha));
        }
        if (hasSubmenuArrow) {
            const std::string arrow = ">";
            const float arrowWidth = fonts_.Measure(arrow, kFaceBold, shortcutPx);
            drawList.AddText(fonts_, item.right() - S(12.0f) - arrowWidth,
                             BaselineInRect(item, kFaceBold, shortcutPx), arrow, kFaceBold,
                             shortcutPx, WithOpacity(theme_.textDim, alpha));
        }
        if (ContextMenuHasSeparatorAfter(i)) {
            const float separatorY = item.bottom() + S(4.5f);
            drawList.AddRect({menu.x + S(8.0f), separatorY, menu.w - S(16.0f),
                              std::max(1.0f, S(1.0f))},
                             WithOpacity(theme_.divider, alpha));
        }
    }
    DrawActionSubmenu(drawList, alpha, slide);
    DrawActionChildSubmenu(drawList, alpha, slide);
}

void EditorWorkspace::DrawModal(DrawList& drawList) {
    if (modal_.kind == ModalKind::None) {
        return;
    }
    drawList.AddRect(WorkArea(), theme_.overlay);
    const Rect& dialog = modal_.dialogRect;
    if (dialog.w <= 0.0f || dialog.h <= 0.0f) {
        return;
    }
    drawList.AddRoundedRect({dialog.x + S(2.0f), dialog.y + S(8.0f), dialog.w, dialog.h},
                            S(12.0f), WithAlpha(theme_.shadow, 135));
    drawList.AddRoundedRect(dialog, S(12.0f), theme_.dialogBg);
    drawList.AddRoundedRectOutline(dialog, S(12.0f), std::max(1.0f, S(1.0f)),
                                   theme_.dialogBorder);

    const int titlePx = Px(15.0f);
    const int descPx = Px(13.0f);
    const int hintPx = Px(12.0f);
    drawList.AddTextEllipsized(fonts_, modal_.titleRect.x,
                               BaselineInRect(modal_.titleRect, kFaceBold, titlePx), modal_.title,
                               kFaceBold, titlePx, theme_.text, modal_.titleRect.w);
    drawList.AddTextEllipsized(
        fonts_, modal_.descRect.x,
        BaselineInRect({modal_.descRect.x, modal_.descRect.y, modal_.descRect.w, S(22.0f)},
                       kFaceRegular, descPx),
        modal_.description, kFaceRegular, descPx, theme_.textDim, modal_.descRect.w);
    if (!modal_.error.empty()) {
        drawList.AddTextEllipsized(fonts_, modal_.errorRect.x,
                                   BaselineInRect(modal_.errorRect, kFaceRegular, hintPx),
                                   modal_.error, kFaceRegular, hintPx, theme_.danger,
                                   modal_.errorRect.w);
    } else if (!modal_.detail.empty()) {
        drawList.AddTextEllipsized(fonts_, modal_.errorRect.x,
                                   BaselineInRect(modal_.errorRect, kFaceRegular, hintPx),
                                   modal_.detail, kFaceRegular, hintPx, theme_.textFaint,
                                   modal_.errorRect.w);
    }

    if (modal_.kind == ModalKind::PermanentDeleteConfirm) {
        const float boxSize = S(16.0f);
        const Rect box{modal_.checkboxRect.x,
                       modal_.checkboxRect.y + (modal_.checkboxRect.h - boxSize) * 0.5f, boxSize,
                       boxSize};
        const bool checkboxHover = modal_.checkboxRect.contains(mouseX_, mouseY_);
        const bool checkboxPressed = modalPressed_ == ModalButton::Checkbox &&
                                     modal_.checkboxRect.contains(mouseX_, mouseY_);
        if (modal_.skipChecked) {
            drawList.AddRoundedRect(box, S(4.0f),
                                    checkboxPressed ? theme_.accentPressed : theme_.accent);
            icons::Check(drawList, box.inset(S(3.0f)), theme_.accentText);
        } else {
            drawList.AddRoundedRect(box, S(4.0f),
                                    checkboxHover ? theme_.menuHover : theme_.fieldBg);
            drawList.AddRoundedRectOutline(box, S(4.0f), std::max(1.0f, S(1.0f)),
                                           checkboxHover ? theme_.accent : theme_.fieldBorder);
        }
        const int checkPx = Px(12.0f);
        drawList.AddText(fonts_, modal_.checkboxRect.x + boxSize + S(8.0f),
                         BaselineInRect(modal_.checkboxRect, kFaceRegular, checkPx), "下次不警告",
                         kFaceRegular, checkPx, theme_.text);
    }

    const int buttonPx = Px(13.0f);
    auto drawButton = [&](const Rect& rect, const std::string& label, bool primary, bool danger,
                          bool hovered, bool pressed) {
        if (rect.w <= 0.0f || rect.h <= 0.0f) {
            return;
        }
        const float radius = S(7.0f);
        Color textColor = theme_.text;
        if (primary) {
            Color background = theme_.accent;
            if (danger) {
                background = pressed ? Mix(theme_.danger, theme_.shadow, 0.18f)
                                     : hovered ? Mix(theme_.danger, Color{255, 255, 255, 255},
                                                     0.12f)
                                               : theme_.danger;
            } else {
                background = pressed ? theme_.accentPressed
                                     : hovered ? theme_.accentHover : theme_.accent;
            }
            drawList.AddRoundedRect(rect, radius, background);
            textColor = theme_.accentText;
        } else {
            if (hovered || pressed) {
                drawList.AddRoundedRect(rect, radius,
                                        pressed ? theme_.menuHover
                                                : WithAlpha(theme_.navHover, 235));
            }
            drawList.AddRoundedRectOutline(rect, radius, std::max(1.0f, S(1.0f)),
                                           theme_.fieldBorder);
            if (danger) {
                textColor = theme_.danger;
            }
        }
        const float width = fonts_.Measure(label, kFaceRegular, buttonPx);
        const float x = rect.x + std::max(0.0f, (rect.w - width) * 0.5f);
        drawList.AddText(fonts_, x, BaselineInRect(rect, kFaceRegular, buttonPx), label,
                         kFaceRegular, buttonPx, textColor);
    };

    const bool cancelHover = modal_.cancelRect.contains(mouseX_, mouseY_);
    const bool confirmHover = modal_.confirmRect.contains(mouseX_, mouseY_);
    const bool discardHover = modal_.discardRect.contains(mouseX_, mouseY_);
    drawButton(modal_.cancelRect, "取消", false, false, cancelHover,
               modalPressed_ == ModalButton::Cancel &&
                   modal_.cancelRect.contains(mouseX_, mouseY_));
    if (modal_.kind == ModalKind::UnsavedSceneChanges ||
        modal_.kind == ModalKind::UnsavedCodeChanges) {
        drawButton(modal_.discardRect, "不保存", false, true, discardHover,
                   modalPressed_ == ModalButton::Discard &&
                       modal_.discardRect.contains(mouseX_, mouseY_));
    }
    drawButton(modal_.confirmRect, modal_.confirmLabel, true, modal_.danger, confirmHover,
               modalPressed_ == ModalButton::Confirm &&
                   modal_.confirmRect.contains(mouseX_, mouseY_));
}
