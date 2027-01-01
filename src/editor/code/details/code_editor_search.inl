// Find/replace, go-to-line, regex matching, and preview/test drivers.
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
        gotoError_ = std::string(Tr("行号超出范围 (1 - ")) + std::to_string(count) + ")";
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
