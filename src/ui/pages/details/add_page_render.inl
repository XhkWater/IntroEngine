// Type cards, update loop, and add-page drawing.
Rect AddPage::TypeCardRect(int index) const {
    if (index < 0 || index >= kTypeCount) {
        return {};
    }
    return layout_.typeCards[index];
}

CursorType AddPage::Update(const UiInput& input) {
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    time_ = input.time;
    ComputeLayout();
    ClampScroll();
    if (inlineEdit_.kind != InlineEditKind::None) {
        UpdateInlineEditInput(input);
        ComputeLayout();
        ClampScroll();
        UpdateCursor();
        return cursor_;
    }
    if (menu_.open) {
        UpdateContextMenuInput(input);
        ComputeLayout();
        UpdateCursor();
        return cursor_;
    }
    HandleInput(input);
    ComputeLayout();
    ClampScroll();
    UpdateCursor();
    return cursor_;
}

void AddPage::Draw(DrawList& drawList) {
    ComputeLayout();
    drawList.AddRect({0.0f, 0.0f, width_, height_}, theme_.contentBg);
    drawList.AddRect(layout_.sidebar, theme_.navBg);
    const float line = std::max(1.0f, S(1.0f));
    drawList.AddRect({layout_.sidebar.right() - line, 0.0f, line, height_}, theme_.divider);

    const int sidebarTitlePx = Px(15.0f);
    drawList.AddText(fonts_, layout_.sidebarTitle.x,
                     BaselineInRect(layout_.sidebarTitle, kFaceBold, sidebarTitlePx), "类型",
                     kFaceBold, sidebarTitlePx, theme_.text);

    for (int i = 0; i < kTypeCount; ++i) {
        const Rect& card = layout_.typeCards[i];
        if (card.w <= 0.0f || card.h <= 0.0f) {
            continue;
        }
        const bool selected = selectedType_ == i;
        const bool hovered = card.contains(mouseX_, mouseY_) && !menu_.open;
        Color background = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        float borderThickness = S(1.0f);
        if (selected) {
            background = Mix(theme_.fieldBg, theme_.accent, 0.14f);
            border = theme_.accent;
            borderThickness = S(2.0f);
        } else if (hovered) {
            background = theme_.menuHover;
            border = Mix(theme_.fieldBorder, theme_.text, 0.22f);
        }
        drawList.AddRoundedRect(card, S(14.0f), background);
        drawList.AddRoundedRectOutline(card, S(14.0f), borderThickness, border);

        const float tileSize = S(72.0f);
        const Rect tile{card.x + (card.w - tileSize) * 0.5f, card.y + S(26.0f), tileSize,
                        tileSize};
        drawList.AddRoundedRect(
            tile, S(16.0f),
            Mix(theme_.fieldBg, theme_.accent, selected ? 0.22f : 0.07f));
        if (selected) {
            drawList.AddRoundedRectOutline(tile, S(16.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 150));
        }
        const float iconInset = S(18.0f);
        const Rect iconBox = tile.inset(iconInset);
        const Color iconColor = selected ? theme_.accent : theme_.textDim;
        if (i == 0) {
            icons::Cube(drawList, iconBox, iconColor);
        } else if (i == 1) {
            icons::Code(drawList, iconBox, iconColor);
        } else {
            // Material blueprint: the same three-port node glyph as the
            // material panel's title bar.
            const Vec2 a{iconBox.x + iconBox.w * 0.20f, iconBox.y + iconBox.h * 0.30f};
            const Vec2 b{iconBox.x + iconBox.w * 0.78f, iconBox.y + iconBox.h * 0.22f};
            const Vec2 c{iconBox.x + iconBox.w * 0.48f, iconBox.y + iconBox.h * 0.80f};
            const float glyphLine = std::max(1.5f, S(1.8f));
            const float glyphNode = std::max(2.2f, S(3.0f));
            drawList.AddLine(a, b, glyphLine, iconColor);
            drawList.AddLine(a, c, glyphLine, iconColor);
            drawList.AddCircle(a, glyphNode, iconColor, 14);
            drawList.AddCircle(b, glyphNode, iconColor, 14);
            drawList.AddCircle(c, glyphNode, iconColor, 14);
        }

        const int labelPx = Px(15.0f);
        const int labelFace = selected ? kFaceBold : kFaceRegular;
        const std::string label = TypeLabel(i);
        const float labelWidth = fonts_.Measure(label, labelFace, labelPx);
        const Rect labelRect{card.x, tile.bottom() + S(14.0f), card.w, S(22.0f)};
        drawList.AddText(fonts_, card.center().x - labelWidth * 0.5f,
                         BaselineInRect(labelRect, labelFace, labelPx), label, labelFace,
                         labelPx, selected ? theme_.text : theme_.textDim);
    }

    const int headingPx = Px(15.0f);
    drawList.AddText(fonts_, layout_.locationLabel.x,
                     BaselineInRect(layout_.locationLabel, kFaceBold, headingPx), "位置",
                     kFaceBold, headingPx, theme_.text);
    if (!pathError_.empty()) {
        const int errorPx = Px(12.0f);
        const float errorWidth = fonts_.Measure(pathError_, kFaceRegular, errorPx);
        drawList.AddText(fonts_, layout_.locationLabel.right() - errorWidth,
                         BaselineInRect(layout_.locationLabel, kFaceRegular, errorPx),
                         pathError_, kFaceRegular, errorPx, theme_.danger);
    }

    drawList.AddRoundedRect(layout_.pathBar, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(
        layout_.pathBar, S(8.0f),
        pathFocused_ ? std::max(1.5f, S(1.5f)) : std::max(1.0f, S(1.0f)),
        !pathError_.empty() ? theme_.danger
                            : (pathFocused_ ? theme_.fieldBorderFocus : theme_.fieldBorder));
    {
        const Rect inner{layout_.pathBar.x + S(2.0f), layout_.pathBar.y + S(2.0f),
                         std::max(0.0f, layout_.pathBar.w - S(4.0f)),
                         std::max(0.0f, layout_.pathBar.h - S(4.0f))};
        drawList.SetScissor(inner);
        const int pathPx = Px(13.0f);
        const float padX = S(10.0f);
        const float textX = layout_.pathBar.x + padX - pathScrollX_;
        const float baseline = BaselineInRect(layout_.pathBar, kFaceRegular, pathPx);
        if (pathEdit_.text.empty()) {
            const std::string placeholder = rootValid_ ? "输入文件夹路径" : "项目目录不存在";
            drawList.AddText(fonts_, layout_.pathBar.x + padX, baseline, placeholder,
                             kFaceRegular, pathPx, theme_.textFaint);
        } else {
            if (pathFocused_ && pathEdit_.HasSelection()) {
                const float startX =
                    textX + fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.SelectionStart(),
                                                 kFaceRegular, pathPx);
                const float endX =
                    textX + fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.SelectionEnd(),
                                                 kFaceRegular, pathPx);
                if (endX > startX) {
                    drawList.AddRect({startX, layout_.pathBar.y + S(7.0f), endX - startX,
                                      layout_.pathBar.h - S(14.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            RawTextScope rawText;
            drawList.AddText(fonts_, textX, baseline, pathEdit_.text, kFaceRegular, pathPx,
                             rootValid_ ? theme_.text : theme_.textFaint);
        }
        if (pathFocused_) {
            const double blink = time_ - pathEdit_.blinkStart;
            const bool visible = blink < 0.0 || std::fmod(blink, 1.0) < 0.6;
            if (visible) {
                const float caretX =
                    textX + fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.caret,
                                                 kFaceRegular, pathPx);
                drawList.AddRect({caretX, layout_.pathBar.y + S(7.0f),
                                  std::max(1.0f, S(1.5f)), layout_.pathBar.h - S(14.0f)},
                                 theme_.accent);
            }
        }
        drawList.ResetScissor();
    }

    drawList.AddRoundedRect(layout_.explorer, S(10.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(layout_.explorer, S(10.0f), std::max(1.0f, S(1.0f)),
                                   theme_.fieldBorder);
    const Rect explorerInner{layout_.explorer.x + S(2.0f), layout_.explorer.y + S(2.0f),
                             std::max(0.0f, layout_.explorer.w - S(4.0f)),
                             std::max(0.0f, layout_.explorer.h - S(4.0f))};
    drawList.SetScissor(explorerInner);
    const int inlineRow = InlineEditRowIndex();
    if (rows_.empty()) {
        const int emptyPx = Px(13.0f);
        const std::string emptyText = rootValid_ ? "没有可用的文件夹" : "项目目录不存在";
        const float emptyWidth = fonts_.Measure(emptyText, kFaceRegular, emptyPx);
        drawList.AddText(fonts_, layout_.explorer.center().x - emptyWidth * 0.5f,
                         BaselineInRect(layout_.explorer, kFaceRegular, emptyPx), emptyText,
                         kFaceRegular, emptyPx, theme_.textFaint);
    } else {
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const FolderRow& info = rows_[i];
            const Rect row = FolderRowRect(i);
            if (row.bottom() < layout_.explorer.y || row.y > layout_.explorer.bottom()) {
                continue;
            }
            const bool selected = FolderRowSelected(i);
            const bool hovered = !menu_.open && !info.pendingCreate &&
                                 layout_.explorer.contains(mouseX_, mouseY_) &&
                                 row.contains(mouseX_, mouseY_);
            if (selected) {
                drawList.AddRoundedRect(row, S(7.0f), theme_.navSelectedBg);
                drawList.AddRect({row.x, row.y + S(5.0f), S(2.0f), row.h - S(10.0f)},
                                 theme_.accent);
            } else if (hovered) {
                drawList.AddRoundedRect(row, S(7.0f), theme_.menuHover);
            }
            const float indent =
                row.x + S(6.0f) + static_cast<float>(info.depth) * S(16.0f);
            if (info.isDirectory && !info.pendingCreate) {
                const Rect chevron = FolderRowChevronRect(i);
                icons::Chevron(drawList, chevron.inset(S(3.0f)), info.expanded,
                               selected ? theme_.accent : theme_.textDim);
            }
            const float iconSize = S(16.0f);
            const float iconX = info.pendingCreate ? indent + S(2.0f) : indent + S(20.0f);
            const Rect iconBox{iconX, row.y + (row.h - iconSize) * 0.5f, iconSize, iconSize};
            if (info.isDirectory) {
                icons::Folder(drawList, iconBox,
                              selected ? theme_.navSelectedIcon : theme_.textDim);
            } else {
                icons::File(drawList, iconBox,
                            selected ? theme_.navSelectedIcon : theme_.textDim);
            }
            if (i == inlineRow) {
                const Rect field = InlineEditFieldRect(i);
                const bool hasError = !inlineEdit_.error.empty();
                drawList.AddRoundedRect(field, S(6.0f), theme_.fieldBg);
                drawList.AddRoundedRectOutline(
                    field, S(6.0f), std::max(1.0f, S(1.0f)),
                    hasError ? theme_.danger : theme_.fieldBorderFocus);
                const Rect inner{field.x + S(2.0f), field.y + S(1.0f),
                                 std::max(0.0f, field.w - S(4.0f)),
                                 std::max(0.0f, field.h - S(2.0f))};
                drawList.SetScissor(inner);
                const int editPx = Px(14.0f);
                const float padX = S(4.0f);
                const float textX = field.x + padX;
                const float baseline = BaselineInRect(field, kFaceRegular, editPx);
                if (inlineEdit_.HasSelection()) {
                    const float startX =
                        textX + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionStart(),
                                                     kFaceRegular, editPx);
                    const float endX =
                        textX + fonts_.MeasurePrefix(inlineEdit_.text,
                                                     inlineEdit_.SelectionEnd(),
                                                     kFaceRegular, editPx);
                    if (endX > startX) {
                        drawList.AddRect({startX, field.y + S(4.0f), endX - startX,
                                          field.h - S(8.0f)},
                                         WithAlpha(theme_.accent, 70));
                    }
                }
                {
                    RawTextScope rawText;
                    drawList.AddText(fonts_, textX, baseline, inlineEdit_.text, kFaceRegular,
                                     editPx, theme_.text);
                }
                const double blink = time_ - inlineEdit_.blinkStart;
                if (blink < 0.0 || std::fmod(blink, 1.0) < 0.6) {
                    const float caretX =
                        textX + fonts_.MeasurePrefix(inlineEdit_.text, inlineEdit_.caret,
                                                     kFaceRegular, editPx);
                    drawList.AddRect({caretX, field.y + S(4.0f), std::max(1.0f, S(1.5f)),
                                      field.h - S(8.0f)},
                                     theme_.accent);
                }
                drawList.ResetScissor();
            } else if (!info.pendingCreate) {
                const int rowPx = Px(13.0f);
                const float textX = iconBox.right() + S(7.0f);
                const float maxTextWidth = std::max(0.0f, row.right() - S(6.0f) - textX);
                drawList.AddTextEllipsized(
                    fonts_, textX, BaselineInRect(row, kFaceRegular, rowPx), info.name,
                    kFaceRegular, rowPx, selected ? theme_.navSelectedText : theme_.text,
                    maxTextWidth);
            }
        }
    }
    drawList.ResetScissor();

    const float maxScroll = MaxScroll();
    if (maxScroll > 0.0f) {
        const float pad = S(6.0f);
        const float visible = std::max(0.0f, layout_.explorer.h - pad * 2.0f);
        const float content = S(kFolderRowHeight) * static_cast<float>(rows_.size());
        const float thumbHeight =
            std::max(S(24.0f), visible * std::min(1.0f, visible / std::max(1.0f, content)));
        const float travel = std::max(0.0f, visible - thumbHeight);
        const float thumbY = layout_.explorer.y + pad + (scroll_ / maxScroll) * travel;
        const Rect thumb{layout_.explorer.right() - S(11.0f), thumbY, S(4.0f), thumbHeight};
        drawList.AddRoundedRect(thumb, S(2.0f), theme_.scrollThumb);
    }

    const int fieldLabelPx = Px(13.0f);
    drawList.AddText(fonts_, layout_.nameLabel.x,
                     BaselineInRect(layout_.nameLabel, kFaceRegular, fieldLabelPx), "名称",
                     kFaceRegular, fieldLabelPx, theme_.textDim);
    if (!nameError_.empty()) {
        const int errorPx = Px(12.0f);
        const float errorWidth = fonts_.Measure(nameError_, kFaceRegular, errorPx);
        drawList.AddText(fonts_, layout_.nameLabel.right() - errorWidth,
                         BaselineInRect(layout_.nameLabel, kFaceRegular, errorPx),
                         nameError_, kFaceRegular, errorPx, theme_.danger);
    }

    const Rect& field = layout_.nameField;
    drawList.AddRoundedRect(field, S(8.0f), theme_.fieldBg);
    drawList.AddRoundedRectOutline(
        field, S(8.0f),
        nameFocused_ ? std::max(1.5f, S(1.5f)) : std::max(1.0f, S(1.0f)),
        nameFocused_ ? theme_.fieldBorderFocus : theme_.fieldBorder);

    const Rect fieldInner{field.x + S(2.0f), field.y + S(2.0f),
                          std::max(0.0f, field.w - S(4.0f)),
                          std::max(0.0f, field.h - S(4.0f))};
    drawList.SetScissor(fieldInner);
    {
        const int namePx = Px(14.0f);
        const float padX = S(10.0f);
        const float textX = field.x + padX - nameScrollX_;
        const float baseline = BaselineInRect(field, kFaceRegular, namePx);
        if (name_.text.empty()) {
            drawList.AddText(fonts_, field.x + padX, baseline, "输入名称", kFaceRegular,
                             namePx, theme_.textFaint);
        } else {
            if (name_.HasSelection()) {
                const float startX =
                    textX + fonts_.MeasurePrefix(name_.text, name_.SelectionStart(),
                                                 kFaceRegular, namePx);
                const float endX =
                    textX + fonts_.MeasurePrefix(name_.text, name_.SelectionEnd(),
                                                 kFaceRegular, namePx);
                if (endX > startX) {
                    drawList.AddRect({startX, field.y + S(8.0f), endX - startX,
                                      field.h - S(16.0f)},
                                     WithAlpha(theme_.accent, 70));
                }
            }
            {
                RawTextScope rawText;
                drawList.AddText(fonts_, textX, baseline, name_.text, kFaceRegular, namePx,
                                 theme_.text);
            }
        }
        if (nameFocused_) {
            const double blink = time_ - name_.blinkStart;
            const bool visible = blink < 0.0 || std::fmod(blink, 1.0) < 0.6;
            if (visible) {
                const float caretX =
                    textX + fonts_.MeasurePrefix(name_.text, name_.caret, kFaceRegular,
                                                 namePx);
                drawList.AddRect({caretX, field.y + S(8.0f), std::max(1.0f, S(1.5f)),
                                  field.h - S(16.0f)},
                                 theme_.accent);
            }
        }
    }
    drawList.ResetScissor();

    const int buttonPx = Px(14.0f);
    auto drawButton = [&](const Rect& rect, const std::string& label, bool primary) {
        if (rect.w <= 0.0f || rect.h <= 0.0f) {
            return;
        }
        const bool hovered = rect.contains(mouseX_, mouseY_) && !menu_.open;
        bool pressed = false;
        if (primary) {
            pressed = press_.kind == PressKind::Confirm && hovered;
        } else {
            pressed = press_.kind == PressKind::Cancel && hovered;
        }
        Color background = theme_.fieldBg;
        Color border = theme_.fieldBorder;
        Color textColor = theme_.text;
        if (primary) {
            background = pressed ? theme_.accentPressed
                                 : hovered ? theme_.accentHover : theme_.accent;
            border = background;
            textColor = theme_.accentText;
        } else {
            if (hovered) {
                background = theme_.menuHover;
                border = Mix(theme_.fieldBorder, theme_.text, 0.22f);
            } else if (pressed) {
                background = theme_.fieldBorder;
            }
        }
        drawList.AddRoundedRect(rect, S(8.0f), background);
        drawList.AddRoundedRectOutline(rect, S(8.0f), std::max(1.0f, S(1.0f)), border);
        const float textWidth = fonts_.Measure(label, kFaceRegular, buttonPx);
        drawList.AddText(fonts_, rect.center().x - textWidth * 0.5f,
                         BaselineInRect(rect, kFaceRegular, buttonPx), label, kFaceRegular,
                         buttonPx, textColor);
    };
    drawButton(layout_.cancelButton, "取消", false);
    drawButton(layout_.confirmButton, "确定", true);

    if (menu_.open) {
        const Rect& menu = menu_.rect;
        drawList.AddRoundedRect(menu, S(10.0f), theme_.menuBg);
        drawList.AddRoundedRectOutline(menu, S(10.0f), std::max(1.0f, S(1.0f)),
                                       theme_.menuBorder);
        const int itemPx = Px(13.0f);
        const int shortcutPx = Px(12.0f);
        for (int i = 0; i < kActionCount; ++i) {
            const Rect item = menu_.items[i];
            const bool enabled = menu_.enabled[i];
            const bool hovered = enabled && item.contains(mouseX_, mouseY_);
            const bool pressed = hovered && menu_.pressedItem == i;
            if (hovered) {
                drawList.AddRoundedRect(item, S(7.0f),
                                        pressed ? theme_.fieldBorder : theme_.menuHover);
            }
            const auto action = static_cast<AddExplorerAction>(i);
            const Color textColor = enabled ? theme_.text : theme_.textFaint;
            drawList.AddText(fonts_, item.x + S(12.0f),
                             BaselineInRect(item, kFaceRegular, itemPx),
                             ExplorerActionLabel(action), kFaceRegular, itemPx, textColor);
            const char* shortcut = ExplorerActionShortcut(action);
            if (shortcut && shortcut[0] != '\0') {
                const std::string shortcutText(shortcut);
                const float shortcutWidth =
                    fonts_.Measure(shortcutText, kFaceRegular, shortcutPx);
                drawList.AddText(fonts_, item.right() - S(10.0f) - shortcutWidth,
                                 BaselineInRect(item, kFaceRegular, shortcutPx), shortcutText,
                                 kFaceRegular, shortcutPx,
                                 enabled ? theme_.textDim : theme_.textFaint);
            }
            if (ActionHasSeparatorAfter(i)) {
                const float separatorY = item.bottom() + S(4.5f);
                drawList.AddRect({menu.x + S(8.0f), separatorY, menu.w - S(16.0f),
                                  std::max(1.0f, S(1.0f))},
                                 theme_.divider);
            }
        }
    }
}
