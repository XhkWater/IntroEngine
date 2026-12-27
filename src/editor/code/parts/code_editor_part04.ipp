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

Color CodeEditor::TokenColor(CodeTokenKind kind) const {
    switch (kind) {
    case CodeTokenKind::Keyword: return theme_.syntaxKeyword;
    case CodeTokenKind::Type: return theme_.syntaxType;
    case CodeTokenKind::String: return theme_.syntaxString;
    case CodeTokenKind::Number: return theme_.syntaxNumber;
    case CodeTokenKind::Comment: return theme_.syntaxComment;
    case CodeTokenKind::Function: return theme_.syntaxFunction;
    case CodeTokenKind::Punctuation: return theme_.syntaxPunctuation;
    case CodeTokenKind::Heading: return theme_.syntaxHeading;
    case CodeTokenKind::Link: return theme_.syntaxLink;
    case CodeTokenKind::Tag: return theme_.syntaxTag;
    case CodeTokenKind::Attribute: return theme_.syntaxAttribute;
    case CodeTokenKind::Property: return theme_.syntaxProperty;
    case CodeTokenKind::Text:
    default:
        return theme_.syntaxText;
    }
}

void CodeEditor::DrawField(DrawList& drawList, const Rect& rect, const TextEditState& field,
                           const std::string& placeholder, bool focused) {
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }
    const float radius = S(5.0f);
    drawList.AddRoundedRect(rect, radius, theme_.fieldBg);
    drawList.AddRoundedRectOutline(rect, radius, focused ? std::max(1.3f, S(1.3f)) : std::max(1.0f, S(1.0f)),
                                   focused ? theme_.fieldBorderFocus : theme_.fieldBorder);
    const int px = Px(13.0f);
    const float padX = S(8.0f);
    const Rect inner = rect.inset(padX, S(1.0f), padX, S(1.0f));
    if (inner.w <= 2.0f) {
        return;
    }
    drawList.SetScissor(inner);
    const float caretX = fonts_.MeasurePrefix(field.text, field.caret, kRegularFace, px);
    const float scrollX = std::max(0.0f, caretX - inner.w + S(3.0f));
    const float textX = inner.x - scrollX;
    const float baseline = BaselineInRect(rect, kRegularFace, px);
    if (!field.text.empty() && field.caret != field.anchor) {
        const float startX =
            textX + fonts_.MeasurePrefix(field.text, std::min(field.caret, field.anchor),
                                         kRegularFace, px);
        const float endX =
            textX + fonts_.MeasurePrefix(field.text, std::max(field.caret, field.anchor),
                                         kRegularFace, px);
        drawList.AddRect({startX, rect.y + S(4.0f), std::max(0.0f, endX - startX), rect.h - S(8.0f)},
                         WithAlpha(theme_.accent, 90));
    }
    if (field.text.empty()) {
        if (!placeholder.empty()) {
            drawList.AddTextEllipsized(fonts_, textX, baseline, placeholder, kRegularFace, px,
                                       theme_.textFaint, inner.w);
        }
    } else {
        drawList.AddText(fonts_, textX, baseline, field.text, kRegularFace, px, theme_.text);
    }
    if (focused) {
        const double elapsed = std::fmod(std::max(0.0, time_), 1.05);
        if (elapsed < 0.62) {
            drawList.AddRect({textX + caretX, rect.y + S(5.0f), std::max(1.0f, S(1.4f)),
                              rect.h - S(10.0f)},
                             theme_.text);
        }
    }
    drawList.ResetScissor();
}

void CodeEditor::DrawTabBar(DrawList& drawList) {
    drawList.AddRect(tabBar_, theme_.codeTabBarBg);
    drawList.AddRect({tabBar_.x, tabBar_.bottom() - std::max(1.0f, S(1.0f)), tabBar_.w,
                      std::max(1.0f, S(1.0f))},
                     theme_.divider);
    const int titlePx = Px(12.5f);
    for (int i = firstVisibleTab_; i < static_cast<int>(tabRects_.size()); ++i) {
        const Rect& rect = tabRects_[static_cast<size_t>(i)];
        if (rect.w <= 0.0f) {
            continue;
        }
        const bool isActive = i == active_;
        const bool hovered = rect.contains(mouseX_, mouseY_) && body_.contains(mouseX_, mouseY_);
        if (isActive) {
            drawList.AddRect(rect, theme_.codeTabActiveBg);
            drawList.AddRect({rect.x, rect.y, rect.w, std::max(2.0f, S(2.0f))}, theme_.accent);
            drawList.AddRect({rect.right() - std::max(1.0f, S(1.0f)), rect.y, std::max(1.0f, S(1.0f)),
                              rect.h},
                             theme_.divider);
        } else if (hovered) {
            drawList.AddRect(rect, theme_.codeTabHoverBg);
        }
        const Tab* tab = tabs_[static_cast<size_t>(i)].get();
        const std::string& title = i < static_cast<int>(tabTitles_.size())
                                       ? tabTitles_[static_cast<size_t>(i)]
                                       : tab->displayName;
        const float textX = rect.x + S(11.0f);
        const float textMax = std::max(0.0f, rect.right() - S(31.0f) - textX);
        drawList.AddTextEllipsized(fonts_, textX, BaselineInRect(rect, kRegularFace, titlePx),
                                   title, kRegularFace, titlePx,
                                   isActive ? theme_.text : theme_.textDim, textMax);
        const Rect close = tabCloseRects_[static_cast<size_t>(i)];
        if (close.w > 1.0f) {
            const bool overClose = close.contains(mouseX_, mouseY_);
            if (overClose) {
                drawList.AddRoundedRect(close, S(5.0f), WithAlpha(theme_.menuHover, 230));
                icons::Close(drawList, close.inset(S(5.5f)), theme_.text);
            } else if (tab->dirty) {
                drawList.AddCircle(close.center(), S(3.2f), theme_.accent, 16);
            } else if (hovered || isActive) {
                icons::Close(drawList, close.inset(S(5.5f)), theme_.textDim);
            }
        }
    }
}

void CodeEditor::DrawEditorArea(DrawList& drawList) {
    if (editorArea_.w <= 1.0f || editorArea_.h <= 1.0f) {
        return;
    }
    Tab* tab = Active();
    if (tab && tab->unsupported) {
        // Non-text files show only the placeholder: no line-number gutter and
        // no divider, with both text lines centered over the whole code area.
        DrawUnsupportedState(drawList, *tab);
        return;
    }
    drawList.AddRect(gutter_, theme_.codeGutterBg);
    drawList.AddRect({gutter_.right() - std::max(1.0f, S(1.0f)), gutter_.y,
                      std::max(1.0f, S(1.0f)), gutter_.h},
                     WithAlpha(theme_.divider, 140));
    if (!tab) {
        return;
    }
    EnsureLineStarts(*tab);
    EnsureTokens(*tab);
    const int px = CodePx();
    const float lineHeight = std::max(1.0f, LineHeightPx());
    const float padLeft = S(kTextPadLeft);
    const float originX = textArea_.x + padLeft - tab->scrollX;
    const int count = LineCount(*tab);
    const int firstLine =
        std::clamp(static_cast<int>(std::floor(tab->scrollLine)), 0, std::max(0, count - 1));
    const int lastLine =
        std::min(count - 1, static_cast<int>(std::ceil((tab->scrollLine * lineHeight + textArea_.h) /
                                                       lineHeight)) + 1);
    const int caretLine = static_cast<int>(LineIndexForOffset(*tab, tab->caret));
    const size_t selStart = std::min(tab->caret, tab->anchor);
    const size_t selEnd = std::max(tab->caret, tab->anchor);
    const bool hasSelection = selStart != selEnd;
    const float baselineOffset =
        (lineHeight - (fonts_.Ascent(kMonoFace, px) - fonts_.Descent(kMonoFace, px))) * 0.5f +
        fonts_.Ascent(kMonoFace, px);

    // Text layer.
    drawList.SetScissor(textArea_);
    for (int line = firstLine; line <= lastLine; ++line) {
        const float y = LineY(*tab, line);
        const size_t lineStart = LineStart(*tab, line);
        const size_t lineEnd = LineEnd(*tab, line);
        if (line == caretLine && focused_) {
            drawList.AddRect({textArea_.x, y, textArea_.w, lineHeight}, theme_.codeLineHighlight);
        }
        if (hasSelection && selEnd > lineStart && selStart <= lineEnd + 1) {
            const size_t segStart = std::max(selStart, lineStart);
            const size_t segEnd = std::min(selEnd, lineEnd);
            if (segEnd > segStart) {
                const float x1 = originX + MeasureContent(*tab, lineStart, segStart);
                const float x2 = originX + MeasureContent(*tab, lineStart, segEnd);
                drawList.AddRect({x1, y, std::max(S(2.0f), x2 - x1), lineHeight},
                                 theme_.codeSelection);
            } else if (selStart <= lineStart && selEnd > lineStart) {
                drawList.AddRect({originX, y, S(7.0f), lineHeight}, theme_.codeSelection);
            }
        }
        const std::vector<CodeToken>& tokens = tab->tokens[static_cast<size_t>(line)];
        for (const CodeToken& token : tokens) {
            const size_t tokenStart = std::min(lineEnd, lineStart + token.start);
            const size_t tokenEnd = std::min(lineEnd, lineStart + token.end);
            const Color color = TokenColor(token.kind);
            size_t i = tokenStart;
            while (i < tokenEnd) {
                if (tab->text[i] == '\t') {
                    ++i;
                    continue;
                }
                size_t j = i + 1;
                while (j < tokenEnd && tab->text[j] != '\t') {
                    ++j;
                }
                const float x = originX + MeasureContent(*tab, lineStart, i);
                DrawTextSegment(drawList, x, y + baselineOffset, tab->text, i, j, color);
                i = j;
            }
        }
    }
    // Caret.
    if (focused_) {
        const double elapsed = std::max(0.0, time_ - tab->blinkStart);
        const bool caretVisible = elapsed < 0.45 || std::fmod(elapsed, 1.05) < 0.58;
        if (caretVisible) {
            const size_t line = LineIndexForOffset(*tab, tab->caret);
            const float y = LineY(*tab, static_cast<int>(line));
            const float x =
                originX + XForOffset(*tab, LineStart(*tab, static_cast<int>(line)), tab->caret);
            if (x >= textArea_.x - S(1.0f) && x < textArea_.right()) {
                drawList.AddRect({x, y + S(2.0f), std::max(1.2f, S(1.6f)),
                                  std::max(1.0f, lineHeight - S(4.0f))},
                                 theme_.text);
            }
        }
    }
    drawList.ResetScissor();

    // Gutter line numbers.
    drawList.SetScissor(gutter_);
    const int numberPx = Px(12.0f);
    for (int line = firstLine; line <= lastLine; ++line) {
        const float y = LineY(*tab, line);
        const std::string label = std::to_string(line + 1);
        const float width = fonts_.Measure(label, kMonoFace, numberPx);
        const float x = gutter_.right() - S(6.0f) - width;
        drawList.AddText(fonts_, x,
                         BaselineInRect({x, y, width, lineHeight}, kMonoFace, numberPx), label,
                         kMonoFace, numberPx,
                         line == caretLine && focused_ ? theme_.text : theme_.textFaint);
    }
    drawList.ResetScissor();

    // Vertical scrollbar (when the document overflows the viewport).
    const float contentHeight = static_cast<float>(count) * lineHeight;
    if (contentHeight > textArea_.h + 0.5f) {
        const float trackWidth = S(7.0f);
        const float trackX = textArea_.right() - trackWidth - S(4.0f);
        const float trackY = textArea_.y + S(4.0f);
        const float trackHeight = std::max(0.0f, textArea_.h - S(8.0f));
        const float thumbHeight =
            std::min(trackHeight, std::max(S(26.0f), trackHeight * textArea_.h / contentHeight));
        const float visible = std::max(1.0f, textArea_.h / lineHeight);
        const float maxScroll = std::max(1.0f, static_cast<float>(count) - visible);
        const float thumbY = trackY + (trackHeight - thumbHeight) *
                                          std::clamp(tab->scrollLine / maxScroll, 0.0f, 1.0f);
        drawList.AddRoundedRect({trackX, trackY, trackWidth, trackHeight}, trackWidth * 0.5f,
                                WithAlpha(theme_.rowSeparator, 160));
        drawList.AddRoundedRect({trackX, thumbY, trackWidth, thumbHeight}, trackWidth * 0.5f,
                                WithAlpha(theme_.scrollThumb, 215));
    }
}

void CodeEditor::DrawUnsupportedState(DrawList& drawList, const Tab& tab) {
    if (editorArea_.w <= 1.0f || editorArea_.h <= 1.0f) {
        return;
    }
    drawList.SetScissor(editorArea_);
    const float centerX = editorArea_.center().x;
    const float centerY = editorArea_.y + editorArea_.h * 0.44f;
    const float maxWidth = std::max(1.0f, editorArea_.w - S(32.0f));
    auto centered = [&](const std::string& text, int face, int px, Color color, float y,
                        float h) {
        const float width = fonts_.Measure(text, face, px);
        const float baseline =
            BaselineInRect({editorArea_.x, y, editorArea_.w, h}, face, px);
        if (width <= maxWidth) {
            drawList.AddText(fonts_, centerX - width * 0.5f, baseline, text, face, px, color);
        } else {
            drawList.AddTextEllipsized(fonts_, editorArea_.x + S(16.0f), baseline, text, face,
                                       px, color, maxWidth);
        }
    };
    centered("暂不支持此格式", kFaceBold, Px(15.0f), theme_.textDim, centerY - S(12.0f),
             S(26.0f));
    if (!tab.unsupportedDetail.empty()) {
        centered(tab.unsupportedDetail, kRegularFace, Px(12.0f), theme_.textFaint,
                 centerY + S(16.0f), S(20.0f));
    }
    drawList.ResetScissor();
}

void CodeEditor::DrawStatusBar(DrawList& drawList) {
    if (statusBar_.h <= 1.0f) {
        return;
    }
    drawList.AddRect(statusBar_, theme_.codeStatusBg);
    drawList.AddRect({statusBar_.x, statusBar_.y, statusBar_.w, std::max(1.0f, S(1.0f))},
                     WithAlpha(theme_.divider, 180));
    const int px = Px(11.5f);
    const Tab* tab = Active();
    const std::string baselineText = "就绪";
    float rightX = statusBar_.right() - S(10.0f);
    auto drawRight = [&](const std::string& text) {
        const float width = fonts_.Measure(text, kRegularFace, px);
        if (rightX - width < statusBar_.x + S(8.0f)) {
            return;
        }
        rightX -= width;
        drawList.AddText(fonts_, rightX, BaselineInRect(statusBar_, kRegularFace, px), text,
                         kRegularFace, px, theme_.codeStatusText);
        rightX -= S(14.0f);
    };
    if (tab) {
        drawRight(CodeLanguageDisplayName(tab->language));
        drawRight("UTF-8");
        if (!tab->unsupported) {
            // The placeholder has no text cursor: no line / column readout.
            drawRight("空格: 4");
            drawRight("行 " + std::to_string(ActiveLine()) + ", 列 " +
                      std::to_string(ActiveColumn()));
        }
        std::filesystem::path display = tab->path;
        if (!display.empty() && !projectRoot_.empty()) {
            const std::filesystem::path relative = display.lexically_relative(projectRoot_);
            if (!relative.empty() && *relative.begin() != L"..") {
                display = relative;
            }
        }
        std::string left = display.empty() ? tab->displayName : platform::PathToUtf8(display);
        for (char& c : left) {
            if (c == '/') {
                c = '\\';
            }
        }
        if (!error_.empty()) {
            left = error_;
        }
        const float maxLeft = std::max(0.0f, rightX - S(6.0f) - (statusBar_.x + S(10.0f)));
        if (maxLeft > 0.0f) {
            drawList.AddTextEllipsized(fonts_, statusBar_.x + S(10.0f),
                                       BaselineInRect(statusBar_, kRegularFace, px), left,
                                       kRegularFace, px,
                                       error_.empty() ? theme_.codeStatusText : theme_.danger,
                                       maxLeft);
        }
    } else {
        drawList.AddText(fonts_, statusBar_.x + S(10.0f),
                         BaselineInRect(statusBar_, kRegularFace, px), baselineText,
                         kRegularFace, px, theme_.codeStatusText);
    }
}

void CodeEditor::DrawEmptyState(DrawList& drawList) {
    if (editorArea_.w <= S(40.0f) || editorArea_.h <= S(40.0f)) {
        return;
    }
    drawList.SetScissor(editorArea_);
    const float centerY = editorArea_.y + editorArea_.h * 0.44f;
    const float iconSize = std::min(S(48.0f), std::min(editorArea_.w, editorArea_.h) * 0.3f);
    if (iconSize > S(10.0f)) {
        icons::Code(drawList,
                    {editorArea_.center().x - iconSize * 0.5f, centerY - iconSize - S(12.0f),
                     iconSize, iconSize},
                    theme_.textFaint);
    }
    auto centered = [&](const std::string& text, int face, int px, Color color, float y, float h) {
        const float width = fonts_.Measure(text, face, px);
        if (width > editorArea_.w - S(16.0f)) {
            drawList.AddTextEllipsized(fonts_, editorArea_.x + S(8.0f),
                                       BaselineInRect({editorArea_.x, y, editorArea_.w, h}, face, px),
                                       text, face, px, color, editorArea_.w - S(16.0f));
        } else {
            drawList.AddText(fonts_, editorArea_.center().x - width * 0.5f,
                             BaselineInRect({editorArea_.x, y, editorArea_.w, h}, face, px), text,
                             face, px, color);
        }
    };
    centered("代码编辑器", kFaceBold, Px(16.0f), theme_.textDim, centerY, S(26.0f));
    centered("将文件拖到代码编辑器以打开", kRegularFace, Px(12.5f), theme_.textFaint,
             centerY + S(28.0f), S(22.0f));
    centered("Ctrl+F 查找   Ctrl+H 替换   Ctrl+G 转到行", kRegularFace, Px(12.0f),
             theme_.textFaint, centerY + S(52.0f), S(22.0f));
    drawList.ResetScissor();
}

void CodeEditor::DrawFindBar(DrawList& drawList) {
    if (findBar_.w <= 1.0f || findBar_.h <= 1.0f) {
        return;
    }
    const float radius = S(8.0f);
    drawList.AddRoundedRect({findBar_.x + S(1.0f), findBar_.y + S(3.0f), findBar_.w, findBar_.h},
                            radius, WithAlpha(theme_.shadow, 80));
    drawList.AddRoundedRect(findBar_, radius, theme_.menuBg);
    drawList.AddRoundedRectOutline(findBar_, radius, std::max(1.0f, S(1.0f)),
                                   theme_.menuBorder);
    if (gotoOpen_) {
        const int labelPx = Px(12.0f);
        drawList.AddText(fonts_, findBar_.x + S(12.0f),
                         BaselineInRect({findBar_.x, findBar_.y + S(7.0f), S(54.0f), S(28.0f)},
                                        kRegularFace, labelPx),
                         "转到行", kRegularFace, labelPx, theme_.textDim);
        DrawField(drawList, gotoField_, gotoInput_, "输入行号，按 Enter 跳转",
                  fieldFocus_ == FieldFocus::Goto);
        if (!gotoError_.empty()) {
            drawList.AddTextEllipsized(
                fonts_, findBar_.x + S(12.0f),
                BaselineInRect({findBar_.x, findBar_.y + S(40.0f), findBar_.w - S(24.0f),
                                S(18.0f)},
                               kRegularFace, Px(11.5f)),
                gotoError_, kRegularFace, Px(11.5f), theme_.danger, findBar_.w - S(24.0f));
        } else {
            // Small hint on the right of the row: current line / total lines.
            if (const Tab* tab = Active()) {
                const std::string hint =
                    std::to_string(ActiveLine()) + " / " + std::to_string(LineCount(*tab));
                const float width = fonts_.Measure(hint, kRegularFace, Px(11.0f));
                const float x = findBar_.right() - S(10.0f) - width;
                if (x > gotoField_.right() + S(4.0f)) {
                    drawList.AddText(fonts_, x,
                                     BaselineInRect(findBar_, kRegularFace, Px(11.0f)), hint,
                                     kRegularFace, Px(11.0f), theme_.textFaint);
                }
            }
        }
        return;
    }

    EnsureMatches();
    DrawField(drawList, findField_, findInput_, "查找", fieldFocus_ == FieldFocus::Find);
    std::string countText;
    Color countColor = theme_.textFaint;
    if (!findInput_.text.empty()) {
        if (!findError_.empty()) {
            countText = findError_;
            countColor = theme_.danger;
        } else if (matches_.empty()) {
            countText = "无结果";
            countColor = theme_.danger;
        } else {
            countText = std::to_string(currentMatch_ >= 0 ? currentMatch_ + 1 : 0) + " / " +
                        std::to_string(matches_.size());
        }
    }
    if (!countText.empty() && findField_.w > S(40.0f)) {
        const int countPx = Px(11.5f);
        const float width = fonts_.Measure(countText, kRegularFace, countPx);
        const float x = findField_.right() - S(8.0f) - width;
        if (x > findField_.x + S(40.0f)) {
            drawList.AddRect({x - S(5.0f), findField_.y + S(2.0f), width + S(8.0f),
                              findField_.h - S(4.0f)},
                             theme_.fieldBg);
            drawList.AddText(fonts_, x, BaselineInRect(findField_, kRegularFace, countPx),
                             countText, kRegularFace, countPx, countColor);
        }
    }

    auto drawToggle = [&](const Rect& rect, const std::string& label, bool on) {
        if (rect.w <= 1.0f) {
            return;
        }
        const bool hover = rect.contains(mouseX_, mouseY_);
        if (on) {
            drawList.AddRoundedRect(rect, S(5.0f), WithAlpha(theme_.accent, 62));
            drawList.AddRoundedRectOutline(rect, S(5.0f), std::max(1.0f, S(1.0f)),
                                           WithAlpha(theme_.accent, 180));
        } else if (hover) {
            drawList.AddRoundedRect(rect, S(5.0f), theme_.menuHover);
        }
        const int labelPx = Px(11.0f);
        const float width = fonts_.Measure(label, kRegularFace, labelPx);
        drawList.AddText(fonts_, rect.center().x - width * 0.5f,
                         BaselineInRect(rect, kRegularFace, labelPx), label, kRegularFace,
                         labelPx, on ? theme_.accent : theme_.textDim);
    };
    drawToggle(matchCaseRect_, "Aa", matchCase_);
    drawToggle(wholeWordRect_, "ab", wholeWord_);
    drawToggle(regexRect_, ".*", useRegex_);

    auto drawIconButton = [&](const Rect& rect) {
        if (rect.w <= 1.0f) {
            return;
        }
        if (rect.contains(mouseX_, mouseY_)) {
            drawList.AddRoundedRect(rect, S(5.0f), theme_.menuHover);
        }
    };
    drawIconButton(findPrev_);
    drawIconButton(findNext_);
    drawIconButton(findClose_);
    if (findPrev_.w > 8.0f) {
        icons::Chevron(drawList, findPrev_.inset(S(7.0f)), true, theme_.textDim);
    }
    if (findNext_.w > 8.0f) {
        icons::Chevron(drawList, findNext_.inset(S(7.0f)), false, theme_.textDim);
    }
    if (findClose_.w > 8.0f) {
        icons::Close(drawList, findClose_.inset(S(6.0f)), theme_.textDim);
    }

    if (replaceVisible_) {
        DrawField(drawList, replaceField_, replaceInput_, "替换",
                  fieldFocus_ == FieldFocus::Replace);
        auto drawButton = [&](const Rect& rect, const std::string& label, bool primary) {
            if (rect.w <= 1.0f) {
                return;
            }
            const bool hover = rect.contains(mouseX_, mouseY_);
            if (primary) {
                drawList.AddRoundedRect(rect, S(5.0f),
                                        hover ? theme_.accentHover : theme_.accent);
            } else {
                drawList.AddRoundedRect(rect, S(5.0f),
                                        hover ? theme_.menuHover : theme_.fieldBg);
                drawList.AddRoundedRectOutline(rect, S(5.0f), std::max(1.0f, S(1.0f)),
                                               theme_.fieldBorder);
            }
            const int labelPx = Px(12.0f);
            const float width = fonts_.Measure(label, kRegularFace, labelPx);
            drawList.AddText(fonts_, rect.center().x - width * 0.5f,
                             BaselineInRect(rect, kRegularFace, labelPx), label, kRegularFace,
                             labelPx, primary ? theme_.accentText : theme_.text);
        };
        drawButton(replaceButton_, "替换", false);
        drawButton(replaceAll_, "全部替换", true);
    }
}

void CodeEditor::Draw(DrawList& drawList, const Rect& body) {
    Layout(body);
    if (body.w <= 0.0f || body.h <= 0.0f) {
        return;
    }
    drawList.AddRect(body_, theme_.codeBg);
    DrawTabBar(drawList);
    if (tabs_.empty()) {
        DrawEmptyState(drawList);
    } else {
        DrawEditorArea(drawList);
    }
    DrawStatusBar(drawList);
    if (findOpen_ || gotoOpen_) {
        DrawFindBar(drawList);
    }
    DrawCompletionPopup(drawList);
}
