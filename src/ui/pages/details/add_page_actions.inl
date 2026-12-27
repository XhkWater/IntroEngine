// Context actions, clipboard copy/paste, delete flow, and input dispatch.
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
