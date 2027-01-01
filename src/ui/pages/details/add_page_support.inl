// Add-page constants, name validation, script template, and path helpers.
namespace {

constexpr int kFaceRegular = 0;
constexpr int kFaceBold = 1;

constexpr float kTypeCardWidth = 148.0f;
constexpr float kTypeCardHeight = 136.0f;
constexpr float kTypeCardGap = 12.0f;
constexpr float kFolderRowHeight = 28.0f;
constexpr int kTypeCount = 3;
constexpr int kTypeScript = 1;
constexpr int kTypeMaterial = 2;
constexpr int kActionCount = static_cast<int>(AddExplorerAction::Count);
constexpr const wchar_t* kPendingEntryKey = L"\x0001add-inline-entry";

bool ContainsKey(const UiInput& input, int key) {
    return std::find(input.keys.begin(), input.keys.end(), key) != input.keys.end();
}

std::string TrimSpaces(const std::string& text) {
    size_t begin = 0;
    size_t end = text.size();
    auto isSpace = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (begin < end && isSpace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && isSpace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::filesystem::path NormalizeRoot(const std::filesystem::path& root) {
    if (root.empty()) {
        return {};
    }
    std::filesystem::path normalized = root.lexically_normal();
    while (!normalized.has_filename() && normalized.has_parent_path() &&
           normalized != normalized.root_path()) {
        normalized = normalized.parent_path();
    }
    return normalized;
}

const char* TypeLabel(int index) {
    switch (index) {
    case 0:
        return "场景";
    case 1:
        return "脚本";
    case kTypeMaterial:
        return "材质";
    default:
        return "";
    }
}

const char* DefaultNameForType(int index) {
    switch (index) {
    case 0:
        return Tr("新场景");
    case 1:
        return Tr("新脚本");
    case kTypeMaterial:
        return Tr("新材质");
    default:
        return "";
    }
}

bool IsValidScriptClassName(const std::string& name) {
    if (name.empty()) {
        return false;
    }
    for (size_t i = 0; i < name.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        const bool first = i == 0;
        const bool asciiOk =
            first ? (std::isalpha(c) != 0 || c == '_')
                  : (std::isalnum(c) != 0 || c == '_');
        // Match the scripting tokenizer: bytes >= 0x80 are UTF-8 identifier
        // bytes, so names such as “新脚本” / “旋转器” are allowed.
        if (!asciiOk && c < 0x80) {
            return false;
        }
    }
    return true;
}

std::string BuildScriptTemplate(const std::string& className) {
    return "class " + className + " : public IE::Component {\n" +
           "public:\n" +
           "    void Start() {\n" +
           "\n" +
           "    }\n" +
           "\n" +
           "    void Update() {\n" +
           "\n" +
           "    }\n" +
           "\n" +
           "    void Destroy() {\n" +
           "\n" +
           "    }\n" +
           "}\n";
}

const char* ExplorerActionLabel(AddExplorerAction action) {
    switch (action) {
    case AddExplorerAction::NewFile:
        return "新建文件";
    case AddExplorerAction::NewFolder:
        return "新建文件夹";
    case AddExplorerAction::Copy:
        return "复制";
    case AddExplorerAction::Cut:
        return "剪切";
    case AddExplorerAction::Paste:
        return "粘贴";
    case AddExplorerAction::Rename:
        return "重命名";
    case AddExplorerAction::Delete:
        return "删除";
    case AddExplorerAction::Refresh:
        return "刷新";
    case AddExplorerAction::Count:
        break;
    }
    return "";
}

const char* ExplorerActionShortcut(AddExplorerAction action) {
    switch (action) {
    case AddExplorerAction::NewFile:
        return "Ctrl+Alt+N";
    case AddExplorerAction::NewFolder:
        return "Ctrl+Alt+M";
    case AddExplorerAction::Copy:
        return "Ctrl+C";
    case AddExplorerAction::Cut:
        return "Ctrl+X";
    case AddExplorerAction::Paste:
        return "Ctrl+V";
    case AddExplorerAction::Rename:
        return "F2";
    case AddExplorerAction::Delete:
        return "Delete";
    case AddExplorerAction::Refresh:
        return "";
    case AddExplorerAction::Count:
        break;
    }
    return "";
}

bool ActionHasSeparatorAfter(int index) {
    return index == static_cast<int>(AddExplorerAction::NewFolder) ||
           index == static_cast<int>(AddExplorerAction::Paste) ||
           index == static_cast<int>(AddExplorerAction::Delete);
}

bool ValidateEntryName(const std::string& name, std::string& error) {
    if (name.empty()) {
        error = "名称不能为空";
        return false;
    }
    if (name == "." || name == "..") {
        error = "名称无效";
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            error = "名称包含无效字符";
            return false;
        }
    }
    if (name.back() == ' ' || name.back() == '.') {
        error = "名称不能以空格或点结尾";
        return false;
    }
    const std::wstring wide = platform::Utf8ToWide(name);
    if (wide.empty()) {
        error = "名称无效";
        return false;
    }
    if (wide.size() > 255) {
        error = "名称过长";
        return false;
    }
    const size_t dot = name.find('.');
    const std::string base = ToLowerAscii(name.substr(0, dot));
    static const char* kReservedNames[] = {"con",  "prn",  "aux",  "nul",  "com1", "com2",
                                           "com3", "com4", "com5", "com6", "com7", "com8",
                                           "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5",
                                           "lpt6", "lpt7", "lpt8", "lpt9"};
    for (const char* reserved : kReservedNames) {
        if (base == reserved) {
            error = "该名称为系统保留名称";
            return false;
        }
    }
    error.clear();
    return true;
}

bool SamePathIgnoringCase(const std::filesystem::path& a, const std::filesystem::path& b) {
    return _wcsicmp(a.wstring().c_str(), b.wstring().c_str()) == 0;
}

bool PathIsSame(const std::filesystem::path& a, const std::filesystem::path& b) {
    return SamePathIgnoringCase(a.lexically_normal(), b.lexically_normal());
}

bool PathIsInsideOrEqualIgnoringCase(const std::filesystem::path& candidate,
                                     const std::filesystem::path& directory) {
    const std::wstring candidateKey = candidate.lexically_normal().wstring();
    const std::wstring directoryKey = directory.lexically_normal().wstring();
    if (PathIsSame(candidate, directory)) {
        return true;
    }
    std::wstring prefix = directoryKey;
    prefix.push_back(std::filesystem::path::preferred_separator);
    if (candidateKey.size() <= prefix.size()) {
        return false;
    }
    return _wcsnicmp(candidateKey.c_str(), prefix.c_str(), prefix.size()) == 0;
}

std::filesystem::path TranslatePathPrefix(const std::filesystem::path& path,
                                          const std::filesystem::path& oldPrefix,
                                          const std::filesystem::path& newPrefix) {
    if (PathIsSame(path, oldPrefix)) {
        return newPrefix;
    }
    const std::wstring key = path.lexically_normal().wstring();
    const std::wstring oldKey = oldPrefix.lexically_normal().wstring();
    const std::wstring newKey = newPrefix.lexically_normal().wstring();
    std::wstring prefix = oldKey;
    prefix.push_back(std::filesystem::path::preferred_separator);
    if (key.size() > prefix.size() && _wcsnicmp(key.c_str(), prefix.c_str(), prefix.size()) == 0) {
        return std::filesystem::path(newKey + key.substr(oldKey.size()));
    }
    return path;
}

std::filesystem::path UniqueCopyTarget(const std::filesystem::path& source,
                                       const std::filesystem::path& directory) {
    std::error_code ec;
    const std::filesystem::path direct = directory / source.filename();
    if (!std::filesystem::exists(direct, ec)) {
        return direct;
    }
    const bool isDirectory = std::filesystem::is_directory(source, ec);
    const std::filesystem::path stem = source.stem();
    const std::filesystem::path extension = source.extension();
    for (int index = 2; index < 1000; ++index) {
        std::filesystem::path name;
        if (isDirectory) {
            name = source.filename().wstring() + L" (" + std::to_wstring(index) + L")";
        } else {
            name = stem.wstring() + L" (" + std::to_wstring(index) + L")" +
                   extension.wstring();
        }
        const std::filesystem::path candidate = directory / name;
        if (!std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    return {};
}

} // namespace
