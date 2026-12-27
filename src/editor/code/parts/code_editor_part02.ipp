void CodeEditor::RefreshTabTitles() {
    tabTitles_ = ComputeTabTitles();
}

bool CodeEditor::TabDirty(int index) const {
    const Tab* tab = TabAt(index);
    return tab && tab->dirty;
}

std::string CodeEditor::TabText(int index) const {
    const Tab* tab = TabAt(index);
    return tab ? tab->text : std::string{};
}

CodeLanguage CodeEditor::ActiveLanguage() const {
    const Tab* tab = Active();
    return tab ? tab->language : CodeLanguage::PlainText;
}

void CodeEditor::MarkChanged(Tab& tab, const UndoState& before) {
    tab.undo.push_back(before);
    if (tab.undo.size() > kMaxUndoStates) {
        tab.undo.erase(tab.undo.begin());
    }
    tab.redo.clear();
    tab.dirty = tab.text != tab.savedText;
    tab.lineStartsDirty = true;
    tab.tokensDirty = true;
    tab.desiredColumn = -1;
    matchesDirty_ = true;
    error_.clear();
}

CodeEditor::UndoState CodeEditor::Capture(const Tab& tab) const {
    return {tab.text, tab.caret, tab.anchor};
}

void CodeEditor::RestoreState(Tab& tab, const UndoState& state) {
    tab.text = state.text;
    tab.caret = std::min(state.caret, tab.text.size());
    tab.anchor = std::min(state.anchor, tab.text.size());
    tab.dirty = tab.text != tab.savedText;
    tab.lineStartsDirty = true;
    tab.tokensDirty = true;
    tab.desiredColumn = -1;
    matchesDirty_ = true;
    EnsureLineStarts(tab);
    EnsureTokens(tab);
    ClampScroll();
    EnsureCaretVisible();
}

void CodeEditor::PushUndo(Tab& tab) { tab.undo.push_back(Capture(tab)); }

void CodeEditor::EnsureLineStarts(Tab& tab) {
    if (!tab.lineStartsDirty && !tab.lineStarts.empty()) {
        return;
    }
    tab.lineStarts.clear();
    tab.lineStarts.push_back(0);
    for (size_t i = 0; i < tab.text.size(); ++i) {
        if (tab.text[i] == '\n') {
            tab.lineStarts.push_back(i + 1);
        }
    }
    tab.lineStartsDirty = false;
}

void CodeEditor::EnsureTokens(Tab& tab) {
    if (tab.unsupported) {
        tab.tokens.clear();
        tab.tokensDirty = false;
        return;
    }
    if (!tab.tokensDirty && tab.tokens.size() == tab.lineStarts.size()) {
        return;
    }
    EnsureLineStarts(tab);
    tab.tokens.assign(tab.lineStarts.size(), {});
    bool blockComment = false;
    bool inFence = false;
    for (size_t line = 0; line < tab.lineStarts.size(); ++line) {
        const size_t start = tab.lineStarts[line];
        const size_t end = line + 1 < tab.lineStarts.size() ? tab.lineStarts[line + 1] - 1
                                                             : tab.text.size();
        tab.tokens[line] = TokenizeCodeLine(
            std::string_view(tab.text).substr(start, end - start), tab.language, blockComment,
            inFence);
    }
    tab.tokensDirty = false;
}

void CodeEditor::EnsureDerived() {
    if (Tab* tab = Active()) {
        EnsureLineStarts(*tab);
        EnsureTokens(*tab);
    }
}

bool CodeEditor::OpenFile(const std::filesystem::path& rawPath, std::string* error) {
    CloseCompletion();
    std::error_code ec;
    const std::filesystem::path absolute = std::filesystem::absolute(rawPath, ec);
    const std::filesystem::path path = (ec ? rawPath : absolute).lexically_normal();
    if (!std::filesystem::is_regular_file(path, ec)) {
        if (error) {
            *error = "文件不存在或无法读取";
        }
        return false;
    }
    const std::string key = PathKey(path);
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (!tabs_[i]->path.empty() && PathKey(tabs_[i]->path) == key) {
            SetActiveTab(static_cast<int>(i));
            return true;
        }
    }
    const uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        if (error) {
            *error = "无法读取文件大小";
        }
        return false;
    }
    std::string text;
    bool unsupported = false;
    std::string unsupportedDetail;
    if (size > kMaxFileBytes) {
        // Oversized files still get a tab, but are never loaded into memory:
        // the code area shows the unsupported-format placeholder instead.
        unsupported = true;
        unsupportedDetail = "文件过大（超过 4 MB）";
    } else {
        std::ifstream stream(path, std::ios::binary);
        if (!stream) {
            if (error) {
                *error = "无法打开文件";
            }
            return false;
        }
        text.assign((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        if (LooksLikeBinaryFile(path, text)) {
            // Binary files are opened as a placeholder tab: no editable text,
            // no syntax highlighting, and saving them back is refused.
            unsupported = true;
            unsupportedDetail = "二进制文件";
            text.clear();
        } else {
            text = NormalizeNewlines(std::move(text));
        }
    }
    auto tab = std::make_unique<Tab>();
    tab->path = path;
    FileIdentity identity;
    if (QueryFileIdentity(path, identity)) {
        tab->fileVolume = identity.volume;
        tab->fileIndex = identity.index;
    }
    tab->displayName = platform::PathToUtf8(path.filename());
    if (tab->displayName.empty()) {
        tab->displayName = platform::PathToUtf8(path);
    }
    tab->text = std::move(text);
    tab->savedText = tab->text;
    tab->unsupported = unsupported;
    tab->unsupportedDetail = std::move(unsupportedDetail);
    tab->language = DetectCodeLanguage(path);
    tab->lineStartsDirty = true;
    tab->tokensDirty = true;
    tab->blinkStart = time_;
    tabs_.push_back(std::move(tab));
    active_ = static_cast<int>(tabs_.size()) - 1;
    firstVisibleTab_ = std::min(firstVisibleTab_, active_);
    matchesDirty_ = true;
    currentMatch_ = -1;
    EnsureDerived();
    Layout(body_);
    EnsureColumnVisible();
    error_.clear();
    return true;
}

bool CodeEditor::OpenBufferForPreview(const std::string& name, const std::string& text,
                                      CodeLanguage language) {
    CloseCompletion();
    auto tab = std::make_unique<Tab>();
    tab->displayName = name;
    tab->text = NormalizeNewlines(text);
    tab->savedText = tab->text;
    tab->language = language;
    tab->lineStartsDirty = true;
    tab->tokensDirty = true;
    tab->blinkStart = time_;
    tabs_.push_back(std::move(tab));
    active_ = static_cast<int>(tabs_.size()) - 1;
    matchesDirty_ = true;
    currentMatch_ = -1;
    EnsureDerived();
    Layout(body_);
    return true;
}

bool CodeEditor::SaveTab(int index, std::string* error) {
    Tab* tab = TabAt(index);
    if (!tab) {
        if (error) {
            *error = "没有可保存的文件";
        }
        return false;
    }
    if (tab->unsupported) {
        if (error) {
            *error = "暂不支持保存此格式";
        }
        error_ = "暂不支持保存此格式";
        return false;
    }
    if (tab->path.empty()) {
        if (error) {
            *error = "当前缓冲区没有磁盘路径";
        }
        return false;
    }
    std::string writeError;
    if (!platform::WriteFileAtomically(tab->path, tab->text, &writeError)) {
        if (error) {
            *error = writeError.empty() ? "保存失败" : writeError;
        }
        error_ = error ? *error : "保存失败";
        return false;
    }
    tab->savedText = tab->text;
    tab->dirty = false;
    error_.clear();
    LogInfo("Saved code file '%s'", platform::PathToUtf8(tab->path).c_str());
    if (onFileSaved) {
        onFileSaved(tab->path);
    }
    return true;
}

bool CodeEditor::SaveActive(std::string* error) { return SaveTab(active_, error); }

int CodeEditor::SaveAll() {
    int saved = 0;
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        if (tabs_[i]->dirty && !tabs_[i]->path.empty() && !tabs_[i]->unsupported) {
            std::string error;
            if (SaveTab(i, &error)) {
                ++saved;
            } else {
                error_ = error;
            }
        }
    }
    return saved;
}

bool CodeEditor::RequestCloseTab(int index, bool force) {
    if (!TabAt(index)) {
        return false;
    }
    if (!force && tabs_[index]->dirty) {
        pendingDirtyClose_ = index;
        return false;
    }
    ForceCloseTab(index);
    return true;
}

int CodeEditor::TakePendingDirtyClose() {
    const int value = pendingDirtyClose_;
    pendingDirtyClose_ = -1;
    return value;
}

void CodeEditor::ForceCloseTab(int index) {
    if (!TabAt(index)) {
        return;
    }
    CloseCompletion();
    tabs_.erase(tabs_.begin() + index);
    if (tabs_.empty()) {
        active_ = -1;
        firstVisibleTab_ = 0;
        CloseOverlays();
    } else {
        if (active_ > index) {
            --active_;
        } else if (active_ == index) {
            active_ = std::min(index, static_cast<int>(tabs_.size()) - 1);
        }
        firstVisibleTab_ = std::clamp(firstVisibleTab_, 0, static_cast<int>(tabs_.size()) - 1);
    }
    matchesDirty_ = true;
    currentMatch_ = -1;
    EnsureDerived();
    Layout(body_);
}

int CodeEditor::NotifyFilesRenamed(const std::filesystem::path& oldPath,
                                   const std::filesystem::path& newPath) {
    if (oldPath.empty() || newPath.empty() || tabs_.empty()) {
        return 0;
    }
    const std::wstring oldKey = NormalizePathKey(oldPath);
    const std::wstring newKey = NormalizePathKey(newPath);
    if (oldKey.empty() || newKey.empty() || oldKey == newKey) {
        return 0;
    }
    int changed = 0;
    for (auto& tab : tabs_) {
        if (tab->path.empty()) {
            continue;
        }
        const std::wstring key = NormalizePathKey(tab->path);
        if (!PathKeyIsInsideOrEqual(key, oldKey)) {
            continue;
        }
        const std::filesystem::path updated(RewritePathKey(key, oldKey, newKey));
        if (updated == tab->path) {
            continue;
        }
        tab->path = updated;
        tab->displayName = platform::PathToUtf8(updated.filename());
        if (tab->displayName.empty()) {
            tab->displayName = platform::PathToUtf8(updated);
        }
        tab->language = DetectCodeLanguage(updated);
        tab->tokensDirty = true;
        tab->tokens.clear();
        ++changed;
    }
    if (changed > 0) {
        RefreshTabTitles();
        Layout(body_);
        EnsureDerived();
    }
    return changed;
}

int CodeEditor::NotifyFilesRemoved(const std::filesystem::path& path) {
    if (path.empty() || tabs_.empty()) {
        return 0;
    }
    const std::wstring key = NormalizePathKey(path);
    if (key.empty()) {
        return 0;
    }
    int removed = 0;
    for (int i = static_cast<int>(tabs_.size()) - 1; i >= 0; --i) {
        if (tabs_[static_cast<size_t>(i)]->path.empty()) {
            continue;
        }
        if (PathKeyIsInsideOrEqual(NormalizePathKey(tabs_[static_cast<size_t>(i)]->path), key)) {
            ForceCloseTab(i);
            ++removed;
        }
    }
    return removed;
}

int CodeEditor::SyncMissingFiles(const std::filesystem::path& searchRoot) {
    int changed = 0;
    for (int i = static_cast<int>(tabs_.size()) - 1; i >= 0; --i) {
        Tab* tab = tabs_[static_cast<size_t>(i)].get();
        if (!tab || tab->path.empty()) {
            continue;
        }
        std::error_code ec;
        if (std::filesystem::is_regular_file(tab->path, ec)) {
            if (tab->fileVolume == 0 && tab->fileIndex == 0) {
                FileIdentity identity;
                if (QueryFileIdentity(tab->path, identity)) {
                    tab->fileVolume = identity.volume;
                    tab->fileIndex = identity.index;
                }
            }
            continue;
        }
        if (std::filesystem::exists(tab->path, ec)) {
            continue; // Still there, but not a regular file (for example a directory).
        }
        // The file is gone. If a file with the same identity still exists
        // under the project root it was renamed: follow it. Otherwise the
        // file was deleted, so its tab is closed.
        const FileIdentity identity{tab->fileVolume, tab->fileIndex};
        std::filesystem::path renamed;
        if (FindFileByIdentity(searchRoot, identity, renamed)) {
            tab->path = renamed;
            tab->displayName = platform::PathToUtf8(renamed.filename());
            if (tab->displayName.empty()) {
                tab->displayName = platform::PathToUtf8(renamed);
            }
            tab->language = DetectCodeLanguage(renamed);
            tab->tokensDirty = true;
            tab->tokens.clear();
            ++changed;
            continue;
        }
        ForceCloseTab(i);
        ++changed;
    }
    if (changed > 0) {
        RefreshTabTitles();
        Layout(body_);
    }
    return changed;
}

void CodeEditor::SetActiveTab(int index) {
    if (!TabAt(index)) {
        return;
    }
    CloseCompletion();
    active_ = index;
    currentMatch_ = -1;
    matchesDirty_ = true;
    EnsureDerived();
    Layout(body_);
    ClampScroll();
    EnsureCaretVisible();
}

void CodeEditor::NotifyFocusLost() {
    fieldFocus_ = FieldFocus::None;
    mouseSelecting_ = false;
    dragMode_ = DragMode::None;
    CloseCompletion();
}

size_t CodeEditor::LineStart(const Tab& tab, int line) const {
    if (tab.lineStarts.empty()) {
        return 0;
    }
    line = std::clamp(line, 0, static_cast<int>(tab.lineStarts.size()) - 1);
    return tab.lineStarts[static_cast<size_t>(line)];
}

size_t CodeEditor::LineEnd(const Tab& tab, int line) const {
    if (tab.lineStarts.empty()) {
        return tab.text.size();
    }
    line = std::clamp(line, 0, static_cast<int>(tab.lineStarts.size()) - 1);
    if (line + 1 < static_cast<int>(tab.lineStarts.size())) {
        return tab.lineStarts[static_cast<size_t>(line + 1)] - 1;
    }
    return tab.text.size();
}

int CodeEditor::LineCount(const Tab& tab) const {
    return tab.lineStarts.empty() ? 1 : static_cast<int>(tab.lineStarts.size());
}

size_t CodeEditor::LineIndexForOffset(const Tab& tab, size_t offset, size_t* column) const {
    if (tab.lineStarts.empty()) {
        if (column) {
            *column = 0;
        }
        return 0;
    }
    offset = std::min(offset, tab.text.size());
    auto it = std::upper_bound(tab.lineStarts.begin(), tab.lineStarts.end(), offset);
    size_t line = it == tab.lineStarts.begin() ? 0 : static_cast<size_t>(it - tab.lineStarts.begin() - 1);
    if (column) {
        *column = offset - tab.lineStarts[line];
    }
    return line;
}

int CodeEditor::ActiveLine() const {
    const Tab* tab = Active();
    if (!tab) {
        return 1;
    }
    return static_cast<int>(LineIndexForOffset(*tab, tab->caret)) + 1;
}

int CodeEditor::ActiveColumn() const {
    const Tab* tab = Active();
    if (!tab) {
        return 1;
    }
    size_t byteColumn = 0;
    const int line = static_cast<int>(LineIndexForOffset(*tab, tab->caret, &byteColumn));
    const size_t lineStart = LineStart(*tab, line);
    const size_t limit = std::min(tab->text.size(), lineStart + byteColumn);
    int count = 1;
    size_t at = lineStart;
    while (at < limit) {
        at = Utf8NextIndex(tab->text, at);
        ++count;
    }
    return count;
}

size_t CodeEditor::ActiveCaret() const {
    const Tab* tab = Active();
    return tab ? tab->caret : 0;
}

size_t CodeEditor::ActiveSelectionStart() const {
    const Tab* tab = Active();
    return tab ? std::min(tab->caret, tab->anchor) : 0;
}

size_t CodeEditor::ActiveSelectionEnd() const {
    const Tab* tab = Active();
    return tab ? std::max(tab->caret, tab->anchor) : 0;
}

std::string CodeEditor::ActiveSelectedText() const {
    const Tab* tab = Active();
    if (!tab) {
        return {};
    }
    const size_t start = std::min(tab->caret, tab->anchor);
    const size_t end = std::max(tab->caret, tab->anchor);
    return tab->text.substr(start, end - start);
}

float CodeEditor::ScrollLine() const {
    const Tab* tab = Active();
    return tab ? tab->scrollLine : 0.0f;
}

float CodeEditor::MeasureContent(const Tab& tab, size_t start, size_t end) const {
    start = std::min(start, tab.text.size());
    end = std::min(end, tab.text.size());
    const int px = CodePx();
    const float spaceWidth = fonts_.Measure(" ", kMonoFace, px);
    const float tabWidth = spaceWidth * 4.0f;
    float x = 0.0f;
    size_t i = start;
    while (i < end) {
        if (tab.text[i] == '\t') {
            x = (std::floor(x / tabWidth + 0.0001f) + 1.0f) * tabWidth;
            ++i;
            continue;
        }
        const bool ascii = static_cast<unsigned char>(tab.text[i]) < 128;
        size_t j = i + 1;
        while (j < end) {
            const unsigned char c = static_cast<unsigned char>(tab.text[j]);
            if (tab.text[j] == '\t' || (c < 128) != ascii) {
                break;
            }
            ++j;
        }
        x += fonts_.Measure(tab.text.substr(i, j - i), ascii ? kMonoFace : kRegularFace, px);
        i = j;
    }
    return x;
}

float CodeEditor::XForOffset(const Tab& tab, size_t lineStart, size_t offset) const {
    return MeasureContent(tab, lineStart, std::min(offset, tab.text.size()));
}

size_t CodeEditor::OffsetForX(const Tab& tab, int line, float localX) const {
    const size_t start = LineStart(tab, line);
    const size_t end = LineEnd(tab, line);
    if (localX <= 0.0f) {
        return start;
    }
    size_t best = start;
    size_t bestEnd = start;
    float bestDistance = localX;
    size_t i = start;
    while (i < end) {
        const size_t next = std::min(end, Utf8NextIndex(tab.text, i));
        const float x = XForOffset(tab, start, next);
        const float distance = std::fabs(localX - x);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
            bestEnd = next;
        }
        i = next;
    }
    (void)bestEnd;
    return best;
}

float CodeEditor::LineY(const Tab& tab, int line) const {
    return textArea_.y + S(kTextPadTop) + static_cast<float>(line) * LineHeightPx() -
           tab.scrollLine * LineHeightPx();
}

void CodeEditor::DrawTextSegment(DrawList& drawList, float x, float baseline,
                                 const std::string& text, size_t start, size_t end,
                                 Color color) {
    const int px = CodePx();
    size_t i = start;
    while (i < end) {
        const bool ascii = static_cast<unsigned char>(text[i]) < 128;
        size_t j = i + 1;
        while (j < end && (static_cast<unsigned char>(text[j]) < 128) == ascii &&
               text[j] != '\t') {
            ++j;
        }
        if (text[i] != '\t') {
            drawList.AddText(fonts_, x, baseline, text.substr(i, j - i),
                             ascii ? kMonoFace : kRegularFace, px, color);
        }
        x += fonts_.Measure(text.substr(i, j - i), ascii ? kMonoFace : kRegularFace, px);
        i = j;
    }
}

bool CodeEditor::AsciiAt(const std::string& text, size_t index) const {
    return index < text.size() && static_cast<unsigned char>(text[index]) < 128;
}

size_t CodeEditor::OffsetFromMouse(const Tab& tab, float x, float y, int* outLine,
                                   int* outColumn) const {
    const float lineHeight = std::max(1.0f, LineHeightPx());
    const float topY = textArea_.y + S(kTextPadTop);
    int line = static_cast<int>(std::floor((y - topY + tab.scrollLine * lineHeight) / lineHeight));
    line = std::clamp(line, 0, LineCount(tab) - 1);
    const float localX = x - (textArea_.x + S(kTextPadLeft)) + tab.scrollX;
    const size_t offset = OffsetForX(tab, line, localX);
    if (outLine) {
        *outLine = line;
    }
    if (outColumn) {
        *outColumn = static_cast<int>(offset - LineStart(tab, line));
    }
    return offset;
}

void CodeEditor::ClampScroll() {
    Tab* tab = Active();
    if (!tab) {
        return;
    }
    EnsureLineStarts(*tab);
    const float lineHeight = std::max(1.0f, LineHeightPx());
    const int visible = std::max(1, static_cast<int>(std::floor(textArea_.h / lineHeight)));
    const float maxScroll = static_cast<float>(std::max(0, LineCount(*tab) - visible));
    tab->scrollLine = std::clamp(tab->scrollLine, 0.0f, maxScroll);
    float maxWidth = 0.0f;
    for (int line = 0; line < LineCount(*tab); ++line) {
        maxWidth = std::max(maxWidth, XForOffset(*tab, LineStart(*tab, line), LineEnd(*tab, line)));
    }
    const float maxX = std::max(0.0f, maxWidth - std::max(0.0f, textArea_.w - S(kTextPadLeft) * 2.0f));
    tab->scrollX = std::clamp(tab->scrollX, 0.0f, maxX);
}

void CodeEditor::ScrollByLines(Tab& tab, float deltaLines) {
    tab.scrollLine += deltaLines;
    ClampScroll();
}

void CodeEditor::EnsureCaretVisible() {
    Tab* tab = Active();
    if (!tab) {
        return;
    }
    const float lineHeight = std::max(1.0f, LineHeightPx());
    const size_t line = LineIndexForOffset(*tab, tab->caret);
    const float visible = std::max(1.0f, std::floor(textArea_.h / lineHeight));
    if (static_cast<float>(line) < tab->scrollLine) {
        tab->scrollLine = static_cast<float>(line);
    } else if (static_cast<float>(line) >= tab->scrollLine + visible) {
        tab->scrollLine = static_cast<float>(line) - visible + 1.0f;
    }
    ClampScroll();
    EnsureColumnVisible();
}

void CodeEditor::EnsureColumnVisible() {
    Tab* tab = Active();
    if (!tab) {
        return;
    }
    if (tab->caret <= tab->anchor) {
        // When jumping backwards, scroll to the target (caret) first.
    }
    const size_t line = LineIndexForOffset(*tab, tab->caret);
    const size_t lineStart = LineStart(*tab, static_cast<int>(line));
    const float x = XForOffset(*tab, lineStart, tab->caret);
    const float width = std::max(1.0f, textArea_.w - S(kTextPadLeft) * 2.0f - S(14.0f));
    if (x - tab->scrollX > width) {
        tab->scrollX = x - width;
    } else if (x - tab->scrollX < 0.0f) {
        tab->scrollX = x;
    }
    if (tab->scrollX < 0.0f) {
        tab->scrollX = 0.0f;
    }
}

void CodeEditor::SetCaretToTabLine(Tab& tab, int line, int column) {
    line = std::clamp(line, 0, LineCount(tab) - 1);
    const size_t start = LineStart(tab, line);
    const size_t end = LineEnd(tab, line);
    size_t offset = start;
    if (column < 0) {
        offset = end;
    } else {
        int col = 0;
        while (offset < end && col < column) {
            offset = std::min(end, Utf8NextIndex(tab.text, offset));
            ++col;
        }
    }
    tab.caret = offset;
    tab.anchor = offset;
    tab.desiredColumn = -1;
    tab.blinkStart = time_;
}

void CodeEditor::GotoOffset(Tab& tab, size_t offset, bool extend) {
    offset = std::clamp(offset, static_cast<size_t>(0), tab.text.size());
    if (offset < tab.text.size() && (static_cast<unsigned char>(tab.text[offset]) & 0xC0) == 0x80) {
        offset = Utf8PrevIndex(tab.text, offset);
    }
    if (extend) {
        tab.caret = offset;
    } else {
        tab.caret = offset;
        tab.anchor = offset;
    }
    tab.desiredColumn = -1;
    tab.blinkStart = time_;
    EnsureCaretVisible();
}

void CodeEditor::MoveLeft(Tab& tab, bool extend, bool byWord) {
    if (!extend && tab.caret != tab.anchor) {
        GotoOffset(tab, std::min(tab.caret, tab.anchor), false);
        return;
    }
    size_t target = Utf8PrevIndex(tab.text, tab.caret);
    if (byWord) {
        while (target > 0 && !IsWordChar(static_cast<unsigned char>(tab.text[target]))) {
            target = Utf8PrevIndex(tab.text, target);
        }
        while (target > 0 && IsWordChar(static_cast<unsigned char>(tab.text[target - 1]))) {
            target = Utf8PrevIndex(tab.text, target);
        }
    }
    GotoOffset(tab, target, extend);
}

void CodeEditor::MoveRight(Tab& tab, bool extend, bool byWord) {
    if (!extend && tab.caret != tab.anchor) {
        GotoOffset(tab, std::max(tab.caret, tab.anchor), false);
        return;
    }
    size_t target = Utf8NextIndex(tab.text, tab.caret);
    if (byWord) {
        while (target < tab.text.size() && IsWordChar(static_cast<unsigned char>(tab.text[target]))) {
            target = Utf8NextIndex(tab.text, target);
        }
        while (target < tab.text.size() &&
               !IsWordChar(static_cast<unsigned char>(tab.text[target]))) {
            target = Utf8NextIndex(tab.text, target);
        }
    }
    GotoOffset(tab, target, extend);
}

void CodeEditor::MoveHome(Tab& tab, bool extend, bool documentStart) {
    if (documentStart) {
        GotoOffset(tab, 0, extend);
        return;
    }
    const size_t line = LineIndexForOffset(tab, tab.caret);
    const size_t start = LineStart(tab, static_cast<int>(line));
    size_t firstNonSpace = start;
    const size_t end = LineEnd(tab, static_cast<int>(line));
    while (firstNonSpace < end && (tab.text[firstNonSpace] == ' ' || tab.text[firstNonSpace] == '\t')) {
        ++firstNonSpace;
    }
    const size_t target = tab.caret == firstNonSpace ? start : firstNonSpace;
    GotoOffset(tab, target, extend);
}

void CodeEditor::MoveEnd(Tab& tab, bool extend, bool documentEnd) {
    if (documentEnd) {
        GotoOffset(tab, tab.text.size(), extend);
        return;
    }
    const size_t line = LineIndexForOffset(tab, tab.caret);
    GotoOffset(tab, LineEnd(tab, static_cast<int>(line)), extend);
}

void CodeEditor::MoveVertical(Tab& tab, int deltaLines, bool extend) {
    EnsureLineStarts(tab);
    size_t column = 0;
    const int line = static_cast<int>(LineIndexForOffset(tab, tab.caret, &column));
    if (tab.desiredColumn < 0) {
        tab.desiredColumn = static_cast<int>(column);
    }
    const int targetLine = std::clamp(line + deltaLines, 0, LineCount(tab) - 1);
    const size_t start = LineStart(tab, targetLine);
    const size_t end = LineEnd(tab, targetLine);
    size_t offset = start;
    int columnCount = 0;
    while (offset < end && columnCount < tab.desiredColumn) {
        offset = std::min(end, Utf8NextIndex(tab.text, offset));
        ++columnCount;
    }
    tab.caret = offset;
    if (!extend) {
        tab.anchor = offset;
    }
    tab.blinkStart = time_;
    EnsureCaretVisible();
}

void CodeEditor::ShiftLines(Tab& tab, int delta, bool copy) {
    if (delta != -1 && delta != 1) {
        return;
    }
    EnsureLineStarts(tab);
    const int lineCount = LineCount(tab);
    const bool hasSelection = tab.caret != tab.anchor;
    const size_t selStart = std::min(tab.caret, tab.anchor);
    const size_t selEnd = std::max(tab.caret, tab.anchor);
    int firstLine = static_cast<int>(LineIndexForOffset(tab, selStart));
    int lastLine = static_cast<int>(LineIndexForOffset(tab, selEnd));
    bool endAtNextLineStart = false;
    if (hasSelection && selEnd > selStart && lastLine > firstLine &&
        selEnd == LineStart(tab, lastLine)) {
        --lastLine;
        endAtNextLineStart = true;
    }
    if (!copy) {
        if ((delta < 0 && firstLine == 0) || (delta > 0 && lastLine == lineCount - 1)) {
            return;
        }
    }

    const size_t startColumn = selStart - LineStart(tab, firstLine);
    const size_t endColumn = endAtNextLineStart ? 0 : selEnd - LineStart(tab, lastLine);

    std::vector<std::string> lines;
    lines.reserve(static_cast<size_t>(lineCount) + 1);
    size_t lineStart = 0;
    while (lineStart <= tab.text.size()) {
        const size_t newline = tab.text.find('\n', lineStart);
        if (newline == std::string::npos) {
            lines.push_back(tab.text.substr(lineStart));
            break;
        }
        lines.push_back(tab.text.substr(lineStart, newline - lineStart));
        lineStart = newline + 1;
    }
    if (firstLine < 0 || lastLine >= static_cast<int>(lines.size())) {
        return;
    }

    int newFirstLine = firstLine;
    int newLastLine = lastLine;
    if (copy) {
        lines.insert(lines.begin() + lastLine + 1, lines.begin() + firstLine,
                     lines.begin() + lastLine + 1);
        if (delta > 0) {
            const int blockLength = lastLine - firstLine + 1;
            newFirstLine += blockLength;
            newLastLine += blockLength;
        }
    } else if (delta < 0) {
        const std::string previous = lines[static_cast<size_t>(firstLine - 1)];
        for (int line = firstLine; line <= lastLine; ++line) {
            lines[static_cast<size_t>(line - 1)] = lines[static_cast<size_t>(line)];
        }
        lines[static_cast<size_t>(lastLine)] = previous;
        --newFirstLine;
        --newLastLine;
    } else {
        const std::string next = lines[static_cast<size_t>(lastLine + 1)];
        for (int line = lastLine; line >= firstLine; --line) {
            lines[static_cast<size_t>(line + 1)] = lines[static_cast<size_t>(line)];
        }
        lines[static_cast<size_t>(firstLine)] = next;
        ++newFirstLine;
        ++newLastLine;
    }

    std::vector<size_t> newLineStarts(lines.size());
    size_t total = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        newLineStarts[i] = total;
        total += lines[i].size() + (i + 1 < lines.size() ? 1 : 0);
    }
    std::string newText;
    newText.reserve(total);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            newText.push_back('\n');
        }
        newText += lines[i];
    }
    auto offsetAt = [&](int line, size_t column) {
        if (line < 0) {
            return static_cast<size_t>(0);
        }
        if (line >= static_cast<int>(lines.size())) {
            return newText.size();
        }
        const size_t lineStartOffset = newLineStarts[static_cast<size_t>(line)];
        const size_t maxColumn = lines[static_cast<size_t>(line)].size();
        return lineStartOffset + std::min(column, maxColumn);
    };

    const size_t newStartOffset = offsetAt(newFirstLine, startColumn);
    size_t newEndOffset = offsetAt(newLastLine, endColumn);
    if (endAtNextLineStart) {
        newEndOffset = offsetAt(newLastLine + 1, 0);
    }
    const bool forward = tab.caret >= tab.anchor;
    const UndoState before = Capture(tab);
    tab.text = std::move(newText);
    if (forward) {
        tab.anchor = newStartOffset;
        tab.caret = newEndOffset;
    } else {
        tab.anchor = newEndOffset;
        tab.caret = newStartOffset;
    }
    MarkChanged(tab, before);
    EnsureLineStarts(tab);
    CloseCompletion();
    tab.blinkStart = time_;
    EnsureCaretVisible();
}

void CodeEditor::InsertNewline(Tab& tab) {
    const UndoState before = Capture(tab);
    const size_t selStart = std::min(tab.caret, tab.anchor);
    const size_t selEnd = std::max(tab.caret, tab.anchor);
    const size_t line = LineIndexForOffset(tab, selStart);
    const size_t lineStartPos = LineStart(tab, static_cast<int>(line));
    std::string indent = FirstLineIndent(tab.text, lineStartPos);
    const std::string beforeCaret = tab.text.substr(lineStartPos, selStart - lineStartPos);
    size_t lastNonSpace = beforeCaret.find_last_not_of(" \t");
    char previous = lastNonSpace == std::string::npos ? '\0' : beforeCaret[lastNonSpace];
    const bool pythonesque = tab.language == CodeLanguage::Python && previous == ':';
    std::string replacement = "\n" + indent;
    if (previous == '{' || previous == '[' || previous == '(' || pythonesque) {
        replacement += "    ";
        if ((previous == '{' || previous == '[' || previous == '(') && selEnd < tab.text.size()) {
            const char closing = previous == '{' ? '}' : (previous == '[' ? ']' : ')');
            size_t after = selEnd;
            while (after < tab.text.size() && (tab.text[after] == ' ' || tab.text[after] == '\t')) {
                ++after;
            }
            if (after < tab.text.size() && tab.text[after] == closing) {
                replacement += "\n" + indent;
                tab.text.replace(selStart, selEnd - selStart, replacement);
                tab.caret = selStart + 1 + indent.size() + 4;
                tab.anchor = tab.caret;
                MarkChanged(tab, before);
                EnsureLineStarts(tab);
                tab.blinkStart = time_;
                EnsureCaretVisible();
                return;
            }
        }
    }
    tab.text.replace(selStart, selEnd - selStart, replacement);
    tab.caret = selStart + replacement.size();
    tab.anchor = tab.caret;
    MarkChanged(tab, before);
    EnsureLineStarts(tab);
    tab.blinkStart = time_;
    EnsureCaretVisible();
}

bool CodeEditor::ReplaceRange(Tab& tab, size_t start, size_t end, const std::string& replacement,
                              size_t* newCaret) {
    start = std::min(start, tab.text.size());
    end = std::min(std::max(end, start), tab.text.size());
    const UndoState before = Capture(tab);
    tab.text.replace(start, end - start, replacement);
    tab.caret = newCaret != nullptr ? *newCaret : start + replacement.size();
    tab.caret = std::min(tab.caret, tab.text.size());
    tab.anchor = tab.caret;
    MarkChanged(tab, before);
    EnsureLineStarts(tab);
    tab.blinkStart = time_;
    EnsureCaretVisible();
    return true;
}

bool CodeEditor::InsertText(Tab& tab, const std::string& rawText) {
    if (rawText.empty()) {
        return false;
    }
    std::string text = NormalizeNewlines(rawText);
    for (char& c : text) {
        if (c == '\r') {
            c = '\n';
        }
    }
    const size_t start = std::min(tab.caret, tab.anchor);
    const size_t end = std::max(tab.caret, tab.anchor);
    ReplaceRange(tab, start, end, text);
    return true;
}

bool CodeEditor::Backspace(Tab& tab) {
    if (tab.caret != tab.anchor) {
        const size_t start = std::min(tab.caret, tab.anchor);
        const size_t end = std::max(tab.caret, tab.anchor);
        return ReplaceRange(tab, start, end, "");
    }
    if (tab.caret == 0) {
        return false;
    }
    // Smart backspace over indentation: remove up to four leading spaces.
    const size_t line = LineIndexForOffset(tab, tab.caret);
    const size_t lineStart = LineStart(tab, static_cast<int>(line));
    if (tab.caret > lineStart) {
        bool onlyIndentBefore = true;
        for (size_t i = lineStart; i < tab.caret; ++i) {
            if (tab.text[i] != ' ' && tab.text[i] != '\t') {
                onlyIndentBefore = false;
                break;
            }
        }
        if (onlyIndentBefore) {
            size_t removeTo = tab.caret;
            size_t removed = 0;
            while (removeTo > lineStart && removed < 4 && tab.text[removeTo - 1] == ' ') {
                --removeTo;
                ++removed;
            }
            if (removed > 0) {
                return ReplaceRange(tab, removeTo, tab.caret, "");
            }
        }
    }
    const size_t previous = Utf8PrevIndex(tab.text, tab.caret);
    return ReplaceRange(tab, previous, tab.caret, "");
}

bool CodeEditor::DeleteForward(Tab& tab) {
    if (tab.caret != tab.anchor) {
        const size_t start = std::min(tab.caret, tab.anchor);
        const size_t end = std::max(tab.caret, tab.anchor);
        return ReplaceRange(tab, start, end, "");
    }
    if (tab.caret >= tab.text.size()) {
        return false;
    }
    const size_t next = Utf8NextIndex(tab.text, tab.caret);
    return ReplaceRange(tab, tab.caret, next, "");
}

bool CodeEditor::IndentSelection(Tab& tab, bool indent) {
    const bool hasSelection = tab.caret != tab.anchor;
    const size_t selStart = std::min(tab.caret, tab.anchor);
    const size_t selEnd = std::max(tab.caret, tab.anchor);
    int firstLine = static_cast<int>(LineIndexForOffset(tab, selStart));
    int lastLine = static_cast<int>(LineIndexForOffset(tab, selEnd));
    if (hasSelection && selEnd > selStart && selEnd == LineStart(tab, lastLine) && lastLine > firstLine) {
        --lastLine;
    }
    const UndoState before = Capture(tab);
    bool changed = false;
    if (indent) {
        if (!hasSelection) {
            const size_t start = LineStart(tab, firstLine);
            const size_t column = tab.caret - start;
            const size_t spaces = 4 - (column % 4);
            tab.text.insert(tab.caret, spaces, ' ');
            tab.caret += spaces;
            tab.anchor = tab.caret;
            changed = true;
        } else {
            // Insert from the bottom so earlier byte offsets remain valid.
            for (int line = lastLine; line >= firstLine; --line) {
                const size_t start = LineStart(tab, line);
                if (LineEnd(tab, line) == start && line != firstLine && line != lastLine) {
                    continue;
                }
                tab.text.insert(start, 4, ' ');
                if (tab.caret >= start) {
                    tab.caret += 4;
                }
                if (tab.anchor >= start) {
                    tab.anchor += 4;
                }
                changed = true;
            }
        }
    } else {
        const int from = hasSelection ? lastLine : firstLine;
        const int to = hasSelection ? firstLine : firstLine;
        for (int line = from; line >= to; --line) {
            const size_t start = LineStart(tab, line);
            size_t remove = 0;
            if (start < tab.text.size() && tab.text[start] == '\t') {
                remove = 1;
            } else {
                while (remove < 4 && start + remove < tab.text.size() &&
                       tab.text[start + remove] == ' ') {
                    ++remove;
                }
            }
            if (remove == 0) {
                continue;
            }
            tab.text.erase(start, remove);
            if (tab.caret > start) {
                tab.caret -= std::min(remove, tab.caret - start);
            }
            if (tab.anchor > start) {
                tab.anchor -= std::min(remove, tab.anchor - start);
            }
            changed = true;
        }
    }
    if (!changed) {
        return false;
    }
    MarkChanged(tab, before);
    EnsureLineStarts(tab);
    tab.blinkStart = time_;
    EnsureCaretVisible();
    return true;
}

bool CodeEditor::AutoPair(Tab& tab, uint32_t codepoint) {
    const bool selection = tab.caret != tab.anchor;
    char closing = '\0';
    switch (codepoint) {
    case '(': closing = ')'; break;
    case '[': closing = ']'; break;
    case '{': closing = '}'; break;
    case '"': closing = '"'; break;
    case '\'': closing = '\''; break;
    case '`': closing = '`'; break;
    default: break;
    }
    if (closing == '\0' || selection) {
        return false;
    }
    // Suppress quote pairing in plain text and when the next character is a
    // word character (apostrophes in prose, for example).
    if ((codepoint == '"' || codepoint == '\'' || codepoint == '`') &&
        tab.language == CodeLanguage::PlainText) {
        return false;
    }
    const UndoState before = Capture(tab);
    std::string insert = Utf8Encode(codepoint) + std::string(1, closing);
    tab.text.insert(tab.caret, insert);
    tab.caret += Utf8Encode(codepoint).size();
    tab.anchor = tab.caret;
    MarkChanged(tab, before);
    EnsureLineStarts(tab);
    tab.blinkStart = time_;
    return true;
}

bool CodeEditor::ToggleLineComment(Tab& tab) {
    const char* prefix = nullptr;
    switch (tab.language) {
    case CodeLanguage::Cpp:
    case CodeLanguage::JavaScript:
    case CodeLanguage::CSharp:
    case CodeLanguage::GLSL:
    case CodeLanguage::Css:
        prefix = "//";
        break;
    case CodeLanguage::Python:
    case CodeLanguage::CMake:
    case CodeLanguage::Yaml:
    case CodeLanguage::Batch:
        prefix = "#";
        break;
    case CodeLanguage::Sql:
        prefix = "--";
        break;
    case CodeLanguage::Ini:
        prefix = ";";
        break;
    default:
        return false;
    }
    const size_t selStart = std::min(tab.caret, tab.anchor);
    const size_t selEnd = std::max(tab.caret, tab.anchor);
    int firstLine = static_cast<int>(LineIndexForOffset(tab, selStart));
    int lastLine = static_cast<int>(LineIndexForOffset(tab, selEnd));
    if (selEnd > selStart && selEnd == LineStart(tab, lastLine) && lastLine > firstLine) {
        --lastLine;
    }
    const size_t prefixLen = std::strlen(prefix);
    bool allCommented = true;
    for (int line = firstLine; line <= lastLine; ++line) {
        const size_t start = LineStart(tab, line);
        const size_t end = LineEnd(tab, line);
        size_t firstNonSpace = start;
        while (firstNonSpace < end && (tab.text[firstNonSpace] == ' ' || tab.text[firstNonSpace] == '\t')) {
            ++firstNonSpace;
        }
        if (tab.text.compare(firstNonSpace, prefixLen, prefix) != 0) {
            allCommented = false;
            break;
        }
    }
    const UndoState before = Capture(tab);
    if (allCommented) {
        for (int line = lastLine; line >= firstLine; --line) {
            const size_t start = LineStart(tab, line);
            const size_t end = LineEnd(tab, line);
            size_t firstNonSpace = start;
            while (firstNonSpace < end && (tab.text[firstNonSpace] == ' ' || tab.text[firstNonSpace] == '\t')) {
                ++firstNonSpace;
            }
            size_t remove = prefixLen;
            if (firstNonSpace + remove < end && tab.text[firstNonSpace + remove] == ' ') {
                ++remove;
            }
            tab.text.erase(firstNonSpace, remove);
            if (tab.caret > firstNonSpace) {
                tab.caret -= std::min(remove, tab.caret - firstNonSpace);
            }
            if (tab.anchor > firstNonSpace) {
                tab.anchor -= std::min(remove, tab.anchor - firstNonSpace);
            }
        }
    } else {
        for (int line = lastLine; line >= firstLine; --line) {
            const size_t start = LineStart(tab, line);
            const size_t end = LineEnd(tab, line);
            if (start == end && line != firstLine && line != lastLine) {
                continue;
            }
            tab.text.insert(start, std::string(prefix) + " ");
            if (tab.caret >= start) {
                tab.caret += prefixLen + 1;
            }
            if (tab.anchor >= start) {
                tab.anchor += prefixLen + 1;
            }
        }
    }
    MarkChanged(tab, before);
    EnsureLineStarts(tab);
    tab.blinkStart = time_;
    EnsureCaretVisible();
    return true;
}
