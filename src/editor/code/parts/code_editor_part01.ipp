namespace {

constexpr float kTabBarHeight = 34.0f;
constexpr float kStatusBarHeight = 23.0f;
constexpr float kTextPadLeft = 8.0f;
constexpr float kTextPadTop = 6.0f;
constexpr float kFindBarHeight = 42.0f;
constexpr float kReplaceBarHeight = 76.0f;
constexpr size_t kMaxUndoStates = 200;
constexpr size_t kMaxFileBytes = 4 * 1024 * 1024;
constexpr float kGotoErrorExtra = 20.0f;
constexpr int kCompletionVisibleRows = 9;
constexpr float kCompletionRowHeight = 24.0f;
constexpr float kCompletionPadding = 4.0f;

constexpr int kRegularFace = FontAtlas::kFaceRegular;
constexpr int kFaceBold = FontAtlas::kFaceBold;
constexpr int kMonoFace = FontAtlas::kFaceMono;

bool IsAsciiAlpha(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool IsAsciiDigit(unsigned char c) { return c >= '0' && c <= '9'; }

bool IsIdentStart(unsigned char c) { return IsAsciiAlpha(c) || c == '_'; }
bool IsIdentChar(unsigned char c) { return IsAsciiAlpha(c) || IsAsciiDigit(c) || c == '_'; }
bool IsWordChar(unsigned char c) {
    return IsIdentChar(c) || static_cast<unsigned char>(c) >= 0x80;
}

bool IsHexDigit(unsigned char c) {
    return IsAsciiDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

std::string PathKey(const std::filesystem::path& path) {
    std::string key = platform::PathToUtf8(path.lexically_normal());
    std::replace(key.begin(), key.end(), '/', '\\');
    return ToLowerAscii(key);
}

// Case-insensitive, separator-normalised path key used to tell whether a tab
// lives inside a renamed / deleted file or directory.
std::wstring NormalizePathKey(const std::filesystem::path& path) {
    std::wstring key = path.lexically_normal().wstring();
    for (wchar_t& c : key) {
        if (c == L'/') {
            c = L'\\';
        }
    }
    while (key.size() > 1 && key.back() == L'\\' &&
           !(key.size() == 3 && key[1] == L':')) {
        key.pop_back();
    }
    return key;
}

bool PathKeyIsInsideOrEqual(const std::wstring& key, const std::wstring& rootKey) {
    if (key.size() < rootKey.size() || rootKey.empty()) {
        return false;
    }
    if (_wcsnicmp(key.c_str(), rootKey.c_str(), rootKey.size()) != 0) {
        return false;
    }
    if (key.size() == rootKey.size()) {
        return true;
    }
    return rootKey.back() == L'\\' || key[rootKey.size()] == L'\\';
}

// Replaces the `oldKey` prefix with `newKey`, keeping the rest of the path.
std::wstring RewritePathKey(const std::wstring& key, const std::wstring& oldKey,
                            const std::wstring& newKey) {
    if (key.size() == oldKey.size()) {
        return newKey;
    }
    std::wstring suffix = key.substr(oldKey.size());
    if (suffix.empty()) {
        return newKey;
    }
    if (suffix.front() == L'\\') {
        return newKey + suffix;
    }
    return newKey + L"\\" + suffix;
}

struct FileIdentity {
    uint64_t volume = 0;
    uint64_t index = 0;
};

// Reads the Win32 file identity (volume serial + 64-bit file index). Returns
// false when the file no longer exists or cannot be opened.
bool QueryFileIdentity(const std::filesystem::path& path, FileIdentity& out) {
    HANDLE handle = CreateFileW(path.c_str(), 0,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info) != 0;
    CloseHandle(handle);
    if (!ok) {
        return false;
    }
    out.volume = info.dwVolumeSerialNumber;
    out.index = (static_cast<uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    return true;
}

// Looks for a regular file with the given identity under `root`. Used when a
// tab's path vanished: if the file still exists somewhere under the project
// it was renamed, so the tab can follow it instead of being closed.
bool FindFileByIdentity(const std::filesystem::path& root, const FileIdentity& identity,
                        std::filesystem::path& out) {
    if ((identity.volume == 0 && identity.index == 0) || root.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) {
        return false;
    }
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code entryEc;
        if (!it->is_regular_file(entryEc)) {
            continue;
        }
        FileIdentity candidate;
        if (QueryFileIdentity(it->path(), candidate) && candidate.volume == identity.volume &&
            candidate.index == identity.index) {
            out = it->path();
            return true;
        }
    }
    return false;
}

// Binary files are never decoded as text: opening one shows a placeholder.
// A NUL byte is the strongest hint, with a control-character fallback for
// formats that avoid NULs in their header, plus well-known binary extensions.
bool LooksLikeBinaryFile(const std::filesystem::path& path, const std::string& data) {
    static const std::unordered_set<std::string> binaryExtensions = {
        ".png",  ".jpg",  ".jpeg", ".gif",  ".bmp",  ".ico",  ".webp", ".dds",  ".tga",
        ".exr",  ".psd",  ".exe",  ".dll",  ".pdb",  ".so",   ".dylib", ".zip",  ".7z",
        ".rar",  ".gz",   ".tgz",  ".bz2",  ".xz",   ".pdf",  ".doc",  ".docx", ".xls",
        ".xlsx", ".ppt",  ".pptx", ".mp3",  ".wav",  ".ogg",  ".flac", ".mp4",  ".avi",
        ".mkv",  ".mov",  ".webm", ".ttf",  ".otf",  ".woff", ".woff2", ".class", ".jar",
    };
    const std::string extension = ToLowerAscii(platform::PathToUtf8(path.extension()));
    if (binaryExtensions.count(extension) != 0) {
        return true;
    }
    const size_t limit = std::min<size_t>(data.size(), 8192);
    size_t controlCount = 0;
    for (size_t i = 0; i < limit; ++i) {
        const unsigned char c = static_cast<unsigned char>(data[i]);
        if (c == 0) {
            return true;
        }
        if (c < 0x20 && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\v') {
            ++controlCount;
        }
    }
    // A few stray control characters are still fine inside a text file; a
    // dense block of them means the payload is a binary format.
    return limit > 0 && controlCount * 100 > limit;
}

// Builds the part of a tab title shown when several tabs share a file name:
// the file name plus `depth` ancestor directory names ("src/main.cpp",
// "a/src/main.cpp", ...).
std::string TabTitleWithAncestors(const std::filesystem::path& path, int depth) {
    std::string title = platform::PathToUtf8(path.filename());
    if (title.empty()) {
        title = platform::PathToUtf8(path);
    }
    std::filesystem::path parent = path.parent_path();
    for (int i = 0; i < depth && !parent.empty(); ++i) {
        std::string part = platform::PathToUtf8(parent.filename());
        const bool atRoot = part.empty();
        if (atRoot) {
            part = platform::PathToUtf8(parent.root_name());
        }
        if (part.empty()) {
            break;
        }
        title = part + "/" + title;
        if (atRoot) {
            break;
        }
        parent = parent.parent_path();
    }
    return title;
}

// Number of ancestor directory names available for disambiguation (the drive
// root counts as one more name so "C:/..." and "D:/..." can be told apart).
int TabTitleAncestorLimit(const std::filesystem::path& path) {
    int limit = 0;
    std::filesystem::path parent = path.parent_path();
    while (!parent.empty()) {
        ++limit;
        if (parent.filename().empty()) {
            break; // root reached: its root_name (e.g. "C:") was counted
        }
        parent = parent.parent_path();
    }
    return limit;
}

void AddToken(std::vector<CodeToken>& tokens, size_t start, size_t end, CodeTokenKind kind) {
    if (end <= start) {
        return;
    }
    if (!tokens.empty() && tokens.back().kind == kind && tokens.back().end == start) {
        tokens.back().end = end;
        return;
    }
    tokens.push_back({start, end, kind});
}

void FillGaps(std::vector<CodeToken>& tokens, size_t length) {
    std::vector<CodeToken> filled;
    size_t cursor = 0;
    for (const CodeToken& token : tokens) {
        if (token.start > cursor) {
            AddToken(filled, cursor, token.start, CodeTokenKind::Text);
        }
        const size_t start = std::max(cursor, token.start);
        if (token.end > start) {
            AddToken(filled, start, token.end, token.kind);
            cursor = token.end;
        }
    }
    if (cursor < length) {
        AddToken(filled, cursor, length, CodeTokenKind::Text);
    }
    tokens.swap(filled);
}

bool StartsWithAt(std::string_view line, size_t at, const char* prefix) {
    const size_t length = std::strlen(prefix);
    return at + length <= line.size() && line.compare(at, length, prefix) == 0;
}

const std::unordered_set<std::string>& CppKeywords() {
    static const std::unordered_set<std::string> words = {
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool",
        "break", "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl",
        "concept", "const", "consteval", "constexpr", "constinit", "const_cast", "continue",
        "co_await", "co_return", "co_yield", "decltype", "default", "delete", "do", "double",
        "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for",
        "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept",
        "not", "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected", "public",
        "register", "reinterpret_cast", "requires", "return", "short", "signed", "sizeof",
        "static", "static_assert", "static_cast", "struct", "switch", "template", "this",
        "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "union",
        "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
    };
    return words;
}

const std::unordered_set<std::string>& CppTypes() {
    static const std::unordered_set<std::string> words = {
        "size_t", "ptrdiff_t", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t",
        "uint32_t", "uint64_t", "string", "vector", "map", "set", "unique_ptr", "shared_ptr",
        "optional", "filesystem", "std", "json", "Mat4", "Vec2", "Vec3", "Rect", "Color",
    };
    return words;
}

const std::unordered_set<std::string>& PythonKeywords() {
    static const std::unordered_set<std::string> words = {
        "False", "None", "True", "and", "as", "assert", "async", "await", "break", "class",
        "continue", "def", "del", "elif", "else", "except", "finally", "for", "from", "global",
        "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return",
        "try", "while", "with", "yield", "match", "case",
    };
    return words;
}

const std::unordered_set<std::string>& PythonTypes() {
    static const std::unordered_set<std::string> words = {
        "int", "float", "str", "bool", "list", "dict", "set", "tuple", "bytes", "object",
        "Exception", "ValueError", "TypeError", "RuntimeError", "Any", "Optional",
    };
    return words;
}

const std::unordered_set<std::string>& JsKeywords() {
    static const std::unordered_set<std::string> words = {
        "async", "await", "break", "case", "catch", "class", "const", "continue", "debugger",
        "default", "delete", "do", "else", "export", "extends", "false", "finally", "for",
        "from", "function", "get", "if", "import", "in", "instanceof", "let", "new", "null",
        "of", "return", "set", "static", "super", "switch", "this", "throw", "true", "try",
        "typeof", "undefined", "var", "void", "while", "with", "yield", "interface", "type",
        "enum", "implements", "private", "protected", "public", "readonly", "declare", "as",
        "namespace", "keyof", "unknown", "never", "any", "number", "string", "boolean",
    };
    return words;
}

const std::unordered_set<std::string>& CSharpKeywords() {
    static const std::unordered_set<std::string> words = {
        "abstract", "as", "async", "await", "base", "bool", "break", "byte", "case", "catch",
        "char", "checked", "class", "const", "continue", "decimal", "default", "delegate", "do",
        "double", "else", "enum", "event", "explicit", "extern", "false", "finally", "fixed",
        "float", "for", "foreach", "get", "goto", "if", "implicit", "in", "int", "interface",
        "internal", "is", "lock", "long", "namespace", "new", "null", "object", "operator", "out",
        "override", "params", "private", "protected", "public", "readonly", "record", "ref",
        "return", "sbyte", "sealed", "set", "short", "sizeof", "stackalloc", "static", "string",
        "struct", "switch", "this", "throw", "true", "try", "typeof", "uint", "ulong", "unchecked",
        "unsafe", "ushort", "using", "var", "virtual", "void", "volatile", "while", "yield",
    };
    return words;
}

const std::unordered_set<std::string>& CssKeywords() {
    static const std::unordered_set<std::string> words = {
        "important", "inherit", "initial", "unset", "none", "auto", "flex", "grid", "block",
        "inline", "relative", "absolute", "fixed", "sticky", "center", "solid", "transparent",
    };
    return words;
}

const std::unordered_set<std::string>& SqlKeywords() {
    static const std::unordered_set<std::string> words = {
        "select", "from", "where", "insert", "into", "values", "update", "set", "delete", "create",
        "table", "drop", "alter", "add", "primary", "key", "foreign", "references", "index", "on",
        "join", "left", "right", "inner", "outer", "full", "as", "and", "or", "not", "null", "is",
        "in", "like", "between", "order", "by", "group", "having", "limit", "offset", "distinct",
        "union", "all", "case", "when", "then", "else", "end", "exists", "default", "constraint",
        "unique", "check", "view", "database", "if", "begin", "commit", "rollback", "true", "false",
    };
    return words;
}

const std::unordered_set<std::string>& CmakeKeywords() {
    static const std::unordered_set<std::string> words = {
        "if", "elseif", "else", "endif", "foreach", "endforeach", "while", "endwhile", "function",
        "endfunction", "macro", "endmacro", "return", "break", "continue", "set", "unset", "option",
        "project", "cmake_minimum_required", "add_executable", "add_library", "add_subdirectory",
        "target_include_directories", "target_compile_definitions", "target_compile_options",
        "target_link_libraries", "target_link_options", "target_sources", "find_package",
        "find_program", "include", "message", "install", "configure_file", "file", "string",
        "list", "math", "and", "or", "not", "exists", "defined", "STREQUAL", "EQUAL", "LESS",
        "GREATER", "MATCHES", "ON", "OFF", "TRUE", "FALSE", "REQUIRED", "PRIVATE", "PUBLIC",
        "INTERFACE", "WIN32", "STATIC", "SHARED", "MODULE",
    };
    return words;
}

const std::unordered_set<std::string>& YamlKeywords() {
    static const std::unordered_set<std::string> words = {
        "true", "false", "null", "yes", "no", "on", "off", "True", "False", "Null", "~",
    };
    return words;
}

const std::unordered_set<std::string>& BatchKeywords() {
    static const std::unordered_set<std::string> words = {
        "echo", "echo.", "set", "setlocal", "endlocal", "if", "else", "for", "in", "do", "goto",
        "call", "exit", "cd", "chdir", "dir", "copy", "move", "del", "erase", "mkdir", "md",
        "rmdir", "rd", "start", "pause", "not", "exist", "defined", "enabledelayedexpansion",
        "shift", "type", "findstr", "pushd", "popd", "rem",
    };
    return words;
}

std::vector<CodeToken> TokenizeMarkdownLine(std::string_view line, bool& inFence) {
    std::vector<CodeToken> tokens;
    size_t first = 0;
    while (first < line.size() && (line[first] == ' ' || line[first] == '\t')) {
        ++first;
    }
    std::string_view trimmed = line.substr(first);
    if (inFence) {
        AddToken(tokens, 0, line.size(), CodeTokenKind::String);
        if (trimmed.rfind("```", 0) == 0 || trimmed.rfind("~~~", 0) == 0) {
            inFence = false;
        }
        return tokens;
    }
    if (trimmed.rfind("```", 0) == 0 || trimmed.rfind("~~~", 0) == 0) {
        inFence = true;
        AddToken(tokens, 0, line.size(), CodeTokenKind::String);
        return tokens;
    }
    if (!trimmed.empty() && trimmed[0] == '#') {
        size_t hashes = 0;
        while (hashes < trimmed.size() && trimmed[hashes] == '#') {
            ++hashes;
        }
        if (hashes < trimmed.size() && (trimmed[hashes] == ' ' || trimmed[hashes] == '\t')) {
            AddToken(tokens, 0, line.size(), CodeTokenKind::Heading);
            return tokens;
        }
    }
    if (!trimmed.empty() && trimmed[0] == '>') {
        AddToken(tokens, 0, line.size(), CodeTokenKind::Comment);
        return tokens;
    }
    size_t i = 0;
    if (first > 0) {
        AddToken(tokens, 0, first, CodeTokenKind::Text);
        i = first;
    }
    if (i < line.size() && (line[i] == '-' || line[i] == '*' || line[i] == '+') &&
        i + 1 < line.size() && line[i + 1] == ' ') {
        AddToken(tokens, i, i + 1, CodeTokenKind::Punctuation);
        i += 2;
    } else if (i < line.size() && IsAsciiDigit(static_cast<unsigned char>(line[i]))) {
        size_t j = i;
        while (j < line.size() && IsAsciiDigit(static_cast<unsigned char>(line[j]))) {
            ++j;
        }
        if (j < line.size() && (line[j] == '.' || line[j] == ')')) {
            AddToken(tokens, i, j, CodeTokenKind::Number);
            i = j;
        }
    }
    while (i < line.size()) {
        if (line[i] == '`') {
            const size_t close = line.find('`', i + 1);
            const size_t end = close == std::string_view::npos ? line.size() : close + 1;
            AddToken(tokens, i, end, CodeTokenKind::String);
            i = end;
        } else if (line[i] == '!' && i + 1 < line.size() && line[i + 1] == '[') {
            const size_t close = line.find("](", i + 2);
            const size_t paren = close == std::string_view::npos
                                     ? std::string_view::npos
                                     : line.find(')', close + 2);
            if (close != std::string_view::npos && paren != std::string_view::npos) {
                AddToken(tokens, i, paren + 1, CodeTokenKind::Link);
                i = paren + 1;
            } else {
                ++i;
            }
        } else if (line[i] == '[') {
            const size_t close = line.find("](", i + 1);
            const size_t paren = close == std::string_view::npos
                                     ? std::string_view::npos
                                     : line.find(')', close + 2);
            if (close != std::string_view::npos && paren != std::string_view::npos) {
                AddToken(tokens, i, paren + 1, CodeTokenKind::Link);
                i = paren + 1;
            } else {
                ++i;
            }
        } else if (line[i] == '*' || line[i] == '_' || line[i] == '~') {
            size_t j = i;
            const char marker = line[i];
            while (j < line.size() && line[j] == marker) {
                ++j;
            }
            AddToken(tokens, i, j, CodeTokenKind::Punctuation);
            i = j;
        } else {
            size_t j = i + 1;
            while (j < line.size() && line[j] != '`' && line[j] != '[' && line[j] != '*' &&
                   line[j] != '_' && line[j] != '~' && line[j] != '!') {
                ++j;
            }
            AddToken(tokens, i, j, CodeTokenKind::Text);
            i = j;
        }
    }
    FillGaps(tokens, line.size());
    return tokens;
}

std::vector<CodeToken> TokenizeHtmlLine(std::string_view line, bool& inBlockComment) {
    std::vector<CodeToken> tokens;
    size_t i = 0;
    while (i < line.size()) {
        if (inBlockComment) {
            const size_t close = line.find("-->", i);
            if (close == std::string_view::npos) {
                AddToken(tokens, i, line.size(), CodeTokenKind::Comment);
                i = line.size();
            } else {
                AddToken(tokens, i, close + 3, CodeTokenKind::Comment);
                i = close + 3;
                inBlockComment = false;
            }
            continue;
        }
        if (StartsWithAt(line, i, "<!--")) {
            inBlockComment = true;
            const size_t close = line.find("-->", i + 4);
            if (close == std::string_view::npos) {
                AddToken(tokens, i, line.size(), CodeTokenKind::Comment);
                i = line.size();
            } else {
                AddToken(tokens, i, close + 3, CodeTokenKind::Comment);
                i = close + 3;
                inBlockComment = false;
            }
            continue;
        }
        if (line[i] == '<') {
            AddToken(tokens, i, i + 1, CodeTokenKind::Punctuation);
            ++i;
            if (i < line.size() && (line[i] == '/' || line[i] == '!' || line[i] == '?')) {
                AddToken(tokens, i, i + 1, CodeTokenKind::Punctuation);
                ++i;
            }
            const size_t nameStart = i;
            while (i < line.size() && (IsIdentChar(static_cast<unsigned char>(line[i])) ||
                                       line[i] == '-' || line[i] == ':')) {
                ++i;
            }
            AddToken(tokens, nameStart, i, CodeTokenKind::Tag);
            while (i < line.size() && line[i] != '>') {
                if (line[i] == '"' || line[i] == '\'') {
                    const char quote = line[i];
                    size_t j = i + 1;
                    while (j < line.size() && line[j] != quote) {
                        if (line[j] == '\\' && j + 1 < line.size()) {
                            ++j;
                        }
                        ++j;
                    }
                    AddToken(tokens, i, std::min(line.size(), j + 1), CodeTokenKind::String);
                    i = std::min(line.size(), j + 1);
                } else if (IsIdentStart(static_cast<unsigned char>(line[i]))) {
                    size_t j = i + 1;
                    while (j < line.size() && (IsIdentChar(static_cast<unsigned char>(line[j])) ||
                                               line[j] == '-' || line[j] == ':')) {
                        ++j;
                    }
                    AddToken(tokens, i, j, CodeTokenKind::Attribute);
                    i = j;
                } else if (line[i] == '=' || line[i] == '/' || line[i] == '>') {
                    AddToken(tokens, i, i + 1, CodeTokenKind::Punctuation);
                    ++i;
                } else {
                    size_t j = i + 1;
                    while (j < line.size() && line[j] != '>' && line[j] != '"' &&
                           line[j] != '\'' && !IsIdentStart(static_cast<unsigned char>(line[j]))) {
                        ++j;
                    }
                    AddToken(tokens, i, j, CodeTokenKind::Text);
                    i = j;
                }
            }
            if (i < line.size()) {
                AddToken(tokens, i, i + 1, CodeTokenKind::Punctuation);
                ++i;
            }
        } else {
            size_t j = i + 1;
            while (j < line.size() && line[j] != '<') {
                ++j;
            }
            AddToken(tokens, i, j, CodeTokenKind::Text);
            i = j;
        }
    }
    FillGaps(tokens, line.size());
    return tokens;
}

std::vector<CodeToken> TokenizeJsonLine(std::string_view line) {
    std::vector<CodeToken> tokens;
    size_t i = 0;
    while (i < line.size()) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (c == '"') {
            size_t j = i + 1;
            while (j < line.size() && line[j] != '"') {
                if (line[j] == '\\' && j + 1 < line.size()) {
                    ++j;
                }
                ++j;
            }
            const size_t end = std::min(line.size(), j + 1);
            size_t k = end;
            while (k < line.size() && (line[k] == ' ' || line[k] == '\t')) {
                ++k;
            }
            AddToken(tokens, i, end,
                     (k < line.size() && line[k] == ':') ? CodeTokenKind::Property
                                                         : CodeTokenKind::String);
            i = end;
        } else if (c == '-' || IsAsciiDigit(c)) {
            size_t j = i + 1;
            while (j < line.size() &&
                   (IsAsciiDigit(static_cast<unsigned char>(line[j])) || line[j] == '.' ||
                    line[j] == 'e' || line[j] == 'E' || line[j] == '+' || line[j] == '-')) {
                ++j;
            }
            AddToken(tokens, i, j, CodeTokenKind::Number);
            i = j;
        } else if (IsIdentStart(c)) {
            size_t j = i + 1;
            while (j < line.size() && IsIdentChar(static_cast<unsigned char>(line[j]))) {
                ++j;
            }
            const std::string word(line.substr(i, j - i));
            AddToken(tokens, i, j,
                     (word == "true" || word == "false" || word == "null") ? CodeTokenKind::Keyword
                                                                            : CodeTokenKind::Text);
            i = j;
        } else if (line[i] == '{' || line[i] == '}' || line[i] == '[' || line[i] == ']' ||
                   line[i] == ':' || line[i] == ',') {
            AddToken(tokens, i, i + 1, CodeTokenKind::Punctuation);
            ++i;
        } else {
            size_t j = i + 1;
            while (j < line.size() && line[j] != '"' && line[j] != '{' && line[j] != '}' &&
                   line[j] != '[' && line[j] != ']' && line[j] != ':' && line[j] != ',' &&
                   !IsAsciiDigit(static_cast<unsigned char>(line[j])) &&
                   !IsIdentStart(static_cast<unsigned char>(line[j]))) {
                ++j;
            }
            AddToken(tokens, i, j, CodeTokenKind::Text);
            i = j;
        }
    }
    FillGaps(tokens, line.size());
    return tokens;
}

std::vector<CodeToken> TokenizeIniLine(std::string_view line) {
    std::vector<CodeToken> tokens;
    size_t first = 0;
    while (first < line.size() && (line[first] == ' ' || line[first] == '\t')) {
        ++first;
    }
    if (first < line.size() && (line[first] == ';' || line[first] == '#')) {
        AddToken(tokens, 0, line.size(), CodeTokenKind::Comment);
        return tokens;
    }
    if (first < line.size() && line[first] == '[') {
        AddToken(tokens, 0, line.size(), CodeTokenKind::Heading);
        return tokens;
    }
    const size_t eq = line.find('=');
    if (eq != std::string_view::npos) {
        AddToken(tokens, 0, eq, CodeTokenKind::Property);
        const size_t valueStart = eq + 1;
        AddToken(tokens, eq, valueStart, CodeTokenKind::Punctuation);
        size_t i = valueStart;
        while (i < line.size()) {
            if (line[i] == ';' || line[i] == '#') {
                AddToken(tokens, i, line.size(), CodeTokenKind::Comment);
                break;
            }
            if (line[i] == '"' || line[i] == '\'') {
                const char quote = line[i];
                size_t j = i + 1;
                while (j < line.size() && line[j] != quote) {
                    if (line[j] == '\\' && j + 1 < line.size()) {
                        ++j;
                    }
                    ++j;
                }
                AddToken(tokens, i, std::min(line.size(), j + 1), CodeTokenKind::String);
                i = std::min(line.size(), j + 1);
            } else if (IsAsciiDigit(static_cast<unsigned char>(line[i]))) {
                size_t j = i + 1;
                while (j < line.size() &&
                       (IsAsciiDigit(static_cast<unsigned char>(line[j])) || line[j] == '.')) {
                    ++j;
                }
                AddToken(tokens, i, j, CodeTokenKind::Number);
                i = j;
            } else {
                size_t j = i + 1;
                while (j < line.size() && line[j] != ';' && line[j] != '#' && line[j] != '"' &&
                       line[j] != '\'' && !IsAsciiDigit(static_cast<unsigned char>(line[j]))) {
                    ++j;
                }
                AddToken(tokens, i, j, CodeTokenKind::Text);
                i = j;
            }
        }
    } else {
        AddToken(tokens, 0, line.size(), CodeTokenKind::Text);
    }
    FillGaps(tokens, line.size());
    return tokens;
}

std::vector<CodeToken> TokenizeCodeLike(std::string_view line, CodeLanguage language,
                                        bool& blockComment, bool& inFence) {
    std::vector<CodeToken> tokens;
    const bool isCpp = language == CodeLanguage::Cpp;
    const bool isPython = language == CodeLanguage::Python;
    const bool isJs = language == CodeLanguage::JavaScript;
    const bool isCSharp = language == CodeLanguage::CSharp;
    const bool isGlsl = language == CodeLanguage::GLSL;
    const bool isCss = language == CodeLanguage::Css;
    const bool isSql = language == CodeLanguage::Sql;
    const bool isCmake = language == CodeLanguage::CMake;
    const bool isYaml = language == CodeLanguage::Yaml;
    const bool isBatch = language == CodeLanguage::Batch;
    const bool isIni = language == CodeLanguage::Ini;

    const std::unordered_set<std::string>* keywords = nullptr;
    const std::unordered_set<std::string>* types = nullptr;
    const char* lineComment = "//";
    if (isCpp) {
        keywords = &CppKeywords();
        types = &CppTypes();
    } else if (isPython) {
        keywords = &PythonKeywords();
        types = &PythonTypes();
        lineComment = "#";
    } else if (isJs) {
        keywords = &JsKeywords();
        lineComment = "//";
    } else if (isCSharp) {
        keywords = &CSharpKeywords();
        lineComment = "//";
    } else if (isGlsl) {
        keywords = &CppKeywords();
        types = &CppTypes();
        lineComment = "//";
    } else if (isCss) {
        keywords = &CssKeywords();
        lineComment = nullptr;
    } else if (isSql) {
        keywords = &SqlKeywords();
        lineComment = "--";
    } else if (isCmake) {
        keywords = &CmakeKeywords();
        lineComment = "#";
    } else if (isYaml) {
        keywords = &YamlKeywords();
        lineComment = "#";
    } else if (isBatch) {
        keywords = &BatchKeywords();
        lineComment = "::";
    } else if (isIni) {
        return TokenizeIniLine(line);
    }

    auto lowerWord = [](std::string value) { return ToLowerAscii(std::move(value)); };
    const bool blockCommentSyntax = isCpp || isJs || isCSharp || isGlsl || isCss || isSql;
    const bool upperKeywords = isSql || isCmake;
    const bool propertyColon = isJs || isCss || isYaml;

    size_t i = 0;
    while (i < line.size()) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (blockComment) {
            const size_t close = line.find("*/", i);
            if (close == std::string_view::npos) {
                AddToken(tokens, i, line.size(), CodeTokenKind::Comment);
                i = line.size();
            } else {
                AddToken(tokens, i, close + 2, CodeTokenKind::Comment);
                i = close + 2;
                blockComment = false;
            }
            continue;
        }
        if (isPython && inFence) {
            // inFence doubles as Python's triple-quoted string state.
            const size_t close = line.find("\"\"\"", i);
            if (close == std::string_view::npos) {
                AddToken(tokens, i, line.size(), CodeTokenKind::String);
                i = line.size();
            } else {
                AddToken(tokens, i, close + 3, CodeTokenKind::String);
                i = close + 3;
                inFence = false;
            }
            continue;
        }
        if (isBatch && i == 0) {
            size_t first = 0;
            while (first < line.size() && (line[first] == ' ' || line[first] == '\t')) {
                ++first;
            }
            const std::string word =
                lowerWord(std::string(line.substr(first, std::min<size_t>(4, line.size() - first))));
            if (word == "rem " || word == "rem\t" || word == "rem" ||
                StartsWithAt(line, first, "::")) {
                AddToken(tokens, 0, line.size(), CodeTokenKind::Comment);
                return tokens;
            }
        }
        if (isYaml) {
            // A # starts a comment when it is at the start or preceded by space.
            if (line[i] == '#' && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '\t')) {
                AddToken(tokens, i, line.size(), CodeTokenKind::Comment);
                i = line.size();
                continue;
            }
        }
        if (lineComment != nullptr && StartsWithAt(line, i, lineComment)) {
            AddToken(tokens, i, line.size(), CodeTokenKind::Comment);
            i = line.size();
            continue;
        }
        if (blockCommentSyntax && StartsWithAt(line, i, "/*")) {
            blockComment = true;
            const size_t close = line.find("*/", i + 2);
            if (close == std::string_view::npos) {
                AddToken(tokens, i, line.size(), CodeTokenKind::Comment);
                i = line.size();
            } else {
                AddToken(tokens, i, close + 2, CodeTokenKind::Comment);
                i = close + 2;
                blockComment = false;
            }
            continue;
        }
        if (isPython && StartsWithAt(line, i, "\"\"\"")) {
            const size_t close = line.find("\"\"\"", i + 3);
            if (close == std::string_view::npos) {
                AddToken(tokens, i, line.size(), CodeTokenKind::String);
                i = line.size();
                inFence = true;
            } else {
                AddToken(tokens, i, close + 3, CodeTokenKind::String);
                i = close + 3;
            }
            continue;
        }
        if (c == '"' || c == '\'' || (isJs && c == '`') ||
            (isCSharp && i > 0 && line[i - 1] == '@' && c == '"')) {
            const char quote = static_cast<char>(c);
            size_t j = i + 1;
            while (j < line.size() && line[j] != quote) {
                if (line[j] == '\\' && j + 1 < line.size()) {
                    ++j;
                }
                ++j;
            }
            const size_t end = std::min(line.size(), j + 1);
            AddToken(tokens, i, end, CodeTokenKind::String);
            i = end;
            continue;
        }
        if (isCmake && line[i] == '$' && i + 1 < line.size() && line[i + 1] == '{') {
            const size_t close = line.find('}', i + 2);
            const size_t end = close == std::string_view::npos ? line.size() : close + 1;
            AddToken(tokens, i, end, CodeTokenKind::Type);
            i = end;
            continue;
        }
        if (isBatch && (c == '%' || c == '!')) {
            const char close = c == '%' ? '%' : '!';
            size_t j = i + 1;
            while (j < line.size() && line[j] != close) {
                ++j;
            }
            if (j < line.size()) {
                AddToken(tokens, i, j + 1, CodeTokenKind::Type);
                i = j + 1;
                continue;
            }
        }
        if (isBatch && i == 0 && line[i] == ':') {
            AddToken(tokens, i, line.size(), CodeTokenKind::Function);
            i = line.size();
            continue;
        }
        if (IsAsciiDigit(c) || (c == '.' && i + 1 < line.size() &&
                                IsAsciiDigit(static_cast<unsigned char>(line[i + 1])))) {
            size_t j = i + 1;
            if (c == '0' && j < line.size() && (line[j] == 'x' || line[j] == 'X')) {
                ++j;
                while (j < line.size() && (IsHexDigit(static_cast<unsigned char>(line[j])) ||
                                           line[j] == '\'')) {
                    ++j;
                }
            } else {
                bool exponent = false;
                while (j < line.size()) {
                    const unsigned char d = static_cast<unsigned char>(line[j]);
                    if (IsAsciiDigit(d) || d == '.' || d == '\'') {
                        ++j;
                    } else if ((d == 'e' || d == 'E') && !exponent) {
                        exponent = true;
                        ++j;
                        if (j < line.size() && (line[j] == '+' || line[j] == '-')) {
                            ++j;
                        }
                    } else if (isCpp || isGlsl || isCSharp || isJs) {
                        if (d == 'u' || d == 'U' || d == 'l' || d == 'L' || d == 'f' || d == 'F') {
                            ++j;
                        } else {
                            break;
                        }
                    } else {
                        break;
                    }
                }
            }
            AddToken(tokens, i, j, CodeTokenKind::Number);
            i = j;
            continue;
        }
        if (IsIdentStart(c)) {
            size_t j = i + 1;
            while (j < line.size() && IsIdentChar(static_cast<unsigned char>(line[j]))) {
                ++j;
            }
            std::string word(line.substr(i, j - i));
            const std::string lookup = upperKeywords ? lowerWord(word) : word;
            CodeTokenKind kind = CodeTokenKind::Text;
            if (keywords != nullptr && keywords->count(lookup) > 0) {
                kind = CodeTokenKind::Keyword;
            } else if (types != nullptr && types->count(word) > 0) {
                kind = CodeTokenKind::Type;
            } else if (isCpp || isGlsl) {
                if (word.size() > 1 && word[0] == 'k' && std::isupper(static_cast<unsigned char>(word[1]))) {
                    kind = CodeTokenKind::Type;
                }
            }
            size_t k = j;
            while (k < line.size() && (line[k] == ' ' || line[k] == '\t')) {
                ++k;
            }
            if (kind == CodeTokenKind::Text && propertyColon && k < line.size() && line[k] == ':') {
                kind = CodeTokenKind::Property;
            } else if (kind == CodeTokenKind::Text && k < line.size() &&
                       line[k] == '(' && !(isYaml || isSql)) {
                kind = CodeTokenKind::Function;
            } else if (kind == CodeTokenKind::Text && isCmake &&
                       (word == "ON" || word == "OFF" || word == "TRUE" || word == "FALSE")) {
                kind = CodeTokenKind::Keyword;
            }
            AddToken(tokens, i, j, kind);
            i = j;
            continue;
        }
        if (c == '{' || c == '}' || c == '[' || c == ']' || c == '(' || c == ')' || c == ';' ||
            c == ',' || c == ':' || c == '.' || c == '+' || c == '-' || c == '*' || c == '/' ||
            c == '%' || c == '=' || c == '<' || c == '>' || c == '!' || c == '&' || c == '|' ||
            c == '^' || c == '~' || c == '?' || c == '@' || c == '#') {
            AddToken(tokens, i, i + 1, CodeTokenKind::Punctuation);
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < line.size()) {
            const unsigned char d = static_cast<unsigned char>(line[j]);
            if (IsIdentStart(d) || IsAsciiDigit(d) || d == '"' || d == '\'' || d == '/' ||
                d == '#' || d == '{' || d == '}' || d == '[' || d == ']' || d == '(' || d == ')' ||
                d == ';' || d == ',' || d == ':' || d == '.' || d == '+' || d == '-' || d == '*' ||
                d == '%' || d == '=' || d == '<' || d == '>' || d == '!' || d == '&' || d == '|' ||
                d == '^' || d == '~' || d == '?' || d == '@') {
                break;
            }
            ++j;
        }
        AddToken(tokens, i, j, CodeTokenKind::Text);
        i = j;
    }
    FillGaps(tokens, line.size());
    return tokens;
}

bool IsWordBoundary(std::string_view text, size_t start, size_t end) {
    return (start == 0 || !IsWordChar(static_cast<unsigned char>(text[start - 1]))) &&
           (end >= text.size() || !IsWordChar(static_cast<unsigned char>(text[end])));
}

std::string NormalizeNewlines(std::string text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                continue;
            }
            out.push_back('\n');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string FirstLineIndent(const std::string& text, size_t lineStart) {
    size_t end = lineStart;
    while (end < text.size() && (text[end] == ' ' || text[end] == '\t')) {
        ++end;
    }
    return text.substr(lineStart, end - lineStart);
}

} // namespace

CodeLanguage DetectCodeLanguage(const std::filesystem::path& path) {
    const std::string ext = ToLowerAscii(platform::PathToUtf8(path.extension()));
    const std::string name = ToLowerAscii(platform::PathToUtf8(path.filename()));
    if (name == "cmakelists.txt") {
        return CodeLanguage::CMake;
    }
    if (ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".c" || ext == ".h" ||
        ext == ".hpp" || ext == ".hxx" || ext == ".hh" || ext == ".inl" || ext == ".ipp") {
        return CodeLanguage::Cpp;
    }
    if (ext == ".py" || ext == ".pyw") {
        return CodeLanguage::Python;
    }
    if (ext == ".json" || ext == ".jsonc" || ext == ".iscene" || ext == ".imaterial") {
        return CodeLanguage::Json;
    }
    if (ext == ".md" || ext == ".markdown" || ext == ".mdown") {
        return CodeLanguage::Markdown;
    }
    if (ext == ".js" || ext == ".mjs" || ext == ".cjs" || ext == ".jsx" || ext == ".ts" ||
        ext == ".tsx") {
        return CodeLanguage::JavaScript;
    }
    if (ext == ".cs") {
        return CodeLanguage::CSharp;
    }
    if (ext == ".glsl" || ext == ".vert" || ext == ".frag" || ext == ".comp" || ext == ".geom" ||
        ext == ".tesc" || ext == ".tese" || ext == ".hlsl" || ext == ".shader" || ext == ".fx") {
        return CodeLanguage::GLSL;
    }
    if (ext == ".cmake") {
        return CodeLanguage::CMake;
    }
    if (ext == ".yml" || ext == ".yaml") {
        return CodeLanguage::Yaml;
    }
    if (ext == ".bat" || ext == ".cmd") {
        return CodeLanguage::Batch;
    }
    if (ext == ".html" || ext == ".htm" || ext == ".xml" || ext == ".xhtml" || ext == ".svg" ||
        ext == ".ui" || ext == ".rc") {
        return CodeLanguage::Html;
    }
    if (ext == ".css" || ext == ".scss" || ext == ".less") {
        return CodeLanguage::Css;
    }
    if (ext == ".sql") {
        return CodeLanguage::Sql;
    }
    if (ext == ".ini" || ext == ".cfg" || ext == ".conf" || ext == ".toml" || ext == ".properties") {
        return CodeLanguage::Ini;
    }
    return CodeLanguage::PlainText;
}

const char* CodeLanguageDisplayName(CodeLanguage language) {
    switch (language) {
    case CodeLanguage::PlainText: return "纯文本";
    case CodeLanguage::Cpp: return "C / C++";
    case CodeLanguage::Python: return "Python";
    case CodeLanguage::Json: return "JSON";
    case CodeLanguage::Markdown: return "Markdown";
    case CodeLanguage::JavaScript: return "JavaScript / TypeScript";
    case CodeLanguage::CSharp: return "C#";
    case CodeLanguage::GLSL: return "GLSL / HLSL";
    case CodeLanguage::CMake: return "CMake";
    case CodeLanguage::Yaml: return "YAML";
    case CodeLanguage::Batch: return "批处理";
    case CodeLanguage::Html: return "HTML / XML";
    case CodeLanguage::Css: return "CSS";
    case CodeLanguage::Sql: return "SQL";
    case CodeLanguage::Ini: return "INI / TOML";
    }
    return "纯文本";
}

std::vector<CodeToken> TokenizeCodeLine(std::string_view line, CodeLanguage language,
                                        bool& blockComment, bool& inFence) {
    switch (language) {
    case CodeLanguage::Markdown:
        return TokenizeMarkdownLine(line, inFence);
    case CodeLanguage::Json:
        return TokenizeJsonLine(line);
    case CodeLanguage::Html:
        return TokenizeHtmlLine(line, blockComment);
    case CodeLanguage::PlainText:
        return {CodeToken{0, line.size(), CodeTokenKind::Text}};
    default:
        return TokenizeCodeLike(line, language, blockComment, inFence);
    }
}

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
