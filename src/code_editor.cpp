#include "code_editor.h"

#include "draw.h"
#include "font.h"
#include "icons.h"
#include "log.h"
#include "platform.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <unordered_set>

namespace intro {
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

} // namespace intro
