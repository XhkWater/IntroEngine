// Workspace scene viewport, grid, HUD, and scene-title rendering.
void EditorWorkspace::Draw(DrawList& drawList) {
    PruneMissingScenes();
    PruneCodeFiles();
    ComputeLayout();
    drawList.AddRect(WorkArea(), theme_.editorBg);
    for (auto& panel : panels_) {
        DrawPanel(drawList, *panel);
    }
    DrawSplitters(drawList);
    if (draggingPanelId_ >= 0 && PanelBelongsToTarget(draggingPanelId_)) {
        DrawDragOverlay(drawList);
    }
    if (draggingFilesPanelId_ >= 0 && PanelBelongsToTarget(draggingFilesPanelId_)) {
        DrawFileDragOverlay(drawList);
    }
    if (outlinerDragPanelId_ >= 0 && PanelBelongsToTarget(outlinerDragPanelId_)) {
        DrawOutlinerDragOverlay(drawList);
    }
    DrawActionOverlay(drawList);
    if (targetContainer_ == 0) {
        DrawScriptOutput(drawList);
    }
    DrawModal(drawList);
}

void EditorWorkspace::DrawPanel(DrawList& drawList, Panel& panel) {
    const Rect& rect = panel.rect;
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    drawList.AddRect(rect, theme_.editorBg);
    if (panel.type == PanelType::FileExplorer) {
        DrawFileExplorer(drawList, panel);
    } else if (panel.type == PanelType::SceneEditor) {
        DrawSceneTitleBar(drawList, panel);
        if (panel.scenePath.empty()) {
            DrawPlaceholder(drawList, panel);
        } else {
            DrawSceneViewport(drawList, panel);
        }
        DrawSceneProperties(drawList, panel);
        if (panel.scene.loaded) {
            DrawSceneActionEditor(drawList, panel);
        }
    } else if (panel.type == PanelType::MaterialGraph && panel.material) {
        DrawMaterialTitleBar(drawList, panel);
        drawList.ResetScissor();
        panel.material->Draw(drawList, MaterialBodyArea(panel.rect, panel.headerRect));
    } else if (panel.type == PanelType::CodeEditor && panel.code) {
        DrawCodeTitleBar(drawList, panel);
        drawList.ResetScissor();
        panel.code->Draw(drawList, CodeBodyRect(panel));
    } else if (panel.type == PanelType::Terminal && !panel.terminals.empty()) {
        DrawTerminalTitleBar(drawList, panel);
        drawList.ResetScissor();
        const TerminalTabLayout tabs = ComputeTerminalTabLayout(panel);
        const int activeIndex =
            std::clamp(panel.activeTerminal, 0,
                       std::max(0, static_cast<int>(panel.terminals.size()) - 1));
        Terminal* activeTerminal =
            panel.terminals[static_cast<size_t>(activeIndex)].terminal.get();
        if (activeTerminal) {
            activeTerminal->Draw(drawList, tabs.content, theme_, panel.id == activePanelId_);
        }
        DrawTerminalTabs(drawList, panel);
    } else if (panel.type == PanelType::Plugin) {
        DrawPanelHeader(drawList, panel);
    } else {
        DrawPanelHeader(drawList, panel);
        DrawPlaceholder(drawList, panel);
    }
    DrawPanelCloseButton(drawList, panel);
}

void EditorWorkspace::DrawSceneTitleBar(DrawList& drawList, Panel& panel) {
    const Rect& title = panel.headerRect;
    if (title.w <= 0.0f || title.h <= 0.0f) {
        return;
    }
    const bool overClose = panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None && !actionMenu_.open &&
                         inlineEdit_.kind == InlineEditKind::None && !overClose &&
                         title.contains(mouseX_, mouseY_);
    if (hovered) {
        drawList.AddRect(title, theme_.rowHover);
    }

    const float iconSize = std::min(S(16.0f), title.h);
    const Rect iconBox{title.x + S(10.0f), title.y + (title.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    icons::Cube(drawList, iconBox, hovered ? theme_.accent : theme_.textDim);

    const float textX = iconBox.right() + S(8.0f);
    float titleRight = title.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - textX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(title, kFaceBold, titlePx), panel.title,
                                   kFaceBold, titlePx, theme_.text, titleWidth);
    }
}

void EditorWorkspace::DrawMaterialTitleBar(DrawList& drawList, Panel& panel) {
    const Rect& title = panel.headerRect;
    if (title.w <= 0.0f || title.h <= 0.0f) {
        return;
    }
    const bool overClose = panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None && !actionMenu_.open &&
                         inlineEdit_.kind == InlineEditKind::None && !overClose &&
                         title.contains(mouseX_, mouseY_);
    if (hovered) {
        drawList.AddRect(title, theme_.rowHover);
    }

    // Same pinned title row as the scene editor: graph glyph, bold file name.
    const float iconSize = std::min(S(16.0f), title.h);
    const Rect iconBox{title.x + S(10.0f), title.y + (title.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    const Color iconColor = hovered ? theme_.accent : theme_.textDim;
    const Vec2 a{iconBox.x + iconBox.w * 0.20f, iconBox.y + iconBox.h * 0.30f};
    const Vec2 b{iconBox.x + iconBox.w * 0.78f, iconBox.y + iconBox.h * 0.22f};
    const Vec2 c{iconBox.x + iconBox.w * 0.48f, iconBox.y + iconBox.h * 0.80f};
    const float line = std::max(1.2f, S(1.3f));
    drawList.AddLine(a, b, line, iconColor);
    drawList.AddLine(a, c, line, iconColor);
    drawList.AddCircle(a, S(2.4f), iconColor, 12);
    drawList.AddCircle(b, S(2.4f), iconColor, 12);
    drawList.AddCircle(c, S(2.4f), iconColor, 12);

    const float textX = iconBox.right() + S(8.0f);
    float titleRight = title.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - textX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(title, kFaceBold, titlePx), panel.title,
                                   kFaceBold, titlePx, theme_.text, titleWidth);
    }
}

Rect EditorWorkspace::CodeBodyRect(const Panel& panel) const {
    return MaterialBodyArea(panel.rect, panel.headerRect);
}

void EditorWorkspace::DrawCodeTitleBar(DrawList& drawList, Panel& panel) {
    // Same pinned 26 DIP row as the scene editor: the panel body colour shows
    // through at rest and the row only lifts to rowHover under the pointer.
    const Rect& title = panel.headerRect;
    if (title.w <= 0.0f || title.h <= 0.0f) {
        return;
    }
    const bool overClose = panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None && !actionMenu_.open &&
                         inlineEdit_.kind == InlineEditKind::None && !overClose &&
                         title.contains(mouseX_, mouseY_);
    if (hovered) {
        drawList.AddRect(title, theme_.rowHover);
    }
    const float iconSize = std::min(S(16.0f), title.h);
    const Rect iconBox{title.x + S(10.0f), title.y + (title.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    icons::Code(drawList, iconBox, hovered ? theme_.accent : theme_.textDim);

    const float textX = iconBox.right() + S(8.0f);
    float titleRight = title.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - textX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(title, kFaceBold, titlePx), panel.title,
                                   kFaceBold, titlePx, theme_.text, titleWidth);
    }
}

void EditorWorkspace::DrawTerminalTitleBar(DrawList& drawList, Panel& panel) {
    // Shares the compact 26 DIP pinned title row with the code / scene /
    // material panels: icon on the left, title next to it, hover lifts the row.
    const Rect& title = panel.headerRect;
    if (title.w <= 0.0f || title.h <= 0.0f) {
        return;
    }
    const bool overClose = panel.closeRect.w > 0.0f &&
                           panel.closeRect.contains(mouseX_, mouseY_);
    const bool hovered = draggingPanelId_ < 0 && draggingFilesPanelId_ < 0 &&
                         modal_.kind == ModalKind::None && !actionMenu_.open &&
                         inlineEdit_.kind == InlineEditKind::None && !overClose &&
                         title.contains(mouseX_, mouseY_);
    if (hovered) {
        drawList.AddRect(title, theme_.rowHover);
    }
    const float iconSize = std::min(S(16.0f), title.h);
    const Rect iconBox{title.x + S(10.0f), title.y + (title.h - iconSize) * 0.5f, iconSize,
                       iconSize};
    icons::Terminal(drawList, iconBox, hovered ? theme_.accent : theme_.textDim);

    const float textX = iconBox.right() + S(8.0f);
    float titleRight = title.right() - S(8.0f);
    if (panel.closeRect.w > 0.0f) {
        titleRight = panel.closeRect.x - S(8.0f);
    }
    const float titleWidth = std::max(0.0f, titleRight - textX);
    const int titlePx = Px(13.0f);
    if (titleWidth > 0.0f) {
        drawList.AddTextEllipsized(fonts_, textX,
                                   BaselineInRect(title, kFaceBold, titlePx), panel.title,
                                   kFaceBold, titlePx, theme_.text, titleWidth);
    }
}

void EditorWorkspace::DrawTerminalTabs(DrawList& drawList, Panel& panel) {
    const TerminalTabLayout layout = ComputeTerminalTabLayout(panel);
    if (layout.strip.w <= 1.0f || layout.strip.h <= 1.0f) {
        return;
    }
    // VS Code-like vertical terminal list pinned to the right edge of the
    // terminal body: one row per hidden cmd session, a close cross on the
    // active / hovered row and a "新建终端" row underneath.
    drawList.AddRect(layout.strip, theme_.codeTabBarBg);
    const bool dividerActive =
        panel.id == terminalTabsResizePanel_ || layout.divider.contains(mouseX_, mouseY_);
    const float dividerW =
        dividerActive ? std::max(2.0f, S(2.0f)) : std::max(1.0f, S(1.0f));
    drawList.AddRect({layout.strip.x - dividerW * 0.5f, layout.strip.y, dividerW,
                      layout.strip.h},
                     dividerActive ? theme_.accent : theme_.divider);

    const float iconSize = S(15.0f);
    const int titlePx = Px(12.0f);
    for (int slot = 0; slot < static_cast<int>(layout.tabs.size()); ++slot) {
        const int index = layout.firstTab + slot;
        if (index < 0 || index >= static_cast<int>(panel.terminals.size())) {
            continue;
        }
        const Rect& row = layout.tabs[static_cast<size_t>(slot)];
        const Rect& closeRect = layout.closes[static_cast<size_t>(slot)];
        const bool active = index == panel.activeTerminal;
        const bool rowHover = row.contains(mouseX_, mouseY_);
        const bool overClose = closeRect.contains(mouseX_, mouseY_);
        if (active) {
            drawList.AddRoundedRect(row, S(5.0f), theme_.codeTabHoverBg);
            drawList.AddRoundedRect(
                {row.x, row.y + S(5.0f), std::max(2.0f, S(2.0f)), row.h - S(10.0f)},
                S(1.0f), theme_.accent);
        } else if (rowHover) {
            drawList.AddRoundedRect(row, S(5.0f), theme_.rowHover);
        }

        const float iconX = row.x + S(9.0f);
        const Rect iconBox{iconX, row.y + (row.h - iconSize) * 0.5f, iconSize, iconSize};
        icons::Terminal(drawList, iconBox, active ? theme_.text : theme_.textDim);

        const bool showClose = active || rowHover;
        const float textX = iconBox.right() + S(6.0f);
        float textRight = row.right() - S(6.0f);
        if (showClose) {
            textRight = closeRect.x - S(2.0f);
        }
        const float titleWidth = std::max(0.0f, textRight - textX);
        if (titleWidth > S(8.0f)) {
            drawList.AddTextEllipsized(
                fonts_, textX, BaselineInRect(row, kFaceRegular, titlePx),
                TerminalTabTitleFor(panel, index), kFaceRegular, titlePx,
                active ? theme_.text : theme_.textDim, titleWidth);
        }

        if (showClose) {
            if (overClose) {
                drawList.AddRoundedRect(closeRect, S(4.0f), theme_.rowHover);
            }
            const Color cross =
                overClose ? theme_.danger : (active ? theme_.textDim : theme_.textFaint);
            const float cx = closeRect.center().x;
            const float cy = closeRect.center().y;
            const float r = S(3.6f);
            const float thickness = std::max(1.2f, S(1.2f));
            drawList.AddLine({cx - r, cy - r}, {cx + r, cy + r}, thickness, cross);
            drawList.AddLine({cx - r, cy + r}, {cx + r, cy - r}, thickness, cross);
        }
    }

    if (layout.addButton.w > 1.0f && layout.addButton.h > 1.0f) {
        const bool hovered = layout.addButton.contains(mouseX_, mouseY_);
        if (hovered) {
            drawList.AddRoundedRect(layout.addButton, S(5.0f), theme_.rowHover);
        }
        const Color color = hovered ? theme_.text : theme_.textDim;
        const float plusX = layout.addButton.x + S(9.0f) + S(7.0f);
        const float plusY = layout.addButton.center().y;
        const float r = S(4.5f);
        const float thickness = std::max(1.3f, S(1.4f));
        drawList.AddLine({plusX - r, plusY}, {plusX + r, plusY}, thickness, color);
        drawList.AddLine({plusX, plusY - r}, {plusX, plusY + r}, thickness, color);
        const int labelPx = Px(12.0f);
        drawList.AddText(fonts_, layout.addButton.x + S(9.0f) + S(14.0f) + S(7.0f),
                         BaselineInRect(layout.addButton, kFaceRegular, labelPx), "新建终端",
                         kFaceRegular, labelPx, color);
    }

    if (layout.scrollbarTrack.w > 1.0f && layout.scrollbarThumb.w > 1.0f) {
        drawList.AddRoundedRect(layout.scrollbarTrack, layout.scrollbarTrack.w * 0.5f,
                                WithAlpha(theme_.divider, 110));
        const bool thumbActive = panel.terminalTabScrollDragging ||
                                 layout.scrollbarThumb.contains(mouseX_, mouseY_);
        drawList.AddRoundedRect(layout.scrollbarThumb, layout.scrollbarThumb.w * 0.5f,
                                thumbActive ? theme_.textDim
                                            : WithAlpha(theme_.scrollThumb, 210));
    }
}

void EditorWorkspace::DrawSceneProperties(DrawList& drawList, Panel& panel) {
    const Rect full = SceneFullBodyRect(panel);
    const Rect splitter = SceneSplitterRect(panel);
    if (full.w <= 0.0f || full.h <= 0.0f) {
        return;
    }
    const Rect side = SceneSideRect(panel);
    if (side.w > 0.0f && side.h > 0.0f) {
        DrawSceneOutliner(drawList, panel);
        DrawScenePropertiesPanel(drawList, panel);
        const Rect horizontal = SceneHorizontalSplitterRect(panel);
        const bool sideActive = activeSceneSideSplitter_.panelId == panel.id ||
                                hoverSceneSideSplitterPanelId_ == panel.id;
        const Color sideColor = sideActive ? theme_.accent : theme_.divider;
        const float sideThickness =
            sideActive ? std::max(2.0f, S(2.0f)) : std::max(1.0f, S(1.0f));
        const float dividerY = SceneOutlinerRect(panel).bottom();
        drawList.AddRect({side.x, dividerY - sideThickness * 0.5f, side.w, sideThickness},
                         sideColor);
        (void)horizontal;
    }

    if (splitter.w <= 0.0f) {
        return;
    }
    const bool active =
        activeSceneSplitter_.panelId == panel.id || hoverSceneSplitterPanelId_ == panel.id;
    const Color color = active ? theme_.accent : theme_.divider;
    const float thickness = active ? std::max(2.0f, S(2.0f)) : std::max(1.0f, S(1.0f));
    const float dividerX = splitter.x + splitter.w * 0.5f;
    drawList.AddRect({dividerX - thickness * 0.5f, full.y, thickness, full.h}, color);
}

namespace {

// Per-frame acceleration structure for depth-testing ground grid lines against
// the shaded scene. Only cells covered by a rendered surface can hide a grid
// line, so an 8x8-cell tile bitmap lets lines that do not touch any object take
// the original untouched fast path; just the lines crossing an object are
// sampled against the exact depth buffer.
struct SceneGridOccluder {
    const SceneViewportDepthView* view = nullptr;
    int tileSize = 8;
    int tilesX = 0;
    int tilesY = 0;
    bool active = false;
    std::vector<uint8_t> coveredTiles;

    void Build(const SceneViewportDepthView* depthView) {
        view = depthView;
        active = false;
        tilesX = 0;
        tilesY = 0;
        coveredTiles.clear();
        if (view == nullptr || !view->Valid()) {
            view = nullptr;
            return;
        }
        tilesX = (view->width + tileSize - 1) / tileSize;
        tilesY = (view->height + tileSize - 1) / tileSize;
        coveredTiles.assign(static_cast<size_t>(tilesX) * static_cast<size_t>(tilesY), 0);
        for (int iy = 0; iy < view->height; ++iy) {
            const float* row =
                view->depth + static_cast<size_t>(iy) * static_cast<size_t>(view->width);
            uint8_t* tileRow =
                coveredTiles.data() + static_cast<size_t>(iy / tileSize) *
                                          static_cast<size_t>(tilesX);
            for (int ix = 0; ix < view->width; ++ix) {
                if (std::isfinite(row[ix])) {
                    tileRow[ix / tileSize] = 1;
                    active = true;
                }
            }
        }
    }

    // True when the axis-aligned cell rectangle intersects a tile that holds
    // at least one shaded scene pixel. Conservative: false positives only
    // send the line through the exact per-sample depth path below.
    bool HasSurfaceInCells(int x0, int y0, int x1, int y1) const {
        if (!active) {
            return false;
        }
        x0 = std::max(0, x0 / tileSize);
        y0 = std::max(0, y0 / tileSize);
        x1 = std::min(tilesX - 1, x1 / tileSize);
        y1 = std::min(tilesY - 1, y1 / tileSize);
        for (int ty = y0; ty <= y1; ++ty) {
            const uint8_t* row = coveredTiles.data() +
                                 static_cast<size_t>(ty) * static_cast<size_t>(tilesX);
            for (int tx = x0; tx <= x1; ++tx) {
                if (row[tx] != 0) {
                    return true;
                }
            }
        }
        return false;
    }

    bool HasSurfaceNearScreenRect(float minX, float minY, float maxX, float maxY) const {
        if (!active) {
            return false;
        }
        const float inverseCell = 1.0f / view->cell;
        const float lx0 = (minX - view->body.x) * inverseCell;
        const float lx1 = (maxX - view->body.x) * inverseCell;
        const float ly0 = (minY - view->body.y) * inverseCell;
        const float ly1 = (maxY - view->body.y) * inverseCell;
        if (!(lx1 >= 0.0f && ly1 >= 0.0f && lx0 <= static_cast<float>(view->width) &&
              ly0 <= static_cast<float>(view->height))) {
            return false;
        }
        const int x0 = static_cast<int>(std::floor(std::max(lx0, 0.0f)));
        const int y0 = static_cast<int>(std::floor(std::max(ly0, 0.0f)));
        const int x1 =
            std::min(view->width - 1, static_cast<int>(std::floor(std::max(lx1, 0.0f))));
        const int y1 =
            std::min(view->height - 1, static_cast<int>(std::floor(std::max(ly1, 0.0f))));
        if (x1 < x0 || y1 < y0) {
            return false;
        }
        return HasSurfaceInCells(x0, y0, x1, y1);
    }

    // A grid fragment at `gridDepth` is hidden only by a strictly nearer (or
    // coplanar) shaded surface; the tiny relative guard absorbs float
    // round-off between the grid plane and geometry resting on it.
    bool FragmentHidden(float x, float y, float gridDepth) const {
        const float lx = (x - view->body.x) / view->cell;
        const float ly = (y - view->body.y) / view->cell;
        if (!(lx >= 0.0f && ly >= 0.0f)) {
            return false;
        }
        const int ix = static_cast<int>(std::floor(lx));
        const int iy = static_cast<int>(std::floor(ly));
        if (ix >= view->width || iy >= view->height) {
            return false;
        }
        const float surface =
            view->depth[static_cast<size_t>(iy) * static_cast<size_t>(view->width) +
                        static_cast<size_t>(ix)];
        if (!std::isfinite(surface)) {
            return false;
        }
        const float guard = 1.0e-4f * std::max(1.0f, std::fabs(surface));
        return !(gridDepth < surface - guard);
    }

    // Tests the five points spanning the line's half-thickness across its
    // normal: if any covered pixel belongs to a nearer surface the line is
    // hidden there, so the grid never bleeds over the front object's pixels.
    bool LineVisibleAt(float x, float y, float normalX, float normalY, float gridDepth) const {
        static constexpr float kOffsets[5] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
        for (float offset : kOffsets) {
            if (FragmentHidden(x + normalX * offset, y + normalY * offset, gridDepth)) {
                return false;
            }
        }
        return true;
    }
};

// Ground grid renderer. Kept in its own function so the large perspective LOD /
// clipping locals do not enlarge DrawSceneViewport's Debug stack frame.
void DrawSceneGrid(DrawList& drawList, const ViewportCamera& camera, const SceneViewState& view,
                    const Rect& body, float scale, const SceneViewportDepthView* depthView) {
    auto S = [scale](float value) { return std::round(value * scale); };
    auto smoothStep = [](float edge0, float edge1, float value) {
        const float t = Clamp01((value - edge0) / (edge1 - edge0));
        return t * t * (3.0f - 2.0f * t);
    };
    static thread_local SceneGridOccluder occluder;
    occluder.Build(depthView);
    static thread_local std::vector<uint8_t> visibilitySamples;
    // Emits one gradient grid quad, clipped against the scene depth buffer.
    // With no scene surfaces the original quad is emitted untouched. Lines
    // that only pass near an object take the same fast path; a line crossing
    // an object is sampled along the screen span inside the viewport and only
    // the parts where the grid is strictly in front of (or clear of) every
    // shaded surface are kept.
    auto emitLine = [&](const Vec2& pa, const Vec2& pb, float thickness, Color colorA,
                        Color colorB, float depthA, float depthB) {
        if (!occluder.active) {
            drawList.AddLineGradient(pa, pb, thickness, colorA, colorB);
            return;
        }
        const float dx = pb.x - pa.x;
        const float dy = pb.y - pa.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length < 0.001f) {
            return;
        }
        const float half = thickness * 0.5f;
        const float normalX = -dy / length * half;
        const float normalY = dx / length * half;
        const float minX = std::min(pa.x, pb.x) - std::fabs(normalX);
        const float maxX = std::max(pa.x, pb.x) + std::fabs(normalX);
        const float minY = std::min(pa.y, pb.y) - std::fabs(normalY);
        const float maxY = std::max(pa.y, pb.y) + std::fabs(normalY);
        if (!occluder.HasSurfaceNearScreenRect(minX, minY, maxX, maxY)) {
            drawList.AddLineGradient(pa, pb, thickness, colorA, colorB);
            return;
        }
        // Only the part inside the viewport can be visible. Liang-Barsky
        // clips the screen segment centreline to the viewport so huge projected
        // spans near the camera stay bounded work and the margin outside the
        // body never produces depth-test samples that no surface covers.
        float tLo = 0.0f;
        float tHi = 1.0f;
        const auto clipAxis = [&](float origin, float delta, float lo, float hi) {
            if (std::fabs(delta) < 1.0e-9f) {
                return origin >= lo && origin <= hi;
            }
            float a = (lo - origin) / delta;
            float b = (hi - origin) / delta;
            if (a > b) {
                std::swap(a, b);
            }
            tLo = std::max(tLo, a);
            tHi = std::min(tHi, b);
            return tHi >= tLo;
        };
        if (!clipAxis(pa.x, dx, body.x, body.right()) ||
            !clipAxis(pa.y, dy, body.y, body.bottom())) {
            return;
        }
        const float sampleStep = std::max(0.5f, occluder.view->cell * 0.5f);
        const int samples =
            std::max(1, static_cast<int>(std::ceil((tHi - tLo) * length / sampleStep)));
        visibilitySamples.resize(static_cast<size_t>(samples) + 1);
        auto depthAlong = [&](float t) {
            if (camera.perspective) {
                const float inverse = (1.0f - t) / depthA + t / depthB;
                return inverse > 0.0f ? 1.0f / inverse : std::numeric_limits<float>::max();
            }
            return depthA + (depthB - depthA) * t;
        };
        bool anyHidden = false;
        for (int i = 0; i <= samples; ++i) {
            const float t = tLo + (tHi - tLo) * (static_cast<float>(i) / samples);
            const Vec2 point{pa.x + dx * t, pa.y + dy * t};
            const bool visible = occluder.LineVisibleAt(point.x, point.y, normalX, normalY,
                                                         depthAlong(t));
            visibilitySamples[static_cast<size_t>(i)] = visible ? 1u : 0u;
            anyHidden = anyHidden || !visible;
        }
        if (!anyHidden) {
            drawList.AddLineGradient(pa, pb, thickness, colorA, colorB);
            return;
        }
        const auto mixChannel = [](uint8_t from, uint8_t to, float amount) {
            return static_cast<uint8_t>(std::lround(
                static_cast<float>(from) +
                (static_cast<float>(to) - static_cast<float>(from)) * amount));
        };
        const auto colorAt = [&](float t) {
            Color mixed;
            mixed.r = mixChannel(colorA.r, colorB.r, t);
            mixed.g = mixChannel(colorA.g, colorB.g, t);
            mixed.b = mixChannel(colorA.b, colorB.b, t);
            mixed.a = mixChannel(colorA.a, colorB.a, t);
            return mixed;
        };
        const auto emitRun = [&](int first, int last) {
            const float t0 =
                tLo + (tHi - tLo) * (static_cast<float>(first) / static_cast<float>(samples));
            const float t1 =
                tLo + (tHi - tLo) * (static_cast<float>(last) / static_cast<float>(samples));
            if (t1 - t0 <= 1.0e-7f) {
                return;
            }
            const Vec2 start{pa.x + dx * t0, pa.y + dy * t0};
            const Vec2 end{pa.x + dx * t1, pa.y + dy * t1};
            drawList.AddLineGradient(start, end, thickness, colorAt(t0), colorAt(t1));
        };
        int runStart = -1;
        for (int i = 0; i <= samples; ++i) {
            const bool visible = visibilitySamples[static_cast<size_t>(i)] != 0;
            if (visible && runStart < 0) {
                runStart = i;
            } else if (!visible && runStart >= 0) {
                emitRun(runStart, i - 1);
                runStart = -1;
            }
        }
        if (runStart >= 0) {
            emitRun(runStart, samples);
        }
    };
    // Lines fade with depth so the dense far end of the perspective grid melts
    // into the viewport background instead of piling up into a bright horizon.
    // `styleStart..styleEnd` optionally fades a line from its full color weight
    // down to `styleMinorFactor` of it with depth (major -> minor transition).
    auto drawFadedLine = [&](const Vec3& a, const Vec3& b, float thickness, Color color,
                             float fadeStart, float fadeEnd, float styleStart,
                             float styleEnd, float styleMinorFactor) {
        int segments = 1;
        const bool styled = styleEnd > styleStart && styleMinorFactor < 0.9999f;
        const float depthA = ToCameraSpace(camera, a).z;
        const float depthB = ToCameraSpace(camera, b).z;
        const float nearDepth = std::min(depthA, depthB);
        const float farDepth = std::max(depthA, depthB);
        const float constantUntil = styled ? std::min(fadeStart, styleStart) : fadeStart;
        if (farDepth <= constantUntil) {
            // The whole segment is in the fully opaque range: one gradient
            // quad with identical end colours is enough. This keeps the
            // near fine-LOD grid cheap even though it now spans the fixed
            // render distance with several LOD levels.
            segments = 1;
        } else if (nearDepth >= fadeEnd) {
            return;
        } else {
            segments = styled ? 16 : 10;
        }
        auto depthFade = [&](const Vec3& point) {
            const float depth = ToCameraSpace(camera, point).z;
            float fade = 1.0f - smoothStep(fadeStart, fadeEnd, depth);
            if (styled) {
                const float styleT = smoothStep(styleStart, styleEnd, depth);
                fade *= 1.0f - (1.0f - styleMinorFactor) * styleT;
            }
            return fade;
        };
        auto scaledColor = [&](float fade) {
            Color faded = color;
            faded.a = static_cast<uint8_t>(
                std::lround(static_cast<float>(color.a) * std::max(0.0f, fade)));
            return faded;
        };
        Vec3 previous = a;
        float previousFade = depthFade(a);
        for (int segment = 1; segment <= segments; ++segment) {
            const float t = static_cast<float>(segment) / static_cast<float>(segments);
            const Vec3 next = a + (b - a) * t;
            const float nextFade = depthFade(next);
            if (previousFade > 0.001f || nextFade > 0.001f) {
                Vec2 pa;
                Vec2 pb;
                float depthPrevious = 0.0f;
                float depthNext = 0.0f;
                if (ProjectSceneSegmentWithDepth(camera, previous, next, pa, pb, depthPrevious,
                                                 depthNext, kSceneGridNearClip)) {
                    // A single gradient quad per segment: no round end caps and
                    // no per-vertex alpha stepping, so the dense grid stays cheap.
                    emitLine(pa, pb, thickness, scaledColor(previousFade),
                             scaledColor(nextFade), depthPrevious, depthNext);
                }
            }
            previous = next;
            previousFade = nextFade;
        }
    };

    // Infinite ground grid: the finest cell size follows the camera distance so
    // spacing stays readable at the orbit target, but never goes below the
    // fixed 0.5 x 0.5 world-unit minimum cell. Lines are always generated from
    // the visible camera-centred region on the infinite plane rather than a
    // fixed square around the world origin, so panning / orbiting far away
    // never reaches an edge. In perspective each level is replaced by the next
    // (10x coarser) one before its lines become too dense to rasterize cleanly.
    // The orthographic branch uses the classic 10-way minor/major grid and a
    // zoom-scaled fade so its horizon melts into the background as well.
    const float focal = std::max(camera.focal, 1.0f);
    const float worldPerPixel = view.distance / focal;
    const float rawCell = 60.0f * worldPerPixel;
    // Anchor the decade ladder at the minimum cell: its finest rung is the
    // fixed 0.5 unit cell, and zooming closer clamps the level at zero with
    // the finest lines held fully visible instead of adding smaller cells.
    const float logCell = std::log10(std::max(rawCell / kSceneGridMinCellSize, 1.0e-6f));
    const float cellLevel = std::max(0.0f, std::floor(logCell));
    const float baseCell = kSceneGridMinCellSize * std::pow(10.0f, cellLevel);
    const float cellFraction = logCell - cellLevel;
    const float fineFade = 1.0f - smoothStep(0.55f, 0.95f, cellFraction);
    const float minorAlpha = kSceneGridMinorLineAlpha * fineFade;
    const float majorAlpha = kSceneGridMajorLineAlpha;
    const float minorThickness = std::max(1.0f, S(1.0f));
    const float majorThickness = std::max(1.0f, S(1.35f));
    const float axisThickness = std::max(1.5f, S(1.8f));
    const float gridFadeStart =
        camera.perspective ? kSceneGridRenderStart
                           : std::max(kSceneGridRenderStart, view.distance * 5.0f);
    const float gridFadeEnd =
        camera.perspective ? kSceneGridRenderEnd
                           : std::max(kSceneGridRenderEnd, view.distance * 10.0f);
    float axisMinX = 0.0f;
    float axisMaxX = 0.0f;
    float axisMinY = 0.0f;
    float axisMaxY = 0.0f;
    if (camera.perspective) {
        const float eyeX = camera.eye.x;
        const float eyeY = camera.eye.y;
        const float eyeZ = camera.eye.z;
        const float fwdX = camera.forward.x;
        const float fwdY = camera.forward.y;
        const float fwdZ = camera.forward.z;
        const float tanHalfFovX = body.w > 0.0f ? (body.w * 0.5f) / focal : 1.0f;
        const float zClipNear = kSceneGridNearClip;
        auto clipLineToDepth = [](float& lo, float& hi, float zAtZero, float slope,
                                  float zNear, float zFar) {
            if (std::fabs(slope) < 1.0e-7f) {
                return zAtZero >= zNear && zAtZero <= zFar;
            }
            float a = (zNear - zAtZero) / slope;
            float b = (zFar - zAtZero) / slope;
            if (a > b) {
                std::swap(a, b);
            }
            lo = std::max(lo, a);
            hi = std::min(hi, b);
            return hi > lo + 1.0e-5f;
        };
        // The projected spacing of a ground line is largest along the view
        // direction (C * focal / depth) and shrinks with the vertical
        // foreshortening of the ground plane (C * focal * |eye.z| / depth^2).
        // Both keep shrinking towards the horizon; drawing every level out to
        // the fixed fade distance either piled thousands of faint lines into
        // a white horizon band or produced wavy moire ripples where the rows
        // beat against the pixel grid. Limit every level to the camera depth
        // where its lines are still separated by kSceneGridMinLineSpacingPixels,
        // then fade it out. As in Blender's grid, a level is a faint minor
        // sub-grid while the next finer level is still visible, and crossfades
        // to a bold major line as that finer level fades with distance. The
        // result is a consistent hierarchy (bold major lines with faint
        // subdivisions) whose details dissolve smoothly instead of jumping
        // between dense and sparse patches or piling up sub-pixel lines.
        const double eyeHeight = std::fabs(static_cast<double>(camera.eye.z));
        float levelCell = baseCell;
        for (int level = 0; level < kSceneGridMaxPerspectiveLevels; ++level) {
            const double axisScale =
                static_cast<double>(levelCell) * focal / kSceneGridMinLineSpacingPixels;
            const double spacingLimit =
                std::min(axisScale, std::sqrt(axisScale * eyeHeight));
            const double densityDepth =
                std::min(static_cast<double>(kSceneGridRenderEnd), spacingLimit);
            const float maxDepth = static_cast<float>(densityDepth);
            // Fade a level out as its lines approach the density limit:
            // otherwise a level that runs out before the fixed world fade
            // distance would visibly stop while still opaque. Levels that
            // reach the world fade distance keep the 80..320 fade.
            const float levelFadeEnd = static_cast<float>(densityDepth);
            const float levelFadeStart =
                std::min(kSceneGridRenderStart, levelFadeEnd * 0.25f);
            const bool coverageComplete = maxDepth >= kSceneGridRenderEnd - 1.0e-3f;
            const bool lastLevel =
                level >= kSceneGridMaxPerspectiveLevels - 1 || coverageComplete;
            if (maxDepth > zClipNear) {
                const float thickness = majorThickness;
                float lineAlpha = minorAlpha;
                float styleStart = -1.0f;
                float styleEnd = -1.0f;
                float styleMinorFactor = 1.0f;
                if (level > 0) {
                    const double previousAxis =
                        static_cast<double>(levelCell / kSceneGridLodRatio) * focal /
                        kSceneGridMinLineSpacingPixels;
                    const double previousEnd =
                        std::min(static_cast<double>(kSceneGridRenderEnd),
                                 std::min(previousAxis, std::sqrt(previousAxis * eyeHeight)));
                    styleStart = static_cast<float>(previousEnd) * 0.25f;
                    styleEnd = static_cast<float>(previousEnd);
                    // While the finest level is fading by zoom, the next decade
                    // becomes the new minor grid: its lines crossfade from bold
                    // to the raw minor weight instead of popping at the decade
                    // boundary. Only level 1 has a finer level to compare with;
                    // all coarser levels stay at the major weight nearby.
                    const float rawMinor = kSceneGridMinorLineAlpha;
                    const float nearAlpha =
                        level == 1 ? rawMinor + (majorAlpha - rawMinor) * fineFade
                                   : majorAlpha;
                    lineAlpha = nearAlpha;
                    styleMinorFactor = rawMinor / std::max(1.0f, nearAlpha);
                }
                const Color color = WithAlpha(
                    Color{0xD2, 0xD2, 0xD2, 255},
                    static_cast<uint8_t>(std::lround(lineAlpha)));
                const float sideRadius =
                    maxDepth * (1.0f + tanHalfFovX) + levelCell;
                const float xLo = eyeX - sideRadius;
                const float xHi = eyeX + sideRadius;
                const float yLo = eyeY - sideRadius;
                const float yHi = eyeY + sideRadius;
                if (yHi > yLo) {
                    // Lines parallel to the X axis: fixed y = k * cell.
                    const int first = static_cast<int>(std::ceil(yLo / levelCell));
                    const int last = static_cast<int>(std::floor(yHi / levelCell));
                    for (int k = first; k <= last; ++k) {
                        if (k == 0 || (!lastLevel && k % kSceneGridLodStep == 0)) {
                            continue;
                        }
                        const float y = static_cast<float>(k) * levelCell;
                        float lo = xLo;
                        float hi = xHi;
                        const float zAtZero =
                            -eyeX * fwdX + (y - eyeY) * fwdY - eyeZ * fwdZ;
                        if (!clipLineToDepth(lo, hi, zAtZero, fwdX, zClipNear, maxDepth)) {
                            continue;
                        }
                        drawFadedLine({lo, y, 0.0f}, {hi, y, 0.0f}, thickness, color,
                                      levelFadeStart, levelFadeEnd, styleStart, styleEnd,
                                      styleMinorFactor);
                    }
                }
                if (xHi > xLo) {
                    // Lines parallel to the Y axis: fixed x = k * cell.
                    const int first = static_cast<int>(std::ceil(xLo / levelCell));
                    const int last = static_cast<int>(std::floor(xHi / levelCell));
                    for (int k = first; k <= last; ++k) {
                        if (k == 0 || (!lastLevel && k % kSceneGridLodStep == 0)) {
                            continue;
                        }
                        const float x = static_cast<float>(k) * levelCell;
                        float lo = yLo;
                        float hi = yHi;
                        const float zAtZero =
                            (x - eyeX) * fwdX - eyeY * fwdY - eyeZ * fwdZ;
                        if (!clipLineToDepth(lo, hi, zAtZero, fwdY, zClipNear, maxDepth)) {
                            continue;
                        }
                        drawFadedLine({x, lo, 0.0f}, {x, hi, 0.0f}, thickness, color,
                                      levelFadeStart, levelFadeEnd, styleStart, styleEnd,
                                      styleMinorFactor);
                    }
                }
            }
            if (lastLevel) {
                break;
            }
            levelCell *= kSceneGridLodRatio;
        }
        const float axisRadius =
            kSceneGridRenderEnd * (1.0f + tanHalfFovX) + baseCell;
        axisMinX = eyeX - axisRadius;
        axisMaxX = eyeX + axisRadius;
        axisMinY = eyeY - axisRadius;
        axisMaxY = eyeY + axisRadius;
    } else {
        // Keep the historical 10-way major/minor grid and scale its extent and
        // fade radius with zoom. The window follows the orbit target instead
        // of the world origin, so panning any distance leaves the grid intact.
        const float cell = baseCell;
        const float extent = std::max(view.distance * 10.0f, cell * 80.0f);
        const float centerX = view.target.x;
        const float centerY = view.target.y;
        axisMinX = centerX - extent;
        axisMaxX = centerX + extent;
        axisMinY = centerY - extent;
        axisMaxY = centerY + extent;
        const int firstLine = static_cast<int>(std::ceil(axisMinX / cell));
        const int lastLine = static_cast<int>(std::floor(axisMaxX / cell));
        for (int i = firstLine; i <= lastLine; ++i) {
            if (i == 0) {
                continue;
            }
            const bool major = (std::abs(i) % 10) == 0;
            const float alpha = major ? majorAlpha : minorAlpha;
            if (alpha <= 0.5f) {
                continue;
            }
            const float thickness = major ? majorThickness : minorThickness;
            const Color color = WithAlpha(major ? Color{0xD2, 0xD2, 0xD2, 255}
                                                : Color{0xC8, 0xC8, 0xC8, 255},
                                          static_cast<uint8_t>(std::lround(alpha)));
            const float coordinate = static_cast<float>(i) * cell;
            drawFadedLine({axisMinX, coordinate, 0.0f}, {axisMaxX, coordinate, 0.0f},
                          thickness, color, gridFadeStart, gridFadeEnd,
                          -1.0f, -1.0f, 1.0f);
            drawFadedLine({coordinate, axisMinY, 0.0f}, {coordinate, axisMaxY, 0.0f},
                          thickness, color, gridFadeStart, gridFadeEnd,
                          -1.0f, -1.0f, 1.0f);
        }
    }

    drawFadedLine({axisMinX, 0.0f, 0.0f}, {axisMaxX, 0.0f, 0.0f}, axisThickness,
                  kSceneAxisXColor, gridFadeStart, gridFadeEnd,
                  -1.0f, -1.0f, 1.0f);
    drawFadedLine({0.0f, axisMinY, 0.0f}, {0.0f, axisMaxY, 0.0f}, axisThickness,
                  kSceneAxisYColor, gridFadeStart, gridFadeEnd,
                  -1.0f, -1.0f, 1.0f);

}

} // namespace

void EditorWorkspace::DrawSceneViewport(DrawList& drawList, Panel& panel) {
    RefreshSceneCameraPreview(panel);
    const Rect fullBody = SceneBodyRect(panel);
    if (fullBody.w <= 0.0f || fullBody.h <= 0.0f) {
        return;
    }
    drawList.SetScissor(fullBody);
    const bool cameraPreview = panel.view.cameraPreview.active;
    if (cameraPreview) {
        // Camera look-through: the Camera component's background fills its
        // normalized viewport rect; any letterbox bars stay neutral charcoal.
        const SceneCameraPreviewState& preview = panel.view.cameraPreview;
        const auto channel = [](float value) {
            return static_cast<uint8_t>(
                std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
        };
        drawList.AddRect(fullBody, Color{0x1E, 0x1E, 0x1E, 255});
        drawList.AddRect(preview.FrameRect(fullBody),
                         Color{channel(preview.background.x), channel(preview.background.y),
                               channel(preview.background.z), 255});
    } else {
        // Blender's default 3D viewport grey, independent of the UI theme.
        drawList.AddRect(fullBody, Color{0x3D, 0x3D, 0x3D, 255});
    }
    // Material Mode docks a UV editor on the right; the 3D view above uses
    // the remaining left area for its camera, grid, gizmo and overlays.
    const Rect body = cameraPreview ? fullBody : SceneMeshViewportBody(panel);
    drawList.SetScissor(body);

    const ViewportCamera camera = BuildViewportCamera(panel.view, body);

    // Unity-style shape objects: MeshRenderer surfaces shaded from the
    // stored mesh data. Their depth buffer lets the ground grid pass below
    // decide per pixel whether it is in front of an object or hidden by it.
    SceneViewportDepthView depthView;
    DrawSceneMeshObjects(drawList, panel, &depthView);
    const auto drawSceneUi = [&]() {
        UiWidgetCamera uiCamera;
        uiCamera.eye = camera.eye;
        uiCamera.right = camera.right;
        uiCamera.up = camera.up;
        uiCamera.forward = camera.forward;
        uiCamera.perspective = camera.perspective;
        uiCamera.tanHalfFov = std::max(1.0e-5f, body.h * 0.5f / std::max(1.0f, camera.focal));
        uiCamera.orthoSize = std::max(1.0e-5f, body.h * 0.5f / std::max(1.0e-6f, camera.orthoScale));
        uiCamera.nearPlane = camera.nearPlane;
        uiCamera.farPlane = 100000.0f;
        // HUD panels are debug overlays in the editor and can be hidden from
        // the viewport context menu; world panels keep drawing.
        sceneUiWidgets_.Draw(panel.scene.doc, {body.w, body.h}, uiCamera, fonts_, drawList,
                             projectRoot_, false, {body.x, body.y}, panel.view.debugHud);
    };
    if (cameraPreview) {
        // A clean look through the scene Camera: no grid, markers, selection
        // outlines, orientation gizmo or edit tools obscure the framing. Only
        // the UI and the small preview badge identify the mode and how to
        // leave it.
        drawList.SetScissor(body);
        drawSceneUi();
        DrawSceneCameraPreviewHud(drawList, panel);
        drawList.ResetScissor();
        return;
    }
    DrawSceneGrid(drawList, camera, panel.view, body, scale_, &depthView);
    // Editor outlines stay on top of both the shaded surfaces and the grid.
    DrawSceneMeshOutlines(drawList, panel);
    // Skeleton overlay for objects with bones (selected active object bright).
    DrawSceneBones(drawList, panel);

    // -----------------------------------------------------------------------
    // Object markers. Empties draw a compact plain-axes marker; each light
    // draws the icon of its Unity type at its world position in the light's
    // own colour. Meshes without an active renderer fall back to a muted cube
    // marker. Selected lights also show their influence shape (range circles
    // / spot cone / area emitter) and hovering any marker brightens it.
    // -----------------------------------------------------------------------
    {
        const SceneDocument& doc = panel.scene.doc;
        auto liftChannel = [](float value) {
            const float channel = std::clamp(value, 0.0f, 1.0f);
            return static_cast<uint8_t>(
                std::lround((channel * 0.76f + 0.24f) * 255.0f));
        };
        auto gizmoColor = [&](const SceneLight& light, bool selected, bool hovered) -> Color {
            return {liftChannel(light.color.x), liftChannel(light.color.y),
                    liftChannel(light.color.z),
                    static_cast<uint8_t>(selected ? 245 : (hovered ? 235 : 175))};
        };
        auto colorWithAlpha = [](Color color, uint8_t alpha) {
            color.a = alpha;
            return color;
        };
        auto projectPoint = [&](const Vec3& point, Vec2& out) {
            const Vec3 cameraPoint = ToCameraSpace(camera, point);
            if (camera.perspective && cameraPoint.z < 0.05f) {
                return false;
            }
            out = ProjectCameraPoint(camera, cameraPoint);
            return true;
        };
        auto drawSegment = [&](const Vec3& a, const Vec3& b, float thickness, Color color) {
            Vec2 pa;
            Vec2 pb;
            if (ProjectSceneSegment(camera, a, b, pa, pb)) {
                drawList.AddLine(pa, pb, thickness, color);
            }
        };
        auto drawLoop = [&](const std::vector<Vec3>& points, float thickness, Color color) {
            const size_t count = points.size();
            if (count < 2) {
                return;
            }
            for (size_t i = 0; i < count; ++i) {
                drawSegment(points[i], points[(i + 1) % count], thickness, color);
            }
        };
        auto drawArrow = [&](const Vec3& origin, const Vec3& direction, float length,
                             float thickness, Color color) {
            const Vec3 tip = origin + direction * length;
            drawSegment(origin, tip, thickness, color);
            const float head = std::min(length * 0.24f, std::max(length * 0.6f, 0.15f));
            const Vec3 back = direction * (-head);
            const Vec3 wing = camera.right * (head * 0.42f);
            drawSegment(tip, tip + back + wing, thickness, color);
            drawSegment(tip, tip + back - wing, thickness, color);
        };
        auto unitOr = [](const Vec3& value, const Vec3& fallback) {
            const float length = std::sqrt(Dot(value, value));
            return length > 1.0e-6f ? value * (1.0f / length) : fallback;
        };

        // Collider edit mode: wireframe gizmo of the active object's shape,
        // drawn in the same green accent as the "G/R/S 编辑" toggle.
        if (panel.scene.colliderEditMode && !panel.scene.editMode &&
            !panel.scene.materialMode && !panel.scene.poseMode) {
            const SceneObject* active = doc.FindObject(panel.scene.activeObject);
            const int colliderIndex =
                active != nullptr
                    ? std::clamp(panel.scene.activeCollider, 0,
                                 std::max(0, active->ColliderCount() - 1))
                    : 0;
            const SceneCollider* activeCollider =
                active != nullptr ? active->ColliderAt(colliderIndex) : nullptr;
            if (active != nullptr && activeCollider != nullptr) {
                const SceneCollider& collider = *activeCollider;
                const Mat4 world = doc.WorldMatrix(active->id);
                const Vec3 worldCols[3] = {{world.m[0][0], world.m[1][0], world.m[2][0]},
                                           {world.m[0][1], world.m[1][1], world.m[2][1]},
                                           {world.m[0][2], world.m[1][2], world.m[2][2]}};
                const float worldScale[3] = {
                    std::sqrt(Dot(worldCols[0], worldCols[0])),
                    std::sqrt(Dot(worldCols[1], worldCols[1])),
                    std::sqrt(Dot(worldCols[2], worldCols[2]))};
                const Vec3 rotCols[3] = {unitOr(worldCols[0], Vec3{1.0f, 0.0f, 0.0f}),
                                         unitOr(worldCols[1], Vec3{0.0f, 1.0f, 0.0f}),
                                         unitOr(worldCols[2], Vec3{0.0f, 0.0f, 1.0f})};
                const auto applyWorld = [&](const Vec3& p) {
                    return Vec3{world.m[0][0] * p.x + world.m[0][1] * p.y +
                                    world.m[0][2] * p.z + world.m[0][3],
                                world.m[1][0] * p.x + world.m[1][1] * p.y +
                                    world.m[1][2] * p.z + world.m[1][3],
                                world.m[2][0] * p.x + world.m[2][1] * p.y +
                                    world.m[2][2] * p.z + world.m[2][3]};
                };
                const auto eulerColumns = [](const Vec3& deg, Vec3 cols[3]) {
                    const float x = deg.x * kPi / 180.0f;
                    const float y = deg.y * kPi / 180.0f;
                    const float z = deg.z * kPi / 180.0f;
                    const float cx = std::cos(x), sx = std::sin(x);
                    const float cy = std::cos(y), sy = std::sin(y);
                    const float cz = std::cos(z), sz = std::sin(z);
                    cols[0] = {cz * cy, sz * cy, -sy};
                    cols[1] = {cz * sy * sx - sz * cx, sz * sy * sx + cz * cx, cy * sx};
                    cols[2] = {cz * sy * cx + sz * sx, sz * sy * cx - cz * sx, cy * cx};
                };
                const Color highlight{0x7D, 0xD3, 0x9A, 235};
                const Color dim{0x7D, 0xD3, 0x9A, 165};
                const float thickness = std::max(1.0f, S(1.3f));
                if (collider.shape == SceneColliderShape::Capsule) {
                    const int dir = std::clamp(static_cast<int>(collider.capsuleDirection), 0, 2);
                    const Vec3 localAxis{dir == 0 ? 1.0f : 0.0f, dir == 1 ? 1.0f : 0.0f,
                                         dir == 2 ? 1.0f : 0.0f};
                    const Vec3 axis = unitOr(rotCols[0] * localAxis.x + rotCols[1] * localAxis.y +
                                                 rotCols[2] * localAxis.z,
                                             Vec3{0.0f, 0.0f, 1.0f});
                    float across = 0.0f;
                    for (int k = 0; k < 3; ++k) {
                        if (k != dir) {
                            across = std::max(across, std::fabs(worldScale[k]));
                        }
                    }
                    const float radius = std::max(0.001f, collider.capsuleRadius * across);
                    const Vec3 center = applyWorld(collider.capsulePosition);
                    const float height =
                        std::max(0.0f, collider.capsuleHeight * std::fabs(worldScale[dir]));
                    const float halfSegment = std::max(0.0f, height * 0.5f - radius);
                    const Vec3 ref = std::fabs(axis.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f}
                                                              : Vec3{1.0f, 0.0f, 0.0f};
                    const Vec3 bx = unitOr(Cross(axis, ref), Vec3{1.0f, 0.0f, 0.0f});
                    const Vec3 by = Cross(axis, bx);
                    const auto ring = [&](const Vec3& c) {
                        std::vector<Vec3> points;
                        for (int i = 0; i < 24; ++i) {
                            const float a = 2.0f * kPi * static_cast<float>(i) / 24.0f;
                            points.push_back(c + bx * (std::cos(a) * radius) +
                                             by * (std::sin(a) * radius));
                        }
                        return points;
                    };
                    const Vec3 top = center + axis * halfSegment;
                    const Vec3 bottom = center - axis * halfSegment;
                    drawLoop(ring(top), thickness, highlight);
                    drawLoop(ring(bottom), thickness, dim);
                    for (int i = 0; i < 4; ++i) {
                        const float a = 2.0f * kPi * static_cast<float>(i) / 4.0f;
                        const Vec3 offset = bx * (std::cos(a) * radius) + by * (std::sin(a) * radius);
                        drawSegment(top + offset, bottom + offset, thickness, dim);
                    }
                } else {
                    const bool autoShape = collider.shape == SceneColliderShape::Auto;
                    Vec3 boxCols[3];
                    if (autoShape) {
                        boxCols[0] = {1.0f, 0.0f, 0.0f};
                        boxCols[1] = {0.0f, 1.0f, 0.0f};
                        boxCols[2] = {0.0f, 0.0f, 1.0f};
                    } else {
                        eulerColumns(collider.boxRotation, boxCols);
                    }
                    Vec3 bboxMin{-0.5f, -0.5f, -0.5f};
                    Vec3 bboxMax{0.5f, 0.5f, 0.5f};
                    if (collider.shape == SceneColliderShape::Auto && active->mesh.has_value()) {
                        Vec3 meshMin, meshMax;
                        if (SceneMeshLocalBounds(*active->mesh, meshMin, meshMax)) {
                            bboxMin = meshMin;
                            bboxMax = meshMax;
                        }
                    }
                    const Vec3 size{bboxMax.x - bboxMin.x, bboxMax.y - bboxMin.y,
                                    bboxMax.z - bboxMin.z};
                    const Vec3 centerOffset{
                        (bboxMin.x + bboxMax.x) * 0.5f *
                            (autoShape ? 1.0f : collider.boxScale.x),
                        (bboxMin.y + bboxMax.y) * 0.5f *
                            (autoShape ? 1.0f : collider.boxScale.y),
                        (bboxMin.z + bboxMax.z) * 0.5f *
                            (autoShape ? 1.0f : collider.boxScale.z)};
                    Vec3 centerLocal = autoShape ? Vec3{} : collider.boxPosition;
                    if (autoShape) {
                        for (int i = 0; i < 3; ++i) {
                            centerLocal = centerLocal + boxCols[i] *
                                                            (i == 0 ? centerOffset.x
                                                                    : (i == 1 ? centerOffset.y
                                                                              : centerOffset.z));
                        }
                    }
                    Vec3 boxAxis[3];
                    float extent[3];
                    for (int i = 0; i < 3; ++i) {
                        boxAxis[i] = unitOr(rotCols[0] * boxCols[i].x + rotCols[1] * boxCols[i].y +
                                                rotCols[2] * boxCols[i].z,
                                            rotCols[i]);
                        const Vec3 scaledLocal{worldScale[0] * boxCols[i].x,
                                               worldScale[1] * boxCols[i].y,
                                               worldScale[2] * boxCols[i].z};
                        const float sizeAxis = autoShape
                                                   ? (i == 0 ? size.x : (i == 1 ? size.y : size.z))
                                                   : 1.0f;
                        const float boxExtent =
                            autoShape ? 1.0f
                                      : (i == 0 ? collider.boxScale.x
                                                : (i == 1 ? collider.boxScale.y
                                                          : collider.boxScale.z));
                        extent[i] = std::max(0.0005f, 0.5f * std::fabs(boxExtent) * sizeAxis *
                                                          std::sqrt(Dot(scaledLocal, scaledLocal)));
                    }
                    const Vec3 center = applyWorld(centerLocal);
                    Vec3 corners[8];
                    for (int mask = 0; mask < 8; ++mask) {
                        corners[mask] = center +
                                        boxAxis[0] * ((mask & 1) ? extent[0] : -extent[0]) +
                                        boxAxis[1] * ((mask & 2) ? extent[1] : -extent[1]) +
                                        boxAxis[2] * ((mask & 4) ? extent[2] : -extent[2]);
                    }
                    static const int edges[12][2] = {{0, 1}, {0, 2}, {0, 4}, {1, 3}, {1, 5}, {2, 3},
                                                     {2, 6}, {3, 7}, {4, 5}, {4, 6}, {5, 7}, {6, 7}};
                    for (const auto& edge : edges) {
                        drawSegment(corners[edge[0]], corners[edge[1]], thickness,
                                    collider.isTrigger ? dim : highlight);
                    }
                }
            }
        }

        for (const SceneObject& object : doc.Objects()) {
            if (!doc.IsObjectEffectivelyVisible(object.id)) {
                continue;
            }
            // UI objects are drawn by UiWidgetSystem (panels and widgets) and
            // should not clutter the viewport with light/empty markers.
            if (object.ui.has_value()) {
                continue;
            }
            if (!object.light.has_value()) {
                const bool editing = (panel.scene.editMode || panel.scene.materialMode) &&
                                     panel.scene.editObjectId == object.id;
                const bool wireMesh = object.mesh.has_value() &&
                                      object.mesh->polygons.empty() &&
                                      !object.mesh->wireEdges.empty();
                const bool renderedMesh =
                    wireMesh || (object.mesh.has_value() &&
                                 SceneObjectHasEnabledMeshRenderer(object) &&
                                 SceneMeshValidTriangleCount(*object.mesh) > 0);
                if ((renderedMesh || editing) && object.IsMeshLike()) {
                    continue; // Drawn as shaded geometry (and overlay in Edit Mode).
                }
                const Mat4 world = doc.WorldMatrix(object.id);
                const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
                Vec2 screenCenter;
                if (!projectPoint(position, screenCenter)) {
                    continue;
                }
                const bool selected = panel.scene.selected.count(object.id) > 0 ||
                                      panel.scene.activeObject == object.id;
                const bool hovered = hoverSceneObjectId_ == object.id;
                const Color emptyColor = selected ? Color{0x6E, 0xA8, 0xFF, 255}
                                                 : (hovered ? Color{0xEA, 0xF1, 0xFB, 245}
                                                            : Color{0xC6, 0xCB, 0xD4, 175});
                const float iconSize = SceneObjectIconSize(panel, object);
                if (object.camera.has_value() && selected && !object.IsMeshLike()) {
                    // Selected camera: draw its view frustum in world space so
                    // perspective / orthographic projection, FOV (or size),
                    // clipping planes and aspect are visible in the editor.
                    const SceneCamera& objectCamera = *object.camera;
                    const Vec3 camRight =
                        unitOr({world.m[0][0], world.m[1][0], world.m[2][0]},
                               {1.0f, 0.0f, 0.0f});
                    const Vec3 camUp =
                        unitOr({world.m[0][1], world.m[1][1], world.m[2][1]},
                               {0.0f, 1.0f, 0.0f});
                    const Vec3 camForward =
                        unitOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]},
                               {0.0f, 0.0f, -1.0f});
                    float aspect = 1.0f;
                    if (body.h > 1.0f && body.w > 1.0f) {
                        aspect = body.w / body.h;
                    }
                    if (objectCamera.rect.height > 1.0e-4f) {
                        aspect *= objectCamera.rect.width / objectCamera.rect.height;
                    }
                    const bool perspective =
                        objectCamera.projection == SceneCameraProjection::Perspective;
                    const float tanHalfFov =
                        std::tan(std::clamp(objectCamera.fieldOfView, 1.0f, 179.0f) *
                                 0.5f * kPi / 180.0f);
                    const float nearDistance = objectCamera.nearClipPlane;
                    // Keep the illustrated frustum readable in the editor; the
                    // true clip planes remain untouched in the component data.
                    const float farDistance =
                        std::min(objectCamera.farClipPlane,
                                 std::max(nearDistance + 0.25f, panel.view.distance * 0.8f));
                    const auto cornersAt = [&](float distance) {
                        const float halfHeight =
                            perspective ? distance * tanHalfFov : objectCamera.orthographicSize;
                        const float halfWidth = halfHeight * aspect;
                        const Vec3 center = position + camForward * distance;
                        return std::vector<Vec3>{
                            center - camRight * halfWidth - camUp * halfHeight,
                            center + camRight * halfWidth - camUp * halfHeight,
                            center + camRight * halfWidth + camUp * halfHeight,
                            center - camRight * halfWidth + camUp * halfHeight,
                        };
                    };
                    if (nearDistance > 0.0f && farDistance > nearDistance) {
                        const std::vector<Vec3> nearCorners = cornersAt(nearDistance);
                        const std::vector<Vec3> farCorners = cornersAt(farDistance);
                        const Color frustumColor = WithAlpha(emptyColor, 190);
                        const float frustumThickness = std::max(1.0f, S(1.15f));
                        drawLoop(nearCorners, frustumThickness, frustumColor);
                        drawLoop(farCorners, frustumThickness, frustumColor);
                        for (size_t i = 0; i < nearCorners.size(); ++i) {
                            drawSegment(nearCorners[i], farCorners[i], frustumThickness,
                                        frustumColor);
                        }
                    }
                }
                if (selected) {
                    drawList.AddCircle(screenCenter, S(11.0f), WithAlpha(emptyColor, 34), 24);
                    drawList.AddRing(screenCenter, S(15.0f), S(13.5f),
                                     WithAlpha(emptyColor, 165), 28);
                } else if (hovered) {
                    drawList.AddCircle(screenCenter, S(12.0f), Color{255, 255, 255, 22}, 24);
                }
                const Rect iconBox{screenCenter.x - iconSize * 0.5f,
                                   screenCenter.y - iconSize * 0.5f, iconSize, iconSize};
                if (object.camera.has_value()) {
                    icons::Camera(drawList, iconBox, emptyColor);
                } else if (object.IsMeshLike()) {
                    icons::Cube(drawList, iconBox, emptyColor);
                } else {
                    icons::Empty(drawList, iconBox, emptyColor);
                }
                continue;
            }
            const SceneLight& light = *object.light;
            const bool selected = panel.scene.selected.count(object.id) > 0 ||
                                  panel.scene.activeObject == object.id;
            const bool hovered = hoverSceneObjectId_ == object.id;
            const Mat4 world = doc.WorldMatrix(object.id);
            const Vec3 position{world.m[0][3], world.m[1][3], world.m[2][3]};
            const Vec3 localRight =
                unitOr({world.m[0][0], world.m[1][0], world.m[2][0]}, {1.0f, 0.0f, 0.0f});
            const Vec3 localUp =
                unitOr({world.m[0][1], world.m[1][1], world.m[2][1]}, {0.0f, 1.0f, 0.0f});
            // Like Unity lights, these are oriented by their Transform. In
            // this Z-up scene the emission axis is the object's local -Z
            // (which points straight down at identity rotation); the same
            // axis orients spot cones, area emitters and direction arrows.
            const Vec3 forward =
                unitOr({-world.m[0][2], -world.m[1][2], -world.m[2][2]}, {0.0f, 0.0f, -1.0f});
            Vec2 screenCenter;
            if (!projectPoint(position, screenCenter)) {
                continue;
            }
            const Color color = gizmoColor(light, selected, hovered);
            const Color softColor = colorWithAlpha(color, static_cast<uint8_t>(selected ? 95 : 60));
            const float thickness = std::max(1.0f, S(selected ? 1.55f : 1.2f));
            const float iconSize = SceneObjectIconSize(panel, object);
            const Rect iconBox{screenCenter.x - iconSize * 0.5f,
                               screenCenter.y - iconSize * 0.5f, iconSize, iconSize};

            if (light.type == SceneLightType::Point && selected) {
                // Selected point light: its Range as three great circles
                // through the light's world position.
                const float radius = std::max(light.range, 0.01f);
                const Vec3 axes[3][2] = {{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
                                         {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
                                         {{0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}}};
                std::vector<Vec3> circle;
                circle.reserve(48);
                for (const auto& pair : axes) {
                    circle.clear();
                    for (int i = 0; i < 48; ++i) {
                        const float angle = static_cast<float>(i) * (2.0f * kPi / 48.0f);
                        circle.push_back(position +
                                         pair[0] * (std::cos(angle) * radius) +
                                         pair[1] * (std::sin(angle) * radius));
                    }
                    drawLoop(circle, std::max(1.0f, S(1.1f)), softColor);
                }
            } else if (light.type == SceneLightType::Spot) {
                // Spot cone: apex at the light, base disc at Range with the
                // half-angle taken from Spot Angle (degrees).
                const float range = std::max(light.range, 0.01f);
                const float halfAngle =
                    std::clamp(light.spotAngle, 1.0f, 179.0f) * 0.5f * kPi / 180.0f;
                const float baseRadius = std::min(range * std::tan(halfAngle), range * 4.0f);
                const Vec3 baseCenter = position + forward * range;
                std::vector<Vec3> base;
                base.reserve(40);
                for (int i = 0; i < 40; ++i) {
                    const float angle = static_cast<float>(i) * (2.0f * kPi / 40.0f);
                    base.push_back(baseCenter + localRight * (std::cos(angle) * baseRadius) +
                                   localUp * (std::sin(angle) * baseRadius));
                }
                drawLoop(base, thickness, colorWithAlpha(color, static_cast<uint8_t>(selected ? 210 : 120)));
                const uint8_t edgeAlpha = static_cast<uint8_t>(selected ? 210 : 110);
                for (int i = 0; i < 4; ++i) {
                    drawSegment(position, base[static_cast<size_t>(i * 10)], thickness,
                                colorWithAlpha(color, edgeAlpha));
                }
                if (selected) {
                    drawArrow(position, forward, std::min(range, std::max(1.0f, panel.view.distance * 0.18f)),
                              thickness, softColor);
                }
            } else if (light.type == SceneLightType::Area) {
                // Area emitter: Rectangle (Width x Height) or Disc (Radius),
                // lying in the light's local XY plane.
                std::vector<Vec3> outline;
                if (light.areaShape == SceneAreaLightShape::Rectangle) {
                    const Vec3 halfWidth = localRight * (std::max(light.areaWidth, 0.001f) * 0.5f);
                    const Vec3 halfHeight = localUp * (std::max(light.areaHeight, 0.001f) * 0.5f);
                    outline = {position - halfWidth - halfHeight, position + halfWidth - halfHeight,
                               position + halfWidth + halfHeight, position - halfWidth + halfHeight};
                } else {
                    const float radius = std::max(light.areaRadius, 0.001f);
                    for (int i = 0; i < 48; ++i) {
                        const float angle = static_cast<float>(i) * (2.0f * kPi / 48.0f);
                        outline.push_back(position +
                                          localRight * (std::cos(angle) * radius) +
                                          localUp * (std::sin(angle) * radius));
                    }
                }
                const Color outlineColor =
                    colorWithAlpha(color, static_cast<uint8_t>(selected ? 235 : 150));
                if (selected && outline.size() >= 3) {
                    std::vector<Vec2> projected;
                    projected.reserve(outline.size());
                    bool visible = true;
                    for (const Vec3& point : outline) {
                        Vec2 screen;
                        if (!projectPoint(point, screen)) {
                            visible = false;
                            break;
                        }
                        projected.push_back(screen);
                    }
                    if (visible) {
                        drawList.AddPolygonFan(projected.data(),
                                               static_cast<int>(projected.size()),
                                               colorWithAlpha(color, 32));
                    }
                }
                drawLoop(outline, thickness, outlineColor);
                if (selected) {
                    const float extent = light.areaShape == SceneAreaLightShape::Rectangle
                                             ? std::max(light.areaWidth, light.areaHeight)
                                             : light.areaRadius * 2.0f;
                    drawArrow(position, forward,
                              std::max(0.75f, std::min(extent * 0.75f, 2.5f)), thickness,
                              softColor);
                }
            } else if (selected) {
                // Selected directional light: emission direction arrow.
                drawArrow(position, forward, std::max(1.5f, panel.view.distance * 0.22f),
                          thickness, colorWithAlpha(color, 200));
            }

            switch (light.type) {
            case SceneLightType::Directional:
                icons::Sun(drawList, iconBox, color);
                break;
            case SceneLightType::Point:
                icons::LightBulb(drawList, iconBox, color);
                break;
            case SceneLightType::Spot:
                icons::SpotLight(drawList, iconBox, color);
                break;
            case SceneLightType::Area:
                icons::AreaLight(drawList, iconBox, color);
                break;
            }
        }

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
    DrawSceneKnifeOverlay(drawList, panel);

    // UI panels and their widgets paint above the shaded scene, grid and
    // editor outlines, but below the editor's own overlays (gizmo, mode bars).
    drawList.SetScissor(body);
    drawSceneUi();

    // Selected UI panels / widgets get a crisp outline; a selected Text widget
    // also shows the two draggable corners of its stored text box.
    {
        const SceneDocument& doc = panel.scene.doc;
        const Color outline{0x6A, 0xB0, 0xFF, 235};
        const float thickness = std::max(1.0f, S(1.4f));
        for (const SceneObject& object : doc.Objects()) {
            if (!object.ui.has_value() || !object.ui->visible ||
                !doc.IsObjectEffectivelyVisible(object.id)) {
                continue;
            }
            const bool selected = panel.scene.selected.count(object.id) > 0 ||
                                  panel.scene.activeObject == object.id;
            if (!selected) continue;
            Vec2 corners[4]{};
            if (!sceneUiWidgets_.WidgetQuad(object.id, corners)) continue;
            for (int i = 0; i < 4; ++i) {
                drawList.AddLine(corners[i], corners[(i + 1) % 4], thickness, outline);
            }
            if (object.ui->type == SceneUiWidgetType::Text ||
                object.ui->type == SceneUiWidgetType::InputField) {
                const float half = std::max(4.0f, S(4.5f));
                const Color fill{0xF8, 0xFA, 0xFC, 245};
                for (int i : {0, 2}) {
                    const Rect handle{corners[i].x - half, corners[i].y - half, half * 2.0f,
                                      half * 2.0f};
                    drawList.AddRect(handle, fill);
                    drawList.AddRoundedRectOutline(handle, S(1.5f),
                                                   std::max(1.0f, S(1.2f)), outline);
                }
            }
        }
    }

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
    DrawSceneKnifeHud(drawList, panel);
    DrawSceneMeshDeleteMenu(drawList, panel);
    DrawSceneMeshSeparateMenu(drawList, panel);
    DrawScenePrimitivePanel(drawList, panel);
    drawList.ResetScissor();
}
