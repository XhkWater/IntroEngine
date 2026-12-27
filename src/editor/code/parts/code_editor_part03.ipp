void CodeEditor::UndoForPreview() {
    Tab* tab = Active();
    if (!tab || tab->undo.empty()) {
        return;
    }
    tab->redo.push_back(Capture(*tab));
    const UndoState state = tab->undo.back();
    tab->undo.pop_back();
    RestoreState(*tab, state);
}

void CodeEditor::RedoForPreview() {
    Tab* tab = Active();
    if (!tab || tab->redo.empty()) {
        return;
    }
    tab->undo.push_back(Capture(*tab));
    const UndoState state = tab->redo.back();
    tab->redo.pop_back();
    RestoreState(*tab, state);
}

void CodeEditor::ToggleCommentForPreview() {
    if (Tab* tab = Active()) {
        ToggleLineComment(*tab);
    }
}

bool CodeEditor::ValidRegex(std::string* error) const {
    try {
        std::regex::flag_type flags = std::regex::ECMAScript | std::regex::multiline;
        if (!matchCase_) {
            flags |= std::regex::icase;
        }
        std::regex expression(findInput_.text, flags);
        (void)expression;
        return true;
    } catch (const std::regex_error&) {
        if (error) {
            *error = "正则表达式无效";
        }
        return false;
    }
}

void CodeEditor::EnsureMatches() {
    if (!matchesDirty_) {
        return;
    }
    matches_.clear();
    findError_.clear();
    currentMatch_ = -1;
    matchesDirty_ = false;
    const Tab* tab = Active();
    if (!tab || findInput_.text.empty()) {
        return;
    }
    const std::string& haystack = tab->text;
    const std::string& query = findInput_.text;
    if (useRegex_) {
        std::regex::flag_type flags = std::regex::ECMAScript | std::regex::multiline;
        if (!matchCase_) {
            flags |= std::regex::icase;
        }
        try {
            std::regex expression(query, flags);
            for (std::sregex_iterator it(haystack.begin(), haystack.end(), expression), end;
                 it != end; ++it) {
                const std::smatch& match = *it;
                const size_t start = static_cast<size_t>(match.position());
                const size_t endPos = start + static_cast<size_t>(match.length());
                if (endPos <= start) {
                    continue;
                }
                if (wholeWord_ && !IsWordBoundary(haystack, start, endPos)) {
                    continue;
                }
                matches_.push_back({start, endPos});
            }
        } catch (const std::regex_error&) {
            findError_ = "正则表达式无效";
        }
        return;
    }

    const std::string hay = matchCase_ ? haystack : ToLowerAscii(haystack);
    const std::string needle = matchCase_ ? query : ToLowerAscii(query);
    size_t position = 0;
    const size_t step = std::max<size_t>(1, needle.size());
    while (position <= hay.size()) {
        const size_t found = hay.find(needle, position);
        if (found == std::string::npos) {
            break;
        }
        const size_t endPos = found + needle.size();
        if (!wholeWord_ || IsWordBoundary(haystack, found, endPos)) {
            matches_.push_back({found, endPos});
        }
        if (endPos >= hay.size()) {
            break;
        }
        position = found + step;
    }
}

int CodeEditor::MatchCount() {
    EnsureMatches();
    return static_cast<int>(matches_.size());
}

int CodeEditor::CurrentMatchIndex() {
    EnsureMatches();
    return currentMatch_;
}

void CodeEditor::UpdateFindAndReplace(Tab& tab) {
    (void)tab;
    EnsureMatches();
    if (!matches_.empty() && currentMatch_ < 0) {
        currentMatch_ = 0;
        JumpToMatch(0);
    }
}

void CodeEditor::ScrollActiveMatchIntoView() {
    Tab* tab = Active();
    if (!tab || currentMatch_ < 0 || currentMatch_ >= static_cast<int>(matches_.size())) {
        return;
    }
    const size_t line = LineIndexForOffset(*tab, matches_[static_cast<size_t>(currentMatch_)].start);
    const float lineHeight = std::max(1.0f, LineHeightPx());
    const float visible = std::max(1.0f, std::floor(textArea_.h / lineHeight));
    if (static_cast<float>(line) < tab->scrollLine) {
        tab->scrollLine = static_cast<float>(line);
    } else if (static_cast<float>(line) >= tab->scrollLine + visible) {
        tab->scrollLine = static_cast<float>(line) - visible + 1.0f;
    }
    ClampScroll();
}

void CodeEditor::JumpToMatch(int index, bool select) {
    Tab* tab = Active();
    EnsureMatches();
    if (!tab || matches_.empty() || index < 0 || index >= static_cast<int>(matches_.size())) {
        currentMatch_ = -1;
        return;
    }
    currentMatch_ = index;
    const SearchMatch match = matches_[static_cast<size_t>(index)];
    if (select) {
        tab->anchor = match.start;
        tab->caret = match.end;
        tab->blinkStart = time_;
    }
    ScrollActiveMatchIntoView();
    const size_t lineStart = LineStart(*tab, static_cast<int>(LineIndexForOffset(*tab, match.start)));
    const float startX = XForOffset(*tab, lineStart, match.start);
    const float endX = XForOffset(*tab, lineStart, match.end);
    const float viewWidth = std::max(1.0f, textArea_.w - S(kTextPadLeft) * 2.0f - S(16.0f));
    if (startX - tab->scrollX < 0.0f) {
        tab->scrollX = startX;
    } else if (endX - tab->scrollX > viewWidth) {
        tab->scrollX = std::max(0.0f, endX - viewWidth);
        if (startX - tab->scrollX < 0.0f) {
            tab->scrollX = startX;
        }
    }
    ClampScroll();
}

void CodeEditor::FindStep(bool forward) {
    Tab* tab = Active();
    if (!tab) {
        return;
    }
    EnsureMatches();
    if (matches_.empty()) {
        currentMatch_ = -1;
        return;
    }
    int index = -1;
    if (currentMatch_ >= 0 && currentMatch_ < static_cast<int>(matches_.size())) {
        index = currentMatch_ + (forward ? 1 : -1);
        if (index < 0) {
            index = static_cast<int>(matches_.size()) - 1;
        } else if (index >= static_cast<int>(matches_.size())) {
            index = 0;
        }
    } else if (forward) {
        index = 0;
        for (int i = 0; i < static_cast<int>(matches_.size()); ++i) {
            if (matches_[static_cast<size_t>(i)].start >= tab->caret) {
                index = i;
                break;
            }
        }
    } else {
        index = static_cast<int>(matches_.size()) - 1;
        for (int i = static_cast<int>(matches_.size()) - 1; i >= 0; --i) {
            if (matches_[static_cast<size_t>(i)].end <= tab->caret) {
                index = i;
                break;
            }
        }
    }
    JumpToMatch(index);
}

std::string CodeEditor::RegexReplacement(const std::string& matched,
                                         const std::string& replacement) const {
    try {
        std::regex::flag_type flags = std::regex::ECMAScript | std::regex::multiline;
        if (!matchCase_) {
            flags |= std::regex::icase;
        }
        std::regex expression(findInput_.text, flags);
        return std::regex_replace(matched, expression, replacement,
                                  std::regex_constants::format_first_only);
    } catch (const std::regex_error&) {
        return replacement;
    }
}

bool CodeEditor::ReplaceCurrentMatch(bool advance) {
    Tab* tab = Active();
    if (!tab) {
        return false;
    }
    EnsureMatches();
    if (currentMatch_ < 0 || currentMatch_ >= static_cast<int>(matches_.size())) {
        return false;
    }
    const SearchMatch match = matches_[static_cast<size_t>(currentMatch_)];
    const std::string matched = tab->text.substr(match.start, match.end - match.start);
    const std::string replacement =
        useRegex_ ? RegexReplacement(matched, replaceInput_.text) : replaceInput_.text;
    const size_t newCaret = match.start + replacement.size();
    ReplaceRange(*tab, match.start, match.end, replacement, nullptr);
    tab->caret = std::min(newCaret, tab->text.size());
    tab->anchor = tab->caret;
    matchesDirty_ = true;
    currentMatch_ = -1;
    EnsureMatches();
    if (!matches_.empty() && advance) {
        int next = 0;
        for (int i = 0; i < static_cast<int>(matches_.size()); ++i) {
            if (matches_[static_cast<size_t>(i)].start >= newCaret) {
                next = i;
                break;
            }
        }
        JumpToMatch(next);
    }
    return true;
}

bool CodeEditor::ReplaceAllMatches() {
    Tab* tab = Active();
    if (!tab) {
        return false;
    }
    EnsureMatches();
    if (matches_.empty()) {
        return false;
    }
    std::vector<std::pair<SearchMatch, std::string>> replacements;
    replacements.reserve(matches_.size());
    for (const SearchMatch& match : matches_) {
        const std::string matched = tab->text.substr(match.start, match.end - match.start);
        replacements.push_back({match, useRegex_ ? RegexReplacement(matched, replaceInput_.text)
                                                  : replaceInput_.text});
    }
    const UndoState before = Capture(*tab);
    for (auto it = replacements.rbegin(); it != replacements.rend(); ++it) {
        tab->text.replace(it->first.start, it->first.end - it->first.start, it->second);
    }
    tab->caret = std::min(tab->anchor, tab->text.size());
    tab->anchor = tab->caret;
    MarkChanged(*tab, before);
    EnsureLineStarts(*tab);
    EnsureTokens(*tab);
    matchesDirty_ = true;
    currentMatch_ = -1;
    EnsureMatches();
    tab->blinkStart = time_;
    EnsureCaretVisible();
    ClampScroll();
    return true;
}

bool CodeEditor::JumpToLine(int oneBasedLine) {
    Tab* tab = Active();
    if (!tab) {
        gotoError_ = "没有可跳转的文件";
        return false;
    }
    EnsureLineStarts(*tab);
    const int count = LineCount(*tab);
    if (oneBasedLine < 1 || oneBasedLine > count) {
        gotoError_ = "行号超出范围 (1 - " + std::to_string(count) + ")";
        return false;
    }
    const int lineIndex = oneBasedLine - 1;
    const size_t start = LineStart(*tab, lineIndex);
    const size_t end = LineEnd(*tab, lineIndex);
    size_t firstNonSpace = start;
    while (firstNonSpace < end && (tab->text[firstNonSpace] == ' ' || tab->text[firstNonSpace] == '\t')) {
        ++firstNonSpace;
    }
    tab->caret = firstNonSpace;
    tab->anchor = firstNonSpace;
    tab->desiredColumn = -1;
    tab->blinkStart = time_;
    const float lineHeight = std::max(1.0f, LineHeightPx());
    const float visible = std::max(1.0f, std::floor(textArea_.h / lineHeight));
    tab->scrollLine = std::clamp(static_cast<float>(lineIndex) - std::floor(visible * 0.35f),
                                 0.0f, std::max(0.0f, static_cast<float>(count) - visible));
    ClampScroll();
    EnsureColumnVisible();
    gotoOpen_ = false;
    gotoError_.clear();
    fieldFocus_ = FieldFocus::None;
    Layout(body_);
    return true;
}

void CodeEditor::ShowFind(bool replace) {
    CloseCompletion();
    findOpen_ = true;
    replaceVisible_ = replace;
    gotoOpen_ = false;
    gotoError_.clear();
    fieldFocus_ = FieldFocus::Find;
    findInput_.SelectAll();
    replaceAllArmed_ = false;
    error_.clear();
    Layout(body_);
}

void CodeEditor::CloseOverlays() {
    CloseCompletion();
    findOpen_ = false;
    replaceVisible_ = false;
    gotoOpen_ = false;
    fieldFocus_ = FieldFocus::None;
    gotoError_.clear();
    findError_.clear();
    mouseSelecting_ = false;
    Layout(body_);
}

void CodeEditor::RequestGotoForPreview() {
    gotoOpen_ = true;
    findOpen_ = false;
    replaceVisible_ = false;
    fieldFocus_ = FieldFocus::Goto;
    gotoInput_.text.clear();
    gotoInput_.caret = 0;
    gotoInput_.anchor = 0;
    gotoError_.clear();
    Layout(body_);
}

void CodeEditor::OpenFindForPreview(bool replace) {
    ShowFind(replace);
}

void CodeEditor::SetFindQueryForPreview(const std::string& query, bool matchCase,
                                        bool wholeWord, bool regex,
                                        const std::string& replacement) {
    ShowFind(!replacement.empty());
    findInput_.text = query;
    findInput_.caret = findInput_.text.size();
    findInput_.anchor = findInput_.caret;
    replaceInput_.text = replacement;
    replaceInput_.caret = replaceInput_.text.size();
    replaceInput_.anchor = replaceInput_.caret;
    matchCase_ = matchCase;
    wholeWord_ = wholeWord;
    useRegex_ = regex;
    matchesDirty_ = true;
    currentMatch_ = -1;
    EnsureMatches();
    if (!matches_.empty()) {
        JumpToMatch(0);
    }
    Layout(body_);
}

void CodeEditor::FindStepForPreview(bool forward) { FindStep(forward); }

void CodeEditor::ReplaceCurrentForPreview() { (void)ReplaceCurrentMatch(true); }

int CodeEditor::ReplaceAllForPreview() {
    // ReplaceCurrentMatch / ReplaceAllMatches operate on the matches computed
    // before the edit. Count them first so the preview driver can report it.
    EnsureMatches();
    const int count = static_cast<int>(matches_.size());
    (void)ReplaceAllMatches();
    return count;
}

bool CodeEditor::JumpToLineForPreview(int oneBasedLine) { return JumpToLine(oneBasedLine); }

void CodeEditor::OpenCompletionForPreview() {
    RefreshCompletion(true);
}

void CodeEditor::SetCaretForPreview(std::size_t offset) {
    Tab* tab = Active();
    if (!tab) {
        return;
    }
    EnsureLineStarts(*tab);
    tab->caret = std::min(offset, tab->text.size());
    tab->anchor = tab->caret;
    tab->desiredColumn = -1;
    tab->blinkStart = time_;
    EnsureCaretVisible();
}

std::string CodeEditor::CompletionLabelAt(int index) const {
    if (index < 0 || index >= static_cast<int>(completion_.result.items.size())) {
        return {};
    }
    return completion_.result.items[static_cast<size_t>(index)].label;
}

std::string CodeEditor::CompletionDetailAt(int index) const {
    if (index < 0 || index >= static_cast<int>(completion_.result.items.size())) {
        return {};
    }
    return completion_.result.items[static_cast<size_t>(index)].detail;
}

Rect CodeEditor::ComputeCompletionPopupRect() const {
    if (!completion_.open || completion_.result.items.empty()) {
        return {};
    }
    const Tab* tab = Active();
    if (!tab || tab->unsupported || editorArea_.w <= 1.0f || editorArea_.h <= 1.0f) {
        return {};
    }
    const int count = static_cast<int>(completion_.result.items.size());
    const int rows = std::min(kCompletionVisibleRows, count);
    const float rowHeight = S(kCompletionRowHeight);
    const float padding = S(kCompletionPadding);
    const float width = std::min(S(360.0f), std::max(S(200.0f), editorArea_.w - S(12.0f)));
    const float height = padding * 2.0f + rowHeight * static_cast<float>(rows);

    const size_t line = LineIndexForOffset(*tab, tab->caret);
    const size_t lineStart = LineStart(*tab, static_cast<int>(line));
    const float caretX = textArea_.x + S(kTextPadLeft) - tab->scrollX +
                         XForOffset(*tab, lineStart, tab->caret);
    const float lineY = LineY(*tab, static_cast<int>(line));
    const float lineHeight = std::max(1.0f, LineHeightPx());
    float x = caretX;
    if (x + width > editorArea_.right() - S(4.0f)) {
        x = editorArea_.right() - S(4.0f) - width;
    }
    x = std::max(editorArea_.x + S(4.0f), x);
    float y = lineY + lineHeight + S(2.0f);
    if (y + height > editorArea_.bottom() - S(4.0f)) {
        y = lineY - height - S(2.0f);
    }
    const float minY = editorArea_.y + S(4.0f);
    const float maxY = std::max(minY, editorArea_.bottom() - S(4.0f) - height);
    y = std::clamp(y, minY, maxY);
    return {x, y, width, height};
}

Rect CodeEditor::CompletionPopupRect() const { return ComputeCompletionPopupRect(); }

int CodeEditor::CompletionIndexAt(float x, float y) const {
    if (!completion_.open) {
        return -1;
    }
    const Rect popup = ComputeCompletionPopupRect();
    if (popup.w <= 0.0f || !popup.contains(x, y)) {
        return -1;
    }
    const float padding = S(kCompletionPadding);
    const int slot = static_cast<int>(std::floor((y - popup.y - padding) /
                                                 std::max(1.0f, S(kCompletionRowHeight))));
    if (slot < 0 || slot >= kCompletionVisibleRows) {
        return -1;
    }
    const int index = completion_.firstVisible + slot;
    return index >= 0 && index < static_cast<int>(completion_.result.items.size()) ? index : -1;
}

bool CodeEditor::CompletionCursorInCode() const {
    const Tab* tab = Active();
    if (!tab) {
        return false;
    }
    const size_t line = LineIndexForOffset(*tab, tab->caret);
    const size_t lineStart = LineStart(*tab, static_cast<int>(line));
    char quote = '\0';
    bool escaped = false;
    for (size_t i = lineStart; i < tab->caret; ++i) {
        const char c = tab->text[i];
        if (quote != '\0') {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == quote) {
                quote = '\0';
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '/' && i + 1 < tab->caret && tab->text[i + 1] == '/') {
            return false;
        }
    }
    return quote == '\0';
}

void CodeEditor::CloseCompletion() {
    completion_.open = false;
    completion_.result = CompletionResult{};
    completion_.selected = 0;
    completion_.firstVisible = 0;
}

void CodeEditor::RefreshCompletion(bool explicitRequest) {
    Tab* tab = Active();
    if (!tab || tab->unsupported || tab->language != CodeLanguage::Cpp) {
        CloseCompletion();
        return;
    }
    if (!explicitRequest && !CompletionCursorInCode()) {
        CloseCompletion();
        return;
    }

    CompletionResult fresh = CppCompletions(tab->text, tab->caret);
    if (fresh.items.empty()) {
        CloseCompletion();
        return;
    }
    const bool wasOpen = completion_.open;
    const bool operatorContext = fresh.memberAccess || !fresh.qualifier.empty();
    if (!explicitRequest && !wasOpen && !operatorContext && fresh.prefix.size() < 2) {
        return;
    }

    const std::string previousQualifier = completion_.result.qualifier;
    const std::string previousPrefix = completion_.result.prefix;
    const bool previousMember = completion_.result.memberAccess;
    const int previousSelected = completion_.selected;
    completion_.result = std::move(fresh);
    completion_.open = true;
    const int count = static_cast<int>(completion_.result.items.size());
    const bool sameContext = wasOpen && previousMember == completion_.result.memberAccess &&
                             previousQualifier == completion_.result.qualifier &&
                             previousPrefix == completion_.result.prefix;
    completion_.selected = sameContext ? std::clamp(previousSelected, 0, count - 1) : 0;
    if (!sameContext) {
        completion_.firstVisible = 0;
    }
    const int maxFirst = std::max(0, count - kCompletionVisibleRows);
    completion_.firstVisible = std::clamp(completion_.firstVisible, 0, maxFirst);
    if (completion_.selected < completion_.firstVisible) {
        completion_.firstVisible = completion_.selected;
    } else if (completion_.selected >= completion_.firstVisible + kCompletionVisibleRows) {
        completion_.firstVisible = completion_.selected - kCompletionVisibleRows + 1;
    }
    completion_.firstVisible = std::clamp(completion_.firstVisible, 0, maxFirst);
}

void CodeEditor::MoveCompletionSelection(int delta) {
    if (!completion_.open || completion_.result.items.empty()) {
        return;
    }
    const int count = static_cast<int>(completion_.result.items.size());
    completion_.selected = std::clamp(completion_.selected + delta, 0, count - 1);
    if (completion_.selected < completion_.firstVisible) {
        completion_.firstVisible = completion_.selected;
    } else if (completion_.selected >= completion_.firstVisible + kCompletionVisibleRows) {
        completion_.firstVisible = completion_.selected - kCompletionVisibleRows + 1;
    }
    completion_.firstVisible =
        std::clamp(completion_.firstVisible, 0, std::max(0, count - kCompletionVisibleRows));
}

bool CodeEditor::HandleCompletionKey(const UiInput& input) {
    if (!completion_.open) {
        return false;
    }
    bool handled = false;
    for (int key : input.keys) {
        if (input.ctrl || input.alt) {
            continue;
        }
        switch (key) {
        case GLFW_KEY_ESCAPE:
            CloseCompletion();
            return true;
        case GLFW_KEY_UP:
            MoveCompletionSelection(-1);
            handled = true;
            break;
        case GLFW_KEY_DOWN:
            MoveCompletionSelection(1);
            handled = true;
            break;
        case GLFW_KEY_PAGE_UP:
            MoveCompletionSelection(-kCompletionVisibleRows);
            handled = true;
            break;
        case GLFW_KEY_PAGE_DOWN:
            MoveCompletionSelection(kCompletionVisibleRows);
            handled = true;
            break;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER:
            if (!input.shift) {
                AcceptCompletion();
                return true;
            }
            break;
        case GLFW_KEY_TAB:
            if (!input.shift) {
                AcceptCompletion();
                return true;
            }
            break;
        case GLFW_KEY_LEFT:
        case GLFW_KEY_RIGHT:
            CloseCompletion();
            return false;
        default:
            break;
        }
    }
    return handled;
}

void CodeEditor::AcceptCompletion(int index) {
    Tab* tab = Active();
    if (!tab || !completion_.open || completion_.result.items.empty()) {
        return;
    }
    const int count = static_cast<int>(completion_.result.items.size());
    const int pick = index >= 0 ? index : completion_.selected;
    if (pick < 0 || pick >= count) {
        return;
    }
    const CompletionItem& item = completion_.result.items[static_cast<size_t>(pick)];
    const std::size_t start = std::min(completion_.result.replaceStart, tab->text.size());
    const std::size_t end =
        std::min(std::max(completion_.result.replaceEnd, start), tab->text.size());
    const std::string& insertion = item.insertText.empty() ? item.label : item.insertText;
    ReplaceRange(*tab, start, end, insertion);
    CloseCompletion();
    EnsureMatches();
    ClampScroll();
    EnsureCaretVisible();
}

void CodeEditor::DrawCompletionPopup(DrawList& drawList) {
    if (!completion_.open) {
        return;
    }
    const Rect popup = ComputeCompletionPopupRect();
    const int count = static_cast<int>(completion_.result.items.size());
    if (popup.w <= 0.0f || count == 0) {
        return;
    }
    const float padding = S(kCompletionPadding);
    const float rowHeight = S(kCompletionRowHeight);
    const float radius = S(6.0f);
    drawList.AddRoundedRect({popup.x + S(2.0f), popup.y + S(3.0f), popup.w, popup.h}, radius,
                            WithAlpha(theme_.shadow, 110));
    drawList.AddRoundedRect(popup, radius, theme_.menuBg);
    drawList.AddRoundedRectOutline(popup, radius, std::max(1.0f, S(1.0f)), theme_.menuBorder);

    const int labelPx = Px(13.0f);
    const int detailPx = Px(11.0f);
    const int glyphPx = Px(12.0f);
    const int visible = std::min(kCompletionVisibleRows, count - completion_.firstVisible);
    for (int slot = 0; slot < visible; ++slot) {
        const int index = completion_.firstVisible + slot;
        const CompletionItem& item = completion_.result.items[static_cast<size_t>(index)];
        const Rect row{popup.x + S(3.0f), popup.y + padding + rowHeight * static_cast<float>(slot),
                       popup.w - S(6.0f), rowHeight};
        if (index == completion_.selected) {
            drawList.AddRoundedRect(row, S(4.0f), theme_.menuHover);
        }
        Color kindColor = theme_.textDim;
        switch (item.kind) {
        case CompletionKind::Keyword:
            kindColor = theme_.syntaxKeyword;
            break;
        case CompletionKind::Type:
        case CompletionKind::Enum:
        case CompletionKind::Namespace:
            kindColor = theme_.syntaxType;
            break;
        case CompletionKind::Function:
        case CompletionKind::Method:
            kindColor = theme_.syntaxFunction;
            break;
        case CompletionKind::Field:
            kindColor = theme_.syntaxProperty;
            break;
        case CompletionKind::Constant:
        case CompletionKind::Macro:
            kindColor = theme_.syntaxNumber;
            break;
        default:
            kindColor = theme_.text;
            break;
        }
        const char* glyph = CompletionKindGlyph(item.kind);
        const float glyphX = row.x + S(8.0f);
        drawList.AddText(fonts_, glyphX, BaselineInRect(row, kMonoFace, glyphPx), glyph,
                         kMonoFace, glyphPx, kindColor);

        const float labelX = row.x + S(28.0f);
        const float detailWidth = fonts_.Measure(item.detail, kRegularFace, detailPx);
        const bool showDetail = detailWidth > 0.0f &&
                                detailWidth < popup.w * 0.46f && popup.w > S(240.0f);
        const float detailX = popup.right() - S(10.0f) - detailWidth;
        const float labelWidth =
            std::max(S(24.0f), (showDetail ? detailX - S(8.0f) : popup.right() - S(10.0f)) -
                                   labelX);
        drawList.AddTextEllipsized(fonts_, labelX, BaselineInRect(row, kRegularFace, labelPx),
                                   item.label, kRegularFace, labelPx, theme_.text, labelWidth);
        if (showDetail) {
            drawList.AddText(fonts_, detailX, BaselineInRect(row, kRegularFace, detailPx),
                             item.detail, kRegularFace, detailPx, theme_.textFaint);
        }
    }
    if (count > kCompletionVisibleRows) {
        const float trackHeight = popup.h - padding * 2.0f;
        const float thumbHeight =
            std::max(S(18.0f), trackHeight * static_cast<float>(visible) / static_cast<float>(count));
        const float maxFirst = static_cast<float>(std::max(1, count - kCompletionVisibleRows));
        const float thumbY =
            popup.y + padding +
            (trackHeight - thumbHeight) *
                std::clamp(static_cast<float>(completion_.firstVisible) / maxFirst, 0.0f, 1.0f);
        drawList.AddRoundedRect({popup.right() - S(5.0f), thumbY, S(2.5f), thumbHeight}, S(1.25f),
                                WithAlpha(theme_.scrollThumb, 200));
    }
}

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
    if (hasKey(GLFW_KEY_F3)) {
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
    if (input.ctrl && hasKey(GLFW_KEY_H)) {
        replaceVisible_ = true;
        fieldFocus_ = FieldFocus::Find;
        findInput_.SelectAll();
        Layout(body_);
        return true;
    }
    if (input.ctrl && hasKey(GLFW_KEY_F)) {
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
bool CodeEditor::HandleTabShortcuts(const UiInput& input) {
    if (!input.ctrl || input.alt) {
        return false;
    }
    auto hasKey = [&](int key) {
        return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
    };
    if (hasKey(GLFW_KEY_TAB)) {
        if (tabs_.size() > 1) {
            const int count = static_cast<int>(tabs_.size());
            const int next =
                input.shift ? (active_ - 1 + count) % count : (active_ + 1) % count;
            SetActiveTab(next);
        }
        return true;
    }
    if (hasKey(GLFW_KEY_W)) {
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
        if (input.ctrl) {
            switch (key) {
            case GLFW_KEY_S:
                if (input.shift) {
                    SaveAll();
                    if (tab->dirty && !tab->path.empty()) {
                        // SaveAll already attempted this tab; errors are in error_.
                    }
                } else {
                    std::string saveError;
                    if (!SaveActive(&saveError)) {
                        error_ = saveError.empty() ? "保存失败" : saveError;
                    }
                }
                break;
            case GLFW_KEY_Z:
                if (input.shift) {
                    RedoForPreview();
                } else {
                    UndoForPreview();
                }
                break;
            case GLFW_KEY_Y:
                RedoForPreview();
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
            case GLFW_KEY_F:
                ShowFind(false);
                break;
            case GLFW_KEY_H:
                ShowFind(true);
                break;
            case GLFW_KEY_G:
                RequestGotoForPreview();
                break;
            case GLFW_KEY_SLASH:
                ToggleLineComment(*tab);
                break;
            case GLFW_KEY_SPACE:
                RefreshCompletion(true);
                break;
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
        case GLFW_KEY_F3:
            FindStep(!input.shift);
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
