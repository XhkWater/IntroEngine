bool AddPage::CanPastePathInto(const std::filesystem::path& source,
                               const std::filesystem::path& targetDirectory) const {
    if (source.empty() || targetDirectory.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(source, ec) ||
        !std::filesystem::is_directory(targetDirectory, ec)) {
        return false;
    }
    std::error_code typeEc;
    if (std::filesystem::is_directory(source, typeEc) &&
        PathIsInsideOrEqualIgnoringCase(targetDirectory, source)) {
        return false;
    }
    if (clipboardCut_ && PathIsSame(targetDirectory, source.parent_path())) {
        return false;
    }
    return true;
}

bool AddPage::CanExecuteContextAction(AddExplorerAction action) const {
    const bool canEdit = rootValid_ && !selectedPath_.empty() &&
                         !PathIsSame(selectedPath_, root_);
    switch (action) {
    case AddExplorerAction::NewFile:
    case AddExplorerAction::NewFolder:
        return rootValid_;
    case AddExplorerAction::Copy:
    case AddExplorerAction::Cut:
    case AddExplorerAction::Rename:
    case AddExplorerAction::Delete:
        return canEdit;
    case AddExplorerAction::Paste:
        if (clipboardPaths_.empty() || !rootValid_ || selectedPath_.empty()) {
            return false;
        }
        for (const std::filesystem::path& source : clipboardPaths_) {
            if (CanPastePathInto(source, selectedPath_)) {
                return true;
            }
        }
        return false;
    case AddExplorerAction::Refresh:
        return true;
    case AddExplorerAction::Count:
        break;
    }
    return false;
}

void AddPage::OpenContextMenu(float x, float y) {
    if (!rootValid_) {
        return;
    }
    const int row = RowAt(x, y);
    if (row >= 0 && !rows_[row].pendingCreate) {
        selectedPath_ = RowPath(rows_[row]);
        if (!pathFocused_) {
            pathEdit_.text = RelativeDisplayPath();
            pathEdit_.SetCaret(pathEdit_.text.size());
            UpdatePathScroll();
            pathError_.clear();
        }
    }
    menu_ = MenuState{};
    menu_.open = true;
    menu_.anchorX = x;
    menu_.anchorY = y;
    LayoutContextMenu();
    nameFocused_ = false;
    press_ = PressState{};
}

void AddPage::DismissContextMenu() {
    menu_ = MenuState{};
    press_ = PressState{};
}

void AddPage::LayoutContextMenu() {
    if (!menu_.open) {
        return;
    }
    const float itemHeight = S(32.0f);
    const float padding = S(6.0f);
    const float separator = S(9.0f);
    const float menuWidth = std::min(S(216.0f), std::max(S(150.0f), width_ - S(12.0f)));
    float menuHeight = padding * 2.0f + itemHeight * static_cast<float>(kActionCount);
    for (int i = 0; i < kActionCount; ++i) {
        if (ActionHasSeparatorAfter(i)) {
            menuHeight += separator;
        }
    }
    float x = menu_.anchorX + S(2.0f);
    if (x + menuWidth > width_ - S(6.0f)) {
        x = menu_.anchorX - menuWidth - S(2.0f);
    }
    float y = menu_.anchorY + S(2.0f);
    if (y + menuHeight > height_ - S(6.0f)) {
        y = menu_.anchorY - menuHeight - S(2.0f);
    }
    x = std::clamp(x, S(6.0f), std::max(S(6.0f), width_ - menuWidth - S(6.0f)));
    y = std::clamp(y, S(6.0f), std::max(S(6.0f), height_ - menuHeight - S(6.0f)));
    menu_.rect = {x, y, menuWidth, menuHeight};
    float itemY = y + padding;
    for (int i = 0; i < kActionCount; ++i) {
        menu_.items[i] = {x + padding, itemY, menuWidth - padding * 2.0f, itemHeight};
        menu_.enabled[i] = CanExecuteContextAction(static_cast<AddExplorerAction>(i));
        itemY += itemHeight;
        if (ActionHasSeparatorAfter(i)) {
            itemY += separator;
        }
    }
}

void AddPage::UpdateContextMenuInput(const UiInput& input) {
    LayoutContextMenu();
    if (ContainsKey(input, GLFW_KEY_ESCAPE) || input.mousePressedRight) {
        DismissContextMenu();
        return;
    }
    if (input.mousePressed) {
        menu_.pressedItem = -1;
        menu_.dismissPressed = !menu_.rect.contains(input.mouseX, input.mouseY);
        for (int i = 0; i < kActionCount; ++i) {
            if (menu_.items[i].contains(input.mouseX, input.mouseY)) {
                menu_.pressedItem = i;
                break;
            }
        }
    }
    if (input.mouseReleased) {
        const int pressedItem = menu_.pressedItem;
        const bool dismissPressed = menu_.dismissPressed;
        menu_.pressedItem = -1;
        menu_.dismissPressed = false;
        if (pressedItem >= 0 && pressedItem < kActionCount &&
            menu_.items[pressedItem].contains(input.mouseX, input.mouseY) &&
            menu_.enabled[pressedItem]) {
            const AddExplorerAction action = static_cast<AddExplorerAction>(pressedItem);
            DismissContextMenu();
            ExecuteContextAction(action);
            return;
        }
        if (dismissPressed && !menu_.rect.contains(input.mouseX, input.mouseY)) {
            DismissContextMenu();
        }
    }
}

void AddPage::ExecuteContextAction(AddExplorerAction action) {
    switch (action) {
    case AddExplorerAction::NewFile:
        StartInlineNew(InlineEditKind::NewFile);
        break;
    case AddExplorerAction::NewFolder:
        StartInlineNew(InlineEditKind::NewFolder);
        break;
    case AddExplorerAction::Copy:
        CopyOrCutSelection(false);
        break;
    case AddExplorerAction::Cut:
        CopyOrCutSelection(true);
        break;
    case AddExplorerAction::Paste:
        PasteClipboard();
        break;
    case AddExplorerAction::Rename:
        StartInlineRename();
        break;
    case AddExplorerAction::Delete:
        DeleteSelectedFolder();
        break;
    case AddExplorerAction::Refresh:
        RefreshTree(selectedPath_, true);
        break;
    case AddExplorerAction::Count:
        break;
    }
}

Rect AddPage::ContextMenuItemRect(AddExplorerAction action) const {
    const int index = static_cast<int>(action);
    if (!menu_.open || index < 0 || index >= kActionCount) {
        return {};
    }
    return menu_.items[index];
}

bool AddPage::ContextMenuItemEnabled(AddExplorerAction action) const {
    const int index = static_cast<int>(action);
    if (!menu_.open || index < 0 || index >= kActionCount) {
        return false;
    }
    return menu_.enabled[index];
}

void AddPage::CopyOrCutSelection(bool cut) {
    if (!rootValid_ || selectedPath_.empty() || PathIsSame(selectedPath_, root_)) {
        return;
    }
    clipboardPaths_ = {selectedPath_.lexically_normal()};
    clipboardCut_ = cut;
}

void AddPage::PasteClipboard() {
    if (clipboardPaths_.empty() || !rootValid_ || selectedPath_.empty()) {
        return;
    }
    const std::filesystem::path targetDirectory = selectedPath_;
    std::error_code ec;
    if (!std::filesystem::is_directory(targetDirectory, ec)) {
        return;
    }
    const bool cut = clipboardCut_;
    std::vector<std::filesystem::path> remaining;
    std::vector<std::filesystem::path> destinations;
    for (const std::filesystem::path& source : clipboardPaths_) {
        std::error_code sourceEc;
        if (!std::filesystem::exists(source, sourceEc)) {
            continue;
        }
        if (!CanPastePathInto(source, targetDirectory)) {
            remaining.push_back(source);
            continue;
        }
        const std::filesystem::path destination = UniqueCopyTarget(source, targetDirectory);
        if (destination.empty()) {
            remaining.push_back(source);
            continue;
        }
        std::error_code opEc;
        if (cut) {
            std::filesystem::rename(source, destination, opEc);
            if (opEc) {
                LogWarn("Failed to move '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                remaining.push_back(source);
                continue;
            }
        } else {
            std::filesystem::copy(source, destination,
                                  std::filesystem::copy_options::recursive, opEc);
            if (opEc) {
                LogWarn("Failed to copy '%s' to '%s': %s",
                        platform::PathToUtf8(source).c_str(),
                        platform::PathToUtf8(destination).c_str(), opEc.message().c_str());
                std::error_code cleanupEc;
                std::filesystem::remove_all(destination, cleanupEc);
                remaining.push_back(source);
                continue;
            }
            remaining.push_back(source);
        }
        destinations.push_back(destination);
    }
    clipboardPaths_ = std::move(remaining);
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    if (!destinations.empty()) {
        expanded_.insert(targetDirectory.wstring());
        RefreshTree(destinations.front(), true);
    }
}

void AddPage::DeleteSelectedFolder() {
    if (!rootValid_ || selectedPath_.empty() || PathIsSame(selectedPath_, root_)) {
        return;
    }
    const std::filesystem::path target = selectedPath_.lexically_normal();
    std::filesystem::path parent = target.parent_path();
    if (parent.empty() || !PathIsInsideOrEqualIgnoringCase(parent, root_)) {
        parent = root_;
    }
    const bool moved = recycleBinHandler_ ? recycleBinHandler_(target)
                                           : platform::MoveToRecycleBin(target);
    if (!moved) {
        return;
    }
    for (auto it = clipboardPaths_.begin(); it != clipboardPaths_.end();) {
        if (PathIsInsideOrEqualIgnoringCase(*it, target)) {
            it = clipboardPaths_.erase(it);
        } else {
            ++it;
        }
    }
    if (clipboardPaths_.empty()) {
        clipboardCut_ = false;
    }
    std::wstring prefix = target.wstring();
    prefix.push_back(std::filesystem::path::preferred_separator);
    for (auto it = expanded_.begin(); it != expanded_.end();) {
        if (*it == target.wstring() ||
            (it->size() > prefix.size() &&
             _wcsnicmp(it->c_str(), prefix.c_str(), prefix.size()) == 0)) {
            it = expanded_.erase(it);
        } else {
            ++it;
        }
    }
    RefreshTree(parent, true);
}

void AddPage::HandleInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        if (pathFocused_) {
            CancelPathEdit();
            return;
        }
        if (onCancel) {
            onCancel();
        }
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        if (pathFocused_) {
            CommitPathEdit(true);
            return;
        }
        ConfirmAdd();
        return;
    }

    if (nameFocused_) {
        const TextEditLimits limits{0, 120, false};
        bool edited = TextEditHandleKeys(name_, input, limits);
        edited = TextEditHandleChars(name_, input, limits) || edited;
        if (edited) {
            name_.blinkStart = time_;
            nameError_.clear();
            UpdateNameScroll();
        }
    }
    if (pathFocused_) {
        const TextEditLimits limits{0, 512, false};
        bool edited = TextEditHandleKeys(pathEdit_, input, limits);
        edited = TextEditHandleChars(pathEdit_, input, limits) || edited;
        if (edited) {
            pathEdit_.blinkStart = time_;
            pathError_.clear();
            UpdatePathScroll();
        }
    }

    if (input.mousePressedRight) {
        if (pathFocused_ && !layout_.pathBar.contains(input.mouseX, input.mouseY)) {
            CommitPathEdit(false);
        }
        if (layout_.explorer.contains(input.mouseX, input.mouseY)) {
            OpenContextMenu(input.mouseX, input.mouseY);
        }
        return;
    }

    if (!nameFocused_ && !pathFocused_) {
        if (input.ctrl && input.alt && !input.shift) {
            if (ContainsKey(input, GLFW_KEY_N)) {
                StartInlineNew(InlineEditKind::NewFile);
            } else if (ContainsKey(input, GLFW_KEY_M)) {
                StartInlineNew(InlineEditKind::NewFolder);
            }
        } else if (input.ctrl && !input.alt) {
            if (ContainsKey(input, GLFW_KEY_C) && !input.shift) {
                CopyOrCutSelection(false);
            } else if (ContainsKey(input, GLFW_KEY_X) && !input.shift) {
                CopyOrCutSelection(true);
            } else if (ContainsKey(input, GLFW_KEY_V) && !input.shift) {
                PasteClipboard();
            }
        } else if (ContainsKey(input, GLFW_KEY_F2)) {
            StartInlineRename();
        } else if (ContainsKey(input, GLFW_KEY_DELETE)) {
            DeleteSelectedFolder();
        }
    }

    if (std::fabs(input.scrollY) > 0.0001f &&
        layout_.explorer.contains(input.mouseX, input.mouseY) && MaxScroll() > 0.0f) {
        scroll_ -= input.scrollY * S(48.0f);
        ClampScroll();
    }

    if (input.mousePressed) {
        press_ = PressState{};
        int pressedCard = -1;
        for (int i = 0; i < kTypeCount; ++i) {
            if (layout_.typeCards[i].contains(input.mouseX, input.mouseY)) {
                pressedCard = i;
                break;
            }
        }
        if (pathFocused_ && !layout_.pathBar.contains(input.mouseX, input.mouseY)) {
            CommitPathEdit(false);
        }
        if (layout_.confirmButton.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Confirm;
        } else if (layout_.cancelButton.contains(input.mouseX, input.mouseY)) {
            press_.kind = PressKind::Cancel;
        } else if (pressedCard >= 0) {
            press_.kind = PressKind::TypeCard;
            press_.index = pressedCard;
        } else if (layout_.pathBar.contains(input.mouseX, input.mouseY)) {
            nameFocused_ = false;
            if (!pathFocused_) {
                pathFocused_ = true;
                pathEdit_.SelectAll();
            } else {
                pathEdit_.SetCaret(CaretFromMouse(input.mouseX, pathEdit_, layout_.pathBar,
                                                  pathScrollX_, Px(13.0f)));
            }
            pathEdit_.blinkStart = time_;
            UpdatePathScroll();
        } else if (layout_.nameField.contains(input.mouseX, input.mouseY)) {
            pathFocused_ = false;
            nameFocused_ = true;
            name_.SetCaret(CaretFromMouse(input.mouseX, name_, layout_.nameField, nameScrollX_,
                                          Px(14.0f)));
            name_.blinkStart = time_;
            UpdateNameScroll();
        } else {
            const int row = RowAt(input.mouseX, input.mouseY);
            if (row >= 0 && !rows_[row].pendingCreate) {
                nameFocused_ = false;
                if (FolderRowChevronRect(row).contains(input.mouseX, input.mouseY)) {
                    press_.kind = PressKind::Chevron;
                } else {
                    press_.kind = PressKind::Row;
                }
                press_.index = row;
                press_.rowKey = rows_[row].key;
            } else {
                nameFocused_ = false;
            }
        }
    }

    if (input.mouseReleased) {
        const PressState pressed = press_;
        press_ = PressState{};
        CompletePress(pressed, input);
    }
}

void AddPage::CompletePress(const PressState& pressed, const UiInput& input) {
    if (pressed.kind == PressKind::None || pressed.kind == PressKind::PathField) {
        return;
    }
    if (pressed.kind == PressKind::Confirm) {
        if (layout_.confirmButton.contains(input.mouseX, input.mouseY)) {
            ConfirmAdd();
        }
        return;
    }
    if (pressed.kind == PressKind::Cancel) {
        if (layout_.cancelButton.contains(input.mouseX, input.mouseY) && onCancel) {
            onCancel();
        }
        return;
    }
    if (pressed.kind == PressKind::TypeCard) {
        if (pressed.index >= 0 && pressed.index < kTypeCount &&
            layout_.typeCards[pressed.index].contains(input.mouseX, input.mouseY)) {
            SelectType(pressed.index);
        }
        return;
    }
    const int row = FindRow(pressed.rowKey);
    if (row < 0 || rows_[row].pendingCreate) {
        return;
    }
    if (pressed.kind == PressKind::Chevron) {
        if (layout_.explorer.contains(input.mouseX, input.mouseY) &&
            FolderRowChevronRect(row).contains(input.mouseX, input.mouseY)) {
            ToggleRow(row);
        }
        return;
    }
    if (pressed.kind == PressKind::Row) {
        if (!layout_.explorer.contains(input.mouseX, input.mouseY) ||
            !FolderRowRect(row).contains(input.mouseX, input.mouseY)) {
            return;
        }
        SelectRow(row);
        const bool doubleClick = lastClickKey_ == pressed.rowKey && time_ >= lastClickTime_ &&
                                 time_ - lastClickTime_ <= 0.45;
        lastClickKey_ = pressed.rowKey;
        lastClickTime_ = time_;
        if (doubleClick) {
            ToggleRow(row);
        }
    }
}

void AddPage::UpdateCursor() {
    cursor_ = CursorType::Arrow;
    if (menu_.open) {
        for (int i = 0; i < kActionCount; ++i) {
            if (menu_.enabled[i] && menu_.items[i].contains(mouseX_, mouseY_)) {
                cursor_ = CursorType::Hand;
                return;
            }
        }
        return;
    }
    if (inlineEdit_.kind != InlineEditKind::None) {
        const Rect field = InlineEditRect();
        if (field.w > 0.0f && field.h > 0.0f && field.contains(mouseX_, mouseY_)) {
            cursor_ = CursorType::IBeam;
        }
        return;
    }
    if ((layout_.nameField.contains(mouseX_, mouseY_) && !name_.text.empty()) ||
        layout_.pathBar.contains(mouseX_, mouseY_)) {
        cursor_ = CursorType::IBeam;
        return;
    }
    bool overTypeCard = false;
    for (const Rect& card : layout_.typeCards) {
        overTypeCard = overTypeCard || card.contains(mouseX_, mouseY_);
    }
    if (layout_.confirmButton.contains(mouseX_, mouseY_) ||
        layout_.cancelButton.contains(mouseX_, mouseY_) || overTypeCard) {
        cursor_ = CursorType::Hand;
        return;
    }
    const int row = RowAt(mouseX_, mouseY_);
    if (row >= 0 && !rows_[row].pendingCreate) {
        cursor_ = CursorType::Hand;
    }
}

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
                drawList.AddText(fonts_, textX, baseline, inlineEdit_.text, kFaceRegular,
                                 editPx, theme_.text);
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
            drawList.AddText(fonts_, textX, baseline, name_.text, kFaceRegular, namePx,
                             theme_.text);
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
