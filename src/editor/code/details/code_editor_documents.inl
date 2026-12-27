// Tab lifecycle, file loading/saving, undo snapshots, and external file sync.
CodeEditor::CodeEditor(FontAtlas& fonts) : fonts_(fonts) {}

CodeEditor::~CodeEditor() = default;

float CodeEditor::S(float value) const { return std::round(value * scale_); }

int CodeEditor::Px(float dip) const {
    return std::max(1, static_cast<int>(std::lround(dip * scale_)));
}

float CodeEditor::BaselineInRect(const Rect& rect, int face, int pixelSize) const {
    const float ascent = fonts_.Ascent(face, pixelSize);
    const float descent = fonts_.Descent(face, pixelSize);
    return rect.y + (rect.h - (ascent - descent)) * 0.5f + ascent;
}

void CodeEditor::SetScale(float scale) {
    scale_ = std::max(0.5f, scale);
    Layout(body_);
}

CodeEditor::Tab* CodeEditor::Active() { return TabAt(active_); }
const CodeEditor::Tab* CodeEditor::Active() const { return TabAt(active_); }

CodeEditor::Tab* CodeEditor::TabAt(int index) {
    return index >= 0 && index < static_cast<int>(tabs_.size()) ? tabs_[index].get() : nullptr;
}

const CodeEditor::Tab* CodeEditor::TabAt(int index) const {
    return index >= 0 && index < static_cast<int>(tabs_.size()) ? tabs_[index].get() : nullptr;
}

std::filesystem::path CodeEditor::TabPath(int index) const {
    const Tab* tab = TabAt(index);
    return tab ? tab->path : std::filesystem::path{};
}

std::string CodeEditor::TabTitle(int index) const {
    const Tab* tab = TabAt(index);
    if (!tab) {
        return std::string{};
    }
    if (tabTitles_.size() != tabs_.size()) {
        return tab->displayName;
    }
    return tabTitles_[static_cast<size_t>(index)];
}

bool CodeEditor::TabUnsupported(int index) const {
    const Tab* tab = TabAt(index);
    return tab && tab->unsupported;
}

std::string CodeEditor::TabUnsupportedDetail(int index) const {
    const Tab* tab = TabAt(index);
    return tab ? tab->unsupportedDetail : std::string{};
}

// When several tabs show the same file name the whole group gains its
// immediate parent directory, then one more ancestor level at a time until
// every title in the group is distinct again.
std::vector<std::string> CodeEditor::ComputeTabTitles() const {
    std::vector<std::string> titles(tabs_.size());
    for (size_t i = 0; i < tabs_.size(); ++i) {
        titles[i] = tabs_[i]->displayName;
    }
    std::vector<bool> handled(tabs_.size(), false);
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (handled[i]) {
            continue;
        }
        std::vector<size_t> group;
        for (size_t j = i; j < tabs_.size(); ++j) {
            if (!handled[j] && tabs_[j]->displayName == tabs_[i]->displayName) {
                group.push_back(j);
            }
        }
        for (size_t j : group) {
            handled[j] = true;
        }
        if (group.size() < 2) {
            continue;
        }
        int maxDepth = 0;
        for (size_t j : group) {
            maxDepth = std::max(maxDepth, TabTitleAncestorLimit(tabs_[j]->path));
        }
        for (int depth = 0; depth <= maxDepth; ++depth) {
            std::vector<std::string> candidate(group.size());
            for (size_t k = 0; k < group.size(); ++k) {
                const Tab& tab = *tabs_[group[k]];
                candidate[k] = tab.path.empty() ? tab.displayName
                                                : TabTitleWithAncestors(tab.path, depth);
            }
            bool distinct = true;
            for (size_t a = 0; a < candidate.size() && distinct; ++a) {
                for (size_t b = a + 1; b < candidate.size(); ++b) {
                    if (candidate[a] == candidate[b]) {
                        distinct = false;
                        break;
                    }
                }
            }
            if (distinct || depth == maxDepth) {
                for (size_t k = 0; k < group.size(); ++k) {
                    titles[group[k]] = candidate[k];
                }
                break;
            }
        }
    }
    return titles;
}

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
