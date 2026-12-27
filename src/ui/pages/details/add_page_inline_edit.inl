// Path-bar editing and inline create/rename flow for the add-page browser.
bool AddPage::TryResolveTypedPath(const std::string& text,
                                  std::filesystem::path& out) const {
    if (!rootValid_) {
        return false;
    }
    std::string raw = TrimSpaces(text);
    if (raw.empty() || raw == ".") {
        out = root_;
        return true;
    }
    for (char& c : raw) {
        if (c == '\\') {
            c = '/';
        }
    }
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= raw.size()) {
        const size_t slash = raw.find('/', start);
        std::string part =
            raw.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        part = TrimSpaces(part);
        if (!part.empty()) {
            parts.push_back(std::move(part));
        }
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    if (parts.empty()) {
        out = root_;
        return true;
    }

    const std::string& first = parts.front();
    const bool driveAbsolute =
        first.size() >= 2 && first[1] == ':' &&
        std::isalpha(static_cast<unsigned char>(first[0]));
    const bool absolute = driveAbsolute || raw[0] == '/';
    std::filesystem::path candidate;
    if (absolute) {
        candidate = platform::PathFromUtf8(raw);
    } else {
        size_t index = 0;
        if (ToLowerAscii(parts[0]) == ToLowerAscii(rootName_)) {
            index = 1;
        }
        candidate = root_;
        for (; index < parts.size(); ++index) {
            candidate /= platform::PathFromUtf8(parts[index]);
        }
    }
    candidate = candidate.lexically_normal();
    if (!PathIsInsideOrEqualIgnoringCase(candidate, root_)) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(candidate, ec)) {
        return false;
    }
    out = candidate;
    return true;
}

void AddPage::CommitPathEdit(bool keepOnError) {
    std::filesystem::path resolved;
    if (!TryResolveTypedPath(pathEdit_.text, resolved)) {
        pathError_ = "路径不存在或不在项目内";
        if (!keepOnError) {
            CancelPathEdit();
        }
        return;
    }
    pathFocused_ = false;
    pathError_.clear();
    SelectFolderPath(resolved);
}

void AddPage::CancelPathEdit() {
    pathFocused_ = false;
    pathError_.clear();
    pathScrollX_ = 0.0f;
    pathEdit_.text = RelativeDisplayPath();
    pathEdit_.SetCaret(pathEdit_.text.size());
}

void AddPage::ConfirmAdd() {
    const bool materialType = selectedType_ == kTypeMaterial;
    const bool scriptType = selectedType_ == kTypeScript;
    if (!rootValid_ || selectedPath_.empty()) {
        nameError_ = "目标文件夹不可用";
        return;
    }
    std::filesystem::path targetDirectory = selectedPath_;
    if (materialType) {
        // Material blueprints live under <project>/Materials so a Mesh
        // Renderer can reference them by project-relative material name.
        std::error_code dirEc;
        const std::filesystem::path materials = root_ / L"Materials";
        std::filesystem::create_directories(materials, dirEc);
        if (dirEc || !std::filesystem::is_directory(materials, dirEc)) {
            nameError_ = "无法创建 Materials 文件夹";
            return;
        }
        if (!PathIsInsideOrEqualIgnoringCase(targetDirectory, materials)) {
            nameError_ = "材质需保存在 Materials 文件夹中";
            return;
        }
    }
    const std::string base = TrimSpaces(name_.text);
    if (base.empty()) {
        nameError_ = "名称不能为空";
        return;
    }
    std::string fileName = base;
    const std::string lowerName = ToLowerAscii(fileName);
    const std::string suffix = materialType ? ".imaterial" : (scriptType ? ".cpp" : ".iscene");
    const bool hasSuffix = lowerName.size() >= suffix.size() &&
                           lowerName.compare(lowerName.size() - suffix.size(), suffix.size(),
                                             suffix) == 0;
    if (!hasSuffix) {
        fileName += suffix;
    }
    std::string error;
    if (!ValidateEntryName(fileName, error)) {
        nameError_ = error;
        return;
    }
    const std::filesystem::path target =
        (targetDirectory / platform::PathFromUtf8(fileName)).lexically_normal();
    if (!PathIsInsideOrEqualIgnoringCase(target, root_)) {
        nameError_ = "路径不在项目内";
        return;
    }
    std::error_code ec;
    if (std::filesystem::exists(target, ec)) {
        nameError_ = "同名文件已存在";
        return;
    }
    std::string scriptClassName;
    if (scriptType) {
        scriptClassName = fileName.size() > suffix.size()
                              ? fileName.substr(0, fileName.size() - suffix.size())
                              : fileName;
        if (!IsValidScriptClassName(scriptClassName)) {
            nameError_ = "脚本类名必须是合法的 C++ 标识符";
            return;
        }
    }
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) {
        nameError_ = "无法创建文件";
        return;
    }
    if (materialType) {
        // Real starting blueprint: the same six-node forge-copper example
        // loaded by the material editor, so the new document renders at once.
        const std::string text = material::SerializeGraph(material::MakeDefaultGraph());
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    } else if (scriptType) {
        const std::string text = BuildScriptTemplate(scriptClassName);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    } else {
        out << "{}\n";
    }
    out.close();
    if (!out) {
        nameError_ = "无法创建文件";
        return;
    }
    nameError_.clear();
    if (materialType) {
        if (onMaterialCreated) {
            onMaterialCreated(target);
        }
    } else if (scriptType) {
        if (onScriptCreated) {
            onScriptCreated(target);
        }
    } else {
        if (onSceneCreated) {
            onSceneCreated(target);
        }
    }
    if (onConfirm) {
        onConfirm();
    }
}

size_t AddPage::CaretFromMouse(float mouseX, const TextEditState& state, const Rect& field,
                               float scrollX, int pixelSize) const {
    const float padX = S(10.0f);
    const float local = mouseX - (field.x + padX) + scrollX;
    if (local <= 0.0f) {
        return 0;
    }
    size_t index = 0;
    size_t best = 0;
    float bestDistance = local;
    while (index < state.text.size()) {
        const size_t next = Utf8NextIndex(state.text, index);
        const float width = fonts_.MeasurePrefix(state.text, next, kFaceRegular, pixelSize);
        const float distance = std::fabs(local - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    return best;
}

void AddPage::UpdatePathScroll() {
    const int px = Px(13.0f);
    const float padX = S(10.0f);
    const float available = std::max(0.0f, layout_.pathBar.w - padX * 2.0f);
    const float caretX = fonts_.MeasurePrefix(pathEdit_.text, pathEdit_.caret, kFaceRegular, px);
    if (caretX - pathScrollX_ > available) {
        pathScrollX_ = caretX - available;
    } else if (caretX - pathScrollX_ < 0.0f) {
        pathScrollX_ = caretX;
    }
    const float total = fonts_.Measure(pathEdit_.text, kFaceRegular, px);
    pathScrollX_ = std::clamp(pathScrollX_, 0.0f, std::max(0.0f, total - available));
}

void AddPage::UpdateNameScroll() {
    const int px = Px(14.0f);
    const float padX = S(10.0f);
    const float available = std::max(0.0f, layout_.nameField.w - padX * 2.0f);
    const float caretX = fonts_.MeasurePrefix(name_.text, name_.caret, kFaceRegular, px);
    if (caretX - nameScrollX_ > available) {
        nameScrollX_ = caretX - available;
    } else if (caretX - nameScrollX_ < 0.0f) {
        nameScrollX_ = caretX;
    }
    const float total = fonts_.Measure(name_.text, kFaceRegular, px);
    nameScrollX_ = std::clamp(nameScrollX_, 0.0f, std::max(0.0f, total - available));
}

float AddPage::MaxScroll() const {
    const float pad = S(6.0f);
    const float rowHeight = S(kFolderRowHeight);
    const float visible = std::max(0.0f, layout_.explorer.h - pad * 2.0f);
    const float content = rowHeight * static_cast<float>(rows_.size());
    return std::max(0.0f, content - visible);
}

void AddPage::ClampScroll() { scroll_ = std::clamp(scroll_, 0.0f, MaxScroll()); }

void AddPage::EnsureRowVisible(int rowIndex) {
    if (rowIndex < 0) {
        return;
    }
    const float pad = S(6.0f);
    const float rowHeight = S(kFolderRowHeight);
    const float visible = std::max(0.0f, layout_.explorer.h - pad * 2.0f);
    const float top = rowHeight * static_cast<float>(rowIndex);
    const float bottom = top + rowHeight;
    if (top < scroll_) {
        scroll_ = top;
    } else if (bottom > scroll_ + visible) {
        scroll_ = bottom - visible;
    }
    ClampScroll();
}

void AddPage::RefreshTree(const std::filesystem::path& keepSelected, bool preserveExpanded) {
    cache_.clear();
    if (!preserveExpanded) {
        expanded_.clear();
    }
    std::error_code ec;
    rootValid_ = !root_.empty() && std::filesystem::is_directory(root_, ec);
    std::filesystem::path target = keepSelected;
    if (!rootValid_) {
        selectedPath_.clear();
        rows_.clear();
        scroll_ = 0.0f;
        pathEdit_.text.clear();
        return;
    }
    rootName_ = platform::PathToUtf8(root_.filename());
    if (rootName_.empty()) {
        rootName_ = platform::PathToUtf8(root_);
    }
    expanded_.insert(root_.wstring());
    EnsureDirectoryLoaded(root_);
    if (target.empty() || !PathIsInsideOrEqualIgnoringCase(target, root_) ||
        !std::filesystem::is_directory(target, ec)) {
        target = root_;
    }
    SelectFolderPath(target);
}

void AddPage::ClearInlineEdit() { inlineEdit_ = InlineEditState{}; }

void AddPage::CancelInlineEdit() {
    const bool hadPending = inlineEdit_.kind == InlineEditKind::NewFile ||
                            inlineEdit_.kind == InlineEditKind::NewFolder;
    ClearInlineEdit();
    if (hadPending) {
        RebuildRows();
    } else {
        RebuildRows();
    }
    const int row = FindRow(selectedPath_.wstring());
    if (row >= 0) {
        EnsureRowVisible(row);
    }
}

bool AddPage::StartInlineNew(InlineEditKind kind) {
    if (!rootValid_) {
        return false;
    }
    const std::filesystem::path target =
        selectedPath_.empty() ? root_ : selectedPath_.lexically_normal();
    std::error_code ec;
    if (!std::filesystem::is_directory(target, ec)) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = kind;
    inlineEdit_.targetPath = target;
    inlineEdit_.text.clear();
    inlineEdit_.SetCaret(0);
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    expanded_.insert(target.wstring());
    EnsureDirectoryLoaded(target);
    RebuildRows();
    const int row = InlineEditRowIndex();
    if (row < 0) {
        ClearInlineEdit();
        RebuildRows();
        return false;
    }
    EnsureRowVisible(row);
    lastClickKey_.clear();
    lastClickTime_ = -10000.0;
    return true;
}

bool AddPage::StartInlineRename() {
    if (!rootValid_ || selectedPath_.empty() || PathIsSame(selectedPath_, root_)) {
        return false;
    }
    const std::wstring key = selectedPath_.lexically_normal().wstring();
    const int row = FindRow(key);
    if (row < 0 || rows_[row].pendingCreate) {
        return false;
    }
    ClearInlineEdit();
    inlineEdit_.kind = InlineEditKind::Rename;
    inlineEdit_.targetPath = selectedPath_.lexically_normal();
    inlineEdit_.text = rows_[row].name;
    inlineEdit_.SelectAll();
    inlineEdit_.blinkStart = time_;
    inlineEdit_.mouseSelecting = false;
    EnsureRowVisible(row);
    return true;
}

void AddPage::UpdateInlineEditInput(const UiInput& input) {
    if (ContainsKey(input, GLFW_KEY_ESCAPE)) {
        CancelInlineEdit();
        return;
    }
    if (ContainsKey(input, GLFW_KEY_ENTER) || ContainsKey(input, GLFW_KEY_KP_ENTER)) {
        ConfirmInlineEdit(false);
        return;
    }
    const int row = InlineEditRowIndex();
    if (row >= 0) {
        const Rect field = InlineEditFieldRect(row);
        if (input.mousePressed) {
            if (field.contains(input.mouseX, input.mouseY)) {
                inlineEdit_.mouseSelecting = true;
                inlineEdit_.SetCaret(CaretFromMouse(input.mouseX, inlineEdit_, field, 0.0f,
                                                    Px(14.0f)));
                inlineEdit_.blinkStart = time_;
            } else {
                if (inlineEdit_.text.empty()) {
                    CancelInlineEdit();
                } else {
                    ConfirmInlineEdit(true);
                }
                return;
            }
        }
        if (input.mouseReleased) {
            inlineEdit_.mouseSelecting = false;
        }
    }
    const TextEditLimits limits{0, 120, false};
    bool edited = TextEditHandleKeys(inlineEdit_, input, limits);
    edited = TextEditHandleChars(inlineEdit_, input, limits) || edited;
    if (edited) {
        inlineEdit_.error.clear();
        inlineEdit_.blinkStart = time_;
    }
}

void AddPage::ConfirmInlineEdit(bool blur) {
    if (inlineEdit_.kind == InlineEditKind::None) {
        return;
    }
    auto fail = [&](const std::string& message) {
        if (blur) {
            CancelInlineEdit();
        } else {
            inlineEdit_.error = message;
        }
    };

    const InlineEditKind kind = inlineEdit_.kind;
    std::string error;
    if (!ValidateEntryName(inlineEdit_.text, error)) {
        fail(error);
        return;
    }
    std::error_code ec;
    if (kind == InlineEditKind::NewFile || kind == InlineEditKind::NewFolder) {
        const std::filesystem::path directory = inlineEdit_.targetPath;
        const std::filesystem::path target =
            directory / platform::PathFromUtf8(inlineEdit_.text);
        if (!std::filesystem::is_directory(directory, ec)) {
            fail("目标文件夹已不存在");
            return;
        }
        if (std::filesystem::exists(target, ec)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        if (kind == InlineEditKind::NewFolder) {
            if (!std::filesystem::create_directory(target, ec) || ec) {
                LogWarn("Failed to create folder '%s': %s",
                        platform::PathToUtf8(target).c_str(), ec.message().c_str());
                fail("创建文件夹失败（请检查权限）");
                return;
            }
            ClearInlineEdit();
            selectedPath_ = target.lexically_normal();
            cache_.clear();
            expanded_.insert(selectedPath_.wstring());
            expanded_.insert(directory.wstring());
            SelectFolderPath(selectedPath_);
            return;
        }
        {
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            if (!out) {
                LogWarn("Failed to create file '%s'", platform::PathToUtf8(target).c_str());
                fail("创建文件失败（请检查权限）");
                return;
            }
        }
        ClearInlineEdit();
        expanded_.insert(directory.wstring());
        RefreshTree(directory, true);
        return;
    }
    if (kind == InlineEditKind::Rename) {
        const std::filesystem::path oldPath = inlineEdit_.targetPath;
        const std::filesystem::path target =
            oldPath.parent_path() / platform::PathFromUtf8(inlineEdit_.text);
        if (PathIsSame(oldPath, target)) {
            ClearInlineEdit();
            const int row = FindRow(selectedPath_.wstring());
            if (row >= 0) {
                EnsureRowVisible(row);
            }
            return;
        }
        if (!std::filesystem::exists(oldPath, ec)) {
            fail("原文件夹已不存在");
            return;
        }
        if (std::filesystem::exists(target, ec)) {
            fail("同名文件或文件夹已存在");
            return;
        }
        std::filesystem::rename(oldPath, target, ec);
        if (ec) {
            LogWarn("Failed to rename '%s' to '%s': %s",
                    platform::PathToUtf8(oldPath).c_str(),
                    platform::PathToUtf8(target).c_str(), ec.message().c_str());
            fail("重命名失败（请检查权限或名称冲突）");
            return;
        }
        const std::filesystem::path newSelected =
            TranslatePathPrefix(selectedPath_, oldPath, target.lexically_normal());
        ClearInlineEdit();
        RefreshTree(newSelected, true);
        return;
    }
}
