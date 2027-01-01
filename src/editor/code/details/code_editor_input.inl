// Editor layout geometry, hit testing, keyboard shortcuts, and mouse/input handling.
void CodeEditor::Layout(const Rect& body) {
    body_ = body;
    tabRects_.assign(tabs_.size(), {});
    tabCloseRects_.assign(tabs_.size(), {});
    RefreshTabTitles();
    if (body.w <= 0.0f || body.h <= 0.0f) {
        tabBar_ = {};
        editorArea_ = {};
        gutter_ = {};
        textArea_ = {};
        statusBar_ = {};
        findBar_ = {};
        return;
    }
    const float tabHeight = std::min(S(kTabBarHeight), std::max(0.0f, body.h * 0.45f));
    tabBar_ = {body.x, body.y, body.w, tabHeight};
    const float statusHeight =
        body.h > S(84.0f) ? std::min(S(kStatusBarHeight), body.h * 0.18f) : 0.0f;
    statusBar_ = {body.x, body.bottom() - statusHeight, body.w, statusHeight};
    editorArea_ = {body.x, tabBar_.bottom(), body.w,
                   std::max(0.0f, statusBar_.y - tabBar_.bottom())};

    EnsureDerived();
    int digits = 1;
    if (const Tab* tab = Active()) {
        digits = static_cast<int>(std::to_string(std::max(1, LineCount(*tab))).size());
    } else {
        digits = static_cast<int>(std::to_string(std::max(1, static_cast<int>(tabs_.size()))).size());
    }
    const float spaceWidth = fonts_.Measure(" ", kMonoFace, CodePx());
    const float gutterWidth =
        std::min(std::max(S(34.0f), S(14.0f) + spaceWidth * static_cast<float>(digits)),
                 std::max(S(32.0f), editorArea_.w * 0.34f));
    gutter_ = {editorArea_.x, editorArea_.y, std::min(gutterWidth, editorArea_.w), editorArea_.h};
    textArea_ = {gutter_.right(), editorArea_.y,
                 std::max(0.0f, editorArea_.w - gutter_.w), editorArea_.h};

    if (!tabs_.empty()) {
        const int count = static_cast<int>(tabs_.size());
        firstVisibleTab_ = std::clamp(firstVisibleTab_, 0, count - 1);
        std::vector<float> widths(static_cast<size_t>(count), 0.0f);
        for (int i = 0; i < count; ++i) {
            const std::string title = i < static_cast<int>(tabTitles_.size())
                                          ? tabTitles_[static_cast<size_t>(i)]
                                          : tabs_[static_cast<size_t>(i)]->displayName;
            widths[static_cast<size_t>(i)] =
                std::clamp(fonts_.Measure(title, kRegularFace, Px(12.5f)) + S(62.0f),
                           S(112.0f), S(196.0f));
        }
        const float available = std::max(S(40.0f), tabBar_.w - S(8.0f));
        // Keep the active tab visible: move the window left just enough.
        auto totalFrom = [&](int first, int last) {
            float total = 0.0f;
            for (int i = first; i <= last && i < count; ++i) {
                total += widths[static_cast<size_t>(i)];
            }
            return total;
        };
        if (totalFrom(0, count - 1) <= available) {
            firstVisibleTab_ = 0;
        }
        if (active_ >= 0) {
            if (active_ < firstVisibleTab_) {
                firstVisibleTab_ = active_;
            }
            while (firstVisibleTab_ < active_ &&
                   totalFrom(firstVisibleTab_, active_) > available) {
                ++firstVisibleTab_;
            }
        }
        float x = tabBar_.x + S(4.0f);
        const float right = tabBar_.right() - S(4.0f);
        for (int i = firstVisibleTab_; i < count; ++i) {
            const float width = widths[static_cast<size_t>(i)];
            if (x + width > right + 0.5f) {
                if (i == active_ && x + S(52.0f) <= right) {
                    const float clipped = std::max(S(52.0f), right - x);
                    tabRects_[static_cast<size_t>(i)] = {x, tabBar_.y, clipped, tabBar_.h};
                    tabCloseRects_[static_cast<size_t>(i)] = {
                        x + clipped - S(25.0f), tabBar_.y + (tabBar_.h - S(20.0f)) * 0.5f,
                        S(20.0f), S(20.0f)};
                }
                break;
            }
            tabRects_[static_cast<size_t>(i)] = {x, tabBar_.y, width, tabBar_.h};
            tabCloseRects_[static_cast<size_t>(i)] = {
                x + width - S(25.0f), tabBar_.y + (tabBar_.h - S(20.0f)) * 0.5f, S(20.0f),
                S(20.0f)};
            x += width;
        }
    } else {
        firstVisibleTab_ = 0;
    }

    findBar_ = {};
    findField_ = {};
    replaceField_ = {};
    findNext_ = {};
    findPrev_ = {};
    findClose_ = {};
    replaceButton_ = {};
    replaceAll_ = {};
    gotoField_ = {};
    matchCaseRect_ = {};
    wholeWordRect_ = {};
    regexRect_ = {};
    if (findOpen_ || gotoOpen_) {
        float barHeight = S(kFindBarHeight);
        if (findOpen_) {
            barHeight = replaceVisible_ ? S(kReplaceBarHeight) : S(kFindBarHeight);
        } else if (!gotoError_.empty()) {
            barHeight = S(kFindBarHeight) + S(kGotoErrorExtra);
        }
        float barWidth = std::min(S(520.0f), std::max(S(240.0f), editorArea_.w - S(24.0f)));
        barWidth = std::min(barWidth, std::max(0.0f, editorArea_.w - S(8.0f)));
        barHeight = std::min(barHeight, std::max(0.0f, editorArea_.h - S(8.0f)));
        const float barX = std::max(editorArea_.x + S(4.0f),
                                    editorArea_.right() - barWidth - S(10.0f));
        findBar_ = {barX, editorArea_.y + S(8.0f), barWidth, barHeight};
        if (gotoOpen_) {
            const float fieldX = findBar_.x + S(66.0f);
            gotoField_ = {fieldX, findBar_.y + S(7.0f),
                          std::max(0.0f, findBar_.right() - S(10.0f) - fieldX), S(28.0f)};
        } else {
            const float rowY = findBar_.y + S(6.0f);
            const float rowH = S(28.0f);
            float right = findBar_.right() - S(6.0f);
            findClose_ = {right - S(24.0f), rowY, S(24.0f), rowH};
            right = findClose_.x - S(2.0f);
            findPrev_ = {right - S(24.0f), rowY, S(24.0f), rowH};
            right = findPrev_.x;
            findNext_ = {right - S(24.0f), rowY, S(24.0f), rowH};
            right = findNext_.x - S(3.0f);
            regexRect_ = {right - S(26.0f), rowY, S(26.0f), rowH};
            right = regexRect_.x - S(2.0f);
            wholeWordRect_ = {right - S(26.0f), rowY, S(26.0f), rowH};
            right = wholeWordRect_.x - S(2.0f);
            matchCaseRect_ = {right - S(26.0f), rowY, S(26.0f), rowH};
            const float fieldX = findBar_.x + S(8.0f);
            findField_ = {fieldX, rowY, std::max(0.0f, matchCaseRect_.x - S(5.0f) - fieldX),
                          rowH};
            if (replaceVisible_) {
                const float row2Y = rowY + rowH + S(4.0f);
                replaceAll_ = {findBar_.right() - S(8.0f) - S(68.0f), row2Y, S(68.0f), rowH};
                replaceButton_ = {replaceAll_.x - S(6.0f) - S(50.0f), row2Y, S(50.0f), rowH};
                const float replaceX = findBar_.x + S(8.0f);
                replaceField_ = {replaceX, row2Y,
                                 std::max(0.0f, replaceButton_.x - S(6.0f) - replaceX), rowH};
            }
        }
    }
}

void CodeEditor::UpdateCursorAt(float x, float y) {
    cursor_ = CursorType::Arrow;
    if (!body_.contains(x, y)) {
        return;
    }
    if ((findOpen_ || gotoOpen_) && findBar_.contains(x, y)) {
        if (gotoOpen_) {
            cursor_ = gotoField_.contains(x, y) ? CursorType::IBeam : CursorType::Arrow;
        } else if (findField_.contains(x, y) || replaceField_.contains(x, y)) {
            cursor_ = CursorType::IBeam;
        } else if (findNext_.contains(x, y) || findPrev_.contains(x, y) ||
                   findClose_.contains(x, y) || matchCaseRect_.contains(x, y) ||
                   wholeWordRect_.contains(x, y) || regexRect_.contains(x, y) ||
                   replaceButton_.contains(x, y) || replaceAll_.contains(x, y)) {
            cursor_ = CursorType::Hand;
        }
        return;
    }
    if (tabBar_.contains(x, y)) {
        cursor_ = TabIndexAt(x, y) >= 0 ? CursorType::Hand : CursorType::Arrow;
        return;
    }
    if (textArea_.contains(x, y) && Active() != nullptr) {
        const Tab* tab = Active();
        if (tab->unsupported) {
            cursor_ = CursorType::Arrow;
            return;
        }
        const float contentHeight =
            static_cast<float>(LineCount(*tab)) * std::max(1.0f, LineHeightPx());
        if (contentHeight > textArea_.h && x >= textArea_.right() - S(12.0f)) {
            cursor_ = CursorType::Arrow;
            return;
        }
        cursor_ = CursorType::IBeam;
        return;
    }
    cursor_ = CursorType::Arrow;
}

int CodeEditor::TabIndexAt(float x, float y) const {
    for (int i = 0; i < static_cast<int>(tabRects_.size()); ++i) {
        if (tabRects_[static_cast<size_t>(i)].contains(x, y)) {
            return i;
        }
    }
    return -1;
}

int CodeEditor::CloseIndexAt(float x, float y) const {
    for (int i = 0; i < static_cast<int>(tabCloseRects_.size()); ++i) {
        if (tabCloseRects_[static_cast<size_t>(i)].contains(x, y)) {
            return i;
        }
    }
    return -1;
}

Rect CodeEditor::TabRect(int index) const {
    return index >= 0 && index < static_cast<int>(tabRects_.size()) ? tabRects_[static_cast<size_t>(index)]
                                                                    : Rect{};
}

Rect CodeEditor::TabCloseRect(int index) const {
    return index >= 0 && index < static_cast<int>(tabCloseRects_.size())
               ? tabCloseRects_[static_cast<size_t>(index)]
               : Rect{};
}

bool CodeEditor::HandleGotoKey(const UiInput& input) {
    if (input.keys.empty() && input.chars.empty()) {
        return false;
    }
    auto hasKey = [&](int key) {
        return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
    };
    if (hasKey(GLFW_KEY_ESCAPE)) {
        gotoOpen_ = false;
        gotoError_.clear();
        fieldFocus_ = FieldFocus::None;
        Layout(body_);
        return true;
    }
    if (hasKey(GLFW_KEY_ENTER) || hasKey(GLFW_KEY_KP_ENTER)) {
        const std::string trimmed = TrimAscii(gotoInput_.text);
        bool valid = !trimmed.empty();
        int value = 0;
        for (char c : trimmed) {
            if (c < '0' || c > '9') {
                valid = false;
                break;
            }
            value = value * 10 + (c - '0');
            if (value > 100000000) {
                valid = false;
                break;
            }
        }
        if (valid) {
            if (JumpToLine(value)) {
                return true;
            }
        } else {
            gotoError_ = "请输入有效的行号";
        }
        Layout(body_);
        return true;
    }
    TextEditLimits limits;
    limits.tabToSpace = true;
    TextEditHandleKeys(gotoInput_, input, limits);
    if (!input.ctrl && !input.alt) {
        for (uint32_t cp : input.chars) {
            if (cp >= '0' && cp <= '9') {
                TextEditInsertCodepoint(gotoInput_, cp, limits);
            }
        }
    }
    gotoError_.clear();
    Layout(body_);
    return true;
}

bool CodeEditor::HandleFindKey(const UiInput& input) {
    if (input.keys.empty() && input.chars.empty()) {
        return false;
    }
    auto hasKey = [&](int key) {
        return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
    };
    if (hasKey(GLFW_KEY_ESCAPE)) {
        CloseOverlays();
        return true;
    }
    if (hasKey(GLFW_KEY_F3) || MatchesCodeShortcut(input, ShortcutAction::CodeFindNext, true)) {
        FindStep(!input.shift);
        return true;
    }
    if (hasKey(GLFW_KEY_ENTER) || hasKey(GLFW_KEY_KP_ENTER)) {
        if (fieldFocus_ == FieldFocus::Replace && replaceVisible_) {
            (void)ReplaceCurrentMatch(true);
        } else {
            FindStep(!input.shift);
        }
        return true;
    }
    if (hasKey(GLFW_KEY_TAB)) {
        if (replaceVisible_) {
            fieldFocus_ = fieldFocus_ == FieldFocus::Find ? FieldFocus::Replace : FieldFocus::Find;
            if (fieldFocus_ == FieldFocus::Find) {
                findInput_.SelectAll();
            } else {
                replaceInput_.SelectAll();
            }
        }
        return true;
    }
    if (MatchesCodeShortcut(input, ShortcutAction::CodeReplace)) {
        replaceVisible_ = true;
        fieldFocus_ = FieldFocus::Find;
        findInput_.SelectAll();
        Layout(body_);
        return true;
    }
    if (MatchesCodeShortcut(input, ShortcutAction::CodeFind)) {
        replaceVisible_ = false;
        fieldFocus_ = FieldFocus::Find;
        findInput_.SelectAll();
        Layout(body_);
        return true;
    }

    TextEditState* field = fieldFocus_ == FieldFocus::Replace ? &replaceInput_ : &findInput_;
    TextEditLimits limits;
    limits.tabToSpace = true;
    bool changed = TextEditHandleKeys(*field, input, limits);
    if (!input.ctrl && !input.alt) {
        changed = TextEditHandleChars(*field, input, limits) || changed;
    }
    if (changed) {
        Tab* tab = Active();
        matchesDirty_ = true;
        currentMatch_ = -1;
        EnsureMatches();
        if (tab && !matches_.empty()) {
            int next = 0;
            for (int i = 0; i < static_cast<int>(matches_.size()); ++i) {
                if (matches_[static_cast<size_t>(i)].start >= tab->caret) {
                    next = i;
                    break;
                }
            }
            JumpToMatch(next);
        }
    }
    return true;
}

// Ctrl+Tab / Ctrl+Shift+Tab cycle through the open tabs (wrapping around),
// Ctrl+W asks to close the active one. These win over the find / goto fields
// so switching or closing a tab works no matter where the keyboard focus is.
bool CodeEditor::MatchesCodeShortcut(const UiInput& input, ShortcutAction action,
                                     bool allowExtraShift, bool allowExtraCtrl) const {
    static const ShortcutManager fallback;
    const ShortcutManager& manager = shortcuts_ ? *shortcuts_ : fallback;
    const KeyBinding binding = manager.Binding(action);
    if (!binding.Valid()) {
        return false;
    }
    if (std::find(input.keys.begin(), input.keys.end(), binding.key) == input.keys.end()) {
        return false;
    }
    if (input.alt != binding.alt) {
        return false;
    }
    if (input.ctrl != binding.ctrl && !(allowExtraCtrl && input.ctrl && !binding.ctrl)) {
        return false;
    }
    if (input.shift != binding.shift && !(allowExtraShift && input.shift && !binding.shift)) {
        return false;
    }
    return true;
}

bool CodeEditor::HandleTabShortcuts(const UiInput& input) {
    if (input.keys.empty()) {
        return false;
    }
    const bool nextRequested = MatchesCodeShortcut(input, ShortcutAction::CodeNextTab);
    const bool prevRequested = MatchesCodeShortcut(input, ShortcutAction::CodePrevTab);
    if (nextRequested || prevRequested) {
        if (tabs_.size() > 1) {
            const int count = static_cast<int>(tabs_.size());
            const int next = prevRequested ? (active_ - 1 + count) % count
                                           : (active_ + 1) % count;
            SetActiveTab(next);
        }
        return true;
    }
    if (MatchesCodeShortcut(input, ShortcutAction::CodeCloseTab)) {
        if (active_ >= 0) {
            (void)RequestCloseTab(active_);
        }
        return true;
    }
    return false;
}

bool CodeEditor::HandleEditorKeys(const UiInput& input) {
    if (input.keys.empty() && input.chars.empty()) {
        return false;
    }
    Tab* tab = Active();
    auto hasKey = [&](int key) {
        return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
    };
    if (!tab || tab->unsupported) {
        if (hasKey(GLFW_KEY_ESCAPE)) {
            CloseOverlays();
            return true;
        }
        return false;
    }
    bool handled = false;
    for (int key : input.keys) {
        switch (key) {
        case GLFW_KEY_LEFT_SHIFT:
        case GLFW_KEY_RIGHT_SHIFT:
        case GLFW_KEY_LEFT_CONTROL:
        case GLFW_KEY_RIGHT_CONTROL:
        case GLFW_KEY_LEFT_ALT:
        case GLFW_KEY_RIGHT_ALT:
        case GLFW_KEY_LEFT_SUPER:
        case GLFW_KEY_RIGHT_SUPER:
            continue;
        default:
            break;
        }
        handled = true;
        // Configurable code editor commands (个性设置 → 快捷键) are checked
        // before the hardcoded text-editing chords so rebinding them works.
        if (MatchesCodeShortcut(input, ShortcutAction::Save) && !input.shift) {
            std::string saveError;
            if (!SaveActive(&saveError)) {
                error_ = saveError.empty() ? "保存失败" : saveError;
            }
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::Undo)) {
            UndoForPreview();
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::Redo)) {
            RedoForPreview();
            continue;
        }
        if (input.ctrl && input.shift && key == GLFW_KEY_Z) {
            RedoForPreview();
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::CodeFind)) {
            ShowFind(false);
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::CodeReplace)) {
            ShowFind(true);
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::CodeGotoLine)) {
            RequestGotoForPreview();
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::CodeToggleComment)) {
            ToggleLineComment(*tab);
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::CodeCompletion)) {
            RefreshCompletion(true);
            continue;
        }
        if (MatchesCodeShortcut(input, ShortcutAction::CodeFindNext, true)) {
            FindStep(!input.shift);
            continue;
        }
        if (input.ctrl) {
            switch (key) {
            case GLFW_KEY_S:
                if (input.shift) {
                    SaveAll();
                }
                break;
            case GLFW_KEY_A:
                tab->anchor = 0;
                tab->caret = tab->text.size();
                tab->desiredColumn = -1;
                tab->blinkStart = time_;
                break;
            case GLFW_KEY_C:
                if (tab->caret != tab->anchor) {
                    (void)platform::SetClipboardUtf8(ActiveSelectedText());
                } else {
                    const size_t line = LineIndexForOffset(*tab, tab->caret);
                    const size_t start = LineStart(*tab, static_cast<int>(line));
                    size_t end = LineEnd(*tab, static_cast<int>(line));
                    if (end < tab->text.size() && tab->text[end] == '\n') {
                        ++end;
                    }
                    (void)platform::SetClipboardUtf8(tab->text.substr(start, end - start));
                }
                break;
            case GLFW_KEY_X: {
                const size_t start = std::min(tab->caret, tab->anchor);
                const size_t end = std::max(tab->caret, tab->anchor);
                if (start != end) {
                    (void)platform::SetClipboardUtf8(tab->text.substr(start, end - start));
                    ReplaceRange(*tab, start, end, "");
                } else {
                    const size_t line = LineIndexForOffset(*tab, tab->caret);
                    const size_t lineStart = LineStart(*tab, static_cast<int>(line));
                    size_t lineEnd = LineEnd(*tab, static_cast<int>(line));
                    if (lineEnd < tab->text.size() && tab->text[lineEnd] == '\n') {
                        ++lineEnd;
                    }
                    (void)platform::SetClipboardUtf8(tab->text.substr(lineStart, lineEnd - lineStart));
                    ReplaceRange(*tab, lineStart, lineEnd, "");
                }
                break;
            }
            case GLFW_KEY_V: {
                const std::string clip = platform::GetClipboardUtf8();
                if (!clip.empty()) {
                    InsertText(*tab, clip);
                }
                break;
            }
            case GLFW_KEY_HOME:
                MoveHome(*tab, input.shift, true);
                break;
            case GLFW_KEY_END:
                MoveEnd(*tab, input.shift, true);
                break;
            case GLFW_KEY_LEFT:
                MoveLeft(*tab, input.shift, true);
                break;
            case GLFW_KEY_RIGHT:
                MoveRight(*tab, input.shift, true);
                break;
            case GLFW_KEY_UP:
                ScrollByLines(*tab, -1.0f);
                break;
            case GLFW_KEY_DOWN:
                ScrollByLines(*tab, 1.0f);
                break;
            default:
                break;
            }
            continue;
        }
        if (input.alt) {
            if (key == GLFW_KEY_UP) {
                ShiftLines(*tab, -1, input.shift);
            } else if (key == GLFW_KEY_DOWN) {
                ShiftLines(*tab, 1, input.shift);
            }
            continue;
        }
        switch (key) {
        case GLFW_KEY_ESCAPE:
            CloseOverlays();
            break;
        case GLFW_KEY_LEFT:
            MoveLeft(*tab, input.shift, false);
            break;
        case GLFW_KEY_RIGHT:
            MoveRight(*tab, input.shift, false);
            break;
        case GLFW_KEY_UP:
            MoveVertical(*tab, -1, input.shift);
            break;
        case GLFW_KEY_DOWN:
            MoveVertical(*tab, 1, input.shift);
            break;
        case GLFW_KEY_PAGE_UP: {
            const int rows = std::max(1, static_cast<int>(textArea_.h / LineHeightPx()) - 1);
            MoveVertical(*tab, -rows, input.shift);
            break;
        }
        case GLFW_KEY_PAGE_DOWN: {
            const int rows = std::max(1, static_cast<int>(textArea_.h / LineHeightPx()) - 1);
            MoveVertical(*tab, rows, input.shift);
            break;
        }
        case GLFW_KEY_HOME:
            MoveHome(*tab, input.shift, false);
            break;
        case GLFW_KEY_END:
            MoveEnd(*tab, input.shift, false);
            break;
        case GLFW_KEY_TAB:
            IndentSelection(*tab, !input.shift);
            break;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER:
            InsertNewline(*tab);
            break;
        case GLFW_KEY_BACKSPACE:
            Backspace(*tab);
            break;
        case GLFW_KEY_DELETE:
            DeleteForward(*tab);
            break;
        default:
            break;
        }
    }
    if (!input.ctrl && !input.alt) {
        for (uint32_t codepoint : input.chars) {
            if (codepoint < 0x20 || codepoint == 0x7F) {
                continue;
            }
            handled = true;
            // Typing a closing character directly before its pair skips over it.
            const char closingChar = static_cast<char>(codepoint < 128 ? codepoint : 0);
            if (closingChar != '\0' && tab->caret == tab->anchor && tab->caret < tab->text.size() &&
                tab->text[tab->caret] == closingChar &&
                (closingChar == ')' || closingChar == ']' || closingChar == '}' ||
                 closingChar == '"' || closingChar == '\'' || closingChar == '`') &&
                (std::find(input.chars.begin(), input.chars.end(), codepoint) != input.chars.end())) {
                // Only skip when the opener is immediately before the caret.
                const char opener = closingChar == ')' ? '(' : closingChar == ']' ? '[' :
                                    closingChar == '}' ? '{' : closingChar;
                if (tab->caret > 0 && tab->text[tab->caret - 1] == opener &&
                    tab->anchor == tab->caret) {
                    ++tab->caret;
                    tab->anchor = tab->caret;
                    tab->blinkStart = time_;
                    continue;
                }
            }
            if (AutoPair(*tab, codepoint)) {
                continue;
            }
            InsertText(*tab, Utf8Encode(codepoint));
        }
    }
    if (handled) {
        EnsureMatches();
        ClampScroll();
        EnsureCaretVisible();
    }
    return handled;
}

void CodeEditor::SelectWordAt(Tab& tab, size_t offset) {
    offset = std::min(offset, tab.text.size());
    auto isWord = [&](char c) { return IsWordChar(static_cast<unsigned char>(c)); };
    if (offset == tab.text.size() || !isWord(tab.text[offset])) {
        if (offset > 0 && isWord(tab.text[offset - 1])) {
            --offset;
        } else {
            tab.caret = offset;
            tab.anchor = offset;
            return;
        }
    }
    size_t start = offset;
    size_t end = Utf8NextIndex(tab.text, offset);
    while (start > 0 && isWord(tab.text[Utf8PrevIndex(tab.text, start)])) {
        start = Utf8PrevIndex(tab.text, start);
    }
    while (end < tab.text.size() && isWord(tab.text[end])) {
        end = Utf8NextIndex(tab.text, end);
    }
    tab.anchor = start;
    tab.caret = end;
    tab.blinkStart = time_;
}

void CodeEditor::SelectLineAt(Tab& tab, size_t offset) {
    const int line = static_cast<int>(LineIndexForOffset(tab, offset));
    tab.anchor = LineStart(tab, line);
    tab.caret = LineEnd(tab, line);
    if (tab.caret < tab.text.size() && tab.text[tab.caret] == '\n') {
        ++tab.caret;
    }
    tab.blinkStart = time_;
}

bool CodeEditor::HandleFindBarMouse(const UiInput& input) {
    if (!findOpen_ && !gotoOpen_) {
        return false;
    }
    const bool mouseOnBar = findBar_.contains(mouseX_, mouseY_);
    if (gotoOpen_) {
        if (!mouseOnBar) {
            return false;
        }
        if (input.mousePressed) {
            fieldFocus_ = gotoField_.contains(mouseX_, mouseY_) ? FieldFocus::Goto : FieldFocus::None;
            if (fieldFocus_ == FieldFocus::Goto) {
                auto field = [&](TextEditState& state, const Rect& rect) {
                    const float local = mouseX_ - rect.x - S(8.0f);
                    const float px = fonts_.Measure(state.text, kRegularFace, Px(13.0f));
                    const float caretX =
                        fonts_.MeasurePrefix(state.text, state.text.size(), kRegularFace, Px(13.0f));
                    size_t best = 0;
                    size_t at = 0;
                    float bestDistance = std::fabs(local);
                    while (at < state.text.size()) {
                        const size_t next = Utf8NextIndex(state.text, at);
                        const float distance =
                            std::fabs(local - fonts_.MeasurePrefix(state.text, next, kRegularFace,
                                                                  Px(13.0f)));
                        if (distance < bestDistance) {
                            bestDistance = distance;
                            best = next;
                        }
                        at = next;
                    }
                    state.anchor = input.shift ? state.anchor : best;
                    state.caret = best;
                    const float scroll =
                        std::min(std::max(0.0f, caretX - std::max(0.0f, rect.w - S(16.0f))),
                                 fonts_.Measure(state.text, kRegularFace, Px(13.0f)));
                    (void)px;
                    (void)scroll;
                };
                field(gotoInput_, gotoField_);
            }
        }
        return mouseOnBar && (input.mousePressed || input.mouseDown || input.mouseReleased);
    }
    if (!mouseOnBar) {
        return false;
    }
    if (!input.mousePressed) {
        return input.mouseDown || input.mouseReleased;
    }
    auto placeCaret = [&](TextEditState& state, const Rect& rect) {
        const float local = mouseX_ - rect.x - S(8.0f);
        size_t best = 0;
        size_t at = 0;
        float bestDistance = std::fabs(local);
        while (at < state.text.size()) {
            const size_t next = Utf8NextIndex(state.text, at);
            const float distance =
                std::fabs(local - fonts_.MeasurePrefix(state.text, next, kRegularFace, Px(13.0f)));
            if (distance < bestDistance) {
                bestDistance = distance;
                best = next;
            }
            at = next;
        }
        if (input.shift) {
            state.caret = best;
        } else {
            state.anchor = best;
            state.caret = best;
        }
    };
    if (findField_.contains(mouseX_, mouseY_)) {
        fieldFocus_ = FieldFocus::Find;
        placeCaret(findInput_, findField_);
        return true;
    }
    if (replaceVisible_ && replaceField_.contains(mouseX_, mouseY_)) {
        fieldFocus_ = FieldFocus::Replace;
        placeCaret(replaceInput_, replaceField_);
        return true;
    }
    if (findClose_.contains(mouseX_, mouseY_)) {
        CloseOverlays();
        return true;
    }
    if (findNext_.contains(mouseX_, mouseY_)) {
        FindStep(true);
        return true;
    }
    if (findPrev_.contains(mouseX_, mouseY_)) {
        FindStep(false);
        return true;
    }
    if (matchCaseRect_.contains(mouseX_, mouseY_)) {
        matchCase_ = !matchCase_;
    } else if (wholeWordRect_.contains(mouseX_, mouseY_)) {
        wholeWord_ = !wholeWord_;
    } else if (regexRect_.contains(mouseX_, mouseY_)) {
        useRegex_ = !useRegex_;
    } else if (replaceVisible_ && replaceButton_.contains(mouseX_, mouseY_)) {
        (void)ReplaceCurrentMatch(true);
        return true;
    } else if (replaceVisible_ && replaceAll_.contains(mouseX_, mouseY_)) {
        (void)ReplaceAllMatches();
        return true;
    } else {
        return true;
    }
    matchesDirty_ = true;
    currentMatch_ = -1;
    EnsureMatches();
    if (!matches_.empty()) {
        JumpToMatch(0);
    }
    return true;
}

bool CodeEditor::HandleMouse(const UiInput& input) {
    bool handled = false;
    if (completion_.open && input.mousePressed) {
        const int index = CompletionIndexAt(mouseX_, mouseY_);
        if (index >= 0) {
            completion_.selected = index;
            AcceptCompletion(index);
            return true;
        }
        if (!ComputeCompletionPopupRect().contains(mouseX_, mouseY_)) {
            CloseCompletion();
        }
    }
    if (completion_.open && std::fabs(input.scrollY) > 0.0001f &&
        ComputeCompletionPopupRect().contains(mouseX_, mouseY_)) {
        MoveCompletionSelection(input.scrollY > 0.0f ? -1 : 1);
        return true;
    }
    if (gotoOpen_ || findOpen_) {
        if (HandleFindBarMouse(input)) {
            return true;
        }
        if (gotoOpen_ && input.mousePressed && !findBar_.contains(mouseX_, mouseY_)) {
            gotoOpen_ = false;
            gotoError_.clear();
            fieldFocus_ = FieldFocus::None;
            Layout(body_);
        } else if (findOpen_ && input.mousePressed && fieldFocus_ != FieldFocus::None) {
            fieldFocus_ = FieldFocus::None;
        }
    }
    // Middle-clicking a tab closes that tab (Ctrl+W closes the active tab).
    if (input.mousePressedMiddle && tabBar_.contains(mouseX_, mouseY_)) {
        const int tabIndex = TabIndexAt(mouseX_, mouseY_);
        if (tabIndex >= 0) {
            fieldFocus_ = FieldFocus::None;
            (void)RequestCloseTab(tabIndex);
            return true;
        }
    }
    if (input.mousePressed) {
        if (tabBar_.contains(mouseX_, mouseY_) && !(findOpen_ && findBar_.contains(mouseX_, mouseY_))) {
            const int closeIndex = CloseIndexAt(mouseX_, mouseY_);
            if (closeIndex >= 0) {
                (void)RequestCloseTab(closeIndex);
                return true;
            }
            const int tabIndex = TabIndexAt(mouseX_, mouseY_);
            if (tabIndex >= 0) {
                fieldFocus_ = FieldFocus::None;
                SetActiveTab(tabIndex);
                return true;
            }
            return true;
        }
        if (editorArea_.contains(mouseX_, mouseY_)) {
            Tab* tab = Active();
            if (!tab) {
                return true;
            }
            const float contentHeight =
                static_cast<float>(LineCount(*tab)) * std::max(1.0f, LineHeightPx());
            if (mouseX_ >= textArea_.right() - S(12.0f) && contentHeight > textArea_.h) {
                fieldFocus_ = FieldFocus::None;
                dragMode_ = DragMode::VerticalScroll;
                const float visible = std::max(1.0f, textArea_.h / std::max(1.0f, LineHeightPx()));
                const float maxScroll = std::max(0.0f, static_cast<float>(LineCount(*tab)) - visible);
                const float ratio = std::clamp((mouseY_ - textArea_.y) / std::max(1.0f, textArea_.h),
                                               0.0f, 1.0f);
                tab->scrollLine = ratio * maxScroll;
                ClampScroll();
                return true;
            }
            fieldFocus_ = FieldFocus::None;
            const float lineHeight = std::max(1.0f, LineHeightPx());
            if (gutter_.contains(mouseX_, mouseY_)) {
                const float topY = textArea_.y + S(kTextPadTop);
                const int line = std::clamp(
                    static_cast<int>(std::floor((mouseY_ - topY + tab->scrollLine * lineHeight) /
                                                lineHeight)),
                    0, LineCount(*tab) - 1);
                SelectLineAt(*tab, LineStart(*tab, line));
                mouseSelecting_ = false;
                lastClickTime_ = -10000.0;
                return true;
            }
            if (!textArea_.contains(mouseX_, mouseY_)) {
                return true;
            }
            const size_t offset = OffsetFromMouse(*tab, mouseX_, mouseY_);
            const bool doubleClick =
                time_ - lastClickTime_ <= 0.42 && offset == lastClickOffset_;
            if (doubleClick) {
                lastClickCount_ = std::min(3, std::max(1, lastClickCount_) + 1);
            } else {
                lastClickCount_ = 1;
            }
            lastClickTime_ = time_;
            lastClickOffset_ = offset;
            if (lastClickCount_ == 2) {
                SelectWordAt(*tab, offset);
                mouseSelecting_ = false;
            } else if (lastClickCount_ >= 3) {
                SelectLineAt(*tab, offset);
                mouseSelecting_ = false;
            } else {
                tab->anchor = input.shift ? tab->anchor : offset;
                tab->caret = offset;
                tab->desiredColumn = -1;
                tab->blinkStart = time_;
                mouseSelecting_ = true;
                mouseAnchor_ = tab->anchor;
                dragMode_ = DragMode::TextSelect;
            }
            return true;
        }
        if (body_.contains(mouseX_, mouseY_)) {
            handled = true;
        }
    }
    Tab* tab = Active();
    if (input.mouseDown && tab != nullptr) {
        if (dragMode_ == DragMode::VerticalScroll) {
            const float visible = std::max(1.0f, textArea_.h / std::max(1.0f, LineHeightPx()));
            const float maxScroll = std::max(0.0f, static_cast<float>(LineCount(*tab)) - visible);
            const float ratio = std::clamp((mouseY_ - textArea_.y) / std::max(1.0f, textArea_.h),
                                           0.0f, 1.0f);
            tab->scrollLine = ratio * maxScroll;
            ClampScroll();
            return true;
        }
        if (mouseSelecting_) {
            tab->caret = OffsetFromMouse(*tab, mouseX_, mouseY_);
            tab->desiredColumn = -1;
            tab->blinkStart = time_;
            EnsureCaretVisible();
            return true;
        }
    }
    if (input.mouseReleased) {
        const bool wasDragging = mouseSelecting_ || dragMode_ != DragMode::None;
        mouseSelecting_ = false;
        dragMode_ = DragMode::None;
        if (wasDragging && body_.contains(mouseX_, mouseY_)) {
            handled = true;
        }
    }
    if (std::fabs(input.scrollY) > 0.0001f && body_.contains(mouseX_, mouseY_) &&
        !findBar_.contains(mouseX_, mouseY_)) {
        if (tabBar_.contains(mouseX_, mouseY_)) {
            if (!tabs_.empty()) {
                const int delta = input.scrollY > 0.0f ? -1 : 1;
                firstVisibleTab_ =
                    std::clamp(firstVisibleTab_ + delta, 0, static_cast<int>(tabs_.size()) - 1);
                Layout(body_);
            }
            return true;
        }
        if (tab != nullptr) {
            if (input.shift) {
                tab->scrollX -= input.scrollY * S(42.0f);
            } else {
                tab->scrollLine -= input.scrollY * 3.0f;
            }
            ClampScroll();
            return true;
        }
    }
    if (std::fabs(input.scrollX) > 0.0001f && body_.contains(mouseX_, mouseY_) && tab != nullptr &&
        !findBar_.contains(mouseX_, mouseY_)) {
        tab->scrollX -= input.scrollX * S(42.0f);
        ClampScroll();
        return true;
    }
    return handled;
}

bool CodeEditor::Update(const UiInput& input, const Rect& body, bool focused) {
    Layout(body);
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    time_ = input.time;
    focused_ = focused;
    if (!focused_) {
        NotifyFocusLost();
        UpdateCursorAt(mouseX_, mouseY_);
        return false;
    }
    bool handled = false;
    const bool hasTextInput = !input.keys.empty() || !input.chars.empty();
    if (HandleTabShortcuts(input)) {
        handled = true;
    } else if (gotoOpen_ && fieldFocus_ == FieldFocus::Goto) {
        handled = HandleGotoKey(input) || handled;
    } else if (findOpen_ && (fieldFocus_ == FieldFocus::Find || fieldFocus_ == FieldFocus::Replace)) {
        handled = HandleFindKey(input) || handled;
    }
    if (HandleMouse(input)) {
        handled = true;
    }
    if (!handled && HandleCompletionKey(input)) {
        handled = true;
    }
    if (!handled && hasTextInput && !gotoOpen_ &&
        !(findOpen_ && (fieldFocus_ == FieldFocus::Find || fieldFocus_ == FieldFocus::Replace))) {
        handled = HandleEditorKeys(input) || handled;
    }
    if (!gotoOpen_ &&
        !(findOpen_ && (fieldFocus_ == FieldFocus::Find || fieldFocus_ == FieldFocus::Replace))) {
        const bool typedChar = !input.ctrl && !input.alt && !input.chars.empty();
        bool deletion = false;
        for (int key : input.keys) {
            if (key == GLFW_KEY_BACKSPACE || key == GLFW_KEY_DELETE) {
                deletion = true;
                break;
            }
        }
        if (typedChar || (completion_.open && deletion)) {
            RefreshCompletion(false);
        }
    }
    if (findOpen_) {
        EnsureMatches();
    }
    ClampScroll();
    UpdateCursorAt(mouseX_, mouseY_);
    return handled;
}
