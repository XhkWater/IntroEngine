#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace intro {

enum class CompletionKind {
    Keyword,
    Type,
    Function,
    Method,
    Field,
    Constant,
    Enum,
    Namespace,
    Macro,
    Variable,
};

struct CompletionItem {
    std::string label;
    std::string detail;
    std::string insertText;
    CompletionKind kind = CompletionKind::Keyword;
};

struct CompletionResult {
    std::vector<CompletionItem> items;
    // The identifier fragment being completed, in text offsets. A UI accepting
    // an item replaces [replaceStart, replaceEnd) with item.insertText.
    std::size_t replaceStart = 0;
    std::size_t replaceEnd = 0;
    std::string prefix;
    std::string qualifier;
    bool memberAccess = false;
};

// True for the characters that make up a C++ completion word.
bool IsCompletionWordChar(char c);
bool IsCompletionWordStart(char c);

// Computes C++ completion candidates for `text` at `caret`. The built-in data
// covers C++ keywords and common standard library names plus every public
// symbol in src/script/runtime/IE.h (engine types, fields, methods, constants and
// KeyCode enumerators). Identifiers already present in the file are also
// suggested. Contexts after `.` / `->` / `::` are resolved against a simple
// declaration scan, with a useful member fallback when the receiver type
// cannot be inferred.
CompletionResult CppCompletions(const std::string& text, std::size_t caret);

// One-letter type indicator used by the VSCode-like popup (M, F, f, e, ...).
const char* CompletionKindGlyph(CompletionKind kind);

} // namespace intro
