// Completion popup layout, filtering, keyboard acceptance, and drawing.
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
    DrawLayerScope overlay(drawList, DrawLayer::Overlay);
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
        const std::string detailText = Tr(item.detail.c_str());
        const float detailWidth = fonts_.Measure(detailText, kRegularFace, detailPx);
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
                             detailText, kRegularFace, detailPx, theme_.textFaint);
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
